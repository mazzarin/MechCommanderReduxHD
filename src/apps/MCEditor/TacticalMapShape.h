#pragma once

class EditorMap;

// Port-only (Redux HD): where the tactical map's picture, the view's outline on it and a click on it are, for every
// system's pane of it.

/// <summary>The outline's colour, cyan.</summary>
inline constexpr COLORREF TACTICAL_OUTLINE_COLOR = RGB(0, 0xff, 0xff);
/// <summary>The colour of the map's corners, which its diamond leaves.</summary>
inline constexpr uint8_t TACTICAL_CORNER_COLOR = 0x10;
/// <summary>The space around the map in its pane, in pixels at the standard scale.</summary>
inline constexpr int32_t TACTICAL_MARGIN = 10;

/// <summary>The size of the tactical map of <paramref name="map"/>, in its own pixels.</summary>
SIZE tacticalMapSize(const EditorMap& map);
/// <summary>
/// Where a tactical map of <paramref name="size"/> shows in <paramref name="area"/>: as large as fits, in the middle at the
/// top; empty when there's no room.
/// </summary>
RECT tacticalMapPlace(const SIZE& size, const RECT& area);
/// <summary>The view's rectangle as the pane keeps it, of the one the view gives.</summary>
RECT tacticalViewRect(const RECT& rect);
/// <summary>Where that rectangle is on the map shown at <paramref name="place"/>.</summary>
RECT tacticalOutline(const RECT& view, const SIZE& size, const RECT& place);
/// <summary>The tactical map's point the view goes to by a click at <paramref name="point"/> (MapView::centreOnTactical).</summary>
POINT tacticalTarget(const POINT& point, const RECT& view, const SIZE& size, const RECT& place);
