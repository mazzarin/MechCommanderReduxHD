#pragma once

// Port-only (Redux HD; the workspace's SPEC-mission-files.md): a mission as its map maker writes it, by hand, with an
// assistant or in the map editor: data\missions\NAME.mission.json, the text the mission's files are built from. Here it is
// as plain values, read from its text with every mistake and its line, and written over the text it came from. What
// it says of the map (a building of that type stands there) is the map editor's to check. Only the standard library
// and JSON for Modern C++: the map editor builds it (MCEditor.vcxproj), and mc_tests tests it on every platform.

#include "lib/MCJsonText.h"
#include "lib/MCOptionalRef.h"
#include "mission/MCMissionForce.h"
#include "network/MCMapPacket.h"
#include "network/MCMapUnits.h"

#include <array>
#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

/// <summary>What a mission's file is called after its map: NAME.mission.json.</summary>
inline constexpr std::string_view MCMissionSourceSuffix = ".mission.json";
/// <summary>The format this build writes, and the latest it reads.</summary>
inline constexpr int32_t MCMissionFormat = 1;

/// <summary>The kinds of mission, by <see cref="MCMissionWords::Kinds"/>.</summary>
enum class MCMissionKind : int32_t
{
    Match = 0,
    Solo = 1,
};

/// <summary>
/// A unit's orders, in the order of the map editor's brains and its Orders list; the last two are Redux HD's own, which
/// no brain of 1998's has (mission/MCOrdersScript.h).
/// </summary>
enum class MCUnitOrder : int32_t
{
    Attack = 0,
    Sentry = 1,
    Guard = 2,
    GoTo = 3,
    PatrolLoop = 4,
    PatrolLinear = 5,
    DestroyStructure = 6,
    DestroyUnit = 7,
    Ambush = 8,
    Escort = 9,
    None = 10,
    Withdraw = 11,
    /// <summary>From the first again.</summary>
    StartOver = 12,
};

/// <summary>
/// What a team is to do, in the order of the map editor's list: 1998's eight kinds, then those Redux HD's editor adds.
/// </summary>
enum class MCObjectiveKind : int32_t
{
    DestroyAll = 0,
    DestroyUnits = 1,
    DestroyBuildings = 2,
    GuardUnits = 3,
    GuardBuildings = 4,
    CaptureUnits = 5,
    CaptureBuildings = 6,
    MoveToArea = 7,
    /// <summary>The buildings are the team's when its enemies are all dead or the time is up.</summary>
    HoldBuildings = 8,
    /// <summary>So many enemies, or those of a type.</summary>
    DestroyEnemies = 9,
    /// <summary>Lost once so many enemies have withdrawn.</summary>
    KeepEnemies = 10,
    /// <summary>Lost once fewer of a whole force are left than must be.</summary>
    GuardForce = 11,
};

/// <summary>Whether an objective of the kind names units, buildings or either as its targets.</summary>
constexpr bool MCObjectiveHasUnits(MCObjectiveKind kind)
{
    return kind == MCObjectiveKind::DestroyUnits || kind == MCObjectiveKind::GuardUnits ||
           kind == MCObjectiveKind::CaptureUnits;
}

constexpr bool MCObjectiveHasBuildings(MCObjectiveKind kind)
{
    return kind == MCObjectiveKind::DestroyBuildings || kind == MCObjectiveKind::GuardBuildings ||
           kind == MCObjectiveKind::CaptureBuildings || kind == MCObjectiveKind::HoldBuildings;
}

constexpr bool MCObjectiveHasTargets(MCObjectiveKind kind)
{
    return MCObjectiveHasUnits(kind) || MCObjectiveHasBuildings(kind);
}

/// <summary>Whether the kind may be about a type of unit: so many of the enemies, or of a force.</summary>
constexpr bool MCObjectiveHasType(MCObjectiveKind kind)
{
    return kind == MCObjectiveKind::DestroyEnemies || kind == MCObjectiveKind::GuardForce;
}

constexpr bool MCObjectiveHasNumber(MCObjectiveKind kind)
{
    return MCObjectiveHasTargets(kind) || MCObjectiveHasType(kind) || kind == MCObjectiveKind::KeepEnemies;
}

/// <summary>
/// Whether units that withdrew may count: of a force, whose count the game's scripts have. One unit's own status
/// doesn't say it has left.
/// </summary>
constexpr bool MCObjectiveMayCountWithdrawn(MCObjectiveKind kind)
{
    return kind == MCObjectiveKind::DestroyAll || MCObjectiveHasType(kind);
}

/// <summary>The force an objective guards, by <see cref="MCMissionWords::Forces"/>.</summary>
namespace MCObjectiveForce
{
    inline constexpr int32_t Own = 0;
    inline constexpr int32_t Allies = 1;
    inline constexpr int32_t Enemies = 2;
}

/// <summary>Who an objective brings to its area, by <see cref="MCMissionWords::Movers"/>.</summary>
namespace MCObjectiveMover
{
    inline constexpr int32_t OneUnit = 0;
    inline constexpr int32_t AllUnits = 1;
    inline constexpr int32_t AllAllies = 2;
}

/// <summary>The words a mission's text says its choices in: the map editor's own, in lower case, by their values.</summary>
namespace MCMissionWords
{
    inline constexpr std::array<std::string_view, 2> Kinds = {"match", "solo"};
    inline constexpr std::array<std::string_view, 3> TimesOfDay = {"day", "dusk", "night"};
    inline constexpr std::array<std::string_view, 6> Weathers = {"clear",      "rain", "downpour",
                                                                 "light snow", "snow", "blizzard"};
    /// <summary>By MCMapSide.</summary>
    inline constexpr std::array<std::string_view, 4> MatchSides = {"neutral", "team 2", "team 1", "third side"};
    inline constexpr std::array<std::string_view, 3> SoloSides = {"neutral", "enemy", "allied"};
    inline constexpr std::array<std::string_view, 2> Teams = {"team 1", "team 2"};
    inline constexpr std::array<std::string_view, 3> ThirdSideFights = {"both teams", "alongside team 1",
                                                                        "alongside team 2"};
    inline constexpr std::array<std::string_view, 2> TechnologyBases = {"inner sphere", "clan"};
    inline constexpr std::array<std::string_view, 5> Pilots = {"vehicle crew", "green", "regular", "veteran", "elite"};
    /// <summary>By the map editor's paint schemes (PaintSchemeNames).</summary>
    inline constexpr std::array<std::string_view, 19> Colors = {
        "red/white", "white/red",  "gold/navy",    "orange/gold", "tan/gold",     "black/red", "black/white",
        "gray/blue", "gray/red",   "black/yellow", "copper/gray", "copper/black", "navy/red",  "navy/gold",
        "tan/gray",  "tan/copper", "red/gray",     "red/yellow",  "yellow/black"};
    inline constexpr std::array<std::string_view, 13> Orders = {
        "attack",       "sentry", "guard",  "go to", "patrol loop", "patrol linear", "destroy structure",
        "destroy unit", "ambush", "escort", "none",  "withdraw",    "start over"};
    inline constexpr std::array<std::string_view, 4> Engages = {"zero", "short", "medium", "long"};
    inline constexpr std::array<std::string_view, 2> Speeds = {"walk", "run"};
    /// <summary>
    /// By the game's own numbers (OConst.abi's TACTIC_ constants). EB-170 fixed: 1998's editor wrote a tactic's place in
    /// a shorter list of its own, so its "Attack Rear" (5) was the game's death from above.
    /// </summary>
    inline constexpr std::array<std::string_view, 21> Tactics = {
        "default",          "attack rear",  "joust",        "hit and run",    "swarm",
        "death from above", "ram at times", "ram",          "fire from long", "fire from medium",
        "fire from short",  "no pursuit",   "stop to fire", "run away",       "circle",
        "flank left",       "flank right",  "call strike",  "close in",       "deploy elementals",
        "hold and fire"};
    /// <summary>
    /// The way a unit faces on the screen, along the map's tiles, by the map editor's frames: a quarter turn each, from 45
    /// degrees.
    /// </summary>
    inline constexpr std::array<std::string_view, 4> Facings = {"southeast", "northeast", "northwest", "southwest"};
    /// <summary>The side of a unit, from the way it faces, on round by its right (MCEscortDirection).</summary>
    inline constexpr std::array<std::string_view, 8> Directions = {"ahead",  "ahead right", "right", "behind right",
                                                                   "behind", "behind left", "left",  "ahead left"};
    inline constexpr std::array<std::string_view, 12> Objectives = {
        "destroy all enemies", "destroy units",   "destroy buildings",  "guard units",
        "guard buildings",     "capture units",   "capture buildings",  "move to area",
        "hold buildings",      "destroy enemies", "let no enemy leave", "guard force"};
    /// <summary>The force an objective guards: the team's own, a solo mission's allies, or its enemies.</summary>
    inline constexpr std::array<std::string_view, 3> Forces = {"own", "allies", "enemies"};
    /// <summary>Who an objective brings to its area.</summary>
    inline constexpr std::array<std::string_view, 3> Movers = {"one unit", "all units", "all allies"};
    /// <summary>When a unit that only a script brings in comes in.</summary>
    inline constexpr std::string_view Never = "never";
}

/// <summary>What a mission's text may hold.</summary>
namespace MCMissionLimit
{
    /// <summary>The engage radius of each of <see cref="MCMissionWords::Engages"/>, and the most a number gives.</summary>
    inline constexpr std::array<int32_t, 4> EngageRadii = {0, 150, 350, 650};
    inline constexpr int32_t EngageMost = 10000;
    inline constexpr size_t Name = 40;
    inline constexpr size_t Title = 128;
    /// <summary>A match map's description, and one of a briefing's texts, in characters.</summary>
    inline constexpr size_t Description = 1000;
    inline constexpr size_t Briefing = 30000;
    inline constexpr size_t Objective = 40;
    /// <summary>The most of a part a building's salvage gives: what the game's count holds.</summary>
    inline constexpr int32_t Salvage = 255;
    /// <summary>A side's objectives, and a mission's: a match's two sides share the game's.</summary>
    inline constexpr size_t Objectives = 8;
    /// <summary>An objective's targets: what the script library's own list holds.</summary>
    inline constexpr size_t Targets = 10;
    /// <summary>The most of a force an objective counts: every unit a side may have.</summary>
    inline constexpr int32_t ForceUnits = 384;
    inline constexpr size_t Path = 16;
    /// <summary>A unit's orders, one after the other.</summary>
    inline constexpr size_t Orders = 16;
    inline constexpr int32_t Rounds = 999;
    inline constexpr int32_t Percent = 99;
    inline constexpr size_t DropZones = 3;
    inline constexpr size_t Markers = 100;
    inline constexpr int32_t Strikes = 5;
    inline constexpr int32_t ResourcePoints = 9'999'999;
    inline constexpr int32_t DropWeightLeast = 5;
    inline constexpr int32_t DropWeightMatch = 990;
    inline constexpr int32_t DropWeightSolo = 1200;
    /// <summary>The least and the most a time limit is, when there is one.</summary>
    inline constexpr int32_t TimeLimitMinutesLeast = 3;
    inline constexpr int32_t ObjectiveMinutesLeast = 1;
    inline constexpr int32_t TimeLimitMinutes = 999;
    inline constexpr int32_t DelaySeconds = 9999;
    /// <summary>The largest map's cells a side (240 tiles of 3).</summary>
    inline constexpr int32_t Cells = 720;
    /// <summary>The largest area to move to, in metres.</summary>
    inline constexpr int32_t AreaRadius = 5000;
}

/// <summary>A map cell: its column and row, from 0, three to a tile.</summary>
struct MCMapCell
{
    int32_t Col = 0;
    int32_t Row = 0;

    bool operator==(const MCMapCell&) const = default;
};

/// <summary>What the player reads before the mission.</summary>
struct MCMissionBriefing
{
    /// <summary>A match's team's own title; none for the mission's.</summary>
    std::optional<std::string> Title;
    std::string Dispatch;
    std::string FireSupport;
    std::string TacticalNotice;
    std::string Closing;

    bool operator==(const MCMissionBriefing&) const = default;
};

/// <summary>A team's supplies and briefing, or a solo mission's player's.</summary>
struct MCMissionTeam
{
    int32_t ResourcePoints = 100'000;
    int32_t DropWeight = 990;
    int32_t SmallArtillery = 0;
    int32_t LargeArtillery = 0;
    int32_t SensorProbes = 0;
    /// <summary>A solo mission's alone.</summary>
    int32_t CameraDrones = 0;
    MCMissionBriefing Briefing;

    bool operator==(const MCMissionTeam&) const = default;
};

/// <summary>A building with a part in the mission: a side, buildings it controls, or someone's target.</summary>
struct MCMissionBuilding
{
    std::string Name;
    std::string Type;
    MCMapCell At;
    /// <summary>Its side; none for its control's, or neutral without one.</summary>
    std::optional<int32_t> Side;
    /// <summary>The names of the buildings it controls.</summary>
    std::vector<std::string> Controls;
    /// <summary>A solo mission's: the parts its capture gives, and how many of each.</summary>
    std::vector<MCNamedCount> Salvage;

    bool operator==(const MCMissionBuilding&) const = default;
};

/// <summary>
/// The side of the unit it follows that an escort keeps to, as its ready-made script takes it: in degrees from the way that
/// unit faces, on by its left. EB-171 fixed: 1998's editor listed North to Northwest and wrote the place in the list, 0 to 7: whichever a
/// map maker chose, the escort kept straight ahead. The number stays what the maps have, so they play as they did.
/// </summary>
namespace MCEscortDirection
{
    /// <summary>The side (MCMissionWords::Directions) nearest <paramref name="degrees"/>.</summary>
    int32_t Of(int32_t degrees);
    /// <summary>The degrees of <paramref name="direction"/>.</summary>
    int32_t Degrees(int32_t direction);
}

/// <summary>What ends an order before it ends by itself: the first of these that happens. Zero and empty for none.</summary>
struct MCOrderEnd
{
    /// <summary>The seconds since the order began.</summary>
    int32_t Seconds = 0;
    /// <summary>The unit is hit.</summary>
    bool Hit = false;
    /// <summary>An enemy is this near the unit, in metres.</summary>
    int32_t EnemyWithin = 0;
    /// <summary>The unit is damaged to this percentage of itself.</summary>
    int32_t DamagedTo = 0;
    /// <summary>The name of a building or unit that is destroyed, and of one that is captured.</summary>
    std::string Destroyed;
    std::string Captured;
    /// <summary>A wall or bridge that is destroyed, in place of a building or unit.</summary>
    std::optional<MCMapCell> WallDestroyed;

    bool operator==(const MCOrderEnd&) const = default;
};

/// <summary>What a unit is to do.</summary>
struct MCMissionOrders
{
    MCUnitOrder Do = MCUnitOrder::Attack;
    /// <summary>How near an enemy draws it, in metres, and how it goes about it (MCMissionWords::Tactics).</summary>
    int32_t Engage = MCMissionLimit::EngageRadii[1];
    int32_t Tactic = 0;
    bool Run = false;
    /// <summary>
    /// For orders that move: whether it fires as it goes, and the seconds it waits first (from the mission's start, or
    /// from the end of the order before).
    /// </summary>
    bool MoveAndFire = false;
    int32_t Delay = 0;
    std::vector<MCMapCell> Path;
    /// <summary>The name of the building or unit the orders are about, or the wall or bridge.</summary>
    std::string Target;
    std::optional<MCMapCell> Wall;
    /// <summary>The side of the unit it escorts that it keeps to (MCMissionWords::Directions).</summary>
    int32_t Direction = 0;
    /// <summary>How many times a patrol goes round, or there and back; 0 for without end.</summary>
    int32_t Rounds = 0;
    MCOrderEnd Until;

    bool operator==(const MCMissionOrders&) const = default;

    /// <summary>Whether they end, so a unit goes on to those after them.</summary>
    bool Ends() const;
};

/// <summary>A unit the computer controls.</summary>
struct MCMissionUnitSource
{
    std::string Name;
    /// <summary>Its type, a 'Mech's with its variant: "Mad Cat A".</summary>
    std::string Type;
    MCMapCell At;
    int32_t Side = MCMapSide::Team2;
    /// <summary>The way it faces (MCMissionWords::Facings).</summary>
    int32_t Facing = 0;
    /// <summary>Its pilot's skill (MCMissionWords::Pilots) and its colors; none for the map editor's choice.</summary>
    std::optional<int32_t> Pilot;
    std::optional<int32_t> Color;
    /// <summary>Its own equipment (mission/MCUnitEquipment.h); none for its variant's.</summary>
    std::optional<std::vector<MCNamedCount>> Equipment;
    /// <summary>When it comes in (MCUnitEntry).</summary>
    int32_t Entry = MCUnitEntry::InPlay;
    MCMissionOrders Orders;
    /// <summary>What it does next, one after the other; after the last it attacks from where it stands.</summary>
    std::vector<MCMissionOrders> Then;

    bool operator==(const MCMissionUnitSource&) const = default;
};

/// <summary>
/// What a team is to do to win. What wins by being done (destroy, capture, hold, move) is lost when its time is up; what
/// wins by lasting (guard, let no enemy leave) is won then.
/// </summary>
struct MCMissionObjective
{
    MCObjectiveKind Do = MCObjectiveKind::DestroyAll;
    /// <summary>What the player reads; empty for the map editor's words for it.</summary>
    std::string Description;
    /// <summary>The names of the units or buildings it's about.</summary>
    std::vector<std::string> Targets;
    /// <summary>
    /// How many of its targets, of the enemies or of the force: to destroy or capture, to keep, or to leave before it's
    /// lost. 0 for all of them (for enemies leaving, one).
    /// </summary>
    int32_t Number = 0;
    /// <summary>The type of unit it counts, a 'Mech's without its variant ("Mad Cat"); empty for any.</summary>
    std::string Type;
    /// <summary>The force it guards (MCMissionWords::Forces).</summary>
    int32_t Force = MCObjectiveForce::Own;
    /// <summary>Whether a unit that withdrew counts as a destroyed one.</summary>
    bool WithdrawnCount = false;
    /// <summary>The area to move to, its radius in metres, and who must be in it (MCMissionWords::Movers).</summary>
    std::optional<MCMapCell> At;
    int32_t Radius = 75;
    int32_t Who = MCObjectiveMover::OneUnit;
    /// <summary>Whether no enemy may be within twice the radius of it.</summary>
    bool ClearOfEnemies = false;
    /// <summary>
    /// Whether the text says "enemies allowed", the first word for both of these. EB-173 fixed: it said the opposite of
    /// what the script does: all units there, and no enemy near. A text that has it means what it did.
    /// </summary>
    bool SaysEnemiesAllowed = false;
    /// <summary>In seconds from the mission's start; 0 for none.</summary>
    int32_t TimeLimit = 0;
    /// <summary>The resource points it earns.</summary>
    int32_t Reward = 0;
    bool Primary = true;
    bool Marker = false;
    /// <summary>
    /// Whether it waits for the one above it: what is done counts only once that one is won or lost, and what is guarded
    /// is guarded until then.
    /// </summary>
    bool AfterPrevious = false;
    /// <summary>Whether a secondary one is lost once the primary ones are won, so the mission ends there.</summary>
    bool EndsWithPrimaries = false;

    bool operator==(const MCMissionObjective&) const = default;
};

/// <summary>A mission as its text says it. A solo mission has one team: the first of each two.</summary>
struct MCMissionSource
{
    MCMissionKind Kind = MCMissionKind::Match;
    std::string Title;
    /// <summary>A match map's text for its players.</summary>
    std::string Description;
    /// <summary>By their words' places (MCMissionWords).</summary>
    int32_t TimeOfDay = 0;
    int32_t Weather = 0;
    /// <summary>In seconds; 0 for none.</summary>
    int32_t TimeLimit = 0;
    /// <summary>A solo mission's (MCMissionWords::TechnologyBases).</summary>
    int32_t TechnologyBase = 0;
    /// <summary>What a solo mission's player starts with, and can buy.</summary>
    MCMissionForce Force;
    MCMissionShop Shop;
    std::array<MCMissionTeam, 2> Teams;
    /// <summary>A match map's third side: its name, and what it fights (MCMissionWords::ThirdSideFights).</summary>
    std::string ThirdSide = "Renegades";
    int32_t ThirdSideFights = 0;
    std::vector<MCMapOptionValue> MatchOptions;
    std::array<std::vector<MCMapCell>, 2> DropZones;
    std::vector<MCMissionBuilding> Buildings;
    std::vector<MCMissionUnitSource> Units;
    std::array<std::vector<MCMissionObjective>, 2> Objectives;
    /// <summary>Extraction Markers no objective's area has: an area's own stands at its place.</summary>
    std::vector<MCMapCell> Markers;

    bool operator==(const MCMissionSource&) const = default;

    MCOptionalRef<const MCMissionBuilding> FindBuilding(std::string_view name) const;
    MCOptionalRef<const MCMissionUnitSource> FindUnit(std::string_view name) const;
};

/// <summary>A mission's text, read.</summary>
struct MCMissionReading
{
    /// <summary>What it says; with a mistake, only what was read before and around it.</summary>
    MCMissionSource Mission;
    /// <summary>Every mistake, from the top down; none when the text is right.</summary>
    std::vector<MCTextMistake> Mistakes;
    /// <summary>Where each value stands, by its names down from the top: "units/guard 1/orders/target".</summary>
    std::map<std::string, MCTextPlace, std::less<>> Places;

    /// <summary>The place of <paramref name="path"/>, or of the nearest thing it's in that the text has.</summary>
    MCTextPlace PlaceOf(std::string_view path) const;
};

/// <summary>Reads a mission's <paramref name="text"/>.</summary>
MCMissionReading MCReadMission(std::string_view text);

/// <summary>
/// <paramref name="mission"/>'s text, written over <paramref name="old"/>, the text it had: only what changed is
/// changed. A new text without one, or over one with mistakes.
/// </summary>
std::string MCMissionText(const MCMissionSource& mission, std::string_view old = {});

/// <summary>The one of <paramref name="words"/> nearest to <paramref name="typed"/>, if one is near enough to be meant.</summary>
std::optional<std::string_view> MCNearestWord(std::string_view typed, const std::vector<std::string_view>& words);
