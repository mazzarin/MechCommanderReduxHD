#include "mission/MCMissionEvents.h"

#include "mission/MCMissionEventFields.h"

#include <algorithm>
#include <format>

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

    /// <summary>The checks of a mission's events: what they name is there, and can be what they say.</summary>
    class MCEventChecks : private MCNameChecks
    {
    public:
        using MCNameChecks::MCNameChecks;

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

        void Units(std::string_view path, std::string_view key, const std::vector<std::string>& names)
        {
            for (size_t i = 0; i < names.size(); i++)
            {
                Unit(std::format("{}/{}/{}", path, key, i), names[i]);
            }
        }

        void Objective(std::string_view path, int32_t number, std::optional<int32_t> team)
        {
            const bool match = _mission.Kind == MCMissionKind::Match;

            if (match && !team.has_value())
            {
                Note(path, std::format("an objective needs {}, as \"team 1\"", Quoted(OfKey)));
                return;
            }

            const auto place = static_cast<size_t>(match ? *team : 0);

            if (number > static_cast<int32_t>(_mission.Objectives[place].size()))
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

                    if (ask.Number == 0)
                    {
                        Note(path, std::format("{} needs {}, in percent", Quoted(key), Quoted(ToKey)));
                    }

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
                    Objective(path, ask.Number, ask.Team);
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
                case MCEventAct::Wait:
                case MCEventAct::Say:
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
                    if (act.Number == 0)
                    {
                        Note(path, std::format("{} needs {}, in percent", Quoted(key), Quoted(ToKey)));
                    }

                    [[fallthrough]];
                }
                case MCEventAct::Destroy:
                case MCEventAct::Reveal:
                case MCEventAct::Strike:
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
                    Objective(path, act.Number, act.Team);
                    break;
            }
        }

        std::string _event;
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
        std::ranges::for_each(event.Do, [&names](const MCEventAction& act) { AddBuildings(act.Things, names); });
    }

    return names;
}

void MCCheckEvents(MCMissionReading& reading)
{
    MCEventChecks(reading).Run();
}
