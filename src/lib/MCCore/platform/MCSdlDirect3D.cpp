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

void MCScreenWaits::Begin()
{
    _Due = 1;
    _Paused = false;
    _Unproven = false;
    _RaisedCounts = 0;
    _RetryNs = 0;
}

void MCScreenWaits::Unsynced()
{
    _Paused = true;
    _Unproven = false;
    _RetryNs = 0;
}

void MCScreenWaits::Presented()
{
    ++_Due;
}

void MCScreenWaits::Lowered(uint32_t frames)
{
    _Due += static_cast<int32_t>(frames);
}

void MCScreenWaits::Raised(uint32_t frames)
{
    _RaisedCounts += frames;
}

bool MCScreenWaits::WaitDue(uint64_t nowNs) const
{
    return DrainDue(nowNs) || (!_Paused && _Due > 0);
}

uint32_t MCScreenWaits::WaitForScreen(const Wait& wait, uint32_t frames, uint64_t nowNs)
{
    return DrainDue(nowNs) ? Drain(wait, frames, nowNs) : Run(wait, nowNs);
}

uint32_t MCScreenWaits::Run(const Wait& wait, uint64_t nowNs)
{
    uint32_t came = 0;

    while (!_Paused && _Due > 0)
    {
        if (!wait(WaitLongest))
        {
            // Out of step, or the screen takes no frames: drained before anything more is waited for.
            _Due = 0;
            _Paused = true;
            _RetryNs = nowNs;
            break;
        }

        --_Due;
        ++came;

        if (_RaisedCounts > 0)
        {
            --_RaisedCounts;
        }
        else
        {
            _Unproven = false;
        }
    }

    return came;
}

uint32_t MCScreenWaits::Drain(const Wait& wait, uint32_t frames, uint64_t nowNs)
{
    // After a drain that found nothing, first a look without waiting: a screen still taking no frames costs nothing.
    std::chrono::milliseconds longest = _Unproven ? std::chrono::milliseconds{0} : DrainWait;
    uint32_t came = 0;
    bool emptied = false;

    while (came < DrainMost && !emptied)
    {
        emptied = !wait(longest);

        if (!emptied)
        {
            ++came;
            longest = DrainWait;
        }
    }

    // The counts a raised latency added aren't frames the screen took.
    const uint32_t taken = came - std::min(came, _RaisedCounts);
    _RaisedCounts = 0;

    if (!emptied || (taken == 0 && _Unproven))
    {
        _RetryNs = nowNs + RetryEvery;
        return came;
    }

    // No frame queued and the count spent: the count builds back up to the latency as frames are shown unwaited.
    _Due = 1 - static_cast<int32_t>(frames);
    _Paused = false;
    _Unproven = taken == 0;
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

    /// <summary>
    /// Port-only (the reports' display, MCSdlDirect3D::ResultOf): what a renderer's start fails with: DXGI's and
    /// Direct3D 9's, and the common COM results.
    /// </summary>
    constexpr auto RendererResults = std::to_array<uint32_t>({
        0x887A0001, // DXGI_ERROR_INVALID_CALL
        0x887A0002, // DXGI_ERROR_NOT_FOUND
        0x887A0004, // DXGI_ERROR_UNSUPPORTED
        0x887A0005, // DXGI_ERROR_DEVICE_REMOVED
        0x887A0006, // DXGI_ERROR_DEVICE_HUNG
        0x887A0007, // DXGI_ERROR_DEVICE_RESET
        0x887A0020, // DXGI_ERROR_DRIVER_INTERNAL_ERROR
        0x887A0022, // DXGI_ERROR_NOT_CURRENTLY_AVAILABLE
        0x887A002B, // DXGI_ERROR_ACCESS_DENIED
        0x887A002D, // DXGI_ERROR_SDK_COMPONENT_MISSING
        0x8876017C, // D3DERR_OUTOFVIDEOMEMORY
        0x88760868, // D3DERR_DEVICELOST
        0x8876086A, // D3DERR_NOTAVAILABLE
        0x8876086C, // D3DERR_INVALIDCALL
        0x80004001, // E_NOTIMPL
        0x80004002, // E_NOINTERFACE
        0x80004005, // E_FAIL
        0x80070005, // E_ACCESSDENIED
        0x8007000E, // E_OUTOFMEMORY
        0x80070057, // E_INVALIDARG
        0x8007007E, // ERROR_MOD_NOT_FOUND (a DLL not there)
    });

    /// <summary>The longest system message read, in characters (SDL's own buffer's).</summary>
    constexpr size_t MostMessage = 1024;
}

struct MCSdlDirect3D::State
{
    /// <summary>SDL's device (SDL keeps its own reference).</summary>
    ComPtr<ID3D11Device> Device;
    /// <summary>When a frame was last handed to the screen (SDL_GetTicksNS; 0: none yet).</summary>
    std::atomic<uint64_t> PresentedNs{0};
    std::atomic<uint32_t> Wakes{0};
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
    /// <summary>Whether the waits' pause was logged (their resumption is then logged too).</summary>
    bool PauseLogged = false;
    /// <summary>Whether a frame was shown with vsync off since it was last on (the waitable's count then unknown).</summary>
    bool ShownWithoutVSync = false;
    /// <summary>
    /// The renderer's window, and SDL's word that its device was reset (a new swap chain, perhaps where the last one
    /// was, so read anew) or lost (no swap chain, SDL's pointer to it freed): SDL's events, as SDL leaves its swap
    /// chain's pointer in the renderer's properties when it frees it.
    /// </summary>
    SDL_WindowID Window = 0;
    std::atomic<bool> Reset{false};
    std::atomic<bool> Lost{false};
    bool Watching = false;
    /// <summary>The keeping-awake thread; stopped and joined first, as it reads the rest (so declared last).</summary>
    std::jthread Awake;

    void ReadSwapChain();
    /// <summary>Lets go of the swap chain as last read, and its waitable.</summary>
    void ForgetSwapChain();
    /// <summary>The device's queue set to <see cref="Frames"/> (a swap chain made without a waitable); whether it took it.</summary>
    bool SetDeviceLatency();
    /// <summary>SDL's event watch: notes the renderer's device reset or lost (on the thread that sent the event).</summary>
    static bool SDLCALL Watch(void* state, SDL_Event* event);

    ~State()
    {
        if (Watching)
        {
            SDL_RemoveEventWatch(Watch, this);
        }

        if (Waitable != nullptr)
        {
            CloseHandle(Waitable);
        }
    }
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

namespace
{
    /// <summary>SDL's swap chain now, as SDL gives it out (no reference taken).</summary>
    IDXGISwapChain* SwapChainOf(SDL_Renderer& renderer)
    {
        return static_cast<IDXGISwapChain*>(SDL_GetPointerProperty(SDL_GetRendererProperties(&renderer),
                                                                   SDL_PROP_RENDERER_D3D11_SWAPCHAIN_POINTER, nullptr));
    }

    /// <summary>SDL's Direct3D 11 device now, as SDL gives it out.</summary>
    ID3D11Device* DeviceOf(SDL_Renderer& renderer)
    {
        return static_cast<ID3D11Device*>(SDL_GetPointerProperty(SDL_GetRendererProperties(&renderer),
                                                                 SDL_PROP_RENDERER_D3D11_DEVICE_POINTER, nullptr));
    }

    /// <summary>One wait on the waitable, at most <paramref name="longest"/>: whether it came.</summary>
    bool WaitFor(HANDLE waitable, std::chrono::milliseconds longest)
    {
        const DWORD result = WaitForSingleObjectEx(waitable, static_cast<DWORD>(longest.count()), FALSE);

        if (static bool failedLogged = false; result == WAIT_FAILED && !failedLogged)
        {
            failedLogged = true;
            SDL_Log(
                "MCSdlDirect3D: a wait on the screen's frame latency waitable failed (error %lu); taken as timed out",
                static_cast<unsigned long>(GetLastError()));
        }

        return result == WAIT_OBJECT_0;
    }
}

/// <summary>
/// Takes SDL's swap chain anew if it isn't the one read last (the first, or one made after a reset device): its
/// waitable, if SDL made it with one, given the frames asked, a wait due before its first frame.
/// </summary>
void MCSdlDirect3D::State::ReadSwapChain()
{
    if (Lost.load(std::memory_order_relaxed))
    {
        ForgetSwapChain();
        return;
    }

    if (Reset.exchange(false, std::memory_order_relaxed))
    {
        // SDL made its device anew: the frames asked given to it (the swap chain made with it is SDL's own, unwaited).
        ForgetSwapChain();
        Device = Renderer != nullptr ? DeviceOf(*Renderer) : nullptr;
        SetDeviceLatency();
    }

    IDXGISwapChain* const swapChain = Renderer != nullptr ? SwapChainOf(*Renderer) : nullptr;

    if (swapChain == SwapChain)
    {
        return;
    }

    ForgetSwapChain();
    SwapChain = swapChain;
    PauseLogged = false;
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

bool MCSdlDirect3D::State::SetDeviceLatency()
{
    ComPtr<IDXGIDevice1> dxgi;
    return Device != nullptr && SUCCEEDED(Device.As(&dxgi)) && SUCCEEDED(dxgi->SetMaximumFrameLatency(Frames));
}

void MCSdlDirect3D::State::ForgetSwapChain()
{
    if (Waitable != nullptr)
    {
        CloseHandle(Waitable);
        Waitable = nullptr;
    }

    SwapChain = nullptr;
}

bool SDLCALL MCSdlDirect3D::State::Watch(void* state, SDL_Event* event)
{
    auto& self = *static_cast<State*>(state);

    if ((event->type == SDL_EVENT_RENDER_DEVICE_RESET || event->type == SDL_EVENT_RENDER_DEVICE_LOST) &&
        event->render.windowID == self.Window)
    {
        (event->type == SDL_EVENT_RENDER_DEVICE_LOST ? self.Lost : self.Reset).store(true, std::memory_order_relaxed);
    }

    return true;
}

MCSdlDirect3D::MCSdlDirect3D(SDL_Renderer& renderer) : _State(std::make_unique<State>())
{
    _State->Renderer = &renderer;

    ID3D11Device* const device = DeviceOf(renderer);

    if (device == nullptr)
    {
        return;
    }

    _State->Device = device;

    if (SDL_Window* const window = SDL_GetRenderWindow(&renderer); window != nullptr)
    {
        _State->Window = SDL_GetWindowID(window);
        _State->Watching = SDL_AddEventWatch(State::Watch, _State.get());
    }

    if (!_State->Watching)
    {
        SDL_Log("MCSdlDirect3D: no watch on SDL's events (%s); frames aren't paced by the swap chain's waitable",
                SDL_GetError());
        _State->Lost.store(true, std::memory_order_relaxed);
    }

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

bool MCSdlDirect3D::DeviceGone()
{
    // The device as SDL has it now (one made after a reset read anew); one SDL couldn't make again isn't asked for.
    _State->ReadSwapChain();
    return !_State->Lost.load(std::memory_order_relaxed) && _State->Device != nullptr &&
           FAILED(_State->Device->GetDeviceRemovedReason());
}

bool MCSdlDirect3D::SetFrameLatency(uint32_t frames)
{
    State& state = *_State;
    state.ReadSwapChain();
    const uint32_t was = state.Frames;
    state.Frames = frames;

    // A waitable swap chain keeps its own latency (the device's isn't its).
    if (state.Waitable != nullptr)
    {
        ComPtr<IDXGISwapChain2> waitable;

        if (FAILED(state.SwapChain->QueryInterface(IID_PPV_ARGS(&waitable))) ||
            FAILED(waitable->SetMaximumFrameLatency(frames)))
        {
            state.Frames = was;
            return false;
        }

        if (frames < was)
        {
            state.Waits.Lowered(was - frames);
        }
        else if (frames > was)
        {
            state.Waits.Raised(frames - was);
        }

        return true;
    }

    return state.SetDeviceLatency();
}

void MCSdlDirect3D::SetVSync(bool on)
{
    State& state = *_State;

    if (on == state.VSync)
    {
        return;
    }

    state.VSync = on;

    // Frames shown without vsync weren't waited for: the waitable's count is out of step until drained.
    if (on && state.ShownWithoutVSync)
    {
        state.ShownWithoutVSync = false;
        state.ReadSwapChain();

        if (state.Waitable != nullptr)
        {
            state.Waits.Unsynced();
        }
    }
}

bool MCSdlDirect3D::ScreenDue()
{
    State& state = *_State;

    if (!state.VSync)
    {
        return false;
    }

    state.ReadSwapChain();
    return state.Waitable != nullptr && state.Waits.WaitDue(SDL_GetTicksNS());
}

bool MCSdlDirect3D::WaitForScreen()
{
    if (!ScreenDue())
    {
        return false;
    }

    State& state = *_State;
    const bool wasPaused = state.Waits.Paused();
    const uint64_t nowNs = SDL_GetTicksNS();
    const bool drain = state.Waits.DrainDue(nowNs);
    // The game's thread waits here, so no frame is shown meanwhile: a drain ends with none left in the queue.
    const uint32_t came = state.Waits.WaitForScreen([&state](std::chrono::milliseconds longest)
                                                    { return WaitFor(state.Waitable, longest); }, state.Frames, nowNs);

    if (wasPaused && !state.Waits.Paused() && state.PauseLogged)
    {
        state.PauseLogged = false;
        SDL_Log("MCSdlDirect3D: the screen's waitable drained (%u counts); frames are paced by it again",
                static_cast<unsigned>(came));
    }
    else if (state.Waits.Paused() && !state.PauseLogged)
    {
        state.PauseLogged = true;
        SDL_Log(
            "MCSdlDirect3D: the screen's frame latency waitable didn't come in %lld ms; its waits paused until it's "
            "drained",
            static_cast<long long>(MCScreenWaits::WaitLongest.count()));
    }

    return !drain && came > 0 && !state.Waits.Paused();
}

void MCSdlDirect3D::Presented()
{
    State& state = *_State;
    state.PresentedNs.store(SDL_GetTicksNS(), std::memory_order_relaxed);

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

auto MCSdlDirect3D::SystemMessage(uint32_t result) -> std::string
{
    // As SDL's WIN_SetErrorFromHRESULT: the system's message in its language, to the end of its first line, in UTF-8.
    std::array<wchar_t, MostMessage> buffer{};
    const DWORD length = FormatMessageW(FORMAT_MESSAGE_FROM_SYSTEM, nullptr, result, 0, buffer.data(),
                                        static_cast<DWORD>(buffer.size()), nullptr);
    std::wstring_view message(buffer.data(), std::min<size_t>(length, buffer.size()));
    message = message.substr(0, message.find(L'\r'));

    if (message.empty())
    {
        return {};
    }

    const int bytes =
        WideCharToMultiByte(CP_UTF8, 0, message.data(), static_cast<int>(message.size()), nullptr, 0, nullptr, nullptr);
    std::string text(static_cast<size_t>(std::max(bytes, 0)), '\0');
    WideCharToMultiByte(CP_UTF8, 0, message.data(), static_cast<int>(message.size()), text.data(), bytes, nullptr,
                        nullptr);
    return text;
}

auto MCSdlDirect3D::ResultOf(std::string_view sdlError) -> std::optional<uint32_t>
{
    // SDL's "<the call>: <the system's message>": the message after the call's name.
    constexpr std::string_view separator = ": ";

    for (const uint32_t result : RendererResults)
    {
        const std::string message = SystemMessage(result);

        if (!message.empty() && sdlError.ends_with(message) &&
            sdlError.substr(0, sdlError.size() - message.size()).ends_with(separator))
        {
            return result;
        }
    }

    return std::nullopt;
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

bool MCSdlDirect3D::DeviceGone()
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

bool MCSdlDirect3D::ScreenDue()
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

auto MCSdlDirect3D::SystemMessage(uint32_t) -> std::string
{
    return {};
}

auto MCSdlDirect3D::ResultOf(std::string_view) -> std::optional<uint32_t>
{
    return std::nullopt;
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
