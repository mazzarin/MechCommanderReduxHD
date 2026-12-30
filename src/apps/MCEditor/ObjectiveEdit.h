#pragma once

#include "Objective.h"
#include "ObjectiveSettings.h"
#include "ParameterEdit.h"
#include "lib/MCOptionalRef.h"
#include "mission/MCMissionSource.h"

#include <array>
#include <memory>
#include <optional>
#include <vector>

class EditorMap;

// Port-only (Redux HD): the Objectives box, its rows and the box behind a row's More, apart from their windows: what each
// of them offers, and what its OK takes or refuses. Windows' are ObjectivesTeamDialog, ObjectiveRowDialog and
// ObjectiveMoreDialog, the other systems' window/ObjectiveBoxes.h's. The names of the original's parts are theirs.

/// <summary>A row of the Objectives box: an objective, of which it edits a copy.</summary>
/// <remarks>
/// It has a field for each of three targets, as the original's has: the others that a mission's text gives an objective stay
/// as they are.
/// </remarks>
class ObjectiveRowEdit
{
public:
    /// <summary>
    /// A row for <paramref name="objective"/> (none for an empty row) of side <paramref name="side"/>.
    /// </summary>
    /// <param name="isFirst">
    /// It is the side's first objective: no "None" kind and no Complete Previous. An empty row never is, as in the original.
    /// </param>
    ObjectiveRowEdit(MCOptionalRef<Objective> objective, int32_t side, bool isFirst);

    /// <summary>The longest description.</summary>
    static constexpr auto LONGEST_DESCRIPTION = static_cast<int32_t>(MCMissionLimit::Objective);
    /// <summary>The number of fields a row has room for.</summary>
    static constexpr size_t FIELD_COLUMNS = 3;

    /// <summary>The kinds to choose from (<see cref="ObjectiveType"/>), named by <see cref="objectiveKindName"/>.</summary>
    std::vector<int32_t> kinds() const;
    int32_t kind() const { return _objective->type; }
    /// <summary>Another kind chosen: a new objective of it, on the same side, named after its kind.</summary>
    void chooseKind(int32_t kind);

    // What the row's boxes have.

    CString description;
    bool hasMarker = false;
    bool completesPrevious = false;
    bool isPrimary() const { return _isPrimary; }
    /// <summary>One of the other settings goes with it.</summary>
    void setPrimary(bool isPrimary);

    /// <summary>A marker is for a kind about a place on the map.</summary>
    bool mayHaveMarker() const;
    /// <remarks>
    /// EB-174 fixed: the original has no Complete Previous for "Destroy All Enemies", where it did nothing.
    /// </remarks>
    bool mayCompletePrevious() const { return !_isFirst && !isNone(); }
    bool mayBePrimary() const { return !isNone(); }
    /// <summary>Whether the box behind More has something to say of it.</summary>
    bool hasMore() const { return !isNone(); }

    /// <summary>
    /// The fields of its values, in their order. A number's has none: 1998's list of them for Destroy All Enemies never
    /// showed.
    /// </summary>
    const std::vector<std::shared_ptr<ParameterEdit>>& fields() const { return _fields; }
    /// <summary>
    /// How many of them show, the first ones, a line each: those up to the last that's set, and the next one to set.
    /// </summary>
    size_t shownFields() const;
    /// <summary>Whether it's about a place on the map, whose one field is as wide as its text needs.</summary>
    bool isAboutPlace() const { return kind() == OBJECTIVE_MOVE_TO_AREA; }

    /// <summary>The objective's other settings, in one line (<see cref="objectiveSettingsText"/>).</summary>
    CString settingsText() const { return objectiveSettingsText(*_objective).c_str(); }
    /// <summary>The copy, for the box behind More.</summary>
    Objective& objective() { return *_objective; }

    /// <summary>
    /// Takes the fields' values and the boxes into the copy, refusing a value that isn't set (the first must be) and
    /// two equal values.
    /// </summary>
    /// <returns>What's wrong, for the row to be refused with; empty when nothing is.</returns>
    /// <remarks>
    /// 0x0042cea0. Port: the original puts the copy on the map here too, before the rows after it are taken
    /// (<see cref="putObjectives"/>).
    /// </remarks>
    CString take(EditorMap& map);
    /// <summary>The row's objective as it was and, once taken, as it is.</summary>
    ObjectiveRow result() const;

private:
    bool isNone() const { return _objective->type == OBJECTIVE_NONE; }
    void readBoxes();
    void makeFields();

    /// <summary>The map's objective the row shows.</summary>
    MCOptionalRef<Objective> _original;
    /// <summary>The copy being edited.</summary>
    std::unique_ptr<Objective> _objective;
    bool _isFirst;
    /// <summary>Whether its objective was made here, not on the map as the box opened: its kind was picked in this row.</summary>
    bool _isNew;
    bool _isPrimary = false;
    std::vector<std::shared_ptr<ParameterEdit>> _fields;
};

/// <summary>A side's objectives: the rows of the Objectives box, of which half show at a time.</summary>
class SideObjectivesEdit
{
public:
    /// <summary>The rows it shows at a time.</summary>
    static constexpr size_t ROWS_SHOWN = 4;
    /// <summary>The player's side, or team 1's in a match; and the enemy's, or team 2's.</summary>
    static constexpr int32_t TEAM_1 = 2;
    static constexpr int32_t TEAM_2 = 1;

    /// <summary>The objectives of side <paramref name="side"/> on <paramref name="map"/>, and empty rows after them.</summary>
    /// <remarks>
    /// EB-127 fixed: the original stores a row for every objective of the side in its four slots, writing past them when
    /// the side has more than four; the port makes no more rows than it has.
    /// </remarks>
    SideObjectivesEdit(EditorMap& map, int32_t side);

    size_t count() const { return _rows.size(); }
    ObjectiveRowEdit& row(size_t index) { return *_rows[index]; }

    /// <summary>The first row shown now.</summary>
    size_t firstShown() const { return _firstShown; }
    /// <summary>Shows the rows that <paramref name="row"/> is one of.</summary>
    void showRowsWith(size_t row) { _firstShown = row - row % ROWS_SHOWN; }
    void showOtherRows() { showRowsWith((_firstShown + ROWS_SHOWN) % count()); }
    bool isShown(size_t row) const { return row / ROWS_SHOWN == _firstShown / ROWS_SHOWN; }
    /// <summary>"Objectives 5 to 8": the button that shows the others.</summary>
    CString otherRowsText() const;

    /// <summary>
    /// Puts the rows on the map, once each has been taken (<see cref="ObjectiveRowEdit::take"/>): a new objective joins it,
    /// one set to "None" leaves it.
    /// </summary>
    /// <returns>Whether anything is changed.</returns>
    bool put();

private:
    EditorMap& _map;
    std::array<std::unique_ptr<ObjectiveRowEdit>, MAX_SIDE_OBJECTIVES> _rows;
    size_t _firstShown = 0;
};

/// <summary>
/// The settings behind a row's More: how many an objective is about, of what type or force, its time limit, its reward and
/// the rest, as their fields have them.
/// </summary>
class ObjectiveMoreEdit
{
public:
    enum class Setting : uint8_t
    {
        Number,
        UnitType,
        Force,
        Who,
        Radius,
        TimeLimit,
        Reward,
        Withdrawn,
        Clear,
        EndsWithPrimaries,
    };

    /// <summary>One of a mission's text's words to choose from, and its value.</summary>
    struct Word
    {
        CString name;
        int32_t value = 0;
    };

    /// <summary>
    /// The settings of <paramref name="objective"/>, which <see cref="save"/> changes, in a match map when
    /// <paramref name="isMatch"/>: it has no allies, no types of unit (its players choose theirs) and no rewards.
    /// </summary>
    ObjectiveMoreEdit(Objective& objective, bool isMatch);

    CString number;
    CString radius;
    CString timeLimit;
    CString reward;
    /// <summary>One of <see cref="unitTypes"/>, empty for any.</summary>
    CString unitType;
    int32_t force;
    int32_t who;
    bool withdrawnCount;
    bool clearOfEnemies;
    bool endsWithPrimaries;

    /// <summary>The kind, the box's title.</summary>
    CString title() const { return objectiveKindName(_objective.type); }
    const std::vector<CString>& unitTypes() const { return _unitTypes; }
    std::vector<Word> forces() const;
    std::vector<Word> movers() const;
    /// <summary>The most letters of a field that is typed in.</summary>
    static int32_t longest(Setting setting);
    /// <summary>
    /// Whether the objective's kind, and what else is chosen, has <paramref name="setting"/>: those that withdrew don't go
    /// with a type of unit, nor an area clear of enemies with one unit. What it hasn't is grey, and stays as it is.
    /// </summary>
    bool offers(Setting setting) const;
    /// <summary>Puts the settings in the objective.</summary>
    /// <returns>false for a time limit that is none (IDS_OBJECTIVE_TIME says it), which changes nothing.</returns>
    bool save();

private:
    MCOptionalRef<AreaParameter> area() const;

    Objective& _objective;
    bool _isMatch;
    std::vector<CString> _unitTypes;
};
