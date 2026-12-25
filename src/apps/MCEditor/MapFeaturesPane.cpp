#include "stdafx.h"
#include "MapFeaturesPane.h"
#include "DialogTheme.h"
#include "EditorTheme.h"
#include "ObjectLibrary.h"
#include "TileLibrary.h"
#include "network/MCMapUnits.h"

namespace
{
    /// <summary>A click or message that picks nothing.</summary>
    constexpr int32_t NO_PICK = -1;
    /// <summary>The variants, A, W and J: their names are strings one after another; J is chosen at first.</summary>
    constexpr int32_t VARIANT_COUNT = 3;
    constexpr int32_t FIRST_VARIANT = 2;
    /// <summary>The ids of the pane's scroll bar and list.</summary>
    constexpr UINT SCROLL_BAR_ID = 1;
    constexpr UINT CATEGORY_LIST_ID = 2;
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

    /// <summary>A string resource's text.</summary>
    CString loadText(UINT id)
    {
        CString text;
        text.LoadString(id);
        return text;
    }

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
END_MESSAGE_MAP()

int MapFeaturesPane::OnCreate(LPCREATESTRUCT lpCreateStruct)
{
    if (EditorPane::OnCreate(lpCreateStruct) == -1 ||
        !_scrollBar.Create(WS_CHILD | SBS_VERT, CRect(0, 0, 0, 0), this, SCROLL_BAR_ID) ||
        !_categoryList.Create(WS_CHILD | DROP_DOWN_STYLE, CRect(0, 0, 0, 0), this, CATEGORY_LIST_ID))
    {
        return -1;
    }

    _categoryList.SetFont(&EditorTheme::get().font());
    themeDropDown(_categoryList.m_hWnd, scaled(FIELD_HEIGHT));
    _variant = FIRST_VARIANT;
    EnableToolTips(TRUE);
    return 0;
}

void MapFeaturesPane::themeChanged()
{
    EditorTheme::get().themeScrollBars(_scrollBar.m_hWnd);
    themeDropDown(_categoryList.m_hWnd, scaled(FIELD_HEIGHT));
    _categoryList.Invalidate(FALSE);
}

void MapFeaturesPane::setMultiplayer(bool multiplayer)
{
    _multiplayer = multiplayer;
    // The view starts with the select tool, so nothing has to be put back.
    _page = -1;
    showPage(TERRAINS_PAGE);
}

void MapFeaturesPane::cyclePage(int32_t delta)
{
    showPage((_page + delta + PAGE_COUNT) % PAGE_COUNT);
}

int32_t MapFeaturesPane::checkedButtonData() const
{
    const auto tile = std::find_if(_tiles.begin(), _tiles.end(), [](const Tile& entry) { return entry.checked; });
    return tile != _tiles.end() ? tile->piece.data : NO_PICK;
}

int32_t MapFeaturesPane::buttonData(UINT id) const
{
    const auto tile =
        std::find_if(_tiles.begin(), _tiles.end(), [id](const Tile& entry) { return entry.piece.command == id; });
    return tile != _tiles.end() ? tile->piece.data : NO_PICK;
}

void MapFeaturesPane::showPage(int32_t page)
{
    // Another page than the first puts what was picked back, as does coming back to the first.
    if (page != TERRAINS_PAGE || (_page != -1 && _page != TERRAINS_PAGE))
    {
        unpick(page == BUILDINGS_PAGE ? WM_EDITOR_SELECT_OBJECT : WM_EDITOR_SELECT_MOVER);
    }

    freeCategoryShapes();
    const int32_t category = page == _page ? _category : 0;
    _page = page;
    _categories.clear();
    _sides.clear();
    _variants.clear();
    _sidesEnabled = true;

    if (tileLibrary == nullptr || objectLibrary == nullptr)
    {
        _tiles.clear();
        layOut();
        return;
    }

    _categories = kindsOf(static_cast<PiecePage>(page));

    if (page == BUILDINGS_PAGE || page == UNITS_PAGE)
    {
        _sides = {{loadText(_multiplayer ? IDS_SIDE_TEAM_1 : IDS_SIDE_ALLIED), MCMapSide::Team1},
                  {loadText(_multiplayer ? IDS_SIDE_TEAM_2 : IDS_SIDE_ENEMY), MCMapSide::Team2}};

        if (_multiplayer)
        {
            _sides.push_back({loadText(IDS_SIDE_THIRD), MCMapSide::Third});
        }

        if (page == BUILDINGS_PAGE)
        {
            _sides.push_back({loadText(IDS_SIDE_NEUTRAL), MCMapSide::Neutral});
        }
        else
        {
            for (int32_t variant = 0; variant < VARIANT_COUNT; variant++)
            {
                _variants.push_back({loadText(IDS_A + static_cast<UINT>(variant)), variant});
            }
        }

        _side = MCMapSide::Team2;
    }

    _categoryList.ResetContent();

    for (const PieceKind& kind : _categories)
    {
        _categoryList.AddString(kind.name);
    }

    showCategory(static_cast<size_t>(category) < _categories.size() ? category : 0);
}

void MapFeaturesPane::showCategory(int32_t category)
{
    _category = category;
    _categoryList.SetCurSel(category);
    _tiles.clear();
    _scroll = 0;

    for (Piece& piece : piecesOf(static_cast<PiecePage>(_page), category))
    {
        // One with no picture, as when its art can't be read, isn't shown.
        if (Thumbnail picture = pictureOf(piece, PictureUse::Counted); !picture.isEmpty())
        {
            _tiles.push_back({.piece = std::move(piece), .picture = std::move(picture)});
        }
    }

    if (_page == FORCE_PAGE)
    {
        std::vector<Thumbnail*> pictures;

        for (Tile& tile : _tiles)
        {
            pictures.push_back(&tile.picture);
        }

        Thumbnail::shareScale(pictures);
    }

    takeChoicesOf(category);
    layOut();
}

void MapFeaturesPane::takeChoicesOf(int32_t category)
{
    if (!hasCategories())
    {
        return;
    }

    if (_page == BUILDINGS_PAGE)
    {
        const std::vector<ObjectType>& types = objectLibrary->objectGroups[static_cast<size_t>(category)].types;
        _sidesEnabled = true;

        // A solo mission's turrets are the enemy's unless another side is chosen.
        if (!types.empty() && (types[0].objectClass & 0x7f) == OBJECT_CLASS_TURRET && !_multiplayer)
        {
            _side = MCMapSide::Team2;
        }
    }
    else if (_page == UNITS_PAGE)
    {
        const std::vector<ObjectType>& types = objectLibrary->moverGroups[static_cast<size_t>(category)].types;
        // The variants are for 'Mechs only.
        _variantsEnabled = !types.empty() && objectIdClass(types[0].frames[0].slots[0].id) != OBJECT_CLASS_VEHICLE;
    }
}

void MapFeaturesPane::freeCategoryShapes()
{
    if (_tiles.empty() || objectLibrary == nullptr || (_page != BUILDINGS_PAGE && _page != UNITS_PAGE))
    {
        return;
    }

    // Original behaviour (EB-077): only each type's first frame's shapes are freed.
    for (const Tile& tile : _tiles)
    {
        objectLibrary->freeShapes(tile.piece.art.id);
    }
}

void MapFeaturesPane::unpick(UINT message)
{
    if (CView* view = activeView(); view != nullptr)
    {
        view->SendMessage(message, static_cast<WPARAM>(NO_PICK), NO_PICK);
    }
}

void MapFeaturesPane::pickBuilding(const Tile& tile)
{
    CView* view = activeView();

    if (view == nullptr)
    {
        return;
    }

    const uint32_t id = tile.piece.art.id;
    // A kind that takes no part in links has no side.
    _sidesEnabled = !ObjectLibrary::isUnlinkedClass(objectIdClass(id));

    if (!_sidesEnabled)
    {
        _side = MCMapSide::Neutral;
    }

    view->SendMessage(WM_EDITOR_SELECT_OBJECT, id, _side);
}

void MapFeaturesPane::pickUnit(const Tile& tile)
{
    if (CView* view = activeView(); view != nullptr)
    {
        view->SendMessage(WM_EDITOR_SELECT_MOVER, tile.piece.art.id, static_cast<LPARAM>(_variant) << 16 | _side);
    }
}

void MapFeaturesPane::pickTile(size_t index)
{
    Tile& tile = _tiles[index];

    if (!tile.enabled)
    {
        return;
    }

    const bool wasChecked = tile.checked;

    if (_page == BUILDINGS_PAGE || _page == UNITS_PAGE)
    {
        if (wasChecked)
        {
            unpick(_page == BUILDINGS_PAGE ? WM_EDITOR_SELECT_OBJECT : WM_EDITOR_SELECT_MOVER);
        }
        else if (_page == BUILDINGS_PAGE)
        {
            pickBuilding(tile);
        }
        else
        {
            pickUnit(tile);
        }
    }
    else if (CView* view = activeView(); view != nullptr)
    {
        // The view asks for the picked picture's data as it takes the command.
        for (Tile& other : _tiles)
        {
            other.checked = &other == &tile;
        }

        view->SendMessage(WM_COMMAND, tile.piece.command);
    }

    OnUpdateCmdUI(nullptr, FALSE);
    Invalidate(FALSE);
}

void MapFeaturesPane::pickAgain()
{
    const auto picked = std::find_if(_tiles.begin(), _tiles.end(), [](const Tile& tile) { return tile.checked; });

    if (picked != _tiles.end())
    {
        // Put back first: the view takes a second pick of the same kind as putting it back.
        const Tile& tile = *picked;

        if (_page == BUILDINGS_PAGE)
        {
            unpick(WM_EDITOR_SELECT_OBJECT);
            pickBuilding(tile);
        }
        else
        {
            unpick(WM_EDITOR_SELECT_MOVER);
            pickUnit(tile);
        }
    }

    OnUpdateCmdUI(nullptr, FALSE);
    Invalidate(FALSE);
}

void MapFeaturesPane::OnCategoryPicked()
{
    const int chosen = _categoryList.GetCurSel();

    if (chosen == CB_ERR || chosen == _category)
    {
        return;
    }

    unpick(_page == BUILDINGS_PAGE ? WM_EDITOR_SELECT_OBJECT : WM_EDITOR_SELECT_MOVER);
    freeCategoryShapes();
    showCategory(chosen);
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
    /// Takes a command's state as the view tells it.
    class TileState : public CCmdUI
    {
    public:
        void Enable(BOOL bOn = TRUE) override
        {
            m_bEnableChanged = TRUE;
            enabled = bOn != FALSE;
        }

        void SetCheck(int nCheck = 1) override { checked = nCheck != 0; }
        void SetText([[maybe_unused]] LPCTSTR lpszText) override {}

        bool enabled = true;
        bool checked = false;
    };

    CView* view = activeView();

    if (view == nullptr)
    {
        return;
    }

    bool changed = false;

    for (Tile& tile : _tiles)
    {
        TileState state;
        state.m_nID = tile.piece.command;
        state.m_nIndexMax = 1;
        state.DoUpdate(view, FALSE);
        changed = changed || state.enabled != tile.enabled || state.checked != tile.checked;
        tile.enabled = state.enabled;
        tile.checked = state.checked;
    }

    if (changed)
    {
        Invalidate(FALSE);
    }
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

    for (int i = 0; i < PAGE_COUNT; i++)
    {
        _tabRects[static_cast<size_t>(i)] =
            CRect(client.Width() * i / PAGE_COUNT, 0, client.Width() * (i + 1) / PAGE_COUNT, scaled(TAB_HEIGHT));
    }

    const int left = scaled(SIDE_MARGIN);
    const int right = client.right - scaled(SIDE_MARGIN);
    int y = scaled(TAB_HEIGHT) + scaled(TOP_MARGIN);

    if (hasCategories())
    {
        _categoryList.MoveWindow(left, y, right - left, scaled(FIELD_HEIGHT));
        y += scaled(FIELD_HEIGHT) + scaled(ROW_GAP);
    }

    _categoryList.ShowWindow(hasCategories() ? SW_SHOWNA : SW_HIDE);

    {
        CClientDC dc(this);
        CFont* old = dc.SelectObject(&EditorTheme::get().font());
        y = layOutChoices(dc, _sides, left, right, y);
        y = layOutChoices(dc, _variants, left, right, y);
        dc.SelectObject(old);
    }

    // The pictures fill the rows, with the scroll bar beside them when they don't all fit. Their names have two lines
    // where one wouldn't fit them all.
    int widestName = 0;

    {
        CClientDC dc(this);
        CFont* old = dc.SelectObject(&EditorTheme::get().smallFont());

        for (const Tile& tile : _tiles)
        {
            widestName = (std::max)(widestName, static_cast<int>(dc.GetTextExtent(tile.piece.name).cx));
        }

        dc.SelectObject(old);
    }

    const int gap = scaled(TILE_GAP);
    _grid = CRect(left, y, right, (std::max)(y, static_cast<int>(client.bottom)));
    const auto place = [&](int width)
    {
        _columns = (std::max)(1, (width + gap) / (scaled(TILE_WIDTH) + gap));
        _tileSize = CSize((width - gap * (_columns - 1)) / _columns, scaled(TILE_BOX_HEIGHT));
        _twoLineNames = widestName > _tileSize.cx;

        if (widestName > 0)
        {
            _tileSize.cy += scaled(TILE_NAME_HEIGHT) + (_twoLineNames ? scaled(TILE_NAME_SECOND_LINE) : 0);
        }

        const int rows = (static_cast<int>(_tiles.size()) + _columns - 1) / _columns;
        return rows * (_tileSize.cy + gap);
    };

    const int barWidth = GetSystemMetrics(SM_CXVSCROLL);
    int height = place(_grid.Width());
    const bool scrolls = height > _grid.Height() && _grid.Width() > barWidth;

    if (scrolls)
    {
        // The bar takes the margin first.
        _grid.right = client.right - barWidth - gap;
        height = place(_grid.Width());
        _scrollBar.MoveWindow(client.right - barWidth, _grid.top, barWidth, _grid.Height());
        SCROLLINFO info = {sizeof(SCROLLINFO), SIF_RANGE | SIF_PAGE};
        info.nMax = height;
        info.nPage = static_cast<UINT>(_grid.Height());
        _scrollBar.SetScrollInfo(&info);
    }

    _scrollBar.ShowWindow(scrolls ? SW_SHOWNA : SW_HIDE);
    _scroll = scrolls ? (std::min)(_scroll, height - _grid.Height()) : 0;
    _scrollBar.SetScrollPos(_scroll);
    _hot = {};
    Invalidate(FALSE);
}

CRect MapFeaturesPane::tileRect(size_t index) const
{
    const int gap = scaled(TILE_GAP);
    const int column = static_cast<int>(index) % _columns;
    const int row = static_cast<int>(index) / _columns;
    return CRect(CPoint(_grid.left + column * (_tileSize.cx + gap), _grid.top + row * (_tileSize.cy + gap) - _scroll),
                 _tileSize);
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

    for (size_t i = 0; _sidesEnabled && i < _sides.size(); i++)
    {
        if (_sides[i].rect.PtInRect(point))
        {
            return {Part::Side, i};
        }
    }

    for (size_t i = 0; _variantsEnabled && i < _variants.size(); i++)
    {
        if (_variants[i].rect.PtInRect(point))
        {
            return {Part::Variant, i};
        }
    }

    for (size_t i = 0; _grid.PtInRect(point) && i < _tiles.size(); i++)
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
            if (static_cast<int32_t>(hit.index) != _page)
            {
                showPage(static_cast<int32_t>(hit.index));
            }

            break;
        }

        case Part::Side:
        {
            _side = _sides[hit.index].value;
            pickAgain();
            break;
        }

        case Part::Variant:
        {
            _variant = _variants[hit.index].value;
            pickAgain();
            break;
        }

        case Part::Tile:
        {
            pickTile(hit.index);
            break;
        }

        case Part::None:
            break;
    }

    // The keys work on the map whatever is picked here.
    focusMap();
}

void MapFeaturesPane::focusMap()
{
    if (CView* view = activeView(); view != nullptr)
    {
        view->SetFocus();
    }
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
    scrollTo(_scroll - zDelta * (_tileSize.cy + scaled(TILE_GAP)) / WHEEL_DELTA);
    return TRUE;
}

void MapFeaturesPane::OnVScroll(UINT nSBCode, [[maybe_unused]] UINT nPos, [[maybe_unused]] CScrollBar* pScrollBar)
{
    const int line = _tileSize.cy + scaled(TILE_GAP);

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

    if (hit.part != Part::Tile || _tiles[hit.index].piece.name.IsEmpty())
    {
        return -1;
    }

    if (pTI != nullptr)
    {
        pTI->hwnd = m_hWnd;
        pTI->uId = hit.index + 1;
        pTI->rect = tileRect(hit.index);
        // MFC frees the text.
        pTI->lpszText = _strdup(_tiles[hit.index].piece.name);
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
    drawTabs(dc);
    drawChoices(dc, _sides, _side, _sidesEnabled, Part::Side);
    drawChoices(dc, _variants, _variant, _variantsEnabled, Part::Variant);
    const int saved = dc.SaveDC();
    dc.IntersectClipRect(_grid);

    for (size_t i = 0; i < _tiles.size(); i++)
    {
        drawTile(dc, i);
    }

    dc.RestoreDC(saved);
}

void MapFeaturesPane::drawTabs(CDC& dc) const
{
    EditorTheme& theme = EditorTheme::get();
    const ThemeColors& colors = theme.colors();

    for (size_t i = 0; i < _tabRects.size(); i++)
    {
        const CRect& rect = _tabRects[i];
        const bool shown = static_cast<int32_t>(i) == _page;
        const bool hot = _hot == Hit{Part::Tab, i};

        if (hot && !shown)
        {
            fillRect(dc.GetSafeHdc(), rect, colors.hover);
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

void MapFeaturesPane::drawTile(CDC& dc, size_t index) const
{
    const CRect rect = tileRect(index);
    CRect visible;

    if (!visible.IntersectRect(rect, _grid))
    {
        return;
    }

    EditorTheme& theme = EditorTheme::get();
    const ThemeColors& colors = theme.colors();
    const Tile& tile = _tiles[index];
    const bool hot = _hot == Hit{Part::Tile, index} && tile.enabled;
    CRect box = rect;
    box.bottom = rect.top + scaled(TILE_BOX_HEIGHT);
    const COLORREF ground = tile.checked ? colors.on : colors.tile;
    COLORREF edge = ground;

    if (tile.checked)
    {
        edge = colors.accent;
    }
    else if (hot)
    {
        edge = colors.underEdge;
    }

    fillRounded(dc.GetSafeHdc(), box, scaled(CORNER_RADIUS), ground, edge, tile.checked ? PICKED_EDGE : 1.0f);
    CRect picture = box;
    picture.DeflateRect(scaled(PICTURE_MARGIN), scaled(PICTURE_MARGIN));
    tile.picture.draw(dc.GetSafeHdc(), picture,
                      LARGEST_PICTURE * static_cast<float>(scaled(USER_DEFAULT_SCREEN_DPI)) / USER_DEFAULT_SCREEN_DPI,
                      tile.enabled);
    CRect name = rect;
    name.top = box.bottom;
    const COLORREF color = tile.checked || hot ? colors.text : colors.dimText;

    if (!_twoLineNames)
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
