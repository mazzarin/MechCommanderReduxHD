#include "stdafx.h"
#include "ObjectiveEdit.h"
#include "EditorMap.h"
#include "EditorText.h"
#include "Parameter.h"
#include "mission/MCMissionSource.h"
#include "resource.h"

#include <algorithm>
#include <iterator>
#include <utility>

namespace
{
    /// <summary>Whether each kind can have a marker (0x00502248): those about a place on the map.</summary>
    constexpr bool KIND_HAS_MARKER[OBJECTIVE_COUNT] = {false, true, true,  true,  true,  true, true,
                                                       true,  true, false, false, false, false};

    /// <summary>The number of values <paramref name="objective"/> has.</summary>
    int32_t parameterCount(const Objective& objective)
    {
        return static_cast<int32_t>(std::ranges::count_if(objective.parameters, [](const Parameter* parameter)
                                                          { return parameter != nullptr; }));
    }

    /// <summary>The pick filter of a target of kind <paramref name="type"/> for an objective of <paramref name="side"/>.</summary>
    int32_t targetFilter(int32_t type, int32_t side)
    {
        const bool player = side == SideObjectivesEdit::TEAM_1;

        switch (type)
        {
            case OBJECTIVE_DESTROY_UNITS:
            case OBJECTIVE_DESTROY_BUILDINGS:
                return (player ? PICK_NOT_PLAYERS : PICK_NOT_ENEMYS) | PICK_DESTROYABLE;
            case OBJECTIVE_GUARD_UNITS:
            case OBJECTIVE_GUARD_BUILDINGS:
                return player ? PICK_NOT_ENEMYS : PICK_NOT_PLAYERS;
            case OBJECTIVE_CAPTURE_UNITS:
            case OBJECTIVE_CAPTURE_BUILDINGS:
            case OBJECTIVE_HOLD_BUILDINGS:
                return (player ? PICK_NOT_PLAYERS : PICK_NOT_ENEMYS) | PICK_CAPTURABLE;
            default:
                return 0;
        }
    }

    /// <summary>
    /// The mission's text's <paramref name="words"/> as the boxes show them. A match map's leave out the allies, which are
    /// the word <paramref name="allies"/>.
    /// </summary>
    template <size_t Count>
    std::vector<ObjectiveMoreEdit::Word> wordsOf(const std::array<std::string_view, Count>& words, int32_t allies,
                                                 bool isMatch)
    {
        std::vector<ObjectiveMoreEdit::Word> shown;

        for (int32_t word = 0; word < static_cast<int32_t>(Count); word++)
        {
            if (!isMatch || word != allies)
            {
                shown.push_back({boxWord(words[static_cast<size_t>(word)]).c_str(), word});
            }
        }

        return shown;
    }
}

ObjectiveRowEdit::ObjectiveRowEdit(MCOptionalRef<Objective> objective, int32_t side, bool isFirst)
    : _original(objective)
    , _objective(objective.has_value() ? std::make_unique<Objective>(objective->get()) : std::make_unique<Objective>())
    , _isFirst(isFirst)
    , _isNew(!objective.has_value())
{
    _objective->side = side;
    readBoxes();
    makeFields();
}

std::vector<int32_t> ObjectiveRowEdit::kinds() const
{
    std::vector<int32_t> kinds;

    // The first row has no "None".
    for (int32_t kind = _isFirst ? 0 : OBJECTIVE_NONE; kind < OBJECTIVE_COUNT; kind++)
    {
        kinds.push_back(kind);
    }

    return kinds;
}

void ObjectiveRowEdit::chooseKind(int32_t kind)
{
    const int32_t side = _objective->side;
    // The fields' values go with their objective.
    _fields.clear();
    _objective = std::make_unique<Objective>(kind);
    _objective->side = side;
    _isNew = true;
    readBoxes();
    makeFields();
}

void ObjectiveRowEdit::readBoxes()
{
    description = _objective->name;
    hasMarker = _objective->hasMarker;
    completesPrevious = _objective->afterLastAction != 0;
    _isPrimary = _objective->primary;
}

void ObjectiveRowEdit::makeFields()
{
    const auto count = (std::min)(static_cast<size_t>(parameterCount(*_objective)), FIELD_COLUMNS);
    _fields.clear();
    _fieldsShown.assign(count, true);

    for (size_t i = 0; i < count; i++)
    {
        Parameter& parameter = *_objective->parameters[i];

        if (parameter.type == PARAMETER_NUMBER)
        {
            _fieldsShown.clear();
            return;
        }

        _fields.emplace_back(ParameterEdit::make(parameter, targetFilter(_objective->type, _objective->side)));
        _fieldsShown[i] = i == 0 || _objective->parameters[i - 1]->isSet();
    }
}

void ObjectiveRowEdit::fieldChanged(size_t field)
{
    if (field + 1 < _fieldsShown.size() && !_fields[field]->text().IsEmpty())
    {
        _fieldsShown[field + 1] = true;
    }
}

void ObjectiveRowEdit::setPrimary(bool isPrimary)
{
    _isPrimary = isPrimary;
    _objective->primary = isPrimary;
}

bool ObjectiveRowEdit::mayHaveMarker() const
{
    // EB-178 fixed: for "None" the original reads what is before its table.
    return !isNone() && KIND_HAS_MARKER[_objective->type];
}

CString ObjectiveRowEdit::take(EditorMap& map)
{
    CString message;
    const int32_t count = parameterCount(*_objective);

    for (size_t i = 0; i < _fields.size(); i++)
    {
        if (_fields[i]->save(map))
        {
            continue;
        }

        if (const CString& name = _objective->parameters[i]->name; !name.IsEmpty())
        {
            message.Format(IDS_THE_S_PARAMETER_IS, static_cast<LPCTSTR>(name));
        }
        else
        {
            // An unnamed value is named after the first one, with its number.
            message.Format(IDS_S_PARAMETE_LD_IS, static_cast<LPCTSTR>(_objective->parameters[0]->name),
                           static_cast<long>(i + 1));
        }

        return message;
    }

    if (count > 0 && !_objective->parameters[0]->isSet())
    {
        message.Format(IDS_THE_S_PARAMETER_IS, static_cast<LPCTSTR>(_objective->parameters[0]->name));
        return message;
    }

    for (int32_t i = 0; i < count; i++)
    {
        for (int32_t j = i + 1; j < count; j++)
        {
            const Parameter& one = *_objective->parameters[i];
            const Parameter& other = *_objective->parameters[j];

            if (one.isSet() && other.isSet() && one.equals(other))
            {
                message.Format(IDS_NO_TWO_PARAMETERS_CAN, i + 1, j + 1, static_cast<LPCTSTR>(_objective->name));
                return message;
            }
        }
    }

    _objective->afterLastAction = completesPrevious ? 1 : 0;
    _objective->hasMarker = hasMarker;
    _objective->name = description;
    _objective->primary = _isPrimary;
    return message;
}

ObjectiveRow ObjectiveRowEdit::result() const
{
    Objective* const was = _original.has_value() ? &_original->get() : nullptr;

    if (isNone())
    {
        return {.was = was, .now = nullptr};
    }

    // Settled as it is kept, not here: a later row may be refused, and this one's targets changed before OK again.
    auto kept = std::make_unique<Objective>(*_objective);
    settleObjective(*kept, _isNew);
    return {.was = was, .now = std::move(kept)};
}

SideObjectivesEdit::SideObjectivesEdit(EditorMap& map, int32_t side) : _map(map)
{
    size_t count = 0;

    for (Objective* objective : map.objectives)
    {
        if (objective->side == side && count < _rows.size())
        {
            _rows[count] = std::make_unique<ObjectiveRowEdit>(*objective, side, count == 0);
            count++;
        }
    }

    for (; count < _rows.size(); count++)
    {
        _rows[count] = std::make_unique<ObjectiveRowEdit>(std::nullopt, side, false);
    }
}

CString SideObjectivesEdit::otherRowsText() const
{
    static_assert(MAX_SIDE_OBJECTIVES == 2 * ROWS_SHOWN, "the button shows the other half");
    const size_t others = (_firstShown + ROWS_SHOWN) % count();
    CString text;
    text.Format(IDS_OBJECTIVES_D_TO_D, static_cast<int>(others + 1), static_cast<int>(others + ROWS_SHOWN));
    return text;
}

bool SideObjectivesEdit::put()
{
    std::vector<ObjectiveRow> edited;
    std::ranges::transform(_rows, std::back_inserter(edited), [](const auto& row) { return row->result(); });
    return putObjectives(_map, std::move(edited));
}

ObjectiveMoreEdit::ObjectiveMoreEdit(Objective& objective, bool isMatch)
    : number(numberFieldText(objectiveNumber(objective)))
    , timeLimit(objectiveTimeText(objective.timeLimit).c_str())
    , reward(numberFieldText(objective.reward))
    , force(objective.force)
    , who(MCObjectiveMover::OneUnit)
    , withdrawnCount(objective.withdrawnCount)
    , clearOfEnemies(false)
    , endsWithPrimaries(objective.endsWithPrimaries)
    , _objective(objective)
    , _isMatch(isMatch)
{
    std::ranges::transform(unitTypeNames(), std::back_inserter(_unitTypes),
                           [](const std::string& name) { return CString(name.c_str()); });

    if (const auto type = std::ranges::find_if(_unitTypes, [&](const CString& name)
                                               { return name.CompareNoCase(objective.unitType) == 0; });
        type != _unitTypes.end())
    {
        unitType = *type;
    }

    if (const MCOptionalRef<AreaParameter> about = area(); about.has_value())
    {
        who = about->get().who;
        clearOfEnemies = about->get().clearOfEnemies;
        radius = numberFieldText(about->get().radius);
    }
}

MCOptionalRef<AreaParameter> ObjectiveMoreEdit::area() const
{
    return _objective.type == OBJECTIVE_MOVE_TO_AREA
               ? MCOptionalRef<AreaParameter>(static_cast<AreaParameter&>(*_objective.parameters[0]))
               : std::nullopt;
}

std::vector<ObjectiveMoreEdit::Word> ObjectiveMoreEdit::forces() const
{
    return wordsOf(MCMissionWords::Forces, MCObjectiveForce::Allies, _isMatch);
}

std::vector<ObjectiveMoreEdit::Word> ObjectiveMoreEdit::movers() const
{
    return wordsOf(MCMissionWords::Movers, MCObjectiveMover::AllAllies, _isMatch);
}

int32_t ObjectiveMoreEdit::longest(Setting setting)
{
    constexpr int32_t NUMBER_DIGITS = 3;
    constexpr int32_t RADIUS_DIGITS = 4;
    // "998:59".
    constexpr int32_t TIME_LETTERS = 6;
    constexpr int32_t REWARD_DIGITS = 7;

    switch (setting)
    {
        case Setting::Number:
            return NUMBER_DIGITS;
        case Setting::Radius:
            return RADIUS_DIGITS;
        case Setting::TimeLimit:
            return TIME_LETTERS;
        case Setting::Reward:
            return REWARD_DIGITS;
        default:
            return 0;
    }
}

bool ObjectiveMoreEdit::offers(Setting setting) const
{
    const auto kind = static_cast<MCObjectiveKind>(_objective.type);

    switch (setting)
    {
        case Setting::Number:
            return MCObjectiveHasNumber(kind);
        case Setting::UnitType:
            return MCObjectiveHasType(kind) && !_isMatch;
        case Setting::Force:
            return kind == MCObjectiveKind::GuardForce;
        case Setting::Who:
        case Setting::Radius:
            return area().has_value();
        case Setting::Reward:
            return !_isMatch;
        case Setting::Withdrawn:
            return MCObjectiveMayCountWithdrawn(kind) && unitType.IsEmpty();
        case Setting::Clear:
            // Nor for the allies in a match, which has none: its list has no line for them.
            return area().has_value() && who != MCObjectiveMover::OneUnit &&
                   !(_isMatch && who == MCObjectiveMover::AllAllies);
        case Setting::EndsWithPrimaries:
            return !_objective.primary;
        default:
            return true;
    }
}

bool ObjectiveMoreEdit::save()
{
    const std::optional<int32_t> time = objectiveTimeOf(std::string(timeLimit));

    if (!time.has_value())
    {
        return false;
    }

    // A grey one's is kept as it was: a setting of the kind's own, or one there is none of.
    _objective.timeLimit = *time;

    if (offers(Setting::Number))
    {
        _objective.count = typedNumber(number, MCMissionLimit::ForceUnits);
    }

    if (offers(Setting::UnitType))
    {
        _objective.unitType = unitType;
    }

    if (offers(Setting::Reward))
    {
        _objective.reward = typedNumber(reward, MCMissionLimit::ResourcePoints);
    }

    _objective.force = force;
    _objective.withdrawnCount = offers(Setting::Withdrawn) && withdrawnCount;
    _objective.endsWithPrimaries = offers(Setting::EndsWithPrimaries) && endsWithPrimaries;

    if (const MCOptionalRef<AreaParameter> about = area(); about.has_value())
    {
        about->get().who = who;
        about->get().clearOfEnemies = offers(Setting::Clear) && clearOfEnemies;

        if (const int32_t typed = typedNumber(radius, MCMissionLimit::AreaRadius); typed > 0)
        {
            about->get().radius = typed;
        }
    }

    return true;
}
