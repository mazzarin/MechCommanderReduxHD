#pragma once

#include <chrono>
#include <cstdint>
#include <functional>
#include <memory>

struct SDL_Renderer;

/// <summary>
/// Port-only: the waits on the screen's frame latency waitable (DXGI's, on SDL's Direct3D 11 swap chain made with
/// <see cref="MCSdlDirect3D::WaitableHint"/>) that keep the frames queued for the screen to the latency asked. The
/// waitable counts like a semaphore: it starts at the latency and gains one each time a frame leaves the queue for the
/// screen. So one wait is owed for each frame handed to the screen, done before the next frame's input is read, and one
/// for the count a new swap chain starts with. A wait that times out stays owed and is tried again next time;
/// <see cref="TimeoutsToStop"/> in a row stop the waits for that swap chain (the screen's present then holds the
/// frames, as without the waitable).
/// </summary>
class MCScreenWaits
{
public:
    /// <summary>A new swap chain's waitable: the wait for the count it starts with owed.</summary>
    void Begin();
    /// <summary>The waitable just drained (vsync back on): no frame queued, its count spent, nothing owed.</summary>
    void Drained();
    /// <summary>A frame was handed to the screen.</summary>
    void Presented();
    /// <summary>
    /// Runs the waits owed through <paramref name="wait"/> (whether the waitable came within its time), stopping at one
    /// that timed out; how many came.
    /// </summary>
    uint32_t Run(const std::function<bool()>& wait);

    /// <summary>The waits owed.</summary>
    uint32_t Owed() const { return _Owed; }
    /// <summary>Whether the waits stopped (their time-outs).</summary>
    bool Stopped() const { return _Stopped; }

    /// <summary>Waits timed out in a row that stop the waits.</summary>
    static constexpr uint32_t TimeoutsToStop = 3;

private:
    uint32_t _Owed = 0;
    uint32_t _TimeoutsInRow = 0;
    bool _Stopped = false;
};

/// <summary>
/// Port-only, Windows: what the software renderer asks of SDL's Direct3D 11 renderer beyond SDL's own calls, through
/// the device SDL gives out: how many frames the screen may queue (<see cref="MCFrameQueuePacing"/>), and the graphics
/// chip kept awake while the game's thread works for long without showing a frame (a mission's load, a long frame).
/// Windows 10 may suspend an Intel chip given no work for some 47 ms, and a frame shown then waits about half a second
/// for a timer to wake it (HISTORY, 17 Dec); a thread of its own gives the chip a 1x1 clear on a device of its own, on
/// SDL's adapter, every <see cref="KeepAwakeEvery"/> while no frame has been shown for that long (for at most
/// <see cref="KeepAwakeLongest"/>). And with vsync on, the next frame's input is read once the screen can take another
/// frame (<see cref="WaitForScreen"/>): SDL's swap chain has three buffers and a frame latency waitable
/// (<see cref="WaitableHint"/>), as with SDL's two a frame that misses the compositor's refresh holds up the next too
/// (20 Dec, the HP laptop: the menus at 51 frames a second, 19% late; battle 12% late), and the waits keep the third
/// buffer from letting frames queue ahead of the screen. On another of SDL's renderers, or elsewhere, it does nothing.
/// </summary>
class MCSdlDirect3D
{
public:
    explicit MCSdlDirect3D(SDL_Renderer& renderer);
    ~MCSdlDirect3D();
    MCSdlDirect3D(const MCSdlDirect3D&) = delete;
    MCSdlDirect3D& operator=(const MCSdlDirect3D&) = delete;

    /// <summary>Whether the renderer is SDL's Direct3D 11 one.</summary>
    bool Has() const;

    /// <summary>Lets the screen queue up to <paramref name="frames"/> frames; whether Direct3D took it.</summary>
    bool SetFrameLatency(uint32_t frames);

    /// <summary>Vsync on or off: the screen is waited for only with it on (off, a frame is shown as soon as it's made).</summary>
    void SetVSync(bool on);

    /// <summary>Whether a wait for the screen is owed now (vsync on, SDL's swap chain a waitable one).</summary>
    bool ScreenOwed();

    /// <summary>
    /// Before the next frame's input is read: waits until the screen can take another frame (the waits owed,
    /// <see cref="MCScreenWaits"/>); whether it waited.
    /// </summary>
    bool WaitForScreen();

    /// <summary>A frame was handed to the screen just now.</summary>
    void Presented();

    /// <summary>How many times the chip was given work since the last call.</summary>
    uint32_t TakeWakes();

    /// <summary>How long without a frame shown before the chip is given work, and how often then.</summary>
    static constexpr std::chrono::milliseconds KeepAwakeEvery{20};
    /// <summary>How long without a frame shown the chip is kept awake at most (a game stopped, its window gone).</summary>
    static constexpr std::chrono::seconds KeepAwakeLongest{10};
    /// <summary>
    /// The SDL hint (the game's patch to SDL: tools/vendor/README.md) that gives SDL's Direct3D 11 swap chain three
    /// buffers and a frame latency waitable; set before SDL makes the renderer.
    /// </summary>
    static constexpr const char* WaitableHint = "SDL_RENDER_DIRECT3D11_FRAME_LATENCY_WAITABLE";
    /// <summary>The longest one wait for the screen lasts (a frame leaves the queue within a refresh or two).</summary>
    static constexpr std::chrono::milliseconds ScreenWaitLongest{100};
    /// <summary>The wait that ends the drain of the waitable as vsync comes back on (no frame left to leave the queue).</summary>
    static constexpr std::chrono::milliseconds DrainWait{50};

private:
    struct State;
    std::unique_ptr<State> _State;
};
