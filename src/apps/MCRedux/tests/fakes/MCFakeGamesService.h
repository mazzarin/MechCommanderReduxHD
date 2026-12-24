#pragma once

#include "lib/MCOptionalRef.h"
#include "platform/MCServiceSignaling.h"
#include "platform/MCWebSocket.h"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <cctype>
#include <atomic>
#include <charconv>
#include <chrono>
#include <cstring>
#include <format>
#include <functional>
#include <iostream>
#include <map>
#include <mutex>
#include <ranges>
#include <set>
#include <span>

// A stand-in for the games service in the process, for one game (its protocol as tools/cloudflare/games/README.md in the
// workspace has it): hosting, joining by the code, the signals passed with each guest's tag, pings, the host's room kept,
// a guest's leaving told to its host and a host's to its guests; and it turns away what the service does (a join to a
// game full or in battle, a room that isn't one, a place given up). As over a network, a socket's opening lands only when
// its game next uses it, after what its open sockets sent meanwhile (a new socket opens round trips later). No relays
// (the links are on the loopback), a WebSocket path only when asked for, and no list (tests/fakes/MCServiceScript.h scripts the list).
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

    /// <summary>What a host's room may say, and the guests a game takes, as the service has them (its protocol.js).</summary>
    constexpr size_t MostGuests = 7;
    constexpr int64_t FewestPlayers = 2;
    constexpr int64_t MostPlayers = 6;
    constexpr size_t MostGameName = 24;
    constexpr size_t MostPlayerName = 16;
    constexpr size_t MostMission = 48;
    constexpr size_t MostCampaign = 32;
    constexpr int64_t MostCoopNumber = 99;

    /// <summary>A message's field; null when it hasn't one.</summary>
    inline Json Field(const Json& message, std::string_view name)
    {
        const auto found = message.find(name);
        return found != message.end() ? *found : Json();
    }

    /// <summary>Whether the service takes <paramref name="said"/> as a name (its cleanName): printable ASCII, at least one
    /// character and at most <paramref name="most"/> with one space between words, none about them.</summary>
    inline bool IsName(const Json& said, size_t most)
    {
        if (!said.is_string())
        {
            return false;
        }

        const auto& text = said.get_ref<const std::string&>();
        size_t length = 0;
        bool space = false;

        for (const char c : text)
        {
            if (c < ' ' || c > '~')
            {
                return false;
            }

            if (c == ' ')
            {
                space = length > 0;
                continue;
            }

            length += space ? 2 : 1;
            space = false;
        }

        return length > 0 && length <= most && text.size() <= most * 2;
    }

    /// <summary>Whether <paramref name="said"/> is a co-op room's campaign (its parseCoop).</summary>
    inline bool IsCoop(const Json& said)
    {
        const auto isNumber = [](const Json& number)
        { return number.is_number_integer() && number >= 1 && number <= MostCoopNumber; };
        return said.is_object() && IsName(Field(said, "campaign"), MostCampaign) &&
               isNumber(Field(said, "operation")) && isNumber(Field(said, "mission"));
    }

    /// <summary>Whether <paramref name="said"/> is a host's room (its parseRoom).</summary>
    inline bool IsRoom(const Json& said)
    {
        const Json most = Field(said, "max");
        const Json players = Field(said, "players");
        const Json mission = Field(said, "mission");
        return IsName(Field(said, "name"), MostGameName) && Field(said, "public").is_boolean() &&
               Field(said, "battle").is_boolean() && most.is_number_integer() && most >= FewestPlayers &&
               most <= MostPlayers && players.is_array() && !players.empty() && players.size() <= most.get<size_t>() &&
               std::ranges::all_of(players, [](const Json& player) { return IsName(player, MostPlayerName); }) &&
               (mission == Json("") || IsName(mission, MostMission));
    }

    class MCFakeGamesService;

    /// <summary>A socket to the stand-in service: what it sends goes to the service at once, what it hears waits.</summary>
    class MCServiceLine final : public MCWebSocket
    {
    public:
        MCServiceLine(MCFakeGamesService& service, int id) : _Service(service), _Id(id) {}

        void SendText(std::string_view text) override;
        void SendBinary(std::span<const uint8_t> bytes) override;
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
    /// with its token, and a guest's its own; a guest's own close frees its place; a guest that has spoken takes a game
    /// whose host is away (or left, or silent, HostSilent) over, refused (hostin) while the host's
    /// socket is in, or for HOSTS_AGAIN_MS after it said it hosts again at once (CloseAway). A host whose game was taken
    /// over, or that left, finds its place gone (expired). A new host that asks again is told again, and each of its guests
    /// is told of it at each return of either, until it has answered them. A join is refused while the room is in battle or
    /// full, and a host whose room isn't one is closed, its game over. The host's removal of a guest with a place, its
    /// socket in or away, frees it and keeps the guest's copy out of the game (removed); one of a guest that has left keeps
    /// nobody out. No relays (the links are on the loopback), and a link's bytes carried (the WebSocket path) only while
    /// CarriesLinks says so.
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
        /// Port-only (Redux HD): the host's leaving, a guest in, keeps the game for one to take over (/takeover, with its
        /// place's token), its guests told the host is away. Off, for a test of a game that's over: it ends with its host at
        /// once, as the service ends one nobody has taken over in half a minute (this stand-in has no such clock).
        /// </summary>
        bool HostLeaveHandsOver = true;
        /// <summary>What a join is refused with ("crowded"...), whatever the game: none, and joins go as usual.</summary>
        std::optional<std::string> RefuseJoinsWith;
        /// <summary>
        /// Whether the service carries the bytes of a link that found no path (its WebSocket path): the one way to a game
        /// whose links take relays alone, as the stand-in has none.
        /// </summary>
        std::atomic<bool> CarriesLinks = false;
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
        /// <summary>Port-only (Redux HD): the service can't be reached: every socket is closed, a new one as it opens.</summary>
        std::atomic<bool> OutOfReach = false;
        /// <summary>
        /// Port-only (Redux HD): the next guest given the game never hears so: its question's socket is lost with the
        /// answer (LoseHost), and this is off again.
        /// </summary>
        std::atomic<bool> LosesHosted = false;
        /// <summary>
        /// Port-only (Redux HD): a guest that asks for the game gets no answer yet: its question's socket opens and waits,
        /// answered once this is off again.
        /// </summary>
        std::atomic<bool> HoldsTakeovers = false;
        /// <summary>
        /// Port-only (Redux HD): called as the host's REMOVE of a guest reaches the service (its "remove"), under the
        /// service's lock: it may only read the game.
        /// </summary>
        std::function<void()> HostRemoves;
        /// <summary>
        /// Port-only (Redux HD): called as a guest's own close, its leaving, reaches the service, on the thread that closes
        /// it, under the service's lock: it may only read the game.
        /// </summary>
        std::function<void()> GuestLeaves;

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
        /// Port-only (Redux HD): the host's socket is lost, or was, and another guest's game has taken its game over before
        /// it's back: its place is gone (expired).
        /// </summary>
        void GiveHostsGameAway()
        {
            const std::scoped_lock lock(_Lock);

            if (const MCOptionalRef<Line> host = HostLine())
            {
                LoseHost(*host);
            }

            for (Line& line : std::views::values(_Lines))
            {
                if (line.Host)
                {
                    line.KeptPlace = false;
                    line.Token.clear();
                }
            }
        }

        /// <summary>Port-only (Redux HD): whether the host's socket is in.</summary>
        bool HostIn()
        {
            const std::scoped_lock lock(_Lock);
            return HostLine().has_value();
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

        /// <summary>Port-only (Redux HD): the guests with a place, their sockets in or away, as the service names them.</summary>
        std::vector<std::string> Guests()
        {
            const std::scoped_lock lock(_Lock);
            std::vector<std::string> guests;

            for (const auto& [id, line] : _Lines)
            {
                if (HoldsGuestsPlace(line))
                {
                    guests.push_back(line.Guest);
                }
            }

            return guests;
        }

        /// <summary>Port-only (Redux HD): whether the host has said anything to a guest since it took the game over.</summary>
        bool NewHostAnswered()
        {
            const std::scoped_lock lock(_Lock);
            return std::ranges::any_of(_Lines, [](const auto& line)
                                       { return HoldsHostsPlace(line.second) && line.second.AnsweredAGuest; });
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

        /// <summary>Port-only (Redux HD): says <paramref name="text"/> to each guest's socket in.</summary>
        void TellGuests(std::string_view text)
        {
            const std::scoped_lock lock(_Lock);

            for (Line& line : std::views::values(_Lines))
            {
                if (line.Open && !line.Guest.empty())
                {
                    Say(line, text);
                }
            }
        }

        /// <summary>Sockets open now.</summary>
        size_t OpenLines()
        {
            const std::scoped_lock lock(_Lock);
            return static_cast<size_t>(
                std::ranges::count_if(_Lines, [](const auto& line) { return line.second.Open; }));
        }

        /// <summary>
        /// A link's bytes from socket <paramref name="id"/>, while <see cref="CarriesLinks"/>: a guest's
        /// ([link][bytes]) to the host with its number before them, the host's ([guest][link][bytes]) to that guest
        /// without it.
        /// </summary>
        void Carry(int id, std::span<const uint8_t> bytes)
        {
            const std::scoped_lock lock(_Lock);
            const Line& from = _Lines.at(id);
            constexpr size_t NumberBytes = sizeof(uint32_t);

            if (!CarriesLinks || !from.Open)
            {
                return;
            }

            const std::string said(bytes.begin(), bytes.end());

            if (!from.Host && !from.Guest.empty())
            {
                // A guest's number is its tag's after the letter, the same once it has come back on another socket.
                uint32_t number = 0;
                std::from_chars(from.Guest.data() + 1, from.Guest.data() + from.Guest.size(), number);
                std::string numbered(NumberBytes, '\0');
                std::memcpy(numbered.data(), &number, NumberBytes);

                if (const MCOptionalRef<Line> host = HostLine(); host.has_value())
                {
                    host->get().Inbox.push_back({true, numbered + said});
                }

                return;
            }

            if (!from.Host || said.size() <= NumberBytes)
            {
                return;
            }

            uint32_t number = 0;
            std::memcpy(&number, said.data(), NumberBytes);

            const std::string tag = std::format("g{}", number);
            const auto guest = std::ranges::find_if(_Lines, [&](const auto& line)
                                                    { return line.second.Open && line.second.Guest == tag; });

            if (guest != _Lines.end())
            {
                guest->second.Inbox.push_back({true, said.substr(NumberBytes)});
            }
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
                KeepRoom(from, message);
            }
            else if (from.Host && message.at("t") == "remove")
            {
                if (HostRemoves)
                {
                    HostRemoves();
                }

                KeepOut(from, message.at("guest").get<std::string>());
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
                        line.Answered = true;
                        from.AnsweredAGuest = true;
                        Say(line, signal.dump());
                    }
                }
            }
            else if (!from.Host && message.at("t") == "signal")
            {
                Json signal = message;
                signal["guest"] = from.Guest;
                from.Spoke = true;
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

            // (With no guest in there's nobody to take it over.)
            if (line.Host && (!HostLeaveHandsOver || GuestsIn() == 0))
            {
                EndGame(line);
                return;
            }

            if (!line.Host && GuestLeaves)
            {
                GuestLeaves();
            }

            line.Open = false;
            // Its own close is its leaving: its place goes, its token with it.
            line.Token.clear();

            for (auto& [other, peer] : _Lines)
            {
                if (!peer.Open)
                {
                    continue;
                }

                if (line.Host)
                {
                    TellAway(peer);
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
            /// <summary>Port-only (Redux HD): a guest's copy of the game (its URL's <c>copy</c>): what's kept out.</summary>
            std::string Copy;
            /// <summary>Its place's token (a guest's own; a host's the game's, or its own after a takeover): what a socket
            /// that comes back, or takes the game over, is found by. None once its player left.</summary>
            std::string Token;
            /// <summary>Whether a guest has said anything to its host: only one that has takes the game over.</summary>
            bool Spoke = false;
            /// <summary>
            /// Port-only (Redux HD): whether the host has said anything to a guest, false from when another took the game
            /// over until that one has (the service's unanswered, turned round); none before either.
            /// </summary>
            std::optional<bool> Answered;
            /// <summary>
            /// Port-only (Redux HD): whether this host has said anything to a guest, which may have gone since (the service's
            /// answered, on the host's own place).
            /// </summary>
            bool AnsweredAGuest = false;
            /// <summary>Port-only (Redux HD): the last a guest's socket heard of its host is that it's away.</summary>
            bool HostAway = false;
            /// <summary>Port-only (Redux HD): when a host took the game over; none for the one that hosted it first.</summary>
            std::optional<std::chrono::steady_clock::time_point> TookOverAt;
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

            if (OutOfReach)
            {
                line.Open = false;
                // Closed for good: the service, back in reach, never hears of it.
                line.Pending.reset();
                return;
            }

            if (line.Pending.has_value() && !(HoldsTakeovers && line.Pending->starts_with("/takeover/")))
            {
                const std::string path = std::move(*line.Pending);
                line.Pending.reset();
                Open(id, line, path);
            }
        }

        static bool HoldsGuestsPlace(const Line& line) { return !line.Guest.empty() && !line.Token.empty(); }

        /// <summary>Whether it's the game's host's, its socket in or away: not one's whose game was taken over.</summary>
        static bool HoldsHostsPlace(const Line& line) { return line.Host && !line.Token.empty(); }

        /// <summary>What a copy the host removed is told: at once, and at its joins.</summary>
        static std::string RemovedWord()
        {
            return Json{{"t", "removed"}, {"seconds", std::chrono::seconds(MCServiceRemovedFor).count()}}.dump();
        }

        /// <summary>
        /// The host's removal of <paramref name="guest"/>, as the service takes it (its remove): with a place, its copy is
        /// kept out and each of that copy's places freed. Answered either way (under the lock).
        /// </summary>
        void KeepOut(Line& host, const std::string& guest)
        {
            const auto named = std::ranges::find_if(
                _Lines, [&](const auto& line) { return line.second.Guest == guest && HoldsGuestsPlace(line.second); });

            if (named != _Lines.end())
            {
                const std::string copy = named->second.Copy;
                _KeptOut.insert(copy);

                for (auto& [id, line] : _Lines)
                {
                    if (HoldsGuestsPlace(line) && line.Copy == copy)
                    {
                        Say(line, RemovedWord());
                        line.Open = false;
                        line.Token.clear();
                        Say(host, Json{{"t", "left"}, {"guest", line.Guest}}.dump());
                    }
                }
            }

            Say(host, Json{{"t", "guestout"}, {"guest", guest}}.dump());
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
                    TellAway(peer);
                }
            }
        }

        static void TellAway(Line& guest)
        {
            Say(guest, R"({"t":"away"})");
            guest.HostAway = true;
        }

        static void TellNewHost(Line& guest)
        {
            Say(guest, R"({"t":"host"})");
            guest.HostAway = false;
        }

        /// <summary>Whether <paramref name="line"/> is a guest's place that the game's new host hasn't answered yet.</summary>
        static bool WaitsForAnswer(const Line& line)
        {
            return HoldsGuestsPlace(line) && line.Answered == std::optional(false);
        }

        /// <summary>
        /// The new host <paramref name="host"/>, as it takes the game over or is back, given the relays of each guest it
        /// hasn't answered, and each of those in told of it: what the two said before is lost, so one that doesn't know its
        /// host away hears that first (under the lock).
        /// </summary>
        void TellOfNewHost(Line& host)
        {
            for (Line& guest : std::views::values(_Lines))
            {
                if (!WaitsForAnswer(guest))
                {
                    continue;
                }

                if (guest.Open && !guest.HostAway)
                {
                    TellAway(guest);
                }

                Say(host, Json{{"t", "guest"}, {"guest", guest.Guest}, {"ice", NoRelays()}}.dump());

                if (guest.Open)
                {
                    TellNewHost(guest);
                }
            }
        }

        /// <summary>Whether <paramref name="host"/> took the game over, and still keeps its guests' slots (keepsSlots).</summary>
        static bool KeepsSlots(const Line& host)
        {
            return host.TookOverAt.has_value() && std::chrono::steady_clock::now() - *host.TookOverAt < SlotsKeptFor;
        }

        /// <summary>The place whose token <paramref name="path"/> brings, its socket in or away (under the lock).</summary>
        MCOptionalRef<Line> PlaceOf(std::string_view path)
        {
            const auto place =
                std::ranges::find_if(_Lines, [&](const auto& line) { return HasTokenOf(path, line.second); });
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

        /// <summary>The game over with its host's socket (its leaving, or a message no game sends): its guests told.</summary>
        void EndGame(Line& host)
        {
            _GameOn = false;
            host.Open = false;
            // Nothing comes back to a game that's over.
            host.Token.clear();

            for (auto& [other, peer] : _Lines)
            {
                if (peer.Open)
                {
                    Say(peer, R"({"t":"gone"})");
                    peer.Open = false;
                }

                peer.Token.clear();
            }
        }

        /// <summary>The host's room, kept as it said it; one the service wouldn't take ends its game, saying so.</summary>
        void KeepRoom(Line& host, const Json& said)
        {
            if (!IsRoom(said))
            {
                std::cout << "  (the service closes a host whose room isn't one: " << said.dump() << ")\n";
                EndGame(host);
                return;
            }

            _Room = said;

            // A campaign that isn't one is dropped, the room kept.
            if (const Json coop = Field(said, "coop"); !coop.is_null() && !IsCoop(coop))
            {
                std::cout << "  (the service drops a room's campaign that isn't one: " << coop.dump() << ")\n";
                _Room->erase("coop");
            }
        }

        /// <summary>
        /// A dropped player back in its place, its socket's or a new one's: the host with its token, or a guest with its
        /// own. A place given up, or a token that was never one, has expired.
        /// </summary>
        void ComeBack(Line& line, std::string_view path)
        {
            const MCOptionalRef<Line> place =
                path.starts_with(std::format("/game/{}?", GameCode)) ? PlaceOf(path) : std::nullopt;

            if (!place.has_value())
            {
                Refuse(line, "expired");
                return;
            }

            Line& old = *place;

            // Its place waited, but others took the room at the service.
            if (!old.Host && !old.Open && GuestsIn() >= MostGuests)
            {
                Refuse(line, "full");
                return;
            }

            line.Host = old.Host;
            line.Guest = old.Guest;
            line.Copy = old.Copy;
            line.Token = std::exchange(old.Token, {});
            line.Spoke = old.Spoke;
            line.Answered = old.Answered;
            line.AnsweredAGuest = old.AnsweredAGuest;
            line.TookOverAt = old.TookOverAt;
            line.McoSession = old.McoSession;
            line.McoPort = old.McoPort;
            old.KeptPlace = false;
            old.Open = false;
            Json back{{"t", "back"}};

            if (line.Host)
            {
                _HostsAgainBy.reset();
            }
            else
            {
                back["guest"] = line.Guest;
            }

            Say(line, back.dump());

            if (line.Host && KeepsSlots(line))
            {
                TellOfNewHost(line);
            }
            else if (WaitsForAnswer(line))
            {
                const auto host =
                    std::ranges::find_if(_Lines, [](const auto& other) { return HoldsHostsPlace(other.second); });

                if (host != _Lines.end() && KeepsSlots(host->second))
                {
                    host->second.Open ? TellNewHost(line) : TellAway(line);
                }
            }
        }

        /// <summary>
        /// What <paramref name="path"/> says as <paramref name="name"/> (its "=" with it), the first of its fields so named,
        /// whole, as the service reads it; none when it doesn't.
        /// </summary>
        static std::optional<std::string_view> SaidIn(std::string_view path, std::string_view name)
        {
            const size_t query = path.find('?');

            for (const auto part :
                 std::views::split(query != std::string_view::npos ? path.substr(query + 1) : std::string_view(), '&'))
            {
                if (const std::string_view field(part); field.starts_with(name))
                {
                    return field.substr(name.size());
                }
            }

            return std::nullopt;
        }

        /// <summary>Whether <paramref name="path"/>'s token is <paramref name="line"/>'s place's.</summary>
        static bool HasTokenOf(std::string_view path, const Line& line)
        {
            return !line.Token.empty() && SaidIn(path, "token=") == line.Token;
        }

        /// <summary>A socket turned away with <paramref name="type"/>, closed.</summary>
        static void Refuse(Line& line, std::string_view type)
        {
            Say(line, Json{{"t", type}}.dump());
            line.Open = false;
        }

        /// <summary>The guests' sockets now in.</summary>
        size_t GuestsIn() const
        {
            return static_cast<size_t>(std::ranges::count_if(
                _Lines, [](const auto& line) { return line.second.Open && !line.second.Guest.empty(); }));
        }

        /// <summary>What a join is refused with as the game stands ("nogame", "hostaway", "battle", "full"), if anything.</summary>
        std::optional<std::string_view> JoinRefusal(bool thisGame)
        {
            // (Away, or left with its game waiting for a guest to take it over.)
            if (!thisGame || !HostLine().has_value())
            {
                return thisGame && _GameOn ? "hostaway" : "nogame";
            }

            if (_Room.has_value() && _Room->at("battle").get<bool>())
            {
                return "battle";
            }

            const bool roomFull = _Room.has_value() && _Room->at("players").size() >= _Room->at("max").get<size_t>();
            return roomFull || GuestsIn() >= MostGuests ? std::optional<std::string_view>("full") : std::nullopt;
        }

        void Open(int id, Line& line, std::string_view path)
        {
            if (path.starts_with("/host?"))
            {
                line.Host = true;
                line.Token = std::string(GameToken);
                _GameOn = true;
                // (The game before's room isn't this one's, nor who was kept out of it.)
                _Room.reset();
                _KeptOut.clear();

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

            if (path.starts_with("/game/"))
            {
                ComeBack(line, path);
                return;
            }

            // Port-only (Redux HD): a guest that has spoken, by its place's token, takes the game over while its host is
            // away or gone: its new socket is the host's, the other guests told there's a new host and the host given
            // their relays.
            if (path.starts_with(std::format("/takeover/{}?", GameCode)))
            {
                if (!_GameOn)
                {
                    Refuse(line, "nogame");
                    return;
                }

                const MCOptionalRef<Line> taker = PlaceOf(path);
                const MCOptionalRef<Line> host = HostLine();
                const bool hostsAgain =
                    !host.has_value() && _HostsAgainBy.has_value() && std::chrono::steady_clock::now() < *_HostsAgainBy;
                // The one that took it over asks again: its hosted was lost. One that has answered a guest had it.
                const bool again =
                    taker.has_value() && taker->get().TookOverAt.has_value() && !taker->get().AnsweredAGuest;

                if (!again && ((host.has_value() && !HostSilent) || hostsAgain))
                {
                    _TakeoversRefused++;
                    Refuse(line, "hostin");
                    return;
                }

                if (!again && (!taker.has_value() || taker->get().Host || !taker->get().Spoke))
                {
                    Refuse(line, "expired");
                    return;
                }

                line.Token = std::exchange(taker->get().Token, {});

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

                taker->get().Open = false;
                line.Host = true;
                line.TookOverAt = std::chrono::steady_clock::now();
                _HostsAgainBy.reset();
                // (The old host's: the new one is in.)
                HostSilent = false;
                HostCrashed = false;
                Say(line, Json{{"t", "hosted"}, {"game", GameCode}, {"token", line.Token}, {"ice", NoRelays()}}.dump());

                for (Line& guest : std::views::values(_Lines))
                {
                    if (HoldsGuestsPlace(guest))
                    {
                        guest.Answered = false;
                    }
                }

                TellOfNewHost(line);

                if (LosesHosted.exchange(false))
                {
                    line.Inbox.clear();
                    LoseHost(line);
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

            const std::string copy(SaidIn(path, "copy=").value_or(std::string_view()));

            if (_GameOn && _KeptOut.contains(copy))
            {
                Say(line, RemovedWord());
                line.Open = false;
                return;
            }

            if (const std::optional<std::string_view> refusal =
                    JoinRefusal(path.starts_with(std::format("/join/{}?", GameCode)));
                refusal.has_value())
            {
                Refuse(line, *refusal);
                return;
            }

            const MCOptionalRef<Line> host = HostLine();
            line.Guest = std::format("g{}", id);
            line.Copy = copy;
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
        /// <summary>Port-only (Redux HD): the copies the game's host removed.</summary>
        std::set<std::string, std::less<>> _KeptOut;
        /// <summary>The service's HOSTS_AGAIN_MS.</summary>
        static constexpr std::chrono::seconds HostsAgainFor{10};
        /// <summary>The service's SLOT_KEPT_MS (MCSessionManager::InternetReturnWait).</summary>
        static constexpr std::chrono::seconds SlotsKeptFor{45};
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

    inline void MCServiceLine::SendBinary(std::span<const uint8_t> bytes)
    {
        _Service.Carry(_Id, bytes);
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
