#include "stdafx.h"
#include "UnitSettingsEdit.h"
#include "EditorMap.h"
#include "EditorText.h"
#include "MissionFile.h"
#include "MissionForce.h"
#include "MissionForceAction.h"
#include "MissionForceEdit.h"
#include "MissionStock.h"
#include "MoverObject.h"
#include "ObjectLibrary.h"
#include "UndoList.h"
#include "UnitSettingsAction.h"
#include "mission/MCMissionSource.h"
#include "network/MCMapUnits.h"
#include "resource.h"

#include <algorithm>
#include <iterator>
#include <utility>

namespace
{
    /// <summary>The pilot ranks a 'Mech's list offers (Vehicle Crew, Green and on).</summary>
    constexpr int32_t RANK_COUNT = 5;
    /// <summary>The paint schemes' names start at Red/White.</summary>
    constexpr UINT FIRST_PAINT_SCHEME_NAME = IDS_RED_WHITE;
    constexpr const char* VARIANT_NAMES[] = {"A", "W", "J"};
    /// <summary>The Alignment choices' names, a solo map's; a match map's teams and its third side.</summary>
    constexpr const char* ALLIED = "Allied";
    constexpr const char* ENEMY = "Enemy";
    constexpr const char* THIRD = "Third side";
    /// <summary>The sides, and a match map's third side.</summary>
    constexpr int32_t ENEMY_SIDE = 1;
    constexpr int32_t PLAYER_SIDE = 2;
    constexpr int32_t THIRD_SIDE = 3;
    /// <summary>The Alignment choices' sides; the third only on a match map.</summary>
    constexpr int32_t ALIGNMENT_SIDES[] = {PLAYER_SIDE, ENEMY_SIDE, THIRD_SIDE};

    /// <summary>The Alignment choice of a unit of <paramref name="side"/>: the third side's only on a match map.</summary>
    int32_t alignmentOf(int32_t side, bool isMatch)
    {
        if (side == PLAYER_SIDE)
        {
            return 0;
        }

        return side == THIRD_SIDE && isMatch ? 2 : 1;
    }

    std::vector<CString> textsFrom(UINT first, int32_t count)
    {
        std::vector<CString> texts;

        for (int32_t i = 0; i < count; i++)
        {
            texts.push_back(resourceText(first + static_cast<UINT>(i)));
        }

        return texts;
    }

    /// <summary>What a unit of entry <paramref name="entry"/> (MCUnitEntry) has chosen.</summary>
    UnitSettingsEdit::Entry entryOf(int32_t entry)
    {
        switch (entry)
        {
            case MCUnitEntry::InPlay:
                return UnitSettingsEdit::Entry::InPlay;
            case MCUnitEntry::OutOfPlay:
                return UnitSettingsEdit::Entry::OutOfPlay;
            case MCUnitEntry::Asleep:
                return UnitSettingsEdit::Entry::Asleep;
            default:
                return UnitSettingsEdit::Entry::ComesIn;
        }
    }

    /// <summary>Whether what orders of kind <paramref name="type"/> are about depends on the unit's side.</summary>
    bool dependsOnSide(int32_t type)
    {
        return type == BRAIN_GUARD || type == BRAIN_DESTROY || type == BRAIN_KILL || type == BRAIN_ESCORT;
    }
}

const int32_t UnitSettingsEdit::LONGEST_REPAIRS_AT =
    static_cast<int32_t>(std::to_string(MCMissionLimit::Percent).size());
const int32_t UnitSettingsEdit::LONGEST_SCRIPT = static_cast<int32_t>(MCMissionLimit::Name);

UnitSettingsEdit::ListedOrder::ListedOrder(std::unique_ptr<UnitBrain> brain, int32_t side)
    : order(std::move(brain)), edit(std::make_unique<OrderEdit>(*order, side))
{
}

UnitSettingsEdit::UnitSettingsEdit(EditorMap& map, MoverObject& mover)
    : _map(map)
    , _mover(mover)
    , _title(objectLibrary->moverName(mover.id))
    , _alignment(alignmentOf(mover.side, map.isMatchMap()))
    , _targetsSide(side())
    , _paintScheme(mover.paintScheme)
    , _pilot(mover.rank)
    , _equipment(mover.equipment)
{
    for (EditorObject* object : map.movers)
    {
        if (object->selected)
        {
            _selected.push_back(static_cast<MoverObject*>(object));
        }
    }

    if (isMech())
    {
        variant = static_cast<MechObject&>(mover).variant;
    }

    entry = entryOf(mover.entryTime);

    if (entry == Entry::ComesIn)
    {
        entryTime = MCUnitEntryTimeText(mover.entryTime).c_str();
    }

    repairsAt = numberFieldText(mover.repairsAt);
    focusFire = mover.focusFire;
    script = mover.script.c_str();

    // The unit's own orders, copied.
    std::unique_ptr<UnitBrain> first(mover.brain->clone());
    std::vector<std::unique_ptr<UnitBrain>> then = std::exchange(first->then, {});
    _orders.emplace_back(std::move(first), _targetsSide);

    for (std::unique_ptr<UnitBrain>& next : then)
    {
        _orders.emplace_back(std::move(next), _targetsSide);
    }
}

bool UnitSettingsEdit::isMech() const
{
    return objectIdClass(_mover.id) == OBJECT_CLASS_MECH;
}

bool UnitSettingsEdit::isInfantry() const
{
    return objectLibrary->isInfantry(_mover.id);
}

std::vector<CString> UnitSettingsEdit::alignments() const
{
    return _map.isMatchMap() ? std::vector<CString>{resourceText(IDS_SIDE_TEAM_1), resourceText(IDS_SIDE_TEAM_2), THIRD}
                             : std::vector<CString>{ALLIED, ENEMY};
}

int32_t UnitSettingsEdit::side() const
{
    return ALIGNMENT_SIDES[_alignment];
}

UnitSettingsEdit::SideChange UnitSettingsEdit::changeAlignment(int32_t choice, const Ask& ask)
{
    // Port-only (Redux HD): the side it has already, whose button Windows tells of too: the original asked, and a Yes took
    // the orders away.
    if (choice == _alignment)
    {
        return SideChange::Changed;
    }

    const int32_t own = alignmentOf(_mover.side, _map.isMatchMap());

    // What refers to the unit goes when it changes sides: asked about once, as its own side is left.
    if (choice != own && _alignment == own && !EditorMap::askToChangeSide(_mover, _map.referencesTo(_mover), ask))
    {
        return SideChange::Refused;
    }

    const bool resetsOrders =
        std::ranges::any_of(_orders, [](const ListedOrder& listed) { return dependsOnSide(listed.order->type); });

    if (resetsOrders && !ask(resourceText(IDS_CHANGING_THIS_UNITS_ALIGNMENT)))
    {
        return SideChange::Refused;
    }

    // Port: the original's orders pick for the new side even when it's refused.
    _targetsSide = ALIGNMENT_SIDES[choice];

    if (resetsOrders)
    {
        // Back to attack orders.
        _orders.clear();
        _orders.emplace_back(std::unique_ptr<UnitBrain>(createBrain(BRAIN_ATTACK)), _targetsSide);
        _shown = 0;
    }

    _alignment = choice;
    return resetsOrders ? SideChange::OrdersReset : SideChange::Changed;
}

CString UnitSettingsEdit::unitNumber() const
{
    return MCUnitNumberText(_map.unitPartId(_mover, side())).c_str();
}

std::vector<CString> UnitSettingsEdit::variants()
{
    return {std::begin(VARIANT_NAMES), std::end(VARIANT_NAMES)};
}

std::vector<CString> UnitSettingsEdit::paintSchemes()
{
    return textsFrom(FIRST_PAINT_SCHEME_NAME, PAINT_SCHEME_COUNT);
}

std::vector<CString> UnitSettingsEdit::pilots() const
{
    return textsFrom(IDS_RANK_VEHICLE_CREW, isMech() ? RANK_COUNT : 1);
}

void UnitSettingsEdit::choosePaintScheme(int32_t line)
{
    if (line >= 0 && line < PAINT_SCHEME_COUNT)
    {
        _paintScheme = line;
    }
}

void UnitSettingsEdit::choosePilot(int32_t line)
{
    if (isMech() && line >= 0 && line < RANK_COUNT)
    {
        _pilot = line;
    }
}

CString UnitSettingsEdit::orderLine(size_t index) const
{
    CString line;
    line.Format("%d. %s", static_cast<int>(index) + 1, static_cast<LPCTSTR>(orderKindName(_orders[index].order->type)));
    return line;
}

void UnitSettingsEdit::showOrder(size_t index)
{
    order().take(_map);
    _shown = index;
}

void UnitSettingsEdit::changeKind(int32_t kind)
{
    std::unique_ptr<UnitBrain> changed(createBrain(kind));

    // To leave the map, or to begin again, ends the list.
    if (!isLastOrder(kind))
    {
        order().take(_map);
        changed->until = _orders[_shown].order->until;
    }

    _orders[_shown] = ListedOrder(std::move(changed), _targetsSide);
}

bool UnitSettingsEdit::canAddOrder() const
{
    return _orders.size() < MCMissionLimit::Orders;
}

void UnitSettingsEdit::addOrder()
{
    if (canAddOrder())
    {
        const size_t added = _shown + 1;
        order().take(_map);
        _orders.emplace(_orders.begin() + static_cast<ptrdiff_t>(added),
                        std::unique_ptr<UnitBrain>(createBrain(BRAIN_GOTO)), _targetsSide);
        _shown = added;
    }
}

void UnitSettingsEdit::removeOrder()
{
    if (canRemoveOrder())
    {
        _orders.erase(_orders.begin() + static_cast<ptrdiff_t>(_shown));
        _shown = (std::min)(_shown, _orders.size() - 1);
    }
}

void UnitSettingsEdit::moveOrder(int32_t places)
{
    if (canMoveOrder(places))
    {
        const size_t to = _shown + static_cast<size_t>(places);
        std::swap(_orders[_shown], _orders[to]);
        _shown = to;
    }
}

std::string UnitSettingsEdit::typeName() const
{
    return unitTypeNameOf(_mover, variant);
}

CString UnitSettingsEdit::equipmentText() const
{
    // Its box opens: a button's name says so by its dots.
    return resourceText(_equipment.has_value() ? IDS_EQUIPMENT_OWN : IDS_EQUIPMENT_STOCK) + "...";
}

std::vector<MoverObject*> UnitSettingsEdit::unitsToEquip() const
{
    const bool areOneType = std::ranges::all_of(_selected, [type = typeName()](const MoverObject* unit)
                                                { return unitTypeNameOf(*unit) == type; });
    return areOneType && std::ranges::contains(_selected, &_mover) ? _selected : std::vector<MoverObject*>{&_mover};
}

void UnitSettingsEdit::setEquipment(std::optional<std::vector<MCNamedCount>> equipment, std::vector<MoverObject*> units)
{
    _equipment = std::move(equipment);
    _equipped = std::move(units);
}

std::optional<int32_t> UnitSettingsEdit::entryNow() const
{
    switch (entry)
    {
        case Entry::ComesIn:
            return MCUnitEntryTimeOf(static_cast<LPCTSTR>(entryTime));
        case Entry::OutOfPlay:
            return MCUnitEntry::OutOfPlay;
        case Entry::Asleep:
            return MCUnitEntry::Asleep;
        default:
            return MCUnitEntry::InPlay;
    }
}

std::optional<UnitSettingsEdit::Refusal> UnitSettingsEdit::checkOrders()
{
    for (size_t i = 0; i < _orders.size(); i++)
    {
        UnitBrain& order = *_orders[i].order;
        const bool isUnset = std::ranges::any_of(order.values(), [](const OrderValue& value)
                                                 { return !value.ends && !value.value.isSet(); });
        Refusal refusal;

        if (order.referencesObject(_mover, _map))
        {
            refusal.message = resourceText(IDS_ORDER_TARGETS_ITSELF);
        }
        else if (i + 1 < _orders.size() && !order.ends())
        {
            refusal.message.Format(IDS_ORDER_NEVER_ENDS, static_cast<int>(i) + 1,
                                   static_cast<LPCTSTR>(orderKindName(order.type)));
        }
        else if (i == 0 && order.type == BRAIN_START_OVER)
        {
            refusal.message = resourceText(IDS_ORDER_STARTS_OVER_FIRST);
        }
        else if (const std::optional<OrderEdit::WrongNumber> wrong = _orders[i].edit->wrongNumber(); wrong.has_value())
        {
            refusal = {.message = wrong->message,
                       .at = wrong->isLeastValue ? Refusal::At::OrderLeastValue : Refusal::At::OrderChase};
        }

        if (!isUnset && refusal.message.IsEmpty())
        {
            continue;
        }

        if (i != _shown)
        {
            showOrder(i);
        }

        // A value left unset is what's said first.
        if (const std::optional<OrderEdit::Unset> unset = _orders[i].edit->unset(); unset.has_value())
        {
            refusal = {.message = unset->message, .at = Refusal::At::OrderValue, .field = unset->field};
        }

        return refusal;
    }

    return std::nullopt;
}

std::optional<UnitSettingsEdit::Refusal> UnitSettingsEdit::checkEquipment() const
{
    if (!_equipment.has_value())
    {
        return std::nullopt;
    }

    // Another variant may not carry what the one before did.
    MissionStock stock;
    const std::optional<MCEquippedUnit> unit = equipUnit(stock, typeName(), *_equipment);
    return unit.has_value() && !unit->Mistakes.empty()
               ? std::optional(
                     Refusal{.message = sentenceOf(unit->Mistakes.front().What).c_str(), .at = Refusal::At::Equipment})
               : std::nullopt;
}

std::unique_ptr<EquipmentAction> UnitSettingsEdit::giveEquipment()
{
    // With another variant picked since, it's what that one carries: the others keep theirs.
    std::erase_if(_equipped, [this, type = typeName()](const MoverObject* unit)
                  { return unit != &_mover && unitTypeNameOf(*unit) != type; });
    return equipUnits(static_cast<LPCTSTR>(resourceText(IDS_EQUIPMENT)), _map, _equipped, _equipment, _mover,
                      isMech() ? std::optional(variant) : std::nullopt);
}

std::optional<UnitSettingsEdit::Refusal> UnitSettingsEdit::accept()
{
    // The time it comes in at is checked before anything is taken.
    const std::optional<int32_t> entryTaken = entryNow();

    if (!entryTaken.has_value())
    {
        return Refusal{.message = resourceText(IDS_ENTRY_TIME_WRONG), .at = Refusal::At::EntryTime};
    }

    order().take(_map);

    if (std::optional<Refusal> refused = checkOrders(); refused.has_value())
    {
        return refused;
    }

    if (std::optional<Refusal> refused = checkEquipment(); refused.has_value())
    {
        return refused;
    }

    CString typed = script;
    typed.Trim();
    // The side it's on already stays, also one that has no line of its own.
    const bool isOnOwnSide = _alignment == alignmentOf(_mover.side, _map.isMatchMap());
    UnitSettings settings{.side = isOnOwnSide ? _mover.side : side(),
                          .rank = _pilot,
                          .paintScheme = _paintScheme,
                          .entryTime = *entryTaken,
                          .repairsAt = typedNumber(repairsAt, MCMissionLimit::Percent),
                          .focusFire = focusFire,
                          .script = std::string(typed.GetString()),
                          // Another pilot in the box is that one's own.
                          .pilotFile = _pilot == _mover.rank && _paintScheme == _mover.paintScheme ? _mover.pilotFile
                                                                                                   : std::string(),
                          .orders = std::move(_orders.front().order)};
    std::ranges::transform(_orders.begin() + 1, _orders.end(), std::back_inserter(settings.orders->then),
                           [](ListedOrder& listed) { return std::move(listed.order); });
    // The unit has them now.
    _orders.clear();

    // EB-136 fixed: the original doesn't mark the mission changed, so a session of only unit settings (orders, pilot, paint,
    // side, and in Redux HD the entry time) was lost without the question to save it on closing: a step to undo marks it.
    // EB-153 fixed: what refers to the unit goes with its side here, by the leave given as the side was chosen. The original
    // takes it away then, so that Cancel doesn't bring it back, and only the first objective of several.
    if (std::unique_ptr<UnitSettingsAction> action =
            giveUnitSettings(_map, _mover, std::move(settings), giveEquipment());
        action != nullptr)
    {
        undoList->push(action.release());
    }

    return std::nullopt;
}
