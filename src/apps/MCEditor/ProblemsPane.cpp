#include "stdafx.h"
#include "ProblemsPane.h"
#include "DreditorView.h"
#include "EditorIcons.h"
#include "EditorTheme.h"

namespace
{
    constexpr UINT LIST_ID = 1;
    // The layout, in pixels at the standard scale.
    constexpr int ROW_HEIGHT = 30;
    constexpr int PADDING = 12;
    constexpr int ICON_SIZE = 16;
    constexpr int GAP = 10;

    int scaled(int size)
    {
        return EditorTheme::get().scaled(size);
    }

    /// <summary>Draws <paramref name="text"/> in a line, cut with dots where it's too long.</summary>
    void drawLine(CDC& dc, const CString& text, CRect rect, COLORREF color)
    {
        CFont* old = dc.SelectObject(&EditorTheme::get().font());
        dc.SetBkMode(TRANSPARENT);
        dc.SetTextColor(color);
        dc.DrawText(text, rect, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);
        dc.SelectObject(old);
    }
}

BEGIN_MESSAGE_MAP(ProblemsPane, EditorPane)
ON_WM_CREATE()
ON_WM_PAINT()
ON_WM_SIZE()
ON_WM_SETFOCUS()
ON_WM_CTLCOLOR()
ON_WM_MEASUREITEM()
ON_WM_DRAWITEM()
ON_LBN_SELCHANGE(LIST_ID, &ProblemsPane::OnProblemPicked)
END_MESSAGE_MAP()

int ProblemsPane::OnCreate(LPCREATESTRUCT lpCreateStruct)
{
    constexpr DWORD LIST_STYLE =
        WS_CHILD | WS_VSCROLL | LBS_NOTIFY | LBS_OWNERDRAWFIXED | LBS_HASSTRINGS | LBS_NOINTEGRALHEIGHT;

    if (EditorPane::OnCreate(lpCreateStruct) == -1 || !_list.Create(LIST_STYLE, CRect(0, 0, 0, 0), this, LIST_ID))
    {
        return -1;
    }

    _list.SetFont(&EditorTheme::get().font());
    themeChanged();
    return 0;
}

void ProblemsPane::themeChanged()
{
    _ground.DeleteObject();
    _ground.CreateSolidBrush(EditorTheme::get().colors().pane);
    EditorTheme::get().themeScrollBars(_list.m_hWnd);
    RedrawWindow(nullptr, nullptr, RDW_INVALIDATE | RDW_ERASE | RDW_ALLCHILDREN);
}

BOOL ProblemsPane::LoadState(LPCTSTR lpszProfileName, int nIndex, UINT uiID)
{
    const BOOL loaded = EditorPane::LoadState(lpszProfileName, nIndex, uiID);
    _placeKept = loaded != FALSE;
    return loaded;
}

void ProblemsPane::setProblems(std::vector<MCMapProblem> problems)
{
    if (problems == _problems)
    {
        return;
    }

    const int picked = _list.GetCurSel();
    const int top = _list.GetTopIndex();
    int kept = LB_ERR;

    if (picked != LB_ERR)
    {
        const auto same = std::ranges::find(problems, _problems[static_cast<size_t>(picked)]);
        kept = same != problems.end() ? static_cast<int>(same - problems.begin()) : LB_ERR;
    }

    _problems = std::move(problems);
    _list.SetRedraw(FALSE);
    _list.ResetContent();

    for (const MCMapProblem& problem : _problems)
    {
        _list.AddString(problem.Sentence.c_str());
    }

    _list.SetCurSel(kept);
    _list.SetTopIndex(top);
    _list.SetRedraw(TRUE);

    if (_problems.empty() && ::GetFocus() == _list.m_hWnd)
    {
        focusMap();
    }

    // With nothing to list, the pane says so in its place.
    _list.ShowWindow(_problems.empty() ? SW_HIDE : SW_SHOWNA);
    RedrawWindow(nullptr, nullptr, RDW_INVALIDATE | RDW_ERASE | RDW_ALLCHILDREN);
}

BOOL ProblemsPane::PreTranslateMessage(MSG* pMsg)
{
    if (pMsg->hwnd != _list.m_hWnd || pMsg->message != WM_KEYDOWN)
    {
        return EditorPane::PreTranslateMessage(pMsg);
    }

    switch (pMsg->wParam)
    {
        case VK_UP:
        case VK_DOWN:
        case VK_PRIOR:
        case VK_NEXT:
        case VK_HOME:
        case VK_END:
        {
            // The frame's shortcuts have the arrows.
            DispatchMessage(pMsg);
            return TRUE;
        }

        case VK_RETURN:
        {
            OnProblemPicked();
            return TRUE;
        }

        case VK_ESCAPE:
        {
            focusMap();
            return TRUE;
        }

        default:
            return EditorPane::PreTranslateMessage(pMsg);
    }
}

void ProblemsPane::OnProblemPicked()
{
    const int picked = _list.GetCurSel();

    if (auto* view = dynamic_cast<DreditorView*>(activeView()); picked != LB_ERR && view != nullptr)
    {
        if (const std::optional<MCMapPiece>& piece = _problems[static_cast<size_t>(picked)].Piece; piece.has_value())
        {
            view->showPiece(*piece);
        }
    }
}

void ProblemsPane::OnSetFocus(CWnd* pOldWnd)
{
    EditorPane::OnSetFocus(pOldWnd);

    if (!_problems.empty())
    {
        _list.SetFocus();
    }
}

void ProblemsPane::OnSize(UINT nType, int cx, int cy)
{
    EditorPane::OnSize(nType, cx, cy);

    if (_list.m_hWnd != nullptr)
    {
        _list.MoveWindow(0, 0, cx, cy);
    }
}

HBRUSH ProblemsPane::OnCtlColor([[maybe_unused]] CDC* pDC, [[maybe_unused]] CWnd* pWnd, [[maybe_unused]] UINT nCtlColor)
{
    return _ground;
}

void ProblemsPane::OnMeasureItem([[maybe_unused]] int nIDCtl, LPMEASUREITEMSTRUCT lpMeasureItemStruct)
{
    lpMeasureItemStruct->itemHeight = static_cast<UINT>(scaled(ROW_HEIGHT));
}

void ProblemsPane::OnDrawItem([[maybe_unused]] int nIDCtl, LPDRAWITEMSTRUCT lpDrawItemStruct)
{
    const size_t index = lpDrawItemStruct->itemID;

    if (index >= _problems.size())
    {
        return;
    }

    const HDC dc = lpDrawItemStruct->hDC;
    const ThemeColors& colors = EditorTheme::get().colors();
    const MCMapProblem& problem = _problems[index];
    const bool stops = MCStopsSave(problem.Kind);
    CRect line = lpDrawItemStruct->rcItem;
    fillRect(dc, line, colors.pane);

    if ((lpDrawItemStruct->itemState & ODS_SELECTED) != 0)
    {
        fillRect(dc, line, colors.on);

        // High contrast has no colour of its own for the line.
        if (colors.on == colors.pane)
        {
            CDC::FromHandle(dc)->Draw3dRect(line, colors.accent, colors.accent);
        }
    }

    const CRect icon(CPoint(line.left + scaled(PADDING), line.top + (line.Height() - scaled(ICON_SIZE)) / 2),
                     CSize(scaled(ICON_SIZE), scaled(ICON_SIZE)));
    drawIcon(dc, stops ? EditorIcon::Stop : EditorIcon::Warning, icon, scaled(ICON_SIZE),
             stops ? colors.stop : colors.warning);
    line.left = icon.right + scaled(GAP);
    line.right -= scaled(PADDING);
    drawLine(*CDC::FromHandle(dc), problem.Sentence.c_str(), line, colors.text);
}

void ProblemsPane::OnPaint()
{
    CPaintDC dc(this);
    CRect client;
    GetClientRect(&client);
    const ThemeColors& colors = EditorTheme::get().colors();
    fillRect(dc.GetSafeHdc(), client, colors.pane);

    if (_problems.empty())
    {
        CString text;
        text.LoadString(IDS_NO_PROBLEMS);
        const CRect line(scaled(PADDING), 0, client.right - scaled(PADDING), scaled(ROW_HEIGHT));
        drawLine(dc, text, line, colors.dimText);
    }
}
