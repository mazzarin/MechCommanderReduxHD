#include "stdafx.h"
#include "OrderEdit.h"
#include "EditorText.h"
#include "MapPickTool.h"
#include "mission/MCEventSentence.h"
#include "mission/MCMissionSource.h"
#include "resource.h"

#include <algorithm>
#include <iterator>
#include <limits>
#include <span>

namespace
{
    /// <summary>The kinds as the list has them, by <see cref="BrainType"/>.</summary>
    constexpr const char* KIND_NAMES[] = {
        "Attack",       "Sentry", "Guard",  "Go To", "Patrol (loop)", "Patrol (linear)", "Destroy Structure",
        "Destroy Unit", "Ambush", "Escort", "None",  "Withdraw",      "Start Over"};
    static_assert(std::size(KIND_NAMES) == BRAIN_START_OVER + 1);

    constexpr const char* RADIUS_NAMES[] = {"Zero", "Short", "Medium", "Long"};
    static_assert(std::size(RADIUS_NAMES) == MCEngageRadii.size());
    /// <summary>One that isn't one of them, in metres.</summary>
    constexpr char OTHER_RADIUS[] = "%d m";

    constexpr const char* SPEED_NAMES[] = {"Walk", "Run"};

    /// <summary>The values every order has come first in its table; the fields are for the rest.</summary>
    constexpr size_t FIRST_OWN_VALUE = 3;
    /// <summary>The orders' descriptions start with the attack's.</summary>
    constexpr UINT FIRST_ORDER_DESCRIPTION = IDS_ORDERS_THE_UNIT_TO;
    /// <summary>
    /// The game's tactics (MCMissionWords::Tactics) the list offers for no other's order: it has no code for a circle's,
    /// a match refuses a called strike's, and elementals to deploy are few units'.
    /// </summary>
    constexpr int32_t TACTICS_NOT_OFFERED[] = {14, 17, 19};

    /// <summary>The names of the numbers that are refused, as the boxes have them.</summary>
    constexpr char CHASE_NAME[] = "Chase";
    constexpr char LEAST_VALUE_NAME[] = "Least Enemy Value";
    /// <summary>An enemy worth nothing is worth no order.</summary>
    constexpr int32_t LEAST_VALUE_LEAST = 1;

    /// <summary>
    /// Whether <paramref name="typed"/> is blank, or a number from <paramref name="least"/> to <paramref name="most"/>.
    /// </summary>
    bool isBlankOrWithin(const CString& typed, int32_t least, int32_t most)
    {
        const int32_t number = typedNumber(typed, (std::numeric_limits<int32_t>::max)());
        return typed.IsEmpty() || (number >= least && number <= most);
    }

    int32_t placeOf(std::span<const int32_t> among, int32_t value)
    {
        const auto place = std::ranges::find(among, value);
        return place != among.end() ? static_cast<int32_t>(place - among.begin()) : -1;
    }

    /// <summary>The one of <paramref name="among"/> in place <paramref name="place"/>; null for none there.</summary>
    template <typename Values> const int32_t* chosenOf(const Values& among, int32_t place)
    {
        return place >= 0 && static_cast<size_t>(place) < std::size(among) ? &among[static_cast<size_t>(place)]
                                                                           : nullptr;
    }
}

CString orderKindName(int32_t type)
{
    return KIND_NAMES[type];
}

std::vector<CString> orderKindNames()
{
    return {std::begin(KIND_NAMES), std::end(KIND_NAMES)};
}

bool isLastOrder(int32_t type)
{
    return type == BRAIN_WITHDRAW || type == BRAIN_START_OVER;
}

OrderEdit::OrderEdit(UnitBrain& order, int32_t side)
    : _order(order), _chaseBefore(numberFieldText(order.chase)), _radiusBefore(order.engageRadius.value)
{
    const auto engages = static_cast<int32_t>(order.engageRadius.value);
    radius = placeOf(MCEngageRadii, engages);

    if (radius < 0 && engages > 0)
    {
        _otherRadius = engages;
        radius = static_cast<int32_t>(MCEngageRadii.size());
    }

    for (int32_t number = 0; number < static_cast<int32_t>(MCMissionWords::Tactics.size()); number++)
    {
        if (order.tactic.value == number || !std::ranges::contains(TACTICS_NOT_OFFERED, number))
        {
            _tactics.push_back(number);
        }
    }

    tactic = placeOf(_tactics, static_cast<int32_t>(order.tactic.value));
    isRunning = order.run.value;

    for (size_t field = 0; static_cast<int32_t>(FIRST_OWN_VALUE + field) < order.parameterCount(); field++)
    {
        // EB-094: the original makes a field of whatever its array holds for the other kinds.
        Parameter* const value = valueOf(field);
        _fields.push_back(value != nullptr ? ParameterEdit::make(*value, ordersTargetFilter(order.type, side))
                                           : nullptr);
    }

    showNumbers();
    OrderEnd& until = order.until;
    endsWhenHit = until.hit;
    chase = _chaseBefore;
    leastValue = numberFieldText(order.leastValue);

    if (canEnd())
    {
        until.destroyed.name.LoadString(IDS_END_WHEN_DESTROYED);
        until.captured.name.LoadString(IDS_END_WHEN_CAPTURED);
        _endFields.push_back(std::make_shared<TargetEdit>(until.destroyed, PICK_DESTROYABLE | PICK_WALLS, true));
        _endFields.push_back(std::make_shared<TargetEdit>(until.captured, PICK_CAPTURABLE));
    }
}

void OrderEdit::showNumbers()
{
    rounds = numberFieldText(_order.rounds);
    endAfter = numberFieldText(_order.until.seconds);
    endAtEnemy = numberFieldText(_order.until.enemyWithin);
    endAtHealth = numberFieldText(_order.until.damagedTo);
}

CString OrderEdit::description() const
{
    return resourceText(FIRST_ORDER_DESCRIPTION + static_cast<UINT>(kind()));
}

std::vector<CString> OrderEdit::radii() const
{
    std::vector<CString> names(std::begin(RADIUS_NAMES), std::end(RADIUS_NAMES));

    if (_otherRadius > 0)
    {
        names.emplace_back().Format(OTHER_RADIUS, _otherRadius);
    }

    return names;
}

std::vector<CString> OrderEdit::tactics() const
{
    std::vector<CString> names;
    // A tactic's word in a mission's text, with a capital.
    std::ranges::transform(
        _tactics, std::back_inserter(names), [](int32_t number)
        { return CString(MCCapital(std::string(MCMissionWords::Tactics[static_cast<size_t>(number)])).c_str()); });
    return names;
}

std::vector<CString> OrderEdit::speeds()
{
    return {std::begin(SPEED_NAMES), std::end(SPEED_NAMES)};
}

Parameter* OrderEdit::valueOf(size_t field) const
{
    return _order.parameter(static_cast<int32_t>(FIRST_OWN_VALUE + field));
}

ParameterType OrderEdit::valueType(size_t field) const
{
    return static_cast<ParameterType>(valueOf(field)->type);
}

std::vector<OrderEdit::Place> OrderEdit::places() const
{
    const auto hasField = [](const std::shared_ptr<ParameterEdit>& field) { return field != nullptr; };
    int32_t empty = COLUMNS - static_cast<int32_t>(std::ranges::count_if(_fields, hasField)) - (hasRounds() ? 1 : 0);
    int32_t column = 0;
    std::vector<Place> places;

    for (size_t field = 0; field < _fields.size(); field++)
    {
        Place& place = places.emplace_back(Place{.column = column});

        if (_fields[field] == nullptr)
        {
            continue;
        }

        if (_fields[field]->kind() == ParameterEdit::Kind::Pick)
        {
            const int32_t taken = valueType(field) == PARAMETER_PATH ? empty : (std::min)(empty, 1);
            place.columns += taken;
            empty -= taken;
        }

        column += place.columns;
    }

    return places;
}

void OrderEdit::take(EditorMap& map)
{
    if (hasCommonValues())
    {
        if (const int32_t* const chosen = chosenOf(MCEngageRadii, radius); chosen != nullptr)
        {
            _order.engageRadius.value = *chosen;
        }
        else if (_otherRadius > 0)
        {
            // Its own, chosen again after another.
            _order.engageRadius.value = static_cast<float>(_otherRadius);
        }

        if (const int32_t* const chosen = chosenOf(_tactics, tactic); chosen != nullptr)
        {
            _order.tactic.value = *chosen;
        }

        _order.run.value = isRunning;
        _order.chase = typedNumber(chase, MCMissionLimit::EngageMost);
        _order.leastValue = typedNumber(leastValue, MCMissionLimit::TargetValue);
    }

    for (const auto* edits : {&_fields, &_endFields})
    {
        for (const std::shared_ptr<ParameterEdit>& edit : *edits)
        {
            if (edit != nullptr)
            {
                edit->save(map);
            }
        }
    }

    if (hasRounds())
    {
        _order.rounds = typedNumber(rounds, MCMissionLimit::Rounds);
    }

    if (canEnd())
    {
        _order.until.seconds = typedNumber(endAfter, MCMissionLimit::DelaySeconds);
        _order.until.hit = endsWhenHit;
        _order.until.enemyWithin = typedNumber(endAtEnemy, MCMissionLimit::EngageMost);
        _order.until.damagedTo = typedNumber(endAtHealth, MCMissionLimit::Percent);
    }

    // More than the most is the most.
    showNumbers();
}

std::optional<OrderEdit::Unset> OrderEdit::unset() const
{
    for (size_t field = 0; field < _fields.size(); field++)
    {
        if (const Parameter* const value = valueOf(field); value != nullptr && !value->isSet())
        {
            Unset found{.field = field};
            found.message.Format(IDS_THE_S_PARAMETER_IS, static_cast<LPCTSTR>(value->name));
            return found;
        }
    }

    return std::nullopt;
}

std::optional<OrderEdit::WrongNumber> OrderEdit::wrongNumber() const
{
    if (!hasCommonValues())
    {
        return std::nullopt;
    }

    const auto nearest = static_cast<int32_t>(
        std::clamp<long>(_order.engageRadius.value, MCMissionLimit::ChaseLeast, MCMissionLimit::EngageMost));
    const bool isChaseAsBefore = chase == _chaseBefore && _order.engageRadius.value == _radiusBefore;

    if (!isChaseAsBefore && !isBlankOrWithin(chase, nearest, MCMissionLimit::EngageMost))
    {
        WrongNumber wrong;

        if (nearest > MCMissionLimit::ChaseLeast && typedNumber(chase, MCMissionLimit::EngageMost) < nearest)
        {
            wrong.message.Format(IDS_ORDER_CHASE_ENGAGE, nearest);
        }
        else
        {
            wrong.message.Format(IDS_ORDER_NUMBER_RANGE, nearest, static_cast<int>(MCMissionLimit::EngageMost),
                                 CHASE_NAME);
        }

        return wrong;
    }

    if (!isBlankOrWithin(leastValue, LEAST_VALUE_LEAST, MCMissionLimit::TargetValue))
    {
        WrongNumber wrong{.isLeastValue = true};
        wrong.message.Format(IDS_ORDER_NUMBER_RANGE, LEAST_VALUE_LEAST, static_cast<int>(MCMissionLimit::TargetValue),
                             LEAST_VALUE_NAME);
        return wrong;
    }

    return std::nullopt;
}
