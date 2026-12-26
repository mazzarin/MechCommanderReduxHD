#include "stdafx.h"
#include "KeptMovement.h"
#include "ai/move.h"

#include <cstring>

namespace
{
    /// <summary>The bits of a tile's first word that are its ground's: its type and its height.</summary>
    constexpr uint32_t GROUND_BITS = 0x1fff;

    /// <summary>What a movement map's file starts with (ScenarioMap::write).</summary>
    struct FileHeader
    {
        int32_t height = 0;
        int32_t width = 0;
        int32_t baseElevation = 0;
    };
}

void KeptMovement::take(std::span<const uint8_t> file, const ScenarioMap& made)
{
    _tiles.clear();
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
        if (MapTile& now = made.map[tile.index]; now.cells == tile.made[0] && now.overlay == tile.made[1])
        {
            now = {.cells = tile.kept[0], .overlay = tile.kept[1]};
        }
    }
}
