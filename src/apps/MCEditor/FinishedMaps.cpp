#include "stdafx.h"
#include "FinishedMaps.h"

#include <algorithm>
#include <cstdint>
#include <filesystem>
#include <format>
#include <optional>
#include <set>
#include <string_view>
#include <utility>

#include <nlohmann/json.hpp>

#include "EditorFiles.h"
#include "GameFiles.h"
#include "MapName.h"
#include "MissionReader.h"
#include "MissionScriptText.h"
#include "platform/MCWindows1252.h"

namespace
{
    constexpr std::string_view ROOM_FOLDER = "data\\savegame";
    constexpr std::string_view ROOM_EXTENSION = ".mpk";
    /// <summary>A solo mission's save: what the player starts it with.</summary>
    constexpr std::string_view SAVE_EXTENSION = ".sol";
    /// <summary>The game's tables of match maps, by their room files: the fan maps', then 1998's.</summary>
    constexpr std::string_view FAN_MAPS_TABLE = "data\\savegame\\fan_maps.json";
    constexpr std::string_view NAMES_TABLE = "ui\\missions.json";
    constexpr const char* MAPS_KEY = "maps";
    constexpr const char* MISSIONS_KEY = "missions";
    constexpr const char* NAME_KEY = "name";
    constexpr const char* LISTED_KEY = "listed";

    constexpr std::string_view MISSION_FOLDER = "data\\missions";
    constexpr std::string_view MISSION_EXTENSION = ".fit";
    /// <summary>The files that list the missions of the game's campaigns: 1998's, and its expansion's.</summary>
    constexpr std::string_view CAMPAIGN_FILES[] = {"mechcmdr1", "xmechcmdr1"};
    constexpr const char* SCENARIOS_BLOCK = "Scenarios";
    constexpr const char* LAST_SCENARIO = "LastScenario";

    /// <summary>What a campaign mission's number is after, by how its briefing's file begins; the longest first.</summary>
    struct Campaign
    {
        std::string_view briefing;
        std::string_view name;
        bool isNumbered = true;
    };

    constexpr Campaign CAMPAIGNS[] = {{.briefing = "xsbrf", .name = "Expansion solo mission", .isNumbered = false},
                                      {.briefing = "xbrf", .name = "Expansion"},
                                      {.briefing = "brf", .name = "Campaign"}};

    /// <summary>The program's own table of names (setNamesTable); empty for none.</summary>
    std::filesystem::path& programsNames()
    {
        static std::filesystem::path file;
        return file;
    }

    /// <summary>
    /// A table's part <paramref name="key"/>; empty when it isn't there or doesn't read: the maps then have their own names.
    /// </summary>
    nlohmann::json tableOf(const GameFiles& files, std::string_view path, const char* key = MAPS_KEY)
    {
        std::optional<std::vector<uint8_t>> bytes = files.read(path);

        if (!bytes.has_value() && path == NAMES_TABLE && !programsNames().empty())
        {
            bytes = FileBytes(programsNames().string().c_str());
        }

        const nlohmann::json table =
            bytes.has_value() ? nlohmann::json::parse(*bytes, nullptr, false) : nlohmann::json::object();
        const auto maps = table.is_object() ? table.find(key) : table.end();
        return maps != table.end() && maps->is_object() ? *maps : nlohmann::json::object();
    }

    /// <summary>The member <paramref name="key"/> of <paramref name="object"/> where it's a text that isn't empty.</summary>
    std::optional<std::string> textIn(const nlohmann::json& object, const std::string& key)
    {
        const auto found = object.is_object() ? object.find(key) : object.end();

        if (found == object.end() || !found->is_string() || found->get_ref<const std::string&>().empty())
        {
            return std::nullopt;
        }

        // The editor's texts are the system's; a name it can't spell is left to the map's own.
        return MCWindows1252::BytesOf(found->get_ref<const std::string&>());
    }

    /// <summary>"Campaign 1-1: " for the briefing brf0101.txt; none for a name that isn't a campaign's.</summary>
    std::optional<std::string> campaignOf(std::string_view briefing)
    {
        // Two digits of the operation, and two of the mission.
        constexpr size_t DIGITS = 4;

        for (const Campaign& campaign : CAMPAIGNS)
        {
            if (!briefing.starts_with(campaign.briefing))
            {
                continue;
            }

            const std::string_view number = briefing.substr(campaign.briefing.size(), DIGITS);

            if (number.size() != DIGITS ||
                !std::ranges::all_of(number, [](unsigned char letter) { return std::isdigit(letter) != 0; }))
            {
                return std::nullopt;
            }

            return campaign.isNumbered
                       ? std::format("{} {}-{}: ", campaign.name, std::stoi(std::string(number.substr(0, 2))),
                                     std::stoi(std::string(number.substr(2))))
                       : std::format("{}: ", campaign.name);
        }

        return std::nullopt;
    }

    /// <summary>The names of <paramref name="folder"/>'s files, wherever the game has them.</summary>
    std::set<std::string> namesOf(const GameFiles& files, std::string_view folder, std::string_view extension)
    {
        std::set<std::string> names;

        for (const std::vector<std::string>& some :
             {files.looseNames(folder, extension), files.archivedNames(folder, extension),
              files.addedNames(folder, extension)})
        {
            names.insert(some.begin(), some.end());
        }

        return names;
    }

    /// <summary>
    /// The missions of the game's campaigns, up to each one's last: after it are 1998's trials, and in the archive are more,
    /// such as mis0403c1_3p.
    /// </summary>
    std::set<std::string> campaignMissions(const GameFiles& files)
    {
        constexpr int32_t Most = 100;
        std::set<std::string> missions;

        for (const std::string_view file : CAMPAIGN_FILES)
        {
            const std::optional<std::vector<uint8_t>> bytes =
                files.read(std::format("{}\\{}{}", MISSION_FOLDER, file, MISSION_EXTENSION));

            if (!bytes.has_value())
            {
                continue;
            }

            const FitText campaign(std::string_view(reinterpret_cast<const char*>(bytes->data()), bytes->size()));
            const int32_t last = (std::min)(campaign.whole(SCENARIOS_BLOCK, LAST_SCENARIO, -1), Most);

            for (int32_t at = 0; at <= last; at++)
            {
                if (std::optional<std::string> mission = campaign.find(SCENARIOS_BLOCK, std::format("Scenario{}", at));
                    mission.has_value())
                {
                    missions.insert(lowerOf(*mission));
                }
            }
        }

        return missions;
    }

    /// <summary>
    /// The mission the solo mission's save <paramref name="name"/> starts: that of its campaign whose number the save has,
    /// as the game has it. The campaign is of one mission, but for one a person wrote. 1998's editor gave a mission's files
    /// a number for a name ("f19c80e0_7b42_..."). None for a number that the campaign doesn't have, which starts nothing.
    /// </summary>
    std::optional<std::string> missionOfSave(const GameFiles& files, const std::string& name)
    {
        const std::optional<std::vector<uint8_t>> bytes =
            files.read(std::format("{}\\campaign{}{}", MISSION_FOLDER, name, MISSION_EXTENSION));

        if (!bytes.has_value())
        {
            return name;
        }

        const FitText campaign(std::string_view(reinterpret_cast<const char*>(bytes->data()), bytes->size()));
        const auto numbered = [&campaign](int32_t number)
        { return campaign.find(SCENARIOS_BLOCK, std::format("Scenario{}", number)); };
        int32_t number = 0;

        // The save is only read for one of several, those past the campaign's last too: the game counts them.
        if (numbered(1).has_value())
        {
            const std::vector<std::string> packets = savePacketsOf(readerOf(files), saveFileOf(name));
            number = packets.empty() ? 0 : FitText(packets.front()).whole("General", "MissionNumber");
        }

        return number == 0 ? numbered(number).value_or(name) : numbered(number);
    }

    std::optional<FinishedMap> finishedSoloCalled(const GameFiles& files, const std::string& name)
    {
        if (const std::string save = saveFileOf(name); files.sizeOf(save).has_value())
        {
            const std::optional<std::string> mission = missionOfSave(files, name);
            return mission.has_value() ? finishedSoloOf(*mission, save, readerOf(files)) : std::nullopt;
        }

        return campaignMissions(files).contains(lowerOf(name)) ? finishedSoloOf(name, std::string(), readerOf(files))
                                                               : std::nullopt;
    }

    bool isArchivedAs(const GameFiles& files, std::string_view folder, const std::string& name)
    {
        return files.isArchived(std::format("data\\{}\\{}.fit", folder, name));
    }
}

void setNamesTable(std::filesystem::path file)
{
    programsNames() = std::move(file);
}

std::vector<FinishedListing> finishedMaps(const GameFiles& files)
{
    const nlohmann::json fanMaps = tableOf(files, FAN_MAPS_TABLE);
    const nlohmann::json names = tableOf(files, NAMES_TABLE);
    const GameFileReader read = readerOf(files);
    std::vector<FinishedListing> maps;

    for (const std::string& room : namesOf(files, ROOM_FOLDER, ROOM_EXTENSION))
    {
        const std::string key = room + std::string(ROOM_EXTENSION);
        const nlohmann::json fanMap = fanMaps.value(key, nlohmann::json::object());

        if (const auto listed = fanMap.find(LISTED_KEY); listed != fanMap.end() && *listed == false)
        {
            continue;
        }

        if (std::optional<FinishedMap> finished = finishedMapOf(roomFileOf(room), read); finished.has_value())
        {
            std::string title =
                textIn(fanMap, NAME_KEY).or_else([&] { return textIn(names, key); }).value_or(finished->Title);
            maps.push_back({.Files = *std::move(finished), .Room = room, .Title = std::move(title)});
        }
    }

    return maps;
}

std::vector<FinishedListing> finishedSoloMissions(const GameFiles& files)
{
    const nlohmann::json names = tableOf(files, NAMES_TABLE, MISSIONS_KEY);
    const GameFileReader read = readerOf(files);
    std::set<std::string> missions = namesOf(files, ROOM_FOLDER, SAVE_EXTENSION);
    missions.merge(campaignMissions(files));
    std::vector<FinishedListing> found;

    for (const std::string& mission : missions)
    {
        std::optional<FinishedMap> finished = finishedSoloCalled(files, mission);
        const std::optional<std::vector<uint8_t>> bytes =
            finished.has_value() ? read(std::format("{}\\{}{}", MISSION_FOLDER, finished->Mission, MISSION_EXTENSION))
                                 : std::nullopt;

        if (!bytes.has_value())
        {
            continue;
        }

        // A mission whose briefing isn't numbered as a campaign's, but as nothing the game shows, is known by its files.
        const FitText fit(std::string_view(reinterpret_cast<const char*>(bytes->data()), bytes->size()));
        const std::string briefing = lowerOf(fit.find("Campaign", "BriefingFile").value_or(std::string()));
        const std::optional<std::string> campaign = campaignOf(briefing);
        const std::optional<std::string> name = textIn(names, briefing);
        found.push_back({.Files = *std::move(finished),
                         .Room = mission,
                         .Title = campaign.has_value() && name.has_value() ? *campaign + *name : std::string()});
    }

    return found;
}

std::optional<FinishedMap> finishedMapCalled(const GameFiles& files, const std::string& name)
{
    return finishedMapOfKind(files, name, true).or_else([&] { return finishedMapOfKind(files, name, false); });
}

std::optional<FinishedMap> finishedMapOfKind(const GameFiles& files, const std::string& name, bool isMatch)
{
    return isMatch ? finishedMapOf(roomFileOf(name), readerOf(files)) : finishedSoloCalled(files, name);
}

std::optional<std::string> missionStartedBy(const GameFiles& files, const std::string& name, bool isMatch)
{
    if (!isMatch)
    {
        return missionOfSave(files, name);
    }

    const std::vector<std::string> packets = savePacketsOf(readerOf(files), roomFileOf(name));
    return packets.empty() ? name : FitText(packets.front()).find(MULTIPLAYER_BLOCK, MCMissionNameKey).value_or(name);
}

bool isGamesMap(const GameFiles& files, const std::string& name)
{
    if (isGameMapName(name.c_str()))
    {
        return true;
    }

    if (files.isLoose(std::format("data\\terrain\\{}.fit", name)))
    {
        return false;
    }

    const std::optional<FinishedMap> finished = finishedMapCalled(files, name);
    return isArchivedAs(files, "terrain", name) || isArchivedAs(files, "missions", name) ||
           files.isArchived(roomFileOf(name)) || files.isArchived(saveFileOf(name)) ||
           (finished.has_value() && isArchivedAs(files, "missions", finished->Mission)) || isAddedMap(files, name);
}

bool isAddedMap(const GameFiles& files, const std::string& name)
{
    return files.isAdded(std::format("data\\terrain\\{}.fit", name)) ||
           files.isAdded(std::format("data\\missions\\{}.fit", name)) || files.isAdded(roomFileOf(name)) ||
           files.isAdded(saveFileOf(name));
}

std::string roomFileOf(const std::string& name)
{
    return std::format("{}\\{}{}", ROOM_FOLDER, name, ROOM_EXTENSION);
}

std::string saveFileOf(const std::string& name)
{
    return std::format("{}\\{}{}", ROOM_FOLDER, name, SAVE_EXTENSION);
}

GameFileReader readerOf(const GameFiles& files)
{
    return [&files](std::string_view path) { return files.read(path); };
}
