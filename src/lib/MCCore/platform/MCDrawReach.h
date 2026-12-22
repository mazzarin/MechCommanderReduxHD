#pragma once
#include "platform/MCRenderer.h"

/// <summary>
/// Port-only (Redux HD; the software renderer): the box of window pixels a command writes, inclusive (empty, X1 &lt; X0
/// or Y1 &lt; Y0, when it writes none): what a draw is saved or marked by (MCSavingRenderer), and which of the screen's
/// cells it's in (MCKeptScreen). A shape's comes from its kept columns (MCShapeColumns).
/// </summary>
MCRect MCReachOf(const MCCopyCommand& command);
MCRect MCReachOf(const MCAlphaBlitCommand& command);
MCRect MCReachOf(const MCShapeBlitCommand& command);
MCRect MCReachOf(const MCShapeCommand& command);
MCRect MCReachOf(const MCFastShapeCommand& command);
MCRect MCReachOf(const MCTileCommand& command);
MCRect MCReachOf(const MCPolygonCommand& command);
MCRect MCReachOf(const MCMapQuadCommand& command);
MCRect MCReachOf(const MCGlyphCommand& command);

/// <summary>Whether <paramref name="box"/> holds no pixel.</summary>
inline bool MCIsEmpty(const MCRect& box)
{
    return box.X1 < box.X0 || box.Y1 < box.Y0;
}

/// <summary>The pixels in both boxes (empty when they don't meet).</summary>
inline MCRect MCCommonBox(const MCRect& a, const MCRect& b)
{
    return MCRect{std::max(a.X0, b.X0), std::max(a.Y0, b.Y0), std::min(a.X1, b.X1), std::min(a.Y1, b.Y1)};
}

/// <summary>Whether <paramref name="box"/> holds all of <paramref name="part"/>.</summary>
inline bool MCHolds(const MCRect& box, const MCRect& part)
{
    return box.X0 <= part.X0 && box.Y0 <= part.Y0 && box.X1 >= part.X1 && box.Y1 >= part.Y1;
}

/// <summary>
/// <paramref name="box"/> a pixel wider all round than its command says it writes (rounding, quirks), as a draw is saved
/// and marked.
/// </summary>
inline MCRect MCWidened(const MCRect& box)
{
    constexpr int32_t Margin = 1;
    return MCRect{box.X0 - Margin, box.Y0 - Margin, box.X1 + Margin, box.Y1 + Margin};
}
