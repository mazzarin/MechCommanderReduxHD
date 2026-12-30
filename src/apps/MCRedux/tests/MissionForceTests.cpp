// Port-only (Redux HD; the workspace's SPEC-mission-files.md): the files a save writes for a mission's own equipment,
// starting force and shop (MCEditor/MissionForce.h), on the map editor's core without its windows
// (src/cmake/editor.cmake's mc_editor). Built as EditorWriterTests.cpp is.
#ifndef _WIN32

#include "EditorTestFiles.h"
#include "EditorTestGame.h"
#include "MCFastFileFixture.h"

#include "../../MCEditor/EditorMap.h"
#include "../../MCEditor/FinishedMaps.h"
#include "../../MCEditor/GameFiles.h"
#include "../../MCEditor/MapDelete.h"
#include "../../MCEditor/MapDocument.h"
#include "../../MCEditor/MapProblems.h"
#include "../../MCEditor/MissionFile.h"
#include "../../MCEditor/MissionForce.h"
#include "../../MCEditor/MissionForceAction.h"
#include "../../MCEditor/MissionForceEdit.h"
#include "../../MCEditor/MissionReader.h"
#include "../../MCEditor/MissionRecordSet.h"
#include "../../MCEditor/MissionStock.h"
#include "../../MCEditor/MoverObject.h"
#include "../../MCEditor/OwnScript.h"
#include "lib/MCFitText.h"

#include <algorithm>
#include <cctype>
#include <filesystem>
#include <format>
#include <fstream>
#include <iterator>
#include <map>
#include <ranges>
#include <set>
#include <string>
#include <utility>
#include <vector>

namespace
{
    /// <summary>The game's solo map of <see cref="Raid"/>, and its match map of <see cref="Duel"/>.</summary>
    constexpr const char* RaidMap = "m0102";
    constexpr const char* DuelMap = "achilles";
    /// <summary>What the name of a mission's own profile starts with, and its length: the most a match's start file reads.</summary>
    constexpr char OwnLetter = 'x';
    constexpr size_t OwnLength = 8;

    constexpr std::string_view Raid = R"({
  "format": 1,
  "kind": "solo",
  "title": "Raid",
  "technology base": "clan",
  "settings": { "resource points": 100000 },
  "force": {
    "units": [
      { "type": "Mad Cat W", "number": 2 },
      { "type": "Commando A", "equipment": { "Laser": 1, "Machine Gun": 2 } },
      { "type": "Harasser", "number": 3 }
    ],
    "pilots": ["Hawk", "Siren"],
    "parts": { "Laser": 4, "LR Missile/15": 1 }
  },
  "shop": {
    "units": { "Mad Cat A": 2, "Mad Cat W": "none", "Harasser": "no limit" },
    "parts": { "Laser": 10 },
    "pilots": { "Hawk": "none" }
  },
  "drop zones": [[100, 100], [103, 100], [106, 100]],
  "units": {
    "first": { "type": "Mad Cat A", "at": [120, 120], "side": "enemy" },
    "second": { "type": "Mad Cat A", "at": [124, 120], "side": "enemy", "equipment": { "C ER PPC": 1 } },
    "third": { "type": "Harasser", "at": [116, 120], "side": "enemy", "equipment": { "Laser": 1 } },
    "fourth": { "type": "Mad Cat A", "at": [112, 120], "side": "enemy", "equipment": { "c er ppc": 1 } }
  },
  "objectives": [{ "do": "destroy all enemies" }]
}
)";

    constexpr std::string_view Duel = R"({
  "format": 1,
  "kind": "match",
  "title": "Duel",
  "drop zones": { "team 1": [[60, 60], [66, 60], [72, 60]], "team 2": [[300, 60], [306, 60], [312, 60]] },
  "units": {
    "warden": { "type": "Mad Cat W", "at": [164, 118], "side": "third side" },
    "guard": { "type": "Mad Cat W", "at": [164, 122], "side": "third side", "equipment": { "C ER PPC": 1 } }
  },
  "objectives": {
    "team 1": [{ "do": "destroy all enemies" }],
    "team 2": [{ "do": "destroy all enemies" }]
  }
}
)";

    std::string Bytes(const std::filesystem::path& path)
    {
        std::ifstream file(path, std::ios::binary);
        return std::string(std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>());
    }

    std::string Lower(std::string text)
    {
        std::ranges::transform(text, text.begin(),
                               [](unsigned char letter) { return static_cast<char>(std::tolower(letter)); });
        return text;
    }

    std::string Replaced(std::string_view text, std::string_view from, std::string_view to)
    {
        const size_t at = text.find(from);
        REQUIRE(at != std::string_view::npos);
        return std::string(text).replace(at, from.size(), to);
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

    /// <summary>The files a save wrote of missions, by their paths in Data\Missions in lower case.</summary>
    std::map<std::string, std::string> MissionFiles(const MCEditorTestGame& game)
    {
        const std::filesystem::path folder = game.DataFolder() / "Missions";
        std::map<std::string, std::string> files;

        if (std::filesystem::exists(folder))
        {
            for (const auto& entry : std::filesystem::recursive_directory_iterator(folder))
            {
                if (entry.is_regular_file())
                {
                    files.emplace(Lower(entry.path().lexically_relative(folder).string()), Bytes(entry.path()));
                }
            }
        }

        return files;
    }

    /// <summary>The names of the profiles among <paramref name="files"/>.</summary>
    std::vector<std::string> ProfilesIn(const std::map<std::string, std::string>& files)
    {
        std::vector<std::string> names;

        for (const auto& [path, text] : files)
        {
            if (const std::filesystem::path file(path); file.parent_path() == "profiles")
            {
                names.push_back(file.stem().string());
            }
        }

        return names;
    }

    /// <summary>The profile each unit of the mission FIT <paramref name="text"/> has, from the west of the map.</summary>
    std::vector<std::string> ProfilesOfParts(const std::string& text)
    {
        const MCFitText fit(text);
        std::multimap<double, std::string> profiles;

        for (int32_t part = 1; fit.HasBlock(std::format("Part{}", part)); part++)
        {
            const std::string block = std::format("Part{}", part);
            profiles.emplace(fit.Number(block, "PositionX").value_or(0.0),
                             fit.Value(block, "ObjectProfile").value_or("(none)"));
        }

        const auto names = profiles | std::views::values;
        return {names.begin(), names.end()};
    }

    MCMissionUnitSource& UnitNamed(MCMissionSource& mission, std::string_view name)
    {
        const auto found = std::ranges::find(mission.Units, name, &MCMissionUnitSource::Name);
        REQUIRE(found != mission.Units.end());
        return *found;
    }

    /// <summary>Opens the map <paramref name="name"/> as it ships and puts <paramref name="text"/>'s mission on it.</summary>
    void Put(MapDocument& document, const MCEditorTestGame& game, const char* name, std::string_view text)
    {
        const MCMissionReading reading = MCReadMission(text);
        REQUIRE_EQ(LinesOf(reading.Mistakes), "");
        REQUIRE(document.openMissions() != nullptr);
        REQUIRE(document.openMap(game.MapPath(name), reading.Mission.Kind == MCMissionKind::Match));
        static_cast<void>(MCEditorTestGame::Said());
        REQUIRE_EQ(LinesOf(mistakesOnMap(*document.map, reading)), "");
        putMission(*document.map, reading.Mission);
    }

    /// <summary>The file of a pilot of the player's, from the game's archive.</summary>
    std::string PlayersPilot()
    {
        const std::optional<std::vector<uint8_t>> pilot =
            GameFiles(EditorDataPath() + "\\").read("data\\missions\\warriors\\pmw00057.fit");
        REQUIRE(pilot.has_value());
        return std::string(pilot->begin(), pilot->end());
    }

    std::string Saved(MapDocument& document, const MCEditorTestGame& game, const char* name)
    {
        const bool saved = document.saveAll(game.MapPath(name), true);
        return std::format("{}\n{}", saved ? "saved" : "not saved", MCEditorTestGame::Said());
    }
}

TEST_CASE("Mission force: a solo mission's force, shop and units' equipment are in the files its save writes")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    MCTestGame::OpenFastFiles();
    const MCEditorTestGame game("mission-force");
    game.TakeStockMap(RaidMap);
    game.TakeUnitArchive();
    MapDocument document;
    Put(document, game, RaidMap, Raid);
    CHECK_EQ(MCMissionText(missionOf(*document.map), Raid), std::string(Raid));
    CHECK_EQ(Saved(document, game, RaidMap), "saved\n");

    // The second and fourth units have the same, in one file; the third has one; the force's Commando has one.
    std::map<std::string, std::string> files = MissionFiles(game);
    const std::vector<std::string> own = ProfilesIn(files);
    CHECK_EQ(own.size(), size_t{3});
    CHECK(std::ranges::all_of(own, [](const std::string& name)
                              { return name.starts_with(OwnLetter) && name.size() == OwnLength; }));
    const std::vector<std::string> parts = ProfilesOfParts(files[std::format("{}.fit", RaidMap)]);
    REQUIRE_EQ(parts.size(), size_t{4});
    // From the fourth unit to the second, by where they stand.
    CHECK_EQ(parts[2], "PM207100");
    CHECK_EQ(parts[0], parts[3]);
    CHECK(parts[0] != parts[1]);
    CHECK(std::ranges::contains(own, parts[0]) && std::ranges::contains(own, parts[1]));
    MissionStock stock;
    CHECK((MCEquipmentOf(files[std::format("profiles/{}.fit", parts[0])], stock.parts()) ==
           std::vector<MCNamedCount>{{"C ER PPC", 1}, {"C Sensor - Basic", 1}}));

    // As a recovery copy is opened, in a folder with none of the game's files.
    {
        const MCMissionReading reading = MCReadMission(Raid);
        const std::filesystem::path root = game.DataFolder().parent_path();
        const std::filesystem::path recovery = root / "recovery";
        std::filesystem::create_directory(recovery);
        SetEditorDataPath(recovery.c_str(), root.c_str());
        const std::string mistakes = LinesOf(mistakesOnMap(*document.map, reading));
        const size_t loose = MissionStock::looseProfiles().size();
        SetEditorDataPath(root.c_str());
        CHECK_EQ(mistakes, "");
        CHECK_EQ(loose, size_t{0});
        CHECK_EQ(MissionStock::looseProfiles().size(), own.size());
    }

    // The start file, its force in the order it's written, and the shop: Clan's with the lines that change it.
    auto& map = static_cast<SingleMap&>(*document.map);
    const std::string start =
        "FITini\r\n[Mechs]\r\nul NumMechs=0\r\n\r\n[Vehicles]\r\nul NumVehicles=0\r\n\r\n"
        "[Warriors]\r\nul NumWarriors=0\r\n\r\n[Components]\r\nul NumComponents=0\r\n\r\nFITend\r\n";
    const SoloStartFiles written = map.startFilesOf(RaidMap, start);
    const MCFitText fit(written.start);
    CHECK_EQ(fit.Value("Mech0", "Profile").value_or(""), "PM207400");
    CHECK_EQ(fit.Value("Mech0", "NumAvailable").value_or(""), "2");
    const std::string commando = fit.Value("Mech1", "Profile").value_or("");
    CHECK(std::ranges::contains(own, commando) && !std::ranges::contains(parts, commando));
    CHECK_EQ(fit.Value("Vehicle0", "NumAvailable").value_or(""), "3");
    CHECK_EQ(fit.Value("Components", "NumComponents").value_or(""), "2");
    // A start file without the entries for a force gets them.
    const MCFitText bare(map.startFilesOf(RaidMap, "FITini\r\nFITend\r\n").start);
    CHECK_EQ(bare.Value("Mechs", "NumMechs").value_or(""), "2");
    CHECK_EQ(bare.Value("Mech1", "Profile").value_or(""), commando);
    const std::string shopFile = std::format("{}.pur", RaidMap);
    REQUIRE(files.contains(shopFile));
    CHECK_EQ(Lower(static_cast<LPCTSTR>(written.shopPath)).ends_with(shopFile), true);
    const MCShopFile clan = stock.shop(MCShopStart::Clan);
    const MCShopFile sold = MCShopOf(files[shopFile]);
    CHECK_EQ(sold.Pilots.size(), clan.Pilots.size() - 1);
    const auto madCat = std::ranges::find_if(sold.Mechs, [](const MCShopFile::MCMech& mech)
                                             { return Lower(mech[0].Profile) == "pm207100"; });
    REQUIRE(madCat != sold.Mechs.end());
    CHECK_EQ((*madCat)[0].Count, 2);
    CHECK_EQ((*madCat)[1].Count, MCShopCount::None);

    // A purchase file made by hand isn't written over.
    document.nameDocument(game.MapPath(RaidMap));
    const std::filesystem::path shopPath = game.DataFolder() / "Missions" / shopFile;
    const std::string ours = Bytes(shopPath);
    const std::string handMade = "FITini\r\n[Header]\r\nl NumMechs = 0\r\nFITend\r\n";
    std::ofstream(shopPath, std::ios::binary) << handMade;
    const std::string refused = Saved(document, game, RaidMap);
    CHECK(refused.starts_with("not saved\n"));
    CHECK(refused.contains("was made by hand."));
    CHECK_EQ(Bytes(shopPath), handMade);

    // One that starts as 1998's and changes nothing of it writes none, so the file stays and the save goes on.
    const MCMissionShop sells = map.shop;
    map.shop = {.Start = static_cast<int32_t>(MCShopStart::Clan), .Pilots = {{"Hawk", 1}}};
    CHECK_EQ(Saved(document, game, RaidMap), "saved\n");
    CHECK_EQ(Bytes(shopPath), handMade);
    map.shop = sells;
    std::ofstream(shopPath, std::ios::binary) << ours;

    // Nor is a profile, by its first lines: a save's says whose it is.
    const std::filesystem::path profilePath =
        game.DataFolder() / "Missions" / "Profiles" / std::format("{}.fit", parts[1]);
    const std::string profile = Bytes(profilePath);
    REQUIRE(!profile.empty());
    std::ofstream(profilePath, std::ios::binary) << handMade;
    const std::string keeps = Saved(document, game, RaidMap);
    CHECK(keeps.starts_with("not saved\n"));
    CHECK(keeps.contains(" was made by hand. This mission's own equipment would be written over it: "));
    CHECK_EQ(Bytes(profilePath), handMade);
    std::ofstream(profilePath, std::ios::binary) << profile;
    CHECK_EQ(Saved(document, game, RaidMap), "saved\n");

    // Opened by its text it's the same mission, and with a unit's equipment and the shop gone so are their files.
    MapDocument again;
    REQUIRE(again.openMissions() != nullptr);
    REQUIRE(again.openMission(CString(RaidMap), true));
    CHECK(missionOf(*again.map) == missionOf(*document.map));
    MCMissionSource fewer = missionOf(*document.map);
    UnitNamed(fewer, "third").Equipment.reset();
    fewer.Shop = {};
    putMission(*document.map, fewer);
    CHECK_EQ(Saved(document, game, RaidMap), "saved\n");
    files = MissionFiles(game);
    CHECK((ProfilesIn(files) == std::vector<std::string>{std::min(parts[0], commando), std::max(parts[0], commando)}));
    CHECK(!files.contains(shopFile));

    const std::filesystem::path profiles = game.DataFolder() / "Missions" / "Profiles";
    const std::filesystem::path itsOwn = profiles / std::format("{}.fit", commando);
    REQUIRE(std::filesystem::exists(itsOwn));

    // With a profile that can't be deleted, or read to tell whose it is, all of it stays.
    for (const std::filesystem::perms right : {std::filesystem::perms::owner_write, std::filesystem::perms::owner_read})
    {
        {
            const MCEditorTestFiles::WithoutRights sealed(itsOwn, right);
            CHECK(!deleteMap(document.database, RaidMap));
        }

        CHECK(MCEditorTestGame::Said().ends_with(".fit. The map is still in the list.\n"));
        CHECK(MissionFiles(game) == files);
    }

    // A save, which takes away those it no longer names, leaves one that it can't tell.
    const std::filesystem::path another = profiles / std::format("{}0000000.fit", OwnLetter);
    std::ofstream(another, std::ios::binary) << "another's";
    {
        const MCEditorTestFiles::WithoutRights sealed(another, std::filesystem::perms::owner_read);
        CHECK_EQ(Saved(document, game, RaidMap), "saved\n");
        CHECK(std::filesystem::exists(another));
    }

    std::filesystem::remove(another);

    // Deleted, the mission leaves nothing.
    deleteMap(document.database, RaidMap);
    CHECK_EQ(MissionFiles(game).size(), size_t{0});
}

TEST_CASE("Mission force: a match's unit with equipment of its own has a profile the start file can name")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    MCTestGame::OpenFastFiles();
    const MCEditorTestGame game("match-force");
    game.TakeStockMap(DuelMap);
    game.TakeUnitArchive();
    MapDocument document;
    Put(document, game, DuelMap, Duel);
    CHECK_EQ(Saved(document, game, DuelMap), "saved\n");
    std::map<std::string, std::string> files = MissionFiles(game);
    const std::vector<std::string> own = ProfilesIn(files);
    REQUIRE_EQ(own.size(), size_t{1});
    CHECK_EQ(own[0].size(), OwnLength);
    const std::vector<std::string> parts = ProfilesOfParts(files[std::format("{}.fit", DuelMap)]);
    CHECK_EQ(std::ranges::count(parts, own[0]), 1);
    CHECK_EQ(std::ranges::count(parts, "PM207400"), 1);

    CHECK_EQ(std::string(ownProfilesToPack(*document.map, DuelMap).GetString()),
             std::format("Data\\Missions\\Profiles\\{}.fit\n", own[0]));

    // Another map's are others.
    CHECK_EQ(Saved(document, game, "duel two"), "saved\n");
    CHECK_EQ(ProfilesIn(MissionFiles(game)).size(), size_t{2});
}

TEST_CASE("Mission force: what the game hasn't, or a unit can't have, is named with its line and stops a save")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    MCTestGame::OpenFastFiles();
    const MCEditorTestGame game("force-mistakes");
    game.TakeStockMap(RaidMap);
    game.TakeUnitArchive();
    MapDocument document;
    Put(document, game, RaidMap, Raid);

    const auto mistakesWith = [&document](std::string_view from, std::string_view to)
    {
        const MCMissionReading reading = MCReadMission(Replaced(Raid, from, to));
        REQUIRE_EQ(LinesOf(reading.Mistakes), "");
        return LinesOf(mistakesOnMap(*document.map, reading));
    };

    CHECK_EQ(
        mistakesWith("\"Mad Cat W\", \"number\"", "\"Mad Cat\", \"number\""),
        "9: force: there is no \"Mad Cat\": a 'Mech's type has its variant, \"Mad Cat A\", \"Mad Cat W\" or \"Mad Cat "
        "J\"\n");
    CHECK_EQ(mistakesWith("\"Machine Gun\": 2", "\"Machine Gum\": 2"),
             "10: force, Commando A: there is no weapon or sensor \"Machine Gum\"; did you mean \"Machine Gun\"?\n");
    CHECK_EQ(mistakesWith("[\"Hawk\"", "[\"Hawx\""), "13: force: there is no pilot \"Hawx\"; did you mean \"HAWK\"?\n");
    // By the name of a file: the second one of a pilot of the player's, but none of the computer's.
    CHECK_EQ(mistakesWith("[\"Hawk\"", "[\"pmw00086\""), "");
    CHECK(mistakesWith("[\"Hawk\"", "[\"PMW00114\"").starts_with("13: force: there is no pilot \"PMW00114\""));
    CHECK_EQ(mistakesWith("[\"Hawk\"", "[\"PMW00053\""),
             "13: force: the name of the pilot \"PMW00053\" is \"SIREN\"\n");
    CHECK_EQ(mistakesWith("[\"Hawk\"", "[\"siren\""), "13: force: \"Siren\" is given twice\n");
    CHECK_EQ(mistakesWith("\"Laser\": 4", "\"Lasers\": 4"),
             "14: force: there is no weapon or sensor \"Lasers\"; did you mean \"Laser\"?\n");
    CHECK_EQ(mistakesWith("\"Harasser\": \"no limit\"", "\"Harrasser\": \"no limit\""),
             "17: shop: there is no \"Harrasser\"; did you mean \"Harasser\"?\n");
    CHECK_EQ(mistakesWith("\"Harasser\": \"no limit\"", "\"Elemental\": \"no limit\""),
             "17: shop: the player can't have an Elemental\n");
    CHECK_EQ(mistakesWith("\"C ER PPC\": 1 }", "\"C ER PPC\": 9 }"),
             "24: second: 64.5 tons too heavy: it can carry 57 tons of weapons and sensors, and has 121.5 tons\n");

    // As a unit made another type on the map may be: the save says it, and writes nothing.
    MCMissionSource mission = missionOf(*document.map);
    UnitNamed(mission, "second").Equipment = {{"C ER PPC", 9}};
    putMission(*document.map, mission);
    CHECK_EQ(Saved(document, game, RaidMap),
             "not saved\nsecond: 64.5 tons too heavy: it can carry 57 tons of weapons and "
             "sensors, and has 121.5 tons\n");
    CHECK_EQ(ProfilesIn(MissionFiles(game)).size(), size_t{0});
}

/// <summary>A mission may give nothing else of the game's: each file is looked for all the same, and only by a name.</summary>
TEST_CASE("Mission force: a unit's, a pilot's and a train car's own file is one the game has")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    MCTestGame::OpenFastFiles();
    const MCEditorTestGame game("force-files");
    game.TakeUnitArchive();
    const auto mistakesOf = [](const MCMissionSource& mission)
    {
        std::string lines;

        for (const ForceMistake& mistake : mistakesInForces(mission))
        {
            lines += std::format("{}: {}\n", mistake.path, mistake.what);
        }

        return lines;
    };

    const auto withUnit = [&mistakesOf](std::string unitFile, std::string pilotFile)
    {
        MCMissionSource mission;
        mission.Units.push_back({.Name = "first", .UnitFile = std::move(unitFile), .PilotFile = std::move(pilotFile)});
        return mistakesOf(mission);
    };

    CHECK_EQ(withUnit("PM207100", ""), "");
    CHECK_EQ(withUnit("PM999999", ""), "units/first/unit file: first: the game has no file PM999999.fit\n");
    CHECK_EQ(withUnit("..\\warriors\\PM207100", ""),
             "units/first/unit file: first: the game has no file ..\\warriors\\PM207100.fit\n");
    CHECK_EQ(withUnit("", "../PMW00114"), "units/first/pilot file: first: the game has no file ../PMW00114.fit\n");

    // A computer's pilot has no callsign, and the game stops as a mission starts with one in a 'Mech the player gets.
    const auto withPilot = [&mistakesOf](const char* type, std::string pilotFile, bool joins)
    {
        MCMissionSource mission;
        mission.Units.push_back(
            {.Name = "first", .Type = type, .JoinsPlayer = joins, .PilotFile = std::move(pilotFile)});
        return mistakesOf(mission);
    };

    CHECK_EQ(withPilot("Commando A", "PMW00114", false), "");
    CHECK_EQ(withPilot("Commando A", "PMW00057", true), "");
    CHECK_EQ(withPilot("Harasser", "PMW00114", true), "");
    CHECK(withPilot("Commando A", "PMW00114", true)
              .starts_with("units/first/pilot file: first: \"PMW00114\" is a pilot of the computer's"));

    // Another type's body: the game stops at a number of nothing, or of a building.
    const auto withBody = [&mistakesOf](const char* type, int32_t body, bool joins = false)
    {
        MCMissionSource mission;
        mission.Units.push_back({.Name = "first", .Type = type, .JoinsPlayer = joins, .Body = body});
        return mistakesOf(mission);
    };

    constexpr int32_t Turkina = 878;
    constexpr int32_t TowedTurret = 417;
    CHECK_EQ(withBody("Commando A", Turkina), "");
    CHECK_EQ(withBody("Harasser", TowedTurret), "");
    CHECK_EQ(withBody("Commando A", TowedTurret), "units/first/body: first: the game has no 'Mech number 417\n");
    CHECK_EQ(withBody("Harasser", 9999), "units/first/body: first: the game has no vehicle number 9999\n");
    CHECK_EQ(withBody("Elemental Carrier", TowedTurret),
             "units/first/body: first: an Elemental Carrier has the body of its type. Remove \"body\"\n");
    CHECK_EQ(withBody("Commando A", Turkina, true),
             "units/first/body: first: a unit that joins the player has the body of its type. Remove \"body\"\n");

    // The game stops too at one of the player's without all that its list of them shows, and reads eleven characters of
    // its file's name.
    const std::string pilot = PlayersPilot();
    const auto givePilot = [&game](const std::string& name, const std::string& text)
    { MCEditorTestFiles::WriteBytes(game.DataFolder() / "Missions" / "Warriors" / (name + ".fit"), text); };

    givePilot("Elevenlong1", pilot);
    givePilot("Twelve_long1", pilot);
    givePilot("nosign", Replaced(pilot, "st Callsign", "st Another"));
    givePilot("noface", Replaced(pilot, "st Picture", "st Another"));
    CHECK_EQ(withPilot("Commando A", "Elevenlong1", true), "");
    CHECK_EQ(withPilot("Commando A", "Twelve_long1", false), "");
    CHECK(withPilot("Commando A", "Twelve_long1", true)
              .starts_with("units/first/pilot file: first: \"Twelve_long1\" has a name of 12 characters"));
    CHECK(withPilot("Commando A", "nosign", true).starts_with("units/first/pilot file: first: \"nosign\" is a pilot"));
    CHECK(withPilot("Commando A", "noface", true).starts_with("units/first/pilot file: first: \"noface\" is a pilot"));

    MCMissionSource train;
    train.TrainCars.push_back({.File = "..\\engine"});
    CHECK_EQ(mistakesOf(train), "train cars/1/file: a train car: the game has no file ..\\engine.fit\n");
}

TEST_CASE("Mission force: a 'Mech that joins the player has one of the player's pilots, and nobody has the same one")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    constexpr const char* Name = "helpers";
    MCTestGame::OpenFastFiles();
    const MCEditorTestGame game("force-joining");
    game.TakeStockMap(RaidMap);
    game.TakeUnitArchive();
    MapDocument document;
    constexpr std::string_view Zones = "[[100, 100], [103, 100], [106, 100]]";
    constexpr std::string_view First = R"("first": {)";
    Put(document, game, RaidMap,
        Replaced(
            Replaced(Raid, Zones, "[[100, 100], [103, 100]]"), First,
            R"("friend": { "type": "Commando A", "at": [110, 124], "side": "allied", "comes in at": "asleep", "joins the player": true },
    "other friend": { "type": "Commando A", "at": [114, 124], "side": "allied", "comes in at": "asleep", "joins the player": true },
    "first": {)"));
    REQUIRE_EQ(Saved(document, game, Name), "saved\n");

    const MissionStock stock;
    const MCFitText fit(MissionFiles(game).at(std::format("{}.fit", Name)));
    std::vector<std::string> pilots;

    for (int32_t warrior = 1; fit.HasBlock(std::format("Warrior{}", warrior)); warrior++)
    {
        if (const std::string pilot = fit.Value(std::format("Warrior{}", warrior), "Profile").value_or("");
            stock.isPlayersPilot(pilot))
        {
            pilots.push_back(Lower(pilot));
        }
    }

    REQUIRE_EQ(pilots.size(), 2);
    CHECK(pilots.front() != pilots.back());

    for (const char* const callsign : {"Hawk", "Siren"})
    {
        CHECK(!std::ranges::contains(pilots, Lower(MissionStock().pilotNamed(callsign).value_or(""))));
    }
}

/// <summary>A 'Mech that joins with no pilot of its own gets one that nobody has: a save says so when there is none.</summary>
TEST_CASE("Mission force: a save says so if no pilot is left for a 'Mech that joins the player")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    MCTestGame::OpenFastFiles();
    const MCEditorTestGame game("force-no-pilot");
    game.TakeStockMap(RaidMap);
    game.TakeUnitArchive();
    MapDocument document;
    Put(document, game, RaidMap, Raid);
    MissionStock stock;

    const auto savedWith = [&](size_t left)
    {
        MCMissionSource mission = MCReadMission(Raid).Mission;
        mission.DropZones[0].pop_back();
        mission.Force.Pilots.clear();
        std::ranges::transform(stock.pilots() | std::views::take(stock.pilots().size() - left),
                               std::back_inserter(mission.Force.Pilots), &MissionStock::Pilot::callsign);

        for (int32_t friends = 0; friends < 2; friends++)
        {
            mission.Units.push_back({.Name = std::format("friend {}", friends + 1),
                                     .Type = "Commando A",
                                     .At = {.Col = 110 + friends * 4, .Row = 124},
                                     .Side = MCMapSide::Team1,
                                     .Entry = MCUnitEntry::Asleep,
                                     .JoinsPlayer = true});
        }

        putMission(*document.map, mission);
        return Saved(document, game, "everyone");
    };

    CHECK_EQ(savedWith(2), "saved\n");
    CHECK_EQ(savedWith(1),
             "not saved\nfriend 2: no pilot is left for this 'Mech. Remove a pilot from the pilots of the "
             "starting force, or give the unit a \"pilot file\"\n");
}

namespace
{
    /// <summary>
    /// <see cref="Raid"/> with <paramref name="units"/> too, and the two drop zones that leave a lance for those that join.
    /// </summary>
    std::string RaidWithJoining(std::string_view units)
    {
        return Replaced(Replaced(Raid, "[[100, 100], [103, 100], [106, 100]]", "[[100, 100], [103, 100]]"),
                        R"("first": {)", std::format("{}\n    \"first\": {{", units));
    }

    /// <summary>A line of a mission's units: one of <paramref name="type"/> that joins the player.</summary>
    std::string JoiningUnit(std::string_view name, std::string_view type, int32_t col, std::string_view more = "")
    {
        return std::format(R"("{}": {{ "type": "{}", "at": [{}, 124], "side": "allied", "comes in at": "asleep", )"
                           R"("joins the player": true{} }},)",
                           name, type, col, more);
    }
}

/// <summary>
/// The game knows a vehicle that joins the player from a 'Mech by the V in the name of its file
/// (MCLogistics::WriteStartFile), the name of one a save makes too.
/// </summary>
TEST_CASE("Mission force: the file made for a unit that joins the player says which it is, a 'Mech or a vehicle")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    constexpr const char* Name = "helpers";
    // A name with no V by chance is one in five for a vehicle's, and one with a V is one in five for a 'Mech's.
    constexpr int32_t Tries = 10;
    MCTestGame::OpenFastFiles();
    const MCEditorTestGame game("force-joining-files");
    game.TakeStockMap(RaidMap);
    game.TakeUnitArchive();
    MapDocument document;
    Put(document, game, RaidMap, Raid);
    std::set<std::string> made;

    for (int32_t number = 1; number <= Tries; number++)
    {
        // The parts a unit starts with are in its file, so each number of them makes another.
        const std::string units =
            JoiningUnit("friend", "Commando A", 110, std::format(R"(, "equipment": {{ "Machine Gun": {} }})", number)) +
            JoiningUnit("van", "Harasser", 114, std::format(R"(, "equipment": {{ "Machine Gun": {} }})", number));
        const MCMissionReading reading = MCReadMission(RaidWithJoining(units));
        REQUIRE_EQ(LinesOf(reading.Mistakes), "");
        putMission(*document.map, reading.Mission);
        REQUIRE_EQ(Saved(document, game, Name), "saved\n");
        const MCFitText fit(MissionFiles(game).at(std::format("{}.fit", Name)));

        for (int32_t part = 1; fit.HasBlock(std::format("Part{}", part)); part++)
        {
            const std::string block = std::format("Part{}", part);
            const std::string profile = Lower(fit.Value(block, "ObjectProfile").value_or(""));

            if (Lower(fit.Value(block, "PlayerPart").value_or("")) != "true" || !profile.starts_with(OwnLetter))
            {
                continue;
            }

            made.insert(profile);
            const bool isVehicle =
                !MCFitText(MissionFiles(game).at(std::format("profiles/{}.fit", profile))).HasBlock("Head");
            CHECK_EQ(std::format("{}: {}", profile, profile.contains('v')), std::format("{}: {}", profile, isVehicle));
        }
    }

    CHECK(made.size() >= Tries);

    // One the text names is to be as the game takes it.
    const auto withFile = [](std::string_view type, std::string_view file)
    {
        MCMissionSource mission = MCReadMission(RaidWithJoining(JoiningUnit("friend", type, 110))).Mission;
        UnitNamed(mission, "friend").UnitFile = file;
        const std::vector<ForceMistake> mistakes = mistakesInForces(mission);
        return mistakes.empty() ? std::string() : mistakes.front().what;
    };

    CHECK(withFile("Harasser", "PM101100").contains("is the wrong kind"));
    CHECK(!withFile("Commando A", "PM101100").contains("is the wrong kind"));
}

/// <summary>
/// The game finds a joining 'Mech's pilot by its place among all that join, so none may be after a vehicle. Those that keep
/// their places, as a copy's with a script of its own do, may leave no room before them.
/// </summary>
TEST_CASE("Mission force: a save says so if a 'Mech would join the player after a vehicle that keeps its place")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    constexpr const char* Name = "helpers";
    MCTestGame::OpenFastFiles();
    const MCEditorTestGame game("force-joining-order");
    game.TakeStockMap(RaidMap);
    game.TakeUnitArchive();
    MapDocument document;
    const std::string kept = JoiningUnit("van", "Harasser", 110, R"(, "group": 1, "place in group": 1)");
    const std::string mech = JoiningUnit("friend", "Commando A", 114);
    Put(document, game, RaidMap, RaidWithJoining(kept + mech));
    CHECK(Saved(document, game, Name).starts_with("not saved\nA 'Mech cannot join the player after a vehicle."));

    const auto savedWith = [&](const std::string& units)
    {
        putMission(*document.map, MCReadMission(RaidWithJoining(units)).Mission);
        return Saved(document, game, Name);
    };

    CHECK_EQ(savedWith(JoiningUnit("van", "Harasser", 110) + mech), "saved\n");
    CHECK_EQ(savedWith(JoiningUnit("van", "Harasser", 110, R"(, "group": 1, "place in group": 2)") +
                       JoiningUnit("friend", "Commando A", 114, R"(, "group": 1, "place in group": 1)")),
             "saved\n");

    // The group is before the place in it, and those with no place of their own are in the third.
    constexpr std::string_view Refused = "not saved\nA 'Mech cannot join the player after a vehicle.";
    CHECK(savedWith(JoiningUnit("van", "Harasser", 110, R"(, "group": 1, "place in group": 2)") +
                    JoiningUnit("friend", "Commando A", 114, R"(, "group": 2, "place in group": 1)"))
              .starts_with(Refused));
    CHECK(savedWith(JoiningUnit("van", "Harasser", 110) +
                    JoiningUnit("friend", "Commando A", 114, R"(, "group": 5, "place in group": 1)"))
              .starts_with(Refused));
    CHECK_EQ(savedWith(JoiningUnit("van", "Harasser", 110, R"(, "group": 2, "place in group": 1)") +
                       JoiningUnit("friend", "Commando A", 114, R"(, "group": 1, "place in group": 2)")),
             "saved\n");
}

/// <summary>
/// A side has 32 groups, and one with a unit that keeps its place takes no others: a unit that none has room for would be
/// in the mission at another's place.
/// </summary>
TEST_CASE("Mission force: a save says so if a unit has no group to go in")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    MCTestGame::OpenFastFiles();
    const MCEditorTestGame game("force-no-group");
    game.TakeStockMap(RaidMap);
    game.TakeUnitArchive();
    MapDocument document;
    Put(document, game, RaidMap, Raid);

    const auto savedWith = [&](int32_t groups)
    {
        constexpr int32_t Row = 8;
        MCMissionSource mission = MCReadMission(Raid).Mission;

        for (int32_t group = 1; group <= groups; group++)
        {
            mission.Units.push_back({.Name = std::format("keeper {}", group),
                                     .Type = "Harasser",
                                     .At = {.Col = 100 + (group - 1) % Row * 3, .Row = 130 + (group - 1) / Row * 3},
                                     .Group = group,
                                     .PlaceInGroup = 1});
        }

        putMission(*document.map, mission);
        return Saved(document, game, "crowd");
    };

    CHECK(savedWith(MCUnitGroups - 1).starts_with("saved\n"));
    CHECK(savedWith(MCUnitGroups).starts_with("not saved\nNo group has room for fourth."));
}

/// <summary>
/// The number of a unit that joins the player is known only as the mission starts: what waits for its loss or its capture
/// asks after it by the script's own name for it.
/// </summary>
TEST_CASE("Mission force: orders that end with a unit that joins the player ask after it by its number in play")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    constexpr const char* Name = "waiters";
    MCTestGame::OpenFastFiles();
    const MCEditorTestGame game("force-joining-until");
    game.TakeStockMap(RaidMap);
    game.TakeUnitArchive();
    MapDocument document;
    Put(document, game, RaidMap,
        RaidWithJoining(JoiningUnit("van", "Harasser", 110) + JoiningUnit("tank", "Bulldog", 114) + R"(
    "mourner": { "type": "Mad Cat A", "at": [128, 124], "side": "enemy",
      "orders": [{ "do": "sentry", "until": { "destroyed": "van" } }, { "do": "attack" }] },
    "watcher": { "type": "Mad Cat A", "at": [132, 124], "side": "enemy",
      "orders": [{ "do": "sentry", "until": { "captured": "tank" } }, { "do": "attack" }] },)"));
    REQUIRE_EQ(Saved(document, game, Name), "saved\n");
    std::map<std::string, std::string> files = MissionFiles(game);
    const std::string orders = files[std::format("warriors/{}orders.abl", Name)];
    CHECK(orders.contains("isDeadOrFled(JoiningUnits) OR HasLeft(JoiningUnits)"));
    CHECK(orders.contains("isCaptured((JoiningUnits + 1)) > 0"));
    CHECK(orders.contains(std::format("eternal integer {}", MCJoiningUnitsName)) ||
          orders.contains(std::format("{} = ", MCJoiningUnitsName)));
    const std::string script = files[std::format("{}_init.abi", Name)];
    const size_t found = script.find(std::format("{} = ", MCJoiningUnitsName));
    const size_t allowed = script.find("setCaptureable((JoiningUnits + 1),TRUE)");
    CHECK(found != std::string::npos);
    CHECK(allowed != std::string::npos);
    CHECK(found < allowed);
}

/// <summary>
/// The game gives a unit that joins the player a pilot of the player's, who waits for orders: what the map maker had it do
/// never runs, and the list of the map's problems says so.
/// </summary>
TEST_CASE("Mission force: a unit that joins the player and has orders is among the map's problems")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    MCTestGame::OpenFastFiles();
    const MCEditorTestGame game("force-joining-orders");
    game.TakeStockMap(RaidMap);
    game.TakeUnitArchive();
    MapDocument document;
    Put(document, game, RaidMap, Raid);

    const auto problemsWith = [&document](std::string_view more, std::string_view events = "")
    {
        std::string text = RaidWithJoining(JoiningUnit("van", "Harasser", 110, more));

        if (!events.empty())
        {
            text = Replaced(text, R"("objectives": )", std::format("\"events\": {},\n  \"objectives\": ", events));
        }

        const MCMissionReading reading = MCReadMission(text);
        REQUIRE_EQ(LinesOf(reading.Mistakes), "");
        putMission(*document.map, reading.Mission);
        std::string said;

        for (const MCMapProblem& problem : MCMapProblemsOf(mapFactsOf(*document.map, nullptr)))
        {
            if (problem.Sentence.contains("joins the player"))
            {
                said += problem.Sentence + "\n";
            }
        }

        return said;
    };

    CHECK_EQ(problemsWith(""), "");
    CHECK_EQ(problemsWith(R"(, "orders": { "do": "none" })"), "");
    // The player's own, which a copy of a campaign's mission has.
    CHECK_EQ(problemsWith(R"(, "script": "pbrain")"), "");
    constexpr std::string_view Orders =
        "A Harasser joins the player, so it does not follow the orders that you gave it.\n";
    CHECK_EQ(problemsWith(R"(, "orders": { "do": "go to", "path": [[120, 130]] })"), Orders);
    CHECK_EQ(problemsWith(R"(, "repairs at": 40)"), Orders);
    CHECK_EQ(
        problemsWith(
            "", R"({ "go": { "when": { "time": "1:00" }, "do": { "orders": { "do": "attack" }, "for": ["van"] } } })"),
        Orders);
    CHECK_EQ(problemsWith(R"(, "script": "myvan")"),
             "A Harasser joins the player, so it does not run the script \"myvan\".\n");
}

/// <summary>
/// The first and the last of a kind that join trade places as the game starts, so a save writes each in the other's row. A
/// mission whose text can't be read opens from the rows, with each where it was.
/// </summary>
TEST_CASE("Mission force: units are where they were when a mission opens without its text, or from its rows alone")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    constexpr const char* Name = "helpers";
    MCTestGame::OpenFastFiles();
    const MCEditorTestGame game("force-joining-rows");
    game.TakeStockMap(RaidMap);
    game.TakeUnitArchive();
    MapDocument document;
    Put(document, game, RaidMap,
        RaidWithJoining(
            JoiningUnit("van", "Harasser", 110, R"(, "shift x": 9, "shift y": -60, "shift rotation": -45)") +
            JoiningUnit("tank", "Bulldog", 114) + JoiningUnit("friend", "Commando A", 118) +
            JoiningUnit("other", "Commando W", 122)));
    REQUIRE_EQ(Saved(document, game, Name), "saved\n");

    const auto joining = [&document]
    {
        std::map<int32_t, std::string> units;

        for (const MCMissionUnitSource& unit : missionOf(*document.map).Units)
        {
            if (unit.JoinsPlayer)
            {
                int32_t x = 0;
                int32_t y = 0;
                document.map->cellToWorld(unit.At.Col, unit.At.Row, &x, &y);
                units[x + unit.Shift.X] =
                    std::format("{} at {}, turned {}", unit.Type, y + unit.Shift.Y, unit.Shift.Rotation);
            }
        }

        return units;
    };

    const std::map<int32_t, std::string> before = joining();
    REQUIRE_EQ(before.size(), 4);

    // One that is moved is in the middle of its new cell, and one that is put back is where it was.
    const auto shifted = std::ranges::find_if(document.map->movers, [](const EditorObject* object)
                                              { return static_cast<const MoverObject*>(object)->shift().X == 9; });
    REQUIRE(shifted != document.map->movers.end());
    auto& van = static_cast<MoverObject&>(**shifted);
    van.cellCol++;
    CHECK((van.shift() == MCUnitShift{}));
    van.cellCol--;
    CHECK((van.shift() == MCUnitShift{.X = 9, .Y = -60, .Rotation = -45}));
    REQUIRE(std::filesystem::remove(game.TextPath(Name)));
    REQUIRE(document.openMission(Name, false));
    CHECK(joining() == before);

    // The files the game plays gone too, it has its rows.
    REQUIRE(std::filesystem::remove(game.DataFolder() / "Missions" / std::format("{}.fit", Name)));
    REQUIRE(document.openMission(Name, false));
    CHECK(joining() == before);
}

/// <summary>
/// Several units can be at one place, each shown on a cell of its own: what names one still names it when the mission opens
/// without its text, whichever of them the map then shows there. The orders that a save wrote as a script stay a script,
/// which the next save leaves as it is. A place off the map is refused.
/// </summary>
TEST_CASE("Mission force: orders keep the one they name of several units at one place, without the text too")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    constexpr const char* Name = "stacked";
    constexpr const char* Script = "warriors/stackedorders.abl";
    MCTestGame::OpenFastFiles();
    const MCEditorTestGame game("force-stacked");
    game.TakeStockMap(RaidMap);
    game.TakeUnitArchive();
    MapDocument document;
    // Three allied units, all at [112, 124]: a cell is 128 / 3 units.
    const std::string text =
        Replaced(Raid, R"("first": {)", R"("near": { "type": "Bulldog", "at": [112, 124], "side": "allied" },
    "middle": { "type": "Harasser", "at": [113, 124], "side": "allied", "shift x": -43 },
    "far": { "type": "Commando A", "at": [114, 124], "side": "allied", "shift x": -85,
      "orders": { "do": "escort", "target": "middle" } },
    "hunter": { "type": "Mad Cat J", "at": [120, 124], "side": "enemy",
      "orders": { "do": "destroy unit", "target": "far", "any enemy": true } },
    "picky": { "type": "Mad Cat J", "at": [118, 126], "side": "enemy",
      "orders": { "do": "destroy unit", "target": "far" } },
    "first": {)");
    Put(document, game, RaidMap, text);
    REQUIRE_EQ(Saved(document, game, Name), "saved\n");
    // 1998's script plays the one that has no preference, the editor's own the other.
    CHECK(MissionFiles(game).contains(Script));
    const std::string fit = TextOf(GameFiles(EditorDataPath() + "\\"), "data\\missions\\stacked.fit");
    CHECK(fit.contains("\"DredKill01\""));
    CHECK(fit.contains("\"stackedOrders\""));
    const std::filesystem::path script = game.DataFolder() / "Missions" / "Warriors" / "stackedOrders.abl";
    const std::string orders = MCEditorTestFiles::Bytes(script);
    CHECK(!orders.empty());

    // A Quick Save writes the text, from which the mission opens then: the script is kept by that time, and it stays.
    const std::filesystem::path kept = script.string() + KEPT_ORDERS_SUFFIX;
    REQUIRE(std::filesystem::remove(game.TextPath(Name)));
    REQUIRE(document.openMission(Name, false));
    REQUIRE(document.saveWhole(game.MapPath(Name), true, MissionSave::Quick));
    CHECK(MCEditorTestFiles::Bytes(script) == orders);
    CHECK(MCEditorTestFiles::Bytes(kept) == orders);
    REQUIRE(document.openMission(Name, false));
    CHECK(Saved(document, game, Name).starts_with("saved\n"));
    CHECK(!MissionFiles(game).contains(Script));
    CHECK(MCEditorTestFiles::Bytes(kept) == orders);
    REQUIRE(std::filesystem::remove(kept));
    Put(document, game, Name, text);
    REQUIRE_EQ(Saved(document, game, Name), "saved\n");
    REQUIRE(MCEditorTestFiles::Bytes(script) == orders);

    for (int32_t save = 0; save < 2; save++)
    {
        REQUIRE(std::filesystem::remove(game.TextPath(Name)));
        REQUIRE(document.openMission(Name, false));
        const MCMissionSource mission = missionOf(*document.map);
        std::string said;

        for (const MCMissionUnitSource& unit : mission.Units)
        {
            const auto target = std::ranges::find(mission.Units, unit.Orders.Target, &MCMissionUnitSource::Name);

            if (target != mission.Units.end() || !unit.Script.empty())
            {
                said += std::format("{}: {}\n", unit.Type, target != mission.Units.end() ? target->Type : unit.Script);
            }
        }

        CHECK_EQ(said, "Commando A: Harasser\nMad Cat J: Commando A\n");
        // A script that a save wrote goes by the units' numbers, so it isn't kept as one of a unit's own.
        const bool isTold =
            std::ranges::any_of(document.readBackNotes.value_or(std::vector<std::string>()), [](const std::string& note)
                                { return note.contains("in a script that the editor made, \"stackedOrders\""); });
        CHECK_EQ(isTold, save == 0);
        CHECK(Saved(document, game, Name).starts_with("saved\n"));
        CHECK(!MissionFiles(game).contains(Script));
        // Its orders are nowhere else.
        CHECK(MCEditorTestFiles::Bytes(kept) == orders);
    }

    // The text can name it, by hand: then a save neither writes other orders in it nor takes it away.
    const std::string_view own = R"("orders": { "do": "destroy unit", "target": "far", "any enemy": true } })";
    const std::string named = Replaced(text, own, R"("script": "stackedOrders" })");
    MCEditorTestFiles::WriteBytes(script, orders);
    Put(document, game, Name, named);
    CHECK(Saved(document, game, Name)
              .starts_with(
                  "not saved\nThe orders of this mission need the name stackedOrders.abl, but a different script "
                  "has it."));
    Put(document, game, Name,
        Replaced(named, R"("orders": { "do": "destroy unit", "target": "far" })", R"("orders": { "do": "none" })"));
    CHECK_EQ(Saved(document, game, Name), "saved\n");
    CHECK(MCEditorTestFiles::Bytes(script) == orders);

    MCMissionReading off = MCReadMission(text);
    UnitNamed(off.Mission, "near").Shift.X = -MCMissionLimit::Shift;
    CHECK_EQ(LinesOf(mistakesOnMap(*document.map, off)), "");
    UnitNamed(off.Mission, "near").At = {.Col = 2, .Row = 120};
    CHECK(LinesOf(mistakesOnMap(*document.map, off)).contains("near: \"shift x\" and \"shift y\" put it off the map"));
}

/// <summary>
/// A unit's file may be one that a save made for a unit's equipment, and which the next save of its mission takes away. The
/// text is to have the equipment instead; one that isn't equipment's stays as long as a unit names it.
/// </summary>
TEST_CASE("Mission force: a save never takes away a profile that a unit of the mission names")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    MCTestGame::OpenFastFiles();
    const MCEditorTestGame game("force-named");
    game.TakeStockMap(RaidMap);
    game.TakeUnitArchive();
    MapDocument document;
    Put(document, game, RaidMap, Raid);
    CHECK_EQ(Saved(document, game, RaidMap), "saved\n");
    const std::vector<std::string> own = ProfilesIn(MissionFiles(game));
    REQUIRE(!own.empty());
    const std::filesystem::path profiles = game.DataFolder() / "Missions" / "Profiles";
    const std::filesystem::path itsOwn = profiles / std::format("{}.fit", own.front());
    const std::string profile = Bytes(itsOwn);

    MCMissionSource mission = missionOf(*document.map);
    UnitNamed(mission, "first").UnitFile = own.front();
    putMission(*document.map, mission);
    CHECK_EQ(
        Saved(document, game, RaidMap),
        std::format("not saved\nfirst: {}.fit is a file that a save makes and removes. Give the unit \"equipment\" in "
                    "place of its \"unit file\"\n",
                    own.front()));
    CHECK_EQ(Bytes(itsOwn), profile);

    // As one of a table of parts that has changed since.
    const std::string changed = std::format("{}abcdefg", OwnLetter);
    const std::filesystem::path another = profiles / std::format("{}.fit", changed);
    std::ofstream(another, std::ios::binary) << profile << "\r\n[Changed]\r\nl Since = 1\r\n\r\n";
    UnitNamed(mission, "first").UnitFile = changed;
    putMission(*document.map, mission);
    CHECK_EQ(Saved(document, game, RaidMap), "saved\n");
    CHECK_EQ(Saved(document, game, RaidMap), "saved\n");
    CHECK(std::filesystem::exists(another));
    CHECK(std::ranges::contains(ProfilesOfParts(MissionFiles(game)[std::format("{}.fit", RaidMap)]), changed));

    // That mission's next save could take it from another that names it.
    constexpr const char* Other = "another";
    CHECK(Saved(document, game, Other)
              .starts_with(std::format("not saved\n{}.fit is a file of the mission {}.", changed, RaidMap)));
    // One with a name of the map maker's is no save's.
    std::ofstream(profiles / "mytank.fit", std::ios::binary) << Bytes(another);
    UnitNamed(mission, "first").UnitFile = "mytank";
    putMission(*document.map, mission);
    CHECK_EQ(Saved(document, game, Other), "saved\n");
}

/// <summary>
/// A file's name has the game's letters on the map, as its mission's files do, and the text's where the text has it: one
/// read from the files with an accent makes a text that reads.
/// </summary>
TEST_CASE("Mission force: a unit's file with an accent in its name has the text's letters in the text")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    MCTestGame::OpenFastFiles();
    const MCEditorTestGame game("force-accent");
    game.TakeStockMap(RaidMap);
    game.TakeUnitArchive();
    MapDocument document;
    Put(document, game, RaidMap, Raid);
    MCMissionSource mission = missionOf(*document.map);
    UnitNamed(mission, "first").UnitFile = "Ren\u00e9";
    UnitNamed(mission, "first").PilotFile = "Jos\u00e9";
    putMission(*document.map, mission);
    CHECK_EQ(std::ranges::count_if(document.map->movers,
                                   [](const EditorObject* object)
                                   {
                                       const auto& unit = static_cast<const MoverObject&>(*object);
                                       return unit.unitFile == "Ren\xe9" && unit.pilotFile == "Jos\xe9";
                                   }),
             1);
    CHECK(missionOf(*document.map) == mission);

    // It is one name to every check, of a file in a folder and of one in an archive.
    const std::string pilot = PlayersPilot();
    const std::string computers = Replaced(pilot, "st Brain", "st Another");
    const auto withPilot = [](std::string pilotFile)
    {
        MCMissionSource joining;
        joining.Units.push_back(
            {.Name = "first", .Type = "Commando A", .JoinsPlayer = true, .PilotFile = std::move(pilotFile)});
        const std::vector<ForceMistake> mistakes = mistakesInForces(joining);
        return mistakes.empty() ? std::string() : mistakes.front().what;
    };

    const std::filesystem::path warriors = game.DataFolder() / "Missions" / "Warriors";
    MCEditorTestFiles::WriteBytes(warriors / std::filesystem::path(u8"Jos\u00e9.fit"), pilot);
    MCEditorTestFiles::WriteBytes(warriors / std::filesystem::path(u8"Andr\u00e9.fit"), computers);
    CHECK_EQ(withPilot("Jos\u00e9"), "");
    CHECK(withPilot("Andr\u00e9").starts_with("first: \"Andr\u00e9\" is a pilot of the computer's"));
    const auto entry = [](const std::string& name, const std::string& text)
    {
        return MCFastFileFixture::FastEntry{.Name = std::format("data\\missions\\warriors\\{}.fit", name),
                                            .Data = std::vector<uint8_t>(text.begin(), text.end())};
    };

    const std::vector<uint8_t> archive =
        MCFastFileFixture::BuildFastFile({entry("ren\xe9", pilot), entry("ga\xebl", computers)});
    MCEditorTestFiles::WriteBytes(game.DataFolder().parent_path() / "accents.fst",
                                  std::string(archive.begin(), archive.end()));
    CHECK_EQ(withPilot("Ren\u00e9"), "");
    CHECK(withPilot("Ga\u00ebl").starts_with("first: \"Ga\u00ebl\" is a pilot of the computer's"));
}

/// <summary>
/// A solo mission without its text has what the player starts with, and what is for sale, in its save. It opens with them,
/// and a copy's save has the same.
/// </summary>
TEST_CASE("Mission force: a solo mission read back from its files has its force and its shop")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    MCTestGame::OpenFastFiles();
    std::map<std::string, std::string> files;

    {
        const MCEditorTestGame game("force-made");
        game.TakeStockMap(RaidMap);
        game.TakeUnitArchive();
        MapDocument document;
        Put(document, game, RaidMap, Raid);
        CHECK_EQ(Saved(document, game, RaidMap), "saved\n");
        files = MCEditorTestFiles::FilesIn(game.DataFolder());
        std::erase_if(files, [](const auto& file) { return file.first.ends_with(".mission.json"); });
    }

    const MCEditorTestGame game("force-read");
    game.TakeUnitArchive();

    for (const auto& [file, bytes] : files)
    {
        MCEditorTestFiles::WriteBytes(game.DataFolder() / file, bytes);
    }

    const auto packetsOf = [](std::string_view save)
    {
        const GameFiles there(EditorDataPath() + "\\");
        return savePacketsOf(readerOf(there), std::format("data\\savegame\\{}.sol", save));
    };

    MapDocument document;
    REQUIRE(document.openMissions() != nullptr);
    REQUIRE(document.openMission(RaidMap, false, RaidMap));
    REQUIRE(document.readBackNotes.has_value());
    const MCMissionSource read = missionOf(*document.map);
    CHECK_EQ(read.TechnologyBase, 1);
    REQUIRE_EQ(read.Force.Units.size(), 3);
    CHECK((read.Force.Units[0] == MCStartingUnit{.Type = "Mad Cat W", .Number = 2}));
    CHECK_EQ(read.Force.Units[1].Type, "Commando A");
    CHECK(read.Force.Units[1].Equipment.has_value());
    CHECK((read.Force.Units[2] == MCStartingUnit{.Type = "Harasser", .Number = 3}));
    CHECK((read.Force.Pilots == std::vector<std::string>{"HAWK", "SIREN"}));
    CHECK_EQ(read.Force.Parts.size(), 2);
    CHECK(!read.Shop.Start.has_value());
    // The Clans' shop has as many Harassers.
    CHECK((read.Shop.Units == std::vector<MCNamedCount>{{"Mad Cat A", 2}, {"Mad Cat W", MCShopCount::None}}));
    CHECK((read.Shop.Parts == std::vector<MCNamedCount>{{"Laser", 10}}));
    CHECK((read.Shop.Pilots == std::vector<MCNamedCount>{{"HAWK", MCShopCount::None}}));
    const auto told = [&document](std::string_view start)
    {
        return std::ranges::count_if(*document.readBackNotes,
                                     [start](const std::string& note) { return note.starts_with(start); });
    };

    CHECK_EQ(told("The player starts with"), 0);
    CHECK_EQ(told("The shop sells"), 0);
    REQUIRE(document.saveAll(game.MapPath("mycopy"), true));
    const std::vector<std::string> before = packetsOf(RaidMap);
    const std::vector<std::string> after = packetsOf("mycopy");
    REQUIRE_EQ(before.size(), 2);
    REQUIRE_EQ(after.size(), 2);
    // Its own profile, the Commando's, has another name in the copy.
    const MCFitText was(before[0]);
    const MCFitText is(after[0]);

    for (const auto& [block, entry] : std::vector<std::pair<std::string, std::string>>{{"Mech0", "Profile"},
                                                                                       {"Mech0", "NumAvailable"},
                                                                                       {"Mech1", "NumAvailable"},
                                                                                       {"Vehicle0", "Profile"},
                                                                                       {"Vehicle0", "NumAvailable"},
                                                                                       {"Warrior0", "Profile"},
                                                                                       {"Warrior1", "Profile"},
                                                                                       {"Componant0", "ComponantID"},
                                                                                       {"Componant0", "NumAvailable"},
                                                                                       {"Componant1", "ComponantID"},
                                                                                       {"Componant1", "NumAvailable"}})
    {
        CHECK_EQ(is.Value(block, entry).value_or("none"), was.Value(block, entry).value_or(""));
    }

    CHECK(is.Value("Mech1", "Profile").value_or("").starts_with(OwnLetter));
    CHECK_EQ(after[1], before[1]);

    // What the editor has no name for is told of in one note each: a stranger's pilots, and a unit of an older save.
    const std::string start = "FITini\r\n[Warriors]\r\nul NumWarriors = 2\r\n\r\n[Mechs]\r\nul NumMechs = 1\r\n\r\n"
                              "[AssMechs]\r\nul NumAssMechs = 1\r\n\r\n[Warrior0]\r\nst Profile = \"Ghost\"\r\n\r\n"
                              "[Warrior1]\r\nst Profile = \"PMW00074\"\r\n\r\n[Mech0]\r\nul PacketNum = 3\r\n\r\n"
                              "[Mech1]\r\nst Profile = \"PM207100\"\r\n\r\nFITend\r\n";
    const std::string shop =
        "FITini\r\n[Header]\r\nl NumMechs = 0\r\nl NumVehicles = 1\r\nl NumComponants = 0\r\n"
        "l NumWarriors = 2\r\n\r\n[Vehicle0]\r\nl NumAvailable = 4\r\nst Filename = \"PV20600\"\r\n\r\n"
        "[Warrior0]\r\nst Profile = \"PMW02000\"\r\n\r\n[Warrior1]\r\nst Profile = \"PMW02001\"\r\n\r\n"
        "FITend\r\n";
    MCEditorTestFiles::WriteBytes(MCEditorTestGame::Found(game.SavesFolder() / std::format("{}.sol", RaidMap)),
                                  MCEditorTestFiles::SaveOf({start, shop}));
    REQUIRE(document.openMission(RaidMap, false, RaidMap));
    const MCMissionSource strangers = missionOf(*document.map);
    CHECK((strangers.Force.Units == std::vector<MCStartingUnit>{{.Type = "Mad Cat A", .Number = 1}}));
    CHECK((strangers.Force.Pilots == std::vector<std::string>{"MANTIS"}));
    CHECK_EQ(strangers.Shop.Start.value_or(-1), static_cast<int32_t>(MCShopStart::Nothing));
    CHECK_EQ(strangers.Shop.Units.size(), 1);
    CHECK_EQ(told("The player starts with 2 things that your copy cannot have. The first is \"Ghost\"."), 1);
    CHECK_EQ(told("The shop sells 2 things that your copy cannot have. The first is \"PMW02000\"."), 1);
    CHECK_EQ(told("The shop gives"), 0);

    // The game takes the last of a save's packets for the shop, and offers only the pilots there who are for hire.
    const std::string hiring =
        "FITini\r\n[Header]\r\nl NumGifts = 2\r\nl NumMechs = 0\r\nl NumVehicles = 0\r\nl NumComponants = 0\r\n"
        "l NumWarriors = 3\r\n\r\n[Warrior0]\r\nst Profile = \"PMW00057\"\r\nl Status = 1\r\n\r\n"
        "[Warrior1]\r\nst Profile = \"PMW00074\"\r\nl Status = 0\r\n\r\n[Warrior2]\r\nst Profile = \"PMW02001\"\r\n"
        "l Status = -1\r\n\r\nFITend\r\n";
    MCEditorTestFiles::WriteBytes(MCEditorTestGame::Found(game.SavesFolder() / std::format("{}.sol", RaidMap)),
                                  MCEditorTestFiles::SaveOf({start, shop, "FITini\r\nFITend\r\n", hiring}));
    REQUIRE(document.openMission(RaidMap, false, RaidMap));
    const MCMissionSource last = missionOf(*document.map);
    CHECK_EQ(last.Shop.Units.size(), 0);
    CHECK((last.Shop.Pilots == std::vector<MCNamedCount>{{"MANTIS", 1}}));
    CHECK_EQ(told("The shop sells"), 0);
    CHECK_EQ(told("The shop gives the player 2 free things. Your copy does not have them."), 1);

    // The game has a second file of Siren, by whose name a copy has that one. A saved game's unit is a packet of the save,
    // the first of them number 0: the copy has its type.
    const std::string second =
        "FITini\r\n[Warriors]\r\nul NumWarriors = 2\r\n\r\n[Mechs]\r\nul NumMechs = 2\r\n\r\n"
        "[Vehicles]\r\nul NumVehicles = 2\r\n\r\n[Mech0]\r\nul PacketNum=1\r\n\r\n"
        "[Mech1]\r\nst Profile = \"PM108101\"\r\n\r\n"
        "[Warrior0]\r\nst Profile = \"PMW00086\"\r\n\r\n[Warrior1]\r\nst Profile = \"PMW00053\"\r\n\r\n"
        "[Vehicle0]\r\nul PacketNum=0\r\n\r\n[Vehicle1]\r\nul PacketNum=2\r\n\r\nFITend\r\n";
    // The game has a damaged Awesome in a file of its own: the copy has a standard one. The other two have a body that others
    // have too: the Light Transport, and the Commando's other two variants.
    const std::string commando = "FITini\r\n[General]\r\nst Name=\"COM-W\"\r\nl NameVariant=1\r\n"
                                 "ul Chassis=44\r\nFITend\r\n";
    const std::string armored = "FITini\r\n[Header]\r\nst FileType=\"GroundVehicleProfile\"\r\n[General]\r\n"
                                "st Name=\"Armored Car\"\r\nul Chassis=415\r\nFITend\r\n";
    const std::string selling = "FITini\r\n[Header]\r\nl NumMechs = 0\r\nl NumVehicles = 0\r\nl NumComponants = 0\r\n"
                                "l NumWarriors = 1\r\n\r\n[Warrior0]\r\nst Profile = \"pmw00102\"\r\n\r\nFITend\r\n";
    MCEditorTestFiles::WriteBytes(MCEditorTestGame::Found(game.SavesFolder() / std::format("{}.sol", RaidMap)),
                                  MCEditorTestFiles::SaveOf({second, armored, commando, selling}));
    REQUIRE(document.openMission(RaidMap, false, RaidMap));
    const MCMissionSource sirens = missionOf(*document.map);
    CHECK((sirens.Force.Units == std::vector<MCStartingUnit>{{.Type = "Commando W", .Number = 1},
                                                             {.Type = "Awesome A", .Number = 1},
                                                             {.Type = "Armored Car", .Number = 1}}));
    CHECK((sirens.Force.Pilots == std::vector<std::string>{"PMW00086", "SIREN"}));
    CHECK((sirens.Shop.Pilots == std::vector<MCNamedCount>{{"PMW00102", 1}}));
    CHECK_EQ(told("The player starts with 3 units that are not standard. The first is \"Mech0\"."), 1);
    // The second one's packet is the shop's.
    CHECK_EQ(told("The player starts with 1 thing that your copy cannot have. The first is \"Vehicle1\"."), 1);
    CHECK_EQ(told("The shop sells"), 0);
    MissionStock stock;
    const ShopEdit edit(stock, sirens.Shop, MCShopStart::InnerSphere);
    CHECK_EQ(std::ranges::count(edit.lines(), "PMW00102", &ShopEdit::Line::name), 1);
    REQUIRE(document.saveAll(game.MapPath("mysirens"), true));
    const std::vector<std::string> kept = packetsOf("mysirens");
    REQUIRE_EQ(kept.size(), 2);
    CHECK_EQ(MCFitText(kept[0]).Value("Warrior0", "Profile").value_or(""), "PMW00086");
    CHECK_EQ(MCFitText(kept[0]).Value("Warrior1", "Profile").value_or(""), "pmw00053");
    CHECK_EQ(MCFitText(kept[0]).Value("Vehicle0", "Profile").value_or(""), "PV22701");
    CHECK_EQ(MCFitText(kept[1]).Value("Warrior0", "Profile").value_or(""), "PMW00102");
}

TEST_CASE("Mission force: the box of a unit's equipment swaps its sensor, and says what's too heavy")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    MCTestGame::OpenFastFiles();
    const MCEditorTestGame game("equipment-box");
    game.TakeStockMap(RaidMap);
    game.TakeUnitArchive();
    MapDocument document;
    Put(document, game, RaidMap, Raid);
    MissionStock stock;

    EquipmentEdit madCat(stock, "Mad Cat A", std::nullopt);
    CHECK(madCat.isStock());
    CHECK(!madCat.equipment().has_value());
    CHECK_EQ(madCat.checked().Mistakes.size(), size_t{0});
    const std::vector<MCNamedCount> comesWith = madCat.has();
    const auto isOffered = [](const EquipmentEdit& unit, std::string_view part)
    { return std::ranges::contains(unit.offered(), part, &EquipmentEdit::Part::name); };
    CHECK(isOffered(madCat, "C Gauss Rifle"));
    // Only three 'Mechs have an ECM, and a vehicle can't have a 'Mech's parts.
    CHECK(!isOffered(madCat, "Guardian ECM"));
    CHECK(isOffered(EquipmentEdit(stock, "Raven A", std::nullopt), "Guardian ECM"));
    CHECK(!isOffered(madCat, "Vehicle Sensor"));
    CHECK(!isOffered(madCat, "Long Tom"));
    const EquipmentEdit harasser(stock, "Harasser", std::nullopt);
    CHECK(isOffered(harasser, "Vehicle Sensor"));
    CHECK(!isOffered(harasser, "C Sensor - Basic"));

    // Every type can have what it comes with.
    for (const ForceThing& thing : forceThings(stock))
    {
        if (thing.kind == ForceKind::Mech || thing.kind == ForceKind::Vehicle)
        {
            const EquipmentEdit unit(stock, thing.name, std::nullopt);
            const std::vector<MCEquipmentMistake>& mistakes = unit.checked().Mistakes;
            CHECK_EQ(thing.name + ": " + (mistakes.empty() ? "" : mistakes.front().What), thing.name + ": ");
        }
    }

    // Another sensor takes its place, and with none its own is said to be gone.
    madCat.add("C Sensor - Adv");
    REQUIRE(madCat.equipment().has_value());
    CHECK(std::ranges::contains(*madCat.equipment(), MCNamedCount{"C Sensor - Adv", 1}));
    CHECK(!std::ranges::contains(madCat.has(), "C Sensor - Basic", &MCNamedCount::Name));
    madCat.takeOff("C Sensor - Adv");
    REQUIRE(madCat.equipment().has_value());
    CHECK(std::ranges::contains(*madCat.equipment(), MCNamedCount{"C Sensor - Basic", 0}));
    madCat.add("C Sensor - Basic");
    CHECK(madCat.isStock());
    CHECK(!madCat.equipment().has_value());

    for (int32_t i = 0; i < 9; i++)
    {
        madCat.add("C ER PPC");
    }

    REQUIRE_EQ(madCat.checked().Mistakes.size(), size_t{1});
    CHECK(sentenceOf(madCat.checked().Mistakes[0].What).contains(" tons too heavy: it can carry "));
    CHECK(madCat.checked().FreeTons < 0.0);
    madCat.reset();
    CHECK(madCat.has() == comesWith);

    // What the text says stays as it's written until it's changed.
    const std::vector<MCNamedCount> written = {{"c er ppc", 1}};
    EquipmentEdit given(stock, "Mad Cat A", written);
    CHECK((given.has() == std::vector<MCNamedCount>{{"C ER PPC", 1}, {"C Sensor - Basic", 1}}));
    CHECK(given.equipment() == written);
    given.add("C ER PPC");
    CHECK((given.equipment() == std::vector<MCNamedCount>{{"C ER PPC", 2}}));

    // Two units get it in one step.
    EditorMap& map = *document.map;
    std::vector<MoverObject*> units;

    for (EditorObject* unit : map.movers)
    {
        if (unitTypeNameOf(static_cast<const MoverObject&>(*unit)) == "Mad Cat A")
        {
            units.push_back(static_cast<MoverObject*>(unit));
        }
    }

    REQUIRE_EQ(units.size(), size_t{3});
    CHECK_EQ(unitTypeNameOf(*units[0], 1), "Mad Cat W");
    const MCMissionSource before = missionOf(map);
    EquipmentAction action("Equipment", map, units);
    std::ranges::for_each(units, [&given](MoverObject* unit) { unit->equipment = given.equipment(); });
    const MCMissionSource after = missionOf(map);
    CHECK(after != before);
    CHECK(action.undo());
    CHECK(missionOf(map) == before);
    CHECK(action.redo());
    CHECK(missionOf(map) == after);

    // Another variant alone is a step of its own, before the equipment it had already is undone. A body that isn't its
    // type's stays with other equipment, not with another variant.
    constexpr int32_t VariantW = 1;
    constexpr int32_t Turkina = 878;
    MoverObject& changed = *units[0];
    changed.body = Turkina;
    const std::unique_ptr<EquipmentAction> bare = equipUnits("Bare", map, {&changed}, std::nullopt, changed, 0);
    REQUIRE(bare != nullptr);
    CHECK_EQ(changed.body, Turkina);
    CHECK(bare->undo());
    const std::unique_ptr<EquipmentAction> other = equipUnits("Other", map, {}, given.equipment(), changed, VariantW);
    REQUIRE(other != nullptr);
    CHECK_EQ(changed.body, 0);
    CHECK(other->undo());
    CHECK_EQ(changed.body, Turkina);
    changed.body = 0;
    CHECK(equipUnits("Variant", map, units, given.equipment(), changed, 0) == nullptr);
    const std::unique_ptr<EquipmentAction> step = equipUnits("Variant", map, {}, given.equipment(), changed, VariantW);
    REQUIRE(step != nullptr);
    CHECK_EQ(unitTypeNameOf(changed), "Mad Cat W");
    CHECK(changed.equipment == given.equipment());
    CHECK(step->undo());
    CHECK(missionOf(map) == after);
    CHECK(step->redo());
    CHECK_EQ(unitTypeNameOf(changed), "Mad Cat W");
}

TEST_CASE("Mission force: the box of the starting force keeps to a player's 50 units")
{
    const ForceThing madCat{.name = "Mad Cat A", .kind = ForceKind::Mech, .profile = {}};
    const ForceThing hawk{.name = "HAWK", .kind = ForceKind::Pilot, .profile = {}};
    const ForceThing laser{.name = "Laser", .kind = ForceKind::Part, .profile = {}};
    ForceEdit force({});
    CHECK_EQ(force.add(madCat), size_t{0});
    CHECK_EQ(force.add(madCat), size_t{0});
    CHECK_EQ(force.add(laser), size_t{1});
    CHECK_EQ(force.add(hawk), size_t{1});
    CHECK(!force.canAdd({.name = "Hawk", .kind = ForceKind::Pilot, .profile = {}}));
    CHECK_EQ(force.add(laser), size_t{2});
    CHECK_EQ(force.force().Parts[0].Count, 2);

    // One with its own equipment isn't one as it comes.
    force.setEquipment(0, std::vector<MCNamedCount>{{"C ER PPC", 1}});
    CHECK_EQ(force.add(madCat), size_t{1});
    CHECK_EQ(MCUnitsIn(force.force()), 3);
    CHECK_EQ(force.mistake(), "");
    force.setNumber(1, 60);
    CHECK_EQ(force.force().Units[1].Number, MCForceLimit::Owned);
    CHECK_EQ(force.mistake(), "It has 52 units, and a player may own 50.");
    CHECK_EQ(force.mostOf(2), 1);
    force.setNumber(3, 5000);
    CHECK_EQ(force.force().Parts[0].Count, MCForceLimit::Copies);
    force.remove(1);
    force.remove(1);
    CHECK_EQ(force.force().Pilots.size(), size_t{0});
    CHECK_EQ(force.lines().size(), size_t{2});
    CHECK_EQ(force.mistake(), "");
}

TEST_CASE("Mission force: the box of a building's salvage has parts alone, 255 of each at most")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    MCTestGame::OpenFastFiles();
    const MCEditorTestGame game("salvage-box");
    game.TakeUnitArchive();
    MissionStock stock;
    const std::vector<ForceThing> parts = partThings(stock);
    REQUIRE(!parts.empty());
    CHECK_EQ(parts.size(), stock.partNames().size());
    CHECK(std::ranges::all_of(parts, [](const ForceThing& part) { return part.kind == ForceKind::Part; }));
    ForceEdit salvage({.Units = {}, .Pilots = {}, .Parts = {{parts.front().name, MCMissionLimit::Salvage - 1}}},
                      MCMissionLimit::Salvage);
    CHECK_EQ(salvage.mostOf(0), MCMissionLimit::Salvage);
    CHECK_EQ(salvage.add(parts.front()), size_t{0});
    CHECK_EQ(salvage.add(parts.front()), size_t{0});
    CHECK_EQ(salvage.force().Parts.front().Count, MCMissionLimit::Salvage);
    salvage.setNumber(0, MCForceLimit::Copies);
    CHECK_EQ(salvage.force().Parts.front().Count, MCMissionLimit::Salvage);
    CHECK_EQ(salvage.mistake(), "");
}

TEST_CASE("Mission force: the box of the shop keeps only what differs from the shop it starts from")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    MCTestGame::OpenFastFiles();
    const MCEditorTestGame game("shop-box");
    game.TakeStockMap(RaidMap);
    game.TakeUnitArchive();
    MapDocument document;
    Put(document, game, RaidMap, Raid);
    auto& map = static_cast<SingleMap&>(*document.map);
    MissionStock stock;
    ShopEdit shop(stock, map.shop, MCShopStart::Clan);
    CHECK(shop.shop() == map.shop);
    const auto at = [&shop](std::string_view name)
    {
        const auto line = std::ranges::find(shop.lines(), name, &ShopEdit::Line::name);
        REQUIRE(line != shop.lines().end());
        return static_cast<size_t>(line - shop.lines().begin());
    };

    // Every thing 1998's two shops sell is in the list, once.
    for (const MCShopStart start : {MCShopStart::InnerSphere, MCShopStart::Clan})
    {
        const MCShopFile file = stock.shop(start);
        const ShopEdit whole(stock, {.Start = static_cast<int32_t>(start), .Units = {}, .Parts = {}, .Pilots = {}},
                             start);
        size_t sold = file.Pilots.size();
        const auto isSold = [](const auto& thing) { return thing.Count != MCShopCount::None; };
        sold += static_cast<size_t>(std::ranges::count_if(file.Vehicles, isSold));
        sold += static_cast<size_t>(std::ranges::count_if(file.Parts, isSold));

        for (const MCShopFile::MCMech& mech : file.Mechs)
        {
            sold += static_cast<size_t>(std::ranges::count_if(mech, isSold));
        }

        const auto listed = std::ranges::count_if(whole.lines(), [](const ShopEdit::Line& line)
                                                  { return line.starts != MCShopCount::None; });
        CHECK_EQ(static_cast<size_t>(listed), sold);
    }

    CHECK_EQ(shop.lines()[at("Mad Cat A")].forSale, 2);
    CHECK_EQ(shop.lines()[at("Harasser")].forSale, MCShopCount::NoLimit);
    CHECK_EQ(shop.lines()[at("HAWK")].forSale, MCShopCount::None);
    CHECK_EQ(shop.lines()[at("HAWK")].starts, 1);

    // Back to what the shop starts with, a line is gone from the mission; a new one is added.
    shop.setForSale(at("HAWK"), 1);
    CHECK_EQ(shop.shop().Pilots.size(), size_t{0});
    shop.setForSale(at("Mad Cat A"), 7);
    CHECK((shop.shop().Units[0] == MCNamedCount{"Mad Cat A", 7}));
    shop.setForSale(at("Machine Gun"), MCShopCount::NoLimit);
    CHECK(std::ranges::contains(shop.shop().Parts, MCNamedCount{"Machine Gun", MCShopCount::NoLimit}));

    // From nothing, only the lines are for sale; back at the technology base's it says none again.
    shop.setStart(MCShopStart::Nothing);
    CHECK_EQ(std::ranges::count_if(shop.lines(),
                                   [](const ShopEdit::Line& line) { return line.forSale != MCShopCount::None; }),
             ptrdiff_t{4});
    shop.setStart(MCShopStart::Clan);
    CHECK(!shop.shop().Start.has_value());

    // One step to undo.
    const MCMissionShop before = map.shop;
    SoloStartAction action("Shop", map);
    map.shop = shop.shop();
    CHECK(action.undo());
    CHECK(map.shop == before);
    CHECK(action.redo());
    CHECK(map.shop == shop.shop());
}
#endif
