#pragma once

#include <cstddef>
#include <cstdint>
#include <vector>

class EditorMap;

/// <summary>
/// Port-only (Redux HD): all that a picture of the map is drawn from, as numbers in the order they're added. A picture is
/// the same as the last where these are, and a view keeps it then (<see cref="MapView::drawMap"/>). Nothing else decides
/// that: whatever a drawing function starts to read goes in here too.
/// </summary>
class DrawnState
{
public:
    /// <summary>Empties it, keeping its room.</summary>
    void clear() { _values.clear(); }

    template <typename... Values> void add(Values... values) { (_values.push_back(static_cast<int64_t>(values)), ...); }

    /// <summary>
    /// What of <paramref name="map"/> is drawn: its tiles, its objects and what its mission and the tools mark, with the
    /// link lines when <paramref name="links"/>, and the movement map's cells when <paramref name="cells"/>.
    /// </summary>
    void addMap(EditorMap& map, bool links, bool cells);

    bool operator==(const DrawnState&) const = default;

private:
    void addBytes(const void* bytes, size_t size);
    void addColors();
    void addTiles(const EditorMap& map);
    void addObjects(EditorMap& map);
    void addMarks(const EditorMap& map);
    void addLinks(const EditorMap& map);
    void addCells(const EditorMap& map);

    std::vector<int64_t> _values;
};
