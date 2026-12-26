// Port-only (Redux HD): the Objectives box and the box behind a row's More, apart from their windows (ObjectiveEdit.h),
// and in the window of the systems without MFC (window/ObjectiveBoxes.h). Built as EditorWriterTests.cpp is.
#ifndef _WIN32

#include "EditorWindowRun.h"

#include "../../MCEditor/EditorMap.h"
#include "../../MCEditor/EditorText.h"
#include "../../MCEditor/ObjectiveEdit.h"
#include "../../MCEditor/ObjectiveRowsLayout.h"
#include "mission/MCMissionSource.h"

#include <format>

#include <optional>
#include <string>
#include <vector>

namespace
{
    using namespace MCEditorWindowRun;

    /// <summary>A building and two units near the middle, where the view starts, and an objective about the building.</summary>
    constexpr std::string_view Mission = R"({
  "format": 1,
  "kind": "match",
  "title": "Mine",
  "description": "The plant.",
  "drop zones": { "team 1": [[176, 66], [182, 66], [188, 66]], "team 2": [[170, 290], [176, 290], [182, 290]] },
  "buildings": { "plant": { "type": "Processing Plant", "at": [180, 180] } },
  "units": {
    "car": { "type": "Sedan", "at": [192, 180], "side": "team 2", "orders": { "do": "none" } },
    "truck": { "type": "Sedan", "at": [192, 186], "side": "team 2", "orders": { "do": "none" } }
  },
  "objectives": {
    "team 1": [{ "do": "destroy buildings", "targets": ["plant"] }],
    "team 2": [{ "do": "destroy all enemies" }]
  }
}
)";

    constexpr POINT Car = {192, 180};
    constexpr POINT Truck = {192, 186};
    constexpr POINT Free = {186, 189};

    /// <summary>A game of its own with the map in it.</summary>
    struct OwnGame
    {
        explicit OwnGame(const char* name) : Game(name) { MakeOwnMap(Game, Mission); }

        MCEditorTestGame Game;
    };

    /// <summary>
    /// The same with the map open. The document is made after the game: the one that makes the map there takes the
    /// editor's shared parts with it as it goes.
    /// </summary>
    struct OpenMap : OwnGame
    {
        explicit OpenMap(const char* name) : OwnGame(name)
        {
            REQUIRE(Document.openMissions() != nullptr);
            REQUIRE(Document.openMission(CString(std::string(OwnMap).c_str()), true));
        }

        EditorMap& Map() { return *Document.map; }
        MapPick Pick(const POINT& cell)
        {
            const EditorObject* const object = Map().objectAtCell(cell.x, cell.y);
            MapPick pick{.objectId = object != nullptr ? object->id : 0, .point = cell};

            // An area's place is the world's.
            if (object == nullptr)
            {
                int32_t x = 0;
                int32_t y = 0;
                Map().cellToWorld(cell.x, cell.y, &x, &y);
                pick.point = {x, y};
            }

            return pick;
        }

        MapDocument Document;
    };

    std::string Text(const CString& text)
    {
        return text.GetString();
    }

    void PickIn(ObjectiveRowEdit& row, size_t field, const MapPick& pick)
    {
        row.fields()[field]->setPicked(pick);
    }
}

/// <summary>
/// A row offers what goes with its kind: a marker for a place, nothing for None; another kind is a new objective, and a
/// target's field shows once the one before it is set.
/// </summary>
TEST_CASE("Objectives box: a row has what its kind has")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    OpenMap open("objective-row");
    SideObjectivesEdit side(open.Map(), SideObjectivesEdit::TEAM_1);
    REQUIRE_EQ(side.count(), size_t{8});
    ObjectiveRowEdit& first = side.row(0);
    ObjectiveRowEdit& second = side.row(1);
    // The first row's list has no None, and it completes nothing before it.
    CHECK_EQ(first.kinds().size(), static_cast<size_t>(OBJECTIVE_COUNT));
    CHECK_EQ(second.kinds().size(), static_cast<size_t>(OBJECTIVE_COUNT) + 1);
    CHECK_EQ(second.kinds().front(), static_cast<int32_t>(OBJECTIVE_NONE));
    CHECK(!first.mayCompletePrevious());
    CHECK_EQ(first.kind(), static_cast<int32_t>(OBJECTIVE_DESTROY_BUILDINGS));
    CHECK_EQ(first.shownFields(), size_t{2});
    CHECK_EQ(Text(first.fields()[0]->text()), std::string("Processing Plant"));
    CHECK_EQ(first.fields()[1]->pickMode(), first.fields()[0]->pickMode());

    CHECK_EQ(second.kind(), static_cast<int32_t>(OBJECTIVE_NONE));
    CHECK(!second.mayBePrimary());
    CHECK(!second.mayHaveMarker());
    CHECK(!second.mayCompletePrevious());
    CHECK(!second.hasMore());
    CHECK(second.fields().empty());
    CHECK_EQ(second.shownFields(), size_t{0});

    second.chooseKind(OBJECTIVE_DESTROY_UNITS);
    CHECK_EQ(Text(second.description), std::string("Destroy Units"));
    CHECK(second.isPrimary() && second.mayBePrimary() && second.mayHaveMarker() && second.mayCompletePrevious());
    CHECK_EQ(second.shownFields(), size_t{1});
    PickIn(second, 0, {});
    CHECK_EQ(second.shownFields(), size_t{1});
    PickIn(second, 0, open.Pick(Car));
    CHECK_EQ(second.shownFields(), size_t{2});
    // One that's cleared takes the empty one after it along, but none that's set.
    second.fields()[0]->clear();
    CHECK_EQ(second.shownFields(), size_t{1});
    PickIn(second, 0, open.Pick(Car));
    PickIn(second, 1, open.Pick(Truck));
    CHECK_EQ(second.shownFields(), size_t{3});
    second.fields()[0]->clear();
    CHECK_EQ(second.shownFields(), size_t{3});

    // Its number has no field, and there's no place to mark.
    second.chooseKind(OBJECTIVE_DESTROY_ALL);
    CHECK(second.fields().empty());
    CHECK(!second.mayHaveMarker());
    CHECK_EQ(Text(second.take(open.Map())), std::string());
}

/// <summary>
/// OK takes every row before the map changes: a target that isn't set and two that are the same are refused, in the
/// original's words, and None takes an objective off the map.
/// </summary>
TEST_CASE("Objectives box: a refused row leaves the map as it was")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    OpenMap open("objective-side");
    EditorMap& map = open.Map();
    const size_t before = map.objectives.size();
    SideObjectivesEdit side(map, SideObjectivesEdit::TEAM_1);
    ObjectiveRowEdit& second = side.row(1);
    CHECK_EQ(Text(side.otherRowsText()), std::string("Objectives 5 to 8"));
    side.showOtherRows();
    CHECK_EQ(side.firstShown(), size_t{4});
    CHECK_EQ(Text(side.otherRowsText()), std::string("Objectives 1 to 4"));
    side.showRowsWith(1);
    CHECK(side.isShown(3));
    CHECK(!side.isShown(4));

    second.chooseKind(OBJECTIVE_DESTROY_UNITS);
    CHECK_EQ(Text(second.take(map)), std::string("\"Units\" isn't valid."));
    PickIn(second, 0, open.Pick(Car));
    PickIn(second, 1, open.Pick(Car));
    CHECK_EQ(Text(second.take(map)), std::string("No two parameters can be the same. Change either parameter 1 or 2."));
    CHECK_EQ(map.objectives.size(), before);

    PickIn(second, 1, open.Pick(Truck));
    second.description = "Stop them";
    second.setPrimary(false);
    second.completesPrevious = true;
    side.row(2).chooseKind(OBJECTIVE_MOVE_TO_AREA);
    CHECK_EQ(Text(side.row(2).take(map)), std::string("\"Location\" isn't valid."));
    PickIn(side.row(2), 0, open.Pick(Free));

    for (size_t row = 0; row < side.count(); row++)
    {
        CHECK_EQ(Text(side.row(row).take(map)), std::string());
    }

    CHECK(side.put());
    REQUIRE_EQ(map.objectives.size(), before + 2);
    // Another box finds them, and changes nothing when nothing is changed in it.
    SideObjectivesEdit again(map, SideObjectivesEdit::TEAM_1);
    CHECK_EQ(Text(again.row(1).description), std::string("Stop them"));
    CHECK(!again.row(1).isPrimary());
    CHECK(again.row(1).completesPrevious);
    CHECK_EQ(again.row(1).shownFields(), size_t{3});
    CHECK_EQ(Text(again.row(2).take(map)), std::string());
    CHECK_EQ(again.row(2).kind(), static_cast<int32_t>(OBJECTIVE_MOVE_TO_AREA));
    CHECK(!again.put());

    SideObjectivesEdit last(map, SideObjectivesEdit::TEAM_1);
    last.row(1).chooseKind(OBJECTIVE_NONE);
    CHECK_EQ(Text(last.row(1).take(map)), std::string());
    CHECK(last.put());
    CHECK_EQ(map.objectives.size(), before + 1);
}

/// <summary>
/// More offers what goes with the kind and the choices made: what it doesn't is kept as it was, and a time that is none
/// changes nothing.
/// </summary>
TEST_CASE("Objectives box: More takes what its objective has")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    const OpenMap open("objective-more");
    using Setting = ObjectiveMoreEdit::Setting;
    Objective units(OBJECTIVE_DESTROY_ENEMIES);
    units.primary = false;
    ObjectiveMoreEdit more(units, false);
    CHECK_EQ(Text(more.title()), std::string("Destroy Enemies"));
    CHECK(more.offers(Setting::Number));
    CHECK(more.offers(Setting::UnitType));
    CHECK(more.offers(Setting::Reward));
    CHECK(more.offers(Setting::EndsWithPrimaries));
    CHECK(!more.offers(Setting::Radius));
    CHECK(!more.offers(Setting::Force));
    CHECK(more.unitType.IsEmpty());
    more.number = "2";
    more.reward = "1500";
    more.timeLimit = "10:75";
    more.endsWithPrimaries = true;
    CHECK(!more.save());
    CHECK_EQ(units.reward, 0);
    more.timeLimit = "10:30";
    CHECK(more.save());
    CHECK_EQ(units.timeLimit, 630);
    CHECK_EQ(units.reward, 1500);
    CHECK_EQ(units.count, 2);
    CHECK(units.endsWithPrimaries);
    // Those that withdrew count, until it's about a type of unit.
    CHECK(more.offers(Setting::Withdrawn));
    REQUIRE(!more.unitTypes().empty());
    more.unitType = more.unitTypes().front();
    CHECK(!more.offers(Setting::Withdrawn));
    more.withdrawnCount = true;
    CHECK(more.save());
    CHECK(!units.withdrawnCount);
    CHECK_EQ(Text(ObjectiveMoreEdit(units, false).unitType), Text(more.unitTypes().front()));
    CHECK_EQ(Text(ObjectiveMoreEdit(units, false).timeLimit), std::string("10:30"));

    // A match has neither rewards nor types, nor allies to choose.
    const ObjectiveMoreEdit match(units, true);
    CHECK(!match.offers(Setting::UnitType));
    CHECK(!match.offers(Setting::Reward));
    CHECK_EQ(match.forces().size() + 1, more.forces().size());

    Objective area(OBJECTIVE_MOVE_TO_AREA);
    ObjectiveMoreEdit place(area, false);
    const std::string radius = Text(place.radius);
    CHECK(place.offers(Setting::Radius));
    CHECK(!place.offers(Setting::EndsWithPrimaries));
    CHECK(!place.offers(Setting::Clear));
    place.who = place.movers().back().value;
    CHECK(place.offers(Setting::Clear));
    place.radius = "";
    CHECK(place.save());
    CHECK_EQ(Text(ObjectiveMoreEdit(area, false).radius), radius);
    CHECK_EQ(ObjectiveMoreEdit(area, false).who, place.who);
    // One about the allies, whom a match hasn't.
    static_cast<AreaParameter&>(*area.parameters[0]).who = MCObjectiveMover::AllAllies;
    CHECK(ObjectiveMoreEdit(area, false).offers(Setting::Clear));
    CHECK(!ObjectiveMoreEdit(area, true).offers(Setting::Clear));
}

/// <summary>
/// The box in the window puts the same objectives on the map as its rows do: chosen, typed, ticked, picked on the map, and
/// set in More; and the map is saved with them.
/// </summary>
TEST_CASE_ISOLATED("Objectives box: objectives made in the window are saved as the rows' own")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    std::map<std::string, std::string> byWindow;

    {
        const MCEditorTestGame game("objective-window");
        MakeOwnMap(game, Mission);
        const std::map<std::string, std::string> before = FilesOf(game);
        RunWindow(game,
                  std::format("menu File > Open...\n"
                              "type {0}\n"
                              "key Enter\n"
                              "menu Mission > Objectives - Team 1\n"
                              "expect text #caption Objectives - Team 1\n"
                              "expect class #row-0-marker-box check\n"
                              "expect class #row-0-previous-box off\n"
                              "expect class #row-1-more off\n"
                              "expect text #row-0-value-0 Processing Plant\n"
                              "choose #row-1-kind-box Destroy Units\n"
                              "expect value #row-1-description-box Destroy Units\n"
                              "answer ok\n"
                              "click \"OK\"\n"
                              "expect message \"Units\" isn't valid.\n"
                              "click #row-1-value-0-box\n"
                              "expect status Click a unit\n"
                              "click cell {1},{2}\n"
                              "expect text #row-1-value-0 Sedan\n"
                              // The next target's line is under it, and goes with it.
                              "expect class #row-1-value-1 field\n"
                              "click #row-1-value-0 right\n"
                              "expect class #row-1-value-1 hidden\n"
                              "click #row-1-value-0-box\n"
                              "click cell {1},{2}\n"
                              "click #row-1-value-1-box\n"
                              "click cell {3},{4}\n"
                              "click #row-1-description-box\n"
                              "key Cmd+A\n"
                              "type Stop them\n"
                              "click #row-1-primary-box\n"
                              "click #row-1-previous-box\n"
                              "click #row-1-more\n"
                              "expect text #caption Destroy Units\n"
                              "expect class #reward-box off\n"
                              "click #number-box\n"
                              "type 1\n"
                              "click #time-limit-box\n"
                              "type 1x\n"
                              "answer ok\n"
                              "key Enter\n"
                              "expect message time limit is 1 to 999 minutes\n"
                              "key Cmd+A\n"
                              "type 12\n"
                              "click #ends-box\n"
                              "key Enter\n"
                              "expect text #row-1-settings Time Limit: 12 min\n"
                              "choose #row-2-kind-box Move to Area\n"
                              "click #row-2-value-0-box\n"
                              "click cell {5},{6}\n"
                              "click #others\n"
                              "expect text #others Objectives 1 to 4\n"
                              "expect class #row-1-more off\n"
                              "click \"OK\"\n"
                              "key Cmd+S\n"
                              "menu Mission > Objectives - Team 2\n"
                              "expect text #caption Objectives - Team 2\n"
                              "click \"Cancel\"\n",
                              OwnMap, Car.x, Car.y, Truck.x, Truck.y, Free.x, Free.y),
                  "message: \"Units\" isn't valid.\n"
                  "message: An objective's time limit is 1 to 999 minutes, or 0 for none.\n");
        byWindow = FilesOf(game);
        CHECK(byWindow != before);
    }

    OpenMap open("objective-rows");
    EditorMap& map = open.Map();
    SideObjectivesEdit side(map, SideObjectivesEdit::TEAM_1);
    ObjectiveRowEdit& second = side.row(1);
    second.chooseKind(OBJECTIVE_DESTROY_UNITS);
    PickIn(second, 0, open.Pick(Car));
    PickIn(second, 1, open.Pick(Truck));
    second.description = "Stop them";
    second.setPrimary(false);
    second.completesPrevious = true;
    ObjectiveMoreEdit more(second.objective(), true);
    more.number = "1";
    more.timeLimit = "12";
    more.endsWithPrimaries = true;
    REQUIRE(more.save());
    side.row(2).chooseKind(OBJECTIVE_MOVE_TO_AREA);
    PickIn(side.row(2), 0, open.Pick(Free));

    for (size_t row = 0; row < side.count(); row++)
    {
        REQUIRE_EQ(Text(side.row(row).take(map)), std::string());
    }

    REQUIRE(side.put());
    REQUIRE(open.Document.saveAll(open.Game.MapPath(OwnMap), true));
    CHECK_EQ(DifferentFiles(byWindow, FilesOf(open.Game)), "");
}

/// <summary>
/// Windows' box, whose arithmetic is apart from its windows: a row is as high as its targets' lines, and the box as its
/// rows, which scroll once the screen has no room for more.
/// </summary>
TEST_CASE("Editor window: the objectives' rows on Windows are as high as their targets need")
{
    using namespace ObjectiveRowsLayout;

    // The template's row, with one target or none.
    CHECK_EQ(rowHeight(1, false), LEAST_HEIGHT);
    CHECK_EQ(rowHeight(1, true), LEAST_HEIGHT);
    CHECK_EQ(settingsTop(1), 30);
    CHECK_EQ(rowHeight(2, false), 44);
    CHECK_EQ(rowHeight(2, true), 56);
    CHECK_EQ(rowHeight(3, false), 62);
    CHECK_EQ(rowHeight(3, true), 74);

    constexpr int32_t Gap = 8;
    constexpr int32_t Room = 400;
    const std::vector<int32_t> least(SideObjectivesEdit::ROWS_SHOWN, LEAST_HEIGHT);
    const Rows few = placeRows(least, Gap, Room);
    // The room the template's box has for its rows.
    CHECK_EQ(few.height, 176);
    CHECK_EQ(few.shown, few.height);
    CHECK(!few.scrolls());
    CHECK_EQ(few.scrolledBy(Room), 0);
    CHECK(placeRows({}, Gap, Room).tops.empty());

    const std::vector<int32_t> uneven = {74, 38, 56, 38};
    CHECK(placeRows(uneven, Gap, Room).tops == std::vector<int32_t>({0, 82, 128, 192}));

    const std::vector<int32_t> all(SideObjectivesEdit::ROWS_SHOWN, 74);
    CHECK(!placeRows(all, Gap, 320).scrolls());
    const Rows many = placeRows(all, Gap, 200);
    CHECK(many.scrolls());
    CHECK_EQ(many.height, 320);
    CHECK_EQ(many.shown, 200);
    CHECK_EQ(many.scrolledBy(-1), 0);
    CHECK_EQ(many.scrolledBy(1000), 120);

    // No further than it takes, and what is in view stays.
    CHECK_EQ(scrollToShow(many, 0, 10, 24), 0);
    CHECK_EQ(scrollToShow(many, 0, 246, 320), 120);
    CHECK_EQ(scrollToShow(many, 120, 164, 178), 120);
    CHECK_EQ(scrollToShow(many, 120, 82, 100), 82);
    // Of what is higher than the box, the top.
    CHECK_EQ(scrollToShow(many, 0, 20, 320), 20);

    constexpr int32_t ScreenTop = 0;
    constexpr int32_t ScreenBottom = 1040;
    CHECK_EQ(boxTop(300, 700, ScreenTop, ScreenBottom), 300);
    CHECK_EQ(boxTop(300, 800, ScreenTop, ScreenBottom), 240);
    CHECK_EQ(boxTop(300, 1040, ScreenTop, ScreenBottom), 0);
    CHECK_EQ(boxTop(300, 1100, ScreenTop, ScreenBottom), 0);
    CHECK_EQ(boxTop(-20, 1100, ScreenTop, ScreenBottom), -20);
}

#endif
