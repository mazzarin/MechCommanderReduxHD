#pragma once

#include "update/MCHttpTransfer.h"

#include <chrono>
#include <memory>

// Port-only (the personal build): this platform's transfer for the release's host (update/MCHttpSource.h): the Mac's
// NSURLSession (MCHttpGetMac.mm) or Windows' WinHTTP (MCHttpGetWin.cpp), as the reports use.

/// <summary>
/// How long a transfer waits for each step (the host's name found, the connection made, the request sent, the host's
/// next bytes) before it fails as the host out of reach.
/// </summary>
constexpr std::chrono::milliseconds HttpStepTime = std::chrono::seconds(30);

/// <summary>
/// A connection refused within this long was refused at once: a firewall on this computer (Windows itself tries a
/// refused connection again for a second or two). One refused later is the tries to connect running out unanswered
/// (Windows' take about 21 seconds an address), or a refusal from far off, tried at every address.
/// </summary>
constexpr std::chrono::seconds RefusedWithin{5};

/// <summary>
/// <paramref name="error"/> as it was; or, a connection refused that took <see cref="RefusedWithin"/> or longer
/// (<paramref name="took"/>), as no answer.
/// </summary>
inline MCHttpSource::MCGetError MCTimedFailure(MCHttpSource::MCGetError error, std::chrono::steady_clock::duration took)
{
    if (error.Unreachable && error.Why == MCHttpSource::MCUnreached::Refused && took >= RefusedWithin)
    {
        error.Why = MCHttpSource::MCUnreached::Network;
    }

    return error;
}

/// <summary>A transfer of its own (one at a time); its connections are kept for the next file.</summary>
std::unique_ptr<MCHttpSource::MCGet> MCMakeHttpGet();

/// <summary>
/// <see cref="MCMakeHttpGet"/>'s transfer, waiting <paramref name="step"/> for each step rather than
/// <see cref="HttpStepTime"/> (the tests': a stalled host given up on quickly).
/// </summary>
std::unique_ptr<MCHttpSource::MCGet> MCMakeHttpGetWaiting(std::chrono::milliseconds step);
