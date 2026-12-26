// Built without the precompiled header, as the other platforms' sockets.
#include "MCWebSocketCurl.h"
#include "MCCurl.h"

#include "lib/MCThreadKeeper.h"
#include "platform/MCSocket.h"

#include <algorithm>
#include <cstdint>
#include <deque>
#include <format>
#include <mutex>
#include <optional>
#include <span>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>

#ifdef __linux__
#include "MCWebSocketOpen.h"
#endif

namespace
{
    using Clock = std::chrono::steady_clock;
    using State = MCWebSocket::State;
    using Message = MCWebSocket::Message;

    /// <summary>A message is read in pieces this big at most.</summary>
    constexpr size_t PieceBytes = size_t{64} << 10;
    /// <summary>The largest message the service sends (a link's 64 KB of bytes, a description's 32 KB), with room.</summary>
    constexpr size_t MaxMessageBytes = size_t{1} << 20;
    /// <summary>The bytes arrived and not taken past which the socket closes: the game takes them every frame.</summary>
    constexpr size_t MaxUnreadBytes = size_t{4} << 20;
    /// <summary>
    /// The bytes waiting to go past which the socket closes: the transport holds a link the service carries to 1 MB
    /// unsent (it reads <see cref="MCWebSocket::Unsent"/>), so more is a service that stopped reading.
    /// </summary>
    constexpr size_t MaxUnsentBytes = size_t{8} << 20;

    // A close's codes (RFC 6455's 7.4): the player leaving, none given (what's said of a close without one, never
    // sent), and a message too big to take.
    constexpr uint16_t NormalClosure = 1000;
    constexpr uint16_t NoCodeGiven = 1005;
    constexpr uint16_t MessageTooBig = 1009;
    /// <summary>A close's code comes first in it, its high byte first; its reason is the rest.</summary>
    constexpr size_t CodeBytes = 2;
    constexpr int ByteBits = 8;

    /// <summary>CURLOPT_CONNECT_ONLY's: the handshake made, then the connection left to curl_ws_send and curl_ws_recv.</summary>
    constexpr int UpToTheSocket = 2;
    /// <summary>A handshake's one good answer.</summary>
    constexpr int64_t SwitchingProtocols = 101;

    std::string CodeText(uint16_t code)
    {
        return {static_cast<char>(code >> ByteBits), static_cast<char>(code)};
    }

    /// <summary>A step curl failed, in the words the other platforms' sockets use, with curl's own.</summary>
    std::string Failed(std::string_view what, CURLcode code, std::string_view why)
    {
        std::string said = std::format("{} failed: {} (libcurl error {})", what, why, static_cast<int>(code));
        return code == CURLE_PEER_FAILED_VERIFICATION ? std::format("{} ({})", MCWebSocketUntrusted, said) : said;
    }

    /// <summary>
    /// A WebSocket over curl: one thread of its own makes every call on it. The game's calls only queue and read, under
    /// the socket's lock, and wake it. Shared by the socket and its thread, which finishes the close after the socket is
    /// destroyed.
    ///
    /// A close takes the place of the links' bytes (binary messages) queued and not started to go: behind a link's long
    /// queue it wouldn't go in the time it has, and the service would keep the player's place. Text goes before it, a
    /// little at most, the end of a link the service carries among it: the other player's game hears of that only from
    /// here, and would wait out the link's silence. The message under way is finished first, as a frame can't be left
    /// partway. The thread looks at the queue and at whether the socket is
    /// closed together, under the one lock (<see cref="SendQueued"/>): closed with nothing queued, its close has gone. So
    /// a player's leave can't fall between the two.
    /// </summary>
    class MCSocketWork final
    {
    public:
        explicit MCSocketWork(const MCCurlSocketWaits& waits) : _Waits(waits) {}

        /// <summary>Queues a message of curl's kind <paramref name="type"/> (CURLWS_TEXT, CURLWS_BINARY).</summary>
        void Send(unsigned type, std::string data)
        {
            {
                const std::scoped_lock lock(_Lock);

                if (_State == State::Closed)
                {
                    return;
                }

                if (_UnsentBytes + data.size() > MaxUnsentBytes)
                {
                    if (_State == State::Opening)
                    {
                        _Runner.Cancel();
                    }

                    // No close would get past what waits.
                    _Outbox.clear();
                    End(std::format("the service took too little: over {} bytes waited to go", MaxUnsentBytes));
                }
                else
                {
                    _UnsentBytes += data.size();
                    _Outbox.push_back({.Type = type, .Data = std::move(data)});
                }
            }

            _Runner.Wake();
        }

        /// <summary>The game's close, once (the destructor's Close keeps an earlier one's code).</summary>
        void CloseWith(uint16_t code)
        {
            {
                const std::scoped_lock lock(_Lock);

                if (_State == State::Opening)
                {
                    // One still opening has no close to send, nor anything to send it after.
                    _Outbox.clear();
                    _Runner.Cancel();
                }

                Close(CodeText(code), "this game closed it");
            }

            _Runner.Wake();
        }

        std::vector<Message> Take()
        {
            const std::scoped_lock lock(_Lock);
            _InboxBytes = 0;
            return std::exchange(_Inbox, {});
        }

        State GetState() const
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
            return _UnsentBytes;
        }

        /// <summary>The socket's thread: opens it, passes its messages until it's closed and its close gone, and ends it.</summary>
        void Run(const std::string& url)
        {
            if (Open(url))
            {
                Pass();
            }

            _Runner.Leave();
            const std::scoped_lock lock(_Lock);
            _Finished = true;
        }

    private:
        /// <summary>A message, or a close, to go.</summary>
        struct MCOutgoing
        {
            unsigned Type = 0;
            std::string Data;
        };

        /// <summary>How sending what's queued ended.</summary>
        enum class MCSent
        {
            /// <summary>All of it went, and the socket is open.</summary>
            All,
            /// <summary>All of it went, and the socket is closed: nothing comes after.</summary>
            Last,
            /// <summary>The network takes no more for now.</summary>
            Blocked,
            /// <summary>The connection is lost (<see cref="_SendFailed"/>).</summary>
            Failed,
        };

        /// <summary>What reading found.</summary>
        enum class MCRead
        {
            Something,
            Nothing,
            Failed,
        };

        /// <summary>Makes the connection and the handshake; false when they fail, or the game closed it meanwhile.</summary>
        bool Open(const std::string& url)
        {
            _Runner.Start(url, MCCurlRunner::WebSocket);
            _Runner.Set<CURLOPT_CONNECT_ONLY>(UpToTheSocket);
            const MCCurlRunner::MCEnd end = _Runner.Run(_Waits.Step);

            if (end.Cancelled)
            {
                return false;
            }

            if (end.Code == CURLE_URL_MALFORMAT)
            {
                return Fail(std::format("\"{}\" isn't an address", url));
            }

            if (end.Code == CURLE_HTTP_RETURNED_ERROR)
            {
                return Fail(
                    std::format("the service answered {}, not a WebSocket", _Runner.Number(CURLINFO_RESPONSE_CODE)));
            }

            if (end.Code != CURLE_OK)
            {
                return Fail(Failed("Reaching the service", end.Code, end.Why));
            }

            // curl takes a connection that ended with no answer for one made, when it's to be left open.
            if (_Runner.Number(CURLINFO_RESPONSE_CODE) != SwitchingProtocols)
            {
                return Fail(
                    Failed("Reaching the service", CURLE_GOT_NOTHING, "the service ended it without an answer"));
            }

            if (const CURLcode code = curl_easy_getinfo(_Runner.Handle(), CURLINFO_ACTIVESOCKET, &_Socket);
                code != CURLE_OK || _Socket == CURL_SOCKET_BAD)
            {
                return Fail(Failed("Opening the socket", code, _Runner.Why(code)));
            }

            const std::scoped_lock lock(_Lock);

            if (_State != State::Opening)
            {
                return false;
            }

            _State = State::Open;
            return true;
        }

        /// <summary>
        /// The open socket's life: what's queued sent, what comes read, a piece at a time so neither holds up the other,
        /// until it's closed and its close has gone, or the connection is lost.
        /// </summary>
        void Pass()
        {
            Clock::time_point heard = Clock::now();

            for (;;)
            {
                // The time before trying: a try the machine held up past the limit is still made once more.
                const Clock::time_point now = Clock::now();
                const MCSent sent = SendQueued();

                if (sent == MCSent::Last)
                {
                    LetServiceEnd();
                    return;
                }

                if (sent == MCSent::Failed)
                {
                    // The service may have said why before it ended: its last messages and its close come first.
                    while (ReadPiece() == MCRead::Something)
                    {
                    }

                    Fail(_SendFailed);
                    return;
                }

                const MCRead read = ReadPiece();

                if (read == MCRead::Failed)
                {
                    return;
                }

                if (read == MCRead::Something)
                {
                    heard = now;
                }

                const Clock::time_point until = GiveUpAt(heard);

                if (now >= until)
                {
                    Fail(Failed("The socket", CURLE_OPERATION_TIMEDOUT, "the service said nothing"));
                    return;
                }

                if (read == MCRead::Something)
                {
                    continue;
                }

                const int events = CURL_WAIT_POLLIN | (sent == MCSent::Blocked ? CURL_WAIT_POLLOUT : 0);
                curl_waitfd socket{.fd = _Socket, .events = static_cast<short>(events), .revents = 0};

                if (!Wait(socket, until - now))
                {
                    return;
                }

                if ((socket.revents & CURL_WAIT_POLLIN) != 0)
                {
                    // The service's pings too, which curl answers itself.
                    heard = Clock::now();
                }
            }
        }

        /// <summary>
        /// When to stop waiting for the network: a while after the service was last <paramref name="heard"/>; closed, a
        /// moment after the last of what's queued went, up to the most its close may take.
        /// </summary>
        Clock::time_point GiveUpAt(Clock::time_point heard) const
        {
            const std::scoped_lock lock(_Lock);

            if (!_ClosedAt.has_value())
            {
                return heard + _Waits.Silence;
            }

            return std::min(std::max(*_ClosedAt, _WentAt) + _Waits.Leave, *_ClosedAt + _Waits.LeaveMost);
        }

        /// <summary>Waits for <paramref name="socket"/>, a wake, or <paramref name="most"/>; false when it can't.</summary>
        bool Wait(curl_waitfd& socket, Clock::duration most)
        {
            const CURLMcode code =
                _Runner.Wait(std::span(&socket, 1), std::chrono::ceil<std::chrono::milliseconds>(most));
            return code == CURLM_OK || Fail(std::format("The socket failed: {}", curl_multi_strerror(code)));
        }

        /// <summary>Sends what's queued, in order, until it's all gone or the network takes no more.</summary>
        MCSent SendQueued()
        {
            for (;;)
            {
                if (!_Sending.has_value())
                {
                    // The one look at the queue and at whether it's closed, together.
                    const std::scoped_lock lock(_Lock);

                    if (_Outbox.empty())
                    {
                        return _State == State::Closed ? MCSent::Last : MCSent::All;
                    }

                    _Sending = std::move(_Outbox.front());
                    _Outbox.pop_front();
                    _SentBytes = 0;
                }

                const std::string_view left = std::string_view(_Sending->Data).substr(_SentBytes);
                size_t went = 0;
                const CURLcode code =
                    curl_ws_send(_Runner.Handle(), left.data(), left.size(), &went, 0, _Sending->Type);

                // What went counts whatever the answer: curl can take some and still say the network is full.
                if (went > 0)
                {
                    _SentBytes += went;
                    const std::scoped_lock lock(_Lock);
                    _WentAt = Clock::now();
                }

                if (code == CURLE_AGAIN)
                {
                    return MCSent::Blocked;
                }

                if (code != CURLE_OK)
                {
                    _SendFailed = Failed("Sending", code, _Runner.Why(code));
                    return MCSent::Failed;
                }

                if (_SentBytes == _Sending->Data.size())
                {
                    const std::scoped_lock lock(_Lock);
                    _UnsentBytes -= std::min(_UnsentBytes, _SentBytes);
                    _Sending.reset();
                }
            }
        }

        /// <summary>Reads the next piece of what came, if any.</summary>
        MCRead ReadPiece()
        {
            size_t got = 0;
            const curl_ws_frame* frame = nullptr;
            const CURLcode code = curl_ws_recv(_Runner.Handle(), _Piece.data(), _Piece.size(), &got, &frame);

            if (code == CURLE_AGAIN)
            {
                return MCRead::Nothing;
            }

            if (code != CURLE_OK)
            {
                Fail(Failed("The socket", code,
                            code == CURLE_GOT_NOTHING ? "the service ended it without a close" : _Runner.Why(code)));
                return MCRead::Failed;
            }

            Took(*frame, {reinterpret_cast<const char*>(_Piece.data()), got});
            return MCRead::Something;
        }

        /// <summary>
        /// A piece of a message or of the service's close: a frame's comes in several, and a message in several frames.
        /// (curl answers pings, and says nothing of them.)
        /// </summary>
        void Took(const curl_ws_frame& frame, std::string_view piece)
        {
            if ((frame.flags & CURLWS_CLOSE) != 0)
            {
                _Farewell += piece;

                if (frame.bytesleft == 0)
                {
                    AnswerClose(std::exchange(_Farewell, {}));
                }

                return;
            }

            // Once it's closed, what still comes is read only to be out of the way.
            if ((frame.flags & (CURLWS_TEXT | CURLWS_BINARY)) == 0 || GetState() != State::Open)
            {
                return;
            }

            // What the frame has yet to bring counts, so one too big is never gathered.
            const size_t whole = _Partial.Data.size() + piece.size() + static_cast<size_t>(frame.bytesleft);
            const std::scoped_lock lock(_Lock);

            if (whole > MaxMessageBytes)
            {
                Close(CodeText(MessageTooBig),
                      std::format("the service sent a message over {} bytes", MaxMessageBytes));
                return;
            }

            if (_InboxBytes + whole > MaxUnreadBytes)
            {
                Close(CodeText(MessageTooBig),
                      std::format("the service sent over {} bytes the game hadn't read", MaxUnreadBytes));
                return;
            }

            _Partial.Binary = (frame.flags & CURLWS_BINARY) != 0;
            _Partial.Data += piece;

            if (frame.bytesleft == 0 && (frame.flags & CURLWS_CONT) == 0)
            {
                _InboxBytes += _Partial.Data.size();
                _Inbox.push_back(std::exchange(_Partial, {}));
            }
        }

        /// <summary>
        /// The service's close, <paramref name="farewell"/> its code and reason: answered with its code, as one is
        /// (RFC 6455's 5.5.1).
        /// </summary>
        void AnswerClose(std::string_view farewell)
        {
            const bool coded = farewell.size() >= CodeBytes;
            const auto byte = [farewell](size_t at)
            { return static_cast<unsigned>(static_cast<uint8_t>(farewell[at])); };
            const unsigned code = coded ? byte(0) << ByteBits | byte(1) : NoCodeGiven;
            const std::string_view reason = coded ? farewell.substr(CodeBytes) : std::string_view();
            const std::scoped_lock lock(_Lock);
            // (Closed already, the game's own close is on its way, and is the answer.)
            Close(std::string(farewell.substr(0, coded ? CodeBytes : 0)),
                  std::format("closed ({}){}{}", code, reason.empty() ? "" : ": ", reason));
        }

        /// <summary>
        /// The last of it sent, ends this side's sending and reads on until the service ends its own, a moment at most. A
        /// connection closed with something unread is reset, and what the service hadn't read of it yet (a leave) can go
        /// with it: a service that carries a game's links is always sending.
        /// </summary>
        void LetServiceEnd()
        {
            // The system's own calls: MCSocket's go to the game's network, which knows only the sockets it made.
            MCSocketTransport system;
            const auto socket = static_cast<MCSocket::Handle>(_Socket);

            if (!system.EndSending(socket))
            {
                return;
            }

            const Clock::time_point until = Clock::now() + _Waits.Leave;

            for (auto now = Clock::now(); now < until; now = Clock::now())
            {
                const int got = system.Receive(socket, _Piece);

                if (got < 0)
                {
                    return;
                }

                curl_waitfd waiting{.fd = _Socket, .events = CURL_WAIT_POLLIN, .revents = 0};

                if (got == 0 && !Wait(waiting, until - now))
                {
                    return;
                }
            }
        }

        /// <summary>
        /// Closes it, under the lock, with <paramref name="close"/> (its code and reason) to go in place of the links' bytes
        /// that wait, after any text, if it's open: once, with the first reason given.
        /// </summary>
        void Close(std::string close, std::string why)
        {
            if (_State == State::Open)
            {
                std::erase_if(_Outbox, [](const MCOutgoing& each) { return each.Type == CURLWS_BINARY; });
                _Outbox.push_back({.Type = CURLWS_CLOSE, .Data = std::move(close)});
            }

            End(std::move(why));
        }

        /// <summary>Ends it, from the socket's thread, with nothing more to go: false, for a step that failed.</summary>
        bool Fail(std::string why)
        {
            const std::scoped_lock lock(_Lock);
            _Outbox.clear();
            End(std::move(why));
            return false;
        }

        /// <summary>Marks it closed, under the lock, with the first reason given.</summary>
        void End(std::string why)
        {
            if (_State != State::Closed)
            {
                _State = State::Closed;
                _Why = std::move(why);
                _ClosedAt = Clock::now();
                // Nothing counts as waiting now (Unsent), as elsewhere: a count left would hold the service's other
                // sockets' sends.
                _UnsentBytes = 0;
            }
        }

        const MCCurlSocketWaits _Waits;

        /// <summary>The game's side, under the lock.</summary>
        mutable std::mutex _Lock;
        State _State = State::Opening;
        /// <summary>Closed, its close gone or given up on, and its connection let go of.</summary>
        bool _Finished = false;
        std::string _Why;
        std::vector<Message> _Inbox;
        size_t _InboxBytes = 0;
        std::deque<MCOutgoing> _Outbox;
        size_t _UnsentBytes = 0;
        std::optional<Clock::time_point> _ClosedAt;
        /// <summary>When the network last took anything.</summary>
        Clock::time_point _WentAt{};

        /// <summary>The socket's thread's own (but the runner's Cancel and Wake).</summary>
        MCCurlRunner _Runner;
        curl_socket_t _Socket = CURL_SOCKET_BAD;
        /// <summary>What's being sent, how much of it has gone, and why the last send failed.</summary>
        std::optional<MCOutgoing> _Sending;
        size_t _SentBytes = 0;
        std::string _SendFailed;
        /// <summary>What's being read: a message, and the service's close.</summary>
        Message _Partial;
        std::string _Farewell;
        std::vector<uint8_t> _Piece = std::vector<uint8_t>(PieceBytes);
    };

    /// <summary>
    /// The game's WebSocket: its working part (MCSocketWork) on a thread of its own, which owns it too. Destroyed, it
    /// closes and hands its thread to the thread keeper, which joins it once its close has gone, so the game's thread
    /// never waits for the network.
    /// </summary>
    class MCWebSocketCurl final : public MCWebSocket
    {
    public:
        MCWebSocketCurl(const std::string& url, const MCCurlSocketWaits& waits)
            : _Work(std::make_shared<MCSocketWork>(waits)), _Worker([work = _Work, url] { work->Run(url); })
        {
        }

        ~MCWebSocketCurl() override
        {
            Close();
            MCThreadKeeper::Process().Keep(std::move(_Worker));
        }

        MCWebSocketCurl(const MCWebSocketCurl&) = delete;
        MCWebSocketCurl& operator=(const MCWebSocketCurl&) = delete;

        void SendText(std::string_view text) override { _Work->Send(CURLWS_TEXT, std::string(text)); }

        void SendBinary(std::span<const uint8_t> bytes) override
        {
            _Work->Send(CURLWS_BINARY, std::string(bytes.begin(), bytes.end()));
        }

        std::vector<Message> Take() override { return _Work->Take(); }
        State GetState() const override { return _Work->GetState(); }
        bool Finished() const override { return _Work->Finished(); }
        std::string WhyClosed() const override { return _Work->WhyClosed(); }
        size_t Unsent() const override { return _Work->Unsent(); }
        void Close() override { _Work->CloseWith(NormalClosure); }
        void CloseAway() override { _Work->CloseWith(MCWebSocketAwayCode); }

    private:
        std::shared_ptr<MCSocketWork> _Work;
        /// <summary>Last, so it starts once its working part is made.</summary>
        std::thread _Worker;
    };
}

std::unique_ptr<MCWebSocket> MCOpenCurlWebSocket(const std::string& url, const MCCurlSocketWaits& waits)
{
    return std::make_unique<MCWebSocketCurl>(url, waits);
}

#ifdef __linux__
std::unique_ptr<MCWebSocket> MCOpenWebSocket(const std::string& url)
{
    return MCOpenCurlWebSocket(url);
}
#endif
