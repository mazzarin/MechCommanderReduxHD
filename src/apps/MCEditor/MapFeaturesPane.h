#pragma once

#include "EditorPane.h"
#include "PieceCatalog.h"
#include "SearchBox.h"
#include "network/MCNameSearch.h"

#include <optional>

/// <summary>
/// The view message that a building was picked to be placed: wParam its object id, lParam its side; -1 and -1 when none
/// is.
/// </summary>
inline constexpr UINT WM_EDITOR_SELECT_OBJECT = WM_USER + 257;
/// <summary>The same for a unit: lParam its variant (in the high word) and side.</summary>
inline constexpr UINT WM_EDITOR_SELECT_MOVER = WM_USER + 263;

/// <summary>
/// The Map Features palette: what can be put on the map, in five pages (terrains, overlays, one overlay's layouts,
/// buildings and units), each a grid of pictures with their names. A page of many kinds shows one kind at a time,
/// picked from a list as long as it needs. While something is typed in the search box over them, the pictures of every
/// page that match it show instead, each page's and kind's under its name.
/// </summary>
/// <remarks>
/// Port-only (Redux HD): 1998's was a floating tool bar (0x00527db0 on) of four by four pictures. The commands,
/// messages and choices are its. A match is picked as its page's own picture is: its page is turned to under the search
/// (<see cref="pickFound"/>), and shows once the box is cleared.
/// </remarks>
class MapFeaturesPane
    : public EditorPane
    , private SearchBoxOwner
{
public:
    /// <summary>Starts at the first page again for a match map or a solo mission's, whose sides differ.</summary>
    void setMultiplayer(bool multiplayer);
    /// <summary>Turns <paramref name="delta"/> pages on, round from the last to the first; 0 draws the page's pictures again.</summary>
    void cyclePage(int32_t delta);
    /// <summary>The data of the picture that is picked (a terrain's variant, an overlay's kind), or -1.</summary>
    int32_t checkedButtonData() const;
    /// <summary>The data of command <paramref name="id"/>'s picture, or -1 when the page has none.</summary>
    int32_t buttonData(UINT id) const;

    /// <summary>Gives the search box the keys.</summary>
    void focusSearch() { _search.focus(); }

    /// <summary>Gives the scroll bar the theme's colours: the rest takes them as it's drawn.</summary>
    void themeChanged();

    /// <summary>Takes each picture's state, usable and picked, from the view.</summary>
    void OnUpdateCmdUI(CFrameWnd* pTarget, BOOL bDisableIfNoHndlr) override;

protected:
    /// <summary>Handles ON_WM_CREATE(): the scroll bar and the tool tips.</summary>
    afx_msg int OnCreate(LPCREATESTRUCT lpCreateStruct);
    /// <summary>Handles ON_WM_PAINT().</summary>
    afx_msg void OnPaint();
    /// <summary>Handles ON_WM_SIZE(): lays the page out for the new width.</summary>
    afx_msg void OnSize(UINT nType, int cx, int cy);
    /// <summary>Handle the mouse: a click picks what is under the cursor, which is lit; the wheel scrolls.</summary>
    afx_msg void OnLButtonDown(UINT nFlags, CPoint point);
    afx_msg void OnMouseMove(UINT nFlags, CPoint point);
    afx_msg void OnMouseLeave();
    afx_msg BOOL OnMouseWheel(UINT nFlags, short zDelta, CPoint pt);
    afx_msg void OnVScroll(UINT nSBCode, UINT nPos, CScrollBar* pScrollBar);
    /// <summary>Handle the list of kinds: shows the one picked, and gives the keys back to the map as it closes.</summary>
    afx_msg void OnCategoryPicked();
    afx_msg void OnCategoriesClosed();
    /// <summary>Handles the pane's own message: a match had no picture, so they are looked for again without it.</summary>
    afx_msg LRESULT OnSearchAgain(WPARAM wParam, LPARAM lParam);
    /// <summary>Draws the lines of the list of kinds.</summary>
    LRESULT WindowProc(UINT message, WPARAM wParam, LPARAM lParam) override;

    /// <summary>The tool tip of a picture: its name, which its place may cut.</summary>
    INT_PTR OnToolHitTest(CPoint point, TOOLINFO* pTI) const override;

    DECLARE_MESSAGE_MAP()

private:
    /// <summary>The pages, in the tabs' order.</summary>
    enum Page : int32_t
    {
        TERRAINS_PAGE = static_cast<int32_t>(PiecePage::Terrains),
        OVERLAYS_PAGE = static_cast<int32_t>(PiecePage::Overlays),
        FORCE_PAGE = static_cast<int32_t>(PiecePage::Force),
        BUILDINGS_PAGE = static_cast<int32_t>(PiecePage::Buildings),
        UNITS_PAGE = static_cast<int32_t>(PiecePage::Units),
        PAGE_COUNT = static_cast<int32_t>(PiecePage::Count),
    };

    /// <summary>A picture of the grid.</summary>
    struct Tile
    {
        Piece piece;
        /// <summary>None for a match of the search not drawn yet.</summary>
        std::shared_ptr<Thumbnail> picture;
        bool enabled = true;
        bool checked = false;
    };

    /// <summary>Pictures laid out together: a page's, or the search's matches of one page and kind under their name.</summary>
    struct TileGroup
    {
        /// <summary>"Buildings", then the kind's name; none for a page's.</summary>
        CStringW heading;
        /// <summary>Its first picture among those shown, and how many it has.</summary>
        size_t first = 0;
        size_t count = 0;
        /// <summary>Where the heading and the first row start, from the top of the unscrolled grid.</summary>
        int headingTop = 0;
        int top = 0;
        /// <summary>A picture's height with its name's, on one line, two or none.</summary>
        int tileHeight = 0;
        bool twoLineNames = false;
    };

    /// <summary>One of a row of choices: a side or a variant.</summary>
    struct Choice
    {
        CString label;
        int32_t value = 0;
        CRect rect = CRect(0, 0, 0, 0);
    };

    /// <summary>What the cursor can be over.</summary>
    enum class Part
    {
        None,
        Tab,
        Side,
        Variant,
        Tile,
    };

    struct Hit
    {
        Part part = Part::None;
        size_t index = 0;
        bool operator==(const Hit&) const = default;
    };

    /// <summary>Handles the search box: shows the matches of what's typed, or the page again without any.</summary>
    void searchChanged() override;
    /// <summary>
    /// Handles the search box's keys: the arrows and Page Up and Page Down mark a match, Enter picks it (the first without
    /// a mark), Escape clears the box, and Tab leaves it.
    /// </summary>
    bool searchKey(UINT key, bool shift) override;
    /// <summary>Lists everything the search looks through.</summary>
    void fillCatalogue();
    /// <summary>
    /// Has the picture of match <paramref name="index"/> drawn, and with an overlay's layout its kind's others, which share
    /// their scale.
    /// </summary>
    void drawPictureOf(size_t index);
    /// <summary>Picks match <paramref name="index"/> as a click on its page's own picture does.</summary>
    void pickFound(size_t index);
    /// <summary>Marks the match a row under the marked one, or over it, or the first; none over the first row.</summary>
    void markRow(bool down);
    /// <summary>Scrolls to the marked match.</summary>
    void showMarked();
    /// <summary>The pictures shown: the page's, or the search's matches.</summary>
    std::vector<Tile>& shownTiles() { return _searching ? _found : _tiles; }
    const std::vector<Tile>& shownTiles() const { return _searching ? _found : _tiles; }
    /// <summary>The sides and variants show: with the page, or under the matches while a building or unit is picked.</summary>
    bool showsChoices() const;

    /// <summary>
    /// Makes <paramref name="page"/> the page shown, with its kinds, choices and pictures, at kind
    /// <paramref name="category"/> if it has it, else at its first.
    /// </summary>
    void showPage(int32_t page, int32_t category);
    /// <summary>Shows kind <paramref name="category"/> of the page.</summary>
    void showCategory(int32_t category);
    /// <summary>Puts what is picked back and shows kind <paramref name="category"/>, as its line in the list does.</summary>
    void turnToCategory(int32_t category);
    /// <summary>The side a kind of buildings starts on, and which choices kind <paramref name="category"/> takes.</summary>
    void takeChoicesOf(int32_t category);
    /// <summary>Frees the shapes the last kind of building or unit's pictures were drawn from.</summary>
    void freeCategoryShapes();

    /// <summary>A click on picture <paramref name="index"/>: picks it, or puts it back when it is picked.</summary>
    void pickTile(size_t index);
    /// <summary>Tells the view to place the building or unit of <paramref name="tile"/> on the side and variant chosen.</summary>
    void pickBuilding(const Tile& tile);
    void pickUnit(const Tile& tile);
    /// <summary>Tells the view that nothing is picked.</summary>
    void unpick(UINT message);
    /// <summary>The side or variant changed: what is picked is picked again with it.</summary>
    void pickAgain();

    /// <summary>Works out where everything goes in the pane's width, and the scroll bar.</summary>
    void layOut();
    /// <summary>Lays a row of choices out from <paramref name="top"/>, on as many lines as it needs; its bottom.</summary>
    int layOutChoices(CDC& dc, std::vector<Choice>& choices, int left, int right, int top) const;
    /// <summary>Picture <paramref name="index"/>'s place in the pane, scrolled.</summary>
    CRect tileRect(size_t index) const;
    /// <summary>What is under <paramref name="point"/>.</summary>
    Hit hitTest(CPoint point) const;
    /// <summary>How far a line scrolls: a row of pictures.</summary>
    int lineHeight() const;
    /// <summary>Scrolls the pictures to <paramref name="position"/>, as far as they go.</summary>
    void scrollTo(int position);

    /// <summary>
    /// Lays the shown pictures' groups out in the grid at <paramref name="width"/>: their columns, sizes and places.
    /// </summary>
    /// <returns>How high they are together.</returns>
    int placeGroups(CDC& dc, int width);
    /// <summary>The group of picture <paramref name="index"/>.</summary>
    const TileGroup& groupOf(size_t index) const;

    void drawTabs(CDC& dc) const;
    /// <summary>Draws the groups' names, or that there are no matches.</summary>
    void drawHeadings(CDC& dc) const;
    void drawChoices(CDC& dc, const std::vector<Choice>& choices, int32_t chosen, bool enabled, Part part) const;
    /// <summary>Draws picture <paramref name="index"/> of those shown, if it shows; a match's is made now.</summary>
    void drawTile(CDC& dc, size_t index);

    /// <summary>The page has a list of kinds.</summary>
    bool hasCategories() const { return !_categories.empty(); }

    bool _multiplayer = false;
    int32_t _page = -1;
    /// <summary>The page's kinds.</summary>
    std::vector<PieceKind> _categories;
    int32_t _category = 0;
    std::vector<Choice> _sides;
    std::vector<Choice> _variants;
    std::vector<Tile> _tiles;
    /// <summary>The side buildings and units go on (MCMapSide), and whether the kind picked takes one.</summary>
    int32_t _side = 0;
    bool _sidesEnabled = true;
    /// <summary>The variant of a 'Mech (A, W or J), and whether the kind shown has them.</summary>
    int32_t _variant = 0;
    bool _variantsEnabled = true;

    /// <summary>The list the kind shown is picked from.</summary>
    CComboBox _categoryList;

    SearchBox _search;
    /// <summary>Something is typed in it: <see cref="_found"/> shows.</summary>
    bool _searching = false;
    /// <summary>
    /// What the search looks through while there is something typed: the pieces, the names each is found by, and their
    /// pictures as they are drawn.
    /// </summary>
    std::vector<Piece> _catalogue;
    std::vector<MCSearchName> _names;
    std::vector<std::shared_ptr<Thumbnail>> _pictures;
    /// <summary>The matches, group by group, and the piece of <see cref="_catalogue"/> each is.</summary>
    std::vector<Tile> _found;
    std::vector<size_t> _foundPieces;
    /// <summary>The match the arrows marked, which Enter picks.</summary>
    std::optional<size_t> _marked;

    /// <summary>
    /// The layout: each tab, the grid, the shown pictures' groups in it, its columns and a picture's width; and the line
    /// over the choices while they lie under the matches, 0 otherwise.
    /// </summary>
    std::array<CRect, PAGE_COUNT> _tabRects;
    CRect _grid = CRect(0, 0, 0, 0);
    std::vector<TileGroup> _groups;
    int _columns = 1;
    int _tileWidth = 0;
    int _choicesLine = 0;
    int _scroll = 0;
    CScrollBar _scrollBar;
    Hit _hot;
};
