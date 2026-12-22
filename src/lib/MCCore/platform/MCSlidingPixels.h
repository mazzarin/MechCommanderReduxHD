#pragma once
#include "vfx/MCVfx.h"

/// <summary>
/// Port-only (Redux HD; the software renderer): a window whose picture moves by moving where its first pixel is, not its
/// pixels. The window's rows follow each other in memory, so the picture moved by (dx, dy) is the same memory read from
/// dy rows and dx pixels earlier: with room before its first pixel and after its last (<see cref="MCWindow::Room"/>), a
/// pan moves nothing. The pixels a move uncovers are whatever was there, as after a copy: the caller draws them. When the
/// room on one side runs out the pixels are moved once, to the middle of it. A new size (a zoom) moves them too, each row
/// to its new length, and keeps the picture.
/// </summary>
class MCSlidingPixels
{
public:
    /// <summary>
    /// Makes <paramref name="window"/> <paramref name="width"/> x <paramref name="height"/> zeros, in the pixels it has
    /// when they hold that many and enough room, else in new ones; with <paramref name="withRoom"/>, in the middle of
    /// room for its own size again, half on each side.
    /// </summary>
    static void Make(MCWindow& window, int32_t width, int32_t height, bool withRoom);

    /// <summary>
    /// Makes <paramref name="window"/>, which has pixels, <paramref name="width"/> x <paramref name="height"/> with its
    /// picture kept: the pixel at (x, y) is at (x + <paramref name="dx"/>, y + <paramref name="dy"/>) now, those that
    /// aren't in the window any more are lost, and the rest are zeros. With room, as <see cref="Make"/> gives it. The rows
    /// stay as long as the window is wide, so each is moved.
    /// </summary>
    static void Resize(MCWindow& window, int32_t width, int32_t height, int32_t dx, int32_t dy);

    /// <summary>
    /// Moves the picture by (<paramref name="dx"/>, <paramref name="dy"/>), less than its width and height. Returns whether
    /// its room was enough, false when its pixels had to be moved.
    /// </summary>
    static bool Move(MCWindow& window, int32_t dx, int32_t dy);

    /// <summary>Puts the window in the middle of its room, its picture lost: for a caller about to draw all of it.</summary>
    static void Centre(MCWindow& window);
};
