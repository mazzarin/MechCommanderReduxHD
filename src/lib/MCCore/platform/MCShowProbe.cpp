// A probe's, never merged. Built without the precompiled header on Windows (MCCore.vcxproj): Direct3D's headers come with
// windows.h, which must not meet the game's Win32 stand-ins.

#include "platform/MCShowProbe.h"

#include <algorithm>
#include <array>
#include <cstdlib>
#include <format>
#include <utility>

#include <SDL3/SDL.h>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <d3d9.h>

#ifndef D3DPRESENT_FORCEIMMEDIATE
#define D3DPRESENT_FORCEIMMEDIATE 0x00000100L
#endif
#endif

namespace
{
    int Number(const char* name, int otherwise)
    {
        const char* const value = SDL_getenv(name);
        return value != nullptr && *value != '\0' ? SDL_atoi(value) : otherwise;
    }
}

const MCShowProbe::MCAsked& MCShowProbe::Asked()
{
    static const MCAsked asked{.OldHold = Number("MC_SHOW_OLD_HOLD", 0) != 0,
                               .Split = Number("MC_SHOW_SPLIT", 0) != 0,
                               .NoWait = Number("MC_SHOW_NOWAIT", 0) != 0,
                               .Ex = Number("MC_SHOW_EX", 0) != 0,
                               .Queue = Number("MC_SHOW_QUEUE", 0) != 0,
                               .Class = Number("MC_SHOW_CLASS", -1),
                               .Priority = std::clamp(Number("MC_SHOW_PRIORITY", 0), -7, 7),
                               .Latency = std::clamp(Number("MC_SHOW_LATENCY", 0), 0, 16),
                               .Flip = std::clamp(Number("MC_SHOW_FLIP", 0), 0, 4),
                               .Textures = std::clamp(Number("MC_SHOW_TEXTURES", 1), 1, 4)};
    return asked;
}

void MCShowProbe::BeforeRenderer()
{
    if (Asked().Ex)
    {
        SDL_SetHint(SDL_HINT_WINDOWS_USE_D3D9EX, "1");
    }
}

#ifdef _WIN32

namespace
{
    /// <summary>A COM pointer, let go of at its end.</summary>
    template <typename T> struct MCHeld
    {
        MCHeld() = default;
        MCHeld(const MCHeld&) = delete;
        MCHeld& operator=(const MCHeld&) = delete;
        ~MCHeld() { Reset(); }

        void Reset()
        {
            if (Pointer != nullptr)
            {
                std::exchange(Pointer, nullptr)->Release();
            }
        }

        /// <summary>For a call that gives one, what was held let go of first.</summary>
        T** Give()
        {
            Reset();
            return &Pointer;
        }

        T* Pointer = nullptr;
    };

    /// <summary>The milliseconds since the last call (or the start).</summary>
    struct MCLap
    {
        double Ms()
        {
            constexpr double NsPerMs = 1e6;
            const uint64_t nowNs = SDL_GetTicksNS();
            return static_cast<double>(nowNs - std::exchange(FromNs, nowNs)) / NsPerMs;
        }

        uint64_t FromNs = SDL_GetTicksNS();
    };

    std::string Said(HRESULT result)
    {
        return SUCCEEDED(result) ? std::string("yes") : std::format("refused, 0x{:08x}", static_cast<unsigned>(result));
    }

    /// <summary>The process's class on the graphics chip (gdi32's D3DKMTSetProcessSchedulingPriorityClass).</summary>
    std::string SetClass(int wanted)
    {
        using SetPriority = LONG(APIENTRY*)(HANDLE, int);
        const HMODULE gdi = GetModuleHandleW(L"gdi32.dll");
        // GetProcAddress gives every function as one type; its own is d3dkmthk.h's, a driver kit's header.
        const auto set = gdi != nullptr ? reinterpret_cast<SetPriority>(reinterpret_cast<void*>(
                                              GetProcAddress(gdi, "D3DKMTSetProcessSchedulingPriorityClass")))
                                        : nullptr;
        return set != nullptr ? Said(static_cast<HRESULT>(set(GetCurrentProcess(), wanted)))
                              : std::string("no such call");
    }
}

struct MCShowProbe::MCState
{
    IDirect3DDevice9* Device = nullptr;
    MCHeld<IDirect3DDevice9Ex> Ex;
    /// <summary>The flip model's own chain, and the size it was made for.</summary>
    MCHeld<IDirect3DSwapChain9> Flip;
    UINT Width = 0;
    UINT Height = 0;
    bool FlipFailed = false;
    /// <summary>A mark after each of the last frames' draws, for whether the chip has got there.</summary>
    static constexpr size_t Marks = 8;
    std::array<MCHeld<IDirect3DQuery9>, Marks> Mark;
    std::array<bool, Marks> Pending{};
    size_t NextMark = 0;

    /// <summary>How many of the frames marked the chip hasn't finished, and this one marked.</summary>
    int MarkFrame()
    {
        int behind = 0;

        for (size_t i = 0; i < Marks; ++i)
        {
            BOOL done = FALSE;
            // No flush: asked of what has been sent already.
            Pending[i] = Pending[i] && Mark[i].Pointer->GetData(&done, sizeof(done), 0) == S_FALSE;
            behind += Pending[i] ? 1 : 0;
        }

        if (!Pending[NextMark])
        {
            if (Mark[NextMark].Pointer == nullptr)
            {
                Device->CreateQuery(D3DQUERYTYPE_EVENT, Mark[NextMark].Give());
            }

            if (Mark[NextMark].Pointer != nullptr)
            {
                Pending[NextMark] = SUCCEEDED(Mark[NextMark].Pointer->Issue(D3DISSUE_END));
            }

            NextMark = (NextMark + 1) % Marks;
        }

        return behind;
    }

    /// <summary>The flip model's chain made for a back buffer of <paramref name="size"/> if it isn't yet; whether it's there.</summary>
    bool MakeFlip(const D3DSURFACE_DESC& size)
    {
        if (Flip.Pointer != nullptr && size.Width == Width && size.Height == Height)
        {
            return true;
        }

        D3DDEVICE_CREATION_PARAMETERS made{};
        Device->GetCreationParameters(&made);
        D3DPRESENT_PARAMETERS wanted{};
        wanted.BackBufferWidth = size.Width;
        wanted.BackBufferHeight = size.Height;
        wanted.BackBufferFormat = size.Format;
        wanted.BackBufferCount = static_cast<UINT>(Asked().Flip);
        wanted.SwapEffect = D3DSWAPEFFECT_FLIPEX;
        wanted.hDeviceWindow = made.hFocusWindow;
        wanted.Windowed = TRUE;
        wanted.PresentationInterval = Asked().Queue ? D3DPRESENT_INTERVAL_ONE : D3DPRESENT_INTERVAL_IMMEDIATE;
        const HRESULT result = Device->CreateAdditionalSwapChain(&wanted, Flip.Give());
        SDL_Log("MCShowProbe: the flip model's chain, %ux%u: %s", static_cast<unsigned>(size.Width),
                static_cast<unsigned>(size.Height), Said(result).c_str());
        FlipFailed = FAILED(result);
        Width = size.Width;
        Height = size.Height;
        return !FlipFailed;
    }

    /// <summary>The frame copied to the flip model's chain and shown by it.</summary>
    HRESULT ShowFlipped(IDirect3DSurface9& drawn)
    {
        MCHeld<IDirect3DSurface9> back;

        if (const HRESULT result = Flip.Pointer->GetBackBuffer(0, D3DBACKBUFFER_TYPE_MONO, back.Give()); FAILED(result))
        {
            return result;
        }

        if (const HRESULT result = Device->StretchRect(&drawn, nullptr, back.Pointer, nullptr, D3DTEXF_NONE);
            FAILED(result))
        {
            return result;
        }

        const DWORD flags = (Asked().Queue ? DWORD{0} : static_cast<DWORD>(D3DPRESENT_FORCEIMMEDIATE)) |
                            (Asked().NoWait ? static_cast<DWORD>(D3DPRESENT_DONOTWAIT) : DWORD{0});
        return Flip.Pointer->Present(nullptr, nullptr, nullptr, nullptr, flags);
    }
};

MCShowProbe::MCShowProbe(SDL_Renderer& renderer) : _Renderer(renderer), _State(std::make_unique<MCState>())
{
    const MCAsked& asked = Asked();
    _State->Device = static_cast<IDirect3DDevice9*>(
        SDL_GetPointerProperty(SDL_GetRendererProperties(&renderer), SDL_PROP_RENDERER_D3D9_DEVICE_POINTER, nullptr));
    _Taken =
        std::format("probe: shown by {}, hold {}, split {}, no wait {}, textures {}", SDL_GetRendererName(&renderer),
                    asked.OldHold ? "80%" : "in step", asked.Split, asked.NoWait, asked.Textures);

    if (asked.Class >= 0)
    {
        _Taken += std::format(", class {}: {}", asked.Class, SetClass(asked.Class));
    }

    if (_State->Device != nullptr)
    {
        const HRESULT ex =
            _State->Device->QueryInterface(__uuidof(IDirect3DDevice9Ex), reinterpret_cast<void**>(_State->Ex.Give()));
        _Taken += std::format(", Ex: {}", Said(ex));

        if (IDirect3DDevice9Ex* const device = _State->Ex.Pointer; device != nullptr)
        {
            if (asked.Priority != 0)
            {
                _Taken += std::format(", priority {}: {}", asked.Priority,
                                      Said(device->SetGPUThreadPriority(asked.Priority)));
            }

            if (asked.Latency != 0)
            {
                _Taken += std::format(", latency {}: {}", asked.Latency,
                                      Said(device->SetMaximumFrameLatency(static_cast<UINT>(asked.Latency))));
            }

            if (asked.Flip != 0)
            {
                _Taken += std::format(", flip model of {}{}", asked.Flip, asked.Queue ? ", queued" : "");
            }
        }
    }

    SDL_Log("MCShowProbe: %s", _Taken.c_str());
}

MCShowProbe::~MCShowProbe() = default;

void MCShowProbe::LetGo()
{
    _State->Flip.Reset();
    _State->Pending.fill(false);

    for (MCHeld<IDirect3DQuery9>& mark : _State->Mark)
    {
        mark.Reset();
    }
}

MCShowProbe::MCShown MCShowProbe::Show()
{
    _Took = {};
    MCState& state = *_State;
    const MCAsked& asked = Asked();
    const bool flips = asked.Flip != 0 && state.Ex.Pointer != nullptr && !state.FlipFailed;
    const auto bySdl = [this] { return SDL_RenderPresent(&_Renderer) ? MCShown::Shown : MCShown::Failed; };

    if (state.Device == nullptr || !(asked.Split || asked.NoWait || flips))
    {
        return bySdl();
    }

    // SDL's own steps (SDL_RenderPresent, D3D_RenderPresent): its queue run, which leaves the scene open; the scene ended,
    // the device asked after, the show. The scene is begun again after, as SDL takes it to be.
    if (!SDL_FlushRenderer(&_Renderer))
    {
        return bySdl();
    }

    _Took.Behind = state.MarkFrame();
    MCLap lap;

    if (state.Device->TestCooperativeLevel() != D3D_OK)
    {
        return bySdl();
    }

    _Took.LevelMs = lap.Ms();
    const bool scene = SUCCEEDED(state.Device->EndScene());
    _Took.SceneMs = lap.Ms();
    HRESULT result = E_FAIL;

    {
        MCHeld<IDirect3DSurface9> drawn;
        D3DSURFACE_DESC size{};

        if (flips && SUCCEEDED(state.Device->GetRenderTarget(0, drawn.Give())) &&
            SUCCEEDED(drawn.Pointer->GetDesc(&size)) && state.MakeFlip(size))
        {
            result = state.ShowFlipped(*drawn.Pointer);
        }
        else
        {
            MCHeld<IDirect3DSwapChain9> chain;
            result = state.Device->GetSwapChain(0, chain.Give());

            if (SUCCEEDED(result))
            {
                result = chain.Pointer->Present(nullptr, nullptr, nullptr, nullptr,
                                                asked.NoWait ? static_cast<DWORD>(D3DPRESENT_DONOTWAIT) : DWORD{0});
            }
        }
    }

    _Took.PresentMs = lap.Ms();

    if (scene)
    {
        state.Device->BeginScene();
    }

    if (result == D3DERR_WASSTILLDRAWING)
    {
        return MCShown::Refused;
    }

    if (FAILED(result))
    {
        SDL_Log("MCShowProbe: the show failed (%s); SDL's own from now on", Said(result).c_str());
        state.Device = nullptr;
        return bySdl();
    }

    return MCShown::Shown;
}

#else

struct MCShowProbe::MCState
{
};

MCShowProbe::MCShowProbe(SDL_Renderer& renderer) : _Renderer(renderer), _Taken("probe: not on this system")
{
}

MCShowProbe::~MCShowProbe() = default;

void MCShowProbe::LetGo()
{
}

MCShowProbe::MCShown MCShowProbe::Show()
{
    return SDL_RenderPresent(&_Renderer) ? MCShown::Shown : MCShown::Failed;
}

#endif
