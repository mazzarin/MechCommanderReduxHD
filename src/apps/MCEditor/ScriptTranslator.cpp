#include "stdafx.h"
#include "ScriptTranslator.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <format>
#include <functional>
#include <iterator>
#include <limits>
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
            : _world(world), _names(taken), _initial(rules.initial), _counters(rules.counters), _clocks(rules.clocks)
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

        ScriptEvents events()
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
            dropIdleStarts();
            partTimers();
            endTimers();
            simplify();
            meet();
            join();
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
            checkTimers();
            join();
            return {.events = written(), .hasPartedTimers = _hasPartedTimers};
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
            giveVoices(does, _world.objectives);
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
        /// Leaves out the starts of a timer with no time: the game's own is one more that is over at once, whether another
        /// runs or not, and an event's would end the one that runs.
        /// </summary>
        void dropIdleStarts()
        {
            for (std::vector<Made>* const list : {&_start, &_made})
            {
                for (Made& made : *list)
                {
                    std::erase_if(made.does, [](const MCEventAction& act)
                                  { return act.Act == MCEventAct::Timer && act.Seconds == 0; });
                }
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

                // One that nothing waits for by itself is the same timer, begun once more.
                for (size_t start = 0; start < starts.size(); start++)
                {
                    isPlain = isPlain && std::ranges::contains(asking, start, &std::pair<Made*, size_t>::second);
                }

                if (!isPlain)
                {
                    continue;
                }

                const auto nameOf = [&name](size_t start)
                { return start == 0 ? name : std::format("{}, {}", name, start + 1); };

                _hasPartedTimers = true;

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
        /// <paramref name="isStart"/> is so of, which comes before it in a pass, or in the pass before.
        /// </summary>
        bool isAfterStart(const Made& made, const std::function<bool(const Made&)>& isStart) const
        {
            // They are in the order of a pass, and what one waits for may be another by the turn of the other.
            const auto isAsItWas = [](const Made& turn, const Made& one)
            {
                const std::set<std::string> asks = statesAskedBy(one);
                return std::none_of((std::min)(&turn, &one), (std::max)(&turn, &one),
                                    [&](const Made& between) { return &between != &one && isChanging(between, asks); });
            };

            const auto isWith = [&](const Made& turn)
            {
                return std::ranges::any_of(_made,
                                           [&](const Made& one)
                                           {
                                               return isStart(one) && (&one < &made || &turn >= &made) &&
                                                      one.onlyIf.empty() && isAsItWas(turn, one) &&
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
            std::set<std::string> asked;

            for (const Made& made : _made)
            {
                for (const std::string& name : namesIn(made.when))
                {
                    const auto isStart = [&name](const Made& one)
                    { return std::ranges::contains(one.does, name, nameSetBy); };

                    if (!isStarted(name) && asksForTimer(made.when, name) && !isAfterStart(made, isStart))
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

        /// <summary>Whether <paramref name="made"/> changes one of <paramref name="states"/>.</summary>
        static bool isChanging(const Made& made, const std::set<std::string>& states)
        {
            return std::ranges::any_of(made.does,
                                       [&states](const MCEventAction& act)
                                       {
                                           return std::ranges::any_of(statesSetBy(act),
                                                                      [&states](const std::string& state)
                                                                      { return states.contains(state); });
                                       });
        }

        /// <summary>What of the mission <paramref name="made"/> waits for and asks.</summary>
        static std::set<std::string> statesAskedBy(const Made& made)
        {
            std::set<std::string> states = statesIn(made.when);
            states.merge(statesIn(made.onlyIf));
            return states;
        }

        /// <summary>What of the mission <paramref name="made"/> changes.</summary>
        static std::set<std::string> statesChangedBy(const Made& made)
        {
            std::set<std::string> states;
            std::ranges::for_each(made.does, [&states](const MCEventAction& act) { states.merge(statesSetBy(act)); });
            return states;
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
                    const std::set<std::string> states = statesIn(moment);
                    const bool isMoved = std::any_of(_made.begin() + static_cast<std::ptrdiff_t>(at), turn,
                                                     [&states](const Made& one) { return isChanging(one, states); });

                    if (isMoved)
                    {
                        continue;
                    }

                    // What can be so once more later comes too late then: the switch is on.
                    if (!stays(allOf(moment), grows))
                    {
                        moment.push_back({.Ask = MCEventAsk::Switch, .IsDone = false, .Event = name});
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
        /// Finds what happens once: its doing ends what it waits for, for good. A switch that no other turns too is for
        /// nothing else then.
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

                    // "Whichever comes first": once another has ended it, this one doesn't happen.
                    if (!isTurnedBy(made, ask, true))
                    {
                        made.when.erase(made.when.begin() + static_cast<std::ptrdiff_t>(i));
                    }

                    break;
                }
            }
        }

        /// <summary>Whether another of the events makes <paramref name="ask"/> so again.</summary>
        bool isRestored(const Made& but, const MCEventCondition& ask) const { return isTurnedBy(but, ask, false); }

        /// <summary>
        /// Whether something that another of the events does leaves <paramref name="ask"/> never so, or not surely never.
        /// </summary>
        bool isTurnedBy(const Made& but, const MCEventCondition& ask, bool isNeverThen) const
        {
            const std::string name = *namesIn(ask).begin();
            return std::ranges::any_of(
                _made,
                [&](const Made& made)
                {
                    return &made != &but &&
                           std::ranges::any_of(
                               made.does, [&](const MCEventAction& act)
                               { return nameSetBy(act) == name && isNever(after(act, ask)) == isNeverThen; });
                });
        }

        /// <summary>
        /// Checks that no timer of the game's starts again in every pass, nor while it runs: each start is one more there, so
        /// the first runs out all the same.
        /// </summary>
        void checkTimers() const
        {
            for (const Made& made : _made)
            {
                const auto ends = [&made](const MCEventCondition& ask) { return isNever(afterAll(made, ask)); };
                const auto starts = [this](const MCEventAction& act)
                { return act.Act == MCEventAct::Timer && !_clocks.contains(act.Named); };

                if (made.mode != Mode::Once && std::ranges::any_of(made.does, starts) &&
                    std::ranges::none_of(made.when, ends) && std::ranges::none_of(made.onlyIf, ends) &&
                    !isOverByNext(made))
                {
                    throw NoWords{"a timer that starts again and again"};
                }
            }

            std::map<std::string, std::vector<const Made*>> starts;

            for (const Made& made : _made)
            {
                for (const MCEventAction& act : made.does)
                {
                    if (act.Act == MCEventAct::Timer)
                    {
                        starts[act.Named].push_back(&made);
                    }
                }
            }

            std::map<std::string, size_t> first;

            for (const Made& made : _start)
            {
                for (const MCEventAction& act : made.does)
                {
                    if (act.Act == MCEventAct::Timer && act.Seconds > 0 && ++first[act.Named] > 1)
                    {
                        throw NoWords{"a timer that starts while it runs"};
                    }
                }
            }

            for (const auto& [name, its] : starts)
            {
                const bool isRunning = first.contains(name);
                const bool isAlone = its.size() == 1 && !isRunning;
                const auto isSafe = [&](const Made* made)
                {
                    return has(made->when, isOut(name)) ||
                           (isAlone && (made->mode == Mode::Once || isBackAfter(*made, name))) ||
                           (isWithEnd(*made, name) && areApart(its));
                };

                if (!_clocks.contains(name) && !std::ranges::all_of(its, isSafe))
                {
                    throw NoWords{"a timer that starts while it runs"};
                }
            }
        }

        static bool isByChance(const Made& made)
        {
            return std::ranges::any_of(made.when, hasChance) || std::ranges::any_of(made.onlyIf, hasChance);
        }

        static MCEventCondition isOut(const std::string& timer) { return {.Ask = MCEventAsk::Timer, .Event = timer}; }

        /// <summary>
        /// Whether <paramref name="made"/>, the only one that starts <paramref name="timer"/>, can only do so again once that has
        /// run out: it turns a switch that it waits for the other way, and what turns that back waits for the timer.
        /// </summary>
        bool isBackAfter(const Made& made, const std::string& timer) const
        {
            return std::ranges::any_of(made.when,
                                       [&](const MCEventCondition& ask)
                                       {
                                           if (ask.Ask != MCEventAsk::Switch || isShared(ask.Event) ||
                                               (initialOf(ask.Event) != 0) != ask.IsDone)
                                           {
                                               return false;
                                           }

                                           return turns(made, ask.Event, !ask.IsDone) &&
                                                  !turns(made, ask.Event, ask.IsDone) &&
                                                  turnsAfter(ask.Event, ask.IsDone, timer);
                                       });
        }

        /// <summary>
        /// Whether <paramref name="made"/> happens in the pass in which <paramref name="timer"/> runs out: it waits for a switch
        /// that only goes on then, and is off again by the next pass.
        /// </summary>
        bool isWithEnd(const Made& made, const std::string& timer) const
        {
            return std::ranges::any_of(made.when,
                                       [&](const MCEventCondition& ask)
                                       {
                                           const auto isOver = [&](const Made& one)
                                           {
                                               return one.mode != Mode::Once && one.onlyIf.empty() &&
                                                      one.when.size() == 1 && has(one.when, ask) &&
                                                      turns(one, ask.Event, false);
                                           };

                                           return ask.Ask == MCEventAsk::Switch && ask.IsDone && !isShared(ask.Event) &&
                                                  initialOf(ask.Event) == 0 && turnsAfter(ask.Event, true, timer) &&
                                                  std::ranges::any_of(_made, isOver);
                                       });
        }

        /// <summary>
        /// Whether no two of <paramref name="some"/>, in their order, happen in one pass: what each waits for keeps the others
        /// from it, and nothing that happens between them changes that.
        /// </summary>
        bool areApart(const std::vector<const Made*>& some) const
        {
            for (size_t first = 0; first < some.size(); first++)
            {
                const Conditions known = partsOfAll(allOf(some[first]->when));

                for (size_t next = first + 1; next < some.size(); next++)
                {
                    if (!isNever(withKnown(allOf(some[next]->when), known)))
                    {
                        return false;
                    }
                }
            }

            const auto isChanged = [&some](const Made& made)
            {
                return std::ranges::any_of(made.does,
                                           [&some](const MCEventAction& act)
                                           {
                                               return std::ranges::any_of(some,
                                                                          [&act](const Made* one)
                                                                          {
                                                                              return std::ranges::any_of(
                                                                                  one->when, [&act](const auto& ask)
                                                                                  { return changes(act, ask); });
                                                                          });
                                           });
            };

            return std::none_of(some.front(), some.back(), isChanged);
        }

        static bool turns(const Made& made, const std::string& name, bool isOn)
        {
            return std::ranges::any_of(
                made.does, [&](const MCEventAction& act)
                { return act.Act == MCEventAct::Switch && act.Named == name && act.IsFirst == isOn; });
        }

        /// <summary>Whether all that turns the switch <paramref name="name"/> so waits for <paramref name="timer"/>'s end.</summary>
        bool turnsAfter(const std::string& name, bool isOn, const std::string& timer) const
        {
            return std::ranges::all_of(_made, [&](const Made& one)
                                       { return !turns(one, name, isOn) || has(one.when, isOut(timer)); });
        }

        /// <summary>
        /// Whether <paramref name="made"/> never happens again soon: with what is so when it does, and what the others do from
        /// then on, what it waits for isn't so when its turn comes again, whatever the units do meanwhile, nor in the passes
        /// after it while they stay where they are. An event rests for a second.
        /// </summary>
        bool isOverByNext(const Made& made) const
        {
            constexpr int32_t MostPasses = 8;
            Conditions known = partsOfAll(allOf(made.when));
            goOn(known, made);
            Conditions own = known;
            goThrough(own, made, true);

            if (!isNever(withKnown(allOf(made.when), own)))
            {
                return false;
            }

            // Until a pass leaves all as it was: what comes then waits for a timer, or for something in the mission.
            for (int32_t pass = 0; pass < MostPasses; pass++)
            {
                Conditions next = known;
                goThrough(next, made, false);

                if (!isNever(withKnown(allOf(made.when), next)))
                {
                    return false;
                }

                if (pass > 0 && next == known)
                {
                    return true;
                }

                known = std::move(next);
            }

            return false;
        }

        /// <summary>
        /// Has <paramref name="known"/>, what is so after <paramref name="made"/>'s turn, be what is so before its next one:
        /// only what is the events' own where all else can change (<paramref name="isAllElseNew"/>).
        /// </summary>
        void goThrough(Conditions& known, const Made& made, bool isAllElseNew) const
        {
            const auto place = static_cast<size_t>(&made - _made.data());
            const size_t count = _made.size();

            for (size_t step = 1; step < count; step++)
            {
                const size_t at = (place + step) % count;

                // What isn't the events' own can be another by the next pass.
                if (at == 0 && isAllElseNew)
                {
                    keepOwn(known);
                }

                const Made& other = _made[at];
                Conditions asks = other.when;
                asks.insert(asks.end(), other.onlyIf.begin(), other.onlyIf.end());
                const MCEventCondition left = withKnown(allOf(asks), known);

                if (isNever(left))
                {
                    continue;
                }

                if (isAlways(left) && other.mode == Mode::Always)
                {
                    goOn(known, other);
                    continue;
                }

                std::ranges::for_each(other.does, [&known](const MCEventAction& act)
                                      { std::erase_if(known, [&act](const auto& ask) { return changes(act, ask); }); });
            }

            if (isAllElseNew)
            {
                keepOwn(known);
            }
        }

        /// <summary>Leaves what <paramref name="known"/> says of the switches, counters and timers that only events change.</summary>
        void keepOwn(Conditions& known) const
        {
            std::erase_if(known,
                          [this](const MCEventCondition& ask)
                          {
                              const bool isNot = ask.Ask == MCEventAsk::Not;
                              const MCEventCondition& own = isNot ? ask.Among.front() : ask;
                              const bool isEvents = own.Ask == MCEventAsk::Switch || own.Ask == MCEventAsk::Counter ||
                                                    own.Ask == MCEventAsk::Timer;
                              return !isEvents || _world.unitsSet.contains(lowerOf(own.Event));
                          });
        }

        /// <summary>Has <paramref name="known"/>, what is so before <paramref name="made"/>, be what is so after it.</summary>
        static void goOn(Conditions& known, const Made& made)
        {
            for (const MCEventAction& act : made.does)
            {
                const bool isAdded = act.Act == MCEventAct::Counter && act.Change == MCCounterChange::Add;
                std::erase_if(known, [&](const MCEventCondition& ask)
                              { return changes(act, ask) && !(isAdded && ask.Ask == MCEventAsk::Counter); });

                if (isAdded)
                {
                    for (MCEventCondition& ask : known)
                    {
                        ask = changes(act, ask) ? withMore(std::move(ask), act.Number) : std::move(ask);
                    }
                }
                else if (act.Act == MCEventAct::Counter && act.Change == MCCounterChange::Set)
                {
                    known.push_back({.Ask = MCEventAsk::Counter,
                                     .Number = act.Number,
                                     .Compare = MCEventCompare::Exactly,
                                     .Event = act.Named});
                }
                else if (act.Act == MCEventAct::Switch)
                {
                    known.push_back({.Ask = MCEventAsk::Switch, .IsDone = act.IsFirst, .Event = act.Named});
                }
                else if (act.Act == MCEventAct::Timer && act.Seconds > 0)
                {
                    known.push_back(notOf({.Ask = MCEventAsk::Timer, .Event = act.Named}));
                }
            }
        }

        static MCEventCondition withMore(MCEventCondition ask, int32_t more)
        {
            constexpr int64_t Most = (std::numeric_limits<int32_t>::max)() / 2;
            ask.Number = static_cast<int32_t>(std::clamp(static_cast<int64_t>(ask.Number) + more, -Most, Most));
            return ask;
        }

        /// <summary>Whether <paramref name="act"/> may change whether <paramref name="ask"/> is so.</summary>
        static bool changes(const MCEventAction& act, const MCEventCondition& ask)
        {
            const std::set<std::string> asked = statesIn(ask);
            return std::ranges::any_of(statesSetBy(act),
                                       [&asked](const std::string& state) { return asked.contains(state); });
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
                size_t first = _made.size();
                size_t last = 0;
                bool isOfMoment = false;

                for (size_t at = 0; at < _made.size(); at++)
                {
                    if (std::ranges::contains(_made[at].does, name, nameSetBy))
                    {
                        ways.push_back(allOf(_made[at].when));
                        first = (std::min)(first, at);
                        last = at;
                        isOfMoment = isOfMoment || !_made[at].onlyIf.empty();
                    }
                }

                const MCEventCondition on = anyOf(ways);

                if (ways.empty() || isOfMoment || namesIn(on).contains(name))
                {
                    continue;
                }

                std::vector<Made*> asking;
                const std::set<std::string> states = statesIn(on);

                for (size_t at = 0; at < _made.size(); at++)
                {
                    if (!namesIn(_made[at].when).contains(name))
                    {
                        continue;
                    }

                    // One before it in a pass goes by the switch in the next, and what is changed between them isn't as it
                    // was then.
                    if (at > last && std::none_of(_made.begin() + static_cast<std::ptrdiff_t>(first),
                                                  _made.begin() + static_cast<std::ptrdiff_t>(at),
                                                  [&states](const Made& made) { return isChanging(made, states); }))
                    {
                        asking.push_back(&_made[at]);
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

                    // Of one won before it in a pass, what that asked is as it was then.
                    const std::set<std::string> asked = statesAskedBy(_made[won]);
                    const bool isMoved =
                        won < lost && std::any_of(
                                          _made.begin() + static_cast<std::ptrdiff_t>(won) + 1,
                                          _made.begin() + static_cast<std::ptrdiff_t>(lost),
                                          [&asked](const Made& made) { return isChanging(made, asked); });

                    if (ask == when.end() || isMoved || (won > lost && !canGoBefore(won, lost)))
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

        /// <summary>
        /// Whether the event at <paramref name="second"/> may as well come before the one at <paramref name="first"/>: never both
        /// at once, and nothing from there on goes by what it does, or changes what it asks.
        /// </summary>
        bool canGoBefore(size_t second, size_t first) const
        {
            const Made& moved = _made[second];
            const std::set<std::string> asks = statesAskedBy(moved);
            const std::set<std::string> changes = statesChangedBy(moved);
            const auto isTouching = [&](const Made& made)
            { return isChanging(made, asks) || isChanging(moved, statesAskedBy(made)) || isChanging(made, changes); };
            Conditions both = moved.when;
            both.insert(both.end(), _made[first].when.begin(), _made[first].when.end());
            return isNever(allOf(tidied(both))) &&
                   std::none_of(_made.begin() + static_cast<std::ptrdiff_t>(first) + 1,
                                _made.begin() + static_cast<std::ptrdiff_t>(second), isTouching);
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

            // A unit that is brought in asleep sleeps again, and a side that is given with its contacts has those.
            const auto undoes = [&share](const MCEventAction& one, const MCEventAction& other)
            {
                return (one.Act == MCEventAct::Wake && other.Act == MCEventAct::BringIn && other.IsSilent &&
                        share(one.Units, other.Units)) ||
                       (one.Act == MCEventAct::Contact && other.Act == MCEventAct::Side &&
                        share(one.Things, other.Things));
            };

            return (!name.empty() && name == nameSetBy(b)) || undoes(a, b) || undoes(b, a) ||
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
        /// Whether something that <paramref name="made"/> does can make another answer of <paramref name="ask"/>: the alarm's
        /// sound leaves when it was raised.
        /// </summary>
        static bool isTouching(const Made& made, const MCEventCondition& ask)
        {
            std::set<std::string> states = statesIn(ask);
            states.erase(std::string(ALARM_STATE));
            return isChanging(made, states) || !(afterAll(made, ask) == ask);
        }

        /// <summary>Whether <paramref name="made"/> gives a building to another side than the one it waits for to take it.</summary>
        static bool givesBack(const Made& made)
        {
            const auto isGiven = [&made](const MCEventCondition& ask)
            {
                return ask.Ask == MCEventAsk::Captured && ask.Force.has_value() &&
                       std::ranges::any_of(made.does,
                                           [&ask](const MCEventAction& act)
                                           {
                                               const int32_t side = *ask.Force == MCEventForce::Second
                                                                        ? MCMapSide::Team2
                                                                        : MCMapSide::Team1;
                                               return act.Act == MCEventAct::Side && act.Side != side &&
                                                      std::ranges::contains(act.Things, ask.Things.front());
                                           });
            };

            return isAnyAsk(made.when, isGiven);
        }

        /// <summary>Whether <paramref name="is"/> says so of one of <paramref name="asks"/>, or of one in them.</summary>
        template <typename Is> static bool isAnyAsk(const Conditions& asks, const Is& is)
        {
            return std::ranges::any_of(asks, [&is](const MCEventCondition& ask)
                                       { return is(ask) || isAnyAsk(ask.Among, is); });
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

                const auto isCounted = [](const MCEventCondition& ask) { return ask.Ask == MCEventAsk::Counter; };
                // A building that it gives away as it is taken can be taken again.
                bool isUndone = givesBack(made);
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
                        // What the two set themselves can be another by the next pass, before either has seen it.
                        std::erase_if(both, [&](const MCEventCondition& ask)
                                      { return isTouching(made, ask) || isTouching(other, ask); });
                        isUndone = true;
                        // A counter can go round faster than an event rests.
                        isApart = isApart && !isAnyAsk(made.when, isCounted) && !isAnyAsk(other.when, isCounted) &&
                                  isNever(allOf(tidied(both)));
                    }
                }

                // A unit's script that sets it too may undo it at any time.
                const bool isUnits = std::ranges::any_of(
                    made.does, [this](const MCEventAction& act)
                    { return isSwitchOrCounter(act) && _world.unitsSet.contains(lowerOf(act.Named)); });
                made.mode = isUnits ? Mode::Always : !isUndone ? Mode::Once : isApart ? Mode::Again : Mode::Always;
            }

            // An event that speaks can't all the while, nor one that calls a strike, unless a counter, a timer or a switch
            // holds it.
            constexpr std::array<MCEventAct, 4> Said = {MCEventAct::Voice, MCEventAct::Say, MCEventAct::Strike,
                                                        MCEventAct::Support};

            for (Made& made : _made)
            {
                if (made.mode != Mode::Always || std::ranges::none_of(made.does, [&Said](const MCEventAction& act)
                                                                      { return std::ranges::contains(Said, act.Act); }))
                {
                    continue;
                }

                // One that leaves what it waits for not so happens once each time: with a switch of its own that nothing else
                // turns back, once.
                if (isEndedForGood(made))
                {
                    made.mode = Mode::Once;
                }
                else if (isOverByNext(made))
                {
                    made.mode = Mode::Again;
                }
                else if (!isHeld(made))
                {
                    throw NoWords{"what is said, called or given again and again"};
                }
            }
        }

        /// <summary>
        /// Whether <paramref name="made"/> speaks and gives nothing, and waits for a counter, a timer or a switch: its strikes
        /// may come in each pass, as the script's do.
        /// </summary>
        static bool isHeld(const Made& made)
        {
            const auto isSaid = [](const MCEventAction& act)
            { return act.Act == MCEventAct::Voice || act.Act == MCEventAct::Say || act.Act == MCEventAct::Support; };
            const auto isKept = [](const MCEventCondition& ask)
            { return ask.Ask == MCEventAsk::Counter || ask.Ask == MCEventAsk::Timer || ask.Ask == MCEventAsk::Switch; };

            return std::ranges::none_of(made.does, isSaid) && std::ranges::any_of(made.when, isKept);
        }

        /// <summary>
        /// Whether <paramref name="made"/> turns a switch that it waits for, and nothing turns that back.
        /// </summary>
        bool isEndedForGood(const Made& made) const
        {
            return std::ranges::any_of(
                made.does,
                [&](const MCEventAction& act)
                {
                    const MCEventCondition undone{
                        .Ask = MCEventAsk::Switch, .IsDone = !act.IsFirst, .Event = act.Named};
                    const auto undoes = [&act](const MCEventAction& other)
                    {
                        return other.Act == MCEventAct::Switch && other.Named == act.Named &&
                               other.IsFirst != act.IsFirst;
                    };

                    return act.Act == MCEventAct::Switch && !_world.unitsSet.contains(lowerOf(act.Named)) &&
                           isNever(withKnown(allOf(made.when), {notOf(undone)})) &&
                           std::ranges::none_of(_made, [&undoes](const Made& other)
                                                { return std::ranges::any_of(other.does, undoes); });
                });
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
                    const std::set<std::string> states = statesAskedBy(one);
                    const auto isBetween = [&](const Made& made)
                    {
                        // The second goes up to the first: what is between them may not go by what it does either.
                        if (isChanging(made, states) || (&made != &one && isChanging(other, statesAskedBy(made))))
                        {
                            return true;
                        }

                        return std::ranges::any_of(
                            made.does,
                            [&](const MCEventAction& act)
                            {
                                const std::string read = nameReadBy(act);
                                return std::ranges::contains(other.does, nameSetBy(act).empty() ? "-" : nameSetBy(act),
                                                             nameReadBy) ||
                                       (&made != &one && !read.empty() &&
                                        std::ranges::contains(other.does, read, nameSetBy)) ||
                                       std::ranges::any_of(other.does, [&act](const MCEventAction& own)
                                                           { return isOnSame(own, act); });
                            });
                    };

                    const bool isAlike =
                        isSame(one.when, other.when) && isSame(one.onlyIf, other.onlyIf) && one.mode == other.mode &&
                        !isByChance(one) && one.does.size() + other.does.size() <= MCEventLimit::Actions &&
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

                if (name.starts_with(Timer) && isStarted(name))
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

            // What a check of the start asks is so then or never. Those without one are one event, but for what comes after a
            // check that has to do with it.
            std::vector<const Made*> later;

            for (const Made& made : _start)
            {
                const auto isAfter = [&made](const Made* const other)
                {
                    const auto isUndoing = [&made](const MCEventAction& act)
                    {
                        // Of two that speak at once, the last is heard.
                        static constexpr std::array<MCEventAct, 4> Heard = {MCEventAct::Voice, MCEventAct::Say,
                                                                            MCEventAct::Sound, MCEventAct::Support};
                        return std::ranges::any_of(made.does,
                                                   [&act](const MCEventAction& own)
                                                   {
                                                       return isOnSame(own, act) ||
                                                              (own.Act == act.Act &&
                                                               std::ranges::contains(Heard, act.Act));
                                                   });
                    };

                    return isChanging(made, statesAskedBy(*other)) || std::ranges::any_of(other->does, isUndoing);
                };

                if (made.when.empty() && std::ranges::none_of(later, isAfter))
                {
                    first.does.insert(first.does.end(), made.does.begin(), made.does.end());
                }
                else
                {
                    later.push_back(&made);
                }
            }

            tidy(first);
            add(first, {}, "Mission start", events);

            for (const Made* const made : later)
            {
                add({.does = made->does, .mode = Mode::Once}, made->when, "Mission start", events);
            }

            for (const Made& made : _made)
            {
                add(made, made.onlyIf, nameFor(made), events);
            }

            return events;
        }

        /// <summary>Whether the timer <paramref name="name"/> starts as the mission does.</summary>
        bool isStarted(const std::string& name) const
        {
            return std::ranges::any_of(
                _start, [&name](const Made& made)
                { return made.when.empty() && std::ranges::contains(made.does, name, nameSetBy); });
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

        /// <summary>
        /// <paramref name="asks"/> as few enough for one list of an event's: more are groups of them, each of
        /// <paramref name="kind"/>, all of or any of these.
        /// </summary>
        static Conditions inGroups(Conditions asks, MCEventAsk kind)
        {
            constexpr size_t Many = MCEventLimit::Conditions;

            for (MCEventCondition& ask : asks)
            {
                ask.Among = inGroups(std::move(ask.Among), ask.Ask);
            }

            if (asks.size() <= Many)
            {
                return asks;
            }

            if (asks.size() > Many * Many)
            {
                throw NoWords{"more than an event can wait for"};
            }

            Conditions groups;

            for (size_t done = 0; done < asks.size(); done += Many)
            {
                const auto from = asks.begin() + static_cast<std::ptrdiff_t>(done);
                const auto to = asks.begin() + static_cast<std::ptrdiff_t>((std::min)(done + Many, asks.size()));
                groups.push_back({.Ask = kind, .Among = Conditions(from, to)});
            }

            return groups;
        }

        void add(const Made& made, const Conditions& onlyIf, const std::string& name,
                 std::vector<MCMissionEvent>& events)
        {
            Conditions when = made.when;

            if (when.empty())
            {
                when.push_back({.Ask = MCEventAsk::Time, .Seconds = 0});
            }

            when = inGroups(std::move(when), MCEventAsk::AllOf);

            // The rest of too many acts would ask again, after what the first of them have done, and draw again.
            if (made.does.size() > MCEventLimit::Actions && (isChanging(made, statesAskedBy(made)) || isByChance(made)))
            {
                throw NoWords{"more than an event can do at once"};
            }

            for (size_t done = 0; done < made.does.size(); done += MCEventLimit::Actions)
            {
                const auto from = made.does.begin() + static_cast<std::ptrdiff_t>(done);
                const auto to = made.does.begin() +
                                static_cast<std::ptrdiff_t>((std::min)(done + MCEventLimit::Actions, made.does.size()));
                events.push_back({.Name = unique(name),
                                  .When = when,
                                  .OnlyIf = inGroups(onlyIf, MCEventAsk::AllOf),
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
        std::set<std::string> _clocks;
        std::vector<Made> _start;
        std::vector<Made> _made;
        bool _hasPartedTimers = false;
    };
}

std::expected<ScriptEvents, std::string> eventsOfRules(const ScriptRules& rules, const ScriptWorld& world,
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
    catch (const std::exception& error)
    {
        // The machine has no room for it: the script stays as it is.
        return std::unexpected(error.what());
    }
}
