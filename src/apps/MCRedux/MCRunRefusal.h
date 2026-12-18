#pragma once

// Port-only (the personal build), Windows: why Windows won't run a program just downloaded, for the game's updates
// (MCSetupRunWin.cpp) and the shared installer (apps/MCInstaller). Built without the precompiled header: windows.h and
// MCCore's Win32 stand-ins can't meet.

#ifdef _WIN32

#include "MCWinHttp.h"

#include <cstdint>

/// <summary>What of Windows refused to run a program.</summary>
enum class MCRunRefusal : uint8_t
{
    /// <summary>Nothing of these: the error is all there is to say.</summary>
    None,
    /// <summary>
    /// Application Control (Smart App Control, WDAC) and its reputation checks, ERROR_SYSTEM_INTEGRITY_* (4550 on), or a
    /// file whose signature doesn't check out, ERROR_INVALID_IMAGE_HASH.
    /// </summary>
    AppControl,
    Policy,
    /// <summary>Windows Security (its antivirus).</summary>
    Antivirus,
    /// <summary>The program asks for an administrator.</summary>
    Elevation,
};

/// <summary>What CreateProcess's <paramref name="error"/> says refused it.</summary>
inline MCRunRefusal MCRefusalOf(DWORD error)
{
    constexpr DWORD FirstIntegrityError = 4550;
    constexpr DWORD LastIntegrityError = 4599;

    if ((error >= FirstIntegrityError && error <= LastIntegrityError) || error == ERROR_INVALID_IMAGE_HASH)
    {
        return MCRunRefusal::AppControl;
    }

    switch (error)
    {
        case ERROR_ACCESS_DISABLED_BY_POLICY:
            return MCRunRefusal::Policy;
        case ERROR_VIRUS_INFECTED:
        case ERROR_VIRUS_DELETED:
            return MCRunRefusal::Antivirus;
        case ERROR_ELEVATION_REQUIRED:
            return MCRunRefusal::Elevation;
        default:
            return MCRunRefusal::None;
    }
}

#endif
