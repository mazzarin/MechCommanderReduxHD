#pragma once

// Original source: mcx\logistics.cpp (the deploy and remove force messages Logistics sends and handles).

#include "main/MCLogWarrior.h"

/// <summary>
/// Port-only (Redux HD; the workspace's SPEC-coop.md, "The mission's start file"): a co-op player's 'Mech's MechWarrior as
/// its player's campaign has it (MCLogWarrior's), which every game's start file gives the pilot, as single player's start
/// gives its own (MCLogistics::CoopForceText).
/// </summary>
struct MCDeployPilot
{
    /// <summary>Piloting, jumping, sensors, gunnery.</summary>
    std::array<char, MCLogWarrior::NumSkills> Skills{};
    std::array<char, MCLogWarrior::NumSkills> OriginalSkills{};
    std::array<char, MCLogWarrior::NumSkills> StartingSkills{};
    /// <summary>Skill points earned towards each skill's next level.</summary>
    std::array<float, MCLogWarrior::NumSkills> SkillPoints{};
    /// <summary>Its wounds, fewer than MCLogWarrior::FullHealth (a pilot who can fly).</summary>
    uint8_t Wounds = 0;

    bool operator==(const MCDeployPilot&) const = default;
};

/// <summary>
/// A unit a player put in a multiplayer drop slot, as a "deploy force" message (MCMPMessageType::DeployForce) carries it.
/// </summary>
struct MCDeployForce
{
    /// <summary>A mech (else a vehicle).</summary>
    bool IsMech = false;
    /// <summary>The Clan side's (else the Inner Sphere's).</summary>
    bool ClanSide = false;
    /// <summary>The mech's name variant (two bits).</summary>
    uint8_t NameVariant = 0;
    /// <summary>The drop slot's lance (two bits).</summary>
    uint8_t Lance = 0;
    /// <summary>The slot within the lance (two bits).</summary>
    uint8_t Slot = 0;
    /// <summary>The unit's name index.</summary>
    uint8_t NameIndex = 0;
    /// <summary>The pilot's name index (0xff for a vehicle).</summary>
    uint8_t PilotNameIndex = 0xff;
    /// <summary>The master id of each component copy.</summary>
    std::vector<uint8_t> Items;
    /// <summary>
    /// Port-only (Redux HD; the workspace's SPEC-coop.md, "The mission's start file"): in a co-op campaign, the unit's
    /// number in its player's seat (MCLogPart::SeatNumber; "Planning orders"), which every game holds: the mission fields
    /// that unit, not the name's stock one. None in a match.
    /// </summary>
    std::optional<uint32_t> SeatUnit;
    /// <summary>
    /// Port-only (Redux HD; the workspace's SPEC-coop.md, "The mission's start file"): in a co-op game, a 'Mech's
    /// MechWarrior as its player's campaign has it; none in a match, whose pilots are their profiles' (by name index).
    /// </summary>
    std::optional<MCDeployPilot> Pilot;
    /// <summary>
    /// OB-331 (fixed): in a match, the profile of a vehicle the net vehicle list doesn't give for its name index
    /// (<see cref="IsVehicleProfileName"/>); empty for one it does, a 'Mech and in co-op (<see cref="SeatUnit"/>).
    /// </summary>
    std::string VehicleProfile;
};

/// <summary>
/// Whether <paramref name="name"/> is a vehicle's profile as every game's and package's are named: "pv", then up to six
/// letters or digits. One from another machine opens no other file.
/// </summary>
bool IsVehicleProfileName(std::string_view name);

/// <summary>
/// The bytes of a deploy force message for <paramref name="force"/>: the guaranteed header, the flags (bit 0 mech, bit 1
/// Clan side, bits 2-3 name variant, bits 4-5 lance, bits 6-7 slot), the name indexes, a pad byte, the item count and
/// each item's master id as a 16-bit value. A count over 255 keeps its low byte, and only that many items are sent,
/// as the original's message size did. Port-only (Redux HD): after the items, a co-op seat's unit
/// (<see cref="MCDeployForce::SeatUnit"/>), a mark and the unit's 32-bit number, then a co-op 'Mech's MechWarrior
/// (<see cref="MCDeployForce::Pilot"/>), a mark and its state, each when it has one; then a vehicle's profile
/// (<see cref="MCDeployForce::VehicleProfile"/>), a mark, its length and its letters, which an older build doesn't read. A
/// match's message of a 'Mech or a listed vehicle is as before.
/// </summary>
std::vector<uint8_t> PackDeployForce(const MCDeployForce& force);

/// <summary>
/// The unit in deploy force message <paramref name="message"/> (as <see cref="PackDeployForce"/> lays it out); none
/// when the message is shorter than its header and items, or its MechWarrior's state is out of range (skills below 0,
/// skill points below 0 or not numbers, wounds that would kill). Its seat's unit, its MechWarrior and its vehicle's profile
/// when the items are followed by them, in that order and nothing after; none of them when what follows the items is
/// anything else.
/// </summary>
std::optional<MCDeployForce> UnpackDeployForce(std::span<const uint8_t> message);

/// <summary>The bytes of a "remove force" message (MCMPMessageType::RemoveForce): drop slot <paramref name="slot"/> of <paramref name="lance"/> emptied.</summary>
std::vector<uint8_t> PackRemoveForce(uint8_t lance, uint8_t slot);

/// <summary>
/// The drop slot (lance * 4 + slot) a remove force message <paramref name="message"/> empties; none when the message is
/// too short.
/// </summary>
std::optional<int32_t> UnpackRemoveForce(std::span<const uint8_t> message);
