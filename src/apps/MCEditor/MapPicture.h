#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "MapCommandParts.h"
#include "PictureFont.h"

/// <summary>A map drawn from straight above, its columns to the right and its rows down.</summary>
struct MapPicture
{
    int32_t width = 0;
    int32_t height = 0;
    /// <summary>Red, green and blue, a byte each, row by row.</summary>
    std::vector<uint8_t> rgb;
    /// <summary>The pixels a side of a map cell, and where the area's first cell starts.</summary>
    int32_t cellSize = 0;
    int32_t left = 0;
    int32_t top = 0;
    /// <summary>The names there was no room for, in UTF-8.</summary>
    std::vector<std::string> namesLeftOut;
};

/// <summary>
/// Draws <paramref name="area"/> of <paramref name="map"/>: its ground shaded by its slopes, what's laid and stands on
/// it, and <paramref name="mission"/>'s units, drop zones, areas and paths, with their names and a grid of cells.
/// </summary>
/// <param name="offLimits">The cells past the edge of where units can go, row by row, which are dark.</param>
MapPicture drawMap(EditorMap& map, const MCMissionSource& mission, const CellArea& area,
                   const std::vector<bool>& offLimits, const PictureFont& font);
