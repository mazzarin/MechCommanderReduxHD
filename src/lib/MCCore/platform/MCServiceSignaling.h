#pragma once

// Port: the service's part in an internet game's links (MCIceSignaling) over its WebSockets (platform/MCWebSocket), in
// the service's protocol (tools/cloudflare/games/README.md in the workspace). A host's socket to /host makes its game
// and gets the game's code; a guest's to /join/<code> joins it. Each game's object on the service passes the links'
// signals, and the bytes of a link it carries (the WebSocket path), and makes the relays' credentials for each guest's
// links, the host's for that guest and the guest's own. A socket that drops comes back to its place with its token
// (/game/<code>), which the service keeps 5 minutes; the links it carried are gone, the others go on. The host says
// its room for the service's list, paced to the service's budget for it. Every message from the service is checked
// before it's used.

#include "lib/MCRetryDelay.h"
#include "platform/MCIceTransport.h"
#include "platform/MCWebSocket.h"

#include <chrono>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <vector>

enum class MCHostAnswer : uint8_t;

/// <summary>Who this game's sockets say it is: its copy's ID (network/MCInternetCopy) and its version.</summary>
struct MCServiceIdentity
{
    std::string Copy;
    std::string Version;
};

/// <summary>
/// Port-only (Redux HD; the workspace's SPEC-coop.md, "Joining"): the service's most for a co-op room's campaign's
/// name, and for its operation's and mission's numbers, each from 1 (its protocol.js: MAX_CAMPAIGN, MOST_COOP_NUMBER).
/// </summary>
inline constexpr size_t MCServiceCampaignMost = 32;
inline constexpr int32_t MCServiceCoopNumberMost = 99;

/// <summary>
/// Port-only (Redux HD; the workspace's SPEC-coop.md, "Joining"): a co-op room as LAN and INTERNET list it: its
/// campaign and the mission it stands before.
/// </summary>
struct MCCoopListing
{
    /// <summary>The campaign's title as CAMPAIGNS names it ("MechCommander").</summary>
    std::string Campaign;
    /// <summary>Its operation's and mission's numbers, each 1 to <see cref="MCServiceCoopNumberMost"/>.</summary>
    int32_t Operation = 0;
    int32_t Mission = 0;

    bool operator==(const MCCoopListing&) const = default;
};

/// <summary>Whether <paramref name="number"/> is a co-op room's operation's or mission's as the lists take them.</summary>
constexpr bool MCIsCoopNumber(int64_t number)
{
    return number >= 1 && number <= MCServiceCoopNumberMost;
}

/// <summary>The host's room as the service's list shows it (a public one is listed).</summary>
struct MCServiceRoom
{
    std::string Name;
    bool Public = false;
    /// <summary>The most players, 2 to 6.</summary>
    int32_t Max = 0;
    std::vector<std::string> Players;
    /// <summary>The mission picked, or empty.</summary>
    std::string Mission;
    bool Battle = false;
    /// <summary>
    /// Port-only (Redux HD; SPEC-mco-hosting.md): the game's MCO room's id when it's hosted there too (32 hex digits),
    /// by which INTERNET leaves MCO's copy of it out; empty when it isn't.
    /// </summary>
    std::string Mco;
    /// <summary>
    /// Port-only (Redux HD; the workspace's SPEC-coop.md, "Joining"): a co-op room's campaign and mission, which the
    /// list shows it by; none in a match.
    /// </summary>
    std::optional<MCCoopListing> Coop;

    bool operator==(const MCServiceRoom&) const = default;
};

/// <summary>Why the service turned a socket away or ended its game: nothing comes back after one.</summary>
enum class MCServiceRefusal
{
    /// <summary>No game has that code.</summary>
    NoGame,
    /// <summary>The host's socket is away from the service: try again.</summary>
    HostAway,
    InBattle,
    Full,
    /// <summary>A dropped socket came back after its place was freed.</summary>
    PlaceGone,
    /// <summary>The game ended (its host left).</summary>
    GameOver,
    Banned,
    TooManyTries,
    /// <summary>The service speaks another protocol: this game must update.</summary>
    Update,
    /// <summary>The joiner's network already holds too many relay credentials in live games.</summary>
    Crowded,
    /// <summary>
    /// Port-only (Redux HD; SPEC-mco-hosting.md's "REMOVE"): the game's host removed this copy of the game, which is
    /// kept out of it a while (MCServiceSignaling::KeptOut).
    /// </summary>
    Removed,
    /// <summary>Anything else the service refused.</summary>
    Refused,
    /// <summary>
    /// The service couldn't be reached, or a host hosting again couldn't come back while its place waited (a player that
    /// was in tries on).
    /// </summary>
    Unreachable,
};

/// <summary>Whether <paramref name="text"/> is a game's code as the service makes them (four characters, no lookalikes).</summary>
bool MCIsGameCode(std::string_view text);

/// <summary>
/// Port-only (Redux HD): the service's having turned this game away for good, on whichever of its sockets the service said
/// so (a game's, the games list's, a lookup's): it must update, or its copy is blocked. INTERNET lists and joins nothing
/// from then on, however often it's left and come back to. Kept while the game runs, as an update starts it afresh; a
/// games list that comes after all ends the asking for an update.
/// </summary>
namespace MCServiceTurnedAway
{
    /// <summary>Why, while the service turns this game away.</summary>
    std::optional<MCServiceRefusal> Now();

    /// <summary>
    /// How often the service has said so. The games list keeps it as it opens a socket: only one opened since the last
    /// time tells that this game is no longer too old.
    /// </summary>
    uint64_t Times();

    /// <summary>The service refused a socket for <paramref name="refusal"/>; any but those two passes.</summary>
    void Heard(MCServiceRefusal refusal);

    /// <summary>
    /// The games list came on a socket opened when <see cref="Times"/> was <paramref name="times"/>: this game needs no
    /// update. The service holds its list to that alone, so the list says nothing of a block.
    /// </summary>
    void Listed(uint64_t times);

    /// <summary>Nothing heard yet: the internet games are set up (MCInternetGame::Setup).</summary>
    void Forget();
}

/// <summary>
/// The refusal the service's message type <paramref name="type"/>, just come on one of this game's sockets, names
/// ("nogame", "update"...), if it names one; one for good is kept (<see cref="MCServiceTurnedAway"/>).
/// </summary>
std::optional<MCServiceRefusal> MCServiceRefusalHeard(std::string_view type);

/// <summary>The service's lengths for a game's name, a player's and a mission's (its protocol.js).</summary>
inline constexpr size_t MCServiceGameNameMost = 24;
inline constexpr size_t MCServicePlayerNameMost = 16;
inline constexpr size_t MCServiceMissionMost = 48;

/// <summary>
/// The plain ASCII for <paramref name="codePoint"/>, as <see cref="MCServiceName"/> writes it: itself, an accented letter's
/// plain one ("é" e, "ß" ss), or nothing for one with none.
/// </summary>
std::string MCServicePlainLetters(uint32_t codePoint);

/// <summary>
/// <paramref name="text"/> (UTF-8, or the game's Windows-1252) as the service takes a name, which it refuses otherwise, closing
/// the host's socket: printable ASCII, an accented letter as its plain one ("é" e, "ß" ss), what has none left out,
/// runs of spaces as one, trimmed, cut to <paramref name="most"/>; <paramref name="fallback"/> when nothing is left.
/// </summary>
std::string MCServiceName(std::string_view text, size_t most, std::string_view fallback);

/// <summary>
/// Port-only (Redux HD): a game named <paramref name="name"/> as the service's list shows it (<see cref="MCServiceName"/>
/// at <see cref="MCServiceGameNameMost"/>). Its MCO room takes the same name, so INTERNET knows that room for the game
/// (SPEC-mco-hosting.md).
/// </summary>
std::string MCServiceGameName(std::string_view name);

/// <summary>The service's protocol this game speaks (each socket's URL says it).</summary>
inline constexpr int MCServiceProtocol = 1;

/// <summary>
/// The service's keep-alive, which it answers itself: a socket silent 5 minutes is closed, and a host's silent 20 seconds
/// (its HOST_SILENT_MS: its computer gone without a word) hands its game to a guest that asks to take it over.
/// </summary>
inline constexpr std::string_view MCServicePing = "ping";
inline constexpr std::string_view MCServicePong = "pong";
inline constexpr std::chrono::seconds MCServicePingEvery{10};
/// <summary>The most public games one network lists at once (the service's MOST_LISTED_ROOMS): more play by their code.</summary>
inline constexpr int32_t MCServiceListedPerNetwork = 3;

/// <summary>
/// The host's room as the service takes it (its ROOM_BUDGET, a token bucket): so many at once, then one each
/// <see cref="Every"/>. The service closes a host that goes far past it.
/// </summary>
struct MCServiceRoomPace
{
    static constexpr int32_t DefaultBurst = 8;
    static constexpr std::chrono::milliseconds DefaultEvery{1000};

    int32_t Burst = DefaultBurst;
    std::chrono::milliseconds Every = DefaultEvery;
    /// <summary>The clock the pace goes by: none, the steady clock (a test's own).</summary>
    std::function<std::chrono::steady_clock::time_point()> Now;
};

/// <summary>
/// Pings the service over <paramref name="ws"/> when it's open and <see cref="MCServicePingEvery"/> has passed since
/// <paramref name="lastPing"/>, which then moves to <paramref name="now"/>: every socket to the service keeps alive so.
/// </summary>
void MCServicePingIfDue(MCWebSocket& ws, std::chrono::steady_clock::time_point& lastPing,
                        std::chrono::steady_clock::time_point now);

/// <summary>
/// A socket to the service coming back after a drop (the INTERNET screen's list, a game's socket to its place): from a
/// second, doubling up to half a minute, the first anywhere in its first 3 s (the service's deploy drops every socket
/// at once).
/// </summary>
inline constexpr MCRetryDelay MCServiceComebackTries{
    .First = std::chrono::seconds(1), .Most = std::chrono::seconds(30), .FirstSpread = std::chrono::seconds(3)};

/// <summary>
/// Port-only (Redux HD; SPEC-mco-hosting.md's "REMOVE"): how long the service keeps a removed copy out of its game (its
/// REMOVED_MS, MCRemove::KeptOutFor). The host's REMOVE is said again for that long, each time its socket comes back
/// to its place, until the service answers it.
/// </summary>
inline constexpr std::chrono::minutes MCServiceRemovedFor{10};

/// <summary>The tries at coming back to a dropped socket's place.</summary>
struct MCServiceComeback
{
    /// <summary>
    /// How long the place waits (the service's 5 minutes), which a host hosting again tries for (HostAgain). A player that
    /// was in tries for as long as it's in the room.
    /// </summary>
    std::chrono::milliseconds PlaceKept = std::chrono::minutes(5);
    MCRetryDelay Tries = MCServiceComebackTries;
    /// <summary>Port-only (Redux HD): how long the host keeps a REMOVE the service hasn't answered (a test's shorter).</summary>
    std::chrono::milliseconds RemovalKept = MCServiceRemovedFor;
};

/// <summary>The service's signals and a link's bytes, over its WebSockets. Thread-safe.</summary>
/// <summary>
/// Port-only (Redux HD; SPEC-mco-hosting.md's "Our network in an MCO host's battles"): the game hosting an MCO session's
/// battle, as the service's /mco/ finds it: its code, and the port MCO's launcher gave it (0 when it said none: the
/// game's own).
/// </summary>
struct MCServiceMcoGame
{
    std::string Code;
    uint16_t Port = 0;

    bool operator==(const MCServiceMcoGame&) const = default;
};

class MCServiceSignaling final : public MCIceSignaling
{
public:
    /// <summary>
    /// The service at <paramref name="service"/> (<c>wss://host</c>), its sockets opened by <paramref name="open"/>,
    /// saying this game is <paramref name="identity"/>, its room said at <paramref name="pace"/>. A public game's links
    /// take the relays' path only (MCIceLink::Settings::RelayOnly), so no player learns another's address: with
    /// <paramref name="relayOnly"/> every link does (a game it hosts is public; a game it joins this game knew was, as
    /// picked from the service's list), and a game it joins once the service says it's public (or doesn't say), which
    /// nothing the service says after lowers.
    /// </summary>
    MCServiceSignaling(std::string service, MCWebSocketOpener open, MCServiceIdentity identity, bool relayOnly,
                       MCServiceComeback comeback = {}, MCServiceRoomPace pace = {});
    ~MCServiceSignaling() override;
    MCServiceSignaling(const MCServiceSignaling&) = delete;
    MCServiceSignaling& operator=(const MCServiceSignaling&) = delete;

    /// <summary>
    /// Hosts a game on the service: its code comes with the service's answer (<see cref="HostedCode"/>). Port-only
    /// (Redux HD): with <paramref name="mcoSession"/> (MCMcoApi::SessionKeyOf's), the battle of that MCO session, which
    /// the room's other games find by it (<see cref="McoGame"/>), at <paramref name="mcoPort"/>, the port MCO's launcher
    /// gave this game; the service lists it nowhere.
    /// </summary>
    void Host(std::string_view mcoSession = {}, uint16_t mcoPort = 0);
    /// <summary>
    /// Port-only (Redux HD; SPEC-mco-hosting.md's "Our network in an MCO host's battles"): the game hosting MCO session
    /// <paramref name="mcoSession"/>'s battle on <paramref name="service"/>, its code and port; none when the service has
    /// none, or says nothing within <paramref name="wait"/> (or before <paramref name="stopped"/> says so). Blocks while
    /// it asks.
    /// </summary>
    static std::optional<MCServiceMcoGame> McoGame(std::string_view service, const MCWebSocketOpener& open,
                                                   const MCServiceIdentity& identity, std::string_view mcoSession,
                                                   std::chrono::milliseconds wait,
                                                   const std::function<bool()>& stopped = {});
    /// <summary>
    /// Hosts the game <paramref name="code"/> again, back in the place its host's socket dropped from (a game restarting
    /// into an update) with the place's <paramref name="token"/>: <see cref="HostedCode"/> once the service takes it back,
    /// or refused (PlaceGone) when the place has gone.
    /// </summary>
    void HostAgain(std::string_view code, std::string_view token);
    /// <summary>The code of the game this one hosts, once the service gave it (or took it back).</summary>
    std::optional<std::string> HostedCode();
    /// <summary>The hosted game's token: what its host comes back to its place with (<see cref="HostAgain"/>).</summary>
    std::optional<std::string> HostedToken();
    /// <summary>
    /// The hosted game's room as it stands now, for the service's list: sent when it changes, within the service's pace
    /// for it; one past the pace waits, the latest kept, and goes when the pace allows (<see cref="Take"/>).
    /// </summary>
    void SetRoom(const MCServiceRoom& room);
    /// <summary>
    /// Port-only (SPEC-menus.md, "In the room"): the hosted game's public room off the service's list, the room otherwise
    /// as it stands (a host's goodbye to its room, its links kept till its guests have gone). Nothing goes for a room
    /// already private.
    /// </summary>
    void Unlist();
    /// <summary>
    /// Port-only (Redux HD; SPEC-mco-hosting.md's "REMOVE"): the hosted game's host removes its guest
    /// <paramref name="guest"/> (as the service names it: MCIceTransport's guest links): the service frees its places and
    /// keeps its copy out of the game a while. Kept until the service answers (guestout), said again each time the
    /// host's socket is back in its place, and forgotten after MCServiceComeback::RemovalKept whatever happens: one said
    /// on a socket that drops before the service has it is never lost. Nothing goes while the host's socket isn't in.
    /// </summary>
    void Remove(std::string_view guest);
    /// <summary>Whether the service won't list the room by its name (the host picks another).</summary>
    bool NameRefused();
    /// <summary>
    /// Whether the service plays the public room by its code alone, unlisted: the host's network already lists
    /// <see cref="MCServiceListedPerNetwork"/> public games. The room stays public (its guests' links relayed).
    /// </summary>
    bool Unlisted();
    /// <summary>Whether this game's socket to its host's game is in (the service sent the relays for its links).</summary>
    bool Joined(std::string_view game);
    /// <summary>Opens this game's socket to the game <paramref name="game"/> (the first signal to it would too).</summary>
    void Join(std::string_view game);
    /// <summary>Why the service ended the host's socket or <paramref name="game"/>'s, if it did.</summary>
    std::optional<MCServiceRefusal> Refusal(std::string_view game = {});
    /// <summary>
    /// Port-only (Redux HD): how long this copy is still kept out of <paramref name="game"/>, as the service said when it
    /// refused it as Removed (its host removed it then, or before); none for any other refusal.
    /// </summary>
    std::optional<std::chrono::seconds> KeptOut(std::string_view game);
    /// <summary>
    /// Whether the service said <paramref name="game"/>'s host is away since this game's socket joined it. The service
    /// never says when the host is back, so a join still under way can't finish: it tries again.
    /// </summary>
    bool HostAway(std::string_view game);
    /// <summary>
    /// Port-only (Redux HD): asks the service, once, to make this game the host of <paramref name="game"/>, which it
    /// joined, the same code (SPEC-host-rollover.md): a socket to the service's /takeover with this game's place's token.
    /// The service gives it once the host's socket is away, gone or silent. This game's socket to the game stays until it
    /// has, which closes it: that socket's own close would be its player leaving, which frees the place the takeover needs.
    /// The service tells the game's other guests to reach it. Not asked while an earlier question is still out. The place
    /// is what's asked with, wherever this game's own socket is: one on its way back to the place is let go of, as its
    /// coming in would close the new host's, and none is opened till the answer. Only one whose link to the host the service
    /// carried asks once its own is back: that link ended with it, whatever became of the host.
    /// </summary>
    void AskToTakeOver(std::string_view game);
    /// <summary>
    /// Port-only (Redux HD): what the service says to that (<see cref="AskToTakeOver"/>): <see cref="HostedCode"/> is the
    /// game's once it's given; a no leaves this game's place in it as it was.
    /// </summary>
    MCHostAnswer TakeoverAnswer(std::string_view game);
    /// <summary>
    /// Port-only (Redux HD): how many times the service said <paramref name="game"/> has a new host since this game
    /// joined it (another guest took it over): links to it from before go nowhere.
    /// </summary>
    int32_t HostMoves(std::string_view game);
    /// <summary>
    /// Port-only (Redux HD): how many times the service said <paramref name="game"/>'s host is away since this game joined
    /// it: its socket to the service has closed, the host's game with it or not.
    /// </summary>
    int32_t HostDrops(std::string_view game);
    /// <summary>
    /// Whether the game <paramref name="game"/> this one joined is public: this game knew it was (relays only), or the
    /// service said so (or didn't say) at any time since it joined.
    /// </summary>
    bool GamePublic(std::string_view game);
    /// <summary>
    /// Port-only (Redux HD; SPEC-mco-hosting.md's "Our network in an MCO host's battles"): the port the host of
    /// <paramref name="game"/>, joined by this one, has its game at: the one MCO's launcher gave it; 0, the game's own,
    /// until the service says one.
    /// </summary>
    uint16_t GameHostPort(std::string_view game);
    /// <summary>
    /// Why the host's socket or <paramref name="game"/>'s closed, once <see cref="Take"/> has found it so (for the log and
    /// the trial).
    /// </summary>
    std::optional<std::string> WhyClosed(std::string_view game = {});
    /// <summary>
    /// Closes every socket, as this game's player leaving: the service frees its places, and a host's ends its game
    /// (as when it's destroyed). None comes back.
    /// </summary>
    void Leave();
    /// <summary>
    /// Closes every socket as a drop (a game restarting into an update): the service keeps this game's places for 5
    /// minutes, a host's game with them, for a socket that comes back with its token. None comes back from here.
    /// </summary>
    void LeaveAway();
    /// <summary>
    /// Whether every socket has closed and finished (its leaving gone to the service, as far as the system can say:
    /// MCWebSocket::Finished).
    /// </summary>
    bool AllClosed();
    /// <summary>
    /// The links bind to <paramref name="address"/> alone (MCIceLink::Settings::BindAddress): the tests' loopback, which
    /// the Mac's firewall never holds.
    /// </summary>
    void BindLinksTo(std::string address);

    MCIceLink::Settings LinkSettings(std::string_view peer) override;
    void ToHost(std::string_view game, uint32_t link, const MCIceLink::Signal& signal) override;
    void ToGuest(std::string_view guest, uint32_t link, const MCIceLink::Signal& signal) override;
    void BytesToHost(std::string_view game, uint32_t link, std::span<const uint8_t> bytes) override;
    void BytesToGuest(std::string_view guest, uint32_t link, std::span<const uint8_t> bytes) override;
    size_t Unsent() override;
    std::vector<Heard> Take() override;

private:
    using Clock = std::chrono::steady_clock;

    /// <summary>Port-only (Redux HD): a guest the host removed, and when, kept until the service answers.</summary>
    struct Removal
    {
        std::string Guest;
        Clock::time_point At;
    };

    /// <summary>One socket: the host's to its game, or a guest's to a game it reached.</summary>
    struct Socket
    {
        std::unique_ptr<MCWebSocket> Ws;
        /// <summary>The service's hosted, joined or back came: links have their relays.</summary>
        bool In = false;
        /// <summary>A host's: the service has hosted its game (or taken it back), so its code is the game's.</summary>
        bool Hosted = false;
        /// <summary>This socket's closing was passed on (as the peer gone), so it's said once a socket.</summary>
        bool Told = false;
        Clock::time_point LastPing;
        /// <summary>The game's code and the place's token, from hosted or joined: what a dropped socket comes back with.</summary>
        std::string Code;
        std::string Token;
        /// <summary>A game reached: the relays its links start with (joined's).</summary>
        std::optional<MCIceLink::Settings> Settings;
        /// <summary>
        /// A game reached is public (joined's; one the service doesn't say is): its links take relays only. Taken as
        /// public until the service says, and never lowered once it has said so.
        /// </summary>
        bool Public = true;
        /// <summary>Port-only (Redux HD), a game reached: its host's port (joined's), when MCO's launcher gave it one.</summary>
        uint16_t HostPort = 0;
        /// <summary>Why the service ended it: no coming back.</summary>
        std::optional<MCServiceRefusal> Refusal;
        /// <summary>Port-only (Redux HD): with Refusal Removed, how long the copy is kept out (from KeptOutAt).</summary>
        std::optional<std::chrono::seconds> KeptOut;
        Clock::time_point KeptOutAt;
        /// <summary>
        /// A guest's: the service said its game's host is away (and never says when it's back, but for a new host).
        /// </summary>
        bool HostAway = false;
        /// <summary>Port-only (Redux HD), a guest's: the times the service said its game has a new host.</summary>
        int32_t HostMoves = 0;
        /// <summary>Port-only (Redux HD), a guest's: the times the service said its game's host is away.</summary>
        int32_t HostDrops = 0;
        /// <summary>Port-only (Redux HD), a guest's: the service has carried its link to the host (BytesToHost).</summary>
        bool Carries = false;
        /// <summary>
        /// Port-only (Redux HD): this game took the game it reached over (AskToTakeOver): the socket closes, never coming
        /// back (its place is the host's now).
        /// </summary>
        bool TakenOver = false;
        /// <summary>
        /// Port-only (Redux HD), the host's while it's a question the service hasn't answered (AskToTakeOver): closed, it
        /// isn't opened again, nor does this game's own socket come back to its place meanwhile.
        /// </summary>
        bool Asking = false;
        /// <summary>Since its socket dropped, while it tries to come back; the next try, and the tries since.</summary>
        std::optional<Clock::time_point> DroppedAt;
        Clock::time_point NextTry;
        int32_t Tries = 0;
        /// <summary>
        /// Port-only (Redux HD), the host's: the guests it removed that the service hasn't answered (guestout) in
        /// RemovalKept, said again each time the socket is back in its place, after its room (so the service starts each
        /// one's time kept out, though the socket dropped before it had the first).
        /// </summary>
        std::vector<Removal> Removals;
    };

    Socket& GameSocket(std::string_view game);
    /// <summary>Closes every socket (under the lock).</summary>
    void CloseAll();
    /// <summary>A socket to the service's <paramref name="path"/>, or one closed at once when the system can't open it.</summary>
    std::unique_ptr<MCWebSocket> Opened(std::string_view path, std::string_view token = {},
                                        std::string_view mcoSession = {}, uint16_t mcoPort = 0);
    /// <summary>
    /// A closed socket's end told once, and its coming back tried: one <paramref name="closed"/> before its messages were
    /// taken, so that what came with its close is known.
    /// </summary>
    void Tend(Socket& socket, bool closed, std::string_view game, Clock::time_point now, std::vector<Heard>& heard);
    /// <summary>Port-only (Redux HD): says each of the host's removals the service hasn't answered (under the lock).</summary>
    void SendRemovals();
    /// <summary>Port-only (Redux HD): says the host's removal of <paramref name="guest"/> (under the lock).</summary>
    void SendRemoval(std::string_view guest);
    /// <summary>
    /// Port-only (Redux HD): forgets the host's removals kept <see cref="MCServiceComeback::RemovalKept"/>, answered or
    /// not: the service's time kept out is over by then (under the lock).
    /// </summary>
    void ForgetRemovals(Clock::time_point now);
    /// <summary>The peers a closed or away socket's links through the service went to: each heard as gone.</summary>
    void TellGone(std::string_view game, std::vector<Heard>& heard);
    /// <summary>The room, when it's due and the pace allows (under the lock).</summary>
    void SendRoom();
    /// <summary>Takes one of the room's pace's sends, if one is left (refilled to now).</summary>
    bool TakeRoomSend();
    /// <summary>A link's settings as this game takes them: relays only when <paramref name="relayOnly"/> or always.</summary>
    MCIceLink::Settings WithPolicy(MCIceLink::Settings settings, bool relayOnly) const;
    void HearHost(const MCWebSocket::Message& message, std::vector<Heard>& heard);
    void HearGame(std::string_view game, Socket& socket, const MCWebSocket::Message& message,
                  std::vector<Heard>& heard);

    std::string _Service;
    MCWebSocketOpener _Open;
    MCServiceIdentity _Identity;
    bool _RelayOnly = false;
    MCServiceComeback _Comeback;
    MCServiceRoomPace _Pace;
    std::mutex _Lock;
    std::string _BindAddress;
    /// <summary>This game left (<see cref="Leave"/>): its sockets don't come back.</summary>
    bool _Left = false;
    std::optional<Socket> _Host;
    /// <summary>The hosted game's guests heard from (and not gone): told gone if the hosted game's socket closes.</summary>
    std::set<std::string, std::less<>> _Guests;
    /// <summary>The relays the service made for each guest's links, by the guest's number.</summary>
    std::map<uint32_t, MCIceLink::Settings> _GuestSettings;
    std::optional<MCServiceRoom> _Room;
    /// <summary>The room changed (or the host's socket came in) since the service was last told it.</summary>
    bool _RoomDue = false;
    /// <summary>The room's pace: its credit (a send costs one Every, up to Burst of them), as of when.</summary>
    Clock::duration _RoomCredit{};
    Clock::time_point _RoomCreditAt;
    /// <summary>A room is waiting for the pace (said once in the log, as it starts waiting).</summary>
    bool _RoomHeld = false;
    bool _NameRefused = false;
    bool _Unlisted = false;
    std::map<std::string, Socket, std::less<>> _Games;
};
