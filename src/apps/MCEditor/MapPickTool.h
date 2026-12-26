#pragma once

#include <list>
#include <memory>
#include <vector>

#include "EditorTool.h"
#include "lib/MCOptionalRef.h"

class EditorObject;
class LinkMarker;

// The tool the orders' and objectives' value fields put on the view (WM_EDITOR_PICK) to pick their value on the map
// (virtual table 0x00502468, 0x0046f700-0x00470600). Its source file name wasn't kept; the names are the port's.

/// <summary>The view message that makes a pick tool the tool: wParam its mode (<see cref="MapPickTool"/>), lParam the window told.</summary>
inline constexpr UINT WM_EDITOR_PICK = WM_USER + 261;
/// <summary>
/// The message a pick tool sends the window that asked: for a path, wParam the number of points and lParam an array of
/// their map positions (POINT); else wParam the object id (0 for a location) and lParam the POINT picked (a location's
/// map position, an object's cell). A pick that was given up has no points, or <see cref="NOTHING_PICKED"/> as its
/// column: what the window had stays.
/// </summary>
inline constexpr UINT WM_EDITOR_PICKED = WM_USER + 262;
inline constexpr LONG NOTHING_PICKED = -1;
/// <summary>Port-only (Redux HD): posted to the window that asked when another tool took the pick's place.</summary>
inline constexpr UINT WM_EDITOR_PICK_LEFT = WM_USER + 264;

/// <summary>What was picked on the map.</summary>
struct MapPick
{
    /// <summary>Whether it's a path: its points then are in <see cref="path"/>.</summary>
    bool isPath = false;
    /// <summary>The object's id; 0 for a place.</summary>
    uint32_t objectId = 0;
    /// <summary>A place's map position, an object's cell.</summary>
    POINT point = {NOTHING_PICKED, NOTHING_PICKED};
    /// <summary>The points' map positions.</summary>
    std::vector<POINT> path;

    /// <summary>Whether the pick was given up: what the box had stays.</summary>
    bool isNothing() const { return isPath ? path.empty() : point.x == NOTHING_PICKED; }
};

/// <summary>Port-only (Redux HD): who a pick is for: a box, through its window.</summary>
class MapPickAsker
{
public:
    virtual ~MapPickAsker() = default;
    /// <summary>
    /// Says what to click, as the box that asked is hidden meanwhile and nothing else does; empty once the pick is over.
    /// </summary>
    virtual void showPrompt(const char* prompt) = 0;
    /// <summary>
    /// Takes what was picked. The view is to go back to the select tool, though not in this call, as the pick's tool makes
    /// it.
    /// </summary>
    virtual void picked(const MapPick& pick) = 0;
    /// <summary>Another tool takes the pick's place: nothing was picked.</summary>
    virtual void left() = 0;
};

/// <summary>What a pick tool picks: the low word of its mode.</summary>
enum MapPickKind : int32_t
{
    /// <summary>A map position.</summary>
    PICK_LOCATION = 0,
    /// <summary>A structure (or drop zone).</summary>
    PICK_STRUCTURE = 1,
    /// <summary>A mech or vehicle.</summary>
    PICK_UNIT = 2,
    /// <summary>A path of up to 16 points, ended by Enter or Escape.</summary>
    PICK_PATH = 3,
    /// <summary>Port-only (Redux HD): a mech or vehicle, or a structure where none stands.</summary>
    PICK_UNIT_OR_STRUCTURE = 4,
};

/// <summary>Where a pick tool's mode has its filter: in its high word.</summary>
inline constexpr int32_t PICK_FILTER_SHIFT = 0x10;

/// <summary>The conditions a picked object must meet: the high word of a pick tool's mode.</summary>
enum MapPickFilter : int32_t
{
    /// <summary>Its type is capturable.</summary>
    PICK_CAPTURABLE = 1,
    /// <summary>Its type can be destroyed, or it is a mech or vehicle.</summary>
    PICK_DESTROYABLE = 2,
    /// <summary>It is the player's.</summary>
    PICK_PLAYERS = 4,
    /// <summary>It is the enemy's.</summary>
    PICK_ENEMYS = 8,
    /// <summary>It isn't the player's.</summary>
    PICK_NOT_PLAYERS = 0x10,
    /// <summary>It isn't the enemy's.</summary>
    PICK_NOT_ENEMYS = 0x20,
    /// <summary>Port-only (Redux HD): it isn't a match map's third side's.</summary>
    PICK_NOT_THIRD = 0x40,
    /// <summary>
    /// Port-only (Redux HD): for a structure, a wall or bridge is one too, where no object covers it (its id then
    /// <c>WALL_TARGET_ID</c> and its kind).
    /// </summary>
    PICK_WALLS = 0x80,
};

/// <summary>
/// The filter (MapPickFilter) a target of orders of kind <paramref name="orders"/> (UnitBrain::type) of a unit of
/// <paramref name="side"/> is picked by.
/// </summary>
/// <remarks>0x00419600, also inlined in UnitOrdersDialog::setBrain.</remarks>
int32_t ordersTargetFilter(int32_t orders, int32_t side);

/// <summary>
/// The tool that picks a value on the map for the box that asked: a click picks a location, structure or unit; for a
/// path each click adds a point (a line follows the cursor from the last) until Enter or the 16th point. The
/// value goes to the box (<see cref="MapPickAsker"/>), and the view goes back to the select tool.
/// </summary>
/// <remarks>0x1343c bytes, virtual table 0x00502468 (11 slots).</remarks>
class MapPickTool : public CursorTool
{
public:
    /// <summary>The cursor image's size, as the place tool's.</summary>
    static constexpr int32_t IMAGE_WIDTH = 0x140;
    static constexpr int32_t IMAGE_HEIGHT = 0xf0;
    /// <summary>The most points a path takes: the one past it ends the pick.</summary>
    static constexpr size_t MAX_PATH_POINTS = 0xf;

    /// <summary>A tool picking by <paramref name="mode"/> (kind and filter) for <paramref name="asker"/>.</summary>
    /// <remarks>0x0046f700.</remarks>
    MapPickTool(int32_t mode, std::unique_ptr<MapPickAsker> asker);
    /// <remarks>
    /// 0x0046f7d0. Port: a path's lines go with it, which the original leaves on the map. Port-only (Redux HD): the status
    /// bar's prompt goes, and the box hears of a pick that has no answer (<see cref="MapPickAsker::left"/>).
    /// </remarks>
    ~MapPickTool() override;

    /// <summary>Starts a click: nothing picked yet.</summary>
    /// <returns>true.</returns>
    /// <remarks>0x0046f840.</remarks>
    bool begin(EditorMap& map) override;
    /// <summary>When the pick is done, gives the value to the box that asked.</summary>
    /// <returns>null.</returns>
    /// <remarks>0x0046f860.</remarks>
    EditorAction* end() override;
    /// <summary>Picks at the cell under (<paramref name="x"/>, <paramref name="y"/>), or adds it to the path.</summary>
    /// <returns>false off the grid.</returns>
    /// <remarks>0x0046f960.</remarks>
    bool apply(EditorMap& map, int32_t x, int32_t y, ToolKeys keys) override;
    /// <returns>true.</returns>
    /// <remarks>0x0046fda0.</remarks>
    bool applyAgain(EditorMap& map, int32_t x, int32_t y, ToolKeys keys) override;
    /// <summary>
    /// Follows the cursor, then whether the cell under (<paramref name="x"/>, <paramref name="y"/>) can be picked: a
    /// location anywhere; a structure or unit there that meets the filter; a path point on a free cell (no mech or
    /// vehicle one cell down-right) with no water or cliff on its tile.
    /// </summary>
    /// <remarks>0x0046fdb0.</remarks>
    bool canApply(EditorMap& map, int32_t x, int32_t y, ToolKeys keys) override;
    /// <summary>A location's cursor is the flag object tinted green; the others the tool's cursor.</summary>
    /// <remarks>0x00470130.</remarks>
    const uint8_t* cursorImage(EditorMap& map, const POINT& position, POINT* topLeft, SIZE* size,
                               int32_t zoom) override;
    /// <summary>Makes the path's line follow the cursor from its last point.</summary>
    /// <remarks>0x00470600.</remarks>
    void track(EditorMap& map, int32_t x, int32_t y, ToolKeys keys) override;

    /// <summary>
    /// Whether a pick of <paramref name="kind"/> (PICK_STRUCTURE or PICK_UNIT) by <paramref name="filter"/>
    /// (MapPickFilter) takes <paramref name="object"/>, the one on the cell; not for null.
    /// </summary>
    static bool accepts(const EditorObject* object, int32_t kind, int32_t filter);
    /// <summary>Ends the pick (Enter): takes the marks off the map and sends what was picked.</summary>
    /// <remarks>0x004703e0.</remarks>
    void finish(EditorMap& map);
    /// <summary>
    /// Escape: ends the pick with nothing. EB-204 fixed: the original's Escape ends a path as Enter does, and empties the
    /// field of another pick.
    /// </summary>
    void giveUp(EditorMap& map);
    /// <summary>The Erase key: takes the path's last point off, or with none left ends the pick.</summary>
    /// <remarks>0x00470400.</remarks>
    void removeLastPoint(EditorMap& map);

private:
    /// <summary>The low word of <see cref="mode"/>.</summary>
    int32_t kind() const;
    /// <summary>
    /// Port-only (Redux HD): what the status bar says while it picks: the box that asked is hidden meanwhile, so nothing
    /// else says what to click.
    /// </summary>
    const char* prompt() const;
    /// <summary>Port-only (Redux HD): what it picks on a cell: a unit or a structure, for one that picks either.</summary>
    int32_t kindOn(EditorMap& map, int32_t col, int32_t row) const;
    /// <summary>
    /// Port-only (Redux HD): the kind of the wall or bridge on cell (<paramref name="col"/>, <paramref name="row"/>)'s
    /// tile when the filter takes them (<see cref="PICK_WALLS"/>) and no object covers the cell; else OVERLAY_NONE.
    /// </summary>
    int32_t pickableWall(EditorMap& map, int32_t col, int32_t row) const;
    /// <summary>Whether <paramref name="object"/> meets <paramref name="filter"/>.</summary>
    /// <remarks>0x00470070.</remarks>
    static bool passesFilter(const EditorObject* object, int32_t filter);
    /// <summary>
    /// The view position of cell (<paramref name="col"/>, <paramref name="row"/>)'s centre on the terrain, computed as
    /// the original does.
    /// </summary>
    static POINT cellCentreView(EditorMap& map, int32_t col, int32_t row);
    /// <summary>Puts a new line marker that follows the cursor at view position (<paramref name="x"/>, <paramref name="y"/>).</summary>
    void placeEndMarker(EditorMap& map, int32_t x, int32_t y);

    /// <summary>
    /// The value picked: a location's map position, an object's cell; for a path, the view position of its last
    /// point (+0x810, +0x814).
    /// </summary>
    int32_t x = -1;
    int32_t y = -1;
    /// <summary>The object id picked; 0 for a location (+0x818).</summary>
    uint32_t pickedId = 0xffffffff;
    /// <summary>The pick is done: <see cref="end"/> sends it (+0x81c).</summary>
    bool picked = false;
    /// <summary>The kind (low word) and filter (high word) (+0x820).</summary>
    int32_t mode;
    /// <summary>The path's points in map units (+0x828).</summary>
    std::list<POINT> path;
    /// <summary>Who the value goes to (+0x830, a window).</summary>
    std::unique_ptr<MapPickAsker> _asker;
    /// <summary>The location cursor's image (+0x834), 0xff transparent.</summary>
    uint8_t pickImage[IMAGE_WIDTH * IMAGE_HEIGHT] = {};
    /// <summary>The line from the path's last point to the cursor (+0x13434); the map's marks own it.</summary>
    LinkMarker* endMarker = nullptr;
    /// <summary>The map the path's lines are on, till the pick is done.</summary>
    MCOptionalRef<EditorMap> _marked;
};
