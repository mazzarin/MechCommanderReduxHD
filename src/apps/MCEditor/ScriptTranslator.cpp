#include "stdafx.h"
#include "ScriptTranslator.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <format>
#include <functional>
#include <iterator>
#include <map>
#include <optional>
#include <ranges>
#include <string_view>
#include <utility>

#include "MissionScriptText.h"

using namespace ScriptConditions;

namespace
{
    enum class Mode : int32_t
    {
        /// <summary>As the script does it: all the while.</summary>
        Always,
        Once,
        Again,
    };

    struct Made
    {
        Conditions when;
        std::vector<MCEventAction> does;
        Mode mode = Mode::Always;
        /// <summary>What has to be so at the moment that <see cref="when"/> comes to be, or it never happens.</summary>
        Conditions onlyIf = {};
    };

    struct NoWords
    {
        std::string what;
    };

    bool isUndecided(const MCEventCondition& ask, int32_t number)
    {
        return ask.Ask == MCEventAsk::Not && ask.Among.front().Ask == MCEventAsk::Objective &&
               ask.Among.front().Number == number;
    }

    bool isUndecided(const MCEventCondition& ask)
    {
        return ask.Ask == MCEventAsk::Not && ask.Among.front().Ask == MCEventAsk::Objective;
    }

    /// <summary>Whether <paramref name="ask"/> stays so once it is.</summary>
    bool stays(const MCEventCondition& ask, const std::set<std::string>& growing)
    {
        switch (ask.Ask)
        {
            case MCEventAsk::Time:
            case MCEventAsk::TimeLeft:
            case MCEventAsk::Captured:
            case MCEventAsk::Destroyed:
            case MCEventAsk::Damaged:
            case MCEventAsk::UnitsLost:
            case MCEventAsk::After:
            case MCEventAsk::Objective:
                return true;
            case MCEventAsk::Alarm:
                return ask.IsDone;
            case MCEventAsk::Switch:
                return ask.IsDone && growing.contains(ask.Event);
            case MCEventAsk::AnyOf:
            case MCEventAsk::AllOf:
                return std::ranges::all_of(ask.Among,
                                           [&growing](const MCEventCondition& one) { return stays(one, growing); });
            default:
                return false;
        }
    }

    size_t sizeOf(const MCEventCondition& ask)
    {
        size_t size = 1;
        std::ranges::for_each(ask.Among, [&size](const MCEventCondition& one) { size += sizeOf(one); });
        return size;
    }

    /// <summary><paramref name="ask"/> with <paramref name="so"/> for the switch <paramref name="name"/>'s being on.</summary>
    MCEventCondition withSwitch(const MCEventCondition& ask, const std::string& name, const MCEventCondition& so)
    {
        if (ask.Ask == MCEventAsk::Switch && ask.Event == name)
        {
            return ask.IsDone ? so : notOf(so);
        }

        if (ask.Among.empty())
        {
            return ask;
        }

        Conditions parts;
        std::ranges::transform(ask.Among, std::back_inserter(parts),
                               [&](const MCEventCondition& one) { return withSwitch(one, name, so); });
        return ask.Ask == MCEventAsk::Not     ? notOf(parts.front())
               : ask.Ask == MCEventAsk::AllOf ? allOf(parts)
                                              : anyOf(parts);
    }

    class Translator
    {
    public:
        Translator(const ScriptRules& rules, const ScriptWorld& world, const std::set<std::string>& taken)
            : _world(world), _names(taken), _initial(rules.initial), _counters(rules.counters)
        {
            for (const ScriptRule& rule : rules.start)
            {
                _start.push_back({.when = rule.when, .does = rule.does, .mode = Mode::Once});
            }

            for (const ScriptRule& rule : rules.passes)
            {
                _made.push_back({.when = rule.when, .does = rule.does});
            }
        }

        std::vector<MCMissionEvent> events()
        {
            for (std::vector<Made>* const list : {&_start, &_made})
            {
                for (Made& made : *list)
                {
                    tidy(made);
                }
            }

            dropAllowed();
            stopAlarm();
            partTimers();
            endTimers();
            simplify();
            meet();
            findMoments();
            leaveGates();
            simplify();

            for (size_t before = 0; before != weight();)
            {
                before = weight();
                findOnce();
                simplify();
                passOn();
                simplify();
            }

            dropDecided();
            simplify();
            findLasting();
            join();
            return written();
        }

    private:
        /// <summary>
        /// Leaves out that units may be captured where something waits for them to be: a save lets those be.
        /// </summary>
        void dropAllowed()
        {
            std::set<std::string> units;
            const auto find = [&units](const auto& self, const Conditions& asks) -> void
            {
                for (const MCEventCondition& ask : asks)
                {
                    if (ask.Ask == MCEventAsk::UnitsLost && ask.Loss == MCUnitLoss::Captured)
                    {
                        units.insert(ask.Units.begin(), ask.Units.end());
                    }

                    self(self, ask.Among);
                }
            };

            std::ranges::for_each(_made, [&find](const Made& made) { find(find, made.when); });

            for (Made& made : _start)
            {
                std::erase_if(made.does,
                              [&units](const MCEventAction& act)
                              {
                                  return act.Act == MCEventAct::Capture && act.IsFirst &&
                                         std::ranges::all_of(act.Things, [&units](const MCEventThing& thing)
                                                             { return units.contains(thing.Name); });
                              });
            }
        }

        size_t weight() const
        {
            size_t weight = 0;

            for (const Made& made : _made)
            {
                weight += made.does.size() + 1;
                std::ranges::for_each(made.when, [&weight](const MCEventCondition& ask) { weight += sizeOf(ask); });
                std::ranges::for_each(made.onlyIf, [&weight](const MCEventCondition& ask) { weight += sizeOf(ask); });
            }

            return weight;
        }

        bool isShared(const std::string& name) const { return _world.unitsWords.contains(lowerOf(name)); }

        int32_t initialOf(const std::string& name) const
        {
            const auto first = _initial.find(name);
            return first != _initial.end() ? first->second : 0;
        }

        /// <summary>What goes without saying of what <paramref name="made"/> does.</summary>
        void tidy(Made& made) const
        {
            std::vector<MCEventAction>& does = made.does;
            giveVoices(does);
            const auto has = [&does](MCEventAct act) { return std::ranges::contains(does, act, &MCEventAction::Act); };

            if (std::ranges::any_of(does, [](const MCEventAction& act)
                                    { return act.Act == MCEventAct::Voice && act.Number == OTHER_VOICE; }))
            {
                throw NoWords{"a voice that no event has"};
            }

            // "GeneralAlarm = TRUE; PlayGASound = TRUE;"
            const auto isSound = [](const MCEventAction& act)
            { return act.Act == MCEventAct::Alarm && act.IsFirst && !act.IsSilent; };

            if (std::ranges::any_of(does, isSound))
            {
                const bool isRaised = std::ranges::any_of(does, [](const MCEventAction& act)
                                                          { return act.Act == MCEventAct::Alarm && act.IsSilent; }) ||
                                      std::ranges::any_of(made.when, [](const MCEventCondition& ask)
                                                          { return ask.Ask == MCEventAsk::Alarm && ask.IsDone; });

                if (!isRaised)
                {
                    throw NoWords{"the sound of the alarm without the alarm"};
                }

                std::erase_if(does,
                              [](const MCEventAction& act) { return act.Act == MCEventAct::Alarm && act.IsSilent; });
            }

            // A save's script ends the mission once a primary objective is lost.
            const auto isLost = [this](const MCEventCondition& ask)
            {
                return ask.Ask == MCEventAsk::Objective && !ask.IsDone && ask.Number > 0 &&
                       static_cast<size_t>(ask.Number) <= _world.objectives.size() &&
                       _world.objectives[static_cast<size_t>(ask.Number) - 1].isPrimary;
            };

            if (std::ranges::any_of(made.when, isLost))
            {
                std::erase_if(does, [](const MCEventAction& act)
                              { return act.Act == MCEventAct::End && act.Ending != MCEventEnding::Won; });
            }

            // A building that goes to a side is a contact then, but for one that goes unseen.
            std::vector<MCEventThing> contacts;
            std::vector<MCEventThing> given;

            for (const MCEventAction& act : does)
            {
                if (act.Act == MCEventAct::Contact && act.IsFirst && !act.OnSensors)
                {
                    contacts.insert(contacts.end(), act.Things.begin(), act.Things.end());
                }
            }

            for (MCEventAction& act : does)
            {
                if (act.Act == MCEventAct::Side && act.Side != MCMapSide::Neutral)
                {
                    act.IsSilent =
                        act.IsSilent && !std::ranges::all_of(act.Things, [&contacts](const MCEventThing& thing)
                                                             { return std::ranges::contains(contacts, thing); });

                    if (!act.IsSilent)
                    {
                        given.insert(given.end(), act.Things.begin(), act.Things.end());
                    }
                }
            }

            for (MCEventAction& act : does)
            {
                if (act.Act == MCEventAct::Contact && act.IsFirst && !act.OnSensors)
                {
                    std::erase_if(act.Things,
                                  [&given](const MCEventThing& thing) { return std::ranges::contains(given, thing); });
                }
            }

            std::erase_if(does, [](const MCEventAction& act)
                          { return act.Act == MCEventAct::Contact && act.Things.empty(); });

            // One in ruins has a picture of its own, which an event leaves.
            if (does.size() == 1 && does.front().Act == MCEventAct::Animation && does.front().Things.size() == 1)
            {
                std::erase(made.when, notOf({.Ask = MCEventAsk::Destroyed, .Things = does.front().Things}));
            }

            // The same acts, one after another now.
            std::vector<MCEventAction> together;

            for (MCEventAction& act : does)
            {
                // An objective that is decided twice is decided.
                if (act.Act == MCEventAct::Objective && std::ranges::contains(together, act))
                {
                    continue;
                }

                if (!together.empty())
                {
                    MCEventAction& last = together.back();
                    MCEventAction same = act;
                    same.Things = last.Things;

                    if (same == last && !act.Things.empty() && isForMany(act.Act) &&
                        last.Things.size() + act.Things.size() <= MCEventLimit::Things)
                    {
                        std::ranges::copy_if(act.Things, std::back_inserter(last.Things),
                                             [&last](const MCEventThing& thing)
                                             { return !std::ranges::contains(last.Things, thing); });
                        continue;
                    }
                }

                together.push_back(std::move(act));
            }

            does = std::move(together);
        }

        /// <summary>The names that something asks for, of the start too.</summary>
        std::set<std::string> asked() const
        {
            std::set<std::string> names;

            for (const std::vector<Made>* const list : {&_start, &_made})
            {
                for (const Made& made : *list)
                {
                    names.merge(namesIn(made.when));
                    names.merge(namesIn(made.onlyIf));
                    std::ranges::transform(made.does, std::inserter(names, names.end()), nameReadBy);
                }
            }

            names.erase("");
            return names;
        }

        static bool isSwitchOrCounter(const MCEventAction& act)
        {
            return act.Act == MCEventAct::Switch || act.Act == MCEventAct::Counter || act.Act == MCEventAct::Timer;
        }

        /// <summary>Leaves out what nothing asks for, what is always the same, and what then does nothing.</summary>
        void simplify()
        {
            for (bool isChanged = true; isChanged;)
            {
                isChanged = false;
                const std::set<std::string> names = asked();
                std::map<std::string, std::set<int32_t>> given;

                for (const Made& made : _made)
                {
                    for (const MCEventAction& act : made.does)
                    {
                        if (act.Act == MCEventAct::Switch)
                        {
                            given[act.Named].insert(act.IsFirst ? 1 : 0);
                        }
                    }
                }

                for (const std::string& name : names)
                {
                    if (!isObjectiveName(name) && !given.contains(name))
                    {
                        given[name];
                    }
                }

                const auto isConstant = [&](const std::string& name)
                {
                    const auto values = given.find(name);
                    return values != given.end() && !isShared(name) &&
                           std::ranges::all_of(values->second, [&](int32_t value) { return value == initialOf(name); });
                };

                for (std::vector<Made>* const list : {&_start, &_made})
                {
                    for (Made& made : *list)
                    {
                        for (Conditions* const asks : {&made.when, &made.onlyIf})
                        {
                            for (MCEventCondition& ask : *asks)
                            {
                                for (const std::string& name : namesIn(ask))
                                {
                                    if (isConstant(name) && isAskedAsSwitch(ask, name))
                                    {
                                        ask = withSwitch(ask, name, initialOf(name) != 0 ? always() : never());
                                        isChanged = true;
                                    }
                                }
                            }
                        }

                        const size_t acts = made.does.size();
                        std::erase_if(made.does,
                                      [&](const MCEventAction& act)
                                      {
                                          return isSwitchOrCounter(act) && !isShared(act.Named) &&
                                                 (!names.contains(act.Named) ||
                                                  (act.Act == MCEventAct::Switch && isConstant(act.Named)));
                                      });
                        isChanged = isChanged || acts != made.does.size();
                        made.when = partsOfAll(allOf(made.when));
                        made.onlyIf = partsOfAll(allOf(made.onlyIf));
                    }

                    const auto isNone = [](const Conditions& asks)
                    { return asks.size() == 1 && isNever(asks.front()); };
                    const size_t many = list->size();
                    std::erase_if(*list, [&isNone](const Made& made)
                                  { return made.does.empty() || isNone(made.when) || isNone(made.onlyIf); });
                    isChanged = isChanged || many != list->size();
                }
            }
        }

        static bool isAskedAsSwitch(const MCEventCondition& ask, const std::string& name)
        {
            return (ask.Ask == MCEventAsk::Switch && ask.Event == name) ||
                   std::ranges::any_of(ask.Among,
                                       [&name](const MCEventCondition& one) { return isAskedAsSwitch(one, name); });
        }

        /// <summary>
        /// Stops the alarm's sound where the script no longer asks for it: beside perimeter alarms, a script has to ask for it
        /// over and over, and an event's goes on until one stops it.
        /// </summary>
        void stopAlarm()
        {
            if (!_world.hasPerimeterAlarms)
            {
                return;
            }

            const MCEventCondition raised{.Ask = MCEventAsk::Alarm};
            Conditions over = {raised};

            for (const Made& made : _made)
            {
                if (std::ranges::none_of(made.does, [](const MCEventAction& act)
                                         { return act.Act == MCEventAct::Alarm && act.IsFirst && !act.IsSilent; }))
                {
                    continue;
                }

                Conditions others;
                std::ranges::copy_if(made.when, std::back_inserter(others),
                                     [&raised](const MCEventCondition& ask) { return !isSame(ask, raised); });
                over.push_back(notOf(allOf(others)));
            }

            // One that sounds for as long as the alarm is raised never ends.
            if (over.size() > 1 && !isNever(allOf(over)))
            {
                _made.push_back(
                    {.when = partsOfAll(allOf(over)), .does = {{.Act = MCEventAct::Alarm, .IsFirst = false}}});
            }
        }

        /// <summary>
        /// Makes two of a timer that the script starts for two things, where each that asks for it can only mean one of them. In
        /// the game a timer started again while it runs doesn't start over, and an event's does.
        /// </summary>
        void partTimers()
        {
            std::set<std::string> names;

            for (const Made& made : _made)
            {
                for (const MCEventAction& act : made.does)
                {
                    if (act.Act == MCEventAct::Timer)
                    {
                        names.insert(act.Named);
                    }
                }
            }

            for (const std::string& name : names)
            {
                // What each start waits for, but for what its own doing ends.
                std::vector<std::pair<Made*, Conditions>> starts;
                std::vector<std::pair<Made*, size_t>> asking;

                for (Made& made : _made)
                {
                    if (std::ranges::contains(made.does, name, nameSetBy))
                    {
                        Conditions lasting;
                        std::ranges::copy_if(made.when, std::back_inserter(lasting),
                                             [&made](const MCEventCondition& ask)
                                             { return !isNever(afterAll(made, ask)); });
                        starts.emplace_back(&made, std::move(lasting));
                    }
                }

                bool isPlain = starts.size() > 1;

                for (Made& made : _made)
                {
                    if (!isPlain || !namesIn(made.when).contains(name))
                    {
                        continue;
                    }

                    // It waits for a switch that goes on with one start, or for all that one waits for.
                    const auto isAfter = [&](const std::pair<Made*, Conditions>& start)
                    { return isAfterStart(made, [&start](const Made& one) { return &one == start.first; }); };
                    const auto isOf = [&made](const std::pair<Made*, Conditions>& start)
                    {
                        return std::ranges::all_of(start.second, [&made](const MCEventCondition& ask)
                                                   { return has(made.when, ask); });
                    };

                    const bool isSwitched = std::ranges::count_if(starts, isAfter) == 1;
                    isPlain = isSwitched || std::ranges::count_if(starts, isOf) == 1;
                    const auto its =
                        isSwitched ? std::ranges::find_if(starts, isAfter) : std::ranges::find_if(starts, isOf);
                    asking.emplace_back(&made, static_cast<size_t>(its - starts.begin()));
                }

                if (!isPlain)
                {
                    continue;
                }

                const auto nameOf = [&name](size_t start)
                { return start == 0 ? name : std::format("{}, {}", name, start + 1); };

                for (size_t start = 1; start < starts.size(); start++)
                {
                    for (MCEventAction& act : starts[start].first->does)
                    {
                        act.Named = act.Act == MCEventAct::Timer && act.Named == name ? nameOf(start) : act.Named;
                    }
                }

                for (const auto& [made, start] : asking)
                {
                    std::ranges::for_each(made->when,
                                          [&](MCEventCondition& ask) { renameTimer(ask, name, nameOf(start)); });
                }
            }
        }

        static bool asksForTimer(const Conditions& asks, const std::string& name)
        {
            return std::ranges::any_of(
                asks, [&name](const MCEventCondition& ask)
                { return (ask.Ask == MCEventAsk::Timer && ask.Event == name) || asksForTimer(ask.Among, name); });
        }

        /// <summary>
        /// Whether <paramref name="made"/> waits for a switch that only goes on as a timer is started: by what
        /// <paramref name="isStart"/> is so of.
        /// </summary>
        bool isAfterStart(const Made& made, const std::function<bool(const Made&)>& isStart) const
        {
            const auto isWith = [&](const Made& turn)
            {
                return std::ranges::any_of(_made,
                                           [&](const Made& one)
                                           {
                                               return isStart(one) &&
                                                      std::ranges::all_of(one.when, [&turn](const MCEventCondition& ask)
                                                                          { return has(turn.when, ask); });
                                           });
            };

            return std::ranges::any_of(
                made.when,
                [&](const MCEventCondition& ask)
                {
                    const auto turnsOn = [&ask](const MCEventAction& act)
                    { return act.Act == MCEventAct::Switch && act.IsFirst && act.Named == ask.Event; };
                    return ask.Ask == MCEventAsk::Switch && ask.IsDone && initialOf(ask.Event) == 0 &&
                           !isShared(ask.Event) &&
                           std::ranges::all_of(_made, [&](const Made& one)
                                               { return std::ranges::none_of(one.does, turnsOn) || isWith(one); });
                });
        }

        /// <summary>
        /// Has a timer be at its end from the mission's start, as one of the game's is that was never started, where
        /// something can ask for it before it is.
        /// </summary>
        void endTimers()
        {
            std::set<std::string> started;

            for (const Made& made : _start)
            {
                for (const MCEventAction& act : made.does)
                {
                    if (act.Act == MCEventAct::Timer && made.when.empty())
                    {
                        started.insert(act.Named);
                    }
                }
            }

            std::set<std::string> asked;

            for (const Made& made : _made)
            {
                for (const std::string& name : namesIn(made.when))
                {
                    const auto isStart = [&name](const Made& one)
                    { return std::ranges::contains(one.does, name, nameSetBy); };

                    if (!started.contains(name) && asksForTimer(made.when, name) && !isAfterStart(made, isStart))
                    {
                        asked.insert(name);
                    }
                }
            }

            if (!asked.empty())
            {
                Made ends{.when = {}, .does = {}, .mode = Mode::Once};
                std::ranges::transform(
                    asked, std::back_inserter(ends.does), [](const std::string& name)
                    { return MCEventAction{.Act = MCEventAct::Timer, .Seconds = 0, .Named = name}; });
                _start.insert(_start.begin(), std::move(ends));
            }
        }

        static void renameTimer(MCEventCondition& ask, const std::string& before, const std::string& name)
        {
            if (ask.Ask == MCEventAsk::Timer && ask.Event == before)
            {
                ask.Event = name;
            }

            std::ranges::for_each(ask.Among, [&](MCEventCondition& one) { renameTimer(one, before, name); });
        }

        /// <summary>
        /// What two wait for that do the same: one's when the other waits for all of that and more, and what they have in common
        /// when one has something so and the other has it not so. Nothing for others.
        /// </summary>
        static std::optional<Conditions> eitherOf(const Conditions& some, const Conditions& others)
        {
            const auto without = [](const Conditions& asks, const Conditions& known)
            {
                Conditions left;
                std::ranges::copy_if(asks, std::back_inserter(left),
                                     [&known](const MCEventCondition& ask) { return !has(known, ask); });
                return left;
            };

            const Conditions own = without(some, others);
            const Conditions theirs = without(others, some);

            if (own.empty() || theirs.empty())
            {
                return own.empty() ? some : others;
            }

            return own.size() == 1 && theirs.size() == 1 && isSame(own.front(), notOf(theirs.front()))
                       ? std::optional(without(some, own))
                       : std::nullopt;
        }

        /// <summary>
        /// Makes one of the switchings that come to the same: "if open: gone = on; else: gone = on". It is done where the last
        /// of them was, so none between may ask for the switch when an earlier one turns it.
        /// </summary>
        void meet()
        {
            const auto find = [this]() -> bool
            {
                for (size_t first = 0; first < _made.size(); first++)
                {
                    const Made& one = _made[first];

                    if (one.mode != Mode::Always || one.does.empty() ||
                        !std::ranges::all_of(one.does,
                                             [](const MCEventAction& act) { return act.Act == MCEventAct::Switch; }))
                    {
                        continue;
                    }

                    std::set<std::string> turned;
                    std::ranges::transform(one.does, std::inserter(turned, turned.end()), nameSetBy);
                    const std::set<std::string> asks = namesIn(one.when);

                    for (size_t second = first + 1; second < _made.size(); second++)
                    {
                        const Made& other = _made[second];

                        if (other.mode == Mode::Always && other.does == one.does)
                        {
                            if (std::optional<Conditions> either = eitherOf(one.when, other.when); either.has_value())
                            {
                                _made[second].when = std::move(*either);
                                _made.erase(_made.begin() + static_cast<std::ptrdiff_t>(first));
                                return true;
                            }
                        }

                        if (isTouching(other, one, turned, asks))
                        {
                            break;
                        }
                    }
                }

                return false;
            };

            // A switch turned twice by one.
            for (Made& made : _made)
            {
                std::vector<MCEventAction> each;
                std::ranges::copy_if(made.does, std::back_inserter(each), [&each](const MCEventAction& act)
                                     { return act.Act != MCEventAct::Switch || !std::ranges::contains(each, act); });
                made.does = std::move(each);
            }

            while (find())
            {
            }
        }

        /// <summary>
        /// Whether <paramref name="made"/> asks for one of the switches <paramref name="turned"/> while
        /// <paramref name="one"/> turns it, or turns one itself, or changes what <paramref name="one"/> asks.
        /// </summary>
        static bool isTouching(const Made& made, const Made& one, const std::set<std::string>& turned,
                               const std::set<std::string>& asks)
        {
            if (std::ranges::any_of(made.does,
                                    [&](const MCEventAction& act)
                                    {
                                        const std::string name = nameSetBy(act);
                                        return asks.contains(name) ||
                                               (turned.contains(name) && !std::ranges::contains(one.does, act));
                                    }))
            {
                return true;
            }

            Conditions both = made.when;
            both.insert(both.end(), one.when.begin(), one.when.end());
            return std::ranges::any_of(namesIn(made.when),
                                       [&turned](const std::string& name) { return turned.contains(name); }) &&
                   !isNever(allOf(tidied(both)));
        }

        /// <summary>
        /// Finds what a script does at one moment alone: while a switch is off that goes on in the same pass, further down, and
        /// for good. What else it asks has to be so just then: "if dead and not gone: ( if open: ... ); gone = on".
        /// </summary>
        void findMoments()
        {
            const std::set<std::string> grows = growing();

            for (size_t at = 0; at < _made.size(); at++)
            {
                Made& made = _made[at];

                if (made.mode != Mode::Always)
                {
                    continue;
                }

                for (const MCEventCondition& ask : made.when)
                {
                    if (ask.Ask != MCEventAsk::Switch || ask.IsDone || !grows.contains(ask.Event) ||
                        initialOf(ask.Event) != 0)
                    {
                        continue;
                    }

                    const std::string name = ask.Event;
                    const auto turns = [&name](const Made& one)
                    { return std::ranges::contains(one.does, name, nameSetBy); };
                    const auto turn = std::ranges::find_if(_made, turns);

                    if (std::ranges::count_if(_made, turns) != 1 ||
                        turn - _made.begin() <= static_cast<std::ptrdiff_t>(at))
                    {
                        continue;
                    }

                    // The one that turns it may itself wait for it to be off.
                    Conditions moment;
                    std::ranges::copy_if(turn->when, std::back_inserter(moment),
                                         [&ask](const MCEventCondition& one) { return !isSame(one, ask); });

                    if (namesIn(moment).contains(name) || moment.empty() ||
                        !std::ranges::all_of(moment,
                                             [&made](const MCEventCondition& one) { return has(made.when, one); }))
                    {
                        continue;
                    }

                    Conditions rest;
                    std::ranges::copy_if(made.when, std::back_inserter(rest), [&](const MCEventCondition& one)
                                         { return !isSame(one, ask) && !has(moment, one); });
                    const std::set<std::string> names = namesIn(moment);
                    const bool isMoved =
                        std::any_of(_made.begin() + static_cast<std::ptrdiff_t>(at), turn,
                                    [&names](const Made& one)
                                    {
                                        return std::ranges::any_of(one.does, [&names](const MCEventAction& act)
                                                                   { return names.contains(nameSetBy(act)); });
                                    });

                    if (isMoved)
                    {
                        continue;
                    }

                    made.when = std::move(moment);
                    made.onlyIf = std::move(rest);
                    made.mode = Mode::Once;
                    break;
                }
            }
        }

        /// <summary>
        /// Leaves a gate as it is: "if open: lock it open; else: lock it closed", with what else is done for a closed one.
        /// </summary>
        void leaveGates()
        {
            const auto gateIn = [](const Made& made, MCGateState state)
            {
                return std::ranges::find_if(
                    made.does, [state](const MCEventAction& act)
                    { return act.Act == MCEventAct::Gate && act.Gate == state && act.Things.size() == 1; });
            };

            for (Made& open : _made)
            {
                if (open.does.size() != 1 || gateIn(open, MCGateState::Open) == open.does.end() ||
                    open.onlyIf.size() != 1)
                {
                    continue;
                }

                const MCEventThing gate = open.does.front().Things.front();
                const MCEventCondition isOpen{.Ask = MCEventAsk::Gate, .Things = {gate}};

                if (!isSame(open.onlyIf.front(), isOpen))
                {
                    continue;
                }

                const auto isOther = [&](const Made& made)
                {
                    const auto closes = gateIn(made, MCGateState::Closed);
                    return made.mode == open.mode && isSame(made.when, open.when) && made.onlyIf.size() == 1 &&
                           isSame(made.onlyIf.front(), notOf(isOpen)) && closes != made.does.end() &&
                           closes->Things.front() == gate;
                };

                if (const auto closed = std::ranges::find_if(_made, isOther); closed != _made.end())
                {
                    closed->does.erase(gateIn(*closed, MCGateState::Closed));
                    open.does.front().Gate = MCGateState::AsItIs;
                    open.onlyIf.clear();
                }
            }
        }

        /// <summary>What is left of <paramref name="ask"/> once all that <paramref name="made"/> does is done.</summary>
        static MCEventCondition afterAll(const Made& made, MCEventCondition ask)
        {
            for (const MCEventAction& act : std::views::reverse(made.does))
            {
                ask = after(act, ask);
            }

            return ask;
        }

        /// <summary>Whether <paramref name="ask"/> is so as the mission starts, by what the switches and counters have then.</summary>
        bool isSoAtStart(const MCEventCondition& ask) const
        {
            if (ask.Ask == MCEventAsk::Switch)
            {
                return (initialOf(ask.Event) != 0) == ask.IsDone;
            }

            return ask.Ask == MCEventAsk::Counter && isAlways(withKnown(ask, {{.Ask = MCEventAsk::Counter,
                                                                               .Number = initialOf(ask.Event),
                                                                               .Compare = MCEventCompare::Exactly,
                                                                               .Event = ask.Event}}));
        }

        /// <summary>
        /// Finds what happens once: its doing ends what it waits for, for good. Such a switch is for nothing else then.
        /// </summary>
        void findOnce()
        {
            for (Made& made : _made)
            {
                if (made.mode == Mode::Once)
                {
                    continue;
                }

                for (size_t i = 0; i < made.when.size(); i++)
                {
                    const MCEventCondition ask = made.when[i];

                    if (!isNever(afterAll(made, ask)))
                    {
                        continue;
                    }

                    if (isUndecided(ask))
                    {
                        made.mode = Mode::Once;
                        break;
                    }

                    const std::set<std::string> names = namesIn(ask);

                    if (names.size() != 1 || isShared(*names.begin()) || !isSoAtStart(ask) || isRestored(made, ask))
                    {
                        continue;
                    }

                    made.mode = Mode::Once;
                    made.when.erase(made.when.begin() + static_cast<std::ptrdiff_t>(i));
                    break;
                }
            }
        }

        /// <summary>Whether another of the events makes <paramref name="ask"/> so again.</summary>
        bool isRestored(const Made& but, const MCEventCondition& ask) const
        {
            const std::string name = *namesIn(ask).begin();
            return std::ranges::any_of(_made,
                                       [&](const Made& made)
                                       {
                                           return &made != &but &&
                                                  std::ranges::any_of(
                                                      made.does, [&](const MCEventAction& act)
                                                      { return nameSetBy(act) == name && !isNever(after(act, ask)); });
                                       });
        }

        /// <summary>The switches that only ever go on.</summary>
        std::set<std::string> growing() const
        {
            std::set<std::string> names = asked();

            for (const Made& made : _made)
            {
                for (const MCEventAction& act : made.does)
                {
                    if (act.Act == MCEventAct::Switch && !act.IsFirst)
                    {
                        names.erase(act.Named);
                    }
                }
            }

            std::erase_if(names, [this](const std::string& name) { return isShared(name); });
            return names;
        }

        /// <summary>
        /// Asks what a switch waits for in place of the switch: where that stays so once it is, or where nothing else is
        /// asked with it.
        /// </summary>
        void passOn()
        {
            constexpr size_t Big = 4;
            constexpr size_t Biggest = 14;
            const std::set<std::string> grows = growing();

            for (const std::string& name : grows)
            {
                if (isObjectiveName(name) || initialOf(name) != 0)
                {
                    continue;
                }

                Conditions ways;
                bool isSwitch = false;
                bool isOfMoment = false;

                for (const Made& made : _made)
                {
                    if (std::ranges::contains(made.does, name, nameSetBy))
                    {
                        ways.push_back(allOf(made.when));
                        isSwitch = true;
                        isOfMoment = isOfMoment || !made.onlyIf.empty();
                    }
                }

                const MCEventCondition on = anyOf(ways);

                if (!isSwitch || isOfMoment || namesIn(on).contains(name))
                {
                    continue;
                }

                std::vector<Made*> asking;

                for (Made& made : _made)
                {
                    if (namesIn(made.when).contains(name))
                    {
                        asking.push_back(&made);
                    }
                }

                const size_t most = asking.size() == 1 ? Biggest : Big;

                for (Made* const made : asking)
                {
                    Conditions others;
                    std::ranges::copy_if(made->when, std::back_inserter(others),
                                         [&name](const MCEventCondition& ask) { return !namesIn(ask).contains(name); });

                    // What the asker still waits for not to be so wasn't when the switch went on either.
                    const auto fading = [&](const MCEventCondition& ask)
                    { return isUndecided(ask) || (ask.Ask == MCEventAsk::Not && stays(ask.Among.front(), grows)); };
                    Conditions known;
                    std::ranges::copy_if(others, std::back_inserter(known), fading);
                    const MCEventCondition so = withKnown(on, known);
                    const bool isAlone =
                        std::ranges::all_of(others, fading) && made->when.size() == others.size() + 1 &&
                        has(made->when, {.Ask = MCEventAsk::Switch, .Event = name}) && made->mode == Mode::Once;

                    if (sizeOf(so) > most || (!stays(so, grows) && !isAlone))
                    {
                        continue;
                    }

                    Conditions asks;
                    std::ranges::transform(made->when, std::back_inserter(asks),
                                           [&](const MCEventCondition& ask) { return withSwitch(ask, name, so); });
                    asks = tidied(asks);

                    // One that does something just before the switch goes on.
                    if (asks.size() == 1 && isNever(asks.front()))
                    {
                        continue;
                    }

                    made->when = std::move(asks);
                }
            }
        }

        static Conditions tidied(const Conditions& asks)
        {
            Conditions all = partsOfAll(allOf(asks));

            for (size_t i = 0; i < all.size();)
            {
                Conditions others = all;
                others.erase(others.begin() + static_cast<std::ptrdiff_t>(i));
                const MCEventCondition left = withKnown(all[i], others);

                if (left == all[i])
                {
                    i++;
                    continue;
                }

                const Conditions parts = partsOfAll(left);
                all.erase(all.begin() + static_cast<std::ptrdiff_t>(i));
                all.insert(all.begin() + static_cast<std::ptrdiff_t>(i), parts.begin(), parts.end());
            }

            return all;
        }

        /// <summary>The objective that is all that <paramref name="made"/> decides; 0 when it does something else too.</summary>
        static int32_t decidesOnly(const Made& made)
        {
            return made.does.size() == 1 && made.does.front().Act == MCEventAct::Objective ? made.does.front().Number
                                                                                           : 0;
        }

        /// <summary>
        /// Leaves out what an objective's events ask for nothing: one that is decided stays so, and one that is lost when
        /// something else isn't so was won when it was.
        /// </summary>
        void dropDecided()
        {
            for (Made& made : _made)
            {
                if (const int32_t number = decidesOnly(made); number != 0 && made.mode == Mode::Once)
                {
                    std::erase_if(made.when,
                                  [number](const MCEventCondition& ask) { return isUndecided(ask, number); });
                }
            }

            for (size_t lost = 0; lost < _made.size(); lost++)
            {
                const int32_t number = decidesOnly(_made[lost]);

                if (number == 0 || _made[lost].does.front().IsFirst || !_made[lost].onlyIf.empty())
                {
                    continue;
                }

                for (size_t won = 0; won < _made.size(); won++)
                {
                    if (decidesOnly(_made[won]) != number || !_made[won].does.front().IsFirst ||
                        !_made[won].onlyIf.empty())
                    {
                        continue;
                    }

                    Conditions& when = _made[lost].when;
                    const auto isWonElse = [&](const MCEventCondition& ask)
                    {
                        Conditions known;
                        std::ranges::copy_if(when, std::back_inserter(known),
                                             [&ask](const MCEventCondition& one) { return !(one == ask); });
                        const Conditions other = partsOfAll(notOf(ask));
                        known.insert(known.end(), other.begin(), other.end());
                        return when.size() > 1 && follows(allOf(_made[won].when), known);
                    };

                    const auto ask = std::ranges::find_if(when, isWonElse);

                    if (ask == when.end())
                    {
                        continue;
                    }

                    when.erase(ask);

                    // It is won first.
                    if (won > lost)
                    {
                        std::rotate(_made.begin() + static_cast<std::ptrdiff_t>(lost),
                                    _made.begin() + static_cast<std::ptrdiff_t>(won),
                                    _made.begin() + static_cast<std::ptrdiff_t>(won) + 1);
                        lost++;
                    }

                    break;
                }
            }
        }

        /// <summary>Whether <paramref name="act"/> done again changes nothing.</summary>
        static bool isLasting(const MCEventAction& act)
        {
            switch (act.Act)
            {
                case MCEventAct::Wake:
                case MCEventAct::BringIn:
                case MCEventAct::Alarm:
                case MCEventAct::Destroy:
                case MCEventAct::Side:
                case MCEventAct::Capture:
                case MCEventAct::Gate:
                case MCEventAct::Objective:
                case MCEventAct::TrainSpeed:
                case MCEventAct::Switch:
                case MCEventAct::Power:
                case MCEventAct::Contact:
                case MCEventAct::CloseBay:
                case MCEventAct::End:
                    return true;
                // One by a counter goes with it.
                case MCEventAct::Animation:
                    return act.Named.empty();
                case MCEventAct::Counter:
                    return act.Change == MCCounterChange::Set;
                case MCEventAct::Marker:
                    return act.Named.empty() && act.Train == 0;
                default:
                    return false;
            }
        }

        static bool isOnSame(const MCEventAction& a, const MCEventAction& b)
        {
            const std::string name = nameSetBy(a);
            // One that raises the alarm without its sound leaves that as it is.
            const auto sounds = [](const MCEventAction& act)
            { return act.Act == MCEventAct::Alarm && !(act.IsFirst && act.IsSilent); };
            const auto share = [](const auto& one, const auto& other)
            {
                return std::ranges::any_of(one,
                                           [&other](const auto& each) { return std::ranges::contains(other, each); });
            };

            return (!name.empty() && name == nameSetBy(b)) ||
                   (a.Act == b.Act &&
                    ((sounds(a) && sounds(b)) || share(a.Things, b.Things) || share(a.Units, b.Units) ||
                     (a.Act == MCEventAct::Marker && a.Number == b.Number) ||
                     (a.Act == MCEventAct::TrainSpeed && a.Train == b.Train)));
        }

        static bool isSameDeed(const MCEventAction& a, const MCEventAction& b)
        {
            MCEventAction other = b;
            other.Things = a.Things;
            other.Units = a.Units;
            return a == other;
        }

        /// <summary>
        /// Finds what the script does over and over to no end: once is enough, or each time it becomes so when others undo
        /// it.
        /// </summary>
        void findLasting()
        {
            for (Made& made : _made)
            {
                if (made.mode != Mode::Always || !std::ranges::all_of(made.does, isLasting))
                {
                    continue;
                }

                bool isUndone = false;
                bool isApart = true;

                for (const Made& other : _made)
                {
                    const auto undoes = [&](const MCEventAction& act)
                    {
                        return std::ranges::any_of(made.does, [&act](const MCEventAction& own)
                                                   { return isOnSame(own, act) && !isSameDeed(own, act); });
                    };

                    if (&other != &made && std::ranges::any_of(other.does, undoes))
                    {
                        Conditions both = made.when;
                        both.insert(both.end(), other.when.begin(), other.when.end());
                        isUndone = true;
                        isApart = isApart && isNever(allOf(tidied(both)));
                    }
                }

                const bool isUnits = std::ranges::any_of(made.does, [this](const MCEventAction& act)
                                                         { return isSwitchOrCounter(act) && isShared(act.Named); });
                made.mode = !isUndone && !isUnits ? Mode::Once : isApart ? Mode::Again : Mode::Always;
            }

            // An event that speaks or calls a strike can't all the while: it does each time.
            constexpr std::array<MCEventAct, 4> Said = {MCEventAct::Voice, MCEventAct::Say, MCEventAct::Strike,
                                                        MCEventAct::Support};

            for (Made& made : _made)
            {
                if (made.mode == Mode::Always && std::ranges::any_of(made.does, [&Said](const MCEventAction& act)
                                                                     { return std::ranges::contains(Said, act.Act); }))
                {
                    made.mode = Mode::Again;
                }
            }
        }

        /// <summary>Makes one of those that wait for the same, with nothing between them that changes what they ask.</summary>
        void join()
        {
            for (size_t first = 0; first < _made.size(); first++)
            {
                for (size_t second = first + 1; second < _made.size();)
                {
                    Made& one = _made[first];
                    const Made& other = _made[second];
                    std::set<std::string> names = namesIn(one.when);
                    names.merge(namesIn(one.onlyIf));
                    const auto isBetween = [&](const Made& made)
                    {
                        return std::ranges::any_of(
                            made.does,
                            [&](const MCEventAction& act)
                            {
                                return names.contains(nameSetBy(act)) ||
                                       std::ranges::contains(other.does, nameSetBy(act).empty() ? "-" : nameSetBy(act),
                                                             nameReadBy) ||
                                       std::ranges::any_of(other.does, [&act](const MCEventAction& own)
                                                           { return isOnSame(own, act); });
                            });
                    };

                    const bool isAlike =
                        isSame(one.when, other.when) && isSame(one.onlyIf, other.onlyIf) && one.mode == other.mode &&
                        one.does.size() + other.does.size() <= MCEventLimit::Actions &&
                        std::ranges::none_of(_made.begin() + static_cast<std::ptrdiff_t>(first),
                                             _made.begin() + static_cast<std::ptrdiff_t>(second), isBetween);

                    if (!isAlike)
                    {
                        second++;
                        continue;
                    }

                    one.does.insert(one.does.end(), other.does.begin(), other.does.end());
                    _made.erase(_made.begin() + static_cast<std::ptrdiff_t>(second));
                    tidy(_made[first]);
                }
            }
        }

        // The events' text.

        std::vector<MCMissionEvent> written()
        {
            std::vector<MCMissionEvent> events;
            const std::set<std::string> names = asked();
            Made first{.mode = Mode::Once};
            constexpr std::string_view Timer = "Timer ";

            for (const auto& [name, value] : _initial)
            {
                // One that the units' scripts read is there for them, whatever has it.
                if ((!names.contains(name) && !isShared(name)) || (value == 0 && isSet(name)))
                {
                    continue;
                }

                if (name.starts_with(Timer))
                {
                    first.does.push_back({.Act = MCEventAct::Timer, .Named = name});
                }
                else if (isCounter(name) || _counters.contains(name))
                {
                    first.does.push_back(
                        {.Act = MCEventAct::Counter, .Named = name, .Number = value, .Change = MCCounterChange::Set});
                }
                else
                {
                    first.does.push_back({.Act = MCEventAct::Switch, .Named = name, .IsFirst = value != 0});
                }
            }

            for (Made& made : _start)
            {
                if (made.when.empty())
                {
                    first.does.insert(first.does.end(), std::make_move_iterator(made.does.begin()),
                                      std::make_move_iterator(made.does.end()));
                }
            }

            tidy(first);
            add(first, {}, "Mission start", events);

            for (const Made& made : _start)
            {
                if (!made.when.empty())
                {
                    add({.does = made.does, .mode = Mode::Once}, made.when, "Mission start", events);
                }
            }

            for (const Made& made : _made)
            {
                add(made, made.onlyIf, nameFor(made), events);
            }

            return events;
        }

        bool isSet(const std::string& name) const
        {
            return std::ranges::any_of(_made, [&name](const Made& made)
                                       { return std::ranges::contains(made.does, name, nameSetBy); });
        }

        bool isCounter(const std::string& name) const
        {
            const auto asks = [&name](const auto& self, const Conditions& asked) -> bool
            {
                return std::ranges::any_of(
                    asked, [&](const MCEventCondition& ask)
                    { return (ask.Ask == MCEventAsk::Counter && ask.Event == name) || self(self, ask.Among); });
            };

            return std::ranges::any_of(_made,
                                       [&](const Made& made)
                                       {
                                           return asks(asks, made.when) ||
                                                  std::ranges::any_of(
                                                      made.does, [&name](const MCEventAction& act)
                                                      { return act.Act == MCEventAct::Counter && act.Named == name; });
                                       });
        }

        void add(const Made& made, const Conditions& onlyIf, const std::string& name,
                 std::vector<MCMissionEvent>& events)
        {
            Conditions when = made.when;

            if (when.empty())
            {
                when.push_back({.Ask = MCEventAsk::Time, .Seconds = 0});
            }

            // One that waits for many things has them together.
            if (when.size() > MCEventLimit::Conditions)
            {
                when = {{.Ask = MCEventAsk::AllOf, .Among = std::move(when)}};
            }

            for (size_t done = 0; done < made.does.size(); done += MCEventLimit::Actions)
            {
                const auto from = made.does.begin() + static_cast<std::ptrdiff_t>(done);
                const auto to = made.does.begin() +
                                static_cast<std::ptrdiff_t>((std::min)(done + MCEventLimit::Actions, made.does.size()));
                events.push_back({.Name = unique(name),
                                  .When = when,
                                  .OnlyIf = onlyIf,
                                  .Do = std::vector<MCEventAction>(from, to),
                                  .Again = made.mode == Mode::Again,
                                  .Always = made.mode == Mode::Always});
            }
        }

        std::string unique(const std::string& name)
        {
            std::string one = name;

            for (int32_t number = 2; !_names.insert(one).second; number++)
            {
                one = std::format("{} ({})", name, number);
            }

            return one;
        }

        static std::string clock(int32_t seconds) { return std::format("{}:{:02}", seconds / 60, seconds % 60); }

        static std::string saidOf(const MCEventThing& thing)
        {
            return thing.Cell.has_value() ? std::string("Wall") : thing.Name;
        }

        /// <summary>The first thing that <paramref name="ask"/> names, or its train.</summary>
        static std::string saidOf(const MCEventCondition& ask)
        {
            return !ask.Things.empty() ? saidOf(ask.Things.front()) : std::format("Train {}", ask.Train);
        }

        /// <summary>What an event is called: what it decides, or what it waits for, or else what it does.</summary>
        static std::string nameFor(const Made& made)
        {
            for (const MCEventAction& act : made.does)
            {
                if (act.Act == MCEventAct::Objective)
                {
                    return std::format("Objective {} {}", act.Number, act.IsFirst ? "done" : "failed");
                }
            }

            for (const MCEventCondition& ask : made.when)
            {
                switch (ask.Ask)
                {
                    case MCEventAsk::Captured:
                        return std::format("{} captured", saidOf(ask));
                    case MCEventAsk::Destroyed:
                        return std::format("{} destroyed", saidOf(ask));
                    case MCEventAsk::Damaged:
                        return std::format("{} damaged", saidOf(ask));
                    case MCEventAsk::Alarm:
                    {
                        if (ask.IsDone)
                        {
                            return ask.Seconds > 0 ? std::format("Alarm + {} seconds", ask.Seconds)
                                                   : std::string("Alarm");
                        }

                        break;
                    }
                    case MCEventAsk::Time:
                        return std::format("At {}", clock(ask.Seconds));
                    default:
                        break;
                }
            }

            return nameFor(made.does.front());
        }

        static std::string nameFor(const MCEventAction& act)
        {
            switch (act.Act)
            {
                case MCEventAct::Switch:
                    return std::format("{} {}", act.Named, act.IsFirst ? "on" : "off");
                case MCEventAct::Counter:
                    return std::format("Count {}", act.Named);
                case MCEventAct::Timer:
                    return std::format("Start {}", act.Named);
                case MCEventAct::Marker:
                    return std::format("Marker of objective {}", act.Number);
                case MCEventAct::Alarm:
                    return act.IsFirst ? "Raise the alarm" : "Stop the alarm";
                case MCEventAct::Wake:
                    return "Wake-up";
                case MCEventAct::BringIn:
                    return "Arrival";
                case MCEventAct::Reveal:
                    return "Look-out";
                case MCEventAct::Animation:
                    return "Lights";
                case MCEventAct::Sound:
                    return "Sound";
                default:
                {
                    std::string kind(MCEventWords::Acts[static_cast<size_t>(act.Act)]);
                    kind.front() = static_cast<char>(std::toupper(static_cast<unsigned char>(kind.front())));
                    return kind;
                }
            }
        }

        const ScriptWorld& _world;
        std::set<std::string> _names;
        std::map<std::string, int32_t> _initial;
        std::set<std::string> _counters;
        std::vector<Made> _start;
        std::vector<Made> _made;
    };
}

std::expected<std::vector<MCMissionEvent>, std::string> eventsOfRules(ScriptRules rules, const ScriptWorld& world,
                                                                      const std::set<std::string>& taken)
{
    try
    {
        return Translator(rules, world, taken).events();
    }
    catch (const NoWords& none)
    {
        return std::unexpected(none.what);
    }
}
