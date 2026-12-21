#pragma once

#include <chrono>
#include <cstdint>
#include <memory>
#include <optional>

struct SDL_Renderer;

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

    /// <summary>Lets the screen queue up to <paramref name="frames"/> frames; whether Direct3D took it.</summary>
    bool SetFrameLatency(uint32_t frames);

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
    /// When the chip's next work is due (SDL_GetTicksNS's clock), from when a frame was last shown (0: none yet) and the
    /// chip last given work: none while there's nothing to keep awake (no frame shown yet, or none for
    /// <see cref="KeepAwakeLongest"/>). Frames shown at least every <see cref="KeepAwakeAfter"/> keep it from coming.
    /// </summary>
    static std::optional<uint64_t> KeepAwakeDue(uint64_t shownNs, uint64_t wokeNs, uint64_t nowNs);

private:
    struct State;
    std::unique_ptr<State> _State;
};
