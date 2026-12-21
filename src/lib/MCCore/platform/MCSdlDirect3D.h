#pragma once

#include <chrono>
#include <cstdint>
#include <functional>
#include <memory>

struct SDL_Renderer;

/// <summary>
/// Port-only: the waits on the screen's frame latency waitable (DXGI's, on SDL's Direct3D 11 swap chain made with
/// <see cref="MCSdlDirect3D::WaitableHint"/>) that keep the frames queued for the screen to the frames it may queue
/// (its latency). The waitable counts like a semaphore: a new swap chain's starts at its latency, it gains one as each
/// frame shown leaves the queue, raising the latency adds to it and lowering it doesn't take away (DXGI's, as DXVK
/// copies it). So each frame shown is waited for once, before the next frame's input is read or, with no input read
/// between (a load's pictures), before the next is shown; lowering the latency is waited for once a frame lowered.
/// A wait that times out stays due; <see cref="TimeoutsToPause"/> in a row (the screen taking no frames) pause the
/// waits, and from then on, every <see cref="RetryEvery"/>, the waitable is drained (<see cref="DrainDue"/>): once it
/// gives a count back, the waits start again from its count spent and no frame queued.
/// </summary>
class MCScreenWaits
{
public:
    /// <summary>A new swap chain's waitable: its count the latency, no frame queued; a wait due before its first frame.</summary>
    void Begin();
    /// <summary>Frames were shown without being waited for (vsync off): the waitable is drained before the next wait.</summary>
    void Unsynced();
    /// <summary>A frame was handed to the screen.</summary>
    void Presented();
    /// <summary>The latency lowered by <paramref name="frames"/>: as many waits more, as DXGI's count keeps them.</summary>
    void Lowered(uint32_t frames);
    /// <summary>
    /// Runs the waits due through <paramref name="wait"/> (whether the waitable came within its time), stopping at one
    /// that timed out, which stays due (<see cref="TimeoutsToPause"/> in a row pause the waits at
    /// <paramref name="nowNs"/>); how many came.
    /// </summary>
    uint32_t Run(const std::function<bool()>& wait, uint64_t nowNs);
    /// <summary>Whether the waitable is to be drained now (paused or unsynced, and its retry come).</summary>
    bool DrainDue(uint64_t nowNs) const { return _Paused && nowNs >= _RetryNs; }
    /// <summary>
    /// The waitable drained at <paramref name="nowNs"/>, its <paramref name="came"/> counts spent with no frame left to
    /// leave the queue: with any, the waits start again at a latency of <paramref name="frames"/> (the next frames - 1
    /// frames shown unwaited, the count built back up); with none, the screen still isn't taking frames, tried again
    /// after <see cref="RetryEvery"/>. Whether they started again.
    /// </summary>
    bool Drained(uint32_t came, uint32_t frames, uint64_t nowNs);

    /// <summary>The waits due before the next frame is shown (none or fewer: as many frames shown unwaited).</summary>
    int32_t Due() const { return _Due; }
    /// <summary>Whether the waits are paused (time-outs, or unsynced) until a drain gives a count back.</summary>
    bool Paused() const { return _Paused; }

    /// <summary>Waits timed out in a row that pause the waits.</summary>
    static constexpr uint32_t TimeoutsToPause = 3;
    /// <summary>How often a paused waitable is drained, to see whether the screen takes frames again.</summary>
    static constexpr uint64_t RetryEvery = 1'000'000'000;

private:
    int32_t _Due = 0;
    uint32_t _TimeoutsInRow = 0;
    bool _Paused = false;
    /// <summary>When a paused waitable is next drained (SDL_GetTicksNS).</summary>
    uint64_t _RetryNs = 0;
};

/// <summary>
/// Port-only, Windows: what the software renderer asks of SDL's Direct3D 11 renderer beyond SDL's own calls, through
/// the device SDL gives out: how many frames the screen may queue (<see cref="MCFrameQueuePacing"/>), and the graphics
/// chip kept awake while the game's thread works for long without showing a frame (a mission's load, a long frame).
/// Windows 10 may suspend an Intel chip given no work for some 47 ms, and a frame shown then waits about half a second
/// for a timer to wake it (HISTORY, 17 Dec); a thread of its own gives the chip a 1x1 clear on a device of its own, on
/// SDL's adapter, every <see cref="KeepAwakeEvery"/> while no frame has been shown for that long (for at most
/// <see cref="KeepAwakeLongest"/>). On another of SDL's renderers, or elsewhere, it does nothing.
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

    /// <summary>Whether a wait for the screen is due now (vsync on, SDL's swap chain a waitable one).</summary>
    bool ScreenDue();

    /// <summary>
    /// Before the next frame's input is read, or before a frame is shown with no input read since the last: waits until
    /// the screen can take another frame (the waits due, <see cref="MCScreenWaits"/>); whether there was one to wait
    /// for. SDL's swap chain has three buffers and a frame latency waitable
    /// (<see cref="WaitableHint"/>), as with SDL's two a frame that misses the compositor's refresh holds up the next too
    /// (20 Dec, the HP laptop: the menus at 51 frames a second, 19% late; battle 12% late); these waits keep the third
    /// buffer from letting frames queue ahead of the screen, so the input is no older when its frame is shown.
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
    /// <summary>The wait that ends a drain of the waitable (no frame left to leave the queue).</summary>
    static constexpr std::chrono::milliseconds DrainWait{50};
    /// <summary>The most counts one drain spends (a long run with vsync off may have built up many).</summary>
    static constexpr uint32_t DrainMost = 1 << 16;

private:
    struct State;
    std::unique_ptr<State> _State;
};
