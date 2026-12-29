#pragma once

#include "update/MCHttpTransfer.h"

#include <chrono>
#include <memory>

// Port-only (the personal build): this platform's transfer for the release's host (update/MCHttpSource.h): the Mac's
// NSURLSession (MCHttpGetMac.mm), Windows' WinHTTP (MCHttpGetWin.cpp) or Linux's curl (MCHttpGetCurl.cpp), as the
// reports use.

/// <summary>
/// How long a transfer waits for each step (the host's name found, the connection made, the request sent, the host's
/// next bytes) before it fails as the host out of reach.
/// </summary>
constexpr std::chrono::milliseconds HttpStepTime = std::chrono::seconds(30);

/// <summary>A transfer of its own (one at a time); its connections are kept for the next file.</summary>
std::unique_ptr<MCHttpSource::MCGet> MCMakeHttpGet();

/// <summary>
/// <see cref="MCMakeHttpGet"/>'s transfer, waiting <paramref name="step"/> for each step rather than
/// <see cref="HttpStepTime"/> (the tests': a stalled host given up on quickly).
/// </summary>
std::unique_ptr<MCHttpSource::MCGet> MCMakeHttpGetWaiting(std::chrono::milliseconds step);
