#pragma once

#include <cstdint>
#include <optional>
#include <unordered_map>
#include <utility>

/// <summary>
/// Port-only (Redux HD): the numbers the objects of a map's file have in play (MCStructurePartId), which a finished
/// mission's scripts call them by. The game counts a tile's objects in the file's order, and that isn't by cell in a file the
/// 1998 editor wrote after a move; the editor's own rows count by cell (EditorMap::structureIndex), the order a save writes.
/// </summary>
class FileNumbers
{
public:
    /// <summary>A cell of the map: its column, then its row.</summary>
    using Cell = std::pair<int32_t, int32_t>;

    /// <summary>
    /// Counts the file's next object, of FIT id <paramref name="fitId"/> on vertex <paramref name="vertex"/> of block
    /// <paramref name="block"/>. It stands on <paramref name="cell"/>, or on none for one the editor can't place.
    /// </summary>
    void add(int32_t fitId, int32_t block, int32_t vertex, std::optional<Cell> cell);

    /// <summary>The cell of the object the game numbers <paramref name="partId"/>; none where the editor has none.</summary>
    std::optional<Cell> cellOf(int32_t partId) const { return find(_inPlay, partId); }
    /// <summary>
    /// The cell of the object the 1998 editor numbered <paramref name="partId"/>, where the game's number for it is
    /// another: it counted the mines on the tile, and the game passes over them (EB-142).
    /// </summary>
    std::optional<Cell> cellOfOld(int32_t partId) const { return find(_old, partId); }
    /// <summary>Every object's cell, by the number the game gives it.</summary>
    const std::unordered_map<int32_t, Cell>& inPlay() const { return _inPlay; }

private:
    using Cells = std::unordered_map<int32_t, Cell>;

    /// <summary>How many of a tile's objects are counted, and how many of those have a number in play.</summary>
    struct Count
    {
        int32_t all = 0;
        int32_t inPlay = 0;
    };

    static std::optional<Cell> find(const Cells& cells, int32_t partId);

    /// <summary>By the tile's first number.</summary>
    std::unordered_map<int32_t, Count> _onTile;
    Cells _inPlay;
    Cells _old;
};
