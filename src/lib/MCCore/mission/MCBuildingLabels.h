#pragma once

// Port-only (Redux HD; the workspace's SPEC-mission-files.md): the names a map maker gives buildings in words of their
// own, for the player who points at one. 1998's script routine names a building by the number of one of the game's texts
// alone, so these are in a block of the mission's FIT file, which a game without this passes over: there the building has
// its type's name. The map editor writes the block with this header alone, and doesn't build the .cpp.

#include <cstddef>
#include <cstdint>
#include <format>
#include <string>
#include <string_view>
#include <vector>

class MCFitIniFile;
class MCGameObject;

/// <summary>A building's name in a mission: its part number, and the text in the game's letters (Windows-1252).</summary>
struct MCBuildingLabel
{
    int32_t PartId = 0;
    std::string Text;

    bool operator==(const MCBuildingLabel&) const = default;
};

namespace MCBuildingLabels
{
    inline constexpr std::string_view Block = "BuildingLabels";

    /// <summary>The entries of each label, numbered from 0 to the first that isn't there.</summary>
    inline std::string PartKey(size_t label)
    {
        return std::format("Part{}", label);
    }

    inline std::string TextKey(size_t label)
    {
        return std::format("Label{}", label);
    }

    /// <summary>
    /// The block's lines, one with its name first; none without a label. They go before the file's [Campaign] block: a
    /// battle's own file has the mission's only down to there.
    /// </summary>
    inline std::vector<std::string> Lines(const std::vector<MCBuildingLabel>& labels)
    {
        std::vector<std::string> lines;

        if (labels.empty())
        {
            return lines;
        }

        lines.push_back(std::format("[{}]", Block));

        for (size_t i = 0; i < labels.size(); i++)
        {
            lines.push_back(std::format("l {} = {}", PartKey(i), labels[i].PartId));
            lines.push_back(std::format("st {} = \"{}\"", TextKey(i), labels[i].Text));
        }

        return lines;
    }

    /// <summary>
    /// Names the buildings the block of <paramref name="mission"/>, the mission's FIT file, has, once the map's are made.
    /// </summary>
    void Put(MCFitIniFile& mission);
}

/// <summary>Gives <paramref name="object"/> its name as 1998's setBuildingName does: a building or a turret; no other.</summary>
void MCNameBuilding(MCGameObject& object, const std::string& name);
