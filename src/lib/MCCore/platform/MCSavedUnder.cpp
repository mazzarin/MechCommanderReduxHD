#include "stdafx.h"
#include "platform/MCSavedUnder.h"

auto MCSavedUnder::Size(int32_t width, int32_t height) -> void
{
    _Grid = MCCellGrid::Moving(width, height);
    _Drawn.assign(_Grid.Count(), Bare);
    _Slots.resize(_Grid.Count());
    std::iota(_Slots.begin(), _Slots.end(), uint32_t{0});

    if (_Pixels.size() < _Grid.Count() * CellPixels)
    {
        _Pixels.resize(_Grid.Count() * CellPixels);
    }

    _Lost = false;
    _Zeroed = false;
    Changes.Size(_Grid.Width, _Grid.Height);
}

template <typename Each> auto MCSavedUnder::EachRow(int32_t column, int32_t row, Each&& each) const -> int64_t
{
    const MCRect box = _Grid.BoxOf(row, column, column);

    if (MCIsEmpty(box))
    {
        return 0;
    }

    const auto width = static_cast<size_t>(box.X1 - box.X0 + 1);
    // Where the cut cell lies in the whole one.
    const int32_t left = box.X0 - _Grid.FirstX() - (column << MCCellGrid::ShiftX);
    const int32_t top = box.Y0 - _Grid.FirstY() - (row << MCCellGrid::ShiftY);
    size_t saved = static_cast<size_t>(_Slots[_Grid.At(column, row)]) * CellPixels +
                   static_cast<size_t>((top << MCCellGrid::ShiftX) + left);
    size_t at = static_cast<size_t>(box.Y0) * static_cast<size_t>(_Grid.Width) + static_cast<size_t>(box.X0);

    for (int32_t y = box.Y0; y <= box.Y1; ++y)
    {
        each(at, saved, width);
        at += static_cast<size_t>(_Grid.Width);
        saved += size_t{1} << MCCellGrid::ShiftX;
    }

    return static_cast<int64_t>(width) * (box.Y1 - box.Y0 + 1);
}

auto MCSavedUnder::Take(const MCWindow& window, int32_t column, int32_t row) -> void
{
    const uint8_t* const pixels = window.Pixels.get();
    EachRow(column, row,
            [&](size_t at, size_t saved, size_t width) { std::memcpy(_Pixels.data() + saved, pixels + at, width); });
}

auto MCSavedUnder::Lay(MCWindow& window, int32_t column, int32_t row) const -> int64_t
{
    uint8_t* const pixels = window.Pixels.get();
    return EachRow(column, row, [&](size_t at, size_t saved, size_t width)
                   { std::memcpy(pixels + at, _Pixels.data() + saved, width); });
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

    if (!Fits(window))
    {
        Lose();
        On = false;
        return;
    }

    for (const MCRect& box : boxes)
    {
        Changes.Mark(box);
        const MCRect cells = _Grid.CellsOf(box);

        for (int32_t row = cells.Y0; row <= cells.Y1; ++row)
        {
            for (int32_t column = cells.X0; column <= cells.X1; ++column)
            {
                uint64_t& drawn = _Drawn[_Grid.At(column, row)];

                if (drawn == Bare)
                {
                    Take(window, column, row);
                }

                drawn = Unknown;
            }
        }
    }
}

auto MCSavedUnder::Cleared() -> void
{
    Lose();
    _Zeroed = true;
    // On, so that a draw before the window is drawn again is seen (it's no longer zeros); nothing is saved, as lost.
    On = true;
}

auto MCSavedUnder::Lose() -> void
{
    std::ranges::fill(_Drawn, Bare);
    _Lost = true;
    Changes.MarkAll();
}

auto MCSavedUnder::Move(int32_t dx, int32_t dy) -> void
{
    const auto [columns, rows] = _Grid.Move(dx, dy);

    if (columns == 0 && rows == 0)
    {
        return;
    }

    // Each cell takes what's now where it was, round the grid's edges: a cell that came in is bare, in the place of one
    // that left.
    _DrawnThen.swap(_Drawn);
    _SlotsThen.swap(_Slots);
    _Drawn.resize(_DrawnThen.size());
    _Slots.resize(_SlotsThen.size());
    const auto round = [](int32_t place, int32_t count) { return ((place % count) + count) % count; };

    for (int32_t row = 0; row < _Grid.Down; ++row)
    {
        for (int32_t column = 0; column < _Grid.Across; ++column)
        {
            const int32_t thenColumn = column - columns;
            const int32_t thenRow = row - rows;
            const size_t then = _Grid.At(round(thenColumn, _Grid.Across), round(thenRow, _Grid.Down));
            const bool stays = thenColumn >= 0 && thenColumn < _Grid.Across && thenRow >= 0 && thenRow < _Grid.Down;
            const size_t cell = _Grid.At(column, row);
            _Slots[cell] = _SlotsThen[then];
            _Drawn[cell] = stays ? _DrawnThen[then] : Bare;
        }
    }
}

auto MCSavedUnder::PutBack(MCWindow& window) -> int64_t
{
    return PutBack(window, _Grid.Window());
}

auto MCSavedUnder::PutBack(MCWindow& window, const MCRect& box) -> int64_t
{
    if (_Lost || !Fits(window))
    {
        Lose();
        return 0;
    }

    int64_t written = 0;
    const MCRect cells = _Grid.CellsOf(box);

    for (int32_t row = cells.Y0; row <= cells.Y1; ++row)
    {
        for (int32_t column = cells.X0; column <= cells.X1; ++column)
        {
            if (uint64_t& drawn = _Drawn[_Grid.At(column, row)]; drawn != Bare)
            {
                written += Lay(window, column, row);
                Changes.Mark(_Grid.BoxOf(row, column, column));
                drawn = Bare;
            }
        }
    }

    return written;
}

auto MCSavedUnder::CopyGround(const MCWindow& window, MCWindow& ground) const -> void
{
    SDL_assert(Fits(window) && Fits(ground));
    std::ranges::copy(window.Bytes(), ground.Bytes().begin());

    for (int32_t row = 0; row < _Grid.Down; ++row)
    {
        for (int32_t column = 0; column < _Grid.Across; ++column)
        {
            if (_Drawn[_Grid.At(column, row)] != Bare)
            {
                Lay(ground, column, row);
            }
        }
    }
}

auto MCSavedUnder::Start(MCWindow& window, int32_t column, int32_t row, uint64_t draws) -> void
{
    uint64_t& drawn = _Drawn[_Grid.At(column, row)];

    if (drawn != Bare)
    {
        Lay(window, column, row);
    }
    else if (draws != Bare)
    {
        Take(window, column, row);
    }

    drawn = draws;
}

auto MCSavedUnder::Drop() -> void
{
    std::ranges::fill(_Drawn, Bare);
    _Lost = false;
    _Zeroed = false;
}

auto MCSavedUnder::Forget() -> void
{
    std::ranges::replace_if(_Drawn, [](uint64_t drawn) { return drawn != Bare; }, Unknown);
}
