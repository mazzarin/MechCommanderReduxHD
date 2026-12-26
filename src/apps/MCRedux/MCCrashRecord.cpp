#include "stdafx.h"
#include "MCCrashRecord.h"

#include <chrono>
#include <fstream>
#include <string>
#include <system_error>

namespace
{
    /// <summary>A file's time as the system's clock has it (Microsoft's library names the way there otherwise).</summary>
    std::chrono::system_clock::time_point SystemTime(std::filesystem::file_time_type written)
    {
#ifdef _MSC_VER
        return std::chrono::clock_cast<std::chrono::system_clock>(written);
#else
        return std::chrono::time_point_cast<std::chrono::system_clock::duration>(
            std::chrono::file_clock::to_sys(written));
#endif
    }
}

std::optional<MCTelemetry::MCCrash> MCCrashRecord::Read(const std::filesystem::path& path, int64_t started)
{
    std::error_code error;
    const std::filesystem::file_time_type written = std::filesystem::last_write_time(path, error);

    if (error || SystemTime(written) < std::chrono::system_clock::time_point(std::chrono::seconds(started)))
    {
        return std::nullopt;
    }

    std::ifstream record(path);
    MCTelemetry::MCCrash crash;
    std::string line;

    // A line without its end was cut short (a full disk, a crash in writing it): what it says may be another's. Every
    // line a record has is ended, the last too.
    while (std::getline(record, line) && !record.eof())
    {
        if (line.empty())
        {
            continue;
        }

        if (crash.What.empty())
        {
            crash.What = line;
        }
        else
        {
            crash.Frames.push_back(line);
        }
    }

    return crash.What.empty() ? std::nullopt : std::optional(std::move(crash));
}
