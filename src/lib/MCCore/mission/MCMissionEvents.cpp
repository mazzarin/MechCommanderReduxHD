#include "mission/MCMissionEvents.h"

#include "mission/MCKeptNames.h"
#include "mission/MCMissionEventFields.h"

#include <algorithm>
#include <array>
#include <format>
#include <functional>
#include <optional>
#include <set>
#include <span>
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

    /// <summary>The names of the switches, counters or timers that <paramref name="asks"/> ask about.</summary>
    void AddKept(const std::vector<MCEventCondition>& asks, MCEventAct kind, std::vector<std::string>& names)
    {
        const MCEventAsk asked = kind == MCEventAct::Switch    ? MCEventAsk::Switch
                                 : kind == MCEventAct::Counter ? MCEventAsk::Counter
                                                               : MCEventAsk::Timer;

        for (const MCEventCondition& ask : asks)
        {
            if (ask.Ask == asked)
            {
                AddNames({ask.Event}, names);
            }

            AddKept(ask.Among, kind, names);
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
                Always(path, event);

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

        /// <summary>
        /// Notes what an event that happens all the while can't be or do: over in a moment, it would be said, sounded or
        /// called each time the game looks. A strike can be, where a counter, a timer or a switch holds it.
        /// </summary>
        void Always(const std::string& path, const MCMissionEvent& event)
        {
            if (!event.Always)
            {
                Again(path, event);
                return;
            }

            const std::string at = std::format("{}/{}", path, AlwaysKey);
            OnlyForSolo(at, AlwaysKey);

            if (event.Again)
            {
                Note(at, std::format("an event has {} or \"again\", not both", Quoted(AlwaysKey)));
            }

            constexpr std::array<MCEventAct, 7> Once = {MCEventAct::Wait,   MCEventAct::Say,        MCEventAct::Voice,
                                                        MCEventAct::Orders, MCEventAct::Earthquake, MCEventAct::Support,
                                                        MCEventAct::Salvage};

            for (size_t i = 0; i < event.Do.size(); i++)
            {
                const MCEventAction& act = event.Do[i];
                const bool isAsleep = act.Act == MCEventAct::BringIn && act.IsSilent;

                // Put to sleep over and over, a unit would never wake.
                if (isAsleep || std::ranges::contains(Once, act.Act))
                {
                    Note(std::format("{}/{}/{}", path, DoKey, i + 1),
                         std::format("an event with {} can't have {}", Quoted(AlwaysKey),
                                     Quoted(isAsleep ? AsleepKey : MCEventWords::Acts[static_cast<size_t>(act.Act)])));
                }

                if (act.Act == MCEventAct::Strike && !std::ranges::any_of(event.When, IsKept))
                {
                    Note(std::format("{}/{}/{}", path, DoKey, i + 1),
                         std::format("an event with {} needs a counter, a timer or a switch in {} for its {}",
                                     Quoted(AlwaysKey), Quoted(WhenKey),
                                     Quoted(MCEventWords::Acts[static_cast<size_t>(act.Act)])));
                }
            }

            if (AsksChance(event.OnlyIf))
            {
                Note(std::format("{}/{}", path, OnlyIfKey),
                     std::format("an event with {} can't have {}", Quoted(AlwaysKey),
                                 Quoted(MCEventWords::Asks[static_cast<size_t>(MCEventAsk::Chance)])));
            }
        }

        /// <summary>
        /// Notes what an event that happens again can't do: each time, a building holds its parts once more, to no end.
        /// </summary>
        void Again(const std::string& path, const MCMissionEvent& event)
        {
            for (size_t i = 0; event.Again && i < event.Do.size(); i++)
            {
                if (event.Do[i].Act == MCEventAct::Salvage)
                {
                    Note(std::format("{}/{}/{}", path, DoKey, i + 1),
                         std::format("an event with \"again\" can't have {}",
                                     Quoted(MCEventWords::Acts[static_cast<size_t>(MCEventAct::Salvage)])));
                }
            }
        }

        /// <summary>Whether <paramref name="ask"/> is about what the events themselves keep.</summary>
        static bool IsKept(const MCEventCondition& ask)
        {
            return ask.Ask == MCEventAsk::Switch || ask.Ask == MCEventAsk::Counter || ask.Ask == MCEventAsk::Timer;
        }

        static bool AsksChance(const std::vector<MCEventCondition>& asks)
        {
            return std::ranges::any_of(asks, [](const MCEventCondition& ask)
                                       { return ask.Ask == MCEventAsk::Chance || AsksChance(ask.Among); });
        }

        /// <summary>Notes, in a match, what only a solo mission's events have.</summary>
        void OnlyForSolo(std::string_view path, std::string_view key)
        {
            if (_mission.Kind == MCMissionKind::Match)
            {
                Note(path, std::format("{} is for a solo mission", Quoted(key)));
            }
        }

        /// <summary>A place that units are near: a building's, a unit's where it is then, or a cell's.</summary>
        void NearPlace(std::string_view path, std::string_view key, const std::vector<MCEventThing>& things)
        {
            if (things.empty() || things.front().Cell.has_value() ||
                !_mission.FindUnit(things.front().Name).has_value())
            {
                Buildings(path, key, things, Cells::May);
            }
            else
            {
                OnlyForSolo(path, "near a unit");
            }
        }

        /// <summary>
        /// What may be captured or holds parts: buildings, and in a solo mission vehicles too (EventOnMapChecks says that a
        /// unit is one).
        /// </summary>
        void Prizes(std::string_view path, std::string_view key, const std::vector<MCEventThing>& things)
        {
            for (size_t i = 0; i < things.size(); i++)
            {
                if (!things[i].Cell.has_value() && _mission.FindUnit(things[i].Name).has_value() &&
                    !_mission.FindBuilding(things[i].Name).has_value())
                {
                    OnlyForSolo(std::format("{}/{}/{}", path, key, i), "a unit here");
                }
                else
                {
                    Buildings(path, key, {things[i]}, Cells::Never);
                }
            }
        }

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

            if (MCIsForSolo(ask.Ask))
            {
                OnlyForSolo(path, key);
            }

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

                    if (ask.Train > 0)
                    {
                        OnlyForSolo(path, TrainKey);
                        Cars(path, key, ask);
                    }

                    if (const size_t count = ask.Train > 0 ? ask.Cars.size() : ask.Things.size();
                        ask.Number > static_cast<int32_t>(count))
                    {
                        Note(path, std::format("{} of {} can't be destroyed", ask.Number, count));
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
                    NearPlace(path, key, ask.Things);
                    Units(path, WhoKey, ask.Units);

                    if (ask.Train > 0)
                    {
                        Train(path, TrainKey, ask.Train);
                    }

                    if (ask.IsAnyState)
                    {
                        OnlyForSolo(path, AnyStateKey);

                        // How far a side is, the game says of its nearest.
                        if (ask.Train > 0 || (ask.Force.has_value() && ask.Number != 1))
                        {
                            Note(path, std::format("{} is for one unit of a side, or for units by name",
                                                   Quoted(AnyStateKey)));
                        }
                    }

                    break;
                }
                case MCEventAsk::UnitsLeft:
                {
                    Units(path, key, ask.Units);

                    if (ask.IsAwake)
                    {
                        OnlyForSolo(path, AwakeKey);
                    }

                    break;
                }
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
                case MCEventAsk::UnitsLost:
                {
                    Units(path, key, ask.Units);

                    if (!ask.Force.has_value() && ask.Number > static_cast<int32_t>(ask.Units.size()))
                    {
                        Note(path, std::format("{} of {} units can't be lost", ask.Number, ask.Units.size()));
                    }

                    // The game counts those of a force that are captured or gone, and can't say that all of them are.
                    if (ask.Force.has_value() && ask.Number == 0 &&
                        (ask.Loss == MCUnitLoss::Captured || ask.Loss == MCUnitLoss::Withdrawn))
                    {
                        Note(path, "a force that is captured or withdrawn needs a number: \"at least\"");
                    }

                    break;
                }
                case MCEventAsk::Gate:
                    Buildings(path, key, ask.Things, Cells::Never);
                    break;
                case MCEventAsk::Switch:
                case MCEventAsk::Counter:
                case MCEventAsk::Timer:
                case MCEventAsk::Alarm:
                    break;
                case MCEventAsk::AnyOf:
                case MCEventAsk::AllOf:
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

        /// <summary>Notes a car that the train of <paramref name="ask"/> doesn't have.</summary>
        void Cars(const std::string& path, std::string_view key, const MCEventCondition& ask)
        {
            Train(path, TrainKey, ask.Train);
            const auto count = std::ranges::count(_mission.TrainCars, ask.Train, &MCMissionTrainCar::Train);

            for (size_t i = 0; count > 0 && i < ask.Cars.size(); i++)
            {
                if (std::ranges::contains(std::span(ask.Cars).first(i), ask.Cars[i]))
                {
                    Note(std::format("{}/{}/{}", path, key, i), std::format("car {} is there twice", ask.Cars[i]));
                }

                if (ask.Cars[i] > count)
                {
                    Note(std::format("{}/{}/{}", path, key, i),
                         std::format("train {} has {} cars, and no car {}", ask.Train, count, ask.Cars[i]));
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
                if (const auto unit = _mission.FindUnit(act.Units[i]);
                    unit.has_value() && unit->get().Entry != entry &&
                    (entry != MCUnitEntry::Asleep || !MCIsBroughtInAsleep(_mission.Events, unit->get().Name)))
                {
                    Note(std::format("{}/{}/{}", path, key, i),
                         std::format("{} needs its unit to say \"comes in at\": {}", Quoted(key), Quoted(word)));
                }
            }
        }

        void Action(const std::string& path, const MCEventAction& act)
        {
            const std::string_view key = MCEventWords::Acts[static_cast<size_t>(act.Act)];

            if (MCIsForSolo(act.Act) && act.Act != MCEventAct::TrainSpeed)
            {
                OnlyForSolo(path, key);
            }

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
                case MCEventAct::Alarm:
                {
                    if (act.IsSilent)
                    {
                        OnlyForSolo(path, SilentKey);
                    }

                    break;
                }
                case MCEventAct::Counter:
                {
                    // One without a number of its own.
                    if (act.Change == MCCounterChange::ByChance && act.Number < 1)
                    {
                        Note(path, std::format("{} needs {} of 1 or more", Quoted("by chance"), Quoted("number")));
                    }

                    break;
                }
                case MCEventAct::Wait:
                case MCEventAct::Voice:
                case MCEventAct::Switch:
                case MCEventAct::Timer:
                case MCEventAct::Sound:
                case MCEventAct::Support:
                case MCEventAct::End:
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
                case MCEventAct::Capture:
                case MCEventAct::Salvage:
                {
                    Prizes(path, key, act.Things);

                    if (act.Act == MCEventAct::Salvage && act.Parts.empty())
                    {
                        Note(path, std::format("{} needs its parts", Quoted(key)));
                    }

                    break;
                }
                case MCEventAct::Side:
                case MCEventAct::Power:
                case MCEventAct::Contact:
                {
                    if (act.Act == MCEventAct::Side && act.IsSilent)
                    {
                        OnlyForSolo(path, HiddenKey);
                    }

                    if (act.OnSensors && !act.IsFirst)
                    {
                        Note(path, "sensors find only a contact that is shown");
                    }

                    // 1998's missions do these with walls and bridges too.
                    Buildings(path, key, act.Things, _mission.Kind == MCMissionKind::Solo ? Cells::May : Cells::Never);
                    break;
                }
                case MCEventAct::Gate:
                {
                    if (act.Gate == MCGateState::AsItIs)
                    {
                        OnlyForSolo(path, MCEventWords::Gates[static_cast<size_t>(act.Gate)]);
                    }

                    [[fallthrough]];
                }
                case MCEventAct::Animation:
                case MCEventAct::CloseBay:
                    Buildings(path, key, act.Things, Cells::Never);
                    break;
                case MCEventAct::Marker:
                {
                    if (act.Train > 0)
                    {
                        OnlyForSolo(path, TrainKey);
                        Train(path, TrainKey, act.Train);
                    }
                    else if (!act.Named.empty())
                    {
                        OnlyForSolo(path, WithKey);
                        Unit(std::format("{}/{}", path, WithKey), act.Named);
                    }
                    else if (!act.At.has_value())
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
                case MCEventAsk::AllOf:
                    return WhyNotAll(ask.Among);
                case MCEventAsk::Near:
                    return ask.Train > 0 || ask.IsAnyState ? std::nullopt : WhyNotIn(ask);
                case MCEventAsk::Fighting:
                    return WhyNotIn(ask);
                case MCEventAsk::Switch:
                    return ask.IsDone && !IsSet(MCEventAct::Switch, ask.Event) && !CanUnitsSet(ask.Event)
                               ? std::optional(std::format("no event turns on the switch {}", Quoted(ask.Event)))
                               : std::nullopt;
                case MCEventAsk::Timer:
                    return !IsSet(MCEventAct::Timer, ask.Event)
                               ? std::optional(std::format("no event starts the timer {}", Quoted(ask.Event)))
                               : std::nullopt;
                case MCEventAsk::UnitsLost:
                    return ask.Force.has_value() && ask.Loss == MCUnitLoss::Captured && !CanCaptureUnits()
                               ? std::optional(std::string("no event allows the capture of a unit"))
                               : std::nullopt;
                default:
                    return std::nullopt;
            }
        }

        /// <summary>
        /// Whether an event that can happen turns on the switch <paramref name="name"/>, or starts the timer of it.
        /// </summary>
        bool IsSet(MCEventAct kind, const std::string& name) const
        {
            const auto sets = [kind, &name](const MCEventAction& act)
            { return act.Act == kind && act.Named == name && (kind != MCEventAct::Switch || act.IsFirst); };

            for (size_t i = 0; i < _canHappen.size(); i++)
            {
                if (_canHappen[i] && std::ranges::any_of(_mission.Events[i].Do, sets))
                {
                    return true;
                }
            }

            return false;
        }

        /// <summary>
        /// Whether a unit can be captured: one that an event allows or gives salvage, or one whose own capture an event waits
        /// for.
        /// </summary>
        bool CanCaptureUnits() const
        {
            const auto isUnit = [this](const MCEventThing& thing)
            { return _mission.FindUnit(thing.Name).has_value() && !_mission.FindBuilding(thing.Name).has_value(); };
            const auto allows = [&isUnit](const MCEventAction& act)
            {
                return ((act.Act == MCEventAct::Capture && act.IsFirst) || act.Act == MCEventAct::Salvage) &&
                       std::ranges::any_of(act.Things, isUnit);
            };

            const auto waits = [](const auto& self, const std::vector<MCEventCondition>& asks) -> bool
            {
                return std::ranges::any_of(
                    asks,
                    [&self](const MCEventCondition& ask)
                    {
                        const bool isOne = ask.Ask == MCEventAsk::UnitsLost && !ask.Force.has_value();
                        return (isOne && ask.Loss == MCUnitLoss::Captured && !ask.Units.empty()) ||
                               self(self, ask.Among);
                    });
            };

            return std::ranges::any_of(_mission.Events,
                                       [&](const MCMissionEvent& event)
                                       {
                                           return std::ranges::any_of(event.Do, allows) || waits(waits, event.When) ||
                                                  waits(waits, event.OnlyIf);
                                       });
        }

        /// <summary>Whether a script of a unit's can turn on the switch, a name that a script can have (MCKeptNames.h).</summary>
        bool CanUnitsSet(const std::string& name) const
        {
            const bool isScripts = MCIsScriptFlag(name) || MCIsNameForScripts(name);
            return isScripts && std::ranges::any_of(_mission.Units, [](const MCMissionUnitSource& unit)
                                                    { return !unit.Script.empty(); });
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

bool MCIsBroughtInAsleep(const std::vector<MCMissionEvent>& events, const std::string& unit)
{
    return std::ranges::any_of(
        events,
        [&unit](const MCMissionEvent& event)
        {
            return std::ranges::any_of(
                event.Do, [&unit](const MCEventAction& act)
                { return act.Act == MCEventAct::BringIn && act.IsSilent && std::ranges::contains(act.Units, unit); });
        });
}

std::vector<std::string> MCKeptInEvents(const std::vector<MCMissionEvent>& events, MCEventAct kind)
{
    std::vector<std::string> names;

    for (const MCMissionEvent& event : events)
    {
        AddKept(event.When, kind, names);
        AddKept(event.OnlyIf, kind, names);

        for (const MCEventAction& act : event.Do)
        {
            // A building's picture may be a counter's number.
            const bool isRead = act.Act == MCEventAct::Animation && kind == MCEventAct::Counter && !act.Named.empty();

            if (act.Act == kind || isRead)
            {
                AddNames({act.Named}, names);
            }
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
        std::ranges::for_each(event.Do,
                              [&names](const MCEventAction& act)
                              {
                                  AddNames(act.Units, names);

                                  if (act.Act == MCEventAct::Marker && !act.Named.empty())
                                  {
                                      AddNames({act.Named}, names);
                                  }
                              });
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
