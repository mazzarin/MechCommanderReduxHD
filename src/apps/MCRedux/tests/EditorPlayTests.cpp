// Port-only (Redux HD; the workspace's SPEC-mission-files.md): missions the map editor's core saves, played in the game: a
// match map's preview (main/MCPreviewMap.h), its units on their own orders with nobody playing. Built as
// MissionFileTests.cpp is.
#ifndef _WIN32

#include "EditorTestGame.h"

#include "../../MCEditor/MapDocument.h"
#include "../../MCEditor/MapProblems.h"
#include "../../MCEditor/MissionFile.h"
#include "../../MCEditor/MissionRecordSet.h"
#include "../../MCEditor/MoverObject.h"
#include "../../MCEditor/MultiMap.h"
#include "../../MCEditor/ObjectLibrary.h"
#include "../../MCEditor/PieceCatalog.h"
#include "../../MCEditor/StaticObject.h"
#include "../../MCEditor/UnitBrain.h"

#include "gui/MCGuiGlobals.h"
#include "main/MCMissionGlobals.h"
#include "mission/MCScenario.h"
#include "object/MCMechWarrior.h"
#include "network/MCMapUnits.h"
#include "object/MCMover.h"
#include "object/MCObjectQueue.h"
#include "object/MCObjectSystem.h"

#include <cmath>
#include <filesystem>
#include <format>
#include <memory>
#include <map>
#include <string>
#include <vector>

namespace
{
    constexpr std::string_view PlayedMap = "zzorders";
    constexpr int32_t FramesPerSecond = 15;

    constexpr std::string_view Lists = R"({
  "format": 1,
  "kind": "match",
  "title": "Orders",
  "description": "Units on their own.",
  "drop zones": { "team 1": [[176, 66], [182, 66], [188, 66]], "team 2": [[170, 290], [176, 290], [182, 290]] },
  "buildings": {
    "plant": { "type": "Processing Plant", "at": [160, 250] },
    "depot": { "type": "Processing Plant", "at": [160, 200] }
  },
  "units": {
    "walker": {
      "type": "Bulldog", "at": [140, 110], "side": "team 1",
      "orders": [
        { "do": "go to", "path": [[155, 110]], "speed": "run" },
        { "do": "sentry", "until": { "seconds": 10 } },
        { "do": "go to", "path": [[155, 120], [140, 120]] }
      ]
    },
    "rounds": {
      "type": "Bulldog", "at": [115, 135], "side": "team 1",
      "orders": [
        { "do": "patrol linear", "path": [[125, 135], [135, 135]], "rounds": 1, "speed": "run" },
        { "do": "go to", "path": [[150, 135]], "speed": "run" }
      ]
    },
    "sleeper": {
      "type": "Mad Cat W", "at": [100, 165], "side": "team 1",
      "orders": [
        { "do": "ambush", "until": { "seconds": 15 } },
        { "do": "go to", "path": [[120, 165]], "speed": "run" }
      ]
    },
    "looper": {
      "type": "Bulldog", "at": [100, 185], "side": "team 1",
      "orders": [
        { "do": "go to", "path": [[112, 185]], "speed": "run" },
        { "do": "go to", "path": [[100, 185]], "speed": "run", "delay": 5 },
        { "do": "start over" }
      ]
    },
    "leaver": {
      "type": "Bulldog", "at": [100, 205], "side": "team 1",
      "orders": [
        { "do": "none", "until": { "seconds": 5 } },
        { "do": "withdraw" }
      ]
    },
    "wrecker": {
      "type": "Mad Cat W", "at": [140, 250], "side": "team 1",
      "orders": [
        { "do": "destroy structure", "target": "plant" },
        { "do": "go to", "path": [[140, 235]], "speed": "run" }
      ]
    },
    "waiter": {
      "type": "Bulldog", "at": [115, 225], "side": "team 1",
      "orders": [
        { "do": "none", "until": { "destroyed": "plant" } },
        { "do": "go to", "path": [[130, 225]], "speed": "run" }
      ]
    },
    "keeper": {
      "type": "Bulldog", "at": [140, 200], "side": "team 1",
      "orders": [
        { "do": "none", "until": { "captured": "depot" } },
        { "do": "go to", "path": [[140, 185]], "speed": "run" }
      ]
    },
    "pest": {
      "type": "Armored Car", "at": [262, 195], "side": "team 2", "orders": { "do": "destroy unit", "target": "tough" }
    },
    "tough": {
      "type": "Mad Cat W", "at": [250, 195], "side": "team 1",
      "orders": [
        { "do": "none", "until": { "hit": true } },
        { "do": "none", "until": { "damaged to": 97 } },
        { "do": "go to", "path": [[250, 210]], "speed": "run" }
      ]
    },
    "lurker": {
      "type": "Mad Cat W", "at": [248, 245], "side": "third side",
      "orders": [
        { "do": "ambush" },
        { "do": "withdraw" }
      ]
    },
    "passer": {
      "type": "Bulldog", "at": [215, 250], "side": "team 1", "orders": { "do": "go to", "path": [[242, 250]], "delay": 15 }
    },
    "prey": { "type": "Sedan", "at": [225, 105], "side": "team 2", "orders": { "do": "none" } },
    "hunter": {
      "type": "Mad Cat W", "at": [195, 105], "side": "team 1",
      "orders": [
        { "do": "destroy unit", "target": "prey" },
        { "do": "go to", "path": [[195, 120]], "speed": "run" }
      ]
    },
    "leader": { "type": "Bulldog", "at": [200, 160], "side": "team 1", "orders": { "do": "go to", "path": [[230, 160]], "delay": 5 } },
    "friend": {
      "type": "Bulldog", "at": [195, 165], "side": "team 1",
      "orders": [
        { "do": "escort", "target": "leader", "direction": "right", "speed": "run", "until": { "seconds": 50 } },
        { "do": "go to", "path": [[195, 190]], "speed": "run" }
      ]
    },
    "bait": { "type": "Sedan", "at": [235, 230], "side": "team 2", "orders": { "do": "go to", "path": [[205, 230]], "delay": 5 } },
    "watch": {
      "type": "Mad Cat W", "at": [190, 230], "side": "team 1",
      "orders": [
        { "do": "none", "until": { "enemy within": 200 } },
        { "do": "go to", "path": [[190, 250]], "speed": "run", "tactic": "run away" }
      ]
    }
  },
  "objectives": {
    "team 1": [{ "do": "destroy all enemies" }],
    "team 2": [{ "do": "destroy all enemies" }]
  }
}
)";

    void PutBuilding(EditorMap& map, std::string_view type, int32_t col, int32_t row)
    {
        for (const PieceKind& kind : kindsOf(PiecePage::Buildings))
        {
            for (const Piece& piece : piecesOf(PiecePage::Buildings, kind.value))
            {
                if (objectTypeName(piece.art.id) == type)
                {
                    REQUIRE(map.addObject(new StaticObject(piece.art.id, col, row, 0)));
                    return;
                }
            }
        }

        FAIL(std::format("no {}", type));
    }

    /// <summary>A place of <paramref name="text"/>'s mission, in map cells.</summary>
    struct Place
    {
        float Col = 0.0f;
        float Row = 0.0f;
    };

    /// <summary>
    /// A map's files in the tests' user folder, taken out again with it: a later match test in the same folder would
    /// count them among its game's data, and not find them in the other player's.
    /// </summary>
    class GivenFiles
    {
    public:
        explicit GivenFiles(const std::filesystem::path& from)
        {
            const std::filesystem::path to = MCTestGame::UserFolder() / "data";

            for (const auto& entry : std::filesystem::recursive_directory_iterator(from))
            {
                if (entry.is_regular_file() && !entry.is_symlink())
                {
                    _Files.push_back(to / entry.path().lexically_relative(from));
                    std::filesystem::create_directories(_Files.back().parent_path());
                    std::filesystem::copy_file(entry.path(), _Files.back(),
                                               std::filesystem::copy_options::overwrite_existing);
                }
            }
        }

        ~GivenFiles()
        {
            for (const std::filesystem::path& file : _Files)
            {
                std::error_code error;
                std::filesystem::remove(file, error);
            }
        }

        GivenFiles(const GivenFiles&) = delete;
        GivenFiles& operator=(const GivenFiles&) = delete;

    private:
        std::vector<std::filesystem::path> _Files;
    };

    /// <summary>A map of the game's made for a test: where its cells are in play, and its units' part numbers there.</summary>
    struct PlayedMission
    {
        std::unique_ptr<GivenFiles> Files;
        std::map<std::string, int32_t, std::less<>> Parts;
        float HalfSize = 0.0f;

        std::shared_ptr<MCMover> Unit(std::string_view name) const
        {
            const auto part = Parts.find(name);
            REQUIRE(part != Parts.end());
            std::shared_ptr<MCMover> unit = GetMoverFromPartId(part->second);
            REQUIRE(unit != nullptr);
            return unit;
        }

        Place At(std::string_view name) const
        {
            constexpr float CellSize = 128.0f / 3.0f;
            const MCVector3D position = Unit(name)->Position;
            return {(position.X + HalfSize) / CellSize, (HalfSize - position.Y) / CellSize};
        }

        /// <summary>Whether the unit is about where an order leaves it: within a few cells of the place named.</summary>
        bool IsAt(std::string_view name, float col, float row) const
        {
            constexpr float About = 5.0f;
            const Place place = At(name);
            return std::hypot(place.Col - col, place.Row - row) <= About;
        }
    };

    std::string LinesOf(const std::vector<MCTextMistake>& mistakes)
    {
        std::string lines;

        for (const MCTextMistake& mistake : mistakes)
        {
            lines += std::format("{}: {}\n", mistake.At.Line, mistake.What);
        }

        return lines;
    }

    /// <summary>
    /// Makes a flat match map with the buildings <paramref name="text"/>'s mission names, puts the mission on it, saves
    /// both, and gives them to the game in the tests' user folder.
    /// </summary>
    PlayedMission GiveMap(std::string_view text)
    {
        MCTestGame::OpenFastFiles();
        const MCEditorTestGame game("editor-play");
        const MCMissionReading reading = MCReadMission(text);
        REQUIRE_EQ(LinesOf(reading.Mistakes), "");
        MapDocument document;
        REQUIRE(document.openMissions() != nullptr);
        const std::optional<bool> made =
            document.makeMap(true, NewMapSettings{.size = 0, .texture = 0, .water = 0, .forest = 0, .hill = 0});
        REQUIRE(made.has_value() && *made);

        for (const MCMissionBuilding& building : reading.Mission.Buildings)
        {
            PutBuilding(*document.map, building.Type, building.At.Col, building.At.Row);
        }

        REQUIRE_EQ(LinesOf(mistakesOnMap(*document.map, reading)), "");
        putMission(*document.map, reading.Mission);
        const bool saved = document.saveAll(game.MapPath(PlayedMap), true);
        CHECK_EQ(MCEditorTestGame::Said(), "");
        REQUIRE(saved);
        constexpr float TileSize = 128.0f;
        PlayedMission played{.Files = nullptr,
                             .HalfSize = static_cast<float>(document.map->maxRow + 1) * TileSize / 2.0f};

        for (EditorObject* object : document.map->movers)
        {
            const auto& unit = static_cast<const MoverObject&>(*object);
            played.Parts[unit.name] = document.map->unitPartId(unit, unit.side);
        }

        for (const EditorObject* object : document.map->objects)
        {
            if (!object->name.empty())
            {
                int32_t block = 0;
                int32_t vertex = 0;
                int32_t number = 0;
                document.map->structureIndex(*object, &block, &vertex, &number);
                played.Parts[object->name] = MCStructurePartId(block, vertex, number);
            }
        }

        played.Files = std::make_unique<GivenFiles>(game.DataFolder());
        return played;
    }

    void Play(int32_t seconds)
    {
        for (int32_t frame = 0; frame < seconds * FramesPerSecond; frame++)
        {
            MCTestGame::RunFrame(1.0f / static_cast<float>(FramesPerSecond));
        }
    }

    /// <summary>
    /// Plays <paramref name="seconds"/>, and whether the unit went to <paramref name="out"/> in them and then to
    /// <paramref name="back"/>.
    /// </summary>
    bool GoesThereAndBack(const PlayedMission& played, std::string_view name, Place out, Place back, int32_t seconds)
    {
        bool isThere = false;
        bool isBack = false;

        for (int32_t second = 0; second < seconds; second++)
        {
            Play(1);
            isThere = isThere || played.IsAt(name, out.Col, out.Row);
            isBack = isBack || (isThere && played.IsAt(name, back.Col, back.Row));
        }

        return isBack;
    }
}

/// <summary>
/// The units of a match map the editor saved, played with nobody at the controls: each does its orders in turn, by the
/// mission's own script: until an enemy, a time or a loss ends one; asleep and awake again; over and over; and off the
/// map.
/// </summary>
TEST_CASE_ISOLATED("game: units of a map the editor saved do their orders one after another")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    const PlayedMission played = GiveMap(Lists);
    REQUIRE(MCTestGame::StartPreview(PlayedMap));
    GamePaused = false;
    // The scripts' OBJECT_STATUS_SHUTDOWN.
    constexpr int32_t ShutDown = 5;
    const auto isAsleep = [&played](std::string_view name) { return played.Unit(name)->Status == ShutDown; };

    // Ten seconds in: some are on their first order still.
    Play(10);
    CHECK(played.IsAt("walker", 155.0f, 110.0f));
    CHECK(played.IsAt("sleeper", 100.0f, 165.0f));
    CHECK(isAsleep("sleeper"));
    CHECK(isAsleep("lurker"));
    CHECK(played.IsAt("waiter", 115.0f, 225.0f));
    CHECK(played.IsAt("watch", 190.0f, 230.0f));

    // A round of a patrol there and back ends where it turned first.
    CHECK(GoesThereAndBack(played, "rounds", {.Col = 135.0f, .Row = 135.0f}, {.Col = 125.0f, .Row = 135.0f}, 35));

    // The escort keeps to the right of its leader, which went along the map's columns: down its rows.
    const Place leader = played.At("leader");
    const Place escort = played.At("friend");
    CHECK(played.IsAt("leader", 230.0f, 160.0f));
    CHECK(escort.Row - leader.Row > 3.0f);
    CHECK(std::fabs(escort.Col - leader.Col) < 3.0f);

    // Taken by a team's unit, as the building is marked then.
    CHECK(played.IsAt("keeper", 140.0f, 200.0f));
    const std::shared_ptr<MCBaseObject> depot = ObjectList()->FindObjectFromPart(played.Parts.find("depot")->second);
    REQUIRE(depot != nullptr);
    static_cast<MCGameObject&>(*depot).SetCaptured();

    Play(45);
    CHECK(played.IsAt("keeper", 140.0f, 185.0f));
    CHECK(played.IsAt("tough", 250.0f, 210.0f));
    CHECK(played.IsAt("walker", 140.0f, 120.0f));
    CHECK(played.IsAt("rounds", 150.0f, 135.0f));
    CHECK(played.IsAt("sleeper", 120.0f, 165.0f));
    CHECK(!isAsleep("sleeper"));
    CHECK(played.Unit("leaver")->Withdrawing);
    CHECK(played.IsAt("wrecker", 140.0f, 235.0f));
    CHECK(played.IsAt("waiter", 130.0f, 225.0f));
    CHECK(played.Unit("prey")->IsDestroyed() != 0);
    CHECK(played.IsAt("hunter", 195.0f, 120.0f));
    CHECK(played.IsAt("watch", 190.0f, 250.0f));
    // The third side's, woken by a team's unit that came near.
    CHECK(!isAsleep("lurker"));
    CHECK(played.Unit("lurker")->Withdrawing);

    // Start over: back and forth between its two places for as long as it's played.
    CHECK(GoesThereAndBack(played, "looper", {.Col = 112.0f, .Row = 185.0f}, {.Col = 100.0f, .Row = 185.0f}, 40));
}
#endif
