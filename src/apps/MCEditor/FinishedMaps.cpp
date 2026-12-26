#include "stdafx.h"
#include "FinishedMaps.h"

#include <algorithm>
#include <cctype>
#include <cstdint>
#include <format>
#include <optional>
#include <set>
#include <string_view>
#include <utility>

#include <nlohmann/json.hpp>

#include "GameFiles.h"
#include "MapName.h"
#include "MissionScriptText.h"
#include "platform/MCWindows1252.h"

namespace
{
    constexpr std::string_view ROOM_FOLDER = "data\\savegame";
    constexpr std::string_view ROOM_EXTENSION = ".mpk";
    /// <summary>The game's tables of match maps, by their room files: the fan maps', then 1998's.</summary>
    constexpr std::string_view FAN_MAPS_TABLE = "data\\savegame\\fan_maps.json";
    constexpr std::string_view NAMES_TABLE = "ui\\missions.json";
    constexpr const char* MAPS_KEY = "maps";
    constexpr const char* MISSIONS_KEY = "missions";
    constexpr const char* NAME_KEY = "name";
    constexpr const char* LISTED_KEY = "listed";

    constexpr std::string_view MISSION_FOLDER = "data\\missions";
    constexpr std::string_view MISSION_EXTENSION = ".fit";
    /// <summary>How the mission files of the game's campaigns begin: 1998's, and its expansion's.</summary>
    constexpr std::string_view CAMPAIGN_MISSIONS[] = {"mis", "mcx"};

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

    /// <summary>
    /// A table's part <paramref name="key"/>; empty when it isn't there or doesn't read: the maps then have their own names.
    /// </summary>
    nlohmann::json tableOf(const GameFiles& files, std::string_view path, const char* key = MAPS_KEY)
    {
        const std::optional<std::vector<uint8_t>> bytes = files.read(path);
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

    std::string lowered(std::string text)
    {
        std::ranges::transform(text, text.begin(),
                               [](unsigned char letter) { return static_cast<char>(std::tolower(letter)); });
        return text;
    }

    bool isArchivedAs(const GameFiles& files, std::string_view folder, const std::string& name)
    {
        return files.isArchived(std::format("data\\{}\\{}.fit", folder, name));
    }
}

std::vector<FinishedListing> finishedMaps(const GameFiles& files)
{
    const nlohmann::json fanMaps = tableOf(files, FAN_MAPS_TABLE);
    const nlohmann::json names = tableOf(files, NAMES_TABLE);
    const GameFileReader read = readerOf(files);
    const std::vector<std::string> loose = files.looseNames(ROOM_FOLDER, ROOM_EXTENSION);
    std::set<std::string> rooms(loose.begin(), loose.end());
    std::ranges::copy(files.archivedNames(ROOM_FOLDER, ROOM_EXTENSION), std::inserter(rooms, rooms.end()));
    std::ranges::copy(files.addedNames(ROOM_FOLDER, ROOM_EXTENSION), std::inserter(rooms, rooms.end()));
    std::vector<FinishedListing> maps;

    for (const std::string& room : rooms)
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

std::map<std::string, std::string> campaignGrounds(const GameFiles& files)
{
    const nlohmann::json names = tableOf(files, NAMES_TABLE, MISSIONS_KEY);
    std::map<std::string, std::string> grounds;

    for (const std::string& mission : files.archivedNames(MISSION_FOLDER, MISSION_EXTENSION))
    {
        if (std::ranges::none_of(CAMPAIGN_MISSIONS, [&](std::string_view start) { return mission.starts_with(start); }))
        {
            continue;
        }

        const auto bytes = files.read(std::format("{}\\{}{}", MISSION_FOLDER, mission, MISSION_EXTENSION));

        if (!bytes.has_value())
        {
            continue;
        }

        const FitText fit(std::string_view(reinterpret_cast<const char*>(bytes->data()), bytes->size()));
        const std::string briefing = lowered(fit.find("Campaign", "BriefingFile").value_or(std::string()));
        const std::string ground = lowered(fit.find("TerrainSystem", "TerrainFileName").value_or(std::string()));
        const std::optional<std::string> campaign = campaignOf(briefing);
        const std::optional<std::string> name = textIn(names, briefing);

        if (campaign.has_value() && name.has_value())
        {
            grounds.try_emplace(ground, *campaign + *name);
        }
    }

    return grounds;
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

    const std::optional<FinishedMap> finished = finishedMapOf(roomFileOf(name), readerOf(files));
    return isArchivedAs(files, "terrain", name) || isArchivedAs(files, "missions", name) ||
           files.isArchived(roomFileOf(name)) ||
           (finished.has_value() && isArchivedAs(files, "missions", finished->Mission)) || isAddedMap(files, name);
}

bool isAddedMap(const GameFiles& files, const std::string& name)
{
    return files.isAdded(std::format("data\\terrain\\{}.fit", name)) ||
           files.isAdded(std::format("data\\missions\\{}.fit", name)) || files.isAdded(roomFileOf(name));
}

std::string roomFileOf(const std::string& name)
{
    return std::format("{}\\{}{}", ROOM_FOLDER, name, ROOM_EXTENSION);
}

GameFileReader readerOf(const GameFiles& files)
{
    return [&files](std::string_view path) { return files.read(path); };
}
