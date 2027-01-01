#pragma once

#include "lib/MCOptionalRef.h"
#include "update/MCHttpTransfer.h"

#include <chrono>
#include <cstdint>
#include <expected>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

/// <summary>
/// Port-only (Redux HD): MechCommander Online's account and lobby services, spoken as its launcher speaks them
/// (SPEC-mco-rooms.md's "How it connects"), by a copy that names itself: its own device, user agent and system. The
/// account service takes JSON; the lobby's (its "chat" service) takes forms, each carrying the player's peer token,
/// which the service gives at the player's first registration and renews when it lapses (recover_peer). Every answer is
/// a JSON object whose "success" is true, or MCO's error: its text, its code and how long to wait. A password or token
/// goes only in a request's body, to the address asked (no redirect is followed), and nothing here logs one.
/// </summary>
namespace MCMcoApi
{
    /// <summary>MCO's site, and its two services' pages under it (the lobby's, "chat", and the account's).</summary>
    inline constexpr std::string_view Site = "https://mechcommanderonline.com/";
    inline constexpr std::string_view ChatPage = "chat_api.php";
    inline constexpr std::string_view AccountPage = "account_api.php";
    /// <summary>
    /// The launcher's release whose services these speak: the client_version sent (its update.json's). 4.0.6.9's host
    /// requests are answered (SPEC-mco-hosting.md's "When an MCO player asks to host") and asked ("Getting it back").
    /// </summary>
    inline constexpr std::string_view LauncherRelease = "4.0.6.9";
    /// <summary>The lobby's room, where a player waits outside the game rooms.</summary>
    inline constexpr std::string_view LobbyRoom = "Lobby";
    /// <summary>The engine a Redux room names (a room without one is the original game's, "gold").</summary>
    inline constexpr std::string_view ReduxEngine = "redux";
    /// <summary>
    /// Port-only (Redux HD): the engine of a room played with Redux HD (MCO's launcher 4.0.6.9's), which Redux HD hosts
    /// its own rooms as, on its own build. Listed and joined whatever its build: Redux HD's games settle versions as
    /// they join (MCO approves no HD build one by one: Prashant, 19 Dec).
    /// </summary>
    inline constexpr std::string_view ReduxHdEngine = "redux_hd";
    /// <summary>
    /// Port-only (Redux HD): how MCO names a Redux HD build: this, then the program's four version numbers (MCO's
    /// launcher reads them from MCRedux.exe's version resource, the game's MC_VERSION).
    /// </summary>
    inline constexpr std::string_view HdBuildPrefix = "hd-";
    /// <summary>The most characters a player's name has (MCO's PlayerNamePolicy).</summary>
    inline constexpr size_t NameMost = 16;
    /// <summary>The most bytes an answer may have: past it, it isn't MCO's.</summary>
    inline constexpr size_t ReplyMost = size_t{4} << 20;
    /// <summary>
    /// Port-only (Redux HD): the most of a room's lines one poll's answer gives, its newest (MCO's own asks for 50, and
    /// the room's chat shows 100), and the most bytes of a line's text and of its other fields (a name, an id, an event):
    /// an answer of MCO's (or one that isn't) holding many or long lines costs the game no more than the chat shows.
    /// </summary>
    inline constexpr size_t MessagesKept = 100;
    inline constexpr size_t MessageTextMost = 1024;
    inline constexpr size_t MessageFieldMost = 64;
    /// <summary>
    /// Port-only (Redux HD): the most bytes of a room's or a player's name that are checked (MCNameFilter) and drawn: twice
    /// what INTERNET's list has room for. The check of a longer one, up to <see cref="ReplyMost"/>, held the menus up: 0.7 s
    /// at 256 KB, and three times as long at twice that; at this, the slowest found takes under a millisecond, and a usual
    /// name 3 microseconds.
    /// </summary>
    inline constexpr size_t NameShownMost = 128;
    /// <summary>
    /// Port-only (Redux HD): the most rooms a lobby's answer gives (MCO's lobby lists a few dozen), and the most players a
    /// room's (it seats RoomMost): an answer listing more costs the game no more than these.
    /// </summary>
    inline constexpr size_t RoomsKept = 500;
    inline constexpr size_t PlayersKept = 64;
    /// <summary>The digits of a client id, and of an account's and a peer's token (hex).</summary>
    inline constexpr size_t ClientIdDigits = 32;
    /// <summary>
    /// Port-only (Redux HD; SPEC-mco-hosting.md's "Our network in an MCO host's battles"): MCO's launcher names the game
    /// hosting a session's battle "MCO " and the session's first SessionKeyDigits characters (its StockReduxProcess).
    /// </summary>
    inline constexpr std::string_view LauncherSessionPrefix = "MCO ";
    inline constexpr size_t SessionKeyDigits = 12;
    inline constexpr size_t TokenDigits = 64;

    /// <summary>MCO's codes this code acts on.</summary>
    inline constexpr std::string_view ActiveDeviceCode = "active_device";
    inline constexpr std::string_view PeerExpiredCode = "peer_expired";
    inline constexpr std::string_view InvalidResponseCode = "invalid_response";
    /// <summary>Port-only (Redux HD): a guest's name another player has had (HTTP 409).</summary>
    inline constexpr std::string_view NameTakenCode = "player_name_in_use";

    /// <summary>What MCO refused, or why it couldn't be asked.</summary>
    struct MCError
    {
        /// <summary>MCO's own text, or what failed here.</summary>
        std::string Message;
        /// <summary>MCO's code ("invalid_credentials", <see cref="ActiveDeviceCode"/>), or ours, or none.</summary>
        std::string Code;
        /// <summary>The answer's HTTP status (0: no answer).</summary>
        int Status = 0;
        /// <summary>The seconds MCO asked to wait before asking again (0: none).</summary>
        int RetryAfter = 0;
        /// <summary>MCO couldn't be reached (no connection, its name not found, a timeout).</summary>
        bool Unreachable = false;
    };

    template <typename T> using MCResult = std::expected<T, MCError>;

    /// <summary>Who this copy is to MCO.</summary>
    struct MCClient
    {
        /// <summary>The device, 64 hex digits (<see cref="DeviceId"/>).</summary>
        std::string DeviceId;
        std::string UserAgent;
        /// <summary>The system, as register_peer's client_os (<see cref="ClientOs"/>).</summary>
        std::string ClientOs;
        std::string ClientVersion = std::string(LauncherRelease);
        /// <summary>The services' addresses: MCO's, or a stand-in's.</summary>
        std::string Chat = std::string(Site) + std::string(ChatPage);
        std::string Account = std::string(Site) + std::string(AccountPage);
    };

    /// <summary>A player on MCO: a guest's profile or an account's.</summary>
    struct MCPeer
    {
        /// <summary>The player's id, 32 hex digits: a guest's own (<see cref="NewClientId"/>), or its account's.</summary>
        std::string ClientId;
        /// <summary>The lobby's token for the player (none until its first registration, or its account's activation).</summary>
        std::string PeerToken;
        /// <summary>The account's session token (none: a guest).</summary>
        std::string AccountToken;
        std::string Username;
        /// <summary>
        /// The lobby's chat as far as the player's polls have had it (lobby_poll's cursors, as the launcher keeps
        /// them): the last message's id and the chat's revision, so a poll brings only what's new.
        /// </summary>
        int64_t LastMessageId = 0;
        int64_t MessageRevision = 0;
    };

    /// <summary>An account signed in (or made): its session token and its player.</summary>
    struct MCSignIn
    {
        std::string AccountToken;
        std::string ClientId;
        std::string Username;
        int64_t PlayerId = 0;
    };

    /// <summary>A room in MCO's lobby, as its launcher lists it.</summary>
    struct MCRoom
    {
        std::string RoomId;
        std::string Name;
        std::string Host;
        /// <summary>The game it plays: <see cref="ReduxEngine"/>, or "gold".</summary>
        std::string Engine;
        /// <summary>A Redux room's build ("official-0.2.1.61") and its content's fingerprint.</summary>
        std::string EngineBuild;
        std::string EngineContent;
        /// <summary>Port-only (Redux HD): its host's continent, as our games service's ("EU"), when MCO says.</summary>
        std::string HostRegion;
        int32_t Players = 0;
        int32_t MaxPlayers = 0;
        bool InGame = false;
        bool Locked = false;
        bool AdmissionClosed = false;
        bool operator==(const MCRoom&) const = default;
    };

    /// <summary>The lobby as one poll found it.</summary>
    struct MCLobby
    {
        std::vector<MCRoom> Rooms;
        /// <summary>The players online (the lobby's and the rooms').</summary>
        size_t Players = 0;
    };

    /// <summary>The Redux engine's protocol a room plays (the relay's, mco-redux-stock/2).</summary>
    inline constexpr int32_t EngineProtocol = 2;
    /// <summary>The most players a room holds, and the fewest a match starts with (MCO's launcher's rule).</summary>
    inline constexpr int32_t RoomMost = 6;
    inline constexpr int32_t MatchFewest = 2;
    /// <summary>The lowest port a relay listens on, as the launcher holds a match to.</summary>
    inline constexpr int32_t RelayPortLeast = 1024;

    /// <summary>Port-only (Redux HD): a time in milliseconds, kept to its fraction (a relay's round trip).</summary>
    using MCMilliseconds = std::chrono::duration<double, std::milli>;

    /// <summary>A Redux match, as the host's create_session or a guest's start_signal gives it.</summary>
    struct MCMatch
    {
        /// <summary>The match's id (32 hex), its session's.</summary>
        std::string SessionHex;
        std::string EngineBuild;
        std::string EngineContent;
        std::string RoomId;
        /// <summary>The relay the match is played through.</summary>
        std::string RelayHost;
        uint16_t RelayPort = 0;
        int32_t Capacity = 0;
        /// <summary>
        /// Port-only (Redux HD): MCO asks for each player's round trip to the relay, to show as the player's ping (the
        /// session's redux_latency_reporting).
        /// </summary>
        bool LatencyWanted = false;
    };

    /// <summary>The match's ticket to the relay (redux_ticket's admission), checked against the match and the player.</summary>
    struct MCAdmission
    {
        std::string Ticket;
        /// <summary>"host" or "join".</summary>
        std::string Role;
    };

    /// <summary>A player in a room.</summary>
    struct MCRoomPlayer
    {
        std::string ClientId;
        std::string Username;
        bool Ready = false;
        bool Host = false;
    };

    /// <summary>A line of a room's chat, as room_poll's messages give it (MCO's launcher's reading).</summary>
    struct MCRoomMessage
    {
        int64_t Id = 0;
        /// <summary>Who said it: none for MCO's own lines (<see cref="System"/>).</summary>
        std::string SenderId;
        std::string Username;
        /// <summary>What was said (MCO's own line's text when it names no event).</summary>
        std::string Text;
        /// <summary>MCO's own line: a player joining, leaving or taken out, the host handing on, the game started.</summary>
        bool System = false;
        /// <summary>MCO's own line's event (room_event: "joined", "left", "removed", ...) and its kind (event_kind).</summary>
        std::string Event;
        std::string EventKind;
        /// <summary>Whom MCO's own line is about.</summary>
        std::string EventPlayer;
        /// <summary>The message's kind (type): a picture's, a GIF's or a voice message's carry no text.</summary>
        std::string Kind;
        /// <summary>Its sender's own id for it (send_message's request_id), which the sender's copy is matched by.</summary>
        std::string RequestId;
        bool operator==(const MCRoomMessage&) const = default;
    };

    /// <summary>Where a player sits: the room it registered in and how far its polls have read the room's messages.</summary>
    struct MCSeat
    {
        std::string Room;
        /// <summary>The room's id (32 hex), once known (a joined room's; a hosted one's from its first poll).</summary>
        std::string RoomId;
        bool Host = false;
        bool Ready = false;
        int64_t LastMessageId = 0;
        /// <summary>
        /// Port-only (Redux HD; SPEC-mco-hosting.md's "Seats"): MCO's count of the player's joins as the seat was taken
        /// (room_join_order; 0 from a service without it). The seat's later requests name it with its room, so that a
        /// late one can't touch a newer seat.
        /// </summary>
        int64_t JoinOrder = 0;
        /// <summary>
        /// Port-only (Redux HD): the game the room plays as MCO names it, as hosted or joined: the host starts and
        /// closes its matches naming it.
        /// </summary>
        std::string Engine = std::string(ReduxEngine);
        std::string Build;
    };

    /// <summary>
    /// Port-only (Redux HD; SPEC-mco-hosting.md's "Handing the room to an MCO player and back"): a host request's state
    /// (host_request's status), as MCO's launcher 4.0.6.9 reads it.
    /// </summary>
    inline constexpr std::string_view HostRequestPending = "pending";
    inline constexpr std::string_view HostRequestAccepted = "accepted";
    inline constexpr std::string_view HostRequestRejected = "rejected";
    /// <summary>The longest wait a host request's deadline is taken as (the launcher's: MCO's 5 minutes).</summary>
    inline constexpr std::chrono::seconds HostWaitMost{300};

    /// <summary>
    /// Port-only (Redux HD; SPEC-mco-hosting.md's "Handing the room to an MCO player and back"): a host request as a
    /// room's poll gives it (host_request): one asked of this player as the room's host (incoming), or this player's own.
    /// Its times are what's left of them, as the launcher takes them (MCO's deadline less its server_now, 0 to
    /// <see cref="HostWaitMost"/>).
    /// </summary>
    struct MCHostRequest
    {
        /// <summary>The request's id (32 hex digits), its status (<see cref="HostRequestPending"/>...).</summary>
        std::string Id;
        std::string Status;
        /// <summary>Asked of this player, the room's host, by the player <see cref="Name"/>.</summary>
        bool Incoming = false;
        std::string Name;
        /// <summary>This player's own: how long it stays pending, and the wait before asking again.</summary>
        std::chrono::seconds ExpiresIn{0};
        std::chrono::seconds CooldownIn{0};
        /// <summary>This player's own rejected: the rejection's id and who rejected it.</summary>
        std::string RejectionId;
        std::string RejectedBy;
        /// <summary>The room's host as MCO names it with the request.</summary>
        std::string HostName;
        bool operator==(const MCHostRequest&) const = default;
    };

    /// <summary>
    /// Port-only (Redux HD): what an HD room's poll asks a ping for: the player's seat in the room (its
    /// <see cref="JoinOrder"/>), and the relay it's measured to.
    /// </summary>
    struct MCRoomPingScope
    {
        std::string RoomId;
        int64_t JoinOrder = 0;
        std::string Host;
        uint16_t Port = 0;
        bool operator==(const MCRoomPingScope&) const = default;
    };

    /// <summary>The ping asked for, and its number: the next once MCO has one told.</summary>
    struct MCRoomPingOffer
    {
        MCRoomPingScope Scope;
        int64_t NextSequence = 0;
        bool operator==(const MCRoomPingOffer&) const = default;
    };

    /// <summary>A ping measured for <see cref="Offer"/>; no round trip: the relay didn't answer.</summary>
    struct MCRoomPingReport
    {
        MCRoomPingOffer Offer;
        std::optional<MCMilliseconds> RoundTrip;
    };

    /// <summary>A room as one poll found it.</summary>
    struct MCRoomState
    {
        std::string Name;
        std::vector<MCRoomPlayer> Players;
        /// <summary>The build and content the room plays (its settings').</summary>
        std::string EngineBuild;
        std::string EngineContent;
        /// <summary>The match the host started, when there is one (a guest's start_signal).</summary>
        std::optional<MCMatch> Start;
        /// <summary>The room's chat since the seat's cursor, oldest first.</summary>
        std::vector<MCRoomMessage> Messages;
        /// <summary>
        /// Port-only (Redux HD): lines MCO took back (their sayer's or a moderator's), by id, as its launcher reads them
        /// (deleted_message_ids, with its authors' list).
        /// </summary>
        std::vector<int64_t> Removed;
        /// <summary>The player is no longer in the room, and why (MCO's exit_reason: its kind, and by whom).</summary>
        bool Gone = false;
        std::string GoneWhy;
        std::string GoneBy;
        /// <summary>
        /// Port-only (Redux HD), as MCO's launcher 4.0.6.9: a removal while the player's own registration still names
        /// the room, stale: the answer set aside whole (nothing else read, the seat's cursor kept).
        /// </summary>
        bool Stale = false;
        /// <summary>Port-only (Redux HD), as MCO's launcher 4.0.6.9: the room's host request, when the poll gives one.</summary>
        std::optional<MCHostRequest> HostRequest;
        /// <summary>Port-only (Redux HD): the ping an HD room's poll asks for; none when it asks for none.</summary>
        std::optional<MCRoomPingOffer> RoomPing;
    };

    /// <summary>A form's fields, in order.</summary>
    using MCFields = std::vector<std::pair<std::string, std::string>>;

    /// <summary>The fields as a form's body, as .NET's FormUrlEncodedContent writes them (a space as '+').</summary>
    std::string FormBody(const MCFields& fields);

    /// <summary>A guest's new client id: 128 random bits, 32 lower-case hex digits.</summary>
    std::string NewClientId();

    /// <summary>
    /// The device id for <paramref name="seed"/> (a copy's own random seed, kept), 64 hex digits: the SHA-256 of our
    /// prefix and the seed, so it's never MCO's launcher's for the same computer.
    /// </summary>
    std::string DeviceId(std::string_view seed);

    /// <summary>The system as client_os: its family ("macOS"), release ("26.5"), build, and the system's and app's CPU.</summary>
    std::string ClientOs(std::string_view family, std::string_view release, std::string_view build,
                         std::string_view systemCpu, std::string_view appCpu);

    /// <summary>
    /// <paramref name="name"/> as MCO takes a player's name (its PlayerNamePolicy): trimmed, valid UTF-8 with no control
    /// characters, at most <see cref="NameMost"/> characters; or what's wrong with it, to show the player.
    /// </summary>
    std::expected<std::string, std::string> PlayerName(std::string_view name);

    /// <summary>
    /// <paramref name="username"/> as MCO's launcher hands it to the game (`-player`): its control characters (C0, DEL,
    /// C1) dropped, its first <see cref="MatchNameMost"/> characters; <see cref="MatchNameNone"/> when none are left.
    /// </summary>
    std::string MatchName(std::string_view username);
    inline constexpr size_t MatchNameMost = 40;
    inline constexpr std::string_view MatchNameNone = "MCO Player";

    /// <summary>The host's game's session for a match, as the launcher names it: "MCO " and its first 12 hex digits.</summary>
    std::string MatchSession(std::string_view sessionHex);

    /// <summary>A match's capacity as the host's game takes it (the launcher's: held to 2-6).</summary>
    int32_t MatchCapacity(int32_t capacity);

    /// <summary>Whether <paramref name="text"/> is <paramref name="digits"/> hex digits (either case).</summary>
    bool IsHex(std::string_view text, size_t digits);

    /// <summary>Whether two client ids are one (MCO compares them ignoring case).</summary>
    bool SameId(std::string_view one, std::string_view other);

    /// <summary>
    /// Port-only (Redux HD): the key our games service knows MCO session <paramref name="sessionHex"/>'s battle by, its
    /// first SessionKeyDigits characters in lowercase; none for a session MCO wouldn't name.
    /// </summary>
    std::optional<std::string> SessionKeyOf(std::string_view sessionHex);

    /// <summary>
    /// Port-only (Redux HD): the session key in a name MCO's launcher gives the game hosting a battle
    /// (LauncherSessionPrefix and the key, in either case); none for any other name.
    /// </summary>
    std::optional<std::string> LauncherSessionKey(std::string_view sessionName);

    /// <summary>
    /// <paramref name="text"/> from MCO (a room's name, its error) as it may be shown at a terminal: each control
    /// character (C0, DEL, C1: an escape sequence), text-direction control and byte that isn't UTF-8 as '?'.
    /// </summary>
    std::string Printable(std::string_view text);

    /// <summary>
    /// Port-only (Redux HD): an MCO room's name as it's drawn: <see cref="Printable"/>, an offensive one GAME and its
    /// number (MCNameFilter::GameName), and no more of it than a screen can show (<see cref="NameShownMost"/>). The room
    /// itself keeps MCO's, which MCO is asked for it by.
    /// </summary>
    std::string RoomShown(std::string_view name);

    /// <summary>
    /// <paramref name="error"/> as a line for the player: MCO's text, then its code, the HTTP status and how long to
    /// wait when there are ones (each <see cref="Printable"/>).
    /// </summary>
    std::string Describe(const MCError& error);

    /// <summary>MCO's two services, asked through the platform's transfer (one request at a time, on this thread).</summary>
    class MCService
    {
    public:
        MCService(MCHttpSource::MCGet& transfer, MCClient client);

        /// <summary>Signs in to the account (login).</summary>
        MCResult<MCSignIn> Login(std::string_view email, std::string_view password);

        /// <summary>
        /// Makes this device the account's (activate), taking it from another computer when
        /// <paramref name="takeOver"/> (that one's waiting room session ends); else another computer's has
        /// <see cref="ActiveDeviceCode"/>.
        /// </summary>
        /// <returns>The account's peer token.</returns>
        MCResult<std::string> Activate(std::string_view accountToken, bool takeOver);

        /// <summary>Whether an account may be made from here (creation_status: MCO allows three a device or address).</summary>
        MCResult<bool> CanCreate();

        /// <summary>
        /// Makes an account of <paramref name="guest"/>'s profile (create): the guest registered (its peer token), its
        /// name, the account's email and password. Activate it after, as a sign-in.
        /// </summary>
        MCResult<MCSignIn> Create(const MCPeer& guest, std::string_view username, std::string_view email,
                                  std::string_view password);

        /// <summary>
        /// The account a kept token is for, at a later start (session): its player, the token as given, held to the
        /// account <paramref name="clientId"/> it was kept for. Activate it after, as a sign-in.
        /// </summary>
        MCResult<MCSignIn> Resume(std::string_view accountToken, std::string_view clientId);

        /// <summary>
        /// SECURE PROFILE (secure): <paramref name="guest"/>'s profile (registered, its peer token) kept as an account
        /// with the email and password; the account as a sign-in's. Activate it after.
        /// </summary>
        MCResult<MCSignIn> Secure(const MCPeer& guest, std::string_view email, std::string_view password);

        /// <summary>Ends the account's session (logout): its token is no longer good.</summary>
        MCResult<void> Logout(std::string_view accountToken);

        /// <summary>
        /// Registers <paramref name="peer"/> in the lobby (register_peer), keeping the peer token the service gives
        /// (a guest's first). Port-only (Redux HD; SPEC-mco-hosting.md's "Seats"): leaving <paramref name="expected"/>,
        /// that seat named, which MCO leaves alone once the player's seat is another.
        /// </summary>
        MCResult<void> Register(MCPeer& peer, MCOptionalRef<const MCSeat> expected = std::nullopt);

        /// <summary>
        /// The lobby's rooms and players (lobby_poll, else get_rooms where the poll has none). Port-only (Redux HD): the
        /// rooms <paramref name="keep"/> takes (none given: every room), its first RoomsKept, so a room the game shows is
        /// never cut off by others listed before it.
        /// </summary>
        MCResult<MCLobby> Lobby(MCPeer& peer, const std::function<bool(const MCRoom&)>& keep = {});

        /// <summary>The build MCO's Redux rooms play (redux_stock_status), or none when it names none.</summary>
        MCResult<std::optional<std::string>> StockBuild(MCPeer& peer);

        /// <summary>
        /// Takes <paramref name="peer"/> out of the lobby (unregister_peer). Port-only (Redux HD): with its seat
        /// <paramref name="expected"/>, named as <see cref="Register"/> names it.
        /// </summary>
        MCResult<void> Unregister(MCPeer& peer, MCOptionalRef<const MCSeat> expected = std::nullopt);

        /// <summary>
        /// Joins <paramref name="room"/> (register_peer into it, READY as asked), saying the game plays its build with
        /// <paramref name="content"/> (our game data's fingerprint, which must be the room's).
        /// </summary>
        MCResult<MCSeat> JoinRoom(MCPeer& peer, const MCRoom& room, std::string_view password, std::string_view content,
                                  bool ready);

        /// <summary>
        /// Hosts a room named <paramref name="name"/> for <paramref name="maxPlayers"/>, playing <paramref name="build"/>
        /// (the stock build) with <paramref name="content"/>. Port-only (Redux HD): on <paramref name="engine"/> (an HD
        /// room's, its build an HD build).
        /// </summary>
        MCResult<MCSeat> HostRoom(MCPeer& peer, std::string_view name, int32_t maxPlayers, std::string_view password,
                                  std::string_view build, std::string_view content,
                                  std::string_view engine = ReduxEngine);

        /// <summary>
        /// The room as it is (room_poll), the seat's cursor carried on; while a match runs, its session and whether this
        /// player's game is in it (as MCO's launcher says, or the room drops the player). Port-only (Redux HD): the
        /// game in the match, <paramref name="relayRoundTrip"/> (its probe's) told as the player's ping, for MCO to
        /// show (none slower than a ping's most).
        /// </summary>
        MCResult<MCRoomState> RoomPoll(MCPeer& peer, MCSeat& seat, std::string_view matchSession = {},
                                       bool matchRunning = false,
                                       std::optional<MCMilliseconds> relayRoundTrip = std::nullopt,
                                       MCOptionalRef<const MCRoomPingReport> roomPing = std::nullopt);

        /// <summary>
        /// Says <paramref name="text"/> in the room <paramref name="peer"/> is in (send_message), with
        /// <paramref name="requestId"/>, by which MCO's copy of it comes back. Port-only (Redux HD): from the seat
        /// <paramref name="expected"/>, named as <see cref="Register"/> names it.
        /// </summary>
        MCResult<int64_t> SendMessage(MCPeer& peer, std::string_view text, std::string_view requestId,
                                      MCOptionalRef<const MCSeat> expected = std::nullopt);

        /// <summary>READY, or not (heartbeat).</summary>
        MCResult<void> SetReady(MCPeer& peer, MCSeat& seat, bool ready);

        /// <summary>
        /// The host's START (create_session): the match, for the room's build and content. Port-only (Redux HD): and
        /// its <paramref name="engine"/>.
        /// </summary>
        MCResult<MCMatch> CreateSession(MCPeer& peer, std::string_view build, std::string_view content,
                                        std::string_view engine = ReduxEngine);

        /// <summary>The host's game is hosting through the relay (publish_ready).</summary>
        MCResult<void> PublishReady(MCPeer& peer, std::string_view session);

        /// <summary>
        /// The host's match is over (close_session): one whose game came back says the room's <paramref name="build"/>
        /// and <paramref name="content"/>, as the launcher does; one called off before, none. Port-only (Redux HD):
        /// with the room's <paramref name="engine"/>; one cut short, <paramref name="interrupted"/>
        /// (session_interrupted, as MCO's launcher 4.0.6.9 says for its match history).
        /// </summary>
        MCResult<void> CloseSession(MCPeer& peer, std::string_view session, std::string_view build = {},
                                    std::string_view content = {}, std::string_view engine = ReduxEngine,
                                    bool interrupted = false);

        /// <summary>A guest's match that's gone from the relay (report_session_missing).</summary>
        MCResult<void> ReportSessionMissing(MCPeer& peer, std::string_view session);

        /// <summary>
        /// The match's ticket to its relay (redux_ticket), for the relay's <paramref name="epoch"/>, held to the match,
        /// the player and its role as the launcher holds it.
        /// </summary>
        MCResult<MCAdmission> Ticket(MCPeer& peer, const MCMatch& match, std::string_view epoch, bool host);

        /// <summary>
        /// Leaves the room for the lobby (register_peer into the Lobby). Port-only (Redux HD): the seat
        /// <paramref name="expected"/>, named as <see cref="Register"/> names it.
        /// </summary>
        MCResult<void> LeaveRoom(MCPeer& peer, MCOptionalRef<const MCSeat> expected = std::nullopt);

        /// <summary>
        /// Port-only (Redux HD; SPEC-mco-hosting.md): the host's room told its <paramref name="name"/>,
        /// <paramref name="description"/> and <paramref name="maxPlayers"/> (update_room, as the launcher's Edit Room
        /// sends them; its password left as it is, or, with <paramref name="password"/>, made that, as 4.0.6.9's Edit
        /// Room makes it).
        /// </summary>
        MCResult<void> UpdateRoom(MCPeer& peer, const MCSeat& seat, std::string_view name, std::string_view description,
                                  int32_t maxPlayers, std::optional<std::string_view> password = std::nullopt);

        /// <summary>The host takes the player <paramref name="clientId"/> out of its room (kick_peer).</summary>
        MCResult<void> KickPeer(MCPeer& peer, std::string_view clientId);

        /// <summary>The host hands its room to the player <paramref name="clientId"/> in it (transfer_host).</summary>
        MCResult<void> TransferHost(MCPeer& peer, std::string_view clientId);

        /// <summary>
        /// Port-only (Redux HD), as MCO's launcher 4.0.6.9: the host's answer to the host request
        /// <paramref name="requestId"/> in its room <paramref name="roomId"/> (respond_room_host): accepted, its asker
        /// made MCO's host of the room, or rejected.
        /// </summary>
        MCResult<void> RespondRoomHost(MCPeer& peer, std::string_view roomId, std::string_view requestId,
                                       bool accepted);

        /// <summary>
        /// Port-only (Redux HD), as MCO's launcher 4.0.6.9: a guest asks the room's host <paramref name="hostId"/> for
        /// <paramref name="roomId"/> (request_room_host). How long the request stays pending (its answer's expires_at,
        /// as the launcher takes it); the room's polls say how it went.
        /// </summary>
        MCResult<std::chrono::seconds> RequestRoomHost(MCPeer& peer, std::string_view roomId, std::string_view hostId);

    private:
        struct MCAnswer;

        /// <summary>A registration (register_peer) with <paramref name="extra"/>, its token kept and its player checked.</summary>
        MCResult<MCAnswer> RegisterWith(MCPeer& peer, const MCFields& extra);

        /// <summary>Asks the account service with <paramref name="body"/> (its JSON, its action in it).</summary>
        MCResult<MCAnswer> AskAccount(std::string body);

        /// <summary>
        /// Asks the lobby's service <paramref name="action"/> with <paramref name="extra"/>, as <paramref name="peer"/>
        /// (its identity fields first) when given; a lapsed peer token renewed once (recover_peer) and the question
        /// asked again.
        /// </summary>
        MCResult<MCAnswer> AskChat(std::string_view action, const MCFields& extra, MCOptionalRef<MCPeer> peer);

        MCResult<MCAnswer> AskChatOnce(std::string_view action, const MCFields& extra, MCOptionalRef<MCPeer> peer);

        /// <summary>Renews <paramref name="peer"/>'s lapsed token (recover_peer).</summary>
        MCResult<void> Recover(MCPeer& peer);

        /// <summary>
        /// Posts <paramref name="body"/>, wiped after; <paramref name="repeatable"/> for a question that changes nothing
        /// (MCHttpSource::MCPost::Repeatable).
        /// </summary>
        MCResult<MCAnswer> Post(const std::string& address, std::string_view contentType, std::string& body,
                                bool repeatable = false);

        MCHttpSource::MCGet& _Transfer;
        MCClient _Client;
    };
}
