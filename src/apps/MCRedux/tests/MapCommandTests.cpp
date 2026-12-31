// Port-only (Redux HD; the workspace's SPEC-mission-files.md, "The command"): the map command (MCEditor/MapCommand.h), run
// as the game's --map runs it, on the map editor's core without its windows. Built as MissionFileTests.cpp is.
#ifndef _WIN32

#include "EditorTestFiles.h"
#include "EditorTestGame.h"
#include "MCScratchFolder.h"

#include "../MCConsole.h"
#include "../../MCEditor/DaoDatabase.h"
#include "../../MCEditor/EditorGuide.h"
#include "../../MCEditor/MapCommand.h"
#include "../../MCEditor/MapDelete.h"
#include "../../MCEditor/MapDocument.h"
#include "../../MCEditor/MapEditList.h"
#include "../../MCEditor/MapPack.h"
#include "../../MCEditor/MissionFile.h"
#include "../../MCEditor/MissionRecordSet.h"
#include "../../MCEditor/OwnScript.h"
#include "../../MCEditor/PictureFont.h"
#include "../../MCEditor/SaveBackup.h"

#include "logistics/MCAddedMaps.h"
#include "logistics/MCMapPackage.h"
#include "logistics/MCMatchMaps.h"
#include "main/MCGameContext.h"
#include "main/MCGamePaths.h"
#include "update/MCUpdateLock.h"

#include <array>
#include <cerrno>
#include <chrono>
#include <cstdio>
#include <filesystem>
#include <format>
#include <fstream>
#include <map>
#include <memory>
#include <ranges>
#include <sstream>
#include <string>
#include <sys/wait.h>
#include <thread>
#include <unistd.h>
#include <vector>

namespace
{
    using namespace MCEditorTestFiles;

    constexpr int Done = 0;
    constexpr int HasMistakes = 1;
    constexpr int NotRun = 2;

    /// <summary>The first event of a trial that says <paramref name="what"/>, or an empty one.</summary>
    const nlohmann::json& EventOf(const nlohmann::json& trial, std::string_view what)
    {
        static const nlohmann::json None = nlohmann::json::object({{"at", 0.0}});
        const auto found = std::ranges::find_if(trial["events"], [what](const nlohmann::json& event)
                                                { return event.contains("what") && event["what"] == what; });
        return found == trial["events"].end() ? None : *found;
    }

    /// <summary>The unit named <paramref name="name"/> as a trial ended.</summary>
    const nlohmann::json& UnitOf(const nlohmann::json& trial, std::string_view name)
    {
        const auto found = std::ranges::find_if(trial["units"], [name](const nlohmann::json& unit)
                                                { return unit.contains("name") && unit["name"] == name; });
        REQUIRE(found != trial["units"].end());
        return *found;
    }

    /// <summary>When a trial says <paramref name="what"/> of the unit or thing <paramref name="who"/>, by a key of its line.</summary>
    std::vector<double> TimesOf(const nlohmann::json& trial, std::string_view what, std::string_view key,
                                const nlohmann::json& who)
    {
        std::vector<double> times;

        for (const nlohmann::json& event : trial["events"])
        {
            if (event.value("what", "") == what && event.contains(key) && event[key] == who)
            {
                times.push_back(event["at"].get<double>());
            }
        }

        return times;
    }

    /// <summary>A map of the game's own, in its archive, and the one the tests make.</summary>
    constexpr std::string_view StockMap = "achilles";
    constexpr std::string_view OwnMap = "yard";

    /// <summary>What a command said, and its exit code.</summary>
    struct Ran
    {
        int Code = NotRun;
        std::string Text;

        nlohmann::json Json() const
        {
            nlohmann::json json = nlohmann::json::parse(Text, nullptr, false);
            REQUIRE(json.is_object());
            return json;
        }
    };

    Ran Run(const std::vector<std::string>& arguments)
    {
        std::ostringstream out;
        const int code = runMapCommand(arguments, out);
        return {.Code = code, .Text = out.str()};
    }

    bool Has(std::string_view text, std::string_view part)
    {
        return text.find(part) != std::string_view::npos;
    }

    /// <summary>This process's command line after its program, a space between each word, as ps says it.</summary>
    std::string OwnWords()
    {
        constexpr size_t PieceBytes = 4096;
        const std::string command = std::format("ps -ww -o args= -p {}", getpid());
        const std::unique_ptr<FILE, int (*)(FILE*)> ps(popen(command.c_str(), "r"), &pclose);
        REQUIRE(ps != nullptr);
        std::string said;
        std::array<char, PieceBytes> piece{};

        while (std::fgets(piece.data(), static_cast<int>(piece.size()), ps.get()) != nullptr)
        {
            said += piece.data();
        }

        REQUIRE(said.starts_with(MCTest::Program()));
        said.erase(said.find_last_not_of(" \n") + 1);
        said.erase(0, std::min(said.size(), MCTest::Program().size() + 1));
        return said;
    }

    /// <summary>Runs edit on the map the tests make, with <paramref name="list"/> in a file.</summary>
    Ran Edit(const MCEditorTestGame& game, std::string_view list, bool json = false)
    {
        const std::filesystem::path file = game.DataFolder() / "list.json";
        WriteBytes(file, list);
        std::vector<std::string> arguments = {"edit", std::string(OwnMap), file.string()};

        if (json)
        {
            arguments.emplace_back("--json");
        }

        return Run(arguments);
    }

    /// <summary>
    /// The map maker's own script, which marks the mission's building <paramref name="name"/> as captured, by the number
    /// show gives it, between two times of the mission's.
    /// </summary>
    void WriteCapture(const MCEditorTestGame& game, std::string_view map, std::string_view name, double after,
                      double before)
    {
        const nlohmann::json shown = Run({"show", std::string(map), "--json"}).Json();
        const auto building = std::ranges::find_if(shown["buildings"], [name](const nlohmann::json& one)
                                                   { return one.value("name", "") == name; });
        REQUIRE(building != shown["buildings"].end());
        WriteBytes(
            game.DataFolder() / "Missions" / std::format("{}_OWN.abi", map),
            std::format("function OwnPass;\n\n    code\n\n        if ((gametime > {:.1f}) AND (gametime < {:.1f})) "
                        "then\n            setCaptured({});\n        endif;\n\nendfunction;\n",
                        after, before, (*building)["number"].get<int32_t>()));
    }

    /// <summary>A walled yard with a gate, its control, two hangars, a road to it and trees beside it.</summary>
    constexpr std::string_view YardList = R"(// The yard
[
  { "flatten": [120, 180, 179, 230] },
  { "remove": "Trees", "area": [90, 180, 200, 230] },
  { "paint": "concrete", "area": [126, 186, 173, 224] },
  { "lay": "Heavy Wall", "path": [[126, 186], [173, 186], [173, 224], [126, 224], [126, 186]] },
  { "place": "Gate", "at": [148, 187] },
  { "place": "Gate Control", "at": [140, 194] },
  { "place": "hangar", "at": [135, 205] },
  { "place": "Hangar", "at": [150, 205] },
  { "place": "Air Control Tower", "at": [164, 212] },
  { "lay": "Paved Road", "path": [[148, 180], [148, 150], [120, 150]] },
  { "trees": "Spray Trees", "area": [96, 190, 110, 204] },
  { "trees": "Forest", "area": [186, 190, 200, 204] },
  { "raise": 3, "area": [60, 200, 71, 211] },
  { "paint": "Water", "area": [180, 100, 197, 120] },
  { "lay": "Bridge", "path": [[177, 110], [200, 110]] }
])";

    constexpr std::string_view YardMission = R"({
  "format": 1,
  "kind": "match",
  "title": "The Yard",
  // The garrison holds the tower
  "third side": { "name": "Garrison", "fights": "both teams" },
  "drop zones": {
    "team 1": [[150, 60], [160, 60], [170, 60]],
    "team 2": [[150, 300], [160, 300], [170, 300]]
  },
  "buildings": {
    "tower": { "type": "Air Control Tower", "at": [164, 212] },
    "gate house": { "type": "Gate Control", "at": [140, 194], "side": "third side", "controls": ["north gate"] },
    "north gate": { "type": "Gate", "at": [148, 187] }
  },
  "units": {
    "guard": { "type": "Mad Cat A", "at": [150, 176], "side": "third side",
               "orders": { "do": "destroy structure", "wall": [127, 199] } }
  },
  "objectives": {
    "team 1": [{ "do": "capture buildings", "targets": ["tower"], "description": "Capture the tower" }],
    "team 2": [{ "do": "destroy all enemies", "description": "Destroy all enemies" }]
  }
}
)";
}

TEST_CASE("Map editor: the pages Help opens are parts of the guide")
{
    constexpr std::string_view GuideName = "EDITOR.md";
    std::filesystem::path path = std::filesystem::path(__FILE__).parent_path() / "../../../.." / GuideName;

    // A build may have the source's path from the checkout alone (-ffile-prefix-map), so good only when run there: the
    // program is in the checkout too, some folders down.
    for (std::filesystem::path folder = std::filesystem::absolute(MCTest::Program());
         !std::filesystem::exists(path) && folder.has_relative_path(); folder = folder.parent_path())
    {
        path = folder.parent_path() / GuideName;
    }

    std::ifstream guide(path);
    REQUIRE(guide.is_open());
    std::map<std::string, int> headings;

    for (std::string line; std::getline(guide, line);)
    {
        if (const size_t start = line.find_first_not_of('#'); line.starts_with("##") && start != std::string::npos)
        {
            headings[line.substr(start + 1)]++;
        }
    }

    for (const GuideTopic topic : {GuideTopic::Terrain, GuideTopic::Roads, GuideTopic::Buildings, GuideTopic::Units,
                                   GuideTopic::DropZones, GuideTopic::Select, GuideTopic::Ground})
    {
        // Once: the page numbers a second heading of the same words.
        CHECK_EQ(headings[std::string(guideHeading(topic))], 1);
    }

    CHECK(guideAddress(GuideTopic::All).ends_with("/EDITOR.md"));
    CHECK(guideAddress(GuideTopic::Roads).ends_with("/EDITOR.md#roads-and-walls"));
}

TEST_CASE("Map command: what it can't run is said, and its exit code is 2")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    const MCEditorTestGame game("map-command-refusals");
    game.TakeMapArchive();
    const auto refused = [](const std::vector<std::string>& arguments)
    {
        const Ran ran = Run(arguments);
        CHECK_EQ(ran.Code, NotRun);
        return ran.Text;
    };

    CHECK(Has(refused({}), "Say what to do with the map."));
    CHECK(Has(refused({"chek", "yard"}), "\"chek\" isn't something --map does; did you mean check?\n"));
    CHECK_EQ(refused({"check"}), "check needs a map's name.\n");
    CHECK_EQ(refused({"add"}), "add needs a map's package: a .mcgmap or .dpk file.\n");
    CHECK_EQ(refused({"list", "yard"}), "list doesn't take \"yard\".\n");
    CHECK_EQ(refused({"remove", "yard"}), "No map called yard is added.\n");
    CHECK_EQ(refused({"check", "a", "b"}), "check doesn't take \"b\" as well. A name with a space goes in quotes.\n");
    CHECK_EQ(refused({"edit", "yard"}), "edit needs a list of changes: a file, or - for the standard input.\n");
    CHECK_EQ(refused({"picture", "yard", "--att", "3,3"}), "picture has no option --att; did you mean --at?\n");
    CHECK_EQ(refused({"picture", "yard", "--at"}), "--at needs a value after it.\n");
    CHECK_EQ(refused({"picture", "yard", "--at", "99999999999,3"}),
             "--at's column must be a whole number from 0 to 719, not \"99999999999\".\n");
    CHECK_EQ(refused({"picture", "yard", "--out", "yard.elv"}), "--out must be a .png file, not yard.elv.\n");
    CHECK_EQ(refused({"check", "achiles"}), "There is no map called achiles; did you mean achilles?\n");
    CHECK_EQ(refused({"check", "../achilles"}), "There is no map called ../achilles; did you mean achilles?\n");
    CHECK_EQ(refused({"check", "x' or '1'='1"}), "There is no map called x' or '1'='1.\n");
    CHECK_EQ(refused({"show", "achilles", "--at", "400,3"}), "[400, 3] isn't on the map: it goes to [356, 356].\n");
    CHECK_EQ(refused({"show", "achilles", "--size", "30"}), "--size needs --at with it.\n");
    CHECK_EQ(refused({"build", "achilles"}),
             "achilles is a map of the game's own, which stays as it is. Make a copy to change: --map new NAME --from "
             "achilles\n");
    CHECK_EQ(refused({"new", "../yard"}), "A map's name is 1 to 16 letters, digits and underscores, and starts with a "
                                          "letter: \"../yard\" isn't one.\n");
    CHECK_EQ(refused({"new", "farmyard_for_four"}),
             "A map's name is 1 to 16 letters, digits and underscores, and starts with a "
             "letter: \"farmyard_for_four\" isn't one.\n");
    CHECK_EQ(refused({"new", "Achilles"}), "Achilles is a map of the game's own. Choose another name.\n");
    // The game writes every mission's start by this name.
    CHECK_EQ(refused({"new", "Bridge"}), "Bridge is a map of the game's own. Choose another name.\n");
    CHECK_EQ(refused({"new", "campaignyard"}), "A map's name cannot start with \"campaign\". Choose another name.\n");
    CHECK_EQ(refused({"new", "yard", "--size", "130"}), "--size must be 120, 180 or 240 tiles, not 130.\n");
    CHECK_EQ(refused({"new", "yard", "--ground", "gras"}),
             "--ground must be grass, dirt, sand or ash, not \"gras\"; did you mean grass?\n");
    CHECK_EQ(refused({"new", "yard", "--water", "60", "--forest", "60"}),
             "--water with --forest, and --water with --hills, can't be more than 100.\n");
    CHECK_EQ(refused({"new", "yard", "--from", "achilles", "--water", "10"}),
             "--from copies a map as it is: it takes no --size, --ground, --water, --forest or --hills.\n");
    CHECK(std::filesystem::is_empty(game.TerrainFolder()));

    // In JSON, the one document is the reason.
    CHECK_EQ(Run({"check", "nosuch", "--json"}).Json()["error"], "There is no map called nosuch.");

    // An option isn't the value of the one before it: --json still has its document.
    CHECK_EQ(refused({"picture", "yard", "--at", "--size", "30"}), "--at needs a value after it.\n");
    CHECK_EQ(Run({"pack", "yard", "--author", "--json"}).Json()["error"], "--author needs a value after it.");
    constexpr std::array<std::string_view, 5> noFolder = {"--map", "check", "yard", "--data", "--json"};
    const MapCommandLine line = mapCommandLineOf(noFolder);
    CHECK(line.folder.empty());
    CHECK_EQ(Run(line.arguments).Json()["error"], "--data needs a value after it.");
    CHECK_EQ(refused(mapCommandLineOf(std::span(noFolder).first(4)).arguments), "--data needs a value after it.\n");

    setMapCommandFolder(game.DataFolder());
    CHECK(Has(refused({"check", "achilles"}), "isn't a MechCommander folder: it has no SYSTEM.CFG."));
}

TEST_CASE("Map command: a map of the game's own is checked, shown and drawn, and stays as it is")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    const MCEditorTestGame game("map-command-stock");
    game.TakeMapArchive();
    const std::string name(StockMap);
    const Ran checked = Run({"check", name});
    CHECK_EQ(checked.Code, Done);
    CHECK_EQ(checked.Text, "achilles: nothing wrong.\n");

    const nlohmann::json shown = Run({"show", "ACHILLES", "--json"}).Json();
    CHECK_EQ(shown["map"], name);
    CHECK_EQ(shown["own"], false);
    CHECK(shown["kind"].is_null());
    CHECK_EQ(shown["tile set"], "Cermak");
    CHECK_EQ(shown["tiles"], 120);
    CHECK_EQ(shown["cells"], 357);
    CHECK_EQ(shown["others"]["Command Station"], nlohmann::json::parse("[[184, 115]]"));
    CHECK_EQ(shown["laid"]["Heavy Wall"], 197);
    // The game's ground is the map's middle, a square on its corner: the rest is off limits.
    CHECK_EQ(shown["off limits"], 72183);
    CHECK_EQ(Run({"show", name, "--at", "5,5", "--size", "6", "--json"}).Json()["off limits"], 36);

    // An area, with its ground: a wall's corner and the road through its gate.
    const Ran area = Run({"show", name, "--at", "142,106", "--size", "12"});
    CHECK_EQ(area.Code, Done);
    CHECK(Has(area.Text, "Shown: cells [136, 100] to [147, 111]."));
    CHECK(Has(area.Text, "C Concrete, P Road, H Heavy Wall"));
    CHECK(Has(area.Text, "   102  H  H  H  C  C \n"));
    CHECK(Has(area.Text, "1 Large Gate: [142, 106]"));

    const nlohmann::json types = Run({"show", name, "--types", "--json"}).Json();
    CHECK(std::ranges::contains(types["paint"], "Rough Sand"));
    CHECK(std::ranges::contains(types["lay"], "Bridge 2"));
    CHECK(std::ranges::contains(types["place"]["Military Buildings II"], "Hangar"));

    const std::filesystem::path file = game.DataFolder() / "achilles.png";
    const nlohmann::json drawn = Run({"picture", name, "--out", file.string(), "--json"}).Json();
    const std::string png = Bytes(file);
    constexpr size_t LargestPicture = 2 * 1024 * 1024;
    CHECK(png.starts_with("\x89PNG\r\n"));
    CHECK(png.size() < LargestPicture);
    CHECK_EQ(drawn["pixels a cell"], 4);
    CHECK_EQ(drawn["area"], nlohmann::json::parse("[0, 0, 356, 356]"));

    // An area at the map's edge is cut to the map, and drawn as large.
    CHECK_EQ(Run({"picture", name, "--at", "0,356", "--size", "20", "--out", file.string(), "--json"}).Json()["area"],
             nlohmann::json::parse("[0, 346, 9, 356]"));
    CHECK(std::filesystem::is_empty(game.TerrainFolder()));
}

/// <summary>
/// The four places of a campaign's map where a dirt road ends at a paved one, which the editor's list of tiles has no kinds
/// for: show tells of them, and to remove everything takes them too.
/// </summary>
TEST_CASE("Map command: a dirt road's end at a paved one is shown, and goes with everything there")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    constexpr std::string_view Campaign = "m0102";
    constexpr std::string_view RoadEnd = "Dirt Road End";
    const MCEditorTestGame game("map-command-road-end");
    game.TakeStockMap(Campaign);
    const Ran made = Run({"new", std::string(OwnMap), "--from", std::string(Campaign)});
    REQUIRE_EQ(made.Text.substr(0, OwnMap.size()), OwnMap);
    REQUIRE_EQ(made.Code, Done);

    // The tiles with it, by their first cells.
    const auto ends = [RoadEnd]
    {
        std::vector<nlohmann::json> found;
        const nlohmann::json shown =
            Run({"show", std::string(OwnMap), "--at", "178,178", "--size", "357", "--json"}).Json();
        std::ranges::copy_if(shown["ground"], std::back_inserter(found),
                             [RoadEnd](const nlohmann::json& tile) { return tile.value("laid", "") == RoadEnd; });
        return found;
    };

    const std::vector<nlohmann::json> before = ends();
    REQUIRE_EQ(before.size(), size_t{4});
    CHECK_EQ(Run({"show", std::string(OwnMap), "--json"}).Json()["laid"][RoadEnd], 4);
    const auto col = before.front()["at"][0].get<int32_t>();
    const auto row = before.front()["at"][1].get<int32_t>();
    const Ran area = Run({"show", std::string(OwnMap), "--at", std::format("{},{}", col, row), "--size", "9"});
    CHECK(Has(area.Text, "E Dirt Road End"));
    CHECK(Has(area.Text, "Dirt Road End 1"));

    // The tile alone, and its neighbours with their roads.
    const nlohmann::json tiles = {col - 3, row - 3, col + 5, row + 5};
    const nlohmann::json list = nlohmann::json::array({{{"remove", "Everything"}, {"area", tiles}}});
    const Ran removed = Edit(game, list.dump());
    CHECK_EQ(removed.Code, Done);
    CHECK_EQ(ends().size(), size_t{3});
    const nlohmann::json left =
        Run({"show", std::string(OwnMap), "--at", std::format("{},{}", col + 1, row + 1), "--size", "9", "--json"})
            .Json();
    CHECK(left["laid"].empty());
}

/// <summary>Four units start at a drop zone, of which only the first is at its place.</summary>
TEST_CASE("Map command: check tells of the drop zones that put any of their units where none can go")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    const MCEditorTestGame game("map-command-zones");
    REQUIRE_EQ(Run({"new", std::string(OwnMap), "--solo"}).Code, Done);
    // One tile of wall, which the second zone's square goes over when it goes north.
    REQUIRE_EQ(Edit(game, R"([{ "lay": "Heavy Wall", "area": [177, 177, 179, 179] }])").Code, Done);
    const auto warnings = [&game](std::string_view edgeSquare, std::string_view wallSquare)
    {
        WriteBytes(game.TextPath(OwnMap), std::format(R"({{
  "format": 1,
  "kind": "solo",
  "title": "Zones",
  "drop zones": [{{ "at": [33, 179], "square": "{}" }}, {{ "at": [180, 180], "square": "{}" }}],
  "units": {{ "guard": {{ "type": "Mad Cat A", "at": [200, 200], "side": "enemy" }} }},
  "objectives": [{{ "do": "destroy all enemies" }}]
}}
)",
                                                      edgeSquare, wallSquare));
        std::string found;

        for (const std::string_view line :
             std::views::split(std::string_view(Run({"check", std::string(OwnMap)}).Text), '\n') |
                 std::views::transform([](auto&& part) { return std::string_view(part); }))
        {
            found += line.contains("drop zone") ? std::format("{}\n", line) : "";
        }

        return found;
    };

    CHECK_EQ(warnings("south", "south"), "");
    CHECK_EQ(warnings("north", "south"), "  (warning) Move the drop zone at [33, 179], or change the direction of its "
                                         "square. Some of its units start where units cannot go.\n");
    CHECK_EQ(warnings("south", "north"), "  (warning) Move the drop zone at [180, 180], or change the direction of its "
                                         "square. Some of its units start where units cannot go.\n");
    CHECK_EQ(
        warnings("north", "north"),
        "  (warning) Move these drop zones, or change the direction of their squares: [33, 179] and [180, 180]. Some "
        "of their units start where units cannot go.\n");

    // One of a finished mission's: where its first unit is, and the others.
    WriteBytes(game.TextPath(OwnMap), R"({
  "format": 1,
  "kind": "solo",
  "title": "Zones",
  "drop zones": [
    { "at": [33, 179] },
    { "at": [180, 180], "units": 2, "shift x": 17, "shift y": -3, "others": [[0, -200], [0, -400], [0, -600]] }
  ],
  "units": { "guard": { "type": "Mad Cat A", "at": [200, 200], "side": "enemy" } },
  "objectives": [{ "do": "destroy all enemies" }]
}
)");
    const Ran shown = Run({"show", std::string(OwnMap)});
    CHECK(shown.Text.contains("[33, 179] [180, 180] ("));
    CHECK(shown.Text.contains(" (up to 2 units) (the first 17, -3 from there) (the others [0, -200], [0, -400], "
                              "[0, -600] from the first)\n"));
    const nlohmann::json zones = Run({"show", std::string(OwnMap), "--json"}).Json()["drop zones"];
    REQUIRE_EQ(zones.size(), size_t{1});
    const nlohmann::json& second = zones.front()[1];
    CHECK_EQ(second["shift x"], 17);
    CHECK_EQ(second["shift y"], -3);
    CHECK_EQ(second["others"][2], nlohmann::json({0, -600}));
}

/// <summary>The text of a mission that has none is without the orders that a build wrote as a script: that is kept.</summary>
TEST_CASE("Map command: read keeps a script of orders that it can't read")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    const MCEditorTestGame game("map-command-orders");
    game.TakeUnitArchive();
    REQUIRE_EQ(Run({"new", std::string(OwnMap), "--solo"}).Code, Done);
    WriteBytes(game.TextPath(OwnMap), R"({
  "format": 1,
  "kind": "solo",
  "title": "Hunters",
  "drop zones": [[33, 179]],
  "units": {
    "prey": { "type": "Bulldog", "at": [180, 180], "side": "allied" },
    "hunter": {
      "type": "Mad Cat A", "at": [200, 200], "side": "enemy", "orders": { "do": "destroy unit", "target": "prey" }
    }
  },
  "objectives": [{ "do": "destroy all enemies" }]
}
)");
    REQUIRE_EQ(Run({"build", std::string(OwnMap)}).Code, Done);
    const std::filesystem::path script =
        game.DataFolder() / "Missions" / "Warriors" / (std::string(OwnMap) + "Orders.abl");
    const std::string orders = Bytes(script);
    REQUIRE(!orders.empty());
    REQUIRE(std::filesystem::remove(game.TextPath(OwnMap)));
    const Ran read = Run({"read", std::string(OwnMap)});
    CHECK_EQ(read.Code, Done);
    CHECK(read.Text.contains("Orders.abl.bak\n"));
    REQUIRE_EQ(Run({"build", std::string(OwnMap)}).Code, Done);
    CHECK(Bytes(script).empty());
    CHECK(Bytes(script.string() + ".bak") == orders);
}

/// <summary>A unit on a closed cell walks off it in the game when an open one shares a side with it.</summary>
TEST_CASE("Map command: check tells of the units that can't move, not of those that walk off closed ground")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    const MCEditorTestGame game("map-command-stuck");
    REQUIRE_EQ(Run({"new", std::string(OwnMap), "--solo"}).Code, Done);
    // Three tiles of wall, round the open one from [180, 180].
    REQUIRE_EQ(Edit(game, R"([{ "lay": "Heavy Wall", "area": [177, 177, 182, 179] },
                              { "lay": "Heavy Wall", "area": [177, 180, 179, 182] }])")
                   .Code,
               Done);
    const auto place = [&game](std::string_view units)
    {
        WriteBytes(game.TextPath(OwnMap), std::format(R"({{
  "format": 1,
  "kind": "solo",
  "title": "Stuck",
  "drop zones": [{{ "at": [200, 220] }}],
  "units": {{ {} }},
  "objectives": [{{ "do": "destroy all enemies" }}]
}}
)",
                                                      units));
    };

    const auto unitAt = [](std::string_view name, int32_t col, int32_t row)
    { return std::format(R"("{}": {{ "type": "Mad Cat A", "at": [{}, {}], "side": "enemy" }})", name, col, row); };
    const auto warnings = [&](int32_t col, int32_t row)
    {
        place(unitAt("guard", col, row));
        const std::string said = Run({"check", std::string(OwnMap)}).Text;
        const size_t at = said.find("A Mad Cat is where it can't move.");
        return at == std::string::npos ? std::string() : said.substr(at, said.find('\n', at) - at);
    };

    // Beside open ground, inside the wall, and with open ground at a corner alone.
    CHECK_EQ(warnings(177, 177), "");
    CHECK_EQ(warnings(178, 178), "A Mad Cat is where it can't move. \"guard\" [178, 178]");
    CHECK_EQ(warnings(179, 179), "A Mad Cat is where it can't move. \"guard\" [179, 179]");
    CHECK_EQ(warnings(180, 180), "");

    // A save says it once, by the cells the status bar shows.
    const auto saved = [&](const std::string& units)
    {
        place(units);
        const Ran built = Run({"build", std::string(OwnMap)});
        REQUIRE_EQ(std::format("{}: {}", built.Code, built.Code == Done ? "" : built.Text), "0: ");
        const size_t at = built.Text.find("The map is saved.");
        return at == std::string::npos ? std::string() : built.Text.substr(at);
    };

    CHECK_EQ(saved(unitAt("guard", 177, 177)), "");
    CHECK_EQ(saved(unitAt("guard", 178, 178)),
             "The map is saved. The Mad Cat at cell 178, 178 cannot move in the game. Move it to ground that units can "
             "enter.\n");
    CHECK_EQ(saved(unitAt("guard", 178, 178) + ", " + unitAt("other", 179, 179)),
             "The map is saved. These units cannot move in the game. Move them to ground that units can enter.\n\n"
             "Mad Cat at cell 178, 178\nMad Cat at cell 179, 179\n");
}

TEST_CASE("Map command: a new map, changed, given a mission and built, is the map its files say")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    const MCEditorTestGame game("map-command-yard");
    const std::string name(OwnMap);
    const Ran made = Run({"new", name, "--water", "5", "--forest", "10", "--hills", "20"});
    CHECK_EQ(made.Code, Done);
    CHECK(Has(made.Text, "yard: a match map of 120 tiles, 357 cells a side.\n"));
    CHECK(std::filesystem::exists(game.TextPath(name)));
    CHECK_EQ(Run({"new", name}).Text,
             "There is a map called yard already: --map edit yard changes it. A new map needs another name.\n");

    // Its mission is empty yet: that stops a build, not a change.
    const Ran empty = Run({"build", name});
    CHECK_EQ(empty.Code, HasMistakes);
    CHECK(Has(empty.Text, "Each team needs 3 drop zones: Team 1 has 0 and Team 2 has 0.\nNothing was written.\n"));

    const Ran changed = Edit(game, YardList);
    CHECK_EQ(changed.Code, Done);
    CHECK(Has(changed.Text, "\n4. lay: 54 tiles of Heavy Wall\n"));
    CHECK(Has(changed.Text, "\n7. place: Hangar [135, 205]\n"));
    CHECK(Has(changed.Text, "\n13. raise: the ground is "));
    CHECK(Has(changed.Text, "The mission's own files wait for it to be finished: build writes them.\n"));

    // A mistake in the text is named by its line, and nothing is written.
    std::string mistaken(YardMission);
    mistaken.replace(mistaken.find("[164, 212]"), std::string_view("[164, 212]").size(), "[164, 213]");
    WriteBytes(game.TextPath(name), mistaken);
    const nlohmann::json wrong = Run({"check", name, "--json"}).Json();
    CHECK_EQ(wrong["stops a save"], true);
    CHECK_EQ(wrong["problems"][0]["line"], 12);
    CHECK(Has(wrong["problems"][0]["what"].get<std::string>(), "the nearest is at [164, 212]"));
    CHECK_EQ(Run({"build", name}).Code, HasMistakes);
    CHECK_EQ(Run({"new", "copied", "--from", name}).Text,
             "yard.mission.json has 1 mistake, so its mission can't be copied: check yard lists them.\n");
    CHECK(!std::filesystem::exists(game.SavesFolder() / "yard.mpk"));

    // A warning is said, and the mission is built.
    constexpr std::string_view Last = "\"description\": \"Destroy all enemies\"";
    std::string warned(YardMission);
    warned.replace(warned.find(Last), Last.size(), std::format("{}, \"primary\": false", Last));
    WriteBytes(game.TextPath(name), warned);

    for (const std::string_view command : {"check", "build"})
    {
        const Ran ran = Run({std::string(command), name});
        CHECK_EQ(ran.Code, Done);
        CHECK(Has(ran.Text, "  (warning) Team 2 has no primary objective, so it wins whatever happens.\n"));
    }

    WriteBytes(game.TextPath(name), YardMission);
    const Ran built = Run({"build", name});
    CHECK_EQ(built.Code, Done);
    CHECK(Has(built.Text, "  Data/SaveGame/yard.mpk\n"));
    CHECK(Has(built.Text, "  Data/Terrain/yard.elv\n"));
    // Nothing the editor asks or says passes unseen: with the text it's opened by, it has nothing to.
    CHECK(!Has(built.Text, "The editor said"));
    CHECK_EQ(Bytes(game.TextPath(name)), YardMission);

    // The files alone: the mission comes back out of the editor's database.
    std::filesystem::rename(game.TextPath(name), game.DataFolder() / "kept.json");
    {
        MapDocument document;
        REQUIRE(document.openMissions() != nullptr);
        REQUIRE(document.openMission(CString(name.c_str()), true));
        const MCMissionSource mission = missionOf(*document.map);
        CHECK_EQ(mission.Title, "The Yard");
        REQUIRE(mission.FindBuilding("tower").has_value() || !mission.Buildings.empty());
        CHECK_EQ(mission.Units.size(), size_t{1});
        CHECK_EQ(mission.DropZones[0].size(), size_t{3});
        CHECK(mission.Units[0].Orders.Wall.has_value());
    }

    std::filesystem::rename(game.DataFolder() / "kept.json", game.TextPath(name));

    const nlohmann::json shown = Run({"show", name, "--json"}).Json();
    CHECK_EQ(shown["title"], "The Yard");
    CHECK_EQ(shown["buildings"].size(), size_t{3});
    CHECK_EQ(shown["units"][0]["name"], "guard");
    CHECK_EQ(shown["units"][0]["wall"], nlohmann::json::parse("[127, 199]"));
    CHECK_EQ(shown["others"]["Hangar"], nlohmann::json::parse("[[135, 205], [150, 205]]"));
    CHECK_EQ(shown["objectives"]["team 1"][0]["targets"][0], "tower");

    const std::filesystem::path file = game.DataFolder() / "yard.png";
    const nlohmann::json drawn = Run({"picture", name, "--out", file.string(), "--json"}).Json();
    CHECK_EQ(drawn["names left out"].size(), size_t{0});

    // Its text mistaken again, what was built from it before isn't shown as its mission.
    WriteBytes(game.TextPath(name), mistaken);
    const nlohmann::json unread = Run({"show", name, "--json"}).Json();
    CHECK_EQ(unread["mistakes"], 1);
    CHECK_EQ(unread["title"], "");
    CHECK(unread["kind"].is_null());
    CHECK(Run({"show", name}).Text.starts_with("yard: a map, "));
    CHECK_EQ(unread["mission"], true);

    for (const std::string_view part : {"buildings", "units", "drop zones", "objectives", "events"})
    {
        CHECK_EQ(unread.contains(part) ? part : "", "");
    }

    CHECK_EQ(Run({"picture", name, "--out", file.string(), "--json"}).Json()["mistakes"], 1);
    CHECK(Has(Run({"picture", name, "--out", file.string()}).Text,
              "yard.mission.json has 1 mistake, so its mission isn't drawn: check yard lists them.\n"));
    WriteBytes(game.TextPath(name), YardMission);

    // A copy's mission is the same, comments and all.
    CHECK_EQ(Run({"new", "copied", "--from", name}).Code, Done);
    CHECK_EQ(Bytes(game.TextPath("copied")), YardMission);
    CHECK_EQ(Run({"build", "copied"}).Code, Done);

    // What the mission names stays, whatever a change is about, and a list is made whole or not at all.
    const std::map<std::string, std::string> before = FilesIn(game.TerrainFolder());
    const auto refused = [&](std::string_view list)
    {
        const Ran ran = Edit(game, list);
        CHECK_EQ(ran.Code, NotRun);
        return ran.Text;
    };

    CHECK_EQ(
        refused(
            R"([{ "remove": "Hangar", "at": [150, 205] }, { "remove": "Everything", "area": [130, 180, 170, 220] }])"),
        "Change 2 (line 1, remove Everything): it would take away the mission's building \"gate house\" (Gate "
        "Control [140, 194]). Change the mission's text first. Nothing was changed.\n");
    CHECK_EQ(
        refused("[\n{ \"remove\": \"Heavy Wall\", \"area\": [120, 199, 130, 201] }]"),
        "Change 1 (line 2, remove Heavy Wall): it would take away the wall [127, 199] that \"guard\" is ordered to "
        "destroy. Change the mission's text first. Nothing was changed.\n");
    CHECK_EQ(refused(R"([{ "paint": "Water", "area": [141, 171, 160, 180] }])"),
             "Change 1 (line 1, paint Water): it would take away the mission's unit \"guard\" (Mad Cat A [150, 176]). "
             "Change the mission's text first. Nothing was changed.\n");
    CHECK_EQ(refused(R"([{ "place": "Hangar", "at": [141, 194] }])"),
             "Change 1 (line 1, place Hangar): Gate Control [140, 194] is in the way. Nothing was changed.\n");
    CHECK_EQ(refused(R"([{ "lay": "Paved Road", "path": [[176, 104], [200, 104]] }])"),
             "Change 1 (line 1, lay Paved Road): there's water at [177, 102], and Paved Road can't be laid on it. Lay "
             "Bridge there. Nothing was changed.\n");
    CHECK_EQ(refused(R"([{ "place": "Hangar", "at": [2, 2] }])"),
             "Change 1 (line 1, place Hangar): [2, 2] is too near the map's edge. Nothing was changed.\n");
    CHECK(FilesIn(game.TerrainFolder()) == before);

    // A change that keeps it is saved with the mission, whose text stays as its author wrote it.
    const Ran kept =
        Edit(game, R"([{ "remove": "hangar", "at": [150, 205] }, { "paint": "Water", "area": [133, 203, 137, 207] }])");
    CHECK_EQ(kept.Code, Done);
    CHECK(Has(kept.Text, "; gone, as it can't stand there now: Hangar [135, 205]\n"));
    CHECK(Has(kept.Text, "  Data/SaveGame/yard.mpk\n"));
    CHECK_EQ(Bytes(game.TextPath(name)), YardMission);

    // A wall that only an event names stays too.
    std::string watched(YardMission);
    constexpr std::string_view WallOrders = R"("orders": { "do": "destroy structure", "wall": [127, 199] })";
    watched.replace(watched.find(WallOrders), WallOrders.size(), R"("orders": { "do": "none" })");
    constexpr std::string_view Objectives = "  \"objectives\": {";
    watched.insert(watched.find(Objectives),
                   R"(  "events": { "breach": { "when": { "destroyed": [[127, 199]] }, "do": { "alarm": "on" } } },
)");
    WriteBytes(game.TextPath(name), watched);
    REQUIRE_EQ(Run({"build", name}).Code, Done);
    CHECK_EQ(refused(R"([{ "remove": "Everything", "at": [127, 199] }])"),
             "Change 1 (line 1, remove Everything): it would take away what an event names. \"breach\": there is "
             "no wall or bridge at [127, 199]. Change the mission's text first. Nothing was changed.\n");
    CHECK_EQ(Edit(game, R"([{ "remove": "Everything", "at": [160, 187] }])").Code, Done);
}

TEST_CASE("Map command: a save draws the HD pictures, and one that stops part way leaves all as it was")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    const MCEditorTestGame game("map-command-stops");
    const std::string name(OwnMap);
    REQUIRE_EQ(Run({"new", name, "--forest", "10"}).Code, Done);
    const Ran changed = Edit(game, YardList);
    REQUIRE_EQ(changed.Code, Done);
    CHECK(!Has(changed.Text, "1998 pictures"));
    WriteBytes(game.TextPath(name), YardMission);
    REQUIRE_EQ(Run({"build", name}).Code, Done);
    const std::string briefingMap = Bytes(game.TerrainFolder() / "yard.log.hd");
    CHECK(!briefingMap.empty());
    CHECK(!Bytes(game.TerrainFolder() / "yard.tga.hd").empty());

    // A lake where the hangars were: the pictures follow the map.
    const std::string_view lake = R"([{ "paint": "Water", "area": [133, 200, 155, 212] }])";
    REQUIRE_EQ(Edit(game, lake).Code, Done);
    CHECK(Bytes(game.TerrainFolder() / "yard.log.hd") != briefingMap);

    // The mission's rows can't be written, once the map's files are.
    {
        DaoDatabase database;
        database.Open(game.DatabasePath().string().c_str());
        database.Execute("CREATE TRIGGER Stop BEFORE INSERT ON [Objectives] BEGIN SELECT RAISE(ABORT, 'Stopped'); END");
        database.Close();
    }

    const std::string dirt = R"([{ "paint": "Dirt", "area": [133, 200, 155, 212] }])";
    WriteBytes(game.DataFolder() / "list.json", dirt);
    const std::map<std::string, std::string> before = FilesIn(game.DataFolder());
    const Ran stopped = Edit(game, dirt);
    CHECK_EQ(stopped.Code, NotRun);
    CHECK(Has(stopped.Text, "Stopped"));
    CHECK(Has(stopped.Text, " Its files are as they were.\n"));
    CHECK(FilesIn(game.DataFolder()) == before);
}

TEST_CASE("Map command: what another program wrote since the map was opened isn't saved over")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    const MCEditorTestGame game("map-command-meanwhile");
    const std::string name(OwnMap);
    REQUIRE_EQ(Run({"new", name, "--forest", "10"}).Code, Done);
    REQUIRE_EQ(Edit(game, YardList).Code, Done);
    WriteBytes(game.TextPath(name), YardMission);
    REQUIRE_EQ(Run({"build", name}).Code, Done);
    const auto refused = [&](bool withMission, const std::filesystem::path& changed, std::string_view bytes)
    {
        const CommandResult<std::unique_ptr<CommandMap>> open = openCommandMap(name);
        REQUIRE(open.has_value());
        WriteBytes(changed, bytes);
        const std::map<std::string, std::string> before = FilesIn(game.DataFolder());
        const CommandResult<SavedFiles> saved = saveCommandMap(**open, withMission);
        CHECK_EQ(saved.has_value() ? "" : saved.error(),
                 "Another program changed yard after this command opened it. Nothing was written: do the command "
                 "again.");
        CHECK(FilesIn(game.DataFolder()) == before);
    };

    std::string theirs(YardMission);
    theirs.replace(theirs.find("The Yard"), std::string_view("The Yard").size(), "Theirs");
    refused(true, game.TextPath(name), theirs);
    CHECK_EQ(Bytes(game.TextPath(name)), theirs);
    // The ground saved by the editor's window, whatever is in it.
    const std::filesystem::path ground = game.TerrainFolder() / "yard.elv";
    refused(true, ground, Bytes(ground));
    refused(false, ground, Bytes(ground));
    // With nothing changed meanwhile, it's saved.
    const CommandResult<std::unique_ptr<CommandMap>> open = openCommandMap(name);
    REQUIRE(open.has_value());
    CHECK(saveCommandMap(**open, true).has_value());
}

TEST_CASE("Map command: a file it can't read stays, and a new map that can't be finished leaves nothing")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    using std::filesystem::perms;
    const MCEditorTestGame game("map-command-rights");
    const std::string name(OwnMap);
    const std::filesystem::path missions = game.DataFolder() / "Missions";
    std::filesystem::create_directories(missions);

    // The ground can be written and the mission's text can't: the next try starts as this one did.
    {
        const WithoutRights sealed(missions, perms::owner_write);
        const Ran stopped = Run({"new", name});
        CHECK_EQ(stopped.Code, NotRun);
        CHECK(Has(stopped.Text, "yard.mission.json."));
        CHECK(Has(stopped.Text, " Its files are as they were.\n"));
        CHECK(FilesIn(game.TerrainFolder()).empty());
    }

    REQUIRE_EQ(Run({"new", name, "--forest", "10"}).Code, Done);
    REQUIRE_EQ(Edit(game, YardList).Code, Done);
    WriteBytes(game.TextPath(name), YardMission);
    REQUIRE_EQ(Run({"build", name}).Code, Done);

    // A file a save would write over, which can't be kept to be put back.
    const std::filesystem::path paths = game.TerrainFolder() / "yard.gmm";
    const std::string kept = Bytes(paths);
    REQUIRE(!kept.empty());
    {
        const WithoutRights sealed(paths, perms::owner_read);
        const Ran stopped = Run({"build", name});
        CHECK_EQ(stopped.Code, NotRun);
        CHECK(Has(stopped.Text, "yard.gmm before saving. Its files are as they were.\n"));
    }

    CHECK(Bytes(paths) == kept);

    // A text that can't be read is there all the same: neither read nor new writes one in its place.
    {
        const WithoutRights sealed(game.TextPath(name), perms::owner_all);
        const Ran stopped = Run({"read", name});
        CHECK_EQ(stopped.Code, NotRun);
        CHECK(Has(stopped.Text, "yard.mission.json file."));
    }

    CHECK_EQ(Bytes(game.TextPath(name)), YardMission);

    // Nor is its mission opened without it: the rows have no events, so a copy or the next save would lose them.
    {
        const WithoutRights sealed(game.TextPath(name), perms::owner_read);
        const Ran copied = Run({"new", "copy", "--from", name});
        CHECK_EQ(copied.Code, NotRun);
        CHECK(Has(copied.Text, "yard.mission.json"));
        CHECK_EQ(Edit(game, YardList).Code, NotRun);
    }

    CHECK_EQ(Bytes(game.TextPath(name)), YardMission);
    CHECK(!std::filesystem::exists(game.TerrainFolder() / "copy.elv"));
    WriteBytes(game.TextPath("alone"), YardMission);
    {
        const WithoutRights sealed(game.TextPath("alone"), perms::owner_all);
        CHECK(Has(Run({"new", "alone"}).Text, "There is a mission's text called alone.mission.json already"));
    }

    CHECK_EQ(Bytes(game.TextPath("alone")), YardMission);

    // Nor does a copy go on without the map maker's own script, or over one that is there.
    constexpr std::string_view Theirs = "// theirs\n";
    WriteBytes(missions / "yard_OWN.abi", "// ours\n");
    WriteBytes(missions / "copy_OWN.abi", Theirs);

    for (const std::string_view script : {"yard_OWN.abi", "copy_OWN.abi"})
    {
        const WithoutRights sealed(missions / script, perms::owner_read);
        const Ran stopped = Run({"new", "copy", "--from", name});
        CHECK_EQ(stopped.Code, NotRun);
        CHECK(Has(stopped.Text, std::format("{} can't be read. Nothing was written.\n", script)));
    }

    CHECK_EQ(Bytes(missions / "copy_OWN.abi"), Theirs);
    CHECK(!std::filesystem::exists(game.TerrainFolder() / "copy.elv"));
}

TEST_CASE("Map command: two commands that write one map take turns")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    const MCEditorTestGame game("map-command-turns");
    const std::string name(OwnMap);
    REQUIRE_EQ(Run({"new", name, "--forest", "10"}).Code, Done);
    // Another command's hold on a map, whatever that one is doing.
    const auto hold = [&game](std::string_view map)
    {
        std::unique_ptr<MCUpdateLock> other =
            MCUpdateLock::Open(game.DatabasePath().parent_path(), std::format("{}.lock", map));
        REQUIRE(other != nullptr);
        REQUIRE(other->TryExclusive());
        return other;
    };

    const std::map<std::string, std::string> before = FilesIn(game.DataFolder());
    {
        const std::unique_ptr<MCUpdateLock> other = hold(name);
        const Ran stopped = Edit(game, YardList);
        CHECK_EQ(stopped.Code, NotRun);
        CHECK_EQ(stopped.Text, "Another command is writing yard. Nothing was changed: do this one again when that has "
                               "finished.\n");
        // Two packages of a map would have the version and the id of one.
        CHECK_EQ(Run({"pack", name, "--author", "Wren"}).Text, stopped.Text);
        // One that only reads it goes on, and so does one for another map.
        CHECK_EQ(Run({"show", name}).Code, Done);
        CHECK_EQ(Run({"new", "other"}).Code, Done);
    }

    // A new map's name is held before it's looked for.
    {
        const std::unique_ptr<MCUpdateLock> other = hold("harbor");
        CHECK_EQ(Run({"new", "Harbor"}).Code, NotRun);
        CHECK(!std::filesystem::exists(game.TerrainFolder() / "harbor.elv"));
    }

    for (const auto& [file, bytes] : before)
    {
        CHECK(Bytes(game.DataFolder() / file) == bytes);
    }

    // It waits for one that finishes, and holds the map no longer than it runs.
    std::unique_ptr<MCUpdateLock> other = hold(name);
    std::jthread finishing(
        [&other]
        {
            std::this_thread::sleep_for(std::chrono::seconds(1));
            other.reset();
        });
    CHECK_EQ(Edit(game, YardList).Code, Done);
    finishing.join();

    // One that copies a map waits too: it would copy it half written.
    const std::filesystem::path objects = game.TerrainFolder() / "yard.obj";
    const std::string whole = Bytes(objects);
    WriteBytes(objects, whole.substr(0, whole.size() / 2));
    other = hold(name);
    std::jthread writing(
        [&]
        {
            std::this_thread::sleep_for(std::chrono::seconds(1));
            WriteBytes(objects, whole);
            other.reset();
        });
    CHECK_EQ(Run({"new", "copy", "--from", name}).Code, Done);
    writing.join();
    CHECK(Bytes(game.TerrainFolder() / "copy.obj") == whole);
    static_cast<void>(hold(name));
}

/// <summary>A command stopped as it made a map left half of one: it didn't open, and kept the next from the name.</summary>
TEST_CASE("Map command: a new map that was cut short leaves its name to the next")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    const MCEditorTestGame game("map-command-cut");
    const std::filesystem::path elevations = game.TerrainFolder() / "harbor.elv";
    SaveBackup backup("Harbor");
    REQUIRE(!backup.take({CString(elevations.c_str())}).has_value());
    WriteBytes(elevations, "cut sh");
    const Ran made = Run({"new", "harbor"});
    CHECK_EQ(made.Code, Done);
    CHECK(Has(made.Text,
              "The editor stopped before it had written all of Harbor. Its files are as they were before that."));
    CHECK(Bytes(elevations).size() > std::string_view("cut sh").size());
    CHECK_EQ(Run({"show", "harbor"}).Code, Done);
}

TEST_CASE("Map command: a new map isn't called as a mission that is there, whatever that mission's ground is called")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    const MCEditorTestGame game("map-command-taken");
    // A player's old map: its room file and its mission have names of their own.
    WriteBytes(game.SavesFolder() / "harbor.mpk", "a room file");
    WriteBytes(game.DataFolder() / "Missions" / "quay.fit", "a mission");
    CHECK_EQ(Run({"new", "Harbor"}).Text,
             "There is a mission called harbor already: Data/SaveGame/harbor.mpk. A new map needs another name.\n");
    CHECK_EQ(Run({"new", "quay", "--solo"}).Text,
             "There is a mission called quay already: Data/Missions/quay.fit. A new map needs another name.\n");
    CHECK(FilesIn(game.TerrainFolder()).empty());
    CHECK_EQ(Run({"new", "harbors"}).Code, Done);
}

TEST_CASE("Map command: a map's files made by hand are read whatever is in them, and the game's names aren't written")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    const MCEditorTestGame game("map-command-files");
    const std::string name(OwnMap);
    REQUIRE_EQ(Run({"new", name}).Code, Done);
    const std::filesystem::path fit = game.TerrainFolder() / "yard.fit";
    const std::string text = Bytes(fit);
    REQUIRE(Has(text, "TerrainTileFile"));

    // A line longer than 1998's buffer for one, and no tile set named.
    WriteBytes(fit, "// " + std::string(1000, '-') + "\n" + text);
    CHECK_EQ(Run({"show", name}).Code, Done);
    WriteBytes(fit, "FITini\n");
    CHECK_EQ(Run({"show", name}).Code, Done);
    WriteBytes(fit, text);

    for (const char* extension : {".fit", ".elv", ".obj"})
    {
        std::filesystem::copy_file(game.TerrainFolder() / (name + extension),
                                   game.TerrainFolder() / (std::string(StockMap) + extension));
    }

    const std::map<std::string, std::string> before = FilesIn(game.TerrainFolder());
    const std::string list = (game.DataFolder() / "list.json").string();
    WriteBytes(list, R"([{ "paint": "Dirt", "area": [133, 200, 155, 212] }])");
    CHECK(Has(Run({"edit", std::string(StockMap), list}).Text, "is a map of the game's own"));
    CHECK(Has(Run({"build", std::string(StockMap)}).Text, "is a map of the game's own"));
    CHECK(FilesIn(game.TerrainFolder()) == before);
}

TEST_CASE("Map command: new makes every size and ground, and a copy of a map of the game's own")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    const MCEditorTestGame game("map-command-new");
    game.TakeMapArchive();
    const auto tilesOf = [](const std::vector<std::string>& arguments)
    {
        std::vector<std::string> all = {"new"};
        all.insert(all.end(), arguments.begin(), arguments.end());
        all.emplace_back("--json");
        const nlohmann::json made = Run(all).Json();
        REQUIRE(made.contains("tiles"));
        return made["tiles"].get<int32_t>();
    };

    CHECK_EQ(tilesOf({"small", "--ground", "Port Arthur"}), 120);
    CHECK_EQ(tilesOf({"middle", "--size", "180", "--ground", "Cermak", "--hills", "10"}), 180);
    CHECK_EQ(tilesOf({"large", "--size", "240", "--ground", "ash", "--water", "10", "--solo"}), 240);
    CHECK_EQ(Run({"show", "middle", "--json"}).Json()["tile set"], "Cermak");
    CHECK_EQ(Run({"show", "large", "--json"}).Json()["kind"], "solo");

    // The same seed is the same map.
    const std::string small = Bytes(game.TerrainFolder() / "small.elv");
    CHECK_EQ(tilesOf({"small2", "--seed", "1"}), 120);
    CHECK_EQ(tilesOf({"small3", "--seed", "2", "--forest", "10"}), 120);
    CHECK_EQ(tilesOf({"small4", "--seed", "3", "--forest", "10"}), 120);
    CHECK(Bytes(game.TerrainFolder() / "small2.elv") == small);
    CHECK(Bytes(game.TerrainFolder() / "small3.elv") != Bytes(game.TerrainFolder() / "small4.elv"));

    CHECK_EQ(tilesOf({"copied", "--from", "achilles"}), 120);
    CHECK_EQ(tilesOf({"solo", "--from", "achilles", "--solo"}), 120);
    CHECK_EQ(Run({"show", "solo", "--json"}).Json()["kind"], "solo");
    CHECK_EQ(Run({"new", "again", "--from", "copied", "--solo"}).Text,
             "copied is a match map, and its mission is one: a copy of it can't be --solo.\n");
    CHECK_EQ(Run({"show", "copied", "--json"}).Json()["others"], Run({"show", "achilles", "--json"}).Json()["others"]);

    // The files an editor before wrote as it showed the cells of a map without a name are no map; one called so is.
    for (const char* extension : {".elv", ".obj", ".fit"})
    {
        std::filesystem::copy_file(game.TerrainFolder() / std::format("small{}", extension),
                                   game.TerrainFolder() / std::format("Working{}", extension));
    }

    CHECK_EQ(Run({"show", "working"}).Code, NotRun);
    CHECK_EQ(tilesOf({"Working"}), 120);
    CHECK_EQ(Run({"show", "working"}).Code, Done);
    const std::string ground = Bytes(game.TerrainFolder() / "Working.elv");
    MapDocument document;
    REQUIRE(document.openMissions() != nullptr);
    REQUIRE(document.openMapAlone("middle", true));
    document.buildPathMaps();
    CHECK(Bytes(game.TerrainFolder() / "Working.elv") == ground);
    CHECK(std::ranges::none_of(document.listMaps(), [](const MapListing& map) { return map.name.Find('~') != -1; }));
}

TEST_CASE("Map command: every mistake of a list of changes is named with its line")
{
    const MapEditWords words = {
        .paint = {"Grass", "Concrete 1", "Concrete 2"}, .lay = {"Bridge", "Paved Road"}, .place = {"Gate", "Hangar"}};
    constexpr int32_t Cells = 357;
    const auto mistakesIn = [&](std::string_view list)
    {
        std::string lines;

        for (const MCTextMistake& mistake : readEditList(list, words, Cells).mistakes)
        {
            lines += std::format("{}: {}\n", mistake.At.Line, mistake.What);
        }

        return lines;
    };

    CHECK_EQ(
        mistakesIn(R"([
  { "paint": "Concret", "area": [1, 2, 3, 4] },
  { "paint": "Grass", "area": [1, 2, 3] },
  { "lay": "road", "path": [[1, 2]] },
  { "lay": "Bridge", "path": [[1, 2], [3]] },
  { "place": "Hangr", "at": [400, 3] },
  { "height": 61, "area": [0, 0, 4, 4], "at": [1, 1] },
  { "raise": 0, "area": [0, 0, 4, 4] },
  { "flaten": [0, 0, 4, 4] },
  { "paint": "Grass", "trees": "Forest", "area": [0, 0, 4, 4] },
  { "remove": "Hangar" },
  { "place": "Gate", "at": [1.5, -1], "look": 99 },
  { },
  7
])"),
        "2: \"Concret\" isn't something that can be painted on this map; did you mean \"Concrete\"?\n"
        "3: \"area\" must be the area's corners, [column, row, column, row], each from 0 to 356\n"
        "4: \"road\" isn't something that can be laid on this map; did you mean \"Paved Road\"?\n"
        "5: a place in \"path\" must be [column, row], each from 0 to 356\n"
        "6: \"Hangr\" isn't something that can be placed on this map; did you mean \"Hangar\"?\n"
        "6: a place in \"at\" must be [column, row], each from 0 to 356\n"
        "7: \"at\" doesn't go with \"height\"\n"
        "7: \"height\" must be a whole number from 0 to 60\n"
        "8: \"raise\" by 0 changes nothing\n"
        "9: \"flaten\" isn't a change; did you mean \"flatten\"?\n"
        "10: one change can't be both \"paint\" and \"trees\": make them two\n"
        "11: \"remove\" needs one of \"at\" or \"area\"\n"
        "12: a place in \"at\" must be [column, row], each from 0 to 356\n"
        "12: \"look\" must be a whole number from 1 to 16\n"
        "13: a change says one of \"paint\", \"lay\", \"trees\", \"height\", \"raise\", \"flatten\", \"place\" and "
        "\"remove\"\n"
        "14: a change is in { and }, as { \"paint\": \"Grass\", \"area\": [0, 0, 20, 20] }\n");

    // Any corners make the area, a name goes in any case, and concrete without a number is the first.
    const MapEditList read = readEditList(R"([{ "paint": "CONCRETE", "area": [9, 8, 3, 2] }])", words, Cells);
    REQUIRE_EQ(read.edits.size(), size_t{1});
    CHECK_EQ(read.edits[0].what, "Concrete 1");
    const CellArea area{.left = 3, .top = 2, .right = 9, .bottom = 8};
    CHECK(read.edits[0].area == area);

    CHECK_EQ(mistakesIn(R"({ "paint": "Grass" })"), "1: a list of changes is in [ and ], each change in { and }\n");
    CHECK_EQ(mistakesIn(std::string(EDIT_LIST_MOST + 1, ' ')),
             "1: a list of changes may be 1 MB long, and this is longer\n");
    std::string many = "[";

    for (int i = 0; i <= 1000; i++)
    {
        many += std::format("{}{{}}", i == 0 ? "" : ",");
    }

    CHECK_EQ(mistakesIn(many + "]"), "1: a list may have 1000 changes, and this has 1001\n");
    // The first hundred mistakes are enough, however many there are.
    std::string unknown = R"([{ "paint": "Grass", "area": [0, 0, 4, 4])";

    for (int i = 0; i < 60'000; i++)
    {
        unknown += std::format(R"(, "n{}": 0)", i);
    }

    CHECK_EQ(readEditList(unknown + "}]", words, Cells).mistakes.size(), size_t{100});
    // Not JSON, cut short, or deeper than anything is.
    CHECK(!mistakesIn("[{ \"paint\": ").empty());
    CHECK(!mistakesIn(std::string(100'000, '[')).empty());
    CHECK(!mistakesIn("\xff\xfe\x00").empty());
}

/// <summary>
/// The built map played by the game itself, started again by this program with no window: what its units did, by the names
/// the mission's text gives them.
/// </summary>
TEST_CASE("Map command: play has the game play the built map, and tells what happened")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    const MCEditorTestGame game("map-command-play");
    game.TakeWholeGame();
    setMapCommandGame(std::filesystem::absolute(MCTest::Program()));
    REQUIRE_EQ(Run({"new", std::string(OwnMap)}).Code, Done);
    REQUIRE_EQ(
        Edit(game,
             R"([{ "place": "Processing Plant", "at": [160, 200] }, { "place": "Large Tree A", "at": [200, 200] },
                 { "place": "Farmhouse", "at": [250, 100] }])")
            .Code,
        Done);
    WriteBytes(game.TextPath(OwnMap), R"({
  "format": 1,
  "kind": "match",
  "title": "Played",
  "third side": { "name": "Garrison", "fights": "alongside team 1" },
  "drop zones": { "team 1": [[176, 66], [182, 66], [188, 66]], "team 2": [[170, 290], [176, 290], [182, 290]] },
  "buildings": {
    "plant": { "type": "Processing Plant", "at": [160, 200] },
    "depot": { "type": "Farmhouse", "at": [250, 100], "side": "team 1" }
  },
  "units": {
    "walker": { "type": "Bulldog", "at": [140, 110], "side": "team 1",
                "orders": { "do": "go to", "path": [[155, 110]], "speed": "run" } },
    "wrecker": { "type": "Mad Cat W", "at": [140, 200], "side": "team 1",
                 "orders": { "do": "destroy structure", "target": "plant" } },
    "guard": { "type": "Bulldog", "at": [100, 165], "side": "team 2", "orders": { "do": "none" } },
    "leaver": { "type": "Bulldog", "at": [100, 205], "side": "team 1",
                "orders": [{ "do": "none", "until": { "seconds": 5 } }, { "do": "withdraw" }] },
    "looper": { "type": "Bulldog", "at": [100, 185], "side": "team 1",
                "orders": [{ "do": "none", "until": { "seconds": 8 } }, { "do": "none", "until": { "seconds": 8 } },
                           { "do": "start over" }] },
    "ally": { "type": "Bulldog", "at": [100, 245], "side": "third side", "orders": { "do": "none" } }
  },
  "events": {
    "handed over": { "when": { "time": "0:02" }, "do": { "side": ["depot"], "is": "team 2" } },
    "plant down": { "when": { "destroyed": "plant" }, "do": { "say": "The plant is down.", "to": "team 1" } },
    "too early": {
      "when": { "time": "0:03" },
      "only if": [{ "time": "0:01" }, { "destroyed": "plant" }],
      "do": { "voice": "objective complete", "to": "team 1" }
    },
    "too late": { "when": [{ "time": "0:01" }, { "time": "30:00" }], "do": { "alarm": "on" } }
  },
  "objectives": {
    "team 1": [{ "do": "destroy buildings", "targets": ["plant"], "description": "Destroy the plant" }],
    "team 2": [{ "do": "destroy all enemies" }]
  }
}
)");
    const Ran early = Run({"play", std::string(OwnMap)});
    CHECK_EQ(early.Code, NotRun);
    CHECK(Has(early.Text, "yard hasn't been built yet: --map build yard writes the files the game plays."));
    WriteCapture(game, OwnMap, "depot", 0.5, 1.5);
    const Ran built = Run({"build", std::string(OwnMap)});
    CHECK_EQ(built.Text.substr(0, built.Text.find('\n')), "yard: nothing wrong.");
    REQUIRE_EQ(built.Code, Done);
    CHECK_EQ(Run({"play", std::string(OwnMap), "--attack"}).Code, NotRun);

    const Ran ran = Run({"play", std::string(OwnMap), "--minutes", "1", "--json"});
    REQUIRE_EQ(ran.Code, Done);
    const nlohmann::json json = ran.Json();
    CHECK(json["ended"] == true);
    CHECK(json["result"] == "team 1 won");
    CHECK(!json.contains("stopped"));

    // The plant falls first; its objective is met by it, and the match ends by that.
    const nlohmann::json& destroyed = EventOf(json, "was destroyed");
    CHECK(destroyed["name"] == "plant");
    CHECK(destroyed["type"] == "Processing Plant");
    const nlohmann::json& objective = EventOf(json, "objective");
    CHECK(objective["description"] == "Destroy the plant");
    CHECK(objective["state"] == "done");
    CHECK(objective["team"] == "team 1");
    CHECK(objective["at"].get<double>() >= destroyed["at"].get<double>());
    CHECK(EventOf(json, "result")["at"].get<double>() >= objective["at"].get<double>());

    // The mission's own events: the first two as they came, with what stopped the one, and by the end what never did.
    std::string told;

    for (const nlohmann::json& event : json["events"])
    {
        if (event["what"] == "event")
        {
            told += event["name"].get<std::string>() + ": " + event["state"].get<std::string>() +
                    (event.contains("untrue") ? " " + event["untrue"].dump() : "") + "\n";
        }
    }

    CHECK_EQ(told, "handed over: happened\ntoo early: stopped {\"destroyed\":\"plant\"}\nplant down: happened\n");
    // An event that gives a captured building to the other team doesn't capture it.
    CHECK_EQ(TimesOf(json, "was captured", "name", "depot"), std::vector<double>{0.0});
    CHECK_EQ(json["never happened"].dump(),
             R"([{"name":"too early","state":"never"},{"name":"too late","state":"never","untrue":{"time":"30:00"}}])");

    // The leaver goes on to its next order as its five seconds are up.
    const nlohmann::json& next = EventOf(json, "next order");
    CHECK(next["name"] == "leaver");
    CHECK_EQ(next["order"].get<int32_t>(), 2);
    CHECK(next["do"] == "withdraw");
    CHECK(next["as"] == "its 5 seconds were up");
    const Ran shown = Run({"show", std::string(OwnMap)});
    CHECK(Has(shown.Text, "\"leaver\", Bulldog [100, 205], team 1, none, then withdraw"));
    CHECK(Has(shown.Text,
              "  \"plant down\":\n    when: The plant is destroyed\n    do: Say to team 1: The plant is down.\n"));

    // Each unit as the minute ends: where its orders took it, the leaver on its way out.
    CHECK_EQ(json["units"].size(), 6U);
    CHECK(UnitOf(json, "walker")["cell"] == nlohmann::json({155, 110}));
    CHECK(UnitOf(json, "walker")["side"] == "team 1");
    // The third side's is its own, though it fights as its ally's.
    CHECK_EQ(UnitOf(json, "ally")["side"], "third side");
    CHECK(UnitOf(json, "wrecker")["went"].get<int32_t>() > 0);
    CHECK(UnitOf(json, "leaver")["went"].get<int32_t>() > 0);
    CHECK_EQ(UnitOf(json, "guard")["went"].get<int32_t>(), 0);

    // One that starts over goes through its orders again: each time in JSON, and once in the text.
    CHECK(TimesOf(json, "next order", "name", "looper").size() > 3);
    // Starting over is no end of an order's own, so it has no cause.
    CHECK(!Has(ran.Text, "its 0 seconds were up"));
    const std::string again = Run({"play", std::string(OwnMap), "--minutes", "1"}).Text;
    constexpr std::string_view Second = "\"looper\" (Bulldog, team 1) went on to its order 2, ";
    CHECK(Has(again, Second));
    CHECK_EQ(again.find(Second), again.rfind(Second));

    // The text changed after the build: what the game would play isn't it.
    std::filesystem::last_write_time(game.TextPath(OwnMap),
                                     std::filesystem::file_time_type::clock::now() + std::chrono::minutes(1));
    const Ran changed = Run({"play", std::string(OwnMap)});
    CHECK_EQ(changed.Code, NotRun);
    CHECK(Has(changed.Text, "yard.mission.json has changed since the map was built: --map build yard first."));
}

/// <summary>A solo mission's own force dropped, crewed and sent at the enemy, to its end or the time given.</summary>
TEST_CASE("Map command: play drops a single-player mission's force, and sends it at the enemy when asked")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    const MCEditorTestGame game("map-command-play-solo");
    game.TakeWholeGame();
    setMapCommandGame(std::filesystem::absolute(MCTest::Program()));
    REQUIRE_EQ(Run({"new", std::string(OwnMap), "--solo"}).Code, Done);
    WriteBytes(game.TextPath(OwnMap), R"({
  "format": 1,
  "kind": "solo",
  "title": "Played alone",
  "drop zones": [[150, 150]],
  "settings": { "resource points": 100000, "drop weight": 200 },
  "force": { "units": [{ "type": "Mad Cat W" }], "pilots": ["Hawk"] },
  "units": {
    "guard": { "type": "Armored Car", "at": [185, 150], "side": "enemy", "orders": { "do": "sentry" } }
  },
  "events": {
    "soon": { "when": { "time": "0:10" }, "do": { "alarm": "on" } },
    "unarmed": {
      "when": { "time": "0:20" }, "only if": { "units left": "player", "at most": 0 }, "do": { "alarm": "off" }
    },
    "later": { "when": { "after": "unarmed" }, "do": { "alarm": "off" } },
    "past the end": { "when": { "time": "1:01" }, "do": { "alarm": "off" } },
    "wound up": { "when": { "time": "0:00" }, "do": { "timer": "turn", "seconds": 7 } },
    "round": { "when": { "timer": "turn" }, "again": true, "do": { "timer": "turn", "seconds": 7 } }
  },
  "objectives": [{ "do": "destroy all enemies", "description": "Destroy the guard" }]
}
)");
    REQUIRE_EQ(Run({"build", std::string(OwnMap)}).Code, Done);

    // On its own the force stands where it lands, and the guard keeps its post: only the clock's events happen.
    const Ran stood = Run({"play", std::string(OwnMap), "--minutes", "1"});
    CHECK_EQ(stood.Code, Done);
    CHECK_EQ(stood.Text, "yard: played for 1:00 of the mission's time.\n"
                         "   0:00  The mission began, with 2 units.\n"
                         "   0:00  event \"wound up\" happened\n"
                         "   0:07  event \"round\" happened\n"
                         "   0:10  event \"soon\" happened\n"
                         "   0:14  event \"round\" happened\n"
                         "   0:20  event \"unarmed\" was stopped by its \"only if\", as this wasn't so: "
                         "Units of the player left: none.\n"
                         "   0:21  event \"round\" happened\n\n"
                         "Events that happened more often than it says here:\n"
                         "  \"round\": 8 times\n\n"
                         "Events that never happened:\n"
                         "  \"unarmed\": its \"only if\" stopped it each time\n"
                         "  \"later\": still waiting for this: \"unarmed\" has happened.\n"
                         "  \"past the end\": still waiting for this: The mission has run for 1:01.\n\n"
                         "2 units never moved: the player's Mad Cat W (HAWK), \"guard\" (Armored Car, enemy).\n");

    // Sent at the enemy, it goes until it sees the guard, destroys it, and so wins before the time is up.
    const Ran ran = Run({"play", std::string(OwnMap), "--minutes", "3", "--attack", "--json"});
    REQUIRE_EQ(ran.Code, Done);
    const nlohmann::json json = ran.Json();
    CHECK(json["ended"] == true);
    CHECK(json["result"] == "the mission was won");
    CHECK(EventOf(json, "was destroyed")["name"] == "guard");
    CHECK(EventOf(json, "objective")["state"] == "done");
    CHECK(!EventOf(json, "objective").contains("team"));
    CHECK_EQ(json["units"].size(), 2U);
}

/// <summary>
/// Units that join the player, as the game starts the mission (MCLogistics::WriteStartFile): however many lances the player
/// brings, the script wakes them, asks after them and has an enemy hunt them by the right numbers, each stands where the
/// editor has it, a 'Mech with a pilot of the player's, and the enemies' orders stay their own.
/// </summary>
TEST_CASE("Map command: units join a single-player mission's player, and the enemies keep their orders")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    const MCEditorTestGame game("map-command-play-joining");
    game.TakeWholeGame();
    setMapCommandGame(std::filesystem::absolute(MCTest::Program()));
    REQUIRE_EQ(Run({"new", std::string(OwnMap), "--solo"}).Code, Done);
    constexpr std::string_view Text = R"({
  "format": 1,
  "kind": "solo",
  "title": "Two more",
  "time limit": "10:00",
  "drop zones": [[60, 180], [80, 180]],
  "settings": { "resource points": 100000, "drop weight": 400 },
  "force": { "units": [{ "type": "Harasser", "number": NUMBER }] },
  "units": {
    "van": { "type": "Harasser", "at": [200, 60], "side": "allied", "comes in at": "asleep",
             "joins the player": true },
    "raven": { "type": "Commando W", "at": [220, 100], "side": "allied", "comes in at": "asleep",
               "joins the player": true },
    "tank": { "type": "Bulldog", "at": [240, 60], "side": "allied", "comes in at": "asleep",
              "joins the player": true },
    "walker": { "type": "Bulldog", "at": [250, 200], "side": "enemy",
                "orders": { "do": "go to", "path": [[250, 212]] } },
    "keeper": { "type": "Bulldog", "at": [280, 200], "side": "enemy", "orders": { "do": "none" } },
    "hunter": { "type": "Mad Cat A", "at": [212, 60], "side": "enemy",
                "orders": { "do": "destroy unit", "target": "van" } }
  },
  "events": {
    "found": { "when": { "time": "0:05" }, "do": { "wake": ["van", "raven", "tank"] } },
    "at the van": { "when": { "near": [200, 60], "who": ["van"], "within": 40 }, "do": { "alarm": "on" } },
    "at the tank": { "when": { "near": [240, 60], "who": ["tank"], "within": 40 }, "do": { "alarm": "off" } },
    "at the raven": { "when": { "near": [220, 100], "who": ["raven"], "within": 40 }, "do": { "alarm": "off" } },
    "van lost": { "when": { "units left": ["van"], "at most": 0 }, "do": { "alarm": "off" } }
  },
  "objectives": [
    { "do": "destroy all enemies" },
    { "do": "guard units", "targets": ["van"], "description": "Keep the van", "primary": false }
  ]
}
)";

    // A lance of the player's, and two: those that join are the second, or the third.
    for (const std::string_view number : {"1", "5"})
    {
        std::string text(Text);
        text.replace(text.find("NUMBER"), std::string_view("NUMBER").size(), number);
        WriteBytes(game.TextPath(OwnMap), text);
        const Ran built = Run({"build", std::string(OwnMap)});
        CHECK_EQ(built.Text.substr(0, built.Text.find('\n')), "yard: nothing wrong.");
        REQUIRE_EQ(built.Code, Done);
        const Ran ran = Run({"play", std::string(OwnMap), "--minutes", "2", "--json"});
        CHECK_EQ(ran.Code == Done ? "" : ran.Text, "");
        REQUIRE_EQ(ran.Code, Done);
        const nlohmann::json json = ran.Json();
        const auto happenedAt = [&json](std::string_view event)
        {
            const std::vector<double> times = TimesOf(json, "event", "name", event);
            return times.empty() ? -1.0 : times.front();
        };

        CHECK_EQ(happenedAt("found"), 5.0);
        CHECK(happenedAt("at the van") >= 5.0);
        CHECK(happenedAt("at the tank") >= 5.0);
        CHECK(happenedAt("at the raven") >= 5.0);
        CHECK(happenedAt("van lost") > 5.0);
        CHECK(UnitOf(json, "walker")["cell"] == nlohmann::json({250, 212}));
        CHECK_EQ(UnitOf(json, "keeper")["went"].get<int32_t>(), 0);

        // The objective is lost with the van, not at the start, where a number that is no unit's would lose it.
        const nlohmann::json& lost = EventOf(json, "objective");
        CHECK_EQ(lost["state"], "failed");
        CHECK(std::abs(lost["at"].get<double>() - happenedAt("van lost")) <= 1.0);
    }
}

/// <summary>
/// The game finds the pilot of a 'Mech that joins by its place among all that join, and stops as the mission starts if a
/// vehicle is before it (MCLogistics::WriteStartFile). A build says so first.
/// </summary>
TEST_CASE("Map command: a mission with a 'Mech that joins the player after a vehicle is not built")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    const MCEditorTestGame game("map-command-play-joining-order");
    game.TakeWholeGame();
    setMapCommandGame(std::filesystem::absolute(MCTest::Program()));
    REQUIRE_EQ(Run({"new", std::string(OwnMap), "--solo"}).Code, Done);
    constexpr std::string_view Text = R"({
  "format": 1,
  "kind": "solo",
  "title": "Out of turn",
  "time limit": "10:00",
  "drop zones": [[60, 180]],
  "settings": { "resource points": 100000, "drop weight": 400 },
  "force": { "units": [{ "type": "Harasser", "number": 1 }] },
  "units": {
    "van": { "type": "Harasser", "at": [200, 60], "side": "allied", "comes in at": "asleep",
             "joins the player": true, "group": 1, "place in group": 2 },
    "raven": { "type": "Commando W", "at": [220, 100], "side": "allied", "comes in at": "asleep",
               "joins the player": true, "group": 2, "place in group": 1 },
    "keeper": { "type": "Bulldog", "at": [280, 200], "side": "enemy", "orders": { "do": "none" } }
  },
  "objectives": [{ "do": "destroy all enemies" }]
}
)";
    WriteBytes(game.TextPath(OwnMap), std::string(Text));
    // The check says what the build does.
    const Ran checked = Run({"check", std::string(OwnMap)});
    CHECK_EQ(
        checked.Text.contains(": 1 problem, which stops a save.\n  A 'Mech cannot join the player after a vehicle.")
            ? ""
            : checked.Text,
        "");
    CHECK(checked.Code != Done);
    const Ran built = Run({"build", std::string(OwnMap)});
    // Built, it is played: the game must take what a build does.
    const Ran ran = built.Code == Done ? Run({"play", std::string(OwnMap), "--minutes", "1"}) : built;
    CHECK_EQ(ran.Text.contains("A 'Mech cannot join the player after a vehicle.") ? "" : ran.Text, "");
    CHECK(ran.Code != Done);
}

/// <summary>
/// What a mission does at its very start, and to walls and buildings: told by the trial as what comes later is. Its force
/// drops with its vehicles.
/// </summary>
TEST_CASE("Map command: play tells what a mission does as it starts, what falls, and what is captured, once")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    const MCEditorTestGame game("map-command-play-start");
    game.TakeWholeGame();
    setMapCommandGame(std::filesystem::absolute(MCTest::Program()));
    REQUIRE_EQ(Run({"new", std::string(OwnMap), "--solo"}).Code, Done);
    REQUIRE_EQ(
        Edit(game, R"([{ "place": "Farmhouse", "at": [185, 165] }, { "place": "Processing Plant", "at": [200, 200] },
                              { "lay": "Heavy Wall", "path": [[126, 186], [150, 186]] },
                              { "lay": "Heavy Wall", "path": [[126, 240], [150, 240]] }])")
            .Code,
        Done);
    WriteBytes(game.TextPath(OwnMap), R"({
  "format": 1,
  "kind": "solo",
  "title": "At once",
  "drop zones": [[150, 150]],
  "settings": { "resource points": 100000, "drop weight": 300 },
  "force": { "units": [{ "type": "Mad Cat W" }, { "type": "Harasser", "number": 2 }], "pilots": ["Hawk"] },
  "buildings": {
    "farm": { "type": "Farmhouse", "at": [185, 165] },
    "depot": { "type": "Processing Plant", "at": [200, 200], "side": "allied" }
  },
  "units": {
    "far": { "type": "Armored Car", "at": [100, 220], "side": "enemy", "orders": { "do": "none" } },
    "ambusher": { "type": "Bulldog", "at": [250, 250], "side": "enemy", "orders": { "do": "ambush" } },
    "ambush mech": { "type": "Mad Cat W", "at": [250, 100], "side": "enemy", "orders": { "do": "ambush" } },
    "late": { "type": "Armored Car", "at": [100, 240], "side": "enemy", "comes in at": "never",
              "orders": { "do": "none" } },
    "runner": { "type": "Bulldog", "at": [250, 200], "side": "enemy",
                "orders": { "do": "patrol loop", "path": [[250, 212], [250, 200]], "speed": "run" } },
    "keeper": { "type": "Bulldog", "at": [280, 200], "side": "enemy", "orders": { "do": "none" } }
  },
  "events": {
    "at once": { "when": { "time": "0:00" },
                 "do": [{ "destroy": ["farm"] }, { "bring in": ["late"] }, { "objective": 2, "is": "done" }] },
    "breach": { "when": { "time": "0:05" }, "do": { "destroy": [[136, 187]] } },
    "handed over": { "when": { "time": "0:10" }, "do": { "side": ["depot"], "is": "neutral" } },
    "passed": { "when": { "near": [250, 212], "who": ["runner"], "within": 30 },
                "do": { "orders": { "do": "none" }, "for": ["keeper"] }, "again": true }
  },
  "objectives": [
    { "do": "destroy all enemies" },
    { "do": "decided by events", "description": "D\u00e9fendre le d\u00e9p\u00f4t", "primary": false }
  ]
}
)");
    WriteCapture(game, OwnMap, "depot", 3.0, 4.0);
    const Ran built = Run({"build", std::string(OwnMap)});
    CHECK_EQ(built.Text.substr(0, built.Text.find('\n')), "yard: nothing wrong.");
    REQUIRE_EQ(built.Code, Done);
    const Ran ran = Run({"play", std::string(OwnMap), "--minutes", "1", "--json"});
    CHECK_EQ(ran.Code == Done ? "" : ran.Text, "");
    REQUIRE_EQ(ran.Code, Done);
    const nlohmann::json json = ran.Json();
    const std::vector<double> atOnce = {0.0};
    CHECK_EQ(TimesOf(json, "was destroyed", "name", "farm"), atOnce);
    CHECK_EQ(TimesOf(json, "came in", "name", "late"), atOnce);
    CHECK_EQ(TimesOf(json, "event", "name", "at once"), atOnce);
    CHECK_EQ(TimesOf(json, "objective", "description", "D\u00e9fendre le d\u00e9p\u00f4t"), atOnce);
    CHECK_EQ(TimesOf(json, "event", "name", "breach"), std::vector<double>{5.0});
    CHECK_EQ(TimesOf(json, "was destroyed", "type", "Heavy Wall"), std::vector<double>{5.0});
    // Given to another side after that, it isn't captured again.
    CHECK_EQ(TimesOf(json, "was captured", "name", "depot"), std::vector<double>{3.0});
    CHECK_EQ(json["played"], 60.0);

    // An order that an event gives again is told each time, though the unit is on it already.
    const std::vector<double> passed = TimesOf(json, "event", "name", "passed");
    CHECK(passed.size() > 1);
    CHECK_EQ(TimesOf(json, "next order", "name", "keeper").size(), passed.size());

    // The player's own: the 'Mech and both vehicles.
    CHECK_EQ(std::ranges::count_if(json["units"], [](const nlohmann::json& unit) { return unit.contains("player's"); }),
             3);
    CHECK_EQ(UnitOf(json, "late")["state"], "in play");

    // Those in ambush start shut down: their state says so, and no event.
    for (const std::string_view name : {"ambusher", "ambush mech"})
    {
        CHECK_EQ(UnitOf(json, name)["state"], "shut down");
        CHECK(TimesOf(json, "shut down", "name", name).empty());
    }
}

/// <summary>Elementals, which only a solo mission can have: one with two orders, one that leaves, one beside the map's
/// edge that leaves over it, one that fights; and one that waits until it is damaged, which nothing does.</summary>
TEST_CASE("Map command: a single-player mission's Elementals follow their orders, fight and withdraw")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    const MCEditorTestGame game("map-command-play-infantry");
    game.TakeWholeGame();
    setMapCommandGame(std::filesystem::absolute(MCTest::Program()));
    REQUIRE_EQ(Run({"new", std::string(OwnMap), "--solo"}).Code, Done);
    WriteBytes(game.TextPath(OwnMap), R"({
  "format": 1,
  "kind": "solo",
  "title": "On foot",
  "drop zones": [[60, 180]],
  "settings": { "resource points": 100000, "drop weight": 200 },
  "force": { "units": [{ "type": "Mad Cat W" }], "pilots": ["Hawk"] },
  "units": {
    "walker": { "type": "Elemental", "at": [180, 150], "side": "enemy",
                "orders": [{ "do": "go to", "path": [[186, 150]] }, { "do": "sentry" }] },
    "leaver": { "type": "Elemental", "at": [280, 135], "side": "enemy", "orders": { "do": "withdraw" } },
    "over": { "type": "Elemental", "at": [250, 258], "side": "enemy", "orders": { "do": "withdraw" } },
    "waiter": { "type": "Elemental", "at": [240, 100], "side": "enemy",
                "orders": [{ "do": "none", "until": { "damaged to": 1 } }, { "do": "withdraw" }] },
    "hunter": { "type": "Elemental", "at": [180, 220], "side": "enemy", "orders": { "do": "attack" } },
    "prey": { "type": "Harasser", "at": [186, 220], "side": "allied", "orders": { "do": "sentry" } }
  },
  "objectives": [{ "do": "destroy all enemies" }]
}
)");
    const Ran built = Run({"build", std::string(OwnMap)});
    CHECK_EQ(built.Text.substr(0, built.Text.find('\n')), "yard: nothing wrong.");
    REQUIRE_EQ(built.Code, Done);
    const Ran ran = Run({"play", std::string(OwnMap), "--minutes", "1", "--json"});
    CHECK_EQ(ran.Code == Done ? "" : ran.Text, "");
    REQUIRE_EQ(ran.Code, Done);
    const nlohmann::json json = ran.Json();
    const auto happened = [&json](std::string_view what, std::string_view name)
    {
        return std::ranges::any_of(json["events"], [what, name](const nlohmann::json& event)
                                   { return event.value("what", "") == what && event.value("name", "") == name; });
    };

    CHECK(happened("next order", "walker"));
    CHECK(happened("withdrew", "leaver"));
    CHECK(happened("withdrew", "over"));
    CHECK(!happened("next order", "waiter"));
    // One of the two that meet is lost.
    CHECK((EventOf(json, "was destroyed")["name"] == "hunter" || EventOf(json, "was destroyed")["name"] == "prey"));
    // What a unit can be is told by the kind of map.
    CHECK(Has(Run({"show", std::string(OwnMap), "--types"}).Text, "  Infantry: Elemental\n"));
    CHECK(!Has(Run({"show", std::string(StockMap), "--types"}).Text, "Infantry"));
}

/// <summary>
/// A strike an event calls falls where it says, whether or not one of the enemy's units sees the place; and an objective
/// an event has won already is done with the one above it, which the strike wins.
/// </summary>
TEST_CASE("Map command: play tells what a single-player mission's artillery strike destroys")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    const MCEditorTestGame game("map-command-play-strike");
    game.TakeWholeGame();
    setMapCommandGame(std::filesystem::absolute(MCTest::Program()));
    REQUIRE_EQ(Run({"new", std::string(OwnMap), "--solo"}).Code, Done);
    REQUIRE_EQ(Edit(game, R"([{ "place": "Farmhouse", "at": [185, 165] }])").Code, Done);
    WriteBytes(game.TextPath(OwnMap), R"({
  "format": 1,
  "kind": "solo",
  "title": "Struck",
  "drop zones": [[150, 150]],
  "settings": { "resource points": 100000, "drop weight": 200 },
  "force": { "units": [{ "type": "Mad Cat W" }], "pilots": ["Hawk"] },
  "buildings": { "farm": { "type": "Farmhouse", "at": [185, 165] } },
  "units": {
    "far": { "type": "Armored Car", "at": [100, 220], "side": "enemy", "orders": { "do": "none" } }
  },
  "events": {
    "barrage": {
      "when": { "time": "0:10" },
      "do": [{ "objective": 2, "is": "done" }, { "strike": "farm", "with": "large artillery" }]
    }
  },
  "objectives": [
    { "do": "destroy buildings", "targets": ["farm"], "primary": false, "description": "The farm" },
    { "do": "decided by events", "primary": false, "complete previous": true, "description": "The call" },
    { "do": "destroy all enemies" }
  ]
}
)");
    const Ran built = Run({"build", std::string(OwnMap)});
    CHECK_EQ(built.Text.substr(0, built.Text.find('\n')), "yard: nothing wrong.");
    REQUIRE_EQ(built.Code, Done);
    const Ran ran = Run({"play", std::string(OwnMap), "--minutes", "1", "--json"});
    CHECK_EQ(ran.Code == Done ? "" : ran.Text, "");
    REQUIRE_EQ(ran.Code, Done);
    const nlohmann::json json = ran.Json();
    CHECK(EventOf(json, "event")["name"] == "barrage");
    CHECK(EventOf(json, "was destroyed")["name"] == "farm");
    std::string won;

    for (const nlohmann::json& event : json["events"])
    {
        if (event.value("what", "") == "objective" && event.value("state", "") == "done")
        {
            won += event.value("description", "") + "\n";
            CHECK(event["at"].get<double>() >= EventOf(json, "was destroyed")["at"].get<double>());
        }
    }

    CHECK_EQ(won, "The farm\nThe call\n");
}

/// <summary>The game that plays a map finds those in its Maps folder, whose files are nowhere else in it.</summary>
TEST_CASE("Map command: play has the game play a map added from a package")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    const MCScratchFolder sent("mc_editor_tests", "map-command-play-sent");
    const std::filesystem::path package = sent.Path() / "yard.mcgmap";
    const std::string name(OwnMap);
    {
        const MCEditorTestGame maker("map-command-play-maker");
        maker.TakeMapArchive();
        maker.TakeUnitArchive();
        REQUIRE_EQ(Run({"new", name}).Code, Done);
        WriteBytes(maker.TextPath(name), R"({
  "format": 1,
  "kind": "match",
  "title": "Added",
  "drop zones": { "team 1": [[176, 66], [182, 66], [188, 66]], "team 2": [[170, 290], [176, 290], [182, 290]] },
  "units": {
    "walker": { "type": "Bulldog", "at": [140, 110], "side": "team 1",
                "orders": { "do": "go to", "path": [[155, 110]], "speed": "run" } }
  },
  "objectives": { "team 1": [{ "do": "destroy all enemies" }], "team 2": [{ "do": "destroy all enemies" }] }
})");
        REQUIRE_EQ(Run({"build", name}).Code, Done);
        REQUIRE_EQ(Run({"pack", name, "--author", "Wren", "--out", package.string()}).Code, Done);
    }

    const MCEditorTestGame game("map-command-play-added");
    game.TakeWholeGame();
    setMapCommandGame(std::filesystem::absolute(MCTest::Program()));
    REQUIRE_EQ(Run({"add", package.string()}).Code, Done);
    const Ran played = Run({"play", name, "--minutes", "1"});
    CHECK_EQ(played.Code, Done);
    CHECK(Has(played.Text, "walker"));
}

TEST_CASE("Map command: a mistake in the map maker's own scripts is a problem of the map, and stops a build")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    const MCEditorTestGame game("map-command-own-scripts");
    game.TakeMapArchive();
    game.TakeUnitArchive();
    const std::string name(OwnMap);
    REQUIRE_EQ(Run({"new", name, "--water", "5", "--forest", "10", "--hills", "20"}).Code, Done);
    REQUIRE_EQ(Edit(game, YardList).Code, Done);
    std::string mission(YardMission);
    const std::string_view asItComes = R"("type": "Mad Cat A", )";
    mission.replace(mission.find(asItComes), asItComes.size(), R"("type": "Mad Cat A", "script": "lookout", )");
    WriteBytes(game.TextPath(name), mission);
    const std::filesystem::path missions = game.DataFolder() / "Missions";
    const std::filesystem::path lookout = missions / "Warriors" / "lookout.abl";
    const std::filesystem::path ownPart = missions / "yard_OWN.abi";
    const std::filesystem::path room = game.DataFolder() / "SaveGame" / "yard.mpk";
    std::filesystem::create_directories(lookout.parent_path());
    const auto stopsAt = [&](std::string_view problem)
    {
        const MCTest::Scope scope{std::string(problem)};
        const Ran checked = Run({"check", name});
        CHECK_EQ(checked.Code, HasMistakes);
        CHECK(Has(checked.Text, std::format("\n  {}\n", problem)));
        const Ran built = Run({"build", name});
        CHECK_EQ(built.Code, HasMistakes);
        CHECK(Has(built.Text, "Nothing was written.\n"));
        CHECK(!std::filesystem::exists(room));
    };

    // Each compiled with the rest, as the game does: Flag1 is the mission's own script's.
    WriteBytes(lookout,
               "module Lookout : integer;\ncode\n    if (Flag1) then\n        retrun(1);\n    endif;\nendmodule.\n");
    stopsAt("The script lookout.abl has a mistake on line 4: undefined identifier.");
    WriteBytes(lookout, UnitScript());
    WriteBytes(ownPart, "function OwnPass;\ncode\n    Fleg1 = TRUE;\nendfunction;\n");
    stopsAt("The script yard_OWN.abi has a mistake on line 3: undefined identifier.");
    WriteBytes(ownPart, "#include_ \"mine.abi\"\nfunction OwnPass;\ncode\n    Flag1 = TRUE;\nendfunction;\n");
    stopsAt("The script yard_OWN.abi has a mistake on line 1: the file it includes is missing.");

    // Mended, it's built.
    WriteBytes(missions / "mine.abi", "// Nothing yet\n");
    CHECK_EQ(Run({"check", name}).Code, Done);
    CHECK_EQ(Run({"build", name}).Code, Done);
    CHECK(std::filesystem::exists(room));
}

TEST_CASE("Map command: a built map is packed, and another game adds it, lists it, plays its files and removes it")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    const MCScratchFolder sent("mc_editor_tests", "map-command-sent");
    const std::filesystem::path package = sent.Path() / "yard.mcgmap";
    const std::string name(OwnMap);
    std::map<std::string, std::string> packed;
    {
        const MCEditorTestGame maker("map-command-maker");
        maker.TakeMapArchive();
        maker.TakeUnitArchive();
        REQUIRE_EQ(Run({"new", name, "--water", "5", "--forest", "10", "--hills", "20"}).Code, Done);
        CHECK_EQ(Run({"pack", name, "--author", "Wren"}).Text,
                 "yard hasn't been built yet: --map build yard writes the files the game plays.\n");
        REQUIRE_EQ(Edit(maker, YardList).Code, Done);
        // A unit with equipment of its own has a file of its own.
        std::string mission(YardMission);
        const std::string_view asItComes = R"("type": "Mad Cat A", )";
        mission.replace(mission.find(asItComes), asItComes.size(),
                        R"("type": "Mad Cat A", "equipment": { "Machine Gun": 2 }, "script": "LookoutOrders", )");
        WriteBytes(maker.TextPath(name), mission);
        // The map maker's own scripts: a unit's must be there, and a save keeps both. It's named as those a save writes.
        const Ran unscripted = Run({"build", name});
        CHECK_EQ(unscripted.Code, HasMistakes);
        CHECK(Has(unscripted.Text, "runs the script \"LookoutOrders\", which isn't in Data\\Missions\\Warriors."));
        const std::filesystem::path lookout = maker.DataFolder() / "Missions" / "Warriors" / "LookoutOrders.abl";
        const std::filesystem::path ownPart = maker.DataFolder() / "Missions" / "yard_OWN.abi";
        constexpr std::string_view OwnPart = "function OwnPass;\ncode\n    Flag1 = TRUE;\nendfunction;\n";
        std::filesystem::create_directories(lookout.parent_path());
        WriteBytes(lookout, UnitScript());
        WriteBytes(ownPart, OwnPart);
        REQUIRE_EQ(Run({"build", name}).Code, Done);
        CHECK(Bytes(ownPart) == OwnPart);
        const std::string script = Bytes(maker.DataFolder() / "Missions" / "yard.ABL");
        CHECK(Has(script, "#include_ \"yard_OWN.abi\""));
        CHECK(Has(script, "            OwnPass;"));
        CHECK(!Has(script, "OwnStart"));
        CHECK(Has(Run({"show", name}).Text, ", script \"LookoutOrders\""));
        // A copy has its own, but not in the place of another.
        const std::filesystem::path copysPart = maker.DataFolder() / "Missions" / "yard2_OWN.abi";
        WriteBytes(copysPart, "// Another\n");
        CHECK_EQ(Run({"new", "yard2", "--from", name}).Text,
                 "yard2_OWN.abi is there already, with another script than yard_OWN.abi. Move it away first.\n");

        // One that can't be read isn't taken for none, whichever's it is.
        for (const std::filesystem::path& script : {copysPart, ownPart})
        {
            const WithoutRights sealed(script, std::filesystem::perms::owner_read);
            const Ran stopped = Run({"new", "yard2", "--from", name});
            CHECK_EQ(stopped.Code, NotRun);
            CHECK(
                Has(stopped.Text, std::format("{} can't be read. Nothing was written.\n", script.filename().string())));
        }

        CHECK(Bytes(copysPart) == "// Another\n");
        std::filesystem::remove(copysPart);
        const Ran copied = Run({"new", "yard2", "--from", name});
        REQUIRE_EQ(copied.Code, Done);
        CHECK(Has(copied.Text, "\n  Data/Missions/yard2_OWN.abi\n"));
        REQUIRE_EQ(Run({"build", "yard2"}).Code, Done);
        CHECK(Bytes(copysPart) == OwnPart);

        // The script made calls what the map maker's has: a function added since, or the file gone, needs another build.
        // What else changes in it is read as it is.
        const std::string stale = "yard_OWN.abi has changed since the map was built: --map build yard first.\n";
        WriteBytes(ownPart, std::string(OwnPart) + "function OwnStart;\ncode\n    Flag2 = TRUE;\nendfunction;\n");
        CHECK_EQ(Run({"pack", name, "--author", "Wren"}).Text, stale);
        std::filesystem::remove(ownPart);
        CHECK_EQ(Run({"pack", name, "--author", "Wren"}).Text, stale);
        WriteBytes(ownPart, "// Mine\n" + std::string(OwnPart));
        CHECK_EQ(Run({"pack", name}).Text,
                 "Say who made the map: --author \"a name\". It's kept for its next packages.\n");
        WriteBytes(ownPart, OwnPart);

        // Save Map Only: the mission's files are of the ground before.
        {
            MapDocument document;
            document.openMissions();
            REQUIRE(document.openMission(CString(name.c_str()), true));
            REQUIRE(document.saveAll(maker.MapPath(name), false));
        }

        CHECK_EQ(Run({"pack", name, "--author", "Wren"}).Text,
                 "yard.elv has changed since the map was built: --map build yard first.\n");
        // A mission saved before there were texts is in the editor's database alone.
        {
            const std::filesystem::path aside = sent.Path() / "text";
            std::filesystem::rename(maker.TextPath(name), aside);
            CHECK(Run({"pack", name, "--author", "Wren"})
                      .Text.starts_with("yard.elv has changed since the map was built: --map build yard first.\n"));
            std::filesystem::rename(aside, maker.TextPath(name));
        }

        REQUIRE_EQ(Run({"build", name}).Code, Done);

        CHECK_EQ(Run({"pack", name}).Text,
                 "Say who made the map: --author \"a name\". It's kept for its next packages.\n");
        CHECK_EQ(Run({"pack", std::string(StockMap), "--author", "Wren"}).Text,
                 "achilles isn't a map of your own, so it can't be packed.\n");
        CHECK_EQ(Run({"pack", name, "--author", "Wren", "--version", "one"}).Text,
                 "A version is a number, as 1 or 1.2, not \"one\".\n");
        CHECK_EQ(Run({"pack", name, "--author", "Wren", "--out", "yard.zip"}).Text,
                 "--out must be a .mcgmap file, not yard.zip.\n");
        CHECK(!std::filesystem::exists(package));

        // The original's editor wrote the map maker's folder in one of the files (EB-179).
        const std::filesystem::path lookouts = maker.DataFolder() / "Missions" / "yard_LOP.ABI";
        const std::string rightly = Bytes(lookouts);
        WriteBytes(lookouts,
                   "// Lookout Point Include file for mission C:\\Users\\Ann\\MCG\\Data\\Missions\\yard_LOP.ABI\r\n");
        CHECK(Has(Run({"pack", name, "--author", "Wren"}).Text,
                  "an older editor wrote a folder of this computer in its files"));
        WriteBytes(lookouts, rightly);

        const nlohmann::json first =
            Run({"pack", name, "--author", "Wren, Alder", "--out", package.string(), "--json"}).Json();
        CHECK_EQ(first["version"], "1");
        CHECK_EQ(first["name"], "The Yard");
        CHECK_EQ(first["kind"], "match map");
        CHECK_EQ(first["authors"].dump(), R"(["Wren","Alder"])");
        CHECK(std::ranges::contains(first["needs"], "ComputerUnits"));

        // One whose record of it can't be written isn't made, and the record stays: the next would be another map's.
        const std::filesystem::path kept = maker.DataFolder() / "Missions" / "yard.package.json";
        const std::string record = Bytes(kept);
        CHECK(!record.empty());
        const std::string sentFirst = Bytes(package);
        const std::filesystem::path inTheWay = maker.DataFolder() / "Missions" / "yard.package.json.new";
        std::filesystem::create_directory(inTheWay);
        CHECK(Has(Run({"pack", name, "--out", package.string()}).Text, "yard.package.json can't be written.\n"));
        CHECK(Bytes(kept) == record);
        CHECK(Bytes(package) == sentFirst);
        std::filesystem::remove(inTheWay);
        // The briefing a single-player mission would have by its name isn't this map's.
        WriteBytes(maker.DataFolder() / "Missions" / "yard.txt", "Another's");

        // The next has the same author and id, and the version after; an earlier one is nobody's to add.
        const nlohmann::json second = Run({"pack", name, "--out", package.string(), "--json"}).Json();
        CHECK_EQ(second["version"], "2");
        CHECK_EQ(second["id"], first["id"]);
        CHECK_EQ(second["authors"], first["authors"]);
        CHECK(Has(Run({"pack", name, "--version", "1.5", "--out", package.string()}).Text,
                  "Version 2 is packed already"));

        const MCMapPackage::MCResult<MCMapPackage::MCPackage> read = MCMapPackage::Read(package);
        REQUIRE(read.has_value());

        for (const MCMapPackage::MCMapFile& file : read->Files)
        {
            packed.emplace(file.Path, std::string(file.Bytes.begin(), file.Bytes.end()));
            // Nothing of the map maker's computer.
            CHECK(!Has(packed[file.Path], maker.DataFolder().parent_path().filename().string()));
        }

        for (const std::string_view file :
             {"data/savegame/yard.mpk", "data/terrain/yard.elv", "data/terrain/yard.log.hd", "data/terrain/yard.tga.hd",
              "data/missions/yard.fit", "data/missions/yard_mp.abi", "data/missions/yard.mission.json",
              "data/missions/yard_own.abi", "data/missions/warriors/lookoutorders.abl", "data/missions/isyard.txt",
              "data/missions/cyard.txt", "data/missions/warriors/yardparams.fit"})
        {
            CHECK_EQ(packed.contains(std::string(file)) ? "" : file, "");
        }

        CHECK_EQ(std::ranges::count_if(packed, [](const auto& file)
                                       { return file.first.starts_with("data/missions/profiles/"); }),
                 1);
        CHECK(!packed.contains("data/missions/yard.package.json"));
        CHECK(!packed.contains("data/missions/yard.txt"));

        // The map maker has the files already: the package beside them is no matter.
        CHECK_EQ(Run({"add", package.string()}).Code, Done);
        // A unit runs a script that came with another map, as this one's does with its loose copy gone; whoever has this
        // map alone would lack it.
        std::filesystem::remove(lookout);
        const std::string lacking =
            "A unit runs the script \"LookoutOrders\", which isn't in Data\\Missions\\Warriors. "
            "If another map brought it, copy it there first.";
        CHECK_EQ(Run({"pack", name, "--out", (sent.Path() / "lacking.mcgmap").string()}).Text,
                 std::format("yard can't be packed. {}\n", lacking));
        CHECK_EQ(Run({"remove", name}).Code, Done);
        // The Save box takes a name that a package can't have.
        {
            MapDocument document;
            document.openMissions();
            REQUIRE(document.openMission(CString(name.c_str()), true));
            // A distribution file for the original game has the unit's script too, and what that and the map maker's own
            // part include; but the map's own files go by another name there.
            const auto listed = [&]
            {
                const std::expected<CString, std::string> scripts = unitScriptsToPack(*document.map, name.c_str());
                return scripts.has_value() ? std::string(*scripts) : scripts.error();
            };

            CHECK_EQ(listed(), lacking);
            WriteBytes(lookout, UnitScript("#include_ \"Watch.abi\"\n"));
            CHECK_EQ(listed(),
                     "data/missions/warriors/lookoutorders.abl includes data/missions/warriors/watch.abi, which "
                     "isn't there.");
            WriteBytes(lookout.parent_path() / "Watch.abi", "");
            WriteBytes(lookout.parent_path() / "Shared.abi", "");
            WriteBytes(ownPart, "#include \"data\\missions\\warriors\\Shared.abi\"\n" + std::string(OwnPart));
            CHECK_EQ(listed(), "data\\missions\\warriors\\lookoutorders.abl\n"
                               "data\\missions\\warriors\\watch.abi\n"
                               "data\\missions\\warriors\\shared.abi\n");
            WriteBytes(ownPart, "#include_ \"yard_VAR.abi\"\n" + std::string(OwnPart));
            CHECK_EQ(listed(), "data/missions/yard_own.abi includes data/missions/yard_var.abi, which can't go in a "
                               "package: a map's scripts may include files in data/missions/warriors/.");
            WriteBytes(ownPart, OwnPart);
            CHECK(Has(packMap(*document.map, "my yard", {.author = "Wren", .version = "1"}, package).error(),
                      "save my yard under another name first"));
        }

        // What's kept for the packages goes with the map.
        DaoDatabase database;
        database.Open(CString(maker.DatabasePath().c_str()));
        deleteMap(database, CString(name.c_str()));
        database.Close();
        CHECK(!std::filesystem::exists(maker.DataFolder() / "Missions" / "yard.package.json"));
        CHECK(!std::filesystem::exists(ownPart));
        // Another map's units may run it.
        CHECK(std::filesystem::exists(lookout));
    }

    // A friend's game, without the editor's own files.
    const MCEditorTestGame game("map-command-friend");
    game.TakeMapArchive();
    game.TakeUnitArchive();
    std::filesystem::remove_all(game.DatabasePath().parent_path());
    const std::filesystem::path folder = game.DataFolder().parent_path();
    CHECK_EQ(Run({"list"}).Text, "No maps are added: Maps has none.\n");
    const Ran added = Run({"add", package.string()});
    CHECK_EQ(added.Code, Done);
    CHECK(added.Text.starts_with("Added yard 2, The Yard by Wren and Alder, a match map\n"));
    CHECK(Run({"add", package.string()}).Text.starts_with("It was there already: yard 2"));
    CHECK_EQ(Run({"add", (sent.Path() / "none.mcgmap").string()}).Text,
             "none.mcgmap wasn't added. There's no such file.\n");
    CHECK_EQ(Run({"list"}).Text, "1 map added:\n  yard 2, The Yard by Wren and Alder, a match map: yard.mcgmap\n");
    const nlohmann::json listed = Run({"list", "--json"}).Json();
    CHECK_EQ(listed["maps"][0]["map"], name);
    CHECK_EQ(listed["maps"][0]["in the game"], true);

    const MCScratchFolder player("mc_editor_tests", "map-command-player");
    const MCAddedMaps::MCStarted started = MCAddedMaps::Start({.Game = folder, .User = player.Path()});
    REQUIRE_EQ(started.Files.size(), packed.size());

    for (const auto& [path, bytes] : packed)
    {
        std::string gamePath = path;
        std::ranges::replace(gamePath, '/', '\\');
        CHECK(Bytes(started.Files.at(gamePath)) == bytes);
    }

    // CHOOSE MAP lists it with its authors.
    {
        MCTestContextScope scope;
        scope.Context().SetFiles(std::make_unique<MCDiskFileSource>());
        MCFileSystem::SetGameRoot(folder);
        MCFileSystem::SetUserRoot(player.Path());
        MCFileSystem::SetAddedFiles(started.Files);
        MCAddedMaps::SetPlayed(started.Maps);
        const std::string savePath = std::exchange(SavePath, "data\\savegame\\");
        const std::vector<MCMatchMap> maps = MCMatchMaps();
        SavePath = savePath;
        MCAddedMaps::SetPlayed({});
        REQUIRE_EQ(maps.size(), size_t{1});
        CHECK_EQ(maps[0].File, name);
        CHECK_EQ(maps[0].By, "Wren and Alder");
        CHECK(maps[0].Listed);
    }

    CHECK(Run({"remove", "YARD"}).Text.starts_with("Removed yard 2"));
    CHECK_EQ(Run({"remove", name}).Text, "No map called yard is added.\n");
    CHECK(std::filesystem::is_empty(folder / "Maps"));
}

TEST_CASE("Map command: a damaged font isn't read past its end")
{
    CHECK(!PictureFont::read({}).has_value());

    // A font of one character, 2 wide and 2 tall, its right half set.
    std::vector<uint8_t> file = {1, 0, 0,  0, 1, 0, 0, 0, 2, 0, 0, 0, 255, 0,
                                 0, 0, 20, 0, 0, 0, 2, 0, 0, 0, 0, 9, 255, 9};
    const std::optional<PictureFont> font = PictureFont::read(file);
    REQUIRE(font.has_value());
    CHECK_EQ(font->width(std::string_view("\0\0", 2)), 4);
    int set = 0;
    font->draw(std::string_view("\0", 1),
               [&set](int32_t across, int32_t)
               {
                   CHECK_EQ(across, 1);
                   set++;
               });
    CHECK_EQ(set, 2);

    // Cut anywhere, or with any byte of its numbers changed to the largest.
    for (size_t size = 0; size < file.size(); size++)
    {
        CHECK(!PictureFont::read(std::span(file).first(size)).has_value());
    }

    constexpr size_t Numbers = 24;

    for (size_t i = 0; i < Numbers; i++)
    {
        std::vector<uint8_t> damaged = file;
        damaged[i] = 0xff;
        static_cast<void>(PictureFont::read(damaged));
    }
}

TEST_CASE("Map command: the game's --map becomes the map editor's program, every word of the command line with it")
{
    const MCScratchFolder scratch("mc_map_command_tests", "in place");
    const std::filesystem::path editor = scratch.Path() / "the editor";
    const std::filesystem::path seen = scratch.Path() / "seen";
    constexpr int EditorsCode = 7;
    constexpr int NotStarted = 9;
    WriteBytes(editor,
               std::format("#!/bin/sh\nprintf '%s:%s' \"$$\" \"$*\" > '{}'\nexit {}\n", seen.string(), EditorsCode));
    std::filesystem::permissions(editor, std::filesystem::perms::owner_all);
    const std::string words = OwnWords();
    const pid_t game = fork();
    REQUIRE(game >= 0);

    if (game == 0)
    {
        static_cast<void>(MCConsole::RunInPlace(editor));
        _exit(NotStarted);
    }

    int status = 0;
    REQUIRE(waitpid(game, &status, 0) == game);
    REQUIRE(WIFEXITED(status));
    CHECK_EQ(WEXITSTATUS(status), EditorsCode);
    CHECK_EQ(Bytes(seen), std::format("{}:{}", game, words));

    const auto gone = MCConsole::RunInPlace(scratch.Path() / "gone");
    REQUIRE(!gone.has_value());
    CHECK_EQ(gone.error(), static_cast<uint32_t>(ENOENT));
}
#endif
