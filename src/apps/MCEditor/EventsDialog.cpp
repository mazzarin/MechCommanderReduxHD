#include "stdafx.h"
#include "EventsDialog.h"

#include "DialogLayout.h"
#include "EditorIcons.h"
#include "EditorMap.h"
#include "EditorText.h"
#include "EventPartDialog.h"
#include "MapPickTool.h"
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

    /// <summary>The image of a line's sign.</summary>
    int iconOf(FindingTone sign)
    {
        return sign == FindingTone::Plain ? I_IMAGENONE : sign == FindingTone::Mistake ? MISTAKE_SIGN : WARNING_SIGN;
    }

    std::vector<SearchList::Line> searchLinesOf(std::vector<EventListLine> lines)
    {
        std::vector<SearchList::Line> listed;

        for (EventListLine& line : lines)
        {
            listed.push_back(
                {.key = listed.size(), .texts = std::move(line.texts), .kind = {}, .icon = iconOf(line.sign)});
        }

        return listed;
    }
}

EventsDialog::EventsDialog(EditorMap& map, CWnd* pParent) : CDialog(IDD, pParent), _map(map), _box(map)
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
ON_CBN_SELCHANGE(IDC_EVENT_TIMES, &EventsDialog::OnTimes)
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

    for (SearchList& list : _lines)
    {
        list.SetImageList(&_signs, LVSIL_SMALL);
        list.start(LINE_COLUMNS);
    }

    auto& times = static_cast<CComboBox&>(*GetDlgItem(IDC_EVENT_TIMES));

    for (const CString& choice : _box.timesChoices())
    {
        times.AddString(choice);
    }

    showEvents();
    holdEditor(true);
    // The first thing to do: the list, or adding to an empty one.
    CWnd* const first = _box.event().has_value() ? static_cast<CWnd*>(&_events) : GetDlgItem(IDC_EVENT_ADD);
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
        if (_box.event().has_value())
        {
            GotoDlgCtrl(&_name);
        }

        return TRUE;
    }

    for (const EventListWords& words : EVENT_LISTS)
    {
        if (listOf(words.list).isEnter(*pMsg))
        {
            openLine(words.list, listOf(words.list).picked());
            return TRUE;
        }
    }

    return CDialog::PreTranslateMessage(pMsg);
}

void EventsDialog::pickLine(const EventLine& at)
{
    _box.pickLine(at);
    showPickedLine();
    showState();
}

void EventsDialog::showPickedLine()
{
    const bool wasShowing = std::exchange(_isShowing, true);
    const std::optional<EventLine>& at = _box.line();

    for (const EventListWords& words : EVENT_LISTS)
    {
        SearchList& list = listOf(words.list);

        if (at.has_value() && at->list == words.list)
        {
            list.pick(at->line);
        }
        else
        {
            list.pickNone();
        }
    }

    _isShowing = wasShowing;
}

void EventsDialog::showEvents()
{
    showLines();

    if (const std::optional<size_t> event = _box.event(); event.has_value())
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
    _events.setLines(searchLinesOf(_box.events()));

    for (const EventListWords& words : EVENT_LISTS)
    {
        SearchList& list = listOf(words.list);
        list.setEmptyText(_box.emptyText(words.list));
        list.setLines(searchLinesOf(_box.lines(words.list)));
    }

    _isShowing = wasShowing;
}

void EventsDialog::showEvent()
{
    const bool wasShowing = std::exchange(_isShowing, true);
    SetDlgItemText(IDC_EVENT_NAME, _box.name());
    _name.SetReadOnly(_box.canRename() ? FALSE : TRUE);
    static_cast<CComboBox*>(GetDlgItem(IDC_EVENT_TIMES))->SetCurSel(_box.event().has_value() ? _box.times() : -1);
    _isShowing = wasShowing;
    showState();
}

void EventsDialog::showState()
{
    using DialogLayout::enableButton;
    const bool hasEvent = _box.event().has_value();
    const std::optional<EventLine>& at = _box.line();
    enableButton(*this, IDC_EVENT_ADD, _box.canAdd(), _events);
    enableButton(*this, IDC_EVENT_COPY, _box.canCopy(), _events);
    enableButton(*this, IDC_EVENT_DELETE, hasEvent, _events);
    enableButton(*this, IDC_EVENT_UP, _box.canMoveEvent(-1), _events);
    enableButton(*this, IDC_EVENT_DOWN, _box.canMoveEvent(1), _events);
    _name.EnableWindow(hasEvent ? TRUE : FALSE);
    GetDlgItem(IDC_EVENT_TIMES)->EnableWindow(hasEvent ? TRUE : FALSE);

    for (const EventListWords& words : EVENT_LISTS)
    {
        enableButton(*this, IDC_EVENT_WHEN_ADD + static_cast<int>(words.list), _box.canAddLine(words.list),
                     listOf(words.list));
    }

    SearchList& used = listOf(at.has_value() ? at->list : EventList::When);
    enableButton(*this, IDC_EVENT_LINE_EDIT, _box.canEditLine(), used);
    enableButton(*this, IDC_EVENT_LINE_REMOVE, at.has_value(), used);
    enableButton(*this, IDC_EVENT_LINE_UP, _box.canMoveLine(-1), used);
    enableButton(*this, IDC_EVENT_LINE_DOWN, _box.canMoveLine(1), used);
    const EventRemark remark = _box.remark();
    _finding.show(remark.text, remark.tone);
    enableButton(*this, IDOK, _box.canAccept(), _events);
}

void EventsDialog::OnEventPicked(NMHDR* pNMHDR, LRESULT* pResult)
{
    const auto& change = *reinterpret_cast<const NMLISTVIEW*>(pNMHDR);

    // One picked no more is followed by the one picked, or by a click that picks it again.
    if (const std::optional<size_t> event = _events.picked(); !_isShowing && SearchList::isPickChanged(pNMHDR) &&
                                                              (change.uNewState & LVIS_SELECTED) != 0 &&
                                                              event.has_value())
    {
        _box.pickEvent(*event);
        showPickedLine();
        showLines();
        showEvent();
    }

    *pResult = 0;
}

void EventsDialog::OnEventsClicked([[maybe_unused]] NMHDR* pNMHDR, LRESULT* pResult)
{
    if (const std::optional<size_t> event = _box.event(); event.has_value() && !_events.picked().has_value())
    {
        const bool wasShowing = std::exchange(_isShowing, true);
        _events.pick(*event);
        _isShowing = wasShowing;
    }

    *pResult = 0;
}

void EventsDialog::OnEventDoubleClicked([[maybe_unused]] NMHDR* pNMHDR, LRESULT* pResult)
{
    if (_box.event().has_value())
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
    if (_box.canAdd())
    {
        _box.add();
        showEvents();
        // Its name is a number until it's given one.
        GotoDlgCtrl(&_name);
    }
}

void EventsDialog::OnCopy()
{
    if (_box.canCopy())
    {
        _box.copy();
        showEvents();
        GotoDlgCtrl(&_name);
    }
}

void EventsDialog::OnDelete()
{
    _box.remove();
    showEvents();
}

void EventsDialog::moveEvent(int32_t step)
{
    _box.moveEvent(step);
    showEvents();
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
    if (!_isShowing)
    {
        CString name;
        _name.GetWindowText(name);
        _box.typeName(name);
        showState();
    }
}

void EventsDialog::OnNameLeft()
{
    if (!_isShowing && _box.leaveName())
    {
        showLines();
        showEvent();
    }
}

void EventsDialog::takeName()
{
    if (_box.takeName())
    {
        showLines();
        showState();
    }
}

void EventsDialog::OnTimes()
{
    _box.setTimes(static_cast<CComboBox*>(GetDlgItem(IDC_EVENT_TIMES))->GetCurSel());
    showLines();
    showState();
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
            // One picked no more is followed by the one picked: the lists stay as they are till then.
            _box.pickLine(std::nullopt);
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
    if (const std::optional<EventLine> at = _box.line(); at.has_value())
    {
        openLine(at->list, at->line);
    }
}

void EventsDialog::OnRemoveLine()
{
    _box.removeLine();
    showLines();
    showPickedLine();
    showState();
}

void EventsDialog::moveLine(int32_t step)
{
    _box.moveLine(step);
    showLines();
    showPickedLine();
    showState();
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
    if (std::optional<EventPartEdit> edit = _box.editLine(list, line); edit.has_value())
    {
        _draft = std::make_unique<EventPartDraft>(*std::move(edit));
        _draftList = list;
        _draftLine = line;
        openDraft();
    }
}

void EventsDialog::openDraft()
{
    EventPartDialog dialog(*_draft, resourceText(wordsOf(_draftList).title), this);
    const INT_PTR answer = dialog.DoModal();

    if (answer == EventPartDialog::PICKING)
    {
        pickOnMap();
        return;
    }

    _box.endLine(_draftList, _draftLine, answer == IDOK ? std::optional(_draft->edit.part()) : std::nullopt);
    _draft.reset();
    showLines();
    showPickedLine();
    showState();
    GotoDlgCtrl(&listOf(_draftList));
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
    view->SendMessage(WM_EDITOR_PICK, static_cast<WPARAM>(eventPickMode(asking.edit, *asking.picking)),
                      reinterpret_cast<LPARAM>(static_cast<CWnd*>(this)));
    view->SetFocus();
}

LRESULT EventsDialog::OnPicked([[maybe_unused]] WPARAM wParam, LPARAM lParam)
{
    const POINT point = *reinterpret_cast<const POINT*>(lParam);

    if (_draft != nullptr && point.x != NOTHING_PICKED)
    {
        EventPartDraft& asking = _draft->top();
        setEventPick(asking.edit, *asking.picking, _map, point);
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
    _box.refresh();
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

    if (!_box.canAccept())
    {
        return;
    }

    _box.put();
    close();
    CDialog::OnOK();
}

void EventsDialog::OnCancel()
{
    takeName();

    if (_box.isChanged() &&
        MessageBox(resourceText(IDS_EVENTS_LEAVE), resourceText(IDS_EVENTS), MB_YESNO | MB_DEFBUTTON2) != IDYES)
    {
        return;
    }

    close();
    CDialog::OnCancel();
}
