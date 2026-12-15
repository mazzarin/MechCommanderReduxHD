#include "stdafx.h"
#include "save/MCMissionSave.h"
#include "lib/MCFitIniFile.h"
#include "main/MCLogistics.h"
#include "mission/MCMission.h"
#include "main/MCMissionGlobals.h"
#include "mission/MCScenario.h"
#include "network/MCMultiPlayer.h"
#include "platform/MCFileSystem.h"
#include "save/MCBattleSave.h"

namespace
{
    constexpr std::string_view BattlePart = "battle";
    constexpr std::string_view SaveBlock = "MissionSave";
    constexpr std::string_view SettingsBlock = "PlayedSettings";
    constexpr std::string_view HeaderName = "a mission save's header";

    struct MCBuild
    {
        std::string Version;
        std::string Commit;
    };

    MCBuild& Build()
    {
        static MCBuild build;
        return build;
    }

    MCMissionSave::MCHeader HeaderNow(const MCMissionLaunch& launch)
    {
        return {.Format = MCMissionSave::FormatVersion,
                .Version = Build().Version,
                .Commit = Build().Commit,
                .Scenario = launch.Scenario,
                .Operation = launch.Operation,
                .Number = launch.Number,
                .Title = launch.Title,
                .SoloFile = launch.SoloFile,
                .Package = launch.Package,
                .Time = ScenarioTime,
                .Data = launch.Data,
                .Settings = MCPlayedSettings::All()};
    }

    /// <summary>The header as a FIT, what a campaign's save says of itself in the same blocks (MCSaves::ReadSettings).</summary>
    std::string Text(const MCMissionSave::MCHeader& header, const MCMissionLaunch& launch)
    {
        MCFitIniFile file;
        file.Open(HeaderName, MCFileMode::CreateInMemory);
        file.WriteBlock(SaveBlock);
        file.WriteIdLong("Format", header.Format);
        file.WriteIdString("Version", header.Version);
        file.WriteIdString("Commit", header.Commit);
        file.WriteIdString("Scenario", header.Scenario);
        file.WriteIdLong("Operation", header.Operation);
        file.WriteIdLong("Number", header.Number);
        file.WriteIdString("Title", header.Title);

        if (header.SoloFile.has_value())
        {
            file.WriteIdString("SoloFile", *header.SoloFile);
        }

        if (header.Package.has_value())
        {
            file.WriteIdString("Package", *header.Package);
        }

        file.WriteIdFloat("Time", header.Time);
        file.WriteIdString("MissionData", std::format("{:016x}", header.Data.Mission));
        file.WriteIdString("MapData", std::format("{:016x}", header.Data.Map));
        file.WriteBlock("Planet");
        file.WriteIdLong("Setting", launch.Planet);
        file.WriteBlock("General");
        file.WriteIdLong("MissionNumber", launch.Mission);
        file.WriteIdLong(MCLogistics::AllTechEntry, launch.AllTech ? 1 : 0);
        file.WriteBlock("ResourcePoints");
        file.WriteIdULong("numPoints", static_cast<uint32_t>(launch.Points));
        file.WriteBlock(SettingsBlock);

        for (const auto& [name, value] : header.Settings)
        {
            file.WriteIdLong(name, value);
        }

        if (!header.SoloFile.has_value())
        {
            MCFanCampaign::WriteSaveRecord(file, header.Scenario);
        }

        const std::vector<uint8_t> bytes = file.CloseToImage();
        return {bytes.begin(), bytes.end()};
    }

    uint64_t Hash(MCFitIniFile& file, std::string_view name)
    {
        const std::string text = file.Read<std::string>(name).value_or("");
        uint64_t hash = 0;
        // One that doesn't read is no file's.
        std::from_chars(text.data(), text.data() + text.size(), hash, 16);
        return hash;
    }

    std::unexpected<MCMissionSave::MCRefused> Refuse(MCMissionSave::MCRefusal refusal, std::string why)
    {
        SDL_Log("Mission save: not loaded: %s", why.c_str());
        return std::unexpected(MCMissionSave::MCRefused{.Refusal = refusal, .Why = std::move(why)});
    }
}

auto MCMissionSave::SetBuild(std::string version, std::string commit) -> void
{
    Build() = {.Version = std::move(version), .Commit = std::move(commit)};
}

auto MCMissionSave::CanSave() -> bool
{
    return MultiPlayer() == nullptr && Mission() != nullptr && Mission()->State == MCMissionState::Scenario &&
           Mission()->Launch().has_value() && Scenario() != nullptr && !Scenario()->StartingUp && ScenarioResult == 0 &&
           Mission()->EndScenarioRequested == 0;
}

auto MCMissionSave::Take() -> MCMissionSaveFile
{
    MCMissionSaveFile file;
    const MCMissionLaunch& launch = Mission()->Launch()->get();
    file.Header = Text(HeaderNow(launch), launch);
    launch.AddTo(file);
    file.Add(BattlePart, MCBattleSave::Write());
    return file;
}

auto MCMissionSave::ReadHeader(const MCMissionSaveFile& file) -> std::optional<MCHeader>
{
    MCFitIniFile fit;

    if (fit.OpenImage(HeaderName, {file.Header.begin(), file.Header.end()}) != 0 || fit.SeekBlock(SaveBlock) != 0)
    {
        return std::nullopt;
    }

    const auto text = [&fit](std::string_view name) -> std::optional<std::string>
    {
        const MCFitResult<std::string> value = fit.Read<std::string>(name);
        return value.has_value() ? std::optional(*value) : std::nullopt;
    };

    MCHeader header{.Format = fit.Read<int32_t>("Format").value_or(0),
                    .Version = text("Version").value_or(""),
                    .Commit = text("Commit").value_or(""),
                    .Scenario = text("Scenario").value_or(""),
                    .Operation = fit.Read<int32_t>("Operation").value_or(0),
                    .Number = fit.Read<int32_t>("Number").value_or(0),
                    .Title = text("Title").value_or(""),
                    .SoloFile = text("SoloFile"),
                    .Package = text("Package"),
                    .Time = fit.Read<float>("Time").value_or(0.0f),
                    .Data = {.Mission = Hash(fit, "MissionData"), .Map = Hash(fit, "MapData")},
                    .Settings = {}};

    if (fit.SeekBlock(SettingsBlock) == 0)
    {
        for (auto [name, now] : MCPlayedSettings::All())
        {
            if (const MCFitResult<int32_t> value = fit.Read<int32_t>(name); value.has_value())
            {
                header.Settings.emplace_back(std::move(name), *value);
            }
        }
    }

    return header.Format > 0 && !header.Scenario.empty() ? std::optional(std::move(header)) : std::nullopt;
}

auto MCMissionSave::Load(const MCMissionSaveFile& file) -> std::expected<void, MCRefused>
{
    const std::optional<MCHeader> header = ReadHeader(file);

    if (!header.has_value())
    {
        return Refuse(MCRefusal::Unreadable, "its header can't be read");
    }

    std::expected<MCMissionLaunch, std::string> launch = MCMissionLaunch::From(file);

    if (!launch.has_value())
    {
        return Refuse(MCRefusal::Unreadable, launch.error());
    }

    if (launch->Package.has_value() && launch->Package != MCFanCampaign::InPlayId() &&
        !MCFanCampaign::Find(MCFileSystem::GameRoot(), MCFileSystem::UserRoot(), *launch->Package).has_value())
    {
        return Refuse(MCRefusal::NeedsPackage, std::format("the campaign {} isn't installed", *launch->Package));
    }

    Mission()->LeaveMission();

    if (const std::expected<void, std::string> back = launch->PutBack(); !back.has_value())
    {
        return Refuse(MCRefusal::Unreadable, back.error());
    }

    const std::optional<std::string_view> battle = file.Text(BattlePart);

    if (header->Format > FormatVersion)
    {
        return Refuse(MCRefusal::BattleGone, std::format("a later build's layout ({})", header->Format));
    }

    if (!battle.has_value())
    {
        return Refuse(MCRefusal::BattleGone, "its battle is damaged");
    }

    launch->Data = MCScenarioDataHash(launch->Scenario);

    if (launch->Data.Map != header->Data.Map)
    {
        return Refuse(MCRefusal::BattleGone, "its map has changed");
    }

    MCPlayedSettings::Put(header->Settings);
    const MCMissionLaunch briefing = *launch;

    if (const std::expected<void, std::string> restored = Mission()->RestoreLaunched(std::move(*launch), *battle);
        !restored.has_value())
    {
        // The mission's load took logistics down: the campaign again, for START MISSION.
        const std::expected<void, std::string> back = briefing.PutBackCampaign();
        return Refuse(back.has_value() ? MCRefusal::BattleGone : MCRefusal::Unreadable, restored.error());
    }

    return {};
}
