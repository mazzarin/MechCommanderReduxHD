#pragma once

// Port-only (Redux HD): a mission's text put on a map the editor's core makes and saves, given to the game to play: what
// the tests of the editor's missions in play share. Included as EditorTestGame.h is.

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

#include "network/MCMapUnits.h"
#include "object/MCMover.h"
#include "object/MCObjectQueue.h"
#include "object/MCObjectSystem.h"

#include <cmath>
#include <filesystem>
#include <format>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace MCEditorPlay
{
    inline constexpr std::string_view PlayedMap = "zzorders";
    inline constexpr int32_t FramesPerSecond = 15;

    inline void PutBuilding(EditorMap& map, std::string_view type, int32_t col, int32_t row)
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

        /// <summary>A building, which its mission names or its map alone has.</summary>
        std::shared_ptr<MCGameObject> Building(std::string_view name) const
        {
            const auto part = Parts.find(name);
            REQUIRE(part != Parts.end());
            const std::shared_ptr<MCBaseObject> building = ObjectList()->FindObjectFromPart(part->second);
            REQUIRE(building != nullptr);
            return std::static_pointer_cast<MCGameObject>(building);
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

    inline std::string LinesOf(const std::vector<MCTextMistake>& mistakes)
    {
        std::string lines;

        for (const MCTextMistake& mistake : mistakes)
        {
            lines += std::format("{}: {}\n", mistake.At.Line, mistake.What);
        }

        return lines;
    }

    /// <summary>
    /// Makes <paramref name="document"/> a flat map, a match's or a solo mission's as <paramref name="mission"/> is, with
    /// the buildings it names.
    /// </summary>
    inline void MakeMap(MapDocument& document, const MCMissionSource& mission)
    {
        REQUIRE(document.openMissions() != nullptr);
        const std::optional<bool> made =
            document.makeMap(mission.Kind == MCMissionKind::Match,
                             NewMapSettings{.size = 0, .texture = 0, .water = 0, .forest = 0, .hill = 0});
        REQUIRE(made.has_value() && *made);

        for (const MCMissionBuilding& building : mission.Buildings)
        {
            PutBuilding(*document.map, building.Type, building.At.Col, building.At.Row);
        }
    }

    /// <summary>
    /// Makes the map of <paramref name="text"/>'s mission (<see cref="MakeMap"/>), puts the mission on it, saves both, and
    /// gives them to the game in the tests' user folder; saved <paramref name="saves"/> times, as a map worked on is.
    /// </summary>
    inline PlayedMission GiveMap(std::string_view text, int32_t saves = 1)
    {
        MCTestGame::OpenFastFiles();
        const MCEditorTestGame game("editor-play");
        const MCMissionReading reading = MCReadMission(text);
        REQUIRE_EQ(LinesOf(reading.Mistakes), "");
        MapDocument document;
        MakeMap(document, reading.Mission);
        REQUIRE_EQ(LinesOf(mistakesOnMap(*document.map, reading)), "");
        putMission(*document.map, reading.Mission);

        for (int32_t save = 0; save < saves; save++)
        {
            const bool saved = document.saveAll(game.MapPath(PlayedMap), true);
            CHECK_EQ(MCEditorTestGame::Said(), "");
            REQUIRE(saved);
        }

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

    inline void Play(int32_t seconds)
    {
        for (int32_t frame = 0; frame < seconds * FramesPerSecond; frame++)
        {
            MCTestGame::RunFrame(1.0f / static_cast<float>(FramesPerSecond));
        }
    }
}
