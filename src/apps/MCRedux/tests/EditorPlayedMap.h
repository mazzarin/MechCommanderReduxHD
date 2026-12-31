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

#include "ai/MCRefit.h"
#include "gui/MCGuiGlobals.h"
#include "main/MCMissionGlobals.h"
#include "mission/MCKeptNames.h"
#include "mission/MCScenario.h"
#include "network/MCMapUnits.h"
#include "object/MCMover.h"
#include "object/MCObjectQueue.h"
#include "object/MCObjectSystem.h"
#include "object/MCObjectType.h"

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <format>
#include <fstream>
#include <iterator>
#include <map>
#include <memory>
#include <optional>
#include <regex>
#include <set>
#include <string>
#include <string_view>
#include <vector>

namespace MCEditorPlay
{
    inline constexpr std::string_view PlayedMap = "zzorders";
    inline constexpr int32_t FramesPerSecond = 15;
    /// <summary>A map cell's side, in world units.</summary>
    inline constexpr float CellSize = 128.0f / 3.0f;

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
                    // In the folders that are there, however they're spelled: an earlier test's data/savegame is the one
                    // the game reads on Linux.
                    _Files.push_back(MCEditorTestGame::Found(to / entry.path().lexically_relative(from)));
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
    /// Checks that a switch or a counter can have no name that the script <paramref name="script"/> declares, but for those
    /// of <paramref name="mission"/>'s own, and a building's ("Mech_Bay_014013000"), which the script gives no other: with
    /// two of one name it wouldn't run.
    /// </summary>
    inline void CheckNames(const std::string& script, const MCMissionSource& mission)
    {
        std::set<std::string> own;

        for (const MCEventAct kind : {MCEventAct::Switch, MCEventAct::Counter})
        {
            std::ranges::copy(MCKeptInEvents(mission.Events, kind), std::inserter(own, own.end()));
        }

        static const std::regex Declared(
            R"(\b(?:integer|real|boolean|position|function)(?:\s*\[[^\]]*\])?\s+([A-Za-z_][A-Za-z0-9_]*))",
            std::regex::icase);
        static const std::regex Buildings("_[0-9]{9}(?:Alignment)?$");
        std::string free;

        for (auto name = std::sregex_iterator(script.begin(), script.end(), Declared); name != std::sregex_iterator();
             ++name)
        {
            const std::string said = (*name)[1].str();
            const bool isKnown = own.contains(said) || std::regex_search(said, Buildings);
            free += MCIsNameForScripts(said) && !isKnown ? said + " " : "";
        }

        CHECK_EQ(free, "");
    }

    /// <summary>
    /// Makes the map of <paramref name="text"/>'s mission (<see cref="MakeMap"/>), puts the mission on it, saves both, and
    /// gives them to the game in the tests' user folder; saved <paramref name="saves"/> times, as a map worked on is.
    /// <paramref name="scripts"/> are the map maker's own, by their paths in Data\Missions, there before the first save.
    /// </summary>
    inline PlayedMission GiveMap(std::string_view text, int32_t saves = 1,
                                 const std::map<std::string, std::string>& scripts = {})
    {
        MCTestGame::OpenFastFiles();
        const MCEditorTestGame game("editor-play");
        const MCMissionReading reading = MCReadMission(text);
        REQUIRE_EQ(LinesOf(reading.Mistakes), "");

        // A unit's own equipment is put in its type's file, and a train's cars have theirs.
        if (!reading.Mission.TrainCars.empty() ||
            std::ranges::any_of(reading.Mission.Units, [](const auto& unit) { return unit.Equipment.has_value(); }))
        {
            game.TakeUnitArchive();
        }

        MapDocument document;
        MakeMap(document, reading.Mission);
        REQUIRE_EQ(LinesOf(mistakesOnMap(*document.map, reading)), "");
        putMission(*document.map, reading.Mission);

        for (const auto& [path, script] : scripts)
        {
            const std::filesystem::path file = game.DataFolder() / "Missions" / path;
            std::filesystem::create_directories(file.parent_path());
            std::ofstream(file, std::ios::binary) << script;
        }

        for (int32_t save = 0; save < saves; save++)
        {
            const bool saved = document.saveAll(game.MapPath(PlayedMap), true);
            // A script under the map's name before there's such a map was written for it: only a save over the map says that
            // it will run in this one.
            const bool hasOwn = save > 0 && scripts.contains(std::format("{}_OWN.abi", PlayedMap));
            CHECK_EQ(MCEditorTestGame::Said(),
                     hasOwn
                         ? std::format("{}_OWN.abi, the script of the map you replace, will run in this mission too.\n",
                                       PlayedMap)
                         : "");
            REQUIRE(saved);
        }

        for (const std::string_view file : {"{}.ABL", "{}_VAR.ABI"})
        {
            std::ifstream script(MCEditorTestGame::Found(game.DataFolder() / "Missions" /
                                                         std::vformat(file, std::make_format_args(PlayedMap))),
                                 std::ios::binary);
            CheckNames({std::istreambuf_iterator<char>(script), {}}, reading.Mission);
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
                played.Parts[object->name] = document.map->objectPartId(*object);
            }
        }

        played.Files = std::make_unique<GivenFiles>(game.DataFolder());
        return played;
    }

    /// <summary>Takes half of <paramref name="unit"/>'s armor.</summary>
    inline void TakeHalfArmor(MCMover& unit)
    {
        for (int32_t location = 0; location < unit.NumArmorLocations(); location++)
        {
            unit.Armor[location].CurArmor = std::floor(static_cast<float>(unit.Armor[location].MaxArmor) / 2.0f);
        }

        REQUIRE(MCNeedsRefit(unit, false));
    }

    inline bool IsWhole(MCMover& unit)
    {
        return !MCNeedsRefit(unit, false);
    }

    inline void Play(int32_t seconds)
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
    inline bool GoesThereAndBack(const PlayedMission& played, std::string_view name, Place out, Place back,
                                 int32_t seconds)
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

    /// <summary>The file <paramref name="name"/> of the mission given to the game last.</summary>
    inline std::string Written(std::string_view name)
    {
        std::ifstream file(MCEditorTestGame::Found(MCTestGame::UserFolder() / "data" / "Missions" / name),
                           std::ios::binary);
        REQUIRE(file.is_open());
        return {std::istreambuf_iterator<char>(file), {}};
    }

    /// <summary>The mistakes of <paramref name="text"/> on a flat map with its buildings.</summary>
    inline std::string MistakesOf(std::string_view text)
    {
        const MCEditorTestGame game("editor-play");
        const MCMissionReading reading = MCReadMission(text);
        MapDocument document;
        MakeMap(document, reading.Mission);
        return LinesOf(reading.Mistakes) + LinesOf(mistakesOnMap(*document.map, reading));
    }

    /// <summary><paramref name="text"/> with <paramref name="from"/> made <paramref name="to"/>.</summary>
    inline std::string With(std::string_view text, std::string_view from, std::string_view to)
    {
        std::string changed(text);
        const size_t at = changed.find(from);
        REQUIRE(at != std::string::npos);
        return changed.replace(at, from.size(), to);
    }

    /// <summary>How the objectives stand, a letter each in the mission's order: pending, won or lost.</summary>
    inline std::string Stand()
    {
        std::string stand;

        for (int32_t i = 0; i < Scenario()->Objectives.Count(); i++)
        {
            switch (Scenario()->Objectives[i].Status)
            {
                case MCScenarioObjective::Pending:
                    stand += '.';
                    break;
                case MCScenarioObjective::Succeeded:
                    stand += 'W';
                    break;
                case MCScenarioObjective::Failed:
                    stand += 'L';
                    break;
                default:
                    stand += '?';
                    break;
            }
        }

        return stand;
    }

    inline void Destroy(const std::shared_ptr<MCMover>& unit)
    {
        unit->GetObjectType()->HandleDestruction(*unit, 0);
        REQUIRE(unit->IsDestroyed() != 0);
    }

    inline void Destroy(const std::shared_ptr<MCGameObject>& building)
    {
        constexpr int8_t DestroyedStatus = 2;
        building->Status = DestroyedStatus;
        REQUIRE(building->IsDestroyed() != 0);
    }

    /// <summary>The building taken by <paramref name="taker"/>, which goes to it and in.</summary>
    inline void Capture(const PlayedMission& played, std::string_view taker, std::string_view building)
    {
        MCTacticalOrder order;
        order.Reset(MCOrderOrigin::Player, MCTacticalOrderCode::Capture, 0);
        order.Target = played.Building(building);
        order.MoveParams.WayPath.Mode[0] = 1;
        REQUIRE_EQ(played.Unit(taker)->HandleTacticalOrder(order, 1, 0), 0);
    }

    /// <summary>Starts the mission of <paramref name="text"/>, its objectives all pending.</summary>
    inline PlayedMission Start(std::string_view text)
    {
        PlayedMission played = GiveMap(text);
        REQUIRE(MCTestGame::StartPreview(PlayedMap));
        GamePaused = false;
        Play(1);
        return played;
    }
}
