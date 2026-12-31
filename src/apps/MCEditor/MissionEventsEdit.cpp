#include "stdafx.h"
#include "MissionEventsEdit.h"
#include "EditorMap.h"
#include "MissionFile.h"
#include "platform/MCWindows1252.h"

#include <algorithm>
#include <format>
#include <iterator>
#include <type_traits>
#include <utility>

namespace
{
    /// <summary>What a new event is called, with a number.</summary>
    constexpr std::string_view NEW_NAME = "event";
    /// <summary>What the list of events says of one that does nothing.</summary>
    constexpr std::string_view NOTHING = "Nothing yet";

    /// <summary>Whether one of <paramref name="asks"/> waits for event <paramref name="name"/>.</summary>
    bool waitsFor(const std::vector<MCEventCondition>& asks, const std::string& name)
    {
        return std::ranges::any_of(
            asks, [&name](const MCEventCondition& ask)
            { return (ask.Ask == MCEventAsk::After && ask.Event == name) || waitsFor(ask.Among, name); });
    }

    /// <summary>The conditions of <paramref name="asks"/> that come after event <paramref name="from"/> come after <paramref name="to"/>.</summary>
    void renameAfter(std::vector<MCEventCondition>& asks, const std::string& from, const std::string& to)
    {
        for (MCEventCondition& ask : asks)
        {
            if (ask.Ask == MCEventAsk::After && ask.Event == from)
            {
                ask.Event = to;
            }

            renameAfter(ask.Among, from, to);
        }
    }

    /// <summary>Calls <paramref name="change"/> with one of an event's lists, whose lines are of its own type.</summary>
    template <typename T, typename Change> decltype(auto) withList(T& event, EventList list, Change&& change)
    {
        switch (list)
        {
            case EventList::When:
                return change(event.When);
            case EventList::OnlyIf:
                return change(event.OnlyIf);
            default:
                return change(event.Do);
        }
    }

    template <typename T> size_t moved(std::vector<T>& all, size_t place, int32_t step)
    {
        const auto to = static_cast<std::ptrdiff_t>(place) + step;

        if (to < 0 || to >= static_cast<std::ptrdiff_t>(all.size()))
        {
            return place;
        }

        std::swap(all[place], all[static_cast<size_t>(to)]);
        return static_cast<size_t>(to);
    }

    /// <summary>The mission of <paramref name="map"/> as it would be with <paramref name="events"/>.</summary>
    MCMissionSource missionWith(EditorMap& map, std::vector<MCMissionEvent> events)
    {
        // The buildings the events name have a part in it, so it's read with them on the map.
        std::swap(map.events, events);
        MCMissionSource mission = missionOf(map);
        std::swap(map.events, events);
        return mission;
    }
}

EventsEdit::EventsEdit(EditorMap& map) : _map(map), _mission(missionOf(map))
{
    check();
}

bool EventsEdit::isChanged() const
{
    return _mission.Events != _map.events;
}

std::string EventsEdit::freeName(std::string_view start, int32_t first) const
{
    // Every name is of the game's own letters, a byte each here: a long one is cut by whole letters.
    std::string letters = MCWindows1252::BytesOf(start).value_or(std::string(NEW_NAME));

    for (int32_t number = first;; number++)
    {
        const std::string tail = std::format(" {}", number);

        while (letters.size() + tail.size() > MCMissionLimit::Name)
        {
            letters.pop_back();
        }

        const std::string name = MCWindows1252::Utf8Of(letters) + tail;
        // A name some event still waits for, though its own is gone, isn't given to another.
        const auto isTaken = [&name](const MCMissionEvent& event)
        { return event.Name == name || waitsFor(event.When, name) || waitsFor(event.OnlyIf, name); };

        if (std::ranges::none_of(events(), isTaken))
        {
            return name;
        }
    }
}

size_t EventsEdit::add(std::optional<size_t> after)
{
    const size_t place = after.has_value() ? *after + 1 : events().size();
    _mission.Events.insert(_mission.Events.begin() + static_cast<std::ptrdiff_t>(place),
                           MCMissionEvent{.Name = freeName(NEW_NAME, static_cast<int32_t>(events().size()) + 1)});
    check();
    return place;
}

size_t EventsEdit::copy(size_t event)
{
    MCMissionEvent copied = events()[event];
    copied.Name = freeName(copied.Name, 2);
    _mission.Events.insert(_mission.Events.begin() + static_cast<std::ptrdiff_t>(event) + 1, std::move(copied));
    check();
    return event + 1;
}

void EventsEdit::remove(size_t event)
{
    _mission.Events.erase(_mission.Events.begin() + static_cast<std::ptrdiff_t>(event));
    check();
}

size_t EventsEdit::move(size_t event, int32_t step)
{
    const size_t place = moved(_mission.Events, event, step);
    check();
    return place;
}

std::string EventsEdit::nameMistake(size_t event, std::string_view name) const
{
    if (name.empty())
    {
        return "Give the event a name.";
    }

    if (MCWindows1252::LengthOf(name) > MCMissionLimit::Name)
    {
        return "The name is too long.";
    }

    const auto same = std::ranges::find(events(), name, &MCMissionEvent::Name);
    return same != events().end() && static_cast<size_t>(same - events().begin()) != event
               ? "Another event has this name."
               : std::string();
}

void EventsEdit::rename(size_t event, const std::string& name)
{
    const std::string before = std::exchange(at(event).Name, name);

    for (MCMissionEvent& other : _mission.Events)
    {
        renameAfter(other.When, before, name);
        renameAfter(other.OnlyIf, before, name);
    }

    check();
}

EventTimes EventsEdit::times(size_t event) const
{
    const MCMissionEvent& one = events()[event];
    return one.Always ? EventTimes::AllTheWhile : one.Again ? EventTimes::EachTime : EventTimes::Once;
}

void EventsEdit::setTimes(size_t event, EventTimes times)
{
    at(event).Again = times == EventTimes::EachTime;
    at(event).Always = times == EventTimes::AllTheWhile;
    check();
}

std::string EventsEdit::summary(size_t event) const
{
    const std::vector<std::string> does = sentences(event, EventList::Do);
    return does.empty()       ? std::string(NOTHING)
           : does.size() == 1 ? does.front()
                              : std::format("{} (and {} more)", does.front(), does.size() - 1);
}

std::vector<std::string> EventsEdit::sentences(size_t event, EventList list) const
{
    std::vector<std::string> said;
    withList(events()[event], list,
             [this, &said](const auto& lines)
             {
                 std::ranges::transform(lines, std::back_inserter(said),
                                        [this](const auto& line) { return eventPartSentence(line, _mission); });
             });
    return said;
}

size_t EventsEdit::lineCount(size_t event, EventList list) const
{
    return withList(events()[event], list, [](const auto& lines) { return lines.size(); });
}

bool EventsEdit::canAddLine(size_t event, EventList list) const
{
    return lineCount(event, list) < (list == EventList::Do ? MCEventLimit::Actions : MCEventLimit::Conditions);
}

bool EventsEdit::canEditLine(size_t event, const EventLine& at) const
{
    return withList(events()[event], at.list,
                    [this, event, &at](const auto& lines)
                    {
                        return at.line < lines.size() &&
                               EventPartEdit::canEdit(lines[at.line], {.list = at.list, .event = event});
                    });
}

EventPartEdit EventsEdit::editLine(size_t event, EventList list, std::optional<size_t> line) const&
{
    std::optional<EventPart> part;

    if (line.has_value())
    {
        part = withList(events()[event], list, [&line](const auto& lines) { return EventPart(lines[*line]); });
    }

    return EventPartEdit(_map, _mission, {.list = list, .event = event}, std::move(part));
}

size_t EventsEdit::setLine(size_t event, EventList list, std::optional<size_t> line, const EventPart& part)
{
    const size_t place = withList(at(event), list,
                                  [&line, &part](auto& lines)
                                  {
                                      const auto& one =
                                          std::get<typename std::remove_cvref_t<decltype(lines)>::value_type>(part);

                                      if (line.has_value())
                                      {
                                          lines[*line] = one;
                                          return *line;
                                      }

                                      lines.push_back(one);
                                      return lines.size() - 1;
                                  });
    check();
    return place;
}

void EventsEdit::removeLine(size_t event, const EventLine& at)
{
    withList(this->at(event), at.list,
             [&at](auto& lines) { lines.erase(lines.begin() + static_cast<std::ptrdiff_t>(at.line)); });
    check();
}

size_t EventsEdit::moveLine(size_t event, const EventLine& at, int32_t step)
{
    const size_t place =
        withList(this->at(event), at.list, [&at, step](auto& lines) { return moved(lines, at.line, step); });
    check();
    return place;
}

std::vector<EventFinding> EventsEdit::findingsOf(size_t event, const std::optional<EventLine>& at) const
{
    std::vector<EventFinding> found;
    std::ranges::copy_if(_findings, std::back_inserter(found), [event, &at](const EventFinding& finding)
                         { return finding.event == event && (!at.has_value() || finding.line == at); });
    return found;
}

std::optional<EventFinding> EventsEdit::unfinished() const
{
    const auto found =
        std::ranges::find_if(_findings,
                             [this](const EventFinding& finding)
                             {
                                 return finding.event.has_value() && !finding.line.has_value() &&
                                        (events()[*finding.event].When.empty() || events()[*finding.event].Do.empty());
                             });
    return found != _findings.end() ? std::optional(*found) : std::nullopt;
}

void EventsEdit::check()
{
    _mission = missionWith(_map, _mission.Events);
    _findings = eventFindings(_map, _mission);
}

EventsAction::EventsAction(const std::string& name, EditorMap& map)
    : EditorAction(name), _map(map), _events(map.events), _objectives(numberedObjectives(map))
{
}

bool EventsAction::redo()
{
    NumberedObjectives now = numberedObjectives(_map);
    std::swap(_map.events, _events);
    renumberObjectives(_map, _objectives);
    _objectives = std::move(now);
    return true;
}

bool EventsAction::undo()
{
    return redo();
}
