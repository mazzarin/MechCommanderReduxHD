#include "stdafx.h"
#include "MCTest.h"
#include "MCTestShapes.h"
#include "fixtures/MCRegisteredData.h"
#include "fakes/MCMemoryFileSource.h"
#include "ai/MCMoveGeometry.h"
#include "gui/MCGuiAnimation.h"
#include "gui/MCGuiFont.h"
#include "gui/MCGuiPort.h"
#include "gui/MCGuiSystem.h"
#include "main/MCGamePaths.h"
#include "main/MCGameContext.h"
#include "platform/MCRenderer.h"

// The GUI's memory once the GUI heap is gone: port bitmaps, animation shapes and font data.

namespace
{
    /// <summary>A VFX shape file with no shapes: the "1.10" version and a shape count of 0.</summary>
    std::vector<uint8_t> EmptyShapeFile()
    {
        return {'1', '.', '1', '0', 0, 0, 0, 0};
    }

    /// <summary>
    /// An 8-bit TGA of <paramref name="width"/> x <paramref name="height"/> pixels, all <paramref name="value"/>: the
    /// 18-byte header (the width at +0x0c, the height at +0x0e) and a 256-entry palette, then the pixels at +0x312.
    /// </summary>
    std::vector<uint8_t> FlatTga(int16_t width, int16_t height, uint8_t value)
    {
        constexpr size_t PixelsAt = 0x312;
        constexpr size_t WidthAt = 0x0c;
        constexpr size_t HeightAt = 0x0e;
        std::vector<uint8_t> bytes(PixelsAt + static_cast<size_t>(width) * static_cast<size_t>(height), value);
        std::fill_n(bytes.begin(), PixelsAt, uint8_t{0});
        std::memcpy(bytes.data() + WidthAt, &width, sizeof(width));
        std::memcpy(bytes.data() + HeightAt, &height, sizeof(height));
        return bytes;
    }

    /// <summary>Sets <c>CurPlanet</c> to <paramref name="planet"/> for its lifetime.</summary>
    struct PlanetScope
    {
        explicit PlanetScope(int32_t planet) : _Saved(CurPlanet) { CurPlanet = planet; }
        ~PlanetScope() { CurPlanet = _Saved; }
        PlanetScope(const PlanetScope&) = delete;
        PlanetScope& operator=(const PlanetScope&) = delete;

        int32_t _Saved;
    };

    /// <summary>The pixels of a port loaded from <paramref name="fileName"/> on planet <paramref name="planet"/>.</summary>
    std::vector<uint8_t> LoadedPixels(std::string_view fileName, int32_t planet)
    {
        const PlanetScope scope(planet);
        MCGuiPort port;
        REQUIRE_EQ(port.Init(fileName), 0);
        const std::span<uint8_t> pixels = port.Pixels();
        return {pixels.begin(), pixels.end()};
    }
}

TEST_CASE("gui: a port's bitmap starts zeroed, and pixels it shares outlive it")
{
    auto port = std::make_unique<MCGuiPort>();
    REQUIRE_EQ(port->Init(8, 4), 0);
    const std::span<uint8_t> pixels = port->Pixels();
    REQUIRE_EQ(pixels.size(), 32u);
    CHECK(std::ranges::all_of(pixels, [](uint8_t value) { return value == 0; }));
    CHECK_EQ(port->Frame().X1, 7);
    CHECK_EQ(port->Frame().Y1, 3);

    // Pixels another holder shares (the fog port shares the fog flags, the screen port the screen) stay with that
    // holder when the port goes.
    const auto foreign = std::make_shared<uint8_t[]>(32);
    std::fill_n(foreign.get(), 32, uint8_t{0x5a});
    MCRenderer::DestroyTexture(port->Bitmap());
    port->Bitmap().Pixels = foreign;
    CHECK_EQ(foreign.use_count(), 2);
    const std::weak_ptr<MCWindow> bitmap = port->SharedBitmap();
    port.reset();
    CHECK(bitmap.expired());
    CHECK_EQ(foreign.use_count(), 1);
    CHECK_EQ(foreign[0], 0x5a);
}

TEST_CASE("gui: a resized port gets a fresh zeroed bitmap")
{
    MCGuiPort port;
    REQUIRE_EQ(port.Init(4, 4), 0);
    std::ranges::fill(port.Pixels(), uint8_t{0x11});
    REQUIRE_EQ(port.Resize(6, 5), 0);
    const std::span<uint8_t> pixels = port.Pixels();
    REQUIRE_EQ(pixels.size(), 30u);
    CHECK(std::ranges::all_of(pixels, [](uint8_t value) { return value == 0; }));
    CHECK_EQ(port.Bitmap().XMax, 5);
    CHECK_EQ(port.Bitmap().YMax, 4);
}

TEST_CASE("gui: an animation's shapes are registered while loaded and freed with it")
{
    MCTestContextScope scope;
    MCMemoryFileSource& files = scope.Context().SetFiles(std::make_unique<MCMemoryFileSource>());
    files.AddFile(std::string(ArtPath) + "memanim.shp", EmptyShapeFile());

    MCAddressKey firstShapes;
    {
        MCGuiAnimation animation;
        REQUIRE_EQ(animation.Load("memanim.shp"), 0);
        firstShapes = MCAddressKey::OfData(animation.ShapeTable());
        REQUIRE(firstShapes);
        CHECK(MCIsRegistered(firstShapes));
        CHECK_EQ(animation.NumberOfFrames(), 0);

        animation.Unload();
        CHECK(animation.ShapeTable().empty());
        CHECK(!MCIsRegistered(firstShapes));

        // Deleted while loaded (the original left the shapes to the GUI heap): the destructor lets them go.
        REQUIRE_EQ(animation.Load("memanim.shp"), 0);
        firstShapes = MCAddressKey::OfData(animation.ShapeTable());
        CHECK(MCIsRegistered(firstShapes));
    }

    CHECK(!MCIsRegistered(firstShapes));
}

TEST_CASE("gui: a font's data is registered while loaded and freed with it")
{
    MCTestContextScope scope;
    MCMemoryFileSource& files = scope.Context().SetFiles(std::make_unique<MCMemoryFileSource>());
    // A font of one character one pixel high (count at +4, height at +8, the glyph table at +0x10, the glyph of width 1
    // at +0x14); the rest is filler.
    std::vector<uint8_t> fontBytes(64, 0x22);
    const auto put = [&fontBytes](size_t offset, uint32_t value) { std::memcpy(fontBytes.data() + offset, &value, 4); };
    put(4, 1);
    put(8, 1);
    put(0x10, 0x14);
    put(0x14, 1);
    files.AddFile(std::string(FontPath) + "memfont.fnt", fontBytes);

    MCAddressKey data;
    {
        MCGuiFont font;
        REQUIRE_EQ(font.Load("memfont.fnt"), 0);
        data = MCAddressKey::OfData(font.FontData.Bytes());
        REQUIRE(data);
        CHECK_EQ(font.FontData.Bytes()[63], 0x22);
        CHECK(MCIsRegistered(data));

        font.Unload();
        CHECK(font.FontData.Empty());
        CHECK(!MCIsRegistered(data));

        REQUIRE_EQ(font.Load("memfont.fnt"), 0);
        data = MCAddressKey::OfData(font.FontData.Bytes());
    }

    CHECK(!MCIsRegistered(data));
}

namespace
{
    /// <summary>The lines SDL_Log writes while one lives, passed on to the log it had.</summary>
    class LogLines
    {
    public:
        LogLines()
        {
            SDL_GetLogOutputFunction(&_Before, &_BeforeData);
            SDL_SetLogOutputFunction(&LogLines::Write, this);
        }

        ~LogLines() { SDL_SetLogOutputFunction(_Before, _BeforeData); }

        LogLines(const LogLines&) = delete;
        LogLines& operator=(const LogLines&) = delete;

        /// <summary>The lines written that hold <paramref name="text"/>.</summary>
        std::vector<std::string> Holding(std::string_view text) const
        {
            const std::scoped_lock lock(_Mutex);
            std::vector<std::string> found;
            std::ranges::copy_if(_Lines, std::back_inserter(found),
                                 [text](const std::string& line) { return line.contains(text); });
            return found;
        }

    private:
        // SDL's log calls back with its own pointer (a C API's).
        static void SDLCALL Write(void* self, int category, SDL_LogPriority priority, const char* message)
        {
            LogLines& log = *static_cast<LogLines*>(self);
            {
                const std::scoped_lock lock(log._Mutex);
                log._Lines.emplace_back(message);
            }

            if (log._Before != nullptr)
            {
                log._Before(log._BeforeData, category, priority, message);
            }
        }

        SDL_LogOutputFunction _Before = nullptr;
        void* _BeforeData = nullptr;
        mutable std::mutex _Mutex;
        std::vector<std::string> _Lines;
    };

    /// <summary>A port's pixels, copied.</summary>
    std::vector<uint8_t> PortPixels(const MCGuiPort& port)
    {
        const std::span<const uint8_t> pixels = port.Pixels();
        return {pixels.begin(), pixels.end()};
    }

    /// <summary>The picture files' header and colour map: the 18-byte header, 256 colours of 3 bytes.</summary>
    constexpr size_t TgaHeaderBytes = 0x12;
    constexpr size_t TgaPixelsAt = 0x312;
}

/// <summary>
/// OB-278 (fixed): a picture whose file ends before its pixels do (Darkest Hours' X-Ray 01/01 tactical map) draws the
/// rows the file holds and leaves the rest blank, even on a bitmap it keeps, reading nothing past the file; one line in
/// the log names the file and its sizes. A file ending in its colour map draws nothing, its missing colours black. The
/// original copied the whole picture and colour map from past the file's end.
/// </summary>
TEST_CASE("gui: a picture whose file is cut short draws the rows it holds, the rest blank, and says so (OB-278)")
{
    constexpr int16_t Width = 4;
    constexpr int16_t Height = 3;
    constexpr uint8_t Marked = 0x5a;
    MCTestContextScope scope;
    MCMemoryFileSource& files = scope.Context().SetFiles(std::make_unique<MCMemoryFileSource>());
    // The first row and half the second: the file ends mid-row.
    const std::vector<uint8_t> held = {1, 2, 3, 4, 5, 6};
    const std::vector<uint8_t> rowsFile = MCTestShapes::PictureTga(Width, Height, held);
    const std::string rowsPath = std::string(ArtPath) + "shortrows.tga";
    files.AddFile(rowsPath, rowsFile);
    // Two colours of the map (blue, green, red), then the end.
    std::vector<uint8_t> colorsFile = MCTestShapes::PictureTga(Width, Height, {});
    colorsFile.resize(TgaHeaderBytes);
    colorsFile.insert(colorsFile.end(), {0x10, 0x20, 0x40, 0x11, 0x22, 0x44});
    const std::string colorsPath = std::string(ArtPath) + "shortcolors.tga";
    files.AddFile(colorsPath, colorsFile);

    // The port at the picture's size already, its pixels marked: the picture's Init keeps that bitmap.
    MCGuiPort port;
    REQUIRE_EQ(port.Init(Width, Height), 0);
    std::ranges::fill(port.Pixels(), Marked);
    const LogLines log;
    REQUIRE_EQ(port.Init("shortrows.tga"), 0);
    CHECK_EQ(port.Bitmap().XMax, Width - 1);
    CHECK_EQ(port.Bitmap().YMax, Height - 1);
    // The first row; the half row and the last blank.
    const std::vector<uint8_t> drawn = {1, 2, 3, 4, 0, 0, 0, 0, 0, 0, 0, 0};
    CHECK(PortPixels(port) == drawn);
    const std::vector<std::string> rowsLines = log.Holding("shortrows.tga");
    REQUIRE_EQ(rowsLines.size(), 1u);
    CHECK_EQ(rowsLines[0], std::format("'{}' is cut short: {} bytes of its 4 by 3 picture's {}; 1 of its 3 rows drawn, "
                                       "the rest blank",
                                       rowsPath, rowsFile.size(), TgaPixelsAt + static_cast<size_t>(Width * Height)));

    MCGuiPort colorsPort;
    MCTgaColors colors{};
    REQUIRE_EQ(colorsPort.Init("shortcolors.tga", colors), 0);
    CHECK(std::ranges::all_of(colorsPort.Pixels(), [](uint8_t pixel) { return pixel == 0; }));
    CHECK_EQ(colors[0].r, 0x40);
    CHECK_EQ(colors[0].g, 0x20);
    CHECK_EQ(colors[0].b, 0x10);
    CHECK_EQ(colors[1].r, 0x44);
    CHECK(std::ranges::all_of(std::span(colors).subspan(2), [](const SDL_Color& color)
                              { return color.r == 0 && color.g == 0 && color.b == 0 && color.a == 0xff; }));
    CHECK_EQ(log.Holding("shortcolors.tga").size(), 1u);

    // The feature screen's palette and the logistics screens' (MCGuiSystem::ActivatePaletteFromTga): 6 bits a part.
    const MCTgaPalette palette = ReadTgaPalette(colorsFile);
    CHECK(std::ranges::equal(std::span(palette).first(6), std::array<uint8_t, 6>{0x10, 0x08, 0x04, 0x11, 0x08, 0x04}));
    CHECK(std::ranges::all_of(std::span(palette).subspan(6), [](uint8_t part) { return part == 0; }));
}

namespace
{
    /// <summary>A frame at 240 Hz on Apple silicon's 24 MHz counter, in counts.</summary>
    constexpr int64_t FrameAt240Hz = 100000;
    /// <summary>A counter reading just below a carry into its high 32 bits.</summary>
    constexpr int64_t BelowCarry = (int64_t{1} << 32) - FrameAt240Hz / 2;
}

/// <summary>
/// OB-062 (fixed): a frame across a carry into the counter's high 32 bits is as long as any other. The original counted
/// 2^32 too many there (179 s on a 24 MHz counter), so that frame was clamped to a quarter second and the world jumped.
/// </summary>
TEST_CASE("frame length: a frame across the counter's carry into its high half counts what passed")
{
    CHECK_EQ(MCFrameCounts(BelowCarry, BelowCarry + FrameAt240Hz), static_cast<double>(FrameAt240Hz));
    CHECK_EQ(MCFrameCounts(BelowCarry - FrameAt240Hz, BelowCarry), static_cast<double>(FrameAt240Hz));
    // Two carries on, as after a long wait.
    CHECK_EQ(MCFrameCounts(BelowCarry, BelowCarry + (int64_t{2} << 32)), static_cast<double>(int64_t{2} << 32));
    // None passed: the original's 1e-4 counts, never a division by zero.
    CHECK(MCFrameCounts(BelowCarry, BelowCarry) > 0.0);
}

TEST_CASE("gui: on the expansion's planet a port loads a picture's x_ copy, as the original does")
{
    MCTestContextScope scope;
    MCMemoryFileSource& files = scope.Context().SetFiles(std::make_unique<MCMemoryFileSource>());
    const std::string art(ArtPath);
    files.AddFile(art + "hudpart.tga", FlatTga(3, 2, 0x11));
    files.AddFile(art + "x_hudpart.tga", FlatTga(3, 2, 0x22));
    files.AddFile(art + "plain.tga", FlatTga(2, 2, 0x33));

    // Planet 1 takes the x_ copy (MCX.EXE's aPort::init formats "%sx_%s"), planet 0 the picture itself.
    CHECK_EQ(LoadedPixels("hudpart.tga", 1), std::vector<uint8_t>(6, 0x22));
    CHECK_EQ(LoadedPixels("hudpart.tga", 0), std::vector<uint8_t>(6, 0x11));
    // A picture without an x_ copy is itself on either planet.
    CHECK_EQ(LoadedPixels("plain.tga", 1), std::vector<uint8_t>(4, 0x33));
}
