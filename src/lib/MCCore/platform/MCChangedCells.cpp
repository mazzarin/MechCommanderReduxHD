#include "stdafx.h"
#include "platform/MCChangedCells.h"

auto MCChangedCells::NextId() -> uint64_t
{
    static uint64_t last = 0;
    return ++last;
}

auto MCChangedCells::Size(int32_t width, int32_t height) -> void
{
    _Width = std::max(width, 0);
    _Height = std::max(height, 0);
    _Across = (_Width + (1 << ShiftX) - 1) >> ShiftX;
    _Down = (_Height + (1 << ShiftY) - 1) >> ShiftY;
    _Id = NextId();
    _Now = 1;
    _All = 0;
    _Marks.assign(static_cast<size_t>(_Across) * static_cast<size_t>(_Down), 0);
}

auto MCChangedCells::Mark(const MCRect& box) -> void
{
    const MCRect cut{std::max(box.X0, 0), std::max(box.Y0, 0), std::min(box.X1, _Width - 1),
                     std::min(box.Y1, _Height - 1)};

    if (cut.X1 < cut.X0)
    {
        return;
    }

    for (int32_t cellRow = cut.Y0 >> ShiftY; cut.Y0 <= cut.Y1 && cellRow <= cut.Y1 >> ShiftY; cellRow++)
    {
        MarkCells(cellRow, cut.X0 >> ShiftX, cut.X1 >> ShiftX);
    }
}
