#pragma once

#include <cstdint>
#include <memory>
#include <string>

struct SDL_Renderer;

/// <summary>
/// A probe's, never merged: ways of handing SDL's Direct3D 9 renderer's frame to Windows that may keep the game from waiting
/// in it, each by its own environment variable, so one build compares them in turns; without any, frames are shown as ever.
/// <list type="bullet">
/// <item><c>MC_SHOW_OLD_HOLD=1</c>: the frames held to 80% of a refresh, as in 0.9.6.</item>
/// <item><c>MC_SHOW_SPLIT=1</c>: the same calls as SDL's, made here, each timed, and how many earlier frames the graphics
/// chip hasn't finished as the show starts (<see cref="MCTook"/>, in the frame log for a show that waits).</item>
/// <item><c>MC_SHOW_NOWAIT=1</c>: a show that would wait for the chip is given up, the next frame's tried (D3DPRESENT_DONOTWAIT;
/// "shows refused").</item>
/// <item><c>MC_SHOW_CLASS=3</c> (above normal; 4 is high, which asks for an administrator): the process's share of the chip.</item>
/// <item><c>MC_SHOW_EX=1</c>: a Direct3D 9Ex device (SDL's own hint), which the rest need: <c>MC_SHOW_PRIORITY=7</c> (-7 to 7:
/// the device's turn on the chip), <c>MC_SHOW_LATENCY=1</c> (1 to 16 frames queued; 3 without it),
/// <c>MC_SHOW_FLIP=2</c> (the flip model with so many back buffers), <c>MC_SHOW_QUEUE=1</c> (with it: its frames queued, one a
/// refresh, not the newest at once).</item>
/// <item><c>MC_SHOW_TEXTURES=2</c>: so many pictures in turn for the uploads, as cnc-ddraw has (MCSdlPresenter::Upload).</item>
/// <item><c>SDL_RENDER_DRIVER=software</c> is SDL's own: the frame copied into the window by the processor (GDI's BitBlt), the
/// chip not asked for anything.</item>
/// </list>
/// </summary>
class MCShowProbe
{
public:
    /// <summary>What became of a frame.</summary>
    enum class MCShown : uint8_t
    {
        Shown,
        Refused,
        Failed,
    };

    /// <summary>What the environment asks for.</summary>
    struct MCAsked
    {
        bool OldHold = false;
        bool Split = false;
        bool NoWait = false;
        bool Ex = false;
        bool Queue = false;
        int Class = -1;
        int Priority = 0;
        int Latency = 0;
        int Flip = 0;
        int Textures = 1;
    };

    /// <summary>The last show's calls (ms), and the earlier frames the graphics chip hadn't finished as it started.</summary>
    struct MCTook
    {
        double SceneMs = 0.0;
        double LevelMs = 0.0;
        double PresentMs = 0.0;
        int Behind = 0;
    };

    static const MCAsked& Asked();

    /// <summary>Before SDL's renderer is made: its hint for a Direct3D 9Ex device.</summary>
    static void BeforeRenderer();

    explicit MCShowProbe(SDL_Renderer& renderer);
    ~MCShowProbe();
    MCShowProbe(const MCShowProbe&) = delete;
    MCShowProbe& operator=(const MCShowProbe&) = delete;

    /// <summary>Shows what the renderer has drawn.</summary>
    MCShown Show();

    /// <summary>Before SDL resets the device (vsync turned on or off): what's held of it let go of, or it refuses.</summary>
    void LetGo();

    /// <summary>Of the last show, when it was made here and not by SDL.</summary>
    const MCTook& Took() const { return _Took; }

    /// <summary>What's asked for and what Windows took of it.</summary>
    const std::string& Taken() const { return _Taken; }

private:
    struct MCState;

    SDL_Renderer& _Renderer;
    std::unique_ptr<MCState> _State;
    MCTook _Took;
    std::string _Taken;
};
