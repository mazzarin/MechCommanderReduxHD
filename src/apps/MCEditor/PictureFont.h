#pragma once

#include <array>
#include <cstdint>
#include <optional>
#include <span>
#include <string_view>
#include <vector>

/// <summary>
/// Port-only (Redux HD): one of the game's bitmap fonts, for the map command's pictures: each character's pixels, set or
/// not.
/// </summary>
class PictureFont
{
public:
    /// <summary>Reads a .FNT file.</summary>
    /// <returns>None when <paramref name="file"/> isn't one.</returns>
    static std::optional<PictureFont> read(std::span<const uint8_t> file);

    int32_t height() const { return _height; }
    int32_t width(std::string_view text) const;

    /// <summary>
    /// Calls <paramref name="set"/> with each set pixel of <paramref name="text"/>, across and down from its top left
    /// corner. A character the font hasn't (one above 0xff's half in UTF-8) shows as its bytes' own, or nothing.
    /// </summary>
    template <typename Set> void draw(std::string_view text, const Set& set) const
    {
        int32_t left = 0;

        for (const char character : text)
        {
            const Glyph& glyph = _glyphs[static_cast<uint8_t>(character)];

            for (size_t i = 0; i < glyph.pixels.size(); i++)
            {
                if (glyph.pixels[i])
                {
                    const auto place = static_cast<int32_t>(i);
                    set(left + place % glyph.width, place / glyph.width);
                }
            }

            left += glyph.width;
        }
    }

private:
    static constexpr size_t CHARACTERS = 256;

    struct Glyph
    {
        int32_t width = 0;
        std::vector<bool> pixels;
    };

    int32_t _height = 0;
    std::array<Glyph, CHARACTERS> _glyphs;
};
