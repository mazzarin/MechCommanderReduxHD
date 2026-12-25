#include "stdafx.h"
#include "MapPictureGround.h"
#include "EditorMap.h"
#include "EditorTile.h"
#include "MapCommandParts.h"
#include "MapOverlay.h"
#include "TileLibrary.h"

#include <cmath>

namespace raster = MCMapPictureRaster;
using raster::MCPoint;
using raster::MCRgb;

namespace
{
    constexpr MCRgb FOREST_COLOR = {40, 66, 36};
    /// <summary>The ground's colors by TerrainTexture, as the game's look from afar: Port Arthur's, then Cermak's.</summary>
    constexpr std::array<std::array<MCRgb, TEXTURE_SLOTS>, 2> GROUND_COLORS = {{{{{128, 104, 76},
                                                                                  {88, 108, 60},
                                                                                  {106, 112, 66},
                                                                                  {118, 108, 96},
                                                                                  {92, 82, 72},
                                                                                  {44, 74, 108},
                                                                                  {150, 148, 142},
                                                                                  {150, 138, 66}}},
                                                                                {{{98, 92, 88},
                                                                                  {166, 140, 100},
                                                                                  {150, 122, 86},
                                                                                  {126, 104, 86},
                                                                                  {104, 82, 66},
                                                                                  {52, 80, 100},
                                                                                  {150, 148, 142},
                                                                                  {146, 132, 72}}}}};

    /// <summary>How a kind of overlay is drawn: a line along its tile's sides, or an area.</summary>
    struct OverlayLook
    {
        MCRgb color;
        /// <summary>Half the line's width in tiles; 0 for an area.</summary>
        double half = 0.0;
        double share = 1.0;
        /// <summary>Whether it has a dark edge.</summary>
        bool edged = false;
    };

    /// <summary>By OverlayKind.</summary>
    constexpr std::array<OverlayLook, OVERLAY_KINDS> OVERLAY_LOOKS = {{
        {.color = FOREST_COLOR, .share = 0.85},                  // forest
        {.color = {196, 192, 184}, .half = 0.10, .edged = true}, // wall
        {.color = {112, 112, 114}, .share = 0.95},               // runway
        {.color = {176, 132, 84}, .half = 0.08, .edged = true},  // wooden wall
        {.color = {120, 100, 90}, .half = 0.16, .edged = true},  // railroad bridge
        {.color = {70, 70, 74}, .half = 0.20},                   // paved road
        {.color = {160, 130, 92}, .half = 0.17},                 // dirt road; Cermak's fissures, below
        {.color = {150, 120, 84}, .half = 0.30, .edged = true},  // bridge
        {.color = {60, 48, 44}, .half = 0.08},                   // railroad
        {.color = {112, 100, 74}, .share = 0.35},                // rough
        {.color = {236, 234, 228}, .half = 0.15, .edged = true}, // heavy wall
        {.color = {126, 106, 82}, .share = 0.95},                // dock
    }};

    /// <summary>Cermak has cracks in the ground for Port Arthur's dirt roads.</summary>
    constexpr OverlayLook FISSURE_LOOK = {.color = {60, 42, 38}, .half = 0.09};

    /// <summary>How far an area reaches toward a side of its tile that hasn't its kind, from the middle, in tiles.</summary>
    constexpr double AREA_END = 0.42;
    constexpr double TILE_MIDDLE = 0.5;
    constexpr size_t TILE_SIDES = 4;
    /// <summary>The middles of a tile's sides, by an overlay's kinds: above, right, below and left.</summary>
    constexpr std::array<MCPoint, TILE_SIDES> SIDE_MIDDLES = {{{0.5, 0.0}, {1.0, 0.5}, {0.5, 1.0}, {0.0, 0.5}}};

    /// <summary>The light comes from the top left: how much a step up or down in a tile changes it.</summary>
    constexpr double SLOPE_LIGHT = 0.11;
    constexpr double LIGHT_LEAST = 0.55;
    constexpr double LIGHT_MOST = 1.45;
    /// <summary>High ground is a little lighter, up to this height.</summary>
    constexpr double HIGH_GROUND = 40.0;
    constexpr double HEIGHT_LIGHT = 0.28;
    constexpr double LOW_GROUND_LIGHT = 0.90;

    /// <summary>Whether the map open is one of Cermak's.</summary>
    bool isCermak()
    {
        return tileSetStringOffset != 0;
    }

    /// <summary>The slope at a vertex: how much higher the ground gets to the right and down, in a tile.</summary>
    MCPoint slopeAt(EditorMap& map, int32_t col, int32_t row)
    {
        const auto height = [&map](int32_t atCol, int32_t atRow)
        {
            return static_cast<double>(
                map.vertexElevation((std::clamp)(atCol, 0, map.maxRow - 1), (std::clamp)(atRow, 0, map.maxCol - 1)));
        };

        return {(height(col + 1, row) - height(col - 1, row)) / 2, (height(col, row + 1) - height(col, row - 1)) / 2};
    }

    /// <summary>A pixel's color with what's laid on its tile over it.</summary>
    MCRgb withLaid(MCRgb color, const MapOverlay& overlay, const MCPoint& at, int32_t size)
    {
        constexpr MCPoint MIDDLE = {TILE_MIDDLE, TILE_MIDDLE};

        for (int32_t kind = 0; kind < OVERLAY_KINDS; kind++)
        {
            if (!std::ranges::contains(overlay.kinds, kind))
            {
                continue;
            }

            const OverlayLook& look =
                kind == OVERLAY_DIRT_ROAD && isCermak() ? FISSURE_LOOK : OVERLAY_LOOKS[static_cast<size_t>(kind)];

            if (look.half <= 0.0)
            {
                const double across = at.X - TILE_MIDDLE;
                const double down = at.Y - TILE_MIDDLE;
                const bool isAcross = std::abs(across) > std::abs(down);
                const size_t side = isAcross ? (across > 0 ? 1 : 3) : (down > 0 ? 2 : 0);
                const double out = isAcross ? std::abs(across) : std::abs(down);
                const bool isIn = overlay.kinds[side] == kind || out < AREA_END;
                color = isIn ? mixedColor(color, look.color, look.share) : color;
                continue;
            }

            double distance = 1.0;

            for (size_t side = 0; side < TILE_SIDES; side++)
            {
                if (overlay.kinds[side] == kind)
                {
                    distance = (std::min)(distance, raster::SegmentDistance(at, MIDDLE, SIDE_MIDDLES[side]));
                }
            }

            const double pixels = (distance - look.half) * size;
            color = look.edged ? mixedColor(color, PICTURE_INK, (std::clamp)(1.5 - pixels, 0.0, 1.0) * 0.8) : color;
            color = mixedColor(color, look.color, (std::clamp)(0.5 - pixels, 0.0, 1.0) * look.share);
        }

        return color;
    }
}

MCRgb mixedColor(const MCRgb& a, const MCRgb& b, double share)
{
    return {a[0] + (b[0] - a[0]) * share, a[1] + (b[1] - a[1]) * share, a[2] + (b[2] - a[2]) * share};
}

MCRgb plainGroundColor()
{
    return GROUND_COLORS[isCermak() ? 1 : 0][TEXTURE_GRASS];
}

void paintGroundTile(raster::MCImage& image, EditorMap& map, const PictureTile& place, const PictureBox& frame)
{
    const auto& [col, row, left, top, size] = place;
    const EditorTile& tile = *map.getTile(col, row);
    const std::array<MCRgb, TEXTURE_SLOTS>& colors = GROUND_COLORS[isCermak() ? 1 : 0];
    const bool isPaved = tile.concIndex != -1 || tile.cropIndex != -1;
    // A tile's corners: its top left, top right, bottom left and bottom right.
    std::array<MCRgb, TILE_SIDES> corners;
    std::array<double, TILE_SIDES> water = {};
    std::array<double, TILE_SIDES> light = {};

    for (size_t corner = 0; corner < TILE_SIDES; corner++)
    {
        const auto at = static_cast<int32_t>(corner);
        const uint8_t texture = isPaved ? groundOf(tile) : tile.textures[corner];
        corners[corner] = colors[texture < TEXTURE_SLOTS && texture != TEXTURE_WATER ? texture : TEXTURE_DIRT];
        water[corner] = !isPaved && hasWaterAt(tile, at) ? 1.0 : 0.0;
        const MCPoint slope = slopeAt(map, col + at % 2, row + at / 2);
        const double height = (std::min)(static_cast<double>(tile.elevations[corner]), HIGH_GROUND) / HIGH_GROUND;
        light[corner] = (std::clamp)(LOW_GROUND_LIGHT + height * HEIGHT_LIGHT + SLOPE_LIGHT * (slope.X + slope.Y),
                                     LIGHT_LEAST, LIGHT_MOST);
    }

    for (int32_t py = (std::max)(top, frame.top); py < (std::min)(top + size, frame.bottom); py++)
    {
        for (int32_t px = (std::max)(left, frame.left); px < (std::min)(left + size, frame.right); px++)
        {
            const double u = (px - left + 0.5) / size;
            const double v = (py - top + 0.5) / size;
            const std::array<double, TILE_SIDES> share = {(1 - u) * (1 - v), u * (1 - v), (1 - u) * v, u * v};
            MCRgb color = {};
            double wet = 0.0;
            double lit = 0.0;

            for (size_t corner = 0; corner < TILE_SIDES; corner++)
            {
                color[0] += corners[corner][0] * share[corner];
                color[1] += corners[corner][1] * share[corner];
                color[2] += corners[corner][2] * share[corner];
                wet += water[corner] * share[corner];
                lit += light[corner] * share[corner];
            }

            color = {color[0] * lit, color[1] * lit, color[2] * lit};
            // The shore is where the water and the ground are even, a pixel or two wide.
            const double shore = (std::clamp)((wet - 0.5) * size / 2 + 0.5, 0.0, 1.0);
            color = mixedColor(color, colors[TEXTURE_WATER], shore);

            if (tile.overlay != nullptr)
            {
                color = withLaid(color, *tile.overlay, {u, v}, size);
            }

            raster::PaintPixel(image, image.Index(px, py), color, 1.0);
        }
    }
}
