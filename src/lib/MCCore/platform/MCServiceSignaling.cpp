#include "stdafx.h"
#include "platform/MCServiceSignaling.h"

#include "platform/MCDirectPlay.h"
#include "platform/MCInput.h"
#include "platform/MCUtf8Path.h"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <array>
#include <cctype>
#include <charconv>
#include <format>
#include <limits>
#include <thread>

namespace
{
    using Json = nlohmann::json;

    constexpr int ProtocolVersion = MCServiceProtocol;
    /// <summary>A game's code: four characters with no lookalikes (no 0 and O, 1 and I), as the service makes them.</summary>
    constexpr std::string_view CodeAlphabet = "23456789ABCDEFGHJKLMNPQRSTUVWXYZ";
    constexpr size_t CodeLength = 4;
    /// <summary>A place's token: 128 random bits as hex.</summary>
    constexpr size_t TokenLength = 32;
    /// <summary>A guest as the service names it: "g" and its number.</summary>
    constexpr char GuestPrefix = 'g';
    constexpr size_t Uint32Bytes = 4;
    /// <summary>A signal's parts, as the service passes them (and a short field's, a kind's).</summary>
    constexpr size_t MaxSignalText = MCIceLink::Signal::MostText;
    constexpr size_t MaxSignalKind = MCIceLink::Signal::MostKind;
    constexpr size_t MaxMid = MCIceLink::Signal::MostMid;
    /// <summary>A room's texts the service would refuse empty: what stands in for them.</summary>
    constexpr std::string_view GameNameFallback = "GAME";
    constexpr std::string_view PlayerNameFallback = "PLAYER";
    /// <summary>Printable ASCII, and Windows-1252's letters from À on as their plain ones (× x, ÷ nothing).</summary>
    constexpr char FirstPrintable = 0x20;
    constexpr char LastPrintable = 0x7e;
    constexpr uint8_t FirstLatinLetter = 0xc0;
    constexpr std::array<std::string_view, 64> LatinLetters{
        "A", "A", "A", "A", "A", "A", "AE", "C", "E", "E", "E", "E", "I", "I", "I",  "I",
        "D", "N", "O", "O", "O", "O", "O",  "x", "O", "U", "U", "U", "U", "Y", "TH", "ss",
        "a", "a", "a", "a", "a", "a", "ae", "c", "e", "e", "e", "e", "i", "i", "i",  "i",
        "d", "n", "o", "o", "o", "o", "o",  "",  "o", "u", "u", "u", "u", "y", "th", "y"};
    /// <summary>Windows-1252's other letters (0x80 to 0xBF) with plain ones, and its no-break space.</summary>
    constexpr std::array<std::pair<uint8_t, std::string_view>, 8> OtherLetters{{
        {0x8a, "S"},
        {0x8c, "OE"},
        {0x8e, "Z"},
        {0x9a, "s"},
        {0x9c, "oe"},
        {0x9e, "z"},
        {0x9f, "Y"},
        {0xa0, " "},
    }};

    /// <summary>
    /// The plain ASCII for Windows-1252's <paramref name="letter"/>: itself, its letter's, or nothing (as for -1: a
    /// character Windows-1252 has none of).
    /// </summary>
    std::string PlainOf(int letter)
    {
        if (letter >= FirstPrintable && letter <= LastPrintable)
        {
            return std::string(1, static_cast<char>(letter));
        }

        if (letter < 0)
        {
            return {};
        }

        const auto code = static_cast<uint8_t>(letter);

        if (code >= FirstLatinLetter)
        {
            return std::string(LatinLetters[code - FirstLatinLetter]);
        }

        const auto other = std::ranges::find(OtherLetters, code, &std::pair<uint8_t, std::string_view>::first);
        return std::string(other != OtherLetters.end() ? other->second : std::string_view());
    }

    /// <summary>The service's STUN and relays: a handful of each, their names and credentials short.</summary>
    constexpr size_t MaxIceServers = 8;
    constexpr size_t MaxIceText = 512;
    constexpr uint16_t LowestPort = 1;
    /// <summary>The guests whose relays are kept: far past a room's, over a long evening of guests coming and going.</summary>
    constexpr size_t MaxGuestSettings = 64;
    /// <summary>STUN before the service answers (and the service's own), as host:port.</summary>
    constexpr std::string_view DefaultStun = "stun.cloudflare.com:3478";
    /// <summary>The service's answer to its keep-alive (MCServicePingIfDue).</summary>
    constexpr std::string_view PongText = MCServicePong;
    constexpr std::string_view HostPath = "/host";
    constexpr std::string_view JoinPath = "/join/";
    constexpr std::string_view BackPath = "/game/";
    /// <summary>Port-only (Redux HD): a guest's socket taking its game over as its host (with its place's token).</summary>
    constexpr std::string_view TakeoverPath = "/takeover/";
    /// <summary>Port-only (Redux HD): an MCO session's battle found by the session (SPEC-mco-hosting.md).</summary>
    constexpr std::string_view McoPath = "/mco/";
    /// <summary>Port-only (Redux HD): a host's MCO session, as its socket's URL says it.</summary>
    constexpr std::string_view McoSessionParam = "mco";
    /// <summary>
    /// The port MCO's launcher gave the battle's host game: /host's parameter, and /mco/'s and /join/'s answers' field.
    /// </summary>
    constexpr std::string_view McoPortParam = "mcoPort";
    constexpr std::string_view McoPortField = "port";
    /// <summary>Port-only (Redux HD): the service's answer to an MCO session's lookup, the game's code with it.</summary>
    constexpr std::string_view McoGameType = "game";
    /// <summary>Port-only (Redux HD): how often a lookup's socket is read while it waits.</summary>
    constexpr std::chrono::milliseconds McoLookupEvery{20};
    /// <summary>Port-only (Redux HD): the service's answer to a takeover while the game's host's socket is in.</summary>
    constexpr std::string_view HostInType = "hostin";
    /// <summary>
    /// Port-only (Redux HD): the host's REMOVE (its type), and the service's answer naming the guest once it keeps the
    /// guest's copy out (or the guest had no place).
    /// </summary>
    constexpr std::string_view RemoveType = "remove";
    constexpr std::string_view GuestOutType = "guestout";

    /// <summary>What the service's refusals and endings are called in its messages.</summary>
    constexpr std::array<std::pair<std::string_view, MCServiceRefusal>, 12> Refusals{{
        {"nogame", MCServiceRefusal::NoGame},
        {"hostaway", MCServiceRefusal::HostAway},
        {"battle", MCServiceRefusal::InBattle},
        {"full", MCServiceRefusal::Full},
        {"expired", MCServiceRefusal::PlaceGone},
        {"gone", MCServiceRefusal::GameOver},
        {"banned", MCServiceRefusal::Banned},
        {"slow", MCServiceRefusal::TooManyTries},
        {"update", MCServiceRefusal::Update},
        {"refused", MCServiceRefusal::Refused},
        {"crowded", MCServiceRefusal::Crowded},
        {"removed", MCServiceRefusal::Removed},
    }};
    /// <summary>The service's notices to a host: its room's name isn't listed, its public room isn't listed at all.</summary>
    constexpr std::string_view NameNotice = "name";
    constexpr std::string_view UnlistedNotice = "unlisted";
    /// <summary>A guest's: the game's guests are at the cap (to a join, a refusal; to a socket coming back, a wait).</summary>
    constexpr std::string_view FullType = "full";
    /// <summary>The service's rate limit (shared by a network's players): a socket coming back tries again later.</summary>
    constexpr std::string_view SlowType = "slow";

    /// <summary>MCServiceTurnedAway's: why, how often it was said, and the lock over both (sockets are read on more than one thread).</summary>
    struct MCTurnedAwayHeard
    {
        std::mutex Lock;
        std::optional<MCServiceRefusal> Why;
        uint64_t Times = 0;
    };

    MCTurnedAwayHeard& TurnedAwayHeard()
    {
        static MCTurnedAwayHeard heard;
        return heard;
    }

    bool IsCode(std::string_view text)
    {
        return text.size() == CodeLength && std::ranges::all_of(text, [](char c) { return CodeAlphabet.contains(c); });
    }

    bool IsToken(std::string_view text)
    {
        return text.size() == TokenLength &&
               std::ranges::all_of(text, [](char c) { return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'); });
    }

    /// <summary>A guest's number from its name ("g3": 3), or none.</summary>
    std::optional<uint32_t> GuestNumber(std::string_view guest)
    {
        if (guest.size() < 2 || guest.front() != GuestPrefix || guest[1] == '0')
        {
            return std::nullopt;
        }

        uint32_t number = 0;
        const char* end = guest.data() + guest.size();
        const auto [at, error] = std::from_chars(guest.data() + 1, end, number);
        return error == std::errc() && at == end ? std::optional(number) : std::nullopt;
    }

    /// <summary>A URL's query value: unreserved characters as they are, every other byte %XX.</summary>
    std::string Percent(std::string_view text)
    {
        std::string out;

        for (const char c : text)
        {
            const auto byte = static_cast<unsigned char>(c);

            if (std::isalnum(byte) != 0 || c == '-' || c == '.' || c == '_' || c == '~')
            {
                out += c;
            }
            else
            {
                out += std::format("%{:02X}", byte);
            }
        }

        return out;
    }

    void PutU32(std::vector<uint8_t>& out, uint32_t value)
    {
        for (int shift = 0; shift < 32; shift += 8)
        {
            out.push_back(static_cast<uint8_t>(value >> shift));
        }
    }

    uint32_t U32(std::string_view bytes, size_t at)
    {
        uint32_t value = 0;

        for (size_t i = 0; i < Uint32Bytes; i++)
        {
            value |= static_cast<uint32_t>(static_cast<uint8_t>(bytes[at + i])) << (8 * i);
        }

        return value;
    }

    /// <summary>A short string field, or none when it's missing, not a string or longer than <paramref name="most"/>.</summary>
    std::optional<std::string> TextField(const Json& message, const char* name, size_t most)
    {
        const auto found = message.find(name);

        if (found == message.end() || !found->is_string() || found->get_ref<const std::string&>().size() > most)
        {
            return std::nullopt;
        }

        return found->get<std::string>();
    }

    std::optional<uint32_t> Uint32Field(const Json& message, const char* name)
    {
        const auto found = message.find(name);

        if (found == message.end() || !found->is_number_unsigned() ||
            found->get<uint64_t>() > std::numeric_limits<uint32_t>::max())
        {
            return std::nullopt;
        }

        return static_cast<uint32_t>(found->get<uint64_t>());
    }

    /// <summary>
    /// The port MCO's launcher gave the host's game, as the service says it of <paramref name="game"/> (its name in the
    /// log): 0, the game's own, when it says none, or one that's none.
    /// </summary>
    uint16_t LauncherPortIn(const Json& message, std::string_view game)
    {
        const auto port = message.find(McoPortField);

        if (port == message.end())
        {
            return 0;
        }

        if (!port->is_number_unsigned() || port->get<uint64_t>() == 0 ||
            port->get<uint64_t>() > std::numeric_limits<uint16_t>::max())
        {
            SDL_Log("MCServiceSignaling: %.*s named a port that isn't one; the game's own",
                    static_cast<int>(game.size()), game.data());
            return 0;
        }

        return static_cast<uint16_t>(port->get<uint64_t>());
    }

    /// <summary>A link's signal in a message from the service, or none when it isn't one.</summary>
    std::optional<MCIceLink::Signal> SignalIn(const Json& message)
    {
        std::optional<std::string> kind = TextField(message, "kind", MaxSignalKind);
        std::optional<std::string> text = TextField(message, "text", MaxSignalText);
        std::optional<std::string> mid = TextField(message, "mid", MaxMid);

        if (!kind || !text || !mid)
        {
            return std::nullopt;
        }

        return MCIceLink::Signal{.Kind = std::move(*kind), .Text = std::move(*text), .Mid = std::move(*mid)};
    }

    /// <summary>The service's STUN servers and relays (a message's "ice"), or none when they don't parse.</summary>
    std::optional<MCIceLink::Settings> IceIn(const Json& message)
    {
        const auto ice = message.find("ice");

        if (ice == message.end() || !ice->is_object())
        {
            return std::nullopt;
        }

        const auto stun = ice->find("stun");
        const auto relays = ice->find("relays");

        if (stun == ice->end() || !stun->is_array() || stun->size() > MaxIceServers || relays == ice->end() ||
            !relays->is_array() || relays->size() > MaxIceServers)
        {
            return std::nullopt;
        }

        MCIceLink::Settings settings;

        for (const Json& server : *stun)
        {
            if (!server.is_string() || server.get_ref<const std::string&>().size() > MaxIceText)
            {
                return std::nullopt;
            }

            settings.Stun.push_back(server.get<std::string>());
        }

        for (const Json& relay : *relays)
        {
            if (!relay.is_object())
            {
                return std::nullopt;
            }

            std::optional<std::string> host = TextField(relay, "host", MaxIceText);
            std::optional<std::string> user = TextField(relay, "user", MaxIceText);
            std::optional<std::string> password = TextField(relay, "password", MaxIceText);
            const std::optional<uint32_t> port = Uint32Field(relay, "port");

            if (!host || !user || !password || !port || *port < LowestPort || *port > UINT16_MAX)
            {
                return std::nullopt;
            }

            settings.Relays.push_back({.Host = std::move(*host),
                                       .Port = static_cast<uint16_t>(*port),
                                       .User = std::move(*user),
                                       .Password = std::move(*password)});
        }

        return settings;
    }

    /// <summary>A JSON message as text (a description's text is ASCII; anything else is replaced, never thrown on).</summary>
    std::string Dumped(const Json& message)
    {
        return message.dump(-1, ' ', false, Json::error_handler_t::replace);
    }

    Json SignalOut(uint32_t link, const MCIceLink::Signal& signal)
    {
        return {{"t", "signal"}, {"link", link}, {"kind", signal.Kind}, {"text", signal.Text}, {"mid", signal.Mid}};
    }

    /// <summary>A socket that never opened: to a name that isn't a game's code, or one the system couldn't open.</summary>
    class MCClosedWebSocket final : public MCWebSocket
    {
    public:
        explicit MCClosedWebSocket(std::string why) : _Why(std::move(why)) {}

        void SendText(std::string_view) override {}
        void SendBinary(std::span<const uint8_t>) override {}
        std::vector<Message> Take() override { return {}; }
        State GetState() const override { return State::Closed; }
        std::string WhyClosed() const override { return _Why; }
        size_t Unsent() const override { return 0; }
        void Close() override {}
        void CloseAway() override {}

    private:
        std::string _Why;
    };

    /// <summary>A game's socket a code can't reach: closed at once, and refused as no game.</summary>
    constexpr std::string_view NotACode = "not a game's code";

    /// <summary>
    /// A socket to <paramref name="service"/>'s <paramref name="path"/> as <paramref name="identity"/>, with a place's
    /// <paramref name="token"/> and (Port-only, Redux HD) a host's MCO session when given; one closed at once when the
    /// system can't open it.
    /// </summary>
    std::unique_ptr<MCWebSocket> OpenedAt(std::string_view service, const MCWebSocketOpener& open,
                                          const MCServiceIdentity& identity, std::string_view path,
                                          std::string_view token, std::string_view mcoSession, uint16_t mcoPort = 0)
    {
        std::string url = std::format("{}{}?proto={}&copy={}&v={}", service, path, ProtocolVersion,
                                      Percent(identity.Copy), Percent(identity.Version));

        if (!token.empty())
        {
            url += std::format("&token={}", Percent(token));
        }

        if (!mcoSession.empty())
        {
            url += std::format("&{}={}", McoSessionParam, Percent(mcoSession));

            if (mcoPort != 0)
            {
                url += std::format("&{}={}", McoPortParam, mcoPort);
            }
        }

        std::unique_ptr<MCWebSocket> ws = open ? open(url) : nullptr;
        return ws != nullptr ? std::move(ws)
                             : std::make_unique<MCClosedWebSocket>("the system couldn't open the socket");
    }
}

MCServiceSignaling::MCServiceSignaling(std::string service, MCWebSocketOpener open, MCServiceIdentity identity,
                                       bool relayOnly, MCServiceComeback comeback, MCServiceRoomPace pace)
    : _Service(std::move(service))
    , _Open(std::move(open))
    , _Identity(std::move(identity))
    , _RelayOnly(relayOnly)
    , _Comeback(comeback)
    , _Pace(std::move(pace))
{
    if (!_Pace.Now)
    {
        _Pace.Now = [] { return Clock::now(); };
    }

    // As the service's own: full at the first room.
    _RoomCredit = _Pace.Every * _Pace.Burst;
    _RoomCreditAt = _Pace.Now();
}

MCServiceSignaling::~MCServiceSignaling()
{
    const std::scoped_lock lock(_Lock);
    CloseAll();
}

void MCServiceSignaling::Leave()
{
    const std::scoped_lock lock(_Lock);
    _Left = true;
    CloseAll();
}

void MCServiceSignaling::LeaveAway()
{
    const std::scoped_lock lock(_Lock);
    _Left = true;

    if (_Host.has_value())
    {
        _Host->Ws->CloseAway();
    }

    for (auto& [game, socket] : _Games)
    {
        socket.Ws->CloseAway();
    }
}

void MCServiceSignaling::CloseAll()
{
    // A socket's own close is its player's leaving: the service frees its place (the host's ends its game). Port-only
    // (Redux HD): a question's (AskToTakeOver) is a drop: the service may have made this game the host just now.
    if (_Host.has_value())
    {
        _Host->Asking ? _Host->Ws->CloseAway() : _Host->Ws->Close();
    }

    for (auto& [game, socket] : _Games)
    {
        socket.Ws->Close();
    }
}

namespace
{
    /// <summary>Whether a socket is done with: ended by the service, or closed before it was ever in.</summary>
    template <typename TSocket> bool Over(const TSocket& socket)
    {
        return socket.Refusal.has_value() ||
               (socket.Ws->GetState() == MCWebSocket::State::Closed && socket.Token.empty());
    }

    /// <summary>
    /// Port-only (Redux HD): whether a player's socket got it a place in its game, which the service hasn't said is gone,
    /// wherever that socket is now.
    /// </summary>
    template <typename TSocket> bool HasPlace(const TSocket& socket)
    {
        return !socket.Token.empty() && !socket.Refusal.has_value();
    }
}

void MCServiceSignaling::Host(std::string_view mcoSession, uint16_t mcoPort)
{
    const std::scoped_lock lock(_Lock);

    if (!_Host.has_value() || Over(*_Host))
    {
        _Host = Socket{.Ws = Opened(HostPath, {}, mcoSession, mcoPort), .LastPing = Clock::now()};
        _Guests.clear();
        _GuestSettings.clear();
        _NameRefused = false;
        _Unlisted = false;
    }
}

void MCServiceSignaling::HostAgain(std::string_view code, std::string_view token)
{
    const std::scoped_lock lock(_Lock);
    const Clock::time_point now = Clock::now();
    // A dropped host's socket, coming back to its place: its first try made now, Tend's the others while the place
    // waits.
    constexpr int32_t TriesMade = 1;
    _Host = Socket{.Ws = Opened(std::format("{}{}", BackPath, code), token),
                   .LastPing = now,
                   .Code = std::string(code),
                   .Token = std::string(token),
                   .DroppedAt = now,
                   .NextTry = now + _Comeback.Tries.Wait(TriesMade),
                   .Tries = TriesMade};
    _Guests.clear();
    _GuestSettings.clear();
    _NameRefused = false;
    _Unlisted = false;
    SDL_Log("MCServiceSignaling: hosting game \"%.*s\" again, back in its place", static_cast<int>(code.size()),
            code.data());
}

std::optional<std::string> MCServiceSignaling::HostedCode()
{
    const std::scoped_lock lock(_Lock);
    return _Host.has_value() && _Host->Hosted && !_Host->Refusal.has_value() ? std::optional(_Host->Code)
                                                                             : std::nullopt;
}

std::optional<std::string> MCServiceSignaling::HostedToken()
{
    const std::scoped_lock lock(_Lock);
    return _Host.has_value() && _Host->Hosted && !_Host->Refusal.has_value() ? std::optional(_Host->Token)
                                                                             : std::nullopt;
}

void MCServiceSignaling::SetRoom(const MCServiceRoom& room)
{
    const std::scoped_lock lock(_Lock);

    if (_Room == room)
    {
        return;
    }

    if (!_Room.has_value() || _Room->Name != room.Name)
    {
        _NameRefused = false;
    }

    _Room = room;
    _RoomDue = true;
    SendRoom();
}

void MCServiceSignaling::Unlist()
{
    const std::scoped_lock lock(_Lock);

    if (!_Room.has_value() || !_Room->Public)
    {
        return;
    }

    // The service frees a room's place on the list as it turns private; its guests' links stay relayed (it was public).
    _Room->Public = false;
    _RoomDue = true;
    SendRoom();
}

void MCServiceSignaling::Remove(std::string_view guest)
{
    const std::scoped_lock lock(_Lock);

    if (!_Host.has_value() || (!_Host->In && _Host->Token.empty()))
    {
        SDL_Log("MCServiceSignaling: the host's removal of %.*s not sent: it hosts no game",
                static_cast<int>(guest.size()), guest.data());
        return;
    }

    // The service answers only a guest's name as it gives them ("g3"): another would be said again till forgotten.
    if (!GuestNumber(guest).has_value())
    {
        SDL_Log("MCServiceSignaling: the host's removal of \"%.*s\" not sent: not a guest as the service names them",
                static_cast<int>(guest.size()), guest.data());
        return;
    }

    // Port-only (Redux HD): kept until the service answers, said again each time the socket is back in its place
    // (SendRemovals): one said on a socket that drops before the service has it would be lost. Its time is the first
    // removal's.
    if (std::ranges::none_of(_Host->Removals, [&](const Removal& removal) { return removal.Guest == guest; }))
    {
        _Host->Removals.push_back({.Guest = std::string(guest), .At = Clock::now()});
    }

    if (!_Host->In || _Host->Ws->GetState() == MCWebSocket::State::Closed)
    {
        SDL_Log("MCServiceSignaling: the host's removal of %.*s kept until its socket is back",
                static_cast<int>(guest.size()), guest.data());
        return;
    }

    SendRemoval(guest);
}

void MCServiceSignaling::SendRemovals()
{
    for (const Removal& removal : _Host->Removals)
    {
        SendRemoval(removal.Guest);
    }
}

void MCServiceSignaling::SendRemoval(std::string_view guest)
{
    SDL_Log("MCServiceSignaling: game \"%s\" removes its guest %.*s", _Host->Code.c_str(),
            static_cast<int>(guest.size()), guest.data());
    _Host->Ws->SendText(Dumped(Json{{"t", RemoveType}, {"guest", guest}}));
}

void MCServiceSignaling::ForgetRemovals(Clock::time_point now)
{
    std::erase_if(_Host->Removals,
                  [&](const Removal& removal)
                  {
                      if (now - removal.At < _Comeback.RemovalKept)
                      {
                          return false;
                      }

                      // A service from before its answer never gives one (a REMOVE said again is harmless to it).
                      SDL_Log("MCServiceSignaling: game \"%s\" forgets its removal of %s, unanswered in its time",
                              _Host->Code.c_str(), removal.Guest.c_str());
                      return true;
                  });
}

bool MCServiceSignaling::NameRefused()
{
    const std::scoped_lock lock(_Lock);
    return _NameRefused;
}

bool MCServiceSignaling::Unlisted()
{
    const std::scoped_lock lock(_Lock);
    return _Unlisted;
}

bool MCServiceSignaling::TakeRoomSend()
{
    // In whole clock ticks, so a send a second on is never a rounding short.
    const Clock::time_point now = _Pace.Now();
    const Clock::duration full = _Pace.Every * _Pace.Burst;
    _RoomCredit = std::min(full, _RoomCredit + std::max(now - _RoomCreditAt, Clock::duration::zero()));
    _RoomCreditAt = now;

    if (_RoomCredit < _Pace.Every)
    {
        return false;
    }

    _RoomCredit -= _Pace.Every;
    return true;
}

void MCServiceSignaling::SendRoom()
{
    if (!_RoomDue || !_Room.has_value() || !_Host.has_value() || !_Host->In)
    {
        return;
    }

    // Past the service's pace for the room, the latest waits (Take sends it as the pace allows): the service would
    // close a host that kept on.
    if (!TakeRoomSend())
    {
        if (!std::exchange(_RoomHeld, true))
        {
            SDL_Log("MCServiceSignaling: game \"%s\"'s room changes faster than the service takes it: the latest waits",
                    _Host->Code.c_str());
        }

        return;
    }

    _RoomDue = false;
    _RoomHeld = false;

    // The game's names as the service takes them (it closes the host's socket on a room it can't read).
    std::vector<std::string> players;
    std::ranges::transform(_Room->Players, std::back_inserter(players), [](const std::string& player)
                           { return MCServiceName(player, MCServicePlayerNameMost, PlayerNameFallback); });
    Json room{{"t", "room"},
              {"name", MCServiceGameName(_Room->Name)},
              {"public", _Room->Public},
              {"max", _Room->Max},
              {"players", players},
              {"mission", MCServiceName(_Room->Mission, MCServiceMissionMost, {})},
              {"battle", _Room->Battle}};

    // Port-only (Redux HD; SPEC-mco-hosting.md): its MCO room's id, when it's one there too (the service takes none).
    if (!_Room->Mco.empty())
    {
        room["mco"] = _Room->Mco;
    }

    // Port-only (Redux HD; the workspace's SPEC-coop.md, "Joining"): a co-op room's campaign and mission, as the
    // service takes them (it drops one it can't read, and lists the room as a match's); none for a match.
    if (_Room->Coop.has_value())
    {
        room["coop"] = {{"campaign", MCServiceName(_Room->Coop->Campaign, MCServiceCampaignMost, {})},
                        {"operation", _Room->Coop->Operation},
                        {"mission", _Room->Coop->Mission}};
    }

    _Host->Ws->SendText(Dumped(room));
}

bool MCServiceSignaling::Joined(std::string_view game)
{
    const std::scoped_lock lock(_Lock);
    const auto found = _Games.find(game);
    return found != _Games.end() && found->second.In && found->second.Ws->GetState() == MCWebSocket::State::Open;
}

void MCServiceSignaling::Join(std::string_view game)
{
    const std::scoped_lock lock(_Lock);

    if (const auto found = _Games.find(game); found != _Games.end() && Over(found->second))
    {
        _Games.erase(found);
    }

    GameSocket(game);
}

std::optional<MCServiceRefusal> MCServiceSignaling::Refusal(std::string_view game)
{
    const std::scoped_lock lock(_Lock);

    if (game.empty())
    {
        return _Host.has_value() ? _Host->Refusal : std::nullopt;
    }

    const auto found = _Games.find(game);
    return found != _Games.end() ? found->second.Refusal : std::nullopt;
}

std::optional<std::chrono::seconds> MCServiceSignaling::KeptOut(std::string_view game)
{
    const std::scoped_lock lock(_Lock);
    const auto found = _Games.find(game);

    if (found == _Games.end() || !found->second.KeptOut.has_value())
    {
        return std::nullopt;
    }

    // Whole seconds left, rounded up: a second's part is still a wait.
    const Clock::duration left = *found->second.KeptOut - (Clock::now() - found->second.KeptOutAt);
    return std::max(std::chrono::ceil<std::chrono::seconds>(left), std::chrono::seconds::zero());
}

bool MCServiceSignaling::HostAway(std::string_view game)
{
    const std::scoped_lock lock(_Lock);
    const auto found = _Games.find(game);
    return found != _Games.end() && found->second.HostAway;
}

void MCServiceSignaling::AskToTakeOver(std::string_view game)
{
    const std::scoped_lock lock(_Lock);
    const auto found = _Games.find(game);

    if (_Left || (_Host.has_value() && !_Host->Refusal.has_value()))
    {
        return;
    }

    _Host.reset();

    if (found == _Games.end() || !HasPlace(found->second))
    {
        SDL_Log("MCServiceSignaling: can't ask for game \"%.*s\": this game has no place in it",
                static_cast<int>(game.size()), game.data());
        return;
    }

    Socket& joined = found->second;

    // A link the service carried ends as this game's socket to it does, its host's game going on: he may only be on his way
    // back to his place, so this game is back in its own first.
    if (joined.Carries && !joined.In)
    {
        SDL_Log("MCServiceSignaling: can't ask for game \"%.*s\" yet: this game isn't back in its place",
                static_cast<int>(game.size()), game.data());
        return;
    }

    // On its way back to its place, it would close the new host's socket, should it be in after the place is the host's.
    if (joined.Ws->GetState() == MCWebSocket::State::Opening)
    {
        joined.Ws->CloseAway();
    }

    // A public game's links take relays only, the host's too.
    _RelayOnly = _RelayOnly || joined.Public;
    // Its socket to the game stays until the service has made this game the host (which closes it): its own close
    // would land before the takeover, whose socket opens round trips later, and free the place the takeover needs.
    _Host = Socket{.Ws = Opened(std::format("{}{}", TakeoverPath, game), joined.Token),
                   .LastPing = Clock::now(),
                   .Code = std::string(game),
                   .Token = joined.Token,
                   .Asking = true};
    _Guests.clear();
    _GuestSettings.clear();
    _NameRefused = false;
    _Unlisted = false;
    SDL_Log("MCServiceSignaling: asking for game \"%.*s\" as its host", static_cast<int>(game.size()), game.data());
}

MCHostAnswer MCServiceSignaling::TakeoverAnswer(std::string_view game)
{
    const std::scoped_lock lock(_Lock);

    if (!_Host.has_value())
    {
        const auto joined = _Games.find(game);
        return joined != _Games.end() && HasPlace(joined->second) && !_Left ? MCHostAnswer::Unanswered
                                                                            : MCHostAnswer::Never;
    }

    if (!_Host->Refusal.has_value())
    {
        return _Host->Asking ? MCHostAnswer::Awaited : MCHostAnswer::Given;
    }

    switch (*_Host->Refusal)
    {
        case MCServiceRefusal::Refused:
            return MCHostAnswer::Refused;
        // (The service's rate limit is a network's players' together: another question may pass it.)
        case MCServiceRefusal::Unreachable:
        case MCServiceRefusal::TooManyTries:
            return MCHostAnswer::Unanswered;
        default:
            return MCHostAnswer::Never;
    }
}

int32_t MCServiceSignaling::HostMoves(std::string_view game)
{
    const std::scoped_lock lock(_Lock);
    const auto found = _Games.find(game);
    return found != _Games.end() ? found->second.HostMoves : 0;
}

int32_t MCServiceSignaling::HostDrops(std::string_view game)
{
    const std::scoped_lock lock(_Lock);
    const auto found = _Games.find(game);
    return found != _Games.end() ? found->second.HostDrops : 0;
}

bool MCServiceSignaling::GamePublic(std::string_view game)
{
    const std::scoped_lock lock(_Lock);
    const auto found = _Games.find(game);
    return _RelayOnly || found == _Games.end() || found->second.Public;
}

uint16_t MCServiceSignaling::GameHostPort(std::string_view game)
{
    const std::scoped_lock lock(_Lock);
    const auto found = _Games.find(game);
    return found != _Games.end() ? found->second.HostPort : uint16_t{0};
}

std::optional<std::string> MCServiceSignaling::WhyClosed(std::string_view game)
{
    const std::scoped_lock lock(_Lock);
    // (Not before Take has it: the service's refusal may have come with the close.)
    const auto why = [](const Socket& socket)
    {
        return socket.Told && socket.Ws->GetState() == MCWebSocket::State::Closed
                   ? std::optional(socket.Ws->WhyClosed())
                   : std::nullopt;
    };

    if (game.empty())
    {
        return _Host.has_value() ? why(*_Host) : std::nullopt;
    }

    const auto found = _Games.find(game);
    return found != _Games.end() ? why(found->second) : std::nullopt;
}

bool MCServiceSignaling::AllClosed()
{
    const std::scoped_lock lock(_Lock);
    // Through with the network: a close still going isn't closed yet.
    const auto closed = [](const Socket& socket) { return socket.Ws->Finished(); };
    return (!_Host.has_value() || closed(*_Host)) &&
           std::ranges::all_of(_Games, [&](const auto& game) { return closed(game.second); });
}

void MCServiceSignaling::BindLinksTo(std::string address)
{
    const std::scoped_lock lock(_Lock);
    _BindAddress = std::move(address);
}

MCIceLink::Settings MCServiceSignaling::WithPolicy(MCIceLink::Settings settings, bool relayOnly) const
{
    settings.RelayOnly = _RelayOnly || relayOnly;

    if (!_BindAddress.empty())
    {
        settings.BindAddress = _BindAddress;
    }

    return settings;
}

MCIceLink::Settings MCServiceSignaling::LinkSettings(std::string_view peer)
{
    const std::scoped_lock lock(_Lock);

    if (const std::optional<uint32_t> guest = GuestNumber(peer))
    {
        if (const auto found = _GuestSettings.find(*guest); found != _GuestSettings.end())
        {
            return WithPolicy(found->second, false);
        }
    }
    else if (const auto found = _Games.find(peer); found != _Games.end() && found->second.Settings.has_value())
    {
        return WithPolicy(*found->second.Settings, found->second.Public);
    }

    // No relays from the service yet: STUN alone, and a game reached taken as public until the service says.
    MCIceLink::Settings settings;
    settings.Stun.emplace_back(DefaultStun);
    return WithPolicy(std::move(settings), !GuestNumber(peer).has_value());
}

void MCServiceSignaling::ToHost(std::string_view game, uint32_t link, const MCIceLink::Signal& signal)
{
    const std::scoped_lock lock(_Lock);
    GameSocket(game).Ws->SendText(Dumped(SignalOut(link, signal)));
}

void MCServiceSignaling::ToGuest(std::string_view guest, uint32_t link, const MCIceLink::Signal& signal)
{
    const std::scoped_lock lock(_Lock);

    if (_Host.has_value())
    {
        Json message = SignalOut(link, signal);
        message["guest"] = guest;
        _Host->Ws->SendText(Dumped(message));
    }
}

void MCServiceSignaling::BytesToHost(std::string_view game, uint32_t link, std::span<const uint8_t> bytes)
{
    const std::scoped_lock lock(_Lock);
    std::vector<uint8_t> message;
    PutU32(message, link);
    message.insert(message.end(), bytes.begin(), bytes.end());
    Socket& socket = GameSocket(game);
    socket.Carries = true;
    socket.Ws->SendBinary(message);
}

void MCServiceSignaling::BytesToGuest(std::string_view guest, uint32_t link, std::span<const uint8_t> bytes)
{
    const std::scoped_lock lock(_Lock);
    const std::optional<uint32_t> number = GuestNumber(guest);

    if (!_Host.has_value() || !number.has_value())
    {
        return;
    }

    std::vector<uint8_t> message;
    PutU32(message, *number);
    PutU32(message, link);
    message.insert(message.end(), bytes.begin(), bytes.end());
    _Host->Ws->SendBinary(message);
}

size_t MCServiceSignaling::Unsent()
{
    const std::scoped_lock lock(_Lock);
    size_t unsent = _Host.has_value() ? _Host->Ws->Unsent() : 0;

    for (const auto& [game, socket] : _Games)
    {
        unsent += socket.Ws->Unsent();
    }

    return unsent;
}

std::vector<MCIceSignaling::Heard> MCServiceSignaling::Take()
{
    const std::scoped_lock lock(_Lock);
    const auto now = Clock::now();
    std::vector<Heard> heard;

    // Left: no socket comes back.
    if (_Left)
    {
        return heard;
    }

    // Port-only (Redux HD): each socket's state is read before its messages: what the service says as it closes one is
    // taken before the close counts, never after.
    const auto isClosed = [](const Socket& socket) { return socket.Ws->GetState() == MCWebSocket::State::Closed; };

    if (_Host.has_value())
    {
        // Before what came: a socket back now says only the removals still in their time.
        ForgetRemovals(now);
        const bool closed = isClosed(*_Host);

        for (const MCWebSocket::Message& message : _Host->Ws->Take())
        {
            HearHost(message, heard);
        }

        Tend(*_Host, closed, {}, now, heard);
        MCServicePingIfDue(*_Host->Ws, _Host->LastPing, now);
        // A room that waited for the pace goes once it allows, whether or not the room changes again.
        SendRoom();
    }

    for (auto& [game, socket] : _Games)
    {
        const bool closed = isClosed(socket);

        for (const MCWebSocket::Message& message : socket.Ws->Take())
        {
            HearGame(game, socket, message, heard);
        }

        Tend(socket, closed, game, now, heard);
        MCServicePingIfDue(*socket.Ws, socket.LastPing, now);
    }

    return heard;
}

void MCServiceSignaling::TellGone(std::string_view game, std::vector<Heard>& heard)
{
    if (game.empty())
    {
        // The guests can't be reached through the service now: as far as the links it carries can tell, they're gone.
        for (const std::string& guest : std::exchange(_Guests, {}))
        {
            heard.push_back({.Sender = From::Guest, .Peer = guest});
        }
    }
    else
    {
        heard.push_back({.Sender = From::Host, .Peer = std::string(game)});
    }
}

void MCServiceSignaling::Tend(Socket& socket, bool closed, std::string_view game, Clock::time_point now,
                              std::vector<Heard>& heard)
{
    if (!closed)
    {
        return;
    }

    const std::string what =
        game.empty() ? std::string("the hosted game's socket") : std::format("the socket to game \"{}\"", game);

    if (!socket.Told)
    {
        socket.Told = true;
        SDL_Log("MCServiceSignaling: %s closed: %s", what.c_str(), socket.Ws->WhyClosed().c_str());
        TellGone(game, heard);
    }

    if (socket.Refusal.has_value() || socket.TakenOver)
    {
        return;
    }

    // Port-only (Redux HD): the service closes this game's own socket to a game it's taking over before it says hosted:
    // back at its place, the host's by then, it would close the new host's socket.
    if (!game.empty() && _Host.has_value() && _Host->Asking && _Host->Code == game)
    {
        return;
    }

    // Port-only (Redux HD): a question (AskToTakeOver) closed with no answer.
    if (std::exchange(socket.Asking, false))
    {
        socket.Refusal = MCServiceRefusal::Unreachable;
        return;
    }

    if (socket.Token.empty())
    {
        // Never in: there's no place to come back to.
        socket.Refusal = socket.Ws->WhyClosed() == NotACode ? MCServiceRefusal::NoGame : MCServiceRefusal::Unreachable;
        return;
    }

    if (!socket.DroppedAt.has_value())
    {
        socket.DroppedAt = now;
        socket.Tries = 0;
        socket.NextTry = now + _Comeback.Tries.Wait(socket.Tries);
        return;
    }

    // Port-only (Redux HD): a player that was in, the host or a guest, tries on past that, for as long as it's in the room:
    // the service may be out of reach for everyone, its place there still, and says itself when the place has gone
    // (PlaceGone). Not a host that isn't in yet as it hosts again (HostAgain).
    if (game.empty() && !socket.Hosted && now - *socket.DroppedAt >= _Comeback.PlaceKept)
    {
        SDL_Log("MCServiceSignaling: %s couldn't come back while its place waited", what.c_str());
        socket.Refusal = MCServiceRefusal::Unreachable;
        return;
    }

    if (now < socket.NextTry)
    {
        return;
    }

    // Back to its place: each try waits up to twice the last, up to the longest wait (MCServiceComeback::Tries).
    socket.Ws = Opened(std::format("{}{}", BackPath, socket.Code), socket.Token);
    socket.In = false;
    socket.Told = false;
    socket.Tries++;
    socket.NextTry = now + _Comeback.Tries.Wait(socket.Tries);
    SDL_Log("MCServiceSignaling: %s coming back to its place (try %d)", what.c_str(), socket.Tries);
}

MCServiceSignaling::Socket& MCServiceSignaling::GameSocket(std::string_view game)
{
    if (const auto found = _Games.find(game); found != _Games.end())
    {
        return found->second;
    }

    // A name that isn't a code is no game on the service: a socket that's closed at once says so.
    Socket socket{.Ws = IsCode(game) ? Opened(std::format("{}{}", JoinPath, game))
                                     : std::make_unique<MCClosedWebSocket>(std::string(NotACode)),
                  .LastPing = Clock::now()};
    return _Games.emplace(std::string(game), std::move(socket)).first->second;
}

std::unique_ptr<MCWebSocket> MCServiceSignaling::Opened(std::string_view path, std::string_view token,
                                                        std::string_view mcoSession, uint16_t mcoPort)
{
    return OpenedAt(_Service, _Open, _Identity, path, token, mcoSession, mcoPort);
}

std::optional<MCServiceMcoGame> MCServiceSignaling::McoGame(std::string_view service, const MCWebSocketOpener& open,
                                                            const MCServiceIdentity& identity,
                                                            std::string_view mcoSession, std::chrono::milliseconds wait,
                                                            const std::function<bool()>& stopped)
{
    const std::unique_ptr<MCWebSocket> ws =
        OpenedAt(service, open, identity, std::format("{}{}", McoPath, mcoSession), {}, {});
    const Clock::time_point until = Clock::now() + wait;

    if (ws == nullptr)
    {
        SDL_Log("MCServiceSignaling: MCO session %.*s's game not looked for: the service couldn't be reached",
                static_cast<int>(mcoSession.size()), mcoSession.data());
        return std::nullopt;
    }

    while (Clock::now() < until)
    {
        if (stopped && stopped())
        {
            SDL_Log("MCServiceSignaling: MCO session %.*s's game no longer looked for",
                    static_cast<int>(mcoSession.size()), mcoSession.data());
            return std::nullopt;
        }

        // (Its state before its messages, as Take reads them: the answer comes with the close.)
        const bool closed = ws->GetState() == MCWebSocket::State::Closed;

        for (const MCWebSocket::Message& message : ws->Take())
        {
            const Json parsed = message.Binary ? Json() : Json::parse(message.Data, nullptr, false);
            const std::optional<std::string> type =
                parsed.is_object() ? TextField(parsed, "t", MaxSignalKind) : std::nullopt;

            if (type != McoGameType)
            {
                // Port-only (Redux HD): its answer to a game too old, or blocked, among them.
                MCServiceRefusalHeard(type.value_or(std::string()));
                SDL_Log("MCServiceSignaling: no game for MCO session %.*s (%s)", static_cast<int>(mcoSession.size()),
                        mcoSession.data(), type.value_or("an answer it doesn't take").c_str());
                return std::nullopt;
            }

            if (std::optional<std::string> code = TextField(parsed, "game", CodeLength); code && IsCode(*code))
            {
                const uint16_t port = LauncherPortIn(parsed, std::format("MCO session {}'s game", mcoSession));
                return MCServiceMcoGame{.Code = std::move(*code), .Port = port};
            }

            SDL_Log("MCServiceSignaling: MCO session %.*s's game named no code", static_cast<int>(mcoSession.size()),
                    mcoSession.data());
            return std::nullopt;
        }

        if (closed)
        {
            SDL_Log("MCServiceSignaling: no game for MCO session %.*s: %s", static_cast<int>(mcoSession.size()),
                    mcoSession.data(), ws->WhyClosed().c_str());
            return std::nullopt;
        }

        std::this_thread::sleep_for(McoLookupEvery);
    }

    SDL_Log("MCServiceSignaling: no answer for MCO session %.*s in %lld ms", static_cast<int>(mcoSession.size()),
            mcoSession.data(), static_cast<long long>(wait.count()));
    return std::nullopt;
}

void MCServicePingIfDue(MCWebSocket& ws, std::chrono::steady_clock::time_point& lastPing,
                        std::chrono::steady_clock::time_point now)
{
    // The service answers it itself: an idle socket through a router or proxy stays open.
    if (ws.GetState() == MCWebSocket::State::Open && now - lastPing >= MCServicePingEvery)
    {
        ws.SendText(MCServicePing);
        lastPing = now;
    }
}

void MCServiceSignaling::HearHost(const MCWebSocket::Message& message, std::vector<Heard>& heard)
{
    if (message.Binary)
    {
        // A guest's link's bytes: [guest][link][bytes].
        if (message.Data.size() <= 2 * Uint32Bytes)
        {
            SDL_Log("MCServiceSignaling: the service sent the hosted game %zu bytes, too few for a link's",
                    message.Data.size());
            return;
        }

        const std::string_view data(message.Data);
        const std::string_view bytes = data.substr(2 * Uint32Bytes);
        std::string guest = std::format("{}{}", GuestPrefix, U32(data, 0));
        _Guests.insert(guest);
        heard.push_back({.Sender = From::Guest,
                         .Peer = std::move(guest),
                         .Link = U32(data, Uint32Bytes),
                         .Bytes = {bytes.begin(), bytes.end()}});
        return;
    }

    if (message.Data == PongText)
    {
        return;
    }

    const Json parsed = Json::parse(message.Data, nullptr, false);
    const std::optional<std::string> type = parsed.is_object() ? TextField(parsed, "t", MaxSignalKind) : std::nullopt;

    if (type == "hosted" && !_Host->In)
    {
        const std::optional<std::string> code = TextField(parsed, "game", CodeLength);
        const std::optional<std::string> token = TextField(parsed, "token", TokenLength);

        if (code && IsCode(*code) && token && IsToken(*token) && IceIn(parsed))
        {
            _Host->Code = *code;
            _Host->Token = *token;
            _Host->In = true;
            _Host->Hosted = true;

            // Port-only (Redux HD): a takeover taken: the place is the host's now, so the socket to the game goes (the
            // service closes it too), never coming back to it.
            if (std::exchange(_Host->Asking, false))
            {
                if (const auto joined = _Games.find(*code); joined != _Games.end())
                {
                    joined->second.TakenOver = true;
                    joined->second.Ws->Close();
                }
            }

            SDL_Log("MCServiceSignaling: hosting game \"%s\"", code->c_str());
            _RoomDue = true;
            SendRoom();
            return;
        }
    }
    else if (type == "back" && !_Host->In && !_Host->Token.empty())
    {
        _Host->In = true;
        _Host->Hosted = true;
        _Host->DroppedAt.reset();
        _Host->Tries = 0;
        SDL_Log("MCServiceSignaling: the hosted game's socket is back in its place");
        _RoomDue = true;
        SendRoom();
        SendRemovals();
        return;
    }
    else if (type == "guest")
    {
        const std::optional<std::string> guest = TextField(parsed, "guest", MaxSignalKind);
        const std::optional<uint32_t> number = guest ? GuestNumber(*guest) : std::nullopt;
        std::optional<MCIceLink::Settings> ice = IceIn(parsed);

        if (number && ice)
        {
            _GuestSettings[*number] = std::move(*ice);

            // The earliest guests' go first: they're long gone by now.
            while (_GuestSettings.size() > MaxGuestSettings)
            {
                _GuestSettings.erase(_GuestSettings.begin());
            }

            return;
        }
    }
    else if (type == "signal")
    {
        const std::optional<std::string> guest = TextField(parsed, "guest", MaxSignalKind);
        const std::optional<uint32_t> link = Uint32Field(parsed, "link");
        std::optional<MCIceLink::Signal> signal = SignalIn(parsed);

        if (guest && GuestNumber(*guest) && link && signal)
        {
            _Guests.insert(*guest);
            heard.push_back({.Sender = From::Guest, .Peer = *guest, .Link = *link, .Signal = std::move(signal)});
            return;
        }
    }
    else if (type == "left")
    {
        const std::optional<std::string> guest = TextField(parsed, "guest", MaxSignalKind);

        if (guest && GuestNumber(*guest))
        {
            _Guests.erase(*guest);
            heard.push_back({.Sender = From::Guest, .Peer = *guest});
            return;
        }
    }
    else if (type == GuestOutType)
    {
        const std::optional<std::string> guest = TextField(parsed, "guest", MaxSignalKind);

        if (guest && GuestNumber(*guest))
        {
            // Port-only (Redux HD): the service keeps the guest's copy out (or the guest had no place): the removal
            // isn't said again.
            const auto answered = [&](const Removal& removal) { return removal.Guest == *guest; };

            if (std::erase_if(_Host->Removals, answered) > 0)
            {
                SDL_Log("MCServiceSignaling: the service has game \"%s\"'s guest %s out", _Host->Code.c_str(),
                        guest->c_str());
            }

            return;
        }
    }
    else if (type == HostInType && _Host->Asking)
    {
        // Port-only (Redux HD): the game's host's socket is still in to the service (its computer gone without a word
        // looks in until it's been silent a while), which closes this one.
        SDL_Log("MCServiceSignaling: the service still has game \"%s\"'s host in", _Host->Code.c_str());
        _Host->Asking = false;
        _Host->Refusal = MCServiceRefusal::Refused;
        return;
    }
    else if (type == SlowType && _Host->Hosted && !_Host->In)
    {
        // Port-only (Redux HD): on its way back to its place, past the service's rate limit (as a guest's, HearGame): the
        // service closes it, and it tries again (Tend) for as long as its room lasts.
        SDL_Log("MCServiceSignaling: the service said %s as the hosted game's socket comes back: trying again",
                type->c_str());
        return;
    }
    else if (type == NameNotice)
    {
        SDL_Log("MCServiceSignaling: the service won't list the room by its name");
        _NameRefused = true;
        return;
    }
    else if (type == UnlistedNotice)
    {
        // The game stays public (its guests' links relayed); it plays by its code alone.
        if (!std::exchange(_Unlisted, true))
        {
            SDL_Log("MCServiceSignaling: game \"%s\" isn't listed: the host's network already lists %d public games",
                    _Host->Code.c_str(), MCServiceListedPerNetwork);
        }

        return;
    }
    else if (const std::optional<MCServiceRefusal> refusal = type ? MCServiceRefusalHeard(*type) : std::nullopt)
    {
        SDL_Log("MCServiceSignaling: the service refused the hosted game: %s", type->c_str());
        _Host->Asking = false;
        _Host->Refusal = refusal;

        if (!_Host->Told)
        {
            _Host->Told = true;
            TellGone({}, heard);
        }

        return;
    }

    SDL_Log("MCServiceSignaling: the hosted game's socket got a message it doesn't take (%zu bytes)",
            message.Data.size());
}

void MCServiceSignaling::HearGame(std::string_view game, Socket& socket, const MCWebSocket::Message& message,
                                  std::vector<Heard>& heard)
{
    if (message.Binary)
    {
        // The host's bytes on a link the service carries: [link][bytes].
        if (message.Data.size() <= Uint32Bytes)
        {
            SDL_Log("MCServiceSignaling: game \"%.*s\"'s socket got %zu bytes, too few for a link's",
                    static_cast<int>(game.size()), game.data(), message.Data.size());
            return;
        }

        const std::string_view data(message.Data);
        const std::string_view bytes = data.substr(Uint32Bytes);
        heard.push_back({.Sender = From::Host,
                         .Peer = std::string(game),
                         .Link = U32(data, 0),
                         .Bytes = {bytes.begin(), bytes.end()}});
        return;
    }

    if (message.Data == PongText)
    {
        return;
    }

    const Json parsed = Json::parse(message.Data, nullptr, false);
    const std::optional<std::string> type = parsed.is_object() ? TextField(parsed, "t", MaxSignalKind) : std::nullopt;

    if (type == "joined" && !socket.In)
    {
        const std::optional<std::string> token = TextField(parsed, "token", TokenLength);
        std::optional<MCIceLink::Settings> ice = IceIn(parsed);

        if (token && IsToken(*token) && ice)
        {
            // A socket in before (back in its place) keeps what the service said then: public is never lowered.
            const bool wasIn = !socket.Token.empty();
            socket.Code = std::string(game);
            socket.Token = *token;
            socket.Settings = std::move(*ice);
            // A game the service doesn't say is private is public: its links take relays only.
            const auto isPublic = parsed.find("public");
            const bool saidPublic = isPublic == parsed.end() || !isPublic->is_boolean() || isPublic->get<bool>();
            socket.Public = saidPublic || (wasIn && socket.Public);
            socket.HostPort = LauncherPortIn(parsed, std::format("game \"{}\"", game));
            socket.In = true;
            SDL_Log("MCServiceSignaling: joined game \"%.*s\" (%zu relays, %s%s)", static_cast<int>(game.size()),
                    game.data(), socket.Settings->Relays.size(), saidPublic ? "public" : "private",
                    _RelayOnly || socket.Public ? ", relays only" : "");
            return;
        }
    }
    else if (type == "back" && !socket.In && !socket.Token.empty())
    {
        socket.In = true;
        socket.DroppedAt.reset();
        socket.Tries = 0;
        SDL_Log("MCServiceSignaling: the socket to game \"%.*s\" is back in its place", static_cast<int>(game.size()),
                game.data());
        return;
    }
    else if (type == "signal")
    {
        const std::optional<uint32_t> link = Uint32Field(parsed, "link");
        std::optional<MCIceLink::Signal> signal = SignalIn(parsed);

        if (link && signal)
        {
            heard.push_back(
                {.Sender = From::Host, .Peer = std::string(game), .Link = *link, .Signal = std::move(signal)});
            return;
        }
    }
    else if (type == "host" && socket.In)
    {
        // Port-only (Redux HD): another guest took the game over as its host (SPEC-host-rollover.md): links to the old
        // one are gone, and a new one reaches the new host.
        SDL_Log("MCServiceSignaling: game \"%.*s\" has a new host", static_cast<int>(game.size()), game.data());
        socket.HostAway = false;
        socket.HostMoves++;
        return;
    }
    else if (type == "away" && socket.In)
    {
        // The host's socket dropped: the links the service carried are gone, the others go on.
        SDL_Log("MCServiceSignaling: game \"%.*s\"'s host is away from the service", static_cast<int>(game.size()),
                game.data());
        socket.HostAway = true;
        socket.HostDrops++;
        TellGone(game, heard);
        return;
    }
    else if ((type == FullType || type == SlowType) && !socket.In && !socket.Token.empty())
    {
        // A socket coming back to its place while the game's guests are at the cap, or past the service's rate limit
        // (a network's players share it): the service closes it, and it tries again (Tend, its waits doubling).
        SDL_Log("MCServiceSignaling: game \"%.*s\" said %s as its socket comes back: trying again",
                static_cast<int>(game.size()), game.data(), type->c_str());
        return;
    }
    else if (const std::optional<MCServiceRefusal> refusal = type ? MCServiceRefusalHeard(*type) : std::nullopt)
    {
        SDL_Log("MCServiceSignaling: game \"%.*s\": the service said %s", static_cast<int>(game.size()), game.data(),
                type->c_str());
        socket.Refusal = refusal;

        // Port-only (Redux HD): removed by its host, kept out for the seconds the service says.
        if (refusal == MCServiceRefusal::Removed)
        {
            socket.KeptOut = std::chrono::seconds(Uint32Field(parsed, "seconds").value_or(0));
            socket.KeptOutAt = Clock::now();
        }

        if (!socket.Told)
        {
            socket.Told = true;
            TellGone(game, heard);
        }

        return;
    }

    SDL_Log("MCServiceSignaling: game \"%.*s\"'s socket got a message it doesn't take (%zu bytes)",
            static_cast<int>(game.size()), game.data(), message.Data.size());
}

std::string MCServicePlainLetters(uint32_t codePoint)
{
    return PlainOf(MCInput::CodePointToWindows1252(codePoint));
}

std::string MCServiceName(std::string_view text, size_t most, std::string_view fallback)
{
    std::string name;
    // Port fix (Redux HD): a name typed in the menus is UTF-8, a mission's and an old player's Windows-1252: each read
    // as what it is (José went as JosA).
    const std::string mended = MCFileSystem::MendUtf8(text);
    const char* at = mended.data();
    size_t left = mended.size();

    while (left > 0)
    {
        const char* start = at;
        const std::string letters = MCServicePlainLetters(SDL_StepUTF8(&at, &left));

        // (SDL stops at a NUL without passing it.)
        if (at == start)
        {
            break;
        }

        for (const char plain : letters)
        {
            // Runs of spaces as one, none leading.
            if (plain != ' ' || (!name.empty() && name.back() != ' '))
            {
                name.push_back(plain);
            }
        }
    }

    name.resize(std::min(name.size(), most));

    while (!name.empty() && name.back() == ' ')
    {
        name.pop_back();
    }

    return name.empty() ? std::string(fallback) : name;
}

std::string MCServiceGameName(std::string_view name)
{
    return MCServiceName(name, MCServiceGameNameMost, GameNameFallback);
}

bool MCIsGameCode(std::string_view text)
{
    return IsCode(text);
}

std::optional<MCServiceRefusal> MCServiceTurnedAway::Now()
{
    MCTurnedAwayHeard& heard = TurnedAwayHeard();
    const std::scoped_lock lock(heard.Lock);
    return heard.Why;
}

uint64_t MCServiceTurnedAway::Times()
{
    MCTurnedAwayHeard& heard = TurnedAwayHeard();
    const std::scoped_lock lock(heard.Lock);
    return heard.Times;
}

void MCServiceTurnedAway::Heard(MCServiceRefusal refusal)
{
    if (refusal != MCServiceRefusal::Update && refusal != MCServiceRefusal::Banned)
    {
        return;
    }

    MCTurnedAwayHeard& heard = TurnedAwayHeard();
    const std::scoped_lock lock(heard.Lock);
    heard.Why = refusal;
    heard.Times++;
}

void MCServiceTurnedAway::Listed(uint64_t times)
{
    MCTurnedAwayHeard& heard = TurnedAwayHeard();
    const std::scoped_lock lock(heard.Lock);

    if (heard.Times == times && heard.Why == MCServiceRefusal::Update)
    {
        heard.Why.reset();
    }
}

void MCServiceTurnedAway::Forget()
{
    MCTurnedAwayHeard& heard = TurnedAwayHeard();
    const std::scoped_lock lock(heard.Lock);
    heard.Why.reset();
}

std::optional<MCServiceRefusal> MCServiceRefusalHeard(std::string_view type)
{
    const auto found = std::ranges::find(Refusals, type, &std::pair<std::string_view, MCServiceRefusal>::first);

    if (found == Refusals.end())
    {
        return std::nullopt;
    }

    MCServiceTurnedAway::Heard(found->second);
    return found->second;
}
