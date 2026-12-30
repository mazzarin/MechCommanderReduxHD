#include "stdafx.h"
#include "Objective.h"
#include "DialogTheme.h"
#include "DaoDatabase.h"
#include "MissionRecordSet.h"
#include "MoverObject.h"
#include "ObjectiveRecord.h"
#include "ObjectLibrary.h"
#include "EditorMap.h"
#include "Parameter.h"
#include "QuietSave.h"
#include "ScriptWords.h"
#include "network/MCMapProblems.h"
#include "network/MCMapUnits.h"

#include <algorithm>
#include <array>
#include <map>
#include <optional>

const char* const OBJECTIVE_ACTIONS[OBJECTIVE_COUNT_1998] = {
    "Destroy Enemy",   "Destroy Enemy",          "Destroy Structure", "Guard Vehicle",
    "Guard Structure", "Capture Enemy Vehicles", "Capture Structure", "Move to Area"};

namespace
{
    /// <summary>Each kind's name; 1998's are strings 2000 on.</summary>
    inline constexpr std::array<UINT, OBJECTIVE_COUNT> OBJECTIVE_NAMES = {
        IDS_DESTROY_ALL_ENEMIES, IDS_DESTROY_UNITS,     IDS_DESTROY_BUILDINGS, IDS_GUARD_UNITS,    IDS_GUARD_BUILDINGS,
        IDS_CAPTURE_UNITS,       IDS_CAPTURE_BUILDINGS, IDS_MOVE_TO_AREA,      IDS_HOLD_BUILDINGS, IDS_DESTROY_ENEMIES,
        IDS_LET_NO_ENEMY_LEAVE,  IDS_GUARD_FORCE,       IDS_DECIDED_BY_EVENTS};
    /// <summary>The radius a new area takes.</summary>
    inline constexpr int32_t DEFAULT_AREA_RADIUS = 0x4b;
    /// <summary>The Alignment of the player's side and of a match's team 1; the other side's is 1.</summary>
    inline constexpr int32_t PLAYER_SIDE = 2;

    /// <summary>The type of unit named <paramref name="name"/> (a mech's without its variant), if there is one.</summary>
    const ObjectType* unitTypeNamed(const CString& name)
    {
        for (const ObjectGroup& group : objectLibrary->moverGroups)
        {
            const auto found = std::ranges::find_if(group.types, [&name](const ObjectType& type)
                                                    { return name.CompareNoCase(type.name.c_str()) == 0; });

            if (found != group.types.end())
            {
                return &*found;
            }
        }

        return nullptr;
    }

    /// <summary>A count as a row's third value has it: <paramref name="number"/>, or all.</summary>
    CString countText(int32_t number)
    {
        CString text = ScriptWords::ALL;

        if (number > 0)
        {
            text.Format("%d", number);
        }

        return text;
    }
}

bool guardWarningShown = false;

bool objectiveTargetsUnits(int32_t type)
{
    return type == OBJECTIVE_DESTROY_UNITS || type == OBJECTIVE_GUARD_UNITS || type == OBJECTIVE_CAPTURE_UNITS;
}

bool objectiveTargetsBuildings(int32_t type)
{
    return type == OBJECTIVE_DESTROY_BUILDINGS || type == OBJECTIVE_GUARD_BUILDINGS ||
           type == OBJECTIVE_CAPTURE_BUILDINGS || type == OBJECTIVE_HOLD_BUILDINGS;
}

bool objectiveWaitsForTheEnd(int32_t type)
{
    return type == OBJECTIVE_GUARD_UNITS || type == OBJECTIVE_GUARD_BUILDINGS || type == OBJECTIVE_HOLD_BUILDINGS ||
           type == OBJECTIVE_KEEP_ENEMIES || type == OBJECTIVE_GUARD_FORCE;
}

CString objectiveKindName(int32_t type)
{
    CString name;
    name.LoadString(type == OBJECTIVE_NONE ? IDS_NONE : OBJECTIVE_NAMES.at(static_cast<size_t>(type)));
    return name;
}

Objective::Objective() : type(OBJECTIVE_NONE), primary(false)
{
}

Objective::Objective(int32_t type) : type(type)
{
    if (type == OBJECTIVE_DESTROY_ALL)
    {
        parameters[0] = new NumberParameter(PARAMETER_ALL);
    }
    else if (type == OBJECTIVE_MOVE_TO_AREA)
    {
        auto* area = new AreaParameter();
        area->radius = DEFAULT_AREA_RADIUS;
        parameters[0] = area;
        parameters[0]->name.LoadString(IDS_LOCATION);
    }
    else if (objectiveTargetsUnits(type) || objectiveTargetsBuildings(type))
    {
        const bool structure = objectiveTargetsBuildings(type);

        for (Parameter*& parameter : parameters)
        {
            parameter = new TargetParameter(structure ? PARAMETER_STRUCTURE : PARAMETER_UNIT, structure);
        }

        parameters[0]->name.LoadString(structure ? IDS_BUILDINGS : IDS_UNITS);
    }

    hasMarker = false;
    afterLastAction = 0;
    name = objectiveKindName(type);
    side = PLAYER_SIDE;
    primary = true;
}

Objective::Objective(const Objective& other)
    : type(other.type)
    , afterLastAction(other.afterLastAction)
    , hasMarker(other.hasMarker)
    , name(other.name)
    , side(other.side)
    , primary(other.primary)
{
    copySettings(other);

    for (int32_t i = 0; i < PARAMETER_SLOTS; i++)
    {
        parameters[i] = other.parameters[i] != nullptr ? other.parameters[i]->clone() : nullptr;
    }
}

Objective& Objective::operator=(const Objective& other)
{
    if (&other == this)
    {
        return *this;
    }

    for (Parameter*& parameter : parameters)
    {
        delete parameter;
        parameter = nullptr;
    }

    for (int32_t i = 0; i < PARAMETER_SLOTS; i++)
    {
        parameters[i] = other.parameters[i] != nullptr ? other.parameters[i]->clone() : nullptr;
    }

    type = other.type;
    afterLastAction = other.afterLastAction;
    hasMarker = other.hasMarker;
    name = other.name;
    side = other.side;
    primary = other.primary;
    copySettings(other);
    return *this;
}

void Objective::copySettings(const Objective& other)
{
    count = other.count;
    unitType = other.unitType;
    force = other.force;
    withdrawnCount = other.withdrawnCount;
    isByScript = other.isByScript;
    timeLimit = other.timeLimit;
    reward = other.reward;
    endsWithPrimaries = other.endsWithPrimaries;
    identity = other.identity;
}

int32_t Objective::nextIdentity()
{
    static int32_t last = 0;
    return ++last;
}

bool Objective::equals(const Objective& other) const
{
    const auto isSame = [](const Parameter* one, const Parameter* another)
    { return one == nullptr || another == nullptr ? one == another : one->equals(*another); };

    return type == other.type && (afterLastAction != 0) == (other.afterLastAction != 0) &&
           hasMarker == other.hasMarker && name == other.name && side == other.side && primary == other.primary &&
           count == other.count && unitType == other.unitType && force == other.force &&
           withdrawnCount == other.withdrawnCount && isByScript == other.isByScript && timeLimit == other.timeLimit &&
           reward == other.reward && endsWithPrimaries == other.endsWithPrimaries &&
           std::ranges::equal(parameters, other.parameters, isSame);
}

Objective::~Objective()
{
    for (Parameter*& parameter : parameters)
    {
        delete parameter;
        parameter = nullptr;
    }
}

void Objective::setParameter(int32_t index, Parameter* parameter)
{
    // EB-067 fixed: when the slot holds a value, the original deletes it and stores the slot's index in its place,
    // dropping the new value; the port stores the new value.
    delete parameters[index];
    parameters[index] = parameter;
}

bool Objective::loadParameters(const CString& filter, DaoDatabase& database, ObjectiveRecord& record, EditorMap& map)
{
    if (!record.FindFirst(filter))
    {
        return false;
    }

    // EB-174 fixed: 1998's writer put "After Last Action" in every kind's rows and heeded it in the units to guard's and the
    // area's alone. The others' never waited, and a finished map's still don't: only the port's word, which works in all.
    afterLastAction = record.m_ActionParm5 == ScriptWords::AFTER_PREVIOUS ||
                      (record.m_ActionParm4 == ScriptWords::AFTER_LAST_ACTION &&
                       (type == OBJECTIVE_GUARD_UNITS || type == OBJECTIVE_MOVE_TO_AREA));
    bool loaded = true;
    int32_t index = 0;

    do
    {
        // EB-068 fixed: the original gives each row to the next slot without a limit, calling through the fields after
        // its three slots for a fourth row; the port reads the rows past the last into no value.
        if (index < PARAMETER_SLOTS && parameters[index] != nullptr)
        {
            if (!parameters[index]->load(record, map, database, index))
            {
                loaded = false;
            }
        }

        index++;
    } while (record.FindNext(filter));

    if (objectiveTargetsUnits(type))
    {
        // Original behaviour: the second and third units of a lance come from the last row, as the next roles.
        const int32_t lastIndex = index - 1;
        parameters[1]->load(record, map, database, lastIndex + 1);
        parameters[2]->load(record, map, database, lastIndex + 2);
    }

    return loaded;
}

bool Objective::isSet() const
{
    const bool needsValue = type == OBJECTIVE_DESTROY_ALL || type == OBJECTIVE_MOVE_TO_AREA ||
                            objectiveTargetsUnits(type) || objectiveTargetsBuildings(type);
    return type != OBJECTIVE_NONE && (!needsValue || targetsSet() > 0);
}

bool Objective::isAsNew() const
{
    const Objective fresh(OBJECTIVE_DESTROY_ALL);
    return type == fresh.type && name == fresh.name && primary == fresh.primary && hasMarker == fresh.hasMarker &&
           afterLastAction == fresh.afterLastAction && withdrawnCount == fresh.withdrawnCount &&
           timeLimit == fresh.timeLimit && reward == fresh.reward && endsWithPrimaries == fresh.endsWithPrimaries;
}

int32_t Objective::targetsSet() const
{
    return static_cast<int32_t>(std::ranges::count_if(parameters, [](const Parameter* parameter)
                                                      { return parameter != nullptr && parameter->isSet(); }));
}

bool Objective::guardsFirstOnly(EditorMap& map) const
{
    return type == OBJECTIVE_GUARD_UNITS && !countsTargets(map) && targetsSet() > 1;
}

bool Objective::countsTargets(EditorMap& map) const
{
    if (objectiveTargetsUnits(type))
    {
        // EB-175 fixed: a match's units have part ids of their own: the lances the original's rows check are the players'.
        // Port: a unit is in one lance, so one that two objectives name is missing from the first's. The original's row
        // asks for that lance all the same, and is won without the unit. (guardsFirstOnly has the units to guard.)
        const auto joins = [&map](const MoverObject* unit) { return map.isJoiningUnit(*unit); };
        const std::vector<const MoverObject*> named = unitsNamed(map);

        if (map.isMatchMap() || std::ranges::any_of(named, joins))
        {
            return true;
        }

        if (type == OBJECTIVE_GUARD_UNITS)
        {
            return count > 0;
        }

        if (named.empty())
        {
            return false;
        }

        // 1998's scripts ask for all or so many of one lance to be destroyed, and for all of each of several. Any other
        // units to destroy are a list here, and so is a number of a lance to capture: 1998's row counts the enemy's others
        // with them.
        const size_t lances = wholeLances(map).size();
        return type == OBJECTIVE_DESTROY_UNITS ? (count > 0 ? lances != 1 : lances == 0) : count > 0 || lances != 1;
    }

    return objectiveTargetsBuildings(type) && (count > 0 || type == OBJECTIVE_HOLD_BUILDINGS);
}

std::vector<const MoverObject*> Objective::unitsNamed(EditorMap& map) const
{
    std::vector<const MoverObject*> named;

    for (const Parameter* parameter : parameters)
    {
        if (parameter != nullptr && parameter->isSet())
        {
            const auto& target = static_cast<const TargetParameter&>(*parameter);

            if (const auto* unit = static_cast<const MoverObject*>(map.moverAt(target.cellCol, target.cellRow));
                unit != nullptr)
            {
                named.push_back(unit);
            }
        }
    }

    return named;
}

std::vector<const MoverObject*> Objective::wholeLances(EditorMap& map) const
{
    const std::vector<const MoverObject*> named = unitsNamed(map);
    std::vector<const MoverObject*> firsts;
    const auto isWithAny = [](const std::vector<const MoverObject*>& units, const MoverObject* unit)
    {
        const auto isWith = [unit](const MoverObject* one)
        { return one->side == unit->side && one->forceGroup == unit->forceGroup; };
        return std::ranges::any_of(units, isWith);
    };

    for (const MoverObject* unit : named)
    {
        // The row has a lance's number alone, and a solo mission's script asks for the enemy's.
        if (!map.isMatchMap() && unit->side != MCMapSide::Team2)
        {
            return {};
        }

        if (!isWithAny(firsts, unit))
        {
            firsts.push_back(unit);
        }
    }

    const auto isLeftOut = [&](const EditorObject* object)
    {
        const auto* unit = static_cast<const MoverObject*>(object);
        return isWithAny(firsts, unit) && !std::ranges::contains(named, unit);
    };

    return std::ranges::any_of(map.movers, isLeftOut) ? std::vector<const MoverObject*>() : firsts;
}

std::vector<int32_t> Objective::targetIds(EditorMap& map) const
{
    std::vector<int32_t> ids;

    if (!countsTargets(map))
    {
        return ids;
    }

    for (const Parameter* parameter : parameters)
    {
        if (parameter == nullptr || !parameter->isSet())
        {
            continue;
        }

        const auto& target = static_cast<const TargetParameter&>(*parameter);

        if (!target.structure)
        {
            if (const auto* unit = static_cast<const MoverObject*>(map.moverAt(target.cellCol, target.cellRow));
                unit != nullptr)
            {
                ids.push_back(map.unitPartId(*unit, unit->side));
            }
        }
        else if (const EditorObject* building = map.objectCoveringCell(target.cellCol, target.cellRow);
                 building != nullptr)
        {
            ids.push_back(map.objectPartId(*building));
        }
    }

    return ids;
}

bool Objective::writePortRows(DaoDatabase& database, ObjectiveRecord& record, EditorMap& map, bool afterLast)
{
    const bool player = side == PLAYER_SIDE;
    const char* const enemies = player ? "CLAN_FORCE" : "PLAYER_FORCE";
    const char* const own = player ? "PLAYER_FORCE" : "CLAN_FORCE";
    int32_t number = count;

    // 1998's box has a number of enemies in the kind for all of them.
    if (type == OBJECTIVE_DESTROY_ALL)
    {
        const long value = static_cast<const NumberParameter&>(*parameters[0]).value;
        number = value != PARAMETER_ALL ? static_cast<int32_t>(value) : 0;
    }

    record.m_ActionParm1 = number > 0 ? ScriptWords::ANY : ScriptWords::ALL;
    record.m_ActionParm2 = withdrawnCount ? ScriptWords::WITHDRAWN_LOST : ScriptWords::WITHDRAWN_KEPT;
    record.m_ActionParm3 = countText(number);
    record.m_ActionParm4 = ScriptWords::ANYTIME;
    record.m_ActionParm5 = afterLast ? ScriptWords::AFTER_PREVIOUS : "";

    // So many of a type, counted among a force's.
    const auto ofType = [&](const char* action, const char* ofForce)
    {
        const ObjectType* const named = unitTypeNamed(unitType);
        const std::optional<int32_t> typeNumber =
            named != nullptr ? gameTypeNumber(database, *named) : std::optional<int32_t>();

        // (The text's checks and the box take only a type there is.)
        if (!typeNumber.has_value())
        {
            SayOfSave("There is no \"" + unitType + "\". The objective about it is left out.");
            return false;
        }

        record.m_Action = action;
        record.m_ActionParm1 = ofForce;
        record.m_ActionParm2.Format("%d", *typeNumber);
        return true;
    };

    if (countsTargets(map))
    {
        static const std::map<int32_t, const char*> ACTIONS = {
            {OBJECTIVE_DESTROY_UNITS, "Destroy Num Objects"}, {OBJECTIVE_DESTROY_BUILDINGS, "Destroy Num Objects"},
            {OBJECTIVE_GUARD_UNITS, "Guard Num Objects"},     {OBJECTIVE_GUARD_BUILDINGS, "Guard Num Objects"},
            {OBJECTIVE_CAPTURE_UNITS, "Capture Num Objects"}, {OBJECTIVE_CAPTURE_BUILDINGS, "Capture Num Objects"},
            {OBJECTIVE_HOLD_BUILDINGS, "King Of Hill"}};
        record.m_Action = ACTIONS.at(type);
        record.m_ActionParm1 = "";
        // One may have gone from the map since.
        record.m_ActionParm3 = countText((std::min)(count, static_cast<int32_t>(targetIds(map).size())));

        if (type == OBJECTIVE_CAPTURE_UNITS)
        {
            record.m_ActionParm2 = ScriptWords::LISTED_UNITS;
        }
    }
    else if (type == OBJECTIVE_DESTROY_ALL && withdrawnCount)
    {
        record.m_Action = "Enemy Dead or Fled";
    }
    else if (type == OBJECTIVE_DESTROY_ENEMIES)
    {
        record.m_Action = withdrawnCount ? "Enemy Dead or Fled" : "Destroy Enemy";

        if (!unitType.IsEmpty() && !ofType("Destroy Vehicle Type", enemies))
        {
            return true;
        }
    }
    else if (type == OBJECTIVE_KEEP_ENEMIES)
    {
        record.m_Action = "Prevent Enemy Withdraw";
        record.m_ActionParm1 = ScriptWords::ANY;
        record.m_ActionParm2 = ScriptWords::UNTIL_NONE_LEFT;
        record.m_ActionParm3 = countText((std::max)(count, 1));
    }
    else if (type == OBJECTIVE_GUARD_FORCE)
    {
        const bool ofPlayer = (force == MCObjectiveForce::Own) == player;
        const char* const guarded = force == MCObjectiveForce::Allies ? "ALLIED_FORCE"
                                    : force == MCObjectiveForce::Own  ? own
                                                                      : enemies;
        record.m_Action = force == MCObjectiveForce::Allies ? "Guard Ally"
                          : ofPlayer                        ? "Guard Player"
                                                            : "Guard Clanner";

        if (!unitType.IsEmpty() && !ofType("Guard Vehicle Type", guarded))
        {
            return true;
        }
    }
    else if (type == OBJECTIVE_BY_EVENTS)
    {
        // 1998's row for a condition its designer writes: this one is never so, and the time's end loses it.
        record.m_Action = "ABL SUCCESS";
        record.m_ActionParm1 = "FALSE";
        record.m_ActionParm2 = "";
        record.m_ActionParm3 = "";
        record.m_ActionParm5 = "";
    }
    else
    {
        return false;
    }

    addScriptRow(database, record);
    return true;
}

bool Objective::writeScripting(DaoDatabase& database, long missionId, long objectiveId, long number, EditorMap& map,
                               bool afterLast)
{
    if (type == -1)
    {
        return false;
    }

    if (objectiveWaitsForTheEnd(type) && timeLimit == 0)
    {
        MissionRecordSet mission(&database);
        CString sql;
        sql.Format("SELECT * FROM [NewMissions] WHERE [MissionID] = %ld", missionId);
        mission.Open(dbOpenDynaset, sql, 0);

        if (MCMayNeverEnd(true, mission.m_TimeLimit) && !guardWarningShown)
        {
            CString text;
            text.LoadString(IDS_WARNING_THIS_MISSION_CONTAINS);
            SayOfSave(text);
            guardWarningShown = true;
        }
    }

    // The row so far; each value completes and adds a copy of it.
    ObjectiveRecord record(&database);
    record.Open(dbOpenDynaset, nullptr, 0);
    record.m_MissionID = missionId;
    record.m_ObjectiveID = objectiveId;
    record.m_Objective = number;
    record.m_ActionSequence = number;
    const bool portRows = writePortRows(database, record, map, afterLast);
    record.m_Action = type < OBJECTIVE_COUNT_1998 ? OBJECTIVE_ACTIONS[type] : "";
    record.m_ActionParm4 = afterLast ? ScriptWords::AFTER_LAST_ACTION : "";
    record.m_ActionParm5 = "";
    int32_t kind = 0;

    if (type == OBJECTIVE_GUARD_UNITS || type == OBJECTIVE_GUARD_BUILDINGS)
    {
        kind = SCRIPT_GUARD;
    }
    else if (type == OBJECTIVE_CAPTURE_UNITS || type == OBJECTIVE_CAPTURE_BUILDINGS || type == OBJECTIVE_HOLD_BUILDINGS)
    {
        kind = SCRIPT_CAPTURE;
    }

    const int32_t sideSign = side != 1 ? 1 : -1;
    const std::vector<const MoverObject*> lances =
        !portRows && type == OBJECTIVE_DESTROY_UNITS ? wholeLances(map) : std::vector<const MoverObject*>();

    for (int32_t i = 0; i < PARAMETER_SLOTS; i++)
    {
        if (parameters[i] == nullptr || !parameters[i]->isSet())
        {
            continue;
        }

        if (portRows)
        {
            parameters[i]->markForScript(database, record, map, kind, sideSign);
        }
        else
        {
            // The first unit writes its lance's row. So does the first of each of several lances.
            const auto isFirst = [&](const Parameter& target)
            {
                const auto& unit = static_cast<const TargetParameter&>(target);
                return std::ranges::contains(lances, map.moverAt(unit.cellCol, unit.cellRow));
            };

            const int32_t place = !lances.empty() && isFirst(*parameters[i]) ? 0 : i;
            parameters[i]->writeScripting(place, database, record, map, kind, sideSign);
        }
    }

    if (endsWithPrimaries)
    {
        ObjectiveRecord ends(&database);
        ends.m_MissionID = missionId;
        ends.m_ObjectiveID = objectiveId;
        ends.m_Objective = number;
        ends.m_ActionSequence = number;
        ends.m_Action = "Fail Secondary Objective";
        addScriptRow(database, ends);
    }

    int32_t x = 0;
    int32_t y = 0;

    if (hasMarker && parameters[0] != nullptr && parameters[0]->getPosition(&x, &y, map))
    {
        record.AddNew();
        record.m_MissionID = missionId;
        record.m_ObjectiveID = objectiveId;
        record.m_Objective = number;
        record.m_Action = "Set Objective Marker";
        record.m_ActionParm1.Format("%ld", static_cast<long>(x));
        record.m_ActionParm2.Format("%ld", static_cast<long>(y));
        record.m_ActionParm4 = "Anytime";
        record.m_ActionParm3 = "";
        record.Update();
        record.Close();
    }

    return true;
}

bool Objective::draw(EditorMap& map, const POINT& origin, uint8_t* buffer, int32_t width, int32_t height, int32_t zoom)
{
    bool drawn = true;

    for (Parameter* parameter : parameters)
    {
        if (parameter != nullptr && !parameter->draw(map, origin, buffer, width, height, zoom))
        {
            drawn = false;
        }
    }

    return drawn;
}

bool Objective::release(EditorMap& map)
{
    bool released = true;

    for (Parameter* parameter : parameters)
    {
        if (parameter != nullptr && !parameter->release(map))
        {
            released = false;
        }
    }

    return released;
}

bool Objective::referencesObject(const EditorObject& object, EditorMap& map)
{
    for (Parameter* parameter : parameters)
    {
        if (parameter != nullptr && parameter->referencesObject(object, map))
        {
            return true;
        }
    }

    return false;
}

bool Objective::moveReferences(const EditorObject& object, EditorMap& map, int32_t col, int32_t row)
{
    bool moved = true;

    for (Parameter* parameter : parameters)
    {
        if (parameter != nullptr && parameter->referencesObject(object, map) &&
            !parameter->moveReference(object, map, col, row))
        {
            moved = false;
        }
    }

    return moved;
}

Objective* loadObjective(DaoDatabase& database, long missionId, long objectiveNumber, EditorMap& map)
{
    try
    {
        ObjectiveRecord record(&database);
        record.Open(dbOpenDynaset, nullptr, 0);
        CString filter;
        filter.Format("[Objective] = %d AND [MissionID] = %d AND [Action] <> 'Set Objective Marker'", objectiveNumber,
                      missionId);
        CString markerFilter;
        markerFilter.Format("[Objective] = %d AND [MissionID] = %d AND [Action] = 'Set Objective Marker'",
                            objectiveNumber, missionId);
        const bool hasMarker = record.FindFirst(markerFilter) != FALSE;

        if (!record.FindFirst(filter))
        {
            return nullptr;
        }

        const CString action = record.m_Action;
        int32_t type = -1;

        for (int32_t i = 0; i < OBJECTIVE_COUNT_1998; i++)
        {
            if (action == OBJECTIVE_ACTIONS[i])
            {
                type = i;
                break;
            }
        }

        if (action == "Destroy Enemy")
        {
            if (record.m_ActionParm1 == "Lance/Star")
            {
                type = OBJECTIVE_DESTROY_UNITS;
            }
        }
        else if (AreaParameter().setAction(action))
        {
            type = OBJECTIVE_MOVE_TO_AREA;
        }

        if (type == -1)
        {
            return nullptr;
        }

        auto* objective = new Objective(type);
        CString actionFilter;
        // Original behaviour: no space before "AND".
        actionFilter.Format("AND [Action] = '%s'", static_cast<LPCTSTR>(action));
        filter += actionFilter;

        if (!objective->loadParameters(filter, database, record, map))
        {
            CString text;
            text.LoadString(IDS_SOME_MISSION_DATA_MAY);
            CString caption;
            caption.LoadString(IDS_MCEDITOR);
            showMessageBox(text, caption, MB_OK);
            // Original behaviour: the objective isn't deleted (EB-069: the port deletes it).
            delete objective;
            return nullptr;
        }

        objective->hasMarker = hasMarker;
        return objective;
    }
    catch (DaoException* e)
    {
        CString format;
        format.LoadString(IDS_A_DATABASE_QUERY_FAILED);
        CString text;
        text.Format(format, static_cast<LPCTSTR>(e->m_strDescription));
        CString caption;
        caption.LoadString(IDS_MCEDITOR);
        showMessageBox(text, caption, MB_OK);
        e->Delete();
        return nullptr;
    }
}
