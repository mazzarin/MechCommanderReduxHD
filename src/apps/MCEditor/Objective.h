#pragma once

#include "mission/MCMissionSource.h"

#include <vector>

class DaoDatabase;
class EditorMap;
class MoverObject;
class EditorObject;
class ObjectiveRecord;
class Parameter;

// A mission objective as the editor keeps it: its kind, its values (the targets, the count, the area) and the
// settings of its Objectives row (0x0046a6b0-0x0046ba70; virtual table 0x00502250). Its source file name wasn't kept;
// the names are the port's.
//
/// <summary>Whether the save has warned of a guard objective without a time limit (0x008460bc).</summary>
extern bool guardWarningShown;

/// <summary>The objectives a side may have: the rows of its dialog box.</summary>
/// <remarks>
/// Port-only (Redux HD): what the game holds of a mission's own (MCMissionLimit::Objectives); 1998's editor had 4 rows.
/// </remarks>
inline constexpr size_t MAX_SIDE_OBJECTIVES = MCMissionLimit::Objectives;
/// <summary>The values an objective may have: its targets. 1998's editor had 3.</summary>
inline constexpr int32_t PARAMETER_SLOTS = static_cast<int32_t>(MCMissionLimit::Targets);

/// <summary>The objective kinds (each objective's <c>type</c>).</summary>
enum ObjectiveType : int32_t
{
    /// <summary>An objectives dialog's empty row ("None").</summary>
    OBJECTIVE_NONE = -1,
    OBJECTIVE_DESTROY_ALL = 0,
    OBJECTIVE_DESTROY_UNITS = 1,
    OBJECTIVE_DESTROY_BUILDINGS = 2,
    OBJECTIVE_GUARD_UNITS = 3,
    OBJECTIVE_GUARD_BUILDINGS = 4,
    OBJECTIVE_CAPTURE_UNITS = 5,
    OBJECTIVE_CAPTURE_BUILDINGS = 6,
    OBJECTIVE_MOVE_TO_AREA = 7,
    // Port-only (Redux HD): the kinds 1998's writer knew and its editor didn't offer (MCObjectiveKind).
    OBJECTIVE_HOLD_BUILDINGS = 8,
    OBJECTIVE_DESTROY_ENEMIES = 9,
    OBJECTIVE_KEEP_ENEMIES = 10,
    OBJECTIVE_GUARD_FORCE = 11,
    OBJECTIVE_BY_EVENTS = 12,
    /// <summary>The number of kinds.</summary>
    OBJECTIVE_COUNT = 13
};

/// <summary>The number of kinds 1998's editor had, the first ones: those read back from a mission's rows.</summary>
inline constexpr int32_t OBJECTIVE_COUNT_1998 = 8;

/// <summary>Port-only (Redux HD): whether the kind <paramref name="type"/> is about the units it names.</summary>
bool objectiveTargetsUnits(int32_t type);
/// <summary>Port-only (Redux HD): whether the kind <paramref name="type"/> is about the buildings it names.</summary>
bool objectiveTargetsBuildings(int32_t type);
/// <summary>
/// Port-only (Redux HD): whether only the end of the time or of a force wins an objective of the kind
/// <paramref name="type"/>: one to guard, to hold or to let nothing leave.
/// </summary>
bool objectiveWaitsForTheEnd(int32_t type);
/// <summary>The name of the kind <paramref name="type"/>, a new objective's description; "None" for no kind.</summary>
CString objectiveKindName(int32_t type);

/// <summary>
/// Each of 1998's kinds' ObjectiveScripting action (0x0052e65c); "Destroy Enemy" is both 0 (all enemies) and 1 (a lance).
/// </summary>
extern const char* const OBJECTIVE_ACTIONS[OBJECTIVE_COUNT_1998];

/// <summary>An objective: its kind and values, its name and its Objectives row's settings.</summary>
/// <remarks>0x28 bytes with the virtual table.</remarks>
class Objective
{
public:
    /// <summary>An objective of no kind (<see cref="OBJECTIVE_NONE"/>), unnamed, with no values.</summary>
    /// <remarks>
    /// 0x0046a6b0. EB-126 fixed: the original leaves the Primary box's byte unset (heap contents); the port makes it
    /// false.
    /// </remarks>
    Objective();
    /// <summary>
    /// An objective of kind <paramref name="type"/> with its unset values: a count of "All", three unit or three
    /// structure targets, or an area of radius 75; named after the kind (string 2000 + kind).
    /// </summary>
    /// <remarks>0x0046a880.</remarks>
    explicit Objective(int32_t type);
    /// <summary>A copy of <paramref name="other"/> with copies of its values.</summary>
    /// <remarks>0x0046a760.</remarks>
    Objective(const Objective& other);
    /// <summary>Replaces the values and settings with copies of <paramref name="other"/>'s.</summary>
    /// <remarks>0x0046a830.</remarks>
    Objective& operator=(const Objective& other);
    /// <summary>Deletes the values.</summary>
    /// <remarks>0x0046a6f0.</remarks>
    ~Objective();

    /// <summary>Puts <paramref name="parameter"/> in slot <paramref name="index"/>, deleting the one there.</summary>
    /// <remarks>0x0046a680.</remarks>
    void setParameter(int32_t index, Parameter* parameter);
    /// <summary>
    /// Reads the values from the ObjectiveScripting rows <paramref name="filter"/> selects in
    /// <paramref name="record"/>, one row per value; whether the objective counts after the one before it comes from the
    /// first row's fourth and fifth values.
    /// </summary>
    /// <returns>Whether every row's value read.</returns>
    /// <remarks>0x0046b210.</remarks>
    bool loadParameters(const CString& filter, DaoDatabase& database, ObjectiveRecord& record, EditorMap& map);
    /// <summary>
    /// Writes the objective's ObjectiveScripting rows: one per value that is set (<see cref="Parameter::writeScripting"/>,
    /// its action the kind's, ActionParm4 "After Last Action" when <paramref name="afterLast"/>), then, with a marker, a
    /// "Set Objective Marker" row at the first value's position. A guard objective in a mission without a time limit
    /// warns once per save (<see cref="guardWarningShown"/>). Port-only (Redux HD): what has no value of 1998's is a row
    /// of its own (<see cref="writePortRows"/>), and one lost once the primaries are won has a "Fail Secondary Objective".
    /// </summary>
    /// <param name="objectiveId">The objective's Objectives row (ObjectiveID).</param>
    /// <param name="number">The objective's number in the mission (Objective and ActionSequence).</param>
    /// <returns>false for an objective with no kind.</returns>
    /// <remarks>0x0046b360.</remarks>
    bool writeScripting(DaoDatabase& database, long missionId, long objectiveId, long number, EditorMap& map,
                        bool afterLast);
    /// <summary>Draws each value's marks into <paramref name="buffer"/>, the view from <paramref name="origin"/>.</summary>
    /// <returns>Whether every value drew.</returns>
    /// <remarks>0x0046b900.</remarks>
    bool draw(EditorMap& map, const POINT& origin, uint8_t* buffer, int32_t width, int32_t height, int32_t zoom);
    /// <summary>Lets go of what each value put on <paramref name="map"/> (the objective is being deleted).</summary>
    /// <returns>Whether every value let go.</returns>
    /// <remarks>0x0046ba70, the objective's only virtual table slot.</remarks>
    bool release(EditorMap& map);
    /// <summary>Whether a value of the objective refers to <paramref name="object"/>.</summary>
    /// <remarks>0x0046b8c0.</remarks>
    bool referencesObject(const EditorObject& object, EditorMap& map);
    /// <summary>
    /// Moves every value that refers to <paramref name="object"/> to cell (<paramref name="col"/>,
    /// <paramref name="row"/>).
    /// </summary>
    /// <returns>Whether every one moved.</returns>
    /// <remarks>0x0046ba00.</remarks>
    bool moveReferences(const EditorObject& object, EditorMap& map, int32_t col, int32_t row);
    /// <summary>Draws each value's marks on <paramref name="dc"/> (<see cref="Parameter::drawMarks"/>).</summary>
    /// <param name="unused">Passed by the marks pass (false) and not used.</param>
    /// <returns>Whether every value drew.</returns>
    /// <remarks>0x0046b980.</remarks>
    bool drawMarks(EditorMap& map, const POINT& origin, HDC dc, int32_t width, int32_t height, bool unused,
                   int32_t zoom);

    /// <summary>
    /// Port-only (Redux HD): whether the script counts the objective's targets by their part ids
    /// (<see cref="targetIds"/>): so many of them, or units that aren't the lance 1998's checks ask, as a match's and those
    /// that join the player never are.
    /// </summary>
    /// <remarks>Once the units have their force groups.</remarks>
    bool countsTargets(EditorMap& map) const;
    /// <summary>
    /// Port-only (Redux HD): the part ids of its targets for the script to count, none when it doesn't
    /// (<see cref="countsTargets"/>).
    /// </summary>
    std::vector<int32_t> targetIds(EditorMap& map) const;
    /// <summary>Port-only (Redux HD): how many of its targets are set.</summary>
    int32_t targetsSet() const;
    /// <summary>
    /// Port-only (Redux HD): whether the script watches the first of its units alone. Original behaviour: a solo mission's
    /// units to guard have one row, the first's, whatever the others are; finished missions play so. With a number, all of
    /// them count.
    /// </summary>
    bool guardsFirstOnly(EditorMap& map) const;
    /// <summary>
    /// Port-only (Redux HD): whether it is as a new map's are: to destroy all enemies, with no setting of its own.
    /// </summary>
    bool isAsNew() const;
    /// <summary>Whether it has what its kind is about, so that a save writes it.</summary>
    bool isSet() const;
    /// <summary>Port-only (Redux HD): whether <paramref name="other"/> has the same kind, values and settings.</summary>
    bool equals(const Objective& other) const;

    /// <summary>The values (null where the kind has none).</summary>
    Parameter* parameters[PARAMETER_SLOTS] = {};
    /// <summary>The kind (<see cref="ObjectiveType"/>).</summary>
    int32_t type;
    /// <summary>Whether the objective is checked after the one before it ("After Last Action").</summary>
    int32_t afterLastAction = 0;
    /// <summary>Whether the objective has a "Set Objective Marker" row.</summary>
    bool hasMarker = false;
    /// <summary>The name: the kind's at first, then the row's Description.</summary>
    CString name;
    /// <summary>The side it belongs to (the row's Alignment).</summary>
    int32_t side = 2;
    /// <summary>The row's Primary box: Priority 0 when checked, else 1; constructed true.</summary>
    bool primary = true;
    // Port-only (Redux HD), as MCMissionObjective's:
    /// <summary>How many of the targets, the enemies or the force; 0 for all.</summary>
    int32_t count = 0;
    /// <summary>The type of unit it is about, empty for any.</summary>
    CString unitType;
    /// <summary>The force it guards (MCObjectiveForce).</summary>
    int32_t force = MCObjectiveForce::Own;
    /// <summary>Whether a unit that withdrew counts as a destroyed one.</summary>
    bool withdrawnCount = false;
    /// <summary>
    /// Whether the map's own script decides it (OwnScript.h): one the events decide. A save writes no check of a solo
    /// mission's (FitAbl::scriptedObjectives).
    /// </summary>
    bool isByScript = false;
    /// <summary>Its own time limit in seconds, 0 for none (the row's TimeLeft, -1 for none).</summary>
    int32_t timeLimit = 0;
    /// <summary>What it's worth in RP (the row's ResourcePoints).</summary>
    int32_t reward = 0;
    /// <summary>Whether it is lost once every primary objective of its side is won.</summary>
    bool endsWithPrimaries = false;
    /// <summary>
    /// Its own from its making on, which its copies keep: the map's events go by it when the objectives' numbers change
    /// (<see cref="renumberObjectives"/>). From 1.
    /// </summary>
    int32_t identity = nextIdentity();

private:
    static int32_t nextIdentity();
    /// <summary>
    /// Port-only (Redux HD): the first unit it names of each lance, when it names every unit of those lances; none otherwise.
    /// One that a later objective names too is in that one's lance (MCGroupUnits).
    /// </summary>
    std::vector<const MoverObject*> wholeLances(EditorMap& map) const;
    /// <summary>Port-only (Redux HD): the units it names that are on the map.</summary>
    std::vector<const MoverObject*> unitsNamed(EditorMap& map) const;
    /// <summary>The settings after the values, for the copies.</summary>
    void copySettings(const Objective& other);
    /// <summary>
    /// Port-only (Redux HD): writes the row of an objective that isn't one of 1998's rows: the kinds its editor didn't
    /// offer, a count of the targets, and enemies that withdrew counted.
    /// </summary>
    /// <returns>Whether it was such a one.</returns>
    bool writePortRows(DaoDatabase& database, ObjectiveRecord& record, EditorMap& map, bool afterLast);
};

/// <summary>
/// The objective <paramref name="objectiveNumber"/> of mission <paramref name="missionId"/>, from its
/// ObjectiveScripting rows in <paramref name="database"/>: its kind from the first row's action, its values from its
/// rows.
/// </summary>
/// <returns>Null when it has no rows, an unknown action or values that don't read (after a message box).</returns>
/// <remarks>0x0046ac20.</remarks>
Objective* loadObjective(DaoDatabase& database, long missionId, long objectiveNumber, EditorMap& map);
