#pragma once

// Port-only (Redux HD; the workspace's SPEC-mission-files.md): the names a map maker gives buildings in words of their
// own, for the player who points at one. 1998's script routine names a building by the number of one of the game's texts
// alone, so these are in a block of the mission's FIT file, which a game without this passes over: there the building has
// its type's name. The game (object/MCBuildingName.h) and the map editor write and read the block with this alone: plain
// C++, which the editor builds too (MCEditor.vcxproj).

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

/// <summary>A building's name in a mission: its part number, and the text in the game's letters (Windows-1252).</summary>
struct MCBuildingLabel
{
    int32_t PartId = 0;
    std::string Text;

    bool operator==(const MCBuildingLabel&) const = default;
};

/// <summary>The names a mission's file has for its buildings.</summary>
struct MCBuildingLabelsRead
{
    std::vector<MCBuildingLabel> Labels;
    /// <summary>
    /// Whether that is every one: false when a line isn't as <see cref="MCBuildingLabels::Lines"/> writes it, a building
    /// has two, or there are too many. Those before it count.
    /// </summary>
    bool IsWhole = true;
};

namespace MCBuildingLabels
{
    inline constexpr std::string_view Block = "BuildingLabels";
    /// <summary>The most a mission has: one for each tile of the largest map (240 a side).</summary>
    inline constexpr size_t Most = size_t{240} * 240;
    /// <summary>The longest text read, as the game's setBuildingName takes one of its own.</summary>
    inline constexpr size_t LongestText = 0xfe;

    /// <summary>
    /// Whether <paramref name="text"/> can be a name in the block: no quotation mark or line break in it, nor the words at
    /// which every version of the game ends its copy of the mission's file for a match ("[Campaign]", "FITend").
    /// </summary>
    bool CanBe(std::string_view text);

    /// <summary>
    /// The block's lines, one with its name first; none without a label. They go before the file's [Campaign] block: a
    /// battle's own file has the mission's only down to there.
    /// </summary>
    std::vector<std::string> Lines(const std::vector<MCBuildingLabel>& labels);

    /// <summary>The names in <paramref name="fit"/>, a mission's file; none where it has no such block.</summary>
    MCBuildingLabelsRead In(std::string_view fit);
}
