#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "MissionForceEdit.h"

// Port-only (Redux HD): how the boxes of a solo mission's starting force, its shop, a unit's equipment and a building's
// salvage show what they change (MissionForceEdit.h), without their windows: StartingForceDialog, ShopDialog,
// EquipmentDialog and SalvageDialog on Windows, window/ForceBoxes elsewhere.

/// <summary>What the lists of the Starting Force and Shop boxes call a kind of thing: "'Mech", "Pilot".</summary>
CString forceKindText(ForceKind kind);

/// <summary>A line of the force: its name, how many, and whether a unit has its type's equipment.</summary>
std::vector<CString> forceLineTexts(const ForceEdit& force, size_t line);
/// <summary>The same of every line, for a list of them.</summary>
std::vector<std::vector<CString>> forceTexts(const ForceEdit& force);
/// <summary>How many units it has of the most there can be: "3 of 50 units".</summary>
CString forceUnitsText(const ForceEdit& force);

/// <summary>What a building's salvage <paramref name="salvage"/> is, on a line: "2 Laser, 1 C ER PPC", or "None".</summary>
CString salvageText(const std::vector<MCNamedCount>& salvage);
/// <summary>The title of the box of the salvage of a building of <paramref name="type"/>.</summary>
CString salvageTitle(const std::string& type);

/// <summary>
/// A line of the shop: its name, kind, how many are for sale, and what the shop starts with when that's another number.
/// </summary>
std::vector<CString> shopLineTexts(const ShopEdit::Line& line);
/// <summary>The texts of the shops it can start with, by <see cref="MCShopStart"/>.</summary>
inline constexpr size_t SHOP_STARTS = 3;
CString shopStartText(size_t start);

/// <summary>The choices of how many are for sale.</summary>
enum class ForSale : int32_t
{
    None,
    NoLimit,
    Number,
};

/// <summary>What the choices show of the lines picked.</summary>
struct ShopChoice
{
    /// <summary>How many each has for sale; none when they differ, or none is picked.</summary>
    std::optional<int32_t> count;
    /// <summary>The choice made; none without a count.</summary>
    std::optional<ForSale> choice;
    bool canChoose = false;
    /// <summary>Not of pilots: a shop has one of a pilot, or none.</summary>
    bool canHaveNoLimit = false;
    /// <summary>The number for sale, for its field; none for another choice.</summary>
    std::optional<int32_t> number;
    int32_t most = 1;

    /// <summary>The count each line gets when <paramref name="made"/> is chosen now.</summary>
    int32_t countFor(ForSale made) const;
};

ShopChoice shopChoiceOf(const ShopEdit& shop, const std::vector<size_t>& picked);

/// <summary>The title of the equipment box of <paramref name="units"/> units of <paramref name="type"/>.</summary>
CString equipmentTitle(const std::string& type, size_t units);
/// <summary>A number of tons as the lists have it: 9.5, 0.25, 4.</summary>
CString tonsText(double tons);
/// <summary>A line of what the unit carries: the part, how many and their tons.</summary>
std::vector<CString> carriedPartTexts(const EquipmentEdit& equipment, const MCNamedCount& part);
/// <summary>The tons it has left, none when it's too heavy: "2.5 tons free".</summary>
CString tonsFreeText(const EquipmentEdit& equipment);
/// <summary>What's wrong with it first, as a sentence; empty for nothing.</summary>
std::string equipmentMistake(const EquipmentEdit& equipment);
