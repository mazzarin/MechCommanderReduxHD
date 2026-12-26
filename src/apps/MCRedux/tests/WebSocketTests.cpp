#include "stdafx.h"
#include "../MCWebSocketOpen.h"
#include "MCTest.h"
#include "lib/MCThreadKeeper.h"
#include "network/MCGamesList.h"
#include "platform/MCSocket.h"

#include <mbedtls/base64.h>
#include <mbedtls/sha1.h>

#ifndef _WIN32
#include "../MCWebSocketCurl.h"
#include "MCScratchFolder.h"
#include "MCTestTlsServer.h"
#include "MCTestTrust.h"
#endif

#include <algorithm>
#include <array>
#include <cctype>
#include <chrono>
#include <cstdint>
#include <cstdlib>
#include <format>
#include <future>
#include <iostream>
#include <limits>
#include <memory>
#include <optional>
#include <ranges>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

// Port-only (the personal build): this platform's own WebSocket (MCWebSocketMac.mm, MCWebSocketWin.cpp,
// MCWebSocketCurl.cpp), which the internet games reach their service through because it checks the service's certificate
// against the system's roots (libdatachannel's checks none on Windows). With --websocket-service <wss address> (the fork's Windows build passes
// the games service's list), it opens that service, and refuses hosts whose certificates are bad: badssl.com's, kept
// broken on purpose by its maintainers, each a TLS server that a socket must leave before any WebSocket is asked for
// (one left unjudged is tried once more; then one that can't be reached at all, by name or TCP, or that timed out
// again, is skipped, said why: no handshake to judge).
// And, on this machine's loopback, a service whose network stalls: destroying a socket whose close can't go returns at
// once, its close finished on its own thread (Windows'), which the thread keeper joins. And one that reads: a socket's
// close has reached it, with its code, once the socket says it's finished, whatever its game does next.
// The Mac's tests have Linux's socket, over curl, beside their own, and run all of these on both; what's curl's alone
// (how it takes messages in pieces, closes, limits and failures) has tests of its own, there and on Linux.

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
#endif
#if !defined(_WIN32)
    /// <summary>And curl's CURLE_OPERATION_TIMEDOUT (MCWebSocketCurl's).</summary>
    constexpr std::string_view CurlTimedOutEnding = "(libcurl error 28)";
#endif

    /// <summary>A kind of socket the tests open, as <see cref="MCOpenWebSocket"/> does.</summary>
    struct MCKind
    {
        std::string Name;
        MCWebSocketOpener Open;
        std::string_view TimedOutEnding;
    };

    /// <summary>This platform's own socket, and on the Mac curl's, which is Linux's own.</summary>
    std::vector<MCKind> Kinds()
    {
        std::vector<MCKind> kinds;
#if defined(_WIN32) || defined(__APPLE__)
        kinds.push_back({.Name = "platform", .Open = &MCOpenWebSocket, .TimedOutEnding = TimedOutEnding});
#endif
#if !defined(_WIN32)
        kinds.push_back({.Name = "curl",
                         .Open = [](const std::string& url) { return MCOpenCurlWebSocket(url); },
                         .TimedOutEnding = CurlTimedOutEnding});
#endif
        return kinds;
    }

    /// <summary>
    /// Whether <paramref name="outcome"/> left its host's certificate unjudged: never open, no message, neither refused
    /// for the certificate nor before it.
    /// </summary>
    bool Unjudged(const Outcome& outcome)
    {
        return !outcome.Opened && outcome.FirstMessage.empty() &&
               !outcome.WhyClosed.starts_with(MCWebSocketUntrusted) && !RefusedBeforeCertificate(outcome);
    }

    /// <summary>Whether <paramref name="outcome"/>'s socket, a <paramref name="kind"/>, closed waiting for its host.</summary>
    bool TimedOut(const Outcome& outcome, const MCKind& kind)
    {
        return outcome.WhyClosed.ends_with(kind.TimedOutEnding);
    }

    /// <summary>A WebSocket's frame, whole (RFC 6455's 5.2).</summary>
    struct MCFrame
    {
        uint8_t Kind = 0;
        bool Final = false;
        std::string Data;

        friend bool operator==(const MCFrame&, const MCFrame&) = default;
    };

    constexpr uint8_t ContinuedKind = 0x0;
    constexpr uint8_t TextKind = 0x1;
    constexpr uint8_t BinaryKind = 0x2;
    constexpr uint8_t CloseKind = 0x8;
    constexpr uint8_t PingKind = 0x9;
    constexpr uint8_t PongKind = 0xa;
    // A frame's first byte: its kind, and whether it ends its message. Its second: its length, or one of two that say it
    // comes after, in 2 bytes or 8; and whether it's masked, as a client's are.
    constexpr uint8_t KindBits = 0x0f;
    constexpr uint8_t FinalBit = 0x80;
    constexpr uint8_t MaskedBit = 0x80;
    constexpr uint8_t LengthBits = 0x7f;
    constexpr size_t LongestShort = 125;
    constexpr uint8_t LengthIn2 = 126;
    constexpr uint8_t LengthIn8 = 127;
    constexpr size_t LongestIn2 = 0xffff;
    constexpr size_t FrameHeadBytes = 2;
    constexpr size_t MaskBytes = 4;
    constexpr int ByteBits = 8;

    /// <summary>The last <paramref name="bytes"/> bytes of <paramref name="number"/>, the highest first.</summary>
    std::string BigEndian(uint64_t number, size_t bytes)
    {
        std::string text;

        for (size_t left = bytes; left > 0; left--)
        {
            text += static_cast<char>(number >> ((left - 1) * ByteBits));
        }

        return text;
    }

    uint64_t FromBigEndian(std::span<const uint8_t> bytes)
    {
        uint64_t number = 0;

        for (const uint8_t byte : bytes)
        {
            number = number << ByteBits | byte;
        }

        return number;
    }

    /// <summary>The head of a service's frame of <paramref name="length"/> bytes.</summary>
    std::string FrameHead(uint8_t kind, size_t length, bool final = true)
    {
        std::string head(1, static_cast<char>(kind | (final ? FinalBit : 0)));

        if (length <= LongestShort)
        {
            return head + static_cast<char>(length);
        }

        const bool in2 = length <= LongestIn2;
        return head + static_cast<char>(in2 ? LengthIn2 : LengthIn8) +
               BigEndian(length, in2 ? sizeof(uint16_t) : sizeof(uint64_t));
    }

    std::string Framed(uint8_t kind, std::string_view data, bool final = true)
    {
        return FrameHead(kind, data.size(), final) + std::string(data);
    }

    /// <summary>A close's bytes: its code, then its reason.</summary>
    std::string CloseData(uint16_t code, std::string_view reason = {})
    {
        return BigEndian(code, sizeof(code)) + std::string(reason);
    }

    constexpr std::string_view HeadEnd = "\r\n\r\n";

    /// <summary>A service's answer to the handshake that <paramref name="request"/> asks.</summary>
    std::string HandshakeAnswer(const std::string& request)
    {
        constexpr std::string_view KeyField = "sec-websocket-key:";
        // RFC 6455's: the key and this, hashed (SHA-1) and in base64, is the answer's accept.
        constexpr std::string_view AcceptGuid = "258EAFA5-E914-47DA-95CA-C5AB0DC85B11";
        constexpr size_t Sha1Bytes = 20;
        constexpr size_t Base64Bytes = 64;
        // The key's field, its name in any case.
        std::string lower = request;
        std::ranges::transform(lower, lower.begin(),
                               [](char c) { return static_cast<char>(std::tolower(static_cast<unsigned char>(c))); });
        const size_t field = lower.find(KeyField);
        REQUIRE(field != std::string::npos);
        const size_t start = request.find_first_not_of(' ', field + KeyField.size());
        const std::string keyed = request.substr(start, request.find("\r\n", start) - start) + std::string(AcceptGuid);
        std::array<unsigned char, Sha1Bytes> hash{};
        REQUIRE(mbedtls_sha1(reinterpret_cast<const unsigned char*>(keyed.data()), keyed.size(), hash.data()) == 0);
        std::array<unsigned char, Base64Bytes> accept{};
        size_t length = 0;
        REQUIRE(mbedtls_base64_encode(accept.data(), accept.size(), &length, hash.data(), hash.size()) == 0);
        return std::format("HTTP/1.1 101 Switching Protocols\r\nUpgrade: websocket\r\nConnection: Upgrade\r\n"
                           "Sec-WebSocket-Accept: {}\r\n\r\n",
                           std::string_view(reinterpret_cast<const char*>(accept.data()), length));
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

        /// <summary>Takes the connection and reads its request, without waiting.</summary>
        /// <returns>Whether the request has come whole.</returns>
        bool Take()
        {
            if (_Request.contains(HeadEnd))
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

            return _Request.contains(HeadEnd);
        }

        /// <summary>Moves the handshake on without waiting: the request taken (<see cref="Take"/>), then answered.</summary>
        /// <returns>Whether the handshake is answered.</returns>
        bool Answer()
        {
            if (!_Answered && Take())
            {
                REQUIRE(Send(HandshakeAnswer(_Request)));
                _Answered = true;
            }

            return _Answered;
        }

        /// <summary>
        /// Sends <paramref name="bytes"/> as they are, <paramref name="piece"/> at a time, waiting for the socket to take
        /// them.
        /// </summary>
        /// <returns>Whether it took them all: not when the connection has ended.</returns>
        bool Send(std::string_view bytes, size_t piece = std::string_view::npos)
        {
            while (!bytes.empty())
            {
                const std::string_view next = bytes.substr(0, piece);
                const int went = _Net.Send(_Connection, {reinterpret_cast<const uint8_t*>(next.data()), next.size()});

                if (went < 0)
                {
                    return false;
                }

                if (went == 0)
                {
                    std::array waiting{MCSocketTransport::MCWaiting{.Socket = _Connection, .Write = true}};
                    constexpr int Look = 20;
                    MCSocketTransport::Wait(waiting, Look);
                }

                bytes.remove_prefix(static_cast<size_t>(went));
            }

            return true;
        }

        /// <summary>Ends the connection, with no word of it to the socket's end.</summary>
        void Cut()
        {
            _Net.Close(std::exchange(_Connection, MCSocket::InvalidHandle));
            _Ended = true;
        }

        /// <summary>
        /// Reads what the socket has sent since the handshake, without waiting: all of it, or about
        /// <paramref name="most"/> bytes.
        /// </summary>
        /// <returns>Whether the connection ended, nothing more to read.</returns>
        bool Read(size_t most = std::numeric_limits<size_t>::max())
        {
            std::array<uint8_t, ReadBytes> buffer{};

            for (const size_t had = _Frames.size(); !_Ended && _Frames.size() - had < most;)
            {
                const int got = _Net.Receive(_Connection, buffer);

                if (got == 0)
                {
                    return false;
                }

                _Ended = got < 0;
                _Frames.insert(_Frames.end(), buffer.begin(), buffer.begin() + std::max(got, 0));
            }

            return _Ended;
        }

        /// <summary>What it waits for next (MCSocketTransport::Wait): the socket's connection, then what that brings.</summary>
        MCSocketTransport::MCWaiting Waiting() const
        {
            return {.Socket = _Ended                                   ? MCSocket::InvalidHandle
                              : _Connection == MCSocket::InvalidHandle ? _Listener
                                                                       : _Connection};
        }

        /// <summary>How many bytes were read since the handshake.</summary>
        size_t Bytes() const { return _Frames.size(); }

        /// <summary>The code of the close among what was read, or none when there's no close or it has no code.</summary>
        std::optional<uint16_t> CloseCode() const
        {
            const std::vector<MCFrame> frames = Frames();
            const auto close = std::ranges::find(frames, CloseKind, &MCFrame::Kind);

            if (close == frames.end() || close->Data.size() < sizeof(uint16_t))
            {
                return std::nullopt;
            }

            return static_cast<uint16_t>(
                FromBigEndian({reinterpret_cast<const uint8_t*>(close->Data.data()), sizeof(uint16_t)}));
        }

        /// <summary>The whole frames among what was read, in order, their masks off.</summary>
        std::vector<MCFrame> Frames() const
        {
            std::vector<MCFrame> frames;

            for (std::span<const uint8_t> left(_Frames); left.size() >= FrameHeadBytes;)
            {
                REQUIRE((left[1] & MaskedBit) != 0);
                const uint8_t said = left[1] & LengthBits;
                const size_t lengthBytes = said == LengthIn2   ? sizeof(uint16_t)
                                           : said == LengthIn8 ? sizeof(uint64_t)
                                                               : 0;

                if (left.size() < FrameHeadBytes + lengthBytes + MaskBytes)
                {
                    break;
                }

                const size_t length =
                    lengthBytes == 0 ? said
                                     : static_cast<size_t>(FromBigEndian(left.subspan(FrameHeadBytes, lengthBytes)));
                const std::span<const uint8_t> mask = left.subspan(FrameHeadBytes + lengthBytes, MaskBytes);
                const std::span<const uint8_t> body = left.subspan(FrameHeadBytes + lengthBytes + MaskBytes);

                if (body.size() < length)
                {
                    break;
                }

                MCFrame frame{.Kind = static_cast<uint8_t>(left[0] & KindBits), .Final = (left[0] & FinalBit) != 0};
                frame.Data.reserve(length);

                for (size_t i = 0; i < length; i++)
                {
                    frame.Data += static_cast<char>(body[i] ^ mask[i % MaskBytes]);
                }

                frames.push_back(std::move(frame));
                left = body.subspan(length);
            }

            return frames;
        }

    private:
        static constexpr size_t ReadBytes = 4096;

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
    /// <summary>And the kind of socket it leaves by (<see cref="MCKind::Name"/>).</summary>
    constexpr std::string_view KindOption = "websocket-kind";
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
    void LeaveAndEnd(const MCWebSocketOpener& open, std::string_view services)
    {
        constexpr int Messages = 5;
        constexpr std::chrono::milliseconds Step{1};
        std::vector<std::unique_ptr<MCWebSocket>> sockets;

        for (const auto service : std::views::split(services, LeavesComma))
        {
            sockets.push_back(open(std::string(service.begin(), service.end())));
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
    void PlayAndLeave(const MCKind& kind, std::span<bool, Leaves> told)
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

        std::future<MCTest::PeerResult> game = MCTest::StartPeer(
            MCTest::CurrentTestName(), {{std::string(LeavesOption), addresses}, {std::string(KindOption), kind.Name}});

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
    Outcome Try(const MCWebSocketOpener& open, std::string_view url)
    {
        const std::unique_ptr<MCWebSocket> socket = open(std::string(url));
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

    /// <summary>
    /// Checks a <paramref name="kind"/>'s socket opens <paramref name="service"/> and refuses
    /// <see cref="BadCertificateHosts"/>.
    /// </summary>
    void CheckCertificatesAreJudged(const MCKind& kind, std::string_view service)
    {
        // The service: open, and its first message (the games service's list says its games).
        const Outcome good = Try(kind.Open, service);
        const MCTest::Scope goodScope(std::format("the service: opened {}, first message \"{}\", closed \"{}\"",
                                                  good.Opened, good.FirstMessage, good.WhyClosed));
        CHECK(good.Opened);
        CHECK(!good.FirstMessage.empty());

        for (const std::string_view host : BadCertificateHosts)
        {
            Outcome bad = Try(kind.Open, host);

            // badssl.com is someone else's: a socket that neither opened nor was refused for the certificate may have met
            // the host's bad moment (WinHTTP timed out on GitHub's runners, 20 Nov, a plain TCP connection opening at once
            // after), so it's tried once more. Still unjudged, when the host can't be reached at all (no name, no TCP
            // connection) or the socket timed out waiting for it again, there was no handshake to judge, so it's skipped,
            // said why. A socket that opens, or one that reached the host and closed for anything but the certificate or
            // the time, still fails.
            if (Unjudged(bad))
            {
                std::cout << std::format("  {}: closed \"{}\", tried again\n", host, bad.WhyClosed);
                bad = Try(kind.Open, host);
            }

            if (Unjudged(bad))
            {
                std::optional<std::string> why = Unreachable(host);

                if (!why.has_value() && TimedOut(bad, kind))
                {
                    why = "its socket timed out waiting for it twice";
                }

                if (why.has_value())
                {
                    std::cout << std::format("  (skipped {}: {}; the socket closed \"{}\")\n", host, *why,
                                             bad.WhyClosed);
                    continue;
                }
            }

            const bool beforeCertificate = RefusedBeforeCertificate(bad);

            const std::string said = std::format("{}: opened {}, closed \"{}\"", host, bad.Opened, bad.WhyClosed);
            // How each closed, passing or not.
            std::cout << "  "
                      << (beforeCertificate ? std::format("{}: refused before its certificate (macOS -1200)", host)
                                            : said)
                      << "\n";
            const MCTest::Scope badScope(said);
            CHECK(!bad.Opened);
            CHECK(bad.FirstMessage.empty());
            CHECK(beforeCertificate || bad.WhyClosed.starts_with(MCWebSocketUntrusted));
        }
    }

    /// <summary>Checks a socket of <paramref name="open"/>'s, its network stalled, is destroyed at once.</summary>
    void CheckStalledCloseIsLeft(const MCWebSocketOpener& open)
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
        std::unique_ptr<MCWebSocket> socket = open(service.Url());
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
}

TEST_CASE("tool: --websocket-service <address> checks this platform's WebSocket opens the service, and refuses hosts "
          "whose certificates are bad")
{
    const auto service = MCTest::Option(ServiceOption);

    if (!service.has_value())
    {
        return;
    }

    for (const MCKind& kind : Kinds())
    {
        const MCTest::Scope scope(kind.Name);
        CheckCertificatesAreJudged(kind, *service);
    }
}

TEST_CASE("websocket: destroying a socket whose close can't go (its network stalled) returns at once, the close "
          "finishing off the game's thread")
{
    for (const MCKind& kind : Kinds())
    {
        const MCTest::Scope scope(kind.Name);
        CheckStalledCloseIsLeft(kind.Open);
    }
}

TEST_CASE("websocket: a player's leave and a host's coming back reach the service with their codes, messages waiting "
          "before them, though the game ends right after")
{
    const std::vector<MCKind> kinds = Kinds();

    if (const auto services = MCTest::Option(LeavesOption); services.has_value())
    {
        const auto kind = std::ranges::find(kinds, MCTest::Option(KindOption).value_or(""), &MCKind::Name);
        REQUIRE(kind != kinds.end());
        LeaveAndEnd(kind->Open, *services);
        return;
    }

    for (const MCKind& kind : kinds)
    {
        const MCTest::Scope scope(kind.Name);
        std::array<bool, Leaves> told{};

        for (int game = 0; game < MostGames && std::ranges::contains(told, false); game++)
        {
            PlayAndLeave(kind, told);
        }

        CHECK_EQ(std::ranges::count(told, true), std::ssize(told));
    }
}

// Port-only (Linux): curl's socket alone, on Linux and in the Mac's tests; those of what a socket takes and how its
// service closes it are the Mac's own socket's too.
#ifndef _WIN32

namespace
{
    using namespace MCTestTls;
    using namespace std::chrono_literals;

    constexpr std::string_view TestGroup = "mc_websocket";
    constexpr auto Step = 1ms;
    constexpr size_t MostMessage = size_t{1} << 20;
    constexpr size_t MostUnread = size_t{4} << 20;
    constexpr size_t MostUnsent = size_t{8} << 20;
    /// <summary>How many of <see cref="MostMessage"/> are more than the loopback's buffers hold.</summary>
    constexpr size_t PastBuffers = 7;
    constexpr uint16_t LeaveCode = 1000;
    constexpr uint16_t TooBigCode = 1009;
    /// <summary>A code of the application's own, as the games service closes with.</summary>
    constexpr uint16_t ServiceCode = 4001;
    /// <summary>
    /// Waits no test means to see the end of: a busy machine can't end one early, and a test that needs another limit to
    /// work gives up (<see cref="Deadline"/>) before one of these ends the socket in its place.
    /// </summary>
    constexpr auto Never = 3 * Deadline;
    constexpr MCCurlSocketWaits Patient{.Step = Never, .Silence = Never, .Leave = Never, .LeaveMost = Never};
    /// <summary>A wait a test does mean to see the end of.</summary>
    constexpr auto Brief = 200ms;

    /// <summary>Waits until <paramref name="done"/>, <paramref name="service"/> answering and reading meanwhile.</summary>
    template <typename Done> bool Serve(MCLocalService& service, const Done& done)
    {
        return WaitUntil(Step,
                         [&]
                         {
                             if (service.Answer())
                             {
                                 service.Read();
                             }

                             return done();
                         });
    }

    bool Closed(const MCWebSocket& socket)
    {
        return socket.GetState() == MCWebSocket::State::Closed;
    }

    /// <summary>Has <paramref name="service"/> answer <paramref name="socket"/>, which opens.</summary>
    void OpenTo(MCLocalService& service, const MCWebSocket& socket)
    {
        REQUIRE(WaitUntil(Step,
                          [&]
                          {
                              service.Answer();
                              return socket.GetState() != MCWebSocket::State::Opening;
                          }));
        const MCTest::Scope scope(std::format("closed \"{}\"", socket.WhyClosed()));
        REQUIRE(socket.GetState() == MCWebSocket::State::Open);
    }

    /// <summary>A message of <paramref name="bytes"/> bytes, unlike another's of another <paramref name="seed"/>.</summary>
    std::string Pattern(size_t bytes, size_t seed)
    {
        constexpr size_t Letters = 26;
        // (A length no power of two, so a piece lost or sent twice shows.)
        constexpr size_t Row = 251;
        std::string text(bytes, '\0');

        for (size_t i = 0; i < bytes; i++)
        {
            text[i] = static_cast<char>('a' + (i % Row + i / Row + seed) % Letters);
        }

        return text;
    }

    void SendBinary(MCWebSocket& socket, std::string_view data)
    {
        socket.SendBinary({reinterpret_cast<const uint8_t*>(data.data()), data.size()});
    }

    /// <summary>A message as the frame it would come in, to compare.</summary>
    MCFrame Whole(uint8_t kind, std::string data)
    {
        return {.Kind = kind, .Final = true, .Data = std::move(data)};
    }

    /// <summary>The next <paramref name="count"/> messages, or those that came before it closed.</summary>
    std::vector<MCFrame> Taken(MCWebSocket& socket, size_t count)
    {
        std::vector<MCFrame> taken;
        CHECK(WaitUntil(Step,
                        [&]
                        {
                            // (Closed is read first: what came before it is there by then.)
                            const bool closed = Closed(socket);

                            for (MCWebSocket::Message& message : socket.Take())
                            {
                                taken.push_back(Whole(message.Binary ? BinaryKind : TextKind, std::move(message.Data)));
                            }

                            return closed || taken.size() >= count;
                        }));
        return taken;
    }

    /// <summary>
    /// Sends <see cref="PastBuffers"/> messages of <see cref="MostMessage"/> bytes (each <see cref="Pattern"/>'s of its
    /// number), which <paramref name="service"/> reads none of, until the network is full: one is under way, and more
    /// wait behind it.
    /// </summary>
    void FillNetwork(MCLocalService& service, MCWebSocket& socket)
    {
        for (size_t i = 0; i < PastBuffers; i++)
        {
            SendBinary(socket, Pattern(MostMessage, i));
        }

        REQUIRE(WaitUntil(Step,
                          [&]
                          {
                              service.Read(1);
                              return service.Bytes() > 0;
                          }));
        // Nothing tells that it's full.
        constexpr auto Filling = 200ms;
        std::this_thread::sleep_for(Filling);
        REQUIRE(socket.Unsent() > MostMessage);
    }

    /// <summary>
    /// Checks <paramref name="service"/> gets <paramref name="expected"/> and then the end of the socket's side, that the
    /// socket still takes what the service sends, and that it's finished once the service has ended its own side.
    /// </summary>
    void CheckLeaves(MCLocalService& service, const MCWebSocket& socket, const std::vector<MCFrame>& expected)
    {
        REQUIRE(WaitUntil(Step, [&] { return service.Read(); }));
        const std::vector<MCFrame> got = service.Frames();
        CHECK_EQ(got.size(), expected.size());
        CHECK(got == expected);
        // More than the loopback's buffers hold: only a connection that's still read takes it. One closed at once would
        // be reset by what the service sends, and could lose what the service hadn't read.
        CHECK(service.Send(Framed(BinaryKind, Pattern(MostMessage, 0))));
        service.Cut();
        CHECK(WaitUntil(Step, [&] { return socket.Finished(); }));
    }
}

TEST_CASE("websocket: a message in several frames comes whole, a ping between them answered, however the bytes are "
          "cut up")
{
    const std::string binary("\0\x01\xff", 3);
    const std::string stream = Framed(TextKind, "one ", false) + Framed(PingKind, "are you there") +
                               Framed(ContinuedKind, "two ", false) + Framed(PongKind, "never asked for") +
                               Framed(ContinuedKind, "three") + Framed(BinaryKind, binary) + Framed(TextKind, "last");
    const std::vector<MCFrame> expected = {Whole(TextKind, "one two three"), Whole(BinaryKind, binary),
                                           Whole(TextKind, "last")};

    for (const MCKind& kind : Kinds())
    {
        for (const size_t piece : {size_t{1}, stream.size()})
        {
            const MCTest::Scope scope(std::format("{}, {} bytes at a time", kind.Name, piece));
            MCLocalService service;
            const auto socket = kind.Open(service.Url());
            OpenTo(service, *socket);
            CHECK(service.Send(stream, piece));
            CHECK(Taken(*socket, expected.size()) == expected);
            CHECK(Serve(service, [&] { return !service.Frames().empty(); }));
            CHECK(service.Frames() == std::vector{Whole(PongKind, "are you there")});
        }
    }
}

TEST_CASE("websocket: messages of every kind of length come and go whole and in order, those sent before it opened "
          "too")
{
    constexpr std::array Lengths = {size_t{1},      LongestShort, LongestShort + 1, LongestShort + 2,
                                    LongestIn2 - 1, LongestIn2,   LongestIn2 + 1,   MostMessage};
    std::vector<MCFrame> expected;
    std::string stream;
    size_t sentBytes = 0;

    for (const size_t length : Lengths)
    {
        const uint8_t kind = expected.size() % 2 == 0 ? TextKind : BinaryKind;
        expected.push_back(Whole(kind, Pattern(length, expected.size())));
        stream += Framed(kind, expected.back().Data);
        sentBytes += FrameHead(kind, length).size() + MaskBytes + length;
    }

    for (const MCKind& kind : Kinds())
    {
        const MCTest::Scope scope(kind.Name);
        MCLocalService service;
        const auto socket = kind.Open(service.Url());

        for (const MCFrame& message : expected)
        {
            message.Kind == TextKind ? socket->SendText(message.Data) : SendBinary(*socket, message.Data);
        }

        OpenTo(service, *socket);
        CHECK(service.Send(stream));
        CHECK(Taken(*socket, expected.size()) == expected);
        CHECK(Serve(service, [&] { return service.Bytes() >= sentBytes; }));
        CHECK(service.Frames() == expected);
        CHECK(WaitUntil(Step, [&] { return socket->Unsent() == 0; }));
    }
}

TEST_CASE("websocket over curl: the service's close, cut up or not, is told with its code and reason after its last "
          "message, and answered with its code; the socket is finished once the service ends its side")
{
    struct MCClose
    {
        std::string Said;
        std::string Why;
    };

    // (The Mac's own socket often tells the connection's end before it hears the close, and gives that as the reason.)
    for (const MCClose& close : {MCClose{CloseData(ServiceCode, "the room is full"), "closed (4001): the room is full"},
                                 MCClose{CloseData(ServiceCode), "closed (4001)"}, MCClose{"", "closed (1005)"}})
    {
        for (const size_t piece : {size_t{1}, std::string::npos})
        {
            const MCTest::Scope scope(std::format("{}, {} bytes at a time", close.Why, piece));
            MCLocalService service;
            const auto socket = MCOpenCurlWebSocket(service.Url(), Patient);
            OpenTo(service, *socket);
            CHECK(service.Send(Framed(TextKind, "refused") + Framed(CloseKind, close.Said), piece));
            CHECK(WaitUntil(Step, [&] { return Closed(*socket); }));
            CHECK_EQ(socket->WhyClosed(), close.Why);
            CHECK(socket->WhyClosed().starts_with(MCWebSocketServiceClosed));
            CHECK(Taken(*socket, 1) == std::vector{Whole(TextKind, "refused")});
            CheckLeaves(service, *socket, {Whole(CloseKind, close.Said.substr(0, sizeof(ServiceCode)))});
        }
    }
}

TEST_CASE("websocket over curl: a message over 1 MB, in one frame or several, or more than 4 MB the game hasn't read, "
          "closes it with 1009")
{
    constexpr size_t PieceBytes = size_t{64} << 10;
    std::string several = Framed(BinaryKind, Pattern(PieceBytes, 0), false);

    for (size_t sent = PieceBytes; sent <= MostMessage; sent += PieceBytes)
    {
        several += Framed(ContinuedKind, Pattern(PieceBytes, 0), false);
    }

    std::string unread;

    for (size_t sent = 0; sent <= MostUnread; sent += MostMessage)
    {
        unread += Framed(BinaryKind, Pattern(MostMessage, 0));
    }

    struct MCTooMuch
    {
        std::string Stream;
        std::string Why;
        size_t Kept;
    };

    const std::string big = std::format("the service sent a message over {} bytes", MostMessage);

    for (const MCTooMuch& much :
         {MCTooMuch{Framed(BinaryKind, Pattern(MostMessage + 1, 0)), big, 0},
          // Only its head and first byte: it isn't waited for.
          MCTooMuch{FrameHead(BinaryKind, MostMessage + 1) + "x", big, 0}, MCTooMuch{several, big, 0},
          MCTooMuch{unread, std::format("the service sent over {} bytes the game hadn't read", MostUnread),
                    MostUnread / MostMessage}})
    {
        const MCTest::Scope scope(std::format("{} bytes: {}", much.Stream.size(), much.Why));
        MCLocalService service;
        const auto socket = MCOpenCurlWebSocket(service.Url(), Patient);
        OpenTo(service, *socket);
        CHECK(service.Send(much.Stream));
        CHECK(WaitUntil(Step, [&] { return Closed(*socket); }));
        CHECK_EQ(socket->WhyClosed(), much.Why);
        CHECK_EQ(socket->Take().size(), much.Kept);
        CheckLeaves(service, *socket, {Whole(CloseKind, CloseData(TooBigCode))});
    }
}

TEST_CASE("websocket over curl: a close goes right after the message under way and any text, a link's bytes waiting "
          "behind it dropped, to a service that reads a little at a time")
{
    // (No power of two either, nor the socket's own pieces.)
    constexpr size_t ReadAtOnce = 5000;

    for (const bool away : {false, true})
    {
        const MCTest::Scope scope(away ? "coming back" : "leaving");
        MCLocalService service;
        const auto socket = MCOpenCurlWebSocket(service.Url(), Patient);
        OpenTo(service, *socket);
        FillNetwork(service, *socket);
        // A link's end is said in text: it goes, though the links' bytes waiting before it don't.
        constexpr std::string_view LinkEnd = "the link's end";
        socket->SendText(LinkEnd);

        away ? socket->CloseAway() : socket->Close();
        // The first close's code stands, and nothing is sent after it.
        socket->Close();
        socket->SendText("too late");
        CHECK(Closed(*socket));
        CHECK_EQ(socket->WhyClosed(), std::string("this game closed it"));
        CHECK_EQ(socket->Unsent(), size_t{0});
        CHECK(!socket->Finished());

        CHECK(WaitUntil(0ms, [&] { return service.Read(ReadAtOnce); }));
        // Those that had started, each whole, then the text and the close at once.
        constexpr size_t Last = 2;
        const size_t got = service.Frames().size();
        REQUIRE(got > Last);
        CHECK(got - Last < PastBuffers);
        std::vector<MCFrame> expected;

        for (size_t i = 0; i + Last < got; i++)
        {
            expected.push_back(Whole(BinaryKind, Pattern(MostMessage, i)));
        }

        expected.push_back(Whole(TextKind, std::string(LinkEnd)));
        expected.push_back(Whole(CloseKind, CloseData(away ? MCWebSocketAwayCode : LeaveCode)));
        CheckLeaves(service, *socket, expected);
    }
}

TEST_CASE("websocket over curl: a leave reaches a service that's still sending")
{
    constexpr size_t Messages = 5;
    MCLocalService service;
    const auto socket = MCOpenCurlWebSocket(service.Url(), Patient);
    OpenTo(service, *socket);
    std::vector<MCFrame> expected;

    for (size_t i = 0; i < Messages; i++)
    {
        // The first with nothing in it, which has no byte to tell it went by.
        expected.push_back(Whole(TextKind, i == 0 ? std::string() : Pattern(LongestShort, i)));
        socket->SendText(expected.back().Data);
    }

    // Gone, not waiting: a close drops what waits.
    REQUIRE(WaitUntil(Step, [&] { return socket->Unsent() == 0; }));
    socket->Close();
    expected.push_back(Whole(CloseKind, CloseData(LeaveCode)));

    // The service sends on until it has read that the socket's end is done.
    const std::string carried = Framed(BinaryKind, Pattern(LongestIn2, 0));

    CHECK(WaitUntil(0ms,
                    [&]
                    {
                        CHECK(service.Send(carried));
                        return service.Read();
                    }));
    CheckLeaves(service, *socket, expected);
}

TEST_CASE("websocket over curl: a close is given up on when the network takes nothing for a while, or too little for "
          "long")
{
    for (const MCCurlSocketWaits& waits :
         {MCCurlSocketWaits{.Step = Never, .Silence = Never, .Leave = Brief, .LeaveMost = Never},
          MCCurlSocketWaits{.Step = Never, .Silence = Never, .Leave = Never, .LeaveMost = Brief}})
    {
        MCLocalService service;
        const auto socket = MCOpenCurlWebSocket(service.Url(), waits);
        OpenTo(service, *socket);
        FillNetwork(service, *socket);
        socket->Close();
        CHECK(WaitUntil(Step, [&] { return socket->Finished(); }));
        CHECK_EQ(socket->WhyClosed(), std::string("this game closed it"));
    }
}

TEST_CASE("websocket over curl: more than 8 MB waiting to go closes it, and ends one still opening")
{
    const std::string message = Pattern(MostMessage, 0);

    for (const bool opened : {true, false})
    {
        const MCTest::Scope scope(opened ? "open" : "opening");
        MCLocalService service;
        // An open one gives up on what the network won't take; for one still opening, no wait here ends it.
        MCCurlSocketWaits waits = Patient;
        waits.Leave = Brief;
        const auto socket = MCOpenCurlWebSocket(service.Url(), waits);

        if (opened)
        {
            OpenTo(service, *socket);
        }

        // The loopback's buffers take some of an open one's first.
        CHECK(WaitUntil(Step,
                        [&]
                        {
                            CHECK(socket->Unsent() <= MostUnsent);
                            SendBinary(*socket, message);
                            return Closed(*socket);
                        }));
        CHECK_EQ(socket->WhyClosed(),
                 std::format("the service took too little: over {} bytes waited to go", MostUnsent));
        CHECK_EQ(socket->Unsent(), size_t{0});
        CHECK(WaitUntil(Step, [&] { return socket->Finished(); }));
    }
}

TEST_CASE("websocket over curl: a connection cut partway through a message closes it, the message left out; one cut, "
          "or answered otherwise, before it opens says so")
{
    {
        MCLocalService service;
        const auto socket = MCOpenCurlWebSocket(service.Url(), Patient);
        OpenTo(service, *socket);
        CHECK(service.Send(Framed(TextKind, "whole") + Framed(TextKind, "one ", false) +
                           FrameHead(ContinuedKind, LongestIn2) + "two"));
        service.Cut();
        CHECK(WaitUntil(Step, [&] { return socket->Finished(); }));
        CHECK_EQ(socket->WhyClosed(),
                 std::string("The socket failed: the service ended it without a close (libcurl error 52)"));
        CHECK(Taken(*socket, 1) == std::vector{Whole(TextKind, "whole")});
    }

    {
        MCLocalService service;
        const auto socket = MCOpenCurlWebSocket(service.Url(), Patient);
        REQUIRE(WaitUntil(Step, [&] { return service.Take(); }));
        service.Cut();
        CHECK(WaitUntil(Step, [&] { return socket->Finished(); }));
        CHECK_EQ(socket->WhyClosed(), std::string("Reaching the service failed: the service ended it without an answer "
                                                  "(libcurl error 52)"));
    }

    {
        MCLocalService service;
        const auto socket = MCOpenCurlWebSocket(service.Url(), Patient);
        REQUIRE(WaitUntil(Step, [&] { return service.Take(); }));
        CHECK(service.Send("HTTP/1.1 404 Not Found\r\nContent-Length: 0\r\nConnection: close\r\n\r\n"));
        CHECK(WaitUntil(Step, [&] { return socket->Finished(); }));
        CHECK_EQ(socket->WhyClosed(), std::string("the service answered 404, not a WebSocket"));
    }

    const auto nowhere = MCOpenCurlWebSocket("ws://", Patient);
    CHECK(WaitUntil(Step, [&] { return nowhere->Finished(); }));
    CHECK_EQ(nowhere->WhyClosed(), std::string("\"ws://\" isn't an address"));
    CHECK(!MCSocketOffline(nowhere->WhyClosed()));
}

TEST_CASE("websocket: a name not found is told as offline, as INTERNET says it")
{
    // Looked up here, whatever proxy the environment names.
    const MCVariable direct("no_proxy", "*");

    for (const MCKind& kind : Kinds())
    {
        const auto socket = kind.Open("wss://redux-test.invalid/");
        CHECK(WaitUntil(Step, [&] { return Closed(*socket); }));
        const MCTest::Scope scope(std::format("{}: {}", kind.Name, socket->WhyClosed()));
        CHECK(MCSocketOffline(socket->WhyClosed()));
    }
}

TEST_CASE("websocket over curl: a proxy's name not found is told as offline too")
{
    const MCVariable proxy("https_proxy", "http://redux-proxy.invalid:8080");
    const MCVariable forAll("no_proxy", "redux-none.invalid");
    const auto socket = MCOpenCurlWebSocket("wss://redux-test.invalid/", Patient);
    CHECK(WaitUntil(Step, [&] { return Closed(*socket); }));
    const MCTest::Scope scope(socket->WhyClosed());
    CHECK(MCSocketOffline(socket->WhyClosed()));
}

TEST_CASE("websocket over curl: why the service refused is told though it ended the connection while the game was "
          "sending")
{
    MCLocalService service;
    const auto socket = MCOpenCurlWebSocket(service.Url(), Patient);
    OpenTo(service, *socket);
    CHECK(service.Send(Framed(TextKind, "refused") + Framed(CloseKind, CloseData(ServiceCode, "the room is full"))));
    service.Cut();
    CHECK(WaitUntil(Step,
                    [&]
                    {
                        socket->SendText("still here");
                        return socket->Finished();
                    }));
    CHECK_EQ(socket->WhyClosed(), std::string("closed (4001): the room is full"));
    CHECK(Taken(*socket, 1) == std::vector{Whole(TextKind, "refused")});
}

TEST_CASE("websocket over curl: a service that says nothing, before it opens or after, is given up on")
{
    {
        MCLocalService silent;
        MCCurlSocketWaits waits = Patient;
        waits.Step = Brief;
        const auto socket = MCOpenCurlWebSocket(silent.Url(), waits);
        CHECK(WaitUntil(Step, [&] { return socket->Finished(); }));
        const MCTest::Scope scope(socket->WhyClosed());
        CHECK(socket->WhyClosed().starts_with("Reaching the service failed: "));
        CHECK(socket->WhyClosed().ends_with(CurlTimedOutEnding));
    }

    MCLocalService service;
    MCCurlSocketWaits waits = Patient;
    waits.Silence = Brief;
    const auto socket = MCOpenCurlWebSocket(service.Url(), waits);
    CHECK(Serve(service, [&] { return socket->Finished(); }));
    CHECK_EQ(socket->WhyClosed(), std::format("The socket failed: the service said nothing {}", CurlTimedOutEnding));
}

TEST_CASE("websocket over curl: closed while it opens, it ends at once and sends nothing")
{
    MCLocalService service;
    const auto socket = MCOpenCurlWebSocket(service.Url(), Patient);
    socket->SendText("never sent");
    REQUIRE(WaitUntil(Step, [&] { return service.Take(); }));
    socket->Close();
    CHECK(Closed(*socket));
    CHECK_EQ(socket->Unsent(), size_t{0});
    CHECK(WaitUntil(Step, [&] { return socket->Finished(); }));
    CHECK_EQ(socket->WhyClosed(), std::string("this game closed it"));
    CHECK(WaitUntil(Step, [&] { return service.Read(); }));
    CHECK_EQ(service.Bytes(), size_t{0});
}

TEST_CASE("websocket over curl: a service is trusted only with a certificate of a trusted authority's, for its own "
          "name, and only where there's a file of them")
{
    const MCScratchFolder folder(TestGroup, "trust");
    // Its first message and its close come with its answer.
    const MCTlsServer::MCSetup setup{
        .Alpn = "http/1.1",
        .AnswerTo = [](const std::string& head)
        { return HandshakeAnswer(head) + Framed(TextKind, "welcome") + Framed(CloseKind, CloseData(LeaveCode)); }};
    const auto open = [&](std::string_view host, const MCTlsServer& server)
    {
        auto socket = MCOpenCurlWebSocket(std::format("wss://{}:{}/list", host, server.Port()), Patient);
        CHECK(WaitUntil(Step, [&] { return socket->Finished(); }));
        return socket;
    };

    {
        const MCTrusting trusting(folder, TestAuthorityPem);
        const MCTlsServer server(setup);
        const auto trusted = open("localhost", server);
        CHECK_EQ(trusted->WhyClosed(), std::string("closed (1000)"));
        CHECK(Taken(*trusted, 1) == std::vector{Whole(TextKind, "welcome")});

        const MCTlsServer other(setup);
        const auto misnamed = open("other.localhost", other);
        const MCTest::Scope scope(misnamed->WhyClosed());
        CHECK(misnamed->WhyClosed().starts_with(MCWebSocketUntrusted));
        CHECK(misnamed->Take().empty());
    }

    {
        const MCTrusting trusting(folder, OtherAuthorityPem);
        const MCTlsServer server(setup);
        const auto untrusted = open("localhost", server);
        const MCTest::Scope scope(untrusted->WhyClosed());
        CHECK(untrusted->WhyClosed().starts_with(MCWebSocketUntrusted));
        CHECK(!MCSocketOffline(untrusted->WhyClosed()));
        CHECK(!untrusted->WhyClosed().contains('\n'));
        CHECK(untrusted->Take().empty());
    }

    const MCVariable none(MCCertificates::FileVariable, MCFileSystem::ToUtf8(folder.Path() / "none.pem"));
    MCLocalService service;
    const auto unopened = MCOpenCurlWebSocket(service.Url(), Patient);
    CHECK(WaitUntil(Step, [&] { return unopened->Finished(); }));
    CHECK(unopened->WhyClosed().contains(MCCertificates::Missing));
    CHECK(!service.Take());
}

#endif
