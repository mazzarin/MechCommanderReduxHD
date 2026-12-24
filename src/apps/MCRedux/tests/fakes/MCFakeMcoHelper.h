#pragma once

#include "network/MCMcoRelay.h"
#include "platform/MCDirectPlay.h"
#include "platform/MCSocket.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstring>
#include <deque>
#include <functional>
#include <limits>
#include <map>
#include <mutex>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>

// Port-only (Redux HD; the workspace's SPEC-launcher-route.md): what stands between a launcher's guest's game and its
// host's in MechCommander Online: its helper's port on the guest's computer, whose one connection and datagrams go to the
// host's game, and which takes the game as in its match only once the join has passed as it reads it. The way there (MCO's
// relay) is straight here. MCPortCarry alone carries a port on one network to a game on another: a host's game on this
// computer reached over the links of an internet game on the stand-in service.
namespace MCFakeMcoHelper
{
    /// <summary>How long a carry's connection to the game may take, and how long its thread rests between its passes.</summary>
    inline constexpr int ConnectMs = 2000;
    inline constexpr std::chrono::milliseconds Rest{1};

    /// <summary>
    /// Carries what comes to a port on one network, connections and datagrams, to a game's on another, and what the game
    /// answers back, on a thread of its own until it goes.
    /// </summary>
    class MCPortCarry
    {
    public:
        /// <summary>The port's own sockets, already open: this closes neither.</summary>
        struct MCPort
        {
            MCNetTransport& Net;
            MCSocket::Handle Listener = MCSocket::InvalidHandle;
            MCSocket::Handle Datagrams = MCSocket::InvalidHandle;
        };

        struct MCOptions
        {
            /// <summary>The most connections it ever takes.</summary>
            size_t Connections = std::numeric_limits<size_t>::max();
            /// <summary>The port the game's answers to searches are made to say, as MCO's helper makes them; none: theirs.</summary>
            std::optional<uint16_t> AnswerPort;
            /// <summary>How much later than it comes each answer to a search goes on: the way's round trip.</summary>
            std::chrono::milliseconds AnswerAfter{0};
            /// <summary>
            /// Asked of each of the game's answers to searches as it comes (on its thread): whether it's lost on the way;
            /// none: every one goes on.
            /// </summary>
            std::function<bool()> Loses;
            /// <summary>Told each connection's bytes as they pass, from the caller or the game (on its thread).</summary>
            std::function<void(bool fromCaller, std::span<const uint8_t> bytes)> Passing;
            /// <summary>Done each pass (on its thread).</summary>
            std::function<void()> EachPass;
        };

        MCPortCarry(MCPort port, MCNetTransport& gameNet, MCSocket::Address game, MCOptions options)
            : _Port(port)
            , _GameNet(gameNet)
            , _Game(game)
            , _Options(std::move(options))
            , _Thread(
                  [this](const std::stop_token& stop)
                  {
                      while (!stop.stop_requested())
                      {
                          Pass();
                          std::this_thread::sleep_for(Rest);
                      }

                      CloseAll();
                  })
        {
        }

        /// <summary>The connections it has taken, those over included.</summary>
        size_t Connections() const { return _Taken; }
        /// <summary>The connections open now.</summary>
        size_t Open() const { return _Open; }
        /// <summary>The searches' questions carried to the game, and its answers carried back (none lost on the way).</summary>
        size_t Questions() const { return _Questions; }
        size_t Answers() const { return _Answered; }

    private:
        static constexpr size_t ReadBytes = 4096;

        /// <summary>A connection's two ends, and what waits to go on to each.</summary>
        struct MCPair
        {
            MCSocket::Handle Caller = MCSocket::InvalidHandle;
            MCSocket::Handle Game = MCSocket::InvalidHandle;
            std::vector<uint8_t> ToCaller;
            std::vector<uint8_t> ToGame;
            bool Over = false;
        };

        /// <summary>A game's answer to a search on its way back.</summary>
        struct MCAnswer
        {
            std::chrono::steady_clock::time_point At;
            MCSocket::Address To;
            std::vector<uint8_t> Bytes;
        };

        /// <summary>Takes in what <paramref name="socket"/> has, into <paramref name="onward"/>; false once it's closed.</summary>
        bool Take(MCNetTransport& net, MCSocket::Handle socket, std::vector<uint8_t>& onward, bool fromCaller)
        {
            std::array<uint8_t, ReadBytes> buffer{};

            for (;;)
            {
                const int read = net.Receive(socket, buffer);

                if (read <= 0)
                {
                    return read == 0;
                }

                const std::span<const uint8_t> bytes(buffer.data(), static_cast<size_t>(read));

                if (_Options.Passing)
                {
                    _Options.Passing(fromCaller, bytes);
                }

                onward.insert(onward.end(), bytes.begin(), bytes.end());
            }
        }

        /// <summary>Sends on what waits for <paramref name="socket"/>, as much as it takes now; false once it's closed.</summary>
        static bool Give(MCNetTransport& net, MCSocket::Handle socket, std::vector<uint8_t>& waiting)
        {
            if (waiting.empty())
            {
                return true;
            }

            const int sent = net.Send(socket, waiting);

            if (sent > 0)
            {
                waiting.erase(waiting.begin(), waiting.begin() + sent);
            }

            return sent >= 0;
        }

        void Pass()
        {
            if (_Options.EachPass)
            {
                _Options.EachPass();
            }

            MCSocket::Address from{};

            if (_Taken < _Options.Connections)
            {
                if (const MCSocket::Handle caller = _Port.Net.AcceptTcp(_Port.Listener, from);
                    caller != MCSocket::InvalidHandle)
                {
                    ++_Taken;
                    const MCSocket::Handle game = _GameNet.ConnectTcp(_Game, ConnectMs);

                    if (game == MCSocket::InvalidHandle)
                    {
                        _Port.Net.Close(caller);
                    }
                    else
                    {
                        _Pairs.push_back({.Caller = caller, .Game = game});
                    }
                }
            }

            for (MCPair& pair : _Pairs)
            {
                const bool callerIn = Take(_Port.Net, pair.Caller, pair.ToGame, true);
                const bool gameIn = Take(_GameNet, pair.Game, pair.ToCaller, false);
                const bool gameOut = Give(_GameNet, pair.Game, pair.ToGame);
                const bool callerOut = Give(_Port.Net, pair.Caller, pair.ToCaller);
                pair.Over = !callerIn || !gameIn || !gameOut || !callerOut;

                if (pair.Over)
                {
                    ClosePair(pair);
                }
            }

            std::erase_if(_Pairs, [](const MCPair& pair) { return pair.Over; });
            _Open = _Pairs.size();
            PassDatagrams();
        }

        /// <summary>Each caller's datagrams to the game from a socket of its own, and the game's answers back to it.</summary>
        void PassDatagrams()
        {
            std::array<uint8_t, ReadBytes> buffer{};
            MCSocket::Address from{};

            for (int size = 0; (size = _Port.Net.ReceiveFrom(_Port.Datagrams, buffer, from)) > 0;)
            {
                const auto [at, fresh] = _Callers.try_emplace({from.Ip, from.Port}, MCSocket::InvalidHandle);

                if (fresh)
                {
                    at->second = _GameNet.OpenUdp(0);
                }

                ++_Questions;

                static_cast<void>(
                    _GameNet.SendTo(at->second, _Game, std::span(buffer).first(static_cast<size_t>(size))));
            }

            for (const auto& [caller, socket] : _Callers)
            {
                for (int size = 0; (size = _GameNet.ReceiveFrom(socket, buffer, from)) > 0;)
                {
                    if (_Options.Loses && _Options.Loses())
                    {
                        continue;
                    }

                    const std::span<uint8_t> answer = std::span(buffer).first(static_cast<size_t>(size));

                    if (_Options.AnswerPort.has_value())
                    {
                        MCMcoRelay::SetAnswerPort(answer, *_Options.AnswerPort);
                    }

                    _Answers.push_back({.At = std::chrono::steady_clock::now() + _Options.AnswerAfter,
                                        .To = MCSocket::Address{caller.first, caller.second},
                                        .Bytes = std::vector<uint8_t>(answer.begin(), answer.end())});
                    ++_Answered;
                }
            }

            while (!_Answers.empty() && _Answers.front().At <= std::chrono::steady_clock::now())
            {
                static_cast<void>(_Port.Net.SendTo(_Port.Datagrams, _Answers.front().To, _Answers.front().Bytes));
                _Answers.pop_front();
            }
        }

        void ClosePair(const MCPair& pair)
        {
            _Port.Net.Close(pair.Caller);
            _GameNet.Close(pair.Game);
        }

        void CloseAll()
        {
            std::ranges::for_each(_Pairs, [this](const MCPair& pair) { ClosePair(pair); });
            std::ranges::for_each(_Callers, [this](const auto& caller) { _GameNet.Close(caller.second); });
        }

        MCPort _Port;
        MCNetTransport& _GameNet;
        MCSocket::Address _Game;
        MCOptions _Options;
        std::vector<MCPair> _Pairs;
        std::map<std::pair<uint32_t, uint16_t>, MCSocket::Handle> _Callers;
        std::deque<MCAnswer> _Answers;
        std::atomic<size_t> _Taken = 0;
        std::atomic<size_t> _Open = 0;
        std::atomic<size_t> _Questions = 0;
        std::atomic<size_t> _Answered = 0;
        /// <summary>Last: it runs on the rest, and stops before they go.</summary>
        std::jthread _Thread;
    };

    /// <summary>A computer's port taken for a carry: its listener and its datagrams' socket, closed as it goes.</summary>
    struct MCSystemPort
    {
        MCSocketTransport Net;
        MCSocket::Handle Listener = MCSocket::InvalidHandle;
        MCSocket::Handle Datagrams = MCSocket::InvalidHandle;

        explicit MCSystemPort(uint16_t port) : Listener(Net.ListenTcp(port)), Datagrams(Net.OpenUdp(port)) {}

        ~MCSystemPort()
        {
            Net.Close(Listener);
            Net.Close(Datagrams);
        }

        MCSystemPort(const MCSystemPort&) = delete;
        MCSystemPort& operator=(const MCSystemPort&) = delete;

        bool Taken() const { return Listener != MCSocket::InvalidHandle && Datagrams != MCSocket::InvalidHandle; }
        MCPortCarry::MCPort Port() { return {.Net = Net, .Listener = Listener, .Datagrams = Datagrams}; }
    };

    /// <summary>
    /// MCO's helper on a guest's computer: its port carried to the host's game at 127.0.0.1, one connection and no more
    /// (it stops listening as it takes it), the join on it read as the helper reads it (4.0.6.9's, its machine code): the
    /// request's magic, application and session; the answer's result, the same two, and the session's name, the one MCO's
    /// launcher gave its host; the player's token; and the player's answer, with that token, no error and an id. MCO's
    /// launcher ends a guest's game it hasn't seen through to there in 45 seconds, and the game once the connection ends.
    /// </summary>
    class MCHelper
    {
    public:
        /// <summary>
        /// At <paramref name="port"/>, the host's game (hosting <paramref name="sessionName"/>) on
        /// <paramref name="gamePort"/>, its answers to searches <paramref name="trip"/> later than they come: MCO's
        /// relay's round trip; <paramref name="loses"/> says which are lost on the way (MCPortCarry's Loses).
        /// </summary>
        MCHelper(uint16_t port, uint16_t gamePort, std::string_view sessionName, std::chrono::milliseconds trip = {},
                 std::function<bool()> loses = {})
            : _SessionName(sessionName)
            , _Port(port)
            , _Carry(_Port.Port(), _GameSockets, MCSocket::Address{MCSocket::LoopbackIp, gamePort},
                     {.Connections = 1,
                      .AnswerPort = port,
                      .AnswerAfter = trip,
                      .Loses = std::move(loses),
                      .Passing = [this](bool fromGame, std::span<const uint8_t> bytes) { Hear(fromGame, bytes); },
                      .EachPass = {}})
        {
        }

        /// <summary>Whether it has its port.</summary>
        bool Listening() const { return _Port.Taken(); }
        /// <summary>Whether the join has passed as it waits for it: MCO's launcher takes the game as in the match.</summary>
        bool Joined() const { return _Step == MCStep::Joined; }
        size_t Connections() const { return _Carry.Connections(); }
        /// <summary>The searches' questions it has carried to the host's game, and the answers back.</summary>
        size_t Questions() const { return _Carry.Questions(); }
        size_t Answers() const { return _Carry.Answers(); }
        /// <summary>Whether its connection has ended: MCO's launcher ends the game.</summary>
        bool Ended() const { return _Carry.Connections() != 0 && _Carry.Open() == 0; }
        /// <summary>The frames passed either way since the join: a game played over MCO's relay.</summary>
        size_t FramesSinceJoined() const { return _FramesSince; }

    private:
        /// <summary>The frames of a join, as the game's DirectPlay stand-in numbers them, and its first word.</summary>
        static constexpr uint8_t JoinRequest = 1;
        static constexpr uint8_t JoinReply = 2;
        static constexpr uint8_t CreatePlayer = 3;
        static constexpr uint8_t CreateReply = 5;
        static constexpr uint32_t Magic = 0x3147434d;
        /// <summary>A frame's size, before its type and its payload (counted in it).</summary>
        static constexpr size_t SizeBytes = 4;
        /// <summary>Where the helper reads the request's application and session, and the least it takes as one.</summary>
        static constexpr size_t RequestApplicationAt = 0x4;
        static constexpr size_t RequestSessionAt = 0x14;
        static constexpr size_t RequestLeast = 0x28;
        /// <summary>Where it reads the answer's session, application and name (its length first).</summary>
        static constexpr size_t ReplySessionAt = 0x8;
        static constexpr size_t ReplyApplicationAt = 0x18;
        static constexpr size_t ReplyNameSizeAt = 0x48;
        static constexpr size_t ReplyNameAt = 0x4c;
        static constexpr size_t CreatedLeast = 0xc;

        enum class MCStep : uint8_t
        {
            Request,
            Reply,
            Player,
            Created,
            Joined,
        };

        static uint32_t Word(std::span<const uint8_t> bytes, size_t at)
        {
            uint32_t word = 0;
            std::memcpy(&word, bytes.data() + at, sizeof(word));
            return word;
        }

        static bool Same(std::span<const uint8_t> bytes, size_t at, const std::array<uint8_t, sizeof(_GUID)>& guid)
        {
            return std::ranges::equal(bytes.subspan(at, guid.size()), guid);
        }

        void Hear(bool fromGame, std::span<const uint8_t> bytes)
        {
            std::vector<uint8_t>& said = _Said[fromGame ? 0 : 1];
            said.insert(said.end(), bytes.begin(), bytes.end());

            while (said.size() > SizeBytes && said.size() - SizeBytes >= Word(said, 0))
            {
                const size_t size = Word(said, 0);
                const std::vector<uint8_t> frame(said.begin() + SizeBytes, said.begin() + SizeBytes + size);
                said.erase(said.begin(), said.begin() + SizeBytes + size);
                HearFrame(fromGame, frame.front(), std::span(frame).subspan(1));
            }
        }

        void HearFrame(bool fromGame, uint8_t type, std::span<const uint8_t> payload)
        {
            const MCStep step = _Step;

            if (step == MCStep::Joined)
            {
                ++_FramesSince;
            }
            else if (step == MCStep::Request && fromGame && type == JoinRequest && payload.size() >= RequestLeast &&
                     Word(payload, 0) == Magic)
            {
                std::ranges::copy(payload.subspan(RequestApplicationAt, _Application.size()), _Application.begin());
                std::ranges::copy(payload.subspan(RequestSessionAt, _Session.size()), _Session.begin());
                _Step = MCStep::Reply;
            }
            else if (step == MCStep::Reply && !fromGame && type == JoinReply &&
                     payload.size() >= ReplyNameAt + _SessionName.size() && Word(payload, 0) == DP_OK &&
                     Same(payload, ReplySessionAt, _Session) && Same(payload, ReplyApplicationAt, _Application) &&
                     Word(payload, ReplyNameSizeAt) == _SessionName.size() &&
                     std::ranges::equal(payload.subspan(ReplyNameAt, _SessionName.size()), _SessionName))
            {
                _Step = MCStep::Player;
            }
            else if (step == MCStep::Player && fromGame && type == CreatePlayer && payload.size() >= sizeof(uint32_t))
            {
                _Token = Word(payload, 0);
                _Step = MCStep::Created;
            }
            else if (step == MCStep::Created && !fromGame && type == CreateReply && payload.size() >= CreatedLeast &&
                     Word(payload, 0) == _Token && Word(payload, sizeof(uint32_t)) == DP_OK &&
                     Word(payload, 2 * sizeof(uint32_t)) != 0)
            {
                _Step = MCStep::Joined;
            }
        }

        std::string _SessionName;
        /// <summary>What each way has said, up to its last whole frame: the game's, the host's.</summary>
        std::array<std::vector<uint8_t>, 2> _Said;
        std::array<uint8_t, sizeof(_GUID)> _Application{};
        std::array<uint8_t, sizeof(_GUID)> _Session{};
        uint32_t _Token = 0;
        std::atomic<MCStep> _Step = MCStep::Request;
        std::atomic<size_t> _FramesSince = 0;
        MCSystemPort _Port;
        MCSocketTransport _GameSockets;
        /// <summary>Last: its thread reads the rest.</summary>
        MCPortCarry _Carry;
    };
}
