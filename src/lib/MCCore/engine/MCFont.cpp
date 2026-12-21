#include "stdafx.h"
#include "engine/MCFont.h"
#include "lib/MCFile.h"
#include "main/MCGamePaths.h"
#include "vfx/MCVfxFunctions.h"

namespace
{
    /// <summary>The offset of the letter after the one at <paramref name="letter"/> in <paramref name="data"/>.</summary>
    size_t NextLetter(std::span<const uint8_t> data, size_t letter)
    {
        size_t stroke = letter + 3;

        while (data[stroke] != 0)
        {
            stroke += 5;
        }

        return stroke + 1;
    }

    /// <summary>A stroke in the letter's pixels (scaled with it), and the end of a letter's strokes.</summary>
    constexpr uint8_t PixelStroke = 1;
    constexpr uint8_t StrokesEnd = 0;
    /// <summary>The font's '|', which the game's font lists for the characters it never drew (0x81-0x9F but ’).</summary>
    constexpr uint8_t Bar = '|';
    /// <summary>Windows-1252's trade mark sign.</summary>
    constexpr uint8_t TradeMark = 0x99;
    /// <summary>™'s cell: its strokes to column 8 and a column apart, as high as the font's capitals' cells.</summary>
    constexpr uint8_t TradeMarkWidth = 10;
    constexpr uint8_t TradeMarkHeight = 8;

    /// <summary>A pixel stroke's ends in its letter's cell.</summary>
    struct MCStroke
    {
        uint8_t X0 = 0;
        uint8_t Y0 = 0;
        uint8_t X1 = 0;
        uint8_t Y1 = 0;
    };

    /// <summary>
    /// Port fix: ™ in the font's strokes, a small T and M on its capitals' top line (row 1), 3 rows high, the pixels the
    /// 1998 bitmap fonts' 8-line ™ has (MCFontGlyphs): "###.#...#", ".#..##.##", ".#..#.#.#".
    /// </summary>
    constexpr std::array<MCStroke, 6> TradeMarkStrokes = {{
        {.X0 = 0, .Y0 = 1, .X1 = 2, .Y1 = 1}, // T's bar
        {.X0 = 1, .Y0 = 1, .X1 = 1, .Y1 = 3}, // its stem
        {.X0 = 4, .Y0 = 3, .X1 = 4, .Y1 = 1}, // M's left side
        {.X0 = 4, .Y0 = 1, .X1 = 6, .Y1 = 3}, // its V, down
        {.X0 = 6, .Y0 = 3, .X1 = 8, .Y1 = 1}, // and up
        {.X0 = 8, .Y0 = 1, .X1 = 8, .Y1 = 3}, // its right side
    }};

    /// <summary>™'s entry in the font's layout: its letter, cell, strokes and their end.</summary>
    std::vector<uint8_t> TradeMarkLetter()
    {
        std::vector<uint8_t> letter = {TradeMark, TradeMarkWidth, TradeMarkHeight};

        for (const MCStroke& stroke : TradeMarkStrokes)
        {
            letter.insert(letter.end(), {PixelStroke, stroke.X0, stroke.Y0, stroke.X1, stroke.Y1});
        }

        letter.push_back(StrokesEnd);
        return letter;
    }

    /// <summary>The entry at <paramref name="entry"/> past its letter: its width, height, strokes and their end.</summary>
    std::span<const uint8_t> LetterBody(std::span<const uint8_t> data, size_t entry)
    {
        return data.subspan(entry + 1, NextLetter(data, entry) - entry - 1);
    }

    /// <summary>
    /// Port fix: <paramref name="data"/> with ™ drawn (<see cref="TradeMarkStrokes"/>) where the font lists it as its '|',
    /// as the game's font.bin does: a player's name's ™ showed as a bar in the battle's hover tags and latencies line. A
    /// font with a ™ of its own, or without a '|' to tell, is kept as it is.
    /// </summary>
    std::vector<uint8_t> WithTradeMark(std::vector<uint8_t> data)
    {
        std::optional<size_t> bar;
        std::optional<size_t> mark;

        // The first of each, as Find looks letters up.
        for (size_t entry = 0; data[entry] != 0; entry = NextLetter(data, entry))
        {
            if (data[entry] == Bar && !bar.has_value())
            {
                bar = entry;
            }
            else if (data[entry] == TradeMark && !mark.has_value())
            {
                mark = entry;
            }
        }

        if (!bar.has_value() || !mark.has_value() ||
            !std::ranges::equal(LetterBody(data, *bar), LetterBody(data, *mark)))
        {
            return data;
        }

        const size_t after = NextLetter(data, *mark);
        std::vector<uint8_t> drawn(data.begin(), data.begin() + static_cast<std::ptrdiff_t>(*mark));
        const std::vector<uint8_t> letter = TradeMarkLetter();
        drawn.insert(drawn.end(), letter.begin(), letter.end());
        drawn.insert(drawn.end(), data.begin() + static_cast<std::ptrdiff_t>(after), data.end());
        return drawn;
    }
}

MCFont::MCFont(std::vector<uint8_t> data) : _Data(std::move(data))
{
    if (_Data.empty())
    {
        return;
    }

    _Data = WithTradeMark(std::move(_Data));

    // The tallest letter, 0xFF not counted.
    for (size_t letter = 0; _Data[letter] != 0; letter = NextLetter(_Data, letter))
    {
        if (_Data[letter] != 0xff && FontHeight <= _Data[letter + 2])
        {
            FontHeight = _Data[letter + 2];
        }
    }
}

auto MCFont::Create(std::string_view fontName) -> std::expected<std::unique_ptr<MCFont>, std::string>
{
    const std::string fileName = GamePath(FontPath, fontName, ".bin");
    MCFile file;

    if (const int32_t result = file.Open(fileName); result != 0)
    {
        return std::unexpected(std::format("Could not open font {} ({:#x})", fileName, static_cast<uint32_t>(result)));
    }

    std::vector<uint8_t> data(file.FileSize());
    file.Read(data);
    return std::make_unique<MCFont>(std::move(data));
}

auto MCFont::Find(uint8_t letter) -> std::span<const uint8_t>
{
    std::optional<size_t>& cached = _Letters[letter];

    if (!cached.has_value())
    {
        std::optional<size_t> found;

        if (!_Data.empty())
        {
            for (size_t entry = 0; _Data[entry] != 0; entry = NextLetter(_Data, entry))
            {
                if (_Data[entry] == letter)
                {
                    found = entry;
                    break;
                }
            }
        }

        // A letter the font lacks is looked up again next time, as the original didn't cache misses.
        if (!found.has_value())
        {
            return {};
        }

        cached = found;
    }

    return std::span<const uint8_t>(_Data).subspan(*cached);
}

auto MCFont::FindLetter(uint8_t letter) -> std::span<const uint8_t>
{
    std::span<const uint8_t> data = Find(letter);

    if (data.empty() && letter > 0x60 && letter < 0x7b)
    {
        data = Find(letter ^ 0x20);
    }

    return data;
}

auto MCFont::ScaledSize(uint32_t size) const -> int32_t
{
    if (!Scaled)
    {
        return static_cast<int32_t>(size);
    }

    // Rounded down and cut to 16 bits, as the original's __ftol into a short.
    return static_cast<int16_t>(
        static_cast<int32_t>(std::floor(static_cast<double>(static_cast<float>(size) * Scale))));
}

auto MCFont::PrintWidth(uint8_t letter) -> int32_t
{
    if (letter == 0)
    {
        return 0;
    }

    const std::span<const uint8_t> data = FindLetter(letter);
    return !data.empty() ? ScaledSize(data[1]) : 0;
}

auto MCFont::PrintWidth(std::string_view text, bool multiLine) -> int32_t
{
    int32_t width = 0;

    if (!multiLine)
    {
        for (const char c : text)
        {
            width += PrintWidth(static_cast<uint8_t>(c));
        }

        return width;
    }

    int32_t widest = 0;

    for (const char c : text)
    {
        if (c == '\n')
        {
            widest = std::max(widest, width);
            width = 0;
        }
        else
        {
            width += PrintWidth(static_cast<uint8_t>(c));
        }
    }

    return std::max(widest, width);
}

auto MCFont::Print(uint8_t letter, MCPane& pane) -> int32_t
{
    const std::span<const uint8_t> data = FindLetter(letter);

    if (data.empty())
    {
        return 0;
    }

    const int32_t width = ScaledSize(data[1]);
    const int32_t height = ScaledSize(data[2]);

    for (std::span<const uint8_t> stroke = data.subspan(3); stroke[0] != 0; stroke = stroke.subspan(5))
    {
        if (stroke[0] == 1)
        {
            // Pixel coordinates, scaled like the letter's size.
            VfxLineDrawWide(pane, CurX + ScaledSize(stroke[1]), CurY + ScaledSize(stroke[2]),
                            CurX + ScaledSize(stroke[3]), CurY + ScaledSize(stroke[4]), Color, StrokeWidth);
        }
        else if (stroke[0] == 2)
        {
            // 1/256ths of the letter's cell.
            VfxLineDrawWide(pane, ((stroke[1] * width) >> 8) + CurX, ((stroke[2] * height) >> 8) + CurY,
                            ((stroke[3] * width) >> 8) + CurX, ((stroke[4] * height) >> 8) + CurY, Color, StrokeWidth);
        }
    }

    return width;
}

auto MCFont::Print(std::string_view text, int32_t newColor, MCPane& pane) -> void
{
    if (newColor != -1)
    {
        Color = newColor;
    }

    for (const char c : text)
    {
        // A NUL ends the text, as in the original's C string.
        if (c == 0)
        {
            break;
        }

        CurX += Print(static_cast<uint8_t>(c), pane);
    }
}

auto MCFont::Print(int32_t x, int32_t y, std::string_view text, int32_t newColor, MCPane& pane) -> void
{
    CurX = x;
    CurY = y;
    Print(text, newColor, pane);
}

auto MCFont::PrintToNewline(std::string_view text, int32_t newColor, MCPane& pane) -> int32_t
{
    int32_t count = 0;

    if (newColor != -1)
    {
        Color = newColor;
    }

    for (const char c : text)
    {
        if (c == 0 || c == '\n')
        {
            break;
        }

        CurX += Print(static_cast<uint8_t>(c), pane);
        count++;
    }

    return count;
}

auto MCFont::PrintToNewline(int32_t x, int32_t y, std::string_view text, int32_t newColor, MCPane& pane) -> int32_t
{
    CurX = x;
    CurY = y;
    return PrintToNewline(text, newColor, pane);
}
