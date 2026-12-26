#include "stdafx.h"
#include "EventsDialog.h"

#include "DialogLayout.h"
#include "EditorIcons.h"
#include "EditorMap.h"
#include "EditorText.h"
#include "EventPartDialog.h"
#include "MapPickTool.h"
#include "MissionForceEdit.h"
#include "UndoList.h"
#include "mission/MCMissionSource.h"
#include "resource.h"

#include <algorithm>
#include <utility>

namespace
{
    constexpr UINT WM_OPEN_DRAFT = WM_APP + 1;

    constexpr SearchList::Column EVENT_COLUMNS[] = {{.title = 0, .share = 2}, {.title = 0, .share = 3}};
    constexpr SearchList::Column LINE_COLUMNS[] = {{.title = 0, .share = 1}};
    /// <summary>The signs (makeFindingIcons).</summary>
    constexpr int MISTAKE_SIGN = 0;
    constexpr int WARNING_SIGN = 1;

    /// <summary>The filter of a pick (the high word of its mode).</summary>
    constexpr int PICK_FILTER_SHIFT = 16;

    /// <summary>The pick tool's mode (WM_EDITOR_PICK) for setting <paramref name="id"/> of <paramref name="edit"/>.</summary>
    int32_t pickModeOf(const EventPartEdit& edit, EventSettingId id)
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
            case EventPick::Unit:
                return PICK_UNIT;
            default:
                return PICK_LOCATION;
        }
    }

    /// <summary>What the lists' controls are for, in their order.</summary>
    struct ListControls
    {
        EventList list;
        UINT add;
        UINT title;
        UINT empty;
    };

    constexpr ListControls LIST_CONTROLS[] = {
        {EventList::When, IDC_EVENT_WHEN_ADD, IDS_EVENT_WHEN, IDS_EVENT_WHEN_NONE},
        {EventList::OnlyIf, IDC_EVENT_ONLY_IF_ADD, IDS_EVENT_ONLY_IF, IDS_EVENT_ONLY_IF_NONE},
        {EventList::Do, IDC_EVENT_DO_ADD, IDS_EVENT_DO, IDS_EVENT_DO_NONE}};
}

EventsDialog::EventsDialog(EditorMap& map, CWnd* pParent) : CDialog(IDD, pParent), _map(map), _edit(map)
{
    makeFindingIcons(_signs);
}

EventsDialog::~EventsDialog() = default;

BEGIN_MESSAGE_MAP(EventsDialog, CDialog)
ON_WM_DESTROY()
ON_NOTIFY(LVN_ITEMCHANGED, IDC_EVENT_LIST, &EventsDialog::OnEventPicked)
ON_NOTIFY(NM_CLICK, IDC_EVENT_LIST, &EventsDialog::OnEventsClicked)
ON_NOTIFY(NM_DBLCLK, IDC_EVENT_LIST, &EventsDialog::OnEventDoubleClicked)
ON_NOTIFY(LVN_KEYDOWN, IDC_EVENT_LIST, &EventsDialog::OnEventKey)
ON_BN_CLICKED(IDC_EVENT_ADD, &EventsDialog::OnAdd)
ON_BN_CLICKED(IDC_EVENT_COPY, &EventsDialog::OnCopy)
ON_BN_CLICKED(IDC_EVENT_DELETE, &EventsDialog::OnDelete)
ON_BN_CLICKED(IDC_EVENT_UP, &EventsDialog::OnUp)
ON_BN_CLICKED(IDC_EVENT_DOWN, &EventsDialog::OnDown)
ON_EN_CHANGE(IDC_EVENT_NAME, &EventsDialog::OnNameChanged)
ON_EN_KILLFOCUS(IDC_EVENT_NAME, &EventsDialog::OnNameLeft)
ON_BN_CLICKED(IDC_EVENT_AGAIN, &EventsDialog::OnAgain)
ON_NOTIFY_RANGE(LVN_ITEMCHANGED, IDC_EVENT_WHEN_LIST, IDC_EVENT_DO_LIST, &EventsDialog::OnLinePicked)
ON_NOTIFY_RANGE(NM_DBLCLK, IDC_EVENT_WHEN_LIST, IDC_EVENT_DO_LIST, &EventsDialog::OnLineDoubleClicked)
ON_NOTIFY_RANGE(LVN_KEYDOWN, IDC_EVENT_WHEN_LIST, IDC_EVENT_DO_LIST, &EventsDialog::OnLineKey)
ON_COMMAND_RANGE(IDC_EVENT_WHEN_ADD, IDC_EVENT_DO_ADD, &EventsDialog::OnAddLine)
ON_BN_CLICKED(IDC_EVENT_LINE_EDIT, &EventsDialog::OnEditLine)
ON_BN_CLICKED(IDC_EVENT_LINE_REMOVE, &EventsDialog::OnRemoveLine)
ON_BN_CLICKED(IDC_EVENT_LINE_UP, &EventsDialog::OnLineUp)
ON_BN_CLICKED(IDC_EVENT_LINE_DOWN, &EventsDialog::OnLineDown)
ON_MESSAGE(WM_EDITOR_PICKED, &EventsDialog::OnPicked)
ON_MESSAGE(WM_EDITOR_PICK_LEFT, &EventsDialog::OnPickLeft)
ON_MESSAGE(WM_OPEN_DRAFT, &EventsDialog::OnOpenDraft)
END_MESSAGE_MAP()

void EventsDialog::DoDataExchange(CDataExchange* pDX)
{
    DDX_Control(pDX, IDC_EVENT_LIST, _events);
    DDX_Control(pDX, IDC_EVENT_WHEN_LIST, listOf(EventList::When));
    DDX_Control(pDX, IDC_EVENT_ONLY_IF_LIST, listOf(EventList::OnlyIf));
    DDX_Control(pDX, IDC_EVENT_DO_LIST, listOf(EventList::Do));
    DDX_Control(pDX, IDC_EVENT_NAME, _name);
    DDX_Control(pDX, IDC_EVENT_FINDING, _finding);
}

BOOL EventsDialog::OnInitDialog()
{
    CDialog::OnInitDialog();
    _name.SetLimitText(static_cast<UINT>(MCMissionLimit::Name));
    _events.SetImageList(&_signs, LVSIL_SMALL);
    _events.start(EVENT_COLUMNS);
    _events.setEmptyText(resourceText(IDS_EVENTS_NONE));

    for (const ListControls& controls : LIST_CONTROLS)
    {
        SearchList& list = listOf(controls.list);
        list.SetImageList(&_signs, LVSIL_SMALL);
        list.start(LINE_COLUMNS);
    }

    showEvents(_edit.events().empty() ? std::nullopt : std::optional(size_t{0}));
    holdEditor(true);
    // The first thing to do: the list, or adding to an empty one.
    CWnd* const first = _edit.events().empty() ? GetDlgItem(IDC_EVENT_ADD) : &_events;
    GotoDlgCtrl(first);
    return FALSE;
}

BOOL EventsDialog::PreTranslateMessage(MSG* pMsg)
{
    // A name typed, what sets the event off is next.
    if (pMsg->message == WM_KEYDOWN && pMsg->wParam == VK_RETURN && pMsg->hwnd == _name.m_hWnd)
    {
        GotoDlgCtrl(&listOf(EventList::When));
        return TRUE;
    }

    // Enter does what a double-click does, rather than closing the box.
    if (_events.isEnter(*pMsg))
    {
        if (_event.has_value())
        {
            GotoDlgCtrl(&_name);
        }

        return TRUE;
    }

    for (const ListControls& controls : LIST_CONTROLS)
    {
        if (listOf(controls.list).isEnter(*pMsg))
        {
            openLine(controls.list, listOf(controls.list).picked());
            return TRUE;
        }
    }

    return CDialog::PreTranslateMessage(pMsg);
}

int EventsDialog::iconOf(const std::vector<EventFinding>& findings)
{
    return findings.empty()                                                   ? I_IMAGENONE
           : std::ranges::contains(findings, false, &EventFinding::isWarning) ? MISTAKE_SIGN
                                                                              : WARNING_SIGN;
}

std::optional<EventLine> EventsDialog::pickedLine() const
{
    for (const ListControls& controls : LIST_CONTROLS)
    {
        if (const std::optional<size_t> line = _lines[static_cast<size_t>(controls.list)].picked(); line.has_value())
        {
            return EventLine{.list = controls.list, .line = *line};
        }
    }

    return std::nullopt;
}

void EventsDialog::pickLine(const std::optional<EventLine>& at)
{
    const bool wasShowing = std::exchange(_isShowing, true);

    for (const ListControls& controls : LIST_CONTROLS)
    {
        SearchList& list = listOf(controls.list);

        if (at.has_value() && at->list == controls.list)
        {
            list.pick(at->line);
        }
        else
        {
            list.pickNone();
        }
    }

    _isShowing = wasShowing;
    showState();
}

void EventsDialog::showEvents(std::optional<size_t> event)
{
    _event = event;
    showLines();

    if (event.has_value())
    {
        const bool wasShowing = std::exchange(_isShowing, true);
        _events.pick(*event);
        _isShowing = wasShowing;
    }

    showEvent();
}

void EventsDialog::showLines()
{
    const bool wasShowing = std::exchange(_isShowing, true);
    std::vector<SearchList::Line> events;

    for (size_t event = 0; event < _edit.events().size(); event++)
    {
        events.push_back({.key = event,
                          .texts = {shownText(_edit.events()[event].Name), shownText(_edit.summary(event))},
                          .kind = {},
                          .icon = iconOf(_edit.findingsOf(event))});
    }

    _events.setLines(std::move(events));

    for (const ListControls& controls : LIST_CONTROLS)
    {
        std::vector<SearchList::Line> lines;

        if (_event.has_value())
        {
            for (const std::string& sentence : _edit.sentences(*_event, controls.list))
            {
                const EventLine at{.list = controls.list, .line = lines.size()};
                lines.push_back({.key = at.line,
                                 .texts = {shownText(sentence)},
                                 .kind = {},
                                 .icon = iconOf(_edit.findingsOf(*_event, at))});
            }
        }

        listOf(controls.list).setEmptyText(_event.has_value() ? resourceText(controls.empty) : CString());
        listOf(controls.list).setLines(std::move(lines));
    }

    _isShowing = wasShowing;
}

void EventsDialog::showEvent()
{
    const bool wasShowing = std::exchange(_isShowing, true);
    _nameMistake.clear();
    const std::string name = _event.has_value() ? _edit.events()[*_event].Name : std::string();
    SetDlgItemText(IDC_EVENT_NAME, shownText(name));
    _name.GetWindowText(_shownName);
    // A name with letters that aren't in Windows-1252 shows as its bytes: what's typed among them would save them as
    // letters of their own.
    _name.SetReadOnly(MCWindows1252::BytesOf(name).has_value() ? FALSE : TRUE);
    CheckDlgButton(IDC_EVENT_AGAIN, _event.has_value() && _edit.events()[*_event].Again ? BST_CHECKED : BST_UNCHECKED);
    _isShowing = wasShowing;
    showState();
}

void EventsDialog::showState()
{
    using DialogLayout::enableButton;
    const size_t count = _edit.events().size();
    const std::optional<EventLine> at = pickedLine();
    enableButton(*this, IDC_EVENT_ADD, _edit.canAdd(), _events);
    enableButton(*this, IDC_EVENT_COPY, _event.has_value() && _edit.canAdd(), _events);
    enableButton(*this, IDC_EVENT_DELETE, _event.has_value(), _events);
    enableButton(*this, IDC_EVENT_UP, _event.has_value() && *_event > 0, _events);
    enableButton(*this, IDC_EVENT_DOWN, _event.has_value() && *_event + 1 < count, _events);
    _name.EnableWindow(_event.has_value() ? TRUE : FALSE);
    GetDlgItem(IDC_EVENT_AGAIN)->EnableWindow(_event.has_value() ? TRUE : FALSE);

    for (const ListControls& controls : LIST_CONTROLS)
    {
        enableButton(*this, static_cast<int>(controls.add),
                     _event.has_value() && _edit.canAddLine(*_event, controls.list), listOf(controls.list));
    }

    SearchList& used = listOf(at.has_value() ? at->list : EventList::When);
    const size_t lines = static_cast<size_t>(used.GetItemCount());
    enableButton(*this, IDC_EVENT_LINE_EDIT, at.has_value() && _edit.canEditLine(*_event, *at), used);
    enableButton(*this, IDC_EVENT_LINE_REMOVE, at.has_value(), used);
    enableButton(*this, IDC_EVENT_LINE_UP, at.has_value() && at->line > 0, used);
    enableButton(*this, IDC_EVENT_LINE_DOWN, at.has_value() && at->line + 1 < lines, used);
    showFinding();
    enableButton(*this, IDOK, _nameMistake.empty() && !_edit.unfinished().has_value(), _events);
}

void EventsDialog::showFinding()
{
    const auto show = [this](const std::string& what, bool isWarning)
    { _finding.show(shownText(what), isWarning ? FindingText::Tone::Warning : FindingText::Tone::Mistake); };

    if (!_nameMistake.empty())
    {
        show(_nameMistake, false);
        return;
    }

    if (_event.has_value())
    {
        const std::optional<EventLine> at = pickedLine();
        std::vector<EventFinding> found = at.has_value() ? _edit.findingsOf(*_event, at) : std::vector<EventFinding>();

        if (found.empty() && at.has_value() && !_edit.canEditLine(*_event, *at))
        {
            _finding.show(resourceText(IDS_EVENT_IN_TEXT), FindingText::Tone::Plain);
            return;
        }

        // What's wrong with the line picked, else with any of the event's.
        if (found.empty())
        {
            found = _edit.findingsOf(*_event);
        }

        if (!found.empty())
        {
            show(sentenceOf(found.front().what), found.front().isWarning);
            return;
        }
    }

    // Else with another: first the one that keeps OK from being pressed.
    std::optional<EventFinding> other = _edit.unfinished();

    if (!other.has_value() && !_edit.findings().empty())
    {
        other = _edit.findings().front();
    }

    if (other.has_value())
    {
        show(sentenceOf(eventFindingText(_edit.mission(), *other)), other->isWarning);
    }
    else
    {
        _finding.show(CString(), FindingText::Tone::Plain);
    }
}

void EventsDialog::OnEventPicked(NMHDR* pNMHDR, LRESULT* pResult)
{
    const auto& change = *reinterpret_cast<const NMLISTVIEW*>(pNMHDR);

    // One picked no more is followed by the one picked, or by a click that picks it again.
    if (!_isShowing && SearchList::isPickChanged(pNMHDR) && (change.uNewState & LVIS_SELECTED) != 0)
    {
        _event = _events.picked();
        pickLine(std::nullopt);
        showLines();
        showEvent();
    }

    *pResult = 0;
}

void EventsDialog::OnEventsClicked([[maybe_unused]] NMHDR* pNMHDR, LRESULT* pResult)
{
    if (_event.has_value() && !_events.picked().has_value())
    {
        const bool wasShowing = std::exchange(_isShowing, true);
        _events.pick(*_event);
        _isShowing = wasShowing;
    }

    *pResult = 0;
}

void EventsDialog::OnEventDoubleClicked([[maybe_unused]] NMHDR* pNMHDR, LRESULT* pResult)
{
    if (_event.has_value())
    {
        GotoDlgCtrl(&_name);
    }

    *pResult = 0;
}

void EventsDialog::OnEventKey(NMHDR* pNMHDR, LRESULT* pResult)
{
    if (reinterpret_cast<const NMLVKEYDOWN*>(pNMHDR)->wVKey == VK_DELETE)
    {
        OnDelete();
    }

    *pResult = 0;
}

void EventsDialog::OnAdd()
{
    if (_edit.canAdd())
    {
        showEvents(_edit.add(_event));
        // Its name is a number until it's given one.
        GotoDlgCtrl(&_name);
    }
}

void EventsDialog::OnCopy()
{
    if (_event.has_value() && _edit.canAdd())
    {
        showEvents(_edit.copy(*_event));
        GotoDlgCtrl(&_name);
    }
}

void EventsDialog::OnDelete()
{
    if (_event.has_value())
    {
        const size_t event = *_event;
        _edit.remove(event);
        const size_t left = _edit.events().size();
        // The one after it takes its place, picked.
        showEvents(left == 0 ? std::nullopt : std::optional((std::min)(event, left - 1)));
    }
}

void EventsDialog::moveEvent(int32_t step)
{
    if (_event.has_value())
    {
        showEvents(_edit.move(*_event, step));
    }
}

void EventsDialog::OnUp()
{
    moveEvent(-1);
}

void EventsDialog::OnDown()
{
    moveEvent(1);
}

void EventsDialog::OnNameChanged()
{
    if (_isShowing || !_event.has_value())
    {
        return;
    }

    const std::optional<std::string> typed = typedName();
    _nameMistake = typed.has_value() ? _edit.nameMistake(*_event, *typed) : std::string();
    showState();
}

std::optional<std::string> EventsDialog::typedName() const
{
    CString name;
    _name.GetWindowText(name);
    return name != _shownName ? std::optional(typedText(*this, IDC_EVENT_NAME)) : std::nullopt;
}

void EventsDialog::takeName()
{
    if (_isShowing || !_event.has_value() || !_nameMistake.empty())
    {
        return;
    }

    if (const std::optional<std::string> typed = typedName(); typed.has_value())
    {
        _edit.rename(*_event, *typed);
        _name.GetWindowText(_shownName);
        showLines();
        showState();
    }
}

void EventsDialog::OnNameLeft()
{
    if (!_nameMistake.empty())
    {
        showEvent();
    }
    else
    {
        takeName();
    }
}

void EventsDialog::OnAgain()
{
    if (_event.has_value())
    {
        _edit.setAgain(*_event, IsDlgButtonChecked(IDC_EVENT_AGAIN) == BST_CHECKED);
        showLines();
        showState();
    }
}

void EventsDialog::OnLinePicked(UINT nID, NMHDR* pNMHDR, LRESULT* pResult)
{
    if (!_isShowing && SearchList::isPickChanged(pNMHDR))
    {
        const auto list = static_cast<EventList>(nID - IDC_EVENT_WHEN_LIST);

        if (const std::optional<size_t> line = listOf(list).picked(); line.has_value())
        {
            pickLine(EventLine{.list = list, .line = *line});
        }
        else
        {
            showState();
        }
    }

    *pResult = 0;
}

void EventsDialog::OnLineDoubleClicked(UINT nID, [[maybe_unused]] NMHDR* pNMHDR, LRESULT* pResult)
{
    const auto list = static_cast<EventList>(nID - IDC_EVENT_WHEN_LIST);
    openLine(list, listOf(list).picked());
    *pResult = 0;
}

void EventsDialog::OnLineKey(UINT nID, NMHDR* pNMHDR, LRESULT* pResult)
{
    // A click under its lines gives a list the keys, but leaves the line picked in another.
    const auto list = static_cast<EventList>(nID - IDC_EVENT_WHEN_LIST);

    if (reinterpret_cast<const NMLVKEYDOWN*>(pNMHDR)->wVKey == VK_DELETE && listOf(list).picked().has_value())
    {
        OnRemoveLine();
    }

    *pResult = 0;
}

void EventsDialog::OnAddLine(UINT nID)
{
    openLine(static_cast<EventList>(nID - IDC_EVENT_WHEN_ADD), std::nullopt);
}

void EventsDialog::OnEditLine()
{
    if (const std::optional<EventLine> at = pickedLine(); at.has_value())
    {
        openLine(at->list, at->line);
    }
}

void EventsDialog::OnRemoveLine()
{
    const std::optional<EventLine> at = pickedLine();

    if (!at.has_value())
    {
        return;
    }

    _edit.removeLine(*_event, *at);
    showLines();
    // The one after it takes its place, picked.
    const auto left = static_cast<size_t>(listOf(at->list).GetItemCount());
    pickLine(left == 0 ? std::nullopt
                       : std::optional(EventLine{.list = at->list, .line = (std::min)(at->line, left - 1)}));
}

void EventsDialog::moveLine(int32_t step)
{
    if (const std::optional<EventLine> at = pickedLine(); at.has_value())
    {
        const size_t line = _edit.moveLine(*_event, *at, step);
        showLines();
        pickLine(EventLine{.list = at->list, .line = line});
    }
}

void EventsDialog::OnLineUp()
{
    moveLine(-1);
}

void EventsDialog::OnLineDown()
{
    moveLine(1);
}

void EventsDialog::openLine(EventList list, std::optional<size_t> line)
{
    if (!_event.has_value() || (line.has_value() ? !_edit.canEditLine(*_event, {.list = list, .line = *line})
                                                 : !_edit.canAddLine(*_event, list)))
    {
        return;
    }

    _draft = std::make_unique<EventPartDraft>(_edit.editLine(*_event, list, line));
    _draftPlace = {.list = list, .line = line.value_or(0)};
    _isDraftNew = !line.has_value();
    openDraft();
}

void EventsDialog::openDraft()
{
    const EventList list = _draftPlace.list;
    const auto controls = std::ranges::find(LIST_CONTROLS, list, &ListControls::list);
    EventPartDialog dialog(*_draft, resourceText(controls->title), this);
    const INT_PTR answer = dialog.DoModal();

    if (answer == EventPartDialog::PICKING)
    {
        pickOnMap();
        return;
    }

    std::optional<EventLine> picked = _isDraftNew ? std::nullopt : std::optional(_draftPlace);

    if (answer == IDOK)
    {
        const std::optional<size_t> line = _isDraftNew ? std::nullopt : std::optional(_draftPlace.line);
        picked = {.list = list, .line = _edit.setLine(*_event, list, line, _draft->edit.part())};
    }

    _draft.reset();
    showLines();
    pickLine(picked);
    GotoDlgCtrl(&listOf(list));
}

LRESULT EventsDialog::OnOpenDraft([[maybe_unused]] WPARAM wParam, [[maybe_unused]] LPARAM lParam)
{
    if (_draft != nullptr)
    {
        openDraft();
    }

    return 0;
}

void EventsDialog::pickOnMap()
{
    const EventPartDraft& asking = _draft->top();
    CView* const view = static_cast<CFrameWnd*>(AfxGetMainWnd())->GetActiveView();
    // Before the box is hidden: another program would come to the front if there were no window of the editor's to.
    holdEditor(false);
    // The view hides the box and makes the pick its tool.
    view->SendMessage(WM_EDITOR_PICK, static_cast<WPARAM>(pickModeOf(asking.edit, *asking.picking)),
                      reinterpret_cast<LPARAM>(static_cast<CWnd*>(this)));
    view->SetFocus();
}

LRESULT EventsDialog::OnPicked([[maybe_unused]] WPARAM wParam, LPARAM lParam)
{
    const POINT point = *reinterpret_cast<const POINT*>(lParam);

    if (_draft != nullptr && point.x != NOTHING_PICKED)
    {
        EventPartDraft& asking = _draft->top();
        MCMapCell cell{.Col = point.x, .Row = point.y};

        if (pickModeOf(asking.edit, *asking.picking) == PICK_LOCATION)
        {
            _map.worldToCell(point.x, point.y, &cell.Col, &cell.Row);
        }

        asking.edit.setPicked(*asking.picking, cell);
    }

    comeBack();
    return 0;
}

LRESULT EventsDialog::OnPickLeft([[maybe_unused]] WPARAM wParam, [[maybe_unused]] LPARAM lParam)
{
    // Not when Mission > Events has it back already.
    if (!_isClosed && !IsWindowVisible())
    {
        comeBack();
    }

    return 0;
}

void EventsDialog::comeBack()
{
    // The map may have changed since the pick was asked for.
    _edit.refresh();
    showLines();
    showState();
    holdEditor(true);
    ShowWindow(SW_SHOW);
    SetActiveWindow();

    if (_draft != nullptr)
    {
        _draft->top().picking.reset();
        PostMessage(WM_OPEN_DRAFT);
    }
}

void EventsDialog::holdEditor(bool isHeld)
{
    AfxGetMainWnd()->EnableWindow(isHeld ? FALSE : TRUE);

    if (isHeld)
    {
        // The editor's window has every window of its own wait with it, this one too.
        EnableWindow(TRUE);
    }
}

void EventsDialog::close()
{
    _isClosed = true;
    // Before the box goes, for the editor's window to come to the front.
    holdEditor(false);
}

void EventsDialog::OnDestroy()
{
    if (!_isClosed)
    {
        close();
    }

    CDialog::OnDestroy();
}

void EventsDialog::OnOK()
{
    // The Enter key leaves the field as it is.
    takeName();

    if (!_nameMistake.empty() || _edit.unfinished().has_value())
    {
        return;
    }

    if (_edit.isChanged())
    {
        auto action = std::make_unique<EventsAction>(static_cast<LPCTSTR>(resourceText(IDS_EVENTS)), _map);
        _map.events = _edit.events();
        undoList->push(action.release());
    }

    close();
    CDialog::OnOK();
}

void EventsDialog::OnCancel()
{
    takeName();

    if (_edit.isChanged() &&
        MessageBox(resourceText(IDS_EVENTS_LEAVE), resourceText(IDS_EVENTS), MB_YESNO | MB_DEFBUTTON2) != IDYES)
    {
        return;
    }

    close();
    CDialog::OnCancel();
}
