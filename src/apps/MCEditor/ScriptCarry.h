#pragma once

#include <cstddef>
#include <optional>
#include <set>
#include <string>
#include <string_view>

#include "ScriptOutline.h"

// Port-only (Redux HD): the lines of a single-player mission's script that the map editor has no setting for, word for word,
// as the map maker's own part (OwnScript.h) of the script a save writes. That part runs in each pass, right after the
// script's clock: what the mission's script does once as it starts is done in the first pass. What another line of the
// script would undo there runs at the pass's end.

/// <summary>What the own part takes over.</summary>
struct ScriptToCarry
{
    /// <summary>The lines of the mission's script that a save's doesn't have, by their places in its lines.</summary>
    std::set<size_t> lines;
    /// <summary>Those of them in statements to do at the end of a pass (ScriptOrder).</summary>
    std::set<size_t> last;
    /// <summary>The names the units' own scripts use, in small letters: those the mission's script shares with them.</summary>
    std::set<std::string> used;
    /// <summary>
    /// The others of the mission's script that they have too: a unit's script can have a variable for all by such a name, so
    /// the own part's are called something else.
    /// </summary>
    std::set<std::string> taken;
    /// <summary>All the names of the units' own scripts, in small letters: what those of "taken" are called is none.</summary>
    std::set<std::string> units;
    /// <summary>The lines of whole statements that the copy has events for: the own part has none of them.</summary>
    std::set<size_t> given;
};

/// <summary>The own part's file, and what of the script it couldn't take.</summary>
struct CarriedPart
{
    /// <summary>None when there is nothing to carry.</summary>
    std::optional<std::string> text;
    /// <summary>
    /// False when a function does one of the things to carry and nothing the own part has calls it, when a value may come
    /// from a check that does more than give it, when two of its functions can't share a variable as the script's do, or
    /// when the units' scripts ask for one that the copy's script keeps to itself.
    /// </summary>
    bool isWhole = true;
};

/// <summary>
/// The own part for a save's script, <paramref name="copy"/>, with the statements of <paramref name="original"/> that have
/// one of the lines to carry, and what those need: the values they are about, and the names that only
/// <paramref name="original"/> declares, with what gives them their values. <paramref name="title"/> says whose they are.
/// </summary>
CarriedPart carriedPart(const ScriptOutline& original, const ScriptOutline& copy, const ScriptToCarry& carry,
                        std::string_view title);
