#include "stdafx.h"
#include "EventsBoxEdit.h"

#include "EditorMap.h"
#include "EditorText.h"
#include "MapPickTool.h"
#include "MissionForceEdit.h"
#include "UndoList.h"

#include <algorithm>
#include <utility>

namespace
{
    FindingTone toneOf(const EventFinding& finding)
    {
        return finding.isWarning ? FindingTone::Warning : FindingTone::Mistake;
    }

    FindingTone signOf(const std::vector<EventFinding>& findings)
    {
        return findings.empty()                                                   ? FindingTone::Plain
               : std::ranges::contains(findings, false, &EventFinding::isWarning) ? FindingTone::Mistake
                                                                                  : FindingTone::Warning;
    }

    /// <summary>Whether what is at <paramref name="place"/> of <paramref name="count"/> can go <paramref name="step"/> on.</summary>
    bool canMove(size_t place, int32_t step, size_t count)
    {
        return step < 0 ? place > 0 : place + 1 < count;
    }

    /// <summary>What takes the place of one taken out: the one after it, or the last; none when none is left.</summary>
    std::optional<size_t> nextOf(size_t removed, size_t left)
    {
        return left == 0 ? std::nullopt : std::optional((std::min)(removed, left - 1));
    }
}

const EventListWords& wordsOf(EventList list)
{
    return *std::ranges::find(EVENT_LISTS, list, &EventListWords::list);
}

EventsBoxEdit::EventsBoxEdit(EditorMap& map)
    : _map(map), _edit(map), _event(_edit.events().empty() ? std::nullopt : std::optional(size_t{0}))
{
}

void EventsBoxEdit::goTo(std::optional<size_t> event)
{
    _event = event;
    _typedName.reset();
    _nameMistake.clear();

    if (_line.has_value() && _line->line >= lineCount(_line->list))
    {
        _line.reset();
    }
}

void EventsBoxEdit::pickEvent(size_t event)
{
    _line.reset();
    goTo(event);
}

size_t EventsBoxEdit::lineCount(EventList list) const
{
    return _event.has_value() ? _edit.lineCount(*_event, list) : 0;
}

std::vector<EventListLine> EventsBoxEdit::events() const
{
    std::vector<EventListLine> events;

    for (size_t event = 0; event < _edit.events().size(); event++)
    {
        events.push_back({.texts = {shownText(_edit.events()[event].Name), shownText(_edit.summary(event))},
                          .sign = signOf(_edit.findingsOf(event))});
    }

    return events;
}

std::vector<EventListLine> EventsBoxEdit::lines(EventList list) const
{
    std::vector<EventListLine> lines;

    if (_event.has_value())
    {
        for (const std::string& sentence : _edit.sentences(*_event, list))
        {
            const EventLine at{.list = list, .line = lines.size()};
            lines.push_back({.texts = {shownText(sentence)}, .sign = signOf(_edit.findingsOf(*_event, at))});
        }
    }

    return lines;
}

CString EventsBoxEdit::emptyText(EventList list) const
{
    return _event.has_value() ? resourceText(wordsOf(list).empty) : CString();
}

CString EventsBoxEdit::name() const
{
    return _event.has_value() ? shownText(_edit.events()[*_event].Name) : CString();
}

bool EventsBoxEdit::canRename() const
{
    return _event.has_value() && MCWindows1252::BytesOf(_edit.events()[*_event].Name).has_value();
}

void EventsBoxEdit::typeName(const CString& typed)
{
    if (!_event.has_value())
    {
        return;
    }

    _typedName = typed != name() ? std::optional(MCWindows1252::Utf8Of(typed.GetString())) : std::nullopt;
    _nameMistake = _typedName.has_value() ? _edit.nameMistake(*_event, *_typedName) : std::string();
}

bool EventsBoxEdit::takeName()
{
    if (!_typedName.has_value() || !_nameMistake.empty())
    {
        return false;
    }

    _edit.rename(*_event, *_typedName);
    _typedName.reset();
    return true;
}

bool EventsBoxEdit::leaveName()
{
    if (_nameMistake.empty())
    {
        return takeName();
    }

    _typedName.reset();
    _nameMistake.clear();
    return true;
}

std::vector<CString> EventsBoxEdit::timesChoices() const
{
    std::vector<CString> choices = {resourceText(IDS_EVENT_ONCE), resourceText(IDS_EVENT_EACH_TIME)};

    // A match's games follow the host's, which such an event was not made for.
    if (!_map.isMatchMap())
    {
        choices.push_back(resourceText(IDS_EVENT_ALL_THE_WHILE));
    }

    return choices;
}

int32_t EventsBoxEdit::times() const
{
    return _event.has_value() ? static_cast<int32_t>(_edit.times(*_event)) : 0;
}

void EventsBoxEdit::setTimes(int32_t times)
{
    if (_event.has_value() && times >= 0)
    {
        _edit.setTimes(*_event, static_cast<EventTimes>(times));
    }
}

bool EventsBoxEdit::canMoveEvent(int32_t step) const
{
    return _event.has_value() && canMove(*_event, step, _edit.events().size());
}

void EventsBoxEdit::add()
{
    if (canAdd())
    {
        goTo(_edit.add(_event));
    }
}

void EventsBoxEdit::copy()
{
    if (canCopy())
    {
        goTo(_edit.copy(*_event));
    }
}

void EventsBoxEdit::remove()
{
    if (_event.has_value())
    {
        const size_t event = *_event;
        _edit.remove(event);
        goTo(nextOf(event, _edit.events().size()));
    }
}

void EventsBoxEdit::moveEvent(int32_t step)
{
    if (_event.has_value())
    {
        goTo(_edit.move(*_event, step));
    }
}

bool EventsBoxEdit::canAddLine(EventList list) const
{
    return _event.has_value() && _edit.canAddLine(*_event, list);
}

bool EventsBoxEdit::canEditLine() const
{
    return _line.has_value() && _edit.canEditLine(*_event, *_line);
}

bool EventsBoxEdit::canMoveLine(int32_t step) const
{
    return _line.has_value() && canMove(_line->line, step, lineCount(_line->list));
}

void EventsBoxEdit::removeLine()
{
    if (!_line.has_value())
    {
        return;
    }

    const EventLine at = *_line;
    _edit.removeLine(*_event, at);
    const std::optional<size_t> next = nextOf(at.line, lineCount(at.list));
    pickLine(next.has_value() ? std::optional(EventLine{.list = at.list, .line = *next}) : std::nullopt);
}

void EventsBoxEdit::moveLine(int32_t step)
{
    if (_line.has_value())
    {
        _line->line = _edit.moveLine(*_event, *_line, step);
    }
}

std::optional<EventPartEdit> EventsBoxEdit::editLine(EventList list, std::optional<size_t> line) const&
{
    const bool isEdited = line.has_value()
                              ? _event.has_value() && _edit.canEditLine(*_event, {.list = list, .line = *line})
                              : canAddLine(list);
    return isEdited ? std::optional(_edit.editLine(*_event, list, line)) : std::nullopt;
}

void EventsBoxEdit::endLine(EventList list, std::optional<size_t> line, const std::optional<EventPart>& part)
{
    if (part.has_value())
    {
        line = _edit.setLine(*_event, list, line, *part);
    }

    pickLine(line.has_value() ? std::optional(EventLine{.list = list, .line = *line}) : std::nullopt);
}

EventRemark EventsBoxEdit::remark() const
{
    if (!_nameMistake.empty())
    {
        return {.text = shownText(_nameMistake), .tone = FindingTone::Mistake};
    }

    if (_event.has_value())
    {
        std::vector<EventFinding> found =
            _line.has_value() ? _edit.findingsOf(*_event, _line) : std::vector<EventFinding>();

        if (found.empty() && _line.has_value() && !canEditLine())
        {
            return {.text = resourceText(IDS_EVENT_IN_TEXT)};
        }

        // What's wrong with the line picked, else with any of the event's.
        if (found.empty())
        {
            found = _edit.findingsOf(*_event);
        }

        if (!found.empty())
        {
            return {.text = shownText(sentenceOf(found.front().what)), .tone = toneOf(found.front())};
        }
    }

    // Else with another: first the one that keeps OK from being pressed.
    std::optional<EventFinding> other = _edit.unfinished();

    if (!other.has_value() && !_edit.findings().empty())
    {
        other = _edit.findings().front();
    }

    return other.has_value() ? EventRemark{.text = shownText(sentenceOf(eventFindingText(_edit.mission(), *other))),
                                           .tone = toneOf(*other)}
                             : EventRemark();
}

bool EventsBoxEdit::put()
{
    if (!_edit.isChanged())
    {
        return false;
    }

    auto action = std::make_unique<EventsAction>(resourceText(IDS_EVENTS).GetString(), _map);
    _map.events = _edit.events();
    undoList->push(action.release());
    return true;
}

EventRemark eventPartRemark(const EventPartEdit& edit, const std::optional<size_t>& among)
{
    if (const std::string mistake = edit.mistake(); !mistake.empty())
    {
        return {.text = shownText(mistake), .tone = FindingTone::Mistake};
    }

    return {.text = among.has_value() && !edit.canEditAmong(*among) ? resourceText(IDS_EVENT_IN_TEXT)
                                                                    : shownText(sentenceOf(edit.sentence()))};
}

UINT amongTitleOf(const EventPartEdit& edit)
{
    const std::vector<std::string_view> kinds = edit.kinds();
    return edit.kind() < kinds.size() && kinds[edit.kind()].starts_with("All") ? IDS_EVENT_ALL_OF : IDS_EVENT_ANY_OF;
}

int32_t eventPickMode(const EventPartEdit& edit, EventSettingId id)
{
    const std::vector<EventSetting> settings = edit.settings();
    const auto setting = std::ranges::find(settings, id, &EventSetting::id);

    switch (setting != settings.end() ? setting->pick : EventPick::None)
    {
        case EventPick::Building:
            return PICK_STRUCTURE;
        case EventPick::BuildingOrWall:
            return PICK_STRUCTURE | (PICK_DESTROYABLE | PICK_WALLS) << PICK_FILTER_SHIFT;
        case EventPick::Capturable:
            return PICK_STRUCTURE | PICK_CAPTURABLE << PICK_FILTER_SHIFT;
        case EventPick::Prize:
            return PICK_UNIT_OR_STRUCTURE | PICK_CAPTURABLE << PICK_FILTER_SHIFT;
        case EventPick::Unit:
            return PICK_UNIT;
        default:
            return PICK_LOCATION;
    }
}

void setEventPick(EventPartEdit& edit, EventSettingId id, const EditorMap& map, const POINT& point)
{
    MCMapCell cell{.Col = point.x, .Row = point.y};

    if (eventPickMode(edit, id) == PICK_LOCATION)
    {
        map.worldToCell(point.x, point.y, &cell.Col, &cell.Row);
    }

    edit.setPicked(id, cell);
}
