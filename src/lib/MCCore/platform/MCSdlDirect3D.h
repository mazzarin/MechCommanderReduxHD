#pragma once

#include <chrono>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <utility>

struct SDL_Renderer;

/// <summary>
/// Port-only: the waits on the screen's frame latency waitable (DXGI's, on SDL's Direct3D 11 swap chain made with
/// <see cref="MCSdlDirect3D::WaitableHint"/>) that keep the frames queued for the screen to the frames it may queue
/// (its latency). The waitable counts like a semaphore: a new swap chain's starts at its latency, it gains one as each
/// frame shown leaves the queue, raising the latency adds to it and lowering it doesn't take away (DXGI's, as DXVK
/// copies it). So each frame shown is waited for once, before the next frame's input is read or, with no input read
/// between (a load's pictures), before the next is shown; lowering the latency is waited for once a frame lowered.
/// A wait that times out (a frame leaves the queue within a refresh or two, or once a screen Windows held still moves
/// again: <see cref="WaitLongest"/>) is given a little longer at the next one: if the counts due come then, the waits go
/// on as if none had timed out. If not, the count is out of step (a frame counted that never reached this swap chain)
/// or the screen holds a frame longer still: the waits start again from the count spent and no frame queued. After
/// frames shown unwaited, the waitable is first drained: waited on until no count comes for several refreshes (DXGI
/// gives the count back for a frame it never shows too, as DXVK's copy notes). Where the waits started again on nothing
/// and none has come since (a screen taking no frames), the drain first looks without waiting, and if it finds nothing
/// too it stays paused; it, and a drain that doesn't end empty, is tried again every <see cref="RetryEvery"/>. So a
/// screen that takes no frames costs a few waits, then none.
/// </summary>
class MCScreenWaits
{
public:
    /// <summary>How a wait on the waitable ended: one that failed is paused for as one timed out, but isn't counted as one.</summary>
    enum class MCEnd : uint8_t
    {
        Came,
        TimedOut,
        Failed,
    };

    /// <summary>One wait on the waitable, at most <c>longest</c>.</summary>
    using Wait = std::function<MCEnd(std::chrono::milliseconds longest)>;

    /// <summary>A new swap chain's waitable: its count the latency, no frame queued; a wait due before its first frame.</summary>
    void Begin();
    /// <summary>Frames were shown without being waited for (vsync off): the waitable is drained before the next wait.</summary>
    void Unsynced();
    /// <summary>A frame was handed to the screen.</summary>
    void Presented();
    /// <summary>The latency lowered by <paramref name="frames"/>: as many waits more, as DXGI's count keeps them.</summary>
    void Lowered(uint32_t frames);
    /// <summary>
    /// The latency raised by <paramref name="frames"/>: DXGI's count gains as many, which aren't the screen taking frames
    /// (a drain or a wait that comes on them doesn't show a screen that took none takes frames again).
    /// </summary>
    void Raised(uint32_t frames);

    /// <summary>Whether a wait, or a drain, is due at <paramref name="nowNs"/> (SDL_GetTicksNS).</summary>
    bool WaitDue(uint64_t nowNs) const;
    /// <summary>
    /// Waits for the screen at <paramref name="nowNs"/> through <paramref name="wait"/>, at a latency of
    /// <paramref name="frames"/>: drains the waitable if a drain is due, otherwise runs the waits due (one that times
    /// out pauses them). How many waits came.
    /// </summary>
    uint32_t WaitForScreen(const Wait& wait, uint32_t frames, uint64_t nowNs);

    /// <summary>The waits due before the next frame is shown (none or fewer: as many frames shown unwaited).</summary>
    int32_t Due() const { return _Due; }
    /// <summary>Whether the waits are paused until the waitable is drained.</summary>
    bool Paused() const { return _Paused; }
    /// <summary>Whether a drain is due at <paramref name="nowNs"/>.</summary>
    bool DrainDue(uint64_t nowNs) const { return _Paused && nowNs >= _RetryNs; }
    /// <summary>
    /// The waits for a frame that timed out since this was last asked (Redux HD: for the reports' freezes): not a
    /// drain's last wait, which ends it by timing out.
    /// </summary>
    uint32_t TakeTimeouts() { return std::exchange(_Timeouts, 0); }

    /// <summary>
    /// The longest one wait for the screen lasts. A frame leaves the queue within a refresh or two, unless Windows
    /// holds the screen still: for some 160 ms, 1,246 times in 27 battles, on the PC that met it most (27 Dec's
    /// reports), and on another for more than 200.
    /// </summary>
    static constexpr std::chrono::milliseconds WaitLongest{250};
    /// <summary>
    /// The wait that ends a drain (no frame left to leave the queue: several refreshes), and how much longer the counts
    /// due are given after a wait that timed out.
    /// </summary>
    static constexpr std::chrono::milliseconds DrainWait{100};
    /// <summary>The most counts one drain spends (a long run with vsync off may have built up many).</summary>
    static constexpr uint32_t DrainMost = 1 << 16;
    /// <summary>How long after a drain that didn't start the waits again the waitable is drained again (ns).</summary>
    static constexpr uint64_t RetryEvery = 1'000'000'000;

private:
    uint32_t Run(const Wait& wait, uint64_t nowNs);
    uint32_t TakeDue(const Wait& wait, std::chrono::milliseconds longest, MCEnd& end);
    uint32_t Drain(const Wait& wait, uint32_t frames, uint64_t nowNs);

    int32_t _Due = 0;
    bool _Paused = false;
    /// <summary>Paused by a wait that didn't come, the counts due not waited for again yet.</summary>
    bool _Late = false;
    /// <summary>The waits started again by a drain that found nothing, and no wait has come since.</summary>
    bool _Unproven = false;
    /// <summary>Counts a raised latency added that no wait or drain has spent yet.</summary>
    uint32_t _RaisedCounts = 0;
    /// <summary>When a paused waitable is next drained (SDL_GetTicksNS).</summary>
    uint64_t _RetryNs = 0;
    /// <summary>The waits that timed out since last taken (<see cref="TakeTimeouts"/>).</summary>
    uint32_t _Timeouts = 0;
};

/// <summary>
/// Port-only, Windows: what the software renderer asks of SDL's Direct3D 11 renderer beyond SDL's own calls, through
/// the device SDL gives out: how many frames the screen may queue (<see cref="MCFrameQueuePacing"/>), and the graphics
/// chip kept awake while the game's thread works for long without showing a frame (a mission's load, a long frame).
/// Windows 10 may suspend an Intel chip given no work for some 47 ms (17 Dec; 107-137 ms on 20 Dec), and a frame shown
/// then waits about half a second for it to wake (HISTORY, 17 and 20 Dec); a thread of its own gives the chip a little
/// work on a device of its own, on SDL's adapter, once no frame has been shown for <see cref="KeepAwakeAfter"/> and
/// every <see cref="KeepAwakeEvery"/> after (for at most <see cref="KeepAwakeLongest"/>), and otherwise sleeps: frames
/// shown at 30 a second or more seldom give it work (one that runs late may). The work is a 1x1 picture cleared to the
/// other of two colours, copied out and fenced: a clear to the same colour, flushed, gave the HP's Intel chip no work at
/// all, and these together did (traced, 20 Dec). On another of SDL's renderers, or elsewhere, it does nothing.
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

    /// <summary>
    /// Whether SDL's device was removed (its driver restarted) and SDL hasn't made another yet: it does as it next shows
    /// a frame (SDL_RenderPresent), everything asked of the device failing until then.
    /// </summary>
    bool DeviceGone();

    /// <summary>Lets the screen queue up to <paramref name="frames"/> frames; whether Direct3D took it.</summary>
    bool SetFrameLatency(uint32_t frames);

    /// <summary>Vsync on or off: the screen is waited for only with it on (off, a frame is shown as soon as it's made).</summary>
    void SetVSync(bool on);

    /// <summary>Whether a wait for the screen is due now (vsync on, SDL's swap chain a waitable one).</summary>
    bool ScreenDue();

    /// <summary>
    /// Before the next frame's input is read, or before a frame is shown with no input read since the last: waits until
    /// the screen can take another frame (the waits due, <see cref="MCScreenWaits"/>); whether the screen took a frame
    /// (a wait came: not a drain, a time-out or none due). SDL's swap chain has three buffers and a frame latency waitable
    /// (<see cref="WaitableHint"/>), as with SDL's two a frame that misses the compositor's refresh holds up the next too
    /// (20 Dec, the HP laptop: the menus at 51 frames a second, 19% late; battle 12% late); these waits keep the third
    /// buffer from letting frames queue ahead of the screen, so the input is no older when its frame is shown.
    /// </summary>
    bool WaitForScreen();

    /// <summary>
    /// The waits for the screen that timed out since this was last asked (<see cref="MCScreenWaits::TakeTimeouts"/>);
    /// none without a waitable to wait on (another of SDL's renderers, a swap chain made without one).
    /// </summary>
    std::optional<uint32_t> TakeTimeouts();

    /// <summary>A frame was handed to the screen just now.</summary>
    void Presented();

    /// <summary>How many times the chip was given work since the last call.</summary>
    uint32_t TakeWakes();

    /// <summary>
    /// How long without a frame shown before the chip is given work: past a frame at 30 a second (33 ms), short of the
    /// 47 ms after which the chip was seen suspended.
    /// </summary>
    static constexpr std::chrono::milliseconds KeepAwakeAfter{35};
    /// <summary>How often the chip is given work after that, while still no frame is shown.</summary>
    static constexpr std::chrono::milliseconds KeepAwakeEvery{20};
    /// <summary>How long without a frame shown the chip is kept awake at most (a game stopped, its window gone).</summary>
    static constexpr std::chrono::seconds KeepAwakeLongest{10};
    /// <summary>
    /// The SDL hint (the game's patch to SDL: tools/vendor/README.md) that gives SDL's Direct3D 11 swap chain three
    /// buffers and a frame latency waitable; set before SDL makes the renderer.
    /// </summary>
    static constexpr const char* WaitableHint = "SDL_RENDER_DIRECT3D11_FRAME_LATENCY_WAITABLE";

    /// <summary>
    /// When the chip's next work is due (SDL_GetTicksNS's clock), from when a frame was last shown (0: none yet) and the
    /// chip last given work: none while there's nothing to keep awake (no frame shown yet, or none for
    /// <see cref="KeepAwakeLongest"/>). Frames shown at least every <see cref="KeepAwakeAfter"/> keep it from coming.
    /// </summary>
    static std::optional<uint64_t> KeepAwakeDue(uint64_t shownNs, uint64_t wokeNs, uint64_t nowNs);

private:
    struct State;
    std::unique_ptr<State> _State;
};
