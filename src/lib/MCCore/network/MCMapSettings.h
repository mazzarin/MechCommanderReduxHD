#pragma once

// Port-only (Redux HD; the workspace's SPEC-editor.md, "The mission's settings"): a match map's own settings, as every
// game reads them when a room loads the map (MCRoomModel::LoadMission, a guest's too) or a launcher's match starts on it
// (MPBeginConfiguredMatch): its mission's own time of day, weather and time limit (its [Environment] and [Objectives]
// TimeLeft, which the data check has made the same in every game), what they need of every game (MCEnvironmentNeeds),
// and its room packet's starting values for MATCH OPTIONS (network/MCMapPacket.h's [MatchOptions]), which the host's
// options take when it picks the map.

#include "mission/MCMissionScripts.h"
#include "network/MCMPGameConfiguration.h"

#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <string_view>

class MCFitIniFile;

/// <summary>
/// How a map's mission's files are opened to read: a file and the game path to open into it, MCFile::Open's result
/// returned. None: MCFile::Open itself, the game's thread's (the maps' look off it brings its own: MCMatchMapCatalogue).
/// </summary>
using MCMissionFileOpener = std::function<int32_t(MCFitIniFile& file, const std::string& path)>;

/// <summary>A map's starting values for MATCH OPTIONS' rule rows (its room packet's [MatchOptions]).</summary>
struct MCMapOptions
{
    /// <summary>The MCMatchRule bits the rows it starts cover (MPMatchOptionRules); none: it starts none.</summary>
    uint32_t Set = 0;
    /// <summary>Of <see cref="Set"/>, those it starts on (as MCMatchOptions::Rules has them: NoSensors for SENSORS OFF).</summary>
    uint32_t Rules = 0;

    bool operator==(const MCMapOptions&) const = default;
};

/// <summary>What a map's mission sets for itself, as its battle plays it.</summary>
struct MCMissionSettings
{
    /// <summary>Its own weather (MCWeather::Read: clear without one).</summary>
    MCWeatherKind Weather{};
    /// <summary>Its own time of day (MCSceneLights::ReadTimeOfDay: day without one).</summary>
    MCTimeOfDay TimeOfDay{};
    /// <summary>Its time limit in seconds (MCScenario::TimeLimit, [Objectives] TimeLeft); none for none.</summary>
    std::optional<uint32_t> Seconds;
    /// <summary>
    /// Port-only (Redux HD): whether a computer unit's pilot (a part not marked PlayerPart) has orders: a section in the
    /// brain parameter file its [Warriors] block names, which the game has (MCMissionHasUnitOrders).
    /// </summary>
    bool UnitOrders = false;

    bool operator==(const MCMissionSettings&) const = default;
};

/// <summary>What a room's map says of itself, as every game in the room read it (MCMultiPlayer::RoomMap).</summary>
struct MCRoomMap
{
    /// <summary>Its room packet's file name, without folder or extension; empty: no map.</summary>
    std::string Packet;
    /// <summary>Its mission's own settings; none where this game couldn't read its mission.</summary>
    std::optional<MCMissionSettings> Own;
    /// <summary>Its starting values for MATCH OPTIONS.</summary>
    MCMapOptions Options;
    /// <summary>What of its scripts would end every game as the match loads; none when they let it start.</summary>
    std::optional<MCScriptFault> Fault;
};

/// <summary>
/// <see cref="MCRoomMap::Fault"/> of the map whose mission is <paramref name="mission"/> and which needs
/// <paramref name="needs"/> of every game (MCMatchFeature): its units' scripts count where the match has its units.
/// </summary>
std::optional<MCScriptFault> MCMapScriptFault(std::string_view mission, uint32_t needs);

/// <summary><paramref name="fault"/> as a room and the log say it: "This map's script ...".</summary>
std::string MCMapScriptFaultText(const MCScriptFault& fault);

/// <summary>
/// The starting values of room packet <paramref name="facts"/>' [MatchOptions] (network/MCMapPacket.h's keys, each read
/// as its launcher flag is, MPReadMatchOption), for the map <paramref name="map"/> (named in the log); none without the
/// block. A value its flag doesn't take is logged and left to the host.
/// </summary>
MCMapOptions MCReadMapOptions(MCFitIniFile& facts, std::string_view map);

/// <summary>
/// What mission file <paramref name="mission"/> sets for itself (its [Environment] and [Objectives] TimeLeft, and
/// whether its computer units have orders, their file opened by <paramref name="open"/>).
/// </summary>
MCMissionSettings MCMissionSettingsOf(MCFitIniFile& mission, const MCMissionFileOpener& open = nullptr);

/// <summary>
/// Port-only (Redux HD): whether mission file <paramref name="mission"/>'s computer units have orders: a pilot of one of
/// its parts not marked PlayerPart has a section (Warrior&lt;n&gt;) in the brain parameter file its [Warriors] block
/// names (in WarriorPath, opened by <paramref name="open"/>), which the game has. Never fatal, unlike
/// MCReadComputerUnits: a part or key the mission lacks is passed over.
/// </summary>
bool MCMissionHasUnitOrders(MCFitIniFile& mission, const MCMissionFileOpener& open = nullptr);

/// <summary>
/// What mission <paramref name="mission"/> (its name, as a room packet's MissionName gives it: data/missions/NAME.fit)
/// sets for itself, its files opened by <paramref name="open"/>; none where it can't be read.
/// </summary>
std::optional<MCMissionSettings> MCReadMissionSettings(std::string_view mission,
                                                       const MCMissionFileOpener& open = nullptr);

/// <summary>
/// What a map set as <paramref name="own"/> needs of every game (MCEnvironmentNeeds: rain or snow, night), beside its
/// room packet's <paramref name="packetNeeds"/> (MCMatchFeature bits); port-only (Redux HD): with its computer units
/// (MCMatchFeature::ComputerUnits; not a co-op room's, whose mission plays as single player's) having orders,
/// MCMatchFeature::UnitOrders.
/// </summary>
uint32_t MCNeedsOf(const MCMissionSettings& own, uint32_t packetNeeds);

/// <summary>
/// Port-only (Redux HD): how many turrets the map of mission file <paramref name="mission"/> has, as a match's roster
/// numbers them (MCMultiPlayer::AddToTurretRoster): its [TerrainSystem] map's .obj, each object of the class its type has
/// in its [ObjectSystem] file. 0 where one of them can't be read, which the battle's load tells of. The game's thread's.
/// </summary>
int32_t MCTurretsOnMap(MCFitIniFile& mission);

/// <summary>
/// Port-only (Redux HD): MCMatchFeature::ManyTurrets where the map of mission <paramref name="mission"/> (its name) has
/// more turrets than 1998's messages number and its room packet's <paramref name="packetNeeds"/> don't say so, as a map
/// made with 1998's editor can't: its match stopped as it loaded. Asked once, as a room or a launcher's match takes the
/// map: a packet that says so has nothing counted.
/// </summary>
uint32_t MCTurretNeedsOf(std::string_view mission, uint32_t packetNeeds);

/// <summary>
/// <paramref name="own"/> (the host's own match options) with the rows <paramref name="map"/> starts in its values, but
/// those of <paramref name="keep"/> (MCMatchRule bits: a launcher's flags given) kept; the weather and time of day are
/// the host's.
/// </summary>
MCMatchOptions MCMapOptionsOver(const MCMatchOptions& own, const MCMapOptions& map, uint32_t keep = 0);

/// <summary>A time limit of <paramref name="seconds"/> as the room shows it ("20:00"); empty for none.</summary>
std::string MCTimeLimitText(std::optional<uint32_t> seconds);
