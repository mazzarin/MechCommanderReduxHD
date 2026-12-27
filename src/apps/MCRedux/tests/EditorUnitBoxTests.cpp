// Port-only (Redux HD): a unit's settings and orders, apart from their windows (UnitSettingsEdit.h, OrderEdit.h), and in the
// window of the systems without MFC (window/UnitBoxes.h). Built as EditorWriterTests.cpp is.
#ifndef _WIN32

#include "EditorWindowRun.h"

#include "../../MCEditor/EditorMap.h"
#include "../../MCEditor/MissionFile.h"
#include "../../MCEditor/MissionForceEdit.h"
#include "../../MCEditor/MissionStock.h"
#include "../../MCEditor/MoverObject.h"
#include "../../MCEditor/Objective.h"
#include "../../MCEditor/UndoList.h"
#include "../../MCEditor/UnitSettingsEdit.h"
#include "mission/MCMissionSource.h"

#include <format>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace
{
    using namespace MCEditorWindowRun;
    using SideChange = UnitSettingsEdit::SideChange;
    using At = UnitSettingsEdit::Refusal::At;

    /// <summary>A 'Mech with three orders, one after another unit's life, and two vehicles near the middle, where the view starts.</summary>
    constexpr std::string_view Mission = R"({
  "format": 1,
  "kind": "match",
  "title": "Mine",
  "description": "The cars.",
  "drop zones": { "team 1": [[176, 66], [182, 66], [188, 66]], "team 2": [[170, 290], [176, 290], [182, 290]] },
  "units": {
    "hunter": {
      "type": "Mad Cat A", "at": [180, 180], "side": "team 2",
      "orders": [
        { "do": "patrol loop", "path": [[174, 180], [180, 189]], "until": { "hit": true } },
        { "do": "destroy unit", "target": "truck" },
        { "do": "attack" }
      ]
    },
    "truck": { "type": "Harasser", "at": [192, 180], "side": "team 1", "orders": { "do": "none" } },
    "car": { "type": "Harasser", "at": [192, 186], "side": "team 1", "orders": { "do": "none" } }
  },
  "objectives": {
    "team 1": [{ "do": "destroy all enemies" }],
    "team 2": [{ "do": "destroy all enemies" }, { "do": "destroy units", "targets": ["truck"] }]
  }
}
)";

    constexpr POINT Hunter = {180, 180};
    constexpr POINT Truck = {192, 180};
    constexpr POINT Car = {192, 186};
    constexpr POINT First = {186, 189};
    constexpr POINT Second = {174, 183};

    /// <summary>The choices' places in the Alignment list of a match map.</summary>
    constexpr int32_t Team1 = 0;
    constexpr int32_t Team2 = 1;
    constexpr int32_t ThirdSide = 2;

    /// <summary>The places of a path and of the unit to escort among their orders' own values.</summary>
    constexpr size_t PathField = 2;
    constexpr size_t EscortedField = 1;

    /// <summary>A game of its own with the map in it.</summary>
    struct OwnGame
    {
        explicit OwnGame(const char* name) : Game(name)
        {
            MCTestGame::OpenFastFiles();
            Game.TakeUnitArchive();
            MakeOwnMap(Game, Mission);
        }

        MCEditorTestGame Game;
    };

    /// <summary>The same with the map open. The document is made after the game, as EditorObjectiveBoxTests.cpp's is.</summary>
    struct OpenMap : OwnGame
    {
        explicit OpenMap(const char* name) : OwnGame(name)
        {
            REQUIRE(Document.openMissions() != nullptr);
            REQUIRE(Document.openMission(CString(std::string(OwnMap).c_str()), true));
        }

        EditorMap& Map() { return *Document.map; }

        MoverObject& UnitAt(const POINT& cell)
        {
            auto* const unit = static_cast<MoverObject*>(Map().moverAt(cell.x, cell.y));
            REQUIRE(unit != nullptr);
            return *unit;
        }

        MapPick Pick(const POINT& cell) { return {.objectId = UnitAt(cell).id, .point = cell}; }

        /// <summary>A pick of a path over <paramref name="cells"/>.</summary>
        MapPick Path(const std::vector<POINT>& cells)
        {
            MapPick pick{.isPath = true};

            for (const POINT& cell : cells)
            {
                int32_t x = 0;
                int32_t y = 0;
                Map().cellToWorld(cell.x, cell.y, &x, &y);
                pick.path.push_back({x, y});
            }

            return pick;
        }

        /// <summary>The mission as its text has it.</summary>
        std::string Text() { return MCMissionText(missionOf(Map())); }

        MapDocument Document;
    };

    std::string Text(const CString& text)
    {
        return text.GetString();
    }

    /// <summary>The orders as the list has them, one after the other.</summary>
    std::string OrdersOf(const UnitSettingsEdit& edit)
    {
        std::string lines;

        for (size_t i = 0; i < edit.orderCount(); i++)
        {
            lines += (i > 0 ? ", " : "") + Text(edit.orderLine(i));
        }

        return lines;
    }

    /// <summary>What the settings say when they're refused; empty when they were taken.</summary>
    std::string SaidOf(const std::optional<UnitSettingsEdit::Refusal>& refusal)
    {
        return refusal.has_value() ? Text(refusal->message) : std::string();
    }

    /// <summary>Answers each question with <paramref name="answer"/>, and keeps them.</summary>
    struct Asked
    {
        bool answer = true;
        std::vector<std::string> questions = {};

        bool operator()(const CString& question)
        {
            questions.push_back(Text(question));
            return answer;
        }
    };
}

/// <summary>An order has the values of its kind, and keeps what its lists can't say.</summary>
TEST_CASE("Unit settings: an order has what its kind has")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    OpenMap open("unit-order");
    EditorMap& map = open.Map();
    constexpr int32_t Side = 1;
    CHECK_EQ(orderKindNames().size(), static_cast<size_t>(BRAIN_START_OVER) + 1);

    const std::unique_ptr<UnitBrain> goTo(createBrain(BRAIN_GOTO));
    OrderEdit path(*goTo, Side);
    CHECK(path.hasCommonValues());
    CHECK(!path.hasRounds());
    CHECK(path.canEnd());
    CHECK(!path.description().IsEmpty());
    CHECK_EQ(Text(path.radii().at(1)), "Short");
    CHECK_EQ(Text(path.tactics().at(1)), "Attack rear");
    CHECK_EQ(Text(OrderEdit::speeds().at(1)), "Run");
    REQUIRE_EQ(path.fields().size(), size_t{3});
    CHECK(path.valueType(PathField) == PARAMETER_PATH);
    REQUIRE(path.unset().has_value());
    CHECK_EQ(path.unset()->field, PathField);
    CHECK_EQ(Text(path.unset()->message), "\"Path (Enter to Finish)\" isn't valid.");
    path.fields()[PathField]->setPicked(open.Path({First, Second}));
    path.radius = 2;
    path.isRunning = true;
    path.endAfter = "60";
    path.endAtHealth = "40";
    path.take(map);
    CHECK(!path.unset().has_value());
    CHECK_EQ(goTo->engageRadius.value, 350.0f);
    CHECK(goTo->run.value);
    CHECK_EQ(goTo->until.seconds, 60);
    CHECK_EQ(goTo->until.damagedTo, 40);
    CHECK_EQ(Text(OrderEdit(*goTo, Side).endAfter), "60");

    // A radius of the mission's text that isn't one of the list's is a line of its own, and stays.
    goTo->engageRadius.value = 400.0f;
    OrderEdit other(*goTo, Side);
    REQUIRE_EQ(other.radii().size(), size_t{5});
    CHECK_EQ(Text(other.radii().back()), "400 m");
    CHECK_EQ(other.radius, 4);
    other.take(map);
    CHECK_EQ(goTo->engageRadius.value, 400.0f);

    // A tactic the list has for no other's order: this one's stays.
    constexpr int32_t CalledStrike = 17;
    const size_t offered = other.tactics().size();
    goTo->tactic.value = CalledStrike;
    OrderEdit strike(*goTo, Side);
    CHECK_EQ(strike.tactics().size(), offered + 1);
    strike.take(map);
    CHECK_EQ(static_cast<int32_t>(goTo->tactic.value), CalledStrike);

    const std::unique_ptr<UnitBrain> patrol(createBrain(BRAIN_PATROL));
    OrderEdit rounds(*patrol, Side);
    CHECK(rounds.hasRounds());
    rounds.rounds = "99999";
    rounds.take(map);
    CHECK_EQ(patrol->rounds, static_cast<int32_t>(MCMissionLimit::Rounds));

    const std::unique_ptr<UnitBrain> none(createBrain(BRAIN_NULL));
    CHECK(!OrderEdit(*none, Side).hasCommonValues());
    CHECK(OrderEdit(*none, Side).fields().empty());
    CHECK(OrderEdit(*none, Side).canEnd());

    for (const int32_t last : {BRAIN_WITHDRAW, BRAIN_START_OVER})
    {
        const std::unique_ptr<UnitBrain> order(createBrain(last));
        CHECK(isLastOrder(last));
        CHECK(!OrderEdit(*order, Side).canEnd());
        CHECK(OrderEdit(*order, Side).endFields().empty());
    }
}

/// <summary>A target or a path takes the columns its row has empty, and a patrol's rounds keep the last.</summary>
TEST_CASE("Unit settings: a picked value takes the empty room of its row")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    const auto placesOf = [](int32_t kind)
    {
        const std::unique_ptr<UnitBrain> order(createBrain(kind));
        const OrderEdit edit(*order, 1);
        std::string text;

        for (size_t field = 0; field < edit.fields().size(); field++)
        {
            const OrderEdit::Place place = edit.places()[field];
            text += edit.fields()[field] != nullptr ? std::format("[{}+{}]", place.column, place.columns) : "-";
        }

        return text;
    };

    CHECK_EQ(placesOf(BRAIN_GOTO), "[0+1][1+1][2+2]");
    CHECK_EQ(placesOf(BRAIN_PATROL), "[0+1][1+1][2+1]");
    CHECK_EQ(placesOf(BRAIN_DESTROY), "[0+1][1+1][2+2]");
    CHECK_EQ(placesOf(BRAIN_GUARD), "[0+2]");
    CHECK_EQ(placesOf(BRAIN_ESCORT), "[0+1][1+2][3+1]");
    CHECK_EQ(placesOf(BRAIN_NULL), "");
}

/// <summary>
/// The orders are added after the one shown, moved, removed and made others; those that can't be done are refused, and shown.
/// </summary>
TEST_CASE("Unit settings: the list of orders, and those that can't be")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    OpenMap open("unit-orders");
    const std::string before = open.Text();
    MoverObject& hunter = open.UnitAt(Hunter);

    {
        UnitSettingsEdit edit(open.Map(), hunter);
        CHECK_EQ(Text(edit.title()), "Mad Cat");
        CHECK(edit.isMech());
        CHECK(!edit.isInfantry());
        CHECK_EQ(OrdersOf(edit), "1. Patrol (loop), 2. Destroy Unit, 3. Attack");
        CHECK_EQ(edit.shownOrder(), size_t{0});
        CHECK(edit.order().endsWhenHit);
        CHECK(!edit.canMoveOrder(-1));

        // Another kind of order ends when the one before it did.
        edit.changeKind(BRAIN_GOTO);
        CHECK_EQ(OrdersOf(edit), "1. Go To, 2. Destroy Unit, 3. Attack");
        CHECK(edit.order().endsWhenHit);
        const auto unset = edit.accept();
        CHECK_EQ(SaidOf(unset), "\"Path (Enter to Finish)\" isn't valid.");
        CHECK(unset->at == At::OrderValue);
        CHECK_EQ(unset->field, PathField);

        // To leave the map has no end.
        edit.changeKind(BRAIN_WITHDRAW);
        CHECK(!edit.order().endsWhenHit);
        const auto endless = edit.accept();
        CHECK(SaidOf(endless).starts_with("Order 1, Withdraw, never ends"));
        CHECK(endless->at == At::Order);

        edit.changeKind(BRAIN_START_OVER);
        edit.moveOrder(1);
        CHECK_EQ(OrdersOf(edit), "1. Destroy Unit, 2. Start Over, 3. Attack");
        CHECK_EQ(edit.shownOrder(), size_t{1});
        edit.moveOrder(1);
        edit.moveOrder(1);
        CHECK_EQ(OrdersOf(edit), "1. Destroy Unit, 2. Attack, 3. Start Over");
        edit.showOrder(1);
        edit.removeOrder();
        CHECK_EQ(edit.shownOrder(), size_t{1});
        edit.showOrder(0);
        edit.removeOrder();
        CHECK_EQ(OrdersOf(edit), "1. Start Over");
        CHECK(!edit.canRemoveOrder());
        edit.removeOrder();
        CHECK_EQ(SaidOf(edit.accept()), "Start Over needs an order before it.");

        // What waits for the unit itself never ends.
        edit.changeKind(BRAIN_ESCORT);
        edit.order().fields()[EscortedField]->setPicked(open.Pick(Hunter));
        CHECK_EQ(SaidOf(edit.accept()), "A unit's order cannot target itself.");

        while (edit.canAddOrder())
        {
            edit.addOrder();
        }

        CHECK_EQ(edit.orderCount(), static_cast<size_t>(MCMissionLimit::Orders));
        CHECK_EQ(edit.shownOrder(), edit.orderCount() - 1);

        // The first that can't be is shown.
        CHECK_EQ(SaidOf(edit.accept()), "A unit's order cannot target itself.");
        CHECK_EQ(edit.shownOrder(), size_t{0});
    }

    // Left without being accepted, nothing is another.
    CHECK_EQ(open.Text(), before);

    UnitSettingsEdit same(open.Map(), hunter);
    CHECK_EQ(SaidOf(same.accept()), "");
    CHECK(!same.isChanged());
    CHECK_EQ(open.Text(), before);

    // What is typed for an order is taken as another is shown.
    UnitSettingsEdit edit(open.Map(), hunter);
    edit.order().rounds = "3";
    edit.showOrder(2);
    edit.order().endAtEnemy = "200";
    edit.showOrder(0);
    CHECK_EQ(Text(edit.order().rounds), "3");
    CHECK_EQ(SaidOf(edit.accept()), "");
    CHECK(edit.isChanged());
    const std::string after = open.Text();
    CHECK(after.contains("\"rounds\": 3"));
    CHECK(after.contains("\"enemy within\": 200"));
}

/// <summary>
/// Another side is asked about first, for each objective and unit that is after the unit and for its own targets; only as it's
/// accepted do they go.
/// </summary>
TEST_CASE("Unit settings: another side asks about what it takes away")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    OpenMap open("unit-side");
    const std::string before = open.Text();
    MoverObject& truck = open.UnitAt(Truck);
    MoverObject& hunter = open.UnitAt(Hunter);

    {
        UnitSettingsEdit edit(open.Map(), truck);
        REQUIRE_EQ(edit.alignments().size(), size_t{3});
        CHECK_EQ(edit.alignment(), Team1);
        const std::string number = Text(edit.unitNumber());
        Asked no{.answer = false};
        CHECK(edit.changeAlignment(Team2, std::ref(no)) == SideChange::Refused);
        CHECK_EQ(no.questions.size(), size_t{1});
        CHECK(no.questions.front().starts_with("This Harasser is the target of objective "));
        CHECK_EQ(edit.alignment(), Team1);

        Asked yes;
        // Its own orders are after nobody: they stay, and so do their fields.
        CHECK(edit.changeAlignment(Team2, std::ref(yes)) == SideChange::Changed);
        REQUIRE_EQ(yes.questions.size(), size_t{2});
        CHECK(yes.questions.back().starts_with("This Harasser is targeted by an enemy Mad Cat."));
        CHECK_EQ(edit.alignment(), Team2);
        CHECK(Text(edit.unitNumber()) != number);
        // Asked once: on to a third side, and back.
        CHECK(edit.changeAlignment(ThirdSide, std::ref(yes)) == SideChange::Changed);
        CHECK(edit.changeAlignment(Team1, std::ref(yes)) == SideChange::Changed);
        CHECK_EQ(yes.questions.size(), size_t{2});
        CHECK_EQ(Text(edit.unitNumber()), number);
    }

    CHECK_EQ(open.Text(), before);
    const size_t objectives = open.Map().objectives.size();
    Asked yes;
    UnitSettingsEdit moved(open.Map(), truck);
    CHECK(moved.changeAlignment(Team2, std::ref(yes)) == SideChange::Changed);
    CHECK_EQ(SaidOf(moved.accept()), "");
    CHECK(moved.isChanged());
    CHECK_EQ(open.Map().objectives.size(), objectives - 1);
    // The unit that was after it has nothing left to do but attack.
    CHECK_EQ(OrdersOf(UnitSettingsEdit(open.Map(), hunter)), "1. Attack");

    // Its own orders' targets are another side's then.
    UnitSettingsEdit hunting(open.Map(), hunter);
    hunting.changeKind(BRAIN_KILL);
    hunting.addOrder();
    hunting.showOrder(0);
    const int32_t picksFrom = hunting.order().fields().front()->pickMode();
    Asked no{.answer = false};
    CHECK(hunting.changeAlignment(Team1, std::ref(no)) == SideChange::Refused);
    CHECK_EQ(no.questions.size(), size_t{1});
    CHECK_EQ(OrdersOf(hunting), "1. Destroy Unit, 2. Go To");
    // The side it's on already asks about nothing, and takes nothing away.
    REQUIRE_EQ(hunting.alignment(), Team2);
    CHECK(hunting.changeAlignment(Team2, std::ref(no)) == SideChange::Changed);
    CHECK_EQ(no.questions.size(), size_t{1});
    CHECK_EQ(OrdersOf(hunting), "1. Destroy Unit, 2. Go To");
    // Red before: its orders picked their targets for the side refused.
    hunting.showOrder(1);
    hunting.showOrder(0);
    CHECK_EQ(hunting.order().fields().front()->pickMode(), picksFrom);
    CHECK(hunting.changeAlignment(Team1, std::ref(yes)) == SideChange::OrdersReset);
    CHECK_EQ(OrdersOf(hunting), "1. Attack");
}

/// <summary>When it comes in, its colors, pilot, script and when it goes for repairs.</summary>
TEST_CASE("Unit settings: when a unit comes in, and what else it has")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    OpenMap open("unit-values");
    MoverObject& hunter = open.UnitAt(Hunter);
    CHECK_EQ(UnitSettingsEdit::variants().size(), size_t{3});
    UnitSettingsEdit edit(open.Map(), hunter);
    CHECK(edit.entry == UnitSettingsEdit::Entry::InPlay);
    CHECK_EQ(edit.pilots().size(), size_t{5});
    edit.entry = UnitSettingsEdit::Entry::ComesIn;
    edit.entryTime = "soon";
    const auto refused = edit.accept();
    CHECK_EQ(SaidOf(refused), "Comes in at takes a time such as 3:00.");
    CHECK(refused->at == At::EntryTime);
    edit.entryTime = "2:30";
    edit.repairsAt = "40";
    edit.script = "  ownway ";
    edit.pilot = 4;
    edit.paintScheme = 2;
    CHECK_EQ(SaidOf(edit.accept()), "");
    CHECK(edit.isChanged());
    CHECK_EQ(hunter.entryTime, 150);
    CHECK_EQ(hunter.repairsAt, 40);
    CHECK_EQ(hunter.script, "ownway");
    CHECK_EQ(hunter.rank, 4);
    CHECK_EQ(hunter.paintScheme, 2);
    UnitSettingsEdit again(open.Map(), hunter);
    CHECK_EQ(Text(again.entryTime), "2:30");
    CHECK_EQ(Text(again.repairsAt), "40");
    again.entry = UnitSettingsEdit::Entry::Asleep;
    CHECK_EQ(SaidOf(again.accept()), "");
    CHECK(UnitSettingsEdit(open.Map(), hunter).entry == UnitSettingsEdit::Entry::Asleep);

    // A vehicle has neither variants nor a pilot of a rank.
    const UnitSettingsEdit car(open.Map(), open.UnitAt(Car));
    CHECK(!car.isMech());
    REQUIRE_EQ(car.pilots().size(), size_t{1});
    CHECK_EQ(Text(car.pilots().front()), "Vehicle Crew");
}

/// <summary>
/// Whether it focuses its fire, how far each order follows an enemy and what one must be worth: kept with the unit, and a chase
/// that ends nearer than the order's attack is refused.
/// </summary>
TEST_CASE("Unit settings: a unit's focus fire, and how its orders follow and choose their enemies")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    constexpr int32_t Medium = 2;
    constexpr int32_t Long = 3;
    constexpr size_t Last = 2;
    OpenMap open("unit-enemies");
    MoverObject& hunter = open.UnitAt(Hunter);
    UnitSettingsEdit edit(open.Map(), hunter);
    CHECK(!edit.focusFire);
    edit.focusFire = true;
    CHECK_EQ(SaidOf(edit.accept()), "");
    CHECK(edit.isChanged());
    CHECK(hunter.focusFire);
    CHECK(open.Text().contains("\"focus fire\": true"));

    // The last order is refused with another shown, and shows then.
    UnitSettingsEdit chasing(open.Map(), hunter);
    CHECK(chasing.focusFire);
    chasing.showOrder(Last);
    CHECK_EQ(Text(chasing.order().chase), "");
    CHECK_EQ(Text(chasing.order().leastValue), "");
    chasing.order().radius = Medium;
    chasing.order().chase = "100";
    chasing.order().leastValue = "99999";
    chasing.showOrder(0);
    const auto refused = chasing.accept();
    CHECK_EQ(SaidOf(refused),
             "Type 350 or more for Chase, or leave it blank. It cannot be less than the Engage Radius.");
    CHECK(refused->at == At::OrderChase);
    CHECK_EQ(chasing.shownOrder(), Last);
    chasing.order().radius = 0;
    CHECK_EQ(SaidOf(chasing.accept()), "Type 275 or more for Chase, or leave it blank.");
    chasing.order().chase = "275";
    CHECK_EQ(SaidOf(chasing.accept()), "");
    CHECK(chasing.isChanged());
    const std::string after = open.Text();
    CHECK(after.contains("\"chase\": 275"));
    CHECK(after.contains(std::format("\"least value\": {}", MCMissionLimit::TargetValue)));

    // Not another as it's accepted again as it is; blank again, it's as it was before.
    UnitSettingsEdit same(open.Map(), hunter);
    same.showOrder(Last);
    CHECK_EQ(Text(same.order().chase), "275");
    CHECK_EQ(SaidOf(same.accept()), "");
    CHECK(!same.isChanged());
    CHECK_EQ(open.Text(), after);

    // A radius past the chase it has is refused; one the mission's text had so isn't, for the game follows as far.
    UnitSettingsEdit farther(open.Map(), hunter);
    farther.showOrder(Last);
    farther.order().radius = Long;
    CHECK(SaidOf(farther.accept()).starts_with("Type 650 or more for Chase"));
    hunter.brain->then.back()->engageRadius.value = 650.0f;
    const std::string kept = open.Text();
    UnitSettingsEdit nearer(open.Map(), hunter);
    CHECK_EQ(SaidOf(nearer.accept()), "");
    CHECK(!nearer.isChanged());
    CHECK_EQ(open.Text(), kept);
    UnitSettingsEdit without(open.Map(), hunter);
    without.showOrder(Last);
    without.order().chase = "";
    without.order().leastValue = "";
    without.focusFire = false;
    CHECK_EQ(SaidOf(without.accept()), "");
    CHECK(without.isChanged());
    CHECK(!open.Text().contains("chase"));
    CHECK(!open.Text().contains("least value"));
    CHECK(!open.Text().contains("focus fire"));
}

/// <summary>Its variant and equipment are one step to undo; those selected with it, of its type, get its equipment too.</summary>
TEST_CASE("Unit settings: the equipment goes to those selected, in one step")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    OpenMap open("unit-equipment");
    MoverObject& hunter = open.UnitAt(Hunter);
    MoverObject& truck = open.UnitAt(Truck);
    MoverObject& car = open.UnitAt(Car);
    MissionStock stock;

    UnitSettingsEdit mech(open.Map(), hunter);
    CHECK_EQ(mech.typeName(), "Mad Cat A");
    CHECK_EQ(Text(mech.equipmentText()), "Stock...");
    mech.variant = 1;
    CHECK_EQ(mech.typeName(), "Mad Cat W");
    CHECK_EQ(SaidOf(mech.accept()), "");
    CHECK(!mech.isChanged());
    CHECK_EQ(unitTypeNameOf(hunter), "Mad Cat W");
    REQUIRE(undoList->undoName() != nullptr);
    CHECK_EQ(*undoList->undoName(), "Variant");
    undoList->undo();
    CHECK_EQ(unitTypeNameOf(hunter), "Mad Cat A");

    // More than it can carry is refused.
    UnitSettingsEdit heavy(open.Map(), hunter);
    heavy.setEquipment(std::vector<MCNamedCount>{{"C ER PPC", 9}}, {&hunter});
    CHECK_EQ(Text(heavy.equipmentText()), "Custom...");
    const auto refused = heavy.accept();
    CHECK(SaidOf(refused).contains("too heavy"));
    CHECK(refused->at == At::Equipment);
    CHECK(!hunter.equipment.has_value());

    truck.selected = true;
    CHECK_EQ(UnitSettingsEdit(open.Map(), car).unitsToEquip().size(), size_t{1});
    car.selected = true;
    UnitSettingsEdit edit(open.Map(), car);
    const std::vector<MoverObject*> both = edit.unitsToEquip();
    REQUIRE_EQ(both.size(), size_t{2});
    EquipmentEdit box(stock, edit.typeName(), edit.equipment());
    REQUIRE(!box.has().empty());
    box.takeOff(std::string(box.has().front().Name));
    REQUIRE(box.checked().Mistakes.empty());
    edit.setEquipment(box.equipment(), both);
    CHECK_EQ(SaidOf(edit.accept()), "");
    CHECK(truck.equipment.has_value());
    CHECK(truck.equipment == car.equipment);
    CHECK_EQ(*undoList->undoName(), "Equipment");
    undoList->undo();
    CHECK(!truck.equipment.has_value());
    CHECK(!car.equipment.has_value());

    // With another type of unit selected too, it's this one's alone.
    hunter.selected = true;
    CHECK_EQ(UnitSettingsEdit(open.Map(), car).unitsToEquip().size(), size_t{1});
}

/// <summary>
/// The box in the window gives the unit what the settings do: opened by a double click or from the unit's menu, its values
/// chosen, typed, ticked and picked on the map; and the map is saved with them.
/// </summary>
TEST_CASE_ISOLATED("Unit settings: what is set in the window is saved as the settings' own")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    std::string byWindow;

    {
        const OwnGame own("unit-window");
        RunWindow(
            own.Game,
            std::format("menu File > Open...\n"
                        "type {0}\n"
                        "key Enter\n"
                        // A vehicle's.
                        "click cell {3},{4} double\n"
                        "expect text #title Harasser\n"
                        "expect class #variant-0 off\n"
                        "expect class #pilot-box off\n"
                        "expect class #order-add push\n"
                        "expect class #order-remove off\n"
                        // It does nothing: it follows nobody.
                        "expect class #chase hidden\n"
                        "expect class #least-value hidden\n"
                        "expect text #sides Third side\n"
                        // No is no: it's still its side's.
                        "answer no\n"
                        "click #side-1\n"
                        "expect message is the target of objective\n"
                        "expect class #side-0 on\n"
                        "key Esc\n"
                        "expect menu off Edit > Undo\n"
                        "click cell {1},{2} right\n"
                        "click \"Unit Settings\"\n"
                        "expect text #title Mad Cat\n"
                        // A path that's cut shows whole under the pointer.
                        "move #value-2\n"
                        "later 1\n"
                        "expect text #tip )(\n"
                        "choose #color-box White/Red\n"
                        "choose #pilot-box Elite\n"
                        "click #variant-1\n"
                        "expect class #variant-1 on\n"
                        "expect class #variant-0 radio\n"
                        "click #entry-1\n"
                        "type soon\n"
                        "click #repairs-at\n"
                        "type 4x\n"
                        "type 0\n"
                        "expect value #repairs-at 40\n"
                        "click #focus-fire-box\n"
                        "expect class #focus-fire-box on\n"
                        "answer ok\n"
                        "key Enter\n"
                        "expect message Comes in at takes a time\n"
                        "key Cmd+A\n"
                        "type 2:30\n"
                        // The patrol goes three rounds; the order after it is another.
                        "expect class #rounds-box text\n"
                        "click #rounds-box\n"
                        "type 3\n"
                        "click line #orders Destroy Unit\n"
                        "expect text #value-2 Harasser\n"
                        "choose #kind-box Go To\n"
                        "expect text #orders 2. Go To\n"
                        "choose #move-speed-box Run\n"
                        "answer ok\n"
                        "click #ok\n"
                        "expect message Path (Enter to Finish)\n"
                        "click #value-2-box\n"
                        "expect status Click each point\n"
                        "click cell {5},{6}\n"
                        // No point on a unit, nor its settings; elsewhere a double click is one point.
                        "click cell {3},{4} double\n"
                        "click cell {7},{8} double\n"
                        "key Enter\n"
                        "expect text #title Mad Cat\n"
                        "click #end-when-hit-box\n"
                        "click #end-after-box\n"
                        "type 60\n"
                        "click #end-destroyed-box\n"
                        "expect status Click \n"
                        "click cell {3},{4}\n"
                        "expect text #end-destroyed Harasser\n"
                        // One more, then not.
                        "click #order-add\n"
                        "expect text #orders 3. Go To\n"
                        "click #order-remove\n"
                        "click line #orders Attack\n"
                        "click #order-up\n"
                        "expect text #orders 2. Attack\n"
                        "click #order-down\n"
                        "choose #engage-radius-box Long\n"
                        "choose #tactic-box Attack rear\n"
                        "click #least-value-box\n"
                        "type 200\n"
                        "click #chase-box\n"
                        "type 300\n"
                        "click line #orders Go To\n"
                        "answer ok\n"
                        "click #ok\n"
                        "expect message Type 650 or more for Chase\n"
                        "expect text #orders 3. Attack\n"
                        "key Cmd+A\n"
                        "type 900\n"
                        "expect value #least-value-box 200\n"
                        "click #equipment\n"
                        "expect text #title Equipment - Mad Cat W\n"
                        "click line #unit-parts Sensor\n"
                        "click \"Cancel\"\n"
                        "expect text #equipment Stock...\n"
                        "click \"OK\"\n"
                        "expect menu on Edit > Undo\n"
                        "key Cmd+S\n",
                        OwnMap, Hunter.x, Hunter.y, Truck.x, Truck.y, First.x, First.y, Second.x, Second.y),
            "message: This Harasser is the target of objective Destroy Units. If you change this alignment, the "
            "objective will become invalid and will be deleted. Continue anyway?\n"
            "message: Comes in at takes a time such as 3:00.\n"
            "message: \"Path (Enter to Finish)\" isn't valid.\n"
            "message: Type 650 or more for Chase, or leave it blank. It cannot be less than the Engage Radius.\n");
        MapDocument document;
        REQUIRE(document.openMissions() != nullptr);
        REQUIRE(document.openMission(CString(std::string(OwnMap).c_str()), true));
        byWindow = MCMissionText(missionOf(*document.map));
    }

    OpenMap open("unit-settings");
    UnitSettingsEdit edit(open.Map(), open.UnitAt(Hunter));
    edit.paintScheme = 1;
    edit.pilot = 4;
    edit.variant = 1;
    edit.entry = UnitSettingsEdit::Entry::ComesIn;
    edit.entryTime = "2:30";
    edit.repairsAt = "40";
    edit.focusFire = true;
    edit.order().rounds = "3";
    edit.showOrder(1);
    edit.changeKind(BRAIN_GOTO);
    OrderEdit& path = edit.order();
    path.isRunning = true;
    path.fields()[PathField]->setPicked(open.Path({First, Second}));
    path.endsWhenHit = true;
    path.endAfter = "60";
    path.endFields().front()->setPicked(open.Pick(Truck));
    edit.showOrder(2);
    edit.order().radius = 3;
    edit.order().tactic = 1;
    edit.order().chase = "900";
    edit.order().leastValue = "200";
    REQUIRE_EQ(SaidOf(edit.accept()), "");
    CHECK(edit.isChanged());
    CHECK_EQ(byWindow, open.Text());
}

#endif
