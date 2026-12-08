#pragma once

#include "lib/MCVector3D.h"
#include "platform/MCWin32Defs.h"
#include "terrain/MCTacticalMapLayout.h"
#include "vfx/MCVfx.h"

#include <cstdint>
#include <memory>

class MCGuiPort;

/// <summary>
/// Port-only (Redux HD): where the minimap's square lies on the pane it is drawn on, in the pane's pixels: 1998's MFD
/// has it at (6, 34), 130 pixels a side; MODERN's deck has its own.
/// </summary>
struct MCMinimapSquare
{
    int32_t Left = static_cast<int32_t>(MCTacmapLayout::MapLeft);
    int32_t Top = static_cast<int32_t>(MCTacmapLayout::MapTop);
    int32_t Side = static_cast<int32_t>(MCTacmapLayout::MapPictureSide);
};

/// <summary>
/// The tactical map's projection: how a world position maps to the map's pixels at a zoom and scroll. The map is
/// drawn turned 45 degrees (north-east up), the whole map's diagonal across the square's side at 1x.
/// </summary>
struct MCTacmapProjection
{
    /// <summary>Meters per map pixel at the current zoom.</summary>
    float MetersPerPixel = 0.0f;
    /// <summary>Zoom factor: 1, 2, 4 or 8.</summary>
    int32_t Zoom = 1;
    /// <summary>The map picture's size (from its TGA).</summary>
    int32_t MapWidth = 0;
    int32_t MapHeight = 0;
    /// <summary>The map picture's scroll position.</summary>
    int32_t ScrollX = 0;
    int32_t ScrollY = 0;
    /// <summary>Port-only (Redux HD): the square the map is drawn in (1998's MFD's unless said).</summary>
    MCMinimapSquare Square;

    /// <summary>
    /// Converts a world position to map pixels: with <paramref name="scrolled"/>, the pane's pixels at the zoom and
    /// scroll; without, pixels of the whole map's square, whatever the zoom. Z is scaled the same way.
    /// </summary>
    void WorldToMap(MCVector3D& pos, bool scrolled) const;

    /// <summary>The inverse of <see cref="WorldToMap"/> on the ground plane (Z becomes 0).</summary>
    void MapToWorld(MCVector3D& pos, bool scrolled) const;
};

/// <summary>
/// Port-only (Redux HD): the battle's minimap, the one piece of the battle's interface both styles share (SPEC-menus.md,
/// "How it's built"): the mission's map picture with the fog, the views' boxes, the units and the objectives drawn
/// over it, at its zoom and scroll. 1998 kept it in the tactical map's MAP page; the battle model owns it now, opened
/// with the mission's terrain, and CLASSIC's map page and MODERN's deck each draw it in their own square.
/// </summary>
class MCMinimap
{
public:
    MCMinimap();
    ~MCMinimap();
    MCMinimap(const MCMinimap&) = delete;
    MCMinimap& operator=(const MCMinimap&) = delete;

    /// <summary>Reads the mission's map picture (<c>&lt;terrainName&gt;.tga</c>) and starts at 1x, as 1998's map did.</summary>
    void Load();

    /// <summary>The map's projection at its zoom and scroll, in <see cref="Square"/>.</summary>
    MCTacmapProjection Projection() const
    {
        return MCTacmapProjection{MetersPerPixel, Zoom, MapWidth, MapHeight, ScrollX, ScrollY, Square};
    }

    /// <summary>
    /// Converts a world position to map pixels (rotated 45 degrees): with <paramref name="scrolled"/>, the pane's
    /// pixels at the current zoom and scroll; without, pixels of the whole map's square
    /// (<see cref="MCTacmapProjection::WorldToMap"/>).
    /// </summary>
    void WorldToTacMap(MCVector3D& pos, bool scrolled) const;
    /// <summary>The inverse of <see cref="WorldToTacMap"/>, standing the point on the ground.</summary>
    void TacMapToWorld(MCVector3D& pos, bool scrolled) const;

    /// <summary>Scrolls the map picture; each axis only moves if the zoomed view stays on the picture.</summary>
    void ScrollMap(int32_t dx, int32_t dy);
    /// <summary>
    /// Whether <see cref="ScrollMap"/> by (<paramref name="dx"/>, <paramref name="dy"/>) would move the map: there is
    /// more of it that way while zoomed (none at the whole map).
    /// </summary>
    bool CanScroll(int32_t dx, int32_t dy) const;
    /// <summary>
    /// Jumps the scroll to (<paramref name="x"/>, <paramref name="y"/>), then steps back towards the old position (by
    /// the scroll speed) until the view is on the picture.
    /// </summary>
    void SetScrollMapPosition(int32_t x, int32_t y);
    /// <summary>Zooms in a step, at most 8x.</summary>
    /// <returns>Whether it zoomed (8x zooms no further).</returns>
    bool ZoomIn();
    /// <summary>Zooms out a step, at least 1x.</summary>
    /// <returns>Whether it zoomed (1x zooms no further).</returns>
    bool ZoomOut();
    /// <summary>
    /// Draws the map on <paramref name="frame"/> in <see cref="Square"/>: the picture, scrolled and zoomed, the fog of
    /// war, what each camera sees, then the objectives, units and contacts (<see cref="DrawObjects"/>). Port-only (Redux
    /// HD): <paramref name="screenX"/>, <paramref name="screenY"/>, the frame's top left on the screen, where CLASSIC's
    /// words set the objectives' numbers (MCClassicWords).
    /// </summary>
    void Draw(MCPane& frame, int32_t screenX = 0, int32_t screenY = 0);
    /// <summary>Draws the objectives, units, contacts and sensor ranges on the map.</summary>
    void DrawObjects();
    /// <summary>Steps the objectives' markers' blink, five times a second, by the frame's length.</summary>
    static void StepBlink();
    /// <summary>
    /// Sets the square the map is drawn in on its pane, keeping the meters per pixel in step with its side and the
    /// zoom.
    /// </summary>
    void SetSquare(MCMinimapSquare square);

    /// <summary>Where the map is drawn on its pane (1998's MFD's unless set).</summary>
    MCMinimapSquare Square;
    /// <summary>Meters per map pixel at the current zoom.</summary>
    float MetersPerPixel = 0.0f;
    /// <summary>Vertices along the map's side (verticesBlockSide * blocksMapSide).</summary>
    int32_t MapVertexSide = 0;
    /// <summary>The map's diagonal in meters.</summary>
    float MapDiagonal = 0.0f;
    /// <summary>Zoom factor: 1, 2, 4 or 8.</summary>
    int32_t Zoom = 1;
    /// <summary>The map's scroll position.</summary>
    int32_t ScrollX = 0;
    int32_t ScrollY = 0;
    /// <summary>Accumulated by the zoom buttons (half the map side over the zoom).</summary>
    int32_t ZoomOffset = 0;
    /// <summary>The map picture's size (from its TGA).</summary>
    int32_t MapWidth = 0;
    int32_t MapHeight = 0;
    /// <summary>Draw sensor/range circles around the units.</summary>
    bool ShowRanges = true;
    /// <summary>The map picture (<c>&lt;terrainName&gt;.tga</c>).</summary>
    std::unique_ptr<MCGuiPort> MapPort;
    /// <summary>The map's square as a pane on the window it is drawn on (set as it draws).</summary>
    MCPane MapPane = {};
    /// <summary>Port-only (Redux HD): the frame's top left on the screen as <see cref="Draw"/> was last given it.</summary>
    int32_t FrameScreenX = 0;
    int32_t FrameScreenY = 0;
    /// <summary>The markers' blink: lit, and the time since the last toggle (kept from mission to mission, as the
    /// original's globals were).</summary>
    static bool MarkersLit;
    static float MarkerBlinkTime;

private:
    /// <summary>After a zoom, recentres the map on the main camera (unless at 1x).</summary>
    void Recentre();
    /// <summary>The meters per pixel at <see cref="Zoom"/> across <see cref="Square"/>'s side.</summary>
    void SetMetersPerPixel();
};
