// Port-only (Redux HD; the workspace's SPEC-mission-files.md): a finished map's mission read back from the files the game
// plays (MCEditor/MissionReadBack.h), on the map editor's core without its windows (src/mac/CMakeLists.txt's mc_editor).
// Built as EditorWriterTests.cpp is.
#ifndef _WIN32

#include "EditorTestGame.h"

#include "../../MCEditor/MapDocument.h"
#include "../../MCEditor/EditorObject.h"
#include "../../MCEditor/MissionFile.h"
#include "../../MCEditor/MissionReadBack.h"
#include "../../MCEditor/MissionRecordSet.h"
#include "../../MCEditor/MissionScriptText.h"
#include "../../MCEditor/MultiMap.h"

#include <algorithm>
#include <cstdlib>
#include <filesystem>
#include <format>
#include <fstream>
#include <iterator>
#include <list>
#include <memory>
#include <optional>
#include <set>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

namespace
{
    /// <summary>
    /// The environment variable that names a folder with finished maps' files, loose, as the game folder has them:
    /// data/savegame, data/missions, data/terrain, in small letters. FinishedWanted: the room files to try, by name, all by
    /// default. FinishedOut: a folder that gets each map's files as saved after the reading, and what the reading noted.
    /// </summary>
    constexpr const char* FinishedVariable = "MC_EDITOR_FINISHED";
    constexpr const char* FinishedWanted = "MC_EDITOR_FINISHED_MAP";
    constexpr const char* FinishedOut = "MC_EDITOR_FINISHED_OUT";

    constexpr std::string_view RoomFolder = "data\\savegame\\";
    constexpr std::string_view TerrainFolderName = "data\\terrain\\";

    std::string TextOf(const std::vector<uint8_t>& bytes)
    {
        return std::string(bytes.begin(), bytes.end());
    }

    /// <summary>The bytes of <paramref name="path"/>; none when it isn't there.</summary>
    std::optional<std::vector<uint8_t>> LooseBytes(const std::filesystem::path& path)
    {
        std::ifstream file(path, std::ios::binary);

        if (!file.good())
        {
            return std::nullopt;
        }

        return std::vector<uint8_t>(std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>());
    }

    /// <summary>Reads the test game's own files, from its archives too.</summary>
    std::optional<std::vector<uint8_t>> GameBytes(std::string_view path)
    {
        MCFile file;

        if (file.Open(std::string(path)) != 0)
        {
            return std::nullopt;
        }

        std::vector<uint8_t> bytes(file.FileSize());
        return file.Read(bytes) == static_cast<int32_t>(bytes.size()) ? std::optional(std::move(bytes)) : std::nullopt;
    }

    /// <summary>Reads <paramref name="folder"/>'s files, all in small letters.</summary>
    GameFileReader ReaderOf(const std::filesystem::path& folder)
    {
        return [folder](std::string_view path)
        {
            std::string name = lowerOf(path);
            std::ranges::replace(name, '\\', '/');
            return LooseBytes(folder / name);
        };
    }

    /// <summary>Reads the files the map editor saved in <paramref name="game"/>, which are loose.</summary>
    GameFileReader SavedReader(const MCEditorTestGame& game)
    {
        return [root = game.DataFolder().parent_path()](std::string_view path)
        {
            // The save's folders are "Data/Missions" and "Data/Savegame": APFS doesn't mind the letters' size.
            std::string name(path);
            std::ranges::replace(name, '\\', '/');
            return LooseBytes(root / name);
        };
    }

    FinishedMap SavedMap(const std::string& name)
    {
        return {.RoomFile = std::format("{}{}.mpk", RoomFolder, name), .Mission = name, .Terrain = name};
    }

    std::string LinesOf(const std::vector<std::string>& notes)
    {
        std::string lines;

        for (const std::string& note : notes)
        {
            lines += note + "\n";
        }

        return lines;
    }

    std::string LinesOf(const std::vector<MCTextMistake>& mistakes)
    {
        std::string lines;

        for (const MCTextMistake& mistake : mistakes)
        {
            lines += std::format("{}: {}\n", mistake.At.Line, mistake.What);
        }

        return lines;
    }

    /// <summary>A map read back, and saved from what was read.</summary>
    struct ReadAndSaved
    {
        MissionReadBack Read;
        /// <summary>What its text says that isn't so on the map, and what the save told.</summary>
        std::string Mistakes;
        std::string Said;
        /// <summary>The saved files read back; none when the save was refused.</summary>
        std::optional<MissionReadBack> Again;
    };

    /// <summary>
    /// The mission script of <paramref name="mission"/> with all it includes, without its comments and spaces, one statement
    /// a line.
    /// </summary>
    std::string ScriptOf(const GameFileReader& read, const std::string& mission)
    {
        std::string text;

        for (const ScriptLine& line : MissionScript(read, mission).lines)
        {
            text += line.text + "\n";
        }

        return text;
    }

    /// <summary>
    /// Opens the ground of <paramref name="finished"/> in <paramref name="game"/>, reads its mission back, writes its text,
    /// puts that on the ground and saves it under the mission's name.
    /// </summary>
    ReadAndSaved ReadAndSave(const MCEditorTestGame& game, const FinishedMap& finished, const GameFileReader& read)
    {
        for (const std::string_view extension : {".fit", ".elv", ".obj"})
        {
            const auto bytes = read(std::format("{}{}{}", TerrainFolderName, finished.Terrain, extension));
            REQUIRE(bytes.has_value());
            std::ofstream out(game.TerrainFolder() / std::format("{}{}", finished.Mission, extension),
                              std::ios::binary);
            out << TextOf(*bytes);
        }

        ReadAndSaved result;
        const CString path = game.MapPath(finished.Mission);
        std::string text;

        {
            MapDocument document;
            REQUIRE(document.openMissions() != nullptr);
            REQUIRE(document.openMap(path, true));
            std::optional<MissionReadBack> back = readMissionBack(*document.map, document.database, finished, read);
            REQUIRE(back.has_value());
            result.Read = std::move(*back);
            text = MCMissionText(result.Read.Mission);
        }

        const MCMissionReading reading = MCReadMission(text);
        result.Mistakes = LinesOf(reading.Mistakes);
        MapDocument document;
        REQUIRE(document.openMissions() != nullptr);
        REQUIRE(document.openMap(path, true));
        result.Mistakes += LinesOf(mistakesOnMap(*document.map, reading));
        static_cast<void>(MCEditorTestGame::Said());
        putMission(*document.map, reading.Mission);
        const bool saved = document.saveAll(path, true);
        result.Said = std::format("{}\n{}", saved ? "saved" : "not saved", MCEditorTestGame::Said());

        if (saved)
        {
            result.Again =
                readMissionBack(*document.map, document.database, SavedMap(finished.Mission), SavedReader(game));
            REQUIRE(result.Again.has_value());
        }

        return result;
    }
}

/// <summary>
/// Maps the game ships, read back from its archives: nothing is noted of those the map editor wrote, and saved again from
/// their text they read back the same.
/// </summary>
TEST_CASE("Mission read back: maps the editor wrote come back whole")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    MCTestGame::OpenFastFiles();
    const MCEditorTestGame game("readback");

    constexpr std::string_view SameOrder = "urbana";

    for (const std::string_view name : {std::string_view("bakwoods"), SameOrder})
    {
        const std::optional<FinishedMap> finished = finishedMapOf(std::format("{}{}.mpk", RoomFolder, name), GameBytes);
        REQUIRE(finished.has_value());
        const ReadAndSaved result = ReadAndSave(game, *finished, GameBytes);
        CHECK_EQ(LinesOf(result.Read.Notes), "");
        CHECK_EQ(result.Mistakes, "");
        CHECK_EQ(result.Said, "saved\n");
        REQUIRE(result.Again.has_value());
        CHECK_EQ(LinesOf(result.Again->Notes), "");
        CHECK_EQ(MCMissionText(result.Again->Mission), MCMissionText(result.Read.Mission));

        // The 1998 editor listed Bakwoods' bays in the order its author placed them, which nothing keeps.
        if (name == SameOrder)
        {
            const std::string script = ScriptOf(GameBytes, finished->Mission);
            CHECK(!script.empty());
            CHECK_EQ(ScriptOf(SavedReader(game), finished->Mission), script);
        }
    }
}

namespace
{
    /// <summary>A mission on Achilles, a stock match map, with what no map the game ships has: units and their orders.</summary>
    constexpr std::string_view Yard = R"({
  "format": 1,
  "kind": "match",
  "title": "The Yard",
  "description": "Take the plant.\nHold it.",
  "time of day": "dusk",
  "weather": "rain",
  "time limit": 20,
  "teams": {
    "team 1": { "drop weight": 300, "sensor probes": 2, "briefing": { "dispatch": "Take it.", "tactical notice": "Rain." } },
    "team 2": { "resource points": 50000, "drop weight": 300, "small artillery": 1 }
  },
  "third side": { "name": "Wardens", "fights": "alongside team 2" },
  "drop zones": { "team 1": [[60, 60], [66, 60], [72, 60]], "team 2": [[300, 60], [306, 60], [312, 60]] },
  "buildings": {
    "yard turrets": {
      "type": "Turret Control", "at": [235, 112], "side": "third side", "controls": ["left turret", "right turret"]
    },
    "left turret": { "type": "Missile Turret", "at": [238, 112] },
    "right turret": { "type": "Missile Turret", "at": [244, 112] },
    "plant": { "type": "Processing Plant", "at": [145, 103] }
  },
  "units": {
    "warden": {
      "type": "Mad Cat W", "at": [164, 118], "side": "third side", "facing": "northwest", "pilot": "elite",
      "orders": { "do": "guard", "target": "plant", "engage": "long" }
    },
    "walker": {
      "type": "Armored Car", "at": [164, 122], "side": "third side",
      "orders": { "do": "patrol loop", "path": [[164, 122], [170, 126]] }
    },
    "scout": {
      "type": "Mad Cat J", "at": [165, 124], "side": "team 2", "facing": "southwest", "comes in at": "never",
      "orders": { "do": "destroy unit", "target": "walker" }
    },
    "taxi": { "type": "Sedan", "at": [166, 126], "side": "team 2", "comes in at": "2:00" }
  },
  "objectives": {
    "team 1": [
      { "do": "destroy buildings", "description": "Destroy the plant", "targets": ["plant"], "marker": true },
      { "do": "move to area", "at": [120, 120], "radius": 90, "complete previous": true, "primary": false },
      { "do": "move to area", "at": [130, 120], "radius": 60, "enemies allowed": true, "marker": true }
    ],
    "team 2": [{ "do": "guard buildings", "targets": ["plant"] }, { "do": "destroy all enemies" }]
  },
  "markers": [[90, 90]]
}
)";
    constexpr const char* YardMap = "achilles";

    /// <summary>Puts the Yard on its map in <paramref name="document"/> and saves it in <paramref name="game"/>.</summary>
    void SaveYard(const MCEditorTestGame& game, MapDocument& document)
    {
        game.TakeStockMap(YardMap);
        const MCMissionReading reading = MCReadMission(Yard);
        REQUIRE_EQ(LinesOf(reading.Mistakes), "");
        REQUIRE(document.openMissions() != nullptr);
        REQUIRE(document.openMap(game.MapPath(YardMap), true));
        REQUIRE_EQ(LinesOf(mistakesOnMap(*document.map, reading)), "");
        static_cast<void>(MCEditorTestGame::Said());
        putMission(*document.map, reading.Mission);
        REQUIRE(document.saveAll(game.MapPath(YardMap), true));
        REQUIRE_EQ(MCEditorTestGame::Said(), "");
    }
}

/// <summary>A map maker's own map, with units: saved, its files read back the same, but for the names they don't have.</summary>
TEST_CASE("Mission read back: a map maker's own with units comes back whole")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    const MCEditorTestGame game("readback_units");
    MapDocument document;
    SaveYard(game, document);

    for (const std::list<EditorObject*>* const list : {&document.map->objects, &document.map->movers})
    {
        std::ranges::for_each(*list, [](EditorObject* object) { object->name.clear(); });
    }

    const std::string saved = MCMissionText(missionOf(*document.map));
    const std::optional<MissionReadBack> back =
        readMissionBack(*document.map, document.database, SavedMap(YardMap), SavedReader(game));
    REQUIRE(back.has_value());
    CHECK_EQ(LinesOf(back->Notes), "");
    CHECK_EQ(MCMissionText(back->Mission), saved);
}

namespace
{
    /// <summary>
    /// A file's bytes with the first name in quotes after <paramref name="key"/> made <paramref name="name"/>; none when it
    /// has no such key.
    /// </summary>
    std::optional<std::vector<uint8_t>> Renamed(const std::vector<uint8_t>& bytes, std::string_view key,
                                                std::string_view name)
    {
        std::string text = TextOf(bytes);
        const size_t found = text.find(key);
        const size_t start = found == std::string::npos ? found : text.find('"', found + key.size());
        const size_t end = start == std::string::npos ? start : text.find('"', start + 1);

        if (end == std::string::npos)
        {
            return std::nullopt;
        }

        text.replace(start + 1, end - start - 1, name);
        return std::vector<uint8_t>(text.begin(), text.end());
    }

    /// <summary>A reader of the files of <paramref name="read"/> that keeps what it is asked for, in small letters.</summary>
    struct WatchedReader
    {
        GameFileReader Read;
        /// <summary>The file with a name changed, the name's key and what it is changed to.</summary>
        std::string File;
        std::string_view Key;
        std::string_view Name;
        std::set<std::string> Asked;
        bool IsRenamed = false;

        GameFileReader Reader()
        {
            return [this](std::string_view path)
            {
                const std::string lower = lowerOf(path);
                Asked.insert(lower);
                std::optional<std::vector<uint8_t>> bytes = Read(path);

                if (bytes.has_value() && lower == File)
                {
                    bytes = Renamed(*bytes, Key, Name);
                    IsRenamed = bytes.has_value();
                }

                return bytes;
            };
        }
    };
}

/// <summary>
/// A stranger's map can name any file: one that isn't a name alone ("..\\secret") is never asked for, in no place that
/// names one, and the rest of the mission is read.
/// </summary>
TEST_CASE("Mission read back: a name that leaves the game's folders is never asked for")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    const MCEditorTestGame game("readback_names");
    MapDocument document;
    SaveYard(game, document);
    const FinishedMap finished = SavedMap(YardMap);
    const std::string fit = std::format("data\\missions\\{}.fit", YardMap);
    const std::string script = std::format("data\\missions\\{}.abl", YardMap);

    WatchedReader whole{.Read = SavedReader(game), .File = {}, .Key = {}, .Name = {}, .Asked = {}};
    REQUIRE(readMissionBack(*document.map, document.database, finished, whole.Reader()).has_value());

    // The script's first include is the game's, which isn't read: the one after it is the mission's.
    constexpr std::string_view GameNames = "misconst.abi\"";
    const std::vector<std::pair<std::string, std::string_view>> places = {{fit, "ISBriefingFile"},
                                                                          {fit, "ClanBriefingFile"},
                                                                          {fit, "BrainParameterFile"},
                                                                          {fit, "ScenarioScript"},
                                                                          {script, GameNames}};

    for (const auto& [file, key] : places)
    {
        for (const std::string_view name : {"..\\secret", "../secret", "c:secret", "..", ".", ""})
        {
            WatchedReader watched{.Read = SavedReader(game), .File = file, .Key = key, .Name = name, .Asked = {}};
            const std::optional<MissionReadBack> back =
                readMissionBack(*document.map, document.database, finished, watched.Reader());
            const std::string which = std::format("{} \"{}\"", key, name);
            REQUIRE(watched.IsRenamed);
            REQUIRE(back.has_value());

            // Only what the whole mission has, and less than that.
            std::string others;

            for (const std::string& path : watched.Asked)
            {
                others += whole.Asked.contains(path) ? "" : path + "\n";
            }

            CHECK_EQ(std::format("{}: {}", which, others), std::format("{}: ", which));
            CHECK(watched.Asked.size() < whole.Asked.size());
            CHECK(!back->Notes.empty());
            const MCMissionReading reading = MCReadMission(MCMissionText(back->Mission));
            CHECK_EQ(std::format("{}: {}{}", which, LinesOf(reading.Mistakes),
                                 LinesOf(mistakesOnMap(*document.map, reading))),
                     std::format("{}: ", which));
        }
    }

    // The room file's name for the mission, as long as the one it is in place of (the file counts its bytes), and the
    // mission's for its ground, which the caller reads.
    constexpr std::string_view Outside = "..\\evil1";
    REQUIRE(finishedMapOf(finished.RoomFile, whole.Reader()).has_value());
    WatchedReader room{.Read = SavedReader(game),
                       .File = lowerOf(finished.RoomFile),
                       .Key = "MissionName",
                       .Name = Outside,
                       .Asked = {}};
    CHECK(!finishedMapOf(finished.RoomFile, room.Reader()).has_value());
    CHECK(room.IsRenamed);
    CHECK(room.Asked == std::set{lowerOf(finished.RoomFile)});
    WatchedReader ground{
        .Read = SavedReader(game), .File = fit, .Key = "TerrainFileName", .Name = Outside, .Asked = {}};
    CHECK(!finishedMapOf(finished.RoomFile, ground.Reader()).has_value());
    CHECK(ground.IsRenamed);
}

/// <summary>
/// Files cut short, garbled or missing: reading them ends, and what it gives is a mission without mistakes.
/// </summary>
TEST_CASE("Mission read back: damaged files give notes, never a mission with mistakes")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    MCTestGame::OpenFastFiles();
    constexpr const char* Name = "bakwoods";
    const MCEditorTestGame game("readback_damaged");
    game.TakeStockMap(Name);
    MapDocument document;
    REQUIRE(document.openMissions() != nullptr);
    REQUIRE(document.openMap(game.MapPath(Name), true));

    // Each round damages every file its own way, the same on every run.
    constexpr uint32_t Rounds = 24;
    constexpr uint32_t Step = 2654435761u;
    uint32_t next = 1;
    const auto below = [&next](size_t limit)
    {
        next = next * Step + 1;
        return limit > 0 ? (next >> 8) % limit : 0;
    };

    for (uint32_t round = 0; round < Rounds; round++)
    {
        const GameFileReader damaged = [&](std::string_view path) -> std::optional<std::vector<uint8_t>>
        {
            std::optional<std::vector<uint8_t>> bytes = GameBytes(path);
            const bool isMission = lowerOf(path).ends_with(".fit");

            if (!bytes.has_value() || bytes->empty() || (!isMission && below(8) == 0))
            {
                return std::nullopt;
            }

            if (round % 3 == 0)
            {
                bytes->resize(below(bytes->size()));
                return bytes;
            }

            // Digits for the files' numbers, any byte for the rest.
            for (size_t change = 0; change < 1 + bytes->size() / 200; change++)
            {
                uint8_t& byte = (*bytes)[below(bytes->size())];
                byte = static_cast<uint8_t>(byte >= '0' && byte <= '9' ? '0' + below(10) : below(256));
            }

            return bytes;
        };

        const FinishedMap finished = SavedMap(Name);
        const std::optional<MissionReadBack> back =
            readMissionBack(*document.map, document.database, finished, damaged);
        static_cast<void>(finishedMapOf(finished.RoomFile, damaged));

        if (back.has_value())
        {
            const MCMissionReading reading = MCReadMission(MCMissionText(back->Mission));
            CHECK_EQ(std::format("round {}: {}{}", round, LinesOf(reading.Mistakes),
                                 LinesOf(mistakesOnMap(*document.map, reading))),
                     std::format("round {}: ", round));
        }
    }
}

/// <summary>Every finished map of a folder, read back and saved: for what each one's reading notes.</summary>
TEST_CASE("Mission read back: a folder's finished maps (MC_EDITOR_FINISHED)")
{
    const char* variable = std::getenv(FinishedVariable);

    if (variable == nullptr || !MCEditorTestGame::HasEditor())
    {
        return;
    }

    const std::filesystem::path folder = variable;
    const char* out = std::getenv(FinishedOut);
    std::vector<std::string> names;

    if (const char* wanted = std::getenv(FinishedWanted); wanted != nullptr)
    {
        std::istringstream list(wanted);
        std::copy(std::istream_iterator<std::string>(list), {}, std::back_inserter(names));
    }
    else
    {
        for (const auto& entry : std::filesystem::directory_iterator(folder / "data" / "savegame"))
        {
            names.push_back(entry.path().stem().string());
        }
    }

    MCTestGame::OpenFastFiles();
    const GameFileReader read = ReaderOf(folder);

    for (const std::string& name : names)
    {
        const std::optional<FinishedMap> finished = finishedMapOf(std::format("{}{}.mpk", RoomFolder, name), read);
        CHECK_EQ(std::format("{}: {}", name, finished.has_value()), std::format("{}: true", name));

        if (!finished.has_value())
        {
            continue;
        }

        const MCEditorTestGame game("finished");
        const ReadAndSaved result = ReadAndSave(game, *finished, read);
        CHECK_EQ(std::format("{}: {}", name, result.Mistakes), std::format("{}: ", name));
        // A script of its author's own can have no objective the text has, and a match without any isn't saved.
        const auto& objectives = result.Read.Mission.Objectives;
        const bool canSave = std::ranges::none_of(objectives, [](const auto& ofTeam) { return ofTeam.empty(); });
        CHECK_EQ(std::format("{}: {}", name, canSave && !result.Again.has_value() ? result.Said : ""),
                 std::format("{}: ", name));

        if (result.Again.has_value())
        {
            CHECK_EQ(std::format("{}: {}", name, LinesOf(result.Again->Notes)), std::format("{}: ", name));
        }

        if (out != nullptr)
        {
            const std::filesystem::path kept = std::filesystem::path(out) / name;
            std::filesystem::create_directories(kept);

            for (const std::string_view saved : {"Missions", "Savegame", "Terrain"})
            {
                std::filesystem::copy(game.DataFolder() / saved, kept / lowerOf(saved),
                                      std::filesystem::copy_options::recursive |
                                          std::filesystem::copy_options::overwrite_existing);
            }

            std::ofstream(kept / "notes.txt", std::ios::binary) << LinesOf(result.Read.Notes);
            std::ofstream(kept / "said.txt", std::ios::binary) << result.Mistakes << result.Said;
            std::ofstream(kept / "mission.json", std::ios::binary) << MCMissionText(result.Read.Mission);
            std::ofstream(kept / "name.txt", std::ios::binary) << finished->Mission << "\n";
        }
    }
}

#endif
