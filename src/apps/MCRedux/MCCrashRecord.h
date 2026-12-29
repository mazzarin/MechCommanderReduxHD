#pragma once

#include "main/MCTelemetry.h"

#include <cstdint>
#include <filesystem>
#include <optional>
#include <string_view>

/// <summary>
/// Port-only (the personal build): the record MCCrashTrace leaves of a crash in the user folder, for the next start's
/// report, on the systems that keep none of their own the game could read: Windows and Linux. The Mac's reports read the
/// system's (MCTelemetryMac.mm).
/// </summary>
namespace MCCrashRecord
{
    /// <summary>Its file's name.</summary>
    inline constexpr std::string_view FileName = "crash-record.txt";

    /// <summary>
    /// The crash in the record at <paramref name="path"/>: its first line what failed, then a call a line, as a module's
    /// name and an offset in it; a last line cut short is left out. None when there's no record, or none since
    /// <paramref name="started"/> (seconds since 1970, UTC): an earlier run's.
    /// </summary>
    std::optional<MCTelemetry::MCCrash> Read(const std::filesystem::path& path, int64_t started);
}
