// Port-only (Redux HD): a unit's settings and orders, apart from their windows (UnitSettingsEdit.h, OrderEdit.h), and in the
// window of the systems without MFC (window/UnitBoxes.h). Built as EditorWriterTests.cpp is.
#ifndef _WIN32

#include "EditorWindowRun.h"

#include "EditorPlayedMap.h"

#include "../../MCEditor/EditorMap.h"
#include "../../MCEditor/GroupAction.h"
#include "../../MCEditor/MissionFile.h"
#include "../../MCEditor/MissionForceEdit.h"
#include "../../MCEditor/MissionStock.h"
#include "../../MCEditor/MoverObject.h"
#include "../../MCEditor/ObjectCopy.h"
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

    struct OpenMap : OwnGameOpen
    {
        explicit OpenMap(const char* name, std::string_view text = Mission) : OwnGameOpen(name, text) {}

        MoverObject& UnitAt(const POINT& cell)
        {
            auto* const unit = static_cast<MoverObject*>(Map().moverAt(cell.x, cell.y));
            REQUIRE(unit != nullptr);
            return *unit;
        }

        MapPick Pick(const POINT& cell) { return {.objectId = UnitAt(cell).id, .point = cell}; }

        /// <summary>Makes the unit at <paramref name="cell"/> <paramref name="target"/>'s.</summary>
        void Aim(TargetParameter& target, const POINT& cell)
        {
            TargetEdit edit(target, PICK_DESTROYABLE);
            edit.setPicked(Pick(cell));
            REQUIRE(edit.save(Map()));
        }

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

    /// <summary>Accepts <paramref name="edit"/>'s settings.</summary>
    /// <returns>How many steps to undo they are.</returns>
    int32_t StepsOf(UnitSettingsEdit& edit)
    {
        const int32_t before = undoList->current;
        REQUIRE_EQ(SaidOf(edit.accept()), "");
        return undoList->current - before;
    }

    /// <summary>The name of the step to undo; empty for none.</summary>
    std::string StepToUndo()
    {
        return undoList->canUndo() ? *undoList->undoName() : std::string();
    }

    /// <summary>Undoes the last steps, <paramref name="count"/> of them.</summary>
    void Undo(int32_t count = 1)
    {
        for (int32_t i = 0; i < count; i++)
        {
            REQUIRE(undoList->canUndo());
            REQUIRE(undoList->undo());
        }
    }

    /// <summary>Does the steps undone last again, <paramref name="count"/> of them.</summary>
    void Redo(int32_t count = 1)
    {
        for (int32_t i = 0; i < count; i++)
        {
            REQUIRE(undoList->canRedo());
            REQUIRE(undoList->redo());
        }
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
    // Chosen again after another, it's back.
    other.radius = 3;
    other.take(map);
    CHECK_EQ(goTo->engageRadius.value, 650.0f);
    other.radius = 4;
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
    CHECK_EQ(Text(rounds.rounds), std::to_string(MCMissionLimit::Rounds));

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
    CHECK_EQ(StepsOf(same), 0);
    CHECK_EQ(open.Text(), before);

    // What is typed for an order is taken as another is shown.
    UnitSettingsEdit edit(open.Map(), hunter);
    edit.order().rounds = "3";
    edit.showOrder(2);
    edit.order().endAtEnemy = "200";
    edit.showOrder(0);
    CHECK_EQ(Text(edit.order().rounds), "3");
    CHECK_EQ(StepsOf(edit), 1);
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
    CHECK_EQ(StepsOf(moved), 1);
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

/// <summary>
/// Two orders are the same when every value of theirs is: also those a mission leaves out, and a path's last point.
/// </summary>
TEST_CASE("Unit settings: orders are others when one value is")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    OpenMap open("unit-equal");
    MoverObject& hunter = open.UnitAt(Hunter);

    for (int32_t kind = 0; kind < static_cast<int32_t>(orderKindNames().size()); kind++)
    {
        const std::unique_ptr<UnitBrain> order(createBrain(kind));
        CHECK(order->equals(*std::unique_ptr<UnitBrain>(createBrain(kind))));
        CHECK_EQ(order->equals(*std::unique_ptr<UnitBrain>(createBrain(BRAIN_PATROL))), kind == BRAIN_PATROL);
    }

    using Change = void (*)(OpenMap&, UnitBrain&);
    const std::pair<const char*, Change> changes[] = {
        {"radius", [](OpenMap&, UnitBrain& order) { order.engageRadius.value += 1.0f; }},
        {"tactic", [](OpenMap&, UnitBrain& order) { order.tactic.value += 1.0f; }},
        {"speed", [](OpenMap&, UnitBrain& order) { order.run.value = !order.run.value; }},
        {"path",
         [](OpenMap& map, UnitBrain& order)
         {
             OrderEdit edit(order, MCMapSide::Team2);
             edit.fields()[PathField]->setPicked(map.Path({{174, 180}, {180, 189}, First}));
             edit.take(map.Map());
         }},
        {"chase", [](OpenMap&, UnitBrain& order) { order.chase = 300; }},
        {"least value", [](OpenMap&, UnitBrain& order) { order.leastValue = 1; }},
        {"rounds", [](OpenMap&, UnitBrain& order) { order.rounds = 2; }},
        {"seconds", [](OpenMap&, UnitBrain& order) { order.until.seconds = 5; }},
        {"hit", [](OpenMap&, UnitBrain& order) { order.until.hit = false; }},
        {"enemy", [](OpenMap&, UnitBrain& order) { order.until.enemyWithin = 100; }},
        {"health", [](OpenMap&, UnitBrain& order) { order.until.damagedTo = 50; }},
        {"destroyed", [](OpenMap& map, UnitBrain& order) { map.Aim(order.until.destroyed, Car); }},
        {"captured", [](OpenMap& map, UnitBrain& order) { map.Aim(order.until.captured, Car); }},
        {"next", [](OpenMap& map, UnitBrain& order)
         { map.Aim(static_cast<TargetParameter&>(order.then.front()->values().front().value), Car); }},
        {"last", [](OpenMap&, UnitBrain& order) { order.then.pop_back(); }},
    };

    std::string same;

    for (const auto& [what, change] : changes)
    {
        const std::unique_ptr<UnitBrain> order(hunter.brain->clone());
        CHECK(order->equals(*hunter.brain));
        change(open, *order);
        same += order->equals(*hunter.brain) || hunter.brain->equals(*order) ? std::format("{}\n", what) : "";
    }

    CHECK_EQ(same, "");
}

/// <summary>
/// All that an OK gave is one step: an undo has the unit as it was, and does nothing to the step before it; a redo has it as it
/// was accepted.
/// </summary>
TEST_CASE("Unit settings: one undo takes back all that an OK gave")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    OpenMap open("unit-undo");
    MoverObject& hunter = open.UnitAt(Hunter);
    MissionStock stock;
    UnitSettingsEdit first(open.Map(), hunter);
    first.choosePaintScheme(3);
    CHECK_EQ(StepsOf(first), 1);
    const std::string before = open.Text();
    const int32_t rank = hunter.rank;

    Asked yes;
    UnitSettingsEdit edit(open.Map(), hunter);
    CHECK(edit.changeAlignment(ThirdSide, std::ref(yes)) == SideChange::OrdersReset);
    edit.choosePaintScheme(1);
    edit.choosePilot(4);
    edit.variant = 1;
    edit.entry = UnitSettingsEdit::Entry::ComesIn;
    edit.entryTime = "2:30";
    edit.repairsAt = "40";
    edit.focusFire = true;
    edit.script = "ownway";
    edit.order().radius = 1;
    edit.order().tactic = 1;
    edit.order().chase = "900";
    edit.order().leastValue = "200";
    edit.order().endsWhenHit = true;
    edit.addOrder();
    edit.order().fields()[PathField]->setPicked(open.Path({First, Second}));
    EquipmentEdit box(stock, edit.typeName(), edit.equipment());
    REQUIRE(!box.has().empty());
    box.takeOff(std::string(box.has().front().Name));
    edit.setEquipment(box.equipment(), edit.unitsToEquip());
    open.Document.SetModifiedFlag(FALSE);
    CHECK_EQ(StepsOf(edit), 1);
    CHECK(open.Document.IsModified());
    CHECK_EQ(StepToUndo(), "Unit Settings");
    const std::string after = open.Text();

    for (const std::string_view given : {"third side", "Mad Cat W", "equipment", "2:30", "40", "focus fire", "ownway",
                                         "chase", "least value", "go to"})
    {
        CHECK_EQ(std::format("{} {}", given, after.contains(given)), std::format("{} true", given));
        CHECK_EQ(std::format("{} {}", given, before.contains(given)), std::format("{} false", given));
    }

    for (int32_t time = 0; time < 2; time++)
    {
        Undo();
        CHECK_EQ(open.Text(), before);
        CHECK_EQ(hunter.rank, rank);
        CHECK_EQ(hunter.paintScheme, 3);
        Redo();
        CHECK_EQ(open.Text(), after);
    }

    // The step before it is the paint alone.
    Undo(2);
    CHECK_EQ(hunter.paintScheme, 0);
    CHECK(!undoList->canUndo());
}

/// <summary>One value alone is a step, whichever it is; what the mission's text has no word for too.</summary>
TEST_CASE("Unit settings: a chase, a least value or a script alone is a step to undo")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    constexpr int32_t Long = 3;
    OpenMap open("unit-one-value");
    MoverObject& hunter = open.UnitAt(Hunter);
    UnitSettingsEdit start(open.Map(), hunter);
    start.order().radius = Long;
    start.order().chase = "700";
    CHECK_EQ(StepsOf(start), 1);
    using Change = void (*)(UnitSettingsEdit&);
    const std::pair<const char*, Change> changes[] = {
        {"chase", [](UnitSettingsEdit& edit) { edit.order().chase = "650"; }},
        {"no chase", [](UnitSettingsEdit& edit) { edit.order().chase = ""; }},
        {"least value", [](UnitSettingsEdit& edit) { edit.order().leastValue = "1"; }},
        {"script", [](UnitSettingsEdit& edit) { edit.script = "ownway"; }},
        {"repairs", [](UnitSettingsEdit& edit) { edit.repairsAt = "1"; }},
        {"focus fire", [](UnitSettingsEdit& edit) { edit.focusFire = true; }},
        {"asleep", [](UnitSettingsEdit& edit) { edit.entry = UnitSettingsEdit::Entry::Asleep; }},
    };

    const std::string before = open.Text();

    for (const auto& [what, change] : changes)
    {
        open.Document.SetModifiedFlag(FALSE);
        UnitSettingsEdit edit(open.Map(), hunter);
        change(edit);
        CHECK_EQ(std::format("{}: {}", what, StepsOf(edit)), std::format("{}: 1", what));
        CHECK(open.Document.IsModified());
        Undo();
        CHECK_EQ(open.Text(), before);
    }
}

/// <summary>
/// What a unit's new side took away comes back with the undo: the objective about it, in its place, with the events' numbers,
/// and the orders of the unit that was after it. Moves, a delete, its undo and a paste in between change nothing of that.
/// </summary>
TEST_CASE("Unit settings: an undo brings back what a new side took away")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    const std::string text = MCEditorPlay::With(
        MCEditorPlay::With(Mission, R"("targets": ["truck"] }])",
                           R"("targets": ["truck"] }, { "do": "decided by events", "primary": false }])"),
        R"(  "objectives": {)", R"(  "events": {
    "over": { "when": [{ "time": "1:00" }], "do": [{ "objective": 3, "of": "team 2", "is": "done" }] }
  },
  "objectives": {)");
    OpenMap open("unit-undo-side", text);
    EditorMap& map = open.Map();
    const std::string before = open.Text();
    Asked yes;
    UnitSettingsEdit edit(map, open.UnitAt(Truck));
    REQUIRE(edit.changeAlignment(Team2, std::ref(yes)) == SideChange::Changed);
    CHECK_EQ(StepsOf(edit), 1);
    const std::string after = open.Text();
    CHECK_EQ(map.objectives.size(), size_t{3});
    CHECK(after.contains(R"("objective": 2)"));
    CHECK(!after.contains("destroy unit"));

    Undo();
    CHECK_EQ(open.Text(), before);
    // A No to what goes again leaves all as it is, and the step to do again.
    answerNextEditorMessage(IDNO);
    CHECK(!undoList->redo());
    CHECK_EQ(open.Text(), before);
    CHECK(undoList->canRedo());
    static_cast<void>(MCEditorTestGame::Said());
    Redo();
    CHECK(MCEditorTestGame::Said().contains("This Harasser is the target of objective"));
    CHECK_EQ(open.Text(), after);

    // The unit moves, the hunter goes and comes back as another object, the car is pasted elsewhere and goes.
    constexpr POINT Moved = {204, 192};
    constexpr POINT Pasted = {6, 30};
    MoverObject& truck = open.UnitAt(Truck);
    auto move = std::make_unique<MoveObjectsAction>(&map);
    move->recordObject(truck);
    move->destinations.push_back(Moved);
    REQUIRE(move->redo());
    undoList->push(move.release());
    CHECK_EQ(open.UnitAt(Moved).side, open.UnitAt(Hunter).side);
    // One that comes back keeps the place that scripts know it by, and a copy of one has none.
    constexpr MCUnitPlace HunterPlace = {.Group = 5, .Role = 3};
    open.UnitAt(Hunter).keptPlace = HunterPlace;
    open.UnitAt(Car).keptPlace = {.Group = 5, .Role = 4};
    auto cut = std::make_unique<GroupAction>("Cut", &map, true);
    cut->recordObject(open.UnitAt(Hunter));
    REQUIRE(cut->takeOff());
    undoList->push(cut.release());
    const ObjectCopy copy(map, {&open.UnitAt(Car)});
    const std::optional<CopiedGroup> group = copy.groupFor(map, Pasted, {});
    REQUIRE(group.has_value());
    CHECK(!static_cast<const MoverObject&>(*group->objects.front()).keptPlace.has_value());
    open.UnitAt(Car).keptPlace.reset();
    auto paste = std::make_unique<GroupAction>("Paste", &map, false);
    REQUIRE(paste->putDown(*group));
    undoList->push(paste.release());
    CHECK_EQ(map.movers.size(), size_t{3});
    const std::string last = open.Text();
    Undo(3);
    REQUIRE(open.UnitAt(Hunter).keptPlace.has_value());
    CHECK_EQ(open.UnitAt(Hunter).keptPlace->Group, HunterPlace.Group);
    CHECK_EQ(open.UnitAt(Hunter).keptPlace->Role, HunterPlace.Role);
    open.UnitAt(Hunter).keptPlace.reset();
    CHECK_EQ(open.Text(), after);
    Undo();
    CHECK_EQ(open.Text(), before);
    CHECK(!undoList->canUndo());
    // The hunter is after this truck, not after where one was.
    CHECK(open.UnitAt(Hunter).brain->then.front()->referencesObject(open.UnitAt(Truck), map));
    CHECK(map.objectives.back()->type == OBJECTIVE_BY_EVENTS);

    Redo(4);
    CHECK_EQ(open.Text(), last);
    Undo(4);
    CHECK_EQ(open.Text(), before);
    static_cast<void>(MCEditorTestGame::Said());
}

/// <summary>
/// An undo that has no room for the objective the side took leaves all as it is, and says why. What is about the unit on its
/// new side goes with the undo, and comes back with the redo.
/// </summary>
TEST_CASE("Unit settings: an undo of a new side without room for its objective, and with others about it since")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    OpenMap open("unit-undo-room");
    EditorMap& map = open.Map();
    MoverObject& truck = open.UnitAt(Truck);
    const std::string before = open.Text();
    Asked yes;
    UnitSettingsEdit edit(map, truck);
    REQUIRE(edit.changeAlignment(ThirdSide, std::ref(yes)) == SideChange::Changed);
    CHECK_EQ(StepsOf(edit), 1);

    const auto add = [&map](int32_t kind)
    {
        auto* const objective = new Objective(kind);
        objective->side = MCMapSide::Team2;
        REQUIRE(map.addObjective(objective));
        return objective;
    };

    std::vector<Objective*> added;

    while (static_cast<size_t>(std::ranges::count(map.objectives, int32_t{MCMapSide::Team2}, &Objective::side)) <
           MAX_SIDE_OBJECTIVES)
    {
        added.push_back(add(OBJECTIVE_DESTROY_ENEMIES));
    }

    const std::string full = open.Text();
    CHECK(!undoList->undo());
    CHECK(undoList->actions.front()->refusal.Find("Destroy Units") >= 0);
    CHECK_EQ(open.Text(), full);

    // One about the truck on its new side, in the last place there was, goes as the undo makes room for the one it took.
    map.loseObjective(*added.back());
    added.pop_back();
    Objective* const last = add(OBJECTIVE_DESTROY_UNITS);
    open.Aim(static_cast<TargetParameter&>(*last->parameters[0]), Truck);
    const std::string aimed = open.Text();
    Undo();
    CHECK(open.Text() != aimed);
    Redo();
    CHECK_EQ(open.Text(), aimed);
    map.loseObjective(*last);
    std::ranges::for_each(added, [&map](Objective* objective) { map.loseObjective(*objective); });

    // The Objectives box, which is no step, has one about it on its new side.
    Objective* const since = add(OBJECTIVE_DESTROY_UNITS);
    open.Aim(static_cast<TargetParameter&>(*since->parameters[0]), Truck);
    const std::string with = open.Text();
    CHECK(with.contains("destroy units"));
    Undo();
    CHECK(MCEditorTestGame::Said().contains("This Harasser is the target of objective"));
    CHECK_EQ(open.Text(), before);
    Redo();
    CHECK_EQ(open.Text(), with);
    static_cast<void>(MCEditorTestGame::Said());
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
    edit.choosePilot(4);
    edit.choosePaintScheme(2);
    CHECK_EQ(StepsOf(edit), 1);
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
/// A list without a choice, or a vehicle's one line of its crew, leaves a unit's rank and paint as the mission has them, so an
/// OK of a box left as it was is no change.
/// </summary>
TEST_CASE("Unit settings: a rank or a paint that isn't in its list stays")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    constexpr int32_t NoChoice = -1;
    constexpr int32_t Rank = 4;
    constexpr int32_t OtherPaint = 99;
    OpenMap open("unit-not-listed");

    for (const POINT& cell : {Car, Hunter})
    {
        MoverObject& unit = open.UnitAt(cell);
        unit.rank = Rank;
        unit.paintScheme = OtherPaint;
        const std::string before = open.Text();
        UnitSettingsEdit edit(open.Map(), unit);
        CHECK_EQ(edit.pilot(), Rank);
        CHECK_EQ(edit.paintScheme(), OtherPaint);
        edit.choosePilot(NoChoice);
        edit.choosePilot(static_cast<int32_t>(edit.pilots().size()));
        edit.choosePaintScheme(NoChoice);
        edit.choosePaintScheme(static_cast<int32_t>(UnitSettingsEdit::paintSchemes().size()));

        if (!edit.isMech())
        {
            edit.choosePilot(0);
        }

        CHECK_EQ(StepsOf(edit), 0);
        CHECK_EQ(unit.rank, Rank);
        CHECK_EQ(unit.paintScheme, OtherPaint);
        CHECK_EQ(open.Text(), before);
    }

    UnitSettingsEdit mech(open.Map(), open.UnitAt(Hunter));
    mech.choosePilot(0);
    mech.choosePaintScheme(0);
    CHECK_EQ(StepsOf(mech), 1);
    CHECK_EQ(open.UnitAt(Hunter).rank, 0);
    CHECK_EQ(open.UnitAt(Hunter).paintScheme, 0);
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
    CHECK_EQ(StepsOf(edit), 1);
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
    chasing.order().leastValue = "10000";
    chasing.showOrder(0);
    const auto refused = chasing.accept();
    CHECK_EQ(SaidOf(refused),
             "Type 350 or more for Chase, or leave it blank. It cannot be less than the Engage Radius.");
    CHECK(refused->at == At::OrderChase);
    CHECK_EQ(chasing.shownOrder(), Last);
    chasing.order().radius = 0;
    CHECK_EQ(SaidOf(chasing.accept()), "Type a number from 275 to 10000 for Chase, or leave it blank.");
    chasing.order().chase = "275";
    CHECK_EQ(StepsOf(chasing), 1);
    const std::string after = open.Text();
    CHECK(after.contains("\"chase\": 275"));
    CHECK(after.contains(std::format("\"least value\": {}", MCMissionLimit::TargetValue)));

    // Not another as it's accepted again as it is; blank again, it's as it was before.
    UnitSettingsEdit same(open.Map(), hunter);
    same.showOrder(Last);
    CHECK_EQ(Text(same.order().chase), "275");
    CHECK_EQ(StepsOf(same), 0);
    CHECK_EQ(open.Text(), after);

    // A radius past the chase it has is refused; one the mission's text had so isn't, for the game follows as far.
    UnitSettingsEdit farther(open.Map(), hunter);
    farther.showOrder(Last);
    farther.order().radius = Long;
    CHECK(SaidOf(farther.accept()).starts_with("Type 650 or more for Chase"));
    hunter.brain->then.back()->engageRadius.value = 650.0f;
    const std::string kept = open.Text();
    UnitSettingsEdit nearer(open.Map(), hunter);
    CHECK_EQ(StepsOf(nearer), 0);
    CHECK_EQ(open.Text(), kept);
    UnitSettingsEdit without(open.Map(), hunter);
    without.showOrder(Last);
    without.order().chase = "";
    without.order().leastValue = "";
    without.focusFire = false;
    CHECK_EQ(StepsOf(without), 1);
    CHECK(!open.Text().contains("chase"));
    CHECK(!open.Text().contains("least value"));
    CHECK(!open.Text().contains("focus fire"));
}

/// <summary>
/// A chase and a least value the scripts don't take are refused, too low or too high, with the field that has it, also when
/// another order was shown since. Nothing else is said for a blank one.
/// </summary>
TEST_CASE("Unit settings: a chase or a least value out of its range is refused, not made another")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    constexpr int32_t Long = 3;
    constexpr size_t Last = 2;
    constexpr const char* ChaseSaid = "Type a number from 275 to 10000 for Chase, or leave it blank.";
    constexpr const char* LeastSaid = "Type a number from 1 to 10000 for Least Enemy Value, or leave it blank.";
    OpenMap open("unit-ranges");
    const std::string before = open.Text();
    MoverObject& hunter = open.UnitAt(Hunter);
    UnitSettingsEdit edit(open.Map(), hunter);
    edit.showOrder(Last);

    for (const auto& [chase, leastValue] :
         {std::pair("0", ""), std::pair("274", ""), std::pair("10001", ""), std::pair("10080", "1"),
          std::pair("99999999999", ""), std::pair("", "0"), std::pair("275", "10001"), std::pair("10000", "99999")})
    {
        edit.showOrder(Last);
        edit.order().chase = chase;
        edit.order().leastValue = leastValue;
        edit.showOrder(0);
        const auto refused = edit.accept();
        const bool isChase = std::string_view(leastValue).size() < 2 && std::string_view(leastValue) != "0";
        CHECK_EQ(SaidOf(refused), isChase ? ChaseSaid : LeastSaid);
        REQUIRE(refused.has_value());
        CHECK(refused->at == (isChase ? At::OrderChase : At::OrderLeastValue));
        CHECK_EQ(edit.shownOrder(), Last);
        CHECK_EQ(Text(edit.order().chase), chase);
        CHECK_EQ(Text(edit.order().leastValue), leastValue);
    }

    edit.order().radius = Long;
    edit.order().leastValue = "";
    edit.order().chase = "10001";
    CHECK_EQ(SaidOf(edit.accept()), "Type a number from 650 to 10000 for Chase, or leave it blank.");
    edit.order().chase = "0";
    CHECK(SaidOf(edit.accept()).starts_with("Type 650 or more for Chase"));
    CHECK_EQ(open.Text(), before);

    edit.order().chase = "10000";
    edit.order().leastValue = "10000";
    CHECK_EQ(StepsOf(edit), 1);
    CHECK(open.Text().contains("\"chase\": 10000"));
    CHECK(open.Text().contains("\"least value\": 10000"));
}

/// <summary>
/// A chase nearer than its order's engage radius, as a mission's text may have it, is let be for that order alone, wherever it
/// is in the list: not for another with the same numbers, nor once that order is gone or has been changed.
/// </summary>
TEST_CASE("Unit settings: a near chase the mission had is right for its own order alone")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    constexpr int32_t Long = 3;
    constexpr size_t Last = 2;
    OpenMap open("unit-own-chase");
    MoverObject& hunter = open.UnitAt(Hunter);
    UnitBrain& near = *hunter.brain->then.back();
    near.engageRadius.value = 650.0f;
    near.chase = 300;
    near.until.hit = true;
    const std::string before = open.Text();

    UnitSettingsEdit moved(open.Map(), hunter);
    moved.showOrder(Last);
    moved.moveOrder(-1);
    moved.moveOrder(-1);
    CHECK_EQ(Text(moved.order().chase), "300");
    moved.showOrder(1);
    moved.showOrder(0);
    CHECK_EQ(OrdersOf(moved), "1. Attack, 2. Patrol (loop), 3. Destroy Unit");
    CHECK_EQ(StepsOf(moved), 1);
    CHECK(open.Text().contains("\"chase\": 300"));
    Undo();
    REQUIRE_EQ(open.Text(), before);

    const auto giveSame = [](UnitSettingsEdit& edit)
    {
        edit.order().radius = Long;
        edit.order().chase = "300";
    };

    UnitSettingsEdit both(open.Map(), hunter);
    giveSame(both);
    CHECK(SaidOf(both.accept()).starts_with("Type 650 or more for Chase"));
    CHECK_EQ(both.shownOrder(), size_t{0});

    UnitSettingsEdit gone(open.Map(), hunter);
    gone.showOrder(Last);
    gone.removeOrder();
    giveSame(gone);
    CHECK(SaidOf(gone.accept()).starts_with("Type 650 or more for Chase"));

    // Another kind of order in its place isn't the mission's.
    UnitSettingsEdit other(open.Map(), hunter);
    other.showOrder(Last);
    other.changeKind(BRAIN_SENTRY);
    giveSame(other);
    CHECK(SaidOf(other.accept()).starts_with("Type 650 or more for Chase"));

    UnitSettingsEdit nearer(open.Map(), hunter);
    nearer.showOrder(Last);
    nearer.order().chase = "301";
    CHECK(SaidOf(nearer.accept()).starts_with("Type 650 or more for Chase"));
    CHECK_EQ(open.Text(), before);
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
    CHECK_EQ(StepsOf(mech), 1);
    CHECK_EQ(unitTypeNameOf(hunter), "Mad Cat W");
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
    CHECK_EQ(StepsOf(edit), 1);
    CHECK(truck.equipment.has_value());
    CHECK(truck.equipment == car.equipment);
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
        const OwnGame own("unit-window", Mission);
        RunWindow(own.Game,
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
                              "type 0\n"
                              "click #chase-box\n"
                              "type 300\n"
                              "click line #orders Go To\n"
                              "answer ok\n"
                              "click #ok\n"
                              "expect message Type 650 or more for Chase\n"
                              "expect text #orders 3. Attack\n"
                              // The number refused is selected: what is typed takes its place.
                              "type 900\n"
                              "expect value #chase-box 900\n"
                              "expect value #least-value-box 0\n"
                              "answer ok\n"
                              "key Enter\n"
                              "expect message for Least Enemy Value\n"
                              "type 200\n"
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
                  "message: Type 650 or more for Chase, or leave it blank. It cannot be less than the Engage Radius.\n"
                  "message: Type a number from 1 to 10000 for Least Enemy Value, or leave it blank.\n");
        MapDocument document;
        REQUIRE(document.openMissions() != nullptr);
        REQUIRE(document.openMission(CString(std::string(OwnMap).c_str()), true));
        byWindow = MCMissionText(missionOf(*document.map));
    }

    OpenMap open("unit-settings");
    UnitSettingsEdit edit(open.Map(), open.UnitAt(Hunter));
    edit.choosePaintScheme(1);
    edit.choosePilot(4);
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
    CHECK_EQ(StepsOf(edit), 1);
    CHECK_EQ(byWindow, open.Text());
}

#endif
