// Port-only (Redux HD; the workspace's SPEC-mission-files.md): the missions of the game's campaigns, and solo ones, in the
// map editor (MCEditor/SoloReadBack.cpp): opened from their files with their units and objectives, and saved as a map maker's
// own. Built as MissionFileTests.cpp is.
#ifndef _WIN32

#include "EditorTestFiles.h"
#include "EditorTestGame.h"
#include "MCFastFileFixture.h"

#include "../../MCEditor/DaoDatabase.h"
#include "../../MCEditor/EditorMap.h"
#include "../../MCEditor/FinishedMaps.h"
#include "../../MCEditor/GameFiles.h"
#include "../../MCEditor/MapDocument.h"
#include "../../MCEditor/MissionEvents.h"
#include "../../MCEditor/MissionFile.h"
#include "../../MCEditor/MissionRecordSet.h"
#include "../../MCEditor/MissionScriptMeaning.h"
#include "../../MCEditor/MissionScriptText.h"
#include "../../MCEditor/MoverObject.h"
#include "../../MCEditor/Objective.h"
#include "../../MCEditor/OwnScript.h"
#include "../../MCEditor/ScriptCarry.h"
#include "../../MCEditor/ScriptMistake.h"
#include "../../MCEditor/WaysOut.h"

#include "abl/MCAblRuntime.h"
#include "fakes/MCMemoryFileSource.h"
#include "main/MCGameContext.h"
#include "mission/MCEventSentence.h"
#include "mission/MCMissionSource.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <filesystem>
#include <format>
#include <functional>
#include <initializer_list>
#include <map>
#include <memory>
#include <optional>
#include <ranges>
#include <set>
#include <string>
#include <string_view>
#include <tuple>
#include <utility>
#include <vector>

namespace
{
    using namespace MCEditorTestFiles;
    using MCFastFileFixture::BuildFastFile;
    using MCFastFileFixture::FastEntry;

    constexpr const char* CopyName = "mycopy";

    std::string Lowered(std::string text)
    {
        std::ranges::transform(text, text.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
        return text;
    }

    const MapListing* ByRoom(const std::vector<MapListing>& maps, std::string_view room)
    {
        const auto found = std::ranges::find(maps, room, &MapListing::room);
        return found != maps.end() ? &*found : nullptr;
    }

    /// <summary>
    /// The parts of the mission <paramref name="fit"/>, each by its number: its file, its team, whether it is there and its
    /// brain. Those of the player's own force aren't.
    /// </summary>
    std::multiset<std::string> PartsOf(const std::string& fit)
    {
        const FitText mission(fit);
        std::multiset<std::string> parts;

        for (int32_t i = 1; i <= mission.whole("Parts", "NumParts"); i++)
        {
            const std::string part = std::format("Part{}", i);
            const bool isPlayers = Lowered(mission.find(part, "PlayerPart").value_or("")) == "true";
            const int32_t active = mission.whole(part, "Active", 1);
            const int32_t exists = mission.whole(part, "Exists", 1);

            if (isPlayers && (active != 0 || exists != 1))
            {
                continue;
            }

            const std::string profile = Lowered(mission.find(part, "ObjectProfile").value_or(""));
            // A train's car has no pilot.
            const bool isUnit = profile.starts_with("pm") || profile.starts_with("pv");
            const std::string warrior = std::format("Warrior{}", mission.whole(part, "Pilot"));
            // Where it was, between two cells or with another at one place as it may be.
            constexpr int32_t WholeTurn = 360;
            const int32_t turned = (mission.whole(part, "Rotation") % WholeTurn + WholeTurn) % WholeTurn;
            parts.insert(std::format("{} of team {}, active {}, there {}, {}, at {}, {}, turned {}", profile,
                                     mission.whole(part, "TeamID"), active, exists,
                                     isUnit ? Lowered(mission.find(warrior, "Brain").value_or("")) : "no brain",
                                     mission.whole(part, "PositionX"), mission.whole(part, "PositionY"), turned));
        }

        return parts;
    }

    /// <summary>
    /// The units of the mission <paramref name="fit"/> by the numbers that the game gives them as it starts it: each group's
    /// first five by their new part numbers, the player's own taken out, and the others by the numbers the file has
    /// (MCLogistics::WriteStartFile).
    /// </summary>
    std::multiset<std::string> NumberedOf(const std::string& fit)
    {
        constexpr size_t Renumbered = 5;
        const FitText mission(fit);
        std::vector<int32_t> started;

        for (int32_t i = 1; i <= mission.whole("Parts", "NumParts"); i++)
        {
            if (Lowered(mission.find(std::format("Part{}", i), "PlayerPart").value_or("")) != "true")
            {
                started.push_back(i);
            }
        }

        std::multiset<std::string> units;

        for (int32_t commander = 1; commander <= 2; commander++)
        {
            for (int32_t group = 0;; group++)
            {
                const std::optional<std::string> mates =
                    mission.find(std::format("Commander{}Group:{}", commander, group), "Mates");

                if (!mates.has_value())
                {
                    break;
                }

                size_t place = 0;

                for (const auto word : std::views::split(*mates, ','))
                {
                    int32_t part = std::stoi(std::string(word.begin(), word.end()));

                    if (part > 0 && place >= Renumbered)
                    {
                        part = static_cast<size_t>(part) <= started.size() ? started[static_cast<size_t>(part) - 1] : 0;
                    }

                    if (part > 0)
                    {
                        units.insert(std::format(
                            "{}, {}, {}: {}", commander, group, place,
                            Lowered(mission.find(std::format("Part{}", part), "ObjectProfile").value_or("none"))));
                    }

                    place++;
                }
            }
        }

        return units;
    }

    /// <summary>Where the player's units start in the mission <paramref name="fit"/>, as many as each drop zone takes.</summary>
    std::multiset<std::string> ZonesOf(const std::string& fit)
    {
        const FitText mission(fit);
        std::multiset<std::string> places;

        for (int32_t zone = 0; zone < mission.whole("Campaign", "NumDropZones"); zone++)
        {
            const std::string block = std::format("DropZone{}", zone);
            const auto numberOf = [&mission, &block](std::string_view key, int32_t unit)
            { return mission.number(block, std::format("{}{}", key, unit)).value_or(0.0); };

            for (int32_t unit = 0; unit < mission.whole(block, "NumSlots"); unit++)
            {
                places.insert(std::format("{}, {}: {}, {}, turned {}", zone, unit,
                                          mission.number(block, "PositionX").value_or(0.0) + numberOf("OffsetX", unit),
                                          mission.number(block, "PositionY").value_or(0.0) + numberOf("OffsetY", unit),
                                          numberOf("Rotation", unit)));
            }
        }

        return places;
    }

    std::string LinesOf(const std::multiset<std::string>& parts)
    {
        std::string lines;

        for (const std::string& part : parts)
        {
            lines += part + "\n";
        }

        return lines;
    }

    constexpr std::string_view ScriptPath = "data\\missions\\mission.abl";

    /// <summary>Reads the script "mission", <paramref name="script"/>, and no other file.</summary>
    GameFileReader ReaderOf(std::string script)
    {
        return [script = std::move(script)](std::string_view path)
        {
            return path == ScriptPath ? std::optional(std::vector<uint8_t>(script.begin(), script.end()))
                                      : std::nullopt;
        };
    }

    void AddDeedLines(const ScriptDeed& deed, std::set<size_t>& lines)
    {
        lines.insert(deed.line);
        std::ranges::for_each(deed.then, [&lines](const ScriptDeed& one) { AddDeedLines(one, lines); });
        std::ranges::for_each(deed.otherwise, [&lines](const ScriptDeed& one) { AddDeedLines(one, lines); });
    }

    /// <summary>
    /// The own part that a save's script, <paramref name="saved"/>, gets for what only <paramref name="original"/> does, where
    /// the units' scripts have the names <paramref name="taken"/> too.
    /// </summary>
    CarriedPart CarriedOf(const std::string& original, const std::string& saved, std::set<std::string> taken = {})
    {
        const GameFileReader readOriginal = ReaderOf(original);
        const GameFileReader readSaved = ReaderOf(saved);
        const MissionScript script(readOriginal, "mission");
        const MissionScript copy(readSaved, "mission");
        const auto numbers = []
        {
            return ScriptNumbers{.building = [](int32_t number) { return number; },
                                 .place = [](int32_t x, int32_t y) { return std::format("{},{}", x, y); },
                                 .objectives = {},
                                 .leftOut = {}};
        };

        const ScriptMeaning own(script, numbers());
        const ScriptMeaning other(copy, numbers());
        const ScriptOutline outline(script);
        ScriptToCarry carry{.lines = {}, .last = {}, .used = {}, .taken = std::move(taken)};

        for (const ScriptDifference& difference : scriptDifferences(own.parts(), other.parts()).onlyFirst)
        {
            AddDeedLines(*difference.deed, carry.lines);
        }

        for (const ScriptDeed* const deed :
             orderOfCarried(own.parts(), other.parts(), carry.lines,
                            [&outline](std::string_view name) { return outline.isScratch(name); })
                 .last)
        {
            AddDeedLines(*deed, carry.last);
        }

        return carriedPart(outline, ScriptOutline(copy), carry, "Test");
    }

    /// <summary>What the script "mission" returns in each of its first passes, run as the game does, "0 0 1".</summary>
    std::string PlayedPasses(const std::string& script, const std::string& ownPart)
    {
        constexpr int32_t Passes = 6;
        MCTestContextScope scope;
        MCMemoryFileSource& files = scope.Context().SetFiles(std::make_unique<MCMemoryFileSource>());
        files.AddFile(ScriptPath, script);
        files.AddFile("data\\missions\\mission_own.abi", ownPart);
        AblInit({});
        std::string returned;

        if (const int32_t handle = AblPreProcess(std::string(ScriptPath)); handle >= 0)
        {
            const std::shared_ptr<MCAblModule> module = MCAblModule::Create(handle);

            for (int32_t pass = 0; pass < Passes; pass++)
            {
                const auto ran = module->Run({});
                returned += ran.has_value() ? std::format("{} ", module->ReturnValue()) : ran.error().Message();
            }
        }

        AblClose();
        return returned;
    }

    /// <summary><paramref name="text"/> with <paramref name="added"/> after the first <paramref name="mark"/>, a line.</summary>
    std::string WithAfter(std::string text, std::string_view mark, std::string_view added)
    {
        const size_t at = text.find(mark);
        REQUIRE(at != std::string::npos);
        return text.insert(at + mark.size(), added);
    }

    /// <summary>Changes a mission's file and its script.</summary>
    using Change = std::function<void(std::string& mission, std::string& script)>;

    /// <summary>What follows a solo mission's name in its files' own, which 1998's editor gives a number.</summary>
    constexpr std::string_view NumberSuffix = "_7b42_11d3";

    /// <summary>The file that says which mission's files a solo mission's save is for.</summary>
    std::string CampaignOf(std::string_view mission)
    {
        return std::format("FITini\r\n[Scenarios]\r\nul numScenarios = 1\r\nul LastScenario = 0\r\n"
                           "st Scenario0 = \"{}\"\t// its files\r\nFITend\r\n",
                           mission);
    }

    void PutSave(const MCEditorTestGame& game, std::string_view room)
    {
        WriteBytes(game.SavesFolder() / std::format("{}.sol", room), "FITini\r\nFITend\r\n");
    }

    /// <summary>
    /// Puts a solo mission, <paramref name="room"/>, in the game's folder: the game's <paramref name="mission"/> with the
    /// script <paramref name="script"/>, both with <paramref name="change"/>, and <paramref name="others"/> by their paths in
    /// the missions' folder.
    /// </summary>
    void PutSolo(const MCEditorTestGame& game, std::string_view room, std::string_view mission, std::string_view script,
                 const Change& change, const std::map<std::string, std::string>& others = {})
    {
        const std::string number = std::format("{}{}", room.substr(0, room.find(' ')), NumberSuffix);
        const GameFiles files(EditorDataPath() + "\\");
        std::string fit = TextOf(files, std::format("data\\missions\\{}.fit", mission));
        std::string text = TextOf(files, std::format("data\\missions\\{}.abl", script));
        constexpr std::string_view Named = "st ScenarioScript = \"";
        const size_t name = fit.find(Named);
        REQUIRE(name != std::string::npos);
        REQUIRE(!text.empty());
        fit.replace(name + Named.size(), script.size(), number);
        change(fit, text);
        const auto entry = [](const std::string& file, const std::string& bytes)
        {
            return FastEntry{.Name = "data\\missions\\" + file,
                             .Data = std::vector<uint8_t>(bytes.begin(), bytes.end())};
        };

        std::vector<FastEntry> entries = {entry(number + ".fit", fit), entry(number + ".abl", text),
                                          entry(std::format("campaign{}.fit", room), CampaignOf(number))};

        for (const auto& [file, bytes] : others)
        {
            entries.push_back(entry(file, bytes));
        }

        const std::vector<uint8_t> archive = BuildFastFile(entries);
        WriteBytes(game.DataFolder().parent_path() / std::format("{}.fst", number),
                   std::string(archive.begin(), archive.end()));
        PutSave(game, room);
    }

    void OpenSolo(MapDocument& document, std::string_view room)
    {
        REQUIRE(document.openMissions() != nullptr);
        const std::vector<MapListing> maps = document.listMaps();
        const MapListing* const map = ByRoom(maps, room);
        REQUIRE(map != nullptr);
        CHECK(map->match == std::optional(false));
        REQUIRE(document.openMission(map->name, false, map->room));
    }

    /// <summary>What a copy of a solo mission has: its script with what that includes, its own part, and what is said of it.</summary>
    struct SoloCopy
    {
        std::string script;
        std::string own;
        std::string notes;
        bool isLost = false;
        std::string mistake;
        size_t keptPlaces = 0;
    };

    std::string NotesOf(const MapDocument& document)
    {
        std::string notes;

        for (const std::string& note : document.readBackNotes.value_or(std::vector<std::string>()))
        {
            notes += note + "\n";
        }

        return notes;
    }

    /// <summary>Copies <paramref name="document"/>'s mission, the one of <paramref name="room"/>.</summary>
    SoloCopy CopyOf(const MCEditorTestGame& game, std::string_view room, MapDocument& document)
    {
        SoloCopy copy{
            .script = {}, .own = {}, .notes = NotesOf(document), .isLost = document.isScriptLost, .mistake = {}};
        copy.keptPlaces = static_cast<size_t>(
            std::ranges::count_if(document.map->movers, [](const EditorObject* unit)
                                  { return static_cast<const MoverObject*>(unit)->keptPlace.has_value(); }));

        const std::string name = std::format("copyof{}", room.substr(0, room.find(' ')));
        const bool saved = document.saveAll(game.MapPath(name), true);
        CHECK_EQ(std::format("{}: {}", room, saved ? "saved" : MCEditorTestGame::Said()),
                 std::format("{}: saved", room));
        const GameFiles files(EditorDataPath() + "\\");
        copy.script = TextOf(files, std::format("data\\missions\\{}.abl", name));
        copy.own = TextOf(files, std::format("data\\missions\\{}{}", name, OWN_SCRIPT_SUFFIX));
        copy.mistake = scriptMistakeOf(CString(name.c_str()), false, readerOf(files)).mistake.value_or("none");
        return copy;
    }

    SoloCopy CopyOf(const MCEditorTestGame& game, std::string_view room)
    {
        MapDocument document;
        OpenSolo(document, room);
        return CopyOf(game, room, document);
    }

    /// <summary>Opens the saved mission <paramref name="name"/> from its files, as another player's that has no text.</summary>
    void OpenFinished(MapDocument& document, const MCEditorTestGame& game, const std::string& name)
    {
        const std::string room = "again" + name;
        std::filesystem::remove(game.TextPath(name));
        WriteBytes(game.DataFolder() / "Missions" / std::format("campaign{}.fit", room), CampaignOf(name));
        PutSave(game, room);
        REQUIRE(document.openMissions() != nullptr);
        REQUIRE(document.openMission(name.c_str(), false, room));
    }

    void Put(std::string& text, std::string_view before, std::string_view added)
    {
        const size_t at = text.find(before);
        REQUIRE(at != std::string::npos);
        text.insert(at, added);
    }

    void Drop(std::string& text, std::string_view dropped)
    {
        const size_t at = text.find(dropped);
        REQUIRE(at != std::string::npos);
        text.erase(at, dropped.size());
    }

    /// <summary>A solo mission of 1998's, the file with its look-outs, and where its script returns its result.</summary>
    constexpr std::string_view AceHunt = "acehunt";
    constexpr std::string_view AceHuntScript = "mcxs0401";
    constexpr std::string_view AceHuntLookouts = "4_1MXLP.ABI";
    constexpr std::string_view Returning =
        "            //---------------------------------------\r\n            // RETURN RESULT";

    /// <summary>The events of <paramref name="document"/>'s mission in words, one after the other.</summary>
    std::string eventsOf(const MapDocument& document)
    {
        const MCMissionSource mission = missionOf(*document.map);
        std::string said;

        for (const MCMissionEvent& event : mission.Events)
        {
            said += event.Name + "\n";
            std::ranges::for_each(event.When, [&](const MCEventCondition& ask)
                                  { said += "  " + MCEventSentence(ask, mission) + "\n"; });
            std::ranges::for_each(event.Do, [&](const MCEventAction& act)
                                  { said += "  - " + MCEventSentence(act, mission) + "\n"; });
        }

        return said;
    }

    /// <summary>What no event does, so that a copy keeps what its script does by hand.</summary>
    constexpr std::string_view NoEventDoes =
        "            while (gametime < 0.0) do\r\n                  Flag10 = FALSE;\r\n"
        "            endwhile;\r\n\r\n";

    /// <summary>Has <paramref name="script"/> stay a script in a copy, but for what has an event of its own.</summary>
    void KeepAsScript(std::string& script)
    {
        Put(script, Returning, NoEventDoes);
    }

    std::string Including(std::string_view file)
    {
        return std::format("#include_ \"{}\"", file);
    }

    /// <summary>Puts what is in <paramref name="file"/>, which <paramref name="script"/> includes, in its place there.</summary>
    void Inline(std::string& script, std::string_view file)
    {
        const GameFiles files(EditorDataPath() + "\\");
        const std::string text = TextOf(files, std::format("data\\missions\\{}", file));
        REQUIRE(!text.empty());
        Put(script, Including(file), text + "\r\n");
        Drop(script, Including(file));
    }

    /// <summary>Whether a unit of the original's is awake as the mission starts.</summary>
    constexpr std::string_view IsAwake = "l Active                =  1";
    constexpr std::string_view IsAsleep = "l Active                =  0";

    /// <summary>Has <paramref name="by"/> for the first <paramref name="replaced"/> after <paramref name="mark"/>.</summary>
    void Replace(std::string& text, std::string_view replaced, std::string_view by, std::string_view mark = {})
    {
        const size_t at = text.find(replaced, text.find(mark));
        REQUIRE(at != std::string::npos);
        text.replace(at, replaced.size(), by);
    }

    /// <summary>What is to be so of a campaign's mission.</summary>
    struct Wanted
    {
        std::string_view Room;
        size_t Cars = 0;
        size_t Joining = 0;
        size_t OwnUnits = 0;
        size_t LeftAlone = 0;
        int32_t Music = 0;
        std::vector<MCObjectiveKind> Objectives;
        /// <summary>The first objective's own time limit, in seconds.</summary>
        int32_t FirstLimit = 0;
    };
}

/// <summary>
/// The missions of 1998's campaigns open with their units and objectives. A copy has every unit with the brain it had, its
/// script compiles, and what the original's script does by hand is events.
/// </summary>
TEST_CASE("Solo read back: a campaign's mission opens whole, and a copy of it plays as it did")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    constexpr auto Destroy = MCObjectiveKind::DestroyBuildings;
    constexpr auto Capture = MCObjectiveKind::CaptureBuildings;
    constexpr auto ByScript = MCObjectiveKind::ByEvents;
    const std::vector<Wanted> missions = {
        {.Room = "mis0101", .LeftAlone = 5, .Objectives = {Destroy, Destroy, ByScript}},
        {.Room = "mis0103", .Joining = 1, .Objectives = {ByScript, ByScript}},
        {.Room = "mis0205", .Cars = 11, .Objectives = {ByScript}},
        {.Room = "mis0305", .Joining = 3, .Objectives = {ByScript, ByScript, ByScript, ByScript}},
        {.Room = "mis0206", .Objectives = {Capture, ByScript}, .FirstLimit = 360},
        {.Room = "mis0401", .Cars = 13, .Joining = 2, .Objectives = {ByScript, Destroy}},
        {.Room = "mis0406", .LeftAlone = 16, .Objectives = {Destroy, Destroy, Destroy}},
        {.Room = "mis0502", .LeftAlone = 2, .Objectives = {MCObjectiveKind::DestroyAll}},
        {.Room = "mcx0203",
         .LeftAlone = 8,
         .Music = 3,
         .Objectives = {Capture, Destroy, Destroy, Destroy, Destroy, Destroy}},
        {.Room = "mcx0304",
         .OwnUnits = 2,
         .LeftAlone = 48,
         .Music = 4,
         .Objectives = {Destroy, ByScript, Destroy, ByScript}}};

    const MCEditorTestGame game("solo-campaign");
    game.TakeMapArchive();
    game.TakeUnitArchive();
    MapDocument document;
    REQUIRE(document.openMissions() != nullptr);
    const std::vector<MapListing> maps = document.listMaps();

    for (const Wanted& wanted : missions)
    {
        const std::string room(wanted.Room);
        const MapListing* const map = ByRoom(maps, room);
        REQUIRE(map != nullptr);
        CHECK_EQ(std::format("{}: {}", room, map->match == std::optional(false)), std::format("{}: true", room));
        REQUIRE(document.openMission(map->name, false, map->room));
        CHECK(!document.isScriptLost);
        // Before the first save too, which writes the own part that some units' scripts have names of (mis0101's Uller).
        CHECK_EQ(document.scriptMistake().value_or("none"), "none");
        // One in it is told of the file that the save will write.
        CHECK(scriptMistakeWith(*document.map, "function OwnPass;\ncode\n    nothingOfTheName;\nendfunction;\n", "mine")
                  .mistake.value_or("none")
                  .starts_with("The script mine_OWN.abi has a mistake on line 3"));

        const MCMissionSource mission = missionOf(*document.map);
        CHECK(mission.Kind == MCMissionKind::Solo);
        // What the campaign brings is the map maker's to give.
        CHECK(NotesOf(document).contains("Your copy has no units for the player"));
        CHECK(mission.Force.Units.empty());
        const auto count = [](const auto& things, const auto& is)
        { return static_cast<size_t>(std::ranges::count_if(things, is)); };
        CHECK_EQ(
            std::format("{}: {} cars, {} joining, {} of their own files, {} left alone, music {}", room,
                        mission.TrainCars.size(), count(mission.Units, &MCMissionUnitSource::JoinsPlayer),
                        count(mission.Units, [](const MCMissionUnitSource& unit) { return !unit.UnitFile.empty(); }),
                        count(mission.Buildings, &MCMissionBuilding::IsLeftAlone), mission.MusicTrack),
            std::format("{}: {} cars, {} joining, {} of their own files, {} left alone, music {}", room, wanted.Cars,
                        wanted.Joining, wanted.OwnUnits, wanted.LeftAlone, wanted.Music));
        REQUIRE_EQ(mission.Objectives[0].size(), wanted.Objectives.size());
        CHECK_EQ(mission.Objectives[0].front().TimeLimit, wanted.FirstLimit);
        const GameFiles files(EditorDataPath() + "\\");
        const std::string original = TextOf(files, std::format("data\\missions\\{}.fit", room));

        for (size_t i = 0; i < wanted.Objectives.size(); i++)
        {
            const MCMissionObjective& objective = mission.Objectives[0][i];
            CHECK_EQ(static_cast<int32_t>(objective.Do), static_cast<int32_t>(wanted.Objectives[i]));
            // What the script decides, events of the map maker's do in the copy.
            CHECK(!objective.IsByScript);
            CHECK_EQ(objective.Reward, FitText(original).whole(std::format("Objective{}", i), "Points"));
        }

        const std::vector<std::string> warnings = eventWarnings(*document.map);
        CHECK_EQ(LinesOf(std::multiset<std::string>(warnings.begin(), warnings.end())), "");
        // A copy of the one before it has the script of its events once its text is gone.
        std::filesystem::remove(game.DataFolder() / "Missions" / std::format("{}{}", CopyName, OWN_SCRIPT_SUFFIX));

        const bool saved = document.saveAll(game.MapPath(CopyName), true);
        CHECK_EQ(std::format("{}: {}", room, saved ? "saved" : MCEditorTestGame::Said()),
                 std::format("{}: saved", room));
        const std::string copy = TextOf(files, std::format("data\\missions\\{}.fit", CopyName));
        CHECK_EQ(LinesOf(PartsOf(copy)), LinesOf(PartsOf(original)));
        CHECK_EQ(LinesOf(NumberedOf(copy)), LinesOf(NumberedOf(original)));
        CHECK(!ZonesOf(original).empty());
        CHECK_EQ(LinesOf(ZonesOf(copy)), LinesOf(ZonesOf(original)));

        // Its ground is the same, and so are the ways that its units go over it.
        const auto routesOf = [&files](std::string_view ground)
        { return TextOf(files, std::format("data\\terrain\\{}.gmm", ground)); };
        CHECK(!routesOf(CopyName).empty());
        CHECK(routesOf(CopyName) == routesOf(map->name.GetString()));

        // Its buildings and trees are where they were. A flag is an objective's, put there with it.
        const auto objectsOf = [&files](std::string_view ground)
        { return ObjectPlaces(TextOf(files, std::format("data\\terrain\\{}.obj", ground))); };
        std::vector<std::string> moved;
        std::ranges::set_symmetric_difference(objectsOf(CopyName), objectsOf(map->name.GetString()),
                                              std::back_inserter(moved));
        std::erase_if(moved, [](const std::string& place) { return place.starts_with(ObjectiveFlag); });
        CHECK_EQ(std::format("{}: {}", room, LinesOf(std::multiset<std::string>(moved.begin(), moved.end()))),
                 std::format("{}: ", room));

        // Those that join the player are the last parts: the game takes them out, and leaves some lists of the parts' numbers
        // as they were (1998's: past a group's fifth unit). The cars are the first.
        // Each has the pilot it had.
        const FitText parts(copy);
        const FitText originals(original);
        const int32_t last = parts.whole("Parts", "NumParts");
        const int32_t before = originals.whole("Parts", "NumParts") - last;
        const auto pilotOf = [](const FitText& fit, int32_t part)
        {
            const int32_t pilot = fit.whole(std::format("Part{}", part), "Pilot");
            return Lowered(fit.find(std::format("Warrior{}", pilot), "Profile").value_or("none"));
        };

        for (int32_t i = 1; i <= last; i++)
        {
            const bool isPlayers = Lowered(parts.find(std::format("Part{}", i), "PlayerPart").value_or("")) == "true";
            CHECK_EQ(std::format("{}: part {}, {}", room, i, isPlayers),
                     std::format("{}: part {}, {}", room, i, i > last - static_cast<int32_t>(wanted.Joining)));

            if (isPlayers)
            {
                CHECK_EQ(pilotOf(parts, i), pilotOf(originals, i + before));
            }
        }

        // The game has the first of those of a kind in the last one's place: 3-5's Mine Layer, the last, is the northmost.
        if (room == "mis0305")
        {
            const auto isJoining = [](const MCMissionUnitSource& unit) { return unit.JoinsPlayer; };
            std::vector<MCMissionUnitSource> joining;
            std::ranges::copy_if(mission.Units, std::back_inserter(joining), isJoining);
            const auto northmost =
                std::ranges::min_element(joining, {}, [](const MCMissionUnitSource& unit) { return unit.At.Row; });
            REQUIRE(northmost != joining.end());
            CHECK_EQ(northmost->Type, "Mine Layer");
        }

        for (size_t car = 1; car <= wanted.Cars; car++)
        {
            const std::string part = std::format("Part{}", car);
            CHECK_EQ(Lowered(FitText(copy).find(part, "ObjectProfile").value_or("none")),
                     Lowered(FitText(original).find(part, "ObjectProfile").value_or("")));
        }

        CHECK_EQ(scriptMistakeOf(CopyName, false, readerOf(files)).mistake.value_or("none"), "none");

        // Opened again, it is the same.
        REQUIRE(document.openMission(CopyName, false));
        MCMissionSource again = missionOf(*document.map);
        again.Title = mission.Title;
        CHECK_EQ(MCMissionText(again), MCMissionText(mission));

        // Its text gone, it opens and saves as whole: the rows alone don't have what its own part does.
        std::filesystem::remove(game.TextPath(CopyName));
        REQUIRE(document.openMission(CopyName, false));
        CHECK_EQ(missionOf(*document.map).Objectives[0].size(), wanted.Objectives.size());
        CHECK_EQ(std::format("{}: {}", room,
                             document.saveAll(game.MapPath(CopyName), true) ? "saved" : MCEditorTestGame::Said()),
                 std::format("{}: saved", room));
        CHECK(routesOf(CopyName) == routesOf(map->name.GetString()));
        const std::string second = TextOf(files, std::format("data\\missions\\{}.fit", CopyName));
        CHECK_EQ(LinesOf(PartsOf(second)), LinesOf(PartsOf(original)));
    }
}

/// <summary>
/// The own part has what its lines need: the constants a variable is declared with, and the names that give each other their
/// values, however many there are. What only a message to the mission does isn't in it, and that is said.
/// </summary>
TEST_CASE("Solo read back: the part of a script that a copy carries has all that it needs")
{
    constexpr size_t Names = 20'000;
    std::string names = "Last0";
    std::string values;

    for (size_t i = 1; i < Names; i++)
    {
        names += std::format(", Last{}", i);
        values += std::format("Last{} = Last{};\n", i - 1, i);
    }

    const std::string text = "module mission : integer;\nconst\n  Size = 2;\n  Most = Size;\n  Unused = 3;\nvar\n"
                             "  static integer[Most] Guards;\n  static integer " +
                             names +
                             ";\nfunction Report;\ncode\n  Guards[1] = Last0;\nendfunction;\n"
                             "function handleMessage;\ncode\n  Report;\nendfunction;\n"
                             "function init;\ncode\n  Guards[0] = 7;\nendfunction;\ncode\n" +
                             values + "Report;\nendmodule.\n";
    const GameFileReader readOriginal = ReaderOf(text);
    const GameFileReader readCopy =
        ReaderOf("module mission : integer;\nfunction init;\ncode\nendfunction;\ncode\nendmodule.\n");
    const MissionScript original(readOriginal, "mission");
    const MissionScript copy(readCopy, "mission");
    const auto calls = [&original](size_t from)
    {
        const auto found = std::ranges::find(original.lines.begin() + static_cast<ptrdiff_t>(from),
                                             original.lines.end(), "report", &ScriptLine::text);
        REQUIRE(found != original.lines.end());
        return static_cast<size_t>(found - original.lines.begin());
    };

    const size_t message = calls(0);
    const size_t pass = calls(message + 1);
    const ScriptOutline outline(original);
    const ScriptOutline saved(copy);

    const CarriedPart carried = carriedPart(outline, saved, {.lines = {pass}, .used = {}}, "Test");
    CHECK(carried.isWhole);
    REQUIRE(carried.text.has_value());
    const std::string& part = *carried.text;
    CHECK(part.contains("Size = 2;"));
    CHECK(part.find("Size = 2;") < part.find("Most = Size;"));
    CHECK(part.find("Most = Size;") < part.find("integer[Most] Guards;"));
    CHECK(part.contains("Guards[0] = 7;"));
    CHECK(part.contains(std::format("Last{} = Last{};", Names - 2, Names - 1)));
    CHECK(!part.contains("Unused"));

    CHECK(!carriedPart(outline, saved, {.lines = {message}, .used = {}}, "Test").isWhole);
}

/// <summary>
/// A name that keeps no value has the one a line before gives it: of a function that hands it one, before a part of it is set
/// again, and of a check that does no more than that. A check that does more isn't taken for it, and that is said, unless it
/// is taken for something else.
/// </summary>
TEST_CASE("Solo read back: the part of a script that a copy carries has the values its lines had")
{
    const std::string names = "module mission : integer;\nvar\n  integer x, y, EndScore;\n  real[3] aPoint;\n";
    const std::string starts = "function init;\ncode\nendfunction;\ncode\n";
    // What a save's script has of those names isn't what its lines had.
    const GameFileReader readCopy = ReaderOf(names + starts + "endmodule.\n");
    const MissionScript copy(readCopy, "mission");
    const ScriptOutline saved(copy);
    const auto carriedOf = [&](const std::string& before, std::set<std::string> used = {})
    {
        const GameFileReader read = ReaderOf(names + "  static integer Kept;\n  real[3] spot;\n" + starts + before +
                                             "\nMark(x, aPoint, spot);\nendmodule.\n");
        const MissionScript original(read, "mission");
        const auto mark =
            std::ranges::find_if(original.lines, [](const ScriptLine& line) { return line.text.starts_with("mark("); });
        REQUIRE(mark != original.lines.end());
        return carriedPart(ScriptOutline(original), saved,
                           {.lines = {static_cast<size_t>(mark - original.lines.begin())}, .used = std::move(used)},
                           "Test");
    };

    const CarriedPart given = carriedOf("x = 1;\nx = 5;\ngetObjectPosition(x, aPoint);\naPoint[2] = 0.0;\n"
                                        "if (x == 5) then\n  getObjectPosition(x, spot);\nendif;\n");
    CHECK(given.isWhole);
    REQUIRE(given.text.has_value());
    CHECK(!given.text->contains("x = 1;"));
    CHECK(given.text->contains("x = 5;"));
    CHECK(given.text->contains("getObjectPosition(x, aPoint);"));
    CHECK(given.text->contains("aPoint[2] = 0.0;"));
    CHECK(given.text->contains("getObjectPosition(x, spot);"));

    const CarriedPart checked = carriedOf("x = 1;\nif (Kept == 2) then\n  x = 3;\nelse\n  x = 4;\nendif;\n");
    CHECK(checked.isWhole);
    REQUIRE(checked.text.has_value());
    CHECK(checked.text->contains("x = 1;"));
    CHECK(checked.text->contains("x = 3;"));
    CHECK(checked.text->contains("x = 4;"));

    const std::string doesMore = "x = 1;\nif (Kept == 2) then\n  x = 3;\n  Kept = 3;\nendif;\n";
    CHECK(!carriedOf(doesMore).isWhole);
    const CarriedPart both = carriedOf(doesMore, {"kept"});
    CHECK(both.isWhole);
    REQUIRE(both.text.has_value());
    CHECK(both.text->contains("x = 1;"));
    CHECK(both.text->contains("Kept = 3;"));

    // A name that starts as the end of a check does.
    const CarriedPart scored = carriedOf("y = 5;\nEndScore = y;\nx = EndScore;\n");
    CHECK(scored.isWhole);
    REQUIRE(scored.text.has_value());
    CHECK(scored.text->contains("EndScore = y;"));
    CHECK(scored.text->contains("y = 5;"));

    // One that ends the pass gives nothing in the own part, whose functions can't.
    const CarriedPart ended = carriedOf("x = 1;\nif (x == 9) then\n  Kept = 3;\n  return (2);\nendif;\n", {"kept"});
    CHECK(!ended.isWhole);
    REQUIRE(ended.text.has_value());
    CHECK(!ended.text->contains("return"));

    // More that give one and ask for it than are looked at.
    constexpr size_t Pairs = 2'000;
    std::string pairs;

    for (size_t i = 0; i < Pairs; i++)
    {
        pairs += "if (Flag1) then\n  x = 1;\nendif;\nKept = x;\n";
    }

    CHECK(!carriedOf(pairs, {"kept"}).isWhole);
}

/// <summary>
/// A copy's script with the own part returns in each pass what the original does: its lines have the values they had, in
/// the order that counts, and its variables are kept, or not, as they were.
/// </summary>
TEST_CASE("Solo read back: the part of a script that a copy carries plays as it did")
{
    // A save's script in little: its clock, its checks, and what it returns.
    const std::string saved = R"(module mission : integer;
var
  static integer ScenarioResult;
  static integer Passes;
  static real gametime;
  static real nextsecond;
  static boolean PerimeterBreach;
  integer x;
  integer y;
function init;
code
  ScenarioResult = 0;
  Passes = 0;
  gametime = 0.0;
  nextsecond = 1.0;
endfunction;
code
  gametime = gametime + 0.5;

  if (gametime >= nextsecond) then
    nextsecond = gametime + 1;
  endif;
  PerimeterBreach = FALSE;
  Passes = Passes + 1;
  x = Passes * 100;

  if (Passes == 3) then
    ScenarioResult = 1;
    PerimeterBreach = TRUE;
  endif;
  return (ScenarioResult);
endmodule.
)";
    constexpr std::string_view Variables = "  integer y;\n";
    constexpr std::string_view Start = "  nextsecond = 1.0;\n";
    constexpr std::string_view Functions = "endfunction;\n";
    constexpr std::string_view Tick = "    nextsecond = gametime + 1;\n";
    constexpr std::string_view Before = "  PerimeterBreach = FALSE;\n";
    constexpr std::string_view After = "  PerimeterBreach = TRUE;\n  endif;\n";

    struct Written
    {
        std::string_view what;
        std::vector<std::pair<std::string_view, std::string_view>> added;
        std::string_view returned;
    };

    // Each written by hand into the original, by the place it stands at.
    const std::vector<Written> scripts = {
        {.what = "a function counts in a variable that starts each pass at none",
         .added = {{Variables, "  integer Visits;\n"},
                   {Functions, "function Visit;\ncode\n  Visits = Visits + 1;\nendfunction;\n"},
                   {Before, "  Visit;\n  if (Visits == 2) then\n    ScenarioResult = 5;\n  endif;\n"}},
         .returned = "0 0 1 1 1 1 "},
        {.what = "a number is counted from itself",
         .added = {{Before, "  x = 4;\n  x = x + 1;\n  ScenarioResult = x;\n"}},
         .returned = "5 5 1 5 5 5 "},
        {.what = "a check may give a number before the line that asks for it",
         .added = {{Before, "  x = 7;\n  if (Passes < 9) then\n    if (Passes == 1) then\n      x = 3;\n    endif;\n"
                            "    ScenarioResult = x;\n  endif;\n"}},
         .returned = "7 3 1 7 7 7 "},
        {.what = "a function asks for a number that is given before it is called",
         .added = {{Functions, "function Show;\ncode\n  ScenarioResult = x;\nendfunction;\n"},
                   {Before, "  x = 6;\n  Show;\n"}},
         .returned = "6 6 1 6 6 6 "},
        {.what = "the clock counts seconds",
         .added = {{Variables, "  static integer Seconds;\n"},
                   {Tick, "    Seconds = Seconds + 1;\n    ScenarioResult = 10 + Seconds;\n"}},
         .returned = "0 11 1 12 12 13 "},
        {.what = "the clock counts a number from itself",
         .added = {{Tick, "    x = 1;\n    x = x + 1;\n    ScenarioResult = 10 + x;\n"}},
         .returned = "0 12 1 12 12 12 "},
        {.what = "the clock has another in it, which has just been wound",
         .added = {{Tick, "    if (gametime >= nextsecond) then\n      nextsecond = gametime + 1;\n"
                          "      ScenarioResult = 9;\n    endif;\n"}},
         .returned = "0 0 1 1 1 1 "},
        {.what = "the clock gives a number that the pass asks for after it",
         .added = {{Variables, "  static integer Seconds;\n"},
                   {Tick, "    Seconds = Seconds + 1;\n    x = 4;\n"},
                   {Before, "  if (Passes < 2) then\n    ScenarioResult = 5 + x + Seconds;\n  endif;\n"}},
         .returned = "5 10 1 1 1 1 "},
        {.what = "the end of a pass changes the result",
         .added = {{After, "  if (ScenarioResult == 1) then\n    ScenarioResult = 2;\n  endif;\n"}},
         .returned = "0 0 2 2 2 2 "},
        {.what = "the end of a pass gives a function the result that it changes to",
         .added = {{Functions, "function Finish(integer outcome);\ncode\n  if (ScenarioResult == 1) then\n"
                               "    ScenarioResult = outcome;\n  endif;\nendfunction;\n"},
                   {After, "  Finish(2);\n"}},
         .returned = "0 0 2 2 2 2 "},
        {.what = "the end of a pass asks for what was so in it alone",
         .added = {{After, "  if (PerimeterBreach) then\n    ScenarioResult = 8;\n  endif;\n"}},
         .returned = "0 0 8 8 8 8 "},
        {.what = "the end of a pass has numbers of its own, and shares one that is kept",
         .added = {{Variables, "  static integer Wins;\n"},
                   {Start, "  Wins = 3;\n"},
                   {Before, "  x = 1;\n  Wins = Wins + x;\n"},
                   {After, "  x = 20;\n  if (ScenarioResult == 1) then\n    ScenarioResult = Wins + x;\n  endif;\n"}},
         .returned = "0 0 26 26 26 26 "}};

    // What the script a save writes has round its own part.
    const auto withOwnPart = [&](std::string script, const OwnScript& own)
    {
        script = WithAfter(std::move(script), Functions, "#include_ \"mission_own.abi\"\n");
        script = own.endsPasses ? WithAfter(std::move(script), After, "  OwnLast;\n") : std::move(script);
        return own.passes ? WithAfter(std::move(script), Before, "  OwnPass;\n") : std::move(script);
    };

    for (const Written& written : scripts)
    {
        std::string original = saved;

        for (const auto& [mark, added] : written.added)
        {
            original = WithAfter(std::move(original), mark, added);
        }

        const CarriedPart carried = CarriedOf(original, saved);
        REQUIRE(carried.text.has_value());
        CHECK_EQ(std::format("{}: {}", written.what, carried.isWhole), std::format("{}: true", written.what));
        CHECK_EQ(std::format("{}: {}", written.what, PlayedPasses(original, {})),
                 std::format("{}: {}", written.what, written.returned));
        CHECK_EQ(std::format("{}: {}", written.what,
                             PlayedPasses(withOwnPart(saved, ownScriptOfText(*carried.text)), *carried.text)),
                 std::format("{}: {}", written.what, written.returned));

        // It does the same where a unit's script has a variable for all by the name of one of its own.
        const CarriedPart beside = CarriedOf(original, saved, {"visits", "wins", "seconds"});
        REQUIRE(beside.text.has_value());
        CHECK(!beside.text->contains("eternal integer Visits"));
        CHECK(!beside.text->contains("eternal integer Wins"));
        CHECK_EQ(std::format("{}: {}", written.what,
                             PlayedPasses(withOwnPart(saved, ownScriptOfText(*beside.text)), *beside.text)),
                 std::format("{}: {}", written.what, written.returned));
    }

    // One of the save's own names, kept from pass to pass here alone.
    const size_t plain = saved.find(Variables);
    REQUIRE(plain != std::string::npos);
    std::string kept = saved;
    kept.replace(plain, Variables.size(), "  static integer y;\n");
    const std::string counting =
        WithAfter(kept, Before, "  y = y + 1;\n  if (y == 2) then\n    ScenarioResult = 6;\n  endif;\n");
    const CarriedPart carried = CarriedOf(counting, saved);
    CHECK(carried.isWhole);
    REQUIRE(carried.text.has_value());
    CHECK_EQ(PlayedPasses(counting, {}), "0 6 1 1 1 1 ");
    CHECK_EQ(PlayedPasses(withOwnPart(saved, ownScriptOfText(*carried.text)), *carried.text), "0 6 1 1 1 1 ");

    // A save counts its own look-outs from the first: the script's first is another, and has its own flag.
    const auto withLookout = [&](std::string script, int32_t flag, int32_t pass, int32_t result)
    {
        script = WithAfter(std::move(script), Variables, std::format("  static boolean LOP{};\n", flag));
        script = WithAfter(std::move(script), Start, std::format("  LOP{} = TRUE;\n", flag));
        return WithAfter(std::move(script), Before,
                         std::format("  if (LOP{0}) then\n    if (Passes == {1}) then\n      ScenarioResult = {2};\n"
                                     "      LOP{0} = FALSE;\n    endif;\n  endif;\n",
                                     flag, pass, result));
    };

    const std::string looking = withLookout(withLookout(saved, 1, 0, 4), 0, 1, 5);
    const std::string guarding = withLookout(saved, 0, 0, 4);
    const CarriedPart lookout = CarriedOf(looking, guarding);
    CHECK(lookout.isWhole);
    REQUIRE(lookout.text.has_value());
    CHECK_EQ(PlayedPasses(looking, {}), "4 5 1 1 1 1 ");
    CHECK_EQ(PlayedPasses(withOwnPart(guarding, ownScriptOfText(*lookout.text)), *lookout.text), "4 5 1 1 1 1 ");

    // One that the script starts without stays off where the save has it as its own.
    std::string dark = guarding;
    constexpr std::string_view On = "  LOP0 = TRUE;\n";
    dark.replace(dark.find(On), On.size(), "  LOP0 = FALSE;\n");
    const CarriedPart off = CarriedOf(dark, guarding);
    CHECK(off.isWhole);
    REQUIRE(off.text.has_value());
    CHECK_EQ(PlayedPasses(withOwnPart(guarding, ownScriptOfText(*off.text)), *off.text), PlayedPasses(dark, {}));

    // A function can have neither that one nor a list that starts each pass anew.
    CHECK(!CarriedOf(WithAfter(WithAfter(kept, Functions, "function Count;\ncode\n  y = y + 1;\nendfunction;\n"),
                               Before, "  Count;\n"),
                     saved)
               .isWhole);
    CHECK(!CarriedOf(WithAfter(WithAfter(WithAfter(saved, Variables, "  integer[2] Seen;\n"), Functions,
                                         "function See;\ncode\n  Seen[0] = 1;\nendfunction;\n"),
                               Before, "  See;\n"),
                     saved)
               .isWhole);

    // The clock's own check gives a number, and does what a save's does too: done twice, that would be another thing.
    constexpr std::string_view Beeps = "    if (Passes == 4) then\n      x = 3;\n      Beep;\n    endif;\n";
    CHECK(!CarriedOf(WithAfter(saved, Tick, std::format("{}    ScenarioResult = 10 + x;\n", Beeps)),
                     WithAfter(saved, Tick, Beeps))
               .isWhole);

    // A name alone is one that a unit's script has from the mission's.
    const GameFileReader readOriginal = ReaderOf(WithAfter(saved, Variables, "  eternal integer Signal;\n"));
    const GameFileReader readSaved = ReaderOf(saved);
    const MissionScript script(readOriginal, "mission");
    const MissionScript copy(readSaved, "mission");
    const CarriedPart named =
        carriedPart(ScriptOutline(script), ScriptOutline(copy), {.lines = {}, .last = {}, .used = {"signal"}}, "Test");
    REQUIRE(named.text.has_value());
    CHECK(named.text->contains("eternal integer Signal;"));

    // One that a save's script keeps to itself: the own part can declare it for the units, and can't give it a value.
    std::string shared = saved;
    constexpr std::string_view Kept = "  static integer Passes;\n";
    shared.replace(shared.find(Kept), Kept.size(), "  eternal integer Passes;\n");
    const GameFileReader readShared = ReaderOf(shared);
    const MissionScript passes(readShared, "mission");
    const CarriedPart hidden =
        carriedPart(ScriptOutline(passes), ScriptOutline(copy), {.lines = {}, .last = {}, .used = {"passes"}}, "Test");
    CHECK(!hidden.isWhole);
    REQUIRE(hidden.text.has_value());
    CHECK(hidden.text->contains("eternal integer Passes;"));
    CHECK(!hidden.text->contains("Passes = "));
    // Where no unit asks for it, it is the same.
    CHECK(!carriedPart(ScriptOutline(passes), ScriptOutline(copy), {}, "Test").text.has_value());
}

/// <summary>A name of a script's is changed wherever it is one, and to none that the script has.</summary>
TEST_CASE("Solo read back: a script's names are changed where they are names")
{
    constexpr std::string_view Text = "// Visits\n  Visits = Visits2 + VISITS; // Visits\n  print(\"Visits\");\n";
    CHECK_EQ(withNamesAfter(std::string(Text), {"visits"}, "My"),
             "// Visits\n  MyVisits = Visits2 + MyVISITS; // Visits\n  print(\"Visits\");\n");
    CHECK_EQ(withNamesAfter("Visits = MyVisits;", {"visits"}, "My"), "MyMyVisits = MyVisits;");
}

/// <summary>
/// A deed goes to the end of a pass where a check before it would undo it, and has no place where one after it undoes that.
/// </summary>
TEST_CASE("Solo read back: what a script does last in a pass is told from what it does first")
{
    constexpr std::string_view Script = "module mission : integer;\nvar\n  static integer ScenarioResult;\n"
                                        "  static integer Passes;\n  integer x;\ncode\n  PerimeterBreach = FALSE;\n{}"
                                        "  if (Passes == 3) then\n    ScenarioResult = 1;\n  endif;\n{}"
                                        "  if (Passes > 3) then\n    ScenarioResult = 3;\n  endif;\n{}endmodule.\n";
    constexpr std::string_view Own = "  if (Passes > 2) then\n    ScenarioResult = 2;\n  endif;\n";
    const auto ordered = [&](std::string_view first, std::string_view between, std::string_view last)
    {
        const GameFileReader readOriginal = ReaderOf(std::vformat(Script, std::make_format_args(first, between, last)));
        const std::string_view none;
        const GameFileReader readSaved = ReaderOf(std::vformat(Script, std::make_format_args(none, none, none)));
        const MissionScript script(readOriginal, "mission");
        const MissionScript copy(readSaved, "mission");
        const auto numbers = []
        {
            return ScriptNumbers{.building = [](int32_t number) { return number; },
                                 .place = [](int32_t, int32_t) { return std::string(); },
                                 .objectives = {},
                                 .leftOut = {}};
        };

        const ScriptMeaning own(script, numbers());
        const ScriptMeaning saved(copy, numbers());
        std::set<size_t> lines;

        for (const ScriptDifference& difference : scriptDifferences(own.parts(), saved.parts()).onlyFirst)
        {
            AddDeedLines(*difference.deed, lines);
        }

        const ScriptOrder order =
            orderOfCarried(own.parts(), saved.parts(), lines, [](std::string_view name) { return name == "x"; });
        return std::format("{} last, {} misplaced", order.last.size(), order.misplaced.size());
    };

    CHECK_EQ(ordered(Own, "", ""), "0 last, 0 misplaced");
    CHECK_EQ(ordered("", "", Own), "1 last, 0 misplaced");
    CHECK_EQ(ordered("", Own, ""), "1 last, 1 misplaced");
    // One that asks for what is kept has it in the next pass, and one that changes what it asks for does so once.
    CHECK_EQ(ordered("", "", "  if (Passes == 5) then\n    Passes = 7;\n    x = 4;\n  endif;\n"),
             "0 last, 0 misplaced");

    // Of two that a save writes in another order, the order counts where the last one does.
    const auto areUndone = [](std::string_view one, std::string_view other)
    {
        const GameFileReader read =
            ReaderOf(std::format("module mission : integer;\ncode\n{}{}endmodule.\n", one, other));
        const MissionScript script(read, "mission");
        const ScriptMeaning meaning(script, ScriptNumbers{.building = [](int32_t number) { return number; },
                                                          .place = [](int32_t, int32_t) { return std::string(); },
                                                          .objectives = {},
                                                          .leftOut = {}});
        const auto code = std::ranges::find(meaning.parts(), "code", &ScriptDeed::text);
        REQUIRE(code != meaning.parts().end());
        const std::vector<ScriptDeed>& deeds = code->then;
        REQUIRE_EQ(deeds.size(), 2);
        return undoEachOther(deeds.front(), deeds.back());
    };

    constexpr std::string_view Alarm =
        "  if (inHotSpot(PLAYER_FORCE,{},0,100)) then\n    if (NOT Loud) then\n      Loud = TRUE;\n"
        "      Soft = FALSE;\n    endif;\n    if (NOT Soft) then\n      Soft = TRUE;\n"
        "    endif;\n  endif;\n";
    constexpr std::string_view Side = "  if (isDead({})) then\n    Winner = 1;\n  else\n    Winner = 2;\n  endif;\n";
    CHECK(!areUndone(std::format(Alarm, 1), std::format(Alarm, 2)));
    CHECK(areUndone(std::format(Side, 1), std::format(Side, 2)));
    CHECK(areUndone("  setTimer(1,2.0);\n", "  setTimer(1,5.0);\n"));
    CHECK(!areUndone("  setTimer(1,2.0);\n", "  setTimer(2,5.0);\n"));
}

/// <summary>A file's name can have anything in it that a stranger's mission writes.</summary>
TEST_CASE("Solo read back: a vehicle is found by its file's name, whatever is in that")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    const MCEditorTestGame game("solo-vehicle");
    MapDocument document;
    const auto missions = document.openMissions();
    REQUIRE(missions != nullptr);
    DaoDatabase& database = *missions->m_pDatabase;
    CHECK(vehicleOfFile(database, "TrainOne").has_value());
    CHECK(!vehicleOfFile(database, "O'Brien").has_value());
    CHECK(!vehicleOfFile(database, "' OR '1' = '1").has_value());
    CHECK(!vehicleOfFile(database, "").has_value());
}

/// <summary>The list has the missions the campaigns play, and none of 1998's trials beside them in the archive.</summary>
TEST_CASE("Solo read back: the campaigns' missions are listed, and their trials aren't")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    const MCEditorTestGame game("solo-listed");
    game.TakeMapArchive();
    game.TakeUnitArchive();
    MapDocument document;
    REQUIRE(document.openMissions() != nullptr);
    const std::vector<MapListing> maps = document.listMaps();
    constexpr ptrdiff_t Missions = 30 + 12;
    CHECK_EQ(std::ranges::count(maps, std::optional(false), &MapListing::match), Missions);
    CHECK(ByRoom(maps, "mis0403") != nullptr);
    CHECK_EQ(ByRoom(maps, "mis0403c1_3p"), nullptr);

    // A map maker's own can't have the name of one.
    const GameFiles files(EditorDataPath() + "\\");
    CHECK(isGamesMap(files, "mis0403"));
    CHECK(!isGamesMap(files, CopyName));
}

/// <summary>
/// 1998's editor gave the files of a solo mission a number for a name, which its save's campaign of one says. What its map
/// maker wrote in the script by hand goes into the copy's own part, with the function it calls.
/// </summary>
TEST_CASE("Solo read back: a solo mission opens by its save's name, and keeps the script its map maker wrote")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    constexpr const char* Room = "destroy aces";
    constexpr const char* Damaged = "more aces";
    constexpr std::string_view Function = "function Shout;\r\ncode\r\n    Shouts = Shouts + 1;\r\nendfunction;\r\n\r\n";
    constexpr std::string_view Call =
        "        if ((gametime > 60.0) AND (Shouts < 3)) then\r\n            Shout;\r\n        endif;\r\n\r\n";
    const MCEditorTestGame game("solo-numbered");
    game.TakeMapArchive();
    game.TakeUnitArchive();
    // One unit has another type's body.
    constexpr std::string_view Turkina = "878";
    constexpr std::string_view Profile = "PM207360";
    const auto bodyAt = [&Profile](const std::string& mission)
    {
        const size_t key = mission.rfind("ObjectNumber", mission.find(Profile));
        return mission.find_first_of("0123456789", key);
    };

    PutSolo(game, Room, AceHunt, AceHuntScript,
            [&](std::string& mission, std::string& script)
            {
                const size_t body = bodyAt(mission);
                mission.replace(body, mission.find_first_not_of("0123456789", body) - body, Turkina);
                Put(script, "static integer      ScenarioResult;", "static integer Shouts;\r\n            ");
                Put(script, "function init", Function);
                Put(script, Returning, Call);
            });
    // The same with counts that no mission has, and units that drop far off the map: it opens too, and soon.
    PutSolo(game, Damaged, AceHunt, AceHuntScript,
            [](std::string& mission, std::string&)
            {
                Put(mission, "0\r\nf OffsetY0", "214748364");
                Put(mission, "0\r\nf Rotation2", "-90000000");
                const size_t count = mission.find('=', mission.find("NumParts")) + 1;
                mission.replace(count, mission.find_first_of("\r\n", count) - count, " 2147483647");
                Put(mission, "[Parts]", "[Elemental Carriers]\r\nl Carriers = 2147483647\r\n\r\n");
            });
    MapDocument document;
    OpenSolo(document, Room);
    CHECK(isGamesMap(GameFiles(EditorDataPath() + "\\"), Room));
    CHECK(!document.isScriptLost);
    CHECK_EQ(document.map->movers.size(), 8);
    REQUIRE(document.saveAll(game.MapPath(CopyName), true));

    const GameFiles files(EditorDataPath() + "\\");
    const std::string own = Bytes(filePath(ownScriptPath(CopyName)));
    CHECK(own.contains("function Shout;"));
    CHECK(own.contains("Shouts = Shouts + 1;"));
    CHECK(own.contains("(Shouts < 3)"));
    // Both have the one variable.
    const size_t declared = own.find("eternal integer Shouts;");
    CHECK(declared != std::string::npos);
    CHECK(declared < own.find("function OwnPass;"));
    CHECK_EQ(own.find("integer Shouts;", declared + sizeof("eternal integer Shouts;")), std::string::npos);
    CHECK_EQ(scriptMistakeOf(CopyName, false, readerOf(files)).mistake.value_or("none"), "none");
    const std::string copy = TextOf(files, std::format("data\\missions\\{}.fit", CopyName));
    CHECK_EQ(copy.substr(bodyAt(copy), Turkina.size()), Turkina);
    CHECK_EQ(std::ranges::count_if(document.map->movers, [](const EditorObject* unit)
                                   { return static_cast<const MoverObject*>(unit)->body != 0; }),
             1);

    OpenSolo(document, Damaged);
    CHECK_EQ(document.map->movers.size(), 8);
    CHECK(NotesOf(document).contains("Some units start too far from their drop zones."));
    // Its text is one that the editor reads.
    REQUIRE(document.saveAll(game.MapPath(CopyName), true));
    REQUIRE(document.openMission(CopyName, false));
    CHECK_EQ(document.missionText.mistakes.size(), 0);
    CHECK_EQ(document.map->dropZones.size(), 2);
}

TEST_CASE("Solo read back: a copy says so where the mission's positions have decimals")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    constexpr std::string_view Exact = "exact";
    constexpr std::string_view Between = "between";
    const MCEditorTestGame game("solo-decimals");
    game.TakeMapArchive();
    game.TakeUnitArchive();
    PutSolo(game, Exact, AceHunt, AceHuntScript, [](std::string&, std::string&) {});
    PutSolo(game, Between, AceHunt, AceHuntScript,
            [](std::string& mission, std::string&)
            {
                Put(mission, "              // Starting position in world.", ".25");
                Put(mission, "\r\nf PositionY = -2482", ".6");
            });
    MapDocument document;
    OpenSolo(document, Exact);
    CHECK(!NotesOf(document).contains("decimals"));
    OpenSolo(document, Between);
    CHECK(NotesOf(document).contains("The position or direction of 1 unit has decimals."));
    CHECK(NotesOf(document).contains("The positions in the drop zones have decimals."));
}

/// <summary>
/// What a solo mission's script does by hand is in the copy where it was, and what can't be is said: the end of a pass, one
/// that ends early, an own part it has already, and what a save's script does that it doesn't.
/// </summary>
TEST_CASE("Solo read back: a solo mission's copy says what of its script it does otherwise")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    const MCEditorTestGame game("solo-otherwise");
    game.TakeMapArchive();
    game.TakeUnitArchive();

    // A result that goes by the one the script has just come to. (Its look-outs would be events, which only a mission's text
    // has: it is read back without below.)
    PutSolo(game, "worse", AceHunt, AceHuntScript,
            [](std::string&, std::string& script)
            {
                Drop(script, Including(AceHuntLookouts));
                Put(script, Returning,
                    "            if (ScenarioResult == PLAYER_WIN_BIG) then\r\n"
                    "                  ScenarioResult = PLAYER_LOST_BIG;\r\n            endif;\r\n\r\n");
            });
    const SoloCopy worse = CopyOf(game, "worse");
    CHECK(!worse.isLost);
    CHECK_EQ(worse.mistake, "none");
    const size_t last = worse.own.find("function OwnLast;");
    REQUIRE(last != std::string::npos);
    CHECK(worse.own.find("ScenarioResult = PLAYER_LOST_BIG;") > last);
    const size_t called = worse.script.find("            OwnLast;");
    CHECK(called > worse.script.find("// END SCENARIO"));
    CHECK(called < worse.script.find("return (ScenarioResult);"));

    // A pass that ends in two other ways, one of which gives a name its value and decides an objective.
    PutSolo(game, "early", AceHunt, AceHuntScript,
            [](std::string&, std::string& script)
            {
                Put(script, "static integer      ScenarioResult;", "static boolean Late;\r\n            ");
                Put(script, Returning,
                    "            if (gametime > 900.0) then\r\n                  Late = TRUE;\r\n"
                    "                  setObjectiveStatus(0,SUCCESS);\r\n"
                    "                  return (PLAYER_WIN_SMALL);\r\n"
                    "            endif;\r\n            if (Late) then\r\n                  Flag8 = TRUE;\r\n"
                    "            endif;\r\n\r\n");
                Drop(script, "return (ScenarioResult);");
                Put(script, "endmodule.", "            return (PLAYER_WIN_BIG);\r\n");
                // One that the script decides.
                Put(script, "isDead(ClanStar(0))", "gametime > 800.0) AND (");
            });
    const SoloCopy early = CopyOf(game, "early");
    CHECK(early.isLost);
    CHECK(early.notes.contains("the script ends its pass in its own way: \"return (PLAYER_WIN_SMALL)\""));
    CHECK(early.notes.contains("the script ends its pass in its own way: \"return (PLAYER_WIN_BIG)\""));
    CHECK_EQ(early.mistake, "none");
    CHECK(!early.own.contains("return"));
    // The rest goes along.
    CHECK(early.own.contains("Flag8 = TRUE;"));
    CHECK(early.notes.contains("Your copy keeps how the script decides, but not the checks that end the pass."));
    CHECK(!early.notes.contains("Your copy keeps how the script decides.\n"));

    // One that leaves an objective open where the player's force is lost.
    PutSolo(game, "open", AceHunt, AceHuntScript,
            [](std::string&, std::string& script)
            {
                Drop(script, "                  if (checkObjectiveStatus(4) == INCOMPLETE) then\r\n"
                             "                        setObjectiveStatus(4, FAILED);\r\n                  endif;\r\n");
                Drop(script, "            if (isDeadorFled(ALLIED_FORCE)) then\r\n"
                             "                  AlliedForceDead = TRUE;\r\n            endif;\r\n");
            });
    const SoloCopy open = CopyOf(game, "open");
    CHECK(!open.isLost);
    CHECK(open.notes.contains(
        "When the player's force is lost, your copy fails 1 objective that the original does not."));
    CHECK(open.notes.contains("Your copy adds \"if (isDeadorFled(ALLIED_FORCE)) then\" to the script."));

    // The first copy, read from its files as another player's: its own part is kept as it is, and nothing is added to it.
    MapDocument document;
    OpenFinished(document, game, "copyofworse");
    const SoloCopy again = CopyOf(game, "again", document);
    CHECK_EQ(again.isLost ? again.notes : "", "");
    CHECK_EQ(again.own, worse.own);
    CHECK(again.script.contains("            OwnLast;"));
    CHECK_EQ(again.mistake, "none");
    // It can name a unit by its place.
    CHECK_EQ(again.keptPlaces, 8);

    // A save finds that a force is dead after the own part: what that part asks, it finds first.
    PutSolo(game, "dead", AceHunt, AceHuntScript,
            [](std::string&, std::string& script)
            {
                KeepAsScript(script);
                Put(script, Returning,
                    "            if (PlayerForceDead) then\r\n                  Flag7 = TRUE;\r\n            "
                    "endif;\r\n\r\n");
            });
    const std::string dead = CopyOf(game, "dead").own;
    const size_t found = dead.find("if (isDeadorFled(PLAYER_FORCE)) then");
    CHECK(found != std::string::npos);
    CHECK(found < dead.find("Flag7 = TRUE;"));
    CHECK(!dead.contains("isDeadorFled(ALLIED_FORCE)"));

    // Bays for vehicles, whose side a save gives by its number: the same as the original's, and as itself read back.
    PutSolo(game, "bays", "mis0202", "mis0202",
            [](std::string&, std::string& script)
            {
                KeepAsScript(script);
                Drop(script, Including("2_2LOP.ABI"));
            });
    const SoloCopy bays = CopyOf(game, "bays");
    CHECK(bays.script.contains("OwnPass;"));
    CHECK(!bays.isLost);
    CHECK(!bays.notes.contains("objectChangeSides"));
    MapDocument baysDocument;
    OpenFinished(baysDocument, game, "copyofbays");
    const SoloCopy baysAgain = CopyOf(game, "againbays", baysDocument);
    CHECK_EQ(baysAgain.isLost ? baysAgain.notes : "", "");
    CHECK_EQ(baysAgain.own, bays.own);

    // An own part with a name of the mission's that a unit's script has, and more in the script than it has.
    constexpr std::string_view Theirs =
        "// Mine.\r\nfunction OwnPass;\r\nvar\r\n    eternal boolean bombsdropped;\r\ncode\r\n"
        "    Flag1 = TRUE;\r\nendfunction;\r\n";
    const std::string both = std::format("both{}", NumberSuffix);
    PutSolo(game, "both", AceHunt, AceHuntScript,
            [&](std::string&, std::string& script)
            {
                Put(script, "      code\r\n\r\n            //---", std::format("#include_ \"{}_OWN.abi\"\r\n", both));
                Put(script, "            //---------------------------------------\r\n            // Structure",
                    "            OwnPass;\r\n");
            },
            {{both + "_own.abi", std::string(Theirs)}});
    const SoloCopy more = CopyOf(game, "both");
    CHECK_EQ(more.own, Theirs);
    CHECK(more.isLost);
    CHECK(more.notes.contains(both + "_own.abi. Your copy keeps that file"));
    constexpr std::string_view Differently = "The original calls it in its own way";
    constexpr std::string_view Never = "The original does not call it";
    CHECK(!more.notes.contains(Differently));
    CHECK(!more.notes.contains(Never));

    // One whose functions the script calls in its own way, or not at all: a copy calls each in every pass.
    constexpr std::string_view Three = "function OwnStart;\r\ncode\r\n    Flag1 = FALSE;\r\nendfunction;\r\n"
                                       "function OwnPass;\r\nvar\r\n    eternal boolean bombsdropped;\r\ncode\r\n"
                                       "    Flag1 = TRUE;\r\nendfunction;\r\n"
                                       "function OwnLast;\r\ncode\r\n    Flag2 = TRUE;\r\nendfunction;\r\n";
    constexpr std::string_view Starts =
        "            if (NOT OwnStarted) then\r\n                  OwnStarted = TRUE;\r\n"
        "                  OwnStart;\r\n            endif;\r\n";
    constexpr std::string_view Passes = "            OwnPass;\r\n";
    constexpr std::string_view Lasts = "            OwnLast;\r\n";
    constexpr std::string_view Guard = "            if (gametime > 300.0) then\r\n";
    constexpr std::string_view GuardEnd = "            endif;\r\n";
    const auto noteOf = [&](std::string_view room, const std::string& first, const std::string& atEnd)
    {
        const std::string number = std::format("{}{}", room, NumberSuffix);
        PutSolo(
            game, room, AceHunt, AceHuntScript,
            [&](std::string&, std::string& script)
            {
                Drop(script, Including(AceHuntLookouts));
                Put(script, "static integer      ScenarioResult;", "static boolean OwnStarted;\r\n            ");
                Put(script, "      code\r\n\r\n            //---", std::format("#include_ \"{}_OWN.abi\"\r\n", number));
                Put(script, "            //---------------------------------------\r\n            // Structure", first);
                Put(script, Returning, atEnd);
            },
            {{number + "_own.abi", std::string(Three)}});
        MapDocument opened;
        OpenSolo(opened, room);
        const std::string notes = NotesOf(opened);
        std::string said;

        for (const std::string_view function : {"OwnStart", "OwnPass", "OwnLast"})
        {
            const std::string about = std::format("To have {} as in the original", function);
            const size_t at = notes.find(about);
            const std::string note = at != std::string::npos ? notes.substr(at, notes.find('\n', at) - at) : "";
            said += note.contains(Differently) ? "differently " : note.contains(Never) ? "never " : "same ";
        }

        CHECK((opened.isScriptLost || said == "same same same "));
        return said;
    };

    const auto joined = [](std::initializer_list<std::string_view> parts)
    {
        std::string text;
        std::ranges::for_each(parts, [&text](std::string_view part) { text += part; });
        return text;
    };

    CHECK_EQ(noteOf("whole", joined({Starts, Passes}), joined({Lasts})), "same same same ");
    CHECK_EQ(noteOf("guarded", joined({Starts, Guard, Passes, GuardEnd}), joined({Guard, Lasts, GuardEnd})),
             "same differently differently ");
    CHECK_EQ(noteOf("moved", joined({Lasts}), joined({"            OwnStart;\r\n", Passes})),
             "differently differently differently ");
    CHECK_EQ(noteOf("twice", joined({Passes, Passes}), ""), "never differently never ");
    CHECK_EQ(noteOf("early", joined({Passes, Starts}), joined({Lasts})), "same differently same ");
    // OwnStart in each pass: nothing says that it was called, or that is forgotten.
    CHECK_EQ(noteOf("unsaid",
                    joined({"            if (NOT OwnStarted) then\r\n", "                  OwnStart;\r\n", GuardEnd,
                            Passes}),
                    joined({Lasts})),
             "differently same same ");
    CHECK_EQ(noteOf("forgets", joined({Starts, Passes}), joined({Lasts, "            OwnStarted = FALSE;\r\n"})),
             "differently same same ");
    // The copy calls all three, as it says.
    const SoloCopy every = CopyOf(game, "twice");
    CHECK(every.script.contains(joined({Starts, Passes})));
    CHECK(every.script.contains(Lasts));
    MapDocument everyDocument;
    OpenFinished(everyDocument, game, "copyoftwice");
    CHECK_EQ(everyDocument.isScriptLost ? NotesOf(everyDocument) : "", "");
    CHECK(!NotesOf(everyDocument).contains(Never));
}

/// <summary>
/// What a script does by hand that the editor has a setting or an event for is that in a copy, and not in its own script:
/// 1998's look-outs, units that come in at a time, and salvage. What does more than an event can stays in the script, and
/// where nothing does, all of it is events.
/// </summary>
TEST_CASE("Solo read back: a script's look-outs, arrivals and salvage are the map maker's to change")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    const MCEditorTestGame game("solo-events");
    game.TakeMapArchive();
    game.TakeUnitArchive();
    const auto copied = [&](std::string_view room, const Change& change)
    {
        PutSolo(game, room, AceHunt, AceHuntScript,
                [&change](std::string& mission, std::string& script)
                {
                    KeepAsScript(script);
                    change(mission, script);
                });
        MapDocument document;
        OpenSolo(document, room);
        const std::string events = eventsOf(document);
        const SoloCopy copy = CopyOf(game, room, document);
        CHECK_EQ(copy.mistake, "none");
        return std::pair(events, copy.own);
    };

    // The script whole.
    PutSolo(game, "whole", AceHunt, AceHuntScript, [](std::string&, std::string&) {});
    MapDocument whole;
    OpenSolo(whole, "whole");
    const std::string wholeEvents = eventsOf(whole);
    const SoloCopy wholeCopy = CopyOf(game, "whole", whole);
    CHECK_EQ(wholeCopy.own, "");
    CHECK_EQ(wholeCopy.mistake, "none");
    CHECK(wholeEvents.contains("Bombsdropped on\n  Tower isn't destroyed\n  The switch \"Bombsdropped\" is off\n"
                               "  One of the player's units is within 60 m of the place at [158, 211]\n"
                               "  - Turn the switch \"Bombsdropped\" on\n"
                               "  - Have the enemy call a small artillery strike on the place at [175, 214], in 4 "
                               "seconds\n"));
    CHECK(wholeEvents.contains("  - Show the enemy the map within 220 m of the place at [66, 229]\n"));

    const auto [plain, plainOwn] = copied("plain", [](std::string&, std::string&) {});
    constexpr std::string_view First = "Look-out 1\n"
                                       "  One of the enemy's units is within 500 m of the place at [66, 229]\n"
                                       "  - Show the enemy the map within 220 m of the place at [66, 229]\n";
    CHECK_EQ(plain, std::string(First) + "Look-out 2\n"
                                         "  One of the enemy's units is within 200 m of the place at [72, 157]\n"
                                         "  - Show the enemy the map within 300 m of the place at [72, 157]\n"
                                         "Look-out 3\n"
                                         "  One of the enemy's units is within 300 m of the place at [175, 56]\n"
                                         "  - Show the enemy the map within 400 m of the place at [175, 56]\n");
    CHECK(!plainOwn.contains("setRevealed"));
    CHECK(!plainOwn.contains("LOP"));

    // Another statement looks at the second's flag, and the third sets one of its own. The unit that wakes up after so many
    // seconds has an event all the same, which takes nothing of theirs along.
    const auto [some, someOwn] =
        copied("some",
               [](std::string& fit, std::string& script)
               {
                   Replace(fit, IsAwake, IsAsleep);
                   Inline(script, AceHuntLookouts);
                   Put(script, Returning,
                       "            if ((gametime > 29) and (gametime < 40)) then\r\n"
                       "                  if (gametime > 33) then\r\n"
                       "                        setObjectActive(896,TRUE);\r\n                  endif;\r\n"
                       "            endif;\r\n\r\n");
                   Put(script, Returning,
                       "            if (LOP1) then\r\n                  Flag8 = TRUE;\r\n            endif;\r\n\r\n");
                   Put(script, "LOP2 = FALSE;", "Flag9 = TRUE;\r\n                  ");
               });
    CHECK_EQ(some, std::string(First) + "Wake-up 1\n  The mission has run for 0:33\n  - Wake Mad Cat J 1\n");
    CHECK(someOwn.contains("LOP1 = TRUE;"));
    CHECK(someOwn.contains("LOP2 = TRUE;"));
    CHECK(!someOwn.contains("LOP0"));
    CHECK(someOwn.contains("LOP1 = FALSE;"));
    CHECK(someOwn.contains("LOP2 = FALSE;"));

    // Where nothing starts it, nothing is shown.
    const auto [never, neverOwn] = copied("never",
                                          [](std::string&, std::string& script)
                                          {
                                              Inline(script, "4_1MXIN.ABI");
                                              Drop(script, "LOP0 = TRUE;");
                                          });
    CHECK(!never.contains("500 m"));

    // An event would do each of these at another time than the script, or something else, but for the last two.
    const auto [other, otherOwn] = copied(
        "other",
        [](std::string& fit, std::string& script)
        {
            Replace(fit, IsAwake, IsAsleep);
            Replace(fit, IsAwake, IsAsleep);
            Replace(fit, IsAwake, IsAsleep, "[Part8]");
            Replace(fit, "l Exists                =  1", "l Exists                =  0", "[Part5]");
            const auto once = [&script](int32_t flag, std::string_view asked, std::string_view does)
            {
                Put(script, Returning,
                    std::format("            if (not Flag{0}) then\r\n                  aPoint[0] = -4828;\r\n"
                                "                  aPoint[1] = -2097;\r\n                  aPoint[2] = 0.0;\r\n"
                                "                  if ({1}) then\r\n                        {2};\r\n"
                                "                        Flag{0} = TRUE;\r\n                  endif;\r\n"
                                "            endif;\r\n\r\n",
                                flag, asked, does));
            };

            // None of the allies' units is there, and the game takes a radius without its point for next to nothing.
            once(1, "distanceToPosition(ALLIED_FORCE, aPoint) < 100000.0", "setRevealed(1,101.0,aPoint)");
            once(2, "gametime >= 5.0", "setRevealed(1,102,aPoint)");
            // The control is to be captured once the script says so.
            Inline(script, "4_1MXIN.ABI");
            Drop(script, "setCaptureable(TCBoomBoom, TRUE);");
            once(3, "isCaptured(TCBoomBoom) == 1", "setRevealed(1,103.0,aPoint)");
            // One unit wakes up elsewhere, the next is put to sleep again.
            once(4, "distanceToObject(PLAYER_FORCE,896) < 150.0", "setRevealed(1,104.0,aPoint)");
            once(5, "gametime >= 20.0", "setObjectActive(908,TRUE)");
            once(6, "isdead(CLAN_FORCE)", "setObjectActive(908,FALSE)");
            // This is shown for as long as the time lasts.
            Put(script, Returning,
                "            if ((gametime > 29) and (gametime < 40)) then\r\n                  aPoint[0] = -4828;\r\n"
                "                  aPoint[1] = -2097;\r\n                  aPoint[2] = 0.0;\r\n"
                "                  if (gametime > 33) then\r\n"
                "                        setRevealed(1,107.0,aPoint);\r\n                  endif;\r\n"
                "            endif;\r\n\r\n");
            // One that comes in is in, whatever comes after.
            Put(script, Returning,
                "            if ((gametime > 49) and (gametime < 60)) then\r\n"
                "                  if (gametime > 53) then\r\n                        objectCreate(920);\r\n"
                "                  endif;\r\n"
                "                  if (gametime > 56) then\r\n                        objectCreate(920);\r\n"
                "                  endif;\r\n            endif;\r\n\r\n");
            // One is awake from the start, and another building may have had this name there.
            Put(script, "RBBoomBoom = getTerrainObjectPartId(26,40);", "setObjectActive(944,TRUE);\r\n     ");
            Put(script, "TCBoomBoom = getTerrainObjectPartId(26,100);",
                "RBBoomBoom = getTerrainObjectPartId(26,40);\r\n     ");
            once(7, "distanceToObject(PLAYER_FORCE,944) < 160.0", "setRevealed(1,109.0,aPoint)");
            once(10, "isCaptured(RBBoomBoom) == 1", "setRevealed(1,110.0,aPoint)");
            // The first of a list becomes an event, and the second stays.
            Put(script, "static integer      ScenarioResult;", "static boolean[2] Fired;\r\n            ");

            for (const auto& [place, radius] : {std::pair(0, "111.0"), std::pair(1, "112")})
            {
                Put(script, Returning,
                    std::format(
                        "            if (not Fired[{0}]) then\r\n                  if (gametime >= 7{0}.0) then\r\n"
                        "                        aPoint[0] = -4828;\r\n                        aPoint[1] = -2097;\r\n"
                        "                        setRevealed(1,{1},aPoint);\r\n"
                        "                        Fired[{0}] = TRUE;\r\n                  endif;\r\n"
                        "            endif;\r\n\r\n",
                        place, radius));
            }

            once(8, "distanceToPosition(ALLIED_FORCE, aPoint) < 90.0", "setRevealed(1,108.0,aPoint)");
            once(9, "gametime >= 25.0", "setObjectActive(896,TRUE)");
        });
    CHECK_EQ(other, plain + "Look-out 4\n  The mission has run for 1:10\n"
                            "  - Show the player the map within 111 m of the place at [66, 229]\n"
                            "Look-out 5\n  One of the allies' units is within 90 m of the place at [66, 229]\n"
                            "  - Show the player the map within 108 m of the place at [66, 229]\n"
                            "Wake-up 1\n  The mission has run for 0:25\n  - Wake Mad Cat J 1\n");

    for (const std::string_view kept :
         {"101.0", "(1,102,", "103.0", "104.0", "setObjectActive(908,TRUE)", "setObjectActive(908,FALSE)", "107.0",
          "objectCreate(920)", "109.0", "110.0", "(1,112,"})
    {
        CHECK_EQ(std::format("{}: {}", kept, otherOwn.contains(kept)), std::format("{}: true", kept));
    }

    CHECK(!otherOwn.contains("108.0"));
    CHECK(!otherOwn.contains("111.0"));

    // Units that come in after so many seconds have those as a setting.
    MapDocument document;
    REQUIRE(document.openMissions() != nullptr);
    const std::vector<MapListing> maps = document.listMaps();
    const auto copyOfCampaign = [&](std::string_view room)
    {
        const MapListing* const map = ByRoom(maps, room);
        REQUIRE(map != nullptr);
        REQUIRE(document.openMission(map->name, false, map->room));
        CHECK(!document.isScriptLost);
        const MCMissionSource mission = missionOf(*document.map);
        return std::pair(mission, CopyOf(game, room, document));
    };

    const auto [arriving, arrivingCopy] = copyOfCampaign("mis0105");
    std::string times;
    std::ranges::for_each(arriving.Units, [&times](const MCMissionUnitSource& unit)
                          { times += unit.Entry != MCUnitEntry::InPlay ? std::format("{} ", unit.Entry) : ""; });
    CHECK_EQ(times,
             "289 294 310 310 287 305 305 305 310 310 296 292 505 355 -2 -2 -2 -2 -2 455 90 455 32 32 32 32 380 6 3 "
             "380 9 ");
    CHECK(!arrivingCopy.own.contains("objectCreate"));
    // Its script has a building be no contact as the mission starts, then one that sensors find: the last counts, but for one
    // that another line makes no contact.
    CHECK(eventsOf(document).contains("  - Give SiloN to the player and the allies, with the same contacts as before\n"
                                      "  - Show SiloN as a contact, on sensors too\n"));
    CHECK(eventsOf(document).contains("  - Stop showing DblSiloN as a contact\n"));

    // Vehicles are named by a function, whose own commas are no end of what it names.
    copyOfCampaign("mcx0202");
    CHECK(eventsOf(document).contains("  - Allow the capture of Salvage Rig (Clan) 4\n"));

    // A marker that isn't on its objective's first target is moved there as the mission starts.
    const auto [marked, markedCopy] = copyOfCampaign("mis0406");
    CHECK(eventsOf(document).contains("Markers\n  The mission begins\n"));
    CHECK(!markedCopy.notes.contains("marker is at"));
    const auto markers = std::ranges::find(marked.Events, std::string("Markers"), &MCMissionEvent::Name);
    REQUIRE(markers != marked.Events.end());
    REQUIRE(markers->Do.size() == 1);
    CHECK_EQ(markers->Do.front().Number, 2);
    CHECK(markers->Do.front().At == MCMapCell(243, 245));

    // A look-out past the map's edge is worth a warning only where nobody's area reaches over it.
    CHECK(isPastEdge(*document.map, 0, 0));
    CHECK(isPastEdge(*document.map, 0, 0, 100.0));
    CHECK(!isPastEdge(*document.map, 0, 0, MCEventLimit::Within));

    // The train that is to be destroyed leaves by an event.
    const auto [train, trainCopy] = copyOfCampaign("mis0205");
    CHECK(eventsOf(document).contains("Train 1\n  The mission has run for 0:17\n  - Run train 1 at 8 m/s\n"));
    CHECK(!trainCopy.own.contains("SetTrainSpeed"));

    // Another line of the script that has its speed, by another car, comes after every event: the two stay together.
    PutSolo(game, "halted", "mis0205", "mis0205",
            [](std::string&, std::string& script)
            {
                KeepAsScript(script);
                Put(script, Returning,
                    "            if (gametime > 600.0) then\r\n                  SetTrainSpeed(512001,0.0);\r\n"
                    "            endif;\r\n\r\n");
            });
    MapDocument halted;
    OpenSolo(halted, "halted");
    CHECK(!eventsOf(halted).contains("Run train"));
    const std::string haltedOwn = CopyOf(game, "halted", halted).own;
    CHECK(haltedOwn.contains("SetTrainSpeed(512000,8.0)"));
    CHECK(haltedOwn.contains("SetTrainSpeed(512001,0.0)"));
    // Events have both where they have all of the script.
    PutSolo(game, "halts", "mis0205", "mis0205",
            [](std::string&, std::string& script)
            {
                Put(script, Returning,
                    "            if (gametime > 600.0) then\r\n                  SetTrainSpeed(512001,0.0);\r\n"
                    "            endif;\r\n\r\n");
            });
    MapDocument halts;
    OpenSolo(halts, "halts");
    CHECK(eventsOf(halts).contains("  The mission has run for 10:00\n  - Stop train 1\n"));
    CHECK_EQ(CopyOf(game, "halts", halts).own, "");

    const auto [stocked, stockedCopy] = copyOfCampaign("mis0202");
    std::string salvage;

    for (const MCMissionBuilding& building : stocked.Buildings)
    {
        std::ranges::for_each(building.Salvage, [&](const MCNamedCount& part)
                              { salvage += std::format("{}: {} {}\n", building.Name, part.Count, part.Name); });
    }

    CHECK_EQ(salvage,
             "WH_POWER1: 1 PPC\nWH_POWER1: 1 C Gauss Rifle\nWH_POWER1: 1 C Heavy Flamer\n"
             "WH_POWER1: 1 C ST-SR Missile Pack\nGEN2WH: 4 C ST-SR Missile Pack\n"
             "GEN2WH: 1 C Lt. Ultra Autocannon\nGEN2CARGO: 2 Pulse Laser\nGEN2CARGO: 2 Heavy Flamer\n"
             "GEN2CARGO: 1 SR Missile Pack\nMINE_WAREHOUSE: 2 C Heavy Flamer\nMINE_WAREHOUSE: 1 C Pulse Laser\n"
             "MINE_WAREHOUSE: 2 C LR Missile Rack\nELEM_CACHE: 1 Heavy Flamer\nELEM_CACHE: 2 ST SR Missile Pack\n"
             "ELEM_CACHE: 1 Sensor - Intermed\nCARGO_STACK: 3 LRM Rack\nCARGO_STACK2: 2 Pulse Laser\n");
    CHECK(!stockedCopy.own.contains("setSalvage"));
    CHECK(!stockedCopy.notes.contains("The script controls"));
    const GameFiles files(EditorDataPath() + "\\");
    CHECK(TextOf(files, "data\\missions\\copyofmis0202_init.abi").contains("setSalvage(Building_"));
}

/// <summary>
/// A unit that wakes counts from then on: an event that wakes one is before the one that counts, or after it, as in the
/// script, and where a script does both ways it stays a script.
/// </summary>
TEST_CASE("Solo read back: units wake before or after what counts them as in the script")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    constexpr std::string_view Wakes =
        "            if ((gametime > 29) and (gametime < 40)) then\r\n                  if (gametime > 33) then\r\n"
        "                        setObjectActive(896,TRUE);\r\n                  endif;\r\n            endif;\r\n\r\n";
    constexpr std::string_view Counts = "            if (numAlive(CLAN_FORCE) <= numInactive(CLAN_FORCE)) then\r\n"
                                        "                  setObjectActive(Tower,FALSE);\r\n            endif;\r\n\r\n";
    constexpr std::string_view CountsAgain =
        "            if (numAlive(CLAN_FORCE) <= numInactive(CLAN_FORCE) + 1) then\r\n"
        "                  setObjectActive(RBBoomBoom,FALSE);\r\n            endif;\r\n\r\n";
    const MCEditorTestGame game("solo-wakes");
    game.TakeMapArchive();
    game.TakeUnitArchive();
    const auto copied =
        [&game](std::string_view room, std::initializer_list<std::string_view> statements, bool isKept = false)
    {
        PutSolo(game, room, AceHunt, AceHuntScript,
                [&statements, isKept](std::string& mission, std::string& script)
                {
                    Replace(mission, IsAwake, IsAsleep);

                    if (isKept)
                    {
                        KeepAsScript(script);
                    }

                    std::ranges::for_each(statements, [&script](std::string_view one) { Put(script, Returning, one); });
                });
        MapDocument document;
        OpenSolo(document, room);
        const std::string events = eventsOf(document);
        MCMissionSource mission = missionOf(*document.map);
        mission.Events.clear();
        return std::tuple(events, CopyOf(game, room, document).own, MCMissionText(mission));
    };

    constexpr std::string_view Wake = "  - Wake Mad Cat J 1\n";
    constexpr std::string_view Off = "  - Turn off Tower\n";
    const auto [first, firstOwn, firstMission] = copied("first", {Wakes, Counts});
    CHECK_EQ(firstOwn, "");
    REQUIRE(first.contains(Wake));
    REQUIRE(first.contains(Off));
    CHECK(first.find(Wake) < first.find(Off));
    const auto [last, lastOwn, lastMission] = copied("last", {Counts, Wakes});
    CHECK_EQ(lastOwn, "");
    REQUIRE(last.contains(Wake));
    REQUIRE(last.contains(Off));
    CHECK(last.find(Wake) > last.find(Off));
    const auto [between, betweenOwn, betweenMission] = copied("between", {Counts, Wakes, CountsAgain});
    CHECK(betweenOwn.contains("numInactive"));
    CHECK(!between.contains(Off));
    CHECK(between.contains(Wake));
    // The names that its events would have needed are gone with them.
    const auto [kept, keptOwn, keptMission] = copied("kept", {Counts, Wakes, CountsAgain}, true);
    CHECK_EQ(between, kept);
    CHECK_EQ(betweenMission, keptMission);
}

/// <summary>The game stops as a mission starts at a train whose first car isn't along its track: one that the copy can't have
/// takes the others with it.</summary>
TEST_CASE("Solo read back: a train without its first car is not in a copy")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    constexpr std::string_view Engine = "\"engine\"";
    const MCEditorTestGame game("solo-train");
    game.TakeMapArchive();
    game.TakeUnitArchive();
    const auto readWith = [&game](std::string_view room, std::string_view file, std::string_view by)
    {
        PutSolo(game, room, "mis0205", "mis0205",
                [&](std::string& mission, std::string&)
                {
                    const size_t at = mission.find(file);
                    REQUIRE(at != std::string::npos);
                    mission.replace(at, file.size(), by);
                });
        MapDocument document;
        OpenSolo(document, room);
        return std::pair(missionOf(*document.map).TrainCars.size(), NotesOf(document));
    };

    const auto [whole, saysNothing] = readWith("express", Engine, Engine);
    CHECK_EQ(whole, 11);
    CHECK(!saysNothing.contains("does not have"));
    const auto [cars, notes] = readWith("special", Engine, "\"PV20500\"");
    CHECK_EQ(cars, 0);
    CHECK(
        notes.contains("The first car of train 1 has a type that the editor does not have, \"PV20500\". Your copy does "
                       "not have this train."));
    CHECK(!notes.contains("Your copy will not have all of the mission"));
    // Another car's place is only empty.
    CHECK_EQ(readWith("short", "\"trainone\"", "\"PV20500\"").first, 10);
    CHECK(!notes.contains("the trains after it"));

    // A second train, of one car of the first's, is the first in a copy without that.
    PutSolo(game, "second", "mis0205", "mis0205",
            [&](std::string& mission, std::string&)
            {
                const auto numberOf = [&mission](std::string_view key, std::string_view block)
                {
                    const size_t start = mission.find('=', mission.find(key, mission.find(block)));
                    REQUIRE(start != std::string::npos);
                    const size_t first = mission.find_first_of("0123456789", start);
                    return std::pair(first, mission.find_first_not_of("0123456789", first) - first);
                };

                const auto [car, digits] = numberOf("Car1", "[Train0]");
                Put(mission, "[Train0]",
                    std::format("[Train1]\r\nul Numcars = 1\r\nul Car0 = {}\r\n\r\n", mission.substr(car, digits)));
                const auto [count, length] = numberOf("NumTrains", "[Trains]");
                mission.replace(count, length, "2");
                mission.replace(mission.find(Engine), Engine.size(), "\"PV20500\"");
            });
    MapDocument document;
    OpenSolo(document, "second");
    CHECK_EQ(missionOf(*document.map).TrainCars.size(), 1);
    CHECK(NotesOf(document).contains("the trains after it have different numbers."));
}

/// <summary>
/// The game numbers a mission's units without the player's own places, and the orders' file has those numbers: a copy is
/// read by the mission's, so one where they differ is said.
/// </summary>
TEST_CASE("Solo read back: units that the game gives other numbers than their mission are said")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    const MCEditorTestGame game("solo-numbers");
    game.TakeMapArchive();
    game.TakeUnitArchive();
    const auto notesWith = [&game](std::string_view room, bool isPlayersFirst, bool hasOrders)
    {
        PutSolo(game, room, AceHunt, AceHuntScript,
                [&](std::string& mission, std::string&)
                {
                    if (hasOrders)
                    {
                        Put(mission, "ul NumWarriors", "st BrainParameterFile = \"zzorders\"\r\n");
                    }

                    if (isPlayersFirst)
                    {
                        constexpr std::string_view Own = "b PlayerPart            = False";
                        const size_t at = mission.find(Own, mission.find("[Part1]"));
                        REQUIRE(at != std::string::npos);
                        mission.replace(at, Own.size(), "b PlayerPart            = True");
                    }
                },
                {{"warriors\\zzorders.fit",
                  "FITini\r\n[Warrior2]\r\nul NumCells = 0\r\nul NumStaticVars = 0\r\nFITend\r\n"}});
        MapDocument document;
        OpenSolo(document, room);
        return NotesOf(document);
    };

    constexpr std::string_view Said = "The game gives 7 units other numbers than the mission does";
    CHECK(notesWith("first", true, true).contains(Said));
    CHECK(!notesWith("alone", true, false).contains("other numbers"));
    CHECK(!notesWith("last", false, true).contains("other numbers"));
}

/// <summary>
/// The names that a file of a unit's script has from the mission's are in the copy's, though nothing in the mission's own
/// does anything with them.
/// </summary>
TEST_CASE("Solo read back: a unit's script has the mission's names in a copy too")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    const MCEditorTestGame game("solo-names");
    game.TakeMapArchive();
    game.TakeUnitArchive();
    const std::string guard =
        "module zzguard : integer;\r\nvar\r\n    integer Seen;\r\nfunction Init;\r\ncode\r\n"
        "endfunction;\r\ncode\r\n    #include_ \"zzguard.abi\"\r\n    return (1);\r\nendmodule.\r\n";
    const auto putNamed = [&game, &guard](std::string_view room, bool isKept)
    {
        PutSolo(game, room, AceHunt, AceHuntScript,
                [isKept](std::string& mission, std::string& script)
                {
                    constexpr std::string_view Brain = "\"MX0401Jumper\"";
                    const size_t at = mission.find(Brain);
                    REQUIRE(at != std::string::npos);
                    mission.replace(at, Brain.size(), "\"zzguard\"");

                    if (isKept)
                    {
                        KeepAsScript(script);
                    }

                    Drop(script, Including(AceHuntLookouts));
                    Put(script, "static integer      ScenarioResult;", "eternal integer Signal;\r\n            ");
                },
                {{"warriors\\zzguard.abl", guard}, {"warriors\\zzguard.abi", "    Seen = Signal;\r\n"}});
    };

    putNamed("counted", false);
    const SoloCopy counted = CopyOf(game, "counted");
    CHECK(!counted.isLost);
    CHECK_EQ(counted.own, "");
    // It is among the variables, once.
    const std::string names =
        TextOf(GameFiles(EditorDataPath() + "\\"), "data\\missions\\copyofcounted_VAR.ABI") + counted.script;
    std::string withSignal;

    for (const auto line : std::views::split(names, '\n'))
    {
        const std::string_view text(line.begin(), line.end());
        withSignal += text.contains("Signal") ? std::string(text) + "\n" : "";
    }

    // Declared once and given its value once, though the unit's script and the mission's both have it.
    CHECK_EQ(std::ranges::count(withSignal, '\n'), 2);
    CHECK(withSignal.contains("eternal integer"));
    CHECK(withSignal.contains("Signal = 0;"));
    CHECK_EQ(counted.mistake, "none");

    putNamed("signal", true);
    const SoloCopy copy = CopyOf(game, "signal");
    CHECK(!copy.isLost);
    CHECK(copy.own.contains("eternal integer Signal;"));
    CHECK_EQ(copy.mistake, "none");

    // Another map maker's: the script has the name, and its own part, which stays as it is, hasn't.
    constexpr std::string_view Declared = "eternal integer Signal;";
    std::string own = copy.own;
    std::string script = copy.script;
    Drop(own, Declared);
    Put(script, "static integer      ScenarioResult;", std::string(Declared) + "\r\n            ");
    WriteBytes(game.DataFolder() / "Missions" / std::format("copyofsignal{}", OWN_SCRIPT_SUFFIX), own);
    WriteBytes(game.DataFolder() / "Missions" / "copyofsignal.abl", script);
    MapDocument document;
    OpenFinished(document, game, "copyofsignal");
    const std::string notes = NotesOf(document);
    CHECK(document.isScriptLost);
    CHECK_EQ(notes.contains("The scripts of the units use 1 variable that this file does not have. The first is "
                            "\"eternal integer Signal\". Declare it in that file, and open the mission again.")
                 ? ""
                 : notes,
             "");
    CHECK(!notes.contains("more line"));
}

/// <summary>
/// A unit's script can have a variable for all by the name of one that the mission keeps to itself, and it can have one from
/// the mission that a save's script keeps to itself.
/// </summary>
TEST_CASE("Solo read back: a unit's script and the mission's have the same variables in common as before")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    const MCEditorTestGame game("solo-common");
    game.TakeMapArchive();
    game.TakeUnitArchive();
    const auto copyWith = [&game](std::string_view room, std::string_view variable, std::string_view does,
                                  const std::function<void(std::string & script)>& change)
    {
        const std::string guard = std::format("module zzguard : integer;\r\nvar\r\n    static integer Seen;\r\n{}"
                                              "function Init;\r\ncode\r\nendfunction;\r\ncode\r\n{}"
                                              "    return (1);\r\nendmodule.\r\n",
                                              variable, does);
        PutSolo(game, room, AceHunt, AceHuntScript,
                [&change](std::string& mission, std::string& script)
                {
                    constexpr std::string_view Brain = "\"MX0401Jumper\"";
                    const size_t at = mission.find(Brain);
                    REQUIRE(at != std::string::npos);
                    mission.replace(at, Brain.size(), "\"zzguard\"");
                    change(script);
                },
                {{"warriors\\zzguard.abl", guard}});
        return CopyOf(game, room);
    };

    // The mission's own Visits is another than the unit's: a function of the mission's counts in it.
    const SoloCopy visits = copyWith(
        "visits", "    eternal integer Visits;\r\n    eternal integer CarriedVisits;\r\n",
        "    Visits = Visits + 1;\r\n",
        [](std::string& script)
        {
            Put(script, "static integer      ScenarioResult;", "integer Visits;\r\n            ");
            Put(script, "function init", "function Visit;\r\ncode\r\n    Visits = Visits + 1;\r\nendfunction;\r\n\r\n");
            Put(script, Returning,
                "            Visit;\r\n            if (Visits == 1) then\r\n                  Flag8 = TRUE;\r\n"
                "            endif;\r\n\r\n");
        });
    CHECK_EQ(visits.isLost ? visits.notes : "", "");
    CHECK_EQ(visits.mistake, "none");
    CHECK(visits.own.contains("Flag8 = TRUE;"));
    CHECK(!visits.own.contains("eternal integer Visits;"));
    CHECK(visits.own.contains("Carried2Visits = Carried2Visits + 1;"));

    // A save's script keeps the player's level to itself.
    const SoloCopy level = copyWith("level", "", "    Seen = VictoryLevel;\r\n",
                                    [](std::string& script)
                                    {
                                        constexpr std::string_view Level = "static integer      VictoryLevel;";
                                        const size_t at = script.find(Level);
                                        REQUIRE(at != std::string::npos);
                                        script.replace(at, Level.size(), "eternal integer     VictoryLevel;");
                                    });
    CHECK(level.isLost);
    CHECK(level.notes.contains("A part of the script needs another part that the editor cannot copy."));
    CHECK_EQ(level.mistake, "none");
    CHECK(level.own.contains("eternal integer VictoryLevel;"));
}

/// <summary>
/// A unit's own script starts with the values its file gives it. A save writes the unit's number alone, so any other is
/// said to be lost, but for a cell of its memory that the script's own start sets again.
/// </summary>
TEST_CASE("Solo read back: a value that a unit's script starts with is said to be lost")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    const MCEditorTestGame game("solo-values");
    game.TakeMapArchive();
    game.TakeUnitArchive();
    const auto isSaid = [&game](std::string_view room, std::string_view starts, std::string_view values)
    {
        const std::string guard = std::format("module zzguard : integer;\r\nvar\r\n    static integer TargetID;\r\n"
                                              "    static integer UnitNumber;\r\nfunction Init;\r\ncode\r\n{}"
                                              "endfunction;\r\ncode\r\n    return (1);\r\nendmodule.\r\n",
                                              starts);
        PutSolo(game, room, AceHunt, AceHuntScript,
                [](std::string& mission, std::string&)
                {
                    constexpr std::string_view Brain = "\"MX0401Jumper\"";
                    const size_t at = mission.find(Brain);
                    REQUIRE(at != std::string::npos);
                    mission.replace(at, Brain.size(), "\"zzguard\"");
                },
                {{"warriors\\zzguard.abl", guard},
                 {std::format("warriors\\{}{}.fit", room, NumberSuffix),
                  std::format("FITini\r\n[Warrior5]\r\n{}FITend\r\n", values)}});
        MapDocument document;
        OpenSolo(document, room);
        const bool said = NotesOf(document).contains("starts with values from the file of the units' orders");
        CHECK_EQ(std::format("{}: {}", room, document.isScriptLost), std::format("{}: {}", room, said));
        return said;
    };

    constexpr std::string_view Static = "l NumCells = 0\r\nl NumStaticVars = 1\r\n\r\n[Warrior5Static0]\r\n"
                                        "l Type = 0\r\nst Name = \"{}\"\r\nl Value = {}\r\n";
    constexpr std::string_view Cell = "l NumCells = 1\r\nl NumStaticVars = 0\r\n\r\n[Warrior5Cell0]\r\n"
                                      "l Cell = {}\r\nl MemType = 0\r\nl Value = 3\r\n";
    constexpr std::string_view Library = "    #include_ \"ubinit.abi\"\r\n";
    CHECK(!isSaid("number", "", std::format(Static, "UnitNumber", 5)));
    CHECK(isSaid("another", "", std::format(Static, "UnitNumber", 7)));
    CHECK(isSaid("target", "", std::format(Static, "TargetID", 896)));
    CHECK(isSaid("cell", "", std::format(Cell, 2)));
    CHECK(!isSaid("again", Library, std::format(Cell, 2)));
    CHECK(isSaid("spare", Library, std::format(Cell, 45)));
}

/// <summary>
/// Whose a captured building is goes without saying only where no script captures one: else what the original asks is kept.
/// </summary>
TEST_CASE("Solo read back: an objective to capture is the script's where that captures buildings itself")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    const MCEditorTestGame game("solo-captured");
    game.TakeMapArchive();
    game.TakeUnitArchive();
    const auto kindOfFirst = [&game](std::string_view room, const Change& change)
    {
        PutSolo(game, room, "mis0206", "mis0206",
                [&change](std::string& mission, std::string& script)
                {
                    KeepAsScript(script);
                    change(mission, script);
                });
        MapDocument document;
        OpenSolo(document, room);
        CHECK(!document.isScriptLost);
        const MCMissionSource mission = missionOf(*document.map);
        REQUIRE(!mission.Objectives[0].empty());
        const std::string copy = std::format("copyof{}", room);
        const auto savesCheck = [&]
        {
            CHECK(document.saveAll(game.MapPath(copy), true));
            document.nameDocument(game.MapPath(copy));
            return TextOf(GameFiles(EditorDataPath() + "\\"), std::format("data\\missions\\{}.abl", copy))
                .contains("if (FALSE) then");
        };

        // Of one that is the script's own a save adds no check, which would fail it when the time ends: it does where the
        // own part does nothing.
        CHECK(!savesCheck());
        const std::filesystem::path own = filePath(ownScriptPath(copy.c_str()));
        std::string part = Bytes(own);
        constexpr std::string_view Pass = "function OwnPass;";
        REQUIRE(part.contains(Pass));
        WriteBytes(own, part.replace(part.find(Pass), Pass.size(), "function Unused;"));
        CHECK(savesCheck());
        // Read back, that check is one of an objective for the events: the script has no more than a save writes.
        MapDocument finished;
        OpenFinished(finished, game, copy);
        CHECK(!finished.isScriptLost);
        CHECK(std::ranges::none_of(finished.map->objectives, &Objective::isByScript));
        return static_cast<int32_t>(mission.Objectives[0].front().Do);
    };

    CHECK_EQ(kindOfFirst("taken", [](std::string&, std::string&) {}),
             static_cast<int32_t>(MCObjectiveKind::CaptureBuildings));
    CHECK_EQ(kindOfFirst("given",
                         [](std::string&, std::string& script)
                         {
                             Put(script, Returning,
                                 "            if (gametime > 600.0) then\r\n                  setCaptured(193888);\r\n"
                                 "            endif;\r\n\r\n");
                         }),
             static_cast<int32_t>(MCObjectiveKind::ByEvents));

    // So where its map maker's own part does, in a file which that includes.
    const std::string own = std::format("handed{}", NumberSuffix);
    PutSolo(
        game, "handed", "mis0206", "mis0206",
        [&own](std::string&, std::string& script)
        {
            Put(script, "      code\r\n\r\n            //---", std::format("#include_ \"{}_OWN.abi\"\r\n", own));
            Put(script, "            //---------------------------------------\r\n            // Structure",
                "            OwnPass;\r\n");
        },
        {{own + "_own.abi", "#include_ \"zzhand.abi\"\r\nfunction OwnPass;\r\ncode\r\n    Hand;\r\nendfunction;\r\n"},
         {"zzhand.abi", "function Hand;\r\ncode\r\n    if (gametime > 600.0) then\r\n        setCaptured(193888);\r\n"
                        "    endif;\r\nendfunction;\r\n"}});
    MapDocument handed;
    OpenSolo(handed, "handed");
    const MCMissionSource mission = missionOf(*handed.map);
    REQUIRE(!mission.Objectives[0].empty());
    CHECK_EQ(static_cast<int32_t>(mission.Objectives[0].front().Do), static_cast<int32_t>(MCObjectiveKind::ByEvents));
    // Its file stays as it is, so what decides the objective is the map maker's to write, and that is said.
    CHECK(NotesOf(handed).contains("Your copy cannot decide them: make events that do."));
}

/// <summary>A script that couldn't be looked through isn't one without a mistake: which file isn't there is said.</summary>
TEST_CASE("Solo read back: a script that cannot be checked is said to be so")
{
    const auto read = [](std::string_view path)
    {
        constexpr std::string_view Mission = "FITini\r\n[ABLibraries]\r\nul numlibs = 1\r\nst Library0 = \"zznone\"\r\n"
                                             "[Script]\r\nst ScenarioScript = \"x\"\r\nFITend\r\n";
        return path.ends_with("zz.fit") ? std::optional(std::vector<uint8_t>(Mission.begin(), Mission.end()))
                                        : std::nullopt;
    };

    const ScriptLook without = scriptMistakeOf("zz", false, read);
    CHECK(!without.mistake.has_value());
    CHECK(without.unchecked.value_or("none").contains("zznone.abx"));
    CHECK(scriptMistakeOf("zznot", false, read).unchecked.value_or("none").contains("zznot.fit"));

    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    const MCEditorTestGame game("solo-unchecked");
    game.TakeMapArchive();
    // The game's archive of the missions, without a library of their scripts.
    constexpr std::string_view Archive = "MISSION.FST";
    constexpr std::string_view Library = "miscfunc.abx";
    std::string archive = Bytes(MCEditorTestGame::Found(MCFileSystem::GameRoot() / Archive));
    const size_t name = Lowered(archive).find(Library);
    REQUIRE(name != std::string::npos);
    archive.replace(name, Library.size(), "miscfunc.not");
    WriteBytes(game.DataFolder().parent_path() / Archive, archive);
    PutSolo(game, "blind", AceHunt, AceHuntScript, [](std::string&, std::string&) {});
    MapDocument document;
    OpenSolo(document, "blind");
    CHECK(!document.isScriptLost);
    const MapProblems problems = document.findProblems();
    CHECK_EQ(std::ranges::count_if(problems.list, [](const MCMapProblem& problem)
                                   { return problem.Sentence.starts_with("The editor cannot check the scripts"); }),
             1);
}

#endif
