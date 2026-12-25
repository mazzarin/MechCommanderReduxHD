// Port-only (Redux HD; the workspace's SPEC-mission-files.md): the files a save writes for a mission's own equipment,
// starting force and shop (MCEditor/MissionForce.h), on the map editor's core without its windows
// (src/mac/CMakeLists.txt's mc_editor). Built as EditorWriterTests.cpp is.
#ifndef _WIN32

#include "EditorTestGame.h"

#include "../../MCEditor/EditorMap.h"
#include "../../MCEditor/MapDelete.h"
#include "../../MCEditor/MapDocument.h"
#include "../../MCEditor/MissionFile.h"
#include "../../MCEditor/MissionForce.h"
#include "../../MCEditor/MissionRecordSet.h"
#include "../../MCEditor/MissionStock.h"
#include "../../MCEditor/MoverObject.h"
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
    std::ofstream(shopPath, std::ios::binary) << ours;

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

    CHECK_EQ(mistakesWith("\"Mad Cat W\", \"number\"", "\"Mad Cat\", \"number\""),
             "9: force: there is no \"Mad Cat\": a 'Mech's has its variant, \"Mad Cat A\", \"Mad Cat W\" or \"Mad Cat "
             "J\"\n");
    CHECK_EQ(mistakesWith("\"Machine Gun\": 2", "\"Machine Gum\": 2"),
             "10: force, Commando A: there is no weapon or sensor \"Machine Gum\"; did you mean \"Machine Gun\"?\n");
    CHECK_EQ(mistakesWith("[\"Hawk\"", "[\"Hawx\""), "13: force: there is no pilot \"Hawx\"; did you mean \"HAWK\"?\n");
    CHECK_EQ(mistakesWith("[\"Hawk\"", "[\"siren\""), "13: force: \"Siren\" is given twice\n");
    CHECK_EQ(mistakesWith("\"Laser\": 4", "\"Lasers\": 4"),
             "14: force: there is no weapon or sensor \"Lasers\"; did you mean \"Laser\"?\n");
    CHECK_EQ(mistakesWith("\"Harasser\": \"no limit\"", "\"Harrasser\": \"no limit\""),
             "17: shop: there is no \"Harrasser\"; did you mean \"Harasser\"?\n");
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
#endif
