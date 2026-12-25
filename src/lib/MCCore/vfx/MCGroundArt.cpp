#include "stdafx.h"
#include "vfx/MCGroundArt.h"

namespace
{
    constexpr uint64_t FnvOffset = 0xcbf29ce484222325ull;
    constexpr uint64_t FnvPrime = 0x100000001b3ull;
    /// <summary>A terrain tile's row table: after its hot spot, height and width, an offset a row.</summary>
    constexpr size_t TileRowsAt = 4;
    constexpr size_t TileHeightAt = 2;

    uint16_t Read16(std::span<const uint8_t> data, size_t offset)
    {
        uint16_t value;
        std::memcpy(&value, data.subspan(offset, sizeof(value)).data(), sizeof(value));
        return value;
    }

    uint32_t Read32(std::span<const uint8_t> data, size_t offset)
    {
        uint32_t value;
        std::memcpy(&value, data.subspan(offset, sizeof(value)).data(), sizeof(value));
        return value;
    }
}

bool VfxTileFits(std::span<const uint8_t> tile)
{
    if (tile.size() < 4)
    {
        return false;
    }

    const uint32_t height = tile[2];
    const uint32_t width = tile[3];
    const size_t table = 4 + (static_cast<size_t>(height) + 1) * 4;

    if (tile.size() < table)
    {
        return false;
    }

    const auto offset = [&](uint32_t row)
    {
        uint32_t value = 0;
        std::memcpy(&value, tile.data() + 4 + static_cast<size_t>(row) * 4, sizeof(value));
        return static_cast<size_t>(value);
    };

    size_t start = offset(0);

    if (start < table || start > tile.size())
    {
        return false;
    }

    for (uint32_t row = 0; row < height; ++row)
    {
        const size_t end = offset(row + 1);

        // The last pixel's column (x + pixels - 1) is at most the width: the retail tiles reach column `width`, one past
        // their stated box, which the drawer allows for (it draws unclipped only when left + width is inside).
        if (end < start || end > tile.size() || (end > start + 1 && tile[start] + (end - start - 2) > width))
        {
            return false;
        }

        start = end;
    }

    return true;
}

std::span<const uint8_t> MCGroundTileData(std::span<const uint8_t> tile)
{
    if (!VfxTileFits(tile))
    {
        return {};
    }

    return tile.first(Read32(tile, TileRowsAt + static_cast<size_t>(tile[TileHeightAt]) * sizeof(uint32_t)));
}

std::optional<size_t> FastShapeRowBytes(std::span<const uint8_t> row, int32_t width)
{
    constexpr uint32_t Literal = 0x80;
    size_t data = 0;

    // A byte c < 0x80 is a run of c pixels of the next byte; c >= 0x80 is c - 0x80 literal pixels following.
    for (int32_t count = 0; count < width;)
    {
        if (data >= row.size())
        {
            return std::nullopt;
        }

        const uint32_t c = row[data++];
        count += static_cast<int32_t>(c >= Literal ? c - Literal : c);
        data += c >= Literal ? c - Literal : 1;
    }

    return data <= row.size() ? std::optional(data) : std::nullopt;
}

std::optional<size_t> FastShapeSize(std::span<const uint8_t> shape)
{
    constexpr size_t RowOffsets = 0xc;

    if (shape.size() < RowOffsets)
    {
        return std::nullopt;
    }

    const int32_t height = Read16(shape, 8);
    const int32_t width = Read16(shape, 10) + 1;
    size_t last = RowOffsets + static_cast<size_t>(height) * 2;

    if (last > shape.size())
    {
        return std::nullopt;
    }

    const size_t header = last;

    for (int32_t row = 0; row < height; ++row)
    {
        last = std::max(last, static_cast<size_t>(Read16(shape, RowOffsets + static_cast<size_t>(row) * 2)));
    }

    if (height == 0)
    {
        return header;
    }

    if (last > shape.size())
    {
        return std::nullopt;
    }

    const std::optional<size_t> bytes = FastShapeRowBytes(shape.subspan(last), width);
    return bytes.has_value() ? std::optional(std::max(header, last + *bytes)) : std::nullopt;
}

std::optional<std::span<const uint8_t>> FastShapeAt(std::span<const uint8_t> shapeTable, int32_t shapeNum)
{
    constexpr size_t FirstShape = 8;
    constexpr size_t RowOffsets = 0xc;

    if (shapeNum < 0 || shapeTable.size() < FirstShape + (static_cast<size_t>(shapeNum) + 1) * 4 ||
        static_cast<int32_t>(Read32(shapeTable, 0)) != FastShapeTag)
    {
        return std::nullopt;
    }

    const auto at = static_cast<size_t>(Read32(shapeTable, FirstShape + static_cast<size_t>(shapeNum) * 4));

    if (at + RowOffsets > shapeTable.size())
    {
        return std::nullopt;
    }

    return shapeTable.subspan(at);
}

uint64_t MCGroundArtKey(std::span<const uint8_t> data)
{
    uint64_t hash = FnvOffset;

    for (const uint8_t byte : data)
    {
        hash = (hash ^ byte) * FnvPrime;
    }

    return hash;
}

std::string MCGroundArtName(uint64_t key)
{
    return std::format("{:016x}", key);
}
