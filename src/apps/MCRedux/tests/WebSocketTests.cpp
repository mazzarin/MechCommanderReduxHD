#include "stdafx.h"
#include "../MCWebSocketOpen.h"
#include "MCTest.h"
#include "lib/MCThreadKeeper.h"
#include "platform/MCSocket.h"

#include <mbedtls/base64.h>
#include <mbedtls/sha1.h>

#include <algorithm>
#include <array>
#include <cctype>
#include <chrono>
#include <cstdint>
#include <cstdlib>
#include <format>
#include <future>
#include <iostream>
#include <memory>
#include <optional>
#include <ranges>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

// Port-only (the personal build): this platform's own WebSocket (MCWebSocketMac.mm, MCWebSocketWin.cpp), which the
// internet games reach their service through because it checks the service's certificate against the system's roots
// (libdatachannel's checks none on Windows). With --websocket-service <wss address> (the fork's Windows build passes
// the games service's list), it opens that service, and refuses hosts whose certificates are bad: badssl.com's, kept
// broken on purpose by its maintainers, each a TLS server that a socket must leave before any WebSocket is asked for
// (one left unjudged is tried once more; then one that can't be reached at all, by name or TCP, or that timed out
// again, is skipped, said why: no handshake to judge).
// And, on this machine's loopback, a service whose network stalls: destroying a socket whose close can't go returns at
// once, its close finished on its own thread (Windows'), which the thread keeper joins. And one that reads: a socket's
// close has reached it, with its code, once the socket says it's finished, whatever its game does next.

namespace
{
    /// <summary>The option naming a service to open (a <c>wss://</c> address a WebSocket is answered at).</summary>
    constexpr std::string_view ServiceOption = "websocket-service";
    /// <summary>Hosts whose certificate a system that checks refuses: expired, for another name, signed by itself, from a
    /// root no system holds.</summary>
    constexpr std::array BadCertificateHosts = {
        std::string_view("wss://expired.badssl.com/"),
        std::string_view("wss://wrong.host.badssl.com/"),
        std::string_view("wss://self-signed.badssl.com/"),
        std::string_view("wss://untrusted-root.badssl.com/"),
    };

    /// <summary>How long a socket may take to open or close: past WinHTTP's 90 s a step and NSURLSession's 60.</summary>
    constexpr std::chrono::seconds Deadline{100};
    constexpr std::chrono::milliseconds PollStep{50};

    /// <summary>The scheme of a secure WebSocket's address, and the TLS port it reaches its host at.</summary>
    constexpr std::string_view SecureScheme = "wss://";
    constexpr uint16_t TlsPort = 443;
    /// <summary>How long a plain TCP connection to a host may take before the host counts as unreachable.</summary>
    constexpr int ReachWaitMs = 15000;

    /// <summary>The host of a <c>wss://</c> address (up to its port or path).</summary>
    std::string_view HostOf(std::string_view url)
    {
        if (url.starts_with(SecureScheme))
        {
            url.remove_prefix(SecureScheme.size());
        }

        return url.substr(0, url.find_first_of(":/"));
    }

    /// <summary>
    /// Why <paramref name="url"/>'s host can't be reached at all, before any TLS: its name doesn't resolve, or no TCP
    /// connection to its TLS port opens in <see cref="ReachWaitMs"/>; nothing when one opens, or when this machine has no
    /// sockets to ask with (its own fault, never a reason to skip).
    /// </summary>
    std::optional<std::string> Unreachable(std::string_view url)
    {
        const std::string_view host = HostOf(url);

        if (!MCSocket::Startup())
        {
            std::cout << std::format("  can't check {} is reachable: sockets don't start on this machine\n", host);
            return std::nullopt;
        }

        const std::optional<uint32_t> ip = MCSocket::Resolve(host);

        if (!ip.has_value())
        {
            return std::format("{}'s name doesn't resolve", host);
        }

        const MCSocket::Address to{.Ip = *ip, .Port = TlsPort};
        const MCSocket::Handle connection = MCSocket::ConnectTcp(to, ReachWaitMs);

        if (connection == MCSocket::InvalidHandle)
        {
            return std::format("no TCP connection to {} ({}) in {} ms", host, MCSocket::ToString(to), ReachWaitMs);
        }

        MCSocket::Close(connection);
        return std::nullopt;
    }

    /// <summary>What a socket did before <see cref="Deadline"/>: whether it opened, its first message, why it closed.</summary>
    struct Outcome
    {
        bool Opened = false;
        std::string FirstMessage;
        std::string WhyClosed;
    };

#if defined(__APPLE__)
    /// <summary>MCWebSocketMac's close for NSURLErrorSecureConnectionFailed, with nothing more to say.</summary>
    constexpr std::string_view MacHandshakeFailed = "NSURLErrorDomain error -1200";
#endif

    /// <summary>
    /// Whether <paramref name="outcome"/> is macOS failing the handshake before the host offered a certificate: never
    /// open, no message, a bare -1200. macOS 26 does so now and then with badssl.com's hosts (no server-trust challenge
    /// comes, so nothing was judged or trusted). Never elsewhere.
    /// </summary>
    bool RefusedBeforeCertificate(const Outcome& outcome)
    {
#if defined(__APPLE__)
        return !outcome.Opened && outcome.FirstMessage.empty() && outcome.WhyClosed == MacHandshakeFailed;
#else
        static_cast<void>(outcome);
        return false;
#endif
    }

    /// <summary>
    /// How the platform's socket closes when its host never answered in its time: WinHTTP's ERROR_WINHTTP_TIMEOUT,
    /// NSURLErrorTimedOut (what MCWebSocketWin's and MCWebSocketMac's closes end with).
    /// </summary>
#if defined(_WIN32)
    constexpr std::string_view TimedOutEnding = "(WinHTTP error 12002)";
#elif defined(__APPLE__)
    constexpr std::string_view TimedOutEnding = "NSURLErrorDomain error -1001";
#else
    constexpr std::string_view TimedOutEnding{};
#endif

    /// <summary>
    /// Whether <paramref name="outcome"/> left its host's certificate unjudged: never open, no message, neither refused
    /// for the certificate nor before it.
    /// </summary>
    bool Unjudged(const Outcome& outcome)
    {
        return !outcome.Opened && outcome.FirstMessage.empty() &&
               !outcome.WhyClosed.starts_with(MCWebSocketUntrusted) && !RefusedBeforeCertificate(outcome);
    }

    /// <summary>Whether <paramref name="outcome"/>'s socket closed waiting for its host (<see cref="TimedOutEnding"/>).</summary>
    bool TimedOut(const Outcome& outcome)
    {
        return !TimedOutEnding.empty() && outcome.WhyClosed.ends_with(TimedOutEnding);
    }

    /// <summary>
    /// A WebSocket service on this machine for one socket: it answers the handshake, then reads nothing more until asked
    /// (<see cref="Read"/>), as a service whose network stalled: what the socket sends it fills the connection's buffers,
    /// and the rest waits to go. It never answers a close, as the games service doesn't.
    /// </summary>
    class MCLocalService
    {
    public:
        MCLocalService()
        {
            REQUIRE(_Net.Startup());
            _Listener = _Net.ListenTcpOn(MCSocket::LoopbackIp, 0);
            REQUIRE(_Listener != MCSocket::InvalidHandle);
        }

        ~MCLocalService()
        {
            _Net.Close(_Connection);
            _Net.Close(_Listener);
        }

        MCLocalService(const MCLocalService&) = delete;
        MCLocalService& operator=(const MCLocalService&) = delete;

        std::string Url() { return std::format("ws://127.0.0.1:{}/local", _Net.LocalPort(_Listener)); }

        /// <summary>Moves the handshake on without waiting: the connection taken, its request read, answered.</summary>
        /// <returns>Whether the handshake is answered.</returns>
        bool Answer()
        {
            if (_Answered)
            {
                return true;
            }

            if (_Connection == MCSocket::InvalidHandle)
            {
                MCSocket::Address from;
                _Connection = _Net.AcceptTcp(_Listener, from);
                return false;
            }

            std::array<uint8_t, ReadBytes> buffer{};
            const int got = _Net.Receive(_Connection, buffer);

            if (got > 0)
            {
                _Request.append(reinterpret_cast<const char*>(buffer.data()), static_cast<size_t>(got));
            }

            if (_Request.find(HeadEnd) == std::string::npos)
            {
                return false;
            }

            const std::string answer = std::format("HTTP/1.1 101 Switching Protocols\r\nUpgrade: websocket\r\n"
                                                   "Connection: Upgrade\r\nSec-WebSocket-Accept: {}\r\n\r\n",
                                                   AcceptFor(KeyIn(_Request)));
            const std::span<const uint8_t> bytes(reinterpret_cast<const uint8_t*>(answer.data()), answer.size());
            REQUIRE(_Net.Send(_Connection, bytes) == static_cast<int>(bytes.size()));
            _Answered = true;
            return true;
        }

        /// <summary>Reads what the socket has sent since the handshake, without waiting.</summary>
        /// <returns>Whether the connection ended, nothing more to read.</returns>
        bool Read()
        {
            std::array<uint8_t, ReadBytes> buffer{};

            while (!_Ended)
            {
                const int got = _Net.Receive(_Connection, buffer);

                if (got == 0)
                {
                    return false;
                }

                _Ended = got < 0;
                _Frames.insert(_Frames.end(), buffer.begin(), buffer.begin() + std::max(got, 0));
            }

            return true;
        }

        /// <summary>What it waits for next (MCSocketTransport::Wait): the socket's connection, then what that brings.</summary>
        MCSocketTransport::MCWaiting Waiting() const
        {
            return {.Socket = _Ended                                   ? MCSocket::InvalidHandle
                              : _Connection == MCSocket::InvalidHandle ? _Listener
                                                                       : _Connection};
        }

        /// <summary>The code of the close among what was read, or none when there's no close or it has no code.</summary>
        std::optional<uint16_t> CloseCode() const
        {
            for (std::span<const uint8_t> left(_Frames); left.size() >= FrameHeadBytes + MaskBytes;)
            {
                // A frame of a client's (RFC 6455's 5.2): its kind, its length (a longer one's comes after), its mask.
                const size_t length = left[1] & LengthBits;
                REQUIRE(length <= LongestShort);
                const std::span<const uint8_t> mask = left.subspan(FrameHeadBytes, MaskBytes);
                const std::span<const uint8_t> body = left.subspan(FrameHeadBytes + MaskBytes);

                if (body.size() < length)
                {
                    break;
                }

                if ((left[0] & KindBits) == CloseKind)
                {
                    return length >= sizeof(uint16_t)
                               ? std::optional(static_cast<uint16_t>(((body[0] ^ mask[0]) << 8) | (body[1] ^ mask[1])))
                               : std::nullopt;
                }

                left = body.subspan(length);
            }

            return std::nullopt;
        }

    private:
        static constexpr size_t ReadBytes = 4096;
        static constexpr size_t FrameHeadBytes = 2;
        static constexpr size_t MaskBytes = 4;
        static constexpr uint8_t KindBits = 0x0f;
        static constexpr uint8_t CloseKind = 0x8;
        static constexpr uint8_t LengthBits = 0x7f;
        /// <summary>The longest frame whose length is in its second byte: the tests that read send no longer one.</summary>
        static constexpr size_t LongestShort = 125;
        static constexpr std::string_view HeadEnd = "\r\n\r\n";
        static constexpr std::string_view KeyField = "sec-websocket-key:";
        /// <summary>RFC 6455's: the key and this, hashed (SHA-1) and in base64, is the answer's accept.</summary>
        static constexpr std::string_view AcceptGuid = "258EAFA5-E914-47DA-95CA-C5AB0DC85B11";
        static constexpr size_t Sha1Bytes = 20;
        static constexpr size_t Base64Bytes = 64;

        /// <summary>The request's Sec-WebSocket-Key, its field's name in any case.</summary>
        static std::string KeyIn(const std::string& request)
        {
            std::string lower = request;
            std::ranges::transform(lower, lower.begin(), [](char c)
                                   { return static_cast<char>(std::tolower(static_cast<unsigned char>(c))); });
            const size_t field = lower.find(KeyField);
            REQUIRE(field != std::string::npos);
            const size_t start = request.find_first_not_of(' ', field + KeyField.size());
            return request.substr(start, request.find("\r\n", start) - start);
        }

        static std::string AcceptFor(const std::string& key)
        {
            const std::string keyed = key + std::string(AcceptGuid);
            std::array<unsigned char, Sha1Bytes> hash{};
            REQUIRE(mbedtls_sha1(reinterpret_cast<const unsigned char*>(keyed.data()), keyed.size(), hash.data()) == 0);
            std::array<unsigned char, Base64Bytes> text{};
            size_t length = 0;
            REQUIRE(mbedtls_base64_encode(text.data(), text.size(), &length, hash.data(), hash.size()) == 0);
            return std::string(reinterpret_cast<const char*>(text.data()), length);
        }

        MCSocketTransport _Net;
        MCSocket::Handle _Listener = MCSocket::InvalidHandle;
        MCSocket::Handle _Connection = MCSocket::InvalidHandle;
        std::string _Request;
        std::vector<uint8_t> _Frames;
        bool _Answered = false;
        bool _Ended = false;
    };

    /// <summary>The option giving a game that leaves the services it leaves, their addresses with a comma between.</summary>
    constexpr std::string_view LeavesOption = "websocket-leaves";
    constexpr char LeavesComma = ',';
    /// <summary>The services one game leaves, every other one to come back to: a close that isn't waited for is lost
    /// nearly every time.</summary>
    constexpr size_t Leaves = 12;
    /// <summary>
    /// The most games that leave, for each service to be told once. One, but on Windows, where a close that has gone can
    /// still be lost, busy or not: WinHTTP resets a connection as its handle closes, and Windows then drops what this
    /// test hadn't read yet. (The same calls on a laptop lost one in four, and 3 of 400 tries needed ten games or more.)
    /// </summary>
#if defined(_WIN32)
    constexpr int MostGames = 40;
#else
    constexpr int MostGames = 1;
#endif

    /// <summary>Whether a game that leaves comes back to its <paramref name="index"/>th service.</summary>
    constexpr bool ComesBack(size_t index)
    {
        return index % 2 != 0;
    }

    /// <summary>Waits until <paramref name="done"/>, looking every <paramref name="step"/>, or the deadline.</summary>
    /// <returns>Whether it was done.</returns>
    template <typename Done> bool WaitUntil(std::chrono::milliseconds step, const Done& done)
    {
        for (const auto until = std::chrono::steady_clock::now() + Deadline; !done(); std::this_thread::sleep_for(step))
        {
            if (std::chrono::steady_clock::now() >= until)
            {
                return false;
            }
        }

        return true;
    }

    /// <summary>
    /// A game that leaves <paramref name="services"/> and ends right after, as its quit does (MCInternetGame::End, then
    /// Main's JoinAll): messages sent and the close behind them, then the wait until each socket is finished. (The game
    /// waits half a second at most; here as long as it takes, so a busy machine doesn't cut it short.)
    /// </summary>
    void LeaveAndEnd(std::string_view services)
    {
        constexpr int Messages = 5;
        constexpr std::chrono::milliseconds Step{1};
        std::vector<std::unique_ptr<MCWebSocket>> sockets;

        for (const auto service : std::views::split(services, LeavesComma))
        {
            sockets.push_back(MCOpenWebSocket(std::string(service.begin(), service.end())));
            REQUIRE(sockets.back() != nullptr);
        }

        REQUIRE(WaitUntil(Step,
                          [&]
                          {
                              return std::ranges::none_of(
                                  sockets,
                                  [](const auto& socket) { return socket->GetState() == MCWebSocket::State::Opening; });
                          }));

        for (size_t i = 0; i < sockets.size(); i++)
        {
            const MCTest::Scope scope(std::format("socket {}, closed \"{}\"", i, sockets[i]->WhyClosed()));
            REQUIRE(sockets[i]->GetState() == MCWebSocket::State::Open);

            for (int message = 0; message < Messages; message++)
            {
                sockets[i]->SendText("{\"t\":\"signal\"}");
            }

            if (ComesBack(i))
            {
                sockets[i]->CloseAway();
            }
            else
            {
                sockets[i]->Close();
            }
        }

        REQUIRE(WaitUntil(
            Step, [&] { return std::ranges::all_of(sockets, [](const auto& socket) { return socket->Finished(); }); }));
        sockets.clear();
        MCThreadKeeper::Process().JoinAll();
        // Nothing of the process's own end comes between, which would give a close that hasn't gone the time to.
        std::_Exit(EXIT_SUCCESS);
    }

    /// <summary>
    /// Has a game in a process of its own leave <see cref="Leaves"/> services and end (<see cref="LeaveAndEnd"/>), and
    /// marks in <paramref name="told"/> each service its close reached, which checks its code.
    /// </summary>
    void PlayAndLeave(std::span<bool, Leaves> told)
    {
        constexpr uint16_t LeaveCode = 1000;
        // How often the game is looked at: its sockets are answered and read as soon as they've something to say.
        constexpr std::chrono::milliseconds Look{20};
        std::array<MCLocalService, Leaves> services;
        std::string addresses;

        for (MCLocalService& service : services)
        {
            addresses += (addresses.empty() ? "" : std::string(1, LeavesComma)) + service.Url();
        }

        std::future<MCTest::PeerResult> game =
            MCTest::StartPeer(MCTest::CurrentTestName(), {{std::string(LeavesOption), addresses}});

        while (game.wait_for(std::chrono::milliseconds(0)) != std::future_status::ready)
        {
            std::array<MCSocketTransport::MCWaiting, Leaves> waiting;
            std::ranges::transform(services, waiting.begin(), &MCLocalService::Waiting);
            MCSocketTransport::Wait(waiting, static_cast<int>(Look.count()));

            for (MCLocalService& service : services)
            {
                if (service.Answer())
                {
                    service.Read();
                }
            }
        }

        const auto [ended, output] = game.get();
        const MCTest::Scope gameScope(std::format("the game's process:\n{}", output));
        REQUIRE(ended);

        // The game is gone: what its sockets had sent by then is all there is.
        for (size_t i = 0; i < services.size(); i++)
        {
            const MCTest::Scope scope(std::format("service {}", i));
            CHECK(WaitUntil(Look, [&] { return services[i].Read(); }));

            if (const std::optional<uint16_t> code = services[i].CloseCode(); code.has_value())
            {
                CHECK_EQ(*code, ComesBack(i) ? MCWebSocketAwayCode : LeaveCode);
                told[i] = true;
            }
        }
    }

    /// <summary>Opens <paramref name="url"/> and waits until a message arrives, it closes, or the deadline.</summary>
    Outcome Try(std::string_view url)
    {
        const std::unique_ptr<MCWebSocket> socket = MCOpenWebSocket(std::string(url));
        Outcome outcome;

        for (const auto until = std::chrono::steady_clock::now() + Deadline; std::chrono::steady_clock::now() < until;
             std::this_thread::sleep_for(PollStep))
        {
            const MCWebSocket::State state = socket->GetState();
            outcome.Opened = outcome.Opened || state == MCWebSocket::State::Open;

            std::vector<MCWebSocket::Message> messages = socket->Take();

            if (!messages.empty())
            {
                outcome.Opened = true;
                outcome.FirstMessage = std::move(messages.front().Data);
                socket->Close();
                return outcome;
            }

            if (state == MCWebSocket::State::Closed)
            {
                outcome.WhyClosed = socket->WhyClosed();
                return outcome;
            }
        }

        outcome.WhyClosed = "still waiting at the deadline";
        socket->Close();
        return outcome;
    }
}

TEST_CASE("tool: --websocket-service <address> checks this platform's WebSocket opens the service, and refuses hosts "
          "whose certificates are bad")
{
    const auto service = MCTest::Option(ServiceOption);

    if (!service.has_value())
    {
        return;
    }

    // The service: open, and its first message (the games service's list says its games).
    const Outcome good = Try(*service);
    const MCTest::Scope goodScope(std::format("the service: opened {}, first message \"{}\", closed \"{}\"",
                                              good.Opened, good.FirstMessage, good.WhyClosed));
    CHECK(good.Opened);
    CHECK(!good.FirstMessage.empty());

    for (const std::string_view host : BadCertificateHosts)
    {
        Outcome bad = Try(host);

        // badssl.com is someone else's: a socket that neither opened nor was refused for the certificate may have met
        // the host's bad moment (WinHTTP timed out on GitHub's runners, 20 Nov, a plain TCP connection opening at once
        // after), so it's tried once more. Still unjudged, when the host can't be reached at all (no name, no TCP
        // connection) or the socket timed out waiting for it again, there was no handshake to judge, so it's skipped,
        // said why. A socket that opens, or one that reached the host and closed for anything but the certificate or
        // the time, still fails.
        if (Unjudged(bad))
        {
            std::cout << std::format("  {}: closed \"{}\", tried again\n", host, bad.WhyClosed);
            bad = Try(host);
        }

        if (Unjudged(bad))
        {
            std::optional<std::string> why = Unreachable(host);

            if (!why.has_value() && TimedOut(bad))
            {
                why = "its socket timed out waiting for it twice";
            }

            if (why.has_value())
            {
                std::cout << std::format("  (skipped {}: {}; the socket closed \"{}\")\n", host, *why, bad.WhyClosed);
                continue;
            }
        }

        const bool beforeCertificate = RefusedBeforeCertificate(bad);

        const std::string said = std::format("{}: opened {}, closed \"{}\"", host, bad.Opened, bad.WhyClosed);
        // How each closed, passing or not.
        std::cout << "  "
                  << (beforeCertificate ? std::format("{}: refused before its certificate (macOS -1200)", host) : said)
                  << "\n";
        const MCTest::Scope badScope(said);
        CHECK(!bad.Opened);
        CHECK(bad.FirstMessage.empty());
        CHECK(beforeCertificate || bad.WhyClosed.starts_with(MCWebSocketUntrusted));
    }
}

TEST_CASE("websocket: destroying a socket whose close can't go (its network stalled) returns at once, the close "
          "finishing off the game's thread")
{
    constexpr auto OpenPatience = std::chrono::seconds(10);
    // Far under the second Windows' close waits for a stalled network (its LeaveWait).
    constexpr auto AtOnce = std::chrono::milliseconds(250);
    // For its first sends to fill the connection's buffers.
    constexpr auto Filling = std::chrono::milliseconds(200);
    // More than the loopback's buffers hold, less than the most a socket lets wait to go (8 MB).
    constexpr size_t Messages = 7;
    constexpr size_t MessageBytes = size_t{1} << 20;
    MCLocalService service;
    std::unique_ptr<MCWebSocket> socket = MCOpenWebSocket(service.Url());
    REQUIRE(socket != nullptr);

    // Its handshake answered: it opens.
    for (const auto until = std::chrono::steady_clock::now() + OpenPatience;
         socket->GetState() == MCWebSocket::State::Opening && std::chrono::steady_clock::now() < until;
         std::this_thread::sleep_for(PollStep / 10))
    {
        service.Answer();
    }

    const MCTest::Scope scope(std::format("closed \"{}\"", socket->WhyClosed()));
    REQUIRE(socket->GetState() == MCWebSocket::State::Open);

    // More than the connection holds, sent to a service that reads none of it: the rest waits to go.
    const std::vector<uint8_t> message(MessageBytes, 0x5a);

    for (size_t i = 0; i < Messages; i++)
    {
        socket->SendBinary(message);
    }

    std::this_thread::sleep_for(Filling);
    CHECK(socket->Unsent() > 0);
    CHECK(socket->GetState() == MCWebSocket::State::Open);

    // Closed: its close can't go after what waits. (Windows' tries for a second; the Mac's session cancels.)
    socket->Close();
    CHECK(socket->GetState() == MCWebSocket::State::Closed);
#ifdef _WIN32
    CHECK(!socket->Finished());
#endif
    const auto before = std::chrono::steady_clock::now();
    socket.reset();
    CHECK(std::chrono::steady_clock::now() - before < AtOnce);

    // Its thread finishes the close on its own, and the keeper joins it.
    MCThreadKeeper::Process().JoinAll();
    CHECK_EQ(MCThreadKeeper::Process().Kept(), size_t{0});
}

TEST_CASE("websocket: a player's leave and a host's coming back reach the service with their codes, messages waiting "
          "before them, though the game ends right after")
{
    if (const auto services = MCTest::Option(LeavesOption); services.has_value())
    {
        LeaveAndEnd(*services);
        return;
    }

    std::array<bool, Leaves> told{};

    for (int game = 0; game < MostGames && std::ranges::contains(told, false); game++)
    {
        PlayAndLeave(told);
    }

    CHECK_EQ(std::ranges::count(told, true), std::ssize(told));
}
