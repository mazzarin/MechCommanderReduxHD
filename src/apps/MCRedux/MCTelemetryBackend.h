#pragma once

#include "main/MCTelemetry.h"

#include <filesystem>
#include <memory>
#include <string>
#include <string_view>

// Port-only (the personal build): the reports' backend (main/MCTelemetry.h) on this platform: the Mac app's
// (MCTelemetryMac.mm: sysctl and IOKit, NSURLSession, the system's crash reports), Windows' (MCTelemetryWin.cpp: the
// registry and WinHTTP, MCCrashTrace's record) or Linux's (MCTelemetryLinux.cpp: /proc and /sys, curl, MCCrashTrace's
// record). The server is the build's: the Mac app's Info.plist names it (MCReportsURL), the others' MC_REPORTS_URL; a
// build that names none has no backend and sends nothing.

// Windows' and Linux's server: the project's reports Worker, as the Mac build's MC_REPORTS_URL (src/mac/CMakeLists.txt).
// A build can define another; defined empty, it sends nothing.
#ifndef MC_REPORTS_URL
#define MC_REPORTS_URL "https://mechcommander-redux-reports.mazzarin.workers.dev"
#endif

/// <summary>
/// The system's version, as the reports give it ("10.0.26100" on Windows, "15.6" on the Mac, "Ubuntu 24.04" on Linux).
/// </summary>
std::string MCSystemVersion();

/// <summary>
/// The backend, keeping the black box in <paramref name="userFolder"/>, or none when the build names no server.
/// </summary>
std::unique_ptr<MCTelemetry::MCBackend> MCMakeTelemetryBackend(const std::filesystem::path& userFolder);

/// <summary>
/// The backend sending to <paramref name="server"/> (an https address; none when it isn't one), as the build's server
/// is sent to: the tests' way to run this platform's real backend (TelemetryBackendTests.cpp).
/// </summary>
std::unique_ptr<MCTelemetry::MCBackend> MCMakeTelemetryBackend(const std::filesystem::path& userFolder,
                                                               std::string_view server);
