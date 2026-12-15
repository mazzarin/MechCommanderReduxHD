#include "stdafx.h"
#include "save/MCMissionLaunch.h"
#include "lib/MCFile.h"
#include "logistics/MCCampaignMenu.h"
#include "logistics/MCMissionLogisticsBridge.h"
#include "logistics/MCSaves.h"
#include "logistics/MCUnitLimits.h"
#include "main/MCFanCampaign.h"
#include "main/MCGamePaths.h"
#include "main/MCLogistics.h"
#include "main/MCSystemConfig.h"
#include "mission/MCMission.h"
#include "platform/MCFileSystem.h"
#include "update/MCUpdateDisk.h"
#include "save/MCMissionSaveFile.h"
#include "save/MCSaveArchive.h"

namespace
{
    /// <summary>A launch's parts in a mission save; its files are parts named "file " and their names.</summary>
    constexpr std::string_view LaunchPart = "launch";
    constexpr std::string_view CampaignPart = "campaign";
    constexpr std::string_view FilePart = "file ";
    /// <summary>What a launch writes: the mission's start in the temp folder, and the campaign's in the saves' own.</summary>
    constexpr std::string_view FitExtension = ".fit";
    constexpr std::string_view StartExtension = ".pkk";
    constexpr std::string_view StartFile = "bridge";
    constexpr std::array<std::string_view, 2> UnitFiles = {"mech", "warr"};

    /// <summary>
    /// Where the launch's file <paramref name="name"/> is: the temp folder's a FIT, the saves' the campaign's start. None
    /// for a name no launch gives a file (a save is a file from outside: it names no other).
    /// </summary>
    std::optional<std::string> PathOf(std::string_view name)
    {
        const size_t dot = name.find('.');
        const std::string_view stem = name.substr(0, dot);

        if (dot == std::string_view::npos || stem.empty() ||
            !std::ranges::all_of(stem, [](char letter)
                                 { return (letter >= 'a' && letter <= 'z') || (letter >= '0' && letter <= '9'); }))
        {
            return std::nullopt;
        }

        const std::string_view extension = name.substr(dot);

        if (extension == FitExtension)
        {
            return GamePath(SaveTempPath, stem, extension);
        }

        return extension == StartExtension && stem.starts_with("start")
                   ? std::optional(GamePath(SavePath, stem, extension))
                   : std::nullopt;
    }

    std::optional<std::vector<uint8_t>> ReadWhole(const std::string& path)
    {
        MCFile file;

        if (file.Open(path) != 0)
        {
            return std::nullopt;
        }

        std::vector<uint8_t> bytes(file.GetLength());
        return std::cmp_equal(file.Read(bytes), bytes.size()) ? std::optional(std::move(bytes)) : std::nullopt;
    }

    /// <summary>Written whole or not at all: a mission's start is what its replay reads.</summary>
    bool WriteWhole(const std::string& path, std::span<const uint8_t> bytes)
    {
        return PutBytesDurably(*MakeDisk(), MCFileSystem::ResolveWrite(path),
                               {reinterpret_cast<const char*>(bytes.data()), bytes.size()});
    }

    /// <summary>The launch's own values, through either way.</summary>
    void Values(MCSaveArchive& a, MCMissionLaunch& launch)
    {
        a.Value("Scenario", launch.Scenario);
        a.Value("Mission", launch.Mission);
        a.Value("SoloFile", launch.SoloFile);
        a.Value("Package", launch.Package);
        a.Value("Operation", launch.Operation);
        a.Value("Number", launch.Number);
        a.Value("Title", launch.Title);
        a.Value("Planet", launch.Planet);
        a.Value("Points", launch.Points);
        a.Value("AllTech", launch.AllTech);
        a.Value("Roster", launch.Roster);
        a.Value("Drop.Mission", launch.Drop.Mission);

        for (size_t slot = 0; slot < launch.Drop.Units.size(); slot++)
        {
            // A slot's unit as one line: its key, and whether it's a 'Mech.
            std::optional<MCDeploy::MCKeptUnit>& unit = launch.Drop.Units[slot];
            std::optional<std::string> key = unit.transform([](const MCDeploy::MCKeptUnit& kept) { return kept.Key; });
            bool mech = unit.has_value() && unit->Mech;
            a.Within(std::format("Drop.{}", slot),
                     [&]
                     {
                         a.Value("Key", key);
                         a.Value("Mech", mech);
                     });

            if (a.Reading() && key.has_value())
            {
                unit = MCDeploy::MCKeptUnit{.Mech = mech, .Key = std::move(*key)};
            }
        }
    }
}

auto MCMissionLaunch::Begin(std::string_view scenario) -> std::optional<MCMissionLaunch>
{
    const std::expected<MCMissionLogisticsBridge::MCSaveParts, int32_t> parts =
        MCMissionLogisticsBridge::PackSaveGame(scenario);
    std::expected<std::vector<uint8_t>, int32_t> campaign =
        parts.has_value() ? MCMissionLogisticsBridge::PackSaveImage(scenario, parts->Packets)
                          : std::expected<std::vector<uint8_t>, int32_t>(std::unexpected(parts.error()));

    if (!campaign.has_value() || !MCDeploy::KeptDrop().has_value())
    {
        SDL_Log("Mission save: %.*s can't be saved: its launch isn't kept (%d)", static_cast<int>(scenario.size()),
                scenario.data(), campaign.has_value() ? 0 : campaign.error());
        return std::nullopt;
    }

    const MCCampaignMenu::MCMissionRead mission = MCCampaignMenu::ReadMission();
    MCMissionLaunch launch;
    launch.Scenario = scenario;
    launch.Mission = GlobalLog()->CurrentMission;
    launch.SoloFile = Solo ? std::optional(MCSaves::SoloOf(MissionName)) : std::nullopt;
    launch.Package = MCFanCampaign::InPlayId();
    launch.Operation = mission.Operation;
    launch.Number = mission.Mission;
    launch.Title = mission.Title;
    launch.Planet = CurPlanet;
    launch.Points = ResourcePoints;
    launch.AllTech = GlobalLog()->CampaignAllTech;
    launch.Data = MCScenarioDataHash(launch.Scenario);
    launch.Campaign = std::move(*campaign);
    launch.Drop = *MCDeploy::KeptDrop();
    return launch;
}

auto MCMissionLaunch::TakeFiles() -> void
{
    Files.clear();
    Roster = MCMissionLogisticsBridge::StartRoster();
    const auto take = [this](std::string name)
    {
        std::optional<std::vector<uint8_t>> bytes = PathOf(name).and_then(ReadWhole);

        if (bytes.has_value())
        {
            Files.emplace_back(std::move(name), std::move(*bytes));
        }
    };

    take(std::format("{}{}", StartFile, FitExtension));
    take(std::format("start{}{}", Mission + 1, StartExtension));

    // The units' files its start names: the temp folder keeps those of the missions before it too.
    const std::string_view start =
        Files.empty()
            ? std::string_view()
            : std::string_view(reinterpret_cast<const char*>(Files.front().second.data()), Files.front().second.size());

    for (const std::string_view kind : UnitFiles)
    {
        for (size_t unit = 0; unit < MCDeploy::Slots; unit++)
        {
            if (const std::string name = std::format("{}{:04}", kind, unit); start.contains(name))
            {
                take(name + std::string(FitExtension));
            }
        }
    }
}

auto MCMissionLaunch::AddTo(MCMissionSaveFile& file) const -> void
{
    MCSaveWriter writer;
    const MCSaveKeys keys;
    MCSaveArchive archive(writer, keys);
    archive.Section(LaunchPart);
    MCMissionLaunch values = *this;
    Values(archive, values);
    file.Add(LaunchPart, writer.Text());
    file.Add(CampaignPart, Campaign);

    for (const auto& [name, bytes] : Files)
    {
        file.Add(std::format("{}{}", FilePart, name), bytes);
    }
}

auto MCMissionLaunch::From(const MCMissionSaveFile& file) -> std::expected<MCMissionLaunch, std::string>
{
    const std::optional<std::string_view> text = file.Text(LaunchPart);
    const std::optional<std::span<const uint8_t>> campaign = file.Part(CampaignPart);

    if (!text.has_value() || !campaign.has_value())
    {
        return std::unexpected(std::format("its {} can't be read", text.has_value() ? CampaignPart : LaunchPart));
    }

    MCMissionLaunch launch;
    MCSaveReader reader(*text);
    const MCSaveKeys keys;
    MCSaveArchive archive(reader, keys);

    if (archive.Section(LaunchPart))
    {
        Values(archive, launch);
    }

    if (archive.Error().has_value())
    {
        return std::unexpected(*archive.Error());
    }

    if (launch.Scenario.empty() || !MCFileSystem::IsContainedPath(launch.Scenario) ||
        (launch.SoloFile.has_value() && !MCFileSystem::IsContainedPath(*launch.SoloFile)))
    {
        return std::unexpected("its launch names no mission");
    }

    launch.Campaign.assign(campaign->begin(), campaign->end());

    for (const auto& [name, bytes] : file.Parts)
    {
        if (name.starts_with(FilePart))
        {
            launch.Files.emplace_back(name.substr(FilePart.size()), bytes);
        }
    }

    return launch;
}

auto MCMissionLaunch::PutBackCampaign() const -> std::expected<void, std::string>
{
    if (std::string why; Package != MCFanCampaign::InPlayId() && !MCFanCampaign::Change(Package, why))
    {
        return std::unexpected(why);
    }

    MCLogistics& logistics = ::Mission()->BringLogistics();
    Solo = SoloFile.has_value();
    LastLogisticsMissionState = 0;
    const std::string name = SoloFile.value_or(Scenario);

    if (const int32_t result = logistics.LoadCampaign(name, SoloFile.has_value() ? ".sol" : ".sav", false, true,
                                                      MCLogistics::MCCampaignLoad::Played, {}, Campaign);
        result != 0)
    {
        return std::unexpected(std::format("the campaign it was launched from doesn't load ({})", result));
    }

    MCFanCampaign::Hold();
    return {};
}

auto MCMissionLaunch::RefusalAhead() const -> int32_t
{
    return MCSaves::RefusalAhead(SoloFile.value_or(Scenario), SoloFile.has_value(), Campaign);
}

auto MCMissionLaunch::PutBack() const -> std::expected<void, std::string>
{
    if (std::expected<void, std::string> campaign = PutBackCampaign(); !campaign.has_value())
    {
        return campaign;
    }

    for (const auto& [name, bytes] : Files)
    {
        const std::optional<std::string> path = PathOf(name);

        if (!path.has_value() || !WriteWhole(*path, bytes))
        {
            return std::unexpected(std::format("its {} can't be written", name));
        }
    }

    LastLogisticsMissionState = Mission;
    MCMissionLogisticsBridge::SetStartRoster(Roster);
    MCDeploy::PutKeptDrop(Drop);
    return {};
}
