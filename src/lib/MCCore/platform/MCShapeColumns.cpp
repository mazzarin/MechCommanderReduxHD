#include "stdafx.h"
#include "platform/MCShapeColumns.h"
#include "platform/MCNeverDestroyed.h"
#include "platform/MCSoftwareRenderer.h"
#include "vfx/MCVfxClip.h"

namespace
{
    /// <summary>A shape's header: its bounds' top and bottom rows, and where its rows start.</summary>
    constexpr size_t TopAt = 0x0c;
    constexpr size_t BottomAt = 0x14;
    constexpr size_t RowsAt = 0x18;
}

auto MCShapeColumns::Instance() -> MCShapeColumns&
{
    static MCNeverDestroyed<MCShapeColumns> columns;
    return *columns;
}

auto MCShapeColumns::Walk(std::span<const uint8_t> table, int32_t shapeNum) -> Shape
{
    const Shape broken{.State = Known::Broken};

    if (!MCVfxHasShape(table, shapeNum))
    {
        return broken;
    }

    const size_t offset = MCShapeOffset(table, shapeNum);

    if (offset > table.size() || table.size() - offset < RowsAt)
    {
        return broken;
    }

    const std::span<const uint8_t> data = table.subspan(offset);
    const int64_t rows = int64_t{MCRead32(data, BottomAt)} - MCRead32(data, TopAt) + 1;

    // Each row ends in a byte of its own at least.
    if (rows < 0 || rows > static_cast<int64_t>(data.size() - RowsAt))
    {
        return broken;
    }

    // The runs and skips of each row, as MCShapeReach walks them, but never past the data.
    int64_t first = INT32_MAX;
    int64_t last = -1;
    size_t at = RowsAt;
    std::vector<uint32_t> rowStarts;
    rowStarts.reserve(static_cast<size_t>(rows));
    ProbeBytes += rows * static_cast<int64_t>(sizeof(uint32_t));

    for (int64_t row = 0; row < rows; ++row)
    {
        rowStarts.push_back(static_cast<uint32_t>(at - RowsAt));

        for (int64_t x = 0;;)
        {
            if (at >= data.size())
            {
                return broken;
            }

            const uint8_t token = data[at++];
            const int32_t count = token >> 1;

            if (count == 0 && (token & 1) == 0)
            {
                break;
            }

            if (at >= data.size())
            {
                return broken;
            }

            const int32_t length = count != 0 ? count : data[at];
            at += count != 0 && (token & 1) != 0 ? static_cast<size_t>(count) : 1;

            if (length > 0)
            {
                first = std::min(first, x);
                last = std::max(last, x + length - 1);
            }

            x += length;
        }
    }

    // Wider than any window: its columns would run past 32 bits beside a far left.
    if (last > INT16_MAX)
    {
        return broken;
    }

    return Shape{.State = Known::Columns,
                 .Rows = static_cast<int32_t>(rows),
                 .First = static_cast<int32_t>(first),
                 .Last = static_cast<int32_t>(last),
                 .RowStarts = std::move(rowStarts)};
}

auto MCShapeColumns::Reach(const MCShapeCommand& command) -> MCRect
{
    const MCAddressKey key = MCAddressKey::OfData(command.ShapeTable);
    auto found = _Tables.find(key);

    if (found == _Tables.end())
    {
        const std::optional<MCDataBlock> block = MCRenderer::DataBlockOf(key);

        if (!block.has_value() || block->Kind != MCDataKind::Shapes ||
            block->BytesFrom(key) < command.ShapeTable.size())
        {
            return MCShapeReach(command);
        }

        const size_t bytes = block->BytesFrom(key);
        _Lowest = _Tables.empty() ? key : std::min(_Lowest, key);
        _Highest = _Tables.empty() ? key + bytes : std::max(_Highest, key + bytes);
        found = _Tables.emplace(key, Table{.Bytes = bytes, .Shapes = {}}).first;
    }

    if (!MCVfxHasShape(command.ShapeTable, command.ShapeNum))
    {
        return MCShapeReach(command);
    }

    std::vector<Shape>& shapes = found->second.Shapes;
    const auto number = static_cast<size_t>(command.ShapeNum);

    if (number >= shapes.size())
    {
        shapes.resize(number + 1);
    }

    Shape& shape = shapes[number];

    if (shape.State == Known::Nothing)
    {
        shape = Walk(command.ShapeTable, command.ShapeNum);
        ++_Walked;
    }

    if (shape.State == Known::Broken || command.SkipRows + command.Rows > shape.Rows)
    {
        return MCShapeReach(command);
    }

    if (shape.Last < shape.First)
    {
        return MCRect{0, 0, -1, -1};
    }

    return MCRect{std::max(command.Left + shape.First, command.Lo), command.Top,
                  std::min(command.Left + shape.Last, command.Hi), command.Top + command.Rows - 1};
}

auto MCShapeColumns::RowStarts(const MCShapeCommand& command) const -> std::span<const uint32_t>
{
    const auto found = _Tables.find(MCAddressKey::OfData(command.ShapeTable));
    const auto number = static_cast<size_t>(command.ShapeNum);

    if (found == _Tables.end() || number >= found->second.Shapes.size())
    {
        return {};
    }

    const std::vector<uint32_t>& starts = found->second.Shapes[number].RowStarts;

    // (Walked, so its header lies in the table; the command's may be a shorter part of it.)
    if (starts.empty() ||
        MCShapeOffset(command.ShapeTable, command.ShapeNum) + RowsAt + starts.back() >= command.ShapeTable.size())
    {
        return {};
    }

    return starts;
}

auto MCShapeColumns::Forget(MCAddressKey begin, size_t size) -> void
{
    if (_Tables.empty() || begin >= _Highest || begin + size <= _Lowest)
    {
        return;
    }

    std::erase_if(_Tables, [begin, end = begin + size](const auto& kept)
                  { return kept.first < end && begin < kept.first + kept.second.Bytes; });
}
