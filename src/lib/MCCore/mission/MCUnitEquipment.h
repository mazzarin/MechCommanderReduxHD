#pragma once

// Port-only (Redux HD; the workspace's SPEC-mission-files.md): a unit's own weapons and sensors, in place of its
// variant's, as a mission's text lists them: checked as the MECH BAY's refit checks them (logistics/MCRefitRules.h), and
// made into a profile of the mission's own, which the game reads as it does 1998's. Only the standard library: the map
// editor builds it (MCEditor.vcxproj), and mc_tests tests it on every platform.

#include "logistics/MCRefitRules.h"
#include "mission/MCMissionForce.h"

#include <cstdint>
#include <expected>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

/// <summary>Whether two names are the same, in any case and with one blank for several: "C Pulse  Laser" has two.</summary>
bool MCIsSameName(std::string_view a, std::string_view b);
/// <summary><paramref name="part"/>'s name as it's written: one blank where the table has two.</summary>
std::string MCPartName(const MCMasterComponent& part);

/// <summary>
/// The weapon, sensor, ECM or probe <paramref name="name"/> names, in any case; else what's wrong with the name, a sentence
/// that starts with it.
/// </summary>
std::expected<uint8_t, std::string> MCPartNamed(MCRefitRules::MCComponents components, std::string_view name);

/// <summary>The names <see cref="MCPartNamed"/> knows, in the game's order.</summary>
std::vector<std::string> MCPartNames(MCRefitRules::MCComponents components);

/// <summary>What's wrong with a list of equipment.</summary>
struct MCEquipmentMistake
{
    /// <summary>The line it's about, by its name; empty for the whole list.</summary>
    std::string Part;
    std::string What;
};

/// <summary>A unit with equipment of its own.</summary>
struct MCEquippedUnit
{
    /// <summary>None when it can have all of it.</summary>
    std::vector<MCEquipmentMistake> Mistakes;
    /// <summary>The tons it has left; below 0, those it's over.</summary>
    double FreeTons = 0.0;
    /// <summary>Its profile's text; none with a mistake, or when what it has is its variant's own.</summary>
    std::optional<std::string> Profile;
};

/// <summary>
/// The unit of <paramref name="profile"/> (its variant's file's text) with <paramref name="equipment"/>: every weapon it
/// has, by name and number, and its sensor, ECM or probe where it isn't the variant's own (0 for none). Its variant's
/// weapons the list doesn't have are taken out and what's new is put in, one by one, as on the MECH BAY's refit, so a
/// variant that's too heavy as it comes may keep what it has. A weapon brings its ammunition.
/// </summary>
MCEquippedUnit MCEquipUnit(std::string_view profile, std::span<const MCNamedCount> equipment,
                           MCRefitRules::MCComponents components);

/// <summary>What the unit of <paramref name="profile"/> has, as its list: what a box that changes it starts from.</summary>
std::vector<MCNamedCount> MCEquipmentOf(std::string_view profile, MCRefitRules::MCComponents components);

/// <summary>
/// The list with which <see cref="MCEquipUnit"/> makes of <paramref name="profile"/>, a variant's file's text, the unit of
/// <paramref name="equipped"/>, a file it made; none for another unit's file, or one it wouldn't make.
/// </summary>
std::optional<std::vector<MCNamedCount>> MCEquipmentFrom(std::string_view profile, std::string_view equipped,
                                                         MCRefitRules::MCComponents components);
