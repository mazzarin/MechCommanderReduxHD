#pragma once

#include "platform/MCWebSocket.h"

#include <chrono>
#include <memory>
#include <string>

/// <summary>How long a socket over curl waits (the tests' are their own).</summary>
struct MCCurlSocketWaits
{
    /// <summary>Each step of the opening.</summary>
    std::chrono::milliseconds Step = std::chrono::seconds(90);
    /// <summary>
    /// The service's silence, once it's open: its keep-alive answers every 30 s (MCServiceSignaling's ping), so a socket
    /// this quiet is gone.
    /// </summary>
    std::chrono::milliseconds Silence = std::chrono::seconds(90);
    /// <summary>
    /// Closed, how long what's still to go (the message under way, any text, then the close) waits for a network that takes none of
    /// it; and then how long the service has to end its side.
    /// </summary>
    std::chrono::milliseconds Leave = std::chrono::seconds(1);
    /// <summary>The most a close takes to go on a network that takes a little at a time: the game's quit waits for it.</summary>
    std::chrono::milliseconds LeaveMost = std::chrono::seconds(5);
};

/// <summary>
/// Port-only (Linux): a WebSocket over curl (MCCurl.h) to <paramref name="url"/> (<c>wss://</c>, or <c>ws://</c> for a
/// local test service), MCOpenWebSocket's there. The Mac has it in its tests alone.
/// </summary>
std::unique_ptr<MCWebSocket> MCOpenCurlWebSocket(const std::string& url, const MCCurlSocketWaits& waits = {});
