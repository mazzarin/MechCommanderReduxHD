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
/// reset, Direct3D 9's of its render targets too, gives the chip them back. SDL's event alone here: the textures are still
/// there (the test below loses them).
/// </summary>
TEST_CASE_ISOLATED(
    "presenter: a reset graphics device has the software presenter's pictures made again, the menus on the chip")
{
    if (!SDL_InitSubSystem(SDL_INIT_VIDEO))
    {
        std::cout << std::format("  (skipped: no video: {})\n", SDL_GetError());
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

        // The device lost for good: nothing drawn, and nothing made on it.
        reset(SDL_EVENT_RENDER_DEVICE_LOST);
        CHECK(!bench.Present(menus).empty());
        SDL_FlushEvents(SDL_EVENT_RENDER_TARGETS_RESET, SDL_EVENT_RENDER_DEVICE_LOST);
    }

    SDL_QuitSubSystem(SDL_INIT_VIDEO);
}

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <d3d11.h>
#include <dxgi1_2.h>

namespace
{
    /// <summary>
    /// The Direct3D device taken away as a restarted driver does it: while <see cref="Gone"/>, its textures can't be made and
    /// it says why; a frame shown says so too, once, and SDL makes its device again.
    /// </summary>
    struct MCGoneDevice
    {
        using MakeTexture = HRESULT(STDMETHODCALLTYPE*)(ID3D11Device*, const D3D11_TEXTURE2D_DESC*,
                                                        const D3D11_SUBRESOURCE_DATA*, ID3D11Texture2D**);
        using RemovedReason = HRESULT(STDMETHODCALLTYPE*)(ID3D11Device*);
        using ShowFrame = HRESULT(STDMETHODCALLTYPE*)(IDXGISwapChain1*, UINT, UINT, const DXGI_PRESENT_PARAMETERS*);

        static inline MakeTexture MakeTextureWas = nullptr;
        static inline RemovedReason RemovedReasonWas = nullptr;
        static inline ShowFrame ShowFrameWas = nullptr;
        static inline std::atomic<bool> Gone{false};
        /// <summary>Gone only as the next frame is shown (everything before it done).</summary>
        static inline std::atomic<bool> GoneAtShow{false};
        static inline int Shown = 0;

        static HRESULT STDMETHODCALLTYPE MakeTextureNow(ID3D11Device* device, const D3D11_TEXTURE2D_DESC* description,
                                                        const D3D11_SUBRESOURCE_DATA* data, ID3D11Texture2D** texture)
        {
            return Gone ? DXGI_ERROR_DEVICE_REMOVED : MakeTextureWas(device, description, data, texture);
        }

        static HRESULT STDMETHODCALLTYPE RemovedReasonNow(ID3D11Device* device)
        {
            return Gone ? DXGI_ERROR_DEVICE_REMOVED : RemovedReasonWas(device);
        }

        static HRESULT STDMETHODCALLTYPE ShowFrameNow(IDXGISwapChain1* chain, UINT interval, UINT flags,
                                                      const DXGI_PRESENT_PARAMETERS* parameters)
        {
            ++Shown;
            const bool gone = Gone.exchange(false) || GoneAtShow.exchange(false);
            return gone ? DXGI_ERROR_DEVICE_REMOVED : ShowFrameWas(chain, interval, flags, parameters);
        }
    };

    /// <summary>Entry <paramref name="Call"/> of a COM object's table of calls, another's while this lives.</summary>
    template <typename Call> class MCComCall
    {
    public:
        MCComCall(void* object, size_t entry, Call& was, Call now) : _Entry(*static_cast<Call**>(object) + entry)
        {
            was = *_Entry;
            _Was = was;
            Set(now);
        }

        ~MCComCall() { Set(_Was); }
        MCComCall(const MCComCall&) = delete;
        MCComCall& operator=(const MCComCall&) = delete;

    private:
        void Set(Call call)
        {
            DWORD protection = 0;
            REQUIRE(VirtualProtect(_Entry, sizeof(Call), PAGE_READWRITE, &protection));
            *_Entry = call;
            VirtualProtect(_Entry, sizeof(Call), protection, &protection);
        }

        Call* _Entry;
        Call _Was = nullptr;
    };

    /// <summary>The calls' places in their interfaces' tables (d3d11.h, dxgi1_2.h), which COM never changes.</summary>
    constexpr size_t CreateTexture2DEntry = 5;
    constexpr size_t GetDeviceRemovedReasonEntry = 39;
    constexpr size_t Present1Entry = 22;
}

/// <summary>
/// Port fix: a Direct3D 11 device removed under the software presenter (its driver restarted), found as a frame is shown and
/// between two frames: SDL makes its device again, every texture it had lost, and the next frame is the game's again, its
/// menus on the chip (it wrote its frames to a dead texture before, and the window froze for good).
/// </summary>
TEST_CASE_ISOLATED("presenter: a Direct3D device removed as a frame is shown, or between frames, has the picture back")
{
    SDL_SetHint(SDL_HINT_RENDER_DRIVER, "direct3d11");

    if (!SDL_InitSubSystem(SDL_INIT_VIDEO))
    {
        std::cout << std::format("  (skipped: no video: {})\n", SDL_GetError());
        return;
    }

    {
        MCResetBench bench;
        MCSdlPresenter& presenter = bench.Presenter();
        SDL_Renderer* const renderer = SDL_GetRenderer(&bench.Window());
        REQUIRE(renderer != nullptr);
        const SDL_PropertiesID properties = SDL_GetRendererProperties(renderer);
        void* const device = SDL_GetPointerProperty(properties, SDL_PROP_RENDERER_D3D11_DEVICE_POINTER, nullptr);
        void* const chain = SDL_GetPointerProperty(properties, SDL_PROP_RENDERER_D3D11_SWAPCHAIN_POINTER, nullptr);
        REQUIRE(device != nullptr);
        REQUIRE(chain != nullptr);

        const std::shared_ptr<const MCUiDraws> menus = MCResetBench::Menus();
        CHECK_EQ(bench.Present(menus), "");
        CHECK(presenter.MenusOnChip());
        bench.CheckScreen();
        const uint64_t drawn = presenter.OverlayRedraws();

        {
            using Gone = MCGoneDevice;
            const MCComCall texture(device, CreateTexture2DEntry, Gone::MakeTextureWas, &Gone::MakeTextureNow);
            const MCComCall reason(device, GetDeviceRemovedReasonEntry, Gone::RemovedReasonWas,
                                   &Gone::RemovedReasonNow);
            const MCComCall show(chain, Present1Entry, Gone::ShowFrameWas, &Gone::ShowFrameNow);
            CHECK_EQ(bench.Present(menus), "");
            REQUIRE_EQ(Gone::Shown, 1);

            // Between two frames: the upload fails first; the same frame is shown, by the device made again.
            Gone::Gone = true;
            CHECK_EQ(bench.Present(menus), "");
            CHECK(!Gone::Gone);
            CHECK_EQ(Gone::Shown, 3);
            CHECK(SDL_GetPointerProperty(properties, SDL_PROP_RENDERER_D3D11_DEVICE_POINTER, nullptr) != nullptr);
            CHECK(presenter.MenusOnChip());
            CHECK(presenter.OverlayRedraws() > drawn);
            bench.CheckScreen();
            CHECK_EQ(bench.Present(menus), "");

            // As a frame is shown, its pictures uploaded before: that one is lost, the next is there.
            const uint64_t again = presenter.OverlayRedraws();
            Gone::GoneAtShow = true;
            CHECK(!bench.Present(menus).empty());
            CHECK_EQ(bench.Present(menus), "");
            CHECK(presenter.MenusOnChip());
            CHECK(presenter.OverlayRedraws() > again);
            bench.CheckScreen();
        }

        CHECK_EQ(bench.Present(menus), "");
    }

    SDL_QuitSubSystem(SDL_INIT_VIDEO);
}
#endif
