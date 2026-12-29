#pragma once

#include "MCTest.h"
#include "platform/MCSocket.h"
#include "update/MCHttpTransfer.h"

#include <atomic>
#include <map>
#include <thread>

/// <summary>
/// Hosts on this machine for the tests of what fetches a release (ContentSourceTests.cpp, InstallerTests.cpp) or posts
/// (McoApiTests.cpp), and of a transfer itself (CurlTests.cpp).
/// </summary>
namespace MCTestHosts
{
    constexpr std::string_view HostFolder = "/content/";
    /// <summary>A request's head must arrive within this, or the test host drops it.</summary>
    constexpr auto RequestTime = std::chrono::seconds(5);
    constexpr auto PollTime = std::chrono::milliseconds(1);
    /// <summary>The longest a stalled answer holds its connection.</summary>
    constexpr auto HoldTime = std::chrono::seconds(20);

    /// <summary>Bytes no two runs differ in, and no two places in them repeat soon.</summary>
    inline std::string Bytes(size_t count)
    {
        std::string bytes(count, '\0');
        uint32_t state = 20261105;

        for (char& byte : bytes)
        {
            state = state * 1664525u + 1013904223u;
            byte = static_cast<char>(state >> 24);
        }

        return bytes;
    }

    inline std::string Lower(std::string text)
    {
        std::ranges::transform(text, text.begin(),
                               [](char c) { return c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c; });
        return text;
    }

    /// <summary>A port on this machine nothing listens on: a connection to it is refused.</summary>
    inline uint16_t ClosedPort()
    {
        MCSocketTransport net;
        REQUIRE(net.Startup());
        const MCSocket::Handle listener = net.ListenTcp(0);
        REQUIRE(listener != MCSocket::InvalidHandle);
        const uint16_t port = net.LocalPort(listener);
        net.Close(listener);
        return port;
    }

    /// <summary>
    /// A host on this machine for the tests: serves files from memory under /content/, whole or from a byte on
    /// ("Range: bytes=N-"), one connection at a time, each closed after its answer. It can ignore ranges, as a host
    /// may, cut the next answer off after some bytes, as a lost connection does, answer the next requests with a
    /// failure, as a busy host does, send a file's requests on to another address, as GitHub does, stall the next
    /// answer after some bytes, send its answers slowly, answer nothing at all, as a firewall or proxy that swallows a
    /// connection does, and close a connection without answering, as one that drops it does.
    /// </summary>
    class MCTestHost
    {
    public:
        explicit MCTestHost(std::map<std::string, std::string, std::less<>> files) : _Files(std::move(files))
        {
            REQUIRE(_Net.Startup());
            _Listener = _Net.ListenTcp(0);
            REQUIRE(_Listener != MCSocket::InvalidHandle);
            _Port = _Net.LocalPort(_Listener);
            _Thread = std::thread([this] { Serve(); });
        }

        MCTestHost(const MCTestHost&) = delete;
        MCTestHost& operator=(const MCTestHost&) = delete;

        ~MCTestHost()
        {
            _Stop = true;
            _Thread.join();
            _Net.Close(_Listener);
        }

        std::string Address() const { return Root() + std::string(HostFolder); }

        /// <summary>This host's address without a folder; as a proxy's, it serves its own files' requests.</summary>
        std::string Root() const { return std::format("http://127.0.0.1:{}", _Port); }

        void IgnoreRanges() { _IgnoreRanges = true; }

        /// <summary>
        /// The next answer's body stops after <paramref name="bytes"/> bytes; the connection closes once the client
        /// has passed them on (<see cref="Passed"/>), as a connection lost midway has been passing bytes on all along.
        /// </summary>
        void CutAfter(int64_t bytes)
        {
            _Passed = 0;
            _CutAfter = bytes;
        }

        /// <summary>The client passed on <paramref name="bytes"/> more bytes (its fetch's received).</summary>
        void Passed(uint64_t bytes) { _Passed += bytes; }

        /// <summary>
        /// The next answer sends <paramref name="bytes"/> bytes of its body, then nothing more, the connection held
        /// open until the client closes it.
        /// </summary>
        void StallAfter(int64_t bytes) { _StallAfter = bytes; }

        /// <summary>
        /// Answers with a file have one more line in their heads, sent in <paramref name="pieces"/> pieces,
        /// <paramref name="wait"/> before each.
        /// </summary>
        void SlowHead(int pieces, std::chrono::milliseconds wait)
        {
            _HeadPieces = pieces;
            _HeadWait = wait;
        }

        /// <summary>Answers send their body <paramref name="bytes"/> at a time, waiting <paramref name="wait"/> after each.</summary>
        void Pace(size_t bytes, std::chrono::milliseconds wait)
        {
            _PaceBytes = bytes;
            _PaceWait = wait;
        }

        /// <summary>The next <paramref name="count"/> requests are answered <paramref name="status"/>, with no body.</summary>
        void FailNext(int status, int count)
        {
            _FailStatus = status;
            _FailCount = count;
        }

        /// <summary>
        /// The next <paramref name="count"/> requests get no answer at all: each connection is held, silent, until the
        /// client gives up on it (or a long while). Those dropped (DropNext) come first.
        /// </summary>
        void SilentNext(int count) { _SilentCount = count; }

        /// <summary>
        /// The next <paramref name="count"/> requests' connections are closed at once, with no answer (before any
        /// SilentNext holds).
        /// </summary>
        void DropNext(int count) { _DropCount = count; }

        /// <summary>Requests for <paramref name="name"/> are sent on to <paramref name="address"/> (302), from now on.</summary>
        void Redirect(std::string name, std::string address)
        {
            const std::scoped_lock lock(_Lock);
            _Redirects.insert_or_assign(std::move(name), std::move(address));
        }

        /// <summary>Each request's Range header, in order (empty: none).</summary>
        std::vector<std::string> Ranges()
        {
            const std::scoped_lock lock(_Lock);
            return _Ranges;
        }

        /// <summary>Each request's file, as its name under /content/ (or its whole path when elsewhere), in order.</summary>
        std::vector<std::string> Paths()
        {
            const std::scoped_lock lock(_Lock);
            return _Paths;
        }

        /// <summary>How many requests asked for <paramref name="name"/>.</summary>
        size_t Asked(std::string_view name) { return static_cast<size_t>(std::ranges::count(Paths(), name)); }

    private:
        void Serve()
        {
            while (!_Stop)
            {
                MCSocket::Address from;
                const MCSocket::Handle client = _Net.AcceptTcp(_Listener, from);

                if (client == MCSocket::InvalidHandle)
                {
                    std::this_thread::sleep_for(PollTime);
                    continue;
                }

                Answer(client);
                _Net.Close(client);
            }
        }

        /// <summary>The request's head, or empty when it doesn't come.</summary>
        std::string Head(MCSocket::Handle client)
        {
            std::string head;
            const auto deadline = std::chrono::steady_clock::now() + RequestTime;

            while (head.find("\r\n\r\n") == std::string::npos)
            {
                std::array<uint8_t, 4096> buffer{};
                const int got = _Net.Receive(client, buffer);

                if (got < 0 || _Stop || std::chrono::steady_clock::now() > deadline)
                {
                    return {};
                }

                if (got == 0)
                {
                    std::this_thread::sleep_for(PollTime);
                    continue;
                }

                head.append(reinterpret_cast<const char*>(buffer.data()), static_cast<size_t>(got));
            }

            return head;
        }

        void Answer(MCSocket::Handle client)
        {
            const std::string head = Head(client);

            if (head.empty())
            {
                return;
            }

            const size_t pathStart = head.find(' ') + 1;
            std::string path = head.substr(pathStart, head.find(' ', pathStart) - pathStart);

            // A proxy is asked for the whole address.
            if (const std::string root = Root(); path.starts_with(root))
            {
                path.erase(0, root.size());
            }

            const std::string lower = Lower(head);
            constexpr std::string_view RangeField = "\r\nrange: ";
            std::string range;

            if (const size_t at = lower.find(RangeField); at != std::string::npos)
            {
                const size_t start = at + RangeField.size();
                range = head.substr(start, head.find("\r\n", start) - start);
            }

            const std::string name = path.starts_with(HostFolder) ? path.substr(HostFolder.size()) : path;
            std::optional<std::string> redirect;

            {
                const std::scoped_lock lock(_Lock);
                _Ranges.push_back(range);
                _Paths.push_back(name);

                if (const auto sentOn = _Redirects.find(name); sentOn != _Redirects.end())
                {
                    redirect = sentOn->second;
                }
            }

            if (_DropCount.fetch_sub(1) > 0)
            {
                return;
            }

            if (_SilentCount.fetch_sub(1) > 0)
            {
                Hold(client);
                return;
            }

            if (_FailCount.fetch_sub(1) > 0)
            {
                Send(client, std::format("HTTP/1.1 {} Failed\r\nContent-Length: 0\r\nConnection: close\r\n\r\n",
                                         _FailStatus.load()));
                return;
            }

            if (redirect)
            {
                Send(client, std::format("HTTP/1.1 302 Found\r\nLocation: {}\r\nContent-Length: 0\r\n"
                                         "Connection: close\r\n\r\n",
                                         *redirect));
                return;
            }

            const auto file = path.starts_with(HostFolder) ? _Files.find(path.substr(HostFolder.size())) : _Files.end();

            if (file == _Files.end())
            {
                Send(client, "HTTP/1.1 404 Not Found\r\nContent-Length: 0\r\nConnection: close\r\n\r\n");
                return;
            }

            const std::string& bytes = file->second;
            constexpr std::string_view RangeUnit = "bytes=";
            const bool ranged = range.starts_with(RangeUnit) && !_IgnoreRanges;
            const uint64_t first = ranged ? std::stoull(range.substr(RangeUnit.size())) : 0;

            if (ranged && first >= bytes.size())
            {
                Send(client, std::format("HTTP/1.1 416 Range Not Satisfiable\r\nContent-Range: bytes */{}\r\n"
                                         "Content-Length: 0\r\nConnection: close\r\n\r\n",
                                         bytes.size()));
                return;
            }

            std::string answer = ranged
                                     ? std::format("HTTP/1.1 206 Partial Content\r\nContent-Range: bytes {}-{}/{}\r\n",
                                                   first, bytes.size() - 1, bytes.size())
                                     : std::string("HTTP/1.1 200 OK\r\n");

            if (_HeadPieces > 0)
            {
                Send(client, std::exchange(answer, "\r\n") + "X-Slow: ");

                for (int piece = 0; piece < _HeadPieces; piece++)
                {
                    std::this_thread::sleep_for(_HeadWait.load());
                    Send(client, "x");
                }
            }

            answer += std::format("Content-Length: {}\r\nConnection: close\r\n\r\n", bytes.size() - first);
            const int64_t cut = _CutAfter.exchange(-1);
            const int64_t stall = _StallAfter.exchange(-1);
            const int64_t shortened = cut >= 0 ? cut : stall;
            const size_t sent = shortened >= 0 ? static_cast<size_t>(shortened) : bytes.size() - first;
            const std::string_view body = std::string_view(bytes).substr(static_cast<size_t>(first), sent);
            Send(client, answer);

            for (size_t at = 0; at < body.size() && !_Stop;)
            {
                const size_t piece = _PaceBytes > 0 ? std::min<size_t>(_PaceBytes, body.size() - at) : body.size();

                if (!Send(client, body.substr(at, piece)))
                {
                    return;
                }

                at += piece;

                if (_PaceBytes > 0)
                {
                    std::this_thread::sleep_for(_PaceWait.load());
                }
            }

            if (stall >= 0)
            {
                Hold(client);
            }

            // NSURLSession drops what it holds unpassed when the connection goes, so the cut waits for what was sent to
            // be passed on (or a long while).
            if (cut >= 0)
            {
                const auto deadline = std::chrono::steady_clock::now() + RequestTime;

                while (_Passed < body.size() && !_Stop && std::chrono::steady_clock::now() < deadline)
                {
                    std::this_thread::sleep_for(PollTime);
                }
            }
        }

        /// <summary>Sends nothing more, until the client closes the connection or the host stops (or a long while).</summary>
        void Hold(MCSocket::Handle client)
        {
            const auto deadline = std::chrono::steady_clock::now() + HoldTime;

            while (!_Stop && std::chrono::steady_clock::now() < deadline)
            {
                std::array<uint8_t, 256> buffer{};

                if (_Net.Receive(client, buffer) < 0)
                {
                    return;
                }

                std::this_thread::sleep_for(PollTime);
            }
        }

        /// <summary>Sends all of <paramref name="data"/>: false when the connection failed (or the host stops).</summary>
        bool Send(MCSocket::Handle client, std::string_view data)
        {
            while (!data.empty() && !_Stop)
            {
                const int sent = _Net.Send(client, {reinterpret_cast<const uint8_t*>(data.data()), data.size()});

                if (sent < 0)
                {
                    return false;
                }

                if (sent == 0)
                {
                    std::this_thread::sleep_for(PollTime);
                }

                data.remove_prefix(static_cast<size_t>(sent));
            }

            return data.empty();
        }

        MCSocketTransport _Net;
        std::map<std::string, std::string, std::less<>> _Files;
        MCSocket::Handle _Listener = MCSocket::InvalidHandle;
        uint16_t _Port = 0;
        std::thread _Thread;
        std::atomic<bool> _Stop = false;
        std::atomic<bool> _IgnoreRanges = false;
        std::atomic<int64_t> _CutAfter = -1;
        std::atomic<uint64_t> _Passed = 0;
        std::atomic<int64_t> _StallAfter = -1;
        std::atomic<int> _HeadPieces = 0;
        std::atomic<std::chrono::milliseconds> _HeadWait{};
        std::atomic<size_t> _PaceBytes = 0;
        std::atomic<std::chrono::milliseconds> _PaceWait{};
        std::atomic<int> _FailStatus = 0;
        std::atomic<int> _FailCount = 0;
        std::atomic<int> _SilentCount = 0;
        std::atomic<int> _DropCount = 0;
        std::mutex _Lock;
        std::vector<std::string> _Ranges;
        std::vector<std::string> _Paths;
        std::map<std::string, std::string, std::less<>> _Redirects;
    };

    /// <summary>
    /// A server on this machine for the platform's POST: takes the requests that come, one at a time, each read whole
    /// (its head, then its Content-Length's body) and kept, and answers each with the next scripted answer. The
    /// connection is then closed, or with an answer that doesn't say so ("Connection: close") waits for another request
    /// while new ones are taken too. An empty answer, or none left: the connection closed with no answer.
    /// </summary>
    class MCPostServer
    {
    public:
        explicit MCPostServer(std::vector<std::string> answers) : _Answers(std::move(answers))
        {
            REQUIRE(_Net.Startup());
            _Listener = _Net.ListenTcp(0);
            REQUIRE(_Listener != MCSocket::InvalidHandle);
            _Port = _Net.LocalPort(_Listener);
            _Thread = std::thread([this] { Serve(); });
        }

        MCPostServer(const MCPostServer&) = delete;
        MCPostServer& operator=(const MCPostServer&) = delete;

        ~MCPostServer()
        {
            _Stop = true;
            _Thread.join();
            _Net.Close(_Listener);
        }

        std::string Address(std::string_view path) const { return std::format("http://127.0.0.1:{}{}", _Port, path); }

        /// <summary>Each request as it came (its head and body).</summary>
        std::vector<std::string> Requests()
        {
            const std::scoped_lock lock(_Lock);
            return _Requests;
        }

        /// <summary>How many connections have come.</summary>
        size_t Connections() const { return _Connections; }

    private:
        void Serve()
        {
            constexpr std::string_view Closing = "Connection: close";
            size_t answered = 0;
            MCSocket::Handle kept = MCSocket::InvalidHandle;

            while (!_Stop)
            {
                std::array<MCSocketTransport::MCWaiting, 2> waiting{{{.Socket = _Listener}, {.Socket = kept}}};
                MCSocketTransport::Wait(waiting, static_cast<int>(PollTime.count()));
                MCSocket::Address from;
                const MCSocket::Handle client =
                    waiting[1].Ready ? std::exchange(kept, MCSocket::InvalidHandle) : _Net.AcceptTcp(_Listener, from);

                if (client == MCSocket::InvalidHandle)
                {
                    continue;
                }

                _Connections += waiting[1].Ready ? 0 : 1;
                bool keep = false;

                if (std::string request = Read(client); !request.empty())
                {
                    {
                        const std::scoped_lock lock(_Lock);
                        _Requests.push_back(std::move(request));
                    }

                    if (answered < _Answers.size())
                    {
                        const std::string& answer = _Answers[answered++];
                        Send(client, answer);
                        keep = !answer.empty() && !answer.contains(Closing);
                    }
                }

                _Net.Close(keep ? std::exchange(kept, client) : client);
            }

            _Net.Close(kept);
        }

        /// <summary>A request whole, or empty when it doesn't come in time.</summary>
        std::string Read(MCSocket::Handle client)
        {
            constexpr std::string_view HeadEnd = "\r\n\r\n";
            constexpr std::string_view LengthField = "content-length: ";
            std::string request;
            std::optional<size_t> whole;
            const auto deadline = std::chrono::steady_clock::now() + RequestTime;

            while (!whole || request.size() < *whole)
            {
                std::array<uint8_t, 4096> buffer{};
                const int got = _Net.Receive(client, buffer);

                if (got < 0 || _Stop || std::chrono::steady_clock::now() > deadline)
                {
                    return {};
                }

                if (got == 0)
                {
                    std::this_thread::sleep_for(PollTime);
                    continue;
                }

                request.append(reinterpret_cast<const char*>(buffer.data()), static_cast<size_t>(got));
                const size_t headEnd = request.find(HeadEnd);

                if (!whole && headEnd != std::string::npos)
                {
                    std::string head = request.substr(0, headEnd);
                    std::ranges::transform(head, head.begin(), [](char c)
                                           { return c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c; });
                    const size_t at = head.find(LengthField);
                    const size_t length =
                        at != std::string::npos ? std::stoul(head.substr(at + LengthField.size())) : 0;
                    whole = headEnd + HeadEnd.size() + length;
                }
            }

            return request;
        }

        void Send(MCSocket::Handle client, std::string_view data)
        {
            const auto deadline = std::chrono::steady_clock::now() + RequestTime;

            while (!data.empty() && !_Stop && std::chrono::steady_clock::now() < deadline)
            {
                const int sent = _Net.Send(client, {reinterpret_cast<const uint8_t*>(data.data()), data.size()});

                if (sent < 0)
                {
                    return;
                }

                if (sent == 0)
                {
                    std::this_thread::sleep_for(PollTime);
                }

                data.remove_prefix(static_cast<size_t>(sent));
            }
        }

        MCSocketTransport _Net;
        std::vector<std::string> _Answers;
        MCSocket::Handle _Listener = MCSocket::InvalidHandle;
        uint16_t _Port = 0;
        std::atomic<bool> _Stop = false;
        std::atomic<size_t> _Connections = 0;
        std::mutex _Lock;
        std::vector<std::string> _Requests;
        std::thread _Thread;
    };

    /// <summary>Gathers an answer: its status, and how many it was told, its range and its body.</summary>
    class MCGathered final : public MCHttpSource::MCReply
    {
    public:
        bool Status(int status, std::string_view contentRange) override
        {
            Code = status;
            ContentRange = contentRange;
            ++Statuses;
            return true;
        }

        bool Body(std::span<const char> bytes) override
        {
            Text.append(bytes.data(), bytes.size());
            return true;
        }

        int Code = 0;
        int Statuses = 0;
        std::string ContentRange;
        std::string Text;
    };
}
