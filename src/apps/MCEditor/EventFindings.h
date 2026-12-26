#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "mission/MCMissionSource.h"

class EditorMap;

// Port-only (Redux HD; the workspace's SPEC-mission-events.md): what is wrong with a mission's events, each by its event and
// line, in words for a map maker who changes them in the Events box (EventsDialog) and has never seen the mission's text.

/// <summary>An event's lists.</summary>
enum class EventList : int32_t
{
    When,
    OnlyIf,
    Do,
};

/// <summary>A condition or an action of an event: its list and its place in it.</summary>
struct EventLine
{
    EventList list = EventList::When;
    size_t line = 0;

    bool operator==(const EventLine&) const = default;
};

/// <summary>Something wrong with a mission's events.</summary>
struct EventFinding
{
    /// <summary>The event's place; none for what no event of them all does.</summary>
    std::optional<size_t> event;
    /// <summary>Its line; none for what is of the whole event.</summary>
    std::optional<EventLine> line;
    /// <summary>What's wrong, in UTF-8: without a capital or a full stop, as a part of a sentence may be.</summary>
    std::string what;
    /// <summary>It will never come to anything, but is saved and played as it is; else it stops a save.</summary>
    bool isWarning = false;
};

/// <summary>What is wrong with a unit an event would wake, and with one it would bring in, after its name.</summary>
inline constexpr std::string_view NOT_ASLEEP = "isn't asleep: choose Asleep until woken in its settings";
inline constexpr std::string_view IN_PLAY = "is in play without it: choose Out of play in its settings";

/// <summary>
/// What is wrong with the events of <paramref name="mission"/>, read off <paramref name="map"/> (missionOf) with the events
/// it has or those a box is changing: the mistakes in the events' order, then the warnings.
/// </summary>
std::vector<EventFinding> eventFindings(EditorMap& map, const MCMissionSource& mission);

/// <summary>The event of <paramref name="mission"/> a finding is about, before what's wrong: "\"the tower falls\": ...".</summary>
std::string eventFindingText(const MCMissionSource& mission, const EventFinding& finding);
