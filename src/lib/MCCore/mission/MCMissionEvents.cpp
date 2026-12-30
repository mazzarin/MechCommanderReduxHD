#include "mission/MCMissionEvents.h"

#include "mission/MCMissionEventFields.h"

#include <algorithm>
#include <array>
#include <format>
#include <functional>
#include <optional>
#include <set>
#include <utility>

using namespace MCMissionFields;

namespace
{
    void AddBuildings(const std::vector<MCEventThing>& things, std::vector<std::string>& names)
    {
        for (const MCEventThing& thing : things)
        {
            if (!thing.Name.empty() && !std::ranges::contains(names, thing.Name))
            {
                names.push_back(thing.Name);
            }
        }
    }

    void AddBuildings(const std::vector<MCEventCondition>& asks, std::vector<std::string>& names)
    {
        for (const MCEventCondition& ask : asks)
        {
            AddBuildings(ask.Things, names);
            AddBuildings(ask.Among, names);
        }
    }

    void AddNames(const std::vector<std::string>& some, std::vector<std::string>& names)
    {
        std::ranges::copy_if(some, std::back_inserter(names),
                             [&names](const std::string& name) { return !std::ranges::contains(names, name); });
    }

    void AddUnits(const std::vector<MCEventCondition>& asks, std::vector<std::string>& names)
    {
        for (const MCEventCondition& ask : asks)
        {
            AddNames(ask.Units, names);
            AddUnits(ask.Among, names);
        }
    }

    /// <summary>The buildings that <paramref name="asks"/> wait to see captured.</summary>
    void AddCaptured(const std::vector<MCEventCondition>& asks, std::vector<std::string>& names)
    {
        for (const MCEventCondition& ask : asks)
        {
            if (ask.Ask == MCEventAsk::Captured)
            {
                AddBuildings(ask.Things, names);
            }

            AddCaptured(ask.Among, names);
        }
    }

    /// <summary>What <paramref name="orders"/> are about and wait for: buildings, and units, which are no building's name.</summary>
    void AddTargets(const MCMissionOrders& orders, std::vector<std::string>& names)
    {
        AddBuildings({{.Name = orders.Target, .Cell = std::nullopt},
                      {.Name = orders.Until.Destroyed, .Cell = std::nullopt},
                      {.Name = orders.Until.Captured, .Cell = std::nullopt}},
                     names);
    }

    /// <summary>The checks of a mission's events: what they name is there, and can be what they say.</summary>
    class MCEventChecks : private MCOrderChecks
    {
    public:
        using MCOrderChecks::MCOrderChecks;

        void Run()
        {
            if (_mission.Events.size() > MCEventLimit::Events)
            {
                Note(EventsKey, std::format("a mission holds {} events, and this has {}", MCEventLimit::Events,
                                            _mission.Events.size()));
            }

            size_t before = _reading.Mistakes.size();

            for (const MCMissionEvent& event : _mission.Events)
            {
                _event = event.Name;
                const std::string path = std::format("{}/{}", EventsKey, event.Name);

                for (size_t i = 0; i < event.When.size(); i++)
                {
                    Condition(std::format("{}/{}/{}", path, WhenKey, i + 1), event.When[i], IsWhen::Yes);
                }

                for (size_t i = 0; i < event.OnlyIf.size(); i++)
                {
                    Condition(std::format("{}/{}/{}", path, OnlyIfKey, i + 1), event.OnlyIf[i], IsWhen::No);
                }

                for (size_t i = 0; i < event.Do.size(); i++)
                {
                    Action(std::format("{}/{}/{}", path, DoKey, i + 1), event.Do[i]);
                }

                for (; before < _reading.Mistakes.size(); before++)
                {
                    std::string& what = _reading.Mistakes[before].What;
                    what = std::format("{}: {}", event.Name, what);
                }
            }
        }

    private:
        enum class IsWhen
        {
            Yes,
            No,
        };

        /// <summary>Whether a wall's or bridge's cell may stand for a building.</summary>
        enum class Cells
        {
            May,
            Never,
        };

        void Buildings(std::string_view path, std::string_view key, const std::vector<MCEventThing>& things,
                       Cells cells)
        {
            for (size_t i = 0; i < things.size(); i++)
            {
                const std::string at = std::format("{}/{}/{}", path, key, i);

                if (!things[i].Cell.has_value())
                {
                    Building(at, things[i].Name);
                }
                else if (cells == Cells::Never)
                {
                    Note(at, std::format("{} needs a building's name", Quoted(key)));
                }
            }
        }

        /// <summary>Notes a damage that isn't given; one a text gives that can't be is named already.</summary>
        void Percent(std::string_view path, std::string_view key, int32_t percent)
        {
            if (percent == 0 && !_reading.Places.contains(std::format("{}/{}", path, ToKey)))
            {
                Note(path, std::format("{} needs {}, in percent", Quoted(key), Quoted(ToKey)));
            }
        }

        void Units(std::string_view path, std::string_view key, const std::vector<std::string>& names)
        {
            for (size_t i = 0; i < names.size(); i++)
            {
                Unit(std::format("{}/{}/{}", path, key, i), names[i]);
            }
        }

        void Objective(std::string_view path, std::string_view key, int32_t number, std::optional<int32_t> team)
        {
            const bool match = _mission.Kind == MCMissionKind::Match;

            if (match && !team.has_value())
            {
                Note(path, std::format("an objective needs {}, as \"team 1\"", Quoted(OfKey)));
                return;
            }

            const auto place = static_cast<size_t>(match ? *team : 0);

            if (number < 1)
            {
                // One a text gives that can't be is named already.
                if (!_reading.Places.contains(std::format("{}/{}", path, key)))
                {
                    Note(path, "its objective is gone");
                }
            }
            else if (number > static_cast<int32_t>(_mission.Objectives[place].size()))
            {
                Note(path, match ? std::format("{} has no objective {}", MCMissionWords::Teams[place], number)
                                 : std::format("there's no objective {}", number));
            }
        }

        void Condition(const std::string& path, const MCEventCondition& ask, IsWhen isWhen)
        {
            const std::string_view key = MCEventWords::Asks[static_cast<size_t>(ask.Ask)];

            switch (ask.Ask)
            {
                case MCEventAsk::Time:
                case MCEventAsk::TimeLeft:
                {
                    if (ask.Ask == MCEventAsk::TimeLeft && _mission.TimeLimit == 0)
                    {
                        Note(path, std::format("{} needs the mission's \"time limit\"", Quoted(key)));
                    }

                    break;
                }
                case MCEventAsk::Captured:
                    Buildings(path, key, ask.Things, Cells::Never);
                    break;
                case MCEventAsk::Destroyed:
                {
                    Buildings(path, key, ask.Things, Cells::May);

                    if (ask.Number > static_cast<int32_t>(ask.Things.size()))
                    {
                        Note(path, std::format("{} of {} can't be destroyed", ask.Number, ask.Things.size()));
                    }

                    break;
                }
                case MCEventAsk::Damaged:
                {
                    Buildings(path, key, ask.Things, Cells::May);
                    Percent(path, key, ask.Number);
                    break;
                }
                case MCEventAsk::Near:
                {
                    Buildings(path, key, ask.Things, Cells::May);
                    Units(path, WhoKey, ask.Units);
                    break;
                }
                case MCEventAsk::UnitsLeft:
                    Units(path, key, ask.Units);
                    break;
                case MCEventAsk::Fighting:
                {
                    Units(path, key, ask.Units);

                    if (ask.Number > static_cast<int32_t>(ask.Units.size()))
                    {
                        Note(path, std::format("{} of {} units can't fight", ask.Number, ask.Units.size()));
                    }

                    break;
                }
                case MCEventAsk::After:
                {
                    if (ask.Event == _event)
                    {
                        Note(path, "an event can't come after itself");
                    }
                    else
                    {
                        Known(std::format("{}/{}", path, key), ask.Event, _mission.Events, "event");
                    }

                    break;
                }
                case MCEventAsk::Objective:
                    Objective(path, key, ask.Number, ask.Team);
                    break;
                case MCEventAsk::Chance:
                {
                    // Asked over and over, it would come true in a moment.
                    if (isWhen == IsWhen::Yes)
                    {
                        Note(path, std::format("{} goes in {}", Quoted(key), Quoted(OnlyIfKey)));
                    }

                    break;
                }
                case MCEventAsk::AnyOf:
                case MCEventAsk::Not:
                {
                    for (size_t i = 0; i < ask.Among.size(); i++)
                    {
                        Condition(std::format("{}/{}/{}", path, key, i + 1), ask.Among[i], isWhen);
                    }

                    break;
                }
            }
        }

        void Train(const std::string& path, std::string_view key, int32_t number)
        {
            if (_mission.Kind == MCMissionKind::Match)
            {
                Note(path, std::format("{} is for a solo mission: a match has no trains", Quoted(key)));
            }
            else if (!std::ranges::contains(_mission.TrainCars, number, &MCMissionTrainCar::Train))
            {
                Note(path, std::format("there's no train {}", number));
            }
        }

        /// <summary>Notes each of <paramref name="act"/>'s units that isn't out of play as it must be, to come into it.</summary>
        void Entries(const std::string& path, std::string_view key, const MCEventAction& act, int32_t entry,
                     std::string_view word)
        {
            Units(path, key, act.Units);

            for (size_t i = 0; i < act.Units.size(); i++)
            {
                if (const auto unit = _mission.FindUnit(act.Units[i]); unit.has_value() && unit->get().Entry != entry)
                {
                    Note(std::format("{}/{}/{}", path, key, i),
                         std::format("{} needs its unit to say \"comes in at\": {}", Quoted(key), Quoted(word)));
                }
            }
        }

        void Action(const std::string& path, const MCEventAction& act)
        {
            const std::string_view key = MCEventWords::Acts[static_cast<size_t>(act.Act)];

            switch (act.Act)
            {
                case MCEventAct::Say:
                {
                    // The game's script reader takes them as its own, in a text too.
                    constexpr std::array<std::string_view, 3> Taken = {"#", "//", "/*"};

                    if (std::ranges::any_of(Taken, [&act](std::string_view own) { return act.Line.contains(own); }))
                    {
                        Note(std::format("{}/{}", path, key),
                             std::format("{} can't have #, // or /* in it", Quoted(key)));
                    }

                    break;
                }
                case MCEventAct::Wait:
                case MCEventAct::Voice:
                case MCEventAct::Alarm:
                    break;
                case MCEventAct::Wake:
                    Entries(path, key, act, MCUnitEntry::Asleep, MCMissionWords::Asleep);
                    break;
                case MCEventAct::BringIn:
                    Entries(path, key, act, MCUnitEntry::OutOfPlay, MCMissionWords::Never);
                    break;
                case MCEventAct::Damage:
                {
                    Percent(path, key, act.Number);
                    [[fallthrough]];
                }
                case MCEventAct::Destroy:
                case MCEventAct::Reveal:
                case MCEventAct::Strike:
                case MCEventAct::Earthquake:
                    Buildings(path, key, act.Things, Cells::May);
                    break;
                case MCEventAct::Side:
                case MCEventAct::Capture:
                case MCEventAct::Gate:
                    Buildings(path, key, act.Things, Cells::Never);
                    break;
                case MCEventAct::Marker:
                {
                    if (!act.At.has_value())
                    {
                        Note(path, std::format("{} needs \"at\"", Quoted(key)));
                    }

                    [[fallthrough]];
                }
                case MCEventAct::Objective:
                    Objective(path, key, act.Number, act.Team);
                    break;
                case MCEventAct::TrainSpeed:
                    Train(path, key, act.Train);
                    break;
                case MCEventAct::Orders:
                {
                    Units(path, ForKey, act.Units);
                    const std::vector<std::reference_wrapper<const MCMissionOrders>> orders(act.Orders.begin(),
                                                                                            act.Orders.end());
                    std::vector<std::string> paths;

                    for (size_t i = 0; i < orders.size(); i++)
                    {
                        paths.push_back(std::format("{}/{}/{}", path, key, i + 1));
                    }

                    OrderList("", act.Units, orders, paths);
                    CheckTargets(act.Orders, paths);
                    break;
                }
            }
        }

        /// <summary>
        /// Notes the <paramref name="orders"/>, each at its own of <paramref name="paths"/>, that don't say what they are
        /// about: a unit is given them by hand in the mission's text, and would be done with them at once.
        /// </summary>
        void CheckTargets(const std::vector<MCMissionOrders>& orders, const std::vector<std::string>& paths)
        {
            for (size_t i = 0; i < orders.size(); i++)
            {
                const MCMissionOrders& order = orders[i];
                const bool isAboutOne = OrderHasUnit(order.Do) || OrderHasBuilding(order.Do);

                if (isAboutOne && order.Target.empty() && !order.Wall.has_value())
                {
                    Note(paths[i], std::format("{} needs a \"target\"{}",
                                               Quoted(MCMissionWords::Orders[static_cast<size_t>(order.Do)]),
                                               order.Do == MCUnitOrder::DestroyStructure ? " or a \"wall\"" : ""));
                }
            }
        }

        std::string _event;
    };

    /// <summary>Which of a mission's events can happen.</summary>
    class MCEventReach
    {
    public:
        explicit MCEventReach(const MCMissionSource& mission) : _mission(mission), _canHappen(mission.Events.size())
        {
            for (const MCMissionUnitSource& unit : mission.Units)
            {
                if (unit.Entry == MCUnitEntry::OutOfPlay)
                {
                    _absent.insert(unit.Name);
                }
            }

            // None can till its conditions can be so, so events that wait for each other never do.
            for (bool isNew = true; isNew;)
            {
                isNew = false;

                for (size_t i = 0; i < _canHappen.size(); i++)
                {
                    if (!_canHappen[i] && !WhyNever(i).has_value())
                    {
                        _canHappen[i] = true;
                        isNew = true;
                        BringIn(mission.Events[i]);
                    }
                }
            }
        }

        /// <summary>Why the event at <paramref name="place"/> can't happen; none for one that can.</summary>
        std::optional<std::string> WhyNever(size_t place) const
        {
            const MCMissionEvent& event = _mission.Events[place];
            const std::optional<std::string> why = WhyNotAll(event.When);
            return why.has_value() ? why : WhyNotAll(event.OnlyIf);
        }

        /// <summary>
        /// Whether an event that can happen decides the objective <paramref name="number"/> (from 1) of
        /// <paramref name="team"/>.
        /// </summary>
        bool IsDecided(int32_t team, int32_t number) const
        {
            const auto decides = [team, number](const MCEventAction& act)
            { return act.Act == MCEventAct::Objective && act.Number == number && act.Team.value_or(0) == team; };

            for (size_t i = 0; i < _canHappen.size(); i++)
            {
                if (_canHappen[i] && std::ranges::any_of(_mission.Events[i].Do, decides))
                {
                    return true;
                }
            }

            return false;
        }

    private:
        /// <summary>The units <paramref name="event"/>, which can happen, brings in are in play at some time.</summary>
        void BringIn(const MCMissionEvent& event)
        {
            for (const MCEventAction& act : event.Do)
            {
                for (size_t i = 0; act.Act == MCEventAct::BringIn && i < act.Units.size(); i++)
                {
                    _absent.erase(act.Units[i]);
                }
            }
        }

        /// <summary>Whether the unit <paramref name="name"/> is in play at some time.</summary>
        bool ComesIn(const std::string& name) const { return !_absent.contains(name); }

        /// <summary>Why too few of the units <paramref name="ask"/> names are ever in play to be near; none if they may be.</summary>
        std::optional<std::string> WhyNotIn(const MCEventCondition& ask) const
        {
            // Units named before a force was picked instead (the Events box keeps them) aren't asked about.
            if (ask.Force.has_value())
            {
                return std::nullopt;
            }

            const auto missing =
                std::ranges::find_if(ask.Units, [this](const std::string& name) { return !ComesIn(name); });
            const auto there =
                std::ranges::count_if(ask.Units, [this](const std::string& name) { return ComesIn(name); });
            const auto wanted = ask.Number > 0 ? ask.Number : static_cast<int32_t>(ask.Units.size());
            return missing == ask.Units.end() || there >= wanted
                       ? std::nullopt
                       : std::optional(
                             std::format("no event brings in {} (only a script of your own could)", Quoted(*missing)));
        }

        std::optional<std::string> WhyNotAll(const std::vector<MCEventCondition>& asks) const
        {
            for (const MCEventCondition& ask : asks)
            {
                if (std::optional<std::string> why = WhyNot(ask); why.has_value())
                {
                    return why;
                }
            }

            return std::nullopt;
        }

        std::optional<std::string> WhyNot(const MCEventCondition& ask) const
        {
            switch (ask.Ask)
            {
                case MCEventAsk::Time:
                {
                    constexpr int32_t Minute = 60;
                    return _mission.TimeLimit > 0 && ask.Seconds > _mission.TimeLimit
                               ? std::optional(std::format("the mission ends at {}:{:02}", _mission.TimeLimit / Minute,
                                                           _mission.TimeLimit % Minute))
                               : std::nullopt;
                }
                case MCEventAsk::After:
                {
                    const auto found = std::ranges::find(_mission.Events, ask.Event, &MCMissionEvent::Name);
                    return found == _mission.Events.end() || _canHappen[found - _mission.Events.begin()]
                               ? std::nullopt
                               : std::optional(std::format("it waits for {}, which can't", Quoted(ask.Event)));
                }
                case MCEventAsk::AnyOf:
                {
                    std::optional<std::string> why;

                    for (const MCEventCondition& one : ask.Among)
                    {
                        why = WhyNot(one);

                        if (!why.has_value())
                        {
                            break;
                        }
                    }

                    return why;
                }
                case MCEventAsk::Near:
                case MCEventAsk::Fighting:
                    return WhyNotIn(ask);
                default:
                    return std::nullopt;
            }
        }

        const MCMissionSource& _mission;
        std::vector<bool> _canHappen;
        /// <summary>The units that only an event brings in, and that none which can happen does.</summary>
        std::set<std::string> _absent;
    };
}

bool MCEventCondition::operator==(const MCEventCondition& other) const = default;

std::vector<std::string> MCBuildingsOfEvents(const std::vector<MCMissionEvent>& events)
{
    std::vector<std::string> names;

    for (const MCMissionEvent& event : events)
    {
        AddBuildings(event.When, names);
        AddBuildings(event.OnlyIf, names);

        for (const MCEventAction& act : event.Do)
        {
            AddBuildings(act.Things, names);
            std::ranges::for_each(act.Orders, [&names](const MCMissionOrders& orders) { AddTargets(orders, names); });
        }
    }

    return names;
}

std::vector<std::string> MCNamesInEvents(const std::vector<MCMissionEvent>& events)
{
    std::vector<std::string> names = MCBuildingsOfEvents(events);

    for (const MCMissionEvent& event : events)
    {
        AddUnits(event.When, names);
        AddUnits(event.OnlyIf, names);
        std::ranges::for_each(event.Do, [&names](const MCEventAction& act) { AddNames(act.Units, names); });
    }

    return names;
}

std::vector<std::string> MCBuildingsTaken(const std::vector<MCMissionEvent>& events)
{
    std::vector<std::string> names;

    for (const MCMissionEvent& event : events)
    {
        AddCaptured(event.When, names);
        AddCaptured(event.OnlyIf, names);

        for (const MCEventAction& act : event.Do)
        {
            if (act.Act == MCEventAct::Capture || act.Act == MCEventAct::Side)
            {
                AddBuildings(act.Things, names);
            }

            for (const MCMissionOrders& orders : act.Orders)
            {
                AddBuildings({{.Name = orders.Until.Captured, .Cell = std::nullopt}}, names);
            }
        }
    }

    return names;
}

MCOrderedJson MCConditionJson(const MCEventCondition& condition, MCMissionKind kind)
{
    MCFieldWriter writer;
    DescribeCondition(writer, condition, kind);
    return std::move(writer.Object);
}

void MCCheckEvents(MCMissionReading& reading)
{
    MCEventChecks(reading).Run();
}

namespace
{
    /// <summary>
    /// Whether <paramref name="act"/> is to move a train that stands still: the game takes a train's pull from its engine
    /// (MCTrain::RecalcInfo).
    /// </summary>
    bool MovesWithoutEngine(const MCMissionSource& mission, const MCEventAction& act)
    {
        const auto pulls = [&act](const MCMissionTrainCar& car)
        { return car.Train == act.Train && MCIsTrainEngineFile(car.File); };
        return act.Act == MCEventAct::TrainSpeed && act.Number > 0 &&
               std::ranges::contains(mission.TrainCars, act.Train, &MCMissionTrainCar::Train) &&
               std::ranges::none_of(mission.TrainCars, pulls);
    }
}

std::vector<std::string> MCEventWarnings(const MCMissionSource& mission)
{
    std::vector<std::string> warnings;
    const MCEventReach reach(mission);

    for (size_t i = 0; i < mission.Events.size(); i++)
    {
        if (const std::optional<std::string> why = reach.WhyNever(i); why.has_value())
        {
            warnings.push_back(std::format("{} can't happen: {}", Quoted(mission.Events[i].Name), *why));
        }

        for (const MCEventAction& act : mission.Events[i].Do)
        {
            if (MovesWithoutEngine(mission, act))
            {
                warnings.push_back(std::format("{} can't move train {}, which has no engine",
                                               Quoted(mission.Events[i].Name), act.Train));
            }
        }
    }

    for (size_t team = 0; team < mission.Objectives.size(); team++)
    {
        for (size_t i = 0; i < mission.Objectives[team].size(); i++)
        {
            const MCMissionObjective& objective = mission.Objectives[team][i];

            if (const auto number = static_cast<int32_t>(i) + 1; objective.Do == MCObjectiveKind::ByEvents &&
                                                                 !objective.IsByScript &&
                                                                 !reach.IsDecided(static_cast<int32_t>(team), number))
            {
                const std::string whose = mission.Kind == MCMissionKind::Match
                                              ? std::format(" of {}", MCMissionWords::Teams[team])
                                              : std::string();
                warnings.push_back(std::format("No event decides objective {}{}", number, whose));
            }
        }
    }

    return warnings;
}
