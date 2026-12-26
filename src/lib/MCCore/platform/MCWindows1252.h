#pragma once

// Port-only (Redux HD): the letters 1998's files and fonts have, Windows-1252's, to and from Unicode. Only the standard
// library: the map editor builds it too (MCEditor.vcxproj).

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

namespace MCWindows1252
{
    /// <summary>
    /// The code points of its bytes from <see cref="First"/> to 0x9F, 0 for the five it leaves undefined; every other byte
    /// is its own.
    /// </summary>
    inline constexpr uint32_t First = 0x80;
    inline constexpr std::array<uint16_t, 32> High = {0x20ac, 0,      0x201a, 0x0192, 0x201e, 0x2026, 0x2020, 0x2021,
                                                      0x02c6, 0x2030, 0x0160, 0x2039, 0x0152, 0,      0x017d, 0,
                                                      0,      0x2018, 0x2019, 0x201c, 0x201d, 0x2022, 0x2013, 0x2014,
                                                      0x02dc, 0x2122, 0x0161, 0x203a, 0x0153, 0,      0x017e, 0x0178};

    /// <summary>A byte's code point; one of the five it leaves undefined is its own, as Windows has it.</summary>
    constexpr uint32_t CodePointOf(uint8_t byte)
    {
        const uint32_t place = byte - First;
        return byte >= First && place < High.size() && High[place] != 0 ? High[place] : byte;
    }

    /// <summary>The byte of <paramref name="codePoint"/>, if it has one.</summary>
    constexpr std::optional<uint8_t> ByteOf(uint32_t codePoint)
    {
        constexpr uint32_t Bytes = 0x100;

        if (codePoint < Bytes && CodePointOf(static_cast<uint8_t>(codePoint)) == codePoint)
        {
            return static_cast<uint8_t>(codePoint);
        }

        const auto found = std::ranges::find(High, codePoint);
        return codePoint != 0 && found != High.end()
                   ? std::optional(static_cast<uint8_t>(First + (found - High.begin())))
                   : std::nullopt;
    }

    /// <summary><paramref name="bytes"/> as UTF-8.</summary>
    std::string Utf8Of(std::string_view bytes);

    /// <summary>
    /// The UTF-8 <paramref name="text"/> in Windows-1252; none when it has a character the game can't show, or isn't UTF-8.
    /// </summary>
    std::optional<std::string> BytesOf(std::string_view text);

    /// <summary>
    /// How long the UTF-8 <paramref name="text"/> is in the game, a byte a letter; one it can't show is as long as it is.
    /// </summary>
    size_t LengthOf(std::string_view text);
}
