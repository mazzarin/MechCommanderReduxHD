#pragma once

#include "MCMenusPictures.h"
#include "MCTest.h"
#include "MCTestMenus.h"
#include "ScreenInput.h"
#include "TestGame.h"
#include "linkup/MCFidpPlayer.h"
#include "main/MCGameContext.h"
#include "linkup/MCLinkupMessages.h"
#include "linkup/MCSessionManager.h"
#include "gui/MCGuiEvent.h"
#include "gui/MCScreenChange.h"
#include "lib/MCFile.h"
#include "lib/MCRandomId.h"
#include "logistics/MCCampaignsMenu.h"
#include "logistics/MCCoopCampaign.h"
#include "logistics/MCCoopSession.h"
#include "logistics/MCGamesScreen.h"
#include "logistics/MCMainMenuModel.h"
#include "logistics/MCMainMenuScreen.h"
#include "logistics/MCMenuDialog.h"
#include "logistics/MCMenuScreens.h"
#include "logistics/MCSoloMenu.h"
#include "logistics/MCRoomScreen.h"
#include "logistics/MCSaves.h"
#include "main/MCGamePaths.h"
#include "main/MCLogistics.h"
#include "network/MCMultiPlayer.h"
#include "network/MCMultiPlayerMessages.h"
#include "platform/MCDirectPlay.h"
#include "ui/MCRmlDialog.h"
#include "platform/MCDisplay.h"
#include "platform/MCFileSystem.h"
#include "platform/MCInput.h"

#include <RmlUi/Core/Element.h>
#include <RmlUi/Core/ElementDocument.h>

#include <cmath>
#include <map>
#include <set>

class MCLogMech;
class MCTacticalOrder;
class MCVector3D;
struct MCDeployForce;

// The tests' side of a multiplayer session the game hosts: a second player joining over the loopback with DirectPlay's
// stand-in (platform/MCDirectPlay.h), on a thread of its own, answering as a game's build would as far as a test asks.

namespace MCTestGuest
{
    /// <summary>
    /// What release 1's game (0.5.0 (724), 16543520) says it plays by, in its rules message once in the room: its join
    /// says nothing (it came before the join card).
    /// </summary>
    inline constexpr uint32_t ReleaseOneRules = 0x18001ffu;

    /// <summary>Selects the TCP/IP connection to <paramref name="address"/> ("host:port").</summary>
    uint32_t Connect(MCDirectPlay& directPlay, std::string_view address);

    /// <summary>Runs <paramref name="call"/> while another thread pumps <paramref name="other"/> (the game is not running).</summary>
    template <class Call> auto WhilePumping(MCDirectPlay& other, Call&& call)
    {
        std::atomic<bool> stop = false;
        std::thread pumper(
            [&]
            {
                while (!stop)
                {
                    other.Pump();
                    SDL_Delay(1);
                }
            });
        auto result = call();
        stop = true;
        pumper.join();
        return result;
    }

    /// <summary>
    /// A player on the test's side of a session: its DirectPlay, which a listener thread of its own owns once it is in
    /// the session (taking in what comes, and sending what the test leaves for it), and the Updating and RestartOff
    /// messages it was sent, counted. A class made from it stops the listener in its own destructor
    /// (<see cref="StopListening"/>), as the listener calls its <see cref="Take"/>.
    /// </summary>
    class Peer
    {
    public:
        Peer(const Peer&) = delete;
        Peer& operator=(const Peer&) = delete;

        /// <summary>The player's id.</summary>
        uint32_t Id() const { return _Id; }

        /// <summary>Says to player <paramref name="to"/> that this player's game restarts into an update.</summary>
        void SendUpdating(uint32_t to) { SendNotice(to, MCMPMessageType::Updating); }

        /// <summary>Says to player <paramref name="to"/> that this player's restart into an update is off.</summary>
        void SendRestartOff(uint32_t to) { SendNotice(to, MCMPMessageType::RestartOff); }

        /// <summary>
        /// Says to host <paramref name="to"/> that this player's game seats a player who joins after it, as this build's
        /// guest does as its room opens.
        /// </summary>
        void SendSeatsInPlace(uint32_t to) { SendNotice(to, MCMPMessageType::SeatsInPlace); }

        /// <summary>The messages saying another game restarts into an update, so far.</summary>
        int32_t Updatings() const { return _Updatings; }

        /// <summary>The messages saying another game's restart into an update is off, so far.</summary>
        int32_t RestartOffs() const { return _RestartOffs; }

        /// <summary>
        /// Says to player <paramref name="to"/> that this player's room ends, <paramref name="how"/> (an
        /// MCRoomEnd::MCHow's value), as a host's game does (network/MCRoomEnd.h).
        /// </summary>
        void SendRoomEnds(uint32_t to, int32_t how);

        /// <summary>What each host's word that its room ends said (an MCRoomEnd::MCHow's value), so far.</summary>
        std::vector<int32_t> RoomEnds();

        /// <summary>
        /// Keeps every message sent to this player from now on (or player <paramref name="from"/>'s alone, as the game's a
        /// room rolls over to), of every type but the link's own (acknowledgements, pings, latencies), in the order they
        /// come, each once (a guaranteed message is sent again, byte for byte, until it is acknowledged):
        /// <see cref="Recorded"/>.
        /// </summary>
        void RecordAll(std::optional<uint32_t> from = std::nullopt);

        /// <summary>What <see cref="RecordAll"/> kept, whole (headers and send counters too), in the order it came.</summary>
        std::vector<std::vector<uint8_t>> Recorded();

        /// <summary>Whether this player's session was lost under it (DPSYS_SESSIONLOST: its host gone or ended it).</summary>
        bool Lost() const { return _Lost; }

        /// <summary>Whether this player's machine hosts the session, its host gone (DPSYS_HOST: the rollover came to it).</summary>
        bool Hosts() const { return _Hosts; }

        /// <summary>Whether this player's session said that player <paramref name="id"/> left it.</summary>
        bool HeardLeave(uint32_t id);

        /// <summary>
        /// Holds this player's game back on the network from now on (<paramref name="held"/>): its listener does nothing,
        /// so what comes for it waits unread and it answers nothing, as a host slow to answer; or lets it go on.
        /// </summary>
        void Hold(bool held) { _Held = held; }

        /// <summary>
        /// Puts player <paramref name="player"/> in the session's group <paramref name="group"/>, or takes them out of it
        /// (<paramref name="in"/>), from this player's machine: as a host's game does, and as a 0.9.4 guest's does to its
        /// own player at each word of its host's of their team. After the messages left to send.
        /// </summary>
        void PutInGroup(uint32_t group, uint32_t player, bool in);

    protected:
        Peer() = default;
        virtual ~Peer() { StopListening(); }

        /// <summary>Takes in <paramref name="message"/> from player <paramref name="from"/> (on the listener).</summary>
        virtual void Take(uint32_t from, std::span<const uint8_t> message) = 0;

        /// <summary>Anything else the listener does each pass, after sending what waits.</summary>
        virtual void EachPass() {}

        /// <summary>Starts the listener, once in the session as player <paramref name="id"/>.</summary>
        void StartListening(uint32_t id);

        /// <summary>Stops the listener, if it runs.</summary>
        void StopListening();

        /// <summary>Leaves the session once what waits to be sent is out, the link flushed before it closes.</summary>
        void Disconnect();

        /// <summary>Sends what waits to be sent, the listener stopped after it, and flushes the link.</summary>
        void FinishSending();

        /// <summary>Leaves <paramref name="message"/> for the listener, which owns the connection, to send to <paramref name="to"/>.</summary>
        template <typename Message> void Send(uint32_t to, Message message) { SendBytes(to, LinkupBytes(message)); }

        /// <summary>
        /// Leaves the whole message <paramref name="bytes"/> (its header first, then what follows it) for the listener to
        /// send to <paramref name="to"/>.
        /// </summary>
        void SendBytes(uint32_t to, std::span<const uint8_t> bytes);

        /// <summary>
        /// Counts <paramref name="message"/> of <paramref name="type"/> if it is an Updating or a RestartOff, and keeps
        /// what a RoomEnds says; whether it was one of them.
        /// </summary>
        bool Counted(uint16_t type, std::span<const uint8_t> message);

        /// <summary>Sends player <paramref name="to"/> the rules this end's build plays by (not guaranteed).</summary>
        void SendRulesTo(uint32_t to, uint32_t rules);

        MCDirectPlay _DirectPlay;
        /// <summary>Guards the messages to send, and what the class made from it keeps of the messages taken in.</summary>
        std::mutex _Mutex;

    private:
        /// <summary>Sends <paramref name="type"/>, a header alone, to player <paramref name="to"/>.</summary>
        void SendNotice(uint32_t to, MCMPMessageType type);

        /// <summary>
        /// Notes the system's messages that the session is lost, or this machine's to host (its type the first of its
        /// words).
        /// </summary>
        void NoteSession(uint32_t from, std::span<const uint8_t> message);

        /// <summary>
        /// Keeps <paramref name="message"/> from player <paramref name="from"/> while recording (<see cref="RecordAll"/>),
        /// the first time it comes.
        /// </summary>
        void KeepRecorded(uint32_t from, std::span<const uint8_t> message);

        /// <summary>Whether messages wait to be sent, or changes of the groups to be made.</summary>
        bool Sending();

        /// <summary>
        /// Sends the messages <see cref="Send"/> left, then makes the groups' changes <see cref="PutInGroup"/> left.
        /// </summary>
        void SendWaiting();

        uint32_t _Id = 0;
        std::thread _Listener;
        std::atomic<bool> _Stop = false;
        /// <summary>The messages to send and to whom, until the listener sends them.</summary>
        std::vector<std::pair<uint32_t, std::vector<uint8_t>>> _ToSend;
        /// <summary>A change of a group's players (<see cref="PutInGroup"/>), and those left for the listener to make.</summary>
        struct MCGroupChange
        {
            uint32_t Group = 0;
            uint32_t Player = 0;
            bool In = false;
        };

        std::vector<MCGroupChange> _GroupChanges;
        std::atomic<int32_t> _Updatings = 0;
        std::atomic<int32_t> _RestartOffs = 0;
        std::atomic<bool> _Lost = false;
        std::atomic<bool> _Hosts = false;
        /// <summary>The players and groups its session said left it (under the lock).</summary>
        std::set<uint32_t> _Left;
        /// <summary>Whether the listener is held back (<see cref="Hold"/>).</summary>
        std::atomic<bool> _Held = false;
        /// <summary>What each RoomEnds said (guarded by <see cref="_Mutex"/>).</summary>
        std::vector<int32_t> _RoomEnds;
        /// <summary>
        /// Whether every message is kept (<see cref="RecordAll"/>) and from whom (0: anyone), the ones taken, and them in
        /// order.
        /// </summary>
        std::atomic<bool> _Recording = false;
        std::atomic<uint32_t> _RecordedFrom = 0;
        std::set<std::vector<uint8_t>> _RecordedTaken;
        std::vector<std::vector<uint8_t>> _Recorded;
    };

    /// <summary>A message a guest took as it came (<see cref="Guest::Heard"/>).</summary>
    struct MCHeard
    {
        /// <summary>The player who sent it.</summary>
        uint32_t From = 0;
        std::vector<uint8_t> Bytes;
        /// <summary>
        /// The same bytes had come already: a guaranteed message sent again until it's acknowledged, or any that came twice.
        /// </summary>
        bool Again = false;
    };

    /// <summary>
    /// A second player in the game's session, on the test's side: it joins over the loopback and then only takes in
    /// (and drops) what it is sent, on its own thread, so the host keeps it.
    /// </summary>
    class Guest final : public Peer
    {
    public:
        /// <summary>
        /// A guest who joins as <paramref name="name"/>, its join card saying its game plays by <paramref name="card"/>,
        /// as this build's game's does (none: an older build's join, which says nothing).
        /// </summary>
        explicit Guest(std::string name = "Guest", std::optional<uint32_t> card = std::nullopt)
            : _Name(std::move(name)), _Card(card)
        {
        }

        ~Guest() override { StopListening(); }

        Guest(const Guest&) = delete;
        Guest& operator=(const Guest&) = delete;

        /// <summary>
        /// Port-only (Redux HD): the guest's join card (one with rules) says it was player <paramref name="id"/> in the
        /// room, as a guest's new version back from its update does (MCJoinCard).
        /// </summary>
        void SayItWas(uint32_t id) { _Was = id; }

        /// <summary>
        /// Port-only (Redux HD): the guest's join card (one with rules) says its game has <paramref name="features"/>
        /// (MCMatchFeature bits), as this build's does; without, none, as an earlier build's.
        /// </summary>
        void SayItHas(uint32_t features) { _Features = features; }

        /// <summary>
        /// Port-only (Redux HD): the guest's join card (one with rules) says its game plays the fan campaigns of
        /// <paramref name="keys"/> in co-op (MCCoopPackages::Keys); without, none, as a game with none of them.
        /// </summary>
        void SayItPlays(std::vector<uint32_t> keys) { _Packages = std::move(keys); }

        /// <summary>
        /// Said before it joins: this game never takes the session over, as a launcher's joined through its own computer.
        /// </summary>
        void NeverTakesOver() { _DirectPlay.NeverTakeOver(); }

        /// <summary>
        /// Joins the session at <paramref name="address"/> (the game's <paramref name="host"/> pumped meanwhile), and
        /// pings as a game's guest does once its room's screen is up (<see cref="Ping"/>), unless
        /// <paramref name="pings"/> is false: a game still on its way to the room. A host that refuses it at the door
        /// says why (<see cref="Refusal"/>), and the link is closed.
        /// </summary>
        bool Join(MCDirectPlay& host, std::string_view address, bool pings = true);

        /// <summary>
        /// Pings every player for a while, as a game's guest does from its room's screen as it opens: the host then shows
        /// it the room. Often, as the game's frames go by faster than the clock here: the first pings may reach the host
        /// before it has taken in this guest's arrival, and go unheard.
        /// </summary>
        void Ping() { _PingUntil = std::chrono::steady_clock::now() + PingTime; }

        /// <summary>What the host said its refusal at the door was for (the options' names), if it refused one.</summary>
        const std::string& Refusal() const { return _Refusal; }

        /// <summary>The session's instance as the guest found it to join (DirectPlay's random one; none before).</summary>
        const _GUID& Instance() const { return _Instance; }

        /// <summary>The last match options message the host sent, if any.</summary>
        std::optional<MCMPMatchOptionsMessage> MatchOptions();

        /// <summary>
        /// Port-only (Redux HD): what the host's last match options message said the map needs after the options; none
        /// from a host whose message doesn't say it, or before one.
        /// </summary>
        uint32_t MatchFeatures();

        /// <summary>The last players' rules message the host sent, if any.</summary>
        std::optional<MCMPPlayersRulesMessage> PlayersRules();

        /// <summary>
        /// Says to the host (player <paramref name="hostId"/>) that this guest's build plays by
        /// <paramref name="rules"/>, as a game's rules message does (sent from the listener, which owns the connection).
        /// </summary>
        void SendRules(uint32_t hostId, uint32_t rules) { SendRulesTo(hostId, rules); }

        /// <summary>
        /// Port-only (Redux HD): <see cref="SendRules"/> with the features its game has after them
        /// (<paramref name="features"/>), as this build's rules message says them.
        /// </summary>
        void SendRules(uint32_t hostId, uint32_t rules, uint32_t features);

        /// <summary>
        /// Says <paramref name="text"/> to all in the room's chat, to player <paramref name="to"/>, as a game's chat line
        /// is sent: marked <paramref name="kind"/> after its NUL as this build marks it (MCChatKind), or unmarked, as an
        /// earlier build's or 1998's.
        /// </summary>
        void SendChat(uint32_t to, std::string_view text, std::optional<MCChatKind> kind)
        {
            SendChatLine(to, text, kind, true);
        }

        /// <summary>
        /// Says <paramref name="text"/> to player <paramref name="to"/> as a line to their team, as a game sends one to each
        /// teammate (MCMultiPlayer::SayInChat).
        /// </summary>
        void SendTeamChat(uint32_t to, std::string_view text) { SendChatLine(to, text, MCChatKind::Said, false); }

        /// <summary>
        /// Puts <paramref name="force"/> in this guest's share of its team's drop, telling every player, as its game's
        /// briefing does (MCLogistics::SendAddMechMessage).
        /// </summary>
        void SendDeploy(const MCDeployForce& force);

        /// <summary>The host's messages taking every player to the session screen (its room shown again).</summary>
        int32_t SessionScreens() const { return _SessionScreens; }

        /// <summary>Leaves the session: the listener stops once what waits to be sent is out, and the link closes.</summary>
        void Leave() { Disconnect(); }

        /// <summary>
        /// Verifies the host's guaranteed messages from now on, as a game's linkup does: for a test that sends it many. A
        /// guest that verifies none is removed from the session once too many wait for it.
        /// </summary>
        void VerifyMessages() { _Verifies = true; }

        /// <summary>
        /// Answers the host's file inquiries from now on with <paramref name="value"/>, as a game's file report does
        /// (0: no file).
        /// </summary>
        void AnswerFiles(uint32_t value) { _FileAnswer = value; }

        /// <summary>
        /// What this guest's file reports say of its data after the name from now on (network/MCDataReport.h's bytes);
        /// none, as an earlier build's.
        /// </summary>
        void AnswerData(std::vector<uint8_t> answer);

        /// <summary>
        /// Keeps the host's file inquiries unanswered from now on, as a game slow to hash its data (or one that never
        /// answers) does, until <see cref="ReleaseFileAnswers"/>.
        /// </summary>
        void HoldFileAnswers() { _HoldAnswers = true; }

        /// <summary>
        /// Answers the inquiries kept (<see cref="HoldFileAnswers"/>), in the order they came, with
        /// <see cref="AnswerFiles"/>'s value as they're answered, and the next ones as they come.
        /// </summary>
        void ReleaseFileAnswers() { _HoldAnswers = false; }

        /// <summary>The host's messages telling this guest to load a mission, so far.</summary>
        int32_t MissionsLoaded() const { return _MissionsLoaded; }

        /// <summary>
        /// Keeps every message of <paramref name="type"/> the host sends from now on, each once (the host sends a
        /// guaranteed message again, byte for byte, until it is acknowledged): <see cref="Watched"/>.
        /// </summary>
        void Watch(MCMPMessageType type);

        /// <summary>The messages of <paramref name="type"/> (one <see cref="Watch"/> named), in the order they came.</summary>
        std::vector<std::vector<uint8_t>> Watched(MCMPMessageType type);

        /// <summary>
        /// Every message of <paramref name="type"/> (one <see cref="Watch"/> named) as it came and from whom, in order, one
        /// that came again among them (<see cref="Watched"/> has it once).
        /// </summary>
        std::vector<MCHeard> Heard(MCMPMessageType type);

        /// <summary>What the chat's messages said (<see cref="Watch"/> asked to keep them), in the order they came.</summary>
        std::vector<std::string> ChatHeard();

        /// <summary>
        /// Sends <paramref name="message"/> to player <paramref name="to"/> as a game's would (from the listener, which
        /// owns the connection).
        /// </summary>
        template <typename Message> void SendTo(uint32_t to, Message message) { Send(to, message); }

        /// <summary>
        /// Port-only (Redux HD; the workspace's SPEC-coop.md, "Joining"): asks the co-op room's host
        /// <paramref name="to"/> (this test's game) for a seat as the copy whose seat secret (MCCoopSeatSecret) is
        /// <paramref name="secret"/>: its key in the room's campaign, signing the room's campaign, nonce and host key
        /// (MCCoopSignedAsk) as the host's table says them, as a game's guest does once told the seats.
        /// </summary>
        void AskSeat(uint32_t to, std::string_view secret);

        /// <summary>
        /// Asks host <paramref name="to"/> for a seat with <paramref name="seat"/> as it is (a co-op seat's ask,
        /// MCCoopSeatMessage). Port-only (SPEC-coop.md, "Hosting"): each ask counted as a game counts its guaranteed
        /// messages (MCFidpPlayer's OutgoingSendCount), the count at every player number's place, the host's among
        /// them: the host takes a count once, so an ask again (the room switched to another campaign) is the next.
        /// </summary>
        void AskSeat(uint32_t to, const MCCoopSeatAsk& seat) { SendCounted(to, MCCoopSeatMessage(seat)); }

    private:
        /// <summary><see cref="SendChat"/>'s line, said to everyone (<paramref name="toAll"/>) or to the team.</summary>
        void SendChatLine(uint32_t to, std::string_view text, std::optional<MCChatKind> kind, bool toAll);

        /// <summary>Sends <paramref name="message"/> counted as a game counts its guaranteed ones (<see cref="AskSeat"/>).</summary>
        void SendCounted(uint32_t to, std::vector<uint8_t> message);

        /// <summary>
        /// Verifies each guaranteed message from <paramref name="from"/>, as a game's linkup does, once asked to
        /// (<see cref="VerifyMessages"/>) or from the first co-op seat table on (those before it then, too): a co-op
        /// save's pieces go only as the ones before are verified (MCSessionManager::SendInTurn). Otherwise it verifies none.
        /// </summary>
        void Verify(uint32_t from, std::span<const uint8_t> message);

        /// <summary>
        /// Says a co-op save is taken once its last piece comes (the first time it does), as a game's guest does
        /// (MCCoopOp::SaveTaken): the host's room waits for it.
        /// </summary>
        void SaySaveTaken(uint32_t from, std::span<const uint8_t> message);

        /// <summary>
        /// How long a guest pings (<see cref="Ping"/>), and how often: as long as a test waits for an answer. A host
        /// hears no ping from a player it hasn't taken in yet, and a slow machine's host takes a guest in after its
        /// frames, which may be seconds (the game's own room screen pings for three; a host that heard none shows the
        /// guest the room after five).
        /// </summary>
        static constexpr std::chrono::seconds PingTime = AnswerWait;
        static constexpr std::chrono::milliseconds PingEvery{5};

        void Take(uint32_t from, std::span<const uint8_t> message) override;

        /// <summary>
        /// Keeps <paramref name="message"/> from player <paramref name="from"/> if it is of a watched type, each time it comes.
        /// </summary>
        void KeepWatched(uint32_t from, std::span<const uint8_t> message);

        /// <summary>A ping, while <see cref="Ping"/>'s time lasts; the inquiries kept, once no longer held.</summary>
        void EachPass() override;

        /// <summary>
        /// Answers <paramref name="message"/> from player <paramref name="from"/> if it is a file inquiry (the file
        /// report: <see cref="AnswerFiles"/>'s value and the name asked about), and counts a load mission. The host sends
        /// a guaranteed message again until it is acknowledged, which this guest never does: each is taken once from
        /// its sender (a room rolled over to another host may send the same bytes again).
        /// </summary>
        void Answer(uint32_t from, std::span<const uint8_t> message);

        /// <summary>
        /// The file report to player <paramref name="from"/>'s inquiry about <paramref name="name"/>:
        /// <see cref="AnswerFiles"/>'s value and the name.
        /// </summary>
        void SendFileReport(uint32_t from, const std::string& name);

        /// <summary>
        /// Keeps <paramref name="message"/> if it is the host's match options or players' rules, the first time it comes:
        /// the host sends a guaranteed message again, byte for byte, until it is acknowledged, so an older one's
        /// re-send would stand for the newest.
        /// </summary>
        void Keep(std::span<const uint8_t> message);

        std::string _Name;
        /// <summary>The rules the guest's join card says, if it sends one, and the player it says it was (0 none).</summary>
        std::optional<uint32_t> _Card;
        /// <summary>Port-only (Redux HD): the features its join card says its game has (<see cref="SayItHas"/>).</summary>
        uint32_t _Features = 0;
        /// <summary>Port-only (Redux HD): the fan campaigns its join card says it plays (<see cref="SayItPlays"/>).</summary>
        std::vector<uint32_t> _Packages;
        uint32_t _Was = 0;
        /// <summary>The host's refusal at the door (the test's thread's own, as is the join), and the session joined.</summary>
        std::string _Refusal;
        _GUID _Instance{};
        std::optional<MCMPMatchOptionsMessage> _MatchOptions;
        /// <summary>Port-only (Redux HD): the map's needs the last match options message said (<see cref="MatchFeatures"/>).</summary>
        uint32_t _MatchFeatures = 0;
        std::optional<MCMPPlayersRulesMessage> _PlayersRules;
        /// <summary>The host's messages taking every player to the session screen.</summary>
        std::atomic<int32_t> _SessionScreens = 0;
        /// <summary>What the guest's file reports say (<see cref="AnswerFiles"/>).</summary>
        std::atomic<uint32_t> _FileAnswer = 0;
        std::vector<uint8_t> _DataAnswer;
        /// <summary>Port-only (Redux HD): the seats asked for so far (<see cref="AskSeat"/>), its next ask's count.</summary>
        std::atomic<uint8_t> _Counted = 0;
        /// <summary>The saves' last pieces taken (<see cref="SaySaveTaken"/>), as they came.</summary>
        std::set<std::vector<uint8_t>> _LastPieces;
        /// <summary>This guest's number in the session (-1 until told), whether it verifies its messages, and the counts to verify (<see cref="Verify"/>).</summary>
        int32_t _Number = -1;
        std::atomic<bool> _Verifies = false;
        std::vector<uint8_t> _ToVerify;
        /// <summary>The load missions the host sent.</summary>
        std::atomic<int32_t> _MissionsLoaded = 0;
        /// <summary>
        /// Whether the file inquiries are held unanswered (<see cref="HoldFileAnswers"/>), and the ones kept, each its
        /// sender and the file asked about (the listener's own).
        /// </summary>
        std::atomic<bool> _HoldAnswers = false;
        std::vector<std::pair<uint32_t, std::string>> _HeldInquiries;
        /// <summary>The inquiries and load missions taken, and the messages kept (the listener's own).</summary>
        std::set<std::vector<uint8_t>> _Taken;
        std::set<std::vector<uint8_t>> _Kept;
        /// <summary>The messages of the watched types taken, and kept by type.</summary>
        std::set<std::vector<uint8_t>> _WatchedTaken;
        std::map<uint16_t, std::vector<MCHeard>> _WatchedMessages;
        /// <summary>Until when the guest pings (<see cref="Ping"/>), and its next ping (the listener's own).</summary>
        std::atomic<std::chrono::steady_clock::time_point> _PingUntil{};
        std::chrono::steady_clock::time_point _NextPing{};
    };

    /// <summary>
    /// A room's host on the test's side, for the game to join as a lobby's guest: it hosts a session on the loopback
    /// and takes in what it is sent on a thread of its own, counting the guests' Updating messages.
    /// </summary>
    class Host final : public Peer
    {
    public:
        /// <summary>
        /// The longest name <see cref="SendStart"/> (a mission's) and <see cref="SendLoadMission"/> (a room packet's
        /// path) send, with its NUL.
        /// </summary>
        static constexpr size_t MaxMissionName = 96;
        /// <summary>The most players a room holds.</summary>
        static constexpr uint32_t MaxPlayers = 6;

        Host() = default;
        ~Host() override { StopListening(); }

        Host(const Host&) = delete;
        Host& operator=(const Host&) = delete;

        /// <summary>
        /// Hosts session <paramref name="session"/> on <paramref name="port"/> as player <paramref name="name"/>, with
        /// <paramref name="flags"/> (DPSESSION_*: a started room's), for <paramref name="places"/> players.
        /// </summary>
        bool Open(std::string_view port, std::string name, std::string session, uint32_t flags = 0,
                  uint32_t places = MaxPlayers);

        /// <summary>
        /// Port-only (Redux HD): its session has the three groups a host's game makes (MCMultiPlayer::CreateSession), said
        /// before <see cref="Open"/>.
        /// </summary>
        void MakesGroups() { _MakesGroups = true; }

        /// <summary>
        /// Port-only (Redux HD; the workspace's SPEC-launcher-route.md): its session takes MCO's launcher's guests'
        /// sign-ins, as this build's launcher's host's does, said before <see cref="Open"/>.
        /// </summary>
        void TakesSignIns()
        {
            _DirectPlay.SetSignIns([](uint32_t) { return true; });
        }

        /// <summary>
        /// Port-only (Redux HD): sets player <paramref name="to"/> up as a host's game does once it has numbered it: the
        /// groups' ids, guaranteed, the next such message to it after its number (<see cref="SendNumbers"/>).
        /// </summary>
        void SendSetup(uint32_t to);

        /// <summary>Closes the room to new players, as a host's GO does (on the listener, which owns the connection).</summary>
        void Lock() { _AdmitWanted = Admit::Close; }

        /// <summary>Opens the room to new players again, as a host's restart called off does (on the listener).</summary>
        void Unlock() { _AdmitWanted = Admit::Open; }

        /// <summary>
        /// Refuses every joiner at the door from now on, saying it lacks <paramref name="options"/> (the options' names),
        /// as a host whose match its game can't play does.
        /// </summary>
        void RefuseWith(std::string options);

        /// <summary>
        /// The rules each joiner's join card said, in the order they came to the door (none for a join without one).
        /// </summary>
        std::vector<std::optional<uint32_t>> Cards();

        /// <summary>Port-only (Redux HD): the player each joiner's card said it was (MCJoinCardWas), by its join.</summary>
        std::vector<std::optional<uint32_t>> CardsWas();

        /// <summary>The players who joined, by id, as DirectPlay announced them.</summary>
        std::vector<uint32_t> Joined();

        /// <summary>
        /// Port-only (Redux HD): whether a machine in its session would take it over should this host go
        /// (MCDirectPlay::HasSuccessor), as the listener last saw it.
        /// </summary>
        bool HasSuccessor() const { return _HasSuccessor; }

        /// <summary>
        /// The guests whose games said, as their rooms opened, that they seat a player who joins after them
        /// (MCMPMessageType::SeatsInPlace), by id, each once.
        /// </summary>
        std::set<uint32_t> SeatingGuests();

        /// <summary>Ends the session once what waits to be sent is out, as the host's game quitting does.</summary>
        void Close() { Disconnect(); }

        /// <summary>
        /// Port-only (Redux HD): leaves the session to its next machine once what waits to be sent is out, as a host's DONE
        /// in its rematch's room does.
        /// </summary>
        void HandOn();

        /// <summary>Sends <paramref name="message"/> to player <paramref name="to"/> (0: everyone), as the host.</summary>
        template <typename Message> void SendTo(uint32_t to, Message message) { Send(to, message); }

        /// <summary>
        /// Tells player <paramref name="to"/> to start <paramref name="mission"/> (a bare name), as a host's START does,
        /// though not guaranteed (the game takes it either way).
        /// </summary>
        void SendStart(uint32_t to, std::string_view mission) { SendName(to, MCMPMessageType::Start, mission); }

        /// <summary>
        /// Tells player <paramref name="to"/> to load room packet <paramref name="path"/> (as a host's MissionFile has
        /// it: the save folder's NAME.mpk), as a host's CHOOSE MAP does once its players have the file, though not
        /// guaranteed (the game takes it either way).
        /// </summary>
        void SendLoadMission(uint32_t to, std::string_view path) { SendName(to, MCMPMessageType::LoadMission, path); }

        /// <summary>
        /// Puts player <paramref name="player"/> on <paramref name="team"/> (1 or 2) in <paramref name="slot"/>, telling
        /// player <paramref name="to"/>, as a host's session screen does (not guaranteed).
        /// </summary>
        void SendJoinTeam(uint32_t to, uint32_t player, int8_t team, int8_t slot);

        /// <summary>Tells player <paramref name="to"/> the scenario starts, as a host's game does from the mech bay.</summary>
        void SendPrepareScenario(uint32_t to);

        /// <summary>
        /// Numbers <paramref name="players"/> from 0 in their order, this host the session's server, telling player
        /// <paramref name="to"/>, as a host's session does as a player joins (MCSessionManager's PlayerNumbers): the
        /// player's game knows who hosts and each player's colour.
        /// </summary>
        void SendNumbers(uint32_t to, std::span<const uint32_t> players);
        void SendNumbers(uint32_t to, std::initializer_list<uint32_t> players)
        {
            SendNumbers(to, std::span(players.begin(), players.size()));
        }

        /// <summary>
        /// Gives team <paramref name="team"/> (1 or 2) tech base <paramref name="techBase"/>, telling player
        /// <paramref name="to"/>, as a host's room does (not guaranteed).
        /// </summary>
        void SendTechBase(uint32_t to, int8_t team, int8_t techBase);

        /// <summary>
        /// Shows player <paramref name="to"/> the room again, afresh (its teams and map cleared), as a host does for a
        /// player joining or rejoining and a rematch's guests back (MCRoomModel::ShowRoomAgain; not guaranteed): its
        /// mission's name follows once every player has the file (<see cref="SendLoadMission"/>).
        /// </summary>
        void SendRoomAgain(uint32_t to) { SendTwoLongs(to, MCMPMessageType::SwitchScreen, SwitchToRoom, 0); }

        /// <summary>
        /// Says to player <paramref name="to"/> that this host's build plays by <paramref name="rules"/>, as a game's
        /// rules message does.
        /// </summary>
        void SendRules(uint32_t to, uint32_t rules) { SendRulesTo(to, rules); }

        /// <summary>
        /// Asks player <paramref name="to"/> whether it has mission file <paramref name="name"/>, as a host's room does
        /// (MCMultiPlayer::SendFileInquiry: the name right after the header).
        /// </summary>
        void SendFileInquiry(uint32_t to, std::string_view name);

        /// <summary>
        /// The file reports taken so far, each once (a guaranteed message comes again until acknowledged, which this
        /// host never does): the mission file named and the report's value.
        /// </summary>
        std::set<std::pair<std::string, uint32_t>> FileReports();

        /// <summary>What followed the name in the newest file report on each mission file (network/MCDataReport.h).</summary>
        std::map<std::string, std::vector<uint8_t>> DataAnswers();

    private:
        /// <summary>A host's game's groups (MCMultiPlayer.cpp's): everyone's, the Inner Sphere's and the Clan's.</summary>
        static constexpr std::array<std::string_view, 3> GroupNames = {"AllPlayerGroup", "InnerSphereGroup",
                                                                       "ClanGroup"};

        /// <summary>Makes the session's groups, before the listener owns the connection; whether each was made.</summary>
        bool CreateGroups();

        /// <summary>A SwitchScreen's screen: the room.</summary>
        static constexpr int32_t SwitchToRoom = 1;

        /// <summary>Sends player <paramref name="to"/> a two-value message of <paramref name="type"/>.</summary>
        void SendTwoLongs(uint32_t to, MCMPMessageType type, int32_t value1, int32_t value2);

        /// <summary>
        /// Sends player <paramref name="to"/> a file name message of <paramref name="type"/> naming
        /// <paramref name="name"/>.
        /// </summary>
        void SendName(uint32_t to, MCMPMessageType type, std::string_view name);

        /// <summary>
        /// Counts <paramref name="message"/> from <paramref name="from"/> if it is a guest's Updating or a player joining,
        /// and keeps a guest's word that it seats in place, and a file report.
        /// </summary>
        void Take(uint32_t from, std::span<const uint8_t> message) override;

        /// <summary>The room closed to new players, or opened to them again, when the test asked.</summary>
        void EachPass() override;

        /// <summary>What the test wants of the room's new players: as it is, closed out, or let in.</summary>
        enum class Admit : uint8_t
        {
            AsIs,
            Close,
            Open
        };

        std::vector<uint32_t> _Joined;
        std::set<uint32_t> _SeatingGuests;
        std::set<std::pair<std::string, uint32_t>> _FileReports;
        std::map<std::string, std::vector<uint8_t>> _DataAnswers;
        /// <summary>The joiners' cards' rules, and the refusal every joiner gets (none: each is let in).</summary>
        std::vector<std::optional<uint32_t>> _Cards;
        std::vector<std::optional<uint32_t>> _CardsWas;
        std::optional<std::string> _RefuseWith;
        /// <summary>The session as hosted, and what the test wants of its new players.</summary>
        DPSESSIONDESC2 _Desc{};
        std::atomic<Admit> _AdmitWanted = Admit::AsIs;
        std::atomic<bool> _HasSuccessor = false;
        /// <summary>Whether its session has groups (<see cref="MakesGroups"/>), and their ids (as GroupNames has them).</summary>
        bool _MakesGroups = false;
        std::array<uint32_t, GroupNames.size()> _Groups{};
    };

    /// <summary>
    /// Whether the session has these players alone on each team: its two groups, which an earlier build's game talks to
    /// its team by and counts its players by.
    /// </summary>
    bool TeamsAre(const std::set<uint32_t>& team1, const std::set<uint32_t>& team2);

    /// <summary>A player's id, and the name a recorded message's bytes give it (<see cref="DescribedMessages"/>).</summary>
    using MCNamedId = std::pair<uint32_t, std::string_view>;

    /// <summary>
    /// The high word of the ids of a session whose messages a test records (MCDirectPlay::SetIdsHighWordForTests, set
    /// before it hosts), as <see cref="DescribedMessages"/> takes any 4 bytes ending in it for an id: of the 4096
    /// DirectPlay picks from at random, 32 misread the LAN room's messages (0x003f its players' rules, 3f7fffff and a 00
    /// after them, as "{id 32767}"). This one's bytes are in none of them.
    /// </summary>
    constexpr uint16_t RecordedIdsHighWord = 0x0cc6;

    /// <summary>
    /// The messages a guest recorded (<see cref="Peer::RecordAll"/>), a line each: its type, then its bytes in hex, as
    /// the session's ids differ from run to run (platform/MCDirectPlay.cpp: they start at a high word, the session's
    /// <paramref name="idBase"/>, the host's id's: random, unless the test fixed it at <see cref="RecordedIdsHighWord"/>):
    /// each of <paramref name="ids"/> in them (4 bytes, as the wire has it) written as its name in braces, and any other
    /// of the session's (a group's) as "{id n}", n its low word; the session's random <paramref name="instance"/>
    /// (DirectPlay's session description) as "{session}", never read into as an id.
    /// </summary>
    std::vector<std::string> DescribedMessages(const std::vector<std::vector<uint8_t>>& messages,
                                               std::span<const MCNamedId> ids, uint32_t idBase, const _GUID& instance);

    /// <summary>The messages' types, in order (<see cref="Peer::Recorded"/>).</summary>
    std::vector<uint16_t> RecordedTypes(const std::vector<std::vector<uint8_t>>& messages);

    /// <summary>A 64-bit FNV-1a of <paramref name="lines"/>, each ended by a line break.</summary>
    uint64_t LinesDigest(std::span<const std::string> lines);

    /// <summary>
    /// Checks that <paramref name="guest"/> recorded the messages of types <paramref name="types"/> in that order, their
    /// bytes (<see cref="DescribedMessages"/> with <paramref name="ids"/>, <paramref name="idBase"/> and
    /// <paramref name="instance"/>) of digest <paramref name="digest"/>; when not, prints what it recorded, a line each,
    /// the types and the digest, for the test to take as its new record.
    /// </summary>
    void CheckRecorded(Guest& guest, std::span<const MCNamedId> ids, uint32_t idBase, const _GUID& instance,
                       std::span<const uint16_t> types, uint64_t digest);

    /// <summary>Whether this game says its room stays open from one match to the next, for as long as this lives.</summary>
    class SaysKeepsRoom
    {
    public:
        explicit SaysKeepsRoom(bool says = true) : _Said(MCSayKeepsRoomForTests(says)) {}
        ~SaysKeepsRoom() { MCSayKeepsRoomForTests(_Said); }

        SaysKeepsRoom(const SaysKeepsRoom&) = delete;
        SaysKeepsRoom& operator=(const SaysKeepsRoom&) = delete;

    private:
        bool _Said;
    };

    /// <summary>
    /// Another game of the running test's, in a process of its own (MCTest::StartPeer: the same test, told its role by the
    /// options), waited for as this goes.
    /// </summary>
    class PeerProcess
    {
    public:
        /// <param name="who">Whose game it is, over what it printed when its test failed.</param>
        /// <param name="options">The options that tell the test its role.</param>
        /// <param name="life">The most it runs, past the ten minutes a peer has (MCTest::StartPeer).</param>
        PeerProcess(std::string_view who, std::vector<std::pair<std::string, std::string>> options,
                    std::optional<std::chrono::seconds> life = std::nullopt)
            : _Who(who), _End(MCTest::StartPeer(MCTest::CurrentTestName(), std::move(options), std::nullopt, life))
        {
        }

        ~PeerProcess();

        PeerProcess(const PeerProcess&) = delete;
        PeerProcess& operator=(const PeerProcess&) = delete;

        /// <summary>Whether it has ended.</summary>
        bool Ended() const { return _End.wait_for(std::chrono::seconds(0)) == std::future_status::ready; }

        /// <summary>
        /// Whether its test passed (once it has ended), printing what it said when it didn't, or
        /// <paramref name="always"/>. Asked once.
        /// </summary>
        bool Passed(bool always = false);

    private:
        std::string _Who;
        std::future<MCTest::PeerResult> _End;
    };

    /// <summary>
    /// Makes the booted mission a match on the loopback, hosted at <paramref name="port"/> by this game, player 0
    /// named <paramref name="name"/>, in session <paramref name="session"/> of <paramref name="places"/> players: its
    /// game, the server.
    /// </summary>
    std::shared_ptr<MCMultiPlayer> HostMatch(std::string_view port, std::string_view name, std::string_view session,
                                             int32_t places);

    /// <summary>
    /// Boots the game as a lobby's host on <paramref name="port"/> (straight into its room, the session screen) and has
    /// <paramref name="guests"/> join it; whether the room came to show them all (the host shows it again for each).
    /// </summary>
    bool HostLobbyRoom(std::string_view port, std::initializer_list<std::reference_wrapper<Guest>> guests);

    /// <summary>
    /// Waits for the host's room to show <paramref name="guest"/>, just joined, and to be shown to it; the guest in every
    /// player's group from the first, as a game is once told the groups. Put there after the wait, it missed what the
    /// room asked the group just before, on a busy machine: whether it has the mission, and the room waited on.
    /// </summary>
    void IntoRoom(const Guest& guest);

    /// <summary>A guest's place in the match the game's room plans: its team (1 or 2) and its slot on it.</summary>
    struct MCRoomPlace
    {
        std::reference_wrapper<Guest> Player;
        int32_t Team = 0;
        int32_t Slot = 0;
    };

    /// <summary>
    /// The room's match planned by its host, this game: its player (in the first slot of <paramref name="myTeam"/>) and
    /// <paramref name="guests"/> (all in the room) on their teams, <paramref name="mission"/> (a bare name) picked, its
    /// file the guests' too, and the room's BEGIN PLANNING pressed, until the match's briefing shows.
    /// <paramref name="inRoom"/> runs before the press, <paramref name="onTheWay"/> after it, the briefing yet to show.
    /// </summary>
    void PlanFromRoom(int32_t myTeam, std::span<const MCRoomPlace> guests, std::string_view mission,
                      const std::function<void(MCRoomScreen&)>& inRoom = {},
                      const std::function<void()>& onTheWay = {});

    /// <summary>
    /// A game's word to the host <paramref name="hostId"/> of <paramref name="type"/> (its BEGIN MISSION's, or its load
    /// done), sent for <paramref name="guest"/>, the match's player number <paramref name="number"/>.
    /// </summary>
    void SendCheckIn(Guest& guest, uint32_t hostId, MCMPMessageType type, int32_t number);

    /// <summary>
    /// A deploy message's unit (<see cref="Guest::SendDeploy"/>): <paramref name="model"/> made over with its components,
    /// for <paramref name="team"/>'s drop slot <paramref name="slot"/> (MCDeploy::Slots), its MechWarrior number
    /// <paramref name="pilot"/> in netwars.rsp's list.
    /// </summary>
    MCDeployForce DeployForceOf(const MCLogMech& model, int32_t team, size_t slot, uint8_t pilot);

    /// <summary>A move order to <paramref name="goal"/>, as a click on the ground gives it.</summary>
    MCTacticalOrder MoveOrder(const MCVector3D& goal);

    /// <summary>
    /// A move order to <paramref name="goal"/> from <paramref name="guest"/>'s game, player number
    /// <paramref name="player"/>, for its units in <paramref name="slots"/>, as it sends one to the server's, with
    /// <paramref name="flags"/> (MCMPPlayerOrderMessage::Flags).
    /// </summary>
    void SendMoveOrder(Guest& guest, int8_t player, std::span<const int32_t> slots, const MCVector3D& goal,
                       uint8_t flags = 0);

    /// <summary>
    /// <paramref name="player"/>'s game, or <paramref name="host"/>'s, whose session the next machine then runs, gone as
    /// the room's match (or co-op mission) starts: this game, on its way to the briefing, reads it before the briefing
    /// shows.
    /// </summary>
    void GoneBeforeBriefing(Guest& player);
    void GoneBeforeBriefing(Host& host);

    /// <summary>
    /// Checks that the planning goes on: the briefing up with nothing said over it, now and past the five seconds after
    /// which 1998's message that a player has left ends the game (LostPlayerHandler).
    /// </summary>
    void PlanningGoesOn();

    /// <summary>
    /// <paramref name="guest"/> joins the game's room at <paramref name="address"/> as this build's game does: its rules,
    /// then its word that it seats a player who joins after it (MCMPMessageType::SeatsInPlace) as its room opens, then
    /// its pings (its room up); whether the game's room came to show it (unless <paramref name="untilShown"/> is false:
    /// whether the host took its word). A game's guaranteed words wait until the host has numbered it
    /// (MCSessionManager's PreIDServerMessages); this peer's plain ones wait until the host knows it.
    /// </summary>
    bool JoinSeatingInPlace(Guest& guest, std::string_view address, bool untilShown = true);

    /// <summary>
    /// A player named <paramref name="name"/> joined to the room this game hosts at <paramref name="address"/>, put on team
    /// <paramref name="team"/> at <paramref name="slot"/>: the chat's TEAM needs someone else on the player's team.
    /// </summary>
    std::unique_ptr<Guest> JoinOnTeam(std::string_view name, std::string_view address, int8_t team, int8_t slot);

    /// <summary>
    /// Port-only (the workspace's SPEC-coop.md, "Joining"): the seat secret (MCCoopSeatSecret) of the copy whose key
    /// <see cref="KeepCoopCopy"/> keeps seat <paramref name="seat"/> (past the first) for, and a test guest asks as.
    /// </summary>
    std::string CoopSecretFor(size_t seat);

    /// <summary>
    /// Port-only (the workspace's SPEC-coop.md, "Seats and the save"): a new co-op campaign's seats begun: its id given
    /// first (each campaign's keys are its own), this game seated in the first as <paramref name="name"/>, player
    /// <paramref name="player"/>, by its key, as MCCoopSession::HostNew seats it.
    /// </summary>
    MCCoopCampaign OwnCoopCampaign(std::string_view name, uint32_t player);

    /// <summary>
    /// Port-only (the workspace's SPEC-coop.md, "Hosting"): a co-op campaign of <paramref name="campaign"/>'s kept as a
    /// game keeps one at a mission's end (MCCoopCampaign::KeepCopy), its seats <paramref name="names"/>' (this game's
    /// player first), at mission <paramref name="mission"/> (its index); its id. Its start dealt loads the campaign's
    /// start into the game, which is left as the main menu finds it: no campaign loaded. Port-only ("Joining", "Seats
    /// and the save"): each seat kept by its key: the key in the campaign of the game whose seat secret
    /// <paramref name="copies"/> gives for the seat, else this game's (the first) or CoopSecretFor's.
    /// </summary>
    std::string KeepCoopCopy(MCSaves::MCCampaign campaign, std::span<const std::string_view> names, int32_t mission,
                             std::span<const std::string> copies = {});

    /// <summary>Port-only (the r16 review): where a copy blocked (<see cref="BlockCoopCopy"/>) waits, beside its place.</summary>
    inline constexpr std::string_view BlockedCopySuffix = ".held";

    /// <summary>The file of co-op campaign <paramref name="id"/>'s copy in this game's save folder.</summary>
    std::filesystem::path CoopCopyFile(std::string_view id);

    /// <summary>
    /// Port-only (the r16 review): where this game keeps co-op campaign <paramref name="id"/>'s copy, a folder made in
    /// place of the file (the copy there set aside): it can't be written, as on a full disk.
    /// </summary>
    void BlockCoopCopy(std::string_view id);

    /// <summary>Port-only (the r16 review): campaign <paramref name="id"/>'s copy as before <see cref="BlockCoopCopy"/>: its folder gone, the copy set aside back.</summary>
    void UnblockCoopCopy(std::string_view id);

    /// <summary>
    /// Port-only (the workspace's SPEC-coop.md, "Joining"): the co-op lists' shots' option (--coop-list-shots 1 with
    /// --shots <folder>): INTERNET's and LAN's co-op rooms at the frames' window.
    /// </summary>
    inline constexpr std::string_view CoopListShotsOption = "coop-list-shots";

    /// <summary>Port-only (the workspace's SPEC-coop.md): the window the co-op screens' frames are drawn at.</summary>
    inline constexpr MCMenusPictures::MCWindowSize CoopFramesWindow{1920, 1080};

    /// <summary>
    /// Port-only (the workspace's SPEC-coop.md): the game window at <see cref="CoopFramesWindow"/>, saved as
    /// <paramref name="name"/> (--shots), its hash printed; sized only now, as the menus' clicks before it land where
    /// the window's first size puts them.
    /// </summary>
    void CoopFramesShot(std::string_view name);

    /// <summary>
    /// Port-only (Redux HD; the workspace's SPEC-coop.md, "Hosting"): the most rows a co-op campaign list shows (HOST
    /// GAME's and CHOOSE CAMPAIGN's, coop_host.rml's and choose_campaign.rml's), the rest scrolled to; the co-op
    /// campaigns the long list's tests keep, more than it shows (New campaign under them).
    /// </summary>
    inline constexpr size_t CoopListRows = 4;

    inline constexpr size_t CoopListLongCopies = 7;

    inline constexpr const char* CoopListId = "coop-rows";

    /// <summary>
    /// Port-only (Redux HD; the workspace's SPEC-coop.md, "Hosting"): <paramref name="count"/> co-op campaigns of 1998's
    /// first campaign kept (<see cref="KeepCoopCopy"/>), their seats <paramref name="names"/>', the n-th at the campaign's
    /// n-th mission.
    /// </summary>
    void KeepCoopCopies(size_t count, std::span<const std::string_view> names);

    /// <summary>
    /// Port-only (Redux HD; the workspace's SPEC-coop.md, "Hosting"): <paramref name="screen"/>'s co-op campaign list of
    /// <paramref name="rows"/> rows, more than it shows, its first picked with the keys on it: <see cref="CoopListRows"/>
    /// rows show, the rail beside them, the well inside its column and over what follows it, the fade at its foot; Down
    /// to the last, each row picked whole in view, the fade gone at the end; the wheel over the list scrolls it back up,
    /// the fade again. <paramref name="settle"/> runs the game after each press.
    /// </summary>
    void CheckLongCoopList(const MCRmlScreen& screen, size_t rows, const std::function<void()>& settle);
}
