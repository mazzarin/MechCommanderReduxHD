#pragma once

#include "EditorPane.h"
#include "MapFeaturesModel.h"
#include "MarkedMatch.h"
#include "SearchBox.h"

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
/// Port-only (Redux HD): what it lists, finds and picks is MapFeaturesModel's, as in the window of the systems without
/// MFC; the pane lays it out, draws it and takes the mouse and the keys. A match is picked as its page's own picture is:
/// its page is turned to under the search, and shows once the box is cleared.
/// </remarks>
class MapFeaturesPane
    : public EditorPane
    , private SearchBoxOwner
    , private PieceTaker
{
public:
    /// <summary>Starts at the first page again for a match map or a solo mission's, whose sides differ.</summary>
    void setMultiplayer(bool multiplayer);
    /// <summary>Turns <paramref name="delta"/> pages on, round from the last to the first; 0 draws the page's pictures again.</summary>
    void cyclePage(int32_t delta);
    /// <summary>The data of the picture that is picked (a terrain's variant, an overlay's kind), or -1.</summary>
    int32_t checkedButtonData() const { return _pieces.pickedData(); }
    /// <summary>The data of command <paramref name="id"/>'s picture, or -1 when the page has none.</summary>
    int32_t buttonData(UINT id) const { return _pieces.dataOf(id); }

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

    using Tile = MapFeaturesModel::Tile;

    /// <summary>One of a row of choices, a side or a variant, and its place in the pane.</summary>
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
    /// <summary>Marks the match a row under the marked one, or over it, or the first; none over the first row.</summary>
    void markRow(bool down);
    /// <summary>Scrolls to the marked match.</summary>
    void showMarked();
    /// <summary>The pictures shown: the page's, or the search's matches.</summary>
    const std::vector<Tile>& shownTiles() const { return _pieces.isSearching() ? _pieces.found() : _pieces.tiles(); }

    // PieceTaker: tells the view, and asks it.
    void takePiece(UINT command) override;
    void takeBuilding(int32_t id, int32_t side) override;
    void takeUnit(int32_t id, int32_t sideAndVariant) override;
    CommandState stateOfPiece(UINT command) override;

    /// <summary>
    /// To call after what may have turned to another page or kind: fills the list of kinds, and lays the pictures out.
    /// </summary>
    void showListed();
    /// <summary>
    /// To call after a pick, a side or a variant: takes the matches' states, the page's being known, and draws the pane
    /// again.
    /// </summary>
    void showPicked();
    /// <summary>Whether match <paramref name="match"/> shows, or is the one Enter picks.</summary>
    bool isMatchShown(size_t match) const;
    /// <summary>Lays the pictures out again when the sides and variants came over the matches, or went.</summary>
    void makeRoomForChoices();

    /// <summary>Works out where everything goes in the pane's width, and the scroll bar.</summary>
    void layOut();
    /// <summary>The choices <paramref name="offered"/>, not laid out yet.</summary>
    static std::vector<Choice> choicesOf(const std::vector<MapFeaturesModel::Choice>& offered);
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

    MapFeaturesModel _pieces{*this};
    /// <summary>What was listed as <see cref="showListed"/> laid it out last (MapFeaturesModel::listing).</summary>
    uint64_t _shownListing = 0;
    /// <summary>The page whose kinds are in the list.</summary>
    std::optional<PiecePage> _listedPage;

    /// <summary>The list the kind shown is picked from.</summary>
    CComboBox _categoryList;

    SearchBox _search;
    /// <summary>The match the arrows marked, which Enter picks.</summary>
    MarkedMatch _marked;

    /// <summary>
    /// The layout: each tab, the grid, the shown pictures' groups in it, its columns and a picture's width; the line over
    /// the choices while they lie under the matches, 0 otherwise; and the sides and variants.
    /// </summary>
    std::array<CRect, static_cast<size_t>(PiecePage::Count)> _tabRects;
    CRect _grid = CRect(0, 0, 0, 0);
    std::vector<TileGroup> _groups;
    int _columns = 1;
    int _tileWidth = 0;
    int _choicesLine = 0;
    std::vector<Choice> _sides;
    std::vector<Choice> _variants;
    int _scroll = 0;
    CScrollBar _scrollBar;
    Hit _hot;
};
