#include "stdafx.h"
#include "EditorStatusBar.h"
#include "EditorIcons.h"
#include "EditorTheme.h"

namespace
{
    /// <summary>The panes' places: the problems' and the menu prompt's.</summary>
    constexpr int PROBLEMS_PANE = 0;
    constexpr int PROMPT_PANE = 1;
    // The layout, in pixels at the standard scale.
    constexpr int PADDING = 8;
    constexpr int ICON_SIZE = 16;
    constexpr int GAP = 7;

    int scaled(int size)
    {
        return EditorTheme::get().scaled(size);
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
        SetPaneInfo(pane, GetItemID(pane), GetPaneStyle(pane), 0);
    }

    setProblemCount("");
    return true;
}

void EditorStatusBar::showText(int pane, const CString& text)
{
    CClientDC dc(this);
    CFont* const old = dc.SelectObject(&GetGlobalData()->fontRegular);
    const int needed = dc.GetTextExtent(text).cx;
    dc.SelectObject(old);
    UINT id = 0;
    UINT style = 0;
    int width = 0;
    GetPaneInfo(pane, id, style, width);

    static int lines = 0;
    const auto say = [&](const char* step)
    {
        CRect at;
        GetItemRect(pane, &at);
        UINT id2 = 0;
        UINT style2 = 0;
        int width2 = 0;
        GetPaneInfo(pane, id2, style2, width2);
        CRect bar;
        GetClientRect(&bar);
        FILE* file = nullptr;

        if (lines++ < 4000 && fopen_s(&file, "C:\\Users\\TestUser\\mctools\\panes.txt", "a") == 0)
        {
            fprintf(file, "%s pane %d '%s' needed %d width %d rect %ld-%ld bar %ld visible %d\n", step, pane,
                    static_cast<LPCTSTR>(text), needed, width2, at.left, at.right, bar.right, IsWindowVisible());
            fclose(file);
        }
    };

    if (needed > width)
    {
        say("before");
        SetPaneInfo(pane, id, style, needed);
        say(" info");
        RecalcLayout();
        say(" recalc");
        CRect client;
        GetClientRect(&client);
        SendMessage(WM_SIZE, SIZE_RESTORED, MAKELPARAM(client.Width(), client.Height()));
        say(" size");
        Invalidate();
    }
    else if (pane == 2)
    {
        say("same");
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
