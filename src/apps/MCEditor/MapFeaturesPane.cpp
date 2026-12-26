#include "stdafx.h"
#include "MapFeaturesPane.h"
#include "DialogTheme.h"
#include "EditorText.h"
#include "EditorTheme.h"
#include "MapView.h"

namespace
{
    /// <summary>The ids of the pane's scroll bar and list.</summary>
    constexpr UINT SCROLL_BAR_ID = 1;
    constexpr UINT CATEGORY_LIST_ID = 2;
    constexpr UINT SEARCH_BOX_ID = 3;
    /// <summary>The pane's message to itself to look for the matches again.</summary>
    constexpr UINT WM_SEARCH_AGAIN = WM_APP + 1;
    /// <summary>The largest a picture is shown, over its size at the screen's scale.</summary>
    constexpr float LARGEST_PICTURE = 1.1f;

    // The layout, in pixels at the standard scale.
    constexpr int TAB_HEIGHT = 32;
    constexpr int TAB_LINE = 2;
    constexpr int SIDE_MARGIN = 12;
    constexpr int TOP_MARGIN = 10;
    constexpr int ROW_GAP = 9;
    constexpr int FIELD_HEIGHT = 26;
    constexpr int CORNER_RADIUS = 4;
    constexpr int MARK_SIZE = 15;
    constexpr int MARK_GAP = 6;
    constexpr int CHOICE_GAP = 16;
    constexpr int CHOICE_HEIGHT = 20;
    constexpr int TILE_WIDTH = 66;
    constexpr int TILE_BOX_HEIGHT = 58;
    constexpr int TILE_NAME_HEIGHT = 18;
    constexpr int TILE_NAME_SECOND_LINE = 13;
    constexpr int TILE_NAME_TOP = 2;
    constexpr int TILE_GAP = 6;
    constexpr int PICTURE_MARGIN = 3;
    constexpr float PICKED_EDGE = 2.0f;
    constexpr int HEADING_HEIGHT = 16;
    constexpr int HEADING_TOP = 12;
    constexpr int HEADING_BOTTOM = 7;

    /// <summary><paramref name="size"/> at the screen's scale.</summary>
    int scaled(int size)
    {
        return EditorTheme::get().scaled(size);
    }

    /// <summary>Draws <paramref name="text"/> in <paramref name="rect"/> on one line, cut with dots where it's too long.</summary>
    void drawText(CDC& dc, CFont& font, const CString& text, CRect rect, COLORREF color, UINT align)
    {
        CFont* old = dc.SelectObject(&font);
        dc.SetBkMode(TRANSPARENT);
        dc.SetTextColor(color);
        dc.DrawText(text, rect, align | DT_SINGLELINE | DT_VCENTER | DT_END_ELLIPSIS | DT_NOPREFIX);
        dc.SelectObject(old);
    }
}

BEGIN_MESSAGE_MAP(MapFeaturesPane, EditorPane)
ON_WM_CREATE()
ON_WM_PAINT()
ON_WM_SIZE()
ON_WM_LBUTTONDOWN()
ON_WM_MOUSEMOVE()
ON_WM_MOUSELEAVE()
ON_WM_MOUSEWHEEL()
ON_WM_VSCROLL()
ON_CBN_SELCHANGE(CATEGORY_LIST_ID, &MapFeaturesPane::OnCategoryPicked)
ON_CBN_CLOSEUP(CATEGORY_LIST_ID, &MapFeaturesPane::OnCategoriesClosed)
ON_MESSAGE(WM_SEARCH_AGAIN, &MapFeaturesPane::OnSearchAgain)
END_MESSAGE_MAP()

int MapFeaturesPane::OnCreate(LPCREATESTRUCT lpCreateStruct)
{
    if (EditorPane::OnCreate(lpCreateStruct) == -1 ||
        !_scrollBar.Create(WS_CHILD | SBS_VERT, CRect(0, 0, 0, 0), this, SCROLL_BAR_ID) ||
        !_categoryList.Create(WS_CHILD | DROP_DOWN_STYLE, CRect(0, 0, 0, 0), this, CATEGORY_LIST_ID) ||
        !_search.create(*this, SEARCH_BOX_ID, IDS_SEARCH, &ThemeColors::pane, *this, true))
    {
        return -1;
    }

    _categoryList.SetFont(&EditorTheme::get().font());
    themeDropDown(_categoryList.m_hWnd, scaled(FIELD_HEIGHT));
    EnableToolTips(TRUE);
    return 0;
}

void MapFeaturesPane::themeChanged()
{
    EditorTheme::get().themeScrollBars(_scrollBar.m_hWnd);
    themeDropDown(_categoryList.m_hWnd, scaled(FIELD_HEIGHT));
    _categoryList.Invalidate(FALSE);
    _search.themeChanged();
}

void MapFeaturesPane::setMultiplayer(bool multiplayer)
{
    // Another map's tiles and buildings may be others.
    _search.clear();
    _pieces.start(multiplayer);
    showListed();
}

void MapFeaturesPane::cyclePage(int32_t delta)
{
    if (delta != 0)
    {
        _search.clear();
    }

    _pieces.cyclePage(delta);
    showListed();
}

void MapFeaturesPane::searchChanged()
{
    _marked.reset();
    _scroll = 0;
    _pieces.search(_search.text());
    showListed();

    if (_pieces.isSearching())
    {
        OnUpdateCmdUI(nullptr, FALSE);
    }
}

LRESULT MapFeaturesPane::OnSearchAgain([[maybe_unused]] WPARAM wParam, [[maybe_unused]] LPARAM lParam)
{
    if (_pieces.isSearching())
    {
        const int scroll = _scroll;
        searchChanged();
        scrollTo(scroll);
    }

    return 0;
}

bool MapFeaturesPane::searchKey(UINT key, [[maybe_unused]] bool shift)
{
    // With nothing typed there are no matches to go through.
    if (!_pieces.isSearching() && key != VK_ESCAPE && key != VK_TAB)
    {
        return key == VK_RETURN;
    }

    switch (key)
    {
        case VK_RETURN:
        {
            if (!_pieces.found().empty())
            {
                // One already picked stays picked.
                if (const size_t index = _marked.value_or(0); !_pieces.found()[index].isPicked)
                {
                    _pieces.pickFound(index);
                    showPicked();
                }

                focusMap();
            }

            return true;
        }

        case VK_ESCAPE:
        {
            _search.clear();
            focusMap();
            return true;
        }

        case VK_TAB:
        {
            focusMap();
            return true;
        }

        case VK_UP:
        case VK_DOWN:
        {
            markRow(key == VK_DOWN);
            showMarked();
            return true;
        }

        case VK_PRIOR:
        case VK_NEXT:
        {
            for (int moved = lineHeight(); moved <= _grid.Height(); moved += lineHeight())
            {
                markRow(key == VK_NEXT);
            }

            showMarked();
            return true;
        }

        case VK_LEFT:
        case VK_RIGHT:
        {
            // The text's own until a match is marked.
            if (!_marked.has_value())
            {
                return false;
            }

            _marked = key == VK_LEFT ? *_marked - (*_marked > 0 ? 1 : 0)
                                     : (std::min)(*_marked + 1, _pieces.found().size() - 1);
            showMarked();
            return true;
        }

        default:
            return false;
    }
}

void MapFeaturesPane::markRow(bool down)
{
    if (!_marked.has_value())
    {
        if (down && !_pieces.found().empty())
        {
            _marked = 0;
        }

        return;
    }

    // The nearest row that way, then the nearest picture in it.
    const CRect from = tileRect(*_marked);
    std::optional<size_t> best;
    std::pair<int, int> bestDistance;

    for (size_t i = 0; i < _pieces.found().size(); i++)
    {
        const CRect rect = tileRect(i);
        const int rows = down ? rect.top - from.top : from.top - rect.top;
        const std::pair<int, int> distance(rows, std::abs(rect.left - from.left));

        if (rows > 0 && (!best.has_value() || distance < bestDistance))
        {
            best = i;
            bestDistance = distance;
        }
    }

    if (best.has_value() || !down)
    {
        _marked = best;
    }
}

void MapFeaturesPane::showMarked()
{
    if (!_marked.has_value())
    {
        scrollTo(0);
        Invalidate(FALSE);
        return;
    }

    const CRect rect = tileRect(*_marked);

    // A group's first row shows with its name.
    const int above = *_marked - groupOf(*_marked).first < static_cast<size_t>(_columns)
                          ? scaled(HEADING_TOP + HEADING_HEIGHT + HEADING_BOTTOM)
                          : 0;

    if (rect.top - above < _grid.top)
    {
        scrollTo(_scroll + rect.top - above - _grid.top);
    }
    else if (rect.bottom > _grid.bottom)
    {
        scrollTo(_scroll + rect.bottom - _grid.bottom);
    }

    Invalidate(FALSE);
}

void MapFeaturesPane::takePiece(UINT command)
{
    if (CView* view = activeView(); view != nullptr)
    {
        // The view asks for the picked picture's data as it takes the command.
        view->SendMessage(WM_COMMAND, command);
    }
}

void MapFeaturesPane::takeBuilding(int32_t id, int32_t side)
{
    if (CView* view = activeView(); view != nullptr)
    {
        view->SendMessage(WM_EDITOR_SELECT_OBJECT, static_cast<WPARAM>(id), side);
    }
}

void MapFeaturesPane::takeUnit(int32_t id, int32_t sideAndVariant)
{
    if (CView* view = activeView(); view != nullptr)
    {
        view->SendMessage(WM_EDITOR_SELECT_MOVER, static_cast<WPARAM>(id), sideAndVariant);
    }
}

CommandState MapFeaturesPane::stateOfPiece(UINT command)
{
    /// Takes a command's state as the view tells it.
    class TileState : public CCmdUI
    {
    public:
        void Enable(BOOL bOn = TRUE) override
        {
            m_bEnableChanged = TRUE;
            state.isEnabled = bOn != FALSE;
        }

        void SetCheck(int nCheck = 1) override { state.isChecked = nCheck != 0; }
        void SetText([[maybe_unused]] LPCTSTR lpszText) override {}

        CommandState state;
    };

    TileState told;

    if (CView* view = activeView(); view != nullptr)
    {
        told.m_nID = command;
        told.m_nIndexMax = 1;
        told.DoUpdate(view, FALSE);
    }

    return told.state;
}

void MapFeaturesPane::showListed()
{
    if (_shownListing == _pieces.listing())
    {
        return;
    }

    _shownListing = _pieces.listing();

    // One opened stays as it is while another of its lines is chosen.
    if (_listedPage != _pieces.page())
    {
        _listedPage = _pieces.page();
        _categoryList.ResetContent();

        for (const PieceKind& kind : _pieces.kinds())
        {
            _categoryList.AddString(kind.name);
        }
    }

    _categoryList.SetCurSel(_pieces.kind());
    // The matches of a search stay where they are.
    _scroll = _pieces.isSearching() ? _scroll : 0;
    layOut();
}

void MapFeaturesPane::showPicked()
{
    showListed();
    OnUpdateCmdUI(nullptr, FALSE);
    Invalidate(FALSE);
}

void MapFeaturesPane::OnCategoryPicked()
{
    const int chosen = _categoryList.GetCurSel();

    if (chosen != CB_ERR && chosen != _pieces.kind())
    {
        _pieces.showKind(chosen);
        showListed();
    }
}

void MapFeaturesPane::OnCategoriesClosed()
{
    focusMap();
}

LRESULT MapFeaturesPane::WindowProc(UINT message, WPARAM wParam, LPARAM lParam)
{
    return answerDropDown(message, lParam) ? TRUE : EditorPane::WindowProc(message, wParam, lParam);
}

void MapFeaturesPane::OnUpdateCmdUI([[maybe_unused]] CFrameWnd* pTarget, [[maybe_unused]] BOOL bDisableIfNoHndlr)
{
    if (activeView() == nullptr)
    {
        return;
    }

    // Of the matches, those that show, and the one Enter picks.
    const bool changed = _pieces.update(
        [&](size_t match)
        {
            CRect visible;
            return visible.IntersectRect(tileRect(match), _grid) != FALSE || match == _marked.value_or(0);
        });

    if (_pieces.isSearching() && _pieces.showsChoices() != (_choicesLine > 0))
    {
        layOut();
    }

    if (changed)
    {
        Invalidate(FALSE);
    }
}

std::vector<MapFeaturesPane::Choice> MapFeaturesPane::choicesOf(const std::vector<MapFeaturesModel::Choice>& offered)
{
    std::vector<Choice> choices;
    std::ranges::transform(offered, std::back_inserter(choices), [](const MapFeaturesModel::Choice& choice)
                           { return Choice{.label = choice.label, .value = choice.value}; });
    return choices;
}

int MapFeaturesPane::layOutChoices(CDC& dc, std::vector<Choice>& choices, int left, int right, int top) const
{
    int x = left;
    int y = top;

    for (Choice& choice : choices)
    {
        const int width = scaled(MARK_SIZE) + scaled(MARK_GAP) + dc.GetTextExtent(choice.label).cx;

        if (x > left && x + width > right)
        {
            x = left;
            y += scaled(CHOICE_HEIGHT);
        }

        choice.rect = CRect(CPoint(x, y), CSize(width, scaled(CHOICE_HEIGHT)));
        x += width + scaled(CHOICE_GAP);
    }

    return choices.empty() ? top : y + scaled(CHOICE_HEIGHT) + scaled(ROW_GAP);
}

void MapFeaturesPane::layOut()
{
    if (m_hWnd == nullptr)
    {
        return;
    }

    CRect client;
    GetClientRect(&client);

    const int left = scaled(SIDE_MARGIN);
    const int right = client.right - scaled(SIDE_MARGIN);
    int y = scaled(TOP_MARGIN);
    _search.MoveWindow(left, y, (std::max)(0, right - left), scaled(SearchBox::HEIGHT));
    y += scaled(SearchBox::HEIGHT);
    _tabRects.fill(CRect(0, 0, 0, 0));

    // The matches take the place of the tabs and of the list of kinds.
    if (!_pieces.isSearching())
    {
        y += scaled(TOP_MARGIN);

        constexpr auto PAGE_COUNT = static_cast<int>(PiecePage::Count);

        for (int i = 0; i < PAGE_COUNT; i++)
        {
            _tabRects[static_cast<size_t>(i)] = CRect(client.Width() * i / PAGE_COUNT, y,
                                                      client.Width() * (i + 1) / PAGE_COUNT, y + scaled(TAB_HEIGHT));
        }

        y += scaled(TAB_HEIGHT) + scaled(TOP_MARGIN);
    }

    const bool showsKinds = !_pieces.kinds().empty() && !_pieces.isSearching();

    if (showsKinds)
    {
        _categoryList.MoveWindow(left, y, right - left, scaled(FIELD_HEIGHT));
        y += scaled(FIELD_HEIGHT) + scaled(ROW_GAP);
    }

    _categoryList.ShowWindow(showsKinds ? SW_SHOWNA : SW_HIDE);
    int bottom = client.bottom;
    _choicesLine = 0;
    CClientDC dc(this);
    CFont* old = dc.SelectObject(&EditorTheme::get().font());

    _sides = choicesOf(_pieces.sides());
    _variants = choicesOf(_pieces.variants());

    if (_pieces.showsChoices())
    {
        const auto place = [&](int top)
        { return layOutChoices(dc, _variants, left, right, layOutChoices(dc, _sides, left, right, top)); };

        if (_pieces.isSearching())
        {
            // Under the matches, so that those don't move as one is picked.
            _choicesLine = (std::max)(y, bottom - place(0) - scaled(ROW_GAP));
            place(_choicesLine + scaled(ROW_GAP));
            bottom = _choicesLine;
        }
        else
        {
            y = place(y);
        }
    }

    _groups.clear();

    if (_pieces.isSearching())
    {
        std::ranges::transform(_pieces.groups(), std::back_inserter(_groups),
                               [](const MapFeaturesModel::Group& group)
                               {
                                   return TileGroup{.heading = CStringW(CA2W(group.heading.c_str(), CP_UTF8)),
                                                    .first = group.first,
                                                    .count = group.count};
                               });
    }
    else
    {
        _groups.push_back({.count = _pieces.tiles().size()});
    }

    // The pictures fill the rows, with the scroll bar beside them when they don't all fit.
    dc.SelectObject(&EditorTheme::get().smallFont());
    const int gap = scaled(TILE_GAP);
    _grid = CRect(left, y, right, (std::max)(y, bottom));
    const int barWidth = GetSystemMetrics(SM_CXVSCROLL);
    int height = placeGroups(dc, _grid.Width());
    const bool scrolls = height > _grid.Height() && _grid.Width() > barWidth;

    if (scrolls)
    {
        // The bar takes the margin first.
        _grid.right = client.right - barWidth - gap;
        height = placeGroups(dc, _grid.Width());
        _scrollBar.MoveWindow(client.right - barWidth, _grid.top, barWidth, _grid.Height());
        SCROLLINFO info = {sizeof(SCROLLINFO), SIF_RANGE | SIF_PAGE};
        info.nMax = height;
        info.nPage = static_cast<UINT>(_grid.Height());
        _scrollBar.SetScrollInfo(&info);
    }

    dc.SelectObject(old);
    _scrollBar.ShowWindow(scrolls ? SW_SHOWNA : SW_HIDE);
    _scroll = scrolls ? (std::min)(_scroll, height - _grid.Height()) : 0;
    _scrollBar.SetScrollPos(_scroll);
    _hot = {};
    Invalidate(FALSE);
}

int MapFeaturesPane::placeGroups(CDC& dc, int width)
{
    const int gap = scaled(TILE_GAP);
    _columns = (std::max)(1, (width + gap) / (scaled(TILE_WIDTH) + gap));
    _tileWidth = (width - gap * (_columns - 1)) / _columns;
    const std::vector<Tile>& tiles = shownTiles();
    int y = 0;

    for (TileGroup& group : _groups)
    {
        if (!group.heading.IsEmpty())
        {
            group.headingTop = y + scaled(HEADING_TOP);
            y = group.headingTop + scaled(HEADING_HEIGHT) + scaled(HEADING_BOTTOM);
        }

        // The names have two lines where one wouldn't fit them all.
        int widestName = 0;

        for (size_t i = group.first; i < group.first + group.count; i++)
        {
            widestName = (std::max)(widestName, static_cast<int>(dc.GetTextExtent(tiles[i].piece.name).cx));
        }

        group.top = y;
        group.twoLineNames = widestName > _tileWidth;
        group.tileHeight = scaled(TILE_BOX_HEIGHT);

        if (widestName > 0)
        {
            group.tileHeight += scaled(TILE_NAME_HEIGHT) + (group.twoLineNames ? scaled(TILE_NAME_SECOND_LINE) : 0);
        }

        const int rows = (static_cast<int>(group.count) + _columns - 1) / _columns;
        y += rows * (group.tileHeight + gap);
    }

    return y;
}

const MapFeaturesPane::TileGroup& MapFeaturesPane::groupOf(size_t index) const
{
    return *std::prev(std::ranges::upper_bound(_groups, index, {}, &TileGroup::first));
}

int MapFeaturesPane::lineHeight() const
{
    return (_groups.empty() ? scaled(TILE_BOX_HEIGHT) : _groups.front().tileHeight) + scaled(TILE_GAP);
}

CRect MapFeaturesPane::tileRect(size_t index) const
{
    const int gap = scaled(TILE_GAP);
    const TileGroup& group = groupOf(index);
    const int place = static_cast<int>(index - group.first);
    const int column = place % _columns;
    const int row = place / _columns;
    return CRect(CPoint(_grid.left + column * (_tileWidth + gap),
                        _grid.top + group.top + row * (group.tileHeight + gap) - _scroll),
                 CSize(_tileWidth, group.tileHeight));
}

MapFeaturesPane::Hit MapFeaturesPane::hitTest(CPoint point) const
{
    for (size_t i = 0; i < _tabRects.size(); i++)
    {
        if (_tabRects[i].PtInRect(point))
        {
            return {Part::Tab, i};
        }
    }

    const bool choices = _pieces.showsChoices();

    for (size_t i = 0; choices && _pieces.canChooseSide() && i < _sides.size(); i++)
    {
        if (_sides[i].rect.PtInRect(point))
        {
            return {Part::Side, i};
        }
    }

    for (size_t i = 0; choices && _pieces.canChooseVariant() && i < _variants.size(); i++)
    {
        if (_variants[i].rect.PtInRect(point))
        {
            return {Part::Variant, i};
        }
    }

    for (size_t i = 0; _grid.PtInRect(point) && i < shownTiles().size(); i++)
    {
        if (tileRect(i).PtInRect(point))
        {
            return {Part::Tile, i};
        }
    }

    return {};
}

void MapFeaturesPane::OnLButtonDown([[maybe_unused]] UINT nFlags, CPoint point)
{
    const Hit hit = hitTest(point);

    switch (hit.part)
    {
        case Part::Tab:
        {
            if (const auto page = static_cast<PiecePage>(hit.index); !_pieces.isStarted() || page != _pieces.page())
            {
                _pieces.showPage(page);
                showListed();
            }

            break;
        }

        case Part::Side:
        {
            _pieces.setSide(_sides[hit.index].value);
            showPicked();
            break;
        }

        case Part::Variant:
        {
            _pieces.setVariant(_variants[hit.index].value);
            showPicked();
            break;
        }

        case Part::Tile:
        {
            _marked.reset();
            _pieces.isSearching() ? _pieces.pickFound(hit.index) : _pieces.pick(hit.index);
            showPicked();

            break;
        }

        case Part::None:
            break;
    }

    // The keys work on the map whatever is picked here.
    focusMap();
}

void MapFeaturesPane::OnMouseMove(UINT nFlags, CPoint point)
{
    const Hit hit = hitTest(point);

    if (hit != _hot)
    {
        _hot = hit;
        TRACKMOUSEEVENT track = {sizeof(TRACKMOUSEEVENT), TME_LEAVE, m_hWnd, 0};
        TrackMouseEvent(&track);
        Invalidate(FALSE);
    }

    EditorPane::OnMouseMove(nFlags, point);
}

void MapFeaturesPane::OnMouseLeave()
{
    _hot = {};
    Invalidate(FALSE);
    EditorPane::OnMouseLeave();
}

BOOL MapFeaturesPane::OnMouseWheel([[maybe_unused]] UINT nFlags, short zDelta, [[maybe_unused]] CPoint pt)
{
    scrollTo(_scroll - zDelta * lineHeight() / WHEEL_DELTA);
    return TRUE;
}

void MapFeaturesPane::OnVScroll(UINT nSBCode, [[maybe_unused]] UINT nPos, [[maybe_unused]] CScrollBar* pScrollBar)
{
    const int line = lineHeight();

    switch (nSBCode)
    {
        case SB_LINEUP:
        {
            scrollTo(_scroll - line);
            break;
        }

        case SB_LINEDOWN:
        {
            scrollTo(_scroll + line);
            break;
        }

        case SB_PAGEUP:
        {
            scrollTo(_scroll - _grid.Height());
            break;
        }

        case SB_PAGEDOWN:
        {
            scrollTo(_scroll + _grid.Height());
            break;
        }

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

void MapFeaturesPane::scrollTo(int position)
{
    if (!_scrollBar.IsWindowVisible())
    {
        return;
    }

    SCROLLINFO info = {sizeof(SCROLLINFO)};
    _scrollBar.GetScrollInfo(&info, SIF_RANGE | SIF_PAGE);
    _scroll = std::clamp(position, 0, (std::max)(0, info.nMax - static_cast<int>(info.nPage)));
    _scrollBar.SetScrollPos(_scroll);
    Invalidate(FALSE);
}

INT_PTR MapFeaturesPane::OnToolHitTest(CPoint point, TOOLINFO* pTI) const
{
    const Hit hit = hitTest(point);

    if (hit.part != Part::Tile || shownTiles()[hit.index].piece.name.IsEmpty())
    {
        return -1;
    }

    if (pTI != nullptr)
    {
        pTI->hwnd = m_hWnd;
        pTI->uId = hit.index + 1;
        pTI->rect = tileRect(hit.index);
        // MFC frees the text.
        pTI->lpszText = _strdup(shownTiles()[hit.index].piece.name);
    }

    return static_cast<INT_PTR>(hit.index + 1);
}

void MapFeaturesPane::OnSize(UINT nType, int cx, int cy)
{
    EditorPane::OnSize(nType, cx, cy);
    layOut();
}

void MapFeaturesPane::OnPaint()
{
    CPaintDC paintDc(this);
    CRect client;
    GetClientRect(&client);
    const BufferedPaint paint(paintDc.GetSafeHdc(), client);
    CDC& dc = *CDC::FromHandle(paint.dc());
    fillRect(paint.dc(), client, EditorTheme::get().colors().pane);

    if (!_pieces.isSearching())
    {
        drawTabs(dc);
    }

    if (_pieces.showsChoices())
    {
        drawChoices(dc, _sides, _pieces.side(), _pieces.canChooseSide(), Part::Side);
        drawChoices(dc, _variants, _pieces.variant(), _pieces.canChooseVariant(), Part::Variant);
    }

    if (_choicesLine > 0)
    {
        fillRect(paint.dc(), CRect(0, _choicesLine, client.right, _choicesLine + 1), EditorTheme::get().colors().line);
    }

    const int saved = dc.SaveDC();
    dc.IntersectClipRect(_grid);

    if (_pieces.isSearching())
    {
        drawHeadings(dc);
    }

    for (size_t i = 0; i < shownTiles().size(); i++)
    {
        drawTile(dc, i);
    }

    dc.RestoreDC(saved);
}

void MapFeaturesPane::drawHeadings(CDC& dc) const
{
    EditorTheme& theme = EditorTheme::get();
    CRect line(_grid.left, _grid.top + scaled(HEADING_TOP), _grid.right, 0);
    line.bottom = line.top + scaled(HEADING_HEIGHT);

    if (_pieces.found().empty())
    {
        drawText(dc, theme.font(), resourceText(IDS_NO_MATCHES), line, theme.colors().dimText, DT_LEFT);
        return;
    }

    CFont* old = dc.SelectObject(&theme.font());
    dc.SetBkMode(TRANSPARENT);
    dc.SetTextColor(theme.colors().dimText);

    for (const TileGroup& group : _groups)
    {
        line.MoveToY(_grid.top + group.headingTop - _scroll);
        DrawTextW(dc.GetSafeHdc(), group.heading, -1, &line,
                  DT_LEFT | DT_SINGLELINE | DT_VCENTER | DT_END_ELLIPSIS | DT_NOPREFIX);
    }

    dc.SelectObject(old);
}

void MapFeaturesPane::drawTabs(CDC& dc) const
{
    EditorTheme& theme = EditorTheme::get();
    const ThemeColors& colors = theme.colors();

    for (size_t i = 0; i < _tabRects.size(); i++)
    {
        const CRect& rect = _tabRects[i];
        const bool shown = _pieces.isStarted() && static_cast<PiecePage>(i) == _pieces.page();
        const bool hot = _hot == Hit{Part::Tab, i};

        if (hot && !shown)
        {
            fillRounded(dc.GetSafeHdc(), rect, 0, colors.hover, theme.hotEdge(colors.hover));
        }

        drawText(dc, shown ? theme.boldFont() : theme.font(), pageName(static_cast<PiecePage>(i)), rect,
                 shown || hot ? colors.text : colors.dimText, DT_CENTER);
        CRect line = rect;
        line.top = rect.bottom - (shown ? scaled(TAB_LINE) : 1);
        fillRect(dc.GetSafeHdc(), line, shown ? colors.accent : colors.line);
    }
}

void MapFeaturesPane::drawChoices(CDC& dc, const std::vector<Choice>& choices, int32_t chosen, bool enabled,
                                  Part part) const
{
    EditorTheme& theme = EditorTheme::get();
    const ThemeColors& colors = theme.colors();

    for (size_t i = 0; i < choices.size(); i++)
    {
        const Choice& choice = choices[i];
        const int size = scaled(MARK_SIZE);
        const CRect mark(CPoint(choice.rect.left, choice.rect.top + (choice.rect.Height() - size) / 2),
                         CSize(size, size));
        drawRadioMark(dc.GetSafeHdc(), mark, choice.value == chosen, enabled, _hot == Hit{part, i});
        CRect text = choice.rect;
        text.left = mark.right + scaled(MARK_GAP);
        drawText(dc, theme.font(), choice.label, text, enabled ? colors.text : colors.disabledText, DT_LEFT);
    }
}

void MapFeaturesPane::drawTile(CDC& dc, size_t index)
{
    const CRect rect = tileRect(index);
    CRect visible;

    if (!visible.IntersectRect(rect, _grid))
    {
        return;
    }

    EditorTheme& theme = EditorTheme::get();
    const ThemeColors& colors = theme.colors();

    if (shownTiles()[index].picture == nullptr)
    {
        _pieces.foundPicture(index);

        if (_pieces.hasLostMatch())
        {
            PostMessage(WM_SEARCH_AGAIN);
        }
    }

    const Tile& tile = shownTiles()[index];
    const bool marked = _pieces.isSearching() && _marked == index;
    const bool hot = _hot == Hit{Part::Tile, index} && tile.isEnabled;
    CRect box = rect;
    box.bottom = rect.top + scaled(TILE_BOX_HEIGHT);
    const COLORREF ground = tile.isPicked ? colors.on : colors.tile;
    COLORREF edge = ground;

    if (tile.isPicked || marked)
    {
        edge = colors.accent;
    }
    else if (hot)
    {
        edge = colors.underEdge;
    }

    fillRounded(dc.GetSafeHdc(), box, scaled(CORNER_RADIUS), ground, edge, tile.isPicked ? PICKED_EDGE : 1.0f);
    CRect picture = box;
    picture.DeflateRect(scaled(PICTURE_MARGIN), scaled(PICTURE_MARGIN));
    tile.picture->draw(dc.GetSafeHdc(), picture,
                       LARGEST_PICTURE * static_cast<float>(scaled(USER_DEFAULT_SCREEN_DPI)) / USER_DEFAULT_SCREEN_DPI,
                       tile.isEnabled);
    CRect name = rect;
    name.top = box.bottom;
    const COLORREF color = tile.isPicked || marked || hot ? colors.text : colors.dimText;

    if (!groupOf(index).twoLineNames)
    {
        drawText(dc, theme.smallFont(), tile.piece.name, name, color, DT_CENTER);
        return;
    }

    name.top += scaled(TILE_NAME_TOP);
    CFont* old = dc.SelectObject(&theme.smallFont());
    dc.SetBkMode(TRANSPARENT);
    dc.SetTextColor(color);
    dc.DrawText(tile.piece.name, name, DT_CENTER | DT_WORDBREAK | DT_END_ELLIPSIS | DT_NOPREFIX);
    dc.SelectObject(old);
}
