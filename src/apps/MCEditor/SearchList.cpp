#include "stdafx.h"
#include "SearchList.h"

#include "EditorText.h"
#include "EditorTheme.h"
#include "network/MCNameSearch.h"

#include <numeric>
#include <ranges>
#include <utility>

namespace
{
    /// <summary>Where the system draws the first line's text, in pixels at any scale.</summary>
    constexpr int TEXT_LEFT = 6;
    constexpr int TEXT_TOP = 2;
}

BEGIN_MESSAGE_MAP(SearchList, CListCtrl)
ON_WM_SIZE()
ON_WM_PAINT()
END_MESSAGE_MAP()

void SearchList::start(std::span<const Column> columns, MCOptionalRef<CWnd> search)
{
    _search = search;
    SetExtendedStyle(LVS_EX_FULLROWSELECT | LVS_EX_DOUBLEBUFFER);

    // The columns share the list's width: they have no edges to drag.
    if (CHeaderCtrl* titles = GetHeaderCtrl(); titles != nullptr)
    {
        titles->ModifyStyle(0, HDS_NOSIZING);
    }

    for (const Column& column : columns)
    {
        _shares.push_back(column.share);
        InsertColumn(static_cast<int>(_shares.size()) - 1, column.title != 0 ? resourceText(column.title) : CString(),
                     LVCFMT_LEFT, 0);
    }
}

void SearchList::setLines(std::vector<Line> lines)
{
    const std::vector<size_t> before = allPicked();
    _lines = std::move(lines);
    list(found(), before);
}

void SearchList::search()
{
    const std::vector<size_t> shown = found();
    // What was typed finds a line to take with Enter.
    list(shown,
         isSearching() && !shown.empty() ? std::vector<size_t>{_lines[shown.front()].key} : std::vector<size_t>());

    // Also where the lines are those of before: Enter takes only a line that's seen.
    if (const int item = GetNextItem(-1, LVNI_SELECTED); item >= 0)
    {
        EnsureVisible(item, FALSE);
    }
}

bool SearchList::isSearching() const
{
    CString typed;

    if (_search.has_value())
    {
        _search->get().GetWindowText(typed);
    }

    return !typed.Trim().IsEmpty();
}

std::vector<size_t> SearchList::found() const
{
    if (!isSearching())
    {
        std::vector<size_t> all(_lines.size());
        std::iota(all.begin(), all.end(), size_t{0});
        return all;
    }

    CString typed;
    _search->get().GetWindowText(typed);
    std::vector<MCSearchName> names;
    std::ranges::transform(
        _lines, std::back_inserter(names), [](const Line& line)
        { return MCSearchName{.Name = line.texts.front().GetString(), .Kind = line.kind.GetString()}; });
    return MCSearchNames(names, typed.GetString());
}

void SearchList::list(const std::vector<size_t>& shown, const std::vector<size_t>& picked)
{
    // The same lines stay where they are, wherever the list is scrolled to: only their texts may be new.
    const bool areSame = std::ranges::equal(
        shown, std::views::iota(0, GetItemCount()), {}, [this](size_t place) { return _lines[place].key; },
        [this](int item) { return static_cast<size_t>(GetItemData(item)); });
    SetRedraw(FALSE);

    if (!areSame)
    {
        DeleteAllItems();
    }

    // Narrow until it's known whether the lines need the scroll bar: any wider beside one, and they would get one across too.
    sizeColumns(true);

    for (int item = 0; item < static_cast<int>(shown.size()); item++)
    {
        const Line& line = _lines[shown[static_cast<size_t>(item)]];

        if (!areSame)
        {
            InsertItem(item, CString());
            SetItemData(item, line.key);
        }

        SetItem(item, 0, LVIF_TEXT | LVIF_IMAGE | LVIF_INDENT, line.texts.front(), line.icon, 0, 0, 0, line.indent);

        for (size_t column = 1; column < line.texts.size(); column++)
        {
            SetItemText(item, static_cast<int>(column), line.texts[column]);
        }

        const bool isPicked = std::ranges::contains(picked, line.key);

        if (isPicked != (GetItemState(item, LVIS_SELECTED) != 0))
        {
            SetItemState(item, isPicked ? LVIS_SELECTED | LVIS_FOCUSED : 0, LVIS_SELECTED | LVIS_FOCUSED);
        }

        if (isPicked && !areSame)
        {
            EnsureVisible(item, FALSE);
        }
    }

    SetRedraw(TRUE);
    sizeColumns(needsScrollBar());
    Invalidate();
}

void SearchList::setTexts(size_t key, const std::vector<CString>& texts)
{
    if (const auto line = std::ranges::find(_lines, key, &Line::key); line != _lines.end())
    {
        line->texts = texts;
    }

    for (int item = 0; item < GetItemCount(); item++)
    {
        if (static_cast<size_t>(GetItemData(item)) != key)
        {
            continue;
        }

        for (size_t column = 0; column < texts.size(); column++)
        {
            SetItemText(item, static_cast<int>(column), texts[column]);
        }

        return;
    }
}

std::optional<size_t> SearchList::picked() const
{
    const int item = GetNextItem(-1, LVNI_SELECTED);
    return item < 0 ? std::nullopt : std::optional(static_cast<size_t>(GetItemData(item)));
}

std::vector<size_t> SearchList::allPicked() const
{
    std::vector<size_t> keys;

    for (int item = GetNextItem(-1, LVNI_SELECTED); item >= 0; item = GetNextItem(item, LVNI_SELECTED))
    {
        keys.push_back(static_cast<size_t>(GetItemData(item)));
    }

    return keys;
}

void SearchList::pick(size_t key)
{
    for (int item = 0; item < GetItemCount(); item++)
    {
        const bool isIt = static_cast<size_t>(GetItemData(item)) == key;
        SetItemState(item, isIt ? LVIS_SELECTED | LVIS_FOCUSED : 0, LVIS_SELECTED | LVIS_FOCUSED);

        if (isIt)
        {
            EnsureVisible(item, FALSE);
        }
    }
}

void SearchList::pickNone()
{
    constexpr int ALL = -1;
    SetItemState(ALL, 0, LVIS_SELECTED | LVIS_FOCUSED);
}

void SearchList::pickLastIfNone()
{
    if (const int last = GetItemCount() - 1; last >= 0 && !picked().has_value())
    {
        pick(static_cast<size_t>(GetItemData(last)));
    }
}

bool SearchList::takesKey(const MSG& message)
{
    if (!_search.has_value() || message.message != WM_KEYDOWN || message.hwnd != _search->get().m_hWnd ||
        (message.wParam != VK_UP && message.wParam != VK_DOWN))
    {
        return false;
    }

    SendMessage(WM_KEYDOWN, message.wParam, message.lParam);
    return true;
}

bool SearchList::isEnter(const MSG& message) const
{
    return message.message == WM_KEYDOWN && message.wParam == VK_RETURN &&
           (message.hwnd == m_hWnd || (_search.has_value() && message.hwnd == _search->get().m_hWnd));
}

bool SearchList::isPickChanged(const NMHDR* notice)
{
    const auto& change = *reinterpret_cast<const NMLISTVIEW*>(notice);
    return ((change.uNewState ^ change.uOldState) & LVIS_SELECTED) != 0;
}

void SearchList::OnSize(UINT nType, int cx, int cy)
{
    CListCtrl::OnSize(nType, cx, cy);
    sizeColumns(needsScrollBar());
}

void SearchList::OnPaint()
{
    Default();

    if (!showsEmptyText())
    {
        return;
    }

    CClientDC dc(this);
    CRect line;
    GetClientRect(&line);
    line.DeflateRect(TEXT_LEFT, TEXT_TOP);

    // Under the columns' titles, where the first line is.
    if (hasTitles())
    {
        CRect titles;
        GetHeaderCtrl()->GetWindowRect(&titles);
        line.top += titles.Height();
    }

    // As far in as the lines' own text, which leaves room for a picture.
    if (const CImageList* const pictures = GetImageList(LVSIL_SMALL); pictures != nullptr)
    {
        int width = 0;
        int height = 0;
        ImageList_GetIconSize(pictures->GetSafeHandle(), &width, &height);
        line.left += width;
    }

    CFont* before = dc.SelectObject(GetFont());
    // On its own ground, over the lines between the columns.
    dc.SetBkMode(OPAQUE);
    dc.SetBkColor(EditorTheme::get().colors().field);
    dc.SetTextColor(EditorTheme::get().colors().dimText);
    dc.DrawText(_emptyText, line, DT_LEFT | DT_TOP | DT_SINGLELINE | DT_NOPREFIX | DT_END_ELLIPSIS);
    dc.SelectObject(before);
}

bool SearchList::showsEmptyText() const
{
    return !_emptyText.IsEmpty() && GetItemCount() == 0;
}

bool SearchList::hasTitles() const
{
    return (GetStyle() & LVS_NOCOLUMNHEADER) == 0;
}

bool SearchList::needsScrollBar() const
{
    return GetItemCount() > GetCountPerPage();
}

void SearchList::sizeColumns(bool besideScrollBar)
{
    if (_shares.empty())
    {
        return;
    }

    CRect client;
    GetClientRect(&client);
    const int bar = GetSystemMetrics(SM_CXVSCROLL);
    const int width = client.Width() + ((GetStyle() & WS_VSCROLL) != 0 ? bar : 0);
    const int shares = std::accumulate(_shares.begin(), _shares.end(), 0);
    // The last takes what's left.
    int rest = besideScrollBar ? width - bar : width;

    for (size_t column = 0; column < _shares.size(); column++)
    {
        // The text of an empty list has the whole width, unless the columns have titles to show.
        const bool isLast = column + 1 == _shares.size() || (showsEmptyText() && !hasTitles());
        const int share = isLast ? rest : (width - bar) * _shares[column] / shares;
        SetColumnWidth(static_cast<int>(column), share);
        rest -= share;
    }
}
