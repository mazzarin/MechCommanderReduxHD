#pragma once

#include "MapState.h"
#include "network/MCMapProblems.h"

#include <optional>
#include <vector>

class DrawnState;

/// <summary>What a view of the map shows: the view position at its middle, and its tile art level.</summary>
struct ViewPlace
{
    POINT middle = {};
    int32_t zoom = 0;
};

/// <summary>A placed piece that Find found: a building, unit or drop zone, or a wall or bridge with all its tiles.</summary>
struct FoundPiece
{
    /// <summary>
    /// What finds it on the map again (<see cref="pieceAt"/>); a wall's id is <c>WALL_TARGET_ID</c> and its kind, and its
    /// cell is on the tile nearest its middle.
    /// </summary>
    MCMapPiece piece;
    /// <summary>A wall's or bridge's tiles (column, row); none for the others.</summary>
    std::vector<POINT> tiles;

    bool isSame(const FoundPiece& other) const { return piece == other.piece; }
};

/// <summary>
/// Find on the map: the placed pieces whose name or kind matches what was typed (network/MCNameSearch.h), in the map's
/// order (by cell row, then column), and which of them is shown.
/// </summary>
/// <remarks>
/// Port-only (Redux HD). It keeps cells and ids, never objects, and looks again after each change to the map
/// (<see cref="update"/>), so nothing here outlives what was deleted.
/// </remarks>
class MapFind
{
public:
    /// <summary>Looks for <paramref name="text"/> from the next <see cref="update"/> on.</summary>
    void setText(const CString& text);
    /// <summary>
    /// Finds the pieces of <paramref name="map"/> again if the text or the map (<paramref name="state"/>) changed. The one
    /// shown stays shown while it is found, else the one nearest the middle of <paramref name="view"/> is.
    /// </summary>
    /// <returns>Whether it looked again.</returns>
    bool update(EditorMap& map, const MapState& state, const ViewPlace& view);
    /// <summary>
    /// Shows the piece <paramref name="delta"/> places on, round from the last to the first; nothing without one.
    /// </summary>
    void step(int32_t delta);
    /// <summary>The piece shown, or null when there is none.</summary>
    const FoundPiece* shown() const;
    /// <summary>
    /// The view position of <paramref name="found"/>'s middle at zoom level <paramref name="zoom"/>; nothing once it's
    /// gone from the map.
    /// </summary>
    static std::optional<POINT> middleOf(EditorMap& map, const FoundPiece& found, int32_t zoom);
    /// <summary>"4 of 10", "No matches", or empty with nothing typed.</summary>
    CString countText() const;
    /// <summary>
    /// Marks the pieces with corners: the one shown in orange, the others in light blue. What lies outside
    /// <paramref name="dc"/>, <paramref name="size"/> large, isn't drawn.
    /// </summary>
    void drawMarks(EditorMap& map, const POINT& origin, HDC dc, const SIZE& size, int32_t zoom) const;
    /// <summary>Adds to <paramref name="state"/> what <see cref="drawMarks"/> would mark now.</summary>
    void addMarks(EditorMap& map, DrawnState& state) const;

private:
    /// <summary>How far out a mark lies, in the map's pixels at full zoom, and one on a tile of a wall or bridge.</summary>
    static constexpr int32_t MARK_MARGIN = 12;
    static constexpr int32_t TILE_MARGIN = 0;

    CString _text;
    /// <summary>The map's state when it was last looked through, for <see cref="_text"/>; none once the text changed.</summary>
    std::optional<MapState> _state;
    std::vector<FoundPiece> _found;
    size_t _shown = 0;
};
