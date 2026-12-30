#include "stdafx.h"
#include "MapProblems.h"
#include "ControlLink.h"
#include "MapOverlay.h"
#include "MissionEvents.h"
#include "MissionFile.h"
#include "MoverObject.h"
#include "MultiMap.h"
#include "Objective.h"
#include "ObjectLibrary.h"
#include "OwnScript.h"
#include "UnitBrain.h"
#include "WaysOut.h"
#include "ai/move.h"
#include "network/MCMapUnits.h"
#include "platform/MCWindows1252.h"

#include <algorithm>
#include <array>

namespace
{
    /// <summary>A movement map tile's cell bits: two a cell from bit 14, the first whether it can be walked on.</summary>
    constexpr uint32_t PASSABLE_BIT = 14;
    constexpr int32_t CELL_BITS = 2;
    /// <summary>The game play objects a unit and an objective count as.</summary>
    constexpr int32_t UNIT_OBJECTS = 5;
    constexpr int32_t OBJECTIVE_OBJECTS = 4;

    /// <summary><paramref name="object"/>, called <paramref name="name"/>, as a problem's piece.</summary>
    MCMapPiece pieceOf(const EditorObject& object, const char* name)
    {
        return {.Name = name, .Col = object.cellCol, .Row = object.cellRow, .Id = object.id};
    }

    /// <summary>What an order does with the target <paramref name="value"/> is; none for a value that isn't one.</summary>
    std::optional<MCMapOrderKind> orderOn(const OrderValue& value)
    {
        if (value.value.type != PARAMETER_STRUCTURE && value.value.type != PARAMETER_UNIT)
        {
            return std::nullopt;
        }

        if (value.ends)
        {
            return MCMapOrderKind::WaitFor;
        }

        switch (value.order.type)
        {
            case BRAIN_GUARD:
                return MCMapOrderKind::Guard;
            case BRAIN_DESTROY:
                return MCMapOrderKind::Destroy;
            case BRAIN_KILL:
                return MCMapOrderKind::Kill;
            case BRAIN_ESCORT:
                return MCMapOrderKind::Escort;
            default:
                return std::nullopt;
        }
    }

    /// <summary>
    /// Whether the save finds nothing to write for <paramref name="target"/> (UnitBrainWrite.cpp): the game then sends the
    /// unit to the map's first structure or the player's first unit instead (EB-114, EB-115).
    /// </summary>
    bool isTargetGone(EditorMap& map, const TargetParameter& target)
    {
        if (target.isWall())
        {
            return !target.wallStands(map);
        }

        return target.structure ? map.objectCoveringCell(target.cellCol, target.cellRow) == nullptr
                                : map.moverAt(target.cellCol, target.cellRow) == nullptr;
    }

    /// <summary>The units' orders whose targets aren't on the map, in the units' order.</summary>
    std::vector<MCBrokenOrder> brokenOrders(EditorMap& map)
    {
        std::vector<MCBrokenOrder> broken;

        for (const EditorObject* object : map.movers)
        {
            const auto* mover = static_cast<const MoverObject*>(object);

            if (mover->brain == nullptr)
            {
                continue;
            }

            for (const OrderValue& value : mover->brain->values())
            {
                const std::optional<MCMapOrderKind> kind = orderOn(value);

                if (!kind.has_value() || !isTargetGone(map, static_cast<const TargetParameter&>(value.value)))
                {
                    continue;
                }

                const auto& target = static_cast<const TargetParameter&>(value.value);
                broken.push_back({.Unit = pieceOf(*mover, objectLibrary->moverName(mover->id)),
                                  .Kind = *kind,
                                  .Target = target.isSet() ? targetName(static_cast<uint32_t>(target.objectId)) : "",
                                  .IsWall = target.isWall()});
            }
        }

        return broken;
    }

    /// <summary>
    /// The first unit of <paramref name="map"/> that <paramref name="act"/> gives orders to; null for another act. One that
    /// runs its own script takes none.
    /// </summary>
    const EditorObject* firstOrderedBy(const EditorMap& map, const MCEventAction& act)
    {
        const auto isOrdered = [&act](const EditorObject* unit)
        {
            return !unit->name.empty() && static_cast<const MoverObject*>(unit)->script.empty() &&
                   std::ranges::contains(act.Units, unit->name);
        };

        const auto found =
            act.Act == MCEventAct::Orders ? std::ranges::find_if(map.movers, isOrdered) : map.movers.end();
        return found != map.movers.end() ? *found : nullptr;
    }

    /// <summary>
    /// The points of the units' paths that <paramref name="movement"/> or the map's edge lets no unit go to, in the units'
    /// order, and then those of the paths the events give. A path of a finished map's is as its author drew it, and the
    /// game goes as near as it can.
    /// </summary>
    std::vector<MCBlockedPoint> blockedPoints(EditorMap& map, const ScenarioMap& movement)
    {
        std::vector<MCBlockedPoint> blocked;
        const auto isBlocked = [&](int32_t col, int32_t row)
        { return isCellBlocked(movement, col, row) || isPastEdge(map, col, row); };

        for (const EditorObject* object : map.movers)
        {
            const auto* mover = static_cast<const MoverObject*>(object);

            if (mover->brain == nullptr)
            {
                continue;
            }

            for (const OrderValue& value : mover->brain->values())
            {
                if (value.value.type != PARAMETER_PATH)
                {
                    continue;
                }

                for (const LocationParameter& point : static_cast<const PathParameter&>(value.value).points)
                {
                    int32_t col = 0;
                    int32_t row = 0;
                    map.worldToCell(point.x, point.y, &col, &row);

                    if (isBlocked(col, row))
                    {
                        blocked.push_back({.Unit = pieceOf(*mover, objectLibrary->moverName(mover->id)),
                                           .Col = col,
                                           .Row = row,
                                           .Event = {}});
                    }
                }
            }
        }

        for (const MCMissionEvent& event : map.events)
        {
            for (const MCEventAction& act : event.Do)
            {
                const EditorObject* const unit = firstOrderedBy(map, act);

                if (unit == nullptr)
                {
                    continue;
                }

                for (const MCMissionOrders& orders : act.Orders)
                {
                    for (const MCMapCell& point : orders.Path)
                    {
                        if (isBlocked(point.Col, point.Row))
                        {
                            blocked.push_back({.Unit = pieceOf(*unit, objectLibrary->moverName(unit->id)),
                                               .Col = point.Col,
                                               .Row = point.Row,
                                               .Event = MCWindows1252::BytesOf(event.Name).value_or(event.Name)});
                        }
                    }
                }
            }
        }

        return blocked;
    }

    /// <summary>What a control of <paramref name="objectClass"/> is for, or empty for one that does something without links.</summary>
    std::string controlledBy(int32_t objectClass)
    {
        switch (objectClass)
        {
            case OBJECT_CLASS_GATE_CONTROL:
                return "gate";
            case OBJECT_CLASS_TURRET_CONTROL:
                return "turret";
            default:
                return {};
        }
    }

    /// <summary>
    /// The gate and turret controls with nothing linked to them: the mission's script does nothing when one is captured
    /// or destroyed but by its links (FitAblStructures.cpp).
    /// </summary>
    std::vector<MCUnlinkedControl> unlinkedControls(EditorMap& map)
    {
        std::vector<MCUnlinkedControl> unlinked;

        for (const EditorObject* object : map.objects)
        {
            const std::string controls = controlledBy(objectIdClass(object->id));

            if (controls.empty())
            {
                continue;
            }

            if (const ControlLink* link = map.controlLinkFor(*object); link == nullptr || link->linked.empty())
            {
                unlinked.push_back({.Control = pieceOf(*object, objectTypeName(object->id)), .Controls = controls});
            }
        }

        return unlinked;
    }

    /// <summary>
    /// The side that what is on <paramref name="side"/> of <paramref name="map"/> fights on: for a match map's third side
    /// that fights alongside a team, the team's.
    /// </summary>
    int32_t foughtFor(const EditorMap& map, int32_t side)
    {
        const auto* const match = side == MCMapSide::Third ? dynamic_cast<const MultiMap*>(&map) : nullptr;

        if (match == nullptr || !match->thirdSide.Ally.has_value())
        {
            return side;
        }

        return *match->thirdSide.Ally == 0 ? MCMapSide::Team1 : MCMapSide::Team2;
    }

    /// <summary>
    /// The units that join the player and were given something to do: orders, which <paramref name="mission"/> has, the map's,
    /// or a script.
    /// </summary>
    std::vector<MCIdleUnit> idleUnits(const EditorMap& map, const MCMissionSource& mission)
    {
        // The player's own, which the game gives every unit that joins. A copy of a campaign's mission names it.
        constexpr const char* PLAYERS_SCRIPT = "pbrain";
        std::vector<MCIdleUnit> idle;
        auto object = map.movers.begin();

        for (const MCMissionUnitSource& unit : mission.Units)
        {
            const EditorObject& mover = **object++;

            if (!unit.JoinsPlayer)
            {
                continue;
            }

            const auto isGivenOrders = [&unit](const MCMissionEvent& event)
            {
                return std::ranges::any_of(
                    event.Do, [&unit](const MCEventAction& act)
                    { return act.Act == MCEventAct::Orders && std::ranges::contains(act.Units, unit.Name); });
            };

            const std::string& script = static_cast<const MoverObject&>(mover).script;
            const bool hasScript = !script.empty() && _stricmp(script.c_str(), PLAYERS_SCRIPT) != 0;
            const bool waits = unit.Orders.Do == MCUnitOrder::None || unit.Orders == MCMissionOrders{};

            if (hasScript || !waits || !unit.Then.empty() || unit.RepairsAt > 0 || unit.FocusFire ||
                std::ranges::any_of(mission.Events, isGivenOrders))
            {
                idle.push_back({.Unit = pieceOf(mover, objectLibrary->moverName(mover.id)),
                                .Script = hasScript ? script : std::string()});
            }
        }

        return idle;
    }

    /// <summary>
    /// The units that go for repairs and have no bay to go to: none for their kind is on their side, nor does an event put
    /// one on another side than it starts on. A script of a unit's own takes its repairs' place too.
    /// </summary>
    std::vector<MCUnmendedUnit> unmendedUnits(const EditorMap& map)
    {
        const std::vector<std::string> taken = MCBuildingsTaken(map.events);
        std::vector<MCUnmendedUnit> unmended;

        for (const EditorObject* unit : map.movers)
        {
            const auto& mover = static_cast<const MoverObject&>(*unit);
            const int32_t unitClass = objectIdClass(unit->id);
            const int32_t side = foughtFor(map, unit->side);
            const auto mendsIt = [&](const EditorObject* object)
            {
                return objectLibrary->isRepairBayFor(object->id, unitClass) &&
                       (foughtFor(map, object->side) == side || std::ranges::contains(taken, object->name));
            };

            if (mover.repairsAt > 0 && mover.script.empty() && std::ranges::none_of(map.objects, mendsIt))
            {
                unmended.push_back({.Unit = pieceOf(*unit, objectLibrary->moverName(unit->id)),
                                    .Bay = unitClass == OBJECT_CLASS_MECH ? "Mech Repair Bay" : "Vehicle Repair Bay"});
            }
        }

        return unmended;
    }

    /// <summary>The Elementals on the map.</summary>
    std::vector<MCMapPiece> infantry(const EditorMap& map)
    {
        std::vector<MCMapPiece> units;

        for (const EditorObject* unit : map.movers)
        {
            if (objectLibrary->isInfantry(unit->id))
            {
                units.push_back(pieceOf(*unit, objectLibrary->moverName(unit->id)));
            }
        }

        return units;
    }

    /// <summary>
    /// Whether <paramref name="map"/>'s objectives are those a new map has: a side's one, to destroy all enemies.
    /// </summary>
    bool hasNewObjectives(const EditorMap& map)
    {
        const size_t sides = map.isMatchMap() ? MULTI_TEAMS : 1;
        return map.objectives.size() == sides && std::ranges::all_of(map.objectives, &Objective::isAsNew) &&
               (sides == 1 || map.objectives.front()->side != map.objectives.back()->side);
    }

    /// <summary>
    /// Whose objectives have none that <paramref name="map"/>'s script counts as primary (FitAbl::writeScript): it counts
    /// those a save writes, by their sides, and an event only decides one of them. A match's team without an objective has
    /// a problem of its own (MCMapProblemKind::TeamObjectives).
    /// </summary>
    std::array<bool, MULTI_TEAMS> lacksPrimary(const EditorMap& map)
    {
        std::array<int32_t, MULTI_TEAMS> placed{};
        std::array<int32_t, MULTI_TEAMS> primaries{};
        bool isAnyWritten = false;

        for (const Objective* objective : map.objectives)
        {
            const size_t team = map.isMatchMap() && objective->side == MCMapSide::Team2 ? 1 : 0;
            placed[team]++;
            primaries[team] += objective->primary && objective->isSet() ? 1 : 0;
            isAnyWritten = isAnyWritten || objective->isSet();
        }

        const auto lacks = [&](size_t team) { return isAnyWritten && placed[team] > 0 && primaries[team] == 0; };
        return {lacks(0), lacks(1)};
    }

    /// <summary>
    /// An objective only the end of the time wins, without a time limit of its own, which the save writes
    /// (EditorMap::saveUnits).
    /// </summary>
    bool guardsSomething(const Objective& objective)
    {
        return objectiveWaitsForTheEnd(objective.type) && objective.timeLimit == 0 && objective.isSet();
    }

    /// <summary>
    /// How many units <paramref name="objective"/> of a solo mission is about, and how many of them the map has; none for
    /// one that names its own, or is about the units the player brings.
    /// </summary>
    std::optional<MCShortObjective> countOf(const EditorMap& map, const Objective& objective)
    {
        const auto kind = static_cast<MCObjectiveKind>(objective.type);
        const bool guards = kind == MCObjectiveKind::GuardForce;

        if (!MCObjectiveHasNumber(kind) || MCObjectiveHasTargets(kind) ||
            (guards && objective.force == MCObjectiveForce::Own))
        {
            return std::nullopt;
        }

        const int32_t side =
            guards && objective.force == MCObjectiveForce::Allies ? MCMapSide::Team1 : MCMapSide::Team2;
        const auto isOne = [&](const EditorObject* unit)
        {
            const ObjectType& type = objectLibrary->moverGroups[objectIdGroup(unit->id)].types[objectIdType(unit->id)];
            return unit->side == side &&
                   (objective.unitType.IsEmpty() || objective.unitType.CompareNoCase(type.name.c_str()) == 0);
        };

        return MCShortObjective{.Name = std::string(objective.name),
                                .Wanted = (std::max)(objective.count, 1),
                                .There = static_cast<int32_t>(std::ranges::count_if(map.movers, isOne))};
    }

    /// <summary>What <paramref name="map"/> holds against 1998's budgets.</summary>
    MCMapWeight weightOf(EditorMap& map)
    {
        MCMapWeight weight;
        weight.Objects =
            static_cast<int32_t>(map.objects.size()) +
            static_cast<int32_t>(std::ranges::count_if(map.keptObjects, [&map](const EditorMap::KeptObject& kept)
                                                       { return map.isStillThere(kept); }));
        weight.Units = static_cast<int32_t>(map.movers.size() + map.dropZones.size());

        for (int32_t col = 0; col < map.maxRow; col++)
        {
            for (int32_t row = 0; row < map.maxCol; row++)
            {
                const MapOverlay* overlay = map.getTile(col, row)->overlay;

                if (overlay != nullptr && overlay->isBuilding())
                {
                    weight.Overlays++;
                }
            }
        }

        // The game play objects: the objects and drop zones but scenery, the power stations, gates, sensor towers and
        // spray-can objects; then the units and objectives.
        // Original behaviour: a test for turrets with no control sits where only those classes reach it, so it never
        // counts.
        for (const std::list<EditorObject*>* list : {&map.objects, &map.dropZones})
        {
            for (const EditorObject* object : *list)
            {
                switch (objectIdClass(object->id))
                {
                    case OBJECT_CLASS_NONE:
                    case OBJECT_CLASS_DROPZONE:
                    case OBJECT_CLASS_POWER_STATION:
                    case OBJECT_CLASS_SENSOR_TOWER:
                    case OBJECT_CLASS_GATE:
                    case OBJECT_CLASS_SPRAY_CAN:
                        break;
                    default:
                        weight.PlayObjects++;
                        break;
                }
            }
        }

        weight.PlayObjects += static_cast<int32_t>(map.movers.size()) * UNIT_OBJECTS +
                              static_cast<int32_t>(map.objectives.size()) * OBJECTIVE_OBJECTS;
        return weight;
    }

    /// <summary>The objectives' or drop zones' index in the facts: Team 1's first.</summary>
    size_t teamOf(int32_t side)
    {
        return side == MCMapSide::Team1 ? 0 : 1;
    }

    /// <summary>
    /// The drop zones with a place for a unit, by what their mission's file gives them, that isn't on the map or that
    /// <paramref name="movement"/> lets no unit go to; their teams are said on a match map. A unit walks out of most such
    /// places when it's told to, so of a zone that a finished map came with, only its own place counts. The corners that
    /// the map's edge cuts off (<see cref="isPastEdge"/>) are no such places of themselves: units of many of the game's
    /// maps start there. On a map made in the editor <paramref name="movement"/> closes them.
    /// </summary>
    std::vector<MCBlockedDropZone> blockedDropZones(const EditorMap& map, const ScenarioMap& movement, bool isMatch)
    {
        const auto isClosed = [&](const MCScriptPlace& place)
        {
            int32_t col = 0;
            int32_t row = 0;
            map.worldToCell(place.X, place.Y, &col, &row);
            return !map.isCellInGrid(col, row) || isCellBlocked(movement, col, row);
        };

        std::vector<MCBlockedDropZone> blocked;

        for (const EditorObject* zone : map.dropZones)
        {
            const auto isTheZone = [zone](const MCMissionDropZone& came)
            {
                return came.At == MCMapCell{.Col = zone->cellCol, .Row = zone->cellRow} &&
                       came.Formation.Places() == zone->formation.Places();
            };

            const auto places = map.dropZonePlaces(*zone);

            if (std::ranges::any_of(map.finishedDropZones[teamOf(zone->side)], isTheZone)
                    ? isClosed(places.front())
                    : std::ranges::any_of(places, isClosed))
            {
                const int32_t team = static_cast<int32_t>(teamOf(zone->side)) + 1;
                blocked.push_back({.Zone = pieceOf(*zone, ""), .Team = isMatch ? team : 0});
            }
        }

        return blocked;
    }
}

bool isCellBlocked(const ScenarioMap& movement, int32_t col, int32_t row)
{
    const int32_t tileCol = col / MAP_CELLS_PER_TILE;
    const int32_t tileRow = row / MAP_CELLS_PER_TILE;

    if (movement.map == nullptr || col < 0 || row < 0 || tileCol >= movement.width || tileRow >= movement.height)
    {
        return false;
    }

    const MapTile& tile = movement.map[static_cast<size_t>(tileRow * movement.width + tileCol)];
    const int32_t cell = row % MAP_CELLS_PER_TILE * MAP_CELLS_PER_TILE + col % MAP_CELLS_PER_TILE;
    return (tile.cells >> (PASSABLE_BIT + static_cast<uint32_t>(cell * CELL_BITS)) & 1) == 0;
}

MCMapFacts mapFactsOf(EditorMap& map, const ScenarioMap* movement)
{
    MCMapFacts facts;
    facts.IsBegun = !map.events.empty() || !hasNewObjectives(map);
    facts.Units = static_cast<int32_t>(map.movers.size());

    for (const Objective* objective : map.objectives)
    {
        facts.Objectives[teamOf(objective->side)]++;
        facts.HasGuardObjective = facts.HasGuardObjective || guardsSomething(*objective);
    }

    facts.LacksPrimary = lacksPrimary(map);

    for (const EditorObject* zone : map.dropZones)
    {
        facts.DropZones[teamOf(zone->side)]++;
    }

    if (const auto* match = dynamic_cast<const MultiMap*>(&map); match != nullptr)
    {
        facts.IsMatch = true;
        facts.Contents = match->contents();
        facts.TimeLimit = match->team1Settings().timeLimit;

        // The tiles are read only where the budgets count.
        if (MCMapNeedsOf(facts.Contents) == 0)
        {
            facts.Weight = weightOf(map);
        }
    }
    else if (const auto* solo = dynamic_cast<const SingleMap*>(&map); solo != nullptr)
    {
        facts.TimeLimit = solo->settings().timeLimit;

        for (const Objective* objective : map.objectives)
        {
            if (const std::optional<MCShortObjective> count = countOf(map, *objective);
                count.has_value() && count->There < count->Wanted)
            {
                facts.ShortObjectives.push_back(*count);
            }
        }
    }

    for (const Objective* objective : map.objectives)
    {
        if (objective->guardsFirstOnly(map))
        {
            facts.FirstUnitObjectives.emplace_back(objective->name);
        }

        if (facts.TimeLimit > 0 && objective->timeLimit > facts.TimeLimit)
        {
            facts.LateObjectives.emplace_back(objective->name);
        }
    }

    facts.BrokenOrders = brokenOrders(map);
    facts.UnlinkedControls = unlinkedControls(map);
    facts.UnmendedUnits = unmendedUnits(map);
    facts.UnscriptedUnits = unscriptedUnits(map);
    facts.IdleUnits = map.hasJoiningUnits() ? idleUnits(map, missionOf(map)) : std::vector<MCIdleUnit>();

    if (facts.IsMatch)
    {
        facts.SoloUnits = infantry(map);
    }

    facts.HasLinks = !map.controlLinks.empty();
    facts.EventMistakes = eventMistakes(map);
    facts.EventWarnings = eventWarnings(map);

    if (movement == nullptr)
    {
        return facts;
    }

    facts.StuckUnits = stuckUnits(map, *movement);
    facts.BlockedPoints = blockedPoints(map, *movement);
    facts.BlockedDropZones = blockedDropZones(map, *movement, facts.IsMatch);
    return facts;
}

std::vector<MCUnscriptedUnit> unscriptedUnits(const EditorMap& map)
{
    UnitScripts scripts;
    std::vector<MCUnscriptedUnit> unscripted;

    for (const EditorObject* unit : map.movers)
    {
        const std::string& script = static_cast<const MoverObject&>(*unit).script;

        if (!script.empty() && !scripts.has(script))
        {
            unscripted.push_back({.Unit = pieceOf(*unit, objectLibrary->moverName(unit->id)),
                                  .Script = script,
                                  .IsMisnamed = !isUnitScriptName(script)});
        }
    }

    return unscripted;
}

std::vector<MCMapPiece> stuckUnits(const EditorMap& map, const ScenarioMap& movement)
{
    // EB-211 fixed: the original says it of every unit on a closed cell. In the game one walks off it to an open cell
    // that shares a side with its own; a corner isn't enough (played on a shore: 29 of 29 walked, and 0 of 38).
    constexpr std::array<MCMapCell, 4> BESIDE = {{{.Col = -1}, {.Col = 1}, {.Row = -1}, {.Row = 1}}};
    const auto isOpen = [&](int32_t col, int32_t row)
    { return map.isCellInGrid(col, row) && !isCellBlocked(movement, col, row); };

    std::vector<MCMapPiece> stuck;

    for (const EditorObject* mover : map.movers)
    {
        const auto& unit = static_cast<const MoverObject&>(*mover);
        const MCMapCell shown{.Col = unit.cellCol, .Row = unit.cellRow};
        // Where it starts, which may be beside the cell that shows it (MCUnitShift).
        const MCMapCell at = map.isMatchMap() ? shown : map.cellFrom(shown, unit.shift());
        const auto isOpenAt = [&](const MCMapCell& by) { return isOpen(at.Col + by.Col, at.Row + by.Row); };

        if (!isOpen(at.Col, at.Row) && std::ranges::none_of(BESIDE, isOpenAt))
        {
            stuck.push_back(pieceOf(*mover, objectLibrary->moverName(mover->id)));
        }
    }

    return stuck;
}

bool isPiece(const EditorObject& object, const MCMapPiece& piece)
{
    return object.cellCol == piece.Col && object.cellRow == piece.Row && object.id == piece.Id;
}

EditorObject* pieceAt(EditorMap& map, const MCMapPiece& piece)
{
    const auto isIt = [&piece](const EditorObject* object) { return isPiece(*object, piece); };

    if (EditorObject* there = map.objectAtCell(piece.Col, piece.Row); there != nullptr && isIt(there))
    {
        return there;
    }

    // Another stands on its cell too, or that one's edge covers it: an area's flag, a building beside a turned one.
    for (const std::list<EditorObject*>* list : {&map.objects, &map.movers, &map.dropZones})
    {
        if (const auto found = std::ranges::find_if(*list, isIt); found != list->end())
        {
            return *found;
        }
    }

    return nullptr;
}
