// Built without the precompiled header on Windows (MCCore.vcxproj): windows.h and Direct3D's headers must not meet the
// game's Win32 stand-ins.

#include "platform/MCSdlDirect3D.h"

#include <array>
#include <atomic>
#include <cstdio>
#include <stop_token>
#include <thread>

#include <SDL3/SDL.h>

/// <summary>Scratch probe (present-waitable-probe): when the game last read its input (MCInput::PumpMessages; SDL's counter).</summary>
std::atomic<uint64_t> MCProbeInputCounter{0};

void MCScreenWaits::Begin()
{
    _Owed = 1;
    _TimeoutsInRow = 0;
    _Stopped = false;
}

void MCScreenWaits::Drained()
{
    _Owed = 0;
    _TimeoutsInRow = 0;
    _Stopped = false;
}

void MCScreenWaits::Presented()
{
    if (!_Stopped)
    {
        ++_Owed;
    }
}

uint32_t MCScreenWaits::Run(const std::function<bool()>& wait)
{
    uint32_t came = 0;

    while (!_Stopped && _Owed > 0)
    {
        if (!wait())
        {
            _Stopped = ++_TimeoutsInRow >= TimeoutsToStop;
            break;
        }

        --_Owed;
        _TimeoutsInRow = 0;
        ++came;
    }

    return came;
}

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <d3d11.h>
#include <dxgi1_3.h>
#include <wrl/client.h>

using Microsoft::WRL::ComPtr;

namespace
{
    /// <summary>How often the keeping-awake thread looks at when a frame was last shown.</summary>
    constexpr std::chrono::milliseconds LookEvery{5};

    uint64_t NsOf(std::chrono::nanoseconds time)
    {
        return static_cast<uint64_t>(time.count());
    }
}

struct MCSdlDirect3D::State
{
    /// <summary>SDL's device (SDL keeps its own reference).</summary>
    ComPtr<ID3D11Device> Device;
    /// <summary>When a frame was last handed to the screen (SDL_GetTicksNS; 0: none yet).</summary>
    std::atomic<uint64_t> PresentedNs{0};
    std::atomic<uint32_t> Wakes{0};
    /// <summary>The keeping-awake thread; stopped and joined first, as it reads the rest.</summary>
    std::jthread Awake;
    /// <summary>The renderer, whose swap chain is read as it's needed (SDL makes a new one if its device is lost).</summary>
    SDL_Renderer* Renderer = nullptr;
    /// <summary>
    /// SDL's swap chain as last read (not held: a second reference would keep it alive, and a window takes one flip
    /// swap chain at a time), its frame latency waitable (null: none, or not one of SDL's waitable swap chains), and the
    /// waits on it.
    /// </summary>
    IDXGISwapChain* SwapChain = nullptr;
    HANDLE Waitable = nullptr;
    MCScreenWaits Waits;
    /// <summary>The frames the screen may queue (SetFrameLatency's), given to each new swap chain.</summary>
    uint32_t Frames = 1;
    bool VSync = false;
    /// <summary>Whether the waits' stop was logged (once a swap chain).</summary>
    bool StopLogged = false;
    /// <summary>Whether a frame was shown with vsync off since it was last on (the waitable's count then unknown).</summary>
    bool ShownWithoutVSync = false;
    /// <summary>Scratch probe: MC_PROBE_STATS=<file> logs each present's input time, count and time and DXGI's frame
    /// statistics after it.</summary>
    FILE* Stats = nullptr;

    void ReadSwapChain();

    ~State()
    {
        if (Waitable != nullptr)
        {
            CloseHandle(Waitable);
        }

        if (Stats != nullptr)
        {
            std::fclose(Stats);
        }
    }
};

namespace
{
    /// <summary>
    /// The keeping-awake thread: a device of its own on <paramref name="adapter"/> (Direct3D's immediate context is the
    /// game's thread's alone), cleared and flushed while no frame has been shown for a while.
    /// </summary>
    void KeepAwake(std::stop_token stop, ComPtr<IDXGIAdapter> adapter, std::atomic<uint64_t>& presentedNs,
                   std::atomic<uint32_t>& wakes)
    {
        // SDL loaded Direct3D 11 for its renderer.
        const HMODULE library = GetModuleHandleW(L"d3d11.dll");
        const FARPROC function = library != nullptr ? GetProcAddress(library, "D3D11CreateDevice") : nullptr;
        const auto create = reinterpret_cast<PFN_D3D11_CREATE_DEVICE>(function);

        if (create == nullptr)
        {
            SDL_Log("MCSdlDirect3D: Direct3D 11's D3D11CreateDevice isn't loaded; the graphics chip isn't kept awake");
            return;
        }

        ComPtr<ID3D11Device> device;
        ComPtr<ID3D11DeviceContext> context;

        if (const HRESULT created = create(adapter.Get(), D3D_DRIVER_TYPE_UNKNOWN, nullptr, 0, nullptr, 0,
                                           D3D11_SDK_VERSION, &device, nullptr, &context);
            FAILED(created))
        {
            SDL_Log("MCSdlDirect3D: a device to keep the graphics chip awake failed (0x%08lx)",
                    static_cast<unsigned long>(created));
            return;
        }

        D3D11_TEXTURE2D_DESC description{};
        description.Width = 1;
        description.Height = 1;
        description.MipLevels = 1;
        description.ArraySize = 1;
        description.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
        description.SampleDesc.Count = 1;
        description.Usage = D3D11_USAGE_DEFAULT;
        description.BindFlags = D3D11_BIND_RENDER_TARGET;
        ComPtr<ID3D11Texture2D> texture;
        ComPtr<ID3D11RenderTargetView> target;
        HRESULT made = device->CreateTexture2D(&description, nullptr, &texture);

        if (SUCCEEDED(made))
        {
            made = device->CreateRenderTargetView(texture.Get(), nullptr, &target);
        }

        if (FAILED(made))
        {
            SDL_Log("MCSdlDirect3D: the 1x1 picture that keeps the graphics chip awake failed (0x%08lx)",
                    static_cast<unsigned long>(made));
            return;
        }

        constexpr std::array<float, 4> Black{0.0f, 0.0f, 0.0f, 1.0f};
        uint64_t wokeNs = 0;

        while (!stop.stop_requested())
        {
            std::this_thread::sleep_for(LookEvery);
            const uint64_t shown = presentedNs.load(std::memory_order_relaxed);
            const uint64_t now = SDL_GetTicksNS();
            const uint64_t since = now - shown;

            if (shown != 0 && since >= NsOf(MCSdlDirect3D::KeepAwakeEvery) &&
                since < NsOf(MCSdlDirect3D::KeepAwakeLongest) && now - wokeNs >= NsOf(MCSdlDirect3D::KeepAwakeEvery))
            {
                context->ClearRenderTargetView(target.Get(), Black.data());
                context->Flush();
                wokeNs = now;
                wakes.fetch_add(1, std::memory_order_relaxed);
            }
        }
    }
}

namespace
{
    /// <summary>SDL's swap chain now, as SDL gives it out (no reference taken).</summary>
    IDXGISwapChain* SwapChainOf(SDL_Renderer& renderer)
    {
        return static_cast<IDXGISwapChain*>(SDL_GetPointerProperty(SDL_GetRendererProperties(&renderer),
                                                                   SDL_PROP_RENDERER_D3D11_SWAPCHAIN_POINTER, nullptr));
    }

    /// <summary>One wait on the waitable, at most <paramref name="longest"/>: whether it came.</summary>
    bool WaitFor(HANDLE waitable, std::chrono::milliseconds longest)
    {
        return WaitForSingleObjectEx(waitable, static_cast<DWORD>(longest.count()), FALSE) == WAIT_OBJECT_0;
    }
}

/// <summary>
/// Takes SDL's swap chain anew if it isn't the one read last (the first, or one made after a lost device): its
/// waitable, if SDL made it with one, given the frames asked, the wait for its first count owed.
/// </summary>
void MCSdlDirect3D::State::ReadSwapChain()
{
    IDXGISwapChain* const swapChain = Renderer != nullptr ? SwapChainOf(*Renderer) : nullptr;

    if (swapChain == SwapChain)
    {
        return;
    }

    SwapChain = swapChain;

    if (Waitable != nullptr)
    {
        CloseHandle(Waitable);
        Waitable = nullptr;
    }

    StopLogged = false;
    DXGI_SWAP_CHAIN_DESC description{};
    ComPtr<IDXGISwapChain2> waitable;

    if (swapChain == nullptr || FAILED(swapChain->GetDesc(&description)) ||
        (description.Flags & DXGI_SWAP_CHAIN_FLAG_FRAME_LATENCY_WAITABLE_OBJECT) == 0 ||
        FAILED(swapChain->QueryInterface(IID_PPV_ARGS(&waitable))))
    {
        return;
    }

    if (const HRESULT set = waitable->SetMaximumFrameLatency(Frames); FAILED(set))
    {
        SDL_Log("MCSdlDirect3D: the swap chain refused a queue of %u frames (0x%08lx)", static_cast<unsigned>(Frames),
                static_cast<unsigned long>(set));
    }

    Waitable = waitable->GetFrameLatencyWaitableObject();

    if (Waitable == nullptr)
    {
        SDL_Log("MCSdlDirect3D: the swap chain gave no frame latency waitable; frames aren't paced by it");
        return;
    }

    Waits.Begin();
}

MCSdlDirect3D::MCSdlDirect3D(SDL_Renderer& renderer) : _State(std::make_unique<State>())
{
    _State->Renderer = &renderer;

    if (const char* stats = SDL_getenv("MC_PROBE_STATS"); stats != nullptr && stats[0] != '\0')
    {
        _State->Stats = std::fopen(stats, "w");

        if (_State->Stats != nullptr)
        {
            LARGE_INTEGER frequency{};
            QueryPerformanceFrequency(&frequency);
            std::fprintf(_State->Stats, "# qpc frequency %lld\npresent,inputQpc,presentQpc,afterQpc,statsPresent,statsPresentRefresh,statsSyncRefresh,statsSyncQpc,hr\n",
                         static_cast<long long>(frequency.QuadPart));
        }
    }

    auto* device = static_cast<ID3D11Device*>(
        SDL_GetPointerProperty(SDL_GetRendererProperties(&renderer), SDL_PROP_RENDERER_D3D11_DEVICE_POINTER, nullptr));

    if (device == nullptr)
    {
        return;
    }

    _State->Device = device;
    ComPtr<IDXGIDevice> dxgi;
    ComPtr<IDXGIAdapter> adapter;

    if (FAILED(_State->Device.As(&dxgi)) || FAILED(dxgi->GetAdapter(&adapter)))
    {
        SDL_Log("MCSdlDirect3D: SDL's Direct3D 11 device has no adapter to read; the graphics chip isn't kept awake");
        return;
    }

    _State->Awake = std::jthread(KeepAwake, std::move(adapter), std::ref(_State->PresentedNs), std::ref(_State->Wakes));
}

MCSdlDirect3D::~MCSdlDirect3D() = default;

bool MCSdlDirect3D::Has() const
{
    return _State->Device != nullptr;
}

bool MCSdlDirect3D::SetFrameLatency(uint32_t frames)
{
    State& state = *_State;
    state.Frames = frames;
    state.ReadSwapChain();

    // A waitable swap chain keeps its own latency (the device's isn't its).
    if (state.Waitable != nullptr)
    {
        ComPtr<IDXGISwapChain2> waitable;
        return SUCCEEDED(state.SwapChain->QueryInterface(IID_PPV_ARGS(&waitable))) &&
               SUCCEEDED(waitable->SetMaximumFrameLatency(frames));
    }

    ComPtr<IDXGIDevice1> dxgi;

    if (state.Device == nullptr || FAILED(state.Device.As(&dxgi)))
    {
        return false;
    }

    return SUCCEEDED(dxgi->SetMaximumFrameLatency(frames));
}

void MCSdlDirect3D::SetVSync(bool on)
{
    State& state = *_State;

    if (on == state.VSync)
    {
        return;
    }

    state.VSync = on;
    state.ReadSwapChain();

    if (!on || state.Waitable == nullptr || !state.ShownWithoutVSync)
    {
        return;
    }

    // Without vsync no frame was waited for, so the waitable's count is the frames shown since: spent here, the frames
    // still queued let go as they leave (each within a refresh or two), until none is left to.
    state.ShownWithoutVSync = false;

    while (WaitFor(state.Waitable, DrainWait))
    {
    }

    state.Waits.Drained();
}

bool MCSdlDirect3D::ScreenOwed()
{
    State& state = *_State;

    if (!state.VSync)
    {
        return false;
    }

    state.ReadSwapChain();
    return state.Waitable != nullptr && !state.Waits.Stopped() && state.Waits.Owed() > 0;
}

bool MCSdlDirect3D::WaitForScreen()
{
    if (!ScreenOwed())
    {
        return false;
    }

    State& state = *_State;
    state.Waits.Run([&state] { return WaitFor(state.Waitable, ScreenWaitLongest); });

    if (state.Waits.Stopped() && !state.StopLogged)
    {
        state.StopLogged = true;
        SDL_Log("MCSdlDirect3D: the screen's frame latency waitable timed out %u times in a row; frames are shown "
                "without waiting for it",
                static_cast<unsigned>(MCScreenWaits::TimeoutsToStop));
    }

    return true;
}

void MCSdlDirect3D::Presented()
{
    State& state = *_State;
    state.PresentedNs.store(SDL_GetTicksNS(), std::memory_order_relaxed);

    if (state.Stats != nullptr && state.Renderer != nullptr)
    {
        LARGE_INTEGER presentQpc{};
        QueryPerformanceCounter(&presentQpc);

        if (auto* swapChain = SwapChainOf(*state.Renderer); swapChain != nullptr)
        {
            UINT count = 0;
            swapChain->GetLastPresentCount(&count);
            DXGI_FRAME_STATISTICS stats{};
            const HRESULT got = swapChain->GetFrameStatistics(&stats);
            LARGE_INTEGER afterQpc{};
            QueryPerformanceCounter(&afterQpc);
            std::fprintf(state.Stats, "%u,%llu,%lld,%lld,%u,%u,%u,%lld,0x%08lx\n", count,
                         static_cast<unsigned long long>(MCProbeInputCounter.load(std::memory_order_relaxed)),
                         static_cast<long long>(presentQpc.QuadPart), static_cast<long long>(afterQpc.QuadPart),
                         stats.PresentCount, stats.PresentRefreshCount, stats.SyncRefreshCount,
                         static_cast<long long>(stats.SyncQPCTime.QuadPart), static_cast<unsigned long>(got));
        }
    }

    if (!state.VSync)
    {
        state.ShownWithoutVSync = true;
        return;
    }

    state.ReadSwapChain();

    if (state.Waitable != nullptr)
    {
        state.Waits.Presented();
    }
}

uint32_t MCSdlDirect3D::TakeWakes()
{
    return _State->Wakes.exchange(0, std::memory_order_relaxed);
}

#else

struct MCSdlDirect3D::State
{
};

MCSdlDirect3D::MCSdlDirect3D(SDL_Renderer&) : _State(std::make_unique<State>())
{
}

MCSdlDirect3D::~MCSdlDirect3D() = default;

bool MCSdlDirect3D::Has() const
{
    return false;
}

bool MCSdlDirect3D::SetFrameLatency(uint32_t)
{
    return false;
}

void MCSdlDirect3D::SetVSync(bool)
{
}

bool MCSdlDirect3D::ScreenOwed()
{
    return false;
}

bool MCSdlDirect3D::WaitForScreen()
{
    return false;
}

void MCSdlDirect3D::Presented()
{
}

uint32_t MCSdlDirect3D::TakeWakes()
{
    return 0;
}

#endif
