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
#include "../../MCEditor/MissionScriptText.h"
#include "../../MCEditor/OwnScript.h"
#include "../../MCEditor/ScriptCarry.h"
#include "../../MCEditor/ScriptMistake.h"

#include "mission/MCMissionSource.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <filesystem>
#include <format>
#include <map>
#include <optional>
#include <ranges>
#include <set>
#include <string>
#include <string_view>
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

    std::string TextOf(const GameFiles& files, std::string_view path)
    {
        const std::optional<std::vector<uint8_t>> bytes = files.read(path);
        return bytes.has_value() ? std::string(bytes->begin(), bytes->end()) : std::string();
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
            parts.insert(std::format("{} of team {}, active {}, there {}, {}", profile, mission.whole(part, "TeamID"),
                                     active, exists,
                                     isUnit ? Lowered(mission.find(warrior, "Brain").value_or("")) : "no brain"));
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

    std::string LinesOf(const std::multiset<std::string>& parts)
    {
        std::string lines;

        for (const std::string& part : parts)
        {
            lines += part + "\n";
        }

        return lines;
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
/// script compiles, and what the editor has no settings for is in its own script's file.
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
        {.Room = "mis0305", .Joining = 3, .LeftAlone = 10, .Objectives = {ByScript, ByScript, ByScript, ByScript}},
        {.Room = "mis0206", .Objectives = {Capture, ByScript}, .FirstLimit = 360},
        {.Room = "mis0401", .Cars = 13, .Joining = 2, .Objectives = {ByScript, Destroy}},
        {.Room = "mis0406", .LeftAlone = 16, .Objectives = {Destroy, Destroy, Destroy}},
        {.Room = "mis0502", .LeftAlone = 7, .Objectives = {MCObjectiveKind::DestroyAll}},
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
            CHECK_EQ(objective.IsByScript, wanted.Objectives[i] == ByScript);
            CHECK_EQ(objective.Reward, FitText(original).whole(std::format("Objective{}", i), "Points"));
        }

        // The script decides those, so nothing is wrong with them.
        CHECK(eventWarnings(*document.map).empty());

        const bool saved = document.saveAll(game.MapPath(CopyName), true);
        CHECK_EQ(std::format("{}: {}", room, saved ? "saved" : MCEditorTestGame::Said()),
                 std::format("{}: saved", room));
        const std::string copy = TextOf(files, std::format("data\\missions\\{}.fit", CopyName));
        CHECK_EQ(LinesOf(PartsOf(copy)), LinesOf(PartsOf(original)));
        CHECK_EQ(LinesOf(NumberedOf(copy)), LinesOf(NumberedOf(original)));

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
                // A cell is 128 / 3 of them.
                constexpr double Cell = 43.0;
                const auto isNear = [&, i](std::string_view key)
                {
                    return std::abs(parts.number(std::format("Part{}", i), key).value_or(0.0) -
                                    originals.number(std::format("Part{}", i + before), key).value_or(-1.0)) < Cell;
                };

                CHECK(isNear("PositionX"));
                CHECK(isNear("PositionY"));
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
    const auto reads = [](std::string script) -> GameFileReader
    {
        return [script = std::move(script)](std::string_view path)
        {
            return path == "data\\missions\\mission.abl"
                       ? std::optional(std::vector<uint8_t>(script.begin(), script.end()))
                       : std::nullopt;
        };
    };

    const GameFileReader readOriginal = reads(text);
    const GameFileReader readCopy =
        reads("module mission : integer;\nfunction init;\ncode\nendfunction;\ncode\nendmodule.\n");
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
    const auto reads = [](std::string script) -> GameFileReader
    {
        return [script = std::move(script)](std::string_view path)
        {
            return path == "data\\missions\\mission.abl"
                       ? std::optional(std::vector<uint8_t>(script.begin(), script.end()))
                       : std::nullopt;
        };
    };

    const std::string names = "module mission : integer;\nvar\n  integer x;\n  real[3] aPoint;\n";
    const std::string starts = "function init;\ncode\nendfunction;\ncode\n";
    // What a save's script has of those names isn't what its lines had.
    const GameFileReader readCopy = reads(names + starts + "endmodule.\n");
    const MissionScript copy(readCopy, "mission");
    const ScriptOutline saved(copy);
    const auto carriedOf = [&](const std::string& before, std::set<std::string> used = {})
    {
        const GameFileReader read = reads(names + "  static integer Kept;\n  real[3] spot;\n" + starts + before +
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
    constexpr const char* Number = "0a1b2c3d_7b42_11d3";
    // The same with counts that no mission has: it opens too, and soon.
    constexpr const char* Damaged = "more aces";
    constexpr const char* DamagedNumber = "1a1b2c3d_7b42_11d3";
    constexpr std::string_view Function = "function Shout;\r\ncode\r\n    Shouts = Shouts + 1;\r\nendfunction;\r\n\r\n";
    constexpr std::string_view Call =
        "        if ((gametime > 60.0) AND (Shouts < 3)) then\r\n            Shout;\r\n        endif;\r\n\r\n";
    const MCEditorTestGame game("solo-numbered");
    game.TakeMapArchive();
    game.TakeUnitArchive();

    const auto put = [](std::string& text, std::string_view before, std::string_view added)
    {
        const size_t at = text.find(before);
        REQUIRE(at != std::string::npos);
        text.insert(at, added);
    };

    {
        const GameFiles files(EditorDataPath() + "\\");
        std::string mission = TextOf(files, "data\\missions\\acehunt.fit");
        std::string script = TextOf(files, "data\\missions\\mcxs0401.abl");
        REQUIRE(!mission.empty());
        REQUIRE(!script.empty());
        constexpr std::string_view Named = "MCXS0401";
        mission.replace(mission.find(Named), Named.size(), Number);
        put(script, "static integer      ScenarioResult;", "static integer Shouts;\r\n            ");
        put(script, "function init", Function);
        put(script, "            //---------------------------------------\r\n            // RETURN RESULT", Call);
        std::string damaged = mission;
        const size_t count = damaged.find('=', damaged.find("NumParts")) + 1;
        damaged.replace(count, damaged.find_first_of("\r\n", count) - count, " 2147483647");
        put(damaged, "[Parts]", "[Elemental Carriers]\r\nl Carriers = 2147483647\r\n\r\n");
        const auto entry = [](const std::string& file, const std::string& text)
        {
            return FastEntry{.Name = "data\\missions\\" + file, .Data = std::vector<uint8_t>(text.begin(), text.end())};
        };

        const auto solo = [&](const char* room, const char* number, const std::string& fit)
        {
            const std::vector<uint8_t> archive = BuildFastFile(
                {entry(std::format("{}.fit", number), fit), entry(std::format("{}.abl", number), script),
                 entry(std::format("campaign{}.fit", room),
                       std::format("FITini\r\n[Scenarios]\r\nul numScenarios = 1\r\nul LastScenario = 0\r\n"
                                   "st Scenario0 = \"{}\"\t// its files\r\nFITend\r\n",
                                   number))});
            WriteBytes(game.DataFolder().parent_path() / std::format("{}.fst", room),
                       std::string(archive.begin(), archive.end()));
            WriteBytes(game.SavesFolder() / std::format("{}.sol", room), "FITini\r\nFITend\r\n");
        };

        solo(Room, Number, mission);
        solo(Damaged, DamagedNumber, damaged);
    }

    MapDocument document;
    REQUIRE(document.openMissions() != nullptr);
    const std::vector<MapListing> maps = document.listMaps();
    const MapListing* const map = ByRoom(maps, Room);
    REQUIRE(map != nullptr);
    CHECK(map->match == std::optional(false));
    CHECK(isGamesMap(GameFiles(EditorDataPath() + "\\"), Room));
    REQUIRE(document.openMission(map->name, false, map->room));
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

    const MapListing* const damaged = ByRoom(maps, Damaged);
    REQUIRE(damaged != nullptr);
    REQUIRE(document.openMission(damaged->name, false, damaged->room));
    CHECK_EQ(document.map->movers.size(), 8);
}

#endif
