#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

class ScenarioMap;

/// <summary>
/// Port-only (Redux HD): the tiles where a map's own file (.dat) lets units move and see otherwise than the editor would
/// make it from the ground. The game's own maps weren't all made with the editor: a campaign map's file differs in tens
/// of tiles or thousands, among them the lanes its units come in by at the edge. A save keeps such a tile for as long as
/// the editor makes of it what it made when the map opened: until what stands or lies there is changed.
/// </summary>
class KeptMovement
{
public:
    /// <summary>
    /// Takes the tiles of <paramref name="file"/> that differ from <paramref name="made"/>, the map as the editor makes it.
    /// None when the file isn't one of a map its size; nor a tile whose ground is another than the map's.
    /// </summary>
    void take(std::span<const uint8_t> file, const ScenarioMap& made);
    /// <summary>Puts them on <paramref name="made"/>, but for those it has changed.</summary>
    void putOn(ScenarioMap& made) const;
    bool isEmpty() const { return _tiles.empty(); }

private:
    /// <summary>A tile's two words (MapTile): what units can move by, and what lies on it.</summary>
    using Words = std::array<uint32_t, 2>;

    struct Tile
    {
        size_t index = 0;
        Words made = {};
        Words kept = {};
    };

    std::vector<Tile> _tiles;
    /// <summary>The height of the map's lowest tile when they were taken.</summary>
    int32_t _baseElevation = 0;
};
