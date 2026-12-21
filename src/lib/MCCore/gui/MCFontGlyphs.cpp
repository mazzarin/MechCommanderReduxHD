#include "stdafx.h"
#include "gui/MCFontGlyphs.h"
#include "platform/MCInput.h"
#include "vfx/MCVfxClip.h"

namespace
{
    /// <summary>The characters a font lists: a byte's.</summary>
    constexpr uint32_t FontCharacters = 256;
    /// <summary>What TextOf puts for a character the code page lacks.</summary>
    constexpr char UnknownCharacter = '?';
    /// <summary>What a glyph's clear pixels hold: the fonts' colour tables keep 255 as transparent.</summary>
    constexpr uint8_t Clear = 0xff;
    /// <summary>The font header's words: how many characters it lists, and their height; then each one's offset.</summary>
    constexpr size_t CountAt = 4;
    constexpr size_t HeightAt = 8;
    constexpr size_t TableAt = 0x10;
    /// <summary>The bytes of a header word, a glyph offset and a glyph's width.</summary>
    constexpr size_t WordBytes = 4;

    /// <summary>A drawn glyph picture's ink, and the end of each of its rows (anything else is clear).</summary>
    constexpr char Ink = '#';
    constexpr char RowEnd = '/';

    // The Windows-1252 characters made, and those they are made from.
    constexpr uint8_t TradeMark = 0x99;
    constexpr uint8_t Euro = 0x80;
    constexpr uint8_t LowSingleQuote = 0x82;
    constexpr uint8_t Florin = 0x83;
    constexpr uint8_t LowDoubleQuote = 0x84;
    constexpr uint8_t Ellipsis = 0x85;
    constexpr uint8_t Dagger = 0x86;
    constexpr uint8_t DoubleDagger = 0x87;
    constexpr uint8_t Circumflex = 0x88;
    constexpr uint8_t PerMille = 0x89;
    constexpr uint8_t CaronS = 0x8a;
    constexpr uint8_t LeftAngleQuote = 0x8b;
    constexpr uint8_t CapitalOE = 0x8c;
    constexpr uint8_t CaronZ = 0x8e;
    constexpr uint8_t LeftSingleQuote = 0x91;
    constexpr uint8_t RightSingleQuote = 0x92;
    constexpr uint8_t LeftDoubleQuote = 0x93;
    constexpr uint8_t RightDoubleQuote = 0x94;
    constexpr uint8_t Bullet = 0x95;
    constexpr uint8_t EnDash = 0x96;
    constexpr uint8_t EmDash = 0x97;
    constexpr uint8_t Tilde = 0x98;
    constexpr uint8_t CaronSmallS = 0x9a;
    constexpr uint8_t RightAngleQuote = 0x9b;
    constexpr uint8_t SmallOE = 0x9c;
    constexpr uint8_t CaronSmallZ = 0x9e;
    constexpr uint8_t DiaeresisY = 0x9f;
    constexpr uint8_t Cent = 0xa2;
    constexpr uint8_t Pound = 0xa3;
    constexpr uint8_t Currency = 0xa4;
    constexpr uint8_t Yen = 0xa5;
    constexpr uint8_t BrokenBar = 0xa6;
    constexpr uint8_t Copyright = 0xa9;
    constexpr uint8_t FeminineOrdinal = 0xaa;
    constexpr uint8_t Not = 0xac;
    constexpr uint8_t Registered = 0xae;
    constexpr uint8_t Macron = 0xaf;
    constexpr uint8_t PlusMinus = 0xb1;
    constexpr uint8_t Cubed = 0xb3;
    constexpr uint8_t Micro = 0xb5;
    constexpr uint8_t Pilcrow = 0xb6;
    constexpr uint8_t MiddleDot = 0xb7;
    constexpr uint8_t Cedilla = 0xb8;
    constexpr uint8_t Superscript1 = 0xb9;
    constexpr uint8_t Quarter = 0xbc;
    constexpr uint8_t ThreeQuarters = 0xbe;
    /// <summary>Two the fonts list blank that are their space and hyphen.</summary>
    constexpr uint8_t NoBreakSpace = 0xa0;
    constexpr uint8_t SoftHyphen = 0xad;
    constexpr uint8_t Section = 0xa7;
    constexpr uint8_t Diaeresis = 0xa8;
    constexpr uint8_t LeftQuotes = 0xab;
    constexpr uint8_t Degree = 0xb0;
    constexpr uint8_t Squared = 0xb2;
    constexpr uint8_t Acute = 0xb4;
    constexpr uint8_t Ordinal = 0xba;
    constexpr uint8_t RightQuotes = 0xbb;
    constexpr uint8_t Half = 0xbd;
    constexpr uint8_t InvertedQuestion = 0xbf;
    constexpr uint8_t DiaeresisA = 0xe4;
    constexpr uint8_t RingA = 0xe5;
    constexpr uint8_t AcuteE = 0xe9;
    constexpr uint8_t DiaeresisE = 0xeb;
    /// <summary>The capital a font's cap line and ink are read from.</summary>
    constexpr uint8_t Capital = 'H';

    /// <summary>
    /// A glyph drawn for the fonts whose capitals are <see cref="CapRows"/> rows tall: its picture, row by row down from
    /// the cap line.
    /// </summary>
    struct MCDrawnGlyph
    {
        int32_t CapRows = 0;
        uint8_t Character = 0;
        std::string_view Picture;
    };

    // In the fonts' manner: one-pixel strokes, corners left open, superscripts on the cap line, an accented letter's mark on
    // its two top rows over a shorter letter (the fonts' own Ü and ê).
    constexpr MCDrawnGlyph DrawnGlyphs[] = {
        // The 8-line fonts.
        {6, Section,
         ".##/"
         "#../"
         ".#./"
         "#.#/"
         ".#./"
         "..#/"
         "##./"},
        {6, Squared,
         "##./"
         "..#/"
         ".#./"
         "###/"},
        {6, Ordinal,
         ".#./"
         "#.#/"
         ".#./"
         ".../"
         "###/"},
        {6, Degree,
         ".#./"
         "#.#/"
         ".#./"},
        {6, Half,
         "#...#./"
         "#..#../"
         "#.#.../"
         ".#.##./"
         "#....#/"
         "....#./"
         "...###/"},
        {6, TradeMark,
         "###.#...#/"
         ".#..##.##/"
         ".#..#.#.#/"},
        // The 10- and 12-line fonts.
        {8, Section,
         ".##./"
         "#..#/"
         ".#../"
         "#.#./"
         ".#.#/"
         "..#./"
         "#..#/"
         ".##./"},
        {8, Squared,
         ".##./"
         "#..#/"
         "..#./"
         ".#../"
         "####/"},
        {8, Ordinal,
         ".##./"
         "#..#/"
         "#..#/"
         ".##./"
         "..../"
         "####/"},
        {8, Half,
         ".#....#/"
         "##...#./"
         ".#..#../"
         ".#.#.../"
         "..#.##./"
         ".#.#..#/"
         "#....#./"
         "....#../"
         "...####/"},
        {8, TradeMark,
         "###.#...#/"
         ".#..##.##/"
         ".#..#.#.#/"
         ".#..#...#/"},
        // Windows-1252's other characters the fonts list blank: the 8-line fonts.
        {6, Euro,
         "..###/"
         ".#.../"
         "####./"
         ".#.../"
         "####./"
         "..###/"},
        {6, LowSingleQuote,
         "../"
         "../"
         "../"
         "../"
         ".#/"
         "#./"},
        {6, Florin,
         "..##/"
         ".#../"
         "###./"
         ".#../"
         ".#../"
         ".#../"
         "#.../"},
        {6, LowDoubleQuote,
         "..../"
         "..../"
         "..../"
         "..../"
         ".#.#/"
         "#.#./"},
        {6, Ellipsis,
         "...../"
         "...../"
         "...../"
         "...../"
         "...../"
         "#.#.#/"},
        {6, Dagger,
         ".#./"
         "###/"
         ".#./"
         ".#./"
         ".#./"
         ".#./"},
        {6, DoubleDagger,
         ".#./"
         "###/"
         ".#./"
         ".#./"
         "###/"
         ".#./"},
        {6, Circumflex,
         ".#./"
         "#.#/"},
        {6, PerMille,
         "##..#.../"
         "##.#..../"
         "..#...../"
         "..#...../"
         ".#.##.##/"
         "#..##.##/"},
        {6, CaronS,
         "#.#/"
         ".#./"
         "###/"
         "#../"
         "..#/"
         "###/"},
        {6, LeftAngleQuote,
         ".../"
         ".../"
         ".#./"
         "#../"
         ".#./"},
        {6, CapitalOE,
         ".#####/"
         "#..#../"
         "#..##./"
         "#..#../"
         "#..#../"
         ".#####/"},
        {6, CaronZ,
         "#.#/"
         ".#./"
         "###/"
         "..#/"
         ".#./"
         "###/"},
        {6, LeftSingleQuote,
         "#./"
         ".#/"},
        {6, RightSingleQuote,
         ".#/"
         "#./"},
        {6, LeftDoubleQuote,
         "#.#./"
         ".#.#/"},
        {6, RightDoubleQuote,
         ".#.#/"
         "#.#./"},
        {6, Bullet,
         "../"
         "../"
         "##/"
         "##/"},
        {6, EnDash,
         "...../"
         "...../"
         "...../"
         "#####/"},
        {6, EmDash,
         "......./"
         "......./"
         "......./"
         "#######/"},
        {6, Tilde,
         ".#.#/"
         "#.#./"},
        {6, CaronSmallS,
         "#.#/"
         ".#./"
         ".##/"
         "#../"
         "..#/"
         "##./"},
        {6, RightAngleQuote,
         ".../"
         ".../"
         ".#./"
         "..#/"
         ".#./"},
        {6, SmallOE,
         "....../"
         ".#..#./"
         "#.##.#/"
         "#.####/"
         "#.##../"
         ".#..##/"},
        {6, CaronSmallZ,
         "#.#/"
         ".#./"
         "###/"
         "..#/"
         ".#./"
         "###/"},
        {6, DiaeresisY,
         ".#.#./"
         "...../"
         "#...#/"
         ".#.#./"
         "..#../"
         "..#../"},
        {6, Cent,
         "..#./"
         ".###/"
         "#.#./"
         "#.#./"
         ".###/"
         "..#./"},
        {6, Pound,
         "..##/"
         ".#../"
         "###./"
         ".#../"
         ".#../"
         "####/"},
        {6, Currency,
         "...../"
         "#...#/"
         ".###./"
         ".#.#./"
         ".###./"
         "#...#/"},
        {6, Yen,
         "#...#/"
         ".#.#./"
         "#####/"
         "..#../"
         "#####/"
         "..#../"},
        {6, BrokenBar,
         "#/"
         "#/"
         "./"
         "#/"
         "#/"
         "#/"},
        {6, Copyright,
         ".#####./"
         "#.....#/"
         "#..##.#/"
         "#.#...#/"
         "#.#...#/"
         "#..##.#/"
         ".#####./"},
        {6, FeminineOrdinal,
         ".##/"
         "#.#/"
         ".##/"
         ".../"
         "###/"},
        {6, Not,
         "..../"
         "..../"
         "####/"
         "...#/"},
        {6, Registered,
         ".#####./"
         "#.....#/"
         "#.##..#/"
         "#.#.#.#/"
         "#.##..#/"
         "#.#.#.#/"
         ".#####./"},
        {6, Macron, "###/"},
        {6, PlusMinus,
         ".../"
         ".#./"
         "###/"
         ".#./"
         ".../"
         "###/"},
        {6, Cubed,
         "##./"
         "..#/"
         ".#./"
         "..#/"
         "##./"},
        {6, Micro,
         ".../"
         "#.#/"
         "#.#/"
         "#.#/"
         "#.#/"
         "###/"
         "#../"},
        {6, Pilcrow,
         ".####/"
         "###.#/"
         "###.#/"
         ".##.#/"
         "..#.#/"
         "..#.#/"},
        {6, MiddleDot,
         "./"
         "./"
         "./"
         "#/"},
        {6, Cedilla,
         "../"
         "../"
         "../"
         "../"
         "../"
         "../"
         ".#/"
         "#./"},
        {6, Superscript1,
         ".#/"
         "##/"
         ".#/"
         ".#/"},
        {6, Quarter,
         "#...#./"
         "#..#../"
         "#.#.../"
         ".#.#.#/"
         "#..#.#/"
         "...###/"
         ".....#/"},
        {6, ThreeQuarters,
         "##...#./"
         ".#..#../"
         "##.#.../"
         "..#.#.#/"
         ".#..#.#/"
         "#...###/"
         "......#/"},
        // And the 10- and 12-line fonts.
        {8, Euro,
         "...###/"
         "..#.../"
         ".#..../"
         "#####./"
         ".#..../"
         "#####./"
         "..#.../"
         "...###/"},
        {8, LowSingleQuote,
         "../"
         "../"
         "../"
         "../"
         "../"
         "../"
         ".#/"
         ".#/"
         "#./"},
        {8, Florin,
         "...##/"
         "..#../"
         ".###./"
         "..#../"
         "..#../"
         "..#../"
         "..#../"
         "..#../"
         "##.../"},
        {8, LowDoubleQuote,
         "..../"
         "..../"
         "..../"
         "..../"
         "..../"
         "..../"
         ".#.#/"
         ".#.#/"
         "#.#./"},
        {8, Ellipsis,
         "...../"
         "...../"
         "...../"
         "...../"
         "...../"
         "...../"
         "...../"
         "#.#.#/"},
        {8, Dagger,
         "..#../"
         "..#../"
         "#####/"
         "..#../"
         "..#../"
         "..#../"
         "..#../"
         "..#../"},
        {8, DoubleDagger,
         "..#../"
         "#####/"
         "..#../"
         "..#../"
         "..#../"
         "..#../"
         "#####/"
         "..#../"},
        {8, Circumflex,
         ".#./"
         "#.#/"},
        {8, PerMille,
         ".#...#...../"
         "#.#.#....../"
         ".#..#....../"
         "...#......./"
         "..#..#...#./"
         "..#.#.#.#.#/"
         ".#...#...#./"},
        {8, CaronS,
         ".#.#./"
         "..#../"
         "...../"
         ".####/"
         "#..../"
         ".###./"
         "....#/"
         "####./"},
        {8, LeftAngleQuote,
         ".../"
         ".../"
         "..#/"
         ".#./"
         "#../"
         ".#./"
         "..#/"},
        {8, CapitalOE,
         ".######/"
         "#..#.../"
         "#..#.../"
         "#..###./"
         "#..#.../"
         "#..#.../"
         "#..#.../"
         ".######/"},
        {8, CaronZ,
         ".#.#./"
         "..#../"
         "...../"
         "#####/"
         "...#./"
         "..#../"
         ".#.../"
         "#####/"},
        {8, LeftSingleQuote,
         ".#/"
         "#./"
         "#./"},
        {8, RightSingleQuote,
         ".#/"
         ".#/"
         "#./"},
        {8, LeftDoubleQuote,
         ".#.#/"
         "#.#./"
         "#.#./"},
        {8, RightDoubleQuote,
         ".#.#/"
         ".#.#/"
         "#.#./"},
        {8, Bullet,
         ".../"
         ".../"
         ".../"
         "###/"
         "###/"
         "###/"},
        {8, EnDash,
         "....../"
         "....../"
         "....../"
         "....../"
         "######/"},
        {8, EmDash,
         "........./"
         "........./"
         "........./"
         "........./"
         "#########/"},
        {8, Tilde,
         ".#.#/"
         "#.#./"},
        {8, CaronSmallS,
         ".#.#/"
         "..#./"
         "..../"
         ".###/"
         "#.../"
         ".##./"
         "...#/"
         "###./"},
        {8, RightAngleQuote,
         ".../"
         ".../"
         "#../"
         ".#./"
         "..#/"
         ".#./"
         "#../"},
        {8, SmallOE,
         "......./"
         "......./"
         ".##.##./"
         "#..#..#/"
         "#..####/"
         "#..#.../"
         "#..#.../"
         ".##.###/"},
        {8, CaronSmallZ,
         ".#.#/"
         "..#./"
         "..../"
         "####/"
         "..#./"
         ".#../"
         "#.../"
         "####/"},
        {8, DiaeresisY,
         ".#.#./"
         "...../"
         "#...#/"
         "#...#/"
         ".#.#./"
         "..#../"
         "..#../"
         "..#../"},
        {8, Cent,
         "..#../"
         "..#../"
         ".###./"
         "#.#.#/"
         "#.#../"
         "#.#../"
         "#.#.#/"
         ".###./"
         "..#../"},
        {8, Pound,
         "..###/"
         ".#.../"
         ".#.../"
         "####./"
         ".#.../"
         ".#.../"
         ".#.../"
         "#####/"},
        {8, Currency,
         "...../"
         "...../"
         "#...#/"
         ".###./"
         ".#.#./"
         ".#.#./"
         ".###./"
         "#...#/"},
        {8, Yen,
         "#...#/"
         "#...#/"
         ".#.#./"
         "#####/"
         "..#../"
         "#####/"
         "..#../"
         "..#../"},
        {8, BrokenBar,
         "#/"
         "#/"
         "#/"
         "./"
         "./"
         "#/"
         "#/"
         "#/"},
        {8, Copyright,
         "..####../"
         ".#....#./"
         "#..###.#/"
         "#.#....#/"
         "#.#....#/"
         "#..###.#/"
         ".#....#./"
         "..####../"},
        {8, FeminineOrdinal,
         ".###/"
         "#..#/"
         "#..#/"
         ".###/"
         "..../"
         "####/"},
        {8, Not,
         "...../"
         "...../"
         "...../"
         "...../"
         "#####/"
         "....#/"},
        {8, Registered,
         "..####../"
         ".#....#./"
         "#.###..#/"
         "#.#..#.#/"
         "#.###..#/"
         "#.#..#.#/"
         ".#....#./"
         "..####../"},
        {8, Macron, "#####/"},
        {8, PlusMinus,
         "...../"
         "..#../"
         "..#../"
         "#####/"
         "..#../"
         "..#../"
         "...../"
         "#####/"},
        {8, Cubed,
         "###./"
         "...#/"
         ".##./"
         "...#/"
         "###./"},
        {8, Micro,
         "..../"
         "..../"
         "#..#/"
         "#..#/"
         "#..#/"
         "#..#/"
         "#..#/"
         "####/"
         "#.../"
         "#.../"},
        {8, Pilcrow,
         ".#####/"
         "####.#/"
         "####.#/"
         ".###.#/"
         "...#.#/"
         "...#.#/"
         "...#.#/"
         "...#.#/"},
        {8, MiddleDot,
         "../"
         "../"
         "../"
         "../"
         "##/"
         "##/"},
        {8, Cedilla,
         "../"
         "../"
         "../"
         "../"
         "../"
         "../"
         "../"
         "../"
         ".#/"
         "#./"},
        {8, Superscript1,
         "..#./"
         ".##./"
         "..#./"
         "..#./"
         ".###/"},
        {8, Quarter,
         ".#....#/"
         "##...#./"
         ".#..#../"
         ".#.#.../"
         "..#.#.#/"
         ".#..#.#/"
         "#...###/"
         "......#/"
         "......#/"},
        {8, ThreeQuarters,
         "###.....#/"
         "..#....#./"
         ".##...#../"
         "..#..#.../"
         "###.#..../"
         "...#..#.#/"
         "..#...#.#/"
         ".#....###/"
         "#.......#/"},
    };

    /// <summary>A glyph's pixels, row by row.</summary>
    struct MCGlyph
    {
        int32_t Width = 0;
        int32_t Height = 0;
        std::vector<uint8_t> Pixels;

        MCGlyph(int32_t width, int32_t height)
            : Width(width), Height(height), Pixels(static_cast<size_t>(width) * static_cast<size_t>(height), Clear)
        {
        }

        uint8_t& At(int32_t x, int32_t y) { return Pixels[static_cast<size_t>(y * Width + x)]; }
        uint8_t At(int32_t x, int32_t y) const { return Pixels[static_cast<size_t>(y * Width + x)]; }

        std::span<const uint8_t> Row(int32_t y) const
        {
            return std::span(Pixels).subspan(static_cast<size_t>(y * Width), static_cast<size_t>(Width));
        }

        bool Blank() const
        {
            return std::ranges::all_of(Pixels, [](uint8_t pixel) { return pixel == Clear; });
        }
    };

    /// <summary>The first and last of a glyph's rows (or, <paramref name="columns"/>, columns) with ink, if any.</summary>
    std::optional<std::pair<int32_t, int32_t>> DrawnSpan(const MCGlyph& glyph, bool columns)
    {
        std::optional<std::pair<int32_t, int32_t>> span;

        for (int32_t y = 0; y < glyph.Height; y++)
        {
            for (int32_t x = 0; x < glyph.Width; x++)
            {
                if (glyph.At(x, y) == Clear)
                {
                    continue;
                }

                const int32_t at = columns ? x : y;
                span = span ? std::pair(std::min(span->first, at), std::max(span->second, at)) : std::pair(at, at);
            }
        }

        return span;
    }

    /// <summary>The width of <paramref name="character"/>'s glyph and its pixels in <paramref name="font"/>, if it lists it.</summary>
    std::optional<std::pair<int32_t, std::span<const uint8_t>>> PixelsOf(std::span<const uint8_t> font,
                                                                         uint8_t character)
    {
        if (character >= MCVfxRead32(font, CountAt))
        {
            return std::nullopt;
        }

        const auto at = static_cast<uint32_t>(MCVfxRead32(font, TableAt + character * WordBytes));
        const int32_t width = MCVfxRead32(font, at);
        const size_t size = static_cast<size_t>(width) * static_cast<size_t>(MCVfxRead32(font, HeightAt));
        return std::pair(width, font.subspan(at + WordBytes, size));
    }

    /// <summary>The glyph of <paramref name="character"/>, if <paramref name="font"/> lists it.</summary>
    std::optional<MCGlyph> GlyphOf(std::span<const uint8_t> font, uint8_t character)
    {
        const auto pixels = PixelsOf(font, character);

        if (!pixels)
        {
            return std::nullopt;
        }

        MCGlyph glyph(pixels->first, MCVfxRead32(font, HeightAt));
        std::ranges::copy(pixels->second, glyph.Pixels.begin());
        return glyph;
    }

    /// <summary>
    /// The mark of accented letter <paramref name="letter"/> alone: its rows above those it shares with
    /// <paramref name="sibling"/>, the same letter under another mark (é's ´ above the e it shares with ë).
    /// </summary>
    std::optional<MCGlyph> Mark(std::span<const uint8_t> font, uint8_t letter, uint8_t sibling)
    {
        std::optional<MCGlyph> mark = GlyphOf(font, letter);
        const std::optional<MCGlyph> other = GlyphOf(font, sibling);

        if (!mark || !other || mark->Width != other->Width)
        {
            return std::nullopt;
        }

        int32_t body = mark->Height;

        while (body > 0 && std::ranges::equal(mark->Row(body - 1), other->Row(body - 1)))
        {
            body--;
        }

        // Letters with nothing in common below, or nothing different, aren't one letter under two marks.
        if (body == mark->Height || body == 0)
        {
            return std::nullopt;
        }

        std::fill(mark->Pixels.begin() + static_cast<ptrdiff_t>(body) * mark->Width, mark->Pixels.end(), Clear);
        return mark->Blank() ? std::nullopt : mark;
    }

    /// <summary><paramref name="source"/> turned half round within the rows and columns it draws in: ¿ from ?.</summary>
    std::optional<MCGlyph> Turned(std::span<const uint8_t> font, uint8_t source)
    {
        const std::optional<MCGlyph> glyph = GlyphOf(font, source);
        const std::optional<std::pair<int32_t, int32_t>> rows = glyph ? DrawnSpan(*glyph, false) : std::nullopt;

        if (!rows)
        {
            return std::nullopt;
        }

        const auto [left, right] = *DrawnSpan(*glyph, true);
        MCGlyph turned = *glyph;

        for (int32_t y = rows->first; y <= rows->second; y++)
        {
            for (int32_t x = 0; x < glyph->Width; x++)
            {
                const int32_t fromX = x >= left && x <= right ? left + right - x : x;
                turned.At(x, y) = glyph->At(fromX, rows->first + rows->second - y);
            }
        }

        return turned;
    }

    /// <summary>Two of <paramref name="source"/> side by side, the second half its drawn width on: « from &lt;.</summary>
    std::optional<MCGlyph> Doubled(std::span<const uint8_t> font, uint8_t source)
    {
        const std::optional<MCGlyph> glyph = GlyphOf(font, source);
        const std::optional<std::pair<int32_t, int32_t>> columns = glyph ? DrawnSpan(*glyph, true) : std::nullopt;

        if (!columns)
        {
            return std::nullopt;
        }

        // Half the drawn width on, rounded up.
        const int32_t drawnWidth = columns->second - columns->first + 1;
        const int32_t step = (drawnWidth + 1) / 2;
        MCGlyph doubled(glyph->Width + step, glyph->Height);

        for (const int32_t shift : {0, step})
        {
            for (int32_t y = 0; y < glyph->Height; y++)
            {
                for (int32_t x = 0; x < glyph->Width; x++)
                {
                    if (glyph->At(x, y) != Clear)
                    {
                        doubled.At(x + shift, y) = glyph->At(x, y);
                    }
                }
            }
        }

        return doubled;
    }

    /// <summary>A font's capitals: their ink, and the row of their cap line and how many rows they are tall.</summary>
    struct MCCapitals
    {
        uint8_t Ink = 0;
        int32_t Top = 0;
        int32_t Rows = 0;
    };

    /// <summary>The capitals of <paramref name="font"/>, if it draws them in one ink (the drop-shadow fonts use two).</summary>
    std::optional<MCCapitals> CapitalsOf(std::span<const uint8_t> font)
    {
        const std::optional<MCGlyph> glyph = GlyphOf(font, Capital);
        const std::optional<std::pair<int32_t, int32_t>> rows = glyph ? DrawnSpan(*glyph, false) : std::nullopt;

        if (!rows)
        {
            return std::nullopt;
        }

        auto inked = glyph->Pixels | std::views::filter([](uint8_t pixel) { return pixel != Clear; });
        const uint8_t ink = *inked.begin();

        if (!std::ranges::all_of(inked, [ink](uint8_t pixel) { return pixel == ink; }))
        {
            return std::nullopt;
        }

        return MCCapitals{ink, rows->first, rows->second - rows->first + 1};
    }

    /// <summary>
    /// The glyph of <paramref name="drawn"/> in a font of <paramref name="height"/> rows and
    /// <paramref name="capitals"/>, with a clear column on its left as the fonts' glyphs have.
    /// </summary>
    MCGlyph Drawn(const MCDrawnGlyph& drawn, int32_t height, const MCCapitals& capitals)
    {
        std::vector<std::string_view> rows;

        for (const auto row : std::views::split(drawn.Picture, RowEnd))
        {
            if (!row.empty())
            {
                rows.emplace_back(row.begin(), row.end());
            }
        }

        const size_t widest = std::ranges::max(rows, {}, [](std::string_view row) { return row.size(); }).size();
        MCGlyph glyph(static_cast<int32_t>(widest) + 1, height);

        for (size_t row = 0; row < rows.size() && capitals.Top + static_cast<int32_t>(row) < height; row++)
        {
            for (size_t column = 0; column < rows[row].size(); column++)
            {
                if (rows[row][column] == Ink)
                {
                    glyph.At(static_cast<int32_t>(column) + 1, capitals.Top + static_cast<int32_t>(row)) = capitals.Ink;
                }
            }
        }

        return glyph;
    }

    /// <summary>Writes <paramref name="value"/> at <paramref name="at"/> in <paramref name="data"/>, low byte first.</summary>
    void Write32(std::span<uint8_t> data, size_t at, uint32_t value)
    {
        for (size_t i = 0; i < WordBytes; i++)
        {
            data[at + i] = static_cast<uint8_t>(value >> (8 * i));
        }
    }
}

bool MCFontGlyphs::Draws(std::span<const uint8_t> font, uint8_t character)
{
    // Read in place: the CONTROLS screen asks for every key it shows, each frame.
    const auto pixels = PixelsOf(font, character);
    return pixels && std::ranges::any_of(pixels->second, [](uint8_t pixel) { return pixel != Clear; });
}

void MCFontGlyphs::AddMissing(std::vector<uint8_t>& font)
{
    // The glyphs are made from the font as loaded, then added after its data, each table entry pointing at its own.
    const std::span<const uint8_t> loaded = font;
    std::vector<std::pair<uint8_t, MCGlyph>> made;

    const auto add = [&](uint8_t character, const auto& make)
    {
        const std::optional<MCGlyph> blank = GlyphOf(loaded, character);

        if (!blank || !blank->Blank() || std::ranges::contains(made | std::views::keys, character))
        {
            return;
        }

        if (std::optional<MCGlyph> glyph = make(); glyph)
        {
            made.emplace_back(character, std::move(*glyph));
        }
    };

    if (const std::optional<MCCapitals> capitals = CapitalsOf(loaded); capitals)
    {
        const int32_t height = MCVfxRead32(loaded, HeightAt);

        for (const MCDrawnGlyph& drawn : DrawnGlyphs)
        {
            if (drawn.CapRows == capitals->Rows)
            {
                add(drawn.Character, [&] { return std::optional(Drawn(drawn, height, *capitals)); });
            }
        }
    }

    add(Acute, [&] { return Mark(loaded, AcuteE, DiaeresisE); });
    add(Diaeresis, [&] { return Mark(loaded, DiaeresisE, AcuteE); });
    add(Degree, [&] { return Mark(loaded, RingA, DiaeresisA); });
    add(InvertedQuestion, [&] { return Turned(loaded, '?'); });
    add(LeftQuotes, [&] { return Doubled(loaded, '<'); });
    add(NoBreakSpace, [&] { return GlyphOf(loaded, ' '); });
    add(SoftHyphen, [&] { return GlyphOf(loaded, '-'); });
    add(RightQuotes, [&] { return Doubled(loaded, '>'); });

    for (const auto& [character, glyph] : made)
    {
        const size_t at = font.size();
        font.resize(at + WordBytes);
        Write32(font, at, static_cast<uint32_t>(glyph.Width));
        font.insert(font.end(), glyph.Pixels.begin(), glyph.Pixels.end());
        Write32(font, TableAt + character * WordBytes, static_cast<uint32_t>(at));
    }
}

std::string MCFontGlyphs::TextOf(std::string_view utf8)
{
    std::string text;
    const char* at = utf8.data();
    size_t left = utf8.size();

    while (left > 0)
    {
        const Uint32 point = SDL_StepUTF8(&at, &left);

        if (point == 0)
        {
            break;
        }

        if (point < FontCharacters)
        {
            text.push_back(static_cast<char>(point));
            continue;
        }

        // Port fix: a character past Latin-1 by the game's code page (a name's ™ was '?' on CLASSIC's screens, its
        // UTF-8 bytes in the battle's own text).
        const int windows = MCInput::CodePointToWindows1252(point);
        text.push_back(windows >= 0 ? static_cast<char>(windows) : UnknownCharacter);
    }

    return text;
}
