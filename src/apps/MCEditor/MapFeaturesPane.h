#pragma once

#include "EditorPane.h"
#include "Thumbnail.h"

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
/// picked from a list as long as it needs.
/// </summary>
/// <remarks>
/// Port-only (Redux HD): 1998's was a floating tool bar (0x00527db0 on) of four by four pictures. The commands,
/// messages and choices are its.
/// </remarks>
class MapFeaturesPane : public EditorPane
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
    /// <summary>Draws the lines of the list of kinds.</summary>
    LRESULT WindowProc(UINT message, WPARAM wParam, LPARAM lParam) override;

    /// <summary>The tool tip of a picture: its name, which its place may cut.</summary>
    INT_PTR OnToolHitTest(CPoint point, TOOLINFO* pTI) const override;

    DECLARE_MESSAGE_MAP()

private:
    /// <summary>The pages, in the tabs' order.</summary>
    enum Page : int32_t
    {
        TERRAINS_PAGE,
        OVERLAYS_PAGE,
        FORCE_PAGE,
        BUILDINGS_PAGE,
        UNITS_PAGE,
        PAGE_COUNT,
    };

    /// <summary>A picture of the grid.</summary>
    struct Tile
    {
        /// <summary>The command it sends, or that its tool goes by in the view.</summary>
        UINT command = 0;
        /// <summary>A terrain's variant, an overlay's kind; a building's or unit's type.</summary>
        int32_t data = 0;
        CString name;
        Thumbnail picture;
        bool enabled = true;
        bool checked = false;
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

    /// <summary>Makes <paramref name="page"/> the page shown, with its kinds, choices and pictures.</summary>
    void showPage(int32_t page);
    /// <summary>Shows kind <paramref name="category"/> of the page.</summary>
    void showCategory(int32_t category);
    /// <summary>The pages' pictures.</summary>
    void addTerrains(HDC dc, BITMAPINFO* info);
    void addOverlays(HDC dc, BITMAPINFO* info);
    void addLayouts(HDC dc, BITMAPINFO* info);
    void addBuildings(HDC dc, BITMAPINFO* info);
    void addUnits(HDC dc, BITMAPINFO* info);
    /// <summary>Adds a picture, unless there is none to show.</summary>
    void addTile(UINT command, int32_t data, const CString& name, Thumbnail picture);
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
    /// <summary>Gives the keys to the map's view.</summary>
    static void focusMap();

    /// <summary>Works out where everything goes in the pane's width, and the scroll bar.</summary>
    void layOut();
    /// <summary>Lays a row of choices out from <paramref name="top"/>, on as many lines as it needs; its bottom.</summary>
    int layOutChoices(CDC& dc, std::vector<Choice>& choices, int left, int right, int top) const;
    /// <summary>Picture <paramref name="index"/>'s place in the pane, scrolled.</summary>
    CRect tileRect(size_t index) const;
    /// <summary>What is under <paramref name="point"/>.</summary>
    Hit hitTest(CPoint point) const;
    /// <summary>Scrolls the pictures to <paramref name="position"/>, as far as they go.</summary>
    void scrollTo(int position);

    void drawTabs(CDC& dc) const;
    void drawChoices(CDC& dc, const std::vector<Choice>& choices, int32_t chosen, bool enabled, Part part) const;
    void drawTile(CDC& dc, size_t index) const;

    /// <summary>The page has a list of kinds.</summary>
    bool hasCategories() const { return !_categories.empty(); }

    bool _multiplayer = false;
    int32_t _page = -1;
    /// <summary>The page's kinds, by name, and the value of each (an overlay's kind, a group of buildings or units).</summary>
    std::vector<std::pair<CString, int32_t>> _categories;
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
    /// <summary>The layout: each tab, the grid, its columns and a picture's size with its name's.</summary>
    std::array<CRect, PAGE_COUNT> _tabRects;
    CRect _grid = CRect(0, 0, 0, 0);
    int _columns = 1;
    CSize _tileSize = CSize(0, 0);
    /// <summary>The pictures' names have two lines, as one of them is too long for one.</summary>
    bool _twoLineNames = false;
    int _scroll = 0;
    CScrollBar _scrollBar;
    Hit _hot;
};
