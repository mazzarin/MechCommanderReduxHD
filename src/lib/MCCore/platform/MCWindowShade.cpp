#include "stdafx.h"
#include "platform/MCWindowShade.h"

namespace
{
    /// <summary>Changed cells of a row no further apart than this are in one box (what follows the changes keeps larger cells).</summary>
    constexpr int32_t JoinedCells = 16;
}

auto MCWindowShade::Even(int32_t width, int32_t height, uint8_t rest) -> MCWindowShade
{
    MCWindowShade shade;
    shade.Width = std::max(width, 0);
    shade.Height = std::max(height, 0);
    shade.Rest = rest;
    shade.Rows.resize(static_cast<size_t>((shade.Height + CellSize - 1) >> CellShift));
    return shade;
}

auto MCWindowShade::Of(const MCWindow& window) -> std::shared_ptr<const MCWindowShade>
{
    // (A window sized again keeps its last shade until it's drawn.)
    const bool fits =
        window.Shade != nullptr && window.Shade->Width == window.XMax + 1 && window.Shade->Height == window.YMax + 1;
    return fits ? window.Shade : nullptr;
}

auto MCWindowShade::Shown(const MCWindow& window) -> std::vector<uint8_t>
{
    const std::span<const uint8_t> pixels = window.Bytes();
    std::vector<uint8_t> shown(pixels.begin(), pixels.end());

    if (const std::shared_ptr<const MCWindowShade> shade = Of(window); shade != nullptr && !shown.empty())
    {
        const auto width = static_cast<size_t>(shade->Width);
        std::vector<int32_t> columns(width);
        std::ranges::iota(columns, 0);

        for (int32_t y = 0; y < shade->Height; ++y)
        {
            const size_t row = static_cast<size_t>(y) * width;
            shade->Map(std::span(shown).subspan(row, width), pixels.subspan(row, width), columns, y);
        }
    }

    return shown;
}

auto MCWindowShade::Map(std::span<uint8_t> out, std::span<const uint8_t> pixels, std::span<const int32_t> columns,
                        int32_t y) const -> void
{
    if (columns.empty())
    {
        return;
    }

    const MCRow& row = Rows[static_cast<size_t>(y >> CellShift)];
    const size_t count = std::min(out.size(), columns.size());
    const std::span<const uint8_t> tables(Tables);
    const std::span<const uint8_t> rest = tables.subspan(static_cast<size_t>(Rest) * TableSize, TableSize);

    if (row.Count == 0 || (columns.back() >> CellShift) < row.First || (columns.front() >> CellShift) >= row.End())
    {
        for (size_t i = 0; i < count; ++i)
        {
            out[i] = rest[pixels[static_cast<size_t>(columns[i])]];
        }

        return;
    }

    for (size_t i = 0; i < count; ++i)
    {
        const size_t table = static_cast<size_t>(TableOf(row, columns[i] >> CellShift)) * TableSize;
        out[i] = tables[table + pixels[static_cast<size_t>(columns[i])]];
    }
}

auto MCWindowShade::Alike(const MCWindowShade& other) const -> bool
{
    return Width == other.Width && Height == other.Height && Rest == other.Rest && Tables == other.Tables;
}

auto MCWindowShade::SameRow(const MCWindowShade& a, const MCWindowShade& b, size_t row) -> bool
{
    const MCRow& one = a.Rows[row];
    const MCRow& two = b.Rows[row];
    return one.Count == two.Count && (one.Count == 0 || one.First == two.First) &&
           std::ranges::equal(std::span(a.Own).subspan(one.At, static_cast<size_t>(one.Count)),
                              std::span(b.Own).subspan(two.At, static_cast<size_t>(two.Count)));
}

auto MCWindowShade::Same(const MCWindowShade& other) const -> bool
{
    return Alike(other) && std::ranges::all_of(std::views::iota(size_t{0}, Rows.size()),
                                               [&](size_t row) { return SameRow(*this, other, row); });
}

auto MCWindowShade::EachChange(const MCWindowShade& last, const std::function<void(const MCRect&)>& each) const -> void
{
    if (!Alike(last))
    {
        each(MCRect{0, 0, Width - 1, Height - 1});
        return;
    }

    for (size_t at = 0; at < Rows.size(); ++at)
    {
        if (SameRow(*this, last, at))
        {
            continue;
        }

        const MCRow& now = Rows[at];
        const MCRow& was = last.Rows[at];
        const auto top = static_cast<int32_t>(at) << CellShift;
        // Every cell either names a table for: the others take the rest's in both.
        const int32_t first = now.Count == 0 ? was.First : was.Count == 0 ? now.First : std::min(now.First, was.First);
        const int32_t end = std::max(now.Count == 0 ? first : now.End(), was.Count == 0 ? first : was.End());
        std::optional<std::pair<int32_t, int32_t>> changed;
        const auto give = [&]
        {
            each(MCRect{changed->first << CellShift, top, std::min(((changed->second + 1) << CellShift) - 1, Width - 1),
                        std::min(top + CellSize - 1, Height - 1)});
        };

        for (int32_t column = first; column < end; ++column)
        {
            if (TableOf(now, column) == last.TableOf(was, column))
            {
                continue;
            }

            if (changed.has_value() && column - changed->second > JoinedCells)
            {
                give();
                changed.reset();
            }

            changed = std::pair(changed.has_value() ? changed->first : column, column);
        }

        if (changed.has_value())
        {
            give();
        }
    }
}
