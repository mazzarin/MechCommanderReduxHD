#pragma once

#include <cmath>
#include <cstdint>

/// <summary>
/// Port-only (SPEC-mission-save.md): a place on a map's picture, as shares of its sides from its top left: the same on
/// the tactical map's picture and on the briefing map's, each the whole of the other at its own size.
/// </summary>
struct MCMapPlace
{
    float X = 0.0f;
    float Y = 0.0f;

    bool operator==(const MCMapPlace&) const = default;
};

/// <summary>The tactical map's fixed layout and the event types it handles (shared by its source files).</summary>
namespace MCTacmapLayout
{
    /// <summary>The event types of MCGuiEvent::Type the tactical map handles.</summary>
    inline constexpr int32_t EventLeftDown = 1;
    inline constexpr int32_t EventLeftUp = 4;
    inline constexpr int32_t EventMouseMove = 7;
    inline constexpr int32_t EventKeyUp = 8;
    inline constexpr int32_t EventResize = 0x12;
    inline constexpr int32_t EventTimer = 0x13;
    inline constexpr int32_t EventCallback = 0x14;
    inline constexpr int32_t EventZoomIn = 0x1a;
    inline constexpr int32_t EventZoomOut = 0x1b;

    /// <summary>The tactical map's centre in MFD pixels (the floats at 0x0078426c and 0x00784268).</summary>
    inline constexpr float MapCenterX = 71.0f;
    inline constexpr float MapCenterY = 99.0f;
    /// <summary>1/260: meters per pixel at zoom 1 from the map's diagonal (0x00784274).</summary>
    inline constexpr float DiagonalToPixels = 1.0f / 260.0f;

    /// <summary>A map's diagonal in metres: <paramref name="vertexSide"/> vertices square, <paramref name="metersPerVertex"/> apart.</summary>
    inline float MapDiagonalMeters(int32_t vertexSide, float metersPerVertex)
    {
        const float side = static_cast<float>(vertexSide) * static_cast<float>(vertexSide);
        return std::sqrt(side + side) * metersPerVertex;
    }

    /// <summary>1/130: the map picture's pixels per MFD pixel at zoom 1 (0x00784270).</summary>
    inline constexpr float PictureToPixels = 1.0f / 130.0f;
    /// <summary>cos 45 degrees (0x0077f0cc; 0x0077f0c4 holds its negative).</summary>
    inline constexpr float MapRotation = 0.70710677f;
    /// <summary>Half the map area's side, and the side (0x007849f8, 0x007849fc).</summary>
    inline constexpr float MapHalfSide = 65.0f;
    inline constexpr float MapPictureSide = 130.0f;
    /// <summary>The map area's top-left corner in MFD pixels (0x0077a538, 0x0078427c).</summary>
    inline constexpr float MapLeft = 6.0f;
    inline constexpr float MapTop = 34.0f;

    /// <summary>
    /// The DATA page's part diagram (MCTacticalMap::DrawInfoPage): its ground's top left in MFD pixels and its size (the
    /// mfddwn pictures), and the point its shapes' frames are drawn from (each placed by its header from there).
    /// </summary>
    inline constexpr int32_t DiagramLeft = 6;
    inline constexpr int32_t DiagramTop = 0x5d;
    inline constexpr int32_t DiagramWidth = 130;
    inline constexpr int32_t DiagramHeight = 108;
    inline constexpr int32_t DiagramPartsX = 0x22;
    inline constexpr int32_t DiagramPartsY = 0x65;
    /// <summary>
    /// The unit's effectiveness bar over the diagram (MCTacticalMap::DrawBar): its box in MFD pixels, and its length at
    /// full effectiveness.
    /// </summary>
    inline constexpr int32_t DiagramBarLeft = 0x22;
    inline constexpr int32_t DiagramBarTop = 0x5f;
    inline constexpr int32_t DiagramBarRight = 0x6d;
    inline constexpr int32_t DiagramBarBottom = 0x61;
    inline constexpr float DiagramBarLength = 75.0f;
}
