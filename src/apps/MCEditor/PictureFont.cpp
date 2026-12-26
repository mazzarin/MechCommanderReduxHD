#include "stdafx.h"
#include "PictureFont.h"

#include <cstring>

namespace
{
    // A .FNT file: four numbers (its version, how many characters, their height, the see-through color), an offset in
    // the file for each character, and there its width and its pixels, a byte each, row by row.
    constexpr size_t COUNT_OFFSET = 4;
    constexpr size_t HEIGHT_OFFSET = 8;
    constexpr size_t OFFSETS_OFFSET = 16;
    constexpr size_t NUMBER_SIZE = sizeof(uint32_t);
    /// <summary>The largest character believed: the game's own are at most half of it.</summary>
    constexpr uint32_t SIDE_MOST = 64;
    /// <summary>The bytes that show what's behind the character.</summary>
    constexpr uint8_t CLEAR = 0;
    constexpr uint8_t CLEAR_TOO = 0xff;

    std::optional<uint32_t> numberAt(std::span<const uint8_t> file, size_t offset)
    {
        if (offset > file.size() || file.size() - offset < NUMBER_SIZE)
        {
            return std::nullopt;
        }

        uint32_t number = 0;
        std::memcpy(&number, file.data() + offset, NUMBER_SIZE);
        return number;
    }
}

std::optional<PictureFont> PictureFont::read(std::span<const uint8_t> file)
{
    const uint32_t count = numberAt(file, COUNT_OFFSET).value_or(0);
    const uint32_t height = numberAt(file, HEIGHT_OFFSET).value_or(0);

    if (count == 0 || height == 0 || height > SIDE_MOST)
    {
        return std::nullopt;
    }

    PictureFont font;
    font._height = static_cast<int32_t>(height);

    // The game's own have a few more than a byte can name.
    for (size_t character = 0; character < (std::min)(static_cast<size_t>(count), CHARACTERS); character++)
    {
        const std::optional<uint32_t> offset = numberAt(file, OFFSETS_OFFSET + character * NUMBER_SIZE);

        if (!offset.has_value())
        {
            return std::nullopt;
        }

        const std::optional<uint32_t> width = numberAt(file, *offset);
        const size_t first = static_cast<size_t>(*offset) + NUMBER_SIZE;

        if (!width.has_value() || *width > SIDE_MOST || static_cast<size_t>(*width) * height > file.size() - first)
        {
            return std::nullopt;
        }

        Glyph& glyph = font._glyphs[character];
        glyph.width = static_cast<int32_t>(*width);

        for (const uint8_t pixel : file.subspan(first, static_cast<size_t>(*width) * height))
        {
            glyph.pixels.push_back(pixel != CLEAR && pixel != CLEAR_TOO);
        }
    }

    return font;
}

int32_t PictureFont::width(std::string_view text) const
{
    int32_t total = 0;

    for (const char character : text)
    {
        total += _glyphs[static_cast<uint8_t>(character)].width;
    }

    return total;
}
