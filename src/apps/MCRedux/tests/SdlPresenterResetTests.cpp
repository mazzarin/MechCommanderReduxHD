#include "stdafx.h"
#include "MCTest.h"
#include "platform/MCSdlPresenter.h"

// Port-only: the software presenter (MCSdlPresenter) over a reset of its graphics device: a driver restarted, which has
// SDL's Direct3D 11 renderer make its device again with nothing of the textures it had.

namespace
{
    constexpr int32_t Width = 32;
    constexpr int32_t Height = 16;
    constexpr uint8_t Opaque = 255;
    /// <summary>The screen's index, and its colour's shade.</summary>
    constexpr uint8_t Shade = 0x40;
    /// <summary>A texel's bytes; one fewer is a picture nothing can draw.</summary>
    constexpr size_t WholeTexel = 4;

    template <typename T> std::string WhyNot(const std::expected<T, std::string>& made)
    {
        return made.has_value() ? std::string() : made.error();
    }

    /// <summary>What keeps <paramref name="presenter"/>'s frames to the refreshes, for the test's output.</summary>
    std::string_view By(const MCSdlPresenter& presenter)
    {
        return presenter.VSyncBy() == MCVSyncBy::Times  ? "the game, at Windows' refresh times"
               : presenter.VSyncBy() == MCVSyncBy::Rate ? "the game, at the screen's rate alone"
                                                        : "the renderer";
    }

    /// <summary>A presenter on a hidden window, shown a screen of one shade and menus of one picture.</summary>
    class MCResetBench
    {
    public:
        MCResetBench()
            : _Window(
                  SDL_CreateWindow("reset device", Width, Height, SDL_WINDOW_HIDDEN | SDL_WINDOW_HIGH_PIXEL_DENSITY),
                  SDL_DestroyWindow)
            , _Screen(MCWindow::Make(Width, Height))
        {
            REQUIRE(_Window != nullptr);
            auto made = MCSdlPresenter::Create(_Window, false, MCPresentation{});
            REQUIRE_EQ(WhyNot(made), "");
            _Presenter = std::move(*made);
            std::ranges::fill(_Screen->Bytes(), Shade);

            for (size_t i = 0; i < _Colors.size(); ++i)
            {
                const auto shade = static_cast<uint8_t>(i);
                _Colors[i] = SDL_Color{shade, shade, shade, Opaque};
            }
        }

        MCSdlPresenter& Presenter() { return *_Presenter; }
        SDL_Window& Window() { return *_Window; }

        /// <summary>The screen with <paramref name="menus"/> over it presented: why not, or "".</summary>
        std::string Present(const std::shared_ptr<const MCUiDraws>& menus)
        {
            MCFrame frame = Frame(menus);
            frame.ColorsChanged = std::exchange(_ColorsChanged, false);
            return WhyNot(_Presenter->Present(frame));
        }

        /// <summary>
        /// Checks the screen drawn by the renderer and read back is the one given, its colours the palette's (given to the
        /// presenter once: what a reset lost was made again from what it keeps).
        /// </summary>
        void CheckScreen()
        {
            const auto read = _Presenter->ReadFrame(Frame(nullptr));
            REQUIRE_EQ(WhyNot(read), "");
            CHECK(std::ranges::all_of(*read, [](const SDL_Color& pixel) { return pixel.r == Shade; }));
        }

        /// <summary>Menus of one picture over the whole window, its one texel of <paramref name="bytes"/> bytes.</summary>
        static std::shared_ptr<const MCUiDraws> Menus(size_t bytes = WholeTexel)
        {
            auto draws = std::make_shared<MCUiDraws>();
            draws->Width = Width;
            draws->Height = Height;
            draws->Draws.push_back(
                MCUiDraw{.Geometry = MCUiPictureRectangle(Width, Height),
                         .Texture = MCUiMakeTexture(1, 1, std::vector<uint8_t>(bytes, Opaque), false)});
            return draws;
        }

    private:
        MCFrame Frame(const std::shared_ptr<const MCUiDraws>& menus) const
        {
            MCFrame frame{.Screen = *_Screen};
            frame.Pixels = _Screen->Bytes();
            frame.Width = Width;
            frame.Height = Height;
            frame.View = SDL_Rect{0, 0, Width, Height};
            frame.Colors = _Colors;
            frame.Overlay = menus;
            return frame;
        }

        std::shared_ptr<SDL_Window> _Window;
        std::shared_ptr<MCWindow> _Screen;
        std::array<SDL_Color, 256> _Colors{};
        bool _ColorsChanged = true;
        std::unique_ptr<MCSdlPresenter> _Presenter;
    };
}

/// <summary>
/// Port fix (Astra's second look at the chip's menus): SDL's word that the graphics device was reset has the software
/// presenter make every picture it keeps again, the menus' with them. Menus the chip fails to draw are the CPU's until a
/// reset, Direct3D 9's of its render targets too, gives the chip them back. SDL's events alone here: the textures are
/// still there.
/// </summary>
TEST_CASE_ISOLATED(
    "presenter: a reset graphics device has the software presenter's pictures made again, the menus on the chip")
{
    if (!SDL_InitSubSystem(SDL_INIT_VIDEO))
    {
        MCTest::ReportSkip(std::format("no video: {}", SDL_GetError()));
        return;
    }

    {
        MCResetBench bench;
        MCSdlPresenter& presenter = bench.Presenter();
        const auto reset = [&](SDL_EventType type)
        {
            SDL_Event event{};
            event.type = type;
            event.render.windowID = SDL_GetWindowID(&bench.Window());
            REQUIRE(SDL_PushEvent(&event));
        };

        const std::shared_ptr<const MCUiDraws> menus = MCResetBench::Menus();
        CHECK_EQ(bench.Present(menus), "");
        const bool chip = presenter.MenusOnChip();
        std::cout << std::format("  {}: the menus are the {}'s\n", presenter.Name(), chip ? "chip" : "CPU");
        CHECK_EQ(presenter.OverlayRedraws(), 1u);
        CHECK_EQ(bench.Present(menus), "");
        CHECK_EQ(presenter.OverlayRedraws(), 1u);
        bench.CheckScreen();

        // The device reset: the same menus drawn anew.
        reset(SDL_EVENT_RENDER_DEVICE_RESET);
        CHECK_EQ(bench.Present(menus), "");
        CHECK_EQ(presenter.OverlayRedraws(), 2u);
        CHECK_EQ(presenter.MenusOnChip(), chip);
        bench.CheckScreen();

        // Menus nothing can draw (a picture cut short): the CPU's from here on, drawn once more by it (on SDL's software
        // renderer it has them drawn already).
        CHECK(!bench.Present(MCResetBench::Menus(WholeTexel - 1)).empty());
        CHECK(!presenter.MenusOnChip());
        CHECK_EQ(bench.Present(menus), "");
        CHECK(!presenter.MenusOnChip());
        CHECK_EQ(presenter.OverlayRedraws(), chip ? 3u : 2u);

        // A reset gives the chip another try: of the targets alone (Direct3D 9), then of the device after another failure.
        for (const SDL_EventType type : {SDL_EVENT_RENDER_TARGETS_RESET, SDL_EVENT_RENDER_DEVICE_RESET})
        {
            reset(type);
            CHECK_EQ(bench.Present(menus), "");
            CHECK_EQ(presenter.MenusOnChip(), chip);
            bench.CheckScreen();
            CHECK(!bench.Present(MCResetBench::Menus(WholeTexel - 1)).empty());
            CHECK(!presenter.MenusOnChip());
        }

        // The device lost for good: nothing drawn, and nothing made on it; the presenter says so (a reset isn't a loss).
        CHECK(!presenter.DeviceLost());
        reset(SDL_EVENT_RENDER_DEVICE_LOST);
        CHECK(!bench.Present(menus).empty());
        CHECK(presenter.DeviceLost());
        SDL_FlushEvents(SDL_EVENT_RENDER_TARGETS_RESET, SDL_EVENT_RENDER_DEVICE_LOST);
    }

    SDL_QuitSubSystem(SDL_INIT_VIDEO);
}

/// <summary>
/// Port-only (Astra's review of 0.9.5's memory work): a frame without menus lets go of the last menus' pictures, drawn by
/// the chip or by the CPU: the loading picture stayed through CLASSIC's battle, which draws none over it, in memory and on
/// the chip, until the next menus.
/// </summary>
TEST_CASE_ISOLATED("presenter: a frame without menus lets go of the last menus' pictures")
{
    if (!SDL_InitSubSystem(SDL_INIT_VIDEO))
    {
        std::cout << std::format("  (skipped: no video: {})\n", SDL_GetError());
        return;
    }

    {
        MCResetBench bench;

        const auto checkLetGo = [&bench]
        {
            const MCTest::Scope scope(bench.Presenter().MenusOnChip() ? "the chip's" : "the CPU's");
            std::shared_ptr<const MCUiDraws> menus = MCResetBench::Menus();
            const std::weak_ptr<const MCUiTexture> picture = menus->Draws.front().Texture;
            CHECK_EQ(bench.Present(menus), "");
            menus.reset();
            CHECK_EQ(bench.Present(nullptr), "");
            CHECK(picture.expired());
        };

        checkLetGo();

        // Menus nothing can draw: the CPU's from here on.
        CHECK(!bench.Present(MCResetBench::Menus(WholeTexel - 1)).empty());
        REQUIRE(!bench.Presenter().MenusOnChip());
        checkLetGo();
    }

    SDL_QuitSubSystem(SDL_INIT_VIDEO);
}

/// <summary>
/// Port-only (Redux HD): on SDL's Direct3D 9 renderer the game keeps the frames to the screen's refreshes itself
/// (MCRefreshPacing), by the times Windows' compositor gives or by the screen's rate: never more frames than the screen's rate. VSync off
/// ends it, on begins it again; every other renderer, and system, has its own vsync.
/// </summary>
TEST_CASE_ISOLATED(
    "presenter: on Direct3D 9 the game keeps the frames to the screen's refreshes, elsewhere the renderer")
{
    if (!SDL_InitSubSystem(SDL_INIT_VIDEO))
    {
        MCTest::ReportSkip(std::format("no video: {}", SDL_GetError()));
        return;
    }

    // This machine's own renderer first: only a Direct3D 9 one is paced.
    {
        MCResetBench bench;
        bench.Presenter().SetVSync(true);
        CHECK(bench.Presenter().VSyncBy() == MCVSyncBy::Renderer || bench.Presenter().Name() == "software (direct3d)");
        std::cout << std::format("  {}: the refreshes kept by {}\n", bench.Presenter().Name(), By(bench.Presenter()));
    }

#ifdef _WIN32
    REQUIRE(SDL_SetHint(SDL_HINT_RENDER_DRIVER, "direct3d"));
    bool made = false;

    {
        const std::unique_ptr<SDL_Window, decltype(&SDL_DestroyWindow)> window(
            SDL_CreateWindow("direct3d", Width, Height, SDL_WINDOW_HIDDEN), SDL_DestroyWindow);
        SDL_Renderer* const renderer = window != nullptr ? SDL_CreateRenderer(window.get(), nullptr) : nullptr;
        made = renderer != nullptr;
        SDL_DestroyRenderer(renderer);
    }

    if (!made)
    {
        std::cout << std::format("  no Direct3D 9 here: {}\n", SDL_GetError());
    }
    else
    {
        MCResetBench bench;
        MCSdlPresenter& presenter = bench.Presenter();
        CHECK_EQ(presenter.Name(), "software (direct3d)");
        CHECK(presenter.VSyncBy() == MCVSyncBy::Renderer);
        presenter.SetVSync(true);
        const bool keeps = presenter.VSyncBy() != MCVSyncBy::Renderer;
        std::cout << std::format("  {}: the refreshes kept by {}\n", presenter.Name(), By(presenter));

        if (keeps)
        {
            constexpr int32_t Frames = 90;
            constexpr double NsPerSecond = 1e9;
            const SDL_DisplayMode* const mode = SDL_GetCurrentDisplayMode(SDL_GetPrimaryDisplay());
            REQUIRE(mode != nullptr);
            const uint64_t startNs = SDL_GetTicksNS();

            for (int32_t i = 0; i < Frames; ++i)
            {
                presenter.ShowBeforeInput();
                CHECK_EQ(bench.Present(nullptr), "");
            }

            const double seconds = static_cast<double>(SDL_GetTicksNS() - startNs) / NsPerSecond;
            std::cout << std::format("  {} frames in {:.2f} s at {:.2f} Hz, the refreshes kept by {}\n", Frames,
                                     seconds, mode->refresh_rate, By(presenter));
            // The first is shown at once, the second up to a refresh sooner than one after it.
            CHECK(Frames - 2 <= seconds * mode->refresh_rate * (1.0 + MCRefreshPacing::PeriodApartShare));
        }

        presenter.SetVSync(false);
        CHECK(presenter.VSyncBy() == MCVSyncBy::Renderer);
        presenter.SetVSync(true);
        CHECK_EQ(presenter.VSyncBy() != MCVSyncBy::Renderer, keeps);
        CHECK_EQ(bench.Present(nullptr), "");
    }

    SDL_ResetHint(SDL_HINT_RENDER_DRIVER);
#endif

    SDL_QuitSubSystem(SDL_INIT_VIDEO);
}
