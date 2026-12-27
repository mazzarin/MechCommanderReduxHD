#pragma once

#include "EditorGuide.h"
#include "MapView.h"

class EditorStatusBar;
class FindBar;
class MapFeaturesPane;
class MoverObject;
class ObjectivesTeamDialog;

/// <summary>A view of the mission map.</summary>
/// <remarks>
/// 0x8d0 bytes in the original; only the members the translated code uses are here yet. What needs no window (the tool in
/// use, the commands that change the map) is <see cref="MapView"/>'s.
/// </remarks>
class DreditorView
    : public CView
    , public MapView
{
protected:
    /// <summary>
    /// Creates the object from serialization or a document template: gridlines on and the gamma setting's index.
    /// </summary>
    DreditorView();
    DECLARE_DYNCREATE(DreditorView)

public:
    /// <summary>Frees the bitmap and the memory DC.</summary>
    /// <remarks>The tool is deleted by <see cref="OnDestroy"/>.</remarks>
    ~DreditorView() override;

    /// <summary>
    /// Draws the map: scrolls first when the cursor is near an edge during a drag, then draws the terrain and objects
    /// into the view's bitmap, the marks over them (with the link lines while a link tool is on) and the footprints
    /// when the gridlines are on, and copies it to the window.
    /// </summary>
    void OnDraw(CDC* pDC) override;
    /// <summary>
    /// Port-only: while a tool is in use (the button held on the map), only the commands that leave it be are taken; none
    /// of the view's or the document's while no map is open.
    /// </summary>
    BOOL OnCmdMsg(UINT nID, int nCode, void* pExtra, AFX_CMDHANDLERINFO* pHandlerInfo) override;
    /// <summary>Port-only: closes the dialog boxes left open on the map's units and objectives, and what they were picking.</summary>
    void closeMapDialogs();
    /// <summary>Whether the Events box is open: shown, or away for a pick on the map.</summary>
    bool hasEventsOpen() const;
    /// <summary>
    /// Port-only (Redux HD): brings the Events box back when it is away for a pick on the map, with the changes made in it,
    /// for what would close it or another box in its place.
    /// </summary>
    /// <returns>Whether it was open; what asked waits for it to be closed.</returns>
    bool returnToEvents();
    /// <summary>
    /// Port-only (Redux HD): <see cref="returnToEvents"/>, and the pick on the map left whose box (a unit's settings, the
    /// objectives) is away for it: the box comes back with the changes made in it, which the document hasn't yet.
    /// </summary>
    /// <returns>Whether one was open or away; what would close the map waits.</returns>
    bool returnToBox();
    /// <summary>Makes the view without the border MFC gives it.</summary>
    BOOL PreCreateWindow(CREATESTRUCT& cs) override;
    /// <summary>
    /// Adds the scroll bars, sets their ranges to the map's extent in the view, scrolls to the map's centre and makes
    /// the palette.
    /// </summary>
    void OnInitialUpdate() override;
    /// <summary>Invalidates the view, then lets the base handle the scroll.</summary>
    BOOL OnScroll(UINT nScrollCode, UINT nPos, BOOL bDoScroll = TRUE) override;

    POINT scrollPosition() override;
    /// <summary>
    /// Takes the window's new size (rounded up to a multiple of 4) for the bitmap, which is made again on the next
    /// draw, and scrolls to the current position again.
    /// </summary>
    /// <remarks>0x0041c300; <paramref name="zoom"/> isn't used.</remarks>
    void resize(const CSize& size, float zoom);

    /// <summary>The frame's status bar (+0x90), set by the frame.</summary>
    EditorStatusBar* statusBar = nullptr;
    /// <summary>The frame's Map Features palette (+0x9c), set by the frame.</summary>
    MapFeaturesPane* mapFeatures = nullptr;
    /// <summary>Port-only (Redux HD): the frame's Find bar, set by the frame.</summary>
    FindBar* findBar = nullptr;

protected:
    /// <summary>The bitmap the map is drawn into (+0x44).</summary>
    HBITMAP dib = nullptr;
    /// <summary>The index of the gamma setting in the gamma menu (+0x60).</summary>
    int32_t gammaIndex = 0;
    /// <summary>The DC the bitmap is selected into to draw and copy it (+0x80).</summary>
    CDC* memoryDC = nullptr;
    /// <summary>The palette of the window's DC (+0x84).</summary>
    CPalette palette;
    /// <summary>The last draw scrolled (+0x8c).</summary>
    bool scrolled = false;
    /// <summary>The objectives dialog, since it was last opened (+0x94).</summary>
    ObjectivesTeamDialog* objectivesDialog = nullptr;
    /// <summary>
    /// The unit settings dialog, while it is open (+0x98), or (Redux HD) the Events box: the tools are held off while it is
    /// shown.
    /// </summary>
    CWnd* pausingDialog = nullptr;
    /// <summary>The last pick was asked for by the unit settings dialog, not the objectives one (+0xa0).</summary>
    bool pickingForUnit = false;
    /// <summary>Port-only (Redux HD): what Help tells of after that click, also once the object is gone.</summary>
    GuideTopic clickedTopic = GuideTopic::Select;
    /// <summary>The request for the WM_MOUSELEAVE that hides the tool's cursor (+0x8c0).</summary>
    TRACKMOUSEEVENT trackMouse = {};

    /// <summary>
    /// Takes the WM_MOUSELEAVE <see cref="trackMouse"/> asks for: hides the tool's cursor and ends a drag as the
    /// button's release does.
    /// </summary>
    /// <remarks>Virtual table slot 40 (0x00423960).</remarks>
    LRESULT WindowProc(UINT message, WPARAM wParam, LPARAM lParam) override;
    /// <summary>
    /// Port-only (Redux HD): the window's size, a point in it and the cursor's place in it, in the map's pixels, of
    /// which each takes several of a fine screen's (EditorTheme::mapScale). No cursor gives false.
    /// </summary>
    CRect mapClient() const;
    static CPoint toMapPixels(CPoint point);
    bool cursorOnMap(POINT& cursor) const override;
    void centreCursor() override;

    // What MapView asks of its window.

    MapDocument& mapDocument() const override;
    CSize mapArea() const override;
    void redraw() override;
    void redrawNow() override;
    void holdMouse(bool hold) override;
    void showScroll(const ViewScroll& scroll) override;
    void showOnTactical(const RECT& rect) override;
    void mapChanged() override;
    void playClickSound() override;
    void playWrongSound() override;
    void tell(const CString& message) override;
    int32_t pickedLook() const override;
    int32_t overlayOf(UINT layoutCommand) const override;
    bool toolsPaused() const override;
    bool isSettingObjectives() const override;
    void drawMoreMarks(const POINT& viewOrigin, HDC dc, const SIZE& size, int32_t zoom) override;
    void addMoreMarks(DrawnState& state) override;
    /// <summary>Puts a step's name and whether it can be taken in the Undo or Redo item.</summary>
    void showStep(CCmdUI* pCmdUI);

    /// <summary>
    /// The popup menu for a right click on <paramref name="object"/> (null for none), loaded into
    /// <paramref name="menu"/>.
    /// </summary>
    /// <returns>Its first submenu; the base view has none.</returns>
    /// <remarks>Virtual table slot 66 (0x0041a5e0).</remarks>
    virtual CMenu* popupMenu(EditorObject* object, CMenu& menu);
    /// <summary>
    /// The views' popup menus: <paramref name="missionMenu"/> for no object, the unit menu for a mech or vehicle, else
    /// <paramref name="buildingMenu"/> with the object's side checked, without Rotate when it has one frame, and
    /// without the sides when an objective refers to it, its class takes no links, or it is linked to a control
    /// structure.
    /// </summary>
    /// <remarks>The bodies of SingleView's and MultiView's slot 66 (0x00430ca0, 0x0042bcc0).</remarks>
    CMenu* loadPopupMenu(EditorObject* object, CMenu& menu, UINT missionMenu, UINT buildingMenu);
    /// <summary>
    /// Opens the settings of the map's player, or of a match map's team 1, or its team 2 when
    /// <paramref name="isTeam2"/>. The briefing's own OK keeps it, also when the settings are cancelled.
    /// </summary>
    void openSettings(bool isTeam2);
    /// <summary>
    /// Replaces the unit settings dialog (if one is open) with a new one for <paramref name="mover"/>, shown centred.
    /// </summary>
    /// <remarks>Inlined in 0x00422d90 and 0x00423610.</remarks>
    void openUnitSettings(MoverObject& mover);
    /// <summary>
    /// Shows <paramref name="dialog"/>, of template <paramref name="id"/>, centred, in the place of the
    /// <see cref="pausingDialog"/> there was; the view owns it. An Events box still open comes back instead.
    /// </summary>
    void openPausing(std::unique_ptr<CDialog> dialog, UINT id);

protected:
    /// <summary>Port-only (Redux HD): Mission > Events; the box again where a pick on the map for it was left.</summary>
    afx_msg void OnMissionEvents();
    afx_msg void OnUpdateMissionEvents(CCmdUI* pCmdUI);

    /// <summary>Handles ON_WM_LBUTTONDOWN().</summary>
    afx_msg void OnLButtonDown(UINT nFlags, CPoint point);

    /// <summary>Handles ON_WM_LBUTTONUP().</summary>
    afx_msg void OnLButtonUp(UINT nFlags, CPoint point);

    /// <summary>Handles ON_WM_MOUSEMOVE().</summary>
    afx_msg void OnMouseMove(UINT nFlags, CPoint point);

    /// <summary>Handles ON_WM_WINDOWPOSCHANGED().</summary>
    afx_msg void OnWindowPosChanged(WINDOWPOS* lpwndpos);

    /// <summary>Handles ON_COMMAND(ID_UNDO).</summary>
    afx_msg void OnUndo();

    /// <summary>Handles ON_UPDATE_COMMAND_UI(ID_UNDO).</summary>
    afx_msg void OnUpdateUndo(CCmdUI* pCmdUI);

    /// <summary>Handles ON_COMMAND(ID_REDO).</summary>
    afx_msg void OnRedo();

    /// <summary>Handles ON_UPDATE_COMMAND_UI(ID_REDO).</summary>
    afx_msg void OnUpdateRedo(CCmdUI* pCmdUI);

    /// <summary>Handles ON_COMMAND(ID_VIEW_GRIDLINES).</summary>
    afx_msg void OnViewGridlines();

    /// <summary>Handles ON_UPDATE_COMMAND_UI(ID_VIEW_GRIDLINES).</summary>
    afx_msg void OnUpdateViewGridlines(CCmdUI* pCmdUI);

    /// <summary>Handles ON_COMMAND(ID_TOOLS_SELECT_AREA).</summary>
    afx_msg void OnToolsSelectArea();

    /// <summary>Handles ON_COMMAND(ID_TOOLS_SELECT).</summary>
    afx_msg void OnToolsSelect();

    /// <summary>Handles ON_COMMAND(ID_PAINT).</summary>
    afx_msg void OnPaint();

    /// <summary>Handles ON_UPDATE_COMMAND_UI(ID_PAINT).</summary>
    afx_msg void OnUpdatePaint(CCmdUI* pCmdUI);

    /// <summary>Handles ON_UPDATE_COMMAND_UI(ID_TOOLS_SELECT).</summary>
    afx_msg void OnUpdateToolsSelect(CCmdUI* pCmdUI);

    /// <summary>Handles ON_UPDATE_COMMAND_UI(ID_TOOLS_SELECT_AREA).</summary>
    afx_msg void OnUpdateToolsSelectArea(CCmdUI* pCmdUI);

    /// <summary>Handles ON_WM_ERASEBKGND().</summary>
    afx_msg BOOL OnEraseBkgnd(CDC* pDC);

    /// <summary>Handles ON_COMMAND(ID_TOOLS_RAISE_VERTEX).</summary>
    afx_msg void OnToolsRaiseVertex();

    /// <summary>Handles ON_COMMAND(ID_TOOLS_LOWER_VERTEX).</summary>
    afx_msg void OnToolsLowerVertex();

    /// <summary>Handles ON_UPDATE_COMMAND_UI(ID_TOOLS_LOWER_VERTEX).</summary>
    afx_msg void OnUpdateToolsLowerVertex(CCmdUI* pCmdUI);

    /// <summary>Handles ON_UPDATE_COMMAND_UI(ID_TOOLS_RAISE_VERTEX).</summary>
    afx_msg void OnUpdateToolsRaiseVertex(CCmdUI* pCmdUI);

    /// <summary>Handles ON_COMMAND(ID_LOWER).</summary>
    afx_msg void OnLower();

    /// <summary>Handles ON_UPDATE_COMMAND_UI(ID_LOWER).</summary>
    afx_msg void OnUpdateLower(CCmdUI* pCmdUI);

    /// <summary>Handles ON_COMMAND(ID_RAISE).</summary>
    afx_msg void OnRaise();

    /// <summary>Handles ON_UPDATE_COMMAND_UI(ID_RAISE).</summary>
    afx_msg void OnUpdateRaise(CCmdUI* pCmdUI);

    /// <summary>Handles ON_COMMAND(ID_TOOLS_ERASE).</summary>
    afx_msg void OnToolsErase();

    /// <summary>Handles ON_UPDATE_COMMAND_UI(ID_TOOLS_ERASE).</summary>
    afx_msg void OnUpdateToolsErase(CCmdUI* pCmdUI);

    /// <summary>Handles ON_COMMAND(ID_ZOOM_OUT).</summary>
    afx_msg void OnZoomOut();

    /// <summary>Handles ON_UPDATE_COMMAND_UI(ID_ZOOM_OUT).</summary>
    afx_msg void OnUpdateZoomOut(CCmdUI* pCmdUI);

    /// <summary>Handles ON_COMMAND(ID_ZOOM_IN).</summary>
    afx_msg void OnZoomIn();

    /// <summary>Handles ON_UPDATE_COMMAND_UI(ID_ZOOM_IN).</summary>
    afx_msg void OnUpdateZoomIn(CCmdUI* pCmdUI);

    /// <summary>Handles ON_WM_DESTROY().</summary>
    afx_msg void OnDestroy();

    /// <summary>Handles ON_COMMAND(ID_SELECT_ALL).</summary>
    afx_msg void OnSelectAll();

    /// <summary>Handles ON_UPDATE_COMMAND_UI(ID_SELECT_ALL).</summary>
    afx_msg void OnUpdateSelectAll(CCmdUI* pCmdUI);

    /// <summary>
    /// Handles ON_WM_RBUTTONUP(): the menu of the object under the pointer, or the mission's. Port: the object is
    /// selected, alone unless it already was, for the menu's Cut, Copy and Duplicate.
    /// </summary>
    afx_msg void OnRButtonUp(UINT nFlags, CPoint point);

    // Port-only (Redux HD): the Edit menu's Cut, Copy, Paste and Duplicate. While a text box has the keyboard, the first
    // three are its own.

    /// <summary>Handles ON_COMMAND(ID_EDIT_CUT).</summary>
    afx_msg void OnEditCut();

    /// <summary>Handles ON_UPDATE_COMMAND_UI(ID_EDIT_CUT).</summary>
    afx_msg void OnUpdateEditCut(CCmdUI* pCmdUI);

    /// <summary>Handles ON_COMMAND(ID_EDIT_COPY).</summary>
    afx_msg void OnEditCopy();

    /// <summary>Handles ON_UPDATE_COMMAND_UI(ID_EDIT_COPY).</summary>
    afx_msg void OnUpdateEditCopy(CCmdUI* pCmdUI);

    /// <summary>Handles ON_COMMAND(ID_EDIT_PASTE).</summary>
    afx_msg void OnEditPaste();

    /// <summary>Handles ON_UPDATE_COMMAND_UI(ID_EDIT_PASTE).</summary>
    afx_msg void OnUpdateEditPaste(CCmdUI* pCmdUI);

    /// <summary>Handles ON_COMMAND(ID_EDIT_PASTE_NO_GROUND).</summary>
    afx_msg void OnEditPasteWithoutGround();

    /// <summary>Handles ON_UPDATE_COMMAND_UI(ID_EDIT_PASTE_NO_GROUND).</summary>
    afx_msg void OnUpdateEditPasteWithoutGround(CCmdUI* pCmdUI);

    /// <summary>Handles ON_COMMAND(ID_EDIT_DUPLICATE).</summary>
    afx_msg void OnEditDuplicate();

    /// <summary>Handles ON_UPDATE_COMMAND_UI(ID_EDIT_DUPLICATE).</summary>
    afx_msg void OnUpdateEditDuplicate(CCmdUI* pCmdUI);

    /// <summary>Handles ON_COMMAND(ID_TOOLS_MAKE_HILLY).</summary>
    afx_msg void OnToolsMakeHilly();

    /// <summary>Handles ON_UPDATE_COMMAND_UI(ID_TOOLS_MAKE_HILLY).</summary>
    afx_msg void OnUpdateToolsMakeHilly(CCmdUI* pCmdUI);

    /// <summary>Handles ON_COMMAND(ID_PREVIOUS_FRAME), the Left key: the place tool's object turns back a frame.</summary>
    afx_msg void OnPreviousFrame();

    /// <summary>Handles ON_COMMAND(ID_NEXT_FRAME), the Right key: the place tool's object turns on a frame.</summary>
    afx_msg void OnNextFrame();

    /// <summary>Handles ON_COMMAND(ID_TOOLS_FLATTEN).</summary>
    afx_msg void OnToolsFlatten();

    /// <summary>
    /// Handles ON_COMMAND(ID_KEY_ESCAPE), the Escape key: finishes an orders path and, out of a drag, goes back to
    /// the select tool.
    /// </summary>
    afx_msg void OnKeyEscape();

    /// <summary>Handles ON_WM_HSCROLL().</summary>
    afx_msg void OnHScroll(UINT nSBCode, UINT nPos, CScrollBar* pScrollBar);

    /// <summary>Handles ON_WM_VSCROLL().</summary>
    afx_msg void OnVScroll(UINT nSBCode, UINT nPos, CScrollBar* pScrollBar);

    /// <summary>Handles ON_COMMAND(ID_TOGGLE_CELLS).</summary>
    afx_msg void OnToggleCells();

    /// <summary>Handles ON_UPDATE_COMMAND_UI(ID_TOGGLE_CELLS).</summary>
    afx_msg void OnUpdateToggleCells(CCmdUI* pCmdUI);

    /// <summary>Handles ON_COMMAND(ID_VIEW_ZOOM_IN).</summary>
    afx_msg void OnViewZoomIn();

    /// <summary>Handles ON_COMMAND(ID_VIEW_ZOOM_OUT).</summary>
    afx_msg void OnViewZoomOut();

    /// <summary>Handles ON_COMMAND(ID_NO_TOOL): drops the tool, leaving none (no menu item or key sends it).</summary>
    afx_msg void OnNoTool();

    /// <summary>Handles ON_COMMAND(ID_MISSION_DROP_ZONES_TEAM_1).</summary>
    afx_msg void OnMissionDropZonesTeam1();

    /// <summary>Handles ON_UPDATE_COMMAND_UI(ID_MISSION_DROP_ZONES_TEAM_1).</summary>
    afx_msg void OnUpdateMissionDropZonesTeam1(CCmdUI* pCmdUI);

    /// <summary>Handles ON_WM_KEYDOWN().</summary>
    afx_msg void OnKeyDown(UINT nChar, UINT nRepCnt, UINT nFlags);

    /// <summary>Handles ON_COMMAND(ID_KEY_F10), the F10 key: a click, then F10 to <see cref="OnKeyDown"/>.</summary>
    afx_msg void OnKeyF10();

    /// <summary>Handles ON_COMMAND(ID_TOOLS_LINK_BUILDINGS).</summary>
    afx_msg void OnToolsLinkBuildings();

    /// <summary>Handles ON_COMMAND(ID_TOOLS_UNLINK_BUILDINGS).</summary>
    afx_msg void OnToolsUnlinkBuildings();

    /// <summary>Handles ON_UPDATE_COMMAND_UI(ID_TOOLS_LINK_BUILDINGS).</summary>
    afx_msg void OnUpdateToolsLinkBuildings(CCmdUI* pCmdUI);

    /// <summary>Handles ON_WM_LBUTTONDBLCLK().</summary>
    afx_msg void OnLButtonDblClk(UINT nFlags, CPoint point);

    /// <summary>Handles ON_COMMAND(ID_KEY_ENTER), the Enter key: finishes an orders path.</summary>
    afx_msg void OnKeyEnter();

    /// <summary>Handles ON_COMMAND(ID_COUNT_BUILDINGS): shows the number of objects on the map (no menu item or key sends it).</summary>
    afx_msg void OnCountBuildings();

    /// <summary>Handles ON_COMMAND(ID_SAVE_MAP_IMAGE): saves the whole map at the current zoom as a Targa (no menu item or key sends it).</summary>
    afx_msg void OnSaveMapImage();

    /// <summary>Handles ON_COMMAND(ID_ALLIED).</summary>
    afx_msg void OnAllied();

    /// <summary>Checks the side of the object right-clicked, for the four sides' commands.</summary>
    afx_msg void OnUpdateSide(CCmdUI* pCmdUI);

    /// <summary>Handles ON_COMMAND(ID_ENEMY).</summary>
    afx_msg void OnEnemy();

    /// <summary>Handles ON_COMMAND(ID_NEUTRAL).</summary>
    afx_msg void OnNeutral();

    /// <summary>Port-only (Redux HD): handles ON_COMMAND(ID_THIRD_SIDE), a match map's third side.</summary>
    afx_msg void OnThirdSide();

    /// <summary>Handles ON_COMMAND(ID_UNIT_SETTINGS).</summary>
    afx_msg void OnUnitSettings();

    /// <summary>Handles ON_COMMAND(ID_CONTEXT_HELP).</summary>
    afx_msg void OnContextHelp();

    /// <summary>Handles ON_COMMAND(ID_HELP).</summary>
    afx_msg void OnHelp();

    /// <summary>Handles ON_WM_SETCURSOR().</summary>
    afx_msg BOOL OnSetCursor(CWnd* pWnd, UINT nHitTest, UINT message);

    /// <summary>Handles ON_UPDATE_COMMAND_UI(ID_TOOLS_FLATTEN).</summary>
    afx_msg void OnUpdateToolsFlatten(CCmdUI* pCmdUI);

    /// <summary>Handles ON_COMMAND_RANGE(TERRAIN_COMMANDS, TERRAIN_COMMANDS_END), the palette's terrain buttons and keys 1-8.</summary>
    afx_msg void OnTerrainCommand(UINT nID);

    /// <summary>
    /// Handles ON_UPDATE_COMMAND_UI_RANGE(OBJECT_COMMANDS, OBJECT_COMMANDS_LAST) and
    /// ON_UPDATE_COMMAND_UI_RANGE(MOVER_COMMANDS, MOVER_COMMANDS_LAST), the Map Features
    /// palette's building and unit buttons: enabled, checked while their command is the tool.
    /// </summary>
    afx_msg void OnUpdateFeatureButton(CCmdUI* pCmdUI);

    /// <summary>
    /// Handles ON_UPDATE_COMMAND_UI_RANGE(TERRAIN_COMMANDS, TERRAIN_COMMANDS_END) and
    /// ON_UPDATE_COMMAND_UI_RANGE(OVERLAY_COMMANDS, OVERLAY_COMMANDS_LAST),
    /// the palette's terrain and overlay buttons.
    /// </summary>
    afx_msg void OnUpdatePaletteCommand(CCmdUI* pCmdUI);

    /// <summary>Handles ON_COMMAND_RANGE(OVERLAY_COMMANDS, OVERLAY_COMMANDS_LAST), the palette's overlay buttons and Shift+1-0, _.</summary>
    afx_msg void OnOverlayCommand(UINT nID);

    /// <summary>Handles ON_MESSAGE(WM_EDITOR_SELECT_OBJECT): the place tool for the palette's object.</summary>
    afx_msg LRESULT OnSelectObject(WPARAM wParam, LPARAM lParam);

    /// <summary>Handles ON_MESSAGE(WM_EDITOR_SELECT_MOVER): the place tool for the palette's mech or vehicle.</summary>
    afx_msg LRESULT OnSelectMover(WPARAM wParam, LPARAM lParam);

    /// <summary>Handles ON_MESSAGE(WM_EDITOR_CENTRE_ON_TACTICAL): scrolls the view to the tactical map point clicked.</summary>
    afx_msg LRESULT OnCentreOnTacticalPoint(WPARAM wParam, LPARAM lParam);

    /// <summary>Handles ON_MESSAGE(WM_EDITOR_SCROLL_VIEW): scrolls by a step or centres on a view position.</summary>
    afx_msg LRESULT OnScrollView(WPARAM wParam, LPARAM lParam);

    /// <summary>Handles ON_COMMAND(ID_TOOLS_DAMAGE).</summary>
    afx_msg void OnToolsDamage();

    /// <summary>Handles ON_UPDATE_COMMAND_UI(ID_TOOLS_DAMAGE).</summary>
    afx_msg void OnUpdateToolsDamage(CCmdUI* pCmdUI);

    /// <summary>Handles ON_COMMAND(ID_TOOLS_REPAIR).</summary>
    afx_msg void OnToolsRepair();

    /// <summary>Handles ON_COMMAND_RANGE(OVERLAY_LAYOUT_COMMANDS, OVERLAY_LAYOUT_COMMANDS_LAST), the overlay layout buttons.</summary>
    afx_msg void OnOverlayLayoutCommand(UINT nID);

    /// <summary>
    /// Handles ON_UPDATE_COMMAND_UI_RANGE(OVERLAY_LAYOUT_COMMANDS, OVERLAY_LAYOUT_COMMANDS_LAST), the palette's overlay
    /// layout buttons: checked while their
    /// command is the tool.
    /// </summary>
    afx_msg void OnUpdateOverlayLayoutCommand(CCmdUI* pCmdUI);

    /// <summary>Handles ON_COMMAND(ID_TOOLS_DRAG_VIEW).</summary>
    afx_msg void OnToolsDragView();

    /// <summary>Handles ON_COMMAND(ID_TOOLS_ZOOM_IN).</summary>
    afx_msg void OnToolsZoomIn();

    /// <summary>Handles ON_COMMAND(ID_TOOLS_ZOOM_OUT).</summary>
    afx_msg void OnToolsZoomOut();

    /// <summary>Handles ON_COMMAND(ID_TOOLS_SPRAY_TREES).</summary>
    afx_msg void OnToolsSprayTrees();

    /// <summary>Handles ON_COMMAND(IDS_ASSIGN_A_SPECIFIC_HEIGHT).</summary>
    afx_msg void OnIdsAssignASpecificHeight();

    /// <summary>Handles ON_UPDATE_COMMAND_UI(IDS_ASSIGN_A_SPECIFIC_HEIGHT).</summary>
    afx_msg void OnUpdateIdsAssignASpecificHeight(CCmdUI* pCmdUI);

    /// <summary>Handles ON_COMMAND(ID_TOOLS_ROTATE).</summary>
    afx_msg void OnToolsRotate();

    /// <summary>Handles ON_UPDATE_COMMAND_UI(ID_TOOLS_ROTATE).</summary>
    afx_msg void OnUpdateToolsRotate(CCmdUI* pCmdUI);

    /// <summary>Handles ON_MESSAGE(WM_EDITOR_PICK): a pick tool for a dialog's value field, the dialog hidden meanwhile.</summary>
    afx_msg LRESULT OnPickOnMap(WPARAM wParam, LPARAM lParam);

    /// <summary>Handles ON_COMMAND(ID_ROTATE_BUILDING).</summary>
    afx_msg void OnRotateBuilding();

    /// <summary>Handles ON_UPDATE_COMMAND_UI(ID_ROTATE_BUILDING).</summary>
    afx_msg void OnUpdateRotateBuilding(CCmdUI* pCmdUI);

    /// <summary>
    /// Port-only (Redux HD): handles ON_COMMAND_RANGE(ID_LINK_BUILDINGS_TO_THIS, ID_REMOVE_LINKS), a building's right click.
    /// </summary>
    afx_msg void OnLinkClicked(UINT nID);

    /// <summary>
    /// Port-only (Redux HD): handles ON_COMMAND(ID_BUILDING_SETTINGS), a building's right click: the box of its name for the
    /// player and its animation.
    /// </summary>
    afx_msg void OnBuildingSettings();

    /// <summary>
    /// Port-only (Redux HD): handles ON_COMMAND(ID_DROP_ZONE_SETTINGS), a drop zone's right click: the box of the ways the
    /// units of the drop zones selected face, and their squares go.
    /// </summary>
    afx_msg void OnDropZoneSettings();

    /// <summary>
    /// Port-only (Redux HD): handles ON_UPDATE_COMMAND_UI(ID_BUILDING_SETTINGS), (ID_DROP_ZONE_SETTINGS) and the links'.
    /// </summary>
    afx_msg void OnUpdateObjectSettings(CCmdUI* pCmdUI);

    /// <summary>
    /// Port-only: handles ON_COMMAND_RANGE(ID_MISSION_TIME_OF_DAY_DAY, ID_MISSION_TIME_OF_DAY_NIGHT), Mission > Time of
    /// Day: sets the mission's time of day, and marks the document changed if it was another.
    /// </summary>
    afx_msg void OnMissionTimeOfDay(UINT nID);

    /// <summary>
    /// Port-only: handles ON_UPDATE_COMMAND_UI_RANGE(ID_MISSION_TIME_OF_DAY_DAY, ID_MISSION_TIME_OF_DAY_NIGHT): the
    /// mission's time of day is marked.
    /// </summary>
    afx_msg void OnUpdateMissionTimeOfDay(CCmdUI* pCmdUI);

    /// <summary>
    /// Port-only: handles ON_COMMAND_RANGE(MISSION_WEATHER_FIRST_COMMAND, MISSION_WEATHER_LAST_COMMAND), Mission >
    /// Weather: sets the mission's weather, and marks the document changed if it was another.
    /// </summary>
    afx_msg void OnMissionWeather(UINT nID);

    /// <summary>
    /// Port-only: handles ON_UPDATE_COMMAND_UI_RANGE(MISSION_WEATHER_FIRST_COMMAND, MISSION_WEATHER_LAST_COMMAND): the
    /// mission's weather is marked.
    /// </summary>
    afx_msg void OnUpdateMissionWeather(CCmdUI* pCmdUI);

    /// <summary>
    /// Port-only: handles ON_UPDATE_COMMAND_UI(ID_INDICATOR_SETTING): the status bar names the mission's time of day and
    /// weather ("DUSK, RAIN"), by their Mission menu items.
    /// </summary>
    afx_msg void OnUpdateIndicatorSetting(CCmdUI* pCmdUI);

    /// <summary>
    /// Port-only (Redux HD): handles ON_UPDATE_COMMAND_UI_RANGE(ID_INDICATOR_UNITS, ID_INDICATOR_NEEDS): a match map's
    /// counts and needs, blank on a single-player map (the frame keeps its status bar when the view changes, and a
    /// pane keeps its last text); MultiView shows them.
    /// </summary>
    afx_msg void OnUpdateIndicatorMatchOnly(CCmdUI* pCmdUI);

    /// <summary>
    /// Port-only: shows <paramref name="text"/> in the status bar's pane <paramref name="pCmdUI"/> updates, widening the
    /// pane to fit it.
    /// </summary>
    void showInPane(CCmdUI* pCmdUI, const CString& text);

    DECLARE_MESSAGE_MAP()
};
