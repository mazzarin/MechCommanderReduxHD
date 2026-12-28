#include "stdafx.h"
#include "FindingsList.h"

#include "EditorIcons.h"
#include "EditorTheme.h"

#include <algorithm>
#include <utility>

namespace
{
    // The layout, in pixels at the standard scale.
    constexpr int SIGN_SIZE = 14;
    constexpr int GAP = 6;
    constexpr int SPACE = 3;
    /// <summary>The most a list box takes for the height of a line.</summary>
    constexpr int TALLEST = 255;
    constexpr UINT TEXT_FORMAT = DT_LEFT | DT_TOP | DT_WORDBREAK | DT_NOPREFIX;

    int scaled(int size)
    {
        return EditorTheme::get().scaled(size);
    }

    /// <summary>The left of the text in a list whose left is <paramref name="left"/>.</summary>
    int textLeft(int left)
    {
        return left + scaled(GAP) + scaled(SIGN_SIZE) + scaled(GAP);
    }
}

BEGIN_MESSAGE_MAP(FindingsList, CListBox)
ON_WM_SIZE()
END_MESSAGE_MAP()

void FindingsList::show(std::vector<Finding> findings)
{
    if (findings == _findings)
    {
        return;
    }

    _findings = std::move(findings);
    SetRedraw(FALSE);
    ResetContent();

    for (const Finding& finding : _findings)
    {
        AddString(finding.text);
    }

    SetRedraw(TRUE);
    Invalidate();
}

int FindingsList::heightOf(const CString& text)
{
    // With the scroll bar's room taken, there or not: the lines then stay as they are when it comes.
    CRect window;
    GetWindowRect(&window);
    CRect lines(textLeft(0), 0, window.Width() - GetSystemMetrics(SM_CXVSCROLL) - scaled(GAP), 0);
    CClientDC dc(this);
    CFont* before = dc.SelectObject(GetFont());
    dc.DrawText(text, lines, TEXT_FORMAT | DT_CALCRECT);
    dc.SelectObject(before);
    return (std::min)((std::max)(lines.Height(), scaled(SIGN_SIZE)) + 2 * scaled(SPACE), TALLEST);
}

void FindingsList::MeasureItem(LPMEASUREITEMSTRUCT lpMeasureItemStruct)
{
    if (const size_t index = lpMeasureItemStruct->itemID; index < _findings.size())
    {
        lpMeasureItemStruct->itemHeight = static_cast<UINT>(heightOf(_findings[index].text));
    }
}

void FindingsList::DrawItem(LPDRAWITEMSTRUCT lpDrawItemStruct)
{
    const size_t index = lpDrawItemStruct->itemID;

    if (index >= _findings.size())
    {
        return;
    }

    const HDC dc = lpDrawItemStruct->hDC;
    const ThemeColors& colors = EditorTheme::get().colors();
    const Finding& finding = _findings[index];
    const bool isMistake = finding.tone == FindingTone::Mistake;
    CRect line = lpDrawItemStruct->rcItem;
    fillRect(dc, line, (lpDrawItemStruct->itemState & ODS_SELECTED) != 0 ? colors.on : colors.field);

    CDC& drawn = *CDC::FromHandle(dc);
    CFont* before = drawn.SelectObject(GetFont());
    TEXTMETRIC letters = {};
    drawn.GetTextMetrics(&letters);
    line.top += scaled(SPACE);

    // Beside the first line's middle.
    const int size = scaled(SIGN_SIZE);
    const CRect sign(CPoint(line.left + scaled(GAP), line.top + (letters.tmHeight - size) / 2), CSize(size, size));
    drawIcon(dc, isMistake ? EditorIcon::Stop : EditorIcon::Warning, sign, size,
             isMistake ? colors.stop : colors.warning);

    line.left = textLeft(line.left);
    line.right -= scaled(GAP);
    drawn.SetBkMode(TRANSPARENT);
    drawn.SetTextColor(colors.text);
    drawn.DrawText(finding.text, line, TEXT_FORMAT);
    drawn.SelectObject(before);
}

void FindingsList::OnSize(UINT nType, int cx, int cy)
{
    CListBox::OnSize(nType, cx, cy);

    for (int index = 0; index < GetCount(); index++)
    {
        SetItemHeight(index, static_cast<UINT>(heightOf(_findings[static_cast<size_t>(index)].text)));
    }

    Invalidate();
}
