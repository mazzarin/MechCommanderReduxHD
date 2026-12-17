#pragma once

#include "update/MCCurrentSetup.h"

#include <cstdint>
#include <string>

/// <summary>
/// Windows: the shared installer (SPEC-install-and-updates.md's The shared installer), the same code whichever shape
/// it's built in: the program, or the library a small setup of Inno's loads (Main.cpp).
/// </summary>
namespace MCInstaller
{
    /// <summary>The exit codes of an installer that ran no setup, as Inno's setups give them.</summary>
    constexpr uint32_t FailedCode = 1;
    constexpr uint32_t CancelledCode = 2;

    /// <summary>
    /// Downloads the current setup from <paramref name="from"/> behind its window and runs it with
    /// <paramref name="arguments"/> (MCCurrentSetup::Arguments), offering another try when it fails (a silent
    /// install ends instead: MCCurrentSetup::Silent).
    /// </summary>
    /// <returns>The setup's exit code once it ends, or one of the above.</returns>
    uint32_t Run(const MCCurrentSetup::MCFrom& from, const std::wstring& arguments);
}
