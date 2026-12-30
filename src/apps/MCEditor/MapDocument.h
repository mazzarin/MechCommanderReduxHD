#pragma once

#include "DaoDatabase.h"
#include "EditorFiles.h"
#include "MapState.h"
#include "MissionTextFile.h"
#include "SaveBackup.h"
#include "ScriptMistake.h"
#include "UndoList.h"
#include "network/MCMapProblems.h"

#include <array>
#include <cstdint>
#include <expected>
#include <memory>
#include <optional>
#include <string>
#include <vector>

struct RecoveryCopy;
class EditorMap;
class MissionRecordSet;
class ObjectCopy;
class ScenarioMap;
enum class MissionSave; // EditorMap.h
struct MCMissionReading;
class MoverObject;
class UnitBrain;

namespace MCMapPictures
{
    struct MCMapData; // terrain/MCMapPictures.h
}

/// <summary>Port-only (Redux HD): a map there is to open.</summary>
struct MapListing
{
    /// <summary>Its files' name, in lower case.</summary>
    CString name;
    /// <summary>
    /// What the game calls its mission, "Starbase", and that mission's room file, "starbase", when the mission is read from
    /// the game's files (FinishedMaps.h); empty for another. A campaign's ground has the name of its mission alone, and an
    /// added map whose ground is called something else, as 1998's .dpk does, has its own name for its room file's.
    /// </summary>
    std::string title;
    std::string room;
    /// <summary>Whether it's loose in Data\Terrain, as a map maker's are, not in the game's archives.</summary>
    bool own = false;
    /// <summary>Whether it's in a package of the game's Maps folder: one the player added, which stays as it is too.</summary>
    bool added = false;
    /// <summary>Whether its mission is a match's; none when there is no mission to open with it.</summary>
    std::optional<bool> match;

    /// <summary>How many tiles its side has: 120, 180 or 240.</summary>
    int32_t tiles = 0;
    /// <summary>The game calls another of its maps the same.</summary>
    bool sharesTitle = false;

    /// <summary>
    /// The name to show it by: its files', as its map maker chose it, or what the game calls it, with its room file's where
    /// another is called that. One on another's ground has its mission's name before the ground's, which 1998's editor made
    /// a long number.
    /// </summary>
    std::string shown() const
    {
        if (own || title.empty())
        {
            return isOnAnothers() ? room + " (" + name.GetString() + ")" : name.GetString();
        }

        return sharesTitle ? title + " (" + (room.empty() ? std::string(name.GetString()) : room) + ")" : title;
    }

    /// <summary>Whether its mission is on the ground of another map, whose files the ground's are.</summary>
    bool isOnAnothers() const { return !room.empty() && name.CompareNoCase(room.c_str()) != 0; }

    /// <summary>
    /// Whether to open its mission as a match's: its own kind, as a match map and a solo mission may have one name. A map
    /// maker's own says it in its text, and else opens as <paramref name="isAsked"/>.
    /// </summary>
    bool opensAsMatch(bool isAsked) const { return own && room.empty() ? isAsked : match.value_or(isAsked); }

    /// <summary>The game's own stay, those added to it, and a ground that has another mission.</summary>
    bool mayBeDeleted() const { return own && !isOnAnothers(); }
};

/// <summary>Port-only (Redux HD): what the Problems pane shows of a map.</summary>
struct MapProblems
{
    std::vector<MCMapProblem> list;
    /// <summary>
    /// The map has something of a mission (MCHasMission), or its mission's text; without, what a mission needs isn't listed.
    /// </summary>
    bool hasMission = false;
};

/// <summary>Frees a movement map with its tiles, which it doesn't itself.</summary>
struct MovementMapDeleter
{
    void operator()(ScenarioMap* movement) const;
};

/// <summary>What a new map is made of, as the New Map dialog box asks for it.</summary>
struct NewMapSettings
{
    /// <summary>0 for the smallest, each step a few terrain blocks more a side.</summary>
    int32_t size = 0;
    /// <summary>The ground's texture (<c>defaultTexture</c>).</summary>
    uint8_t texture = 0;
    /// <summary>How much of it water, forest and hills cover, in percent.</summary>
    int32_t water = 0;
    int32_t forest = 0;
    int32_t hill = 0;
};

/// <summary>
/// Port-only (Redux HD): the part of the document that needs no window: a map or a mission opened, made, checked and
/// saved. The editor's document (<see cref="DreditorDoc"/>) is one, with its dialog boxes, its views, the wait cursor, the
/// status bar and the HD pictures; without MFC (mc_editor) it does on its own. One at a time: the libraries, the palette
/// and the undo list are the program's.
/// </summary>
/// <remarks>The messages go through <c>showMessageBox</c> and AfxMessageBox.</remarks>
class MapDocument : public CDocument
{
public:
    /// <summary>
    /// An empty document of the game folder (<see cref="EditorDataPath"/>; the original's settings, Paths\DataPath).
    /// </summary>
    MapDocument();
    ~MapDocument() override;
    MapDocument(const MapDocument&) = delete;
    MapDocument& operator=(const MapDocument&) = delete;

    /// <summary>
    /// Goes to the game folder, opens the mission database if it isn't open, and its missions; says so in a message box when
    /// it doesn't open. To be called first: the libraries a map is made or opened with read the database.
    /// </summary>
    /// <returns>The missions, to be closed, or null.</returns>
    /// <remarks>Part of 0x00447930 (OnNewDocument).</remarks>
    std::unique_ptr<MissionRecordSet> openMissions();
    /// <summary>
    /// Makes a new map in place of <see cref="map"/>: a match map when <paramref name="multiplayer"/>, else a solo
    /// mission's. The document is to be empty (OnNewDocument): this leaves its path and undo list as they are.
    /// </summary>
    /// <returns>What <see cref="generateMap"/> returned; none, with no map, when the libraries don't load.</returns>
    /// <remarks>Part of 0x00447ca0 (<see cref="DreditorDoc::newOrOpen"/>).</remarks>
    std::optional<bool> makeMap(bool multiplayer, const NewMapSettings& settings);
    /// <summary>
    /// Port-only (Redux HD): the maps there are to open, the map maker's own first, each list in the order of names.
    /// </summary>
    std::vector<MapListing> listMaps();
    /// <summary>
    /// Opens the map <paramref name="name"/> with its mission and shows its editor's view: the mission its text says
    /// (MissionTextFile.h), or else the one the database keeps; without either the map alone, a match's when
    /// <paramref name="match"/>. A map of the game's own takes no name, so a save asks for one. What can't be opened is
    /// said in a message.
    /// </summary>
    /// <returns>Whether the map and what there is of a mission were opened.</returns>
    /// <remarks>
    /// 0x0044d3d0 and 0x0044ca30, which opened a mission from the database alone. A text with mistakes is left where it
    /// is, <see cref="missionText"/> keeping them. Port-only (Redux HD): a match map with neither has the mission its own
    /// files have (MissionReadBack.h), the one of room file <paramref name="room"/> where the ground has several.
    /// </remarks>
    bool openMission(const CString& name, bool match, const std::string& room = {});
    /// <summary>
    /// Whether what it opens is only looked at, not saved: that needn't wait for a program that writes the map.
    /// </summary>
    bool isOnlyRead = false;
    /// <summary>
    /// Opens the map <paramref name="name"/> without its mission, for a match when <paramref name="match"/>, and shows its
    /// editor's view. It has no name yet: a save asks for one.
    /// </summary>
    bool openMapAlone(const CString& name, bool match);
    /// <summary>Port-only (Redux HD): the name of the open map and its mission, its file's; empty without one.</summary>
    CString missionName() const;
    /// <summary>
    /// Port-only (Redux HD): whether another program wrote the open map's files or its mission's text since the editor
    /// last read or wrote them, and they're as they were when this was last asked and the map's turn is free: it has finished
    /// with them.
    /// </summary>
    bool changedOnDisk();
    /// <summary>
    /// Port-only (Redux HD): takes what another program wrote (<see cref="changedOnDisk"/>): opens the map again, or,
    /// when the text has mistakes, keeps the map as it is with them listed.
    /// </summary>
    /// <returns>Whether the map was opened again.</returns>
    bool takeFromDisk();
    /// <summary>
    /// Port-only (Redux HD): keeps the map as it is over what another program wrote, which the next save replaces.
    /// </summary>
    void keepOverDisk();
    /// <summary>
    /// Port-only (Redux HD): keeps the map, a copy of it whose file was <paramref name="copied"/>, over what was on the
    /// disk then. What another program wrote since is a change still to be asked about: the copy hasn't it.
    /// </summary>
    void keepOverDiskAsOf(const FileStamp& copied);
    /// <summary>
    /// Tells the map maker how many of the open map's objects, and of its mission's units, the editor doesn't know, if any,
    /// and what a save of a mission read from the game's files changes.
    /// </summary>
    void tellOfHiddenObjects();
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
    /// <remarks>
    /// 0x004486f0, called by the Open dialog flow and when a mission is opened. Port-only (Redux HD): from the game's
    /// archives when it isn't loose.
    /// </remarks>
    virtual bool openMap(const char* path, bool multiplayer);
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
    /// <summary>Reads Teditor\Template.txt into <see cref="templateText"/>.</summary>
    void loadTemplate();
    /// <summary>
    /// Finds <paramref name="fileName"/> in the folder System.cfg names for <paramref name="key"/> (relative to
    /// <see cref="dataPath"/> unless it has a drive). With <paramref name="searchCD"/>, a file missing there is looked
    /// for in the folder of "CD" + <paramref name="key"/>.
    /// </summary>
    /// <param name="path">Gets the file's full path, also when it isn't there; stays when the key is missing.</param>
    /// <returns>Whether the file is there; a missing key is said.</returns>
    /// <remarks>0x00449f50.</remarks>
    bool findDataFile(CFile& config, const char* key, const CString& fileName, CString& path, bool searchCD);
    /// <summary>
    /// Reads the quoted value after the word <paramref name="key"/> (any case) in the FIT text of
    /// <paramref name="config"/>: the rest of its line, from the second quote from the end, quotes removed.
    /// </summary>
    /// <returns>False, after a message, when the key isn't before "FITend".</returns>
    /// <remarks>0x0044a2f0.</remarks>
    bool readConfigPath(CFile& config, const char* key, CString& value, bool saysMissing = true);
    /// <summary>
    /// Loads the fade table and the palette (hb.pal; g-prefixed names for GTiles) from the PalettePath folder or
    /// misc.fst, fills the translucency table, sets up <c>editorPalette</c> and adds Teditor\logistic.pal.
    /// </summary>
    /// <returns>False when the palette isn't found, misc.fst doesn't open (after a message) or AlphaPal.ini fails.</returns>
    /// <remarks>0x0044aac0. Empties findNearestColor's cache first.</remarks>
    bool loadPalette(CFile& config);

    /// <summary>
    /// The path of the working files the cell display writes: the document's path without its
    /// extension and "~working" added; with no path, the current folder's data\terrain\Working~working (making
    /// data\terrain).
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
    /// Port-only (Redux HD): a save of kind <paramref name="save"/> to <paramref name="path"/>, with
    /// <paramref name="withMission"/> the mission's too, whole or not at all: one that stops part way, or is cut short,
    /// leaves the files, the database's rows and the open mission as they were (SaveBackup.h).
    /// </summary>
    /// <returns>Whether all of it was written; what couldn't be is said.</returns>
    bool saveWhole(const CString& path, bool withMission, MissionSave save);
    /// <summary>
    /// Port-only (Redux HD): the files a save of kind <paramref name="save"/> to <paramref name="path"/> writes, with
    /// <paramref name="withMission"/> the mission's too, and those of the one it takes the place of that go with it, but for
    /// the database and Redux HD's own pictures.
    /// </summary>
    virtual std::vector<EditorSaveFile> filesOfSave(const CString& path, bool withMission, MissionSave save);
    /// <summary>
    /// Saves the map to <paramref name="path"/> (any 3-letter extension dropped), making its folder: the terrain
    /// (.elv), the objects (.obj) and the terrain's settings from Template.txt (.fit); with
    /// <paramref name="withMission"/> the mission's data as well, for a save of kind <paramref name="save"/>. A file
    /// that doesn't open, or settings that can't be written, is named in a message box. It asks nothing, and one that stops
    /// part way leaves what it wrote (<see cref="saveWhole"/>).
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
    /// <returns>Whether they were made; without them, which is said, the map keeps those it has.</returns>
    bool updatePathMaps(const CString& elvName);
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
    bool writeMap(const CString& base, MissionSave save);
    /// <summary>Port-only (Redux HD): writes the movement map as it is now (<see cref="movementNow"/>).</summary>
    /// <returns>Whether it was written; one that wasn't is said.</returns>
    bool writeMovement(const CString& datName);
    /// <summary>
    /// Port-only (Redux HD): writes the mission <paramref name="name"/>'s rows into <paramref name="rows"/> and its files,
    /// for a save of kind <paramref name="save"/>, whose transaction the rows are in.
    /// </summary>
    /// <returns>Whether they were all written.</returns>
    bool writeMission(DaoDatabase& rows, CString& name, MissionSave save);
    /// <summary>
    /// Port-only (Redux HD): where the map's units that withdraw go, for its mission's script. Without a movement map none
    /// are known.
    /// </summary>
    void findWaysOut();
    /// <summary>Port-only (Redux HD): writes the text of the mission <paramref name="name"/>.</summary>
    /// <returns>Whether it was written; one that wasn't is said.</returns>
    bool saveText(const CString& name);
    /// <summary>
    /// Port-only (Redux HD): writes <paramref name="text"/> as the mission <paramref name="name"/>'s, for the save being
    /// made.
    /// </summary>
    /// <returns>Whether it was written; one that wasn't is said.</returns>
    bool writeText(const CString& name, const std::string& text);
    /// <summary>
    /// Port-only (Redux HD): the open mission's text, over the one it had, whose layout and comments stay. The first text
    /// of one read from a finished map's files begins with what is changed of it, in comments.
    /// </summary>
    std::string writtenText() const;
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
    /// <summary>Port-only (Redux HD): the state <see cref="findProblems"/> works from; another when it may find others.</summary>
    ProblemsState problemsState() const;
    /// <summary>
    /// Port-only (Redux HD): the mistake in the map maker's own scripts that would stop the game as it loads the mission as
    /// it is now, a sentence; none without one. For a mission that a save would write.
    /// </summary>
    std::optional<std::string> scriptMistake();
    /// <summary>
    /// Port-only (Redux HD): takes from the open map's own movement map (<paramref name="name"/>, a path without an
    /// extension) what the editor would make otherwise (KeptMovement), if the file is of its ground
    /// <paramref name="elvName"/>, as its settings <paramref name="fit"/> tell.
    /// </summary>
    void keepMovement(const CString& name, const CString& elvName, std::string_view fit);
    /// <summary>Port-only (Redux HD): the editor's tile table (Teditor\Tiles.csv).</summary>
    CString tileTablePath() const;
    /// <summary>
    /// Port-only (Redux HD): the map as it is now, as its HD tactical map is drawn from it: what a save would write,
    /// kept in memory; what went wrong otherwise.
    /// </summary>
    std::expected<MCMapPictures::MCMapData, std::string> mapNow();
    /// <summary>
    /// The full save: makes Data\Missions and its Warriors folder, checks its files can be written
    /// (<see cref="canWriteSave"/>), saves the map (<see cref="saveMap"/>), then writes beside it the buildings (.bdg),
    /// the scenario and global maps rebuilt (.dat, .gmm), the tiles to preload (.pre) and the tactical map pictures
    /// (.tga, .log.tga). With <paramref name="withMission"/>, warns of units placed where they can't move and writes the
    /// mission's .fit and ABL scripts (FitAbl) into Data\Missions. Port: it warns once all of it is written.
    /// </summary>
    /// <returns>Whether all of it was written; then the status bar says so.</returns>
    /// <remarks>
    /// 0x0044b560. EB-138 fixed: the undo list is emptied, and the document marked unmodified, once all of it is written,
    /// the mission with it (the original does so first, and without the mission too).
    /// </remarks>
    virtual bool saveAll(const CString& path, bool withMission);
    /// <summary>
    /// Asks the map maker what to save the map as, a name no other's (SaveName.h): its path, or none when they give up.
    /// </summary>
    using AskPath = std::function<std::optional<CString>()>;
    /// <summary>
    /// File > Save: checks the mission, then saves it all under the name it has, or the one <paramref name="ask"/> gives
    /// when it has none, or is to be saved <paramref name="asNew"/>.
    /// </summary>
    /// <returns>Whether it's saved.</returns>
    bool saveChecked(const AskPath& ask, bool asNew = false);
    /// <summary>File > Save Map Only: the ground and buildings, and a message when they can't be.</summary>
    bool saveMapOnly(const AskPath& ask);
    /// <summary>Saves it all as <paramref name="path"/>, which it's then named.</summary>
    bool saveUnder(const CString& path);
    /// <summary>
    /// Says which units can't move from where they start, in one message, by the cells the status bar shows.
    /// </summary>
    /// <remarks>
    /// Part of 0x0044b560 (0x0044bb4d-0x0044bc63), which says each in a message of its own, by the game's units.
    /// </remarks>
    void warnStuckMovers();
    /// <summary>
    /// Names the document <paramref name="path"/> (MFC's SetPathName): the map just opened, or saved there (EB-140).
    /// </summary>
    virtual void nameDocument(const CString& path);
    /// <summary>Counts the change, for <see cref="mapState"/> and <see cref="changedSinceRecoveryCopy"/>.</summary>
    void SetModifiedFlag(BOOL bModified = TRUE) override;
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
    /// Port-only (Redux HD): leaves the copies for the next start as the document goes: the window failed, and nothing
    /// asked about the changes.
    /// </summary>
    void leaveRecoveryCopies() { _copyKept = false; }
    /// <summary>
    /// Port-only (Redux HD): at the start, asks whether to open the copy of a mission the editor closed on before it was
    /// saved, and opens it; where it doesn't open, the one before it.
    /// </summary>
    /// <returns>Whether one was opened.</returns>
    bool offerRecoveryCopy();

    /// <summary>The actions done on the map, to undo and redo (+0x50; <c>undoList</c> points to it).</summary>
    UndoList undoActions{this};
    /// <summary>The map being edited, or null. It goes with the document.</summary>
    EditorMap* map = nullptr;
    /// <summary>
    /// Port-only (Redux HD): what Cut or Copy took last, for Paste, in this map or another opened in the same run; null
    /// before the first.
    /// </summary>
    std::shared_ptr<const ObjectCopy> copiedObjects;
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
    /// <summary>The game's System.cfg, opened by the first <see cref="loadLibraries"/> and kept open.</summary>
    CFile systemConfig;
    /// <summary>
    /// The mission database, Teditor\FitAbl.mdb under <see cref="dataPath"/> (FitAbl.db beside it in the port), opened
    /// when the first mission is chosen and kept open.
    /// </summary>
    DaoDatabase database;
    /// <summary>Port-only (Redux HD): the open mission's text, as last read or written.</summary>
    OpenMissionText missionText;
    /// <summary>
    /// Port-only (Redux HD): what a save changes of the open mission when it was read from a finished map's files
    /// (MissionReadBack::Notes), as Problems lists it; none for another mission, and once it's saved.
    /// </summary>
    std::optional<std::vector<std::string>> readBackNotes;
    /// <summary>Port-only (Redux HD): and whether it loses something its script does (MissionReadBack::IsScriptLost).</summary>
    bool isScriptLost = false;
    /// <summary>
    /// Port-only (Redux HD): whether the map's file of objects ended too soon as it was opened: a save would leave out what
    /// is lost for good.
    /// </summary>
    bool areObjectsLost = false;
    /// <summary>
    /// Port-only (Redux HD): whether the last save that failed left the files as they were; one it couldn't put back is
    /// said.
    /// </summary>
    bool isPutBack = true;

    /// <summary>
    /// Port-only (Redux HD): the map maker's own script (OwnScript.h) of the open mission, for a save under another name:
    /// its file as it is now, or for a map without files of its own, as an added one, what it was as the map opened, until
    /// a save writes it, whatever has the file's name by then. None without one; the path of one that is there and can't
    /// be read.
    /// </summary>
    std::expected<std::optional<std::vector<uint8_t>>, CString> ownScript() const;

protected:
    /// <summary>
    /// Port-only (Redux HD): puts the mission <paramref name="reading"/> says onto the open map, or keeps what's wrong
    /// with it in <see cref="missionText"/>.
    /// </summary>
    /// <returns>Whether it was put.</returns>
    bool putText(const MCMissionReading& reading);
    /// <summary>
    /// Port-only (Redux HD): whether a save as <paramref name="name"/> may replace the mission's text: asks when it has
    /// mistakes and the map isn't what it says, or when it has no map yet.
    /// </summary>
    bool mayReplaceText(const CString& name);
    /// <summary>
    /// Port-only (Redux HD): whether a save may replace the open map's ground and buildings, and its mission's text with
    /// <paramref name="withMission"/>: asks, naming them all, when another program changed any.
    /// </summary>
    bool mayReplaceFiles(bool withMission);
    /// <summary>
    /// Port-only (Redux HD): whether a save as <paramref name="name"/> writes no briefing over another mission's
    /// (MissionKind.h); one it would is said.
    /// </summary>
    bool mayTakeBriefings(const CString& name);
    /// <summary>
    /// Port-only (Redux HD): whether a save as <paramref name="name"/>, another name than the map has, may go on with the
    /// map maker's own script (OwnScript.h) there: asks before the map's own replaces another, and before one of the map
    /// saved over runs in this mission.
    /// </summary>
    bool mayTakeOwnScript(const CString& name);
    /// <summary>
    /// Port-only (Redux HD): whether a full save as <paramref name="name"/> writes its units' orders over no script that
    /// somebody wrote (EditorMap::mayWriteOrdersScript); one it would is said.
    /// </summary>
    bool mayWriteOrdersScript(const CString& name);
    /// <summary>
    /// Whether a save as <paramref name="name"/> may write what starts the mission: not over another map maker's, which is
    /// said. The mission open may have been opened by it.
    /// </summary>
    bool mayTakeLaunch(const CString& name);
    /// <summary>Port-only (Redux HD): notes the open map's files as they are on the disk now.</summary>
    void noteFiles();
    /// <summary>
    /// What a save asks and refuses of the mission (EditorMap::checkMission). The orders the map maker lets it clear are
    /// kept until the save's other questions are answered (<see cref="saveWhole"/>).
    /// </summary>
    /// <returns>Whether the save goes on.</returns>
    bool checkMission(const CString& name);
    /// <summary>Port-only (Redux HD): the save that asked to clear orders isn't made: they stay, and the next asks.</summary>
    void forgetOrdersToClear();
    /// <summary>The map is about to be replaced: what shows it, or was made from it, lets go of it.</summary>
    virtual void letGoOfMap();
    /// <summary>The mission open was replaced or saved: a copy kept of the one before is out of date.</summary>
    virtual void forgetRecoveryCopies();
    /// <summary>A mission was opened, a match map's when <paramref name="multiplayer"/>: its editor's view shows.</summary>
    virtual void showEditor(bool multiplayer);
    /// <summary>The files of the map <paramref name="base"/> (its path without an extension) were written by a full save.</summary>
    virtual void drawHdPictures(const CString& base);
    /// <summary>Port-only (Redux HD): writes a save's files, for <see cref="saveWhole"/>.</summary>
    virtual bool writeSave(const CString& path, bool withMission, MissionSave save);

    /// <summary>The changes since the editor started, for <see cref="mapState"/>.</summary>
    int32_t _edits = 0;
    /// <summary>The last movement map made (<see cref="movementNow"/>), and the state it is of.</summary>
    std::unique_ptr<ScenarioMap, MovementMapDeleter> _movement;
    MapState _movementState;
    /// <summary>Port-only (Redux HD): what <see cref="scriptMistake"/> last found, and of what; none before it looked.</summary>
    ScriptLook _scriptLook;
    std::optional<ProblemsState> _scriptsLookedAt;

private:
    /// <summary>Opens <paramref name="copy"/>, its changes not saved yet.</summary>
    /// <returns>Whether it opened; the caller says so when it didn't.</returns>
    bool openRecoveryCopy(const RecoveryCopy& copy);

    /// <summary>The changes since the mission was opened or saved, and those the last recovery copy has.</summary>
    int32_t _changes = 0;
    int32_t _changesInCopy = 0;
    /// <summary>The undo list's current action when that copy was kept: an undo or redo is a change too.</summary>
    int32_t _actionInCopy = -1;
    /// <summary>This mission has a recovery copy, which goes when the mission closes, saved or not as was chosen.</summary>
    bool _copyKept = false;

    /// <summary>
    /// A single-player map's movement map and the routes over it as its files had them (.dat and .gmm); none for one
    /// without. A save makes the routes again, and its own are not 1998's (EB-208), so the units of a mission would go
    /// other ways: while the movement map stays the same, so do the routes.
    /// </summary>
    struct OpenedRoutes
    {
        std::vector<uint8_t> Movement;
        std::vector<uint8_t> Routes;
    };

    std::optional<OpenedRoutes> _routesAsOpened;
    /// <summary>The name of what started the finished mission that is open; empty for none.</summary>
    CString _openedBy;

    /// <summary>
    /// Takes the routes that the single-player map <paramref name="name"/>, whose settings are <paramref name="fit"/>, has
    /// beside its movement map, but for those of another movement map.
    /// </summary>
    void takeRoutes(const CString& name, std::string_view fit);
    /// <summary>Whether the map has the routes it opened with, and still its movement map too.</summary>
    bool isMovementAsOpened();
    /// <summary>
    /// Whether a Quick Save as <paramref name="base"/> writes those routes: there are none yet, and the next full save
    /// would make others.
    /// </summary>
    bool takesRoutesAlong(const CString& base);
    bool writeRoutes(const CString& gmmName, const std::vector<uint8_t>& routes);

    /// <summary>The <see cref="ownScript"/> of a map without files of its own, until a save writes it.</summary>
    std::optional<std::vector<uint8_t>> _scriptAsOpened;

    /// <summary>
    /// Port-only (Redux HD): what a save to <paramref name="path"/> asks and refuses before it writes anything, with
    /// <paramref name="withMission"/> of the mission too.
    /// </summary>
    /// <returns>Whether the save goes on.</returns>
    bool mayBeSaved(const CString& path, bool withMission, MissionSave save);
    /// <summary>
    /// Port-only (Redux HD): <see cref="saveWhole"/> once every question is answered: with the map's turn, a copy of what
    /// was there, and the rows in one transaction. Files that aren't as they were when it asked, <paramref name="asked"/>,
    /// are another program's since, and stay.
    /// </summary>
    bool writeWhole(const CString& path, bool withMission, MissionSave save, const std::array<FileStamp, 3>& asked);
    /// <summary>
    /// Port-only (Redux HD): whether the files of the map <paramref name="base"/> (its path without an extension) that a save
    /// asks about are as they were, <paramref name="asked"/>; the mission's text only <paramref name="withMission"/>. Those
    /// that aren't are said.
    /// </summary>
    bool isAsAsked(const CString& base, const std::array<FileStamp, 3>& asked, bool withMission);
    /// <summary>
    /// Port-only (Redux HD): the turn of the map <paramref name="name"/>, for all of it to be read by one: a save of it that
    /// was cut short is put back first.
    /// </summary>
    /// <returns>None, which is said, when another program writes it, or it can't be put back.</returns>
    std::optional<MapTurn> turnToRead(const CString& name);
    /// <summary>Port-only (Redux HD): writes <see cref="ownScript"/> for the mission <paramref name="name"/>.</summary>
    bool writeOwnScript(const CString& name);
    /// <summary>What a full save writes after <see cref="saveMap"/>.</summary>
    bool writeRest(const CString& path, bool withMission);
    /// <summary>
    /// Port-only (Redux HD): whether the map maker's own scripts let mission <paramref name="name"/>, just written, start in
    /// the game; if not, says why.
    /// </summary>
    bool ownScriptsRun(const CString& name);
    /// <summary>A unit's orders that a save cleared.</summary>
    struct ClearedOrders
    {
        MoverObject* unit;
        std::unique_ptr<UnitBrain> orders;
    };

    /// <summary>Port-only (Redux HD): clears the orders the map maker let a save clear.</summary>
    /// <returns>Those they were, for a save that isn't made after all.</returns>
    std::vector<ClearedOrders> clearOrders();
    /// <summary>Loads the libraries (<see cref="loadLibraries"/>), up to the first that doesn't.</summary>
    bool loadEachLibrary();

    /// <summary>Port-only (Redux HD): the units whose orders the save being made may clear.</summary>
    std::vector<MoverObject*> _ordersToClear;
    /// <summary>Port-only (Redux HD): the files as they were before the save being made.</summary>
    std::optional<SaveBackup> _backup;
    /// <summary>
    /// Port-only (Redux HD): the elevations and objects of the map <paramref name="base"/> (its path without an extension)
    /// and its mission's text, as they are on the disk.
    /// </summary>
    static std::array<FileStamp, 3> stampsOf(const CString& base);
    /// <summary>Port-only (Redux HD): those of the open map, and as they were when last read or written.</summary>
    std::array<FileStamp, 3> fileStamps() const;
    std::array<FileStamp, 3> _stamps;
    /// <summary>Port-only (Redux HD): those last seen of files another program wrote.</summary>
    std::array<FileStamp, 3> _changedStamps;
};
