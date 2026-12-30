#include "stdafx.h"
#include "MissionReader.h"

#include <algorithm>
#include <cmath>
#include <tuple>

#include "MissionFile.h"
#include "MoverObject.h"
#include "Objective.h"
#include "UnitBrain.h"

const ScriptCheck* MissionReader::checkOf(const MissionScript& script, const std::vector<ScriptCheck>& checks,
                                          int32_t objective) const
{
    const std::string text = std::format("if(checkobjectivestatus({})==incomplete)then", objective);
    const std::string decision = std::format("setobjectivestatus({},", objective);
    const ScriptCheck* other = nullptr;

    const auto decides = [&](const auto& again, const ScriptCheck& check) -> bool
    {
        const auto inside = [&](const ScriptCheck& one) { return again(again, one); };
        return script.lines[check.line].text.starts_with(decision) || std::ranges::any_of(check.then, inside) ||
               std::ranges::any_of(check.otherwise, inside);
    };

    // A designer's own can come first, as "only two minutes left" does in a campaign's mission: it waits for the one that
    // decides the objective.
    const auto find = [&](const auto& again, const std::vector<ScriptCheck>& all) -> const ScriptCheck*
    {
        for (const ScriptCheck& check : all)
        {
            if (script.lines[check.line].text == text && !onlyDecide(script, check.then))
            {
                if (decides(decides, check))
                {
                    return &check;
                }

                other = other != nullptr ? other : &check;
            }

            for (const std::vector<ScriptCheck>* const inside : {&check.then, &check.otherwise})
            {
                if (const ScriptCheck* found = again(again, *inside); found != nullptr)
                {
                    return found;
                }
            }
        }

        return nullptr;
    };

    const ScriptCheck* const found = find(find, checks);
    return found != nullptr ? found : other;
}

void MissionReader::readObjectives(const std::vector<ScriptCheck>& checks)
{
    const int32_t count =
        limited(_fit.whole(OBJECTIVES_BLOCK, "NumObjectives"), 0, MOST_OBJECTIVES, "The number of objectives");
    const int32_t team1Count = limited(_fit.whole(OBJECTIVES_BLOCK, "NumInnerSphereObjectives", count), 0, count,
                                       "The number of team 1's objectives");

    _objectives.assign(static_cast<size_t>(count), {});
    bool isPreviousRead = false;

    for (int32_t objective = 0; objective < count; objective++)
    {
        const size_t team = objective < team1Count ? 0 : 1;
        const std::string block = std::format("Objective{}", objective);
        const std::string name = _fit.find(block, "Name").value_or(std::string());
        constexpr int32_t Secondary = 1;
        const int32_t type = _fit.whole(block, "Type");
        const bool isPrimary = type == 0;

        if (type > Secondary || _fit.whole(block, "Status") != 0)
        {
            note("{}'s objective {} has a type or a first state that the editor does not have. In your copy it is a {} "
                 "objective, and not done.",
                 sideName(TEAM_WORDS[team].side), objective - (team == 0 ? 0 : team1Count) + 1,
                 isPrimary ? "primary" : "secondary");
        }

        _primaries[team] += isPrimary ? 1 : 0;
        const ScriptCheck* const check = checkOf(_script, checks, objective);
        const int32_t first = team == 0 ? 0 : team1Count;
        std::unique_ptr<Objective> read =
            check != nullptr ? readObjective(*check, team, objective, objective > first) : nullptr;

        // Without the one it waits for, it would wait for the one before that.
        if (read != nullptr && read->afterLastAction != 0 && !isPreviousRead)
        {
            _notUnderstood = std::format("it waits for objective {}, which the editor cannot read", objective - first);
            read.reset();
        }

        if (read == nullptr)
        {
            read = unreadObjective(objective);
        }

        isPreviousRead = read != nullptr;

        if (read == nullptr)
        {
            note("The editor cannot read {}'s objective {}, {}: {}. Your copy will not have it.",
                 sideName(TEAM_WORDS[team].side), objective - first + 1, inQuotes(name),
                 _notUnderstood.empty() ? std::string("the script checks it in its own way") : _notUnderstood);
            _markers.erase(objective);
            _result.IsScriptLost = true;
            continue;
        }

        if (!name.empty())
        {
            read->name = cut(name, MCMissionLimit::Objective,
                             std::format("The text of {}'s objective {}", sideName(TEAM_WORDS[team].side),
                                         objective - first + 1))
                             .c_str();
        }

        read->primary = isPrimary;
        readMore(*read, objective, check != nullptr ? MCOptionalRef<const ScriptCheck>(*check) : std::nullopt);
        _map.addObjective(read.release());
        _objectives[static_cast<size_t>(objective)] =
            _put[team] < MCMissionLimit::Objectives ? objectiveName(team, _put[team]) : std::string();
        _put[team]++;
    }

    for (const auto& [objective, marker] : _markers)
    {
        note("Objective {} has a marker at {}, but no target. Your copy will not have the marker.", objective + 1,
             placeName(marker));
    }
}

std::unique_ptr<Objective> MissionReader::unreadObjective(int32_t /*objective*/)
{
    return nullptr;
}

std::unique_ptr<Objective> MissionReader::readObjective(const ScriptCheck& check, size_t team, int32_t number,
                                                        bool hasPrevious)
{
    ScriptValues values;
    std::vector<FoundAction> actions;
    _notUnderstood.clear();

    const auto isUnknown = [this](const ScriptCheck& unknown)
    {
        const ScriptLine& line = _script.lines[unknown.line];
        _notUnderstood = std::format("{} says {}", _script.placeOf(line), inQuotes(line.said));
        return nullptr;
    };

    for (const ScriptCheck& part : check.then)
    {
        const std::string& text = _script.lines[part.line].text;

        if (readValue(text, values))
        {
            continue;
        }

        // All of its targets' flags: "if ((Obj_0_Action_1_Success) AND (Obj_0_Action_2_Success)) then".
        if (text.starts_with(std::format("if((obj_{}_action_1_success)and(obj_{}_action_2_success)", number, number)) &&
            onlyDecide(_script, part.then) && part.otherwise.empty())
        {
            continue;
        }

        std::optional<FoundAction> action = actionOf(part, values, TEAM_WORDS[team], number, hasPrevious);

        // Of those without a building or a whole group, the map editor's have one; all its buildings have one time limit
        // and wait.
        const auto isWhole = [](const FoundAction& one)
        { return one.target != nullptr || (!one.group.empty() && one.number == 0); };
        const bool isAnother =
            !actions.empty() && action.has_value() &&
            (actions.front().kind != action->kind || !isWhole(*action) || !isWhole(actions.front()) ||
             actions.front().timeLimit != action->timeLimit || actions.front().afterPrevious != action->afterPrevious);

        if (!action.has_value() || isAnother || actions.size() == MCMissionLimit::Targets)
        {
            return isUnknown(part);
        }

        actions.push_back(*action);

        if (targetsOf(actions).size() > MCMissionLimit::Targets)
        {
            return isUnknown(part);
        }
    }

    if (actions.empty())
    {
        return isUnknown(check);
    }

    return objectiveOf(actions, team, number);
}

bool MissionReader::readValue(std::string_view text, ScriptValues& values)
{
    constexpr std::string_view Target = "x=";

    if (const auto x = partsOf(text, "x=?"); x.has_value())
    {
        values.x = wholeNumberOf(x->front());
        return true;
    }

    if (const auto building = text.starts_with(Target) ? buildingOf(text.substr(Target.size())) : std::nullopt;
        building.has_value())
    {
        values.x = *building != nullptr ? std::optional(_map.objectPartId(**building)) : std::nullopt;
        return true;
    }

    const auto point = partsOf(text, "apoint[?]=?");
    const std::optional<int32_t> index = point.has_value() ? wholeNumberOf(point->front()) : std::nullopt;

    if (!index.has_value() || *index < 0 || static_cast<size_t>(*index) >= values.point.size())
    {
        return false;
    }

    values.point[static_cast<size_t>(*index)] = wholeNumberOf(point->back());
    return true;
}

std::string MissionReader::withoutParentheses(const std::string& rest)
{
    constexpr std::string_view End = "))then";
    int32_t open = 0;
    size_t close = 0;

    do
    {
        open += rest[close] == '(' ? 1 : rest[close] == ')' ? -1 : 0;
        close++;
    } while (close < rest.size() && open > 0);

    const bool isOne = rest.starts_with('(') && rest.ends_with(End) && close + End.size() - 1 == rest.size();
    return isOne ? "if" + rest.substr(0, close) + "then" : "if(" + rest;
}

int32_t MissionReader::takeTimeLimit(std::string& ends)
{
    constexpr std::string_view Time = "gametime>";
    const size_t at = ends.find(Time);

    if (at == std::string::npos)
    {
        return 0;
    }

    const size_t start = at + Time.size();
    const size_t end = (std::min)(ends.find_first_not_of("0123456789.", start), ends.size());
    const int32_t limit = wholeNumberOf(std::string_view(ends).substr(start, end - start)).value_or(0);

    if (limit > 0)
    {
        ends.replace(at, end - at, TIME_IS_UP);
    }

    return (std::max)(limit, 0);
}

std::optional<FoundAction> MissionReader::actionOf(const ScriptCheck& check, const ScriptValues& values,
                                                   const TeamWords& team, int32_t objective, bool hasPrevious)
{
    if (check.otherwise.size() != 1 || !check.otherwise.front().otherwise.empty() || !onlyDecide(_script, check.then) ||
        !onlyDecide(_script, check.otherwise.front().then))
    {
        return std::nullopt;
    }

    const Outcome outcome = outcomeOf(check.then, objective);

    if (outcome == Outcome::Unknown || outcomeOf(check.otherwise.front().then, objective) == Outcome::Unknown)
    {
        return std::nullopt;
    }

    std::string asks = _script.lines[check.line].text;
    std::string fails = _script.lines[check.otherwise.front().line].text;
    FoundAction action;
    action.timeLimit = takeTimeLimit(fails);

    // "if ((Obj_1_Action_1_Success) AND (" ... ")) then" after the objective's marker, which the 1998 editor wrote
    // first and is done from the start: at any time, whatever "Complete Previous" was meant to do.
    constexpr std::string_view Before = "if((";
    constexpr std::string_view After = ")and";

    for (size_t close = asks.find(After); asks.starts_with(Before) && close != std::string::npos &&
                                          _doneAtStart.contains(asks.substr(Before.size(), close - Before.size()));
         close = asks.find(After))
    {
        asks = withoutParentheses(asks.substr(close + After.size()));
    }

    // What ends it besides the time: the one before being decided, or the enemy's force being dead.
    const auto endsWith = [&fails](std::string_view flag)
    { return fails == std::format("if(({})or({}))then", TIME_IS_UP, flag); };
    const std::string decided = std::format("objective_{}_decided", objective - 1);
    const bool endsWithPrevious = hasPrevious && endsWith(decided);

    // "if ((Objective_0_Decided) AND (" ... ")) then": once the one before is.
    if (const std::string after = std::format("if(({})and", decided); hasPrevious && asks.starts_with(after))
    {
        action.afterPrevious = true;
        asks = withoutParentheses(asks.substr(after.size()));
        fails = endsWithPrevious ? std::string(TIME_OUT) : fails;
    }

    // A building to guard with a time limit of its own is asked for as one to destroy is, but is lost by it.
    const bool isLost = action.timeLimit > 0 && fails == TIME_OUT && outcome == Outcome::Lost;

    if (!action.afterPrevious && (isLost || endsWithPrevious || endsWith(team.enemyDead)))
    {
        action.afterPrevious = endsWithPrevious;
        return isKeepingAsked(asks, values, team, action) ? std::optional(action) : std::nullopt;
    }

    return isAreaAsked(asks, fails, values, team, action) || isBuildingAsked(asks, fails, values, team, action) ||
                   (fails == TIME_OUT && isForceAsked(asks, team, action)) || isGroupAsked(asks, fails, team, action)
               ? std::optional(action)
               : std::nullopt;
}

bool MissionReader::isAreaAsked(std::string_view asks, std::string_view fails, const ScriptValues& values,
                                const TeamWords& team, FoundAction& action) const
{
    if (fails != TIME_OUT || !values.point[0].has_value() || !values.point[1].has_value() ||
        values.point[2] != std::optional(0))
    {
        return false;
    }

    const std::string anyone = std::format("distancetoposition({},apoint)<?", team.force);
    const std::string all = std::format("iswithinarea({},apoint,?)", team.force);
    const std::string alone = std::format("if(({})and(not inhotspot({},?,?,?)))then", all, team.enemyForce);
    std::optional<std::vector<std::string>> parts = partsOf(asks, "if(" + anyone + ")then");
    action.allUnits = !parts.has_value();
    parts = action.allUnits ? partsOf(asks, "if(" + all + ")then") : parts;
    action.clearOfEnemies = !parts.has_value();

    if (!parts.has_value())
    {
        parts = partsOf(asks, alone);

        if (!parts.has_value() || wholeNumberOf((*parts)[1]) != values.point[0] ||
            wholeNumberOf((*parts)[2]) != values.point[1])
        {
            return false;
        }
    }

    const std::optional<int32_t> radius = wholeNumberOf(parts->front());
    constexpr int32_t EnemiesAway = 2;

    if (!radius.has_value() || *radius < 1 || *radius > MCMissionLimit::AreaRadius ||
        (action.clearOfEnemies && wholeNumberOf(parts->back()) != std::optional(*radius * EnemiesAway)))
    {
        return false;
    }

    if (!groundAt(*values.point[0], *values.point[1]).has_value())
    {
        return false;
    }

    action.kind = MCObjectiveKind::MoveToArea;
    action.x = *values.point[0];
    action.y = *values.point[1];
    action.radius = *radius;
    return true;
}

bool MissionReader::isKeepingAsked(std::string_view asks, const ScriptValues& values, const TeamWords& team,
                                   FoundAction& action)
{
    if (asks == IS_DEAD)
    {
        action.kind = MCObjectiveKind::GuardBuildings;
        return aimAtBuilding(values, action);
    }

    action.kind = MCObjectiveKind::KeepEnemies;
    const auto gone = partsOf(asks, std::format("if(numwithdrawn({})>=?)then", team.enemyForce));
    return gone.has_value() && takeNumber(gone->front(), action);
}

bool MissionReader::isForceAsked(std::string_view asks, const TeamWords& team, FoundAction& action)
{
    for (const auto& [all, some, withdrawnCount] :
         {std::tuple("if(isdead({0}))then", "if(numdead({0})>=?)then", false),
          std::tuple("if(isdeadorfled({0}))then", "if(numdead({0})+numwithdrawn({0})>=?)then", true)})
    {
        action.withdrawnCount = withdrawnCount;

        if (asks == std::vformat(all, std::make_format_args(team.enemyForce)))
        {
            action.kind = MCObjectiveKind::DestroyAll;
            return true;
        }

        if (const auto number = partsOf(asks, std::vformat(some, std::make_format_args(team.enemyForce)));
            number.has_value())
        {
            action.kind = MCObjectiveKind::DestroyEnemies;
            return takeNumber(number->front(), action);
        }
    }

    return false;
}

std::map<int32_t, int32_t> MissionReader::enemyGroups() const
{
    std::map<int32_t, int32_t> groups;

    for (const MCUnitSlot& slot : _slots)
    {
        if (slot.Side == MCMapSide::Team2)
        {
            groups[slot.Group]++;
        }
    }

    return groups;
}

std::vector<EditorObject*> MissionReader::unitsOfGroup(int32_t group) const
{
    const auto isInGroup = [group](const EditorObject* object)
    {
        const auto* const unit = static_cast<const MoverObject*>(object);
        return unit->side == MCMapSide::Team2 && unit->forceGroup == group;
    };

    const std::map<int32_t, int32_t> groups = enemyGroups();
    const auto size = groups.find(group);
    std::vector<EditorObject*> units;
    std::ranges::copy_if(_map.movers, std::back_inserter(units), isInGroup);
    const bool isWhole = size != groups.end() && std::cmp_equal(size->second, units.size());
    return isWhole ? units : std::vector<EditorObject*>();
}

bool MissionReader::isGroupAsked(std::string_view asks, std::string_view fails, const TeamWords& team,
                                 FoundAction& action) const
{
    if (_map.isMatchMap() || &team != &TEAM_WORDS.front())
    {
        return false;
    }

    const auto all = partsOf(asks, "if(isdead(clanstar(?)))then");
    const auto some = partsOf(asks, "if(numdead(clanstar(?))>=?)then");
    const auto captured = partsOf(asks, "if(iscaptured(clanstar(?))>=?)then");
    const auto& said = all.has_value() ? all : some.has_value() ? some : captured;
    const std::optional<int32_t> group = said.has_value() ? wholeNumberOf(said->front()) : std::nullopt;

    if (!group.has_value())
    {
        return false;
    }

    action.group = unitsOfGroup(*group);
    action.withdrawnCount = false;
    const auto size = static_cast<int32_t>(action.group.size());
    const int32_t number = all.has_value() ? size : wholeNumberOf(said->back()).value_or(0);

    if (number < 1 || number > size)
    {
        return false;
    }

    // All of them is what it asks without a number.
    action.number = number < size ? number : 0;

    if (!captured.has_value())
    {
        action.kind = MCObjectiveKind::DestroyUnits;
        return fails == TIME_OUT;
    }

    // Lost once one of them can't be captured any more.
    const std::string gone = std::format("numcapturedeadorfled(clanstar({}))", *group);
    action.kind = MCObjectiveKind::CaptureUnits;
    return action.number == 0 && (fails == std::format("if(({})or({}>0))then", TIME_IS_UP, gone) ||
                                  fails == std::format("if(({0})or({1}-{2}<{1}))then", TIME_IS_UP, size, gone));
}

std::vector<EditorObject*> MissionReader::targetsOf(const std::vector<FoundAction>& actions)
{
    std::vector<EditorObject*> targets;

    for (const FoundAction& action : actions)
    {
        if (action.target != nullptr)
        {
            targets.push_back(action.target);
        }

        targets.insert(targets.end(), action.group.begin(), action.group.end());
    }

    return targets;
}

bool MissionReader::takeNumber(std::string_view said, FoundAction& action)
{
    action.number = wholeNumberOf(said).value_or(0);
    return action.number >= 1 && action.number <= MCMissionLimit::ForceUnits;
}

bool MissionReader::isBuildingAsked(std::string_view asks, std::string_view fails, const ScriptValues& values,
                                    const TeamWords& team, FoundAction& action)
{
    if (asks == IS_DEAD && fails == TIME_OUT)
    {
        action.kind = MCObjectiveKind::DestroyBuildings;
    }
    else if ((asks == std::format("if((iscaptured(x)==1)and(objectside(x)=={}))then", team.sideWord) ||
              (!_map.isMatchMap() && asks == "if(iscaptured(x)==1)then")) &&
             fails == std::format("if(({})or(getobjectdamage(x)>99))then", TIME_IS_UP))
    {
        action.kind = MCObjectiveKind::CaptureBuildings;
    }
    else
    {
        return false;
    }

    return aimAtBuilding(values, action);
}

bool MissionReader::aimAtBuilding(const ScriptValues& values, FoundAction& action)
{
    action.target = values.x.has_value() ? objectOf(*values.x) : nullptr;
    return action.target != nullptr;
}

std::unique_ptr<Objective> MissionReader::objectiveOf(const std::vector<FoundAction>& actions, size_t team,
                                                      int32_t number)
{
    const FoundAction& first = actions.front();
    auto objective = std::make_unique<Objective>(static_cast<int32_t>(first.kind));
    objective->side = TEAM_WORDS[team].side;
    objective->afterLastAction = first.afterPrevious ? 1 : 0;
    // One enemy that leaves is what the kind asks without a number.
    const bool isNumberless = first.kind == MCObjectiveKind::KeepEnemies && first.number == 1;
    objective->count = isNumberless ? 0 : first.number;
    objective->withdrawnCount = first.withdrawnCount;

    if (first.timeLimit > 0)
    {
        objective->timeLimit = timeKept(first.timeLimit, MCMissionLimit::ObjectiveMinutesLeast,
                                        std::format("Objective {}'s time limit", number + 1));
    }

    if (first.kind == MCObjectiveKind::MoveToArea)
    {
        auto& area = static_cast<AreaParameter&>(*objective->parameters[0]);
        area.x = first.x;
        area.y = first.y;
        area.radius = first.radius;
        area.who = first.allUnits ? MCObjectiveMover::AllUnits : MCObjectiveMover::OneUnit;
        area.clearOfEnemies = first.clearOfEnemies;
    }

    const std::vector<EditorObject*> targets = targetsOf(actions);

    for (size_t i = 0; i < targets.size(); i++)
    {
        auto& target = static_cast<TargetParameter&>(*objective->parameters[i]);
        target.cellCol = targets[i]->cellCol;
        target.cellRow = targets[i]->cellRow;
        target.objectId = static_cast<int32_t>(targets[i]->id);
        target.structure = first.group.empty();
    }

    int32_t x = 0;
    int32_t y = 0;

    const auto marker = _markers.find(number);

    if (marker != _markers.end() && objective->parameters[0] != nullptr &&
        objective->parameters[0]->getPosition(&x, &y, _map))
    {
        const MCMapCell asked = marker->second;
        const MCMapCell target = cellAt(x, y);
        objective->hasMarker = true;
        _markers.erase(marker);

        // The 1998 editor put it on the cell before a building's.
        if (std::abs(asked.Col - target.Col) > 1 || std::abs(asked.Row - target.Row) > 1)
        {
            moveMarker(number, asked, target);
        }
    }

    return objective;
}

void MissionReader::moveMarker(int32_t number, const MCMapCell& asked, const MCMapCell& target)
{
    note("Objective {}'s marker is at {}. Your copy has it on the first target, at {}.", number + 1, placeName(asked),
         placeName(target));
}

ScriptNumbers MissionReader::withLeftOut(ScriptNumbers numbers, const MissionScript& script) const
{
    const std::vector<ScriptCheck> checks = script.checks();

    for (size_t objective = 0; objective < numbers.objectives.size(); objective++)
    {
        const ScriptCheck* const check =
            numbers.objectives[objective].empty() ? checkOf(script, checks, static_cast<int32_t>(objective)) : nullptr;

        if (check != nullptr)
        {
            numbers.leftOut.insert(check->line);
        }
    }

    return numbers;
}

ScriptNumbers MissionReader::ownNumbers()
{
    const auto building = [this](int32_t number)
    {
        const EditorObject* const meant = meantBy(number);
        return meant != nullptr ? _map.objectPartId(*meant) : number;
    };

    return {.building = building,
            .place = [this](int32_t x, int32_t y) { return placeOnGround(x, y); },
            .objectives = _objectives,
            .primaries = _primaries,
            .groups = enemyGroups()};
}

std::string MissionReader::objectiveName(size_t team, size_t place)
{
    return std::format("{}.{}", team + 1, place + 1);
}

std::string MissionReader::placeOnGround(int32_t x, int32_t y) const
{
    if (const std::optional<MCMapCell> cell = groundAt(x, y); cell.has_value())
    {
        // What the 1998 editor and the port round otherwise.
        constexpr int32_t Rounded = 1;
        int32_t middleX = 0;
        int32_t middleY = 0;
        _map.cellToWorld(cell->Col, cell->Row, &middleX, &middleY);

        if (std::abs(middleX - x) <= Rounded && std::abs(middleY - y) <= Rounded)
        {
            return std::format("{},{}", cell->Col, cell->Row);
        }
    }

    return std::format("{} {}", x, y);
}
