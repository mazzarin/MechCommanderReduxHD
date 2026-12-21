// Built without the precompiled header on Windows (MCCore.vcxproj): windows.h and Direct3D's headers must not meet the
// game's Win32 stand-ins.

#include "platform/MCSdlDirect3D.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <condition_variable>
#include <mutex>
#include <stop_token>
#include <system_error>
#include <thread>

#include <SDL3/SDL.h>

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
    /// <summary>
    /// How often the keeping-awake thread looks for a frame shown while it has nothing to keep awake (none shown yet, or
    /// none for <see cref="MCSdlDirect3D::KeepAwakeLongest"/>); otherwise it sleeps until its next work is due. SDL
    /// sets Windows' timer to 1 ms (SDL_HINT_TIMER_RESOLUTION's default), so its sleeps end near on time. As often as
    /// work would be due after a frame: a load right after the first frame shown in a while is kept awake too (Astra).
    /// </summary>
    constexpr std::chrono::milliseconds IdleLookEvery = MCSdlDirect3D::KeepAwakeAfter;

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
};

namespace
{
    /// <summary>
    /// The keeping-awake thread: a device of its own on <paramref name="adapter"/> (Direct3D's immediate context is the
    /// game's thread's alone) given work while no frame has been shown for a while: its 1x1 picture cleared to the other
    /// of two colours, copied to a picture the processor could read, and an event's fence after them, then flushed. A
    /// clear to the colour the picture already had, flushed, sent the HP's chip no work; these together did (20 Dec).
    /// It sleeps until that work is due (a frame shown meanwhile moves it), and a stop wakes it. A device that is lost
    /// ends the thread.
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
        ComPtr<ID3D11Texture2D> copy;
        ComPtr<ID3D11Query> fence;
        D3D11_TEXTURE2D_DESC readable = description;
        readable.Usage = D3D11_USAGE_STAGING;
        readable.BindFlags = 0;
        readable.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
        const D3D11_QUERY_DESC event{D3D11_QUERY_EVENT, 0};
        const char* failedAt = nullptr;
        HRESULT made = S_OK;

        if (made = device->CreateTexture2D(&description, nullptr, &texture); FAILED(made))
        {
            failedAt = "the 1x1 picture";
        }
        else if (made = device->CreateRenderTargetView(texture.Get(), nullptr, &target); FAILED(made))
        {
            failedAt = "the 1x1 picture's target";
        }
        else if (made = device->CreateTexture2D(&readable, nullptr, &copy); FAILED(made))
        {
            failedAt = "the 1x1 copy";
        }
        else if (made = device->CreateQuery(&event, &fence); FAILED(made))
        {
            failedAt = "the fence";
        }

        if (failedAt != nullptr)
        {
            SDL_Log("MCSdlDirect3D: %s that keeps the graphics chip awake failed (0x%08lx); it isn't kept awake",
                    failedAt, static_cast<unsigned long>(made));
            return;
        }

        constexpr std::array<std::array<float, 4>, 2> Colours{{{0.0f, 0.0f, 0.0f, 1.0f}, {1.0f, 1.0f, 1.0f, 1.0f}}};
        size_t colour = 0;
        uint64_t wokeNs = 0;
        // Only a stop wakes the waits early: a frame shown moves the next work's time, read when the wait ends.
        std::mutex sleeping;
        std::condition_variable_any stopped;
        std::unique_lock held(sleeping);

        while (!stop.stop_requested())
        {
            const uint64_t shown = presentedNs.load(std::memory_order_relaxed);
            const uint64_t now = SDL_GetTicksNS();
            const uint64_t dueNs = MCSdlDirect3D::KeepAwakeDue(shown, wokeNs, now).value_or(now + NsOf(IdleLookEvery));

            if (now < dueNs)
            {
                static_cast<void>(stopped.wait_for(
                    held, stop, std::chrono::nanoseconds(static_cast<int64_t>(dueNs - now)), [] { return false; }));
                continue;
            }

            context->ClearRenderTargetView(target.Get(), Colours[colour].data());
            colour = (colour + 1) % Colours.size();
            context->CopyResource(copy.Get(), texture.Get());
            context->End(fence.Get());
            context->Flush();

            if (const HRESULT lost = device->GetDeviceRemovedReason(); FAILED(lost))
            {
                SDL_Log("MCSdlDirect3D: the device that keeps the graphics chip awake was lost (0x%08lx); it stops",
                        static_cast<unsigned long>(lost));
                return;
            }

            wokeNs = now;
            wakes.fetch_add(1, std::memory_order_relaxed);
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
    ComPtr<IDXGIDevice> dxgi;
    ComPtr<IDXGIAdapter> adapter;

    if (FAILED(_State->Device.As(&dxgi)) || FAILED(dxgi->GetAdapter(&adapter)))
    {
        SDL_Log("MCSdlDirect3D: SDL's Direct3D 11 device has no adapter to read; the graphics chip isn't kept awake");
        return;
    }

    try
    {
        _State->Awake =
            std::jthread(KeepAwake, std::move(adapter), std::ref(_State->PresentedNs), std::ref(_State->Wakes));
    }
    catch (const std::system_error& error)
    {
        // The system wouldn't start another thread (Astra): the game goes on, its chip not kept awake.
        SDL_Log(
            "MCSdlDirect3D: the thread that keeps the graphics chip awake could not start (%s); it isn't kept awake",
            error.what());
    }
}

MCSdlDirect3D::~MCSdlDirect3D() = default;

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

std::optional<uint64_t> MCSdlDirect3D::KeepAwakeDue(uint64_t shownNs, uint64_t wokeNs, uint64_t nowNs)
{
    const auto ns = [](std::chrono::nanoseconds time) { return static_cast<uint64_t>(time.count()); };

    // A frame shown after now was read is a frame just shown.
    if (shownNs == 0 || (nowNs > shownNs && nowNs - shownNs >= ns(KeepAwakeLongest)))
    {
        return std::nullopt;
    }

    return std::max(shownNs + ns(KeepAwakeAfter), wokeNs + ns(KeepAwakeEvery));
}
