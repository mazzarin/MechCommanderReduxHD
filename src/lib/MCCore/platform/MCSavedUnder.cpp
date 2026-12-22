#include "stdafx.h"
#include "platform/MCSavedUnder.h"

namespace
{
    /// <summary>It stops saving once the cells saved pass this share of the window's (a half): drawn whole, it's cheaper.</summary>
    constexpr size_t MostSavedShareOf = 2;
    /// <summary>A cell's flag: not saved, saved, or being taken by the Save under way.</summary>
    constexpr uint8_t Unsaved = 0;
    constexpr uint8_t Saved = 1;
    constexpr uint8_t Taking = 2;
}

auto MCSavedUnder::Size(int32_t width, int32_t height) -> void
{
    _Width = std::max(width, 0);
    _Height = std::max(height, 0);
    _Across = (_Width + (1 << CellShiftX) - 1) >> CellShiftX;
    _Down = (_Height + (1 << CellShiftY) - 1) >> CellShiftY;
    _Saved.assign(static_cast<size_t>(_Across) * static_cast<size_t>(_Down), Unsaved);
    _Pixels.resize(static_cast<size_t>(_Width) * static_cast<size_t>(_Height));
    _SavedCount = 0;
    _Lost = false;
    _Zeroed = false;
    Changes.Size(_Width, _Height);
}

auto MCSavedUnder::CopyBox(const uint8_t* from, uint8_t* to, const MCRect& box) const -> void
{
    const auto stride = static_cast<size_t>(_Width);
    const auto width = static_cast<size_t>(box.X1 - box.X0 + 1);
    size_t at = static_cast<size_t>(box.Y0) * stride + static_cast<size_t>(box.X0);

    for (int32_t y = box.Y0; y <= box.Y1; y++, at += stride)
    {
        std::memcpy(to + at, from + at, width);
    }
}

template <typename Each> auto MCSavedUnder::EachCellRow(std::span<const MCRect> boxes, Each&& each) -> void
{
    for (const MCRect& box : boxes)
    {
        const MCRect cut{std::max(box.X0, 0), std::max(box.Y0, 0), std::min(box.X1, _Width - 1),
                         std::min(box.Y1, _Height - 1)};

        if (cut.X1 < cut.X0 || cut.Y1 < cut.Y0)
        {
            continue;
        }

        for (int32_t cellRow = cut.Y0 >> CellShiftY; cellRow <= cut.Y1 >> CellShiftY; cellRow++)
        {
            each(cellRow, &_Saved[static_cast<size_t>(cellRow) * static_cast<size_t>(_Across)], cut.X0 >> CellShiftX,
                 cut.X1 >> CellShiftX);
        }
    }
}

auto MCSavedUnder::Save(const MCWindow& window, std::span<const MCRect> boxes) -> void
{
    if (!On)
    {
        return;
    }

    // Something is drawn: the window holds more than zeros. Cleared, it has nothing to put back until drawn whole.
    _Zeroed = false;

    if (_Lost)
    {
        Changes.MarkAll();
        return;
    }

    if (window.Pixels == nullptr || window.XMax + 1 != _Width || window.YMax + 1 != _Height)
    {
        _Lost = true;
        On = false;
        Changes.MarkAll();
        return;
    }

    // The cells the boxes would add, first (marked as taken: one two boxes reach counted once).
    size_t adding = 0;
    EachCellRow(boxes,
                [&](int32_t cellRow, uint8_t* saved, int32_t first, int32_t last)
                {
                    // Drawn into, whether saved before or not.
                    Changes.MarkCells(cellRow, first, last);

                    for (int32_t col = first; col <= last; col++)
                    {
                        if (saved[col] == Unsaved)
                        {
                            saved[col] = Taking;
                            adding++;
                        }
                    }
                });

    if (adding == 0)
    {
        return;
    }

    // Past the most, none is saved (the window is drawn whole, cheaper).
    if ((_SavedCount + adding) * MostSavedShareOf > _Saved.size())
    {
        EachCellRow(boxes, [](int32_t, uint8_t* saved, int32_t first, int32_t last)
                    { std::replace(saved + first, saved + last + 1, Taking, Unsaved); });
        _Lost = true;
        On = false;
        Changes.MarkAll();
        return;
    }

    const uint8_t* pixels = window.Pixels.get();
    EachCellRow(boxes,
                [&](int32_t cellRow, uint8_t* saved, int32_t first, int32_t last)
                {
                    for (int32_t col = first; col <= last;)
                    {
                        if (saved[col] != Taking)
                        {
                            col++;
                            continue;
                        }

                        // A run of cells taken, copied a row at a time.
                        const int32_t start = col;

                        while (col <= last && saved[col] == Taking)
                        {
                            saved[col++] = Saved;
                        }

                        CopyBox(pixels, _Pixels.data(),
                                MCRect{start << CellShiftX, cellRow << CellShiftY,
                                       std::min((col << CellShiftX) - 1, _Width - 1),
                                       std::min(((cellRow + 1) << CellShiftY) - 1, _Height - 1)});
                    }
                });
    _SavedCount += adding;
}

auto MCSavedUnder::Cleared() -> void
{
    std::ranges::fill(_Saved, Unsaved);
    _SavedCount = 0;
    _Lost = true;
    _Zeroed = true;
    Changes.MarkAll();
    // On, so that a draw before the window is drawn again is seen (it's no longer zeros); nothing is saved, as lost.
    On = true;
}

auto MCSavedUnder::PutBack(MCWindow& window) -> int64_t
{
    if (_SavedCount == 0)
    {
        return 0;
    }

    if (window.Pixels == nullptr || window.XMax + 1 != _Width || window.YMax + 1 != _Height)
    {
        Drop();
        _Lost = true;
        return 0;
    }

    int64_t written = 0;
    uint8_t* pixels = window.Pixels.get();

    for (int32_t cellRow = 0; cellRow < _Down; cellRow++)
    {
        uint8_t* saved = &_Saved[static_cast<size_t>(cellRow) * static_cast<size_t>(_Across)];

        for (int32_t col = 0; col < _Across;)
        {
            if (saved[col] == Unsaved)
            {
                col++;
                continue;
            }

            const int32_t first = col;

            while (col < _Across && saved[col] != Unsaved)
            {
                saved[col++] = Unsaved;
            }

            const MCRect box{first << CellShiftX, cellRow << CellShiftY, std::min((col << CellShiftX) - 1, _Width - 1),
                             std::min(((cellRow + 1) << CellShiftY) - 1, _Height - 1)};
            CopyBox(_Pixels.data(), pixels, box);
            Changes.MarkCells(cellRow, first, col - 1);
            written += static_cast<int64_t>(box.X1 - box.X0 + 1) * static_cast<int64_t>(box.Y1 - box.Y0 + 1);
        }
    }

    _SavedCount = 0;
    return written;
}

auto MCSavedUnder::Drop() -> void
{
    std::ranges::fill(_Saved, Unsaved);
    _SavedCount = 0;
    _Lost = false;
    _Zeroed = false;
}
