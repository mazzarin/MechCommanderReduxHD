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
    constexpr UINT SEARCH_BOX_ID = 3;
    /// <summary>The pane's message to itself to look for the matches again.</summary>
    constexpr UINT WM_SEARCH_AGAIN = WM_APP + 1;
    /// <summary>What stands between a page's name and its kind's over the matches: a single right angle quote.</summary>
    constexpr wchar_t HEADING_SEPARATOR[] = L" \x203a ";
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
    _variant = FIRST_VARIANT;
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
    _multiplayer = multiplayer;
    // Another map's tiles and buildings may be others.
    _search.clear();
    // The view starts with the select tool, so nothing has to be put back.
    _page = -1;
    showPage(TERRAINS_PAGE, 0);
}

void MapFeaturesPane::cyclePage(int32_t delta)
{
    if (delta != 0)
    {
        _search.clear();
    }

    // The matches' pictures are drawn again as they show.
    std::ranges::fill(_pictures, nullptr);

    for (Tile& tile : _found)
    {
        tile.picture.reset();
    }

    showPage((_page + delta + PAGE_COUNT) % PAGE_COUNT, delta == 0 ? _category : 0);
}

void MapFeaturesPane::fillCatalogue()
{
    _catalogue.clear();
    _names.clear();

    if (tileLibrary == nullptr || objectLibrary == nullptr)
    {
        return;
    }

    for (int32_t page = 0; page < PAGE_COUNT; page++)
    {
        std::vector<PieceKind> kinds = kindsOf(static_cast<PiecePage>(page), _multiplayer);

        // A page without kinds is one.
        if (kinds.empty())
        {
            kinds.emplace_back();
        }

        for (size_t kind = 0; kind < kinds.size(); kind++)
        {
            for (Piece& piece : piecesOf(static_cast<PiecePage>(page), static_cast<int32_t>(kind)))
            {
                _names.push_back(
                    {.Name = static_cast<LPCTSTR>(piece.name), .Kind = static_cast<LPCTSTR>(kinds[kind].name)});
                _catalogue.push_back(std::move(piece));
            }
        }
    }

    _pictures.assign(_catalogue.size(), nullptr);
}

void MapFeaturesPane::searchChanged()
{
    CString typed = _search.text();
    typed.Trim();
    _marked.reset();
    _found.clear();
    _foundPieces.clear();
    _groups.clear();
    _scroll = 0;
    _searching = !typed.IsEmpty();

    if (!_searching)
    {
        _catalogue.clear();
        _names.clear();
        _pictures.clear();
        layOut();
        return;
    }

    if (_catalogue.empty())
    {
        fillCatalogue();
    }

    // Each page's and kind's matches go together, in the order of the first of each.
    std::map<std::pair<PiecePage, int32_t>, size_t> places;
    std::vector<std::vector<size_t>> groups;

    for (const size_t match : MCSearchNames(_names, static_cast<LPCTSTR>(typed)))
    {
        const Piece& piece = _catalogue[match];
        const auto [place, added] = places.try_emplace({piece.page, piece.kind}, groups.size());

        if (added)
        {
            groups.emplace_back();
        }

        groups[place->second].push_back(match);
    }

    for (const std::vector<size_t>& group : groups)
    {
        const Piece& first = _catalogue[group.front()];
        const std::string& kind = _names[group.front()].Kind;
        CStringW heading(pageName(first.page));

        if (!kind.empty())
        {
            heading += HEADING_SEPARATOR + CStringW(kind.c_str());
        }

        _groups.push_back({.heading = heading, .first = _found.size(), .count = group.size()});

        for (const size_t match : group)
        {
            _found.push_back({.piece = _catalogue[match], .picture = _pictures[match]});
            _foundPieces.push_back(match);
        }
    }

    layOut();
    OnUpdateCmdUI(nullptr, FALSE);
}

LRESULT MapFeaturesPane::OnSearchAgain([[maybe_unused]] WPARAM wParam, [[maybe_unused]] LPARAM lParam)
{
    if (_searching)
    {
        const int scroll = _scroll;
        searchChanged();
        scrollTo(scroll);
    }

    return 0;
}

void MapFeaturesPane::drawPictureOf(size_t index)
{
    const size_t match = _foundPieces[index];
    const Piece& piece = _catalogue[match];
    std::vector<size_t> together = {match};

    // An overlay's layouts share their scale.
    if (piece.page == PiecePage::Force)
    {
        together.clear();

        for (size_t i = 0; i < _catalogue.size(); i++)
        {
            if (_catalogue[i].page == piece.page && _catalogue[i].kind == piece.kind)
            {
                together.push_back(i);
            }
        }
    }

    std::vector<Thumbnail*> pictures;

    for (const size_t i : together)
    {
        _pictures[i] = std::make_shared<Thumbnail>(pictureOf(_catalogue[i], PictureUse::NotCounted));
        pictures.push_back(_pictures[i].get());

        if (_pictures[i]->isEmpty())
        {
            // Its page doesn't show it either, as when its art can't be read: it no longer matches anything.
            _names[i] = {};
            PostMessage(WM_SEARCH_AGAIN);
        }
    }

    if (piece.page == PiecePage::Force)
    {
        Thumbnail::shareScale(pictures);
    }

    for (size_t i = 0; i < _found.size(); i++)
    {
        _found[i].picture = _pictures[_foundPieces[i]];
    }
}

void MapFeaturesPane::pickFound(size_t index)
{
    const Piece piece = _found[index].piece;
    const auto page = static_cast<int32_t>(piece.page);

    // As the map maker would go to it: its page, then its kind.
    if (page != _page)
    {
        showPage(page, piece.kind);
    }
    else if (hasCategories() && piece.kind != _category)
    {
        turnToCategory(piece.kind);
    }

    // The page's pictures as the view has them now: usable or not, picked or not.
    OnUpdateCmdUI(nullptr, FALSE);
    const auto tile =
        std::ranges::find_if(_tiles, [&piece](const Tile& entry) { return entry.piece.command == piece.command; });

    if (tile != _tiles.end())
    {
        pickTile(static_cast<size_t>(tile - _tiles.begin()));
    }
}

bool MapFeaturesPane::searchKey(UINT key, [[maybe_unused]] bool shift)
{
    // With nothing typed there are no matches to go through.
    if (!_searching && key != VK_ESCAPE && key != VK_TAB)
    {
        return key == VK_RETURN;
    }

    switch (key)
    {
        case VK_RETURN:
        {
            if (!_found.empty())
            {
                // One already picked stays picked.
                if (const size_t index = _marked.value_or(0); !_found[index].checked)
                {
                    pickFound(index);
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

            _marked = key == VK_LEFT ? *_marked - (*_marked > 0 ? 1 : 0) : (std::min)(*_marked + 1, _found.size() - 1);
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
        if (down && !_found.empty())
        {
            _marked = 0;
        }

        return;
    }

    // The nearest row that way, then the nearest picture in it.
    const CRect from = tileRect(*_marked);
    std::optional<size_t> best;
    std::pair<int, int> bestDistance;

    for (size_t i = 0; i < _found.size(); i++)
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

bool MapFeaturesPane::showsChoices() const
{
    return !_sides.empty() && (!_searching || std::ranges::any_of(_tiles, &Tile::checked));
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

void MapFeaturesPane::showPage(int32_t page, int32_t category)
{
    // Another page than the first puts what was picked back, as does coming back to the first.
    if (page != TERRAINS_PAGE || (_page != -1 && _page != TERRAINS_PAGE))
    {
        unpick(page == BUILDINGS_PAGE ? WM_EDITOR_SELECT_OBJECT : WM_EDITOR_SELECT_MOVER);
    }

    freeCategoryShapes();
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

    _categories = kindsOf(static_cast<PiecePage>(page), _multiplayer);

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
    // The matches of a search stay where they are.
    _scroll = _searching ? _scroll : 0;

    for (Piece& piece : piecesOf(static_cast<PiecePage>(_page), category))
    {
        // One with no picture, as when its art can't be read, isn't shown.
        if (Thumbnail picture = pictureOf(piece, PictureUse::Counted); !picture.isEmpty())
        {
            _tiles.push_back({.piece = std::move(piece), .picture = std::make_shared<Thumbnail>(std::move(picture))});
        }
    }

    if (_page == FORCE_PAGE)
    {
        std::vector<Thumbnail*> pictures;

        for (Tile& tile : _tiles)
        {
            pictures.push_back(tile.picture.get());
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
    // A kind that takes no part in links has no side, but for a vehicle bay.
    _sidesEnabled = objectLibrary->canHaveSide(id);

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

    if (chosen != CB_ERR && chosen != _category)
    {
        turnToCategory(chosen);
    }
}

void MapFeaturesPane::turnToCategory(int32_t category)
{
    unpick(_page == BUILDINGS_PAGE ? WM_EDITOR_SELECT_OBJECT : WM_EDITOR_SELECT_MOVER);
    freeCategoryShapes();
    showCategory(category);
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
    const auto update = [&](Tile& tile)
    {
        TileState state;
        state.m_nID = tile.piece.command;
        state.m_nIndexMax = 1;
        state.DoUpdate(view, FALSE);
        // Two kinds' pictures may share a command: only the page's own is picked.
        const bool checked = state.checked && static_cast<int32_t>(tile.piece.page) == _page &&
                             tile.piece.kind == (hasCategories() ? _category : 0);
        changed = changed || state.enabled != tile.enabled || checked != tile.checked;
        tile.enabled = state.enabled;
        tile.checked = checked;
    };

    std::ranges::for_each(_tiles, update);

    // Of the matches, those that show, and the one Enter picks.
    for (size_t i = 0; i < _found.size(); i++)
    {
        if (CRect visible; visible.IntersectRect(tileRect(i), _grid) != FALSE || i == _marked.value_or(0))
        {
            update(_found[i]);
        }
    }

    if (_searching && showsChoices() != (_choicesLine > 0))
    {
        layOut();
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

    const int left = scaled(SIDE_MARGIN);
    const int right = client.right - scaled(SIDE_MARGIN);
    int y = scaled(TOP_MARGIN);
    _search.MoveWindow(left, y, (std::max)(0, right - left), scaled(SearchBox::HEIGHT));
    y += scaled(SearchBox::HEIGHT);
    _tabRects.fill(CRect(0, 0, 0, 0));

    // The matches take the place of the tabs and of the list of kinds.
    if (!_searching)
    {
        y += scaled(TOP_MARGIN);

        for (int i = 0; i < PAGE_COUNT; i++)
        {
            _tabRects[static_cast<size_t>(i)] = CRect(client.Width() * i / PAGE_COUNT, y,
                                                      client.Width() * (i + 1) / PAGE_COUNT, y + scaled(TAB_HEIGHT));
        }

        y += scaled(TAB_HEIGHT) + scaled(TOP_MARGIN);
    }

    const bool showsKinds = hasCategories() && !_searching;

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

    if (showsChoices())
    {
        const auto place = [&](int top)
        { return layOutChoices(dc, _variants, left, right, layOutChoices(dc, _sides, left, right, top)); };

        if (_searching)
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

    if (!_searching)
    {
        _groups.assign(1, TileGroup{.count = _tiles.size()});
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

    const bool choices = showsChoices();

    for (size_t i = 0; choices && _sidesEnabled && i < _sides.size(); i++)
    {
        if (_sides[i].rect.PtInRect(point))
        {
            return {Part::Side, i};
        }
    }

    for (size_t i = 0; choices && _variantsEnabled && i < _variants.size(); i++)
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
            if (static_cast<int32_t>(hit.index) != _page)
            {
                showPage(static_cast<int32_t>(hit.index), 0);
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
            _marked.reset();

            if (_searching)
            {
                pickFound(hit.index);
            }
            else
            {
                pickTile(hit.index);
            }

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

    if (!_searching)
    {
        drawTabs(dc);
    }

    if (showsChoices())
    {
        drawChoices(dc, _sides, _side, _sidesEnabled, Part::Side);
        drawChoices(dc, _variants, _variant, _variantsEnabled, Part::Variant);
    }

    if (_choicesLine > 0)
    {
        fillRect(paint.dc(), CRect(0, _choicesLine, client.right, _choicesLine + 1), EditorTheme::get().colors().line);
    }

    const int saved = dc.SaveDC();
    dc.IntersectClipRect(_grid);

    if (_searching)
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

    if (_found.empty())
    {
        drawText(dc, theme.font(), loadText(IDS_NO_MATCHES), line, theme.colors().dimText, DT_LEFT);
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
        const bool shown = static_cast<int32_t>(i) == _page;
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
        drawPictureOf(index);
    }

    const Tile& tile = shownTiles()[index];
    const bool marked = _searching && _marked == index;
    const bool hot = _hot == Hit{Part::Tile, index} && tile.enabled;
    CRect box = rect;
    box.bottom = rect.top + scaled(TILE_BOX_HEIGHT);
    const COLORREF ground = tile.checked ? colors.on : colors.tile;
    COLORREF edge = ground;

    if (tile.checked || marked)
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
    tile.picture->draw(dc.GetSafeHdc(), picture,
                       LARGEST_PICTURE * static_cast<float>(scaled(USER_DEFAULT_SCREEN_DPI)) / USER_DEFAULT_SCREEN_DPI,
                       tile.enabled);
    CRect name = rect;
    name.top = box.bottom;
    const COLORREF color = tile.checked || marked || hot ? colors.text : colors.dimText;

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
