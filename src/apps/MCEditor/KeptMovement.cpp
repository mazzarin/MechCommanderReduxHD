#include "stdafx.h"
#include "KeptMovement.h"
#include "ai/move.h"

#include <cstring>

namespace
{
    /// <summary>The bits of a tile's first word that are its ground's: its type and its height.</summary>
    constexpr uint32_t GROUND_BITS = 0x1fff;
    /// <summary>Those of its height, over the map's lowest tile (ScenarioMap::baseElevation).</summary>
    constexpr uint32_t HEIGHT_BITS = 0x1f80;
    constexpr uint32_t HEIGHT_SHIFT = 7;

    /// <summary>What a movement map's file starts with (ScenarioMap::write).</summary>
    struct FileHeader
    {
        int32_t height = 0;
        int32_t width = 0;
        int32_t baseElevation = 0;
    };

    /// <summary>The height of a tile whose first word is <paramref name="cells"/> on a map whose lowest is <paramref name="base"/>.</summary>
    int32_t heightOf(uint32_t cells, int32_t base)
    {
        return base + static_cast<int32_t>((cells & HEIGHT_BITS) >> HEIGHT_SHIFT);
    }
}

void KeptMovement::take(std::span<const uint8_t> file, const ScenarioMap& made)
{
    _tiles.clear();
    _baseElevation = made.baseElevation;
    FileHeader header;

    if (made.map == nullptr || file.size() < sizeof(header))
    {
        return;
    }

    std::memcpy(&header, file.data(), sizeof(header));
    const size_t tiles = static_cast<size_t>(made.height) * static_cast<size_t>(made.width);

    if (header.height != made.height || header.width != made.width || header.baseElevation != made.baseElevation ||
        file.size() != sizeof(header) + tiles * sizeof(Words))
    {
        return;
    }

    for (size_t i = 0; i < tiles; i++)
    {
        Tile tile{.index = i, .made = {made.map[i].cells, made.map[i].overlay}};
        std::memcpy(tile.kept.data(), file.data() + sizeof(header) + i * sizeof(Words), sizeof(Words));

        if (tile.kept != tile.made && ((tile.kept[0] ^ tile.made[0]) & GROUND_BITS) == 0)
        {
            _tiles.push_back(tile);
        }
    }
}

void KeptMovement::putOn(ScenarioMap& made) const
{
    for (const Tile& tile : _tiles)
    {
        // Heights are over the lowest tile's: a new lowest one gives every other tile another word, and changes none of them.
        if (MapTile& now = made.map[tile.index];
            ((now.cells ^ tile.made[0]) & ~HEIGHT_BITS) == 0 && now.overlay == tile.made[1] &&
            heightOf(now.cells, made.baseElevation) == heightOf(tile.made[0], _baseElevation))
        {
            now = {.cells = (tile.kept[0] & ~HEIGHT_BITS) | (now.cells & HEIGHT_BITS), .overlay = tile.kept[1]};
        }
    }
}
