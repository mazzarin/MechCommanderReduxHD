#pragma once

#include "platform/MCDrawRecorder.h"

/// <summary>
/// Port-only (Redux HD; the software renderer): the screen (the 1998 panels over the battle, its key showing the world)
/// kept from frame to frame, only what changed on it drawn again, as the hardware renderer keeps its surfaces
/// (MCVulkanRenderer::PlanKept). While one lives, the draws onto the screen are held back (<see cref="MCDrawRecorder"/>).
/// At its end the cells whose draws aren't the last frame's are drawn again, and only they are marked as changed, so the
/// window's picture is composited only there too (MCFrameComposer).
/// </summary>
/// <remarks>
/// <para>A cell's pixels follow from its draws alone once one of them fills it (the view's wipe to the key, every
/// frame): the draws and what they read the same as last frame's, so are its pixels. A cell nothing filled is drawn on as
/// it lies, every frame, and one drawn on since the last frame's end (a cursor, static) is drawn again.</para>
/// <para>A draw that can't be held, or a read of the screen, ends the holding back: the rest of the frame's draws are made
/// as they come, and the next frame's screen is drawn whole.</para>
/// <para>The op tables live on with the pixels whose ops name them (<see cref="NextFrame"/>). The game thread's
/// alone.</para>
/// </remarks>
class MCKeptScreen
{
public:
    /// <summary>
    /// Holds back the draws onto <paramref name="screen"/> until it ends; does nothing for none, a view, a screen the GPU
    /// draws, or one whose changes aren't followed (<see cref="MCRenderer::WatchChanges"/>). One at a time.
    /// </summary>
    explicit MCKeptScreen(const std::shared_ptr<MCWindow>& screen);

    /// <summary>Draws what changed.</summary>
    ~MCKeptScreen();

    MCKeptScreen(const MCKeptScreen&) = delete;
    MCKeptScreen& operator=(const MCKeptScreen&) = delete;

    /// <summary>
    /// A frame starts: the op tables start anew with it, but where the last frame's screen was kept.
    /// </summary>
    static void NextFrame();

    /// <summary>The next screen is drawn whole (what its pixels were made with is no longer known).</summary>
    static void Forget();

    static const MCKeptDrawsCounts& Counts();

    /// <summary>
    /// For the tests (on in all of them, MCTest.cpp): each screen is compared with one drawn as it came
    /// (<see cref="MCDrawRecorder::Checking"/>).
    /// </summary>
    static void CheckEveryFrame(bool on);

private:
    /// <summary>Whether this one holds back the draws.</summary>
    bool _Holding = false;
};
