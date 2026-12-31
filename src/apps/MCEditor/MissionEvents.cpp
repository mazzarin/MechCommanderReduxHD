#include "stdafx.h"
#include "MissionEvents.h"
#include "ControlLink.h"
#include "EditorMap.h"
#include "EventFindings.h"
#include "MissionFile.h"
#include "MissionStock.h"
#include "MissionScriptText.h"
#include "MoverObject.h"
#include "ObjectLibrary.h"
#include "OwnScript.h"
#include "TileLibrary.h"
#include "UnitBrain.h"
#include "WaysOut.h"

#include "mission/MCKeptNames.h"
#include "mission/MCMissionEventFields.h"
#include "mission/MCUnitEquipment.h"
#include "platform/MCWindows1252.h"

#include <algorithm>
#include <format>
#include <iterator>
#include <memory>
#include <set>
#include <string>
#include <utility>

namespace
{
    /// <summary>How many of the map's units, which a script counts places in, are a meter.</summary>
    constexpr int32_t UNITS_PER_METER = 5;

    // An event's sides as the scripts number them: 1 the Inner Sphere's (team 1, and the player and their allies), -1 the
    // Clans' (team 2, the enemy), 3 a match's third side, 0 no one's.
    constexpr int32_t FIRST_SIDE = 1;
    constexpr int32_t SECOND_SIDE = -1;
    constexpr int32_t THIRD_SIDE = 3;
    constexpr int32_t NO_SIDE = 0;

    int32_t scriptSideOf(int32_t side)
    {
        switch (side)
        {
            case MCMapSide::Team1:
                return FIRST_SIDE;
            case MCMapSide::Team2:
                return SECOND_SIDE;
            case MCMapSide::Third:
                return THIRD_SIDE;
            default:
                return NO_SIDE;
        }
    }

    /// <summary>What a check says, as a sentence in the letters Windows' boxes have.</summary>
    std::string sentenceOf(const std::string& what)
    {
        return MCWindows1252::BytesOf(what).value_or(what) + ".";
    }

    /// <summary>The number of a train's engine, by which the game knows the train too.</summary>
    int32_t engineOf(int32_t train)
    {
        return MCTrainPartId(train - 1, 0);
    }

    /// <summary>Makes a mission's events the script's: its names and cells become the numbers they have in the game.</summary>
    class EventNumbers
    {
    public:
        /// <summary>The numbers for a script that has <paramref name="taken"/> as names already.</summary>
        EventNumbers(EditorMap& map, const MCMissionSource& mission, const std::vector<std::string>& taken = {})
            : _map(map), _mission(mission), _isMatch(mission.Kind == MCMissionKind::Match), _kept(mission.Events, taken)
        {
        }

        MCScriptEvent event(const MCMissionEvent& source)
        {
            MCScriptEvent event{.Name = lettersOf(source.Name), .Again = source.Again, .Always = source.Always};
            const auto ask = [this](const MCEventCondition& one) { return condition(one); };
            std::ranges::transform(source.When, std::back_inserter(event.When), ask);
            std::ranges::transform(source.OnlyIf, std::back_inserter(event.OnlyIf), ask);
            std::ranges::transform(source.Do, std::back_inserter(event.Do),
                                   [this](const MCEventAction& one) { return action(one); });
            return event;
        }

        /// <summary>
        /// The part numbers of what the units' orders, their own and those an event gives them, wait to see captured; 0 for
        /// each that waits for nothing.
        /// </summary>
        std::vector<int32_t> awaitedByOrders() const
        {
            std::vector<int32_t> parts;

            for (const MCMissionEvent& event : _mission.Events)
            {
                for (const MCEventAction& act : event.Do)
                {
                    std::ranges::transform(scriptOrdersOf(_map, act.Orders), std::back_inserter(parts),
                                           &MCScriptOrder::UntilCaptured);
                }
            }

            for (const EditorObject* object : _map.movers)
            {
                const UnitBrain& first = *static_cast<const MoverObject&>(*object).brain;
                parts.push_back(targetPart(_map, first.until.captured));
                std::ranges::transform(first.then, std::back_inserter(parts),
                                       [this](const std::unique_ptr<UnitBrain>& order)
                                       { return targetPart(_map, order->until.captured); });
            }

            return parts;
        }

        /// <summary>
        /// The part numbers of what the events and the units' orders wait to see captured, of what an event gives salvage, and
        /// of what one refuses (partsToCapture): that may be captured until then.
        /// </summary>
        std::vector<int32_t> toCapture() const
        {
            std::vector<int32_t> parts = awaitedByOrders();
            const std::vector<int32_t> later = allowedLater();

            for (const MCMissionEvent& event : _mission.Events)
            {
                addAwaited(event.When, parts);
                addAwaited(event.OnlyIf, parts);

                for (const MCEventAction& act : event.Do)
                {
                    // Parts that nobody can capture are no salvage.
                    if (act.Act == MCEventAct::Capture || act.Act == MCEventAct::Salvage)
                    {
                        std::ranges::copy(prizesOf(act.Things), std::back_inserter(parts));
                    }
                }
            }

            std::erase_if(parts, [&later](int32_t part) { return std::ranges::contains(later, part); });
            return eachOnce(std::move(parts));
        }

        /// <summary>The part numbers of what an event allows to be captured (partsAllowedLater).</summary>
        std::vector<int32_t> allowedLater() const
        {
            std::vector<int32_t> parts;

            for (const MCMissionEvent& event : _mission.Events)
            {
                for (const MCEventAction& act : event.Do)
                {
                    if (act.Act == MCEventAct::Capture && act.IsFirst)
                    {
                        std::ranges::copy(prizesOf(act.Things), std::back_inserter(parts));
                    }
                }
            }

            return eachOnce(std::move(parts));
        }

        /// <summary>The sides that no row of the mission has (sidesOfTaken).</summary>
        std::vector<std::pair<int32_t, int32_t>> sides() const
        {
            std::vector<std::pair<int32_t, int32_t>> sides;

            for (const MCMissionBuilding& building : _mission.Buildings)
            {
                const EditorObject* object = _map.objectCoveringCell(building.At.Col, building.At.Row);

                if (building.Side.has_value() && object != nullptr && !isMissionStructure(objectIdClass(object->id)) &&
                    !_map.isPlantInUse(*object) && !_mission.IsToCapture(building.Name))
                {
                    sides.emplace_back(partOf({.Name = building.Name, .Cell = std::nullopt}),
                                       scriptSideOf(*building.Side));
                }
            }

            return sides;
        }

        std::vector<MCScriptObjective> objectives() const
        {
            std::vector<MCScriptObjective> all;

            for (size_t team = 0; team < _mission.Objectives.size(); team++)
            {
                for (const MCMissionObjective& objective : _mission.Objectives[team])
                {
                    MCScriptObjective& made =
                        all.emplace_back(MCScriptObjective{.Team = static_cast<int32_t>(team),
                                                           .IsPrimary = objective.Primary,
                                                           .AfterPrevious = objective.AfterPrevious});

                    if (objective.Do == MCObjectiveKind::CaptureBuildings ||
                        objective.Do == MCObjectiveKind::HoldBuildings)
                    {
                        std::ranges::transform(objective.Targets, std::back_inserter(made.Captures),
                                               [this](const std::string& name)
                                               { return partOf({.Name = name, .Cell = std::nullopt}); });
                    }
                }
            }

            return all;
        }

    private:
        /// <summary><paramref name="parts"/> in order, without what isn't there.</summary>
        static std::vector<int32_t> eachOnce(std::vector<int32_t> parts)
        {
            std::ranges::sort(parts);
            const auto again = std::ranges::unique(parts);
            parts.erase(again.begin(), again.end());
            std::erase(parts, 0);
            return parts;
        }

        /// <summary>A text in the letters the game's fonts and scripts have.</summary>
        static std::string lettersOf(const std::string& text) { return MCWindows1252::BytesOf(text).value_or(text); }

        std::optional<MCMapCell> cellOf(const MCEventThing& thing) const
        {
            if (thing.Cell.has_value())
            {
                return thing.Cell;
            }

            const MCOptionalRef<const MCMissionBuilding> building = _mission.FindBuilding(thing.Name);
            return building.has_value() ? std::optional(building->get().At) : std::nullopt;
        }

        /// <summary>The part number of a building, or of a wall or bridge; 0 for one that isn't there.</summary>
        int32_t partOf(const MCEventThing& thing) const
        {
            const std::optional<MCMapCell> at = cellOf(thing);

            if (!at.has_value())
            {
                return 0;
            }

            if (thing.Cell.has_value())
            {
                return _map.wallAtCell(at->Col, at->Row) != OVERLAY_NONE ? _map.wallPartId(at->Col, at->Row) : 0;
            }

            const EditorObject* object = _map.objectCoveringCell(at->Col, at->Row);
            return object != nullptr ? _map.objectPartId(*object) : 0;
        }

        bool isGate(const MCEventThing& thing) const
        {
            const std::optional<MCMapCell> at = cellOf(thing);
            const EditorObject* object =
                !thing.Cell.has_value() && at.has_value() ? _map.objectCoveringCell(at->Col, at->Row) : nullptr;
            return object != nullptr && objectIdClass(object->id) == OBJECT_CLASS_GATE;
        }

        std::vector<int32_t> partsOf(const std::vector<MCEventThing>& things) const
        {
            std::vector<int32_t> parts;
            std::ranges::transform(things, std::back_inserter(parts),
                                   [this](const MCEventThing& thing) { return partOf(thing); });
            return parts;
        }

        /// <summary>The part numbers of what may be captured or holds parts: buildings, and vehicles by their names.</summary>
        std::vector<int32_t> prizesOf(const std::vector<MCEventThing>& things) const
        {
            std::vector<int32_t> parts;
            std::ranges::transform(things, std::back_inserter(parts),
                                   [this](const MCEventThing& thing)
                                   {
                                       const int32_t unit = unitAt({thing});
                                       return unit != 0 ? unit : partOf(thing);
                                   });
            return parts;
        }

        /// <summary>The game's numbers of the parts that a building or a vehicle holds.</summary>
        static std::vector<MCScriptSalvage> salvageOf(const std::vector<MCNamedCount>& parts)
        {
            std::vector<MCScriptSalvage> salvage;
            MissionStock stock;

            for (const MCNamedCount& part : parts)
            {
                // (The text's checks take only a part there is.)
                if (const std::expected<uint8_t, std::string> id = MCPartNamed(stock.parts(), part.Name);
                    id.has_value())
                {
                    salvage.push_back({.Part = *id, .Count = part.Count});
                }
            }

            return salvage;
        }

        /// <summary>
        /// Adds what the control buildings among <paramref name="things"/> control to <paramref name="parts"/>, theirs: a
        /// linked building has the side of its control (ControlLink::givesSide).
        /// </summary>
        void addControlled(const std::vector<MCEventThing>& things, std::vector<int32_t>& parts) const
        {
            for (const MCEventThing& thing : things)
            {
                const std::optional<MCMapCell> at = cellOf(thing);
                const EditorObject* control = at.has_value() ? _map.objectCoveringCell(at->Col, at->Row) : nullptr;
                const ControlLink* link = control != nullptr && ControlLink::givesSide(objectIdClass(control->id))
                                              ? _map.controlLinkFor(*control)
                                              : nullptr;

                if (link == nullptr)
                {
                    continue;
                }

                for (const LinkedStructure& linked : link->linked)
                {
                    const EditorObject* object = _map.objectCoveringCell(linked.cellCol, linked.cellRow);

                    if (object != nullptr && !std::ranges::contains(parts, _map.objectPartId(*object)))
                    {
                        parts.push_back(_map.objectPartId(*object));
                    }
                }
            }
        }

        MCScriptPlace placeAt(const MCMapCell& cell) const
        {
            MCScriptPlace place;
            _map.cellToWorld(cell.Col, cell.Row, &place.X, &place.Y);
            return place;
        }

        MCScriptPlace placeOf(const std::vector<MCEventThing>& things) const
        {
            const std::optional<MCMapCell> at = things.empty() ? std::nullopt : cellOf(things.front());

            if (!at.has_value())
            {
                return {};
            }

            MCScriptPlace place = placeAt(*at);
            place.X += things.front().ShiftX;
            place.Y += things.front().ShiftY;
            return place;
        }

        /// <summary>
        /// The part number of the unit whose place <paramref name="things"/> is, where it stands then; 0 for another place.
        /// </summary>
        int32_t unitAt(const std::vector<MCEventThing>& things) const
        {
            return things.empty() || things.front().Cell.has_value() ||
                           _mission.FindBuilding(things.front().Name).has_value()
                       ? 0
                       : unitNumbered(things.front().Name);
        }

        /// <summary>The part number of the unit <paramref name="name"/>; 0 for one that isn't there.</summary>
        int32_t unitNumbered(const std::string& name) const
        {
            const std::vector<int32_t> parts = unitsNamed({name});
            return parts.empty() ? 0 : parts.front();
        }

        /// <summary>The part numbers of the units <paramref name="wanted"/> says yes to; 0 for one in no force group.</summary>
        template <typename Wanted> std::vector<int32_t> unitParts(Wanted&& wanted) const
        {
            std::vector<int32_t> parts;

            for (const EditorObject* object : _map.movers)
            {
                if (const auto& unit = static_cast<const MoverObject&>(*object); wanted(unit))
                {
                    parts.push_back((std::max)(_map.unitPartId(unit, unit.side), 0));
                }
            }

            return parts;
        }

        std::vector<int32_t> unitsNamed(const std::vector<std::string>& names) const
        {
            return unitParts([&names](const MoverObject& unit) { return std::ranges::contains(names, unit.name); });
        }

        MCScriptUnits unitsOf(const MCEventCondition& source) const
        {
            if (!source.Force.has_value())
            {
                return {.Parts = unitsNamed(source.Units)};
            }

            switch (*source.Force)
            {
                case MCEventForce::First:
                    return {.Force = MCScriptForces::Player};
                case MCEventForce::Second:
                    return {.Force = MCScriptForces::Clan};
                default:
                    // The scripts have no name for a match's third side.
                    return _isMatch ? MCScriptUnits{.Parts = unitParts([](const MoverObject& unit)
                                                                       { return unit.side == MCMapSide::Third; })}
                                    : MCScriptUnits{.Force = MCScriptForces::Allied};
            }
        }

        void addAwaited(const std::vector<MCEventCondition>& asks, std::vector<int32_t>& parts) const
        {
            for (const MCEventCondition& ask : asks)
            {
                if (ask.Ask == MCEventAsk::Captured)
                {
                    std::ranges::copy(partsOf(ask.Things), std::back_inserter(parts));
                }

                if (ask.Ask == MCEventAsk::UnitsLost && ask.Loss == MCUnitLoss::Captured)
                {
                    std::ranges::copy(unitsNamed(ask.Units), std::back_inserter(parts));
                }

                addAwaited(ask.Among, parts);
            }
        }

        /// <summary>The side a building is captured by.</summary>
        int32_t capturerOf(const std::optional<int32_t>& force) const
        {
            if (!force.has_value())
            {
                return MCAnySide;
            }

            if (*force == MCEventForce::Third)
            {
                return _isMatch ? THIRD_SIDE : MCAlliedCaptors;
            }

            return *force == MCEventForce::First ? FIRST_SIDE : SECOND_SIDE;
        }

        /// <summary>An objective's place among the script's: team 1's first, from 0.</summary>
        int32_t objectiveOf(int32_t number, int32_t team) const
        {
            const size_t before = _isMatch && team > 0 ? _mission.Objectives[0].size() : 0;
            return static_cast<int32_t>(before) + number - 1;
        }

        int32_t eventNamed(const std::string& name) const
        {
            const auto found = std::ranges::find(_mission.Events, name, &MCMissionEvent::Name);
            return static_cast<int32_t>(found - _mission.Events.begin());
        }

        MCScriptAsk condition(const MCEventCondition& source)
        {
            MCScriptAsk ask{.Ask = source.Ask,
                            .Seconds = source.Seconds,
                            .Parts = partsOf(source.Things),
                            .IsGate = !source.Things.empty() && isGate(source.Things.front()),
                            .Side = capturerOf(source.Force),
                            .Within = source.Within,
                            .Number = source.Number,
                            .Compare = source.Compare,
                            .Loss = source.Loss,
                            .IsAwake = source.IsAwake,
                            .IsAnyState = source.IsAnyState,
                            .IsDone = source.IsDone};
            std::ranges::transform(source.Among, std::back_inserter(ask.Among),
                                   [this](const MCEventCondition& one) { return condition(one); });

            switch (source.Ask)
            {
                case MCEventAsk::Near:
                {
                    ask.At = placeOf(source.Things);
                    ask.Beside = unitAt(source.Things);
                    ask.IsTrain = source.Train > 0;
                    ask.Who = ask.IsTrain ? MCScriptUnits{.Parts = {engineOf(source.Train)}} : unitsOf(source);
                    break;
                }
                case MCEventAsk::Destroyed:
                {
                    if (source.Train > 0)
                    {
                        std::ranges::transform(source.Cars, std::back_inserter(ask.Parts), [&source](int32_t car)
                                               { return MCTrainPartId(source.Train - 1, car - 1); });
                    }

                    break;
                }
                case MCEventAsk::UnitsLeft:
                case MCEventAsk::UnitsLost:
                case MCEventAsk::Fighting:
                    ask.Who = unitsOf(source);
                    break;
                case MCEventAsk::Switch:
                    ask.Variable = _kept.Of(MCEventAct::Switch, source.Event);
                    break;
                case MCEventAsk::Counter:
                    ask.Variable = _kept.Of(MCEventAct::Counter, source.Event);
                    break;
                case MCEventAsk::Timer:
                    ask.Variable = _kept.Of(MCEventAct::Timer, source.Event);
                    break;
                case MCEventAsk::Objective:
                    ask.Number = objectiveOf(source.Number, source.Team);
                    break;
                case MCEventAsk::After:
                    ask.Number = eventNamed(source.Event);
                    break;
                default:
                    break;
            }

            return ask;
        }

        MCScriptAct action(const MCEventAction& source)
        {
            MCScriptAct act{.Act = source.Act,
                            .Seconds = source.Seconds,
                            .Parts = partsOf(source.Things),
                            .Text = lettersOf(source.Line),
                            .Team = source.Team.value_or(MCEveryTeam),
                            .Number = source.Number,
                            .Spoken = source.Spoken,
                            .Music = source.Music,
                            .Change = source.Change,
                            .Ending = source.Ending,
                            .Support = source.Support,
                            .IsOn = source.IsFirst,
                            .IsSilent = source.IsSilent,
                            .OnSensors = source.OnSensors,
                            .Side = scriptSideOf(source.Side),
                            .Gate = source.Gate,
                            .Within = source.Within};

            switch (source.Act)
            {
                case MCEventAct::Wake:
                case MCEventAct::BringIn:
                    act.Parts = unitsNamed(source.Units);
                    break;
                case MCEventAct::Side:
                    addControlled(source.Things, act.Parts);
                    break;
                case MCEventAct::Voice:
                    act.Number = MCEventWords::VoiceNumbers[static_cast<size_t>(source.Number)];
                    break;
                case MCEventAct::Marker:
                {
                    act.At = source.At.has_value() ? placeAt(*source.At) : MCScriptPlace{};
                    act.Beside = source.Train > 0       ? engineOf(source.Train)
                                 : source.Named.empty() ? 0
                                                        : unitNumbered(source.Named);
                    act.Number = objectiveOf(source.Number, source.Team.value_or(0));
                    break;
                }
                case MCEventAct::Objective:
                    act.Number = objectiveOf(source.Number, source.Team.value_or(0));
                    break;
                case MCEventAct::Strike:
                {
                    act.At = placeOf(source.Things);
                    act.Number = source.Number * UNITS_PER_METER;
                    break;
                }
                case MCEventAct::Reveal:
                case MCEventAct::Earthquake:
                    act.At = placeOf(source.Things);
                    break;
                case MCEventAct::Capture:
                    act.Parts = prizesOf(source.Things);
                    break;
                case MCEventAct::Salvage:
                {
                    act.Parts = prizesOf(source.Things);
                    act.Salvage = salvageOf(source.Parts);
                    break;
                }
                case MCEventAct::TrainSpeed:
                    // Any car's number is its train's to the game, and the first is one that every train has.
                    act.Parts = {engineOf(source.Train)};
                    break;
                case MCEventAct::Switch:
                case MCEventAct::Counter:
                case MCEventAct::Timer:
                    act.Variable = _kept.Of(source.Act, source.Named);
                    break;
                case MCEventAct::Animation:
                    act.Variable = source.Named.empty() ? "" : _kept.Of(MCEventAct::Counter, source.Named);
                    break;
                case MCEventAct::Orders:
                {
                    act.Parts = scriptNumbersOf(source.Units);
                    act.Number = ++_given;
                    break;
                }
                default:
                    break;
            }

            return act;
        }

        /// <summary>The units' numbers among the mission's pilots, which their own script knows them by.</summary>
        std::vector<int32_t> scriptNumbersOf(const std::vector<std::string>& names) const
        {
            std::vector<int32_t> numbers;

            for (size_t i = 0; i < _map.unitsAsWritten.size(); i++)
            {
                if (std::ranges::contains(names, _map.unitsAsWritten[i]->name))
                {
                    numbers.push_back(static_cast<int32_t>(i) + 1);
                }
            }

            return numbers;
        }

        EditorMap& _map;
        const MCMissionSource& _mission;
        bool _isMatch = false;
        MCKeptNames _kept;
        /// <summary>How many lists of orders the events so far give.</summary>
        int32_t _given = 0;
    };

    /// <summary>What a mission's events say that isn't so on a map.</summary>
    class EventOnMapChecks
    {
    public:
        EventOnMapChecks(EditorMap& map, const MCMissionReading& reading) : _map(map), _reading(reading) {}

        std::vector<MCTextMistake> run()
        {
            for (const MCMissionEvent& event : _reading.Mission.Events)
            {
                _event = event.Name;
                const std::string path = std::format("{}/{}", MCMissionFields::EventsKey, event.Name);
                conditions(path, MCMissionFields::WhenKey, event.When);
                conditions(path, MCMissionFields::OnlyIfKey, event.OnlyIf);

                for (size_t i = 0; i < event.Do.size(); i++)
                {
                    action(std::format("{}/{}/{}", path, MCMissionFields::DoKey, i + 1), event.Do[i]);
                }
            }

            return std::move(_mistakes);
        }

    private:
        /// <summary>What a thing's cell must have on it: for Thing, a wall or bridge, or something the game has there.</summary>
        enum class Needs
        {
            Thing,
            Nothing,
            Gate,
            Bay,
            Capturable,
        };

        void note(std::string_view path, std::string_view what)
        {
            _mistakes.push_back({.At = _reading.PlaceOf(path), .What = std::format("{}: {}", _event, what)});
        }

        bool isOnMap(std::string_view path, const MCMapCell& at)
        {
            if (_map.isCellInGrid(at.Col, at.Row))
            {
                return true;
            }

            note(path, std::format("[{}, {}] is off the map", at.Col, at.Row));
            return false;
        }

        void things(std::string_view path, std::string_view key, const std::vector<MCEventThing>& things, Needs needs)
        {
            for (size_t i = 0; i < things.size(); i++)
            {
                const std::string at = std::format("{}/{}/{}", path, key, i);

                if (const std::optional<MCMapCell>& cell = things[i].Cell; cell.has_value())
                {
                    if (isOnMap(at, *cell) && needs == Needs::Thing &&
                        _map.wallAtCell(cell->Col, cell->Row) == OVERLAY_NONE)
                    {
                        note(at, std::format("there is no wall or bridge at [{}, {}]", cell->Col, cell->Row));
                    }
                }
                else if (needs == Needs::Gate)
                {
                    gate(at, things[i].Name);
                }
                else if (needs == Needs::Bay)
                {
                    bay(at, things[i].Name);
                }
                else if (needs == Needs::Capturable)
                {
                    capturable(at, things[i].Name);
                }
                else if (needs == Needs::Thing)
                {
                    target(at, things[i].Name);
                }
            }
        }

        /// <summary>
        /// Notes what <paramref name="things"/> have twice, which would count twice: a name, or a wall or bridge by two cells
        /// of its tile.
        /// </summary>
        void twice(std::string_view path, std::string_view key, const std::vector<MCEventThing>& things)
        {
            for (size_t i = 1; i < things.size(); i++)
            {
                const auto isSame = [this, &thing = things[i]](const MCEventThing& other)
                {
                    return thing == other || (thing.Cell.has_value() && other.Cell.has_value() && isWall(*thing.Cell) &&
                                              tileOf(*thing.Cell) == tileOf(*other.Cell));
                };

                const auto last = things.begin() + static_cast<std::ptrdiff_t>(i);

                if (const auto first = std::find_if(things.begin(), last, isSame); first != last)
                {
                    note(std::format("{}/{}/{}", path, key, i),
                         things[i].Cell.has_value()
                             ? std::format("[{}, {}] and [{}, {}] are the same wall or bridge", first->Cell->Col,
                                           first->Cell->Row, things[i].Cell->Col, things[i].Cell->Row)
                             : std::format("{} is named twice", things[i].Name));
                }
            }
        }

        bool isWall(const MCMapCell& at) const
        {
            return _map.isCellInGrid(at.Col, at.Row) && _map.wallAtCell(at.Col, at.Row) != OVERLAY_NONE;
        }

        /// <summary>
        /// The tile a cell is on, which has one wall or bridge at most. Its number would tell two apart as well, but takes a
        /// look at every object of the map (EditorMap::wallPartId).
        /// </summary>
        static MCMapCell tileOf(const MCMapCell& at)
        {
            return {.Col = at.Col / MAP_CELLS_PER_TILE, .Row = at.Row / MAP_CELLS_PER_TILE};
        }

        /// <summary>What stands where the building <paramref name="name"/> is; null for nothing.</summary>
        const EditorObject* standingAs(const std::string& name) const
        {
            const MCOptionalRef<const MCMissionBuilding> building = _reading.Mission.FindBuilding(name);
            return building.has_value() && _map.isCellInGrid(building->get().At.Col, building->get().At.Row)
                       ? _map.objectCoveringCell(building->get().At.Col, building->get().At.Row)
                       : nullptr;
        }

        void bay(std::string_view path, const std::string& name)
        {
            const EditorObject* object = standingAs(name);

            if (object != nullptr && !objectLibrary->isBay(object->id))
            {
                note(path, std::format("{} is a \"{}\", not a repair bay", name, objectTypeName(object->id)));
            }
        }

        void gate(std::string_view path, const std::string& name)
        {
            const EditorObject* object = standingAs(name);

            if (object != nullptr && objectIdClass(object->id) != OBJECT_CLASS_GATE)
            {
                note(path, std::format("{} is a \"{}\", not a gate", name, objectTypeName(object->id)));
            }
        }

        /// <summary>Notes a mine, which the game has no object for.</summary>
        void target(std::string_view path, const std::string& name)
        {
            const EditorObject* object = standingAs(name);

            if (object != nullptr && MCIsPassedOverOnMap(objectFrame(object->id).fitId))
            {
                note(path, std::format("{}: a \"{}\" can't be a target", name, objectTypeName(object->id)));
            }
        }

        void capturable(std::string_view path, const std::string& name)
        {
            const EditorObject* object = standingAs(name);

            if (object != nullptr && !objectLibrary->isCapturable(object->id))
            {
                note(path, std::format("{}: a \"{}\" can't be captured", name, objectTypeName(object->id)));
            }

            const auto unit = std::ranges::find_if(_map.movers, [&name](const EditorObject* mover)
                                                   { return static_cast<const MoverObject&>(*mover).name == name; });

            if (object == nullptr && unit != _map.movers.end() &&
                (objectIdClass((*unit)->id) != OBJECT_CLASS_VEHICLE || objectLibrary->isInfantry((*unit)->id)))
            {
                note(path, std::format("{}: only a vehicle can be captured, of the units", name));
            }
        }

        void conditions(std::string_view path, std::string_view key, const std::vector<MCEventCondition>& asks)
        {
            for (size_t i = 0; i < asks.size(); i++)
            {
                const MCEventCondition& ask = asks[i];
                const std::string at = std::format("{}/{}/{}", path, key, i + 1);
                const std::string_view word = MCEventWords::Asks[static_cast<size_t>(ask.Ask)];
                things(at, word, ask.Things,
                       ask.Ask == MCEventAsk::Near       ? Needs::Nothing
                       : ask.Ask == MCEventAsk::Captured ? Needs::Capturable
                       : ask.Ask == MCEventAsk::Gate     ? Needs::Gate
                                                         : Needs::Thing);

                if (ask.Ask == MCEventAsk::Destroyed)
                {
                    twice(at, word, ask.Things);
                }

                conditions(at, word, ask.Among);
            }
        }

        void action(const std::string& path, const MCEventAction& act)
        {
            const bool isPlace = act.Act == MCEventAct::Reveal || MCIsDisaster(act.Act);
            things(path, MCEventWords::Acts[static_cast<size_t>(act.Act)], act.Things,
                   isPlace                                                            ? Needs::Nothing
                   : act.Act == MCEventAct::Gate                                      ? Needs::Gate
                   : act.Act == MCEventAct::CloseBay                                  ? Needs::Bay
                   : act.Act == MCEventAct::Capture || act.Act == MCEventAct::Salvage ? Needs::Capturable
                                                                                      : Needs::Thing);

            if (act.At.has_value())
            {
                isOnMap(path + "/at", *act.At);
            }
        }

        EditorMap& _map;
        const MCMissionReading& _reading;
        std::string _event;
        std::vector<MCTextMistake> _mistakes;
    };
}

std::vector<std::string> eventMistakes(EditorMap& map)
{
    if (map.events.empty())
    {
        return {};
    }

    const MCMissionSource mission = missionOf(map);
    std::vector<std::string> sentences;

    for (const EventFinding& finding : eventFindings(map, mission))
    {
        if (!finding.isWarning)
        {
            sentences.push_back(sentenceOf(eventFindingText(mission, finding)));
        }
    }

    return sentences;
}

std::vector<std::string> eventWarnings(EditorMap& map)
{
    const MCMissionSource mission = missionOf(map);
    std::vector<std::string> warnings = MCEventWarnings(mission);

    // A place past the map's edge, which no player sees. 1998's scripts show the enemy such, and the player some whose area
    // reaches over the edge.
    for (const MCMissionEvent& event : mission.Events)
    {
        for (const MCEventAction& act : event.Do)
        {
            const bool isShown = act.Act == MCEventAct::Reveal;

            if ((!isShown && !MCIsDisaster(act.Act)) ||
                (isShown && !map.isMatchMap() && act.Team == MCEventForce::Second))
            {
                continue;
            }

            for (const MCEventThing& thing : act.Things)
            {
                if (thing.Cell.has_value() &&
                    isPastEdge(map, thing.Cell->Col, thing.Cell->Row, isShown ? act.Within : 0))
                {
                    warnings.push_back(std::format("{}: {} at [{}, {}] is past the map's edge, where no player sees it",
                                                   MCMissionFields::Quoted(event.Name),
                                                   MCEventWords::Acts[static_cast<size_t>(act.Act)], thing.Cell->Col,
                                                   thing.Cell->Row));
                }
            }
        }
    }

    std::ranges::transform(warnings, warnings.begin(), sentenceOf);
    return warnings;
}

std::vector<MCTextMistake> eventMistakesOnMap(EditorMap& map, const MCMissionReading& reading)
{
    std::vector<MCTextMistake> mistakes = EventOnMapChecks(map, reading).run();

    if (std::ranges::any_of(reading.Mission.Events, [](const MCMissionEvent& event)
                            { return std::ranges::contains(event.Do, MCEventAct::Orders, &MCEventAction::Act); }))
    {
        std::ranges::move(givenOrdersMistakesOnMap(map, reading), std::back_inserter(mistakes));
    }

    return mistakes;
}

std::optional<MCEventsScript> eventsScriptOf(EditorMap& map, const std::vector<std::string>& taken)
{
    const MCMissionSource mission = missionOf(map);
    EventNumbers numbers(map, mission, taken);
    const bool isMatch = mission.Kind == MCMissionKind::Match;
    std::vector<int32_t> awaited = numbers.awaitedByOrders();

    // Without events, a match's script still tells what was captured for the orders that wait for it: the next host's
    // game goes by that.
    if (map.events.empty() && (!isMatch || std::ranges::all_of(awaited, [](int32_t part) { return part == 0; })))
    {
        return std::nullopt;
    }

    std::vector<MCScriptEvent> events;
    std::ranges::transform(mission.Events, std::back_inserter(events),
                           [&numbers](const MCMissionEvent& event) { return numbers.event(event); });
    return MCEventsScript(std::move(events), numbers.objectives(), awaited, isMatch);
}

std::vector<MCScriptGivenOrders> ordersGivenTo(EditorMap& map, const MoverObject& unit)
{
    std::vector<MCScriptGivenOrders> given;
    int32_t number = 0;

    // Numbered as EventNumbers::action does.
    for (const MCMissionEvent& event : map.events)
    {
        for (const MCEventAction& act : event.Do)
        {
            if (act.Act != MCEventAct::Orders)
            {
                continue;
            }

            number++;

            if (!unit.name.empty() && std::ranges::contains(act.Units, unit.name))
            {
                given.push_back({.Number = number, .Again = event.Again, .Orders = scriptOrdersOf(map, act.Orders)});
            }
        }
    }

    return given;
}

std::vector<int32_t> partsToCapture(EditorMap& map)
{
    const MCMissionSource mission = missionOf(map);
    return EventNumbers(map, mission).toCapture();
}

std::set<std::string> namesUnitsKnow(const EditorMap& map)
{
    std::set<std::string> names;

    // A match map's units have no script of 1998's to know them by.
    if (map.isMatchMap())
    {
        return names;
    }

    for (const auto* const list : {&map.objects, &map.movers})
    {
        for (const EditorObject* const object : *list)
        {
            if (MCIsNameForScripts(object->name))
            {
                names.insert(lowerOf(object->name));
            }
        }
    }

    // The scripts are read only for a map that has any.
    if (!names.empty())
    {
        const std::set<std::string> used = namesUnitScriptsUse(map);
        std::erase_if(names, [&used](const std::string& name) { return !used.contains(name); });
    }

    return names;
}

std::vector<std::pair<std::string, int32_t>> namesForUnits(EditorMap& map, const std::set<std::string>& known)
{
    std::vector<std::pair<std::string, int32_t>> named;

    for (const EditorObject* const object : map.objects)
    {
        if (known.contains(lowerOf(object->name)))
        {
            named.emplace_back(object->name, map.objectPartId(*object));
        }
    }

    for (const EditorObject* const mover : map.movers)
    {
        if (known.contains(lowerOf(mover->name)))
        {
            named.emplace_back(mover->name, map.unitPartId(static_cast<const MoverObject&>(*mover), mover->side));
        }
    }

    return named;
}

std::vector<int32_t> partsAllowedLater(EditorMap& map)
{
    const MCMissionSource mission = missionOf(map);
    return EventNumbers(map, mission).allowedLater();
}

std::set<int32_t> baysClosedByEvents(EditorMap& map)
{
    const auto closes = [](const MCMissionEvent& event)
    { return std::ranges::contains(event.Do, MCEventAct::CloseBay, &MCEventAction::Act); };

    // The mission is written only for a map that has any.
    if (std::ranges::none_of(map.events, closes))
    {
        return {};
    }

    const MCMissionSource mission = missionOf(map);
    EventNumbers numbers(map, mission);
    std::vector<MCScriptEvent> events;
    std::ranges::transform(mission.Events, std::back_inserter(events),
                           [&numbers](const MCMissionEvent& event) { return numbers.event(event); });
    return MCBaysClosedBy(events);
}

std::vector<std::pair<int32_t, int32_t>> sidesOfTaken(EditorMap& map)
{
    const MCMissionSource mission = missionOf(map);
    return EventNumbers(map, mission).sides();
}
