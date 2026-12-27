#pragma once

#include "OrderEdit.h"
#include "mission/MCMissionForce.h"

#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

class EditorMap;
class MoverObject;

// Port-only (Redux HD): a unit's settings as their box shows them, apart from the window: what it offers, what it asks, and
// what its OK takes or refuses. Windows' is UnitSettingsDialog, the other systems' window/UnitBoxes.h's.

/// <summary>
/// A unit's alignment, variant, paint scheme, pilot, equipment, when it comes into play, and its orders, a list that it does
/// one after the other. The unit changes as they're accepted.
/// </summary>
class UnitSettingsEdit
{
public:
    /// <summary>Asks the map maker something, with Yes and No; whether it's yes.</summary>
    using Ask = std::function<bool(const CString&)>;

    UnitSettingsEdit(EditorMap& map, MoverObject& mover);

    /// <summary>The unit's type, which the box is named after.</summary>
    const CString& title() const { return _title; }
    /// <summary>Whether it's a 'Mech, with variants and a pilot of a rank: a vehicle has its crew alone.</summary>
    bool isMech() const;
    /// <summary>Whether it's an Elemental, which always has the same weapons and which no bay takes.</summary>
    bool isInfantry() const;

    // Its side.

    /// <summary>What choosing a side came to.</summary>
    enum class SideChange : uint8_t
    {
        /// <summary>Nothing, after a No.</summary>
        Refused,
        Changed,
        /// <summary>It changed, and the unit's orders are one to attack: there are others to show.</summary>
        OrdersReset,
    };

    /// <summary>The sides to choose from: a match map has a third.</summary>
    std::vector<CString> alignments() const;

    int32_t alignment() const { return _alignment; }
    /// <summary>
    /// Chooses the side <paramref name="choice"/>, asking first about what refers to the unit, which goes with its side as it's
    /// accepted, and about orders whose targets depend on the side, which are all reset. The side it's on already changes
    /// nothing.
    /// </summary>
    /// <remarks>0x004379a0 and 0x00419670.</remarks>
    SideChange changeAlignment(int32_t choice, const Ask& ask);
    /// <summary>The unit's number in play on the side chosen ("Unit 0x2a4").</summary>
    CString unitNumber() const;

    // What the box's controls have.

    /// <summary>A 'Mech's variant, from A.</summary>
    int32_t variant = 0;
    int32_t paintScheme = 0;
    int32_t pilot = 0;
    static std::vector<CString> variants();
    static std::vector<CString> paintSchemes();
    std::vector<CString> pilots() const;

    /// <summary>When it comes into play.</summary>
    enum class Entry : uint8_t
    {
        InPlay,
        /// <summary>At <see cref="entryTime"/>.</summary>
        ComesIn,
        OutOfPlay,
        /// <summary>There, till an event wakes it.</summary>
        Asleep,
    };

    Entry entry = Entry::InPlay;
    /// <summary>The time as it's typed: "3:00".</summary>
    CString entryTime;
    static constexpr int32_t LONGEST_ENTRY_TIME = 5;
    /// <summary>How much of it is left, in percent, when it goes for repairs, as it's typed; empty for never.</summary>
    CString repairsAt;
    static const int32_t LONGEST_REPAIRS_AT;
    /// <summary>Whether it prefers the enemy that most units of its side fire at.</summary>
    bool focusFire = false;
    /// <summary>The script it runs in place of its orders.</summary>
    CString script;
    static const int32_t LONGEST_SCRIPT;

    // Its orders.

    size_t orderCount() const { return _orders.size(); }
    /// <summary>Order <paramref name="index"/> as the list has it: "1. Attack".</summary>
    CString orderLine(size_t index) const;
    size_t shownOrder() const { return _shown; }
    /// <summary>The order shown, whose values the box edits; another object once another is shown, or its kind is another.</summary>
    OrderEdit& order() { return *_order; }
    const OrderEdit& order() const { return *_order; }
    /// <summary>Shows order <paramref name="index"/>, what was typed for the one shown before taken.</summary>
    void showOrder(size_t index);
    /// <summary>Gives the order shown's place to a new one of kind <paramref name="kind"/>, which ends when it did.</summary>
    /// <remarks>0x004377e0.</remarks>
    void changeKind(int32_t kind);
    bool canAddOrder() const;
    bool canRemoveOrder() const { return _orders.size() > 1; }
    bool canMoveOrder(int32_t places) const { return _shown + static_cast<size_t>(places) < _orders.size(); }
    /// <summary>Adds an order after the one shown, and shows it.</summary>
    void addOrder();
    void removeOrder();
    /// <summary>Swaps the order shown with the one <paramref name="places"/> after it.</summary>
    void moveOrder(int32_t places);

    // Its own equipment.

    /// <summary>The type of the unit with the variant chosen: "Mad Cat A".</summary>
    std::string typeName() const;
    /// <summary>What its button says: whether the unit has its type's equipment.</summary>
    CString equipmentText() const;
    const std::optional<std::vector<MCNamedCount>>& equipment() const { return _equipment; }
    /// <summary>
    /// The units its equipment goes to: all that were selected as the box opened when they're of its type, else this one.
    /// </summary>
    std::vector<MoverObject*> unitsToEquip() const;
    /// <summary>Gives <paramref name="units"/> the equipment <paramref name="equipment"/>, once accepted.</summary>
    void setEquipment(std::optional<std::vector<MCNamedCount>> equipment, std::vector<MoverObject*> units);

    /// <summary>What an OK was refused for.</summary>
    struct Refusal
    {
        enum class At : uint8_t
        {
            EntryTime,
            Equipment,
            /// <summary>The order shown.</summary>
            Order,
            /// <summary>Its value <see cref="field"/>.</summary>
            OrderValue,
            /// <summary>How far it follows an enemy in it.</summary>
            OrderChase,
        };

        CString message;
        At at = At::Order;
        /// <summary>The value's place among <see cref="OrderEdit::fields"/>.</summary>
        size_t field = 0;
    };

    /// <summary>
    /// Gives the unit what the box has: its orders, pilot, paint scheme, side, variant, equipment (one step to undo) and when
    /// it comes into play. With a new side, what refers to the unit goes. An order refused is the one shown.
    /// </summary>
    /// <returns>What's wrong, and nothing is taken; none when all is.</returns>
    /// <remarks>0x00437440.</remarks>
    std::optional<Refusal> accept();
    /// <summary>
    /// Whether the accepted settings are others than the unit had, but for its variant and equipment, which are a step to undo.
    /// </summary>
    bool isChanged() const { return _isChanged; }

private:
    int32_t side() const;
    /// <summary>Shows order <paramref name="index"/>, the one before taken already or gone.</summary>
    void show(size_t index);
    /// <summary>
    /// Asks about each objective that refers to the unit, and each unit whose orders target it, which a change of its side
    /// takes away.
    /// </summary>
    bool askToLose(const Ask& ask) const;
    /// <summary>The entry chosen, by the mission's numbers (MCUnitEntry); none for a time that isn't one.</summary>
    std::optional<int32_t> entryNow() const;
    /// <summary>
    /// Whether the orders can be done: every value is set, none waits for the unit itself, none that never ends has one
    /// after it, and each follows an enemy as far as it can. The first that can't is shown.
    /// </summary>
    std::optional<Refusal> checkOrders();
    /// <summary>
    /// What's wrong with how far <paramref name="order"/> follows an enemy; empty when it's right, and for what one of the
    /// unit's orders had already: the game follows as far as it engages then.
    /// </summary>
    CString wrongChaseOf(const UnitBrain& order) const;
    /// <summary>Whether the unit can have its own equipment with the variant chosen.</summary>
    std::optional<Refusal> checkEquipment() const;
    /// <summary>Gives the units the equipment the box set, and this one its variant, one step to undo.</summary>
    void giveEquipment();

    EditorMap& _map;
    MoverObject& _mover;
    CString _title;
    int32_t _alignment;
    /// <summary>The side whose targets the orders pick: the unit's, as chosen.</summary>
    int32_t _targetsSide;
    std::vector<std::unique_ptr<UnitBrain>> _orders;
    size_t _shown = 0;
    std::unique_ptr<OrderEdit> _order;
    std::optional<std::vector<MCNamedCount>> _equipment;
    /// <summary>
    /// The units selected as the box opened (a pick on the map left for another tool lets go of them), and those the
    /// equipment's box said it's for, once it set another.
    /// </summary>
    std::vector<MoverObject*> _selected;
    std::vector<MoverObject*> _equipped;
    bool _isChanged = false;
};
