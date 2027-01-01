#pragma once

// Port-only (Redux HD): the player's ping in an MCO room, as its service asks for it (room_poll's room_ping): the round trip
// to the relay it names, measured about once a minute off the rooms' thread and told with the room's next poll. Not
// measured while the player's game is in a match, whose own ping is told as it starts.

#include "lib/MCOptionalRef.h"
#include "network/MCMcoApi.h"

#include <chrono>
#include <functional>
#include <memory>
#include <optional>
#include <random>
#include <thread>

class MCMcoRoomPing
{
public:
    using Clock = std::chrono::steady_clock;
    /// <summary>One measure of the round trip, run on a thread of its own; none when the relay didn't answer.</summary>
    using MCMeasure = std::function<std::optional<MCMcoApi::MCMilliseconds>()>;

    /// <summary>
    /// When it measures: within <see cref="FirstMost"/> of the service's first ask, then again after a time picked
    /// between two, so a room's players don't all ask the relay at once.
    /// </summary>
    struct MCTimes
    {
        std::chrono::milliseconds FirstMost{2000};
        std::chrono::milliseconds AgainLeast{55000};
        std::chrono::milliseconds AgainMost{65000};
        /// <summary>After a relay that didn't answer.</summary>
        std::chrono::milliseconds FailedLeast{15000};
        std::chrono::milliseconds FailedMost{22000};
        /// <summary>How long a measure is worth telling.</summary>
        std::chrono::milliseconds Fresh{100000};
    };

    explicit MCMcoRoomPing(const MCTimes& times);
    /// <summary>Waits for a measure under way (its relay's connection gives up at once as the game quits).</summary>
    ~MCMcoRoomPing();
    MCMcoRoomPing(const MCMcoRoomPing&) = delete;
    MCMcoRoomPing& operator=(const MCMcoRoomPing&) = delete;

    /// <summary>
    /// As each poll answers: <paramref name="offer"/> what the service asks for (none: nothing), the next measure started
    /// once due, by <paramref name="measure"/>; none while <paramref name="playing"/>.
    /// </summary>
    void Follow(const std::optional<MCMcoApi::MCRoomPingOffer>& offer, bool playing, const MCMeasure& measure,
                Clock::time_point now);
    /// <summary>Before each poll: a measure done taken, for <see cref="Due"/>.</summary>
    void Collect(Clock::time_point now);
    /// <summary>The measure to tell with the next poll; none when there's none the service still waits for.</summary>
    MCOptionalRef<const MCMcoApi::MCRoomPingReport> Due(Clock::time_point now) const;
    /// <summary>The room left: nothing asked for, nothing to tell.</summary>
    void Clear();

private:
    struct MCWork;

    void Start(const MCMeasure& measure, Clock::time_point now);
    std::chrono::milliseconds Between(std::chrono::milliseconds least, std::chrono::milliseconds most);

    MCTimes _Times;
    std::minstd_rand _Random{std::random_device{}()};
    std::optional<MCMcoApi::MCRoomPingOffer> _Offer;
    std::optional<MCMcoApi::MCRoomPingReport> _Report;
    Clock::time_point _Measured;
    Clock::time_point _NextAt;
    std::shared_ptr<MCWork> _Work;
    std::thread _Thread;
};
