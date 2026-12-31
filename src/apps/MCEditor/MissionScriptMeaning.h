#pragma once

#include <array>
#include <cstdint>
#include <functional>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "MissionScriptText.h"

// Port-only (Redux HD): what a match's script does, said the same way whoever wrote it, so the script of a finished map
// and the one a save writes of the mission read from it can be compared (MissionReadBack.cpp). What changes nothing isn't
// in it: comments, blank lines, the numbers of the messages and the names given to buildings, a check that always holds,
// a variable's declaration, a message that nothing sends, and the computer's mechs' places for repairs. Two are the same
// whichever of their lines comes first, but for lines about the same thing (ScriptDifferences::moved).

/// <summary>What a script does in one place: a line, or a check with what it does when it holds and when it doesn't.</summary>
struct ScriptDeed
{
    /// <summary>
    /// The line in the words all scripts share: "setobjectactive(#44680,false)" for the building of that number,
    /// "objective_1.2_decided" for team 1's second objective, "at[120,64]" for a place.
    /// </summary>
    std::string text;
    /// <summary>The line it is, in <see cref="MissionScript::lines"/>.</summary>
    size_t line = 0;
    std::vector<ScriptDeed> then;
    std::vector<ScriptDeed> otherwise;
    /// <summary>
    /// Whether it asks for an objective that isn't read among other things (<see cref="ScriptNumbers::objectives"/>), which
    /// <see cref="text"/> leaves out.
    /// </summary>
    bool isPartial = false;
    /// <summary>The same for two that do the same, whichever of what is in them comes first.</summary>
    uint64_t key = 0;
    /// <summary>The same for two with the same in them, whatever they ask.</summary>
    uint64_t insideKey = 0;
    /// <summary>The same for two that do the same in the same order.</summary>
    uint64_t orderKey = 0;
};

/// <summary>What the numbers of a script stand for.</summary>
struct ScriptNumbers
{
    /// <summary>The number the game has for the building a script gives a number.</summary>
    std::function<int32_t(int32_t)> building;
    /// <summary>A place in map units as both scripts have it: the cell it is the middle of, or itself.</summary>
    std::function<std::string(int32_t x, int32_t y)> place;
    /// <summary>By the script's number for it, an objective as both scripts have it, "1.2"; empty for one that isn't read.</summary>
    std::vector<std::string> objectives;
    /// <summary>The checks of those that aren't read, by their line: what is in them is left out.</summary>
    std::set<size_t> leftOut;
    /// <summary>How many primary objectives the script counts for team 1 and team 2.</summary>
    std::array<int32_t, 2> primaries = {};
    /// <summary>
    /// Whether only the player captures buildings, so that whose a captured one is goes without saying: a solo mission's
    /// where no script captures any.
    /// </summary>
    bool isPlayerAlone = false;
    /// <summary>How many units each of the enemy's groups has, a solo mission's.</summary>
    std::map<int32_t, int32_t> groups = {};
    /// <summary>
    /// Whether a building's number is nothing's on the map: a script may be for an earlier one of its map maker's. The game
    /// does nothing to such, which is dead and never captured. Null for a script that has none.
    /// </summary>
    std::function<bool(int32_t)> isGone = {};
    /// <summary>
    /// Whether a building is a contact of the sensors as the mission starts, before a script says so: a turret. Null where it
    /// makes no difference.
    /// </summary>
    std::function<bool(int32_t)> isContact = {};
};

/// <summary>Everything a script does, from its constants to its last line.</summary>
class ScriptMeaning
{
public:
    ScriptMeaning(const MissionScript& script, ScriptNumbers numbers);

    /// <summary>
    /// The script's parts, a deed each ("const", "function init", "code") with what is in it; none when it says more than a
    /// script could mean (<see cref="isWhole"/>).
    /// </summary>
    const std::vector<ScriptDeed>& parts() const { return _parts; }
    /// <summary>False for one whose messages send each other without end, or as good as.</summary>
    bool isWhole() const { return _isWhole; }
    /// <summary>
    /// Whether each team wins by the number of the other's primary objectives, as the 1998 editor wrote it (EB-167), and
    /// the numbers aren't the same. The deeds have it right.
    /// </summary>
    bool hasOldCounts() const { return _hasOldCounts; }

private:
    using Checks = std::vector<ScriptCheck>;
    using Words = std::vector<std::string>;

    /// <summary>Some of a list of checks, one after the other.</summary>
    struct Lines
    {
        const Checks* list = nullptr;
        size_t first = 0;
        size_t last = 0;
    };

    /// <summary>What the variables that a line sets for the next ones hold.</summary>
    struct Values
    {
        std::optional<std::string> x;
        std::array<std::optional<std::string>, 3> point;
        /// <summary>The value the message sent carries.</summary>
        std::optional<std::string> parameter;
        /// <summary>The flag of the lookout point the lines are about, "lop3".</summary>
        std::string lookout;
    };

    void readNames();
    void readSections();
    void readMessages(const Lines& lines);
    size_t readCases(const Lines& lines, size_t at, const std::string& before);
    size_t readCase(const Lines& lines, size_t at, const std::string& before);
    Lines messageOf(const std::string& code, std::string& parameter) const;

    std::vector<ScriptDeed> deedsOf(const Lines& lines, Values& values, int32_t depth);
    void addDeed(std::vector<ScriptDeed>& deeds, const Lines& lines, size_t& at, Values& values, int32_t depth);
    bool addMessage(std::vector<ScriptDeed>& deeds, const Lines& lines, size_t& at, Values& values, int32_t depth);
    void addCheck(std::vector<ScriptDeed>& deeds, const ScriptCheck& check, Values& values, int32_t depth);
    static void leaveOutControlLeft(std::vector<std::string>& conditions, const std::vector<ScriptDeed>& does);
    void addSwitch(std::vector<ScriptDeed>& deeds, const Lines& lines, size_t& at, Values& values, int32_t depth);
    bool isNaming(const std::string& text) const;
    bool setValue(const std::string& text, Values& values);
    void addWhole(std::vector<ScriptDeed>& deeds, ScriptDeed deed);

    /// <summary>
    /// <paramref name="condition"/> about an enemy's group as every script has it: "isdead(clanstar(2))" of five units is
    /// "numdead(clanstar(2))>=5", and that none of them can't be captured any more is said in one way of two.
    /// </summary>
    std::string groupAsked(std::string condition) const;
    /// <summary>Whether <paramref name="said"/>, "#44680)" or "#44680.alignment=0", starts with a building that is gone.</summary>
    bool isOfGone(std::string_view said) const;
    /// <summary>
    /// Leaves out of <paramref name="conditions"/> that a building that is gone is dead. False when one asks for what such a
    /// building never is, so that the check never holds.
    /// </summary>
    bool leaveOutGone(std::vector<std::string>& conditions) const;
    std::vector<std::string> conditionsOf(const std::string& text, const Values& values, bool& isPartial);
    std::string meaningOf(const Words& words, const Values& values, bool& isLeftOut);
    size_t addWord(std::string& said, const Words& words, size_t at, const Values& values, bool& isLeftOut);
    std::string buildingOf(int32_t number) const;
    std::string objectiveOf(const std::string& number, bool& isLeftOut) const;
    std::string pointOf(const Values& values) const;
    std::optional<std::string> flagOf(const std::string& word, bool& isLeftOut) const;
    bool isAlways(const std::string& flag) const { return _always.contains(flag); }

    const MissionScript& _script;
    ScriptNumbers _numbers;
    Checks _checks;
    std::vector<ScriptDeed> _parts;
    /// <summary>The buildings the script has names for.</summary>
    std::map<std::string, int32_t, std::less<>> _names;
    /// <summary>The flags that are set at the start and never cleared.</summary>
    std::map<std::string, bool, std::less<>> _always;
    /// <summary>By objective, the places in order of its actions that aren't done from the start, by their numbers.</summary>
    std::map<std::string, std::map<int32_t, size_t>, std::less<>> _actions;
    /// <summary>What handleMessage does whatever the message is: its lines outside the cases.</summary>
    std::vector<Lines> _everyMessage;
    /// <summary>What each message does, by its code, and by "240/3" for one of those that share a code.</summary>
    std::map<std::string, Lines, std::less<>> _messages;
    size_t _count = 0;
    size_t _said = 0;
    bool _isWhole = true;
    bool _hasOldCounts = false;
};

/// <summary>Something one script does that another doesn't.</summary>
struct ScriptDifference
{
    const ScriptDeed* deed = nullptr;
    /// <summary>The check, or the part of the script, it is in.</summary>
    const ScriptDeed* in = nullptr;
};

/// <summary>A check that asks for something else in one script than in another, and does the same.</summary>
struct ScriptChange
{
    const ScriptDeed* first = nullptr;
    const ScriptDeed* second = nullptr;
};

/// <summary>What only one of two scripts does.</summary>
struct ScriptDifferences
{
    std::vector<ScriptDifference> onlyFirst;
    std::vector<ScriptDifference> onlySecond;
    std::vector<ScriptChange> changed;
    /// <summary>
    /// What both do, but not in the same order: each deed of the first with the one, as <c>in</c>, that the second does it
    /// before and not after, or after and not before, where one of the two is about what the other changes.
    /// </summary>
    std::vector<ScriptDifference> moved;
};

/// <summary>What <paramref name="first"/> does that <paramref name="second"/> doesn't, and the other way round.</summary>
ScriptDifferences scriptDifferences(const std::vector<ScriptDeed>& first, const std::vector<ScriptDeed>& second);

/// <summary>
/// Whether <paramref name="deed"/>, a line of <paramref name="part"/>, the script's start, sets a building's or a unit's
/// side, contact or such that a later line there sets again: only the last one counts.
/// </summary>
bool isSetAgain(const ScriptDeed& deed, const ScriptDeed& part);

/// <summary>
/// Whether <paramref name="one"/> and <paramref name="other"/> set one thing to two values, so that the one done last
/// counts: the mission's result, a unit's side, a timer. Not where both turn it between the same values, once each: then the
/// time counts, as with two alarms that start one sound.
/// </summary>
bool undoEachOther(const ScriptDeed& one, const ScriptDeed& other);

/// <summary>
/// Where in a pass of another script the deeds go that only one has. It has a place for them before its own checks, right
/// after its clock, and one at the pass's end.
/// </summary>
struct ScriptOrder
{
    /// <summary>
    /// Those for the end: before the checks, one that came ahead of them would undo what they do, or they would ask for
    /// what a check says for this pass alone.
    /// </summary>
    std::vector<const ScriptDeed*> last;
    /// <summary>Those of them that undo there what came after them.</summary>
    std::vector<const ScriptDeed*> misplaced;
    /// <summary>False for a script whose functions do more than a script could.</summary>
    bool isWhole = true;
};

/// <summary>
/// The order of the deeds of a pass of <paramref name="first"/> that have one of <paramref name="carried"/>, their lines,
/// among those of <paramref name="second"/>. <paramref name="isScratch"/>: whether a variable keeps nothing for another
/// deed.
/// </summary>
ScriptOrder orderOfCarried(const std::vector<ScriptDeed>& first, const std::vector<ScriptDeed>& second,
                           const std::set<size_t>& carried, const std::function<bool(std::string_view)>& isScratch);
