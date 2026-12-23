#pragma once

#include <cstdint>

/// <summary>
/// Port-only: a thread's scheduling priority as its system keeps it (macOS's quality-of-service class, Windows' thread
/// priority), taken from one thread to set on another.
/// </summary>
struct MCThreadPriority
{
    int32_t Value = 0;

    bool operator==(const MCThreadPriority&) const = default;
};

/// <summary>
/// Port-only: the calling thread's priority, without the drawing threads' step (<see cref="MCRaiseDrawingThreads"/>):
/// what's run beside it or a step below it stays where it was.
/// </summary>
MCThreadPriority MCCurrentThreadPriority();

/// <summary>Port-only: the calling thread's priority as the system has it now, the drawing threads' step included.</summary>
MCThreadPriority MCSystemThreadPriority();

/// <summary>
/// Port-only: from now on the threads that draw a frame on the CPU run a step above their own priority, or at it again
/// (<paramref name="raised"/>). At the same priority Windows gives a core to whatever else is ready for 15-20 ms at a
/// time, and a video encoder beside the game (OBS) stopped its frames that long. The calling thread (the game's)
/// follows at once, its helpers as they next start on a frame's work (<see cref="MCFollowDrawingThreads"/>). Windows
/// only: elsewhere it does nothing.
/// </summary>
/// <returns>Whether the system took it.</returns>
bool MCRaiseDrawingThreads(bool raised);

/// <summary>
/// Port-only: gives the calling thread the step the drawing threads have now, or takes it back; nothing when it has it
/// right already.
/// </summary>
/// <returns>Whether the system took it (a step up refused isn't asked for again until it's taken back).</returns>
bool MCFollowDrawingThreads();

/// <summary>
/// Port-only: gives the calling thread <paramref name="like"/>'s priority, or (<paramref name="below"/>) the one below it
/// that leaves its disk reads and cores as they are: on macOS the default class where <paramref name="like"/>'s is above
/// it (a thread the game starts has it; never utility or background, whose disk reads the system throttles and which
/// keep to the efficiency cores), on Windows the next priority down (never its background mode, which lowers the disk's
/// priority too). Elsewhere it does nothing.
/// </summary>
/// <returns>Whether the system took it.</returns>
bool MCSetCurrentThreadPriority(MCThreadPriority like, bool below);
