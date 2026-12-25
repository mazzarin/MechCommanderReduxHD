#include "stdafx.h"
#include "MissionEvents.h"
#include "EditorMap.h"
#include "MissionFile.h"
#include "MoverObject.h"
#include "ObjectLibrary.h"
#include "TileLibrary.h"

#include "mission/MCMissionEventFields.h"
#include "platform/MCWindows1252.h"

#include <algorithm>
#include <format>

namespace
{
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

    /// <summary>Makes a mission's events the script's: its names and cells become the numbers they have in the game.</summary>
    class EventNumbers
    {
    public:
        EventNumbers(EditorMap& map, const MCMissionSource& mission)
            : _map(map), _mission(mission), _isMatch(mission.Kind == MCMissionKind::Match)
        {
        }

        MCScriptEvent event(const MCMissionEvent& source)
        {
            MCScriptEvent event{.Name = lettersOf(source.Name), .Again = source.Again};
            const auto ask = [this](const MCEventCondition& one) { return condition(one); };
            std::ranges::transform(source.When, std::back_inserter(event.When), ask);
            std::ranges::transform(source.OnlyIf, std::back_inserter(event.OnlyIf), ask);
            std::ranges::transform(source.Do, std::back_inserter(event.Do),
                                   [this](const MCEventAction& one) { return action(one); });
            return event;
        }

        std::vector<MCScriptObjective> objectives() const
        {
            std::vector<MCScriptObjective> all;

            for (size_t team = 0; team < _mission.Objectives.size(); team++)
            {
                for (const MCMissionObjective& objective : _mission.Objectives[team])
                {
                    all.push_back({.Team = static_cast<int32_t>(team), .IsPrimary = objective.Primary});
                }
            }

            return all;
        }

    private:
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

            if (object == nullptr)
            {
                return 0;
            }

            int32_t block = 0;
            int32_t vertex = 0;
            int32_t number = 0;
            _map.structureIndex(*object, &block, &vertex, &number);
            return MCStructurePartId(block, vertex, number);
        }

        std::vector<int32_t> partsOf(const std::vector<MCEventThing>& things) const
        {
            std::vector<int32_t> parts;
            std::ranges::transform(things, std::back_inserter(parts),
                                   [this](const MCEventThing& thing) { return partOf(thing); });
            return parts;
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
            return at.has_value() ? placeAt(*at) : MCScriptPlace{};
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

        /// <summary>The side a building is captured by.</summary>
        int32_t capturerOf(const std::optional<int32_t>& force) const
        {
            if (!force.has_value())
            {
                return MCAnySide;
            }

            if (*force == MCEventForce::Third)
            {
                return _isMatch ? THIRD_SIDE : FIRST_SIDE;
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
                            .Side = capturerOf(source.Force),
                            .Within = source.Within,
                            .Number = source.Number,
                            .IsDone = source.IsDone};
            std::ranges::transform(source.Among, std::back_inserter(ask.Among),
                                   [this](const MCEventCondition& one) { return condition(one); });

            switch (source.Ask)
            {
                case MCEventAsk::Near:
                {
                    ask.At = placeOf(source.Things);
                    ask.Who = unitsOf(source);
                    break;
                }
                case MCEventAsk::UnitsLeft:
                    ask.Who = unitsOf(source);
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
                            .IsOn = source.IsFirst,
                            .Side = scriptSideOf(source.Side),
                            .Gate = source.Gate,
                            .Within = source.Within};

            switch (source.Act)
            {
                case MCEventAct::Wake:
                case MCEventAct::BringIn:
                    act.Parts = unitsNamed(source.Units);
                    break;
                case MCEventAct::Voice:
                    act.Number = MCEventWords::VoiceNumbers[static_cast<size_t>(source.Number)];
                    break;
                case MCEventAct::Marker:
                {
                    act.At = source.At.has_value() ? placeAt(*source.At) : MCScriptPlace{};
                    act.Number = objectiveOf(source.Number, source.Team.value_or(0));
                    break;
                }
                case MCEventAct::Objective:
                    act.Number = objectiveOf(source.Number, source.Team.value_or(0));
                    break;
                case MCEventAct::Reveal:
                case MCEventAct::Strike:
                    act.At = placeOf(source.Things);
                    break;
                default:
                    break;
            }

            return act;
        }

        EditorMap& _map;
        const MCMissionSource& _mission;
        bool _isMatch = false;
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
        /// <summary>What a thing's cell must have on it.</summary>
        enum class Needs
        {
            Wall,
            Nothing,
            Gate,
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
                    if (isOnMap(at, *cell) && needs == Needs::Wall &&
                        _map.wallAtCell(cell->Col, cell->Row) == OVERLAY_NONE)
                    {
                        note(at, std::format("there is no wall or bridge at [{}, {}]", cell->Col, cell->Row));
                    }
                }
                else if (needs == Needs::Gate)
                {
                    gate(at, things[i].Name);
                }
            }
        }

        void gate(std::string_view path, const std::string& name)
        {
            const MCOptionalRef<const MCMissionBuilding> building = _reading.Mission.FindBuilding(name);
            const EditorObject* object =
                building.has_value() && _map.isCellInGrid(building->get().At.Col, building->get().At.Row)
                    ? _map.objectCoveringCell(building->get().At.Col, building->get().At.Row)
                    : nullptr;

            if (object != nullptr && objectIdClass(object->id) != OBJECT_CLASS_GATE)
            {
                note(path, std::format("{} is a \"{}\", not a gate", name, objectTypeName(object->id)));
            }
        }

        void conditions(std::string_view path, std::string_view key, const std::vector<MCEventCondition>& asks)
        {
            for (size_t i = 0; i < asks.size(); i++)
            {
                const MCEventCondition& ask = asks[i];
                const std::string at = std::format("{}/{}/{}", path, key, i + 1);
                const std::string_view word = MCEventWords::Asks[static_cast<size_t>(ask.Ask)];
                things(at, word, ask.Things, ask.Ask == MCEventAsk::Near ? Needs::Nothing : Needs::Wall);
                conditions(at, word, ask.Among);
            }
        }

        void action(const std::string& path, const MCEventAction& act)
        {
            const bool isPlace = act.Act == MCEventAct::Reveal || act.Act == MCEventAct::Strike;
            things(path, MCEventWords::Acts[static_cast<size_t>(act.Act)], act.Things,
                   isPlace                       ? Needs::Nothing
                   : act.Act == MCEventAct::Gate ? Needs::Gate
                                                 : Needs::Wall);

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

    MCMissionReading reading;
    reading.Mission = missionOf(map);
    MCCheckEvents(reading);
    std::vector<std::string> sentences;

    for (const std::vector<MCTextMistake>& mistakes : {reading.Mistakes, eventMistakesOnMap(map, reading)})
    {
        std::ranges::transform(mistakes, std::back_inserter(sentences), [](const MCTextMistake& mistake)
                               { return MCWindows1252::BytesOf(mistake.What).value_or(mistake.What) + "."; });
    }

    return sentences;
}

std::vector<MCTextMistake> eventMistakesOnMap(EditorMap& map, const MCMissionReading& reading)
{
    return EventOnMapChecks(map, reading).run();
}

std::optional<MCEventsScript> eventsScriptOf(EditorMap& map)
{
    if (map.events.empty())
    {
        return std::nullopt;
    }

    const MCMissionSource mission = missionOf(map);
    EventNumbers numbers(map, mission);
    std::vector<MCScriptEvent> events;
    std::ranges::transform(mission.Events, std::back_inserter(events),
                           [&numbers](const MCMissionEvent& event) { return numbers.event(event); });
    return MCEventsScript(std::move(events), numbers.objectives(), mission.Kind == MCMissionKind::Match);
}
