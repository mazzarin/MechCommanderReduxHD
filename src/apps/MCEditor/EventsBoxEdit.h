#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "EventPartEdit.h"
#include "FindingTone.h"
#include "MissionEventsEdit.h"

class EditorMap;

// Port-only (Redux HD; the workspace's SPEC-mission-events.md): the Events box, and the box of a condition or an action,
// apart from their windows: what they list, say and allow, and what is picked after a change. Windows' are EventsDialog and
// EventPartDialog, the other systems' window/EventBoxes.h's. Its texts are the windows' (shownText).

/// <summary>What a box says of what is in it: what is wrong, or what it comes to.</summary>
struct EventRemark
{
    CString text;
    FindingTone tone = FindingTone::Plain;
};

/// <summary>A line of the list of events, or of one of an event's.</summary>
struct EventListLine
{
    std::vector<CString> texts;
    /// <summary>Its sign: a mistake's before a warning's.</summary>
    FindingTone sign = FindingTone::Plain;
};

/// <summary>The words of one of an event's lists.</summary>
struct EventListWords
{
    EventList list;
    UINT title;
    /// <summary>What it says while it has no lines, and what the box of a line of it says over the kinds.</summary>
    UINT empty;
    UINT kinds;
};

/// <summary>An event's lists, from the top.</summary>
inline constexpr EventListWords EVENT_LISTS[] = {
    {EventList::When, IDS_EVENT_WHEN, IDS_EVENT_WHEN_NONE, IDS_EVENT_WHEN_KIND},
    {EventList::OnlyIf, IDS_EVENT_ONLY_IF, IDS_EVENT_ONLY_IF_NONE, IDS_EVENT_ONLY_IF_KIND},
    {EventList::Do, IDS_EVENT_DO, IDS_EVENT_DO_NONE, IDS_EVENT_DO_KIND}};

const EventListWords& wordsOf(EventList list);

/// <summary>The Events box: the events as it changes them, the one picked and the line picked in one of its lists.</summary>
class EventsBoxEdit
{
public:
    /// <summary>The events of <paramref name="map"/>, which stays while this does, the first picked.</summary>
    explicit EventsBoxEdit(EditorMap& map);

    /// <summary>The place of the event picked; none while there are no events.</summary>
    std::optional<size_t> event() const { return _event; }
    /// <summary>The line picked, in whichever of its lists.</summary>
    const std::optional<EventLine>& line() const { return _line; }
    void pickEvent(size_t event);
    /// <summary>Picks a line, and no other of any list.</summary>
    void pickLine(const std::optional<EventLine>& at) { _line = at; }

    /// <summary>The events: each one's name and what it does in short.</summary>
    std::vector<EventListLine> events() const;
    /// <summary>The lines of a list of the event picked, a sentence each.</summary>
    std::vector<EventListLine> lines(EventList list) const;
    /// <summary>What the list says while it has no lines: nothing without an event.</summary>
    CString emptyText(EventList list) const;

    /// <summary>The name of the event picked.</summary>
    CString name() const;
    /// <summary>
    /// Whether its name can be typed over: one with letters that aren't in Windows-1252 shows as its bytes, and what's typed
    /// among them would save them as letters of their own.
    /// </summary>
    bool canRename() const;
    /// <summary>
    /// Takes what the name's field has now, which is the event's name only once it's whole (<see cref="leaveName"/>): letter
    /// by letter it would take over whatever waits for an event of one of the names on the way.
    /// </summary>
    void typeName(const CString& typed);
    /// <summary>
    /// The keys leave the name's field: the event is given the name typed. One it can't have gives way to the one it has.
    /// </summary>
    /// <returns>Whether the box has something else to show.</returns>
    bool leaveName();
    /// <summary>Gives the event the name typed, when it can have it: for the end of the box, which leaves a mistake.</summary>
    /// <returns>Whether it has another name now.</returns>
    bool takeName();

    /// <summary>How often the event may happen (EventTimes' places), those there are for the mission, and which it is.</summary>
    std::vector<CString> timesChoices() const;
    int32_t times() const;
    void setTimes(int32_t times);

    // What can be done with what's picked, and doing it. After each the event and the line it leaves in its place are picked.

    bool canAdd() const { return _edit.canAdd(); }
    bool canCopy() const { return _event.has_value() && _edit.canAdd(); }
    /// <summary>Whether the event picked can go up (-1) or down (1).</summary>
    bool canMoveEvent(int32_t step) const;
    void add();
    void copy();
    /// <summary>Takes the event out. The one after it takes its place, picked.</summary>
    void remove();
    void moveEvent(int32_t step);

    bool canAddLine(EventList list) const;
    bool canEditLine() const;
    bool canMoveLine(int32_t step) const;
    /// <summary>Takes the line picked out. The one after it takes its place, picked.</summary>
    void removeLine();
    void moveLine(int32_t step);

    /// <summary>
    /// What the box of <paramref name="line"/> of a list, or of a new one, changes; none for one it can't.
    /// It reads this as it goes, so it can't be of one that is gone.
    /// </summary>
    std::optional<EventPartEdit> editLine(EventList list, std::optional<size_t> line) const&;
    std::optional<EventPartEdit> editLine(EventList list, std::optional<size_t> line) const&& = delete;
    /// <summary>That box is done: its line has <paramref name="part"/> now, or is as it was without one; and is picked.</summary>
    void endLine(EventList list, std::optional<size_t> line, const std::optional<EventPart>& part);
    /// <summary>Reads the map again, which may have changed while the box was away for a pick.</summary>
    void refresh() { _edit.refresh(); }

    /// <summary>
    /// What's wrong with the name typed, with the line picked, with the event or with another; nothing when all is well.
    /// </summary>
    EventRemark remark() const;

    /// <summary>Whether the events can be the map's as they are.</summary>
    bool canAccept() const { return _nameMistake.empty() && !_edit.unfinished().has_value(); }
    bool isChanged() const { return _edit.isChanged(); }
    /// <summary>Gives the map the events, one step to undo.</summary>
    /// <returns>Whether they're other events than it had.</returns>
    bool put();

private:
    /// <summary>Picks the event a change left in place; the line picked stays where the event has one there.</summary>
    void goTo(std::optional<size_t> event);
    size_t lineCount(EventList list) const;

    EditorMap& _map;
    EventsEdit _edit;
    std::optional<size_t> _event;
    std::optional<EventLine> _line;
    /// <summary>
    /// The name typed, in UTF-8, while the event has another: the field can't show every letter that a mission's text can have
    /// in a name, so the event's own stays while no one changes it.
    /// </summary>
    std::optional<std::string> _typedName;
    /// <summary>What's wrong with it.</summary>
    std::string _nameMistake;
};

/// <summary>
/// What the box of a condition or an action says: what's wrong with it, that the condition <paramref name="among"/> picked
/// among "any of these" can't be changed there, or what it comes to.
/// </summary>
EventRemark eventPartRemark(const EventPartEdit& edit, const std::optional<size_t>& among);

/// <summary>The pick tool's mode (WM_EDITOR_PICK) for setting <paramref name="id"/> of <paramref name="edit"/>.</summary>
/// <summary>The title of the box of a condition in "any of these" or "all of these".</summary>
UINT amongTitleOf(const EventPartEdit& edit);

int32_t eventPickMode(const EventPartEdit& edit, EventSettingId id);
/// <summary>Takes what was picked at <paramref name="point"/> (MapPick::point) of <paramref name="map"/> for it.</summary>
void setEventPick(EventPartEdit& edit, EventSettingId id, const EditorMap& map, const POINT& point);
