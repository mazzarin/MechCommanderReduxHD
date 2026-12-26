#pragma once

#include <cstdint>

#include "terrain/MCMapPictureRaster.h"

class EditorMap;

// The ground of the map command's picture (MapPicture.h): its colors, its slopes' light, and what's laid on it.

/// <summary>A place in a picture, in pixels; its right and bottom are past it.</summary>
struct PictureBox
{
    int32_t left = 0;
    int32_t top = 0;
    int32_t right = 0;
    int32_t bottom = 0;

    bool meets(const PictureBox& other) const
    {
        return left < other.right && other.left < right && top < other.bottom && other.top < bottom;
    }

    bool isIn(const PictureBox& other) const
    {
        return left >= other.left && top >= other.top && right <= other.right && bottom <= other.bottom;
    }
};

/// <summary>A tile of the map, with its first pixel and its pixels a side.</summary>
struct PictureTile
{
    int32_t col = 0;
    int32_t row = 0;
    int32_t left = 0;
    int32_t top = 0;
    int32_t size = 0;
};

/// <summary>The dark edge of whatever is drawn on the ground.</summary>
inline constexpr MCMapPictureRaster::MCRgb PICTURE_INK = {18, 18, 20};

/// <summary><paramref name="a"/> with <paramref name="share"/> of <paramref name="b"/> over it.</summary>
MCMapPictureRaster::MCRgb mixedColor(const MCMapPictureRaster::MCRgb& a, const MCMapPictureRaster::MCRgb& b,
                                     double share);
/// <summary>The color of the open map's most common ground: grass, or sand.</summary>
MCMapPictureRaster::MCRgb plainGroundColor();

/// <summary>
/// Paints <paramref name="tile"/> of <paramref name="map"/>, the part of it in <paramref name="frame"/>: its ground, lit
/// from the top left, its water, and the roads, walls, bridges and forest on it.
/// </summary>
void paintGroundTile(MCMapPictureRaster::MCImage& image, EditorMap& map, const PictureTile& tile,
                     const PictureBox& frame);
