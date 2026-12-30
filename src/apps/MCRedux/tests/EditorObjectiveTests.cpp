// Port-only (Redux HD; the workspace's SPEC-mission-files.md): the objectives the map editor writes, each won and lost in
// a match map's preview (main/MCPreviewMap.h), where the script runs as its match's host runs it. Built as
// MissionFileTests.cpp is.
#ifndef _WIN32

#include "EditorPlayedMap.h"

#include "../../MCEditor/GroupAction.h"
#include "../../MCEditor/MapDelete.h"
#include "../../MCEditor/MissionEvents.h"
#include "../../MCEditor/MissionEventsEdit.h"
#include "../../MCEditor/Objective.h"
#include "../../MCEditor/ObjectiveSettings.h"
#include "../../MCEditor/Parameter.h"
#include "../../MCEditor/SalvageRecord.h"

#include "gui/MCGuiGlobals.h"
#include "main/MCMissionGlobals.h"
#include "mission/MCEventSentence.h"
#include "mission/MCScenario.h"
#include "object/MCObjectType.h"

#include <format>
#include <fstream>
#include <iterator>
#include <memory>
#include <optional>
#include <regex>
#include <sstream>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace
{
    using namespace MCEditorPlay;

    /// <summary>The time limit the tests' objectives have, and a little more than it.</summary>
    constexpr int32_t PastTheMinute = 63;

    /// <summary>A mission's objectives and what is there for them; the units stand where they are.</summary>
    constexpr std::string_view Named = R"({
  "format": 1,
  "kind": "match",
  "title": "Objectives",
  "description": "What stands on the map.",
  "drop zones": { "team 1": [[176, 66], [182, 66], [188, 66]], "team 2": [[170, 290], [176, 290], [182, 290]] },
  "buildings": {
    "plant 1": { "type": "Processing Plant", "at": [160, 250] },
    "plant 2": { "type": "Processing Plant", "at": [160, 230] },
    "depot 1": { "type": "Processing Plant", "at": [160, 200] },
    "depot 2": { "type": "Processing Plant", "at": [160, 180] },
    "hill": { "type": "Processing Plant", "at": [110, 200] }
  },
  "units": {
    "taker": { "type": "Bulldog", "at": [150, 200], "side": "team 1", "orders": { "do": "none" } },
    "guard 1": { "type": "Bulldog", "at": [100, 165], "side": "team 1", "orders": { "do": "none" } },
    "guard 2": { "type": "Bulldog", "at": [100, 185], "side": "team 1", "orders": { "do": "none" } },
    "prey 1": { "type": "Sedan", "at": [250, 100], "side": "team 2", "orders": { "do": "none" } },
    "prey 2": { "type": "Sedan", "at": [260, 100], "side": "team 2", "orders": { "do": "none" } },
    "prey 3": { "type": "Sedan", "at": [270, 100], "side": "team 2", "orders": { "do": "none" } }
  },
  "objectives": {
    "team 1": [
      { "do": "destroy all enemies" },
      { "do": "destroy units", "targets": ["prey 1", "prey 2", "prey 3"], "number": 2, "time limit": 1, "primary": false },
      { "do": "destroy buildings", "targets": ["plant 1", "plant 2"], "number": 1, "time limit": 1,
        "primary": false },
      { "do": "guard units", "targets": ["guard 1", "guard 2"], "number": 1, "time limit": 1, "primary": false },
      { "do": "capture buildings", "targets": ["depot 1", "depot 2"], "number": 1, "time limit": 1, "primary": false },
      { "do": "hold buildings", "targets": ["hill"], "time limit": 1, "primary": false },
      { "do": "let no enemy leave", "time limit": 1, "primary": false }
    ],
    "team 2": [{ "do": "destroy all enemies" }]
  }
}
)";

    /// <summary>
    /// As <see cref="Named"/>, about forces: team 1's two units stand in an area with an enemy near it, and one of them has
    /// an enemy's unit to take further off.
    /// </summary>
    constexpr std::string_view Forces = R"({
  "format": 1,
  "kind": "match",
  "title": "Objectives",
  "description": "What a force does.",
  "drop zones": { "team 1": [[176, 66], [182, 66], [188, 66]], "team 2": [[170, 290], [176, 290], [182, 290]] },
  "units": {
    "scout": { "type": "Bulldog", "at": [150, 200], "side": "team 1", "orders": { "do": "none" } },
    "second": { "type": "Bulldog", "at": [154, 204], "side": "team 1", "orders": { "do": "none" } },
    "prize": { "type": "Sedan", "at": [172, 200], "side": "team 2", "orders": { "do": "none" } },
    "lurker": { "type": "Sedan", "at": [150, 212], "side": "team 2", "orders": { "do": "none" } },
    "prey 1": { "type": "Sedan", "at": [250, 100], "side": "team 2", "orders": { "do": "none" } },
    "prey 2": { "type": "Sedan", "at": [260, 100], "side": "team 2", "orders": { "do": "none" } }
  },
  "objectives": {
    "team 1": [
      { "do": "destroy all enemies", "withdrawn count": true },
      { "do": "destroy enemies", "number": 2, "withdrawn count": true, "time limit": 1, "primary": false },
      { "do": "guard force", "number": 2, "withdrawn count": true, "time limit": 1, "primary": false },
      { "do": "guard force", "force": "enemies", "number": 2, "time limit": 1, "primary": false },
      { "do": "move to area", "at": [150, 200], "radius": 60, "who": "all units", "clear of enemies": true,
        "time limit": 1, "primary": false },
      { "do": "move to area", "at": [154, 204], "radius": 20, "complete previous": true, "time limit": 1, "primary": false },
      { "do": "capture units", "targets": ["prize"], "primary": false, "lost once primaries are won": true }
    ],
    "team 2": [{ "do": "destroy all enemies" }]
  }
}
)";

    /// <summary>A plant to destroy, then a depot to take: taken already as the plant falls, it counts then.</summary>
    constexpr std::string_view Turns = R"({
  "format": 1,
  "kind": "match",
  "title": "Objectives",
  "description": "One after the other.",
  "drop zones": { "team 1": [[176, 66], [182, 66], [188, 66]], "team 2": [[170, 290], [176, 290], [182, 290]] },
  "buildings": {
    "plant": { "type": "Processing Plant", "at": [160, 250] },
    "depot": { "type": "Processing Plant", "at": [160, 200] }
  },
  "units": {
    "taker": { "type": "Bulldog", "at": [150, 200], "side": "team 1", "orders": { "do": "none" } },
    "bystander": { "type": "Sedan", "at": [250, 100], "side": "team 2", "orders": { "do": "none" } }
  },
  "objectives": {
    "team 1": [
      { "do": "destroy buildings", "targets": ["plant"] },
      { "do": "capture buildings", "targets": ["depot"], "complete previous": true }
    ],
    "team 2": [{ "do": "destroy all enemies" }]
  }
}
)";

    /// <summary>A solo mission's kinds that a match has not: types of unit, and allies.</summary>
    constexpr std::string_view SoloKinds = R"({
  "format": 1,
  "kind": "solo",
  "title": "Objectives",
  "drop zones": [[176, 66], [182, 66], [188, 66]],
  "buildings": {
    "store": { "type": "Farmhouse", "at": [160, 200], "salvage": { "Laser": 4, "Machine Gun": 2 } },
    "gun": { "type": "Laser Turret", "at": [160, 240], "side": "enemy" }
  },
  "units": {
    "friend": { "type": "Bulldog", "at": [150, 200], "side": "allied" },
    "mech": { "type": "Mad Cat J", "at": [250, 100], "side": "enemy" },
    "truck": { "type": "Harasser", "at": [260, 100], "side": "enemy" }
  },
  "objectives": [
    { "do": "destroy enemies", "type": "Mad Cat", "number": 1, "reward": 700 },
    { "do": "guard force", "force": "allies", "type": "bulldog", "time limit": 5 },
    { "do": "destroy enemies", "type": "Harasser", "primary": false },
    { "do": "move to area", "at": [150, 200], "who": "all allies", "complete previous": true, "primary": false }
  ]
}
)";

    /// <summary>An event that names two of its mission's three objectives, in every way one can.</summary>
    constexpr std::string_view Numbered = R"({
  "format": 1,
  "kind": "solo",
  "title": "Objectives",
  "drop zones": [[176, 66], [182, 66], [188, 66]],
  "buildings": { "store": { "type": "Farmhouse", "at": [160, 200] } },
  "events": {
    "over": {
      "when": [{ "objective": 3, "is": "done" }, { "any of": [{ "not": { "objective": 2, "is": "failed" } }] }],
      "only if": { "objective": 3, "is": "failed" },
      "do": [{ "objective": 3, "is": "done" }, { "marker": 2, "at": [180, 180] }]
    }
  },
  "objectives": [
    { "do": "destroy buildings", "targets": ["store"] },
    { "do": "move to area", "at": [150, 150] },
    { "do": "decided by events", "primary": false }
  ]
}
)";

    /// <summary>The numbers <paramref name="map"/>'s events have for its objectives, in the order of its text.</summary>
    std::vector<int32_t> NumbersOf(EditorMap& map)
    {
        static const std::regex Number(R"re("(?:objective|marker)": (\d+))re");
        const std::string text = MCMissionText(missionOf(map));
        std::vector<int32_t> numbers;
        std::ranges::transform(std::sregex_iterator(text.begin(), text.end(), Number), std::sregex_iterator(),
                               std::back_inserter(numbers),
                               [](const std::smatch& found) { return std::stoi(found[1]); });
        return numbers;
    }

    /// <summary>The objectives of <paramref name="map"/> as its box's rows, none of them changed.</summary>
    std::vector<ObjectiveRow> RowsOf(const EditorMap& map)
    {
        std::vector<ObjectiveRow> rows;
        std::ranges::transform(map.objectives, std::back_inserter(rows), [](Objective* objective) -> ObjectiveRow
                               { return {.was = objective, .now = std::make_unique<Objective>(*objective)}; });
        return rows;
    }
}

/// <summary>
/// So many of what an objective names, a hill, and enemies kept in: each won in its own way, by the last one it takes or by
/// the end of its own minute.
/// </summary>
TEST_CASE_ISOLATED("game: an editor's objectives about what they name are won")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    const PlayedMission played = Start(Named);
    CHECK_EQ(Stand(), "........");
    // EB-176: 1998's save dropped an objective's own time limit and reward.
    CHECK_EQ(Scenario()->Objectives[2].TimeLeft, 60.0f);
    CHECK_EQ(Scenario()->Objectives[0].TimeLeft, -1.0f);
    Destroy(played.Unit("prey 1"));
    Destroy(played.Unit("guard 1"));
    Play(2);
    CHECK_EQ(Stand(), "........");
    Destroy(played.Unit("prey 3"));
    Destroy(played.Building("plant 2"));
    Capture(played, "taker", "depot 1");
    Play(20);
    CHECK(played.Building("depot 1")->IsCaptured() != 0);
    CHECK_EQ(Stand(), ".WW.W...");
    Capture(played, "guard 2", "hill");
    Play(PastTheMinute - 23);
    CHECK_EQ(Stand(), ".WWWWWW.");
}

/// <summary>
/// The same lost: by the minute, by too few being left, or by a unit that leaves. The guards' second unit gone, both the
/// buildings to take, and one enemy off the map.
/// </summary>
TEST_CASE_ISOLATED("game: an editor's objectives about what they name are lost")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    const PlayedMission played = Start(Named);
    Destroy(played.Unit("prey 1"));
    Destroy(played.Unit("guard 1"));
    Destroy(played.Building("depot 1"));
    Play(2);
    CHECK_EQ(Stand(), "........");
    Destroy(played.Unit("guard 2"));
    Destroy(played.Building("depot 2"));
    played.Unit("prey 2")->WithdrawAsHost();
    Play(2);
    CHECK_EQ(Stand(), "...LL.L.");
    Play(PastTheMinute - 5);
    CHECK_EQ(Stand(), ".LLLLLL.");
}

/// <summary>
/// Objectives about a force, an area and the objective before: enemies that withdrew counted, some of a force kept, all of
/// it in an area with no enemy near, and one that waits its turn.
/// </summary>
TEST_CASE_ISOLATED("game: an editor's objectives about forces and areas are won")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    const PlayedMission played = Start(Forces);
    Play(2);
    // The area to reach has been reached from the start, and waits for the one before it.
    CHECK_EQ(Stand(), "........");
    played.Unit("prey 1")->WithdrawAsHost();
    Destroy(played.Unit("prey 2"));
    Play(2);
    CHECK_EQ(Stand(), ".W......");
    Destroy(played.Unit("lurker"));
    Play(2);
    CHECK_EQ(Stand(), ".W..WW..");
    Capture(played, "scout", "prize");
    Play(25);
    CHECK(played.Unit("prize")->IsCaptured() != 0);
    CHECK_EQ(Stand(), ".W..WWW.");
    Play(PastTheMinute - 32);
    CHECK_EQ(Stand(), ".WWWWWW.");
}

/// <summary>The same lost, and one that is over once the primary objectives are won.</summary>
TEST_CASE_ISOLATED("game: an editor's objectives about forces and areas are lost")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    const PlayedMission played = Start(Forces);
    // One of the two is left out of the area.
    MCVector3D outside = played.Unit("prey 1")->Position;
    played.Unit("second")->SetPosition(outside);
    played.Unit("scout")->WithdrawAsHost();
    Play(2);
    CHECK_EQ(Stand(), "..L.....");

    // Then the prize leaves too: nothing says it can't be taken any more but the primary objective, won with it.
    for (const std::string_view enemy : {"prey 1", "prey 2", "lurker"})
    {
        Destroy(played.Unit(enemy));
    }

    Play(2);
    CHECK_EQ(Stand(), ".WLL....");
    played.Unit("prize")->WithdrawAsHost();
    Play(2);
    CHECK_EQ(Stand(), "WWLL..LL");
    Play(PastTheMinute - 7);
    CHECK_EQ(Stand(), "WWLLLLLL");
}

/// <summary>EB-174: "complete previous" did nothing for buildings, and for most of the other kinds.</summary>
TEST_CASE_ISOLATED("game: an editor's objective waits for the one before it")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    const PlayedMission played = Start(Turns);
    Capture(played, "taker", "depot");
    Play(20);
    CHECK(played.Building("depot")->IsCaptured() != 0);
    CHECK_EQ(Stand(), "...");
    Destroy(played.Building("plant"));
    Play(2);
    CHECK_EQ(Scenario()->Objectives[1].Status, MCScenarioObjective::Succeeded);
}

/// <summary>
/// The first of a side's objectives has none to wait for, once those before it are gone: its script waits neither for one
/// that isn't there nor for the other team's last, and it keeps its setting for an undo that brings them back.
/// </summary>
TEST_CASE_ISOLATED("Editor: a side's first objective waits for none")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    MCTestGame::OpenFastFiles();
    const MCEditorTestGame game("editor-first");
    const MCMissionReading reading = MCReadMission(Turns);
    MapDocument document;
    MakeMap(document, reading.Mission);
    REQUIRE_EQ(LinesOf(reading.Mistakes) + LinesOf(mistakesOnMap(*document.map, reading)), "");
    putMission(*document.map, reading.Mission);
    EditorMap& map = *document.map;
    Objective& second = **std::next(map.objectives.begin());
    REQUIRE(second.afterLastAction != 0);
    map.objectives.back()->afterLastAction = second.afterLastAction;
    const auto script = [&]
    {
        REQUIRE(document.saveAll(game.MapPath(PlayedMap), true));
        CHECK_EQ(MCEditorTestGame::Said(), "");
        std::ifstream file(game.DataFolder() / "Missions" / std::format("{}.ABL", PlayedMap), std::ios::binary);
        REQUIRE(file.is_open());
        return std::string{std::istreambuf_iterator<char>(file), {}};
    };

    const auto waitsFor = [](int32_t objective) { return std::format("if ((Objective_{}_Decided) AND ", objective); };
    const std::string whole = script();
    CHECK(whole.contains(waitsFor(0)));
    CHECK(!whole.contains(waitsFor(1)));
    map.loseObjective(*map.objectives.front());
    const std::string cut = script();
    CHECK(!cut.contains(waitsFor(-1)));
    CHECK(!cut.contains(waitsFor(0)));
    CHECK(second.afterLastAction != 0);
}

/// <summary>
/// A type of unit goes to the script as the number the game knows it by, the Mechs table's for a mech's variants; and
/// allies that move after another objective are the allies (EB-104: the player's force was checked).
/// </summary>
TEST_CASE_ISOLATED("Editor: a solo mission's objectives are about a type of unit and allies")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    const PlayedMission given = GiveMap(
        With(SoloKinds, "\"reward\": 700", "\"reward\": 700, \"description\": \"Burn the \\\"Mad Cat\\\"\\nat once\""));
    const std::string script = Written("zzorders.ABL");
    CHECK(script.contains("NumVehicleType(52,CLAN_FORCE,y)"));
    // (A reward is a solo mission's; EB-176.)
    CHECK(Written("zzorders.FIT").contains("l Points = 700"));
    // The game reads a name up to the next quote on its line.
    CHECK(Written("zzorders.FIT").contains("st Name = \"Burn the 'Mad Cat' at once\"\r\n"));
    CHECK(script.contains("NumVehicleType(405,ALLIED_FORCE,y)"));
    CHECK(script.contains("NumVehicleType(412,CLAN_FORCE,y)"));
    CHECK(script.contains("isWithinArea(ALLIED_FORCE"));
    CHECK(!script.contains("PLAYER_FORCE,aPoint"));

    // TedIds.csv has these two by the numbers of other vehicles.
    for (const auto& [type, number] : {std::pair("Sports Car", 447), std::pair("Salvage Rig", 476)})
    {
        const PlayedMission other =
            GiveMap(With(SoloKinds, "\"type\": \"Mad Cat\"", std::format("\"type\": \"{}\"", type)));
        CHECK(Written("zzorders.ABL").contains(std::format("NumVehicleType({},CLAN_FORCE,y)", number)));
    }

    CHECK_EQ(MistakesOf(With(SoloKinds, "\"type\": \"Mad Cat\"", "\"type\": \"Mad Cat J\"")),
             "16: destroy enemies: there is no \"Mad Cat J\" here: every variant counts, so \"Mad Cat\"\n");
    CHECK_EQ(MistakesOf(With(SoloKinds, "\"type\": \"Mad Cat\"", "\"type\": \"Mad Cta\"")),
             "16: destroy enemies: there is no \"Mad Cta\"; did you mean \"Mad Cat\"?\n");
}

/// <summary>
/// Any building that can be captured gives the parts its text names, once each however often the mission is saved (EB-106:
/// the writer stopped at the first).
/// </summary>
TEST_CASE_ISOLATED("Editor: a building's salvage is in its solo mission's script")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    constexpr int32_t Saves = 3;
    const PlayedMission given = GiveMap(SoloKinds, Saves);
    const std::string script = Written("zzorders_INIT.ABI");
    constexpr std::string_view Lasers = "setSalvage(Building_020133000,143,4);";
    const size_t lasers = script.find(Lasers);
    REQUIRE(lasers != std::string::npos);
    CHECK_EQ(script.find(Lasers, lasers + 1), std::string::npos);
    CHECK(script.contains("setSalvage(Building_020133000,105,2);"));
    CHECK(script.contains("setCaptureable(Building_020133000, TRUE);"));

    // One of the enemy's is no bay for its 'Mechs to go to (EB-224). Nobody's is one as in the original, but not theirs.
    constexpr std::string_view Bay = "MechBays[0]";
    CHECK(!script.contains(Bay));

    for (const auto& [side, name] : {std::pair(", \"side\": \"enemy\"", "Building"), std::pair("", "Mech_Bay")})
    {
        const std::string captured = With(With(SoloKinds, ", \"salvage\": { \"Laser\": 4, \"Machine Gun\": 2 }", side),
                                          R"("do": "destroy enemies", "type": "Harasser")",
                                          R"("do": "capture buildings", "targets": ["store"])");
        const PlayedMission taken = GiveMap(captured);
        const std::string starts = Written("zzorders_INIT.ABI");
        CHECK(starts.contains(std::format("setCaptureable({}_020133000, TRUE);", name)));
        CHECK(!starts.contains(Bay));
    }

    CHECK_EQ(MistakesOf(With(SoloKinds, "\"side\": \"enemy\"", "\"salvage\": { \"Laser\": 1 }")),
             "8: gun: a \"Laser Turret\" can't be captured, so it gives nothing\n");
    CHECK_EQ(MistakesOf(With(SoloKinds, "\"Laser\": 4", "\"Lasre\": 4")),
             "7: store: there is no weapon or sensor \"Lasre\"; did you mean \"Laser\"?\n");
    CHECK_EQ(MistakesOf(With(SoloKinds, "\"Laser\": 4", "\"Laser\": 256")),
             "7: buildings, store: \"Laser\" must be a whole number from 1 to 255\n");
}

/// <summary>
/// A solo mission's units to guard without a number: as 1998's script has it, the first alone, which the problems say.
/// </summary>
TEST_CASE_ISOLATED("Editor: a solo mission's units to guard without a number are named as a problem")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    constexpr std::string_view First = "\"do\": \"destroy enemies\", \"type\": \"Mad Cat\", \"number\": 1";
    const auto firstUnits = [&](const char* guard)
    {
        const MCEditorTestGame game("editor-play");
        const MCMissionReading reading = MCReadMission(With(SoloKinds, First, guard));
        MapDocument document;
        MakeMap(document, reading.Mission);
        REQUIRE_EQ(LinesOf(reading.Mistakes) + LinesOf(mistakesOnMap(*document.map, reading)), "");
        putMission(*document.map, reading.Mission);
        return mapFactsOf(*document.map, nullptr).FirstUnitObjectives;
    };

    CHECK((firstUnits("\"do\": \"guard units\", \"targets\": [\"friend\", \"mech\"]") ==
           std::vector<std::string>{"Guard Units"}));
    CHECK(firstUnits("\"do\": \"guard units\", \"targets\": [\"friend\", \"mech\"], \"number\": 2").empty());
    CHECK(firstUnits("\"do\": \"guard units\", \"targets\": [\"friend\"]").empty());
}

/// <summary>
/// 1998's "Destroy All Enemies" of an old map may have a number: it stays with those that withdrew counted. A force to
/// guard without a number is lost with its first unit, one with a number once fewer are left.
/// </summary>
TEST_CASE_ISOLATED("Editor: a number of all the enemies stays when those that withdrew count")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    const MCEditorTestGame game("editor-play");
    const MCMissionReading reading = MCReadMission(With(
        SoloKinds, "\"do\": \"guard force\", \"force\": \"allies\", \"type\": \"bulldog\"", "\"do\": \"guard force\""));
    MapDocument document;
    MakeMap(document, reading.Mission);
    putMission(*document.map, reading.Mission);
    auto* const all = new Objective(OBJECTIVE_DESTROY_ALL);
    static_cast<NumberParameter&>(*all->parameters[0]).value = 2;
    all->withdrawnCount = true;
    REQUIRE(document.map->addObjective(all));
    REQUIRE(document.saveAll(game.MapPath(PlayedMap), true));
    std::ifstream file(game.DataFolder() / "Missions" / std::format("{}.ABL", PlayedMap), std::ios::binary);
    REQUIRE(file.is_open());
    const std::string script{std::istreambuf_iterator<char>(file), {}};
    CHECK(script.contains("if (NumDead(CLAN_FORCE) + NumWithdrawn(CLAN_FORCE) >= 2) then"));
    CHECK(script.contains("if (NumDead(PLAYER_FORCE) >= 1) then"));
}

/// <summary>A deleted mission's salvage goes with it: no other row's delete takes it.</summary>
TEST_CASE_ISOLATED("Editor: a deleted solo mission leaves no salvage in the database")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    const MCEditorTestGame game("editor-play");
    const MCMissionReading reading = MCReadMission(SoloKinds);
    MapDocument document;
    MakeMap(document, reading.Mission);
    putMission(*document.map, reading.Mission);
    const auto salvageRows = [&document]
    {
        SalvageRecord rows(&document.database);
        rows.Open(dbOpenDynaset, nullptr, 0);
        int32_t count = 0;

        for (; !rows.IsEOF(); rows.MoveNext())
        {
            count++;
        }

        return count;
    };

    const int32_t before = salvageRows();
    REQUIRE(document.saveAll(game.MapPath(PlayedMap), true));
    CHECK_EQ(salvageRows(), before + 2);
    deleteMap(document.database, CString(std::string(PlayedMap).c_str()));
    CHECK_EQ(salvageRows(), before);
}

/// <summary>
/// An objective about more units than the map has, as one is once a unit is taken off, is a problem of the map's: its text
/// stays one the editor opens.
/// </summary>
TEST_CASE_ISOLATED("Editor: an objective about more units than a solo mission has is named")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    const MCEditorTestGame game("editor-play");
    const MCMissionReading reading = MCReadMission(With(SoloKinds, "\"number\": 1", "\"number\": 2"));
    MapDocument document;
    MakeMap(document, reading.Mission);
    REQUIRE_EQ(LinesOf(mistakesOnMap(*document.map, reading)), "");
    putMission(*document.map, reading.Mission);
    const MCMapFacts facts = mapFactsOf(*document.map, nullptr);
    REQUIRE_EQ(facts.ShortObjectives.size(), 1u);
    CHECK_EQ(facts.ShortObjectives.front().Name, "Destroy Enemies");
    CHECK_EQ(facts.ShortObjectives.front().Wanted, 2);
    CHECK_EQ(facts.ShortObjectives.front().There, 1);
    CHECK(facts.FirstUnitObjectives.empty());
    CHECK_EQ(LinesOf(MCReadMission(MCMissionText(missionOf(*document.map))).Mistakes), "");
}

/// <summary>
/// The script asks a side for as many primary objectives as it has: for none of a side that has none, which then wins
/// however it plays. That is told, and the save goes on.
/// </summary>
TEST_CASE_ISOLATED("Editor: a side without a primary objective is told of, as the mission's script counts them")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    const MCEditorTestGame game("editor-play");
    MapDocument document;
    const auto putOn = [&document](std::string_view text)
    {
        const MCMissionReading reading = MCReadMission(text);
        REQUIRE_EQ(LinesOf(reading.Mistakes), "");
        MakeMap(document, reading.Mission);
        putMission(*document.map, reading.Mission);
    };

    const auto told = [&document]
    {
        std::string sentences;

        for (const MCMapProblem& problem : MCMapProblemsOf(mapFactsOf(*document.map, nullptr)))
        {
            CHECK(problem.Kind != MCMapProblemKind::NoPrimary || !MCStopsSave(problem.Kind));
            sentences += problem.Kind == MCMapProblemKind::NoPrimary ? problem.Sentence + "\n" : "";
        }

        return sentences;
    };

    const auto script = [&]
    {
        REQUIRE(document.saveAll(game.MapPath(PlayedMap), true));
        std::ifstream file(game.DataFolder() / "Missions" / std::format("{}.ABL", PlayedMap), std::ios::binary);
        REQUIRE(file.is_open());
        return std::string{std::istreambuf_iterator<char>(file), {}};
    };

    constexpr std::string_view Plant = R"("targets": ["plant"])";
    constexpr std::string_view Depot = R"("targets": ["depot"])";
    constexpr std::string_view All = R"("do": "destroy all enemies")";
    const auto secondary = [](std::string_view objective) { return std::format("{}, \"primary\": false", objective); };
    putOn(Turns);
    CHECK_EQ(told(), "");
    CHECK(script().contains("if ((VictoryLevel >= 2) AND (ClanVictoryLevel < 1)) then"));

    // One primary objective is enough.
    const std::string onePrimary = With(Turns, Plant, secondary(Plant));
    putOn(onePrimary);
    CHECK_EQ(told(), "");
    const std::string noPrimary = With(onePrimary, Depot, secondary(Depot));
    putOn(noPrimary);
    CHECK_EQ(told(), "Team 1 has no primary objective, so it wins whatever happens.\n");
    CHECK(script().contains("if ((VictoryLevel >= 0) AND (ClanVictoryLevel < 1)) then"));
    putOn(With(noPrimary, All, secondary(All)));
    CHECK_EQ(told(), "Team 1 has no primary objective, so it wins whatever happens.\n"
                     "Team 2 has no primary objective, so it wins whatever happens.\n");

    // One without its targets isn't in the script, so it isn't counted.
    putOn(With(Turns, All, secondary(All)));
    auto* const unset = new Objective(OBJECTIVE_DESTROY_UNITS);
    unset->side = MCMapSide::Team2;
    REQUIRE(document.map->addObjective(unset));
    CHECK_EQ(told(), "Team 2 has no primary objective, so it wins whatever happens.\n");
    CHECK(script().contains("if ((VictoryLevel >= 2) AND (ClanVictoryLevel < 0)) then"));

    // One that an event decides counts as any other.
    constexpr std::string_view Buildings = R"("targets": ["store"])";
    constexpr std::string_view Area = R"("at": [150, 150])";
    const std::string byEvents = With(With(With(Numbered, Buildings, secondary(Buildings)), Area, secondary(Area)),
                                      R"("decided by events", "primary": false)", R"("decided by events")");
    putOn(byEvents);
    CHECK_EQ(told(), "");
    putOn(With(byEvents, R"("decided by events")", R"("decided by events", "primary": false)"));
    CHECK_EQ(told(), "This mission has no primary objective, so the player wins whatever happens.\n");
}

/// <summary>
/// What the Objectives box shows of an objective under its row, in the words of the text, and what its More takes as a time
/// limit. (The boxes are Windows' own.)
/// </summary>
TEST_CASE("Editor: an objective's settings are one line in the text's words")
{
    CHECK_EQ(objectiveSettingsText(Objective()), "");
    CHECK_EQ(objectiveSettingsText(Objective(OBJECTIVE_NONE)), "");
    CHECK_EQ(std::string(Objective(OBJECTIVE_NONE).name), "None");
    CHECK_EQ(objectiveSettingsText(Objective(OBJECTIVE_DESTROY_ALL)), "");

    Objective force(OBJECTIVE_GUARD_FORCE);
    CHECK_EQ(objectiveSettingsText(force), "Force: Own");
    CHECK_EQ(objectiveSettingsText(Objective(OBJECTIVE_KEEP_ENEMIES)), "Number: 1");
    force.force = MCObjectiveForce::Allies;
    force.count = 2;
    force.unitType = "Mad Cat";
    force.timeLimit = 630;
    force.reward = 5000;
    force.primary = false;
    force.endsWithPrimaries = true;
    CHECK_EQ(objectiveSettingsText(force),
             "Force: Allies, Number: 2, Unit Type: Mad Cat, Time Limit: 10:30 min, Reward: 5000 RP, "
             "Lost Once Primaries Are Won");

    Objective area(OBJECTIVE_MOVE_TO_AREA);
    auto& place = static_cast<AreaParameter&>(*area.parameters[0]);
    CHECK_EQ(objectiveSettingsText(area), "Who: One Unit");
    place.who = MCObjectiveMover::AllUnits;
    place.clearOfEnemies = true;
    CHECK_EQ(objectiveSettingsText(area), "Who: All Units, Clear of Enemies");

    for (const auto& [typed, seconds] : {std::pair("", 0), std::pair(" ", 0), std::pair("0", 0), std::pair("1", 60),
                                         std::pair(" 999 ", 59940), std::pair("10:30", 630)})
    {
        CHECK_EQ(objectiveTimeOf(typed).value_or(-1), seconds);
    }

    for (const char* const typed : {"1000", "-1", "0:30", "ten", "1.5", "99999999999"})
    {
        CHECK(!objectiveTimeOf(typed).has_value());
    }
}

/// <summary>What a row of the box leaves that doesn't go together is put right as it is kept.</summary>
TEST_CASE("Editor: an objective's settings that don't go together are settled")
{
    Objective units(OBJECTIVE_DESTROY_UNITS);
    units.count = 3;
    units.endsWithPrimaries = true;

    for (int32_t i = 0; i < 2; i++)
    {
        static_cast<TargetParameter&>(*units.parameters[i]).objectId = 1;
    }

    settleObjective(units, true);
    CHECK_EQ(units.count, 2);
    CHECK(!units.endsWithPrimaries);

    // An old one to guard units stays as it plays; a new one guards all it names.
    Objective guards(OBJECTIVE_GUARD_UNITS);
    static_cast<TargetParameter&>(*guards.parameters[0]).objectId = 1;
    static_cast<TargetParameter&>(*guards.parameters[2]).objectId = 1;
    settleObjective(guards, false);
    CHECK_EQ(guards.count, 0);
    settleObjective(guards, true);
    CHECK_EQ(guards.count, 2);

    Objective enemies(OBJECTIVE_DESTROY_ENEMIES);
    enemies.count = 3;
    enemies.withdrawnCount = true;
    settleObjective(enemies, true);
    CHECK_EQ(enemies.count, 3);
    CHECK(enemies.withdrawnCount);
    enemies.unitType = "Mad Cat";
    settleObjective(enemies, false);
    CHECK(!enemies.withdrawnCount);
}

/// <summary>
/// A building cut with the objective about it: the events stay about the objectives they were about, whose numbers are lower
/// now, and an undo brings the numbers back.
/// </summary>
TEST_CASE("Editor: a cut that takes an objective leaves the events about the others")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    const MCEditorTestGame game("editor-numbered");
    const MCMissionReading reading = MCReadMission(Numbered);
    MapDocument document;
    MakeMap(document, reading.Mission);
    REQUIRE_EQ(LinesOf(reading.Mistakes) + LinesOf(mistakesOnMap(*document.map, reading)), "");
    putMission(*document.map, reading.Mission);
    EditorMap& map = *document.map;
    const std::vector<int32_t> before = {3, 2, 3, 3, 2};
    const std::vector<int32_t> lower = {2, 1, 2, 2, 1};
    CHECK(NumbersOf(map) == before);
    EditorObject* const store = map.objectCoveringCell(160, 200);
    REQUIRE(store != nullptr);
    GroupAction cut("Cut", &map, true);
    cut.recordObject(*store);
    REQUIRE(cut.takeOff());
    CHECK_EQ(map.objectives.size(), size_t{2});
    CHECK(NumbersOf(map) == lower);

    // The box's events changed meanwhile and that undone: their old numbers are for the objectives there were.
    EventsAction change("Events", map);
    REQUIRE(cut.undo());
    CHECK(NumbersOf(map) == before);
    REQUIRE(change.undo());
    CHECK(NumbersOf(map) == before);
    REQUIRE(cut.redo());
    CHECK(NumbersOf(map) == lower);
    CHECK(eventMistakes(map).empty());
    static_cast<void>(MCEditorTestGame::Said());
}

/// <summary>
/// What the Objectives box's OK does to a mission with events: a row emptied before those they name moves the numbers with
/// them, one they name is said to be gone, and a box left as it was changes nothing.
/// </summary>
TEST_CASE("Editor: the objectives box's rows keep the events about their objectives")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    const MCEditorTestGame game("editor-rows");
    const MCMissionReading reading = MCReadMission(Numbered);
    MapDocument document;
    MakeMap(document, reading.Mission);
    REQUIRE_EQ(LinesOf(reading.Mistakes) + LinesOf(mistakesOnMap(*document.map, reading)), "");
    putMission(*document.map, reading.Mission);
    EditorMap& map = *document.map;
    const std::string written = MCMissionText(missionOf(map));
    CHECK(!putObjectives(map, RowsOf(map)));
    CHECK_EQ(MCMissionText(missionOf(map)), written);

    // Its settings changed, each stays in its place.
    std::vector<ObjectiveRow> rows = RowsOf(map);
    rows[1].now->timeLimit = 60;
    CHECK(putObjectives(map, std::move(rows)));
    CHECK((NumbersOf(map) == std::vector<int32_t>{3, 2, 3, 3, 2}));
    CHECK_EQ((*std::next(map.objectives.begin()))->timeLimit, 60);

    rows = RowsOf(map);
    rows[0].now = nullptr;
    rows.push_back({.now = std::make_unique<Objective>(OBJECTIVE_DESTROY_ALL)});
    rows.back().now->side = map.objectives.front()->side;
    CHECK(putObjectives(map, std::move(rows)));
    CHECK_EQ(map.objectives.size(), size_t{3});
    CHECK((NumbersOf(map) == std::vector<int32_t>{2, 1, 2, 2, 1}));
    CHECK(eventMistakes(map).empty());

    rows = RowsOf(map);
    rows[1].now = nullptr;
    CHECK(putObjectives(map, std::move(rows)));
    const std::vector<std::string> mistakes = eventMistakes(map);
    CHECK_EQ(mistakes.size(), size_t{3});
    CHECK(std::ranges::all_of(mistakes,
                              [](const std::string& mistake) { return mistake.contains("its objective is gone"); }));
}

/// <summary>
/// Two objectives that name one unit: 1998's row for the first asks for a lance the unit isn't in, so it was won with the
/// unit alive. Both ask for all of theirs now, by their lances where those have no other unit.
/// </summary>
TEST_CASE_ISOLATED("Editor: solo objectives that name the same unit each ask for all of theirs")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    constexpr std::string_view First = R"("do": "destroy enemies", "type": "Mad Cat", "number": 1, "reward": 700)";
    constexpr std::string_view Third = R"("do": "destroy enemies", "type": "Harasser", "primary": false)";
    const auto checksOf = [&](std::string_view first)
    {
        const std::string text = With(With(SoloKinds, First, first), Third,
                                      R"("do": "destroy units", "targets": ["truck"], "number": 1, "primary": false)");
        const PlayedMission given = GiveMap(text);
        std::istringstream script(Written("zzorders.ABL"));
        std::string checks;

        for (std::string line; std::getline(script, line);)
        {
            if (line.contains("NumDead(") || line.contains("(x >= "))
            {
                checks += line.substr(line.find("if"), line.rfind(" then") - line.find("if")) + "; ";
            }
        }

        return checks;
    };

    CHECK_EQ(checksOf(R"("do": "destroy units", "targets": ["mech", "truck"])"),
             "if (NumDead(ClanStar(0)) >= 1); if (NumDead(ClanStar(1)) >= 1); if (NumDead(ClanStar(1)) >= 1); ");
    // Either of them.
    CHECK_EQ(checksOf(R"("do": "destroy units", "targets": ["mech", "truck"], "number": 1)"),
             "if (x >= 1); if (NumDead(ClanStar(1)) >= 1); ");
    // The enemy's lances alone have a check of their own: an ally's number is another's there.
    CHECK_EQ(checksOf(R"("do": "destroy units", "targets": ["friend"], "number": 1)"),
             "if (x >= 1); if (NumDead(ClanStar(1)) >= 1); ");
}
#endif
