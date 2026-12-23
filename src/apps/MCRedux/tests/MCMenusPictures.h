#pragma once

#include "MCTest.h"
#include "platform/MCDisplay.h"
#include "platform/MCFileSystem.h"
#include "platform/MCUiSdl.h"
#include "platform/MCUiSoftware.h"
#include "sprite/MCHdArt.h"
#include "ui/MCRmlChecks.h"
#include "ui/MCRmlMenus.h"

#include <RmlUi/Core/Context.h>

// Port-only (SPEC-menus.md's "Testing"): what the remade screens' tests share: the windows they're drawn and checked
// at, a picture's hash (an SDL surface's or the game window's), where --shots saves one, the game's window set to a
// size, and the frames' check (a screen drawn on the software path at the frames' windows, and laid out and read at the
// players').

namespace MCMenusPictures
{
    struct MCWindowSize
    {
        int32_t Width;
        int32_t Height;
    };

    /// <summary>
    /// The windows the players' reports name (90 days to 19 Nov, HISTORY.md: 16:9, 16:10, 21:9 and 4:3, from 640x480
    /// to 3840x2410).
    /// </summary>
    inline constexpr std::array<MCWindowSize, 16> PlayersWindows = {{
        {640, 480},
        {1280, 960},
        {1366, 768},
        {1440, 900},
        {1600, 900},
        {1920, 1080},
        {1920, 1200},
        {2560, 1440},
        {2560, 1920},
        {3440, 1440},
        {3456, 2168},
        {3600, 2024},
        {3600, 2260},
        {3840, 1600},
        {3840, 2160},
        {3840, 2410},
    }};

    /// <summary>A remade screen's recorded frames' windows (SPEC-menus.md, "Testing"): 4:3, 16:9 and 5:4.</summary>
    inline constexpr std::array<MCWindowSize, 3> FrameWindows = {{{640, 480}, {1280, 720}, {1280, 1024}}};

    /// <summary>--smooth-font off: 1998's pixel letters over the HD art; else the smooth ones a release has.</summary>
    inline void SetSmoothFontFromOption()
    {
        GSmoothFont = MCTest::Option("smooth-font") == std::optional<std::string_view>("off") ? 0 : 1;
    }

    inline constexpr uint32_t FnvBasis = 0x811c9dc5;
    inline constexpr uint32_t FnvPrime = 0x01000193;

    /// <summary>The FNV-1a hash of a picture's size and its RGBA pixels, row by row.</summary>
    inline uint32_t PictureHash(const SDL_Surface& picture)
    {
        constexpr size_t PixelBytes = 4;
        uint32_t hash = FnvBasis;
        hash = (hash ^ static_cast<uint32_t>(picture.w)) * FnvPrime;
        hash = (hash ^ static_cast<uint32_t>(picture.h)) * FnvPrime;

        for (int y = 0; y < picture.h; ++y)
        {
            const auto* row = static_cast<const uint8_t*>(picture.pixels) + static_cast<ptrdiff_t>(y) * picture.pitch;

            for (size_t i = 0; i < static_cast<size_t>(picture.w) * PixelBytes; ++i)
            {
                hash = (hash ^ row[i]) * FnvPrime;
            }
        }

        return hash;
    }

    /// <summary>The FNV-1a hash of a window's picture as the display reads it.</summary>
    inline uint32_t PictureHash(const MCDisplay::MCShownScreen& picture)
    {
        uint32_t hash = FnvBasis;
        hash = (hash ^ static_cast<uint32_t>(picture.Width)) * FnvPrime;
        hash = (hash ^ static_cast<uint32_t>(picture.Height)) * FnvPrime;

        for (const SDL_Color& pixel : picture.Pixels)
        {
            for (const uint8_t channel : {pixel.r, pixel.g, pixel.b, pixel.a})
            {
                hash = (hash ^ channel) * FnvPrime;
            }
        }

        return hash;
    }

    /// <summary>The window made <paramref name="width"/> x <paramref name="height"/> pixels (in points on a dense screen).</summary>
    inline bool SetWindowPixels(MCDisplay& display, int width, int height)
    {
        SDL_Window& window = display.Window();
        const float density = std::max(SDL_GetWindowPixelDensity(&window), 1.0f);
        SDL_SetWindowSize(&window, static_cast<int>(std::lround(static_cast<float>(width) / density)),
                          static_cast<int>(std::lround(static_cast<float>(height) / density)));
        SDL_SyncWindow(&window);
        int pixelWidth = 0;
        int pixelHeight = 0;
        SDL_GetWindowSizeInPixels(&window, &pixelWidth, &pixelHeight);
        return pixelWidth == width && pixelHeight == height;
    }

    /// <summary>Where --shots saves the picture <paramref name="name"/> (a .png); none without --shots.</summary>
    inline std::optional<std::filesystem::path> ShotPath(std::string_view name)
    {
        const std::optional<std::string_view> shots = MCTest::Option("shots");

        if (!shots.has_value())
        {
            return std::nullopt;
        }

        std::filesystem::create_directories(std::filesystem::path(*shots));
        return std::filesystem::path(*shots) / std::format("{}.png", name);
    }

    /// <summary>Frames the menus take to lay out a new window and show it (the layout, then the drawn frame).</summary>
    inline constexpr int32_t MenusSettleFrames = 3;

    /// <summary>The game's menus (made by the first remade screen).</summary>
    inline MCRmlMenus& GameMenus()
    {
        const MCOptionalRef<MCRmlMenus> menus = MCRmlMenus::Running();
        REQUIRE(menus.has_value());
        return menus->get();
    }

    /// <summary>The menus laid out for <paramref name="window"/>, between the game's frames: their last frame's draws.</summary>
    inline std::shared_ptr<const MCUiDraws> MenusAt(MCWindowSize window)
    {
        MCRmlMenus& menus = GameMenus();
        menus.SetWindow(window.Width, window.Height);
        std::shared_ptr<const MCUiDraws> draws;

        for (int32_t frame = 0; frame < MenusSettleFrames; ++frame)
        {
            draws = menus.Frame();
        }

        return draws;
    }

    /// <summary>
    /// What the menus show now drawn on the software path at <paramref name="window"/> (the game's next frame takes
    /// them back to its window): the picture's hash, saved by --shots as <paramref name="name"/>.
    /// </summary>
    inline uint32_t MenusDrawnAt(MCWindowSize window, std::string_view name)
    {
        const std::shared_ptr<const MCUiDraws> draws = MenusAt(window);
        REQUIRE(draws != nullptr);
        MCUiSoftware software;

        if (const auto drawn = software.Draw(*draws); !drawn)
        {
            FAIL_CHECK(std::format("{} can't be drawn: {}", name, drawn.error()));
            return 0;
        }

        const SDL_Surface& picture = *software.Picture();

        // SDL's save takes the surface as changeable; it only reads it.
        if (const std::optional<std::filesystem::path> path = ShotPath(name);
            path.has_value() && !SDL_SavePNG(const_cast<SDL_Surface*>(&picture), MCFileSystem::ToUtf8(*path).c_str()))
        {
            FAIL_CHECK(std::format("{} can't be saved to {}: {}", name, path->string(), SDL_GetError()));
        }

        return PictureHash(picture);
    }

    /// <summary>
    /// What the menus show now at every window the players' reports name: what the layout and legibility checks find,
    /// each line headed by its window (nothing: none).
    /// </summary>
    inline std::string MenusProblems()
    {
        std::string problems;

        for (const MCWindowSize& window : PlayersWindows)
        {
            MenusAt(window);
            Rml::Context& context = GameMenus().Menus().Context();
            const std::string found =
                MCRmlChecks::BoxProblems(context) +
                MCRmlChecks::Illegible(context, MCRmlMenus::MenusUnit(window.Width, window.Height));

            if (!found.empty())
            {
                problems += std::format("{}x{}: {}\n", window.Width, window.Height, found);
            }
        }

        return problems;
    }

    /// <summary>
    /// What the menus show now as <paramref name="name"/>: its frames at 4:3, 16:9 and 5:4 (<paramref name="hashes"/>),
    /// and the layout and legibility checks at every players' window.
    /// </summary>
    inline void CheckMenusFrames(std::string_view name, const std::array<uint32_t, FrameWindows.size()>& hashes)
    {
        const MCTest::Scope scope{std::string(name)};

        for (size_t i = 0; i < FrameWindows.size(); ++i)
        {
            const MCWindowSize window = FrameWindows[i];
            const uint32_t hash =
                MenusDrawnAt(window, std::format("menus {} {}x{}", name, window.Width, window.Height));
            CHECK_EQ(std::format("{}x{}: {:#010x}", window.Width, window.Height, hash),
                     std::format("{}x{}: {:#010x}", window.Width, window.Height, hashes[i]));
        }

        CHECK_EQ(MenusProblems(), "");
    }

    /// <summary>
    /// The game window's picture as the display reads it now, as "WxH: 0x&lt;its hash&gt;"; saved by --shots as
    /// <c>&lt;name&gt;_WxH</c>.
    /// </summary>
    inline std::string WindowNow(MCDisplay& display, std::string_view name)
    {
        const auto window = display.ReadWindow();
        REQUIRE(window.has_value());

        if (const std::optional<std::filesystem::path> path =
                ShotPath(std::format("{}_{}x{}", name, window->Width, window->Height));
            path.has_value())
        {
            REQUIRE(display.SaveWindowScreenshot(*path).has_value());
        }

        return std::format("{}x{}: {:#010x}", window->Width, window->Height, PictureHash(*window));
    }

    /// <summary>
    /// The game window drawn as <paramref name="name"/> at each recorded frame's window (4:3, 16:9, 5:4), each picture's
    /// hash checked against <paramref name="hashes"/> (--shots saves them), <paramref name="settle"/> run after each
    /// change of size (the menus laid out again, a frame drawn); the window's size put back after.
    /// </summary>
    inline void CheckWindowFrames(MCDisplay& display, std::string_view name,
                                  const std::array<uint32_t, FrameWindows.size()>& hashes,
                                  const std::function<void()>& settle)
    {
        const MCTest::Scope scope{std::string(name)};
        int width = 0;
        int height = 0;
        REQUIRE(SDL_GetWindowSizeInPixels(&display.Window(), &width, &height));

        for (size_t i = 0; i < FrameWindows.size(); ++i)
        {
            const MCWindowSize window = FrameWindows[i];
            REQUIRE(SetWindowPixels(display, window.Width, window.Height));
            settle();
            CHECK_EQ(WindowNow(display, name), std::format("{}x{}: {:#010x}", window.Width, window.Height, hashes[i]));
        }

        REQUIRE(SetWindowPixels(display, width, height));
        settle();
    }

    /// <summary>An RGBA32 pixel's bytes.</summary>
    inline constexpr size_t ChipPixelBytes = 4;
    /// <summary>
    /// A byte off by four levels between the graphics chip's menus (MCUiSdl) and the CPU's is rounding: the chip blends
    /// in floats, SDL's software renderer in bytes, rounding down (letters' edges, on this Mac: 4 levels at most).
    /// </summary>
    inline constexpr int ChipRoundingLevels = 4;

    /// <summary>
    /// The pixels the chip's menus may have past rounding in a window: where its rule for a triangle's edge pixels differs
    /// from SDL's software one, a thousandth of the window at most.
    /// </summary>
    constexpr int64_t ChipEdgePixelsMost(int32_t width, int32_t height)
    {
        constexpr int64_t Thousandth = 1000;
        return static_cast<int64_t>(width) * height / Thousandth;
    }

    /// <summary>
    /// How many pixels of <paramref name="first"/> differ by more than <paramref name="levels"/> in some byte from every
    /// pixel of <paramref name="second"/> (the same size) within one pixel of it: the same picture but for a row or
    /// column one pixel over.
    /// </summary>
    inline int64_t PixelsOffNear(const SDL_Surface& first, const SDL_Surface& second, int levels)
    {
        const auto pixel = [](const SDL_Surface& picture, int x, int y)
        {
            return static_cast<const uint8_t*>(picture.pixels) + static_cast<ptrdiff_t>(y) * picture.pitch +
                   static_cast<ptrdiff_t>(x) * static_cast<ptrdiff_t>(ChipPixelBytes);
        };

        const auto within = [levels](const uint8_t* a, const uint8_t* b)
        {
            for (size_t byte = 0; byte < ChipPixelBytes; ++byte)
            {
                if (std::abs(static_cast<int>(a[byte]) - static_cast<int>(b[byte])) > levels)
                {
                    return false;
                }
            }

            return true;
        };

        const int width = std::min(first.w, second.w);
        const int height = std::min(first.h, second.h);
        int64_t off = 0;

        for (int y = 0; y < height; ++y)
        {
            for (int x = 0; x < width; ++x)
            {
                bool near = false;

                for (int dy = -1; dy <= 1 && !near; ++dy)
                {
                    for (int dx = -1; dx <= 1 && !near; ++dx)
                    {
                        const int nx = x + dx;
                        const int ny = y + dy;
                        near = nx >= 0 && ny >= 0 && nx < width && ny < height &&
                               within(pixel(first, x, y), pixel(second, nx, ny));
                    }
                }

                off += near ? 0 : 1;
            }
        }

        return off;
    }

    /// <summary>
    /// <paramref name="draws"/> drawn by <paramref name="ui"/> on <paramref name="renderer"/>'s graphics chip over a
    /// transparent picture of their window's size, their colours times <paramref name="shown"/>, read back (RGBA32).
    /// </summary>
    inline std::expected<MCSdlHandle<SDL_Surface>, std::string> ChipDrawn(SDL_Renderer& renderer, MCUiSdl& ui,
                                                                          const std::shared_ptr<const MCUiDraws>& draws,
                                                                          float shown = 1.0f)
    {
        MCSdlHandle<SDL_Texture> target(SDL_CreateTexture(&renderer, SDL_PIXELFORMAT_RGBA32, SDL_TEXTUREACCESS_TARGET,
                                                          draws->Width, draws->Height));

        if (target == nullptr)
        {
            return std::unexpected(std::format("the chip's target: {}", SDL_GetError()));
        }

        if (!SDL_SetRenderTarget(&renderer, target.get()))
        {
            return std::unexpected(std::format("the chip's target set: {}", SDL_GetError()));
        }

        SDL_SetRenderDrawBlendMode(&renderer, SDL_BLENDMODE_NONE);
        SDL_SetRenderDrawColor(&renderer, 0, 0, 0, 0);
        SDL_RenderClear(&renderer);
        const auto drawn = ui.Draw(draws, shown);
        MCSdlHandle<SDL_Surface> read(SDL_RenderReadPixels(&renderer, nullptr));
        SDL_SetRenderTarget(&renderer, nullptr);

        if (!drawn)
        {
            return std::unexpected(drawn.error().What);
        }

        if (read == nullptr)
        {
            return std::unexpected(std::format("the chip's picture read: {}", SDL_GetError()));
        }

        MCSdlHandle<SDL_Surface> rgba(SDL_ConvertSurface(read.get(), SDL_PIXELFORMAT_RGBA32));

        if (rgba == nullptr)
        {
            return std::unexpected(std::format("the chip's picture converted: {}", SDL_GetError()));
        }

        return rgba;
    }

    /// <summary>How many pixels of two pictures the same size differ by more than <paramref name="levels"/> in any byte.</summary>
    inline int64_t PixelsOff(const SDL_Surface& first, const SDL_Surface& second, int levels)
    {
        int64_t off = 0;

        for (int y = 0; y < first.h && y < second.h; ++y)
        {
            const auto* a = static_cast<const uint8_t*>(first.pixels) + static_cast<ptrdiff_t>(y) * first.pitch;
            const auto* b = static_cast<const uint8_t*>(second.pixels) + static_cast<ptrdiff_t>(y) * second.pitch;

            for (int x = 0; x < first.w && x < second.w; ++x)
            {
                const size_t at = static_cast<size_t>(x) * ChipPixelBytes;
                bool differs = false;

                for (size_t byte = 0; byte < ChipPixelBytes; ++byte)
                {
                    differs =
                        differs || std::abs(static_cast<int>(a[at + byte]) - static_cast<int>(b[at + byte])) > levels;
                }

                off += differs ? 1 : 0;
            }
        }

        return off;
    }
}
