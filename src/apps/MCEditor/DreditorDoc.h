#pragma once

#include "DaoDatabase.h"
#include "EditorHdPictures.h"
#include "UndoList.h"
#include "network/MCMapProblems.h"

#include <expected>
#include <memory>
#include <string>
#include <vector>

class EditorMap;
class MissionRecordSet;
class ObjectCopy;
class ScenarioMap;
struct RecoveryCopy;
enum class MissionSave; // EditorMap.h

/// <summary>
/// Port-only (Redux HD): tells the map as it is from the map before or after a change, an undo or a redo, for what is
/// worked out from it.
/// </summary>
struct MapState
{
    const EditorMap* map = nullptr;
    int32_t changes = 0;
    int32_t action = -1;

    bool operator==(const MapState&) const = default;
};

/// <summary>Port-only (Redux HD): what the Problems pane shows of a map.</summary>
struct MapProblems
{
    std::vector<MCMapProblem> list;
    /// <summary>The map has something of a mission (MCHasMission); without, what a mission needs isn't listed.</summary>
    bool hasMission = false;
};

/// <summary>Frees a movement map with its tiles, which it doesn't itself.</summary>
struct MovementMapDeleter
{
    void operator()(ScenarioMap* movement) const;
};

/// <summary>The mission being edited.</summary>
class DreditorDoc : public CDocument
{
protected:
    /// <summary>
    /// Creates the object from serialization or a document template: <see cref="dataPath"/> from
    /// <see cref="EditorDataPath"/> (the original's settings, Paths\DataPath), with a trailing backslash.
    /// </summary>
    /// <remarks>0x004476b0.</remarks>
    DreditorDoc();
    DECLARE_DYNCREATE(DreditorDoc)

public:
    /// <summary>
    /// Port-only (Redux HD): the mission was closed, saved or not as the map maker chose, so its recovery copy goes.
    /// </summary>
    ~DreditorDoc() override;
    /// <summary>
    /// Starts a document: after the splash screen (at startup) or with the select tool, opens the mission database and
    /// asks for the solo or the multiplayer editor, then for a new or an existing mission, until one is made or
    /// opened or the choice is cancelled.
    /// </summary>
    /// <returns>Whether a mission was made or opened; when not, the last title and path come back.</returns>
    /// <remarks>0x00447930 (virtual table slot 28). A database that doesn't open ends it after a message.</remarks>
    BOOL OnNewDocument() override;
    /// <summary>
    /// The solo or multiplayer editor's start: at startup, asks for a new or an existing mission; a new one asks for
    /// the map's settings and makes it, an existing one goes through <see cref="openMission"/>. Shows the editor's
    /// view when done.
    /// </summary>
    /// <param name="startup">The main window doesn't exist yet: ask new or existing, and show the splash screen.</param>
    /// <returns>Whether a map was made (what the generator returned) or a mission opened.</returns>
    /// <remarks>0x00447ca0.</remarks>
    bool newOrOpen(bool multiplayer, bool startup);
    /// <summary>
    /// File > Open: asks whether to load the map with its mission data or the map only, then which mission or map, and
    /// whether to save the changes to the one open (EB-139), and opens it; asks again until one opens unless
    /// <paramref name="retry"/> is false.
    /// </summary>
    /// <returns>False when the first question is cancelled; else true.</returns>
    /// <remarks>0x00448100.</remarks>
    bool openMission(bool multiplayer, bool retry);
    /// <summary>
    /// Opens the mission named <paramref name="name"/> (<see cref="loadMissionRecord"/>), or says its file couldn't
    /// be opened.
    /// </summary>
    /// <remarks>0x0044d3d0. It begins a wait cursor it doesn't end.</remarks>
    bool loadMission(const CString& name);
    /// <summary>Tells the map maker how many of the open map's objects the editor doesn't know, if any.</summary>
    void tellOfHiddenObjects() const;
    /// <summary>
    /// Opens the mission <paramref name="missionId"/> of <paramref name="missions"/>: switches the libraries to the
    /// terrain set its map's .fit names, opens the map, names the document after it, reads the mission data onto it and
    /// shows its editor's view.
    /// </summary>
    /// <returns>Whether the mission was found and its map and data loaded; a database error says so in a message.</returns>
    /// <remarks>0x0044ca30.</remarks>
    bool loadMissionRecord(long missionId, MissionRecordSet& missions);
    /// <summary>
    /// The frame's File > Open (when no view takes the command): asks for a map and opens the mission of its name.
    /// </summary>
    /// <remarks>0x0044cea0.</remarks>
    void openMissionByMap();
    /// <summary>
    /// Covers the new map with water, forests and hills (<paramref name="water"/>, <paramref name="forest"/> and
    /// <paramref name="hill"/> percent of it) at random.
    /// </summary>
    /// <returns>True.</returns>
    /// <remarks>
    /// 0x00449290. Water (or land, above 60 percent) goes in ragged rectangles until the count of vertices selected
    /// for them reaches the coverage, the hills are single vertices raised and as many lowered, and the forest drops
    /// cover up to four tiles each. <paramref name="maxRow"/> and <paramref name="maxCol"/> are unused: the map's own
    /// sizes count.
    /// </remarks>
    bool generateMap(int32_t maxRow, int32_t maxCol, int32_t water, int32_t forest, int32_t hill);

    /// <summary>
    /// Opens the map <paramref name="path"/> (with or without its extension): loads the tile and object libraries
    /// for the terrain set its .fit names when that changed, then replaces <see cref="map"/> with one read from its
    /// .elv and .obj files, which leaves the document without a path (EB-139).
    /// </summary>
    /// <param name="multiplayer">Make the multiplayer map rather than the single-player one.</param>
    /// <returns>
    /// What reading the tiles returned; false when <c>CDocument::OnOpenDocument</c> fails or a file doesn't open.
    /// </returns>
    /// <remarks>0x004486f0, called by the Open dialog flow and when a mission is opened.</remarks>
    bool openMap(const char* path, bool multiplayer);
    /// <summary>
    /// Opens <see cref="systemConfig"/> if it isn't open, finds the game's files through its paths, and loads the
    /// tile library and the object library (each only when its terrain set changed), the palette, the fade and
    /// translucency tables (<see cref="loadPalette"/>) and Teditor\Template.txt (<see cref="templateText"/>).
    /// </summary>
    /// <returns>
    /// False when System.cfg doesn't open (after a message), a file isn't found, or the palette doesn't load; the
    /// libraries' own results are ignored.
    /// </returns>
    /// <remarks>0x00449960.</remarks>
    bool loadLibraries();
    /// <summary>
    /// Finds <paramref name="fileName"/> in the folder System.cfg names for <paramref name="key"/> (relative to
    /// <see cref="dataPath"/> unless it has a drive). With <paramref name="searchCD"/>, a file missing there is looked
    /// for in the folder of "CD" + <paramref name="key"/> on the CD-ROM, asking for the disc until it is in.
    /// </summary>
    /// <param name="path">Gets the file's full path, also when it wasn't found.</param>
    /// <returns>
    /// Whether the file exists; false also when the key is missing (after a message) or the disc request is cancelled.
    /// </returns>
    /// <remarks>0x00449f50.</remarks>
    bool findDataFile(CFile& config, const char* key, const CString& fileName, CString& path, bool searchCD);
    /// <summary>
    /// Reads the quoted value after the word <paramref name="key"/> (any case) in the FIT text of
    /// <paramref name="config"/>: the rest of its line, from the second quote from the end, quotes removed.
    /// </summary>
    /// <returns>False, after a message, when the key isn't before "FITend".</returns>
    /// <remarks>0x0044a2f0.</remarks>
    bool readConfigPath(CFile& config, const char* key, CString& value);
    /// <summary>
    /// Loads the fade table and the palette (hb.pal; g-prefixed names for GTiles) from the PalettePath folder or
    /// misc.fst, fills the translucency table, sets up <c>editorPalette</c> and adds Teditor\logistic.pal.
    /// </summary>
    /// <returns>False when the palette isn't found, misc.fst doesn't open (after a message) or AlphaPal.ini fails.</returns>
    /// <remarks>0x0044aac0. Empties findNearestColor's cache first.</remarks>
    bool loadPalette(CFile& config);

    /// <summary>The actions done on the map, to undo and redo (+0x50; <c>undoList</c> points to it).</summary>
    UndoList undoActions{this};
    /// <summary>
    /// Port-only (Redux HD): what Cut or Copy took last, for Paste, in this map or another opened in the same run; null
    /// before the first.
    /// </summary>
    std::shared_ptr<const ObjectCopy> copiedObjects;
    /// <summary>The map being edited, or null.</summary>
    EditorMap* map = nullptr;
    /// <summary>Teditor\Template.txt as read (not zero-terminated), or null before the first load.</summary>
    char* templateText = nullptr;
    /// <summary>The size of <see cref="templateText"/>'s buffer (the port's, for EB-042).</summary>
    UINT templateCapacity = 0;
    /// <summary>The game folder (<see cref="EditorDataPath"/>), ending with a backslash.</summary>
    CString dataPath;
    /// <summary>
    /// Port-only (Redux HD): the game's object types (Object2.pak, as <see cref="loadLibraries"/> found it), which the
    /// save's Redux HD pictures place the map's objects by (EditorHdPictures.h).
    /// </summary>
    CString objectTypesPath;
    /// <summary>The working files' path without extension, set by <see cref="workingPath"/> (+0x74).</summary>
    CString workingName;

    /// <summary>
    /// The path of the working files the cell display writes: the document's path without its
    /// extension and "~1" added; with no path, the current folder's data\terrain\Working (making data\terrain).
    /// </summary>
    /// <remarks>0x0044a880.</remarks>
    CString workingPath();
    /// <summary>
    /// Port-only (Redux HD): whether every file a save of kind <paramref name="save"/> to <paramref name="path"/> writes
    /// can be written (with <paramref name="withMission"/> the mission's too), so a save stops before its first, not
    /// halfway through them; one that can't is named in a message box. Their missing folders are made.
    /// </summary>
    bool canWriteSave(const CString& path, bool withMission, MissionSave save);
    /// <summary>
    /// Saves the map to <paramref name="path"/> (any 3-letter extension dropped), making its folder: the terrain
    /// (.elv), the objects (.obj) and the terrain's settings from Template.txt (.fit); with
    /// <paramref name="withMission"/> the mission's data as well, for a save of kind <paramref name="save"/>. A file
    /// that doesn't open, or settings that can't be written, is named in a message box.
    /// </summary>
    /// <returns>Whether it was saved.</returns>
    /// <remarks>
    /// 0x0044c4a0. Port-only (Redux HD): the save's kind. EB-138 fixed: the original marks the document unmodified here,
    /// after Save Map Only and the cell display's working files too, so the mission's changes were lost without asking.
    /// </remarks>
    bool saveMap(const CString& path, bool withMission, MissionSave save);
    /// <summary>
    /// Port-only (Redux HD): builds the map's scenario map from the terrain file <paramref name="elvName"/>, just written,
    /// and the global map from it, or keeps those it has when nothing the units move by has changed: the global map is
    /// slow to build.
    /// </summary>
    void updatePathMaps(const CString& elvName);
    /// <summary>
    /// Saves the map to the working files and builds its scenario and global (pathfinding) maps from them, writing
    /// them (.dat and .gmm) beside.
    /// </summary>
    /// <remarks>0x0044b180.</remarks>
    void buildPathMaps();
    /// <summary>
    /// Port-only (Redux HD): writes the map's own files beside <paramref name="base"/> (its path without an extension),
    /// making its folder: <see cref="saveMap"/>'s, without the mission.
    /// </summary>
    /// <returns>Whether they were all written; one that wasn't is said.</returns>
    bool writeMap(const CString& base);
    /// <summary>
    /// Port-only (Redux HD): writes the mission <paramref name="name"/>'s rows into <paramref name="rows"/> and its files,
    /// for a save of kind <paramref name="save"/>.
    /// </summary>
    /// <returns>Whether they were all written.</returns>
    bool writeMission(DaoDatabase& rows, CString& name, MissionSave save);
    /// <summary>
    /// Port-only (Redux HD): the map as it is now, as its HD tactical map is drawn from it: what a save would write,
    /// kept in memory; what went wrong otherwise.
    /// </summary>
    std::expected<MCMapPictures::MCMapData, std::string> mapNow();
    /// <summary>Port-only (Redux HD): the state the map is in; another after every change to the mission.</summary>
    MapState mapState() const;
    /// <summary>
    /// Port-only (Redux HD): the movement map (the .dat a save writes) of the map as it is now, made once for each
    /// <see cref="mapState"/>; null when it can't be made. It is the document's: use it before the next change.
    /// </summary>
    const ScenarioMap* movementNow();
    /// <summary>
    /// Port-only (Redux HD): the map's problems as it is now, as the Problems pane shows them (network/MCMapProblems.h).
    /// </summary>
    MapProblems findProblems();
    /// <summary>Port-only (Redux HD): the editor's tile table (Teditor\Tiles.csv).</summary>
    CString tileTablePath() const;
    /// <summary>
    /// Port-only (Redux HD): whether the mission has changes neither saved nor in the last recovery copy.
    /// </summary>
    bool changedSinceRecoveryCopy() const;
    /// <summary>
    /// Port-only (Redux HD): keeps a copy of the mission to open after a crash (MissionRecovery.h), in place of the
    /// original's autosave (0x0044aa60), which nothing started and which wrote the terrain alone.
    /// </summary>
    /// <returns>Whether it was kept; nothing is said of one that wasn't.</returns>
    bool keepRecoveryCopy();
    /// <summary>
    /// Port-only (Redux HD): at the start, asks whether to open the copy of a mission the editor closed on before it was
    /// saved, and opens it; where it doesn't open, the one before it.
    /// </summary>
    /// <returns>Whether one was opened.</returns>
    bool offerRecoveryCopy();
    /// <summary>Port-only (Redux HD): counts the changes too, for <see cref="changedSinceRecoveryCopy"/>.</summary>
    void SetModifiedFlag(BOOL bModified = TRUE) override;
    /// <summary>
    /// The full save: makes Data\Missions and its WARRIORS folder, checks its files can be written
    /// (<see cref="canWriteSave"/>), saves the map (<see cref="saveMap"/>), then writes beside it the buildings (.bdg),
    /// the scenario and global maps rebuilt (.dat, .gmm), the tiles to preload (.pre) and the tactical map pictures
    /// (.tga, .log.tga). With <paramref name="withMission"/>, warns of units placed where they can't move and writes the
    /// mission's .fit and ABL scripts (FitAbl) into Data\Missions.
    /// </summary>
    /// <returns>Whether all of it was written; then the status bar says so.</returns>
    /// <remarks>
    /// 0x0044b560. EB-138 fixed: the undo list is emptied, and the document marked unmodified, once all of it is written,
    /// the mission with it (the original does so first, and without the mission too).
    /// </remarks>
    bool saveAll(const CString& path, bool withMission);
    /// <summary>
    /// Says of each mech and vehicle whose cell the scenario map doesn't let move that it will not be able to move.
    /// </summary>
    /// <remarks>Part of 0x0044b560 (0x0044bb4d-0x0044bc63).</remarks>
    void warnStuckMovers();
    /// <summary>
    /// Port-only (Redux HD): has the map's own Redux HD briefing map and minimap drawn beside its 1998 pictures, from the
    /// files the save has just written beside <paramref name="base"/> (<see cref="OwnPictures"/>). The save doesn't wait
    /// for them.
    /// </summary>
    void drawHdPictures(const CString& base);
    /// <summary>Port-only (Redux HD): writes the saved maps' pictures drawn by now.</summary>
    void writeHdPictures();
    /// <summary>
    /// Port-only (Redux HD): waits for the saved maps' pictures, for what takes them from the disk, saying so in the status
    /// bar.
    /// </summary>
    void finishHdPictures();
    /// <summary>
    /// Port-only (Redux HD): the editor closes: the saved maps' pictures are written first, and what went wrong told.
    /// </summary>
    void OnCloseDocument() override;
    /// <summary>
    /// Port-only (Redux HD): warns of what kept a saved map's pictures from being drawn, and of the marks they leave out.
    /// </summary>
    void tellHdPictures();
    /// <summary>
    /// Names the document <paramref name="path"/> (MFC's SetPathName), putting it on File's recent maps when its file
    /// is there.
    /// </summary>
    /// <remarks>
    /// Port: the 1998 editor named a map before its first save wrote it (SetPathName(path, TRUE)); MFC's recent files
    /// list now takes only a file that exists (on Windows 7 and later CRecentFileList::Add makes a shell item of it and
    /// throws CInvalidArgException, "Encountered an improper argument.", when it can't), so a new map's save stopped
    /// before writing anything. A save names it once written (EB-140).
    /// </remarks>
    void nameDocument(const CString& path);
    /// <summary>
    /// Saves the map and its mission under <paramref name="lpszPathName"/>, which becomes the document's path once saved.
    /// </summary>
    /// <remarks>0x00448670 (virtual table slot 30).</remarks>
    BOOL OnSaveDocument(LPCTSTR lpszPathName) override;
    /// <summary>
    /// MFC's DoSave with the editor's <see cref="SaveDialog"/> in place of the file dialog: without
    /// <paramref name="lpszPathName"/>, asks for the name; then saves, deleting a new file that failed to save (never
    /// one that was there before, EB-140).
    /// </summary>
    /// <remarks>0x0044d6b0 (virtual table slot 38).</remarks>
    BOOL DoSave(LPCTSTR lpszPathName, BOOL bReplace = TRUE) override;
    /// <summary>
    /// File > Save: checks the mission (EditorMap::checkMission), then saves it under the document's path or, for a
    /// map not yet saved, the name <see cref="SaveDialog"/> asks for.
    /// </summary>
    /// <returns>Port-only: whether it was saved (Mission > Preview in Redux HD opens it only then).</returns>
    /// <remarks>The body of OnFileSave (ON_COMMAND(ID_FILE_SAVE)).</remarks>
    bool saveChecked();
    /// <summary>The game's System.cfg, opened by the first <see cref="loadLibraries"/> and kept open.</summary>
    CFile systemConfig;
    /// <summary>
    /// The mission database, Teditor\FitAbl.mdb under <see cref="dataPath"/> (FitAbl.db beside it in the port), opened
    /// when the first mission is chosen and kept open.
    /// </summary>
    DaoDatabase database;

private:
    /// <summary>The map is about to be replaced: the tactical map and the views' open dialog boxes let go of it.</summary>
    void letGoOfMap();
    /// <summary>Opens <paramref name="copy"/>, its changes not saved yet.</summary>
    /// <returns>Whether it opened; the caller says so when it didn't.</returns>
    bool openRecoveryCopy(const RecoveryCopy& copy);

    /// <summary>What a save asks and refuses of the mission (EditorMap::checkMission).</summary>
    /// <returns>Whether the save goes on.</returns>
    bool checkMission(const CString& name);

    /// <summary>Draws the saved maps' own HD pictures.</summary>
    OwnPictures _ownPictures;
    /// <summary>What the status bar said of the last save, said again once its pictures are drawn.</summary>
    CString _savedText;
    /// <summary>The changes since the editor started, for <see cref="mapState"/>.</summary>
    int32_t _edits = 0;
    /// <summary>The last movement map made (<see cref="movementNow"/>), and the state it is of.</summary>
    std::unique_ptr<ScenarioMap, MovementMapDeleter> _movement;
    MapState _movementState;
    /// <summary>The changes since the mission was opened or saved, and those the last recovery copy has.</summary>
    int32_t _changes = 0;
    int32_t _changesInCopy = 0;
    /// <summary>The undo list's current action when that copy was kept: an undo or redo is a change too.</summary>
    int32_t _actionInCopy = -1;
    /// <summary>This mission has a recovery copy, which goes when the mission closes.</summary>
    bool _copyKept = false;

protected:
    /// <summary>Handles ON_COMMAND(ID_QUICK_SAVE).</summary>
    afx_msg void OnQuickSave();

    /// <summary>Handles ON_COMMAND(ID_FILE_SAVE).</summary>
    afx_msg void OnFileSave();

    /// <summary>Handles ON_COMMAND(ID_FILE_SAVE_AS).</summary>
    afx_msg void OnFileSaveAs();

    /// <summary>Handles ON_COMMAND(ID_FILE_SAVE_MAP_ONLY).</summary>
    afx_msg void OnFileSaveMapOnly();

    DECLARE_MESSAGE_MAP()
};
