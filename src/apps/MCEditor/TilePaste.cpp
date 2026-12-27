#include "stdafx.h"
#include "TilePaste.h"
#include "EditorMap.h"
#include "MapOverlay.h"
#include "TileLibrary.h"
#include "vfx/vfxtile.h"

#include <ranges>
#include <span>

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

    /// <summary>
    /// Whether an overlay has a kind on a corner: one that the game's list of tiles has none for (EB-210) hasn't.
    /// </summary>
    bool hasKind(std::span<const int32_t, MCGroundTile::Corners> kinds)
    {
        return std::ranges::any_of(kinds, [](int32_t kind) { return kind != OVERLAY_NONE; });
    }

    /// <summary>Whether an overlay with <paramref name="kinds"/> on its corners goes over water.</summary>
    bool crossesWater(std::span<const int32_t, MCGroundTile::Corners> kinds)
    {
        const auto crosses = [](int32_t kind)
        {
            return kind == OVERLAY_NONE || kind == OVERLAY_BRIDGE || kind == OVERLAY_RAIL_BRIDGE ||
                   kind == OVERLAY_DOCK;
        };

        return hasKind(kinds) && std::ranges::all_of(kinds, crosses);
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

        // Port: also where the shore comes to it, as the water tool takes off what doesn't cross water.
        const bool gainsWater =
            !std::ranges::contains(before.Textures, TEXTURE_WATER) && tile.hasTexture(TEXTURE_WATER);

        if (!sameShape || (gainsWater && tile.overlay != nullptr && !crossesWater(tile.overlay->kinds)))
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
}

TilePaste::TilePaste(std::shared_ptr<const ObjectCopy> copy, bool withGround)
    : _copy(std::move(copy)), _withGround(withGround)
{
    const std::vector<CopiedTile>& tiles = _copy->tiles();

    if (tiles.empty())
    {
        return;
    }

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

    const CopiedTile& middle = *std::ranges::min_element(tiles, {}, distance);
    _middle = middle.at;
    _middleLowest = (std::ranges::min)(middle.ground.Elevations);
    _lowest = _middleLowest;
    _highest = _middleLowest;

    for (const CopiedTile& tile : tiles)
    {
        const auto [low, high] = std::ranges::minmax(tile.ground.Elevations);
        _lowest = (std::min)(_lowest, low);
        _highest = (std::max)(_highest, high);
    }
}

TilePaste::~TilePaste() = default;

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

    if (there == nullptr || there->hasTexture(TEXTURE_CLIFF) ||
        (there->hasTexture(TEXTURE_WATER) && !crossesWater(tile.overlayKinds)))
    {
        return false;
    }

    // One of no kind has its own look alone, for the slope it was on (changesAt).
    return hasKind(tile.overlayKinds)
               ? there->hasOverlayFor(tile.overlayKinds.data(), tile.overlayDamaged)
               : isSameShape(groundOf(*there), tile.ground) && tileLibrary->hasArt(tile.overlayTileId);
}

int32_t TilePaste::liftAt(EditorMap& map, const POINT& offset) const
{
    const EditorTile* there = map.getTile(_middle.x + offset.x, _middle.y + offset.y);

    if (!_withGround || there == nullptr || _lowest == 0)
    {
        return 0;
    }

    // The lowest ground is at 1, over water.
    return std::clamp((std::ranges::min)(there->elevations) - _middleLowest, 1 - _lowest,
                      EditorTile::MAX_ELEVATION - _highest);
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

bool TilePaste::draw(EditorMap& map, const POINT& offset, const ToolCanvas& canvas, const std::vector<bool>& refused,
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
    bool isShown = false;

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
            isShown |= tile.drawArt(canvas.bits, canvas.width, canvas.height, viewX, viewY, tint, VFX_NO_OUTLINE,
                                    canvas.zoom) != VFX_TILE_OUTSIDE;
        }

        if (tile.overlay != nullptr)
        {
            tile.overlay->draw(canvas.bits, canvas.width, canvas.height, viewX + OVERLAY_SHIFT, viewY - OVERLAY_SHIFT,
                               tint, canvas.zoom);
            isShown |= viewX > 0 && viewX < canvas.width && viewY > 0 && viewY < canvas.height;
        }
    }

    return isShown;
}
