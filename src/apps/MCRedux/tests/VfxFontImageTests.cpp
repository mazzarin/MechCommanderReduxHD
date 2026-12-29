#include "stdafx.h"
#include "MCTest.h"
#include "TestGame.h"
#include "gui/MCFontGlyphs.h"
#include "gui/MCGuiFont.h"
#include "gui/MCGuiGlobals.h"
#include "logistics/MCClassicParts.h"
#include "logistics/MCClassicTokens.h"
#include "logistics/MCSmuti.h"
#include "sprite/MCHdArt.h"
#include "ui/MCRmlClassic.h"
#include "ui/MCRmlFlow.h"
#include "ui/MCRmlGameFonts.h"
#include "ui/MCRmlLayer.h"
#include "ui/MCRmlMenus.h"
#include "ui/MCRmlRecorder.h"
#include "lib/MCFile.h"
#include "vfx/MCVfxFunctions.h"

#include <RmlUi/Core/Context.h>
#include <RmlUi/Core/Core.h>
#include <RmlUi/Core/FontEngineInterface.h>
#include <RmlUi/Core/Mesh.h>
#include <RmlUi/Core/TextShapingContext.h>

namespace
{
    /// <summary>An 8-bit window with a pane over all of it.</summary>
    struct TestSurface
    {
        std::shared_ptr<MCWindow> Window;
        MCPane Pane{};

        TestSurface(int32_t width, int32_t height, uint8_t fill = 0) : Window(MCWindow::Make(width, height))
        {
            std::ranges::fill(Pixels(), fill);
            Pane = MCPane::Over(Window);
        }

        std::span<uint8_t> Pixels() const { return Window->Bytes(); }

        uint8_t At(int32_t x, int32_t y) const { return Pixels()[static_cast<size_t>(y) * (Window->XMax + 1) + x]; }
    };

    void Put32(std::vector<uint8_t>& data, uint32_t value)
    {
        for (int i = 0; i < 4; ++i)
        {
            data.push_back(static_cast<uint8_t>(value >> (i * 8)));
        }
    }

    /// <summary>
    /// A font of 256 characters, 3 rows high: 'A' is 2 wide with pixels 1..6, 'B' 3 wide with 7..15, the rest empty
    /// (width 0).
    /// </summary>
    std::vector<uint8_t> MakeFont()
    {
        std::vector<uint8_t> font;
        Put32(font, 1);   // version
        Put32(font, 256); // char_count
        Put32(font, 3);   // char_height
        Put32(font, 0);   // font_background
        const size_t offsets = font.size();
        font.resize(offsets + 256 * 4);
        const auto setOffset = [&](int c, uint32_t offset) { std::memcpy(font.data() + offsets + c * 4, &offset, 4); };
        const uint32_t empty = static_cast<uint32_t>(font.size());
        Put32(font, 0);

        for (int c = 0; c < 256; ++c)
        {
            setOffset(c, empty);
        }

        setOffset('A', static_cast<uint32_t>(font.size()));
        Put32(font, 2);

        for (uint8_t p = 1; p <= 6; ++p)
        {
            font.push_back(p);
        }

        setOffset('B', static_cast<uint32_t>(font.size()));
        Put32(font, 3);

        for (uint8_t p = 7; p <= 15; ++p)
        {
            font.push_back(p);
        }

        return font;
    }

    /// <summary>LSB-first bit writer for GIF LZW data.</summary>
    struct BitWriter
    {
        std::vector<uint8_t> Bytes;
        uint32_t Buffer = 0;
        int Count = 0;

        void Write(uint32_t code, int bits)
        {
            Buffer |= code << Count;
            Count += bits;

            while (Count >= 8)
            {
                Bytes.push_back(static_cast<uint8_t>(Buffer));
                Buffer >>= 8;
                Count -= 8;
            }
        }

        void Flush()
        {
            if (Count > 0)
            {
                Bytes.push_back(static_cast<uint8_t>(Buffer));
            }

            Buffer = 0;
            Count = 0;
        }
    };

    /// <summary>
    /// A GIF87a of 4-colour pixels (minimum code size 2): a clear code before every two literal codes keeps the code
    /// size at 3 bits, which any LZW decoder reads back.
    /// </summary>
    std::vector<uint8_t> MakeGif(int width, int height, const std::vector<uint8_t>& pixels, bool interlaced)
    {
        std::vector<uint8_t> gif = {'G', 'I', 'F', '8', '7', 'a'};
        gif.push_back(static_cast<uint8_t>(width));
        gif.push_back(static_cast<uint8_t>(width >> 8));
        gif.push_back(static_cast<uint8_t>(height));
        gif.push_back(static_cast<uint8_t>(height >> 8));
        gif.push_back(0x81); // global colour table of 4 entries
        gif.push_back(3);    // background
        gif.push_back(0);
        const uint8_t colors[12] = {0, 0, 0, 252, 0, 0, 0, 128, 0, 4, 8, 255};
        gif.insert(gif.end(), colors, colors + 12);
        gif.push_back(',');

        for (int i = 0; i < 4; ++i)
        {
            gif.push_back(0);
        }

        gif.push_back(static_cast<uint8_t>(width));
        gif.push_back(static_cast<uint8_t>(width >> 8));
        gif.push_back(static_cast<uint8_t>(height));
        gif.push_back(static_cast<uint8_t>(height >> 8));
        gif.push_back(interlaced ? 0x40 : 0);
        gif.push_back(2); // minimum code size

        BitWriter bits;

        for (size_t i = 0; i < pixels.size(); ++i)
        {
            if (i % 2 == 0)
            {
                bits.Write(4, 3);
            }

            bits.Write(pixels[i], 3);
        }

        bits.Write(5, 3);
        bits.Flush();

        for (size_t i = 0; i < bits.Bytes.size(); i += 255)
        {
            const size_t n = std::min<size_t>(255, bits.Bytes.size() - i);
            gif.push_back(static_cast<uint8_t>(n));
            gif.insert(gif.end(), bits.Bytes.begin() + static_cast<ptrdiff_t>(i),
                       bits.Bytes.begin() + static_cast<ptrdiff_t>(i + n));
        }

        gif.push_back(0);
        gif.push_back(';');
        return gif;
    }

    std::vector<uint8_t> ReadGameFile(std::string_view name)
    {
        MCFile file;

        if (file.Open(name) != 0)
        {
            return {};
        }

        std::vector<uint8_t> data(file.FileSize());
        file.Read(data);
        return data;
    }
}

TEST_CASE("vfx font: glyphs copy whole without a table, and clip to the pane")
{
    std::vector<uint8_t> font = MakeFont();
    CHECK_EQ(VfxFontHeight(font), 3);
    CHECK_EQ(VfxCharacterWidth(font, 'A'), 2);
    CHECK_EQ(VfxCharacterWidth(font, 'B'), 3);

    TestSurface surface(8, 6, 99);
    CHECK_EQ(VfxCharacterDraw(surface.Pane, 1, 2, font, 'B', std::nullopt), 3);

    for (int y = 0; y < 3; ++y)
    {
        for (int x = 0; x < 3; ++x)
        {
            CHECK_EQ(surface.At(1 + x, 2 + y), static_cast<uint8_t>(7 + y * 3 + x));
        }
    }

    CHECK_EQ(surface.At(0, 2), 99);
    CHECK_EQ(surface.At(4, 2), 99);
    CHECK_EQ(surface.At(1, 1), 99);

    // Clipped at the top-left corner of a pane that starts at (2, 1): only the glyph's bottom-right pixel lands.
    TestSurface clipped(8, 6, 99);
    clipped.Pane = MCPane{clipped.Window, 2, 1, 5, 4};
    CHECK_EQ(VfxCharacterDraw(clipped.Pane, -2, -2, font, 'B', std::nullopt), 3);
    CHECK_EQ(clipped.At(2, 1), 15);
    CHECK_EQ(clipped.At(1, 1), 99);
    CHECK_EQ(clipped.At(2, 0), 99);
    // Wholly outside: nothing drawn, the width still returned.
    CHECK_EQ(VfxCharacterDraw(clipped.Pane, 10, 0, font, 'A', std::nullopt), 2);
    // Clipped at the right and bottom.
    CHECK_EQ(VfxCharacterDraw(clipped.Pane, 2, 2, font, 'B', std::nullopt), 3);
    CHECK_EQ(clipped.At(4, 3), 7);
    CHECK_EQ(clipped.At(5, 3), 8);
    CHECK_EQ(clipped.At(5, 4), 11);
    CHECK_EQ(clipped.At(6, 3), 99);
    CHECK_EQ(clipped.At(4, 5), 99);
}

TEST_CASE("vfx font: a colour table maps pixels, 255 is transparent, strings advance")
{
    std::vector<uint8_t> font = MakeFont();
    uint8_t table[256];

    for (int i = 0; i < 256; ++i)
    {
        table[i] = static_cast<uint8_t>(i + 100);
    }

    table[1] = 255;
    table[4] = 255;

    TestSurface surface(8, 4, 50);
    VfxStringDraw(surface.Pane, 0, 0, font, "AB", table);
    CHECK_EQ(surface.At(0, 0), 50); // pixel 1 transparent
    CHECK_EQ(surface.At(1, 0), 102);
    CHECK_EQ(surface.At(0, 1), 103);
    CHECK_EQ(surface.At(1, 1), 50);  // pixel 4 transparent
    CHECK_EQ(surface.At(2, 0), 107); // 'B' starts after 'A''s 2 columns
    CHECK_EQ(surface.At(4, 2), 115);
    CHECK_EQ(surface.At(5, 0), 50);
}

TEST_CASE("vfx pcx: an 8-bit RLE picture decodes row by row")
{
    std::vector<uint8_t> pcx(0x80, 0);
    pcx[0] = 10;
    pcx[1] = 5;
    pcx[2] = 1;
    pcx[3] = 8;
    pcx[8] = 3;   // xMax
    pcx[0xa] = 1; // yMax
    pcx[0x41] = 1;
    pcx[0x42] = 4; // bytes per line
    const uint8_t data[] = {0xc3, 7, 9, /* row 1 */ 0xc1, 0xc5, 1, 2, 0xc2, 3};
    pcx.insert(pcx.end(), data, data + sizeof(data));
    std::vector<uint8_t> palette(0x300);

    for (int i = 0; i < 0x300; ++i)
    {
        palette[i] = static_cast<uint8_t>(i);
    }

    pcx.push_back(12);
    pcx.insert(pcx.end(), palette.begin(), palette.end());

    CHECK_EQ(VfxPcxResolution(pcx), (4 << 16) | 2);
    TestSurface surface(6, 3, 0xee);
    CHECK_EQ(VfxPcxDraw(surface.Pane, pcx), 0);
    const uint8_t expected[2][4] = {{7, 7, 7, 9}, {0xc5, 1, 2, 3}};

    for (int y = 0; y < 2; ++y)
    {
        for (int x = 0; x < 4; ++x)
        {
            CHECK_EQ(surface.At(x, y), expected[y][x]);
        }
    }

    CHECK_EQ(surface.At(4, 0), 0xee);
    CHECK_EQ(surface.At(0, 2), 0xee);

    MCVfxRgb out[256];
    VfxPcxPalette(pcx, out);
    CHECK_EQ(out[1].R, 3 >> 2);
    CHECK_EQ(out[255].B, 0x2ff % 256 >> 2);
}

TEST_CASE("vfx gif: plain and interlaced pictures decode to their pixels")
{
    const int width = 3;
    const int height = 8;
    std::vector<uint8_t> pixels(width * height);

    for (size_t i = 0; i < pixels.size(); ++i)
    {
        pixels[i] = static_cast<uint8_t>((i * 7 + i / 5) % 4);
    }

    std::vector<uint8_t> gif = MakeGif(width, height, pixels, false);
    CHECK(VfxGifResolution(gif) == ((width << 16) | height));
    TestSurface surface(5, 10, 0xee);
    CHECK(VfxGifDraw(surface.Pane, gif) == 3);

    for (int y = 0; y < height; ++y)
    {
        for (int x = 0; x < width; ++x)
        {
            CHECK_EQ(surface.At(x, y), pixels[static_cast<size_t>(y * width + x)]);
        }
    }

    CHECK_EQ(surface.At(3, 0), 0xee);
    CHECK_EQ(surface.At(0, 8), 0xee);

    // Interlaced: stored rows 0, 4 | 2, 6 | 1, 3, 5, 7.
    const int order[8] = {0, 4, 2, 6, 1, 3, 5, 7};
    std::vector<uint8_t> stored;

    for (int row : order)
    {
        stored.insert(stored.end(), pixels.begin() + row * width, pixels.begin() + (row + 1) * width);
    }

    gif = MakeGif(width, height, stored, true);
    TestSurface interlaced(5, 10, 0xee);
    CHECK(VfxGifDraw(interlaced.Pane, gif).has_value());

    for (int y = 0; y < height; ++y)
    {
        for (int x = 0; x < width; ++x)
        {
            CHECK_EQ(interlaced.At(x, y), pixels[static_cast<size_t>(y * width + x)]);
        }
    }

    MCVfxRgb palette[256] = {};
    CHECK(VfxGifPalette(gif, palette).has_value());
    CHECK_EQ(palette[1].R, 63);
    CHECK_EQ(palette[2].G, 32);
    CHECK_EQ(palette[3].B, 63);
    CHECK_EQ(palette[4].R, 0);
}

/// <summary>
/// A GIF the game can't draw is refused with its reason, before anything is drawn (issue #25: a zero-width image wrote
/// its pixels past the line, a code size of 12 or more ran over the code tables, and short files were read past).
/// Image data that ends early draws the pixels it holds.
/// </summary>
TEST_CASE("vfx gif: a damaged picture is refused, and a cut-off one draws what it holds")
{
    // MakeGif's layout: the image descriptor at 25 (its width at 30, height at 32), the code size at 35.
    const std::vector<uint8_t> pixels(3 * 8, 1);
    const std::vector<uint8_t> good = MakeGif(3, 8, pixels, false);
    const auto refused = [](std::vector<uint8_t> gif)
    {
        TestSurface surface(5, 10, 0xee);
        std::array<MCVfxRgb, 256> palette{};
        const bool refusedAll = !VfxGifDraw(surface.Pane, gif).has_value() && !VfxGifResolution(gif).has_value() &&
                                !VfxGifPalette(gif, palette).has_value();
        return refusedAll && std::ranges::all_of(surface.Pixels(), [](uint8_t p) { return p == 0xee; });
    };

    std::vector<uint8_t> zeroWidth = good;
    zeroWidth[30] = 0;
    CHECK(refused(zeroWidth));
    std::vector<uint8_t> zeroHeight = good;
    zeroHeight[32] = 0;
    CHECK(refused(zeroHeight));

    for (const uint8_t codeSize : {0, 12, 13, 255})
    {
        MCTest::Scope scope(std::format("code size {}", codeSize));
        std::vector<uint8_t> wide = good;
        wide[35] = codeSize;
        CHECK(refused(wide));
    }

    for (const size_t size : {0, 12, 20, 34, 35})
    {
        MCTest::Scope scope(std::format("{} bytes", size));
        CHECK(refused(std::vector<uint8_t>(good.begin(), good.begin() + static_cast<std::ptrdiff_t>(size))));
    }

    // Cut inside the image data: the rows it holds are drawn, the rest left alone.
    TestSurface surface(5, 10, 0xee);
    const std::vector<uint8_t> cut(good.begin(), good.begin() + 40);
    CHECK(VfxGifDraw(surface.Pane, cut) == 3);
    CHECK_EQ(surface.At(0, 0), 1);
    CHECK_EQ(surface.At(0, 7), 0xee);
}

TEST_CASE("vfx ilbm: PBM pictures decode, raw and ByteRun1")
{
    const auto makeIff = [](std::string_view type, uint8_t compression, const std::vector<uint8_t>& body)
    {
        std::vector<uint8_t> iff = {'F', 'O', 'R', 'M', 0, 0, 0, 0};
        iff.insert(iff.end(), type.begin(), type.end());
        const std::array<uint8_t, 28> bmhd = {'B', 'M', 'H', 'D', 0,           0, 0, 20, 0, 4, 0, 2, 0, 0,
                                              0,   0,   8,   0,   compression, 0, 0, 9,  1, 1, 0, 4, 0, 2};
        iff.insert(iff.end(), bmhd.begin(), bmhd.end());
        const std::array<uint8_t, 8> header = {'B', 'O', 'D', 'Y', 0, 0, 0, static_cast<uint8_t>(body.size())};
        iff.insert(iff.end(), header.begin(), header.end());
        iff.insert(iff.end(), body.begin(), body.end());
        return iff;
    };

    std::vector<uint8_t> raw = makeIff("PBM ", 0, {1, 2, 3, 4, 5, 6, 7, 8});
    CHECK_EQ(VfxIlbmResolution(raw), (4 << 16) | 2);
    TestSurface surface(5, 3, 0xee);
    CHECK_EQ(VfxIlbmDraw(surface.Pane, raw), 9);

    for (int i = 0; i < 8; ++i)
    {
        CHECK_EQ(surface.At(i % 4, i / 4), static_cast<uint8_t>(i + 1));
    }

    CHECK_EQ(surface.At(4, 0), 0xee);

    std::vector<uint8_t> packed = makeIff("PBM ", 1, {0xfd, 5, /* row 1 */ 1, 6, 7, 0xff, 8});
    TestSurface unpacked(5, 3, 0xee);
    VfxIlbmDraw(unpacked.Pane, packed);
    const uint8_t expected[8] = {5, 5, 5, 5, 6, 7, 8, 8};

    for (int i = 0; i < 8; ++i)
    {
        CHECK_EQ(unpacked.At(i % 4, i / 4), expected[i]);
    }
}

TEST_CASE("vfx color_scan: distinct colours in scan order")
{
    TestSurface surface(4, 3, 0);
    std::ranges::copy(std::to_array<uint8_t>({1, 2, 3, 4, /**/ 5, 6, 7, 8, /**/ 9, 9, 9, 9}), surface.Pixels().begin());
    MCPane pane{surface.Window, 1, 0, 2, 1};
    uint32_t colors[256] = {};
    CHECK_EQ(VfxColorScan(pane, colors), 4);
    // Rows top to bottom, each right to left.
    CHECK_EQ(colors[0], 3u);
    CHECK_EQ(colors[1], 2u);
    CHECK_EQ(colors[2], 7u);
    CHECK_EQ(colors[3], 6u);
    CHECK_EQ(VfxColorScan(surface.Pane, {}), 9);
}

TEST_CASE("vfx window_fade: the used colours reach the target palette")
{
    TestSurface surface(4, 2, 1);
    surface.Pixels()[3] = 2;
    MCVfxRgb target[256] = {};

    for (int i = 0; i < 256; ++i)
    {
        VfxDacPalette[i] = MCVfxRgb{10, 20, 30};
        target[i] = MCVfxRgb{0, 0, 0};
    }

    target[1] = MCVfxRgb{63, 0, 30};
    target[2] = MCVfxRgb{0, 40, 5};
    static int waits;
    waits = 0;
    VfxWaitRetraceHook = [] { ++waits; };
    VfxWindowFade(*surface.Window, target, 20);
    VfxWaitRetraceHook = {};
    CHECK_EQ(VfxDacPalette[1].R, 63);
    CHECK_EQ(VfxDacPalette[1].G, 0);
    CHECK_EQ(VfxDacPalette[1].B, 30);
    CHECK_EQ(VfxDacPalette[2].R, 0);
    CHECK_EQ(VfxDacPalette[2].G, 40);
    CHECK_EQ(VfxDacPalette[2].B, 5);
    CHECK_EQ(VfxDacPalette[3].R, 10); // not in the window: untouched
    CHECK(waits >= 19 && waits <= 21);
}

TEST_CASE("game: palettex.gif decodes to the reference pixels")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    MCTestGame::OpenFastFiles();
    std::vector<uint8_t> gif = ReadGameFile("data\\palette\\palettex.gif");
    REQUIRE(!gif.empty());
    CHECK(VfxGifResolution(gif) == ((640 << 16) | 400));

    TestSurface surface(640, 400, 0);
    CHECK(VfxGifDraw(surface.Pane, gif) == 16);
    // FNV-1a of the pixels as an independent decoder (PIL) gives them.
    uint32_t hash = 0x811c9dc5;

    for (uint8_t p : surface.Pixels())
    {
        hash = (hash ^ p) * 0x01000193;
    }

    CHECK_EQ(hash, 0xa27515bfu);
    CHECK_EQ(VfxColorScan(surface.Pane, {}), 155);

    MCVfxRgb palette[256];
    CHECK(VfxGifPalette(gif, palette).has_value());
    CHECK_EQ(palette[0].R, 63);
    CHECK_EQ(palette[0].G, 0);
    CHECK_EQ(palette[0].B, 56);
}

TEST_CASE("game: the fonts decode and draw")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    MCTestGame::OpenFastFiles();

    for (const std::string_view name :
         {"data\\fonts\\WHITE12.FNT", "data\\fonts\\DIM10.FNT", "data\\fonts\\LBLACK.FNT"})
    {
        MCTest::Scope scope(name);
        std::vector<uint8_t> font = ReadGameFile(name);
        REQUIRE(font.size() > 0x10 + 4);
        int32_t count;
        std::memcpy(&count, font.data() + 4, 4);
        const int32_t height = VfxFontHeight(font);
        CHECK(height > 4 && height < 32);
        // char_count can exceed 256 (WHITE12.FNT has 280 entries, LBLACK.FNT 770); strings index only the first 256.
        REQUIRE(count > 0 && 0x10 + static_cast<size_t>(count) * 4 <= font.size());
        CHECK(VfxFontFits(font));

        // A glyph whose width runs past the data, or a table that does, is refused; a character past the table has
        // no width.
        CHECK_EQ(VfxCharacterWidth(font, count), 0);
        std::vector<uint8_t> damaged = font;
        int32_t firstGlyph = 0;
        std::memcpy(&firstGlyph, damaged.data() + 0x10, 4);
        const int32_t hugeWidth = 0x7fffffff;
        std::memcpy(damaged.data() + firstGlyph, &hugeWidth, 4);
        CHECK(!VfxFontFits(damaged));
        const int32_t longTable = static_cast<int32_t>(font.size());
        damaged = font;
        std::memcpy(damaged.data() + 4, &longTable, 4);
        CHECK(!VfxFontFits(damaged));

        // Every glyph lies inside the file.
        for (int32_t c = 0; c < count; ++c)
        {
            int32_t offset;
            std::memcpy(&offset, font.data() + 0x10 + c * 4, 4);
            REQUIRE(offset >= 0x10 + count * 4 && static_cast<size_t>(offset) + 4 <= font.size());
            const int32_t width = VfxCharacterWidth(font, c);
            CHECK(width >= 0 && width < 64);
            CHECK(static_cast<size_t>(offset) + 4 + static_cast<size_t>(width) * height <= font.size());
        }

        CHECK(VfxCharacterWidth(font, 'M') > 0);

        // Drawn through an identity table with the background made transparent, the text stays in its box.
        int32_t background;
        std::memcpy(&background, font.data() + 0xc, 4);
        uint8_t table[256];

        for (int i = 0; i < 256; ++i)
        {
            table[i] = static_cast<uint8_t>(i);
        }

        table[static_cast<uint8_t>(background)] = 255;
        TestSurface surface(200, 40, 0xfe);
        VfxStringDraw(surface.Pane, 5, 5, font, "MechCommander", table);
        int32_t drawn = 0;

        for (int y = 0; y < 40; ++y)
        {
            for (int x = 0; x < 200; ++x)
            {
                if (surface.At(x, y) == 0xfe)
                {
                    continue;
                }

                ++drawn;
                CHECK(y >= 5 && y < 5 + height && x >= 5);
            }
        }

        CHECK(drawn > 20);
    }
}

namespace
{
    /// <summary>A font's glyph: its width and its pixels, row by row (the layout in vfx/MCVfxFunctions.h).</summary>
    struct MCTestGlyph
    {
        int32_t Width = 0;
        std::vector<uint8_t> Pixels;

        bool operator==(const MCTestGlyph&) const = default;
    };

    MCTestGlyph GlyphOf(std::span<const uint8_t> font, uint8_t character)
    {
        int32_t offset = 0;
        std::memcpy(&offset, font.data() + 0x10 + static_cast<size_t>(character) * 4, 4);
        MCTestGlyph glyph{VfxCharacterWidth(font, character), {}};
        const auto pixels = font.subspan(static_cast<size_t>(offset) + 4,
                                         static_cast<size_t>(glyph.Width) * static_cast<size_t>(VfxFontHeight(font)));
        glyph.Pixels.assign(pixels.begin(), pixels.end());
        return glyph;
    }

    /// <summary>Game font <paramref name="name"/> as the files hold it, and with MCFontGlyphs' glyphs added.</summary>
    std::pair<std::vector<uint8_t>, std::vector<uint8_t>> FontBeforeAndAfter(std::string_view name)
    {
        std::vector<uint8_t> loaded = ReadGameFile(name);
        REQUIRE(VfxFontFits(loaded));
        std::vector<uint8_t> filled = loaded;
        MCFontGlyphs::AddMissing(filled);
        REQUIRE(VfxFontFits(filled));
        return {std::move(loaded), std::move(filled)};
    }
}

/// <summary>
/// Port-only (MCFontGlyphs): WHITE.FNT gets glyphs for the characters it lists blank: ´ is é's mark alone (its rows
/// above the e it shares with ë), ¿ is ? turned half round, and § is drawn in the font's ink from its capitals' top
/// row, with a clear column on its left; the rest of Windows-1252's drawn too, a name's ’ or ™ (the user's, 20 Dec), the
/// no-break space its space. Its own glyphs stay as they were (¡ and œ among them, the two characters of 0x80-0xBF it
/// draws) and a character nothing makes (0x81, undefined) stays blank;
/// the drop-shadow font gets the cut glyphs but not the drawn ones (it has two inks), and a font listing nothing past
/// 0x8B is left alone.
/// </summary>
TEST_CASE("game: the fonts get glyphs for the characters they leave blank")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    MCTestGame::OpenFastFiles();
    constexpr uint8_t Clear = 0xff;
    constexpr uint8_t Undefined = 0x81;
    constexpr uint8_t NoBreakSpace = 0xa0;
    constexpr uint8_t Section = 0xa7;
    constexpr uint8_t Acute = 0xb4;
    constexpr uint8_t InvertedQuestion = 0xbf;
    constexpr uint8_t AcuteE = 0xe9;
    // WHITE.FNT's é: its mark is in rows 0-1, the e in the rows below; its ? fills rows 0-5 and columns 1-4.
    constexpr int32_t MarkRows = 2;
    constexpr int32_t QuestionRows = 6;
    constexpr int32_t QuestionLeft = 1;
    constexpr int32_t QuestionRight = 4;
    const auto [loaded, font] = FontBeforeAndAfter("data\\fonts\\WHITE.FNT");
    const int32_t height = VfxFontHeight(font);
    int32_t count = 0;
    std::memcpy(&count, font.data() + 4, 4);

    // Every Windows-1252 character it lists blank but the no-break space (its space) and œ (drawn already).
    constexpr std::array<uint8_t, 56> Made = {0x80, 0x82, 0x83, 0x84, 0x85, 0x86, 0x87, 0x88, 0x89, 0x8a, 0x8b, 0x8c,
                                              0x8e, 0x91, 0x92, 0x93, 0x94, 0x95, 0x96, 0x97, 0x98, 0x99, 0x9a, 0x9b,
                                              0x9e, 0x9f, 0xa2, 0xa3, 0xa4, 0xa5, 0xa6, 0xa7, 0xa8, 0xa9, 0xaa, 0xab,
                                              0xac, 0xad, 0xae, 0xaf, 0xb0, 0xb1, 0xb2, 0xb3, 0xb4, 0xb5, 0xb6, 0xb7,
                                              0xb8, 0xb9, 0xba, 0xbb, 0xbc, 0xbd, 0xbe, 0xbf};

    for (const uint8_t character : Made)
    {
        MCTest::Scope scope(std::format("character {:#x}", character));
        CHECK(!MCFontGlyphs::Draws(loaded, character));
        CHECK(MCFontGlyphs::Draws(font, character));
    }

    // And the 10- and 12-line fonts (8 rows to the capitals), from their own pictures.
    for (const char* tall : {"data\\fonts\\WHITE10.FNT", "data\\fonts\\WHITE12.FNT"})
    {
        const auto [tallLoaded, tallFont] = FontBeforeAndAfter(tall);

        for (const uint8_t character : Made)
        {
            MCTest::Scope scope(std::format("{} character {:#x}", tall, character));
            CHECK(!MCFontGlyphs::Draws(tallLoaded, character));
            CHECK(MCFontGlyphs::Draws(tallFont, character));
        }
    }

    CHECK(!MCFontGlyphs::Draws(font, Undefined));
    CHECK(GlyphOf(font, NoBreakSpace) == GlyphOf(font, ' '));

    for (int32_t character = 0; character < std::min(count, 256); character++)
    {
        if (MCFontGlyphs::Draws(loaded, static_cast<uint8_t>(character)))
        {
            MCTest::Scope scope(std::format("character {:#x}", character));
            CHECK(GlyphOf(font, static_cast<uint8_t>(character)) == GlyphOf(loaded, static_cast<uint8_t>(character)));
        }
    }

    const MCTestGlyph acute = GlyphOf(font, Acute);
    const MCTestGlyph acuteE = GlyphOf(font, AcuteE);
    REQUIRE_EQ(acute.Width, acuteE.Width);

    for (size_t i = 0; i < acute.Pixels.size(); i++)
    {
        const bool mark = static_cast<int32_t>(i) / acute.Width < MarkRows;
        CHECK_EQ(acute.Pixels[i], mark ? acuteE.Pixels[i] : Clear);
    }

    const MCTestGlyph inverted = GlyphOf(font, InvertedQuestion);
    const MCTestGlyph question = GlyphOf(font, '?');
    REQUIRE_EQ(inverted.Width, question.Width);

    for (int32_t y = 0; y < height; y++)
    {
        const int32_t fromY = y < QuestionRows ? QuestionRows - 1 - y : y;

        for (int32_t x = 0; x < question.Width; x++)
        {
            const int32_t fromX = x >= QuestionLeft && x <= QuestionRight ? QuestionLeft + QuestionRight - x : x;
            CHECK_EQ(inverted.Pixels[static_cast<size_t>(y * question.Width + x)],
                     question.Pixels[static_cast<size_t>(fromY * question.Width + fromX)]);
        }
    }

    // § in the ink of H, from H's top row.
    const MCTestGlyph capital = GlyphOf(font, 'H');
    const MCTestGlyph section = GlyphOf(font, Section);
    const auto firstInk = [](const MCTestGlyph& glyph)
    { return std::ranges::find_if(glyph.Pixels, [](uint8_t pixel) { return pixel != Clear; }); };
    const uint8_t ink = *firstInk(capital);
    CHECK_EQ(std::distance(section.Pixels.begin(), firstInk(section)) / section.Width,
             std::distance(capital.Pixels.begin(), firstInk(capital)) / capital.Width);

    for (size_t i = 0; i < section.Pixels.size(); i++)
    {
        CHECK((section.Pixels[i] == Clear || section.Pixels[i] == ink));
        CHECK((i % static_cast<size_t>(section.Width) != 0 || section.Pixels[i] == Clear));
    }

    const auto [dropLoaded, drop] = FontBeforeAndAfter("data\\fonts\\YELLDRP.FNT");
    CHECK(MCFontGlyphs::Draws(drop, Acute));
    CHECK(!MCFontGlyphs::Draws(drop, Section));

    const auto [dimLoaded, dim] = FontBeforeAndAfter("data\\fonts\\DIM.FNT");
    CHECK(dim == dimLoaded);
}

/// <summary>
/// Port fix: CLASSIC's screens draw a player's name (UTF-8 from the network) in the game's fonts by the game's code page,
/// Windows-1252: its ™ the fonts' 0x99, which WHITE.FNT draws (MCFontGlyphs), not '?'. The 1998 bytes the screens pass
/// as code points (MCChatView::AsUtf8) keep their bytes; a character the code page lacks is '?'.
/// </summary>
/// <summary>
/// Port fix (the user's 21 Dec): the battle's own text drawing a player's name (a hover tag's owner line, the latencies
/// line) takes it in the game fonts' characters as CLASSIC's screens do: "Ace™" with the fonts' 0x99, which showed as
/// "â„¢" (its UTF-8 bytes); Latin-1 its own bytes, a character the code page lacks '?'.
/// </summary>
TEST_CASE("game: the battle's own text has a name's trade mark sign as the game fonts' 0x99, not its UTF-8 bytes")
{
    CHECK_EQ(MCFontGlyphs::TextOf("Ace\xe2\x84\xa2"), std::string("Ace\x99"));
    CHECK_EQ(MCFontGlyphs::TextOf("Ren\xc3\xa9 \xe2\x82\xac"), std::string("Ren\xe9 \x80"));
    CHECK_EQ(MCFontGlyphs::TextOf("Ace \xe3\x81\x82"), std::string("Ace ?"));
    CHECK_EQ(MCFontGlyphs::TextOf("Latencies -- <Bob:   40> "), std::string("Latencies -- <Bob:   40> "));
}

TEST_CASE("game: a name's trademark sign is the game fonts' 0x99, drawn; a character past the code page '?'")
{
    constexpr uint8_t TradeMark = 0x99;
    constexpr uint8_t Euro = 0x80;
    const std::vector<uint8_t> name = {'A', 'c', 'e', TradeMark};
    const std::vector<uint8_t> bytes = {TradeMark, 0xe9, Euro};
    const std::vector<uint8_t> unknown = {'?'};
    CHECK(MCRmlGameFonts::Characters("Ace\xe2\x84\xa2") == name);
    CHECK(MCRmlGameFonts::Characters("\xc2\x99\xc3\xa9\xe2\x82\xac") == bytes);
    CHECK(MCRmlGameFonts::Characters("\xe3\x81\x82") == unknown);

    if (!MCTestGame::Available())
    {
        return;
    }

    MCTestGame::OpenFastFiles();
    const auto [loaded, font] = FontBeforeAndAfter("data\\fonts\\WHITE.FNT");
    CHECK(!MCFontGlyphs::Draws(loaded, TradeMark));
    CHECK(MCFontGlyphs::Draws(font, TradeMark));
}

/// <summary>
/// CLASSIC's words on a window: 1998's own pixels, each a whole number of the window's, where one is near its scale;
/// shapes at the full size where the scale is four and more and none is as near (4K); else the strokes, as every one is
/// with the smooth font on. As they were with HD art off, and on a 640x480 view.
/// </summary>
TEST_CASE("menus: CLASSIC's letters are whole at 1080, 1440 and 1600 lines, shapes at 4K, else strokes")
{
    using MCLettering = MCRmlGameFonts::MCLettering;
    using MCWay = MCLettering::MCWay;

    struct MCWindow
    {
        int Width;
        int Height;
        MCWay Way;
        int32_t Times;
    };

    constexpr std::array<MCWindow, 12> Windows = {{
        {640, 480, MCWay::Pixels, 1},
        {1366, 768, MCWay::Strokes, 1},
        {1440, 900, MCWay::Strokes, 1},
        {1280, 960, MCWay::Whole, 2},
        {1920, 1080, MCWay::Whole, 2},
        {1920, 1200, MCWay::Strokes, 1},
        {2560, 1440, MCWay::Whole, 3},
        {3440, 1440, MCWay::Whole, 3},
        {2560, 1600, MCWay::Whole, 3},
        {3024, 1890, MCWay::Whole, 4},
        {3024, 1964, MCWay::Whole, 4},
        {3840, 2160, MCWay::Shapes, 5},
    }};

    for (const MCWindow& window : Windows)
    {
        MCTest::Scope scope(std::format("{}x{}", window.Width, window.Height));
        const int stage = MCRmlClassic::FillingWidth(window.Width, window.Height);
        const MCRmlClassic::MCView view = MCRmlClassic::ViewOf(window.Width, window.Height, stage);
        const MCLettering drawn = MCRmlClassic::LetteringOf(view, true);
        CHECK(drawn.Way == window.Way);
        CHECK_EQ(drawn.Times, window.Times);
        GSmoothFont = 1;
        const MCLettering smooth = MCRmlClassic::LetteringOf(view, true);
        GSmoothFont = 0;
        CHECK(smooth.Way == (window.Way == MCWay::Pixels ? MCWay::Pixels : MCWay::Strokes));
        CHECK(MCRmlClassic::LetteringOf(view, false) == MCLettering{});

        // A line ends short of its place by as much as its letters are smaller, and never a hair past it unseen.
        const float scale = static_cast<float>(view.Height) / static_cast<float>(MCRmlClassic::ScreenHeight);
        const float share = window.Way == MCWay::Whole ? static_cast<float>(window.Times) / scale : 1.0f;
        CHECK(std::abs(drawn.Share - share) < 0.001f);
        CHECK(drawn.Share < 1.02f);
    }
}

/// <summary>
/// Past 16:9 PURCHASING's and the 'MECH BAY's right part is drawn larger than the rest of the stage, its words as much
/// larger: their own whole number of the window's pixels, and their own share of their place. The rest keep the stage's.
/// </summary>
TEST_CASE("menus: CLASSIC's words in the part drawn larger on a wide window are as much larger")
{
    using MCPart = MCRmlGameFonts::MCPart;
    using MCWay = MCRmlGameFonts::MCLettering::MCWay;

    struct MCWide
    {
        Rml::Vector2i Window;
        int32_t Stage;
        int32_t Pane;
    };

    constexpr int Line = 100;
    const std::array<MCWide, 5> windows = {
        {{{1920, 1080}, 2, 2}, {{2560, 1080}, 2, 3}, {{3440, 1440}, 3, 4}, {{3840, 1600}, 3, 4}, {{5120, 1440}, 3, 6}}};

    for (const MCWide& wide : windows)
    {
        MCTest::Scope scope(std::format("{}x{}", wide.Window.x, wide.Window.y));
        MCRmlClassic::FollowLettering(wide.Window, true);
        const int stageWidth = MCRmlClassic::FillingWidth(wide.Window.x, wide.Window.y);
        const float stage = MCRmlClassic::PixelsAStagePixel(wide.Window, stageWidth);
        const float pane = stage * static_cast<float>(MCRmlClassic::PaneOf(stageWidth).Scale);
        CHECK_EQ(MCRmlGameFonts::Lettering().Times, wide.Stage);
        CHECK_EQ(MCRmlGameFonts::Lettering(MCPart::Pane).Times, wide.Pane);

        for (const auto& [part, scale] : {std::pair{MCPart::Stage, stage}, std::pair{MCPart::Pane, pane}})
        {
            const MCRmlGameFonts::MCLettering& lettering = MCRmlGameFonts::Lettering(part);
            const float share = lettering.Way == MCWay::Whole ? static_cast<float>(lettering.Times) / scale : 1.0f;
            CHECK_EQ(MCRmlGameFonts::WidthShown(Line, part), static_cast<int>(std::lround(Line * share)));
        }

        // None of the part past the stage's right edge.
        const MCRmlClassic::MCPanePlace place = MCRmlClassic::PaneOf(stageWidth);
        CHECK(place.Left + place.Scale * MCClassicTokens::Screen::PaneWidth < stageWidth + 0.001);
        MCRmlClassic::FollowLettering(wide.Window, false);
        CHECK(MCRmlGameFonts::Lettering(MCPart::Pane) == MCRmlGameFonts::MCLettering{});
    }

    MCRmlGameFonts::Refresh({});
}

/// <summary>
/// Letters drawn whole land on the window's pixels whatever the stage's scale and their place on it: a line's first
/// letter on the pixel nearest its place, in the middle of its height there, and every font pixel after it two of the
/// window's a side, so what's drawn is the font's own pixels, enlarged. Another line starts at its own place.
/// </summary>
TEST_CASE("menus: whole letters start on a window pixel, each font pixel two of the window's")
{
    constexpr int32_t Times = 2;
    constexpr float Scale = 2.25f;
    constexpr float LetterWidth = 4.0f;
    constexpr float LetterHeight = 8.0f;
    constexpr float LineStep = 10.0f;
    constexpr size_t Corners = 4;
    MCRmlRecorder recorder(
        [](std::string_view) -> std::expected<MCRmlRecorder::MCLoaded, std::string>
        {
            return MCRmlRecorder::MCLoaded{MCRmlRecorder::MakeTexture(1, 1, {255, 255, 255, 255}, false), 1, 1, Times};
        });
    Rml::Vector2i size;
    const Rml::TextureHandle letters = recorder.LoadTexture(size, "mc-font:white:whole2:ink");

    // Two letters on a line and one on the next, as MCRmlGameFonts makes a glyph's rectangle: from its top left, clockwise.
    std::vector<Rml::Vertex> corners;
    std::vector<int> indices;

    for (const Rml::Vector2f at :
         {Rml::Vector2f(0.0f, 0.0f), Rml::Vector2f(LetterWidth, 0.0f), Rml::Vector2f(LetterWidth, LineStep)})
    {
        const int first = static_cast<int>(corners.size());

        for (const Rml::Vector2f corner : {Rml::Vector2f(0.0f, 0.0f), Rml::Vector2f(LetterWidth, 0.0f),
                                           Rml::Vector2f(LetterWidth, LetterHeight), Rml::Vector2f(0.0f, LetterHeight)})
        {
            corners.push_back({at + corner, {}, {}});
        }

        indices.insert(indices.end(), {first, first + 1, first + 2, first, first + 2, first + 3});
    }

    const Rml::CompiledGeometryHandle line = recorder.CompileGeometry(corners, indices);
    const Rml::Matrix4f stage = Rml::Matrix4f::Scale(Scale, Scale, 1.0f);

    for (const Rml::Vector2f place :
         {Rml::Vector2f(10.0f, 20.0f), Rml::Vector2f(11.0f, 21.0f), Rml::Vector2f(7.0f, 3.0f)})
    {
        MCTest::Scope scope(std::format("at {}, {}", place.x, place.y));
        recorder.Begin(1920, 1080);
        recorder.SetTransform(&stage);
        recorder.RenderGeometry(line, place, letters);
        const std::shared_ptr<const MCUiDraws> drawn = recorder.Finish();
        REQUIRE_EQ(drawn->Draws.size(), size_t{1});
        const std::vector<MCUiVertex>& vertices = drawn->Draws.front().Geometry->Vertices;
        REQUIRE_EQ(vertices.size(), corners.size());

        for (size_t at = 0; at < vertices.size(); ++at)
        {
            // Each line's first corner: the pixel nearest its place, the space left over its height shared.
            const size_t first = at < Corners * 2 ? 0 : Corners * 2;
            const float left = std::round((corners[first].position.x + place.x) * Scale);
            const float spare = LetterHeight * (Scale - static_cast<float>(Times)) / 2.0f;
            const float top = std::round((corners[first].position.y + place.y) * Scale + spare);
            CHECK_EQ(vertices[at].X, left + (corners[at].position.x - corners[first].position.x) * Times);
            CHECK_EQ(vertices[at].Y, top + (corners[at].position.y - corners[first].position.y) * Times);
        }
    }
}

/// <summary>
/// A line the game's formatter wrote in two colours stays one line where the letters are drawn smaller than their place:
/// the second colour starts where the first's letters end, a centred line is centred as drawn, and a column or another
/// line keeps its own place. At their place's size every run is where the formatter put it.
/// </summary>
TEST_CASE_ISOLATED("menus: a line of two colours stays together, and a centred one centred, in smaller letters")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    using MCLettering = MCRmlGameFonts::MCLettering;
    REQUIRE(MCTestGame::StartLogistics());
    constexpr float Share = 2.0f / 2.25f;
    constexpr int CentredAt = 100;
    const std::string name = "Commander: ";
    const std::string heading = "LIBERATE WORK CAMPS";
    const int nameWidth = RedFont->Width(name);
    const int headingWidth = WhiteFont->Width(heading);
    const std::array<MCSmuti::MCRun, 4> runs = {{
        {.X = 0, .Y = 0, .Font = RedFont, .Text = name},
        {.X = nameWidth, .Y = 0, .Font = WhiteFont, .Text = "hello there"},
        {.X = nameWidth, .Y = 10, .Font = WhiteFont, .Text = "a column"},
        {.X = CentredAt, .Y = 20, .Font = WhiteFont, .Text = heading, .Centred = true},
    }};
    const auto lefts = [&runs]
    {
        MCClassicParts::MCRunPlaces places;
        std::array<int, 4> left{};
        std::ranges::transform(runs, left.begin(), [&places](const MCSmuti::MCRun& run) { return places.LeftOf(run); });
        return left;
    };

    MCRmlGameFonts::Refresh({.Way = MCLettering::MCWay::Whole, .Times = 2, .Share = Share});
    const int shownName = MCRmlGameFonts::WidthShown(nameWidth);
    const int shownHeading = MCRmlGameFonts::WidthShown(headingWidth);
    CHECK(shownName < nameWidth);
    CHECK((lefts() == std::array<int, 4>{0, shownName, nameWidth, CentredAt + (headingWidth - shownHeading) / 2}));

    // Spaces before a word are as wide as WidthShown counts them (the chat's caret stands by it), though they draw nothing.
    const std::string spaces = "     ";
    const int spacesWidth = WhiteFont->Width(spaces);
    REQUIRE(spacesWidth > 0);
    Rml::RenderManager& render = MCRmlFlow::Menus().Menus().Context().GetRenderManager();
    Rml::FontEngineInterface& engine = *Rml::GetFontEngineInterface();
    const Rml::FontFaceHandle face =
        engine.GetFontFaceHandle(MCRmlGameFonts::FamilyOf(*WhiteFont), Rml::Style::FontStyle::Normal,
                                 Rml::Style::FontWeight::Normal, WhiteFont->Height());
    const Rml::String language;
    const Rml::TextShapingContext shaping{language};
    const auto firstLeft = [&]
    {
        Rml::TexturedMeshList meshes;
        engine.GenerateString(render, face, 0, spaces + "word", {}, {}, 1.0f, shaping, meshes);
        return meshes.empty() ? -1.0f : meshes.front().mesh.vertices.front().position.x;
    };

    MCRmlGameFonts::Refresh({.Way = MCLettering::MCWay::Whole, .Times = 2, .Share = Share});
    CHECK(std::abs(firstLeft() - static_cast<float>(spacesWidth) * Share) < 0.01f);

    MCRmlGameFonts::Refresh({});
    CHECK((lefts() == std::array<int, 4>{0, nameWidth, nameWidth, CentredAt}));
    CHECK_EQ(firstLeft(), static_cast<float>(spacesWidth));
}

/// <summary>
/// Port-only (the user's, 29 Dec: SEAT 1's "pretty low res"): the menus' own face on CLASSIC's stage takes as much room as
/// at its size there, and its letters are made at the size the window shows them: as many of their picture's pixels to a
/// stage's as the window has. A window of another size makes the words again.
/// </summary>
TEST_CASE_ISOLATED("menus: Saira on CLASSIC's stage is laid out in the stage's pixels and drawn in the window's")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    REQUIRE(MCTestGame::StartLogistics());
    constexpr std::array Scales = {1.0f, 2.25f, 4.708f};
    constexpr int Size = 14;
    constexpr float Rounding = 0.05f;
    const Rml::String word = "SEAT 1";
    Rml::RenderManager& render = MCRmlFlow::Menus().Menus().Context().GetRenderManager();
    Rml::FontEngineInterface& engine = *Rml::GetFontEngineInterface();
    const auto faceOf = [&engine](const Rml::String& family)
    { return engine.GetFontFaceHandle(family, Rml::Style::FontStyle::Normal, Rml::Style::FontWeight::Bold, Size); };
    // (As RmlUi names a family from a style sheet: in small letters.)
    const Rml::FontFaceHandle plain = faceOf("saira");
    const Rml::FontFaceHandle staged = faceOf(std::format("saira{}", MCRmlGameFonts::StageSuffix));
    REQUIRE(plain != 0 && staged != 0 && staged != plain);
    CHECK_EQ(faceOf(std::format("saira{}", MCRmlGameFonts::StageSuffix)), staged);
    CHECK_EQ(faceOf(std::format("no such face{}", MCRmlGameFonts::StageSuffix)), Rml::FontFaceHandle{0});
    CHECK_EQ(engine.GetFontMetrics(staged).ascent, engine.GetFontMetrics(plain).ascent);
    const Rml::String language;
    const Rml::TextShapingContext shaping{language};
    const int width = engine.GetStringWidth(plain, word, shaping);
    int version = 0;

    for (const float scale : Scales)
    {
        const MCTest::Scope scope(std::format("{} of the window's pixels to a stage's", scale));
        MCRmlGameFonts::SetStageScale(scale);
        const int made = engine.GetVersion(staged);
        CHECK(made != version);
        CHECK_EQ(engine.GetVersion(staged), made);
        version = made;
        CHECK(std::abs(engine.GetStringWidth(staged, word, shaping) - width) <= 1);

        Rml::TexturedMeshList meshes;
        CHECK(std::abs(engine.GenerateString(render, staged, 0, word, {10.0f, 20.0f}, {}, 1.0f, shaping, meshes) -
                       width) <= 1);
        REQUIRE(!meshes.empty() && meshes.front().mesh.vertices.size() >= 4);
        const Rml::Vertex& first = meshes.front().mesh.vertices[0];
        const Rml::Vertex& across = meshes.front().mesh.vertices[2];
        const Rml::Vector2f shown = across.position - first.position;
        const Rml::Vector2f read = across.tex_coord - first.tex_coord;
        const Rml::Vector2f picture(meshes.front().texture.GetDimensions());
        CHECK(first.position.x >= 9.0f && first.position.x < 13.0f);
        CHECK(std::abs(read.x * picture.x / shown.x / scale - 1.0f) <= Rounding);
        CHECK(std::abs(read.y * picture.y / shown.y / scale - 1.0f) <= Rounding);

        // A text's second line goes into the same meshes, and leaves the first where it was.
        const std::vector<Rml::Vertex> line = meshes.front().mesh.vertices;
        engine.GenerateString(render, staged, 0, word, {10.0f, 60.0f}, {}, 1.0f, shaping, meshes);
        const std::vector<Rml::Vertex>& lines = meshes.front().mesh.vertices;
        REQUIRE_EQ(lines.size(), line.size() * 2);

        for (size_t i = 0; i < line.size(); ++i)
        {
            const Rml::Vector2f below = lines[line.size() + i].position - lines[i].position;
            CHECK(lines[i].position == line[i].position);
            CHECK(std::abs(below.x) <= Rounding);
            CHECK(std::abs(below.y - 40.0f) <= Rounding);
        }

        // The letters' spacing is the stage's pixels too.
        const Rml::TextShapingContext spaced{language, Rml::Style::Direction::Auto, Rml::Style::FontKerning::Auto,
                                             3.0f};
        CHECK(std::abs(engine.GetStringWidth(staged, word, spaced) - engine.GetStringWidth(plain, word, spaced)) <= 1);
    }

    MCRmlGameFonts::SetStageScale(1.0f);
}

/// <summary>
/// The labels painted into a picture (MCRmlRecorder::MCLabels) are written over it as CLASSIC writes its words: what's
/// under one laid where the picture has it, its letters whole on the window's pixels, by its right end where its value
/// follows; only on the stage, in lettering of its own. An enlarged picture's are as large as its own pixels.
/// </summary>
TEST_CASE_ISOLATED("menus: a picture's labels are written over it in whole letters, on the stage alone")
{
    using MCLettering = MCRmlGameFonts::MCLettering;
    using MCWay = MCLettering::MCWay;
    constexpr float Scale = 2.25f;
    constexpr int32_t Times = 2;
    constexpr int32_t Side = 100;
    constexpr size_t Corners = 4;
    constexpr SDL_Rect Left{10, 20, 30, 7};
    constexpr SDL_Rect Right{11, 40, 30, 7};
    const auto clear = [](int32_t side)
    {
        const auto bytes = static_cast<size_t>(side) * static_cast<size_t>(side) * 4;
        return MCRmlRecorder::MakeTexture(side, side, std::vector<uint8_t>(bytes), true);
    };

    const auto labels = std::make_shared<const MCRmlRecorder::MCLabels>(MCRmlRecorder::MCLabels{
        .Ground = clear(400),
        .Scale = 4,
        .Letters = clear(Side),
        .Labels = {{.Box = Left, .Under = {7, 17, 36, 13}, .GroundAt = {1, 1}, .LettersAt = {1, 1}},
                   {.Box = Right, .Under = {8, 37, 36, 13}, .GroundAt = {1, 60}, .LettersAt = {1, 9}, .Right = true}}});
    MCRmlRecorder recorder(
        [&](std::string_view) -> std::expected<MCRmlRecorder::MCLoaded, std::string>
        { return MCRmlRecorder::MCLoaded{.Texture = clear(Side), .Width = Side, .Height = Side, .Labels = labels}; });
    Rml::Vector2i size;
    const Rml::TextureHandle picture = recorder.LoadTexture(size, "art:logart/lspbim00");
    const auto rectangle = [&recorder](float side)
    {
        const std::vector<Rml::Vertex> corners = {{{0.0f, 0.0f}, {}, {0.0f, 0.0f}},
                                                  {{side, 0.0f}, {}, {1.0f, 0.0f}},
                                                  {{side, side}, {}, {1.0f, 1.0f}},
                                                  {{0.0f, side}, {}, {0.0f, 1.0f}}};
        const std::vector<int> indices = {0, 1, 2, 0, 2, 3};
        return recorder.CompileGeometry(corners, indices);
    };

    const Rml::CompiledGeometryHandle whole = rectangle(static_cast<float>(Side));
    const Rml::CompiledGeometryHandle stretched = rectangle(static_cast<float>(Side) * 1.5f);
    const Rml::Matrix4f stage = Rml::Matrix4f::Scale(Scale, Scale, 1.0f);
    const Rml::Vector2f place(5.0f, 3.0f);
    const auto draws = [&](Rml::CompiledGeometryHandle geometry, bool onStage)
    {
        recorder.Begin(1920, 1080);
        recorder.SetTransform(onStage ? &stage : nullptr);
        recorder.RenderGeometry(geometry, place, picture);
        return recorder.Finish()->Draws;
    };

    MCRmlGameFonts::Refresh({.Way = MCWay::Whole, .Times = Times, .Share = Times / Scale});
    CHECK_EQ(draws(whole, false).size(), size_t{1});
    // Enlarged (1.5 x 2.25): each of its pixels 3.375 of the window's, not whole ones; less than three, as painted.
    const std::vector<MCUiDraw> larger = draws(stretched, true);
    REQUIRE_EQ(larger.size(), size_t{3});
    CHECK_EQ(larger[2].Texture->Width, Side * 3);
    CHECK_EQ(larger[1].Geometry->Vertices[0].X, (7.0f * 1.5f + place.x) * Scale);
    const Rml::Matrix4f smaller = Rml::Matrix4f::Scale(1.5f, 1.5f, 1.0f);
    recorder.Begin(1280, 720);
    recorder.SetTransform(&smaller);
    recorder.RenderGeometry(stretched, place, picture);
    CHECK_EQ(recorder.Finish()->Draws.size(), size_t{1});
    const std::vector<MCUiDraw> drawn = draws(whole, true);
    REQUIRE_EQ(drawn.size(), size_t{3});
    CHECK(drawn[1].Texture == labels->Ground);
    CHECK(drawn[2].Texture == labels->Letters);
    // Nothing changed: the same geometry again, so a frame that shows the same is known to.
    CHECK(MCUiSameDraw(drawn[2], draws(whole, true)[2]));

    const std::vector<MCUiVertex>& under = drawn[1].Geometry->Vertices;
    const std::vector<MCUiVertex>& letters = drawn[2].Geometry->Vertices;
    REQUIRE_EQ(under.size(), Corners * 2);
    REQUIRE_EQ(letters.size(), Corners * 2);
    CHECK_EQ(under[0].X, (7.0f + place.x) * Scale);
    CHECK_EQ(under[0].Y, (17.0f + place.y) * Scale);

    for (size_t label = 0; label < 2; ++label)
    {
        const MCUiVertex& start = letters[label * Corners];
        const MCUiVertex& end = letters[label * Corners + 2];
        const SDL_Rect& box = label == 0 ? Left : Right;
        CHECK_EQ(end.X - start.X, static_cast<float>(box.w * Times));
        CHECK_EQ(end.Y - start.Y, static_cast<float>(box.h * Times));
        CHECK_EQ(start.X, std::round(start.X));
        CHECK_EQ(start.Y, std::round(start.Y));
    }

    CHECK_EQ(letters[0].X, std::round((static_cast<float>(Left.x) + place.x) * Scale));
    CHECK_EQ(letters[Corners + 2].X, std::round((static_cast<float>(Right.x + Right.w) + place.x) * Scale));

    // A slice of the picture that shows none of its labels draws none of them.
    const auto cut = [&](int left)
    {
        recorder.Begin(1920, 1080);
        recorder.SetTransform(&stage);
        recorder.EnableScissorRegion(true);
        recorder.SetScissorRegion(Rml::Rectanglei::FromPositionSize({left, 0}, {20, 1080}));
        recorder.RenderGeometry(whole, place, picture);
        recorder.EnableScissorRegion(false);
        return recorder.Finish()->Draws.size();
    };

    CHECK_EQ(cut(static_cast<int>(Scale * static_cast<float>(Left.x + Left.w / 2))), size_t{3});
    CHECK_EQ(cut(static_cast<int>(Scale * static_cast<float>(Side - Left.x))), size_t{1});

    // A view of 900 lines, its words strokes: the labels as they're painted.
    constexpr float StrokesScale = 1.875f;
    const Rml::Matrix4f strokes = Rml::Matrix4f::Scale(StrokesScale, StrokesScale, 1.0f);
    MCRmlGameFonts::Refresh({.Way = MCWay::Strokes});
    recorder.Begin(1600, 900);
    recorder.SetTransform(&strokes);
    recorder.RenderGeometry(whole, place, picture);
    CHECK_EQ(recorder.Finish()->Draws.size(), size_t{1});
    MCRmlGameFonts::Refresh({});
}
