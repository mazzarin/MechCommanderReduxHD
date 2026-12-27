#pragma once

#include "DrawnState.h"
#include "EditorMap.h"
#include "EditorTool.h"
#include "MapFind.h"
#include "lib/MCOptionalRef.h"

#include <array>
#include <memory>
#include <vector>

class BrushTool;
class EditorObject;
class MapDocument;
class MapPickAsker;
class MapPickTool;
class ObjectCopy;
struct MCMapPiece;

/// <summary>
/// The zoom the views draw at (0x00527524): above 0.99 the full-size tiles, above 0.49 the middle ones, else the
/// smallest.
/// </summary>
extern float viewZoom;

/// <summary>What a menu item or a button shows of its command.</summary>
struct CommandState
{
    bool isEnabled = true;
    bool isChecked = false;
    /// <summary>The item's own text, as "Undo Placement"; empty for the menu's.</summary>
    CString text;
};

/// <summary>What the status bar says of the place under the pointer, a pane each.</summary>
struct PlaceTexts
{
    CString cell;
    CString x;
    CString y;
    CString z;
    CString area;
    /// <summary>The block and vertex of the object there; empty without one.</summary>
    CString block;
    CString vertex;
    CString range;
};

/// <summary>The scroll bars' ranges, pages and positions, in the map's pixels.</summary>
struct ViewScroll
{
    SIZE range = {};
    SIZE page = {};
    POINT position = {};
};

/// <summary>What a click with the right button on the map offers.</summary>
struct PopupMenu
{
    /// <summary>The menu of the resource script.</summary>
    UINT menu = 0;
    /// <summary>The command of the side the object is on, or 0.</summary>
    UINT checked = 0;
    /// <summary>The commands that don't apply to the object.</summary>
    std::vector<UINT> removed;
    /// <summary>Nothing is left over the menu's first separator, which goes too.</summary>
    bool startsWithSeparator = false;
};

/// <summary>The short name of the command <paramref name="id"/>: its prompt's tool tip, "Light Snow".</summary>
CString commandName(UINT id);

/// <summary>
/// Port-only (Redux HD): the part of a view of the map that needs no window: what it shows and where, the tool in use and
/// the commands that change the map. The editor's view (<see cref="DreditorView"/>) is one, with its window, its dialog
/// boxes and the picks on the map for them; the editor's window elsewhere (window/MapPanel.h) is another.
/// </summary>
/// <remarks>
/// The original's view (DreditorView.h) but for the window: the offsets and addresses are its. The positions are in the
/// map's pixels: a view position, or one of the window's from its top-left corner.
/// </remarks>
class MapView
{
protected:
    /// <summary>The Map Features commands: an overlay's layouts, a building's by its type, and a unit's by its group.</summary>
    static constexpr UINT OVERLAY_LAYOUT_COMMANDS = 10000;
    static constexpr UINT OVERLAY_LAYOUT_COMMANDS_LAST = 10100;
    static constexpr int32_t OBJECT_COMMANDS = 0x66;
    static constexpr int32_t MOVER_COMMANDS = 200;
    /// <summary>The command of a pick on the map for a box.</summary>
    static constexpr int32_t ORDERS_PATH_COMMAND = 0x505;

public:
    /// <summary>The items of a right click's menu that aren't always on (<see cref="popupEnables"/>).</summary>
    static constexpr std::array<UINT, 10> POPUP_EDIT_COMMANDS = {
        ID_EDIT_CUT,          ID_EDIT_COPY,          ID_EDIT_DUPLICATE,         ID_EDIT_PASTE,      ID_ROTATE_BUILDING,
        ID_BUILDING_SETTINGS, ID_DROP_ZONE_SETTINGS, ID_LINK_BUILDINGS_TO_THIS, ID_LINK_TO_CONTROL, ID_REMOVE_LINKS};

    MapView(const MapView&) = delete;
    MapView& operator=(const MapView&) = delete;

    /// <summary>
    /// Scrolls to <paramref name="position"/> (scroll bar units: view pixels from the map's top-left extent less two
    /// tiles), clamped to the map: moves <see cref="origin"/>, the tactical map's view rectangle and the scroll bars.
    /// </summary>
    /// <remarks>0x0041b1a0.</remarks>
    void scrollTo(const POINT& position);
    /// <summary>Scrolls by <paramref name="delta"/>.</summary>
    void scrollBy(const POINT& delta);
    /// <summary>Scrolls to the map's middle, as it opens.</summary>
    void scrollToMiddle();
    /// <summary>The horizontal and vertical scroll positions.</summary>
    virtual POINT scrollPosition() = 0;
    /// <summary>Port-only (Redux HD): whether the left button is down on the map, a tool in use.</summary>
    bool isDragging() const { return dragging; }
    /// <summary>
    /// Port-only (Redux HD): ends the stroke under way, if there is one, as the button's release does. To call before the
    /// map goes: what a stroke has done so far is a change only once it has ended.
    /// </summary>
    void finishStroke();
    /// <summary>
    /// Port-only (Redux HD): whether a target or path is being picked on the map for a dialog, hidden meanwhile.
    /// </summary>
    bool isPicking() const;
    /// <summary>
    /// Port-only (Redux HD): whether command <paramref name="id"/> waits while a value is picked on the map for a box: it
    /// opens another box, or opens, saves, writes or closes the map without what was changed in the box.
    /// </summary>
    static bool waitsForPick(UINT id);
    /// <summary>Port-only (Redux HD): what the view shows, for the Find bar.</summary>
    ViewPlace viewPlace() const;
    /// <summary>Port-only (Redux HD): scrolls <paramref name="position"/>, a view position, to the window's middle.</summary>
    void centreOn(POINT position);
    /// <summary>Scrolls to the point <paramref name="point"/> of the tactical map.</summary>
    /// <remarks>0x0041c9e0's.</remarks>
    void centreOnTactical(const POINT& point);
    /// <summary>
    /// Port-only (Redux HD): selects <paramref name="piece"/> and centres on it, if it's still on the map. A tool in use is
    /// put down first, except while a unit's settings hold the tools off or a dialog's pick is on: then it's only centred
    /// on.
    /// </summary>
    void showPiece(const MCMapPiece& piece);

    /// <summary>The map's art level at <see cref="viewZoom"/>: 0 full size, 1 the middle, 2 the smallest.</summary>
    static int32_t zoomLevel();
    /// <summary>
    /// The zoom tool has set the tile size for the next zoom: the view follows, keeping its centre.
    /// </summary>
    void zoomed(bool in);

protected:
    MapView();
    /// <summary>The tool is deleted by the view's end (<see cref="putAwayTool"/>), with the map still there.</summary>
    virtual ~MapView() = default;

    // What the view asks of its window.

    virtual MapDocument& mapDocument() const = 0;
    /// <summary>The size of the part of the map the window shows; a part of a pixel at the edge counts as one.</summary>
    virtual CSize mapArea() const = 0;
    /// <summary>Where the pointer is in the window; false when the system doesn't say.</summary>
    virtual bool cursorOnMap(POINT& cursor) const = 0;
    /// <summary>Whether the tool's pointer is drawn into the map now.</summary>
    virtual bool drawsCursor() const { return cursorInView; }
    /// <summary>Puts the pointer in the window's middle, where the zoom was.</summary>
    virtual void centreCursor() = 0;
    /// <summary>The window is to be drawn again: soon, or before this returns.</summary>
    virtual void redraw() = 0;
    virtual void redrawNow() = 0;
    /// <summary>Has the button's messages come here until it's up, wherever the pointer goes; or no longer.</summary>
    virtual void holdMouse(bool hold) = 0;
    virtual void showScroll(const ViewScroll& scroll) = 0;
    /// <summary>Outlines <paramref name="rect"/> of the tactical map, the part the window shows.</summary>
    virtual void showOnTactical(const RECT& rect) = 0;
    /// <summary>The map changed: the tactical map is to be drawn again.</summary>
    virtual void mapChanged() = 0;
    /// <summary>The sounds of a command, and of a key that does nothing.</summary>
    virtual void playClickSound() = 0;
    virtual void playWrongSound() = 0;
    /// <summary>Says <paramref name="message"/> in a box, answered before this returns.</summary>
    virtual void tell(const CString& message) = 0;
    /// <summary>The look of the terrain picked in Map Features, or -1; and the overlay whose layout a command is.</summary>
    virtual int32_t pickedLook() const = 0;
    virtual int32_t overlayOf(UINT layoutCommand) const = 0;
    /// <summary>Whether an open box about a unit or the mission's events holds the tools off; or the objectives' box.</summary>
    virtual bool toolsPaused() const { return false; }
    virtual bool isSettingObjectives() const { return false; }
    /// <summary>Draws more marks over the map's: Find's.</summary>
    virtual void drawMoreMarks([[maybe_unused]] const POINT& viewOrigin, [[maybe_unused]] HDC dc,
                               [[maybe_unused]] const SIZE& size, [[maybe_unused]] int32_t zoom)
    {
    }

    /// <summary>Adds to <paramref name="state"/> what <see cref="drawMoreMarks"/> would draw now.</summary>
    virtual void addMoreMarks([[maybe_unused]] DrawnState& state) {}

    // The map, drawn.

    /// <summary>The map being shown, or null.</summary>
    EditorMap* map() const;
    /// <summary>
    /// The scroll position the view takes the extent of the map from: its corners' view positions, the topmost of the
    /// diamond's top corners and so on.
    /// </summary>
    /// <remarks>0x0041b080.</remarks>
    void mapExtent(int32_t* left, int32_t* right, int32_t* top, int32_t* bottom);
    /// <summary>
    /// Draws the map into <see cref="bits"/>, which <paramref name="dc"/>'s bitmap has, then the tool's cursor.
    /// </summary>
    /// <remarks>
    /// Port-only (Redux HD): the map's picture is kept without the cursor and drawn again only where what it's drawn from
    /// changed (<see cref="DrawnState"/>). The original draws all of it for every movement of the mouse.
    /// </remarks>
    void drawMap(HDC dc);
    /// <summary>
    /// During a drag, scrolls when the pointer, at <paramref name="cursor"/> of the window, is near its edge.
    /// </summary>
    /// <returns>Whether it did.</returns>
    bool scrollAtEdge(const POINT& cursor);
    /// <summary>
    /// Draws the tool's cursor image at the cursor into the bitmap, or its "not allowed" one where it can't be applied.
    /// </summary>
    /// <remarks>0x0041be50.</remarks>
    /// <returns>Port-only (Redux HD): whether it shows: nothing does off the map with some tools, and at its edges.</returns>
    bool drawToolCursor();

    // The mouse on the map. Points are the window's, keys as the tools get them.

    /// <summary>The left button went down: begins the tool. The distance from the last press is returned, as text.</summary>
    CString press(const POINT& point, ToolKeys keys);
    /// <summary>What the status bar says of <paramref name="point"/>.</summary>
    PlaceTexts placeTexts(const POINT& point);
    /// <summary>The pointer moved: the tool is applied, or asked whether it could be.</summary>
    void moveTo(const POINT& point, ToolKeys keys);
    /// <summary>Whether it moved far enough from the last place to count.</summary>
    bool hasMoved(const POINT& point) const;
    /// <summary>The button came up, or the tool is to end: its action goes on the undo list.</summary>
    void endDrag();
    /// <summary>The object under <paramref name="point"/> becomes the one a popup menu is about, selected alone.</summary>
    /// <returns>Whether the point is on the map; the object is <see cref="clickedObject"/>, null for the ground.</returns>
    bool clickForMenu(const POINT& point);
    /// <summary>
    /// The menu for <paramref name="object"/>, or for the ground without one, on a map whose own menus are
    /// <paramref name="missionMenu"/> and <paramref name="buildingMenu"/>.
    /// </summary>
    PopupMenu popupOf(EditorObject* object, UINT missionMenu, UINT buildingMenu) const;
    /// <summary>Whether its <paramref name="command"/>, one of Cut, Copy, Paste, Duplicate and Rotate, can act.</summary>
    bool popupEnables(UINT command) const;
    /// <summary>
    /// Port-only (Redux HD): the command of the settings that a double click at <paramref name="point"/> opens with the
    /// Select tool, the building's or the drop zone's there, which is then the menu's (<see cref="clickForMenu"/>); 0 for
    /// none.
    /// </summary>
    UINT settingsAt(const POINT& point);
    /// <summary>The unit at or beside <paramref name="point"/>, whose settings a double click opens; null for none.</summary>
    EditorObject* unitNear(const POINT& point) const;

    // The commands.

    /// <summary>Does command <paramref name="id"/> of the menus, the tool bars or a key.</summary>
    /// <returns>Whether it is one of the map's.</returns>
    bool command(UINT id);
    /// <summary>
    /// Whether command <paramref name="id"/> is taken while the button is held on the map: one the tools send themselves, or
    /// one that only changes how the map or the object to place looks.
    /// </summary>
    static bool isTakenInUse(UINT id);
    /// <summary>What the command's item shows now.</summary>
    CommandState stateOf(UINT id);

    /// <summary>Goes back to the select tool, deselecting everything; for areas when <paramref name="area"/>.</summary>
    /// <remarks>0x0041ab20.</remarks>
    void selectTool(bool area, int32_t command);
    /// <summary>Deletes the tool.</summary>
    void putAwayTool();
    /// <summary>The select tools' commands: a second press goes back to the plain one.</summary>
    void selectCommand(bool area);
    /// <summary>Back to the select tool, from any other.</summary>
    void stopTool();
    /// <summary>
    /// ID_PAINT, which the end of a pick on the map leads to: back to the select tool, with what was selected before the
    /// pick.
    /// </summary>
    void doneCommand();
    /// <summary>
    /// Has the map maker pick a value on the map by <paramref name="mode"/> (<see cref="MapPickTool"/>) for
    /// <paramref name="asker"/>.
    /// </summary>
    /// <returns>Whether the pick is on: not in the middle of a drag.</returns>
    bool startPick(int32_t mode, std::unique_ptr<MapPickAsker> asker);
    void noToolCommand();
    /// <summary>Raise and Lower Vertex: the tool, or the vertices selected at once.</summary>
    void vertexCommand(int32_t command, int32_t step);
    /// <summary>The Up and Down keys: the vertices selected, else the tool.</summary>
    void raiseOrLower(int32_t step);
    void hillCommand(int32_t command, bool flatten);
    void damageCommand(int32_t command, bool damage);
    void linkCommand(int32_t command, bool link);
    void eraseCommand();
    void rotateCommand();
    void sprayTreesCommand();
    /// <summary>Drag View and Zoom In and Out, as tools.</summary>
    void viewToolCommand(int32_t command, EditorTool* (*make)());
    /// <summary>View > Zoom In and Out: about the window's middle.</summary>
    void zoomCommand(bool zoomIn);
    void gridlinesCommand();
    /// <summary>View > Cells: the ground units can't enter or see through.</summary>
    void cellsCommand();
    void countBuildingsCommand();
    /// <summary>Esc: gives up a pick on the map and, out of a drag, goes back to the select tool.</summary>
    void escapeCommand();
    /// <summary>Enter: ends the path being picked on the map.</summary>
    void enterCommand();
    /// <summary>The Left and Right keys: the place tool's object turned.</summary>
    void frameCommand(int32_t delta, int32_t lastObjectCommand);
    /// <summary>A terrain or overlay of Map Features: painted on the tiles selected, else the tool.</summary>
    void terrainCommand(UINT id);
    void overlayCommand(UINT id);
    void overlayLayoutCommand(UINT id);
    /// <summary>
    /// A building of Map Features, <paramref name="id"/> on side <paramref name="side"/>, or -1 and -1 for none.
    /// </summary>
    void pickObject(int32_t id, int32_t side);
    /// <summary>The same for a unit, with its variant in <paramref name="sideAndVariant"/>'s high word.</summary>
    void pickMover(int32_t id, int32_t sideAndVariant);
    /// <summary>Mission > Drop Zones: the tool that places one of team 1's, or of a match's team 2's.</summary>
    void dropZoneCommand(bool team2);
    /// <summary>Undoes, or redoes, a step; one that can't be is said.</summary>
    void undoCommand();
    void redoCommand();
    void selectAllCommand();
    void cutCommand();
    void copyCommand();
    void pasteCommand(bool withGround);
    void duplicateCommand();
    /// <summary>The object of the popup menu goes to <paramref name="side"/>, with what it controls.</summary>
    void setClickedSide(int32_t side);
    /// <summary>
    /// The menu of a building's right click: the Link tool with it taken already (ID_LINK_BUILDINGS_TO_THIS as a control,
    /// ID_LINK_TO_CONTROL as one to link), or its links removed.
    /// </summary>
    void linkClicked(UINT id);
    /// <summary>The object of the popup menu is turned.</summary>
    void rotateClicked();
    void timeOfDayCommand(UINT id);
    void weatherCommand(UINT id);
    /// <summary>The mission's time of day and weather, "DUSK, RAIN".</summary>
    CString missionSetting() const;

    /// <summary>Uses <paramref name="painter"/> on what is selected; one that couldn't on all of it is said.</summary>
    void applyToSelection(BrushTool& painter);
    bool anythingSelected() const;
    bool anyObjectSelected() const;
    /// <summary>Port-only (Redux HD): whether Erase, Rotate, Damage and Repair work on what is selected.</summary>
    bool editsSelection() const;
    /// <summary>Port-only (Redux HD): whether the tool in use is one of the two that select.</summary>
    bool isSelecting() const { return toolCommand == ID_TOOLS_SELECT || toolCommand == ID_TOOLS_SELECT_AREA; }
    /// <summary>
    /// Port-only (Redux HD): whether the map's objects may come and go now: no tool in use, and no box about them open.
    /// </summary>
    bool canEditObjects() const;
    /// <summary>
    /// Port-only (Redux HD): whether a command may change the selected part of the map, with the sound of a refusal when
    /// not: it can take objects off it, and an open box about a unit or an objective holds on to them.
    /// </summary>
    bool mayEditSelection();
    bool canCopyObjects() const;
    bool canPasteObjects() const;
    bool canPasteWithoutGround() const;

    /// <summary>The cursor is over the window: the tool's cursor is drawn (+0x40).</summary>
    bool cursorInView = false;
    /// <summary>Port-only (Redux HD): whether the bitmap has the tool's cursor in it.</summary>
    bool cursorShows = false;
    /// <summary>The pixels of the bitmap the map is drawn into (+0x48).</summary>
    uint8_t* bits = nullptr;
    /// <summary>Its size: the window's rounded up to a multiple of 4 (+0x4c, +0x50).</summary>
    int32_t bitsWidth = 0;
    int32_t bitsHeight = 0;
    /// <summary>The current tool (+0x54); a select tool at first.</summary>
    EditorTool* tool = nullptr;
    /// <summary>
    /// The left button is down on the map and the tool in use (+0x58); the view scrolls when the cursor nears an edge.
    /// </summary>
    bool dragging = false;
    /// <summary>The tool can be applied where the cursor is (+0x59): its cursor or its "not allowed" one is drawn.</summary>
    bool canApply = false;
    /// <summary>The command that made the current tool (+0x5c).</summary>
    int32_t toolCommand = ID_TOOLS_SELECT;
    /// <summary>The view position of the window's top-left corner (+0x64).</summary>
    POINT origin = {};
    /// <summary>The gridlines (the objects' footprints too) are drawn (+0x6c).</summary>
    bool gridlines = true;
    /// <summary>The cells units can't enter or see through are drawn too (+0x6d).</summary>
    bool showCells = false;
    /// <summary>A select tool is on (+0x6e): commands work on what is selected.</summary>
    /// <remarks>
    /// Original behaviour: it's off with the Select tool a map starts with, and once a building's button is let go, so
    /// that the palette's buttons take their tools there.
    /// </remarks>
    bool selectMode = false;
    /// <summary>The last mouse position (+0x70), and the last click's in the game's units, which Delta measures from.</summary>
    POINT lastMouse = {};
    POINT measurePoint = {};
    /// <summary>The object last clicked with the right button, which the popup menu's commands work on.</summary>
    EditorObject* clickedObject = nullptr;
    /// <summary>What was selected may have changed: whether the tools have a target is asked again.</summary>
    bool refreshEnabling = true;

private:
    /// <summary>
    /// Draws the terrain and objects into <see cref="bits"/>, then through <paramref name="dc"/> the marks, with the link
    /// lines when <paramref name="links"/>, and, when the gridlines are on, the footprints.
    /// </summary>
    void drawPicture(HDC dc, bool links);
    /// <summary>The commands that come in ranges: a terrain, an overlay, the time of day, the weather.</summary>
    bool rangeCommand(UINT id);
    void moveSelectedVertices(int32_t step);
    void useTool(EditorMap& editorMap, int32_t x, int32_t y, ToolKeys keys);
    void showStepFailed(int32_t step, UINT failed);
    void startPaste(std::shared_ptr<const ObjectCopy> copy, UINT command);
    void finishPaste(const CString& message);
    /// <summary>Whether a Map Features command has something to paint, and whether it's the tool.</summary>
    CommandState paletteState(UINT id) const;
    CommandState damageState(UINT id);
    CommandState rotateState();
    int32_t dropZonesOf(int32_t side) const;
    /// <summary>The tool of the pick on the map that is on.</summary>
    MCOptionalRef<MapPickTool> pickTool() const;

    /// <summary>
    /// Port-only (Redux HD): the map's last picture, what it was drawn from, and room to look at what it would be now.
    /// </summary>
    std::vector<uint8_t> _picture;
    DrawnState _drawn;
    DrawnState _now;
    /// <summary>Port-only (Redux HD): what was selected as the pick on the map began, for its end.</summary>
    MapSelection _selectedBeforePick;
    /// <summary>Port-only (Redux HD): the tool is being applied, and the drag was to end meanwhile.</summary>
    bool _usingTool = false;
    bool _endAfterUse = false;
    /// <summary>Whether Rotate, Damage and Repair have a target among what is selected.</summary>
    bool rotateEnabled = true;
    bool damageEnabled = true;
    bool repairEnabled = true;
    /// <summary>The cursor without a tool.</summary>
    CursorTool defaultCursor;
};
