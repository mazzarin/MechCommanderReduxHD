#pragma once

// Port-only (Redux HD; the workspace's SPEC-mods.md, "MODS, the screen"): what a mod changes in a player's words: its
// row's line, its page's values beside the game's own, and what two mods both change. Only the standard library and other
// files as plain: mc_tests tests it on every platform.

#include "logistics/MCModChanges.h"

#include <map>
#include <span>
#include <string>
#include <vector>

/// <summary>A row of a mod's page: a group's heading, a value, or a sentence.</summary>
struct MCModsRow
{
    /// <summary>A heading ("Weapons"); empty for the rows under one.</summary>
    std::string Group;
    /// <summary>Whether the heading is the first over values: the columns' names go beside it.</summary>
    bool Columns = false;
    /// <summary>A sentence of its own; empty for a value.</summary>
    std::string Text;
    /// <summary>A value: what it's of (only on the first of each), its name, the game's and the mod's.</summary>
    std::string Item;
    std::string What;
    std::string Was;
    std::string Now;

    bool operator==(const MCModsRow&) const = default;
};

/// <summary>Names things as the game's own data do, and else the mod that brings them.</summary>
class MCModsWords
{
public:
    explicit MCModsWords(const MCModBase& base);

    /// <summary>What <paramref name="mod"/> changes, as its page has it.</summary>
    std::vector<MCModsRow> PageOf(const MCModRead& mod) const;
    /// <summary>The same in a line: "2 weapons, 3 vehicles, the shop".</summary>
    std::string LineOf(const MCModRead& mod) const;
    /// <summary>
    /// What two mods change differently, by <paramref name="clashes"/> of theirs: "the Machine Gun and C Machine Gun".
    /// </summary>
    std::string ThingsOf(std::span<const MCModClash> clashes, std::span<const MCModRead> mods) const;

private:
    struct MCSorted;

    MCSorted Sorted(const MCModRead& mod) const;
    /// <summary>The part's name in the game, or in the mod that brings it.</summary>
    std::string PartOf(const std::string& part, std::span<const MCModRead> mods) const;
    /// <summary>The unit's whose file is at <paramref name="path"/>; its file's name for one the game hasn't.</summary>
    std::string UnitOf(const std::string& path) const;
    bool IsWeapon(const std::string& part) const;

    const MCModBase& _Base;
    MCModParts _Parts;
    /// <summary><see cref="UnitOf"/>'s, by the file.</summary>
    mutable std::map<std::string, std::string> _UnitNames;
};
