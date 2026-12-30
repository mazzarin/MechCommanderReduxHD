#pragma once

// Port-only (Redux HD; the workspace's SPEC-mission-files.md): what a solo mission's player starts with and can buy, as
// the mission's text lists it, by the names the game shows, and as the game's files have it, by their names there. Only
// the standard library: the map editor builds it (MCEditor.vcxproj), and mc_tests tests it on every platform.

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

/// <summary>What a mission's starting force and shop may hold.</summary>
namespace MCForceLimit
{
    /// <summary>
    /// The most copies one line of a starting force asks for, far more than a campaign could buy, and few enough that
    /// making them stays quick: the game refuses a save with more.
    /// </summary>
    inline constexpr int32_t Copies = 1000;
    /// <summary>The most 'Mechs and vehicles a player owns; the game sells none past it.</summary>
    inline constexpr int32_t Owned = 50;
    /// <summary>
    /// The most weapons a unit has: a weapon's fire is sent to a match's players with its number in five bits
    /// (MCWeaponFireChunk), and the game stops at a higher one.
    /// </summary>
    inline constexpr int32_t Weapons = 32;
}

/// <summary>How many of a thing the shop sells, when it isn't a number.</summary>
namespace MCShopCount
{
    inline constexpr int32_t NoLimit = -1;
    inline constexpr int32_t None = 0;
}

/// <summary>A weapon, part, pilot or unit by the name the game shows, and how many.</summary>
struct MCNamedCount
{
    std::string Name;
    int32_t Count = 1;

    bool operator==(const MCNamedCount&) const = default;
};

/// <summary>A line of a mission's starting force.</summary>
struct MCStartingUnit
{
    /// <summary>Its type, a 'Mech's with its variant: "Mad Cat A".</summary>
    std::string Type;
    int32_t Number = 1;
    /// <summary>Its own equipment (mission/MCUnitEquipment.h); none for its variant's.</summary>
    std::optional<std::vector<MCNamedCount>> Equipment;

    bool operator==(const MCStartingUnit&) const = default;
};

/// <summary>What the player starts with; nothing when it's all empty.</summary>
struct MCMissionForce
{
    std::vector<MCStartingUnit> Units;
    /// <summary>By their callsigns.</summary>
    std::vector<std::string> Pilots;
    std::vector<MCNamedCount> Parts;

    bool operator==(const MCMissionForce&) const = default;
};

/// <summary>The units <paramref name="force"/> has in all.</summary>
int32_t MCUnitsIn(const MCMissionForce& force);
/// <summary>What's wrong with a force of more units than a player may own; none when it hasn't.</summary>
std::optional<std::string> MCTooManyUnits(const MCMissionForce& force);

/// <summary>The shops a mission's own starts from, by <see cref="MCShopStarts"/>.</summary>
enum class MCShopStart : int32_t
{
    InnerSphere = 0,
    Clan = 1,
    /// <summary>One that sells only what the mission lists.</summary>
    Nothing = 2,
};

inline constexpr std::array<std::string_view, 3> MCShopStarts = {"inner sphere", "clan", "nothing"};

/// <summary>What's for sale: the shop it starts from, and what it sells more or less of (<see cref="MCShopCount"/>).</summary>
struct MCMissionShop
{
    /// <summary>One of <see cref="MCShopStarts"/>; none for the technology base's.</summary>
    std::optional<int32_t> Start;
    std::vector<MCNamedCount> Units;
    std::vector<MCNamedCount> Parts;
    /// <summary>One of each, or none.</summary>
    std::vector<MCNamedCount> Pilots;

    bool operator==(const MCMissionShop&) const = default;
};

// The game's files.

/// <summary>Copies of a unit by its profile's name.</summary>
struct MCProfileCount
{
    std::string Profile;
    int32_t Count = 1;

    bool operator==(const MCProfileCount&) const = default;
};

/// <summary>Copies of a part by its master id.</summary>
struct MCPartCount
{
    uint8_t MasterID = 0;
    int32_t Count = 1;

    bool operator==(const MCPartCount&) const = default;
};

/// <summary>A starting force as a mission's start file has it.</summary>
struct MCForceFile
{
    std::vector<MCProfileCount> Mechs;
    std::vector<MCProfileCount> Vehicles;
    /// <summary>The pilots' profiles.</summary>
    std::vector<std::string> Pilots;
    std::vector<MCPartCount> Parts;
};

/// <summary>
/// <paramref name="start"/>, the text of a mission's start file, with <paramref name="force"/> in place of the one it has.
/// </summary>
std::string MCStartWithForce(std::string_view start, const MCForceFile& force);

/// <summary>
/// The starting force of <paramref name="start"/>, a start file's text, as the game reads it. An entry that is one of a
/// saved game's own, a packet of it, goes by its block's name.
/// </summary>
MCForceFile MCForceOf(std::string_view start);

/// <summary>A shop as its purchase file has it.</summary>
struct MCShopFile
{
    /// <summary>A 'Mech's three variants (A, W and J) with their numbers.</summary>
    using MCMech = std::array<MCProfileCount, 3>;

    std::vector<MCMech> Mechs;
    std::vector<MCProfileCount> Vehicles;
    std::vector<MCPartCount> Parts;
    /// <summary>The pilots' profiles.</summary>
    std::vector<std::string> Pilots;

    bool operator==(const MCShopFile&) const = default;
};

/// <summary>The shop of <paramref name="purchases"/>, a purchase file's text, as the game reads it.</summary>
MCShopFile MCShopOf(std::string_view purchases);
/// <summary>The line that tells a mission's own shop, which its next save may delete, from a file someone made.</summary>
inline constexpr std::string_view MCOwnShopMark = "// A mission's own shop, made by the map editor.";
/// <summary>
/// The purchase file of <paramref name="shop"/>, with <see cref="MCOwnShopMark"/>; a 'Mech with none of its variants for
/// sale is left out.
/// </summary>
std::string MCPurchasesOf(const MCShopFile& shop);
