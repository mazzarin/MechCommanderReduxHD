#pragma once

#include <array>
#include <format>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "EditorMap.h"
#include "MissionReadBack.h"
#include "MissionScriptMeaning.h"
#include "MissionScriptText.h"
#include "MissionStock.h"
#include "MultiMap.h"
#include "network/MCMapUnits.h"

class GuardBrain;
class MoverObject;
class Objective;
class MissionText;

// Port-only (Redux HD): how a finished mission is read back (MissionReadBack.h), whichever kind it is of: its ground's
// buildings, its units and its objectives, from its .fit and its script. What a match's files have besides is in
// MissionReadBack.cpp, and what a single-player mission's have in SoloReadBack.cpp.

/// <summary>The lines of a script that a note each quotes; of more, one note says how many there are.</summary>
inline constexpr size_t LINES_QUOTED = 20;
/// <summary>The units or buildings that a note each names; of more, one note names the first.</summary>
inline constexpr size_t PIECES_NAMED = 3;
/// <summary>The longest line a note quotes.</summary>
inline constexpr size_t MOST_QUOTED = 120;
/// <summary>The most notes a map gets; of more, one says how many there are.</summary>
inline constexpr size_t MOST_NOTES = 200;
inline constexpr size_t TEAMS = 2;
/// <summary>The most units a mission has that are read: far past a map's.</summary>
inline constexpr int32_t MOST_UNITS = 1000;
/// <summary>The most objectives a mission has that are read.</summary>
inline constexpr int32_t MOST_OBJECTIVES = 32;
inline constexpr int32_t SECONDS_A_MINUTE = 60;

/// <summary>Where the units' orders are.</summary>
inline constexpr std::string_view WARRIORS_FOLDER = "data\\missions\\warriors\\";
/// <summary>Where the units' files are, those of a mission's own among them.</summary>
inline constexpr std::string_view PROFILES_FOLDER = "data\\missions\\profiles\\";
inline constexpr std::string_view FIT_EXTENSION = ".fit";
inline constexpr std::string_view SCRIPT_EXTENSION = ".abl";
inline constexpr std::string_view OBJECTIVES_BLOCK = "Objectives";
inline constexpr std::string_view CAMPAIGN_BLOCK = "Campaign";
inline constexpr std::string_view TEAMS_BLOCK = "Teams";
inline constexpr std::string_view WARRIORS_BLOCK = "Warriors";
inline constexpr std::string_view PARTS_BLOCK = "Parts";
inline constexpr std::string_view ENVIRONMENT_BLOCK = "Environment";
inline constexpr std::string_view MULTIPLAYER_BLOCK = "Multiplayer";
inline constexpr std::string_view POINTS_BLOCK = "ResourcePoints";
inline constexpr std::string_view MUSIC_BLOCK = "Music";

/// <summary>What a team is called in a script (FitAblObjectives.cpp).</summary>
struct TeamWords
{
    int32_t side;
    std::string_view force;
    std::string_view enemyForce;
    /// <summary>The flag that all its enemy's units are dead.</summary>
    std::string_view enemyDead;
    std::string_view sideWord;
    /// <summary>Its .fit blocks and keys.</summary>
    std::string_view artilleryBlock;
    std::string_view briefingKey;
};

inline constexpr std::array<TeamWords, TEAMS> TEAM_WORDS = {{
    {.side = MCMapSide::Team1,
     .force = "player_force",
     .enemyForce = "clan_force",
     .enemyDead = "clanforcedead",
     .sideWord = "inner_sphere",
     .artilleryBlock = "ISArtillery",
     .briefingKey = "ISBriefingFile"},
    {.side = MCMapSide::Team2,
     .force = "clan_force",
     .enemyForce = "player_force",
     .enemyDead = "playerforcedead",
     .sideWord = "clan",
     .artilleryBlock = "ClanArtillery",
     .briefingKey = "ClanBriefingFile"},
}};

/// <summary>A building the script names, or gives a side.</summary>
struct FoundBuilding
{
    /// <summary>What the script calls it, as written; empty for one it only has the number of.</summary>
    std::string name;
    EditorObject* object = nullptr;
    /// <summary>The side the script puts it on, and the one it says that is ("...Alignment = CLAN;").</summary>
    std::optional<int32_t> side;
    std::optional<int32_t> alignment;
    /// <summary>What it controls, in the script's order.</summary>
    std::vector<EditorObject*> controlled;
    /// <summary>Its name for a player and its animation (EditorObject::label, animation).</summary>
    std::string label;
    int32_t animation = 0;
    /// <summary>The parts it gives whoever captures it (EditorObject::salvage).</summary>
    std::vector<MCNamedCount> salvage;
};

/// <summary>What a check of an objective asks.</summary>
struct FoundAction
{
    MCObjectiveKind kind = MCObjectiveKind::DestroyAll;
    EditorObject* target = nullptr;
    /// <summary>The units of an enemy's group, a solo mission's.</summary>
    std::vector<EditorObject*> group;
    /// <summary>An area's centre and radius.</summary>
    int32_t x = 0;
    int32_t y = 0;
    int32_t radius = 0;
    /// <summary>Whether all units must be there, and no enemy near.</summary>
    bool allUnits = false;
    bool clearOfEnemies = false;
    /// <summary>How many enemies, 0 for all of them, and whether those that withdrew count.</summary>
    int32_t number = 0;
    bool withdrawnCount = false;
    bool afterPrevious = false;
    /// <summary>Its own time limit in seconds, 0 for none.</summary>
    int32_t timeLimit = 0;
};

/// <summary>The values a script has set by one of its lines: "x = 44680;", "aPoint[0] = 128;".</summary>
struct ScriptValues
{
    std::optional<int32_t> x;
    std::array<std::optional<int32_t>, 3> point;
};

/// <summary>The name of the script the settings <paramref name="fit"/> of the mission <paramref name="mission"/> give.</summary>
std::string scriptOf(const FitText& fit, const std::string& mission);

/// <summary>The packets of a saved game or a room file, unpacked; none without the file.</summary>
std::vector<std::string> savePacketsOf(const GameFileReader& read, std::string_view file);

/// <summary>
/// The mission of <paramref name="finished"/>, a campaign's or a solo one's, put on <paramref name="map"/>:
/// <see cref="readMissionBack"/>. <paramref name="fit"/> is its .fit's text.
/// </summary>
MissionReadBack readSoloMission(SingleMap& map, DaoDatabase& database, const FinishedMap& finished,
                                const GameFileReader& read, std::string_view fit);

/// <summary>Reads a finished map's mission onto its ground: <see cref="readMissionBack"/>.</summary>
class MissionReader
{
public:
    MissionReader(const MissionReader&) = delete;
    MissionReader& operator=(const MissionReader&) = delete;

protected:
    MissionReader(EditorMap& map, DaoDatabase& database, const FinishedMap& finished, const GameFileReader& read,
                  std::string_view fit);
    virtual ~MissionReader() = default;

    /// <summary>The words of a mission's text for <paramref name="side"/>: "team 1"; "the player" of a solo mission.</summary>
    std::string_view sideName(int32_t side) const;

    /// <summary>The same in a sentence: "the third side".</summary>
    std::string sideInSentence(int32_t side) const;

    /// <summary>A file's text (Windows-1252, one letter a byte) in a note, cut where it is too long.</summary>
    static std::string inQuotes(std::string_view text);

    static std::string counted(size_t count, std::string_view one, std::string_view many);

    template <typename... Values> void note(std::format_string<Values...> text, Values&&... values)
    {
        std::string said = std::format(text, std::forward<Values>(values)...);

        // A team's name, "team 1", may come first.
        if (!said.empty() && said.front() >= 'a' && said.front() <= 'z')
        {
            said.front() = static_cast<char>(said.front() - 'a' + 'A');
        }

        if (std::ranges::contains(_result.Notes, said))
        {
            return;
        }

        if (_result.Notes.size() >= MOST_NOTES)
        {
            _notesLeftOut++;
            return;
        }

        _result.Notes.push_back(std::move(said));
    }

    /// <summary>
    /// <paramref name="text"/>, in Windows-1252, up to the <paramref name="most"/> letters a mission's text takes; a note
    /// where there are more.
    /// </summary>
    std::string cut(std::string text, size_t most, std::string_view what);

    void cut(CString& text, size_t most, std::string_view what);

    void noteUnreadFiles();

    /// <summary>
    /// The .fit's <paramref name="key"/>, from <paramref name="least"/> to <paramref name="most"/>; a note where it isn't.
    /// </summary>
    int32_t limited(int32_t value, int32_t least, int32_t most, std::string_view what);

    /// <summary>
    /// A time limit of <paramref name="seconds"/> as a mission's text takes it, from <paramref name="leastMinutes"/>
    /// on: to the second up to 99:59, and past that in whole minutes. A note where it isn't one.
    /// </summary>
    int32_t timeKept(int32_t seconds, int32_t leastMinutes, std::string_view what);

    void readEnvironment(MCMissionSource& mission);

    MCMapCell cellAt(int32_t x, int32_t y) const;

    /// <summary>The cell of a place in map units; none off the ground.</summary>
    std::optional<MCMapCell> groundAt(double x, double y) const;

    /// <summary>A place of <paramref name="block"/>; none off the ground.</summary>
    std::optional<MCMapCell> placeIn(const std::string& block) const;

    /// <summary>A number of <paramref name="block"/>, <paramref name="start"/> for one it hasn't.</summary>
    double numberIn(const std::string& block, std::string_view key, size_t unit, double start);

    /// <summary>
    /// How many times the size of the editor's the square of <paramref name="block"/>'s units is, if it goes
    /// <paramref name="way"/>.
    /// </summary>
    std::optional<double> spacingOf(const std::string& block, size_t way);

    /// <summary>
    /// The way the square of <paramref name="block"/>'s units goes; notes in <paramref name="isExact"/> one the editor
    /// hasn't.
    /// </summary>
    int32_t squareIn(const std::string& block, bool& isExact);

    /// <summary>Whether the places and ways of a mission's drop zones are ones the editor has.</summary>
    struct ZonesLike
    {
        bool hasPlaces = true;
        bool hasDirections = true;
        /// <summary>No further away than the text of a mission takes.</summary>
        bool areNear = true;
        bool areWhole = true;
    };

    /// <summary>
    /// How the units of a solo mission's drop zone <paramref name="block"/>, on <paramref name="cell"/>, stand and how many
    /// it takes, as they are; notes in <paramref name="like"/> what it has that the editor hasn't.
    /// </summary>
    MCDropZoneFormation soloZoneIn(const std::string& block, const MCMapCell& cell, ZonesLike& like);

    /// <summary>
    /// The way <paramref name="block"/>'s units face, the first's; notes in <paramref name="isExact"/> units that face
    /// another, or between two.
    /// </summary>
    int32_t facingIn(const std::string& block, bool& isExact);

    /// <summary>
    /// The markers of the ground, the areas' flags too: with its area read, a flag isn't a marker of the mission's own
    /// (missionOf).
    /// </summary>
    void readFlags(MCMissionSource& mission) const;

    /// <summary>
    /// The drop zones of <paramref name="teams"/> teams: the first three are team 1's, the rest team 2's. With them what
    /// music the mission has.
    /// </summary>
    void readDropZones(MCMissionSource& mission, size_t teams);

    /// <summary>
    /// The briefing in the file the .fit names by <paramref name="key"/>, <paramref name="whose"/>, onto the map.
    /// </summary>
    void readBriefing(MissionText& text, std::string_view key, std::string_view whose);

    /// <summary>
    /// Whether a briefing is laid out as the map editor lays one out (MissionText::write), line by line: MissionText::read
    /// takes the lines between its texts and each text's codes for granted, whatever they say.
    /// </summary>
    static bool isEditorsBriefing(const std::string& text);

    /// <summary>
    /// A briefing the map maker laid out: its title, and what stands under each of the heads that a save writes, but for the
    /// lines a save writes around it (the CLASSIFIED head, the rules, the fire support, END DISPATCH).
    /// </summary>
    /// <returns>Whether it has the fire support's head, after the objectives; else they have all the text.</returns>
    static bool readPlainBriefing(MissionText& text, const std::string& plain);

    /// <summary>
    /// A briefing's text without the codes of its look: "%n" is a line break, and "%c", "%fs", "%fc6" and "%t12" (as wide
    /// as they are) say how it is set.
    /// </summary>
    static std::string plainText(std::string_view text);

    /// <summary>The mission's units, from its .fit's [Parts], with their orders.</summary>
    void readUnits();

    /// <summary>Whether <paramref name="part"/> is a unit to put on the map: not one whose place the player's own takes.</summary>
    virtual bool isOnMap(int32_t /*part*/) const { return true; }

    /// <summary>What a mission of this kind says of unit <paramref name="part"/> besides, onto <paramref name="unit"/>.</summary>
    virtual void readMore(MoverObject& /*unit*/, int32_t /*part*/) {}
    /// <summary>
    /// The part whose unit the game puts in the place of <paramref name="part"/>: of those that join the player, another's
    /// (MCJoiningPlaces).
    /// </summary>
    virtual int32_t unitInPlaceOf(int32_t part) const { return part; }

    /// <summary>Says which units are beside the places the map gives them: another is there, or none can stand there.</summary>
    void notePutBeside();
    void noteShownAsOthers();

    /// <summary>
    /// The orders of <paramref name="units"/>, null for one that isn't on the map, from the file the mission's .fit names.
    /// </summary>
    void readAllOrders(const std::vector<MoverObject*>& units);

    /// <summary>
    /// The parts of the orders' file <paramref name="text"/> about each unit, "[Warrior3]" and "[Warrior3Cell0]", as files
    /// of their own: the reading of one looks through all it is given for each value.
    /// </summary>
    static std::map<int32_t, std::string> ordersByUnit(const std::string& text);

    /// <summary>
    /// Reads each unit's group and place in it, "[Commander2Group:0] l[12] Mates = 1, 2, 0, ...": a script numbers the
    /// units by them.
    /// </summary>
    void readGroups(size_t units);

    /// <summary>
    /// Reads when the script brings units in, by their numbers: "objectCreate(676); UnitsIn_180 = TRUE;" for those
    /// that come in after three minutes.
    /// </summary>
    void readEntries();

    MoverObject* readUnit(int32_t part);

    /// <summary>
    /// The unit of a profile of the mission's own, "x3k09ab1", by its file: which it is, and its equipment. None for one
    /// of the game's, and for a file no save writes. Units with the same equipment have the same file, read once.
    /// </summary>
    std::optional<UnitOfProfile> equippedUnitOf(const std::string& profile);
    /// <summary>
    /// The profile the editor has a picture of for the unit of <paramref name="profile"/>, one it doesn't offer ("PM207360"
    /// is shown as PM207300); none for a file the game hasn't, or one like nothing the editor has.
    /// </summary>
    std::optional<std::string> shownAs(const std::string& profile);

    std::optional<UnitOfProfile> readEquippedUnit(const std::string& profile);
    /// <summary>The text of the file of <paramref name="profile"/>, read once.</summary>
    const std::optional<std::string>& profileText(const std::string& profile);

    /// <summary>Whether <paramref name="profile"/> is a 'Mech's or a vehicle's of the game's, by its first letters.</summary>
    static bool isGameProfile(std::string_view profile);

    /// <summary>
    /// A unit of <paramref name="profile"/>: "PM207100" is a mech, its type and variant (1 A, 4 W, 3 J), "PV21300" a
    /// vehicle.
    /// </summary>
    std::unique_ptr<MoverObject> unitOf(const std::string& profile, const MCMapCell& cell, const std::string& block);

    int32_t sideOfTeam(int32_t team) const;

    /// <summary>The pilot of warrior <paramref name="warrior"/>, "PMW00025": its number in the editor's database.</summary>
    void readPilot(MoverObject& unit, int32_t warrior);
    /// <summary>Whether the pilots of two files fight alike.</summary>
    bool hasSameSkills(const std::string& profile, const std::string& other) const;

    /// <summary>
    /// When unit <paramref name="part"/>, not in play from the start, comes in: the time the script's own check has, or
    /// none, when the map maker's script brings it in.
    /// </summary>
    int32_t entryOf(int32_t part) const;

    void readOrders(MoverObject& unit, const std::string& text, int32_t warrior);

    /// <summary>The building a guard has by its number in the map's file; the orders' own reading counts as a save does.</summary>
    void findGuarded(GuardBrain& guard, int32_t warrior);

    /// <summary>Says what of the mission put on the map its text doesn't have.</summary>
    void checkKept();
    void noteSidesLost();

    /// <summary>
    /// The building the script means by number <paramref name="partId"/>: the one the game gives it, or the one the 1998
    /// editor did where the game has none of it, or another (findNumbersByCell).
    /// </summary>
    EditorObject* meantBy(int32_t partId) const;

    /// <summary>The building the map editor numbers <paramref name="partId"/>: it counts a tile's buildings by their cells.</summary>
    EditorObject* structureByCell(int32_t partId) const;

    /// <summary>
    /// Finds whether the script counts a tile's buildings by their cells, as the 1998 editor did, where the map's file has
    /// them in another order: the names it made up ("Perimeter_Alarm_016260003") are then those of other kinds of
    /// buildings than the game gives their numbers. The map maker meant the buildings of the names' kinds (BaseAssa's
    /// Perimeter Alarm, which the game takes for a tree).
    /// </summary>
    void findNumbersByCell();

    /// <summary>The building of number <paramref name="partId"/> (meantBy), with a note where the game has none of it.</summary>
    EditorObject* objectOf(int32_t partId);

    /// <summary>
    /// The number a script calls a building by: the number itself, or its place, a block, a vertex and a number on it
    /// (getTerrainObjectPartId). None for another value; no building's for a place off the map.
    /// </summary>
    std::optional<int32_t> partIdOf(std::string_view said) const;

    /// <summary>
    /// The building a script means by <paramref name="said"/> (partIdOf). None for another value; null where none stands.
    /// </summary>
    std::optional<EditorObject*> buildingOf(std::string_view said);

    /// <summary>The script's first time through, its "function init".</summary>
    std::span<const ScriptLine> linesOfInit() const;

    /// <summary>
    /// Reads the script's first time through (its "function init"): the buildings it names, their sides, and what each
    /// control has.
    /// </summary>
    void readBuildings();

    /// <summary>"Turret_Control_012273000 = 44680;".</summary>
    bool readName(const ScriptLine& line, std::string& control);

    /// <summary>The place of <paramref name="object"/> among the buildings the script speaks of, where it is put.</summary>
    size_t buildingAt(EditorObject& object);

    /// <summary>
    /// Whether the script has named <paramref name="object"/>, or said its side, apart from the control that has it. What it
    /// shows is no sign of that: a turret of a control may have a name for the player too.
    /// </summary>
    bool isOnItsOwn(const EditorObject& object) const;

    FoundBuilding* named(const std::string& name);

    bool isName(const std::string& word) const { return _names.contains(word) || _gone.contains(word); }

    /// <summary>
    /// "objectChangeSides(Turret_Control_012273000,CLAN);", "Turret_Control_012273000Alignment = CLAN;", and for what
    /// the control named last has, "objectChangeSides(44688,CLAN);".
    /// </summary>
    bool readSide(const ScriptLine& line, const std::string& control);

    /// <summary>
    /// Gives <paramref name="object"/> to the control named last, if it can have it, and the side the script puts it on.
    /// </summary>
    void linkOrGive(const ScriptLine& line, const std::string& control, EditorObject& object, int32_t side);

    /// <summary>
    /// "setBuildingName(Aux_Power,857);", a building's name, and "setAnimation(216752,0,1);", its animation, where the
    /// editor can write them.
    /// </summary>
    bool readLook(const ScriptLine& line);
    /// <summary>Reads "setSalvage(Warehouse,130,4);": a part, by the game's number for it, and how many.</summary>
    bool readSalvage(const ScriptLine& line);
    /// <summary>The building that <paramref name="said"/> is about, a name of the script's or its number; none for neither.</summary>
    EditorObject* buildingSaid(const std::string& said);
    /// <summary>The name a mission's text has for the part <paramref name="number"/>; none for one it can't have.</summary>
    std::optional<std::string> partNameOf(int32_t number);
    MissionStock& stock() { return _stock.has_value() ? *_stock : _stock.emplace(); }

    /// <summary>
    /// The names in the map maker's own words, the mission's file's (MCBuildingLabels), by the numbers the game gives the
    /// buildings.
    /// </summary>
    void readLabels();

    /// <summary>
    /// "setObjectivePos(0,-3265.0,3905.0,0.0);", an objective's marker, and "Obj_0_Action_2_Success = TRUE;", one of its
    /// actions that is done from the start.
    /// </summary>
    void readMarker(const ScriptLine& line);

    /// <summary>What each power station has: "if (isdead(Power_Station_005200000)) then setObjectActive(44680,FALSE);".</summary>
    void readStations(const std::vector<ScriptCheck>& checks);

    void readStation(FoundBuilding& station, const ScriptCheck& check);

    /// <summary>Whether the map editor made a building's name up: its type and nine digits.</summary>
    static bool isMadeName(std::string_view name);

    /// <summary>
    /// Whether a name the map editor made up is one it makes for a building as <paramref name="object"/> is.
    /// </summary>
    static bool isOfKind(const std::string& name, const EditorObject& object);

    /// <summary>
    /// Says so when the script's name for <paramref name="building"/> is of another kind than the building's own, so that
    /// the map editor can't give it the part the script does.
    /// </summary>
    void checkKind(const FoundBuilding& building);

    /// <summary>Puts the buildings' names, sides and links on the map.</summary>
    void placeBuildings();

    static std::string placeName(const MCMapCell& cell) { return std::format("[{}, {}]", cell.Col, cell.Row); }

    static std::string placeName(const EditorObject& object);

    /// <summary>
    /// Whether the mission read has the side of <paramref name="object"/>: its own, or that of what controls it.
    /// </summary>
    bool hasSide(const EditorObject& object) const;

    /// <summary>
    /// Says which controls lost what they control: one is known by its cell, and another building may have that.
    /// </summary>
    void noteLostLinks();

    /// <summary>
    /// Says which controls, bays and turrets of the ground the script says nothing of: a save writes every one's part.
    /// </summary>
    /// <summary>
    /// Notes that <paramref name="line"/> <paramref name="does"/> ("uses") a building that isn't on the map. A solo mission's
    /// walls are such, and its own part keeps the lines about them.
    /// </summary>
    void noteNotThere(const ScriptLine& line, std::string_view does);
    /// <summary>The buildings with a part in most scripts that this one doesn't name.</summary>
    std::vector<EditorObject*> buildingsUnnamed() const;
    void noteUnnamed();

    /// <summary>What a script's messages make of an objective.</summary>
    enum class Outcome
    {
        /// <summary>None of them says: it is one of its buildings'.</summary>
        Unsaid,
        Won,
        Lost,
        /// <summary>Neither, or both.</summary>
        Unknown
    };

    /// <summary>Whether <paramref name="checks"/> of <paramref name="script"/> do no more than decide an objective.</summary>
    virtual bool onlyDecide(const MissionScript& script, const std::vector<ScriptCheck>& checks) const = 0;
    /// <summary>What <paramref name="checks"/>, which only decide, make of objective <paramref name="objective"/>.</summary>
    virtual Outcome outcomeOf(const std::vector<ScriptCheck>& checks, int32_t objective) const = 0;

    /// <summary>
    /// The script's check of objective <paramref name="objective"/>, while it isn't decided: the one that decides it, else
    /// the first.
    /// </summary>
    const ScriptCheck* checkOf(const MissionScript& script, const std::vector<ScriptCheck>& checks,
                               int32_t objective) const;

    void readObjectives(const std::vector<ScriptCheck>& checks);

    /// <summary>What to have in the place of objective <paramref name="objective"/>, which didn't read; null to leave it out.</summary>
    virtual std::unique_ptr<Objective> unreadObjective(int32_t objective);

    /// <summary>
    /// Reads what else the mission has of <paramref name="objective"/>, its number <paramref name="number"/>, which the
    /// script decides in <paramref name="check"/>, if it does.
    /// </summary>
    virtual void readMore(Objective& /*objective*/, int32_t /*number*/, MCOptionalRef<const ScriptCheck> /*check*/) {}

    /// <summary>
    /// Says that the marker of objective <paramref name="number"/> is at <paramref name="asked"/>, where a save has it at
    /// <paramref name="target"/>, its first.
    /// </summary>
    virtual void moveMarker(int32_t number, const MCMapCell& asked, const MCMapCell& target);

    /// <summary>
    /// The objective <paramref name="check"/> resolves; null when it does something else, which
    /// <see cref="_notUnderstood"/> then says.
    /// </summary>
    std::unique_ptr<Objective> readObjective(const ScriptCheck& check, size_t team, int32_t number, bool hasPrevious);

    /// <summary>"x = 44680;", "x = getTerrainObjectPartID(26,326);", "aPoint[0] = 128;".</summary>
    bool readValue(std::string_view text, ScriptValues& values);

    /// <summary>
    /// A check of what is left of one without its first condition: "(isDead(x)))then" is "if(isDead(x))then", and of two
    /// or more, "(...)and(...))then", "if((...)and(...))then".
    /// </summary>
    static std::string withoutParentheses(const std::string& rest);

    /// <summary>
    /// The time limit of its own by which <paramref name="ends"/>, the check at the end of an objective, asks for the
    /// time, "gametime>600": in seconds, and the check is made the one without, "gettimeleft==0.0". 0 for one without.
    /// </summary>
    static int32_t takeTimeLimit(std::string& ends);

    /// <summary>
    /// What a check of <paramref name="team"/>'s objective <paramref name="objective"/> asks: a condition, what it does,
    /// and "else" the one it fails by; none for any the map editor doesn't write.
    /// </summary>
    std::optional<FoundAction> actionOf(const ScriptCheck& check, const ScriptValues& values, const TeamWords& team,
                                        int32_t objective, bool hasPrevious);

    bool isAreaAsked(std::string_view asks, std::string_view fails, const ScriptValues& values, const TeamWords& team,
                     FoundAction& action) const;

    /// <summary>What a team has to keep to the end: a building that stands, or enemies that don't leave.</summary>
    bool isKeepingAsked(std::string_view asks, const ScriptValues& values, const TeamWords& team, FoundAction& action);

    /// <summary>Whether the enemy's force is asked for: all of it dead, or so many, with those that withdrew or without.</summary>
    static bool isForceAsked(std::string_view asks, const TeamWords& team, FoundAction& action);
    /// <summary>
    /// Whether it asks for an enemy's group to be destroyed or captured, by "ClanStar(2)": in the editor, its units by name.
    /// </summary>
    bool isGroupAsked(std::string_view asks, std::string_view fails, const TeamWords& team, FoundAction& action) const;
    /// <summary>The units on the map of the enemy's group <paramref name="group"/>; none when one of them isn't there.</summary>
    std::vector<EditorObject*> unitsOfGroup(int32_t group) const;
    /// <summary>How many units each of the enemy's groups has.</summary>
    std::map<int32_t, int32_t> enemyGroups() const;
    /// <summary>What <paramref name="actions"/> are about, their buildings or their groups' units, one after the other.</summary>
    static std::vector<EditorObject*> targetsOf(const std::vector<FoundAction>& actions);

    /// <summary>Takes how many enemies <paramref name="said"/> says; false for more or fewer than a mission's text can.</summary>
    static bool takeNumber(std::string_view said, FoundAction& action);

    bool isBuildingAsked(std::string_view asks, std::string_view fails, const ScriptValues& values,
                         const TeamWords& team, FoundAction& action);

    /// <summary>Makes <paramref name="action"/> about the building the lines before it name; false where none is there.</summary>
    bool aimAtBuilding(const ScriptValues& values, FoundAction& action);

    /// <summary>The objective of <paramref name="actions"/>, with its marker if the script places it there.</summary>
    std::unique_ptr<Objective> objectiveOf(const std::vector<FoundAction>& actions, size_t team, int32_t number);

    /// <summary><paramref name="numbers"/> with <paramref name="script"/>'s checks of the objectives that aren't read.</summary>
    ScriptNumbers withLeftOut(ScriptNumbers numbers, const MissionScript& script) const;

    ScriptNumbers ownNumbers();

    /// <summary>An objective of the mission's in a script's meaning, "1.2" for team 1's second.</summary>
    static std::string objectiveName(size_t team, size_t place);

    /// <summary>The cell of a place, or the place itself when it isn't the one a save writes of its cell.</summary>
    std::string placeOnGround(int32_t x, int32_t y) const;

    /// <summary>
    /// What a line does in a map maker's words, ", which fails team 1's objective 2"; empty for one that says it. A solo
    /// mission has no teams.
    /// </summary>
    std::string explained(const std::string& deed) const;

    /// <summary>The check a line is in, ", under "if (isdead(x)) then""; empty for one in none.</summary>
    static std::string whereOf(const ScriptDifference& difference, const MissionScript& script);

    /// <summary>Adds the lines of <paramref name="deed"/> and what is in it, each once.</summary>
    static void addLines(const ScriptDeed& deed, const ScriptDifference& difference,
                         std::map<size_t, std::pair<const ScriptDeed*, const ScriptDifference*>>& lines);

    /// <summary>Says which of the script's lines the map maker wrote: what they do isn't in the mission.</summary>
    void noteOwnLines(const std::vector<ScriptDifference>& differences);

    /// <summary>Whether a line is about a building that isn't there.</summary>
    bool isOfGone(const std::string& deed) const;

    /// <summary>Says which checks ask for something else in <paramref name="written"/>, a save's script.</summary>
    void noteChanged(const std::vector<ScriptChange>& changed, const MissionScript& written);

    /// <summary>Says which lines a save writes in another order.</summary>
    void noteMoved(const std::vector<ScriptDifference>& moved);

    /// <summary>
    /// Says which functions of the map maker's own part the script doesn't call as a save's script does: that calls each one
    /// the part has.
    /// </summary>
    void noteOwnCalls();

    /// <summary>Whether <paramref name="difference"/> is in a note of its own (<see cref="_noted"/>).</summary>
    bool isNoted(const ScriptDifference& difference) const;

    /// <summary>
    /// Adds what is in <paramref name="deed"/> to <paramref name="deciding"/> where it meets or fails an objective or
    /// brings a unit in, and counts the rest in <paramref name="plain"/>.
    /// </summary>
    void addInside(const ScriptDeed& deed, std::vector<ScriptDifference>& deciding, size_t& plain) const;

    /// <summary>Says what <paramref name="written"/>, a save's script, does that the map's doesn't.</summary>
    void noteAdded(std::vector<ScriptDifference> differences, const MissionScript& written);

    /// <summary><paramref name="deed"/> with "#" for each building.</summary>
    static std::string withoutBuildings(const std::string& deed);

    /// <summary>Whether a line is about one of the ground's buildings the script says nothing of, which have a note.</summary>
    bool isOfUnnamed(const ScriptDeed& deed) const;

    /// <summary>How a line ends that sets a flag.</summary>
    static constexpr std::string_view FLAG_SET = "=true";
    /// <summary>How a script asks whether the time is up, and the check an objective fails by then.</summary>
    static constexpr std::string_view TIME_IS_UP = "gettimeleft==0.0";
    static constexpr std::string_view TIME_OUT = "if(gettimeleft==0.0)then";
    /// <summary>How it asks whether the building it named last is destroyed.</summary>
    static constexpr std::string_view IS_DEAD = "if(isdead(x))then";
    /// <summary>How the names of the game's profiles start.</summary>
    static constexpr size_t PROFILE_PREFIX_SIZE = 2;
    static constexpr std::string_view MECH_PREFIX = "pm";
    static constexpr std::string_view VEHICLE_PREFIX = "pv";

    EditorMap& _map;
    DaoDatabase& _database;
    const FinishedMap& _finished;
    const GameFileReader& _read;
    /// <summary>The mission's file: its text, which the caller has, and its values.</summary>
    std::string_view _fitText;
    FitText _fit;
    /// <summary>The file of the units' orders.</summary>
    FitText _orders{{}};
    /// <summary>The name of the file of the units' orders; empty for a mission without one.</summary>
    std::string _ordersFile;

    /// <summary>The game's units and parts, once a unit has equipment of its own.</summary>
    std::optional<MissionStock> _stock;
    /// <summary>The units of the mission's own profiles, by their names in lower case; none for one that doesn't read.</summary>
    std::map<std::string, std::optional<UnitOfProfile>> _equipped;
    /// <summary>The text of each profile's file asked for (<see cref="profileText"/>).</summary>
    std::map<std::string, std::optional<std::string>> _profileTexts;
    MissionScript _script;
    MissionReadBack _result;
    /// <summary>The buildings, in the script's order, and the place in it of each it names.</summary>
    std::vector<FoundBuilding> _buildings;
    std::map<std::string, size_t> _names;
    std::map<const EditorObject*, size_t> _places;
    /// <summary>Whether the script counts a tile's buildings by their cells (findNumbersByCell).</summary>
    bool _isByCell = false;
    /// <summary>The names of those not on the ground.</summary>
    std::set<std::string> _gone;
    /// <summary>The objectives' markers, by their numbers; those that go on an objective are taken out.</summary>
    std::map<int32_t, MCMapCell> _markers;
    /// <summary>The objectives' actions that are done from the start, "obj_1_action_1_success": their markers.</summary>
    std::set<std::string> _doneAtStart;
    /// <summary>How many of each team's objectives are primary, and are on the map.</summary>
    std::array<int32_t, TEAMS> _primaries = {};

    std::array<size_t, TEAMS> _put = {};

    /// <summary>By the script's number for it, each objective as it is in the mission, "1.2"; empty for one left out.</summary>
    std::vector<std::string> _objectives;
    /// <summary>The buildings on the ground the script says nothing of, by their numbers.</summary>
    std::set<int32_t> _unnamed;
    /// <summary>What lines of the scripts do that is in a note of its own, as their meaning says it, or what they set.</summary>
    std::set<std::pair<std::string, std::string>> _noted;
    /// <summary>Why the last objective wasn't read.</summary>
    std::string _notUnderstood;
    /// <summary>Each unit's group and place in it, and the time the script brings each in at, by its number.</summary>
    std::vector<MCUnitSlot> _slots;
    std::map<int32_t, int32_t> _entries;
    /// <summary>The brains that aren't the map editor's, and how many units have each.</summary>
    std::map<std::string, size_t> _ownBrains;
    size_t _unitsMoved = 0;
    /// <summary>How many have a place or a direction that isn't a whole number.</summary>
    size_t _unitsWithDecimals = 0;

    /// <summary>A unit put beside its place in the map's files.</summary>
    struct PutBeside
    {
        std::string unit;
        std::string from;
        std::string to;
    };

    std::vector<PutBeside> _putBeside;

    /// <summary>A unit the editor has no picture of, and the type it's shown as.</summary>
    struct ShownAs
    {
        std::string unit;
        std::string type;
    };

    std::vector<ShownAs> _shownAsOthers;
    size_t _notesLeftOut = 0;
};
