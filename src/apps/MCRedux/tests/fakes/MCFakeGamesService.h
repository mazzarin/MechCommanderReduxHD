#pragma once

#include "lib/MCOptionalRef.h"
#include "platform/MCServiceSignaling.h"
#include "platform/MCWebSocket.h"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <cctype>
#include <atomic>
#include <chrono>
#include <format>
#include <map>
#include <mutex>

// A stand-in for the games service in the process, for one game (its protocol as tools/cloudflare/games/README.md in the
// workspace has it): hosting, joining by the code, the signals passed with each guest's tag, pings, the host's room kept,
// a guest's leaving told to its host and a host's to its guests. As over a network, a socket's opening lands only when
// its game next uses it, after what its open sockets sent meanwhile (a new socket opens round trips later). No relays
// (the links are on the loopback), no WebSocket path and no list (tests/fakes/MCServiceScript.h scripts the list).
namespace MCFakeGames
{
    using Json = nlohmann::json;

    /// <summary>The service's address, the code it gives the one game hosted on it, and that game's token.</summary>
    constexpr std::string_view ServiceUrl = "wss://games.test";
    constexpr std::string_view GameCode = "K7QF";
    constexpr std::string_view GameToken = "0123456789abcdef0123456789abcdef";
    /// <summary>
    /// Port-only (Redux HD; SPEC-mco-hosting.md's "Our network in an MCO host's battles"): where an MCO session's battle
    /// is looked for, and a host's session as its URL says it.
    /// </summary>
    constexpr std::string_view McoPath = "/mco/";
    constexpr std::string_view McoSessionField = "&mco=";
    constexpr std::string_view McoPortField = "&mcoPort=";

    class MCFakeGamesService;

    /// <summary>A socket to the stand-in service: what it sends goes to the service at once, what it hears waits.</summary>
    class MCServiceLine final : public MCWebSocket
    {
    public:
        MCServiceLine(MCFakeGamesService& service, int id) : _Service(service), _Id(id) {}

        void SendText(std::string_view text) override;
        void SendBinary(std::span<const uint8_t>) override {}
        std::vector<Message> Take() override;
        State GetState() const override;
        std::string WhyClosed() const override { return "closed (1000)"; }
        size_t Unsent() const override { return 0; }
        void Close() override;
        void CloseAway() override;

    private:
        MCFakeGamesService& _Service;
        int _Id;
    };

    /// <summary>
    /// The games service's protocol for one game, in the process: hosting, joining by the code, the signals passed
    /// with each guest's tag, pings, the room kept, a guest's leaving told to its host and a host's to its guests; a
    /// host's drop keeps its place (its guests told it's away, a join answered hostaway) for a socket that comes back
    /// with its token; a guest's own close frees its place; a guest that has spoken to its host takes a game whose host
    /// is away (or left, HostLeaveHandsOver, or silent, HostSilent) over, refused (hostin) while the host's socket is in,
    /// or for HOSTS_AGAIN_MS after it said it hosts again at once (CloseAway). A host whose game was taken over, or that
    /// left, finds its place gone (expired). No relays (the links are on the loopback) and no WebSocket path.
    /// </summary>
    class MCFakeGamesService
    {
    public:
        /// <summary>What joined says of the game's being public: none, and it says nothing (an older service).</summary>
        std::optional<bool> JoinedPublic = false;
        /// <summary>The paths its sockets opened, in order (read from another thread with <see cref="PathsSeen"/>).</summary>
        std::vector<std::string> Paths;

        /// <summary>The paths its sockets opened so far, copied under its lock (the game's threads open more).</summary>
        std::vector<std::string> PathsSeen()
        {
            const std::scoped_lock lock(_Lock);
            return Paths;
        }

        /// <summary>
        /// Port-only (Redux HD): the host's leaving keeps the game for a guest to take over (/takeover, with its place's
        /// token), its guests told the host is away; off, the game ends with its host (as before the rollover).
        /// </summary>
        bool HostLeaveHandsOver = false;
        /// <summary>What a join is refused with ("crowded"...), whatever the game: none, and joins go as usual.</summary>
        std::optional<std::string> RefuseJoinsWith;
        /// <summary>The seconds a join's refusal says (removed's: how long the copy is kept out), if any.</summary>
        std::optional<uint32_t> RefusalSeconds;
        /// <summary>
        /// Port-only (Redux HD): the host's socket, still open, has answered no ping for the service's HOST_SILENT_MS (its
        /// computer gone without a word): a guest's takeover is taken, and the host's socket closed.
        /// </summary>
        std::atomic<bool> HostSilent = false;
        /// <summary>
        /// Port-only (Redux HD): the host's game has crashed: its socket's end reaches the service with no word of its
        /// own, a drop, however its game closes it here.
        /// </summary>
        std::atomic<bool> HostCrashed = false;

        /// <summary>
        /// Port-only (Redux HD): the host's socket is lost, its game going on: its place kept, its guests told it's away.
        /// </summary>
        void LoseHost()
        {
            const std::scoped_lock lock(_Lock);

            if (const MCOptionalRef<Line> host = HostLine())
            {
                LoseHost(*host);
            }
        }

        /// <summary>
        /// Port-only (Redux HD): the host's socket is lost, and another guest's game has taken its game over before it's
        /// back: its place is gone (expired).
        /// </summary>
        void GiveHostsGameAway()
        {
            const std::scoped_lock lock(_Lock);

            if (const MCOptionalRef<Line> host = HostLine())
            {
                LoseHost(*host);
                host->get().KeptPlace = false;
                host->get().Token.clear();
            }
        }

        MCWebSocketOpener Opener()
        {
            return [this](const std::string& url) -> std::unique_ptr<MCWebSocket>
            {
                const std::scoped_lock lock(_Lock);
                const int id = _NextId++;
                Line& line = _Lines[id];
                const std::string_view path = std::string_view(url).substr(ServiceUrl.size());
                Paths.emplace_back(path);
                line.Pending = std::string(path);
                return std::make_unique<MCServiceLine>(*this, id);
            };
        }

        /// <summary>Port-only (Redux HD): the takeovers refused while the host's socket was in (hostin).</summary>
        int TakeoversRefused()
        {
            const std::scoped_lock lock(_Lock);
            return _TakeoversRefused;
        }

        /// <summary>The host's room as it last said it.</summary>
        std::optional<Json> Room()
        {
            const std::scoped_lock lock(_Lock);
            return _Room;
        }

        /// <summary>Whether the host's socket dropped, its place kept for it to come back to.</summary>
        bool HostPlaceKept()
        {
            const std::scoped_lock lock(_Lock);
            return std::ranges::any_of(_Lines, [](const auto& line) { return line.second.KeptPlace; });
        }

        /// <summary>A host's place as a host that dropped left it (a game restarted into an update), to come back to.</summary>
        void KeepHostPlace()
        {
            const std::scoped_lock lock(_Lock);
            _GameOn = true;
            _Lines[_NextId++] = Line{.Open = false, .Host = true, .KeptPlace = true, .Token = std::string(GameToken)};
        }

        /// <summary>
        /// The texts of the signals the guests sent (their descriptions and candidates): what each offered of its own
        /// addresses ("typ host" in a candidate's).
        /// </summary>
        std::vector<std::string> GuestSignals()
        {
            const std::scoped_lock lock(_Lock);
            return _GuestSignals;
        }

        /// <summary>Whether a guest offered any address of its own (a host candidate) in the signals it sent.</summary>
        bool GuestOfferedOwnAddress()
        {
            constexpr std::string_view OwnAddress = "typ host";
            const std::scoped_lock lock(_Lock);
            return std::ranges::any_of(_GuestSignals,
                                       [&](const std::string& text) { return text.contains(OwnAddress); });
        }

        /// <summary>Says <paramref name="text"/> to the host's socket (the service's notices: "unlisted"...).</summary>
        void TellHost(std::string_view text)
        {
            const std::scoped_lock lock(_Lock);

            if (const MCOptionalRef<Line> host = HostLine())
            {
                Say(*host, text);
            }
        }

        /// <summary>Sockets open now.</summary>
        size_t OpenLines()
        {
            const std::scoped_lock lock(_Lock);
            return static_cast<size_t>(
                std::ranges::count_if(_Lines, [](const auto& line) { return line.second.Open; }));
        }

        void Heard(int id, std::string_view text)
        {
            const std::scoped_lock lock(_Lock);
            Land(id);
            Line& from = _Lines.at(id);

            if (!from.Open)
            {
                return;
            }

            if (text == MCServicePing)
            {
                Say(from, MCServicePong);
                return;
            }

            const Json message = Json::parse(text);

            if (from.Host && message.at("t") == "room")
            {
                _Room = message;
            }
            else if (from.Host && message.at("t") == "signal")
            {
                Json signal = message;
                const std::string guest = signal.at("guest");
                signal.erase("guest");

                for (auto& [other, line] : _Lines)
                {
                    if (line.Open && line.Guest == guest)
                    {
                        Say(line, signal.dump());
                    }
                }
            }
            else if (!from.Host && message.at("t") == "signal")
            {
                Json signal = message;
                from.Spoke = true;
                signal["guest"] = from.Guest;
                _GuestSignals.push_back(message.at("text").get<std::string>());

                if (const MCOptionalRef<Line> host = HostLine())
                {
                    Say(*host, signal.dump());
                }
            }
        }

        std::vector<MCWebSocket::Message> Take(int id)
        {
            const std::scoped_lock lock(_Lock);
            Land(id);
            return std::exchange(_Lines.at(id).Inbox, {});
        }

        MCWebSocket::State StateOf(int id)
        {
            const std::scoped_lock lock(_Lock);
            Land(id);
            return _Lines.at(id).Open ? MCWebSocket::State::Open : MCWebSocket::State::Closed;
        }

        /// <summary>
        /// A socket closed as a drop (CloseAway): a host's place kept, its guests told it's away, and for HOSTS_AGAIN_MS
        /// no guest takes its game over.
        /// </summary>
        void Dropped(int id)
        {
            const std::scoped_lock lock(_Lock);
            Land(id);
            Line& line = _Lines.at(id);

            if (!line.Open)
            {
                return;
            }

            if (line.Host)
            {
                LoseHost(line);
                _HostsAgainBy = std::chrono::steady_clock::now() + HostsAgainFor;
                return;
            }

            line.Open = false;

            if (const MCOptionalRef<Line> host = HostLine())
            {
                Say(*host, Json{{"t", "left"}, {"guest", line.Guest}}.dump());
            }
        }

        void Closed(int id)
        {
            const std::scoped_lock lock(_Lock);
            Land(id);
            Line& line = _Lines.at(id);

            if (!line.Open)
            {
                return;
            }

            if (line.Host && HostCrashed)
            {
                LoseHost(line);
                return;
            }

            line.Open = false;
            // Its own close is its leaving: its place goes, its token with it.
            line.Token.clear();
            _GameOn = _GameOn && (!line.Host || HostLeaveHandsOver);

            for (auto& [other, peer] : _Lines)
            {
                if (!peer.Open)
                {
                    continue;
                }

                if (line.Host && HostLeaveHandsOver)
                {
                    Say(peer, R"({"t":"away"})");
                }
                else if (line.Host)
                {
                    Say(peer, R"({"t":"gone"})");
                    peer.Open = false;
                }
                else if (peer.Host)
                {
                    Say(peer, Json{{"t", "left"}, {"guest", line.Guest}}.dump());
                }
            }
        }

    private:
        struct Line
        {
            bool Open = true;
            bool Host = false;
            /// <summary>A host's socket dropped: its place waits for one that comes back with its token.</summary>
            bool KeptPlace = false;
            std::string Guest;
            /// <summary>Its place's token (each its own), by which it comes back or takes over; empty: no place.</summary>
            std::string Token;
            /// <summary>A guest's: it has signalled to its host.</summary>
            bool Spoke = false;
            std::vector<MCWebSocket::Message> Inbox;
            /// <summary>The path a socket opened at, until its opening lands (<see cref="Land"/>).</summary>
            std::optional<std::string> Pending;
            /// <summary>Port-only (Redux HD): a host's MCO session (its URL's <c>mco</c>), its battle found by it.</summary>
            std::string McoSession;
            /// <summary>Port-only (Redux HD): the port MCO's launcher gave that host's game (its URL's <c>mcoPort</c>).</summary>
            std::string McoPort;
        };

        /// <summary>A socket's opening, landing as its game first uses it (under the lock).</summary>
        void Land(int id)
        {
            Line& line = _Lines.at(id);

            if (line.Pending.has_value())
            {
                const std::string path = std::move(*line.Pending);
                line.Pending.reset();
                Open(id, line, path);
            }
        }

        /// <summary>The host's socket gone with no word of its leaving (under the lock).</summary>
        void LoseHost(Line& line)
        {
            line.Open = false;
            line.KeptPlace = true;

            for (auto& [other, peer] : _Lines)
            {
                if (peer.Open)
                {
                    Say(peer, R"({"t":"away"})");
                }
            }
        }

        /// <summary>The place whose token <paramref name="path"/> brings, its socket in or away (under the lock).</summary>
        MCOptionalRef<Line> PlaceOf(std::string_view path)
        {
            const auto place = std::ranges::find_if(
                _Lines, [&](const auto& line)
                { return !line.second.Token.empty() && path.contains(std::format("token={}", line.second.Token)); });
            return place != _Lines.end() ? MCOptionalRef<Line>(place->second) : std::nullopt;
        }

        static void Say(Line& line, std::string_view text) { line.Inbox.push_back({false, std::string(text)}); }

        static Json NoRelays() { return Json{{"stun", Json::array()}, {"relays", Json::array()}}; }

        MCOptionalRef<Line> HostLine()
        {
            const auto host =
                std::ranges::find_if(_Lines, [](const auto& line) { return line.second.Open && line.second.Host; });
            return host != _Lines.end() ? MCOptionalRef<Line>(host->second) : std::nullopt;
        }

        void Open(int id, Line& line, std::string_view path)
        {
            if (path.starts_with("/host?"))
            {
                line.Host = true;
                line.Token = std::string(GameToken);
                _GameOn = true;

                // Port-only (Redux HD): an MCO session's battle, found by the session at /mco/.
                if (const size_t mco = path.find(McoSessionField); mco != std::string_view::npos)
                {
                    const std::string_view rest = path.substr(mco + McoSessionField.size());
                    line.McoSession = std::string(rest.substr(0, rest.find('&')));
                }

                if (const size_t port = path.find(McoPortField); port != std::string_view::npos)
                {
                    const std::string_view rest = path.substr(port + McoPortField.size());
                    line.McoPort = std::string(rest.substr(0, rest.find('&')));
                }

                Say(line, Json{{"t", "hosted"}, {"game", GameCode}, {"token", GameToken}, {"ice", NoRelays()}}.dump());
                return;
            }

            // Port-only (Redux HD): an MCO session's battle looked for: its game's code, or none.
            if (path.starts_with(McoPath))
            {
                const std::string_view rest = path.substr(McoPath.size());
                std::string session(rest.substr(0, rest.find('?')));
                std::ranges::transform(session, session.begin(), [](char c)
                                       { return static_cast<char>(std::tolower(static_cast<unsigned char>(c))); });
                const MCOptionalRef<Line> host = HostLine();
                Json game{{"t", "game"}, {"game", GameCode}};

                // As the service: the host's launcher port, when its /host said one.
                if (host.has_value() && !host->get().McoPort.empty())
                {
                    game["port"] = std::stoi(host->get().McoPort);
                }

                Say(line, host.has_value() && !session.empty() && host->get().McoSession == session
                              ? game.dump()
                              : std::string(R"({"t":"nogame"})"));
                line.Open = false;
                return;
            }

            // A player back in its place with its token, on this socket: the one it had, if still open, goes.
            if (path.starts_with("/game/"))
            {
                const MCOptionalRef<Line> place =
                    path.starts_with(std::format("/game/{}?", GameCode)) ? PlaceOf(path) : std::nullopt;

                if (!place.has_value())
                {
                    Say(line, R"({"t":"expired"})");
                    line.Open = false;
                    return;
                }

                Line& before = *place;
                line.Host = before.Host;
                line.Guest = before.Guest;
                line.Spoke = before.Spoke;
                line.Token = std::exchange(before.Token, {});
                before.KeptPlace = false;
                before.Open = false;

                if (line.Host)
                {
                    _HostsAgainBy.reset();
                }

                Say(line,
                    line.Host ? std::string(R"({"t":"back"})") : Json{{"t", "back"}, {"guest", line.Guest}}.dump());
                return;
            }

            // Port-only (Redux HD): a guest, by its place's token, takes the game over while its host is away or gone:
            // its new socket is the host's, the other guests told there's a new host and the host given their relays.
            if (path.starts_with(std::format("/takeover/{}?", GameCode)))
            {
                if (!_GameOn)
                {
                    Say(line, R"({"t":"nogame"})");
                    line.Open = false;
                    return;
                }

                const MCOptionalRef<Line> taker = PlaceOf(path);
                const MCOptionalRef<Line> host = HostLine();
                const bool hostsAgain =
                    !host.has_value() && _HostsAgainBy.has_value() && std::chrono::steady_clock::now() < *_HostsAgainBy;

                if ((host.has_value() && !HostSilent) || hostsAgain)
                {
                    _TakeoversRefused++;
                    Say(line, R"({"t":"hostin"})");
                    line.Open = false;
                    return;
                }

                if (!taker.has_value() || taker->get().Host || !taker->get().Spoke)
                {
                    Say(line, R"({"t":"expired"})");
                    line.Open = false;
                    return;
                }

                // The old host's place goes, a silent one's socket with it, and the taker's becomes the host's.
                for (auto& [other, old] : _Lines)
                {
                    if (old.Host)
                    {
                        old.Open = false;
                        old.KeptPlace = false;
                        old.Token.clear();
                    }
                }

                line.Token = std::exchange(taker->get().Token, {});
                taker->get().Open = false;
                line.Host = true;
                _HostsAgainBy.reset();
                Say(line, Json{{"t", "hosted"}, {"game", GameCode}, {"token", line.Token}, {"ice", NoRelays()}}.dump());

                for (auto& [other, guest] : _Lines)
                {
                    if (guest.Open && !guest.Host)
                    {
                        Say(line, Json{{"t", "guest"}, {"guest", guest.Guest}, {"ice", NoRelays()}}.dump());
                        Say(guest, R"({"t":"host"})");
                    }
                }

                return;
            }

            if (path.starts_with("/join/") && RefuseJoinsWith.has_value())
            {
                Json refusal{{"t", *RefuseJoinsWith}};

                if (RefusalSeconds.has_value())
                {
                    refusal["seconds"] = *RefusalSeconds;
                }

                Say(line, refusal.dump());
                line.Open = false;
                return;
            }

            const std::string join = std::format("/join/{}?", GameCode);
            const MCOptionalRef<Line> host = HostLine();

            if (!path.starts_with(join) || !host.has_value())
            {
                const bool away = path.starts_with(join) &&
                                  std::ranges::any_of(_Lines, [](const auto& other) { return other.second.KeptPlace; });
                Say(line, away ? R"({"t":"hostaway"})" : R"({"t":"nogame"})");
                line.Open = false;
                return;
            }

            line.Guest = std::format("g{}", id);
            line.Token = std::format("{:032x}", id);
            Say(*host, Json{{"t", "guest"}, {"guest", line.Guest}, {"ice", NoRelays()}}.dump());
            Json joined{
                {"t", "joined"}, {"game", GameCode}, {"guest", line.Guest}, {"token", line.Token}, {"ice", NoRelays()}};

            if (JoinedPublic.has_value())
            {
                joined["public"] = *JoinedPublic;
            }

            // As the service: the port MCO's launcher gave the host's game, when its /host said one.
            if (!host->get().McoPort.empty())
            {
                joined["port"] = std::stoi(host->get().McoPort);
            }

            Say(line, joined.dump());
        }

        std::mutex _Lock;
        std::map<int, Line> _Lines;
        std::optional<Json> _Room;
        std::vector<std::string> _GuestSignals;
        /// <summary>The service's HOSTS_AGAIN_MS.</summary>
        static constexpr std::chrono::seconds HostsAgainFor{10};
        /// <summary>The game is on: hosted, and neither closed by its host nor over.</summary>
        bool _GameOn = false;
        /// <summary>Until when a host that hosts again at once keeps its game from a takeover.</summary>
        std::optional<std::chrono::steady_clock::time_point> _HostsAgainBy;
        int _NextId = 1;
        int _TakeoversRefused = 0;
    };

    inline void MCServiceLine::SendText(std::string_view text)
    {
        _Service.Heard(_Id, text);
    }

    inline std::vector<MCWebSocket::Message> MCServiceLine::Take()
    {
        return _Service.Take(_Id);
    }

    inline MCWebSocket::State MCServiceLine::GetState() const
    {
        return _Service.StateOf(_Id);
    }

    inline void MCServiceLine::Close()
    {
        _Service.Closed(_Id);
    }

    inline void MCServiceLine::CloseAway()
    {
        _Service.Dropped(_Id);
    }
}
