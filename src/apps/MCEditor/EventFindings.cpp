#include "stdafx.h"
#include "EventFindings.h"
#include "EditorMap.h"
#include "MissionEvents.h"

#include "mission/MCMissionEventFields.h"

#include <algorithm>
#include <array>
#include <format>
#include <iterator>
#include <string_view>
#include <utility>

namespace
{
    constexpr std::array<EventList, 3> LISTS = {EventList::When, EventList::OnlyIf, EventList::Do};
    /// <summary>What the text calls the lists.</summary>
    constexpr std::array<std::string_view, 3> LIST_KEYS = {MCMissionFields::WhenKey, MCMissionFields::OnlyIfKey,
                                                           MCMissionFields::DoKey};
    /// <summary>Where a mistake is when it's in none of an event's lines: past the last one's column.</summary>
    constexpr int32_t NO_COLUMN = 1'000'000;
    /// <summary>The columns of a list, which are its lines, from <see cref="LISTS"/>' place in them.</summary>
    constexpr int32_t LIST_COLUMNS = 1000;
    /// <summary>The line of a mistake that is of no one event.</summary>
    constexpr int32_t NO_LINE = -1;

    size_t linesOf(const MCMissionEvent& event, EventList list)
    {
        return list == EventList::When     ? event.When.size()
               : list == EventList::OnlyIf ? event.OnlyIf.size()
                                           : event.Do.size();
    }

    /// <summary>The findings of a mission's events, the checks' and the box's own.</summary>
    class Findings
    {
    public:
        Findings(EditorMap& map, const MCMissionSource& mission) : _map(map), _mission(mission) {}

        std::vector<EventFinding> run()
        {
            // The checks say where a mistake is as a place in a text: here a line is an event, and a column one of its
            // lines.
            MCMissionReading reading{.Mission = _mission};
            reading.Places[std::string(MCMissionFields::EventsKey)] = {.Line = NO_LINE, .Column = NO_COLUMN};

            // The events before their lines: a line's place stands where an event is called as one ("a/when/1"), as every
            // mistake the checks find is of a line.
            for (size_t event = 0; event < _mission.Events.size(); event++)
            {
                reading.Places[pathOf(_mission.Events[event])] = {.Line = static_cast<int32_t>(event),
                                                                  .Column = NO_COLUMN};
            }

            for (size_t event = 0; event < _mission.Events.size(); event++)
            {
                addPlaces(event, reading);
                addOwn(event);
            }

            MCCheckEvents(reading);
            addChecked(reading.Mistakes);
            addChecked(eventMistakesOnMap(_map, reading));
            std::ranges::stable_sort(_findings, {}, &EventFinding::event);
            addWarnings();
            return std::move(_findings);
        }

    private:
        static std::string pathOf(const MCMissionEvent& event)
        {
            return std::format("{}/{}", MCMissionFields::EventsKey, event.Name);
        }

        /// <summary>Notes the places of the lines of the event at <paramref name="place"/>.</summary>
        void addPlaces(size_t place, MCMissionReading& reading) const
        {
            const MCMissionEvent& event = _mission.Events[place];
            const auto line = static_cast<int32_t>(place);

            for (size_t list = 0; list < LISTS.size(); list++)
            {
                for (size_t i = 0; i < linesOf(event, LISTS[list]); i++)
                {
                    reading.Places[std::format("{}/{}/{}", pathOf(event), LIST_KEYS[list], i + 1)] = {
                        .Line = line, .Column = static_cast<int32_t>(list * LIST_COLUMNS + i)};
                }
            }
        }

        /// <summary>The events' mistakes that the checks say in the words of the mission's text, or don't look for.</summary>
        void addOwn(size_t place)
        {
            const MCMissionEvent& event = _mission.Events[place];

            if (event.When.empty())
            {
                add(place, std::nullopt, "it needs something that sets it off");
            }

            if (event.Do.empty())
            {
                add(place, std::nullopt, "it needs something to do");
            }

            addOwn(place, EventList::When, event.When);
            addOwn(place, EventList::OnlyIf, event.OnlyIf);

            for (size_t i = 0; i < event.Do.size(); i++)
            {
                const MCEventAction& act = event.Do[i];

                if (act.Act == MCEventAct::Wake)
                {
                    addEntries({place, EventLine{EventList::Do, i}}, act.Units, MCUnitEntry::Asleep, NOT_ASLEEP);
                }
                else if (act.Act == MCEventAct::BringIn)
                {
                    addEntries({place, EventLine{EventList::Do, i}}, act.Units, MCUnitEntry::OutOfPlay, IN_PLAY);
                }
            }
        }

        void addOwn(size_t place, EventList list, const std::vector<MCEventCondition>& asks)
        {
            for (size_t i = 0; i < asks.size(); i++)
            {
                if (_mission.TimeLimit == 0 && asksTimeLeft(asks[i]))
                {
                    add(place, EventLine{list, i}, "the mission has no time limit");
                }
            }
        }

        static bool asksTimeLeft(const MCEventCondition& ask)
        {
            return ask.Ask == MCEventAsk::TimeLeft || std::ranges::any_of(ask.Among, asksTimeLeft);
        }

        /// <summary>Notes each of <paramref name="units"/> on the map that doesn't come in as <paramref name="entry"/> says.</summary>
        void addEntries(const std::pair<size_t, EventLine>& at, const std::vector<std::string>& units, int32_t entry,
                        std::string_view what)
        {
            for (const std::string& name : units)
            {
                if (const auto unit = _mission.FindUnit(name);
                    unit.has_value() && unit->get().Entry != entry &&
                    (entry != MCUnitEntry::Asleep || !MCIsBroughtInAsleep(_mission.Events, name)))
                {
                    add(at.first, at.second, std::format("{} {}", name, what));
                }
            }
        }

        void add(size_t event, std::optional<EventLine> line, std::string what)
        {
            _findings.push_back({.event = event, .line = line, .what = std::move(what)});
        }

        /// <summary>Adds what the checks found, but for lines that have a mistake in the box's own words.</summary>
        void addChecked(const std::vector<MCTextMistake>& mistakes)
        {
            const std::vector<EventFinding> own = _findings;

            for (const MCTextMistake& mistake : mistakes)
            {
                if (mistake.At.Line == NO_LINE)
                {
                    _findings.push_back({.event = std::nullopt, .line = std::nullopt, .what = mistake.What});
                    continue;
                }

                const auto event = static_cast<size_t>(mistake.At.Line);
                std::optional<EventLine> line;

                if (mistake.At.Column != NO_COLUMN)
                {
                    line = EventLine{.list = LISTS[static_cast<size_t>(mistake.At.Column / LIST_COLUMNS)],
                                     .line = static_cast<size_t>(mistake.At.Column % LIST_COLUMNS)};
                }

                const bool isSaid = std::ranges::any_of(own, [event, &line](const EventFinding& finding)
                                                        { return finding.event == event && finding.line == line; });

                if (!isSaid)
                {
                    // Each begins with its event's name.
                    const std::string start = _mission.Events[event].Name + ": ";
                    add(event, line,
                        mistake.What.starts_with(start) ? mistake.What.substr(start.size()) : mistake.What);
                }
            }
        }

        void addWarnings()
        {
            for (const std::string& warning : MCEventWarnings(_mission))
            {
                EventFinding finding{.event = std::nullopt, .line = std::nullopt, .what = warning, .isWarning = true};

                for (size_t event = 0; event < _mission.Events.size(); event++)
                {
                    const std::string name = MCMissionFields::Quoted(_mission.Events[event].Name) + " ";

                    if (warning.starts_with(name))
                    {
                        finding.event = event;
                        finding.what = "it " + warning.substr(name.size());
                        break;
                    }
                }

                _findings.push_back(std::move(finding));
            }
        }

        EditorMap& _map;
        const MCMissionSource& _mission;
        std::vector<EventFinding> _findings;
    };
}

std::vector<EventFinding> eventFindings(EditorMap& map, const MCMissionSource& mission)
{
    return Findings(map, mission).run();
}

std::string eventFindingText(const MCMissionSource& mission, const EventFinding& finding)
{
    return finding.event.has_value()
               ? std::format("{}: {}", MCMissionFields::Quoted(mission.Events[*finding.event].Name), finding.what)
               : finding.what;
}
