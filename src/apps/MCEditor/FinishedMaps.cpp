#include "stdafx.h"
#include "FinishedMaps.h"

#include <cstdint>
#include <format>
#include <optional>
#include <set>
#include <string_view>
#include <utility>

#include <nlohmann/json.hpp>

#include "GameFiles.h"
#include "MapName.h"
#include "platform/MCWindows1252.h"

namespace
{
    constexpr std::string_view ROOM_FOLDER = "data\\savegame";
    constexpr std::string_view ROOM_EXTENSION = ".mpk";
    /// <summary>The game's tables of match maps, by their room files: the fan maps', then 1998's.</summary>
    constexpr std::string_view FAN_MAPS_TABLE = "data\\savegame\\fan_maps.json";
    constexpr std::string_view NAMES_TABLE = "ui\\missions.json";
    constexpr const char* MAPS_KEY = "maps";
    constexpr const char* NAME_KEY = "name";
    constexpr const char* LISTED_KEY = "listed";

    /// <summary>A table's maps; empty when it isn't there or doesn't read: the maps then have their own names.</summary>
    nlohmann::json tableOf(const GameFiles& files, std::string_view path)
    {
        const std::optional<std::vector<uint8_t>> bytes = files.read(path);
        const nlohmann::json table =
            bytes.has_value() ? nlohmann::json::parse(*bytes, nullptr, false) : nlohmann::json::object();
        const auto maps = table.is_object() ? table.find(MAPS_KEY) : table.end();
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
    rooms.insert_range(files.archivedNames(ROOM_FOLDER, ROOM_EXTENSION));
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
           (finished.has_value() && isArchivedAs(files, "missions", finished->Mission));
}

std::string roomFileOf(const std::string& name)
{
    return std::format("{}\\{}{}", ROOM_FOLDER, name, ROOM_EXTENSION);
}

GameFileReader readerOf(const GameFiles& files)
{
    return [&files](std::string_view path) { return files.read(path); };
}
