#include "stdafx.h"
#include "ObjectivesTeamDialog.h"
#include "DialogLayout.h"
#include "EditorTheme.h"
#include "ObjectiveRowDialog.h"
#include "resource.h"

namespace
{
    constexpr UINT SCROLL_BAR_ID = 0x7001;
    /// <summary>Posted by a key, for once it has moved the focus.</summary>
    constexpr UINT WM_SHOW_FOCUS = WM_APP + 1;
    /// <summary>The empty ground at the foot of the box and above its buttons, in dialog units.</summary>
    constexpr int MARGIN = 12;
    /// <summary>A step of the scroll bar and a notch of the wheel: a target's line.</summary>
    constexpr int SCROLL_STEP = DialogLayout::FIELD_HEIGHT + DialogLayout::CLOSE_GAP;
    constexpr int STEPS_PER_NOTCH = 3;
    /// <summary>The buttons under the rows.</summary>
    constexpr UINT FOOT_BUTTONS[] = {IDC_OBJECTIVES_PAGE, IDOK, IDCANCEL};
}

ObjectivesTeamDialog::ObjectivesTeamDialog(EditorMap& map, CDocument& document, CWnd* pParent, bool otherSide,
                                           bool isMatch)
    : CDialog(IDD, pParent)
    , map(map)
    , document(document)
    , side(map, otherSide ? SideObjectivesEdit::TEAM_2 : SideObjectivesEdit::TEAM_1)
    , otherSide(otherSide)
    , isMatch(isMatch)
{
}

ObjectivesTeamDialog::~ObjectivesTeamDialog() = default;

BEGIN_MESSAGE_MAP(ObjectivesTeamDialog, CDialog)
ON_BN_CLICKED(IDC_OBJECTIVES_PAGE, &ObjectivesTeamDialog::OnOtherRows)
ON_WM_VSCROLL()
ON_WM_EXITSIZEMOVE()
ON_MESSAGE(WM_SHOW_FOCUS, &ObjectivesTeamDialog::OnShowFocus)
END_MESSAGE_MAP()

void ObjectivesTeamDialog::DoDataExchange(CDataExchange* pDX)
{
    DDX_Control(pDX, IDC_OBJECTIVE, headingLine);
}

BOOL ObjectivesTeamDialog::OnInitDialog()
{
    CDialog::OnInitDialog();
    CString title;
    GetWindowText(title);
    title += otherSide ? " 2" : " 1";
    SetWindowText(title);
    CRect rect;
    headingLine.GetWindowRect(&rect);
    ScreenToClient(&rect);
    _rowsTop = rect.bottom + DialogLayout::down(*this, DialogLayout::APART_GAP);
    _scrollBar.Create(WS_CHILD | SBS_VERT, CRect(0, 0, 0, 0), this, SCROLL_BAR_ID);
    EditorTheme::get().themeScrollBars(_scrollBar.m_hWnd);
    // Port-only (Redux HD): Tab goes through the rows in turn, then to the buttons.
    const CWnd* before = &headingLine;

    for (size_t i = 0; i < side.count(); i++)
    {
        ObjectiveRowDialog& row = *rows.emplace_back(std::make_unique<ObjectiveRowDialog>(side.row(i), this, isMatch));
        row.Create(ObjectiveRowDialog::IDD, this);
        row.SetWindowPos(before, rect.left, _rowsTop, 0, 0, SWP_NOSIZE);
        row.tellHeight([this] { placeRows(); });
        before = &row;
    }

    showRows();
    ShowWindow(SW_SHOW);
    CenterWindow();
    // Not the button for the other rows, which Enter would then press rather than OK.
    rows.front()->GetDlgItem(IDC_OBJECTIVE_KIND)->SetFocus();
    return FALSE;
}

void ObjectivesTeamDialog::OnOtherRows()
{
    side.showOtherRows();
    showRows();
}

void ObjectivesTeamDialog::showRows()
{
    for (size_t i = 0; i < rows.size(); i++)
    {
        rows[i]->ShowWindow(side.isShown(i) ? SW_SHOW : SW_HIDE);
    }

    SetDlgItemText(IDC_OBJECTIVES_PAGE, side.otherRowsText());
    // Other rows, from their first, though they may be as high as those before.
    _heights.clear();
    _scroll = 0;
    placeRows();
}

CRect ObjectivesTeamDialog::screenArea() const
{
    MONITORINFO screen = {sizeof(screen)};
    CRect area;

    if (GetMonitorInfo(MonitorFromWindow(m_hWnd, MONITOR_DEFAULTTONEAREST), &screen) != FALSE)
    {
        area = screen.rcWork;
    }
    else
    {
        SystemParametersInfo(SPI_GETWORKAREA, 0, &area, 0);
    }

    // PROBE, not for a release: a screen as high as asked for.
    if (char height[16]{}; GetEnvironmentVariableA("MC_PROBE_SCREEN_HEIGHT", height, sizeof(height)) > 0)
    {
        area.bottom = area.top + atoi(height);
    }

    return area;
}

int32_t ObjectivesTeamDialog::mostShown() const
{
    CRect window;
    GetWindowRect(&window);
    CRect client;
    GetClientRect(&client);
    return screenArea().Height() - (window.Height() - client.Height()) - _rowsTop - DialogLayout::down(*this, MARGIN) -
           footHeight();
}

int32_t ObjectivesTeamDialog::footHeight() const
{
    return DialogLayout::down(*this, DialogLayout::FIELD_HEIGHT + MARGIN);
}

void ObjectivesTeamDialog::placeRows()
{
    std::vector<int32_t> heights;

    for (size_t i = 0; i < rows.size(); i++)
    {
        if (side.isShown(i))
        {
            heights.push_back(rows[i]->neededHeight());
        }
    }

    const int32_t most = mostShown();

    if (heights == _heights && most == _most)
    {
        return;
    }

    _heights = std::move(heights);
    _most = most;
    _layout = ObjectiveRowsLayout::placeRows(_heights, DialogLayout::down(*this, DialogLayout::APART_GAP), _most);
    const int32_t buttonsTop = _rowsTop + _layout.shown + DialogLayout::down(*this, MARGIN);

    for (const UINT id : FOOT_BUTTONS)
    {
        CWnd& button = *GetDlgItem(static_cast<int>(id));
        CRect place;
        button.GetWindowRect(&place);
        ScreenToClient(&place);
        button.SetWindowPos(nullptr, place.left, buttonsTop, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
    }

    CRect window;
    GetWindowRect(&window);
    CRect client;
    GetClientRect(&client);
    const int32_t height = window.Height() - client.Height() + buttonsTop + footHeight();
    const CRect screen = screenArea();
    SetWindowPos(nullptr, window.left, ObjectiveRowsLayout::boxTop(window.top, height, screen.top, screen.bottom),
                 window.Width(), height, SWP_NOZORDER | SWP_NOACTIVATE);

    // In the margin beside the rows, so that they keep their width.
    const int barWidth = GetSystemMetrics(SM_CXVSCROLL);
    _scrollBar.MoveWindow(client.right - barWidth, _rowsTop, barWidth, _layout.shown);
    SCROLLINFO info = {sizeof(SCROLLINFO), SIF_RANGE | SIF_PAGE};
    info.nMax = (std::max)(_layout.height - 1, 0);
    info.nPage = static_cast<UINT>(_layout.shown);
    _scrollBar.SetScrollInfo(&info);
    _scrollBar.ShowWindow(_layout.scrolls() ? SW_SHOWNA : SW_HIDE);
    _scroll = _layout.scrolledBy(_scroll);
    showScroll();
}

void ObjectivesTeamDialog::showScroll()
{
    size_t shown = 0;

    for (size_t i = 0; i < rows.size(); i++)
    {
        if (!side.isShown(i))
        {
            continue;
        }

        ObjectiveRowDialog& row = *rows[i];
        CRect place;
        row.GetWindowRect(&place);
        ScreenToClient(&place);
        place.MoveToY(_rowsTop + _layout.tops[shown] - _scroll);
        place.bottom = place.top + _heights[shown];
        // One out of view stays a window that shows, so that Tab gets to it.
        CRect seen;
        seen.IntersectRect(place, CRect(place.left, _rowsTop, place.right, _rowsTop + _layout.shown));
        seen.OffsetRect(-place.left, -place.top);
        // The window owns the region.
        row.SetWindowRgn(_layout.scrolls() ? CreateRectRgnIndirect(&seen) : nullptr, FALSE);
        row.MoveWindow(place, FALSE);
        shown++;
    }

    _scrollBar.SetScrollPos(_scroll);
    RedrawWindow(nullptr, nullptr, RDW_INVALIDATE | RDW_ERASE | RDW_ALLCHILDREN);
}

void ObjectivesTeamDialog::scrollTo(int32_t scroll)
{
    if (const int32_t to = _layout.scrolledBy(scroll); to != _scroll)
    {
        _scroll = to;
        showScroll();
    }
}

void ObjectivesTeamDialog::scrollToShow(CRect part)
{
    part.OffsetRect(0, _scroll - _rowsTop);
    scrollTo(ObjectiveRowsLayout::scrollToShow(_layout, _scroll, part.top, part.bottom));
}

void ObjectivesTeamDialog::OnVScroll(UINT nSBCode, UINT nPos, CScrollBar* pScrollBar)
{
    if (pScrollBar == nullptr || pScrollBar->m_hWnd != _scrollBar.m_hWnd)
    {
        CDialog::OnVScroll(nSBCode, nPos, pScrollBar);
        return;
    }

    const int32_t step = DialogLayout::down(*this, SCROLL_STEP);

    switch (nSBCode)
    {
        case SB_LINEUP:
            scrollTo(_scroll - step);
            break;
        case SB_LINEDOWN:
            scrollTo(_scroll + step);
            break;
        case SB_PAGEUP:
            scrollTo(_scroll - _layout.shown);
            break;
        case SB_PAGEDOWN:
            scrollTo(_scroll + _layout.shown);
            break;
        case SB_THUMBTRACK:
        case SB_THUMBPOSITION:
        {
            SCROLLINFO info = {sizeof(SCROLLINFO)};
            _scrollBar.GetScrollInfo(&info, SIF_TRACKPOS);
            scrollTo(info.nTrackPos);
            break;
        }

        default:
            break;
    }
}

void ObjectivesTeamDialog::OnExitSizeMove()
{
    CDialog::OnExitSizeMove();
    placeRows();
}

BOOL ObjectivesTeamDialog::PreTranslateMessage(MSG* pMsg)
{
    // Over a list too, which would choose another kind; but an open one is what scrolls.
    if (pMsg->message == WM_MOUSEWHEEL && _layout.scrolls() &&
        ::SendMessage(pMsg->hwnd, CB_GETDROPPEDSTATE, 0, 0) == FALSE)
    {
        const int32_t step = DialogLayout::down(*this, SCROLL_STEP) * STEPS_PER_NOTCH;
        scrollTo(_scroll - MulDiv(GET_WHEEL_DELTA_WPARAM(pMsg->wParam), step, WHEEL_DELTA));
        return TRUE;
    }

    if (pMsg->message == WM_KEYDOWN || pMsg->message == WM_SYSKEYDOWN)
    {
        PostMessage(WM_SHOW_FOCUS);
    }

    return CDialog::PreTranslateMessage(pMsg);
}

LRESULT ObjectivesTeamDialog::OnShowFocus([[maybe_unused]] WPARAM wParam, [[maybe_unused]] LPARAM lParam)
{
    const CWnd* const focus = GetFocus();

    for (const std::unique_ptr<ObjectiveRowDialog>& row : rows)
    {
        if (focus != nullptr && row->IsChild(focus) != FALSE)
        {
            CRect part;
            focus->GetWindowRect(&part);
            ScreenToClient(&part);
            // With what is just above it: a caption, for the first line.
            part.top -= DialogLayout::down(*this, ObjectiveRowsLayout::FIRST_LINE);
            scrollToShow(part);
        }
    }

    return 0;
}

void ObjectivesTeamDialog::OnOK()
{
    // Port: all of them first, so that the map keeps the ones it has when one is refused. The original saves the rows before
    // it, which Cancel doesn't bring back, and (EB-166 fixed) OK pressed again added one of them twice.
    for (size_t i = 0; i < rows.size(); i++)
    {
        if (!rows[i]->take(map))
        {
            side.showRowsWith(i);
            showRows();
            CRect row;
            rows[i]->GetWindowRect(&row);
            ScreenToClient(&row);
            scrollToShow(row);
            return;
        }
    }

    // EB-155 fixed: the original marks the mission changed as the dialog opens, so a look at it asked to save.
    if (side.put())
    {
        document.SetModifiedFlag(TRUE);
    }

    CDialog::OnOK();
}
