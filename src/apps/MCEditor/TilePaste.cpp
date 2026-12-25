#include "stdafx.h"
#include "TilePaste.h"
#include "EditorMap.h"
#include "MapOverlay.h"
#include "TileLibrary.h"
#include "vfx/vfxtile.h"

#include <ranges>

namespace
{
    /// <summary>An overlay lies 3 pixels right of its tile's art and 3 up, as the map draws it.</summary>
    inline constexpr int32_t OVERLAY_SHIFT = 3;

    /// <summary>The ground of <paramref name="tile"/> as the fitting takes it, water where a corner is at elevation 0.</summary>
    MCGroundTile groundOf(const EditorTile& tile)
    {
        MCGroundTile ground;
        ground.Whole = tile.concIndex != -1 || tile.cropIndex != -1;

        for (size_t i = 0; i < MCGroundTile::Corners; i++)
        {
            ground.Elevations[i] = tile.elevations[i];
            ground.Textures[i] = tile.elevations[i] == 0 ? static_cast<uint8_t>(TEXTURE_WATER) : tile.textures[i];
        }

        return ground;
    }

    /// <summary>The ground of <paramref name="map"/>.</summary>
    MCGroundMap groundOf(EditorMap& map)
    {
        MCGroundMap ground{map.maxRow, {}};
        ground.Tiles.reserve(static_cast<size_t>(map.maxRow) * static_cast<size_t>(map.maxCol));

        for (int32_t row = 0; row < map.maxCol; row++)
        {
            for (int32_t col = 0; col < map.maxRow; col++)
            {
                ground.Tiles.push_back(groundOf(*map.getTile(col, row)));
            }
        }

        return ground;
    }

    /// <summary>What the terrain set loaded has tiles for.</summary>
    MCGroundRules rulesNow()
    {
        return {[](const auto& textures, const auto& heights)
                { return tileLibrary->hasTile(textures.data(), heights.data()); },
                TEXTURE_WATER,
                TEXTURE_RUFF,
                TEXTURE_GRASS,
                {TileLibrary::getDefaultTexture(), TEXTURE_GRASS, TEXTURE_DIRT}};
    }

    /// <summary>Whether the corners of two grounds are the same heights above their lowest.</summary>
    bool isSameShape(const MCGroundTile& a, const MCGroundTile& b)
    {
        const int32_t up = b.Elevations[0] - a.Elevations[0];
        return std::ranges::equal(a.Elevations, b.Elevations,
                                  [up](int32_t from, int32_t to) { return to - from == up; });
    }

    /// <summary>Gives <paramref name="tile"/> of the map the ground <paramref name="ground"/>.</summary>
    /// <remarks>It keeps its look, and what is on it, as far as they still fit.</remarks>
    void changeGround(EditorTile& tile, const MCGroundTile& ground)
    {
        const MCGroundTile before = groundOf(tile);
        const bool sameShape = isSameShape(before, ground);
        std::ranges::copy(ground.Elevations, tile.elevations);

        if (!sameShape || before.Textures != ground.Textures || before.Whole != ground.Whole)
        {
            tile.setTextures(ground.Textures.data());
        }

        if (!sameShape)
        {
            tile.refitOverlay();
        }
    }

    /// <summary>The overlay of <paramref name="copied"/> as it was, new; null for none.</summary>
    MapOverlay* overlayOf(const CopiedTile& copied)
    {
        return copied.hasOverlay()
                   ? new MapOverlay(copied.overlayKinds.data(), copied.overlayTileId, copied.overlayDamaged)
                   : nullptr;
    }

    /// <summary>A tile of the map made of <paramref name="copied"/>, its ground <paramref name="lift"/> higher.</summary>
    EditorTile tileOf(const CopiedTile& copied, int32_t lift)
    {
        EditorTile tile;
        std::ranges::copy(copied.ground.Textures, tile.textures);
        std::ranges::transform(copied.ground.Elevations, tile.elevations,
                               [lift](int32_t elevation) { return elevation + lift; });
        tile.tileId = copied.tileId;
        tile.concIndex = copied.concIndex;
        tile.cropIndex = copied.cropIndex;
        tile.overlay = overlayOf(copied);
        return tile;
    }

    /// <summary>Whether <paramref name="kind"/> goes over water.</summary>
    bool crossesWater(int32_t kind)
    {
        return kind == OVERLAY_NONE || kind == OVERLAY_BRIDGE || kind == OVERLAY_RAIL_BRIDGE || kind == OVERLAY_DOCK;
    }
}

TilePaste::TilePaste(std::shared_ptr<const ObjectCopy> copy, bool withGround)
    : _copy(std::move(copy)), _withGround(withGround)
{
}

TilePaste::~TilePaste() = default;

POINT TilePaste::middle() const
{
    const std::vector<CopiedTile>& tiles = _copy->tiles();
    const auto [west, east] =
        std::ranges::minmax(tiles | std::views::transform([](const CopiedTile& tile) { return tile.at.x; }));
    const auto [north, south] =
        std::ranges::minmax(tiles | std::views::transform([](const CopiedTile& tile) { return tile.at.y; }));
    // From the middle, doubled to stay whole.
    const auto distance = [west, east, north, south](const CopiedTile& tile)
    {
        const int32_t across = tile.at.x * 2 - west - east;
        const int32_t down = tile.at.y * 2 - north - south;
        return across * across + down * down;
    };

    return std::ranges::min_element(tiles, {}, distance)->at;
}

const CopiedTile* TilePaste::goingTo(const POINT& at, const POINT& offset) const
{
    return _copy->tileAt({at.x - offset.x, at.y - offset.y});
}

bool TilePaste::isOnMap(EditorMap& map, const POINT& offset) const
{
    return std::ranges::all_of(_copy->tiles(), [&map, &offset](const CopiedTile& tile)
                               { return map.getTile(tile.at.x + offset.x, tile.at.y + offset.y) != nullptr; });
}

bool TilePaste::fitsGround(EditorMap& map, const CopiedTile& tile, const POINT& offset) const
{
    if (_withGround || !tile.hasOverlay())
    {
        return true;
    }

    const EditorTile* there = map.getTile(tile.at.x + offset.x, tile.at.y + offset.y);
    return there != nullptr && !there->hasTexture(TEXTURE_CLIFF) &&
           (!there->hasTexture(TEXTURE_WATER) || std::ranges::all_of(tile.overlayKinds, crossesWater)) &&
           there->hasOverlayFor(tile.overlayKinds.data(), tile.overlayDamaged);
}

int32_t TilePaste::liftAt(EditorMap& map, const POINT& offset) const
{
    const POINT from = middle();
    const EditorTile* there = map.getTile(from.x + offset.x, from.y + offset.y);

    if (!_withGround || there == nullptr)
    {
        return 0;
    }

    int32_t lowest = EditorTile::MAX_ELEVATION;
    int32_t highest = 0;

    for (const CopiedTile& tile : _copy->tiles())
    {
        const auto [low, high] = std::ranges::minmax(tile.ground.Elevations);
        lowest = (std::min)(lowest, low);
        highest = (std::max)(highest, high);
    }

    if (lowest == 0)
    {
        return 0;
    }

    const int32_t up =
        (std::ranges::min)(there->elevations) - (std::ranges::min)(_copy->tileAt(from)->ground.Elevations);
    // The lowest ground is at 1, over water.
    return std::clamp(up, 1 - lowest, EditorTile::MAX_ELEVATION - highest);
}

std::vector<TileAction::TileRecord> TilePaste::changesAt(EditorMap& map, const POINT& offset) const
{
    std::vector<TileAction::TileRecord> changes;
    const std::vector<CopiedTile>& tiles = _copy->tiles();

    if (!_withGround)
    {
        for (const CopiedTile& copied : tiles)
        {
            if (copied.hasOverlay())
            {
                const int32_t col = copied.at.x + offset.x;
                const int32_t row = copied.at.y + offset.y;
                changes.push_back({col, row, *map.getTile(col, row)});
                EditorTile& tile = changes.back().tile;

                if (isSameShape(groundOf(tile), copied.ground))
                {
                    delete tile.overlay;
                    tile.overlay = overlayOf(copied);
                }
                else
                {
                    // Its look for the slope there (fitsGround).
                    tile.setOverlay(copied.overlayKinds.data(), copied.overlayDamaged);
                }
            }
        }

        return changes;
    }

    const int32_t lift = liftAt(map, offset);
    std::vector<MCGroundChange> stamp;

    for (const CopiedTile& copied : tiles)
    {
        const int32_t col = copied.at.x + offset.x;
        const int32_t row = copied.at.y + offset.y;
        changes.push_back({col, row, tileOf(copied, lift)});
        stamp.push_back({static_cast<size_t>(row * map.maxRow + col), groundOf(changes.back().tile)});
    }

    for (const MCGroundChange& around : MCGroundAround(groundOf(map), stamp, rulesNow()))
    {
        const auto tile = static_cast<int32_t>(around.Tile);
        const int32_t col = tile % map.maxRow;
        const int32_t row = tile / map.maxRow;
        changes.push_back({col, row, *map.getTile(col, row)});
        changeGround(changes.back().tile, around.Ground);
    }

    return changes;
}

void TilePaste::draw(EditorMap& map, const POINT& offset, const ToolCanvas& canvas, const std::vector<bool>& refused,
                     const uint8_t* fits, const uint8_t* doesNotFit)
{
    const std::vector<CopiedTile>& tiles = _copy->tiles();

    if (_drawn.empty())
    {
        _drawn.reserve(tiles.size());

        for (const CopiedTile& copied : tiles)
        {
            EditorTile& tile = _drawn.emplace_back(tileOf(copied, 0));

            if (tile.overlay != nullptr)
            {
                tile.overlay->tinted = 1;
            }
        }
    }

    const int32_t lift = liftAt(map, offset);

    for (size_t i = 0; i < tiles.size(); i++)
    {
        int32_t x = 0;
        int32_t y = 0;
        int32_t z = 0;

        if (!map.getVertex(tiles[i].at.x + offset.x, tiles[i].at.y + offset.y, &x, &y, &z))
        {
            continue;
        }

        EditorTile& tile = _drawn[i];
        const uint8_t* const tint = refused[i] ? doesNotFit : fits;
        int32_t viewX = 0;
        int32_t viewY = 0;
        map.mapToView(x, y, _withGround ? (tile.elevations[0] + lift) * elevationScale : z, &viewX, &viewY);
        viewX -= canvas.origin.x;
        viewY -= canvas.origin.y;

        if (_withGround)
        {
            tile.drawArt(canvas.bits, canvas.width, canvas.height, viewX, viewY, tint, VFX_NO_OUTLINE, canvas.zoom);
        }

        if (tile.overlay != nullptr)
        {
            tile.overlay->draw(canvas.bits, canvas.width, canvas.height, viewX + OVERLAY_SHIFT, viewY - OVERLAY_SHIFT,
                               tint, canvas.zoom);
        }
    }
}
