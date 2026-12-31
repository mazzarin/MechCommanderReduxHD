#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "EditorAction.h"
#include "EventFindings.h"
#include "EventPartEdit.h"
#include "MissionFile.h"
#include "mission/MCMissionEvents.h"
#include "mission/MCMissionSource.h"

class EditorMap;

// Port-only (Redux HD; the workspace's SPEC-mission-events.md): a mission's events as the Events box changes them, without
// its windows (EventsDialog): the list, the event picked with its three lists, and what is wrong with each. All of its texts
// are in UTF-8.

/// <summary>How often an event may happen.</summary>
enum class EventTimes : uint8_t
{
    Once,
    /// <summary>Each time that what it waits for comes to be so (MCMissionEvent::Again).</summary>
    EachTime,
    /// <summary>Over and over while that is so (MCMissionEvent::Always), a solo mission's alone.</summary>
    AllTheWhile,
};

/// <summary>A mission's events as a box changes them.</summary>
class EventsEdit
{
public:
    /// <summary>The events of <paramref name="map"/>, which stays while this does; they are changed here alone.</summary>
    explicit EventsEdit(EditorMap& map);

    const std::vector<MCMissionEvent>& events() const { return _mission.Events; }
    /// <summary>The map's mission with the events as they are now.</summary>
    const MCMissionSource& mission() const { return _mission; }
    /// <summary>Whether they aren't the map's.</summary>
    bool isChanged() const;
    /// <summary>Reads the map again, which may have changed while the box was away for a pick.</summary>
    void refresh() { check(); }
    bool canAdd() const { return events().size() < MCEventLimit::Events; }

    /// <summary>Adds an event with a name of its own and nothing in it, after <paramref name="after"/> or as the last.</summary>
    /// <returns>Its place.</returns>
    size_t add(std::optional<size_t> after);
    /// <summary>Adds a copy of <paramref name="event"/> after it, with a name of its own.</summary>
    /// <returns>Its place.</returns>
    size_t copy(size_t event);
    void remove(size_t event);
    /// <summary>Moves <paramref name="event"/> up (-1) or down (1), if it can.</summary>
    /// <returns>Its place then.</returns>
    size_t move(size_t event, int32_t step);

    /// <summary>What's wrong with <paramref name="name"/> for <paramref name="event"/>, a sentence; empty for nothing.</summary>
    std::string nameMistake(size_t event, std::string_view name) const;
    /// <summary>Gives <paramref name="event"/> a name that has nothing wrong; the events that come after it say so still.</summary>
    void rename(size_t event, const std::string& name);
    EventTimes times(size_t event) const;
    void setTimes(size_t event, EventTimes times);

    /// <summary>What <paramref name="event"/> does in short, for the list of them: the first thing, and how many more.</summary>
    std::string summary(size_t event) const;
    /// <summary>The sentences of one of an event's lists.</summary>
    std::vector<std::string> sentences(size_t event, EventList list) const;
    /// <summary>How many lines it has.</summary>
    size_t lineCount(size_t event, EventList list) const;
    /// <summary>Whether one more line fits in it.</summary>
    bool canAddLine(size_t event, EventList list) const;
    bool canEditLine(size_t event, const EventLine& at) const;
    /// <summary>The edit of <paramref name="event"/>'s <paramref name="line"/> of a list, or of a new one. It reads this edit's
    /// mission as it goes, so it can't be of one that is gone by the next line.</summary>
    EventPartEdit editLine(size_t event, EventList list, std::optional<size_t> line) const&;
    EventPartEdit editLine(size_t event, EventList list, std::optional<size_t> line) const&& = delete;
    /// <summary>Puts <paramref name="part"/> in the place of <paramref name="line"/>, or as the last.</summary>
    /// <returns>Its place.</returns>
    size_t setLine(size_t event, EventList list, std::optional<size_t> line, const EventPart& part);
    void removeLine(size_t event, const EventLine& at);
    /// <returns>Its place then.</returns>
    size_t moveLine(size_t event, const EventLine& at, int32_t step);

    /// <summary>What's wrong with them all.</summary>
    const std::vector<EventFinding>& findings() const { return _findings; }
    /// <summary>What's wrong with <paramref name="event"/>, of its line <paramref name="at"/> alone when given.</summary>
    std::vector<EventFinding> findingsOf(size_t event, const std::optional<EventLine>& at = std::nullopt) const;
    /// <summary>
    /// Why the events can't be the map's as they are: the event that has nothing to wait for or to do, which the mission's
    /// text can't have. Every other mistake may be of something that is changed elsewhere, and only stops a save.
    /// </summary>
    std::optional<EventFinding> unfinished() const;

private:
    MCMissionEvent& at(size_t event) { return _mission.Events[event]; }
    std::string freeName(std::string_view start, int32_t first) const;
    /// <summary>Reads the map's mission again with the events as they are, and finds what's wrong.</summary>
    void check();

    EditorMap& _map;
    MCMissionSource _mission;
    std::vector<EventFinding> _findings;
};

/// <summary>New events of a map's mission: those before, swapped in and out.</summary>
class EventsAction : public EditorAction
{
public:
    /// <summary>An action named <paramref name="name"/> that keeps the events <paramref name="map"/> has before the change.</summary>
    EventsAction(const std::string& name, EditorMap& map);

    bool redo() override;
    bool undo() override;

private:
    EditorMap& _map;
    std::vector<MCMissionEvent> _events;
    /// <summary>The objectives as those number them: the Objectives box changes them without a step to undo.</summary>
    NumberedObjectives _objectives;
};
