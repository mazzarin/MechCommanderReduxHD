#pragma once

#include "platform/MCDrawRecorder.h"

/// <summary>
/// Port-only (Redux HD; the software renderer): what stands on the world surface's kept ground (terrain/MCKeptGround.h),
/// the trees, buildings, units and effects, kept from frame to frame, only what changed drawn again, as the hardware
/// renderer keeps its standing trees (MCVulkanRenderer's kept forest). While one lives, the draws onto the world are held
/// back (<see cref="MCDrawRecorder"/>), by cells that move with the map as the view pans and zooms. At its end a cell whose draws
/// aren't the ones it holds gets its ground back (<see cref="MCSavedUnder"/>) and its draws made on it; the others keep
/// their pixels.
/// </summary>
/// <remarks>
/// <para>A cell's pixels follow from its ground and its draws in order: the draws and what they read the same as the ones
/// it holds (<see cref="MCSavedUnder::Drawn"/>), so are its pixels. Where the ground itself was drawn again its cell is
/// bare, so what stands there is drawn again.</para>
/// <para>A frame whose whole ground was drawn (a jump) isn't held back: its draws are made as they come, and the
/// next frame draws them again. Nor is what comes after a draw that can't be held, or a read of the world: what's held is
/// made, and the rest is drawn as it comes over it.</para>
/// </remarks>
class MCKeptWorld
{
public:
    /// <summary>
    /// Holds back the draws onto <paramref name="world"/> until it ends; does nothing for none, a world the GPU draws, or
    /// one whose ground wasn't kept this frame (<see cref="MCSavedUnder::Kept"/>). One at a time.
    /// </summary>
    explicit MCKeptWorld(const std::shared_ptr<MCWindow>& world);

    /// <summary>Draws what changed.</summary>
    ~MCKeptWorld();

    MCKeptWorld(const MCKeptWorld&) = delete;
    MCKeptWorld& operator=(const MCKeptWorld&) = delete;

    static const MCKeptDrawsCounts& Counts();

    /// <summary>
    /// For the tests (on in all of them, MCTest.cpp): each world is compared with one drawn as it came
    /// (<see cref="MCDrawRecorder::Checking"/>).
    /// </summary>
    static void CheckEveryFrame(bool on);

private:
    /// <summary>Whether this one holds back the draws.</summary>
    bool _Holding = false;
};
