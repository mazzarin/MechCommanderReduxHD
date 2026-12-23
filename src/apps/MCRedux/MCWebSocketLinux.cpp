// Built without the precompiled header, as the other platforms' sockets.
#include "MCCurl.h"
#include "MCWebSocketOpen.h"
#include "lib/MCThreadKeeper.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <cerrno>
#include <chrono>
#include <deque>
#include <format>
#include <mbedtls/base64.h>
#include <mbedtls/sha1.h>
#include <mutex>
#include <optional>
#include <poll.h>
#include <random>
#include <string>
#include <sys/eventfd.h>
#include <thread>
#include <unistd.h>
#include <utility>
#include <vector>

// Port-only (Linux): the WebSocket (RFC 6455) spoken here over a connection libcurl makes and secures: its own WebSockets
// came as an experiment many distributions' builds leave out.

namespace
{
    using Clock = std::chrono::steady_clock;

    /// <summary>
    /// Each step of the opening waits this long, and a read as long: the service's keep-alive answers every 30 s
    /// (MCServiceSignaling's ping), so a socket this quiet is gone. As on Windows.
    /// </summary>
    constexpr std::chrono::seconds StepTime{90};
    /// <summary>The largest message the service sends (a link's 64 KB of bytes, a description's 32 KB), with room.</summary>
    constexpr size_t MaxMessageBytes = size_t{1} << 20;
    /// <summary>The bytes arrived and not taken past which the socket closes: the game takes them every frame.</summary>
    constexpr size_t MaxUnreadBytes = size_t{4} << 20;
    /// <summary>The bytes waiting to go past which the socket closes: more is a service that stopped reading.</summary>
    constexpr size_t MaxUnsentBytes = size_t{8} << 20;
    /// <summary>How long a close waits at most for what's before it, and itself, to go, on the socket's own thread.</summary>
    constexpr std::chrono::seconds LeaveWait{1};
    constexpr size_t PieceBytes = size_t{64} << 10;
    /// <summary>The service's answer to the handshake: its headers' bytes, at most.</summary>
    constexpr size_t MaxHeadBytes = size_t{64} << 10;
    constexpr std::string_view HeadEnd = "\r\n\r\n";
    constexpr std::string_view LineEnd = "\r\n";
    constexpr std::string_view SwitchingProtocols = "101";
    /// <summary>RFC 6455's: the key and this, hashed (SHA-1) and in base64, is the service's accept.</summary>
    constexpr std::string_view AcceptGuid = "258EAFA5-E914-47DA-95CA-C5AB0DC85B11";
    constexpr size_t KeyBytes = 16;
    constexpr size_t Sha1Bytes = 20;

    /// <summary>A frame's first byte: its last-of-the-message bit, its reserved ones and what it is.</summary>
    constexpr uint8_t FinalBit = 0x80;
    constexpr uint8_t ReservedBits = 0x70;
    constexpr uint8_t OpcodeBits = 0x0f;
    constexpr uint8_t ControlBit = 0x08;
    /// <summary>Its second: whether it's masked (the game's all are, the service's none), and its length or how it's given.</summary>
    constexpr uint8_t MaskBit = 0x80;
    constexpr uint8_t LengthBits = 0x7f;
    constexpr uint8_t Length16 = 126;
    constexpr uint8_t Length64 = 127;
    constexpr size_t MaxControlBytes = 125;
    constexpr size_t MaskBytes = 4;
    constexpr int ByteBits = 8;

    enum class MCOpcode : uint8_t
    {
        Continuation = 0,
        Text = 1,
        Binary = 2,
        Close = 8,
        Ping = 9,
        Pong = 10,
    };

    constexpr uint16_t NormalClosure = 1000;
    constexpr uint16_t ProtocolError = 1002;
    constexpr uint16_t NoCodeGiven = 1005;
    constexpr uint16_t MessageTooBig = 1009;

    std::string Base64(std::span<const uint8_t> bytes)
    {
        size_t length = 0;
        mbedtls_base64_encode(nullptr, 0, &length, bytes.data(), bytes.size());
        std::string text(length, '\0');
        mbedtls_base64_encode(reinterpret_cast<unsigned char*>(text.data()), text.size(), &length, bytes.data(),
                              bytes.size());
        text.resize(length);
        return text;
    }

    template <size_t Count> std::array<uint8_t, Count> RandomBytes(std::random_device& random)
    {
        std::array<uint8_t, Count> bytes{};
        std::ranges::generate(bytes, [&random] { return static_cast<uint8_t>(random()); });
        return bytes;
    }

    bool SameLetters(std::string_view a, std::string_view b)
    {
        const auto lower = [](char letter) { return std::tolower(static_cast<unsigned char>(letter)); };
        return std::ranges::equal(a, b, {}, lower, lower);
    }

    /// <summary>The value of the field <paramref name="name"/> in an answer's <paramref name="head"/>, or empty.</summary>
    std::string_view FieldOf(std::string_view head, std::string_view name)
    {
        for (size_t at = head.find(LineEnd); at != std::string_view::npos; at = head.find(LineEnd, at))
        {
            at += LineEnd.size();
            std::string_view line = head.substr(at, head.find(LineEnd, at) - at);

            if (line.size() > name.size() && line[name.size()] == ':' && SameLetters(line.substr(0, name.size()), name))
            {
                line.remove_prefix(name.size() + 1);
                line.remove_prefix(std::min(line.find_first_not_of(" \t"), line.size()));
                return line.substr(0, line.find_last_not_of(" \t") + 1);
            }
        }

        return {};
    }

    /// <summary>A WebSocket's address in parts: what libcurl connects to, and what the request names.</summary>
    struct MCAddress
    {
        std::string Connect;
        std::string Host;
        std::string Path;
    };

    std::optional<MCAddress> Parse(std::string_view url)
    {
        // Nothing that would end a line of the request.
        if (std::ranges::any_of(url, [](char letter) { return static_cast<unsigned char>(letter) <= ' '; }))
        {
            return std::nullopt;
        }

        for (const auto& [scheme, connect] : {std::pair<std::string_view, std::string_view>{"wss://", "https://"},
                                              std::pair<std::string_view, std::string_view>{"ws://", "http://"}})
        {
            if (!url.starts_with(scheme))
            {
                continue;
            }

            url.remove_prefix(scheme.size());
            url = url.substr(0, url.find('#'));
            const size_t end = std::min(url.find_first_of("/?"), url.size());
            const std::string_view host = url.substr(0, end);
            const std::string_view path = url.substr(end);

            if (host.empty() || host.contains('@'))
            {
                return std::nullopt;
            }

            return MCAddress{.Connect = std::format("{}{}/", connect, host),
                             .Host = std::string(host),
                             .Path = path.starts_with('/') ? std::string(path) : std::format("/{}", path)};
        }

        return std::nullopt;
    }

    /// <summary>
    /// The socket's connection and state, which its own thread and the game share: kept by both, so the thread may
    /// finish its close after the socket is destroyed.
    /// </summary>
    class MCConnection
    {
    public:
        MCConnection(const MCCurl& curl, std::string url)
            : _Curl(curl), _Url(std::move(url)), _Runner(curl), _Wake(eventfd(0, EFD_CLOEXEC | EFD_NONBLOCK))
        {
        }

        ~MCConnection()
        {
            if (_Wake >= 0)
            {
                close(_Wake);
            }
        }

        MCConnection(const MCConnection&) = delete;
        MCConnection& operator=(const MCConnection&) = delete;

        /// <summary>The socket's thread: opens it, passes its messages, and closes it.</summary>
        void Run()
        {
            if (Open())
            {
                Pass();
            }

            _Runner.Leave();
            const std::scoped_lock lock(_Lock);
            End("it ended");
            _Finished = true;
        }

        void Send(MCOpcode opcode, std::span<const uint8_t> bytes)
        {
            {
                const std::scoped_lock lock(_Lock);

                if (_State == MCWebSocket::State::Closed)
                {
                    return;
                }

                if (_Unsent + bytes.size() > MaxUnsentBytes)
                {
                    End(std::format("the service took too little: over {} bytes waited to go", MaxUnsentBytes));
                }
                else
                {
                    _Unsent += bytes.size();
                    _Outbox.push_back({Frame(opcode, bytes), bytes.size()});
                }
            }

            Wake();
        }

        void Close(uint16_t code)
        {
            bool opening = false;

            {
                const std::scoped_lock lock(_Lock);

                if (_State == MCWebSocket::State::Closed)
                {
                    return;
                }

                opening = _State == MCWebSocket::State::Opening;

                if (!opening)
                {
                    // After what waits, for as long as LeaveWait lets it.
                    _Outbox.push_back({CloseFrame(code), 0});
                    _LeaveBy = Clock::now() + LeaveWait;
                }

                End("this game closed it");
            }

            if (opening)
            {
                _Runner.Cancel();
            }

            Wake();
        }

        std::vector<MCWebSocket::Message> Take()
        {
            const std::scoped_lock lock(_Lock);
            _InboxBytes = 0;
            return std::exchange(_Inbox, {});
        }

        MCWebSocket::State GetState() const
        {
            const std::scoped_lock lock(_Lock);
            return _State;
        }

        bool Finished() const
        {
            const std::scoped_lock lock(_Lock);
            return _Finished;
        }

        std::string WhyClosed() const
        {
            const std::scoped_lock lock(_Lock);
            return _Why;
        }

        size_t Unsent() const
        {
            const std::scoped_lock lock(_Lock);
            return _Unsent;
        }

    private:
        /// <summary>A frame waiting to go, and its message's bytes (0 for a control frame's).</summary>
        struct MCOutgoing
        {
            std::string Bytes;
            size_t Counted = 0;
        };

        /// <summary>Ends it (under the lock), with the first reason given.</summary>
        void End(std::string why)
        {
            if (_State != MCWebSocket::State::Closed)
            {
                _State = MCWebSocket::State::Closed;
                _Why = std::move(why);
                // Nothing waits to go now, as far as a sender's window counts it.
                _Unsent = 0;
            }
        }

        /// <summary>Ends it from the socket's thread: false, for a step that failed.</summary>
        bool Fail(std::string why)
        {
            const std::scoped_lock lock(_Lock);
            End(std::move(why));
            return false;
        }

        bool Fail(std::string_view what, CURLcode code)
        {
            // (libcurl's text for the code alone: its longer one names the address.)
            const std::string said =
                std::format("{} failed: {} (libcurl error {})", what, _Curl.EasyStrerror(code), static_cast<int>(code));
            return Fail(code == CURLE_PEER_FAILED_VERIFICATION ? std::format("{} ({})", MCWebSocketUntrusted, said)
                                                               : said);
        }

        /// <summary>
        /// Closes it for what the service did, telling it so with <paramref name="code"/>: false, as nothing more is
        /// read.
        /// </summary>
        bool Leave(uint16_t code, std::string why)
        {
            const std::scoped_lock lock(_Lock);

            if (_State != MCWebSocket::State::Closed)
            {
                _Outbox.push_back({CloseFrame(code), 0});
                _LeaveBy = Clock::now() + LeaveWait;
                End(std::move(why));
            }

            return false;
        }

        void Wake() const
        {
            // Full only when a wake is waiting already.
            const uint64_t one = 1;
            static_cast<void>(!write(_Wake, &one, sizeof(one)));
        }

        /// <summary>A frame of the game's, whole and masked (under the lock).</summary>
        std::string Frame(MCOpcode opcode, std::span<const uint8_t> bytes)
        {
            std::string frame;
            frame.reserve(bytes.size() + 2 + sizeof(uint64_t) + MaskBytes);
            frame.push_back(static_cast<char>(FinalBit | std::to_underlying(opcode)));
            const auto length = [&frame](uint64_t value, size_t width)
            {
                for (size_t at = width; at > 0; at--)
                {
                    frame.push_back(static_cast<char>(value >> ((at - 1) * ByteBits)));
                }
            };

            if (bytes.size() < Length16)
            {
                frame.push_back(static_cast<char>(MaskBit | bytes.size()));
            }
            else if (bytes.size() <= UINT16_MAX)
            {
                frame.push_back(static_cast<char>(MaskBit | Length16));
                length(bytes.size(), sizeof(uint16_t));
            }
            else
            {
                frame.push_back(static_cast<char>(MaskBit | Length64));
                length(bytes.size(), sizeof(uint64_t));
            }

            const std::array<uint8_t, MaskBytes> mask = RandomBytes<MaskBytes>(_Random);
            frame.append(reinterpret_cast<const char*>(mask.data()), mask.size());

            for (size_t at = 0; at < bytes.size(); at++)
            {
                frame.push_back(static_cast<char>(bytes[at] ^ mask[at % MaskBytes]));
            }

            return frame;
        }

        std::string CloseFrame(uint16_t code)
        {
            const std::array<uint8_t, 2> bytes{static_cast<uint8_t>(code >> ByteBits), static_cast<uint8_t>(code)};
            return Frame(MCOpcode::Close, bytes);
        }

        /// <summary>Waits for the connection (to send too, with <paramref name="sending"/>), a wake or the time.</summary>
        void WaitUntil(Clock::time_point until, bool sending) const
        {
            std::array<pollfd, 2> waits{pollfd{_Socket, static_cast<short>(sending ? POLLIN | POLLOUT : POLLIN), 0},
                                        pollfd{_Wake, POLLIN, 0}};
            const auto left = std::chrono::ceil<std::chrono::milliseconds>(until - Clock::now()).count();
            poll(waits.data(), waits.size(), static_cast<int>(std::max<int64_t>(left, 0)));

            if ((waits[1].revents & POLLIN) != 0)
            {
                uint64_t woken = 0;
                static_cast<void>(!read(_Wake, &woken, sizeof(woken)));
            }
        }

        bool Closed() const { return GetState() == MCWebSocket::State::Closed; }

        /// <summary>Connects, and asks for a WebSocket: whether the service gave one.</summary>
        bool Open()
        {
            const std::optional<MCAddress> address = Parse(_Url);

            if (!address.has_value() || !_Runner.Made() || _Wake < 0)
            {
                return Fail(address.has_value() ? "it couldn't be made" : "its address isn't a WebSocket's");
            }

            _Runner.Fresh(address->Connect);
            CURL* const easy = _Runner.Handle();
            _Curl.EasySetopt(easy, CURLOPT_CONNECT_ONLY, 1L);
            // Through a proxy, a way to the service of its own; and HTTP/1.1, which a WebSocket opens in.
            _Curl.EasySetopt(easy, CURLOPT_HTTPPROXYTUNNEL, 1L);
            _Curl.EasySetopt(easy, CURLOPT_HTTP_VERSION, CURL_HTTP_VERSION_1_1);
            const MCCurlRunner::MCEnd end = _Runner.Run(StepTime);

            if (end.Cancelled)
            {
                return Fail("this game closed it");
            }

            if (end.Code != CURLE_OK)
            {
                return Fail("connecting", end.Code);
            }

            curl_socket_t socket = CURL_SOCKET_BAD;
            _Curl.EasyGetinfo(easy, CURLINFO_ACTIVESOCKET, &socket);

            if (socket == CURL_SOCKET_BAD)
            {
                return Fail("connecting gave no socket");
            }

            _Socket = socket;
            return Shake(*address);
        }

        /// <summary>The handshake: the request sent, and the answer read and checked.</summary>
        bool Shake(const MCAddress& address)
        {
            const std::string key = Base64(RandomBytes<KeyBytes>(_Random));
            const std::string request = std::format(
                "GET {} HTTP/1.1\r\nHost: {}\r\nUpgrade: websocket\r\nConnection: Upgrade\r\n"
                "Sec-WebSocket-Key: {}\r\nSec-WebSocket-Version: 13\r\nUser-Agent: MechCommander Redux\r\n\r\n",
                address.Path, address.Host, key);
            const Clock::time_point until = Clock::now() + StepTime;
            size_t sent = 0;
            size_t end = std::string::npos;

            while (end == std::string::npos)
            {
                if (Closed())
                {
                    return false;
                }

                if (Clock::now() >= until || _Received.size() > MaxHeadBytes)
                {
                    return Fail("asking for a WebSocket", CURLE_OPERATION_TIMEDOUT);
                }

                if (sent < request.size())
                {
                    size_t gone = 0;
                    const CURLcode code =
                        _Curl.EasySend(_Runner.Handle(), request.data() + sent, request.size() - sent, &gone);
                    sent += gone;

                    if (code != CURLE_OK && code != CURLE_AGAIN)
                    {
                        return Fail("asking for a WebSocket", code);
                    }
                }

                const std::optional<bool> got = Receive();

                if (!got.has_value())
                {
                    return false;
                }

                end = _Received.find(HeadEnd);

                if (end == std::string::npos && !*got)
                {
                    WaitUntil(until, sent < request.size());
                }
            }

            const std::string head = _Received.substr(0, end + LineEnd.size());
            _Received.erase(0, end + HeadEnd.size());
            const size_t space = head.find(' ');
            const std::string status =
                space == std::string::npos ? "" : head.substr(space + 1, SwitchingProtocols.size());

            if (!head.starts_with("HTTP/1.") || status != SwitchingProtocols)
            {
                return Fail(std::format("the service gave no WebSocket (it answered \"{}\")",
                                        head.starts_with("HTTP/") ? status : std::string("not HTTP")));
            }

            const std::string keyed = key + std::string(AcceptGuid);
            std::array<uint8_t, Sha1Bytes> hash{};
            mbedtls_sha1(reinterpret_cast<const unsigned char*>(keyed.data()), keyed.size(), hash.data());

            if (!SameLetters(FieldOf(head, "Upgrade"), "websocket") ||
                FieldOf(head, "Sec-WebSocket-Accept") != Base64(hash))
            {
                return Fail("the service's answer isn't a WebSocket's");
            }

            const std::scoped_lock lock(_Lock);

            if (_State != MCWebSocket::State::Opening)
            {
                return false;
            }

            _State = MCWebSocket::State::Open;
            return true;
        }

        /// <summary>Takes what has arrived, a piece at most: whether there was any, or none once it ended.</summary>
        std::optional<bool> Receive()
        {
            std::array<char, PieceBytes> piece;
            size_t got = 0;
            const CURLcode code = _Curl.EasyRecv(_Runner.Handle(), piece.data(), piece.size(), &got);

            if (code == CURLE_AGAIN)
            {
                return false;
            }

            if (code != CURLE_OK)
            {
                Fail("reading", code);
                return std::nullopt;
            }

            if (got == 0)
            {
                Fail("the service ended the connection");
                return std::nullopt;
            }

            _Received.append(piece.data(), got);
            _Heard = Clock::now();
            return true;
        }

        /// <summary>The socket once open: what waits sent, what arrives taken, until it's closed and its close gone.</summary>
        void Pass()
        {
            _Heard = Clock::now();
            // What came with the handshake's answer.
            bool reading = TakeFrames();

            for (;;)
            {
                const std::optional<bool> blocked = SendWaiting();

                if (!blocked.has_value())
                {
                    return;
                }

                std::optional<Clock::time_point> leaveBy;
                bool closed = false;
                {
                    const std::scoped_lock lock(_Lock);
                    leaveBy = _LeaveBy;
                    closed = _State == MCWebSocket::State::Closed;
                }

                // Closed: nothing more is read, and it's done once its close is gone, or given up on.
                if (closed && (!*blocked || !leaveBy.has_value() || Clock::now() >= *leaveBy))
                {
                    return;
                }

                if (reading && !closed)
                {
                    const std::optional<bool> got = Receive();

                    if (!got.has_value())
                    {
                        return;
                    }

                    if (*got)
                    {
                        reading = TakeFrames();
                        continue;
                    }

                    if (Clock::now() - _Heard >= StepTime)
                    {
                        Fail("the service was silent", CURLE_OPERATION_TIMEDOUT);
                        return;
                    }
                }

                if (closed)
                {
                    WaitToSend(*leaveBy);
                }
                else
                {
                    WaitUntil(_Heard + StepTime, *blocked);
                }
            }
        }

        /// <summary>Waits for room to send alone: what arrives after the close isn't read, so it wouldn't end a wait.</summary>
        void WaitToSend(Clock::time_point until) const
        {
            pollfd wait{_Socket, POLLOUT, 0};
            const auto left = std::chrono::ceil<std::chrono::milliseconds>(until - Clock::now()).count();
            poll(&wait, 1, static_cast<int>(std::max<int64_t>(left, 0)));
        }

        /// <summary>Sends what waits: whether the connection is full with some left, or none once it failed.</summary>
        std::optional<bool> SendWaiting()
        {
            for (;;)
            {
                if (_Sent == _Sending.Bytes.size())
                {
                    const std::scoped_lock lock(_Lock);

                    // Its bytes have gone (a count already dropped stays so).
                    _Unsent -= std::min(_Unsent, std::exchange(_Sending.Counted, 0));

                    if (_Outbox.empty())
                    {
                        return false;
                    }

                    _Sending = std::move(_Outbox.front());
                    _Outbox.pop_front();
                    _Sent = 0;
                }

                size_t gone = 0;
                const CURLcode code = _Curl.EasySend(_Runner.Handle(), _Sending.Bytes.data() + _Sent,
                                                     _Sending.Bytes.size() - _Sent, &gone);
                _Sent += gone;

                if (code == CURLE_AGAIN)
                {
                    return true;
                }

                if (code != CURLE_OK)
                {
                    Fail("sending", code);
                    return std::nullopt;
                }

                // A close that ran out of time mid-way doesn't go on.
                const std::scoped_lock lock(_Lock);

                if (_LeaveBy.has_value() && Clock::now() >= *_LeaveBy)
                {
                    return std::nullopt;
                }
            }
        }

        /// <summary>Takes every whole frame of what's received: false once it's closed.</summary>
        bool TakeFrames()
        {
            size_t at = 0;
            bool goOn = true;

            while (goOn)
            {
                const std::string_view rest = std::string_view(_Received).substr(at);
                const auto byte = [rest](size_t index) { return static_cast<uint8_t>(rest[index]); };
                size_t head = 2;

                if (rest.size() < head)
                {
                    break;
                }

                uint64_t length = byte(1) & LengthBits;
                const size_t width = length == Length16 ? sizeof(uint16_t) : length == Length64 ? sizeof(uint64_t) : 0;

                if (rest.size() < head + width)
                {
                    break;
                }

                if (width != 0)
                {
                    length = 0;

                    for (size_t index = 0; index < width; index++)
                    {
                        length = (length << ByteBits) | byte(head + index);
                    }

                    head += width;
                }

                const bool control = (byte(0) & ControlBit) != 0;

                if ((byte(0) & ReservedBits) != 0 || (byte(1) & MaskBit) != 0 ||
                    (control && (length > MaxControlBytes || (byte(0) & FinalBit) == 0)))
                {
                    return Leave(ProtocolError, "the service sent what isn't a WebSocket's");
                }

                if (length > MaxMessageBytes || (!control && _Message.Data.size() + length > MaxMessageBytes))
                {
                    return Leave(MessageTooBig,
                                 std::format("the service sent a message over {} bytes", MaxMessageBytes));
                }

                if (rest.size() - head < length)
                {
                    break;
                }

                goOn = TakeFrame(static_cast<MCOpcode>(byte(0) & OpcodeBits), (byte(0) & FinalBit) != 0,
                                 rest.substr(head, length));
                at += head + length;
            }

            _Received.erase(0, at);
            return goOn;
        }

        bool TakeFrame(MCOpcode opcode, bool last, std::string_view bytes)
        {
            switch (opcode)
            {
                case MCOpcode::Ping:
                {
                    const std::scoped_lock lock(_Lock);

                    if (_State == MCWebSocket::State::Open)
                    {
                        _Outbox.push_back(
                            {Frame(MCOpcode::Pong, {reinterpret_cast<const uint8_t*>(bytes.data()), bytes.size()}), 0});
                    }

                    return true;
                }
                case MCOpcode::Pong:
                    return true;
                case MCOpcode::Close:
                {
                    const uint16_t code = bytes.size() < 2
                                              ? NoCodeGiven
                                              : static_cast<uint16_t>(static_cast<uint8_t>(bytes[0]) << ByteBits |
                                                                      static_cast<uint8_t>(bytes[1]));
                    const std::string_view said = bytes.size() > 2 ? bytes.substr(2) : std::string_view();
                    return Leave(code == NoCodeGiven ? NormalClosure : code,
                                 std::format("closed ({}){}{}", code, said.empty() ? "" : ": ", said));
                }
                case MCOpcode::Text:
                case MCOpcode::Binary:
                case MCOpcode::Continuation:
                {
                    // A message's first frame says what it is, those after it only that they go on.
                    if ((opcode == MCOpcode::Continuation) != _InMessage)
                    {
                        break;
                    }

                    if (!_InMessage)
                    {
                        _Message = {.Binary = opcode == MCOpcode::Binary, .Data = {}};
                    }

                    _Message.Data += bytes;
                    _InMessage = !last;
                    return !last || Keep(std::exchange(_Message, {}));
                }
                default:
                    break;
            }

            return Leave(ProtocolError, "the service sent what isn't a WebSocket's");
        }

        /// <summary>Keeps a whole message for the game to take, unless it has stopped taking them.</summary>
        bool Keep(MCWebSocket::Message message)
        {
            {
                const std::scoped_lock lock(_Lock);

                if (_InboxBytes + message.Data.size() <= MaxUnreadBytes)
                {
                    _InboxBytes += message.Data.size();
                    _Inbox.push_back(std::move(message));
                    return true;
                }
            }

            return Leave(MessageTooBig,
                         std::format("the service sent over {} bytes the game hadn't read", MaxUnreadBytes));
        }

        const MCCurl& _Curl;
        const std::string _Url;
        MCCurlRunner _Runner;
        /// <summary>Told as there's something for the thread to do.</summary>
        const int _Wake;

        /// <summary>The thread's own: the connection, what of it isn't a whole frame yet, and the frame going out.</summary>
        int _Socket = -1;
        std::string _Received;
        Clock::time_point _Heard;
        MCWebSocket::Message _Message;
        bool _InMessage = false;
        MCOutgoing _Sending;
        size_t _Sent = 0;

        /// <summary>Shared, under the lock.</summary>
        mutable std::mutex _Lock;
        std::random_device _Random;
        MCWebSocket::State _State = MCWebSocket::State::Opening;
        bool _Finished = false;
        std::string _Why;
        std::vector<MCWebSocket::Message> _Inbox;
        size_t _InboxBytes = 0;
        std::deque<MCOutgoing> _Outbox;
        size_t _Unsent = 0;
        /// <summary>Once it's closing: when what still waits is given up on.</summary>
        std::optional<Clock::time_point> _LeaveBy;
    };

    class MCWebSocketLinux final : public MCWebSocket
    {
    public:
        MCWebSocketLinux(const MCCurl& curl, const std::string& url)
            : _Connection(std::make_shared<MCConnection>(curl, url))
            , _Thread([connection = _Connection] { connection->Run(); })
        {
        }

        ~MCWebSocketLinux() override
        {
            Close();
            // Its close may still be going: never waited for here.
            MCThreadKeeper::Process().Keep(std::move(_Thread));
        }

        MCWebSocketLinux(const MCWebSocketLinux&) = delete;
        MCWebSocketLinux& operator=(const MCWebSocketLinux&) = delete;

        void SendText(std::string_view text) override
        {
            _Connection->Send(MCOpcode::Text, {reinterpret_cast<const uint8_t*>(text.data()), text.size()});
        }

        void SendBinary(std::span<const uint8_t> bytes) override { _Connection->Send(MCOpcode::Binary, bytes); }
        std::vector<Message> Take() override { return _Connection->Take(); }
        State GetState() const override { return _Connection->GetState(); }
        bool Finished() const override { return _Connection->Finished(); }
        std::string WhyClosed() const override { return _Connection->WhyClosed(); }
        size_t Unsent() const override { return _Connection->Unsent(); }
        void Close() override { _Connection->Close(NormalClosure); }
        void CloseAway() override { _Connection->Close(MCWebSocketAwayCode); }

    private:
        std::shared_ptr<MCConnection> _Connection;
        std::thread _Thread;
    };

    /// <summary>The socket of a system without libcurl: closed from the start, saying so.</summary>
    class MCNoWebSocket final : public MCWebSocket
    {
    public:
        void SendText(std::string_view) override {}
        void SendBinary(std::span<const uint8_t>) override {}
        std::vector<Message> Take() override { return {}; }
        State GetState() const override { return State::Closed; }
        std::string WhyClosed() const override { return MCCurl::Missing; }
        size_t Unsent() const override { return 0; }
        void Close() override {}
        void CloseAway() override {}
    };
}

std::unique_ptr<MCWebSocket> MCOpenWebSocket(const std::string& url)
{
    if (const MCCurl* const curl = MCCurl::Get(); curl != nullptr)
    {
        return std::make_unique<MCWebSocketLinux>(*curl, url);
    }

    return std::make_unique<MCNoWebSocket>();
}
