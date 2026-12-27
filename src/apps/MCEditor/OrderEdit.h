#pragma once

#include "ParameterEdit.h"
#include "UnitBrain.h"

#include <cstdint>
#include <memory>
#include <optional>
#include <vector>

class EditorMap;

// Port-only (Redux HD): an order of a unit as its box shows it, apart from the window: what it offers, and what its OK takes
// or refuses. Windows' is UnitOrdersDialog, the other systems' window/UnitBoxes.h's.

/// <summary>The name of the orders of kind <paramref name="type"/> (<see cref="BrainType"/>), as the boxes list it.</summary>
CString orderKindName(int32_t type);
/// <summary>The kinds' names, a kind's in its place.</summary>
std::vector<CString> orderKindNames();
/// <summary>Whether an order of kind <paramref name="type"/> ends the list: to leave the map, or to begin again.</summary>
bool isLastOrder(int32_t type);

/// <summary>An order being edited. The order itself changes as it's taken (<see cref="take"/>).</summary>
class OrderEdit
{
public:
    /// <summary>
    /// The order <paramref name="order"/>, which it doesn't own, of a unit of side <paramref name="side"/>, whose targets it
    /// picks.
    /// </summary>
    OrderEdit(UnitBrain& order, int32_t side);

    int32_t kind() const { return _order.type; }
    /// <summary>What the unit does, in a sentence or two.</summary>
    CString description() const;

    /// <summary>Whether it has the values most orders have: the engage radius, the tactic and the move speed.</summary>
    bool hasCommonValues() const { return _order.parameterCount() > 0; }
    /// <summary>
    /// The engage radii to choose from (MCEngageRadii). One a mission's text gives that isn't one of them is a line of its own.
    /// </summary>
    std::vector<CString> radii() const;
    /// <summary>
    /// The tactics to choose from, without those that are for no other's order: the order's own is among them all the same.
    /// </summary>
    std::vector<CString> tactics() const;
    static std::vector<CString> speeds();

    // What the box's controls have.

    /// <summary>The radius' and the tactic's places in their lists; -1 for none, which leaves the order's.</summary>
    int32_t radius = -1;
    int32_t tactic = -1;
    bool isRunning = false;
    /// <summary>The numbers as they're typed, empty for none: the rounds of a patrol, and what ends the order.</summary>
    CString rounds;
    CString endAfter;
    bool endsWhenHit = false;
    CString endAtEnemy;
    CString endAtHealth;
    /// <summary>
    /// How far away it follows an enemy, in metres, and what one must be worth before it attacks it, as typed; empty for as
    /// without. An order with the common values has them.
    /// </summary>
    CString chase;
    CString leastValue;

    /// <summary>The most characters of a number of an order.</summary>
    static constexpr int32_t LONGEST_NUMBER = 5;

    /// <summary>
    /// The fields of its own values, in their order; null for a value that has none. <see cref="valueType"/> says of what
    /// type each is.
    /// </summary>
    const std::vector<std::shared_ptr<ParameterEdit>>& fields() const { return _fields; }
    ParameterType valueType(size_t field) const;
    /// <summary>What is to be destroyed and to be captured for it to end; none for an order that can't end so.</summary>
    const std::vector<std::shared_ptr<ParameterEdit>>& endFields() const { return _endFields; }
    /// <summary>The columns the box's lists and fields stand in.</summary>
    static constexpr int32_t COLUMNS = 4;

    /// <summary>Where a field stands in its row.</summary>
    struct Place
    {
        int32_t column = 0;
        /// <summary>How many columns it takes.</summary>
        int32_t columns = 1;
    };

    /// <summary>
    /// The places of its own values' <see cref="fields"/>, from the left, those without a field aside; a patrol's rounds are
    /// in the last column. A path takes all the columns that would stay empty, a target's name one of them.
    /// </summary>
    std::vector<Place> places() const;
    /// <summary>Whether it's a patrol, which goes round a number of times.</summary>
    bool hasRounds() const { return kind() == BRAIN_CIRCLE || kind() == BRAIN_PATROL; }
    /// <summary>Whether something can end it: to leave the map, or to begin again, is the last a unit does.</summary>
    bool canEnd() const { return !isLastOrder(kind()); }

    /// <summary>Puts what the controls and the fields have in the order.</summary>
    /// <remarks>
    /// 0x004193b0, which then names the values left unset, as <see cref="unset"/>. An engage radius or a tactic with no line
    /// chosen keeps the order's (the original writes the list's -1).
    /// </remarks>
    void take(EditorMap& map);

    /// <summary>A value of the order that isn't set.</summary>
    struct Unset
    {
        /// <summary>What to say of it.</summary>
        CString message;
        /// <summary>Its place among the <see cref="fields"/>.</summary>
        size_t field = 0;
    };

    /// <summary>The first of its own values that isn't set, once taken; none when all are.</summary>
    std::optional<Unset> unset() const;

    /// <summary>A number typed that the order can't have.</summary>
    struct WrongNumber
    {
        /// <summary>What to say of it: which numbers it can.</summary>
        CString message;
        /// <summary>Whether it's <see cref="leastValue"/>; <see cref="chase"/> else.</summary>
        bool isLeastValue = false;
    };

    /// <summary>
    /// Which of <see cref="chase"/> and <see cref="leastValue"/> is one the scripts don't take, once taken; none when both are
    /// right. A chase nearer than the order attacks an enemy is wrong too, but not one the order had already with that engage
    /// radius: the game follows as far as it engages then.
    /// </summary>
    std::optional<WrongNumber> wrongNumber() const;

private:
    /// <summary>Has the numbers of its rounds and its end as the order has them.</summary>
    void showNumbers();
    /// <summary>The value of field <paramref name="field"/>; null for one the order hasn't.</summary>
    Parameter* valueOf(size_t field) const;

    UnitBrain& _order;
    /// <summary>The order's own radius when it's none of MCEngageRadii, 0 else.</summary>
    int32_t _otherRadius = 0;
    /// <summary>The chase and the engage radius that the order had at first.</summary>
    CString _chaseBefore;
    float _radiusBefore;
    /// <summary>The tactics (MCMissionWords::Tactics) the list has, a line each, whatever the order's is once taken.</summary>
    std::vector<int32_t> _tactics;
    std::vector<std::shared_ptr<ParameterEdit>> _fields;
    std::vector<std::shared_ptr<ParameterEdit>> _endFields;
};
