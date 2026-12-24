#pragma once

// Original source: mcx\linkup\sessionmanager.cpp (and the inline getters of sessionmanager.h): the game's DirectPlay
// session layer. It enumerates connections (TCP/IP, IPX, modem, serial, lobby), hosts, lists and joins sessions, tracks
// the players and groups, runs a receive pass that sorts incoming messages into queues, and on top of DirectPlay
// implements guaranteed, ordered delivery (per-player send counters, verify lists, resends), latency measurement and
// server switching.
//
// Port: DirectPlay is the port's stand-in, MCDirectPlay (platform/MCDirectPlay.h), over TCP/UDP. It offers the TCP/IP
// and IPX connections only, so the modem, serial and lobby paths find nothing (as on a machine without them). The
// "receive thread" was never a thread: ProcessMessages calls ReceiveThread each frame. DPIDs are uint32_t.

#include "linkup/MCFidpNetworkProtocol.h"
#include "linkup/MCLinkupMessages.h"
#include "network/MCInternetPlace.h"

#include <algorithm>
#include <chrono>
#include <functional>

enum class MCServiceRefusal;
enum class MCHostLink : uint8_t;
class MCDirectPlay;
class MCInternetGame;
class MCLauncherSignIn;
struct MCServiceMcoGame;

namespace MCMcoBridge
{
    class MCLoopback;
}

namespace MCTelemetry
{
    enum class MCMatchRoute : uint8_t;
}

class MCFidpGroup;
class MCFidpMessage;
class MCFidpPlayer;
class MCFidpSession;

/// <summary>
/// Whether a DirectPlay lobby started the game (the session's start-up sets it from
/// <see cref="MCSessionManager::WasLaunchedFromLobby"/>). Lobby games take their player count from the session and
/// skip the pre-numbering message queues.
/// </summary>
extern bool LaunchedFromLobby;

/// <summary>
/// Command-line lobby launch arguments for hosting or joining a multiplayer session directly.
/// </summary>
struct MCLobbyLaunchArgs
{
    bool Active = false;
    bool IsHost = false;
    std::string Address;
    std::string PlayerName;
    std::string SessionName;
    int32_t MaxPlayers = 6;

    /// <summary>The players a host's room takes: <see cref="MaxPlayers"/>, within a match's.</summary>
    int32_t RoomPlayers() const
    {
        constexpr int32_t Fewest = 2;
        constexpr int32_t Most = 6;
        return std::clamp(MaxPlayers, Fewest, Most);
    }

    /// <summary>
    /// Port-only (the personal build): the start is a rejoin (-rejoin, from network/MCRejoinNote.h): a join that fails
    /// says why (the room gone, full or started).
    /// </summary>
    bool Rejoin = false;
    /// <summary>
    /// Port-only (Redux HD): a guest's start again into its room: the player it was there (-was, its id), for its join
    /// card (MCJoinCard), so the room takes it back as itself; 0 none.
    /// </summary>
    uint32_t WasPlayer = 0;
    /// <summary>
    /// Port-only (the personal build): the command line the lobby started the game with, whole (a restart into an
    /// update starts again with it: network/MCRejoinNote.h).
    /// </summary>
    std::string CommandLine;
    /// <summary>
    /// Port (Redux HD): an internet game (-internet): hosted on the service, or joined by its code (the Address),
    /// through network/MCInternetGame.
    /// </summary>
    bool Internet = false;
    /// <summary>
    /// Port (Redux HD): an internet game is public (-public): a host's listed and its links through relays only; a
    /// guest's links through relays only (it knew the game public: from the list, or a guest of it before).
    /// </summary>
    bool Public = false;
    /// <summary>
    /// Port (Redux HD): a host's internet game comes back to its place on the service (-place code token, from the
    /// rejoin note of a host restarting into an update): the same code, its guests joining it again.
    /// </summary>
    std::optional<MCInternetPlace> Place;
    /// <summary>
    /// Port (Redux HD): the room was one the menus opened (-menus, from the rejoin note): once the game is back in it, the
    /// game is the menus' again, its room's EXIT going back to the games rather than ending the game.
    /// </summary>
    bool FromMenus = false;
    /// <summary>
    /// Port-only (Redux HD): a host's internet game is a MechCommander Online match's (-mcomatch, from the rejoin note of
    /// a game its battle was left to): MCSessionManager::McoMatch once it's hosted again.
    /// </summary>
    bool McoMatch = false;
};

extern MCLobbyLaunchArgs LobbyLaunchArgs;

/// <summary>
/// Port-only (Redux HD; the workspace's SPEC-launcher-route.md): PREFS "FastestRoute", Preferences' NETWORK ROUTE: 1 has
/// a match joined from MCO's launcher played over our links when its host's game is on our games service too; 0 over the
/// launcher's own relay. This player's alone: the match's other games play over theirs.
/// </summary>
extern int GFastestRoute;

/// <summary>Port-only (the personal build): why a lobby's join found no room to join (rejoin's message says).</summary>
enum class MCRoomRefusal : uint8_t
{
    /// <summary>No room at the address (gone, or never there).</summary>
    Gone,
    /// <summary>The room is there, with every place taken.</summary>
    Full,
    /// <summary>The room is there, its match started (it takes no new players).</summary>
    Started,
    /// <summary>
    /// Port: the room's host refused this game at the door, as it lacks options the match plays
    /// (MCSessionManager::RefusalReason names them).
    /// </summary>
    Lacks,
    /// <summary>
    /// Port-only (Redux HD; SPEC-mco-hosting.md's "REMOVE"): the room's host removed this game a while ago, and it is
    /// kept out a while yet (MCInternetGame::KeptOut).
    /// </summary>
    Removed,
    /// <summary>Port-only (Redux HD), the games service's own: this game must update to play online.</summary>
    Update,
    /// <summary>Port-only (Redux HD), the games service's own: this copy is blocked from online games.</summary>
    Banned,
    /// <summary>Port-only (Redux HD), the games service's own: too many tries a while.</summary>
    TooManyTries,
    /// <summary>Port-only (Redux HD), the games service's own: too many players on the joiner's network are in games.</summary>
    Crowded,
    /// <summary>
    /// Port-only (Redux HD): the service or the room's host not reached (its link away, a dropped place), which trying
    /// again can clear.
    /// </summary>
    Unreached,
};

/// <summary>
/// Port-only (Redux HD): the one reading of an internet game's refusal by the games service (none: not reached) that
/// every way in takes: JOIN (MCGameJoin::RefuseFor), a lobby's join (MCSessionManager) and the automatic rejoin
/// (MCLobbyUpdate).
/// </summary>
MCRoomRefusal MCRoomRefusalOf(std::optional<MCServiceRefusal> refusal);

/// <summary>
/// Port-only (Redux HD): whether waiting doesn't clear <paramref name="refusal"/> (a match started, a removal's time, an
/// update, a block, too many tries, a crowded network, options lacking): the automatic rejoin stops at it, where a room
/// gone, full or not reached may come back within its wait.
/// </summary>
bool MCRefusalLasts(MCRoomRefusal refusal);

/// <summary>
/// Port-only (Redux HD): what every way in says of a refusal of the games service's own (an update, a block, too many
/// tries, a crowded network); none for the room's.
/// </summary>
std::optional<std::string_view> MCServiceOwnText(MCRoomRefusal refusal);

/// <summary>Port: what one try at joining the lobby's room came to (MCSessionManager::TryLobbyJoin).</summary>
enum class MCLobbyJoin : uint8_t
{
    /// <summary>In the room.</summary>
    Joined,
    /// <summary>No room to join there (yet): a lobby's start tries again.</summary>
    NoRoom,
    /// <summary>The room refused the join (MCSessionManager::LastRoomRefusal says why).</summary>
    Refused,
    /// <summary>
    /// Port-only (Redux HD), a try that doesn't wait for the host: the room's join under way, its host's answers
    /// awaited; the next try moves it along.
    /// </summary>
    Joining,
};

/// <summary>
/// The game's DirectPlay session. The MultiPlayer object owns it; the ABL debugger's console can make one of its own.
/// </summary>
class MCSessionManager
{
public:
    /// <summary>
    /// Port-only (Redux HD): how long, out of a battle, the next in line asks the games service for the game of a host its
    /// link to has ended; and how long a guest has, once the service has named the game's new host, for its link to that one
    /// through the relays (MCDirectPlay::SetRolloverReach).
    /// </summary>
    static constexpr std::chrono::milliseconds InternetRolloverWait{30000};
    /// <summary>
    /// Port-only (Redux HD): how long, in a battle and on its results, the next in line asks the games service for the game
    /// of a host its link to has ended (<see cref="InternetRolloverWait"/> elsewhere): the battle has no server
    /// meanwhile. A link takes 13 seconds at least to end by itself, and the service gives the game of a host whose computer
    /// has gone without a word once that has been silent for 20.
    /// </summary>
    static constexpr std::chrono::milliseconds InternetBattleAskFor{10000};
    /// <summary>
    /// Port-only (Redux HD): how long an internet game's new host keeps each guest's slot. One of 0.9.4 or before doesn't
    /// act on the service's word that the host has gone: its link to it ends up to 31 seconds later, and its way back
    /// begins then. The service tells a guest of the new host for as long (its SLOT_KEPT_MS, the workspace's
    /// tools/cloudflare/games/src/game.js): the two change together.
    /// </summary>
    static constexpr std::chrono::milliseconds InternetReturnWait{45000};

    /// <summary>
    /// Makes the session manager for application <paramref name="appGUID"/>: creates the DirectPlay object and
    /// enumerates the connections.
    /// </summary>
    explicit MCSessionManager(const _GUID& appGUID);
    /// <summary>Leaves the session and releases the DirectPlay object.</summary>
    ~MCSessionManager();

    MCSessionManager(const MCSessionManager&) = delete;
    MCSessionManager& operator=(const MCSessionManager&) = delete;

    /// <summary>Performance-counter ticks per millisecond.</summary>
    static uint32_t TicksPerMs();

    /// <summary>Leaves the session and releases the DirectPlay object.</summary>
    void DestroyDirectPlayInterface();

    // ---- connections, sessions, players, groups ----

    /// <summary>The group with id <paramref name="groupID"/>, or null.</summary>
    std::shared_ptr<MCFidpGroup> GetGroup(uint32_t groupID);
    /// <summary>The player with id <paramref name="playerID"/>, or null.</summary>
    std::shared_ptr<MCFidpPlayer> GetPlayer(uint32_t playerID);
    /// <summary>The player with number <paramref name="playerNumber"/>, or null.</summary>
    std::shared_ptr<MCFidpPlayer> GetPlayerNumber(int32_t playerNumber);
    /// <summary>The session hosted or joined (one of <see cref="Sessions"/>), or null.</summary>
    std::shared_ptr<MCFidpSession> CurrentSession() const { return _CurrentSession.lock(); }
    /// <summary>This machine's player (one of <see cref="Players"/>), or null.</summary>
    std::shared_ptr<MCFidpPlayer> MyPlayer() const { return _MyPlayer.lock(); }
    /// <summary>Hosts <paramref name="session"/> and creates this machine's player <paramref name="playerName"/>.</summary>
    /// <returns>0; -1 when DirectPlay refused the session; -2 when the player could not be created.</returns>
    int32_t HostSession(const MCFidpSession& session, std::string_view playerName);
    /// <summary>The enumerated session whose instance GUID is <paramref name="sessionGUID"/>, or null.</summary>
    std::shared_ptr<MCFidpSession> FindMatchingSession(const _GUID& sessionGUID);
    /// <summary>
    /// Joins the enumerated session <paramref name="sessionGUID"/> as <paramref name="playerName"/>, waiting for its
    /// host's answers (up to 5 s each).
    /// </summary>
    /// <returns>0, -1 when no such session, or the DirectPlay error.</returns>
    int32_t JoinSession(const _GUID& sessionGUID, std::string_view playerName);
    /// <summary>
    /// Port-only (Redux HD): what <see cref="BeginJoin"/> and <see cref="TendJoin"/> say while the join waits for its
    /// host's answers (DirectPlay's DPERR_CONNECTING).
    /// </summary>
    static constexpr int32_t JoinUnderWay = static_cast<int32_t>(0x88770212u);
    /// <summary>
    /// Port-only (Redux HD): starts joining the enumerated session <paramref name="sessionGUID"/> as
    /// <paramref name="playerName"/> as <see cref="JoinSession"/> does, without its waits for the host's answers, which
    /// held the game's frames (the menus' joins: LAN, INTERNET, MCO's matches): the join goes on as they come in, moved
    /// along by <see cref="TendJoin"/> each frame. A join under way already is called off first. The session is this
    /// machine's (<see cref="CurrentSession"/>) once its player is made.
    /// </summary>
    /// <returns><see cref="JoinUnderWay"/>, or at once what JoinSession returns.</returns>
    int32_t BeginJoin(const _GUID& sessionGUID, std::string_view playerName);
    /// <summary>Port-only (Redux HD): the join under way (<see cref="BeginJoin"/>) moved along.</summary>
    /// <returns>
    /// <see cref="JoinUnderWay"/> while its host's answers are awaited; then what JoinSession returns (-1 with no join
    /// under way).
    /// </returns>
    int32_t TendJoin();
    /// <summary>Port-only (Redux HD): whether a join is under way (<see cref="BeginJoin"/>).</summary>
    bool Joining() const { return _Join.has_value(); }
    /// <summary>
    /// Port-only (Redux HD): the join under way, if any, called off (CANCEL, or the session left): its link to the host
    /// closed, this machine as it was before the join.
    /// </summary>
    void CallOffJoin();
    /// <summary>Whether every player reported its latency, so a new server can be picked.</summary>
    bool ReadyToChooseServer() const;
    /// <summary>
    /// Whether player <paramref name="fromID"/> may run the session: the server, or a player of the session's host
    /// (who numbers the players and groups while players can still join).
    /// </summary>
    bool SpeaksForSession(uint32_t fromID) const;
    /// <summary>
    /// Port-only (Redux HD): the player whose machine holds the session, as DirectPlay marks it (0: none here): the room's
    /// host. The server (<see cref="ServerID"/>) runs the match, and an earlier build's host may have moved it (0.9.3's at
    /// START).
    /// </summary>
    uint32_t HubPlayer() const;
    /// <summary>
    /// Port-only (Redux HD), a new host: whether a player's machine is yet to come back to it after the rollover
    /// (MCDirectPlay::ComingBack): left meanwhile, the session is lost to that player.
    /// </summary>
    bool AnyComingBack() const;
    /// <summary>The host closes the session to new players.</summary>
    /// <returns>Whether it was locked (false when not hosting, or the session is another machine's).</returns>
    bool LockSession();
    /// <summary>
    /// Port-only (Redux HD; the workspace's SPEC-coop.md, "After the mission"): the host opens the session <see
    /// cref="LockSession"/> closed to new players again, its battle over: a launcher's co-op room going on in it.
    /// </summary>
    /// <returns>Whether it was opened (false when not hosting, or the session is another machine's).</returns>
    bool ReopenSession();
    /// <summary>
    /// Port fix (Redux HD): the match the session was locked for is over on this machine, its room up again in the same
    /// session: this machine holds it locked no more (a guest's launcher's game too, which took the host's lock for its
    /// own). The host opens it to new players itself (<see cref="ReopenSession"/>).
    /// </summary>
    void ForgetLock() { _SessionLocked = false; }
    /// <summary>
    /// Whether <paramref name="session"/>, this host's, is past its room (START's lock, the start itself, or closed by the
    /// host it came from): in battle to the service's list, which nobody who picks it could join.
    /// </summary>
    bool Started(const MCFidpSession& session) const;
    /// <summary>
    /// Closes this machine's player and the session, and recreates the DirectPlay object. Port-only (Redux HD): a host's
    /// session goes on under another machine (MCDirectPlay::Leave) while <see cref="HandsOn"/>, else it ends for
    /// everyone (MCDirectPlay::Close); <see cref="HandsOn"/> is set again for the next session.
    /// </summary>
    /// <returns>Whether a session was left.</returns>
    bool LeaveSession();
    /// <summary>
    /// Port-only (Redux HD), a guest: how its link to its internet game's host stands (MCDirectPlay::HostLink); Up with no
    /// session.
    /// </summary>
    MCHostLink HostLink() const;
    /// <summary>
    /// Port-only (Redux HD), a host in its room: whether another player's game has the room by now, as the games service
    /// says (this game's place there is gone): it took it over while this one's line and its socket there were both down.
    /// (It says the same of a game it ended itself, a host's unheard of for 5 minutes: nobody can come to that room any
    /// more either. A service out of reach says nothing, and the room stays.) Not once the match has started, which plays
    /// on over its links with whoever stayed.
    /// </summary>
    bool RoomTaken() const;

    /// <summary>
    /// Port-only (Redux HD), a host: its leave hands the session on (<see cref="HandsOn"/>) and a machine takes it over
    /// (MCDirectPlay::HasSuccessor).
    /// </summary>
    bool LeaveHandsOn() const;
    /// <summary>
    /// Port-only (SPEC-menus.md, "In the room"), a host whose room closes: it leaves its session at once, the room's
    /// goodbye (network/MCRoomEnd.h's RoomEnds, sent first) still to reach the players <paramref name="told"/>. The
    /// session's DirectPlay, and the internet game whose links it rides, are kept apart from any game, the process's,
    /// and pumped each frame (<see cref="PumpGoodbye"/>), the room shut to new players (off the LAN's searches and the
    /// service's list), until those players have left or <paramref name="wait"/> passes; then it ends as a host's leave
    /// that hands nothing on (MCDirectPlay::Close). It outlives this manager (a way back to the main menu drops the
    /// game). This manager has no session meanwhile: hosting, or a new connection or internet game while the goodbye
    /// rides one, ends the goodbye first, in this game or the next.
    /// </summary>
    void LeaveAfterGoodbye(std::vector<uint32_t> told, std::chrono::milliseconds wait);
    /// <summary>Port-only (Redux HD): whether a goodbye (<see cref="LeaveAfterGoodbye"/>) is under way.</summary>
    static bool SaysGoodbye();
    /// <summary>Port-only (Redux HD): whether a goodbye is under way, or the links its end closed are still held.</summary>
    static bool GoodbyeLingers();
    /// <summary>
    /// Port-only (Redux HD): moves the goodbye along (its links tended, what comes in dropped, the players gone noted;
    /// ended when due), then the links its end closed, each dropped once its joiners have closed theirs: every frame,
    /// with a game or none (MCGuiSystem::RunFrameCallbacks, PumpClosed). On the game's thread only.
    /// </summary>
    static void PumpGoodbye();
    /// <summary>
    /// Port-only (Redux HD), the game's end (network/MCRoomEnd.h's FinishGoodbye): the goodbye and the links its end
    /// closed pumped until they're done (each in its own time at most); an internet game's leaving waits up to
    /// <paramref name="internetWait"/> to reach the service.
    /// </summary>
    static void FinishGoodbye(std::chrono::milliseconds internetWait);
    /// <summary>
    /// Creates group <paramref name="groupName"/> with <paramref name="data"/> attached; DirectPlay puts its id in
    /// <paramref name="groupID"/>.
    /// </summary>
    void CreateGroup(uint32_t& groupID, std::string_view groupName, std::span<const uint8_t> data, uint32_t flags);
    /// <summary>Adds player <paramref name="playerID"/> (0 = this machine's player) to group <paramref name="groupID"/>.</summary>
    /// <returns>Whether the group exists (and the player was found or already in it).</returns>
    bool AddPlayerToGroup(uint32_t groupID, uint32_t playerID);
    /// <summary>Tells <paramref name="player"/> it is out of the game (the host drops a player).</summary>
    /// <returns>0, or -1 when the player has no number (or a removal is under way).</returns>
    int RemovePlayerFromGame(MCFidpPlayer& player);
    /// <summary>Removes player <paramref name="playerID"/> (0 = this machine's player) from group <paramref name="groupID"/>.</summary>
    /// <returns>Whether it was removed.</returns>
    bool RemovePlayerFromGroup(uint32_t groupID, uint32_t playerID);
    /// <summary>Initializes DirectPlay with the connection of kind <paramref name="type"/>.</summary>
    /// <returns>0 or an error.</returns>
    int32_t SetCurrentConnection(MCNetProtocol type);
    /// <summary>Initializes an IPX connection.</summary>
    void ConnectIpx();
    /// <summary>Initializes a TCP/IP connection to <paramref name="ipAddress"/> ("" = search the LAN).</summary>
    void ConnectTcp(std::string_view ipAddress);
    /// <summary>
    /// Port-only (Redux HD): the address of the last TCP/IP connection chosen (<see cref="ConnectTcp"/>): a host's
    /// port, where its next room is hosted again (network/MCRoomEnd.h's REMATCH).
    /// </summary>
    const std::string& TcpAddress() const { return _TcpAddress; }
    /// <summary>Initializes a modem connection dialing <paramref name="phoneNumber"/> on <paramref name="modemName"/>.</summary>
    int32_t ConnectModem(std::string_view phoneNumber, std::string_view modemName);
    /// <summary>Initializes a serial connection with the given port settings.</summary>
    int32_t ConnectComPort(uint32_t port, uint32_t baudRate, uint32_t stopBits, uint32_t parity, uint32_t flowControl);
    /// <summary>Enumerates the modems.</summary>
    /// <returns>Whether the modem connection could be looked at.</returns>
    bool FindModems();
    /// <summary>Modem <paramref name="index"/>'s name, or none.</summary>
    std::optional<std::string> GetModemName(int32_t index) const;
    /// <summary>Whether the game was started by a DirectPlay lobby.</summary>
    static bool WasLaunchedFromLobby();
    /// <summary>
    /// Port-only (Redux HD): whether a launcher's join to <paramref name="address"/> ("host" or "host:port"; empty, as
    /// the launcher's default, 127.0.0.1) reaches its host through this computer's own loopback: through the launcher's
    /// relay here (MechCommander Online's), which the session's other machines can't reach this one through, so it
    /// never takes the session over (MCDirectPlay::NeverTakeOver).
    /// </summary>
    static bool JoinsThroughThisComputer(std::string_view address);
    /// <summary>
    /// Port-only (Redux HD): how this game, a guest's, reaches its host, for its match's report: over an internet game's
    /// link, or by the last TCP/IP connection's address, one on this computer being a launcher's relay's (or, for MCO's
    /// matches joined from the menus, our bridge to it). Asks nothing of the network.
    /// </summary>
    MCTelemetry::MCMatchRoute RouteToHost() const;
    /// <summary>
    /// Connects the session the lobby launched the game for, calling <paramref name="showStatus"/> while waiting and
    /// <paramref name="hideStatus"/> after.
    /// </summary>
    /// <returns>0 when connected; 0x8877042e (DPERR_NOTLOBBIED) when the game was not lobby-launched.</returns>
    uint32_t SetupLobbyConnection(const std::function<void()>& showStatus, const std::function<void()>& hideStatus);
    /// <summary>
    /// Port: one try at joining the lobby's room (<see cref="LobbyLaunchArgs"/>' session at its address, or the first
    /// there) as <paramref name="playerName"/>, on the connection made to it (ConnectTcp). Port-only (Redux HD): a try
    /// that doesn't <paramref name="waitForHost"/> (a wait over the menus, tried each frame) doesn't wait for the host's
    /// answers to its join (<see cref="BeginJoin"/>), which held the frames: the tries after it move the join along.
    /// </summary>
    /// <returns>
    /// Joined, no room to join found (yet), the room refused it (<see cref="LastRoomRefusal"/>), or (not waiting) the
    /// join under way.
    /// </returns>
    MCLobbyJoin TryLobbyJoin(std::string_view playerName, bool waitForHost = true);
    /// <summary>
    /// Port-only (the personal build): why the lobby's room can't be joined now: it isn't at the address, or it is,
    /// full or started (listed whatever its state, the session's name as <see cref="TryLobbyJoin"/> picks it). Port-only
    /// (Redux HD): asked over the menus (not <paramref name="waitForAnswers"/>), by what answered the searches so far.
    /// </summary>
    MCRoomRefusal LobbyRoomRefusal(bool waitForAnswers = true);

    /// <summary>
    /// Port: why the host refused this machine's last join at the door (the options its game lacks, as the host names
    /// them), kept past the stand-in's reset; empty when it didn't, or gave no reason.
    /// </summary>
    std::string RefusalReason() const;
    /// <summary>Port-only (the personal build): opens the hosted session to new players again, or closes it (rejoins).</summary>
    void AdmitNewPlayers(bool admit);
    /// <summary>
    /// Port-only (Redux HD): how many players are in the session as DirectPlay counts them for its limit: one who came in
    /// this frame too, before <see cref="Players"/> has heard of them.
    /// </summary>
    int32_t PlayersIn() const;
    /// <summary>
    /// Port-only (Redux HD; the workspace's SPEC-coop.md, "The room and the door"): the hosted session takes at most
    /// <paramref name="most"/> players from now on, those in counted; with more in already it stays as it is. Whether it
    /// does (logged when not).
    /// </summary>
    bool LimitPlayers(int32_t most);
    /// <summary>
    /// Port-only (the personal build): whether the host has locked this session (<see cref="LockSession"/>, as its first
    /// match started). Before that its room takes players until START.
    /// </summary>
    [[nodiscard]] bool SessionLocked() const { return _SessionLocked; }
    /// <summary>The free messages a session begins with (1998's 900).</summary>
    static constexpr size_t MessagesKeptFree = 900;
    /// <summary>How many messages are free now.</summary>
    size_t FreeMessages();
    /// <summary>
    /// Re-enumerates the sessions of this game on the current connection: those that answered within a moment, or (not
    /// <paramref name="waitForAnswers"/>, a search repeated every few seconds) those that answered by now, the answers to
    /// this search listed by the next.
    /// </summary>
    /// <returns>The sessions listed, or none without DirectPlay.</returns>
    std::optional<std::vector<std::shared_ptr<MCFidpSession>>> GetSessions(bool waitForAnswers = true);
    /// <summary>
    /// The players of the current session (enumerated first when this machine has no player yet: those of the listed
    /// <paramref name="session"/>, or of the session joined when null).
    /// </summary>
    const std::vector<std::shared_ptr<MCFidpPlayer>>& GetPlayers(std::shared_ptr<MCFidpSession> session);
    /// <summary>
    /// Port-only (Redux HD): the session's players but this machine's, with a number or not yet (each caller asks more of
    /// them as it needs); and their ids.
    /// </summary>
    std::vector<std::shared_ptr<MCFidpPlayer>> OtherPlayers();
    std::vector<uint32_t> OtherIds();
    /// <summary>
    /// The groups of the current session (enumerated first: those of the listed <paramref name="session"/>, or of the
    /// session joined when null).
    /// </summary>
    const std::vector<std::shared_ptr<MCFidpGroup>>& GetGroups(std::shared_ptr<MCFidpSession> session);
    /// <summary>Dials the modem connection.</summary>
    int32_t Dial();
    /// <summary>Hangs up a dial in progress.</summary>
    void CancelDialing();
    /// <summary>Whether TCP/IP is installed (checked once).</summary>
    bool IsTcpAvailable();
    /// <summary>Whether IPX is installed (checked once).</summary>
    bool IsIpxAvailable();
    /// <summary>Whether a modem is installed (looked for on every call, as the original did).</summary>
    bool IsModemAvailable();

    // ---- internet games ----

    /// <summary>
    /// Port (Redux HD): begins an internet game on the game's network, ending any before: hosted on the service (a
    /// public one listed, its links relayed) or joined by <paramref name="code"/> (a game known public, its links
    /// relayed whatever the service says). It moves along with <see cref="MCInternetGame::Update"/> (the INTERNET
    /// screen's timer). False when this game has no internet games. A host with <paramref name="place"/> comes back to
    /// the place it left (a restart into an update). Port-only (Redux HD): a host with <paramref name="mcoSession"/> hosts
    /// that MCO session's battle (MCInternetGame::Host), listed nowhere.
    /// </summary>
    bool BeginInternet(bool host, std::string_view code, bool isPublic, std::optional<MCInternetPlace> place = {},
                       std::string_view mcoSession = {}, uint16_t mcoPort = 0);
    /// <summary>
    /// Port-only (Redux HD; SPEC-mco-hosting.md's "Our network in an MCO host's battles"): this game is MCO's launcher's,
    /// hosting a session's battle on our games service too (its port on this computer kept for MCO's helper).
    /// </summary>
    bool HostsMcoBattle() const;
    /// <summary>
    /// Port (Redux HD): ends the internet game, if any, once DirectPlay has let go of its links, waiting up to
    /// <paramref name="wait"/> for its leaving to reach the service (a quitting game's, which the process's end cuts off).
    /// </summary>
    void EndInternet(std::chrono::milliseconds wait = {});
    /// <summary>Port (Redux HD): the code of the internet game this machine hosts, once the service gave it.</summary>
    std::optional<std::string> HostedInternetCode() const;

    // ---- the per-frame pump ----

    /// <summary>
    /// The per-frame pump: pings when due, receives, resends unverified messages and processes the system and
    /// application queues. Port-only (Redux HD): the session's end goes behind both, where it was the first of them: what its
    /// host said last came before it, and can come in the same pass.
    /// </summary>
    void ProcessMessages();
    /// <summary>
    /// Port-only (Redux HD, H010): the pump while the system holds the window and no frame runs: the links are kept up,
    /// and what comes is received, verified and queued, however much of it. What it does to the game waits for the next
    /// frame's <see cref="ProcessMessages"/>, which acts on it as the frames held would have: a pass's system messages,
    /// then its application messages, then the next pass's. The session's end, behind its pass's others, ends it.
    /// </summary>
    void HoldMessages();

    /// <summary>
    /// Port-only (Redux HD): pumps the closed sessions whose joiners' links are still open (DestroyDirectPlayInterface),
    /// dropping each once they've closed, and a host's goodbye (<see cref="PumpGoodbye"/>): every frame, in or out of a
    /// session (MCGuiSystem::Run, ProcessMessages).
    /// </summary>
    void PumpClosed();
    /// <summary>Port-only (Redux HD): whether a closed session's joiners' links are still held open (PumpClosed).</summary>
    bool KeepsClosedLinks() const;
    /// <summary>Handles the queued DirectPlay system messages.</summary>
    /// <returns>How many were handled, -1 when the session was lost, or left on one of them.</returns>
    int ProcessSystemMessages();
    /// <summary>Handles the queued application messages, then each player's in-order guaranteed ones.</summary>
    /// <returns>How many were queued, -1 when this machine was removed from the game, or left it on one of
    /// them.</returns>
    int ProcessApplicationMessages();
    /// <summary>The receive pass: sorts every received message into its queue, then sends the verifies.</summary>
    int ReceiveThread();
    /// <summary>Resends every player's overdue unverified messages.</summary>
    void UpdateGuaranteedMessages();
    /// <summary>Port-only: sends <paramref name="player"/> what waits for it (<see cref="SendInTurn"/>) while it has room.</summary>
    void SendWaiting(MCFidpPlayer& player);
    /// <summary>
    /// Port-only (Redux HD): whether the next message to <paramref name="player"/> waits its turn: others wait for it
    /// already, or it's yet to come back to this machine, the session's new host, with all the room it has taken. It
    /// comes back up to InternetReturnWait later, and a battle's messages pass the 128 it's removed at within 20 s.
    /// </summary>
    bool WaitsInTurn(MCFidpPlayer& player) const;
    /// <summary>Port-only: the player removed from the game, what waits for it dropped, saying <paramref name="why"/>.</summary>
    void GiveUpOn(MCFidpPlayer& player, std::string_view why);
    /// <summary>Port-only: numbers (when <paramref name="firstSend"/>) and sends a guaranteed message at once, past any that wait.</summary>
    void SendGuaranteedNow(MCFidpPlayer& player, std::span<uint8_t> message, bool firstSend);

    // ---- sending ----

    /// <summary>The host starts the game: tells everyone.</summary>
    void StartGame();
    /// <summary>Sends the ping message (the host: with the other players by latency).</summary>
    void SendPing();
    /// <summary>
    /// Sends the guaranteed <paramref name="message"/> to every member of group <paramref name="groupID"/> (0 =
    /// everyone), or queues it until this machine has a player number.
    /// </summary>
    /// <remarks>
    /// The sends of guaranteed messages set the delivery flags and the send counters in <paramref name="message"/>
    /// itself, as the original's did.
    /// </remarks>
    void SendMessageToGroup(uint32_t groupID, std::span<uint8_t> message);
    /// <summary>The players of group <paramref name="groupID"/> (null for an id the session doesn't know).</summary>
    std::vector<std::shared_ptr<MCFidpPlayer>> GetPlayerListForGroup(uint32_t groupID);
    /// <summary>The mean of the other players' average latencies (0 alone).</summary>
    uint32_t TallyLatencies();
    /// <summary>
    /// Port-only (Redux HD): the most of this machine's guaranteed messages one other player in the game has unverified
    /// (from its oldest on) or waiting for it (<see cref="SendInTurn"/>); 0 alone.
    /// </summary>
    int32_t MostUnverified() const;
    /// <summary>Reports this machine's average latency to the server.</summary>
    void SendLatencyInfo();
    /// <summary>
    /// The host hands the server role to the player with the most memory (1998's, as a match started; the game asks for it
    /// no more: MCMPMessageType::Latency's handler).
    /// </summary>
    void SwitchServers();
    /// <summary>
    /// Sends the guaranteed <paramref name="message"/> to player <paramref name="playerID"/>: numbers it (when
    /// <paramref name="firstSend"/>), sends it and queues it for verification.
    /// </summary>
    void SendMessageToPlayerGuaranteed(uint32_t playerID, std::span<uint8_t> message, bool firstSend);
    /// <summary>Sends the guaranteed <paramref name="message"/> to the server.</summary>
    void SendMessageToServerGuaranteed(std::span<uint8_t> message);
    /// <summary>
    /// Port-only (Redux HD; the workspace's SPEC-coop.md, "Seats and the save"): the most of this machine's guaranteed
    /// messages a player may hold unverified when the next one waiting for it goes. 1998's linkup removes a player
    /// holding more than 127, and a late campaign's save passed that in one frame: 450 bytes a piece, a three-seat save
    /// passes 128 pieces at about nine 'Mechs a seat more than START0 deals. A quarter of the window is left for the
    /// game's own messages. The fan co-op fork (bertbargo1-YES's MechCommanderCoop) found it.
    /// </summary>
    static constexpr int32_t RoomInTurn = 96;
    /// <summary>
    /// Port-only: how long a player messages wait for may verify none before it's removed from the game (its game gone
    /// still, or its link): long past a load's or a dragged window's pause, as no one waits on it but the messages.
    /// </summary>
    static constexpr uint64_t DefaultStallPatienceMs = 30000;
    /// <summary>
    /// Port-only: the most messages that may wait for one player (about 2 MB of a co-op image's pieces: several of a
    /// late campaign's saves): one that answers just often enough to stay, while more is sent it than it takes, is
    /// removed from the game past it, so its line can't grow without end.
    /// </summary>
    static constexpr size_t MostWaiting = 4096;
    /// <summary>Port-only: the patience used, <see cref="DefaultStallPatienceMs"/> but in tests.</summary>
    uint64_t StallPatienceMs = DefaultStallPatienceMs;
    /// <summary>
    /// Port-only (Redux HD; the workspace's SPEC-coop.md, "Seats and the save"): sends the guaranteed
    /// <paramref name="messages"/> to player <paramref name="playerID"/> over as many frames as it takes, each once the
    /// player holds fewer than <see cref="RoomInTurn"/> unverified, without waiting here. Every guaranteed message sent
    /// the player after them, alone or to a group, goes after them, so it gets all in the order they were sent; the
    /// others get theirs at once. One that verifies nothing for <see cref="StallPatienceMs"/> is removed from the game
    /// (logged), as is one with more than <see cref="MostWaiting"/> waiting; one that
    /// leaves takes what waits for it along.
    /// </summary>
    void SendInTurn(uint32_t playerID, const std::vector<std::vector<uint8_t>>& messages);
    /// <summary>Sends the plain <paramref name="message"/> to everyone.</summary>
    void BroadcastMessage(std::span<const uint8_t> message);
    /// <summary>
    /// Sends the plain <paramref name="message"/> to the server (queued, its group flag cleared, until this machine has
    /// a player number).
    /// </summary>
    void SendMessageToServer(std::span<uint8_t> message);
    /// <summary>
    /// Sends <paramref name="message"/> to <paramref name="toID"/> through DirectPlay (at most 0x200 bytes). Port-only
    /// (tests): unless SendFault loses or holds it.
    /// </summary>
    /// <remarks>The original's <c>SendMessage</c> (renamed <c>SendMessageA</c> by windows.h).</remarks>
    int32_t SendPlainMessage(uint32_t toID, std::span<const uint8_t> message);

    /// <summary>Port-only (tests): what becomes of a message this game sends through DirectPlay.</summary>
    struct MCSendFault
    {
        bool Lost = false;
        /// <summary>How long it's held before it goes, in milliseconds (later messages may pass it).</summary>
        uint32_t LateMs = 0;
    };

    /// <summary>
    /// Port-only (tests: co-op's drift under loss and lateness, the workspace's SPEC-coop.md): each message's fault as
    /// this game sends it through DirectPlay, every one (guaranteed messages, their verifies and resends too); none
    /// sends each at once, as a game always does.
    /// </summary>
    std::function<MCSendFault(uint32_t toID, std::span<const uint8_t> message)> SendFault;
    /// <summary>Sends <paramref name="msg"/> the way its header says (group, guaranteed or plain).</summary>
    void SendMessageFromInfo(MCFidpMessage& msg);
    /// <summary>
    /// The latency statistics line (null outside a session), drawn in a 1998 font: its names in the game fonts' characters
    /// (MCFontGlyphs::TextOf).
    /// </summary>
    std::optional<std::string> GetStats();

    /// <summary>The connections DirectPlay offers.</summary>
    std::vector<std::unique_ptr<MCFidpNetworkProtocol>> Connections;
    /// <summary>The enumerated (and hosted) sessions.</summary>
    std::vector<std::shared_ptr<MCFidpSession>> Sessions;
    /// <summary>The players of the current session.</summary>
    std::vector<std::shared_ptr<MCFidpPlayer>> Players;
    /// <summary>The groups of the current session.</summary>
    std::vector<std::shared_ptr<MCFidpGroup>> Groups;
    /// <summary>
    /// DirectPlay system messages waiting for the game thread. This session's, as those below: each starts with none
    /// (PlayerCreated).
    /// </summary>
    std::deque<std::shared_ptr<MCFidpMessage>> SystemMessages;
    /// <summary>Application messages waiting for the game thread.</summary>
    std::deque<std::shared_ptr<MCFidpMessage>> ApplicationMessages;
    /// <summary>
    /// Port-only (Redux HD, H010): what came while the window was held (<see cref="HoldMessages"/>), system and
    /// application messages in the order to act on them; and the session's end, behind its pass's. Gone as the session is
    /// left (ForgetSession).
    /// </summary>
    std::deque<std::shared_ptr<MCFidpMessage>> HeldInOrder;
    /// <summary>
    /// Guaranteed messages received before this machine had a player number (it can't read their send counts yet);
    /// handled once the server's player numbers arrive. This session's: each starts with none (PlayerCreated).
    /// </summary>
    std::deque<std::shared_ptr<MCFidpMessage>> PreIDReceivedMessages;
    /// <summary>
    /// Group messages sent before this machine had a player number, in this session: each starts with none (PlayerCreated).
    /// </summary>
    std::deque<std::shared_ptr<MCFidpMessage>> PreIDGroupMessages;
    /// <summary>Server messages sent before this machine had a player number, as the group's.</summary>
    std::deque<std::shared_ptr<MCFidpMessage>> PreIDServerMessages;
    /// <summary>The kind of the current connection.</summary>
    MCNetProtocol CurrentConnection = MCNetProtocol::None;
    /// <summary>
    /// Port-only (Redux HD): the connection is to MechCommander Online's match, through its bridge on this computer
    /// (network/MCGamesList's MCO join, SPEC-mco-rooms.md) or over our links, from its room or by its host's code
    /// (<see cref="SearchAtHostPort"/>): its end goes back to INTERNET, MCO's room there unless it has gone (the player
    /// taken out mid-match). Each new connection clears it.
    /// </summary>
    bool McoMatch = false;
    /// <summary>This machine's player's DPID (0 when none).</summary>
    uint32_t MyPlayerID = 0;
    /// <summary>The server's DPID.</summary>
    uint32_t ServerID = 0;
    /// <summary>Whether this machine is the server (host).</summary>
    bool IsHost = false;
    /// <summary>
    /// Set once the game started (the session is locked, or the host said so); port-only (Redux HD): cleared as a
    /// session is hosted or joined, so a rematch's room isn't listed in its last match's battle.
    /// </summary>
    bool GameStarted = false;
    /// <summary>Port-only (the personal build): why the last lobby join that failed found no room (SetupLobbyConnection).</summary>
    MCRoomRefusal LastRoomRefusal = MCRoomRefusal::Gone;
    /// <summary>
    /// Port-only (Redux HD): with <see cref="LastRoomRefusal"/> Removed, the seconds the games service said this game is
    /// kept out yet (MCInternetGame::KeptOut), kept past the internet game's end for the rejoin's line.
    /// </summary>
    std::optional<std::chrono::seconds> LastKeptOut;
    /// <summary>
    /// Port: what this machine's player carries as it is created (its data): the game's join card
    /// (MCMultiPlayer::Start), which a host checks at the door.
    /// </summary>
    std::vector<uint8_t> PlayerData;
    /// <summary>
    /// Port: the game's say, as host, on each player joining (an MCDirectPlay::Admission: its name, data and its
    /// machine's IPv4 address), set on the stand-in as a session is hosted; none: every player comes in.
    /// </summary>
    std::function<std::optional<std::string>(std::string_view name, std::span<const uint8_t> data, uint32_t ip)>
        Admission;
    /// <summary>
    /// Port-only (Redux HD), the host: the session's name a joiner from an IPv4 address is told (an
    /// MCDirectPlay::JoinName), set on the stand-in with <see cref="Admission"/>; none: the session's own.
    /// </summary>
    std::function<std::optional<std::string>(uint32_t ip)> JoinName;
    /// <summary>Whether this machine's player has a player number (set at once on the host).</summary>
    bool HasPlayerNumber = false;
    /// <summary>Guards the player list and the outgoing queues.</summary>
    std::recursive_mutex CriticalSection;

    /// <summary>Port-only (tests): a message SendFault held, and when it goes (the performance counter's).</summary>
    struct MCHeldSend
    {
        uint64_t Due = 0;
        uint32_t ToID = 0;
        std::vector<uint8_t> Bytes;
    };

    /// <summary>Port-only (tests): the messages SendFault held, in the order sent.</summary>
    std::vector<MCHeldSend> _HeldSends;
    /// <summary>Port-only (tests): sends the held messages that are due.</summary>
    void SendHeldMessages();
    /// <summary>The game's handler of application messages (MultiPlayerApplicationCallback).</summary>
    std::function<void(MCFidpMessage& msg)> ApplicationCallback;
    /// <summary>The game's handler of system messages (player created/destroyed, added to group, session lost).</summary>
    std::function<void(MCFidpMessage& msg)> SystemCallback;
    /// <summary>The DirectPlay object (the port's stand-in).</summary>
    std::unique_ptr<MCDirectPlay> DirectPlay;
    /// <summary>
    /// Port (Redux HD): this machine's internet game while it hosts or joins one (network/MCInternetGame): its links
    /// stand in for the system's sockets under DirectPlay. Leaving the session ends it.
    /// </summary>
    std::unique_ptr<MCInternetGame> Internet;
    /// <summary>
    /// Port-only (Redux HD): an MCO battle's host's port on this computer for MCO's helper, while the battle is hosted on
    /// our games service too (<see cref="HostMcoBattleToo"/>); it ends with the internet game.
    /// </summary>
    std::unique_ptr<MCMcoBridge::MCLoopback> McoLoopback;
    /// <summary>
    /// Port-only (Redux HD; the workspace's SPEC-launcher-route.md): a launcher's guest's sign-in to its match over MCO's
    /// relay, while the game plays over our links; it ends with the internet game.
    /// </summary>
    std::unique_ptr<MCLauncherSignIn> LauncherSignIn;
    /// <summary>The <see cref="MCNetProtocol"/> bits of the connections found.</summary>
    uint32_t AvailableProtocols = 0;
    /// <summary>
    /// Port-only (Redux HD): whether this game's leave hands its session on (while its room or battle goes on), or ends
    /// it for everyone (a battle ended, its results up: the original's session ends with each battle). Set again by
    /// each leave.
    /// </summary>
    bool HandsOn = true;
    /// <summary>Player numbers 0-5 sorted by latency (the server's ping; reset to 0-5 by LeaveSession).</summary>
    std::array<int32_t, MaxLinkupPlayers> PlayersByLatency{0, 1, 2, 3, 4, 5};

private:
    /// <summary>Port-only (Redux HD): a join under way (BeginJoin).</summary>
    struct MCJoining
    {
        /// <summary>The session being joined (this machine's once its player is made).</summary>
        std::shared_ptr<MCFidpSession> Session;
        std::string PlayerName;
        /// <summary>DirectPlay has joined the session: this machine's player is asked for.</summary>
        bool Opened = false;
    };

    /// <summary>Port-only (Redux HD): closed sessions' DirectPlay objects whose joiners' links linger (PumpClosed).</summary>
    std::vector<std::unique_ptr<MCDirectPlay>> _Closed;
    /// <summary>Port-only (Redux HD): the join under way (BeginJoin), if any.</summary>
    std::optional<MCJoining> _Join;

    /// <summary>
    /// Port-only (Redux HD): the join under way ended with DirectPlay's <paramref name="result"/>: joined, this machine's
    /// player <paramref name="playerID"/> (its session this machine's), or refused as JoinSession's is; JoinSession's
    /// result.
    /// </summary>
    int32_t EndJoin(uint32_t result, uint32_t playerID);
    /// <summary>This machine's player made (<see cref="MyPlayerID"/>): its messages, its number on the host, the session's players and groups read.</summary>
    void PlayerCreated();

    /// <summary>The closed sessions' links pumped, each dropped once its joiners have closed theirs.</summary>
    void PumpClosedLinks();
    /// <summary>This machine's session and player forgotten, as a leave does; whether it had them.</summary>
    bool ForgetSession();
    /// <summary>
    /// Port (Redux HD): the lobby's internet game started (LobbyLaunchArgs.Internet): hosted on the service, or this
    /// game's link to the host open, waiting as the lobby's join does; DP_OK, or why not.
    /// </summary>
    uint32_t StartLobbyInternetGame();
    /// <summary>
    /// Port-only (Redux HD; SPEC-mco-hosting.md's "Our network in an MCO host's battles"): an internet game's guest whose
    /// host's game has the port MCO's launcher gave it (the service says it as the guest joins by the code, however it
    /// came by it) looks for it there: that host never listens on the game's own. The match is MCO's, as one joined from
    /// MCO's room is (<see cref="McoMatch"/>). Before each search: every connection starts at the game's own port.
    /// </summary>
    void SearchAtHostPort();
    /// <summary>
    /// Port-only (Redux HD; SPEC-mco-hosting.md's "Our network in an MCO host's battles"): MCO's launcher's game hosting
    /// MCO session <paramref name="mcoSession"/>'s battle on <paramref name="port"/> hosts it on our games service too,
    /// unlisted, the port on this computer kept for MCO's helper (MCMcoBridge::MCLoopback). False, the internet game
    /// ended, when the service didn't take it in time (the battle hosted on this computer alone, as before).
    /// </summary>
    bool HostMcoBattleToo(std::string_view mcoSession, uint16_t port);
    /// <summary>What came of trying a launcher's match over our links.</summary>
    enum class MCOurRoute : uint8_t
    {
        /// <summary>No session answers at the launcher's address yet: asked again.</summary>
        NoRoomYet,
        /// <summary>Not to be had: the match is joined over the launcher's relay.</summary>
        None,
        Joined,
        /// <summary>The player's Escape, or the window closed.</summary>
        CalledOff,
    };

    /// <summary>
    /// Port-only (Redux HD; the workspace's SPEC-launcher-route.md): a guest's game started by MCO's launcher at
    /// <paramref name="launcherAddress"/> looks for its match on our games service, by the name its host's session has
    /// there, and, when our links reach the host sooner than the launcher's relay, joins it over them and signs in over
    /// that relay. Left as it was, for the join at the launcher's address, unless it's joined.
    /// </summary>
    MCOurRoute TryOurRoute(std::string_view launcherAddress, std::string_view playerName);
    /// <summary>
    /// TryOurRoute's join of <paramref name="session"/> in <paramref name="game"/> on our games service, once it's timed
    /// sooner there than at the launcher's <paramref name="helperPort"/>.
    /// </summary>
    MCOurRoute JoinOverOurs(const MCServiceMcoGame& game, uint16_t helperPort, const _GUID& session,
                            std::string_view playerName);
    /// <summary>
    /// JoinOverOurs's timing, our link open: Joined when the host's game is sooner over it, in
    /// <paramref name="ours"/>, than at the launcher's <paramref name="helperPort"/> by enough to feel; else None, or
    /// CalledOff.
    /// </summary>
    MCOurRoute TimeRoutes(const MCServiceMcoGame& ours, uint16_t helperPort);
    /// <summary>
    /// TryOurRoute's sign-in, once joined: <see cref="LauncherSignIn"/>, waited for. False when the window closed
    /// meanwhile, the internet game ended.
    /// </summary>
    bool SignInToLauncher(uint16_t helperPort, const DPSESSIONDESC2& session);
    /// <summary>Port (Redux HD): the internet game moved along, and a host's room said to the service.</summary>
    void TendInternet();
    /// <summary>Creates the DirectPlay object if needed and enumerates the connections.</summary>
    void CreateDirectPlayInterface();
    /// <summary>Whether <paramref name="player"/> is this machine's player.</summary>
    bool IsMyPlayer(const MCFidpPlayer& player) const;
    /// <summary>Clears <paramref name="msg"/> and returns it to the free queue.</summary>
    void AddMessageToEmptyQueue(std::shared_ptr<MCFidpMessage> msg);
    /// <summary>Takes a message from the free queue (a new one when the queue is empty).</summary>
    std::shared_ptr<MCFidpMessage> GetMessageFromEmptyQueue();
    /// <summary>Takes a message from the free queue and fills it with <paramref name="message"/>, for <paramref name="toID"/>.</summary>
    std::shared_ptr<MCFidpMessage> CopyToFreeMessage(std::span<const uint8_t> message, uint32_t toID);
    /// <summary>Rebuilds <see cref="Connections"/> from DirectPlay's EnumConnections.</summary>
    void EnumerateConnections();
    /// <summary>The kind of a service provider, adding it to the available set.</summary>
    MCNetProtocol ConnectionType(const _GUID& guid);
    /// <summary>EnumConnections callback: adds a connection.</summary>
    void AddConnection(const _GUID& serviceProvider, std::span<const uint8_t> connection, const DPNAME& name);
    /// <summary>EnumSessions callback: adds a session not already current.</summary>
    void AddSession(const DPSESSIONDESC2& desc);
    /// <summary>The EnumSessions callback: adds each session (see <see cref="AddSession"/>) until the timeout.</summary>
    MCEnumSessionsCallback SessionAdder();
    /// <summary>EnumPlayers callback: adds player <paramref name="playerID"/> and numbers it when needed.</summary>
    void NewPlayerEnumeration(uint32_t playerID, const DPNAME& name, uint32_t flags);
    /// <summary>EnumGroups callback: adds group <paramref name="groupID"/>.</summary>
    void NewGroupEnumeration(uint32_t groupID, const DPNAME& name, uint32_t flags);
    /// <summary>
    /// Creates this machine's player named <paramref name="playerName"/> in the current session, tops up the free
    /// messages (<see cref="MessagesKeptFree"/>) and enumerates the players and groups.
    /// </summary>
    /// <returns>0 or the DirectPlay error.</returns>
    int32_t CreatePlayer(std::string_view playerName);
    /// <summary>Sends this machine's physical memory to the server (the server records its own).</summary>
    void SendSystemInformation();
    /// <summary>Records the physical memory reported by player <paramref name="fromID"/>.</summary>
    void ProcessSystemInfoMessage(const MCFISystemInfoMessage& msg, uint32_t fromID);
    /// <summary>Sets group <paramref name="groupID"/>'s data in DirectPlay.</summary>
    void SetGroupData(uint32_t groupID, std::span<const uint8_t> data, uint32_t flags) const;
    /// <summary>Initializes DirectPlay with a compound address.</summary>
    int32_t InitializeConnection(std::span<const DPCOMPOUNDADDRESSELEMENT> elements);
    /// <summary>Deletes every enumerated session except the current one.</summary>
    void ClearSessionList();
    /// <summary>Rebuilds the player list from DirectPlay (the listed <paramref name="session"/>'s, or the joined one's when null).</summary>
    void EnumeratePlayers(std::shared_ptr<MCFidpSession> session);
    /// <summary>
    /// The pump's first half (<see cref="ProcessMessages"/>, <see cref="HoldMessages"/>), which acts on no message: pings
    /// when due, receives, verifies and resends. Whether this machine is in a session.
    /// </summary>
    bool TakeMessages();
    /// <summary>
    /// Port-only (Redux HD): the session's end (DPSYS_SESSIONLOST), off the system messages, if this pass brought it.
    /// </summary>
    std::shared_ptr<MCFidpMessage> TakeSessionEnd();
    /// <summary>
    /// Port-only (Redux HD, H010): acts on what came while the window was held (<see cref="HeldInOrder"/>). False when it
    /// ended the session.
    /// </summary>
    bool ProcessHold();
    /// <summary>Hands each player's in-order guaranteed messages to the application handler.</summary>
    void ProcessGuaranteedMessages();
    /// <summary>
    /// Hands <paramref name="player"/>'s to it (none for this game's own, or a player no longer here). False when this
    /// game left the session on one.
    /// </summary>
    bool ProcessGuaranteedMessagesFrom(std::shared_ptr<MCFidpPlayer> player);
    /// <summary>
    /// Port-only (Redux HD): whether the game has left the session it was in as player <paramref name="playerId"/>, on
    /// the message just handled. What came behind that one was the session's, and goes with it: nothing is acted on in
    /// a session left, nor in the next.
    /// </summary>
    bool LeftSince(uint32_t playerId);
    /// <summary>
    /// Whether player <paramref name="fromID"/> may send a linkup message of <paramref name="type"/>: only the server
    /// names the next server, and only <see cref="SpeaksForSession"/> numbers players, fills groups, starts the game or
    /// removes a player.
    /// </summary>
    /// <remarks>Issue #25: the original took these from anyone in the session.</remarks>
    bool MaySend(MCLinkupMessageType type, uint32_t fromID) const;
    /// <summary>Receive pass: routes one application message (verify, guaranteed, plain).</summary>
    void RTProcessApplicationMessage(std::shared_ptr<MCFidpMessage> msg);
    /// <summary>Receive pass: the server's player numbers arrived (this machine gets its number).</summary>
    void RTProcessPlayerNumbers(std::shared_ptr<MCFidpMessage> msg, MCFidpPlayer& sender);
    /// <summary>Receive pass: stores a guaranteed message from <paramref name="player"/> in order.</summary>
    void RTHandleNewGuaranteedMessage(std::shared_ptr<MCFidpMessage> msg, MCFidpPlayer& player);
    /// <summary>
    /// Port-only (Redux HD): <paramref name="player"/> acknowledged <paramref name="verified"/>: its round trip, from when
    /// it was first sent, for the match's report: the server's to each guest, a guest's to the server.
    /// </summary>
    void NoteRoundTrip(const MCFidpPlayer& player, const MCFidpMessage& verified) const;
    /// <summary>Receive pass: the DPID of player number <paramref name="playerNumber"/> (0 when none).</summary>
    uint32_t RTGetIDFromPlayerNumber(int playerNumber);
    /// <summary>
    /// Adds an entry for <paramref name="sendCount"/> to player number <paramref name="playerNumber"/>'s verify, sending
    /// it first when full.
    /// </summary>
    void AddVerifyEntry(int32_t playerNumber, uint8_t sendCount);
    /// <summary>Sends player number <paramref name="playerNumber"/>'s verify, when it has entries, and empties it.</summary>
    void SendVerify(int32_t playerNumber);
    /// <summary>Resends <paramref name="player"/>'s unverified messages whose delay ran out at <paramref name="now"/>.</summary>
    void UpdatePlayerGuaranteedMessages(MCFidpPlayer& player, uint64_t now);
    /// <summary>Stamps each numbered player's next send count into <paramref name="message"/> for a group send.</summary>
    void SetupMessageSendCounts(std::span<uint8_t> message,
                                std::span<const std::shared_ptr<MCFidpPlayer>> players) const;
    /// <summary>Tells the players who is in each group (<paramref name="playerID"/>: only that player; 0 everyone).</summary>
    void SendPlayersInGroupMessages(uint32_t playerID);
    /// <summary>Sends the guaranteed messages queued before this machine had a player number.</summary>
    void SendPreIDGuaranteedMessages();
    /// <summary>Records the latency player <paramref name="fromID"/> reported.</summary>
    void ProcessLatencyMessage(const MCFIValueMessage& msg, uint32_t fromID);
    /// <summary>The server gives <paramref name="player"/> the lowest free player number.</summary>
    void GivePlayerAnID(MCFidpPlayer& player);
    /// <summary>A DirectPlay create-player/group system message: adds it (numbered by the server).</summary>
    void AddPlayerOrGroup(uint32_t playerType, uint32_t id, const DPNAME& name, uint32_t flags);
    /// <summary>
    /// A player or group is leaving (system message before the deletion), with the DPPLAYER_* <paramref name="flags"/>
    /// it had.
    /// </summary>
    void PlayerOrGroupLeaving(uint32_t playerType, uint32_t id, uint32_t flags);
    /// <summary>A DirectPlay destroy-player/group system message: removes and deletes it.</summary>
    void DeletePlayerOrGroup(uint32_t playerType, uint32_t id);
    /// <summary>Adds player <paramref name="playerID"/> to group <paramref name="groupID"/> as a message said.</summary>
    void PlayerJoinedGroup(uint32_t groupID, uint32_t playerID);
    /// <summary>A system message the receive pass handles before queueing it.</summary>
    void HandlePreSystemMessage(MCFidpMessage& msg);
    /// <summary>A queued system message, after the game's handler saw it.</summary>
    void HandlePostSystemMessage(MCFidpMessage& msg);
    /// <summary>
    /// An application message on the game thread: the linkup layer's own types (player numbers, system
    /// info, latency, ping) or the game's (<see cref="ApplicationCallback"/>).
    /// </summary>
    void HandleApplicationMessage(std::shared_ptr<MCFidpMessage> msg);
    /// <summary>The server's numbering in a lobby game.</summary>
    void ApplyLobbyPlayerNumbers(const MCFIPlayerNumbersMessage& numbers);
    /// <summary>A ping from the server: its latency order.</summary>
    void HandlePingUpdate(const MCFidpMessage& msg);

    /// <summary>The game's DirectPlay application id.</summary>
    _GUID _AppGuid{};
    /// <summary>The session hosted or joined (one of <see cref="Sessions"/>).</summary>
    std::weak_ptr<MCFidpSession> _CurrentSession;
    /// <summary>This machine's player (one of <see cref="Players"/>).</summary>
    std::weak_ptr<MCFidpPlayer> _MyPlayer;
    /// <summary>Free message buffers (guarded by <see cref="_EmptyQueueLock"/>).</summary>
    std::deque<std::shared_ptr<MCFidpMessage>> _EmptyMessages;
    /// <summary>Guards the free-message queue.</summary>
    std::recursive_mutex _EmptyQueueLock;
    /// <summary>The "new server" message, kept ready to announce the next server.</summary>
    MCFIValueMessage _ServerMessage{};
    /// <summary>Per player number: the verify message being built.</summary>
    std::array<MCFIVerifyMessage, MaxLinkupPlayers> _VerifyMessages{};
    /// <summary>
    /// DPIDs of players the server numbered before this machine knew them: slot n holds the id given player number n.
    /// </summary>
    std::array<uint32_t, MaxLinkupPlayers> _NewPlayerNumbers{};
    /// <summary>Set once the host locked the session (no new players).</summary>
    bool _SessionLocked = false;
    /// <summary>
    /// Port-only (Redux HD): the mission this game's room last showed (a guest's too: the session may be left to it), kept
    /// for the service's list in its battle once the room's screens are gone (the REMATCH live check, 7 Dec: the list lost
    /// the map's name as the host's battle began).
    /// </summary>
    std::string _ListedMission;
    /// <summary>Port-only (Redux HD): the last TCP/IP connection's address (<see cref="TcpAddress"/>).</summary>
    std::string _TcpAddress;
    /// <summary>Port: the host's reason for refusing the last join at the door (RefusalReason).</summary>
    std::string _Refusal;
    /// <summary>RemovePlayerFromGame's re-entry guard.</summary>
    bool _RemovingPlayer = false;
    /// <summary>The modems found.</summary>
    std::vector<std::string> _ModemNames;
    /// <summary>Whether <see cref="IsIpxAvailable"/> / <see cref="IsTcpAvailable"/> looked already, and what they found.</summary>
    bool _IpxChecked = false;
    bool _IpxAvailable = false;
    bool _TcpChecked = false;
    bool _TcpAvailable = false;
    /// <summary>Set when every latency report is in (<see cref="ReadyToChooseServer"/>).</summary>
    bool _LatencyReportsIn = false;
    /// <summary>Performance-counter time of the next ping.</summary>
    uint64_t _NextPingTime = 0;
    /// <summary>Milliseconds between pings.</summary>
    uint32_t _PingInterval = 2000;
};
