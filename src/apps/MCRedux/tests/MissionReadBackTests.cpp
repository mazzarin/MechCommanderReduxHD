// Port-only (Redux HD; the workspace's SPEC-mission-files.md): a finished map's mission read back from the files the game
// plays (MCEditor/MissionReadBack.h), on the map editor's core without its windows (src/cmake/editor.cmake's mc_editor).
// Built as EditorWriterTests.cpp is.
#ifndef _WIN32

#include "EditorPlayedMap.h"
#include "EditorTestGame.h"

#include "../../MCEditor/MapCommand.h"
#include "../../MCEditor/MapDocument.h"
#include "../../MCEditor/EditorObject.h"
#include "../../MCEditor/MissionFile.h"
#include "../../MCEditor/MissionReadBack.h"
#include "../../MCEditor/MissionRecordSet.h"
#include "../../MCEditor/MissionScriptText.h"
#include "../../MCEditor/MultiMap.h"
#include "../../MCEditor/ObjectLibrary.h"
#include "../../MCEditor/StaticObject.h"
#include "../../MCEditor/UnitBrain.h"

#include "network/MCMapUnits.h"

#include <algorithm>
#include <array>
#include <cstdlib>
#include <cstring>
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

    /// <summary>The same without carriage returns, so a line ends with one letter.</summary>
    std::string LinesOf(const std::vector<uint8_t>& bytes)
    {
        std::string text = TextOf(bytes);
        std::erase(text, '\r');
        return text;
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
            // The save's names aren't spelled as the game asks for them, and Linux's disks mind.
            return LooseBytes(MCEditorTestGame::Found(root / path));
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
    "team 1": { "drop weight": 300, "sensor probes": 2, "briefing": { "objectives": "Take it.", "tactical warnings": "Rain." } },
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
      "orders": { "do": "ambush" }
    },
    "shield": {
      "type": "Mad Cat A", "at": [160, 118], "side": "third side",
      "orders": { "do": "escort", "target": "warden", "direction": "right" }
    },
    "taxi": { "type": "Sedan", "at": [166, 126], "side": "team 2", "comes in at": "2:00", "body": 417 }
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

    /// <summary>
    /// Puts the mission of <paramref name="text"/> on the Yard's map in <paramref name="document"/> and saves it in
    /// <paramref name="game"/>.
    /// </summary>
    void SaveOnYard(const MCEditorTestGame& game, MapDocument& document, std::string_view text)
    {
        game.TakeStockMap(YardMap);
        const MCMissionReading reading = MCReadMission(text);
        REQUIRE_EQ(LinesOf(reading.Mistakes), "");
        REQUIRE(document.openMissions() != nullptr);
        REQUIRE(document.openMap(game.MapPath(YardMap), true));
        REQUIRE_EQ(LinesOf(mistakesOnMap(*document.map, reading)), "");
        static_cast<void>(MCEditorTestGame::Said());
        putMission(*document.map, reading.Mission);
        REQUIRE(document.saveAll(game.MapPath(YardMap), true));
        REQUIRE_EQ(MCEditorTestGame::Said(), "");
    }

    void SaveYard(const MCEditorTestGame& game, MapDocument& document)
    {
        SaveOnYard(game, document, Yard);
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

/// <summary>
/// What a building shows from the start is read from a finished map's files: a name of the game's own, one in the map
/// maker's words, a gate's, and an animation; and so is what a power plant feeds by itself, and what a control has though
/// it has a name.
/// </summary>
TEST_CASE("Mission read back: a building's name, its animation and a plant's links come back")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    constexpr std::string_view Text = R"MAP({
  "format": 1,
  "kind": "match",
  "title": "Plant",
  "description": "What a building shows.",
  "drop zones": { "team 1": [[60, 60], [66, 60], [72, 60]], "team 2": [[300, 60], [306, 60], [312, 60]] },
  "buildings": {
    "Auxiliary Power (Off) 1": {
      "type": "Auxiliary Power (Off)", "at": [200, 120], "side": "third side", "controls": ["Sensor Tower 1"],
      "label": "Sensor Power", "animation": 2
    },
    "Main Power (Off) 1": { "type": "Main Power (Off)", "at": [220, 160], "label": "Légion's Power" },
    "Activation Marker 1": { "type": "Activation Marker", "at": [240, 160], "animation": 3 },
    "Sensor Tower 1": { "type": "Sensor Tower", "at": [220, 130] },
    "Turret Control 1": {
      "type": "Turret Control", "at": [260, 130], "side": "team 1", "controls": ["Missile Turret 1", "Missile Turret 2"]
    },
    "Missile Turret 1": { "type": "Missile Turret", "at": [270, 130], "label": "Sensor Power" },
    "Missile Turret 2": { "type": "Missile Turret", "at": [280, 130], "label": "Légion's Gun" }
  },
  "objectives": {
    "team 1": [{ "do": "destroy all enemies" }],
    "team 2": [{ "do": "destroy all enemies" }]
  }
}
)MAP";
    const MCEditorTestGame game("readback_looks");
    const MCMissionReading reading = MCReadMission(Text);
    REQUIRE_EQ(LinesOf(reading.Mistakes), "");
    MapDocument document;
    MCEditorPlay::MakeMap(document, reading.Mission);
    REQUIRE_EQ(LinesOf(mistakesOnMap(*document.map, reading)), "");
    putMission(*document.map, reading.Mission);
    constexpr const char* Name = "looks";
    REQUIRE(document.saveAll(game.MapPath(Name), true));
    REQUIRE_EQ(MCEditorTestGame::Said(), "");
    const std::string saved = MCMissionText(missionOf(*document.map));

    for (EditorObject* const object : document.map->objects)
    {
        object->name.clear();
        object->label.clear();
        object->animation = 0;
    }

    while (!document.map->controlLinks.empty())
    {
        REQUIRE(document.map->removeControlLink(*document.map->controlLinks.front()));
    }

    const std::optional<MissionReadBack> back =
        readMissionBack(*document.map, document.database, SavedMap(Name), SavedReader(game));
    REQUIRE(back.has_value());
    CHECK_EQ(LinesOf(back->Notes), "");
    CHECK_EQ(MCMissionText(back->Mission), saved);
}

/// <summary>
/// A name for a building that the editor can't show is said, and so is a list of them that is damaged: the game and the
/// editor take those before that.
/// </summary>
TEST_CASE("Mission read back: a building's name that the copy can't have is said")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    const MCEditorTestGame game("readback_labels");
    MapDocument document;
    SaveOnYard(game, document,
               MCEditorPlay::With(Yard, "\"at\": [145, 103]", "\"at\": [145, 103], \"label\": \"West Pump\""));
    const std::filesystem::path file =
        MCEditorTestGame::Found(game.DataFolder() / "Missions" / std::format("{}.fit", YardMap));
    const std::string fit = TextOf(LooseBytes(file).value_or(std::vector<uint8_t>()));
    const auto plant = std::ranges::find(document.map->objects, "plant", &EditorObject::name);
    REQUIRE(plant != document.map->objects.end());
    const int32_t number = document.map->objectPartId(**plant);
    const std::string part = std::format("l Part0 = {}", number);
    const std::string name = "st Label0 = \"West Pump\"";
    // The notes with the lines that follow the plant's, and the plant's name.
    const auto readWith = [&](std::string_view from, const std::string& to)
    {
        std::ofstream(file, std::ios::binary) << MCEditorPlay::With(fit, from, to);
        (*plant)->label.clear();
        const std::optional<MissionReadBack> back =
            readMissionBack(*document.map, document.database, SavedMap(YardMap), SavedReader(game));
        REQUIRE(back.has_value());
        const auto read = std::ranges::find(back->Mission.Buildings, "Processing Plant", &MCMissionBuilding::Type);
        return LinesOf(back->Notes) + (read != back->Mission.Buildings.end() ? read->Label : "no plant");
    };

    constexpr int32_t NoBuilding = MCStructurePartId(0, 0, 0);
    CHECK_EQ(readWith(part, part), "West Pump");
    CHECK_EQ(
        readWith(name, std::format("{}\nl Part1 = {}\nst Label1 = \"Ghost\"", name, NoBuilding)),
        std::format("The mission gives building number {} the name \"Ghost\", but the editor cannot show a name there. "
                    "Your copy will not have it.\nWest Pump",
                    NoBuilding));
    constexpr std::string_view Damaged =
        "The buildings' names in the mission's file are damaged. Your copy has {}.\n{}";
    CHECK_EQ(readWith(name, std::format("{}\nst Label1 = \"Ghost\"", name)),
             std::format(Damaged, "only the first 1", "West Pump"));
    CHECK_EQ(readWith(part, std::format("l Part0 = {}", int64_t{number} + (int64_t{1} << 32))),
             std::format(Damaged, "none of them", ""));
}

namespace
{
    /// <summary>The lines of <paramref name="text"/> from [<paramref name="block"/>] to the next one, but the blank.</summary>
    std::string BlockOf(const std::string& text, std::string_view block)
    {
        const std::string heading = std::format("[{}]", block);
        const size_t start = text.find(heading);
        REQUIRE(start != std::string::npos);
        std::istringstream lines(text.substr(start + heading.size()));
        std::string inside;

        for (std::string line; std::getline(lines, line) && !line.starts_with('[');)
        {
            if (line.ends_with('\r'))
            {
                line.pop_back();
            }

            inside += line.empty() ? "" : line + "\n";
        }

        return inside;
    }

    /// <summary>Its first three lines are its slots and its place.</summary>
    std::string UnitsOf(const std::string& block)
    {
        size_t at = 0;

        for (int32_t line = 0; line < 3; line++)
        {
            at = block.find('\n', at) + 1;
        }

        return block.substr(at);
    }
}

/// <summary>
/// The units of a drop zone stand in the mission's file as its map maker says, on the squares of 1998's own missions,
/// whichever way they face. One with neither has the lines it always had. They are opened again and read back the same, and
/// a zone of a finished map that no square is like is read as the nearest, with a note.
/// </summary>
TEST_CASE("Mission read back: a drop zone's facing and square are written, opened and read back")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    constexpr std::string_view Text = R"MAP({
  "format": 1,
  "kind": "match",
  "title": "Zones",
  "description": "How the units stand.",
  "drop zones": {
    "team 1": [
      [60, 60],
      { "at": [66, 60], "facing": "southeast", "square": "north" },
      { "at": [72, 60], "facing": "northeast" }
    ],
    "team 2": [
      { "at": [300, 60], "square": "west" },
      { "at": [306, 60], "facing": "north", "square": "southwest" },
      { "at": [312, 60], "facing": "west", "square": "northeast" }
    ]
  },
  "objectives": {
    "team 1": [{ "do": "destroy all enemies" }],
    "team 2": [{ "do": "destroy all enemies" }]
  }
}
)MAP";
    const MCEditorTestGame game("readback_zones");
    const MCMissionReading reading = MCReadMission(Text);
    REQUIRE_EQ(LinesOf(reading.Mistakes), "");
    constexpr const char* Name = "zones";
    MapDocument document;
    MCEditorPlay::MakeMap(document, reading.Mission);
    REQUIRE_EQ(LinesOf(mistakesOnMap(*document.map, reading)), "");
    putMission(*document.map, reading.Mission);
    CHECK(missionOf(*document.map).DropZones == reading.Mission.DropZones);
    REQUIRE(document.saveAll(game.MapPath(Name), true));
    REQUIRE_EQ(MCEditorTestGame::Said(), "");
    const std::filesystem::path file = MCEditorTestGame::Found(game.DataFolder() / "Missions" / "zones.fit");
    const auto written = [&file]
    {
        const std::optional<std::vector<uint8_t>> bytes = LooseBytes(file);
        REQUIRE(bytes.has_value());
        return TextOf(*bytes);
    };

    const std::string fit = written();
    // As 1998's editor wrote every zone.
    CHECK_EQ(
        UnitsOf(BlockOf(fit, "DropZone0")),
        "f OffsetX0 = 0\nf OffsetY0 = 0\nf Rotation0 = 0\nf OffsetX1 = 0\nf OffsetY1 = -100\nf Rotation1 = 0\n"
        "f OffsetX2 = 100\nf OffsetY2 = 0\nf Rotation2 = 0\nf OffsetX3 = 100\nf OffsetY3 = -100\nf Rotation3 = 0\n");
    // As the Starbase has its first team's.
    CHECK_EQ(UnitsOf(BlockOf(fit, "DropZone1")),
             "f OffsetX0 = 0\nf OffsetY0 = 0\nf Rotation0 = 45\nf OffsetX1 = 0\nf OffsetY1 = 100\nf Rotation1 = 45\n"
             "f OffsetX2 = -100\nf OffsetY2 = 0\nf Rotation2 = 45\nf OffsetX3 = -100\nf OffsetY3 = 100\n"
             "f Rotation3 = 45\n");
    CHECK_EQ(UnitsOf(BlockOf(fit, "DropZone5")),
             "f OffsetX0 = 0\nf OffsetY0 = 0\nf Rotation0 = -90\nf OffsetX1 = 71\nf OffsetY1 = 71\nf Rotation1 = -90\n"
             "f OffsetX2 = -71\nf OffsetY2 = 71\nf Rotation2 = -90\nf OffsetX3 = 0\nf OffsetY3 = 142\n"
             "f Rotation3 = -90\n");
    const auto readBack = [&]
    {
        const std::optional<MissionReadBack> back =
            readMissionBack(*document.map, document.database, SavedMap(Name), SavedReader(game));
        REQUIRE(back.has_value());
        return *back;
    };

    const MissionReadBack back = readBack();
    CHECK_EQ(LinesOf(back.Notes), "");
    CHECK(back.Mission.DropZones == reading.Mission.DropZones);

    // The mission's own rows have them, without its text.
    std::filesystem::remove(game.DataFolder() / "Missions" / "zones.mission.json");
    MapDocument again;
    REQUIRE(again.openMissions() != nullptr);
    REQUIRE(again.openMission(CString(Name), true));
    CHECK(missionOf(*again.map).DropZones == reading.Mission.DropZones);

    // The first units' lines are changed alone: the block's place in the file stays.
    const auto rewrite = [&](std::string_view from, std::string_view to)
    {
        std::ofstream out(file, std::ios::binary);
        out << MCEditorPlay::With(fit, from, to);
    };

    const std::string first = fit.substr(fit.find("[DropZone0]"), fit.find("[DropZone1]") - fit.find("[DropZone0]"));
    const auto twice = MCEditorPlay::With(MCEditorPlay::With(first, "OffsetY1 = -100", "OffsetY1 = -200"),
                                          "OffsetX2 = 100", "OffsetX2 = 200");
    rewrite(first, MCEditorPlay::With(MCEditorPlay::With(twice, "OffsetX3 = 100", "OffsetX3 = 200"), "OffsetY3 = -100",
                                      "OffsetY3 = -200"));
    const std::string places =
        "The 'Mechs in the drop zones have special positions. Your copy has squares of the standard size.\n";
    CHECK_EQ(LinesOf(readBack().Notes), places);
    CHECK(readBack().Mission.DropZones == reading.Mission.DropZones);
    rewrite(first, twice);
    CHECK_EQ(LinesOf(readBack().Notes), places);
    rewrite(first, MCEditorPlay::With(MCEditorPlay::With(first, "Rotation0 = 0", "Rotation0 = 200"), "Rotation2 = 0",
                                      "Rotation2 = 200"));
    CHECK_EQ(LinesOf(readBack().Notes),
             "The 'Mechs in the drop zones have special directions. Your copy has the nearest standard ones.\n");
    CHECK((readBack().Mission.DropZones[0][0].Formation == MCDropZoneFormation{.Facing = 4}));
}

namespace
{
    constexpr int32_t TreeFitId = 208;

    /// <summary>The numbers of a building and of what was put on its tile after it, as a save writes them.</summary>
    struct TileNumbers
    {
        int32_t Building = 0;
        int32_t Other = 0;
    };

    /// <summary>
    /// Puts an object of <paramref name="id"/> on the tile of the building called <paramref name="name"/>, on a cell after the
    /// building's own.
    /// </summary>
    TileNumbers PutOnTile(EditorMap& map, std::string_view name, uint32_t id)
    {
        REQUIRE(id != NO_OBJECT_ID);
        const auto building = std::ranges::find(map.objects, name, &EditorObject::name);
        REQUIRE(building != map.objects.end());
        int32_t block = 0;
        int32_t vertex = 0;
        map.blockVertex(**building, &block, &vertex);

        for (int32_t cell = 0; cell < MAP_CELLS_PER_TILE * MAP_CELLS_PER_TILE; cell++)
        {
            const int32_t col =
                (*building)->cellCol / MAP_CELLS_PER_TILE * MAP_CELLS_PER_TILE + cell % MAP_CELLS_PER_TILE;
            const int32_t row =
                (*building)->cellRow / MAP_CELLS_PER_TILE * MAP_CELLS_PER_TILE + cell / MAP_CELLS_PER_TILE;
            auto other = std::make_unique<StaticObject>(id, col, row, 0);

            if (std::pair(row, col) > std::pair((*building)->cellRow, (*building)->cellCol) && map.canPlace(*other))
            {
                REQUIRE(map.addObject(other.release()));
                return {.Building = MCStructurePartId(block, vertex, 0), .Other = MCStructurePartId(block, vertex, 1)};
            }
        }

        FAIL("no room on the tile");
        return {};
    }

    /// <summary>
    /// Has the objects' file <paramref name="path"/> say the two objects of the tile of number <paramref name="first"/> the
    /// other way round, as the 1998 editor left one that was moved.
    /// </summary>
    void TurnRound(const std::filesystem::path& path, int32_t first)
    {
        constexpr size_t FirstObjectAt = 4;
        constexpr size_t RecordSize = 11;
        constexpr size_t VertexAt = 6;
        std::vector<uint8_t> file = LooseBytes(path).value_or(std::vector<uint8_t>());
        REQUIRE(file.size() > FirstObjectAt + sizeof(uint32_t));
        uint32_t at = 0;
        std::memcpy(&at, file.data() + FirstObjectAt, sizeof(at));
        std::vector<uint8_t*> onTile;

        for (; at + RecordSize <= file.size(); at += RecordSize)
        {
            std::array<int16_t, 2> place = {};
            std::memcpy(place.data(), file.data() + at + VertexAt, sizeof(place));

            if (MCStructurePartId(place[1], place[0], 0) == first)
            {
                onTile.push_back(file.data() + at);
            }
        }

        REQUIRE_EQ(onTile.size(), size_t{2});
        std::swap_ranges(onTile[0], onTile[0] + RecordSize, onTile[1]);
        std::ofstream(path, std::ios::binary) << TextOf(file);
    }

    /// <summary>The files of <paramref name="read"/> with number <paramref name="from"/> made <paramref name="to"/>.</summary>
    GameFileReader Renumbered(const GameFileReader& read, int32_t from, int32_t to)
    {
        return [read, was = std::to_string(from), is = std::to_string(to)](std::string_view path)
        {
            std::optional<std::vector<uint8_t>> bytes = read(path);

            if (bytes.has_value() && !path.ends_with(".mpk"))
            {
                std::string text = TextOf(*bytes);

                for (size_t found = text.find(was); found != std::string::npos; found = text.find(was, found + 1))
                {
                    text.replace(found, was.size(), is);
                }

                bytes->assign(text.begin(), text.end());
            }

            return bytes;
        };
    }
}

/// <summary>
/// The game numbers a tile's objects in the order of the map's file, and the 1998 editor left some in another than by cell:
/// the building a script, an objective or a unit's orders have is the one at that place in the file.
/// </summary>
TEST_CASE("Mission read back: a building is known by its place in the map's file")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    constexpr int32_t MinesFitId = 0x20a;
    constexpr std::string_view Turret = "left turret";

    for (const std::string_view name : {Turret, std::string_view("plant")})
    {
        MCTest::Scope named(name);
        const MCEditorTestGame game("readback_order");
        MapDocument document;
        SaveYard(game, document);
        const TileNumbers numbers = PutOnTile(*document.map, name, objectIdOfFitId(TreeFitId));
        REQUIRE(document.saveAll(game.MapPath(YardMap), true));
        const std::optional<MissionReadBack> whole =
            readMissionBack(*document.map, document.database, SavedMap(YardMap), SavedReader(game));
        REQUIRE(whole.has_value());
        CHECK_EQ(LinesOf(whole->Notes), "");

        TurnRound(game.TerrainFolder() / std::format("{}.obj", YardMap), numbers.Building);
        MapDocument turned;
        REQUIRE(turned.openMissions() != nullptr);
        REQUIRE(turned.openMap(game.MapPath(YardMap), true));
        const std::optional<MissionReadBack> back =
            readMissionBack(*turned.map, turned.database, SavedMap(YardMap),
                            Renumbered(SavedReader(game), numbers.Building, numbers.Other));
        REQUIRE(back.has_value());
        // The map's command shows the number in play.
        std::ostringstream shown;
        REQUIRE_EQ(runMapCommand(std::vector<std::string>{"show", std::string(YardMap)}, shown), 0);
        const std::string line = shown.str().substr(shown.str().find(std::format("  \"{}\", ", name)));
        CHECK(line.substr(0, line.find('\n')).ends_with(std::format(", number {}", numbers.Other)));
        CHECK_EQ(LinesOf(back->Notes), "");
        CHECK_EQ(MCMissionText(back->Mission), MCMissionText(whole->Mission));
    }

    // The 1998 editor counted the mines, which the game passes over: a building after them in the file has a number the
    // game doesn't, and is known by it all the same.
    const MCEditorTestGame game("readback_mines");
    MapDocument document;
    SaveYard(game, document);
    const TileNumbers numbers = PutOnTile(*document.map, Turret, objectIdOfFitId(MinesFitId));
    REQUIRE(document.saveAll(game.MapPath(YardMap), true));
    TurnRound(game.TerrainFolder() / std::format("{}.obj", YardMap), numbers.Building);
    MapDocument turned;
    REQUIRE(turned.openMissions() != nullptr);
    REQUIRE(turned.openMap(game.MapPath(YardMap), true));
    const std::optional<MissionReadBack> back =
        readMissionBack(*turned.map, turned.database, SavedMap(YardMap),
                        Renumbered(SavedReader(game), numbers.Building, numbers.Other));
    REQUIRE(back.has_value());
    CHECK_EQ(
        LinesOf(back->Notes),
        std::format("The script uses building number {}, which the game does not have, thus nothing occurs. The "
                    "editor reads it as the Missile Turret at [238, 112]. In your copy, the script has its effect on "
                    "that building.\n",
                    numbers.Other));
}

/// <summary>
/// The 1998 editor made a building's name up of its kind and its number by cell. Where the file's order gives that number to
/// a thing of another kind, the building of the name's kind is meant (BaseAssa's Perimeter Alarm).
/// </summary>
TEST_CASE("Mission read back: a building's made-up name says which of a tile's it is")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    const MCEditorTestGame game("readback_names");
    MapDocument document;
    SaveYard(game, document);
    const TileNumbers numbers = PutOnTile(*document.map, "yard turrets", objectIdOfFitId(TreeFitId));
    REQUIRE(document.saveAll(game.MapPath(YardMap), true));
    const std::optional<MissionReadBack> whole =
        readMissionBack(*document.map, document.database, SavedMap(YardMap), SavedReader(game));
    REQUIRE(whole.has_value());

    TurnRound(game.TerrainFolder() / std::format("{}.obj", YardMap), numbers.Building);
    MapDocument turned;
    REQUIRE(turned.openMissions() != nullptr);
    REQUIRE(turned.openMap(game.MapPath(YardMap), true));
    const std::optional<MissionReadBack> back =
        readMissionBack(*turned.map, turned.database, SavedMap(YardMap), SavedReader(game));
    REQUIRE(back.has_value());
    REQUIRE_EQ(back->Notes.size(), size_t{1});
    CHECK(back->Notes.front().starts_with("The game uses the number of \"Turret_Control_"));
    CHECK(back->Notes.front().ends_with("The editor reads it as the Turret Control at [235, 112]."));
    CHECK_EQ(MCMissionText(back->Mission), MCMissionText(whole->Mission));
}

/// <summary>The files have Windows' letters, and the mission's text UTF-8.</summary>
TEST_CASE("Mission read back: the third side's name keeps its accents")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    const MCEditorTestGame game("readback_accents");
    MapDocument document;
    std::string text(Yard);
    constexpr std::string_view Plain = "Wardens";
    constexpr std::string_view Accented = "L\u00e9gion";
    text.replace(text.find(Plain), Plain.size(), Accented);
    SaveOnYard(game, document, text);
    const std::optional<MissionReadBack> back =
        readMissionBack(*document.map, document.database, SavedMap(YardMap), SavedReader(game));
    REQUIRE(back.has_value());
    CHECK_EQ(back->Mission.ThirdSide, Accented);
    CHECK(MCReadMission(MCMissionText(back->Mission)).Mistakes.empty());
}

namespace
{
    /// <summary>A mission on Achilles with what every kind of objective is about; its team 1's objectives are a test's.</summary>
    constexpr std::string_view Posts = R"({
  "format": 1,
  "kind": "match",
  "title": "Posts",
  "description": "Hold the posts.",
  "time limit": 30,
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
    "guard 1": { "type": "Mad Cat A", "at": [160, 118], "side": "team 1" },
    "guard 2": { "type": "Mad Cat W", "at": [164, 118], "side": "team 1" },
    "prey 1": { "type": "Armored Car", "at": [164, 122], "side": "team 2" },
    "prey 2": { "type": "Mad Cat J", "at": [165, 124], "side": "team 2" },
    "prey 3": { "type": "Sedan", "at": [166, 126], "side": "team 2" }
  },
  "objectives": {
    "team 1": [{ "do": "destroy all enemies" }OTHERS],
    "team 2": [{ "do": "destroy all enemies" }]
  }
}
)";
    constexpr std::string_view OthersPlace = "OTHERS";

    /// <summary>The Posts with <paramref name="objectives"/> after team 1's first, saved and read back.</summary>
    struct PostsRead
    {
        std::string Saved;
        MissionReadBack Back;
    };

    std::string PostsWith(const std::vector<std::string>& objectives, std::string text = std::string(Posts))
    {
        std::string others;

        for (const std::string& objective : objectives)
        {
            others += ",\n      " + objective;
        }

        text.replace(text.find(OthersPlace), OthersPlace.size(), others);
        return text;
    }

    PostsRead ReadPosts(const MCEditorTestGame& game, const std::vector<std::string>& objectives,
                        const std::string& text = std::string(Posts))
    {
        MapDocument document;
        SaveOnYard(game, document, PostsWith(objectives, text));

        for (const std::list<EditorObject*>* const list : {&document.map->objects, &document.map->movers})
        {
            std::ranges::for_each(*list, [](EditorObject* object) { object->name.clear(); });
        }

        PostsRead read{.Saved = MCMissionText(missionOf(*document.map)), .Back = {}};
        std::optional<MissionReadBack> back =
            readMissionBack(*document.map, document.database, SavedMap(YardMap), SavedReader(game));
        REQUIRE(back.has_value());
        read.Back = std::move(*back);
        return read;
    }
}

/// <summary>
/// Each kind of objective, with a time limit of its own and without, waiting for the one before it and not, comes back as it
/// was: a building to guard with a time limit is asked for as one to destroy is, and only what it wins and loses tells them.
/// </summary>
TEST_CASE("Mission read back: an objective keeps its own time limit, and its wait for the one before")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    const MCEditorTestGame game("readback_objectives");
    constexpr std::string_view Kinds[] = {
        R"("do": "destroy all enemies")",
        R"("do": "destroy all enemies", "withdrawn count": true)",
        R"("do": "destroy enemies", "number": 2)",
        R"("do": "destroy enemies", "number": 2, "withdrawn count": true)",
        R"("do": "let no enemy leave")",
        R"("do": "let no enemy leave", "number": 2)",
        R"("do": "destroy buildings", "targets": ["plant", "left turret"])",
        R"("do": "guard buildings", "targets": ["plant", "left turret"])",
        R"("do": "capture buildings", "targets": ["plant"], "marker": true)",
        R"("do": "move to area", "at": [130, 120], "radius": 60)",
        R"("do": "move to area", "at": [130, 120], "radius": 60, "who": "all units")",
        R"("do": "move to area", "at": [130, 120], "radius": 60, "who": "all units", "clear of enemies": true)"};

    for (const std::string_view kind : Kinds)
    {
        const PostsRead read =
            ReadPosts(game, {std::format("{{ {} }}", kind), std::format("{{ {}, \"time limit\": 10 }}", kind),
                             std::format("{{ {}, \"complete previous\": true }}", kind),
                             std::format("{{ {}, \"time limit\": \"1:30\", \"complete previous\": true }}", kind)});
        CHECK_EQ(std::format("{}: {}", kind, LinesOf(read.Back.Notes)), std::format("{}: ", kind));
        CHECK_EQ(MCMissionText(read.Back.Mission), read.Saved);
    }
}

/// <summary>
/// A unit asleep until an event wakes it, and those whose profile is the mission's own: another gun and sensor, no weapon,
/// and no sensor.
/// </summary>
TEST_CASE("Mission read back: a unit stays asleep, and keeps its own equipment")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    const MCEditorTestGame game("readback_equipment");
    game.TakeUnitArchive();
    const std::vector<std::pair<std::string, std::string>> given = {
        {R"("at": [160, 118], )",
         R"("at": [160, 118], "equipment": { "C ER PPC": 1, "C Gauss Rifle": 1, "C Sensor - Adv": 1 }, )"},
        {R"("at": [164, 118], )", R"("at": [164, 118], "equipment": {}, "comes in at": "asleep", )"},
        {R"("at": [164, 122], )", R"("at": [164, 122], "comes in at": "asleep", )"},
        {R"("at": [165, 124], )",
         R"("at": [165, 124], "comes in at": "3:00", "equipment": { "Laser": 2, "C Sensor - Basic": 0 }, )"}};
    std::string text(Posts);

    for (const auto& [from, to] : given)
    {
        text.replace(text.find(from), from.size(), to);
    }

    const PostsRead read = ReadPosts(game, {}, text);
    CHECK_EQ(LinesOf(read.Back.Notes), "");
    CHECK_EQ(MCMissionText(read.Back.Mission), read.Saved);
}

/// <summary>
/// A script of units' orders isn't read, and the note says whose it is: the save's own, for more than one order, or the map
/// maker's, whatever its name.
/// </summary>
TEST_CASE("Mission read back: a script of units' orders is noted as the save's or the map maker's")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    const MCEditorTestGame game("readback_orders");
    const std::filesystem::path scripts = game.DataFolder() / "Missions" / "Warriors";
    std::filesystem::create_directories(scripts);
    std::ofstream(scripts / "LookoutOrders.abl") << "module Lookout : integer;\n";
    std::string text(Posts);

    for (const auto& [from, to] :
         {std::pair(std::string_view(R"("at": [160, 118], )"), std::string_view(R"("at": [160, 118], "orders": [
        { "do": "go to", "path": [[155, 110]] }, { "do": "sentry" }], )")),
          std::pair(std::string_view(R"("at": [164, 118], )"),
                    std::string_view(R"("at": [164, 118], "script": "LookoutOrders", )"))})
    {
        text.replace(text.find(from), from.size(), to);
    }

    const std::string notes = LinesOf(ReadPosts(game, {}, text).Back.Notes);
    CHECK_EQ(
        notes,
        "The orders of 1 unit are in a hand-written script, \"LookoutOrders\". The editor cannot read it, so they have "
        "no orders here.\n"
        "The orders of 1 unit are in a script that the editor made, \"achillesOrders\". The editor cannot "
        "read it back, so they have no orders here. If you save the mission by the same name, the script stays as "
        "achillesOrders.abl.bak.\n");
}

/// <summary>An objective of a kind that isn't read is left out, and a note says so: none of them goes without a word.</summary>
TEST_CASE("Mission read back: an objective that isn't read is noted")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    const MCEditorTestGame game("readback_unread");

    for (const auto& [kind, note] :
         {std::pair(R"("do": "destroy units", "targets": ["prey 1"])", "Destroy Units"),
          std::pair(R"("do": "guard units", "targets": ["guard 1"])", "Guard Units"),
          std::pair(R"("do": "capture units", "targets": ["prey 1"])", "Capture Units"),
          std::pair(R"("do": "destroy buildings", "targets": ["plant", "left turret"], "number": 1)",
                    "Destroy Buildings"),
          std::pair(R"("do": "hold buildings", "targets": ["plant"])", "Hold Buildings"),
          std::pair(R"("do": "guard force")", "Guard Force"),
          std::pair(R"("do": "decided by events")", "Decided by Events")})
    {
        const std::string notes = LinesOf(ReadPosts(game, {std::format("{{ {} }}", kind)}).Back.Notes);
        const std::string leftOut = std::format("The editor cannot read team 1's objective 2, \"{}\"", note);
        CHECK_EQ(std::format("{}: {}", kind, notes.contains(leftOut) ? leftOut : notes),
                 std::format("{}: {}", kind, leftOut));
    }

    const std::string withPrimaries =
        R"({ "do": "destroy buildings", "targets": ["plant"], "primary": false, "lost once primaries are won": true })";
    CHECK(LinesOf(ReadPosts(game, {withPrimaries}).Back.Notes) != "");

    // One that waits for it would wait for another once it's gone.
    const PostsRead waits = ReadPosts(game, {R"({ "do": "destroy units", "targets": ["prey 1"] })",
                                             R"({ "do": "destroy enemies", "number": 2, "complete previous": true })",
                                             R"({ "do": "let no enemy leave" })"});
    CHECK(LinesOf(waits.Back.Notes)
              .contains(
                  "The editor cannot read team 1's objective 3, \"Destroy Enemies\": it waits for objective 2, which "
                  "the editor cannot read. Your copy will not have it."));
    const std::string left = MCMissionText(waits.Back.Mission);
    CHECK(!left.contains("complete previous"));
    CHECK(!left.contains("destroy enemies"));
    CHECK(left.contains("let no enemy leave"));
}

/// <summary>A profile more units have is read and looked up once, one that isn't there too.</summary>
TEST_CASE("Mission read back: the profile of units of a kind is read once")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    const MCEditorTestGame game("readback_profiles");
    game.TakeUnitArchive();
    std::string text = PostsWith({});

    for (const std::string_view unit : {R"("type": "Mad Cat A", )", R"("type": "Mad Cat W", )"})
    {
        text.replace(text.find(unit), unit.size(), R"("type": "Mad Cat A", "equipment": { "C ER PPC": 1 }, )");
    }

    MapDocument document;
    SaveOnYard(game, document, text);

    for (const bool isThere : {true, false})
    {
        int32_t asked = 0;
        const GameFileReader read = [&, saved = SavedReader(game)](std::string_view path)
        {
            const bool isOwn = lowerOf(path).starts_with("data\\missions\\profiles\\x");
            asked += isOwn ? 1 : 0;
            return isOwn && !isThere ? std::optional<std::vector<uint8_t>>() : saved(path);
        };

        REQUIRE(readMissionBack(*document.map, document.database, SavedMap(YardMap), read).has_value());
        CHECK_EQ(asked, 1);
    }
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

namespace
{
    /// <summary>One of a saved map's files with some of it changed, and what the reading says of that.</summary>
    struct ChangedFile
    {
        std::string_view What;
        std::string File;
        std::string From;
        std::string To;
        /// <summary>A part of the note there is; empty when what changed does nothing, and the mission is read whole.</summary>
        std::string_view Note;
    };

    /// <summary>
    /// The files of <paramref name="read"/> with the first <see cref="ChangedFile::From"/> of <paramref name="change"/>'s file
    /// made its <see cref="ChangedFile::To"/>.
    /// </summary>
    GameFileReader Changed(const GameFileReader& read, const ChangedFile& change)
    {
        return [&read, &change](std::string_view path)
        {
            std::optional<std::vector<uint8_t>> bytes = read(path);

            if (bytes.has_value() && lowerOf(path) == change.File)
            {
                std::string text = LinesOf(*bytes);
                const size_t found = text.find(change.From);
                REQUIRE(found != std::string::npos);
                text.replace(found, change.From.size(), change.To);
                bytes->assign(text.begin(), text.end());
            }

            return bytes;
        };
    }

    /// <summary>Reads the Yard with each of <paramref name="changes"/>, and checks what is noted and that its text is right.</summary>
    void CheckChanges(const MCEditorTestGame& game, const std::vector<ChangedFile>& changes,
                      std::string_view mission = Yard)
    {
        MapDocument document;
        SaveOnYard(game, document, mission);
        const GameFileReader read = SavedReader(game);
        const std::optional<MissionReadBack> whole =
            readMissionBack(*document.map, document.database, SavedMap(YardMap), read);
        REQUIRE(whole.has_value());
        CHECK_EQ(LinesOf(whole->Notes), "");

        for (const ChangedFile& change : changes)
        {
            const std::optional<MissionReadBack> back =
                readMissionBack(*document.map, document.database, SavedMap(YardMap), Changed(read, change));
            REQUIRE(back.has_value());
            const std::string notes = LinesOf(back->Notes);
            CHECK(!change.Note.empty() || !back->IsScriptLost);
            const bool isNoted = change.Note.empty() ? notes.empty() : notes.contains(change.Note);
            CHECK_EQ(std::format("{}: {}", change.What, isNoted ? "noted" : notes),
                     std::format("{}: noted", change.What));

            if (change.Note.empty())
            {
                CHECK_EQ(MCMissionText(back->Mission), MCMissionText(whole->Mission));
            }

            const MCMissionReading reading = MCReadMission(MCMissionText(back->Mission));
            CHECK_EQ(std::format("{}: {}{}", change.What, LinesOf(reading.Mistakes),
                                 LinesOf(mistakesOnMap(*document.map, reading))),
                     std::format("{}: ", change.What));
        }
    }

    std::string YardFile(std::string_view folder, std::string_view ending)
    {
        return std::format("data\\missions\\{}{}{}", folder, YardMap, ending);
    }
}

/// <summary>
/// What an objective's messages make of it settles whether its building is to stand or to go, in the game's words or its
/// numbers for them; and buildings that don't agree on the time or on the wait are no objective of the map editor's.
/// </summary>
TEST_CASE("Mission read back: an objective whose outcome or whose buildings' times don't settle it is left out")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    const MCEditorTestGame game("readback_outcomes");
    const std::string script = YardFile("", ".abl");
    const std::string messages = YardFile("", "_mp.abi");
    constexpr std::string_view Lost = "SetObjectiveStatus(1,FAILED)";
    constexpr std::string_view GuardLeftOut = "The editor cannot read team 1's objective 2, \"Guard Buildings\"";
    constexpr std::string_view DestroyLeftOut = "The editor cannot read team 1's objective 3, \"Destroy Buildings\"";
    CheckChanges(
        game,
        {{"a building lost by the number of it", messages, std::string(Lost), "SetObjectiveStatus(1,2)", ""},
         {"a building won by the number of it", messages, "SetObjectiveStatus(1,SUCCESS)", "SetObjectiveStatus(1,1)",
          ""},
         {"a building neither won nor lost", messages, std::string(Lost), "SetObjectiveStatus(1,3)", GuardLeftOut},
         {"a building won and lost", messages, std::string(Lost),
          std::format("SetObjectiveStatus(1,SUCCESS);\n{}", Lost), GuardLeftOut},
         {"buildings with times of their own", script, "if (gametime > 300) then", "if (gametime > 240) then",
          DestroyLeftOut},
         {"one building that waits and one that doesn't", script, "if ((Objective_1_Decided) AND (isDead(x))) then",
          "if (isDead(x)) then", DestroyLeftOut}},
        PostsWith({R"({ "do": "guard buildings", "targets": ["plant"], "time limit": 10 })",
                   R"({ "do": "destroy buildings", "targets": ["left turret", "right turret"], "time limit": 5,
        "complete previous": true })"}));
}

/// <summary>
/// A unit sent to destroy another ran a script of the 1998 editor's until 0.9.5, which let it fire at any: such a map's
/// orders are still read.
/// </summary>
TEST_CASE("Mission read back: orders to destroy a unit as earlier editors wrote them")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    const MCEditorTestGame game("readback_kill");
    std::string mission(Yard);
    constexpr std::string_view Ambush = R"("do": "ambush")";
    mission.replace(mission.find(Ambush), Ambush.size(), R"("do": "destroy unit", "target": "walker", "speed": "run")");
    MapDocument document;
    SaveOnYard(game, document, mission);
    const auto scout = std::ranges::find(document.map->movers, "scout", &EditorObject::name);
    REQUIRE(scout != document.map->movers.end());
    UnitBrain& brain = *static_cast<MoverObject&>(**scout).brain;

    // The orders in that script's own values, in place of the one unit's that has the mission's script.
    const GameFileReader read = SavedReader(game);
    ChangedFile values{.What = {}, .File = YardFile("warriors\\", "params.fit"), .From = {}, .To = {}, .Note = {}};
    constexpr std::string_view Scripted = "\nl NumCells = 0\nl NumStaticVars = 1\n";
    constexpr std::string_view Block = "[Warrior";
    const std::string text = LinesOf(read(values.File).value_or(std::vector<uint8_t>()));
    const size_t rest = text.find(Scripted);
    REQUIRE(rest != std::string::npos);
    const size_t start = text.rfind(Block, rest);
    const int32_t warrior = std::stoi(text.substr(start + Block.size()));
    const size_t end = text.find(std::format("{}{}]", Block, warrior + 1), start);
    REQUIRE(end != std::string::npos);
    std::ostringstream orders;
    REQUIRE(brain.write(orders, *document.map, warrior));
    values.From = text.substr(start, end - start);
    values.To = orders.str();
    const ChangedFile script{.What = {},
                             .File = YardFile("", ".fit"),
                             .From = std::format("Brain = \"{}Orders\"", YardMap),
                             .To = std::format("Brain = \"{}\"", brain.brainName()),
                             .Note = {}};
    const GameFileReader withValues = Changed(read, values);

    for (const std::list<EditorObject*>* const list : {&document.map->objects, &document.map->movers})
    {
        std::ranges::for_each(*list, [](EditorObject* object) { object->name.clear(); });
    }

    const std::string saved = MCMissionText(missionOf(*document.map));
    const std::optional<MissionReadBack> back =
        readMissionBack(*document.map, document.database, SavedMap(YardMap), Changed(withValues, script));
    REQUIRE(back.has_value());
    CHECK_EQ(LinesOf(back->Notes), "");
    CHECK_EQ(MCMissionText(back->Mission), saved);
    CHECK(saved.contains(R"("do": "destroy unit")"));
}

/// <summary>A stranger's numbers, names and lengths, none of which a save writes: each is noted, and none stops the reading.</summary>
TEST_CASE("Mission read back: what no save writes is noted")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    const MCEditorTestGame game("readback_bounds");
    const std::string fit = YardFile("", ".fit");
    const std::string orders = YardFile("warriors\\", "params.fit");
    const std::string script = YardFile("", ".abl");
    const std::string start = YardFile("", "_init.abi");
    const std::string briefing = YardFile("is", ".txt");
    constexpr std::string_view FirstLine = "Objective_0_Decided = FALSE;";
    std::string includes;
    std::string lines;

    for (int32_t file = 0; file < 1000; file++)
    {
        includes += std::format("#include_ \"file{}.abi\"\n", file);
    }

    for (int32_t line = 0; line < 201'000; line++)
    {
        lines += "Flag1 = FALSE;\n";
    }

    const std::string longText(MCMissionLimit::Briefing + 1, 'a');
    const std::string longName(MCMissionLimit::Objective + 1, 'a');
    CheckChanges(
        game,
        {{"a path of two billion places", orders, "l NumValues = 4", "l NumValues = 2000000000",
          "The editor cannot read unit 3's orders, \"DredCircle01\""},
         {"a path to a place off every map", orders, "Values = \n", "Values = \n1e30,\n",
          "The editor cannot read unit 3's orders, \"DredCircle01\""},
         {"a mech's number for a vehicle", fit, "ObjectProfile = \"PM207400\"", "ObjectProfile = \"PV207400\"",
          "Unit 2 has a type that the editor does not have, \"PV207400\""},
         {"a vehicle's number for a mech", fit, "ObjectProfile = \"PV31500\"", "ObjectProfile = \"PM31500\"",
          "Unit 5 has a type that the editor does not have, \"PM31500\""},
         {"a unit's own file that isn't there", fit, "ObjectProfile = \"PM207400\"", "ObjectProfile = \"x0000000\"",
          "Unit 2 has a type that the editor does not have, \"x0000000\""},
         {"a guard of a building that isn't there", orders, "l Value = 32000", "l Value = 4100",
          "The target of unit 2's orders, \"DredGuard01\", is not on the map"},
         {"an escort of a unit that isn't there", orders, "\"VehicleMember\"\nl Value = 1",
          "\"VehicleMember\"\nl Value = 11", "The target of unit 1's orders, \"DredEscort01\", is not on the map"},
         {"the script's own variable", start, std::string(FirstLine), std::format("x = 43208;\n{}", FirstLine), ""},
         {"a second area", script, "aPoint[2] = 0.0;",
          "aPoint[2] = 0.0;\nif (distancetoposition(PLAYER_FORCE,aPoint) < 50) then sendMessage(1,0); handleMessage; "
          "else if (gettimeleft == 0.0) then sendMessage(1,0); handleMessage; endif; endif;",
          "The editor cannot read team 1's objective 2, \"Move to Area\""},
         {"an area off every map", script, "aPoint[0] = -2539;", "aPoint[0] = 2000000000;",
          "The editor cannot read team 1's objective 2, \"Move to Area\""},
         {"a marker off every map", start, "setObjectivePos(0,",
          "setObjectivePos(0,2000000000.0,0.0,0.0);\nsetObjectivePos(0,", "the script puts a marker off the map"},
         {"a long objective", fit, "\"Destroy the plant\"", std::format("\"{}\"", longName),
          "The text of team 1's objective 1 has 45 letters. Your copy keeps the first 44."},
         {"a long briefing", briefing, "Take it.", longText, "Team 1's briefing has 30001 letters"},
         {"more files than are read", script, "function init;", includes + "function init;",
          "The script has too many files. The editor read 2 of them."},
         {"more lines than are read", start, std::string(FirstLine), lines + std::string(FirstLine),
          "The script has too many lines"},
         {"a time limit no text says to the second", fit, "l TimeLeft =1200", "l TimeLeft =7000",
          "The time limit is 7000 seconds. After 99:59, the editor uses whole minutes, so your copy has 116 minutes."},
         {"fewer than no objectives", fit, "NumInnerSphereObjectives = 3", "NumInnerSphereObjectives = -2147483648",
          "The number of team 1's objectives is -2147483648"}});
}

/// <summary>
/// A script changed by hand, each line of it one the map editor writes somewhere: what it does that a save doesn't, and what
/// a save does that it doesn't, is noted, and what changes nothing isn't.
/// </summary>
TEST_CASE("Mission read back: a script changed by hand is told from what a save writes")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    const MCEditorTestGame game("readback_script");
    const std::string script = YardFile("", ".abl");
    const std::string start = YardFile("", "_init.abi");
    const std::string messages = YardFile("", "_mp.abi");
    constexpr std::string_view Breach = "PerimeterBreach = FALSE;\n\n";
    constexpr int32_t Doubled = 60;
    std::string doubles = "x = 1;\n";

    for (int32_t i = 0; i < Doubled; i++)
    {
        doubles += "x = x + x;\n";
    }

    constexpr std::string_view Count = "                       VictoryLevel = VictoryLevel + 1;\n";
    constexpr std::string_view Betty =
        "                       if (getHomeTeam == PLAYER_FORCE) then\n"
        "                            playBetty(BETTY_OBJECTIVE_COMPLETE);\n"
        "                            if ((VictoryLevel < 2) AND (ClanVictoryLevel < 2)) then\n"
        "                                 PlayDigitalMusic(OBJECTIVE_SUCCESS_MUSIC);\n"
        "                            endif;\n"
        "                       endif;\n";
    CheckChanges(
        game,
        {{"the messages of a success and a failure in each other's place", script, "sendMessage(7,0)",
          "sendMessage(8,0)", "Your copy adds \"Obj_0_Action_1_Success = TRUE\", under \"if (isDead(x)) then\""},
         {"an objective met for no reason", script, std::string(Breach),
          std::format("{}if (gametime >= 60.0) then\nsetObjectiveStatus(3,SUCCESS);\nendif;\n", Breach),
          "\"setObjectiveStatus(3,SUCCESS)\", which meets team 2's objective 1"},
         {"a unit of the map maker's own", script, std::string(Breach), std::format("{}objectCreate(676);\n", Breach),
          "\"objectCreate(676)\", which brings a unit in"},
         {"no objective failed by a team's death", script, "if (ClanForceDead) then", "if (FALSE) then",
          "\"if (FALSE) then\". Your copy says \"if (ClanForceDead) then\""},
         {"a message that meets what it should fail", messages, "SetObjectiveStatus(0,FAILED)",
          "setObjectiveStatus(0,SUCCESS)",
          "Your copy adds \"SetObjectiveStatus(0,FAILED)\", which fails team 1's objective 1"},
         {"a win by fewer objectives", script, "if ((VictoryLevel >= 2) AND", "if ((VictoryLevel >= 1) AND",
          "\"if ((VictoryLevel >= 1) AND (ClanVictoryLevel < 2)) then\". Your copy says"},
         {"units in sooner than they say", script, "(gametime >= 120.0)", "(gametime >= 60.0)",
          "\"if ((NOT UnitsIn_120) AND (gametime >= 60.0)) then\". Your copy says"},
         {"a count that goes up after it is asked for", messages, std::string(Count) + std::string(Betty),
          std::string(Betty) + std::string(Count),
          "\"VictoryLevel = VictoryLevel + 1\" comes after achilles_mp.abi, line 119, \"if (getHomeTeam == "
          "PLAYER_FORCE) then\". Your copy has them in the opposite order."},
         {"an action that is done only sometimes", start, "Obj_0_Action_2_Success = TRUE;",
          "if (gametime > 9.0) then\nObj_0_Action_2_Success = TRUE;\nendif;", ": \"Obj_0_Action_2_Success = TRUE\""},
         {"a name given to another building", start, "objectChangeSides(35768,3);",
          "objectChangeSides(35768,3);\nTurret_Control_009358000 = 34160;",
          ": \"Turret_Control_009358000 = 34160\". Your copy will not have it."},
         {"a side asked for before it is changed", start, "Mech_Bay_009158000Alignment = NEUTRAL;",
          "Mech_Bay_009158000Alignment = CLAN;\nAlarmed = Mech_Bay_009158000Alignment;\n"
          "Mech_Bay_009158000Alignment = NEUTRAL;",
          ": \"Mech_Bay_009158000Alignment = CLAN\""},
         {"two loops", start, "LOP0 = TRUE;", "LOP0 = TRUE;\nfor i = 0 to 3 do\nendfor;\nfor i = 0 to 5 do\nendfor;",
          ": \"for i = 0 to 3 do\""},
         {"places for the computer's mechs' repairs", start, "LOP0 = TRUE;",
          "LOP0 = TRUE;\nMechBays[0] = 34160;\nTotalMechBays = 1;", ""},
         {"a line for every message", messages,
          "endcase;\n\n                 Case 8:", "endcase;\nobjectCreate(676);\nCase 8:", ": \"objectCreate(676)\""},
         {"a second case of a message", messages,
          "Case 9:", "Case 8:\nobjectCreate(676);\nendcase;\nCase 9:", ": \"objectCreate(676)\""},
         {"a lookout point that is off", start, "LOP0 = TRUE;", "LOP0 = FALSE;", ": \"LOP0 = FALSE\""},
         {"a check of an objective that isn't read", script, std::string(Breach),
          std::format("{}if (checkObjectiveStatus(1) == INCOMPLETE) then\nobjectCreate(676);\nendif;\n"
                      "if (checkObjectiveStatus(1) == FAILED) then\nobjectCreate(677);\nendif;\n",
                      Breach),
          ": \"objectCreate(677)\""},
         {"a unit kept in the script's own variable", script, std::string(Breach),
          std::format("{}x = objectCreate(676);\n", Breach), ": \"x = objectCreate(676)\""},
         {"a script that is all a comment", script, "//", "/*", "Your copy adds"},
         {"a line in a comment", script, "if (ClanForceDead) then", "/* if (ClanForceDead) then */ if (FALSE) then",
          "\"if (FALSE) then\". Your copy says \"if (ClanForceDead) then\""},
         {"a comment over lines", script, std::string(Breach),
          std::string(Breach) + "/* objectCreate(676);\nendif;\n */\n", ""},
         {"a value that doubles", script, std::string(Breach), std::string(Breach) + doubles,
          "The script is too large to compare"},
         {"a message's value that doubles", messages, "SetObjectiveStatus(0,FAILED)",
          "sendMessage(8,MsgParams + MsgParams);\nhandleMessage", "The script is too large to compare"},
         {"an area's middle beside its cell's", script, "aPoint[0] = -2539;", "aPoint[0] = -2530;",
          "Your copy says the same about another place"},
         {"an area checked at a height", script, "aPoint[2] = 0.0;", "aPoint[2] = 50.0;",
          "The editor cannot read team 1's objective 2, \"Move to Area\""},
         {"a side that changes again later", start, "Mech_Bay_009158000Alignment = NEUTRAL;",
          "Mech_Bay_009158000Alignment = CLAN;\nif (gametime > 9.0) then\nMech_Bay_009158000Alignment = 3;\nendif;",
          ": \"Mech_Bay_009158000Alignment = 3\""},
         {"another order and look", start, "LOP0 = TRUE;\n     LOP1 = TRUE;",
          "// The lookout points.\nLOP1 = true;\n\nlop0=TRUE;", ""},
         {"a building's side set twice", start, "Mech_Bay_009158000 = 34160;",
          "Mech_Bay_009158000 = 34160;\nobjectChangeSides(Mech_Bay_009158000,CLAN);", ""},
         {"a check that always holds", script, "if (isDead(x)) then",
          "if ((Obj_0_Action_2_Success) AND (isDead(x))) then", ""},
         {"a building by its place", start, "Mech_Bay_009158000 = 34160;",
          "Mech_Bay_009158000 = getTerrainObjectPartId(9,158);", ""},
         {"a message that nothing sends", messages, "PlayPASound = FALSE;",
          "PlayPASound = FALSE;\nsendMessage(MSG_PERIMETER_ALARM_OFF,0);\nhandleMessage;", ""},
         {"a message that sends itself", messages, "SetObjectiveStatus(0,FAILED)",
          "sendMessage(8,0);\nhandleMessage;\nSetObjectiveStatus(0,FAILED)", "The script is too large to compare"}});
}

/// <summary>
/// What a save adds to a map's script is warned of as the map opens where it decides an objective, on its own or in a check
/// the script hasn't got; the end of an objective that only it settles is said by itself.
/// </summary>
TEST_CASE("Mission read back: an objective that a save alone decides is warned of")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    const MCEditorTestGame game("readback_added");
    MapDocument document;
    SaveYard(game, document);
    const GameFileReader read = SavedReader(game);
    const std::string file = YardFile("", ".abl");
    const std::string script = LinesOf(read(file).value_or(std::vector<uint8_t>()));
    // From the check of the third side's end to the end of it, which the next part's heading comes after.
    const size_t from = script.find("            if (ClanForceDead) then");
    const size_t to = script.find("            //---", from);
    REQUIRE(from != std::string::npos);
    REQUIRE(to != std::string::npos);
    const ChangedFile whole{.What = "a check",
                            .File = file,
                            .From = script.substr(from, to - from),
                            .To = {},
                            .Note =
                                "which fails team 2's objective 1, under \"if (checkObjectiveStatus(3) == INCOMPLETE)"};
    const ChangedFile line{.What = "a line",
                           .File = YardFile("", "_mp.abi"),
                           .From = "SetObjectiveStatus(0,FAILED);",
                           .To = {},
                           .Note = "Your copy adds \"SetObjectiveStatus(0,FAILED)\", which fails team 1's objective 1"};

    for (const ChangedFile& change : {whole, line})
    {
        MCTest::Scope named(change.What);
        const std::optional<MissionReadBack> back =
            readMissionBack(*document.map, document.database, SavedMap(YardMap), Changed(read, change));
        REQUIRE(back.has_value());
        CHECK(back->IsScriptLost);
        const std::string notes = LinesOf(back->Notes);
        CHECK_EQ(notes.contains(change.Note) ? "noted" : notes, "noted");
    }
}

/// <summary>A briefing changed by hand keeps all its lines: in the dispatch when they aren't in the map editor's places.</summary>
TEST_CASE("Mission read back: a briefing changed by hand loses no line")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    const MCEditorTestGame game("readback_briefing");
    MapDocument document;
    SaveYard(game, document);
    const GameFileReader read = SavedReader(game);
    constexpr std::string_view Added = "Beware of the yard's dogs.";
    const std::vector<std::pair<std::string, std::string>> places = {
        {"%fs%fc5%c----------%n\n", "{0}{1}%n\n"},
        {"%t12SENSOR PROBE:", "%fc2{1}%n\n{0}"},
        {"%fc1%fm%c**TACTICAL WARNING**%n\n", "{0}{1}%n\n"},
        {"%fc6<<<<END DISPATCH", "{0}\n{1}"},
        {"%fc2Take it.", "{1} Take it."}};

    for (const auto& [mark, with] : places)
    {
        const ChangedFile change{.What = mark,
                                 .File = YardFile("is", ".txt"),
                                 .From = mark,
                                 .To = std::vformat(with, std::make_format_args(mark, Added)),
                                 .Note = {}};
        const std::optional<MissionReadBack> back =
            readMissionBack(*document.map, document.database, SavedMap(YardMap), Changed(read, change));
        REQUIRE(back.has_value());
        const MCMissionBriefing& briefing = back->Mission.Teams[0].Briefing;
        CHECK_EQ(std::format(
                     "{}: {}", mark,
                     (briefing.Objectives + briefing.Description + briefing.TacticalWarnings + briefing.TacticalNotices)
                         .contains(Added)),
                 std::format("{}: true", mark));
        CHECK(!LinesOf(back->Notes).contains("has a different layout"));
    }
}

/// <summary>
/// An escort's direction in 1998's maps is its place in a list, 0 to 7, which the game takes as degrees: the number stays, so
/// a save writes the orders' file they have. Their tactics are the game's numbers.
/// </summary>
TEST_CASE("Mission read back: an escort's direction and tactic keep their numbers")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    const MCEditorTestGame game("readback_escort");
    MapDocument document;
    SaveYard(game, document);
    const GameFileReader read = SavedReader(game);
    const std::string orders = YardFile("warriors\\", "params.fit");

    for (int32_t place = 0; place < static_cast<int32_t>(MCMissionWords::Directions.size()); place++)
    {
        const int32_t tactic = place * 2 + 1;
        const ChangedFile direction{.What = {},
                                    .File = orders,
                                    .From = "\"Direction\"\nl Value = 270",
                                    .To = std::format("\"Direction\"\nl Value = {}", place),
                                    .Note = {}};
        const ChangedFile tactics{.What = {},
                                  .File = orders,
                                  .From = "l Cell = 28\nl MemType = 0\nl Value = 0",
                                  .To = std::format("l Cell = 28\nl MemType = 0\nl Value = {}", tactic),
                                  .Note = {}};
        const GameFileReader old = Changed(read, direction);
        const GameFileReader both = Changed(old, tactics);
        const std::optional<std::vector<uint8_t>> before = both(orders);
        REQUIRE(before.has_value());
        const FinishedMap finished = SavedMap(YardMap);
        const std::optional<MissionReadBack> back =
            readMissionBack(*document.map, document.database, finished,
                            [&](std::string_view path) { return lowerOf(path) == orders ? before : read(path); });
        REQUIRE(back.has_value());
        CHECK_EQ(LinesOf(back->Notes), "");
        CHECK_EQ(back->Mission.Units.front().Orders.Direction, place);
        CHECK_EQ(MCEscortDirection::Of(place), 0);
        CHECK_EQ(back->Mission.Units.front().Orders.Tactic, tactic);

        REQUIRE(document.saveAll(game.MapPath(YardMap), true));
        const std::optional<std::vector<uint8_t>> after = read(orders);
        REQUIRE(after.has_value());
        CHECK_EQ(LinesOf(*after), LinesOf(*before));

        // For the next round's lines.
        std::string text = LinesOf(*after);
        text.replace(text.find(direction.To), direction.To.size(), direction.From);
        text.replace(text.find(tactics.To), tactics.To.size(), tactics.From);
        std::ofstream(game.DataFolder() / "Missions" / "Warriors" / std::format("{}Params.fit", YardMap),
                      std::ios::binary)
            << text;
    }
}

namespace
{
    /// <summary>
    /// Reads mission <paramref name="name"/> on <paramref name="document"/>'s map from files that <paramref name="read"/>
    /// gives cut short, garbled or not at all: it ends, and what it gives is a mission without mistakes.
    /// </summary>
    void CheckDamaged(MapDocument& document, const std::string& name, const GameFileReader& read)
    {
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
                std::optional<std::vector<uint8_t>> bytes = read(path);
                const bool isMission = lowerOf(path).ends_with(std::format("{}.fit", name));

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

            const FinishedMap finished = SavedMap(name);
            const std::optional<MissionReadBack> back =
                readMissionBack(*document.map, document.database, finished, damaged);
            static_cast<void>(finishedMapOf(finished.RoomFile, damaged));

            if (back.has_value())
            {
                const MCMissionReading reading = MCReadMission(MCMissionText(back->Mission));
                CHECK_EQ(std::format("{}, round {}: {}{}", name, round, LinesOf(reading.Mistakes),
                                     LinesOf(mistakesOnMap(*document.map, reading))),
                         std::format("{}, round {}: ", name, round));
            }
        }
    }
}

/// <summary>Files cut short, garbled or missing, of a map the game ships and of one with units and their orders.</summary>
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
    CheckDamaged(document, Name, GameBytes);

    MapDocument yard;
    SaveYard(game, yard);
    CheckDamaged(yard, YardMap, SavedReader(game));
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

            for (const std::string_view saved : {"Missions", "SaveGame", "Terrain"})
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
