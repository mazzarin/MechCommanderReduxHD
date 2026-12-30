#pragma once

// Port-only (Redux HD; the workspace's SPEC-mission-files.md): a mission as its map maker writes it, by hand, with an
// assistant or in the map editor: data\missions\NAME.mission.json, the text the mission's files are built from. Here it is
// as plain values, read from its text with every mistake and its line, and written over the text it came from. What
// it says of the map (a building of that type stands there) is the map editor's to check. Only the standard library
// and JSON for Modern C++: the map editor builds it (MCEditor.vcxproj), and mc_tests tests it on every platform.

#include "lib/MCJsonText.h"
#include "lib/MCOptionalRef.h"
#include "mission/MCDropZone.h"
#include "mission/MCMissionEvents.h"
#include "mission/MCMissionForce.h"
#include "mission/MCMissionOrders.h"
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
    /// <summary>Won and lost by the mission's events alone; lost, undecided, once its time is up.</summary>
    ByEvents = 12,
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
    inline constexpr std::array<std::string_view, 13> Objectives = {
        "destroy all enemies", "destroy units",     "destroy buildings", "guard units",    "guard buildings",
        "capture units",       "capture buildings", "move to area",      "hold buildings", "destroy enemies",
        "let no enemy leave",  "guard force",       "decided by events"};
    /// <summary>The force an objective guards: the team's own, a solo mission's allies, or its enemies.</summary>
    inline constexpr std::array<std::string_view, 3> Forces = {"own", "allies", "enemies"};
    /// <summary>Who an objective brings to its area.</summary>
    inline constexpr std::array<std::string_view, 3> Movers = {"one unit", "all units", "all allies"};
    /// <summary>When a unit that only a script brings in comes in.</summary>
    inline constexpr std::string_view Never = "never";
    /// <summary>Of a unit that stands on the map and does nothing until an event wakes it.</summary>
    inline constexpr std::string_view Asleep = "asleep";

    /// <summary>When a unit comes in (MCUnitEntry), as the text says it.</summary>
    inline std::string EntryText(int32_t entry)
    {
        return entry == MCUnitEntry::OutOfPlay ? std::string(Never)
               : entry == MCUnitEntry::Asleep  ? std::string(Asleep)
                                               : MCUnitEntryTimeText(entry);
    }
}

/// <summary>What a mission's text may hold.</summary>
namespace MCMissionLimit
{
    /// <summary>The most an engage radius given as a number is.</summary>
    inline constexpr int32_t EngageMost = 10000;
    /// <summary>The least a unit follows an enemy, in metres: 1998's scripts take no less.</summary>
    inline constexpr int32_t ChaseLeast = 275;
    inline constexpr int32_t TargetValue = 10000;
    inline constexpr size_t Name = 40;
    /// <summary>A unit's file's name: the most the game reads of one (MCLogisticsScenario's ObjectProfile).</summary>
    inline constexpr size_t UnitFile = 8;
    /// <summary>The most of a number of a type of the game's (object2.pak).</summary>
    inline constexpr int32_t GameType = 9999;
    inline constexpr size_t Title = 128;
    /// <summary>A match map's description, and one of a briefing's texts, in characters.</summary>
    inline constexpr size_t Description = 1000;
    inline constexpr size_t Briefing = 30000;
    /// <summary>An objective's text: the longest of the campaigns' own (1998's editor took 40 letters).</summary>
    inline constexpr size_t Objective = 44;
    /// <summary>The animations of the type that has the most, the HPG.</summary>
    inline constexpr int32_t Animations = 8;
    /// <summary>The most of a part a building's salvage gives: what the game's count holds.</summary>
    inline constexpr int32_t Salvage = 255;
    /// <summary>A side's objectives, and a mission's: a match's two sides share the game's.</summary>
    inline constexpr size_t Objectives = 8;
    /// <summary>An objective's targets: what the script library's own list holds.</summary>
    inline constexpr size_t Targets = 10;
    /// <summary>The most of a force an objective counts: every unit a side may have.</summary>
    inline constexpr int32_t ForceUnits = 384;
    /// <summary>A side's groups of units, and the units of one (network/MCMapUnits.h).</summary>
    inline constexpr int32_t Groups = 32;
    inline constexpr int32_t UnitsInGroup = 12;
    inline constexpr int32_t MusicTracks = 5;
    inline constexpr int32_t Trains = 4;
    inline constexpr size_t TrainCars = 64;
    /// <summary>The furthest from the middle a map goes, in the game's own units (240 tiles of 128).</summary>
    inline constexpr int32_t FromMiddle = 15360;
    /// <summary>How far from the middle of its cell a unit's MCUnitShift can have it: the map editor shows it at most 8 cells away.</summary>
    inline constexpr int32_t Shift = 400;
    /// <summary>How far from a drop zone's first unit another can be.</summary>
    inline constexpr int32_t FromFirst = 5000;
    inline constexpr int32_t Rotation = 360;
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
    /// <summary>1998's editor let a solo mission have it, and a match 990; the game takes it for both (the Starbase).</summary>
    inline constexpr int32_t DropWeight = 1200;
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

/// <summary>What the player reads before the mission, by the names the map editor's Player Briefing box gives it.</summary>
struct MCMissionBriefing
{
    /// <summary>A match's team's own title; none for the mission's.</summary>
    std::optional<std::string> Title;
    std::string Objectives;
    std::string Description;
    std::string TacticalWarnings;
    std::string TacticalNotices;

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
    /// <summary>
    /// The mission's script says nothing of it: it is as the game has it, a turret the enemy's. A solo mission's.
    /// </summary>
    bool IsLeftAlone = false;
    /// <summary>What a player who points at it reads, in place of its type's name; empty for that.</summary>
    std::string Label;
    /// <summary>Which of its type's animations it plays from the start, from 1; 0 for none.</summary>
    int32_t Animation = 0;

    bool operator==(const MCMissionBuilding&) const = default;
};

/// <summary>
/// How far a unit is from the middle of its cell (x to the east, y to the north, in the game's units: a cell is 128/3), and
/// how many degrees it's turned from the way it faces. 1998's campaigns have units between cells, and several at one place.
/// </summary>
struct MCUnitShift
{
    int32_t X = 0;
    int32_t Y = 0;
    int32_t Rotation = 0;

    bool operator==(const MCUnitShift&) const = default;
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
    /// <summary>
    /// A solo mission's: whether it is the player's, and waits asleep until a script of the map maker's own gives it to them.
    /// </summary>
    bool JoinsPlayer = false;
    /// <summary>
    /// The percentage of itself left at which it goes to a repair bay of its side, and then on with its orders; 0 for
    /// never.
    /// </summary>
    int32_t RepairsAt = 0;
    /// <summary>Whether it prefers the enemy that most units of its side fire at.</summary>
    bool FocusFire = false;
    /// <summary>
    /// The map maker's own script it runs in place of its orders, a file of data\missions\warriors without its ".abl"; none
    /// for its orders.
    /// </summary>
    std::string Script;
    /// <summary>
    /// The game's files it is made of in place of its type's and its pilot's, as "PM207360" and "PMW00057": 1998's campaigns
    /// have units and pilots the map editor doesn't offer. Empty for the type's and the pilot's own.
    /// </summary>
    std::string UnitFile;
    std::string PilotFile;
    /// <summary>The number of the game's type whose body it has, where that isn't its type's; 0 for its type's.</summary>
    int32_t Body = 0;
    /// <summary>
    /// A solo mission's: the group of its side it is in and its place there, both from 1, by which the map maker's own
    /// scripts know it; 0 for the map editor's choice.
    /// </summary>
    int32_t Group = 0;
    int32_t PlaceInGroup = 0;
    /// <summary>A solo mission's: where it is from the middle of its cell.</summary>
    MCUnitShift Shift;
    MCMissionOrders Orders;
    /// <summary>What it does next, one after the other; after the last it attacks from where it stands.</summary>
    std::vector<MCMissionOrders> Then;

    bool operator==(const MCMissionUnitSource&) const = default;
};

/// <summary>The files of the game's train cars. As a mission starts, the game stops at a car of any other.</summary>
inline constexpr std::array<std::string_view, 7> MCTrainCarFiles = {"engine",   "trainone", "traintwo", "trainthr",
                                                                    "trainfor", "trainfiv", "trainsix"};
/// <summary>The ways of a train's first car, along its track. The game stops at any other.</summary>
inline constexpr std::array<int32_t, 4> MCTrainWays = {45, -45, 135, -135};

/// <summary>Whether <paramref name="file"/> is one of the game's train cars', in any case.</summary>
bool MCIsTrainCarFile(std::string_view file);
/// <summary>Whether <paramref name="file"/> is the engine's, the only car that pulls, in any case.</summary>
bool MCIsTrainEngineFile(std::string_view file);

/// <summary>
/// What is wrong with <paramref name="joining"/> units that join a player who has <paramref name="dropZones"/> drop zones;
/// none when the game takes them all.
/// </summary>
std::optional<std::string> MCJoiningMistake(int64_t joining, size_t dropZones);

/// <summary>
/// A car of a train of 1998's campaigns, where the map's track is, in the game's own units. The game drives a train by the
/// mission's script alone.
/// </summary>
struct MCMissionTrainCar
{
    /// <summary>Its file, "engine".</summary>
    std::string File;
    /// <summary>The train it's part of, from 1.</summary>
    int32_t Train = 1;
    int32_t X = 0;
    int32_t Y = 0;
    /// <summary>In degrees.</summary>
    int32_t Rotation = 0;

    bool operator==(const MCMissionTrainCar&) const = default;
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
    /// <summary>
    /// Whether the map's own script decides one that events decide, so none of them has to. A solo mission's then does all
    /// of it, also its failure when the time ends, and the mission's end when it fails.
    /// </summary>
    bool IsByScript = false;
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

/// <summary>Where a lance comes in: the place of its first unit, and how the four stand.</summary>
struct MCMissionDropZone
{
    MCMapCell At;
    MCDropZoneFormation Formation;

    bool operator==(const MCMissionDropZone&) const = default;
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
    /// <summary>The game's music track it plays; 0 for the usual one.</summary>
    int32_t MusicTrack = 0;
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
    std::array<std::vector<MCMissionDropZone>, 2> DropZones;
    std::vector<MCMissionBuilding> Buildings;
    std::vector<MCMissionUnitSource> Units;
    /// <summary>A solo mission's trains: their cars, from each engine back.</summary>
    std::vector<MCMissionTrainCar> TrainCars;
    std::array<std::vector<MCMissionObjective>, 2> Objectives;
    /// <summary>In the order they're looked at (mission/MCMissionEvents.h).</summary>
    std::vector<MCMissionEvent> Events;
    /// <summary>Extraction Markers no objective's area has: an area's own stands at its place.</summary>
    std::vector<MCMapCell> Markers;

    bool operator==(const MCMissionSource&) const = default;

    MCOptionalRef<const MCMissionBuilding> FindBuilding(std::string_view name) const;
    /// <summary>Whether an objective is to capture the building <paramref name="name"/>.</summary>
    bool IsToCapture(std::string_view name) const;
    /// <summary>
    /// Whether the building <paramref name="name"/> is one the events take (MCBuildingsTaken), or that a unit's orders wait
    /// to see captured.
    /// </summary>
    bool IsTaken(std::string_view name) const;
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
/// Reads the <paramref name="text"/> of a mission the editor kept as it was being made: its values are looked at, but not
/// whether they go together, as orders whose target is gone yet, or an objective without one.
/// </summary>
MCMissionReading MCReadUnfinishedMission(std::string_view text);

/// <summary>
/// <paramref name="mission"/>'s text, written over <paramref name="old"/>, the text it had: only what changed is
/// changed. A new text without one, or over one with mistakes.
/// </summary>
std::string MCMissionText(const MCMissionSource& mission, std::string_view old = {});

/// <summary>The one of <paramref name="words"/> nearest to <paramref name="typed"/>, if one is near enough to be meant.</summary>
std::optional<std::string_view> MCNearestWord(std::string_view typed, const std::vector<std::string_view>& words);
