#include "stdafx.h"
#include "platform/MCSavedUnder.h"

namespace
{
    /// <summary>It stops saving once the cells saved pass this share of the window's (a half): drawn whole, it's cheaper.</summary>
    constexpr size_t MostSavedShareOf = 2;
}

auto MCSavedUnder::Size(int32_t width, int32_t height) -> void
{
    _Width = std::max(width, 0);
    _Height = std::max(height, 0);
    _Across = (_Width + (1 << CellShiftX) - 1) >> CellShiftX;
    _Down = (_Height + (1 << CellShiftY) - 1) >> CellShiftY;
    _Saved.assign(static_cast<size_t>(_Across) * static_cast<size_t>(_Down), uint8_t{0});
    _Pixels.resize(static_cast<size_t>(_Width) * static_cast<size_t>(_Height));
    _SavedCount = 0;
    _Lost = false;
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

auto MCSavedUnder::Save(const MCWindow& window, const MCRect& box) -> void
{
    if (!On)
    {
        return;
    }

    if (window.Pixels == nullptr || window.XMax + 1 != _Width || window.YMax + 1 != _Height)
    {
        _Lost = true;
        On = false;
        return;
    }

    const MCRect cut{std::max(box.X0, 0), std::max(box.Y0, 0), std::min(box.X1, _Width - 1),
                     std::min(box.Y1, _Height - 1)};

    if (cut.X1 < cut.X0 || cut.Y1 < cut.Y0)
    {
        return;
    }

    const uint8_t* pixels = window.Pixels.get();
    const int32_t lastCol = cut.X1 >> CellShiftX;

    for (int32_t cellRow = cut.Y0 >> CellShiftY; cellRow <= cut.Y1 >> CellShiftY; cellRow++)
    {
        uint8_t* saved = &_Saved[static_cast<size_t>(cellRow) * static_cast<size_t>(_Across)];

        for (int32_t col = cut.X0 >> CellShiftX; col <= lastCol;)
        {
            if (saved[col] != 0)
            {
                col++;
                continue;
            }

            // A run of cells not yet saved, copied a row at a time.
            const int32_t first = col;

            while (col <= lastCol && saved[col] == 0)
            {
                saved[col++] = 1;
            }

            _SavedCount += static_cast<size_t>(col - first);
            CopyBox(pixels, _Pixels.data(),
                    MCRect{first << CellShiftX, cellRow << CellShiftY, std::min((col << CellShiftX) - 1, _Width - 1),
                           std::min(((cellRow + 1) << CellShiftY) - 1, _Height - 1)});
        }
    }

    if (_SavedCount * MostSavedShareOf > _Saved.size())
    {
        _Lost = true;
        On = false;
    }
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
            if (saved[col] == 0)
            {
                col++;
                continue;
            }

            const int32_t first = col;

            while (col < _Across && saved[col] != 0)
            {
                saved[col++] = 0;
            }

            const MCRect box{first << CellShiftX, cellRow << CellShiftY, std::min((col << CellShiftX) - 1, _Width - 1),
                             std::min(((cellRow + 1) << CellShiftY) - 1, _Height - 1)};
            CopyBox(_Pixels.data(), pixels, box);
            written += static_cast<int64_t>(box.X1 - box.X0 + 1) * static_cast<int64_t>(box.Y1 - box.Y0 + 1);
        }
    }

    _SavedCount = 0;
    return written;
}

auto MCSavedUnder::Drop() -> void
{
    std::ranges::fill(_Saved, uint8_t{0});
    _SavedCount = 0;
    _Lost = false;
}
