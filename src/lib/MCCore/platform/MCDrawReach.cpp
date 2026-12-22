#include "stdafx.h"
#include "platform/MCDrawReach.h"
#include "platform/MCShapeColumns.h"
#include "platform/MCSoftwareRenderer.h"

namespace
{
    constexpr MCRect NoBox{0, 0, -1, -1};

    /// <summary>
    /// The fillers' 16-bit reach: they place a vertex and step an edge by its width and height in 16 bits (EdgeXSlope, the
    /// 16.16 edges), so past it a row can land anywhere in the clip.
    /// </summary>
    constexpr int64_t Most16 = INT16_MAX;

    /// <summary>Whether a polygon's or quad's corners and sides lie within the fillers' 16 bits.</summary>
    bool Fits16(const MCRect& corners)
    {
        const auto wide = [](int32_t a, int32_t b) { return int64_t{b} - int64_t{a}; };
        const auto far = [](int32_t a) { return std::abs(int64_t{a}); };
        return std::max(wide(corners.X0, corners.X1), wide(corners.Y0, corners.Y1)) <= Most16 &&
               std::max({far(corners.X0), far(corners.X1), far(corners.Y0), far(corners.Y1)}) <= Most16;
    }

    /// <summary>The box round <paramref name="corners"/> (each with an <c>X</c> and a <c>Y</c>; one at least).</summary>
    template <typename Corner> MCRect BoxRound(std::span<const Corner> corners)
    {
        const auto [left, right] = std::ranges::minmax(corners | std::views::transform(&Corner::X));
        const auto [top, bottom] = std::ranges::minmax(corners | std::views::transform(&Corner::Y));
        return MCRect{left, top, right, bottom};
    }
}

MCRect MCReachOf(const MCCopyCommand& command)
{
    const MCRect& from = command.SourceRect;
    return MCRect{command.X, command.Y, command.X + from.X1 - from.X0, command.Y + from.Y1 - from.Y0};
}

MCRect MCReachOf(const MCAlphaBlitCommand& command)
{
    // Columns x Rows from its corner, or half of each.
    const int32_t halved = command.FullSize ? 0 : 1;
    return MCRect{command.Left, command.Top, command.Left + (command.Columns >> halved) - 1,
                  command.Top + (command.Rows >> halved) - 1};
}

MCRect MCReachOf(const MCShapeBlitCommand& command)
{
    return MCReachOf(command.Blit);
}

MCRect MCReachOf(const MCShapeCommand& command)
{
    return MCShapeColumns::Instance().Reach(command);
}

MCRect MCReachOf(const MCFastShapeCommand& command)
{
    // Each row writes at most Limit pixels from the shape's left or, clipped on the left, the clip's.
    const int32_t left = command.LeftSkip > 0 ? command.ClipX0 : command.StartX;
    return MCRect{left, command.Top, left + command.Limit - 1, command.Top + command.EndRow - command.FirstRow - 1};
}

MCRect MCReachOf(const MCTileCommand& command)
{
    return MCTileReach(command);
}

MCRect MCReachOf(const MCPolygonCommand& command)
{
    if (command.Vertices.empty())
    {
        return NoBox;
    }

    const MCRect box = BoxRound(command.Vertices);
    return Fits16(box) ? MCRect{command.OriginX + box.X0, command.OriginY + box.Y0, command.OriginX + box.X1,
                                command.OriginY + box.Y1}
                       : MCRect{command.OriginX, command.OriginY, command.OriginX + command.XMax,
                                command.OriginY + command.YMax};
}

MCRect MCReachOf(const MCMapQuadCommand& command)
{
    const MCRect box = BoxRound(std::span<const MCMapQuadVertex>(command.Corners));
    return Fits16(box) ? MCCommonBox(box, command.Clip) : command.Clip;
}

MCRect MCReachOf(const MCGlyphCommand& command)
{
    return MCRect{command.X, command.Y, command.X + command.Columns - 1, command.Y + command.Rows - 1};
}
