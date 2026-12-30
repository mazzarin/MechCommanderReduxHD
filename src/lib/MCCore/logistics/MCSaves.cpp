#include "stdafx.h"
#include "logistics/MCSaves.h"
#include "ai/MCMoveGeometry.h"
#include "lib/MCFile.h"
#include "lib/MCFitIniFile.h"
#include "lib/MCPacketFile.h"
#include "logistics/MCMissionLogisticsBridge.h"
#include "logistics/MCMissionNames.h"
#include "logistics/MCRegistrySettings.h"
#include "main/MCFanCampaign.h"
#include "main/MCGamePaths.h"
#include "main/MCGameStrings.h"
#include "main/MCLogistics.h"
#include "main/MCLogisticsShared.h"
#include "main/MCTelemetry.h"
#include "mission/MCMission.h"
#include "mission/MCScriptCheck.h"
#include "platform/MCFileSystem.h"
#include "platform/MCRegistry.h"
#include "platform/MCWindows1252.h"
#include "save/MCMissionSave.h"
#include "save/MCMissionSaveFile.h"
#include "sound/MCSoundSystem.h"

#include <charconv>

namespace
{
    /// <summary>
    /// Port-only: the setting that keeps the save loaded last (MCSaves::NoteLoaded): when, what it is listed under and, for
    /// a package's campaign, its package: "1797380000000000000 original dh42".
    /// </summary>
    constexpr std::string_view LoadedSetting = "Loaded Last";
    constexpr char LoadedMark = ' ';
    /// <summary>What it is listed under: a campaign, by MCSaves::MCCampaign, or the single missions.</summary>
    constexpr std::array<std::string_view, 2> LoadedCampaigns = {"original", "expansion"};
    static_assert(LoadedCampaigns.size() == static_cast<size_t>(MCSaves::MCCampaign::Expansion) + 1);
    constexpr std::string_view LoadedSolos = "solo";
    /// <summary>A save's load result before its job has run (LoadCampaign's are 0 or its errors).</summary>
    constexpr int32_t NotLoaded = -1;
    /// <summary>A save's load result when the save was refused by its check, before its load began.</summary>
    constexpr int32_t RefusedUnread = -2;
    /// <summary>Why a fan campaign's save is refused when its campaign's installed version no longer has its mission.</summary>
    constexpr std::string_view MissionGoneFormat = "{} no longer has this save's mission.";
    /// <summary>The briefing's music, on once a save is loaded (MCMission's BriefingTrack).</summary>
    constexpr int32_t BriefingMusic = 0x16;
    constexpr std::string_view SaveExtension = ".sav";
    /// <summary>Port-only (stage 7): a single mission's file, and its campaign's master file's name before its own.</summary>
    constexpr std::string_view SoloExtension = ".sol";
    constexpr std::string_view SoloMasterPrefix = "campaign";
    /// <summary>The marks the game's paths take for a folder's end ("data\savegame\"), and the disk's.</summary>
    constexpr std::string_view FolderMarks = "\\/";
    /// <summary>A mission file's extension (a master mission file's, a scenario's).</summary>
    constexpr std::string_view MissionExtension = ".fit";
    /// <summary>A mission's script's extension (its mission file's ScenarioScript's, as the load opens it).</summary>
    constexpr std::string_view ScriptExtension = ".abl";
    /// <summary>Between the thousands of resource points (<see cref="MCSaves::PointsText"/>).</summary>
    constexpr char ThousandsMark = ',';
    /// <summary>The campaigns' master mission files, by the saves' [Planet] Setting (Port Arthur's, Cermak's).</summary>
    constexpr std::array<std::string_view, 2> MasterFiles = {"mechcmdr1", "xmechcmdr1"};
    static_assert(MasterFiles.size() == static_cast<size_t>(MCSaves::MCCampaign::Expansion) + 1);
    /// <summary>The campaigns' start files (NEW CAMPAIGN's saves, in SavePath), by the same, and their extension.</summary>
    constexpr std::array<std::string_view, 2> StartFiles = {"start0", "xstart0"};
    static_assert(StartFiles.size() == MasterFiles.size());
    constexpr std::string_view StartExtension = ".pkk";
    /// <summary>The game's names for its own saves ("PortArthurBefore_Op%i_Mis%i"), by campaign, and their length.</summary>
    constexpr std::array<uint32_t, 2> BeforeNames = {0x37b, 0x387};
    constexpr std::array<uint32_t, 2> AfterNames = {0x37a, 0x386};
    constexpr int SaveNameLength = 199;
    /// <summary>The default name for a save the player doesn't name ("savegame%03i"), its length and its numbers.</summary>
    constexpr uint32_t DefaultName = 0x37c;
    constexpr int DefaultNameLength = 0x95;
    constexpr int32_t DefaultNames = 1000;
    /// <summary>The longest default save name (the original's 0x68-byte buffer).</summary>
    constexpr size_t MaxDefaultNameLength = 0x67;
    /// <summary>The longest briefing name the game reads (GetCurrentMission's).</summary>
    constexpr size_t BriefingChars = 0x7f;
    /// <summary>The longest map name a mission file's MapFile has (GetCurrentMission's).</summary>
    constexpr size_t MapFileChars = 0xff;
    /// <summary>
    /// The most a save's packet may unpack to (MCLogisticsCampaign.cpp's MostSavePacket: far over any real save's).
    /// </summary>
    constexpr int32_t MostSavePacket = 16 << 20;
    /// <summary>
    /// OB-201 (fixed): the longest save file read (MCLogisticsCampaign.cpp's MostSaveFile: far over any the game
    /// writes).
    /// </summary>
    constexpr uint32_t MostSaveFile = MCMissionSaveFile::MostBytes;
    /// <summary>
    /// The room a save needs on the disk: a campaign's save is some tens of kilobytes, so with less than this the disk
    /// is as good as full and the save is refused before it's half written.
    /// </summary>
    constexpr std::uintmax_t RoomForASave = 8 << 20;
    /// <summary>Port-only (SPEC-mission-save.md): a quick slot's name, its campaign's or single mission's after it.</summary>
    constexpr std::string_view QuickSlot = "Quick save";
    /// <summary>The files a quick slot may be in: its own name, then 2 to this after it (a player's save may have its name).</summary>
    constexpr int32_t MostQuickFiles = 9;
    constexpr int64_t NanosecondsPerSecond = 1'000'000'000;
    /// <summary>The names Windows keeps for its devices (MSDN's "Naming Files, Paths, and Namespaces"), lower case.</summary>
    constexpr std::array<std::string_view, 4> Devices = {"con", "prn", "aux", "nul"};
    /// <summary>The numbered ones: COM and LPT with a digit or a superscript 1, 2 or 3 (in UTF-8).</summary>
    constexpr std::array<std::string_view, 2> NumberedDevices = {"com", "lpt"};
    constexpr size_t NumberedDeviceLength = 3;
    constexpr std::array<std::string_view, 13> DeviceNumbers = {"0", "1", "2", "3",        "4",        "5",       "6",
                                                                "7", "8", "9", "\xc2\xb9", "\xc2\xb2", "\xc2\xb3"};
    /// <summary>The control characters, which no save's name takes: below the space, and DEL.</summary>
    constexpr unsigned char FirstPrintable = 0x20;
    constexpr unsigned char DeleteCharacter = 0x7f;
    /// <summary>A byte that goes on with a UTF-8 letter begun before it: its top two bits 10.</summary>
    constexpr unsigned char Utf8KindMask = 0xc0;
    constexpr unsigned char Utf8Continues = 0x80;

    bool IsControl(char letter)
    {
        const auto code = static_cast<unsigned char>(letter);
        return code < FirstPrintable || code == DeleteCharacter;
    }

    constexpr int64_t SecondsPerDay = 24 * 60 * 60;
    constexpr std::array<std::string_view, 12> Months = {"Jan", "Feb", "Mar", "Apr", "May", "Jun",
                                                         "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"};

    using MCMissionNames::Lowered;

    std::string SaveFile(std::string_view name)
    {
        return GamePath(SavePath, name, SaveExtension);
    }

    /// <summary>
    /// The game's name for a save of its own, <paramref name="name"/>, numbered (from 2): where a save of the player's has
    /// the name itself.
    /// </summary>
    std::string Numbered(std::string_view name, int32_t number)
    {
        return std::format("{} {}", name, number);
    }

    /// <summary>
    /// Whether <paramref name="rest"/>, what follows one of the game's names, is nothing or its number (<see
    /// cref="Numbered"/>).
    /// </summary>
    bool IsNumberOrNone(std::string_view rest)
    {
        return rest.empty() ||
               (rest.starts_with(' ') && rest.find_first_not_of("0123456789", 1) == std::string_view::npos);
    }

    /// <summary>The names quick slot <paramref name="slot"/>'s file may have, the slot's own first.</summary>
    std::vector<std::string> QuickNames(const std::string& slot)
    {
        std::vector<std::string> names{slot};

        for (int32_t number = 2; number <= MostQuickFiles; number++)
        {
            names.push_back(Numbered(slot, number));
        }

        return names;
    }

    /// <summary>
    /// The operation and mission numbers <paramref name="name"/> has by <paramref name="format"/>, if it has it, alone or
    /// with a number of its own (<see cref="MCSaves::GamesOwnName"/>).
    /// </summary>
    std::optional<std::pair<int32_t, int32_t>> NumbersBy(std::string_view name, const std::string& format)
    {
        int32_t operation = 0;
        int32_t mission = 0;
        int consumed = -1;
        const std::string whole(name);
        // The game's format with %n after it: only a name it makes, whole but for its own number, is one of its own.
        const std::string withEnd = format + "%n";

        // NOLINTNEXTLINE(cert-err34-c): the numbers are checked by %n's count, not sscanf's result.
        if (std::sscanf(whole.c_str(), withEnd.c_str(), &operation, &mission, &consumed) == 2 && consumed >= 0 &&
            IsNumberOrNone(name.substr(static_cast<size_t>(consumed))))
        {
            return std::pair{operation, mission};
        }

        return std::nullopt;
    }

    /// <summary>The local date and time of <paramref name="time"/>.</summary>
    SDL_DateTime LocalOf(SDL_Time time)
    {
        SDL_DateTime date{};

        if (!SDL_TimeToDateTime(time, &date, true))
        {
            SDL_Log("MCSaves: the time %lld can't be told in local time: %s", static_cast<long long>(time),
                    SDL_GetError());
        }

        return date;
    }

    bool SameDay(const SDL_DateTime& a, const SDL_DateTime& b)
    {
        return a.year == b.year && a.month == b.month && a.day == b.day;
    }

    /// <summary>How long ago, by the calendar, <paramref name="saved"/> is from <paramref name="now"/>.</summary>
    enum class MCDay : uint8_t
    {
        Today,
        Yesterday,
        ThisYear,
        Earlier,
    };

    MCDay DayOf(const SDL_DateTime& saved, SDL_Time now)
    {
        const SDL_DateTime today = LocalOf(now);

        if (SameDay(saved, today))
        {
            return MCDay::Today;
        }

        if (SameDay(saved, LocalOf(now - SecondsPerDay * NanosecondsPerSecond)))
        {
            return MCDay::Yesterday;
        }

        return saved.year == today.year ? MCDay::ThisYear : MCDay::Earlier;
    }

    std::string_view MonthOf(const SDL_DateTime& date)
    {
        return Months[static_cast<size_t>(std::clamp(date.month, 1, static_cast<int>(Months.size())) - 1)];
    }

    /// <summary>
    /// Port-only (SPEC-campaigns.md): opens <paramref name="gamePath"/> into <paramref name="file"/> from the data in play,
    /// or read whole through <paramref name="reader"/> (a campaign's not in play); MCFile::Open's result.
    /// </summary>
    int32_t OpenIn(MCFile& file, const std::string& gamePath, MCOptionalRef<MCFanCampaign::MCReader> reader)
    {
        if (!reader.has_value())
        {
            return file.Open(gamePath);
        }

        std::optional<std::vector<uint8_t>> bytes = reader->get().Read(gamePath);
        return bytes.has_value() ? file.OpenImage(gamePath, std::move(*bytes)) : FILE_NOT_FOUND;
    }

    /// <summary>A text file's contents; the error opening it gave (FILE_NOT_FOUND for none) when it can't be read.</summary>
    std::expected<std::string, int32_t> ReadTextFile(const std::string& gamePath,
                                                     MCOptionalRef<MCFanCampaign::MCReader> reader)
    {
        MCFile file;

        if (const int32_t opened = OpenIn(file, gamePath, reader); opened != 0)
        {
            return std::unexpected(opened);
        }

        std::string text(file.FileSize(), '\0');
        const int32_t read = file.Read(std::span(reinterpret_cast<uint8_t*>(text.data()), text.size()));
        file.Close();

        if (read < 0 || static_cast<size_t>(read) != text.size())
        {
            SDL_Log("MCSaves: %s read short (%d of %zu bytes)", gamePath.c_str(), read, text.size());
            return std::unexpected(READ_ERR);
        }

        return text;
    }

    /// <summary>What a scenario's mission file and briefing say of it, as the menus name it.</summary>
    struct MCMissionFacts
    {
        std::string Operation;
        std::string Mission;
        /// <summary>The tons that drop (its MaxTonnage); 0 when it doesn't say.</summary>
        int32_t Tons = 0;
        /// <summary>Its briefing file.</summary>
        std::string Briefing;
        /// <summary>Port-only (the Astra review's a4-9): its map (its Campaign block's MapFile); empty when it names none.</summary>
        std::string Map;
        /// <summary>Its script (its Script block's ScenarioScript); empty when it names none.</summary>
        std::string Script;
        /// <summary>
        /// Its title as the menus show it, its briefing read (MCMissionNames::Title, the file's name asked for last); else
        /// empty.
        /// </summary>
        std::string Title;
        /// <summary>Where its read stopped (a single mission's SOLO MISSIONS row says why).</summary>
        MCSaves::MCSoloStop Stop;
    };

    /// <summary>
    /// What <paramref name="scenario"/>'s mission file and briefing say of it, <paramref name="fileName"/> the name its
    /// title falls back to last (a single mission's).
    /// </summary>
    MCMissionFacts FactsOf(std::string_view scenario, std::string_view fileName = {},
                           MCOptionalRef<MCFanCampaign::MCReader> reader = std::nullopt)
    {
        using MCSoloFault = MCSaves::MCSoloFault;
        MCFitIniFile file;
        std::string briefing;
        const std::string missionFile = std::format("{}{}", scenario, MissionExtension);
        const std::string missionPath = GamePath(MissionPath, scenario, MissionExtension);

        if (const int32_t opened = OpenIn(file, missionPath, reader); opened != 0)
        {
            SDL_Log("MCSaves: the mission file %s can't be read (%d)", missionPath.c_str(), opened);
            return {
                .Stop = {.Fault = MCSoloFault::NoMission, .File = missionFile, .Missing = opened == FILE_NOT_FOUND}};
        }

        if (file.SeekBlock("Campaign") != 0 || !ReadText(file, "BriefingFile", BriefingChars, briefing))
        {
            SDL_Log("MCSaves: the mission file %s names no briefing", missionPath.c_str());
            return {.Stop = {.Fault = MCSoloFault::NoBriefingFile, .File = missionFile}};
        }

        MCMissionFacts facts{.Tons = file.Read<int32_t>("MaxTonnage").value_or(0), .Briefing = briefing};

        // Port-only (the Astra review's a4-9): its map, so its picture reads this file no more.
        if (std::string map; ReadText(file, "MapFile", MapFileChars, map))
        {
            facts.Map = std::move(map);
        }

        // Port-only (SOLO MISSIONS): its script, so two packages' copies of a mission are told apart by it too.
        if (file.SeekBlock("Script") == 0)
        {
            facts.Script = file.Read<std::string>("ScenarioScript").value_or(std::string());
        }

        const std::string briefingPath = GamePath(MissionPath, briefing);
        const std::expected<std::string, int32_t> text = ReadTextFile(briefingPath, reader);

        if (!text.has_value())
        {
            SDL_Log("MCSaves: the briefing %s can't be read (%d)", briefingPath.c_str(), text.error());
            facts.Stop = {
                .Fault = MCSoloFault::NoBriefing, .File = briefing, .Missing = text.error() == FILE_NOT_FOUND};
            return facts;
        }

        const MCMissionNames::MCWritten written = MCMissionNames::FromBriefing(*text);
        facts.Operation = MCMissionNames::Operation(written.Operation);
        facts.Mission = MCMissionNames::Mission(briefing, written.Mission);
        // Port-only (the WIP 15 review): its briefing's rule (MCCampaignMenu::ReadMission's).
        facts.Title = MCMissionNames::Title(briefing, *text, fileName);

        if (facts.Mission.empty())
        {
            SDL_Log("MCSaves: the briefing %s has no title in 1998's layout, and the missions' names lack it",
                    briefingPath.c_str());
            facts.Stop = {.Fault = MCSoloFault::NoTitle, .File = briefing};
        }

        return facts;
    }

    /// <summary>
    /// Port-only (the Astra review's a4-3): where a single mission's script stops its load (the load crashed on it in
    /// 0.8.2): mission file <paramref name="scenario"/> names none, or <paramref name="script"/> is missing or can't be
    /// read; none when it reads.
    /// </summary>
    std::optional<MCSaves::MCSoloStop> ScriptStop(std::string_view scenario, std::string_view script,
                                                  MCOptionalRef<MCFanCampaign::MCReader> reader)
    {
        using MCSoloFault = MCSaves::MCSoloFault;

        if (script.empty())
        {
            SDL_Log("MCSaves: the mission file %.*s%.*s names no script", static_cast<int>(scenario.size()),
                    scenario.data(), static_cast<int>(MissionExtension.size()), MissionExtension.data());
            return MCSaves::MCSoloStop{.Fault = MCSoloFault::NoScriptName,
                                       .File = std::format("{}{}", scenario, MissionExtension)};
        }

        const std::string path = GamePath(MissionPath, script, ScriptExtension);
        MCFile file;

        if (const int32_t opened = OpenIn(file, path, reader); opened != 0)
        {
            SDL_Log("MCSaves: the script %s can't be read (%d)", path.c_str(), opened);
            return MCSaves::MCSoloStop{.Fault = MCSoloFault::NoScript,
                                       .File = std::format("{}{}", script, ScriptExtension),
                                       .Missing = opened == FILE_NOT_FOUND};
        }

        file.Close();
        return std::nullopt;
    }

    /// <summary>
    /// Opens <paramref name="packets"/>' current packet into <paramref name="settings"/>: a window into its file on disk;
    /// read out whole from one read whole through a reader, a file in memory, which takes no windows (MCFile::OpenChild).
    /// </summary>
    int32_t OpenPacket(MCPacketFile& packets, MCFitIniFile& settings, bool inMemory)
    {
        const auto size = static_cast<uint32_t>(packets.GetPacketSize());

        if (!inMemory)
        {
            return settings.Open(packets, size);
        }

        std::vector<uint8_t> bytes(size);

        if (size > 0 && packets.ReadPacket(packets.GetCurrentPacket(), std::span(bytes)) <= 0)
        {
            return READ_ERR;
        }

        return settings.OpenImage(packets.GetFilename(), std::move(bytes));
    }

    /// <summary>
    /// Opens the settings (the first packet) of the save <paramref name="gamePath"/> into <paramref name="settings"/>
    /// (<paramref name="packets"/> holding it), from the data in play or through <paramref name="reader"/>; false, and
    /// the log told, when it can't be read.
    /// </summary>
    bool OpenSettings(const std::string& gamePath, MCPacketFile& packets, MCFitIniFile& settings,
                      MCOptionalRef<MCFanCampaign::MCReader> reader = std::nullopt)
    {
        packets.SetMostLength(MostSaveFile);
        const int32_t opened = OpenIn(packets, gamePath, reader);
        packets.SetMostUnpacked(MostSavePacket);

        // One that can't be read is listed by its name (issue #25: the original read on in a file it couldn't open).
        if (opened != 0 || packets.SeekPacket(0) != 0 || OpenPacket(packets, settings, reader.has_value()) != 0)
        {
            SDL_Log("MCSaves: the save %s can't be read", gamePath.c_str());
            return false;
        }

        return true;
    }

    /// <summary>Port-only (SPEC-mods.md): the same from the save's bytes <paramref name="image"/>.</summary>
    bool OpenSettingsIn(std::string_view name, std::span<const uint8_t> image, MCPacketFile& packets,
                        MCFitIniFile& settings)
    {
        if (packets.OpenImage(name, {image.begin(), image.end()}) != 0)
        {
            return false;
        }

        packets.SetMostUnpacked(MostSavePacket);
        return packets.SeekPacket(0) == 0 && OpenPacket(packets, settings, true) == 0;
    }

    /// <summary>How many units a save's force has under <paramref name="block"/>'s <paramref name="count"/> (0 for none).</summary>
    int32_t ForceCount(MCFitIniFile& settings, std::string_view block, std::string_view count)
    {
        return settings.SeekBlock(block) == 0 ? settings.Read<int32_t>(count).value_or(0) : 0;
    }

    /// <summary>
    /// <paramref name="settings"/>' entry <paramref name="name"/> in its block <paramref name="block"/>; none without the
    /// block. (A default MCFitResult holds a 0: a save cut short before its points read as one with 0 RP.)
    /// </summary>
    template <MCFitValue T> MCFitResult<T> ReadIn(MCFitIniFile& settings, std::string_view block, std::string_view name)
    {
        if (settings.SeekBlock(block) != 0)
        {
            return std::unexpected(MCFitError::BlockNotFound);
        }

        return settings.Read<T>(name);
    }

    /// <summary>Port-only (SPEC-mission-save.md): the battle the save of <paramref name="settings"/> was made in, if it was.</summary>
    std::optional<MCSaves::MCInMission> InMissionOf(MCFitIniFile& settings)
    {
        return MCMissionSave::ReadHeader(settings).transform(
            [](const MCMissionSave::MCHeader& header)
            {
                return MCSaves::MCInMission{.Scenario = header.Scenario,
                                            .Operation = header.Operation,
                                            .Number = header.Number,
                                            .Title = header.Title,
                                            .Solo = header.SoloFile,
                                            .Time = header.Time,
                                            .Force = header.Force,
                                            .Quick = header.Quick};
            });
    }

    /// <summary>A save's mission number (its General block's) and its points (its ResourcePoints block's).</summary>
    std::pair<MCFitResult<int32_t>, MCFitResult<uint32_t>> MissionAndPoints(MCFitIniFile& settings)
    {
        return {ReadIn<int32_t>(settings, "General", "MissionNumber"),
                ReadIn<uint32_t>(settings, "ResourcePoints", "numPoints")};
    }
}

void MCSaves::MarkOpening(std::vector<MCScenario>& scenarios, MCCampaign campaign,
                          MCOptionalRef<MCFanCampaign::MCReader> reader)
{
    MCPacketFile packets;
    MCFitIniFile settings;
    const std::string startPath = GamePath(SavePath, StartFiles[static_cast<size_t>(campaign)], StartExtension);

    if (scenarios.empty() || !OpenSettings(startPath, packets, settings, reader))
    {
        return;
    }

    if (const MCFitResult<int32_t> mission = MissionAndPoints(settings).first;
        mission.has_value() && *mission >= 0 && static_cast<size_t>(*mission) < scenarios.size())
    {
        scenarios[static_cast<size_t>(*mission)].Opens = true;
    }
    else
    {
        SDL_Log("MCSaves: the start file %s opens on none of its campaign's %zu missions", startPath.c_str(),
                scenarios.size());
    }
}

auto MCSaves::ReadSettings(const std::string& gamePath) -> std::optional<MCSettings>
{
    MCPacketFile packets;
    MCFitIniFile settings;

    if (!OpenSettings(gamePath, packets, settings))
    {
        return std::nullopt;
    }

    const int32_t planet = ReadIn<int32_t>(settings, "Planet", "Setting").value_or(0);
    const auto [mission, points] = MissionAndPoints(settings);

    if (planet < 0 || static_cast<size_t>(planet) >= MasterFiles.size())
    {
        SDL_Log("MCSaves: the save %s names campaign %d, which the game doesn't have", gamePath.c_str(), planet);
        return std::nullopt;
    }

    if (!mission.has_value() || !points.has_value())
    {
        SDL_Log("MCSaves: the save %s names no mission or no points", gamePath.c_str());
        return std::nullopt;
    }

    return MCSettings{.Campaign = static_cast<MCCampaign>(planet),
                      .MissionNumber = *mission,
                      .ResourcePoints = *points,
                      .Record = MCFanCampaign::ReadSaveRecord(settings),
                      .AllTech = ReadIn<int32_t>(settings, "General", MCLogistics::AllTechEntry).value_or(0) != 0,
                      .GamesOwn = ReadIn<int32_t>(settings, "General", GamesOwnEntry).value_or(0) != 0,
                      .InMission = InMissionOf(settings),
                      .Mods = MCMods::ReadSaveRecord(settings)};
}

bool MCSaves::MCSave::IsQuick() const
{
    return InMission.has_value() && InMission->Quick;
}

bool MCSaves::MadeInMission(std::string_view name, const std::optional<std::string>& package) const
{
    std::optional<MCFanCampaign::MCReader> reader = ReaderOf(package);
    MCPacketFile packets;
    MCFitIniFile settings;

    if (OpenSettings(SaveFile(name), packets, settings, MCOptionalOf(reader.has_value() ? &*reader : nullptr)))
    {
        return InMissionOf(settings).has_value();
    }

    const MCOptionalRef<const MCSave> save = Find(name, package);
    return save.has_value() && save->get().InMission.has_value();
}

std::string MCSaves::QuickName(MCCampaign campaign, const std::optional<std::string>& solo)
{
    if (solo.has_value())
    {
        return std::format("{} ({})", QuickSlot, *solo);
    }

    return campaign == MCCampaign::Original ? std::string(QuickSlot)
                                            : std::format("{} ({})", QuickSlot, CampaignShortName(campaign));
}

std::optional<std::string> MCSaves::InQuickSlot(const std::string& slot)
{
    const std::vector<std::string> names = QuickNames(slot);
    const auto found = std::ranges::find_if(names, [](const std::string& name)
                                            { return FileExists(SaveFile(name)) && HoldsQuickSave(SaveFile(name)); });
    return found != names.end() ? std::optional(*found) : std::nullopt;
}

std::optional<MCSaves::MCQuickSlotSave> MCSaves::InQuickSlotSave(const std::string& slot)
{
    const std::optional<std::string> name = InQuickSlot(slot);
    const std::optional<MCSettings> settings = name.has_value() ? ReadSettings(SaveFile(*name)) : std::nullopt;

    if (!settings.has_value() || !settings->InMission.has_value())
    {
        return std::nullopt;
    }

    // Its date as LOAD GAME says it; none when the file's time can't be told.
    std::error_code error;
    const std::filesystem::file_time_type written =
        std::filesystem::last_write_time(MCFileSystem::Resolve(SaveFile(*name)), error);

    if (error)
    {
        SDL_Log("MCSaves: the quick save %s's time can't be told (%s)", name->c_str(), error.message().c_str());
    }

    const MCInMission& battle = *settings->InMission;
    MCSave save{.Name = *name,
                .Read = true,
                .Campaign = settings->Campaign,
                .When = MCWhen::InMission,
                .Operation = battle.Operation,
                .Mission = battle.Number,
                .MissionName = battle.Title,
                .Scenario = battle.Scenario,
                .Saved = error ? 0 : TimeOf(written),
                .InMission = battle};
    return MCQuickSlotSave{.Save = std::move(save), .Settings = *settings};
}

bool MCSaves::HoldsQuickSave(const std::string& gamePath)
{
    const std::optional<MCSettings> settings = ReadSettings(gamePath);
    return settings.has_value() && settings->InMission.has_value() && settings->InMission->Quick;
}

bool MCSaves::IsGamesName(std::string_view name)
{
    const std::string lowered = Lowered(name);
    const std::string quick = Lowered(QuickSlot);

    if (lowered.starts_with(quick))
    {
        // Alone, with a campaign's or a single mission's name after it, or with a number.
        const std::string_view rest = std::string_view(lowered).substr(quick.size());

        if (rest.starts_with(" (") || IsNumberOrNone(rest))
        {
            return true;
        }
    }

    // Whatever its letters' case, as its file is found whatever its case.
    const auto numbered = [&lowered](uint32_t format)
    { return NumbersBy(lowered, Lowered(LoadGameString(format, SaveNameLength))).has_value(); };
    return std::ranges::any_of(BeforeNames, numbered) || std::ranges::any_of(AfterNames, numbered);
}

std::string MCSaves::GamesOwnName(const std::string& name)
{
    const auto someones = [&name](const std::string& taken)
    {
        if (!FileExists(SaveFile(taken)))
        {
            return false;
        }

        // One that can't be read now (held by another program) may be anyone's. A campaign's save by the name itself is
        // the game's, as it ever was; by a number, only one that says so.
        const std::optional<MCSettings> settings = ReadSettings(SaveFile(taken));
        return !settings.has_value() || settings->InMission.has_value() || (taken != name && !settings->GamesOwn);
    };

    std::string own = name;

    for (int32_t number = 2; someones(own); number++)
    {
        own = Numbered(name, number);
    }

    return own;
}

auto MCSaves::ReadScenarios(std::string_view master, MCOptionalRef<MCFanCampaign::MCReader> reader)
    -> std::vector<MCScenario>
{
    std::vector<MCScenario> scenarios = OpenScenarios(master, reader).value_or(std::vector<MCScenario>{});

    // Port-only (SPEC-campaigns.md): the leading scenarios whose mission file the data hasn't marked, up to the first it
    // has (one file opened for most campaigns).
    for (MCScenario& scenario : scenarios)
    {
        MCFile file;

        if (OpenIn(file, GamePath(MissionPath, scenario.File, MissionExtension), reader) == 0)
        {
            break;
        }

        scenario.Absent = true;
    }

    return scenarios;
}

std::string MCSaves::FirstOf(const std::vector<MCScenario>& scenarios)
{
    const std::optional<size_t> first = FirstAt(scenarios);
    return first.has_value() ? scenarios[*first].File : std::string();
}

std::optional<size_t> MCSaves::FirstAt(const std::vector<MCScenario>& scenarios)
{
    if (const auto opens = std::ranges::find(scenarios, true, &MCScenario::Opens); opens != scenarios.end())
    {
        return static_cast<size_t>(opens - scenarios.begin());
    }

    const auto first = std::ranges::find(scenarios, false, &MCScenario::Absent);

    // None there (a test's data without mission files): the first listed, as the master names it.
    if (first != scenarios.end())
    {
        return static_cast<size_t>(first - scenarios.begin());
    }

    return scenarios.empty() ? std::nullopt : std::optional<size_t>(0);
}

SDL_Time MCSaves::TimeOf(std::filesystem::file_time_type written)
{
    // The file clock's epoch is the library's own: measured from now on both clocks.
    const auto sinceNow = written - std::filesystem::file_time_type::clock::now();
    const auto atSystem =
        std::chrono::system_clock::now() + std::chrono::duration_cast<std::chrono::system_clock::duration>(sinceNow);
    return std::chrono::duration_cast<std::chrono::nanoseconds>(atSystem.time_since_epoch()).count();
}

auto MCSaves::OpenScenarios(std::string_view master, MCOptionalRef<MCFanCampaign::MCReader> reader)
    -> std::expected<std::vector<MCScenario>, int32_t>
{
    MCFitIniFile file;
    const std::string gamePath = GamePath(MissionPath, master, MissionExtension);
    const int32_t opened = OpenIn(file, gamePath, reader);

    // Port-only (the WIP 15 review): read as the load reads it (MCMission::ReloadCampaign), its blocks all there, so
    // SOLO MISSIONS lists no campaign file the load can't play as one it can.
    const std::expected<MCMissionLists, int32_t> lists =
        opened == 0 ? MCMission::ReadMissionLists(file, true, false) : std::unexpected(opened);

    if (!lists.has_value())
    {
        SDL_Log("MCSaves: the master mission file %s can't be read (%d)", gamePath.c_str(), lists.error());
        return std::unexpected(lists.error());
    }

    std::vector<MCScenario> scenarios;

    for (const std::string& name : lists->Scenarios)
    {
        scenarios.push_back(MCScenario{.File = name});
    }

    // Those past its LastScenario aren't played: the campaign ends there (MCMission::Run).
    for (size_t index = lists->LastScenario.has_value() ? size_t{*lists->LastScenario} + 1 : scenarios.size();
         index < scenarios.size(); index++)
    {
        scenarios[index].InCampaign = false;
    }

    if (file.SeekBlock("OpInfo") == 0)
    {
        for (size_t index = 0; index < scenarios.size(); index++)
        {
            scenarios[index].Operation = file.Read<int32_t>(std::format("Scenario{}Operation", index)).value_or(0);
            scenarios[index].Mission = file.Read<int32_t>(std::format("Scenario{}Mission", index)).value_or(0);
            scenarios[index].OperationName = MCWindows1252::Utf8Of(
                file.Read<std::string>(std::format("Scenario{}OperationName", index)).value_or(std::string()));
        }
    }

    return scenarios;
}

MCSaves& MCSaves::Game()
{
    static MCSaves saves;
    return saves;
}

bool MCSaves::MCSeen::Same(const MCSeen& other) const
{
    return Name == other.Name && InUserFolder == other.InUserFolder && InGameFolder == other.InGameFolder &&
           File == other.File && Size == other.Size && Written == other.Written && Package == other.Package &&
           Removed == other.Removed && Stamp == other.Stamp;
}

auto MCSaves::LookIn(const std::string& folder, const std::vector<MCSeen>& known,
                     std::vector<MCLookedCampaign> campaigns) -> MCLooked
{
    MCLooked looked{.Folder = folder};
    looked.Solos = !MCFileSystem::FindFileSources(GamePath(folder, "*", SoloExtension)).empty();

    // Port-only (SPEC-campaigns.md): each campaign's saves, the data in play's as the game's files find them, another's
    // through its reader (a fan campaign's in its writes, the release's in the user and game folders).
    for (MCLookedCampaign& campaign : campaigns)
    {
        const MCOptionalRef<MCFanCampaign::MCReader> reader = MCOptionalOf(campaign.Reader);

        // Port-only (the r16 review): its campaigns' scenarios not kept yet, read here rather than by CAMPAIGNS' fill on
        // the game's thread (each package's archives opened for its master mission file).
        for (size_t slot = 0; reader.has_value() && slot < Campaigns; slot++)
        {
            if (campaign.Unread[slot])
            {
                std::vector<MCScenario> scenarios = ReadScenarios(MasterFiles[slot], reader);
                MarkOpening(scenarios, static_cast<MCCampaign>(slot), reader);
                campaign.Scenarios[slot] = std::move(scenarios);
            }
        }

        const std::string pattern = GamePath(folder, "*", SaveExtension);
        const uint64_t readBefore = looked.Reads;

        for (const MCFoundFile& found :
             reader.has_value() ? reader->get().FindFileSources(pattern) : MCFileSystem::FindFileSources(pattern))
        {
            MCSeen seen{.Name = MCFileSystem::ToUtf8(MCFileSystem::FromUtf8(found.Name).stem()),
                        .InUserFolder = found.InUserFolder,
                        .InGameFolder = found.InGameFolder,
                        .Package = campaign.Package,
                        .Removed = campaign.Removed,
                        .Stamp = campaign.Stamp};
            const std::string gamePath = GamePath(folder, seen.Name, SaveExtension);
            seen.File = reader.has_value() ? reader->get().Resolve(gamePath) : MCFileSystem::Resolve(gamePath);

            // Port-only (Redux HD): a file the game's path for its name doesn't name (a Mac save renamed with a backslash
            // in it, "\Kaio.sav", whose path reads as Kaio.sav's) is left off, so nothing reads, loads or deletes another
            // save in its name.
            if (Lowered(MCFileSystem::ToUtf8(seen.File.filename())) != Lowered(found.Name))
            {
                SDL_Log("MCSaves: the save file %s is left off: its name reads as %s's", found.Name.c_str(),
                        MCFileSystem::ToUtf8(seen.File).c_str());
                continue;
            }

            std::error_code error;
            seen.Size = std::filesystem::file_size(seen.File, error);

            if (!error)
            {
                seen.Written = std::filesystem::last_write_time(seen.File, error);
            }

            if (error)
            {
                SDL_Log("MCSaves: the save %s's size and time can't be told (%s)",
                        MCFileSystem::ToUtf8(seen.File).c_str(), error.message().c_str());
                seen.Size = 0;
                seen.Written = {};
            }
            else
            {
                seen.Saved = TimeOf(seen.Written);
            }

            // A save whose file is as it was is as it was read.
            if (const auto was = std::ranges::find_if(known, [&](const MCSeen& entry) { return entry.Same(seen); });
                was != known.end())
            {
                seen.Saved = was->Saved;
                seen.Settings = was->Settings;
            }
            else
            {
                // Another campaign's save by where its file is: the game's paths lead into the data in play.
                seen.Settings = ReadSettings(reader.has_value() ? MCFileSystem::ToUtf8(seen.File) : gamePath);
                looked.Reads++;
            }

            looked.Saves.push_back(std::move(seen));
        }

        // Its archives opened here, off the game's thread, for its saves' missions' names (TakeIn's).
        if (reader.has_value() && !campaign.Removed && looked.Reads > readBefore)
        {
            reader->get().OpenArchives();
        }
    }

    looked.Campaigns = std::move(campaigns);
    return looked;
}

auto MCSaves::CampaignsToLook() -> std::vector<MCLookedCampaign>
{
    std::vector<MCLookedCampaign> campaigns{InPlayCampaign()};
    const std::optional<std::string> inPlay = MCFanCampaign::InPlayId();

    if (inPlay.has_value())
    {
        MCLookedCampaign& release =
            campaigns.emplace_back(MCLookedCampaign{.Reader = std::make_shared<MCFanCampaign::MCReader>(std::nullopt)});
        MarkUnread(release, {true, true});
    }

    // Port-only (the r16 review): the game folder's packages looked at once, every reader made from that (each looked
    // at them again: a folder's listing and a file's stat a package, for each package).
    const std::vector<MCFanCampaign::MCPackage> installed = MCFanCampaign::Installed(MCFileSystem::GameRoot());

    for (const MCFanCampaign::MCPackage& package : MCFanCampaign::KnownFrom(installed, MCFileSystem::UserRoot()))
    {
        if (package.Id == inPlay)
        {
            continue;
        }

        MCLookedCampaign& campaign = campaigns.emplace_back(
            MCLookedCampaign{.Package = package.Id,
                             .Name = package.Name,
                             .Stamp = package.Stamp,
                             .Removed = package.Removed,
                             .Reader = std::make_shared<MCFanCampaign::MCReader>(package.Id, installed)});

        if (!package.Removed)
        {
            std::array<bool, Campaigns> fills{};

            for (const MCFanCampaign::MCCampaign& slot : package.Campaigns)
            {
                fills[static_cast<size_t>(slot.Expansion ? MCCampaign::Expansion : MCCampaign::Original)] = true;
            }

            MarkUnread(campaign, fills);
        }
    }

    return campaigns;
}

void MCSaves::MarkUnread(MCLookedCampaign& campaign, const std::array<bool, Campaigns>& fills)
{
    // Looked up, not KeptFacts: that tells a change of the data once, which the look's taking in must hear (TakeIn).
    const auto found = _Facts.find(campaign.Package.value_or(std::string()));
    const bool current =
        found != _Facts.end() && found->second.Name == campaign.Name && found->second.Stamp == campaign.Stamp;

    for (size_t slot = 0; slot < Campaigns; slot++)
    {
        const bool kept =
            current && found->second.Scenarios[slot].has_value() && !found->second.Scenarios[slot]->empty();
        campaign.Unread[slot] = fills[slot] && !kept;
    }
}

auto MCSaves::InPlayCampaign() -> MCLookedCampaign
{
    const std::optional<MCFanCampaign::MCPlayed>& played = MCFanCampaign::InPlay();
    return played.has_value() ? MCLookedCampaign{.Package = played->Id, .Name = played->Name} : MCLookedCampaign{};
}

bool MCSaves::InPlay(const std::optional<std::string>& package)
{
    return MCFanCampaign::InPlayId() == package;
}

std::optional<MCFanCampaign::MCReader> MCSaves::ReaderOf(const std::optional<std::string>& package)
{
    if (InPlay(package))
    {
        return std::nullopt;
    }

    return std::optional<MCFanCampaign::MCReader>(std::in_place, package);
}

auto MCSaves::KeptFacts(const MCLookedCampaign& campaign) -> MCFacts&
{
    DataChanged();
    MCFacts& facts = _Facts[campaign.Package.value_or(std::string())];

    // A package changed (another version got) since its data was read: read again. Port-only (the r16 review): by its
    // campaign.json's stamp too, so an update keeping its name (a mission added) isn't named from the old list.
    if (facts.Name != campaign.Name || facts.Stamp != campaign.Stamp)
    {
        facts = MCFacts{.Name = campaign.Name, .Stamp = campaign.Stamp};
    }

    return facts;
}

void MCSaves::TakeIn(MCLooked looked)
{
    _Reads += looked.Reads;
    _Looks++;

    // A look begun before the save folder changed (the tests' own) tells of the other folder: the next look tells.
    if (looked.Folder != SavePath)
    {
        return;
    }

    const bool dataChanged = DataChanged();

    // The scenarios it read kept, unless the data changed since it began (read from the data before).
    for (MCLookedCampaign& campaign : looked.Campaigns)
    {
        for (size_t slot = 0; !dataChanged && slot < Campaigns; slot++)
        {
            if (std::optional<std::vector<MCScenario>>& kept = KeptFacts(campaign).Scenarios[slot];
                campaign.Scenarios[slot].has_value() && (!kept.has_value() || kept->empty()))
            {
                kept = std::move(campaign.Scenarios[slot]);
            }
        }
    }

    const bool same = !dataChanged && looked.Folder == _SeenFolder && looked.Solos == _Solos &&
                      std::ranges::equal(looked.Saves, _Seen, [](const MCSeen& a, const MCSeen& b)
                                         { return a.Same(b) && a.Settings == b.Settings; });

    if (same)
    {
        return;
    }

    _Seen = std::move(looked.Saves);
    _SeenFolder = std::move(looked.Folder);
    _Solos = looked.Solos;
    _Saves.clear();

    for (const MCSeen& seen : _Seen)
    {
        MCSave& save = _Saves.emplace_back(MCSave{.Name = seen.Name,
                                                  .Saved = seen.Saved,
                                                  .InUserFolder = seen.InUserFolder,
                                                  .InGameFolder = seen.InGameFolder});

        save.Package = seen.Package;
        save.Removed = seen.Removed;

        // A damaged save is listed by its name alone, off CONTINUE and CAMPAIGNS (Latest).
        if (seen.Settings.has_value())
        {
            // Port-only (SPEC-campaigns.md): named from its own campaign's data, the data in play's or through its reader.
            const auto data = std::ranges::find_if(looked.Campaigns, [&](const MCLookedCampaign& campaign)
                                                   { return campaign.Package == seen.Package; });
            ReadSave(save, *seen.Settings,
                     data != looked.Campaigns.end() && !InPlay(seen.Package) ? *data : InPlayCampaign());
        }
    }

    std::ranges::stable_sort(_Saves, [](const MCSave& a, const MCSave& b)
                             { return a.Saved != b.Saved ? a.Saved > b.Saved : Lowered(a.Name) < Lowered(b.Name); });
    _Revision++;
}

void MCSaves::FinishLook()
{
    if (_Look == nullptr)
    {
        return;
    }

    const std::unique_ptr<MCLookJob> look = std::move(_Look);
    look->Thread.join();

    if (look->Writing.has_value())
    {
        const MCThen then = look->Looks ? MCThen::Look : MCThen::Nothing;
        _Written[std::to_underlying(then)] = WrittenOf(*look->Writing, look->Committed);
    }

    if (look->Looks)
    {
        TakeIn(std::move(look->Looked));
    }
}

void MCSaves::Refresh()
{
    FinishLook();
    TakeIn(LookIn(SavePath, _Seen, CampaignsToLook()));
}

void MCSaves::TakeLook()
{
    if (_Look == nullptr)
    {
        Refresh();
        return;
    }

    FinishLook();
}

void MCSaves::Look()
{
    if (_Look != nullptr)
    {
        return;
    }

    _Look = std::make_unique<MCLookJob>();
    MCLookJob& look = *_Look;
    look.Thread = std::jthread(
        [&look, folder = SavePath, known = _Seen, campaigns = CampaignsToLook()] mutable
        {
            look.Looked = LookIn(folder, known, std::move(campaigns));
            look.Done.store(true, std::memory_order_release);
        });
}

void MCSaves::Update()
{
    if (_Look != nullptr && _Look->Done.load(std::memory_order_acquire))
    {
        FinishLook();
    }
}

bool MCSaves::DataChanged()
{
    const std::array<std::filesystem::path, DataRoots> roots = {MCFileSystem::GameRoot(), MCFileSystem::LauncherRoot()};

    if (roots == _DataRoots)
    {
        return false;
    }

    _DataRoots = roots;
    _Facts.clear();
    return true;
}

auto MCSaves::ScenariosOf(MCCampaign campaign) -> const std::vector<MCScenario>&
{
    return ScenariosOf(campaign, InPlayCampaign());
}

auto MCSaves::ScenariosOf(MCCampaign campaign, const MCLookedCampaign& data) -> const std::vector<MCScenario>&
{
    std::optional<std::vector<MCScenario>>& scenarios = KeptFacts(data).Scenarios[static_cast<size_t>(campaign)];

    // Kept once read: one that can't be read yet (the game's data not found) is looked for again next time.
    if (!scenarios.has_value() || scenarios->empty())
    {
        scenarios = ReadScenarios(MasterFiles[static_cast<size_t>(campaign)], MCOptionalOf(data.Reader));
        MarkOpening(*scenarios, campaign, MCOptionalOf(data.Reader));
    }

    return *scenarios;
}

std::vector<std::string> MCSaves::FilesPlayed(const std::vector<MCScenario>& scenarios)
{
    std::vector<std::string> files;
    std::ranges::copy(scenarios | std::views::filter(&MCScenario::InCampaign) |
                          std::views::transform(&MCScenario::File),
                      std::back_inserter(files));
    return files;
}

void MCSaves::ReadSave(MCSave& save, const MCSettings& settings, const MCLookedCampaign& data)
{
    const size_t campaign = static_cast<size_t>(settings.Campaign);
    // Port-only (SPEC-campaigns.md): a removed package's data can't be read: its save by its name's numbers alone.
    static const std::vector<MCScenario> None;
    const std::vector<MCScenario>& scenarios = data.Removed ? None : ScenariosOf(settings.Campaign, data);
    save.Campaign = settings.Campaign;
    save.ResourcePoints = settings.ResourcePoints;
    save.AllTech = settings.AllTech;
    save.InMission = settings.InMission;
    save.Mods = settings.Mods;
    int32_t missionNumber = settings.MissionNumber;

    // Port-only (SPEC-campaigns.md): the mission a fan campaign's save names, where its campaign's installed version has
    // it. One it no longer has is listed by the save's name, and refused by its load.
    if (!data.Removed && settings.Record.has_value() && settings.Record->Package == data.Package)
    {
        const std::optional<int32_t> now =
            MCFanCampaign::MissionNow(FilesPlayed(scenarios), settings.MissionNumber, settings.Record->Mission);

        if (!now.has_value())
        {
            SDL_Log("MCSaves: the save %s's mission %s isn't in its campaign any more", save.Name.c_str(),
                    settings.Record->Mission.c_str());
            return;
        }

        missionNumber = *now;
    }

    // Port-only (SPEC-mission-save.md): one made in a battle names its mission itself.
    if (save.InMission.has_value())
    {
        save.When = MCWhen::InMission;
        save.OpensOperation = save.Operation = save.InMission->Operation;
        save.OpensMission = save.Mission = save.InMission->Number;
        save.MissionName = save.InMission->Title;
        save.OpensScenario = save.Scenario = save.InMission->Scenario;

        if (!data.Removed)
        {
            const MCNamed& named = NamedOf(save.Scenario, data);
            const auto listed = std::ranges::find(scenarios, Lowered(save.Scenario),
                                                  [](const MCScenario& entry) { return Lowered(entry.File); });
            save.OperationName =
                listed != scenarios.end() && !listed->OperationName.empty() ? listed->OperationName : named.Operation;
            save.OpensMap = save.Map = named.Map;
        }

        save.Read = true;
        return;
    }

    // The game's own saves name their mission (the one begun or played); a named save is the briefing's it was made at.
    std::optional<size_t> scenario;

    if (missionNumber >= 0 && static_cast<size_t>(missionNumber) < scenarios.size())
    {
        scenario = static_cast<size_t>(missionNumber);
        // Port-only (stage 7): the mission it opens on is its number's (an after save's, the next one).
        save.OpensOperation = scenarios[*scenario].Operation;
        save.OpensMission = scenarios[*scenario].Mission;
        save.OpensScenario = scenarios[*scenario].File;
    }

    const auto byNumbers = [&](MCWhen when, uint32_t format)
    {
        const std::optional<std::pair<int32_t, int32_t>> numbers =
            NumbersBy(save.Name, LoadGameString(format, SaveNameLength));

        if (!numbers.has_value())
        {
            return false;
        }

        save.When = when;
        const auto found =
            std::ranges::find_if(scenarios, [&](const MCScenario& entry)
                                 { return entry.Operation == numbers->first && entry.Mission == numbers->second; });

        if (found != scenarios.end())
        {
            scenario = static_cast<size_t>(found - scenarios.begin());
        }
        else if (data.Removed)
        {
            save.Operation = numbers->first;
            save.Mission = numbers->second;
        }

        return true;
    };

    if (!byNumbers(MCWhen::Before, BeforeNames[campaign]) && !byNumbers(MCWhen::After, AfterNames[campaign]))
    {
        save.When = MCWhen::Named;
    }

    // Port-only (SPEC-campaigns.md): its missions moved since it was made, the numbers in the game's own save's name are
    // another mission's now: it's before the mission it opens on, whichever it was named for.
    if (missionNumber != settings.MissionNumber)
    {
        scenario = static_cast<size_t>(missionNumber);
        save.When = save.When == MCWhen::Named ? MCWhen::Named : MCWhen::Before;
    }

    // A removed package's save: listed by its numbers, never loaded (Removed).
    if (data.Removed)
    {
        save.OpensOperation = save.Operation;
        save.OpensMission = save.Mission;
        save.Read = true;
        return;
    }

    if (!scenario.has_value())
    {
        SDL_Log("MCSaves: the save %s's mission %d isn't in its campaign", save.Name.c_str(), missionNumber);
        return;
    }

    NameMission(save, scenarios[*scenario], data);

    // A save whose number names no mission of its campaign opens on the one it names.
    if (save.OpensOperation == 0)
    {
        save.OpensOperation = save.Operation;
        save.OpensMission = save.Mission;
        save.OpensScenario = save.Scenario;
    }

    // Port-only (the Astra review's a4-9): the map of the mission it opens on too (CAMPAIGNS' picture), read here.
    save.OpensMap = save.OpensScenario == save.Scenario ? save.Map : NamedOf(save.OpensScenario, data).Map;
    save.Read = true;
}

void MCSaves::NameMission(MCSave& save, const MCScenario& scenario)
{
    NameMission(save, scenario, InPlayCampaign());
}

void MCSaves::NameMission(MCSave& save, const MCScenario& scenario, const MCLookedCampaign& data)
{
    save.Operation = scenario.Operation;
    save.Mission = scenario.Mission;
    save.Scenario = scenario.File;
    const MCNamed& named = NamedOf(scenario.File, data);
    save.OperationName = !scenario.OperationName.empty() ? scenario.OperationName : named.Operation;
    save.MissionName = named.Mission;
    save.Map = named.Map;
}

auto MCSaves::NamedOf(const std::string& scenario, const MCLookedCampaign& data) -> const MCNamed&
{
    auto [names, made] = KeptFacts(data).Named.try_emplace(Lowered(scenario));

    if (made)
    {
        MCMissionFacts facts = FactsOf(scenario, {}, MCOptionalOf(data.Reader));
        names->second = MCNamed{std::move(facts.Operation), std::move(facts.Mission), std::move(facts.Map)};
    }

    return names->second;
}

auto MCSaves::Unsaved(MCCampaign campaign, int32_t mission, uint32_t points) -> MCSave
{
    return Game().Named(campaign, mission, points, InPlayCampaign());
}

auto MCSaves::Unsaved(const MCMissionLaunch& launch, float time) -> MCSave
{
    MCSave save;
    Game().ReadSave(save,
                    MCSettings{.Campaign = static_cast<MCCampaign>(launch.Planet),
                               .MissionNumber = launch.Mission,
                               .ResourcePoints = static_cast<uint32_t>(std::max(launch.Points, 0)),
                               .AllTech = launch.AllTech,
                               .InMission = MCInMission{.Scenario = launch.Scenario,
                                                        .Operation = launch.Operation,
                                                        .Number = launch.Number,
                                                        .Title = launch.Title,
                                                        .Solo = launch.SoloFile,
                                                        .Time = time,
                                                        .Force = MCMissionSave::ForcePlace()}},
                    InPlayCampaign());
    return save;
}

auto MCSaves::ReleaseMission(MCCampaign campaign, std::optional<int32_t> mission) -> MCSave
{
    return CampaignMission(campaign, std::nullopt, mission);
}

auto MCSaves::CampaignMission(MCCampaign campaign, const std::optional<std::string>& package,
                              std::optional<int32_t> mission, std::string_view scenario) -> MCSave
{
    // The data in play, or the campaign's read through a reader of its own while another's plays.
    MCLookedCampaign data = InPlayCampaign();

    if (!InPlay(package))
    {
        const std::vector<MCFanCampaign::MCPackage> installed = package.has_value()
                                                                    ? MCFanCampaign::Installed(MCFileSystem::GameRoot())
                                                                    : std::vector<MCFanCampaign::MCPackage>();
        const std::optional<MCLookedCampaign> looked = LookedOf(package, installed);

        if (!looked.has_value())
        {
            SDL_Log("MCSaves: %s's missions can't be named: the game folder hasn't its package", package->c_str());
            return MCSave{.Campaign = campaign, .When = MCWhen::Before};
        }

        data = *looked;
        data.Reader = std::make_shared<MCFanCampaign::MCReader>(package, installed);
    }

    MCSaves& saves = Game();

    if (mission.has_value() && !scenario.empty())
    {
        const std::optional<int32_t> now =
            MCFanCampaign::MissionNow(FilesPlayed(saves.ScenariosOf(campaign, data)), *mission, scenario);

        // One an update of its package took out is no other mission: its load refuses the save (ReadSave says it so too).
        if (!now.has_value())
        {
            SDL_Log("MCSaves: mission %.*s isn't in its campaign any more", static_cast<int>(scenario.size()),
                    scenario.data());
            return MCSave{.Campaign = campaign, .When = MCWhen::Before};
        }

        mission = now;
    }

    if (!mission.has_value())
    {
        const std::optional<size_t> first = FirstAt(saves.ScenariosOf(campaign, data));

        if (!first.has_value())
        {
            SDL_Log("MCSaves: the %s's master mission file names no mission",
                    std::string(CampaignName(campaign)).c_str());
            return MCSave{.Campaign = campaign, .When = MCWhen::Before};
        }

        mission = static_cast<int32_t>(*first);
    }

    MCSave save = saves.Named(campaign, *mission, 0, data);
    save.When = MCWhen::Before;
    return save;
}

auto MCSaves::Named(MCCampaign campaign, int32_t mission, uint32_t points, const MCLookedCampaign& data) -> MCSave
{
    MCSave save{.Campaign = campaign, .When = MCWhen::Named, .ResourcePoints = points};
    const std::vector<MCScenario>& scenarios = ScenariosOf(campaign, data);

    if (mission < 0 || static_cast<size_t>(mission) >= scenarios.size())
    {
        SDL_Log("MCSaves: the campaign's mission %d isn't in its master mission file", mission);
        return save;
    }

    NameMission(save, scenarios[static_cast<size_t>(mission)], data);
    save.OpensOperation = save.Operation;
    save.OpensMission = save.Mission;
    save.OpensScenario = save.Scenario;
    save.OpensMap = save.Map;
    save.Read = true;
    return save;
}

size_t MCSaves::MissionsOf(MCCampaign campaign)
{
    return static_cast<size_t>(std::ranges::count_if(ScenariosOf(campaign), &MCScenario::InCampaign));
}

std::string MCSaves::FirstScenarioOf(MCCampaign campaign)
{
    return FirstOf(ScenariosOf(campaign));
}

size_t MCSaves::MissionsOf(MCCampaign campaign, const std::optional<std::string>& package)
{
    return static_cast<size_t>(std::ranges::count_if(ScenariosOf(campaign, package), &MCScenario::InCampaign));
}

std::string MCSaves::FirstScenarioOf(MCCampaign campaign, const std::optional<std::string>& package)
{
    return FirstOf(ScenariosOf(campaign, package));
}

std::string MCSaves::FirstScenarioOf(MCCampaign campaign, const std::optional<std::string>& package,
                                     const std::vector<MCFanCampaign::MCPackage>& installed)
{
    return FirstOf(ScenariosOf(campaign, package, installed));
}

auto MCSaves::ScenariosOf(MCCampaign campaign, const std::optional<std::string>& package)
    -> const std::vector<MCScenario>&
{
    return ScenariosOf(campaign, package,
                       package.has_value() && !InPlay(package) ? MCFanCampaign::Installed(MCFileSystem::GameRoot())
                                                               : std::vector<MCFanCampaign::MCPackage>());
}

auto MCSaves::ScenariosOf(MCCampaign campaign, const std::optional<std::string>& package,
                          const std::vector<MCFanCampaign::MCPackage>& installed) -> const std::vector<MCScenario>&
{
    if (InPlay(package))
    {
        return ScenariosOf(campaign);
    }

    std::optional<MCLookedCampaign> data = LookedOf(package, installed);

    if (!data.has_value())
    {
        static const std::vector<MCScenario> None;
        return None;
    }

    // Read once, then kept (KeptFacts): the reader made only when they aren't.
    if (const std::optional<std::vector<MCScenario>>& kept = KeptFacts(*data).Scenarios[static_cast<size_t>(campaign)];
        !kept.has_value() || kept->empty())
    {
        data->Reader = std::make_shared<MCFanCampaign::MCReader>(package, installed);
    }

    return ScenariosOf(campaign, *data);
}

auto MCSaves::LookedOf(const std::optional<std::string>& package,
                       const std::vector<MCFanCampaign::MCPackage>& installed) -> std::optional<MCLookedCampaign>
{
    MCLookedCampaign data{.Package = package};

    if (!package.has_value())
    {
        return data;
    }

    const auto found = std::ranges::find(installed, *package, &MCFanCampaign::MCPackage::Id);

    if (found == installed.end())
    {
        return std::nullopt;
    }

    data.Name = found->Name;
    data.Stamp = found->Stamp;
    return data;
}

auto MCSaves::ReadSolo(std::string name, MCOptionalRef<MCFanCampaign::MCReader> reader) -> MCSolo
{
    // Port-only (Redux HD): each step that stops it named, with the file it looked for, so its row says why (a
    // player's copies under other names, 28 Nov: listed by their files' names, nothing saying why).
    MCSolo solo{.Name = name,
                .Stop = {.Fault = MCSoloFault::Unreadable, .File = name + std::string(SoloExtension)},
                .MissionName = name};
    MCPacketFile packets;
    MCFitIniFile settings;
    const std::string soloPath = GamePath(SavePath, solo.Name, SoloExtension);
    solo.Files.push_back(soloPath);

    if (!OpenSettings(soloPath, packets, settings, reader))
    {
        return solo;
    }

    const auto [missionNumber, points] = MissionAndPoints(settings);

    if (!missionNumber.has_value() || !points.has_value())
    {
        SDL_Log("MCSaves: the single mission %s names no mission or no points", soloPath.c_str());
        return solo;
    }

    // Its campaign of one mission, as the game loads it (MCLogistics::ReadCampaignStart's "campaign" and its name).
    const std::string master = std::format("{}{}", SoloMasterPrefix, solo.Name);
    const std::string masterFile = master + std::string(MissionExtension);
    solo.Files.push_back(GamePath(MissionPath, master, MissionExtension));
    const std::expected<std::vector<MCScenario>, int32_t> scenarios = OpenScenarios(master, reader);

    // A campaign file listing no scenario (which the load can't read) doesn't have its mission.
    if (!scenarios.has_value() && scenarios.error() != MCMission::EmptyList)
    {
        solo.Stop = {
            .Fault = MCSoloFault::NoCampaign, .File = masterFile, .Missing = scenarios.error() == FILE_NOT_FOUND};
        return solo;
    }

    const size_t listed = scenarios.has_value() ? scenarios->size() : 0;

    if (*missionNumber < 0 || static_cast<size_t>(*missionNumber) >= listed)
    {
        SDL_Log("MCSaves: the single mission %s names mission %d, past its campaign file %s's %zu", soloPath.c_str(),
                *missionNumber, masterFile.c_str(), listed);
        solo.Stop = {.Fault = MCSoloFault::MissionPast, .File = masterFile};
        return solo;
    }

    solo.ResourcePoints = *points;
    solo.Units = ForceCount(settings, "Mechs", "NumMechs") + ForceCount(settings, "AssMechs", "NumAssMechs") +
                 ForceCount(settings, "Vehicles", "NumVehicles") +
                 ForceCount(settings, "AssVehicles", "NumAssVehicles");
    const std::string& scenario = (*scenarios)[static_cast<size_t>(*missionNumber)].File;
    solo.Files.push_back(GamePath(MissionPath, scenario, MissionExtension));
    MCMissionFacts facts = FactsOf(scenario, solo.Name, reader);
    solo.Scenario = scenario;
    solo.Script = std::move(facts.Script);
    solo.Map = std::move(facts.Map);
    solo.Stop = std::move(facts.Stop);

    // Port-only (the Astra review's a4-3): one that would play needs the script its load starts it with.
    if (solo.Plays())
    {
        if (std::optional<MCSoloStop> stop = ScriptStop(scenario, solo.Script, reader); stop.has_value())
        {
            solo.Stop = std::move(*stop);
        }
    }

    solo.Briefing = std::move(facts.Briefing);
    solo.Tons = facts.Tons;

    if (!solo.Briefing.empty())
    {
        solo.Files.push_back(GamePath(MissionPath, solo.Briefing));
    }

    // Named as its briefing heads it (with no title in 1998's layout it plays all the same, named by its briefing's
    // first heading, else by its file's); one whose briefing can't be read, by its file's.
    if (!facts.Title.empty())
    {
        solo.MissionName = std::move(facts.Title);
    }

    return solo;
}

auto MCSaves::ScriptsStop(const MCSolo& solo, std::optional<std::string> package) -> std::optional<MCSoloStop>
{
    MCFanCampaign::MCReader data(std::move(package));
    std::optional<MCScriptFault> fault = MCCheckMissionScripts(
        solo.Scenario, MCMissionStart::Mission,
        [&data](std::string_view fileName)
        {
            const std::optional<std::vector<uint8_t>> bytes = data.Read(fileName);
            return bytes.has_value() ? std::optional(std::string(bytes->begin(), bytes->end())) : std::nullopt;
        });

    if (!fault.has_value())
    {
        return std::nullopt;
    }

    return MCSoloStop{.Fault = MCSoloFault::BadScript, .File = fault->File, .Script = std::move(fault)};
}

auto MCSaves::SoloOf(std::string_view master) -> std::string
{
    const bool named = master.size() > SoloMasterPrefix.size() &&
                       Lowered(master.substr(0, SoloMasterPrefix.size())) == Lowered(SoloMasterPrefix);
    return named ? std::string(master.substr(SoloMasterPrefix.size())) : std::string();
}

const std::vector<MCSaves::MCSave>& MCSaves::All() const
{
    return _Saves;
}

std::vector<std::reference_wrapper<const MCSaves::MCSave>> MCSaves::Of(std::optional<MCCampaign> campaign) const
{
    return Of(campaign, MCFanCampaign::InPlayId());
}

std::vector<std::reference_wrapper<const MCSaves::MCSave>> MCSaves::Of(std::optional<MCCampaign> campaign,
                                                                       const std::optional<std::string>& package) const
{
    std::vector<std::reference_wrapper<const MCSave>> saves;

    for (const MCSave& save : _Saves)
    {
        // A save that can't be read is every campaign's: it can be deleted wherever it's listed.
        if (save.Package == package && !save.IsSolo() &&
            (!campaign.has_value() || !save.Read || save.Campaign == *campaign))
        {
            saves.emplace_back(save);
        }
    }

    return saves;
}

auto MCSaves::OfSolos() const -> std::vector<std::reference_wrapper<const MCSave>>
{
    auto solos = _Saves | std::views::filter(&MCSave::IsSolo);
    return {solos.begin(), solos.end()};
}

auto MCSaves::OfSolo(std::string_view solo, const std::optional<std::string>& package) const
    -> std::vector<std::reference_wrapper<const MCSave>>
{
    std::vector<std::reference_wrapper<const MCSave>> saves = OfSolos();
    std::erase_if(saves, [&](const MCSave& save)
                  { return save.Package != package || Lowered(*save.InMission->Solo) != Lowered(solo); });
    return saves;
}

MCOptionalRef<const MCSaves::MCSave> MCSaves::Latest(std::optional<MCCampaign> campaign) const
{
    return Latest(campaign, MCFanCampaign::InPlayId());
}

MCOptionalRef<const MCSaves::MCSave> MCSaves::Latest(std::optional<MCCampaign> campaign,
                                                     const std::optional<std::string>& package) const
{
    const auto found =
        std::ranges::find_if(_Saves,
                             [&](const MCSave& save)
                             {
                                 return save.Read && !save.Removed && save.Package == package &&
                                        (!campaign.has_value() || (save.Campaign == *campaign && !save.IsSolo()));
                             });
    return found != _Saves.end() ? MCOptionalRef<const MCSave>(*found) : std::nullopt;
}

MCOptionalRef<const MCSaves::MCSave> MCSaves::LatestOfAll() const
{
    const auto found = std::ranges::find_if(_Saves, [](const MCSave& save) { return save.Read && !save.Removed; });
    return found != _Saves.end() ? MCOptionalRef<const MCSave>(*found) : std::nullopt;
}

MCOptionalRef<const MCSaves::MCSave> MCSaves::Find(std::string_view name) const
{
    return Find(name, MCFanCampaign::InPlayId());
}

MCOptionalRef<const MCSaves::MCSave> MCSaves::Find(std::string_view name,
                                                   const std::optional<std::string>& package) const
{
    const std::string wanted = Lowered(name);
    const auto found = std::ranges::find_if(_Saves, [&](const MCSave& save)
                                            { return save.Package == package && Lowered(save.Name) == wanted; });
    return found != _Saves.end() ? MCOptionalRef<const MCSave>(*found) : std::nullopt;
}

auto MCSaves::WrittenOver(std::string_view name) const -> MCWrittenOver
{
    if (const MCOptionalRef<const MCSave> listed = Find(name); listed.has_value())
    {
        return {.Exists = true, .Listed = listed};
    }

    if (!CanName(name) || !FileExists(SaveFile(name)))
    {
        return {};
    }

    const std::filesystem::path file = MCFileSystem::Resolve(SaveFile(name));

    for (const MCSeen& seen : _Seen | std::views::filter([](const MCSeen& entry) { return InPlay(entry.Package); }))
    {
        std::error_code error;

        if (std::filesystem::equivalent(seen.File, file, error))
        {
            return {.Exists = true, .Listed = Find(seen.Name)};
        }

        if (error)
        {
            SDL_Log("MCSaves: the save %s can't be told from %s (%s)", MCFileSystem::ToUtf8(seen.File).c_str(),
                    MCFileSystem::ToUtf8(file).c_str(), error.message().c_str());
        }
    }

    return {.Exists = true};
}

bool MCSaves::Delete(std::string_view name)
{
    return Delete(name, MCFanCampaign::InPlayId());
}

bool MCSaves::Delete(std::string_view name, const std::optional<std::string>& package)
{
    // Port-only (Redux HD): a name with a folder's mark in it names another save's file (the list leaves such files
    // off).
    if (name.find_first_of(FolderMarks) != std::string_view::npos)
    {
        SDL_Log("MCSaves: the save %.*s isn't deleted: its name names another file", static_cast<int>(name.size()),
                name.data());
        return false;
    }

    // The original cleared the file's read-only attribute first. Port-only (SPEC-campaigns.md): another campaign's save
    // where its campaign keeps it.
    const std::string file = SaveFile(name);
    const bool removed = !InPlay(package) ? MCFanCampaign::MCReader(package).RemoveSave(file)
                         : _Remove        ? _Remove(file)
                                          : MCFileSystem::RemoveSave(file);

    if (!removed)
    {
        SDL_Log("MCSaves: the save %.*s couldn't be deleted", static_cast<int>(name.size()), name.data());
        return false;
    }

    // Port-only (Redux HD): taken off the list as it goes (a look under way taken in first), the folder not looked at
    // again in DELETE's press.
    FinishLook();
    const std::string deleted = Lowered(name);
    std::erase_if(_Seen, [&](const MCSeen& seen) { return seen.Package == package && Lowered(seen.Name) == deleted; });
    std::erase_if(_Saves, [&](const MCSave& save) { return save.Package == package && Lowered(save.Name) == deleted; });
    _Revision++;
    return true;
}

bool MCSaves::HasRoom() const
{
    if (_Room)
    {
        return _Room() >= RoomForASave;
    }

    std::error_code error;
    const std::filesystem::path root =
        MCFileSystem::UserRoot().empty() ? MCFileSystem::GameRoot() : MCFileSystem::UserRoot();
    const std::filesystem::space_info space = std::filesystem::space(root, error);

    if (error)
    {
        SDL_Log("MCSaves: the room on %s's disk can't be told (%s)", MCFileSystem::ToUtf8(root).c_str(),
                error.message().c_str());
        return true;
    }

    return space.available >= RoomForASave;
}

MCSaves::MCWritten MCSaves::Write(std::string_view name)
{
    if (const std::optional<MCWritten> refused = BeginWrite(name); refused.has_value())
    {
        return *refused;
    }

    FinishLook();
    return WriteEnded().value_or(MCWritten::Failed);
}

std::optional<MCSaves::MCWritten> MCSaves::Refusal(std::string_view name) const
{
    if (!CanName(name))
    {
        SDL_Log("MCSaves: '%.*s' can't name a save's file", static_cast<int>(name.size()), name.data());
        return MCWritten::BadName;
    }

    if (!HasRoom())
    {
        SDL_Log("MCSaves: no room on the disk to save %.*s", static_cast<int>(name.size()), name.data());
        return MCWritten::DiskFull;
    }

    return std::nullopt;
}

std::optional<MCSaves::MCWritten> MCSaves::Refusal(std::string_view name, const MCMissionSaveFile& save) const
{
    if (!save.Misfits.empty())
    {
        SDL_Log("MCSaves: the battle isn't saved as %.*s: a load would refuse it (%zu values, named above)",
                static_cast<int>(name.size()), name.data(), save.Misfits.size());
        return MCWritten::Failed;
    }

    return Refusal(name);
}

std::optional<MCSaves::MCWritten> MCSaves::BeginWrite(std::string_view name)
{
    if (const std::optional<MCWritten> refused = Refusal(name); refused.has_value())
    {
        return refused;
    }

    // A look under way taken in first.
    FinishLook();
    _Written[std::to_underlying(MCThen::Look)].reset();
    std::expected<MCMissionLogisticsBridge::MCSaveParts, int32_t> parts = MCMissionLogisticsBridge::PackSaveGame(name);

    if (!parts.has_value())
    {
        // Only memory was touched: the saves on the disk, and the list, are as they were.
        return WrittenOf(name, parts.error());
    }

    StartWrite(
        name, [parts = std::move(*parts), commit = _Commit]
        { return commit ? commit(parts) : MCMissionLogisticsBridge::CommitSave(parts); }, MCThen::Look);
    return std::nullopt;
}

std::optional<MCSaves::MCWritten> MCSaves::BeginWriteMission(std::string_view name, MCMissionSaveFile save, MCThen then)
{
    if (const std::optional<MCWritten> refused = Refusal(name, save); refused.has_value())
    {
        return refused;
    }

    FinishLook();
    _Written[std::to_underlying(then)].reset();
    StartWrite(
        name, [save = std::move(save), path = MCFileSystem::ResolveWrite(SaveFile(name))]
        { return save.Write(path) ? 0 : WRITE_ERR; }, then);
    return std::nullopt;
}

std::optional<MCSaves::MCWritten> MCSaves::BeginWriteQuick(const std::string& slot, MCMissionSaveFile save)
{
    if (const std::optional<MCWritten> refused = Refusal(slot, save); refused.has_value())
    {
        return refused;
    }

    FinishLook();
    std::erase_if(_Seen,
                  [](const MCSeen& seen)
                  {
                      return seen.Settings.has_value() && seen.Settings->InMission.has_value() &&
                             seen.Settings->InMission->Quick;
                  });
    std::vector<std::filesystem::path> places;

    for (const std::string& name : QuickNames(slot))
    {
        places.push_back(MCFileSystem::ResolveWrite(SaveFile(name)));
    }

    const auto commit = [slot, save = std::move(save), places = std::move(places)]
    {
        const auto taken = [](const std::filesystem::path& place)
        {
            std::error_code error;
            return std::filesystem::exists(place, error) || error;
        };

        // The slot's own file wherever it is, or the first name no save has.
        auto place = std::ranges::find_if(places, [&taken](const std::filesystem::path& file)
                                          { return taken(file) && HoldsQuickSave(MCFileSystem::ToUtf8(file)); });

        if (place == places.end())
        {
            place = std::ranges::find_if_not(places, taken);
        }

        if (place == places.end())
        {
            SDL_Log("MCSaves: %s has no file to be written to: the player's own saves have its names", slot.c_str());
            return static_cast<int32_t>(WRITE_ERR);
        }

        return save.Write(*place) ? 0 : static_cast<int32_t>(WRITE_ERR);
    };

    StartWrite(slot, commit, MCThen::Nothing);
    return std::nullopt;
}

void MCSaves::StartWrite(std::string_view name, std::function<int32_t()> commit, MCThen then)
{
    // The save then read again whatever its file's size and time say (a disk whose times are coarse may give the old
    // one's).
    const std::string written = Lowered(name);
    std::erase_if(_Seen, [&](const MCSeen& seen) { return InPlay(seen.Package) && Lowered(seen.Name) == written; });
    _Look = std::make_unique<MCLookJob>();
    MCLookJob& look = *_Look;
    look.Writing = std::string(name);
    look.Looks = then == MCThen::Look;
    look.Thread = std::jthread(
        [&look, commit = std::move(commit), folder = SavePath, known = _Seen,
         campaigns = look.Looks ? CampaignsToLook() : std::vector<MCLookedCampaign>()] mutable
        {
            look.Committed = commit();

            if (look.Looks)
            {
                look.Looked = LookIn(folder, known, std::move(campaigns));
            }

            look.Done.store(true, std::memory_order_release);
        });
}

std::optional<MCSaves::MCWritten> MCSaves::WriteEnded(MCThen then)
{
    Update();
    return std::exchange(_Written[std::to_underlying(then)], std::nullopt);
}

MCSaves::MCWritten MCSaves::WrittenOf(std::string_view name, int32_t result) const
{
    if (result == 0)
    {
        return MCWritten::Saved;
    }

    SDL_Log("MCSaves: saving %.*s failed (%d)", static_cast<int>(name.size()), name.data(), result);
    return HasRoom() ? MCWritten::Failed : MCWritten::DiskFull;
}

std::optional<std::string> MCSaves::FreeName()
{
    for (int32_t number = 0; number < DefaultNames; number++)
    {
        std::string candidate = MCFormatPrintf(LoadGameString(DefaultName, DefaultNameLength).c_str(), number);
        candidate.resize(std::min(candidate.size(), MaxDefaultNameLength));

        if (!FileExists(SaveFile(candidate)))
        {
            return candidate;
        }
    }

    return std::nullopt;
}

bool MCSaves::CanName(std::string_view name)
{
    // The characters no file system's name takes, or that would put the save in another folder.
    constexpr std::string_view NotInAName = "\\/:*?\"<>|";

    if (name.empty() || name.find_first_not_of(' ') == std::string_view::npos ||
        name.find_first_of(NotInAName) != std::string_view::npos ||
        std::ranges::any_of(name, [](char letter) { return IsControl(letter); }))
    {
        return false;
    }

    // Windows drops a name's last dots and spaces, so "Kaio." would save as another name ("." and ".." are folders).
    if (name.back() == '.' || name.back() == ' ')
    {
        return false;
    }

    // A device's name is a file's whatever its extension ("con.sav", "LPT1 .txt"): the part before the first dot,
    // without its last spaces.
    std::string stem = Lowered(name.substr(0, name.find('.')));
    stem.erase(stem.find_last_not_of(' ') + 1);

    if (std::ranges::find(Devices, stem) != Devices.end())
    {
        return false;
    }

    const std::string_view numbered(stem);
    return !(numbered.size() > NumberedDeviceLength &&
             std::ranges::find(NumberedDevices, numbered.substr(0, NumberedDeviceLength)) != NumberedDevices.end() &&
             std::ranges::find(DeviceNumbers, numbered.substr(NumberedDeviceLength)) != DeviceNumbers.end());
}

uint64_t MCSaves::Revision() const
{
    return _Revision;
}

std::string MCSaves::PointsText(uint32_t points)
{
    constexpr size_t Group = 3;
    std::string digits = std::to_string(points);

    for (size_t at = digits.size(); at > Group; at -= Group)
    {
        digits.insert(at - Group, 1, ThousandsMark);
    }

    return digits;
}

std::string MCSaves::BattleTimeText(float seconds)
{
    constexpr int32_t SecondsPerMinute = 60;
    const auto whole = static_cast<int32_t>(std::max(seconds, 0.0f));
    return std::format("{}:{:02}", whole / SecondsPerMinute, whole % SecondsPerMinute);
}

std::string MCSaves::BattleName(const MCMissionLaunch& launch, float time)
{
    std::string at = BattleTimeText(time);
    std::ranges::replace(at, ':', '.');
    const std::string number = launch.SoloFile.has_value() ? std::string() : std::format("M{} ", launch.Number);
    // A mission's name is its briefing's, which no file system was asked about.
    std::string title;
    std::ranges::copy_if(launch.Title, std::back_inserter(title),
                         [](char letter) { return CanName(std::string_view(&letter, 1)) || letter == ' '; });
    const size_t room = MostNameLength - number.size() - at.size() - 1;

    if (title.size() > room)
    {
        // At a word's end, or inside a first word longer than the box.
        const size_t space = title.rfind(' ', room);
        size_t end = space != std::string::npos && space > 0 ? space : room;

        // Never inside a letter of several bytes: what's left of it is none.
        while (end > 0 && (static_cast<unsigned char>(title[end]) & Utf8KindMask) == Utf8Continues)
        {
            end--;
        }

        title.resize(end);
    }

    return std::format("{}{}{}{}", number, title, title.empty() ? "" : " ", at);
}

std::string_view MCSaves::MasterFileOf(MCCampaign campaign)
{
    return MasterFiles[static_cast<size_t>(campaign)];
}

std::string_view MCSaves::StartFileOf(MCCampaign campaign)
{
    return StartFiles[static_cast<size_t>(campaign)];
}

std::string_view MCSaves::CampaignName(MCCampaign campaign)
{
    return campaign == MCCampaign::Expansion ? "Expansion campaign" : "Original campaign";
}

std::string_view MCSaves::CampaignShortName(MCCampaign campaign)
{
    return campaign == MCCampaign::Expansion ? "Expansion" : "Original";
}

std::string MCSaves::DateText(SDL_Time saved) const
{
    if (saved == 0)
    {
        return {};
    }

    const SDL_DateTime date = LocalOf(saved);
    const std::string time = std::format("{:02}:{:02}", date.hour, date.minute);

    switch (DayOf(date, Now()))
    {
        case MCDay::Today:
            return "Today " + time;
        case MCDay::Yesterday:
            return "Yesterday " + time;
        case MCDay::ThisYear:
            return std::format("{} {} {}", date.day, MonthOf(date), time);
        case MCDay::Earlier:
            break;
    }

    return std::format("{} {} {}", date.day, MonthOf(date), date.year);
}

std::string MCSaves::DayText(SDL_Time saved) const
{
    if (saved == 0)
    {
        return {};
    }

    const SDL_DateTime date = LocalOf(saved);

    switch (DayOf(date, Now()))
    {
        case MCDay::Today:
            return "Today";
        case MCDay::Yesterday:
            return "Yesterday";
        case MCDay::ThisYear:
            return std::format("{} {}", date.day, MonthOf(date));
        case MCDay::Earlier:
            break;
    }

    return std::format("{} {} {}", date.day, MonthOf(date), date.year);
}

std::string MCSaves::DateSentence(SDL_Time saved) const
{
    if (saved == 0)
    {
        return {};
    }

    const SDL_DateTime date = LocalOf(saved);
    const std::string time = std::format("{:02}:{:02}", date.hour, date.minute);

    switch (DayOf(date, Now()))
    {
        case MCDay::Today:
            return "today at " + time;
        case MCDay::Yesterday:
            return "yesterday at " + time;
        case MCDay::ThisYear:
            return std::format("on {} {} at {}", date.day, MonthOf(date), time);
        case MCDay::Earlier:
            break;
    }

    return std::format("on {} {} {}", date.day, MonthOf(date), date.year);
}

void MCSaves::SetClock(std::function<SDL_Time()> clock)
{
    _Clock = std::move(clock);
}

void MCSaves::NoteLoaded(const MCListedUnder& loaded)
{
    std::string text =
        std::format("{}{}{}", Game().Now(), LoadedMark,
                    loaded.Solos ? LoadedSolos : LoadedCampaigns.at(static_cast<size_t>(loaded.Campaign)));

    if (!loaded.Solos && loaded.Package.has_value())
    {
        text += LoadedMark + *loaded.Package;
    }

    MCRegistry::Write(GameRegistryKey, LoadedSetting, text);
}

auto MCSaves::LoadedSinceSaved() const -> std::optional<MCListedUnder>
{
    const std::optional<std::string> stored = MCRegistry::Read(GameRegistryKey, LoadedSetting);

    if (!stored.has_value())
    {
        return std::nullopt;
    }

    const std::string_view text = *stored;
    const size_t whenEnd = std::min(text.find(LoadedMark), text.size());
    const std::string_view what = text.substr(std::min(whenEnd + 1, text.size()));
    const size_t underEnd = std::min(what.find(LoadedMark), what.size());
    const std::string_view under = what.substr(0, underEnd);
    const auto campaign = std::ranges::find(LoadedCampaigns, under);
    SDL_Time when = 0;
    const auto [end, error] = std::from_chars(text.data(), text.data() + whenEnd, when);

    if (error != std::errc{} || end != text.data() + whenEnd ||
        (campaign == LoadedCampaigns.end() && under != LoadedSolos))
    {
        SDL_Log("MCSaves: the save loaded last can't be told from \"%s\"", stored->c_str());
        return std::nullopt;
    }

    if (const auto newest = std::ranges::find_if(_Saves, &MCSave::Read);
        newest != _Saves.end() && newest->Saved >= when)
    {
        return std::nullopt;
    }

    if (campaign == LoadedCampaigns.end())
    {
        return MCListedUnder{.Solos = true};
    }

    return MCListedUnder{.Campaign = static_cast<MCCampaign>(campaign - LoadedCampaigns.begin()),
                         .Package = underEnd < what.size() ? std::optional(std::string(what.substr(underEnd + 1)))
                                                           : std::nullopt};
}

SDL_Time MCSaves::Now() const
{
    if (_Clock)
    {
        return _Clock();
    }

    SDL_Time now = 0;

    if (!SDL_GetCurrentTime(&now))
    {
        SDL_Log("MCSaves: the time now can't be told: %s", SDL_GetError());
    }

    return now;
}

MCSavedGameLoad MCSaves::LoadSavedGameAhead(std::string_view name, bool campaign,
                                            std::shared_ptr<const MCModsOpening> opening)
{
    MCSavedGameLoad load{.Result = std::make_shared<int32_t>(NotLoaded), .Why = std::make_shared<std::string>()};
    load.Job.push_back(
        {.Part = "saves.check",
         .Run = [name = std::string(name), campaign, result = load.Result, why = load.Why, opening = std::move(opening)]
         {
             const std::string_view extension = campaign ? SaveExtension : SoloExtension;
             const std::string gamePath = GamePath(SavePath, name, extension);
             MCPacketFile packets;
             MCFitIniFile settings;

             // Port-only (Redux HD): the save checked before the campaign playing is let go (the load empties its lists
             // as it begins, and a refused one leaves no campaign): one that doesn't open, whose checksum is wrong or
             // whose settings don't read, or that the load would refuse later (MCLogistics::RefusalAhead: a mission
             // past its campaign's end, too many copies of a unit, a component entry gone), is refused with the
             // campaign kept, RETURN TO GAME back to it.
             MCTelemetry::MCRefusedLoad refused{.Kind = std::string(extension.substr(1)), .Player = true};

             const std::shared_ptr<const std::vector<uint8_t>> image = opening != nullptr ? opening->Image : nullptr;

             if (image != nullptr ? !OpenSettingsIn(gamePath, *image, packets, settings)
                                  : !OpenSettings(gamePath, packets, settings))
             {
                 refused.Reason = FileExists(gamePath) ? MCTelemetry::MCLoadRefusal::Unreadable
                                                       : MCTelemetry::MCLoadRefusal::Unopened;
             }
             else
             {
                 refused.Bytes = packets.FileSize();
                 refused.Packets = packets.GetNumPackets();

                 const int32_t ahead = MCLogistics::RefusalAhead(name, !campaign, settings, refused);

                 // Port-only (SPEC-campaigns.md): the campaign's, in play by now (its data changed to before the load).
                 *why = RefusalText(ahead);

                 if (ahead == 0)
                 {
                     std::vector<MCScreenChange::MCPiece> pieces{{.Run = [campaign]
                                                                  {
                                                                      Solo = !campaign;
                                                                      LastLogisticsMissionState = 0;
                                                                  }}};
                     std::ranges::move(GlobalLog()->LoadCampaignPieces(name, extension, false, true, result, image),
                                       std::back_inserter(pieces));
                     MCScreenChange::RunNext(std::move(pieces));
                     return;
                 }
             }

             SDL_Log("MCSaves: the save %s isn't loaded; the campaign playing is kept", gamePath.c_str());
             *result = RefusedUnread;
             MCTelemetry::LoadRefused(refused);
         }});
    return load;
}

std::string MCSaves::RefusalText(int32_t ahead)
{
    return ahead == MCLogistics::MissionGone && MCFanCampaign::InPlay().has_value()
               ? std::format(MissionGoneFormat, MCFanCampaign::InPlay()->Title)
               : std::string();
}

int32_t MCSaves::RefusalAhead(std::string_view name, bool solo, std::span<const uint8_t> image)
{
    MCPacketFile packets;
    MCFitIniFile settings;

    if (!OpenSettingsIn(name, image, packets, settings))
    {
        return READ_ERR;
    }

    MCTelemetry::MCRefusedLoad refused;
    return MCLogistics::RefusalAhead(name, solo, settings, refused);
}

std::expected<std::vector<uint8_t>, int32_t> MCSaves::ReadFile(std::string_view name,
                                                               const std::optional<std::string>& package)
{
    std::optional<MCFanCampaign::MCReader> reader = ReaderOf(package);
    MCFile file;

    if (const int32_t opened = OpenIn(file, SaveFile(name), MCOptionalOf(reader.has_value() ? &*reader : nullptr));
        opened != 0)
    {
        return std::unexpected(opened);
    }

    if (file.FileSize() > MostSaveFile)
    {
        SDL_Log("MCSaves: %.*s is past a save's length (%u bytes)", static_cast<int>(name.size()), name.data(),
                file.FileSize());
        return std::unexpected(READ_ERR);
    }

    std::vector<uint8_t> bytes(file.FileSize());
    const int32_t read = file.Read(bytes);
    return std::cmp_equal(read, bytes.size()) ? std::expected<std::vector<uint8_t>, int32_t>(std::move(bytes))
                                              : std::unexpected(READ_ERR);
}

bool MCSaves::ShowSavedGame(int32_t result)
{
    SoundSystem()->StopDigitalMusic();

    if (result != 0)
    {
        return false;
    }

    NoteLoaded({.Campaign = CurPlanet == 0 ? MCCampaign::Original : MCCampaign::Expansion,
                .Package = MCFanCampaign::InPlayId()});
    GlobalLog()->SetUpBriefingScreen();
    SoundSystem()->PlayDigitalMusic(BriefingMusic, true);
    return true;
}
