#include "stdafx.h"
#include "network/MCMcoRoomPing.h"

#include <atomic>
#include <exception>
#include <system_error>

/// <summary>A measure under way: what it's for, and its answer once <see cref="Done"/>.</summary>
struct MCMcoRoomPing::MCWork
{
    MCMcoApi::MCRoomPingOffer For;
    std::optional<MCMcoApi::MCMilliseconds> RoundTrip;
    Clock::time_point At;
    std::atomic<bool> Done = false;
};

MCMcoRoomPing::MCMcoRoomPing(const MCTimes& times) : _Times(times)
{
}

MCMcoRoomPing::~MCMcoRoomPing()
{
    if (_Thread.joinable())
    {
        _Thread.join();
    }
}

std::chrono::milliseconds MCMcoRoomPing::Between(std::chrono::milliseconds least, std::chrono::milliseconds most)
{
    return std::chrono::milliseconds(std::uniform_int_distribution<std::chrono::milliseconds::rep>(
        least.count(), std::max(least, most).count())(_Random));
}

void MCMcoRoomPing::Follow(const std::optional<MCMcoApi::MCRoomPingOffer>& offer, bool playing,
                           const MCMeasure& measure, Clock::time_point now)
{
    if (!offer || !_Offer || offer->Scope != _Offer->Scope)
    {
        // Another room, seat or relay: nothing measured before is its.
        _Report.reset();
        _NextAt = now + Between(std::chrono::milliseconds(0), _Times.FirstMost);
    }
    else if (offer->NextSequence != _Offer->NextSequence)
    {
        // Told: the service asks for the next.
        _Report.reset();
    }

    _Offer = offer;

    if (_Offer && !playing && !_Work && now >= _NextAt)
    {
        Start(measure, now);
    }
}

void MCMcoRoomPing::Collect(Clock::time_point now)
{
    if (!_Work || !_Work->Done)
    {
        return;
    }

    _Thread.join();
    const std::shared_ptr<MCWork> work = std::exchange(_Work, nullptr);

    if (!_Offer || work->For != *_Offer)
    {
        return;
    }

    _Report = MCMcoApi::MCRoomPingReport{.Offer = work->For, .RoundTrip = work->RoundTrip};
    _Measured = work->At;
    _NextAt = now + (work->RoundTrip ? Between(_Times.AgainLeast, _Times.AgainMost)
                                     : Between(_Times.FailedLeast, _Times.FailedMost));
}

void MCMcoRoomPing::Start(const MCMeasure& measure, Clock::time_point now)
{
    const auto work = std::make_shared<MCWork>();
    work->For = *_Offer;

    try
    {
        _Thread = std::thread(
            [measure, work]
            {
                // The connection's own threads may be refused too: no answer, and the game goes on.
                try
                {
                    work->RoundTrip = measure();
                }
                catch (const std::exception& error)
                {
                    SDL_Log("MechCommander Online: the room's ping isn't measured: %s", error.what());
                }

                work->At = Clock::now();
                work->Done = true;
            });
    }
    catch (const std::system_error& error)
    {
        // No thread to be had: the ping waits, the game doesn't end for it.
        SDL_Log("MechCommander Online: the room's ping isn't measured: %s", error.what());
        _NextAt = now + Between(_Times.FailedLeast, _Times.FailedMost);
        return;
    }

    _Work = work;
}

MCOptionalRef<const MCMcoApi::MCRoomPingReport> MCMcoRoomPing::Due(Clock::time_point now) const
{
    return _Report && now - _Measured <= _Times.Fresh ? MCOptionalRef<const MCMcoApi::MCRoomPingReport>(*_Report)
                                                      : std::nullopt;
}

void MCMcoRoomPing::Clear()
{
    _Offer.reset();
    _Report.reset();

    // One under way is no later room's, though its seat be asked for again.
    if (_Work)
    {
        _Work->For = {};
    }
}
