// Built without the precompiled header on Windows (MCCore.vcxproj): windows.h and Direct3D's headers must not meet the
// game's Win32 stand-ins.

#include "platform/MCSdlDirect3D.h"

#include <array>
#include <atomic>
#include <cstdio>
#include <stop_token>
#include <thread>

#include <SDL3/SDL.h>

/// <summary>Scratch probe (present-wait-probe): when the game last read its input (MCInput::PumpMessages; SDL's counter).</summary>
std::atomic<uint64_t> MCProbeInputCounter{0};

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <d3d11.h>
#include <dxgi.h>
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
    /// <summary>Scratch probe (present-wait-probe, never to merge): MC_PROBE_STATS=<file> logs each present's count and
    /// time and DXGI's frame statistics after it.</summary>
    SDL_Renderer* Renderer = nullptr;
    FILE* Stats = nullptr;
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

MCSdlDirect3D::MCSdlDirect3D(SDL_Renderer& renderer) : _State(std::make_unique<State>())
{
    auto* device = static_cast<ID3D11Device*>(
        SDL_GetPointerProperty(SDL_GetRendererProperties(&renderer), SDL_PROP_RENDERER_D3D11_DEVICE_POINTER, nullptr));

    if (device == nullptr)
    {
        return;
    }

    _State->Device = device;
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

    ComPtr<IDXGIDevice> dxgi;
    ComPtr<IDXGIAdapter> adapter;

    if (FAILED(_State->Device.As(&dxgi)) || FAILED(dxgi->GetAdapter(&adapter)))
    {
        SDL_Log("MCSdlDirect3D: SDL's Direct3D 11 device has no adapter to read; the graphics chip isn't kept awake");
        return;
    }

    _State->Awake = std::jthread(KeepAwake, std::move(adapter), std::ref(_State->PresentedNs), std::ref(_State->Wakes));
}

MCSdlDirect3D::~MCSdlDirect3D()
{
    if (_State->Stats != nullptr)
    {
        std::fclose(_State->Stats);
    }
}

bool MCSdlDirect3D::Has() const
{
    return _State->Device != nullptr;
}

bool MCSdlDirect3D::SetFrameLatency(uint32_t frames)
{
    ComPtr<IDXGIDevice1> dxgi;

    if (_State->Device == nullptr || FAILED(_State->Device.As(&dxgi)))
    {
        return false;
    }

    return SUCCEEDED(dxgi->SetMaximumFrameLatency(frames));
}

void MCSdlDirect3D::Presented()
{
    _State->PresentedNs.store(SDL_GetTicksNS(), std::memory_order_relaxed);

    if (_State->Stats == nullptr || _State->Renderer == nullptr)
    {
        return;
    }

    LARGE_INTEGER presentQpc{};
    QueryPerformanceCounter(&presentQpc);
    auto* swapChain = static_cast<IDXGISwapChain*>(SDL_GetPointerProperty(
        SDL_GetRendererProperties(_State->Renderer), SDL_PROP_RENDERER_D3D11_SWAPCHAIN_POINTER, nullptr));

    if (swapChain == nullptr)
    {
        return;
    }

    UINT count = 0;
    swapChain->GetLastPresentCount(&count);
    DXGI_FRAME_STATISTICS stats{};
    const HRESULT got = swapChain->GetFrameStatistics(&stats);
    LARGE_INTEGER afterQpc{};
    QueryPerformanceCounter(&afterQpc);
    std::fprintf(_State->Stats, "%u,%llu,%lld,%lld,%u,%u,%u,%lld,0x%08lx\n", count,
                 static_cast<unsigned long long>(MCProbeInputCounter.load(std::memory_order_relaxed)),
                 static_cast<long long>(presentQpc.QuadPart),
                 static_cast<long long>(afterQpc.QuadPart), stats.PresentCount, stats.PresentRefreshCount,
                 stats.SyncRefreshCount, static_cast<long long>(stats.SyncQPCTime.QuadPart),
                 static_cast<unsigned long>(got));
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

void MCSdlDirect3D::Presented()
{
}

uint32_t MCSdlDirect3D::TakeWakes()
{
    return 0;
}

#endif
