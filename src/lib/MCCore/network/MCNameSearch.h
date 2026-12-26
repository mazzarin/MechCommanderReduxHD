#pragma once

// Port-only (Redux HD; the workspace's SPEC-editor.md): the map editor's search over names, the same for the pieces its
// lists hold and for those placed on a map. Only the standard library: the map editor builds it (MCEditor.vcxproj), and
// mc_tests tests it on every platform.

#include <cstddef>
#include <span>
#include <string>
#include <string_view>
#include <vector>

/// <summary>A piece to search for: its name and its kind's, a list's heading ("Mech Repair Bay" of "Buildings").</summary>
struct MCSearchName
{
    /// <summary>Empty for a piece known by its kind only, as a wall's layouts.</summary>
    std::string Name;
    std::string Kind;
};

/// <summary>
/// The names <paramref name="typed"/> finds, by their index in <paramref name="names"/>, in the order to show them.
/// Every word typed has to be in the name or in its kind, in any case and order. A name that starts with what's typed
/// comes first, then one with a word that starts with each word typed, then one that contains them, then one found by
/// its kind; ties keep the order of <paramref name="names"/>.
/// </summary>
/// <returns>None for blanks or nothing typed.</returns>
std::vector<size_t> MCSearchNames(std::span<const MCSearchName> names, std::string_view typed);
