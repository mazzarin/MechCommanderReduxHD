#pragma once

#include <array>
#include <list>
#include <map>
#include <functional>
#include <optional>
#include <set>
#include <span>
#include <string>
#include <tuple>
#include <vector>

#include "EditorFiles.h"
#include "EditorTile.h"
#include "FileNumbers.h"
#include "KeptMovement.h"
#include "MissionForce.h"
#include "MissionText.h"
#include "MissionTimeOfDay.h"
#include "MissionWeather.h"
#include "mission/MCDropZone.h"
#include "mission/MCMissionEvents.h"
#include "mission/MCMissionSource.h"
#include "mission/MCOrdersScript.h"
#include "mission/MCScriptPlace.h"

class ControlLink;
class DaoDatabase;
class EditorObject;
class GlobalMap;
class ScenarioMap;
struct MCMapPiece; // network/MCMapProblems.h
class MapMarker;
class MoverObject;
class Objective;
class StructureRecord;

// The map the editor edits (the document's map, DreditorDoc +0x68; the class at 0x00450960-0x0045e170 and more). Its
// source file name wasn't kept; the names are the port's. Translated so far: construction, tile and vertex access,
// the projection between map and view coordinates (in x87 extended precision, as the original computes it), the
// terrain height, drawing the terrain, objects and footprints, placing objects, and reading a map's .elv and .obj
// files.

/// <summary>Cells per tile side, as the map's cell grid counts them.</summary>
inline constexpr int32_t MAP_CELLS_PER_TILE = 3;
/// <summary>The last byte of an object's record in a .obj file: its look (1 destroyed), and above it its ground tile.</summary>
inline constexpr uint8_t OBJECT_LOOK_MASK = 0xf;
inline constexpr int32_t OBJECT_GROUND_TILE_SHIFT = 4;
/// <summary>Tiles per side of a terrain block in the .elv and .obj files.</summary>
inline constexpr int32_t MAP_BLOCK_TILES = 20;
/// <summary>Tiles per row of the drawn-tile bits (the largest map's side).</summary>
inline constexpr int32_t MAP_VISIBLE_ROW = 0xf0;
/// <summary>Words of the drawn-tile bits: each holds 8 tiles in its low byte.</summary>
inline constexpr size_t MAP_VISIBLE_WORDS = 0x1c20;

/// <summary>The colour of the tiles' outlines when the gridlines are on (0x00527de0).</summary>
extern int32_t gridLineColor;
/// <summary>The colour of a selected tile's outline (0x00527de8).</summary>
extern int32_t selectedTileColor;
/// <summary>The colour of the selected vertices' squares (0x00527ddc, yellow).</summary>
extern COLORREF vertexMarkColor;
/// <summary>Whether a selected vertex shows its elevation (0x00527df0, on).</summary>
extern bool showVertexHeights;
/// <summary>The colour of the control structures' link lines (0x00527df8).</summary>
extern COLORREF linkLineColor;

/// <summary>A view coordinate <see cref="EditorMap::removeMark"/> takes as "every mark of the marker" (0x004fea50).</summary>
inline constexpr int32_t MARK_ANYWHERE = 0x7fffffff;

/// <summary>
/// Where <see cref="EditorMap::regionOf"/> puts a tile: inside the play area, outside it, on its edge (0x004fea58,
/// 0x004fea5c, 0x004fea60). It is also the tile's draw mode.
/// </summary>
inline constexpr int32_t REGION_INSIDE = 1;
inline constexpr int32_t REGION_OUTSIDE = 0;
inline constexpr int32_t REGION_EDGE = -1;

/// <summary>
/// Port-only (Redux HD): what a save of the mission writes. A full save writes its mission FIT and scripts after its
/// rows and save game (MapDocument::saveAll); a Quick Save only its rows, their orders (QuickOrdersPath) and save game,
/// so a match map's save keeps the needs the last full save gave it (MultiMap::writeSave), which say what the mission on
/// disk holds.
/// </summary>
enum class MissionSave
{
    Full,
    Quick,
};

/// <summary>
/// Port-only (Redux HD): what goes with objects that are taken off a map, or with a unit's side, by the user's leave.
/// </summary>
struct LostReferences
{
    /// <summary>The objectives that refer to them.</summary>
    std::vector<Objective*> objectives;
    /// <summary>The other units whose orders aim at them.</summary>
    std::vector<MoverObject*> units;
};

/// <summary>Port-only (Redux HD): what is selected on a map: its objects of all kinds, tiles and vertices.</summary>
struct MapSelection
{
    std::vector<EditorObject*> objects;
    std::vector<EditorTile*> tiles;
    std::list<POINT> vertices;
};

/// <summary>A tool's mark: a shape at a view position.</summary>
struct MapMark
{
    /// <summary>The view position.</summary>
    int32_t x;
    int32_t y;
    /// <summary>The shape (the tool's).</summary>
    MapMarker* marker;
};

/// <summary>The editor's map: tiles, the objects on them and the cell grid the objects occupy.</summary>
/// <remarks>
/// 0x7114 bytes in the original, with a virtual table (0x004fea78); <see cref="SingleMap"/> and
/// <see cref="MultiMap"/> derive from it.
/// </remarks>
class EditorMap
{
public:
    /// <summary>
    /// A map of <paramref name="maxRow"/> x <paramref name="maxCol"/> new tiles (<see cref="EditorTile::EditorTile"/>), the
    /// tiles in the cut-off corners marked, and an empty cell grid.
    /// </summary>
    EditorMap(int32_t maxRow, int32_t maxCol);
    /// <summary>Deletes the tiles and the placed objects.</summary>
    virtual ~EditorMap();
    EditorMap(const EditorMap&) = delete;
    EditorMap& operator=(const EditorMap&) = delete;

    /// <summary>
    /// Writes the mission <paramref name="name"/>: its records in <paramref name="database"/> and its files, for a
    /// save of kind <paramref name="save"/>.
    /// </summary>
    /// <returns>Whether it was written.</returns>
    /// <remarks>Virtual table slot 1. Port-only (Redux HD): the save's kind.</remarks>
    virtual bool saveMission(DaoDatabase& database, CString& name, MissionSave save) = 0;
    /// <summary>
    /// Port-only (Redux HD): what of <see cref="saveMission"/> the mission's FIT and script are written from: its records
    /// in <paramref name="database"/> and its units' orders.
    /// </summary>
    /// <returns>false when they weren't all written, which is said here.</returns>
    virtual bool saveRows(DaoDatabase& database, const CString& name, MissionSave save) = 0;
    /// <summary>
    /// Checks that the mission can be saved, saying why not in a message: the first of the map's problems that stops a
    /// save (network/MCMapProblems.h, whose list the Problems pane shows), and a question of each order whose wall is gone.
    /// </summary>
    /// <param name="toClear">
    /// Port-only (Redux HD): gets the units whose orders the map maker lets the save clear, for the caller to clear once it
    /// is to be made; those in it aren't asked about again.
    /// </param>
    /// <remarks>
    /// Virtual table slot 2 (0x00470650 on a single-player map, 0x00468de0 on a match map); the arguments aren't used.
    /// Port-only (Redux HD): both maps' checks are one list. A single-player mission has no budget of objects: 1998's
    /// were its game's memory, and it plays in Redux HD, which has no such limit.
    /// </remarks>
    bool checkMission(DaoDatabase& database, const CString& name, std::vector<MoverObject*>& toClear);
    /// <summary>Reads the mission <paramref name="name"/>'s data from <paramref name="database"/> onto the map.</summary>
    /// <returns>Whether it loaded.</returns>
    /// <remarks>Virtual table slot 3 (pure in the base; the slots 1-6 are).</remarks>
    virtual bool loadMission(DaoDatabase& database, const CString& name) = 0;
    /// <summary>
    /// The map's size as New Map and the mission's record count it: 0 for 120 tiles a side, 1 for 180, 2 for 240. The
    /// mission's collision grid follows it.
    /// </summary>
    uint8_t sizeStep() const;
    /// <summary>The most turrets the mission may have.</summary>
    /// <remarks>Virtual table slot 4.</remarks>
    virtual int32_t maxTurrets() = 0;
    /// <summary>The most drop zones the mission may have.</summary>
    /// <remarks>Virtual table slot 5.</remarks>
    virtual int32_t maxDropZones() = 0;
    /// <summary>The most players the mission may have.</summary>
    /// <remarks>Virtual table slot 6. Nothing in the editor calls it.</remarks>
    virtual int32_t maxPlayers() = 0;
    /// <summary>
    /// Port-only (Redux HD): the files <see cref="saveMission"/> writes for mission <paramref name="name"/>, for the
    /// document to check before its save writes any; the base's are the units' orders (<see cref="writeUnits"/>).
    /// </summary>
    virtual std::vector<EditorSaveFile> missionFiles(DaoDatabase& database, const CString& name, MissionSave save);
    /// <summary>
    /// Port-only (Redux HD): the files of the mission <paramref name="name"/>'s own beside those every mission has
    /// (MissionForce.h): its units' profiles.
    /// </summary>
    virtual std::vector<OwnFile> ownFiles(const CString& name) const;
    /// <summary>
    /// Draws the mission's marks (its drop zones and the like) on the tactical map picture <paramref name="image"/>
    /// (<paramref name="width"/> x <paramref name="height"/>, 3 bytes a pixel).
    /// </summary>
    /// <returns>
    /// Port-only (Redux HD): the marks drawn, by what each says: a drop zone's tag F1 to F3, an objective's pin 1 to 6
    /// (MCMapPictures::MCStampedMarks).
    /// </returns>
    /// <remarks>Virtual table slot 7; the base draws none (0x00450de0).</remarks>
    virtual std::vector<std::string> drawMissionMarks([[maybe_unused]] uint8_t* image, [[maybe_unused]] int32_t width,
                                                      [[maybe_unused]] int32_t height)
    {
        return {};
    }

    /// <summary>The tile at (<paramref name="col"/>, <paramref name="row"/>), or null outside the map.</summary>
    EditorTile* getTile(int32_t col, int32_t row);
    const EditorTile* getTile(int32_t col, int32_t row) const;
    /// <summary>
    /// Which side of the play area's edges tile (<paramref name="col"/>, <paramref name="row"/>) lies on: inside when
    /// exactly one of two edge tests holds and the tile isn't a corner tile, on the edge when it lies on either line.
    /// </summary>
    /// <returns><c>REGION_INSIDE</c>, <c>REGION_OUTSIDE</c> or <c>REGION_EDGE</c>.</returns>
    /// <remarks>
    /// Inlined in the original (drawTerrain 0x00451560, generateMap 0x00449290). Original behaviour: a tile off the
    /// map that passes the edge tests is read through a null pointer.
    /// </remarks>
    int32_t regionOf(int32_t col, int32_t row);
    /// <summary>
    /// The map position of vertex (<paramref name="col"/>, <paramref name="row"/>): its column and row times
    /// <c>tileWorldWidth</c> and <c>tileWorldHeight</c>, its elevation times <c>elevationScale</c>; the last row and
    /// column are the corners of the tiles before them.
    /// </summary>
    /// <returns>false outside the map.</returns>
    bool getVertex(int32_t col, int32_t row, int32_t* x, int32_t* y, int32_t* z);
    /// <summary>The view position of map position (<paramref name="x"/>, <paramref name="y"/>, <paramref name="z"/>).</summary>
    void mapToView(int32_t x, int32_t y, int32_t z, int32_t* viewX, int32_t* viewY);
    /// <summary>
    /// The vertex whose view position is nearest (<paramref name="viewX"/>, <paramref name="viewY"/>), and the view
    /// offset from it.
    /// </summary>
    /// <returns>Whether any vertex was found.</returns>
    bool findNearestVertex(int32_t viewX, int32_t viewY, int32_t* col, int32_t* row, int32_t* offsetX,
                           int32_t* offsetY);
    /// <summary>
    /// Port-only (Redux HD): the same among the vertices no more than <paramref name="rows"/> rows from
    /// <paramref name="viewX"/> in their column.
    /// </summary>
    bool findNearestVertexWithin(double rows, int32_t viewX, int32_t viewY, int32_t* col, int32_t* row,
                                 int32_t* offsetX, int32_t* offsetY);
    /// <summary>
    /// The map position under view position (<paramref name="viewX"/>, <paramref name="viewY"/>): where the view ray
    /// meets the plane of the nearest vertex and two of its neighbours.
    /// </summary>
    void viewToMap(int32_t viewX, int32_t viewY, int32_t* x, int32_t* y, int32_t* z);
    /// <summary>The view position of vertex (<paramref name="col"/>, <paramref name="row"/>).</summary>
    /// <returns>false, setting nothing, outside the map.</returns>
    /// <remarks>0x00452af0.</remarks>
    bool getVertexView(int32_t col, int32_t row, int32_t* viewX, int32_t* viewY);
    /// <summary>
    /// The terrain's height at map position (<paramref name="x"/>, <paramref name="y"/>): on the plane of the tile
    /// triangle it lies in (the tile is split from its first corner to its last).
    /// </summary>
    /// <remarks>0x004534d0.</remarks>
    int32_t terrainHeight(int32_t x, int32_t y);

    /// <summary>
    /// Draws the terrain into <paramref name="buffer"/> (<paramref name="width"/> x <paramref name="height"/>, the
    /// view from <paramref name="origin"/>) at zoom level <paramref name="zoom"/>: every tile (copied inside the play
    /// area, amber outside it, brighter when highlighted, outlined when <paramref name="gridlines"/>) and its
    /// overlay, the selected tiles again on top, then the drop zones and objects on drawn tiles.
    /// </summary>
    /// <returns>true.</returns>
    /// <remarks>0x00451560. Marks the drawn tiles in <see cref="visibleTiles"/>.</remarks>
    bool drawTerrain(const POINT& origin, uint8_t* buffer, int32_t width, int32_t height, bool gridlines, int32_t zoom);
    /// <summary>
    /// Draws the outline of every cell the objects' footprints cover, in cyan, on <paramref name="dc"/> (the view from
    /// <paramref name="origin"/>).
    /// </summary>
    /// <param name="cells">Also the drawn tiles' cells the scenario map blocks (red) or blocks the sight through (cyan),
    /// then the global map's doors (yellow).</param>
    /// <returns>true.</returns>
    /// <remarks>0x00454760.</remarks>
    bool drawFootprints(const POINT& origin, HDC dc, int32_t width, int32_t height, bool cells, int32_t zoom);
    /// <summary>
    /// Draws the tactical map into <paramref name="buffer"/> (<paramref name="width"/> x <paramref name="height"/>, the
    /// map turned 45 degrees, a tile a 3 x 3 block): objects the tactical map shows in orange, overlays in their
    /// kind's colour, else the terrain shaded by its height; each colour the nearest of <paramref name="colors"/>
    /// (a BITMAPINFO's colour table).
    /// </summary>
    /// <returns>true.</returns>
    /// <remarks>0x004572e0, in x87 extended precision as the original computes it.</remarks>
    bool drawTacticalMap(uint8_t* buffer, int32_t width, int32_t height, const uint8_t* colors);
    /// <summary>
    /// The tactical map colour (blue, green, red into <paramref name="bgr"/>) of cell (<paramref name="subX"/>,
    /// <paramref name="subY"/>) of tile (<paramref name="col"/>, <paramref name="row"/>): an object shown on the
    /// tactical map, the overlay's corner, or the terrain shaded by its height of <paramref name="highest"/>.
    /// </summary>
    /// <remarks>Inlined in 0x004572e0 and 0x00457e10. Without a tile or object the colour is left as it is.</remarks>
    void tacticalCellColor(int32_t col, int32_t row, int32_t subX, int32_t subY, int32_t highest, uint8_t* bgr);
    /// <summary>
    /// The position of cell (<paramref name="col"/>, <paramref name="row"/>) in the turned tactical map picture
    /// <see cref="writeTacticalImages"/> makes.
    /// </summary>
    /// <remarks>0x0045d140, in x87 extended precision as the original computes it.</remarks>
    void cellToTactical(int32_t col, int32_t row, int32_t* x, int32_t* y) const;
    /// <summary>
    /// Writes the terrain (.elv): the signature, a table of the 20 x 20-vertex blocks' offsets, then each block's
    /// vertices (elevation + 1, terrain type, the tile and its overlay).
    /// </summary>
    /// <returns>true.</returns>
    /// <remarks>0x004564d0.</remarks>
    bool writeElevations(CArchive& archive);
    /// <summary>
    /// Writes the objects (.obj) block by block (the game's tile size, the offsets in a table at the start, patched
    /// at the end through <paramref name="file"/>): each object's FIT id, its offset in the view from its tile's
    /// vertex, its tile and block, and its look. <see cref="objects"/> is sorted by block for it and back after.
    /// </summary>
    /// <returns>true.</returns>
    /// <remarks>0x00456770.</remarks>
    bool writeObjects(CArchive& archive, CFile& file);
    /// <summary>
    /// Writes the buildings the overlays make (.bdg): a count (patched at the end through <paramref name="file"/>),
    /// then for each overlay that is damaged, or has a damaged look in the library, its block, its vertex in the
    /// block, the building type of its kind and whether it is damaged.
    /// </summary>
    /// <returns>true.</returns>
    /// <remarks>0x00456f60.</remarks>
    bool writeBuildings(CArchive& archive, CFile& file);
    /// <summary>
    /// Writes the tiles for the game to load first (.pre): the ids of the tiles in use among the first 3711, as long
    /// as their art comes to less than 2 MB.
    /// </summary>
    /// <returns>true.</returns>
    /// <remarks>0x00457200.</remarks>
    bool writePreload(CFile& file);
    /// <summary>
    /// Replaces mission <paramref name="missionId"/>'s rows: deletes its structures, lookout points, objectives, their
    /// scripts and units, writes the units (<see cref="writeUnits"/>) and structures (<see cref="writeStructures"/>),
    /// then each objective with a value set: its Objectives row and its script (<see cref="Objective::writeScripting"/>).
    /// </summary>
    /// <returns>Whether everything was written; false after a database error.</returns>
    /// <remarks>0x00458d50 (MissionSave.cpp). Port-only (Redux HD): <paramref name="save"/>, for writeUnits.</remarks>
    bool saveUnits(DaoDatabase& database, long missionId, MissionSave save);
    /// <summary>
    /// Puts each side's units in force groups (<see cref="assignForceGroups"/>), then writes a MissionAssignments row per
    /// unit, side by side in the order the rows are read back (MCUnitSidePasses, force group, role), and its orders to
    /// the mission's warrior FIT (Data\Missions\Warriors\&lt;ScriptFileName&gt;.fit). Port-only (Redux HD): there on a
    /// full <paramref name="save"/> only, as the mission FIT that numbers the warriors is; a Quick Save's orders go
    /// beside a file of their own (QuickOrdersPath), which they replace once the rows are kept (<see cref="keepOrders"/>).
    /// </summary>
    /// <returns>true.</returns>
    /// <remarks>
    /// 0x004598e0. Port: throws <see cref="DaoException"/> when the orders can't be written.
    /// </remarks>
    bool writeUnits(DaoDatabase& database, long missionId, MissionSave save);
    /// <summary>Port-only (Redux HD): the rows of the trains after the units', where a mission has any.</summary>
    virtual void writeTrains(DaoDatabase& /*database*/, long /*missionId*/) {}
    /// <summary>
    /// Port-only (Redux HD): once a save's rows are kept, puts a Quick Save's orders in the last one's place, or deletes
    /// the last one's after a full save, whose orders the mission's warrior FIT has.
    /// </summary>
    /// <remarks>Throws <see cref="DaoException"/> when it can't.</remarks>
    void keepOrders(MissionSave save);
    /// <summary>
    /// Port-only (Redux HD): whether a full save as mission <paramref name="name"/> writes no script of its units' orders
    /// (<see cref="writeUnits"/>) over one that somebody wrote.
    /// </summary>
    bool mayWriteOrdersScript(const CString& name);
    /// <summary>
    /// Port-only (Redux HD): whether a unit has as its own script, in the mission's text, the one a save of the mission
    /// <paramref name="name"/> writes the orders in.
    /// </summary>
    bool isOrdersScriptOfUnit(const CString& name) const;
    /// <summary>
    /// Port-only (Redux HD): the scripts of orders, in lower case, that a save made and that couldn't be read back with the
    /// mission. Those orders are nowhere else.
    /// </summary>
    std::set<std::string> unreadOrdersScripts;
    /// <summary>
    /// Port-only (Redux HD): keeps the script of orders of the mission <paramref name="name"/> beside
    /// (<see cref="KEPT_ORDERS_SUFFIX"/>) if it is one of <see cref="unreadOrdersScripts"/>: done before the mission's text
    /// is written, as a save of what opens from that writes over the script, or takes it away. Whether it is kept, or there
    /// is none to keep.
    /// </summary>
    [[nodiscard]] bool keepUnreadOrders(const CString& name) const;
    /// <summary>The file it is kept in, where there is one to keep.</summary>
    std::optional<CString> keptOrdersPath(const CString& name) const;
    /// <summary>
    /// Port-only (Redux HD): notes that the script of orders of the mission <paramref name="name"/> is a save's of this
    /// map: what another had in it is kept beside.
    /// </summary>
    void takeOrdersScript(const CString& name);
    /// <summary>Port-only (Redux HD): whether this is a match (multiplayer) map.</summary>
    bool isMatchMap() const;
    /// <summary>
    /// Puts each side's units in force groups by the objectives that refer to them (MCGroupUnits): 32 a side
    /// (1998's editor had 12). A unit no group takes keeps the group and role it had.
    /// </summary>
    /// <remarks>Part of 0x004598e0.</remarks>
    void assignForceGroups();
    /// <summary>
    /// Port-only (Redux HD): the number <paramref name="mover"/> has in play (its part id, for map makers' scripts) were
    /// it on <paramref name="side"/>, its force group as the save gives it (MCUnitPartIds); -1 when it would have none.
    /// </summary>
    int32_t unitPartId(const MoverObject& mover, int32_t side);
    /// <summary>Port-only (Redux HD): whether <paramref name="mover"/> joins the player: a match map's never do.</summary>
    bool isJoiningUnit(const MoverObject& mover) const;
    bool hasJoiningUnits() const;
    /// <summary>
    /// Port-only (Redux HD): for the script's writer, by the objectives' numbers in the mission as <see cref="saveUnits"/>
    /// gives them, the part ids of the targets it is to count (Objective::targetIds).
    /// </summary>
    std::vector<std::vector<int32_t>> objectiveTargetIds();
    /// <summary>
    /// Port-only (Redux HD): where the four units of <paramref name="zone"/> start, the first at the zone's place, as its
    /// mission's file gives them (<see cref="writeDropZones"/>, FitAbl::writeDropZoneOffsets).
    /// </summary>
    std::vector<MCScriptPlace> dropZonePlaces(const EditorObject& zone) const;
    /// <summary>Replaces the mission's DropZones rows with the drop zones, the other side's first.</summary>
    /// <returns>true.</returns>
    /// <remarks>0x0045ab80.</remarks>
    bool writeDropZones(DaoDatabase& database, long missionId);
    /// <summary>
    /// Writes the Structure rows of the controllers with links and their StructureLinks rows (a power station's also
    /// for the turrets of its turret controls), then of the other structures with a role (classes 2-8 and the turrets
    /// no control has).
    /// </summary>
    /// <returns>false after a database error, which a message box reports.</returns>
    /// <remarks>0x0045b450.</remarks>
    bool writeStructures(DaoDatabase& database, long missionId);
    /// <summary>
    /// Adds or updates <paramref name="object"/>'s Structure row in <paramref name="structures"/>: its block, vertex
    /// and number, building type, identifier, side and whether it can be captured.
    /// </summary>
    /// <returns>true.</returns>
    /// <remarks>Inline in 0x0045b450.</remarks>
    bool writeStructureRow(StructureRecord& structures, long missionId, const EditorObject& object,
                           int32_t objectClass);
    /// <summary>
    /// Marks the building <paramref name="object"/> captureable in its Structure row, added if it has none. The game puts it
    /// on the side of the unit that captures it. A database error goes up.
    /// </summary>
    /// <returns>The row's StructureID.</returns>
    long makeCaptureable(DaoDatabase& database, long missionId, const EditorObject& object);
    /// <summary>
    /// Port-only (Redux HD): writes the StructureSalvage rows of the buildings that give something
    /// (<see cref="EditorObject::salvage"/>), each captureable then. A database error goes up.
    /// </summary>
    void writeSalvage(DaoDatabase& database, long missionId);
    /// <summary>
    /// Port-only (Redux HD): deletes the StructureSalvage rows of the mission's structures, before their own go. A
    /// database error goes up.
    /// </summary>
    static void deleteSalvage(DaoDatabase& database, long missionId);
    /// <summary>Adds a StructureLinks row linking <paramref name="structure"/> to the controller's row.</summary>
    /// <remarks>Inline in 0x0045b450.</remarks>
    void addStructureLink(DaoDatabase& database, const EditorObject& structure, long controllerId);
    /// <summary>
    /// Draws the tactical map picture of the map (a pixel a cell, turned 45 degrees and smoothed) and writes it as
    /// Targa files: <paramref name="tgaName"/> in <paramref name="palette"/>'s colours, then, with the mission's marks
    /// drawn on (<see cref="drawMissionMarks"/>), <paramref name="logisticName"/> in the logistics palette and
    /// <paramref name="trueColorName"/> in 24 bits. A null name isn't written.
    /// </summary>
    /// <returns>false when the picture can't be allocated.</returns>
    /// <remarks>0x00457e10.</remarks>
    bool writeTacticalImages(const uint8_t* palette, const char* tgaName, const char* trueColorName,
                             const char* logisticName);
    /// <summary>
    /// Draws the terrain (no gridlines) from <paramref name="origin"/> into <paramref name="buffer"/> and writes it as
    /// an 8-bit Targa with the editor's palette to <paramref name="fileName"/>.
    /// </summary>
    /// <returns>false when the file doesn't open.</returns>
    /// <remarks>0x0045d250.</remarks>
    bool saveImage(const CString& fileName, const POINT& origin, uint8_t* buffer, int32_t width, int32_t height,
                   int32_t zoom);
    /// <summary>
    /// Draws cell (<paramref name="cell"/>.x column, .y row)'s outline, 2 map units in from its edges, on
    /// <paramref name="dc"/> with its pen; nothing when a corner's terrain height is outside 0-128.
    /// </summary>
    /// <remarks>0x00455050.</remarks>
    void drawCellOutline(HDC dc, const POINT& cell, const POINT& origin, int32_t zoom);
    /// <summary>
    /// Draws the marks over the map on <paramref name="dc"/> (the view from <paramref name="origin"/>): the tools'
    /// <see cref="marks"/>, the <see cref="selectedVertices"/>, a green (side 2) or red box around each object and
    /// mover on a side and a yellow one around each selected one, the objectives' targets, and with
    /// <paramref name="links"/> a dashed line from each control structure to each structure it controls.
    /// </summary>
    /// <returns>Whether every mark and vertex drew.</returns>
    /// <remarks>0x00452320.</remarks>
    bool drawMarks(const POINT& origin, HDC dc, int32_t width, int32_t height, int32_t zoom, bool links);
    /// <summary>
    /// Marks each of the <see cref="selectedVertices"/> in view with a yellow square, and with
    /// <see cref="showVertexHeights"/> writes its elevation beside it.
    /// </summary>
    /// <returns>false when a vertex lies outside the map.</returns>
    /// <remarks>0x00452750; the original also takes the zoom level and doesn't use it.</remarks>
    bool drawVertexMarks(const POINT& origin, HDC dc, int32_t width, int32_t height);
    /// <summary>
    /// Draws the corners of <paramref name="object"/>'s box in <paramref name="color"/>: its frame's bounds,
    /// <paramref name="margin"/> out, with arms <paramref name="size"/> long (all scaled to zoom level
    /// <paramref name="zoom"/>).
    /// </summary>
    /// <returns>true.</returns>
    /// <remarks>0x00455380.</remarks>
    bool drawObjectBox(const POINT& origin, HDC dc, const EditorObject& object, int32_t zoom, COLORREF color,
                       int32_t size, int32_t margin);
    /// <summary>
    /// Port-only (Redux HD): the corners of a box round cell (<paramref name="col"/>, <paramref name="row"/>)'s tile, as
    /// <see cref="drawObjectBox"/>'s, for a wall or bridge.
    /// </summary>
    void drawTileBox(const POINT& origin, HDC dc, int32_t col, int32_t row, int32_t zoom, COLORREF color, int32_t size,
                     int32_t margin);
    /// <summary>
    /// Port-only (Redux HD): an arrow in <paramref name="color"/> for each of the four units of the drop zone
    /// <paramref name="zone"/>, where it stands and the way it faces.
    /// </summary>
    void drawZoneUnits(const POINT& origin, HDC dc, const EditorObject& zone, COLORREF color);
    /// <summary>Port-only (Redux HD): the view positions of <see cref="drawObjectBox"/>'s box.</summary>
    RECT objectBox(const EditorObject& object, int32_t zoom, int32_t margin);
    /// <summary>Port-only (Redux HD): the view positions of <see cref="drawTileBox"/>'s box.</summary>
    RECT tileBox(int32_t col, int32_t row, int32_t zoom, int32_t margin);
    /// <summary>
    /// Marks <paramref name="object"/> as selected: a yellow box, and a tick in the middle of its left and right
    /// sides.
    /// </summary>
    /// <returns>true.</returns>
    /// <remarks>0x00455670.</remarks>
    bool drawSelectionBox(const POINT& origin, HDC dc, const EditorObject& object, int32_t zoom);
    /// <summary>
    /// Adds <paramref name="marker"/> at view position (<paramref name="x"/>, <paramref name="y"/>) to
    /// <see cref="marks"/>, unless it is there already.
    /// </summary>
    /// <returns>Whether it was added.</returns>
    /// <remarks>0x00452180.</remarks>
    bool addMark(MapMarker* marker, int32_t x, int32_t y);
    /// <summary>
    /// Removes the marks at view position (<paramref name="x"/>, <paramref name="y"/>), or every mark of
    /// <paramref name="marker"/> when either is <see cref="MARK_ANYWHERE"/>.
    /// </summary>
    /// <returns>Whether any was removed.</returns>
    /// <remarks>0x00452220. The markers aren't deleted.</remarks>
    bool removeMark(MapMarker* marker, int32_t x, int32_t y);
    /// <summary>Deletes every mark's marker and empties <see cref="marks"/>.</summary>
    /// <returns>true.</returns>
    /// <remarks>0x0045d1e0.</remarks>
    bool clearMarks();

    /// <summary>
    /// Places <paramref name="object"/>: marks its cell and footprint in the cell grid and adds it to its list (drop
    /// zones apart, the rest sorted by row and column).
    /// </summary>
    /// <returns>false, placing nothing, when its cell is taken or a mech or vehicle stands one cell down-right.</returns>
    /// <param name="reading">Port-only: the objects are being read from the map's file, so their list is in order.</param>
    bool addObject(EditorObject* object, bool reading = false);
    /// <summary>
    /// Places <paramref name="mover"/> as <see cref="addObject"/> places an object, in <see cref="movers"/> (sorted by
    /// row and column).
    /// </summary>
    /// <returns>false, placing nothing, when its cell is taken or a mech or vehicle stands one cell down-right.</returns>
    /// <remarks>0x0045c7a0.</remarks>
    bool addMover(MoverObject* mover);
    /// <summary>
    /// Port-only (Redux HD): puts <paramref name="mover"/> on its cell or, where the map doesn't take it (a second wave's
    /// unit starts where one of the first stands), on the nearest that does. false, placing nothing, if none is near.
    /// </summary>
    bool addMoverNear(MoverObject& mover);
    /// <summary>
    /// Port-only (Redux HD): how far (<paramref name="x"/>, <paramref name="y"/>), in the game's units, is from the middle of
    /// <paramref name="mover"/>'s cell, and <paramref name="rotation"/> from the way it faces; none for a place off the map
    /// or past what a mission keeps.
    /// </summary>
    MCUnitShift shiftOf(const MoverObject& mover, int32_t x, int32_t y, int32_t rotation) const;

    /// <summary>
    /// The object on cell (<paramref name="col"/>, <paramref name="row"/>), or a mech or vehicle on the cell one down
    /// and right of it.
    /// </summary>
    /// <returns>Null when there is none or the cell is off the grid.</returns>
    /// <remarks>0x00404a40.</remarks>
    EditorObject* objectAt(int32_t col, int32_t row);
    /// <summary>The cell grid's entry for (<paramref name="col"/>, <paramref name="row"/>), null off the grid.</summary>
    EditorObject* objectAtCell(int32_t col, int32_t row) const;
    /// <summary>The mech or vehicle <see cref="objectAt"/> finds, null for another object.</summary>
    /// <remarks>0x0045cfe0.</remarks>
    EditorObject* moverAt(int32_t col, int32_t row);
    /// <summary>
    /// Port-only (Redux HD): the cell of the place that is <paramref name="shift"/> from the middle of cell
    /// <paramref name="at"/>, where a unit of the two starts; it may be off the map.
    /// </summary>
    MCMapCell cellFrom(const MCMapCell& at, const MCUnitShift& shift) const;
    /// <summary>
    /// Port-only (Redux HD): the unit of side <paramref name="side"/> that is number <paramref name="role"/> of its group
    /// <paramref name="forceGroup"/>, as the last save numbered them; null for none.
    /// </summary>
    const MoverObject* moverNumbered(int32_t side, int32_t forceGroup, int32_t role) const;
    /// <summary>
    /// The map block and the vertex (tile) in it of <paramref name="object"/>'s cell, the way the database numbers
    /// structures; those the map's file has it by, while it has its place there (<see cref="filePlaceOf"/>).
    /// </summary>
    /// <remarks>0x0045c080.</remarks>
    void blockVertex(const EditorObject& object, int32_t* block, int32_t* vertex) const;
    /// <summary>The map block and the vertex in it of tile (<paramref name="tileCol"/>, <paramref name="tileRow"/>).</summary>
    void tileBlockVertex(int32_t tileCol, int32_t tileRow, int32_t* block, int32_t* vertex) const;
    /// <summary>
    /// Port-only (Redux HD): the kind (OverlayKind) of the wall or bridge standing on cell (<paramref name="col"/>,
    /// <paramref name="row"/>)'s tile, which a unit can be sent to destroy; OVERLAY_NONE without one.
    /// </summary>
    int32_t wallAtCell(int32_t col, int32_t row);
    /// <summary>
    /// Port-only (Redux HD): the kind (OverlayKind) of the wall or bridge <paramref name="overlay"/> is, damaged or not;
    /// OVERLAY_NONE for another overlay.
    /// </summary>
    static int32_t wallKind(const MapOverlay& overlay);
    /// <summary><see cref="wallKind"/>, <c>OVERLAY_NONE</c> also for one that is damaged already.</summary>
    static int32_t standingWallKind(const MapOverlay& overlay);
    /// <summary>
    /// Port-only (Redux HD): the number in play (its part id, MCStructurePartId) of the wall or bridge on cell
    /// (<paramref name="col"/>, <paramref name="row"/>)'s tile: after the tile's placed objects.
    /// </summary>
    int32_t wallPartId(int32_t col, int32_t row) const;
    /// <summary>
    /// <see cref="blockVertex"/> of <paramref name="object"/>, and its place among the placed objects on that vertex.
    /// </summary>
    /// <remarks>0x0045c4d0.</remarks>
    void structureIndex(const EditorObject& object, int32_t* block, int32_t* vertex, int32_t* number) const;
    /// <summary>
    /// Port-only (Redux HD): the number in play (its part id, MCStructurePartId) of <paramref name="object"/>, a building.
    /// </summary>
    int32_t objectPartId(const EditorObject& object) const;
    /// <summary>
    /// Port-only (Redux HD): the numbers in play of the repair bays that mend a unit of <paramref name="moverClass"/>
    /// (OBJECT_CLASS_MECH or OBJECT_CLASS_VEHICLE), whoever's they are.
    /// </summary>
    std::vector<int32_t> repairBaysFor(int32_t moverClass) const;
    /// <summary>The <paramref name="number"/>th placed object on vertex <paramref name="vertex"/> of block <paramref name="block"/>.</summary>
    /// <returns>Null when there is none.</returns>
    /// <remarks>0x0045c660.</remarks>
    EditorObject* structureAt(long block, long vertex, long number) const;
    /// <summary>
    /// Port-only (Redux HD): the building a finished mission's scripts mean by number <paramref name="partId"/>, by its place
    /// in the map's file (<see cref="numbersInFile"/>). Right until the map is changed after it's read or saved.
    /// </summary>
    /// <returns>Null when there is none, or the editor can't place it (<see cref="keptObjects"/>).</returns>
    EditorObject* structureInFile(int32_t partId) const;
    /// <summary>The same by the number the 1998 editor gave it, where that is another (FileNumbers::cellOfOld).</summary>
    EditorObject* structureOfOldNumber(int32_t partId) const;
    /// <summary>The map position (y up) of cell (<paramref name="col"/>, <paramref name="row"/>)'s centre.</summary>
    /// <remarks>0x0045b140, in x87 extended precision as the original computes it.</remarks>
    void cellToWorld(int32_t col, int32_t row, int32_t* x, int32_t* y) const;
    /// <summary>The cell under map position (<paramref name="x"/>, <paramref name="y"/>) (y up).</summary>
    /// <remarks>0x0045b1d0.</remarks>
    void worldToCell(int32_t x, int32_t y, int32_t* col, int32_t* row) const;

    /// <summary>
    /// The tile under view position (<paramref name="viewX"/>, <paramref name="viewY"/>): of the nearest vertex's four
    /// tiles, the one the view offset from the vertex points into.
    /// </summary>
    /// <returns>Whether the tile is on the map.</returns>
    /// <remarks>0x004533d0.</remarks>
    bool viewToTile(int32_t viewX, int32_t viewY, int32_t* col, int32_t* row);
    /// <summary>
    /// The cell under view position (<paramref name="viewX"/>, <paramref name="viewY"/>): the map position there
    /// (<see cref="viewToMap"/>) divided by a third of <c>tileWorldWidth</c>, truncated.
    /// </summary>
    /// <returns>Whether the cell is on the cell grid.</returns>
    /// <remarks>0x004034a0, a free function of the tools; the place and move tools compute it inline.</remarks>
    bool viewToCell(int32_t viewX, int32_t viewY, int32_t* col, int32_t* row);
    /// <summary>
    /// Whether nothing but an area's flag stands on <paramref name="object"/>'s cell (always for a cell off the grid), or
    /// no other flag for a flag. Another object's edge may cover it: the tools see to their own outlines.
    /// </summary>
    bool canPlace(const EditorObject& object);
    /// <summary>
    /// Port-only (Redux HD): places <paramref name="object"/> on its cell and footprint, but in no list: the caller puts it
    /// in its own (<see cref="addToLists"/>), once for a whole group.
    /// </summary>
    /// <returns>false, placing nothing, when its cell is taken.</returns>
    bool takeCells(EditorObject& object);
    /// <summary>
    /// Port-only (Redux HD): puts <paramref name="group"/>, on their cells already, in their lists, which take them, each
    /// where <see cref="placeAnyObject"/> would one after the other; or, with <paramref name="places"/>, each at its place
    /// there, in each list's order.
    /// </summary>
    void addToLists(const std::vector<EditorObject*>& group, const std::vector<size_t>& places = {});
    /// <summary>
    /// Port-only (Redux HD): takes <paramref name="group"/>, objects of the map, off it and deletes them, asking nothing and
    /// leaving what refers to them: <see cref="removeAnyObject"/> goes through every object of the map for each.
    /// </summary>
    void removeObjects(const std::vector<EditorObject*>& group);
    /// <summary>Port-only (Redux HD): the list the map keeps <paramref name="object"/> in.</summary>
    std::list<EditorObject*>& listOf(const EditorObject& object);
    /// <summary>
    /// Port-only (Redux HD): the map's object of <paramref name="object"/>'s type on its cell, or null; not one that only
    /// covers the cell.
    /// </summary>
    EditorObject* findLike(const EditorObject& object);
    /// <summary>Whether cell (<paramref name="col"/>, <paramref name="row"/>) lies on the cell grid.</summary>
    bool isCellInGrid(int32_t col, int32_t row) const;
    /// <summary>
    /// Port-only (Redux HD): whether cell (<paramref name="col"/>, <paramref name="row"/>) is far enough inside the grid
    /// for an object to stand on, 4 cells.
    /// </summary>
    bool isClearOfEdge(int32_t col, int32_t row) const;
    /// <summary>
    /// Whether <paramref name="object"/> may be added: its cell at least 4 cells inside the grid and free, a drop zone
    /// within the mission's count (and with 6 allowed, at most 3 per side), a turret within the mission's count.
    /// </summary>
    /// <remarks>0x00453690. The rows are bounded by the column count, as the maps are square.</remarks>
    bool isPlaceable(const EditorObject& object);
    /// <summary>
    /// The elevation of vertex (<paramref name="col"/>, <paramref name="row"/>): the last corner of the tile up-left of
    /// it, or on the top and left edges the corner of the tile there.
    /// </summary>
    /// <returns>The elevation; 0x7fffffff off the map.</returns>
    /// <remarks>0x00453160.</remarks>
    int32_t vertexElevation(int32_t col, int32_t row) const;
    /// <summary>
    /// Adds vertex (<paramref name="col"/>, <paramref name="row"/>) to <see cref="selectedVertices"/>, or when it is
    /// there already removes it unless <paramref name="keep"/>.
    /// </summary>
    /// <remarks>0x00453040.</remarks>
    void setVertexSelected(int32_t col, int32_t row, bool keep);
    /// <summary>Unselects everything: the vertices, the objects, movers and drop zones, and the tiles.</summary>
    /// <remarks>0x0045d3d0.</remarks>
    void deselectAll();
    /// <summary>
    /// Port-only (Redux HD): what is selected, and selects just that again, while the map still has all of it.
    /// </summary>
    MapSelection selection();
    void select(const MapSelection& chosen);
    /// <summary>
    /// Port-only (Redux HD): selects the tiles <paramref name="chosen"/> with their vertices, after
    /// <see cref="deselectAll"/>.
    /// </summary>
    void selectTiles(const std::vector<POINT>& chosen);
    /// <summary>Takes every tile's hover highlight off.</summary>
    /// <remarks>0x0045d490.</remarks>
    void clearHighlight();
    /// <summary>
    /// The object (not a mover) whose cell or footprint covers cell (<paramref name="col"/>, <paramref name="row"/>):
    /// the one that stands on it, else the first such of <see cref="objects"/>, then of <see cref="dropZones"/>.
    /// </summary>
    /// <returns>Null when the cell is off the grid or empty.</returns>
    /// <remarks>0x00404990.</remarks>
    EditorObject* objectCoveringCell(int32_t col, int32_t row);
    /// <summary>
    /// Port-only (Redux HD): the flag of an area centred on cell (<paramref name="col"/>, <paramref name="row"/>), also when
    /// another object stands there; null when there is none.
    /// </summary>
    EditorObject* areaFlagAt(int32_t col, int32_t row) const;
    /// <summary>
    /// Port-only (Redux HD): puts the flag of an area centred on cell (<paramref name="col"/>, <paramref name="row"/>) there;
    /// another's on the cell does for both.
    /// </summary>
    void addAreaFlag(int32_t col, int32_t row);
    /// <summary>Asks whether <paramref name="objective"/>, which refers to <paramref name="object"/>, may go with it.</summary>
    bool askToDeleteObjective(const EditorObject& object, const Objective& objective);
    /// <summary>
    /// Asks whether <paramref name="unit"/>, whose orders aim at <paramref name="object"/>, may get new ones.
    /// </summary>
    bool askToResetOrders(const EditorObject& object, const EditorObject& unit);
    /// <summary>
    /// Port-only (Redux HD): asks about everything that refers to <paramref name="group"/>, objects on this map to be taken
    /// off together, before any of them goes. The group's own units aren't asked about.
    /// </summary>
    /// <returns>What refers to them; nothing after a No. The map is as it was.</returns>
    std::optional<LostReferences> askToTakeOff(const std::vector<EditorObject*>& group);
    /// <summary>Port-only (Redux HD): every objective that refers to <paramref name="object"/>, and every other unit's orders.</summary>
    LostReferences referencesTo(const EditorObject& object);
    /// <summary>
    /// Port-only (Redux HD): has <paramref name="ask"/> ask about each of <paramref name="lost"/>, which goes when
    /// <paramref name="unit"/> changes sides.
    /// </summary>
    /// <returns>Whether each answer is Yes; none is asked after a No.</returns>
    static bool askToChangeSide(const EditorObject& unit, const LostReferences& lost,
                                const std::function<bool(const CString&)>& ask);
    /// <summary>Port-only (Redux HD): the same in message boxes over the view, about all that refers to the unit.</summary>
    /// <returns>What refers to it; nothing after a No. The map is as it was.</returns>
    std::optional<LostReferences> askToChangeSide(const EditorObject& unit);
    /// <summary>
    /// Removes the object like <paramref name="object"/> (same cell and id) from the map and deletes it. With
    /// <paramref name="checkReferences"/>, objectives that refer to it are deleted and units whose orders do get new
    /// orders, each after the user agrees (otherwise nothing is removed), and its control links are undone.
    /// </summary>
    /// <returns>Whether it was found and removed.</returns>
    /// <remarks>0x00453a10.</remarks>
    bool removeObject(const EditorObject& object, bool checkReferences);
    /// <summary>Removes the mover like <paramref name="mover"/> as <see cref="removeObject"/> removes an object.</summary>
    /// <remarks>0x0045ca20.</remarks>
    bool removeMover(const EditorObject& mover, bool checkReferences);
    /// <summary><see cref="removeMover"/> for a mech or vehicle, else <see cref="removeObject"/>.</summary>
    /// <remarks>0x0045c760.</remarks>
    bool removeAnyObject(const EditorObject& object, bool checkReferences);
    /// <summary>The links of <paramref name="controller"/> (<see cref="ControlLink::isFor"/>), or null.</summary>
    /// <remarks>0x0045b2b0.</remarks>
    ControlLink* controlLinkFor(const EditorObject& controller);
    /// <summary>
    /// Port-only (Redux HD): whether <paramref name="object"/> is a plant that stands still with something linked to it, a
    /// power station then (<see cref="ObjectLibrary::isIdlePlant"/>).
    /// </summary>
    bool isPlantInUse(const EditorObject& object);
    /// <summary>The links <paramref name="object"/> is the controller of or linked in, or null.</summary>
    /// <remarks>0x0045b2f0.</remarks>
    ControlLink* controlLinkWith(const EditorObject& object);
    /// <summary>The first objective that refers to <paramref name="object"/>, or null.</summary>
    /// <remarks>0x0045d080.</remarks>
    Objective* objectiveFor(const EditorObject& object);
    /// <summary>Adds <paramref name="objective"/> to the end of <see cref="objectives"/>, which takes it, unless it is there.</summary>
    /// <returns>Whether it was added.</returns>
    /// <remarks>0x00458c60.</remarks>
    bool addObjective(Objective* objective);
    /// <summary>
    /// Takes <paramref name="objective"/> out of <see cref="objectives"/>, has it let go of what it put on the map and
    /// deletes it.
    /// </summary>
    /// <returns>false when it isn't one of the map's.</returns>
    /// <remarks>0x00458ce0.</remarks>
    bool removeObjective(Objective* objective);
    /// <summary>
    /// Port-only (Redux HD): <see cref="removeObjective"/>, with the events' numbers for those after it kept right
    /// (<see cref="renumberObjectives"/>).
    /// </summary>
    void loseObjective(Objective& objective);
    /// <summary>Adds <paramref name="link"/> to <see cref="controlLinks"/>, which takes it, unless an equal one is there.</summary>
    /// <returns>Whether it was added; the caller keeps it otherwise.</returns>
    /// <remarks>0x0045b340.</remarks>
    bool addControlLink(ControlLink* link);
    /// <summary>Removes and deletes the first of <see cref="controlLinks"/> equal to <paramref name="link"/>.</summary>
    /// <returns>Whether one was removed.</returns>
    /// <remarks>0x0045b3d0.</remarks>
    bool removeControlLink(const ControlLink& link);
    /// <summary><see cref="addMover"/> for a mech or vehicle, else <see cref="addObject"/>.</summary>
    /// <remarks>0x0045c730.</remarks>
    bool placeAnyObject(EditorObject* object);
    /// <summary>
    /// Moves <paramref name="object"/> to cell (<paramref name="col"/>, <paramref name="row"/>): the objectives' and
    /// orders' references to it follow, a control structure's links follow it, and its cells in the grid move.
    /// </summary>
    /// <returns>true.</returns>
    /// <remarks>0x00454330. The lists aren't sorted again.</remarks>
    bool moveObject(EditorObject& object, int32_t col, int32_t row);

    /// <summary>
    /// Reads the mission <paramref name="missionId"/>'s units (<see cref="loadAssignments"/>), objectives and structure
    /// links from <paramref name="database"/>, replacing the objectives.
    /// </summary>
    /// <returns>Whether all of it read.</returns>
    /// <remarks>0x00459680.</remarks>
    bool loadMissionData(DaoDatabase& database, long missionId);
    /// <summary>
    /// Places the mission's units from MissionAssignments (a mech or a vehicle each, with its pilot), then gives each
    /// its orders from the mission's warrior FIT; port-only (Redux HD): from its last Quick Save's (QuickOrdersPath), when
    /// no full save came after.
    /// </summary>
    /// <returns>true.</returns>
    /// <remarks>0x0045a330.</remarks>
    bool loadAssignments(DaoDatabase& database, long missionId);
    /// <summary>
    /// Gives each of the mission's structures (MissionStructures) its side, and links the control structures to the
    /// structures they control (StructureAssociates).
    /// </summary>
    /// <returns>Whether every linked structure was found.</returns>
    /// <remarks>0x0045c110.</remarks>
    bool loadStructureLinks(DaoDatabase& database, long missionId);
    /// <summary>
    /// Port-only: takes from each power station's set what a control in the set has: the mission has rows for those too.
    /// </summary>
    void dropFedTwice();
    /// <summary>Places the mission's drop zones (PlayerEntryPoints): the first three of side 2, the rest of side 1.</summary>
    /// <returns>true.</returns>
    /// <remarks>0x0045ae60.</remarks>
    bool loadDropZones(DaoDatabase& database, long missionId);

    /// <summary>
    /// Reads the tiles from a .elv file positioned at its first block: each block's 20 x 20 tiles give their corner
    /// elevations, terrain tile (whose textures and corner heights the tile library knows) and overlay.
    /// </summary>
    /// <returns>true.</returns>
    bool readElevations(CArchive& archive);
    /// <summary>
    /// Reads <paramref name="count"/> objects from a .obj file positioned at its first packet, places each at the cell
    /// under its view position and adds it (<see cref="addObject"/>); those of no known type, and those on a cell
    /// another stands on, are kept as they are (<see cref="keptObjects"/>).
    /// </summary>
    /// <param name="blocksPerRow">Terrain blocks per side of the map.</param>
    /// <returns>false when an object's type isn't known; otherwise what the original leaves in its result (true here).</returns>
    bool readObjects(int32_t count, int32_t blocksPerRow, CArchive& archive);

    /// <summary>
    /// Tiles across. The map's vertices, one per tile of the .elv file, are one more: the game's map is
    /// <c>maxRow + 1</c> tiles wide.
    /// </summary>
    int32_t maxRow;
    /// <summary>Tiles down (the game's map is <c>maxCol + 1</c> tiles high).</summary>
    int32_t maxCol;
    /// <summary>
    /// The multiplayer mission's description (Mission &gt; Description), kept in its save's third packet; constructed
    /// empty.
    /// </summary>
    CString description;
    /// <summary>The tiles, <see cref="maxRow"/> per row.</summary>
    std::vector<EditorTile> tiles;
    /// <summary>
    /// The tiles <see cref="drawTerrain"/> drew last: tile <c>i = row * MAP_VISIBLE_ROW + column</c> is bit
    /// <c>i &amp; 7</c> of word <c>i &gt;&gt; 3</c> (+0x14).
    /// </summary>
    std::vector<uint32_t> visibleTiles = std::vector<uint32_t>(MAP_VISIBLE_WORDS);
    /// <summary>
    /// The object on each cell (<see cref="maxRow"/> * 3 cells per row): every cell of an object's footprint and its
    /// own cell point to it.
    /// </summary>
    std::vector<EditorObject*> cellGrid;
    /// <summary>Port-only (Redux HD): a vertex's view position, and the map position it was worked out from.</summary>
    struct VertexView
    {
        int32_t x = 0;
        int32_t y = 0;
        POINT place = {-1, -1};
        int32_t height = 0;
    };

    /// <summary>An object that covers a cell: its library group and type, and the cell it stands on itself.</summary>
    struct Cover
    {
        uint32_t group = 0;
        uint32_t type = 0;
        int32_t cellCol = 0;
        int32_t cellRow = 0;

        bool operator==(const Cover&) const = default;
    };

    /// <summary>
    /// Port-only (Redux HD): an object of the map's file the editor can't place: its type isn't known (TedIds.csv
    /// and the rows ObjectLibrary adds), or another stands on its cell, which holds one in the editor and any number in
    /// the game.
    /// </summary>
    struct KeptObject
    {
        /// <summary>Its record in the file: FIT id, offset from its vertex in the view, block, vertex and flags.</summary>
        int16_t fitId = 0;
        int16_t offsetX = 0;
        int16_t offsetY = 0;
        int32_t block = 0;
        int32_t vertex = 0;
        uint8_t flags = 0;
        /// <summary>Its id in the object library, or none for a type the editor doesn't know.</summary>
        std::optional<uint32_t> id;
        /// <summary>The cell it stands on.</summary>
        int32_t cellCol = 0;
        int32_t cellRow = 0;
        /// <summary>The object the editor had there once the map was read, if any (<see cref="coverAt"/>).</summary>
        std::optional<Cover> over;
        /// <summary>The file has it before the object on its own cell.</summary>
        bool first = false;
    };

    /// <summary>
    /// Whether <paramref name="kept"/> is still on the map: it goes with what the editor shows on its cell, when that is
    /// removed, moved or replaced, or another object is placed there. Units and drop zones don't count.
    /// </summary>
    bool isStillThere(const KeptObject& kept) const;
    /// <summary>The object that stands on a cell (one of <see cref="objects"/>), or null.</summary>
    EditorObject* objectStandingAt(int32_t col, int32_t row) const;
    /// <summary>The object of <see cref="objects"/> that covers a cell: the one that stands on it before another's edge.</summary>
    std::optional<Cover> coverAt(int32_t col, int32_t row) const;
    /// <summary>Whether the file has <paramref name="kept"/> before <paramref name="object"/> of its block.</summary>
    static bool isBefore(const KeptObject& kept, const EditorObject& object);
    /// <summary>
    /// How many of the numbers in play of vertex <paramref name="vertex"/> of block <paramref name="block"/> the
    /// <see cref="keptObjects"/> take: those the file has before <paramref name="object"/>, or all of them for null.
    /// </summary>
    int32_t keptNumbers(int32_t block, int32_t vertex, const EditorObject* object) const;
    /// <summary>
    /// The objects of the map's file the editor can't place, in the file's order (by block, then cell row and column):
    /// written back as they were.
    /// </summary>
    std::vector<KeptObject> keptObjects;

    /// <summary>
    /// Port-only (Redux HD): where a single-player map's file has an object, which the editor shows in the middle of a cell:
    /// its block, its vertex there and how far it is from that in the view. 1998's campaigns have objects anywhere, some of
    /// them by the vertex of a tile beside their own, and a save put each in the middle of its cell.
    /// </summary>
    struct FilePlace
    {
        int32_t block = 0;
        int32_t vertex = 0;
        int16_t offsetX = 0;
        int16_t offsetY = 0;
        /// <summary>The ground's heights there when it was read (<see cref="heightsBy"/>).</summary>
        std::array<int32_t, 5> heights{};
    };

    /// <summary>The heights of the corners of the tile that a cell is on, and of the vertex (a tile's) in a block.</summary>
    std::array<int32_t, 5> heightsBy(int32_t cellCol, int32_t cellRow, int32_t block, int32_t vertex) const;
    /// <summary>The cell of an object, and its group and type in the object library.</summary>
    using PlacedObject = std::tuple<int32_t, int32_t, int32_t, int32_t>;
    static PlacedObject placedObject(const EditorObject& object);
    /// <summary>
    /// The place of <paramref name="object"/> in the file; none for one that has moved, or that the ground has changed under.
    /// </summary>
    std::optional<FilePlace> filePlaceOf(const EditorObject& object) const;
    std::map<PlacedObject, FilePlace> filePlaces;
    /// <summary>
    /// Port-only (Redux HD): the numbers the objects have in the map's file, as it was last read or written.
    /// </summary>
    FileNumbers numbersInFile;
    /// <summary>
    /// Port-only (Redux HD): where the map's own file lets units move otherwise than the editor makes it; empty for a map
    /// the editor made (MapDocument::keepMovement).
    /// </summary>
    KeptMovement keptMovement;
    /// <summary>
    /// Port-only (Redux HD): how many units of the mission aren't on the map, their types not in the library (EB-169). A save
    /// of the mission leaves them out.
    /// </summary>
    int32_t unlistedUnits = 0;
    /// <summary>
    /// Port-only (Redux HD): the units read whose orders are in the mission's own script (mission/MCOrdersScript.h), which
    /// only the mission's text tells of: their orders are the editor's first choice until then.
    /// </summary>
    int32_t unreadOrders = 0;
    /// <summary>
    /// Port-only (Redux HD): every vertex's view position (column by column, <see cref="maxCol"/> + 1 a column), as
    /// <see cref="updateVertexViews"/> last found them: the drawing reads them, where it projected every vertex of the map
    /// again, and <see cref="findNearestVertex"/> while <see cref="holdsVertexViews"/>.
    /// </summary>
    std::vector<VertexView> vertexViews;
    /// <summary>
    /// Port-only: <see cref="vertexViews"/> are right as they are, while <see cref="readObjects"/> places the objects: it
    /// holds the map and its tile sizes still.
    /// </summary>
    bool holdsVertexViews = false;
    /// <summary>
    /// Port-only (Redux HD): works out the view positions of the vertices whose map positions changed since the last time.
    /// </summary>
    void updateVertexViews();
    /// <summary>
    /// Port-only (Redux HD): the view positions the outline of cell (<paramref name="cell"/>.x column, .y row) lies in,
    /// whatever its terrain's height from 0 to <paramref name="highest"/>; a little more than it needs.
    /// </summary>
    static RECT outlineReach(const POINT& cell, int32_t highest);
    /// <summary>The tools' marks, in the order added (+0x7098).</summary>
    std::list<MapMark> marks;
    /// <summary>The selected vertices (column, row), in the order selected (+0x70a4).</summary>
    std::list<POINT> selectedVertices;
    /// <summary>The placed objects but drop zones, sorted by cell row, then column (+0x70b0).</summary>
    std::list<EditorObject*> objects;
    /// <summary>The drop zones, in the order placed (+0x70c8).</summary>
    std::list<EditorObject*> dropZones;
    /// <summary>The objectives (+0x70bc); a new map has one, "Destroy All Enemies".</summary>
    std::list<Objective*> objectives;
    /// <summary>The control structures' links (+0x70d4).</summary>
    std::list<ControlLink*> controlLinks;
    /// <summary>
    /// Port-only (Redux HD): the mission's events, in order, in its text alone (MissionEvents.h): they name its buildings,
    /// units and objectives as the text does; not in the original's layout.
    /// </summary>
    std::vector<MCMissionEvent> events;
    /// <summary>
    /// Port-only (Redux HD): the drop zones of each team that a finished map came with. The problems check asks less of
    /// them than of new and changed ones (MapProblems.cpp). None for a map maker's own mission, which a save makes it.
    /// </summary>
    std::array<std::vector<MCMissionDropZone>, 2> finishedDropZones;
    /// <summary>Port-only (Redux HD): where the units that withdraw go (WaysOut.h), as a save of the mission finds it.</summary>
    std::vector<MCScriptPlace> waysOut;
    /// <summary>The placed mechs and vehicles, sorted by cell row, then column (+0x70e0).</summary>
    std::list<EditorObject*> movers;
    /// <summary>Port-only (Redux HD): the next map's <see cref="serial"/>.</summary>
    static inline uint32_t nextSerial = 0;
    /// <summary>Port-only (Redux HD): tells this map from the others opened since the editor started.</summary>
    uint32_t serial = nextSerial++;
    /// <summary>The mission's dispatch text (+0x70ec).</summary>
    MissionText missionText;
    /// <summary>The number of turrets placed.</summary>
    int32_t turretCount = 0;
    /// <summary>The global (pathfinding) map (+0x710c): empty until a save builds it.</summary>
    GlobalMap* globalMap = nullptr;
    /// <summary>The scenario (movement) map (+0x7108): empty until a save builds it.</summary>
    ScenarioMap* scenarioMap = nullptr;
    /// <summary>
    /// Tiles are selected (+0x7110): the select tools set it and clearing the selection clears it. The palette, vertex
    /// and damage tools then work on the selection at once.
    /// </summary>
    bool tilesSelected = false;
    /// <summary>
    /// Port-only: the time of day the mission is set at (Mission > Time of Day), saved in its NewMissions row; not in
    /// the original's layout.
    /// </summary>
    MissionTimeOfDay timeOfDay = MissionTimeOfDay::Day;
    /// <summary>Port-only (Redux HD): the game's music track the mission plays, in the mission's text alone.</summary>
    int32_t musicTrack = 0;
    /// <summary>
    /// Port-only: the weather the mission is set in (Mission > Weather), its MISSION_WEATHERS value, saved in its
    /// NewMissions row; not in the original's layout.
    /// </summary>
    long weather = MISSION_WEATHER_CLEAR;
    /// <summary>
    /// Port-only (Redux HD): the mission's Quick Save orders file (QuickOrdersPath), as the last <see cref="writeUnits"/>
    /// named it for <see cref="keepOrders"/>; not in the original's layout.
    /// </summary>
    CString quickOrdersPath;
    /// <summary>
    /// Port-only (Redux HD): the units in the order the last <see cref="writeUnits"/> wrote their rows, which is their
    /// pilots' numbers'; for the save alone, as an edit may delete one since. Not in the original's layout.
    /// </summary>
    std::vector<const MoverObject*> unitsAsWritten;
    /// <summary>
    /// Port-only (Redux HD): how a match's games know which orders those units are on, for the mission's script; none for
    /// a map whose units have no script of their own, or a solo mission's. Not in the original's layout.
    /// </summary>
    std::optional<MCOrdersTold> ordersTold;
    /// <summary>
    /// Port-only (Redux HD): the marks on the briefing picture <see cref="writeTacticalImages"/> last wrote
    /// (<see cref="drawMissionMarks"/>'s), for its Redux HD one to name those it lacks; not in the original's
    /// layout.
    /// </summary>
    std::vector<std::string> briefingMarks;

    /// <summary>
    /// The global map's area of the tile of cell (<paramref name="col"/>, <paramref name="row"/>): 0 without a global
    /// map, -1 for none.
    /// </summary>
    /// <remarks>0x0045d0c0.</remarks>
    int32_t areaAt(int32_t col, int32_t row) const;

protected:
    /// <summary>
    /// Port-only (Redux HD): the unit at <paramref name="piece"/> that's ordered to destroy a wall or bridge gone from the
    /// map, none of <paramref name="asked"/>; null without one.
    /// </summary>
    MoverObject* moverWithoutWall(const MCMapPiece& piece, std::span<MoverObject* const> asked);
    /// <summary>
    /// Port-only (Redux HD): asks whether <paramref name="mover"/>, a <see cref="moverWithoutWall"/>, is to be saved with
    /// its orders cleared.
    /// </summary>
    bool askOfGoneWall(const MoverObject& mover);
    /// <summary>The text of <paramref name="path"/> with a terminator after it.</summary>
    /// <remarks>
    /// Inline in the saves (0x00470a90, 0x00471990, 0x0046a0b0). EB-118 fixed: the original reads the file into a
    /// buffer of exactly its length and gives it to fprintf as the format, reading on past its end; the port ends it.
    /// Throws <see cref="DaoException"/>, naming it, when it doesn't open: the original's save stopped without a word.
    /// </remarks>
    static std::vector<char> readTemplate(const CString& path);
    /// <summary>
    /// Port: closes <paramref name="file"/>, a save's file <paramref name="path"/>, and stops the save when it isn't all
    /// written (a full disk).
    /// </summary>
    static void closeWritten(FILE* file, const CString& path);

private:
    /// <summary>Where the cell grid has cell (<paramref name="col"/>, <paramref name="row"/>), on it or not.</summary>
    int64_t cellIndex(int32_t col, int32_t row) const;
    /// <summary>Whether <paramref name="object"/> stands on the cell the grid has at <paramref name="cell"/>.</summary>
    bool isOwnCell(const EditorObject& object, size_t cell) const;
    /// <summary>
    /// Where the cell grid has cell (<paramref name="col"/>, <paramref name="row"/>) and the cells of
    /// <paramref name="id"/>'s footprint around it.
    /// </summary>
    std::vector<size_t> footprintCells(uint32_t id, int32_t col, int32_t row) const;
    /// <summary>
    /// Port-only (Redux HD): gives the empty cells around <paramref name="cells"/> (its right and bottom among them), where
    /// something was, back to what else covers them.
    /// </summary>
    void refillCells(const RECT& cells);
    /// <summary>
    /// Sets cell (<paramref name="col"/>, <paramref name="row"/>) and the cells of <paramref name="id"/>'s footprint
    /// around it to <paramref name="value"/> (null to clear them). A cell another object stands on stays that one's.
    /// </summary>
    void setFootprintCells(uint32_t id, int32_t col, int32_t row, EditorObject* value);
#ifndef MC_EDITOR_PORTABLE
    /// <summary>The view, for the questions the removals ask.</summary>
    static CView* activeView();
#endif
    /// <summary>Asks <paramref name="question"/> in a message box over the view.</summary>
    /// <returns>Whether the answer was Yes.</returns>
    static bool ask(const CString& question);
    /// <summary>Inserts <paramref name="object"/> into <paramref name="list"/> before the first object after it by row, then column.</summary>
    /// <param name="inOrder">Port-only: the list is in order (a move leaves an object where it was in it).</param>
    static void insertSorted(std::list<EditorObject*>& list, EditorObject* object, bool inOrder = false);
    /// <summary>Port-only (Redux HD): the same with each of <paramref name="group"/>, going through the list once.</summary>
    static void insertSorted(std::list<EditorObject*>& list, std::vector<EditorObject*> group);
};

/// <summary>
/// Draws the corners of <paramref name="box"/>, each two arms <paramref name="arm"/> long, <paramref name="width"/>
/// pixels wide.
/// </summary>
void drawBoxCorners(HDC dc, const RECT& box, int32_t arm, COLORREF color, int32_t width = 1);

/// <summary>A single-player mission's settings, as the Settings dialog edits them.</summary>
/// <remarks>0x20 bytes, laid out as the map's settings from +0x7114.</remarks>
struct MissionSettings
{
    /// <summary>The ArtillerySmall setting.</summary>
    long artillerySmall = 0;
    /// <summary>The ArtilleryLarge setting.</summary>
    long artilleryLarge = 0;
    /// <summary>The ArtillerySensor setting.</summary>
    long artillerySensor = 0;
    /// <summary>The ArtilleryCamera setting.</summary>
    long artilleryCamera = 0;
    /// <summary>The TimeLimit setting, in seconds.</summary>
    long timeLimit = 0;
    /// <summary>The PlayerForceLimit setting.</summary>
    long playerForceLimit = 0x3de;
    /// <summary>The player's resource points.</summary>
    long resourcePoints = 100000;
    /// <summary>Whether the player's inventory has no Uller.</summary>
    bool noUller = true;
};

/// <summary>
/// The number of the vehicle whose file is called <paramref name="file"/> (Vehicles' FITFileName), a train's car as well;
/// none when the editor has none.
/// </summary>
std::optional<int32_t> vehicleOfFile(DaoDatabase& database, std::string_view file);

/// <summary>The single-player map.</summary>
/// <remarks>0x7134 bytes, the virtual table at 0x004fe8d0; the multiplayer one is 0x716c bytes.</remarks>
class SingleMap : public EditorMap
{
public:
    /// <summary>An <see cref="EditorMap"/> with the single-player settings at their defaults.</summary>
    SingleMap(int32_t maxRow, int32_t maxCol);

    /// <summary>The mission's settings.</summary>
    /// <remarks>0x00471970.</remarks>
    MissionSettings settings() const;
    /// <summary>Replaces the mission's settings with <paramref name="settings"/>.</summary>
    /// <remarks>0x00471950.</remarks>
    void setSettings(const MissionSettings& settings);

    /// <summary>
    /// Reads mission <paramref name="name"/> onto the map: its NewMissions settings, the dispatch text, the resource
    /// points and whether the player has an Uller from its save (Data\Savegame\<paramref name="name"/>.sol), then its
    /// units, objectives, structure links and drop zones.
    /// </summary>
    /// <returns>Whether the mission is in the database.</returns>
    /// <remarks>0x00471160.</remarks>
    bool loadMission(DaoDatabase& database, const CString& name) override;
    /// <returns>200.</returns>
    /// <remarks>0x004480c0.</remarks>
    int32_t maxTurrets() override;
    /// <returns>3.</returns>
    /// <remarks>0x004480a0.</remarks>
    int32_t maxDropZones() override;
    /// <returns>1.</returns>
    /// <remarks>0x004480b0.</remarks>
    int32_t maxPlayers() override;
    /// <summary>
    /// Writes mission <paramref name="name"/>: its dispatch text (Data\Missions\name.txt), its NewMissions row (added
    /// or updated), its units', structures' and objectives' rows, its campaign file from Teditor\campaign.txt and its
    /// save.
    /// </summary>
    /// <returns>false when its rows weren't all written, which is said here.</returns>
    /// <remarks>
    /// 0x00470a90. Port-only (Redux HD): the save's kind, which a solo mission's save doesn't change. Port: throws, naming
    /// it, on a file it can't write; the original stopped without a word or went on.
    /// </remarks>
    bool saveMission(DaoDatabase& database, CString& name, MissionSave save) override;
    bool saveRows(DaoDatabase& database, const CString& name, MissionSave save) override;
    /// <summary>The orders, then the dispatch text, the campaign file and the save with its working files.</summary>
    std::vector<EditorSaveFile> missionFiles(DaoDatabase& database, const CString& name, MissionSave save) override;
    /// <summary>The units' profiles, then the starting force's and the shop.</summary>
    std::vector<OwnFile> ownFiles(const CString& name) const override;
    /// <summary>
    /// Writes the save game Data\Savegame\&lt;<paramref name="saveName"/> or <paramref name="name"/>&gt;.sol: Teditor\sol.txt
    /// filled with the save name, whether the map is on Garotte and the resource points, packed with the player's
    /// inventory (Teditor\issolo.pur without an Uller, else clansolo.pur).
    /// </summary>
    /// <remarks>0x00471990. Port: throws as <see cref="saveMission"/> does.</remarks>
    void writeSave(const CString& name, const char* saveName);
    /// <summary>
    /// Port-only (Redux HD): the files of the mission <paramref name="name"/>'s starting force and shop, the force in
    /// <paramref name="start"/>, its start file's text.
    /// </summary>
    SoloStartFiles startFilesOf(const CString& name, std::string_view start) const;
    /// <summary>Port-only (Redux HD): the shop of the mission's technology base.</summary>
    MCShopStart baseShop() const { return noUller ? MCShopStart::InnerSphere : MCShopStart::Clan; }
    /// <remarks>0x00471d40.</remarks>
    std::vector<std::string> drawMissionMarks(uint8_t* image, int32_t width, int32_t height) override;

    /// <summary>The ArtillerySmall setting (+0x7114).</summary>
    long artillerySmall = 0;
    /// <summary>The ArtilleryLarge setting.</summary>
    long artilleryLarge = 0;
    /// <summary>The ArtillerySensor setting.</summary>
    long artillerySensor = 0;
    /// <summary>The ArtilleryCamera setting.</summary>
    long artilleryCamera = 0;
    /// <summary>The TimeLimit setting.</summary>
    long timeLimit = 0;
    /// <summary>The PlayerForceLimit setting; constructed 990.</summary>
    long playerForceLimit = 0x3de;
    /// <summary>The player's resource points (the save's numPoints); constructed 100000.</summary>
    long resourcePoints = 100000;
    /// <summary>Whether the save's inventory has no Uller; constructed true.</summary>
    bool noUller = true;
    /// <summary>
    /// Port-only (Redux HD): what the player starts with and can buy, in the mission's text alone (MissionForce.h); not in
    /// the original's layout.
    /// </summary>
    MCMissionForce force;
    MCMissionShop shop;
    /// <summary>
    /// Port-only (Redux HD): the trains 1998's campaigns have, in the mission's text alone: the editor has no pictures of
    /// them, and keeps them as they are.
    /// </summary>
    std::vector<MCMissionTrainCar> trainCars;

protected:
    void writeTrains(DaoDatabase& database, long missionId) override;
};
