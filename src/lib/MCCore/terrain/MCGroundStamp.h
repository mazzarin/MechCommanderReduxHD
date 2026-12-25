#pragma once

// Port-only (Redux HD; the workspace's SPEC-editor.md): the ground the map editor's Paste puts on a map, fitted into it:
// how the ground around the pasted tiles slopes to their heights and blends into their textures. Only the standard
// library: the map editor builds it (MCEditor.vcxproj), and mc_tests tests it on every platform.

#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <span>
#include <vector>

/// <summary>
/// The ground of a tile: the texture and elevation of each corner, the tile's own vertex (column, row) first, then
/// (column + 1, row), (column, row + 1) and (column + 1, row + 1). A corner at elevation 0 is water; a lake may lie
/// higher too, its shore level with it or 1 up.
/// </summary>
struct MCGroundTile
{
    static constexpr size_t Corners = 4;

    std::array<uint8_t, Corners> Textures{};
    std::array<int32_t, Corners> Elevations{};
    /// <summary>Concrete or crops: its look is the whole tile's, and the tiles beside it don't blend into it.</summary>
    bool Whole = false;

    bool operator==(const MCGroundTile&) const = default;
};

/// <summary>A map's ground: its tiles row by row, <see cref="Width"/> a row.</summary>
struct MCGroundMap
{
    int32_t Width = 0;
    std::vector<MCGroundTile> Tiles;
};

/// <summary>What tile <see cref="Tile"/> of a map is to be.</summary>
struct MCGroundChange
{
    size_t Tile = 0;
    MCGroundTile Ground;
};

/// <summary>What the terrain set can show.</summary>
struct MCGroundRules
{
    /// <summary>Whether it has a tile for these textures and corner heights (above the lowest).</summary>
    std::function<bool(const std::array<uint8_t, MCGroundTile::Corners>& textures,
                       const std::array<uint8_t, MCGroundTile::Corners>& heights)>
        HasTile;
    /// <summary>Water's texture, which every corner at elevation 0 has.</summary>
    uint8_t Water = 0;
    /// <summary>A texture only a tile of nothing else shows, and what its corners are in another tile.</summary>
    uint8_t Rough = 0;
    uint8_t RoughBeside = 0;
    /// <summary>The textures a blend may bring in, the best first.</summary>
    std::vector<uint8_t> Land;
};

/// <summary>
/// The tiles of <paramref name="map"/> that change around <paramref name="stamp"/>, the tiles put on it, and how they are
/// then. The ground reaches the stamp's heights in the shortest slope a tile can show (2 a tile, 1 beside water), and no
/// height changes that needn't. The tiles beside the stamp take its corners' textures, and change as few of their other
/// corners as gives textures the terrain set has a tile for. The stamp's tiles are never changed: where nothing blends,
/// the seam shows.
/// </summary>
/// <remarks>In the map's order. Every tile the function returns has at least one other texture or elevation.</remarks>
std::vector<MCGroundChange> MCGroundAround(const MCGroundMap& map, std::span<const MCGroundChange> stamp,
                                           const MCGroundRules& rules);
