#pragma once

#include "DaoDatabase.h"
#include "DaoRecordset.h"
#include "OwnScript.h"
#include "VbRuntime.h"
#include "BuildingLooks.h"
#include "lib/MCOptionalRef.h"
#include "mission/MCEventsScript.h"
#include "mission/MCOrdersScript.h"
#include "network/MCScriptEvents.h"

#include <optional>
#include <set>
#include <string>
#include <utility>
#include <vector>

struct MCMissionUnit;

// FitAbl.dll's WriteFitAbl class (VB6, FASA Interactive 1999, version 99.03.0002), translated to C++: writes a
// mission's .FIT file and its ABL scripts (.ABL and the _VAR, _INIT, _STR, _LOP and _MP include files) from the
// mission database. The editor called it through COM when saving a mission; the port calls it directly. Method
// names follow what each of the class's procedures does; their order and the fields' meaning are the original's
// (docs/editor/plan.md, E7, has the procedure map).

/// <summary>A recordset as FitAbl used DAO's: NoMatch after a Find, rows read by name.</summary>
class FitAblRecordset : public DaoRecordset
{
public:
    /// <summary>A closed recordset on <paramref name="database"/>.</summary>
    explicit FitAblRecordset(DaoDatabase& database);

    /// <summary>Opens <paramref name="sql"/> (a SELECT, or a table's name) as a dynaset.</summary>
    void OpenDynaset(const CString& sql);
    /// <summary>FindFirst, setting <see cref="noMatch"/>.</summary>
    void FindFirst(const CString& filter);
    /// <summary>FindNext, setting <see cref="noMatch"/>.</summary>
    void FindNext(const CString& filter);
    /// <summary>rs!<paramref name="name"/>: the current row's value of that column (Null when it is NULL).</summary>
    COleVariant operator[](const char* name);

    /// <summary>Whether the last Find found no row (DAO's NoMatch).</summary>
    bool noMatch = false;
};

/// <summary>Port-only (Redux HD): where in the script the units that come in at a time are.</summary>
enum class UnitEntriesIn
{
    ServerCode,
    EveryGame,
};

/// <summary>FitAbl.WriteFitAbl: the mission's .FIT and ABL writers.</summary>
class FitAbl
{
public:
    /// <summary>
    /// Port-only (Redux HD): one that reads the rows through <paramref name="open"/>, a save's connection, which has them
    /// before they are committed; without it, through one of its own.
    /// </summary>
    explicit FitAbl(MCOptionalRef<DaoDatabase> open = std::nullopt)
        : isOwnDatabase(!open.has_value()), database(open.has_value() ? open->get() : ownDatabase)
    {
    }

    FitAbl(const FitAbl&) = delete;
    FitAbl& operator=(const FitAbl&) = delete;

    /// <summary>
    /// Writes mission <paramref name="missionId"/>'s .FIT file (its name the mission's MissionFileName) to
    /// <paramref name="outputPath"/>, from the database <paramref name="databaseName"/> in
    /// <paramref name="databasePath"/>.
    /// </summary>
    /// <returns>Whether it was written; a problem with the data is told in a message box first.</returns>
    /// <remarks>Public procedure 1 (dispatch id 0x60030003), 0x11026bd0.</remarks>
    bool WriteMissionFITFile(const CString& outputPath, const CString& databasePath, const CString& databaseName,
                             short missionId);
    /// <summary>
    /// <paramref name="text"/> made into an ABL identifier: punctuation and spaces become underscores, and a text
    /// starting with a digit is refused with a message.
    /// </summary>
    /// <remarks>Public procedure 2 (0x6003000d), 0x11027ef0.</remarks>
    COleVariant MakeAblIdentifier(CString& text);
    /// <summary>
    /// Writes mission <paramref name="missionId"/>'s ABL script (.ABL) and its include files to
    /// <paramref name="outputPath"/>.
    /// </summary>
    /// <returns>Whether they were written.</returns>
    /// <remarks>Public procedure 3 (0x60030014), 0x11059290.</remarks>
    bool WriteMissionScript(const CString& outputPath, const CString& databasePath, const CString& databaseName,
                            short missionId);
    /// <summary>Writes the lookout points' include file <paramref name="pathName"/> for <paramref name="missionId"/>.</summary>
    /// <remarks>Public procedure 4 (0x60030016), 0x11059420.</remarks>
    bool WriteLookOutIncludeFile(short missionId, const CString& pathName);

    /// <summary>
    /// Port-only (Redux HD): the profiles of the mission's own that its units have in place of their variants', by the
    /// units' order in their rows, the pilots' numbers less one; an empty name for a unit without. For before the FIT is
    /// written: the database doesn't have them (MissionForce.h).
    /// </summary>
    std::vector<std::string> ownProfiles;
    /// <summary>Port-only (Redux HD): the mission's music track.</summary>
    int32_t musicTrack = 0;
    /// <summary>Port-only (Redux HD): the same of the files of its units' pilots.</summary>
    std::vector<std::string> ownPilots;
    /// <summary>
    /// Port-only (Redux HD): what plays the mission's events, for before the script is written: the database doesn't have
    /// them (MissionEvents.h).
    /// </summary>
    std::optional<MCEventsScript> events;
    /// <summary>
    /// Port-only (Redux HD): how a match's games know which orders its units are on (EditorMap::ordersTold), for before
    /// the script is written.
    /// </summary>
    std::optional<MCOrdersTold> ordersTold;
    /// <summary>
    /// Port-only (Redux HD): the part numbers of what the script lets be captured from the start, for an event or a
    /// unit's orders that wait for it (partsToCapture).
    /// </summary>
    std::vector<int32_t> capturable;

    /// <summary>
    /// Port-only (Redux HD): the part numbers of the buildings that can be captured only once an event allows it, though
    /// an objective is to capture them (partsAllowedLater).
    /// </summary>
    std::vector<int32_t> allowedLater;
    /// <summary>
    /// Port-only (Redux HD): the sides of the buildings the events or the units' orders are about, which the database has
    /// no row for: each one's part number, and its side as the scripts number them (sidesOfTaken).
    /// </summary>
    std::vector<std::pair<int32_t, int32_t>> takenSides;
    /// <summary>Port-only (Redux HD): the buildings' names and animations, which the database doesn't have.</summary>
    BuildingLooks buildingLooks;
    /// <summary>Port-only (Redux HD): what the map maker's own part of the script has (OwnScript.h).</summary>
    OwnScript ownScript;
    /// <summary>
    /// Port-only (Redux HD): the part ids of the targets an objective's script counts, by the objective's number in the
    /// mission; empty for one whose rows say what it is about. The database has no room for them.
    /// </summary>
    std::vector<std::vector<int32_t>> objectiveTargets;
    /// <summary>
    /// Port-only (Redux HD): the objectives of a single-player mission that the map maker's own part of the script decides,
    /// by their numbers in it (Objective::isByScript): that has the whole check of each, and what a failed one does.
    /// </summary>
    std::set<int32_t> scriptedObjectives;

private:
    /// <summary>The order of the units' pilots, by which their orders are numbered (MCUnitSidePasses).</summary>
    static constexpr const char* PILOT_ORDER = " ORDER BY [ALIGNMENT] DESC, [FORCEGROUP] ASC, [Role] ASC";
    /// <summary>
    /// Port-only (Redux HD): the order of a single-player mission's parts, as 1998's missions have them: the trains' cars
    /// first, and the units that join the player last (its editor had the parts in the pilots' order, and the cars last). As
    /// the mission starts, the game takes the player's out of its parts, which numbers those after them again. But in the
    /// trains' lists of their cars, in the elementals' of their carriers and past the fifth unit of a group, it leaves the
    /// numbers as they were (MCLogistics::WriteStartFile).
    /// </summary>
    static constexpr const char* PART_ORDER =
        " ORDER BY [ALIGNMENT] = 'aTrain' DESC, [ALIGNMENT] IN ('Player', 'Inner Sphere') ASC, [ALIGNMENT] DESC, "
        "[FORCEGROUP] ASC, [Role] ASC";

    /// <summary>The profile of unit <paramref name="unit"/>, whose variant's is <paramref name="variants"/>.</summary>
    static CString profileOf(const std::vector<std::string>& own, size_t unit, const CString& stock);
    /// <summary>
    /// Opens the database <paramref name="name"/> (".MDB" added when it has no .mdb) in <paramref name="path"/>.
    /// </summary>
    /// <returns>False, after a message, when the file isn't there.</returns>
    /// <remarks>0x11011880.</remarks>
    bool openDatabase(const CString& path, const CString& name);
    /// <summary>Sets the folder the files go to (a backslash added).</summary>
    /// <returns>False, after a message, when the folder isn't there.</returns>
    /// <remarks>0x11011d90.</remarks>
    bool setOutputPath(const CString& path);
    /// <summary>Checks mission <paramref name="missionId"/>'s data and writes its .FIT file.</summary>
    /// <returns>False, after a message, when the data is wrong.</returns>
    /// <remarks>0x11011fb0.</remarks>
    bool writeFitFile(short missionId);
    /// <summary>Writes a drop zone's slot offsets for its formation and rotation.</summary>
    /// <remarks>Part of 0x11011fb0 (0x11016b6a-0x1101e733).</remarks>
    void writeDropZoneOffsets(FitAblRecordset& dropZone);

    /// <summary>
    /// Finds mission <paramref name="missionId"/> in NewMissions (<see cref="mission"/>) and takes its script's name
    /// (<see cref="scriptName"/>, MissionFileName without ".abl").
    /// </summary>
    /// <returns>False, after a message, when it isn't there.</returns>
    /// <remarks>0x11026c80.</remarks>
    bool openMission(short missionId);
    /// <summary>Opens the _MP include file (#6) and writes handleMessage's start and its fixed cases.</summary>
    /// <remarks>0x110270e0.</remarks>
    void openMultiplayerInclude();
    /// <summary>Ends handleMessage (the last case, the switch, the function) and closes the _MP file.</summary>
    /// <remarks>0x11027620.</remarks>
    void closeMultiplayerInclude();
    /// <summary>
    /// Adds the line <paramref name="code"/> to handleMessage: with <paramref name="newCase"/>, as the first line of
    /// a new event (ending the last one); an event past the room there is (MCScriptEvents::MaxEvents) is left out,
    /// its lines with it.
    /// </summary>
    /// <returns>The event it went to (from 1; 0 left out), for <see cref="sendEventCall"/>.</returns>
    /// <remarks>0x11027710. Port change (Redux HD): 1998's stopped at 249 cases, with a box for each event past them,
    /// whose lines went into the last case but their first (the fan map ARTYLAND's 24 past it run as one); past code
    /// 239 events share codes (MCScriptEventCases).</remarks>
    short addMultiplayerEvent(const CString& code, bool newCase);
    /// <summary>
    /// Port-only (Redux HD): the call that sends <paramref name="event"/> (from addMultiplayerEvent) with
    /// <paramref name="param"/>, an expression of -128 to 127, without its ";" (MCScriptEventSend).
    /// </summary>
    static CString sendEventCall(short event, const CString& param);
    /// <summary>Opens the _VAR (#3) and _INIT (#4) include files and writes their headers.</summary>
    /// <remarks>0x11027930.</remarks>
    void openVariableIncludes();
    /// <summary>
    /// Declares the variable <paramref name="name"/> of <paramref name="type"/> in _VAR and, with an initial value,
    /// sets it in _INIT.
    /// </summary>
    /// <remarks>0x11027b60.</remarks>
    void addVariable(const CString& type, const CString& name, const CString& initialValue);
    /// <summary>
    /// Adds a line to _INIT: "<paramref name="name"/> = <paramref name="value"/>;", or the statement
    /// <paramref name="name"/> (";" added unless it ends with one) when there's no value.
    /// </summary>
    /// <remarks>0x11027c40.</remarks>
    void addInitialization(const CString& name, const CString& value);
    /// <summary>Adds "<paramref name="name"/> = <paramref name="value"/>;" to the _STR include file (#5).</summary>
    /// <remarks>0x11027db0.</remarks>
    void addStructureLine(const CString& name, const CString& value);
    /// <summary>Closes the _VAR and _INIT files.</summary>
    /// <remarks>0x11027e60.</remarks>
    void closeVariableIncludes();
    /// <summary>Writes the structures' include file (_STR.ABI) and their variables and initialization.</summary>
    /// <remarks>0x11028690.</remarks>
    void writeStructures(short missionId);
    /// <summary>
    /// Writes objective <paramref name="objective"/>'s success: its status, the Betty and music, or, when it has more
    /// than one action, action <paramref name="action"/>'s success flag; at indent <paramref name="level"/>.
    /// </summary>
    /// <remarks>0x11038e50.</remarks>
    void writeObjectiveSuccess(short objective, short action, short level);
    /// <summary>Writes objective <paramref name="objective"/>'s failure at indent <paramref name="level"/>.</summary>
    /// <remarks>0x11039c20.</remarks>
    void writeObjectiveFailure(short objective, short action, short level);
    /// <summary>
    /// Writes the checks of objective <paramref name="objectiveId"/>'s actions (its ObjectiveScripting rows), the
    /// objective numbered <paramref name="objective"/> of the side <paramref name="alignment"/>.
    /// </summary>
    /// <returns>False when the objective has no actions (the script then gets a place for hand-written checks).</returns>
    /// <remarks>0x1103a4b0.</remarks>
    bool writeObjectiveActions(long objectiveId, short objective, short alignment);
    /// <summary>
    /// Port-only (Redux HD): writes the count of what has become of an objective's targets
    /// (<see cref="objectiveTargets"/>), a line each: x, those of which <paramref name="condition"/> says so ("%" for a
    /// target's part id), and with <paramref name="lost"/>, y, those it says so of.
    /// </summary>
    void writeTargetCounts(const std::vector<int32_t>& targets, const CString& condition, const CString& lost);
    /// <summary>
    /// Writes the success of objective <paramref name="objective"/> when all its <paramref name="actionCount"/>
    /// actions have succeeded (nothing for one action).
    /// </summary>
    /// <remarks>0x11052a40.</remarks>
    void writeActionsSuccess(short actionCount, short objective);
    /// <summary>Writes the mission's ABL script (.ABL), its objectives' checks and the lookout points' file.</summary>
    /// <returns>False, after a message, when the objectives' data is wrong.</returns>
    /// <remarks>0x11053610.</remarks>
    bool writeScript(short missionId);
    /// <summary>Port: writes all of <see cref="WriteMissionScript"/>'s files, the database held while it reads the rows.</summary>
    /// <returns>False, after a message, when the mission's rows are wrong.</returns>
    bool writeScriptFiles(short missionId);
    /// <summary>The game's id of the object on a map cell: block, vertex and the index of the object there.</summary>
    /// <remarks>0x110593d0.</remarks>
    static long objectId(short block, short vertex, short index);
    /// <summary>
    /// The index of the assignment <paramref name="uniqueEntry"/> among the mission's parts (its position in the
    /// .FIT's parts), counted as the FIT writer orders them.
    /// </summary>
    /// <remarks>0x1105cc20.</remarks>
    short assignmentIndex(long uniqueEntry);
    /// <summary>
    /// Port-only (Redux HD): mission <paramref name="missionId"/>'s units into <paramref name="units"/>, in the order
    /// the .FIT lists them (its rows by Alignment descending, force group and role; 1998's trains left out), with what
    /// their rows name looked up as the single-player parts' (FitAblUnits.cpp).
    /// </summary>
    /// <returns>False, after a message, when a row names a pilot, mech or vehicle the database hasn't.</returns>
    bool readMissionUnits(short missionId, std::vector<MCMissionUnit>& units);
    /// <summary>
    /// Port-only (Redux HD): writes a match map's computer units to the .FIT after its [Campaign] block
    /// (MCMatchUnitsText), their orders in the warriors' file <paramref name="brainParameterFile"/>; nothing when it has
    /// none.
    /// </summary>
    /// <returns>False, after a message, when they can't be written (a group past 12, a row naming nothing).</returns>
    bool writeMatchUnits(short missionId, const COleVariant& brainParameterFile);
    /// <summary>
    /// Port-only (Redux HD): writes to the script the checks that bring in the units that come in at a time
    /// (objectCreate of their part ids, MCUnitPartIds), a flag a time; in a match (<paramref name="match"/>) through
    /// handleMessage, so every game creates them, and asked by the server alone: the part of the script it writes in,
    /// <paramref name="code"/>, may be every game's.
    /// </summary>
    /// <returns>False, after a message, when the units can't be read.</returns>
    bool writeUnitEntries(short missionId, bool match, UnitEntriesIn code);

    /// <summary>The mission's NewMissions row (open while the script is written).</summary>
    std::unique_ptr<FitAblRecordset> mission;
    /// <summary>The mission's objectives and their actions.</summary>
    std::unique_ptr<FitAblRecordset> objectives;
    std::unique_ptr<FitAblRecordset> actions;
    /// <summary>The MissionAssignments table.</summary>
    std::unique_ptr<FitAblRecordset> assignments;
    /// <summary>handleMessage's events written so far, and the one being written (0 left out).</summary>
    MCScriptEventCases multiplayerCases;
    short multiplayerEvent = 0;
    /// <summary>Whether the mission is a match's, whose events handleMessage runs (else none are written).</summary>
    bool matchScript = false;
    /// <summary>The number of actions of the objective being written.</summary>
    short actionCount = 0;
    /// <summary>The Inner Sphere's primary objectives (a variant) and the Clan's.</summary>
    COleVariant innerSpherePrimaries;
    short clanPrimaries = 0;
    /// <summary>The script's name: MissionFileName without ".abl".</summary>
    CString scriptName;
    /// <summary>The mission's id.</summary>
    short missionNumber = 0;

    /// <summary>Port-only (Redux HD): the writer's own connection, when it isn't given one.</summary>
    DaoDatabase ownDatabase;
    bool isOwnDatabase;
    /// <summary>The database (DAO's Database object).</summary>
    DaoDatabase& database;
    /// <summary>
    /// Port: a transaction to read the rows in while it lives. Without one SQLite locks and checks the file again for every
    /// value, most of the time this took. A save's connection has its own.
    /// </summary>
    std::optional<DaoTransaction> reading();
    /// <summary>The database file's path.</summary>
    CString databaseFile;
    /// <summary>The output folder, ending with a backslash.</summary>
    CString outputFolder;
    /// <summary>The line being built (the class's work string).</summary>
    CString line;
    /// <summary>A second work string (a unit's name, the module line).</summary>
    CString text;
    /// <summary>A double quote.</summary>
    CString quote;
    /// <summary>The class's variant counters.</summary>
    COleVariant counter;
    COleVariant counter2;
    COleVariant counter3;
    COleVariant counter4;
    /// <summary>The Mechs, Vehicles and NewMW tables, open while the .FIT file is written.</summary>
    std::unique_ptr<FitAblRecordset> mechs;
    std::unique_ptr<FitAblRecordset> vehicles;
    std::unique_ptr<FitAblRecordset> warriors;
    /// <summary>The files by VB file number (#2 the .FIT or .ABL, #3 _VAR, #4 _INIT, #5 _STR, #6 _MP, #7 _LOP).</summary>
    std::array<VbFile, 8> files;
};
