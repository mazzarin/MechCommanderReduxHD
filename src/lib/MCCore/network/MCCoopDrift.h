#pragma once

// Port-only (Redux HD; the workspace's SPEC-coop.md, "Drift"): that every game of a co-op mission shows the same. Every
// few seconds (MCCoopDigestSeconds), with its world-state update, the host's game sends a digest (XXH3) of each unit's
// state, in the match's roster order and then the mission's train cars (no mover, so in no roster), and of the
// objectives (MCMPMessageType::CoopDigest). A guest's game, a moment behind, looks for each in its own state over the
// next MCCoopMatchSeconds: the units it doesn't find in two digests running it asks for (CoopDrift), noting the
// mission's first drift in its report, and the host's game resends those units in full (CoopUnits), and the objectives
// in its effects message when they differ. A unit's state here is what both games hold alike: its status, presence,
// side, damage and its pilot's status and wounds (a mover's place and orders go in the match's own updates; a train
// car's place goes in its resend). The messages are built and read here, apart from the game, so the tests take them apart;
// MCCoopStateOf and MCCoopSetState are the game's side.

#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <vector>

class MCMover;
class MCTrainCar;

/// <summary>Port-only (Redux HD): how often, in the mission's seconds, a co-op host's game sends its digest.</summary>
inline constexpr float MCCoopDigestSeconds = 4.0f;

/// <summary>
/// Port-only (Redux HD): how long, in the mission's seconds, a co-op guest's game looks for the host's digest in its own
/// state: the host's updates reach it a moment late (their period, half a second, and the network's).
/// </summary>
inline constexpr float MCCoopMatchSeconds = 2.0f;

/// <summary>Port-only (Redux HD): where a co-op guest's game is with the host's digest of a unit.</summary>
enum class MCCoopMatch : uint8_t
{
    /// <summary>None this round (its page lost, or no round open).</summary>
    None,
    Awaited,
    Found,
};

/// <summary>Port-only (Redux HD): the most body or armor locations a unit's state carries (a mech has 8 and 11).</summary>
inline constexpr size_t MCCoopMaxLocations = 16;

/// <summary>
/// Port-only (Redux HD): what a train car's place (MCCoopUnitState::Place) holds, in order: its position's three
/// coordinates, its train's speed and the speed the train drives toward. Sent in that order: never reused or renumbered
/// (MCCoopOp).
/// </summary>
enum class MCCoopPlace : uint8_t
{
    X = 0,
    Y = 1,
    Z = 2,
    Speed = 3,
    DesiredSpeed = 4,
    Count = 5,
};

/// <summary>Port-only (Redux HD): the most values a unit's place carries (a train car's MCCoopPlace::Count).</summary>
inline constexpr size_t MCCoopMaxPlace = static_cast<size_t>(MCCoopPlace::Count);

/// <summary>
/// Port-only (Redux HD): the most wounds a unit's state gives its pilot: the most a MechWarrior's file can give him (its
/// "Wounds" a signed byte). A pilot dies at 6 (the injury that kills him lands on fewer: play keeps them under 12).
/// </summary>
inline constexpr float MCCoopMostWounds = 127.0f;

/// <summary>
/// Port-only (Redux HD): a train car's state's first location's damage state, flags: off the rails, and wrecked (gone
/// through a broken bridge or into the water).
/// </summary>
inline constexpr uint8_t MCCoopCarDerailed = 1;
inline constexpr uint8_t MCCoopCarWrecked = 2;

/// <summary>
/// Port-only (Redux HD): a unit's status as co-op's digest compares it: its steps between (starting up, shutting down)
/// taken as where they lead, as two games a moment apart may be. Sent as its number: never reused or renumbered
/// (MCCoopOp).
/// </summary>
enum class MCCoopStatus : uint8_t
{
    Running = 0,
    ShutDown = 1,
    Disabled = 2,
    Destroyed = 3,
};

/// <summary>Port-only (Redux HD): a unit's state as co-op's digest covers it and its resend carries it.</summary>
struct MCCoopUnitState
{
    /// <summary>The unit's index in the match's roster.</summary>
    uint16_t Index = 0;
    MCCoopStatus Status = MCCoopStatus::Running;
    uint8_t Exists = 0;
    uint8_t Awake = 0;
    int32_t Alignment = 0;
    int32_t PilotStatus = 0;
    /// <summary>Its pilot's wounds (MCMechWarrior::Wounds: 6 is death); none for a unit without one.</summary>
    float PilotWounds = 0.0f;
    /// <summary>Each body location's damage state and internal structure.</summary>
    std::vector<uint8_t> DamageStates;
    std::vector<float> Internal;
    /// <summary>Each armor location's armor.</summary>
    std::vector<float> Armor;
    /// <summary>
    /// A train car's place (MCCoopPlace's values; none for a mover, whose place goes in the match's own updates): a
    /// resend carries it, the digest leaves it out, as a guest's train runs a moment apart from the host's.
    /// </summary>
    std::vector<float> Place;

    bool operator==(const MCCoopUnitState&) const = default;
};

/// <summary>Port-only (Redux HD): <paramref name="state"/> in a log line's words.</summary>
std::string MCCoopDescribe(const MCCoopUnitState& state);

/// <summary>
/// Port-only (Redux HD): the digest of <paramref name="state"/> (XXH3, its low 32 bits), its index and place apart.
/// </summary>
uint32_t MCCoopUnitDigest(const MCCoopUnitState& state);

/// <summary>Port-only (Redux HD): the digest of the objectives' <paramref name="statuses"/> and <paramref name="types"/>.</summary>
uint64_t MCCoopObjectivesDigest(std::span<const uint32_t> statuses, std::span<const uint32_t> types);

/// <summary>Port-only (Redux HD): what a digest message says: the objectives', and the units' from a roster index on.</summary>
struct MCCoopDigest
{
    uint64_t Objectives = 0;
    uint16_t First = 0;
    std::vector<uint32_t> Units;

    bool operator==(const MCCoopDigest&) const = default;
};

/// <summary>Port-only (Redux HD): the digest messages for the objectives' digest and each roster unit's.</summary>
std::vector<std::vector<uint8_t>> MCCoopDigestMessages(uint64_t objectives, std::span<const uint32_t> units);

/// <summary>Port-only (Redux HD): what a digest message says; none when malformed.</summary>
std::optional<MCCoopDigest> MCReadCoopDigest(std::span<const uint8_t> message);

/// <summary>Port-only (Redux HD): a guest's ask: the roster's units that drifted, and whether the objectives did.</summary>
struct MCCoopDriftReport
{
    bool Objectives = false;
    std::vector<uint16_t> Units;

    bool operator==(const MCCoopDriftReport&) const = default;
};

/// <summary>Port-only (Redux HD): the drift messages for <paramref name="report"/>.</summary>
std::vector<std::vector<uint8_t>> MCCoopDriftMessages(const MCCoopDriftReport& report);

/// <summary>Port-only (Redux HD): what a drift message asks; none when malformed.</summary>
std::optional<MCCoopDriftReport> MCReadCoopDrift(std::span<const uint8_t> message);

/// <summary>Port-only (Redux HD): the resend messages for <paramref name="units"/>' states.</summary>
std::vector<std::vector<uint8_t>> MCCoopUnitMessages(std::span<const MCCoopUnitState> units);

/// <summary>
/// Port-only (Redux HD): the units' states a resend message carries; none when malformed (short, padded, more locations
/// than MCCoopMaxLocations, a place of more than MCCoopMaxPlace values, a value not a finite number, or a pilot's wounds
/// below none or past MCCoopMostWounds).
/// </summary>
std::optional<std::vector<MCCoopUnitState>> MCReadCoopUnits(std::span<const uint8_t> message);

/// <summary>Port-only (Redux HD): <paramref name="mover"/>'s state, at roster index <paramref name="index"/>.</summary>
MCCoopUnitState MCCoopStateOf(MCMover& mover, uint16_t index);

/// <summary>
/// Port-only (Redux HD): gives <paramref name="mover"/> <paramref name="state"/>, the host's: whether it could (its
/// locations' counts the mover's). A change of status goes through the mover's own (shut down, started up, disabled,
/// withdrawn, its pilot told), and the host's destruction through its type's (blown apart, its wreck and explosion: a
/// guest's game leaves that to the host's, MCMover::FollowsHost). A unit disabled here that the host's has running or
/// shut down is brought back as the host's has it; one destroyed here stays so.
/// </summary>
bool MCCoopSetState(MCMover& mover, const MCCoopUnitState& state);

/// <summary>
/// Port-only (Redux HD; the workspace's SPEC-coop.md, "Drift"): train car <paramref name="car"/>'s state, at co-op's unit
/// index <paramref name="index"/> (after the roster's movers): destroyed or running, its presence and side; one location
/// whose damage state is its flags (MCCoopCarDerailed, MCCoopCarWrecked) and whose internal structure is the damage it
/// has left, a second's the damage it has taken; and its place.
/// </summary>
MCCoopUnitState MCCoopStateOf(MCTrainCar& car, uint16_t index);

/// <summary>
/// Port-only (Redux HD): gives a guest's train car <paramref name="car"/> <paramref name="state"/>, the host's: whether it
/// could (a car's locations and place, a place that keeps every car it moves on the map: MCTrainCar::TakeHostPlace). It
/// goes off the rails, is destroyed or wrecked as the host's is (none of it undone), takes the host's damage, and its
/// train (on the rails) the host's place and speeds.
/// </summary>
bool MCCoopSetState(MCTrainCar& car, const MCCoopUnitState& state);
