#include "stdafx.h"
#include "../MCHttpGet.h"
#include "MCContentFixture.h"
#include "MCScratchFolder.h"
#include "MCTest.h"
#include "MCTestHost.h"
#include "update/MCContentSwap.h"
#include "update/MCContentUpdater.h"
#include "update/MCHttpSource.h"
#include "update/MCUpdateDisk.h"

#include <functional>
#include <thread>

namespace
{
    using namespace MCTestHosts;
    using namespace std::chrono_literals;

    constexpr std::string_view TestGroup = "mc_content_source";
    constexpr std::string_view ZipName = "zips/release-1-1.zip";
    constexpr size_t ZipBytes = 300'000;
    /// <summary>A cancel ends a wait to try again (a second, the first) well before it would end.</summary>
    constexpr auto CancelledWithin = 800ms;
    /// <summary>How soon a cancel ends a transfer stalled.</summary>
    constexpr auto StalledCancelledWithin = 5s;
    /// <summary>
    /// How far past its ride-out a source that gives up may end: a busy machine's scheduling, and WinHTTP's timeouts,
    /// which end a step of 200 ms up to four seconds late (GitHub's Windows runners).
    /// </summary>
    constexpr auto GiveUpSlack = 5s;
    /// <summary>Each step's wait for the tests of a host that answers nothing: a try timed out in a moment.</summary>
    constexpr auto SilentStep = 200ms;
    /// <summary>A host whose name is never found: .invalid is never one (RFC 2606).</summary>
    constexpr std::string_view UnknownHost = "redux-test.invalid";

    /// <summary>Whether a file is tried again, as a source tells it (MCContentStage::MCSource::WatchRetries), in order.</summary>
    class MCRetryLog
    {
    public:
        MCUpdateWork::MCRetryWatch Watch()
        {
            return [this](bool retrying)
            {
                const std::scoped_lock lock(_Lock);
                _Told.push_back(retrying);
            };
        }

        /// <summary>What was told since the last take.</summary>
        std::vector<bool> Take()
        {
            const std::scoped_lock lock(_Lock);
            return std::exchange(_Told, {});
        }

    private:
        std::mutex _Lock;
        std::vector<bool> _Told;
    };

    std::unique_ptr<MCContentStage::MCSource> SourceAt(const MCTestHost& host)
    {
        auto source = MCHttpSource::Make(host.Address(), MCMakeHttpGet);
        REQUIRE(source.has_value());
        return std::move(*source);
    }

    std::string FileText(const std::filesystem::path& path)
    {
        std::ifstream file(path, std::ios::binary);
        return {std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
    }

    /// <summary>Fetches <paramref name="name"/> into <paramref name="to"/>, adding what arrives to <paramref name="received"/>.</summary>
    std::expected<void, std::string> Fetch(MCContentStage::MCSource& source, std::string_view name,
                                           const std::filesystem::path& to, uint64_t size, uint64_t& received)
    {
        return source.Fetch(name, to, size,
                            [&](std::span<const char> bytes)
                            {
                                received += bytes.size();
                                return true;
                            });
    }
}

TEST_CASE("content source: a hosted file comes whole; one cut off is tried again from where it stopped")
{
    const std::string zip = Bytes(ZipBytes);
    MCTestHost host({{std::string(ZipName), zip}});
    const auto source = SourceAt(host);
    const MCScratchFolder folder(TestGroup, "resume");
    const std::filesystem::path to = folder.Path() / "release-1-1.zip";
    constexpr int64_t CutBytes = 100'000;
    host.CutAfter(CutBytes);
    uint64_t received = 0;
    const auto passed = source->Fetch(ZipName, to, zip.size(),
                                      [&](std::span<const char> bytes)
                                      {
                                          received += bytes.size();
                                          host.Passed(bytes.size());
                                          return true;
                                      });
    CHECK_EQ(passed.error_or(""), std::string());
    CHECK(FileText(to) == zip);
    CHECK_EQ(received, uint64_t{ZipBytes});
    const std::vector<std::string> ranges = host.Ranges();
    REQUIRE_EQ(ranges.size(), size_t{2});
    CHECK_EQ(ranges[0], std::string());
    constexpr std::string_view RangeStart = "bytes=";
    REQUIRE(ranges[1].starts_with(RangeStart));
    const uint64_t kept = std::stoull(ranges[1].substr(RangeStart.size()));
    CHECK(kept > 0);
    CHECK(kept <= static_cast<uint64_t>(CutBytes));

    // Whole, it needs no range; once all here, nothing is asked.
    const std::filesystem::path whole = folder.Path() / "whole.zip";
    uint64_t wholeReceived = 0;
    CHECK(Fetch(*source, ZipName, whole, zip.size(), wholeReceived).has_value());
    CHECK(FileText(whole) == zip);
    CHECK(Fetch(*source, ZipName, whole, zip.size(), wholeReceived).has_value());
    CHECK_EQ(host.Ranges().size(), size_t{3});
}

TEST_CASE("content source: a busy host is tried again, a missing file isn't; a cancel ends the wait to try again")
{
    const std::string zip = Bytes(ZipBytes);
    const std::string release = R"({"payloadType": "x"})";
    MCTestHost host({{std::string(ZipName), zip}, {"release.json", release}});
    const auto source = SourceAt(host);
    const MCScratchFolder folder(TestGroup, "retried");
    constexpr int Unavailable = 503;
    constexpr int TooMany = 429;
    uint64_t received = 0;
    host.FailNext(Unavailable, 1);
    CHECK_EQ(Fetch(*source, ZipName, folder.Path() / "busy.zip", zip.size(), received).error_or(""), std::string());
    CHECK(FileText(folder.Path() / "busy.zip") == zip);
    CHECK_EQ(host.Ranges().size(), size_t{2});
    host.FailNext(TooMany, 1);
    CHECK_EQ(source->Read("release.json", release.size()).value_or(""), release);
    CHECK_EQ(host.Ranges().size(), size_t{4});

    const auto missing = Fetch(*source, "zips/none.zip", folder.Path() / "none.zip", zip.size(), received);
    CHECK(missing.error_or("").find("404") != std::string::npos);
    CHECK_EQ(host.Ranges().size(), size_t{5});
    constexpr int Forbidden = 403;
    host.FailNext(Forbidden, 1);
    CHECK(source->Read("release.json", release.size()).error_or("").find("403") != std::string::npos);
    CHECK_EQ(host.Ranges().size(), size_t{6});

    // Busy for good: cancelled while it waits to try again, it ends at once, and so does every later fetch.
    constexpr int Always = 1000;
    host.FailNext(Unavailable, Always);
    std::thread canceller(
        [&]
        {
            while (host.Ranges().size() < 7)
            {
                std::this_thread::sleep_for(PollTime);
            }

            source->Cancel();
        });
    const auto start = std::chrono::steady_clock::now();
    const auto cancelled = Fetch(*source, ZipName, folder.Path() / "cancelled.zip", zip.size(), received);
    const auto took = std::chrono::steady_clock::now() - start;
    canceller.join();
    CHECK_EQ(cancelled.error_or(""), std::string("stopped"));
    CHECK(took < CancelledWithin);
    CHECK_EQ(Fetch(*source, ZipName, folder.Path() / "later.zip", zip.size(), received).error_or(""),
             std::string("stopped"));
    CHECK_EQ(host.Ranges().size(), size_t{7});

    // A source made from one cancelled is too, and one cancelled after it's made: neither asks the host.
    const auto cancelledAnother = source->Another();
    REQUIRE(cancelledAnother != nullptr);
    CHECK_EQ(Fetch(*cancelledAnother, ZipName, folder.Path() / "another.zip", zip.size(), received).error_or(""),
             std::string("stopped"));
    const auto fresh = SourceAt(host);
    const auto another = fresh->Another();
    REQUIRE(another != nullptr);
    fresh->Cancel();
    CHECK_EQ(Fetch(*another, ZipName, folder.Path() / "another.zip", zip.size(), received).error_or(""),
             std::string("stopped"));
    CHECK_EQ(host.Ranges().size(), size_t{7});
}

TEST_CASE("content source: the waits to try again grow to a cap and ride out two minutes of outage; a cancel ends a "
          "long wait at once")
{
    // The game's own: doubling from a second, never over half a minute, adding up to two minutes (the last cut short
    // there).
    const std::vector<std::chrono::milliseconds> waits = MCHttpSource::RetryWaits();
    REQUIRE(!waits.empty());
    CHECK(waits.front() == MCHttpSource::FirstRetryWait);
    std::chrono::milliseconds waited{0};

    for (size_t i = 0; i < waits.size(); ++i)
    {
        CHECK(waits[i] <= MCHttpSource::LongestRetryWait);
        CHECK((i == 0 || i + 1 == waits.size() ||
               waits[i] == std::min(waits[i - 1] * 2, MCHttpSource::LongestRetryWait)));
        waited += waits[i];
    }

    CHECK(waited == std::chrono::minutes(2));
    CHECK(waits[waits.size() - 2] == MCHttpSource::LongestRetryWait);

    // A source follows its schedule (without jitter, its waits each their longest): busy for part of the ride-out, it
    // gets the file; busy past it, it gives up once the ride-out has gone by, with no more tries than its waits allow.
    const std::string zip = Bytes(ZipBytes);
    MCTestHost host({{std::string(ZipName), zip}});
    const MCHttpSource::MCRetries quick{.First = 10ms, .Longest = 40ms, .RideOut = 300ms, .Jitter = 0};
    const size_t tries = MCHttpSource::RetryWaits(quick).size() + 1;
    // What gets the file waits 10, 20 and 40 ms. Its ride-out is long: a machine that stands still for a moment in a try
    // uses up a short one (a Windows build machine, 26 Dec).
    constexpr int BusyFor = 3;
    constexpr auto LongRideOut = 30s;
    auto patient =
        MCHttpSource::Make(host.Address(), MCMakeHttpGet,
                           {.First = quick.First, .Longest = quick.Longest, .RideOut = LongRideOut, .Jitter = 0});
    REQUIRE(patient.has_value());
    auto source = MCHttpSource::Make(host.Address(), MCMakeHttpGet, quick);
    REQUIRE(source.has_value());
    const MCScratchFolder folder(TestGroup, "schedule");
    constexpr int Unavailable = 503;
    constexpr int Always = 1000;
    uint64_t received = 0;
    host.FailNext(Unavailable, BusyFor);
    CHECK_EQ(Fetch(**patient, ZipName, folder.Path() / "rode-out.zip", zip.size(), received).error_or(""),
             std::string());
    CHECK_EQ(host.Ranges().size(), size_t{BusyFor + 1});
    host.FailNext(Unavailable, Always);
    const auto busyStart = std::chrono::steady_clock::now();
    CHECK(Fetch(**source, ZipName, folder.Path() / "gave-up.zip", zip.size(), received).error_or("").find("503") !=
          std::string::npos);
    const auto busyTook = std::chrono::steady_clock::now() - busyStart;
    CHECK(busyTook >= quick.RideOut);
    CHECK(busyTook < quick.RideOut + quick.Longest + GiveUpSlack);
    CHECK(host.Ranges().size() - (BusyFor + 1) <= tries);
    host.FailNext(Unavailable, 0);

    // With jitter its waits are shorter and it makes more of them: the same outage is still ridden out.
    const MCHttpSource::MCRetries jittered{.First = quick.First, .Longest = quick.Longest, .RideOut = LongRideOut};
    auto spread = MCHttpSource::Make(host.Address(), MCMakeHttpGet, jittered);
    REQUIRE(spread.has_value());
    host.FailNext(Unavailable, BusyFor);
    CHECK_EQ(Fetch(**spread, ZipName, folder.Path() / "spread.zip", zip.size(), received).error_or(""), std::string());

    // Waiting half a minute to try again, a cancel ends the wait at once.
    const MCHttpSource::MCRetries slow{.First = MCHttpSource::LongestRetryWait};
    auto waiting = MCHttpSource::Make(host.Address(), MCMakeHttpGet, slow);
    REQUIRE(waiting.has_value());
    host.FailNext(Unavailable, Always);
    const size_t before = host.Ranges().size();
    std::thread canceller(
        [&]
        {
            while (host.Ranges().size() == before)
            {
                std::this_thread::sleep_for(PollTime);
            }

            (*waiting)->Cancel();
        });
    const auto start = std::chrono::steady_clock::now();
    const auto cancelled = Fetch(**waiting, ZipName, folder.Path() / "cancelled.zip", zip.size(), received);
    const auto took = std::chrono::steady_clock::now() - start;
    canceller.join();
    CHECK_EQ(cancelled.error_or(""), std::string("stopped"));
    CHECK(took < CancelledWithin);
}

/// <summary>
/// A network that swallows the game's connections (a firewall dropping them unanswered, a proxy that never answers)
/// times each try out: given up on once the ride-out has gone by, each try's wait counted, the player isn't kept
/// waiting for every wait and every timeout too (in 0.9.1, ten minutes and more on a silent first start's window).
/// </summary>
TEST_CASE("content source: a host that answers nothing, or drops every connection, is given up on once the ride-out "
          "has gone by, each try's own wait counted; each try again is told as it goes, none once it's over")
{
    const std::string zip = Bytes(ZipBytes);
    const std::string release = R"({"payloadType": "x"})";
    MCTestHost host({{std::string(ZipName), zip}, {"release.json", release}});
    // Long enough for a try after the first on Windows, whose timeouts of 200 ms end up to four seconds late.
    const MCHttpSource::MCRetries quick{.First = 10ms, .Longest = 40ms, .RideOut = 3000ms};
    auto source = MCHttpSource::Make(host.Address(), [] { return MCMakeHttpGetWaiting(SilentStep); }, quick);
    REQUIRE(source.has_value());
    MCRetryLog log;
    (*source)->WatchRetries(log.Watch());
    constexpr int Always = 1000;

    // Silent: each try waits its step out. By the waits alone it would make 75 tries (a wait RetryWaits gives before
    // each but the first), a step each on top: well past the ride-out. Timed out, the host gave no answer. The first
    // connection is dropped at once, so a try again comes before the ride-out wherever a timeout ends late.
    host.DropNext(1);
    host.SilentNext(Always);
    const auto start = std::chrono::steady_clock::now();
    CHECK(!(*source)->Read("release.json", release.size()).has_value());
    const auto took = std::chrono::steady_clock::now() - start;
    CHECK((*source)->HostUnreachable());
    CHECK((*source)->Unreached() == MCHttpSource::MCUnreached::Network);
    CHECK(took >= quick.RideOut);
    CHECK(took < quick.RideOut + SilentStep + GiveUpSlack);
    CHECK(host.Paths().size() <= static_cast<size_t>(quick.RideOut / SilentStep) + 2);
    host.SilentNext(0);

    // Told: each failure tried again, then the tries over once it gave up.
    const std::vector<bool> told = log.Take();
    REQUIRE(told.size() >= 2);
    CHECK(!told.back());
    CHECK(std::all_of(told.begin(), told.end() - 1, [](bool retrying) { return retrying; }));

    // Silent twice, then answering: the file comes, and the tries again end told as over (a source that waits long
    // enough for WinHTTP's two timeouts).
    const MCHttpSource::MCRetries patientRetries{.First = 10ms, .Longest = 40ms, .RideOut = 30s};
    auto patient = MCHttpSource::Make(host.Address(), [] { return MCMakeHttpGetWaiting(SilentStep); }, patientRetries);
    REQUIRE(patient.has_value());
    (*patient)->WatchRetries(log.Watch());
    host.SilentNext(2);
    CHECK_EQ((*patient)->Read("release.json", release.size()).value_or(""), release);
    const std::vector<bool> cameBack = log.Take();
    REQUIRE(cameBack.size() >= 2);
    CHECK(cameBack.front());
    CHECK(!cameBack.back());
    CHECK(!(*patient)->HostUnreachable());

    // Every connection dropped unanswered: each try fails at once, and the tries give up at the ride-out too, the host
    // out of reach. A source made from it tells the same watch.
    host.DropNext(Always);
    const MCScratchFolder folder(TestGroup, "dropped");
    const auto another = (*source)->Another();
    REQUIRE(another != nullptr);
    uint64_t received = 0;
    const auto droppedStart = std::chrono::steady_clock::now();
    CHECK(!Fetch(*another, ZipName, folder.Path() / "dropped.zip", zip.size(), received).has_value());
    const auto droppedTook = std::chrono::steady_clock::now() - droppedStart;
    CHECK(another->HostUnreachable());
    CHECK(another->Unreached() == MCHttpSource::MCUnreached::Network);
    CHECK(droppedTook >= quick.RideOut);
    CHECK(droppedTook < quick.RideOut + quick.Longest + GiveUpSlack);
    const std::vector<bool> dropped = log.Take();
    REQUIRE(dropped.size() >= 2);
    CHECK(dropped.front());
    CHECK(!dropped.back());
    host.DropNext(0);
}

TEST_CASE("content source: a host that can't be reached is told apart once the tries run out, and why (a connection "
          "refused from beyond this computer, a name not found while it's online: the network's); a lost connection "
          "tried again past, a busy host and a missing file aren't")
{
    const MCHttpSource::MCRetries quick{.First = 10ms, .Longest = 20ms, .RideOut = 50ms};
    const MCScratchFolder folder(TestGroup, "unreachable");
    uint64_t received = 0;

    // Nothing listens on the port: the connection is refused.
    uint16_t closedPort = 0;

    {
        MCSocketTransport net;
        REQUIRE(net.Startup());
        const MCSocket::Handle listener = net.ListenTcp(0);
        REQUIRE(listener != MCSocket::InvalidHandle);
        closedPort = net.LocalPort(listener);
        net.Close(listener);
    }

    auto nowhere =
        MCHttpSource::Make(std::format("http://127.0.0.1:{}{}", closedPort, HostFolder), MCMakeHttpGet, quick);
    REQUIRE(nowhere.has_value());
    CHECK(!(*nowhere)->HostUnreachable());
    CHECK(!(*nowhere)->Read("release.json", ZipBytes).has_value());
    CHECK((*nowhere)->HostUnreachable());
    // Refused by the host's computer, not a firewall on this one: the network's, as far as the game can tell.
    CHECK((*nowhere)->Unreached() == MCHttpSource::MCUnreached::Network);

    // No name found for the host on a computer that's online: a filter's, not offline.
    auto unnamed = MCHttpSource::Make(std::format("https://{}{}", UnknownHost, HostFolder), MCMakeHttpGet, quick);
    REQUIRE(unnamed.has_value());
    CHECK(!(*unnamed)->Read("release.json", ZipBytes).has_value());
    CHECK((*unnamed)->HostUnreachable());
    CHECK((*unnamed)->Unreached() == MCHttpSource::MCUnreached::Network);

    // A lost connection tried again and got past clears it; a busy host or a missing file isn't the host out of reach.
    const std::string zip = Bytes(ZipBytes);
    MCTestHost host({{std::string(ZipName), zip}});
    auto source = MCHttpSource::Make(host.Address(), MCMakeHttpGet, quick);
    REQUIRE(source.has_value());
    constexpr int64_t CutBytes = 100'000;
    host.CutAfter(CutBytes);
    const auto resumed = (*source)->Fetch(ZipName, folder.Path() / "resumed.zip", zip.size(),
                                          [&](std::span<const char> bytes)
                                          {
                                              host.Passed(bytes.size());
                                              return true;
                                          });
    CHECK_EQ(resumed.error_or(""), std::string());
    CHECK(!(*source)->HostUnreachable());
    constexpr int Unavailable = 503;
    constexpr int Always = 1000;
    host.FailNext(Unavailable, Always);
    CHECK(!Fetch(**source, ZipName, folder.Path() / "busy.zip", zip.size(), received).has_value());
    CHECK(!(*source)->HostUnreachable());
    host.FailNext(Unavailable, 0);
    CHECK(!Fetch(**source, "zips/none.zip", folder.Path() / "none.zip", zip.size(), received).has_value());
    CHECK(!(*source)->HostUnreachable());

    // Made from one that can't reach the host, a source is told apart on its own.
    const auto another = (*nowhere)->Another();
    REQUIRE(another != nullptr);
    CHECK(!another->HostUnreachable());
    CHECK(!Fetch(*another, ZipName, folder.Path() / "another.zip", zip.size(), received).has_value());
    CHECK(another->HostUnreachable());
    CHECK(another->Unreached() == MCHttpSource::MCUnreached::Network);
}

TEST_CASE("content source: sources made from one fetch files at the same time, each over a transfer of its own")
{
    constexpr int Files = 4;
    std::map<std::string, std::string, std::less<>> hosted;

    for (int i = 0; i < Files; ++i)
    {
        hosted[std::format("patches/{}.hdiff", i)] = Bytes(ZipBytes + static_cast<size_t>(i));
    }

    MCTestHost host(hosted);
    const auto source = SourceAt(host);
    const MCScratchFolder folder(TestGroup, "another");
    std::vector<std::unique_ptr<MCContentStage::MCSource>> others;
    std::vector<std::expected<void, std::string>> fetched(Files);
    std::vector<std::thread> threads;

    for (int i = 0; i < Files; ++i)
    {
        others.push_back(source->Another());
        REQUIRE(others.back() != nullptr);
    }

    for (int i = 0; i < Files; ++i)
    {
        threads.emplace_back(
            [&, i]
            {
                uint64_t received = 0;
                const std::string name = std::format("patches/{}.hdiff", i);
                fetched[static_cast<size_t>(i)] =
                    Fetch(*others[static_cast<size_t>(i)], name, folder.Path() / std::format("{}.hdiff", i),
                          hosted.at(name).size(), received);
            });
    }

    for (std::thread& thread : threads)
    {
        thread.join();
    }

    for (int i = 0; i < Files; ++i)
    {
        CHECK_EQ(fetched[static_cast<size_t>(i)].error_or(""), std::string());
        CHECK(FileText(folder.Path() / std::format("{}.hdiff", i)) == hosted[std::format("patches/{}.hdiff", i)]);
    }
}

TEST_CASE("content source: a cancel from another thread ends a transfer at once, stalled or streaming")
{
    const std::string zip = Bytes(ZipBytes);
    const MCScratchFolder folder(TestGroup, "cancelled");

    // Fetches with the host as set, cancelling from another thread once bytes have come: how long it took.
    const auto cancelledFetch = [&](MCTestHost& host, std::string_view name)
    {
        const auto source = SourceAt(host);
        std::atomic<uint64_t> received = 0;
        std::thread canceller(
            [&]
            {
                const auto deadline = std::chrono::steady_clock::now() + RequestTime;

                while (received == 0 && std::chrono::steady_clock::now() < deadline)
                {
                    std::this_thread::sleep_for(PollTime);
                }

                source->Cancel();
            });
        const auto start = std::chrono::steady_clock::now();
        const auto fetched = source->Fetch(ZipName, folder.Path() / name, zip.size(),
                                           [&](std::span<const char> bytes)
                                           {
                                               received += bytes.size();
                                               return true;
                                           });
        const auto took = std::chrono::steady_clock::now() - start;
        canceller.join();
        CHECK_EQ(fetched.error_or(""), std::string("stopped"));
        CHECK(received > 0);
        CHECK(std::filesystem::file_size(folder.Path() / name) < zip.size());
        return took;
    };

    // The host sends a part, then nothing: the cancel doesn't wait for the idle timeout.
    {
        MCTestHost host({{std::string(ZipName), zip}});
        constexpr int64_t StallBytes = 20'000;
        host.StallAfter(StallBytes);
        CHECK(cancelledFetch(host, "stalled.zip") < StalledCancelledWithin);
    }

    // Streaming slowly: it ends at once, not at the end of the file.
    MCTestHost host({{std::string(ZipName), zip}});
    constexpr size_t PaceBytes = 4096;
    constexpr auto PaceWait = 20ms;
    host.Pace(PaceBytes, PaceWait);
    CHECK(cancelledFetch(host, "streaming.zip") < StalledCancelledWithin);
}

TEST_CASE("content source: a reader slower than the host gets every byte in order (the transfer paused meanwhile)")
{
    // More than the transfer holds unread before it pauses (16 MB), read slowly at first.
    constexpr size_t BigBytes = size_t{40} << 20;
    const std::string big = Bytes(BigBytes);
    MCTestHost host({{std::string(ZipName), big}});
    const auto source = SourceAt(host);
    const MCScratchFolder folder(TestGroup, "slow-reader");
    constexpr auto SlowStart = 500ms;
    bool first = true;
    const auto fetched = source->Fetch(ZipName, folder.Path() / "big.zip", big.size(),
                                       [&](std::span<const char>)
                                       {
                                           if (std::exchange(first, false))
                                           {
                                               std::this_thread::sleep_for(SlowStart);
                                           }

                                           return true;
                                       });
    CHECK_EQ(fetched.error_or(""), std::string());
    CHECK(FileText(folder.Path() / "big.zip") == big);
}

TEST_CASE("content source: from a host that ignores the range, the bytes already here are skipped")
{
    const std::string zip = Bytes(ZipBytes);
    MCTestHost host({{std::string(ZipName), zip}});
    host.IgnoreRanges();
    const auto source = SourceAt(host);
    const MCScratchFolder folder(TestGroup, "ignored-range");
    const std::filesystem::path to = folder.Path() / "release-1-1.zip";
    constexpr size_t Here = 12'345;
    std::ofstream(to, std::ios::binary).write(zip.data(), Here);
    uint64_t received = 0;
    CHECK_EQ(Fetch(*source, ZipName, to, zip.size(), received).error_or(""), std::string());
    CHECK(FileText(to) == zip);
    CHECK_EQ(received, uint64_t{ZipBytes - Here});
}

TEST_CASE("content source: a missing file, or one shorter or longer than the list says, fails; so does a stop")
{
    const std::string zip = Bytes(ZipBytes);
    MCTestHost host({{std::string(ZipName), zip}});
    const auto source = SourceAt(host);
    const MCScratchFolder folder(TestGroup, "refused");
    uint64_t received = 0;
    const auto missing = Fetch(*source, "zips/none.zip", folder.Path() / "none.zip", zip.size(), received);
    CHECK(missing.error_or("").find("404") != std::string::npos);

    // Ending short, it's asked for again from there, as a lost connection's would be: the host has nothing more.
    constexpr uint64_t Extra = 10;
    const auto shortWhole = Fetch(*source, ZipName, folder.Path() / "short.zip", zip.size() + Extra, received);
    CHECK(shortWhole.error_or("").find("shorter than the list says") != std::string::npos);

    // All the hosted bytes here and more asked: the host has nothing from there on.
    const auto pastEnd = Fetch(*source, ZipName, folder.Path() / "short.zip", zip.size() + Extra, received);
    CHECK(pastEnd.error_or("").find("shorter than the list says") != std::string::npos);

    const auto longer = Fetch(*source, ZipName, folder.Path() / "long.zip", zip.size() - Extra, received);
    CHECK(longer.error_or("").find("longer than the list says") != std::string::npos);

    const auto stopped =
        source->Fetch(ZipName, folder.Path() / "stopped.zip", zip.size(), [](std::span<const char>) { return false; });
    CHECK_EQ(stopped.error_or(""), std::string("stopped"));
}

TEST_CASE("content source: a small file is read whole, one too big refused; only https, or http to this machine")
{
    const std::string release = R"({"payloadType": "x"})";
    MCTestHost host({{"release.json", release}});
    const auto source = SourceAt(host);
    CHECK_EQ(source->Read("release.json", release.size()).value_or(""), release);
    CHECK(source->Read("release.json", release.size() - 1).error_or("").find("bigger than") != std::string::npos);
    CHECK(source->Read("keys.json", release.size()).error_or("").find("404") != std::string::npos);

    const auto makes = [](std::string_view address) { return MCHttpSource::Make(address, MCMakeHttpGet).has_value(); };
    CHECK(makes("https://mechcommander-redux-downloads.mazzarin.workers.dev/content"));
    CHECK(makes("HTTPS://example.com"));
    CHECK(makes("http://127.0.0.1:8080/content/"));
    CHECK(makes("http://localhost/content"));
    CHECK(makes("http://[::1]:8080/content"));
    CHECK(!makes("http://example.com/content"));
    CHECK(!makes("http://127.0.0.1.example.com/content"));
    CHECK(!makes("http://127.0.0.1:80@evil.example/content"));
    CHECK(!makes("http://localhost@evil.example"));
    CHECK(!makes("http://127.0.0.1\\@evil.example/content"));
    CHECK(!makes("http://localhost\\evil.example/content"));
    CHECK(!makes("http://127.0.0.1 .evil.example/content"));
    CHECK(!makes("http://127.0.0.1\t/content"));
    CHECK(makes("https://example.com/content/a@b"));
    CHECK(!makes("ftp://example.com/content"));
    CHECK(!makes("https://example.com/content?release=1"));
    CHECK(!makes("example.com/content"));
    CHECK(!makes("https://"));

    CHECK(MCHttpSource::RangeFirst("bytes 100-199/1000") == uint64_t{100});
    CHECK(MCHttpSource::RangeFirst("bytes 0-0/1") == uint64_t{0});
    CHECK(!MCHttpSource::RangeFirst("bytes */1000").has_value());
    CHECK(!MCHttpSource::RangeFirst("items 1-2/3").has_value());
    CHECK(!MCHttpSource::RangeFirst("").has_value());
}

/// <summary>
/// A read (a release's list, 3.9 MB) on a slow line cut off past where any try before got: the bytes that came put off
/// giving up, though the read starts again from its first byte, so a slow line isn't given up on for its own slowness.
/// </summary>
TEST_CASE("content source: a read cut off further than any try before puts off giving up: it's read again whole, not "
          "given up on once its slow try outlasted the ride-out")
{
    const std::string zip = Bytes(ZipBytes);
    MCTestHost host({{std::string(ZipName), zip}});
    // A ride-out shorter than a stalled try's step: without the cut-off bytes counted, the first try gives up.
    const MCHttpSource::MCRetries quick{.First = 10ms, .Longest = 10ms, .RideOut = SilentStep / 2, .Jitter = 0};
    auto source = MCHttpSource::Make(host.Address(), [] { return MCMakeHttpGetWaiting(SilentStep); }, quick);
    REQUIRE(source.has_value());

    host.StallAfter(static_cast<int64_t>(ZipBytes / 2));
    CHECK_EQ((*source)->Read(ZipName, ZipBytes).value_or(""), zip);
    CHECK_EQ(host.Paths().size(), size_t{2});
    CHECK(!(*source)->HostUnreachable());
}

namespace
{
    /// <summary>Quick waits between rounds of the hosts, without jitter: three waits, so four rounds.</summary>
    const MCHttpSource::MCRetries QuickRetries{.First = 10ms, .Longest = 20ms, .RideOut = 50ms, .Jitter = 0};

    /// <summary>Each file starts from the last host it may come from: the last mirror, while it isn't passed over.</summary>
    const MCHttpSource::MCPick PickLast = [](size_t hosts) { return hosts - 1; };

    constexpr int Unavailable = 503;
    constexpr int Always = 1000;

    /// <summary>A source of <paramref name="ours"/> with <paramref name="mirrors"/>, each file starting from the last.</summary>
    std::unique_ptr<MCContentStage::MCSource> MirroredSource(MCTestHost& ours,
                                                             std::vector<std::reference_wrapper<MCTestHost>> mirrors,
                                                             const MCHttpSource::MCPick& pick = PickLast)
    {
        auto source = MCHttpSource::Make(ours.Address(), MCMakeHttpGet, QuickRetries, pick);
        REQUIRE(source.has_value());
        std::vector<std::string> addresses;

        for (const MCTestHost& mirror : mirrors)
        {
            addresses.push_back(mirror.Address());
        }

        (*source)->UseMirrors(addresses);
        return std::move(*source);
    }

    /// <summary>Counts what a checked download tells.</summary>
    struct MCCounted
    {
        uint64_t Received = 0;
        std::function<bool(uint64_t)> Count = [this](uint64_t count)
        {
            Received += count;
            return true;
        };
    };
}

TEST_CASE("content source: a file a mirror lacks comes from the next host; the key list and release.json, and any file "
          "outside lists/, zips/ and patches/, never from a mirror")
{
    const std::string zip = Bytes(ZipBytes);
    const std::string list = R"({"files": []})";
    const std::string signedFile = R"({"payloadType": "x"})";
    MCTestHost ours({{std::string(ZipName), zip},
                     {"lists/one.json", list},
                     {"keys.json", signedFile},
                     {"release.json", signedFile},
                     {"setup.exe", zip}});
    MCTestHost mirror({{"keys.json", "a mirror's"}, {"release.json", "a mirror's"}, {"setup.exe", "a mirror's"}});
    const auto source = MirroredSource(ours, {mirror});
    const MCScratchFolder folder(TestGroup, "mirror-lacks");
    uint64_t received = 0;

    CHECK_EQ(Fetch(*source, ZipName, folder.Path() / "zip.zip", zip.size(), received).error_or(""), std::string());
    CHECK(FileText(folder.Path() / "zip.zip") == zip);
    CHECK_EQ(mirror.Asked(ZipName), size_t{1});
    CHECK_EQ(ours.Asked(ZipName), size_t{1});
    CHECK_EQ(ours.Ranges().back(), std::string());
    CHECK_EQ(source->Read("lists/one.json", list.size()).value_or(""), list);
    CHECK_EQ(mirror.Asked("lists/one.json"), size_t{1});

    CHECK_EQ(source->Read("keys.json", signedFile.size()).value_or(""), signedFile);
    CHECK_EQ(source->Read("release.json", signedFile.size()).value_or(""), signedFile);
    CHECK_EQ(Fetch(*source, "setup.exe", folder.Path() / "setup.exe", zip.size(), received).error_or(""),
             std::string());
    CHECK_EQ(mirror.Paths().size(), size_t{2});
    CHECK_EQ(ours.Asked("release.json"), size_t{1});

    // Sources made from it have the mirrors too.
    const auto another = source->Another();
    REQUIRE(another != nullptr);
    CHECK_EQ(Fetch(*another, ZipName, folder.Path() / "another.zip", zip.size(), received).error_or(""), std::string());
    CHECK_EQ(mirror.Asked(ZipName), size_t{2});
}

TEST_CASE("content source: the key list and release.json come from the fallback host at once where ours fails them, "
          "through its redirect, and nothing else does; both out of reach is told as ours alone is")
{
    const std::string zip = Bytes(ZipBytes);
    const std::string signedFile = R"({"payloadType": "ours"})";
    const std::string other = R"({"payloadType": "the fallback's"})";
    MCTestHost ours({{"keys.json", signedFile}, {"release.json", signedFile}, {std::string(ZipName), zip}});
    MCTestHost mirror({{std::string(ZipName), zip}, {"keys.json", "a mirror's"}});
    MCTestHost assets({{"keys.json", other}, {"release.json", other}, {"setup.exe", zip}, {std::string(ZipName), zip}});
    MCTestHost fallback({});

    for (const std::string_view name : {"keys.json", "release.json", "setup.exe"})
    {
        fallback.Redirect(std::string(name), assets.Address() + std::string(name));
    }

    // As the game's: no pick says where the two start, whatever it answers for a mirrored file.
    auto made = MCHttpSource::Make(ours.Address(), MCMakeHttpGet, QuickRetries, PickLast, fallback.Address());
    REQUIRE(made.has_value());
    const auto& source = *made;
    const std::vector<std::string> mirrors = {mirror.Address()};
    source->UseMirrors(mirrors);

    // Which host gave the two: both from one, or "mixed".
    const auto from = [&](MCContentStage::MCSource& read) -> std::string
    {
        const auto files = read.ReadSigned("keys.json", "release.json", ZipBytes);

        if (!files)
        {
            return "neither";
        }

        if (files->KeyList != files->Releases)
        {
            return "mixed";
        }

        return files->KeyList == signedFile ? "ours" : "the fallback's";
    };

    CHECK_EQ(from(*source), std::string("ours"));
    CHECK(fallback.Paths().empty());

    // Busy, or without a file: the fallback's, with no wait and no second try of ours.
    ours.FailNext(Unavailable, 1);
    CHECK_EQ(from(*source), std::string("the fallback's"));
    CHECK_EQ(ours.Asked("keys.json"), size_t{2});
    CHECK_EQ(ours.Asked("release.json"), size_t{1});
    CHECK_EQ(fallback.Paths().size(), size_t{2});

    // Ours has the key list but not release.json: never one from each.
    MCTestHost half({{"keys.json", signedFile}});
    const auto halved = MCHttpSource::Make(half.Address(), MCMakeHttpGet, QuickRetries, {}, fallback.Address());
    REQUIRE(halved.has_value());
    CHECK_EQ(from(**halved), std::string("the fallback's"));
    CHECK_EQ(half.Asked("keys.json"), size_t{1});
    CHECK_EQ(fallback.Paths().size(), size_t{4});
    CHECK(mirror.Paths().empty());

    // Ours back: ours again.
    CHECK_EQ(from(*source), std::string("ours"));

    // Any other file never goes there, whatever it holds: not one outside the mirrored folders, nor one in them.
    const MCScratchFolder folder(TestGroup, "fallback");
    uint64_t received = 0;
    CHECK(!Fetch(*source, "setup.exe", folder.Path() / "setup.exe", zip.size(), received).has_value());
    ours.FailNext(Unavailable, Always);
    mirror.FailNext(Unavailable, Always);
    CHECK(!Fetch(*source, ZipName, folder.Path() / "zip.zip", zip.size(), received).has_value());
    CHECK(!source->Read("keys.json", ZipBytes).has_value());
    CHECK_EQ(fallback.Paths().size(), size_t{4});

    // Sources made from it have it too.
    const auto another = source->Another();
    REQUIRE(another != nullptr);
    CHECK_EQ(from(*another), std::string("the fallback's"));

    // Nothing listens at ours: the fallback's. At neither: out of reach, as with one host.
    const auto closed = [] { return std::format("http://127.0.0.1:{}{}", ClosedPort(), HostFolder); };
    const auto dead = MCHttpSource::Make(closed(), MCMakeHttpGet, QuickRetries, {}, fallback.Address());
    REQUIRE(dead.has_value());
    CHECK_EQ(from(**dead), std::string("the fallback's"));
    CHECK(!(*dead)->HostUnreachable());
    const auto nowhere = MCHttpSource::Make(closed(), MCMakeHttpGet, QuickRetries, {}, closed());
    REQUIRE(nowhere.has_value());
    CHECK_EQ(from(**nowhere), std::string("neither"));
    CHECK((*nowhere)->HostUnreachable());

    // A fallback that can't be one isn't passed over in silence.
    CHECK(!MCHttpSource::Make(ours.Address(), MCMakeHttpGet, QuickRetries, {}, "http://example.com").has_value());
}

TEST_CASE("content source: a download cut off at a mirror goes on from the next host, by range")
{
    const std::string zip = Bytes(ZipBytes);
    MCTestHost ours({{std::string(ZipName), zip}});
    MCTestHost mirror({{std::string(ZipName), zip}});
    const auto source = MirroredSource(ours, {mirror});
    const MCScratchFolder folder(TestGroup, "mirror-cut");
    const std::filesystem::path to = folder.Path() / "cut.zip";
    constexpr int64_t CutBytes = 100'000;
    mirror.CutAfter(CutBytes);
    uint64_t received = 0;

    const auto fetched = source->Fetch(ZipName, to, zip.size(),
                                       [&](std::span<const char> bytes)
                                       {
                                           mirror.Passed(bytes.size());
                                           received += bytes.size();
                                           return true;
                                       });
    CHECK_EQ(fetched.error_or(""), std::string());
    CHECK(FileText(to) == zip);
    CHECK_EQ(received, uint64_t{ZipBytes});
    REQUIRE_EQ(mirror.Ranges().size(), size_t{1});
    CHECK_EQ(mirror.Ranges()[0], std::string());
    REQUIRE_EQ(ours.Ranges().size(), size_t{1});
    constexpr std::string_view RangeStart = "bytes=";
    REQUIRE(ours.Ranges()[0].starts_with(RangeStart));
    const uint64_t from = std::stoull(ours.Ranges()[0].substr(RangeStart.size()));
    CHECK(from > 0);
    CHECK(from <= static_cast<uint64_t>(CutBytes));
}

TEST_CASE(
    "content source: a mirror's wrong bytes: the file comes again whole from another host, the mirror passed over "
    "for it; wrong on every host, it fails as not as named")
{
    const std::string zip = Bytes(ZipBytes);
    std::string wrong = zip;
    wrong[ZipBytes / 2] ^= 1;
    const MCSha256::MCDigest sha256 = MCSha256::Of(zip);
    const std::unique_ptr<MCUpdateDisk> disk = MakeDisk();
    const MCScratchFolder folder(TestGroup, "mirror-wrong");

    MCTestHost ours({{std::string(ZipName), zip}});
    MCTestHost mirror({{std::string(ZipName), wrong}});
    const auto source = MirroredSource(ours, {mirror});
    MCCounted counted;
    const std::filesystem::path to = folder.Path() / "first.zip";
    CHECK(MCContentStage::FetchChecked(*disk, *source, ZipName, to, zip.size(), sha256, counted.Count).has_value());
    CHECK(FileText(to) == zip);
    CHECK_EQ(counted.Received, uint64_t{ZipBytes});
    CHECK_EQ(mirror.Asked(ZipName), size_t{1});
    REQUIRE_EQ(ours.Ranges().size(), size_t{1});
    CHECK_EQ(ours.Ranges()[0], std::string());

    // Passed over for that file: its next copy comes from ours, though the pick says the mirror.
    CHECK(MCContentStage::FetchChecked(*disk, *source, ZipName, folder.Path() / "second.zip", zip.size(), sha256,
                                       counted.Count)
              .has_value());
    CHECK_EQ(mirror.Asked(ZipName), size_t{1});
    CHECK_EQ(ours.Asked(ZipName), size_t{2});

    // Wrong everywhere: one whole try from each host, then it fails, and nothing of it stays.
    MCTestHost badOurs({{std::string(ZipName), wrong}});
    MCTestHost badMirror({{std::string(ZipName), wrong}});
    const auto bad = MirroredSource(badOurs, {badMirror});
    MCCounted badCounted;
    const std::filesystem::path badTo = folder.Path() / "bad.zip";
    const auto refused =
        MCContentStage::FetchChecked(*disk, *bad, ZipName, badTo, zip.size(), sha256, badCounted.Count);
    REQUIRE(!refused.has_value());
    CHECK(refused.error().Kind == MCContentStage::MCFetchError::MCKind::NotAsNamed);
    CHECK(!std::filesystem::exists(badTo));
    CHECK_EQ(badOurs.Asked(ZipName), size_t{1});
    CHECK_EQ(badMirror.Asked(ZipName), size_t{1});
    CHECK_EQ(badCounted.Received, uint64_t{ZipBytes});

    // Bytes no host sent here (a whole copy left from before, or a file of none) aren't fetched again: not as named.
    MCContentFixture::Write(badTo, wrong);
    const auto leftBefore =
        MCContentStage::FetchChecked(*disk, *source, ZipName, badTo, zip.size(), sha256, counted.Count);
    REQUIRE(!leftBefore.has_value());
    CHECK(leftBefore.error().Kind == MCContentStage::MCFetchError::MCKind::NotAsNamed);
    CHECK_EQ(ours.Asked(ZipName) + mirror.Asked(ZipName), size_t{3});
    const auto empty = MCContentStage::FetchChecked(*disk, *source, "zips/empty.zip", folder.Path() / "empty.zip", 0,
                                                    sha256, counted.Count);
    REQUIRE(!empty.has_value());
    CHECK(empty.error().Kind == MCContentStage::MCFetchError::MCKind::NotAsNamed);

    // A read not as named: passed over, so it's read again from the other host; with none left, nothing's passed over.
    const std::string list = R"({"files": []})";
    std::string wrongList = list;
    wrongList[1] = '!';
    MCTestHost listOurs({{"lists/one.json", list}});
    MCTestHost listMirror({{"lists/one.json", wrongList}});
    const auto lists = MirroredSource(listOurs, {listMirror});
    CHECK_EQ(lists->Read("lists/one.json", list.size()).value_or(""), wrongList);
    CHECK(lists->PassOver("lists/one.json"));
    CHECK_EQ(lists->Read("lists/one.json", list.size()).value_or(""), list);
    CHECK(!lists->PassOver("lists/one.json"));
    CHECK_EQ(lists->Read("lists/one.json", list.size()).value_or(""), wrongList);
}

TEST_CASE("content source: every host failing: a file none has fails at once; busy hosts are tried in rounds until the "
          "ride-out has gone by; hosts out of reach are told apart, and one answering isn't")
{
    const std::string zip = Bytes(ZipBytes);
    const MCScratchFolder folder(TestGroup, "mirrors-fail");
    uint64_t received = 0;

    MCTestHost ours({{std::string(ZipName), zip}});
    MCTestHost mirror({{std::string(ZipName), zip}});
    const auto source = MirroredSource(ours, {mirror});
    const auto missing = Fetch(*source, "zips/none.zip", folder.Path() / "none.zip", zip.size(), received);
    CHECK(missing.error_or("").find("404") != std::string::npos);
    CHECK_EQ(ours.Paths().size(), size_t{1});
    CHECK_EQ(mirror.Paths().size(), size_t{1});
    CHECK(!source->HostUnreachable());

    // The tries' own time counts against the ride-out, so there are at most as many rounds as waits allow, and every
    // round asks both hosts.
    const size_t rounds = MCHttpSource::RetryWaits(QuickRetries).size() + 1;
    ours.FailNext(Unavailable, Always);
    mirror.FailNext(Unavailable, Always);
    const auto busy = Fetch(*source, ZipName, folder.Path() / "busy.zip", zip.size(), received);
    CHECK(busy.error_or("").find("503") != std::string::npos);
    const size_t busyRounds = ours.Paths().size() - 1;
    CHECK(busyRounds >= 1 && busyRounds <= rounds);
    CHECK_EQ(mirror.Paths().size(), ours.Paths().size());
    CHECK(!source->HostUnreachable());

    // The mirror lacks it and ours is busy: ours alone is tried in each round after the first.
    MCTestHost lacking({});
    MCTestHost busyOurs({{std::string(ZipName), zip}});
    busyOurs.FailNext(Unavailable, Always);
    const auto mixed = MirroredSource(busyOurs, {lacking});
    CHECK(!Fetch(*mixed, ZipName, folder.Path() / "mixed.zip", zip.size(), received).has_value());
    CHECK_EQ(lacking.Paths().size(), size_t{1});
    CHECK(busyOurs.Paths().size() >= 1 && busyOurs.Paths().size() <= rounds);
    CHECK(!mixed->HostUnreachable());

    // Nothing listens at any host: out of reach. One that answers, even with a failure, isn't.
    const auto nowhere = MCHttpSource::Make(std::format("http://127.0.0.1:{}{}", ClosedPort(), HostFolder),
                                            MCMakeHttpGet, QuickRetries, PickLast);
    REQUIRE(nowhere.has_value());
    const std::vector<std::string> closed = {std::format("http://127.0.0.1:{}{}", ClosedPort(), HostFolder)};
    (*nowhere)->UseMirrors(closed);
    CHECK(!(*nowhere)->Read("lists/one.json", ZipBytes).has_value());
    CHECK((*nowhere)->HostUnreachable());
    const std::vector<std::string> answering = {mirror.Address()};
    (*nowhere)->UseMirrors(answering);
    CHECK(!(*nowhere)->Read("lists/one.json", ZipBytes).has_value());
    CHECK(!(*nowhere)->HostUnreachable());
}

TEST_CASE("content source: mirrors that aren't https (nor http to this machine) or a folder's address, and ours again, "
          "are left out; files are spread across the hosts at random")
{
    const std::string list = R"({"files": []})";
    MCTestHost ours({{"lists/one.json", list}});
    MCTestHost mirror({{"lists/one.json", list}});
    auto source = MCHttpSource::Make(ours.Address(), MCMakeHttpGet, QuickRetries);
    REQUIRE(source.has_value());
    const std::vector<std::string> mirrors = {"http://example.com/content",
                                              "https://user@example.com/content",
                                              "https://example.com/content?mirror=1",
                                              "ftp://example.com/content",
                                              ours.Address(),
                                              mirror.Address(),
                                              mirror.Address() + "/"};
    (*source)->UseMirrors(mirrors);
    constexpr size_t Reads = 40;

    for (size_t read = 0; read < Reads; ++read)
    {
        REQUIRE_EQ((*source)->Read("lists/one.json", list.size()).value_or(""), list);
    }

    // Only ours and the mirror were asked, each at least once (all 40 on one: one chance in 2^39).
    CHECK_EQ(ours.Paths().size() + mirror.Paths().size(), Reads);
    CHECK(ours.Paths().size() > 0);
    CHECK(mirror.Paths().size() > 0);
    CHECK(MCHttpSource::Mirrored("zips/base-1.zip"));
    CHECK(MCHttpSource::Mirrored("patches/a.hdiff"));
    CHECK(MCHttpSource::Mirrored("lists/a.json"));
    CHECK(!MCHttpSource::Mirrored("release.json"));
    CHECK(!MCHttpSource::Mirrored("keys.json"));
    CHECK(!MCHttpSource::Mirrored("zipsa/b.zip"));
}

TEST_CASE(
    "content updater: the content comes from release.json's mirrors and ours: a mirror's wrong list and zip, and a "
    "patch it lacks, come from ours; the key list and release.json from ours alone; HD got later from the "
    "mirrors kept")
{
    using namespace MCContentFixture;
    constexpr uint64_t RunningBuild = 500;
    MCRelease release(TestGroup, "mirrored");
    const MCScratchFolder user(TestGroup, "mirrored-user");
    const std::filesystem::path game = release.Game.Path();
    Write(game / "Redux update" / "installed.json", MCInstalled::Text(release.Installed));
    // A file the copy lost: fetched from the base zip, which the mirror has right.
    std::filesystem::remove(game / "data" / "same.fit");

    // The zips under zips/, as the release script names them.
    MCContentList::MCList list = release.List;

    for (MCContentList::MCZip& zip : list.Zips)
    {
        zip.Name = "zips/" + zip.Name;
    }

    for (MCContentList::MCFile& file : list.Files)
    {
        file.Zip = "zips/" + file.Zip;
    }

    const std::string listText = MCContentList::Write(list);
    const std::string listName = std::format("lists/{}.json", MCSha256::Hex(MCSha256::Of(listText)));
    std::string wrongList = listText;
    wrongList[wrongList.size() / 2] ^= 1;
    const std::string base = Read(release.Host.Path() / "base-1.zip");
    const std::string update = Read(release.Host.Path() / "update-2.zip");
    std::string wrongUpdate = update;
    wrongUpdate[wrongUpdate.size() / 2] ^= 1;
    const std::string patch = Read(release.Host.Path() / "patches" / "terrain-1-2.hdiff");
    MCTestHost mirror({{listName, wrongList}, {"zips/base-1.zip", base}, {"zips/update-2.zip", wrongUpdate}});

    const KeyPair root(40);
    const KeyPair releaseKey(41);
    MCReleaseFile::MCRelease two{
        .Number = 2, .Version = "0.2.2", .List = MCSha256::Of(listText), .ListSize = listText.size()};
    two.Programs["mac"] = {.Build = RunningBuild, .Size = 1};
    const MCReleaseFile::MCReleases releases{.Format = 1, .Issue = 1, .Current = two, .Mirrors = {mirror.Address()}};
    MCTestHost ours(
        {{"keys.json", KeyList(root, 1, {releaseKey.Public})},
         {"release.json", releaseKey.Envelope(MCSignedFile::ReleaseType, MCReleaseFile::ReleasesPayload(releases))},
         {listName, listText},
         {"zips/base-1.zip", base},
         {"zips/update-2.zip", update},
         {"patches/terrain-1-2.hdiff", patch}});

    const MCContentUpdater::MCSetup setup{.GameFolder = game,
                                          .UserFolder = user.Path(),
                                          .RootKeys = {root.Public},
                                          .Platform = "mac",
                                          .RunningBuild = RunningBuild,
                                          .RunningVersion = "0.2.1 (500)"};
    // A source for each piece of work, as the updater makes them, the mirror first for every file.
    const auto source = [&]
    {
        auto made = MCHttpSource::Make(ours.Address(), MCMakeHttpGet, QuickRetries, PickLast);
        REQUIRE(made.has_value());
        return std::move(*made);
    };

    const std::unique_ptr<MCUpdateDisk> disk = MakeDisk();
    const auto offer = MCContentUpdater::Check(setup, *disk, *source());
    REQUIRE(offer.has_value());
    REQUIRE(offer->has_value());
    CHECK((*offer)->Mirrors == std::vector{mirror.Address()});
    REQUIRE(MCContentUpdater::Stage(setup, *disk, *source(), **offer, GoOn).has_value());
    REQUIRE(MCContentUpdater::Arm(setup, *disk, **offer).has_value());
    REQUIRE(MCContentSwap::Run(*disk, game).Outcome == MCContentSwap::MCOutcome::Swapped);
    release.CheckIsRelease2();

    CHECK_EQ(mirror.Asked(listName), size_t{1});
    CHECK_EQ(mirror.Asked("zips/base-1.zip"), size_t{1});
    CHECK_EQ(mirror.Asked("zips/update-2.zip"), size_t{1});
    CHECK_EQ(mirror.Asked("patches/terrain-1-2.hdiff"), size_t{1});
    CHECK_EQ(mirror.Asked("keys.json") + mirror.Asked("release.json"), size_t{0});
    CHECK_EQ(ours.Asked("keys.json"), size_t{1});
    CHECK_EQ(ours.Asked("release.json"), size_t{1});
    CHECK_EQ(ours.Asked(listName), size_t{1});
    CHECK_EQ(ours.Asked("zips/base-1.zip"), size_t{0});
    CHECK_EQ(ours.Asked("zips/update-2.zip"), size_t{1});
    CHECK_EQ(ours.Asked("patches/terrain-1-2.hdiff"), size_t{1});
    const auto kept = MCReleaseFile::ReadKept(Read(user.Path() / "update.json"));
    REQUIRE(kept.has_value());
    CHECK(kept->Mirrors == std::vector{mirror.Address()});

    // HD taken out, then got again against the release installed, which reads no release.json: the mirrors kept.
    const auto changeSets = [&](const MCContentUpdater::MCSets& sets)
    {
        REQUIRE(MCContentUpdater::Choose(*disk, game, sets).has_value());
        const auto change = MCContentUpdater::CheckSets(setup, *disk, *source());
        REQUIRE(change.has_value());
        REQUIRE(change->has_value());
        // Taking a set out alone fetches nothing; adding one plans with the mirrors kept.
        CHECK((*change)->Mirrors == (sets.contains("hd") ? std::vector{mirror.Address()} : std::vector<std::string>{}));
        REQUIRE(MCContentUpdater::Stage(setup, *disk, *source(), **change, GoOn).has_value());
        REQUIRE(MCContentUpdater::Arm(setup, *disk, **change).has_value());
        REQUIRE(MCContentSwap::Run(*disk, game).Outcome == MCContentSwap::MCOutcome::Swapped);
    };

    changeSets({"game"});
    CHECK(!std::filesystem::exists(game / "HD" / "terrain.hda"));
    changeSets({"game", "hd"});
    CHECK(Read(game / "HD" / "terrain.hda") == Text(MCFilePatchFixture::PatchNew()));
    CHECK_EQ(mirror.Asked("zips/update-2.zip"), size_t{2});
    CHECK_EQ(ours.Asked("zips/update-2.zip"), size_t{2});
    CHECK_EQ(ours.Asked("release.json"), size_t{1});
}
