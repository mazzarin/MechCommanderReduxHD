#include "stdafx.h"
#include "EditorStatusBar.h"
#include "EditorIcons.h"
#include "EditorTheme.h"

namespace
{
    /// <summary>The panes' places: the problems' and the menu prompt's.</summary>
    constexpr int PROBLEMS_PANE = 0;
    constexpr int PROMPT_PANE = 1;
    /// <summary>The prompt's own width, whatever it stretches to: MFC draws no text in a pane of none.</summary>
    constexpr int PROMPT_WIDTH = 1;
    // The layout, in pixels at the standard scale.
    constexpr int PADDING = 8;
    constexpr int ICON_SIZE = 16;
    constexpr int GAP = 7;

    int scaled(int size)
    {
        return EditorTheme::get().scaled(size);
    }

    /// <summary>The main window, while it has a window; none before and after.</summary>
    CFrameWnd* mainFrame()
    {
        CFrameWnd* const frame = dynamic_cast<CFrameWnd*>(AfxGetMainWnd());
        return frame != nullptr && ::IsWindow(frame->m_hWnd) ? frame : nullptr;
    }
}

BEGIN_MESSAGE_MAP(EditorStatusBar, CMFCStatusBar)
ON_WM_LBUTTONDOWN()
END_MESSAGE_MAP()

bool EditorStatusBar::setPanes(std::span<const UINT> indicators)
{
    if (!SetIndicators(indicators.data(), static_cast<int>(indicators.size())))
    {
        return false;
    }

    // MFC stretches the first pane.
    SetPaneStyle(PROBLEMS_PANE, SBPS_NOBORDERS);
    SetPaneStyle(PROMPT_PANE, SBPS_STRETCH | SBPS_NOBORDERS);

    // Nothing is said of a mission before there is one. A pane is as wide as what it has shown (showText), and the
    // prompt's has what is left: MFC's widths, a quarter of the screen for the prompt's, push the last panes off.
    for (int pane = 0; pane < GetCount(); pane++)
    {
        SetPaneText(pane, "");
        SetPaneInfo(pane, GetItemID(pane), GetPaneStyle(pane), pane == PROMPT_PANE ? PROMPT_WIDTH : 0);
    }

    _textWidths.assign(indicators.size(), 0);
    setProblemCount("");
    return true;
}

void EditorStatusBar::showText(int pane, const CString& text)
{
    CClientDC dc(this);
    CFont* const old = dc.SelectObject(&GetGlobalData()->fontRegular);
    const int needed = dc.GetTextExtent(text).cx;
    dc.SelectObject(old);

    // Not GetPaneInfo's width, which counts the pane's borders too.
    if (int& width = _textWidths.at(pane); needed > width)
    {
        width = needed;
        SetPaneInfo(pane, GetItemID(pane), GetPaneStyle(pane), needed);
        Invalidate();
    }

    SetPaneText(pane, text);
}

void EditorStatusBar::setProblemCount(const CString& count)
{
    int width = 0;

    if (!count.IsEmpty())
    {
        CClientDC dc(this);
        CFont* old = dc.SelectObject(&EditorTheme::get().font());
        width = scaled(PADDING) + scaled(ICON_SIZE) + scaled(GAP) + dc.GetTextExtent(count).cx + scaled(PADDING);
        dc.SelectObject(old);
    }

    SetPaneInfo(PROBLEMS_PANE, ID_INDICATOR_PROBLEMS, SBPS_NOBORDERS, width);
    SetPaneText(PROBLEMS_PANE, count);
    Invalidate();
}

void EditorStatusBar::OnDrawPane(CDC* pDC, CMFCStatusBarPaneInfo* pPane)
{
    if (pPane->nID != ID_INDICATOR_PROBLEMS)
    {
        CMFCStatusBar::OnDrawPane(pDC, pPane);
        return;
    }

    const CString count = GetPaneText(PROBLEMS_PANE);

    if (count.IsEmpty())
    {
        return;
    }

    EditorTheme& theme = EditorTheme::get();
    CRect rect = pPane->rect;
    const CRect icon(CPoint(rect.left + scaled(PADDING), rect.top + (rect.Height() - scaled(ICON_SIZE)) / 2),
                     CSize(scaled(ICON_SIZE), scaled(ICON_SIZE)));
    drawIcon(pDC->GetSafeHdc(), EditorIcon::Warning, icon, scaled(ICON_SIZE), theme.colors().warning);
    rect.left = icon.right + scaled(GAP);
    CFont* old = pDC->SelectObject(&theme.font());
    pDC->SetBkMode(TRANSPARENT);
    pDC->SetTextColor(theme.colors().text);
    pDC->DrawText(count, rect, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
    pDC->SelectObject(old);
}

void EditorStatusBar::OnLButtonDown(UINT nFlags, CPoint point)
{
    CRect problems;
    GetItemRect(PROBLEMS_PANE, &problems);

    if (problems.PtInRect(point) && !GetPaneText(PROBLEMS_PANE).IsEmpty())
    {
        GetParentFrame()->SendMessage(WM_COMMAND, ID_INDICATOR_PROBLEMS);
        return;
    }

    CMFCStatusBar::OnLButtonDown(nFlags, point);
}

void showStatus(const char* text)
{
    if (CFrameWnd* const frame = mainFrame(); frame != nullptr)
    {
        frame->SetMessageText(text);
    }
}

void showIdleStatus()
{
    if (CFrameWnd* const frame = mainFrame(); frame != nullptr)
    {
        frame->SetMessageText(AFX_IDS_IDLEMESSAGE);
    }
}
