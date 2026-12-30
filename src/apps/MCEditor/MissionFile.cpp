#include "stdafx.h"
#include "MissionFile.h"
#include "MissionEvents.h"

#include <expected>
#include <format>
#include <optional>
#include <set>
#include <utility>

#include "ControlLink.h"
#include "EditorMap.h"
#include "MissionForce.h"
#include "MoverObject.h"
#include "MultiMap.h"
#include "Objective.h"
#include "ObjectiveSettings.h"
#include "ObjectLibrary.h"
#include "StaticObject.h"
#include "TileLibrary.h"
#include "UnitBrain.h"
#include "mission/MCMissionEventFields.h"
#include "platform/MCWindows1252.h"
#include "resource.h"

namespace
{
    /// <summary>A mech's variants as its type ends in a mission's text ("Mad Cat A"), by MechObject::variant.</summary>
    constexpr std::string_view VARIANTS = "AWJ";
    /// <summary>The middle cell of a tile, which an order on its wall is kept on.</summary>
    constexpr int32_t MIDDLE_CELL = MAP_CELLS_PER_TILE / 2;
    /// <summary>The side whose drop zones and objectives are team 1's, and a solo mission's player's.</summary>
    constexpr int32_t TEAM_1_SIDE = MCMapSide::Team1;
    constexpr int32_t TEAM_2_SIDE = MCMapSide::Team2;

    int32_t sideOfTeam(size_t team)
    {
        return team == 0 ? TEAM_1_SIDE : TEAM_2_SIDE;
    }

    /// <summary>A box's text as a mission's: UTF-8, a line break one character.</summary>
    std::string missionTextOf(const CString& text)
    {
        std::string bytes(static_cast<LPCTSTR>(text));
        std::erase(bytes, '\r');
        return MCWindows1252::Utf8Of(bytes);
    }

    /// <summary>One of a briefing's texts: a save writes an empty one as a space.</summary>
    std::string briefingTextOf(const CString& text)
    {
        std::string said = missionTextOf(text);
        return said.find_first_not_of(" \n") != std::string::npos ? std::move(said) : std::string();
    }

    /// <summary>A mission's text as a box takes it. The reader has seen that the game has its letters.</summary>
    CString boxTextOf(std::string_view text)
    {
        CString box(MCWindows1252::BytesOf(text).value_or(std::string()).c_str());
        box.Replace("\n", "\r\n");
        return box;
    }

    int32_t within(long value, int32_t least, int32_t most)
    {
        return static_cast<int32_t>((std::clamp)(value, static_cast<long>(least), static_cast<long>(most)));
    }

    bool isSameWord(std::string_view a, std::string_view b)
    {
        const auto lower = [](char letter) { return std::tolower(static_cast<unsigned char>(letter)); };
        return std::ranges::equal(a, b, {}, lower, lower);
    }

    std::string cellText(const MCMapCell& cell)
    {
        return std::format("[{}, {}]", cell.Col, cell.Row);
    }

    MCMapCell cellOf(const EditorObject& object)
    {
        return {.Col = object.cellCol, .Row = object.cellRow};
    }

    MCMapCell cellAt(const EditorMap& map, const LocationParameter& location)
    {
        MCMapCell cell;
        map.worldToCell(location.x, location.y, &cell.Col, &cell.Row);
        return cell;
    }

    void putAt(const EditorMap& map, LocationParameter& location, const MCMapCell& cell)
    {
        map.cellToWorld(cell.Col, cell.Row, &location.x, &location.y);
    }

    /// <summary>What <paramref name="link"/>'s control controls of what stands on the map.</summary>
    std::vector<EditorObject*> controlledBy(EditorMap& map, const EditorObject& control, const ControlLink& link)
    {
        std::vector<EditorObject*> controlled;

        for (const LinkedStructure& linked : link.linked)
        {
            EditorObject* object = buildingOn(map, {.Col = linked.cellCol, .Row = linked.cellRow});

            if (object != nullptr &&
                ControlLink::controls(objectLibrary->linkClass(control.id), objectIdClass(object->id)) &&
                !std::ranges::contains(controlled, object))
            {
                controlled.push_back(object);
            }
        }

        return controlled;
    }

    /// <summary>
    /// Whether what <paramref name="control"/> controls takes its side: what a power station feeds keeps its own.
    /// </summary>
    bool givesItsSide(const EditorObject& control)
    {
        return ControlLink::givesSide(objectLibrary->linkClass(control.id));
    }

    bool isMech(const EditorObject& unit)
    {
        return objectIdClass(unit.id) == OBJECT_CLASS_MECH;
    }

    /// <summary>A type of unit as a mission's text names it: a mech's with its variant.</summary>
    struct UnitType
    {
        const ObjectType* type = nullptr;
        /// <summary>MechObject::variant; none for a vehicle.</summary>
        std::optional<int32_t> variant;

        std::string name() const
        {
            return variant.has_value() ? std::format("{} {}", type->name, VARIANTS[static_cast<size_t>(*variant)])
                                       : type->name;
        }

        /// <summary>The name of its file, or with <paramref name="other"/> of that variant's.</summary>
        std::string profile(std::optional<int32_t> other = std::nullopt) const
        {
            return std::format("{}{}", variant.has_value() ? "PM" : "PV",
                               unitFileNumber(*type, other.has_value() ? other : variant));
        }

        UnitProfiles profiles() const
        {
            UnitProfiles named{.own = profile(), .variants = {}};

            for (size_t other = 0; variant.has_value() && other < VARIANTS.size(); other++)
            {
                named.variants.push_back(profile(static_cast<int32_t>(other)));
            }

            return named;
        }

        /// <summary>A new unit of it facing <paramref name="facing"/>, as the map editor places one.</summary>
        std::unique_ptr<MoverObject> make(const MCMapCell& at, int32_t facing, int32_t side) const
        {
            const uint32_t id = type->frames[static_cast<size_t>(facing)].slots[0].id;

            if (variant.has_value())
            {
                return std::make_unique<MechObject>(id, at.Col, at.Row, side, *variant);
            }

            return std::make_unique<VehicleObject>(id, at.Col, at.Row, side);
        }
    };

    /// <summary>Every type of unit there is.</summary>
    std::vector<UnitType> unitTypes()
    {
        std::vector<UnitType> types;

        for (const ObjectGroup& group : objectLibrary->moverGroups)
        {
            for (const ObjectType& type : group.types)
            {
                // One without its four facings can't be placed (its shapes weren't found).
                if (type.frames.size() < MCMissionWords::Facings.size())
                {
                    continue;
                }

                if (type.objectClass != OBJECT_CLASS_MECH)
                {
                    types.push_back({.type = &type, .variant = std::nullopt});
                    continue;
                }

                for (size_t variant = 0; variant < VARIANTS.size(); variant++)
                {
                    types.push_back({.type = &type, .variant = static_cast<int32_t>(variant)});
                }
            }
        }

        return types;
    }

    UnitType typeOf(const MoverObject& unit)
    {
        UnitType type{.type = &objectLibrary->moverGroups[objectIdGroup(unit.id)].types[objectIdType(unit.id)],
                      .variant = std::nullopt};

        if (isMech(unit))
        {
            const int32_t variant = static_cast<const MechObject&>(unit).variant;
            type.variant = within(variant, 0, static_cast<int32_t>(VARIANTS.size()) - 1);
        }

        return type;
    }

    /// <summary>The name of what an object is: "Gate Control", "Mad Cat A".</summary>
    std::string typeNameOf(const EditorObject& object)
    {
        return isMoverClass(objectIdClass(object.id)) ? typeOf(static_cast<const MoverObject&>(object)).name()
                                                      : std::string(objectTypeName(object.id));
    }

    /// <summary>Whether an object's name is one the map editor gave it: its type and a number.</summary>
    bool isMadeName(const EditorObject& object)
    {
        const std::string start = typeNameOf(object) + " ";
        return object.name.starts_with(start) && object.name.size() > start.size() &&
               std::ranges::all_of(object.name.substr(start.size()),
                                   [](char letter) { return letter >= '0' && letter <= '9'; });
    }

    /// <summary>A control and what it controls.</summary>
    struct Controlled
    {
        const EditorObject* control = nullptr;
        std::vector<EditorObject*> controlled;
    };

    /// <summary>The mission of a map, read off it: <see cref="missionOf"/>.</summary>
    class MissionOfMap
    {
    public:
        explicit MissionOfMap(EditorMap& map) : _map(map), _taken(MCBuildingsTaken(map.events)) {}

        MCMissionSource read()
        {
            _mission.Kind = _map.isMatchMap() ? MCMissionKind::Match : MCMissionKind::Solo;
            findBuildings();
            nameAll();
            readSettings();
            readDropZones();
            std::ranges::transform(_buildings, std::back_inserter(_mission.Buildings),
                                   [this](EditorObject* building) { return buildingSource(*building); });
            std::ranges::transform(_map.movers, std::back_inserter(_mission.Units),
                                   [this](EditorObject* unit) { return unitSource(static_cast<MoverObject&>(*unit)); });

            for (const Objective* objective : _map.objectives)
            {
                readObjective(*objective);
            }

            // One can be lost with the primaries' winning only beside one.
            for (std::vector<MCMissionObjective>& objectives : _mission.Objectives)
            {
                const bool hasPrimary = std::ranges::any_of(objectives, &MCMissionObjective::Primary);

                for (MCMissionObjective& objective : objectives)
                {
                    objective.EndsWithPrimaries = objective.EndsWithPrimaries && hasPrimary && !objective.Primary;
                }
            }

            readMarkers();
            _mission.Events = _map.events;

            return std::move(_mission);
        }

        /// <summary>The objectives <see cref="read"/> gives the mission.</summary>
        NumberedObjectives numberedObjectives()
        {
            NumberedObjectives numbered;

            for (const Objective* objective : _map.objectives)
            {
                if (std::vector<int32_t>& ofTeam = numbered[teamOf(*objective)];
                    ofTeam.size() < MCMissionLimit::Objectives && isWhole(*objective))
                {
                    ofTeam.push_back(objective->identity);
                }
            }

            return numbered;
        }

    private:
        /// <summary>The place of the team <paramref name="objective"/> is in the mission's lists.</summary>
        size_t teamOf(const Objective& objective) const
        {
            return objective.side == TEAM_1_SIDE || !_map.isMatchMap() ? 0 : 1;
        }

        /// <summary>
        /// Whether <paramref name="objective"/> has what its kind is about: one without its place, or without its targets,
        /// isn't in the mission a save writes either.
        /// </summary>
        bool isWhole(const Objective& objective)
        {
            if (objective.type < 0 || objective.type >= OBJECTIVE_COUNT)
            {
                return false;
            }

            if (objective.type == OBJECTIVE_MOVE_TO_AREA)
            {
                return objective.parameters[0]->isSet();
            }

            return !(objectiveTargetsUnits(objective.type) || objectiveTargetsBuildings(objective.type)) ||
                   std::ranges::any_of(targetsOf(objective), [this](const TargetParameter* target)
                                       { return targetObject(*target) != nullptr; });
        }

        /// <summary>
        /// Whether a save writes the side of <paramref name="building"/>: a control's or another structure's with a part of
        /// its own, a vehicle bay's, that of any with salvage, and that of any that an objective, an event or a unit's orders
        /// wait to see captured, or that an event puts on a side.
        /// </summary>
        bool canHaveSide(const EditorObject& building)
        {
            const auto waits = [&](const UnitBrain& order)
            { return targetBuilding(order.until.captured) == &building; };
            const auto waitsFor = [&](const EditorObject* unit)
            {
                const UnitBrain& first = *static_cast<const MoverObject&>(*unit).brain;
                return waits(first) || std::ranges::any_of(first.then, [&waits](const std::unique_ptr<UnitBrain>& order)
                                                           { return waits(*order); });
            };

            const auto captures = [&](const Objective* objective)
            {
                return objective->type == OBJECTIVE_CAPTURE_BUILDINGS &&
                       std::ranges::any_of(targetsOf(*objective), [&](const TargetParameter* target)
                                           { return targetBuilding(*target) == &building; });
            };

            return isMissionStructure(objectIdClass(building.id)) || objectLibrary->isVehicleBay(building.id) ||
                   _map.isPlantInUse(building) || !building.salvage.empty() ||
                   std::ranges::any_of(_map.objectives, captures) ||
                   (!building.name.empty() && std::ranges::contains(_taken, building.name)) ||
                   std::ranges::any_of(_map.movers, waitsFor);
        }

        void addBuilding(EditorObject* building)
        {
            if (building != nullptr && _hasPart.insert(building).second)
            {
                _buildings.push_back(building);
            }
        }

        /// <summary>
        /// The buildings with a part in the mission: first the controls, in their links' order, which a map built from the
        /// text keeps, then what they control, then the rest.
        /// </summary>
        void findBuildings()
        {
            for (const ControlLink* link : _map.controlLinks)
            {
                EditorObject* control = buildingOn(_map, {.Col = link->cellCol, .Row = link->cellRow});

                if (control == nullptr || !ControlLink::isControllerClass(objectLibrary->linkClass(control->id)))
                {
                    continue;
                }

                if (std::vector<EditorObject*> controlled = controlledBy(_map, *control, *link); !controlled.empty())
                {
                    addBuilding(control);
                    _controls.push_back({.control = control, .controlled = std::move(controlled)});
                }
            }

            for (const Controlled& control : _controls)
            {
                std::ranges::for_each(control.controlled, [this](EditorObject* building) { addBuilding(building); });
            }

            for (EditorObject* object : _map.objects)
            {
                if (!isAreaFlag(object->id) &&
                    ((object->side != MCMapSide::Neutral && canHaveSide(*object)) ||
                     (!object->name.empty() && (object->isNamedByAuthor || !isMadeName(*object))) ||
                     !object->salvage.empty() || !object->label.empty() || object->animation != 0 ||
                     object->isLeftAlone))
                {
                    addBuilding(object);
                }
            }

            for (EditorObject* unit : _map.movers)
            {
                for (const OrderValue& value : static_cast<MoverObject*>(unit)->brain->values())
                {
                    if (value.value.type != PARAMETER_STRUCTURE)
                    {
                        continue;
                    }

                    if (const auto& target = static_cast<const TargetParameter&>(value.value); target.structure)
                    {
                        addBuilding(targetBuilding(target));
                    }
                }
            }

            for (const Objective* objective : _map.objectives)
            {
                for (const TargetParameter* target : targetsOf(*objective))
                {
                    if (target->structure)
                    {
                        addBuilding(targetBuilding(*target));
                    }
                }
            }

            const std::vector<std::string> ofEvents = MCBuildingsOfEvents(_map.events);

            for (EditorObject* object : _map.objects)
            {
                if (!object->name.empty() && !isAreaFlag(object->id) && std::ranges::contains(ofEvents, object->name))
                {
                    addBuilding(object);
                }
            }
        }

        /// <summary>Gives each building and unit of the mission a name of its own.</summary>
        void nameAll()
        {
            std::set<std::string> taken;
            std::vector<EditorObject*> unnamed;

            const auto keep = [&](EditorObject* object)
            {
                if (object->name.empty() || !taken.insert(object->name).second)
                {
                    unnamed.push_back(object);
                }
            };

            std::ranges::for_each(_buildings, keep);
            std::ranges::for_each(_map.movers, keep);
            // Nor one an event has for a thing that is gone: the event would be about this one then.
            std::ranges::copy(MCNamesInEvents(_map.events), std::inserter(taken, taken.end()));
            std::map<std::string, int32_t> numbers;

            for (EditorObject* object : unnamed)
            {
                const std::string type = typeNameOf(*object);

                do
                {
                    object->name = std::format("{} {}", type, ++numbers[type]);
                } while (!taken.insert(object->name).second);
            }
        }

        EditorObject* targetBuilding(const TargetParameter& target)
        {
            return target.isSet() && !target.isWall() ? buildingOn(_map, {.Col = target.cellCol, .Row = target.cellRow})
                                                      : nullptr;
        }

        /// <summary>The building or unit a target is, if it's still there.</summary>
        const EditorObject* targetObject(const TargetParameter& target)
        {
            return target.structure ? targetBuilding(target)
                   : target.isSet() ? _map.moverAt(target.cellCol, target.cellRow)
                                    : nullptr;
        }

        /// <summary>The name of a target that is still there; empty for none.</summary>
        std::string targetName(const TargetParameter& target)
        {
            const EditorObject* object = targetObject(target);
            return object != nullptr ? object->name : std::string();
        }

        /// <summary>The cell of a target that is a wall or bridge still there; none for another.</summary>
        std::optional<MCMapCell> wallCell(const TargetParameter& target) const
        {
            return target.isWall() && target.wallStands(_map)
                       ? std::optional(MCMapCell{.Col = target.cellCol, .Row = target.cellRow})
                       : std::nullopt;
        }

        /// <summary>An objective's targets that are set; none for the kinds without.</summary>
        static std::vector<const TargetParameter*> targetsOf(const Objective& objective)
        {
            std::vector<const TargetParameter*> targets;

            for (const Parameter* parameter : objective.parameters)
            {
                if (parameter != nullptr && parameter->isSet() &&
                    (parameter->type == PARAMETER_STRUCTURE || parameter->type == PARAMETER_UNIT))
                {
                    targets.push_back(static_cast<const TargetParameter*>(parameter));
                }
            }

            return targets;
        }

        MCMissionTeam teamOf(const MissionSettings& settings) const
        {
            const bool match = _mission.Kind == MCMissionKind::Match;
            MCMissionTeam team;
            team.ResourcePoints = within(settings.resourcePoints, 0, MCMissionLimit::ResourcePoints);
            team.DropWeight =
                within(settings.playerForceLimit, MCMissionLimit::DropWeightLeast, MCMissionLimit::DropWeight);
            team.SmallArtillery = within(settings.artillerySmall, 0, MCMissionLimit::Strikes);
            team.LargeArtillery = within(settings.artilleryLarge, 0, MCMissionLimit::Strikes);
            team.SensorProbes = within(settings.artillerySensor, 0, MCMissionLimit::Strikes);
            // A match has none: its boxes don't ask.
            team.CameraDrones = match ? 0 : within(settings.artilleryCamera, 0, MCMissionLimit::Strikes);
            return team;
        }

        static MCMissionBriefing briefingOf(const MissionText& text)
        {
            return {.Title = std::nullopt,
                    .Objectives = briefingTextOf(text.dispatch),
                    .Description = briefingTextOf(text.fireSupport),
                    .TacticalWarnings = briefingTextOf(text.tacticalNotice),
                    .TacticalNotices = briefingTextOf(text.closing)};
        }

        static constexpr int32_t SecondsAMinute = 60;

        void readSettings()
        {
            _mission.Title = missionTextOf(_map.missionText.title);
            _mission.TimeOfDay = static_cast<int32_t>(_map.timeOfDay);
            _mission.Weather = static_cast<int32_t>(MissionWeatherOf(_map.weather).value);
            _mission.MusicTrack = _map.musicTrack;
            long timeLimit = 0;

            if (_mission.Kind == MCMissionKind::Match)
            {
                const auto& map = static_cast<const MultiMap&>(_map);
                _mission.Description = missionTextOf(map.description);
                _mission.Teams = {teamOf(map.teams[0]), teamOf(map.teams[1])};
                _mission.Teams[0].Briefing = briefingOf(map.missionText);
                _mission.Teams[1].Briefing = briefingOf(map.clanText);

                if (std::string title = missionTextOf(map.clanText.title); title != _mission.Title)
                {
                    _mission.Teams[1].Briefing.Title = std::move(title);
                }

                _mission.ThirdSide = MCWindows1252::Utf8Of(map.thirdSide.Name);
                _mission.ThirdSideFights = map.thirdSide.Ally.has_value() ? *map.thirdSide.Ally + 1 : 0;
                _mission.MatchOptions = map.matchOptions;
                timeLimit = map.teams[0].timeLimit;
            }
            else
            {
                const auto& map = static_cast<const SingleMap&>(_map);
                const MissionSettings settings = map.settings();
                _mission.Force = map.force;
                _mission.Shop = map.shop;
                _mission.TrainCars = map.trainCars;
                _mission.Teams[0] = teamOf(settings);
                _mission.Teams[0].Briefing = briefingOf(_map.missionText);
                _mission.TechnologyBase = settings.noUller ? 0 : 1;
                timeLimit = settings.timeLimit;
            }

            _mission.TimeLimit = timeLimit <= 0
                                     ? 0
                                     : within(timeLimit, MCMissionLimit::TimeLimitMinutesLeast * SecondsAMinute,
                                              MCMissionLimit::TimeLimitMinutes * SecondsAMinute);
        }

        /// <summary>The Extraction Markers that aren't an objective's area's, once the objectives are read.</summary>
        void readMarkers()
        {
            for (const EditorObject* object : _map.objects)
            {
                const auto hasArea = [at = cellOf(*object)](const std::vector<MCMissionObjective>& objectives)
                { return std::ranges::contains(objectives, std::optional(at), &MCMissionObjective::At); };

                if (isAreaFlag(object->id) && !std::ranges::any_of(_mission.Objectives, hasArea) &&
                    _mission.Markers.size() < MCMissionLimit::Markers)
                {
                    _mission.Markers.push_back(cellOf(*object));
                }
            }
        }

        void readDropZones()
        {
            for (const EditorObject* zone : _map.dropZones)
            {
                const size_t team = zone->side == TEAM_1_SIDE || _mission.Kind == MCMissionKind::Solo ? 0 : 1;

                if (std::vector<MCMissionDropZone>& zones = _mission.DropZones[team];
                    zones.size() < MCMissionLimit::DropZones)
                {
                    zones.push_back({.At = cellOf(*zone), .Formation = zone->standing()});
                }
            }
        }

        MCMissionBuilding buildingSource(EditorObject& building)
        {
            MCMissionBuilding source{.Name = building.name,
                                     .Type = typeNameOf(building),
                                     .At = cellOf(building),
                                     .Label = building.label,
                                     .Animation = building.animation};

            if (_mission.Kind == MCMissionKind::Solo)
            {
                source.Salvage = building.salvage;
                source.IsLeftAlone = building.isLeftAlone;
            }

            const bool takesItsControls = std::ranges::any_of(
                _controls, [&building](const Controlled& control)
                { return givesItsSide(*control.control) && std::ranges::contains(control.controlled, &building); });

            if (building.side != MCMapSide::Neutral && !takesItsControls && canHaveSide(building))
            {
                source.Side = building.side;
            }

            if (const auto own = std::ranges::find(_controls, &building, &Controlled::control); own != _controls.end())
            {
                std::ranges::transform(own->controlled, std::back_inserter(source.Controls), &EditorObject::name);
            }

            return source;
        }

        MCMissionUnitSource unitSource(MoverObject& unit)
        {
            const UnitType type = typeOf(unit);
            const auto facing = static_cast<int32_t>(objectIdFrame(unit.id));
            const std::unique_ptr<MoverObject> fresh = type.make(cellOf(unit), facing, unit.side);
            MCMissionUnitSource source{
                .Name = unit.name,
                .Type = type.name(),
                .At = cellOf(unit),
                .Side = unit.side,
                .Facing = facing,
                .Entry = unit.entryTime,
                .JoinsPlayer = unit.sideInMission() == MCMapSide::Player,
                .Orders = ordersOf(unit, *unit.brain),
            };

            for (const std::unique_ptr<UnitBrain>& next : unit.brain->then)
            {
                source.Then.push_back(ordersOf(unit, *next));
            }

            if (unit.rank != fresh->rank)
            {
                source.Pilot = within(unit.rank, 0, static_cast<int32_t>(MCMissionWords::Pilots.size()) - 1);
            }

            if (unit.paintScheme != fresh->paintScheme)
            {
                source.Color = within(unit.paintScheme, 0, static_cast<int32_t>(MCMissionWords::Colors.size()) - 1);
            }

            source.Equipment = unit.equipment;
            source.RepairsAt = unit.repairsAt;
            source.FocusFire = unit.focusFire;
            source.Script = MCWindows1252::Utf8Of(unit.script);
            source.UnitFile = MCWindows1252::Utf8Of(unit.unitFile);
            source.PilotFile = MCWindows1252::Utf8Of(unit.pilotFile);
            source.Body = unit.body;

            if (unit.keptPlace.has_value())
            {
                source.Group = unit.keptPlace->Group + 1;
                source.PlaceInGroup = unit.keptPlace->Role + 1;
            }

            source.Shift = unit.shift();

            return source;
        }

        MCMissionOrders ordersOf(const MoverObject& unit, UnitBrain& brain)
        {
            MCMissionOrders orders{.Do = static_cast<MCUnitOrder>(brain.type),
                                   .Rounds = brain.rounds,
                                   .Until = {.Seconds = brain.until.seconds,
                                             .Hit = brain.until.hit,
                                             .EnemyWithin = brain.until.enemyWithin,
                                             .DamagedTo = brain.until.damagedTo,
                                             .Destroyed = targetName(brain.until.destroyed),
                                             .Captured = targetName(brain.until.captured),
                                             .WallDestroyed = wallCell(brain.until.destroyed)}};

            if (orders.Do == MCUnitOrder::None || brain.type >= BRAIN_COUNT)
            {
                return orders;
            }

            orders.Engage = within(brain.engageRadius.value, 0, MCMissionLimit::EngageMost);
            orders.Tactic = within(brain.tactic.value, 0, static_cast<int32_t>(MCMissionWords::Tactics.size()) - 1);
            orders.Chase = brain.chase;
            orders.AnyEnemy = brain.anyEnemy;
            orders.LeastValue = brain.leastValue;
            orders.Run = brain.run.value;

            if (const BoolParameter* moveAndFire = brain.moveAndFireValue(); moveAndFire != nullptr)
            {
                orders.MoveAndFire = moveAndFire->value;
            }

            if (const NumberParameter* delay = brain.delayValue(); delay != nullptr)
            {
                orders.Delay = within(delay->value, 0, MCMissionLimit::DelaySeconds);
            }

            if (const PathParameter* path = brain.path(); path != nullptr)
            {
                for (const LocationParameter& point : path->points)
                {
                    if (orders.Path.size() < MCMissionLimit::Path)
                    {
                        orders.Path.push_back(cellAt(_map, point));
                    }
                }

                // A path without a point keeps a unit where it is, and a text says so.
                if (orders.Path.empty())
                {
                    orders.Path.push_back(cellOf(unit));
                }
            }

            if (const TargetParameter* target = brain.target(); target != nullptr)
            {
                orders.Wall = wallCell(*target);
                orders.Target = targetName(*target);
            }

            if (orders.Do == MCUnitOrder::Escort)
            {
                orders.Direction =
                    MCEscortDirection::InTurn(static_cast<int32_t>(static_cast<EscortBrain&>(brain).direction.value));
            }

            return orders;
        }

        void readObjective(const Objective& objective)
        {
            std::vector<MCMissionObjective>& objectives = _mission.Objectives[teamOf(objective)];

            if (objectives.size() >= MCMissionLimit::Objectives || !isWhole(objective))
            {
                return;
            }

            MCMissionObjective source{.Do = static_cast<MCObjectiveKind>(objective.type),
                                      .Primary = objective.primary,
                                      .Marker = objective.hasMarker,
                                      .AfterPrevious = objective.afterLastAction != 0 && !objectives.empty()};
            source.Number = within(objective.count, 0, MCMissionLimit::ForceUnits);
            source.Type = missionTextOf(objective.unitType);
            source.Force = objective.force;
            source.WithdrawnCount = objective.withdrawnCount && source.Type.empty();
            source.IsByScript = objective.isByScript && source.Do == MCObjectiveKind::ByEvents;
            source.TimeLimit = objective.timeLimit <= 0
                                   ? 0
                                   : within(objective.timeLimit, MCMissionLimit::ObjectiveMinutesLeast * SecondsAMinute,
                                            MCMissionLimit::TimeLimitMinutes * SecondsAMinute);
            // A match has no use for a reward.
            source.Reward =
                _mission.Kind == MCMissionKind::Match ? 0 : within(objective.reward, 0, MCMissionLimit::ResourcePoints);
            source.EndsWithPrimaries = objective.endsWithPrimaries;

            // 1998's box has a number of enemies in the kind for all of them.
            if (objective.type == OBJECTIVE_DESTROY_ALL)
            {
                if (const auto& all = static_cast<const NumberParameter&>(*objective.parameters[0]);
                    all.value != PARAMETER_ALL)
                {
                    source.Do = MCObjectiveKind::DestroyEnemies;
                    source.Number = within(static_cast<int32_t>(all.value), 1, MCMissionLimit::ForceUnits);
                }
            }

            if (objective.name != objectiveKindName(objective.type))
            {
                source.Description = missionTextOf(objective.name);
            }

            if (objective.type == OBJECTIVE_MOVE_TO_AREA)
            {
                const auto& area = static_cast<const AreaParameter&>(*objective.parameters[0]);
                source.At = cellAt(_map, area);
                source.Radius = within(area.radius, 1, MCMissionLimit::AreaRadius);
                source.Who = area.who;
                source.ClearOfEnemies = area.clearOfEnemies && area.who != MCObjectiveMover::OneUnit;
            }
            else if (objectiveTargetsUnits(objective.type) || objectiveTargetsBuildings(objective.type))
            {
                for (const TargetParameter* target : targetsOf(objective))
                {
                    std::string name = targetName(*target);

                    if (!name.empty() && !std::ranges::contains(source.Targets, name))
                    {
                        source.Targets.push_back(std::move(name));
                    }
                }

                // One may have gone from the map since.
                source.Number = (std::min)(source.Number, static_cast<int32_t>(source.Targets.size()));
            }

            objectives.push_back(std::move(source));
        }

        EditorMap& _map;
        MCMissionSource _mission;
        /// <summary>The names of the buildings the events take.</summary>
        std::vector<std::string> _taken;
        std::vector<EditorObject*> _buildings;
        std::set<const EditorObject*> _hasPart;
        std::vector<Controlled> _controls;
    };

    std::string meantOf(std::string_view name, const std::vector<std::string>& names)
    {
        const std::optional<std::string_view> meant = MCNearestWord(name, {names.begin(), names.end()});
        return meant.has_value() ? std::format("; did you mean \"{}\"?", *meant) : "";
    }

    std::optional<UnitType> typeNamed(const std::vector<UnitType>& types, std::string_view name)
    {
        const auto found =
            std::ranges::find_if(types, [&](const UnitType& type) { return isSameWord(type.name(), name); });
        return found != types.end() ? std::optional(*found) : std::nullopt;
    }

    /// <summary>What to write for <paramref name="name"/>, which isn't one of <paramref name="types"/>: the end of its mistake.</summary>
    std::string meantTypeOf(const std::vector<UnitType>& types, std::string_view name)
    {
        std::vector<std::string> names;
        std::ranges::transform(types, std::back_inserter(names), &UnitType::name);

        if (const auto mech =
                std::ranges::find_if(types, [&](const UnitType& type)
                                     { return type.variant.has_value() && isSameWord(type.type->name, name); });
            mech != types.end())
        {
            const std::string& own = mech->type->name;
            return std::format(": a 'Mech's type has its variant, \"{} A\", \"{} W\" or \"{} J\"", own, own, own);
        }

        return meantOf(name, names);
    }

    /// <summary>What a mission's text can name on a map: the types of unit there are, and what stands on it.</summary>
    class MapNames
    {
    public:
        explicit MapNames(const EditorMap& map) : _types(unitTypes())
        {
            for (EditorObject* object : map.objects)
            {
                if (!isAreaFlag(object->id))
                {
                    _standing.emplace(std::pair(object->cellCol, object->cellRow), object);
                }
            }
        }

        std::optional<UnitType> findType(std::string_view name) const { return typeNamed(_types, name); }

        /// <summary>What to write for <paramref name="name"/>, which isn't a type of unit: the end of its mistake.</summary>
        std::string meantType(std::string_view name) const { return meantTypeOf(_types, name); }

        /// <summary>The object whose own cell is <paramref name="at"/>, an area's flag aside.</summary>
        EditorObject* standingOn(const MCMapCell& at) const
        {
            const auto found = _standing.find(std::pair(at.Col, at.Row));
            return found != _standing.end() ? found->second : nullptr;
        }

        EditorObject* findBuilding(const MCMissionBuilding& building) const
        {
            EditorObject* object = standingOn(building.At);
            return object != nullptr && isSameWord(objectTypeName(object->id), building.Type) ? object : nullptr;
        }

        /// <summary>Where the building of <paramref name="building"/>'s type nearest to its place is, as a mistake ends.</summary>
        std::string meantBuilding(const MCMissionBuilding& building) const
        {
            const EditorObject* nearest = nullptr;
            int64_t least = 0;
            std::set<std::string> names;

            for (const auto& [cell, object] : _standing)
            {
                const char* type = objectTypeName(object->id);
                names.insert(type);

                if (!isSameWord(type, building.Type))
                {
                    continue;
                }

                const int64_t across = cell.first - building.At.Col;
                const int64_t down = cell.second - building.At.Row;

                if (const int64_t distance = across * across + down * down; nearest == nullptr || distance < least)
                {
                    nearest = object;
                    least = distance;
                }
            }

            return nearest != nullptr ? std::format("; the nearest is at {}", cellText(cellOf(*nearest)))
                                      : "; the map has none" + meantOf(building.Type, {names.begin(), names.end()});
        }

    private:
        std::vector<UnitType> _types;
        std::map<std::pair<int32_t, int32_t>, EditorObject*> _standing;
    };

    /// <summary>What a mission's text says that isn't so on a map: <see cref="mistakesOnMap"/>.</summary>
    class MissionOnMapChecks
    {
    public:
        MissionOnMapChecks(EditorMap& map, const MCMissionReading& reading)
            : _map(map), _reading(reading), _mission(reading.Mission), _names(map)
        {
        }

        std::vector<MCTextMistake> run()
        {
            std::vector<MCTextMistake> mistakes = runBesidesEvents();

            if (isMapsKind())
            {
                std::ranges::move(eventMistakesOnMap(_map, _reading), std::back_inserter(mistakes));
            }

            return mistakes;
        }

        /// <summary>All but what its events say that isn't so.</summary>
        std::vector<MCTextMistake> runBesidesEvents()
        {
            if (!isMapsKind())
            {
                note("kind", _map.isMatchMap() ? "the map is a match's: \"kind\" must be \"match\""
                                               : "the map is a solo mission's: \"kind\" must be \"solo\"");
                return std::move(_mistakes);
            }

            std::ranges::for_each(_mission.Buildings, [this](const auto& building) { checkBuilding(building); });
            std::ranges::for_each(_mission.Buildings, [this](const auto& building) { checkControls(building); });
            checkDropZones();
            std::ranges::for_each(_mission.Units, [this](const auto& unit) { checkUnit(unit); });
            checkObjectives();
            checkMarkers();
            std::ranges::for_each(mistakesInForces(_mission),
                                  [this](const ForceMistake& mistake) { note(mistake.path, mistake.what); });
            return std::move(_mistakes);
        }

        /// <summary>Only what the orders its events give units say that isn't so.</summary>
        std::vector<MCTextMistake> runOrdersOfEvents()
        {
            for (const MCMissionEvent& event : _mission.Events)
            {
                for (size_t act = 0; act < event.Do.size(); act++)
                {
                    for (size_t i = 0; i < event.Do[act].Orders.size(); i++)
                    {
                        checkOrders(event.Name, event.Do[act].Orders[i],
                                    std::format("events/{}/do/{}/orders/{}", event.Name, act + 1, i + 1));
                    }
                }
            }

            return std::move(_mistakes);
        }

    private:
        bool isMapsKind() const { return (_mission.Kind == MCMissionKind::Match) == _map.isMatchMap(); }

        void note(std::string_view path, std::string what)
        {
            _mistakes.push_back({.At = _reading.PlaceOf(path), .What = std::move(what)});
        }

        /// <summary>Whether <paramref name="at"/> is on the map; if not, <paramref name="who"/>'s mistake is noted.</summary>
        bool checkCell(std::string_view path, std::string_view who, const MCMapCell& at)
        {
            if (_map.isCellInGrid(at.Col, at.Row))
            {
                return true;
            }

            note(path, std::format("{}: {} is off the map, which has {} columns and {} rows", who, cellText(at),
                                   _map.maxRow * MAP_CELLS_PER_TILE, _map.maxCol * MAP_CELLS_PER_TILE));
            return false;
        }

        /// <summary>Takes a cell of its own for <paramref name="who"/>, or notes what has it.</summary>
        void takeCell(std::string_view path, std::string_view who, const MCMapCell& at)
        {
            if (!checkCell(path, who, at))
            {
                return;
            }

            const EditorObject* there = _names.standingOn(at);
            const auto [taken, isFree] = _taken.emplace(std::pair(at.Col, at.Row), who);

            if (there != nullptr || !isFree)
            {
                note(path,
                     std::format("{}: {} is at {} already", who,
                                 there != nullptr ? std::format("a \"{}\"", objectTypeName(there->id)) : taken->second,
                                 cellText(at)));
            }
        }

        void checkBuilding(const MCMissionBuilding& building)
        {
            const std::string path = std::format("buildings/{}", building.Name);

            if (!checkCell(path + "/at", building.Name, building.At))
            {
                return;
            }

            const EditorObject* object = _names.findBuilding(building);

            if (object == nullptr && isSameWord(building.Type, objectTypeName(flagObjectId())))
            {
                note(path + "/type", std::format("{}: an \"{}\" isn't a building; its cell goes in \"markers\"",
                                                 building.Name, building.Type));
            }
            else if (object == nullptr)
            {
                const EditorObject* there = _names.standingOn(building.At);
                note(path + "/at",
                     std::format("{}: no \"{}\" stands at {}{}{}", building.Name, building.Type, cellText(building.At),
                                 there != nullptr ? std::format(", but a \"{}\" does", objectTypeName(there->id)) : "",
                                 _names.meantBuilding(building)));
            }
            else if (const auto [first, isNew] = _found.emplace(object, building.Name); !isNew)
            {
                note(path + "/at",
                     std::format("{} and {} are the same \"{}\"", first->second, building.Name, building.Type));
            }
            else if (building.Side.value_or(MCMapSide::Neutral) != MCMapSide::Neutral &&
                     !isMissionStructure(objectIdClass(object->id)) && !objectLibrary->isVehicleBay(object->id) &&
                     !(objectLibrary->isIdlePlant(object->id) && !building.Controls.empty()) &&
                     building.Salvage.empty() && !_mission.IsToCapture(building.Name) &&
                     !_mission.IsTaken(building.Name))
            {
                note(path + "/side",
                     std::format(
                         "{}: a \"{}\" can't have a side, unless it has salvage or an objective or an event takes it",
                         building.Name, building.Type));
            }
            else if (!building.Salvage.empty() && !objectLibrary->isCapturable(object->id))
            {
                note(path + "/salvage",
                     std::format("{}: a \"{}\" can't be captured, so it gives nothing", building.Name, building.Type));
            }
            else
            {
                checkLooks(path, building, *object);
            }
        }

        void checkLooks(const std::string& path, const MCMissionBuilding& building, const EditorObject& object)
        {
            const int32_t animations = objectLibrary->animationsOf(object.id);

            if (building.Animation > animations)
            {
                note(path + "/animation",
                     animations == 0
                         ? std::format("{}: a \"{}\" has no animations", building.Name, building.Type)
                         : std::format("{}: a \"{}\" has {} animation{}, not {}", building.Name, building.Type,
                                       animations, animations == 1 ? "" : "s", building.Animation));
            }

            if (!building.Label.empty() && !objectLibrary->hasLabel(object.id))
            {
                note(path + "/label",
                     std::format("{}: the game shows no name for a \"{}\"", building.Name, building.Type));
            }
        }

        void checkControls(const MCMissionBuilding& building)
        {
            const EditorObject* control = _names.findBuilding(building);

            for (size_t i = 0; control != nullptr && i < building.Controls.size(); i++)
            {
                const MCOptionalRef<const MCMissionBuilding> target = _mission.FindBuilding(building.Controls[i]);
                const EditorObject* controlled = target.has_value() ? _names.findBuilding(target->get()) : nullptr;

                if (controlled == nullptr)
                {
                    continue;
                }

                const std::string path = std::format("buildings/{}/controls/{}", building.Name, i);

                if (!ControlLink::controls(objectLibrary->linkClass(control->id), objectIdClass(controlled->id)))
                {
                    note(path,
                         std::format("{}: a \"{}\" can't control a \"{}\" ({})", building.Name,
                                     objectTypeName(control->id), objectTypeName(controlled->id), target->get().Name));
                    continue;
                }

                // Of power stations it may have more: some of 1998's maps stop a control when either of two is lost.
                if (!givesItsSide(*control))
                {
                    continue;
                }

                if (const auto [first, isNew] = _controlOf.try_emplace(controlled, building.Name);
                    !isNew && first->second != building.Name)
                {
                    note(path, std::format("{}: {} controls it already, and a building can have only one control",
                                           target->get().Name, first->second));
                }
                else if (target->get().Side.has_value() &&
                         target->get().Side != building.Side.value_or(MCMapSide::Neutral))
                {
                    note(std::format("buildings/{}/side", target->get().Name),
                         std::format("{}: its side is that of {}, which controls it", target->get().Name,
                                     building.Name));
                }
            }
        }

        void checkDropZones()
        {
            for (size_t team = 0; team < _mission.DropZones.size(); team++)
            {
                const bool match = _mission.Kind == MCMissionKind::Match;
                const std::string path =
                    match ? std::format("drop zones/{}", MCMissionWords::Teams[team]) : "drop zones";
                const std::string who =
                    match ? std::format("a drop zone of {}", MCMissionWords::Teams[team]) : std::string("a drop zone");

                for (size_t i = 0; i < _mission.DropZones[team].size(); i++)
                {
                    takeCell(std::format("{}/{}", path, i), who, _mission.DropZones[team][i].At);
                }
            }
        }

        void checkMarkers()
        {
            for (size_t i = 0; i < _mission.Markers.size(); i++)
            {
                checkCell(std::format("markers/{}", i), "a marker", _mission.Markers[i]);
            }
        }

        void checkUnit(const MCMissionUnitSource& unit)
        {
            const std::string path = std::format("units/{}", unit.Name);

            if (const std::optional<UnitType> type = _names.findType(unit.Type); !type.has_value())
            {
                note(path + "/type",
                     std::format("{}: there is no \"{}\"{}", unit.Name, unit.Type, _names.meantType(unit.Type)));
            }
            else if (type->type->isInfantry)
            {
                checkInfantry(unit, path);
            }

            takeCell(path + "/at", unit.Name, unit.At);

            if (const MCMapCell from = _map.cellFrom(unit.At, unit.Shift);
                _map.isCellInGrid(unit.At.Col, unit.At.Row) && !_map.isCellInGrid(from.Col, from.Row))
            {
                note(path + (unit.Shift.X != 0 ? "/shift x" : "/shift y"),
                     std::format("{}: \"shift x\" and \"shift y\" put it off the map", unit.Name));
            }

            checkOrders(unit.Name, unit.Orders, unit.Then.empty() ? path + "/orders" : path + "/orders/1");

            for (size_t i = 0; i < unit.Then.size(); i++)
            {
                checkOrders(unit.Name, unit.Then[i], std::format("{}/orders/{}", path, i + 2));
            }
        }

        /// <summary>What an Elemental can't have (ObjectLibrary::isInfantry).</summary>
        void checkInfantry(const MCMissionUnitSource& unit, const std::string& path)
        {
            if (_map.isMatchMap())
            {
                note(path + "/type", std::format("{}: only a solo mission can have an {}", unit.Name, unit.Type));
            }

            if (unit.Equipment.has_value())
            {
                note(path + "/equipment", std::format("{}: an {} always has the same weapons", unit.Name, unit.Type));
            }

            if (unit.RepairsAt > 0)
            {
                note(path + "/repairs at", std::format("{}: no repair bay takes an {}", unit.Name, unit.Type));
            }
        }

        /// <summary>What the orders <paramref name="who"/> has or gives say that isn't so.</summary>
        void checkOrders(std::string_view who, const MCMissionOrders& orders, const std::string& path)
        {
            for (size_t i = 0; i < orders.Path.size(); i++)
            {
                checkCell(std::format("{}/path/{}", path, i), who, orders.Path[i]);
            }

            checkWall(path + "/wall", who, orders.Wall);
            checkWall(path + "/until/wall destroyed", who, orders.Until.WallDestroyed);

            if (orders.Do == MCUnitOrder::Guard || orders.Do == MCUnitOrder::DestroyStructure)
            {
                checkTarget(path + "/target", who, orders.Target);
            }

            checkTarget(path + "/until/destroyed", who, orders.Until.Destroyed);
            // An order waits for ever for what can't be captured.
            checkCapture(path + "/until/captured", who, orders.Until.Captured);
        }

        void checkWall(const std::string& path, std::string_view who, const std::optional<MCMapCell>& wall)
        {
            if (wall.has_value() && checkCell(path, who, *wall) &&
                _map.wallAtCell(wall->Col, wall->Row) == OVERLAY_NONE)
            {
                note(path, std::format("{}: there is no wall at {}", who, cellText(*wall)));
            }
        }

        /// <summary>Notes a building that can't be a target: a mine, which nothing sees.</summary>
        void checkTarget(std::string_view path, std::string_view who, std::string_view name)
        {
            const MCOptionalRef<const MCMissionBuilding> building = _mission.FindBuilding(name);
            const EditorObject* object = building.has_value() ? _names.findBuilding(building->get()) : nullptr;

            if (object != nullptr && MCIsPassedOverOnMap(objectFrame(object->id).fitId))
            {
                note(path, std::format("{}: a \"{}\" can't be a target", who, objectTypeName(object->id)));
            }
        }

        /// <summary>
        /// Notes a target to capture that the game can't: a turret, a gate, a rock; and of the units, any but a vehicle,
        /// which alone a script lets be captured (setCaptureable, MCAblEffects).
        /// </summary>
        void checkCapture(std::string_view path, std::string_view who, std::string_view name)
        {
            const MCOptionalRef<const MCMissionBuilding> building = _mission.FindBuilding(name);
            const EditorObject* object = building.has_value() ? _names.findBuilding(building->get()) : nullptr;

            if (object != nullptr && !objectLibrary->isCapturable(object->id))
            {
                note(path, std::format("{}: a \"{}\" can't be captured", who, objectTypeName(object->id)));
            }

            const MCOptionalRef<const MCMissionUnitSource> unit = _mission.FindUnit(name);
            const std::optional<UnitType> type = unit.has_value() ? _names.findType(unit->get().Type) : std::nullopt;

            if (type.has_value() && (type->type->objectClass != OBJECT_CLASS_VEHICLE || type->type->isInfantry))
            {
                note(path, std::format("{}: a \"{}\" can't be captured", who, type->name()));
            }
        }

        void checkObjectives()
        {
            for (size_t team = 0; team < _mission.Objectives.size(); team++)
            {
                const std::string start = _mission.Kind == MCMissionKind::Match
                                              ? std::format("objectives/{}", MCMissionWords::Teams[team])
                                              : "objectives";

                for (size_t i = 0; i < _mission.Objectives[team].size(); i++)
                {
                    const MCMissionObjective& objective = _mission.Objectives[team][i];
                    const std::string path = std::format("{}/{}", start, i + 1);
                    const std::string_view word = MCMissionWords::Objectives[static_cast<size_t>(objective.Do)];

                    if (objective.At.has_value())
                    {
                        checkCell(path + "/at", word, *objective.At);
                    }

                    for (size_t target = 0; target < objective.Targets.size(); target++)
                    {
                        const std::string at = std::format("{}/targets/{}", path, target);
                        checkTarget(at, word, objective.Targets[target]);

                        if (objective.Do == MCObjectiveKind::CaptureBuildings ||
                            objective.Do == MCObjectiveKind::HoldBuildings)
                        {
                            checkCapture(at, word, objective.Targets[target]);
                        }
                    }

                    if (!objective.Type.empty())
                    {
                        checkObjectiveType(path + "/type", word, objective);
                    }
                }
            }
        }

        /// <summary>Notes a type of unit there isn't. The game counts a mech's variants as one.</summary>
        void checkObjectiveType(std::string_view path, std::string_view word, const MCMissionObjective& objective)
        {
            const std::vector<std::string> names = unitTypeNames();

            if (std::ranges::none_of(names, [&](const std::string& name) { return isSameWord(name, objective.Type); }))
            {
                const std::optional<UnitType> variant = _names.findType(objective.Type);
                note(path, std::format("{}: there is no \"{}\"{}", word, objective.Type,
                                       variant.has_value()
                                           ? std::format(" here: every variant counts, so \"{}\"", variant->type->name)
                                           : meantOf(objective.Type, names)));
            }
        }

        EditorMap& _map;
        const MCMissionReading& _reading;
        const MCMissionSource& _mission;
        MapNames _names;
        std::vector<MCTextMistake> _mistakes;
        std::map<std::pair<int32_t, int32_t>, std::string> _taken;
        std::map<const EditorObject*, std::string> _found;
        /// <summary>The name of the control each building has.</summary>
        std::map<const EditorObject*, std::string> _controlOf;
    };

    /// <summary>Makes the orders of units of a map from a text's, which name what they are about.</summary>
    class OrdersMaker
    {
    public:
        /// <summary>For orders about what has a name on <paramref name="map"/> now.</summary>
        static OrdersMaker ofNamed(EditorMap& map)
        {
            OrdersMaker maker(map);

            for (const std::list<EditorObject*>* objects : {&map.objects, &map.movers})
            {
                for (EditorObject* object : *objects)
                {
                    if (!object->name.empty())
                    {
                        maker._named.emplace(object->name, object);
                    }
                }
            }

            return maker;
        }

        std::unique_ptr<UnitBrain> brainOf(const MCMissionOrders& orders) const
        {
            std::unique_ptr<UnitBrain> brain(createBrain(static_cast<int32_t>(orders.Do)));
            brain->rounds = orders.Rounds;
            brain->until.seconds = orders.Until.Seconds;
            brain->until.hit = orders.Until.Hit;
            brain->until.enemyWithin = orders.Until.EnemyWithin;
            brain->until.damagedTo = orders.Until.DamagedTo;
            aimAt(brain->until.destroyed, orders.Until.Destroyed);
            aimAt(brain->until.captured, orders.Until.Captured);

            if (orders.Until.WallDestroyed.has_value())
            {
                aimAtWall(brain->until.destroyed, *orders.Until.WallDestroyed);
            }

            brain->engageRadius.value = orders.Engage;
            brain->tactic.value = orders.Tactic;
            brain->chase = orders.Chase;
            brain->anyEnemy = orders.AnyEnemy;
            brain->leastValue = orders.LeastValue;
            brain->run.value = orders.Run;

            if (BoolParameter* moveAndFire = brain->moveAndFireValue(); moveAndFire != nullptr)
            {
                moveAndFire->value = orders.MoveAndFire;
            }

            if (NumberParameter* delay = brain->delayValue(); delay != nullptr)
            {
                delay->value = orders.Delay;
            }

            if (PathParameter* path = brain->path(); path != nullptr)
            {
                for (const MCMapCell& cell : orders.Path)
                {
                    putAt(_map, path->points.emplace_back(), cell);
                }
            }

            if (TargetParameter* target = brain->target(); target != nullptr)
            {
                if (orders.Wall.has_value())
                {
                    aimAtWall(*target, *orders.Wall);
                }
                else
                {
                    aimAt(*target, orders.Target);
                }
            }

            if (orders.Do == MCUnitOrder::Escort)
            {
                static_cast<EscortBrain&>(*brain).direction.value = orders.Direction;
            }

            return brain;
        }

        void aimAtWall(TargetParameter& target, const MCMapCell& wall) const
        {
            const auto middle = [](int32_t cell)
            { return cell / MAP_CELLS_PER_TILE * MAP_CELLS_PER_TILE + MIDDLE_CELL; };
            target.cellCol = middle(wall.Col);
            target.cellRow = middle(wall.Row);
            target.objectId = static_cast<int32_t>(
                WALL_TARGET_ID | static_cast<uint32_t>(_map.wallAtCell(target.cellCol, target.cellRow)));
        }

        void aimAt(TargetParameter& target, const std::string& name) const
        {
            if (const EditorObject* object = named(name); object != nullptr)
            {
                target.cellCol = object->cellCol;
                target.cellRow = object->cellRow;
                target.objectId = static_cast<int32_t>(object->id);
                target.structure = !isMoverClass(objectIdClass(object->id));
            }
        }

    protected:
        explicit OrdersMaker(EditorMap& map) : _map(map) {}

        EditorObject* named(const std::string& name) const
        {
            const auto found = _named.find(name);
            return found != _named.end() ? found->second : nullptr;
        }

        EditorMap& _map;
        std::map<std::string, EditorObject*> _named;
    };

    /// <summary>Puts a mission without mistakes on a map: <see cref="putMission"/>.</summary>
    class MissionPlacer : private OrdersMaker
    {
    public:
        MissionPlacer(EditorMap& map, const MCMissionSource& mission) : OrdersMaker(map), _mission(mission) {}

        void put()
        {
            takeOff();
            putSettings();
            putBuildings(MapNames(_map));
            putDropZones();
            putUnits(MapNames(_map));

            for (size_t team = 0; team < _mission.Objectives.size(); team++)
            {
                std::ranges::for_each(_mission.Objectives[team], [&](const MCMissionObjective& objective)
                                      { putObjective(objective, sideOfTeam(team)); });
            }

            std::ranges::for_each(_mission.Markers, [this](const MCMapCell& at) { putMarker(at); });
            _map.events = _mission.Events;
            keepAuthorsNames();
        }

    private:
        /// <summary>
        /// Marks the buildings a save would leave out, named as the editor names one and with nothing about them: the text
        /// has them because its author named them.
        /// </summary>
        void keepAuthorsNames()
        {
            std::vector<EditorObject*> made;
            std::ranges::copy_if(_map.objects, std::back_inserter(made), [](const EditorObject* object)
                                 { return !object->name.empty() && isMadeName(*object); });

            if (made.empty())
            {
                return;
            }

            const MCMissionSource saved = missionOf(_map);

            for (EditorObject* const object : made)
            {
                object->isNamedByAuthor = !saved.FindBuilding(object->name).has_value();
            }
        }

        /// <summary>Takes the map's own mission off it, its Extraction Markers too: the text has all there are.</summary>
        void takeOff()
        {
            const auto takeAll = [this](const std::list<EditorObject*>& list, auto&& goes)
            {
                std::vector<EditorObject*> gone;
                std::ranges::copy_if(list, std::back_inserter(gone), goes);
                std::ranges::for_each(gone, [this](EditorObject* object) { _map.removeAnyObject(*object, false); });
            };

            const auto all = [](const EditorObject*) { return true; };

            while (!_map.objectives.empty())
            {
                _map.removeObjective(_map.objectives.front());
            }

            std::ranges::for_each(_map.controlLinks, [](const ControlLink* link) { delete link; });
            _map.controlLinks.clear();
            takeAll(_map.movers, all);
            takeAll(_map.dropZones, all);
            takeAll(_map.objects, [](const EditorObject* object) { return isAreaFlag(object->id); });

            for (EditorObject* object : _map.objects)
            {
                object->side = MCMapSide::Neutral;
                object->name.clear();
                object->isNamedByAuthor = false;
            }
        }

        static void putTeam(MissionSettings& settings, const MCMissionTeam& team, int32_t timeLimit)
        {
            settings.resourcePoints = team.ResourcePoints;
            settings.playerForceLimit = team.DropWeight;
            settings.artillerySmall = team.SmallArtillery;
            settings.artilleryLarge = team.LargeArtillery;
            settings.artillerySensor = team.SensorProbes;
            settings.artilleryCamera = team.CameraDrones;
            settings.timeLimit = timeLimit;
        }

        static void putBriefing(MissionText& text, const MCMissionBriefing& briefing, std::string_view title)
        {
            text.title = boxTextOf(briefing.Title.value_or(std::string(title)));
            text.dispatch = boxTextOf(briefing.Objectives);
            text.fireSupport = boxTextOf(briefing.Description);
            text.tacticalNotice = boxTextOf(briefing.TacticalWarnings);
            text.closing = boxTextOf(briefing.TacticalNotices);
        }

        void putSettings()
        {
            _map.timeOfDay = static_cast<MissionTimeOfDay>(_mission.TimeOfDay);
            _map.weather = _mission.Weather;
            _map.musicTrack = _mission.MusicTrack;
            putBriefing(_map.missionText, _mission.Teams[0].Briefing, _mission.Title);

            if (_mission.Kind == MCMissionKind::Match)
            {
                auto& map = static_cast<MultiMap&>(_map);
                map.description = boxTextOf(_mission.Description);
                putTeam(map.teams[0], _mission.Teams[0], _mission.TimeLimit);
                putTeam(map.teams[1], _mission.Teams[1], _mission.TimeLimit);
                putBriefing(map.clanText, _mission.Teams[1].Briefing, _mission.Title);
                map.thirdSide = {.Name = MCWindows1252::BytesOf(_mission.ThirdSide).value_or(_mission.ThirdSide),
                                 .Ally = _mission.ThirdSideFights > 0 ? std::optional(_mission.ThirdSideFights - 1)
                                                                      : std::nullopt};
                map.matchOptions = _mission.MatchOptions;
                return;
            }

            auto& map = static_cast<SingleMap&>(_map);
            MissionSettings settings;
            putTeam(settings, _mission.Teams[0], _mission.TimeLimit);
            settings.noUller = _mission.TechnologyBase == 0;
            map.setSettings(settings);
            map.force = _mission.Force;
            map.shop = _mission.Shop;
            map.trainCars = _mission.TrainCars;
        }

        /// <summary>Gives the buildings their names, sides and links: what a control controls has its side.</summary>
        void putBuildings(const MapNames& names)
        {
            for (const MCMissionBuilding& building : _mission.Buildings)
            {
                if (EditorObject* object = names.findBuilding(building); object != nullptr)
                {
                    object->name = building.Name;
                    object->side = building.Side.value_or(MCMapSide::Neutral);
                    object->salvage = building.Salvage;
                    object->isLeftAlone = building.IsLeftAlone;
                    object->label = building.Label;
                    object->animation = building.Animation;
                    _named[building.Name] = object;
                }
            }

            for (const MCMissionBuilding& building : _mission.Buildings)
            {
                const EditorObject* control = named(building.Name);

                if (control == nullptr || building.Controls.empty())
                {
                    continue;
                }

                std::vector<EditorObject*> controlled;

                for (const std::string& name : building.Controls)
                {
                    if (EditorObject* const one = named(name); one != nullptr)
                    {
                        controlled.push_back(one);
                    }
                }

                linkBuildings(_map, *control, controlled);
            }
        }

        void putDropZones()
        {
            for (size_t team = 0; team < _mission.DropZones.size(); team++)
            {
                const uint32_t shape = team == 0 ? 0 : 1;

                for (const auto& [at, formation] : _mission.DropZones[team])
                {
                    auto zone = std::make_unique<StaticObject>(shape << 16 | OBJECT_CLASS_DROPZONE << 1, at.Col, at.Row,
                                                               sideOfTeam(team));
                    zone->form(formation);

                    if (_map.addObject(zone.get()))
                    {
                        static_cast<void>(zone.release());
                    }
                }
            }
        }

        /// <summary>Places every unit, then gives them their orders, which may be about another.</summary>
        void putUnits(const MapNames& names)
        {
            for (const MCMissionUnitSource& source : _mission.Units)
            {
                const std::optional<UnitType> type = names.findType(source.Type);

                if (!type.has_value())
                {
                    continue;
                }

                std::unique_ptr<MoverObject> unit = type->make(source.At, source.Facing, source.Side);
                unit->name = source.Name;
                unit->entryTime = source.Entry;
                unit->joinsPlayer = source.JoinsPlayer;
                unit->rank = source.Pilot.value_or(unit->rank);
                unit->paintScheme = source.Color.value_or(unit->paintScheme);
                unit->equipment = source.Equipment;
                unit->repairsAt = source.RepairsAt;
                unit->focusFire = source.FocusFire;
                unit->script = MCWindows1252::BytesOf(source.Script).value_or(source.Script);
                unit->unitFile = MCWindows1252::BytesOf(source.UnitFile).value_or(source.UnitFile);
                unit->pilotFile = MCWindows1252::BytesOf(source.PilotFile).value_or(source.PilotFile);
                unit->body = source.Body;

                if (source.Group > 0 && source.PlaceInGroup > 0)
                {
                    unit->keptPlace = {.Group = source.Group - 1, .Role = source.PlaceInGroup - 1};
                }

                unit->setShift(source.Shift);

                if (_map.addMover(unit.get()))
                {
                    _named[source.Name] = unit.release();
                }
            }

            for (const MCMissionUnitSource& source : _mission.Units)
            {
                if (EditorObject* unit = named(source.Name); unit != nullptr)
                {
                    auto& mover = static_cast<MoverObject&>(*unit);
                    delete mover.brain;
                    mover.brain = brainOf(source.Orders).release();

                    for (const MCMissionOrders& next : source.Then)
                    {
                        mover.brain->then.push_back(brainOf(next));
                    }
                }
            }
        }

        void putMarker(const MCMapCell& at) { _map.addAreaFlag(at.Col, at.Row); }

        void putObjective(const MCMissionObjective& source, int32_t side)
        {
            auto objective = std::make_unique<Objective>(static_cast<int32_t>(source.Do));
            objective->side = side;
            objective->primary = source.Primary;
            objective->hasMarker = source.Marker;
            objective->afterLastAction = source.AfterPrevious ? 1 : 0;
            objective->count = source.Number;
            objective->unitType = boxTextOf(source.Type);
            objective->force = source.Force;
            objective->withdrawnCount = source.WithdrawnCount;
            objective->isByScript = source.IsByScript;
            objective->timeLimit = source.TimeLimit;
            objective->reward = source.Reward;
            objective->endsWithPrimaries = source.EndsWithPrimaries;

            if (!source.Description.empty())
            {
                objective->name = boxTextOf(source.Description);
            }

            for (size_t i = 0; i < source.Targets.size() && i < std::size(objective->parameters); i++)
            {
                aimAt(static_cast<TargetParameter&>(*objective->parameters[i]), source.Targets[i]);
            }

            if (source.Do == MCObjectiveKind::MoveToArea && source.At.has_value())
            {
                auto& area = static_cast<AreaParameter&>(*objective->parameters[0]);
                putAt(_map, area, *source.At);
                area.radius = source.Radius;
                area.who = source.Who;
                area.clearOfEnemies = source.ClearOfEnemies;
                putMarker(*source.At);
            }

            _map.addObjective(objective.release());
        }

        const MCMissionSource& _mission;
    };
}

void linkBuildings(EditorMap& map, const EditorObject& control, const std::vector<EditorObject*>& controlled)
{
    auto link = std::make_unique<ControlLink>(control);

    for (EditorObject* const one : controlled)
    {
        link->addLinked(*one);
        // The last of two controls' stands, as when the mission is opened.
        one->side = givesItsSide(control) ? control.side : one->side;
    }

    if (map.addControlLink(link.get()))
    {
        static_cast<void>(link.release());
    }
}

MCMissionSource missionOf(EditorMap& map)
{
    return MissionOfMap(map).read();
}

NumberedObjectives numberedObjectives(EditorMap& map)
{
    return MissionOfMap(map).numberedObjectives();
}

void renumberObjectives(EditorMap& map, const NumberedObjectives& before)
{
    const NumberedObjectives now = numberedObjectives(map);
    const bool isMatch = map.isMatchMap();

    const auto renumber = [&](int32_t& number, std::optional<int32_t> team)
    {
        // A match's without its team is about none, and so is one past the last: the events' checks say so.
        const auto list = static_cast<size_t>(isMatch ? team.value_or(-1) : 0);

        if (list >= now.size() || number == 0 || number > static_cast<int32_t>(before[list].size()))
        {
            return;
        }

        // One that is gone has its own number, less than 0 so that it's no other's.
        const int32_t identity = number > 0 ? before[list][static_cast<size_t>(number) - 1] : -number;
        const auto place = std::ranges::find(now[list], identity);
        number = place != now[list].end() ? static_cast<int32_t>(place - now[list].begin()) + 1 : -identity;
    };

    const auto renumberIn = [&renumber](const auto& self, std::vector<MCEventCondition>& conditions) -> void
    {
        for (MCEventCondition& condition : conditions)
        {
            if (condition.Ask == MCEventAsk::Objective)
            {
                renumber(condition.Number, condition.Team);
            }

            self(self, condition.Among);
        }
    };

    for (MCMissionEvent& event : map.events)
    {
        renumberIn(renumberIn, event.When);
        renumberIn(renumberIn, event.OnlyIf);

        for (MCEventAction& action : event.Do)
        {
            if (action.Act == MCEventAct::Objective || action.Act == MCEventAct::Marker)
            {
                renumber(action.Number, action.Team);
            }
        }
    }
}

std::vector<MCTextMistake> mistakesOnMap(EditorMap& map, const MCMissionReading& reading)
{
    return MissionOnMapChecks(map, reading).run();
}

std::vector<MCTextMistake> givenOrdersMistakesOnMap(EditorMap& map, const MCMissionReading& reading)
{
    return MissionOnMapChecks(map, reading).runOrdersOfEvents();
}

std::vector<MCScriptOrder> scriptOrdersOf(EditorMap& map, const std::vector<MCMissionOrders>& orders)
{
    // Every event's action asks, and most give none: the names of a whole map aren't gathered for those.
    if (orders.empty())
    {
        return {};
    }

    const OrdersMaker maker = OrdersMaker::ofNamed(map);
    std::vector<MCScriptOrder> script;
    std::ranges::transform(orders, std::back_inserter(script),
                           [&](const MCMissionOrders& order) { return maker.brainOf(order)->scriptOrder(map); });
    return script;
}

std::expected<UnitProfiles, std::string> unitProfilesNamed(std::string_view type)
{
    const std::vector<UnitType> types = unitTypes();
    const std::optional<UnitType> found = typeNamed(types, type);

    if (!found.has_value())
    {
        return std::unexpected(std::format("there is no \"{}\"{}", type, meantTypeOf(types, type)));
    }

    if (found->type->isInfantry)
    {
        return std::unexpected(std::format("the player can't have an {}", type));
    }

    return found->profiles();
}

std::vector<NamedUnitType> namedUnitTypes()
{
    std::vector<NamedUnitType> named;

    for (const UnitType& type : unitTypes())
    {
        if (!type.type->isInfantry)
        {
            named.push_back({.name = type.name(), .profiles = type.profiles()});
        }
    }

    return named;
}

EditorObject* buildingOn(EditorMap& map, const MCMapCell& cell)
{
    EditorObject* object = map.objectCoveringCell(cell.Col, cell.Row);
    const bool isBuilding = object != nullptr && objectIdClass(object->id) != OBJECT_CLASS_DROPZONE &&
                            !isAreaFlag(object->id) && !MCIsPassedOverOnMap(objectFrame(object->id).fitId);
    return isBuilding ? object : nullptr;
}

std::string nameBuilding(EditorMap& map, EditorObject& building, const std::vector<std::string>& others)
{
    const std::string type = typeNameOf(building);
    const auto isTaken = [&map, &others](const std::string& name)
    {
        return std::ranges::contains(others, name) || std::ranges::contains(map.objects, name, &EditorObject::name) ||
               std::ranges::contains(map.movers, name, &EditorObject::name);
    };

    for (int32_t number = 1; building.name.empty(); number++)
    {
        if (std::string name = std::format("{} {}", type, number); !isTaken(name))
        {
            building.name = std::move(name);
        }
    }

    return building.name;
}

std::string unitTypeNameOf(const MoverObject& unit, std::optional<int32_t> variant)
{
    UnitType type = typeOf(unit);

    if (type.variant.has_value() && variant.has_value())
    {
        type.variant = within(*variant, 0, static_cast<int32_t>(VARIANTS.size()) - 1);
    }

    return type.name();
}

std::string unitProfileOf(const MoverObject& unit)
{
    return typeOf(unit).profile();
}

void putMission(EditorMap& map, const MCMissionSource& mission)
{
    MissionPlacer(map, mission).put();
}

bool putKeptMission(EditorMap& map, const std::string& text)
{
    std::expected<MCJsonNode, MCTextMistake> root = MCJsonText::Read(text);

    if (!root.has_value() || !root->Value.is_object())
    {
        return false;
    }

    root->Value.erase(MCMissionFields::EventsKey);

    if (!MCReadUnfinishedMission(MCJsonText::Written(root->Value)).Mistakes.empty())
    {
        return false;
    }

    // With its events here: a building can have a side only because one of them takes it.
    const MCMissionReading reading = MCReadUnfinishedMission(text);

    if (!MissionOnMapChecks(map, reading).runBesidesEvents().empty())
    {
        return false;
    }

    putMission(map, reading.Mission);
    return true;
}
