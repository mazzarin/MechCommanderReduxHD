#include "stdafx.h"
#include "FileNumbers.h"

#include "network/MCMapUnits.h"

void FileNumbers::add(int32_t fitId, int32_t block, int32_t vertex, std::optional<Cell> cell)
{
    Count& count = _onTile[MCStructurePartId(block, vertex, 0)];
    const int32_t old = count.all++;

    if (MCIsPassedOverOnMap(fitId))
    {
        return;
    }

    const int32_t number = count.inPlay++;

    if (!cell.has_value())
    {
        return;
    }

    // The objects past a tile's numbers all have its last: the first of them is meant.
    _inPlay.try_emplace(MCStructurePartId(block, vertex, number), *cell);

    if (old != number)
    {
        _old.try_emplace(MCStructurePartId(block, vertex, old), *cell);
    }
}

std::optional<FileNumbers::Cell> FileNumbers::find(const Cells& cells, int32_t partId)
{
    const auto cell = cells.find(partId);
    return cell != cells.end() ? std::optional(cell->second) : std::nullopt;
}
