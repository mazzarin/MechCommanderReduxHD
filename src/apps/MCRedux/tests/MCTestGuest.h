#pragma once

#include "MCMenusPictures.h"
#include "MCTest.h"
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

// The tests' side of a multiplayer session the game hosts: a second player joining over the loopback with DirectPlay's
// stand-in (platform/MCDirectPlay.h), on a thread of its own, answering as a game's build would as far as a test asks.

namespace MCTestGuest
{
    /// <summary>
    /// How long a test waits for the network's answers (<see cref="SettleUntil"/>): they come in real time, slower on a
    /// loaded machine.
    /// </summary>
    inline constexpr std::chrono::seconds AnswerWait{10};

    /// <summary>
    /// What release 1's game (0.5.0 (724), 16543520) says it plays by, in its rules message once in the room: its join
    /// says nothing (it came before the join card).
    /// </summary>
    inline constexpr uint32_t ReleaseOneRules = 0x18001ffu;

    /// <summary>Selects the TCP/IP connection to <paramref name="address"/> ("host:port").</summary>
    inline uint32_t Connect(MCDirectPlay& directPlay, std::string_view address)
    {
        const auto provider = std::bit_cast<std::array<uint8_t, sizeof(_GUID)>>(MCDirectPlayGuids::DPSPGUID_TCPIP);
        std::vector<uint8_t> host(address.begin(), address.end());
        host.push_back(0);
        const std::array<DPCOMPOUNDADDRESSELEMENT, 2> elements{
            DPCOMPOUNDADDRESSELEMENT{MCDirectPlayGuids::DPAID_ServiceProvider,
                                     std::vector<uint8_t>(provider.begin(), provider.end())},
            DPCOMPOUNDADDRESSELEMENT{MCDirectPlayGuids::DPAID_INet, host}};
        return directPlay.InitializeConnection(MCDirectPlay::CreateCompoundAddress(elements), 0);
    }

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
        void SendRoomEnds(uint32_t to, int32_t how)
        {
            MCMPLongMessage message{};
            message.Header = PlainHeader(MCMPMessageType::RoomEnds);
            message.Value = how;
            Send(to, message);
        }

        /// <summary>What each host's word that its room ends said (an MCRoomEnd::MCHow's value), so far.</summary>
        std::vector<int32_t> RoomEnds()
        {
            const std::lock_guard lock(_Mutex);
            return _RoomEnds;
        }

        /// <summary>Whether this player's session was lost under it (DPSYS_SESSIONLOST: its host gone or ended it).</summary>
        bool Lost() const { return _Lost; }

        /// <summary>Whether this player's machine hosts the session, its host gone (DPSYS_HOST: the rollover came to it).</summary>
        bool Hosts() const { return _Hosts; }

        /// <summary>
        /// Holds this player's game back on the network from now on (<paramref name="held"/>): its listener does nothing,
        /// so what comes for it waits unread and it answers nothing, as a host slow to answer; or lets it go on.
        /// </summary>
        void Hold(bool held) { _Held = held; }

    protected:
        Peer() = default;
        virtual ~Peer() { StopListening(); }

        /// <summary>Takes in <paramref name="message"/> from player <paramref name="from"/> (on the listener).</summary>
        virtual void Take(uint32_t from, std::span<const uint8_t> message) = 0;

        /// <summary>Anything else the listener does each pass, after sending what waits.</summary>
        virtual void EachPass() {}

        /// <summary>Starts the listener, once in the session as player <paramref name="id"/>.</summary>
        void StartListening(uint32_t id)
        {
            _Id = id;
            _Stop = false;
            _Listener = std::thread(
                [this]
                {
                    while (!_Stop)
                    {
                        if (_Held)
                        {
                            SDL_Delay(1);
                            continue;
                        }

                        std::array<uint8_t, 4096> buffer{};
                        uint32_t size = 0;
                        uint32_t from = 0;
                        uint32_t to = 0;

                        while (_DirectPlay.Receive(from, to, DPRECEIVE_ALL, buffer, size) == DP_OK)
                        {
                            const std::span<const uint8_t> message =
                                std::span<const uint8_t>(buffer).first(std::min<size_t>(size, buffer.size()));
                            NoteSession(from, message);
                            Take(from, message);
                        }

                        SendWaiting();
                        EachPass();
                        _DirectPlay.Pump();
                        SDL_Delay(1);
                    }
                });
        }

        /// <summary>Stops the listener, if it runs.</summary>
        void StopListening()
        {
            _Stop = true;

            if (_Listener.joinable())
            {
                _Listener.join();
            }
        }

        /// <summary>Leaves the session once what waits to be sent is out, the link flushed before it closes.</summary>
        void Disconnect()
        {
            FinishSending();
            _DirectPlay.Close();
        }

        /// <summary>Sends what waits to be sent, the listener stopped after it, and flushes the link.</summary>
        void FinishSending()
        {
            constexpr int32_t MostWaits = 200;
            constexpr int32_t Flushes = 20;

            for (int32_t wait = 0; wait < MostWaits && Sending(); wait++)
            {
                SDL_Delay(1);
            }

            StopListening();

            for (int32_t flush = 0; flush < Flushes; flush++)
            {
                _DirectPlay.Pump();
                SDL_Delay(1);
            }
        }

        /// <summary>Leaves <paramref name="message"/> for the listener, which owns the connection, to send to <paramref name="to"/>.</summary>
        template <typename Message> void Send(uint32_t to, Message message) { SendBytes(to, LinkupBytes(message)); }

        /// <summary>
        /// Leaves the whole message <paramref name="bytes"/> (its header first, then what follows it) for the listener to
        /// send to <paramref name="to"/>.
        /// </summary>
        void SendBytes(uint32_t to, std::span<const uint8_t> bytes)
        {
            const std::lock_guard lock(_Mutex);
            _ToSend.emplace_back(to, std::vector<uint8_t>(bytes.begin(), bytes.end()));
        }

        /// <summary>
        /// Counts <paramref name="message"/> of <paramref name="type"/> if it is an Updating or a RestartOff, and keeps
        /// what a RoomEnds says; whether it was one of them.
        /// </summary>
        bool Counted(uint16_t type, std::span<const uint8_t> message)
        {
            if (type == static_cast<uint16_t>(MCMPMessageType::RoomEnds) && message.size() >= sizeof(MCMPLongMessage))
            {
                const std::lock_guard lock(_Mutex);
                _RoomEnds.push_back(ReadLinkupMessage<MCMPLongMessage>(message).Value);
                return true;
            }

            if (type == static_cast<uint16_t>(MCMPMessageType::Updating))
            {
                _Updatings++;
                return true;
            }

            if (type == static_cast<uint16_t>(MCMPMessageType::RestartOff))
            {
                _RestartOffs++;
                return true;
            }

            return false;
        }

        /// <summary>Sends player <paramref name="to"/> the rules this end's build plays by (not guaranteed).</summary>
        void SendRulesTo(uint32_t to, uint32_t rules)
        {
            MCMPLongMessage message{};
            message.Header = PlainHeader(MCMPMessageType::PlayerRules);
            message.Value = static_cast<int32_t>(rules);
            Send(to, message);
        }

        MCDirectPlay _DirectPlay;
        /// <summary>Guards the messages to send, and what the class made from it keeps of the messages taken in.</summary>
        std::mutex _Mutex;

    private:
        /// <summary>Sends <paramref name="type"/>, a header alone, to player <paramref name="to"/>.</summary>
        void SendNotice(uint32_t to, MCMPMessageType type)
        {
            MCMPLongMessage message{};
            message.Header = PlainHeader(type);
            Send(to, message);
        }

        /// <summary>
        /// Notes the system's messages that the session is lost, or this machine's to host (its type the first of its
        /// words).
        /// </summary>
        void NoteSession(uint32_t from, std::span<const uint8_t> message)
        {
            uint32_t type = 0;

            if (from == DPID_SYSMSG && message.size() >= sizeof(type))
            {
                std::memcpy(&type, message.data(), sizeof(type));
                _Lost = _Lost || type == DPSYS_SESSIONLOST;
                _Hosts = _Hosts || type == DPSYS_HOST;
            }
        }

        /// <summary>Whether messages wait to be sent.</summary>
        bool Sending()
        {
            const std::lock_guard lock(_Mutex);
            return !_ToSend.empty();
        }

        /// <summary>Sends the messages <see cref="Send"/> left.</summary>
        void SendWaiting()
        {
            std::vector<std::pair<uint32_t, std::vector<uint8_t>>> messages;

            {
                const std::lock_guard lock(_Mutex);
                messages.swap(_ToSend);
            }

            for (const auto& [to, bytes] : messages)
            {
                _DirectPlay.Send(_Id, to, 0, bytes);
            }
        }

        uint32_t _Id = 0;
        std::thread _Listener;
        std::atomic<bool> _Stop = false;
        /// <summary>The messages to send and to whom, until the listener sends them.</summary>
        std::vector<std::pair<uint32_t, std::vector<uint8_t>>> _ToSend;
        std::atomic<int32_t> _Updatings = 0;
        std::atomic<int32_t> _RestartOffs = 0;
        std::atomic<bool> _Lost = false;
        std::atomic<bool> _Hosts = false;
        /// <summary>Whether the listener is held back (<see cref="Hold"/>).</summary>
        std::atomic<bool> _Held = false;
        /// <summary>What each RoomEnds said (guarded by <see cref="_Mutex"/>).</summary>
        std::vector<int32_t> _RoomEnds;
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
        /// Said before it joins: this game never takes the session over, as a launcher's joined through its own computer.
        /// </summary>
        void NeverTakesOver() { _DirectPlay.NeverTakeOver(); }

        /// <summary>
        /// Joins the session at <paramref name="address"/> (the game's <paramref name="host"/> pumped meanwhile), and
        /// pings as a game's guest does once its room's screen is up (<see cref="Ping"/>), unless
        /// <paramref name="pings"/> is false: a game still on its way to the room. A host that refuses it at the door
        /// says why (<see cref="Refusal"/>), and the link is closed.
        /// </summary>
        bool Join(MCDirectPlay& host, std::string_view address, bool pings = true)
        {
            constexpr int32_t MostLooks = 40;

            if (Connect(_DirectPlay, address) != DP_OK)
            {
                return false;
            }

            DPSESSIONDESC2 found{};
            bool foundOne = false;

            for (int32_t attempt = 0; attempt < MostLooks && !foundOne; attempt++)
            {
                DPSESSIONDESC2 desc{};
                desc.dwSize = sizeof(desc);
                desc.guidApplication = MultiPlayerAppGuid;
                _DirectPlay.EnumSessions(
                    desc, 0,
                    [&](const DPSESSIONDESC2& session, uint32_t flags)
                    {
                        if ((flags & DPESC_TIMEDOUT) == 0)
                        {
                            found = session;
                            foundOne = true;
                        }

                        return false;
                    },
                    DPENUMSESSIONS_AVAILABLE);
                host.Pump();
                SDL_Delay(5);
            }

            if (!foundOne)
            {
                return false;
            }

            _Instance = found.guidInstance;

            if (WhilePumping(host, [&] { return _DirectPlay.Open(found, DPOPEN_JOIN | DPOPEN_RETURNSTATUS); }) != DP_OK)
            {
                return false;
            }

            const DPNAME name{_Name, std::nullopt};
            const std::vector<uint8_t> card =
                _Card.has_value() ? MCJoinCard(*_Card, _Was, _Features) : std::vector<uint8_t>();
            uint32_t id = 0;
            _Refusal.clear();

            if (WhilePumping(host, [&] { return _DirectPlay.CreatePlayer(id, name, card, 0); }) != DP_OK)
            {
                _Refusal = _DirectPlay.LastRefusal();
                _DirectPlay.Close();
                return false;
            }

            StartListening(id);

            if (pings)
            {
                Ping();
            }

            return true;
        }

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
        std::optional<MCMPMatchOptionsMessage> MatchOptions()
        {
            const std::lock_guard lock(_Mutex);
            return _MatchOptions;
        }

        /// <summary>
        /// Port-only (Redux HD): what the host's last match options message said the map needs after the options; none
        /// from a host whose message doesn't say it, or before one.
        /// </summary>
        uint32_t MatchFeatures()
        {
            const std::lock_guard lock(_Mutex);
            return _MatchFeatures;
        }

        /// <summary>The last players' rules message the host sent, if any.</summary>
        std::optional<MCMPPlayersRulesMessage> PlayersRules()
        {
            const std::lock_guard lock(_Mutex);
            return _PlayersRules;
        }

        /// <summary>
        /// Says to the host (player <paramref name="hostId"/>) that this guest's build plays by
        /// <paramref name="rules"/>, as a game's rules message does (sent from the listener, which owns the connection).
        /// </summary>
        void SendRules(uint32_t hostId, uint32_t rules) { SendRulesTo(hostId, rules); }

        /// <summary>
        /// Port-only (Redux HD): <see cref="SendRules"/> with the features its game has after them
        /// (<paramref name="features"/>), as this build's rules message says them.
        /// </summary>
        void SendRules(uint32_t hostId, uint32_t rules, uint32_t features)
        {
            MCMPPlayerRulesMessage message{};
            message.Header = PlainHeader(MCMPMessageType::PlayerRules);
            message.Value = static_cast<int32_t>(rules);
            message.Features = features;
            Send(hostId, message);
        }

        /// <summary>
        /// Says <paramref name="text"/> to all in the room's chat, to player <paramref name="to"/>, as a game's chat line
        /// is sent: marked <paramref name="kind"/> after its NUL as this build marks it (MCChatKind), or unmarked, as an
        /// earlier build's or 1998's.
        /// </summary>
        void SendChat(uint32_t to, std::string_view text, std::optional<MCChatKind> kind)
        {
            constexpr size_t MostText = 0xff;

            struct Said
            {
                MCMPChatMessage Chat{};
                std::array<uint8_t, MostText + 1 + MCChatTrailerSize> Text{};
            } message;

            message.Chat.Header = PlainHeader(MCMPMessageType::Chat);
            message.Chat.ToAll = 1;
            const std::string_view said = text.substr(0, MostText);
            std::ranges::copy(said, message.Text.begin());

            if (kind.has_value())
            {
                message.Text[said.size() + 1] = MCChatTrailerMark;
                message.Text[said.size() + 2] = static_cast<uint8_t>(*kind);
            }

            Send(to, message);
        }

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
        void AnswerData(std::vector<uint8_t> answer)
        {
            const std::lock_guard lock(_Mutex);
            _DataAnswer = std::move(answer);
        }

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
        void Watch(MCMPMessageType type)
        {
            const std::lock_guard lock(_Mutex);
            _WatchedMessages.try_emplace(static_cast<uint16_t>(type));
        }

        /// <summary>The messages of <paramref name="type"/> (one <see cref="Watch"/> named), in the order they came.</summary>
        std::vector<std::vector<uint8_t>> Watched(MCMPMessageType type)
        {
            const std::lock_guard lock(_Mutex);
            const auto watched = _WatchedMessages.find(static_cast<uint16_t>(type));
            return watched != _WatchedMessages.end() ? watched->second : std::vector<std::vector<uint8_t>>();
        }

        /// <summary>
        /// Keeps every message the host sends from now on (or player <paramref name="from"/> alone, as the game a room
        /// rolls over to), of every type but the link's own (acknowledgements, pings, latencies), in the order they
        /// come, each once (as <see cref="Watch"/>): <see cref="Recorded"/>.
        /// </summary>
        void RecordAll(std::optional<uint32_t> from = std::nullopt)
        {
            _RecordedFrom = from.value_or(0);
            _Recording = true;
        }

        /// <summary>What <see cref="RecordAll"/> kept, whole (headers and send counters too), in the order it came.</summary>
        std::vector<std::vector<uint8_t>> Recorded()
        {
            const std::lock_guard lock(_Mutex);
            return _Recorded;
        }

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
        void AskSeat(uint32_t to, std::string_view secret)
        {
            const MCOptionalRef<MCCoopSession> host = MCCoopSession::Current();
            REQUIRE(host.has_value());
            AskSeat(to, MCCoopSignedAsk(host->get().TableShown(), secret, _Name, Id()));
        }

        /// <summary>
        /// Asks host <paramref name="to"/> for a seat with <paramref name="seat"/> as it is (a co-op seat's ask,
        /// MCCoopSeatMessage). Port-only (SPEC-coop.md, "Hosting"): each ask counted as a game counts its guaranteed
        /// messages (MCFidpPlayer's OutgoingSendCount), the count at every player number's place, the host's among
        /// them: the host takes a count once, so an ask again (the room switched to another campaign) is the next.
        /// </summary>
        void AskSeat(uint32_t to, const MCCoopSeatAsk& seat) { SendCounted(to, MCCoopSeatMessage(seat)); }

    private:
        /// <summary>Sends <paramref name="message"/> counted as a game counts its guaranteed ones (<see cref="AskSeat"/>).</summary>
        void SendCounted(uint32_t to, std::vector<uint8_t> message)
        {
            const uint8_t count = _Counted++;

            for (int32_t number = 0; number < MaxLinkupPlayers; number++)
            {
                SetLinkupSendCount(message, number, count);
            }

            SendBytes(to, message);
        }

        /// <summary>
        /// Verifies each guaranteed message from <paramref name="from"/>, as a game's linkup does, once asked to
        /// (<see cref="VerifyMessages"/>) or from the first co-op seat table on (those before it then, too): a co-op
        /// save's pieces go only as the ones before are verified (MCSessionManager::SendInTurn). Otherwise it verifies none.
        /// </summary>
        void Verify(uint32_t from, std::span<const uint8_t> message)
        {
            if (message.size() < sizeof(MCFIGuaranteedMessageHeader) ||
                (LinkupHeaderOf(message) & FIMSG_GUARANTEED) == 0)
            {
                return;
            }

            const uint16_t type = ReadLinkupMessage<MCFIMessageHeader>(message).Type();

            if (type == static_cast<uint16_t>(MCLinkupMessageType::PlayerNumbers))
            {
                const auto numbers = ReadLinkupMessage<MCFIPlayerNumbersMessage>(message);
                const auto mine = std::ranges::find(numbers.PlayerIDs, Id());
                _Number =
                    mine != numbers.PlayerIDs.end() ? static_cast<int32_t>(mine - numbers.PlayerIDs.begin()) : _Number;
            }

            if (type == static_cast<uint16_t>(MCMPMessageType::CoopSeats))
            {
                _Verifies = true;
            }

            if (_Number >= 0)
            {
                _ToVerify.push_back(LinkupSendCount(message, _Number));
            }

            if (!_Verifies)
            {
                return;
            }

            for (const uint8_t count : std::exchange(_ToVerify, {}))
            {
                MCFIVerifyMessage verify;
                verify.Header = LinkupHeader(MCLinkupMessageType::Verify);
                verify.Count = 1;
                std::ranges::fill(verify.Entries.front().SendCount, count);
                SendBytes(from, LinkupBytes(verify, verify.WireSize()));
            }
        }

        /// <summary>
        /// Says a co-op save is taken once its last piece comes (the first time it does), as a game's guest does
        /// (MCCoopOp::SaveTaken): the host's room waits for it.
        /// </summary>
        void SaySaveTaken(uint32_t from, std::span<const uint8_t> message)
        {
            if (message.size() < sizeof(MCFIMessageHeader) || ReadLinkupMessage<MCFIMessageHeader>(message).Type() !=
                                                                  static_cast<uint16_t>(MCMPMessageType::CoopSave))
            {
                return;
            }

            const std::optional<MCCoopImagePiece> piece = MCReadCoopImage(message);

            if (piece.has_value() && piece->Offset + piece->Bytes.size() == piece->Total &&
                _LastPieces.emplace(message.begin(), message.end()).second)
            {
                SendCounted(from,
                            MCCoopOrderMessage(
                                {.Number = 1, .Op = MCCoopOp::SaveTaken, .Name = std::to_string(piece->Head.Serial)}));
            }
        }

        /// <summary>
        /// How long a guest pings (<see cref="Ping"/>), and how often: as long as a test waits for an answer. A host
        /// hears no ping from a player it hasn't taken in yet, and a slow machine's host takes a guest in after its
        /// frames, which may be seconds (the game's own room screen pings for three; a host that heard none shows the
        /// guest the room after five).
        /// </summary>
        static constexpr std::chrono::seconds PingTime = AnswerWait;
        static constexpr std::chrono::milliseconds PingEvery{5};

        void Take(uint32_t from, std::span<const uint8_t> message) override
        {
            if (from != 0)
            {
                Verify(from, message);
            }

            Answer(from, message);
            SaySaveTaken(from, message);
            Keep(message);
            KeepWatched(message);
            KeepRecorded(from, message);
        }

        /// <summary>
        /// Keeps <paramref name="message"/> from player <paramref name="from"/> while recording (<see cref="RecordAll"/>),
        /// the first time it comes.
        /// </summary>
        void KeepRecorded(uint32_t from, std::span<const uint8_t> message)
        {
            if (!_Recording || message.size() < sizeof(MCFIMessageHeader) ||
                (_RecordedFrom != 0 && from != _RecordedFrom))
            {
                return;
            }

            const uint16_t type = ReadLinkupMessage<MCFIMessageHeader>(message).Type();

            if (type == static_cast<uint16_t>(MCLinkupMessageType::Verify) ||
                type == static_cast<uint16_t>(MCLinkupMessageType::Ping) ||
                type == static_cast<uint16_t>(MCLinkupMessageType::Latency))
            {
                return;
            }

            const std::lock_guard lock(_Mutex);

            if (_RecordedTaken.emplace(message.begin(), message.end()).second)
            {
                _Recorded.emplace_back(message.begin(), message.end());
            }
        }

        /// <summary>Keeps <paramref name="message"/> if it is of a watched type, the first time it comes.</summary>
        void KeepWatched(std::span<const uint8_t> message)
        {
            if (message.size() < sizeof(MCFIGuaranteedMessageHeader))
            {
                return;
            }

            const std::lock_guard lock(_Mutex);
            const auto watched = _WatchedMessages.find(ReadLinkupMessage<MCFIGuaranteedMessageHeader>(message).Type());

            if (watched != _WatchedMessages.end() && _WatchedTaken.emplace(message.begin(), message.end()).second)
            {
                watched->second.emplace_back(message.begin(), message.end());
            }
        }

        /// <summary>A ping, while <see cref="Ping"/>'s time lasts; the inquiries kept, once no longer held.</summary>
        void EachPass() override
        {
            if (!_HoldAnswers)
            {
                for (const auto& [from, name] : std::exchange(_HeldInquiries, {}))
                {
                    SendFileReport(from, name);
                }
            }

            const auto now = std::chrono::steady_clock::now();

            if (now >= _PingUntil.load() || now < _NextPing)
            {
                return;
            }

            _NextPing = now + PingEvery;
            MCFIPingMessage ping;
            ping.Header = LinkupHeader(MCLinkupMessageType::Ping);
            Send(DPID_ALLPLAYERS, ping);
        }

        /// <summary>
        /// Answers <paramref name="message"/> from player <paramref name="from"/> if it is a file inquiry (the file
        /// report: <see cref="AnswerFiles"/>'s value and the name asked about), and counts a load mission. The host sends
        /// a guaranteed message again until it is acknowledged, which this guest never does: each is taken once from
        /// its sender (a room rolled over to another host may send the same bytes again).
        /// </summary>
        void Answer(uint32_t from, std::span<const uint8_t> message)
        {
            constexpr size_t NameOffset = sizeof(MCFIGuaranteedMessageHeader);

            if (message.size() <= NameOffset)
            {
                return;
            }

            const uint16_t type = ReadLinkupMessage<MCFIGuaranteedMessageHeader>(message).Type();

            if (Counted(type, message))
            {
                return;
            }

            std::vector<uint8_t> taken(sizeof(from));
            std::memcpy(taken.data(), &from, sizeof(from));
            taken.insert(taken.end(), message.begin(), message.end());

            if (type == static_cast<uint16_t>(MCMPMessageType::SwitchScreen) && _Taken.insert(taken).second)
            {
                _SessionScreens++;
                return;
            }

            if ((type != static_cast<uint16_t>(MCMPMessageType::LoadMission) &&
                 type != static_cast<uint16_t>(MCMPMessageType::FileInquiry)) ||
                !_Taken.insert(taken).second)
            {
                return;
            }

            if (type == static_cast<uint16_t>(MCMPMessageType::LoadMission))
            {
                _MissionsLoaded++;
                return;
            }

            const std::span<const uint8_t> rest = message.subspan(NameOffset);
            std::string name(rest.begin(), std::ranges::find(rest, uint8_t{0}));

            // Held (or after inquiries held): kept, answered in order once let go.
            if (_HoldAnswers || !_HeldInquiries.empty())
            {
                _HeldInquiries.emplace_back(from, std::move(name));
                return;
            }

            SendFileReport(from, name);
        }

        /// <summary>
        /// The file report to player <paramref name="from"/>'s inquiry about <paramref name="name"/>:
        /// <see cref="AnswerFiles"/>'s value and the name.
        /// </summary>
        void SendFileReport(uint32_t from, const std::string& name)
        {
            MCMPFileNameMessage report{};
            report.Header = PlainHeader(MCMPMessageType::FileReport);
            report.Value = static_cast<int32_t>(_FileAnswer.load());
            std::vector<uint8_t> bytes(sizeof(report));
            std::memcpy(bytes.data(), &report, sizeof(report));
            bytes.insert(bytes.end(), name.begin(), name.end());
            bytes.push_back(0);
            {
                const std::lock_guard lock(_Mutex);
                bytes.insert(bytes.end(), _DataAnswer.begin(), _DataAnswer.end());
            }

            _DirectPlay.Send(Id(), from, 0, bytes);
        }

        /// <summary>
        /// Keeps <paramref name="message"/> if it is the host's match options or players' rules, the first time it comes:
        /// the host sends a guaranteed message again, byte for byte, until it is acknowledged, so an older one's
        /// re-send would stand for the newest.
        /// </summary>
        void Keep(std::span<const uint8_t> message)
        {
            if (!_Kept.emplace(message.begin(), message.end()).second)
            {
                return;
            }

            if (message.size() >= sizeof(MCMPPlayersRulesMessage))
            {
                const auto players = ReadLinkupMessage<MCMPPlayersRulesMessage>(message);

                if (players.Type() == static_cast<uint16_t>(MCMPMessageType::PlayersRules))
                {
                    const std::lock_guard lock(_Mutex);
                    _PlayersRules = players;
                    return;
                }
            }

            if (message.size() < sizeof(MCMPMatchOptionsMessage))
            {
                return;
            }

            const auto options = ReadLinkupMessage<MCMPMatchOptionsMessage>(message);

            if (options.Type() == static_cast<uint16_t>(MCMPMessageType::MatchOptions))
            {
                const std::lock_guard lock(_Mutex);
                _MatchOptions = options;
                _MatchFeatures = message.size() >= sizeof(MCMPMatchFeaturesMessage)
                                     ? ReadLinkupMessage<MCMPMatchFeaturesMessage>(message).Features
                                     : 0;
            }
        }

        std::string _Name;
        /// <summary>The rules the guest's join card says, if it sends one, and the player it says it was (0 none).</summary>
        std::optional<uint32_t> _Card;
        /// <summary>Port-only (Redux HD): the features its join card says its game has (<see cref="SayItHas"/>).</summary>
        uint32_t _Features = 0;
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
        std::map<uint16_t, std::vector<std::vector<uint8_t>>> _WatchedMessages;
        /// <summary>
        /// Whether every message is kept (<see cref="RecordAll"/>) and from whom (0: anyone), the ones taken, and them in
        /// order.
        /// </summary>
        std::atomic<bool> _Recording = false;
        std::atomic<uint32_t> _RecordedFrom = 0;
        std::set<std::vector<uint8_t>> _RecordedTaken;
        std::vector<std::vector<uint8_t>> _Recorded;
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
        static constexpr size_t MaxMissionName = 32;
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
                  uint32_t places = MaxPlayers)
        {
            if (Connect(_DirectPlay, std::format(":{}", port)) != DP_OK)
            {
                return false;
            }

            // The admission runs on the listener, which owns the connection once it is open.
            _DirectPlay.SetAdmission(
                [this](std::string_view, std::span<const uint8_t> data, uint32_t) -> std::optional<std::string>
                {
                    const std::lock_guard lock(_Mutex);
                    _Cards.push_back(MCJoinCardRules(data));
                    _CardsWas.push_back(MCJoinCardWas(data));
                    return _RefuseWith;
                });
            DPSESSIONDESC2& desc = _Desc;
            desc.dwSize = sizeof(desc);
            desc.dwFlags = flags;
            desc.guidApplication = MultiPlayerAppGuid;
            desc.dwMaxPlayers = places;
            desc.SessionName = std::move(session);
            uint32_t id = 0;

            if (_DirectPlay.Open(desc, DPOPEN_CREATE | DPOPEN_RETURNSTATUS) != DP_OK ||
                _DirectPlay.CreatePlayer(id, DPNAME{std::move(name), std::nullopt}, {}, 0) != DP_OK)
            {
                return false;
            }

            if (_MakesGroups && !CreateGroups())
            {
                return false;
            }

            StartListening(id);
            return true;
        }

        /// <summary>
        /// Port-only (Redux HD): its session has the three groups a host's game makes (MCMultiPlayer::CreateSession), said
        /// before <see cref="Open"/>.
        /// </summary>
        void MakesGroups() { _MakesGroups = true; }

        /// <summary>
        /// Port-only (Redux HD): sets player <paramref name="to"/> up as a host's game does once it has numbered it: the
        /// groups' ids, guaranteed, the next such message to it after its number (<see cref="SendNumbers"/>).
        /// </summary>
        void SendSetup(uint32_t to)
        {
            MCMPPlayerSetupMessage message{};
            message.Header = GuaranteedHeader(MCMPMessageType::PlayerSetup);
            message.Tagger.SendCount.fill(1);
            message.AllPlayerGroupID = _Groups[0];
            message.InnerSphereGroupID = _Groups[1];
            message.ClanGroupID = _Groups[2];
            Send(to, message);
        }

        /// <summary>Closes the room to new players, as a host's GO does (on the listener, which owns the connection).</summary>
        void Lock() { _AdmitWanted = Admit::Close; }

        /// <summary>Opens the room to new players again, as a host's restart called off does (on the listener).</summary>
        void Unlock() { _AdmitWanted = Admit::Open; }

        /// <summary>
        /// Refuses every joiner at the door from now on, saying it lacks <paramref name="options"/> (the options' names),
        /// as a host whose match its game can't play does.
        /// </summary>
        void RefuseWith(std::string options)
        {
            const std::lock_guard lock(_Mutex);
            _RefuseWith = std::move(options);
        }

        /// <summary>
        /// The rules each joiner's join card said, in the order they came to the door (none for a join without one).
        /// </summary>
        std::vector<std::optional<uint32_t>> Cards()
        {
            const std::lock_guard lock(_Mutex);
            return _Cards;
        }

        /// <summary>Port-only (Redux HD): the player each joiner's card said it was (MCJoinCardWas), by its join.</summary>
        std::vector<std::optional<uint32_t>> CardsWas()
        {
            const std::lock_guard lock(_Mutex);
            return _CardsWas;
        }

        /// <summary>The players who joined, by id, as DirectPlay announced them.</summary>
        std::vector<uint32_t> Joined()
        {
            const std::lock_guard lock(_Mutex);
            return _Joined;
        }

        /// <summary>
        /// The guests whose games said, as their rooms opened, that they seat a player who joins after them
        /// (MCMPMessageType::SeatsInPlace), by id, each once.
        /// </summary>
        std::set<uint32_t> SeatingGuests()
        {
            const std::lock_guard lock(_Mutex);
            return _SeatingGuests;
        }

        /// <summary>Ends the session once what waits to be sent is out, as the host's game quitting does.</summary>
        void Close() { Disconnect(); }

        /// <summary>
        /// Port-only (Redux HD): leaves the session to its next machine once what waits to be sent is out, as a host's DONE
        /// in its rematch's room does.
        /// </summary>
        void HandOn()
        {
            FinishSending();
            _DirectPlay.Leave();
        }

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
        void SendJoinTeam(uint32_t to, uint32_t player, int8_t team, int8_t slot)
        {
            MCMPJoinTeamMessage message{};
            message.Header = PlainHeader(MCMPMessageType::JoinTeam);
            message.PlayerID = player;
            message.Team = team;
            message.Slot = slot;
            Send(to, message);
        }

        /// <summary>Tells player <paramref name="to"/> the scenario starts, as a host's game does from the mech bay.</summary>
        void SendPrepareScenario(uint32_t to)
        {
            MCMPLongMessage message{};
            message.Header = PlainHeader(MCMPMessageType::PrepareScenario);
            Send(to, message);
        }

        /// <summary>
        /// Numbers <paramref name="players"/> from 0 in their order, this host the session's server, telling player
        /// <paramref name="to"/>, as a host's session does as a player joins (MCSessionManager's PlayerNumbers): the
        /// player's game knows who hosts and each player's colour.
        /// </summary>
        void SendNumbers(uint32_t to, std::initializer_list<uint32_t> players)
        {
            MCFIPlayerNumbersMessage message{};
            message.Header = LinkupHeader(MCLinkupMessageType::PlayerNumbers, FIMSG_GUARANTEED);
            REQUIRE(players.size() <= message.PlayerIDs.size());
            std::ranges::copy(players, message.PlayerIDs.begin());
            const auto server = std::ranges::find(message.PlayerIDs, Id());
            REQUIRE(server != message.PlayerIDs.end());
            message.ServerNumber = static_cast<uint8_t>(server - message.PlayerIDs.begin());
            Send(to, message);
        }

        /// <summary>
        /// Gives team <paramref name="team"/> (1 or 2) tech base <paramref name="techBase"/>, telling player
        /// <paramref name="to"/>, as a host's room does (not guaranteed).
        /// </summary>
        void SendTechBase(uint32_t to, int8_t team, int8_t techBase)
        {
            SendTwoLongs(to, MCMPMessageType::TechbaseChange, team, techBase);
        }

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
        void SendFileInquiry(uint32_t to, std::string_view name)
        {
            struct Inquiry
            {
                MCFIGuaranteedMessageHeader Header{};
                std::array<char, MaxMissionName> Name{};
            } message;

            message.Header.Header = PlainHeader(MCMPMessageType::FileInquiry);
            std::ranges::copy(name.substr(0, MaxMissionName - 1), message.Name.begin());
            Send(to, message);
        }

        /// <summary>
        /// The file reports taken so far, each once (a guaranteed message comes again until acknowledged, which this
        /// host never does): the mission file named and the report's value.
        /// </summary>
        std::set<std::pair<std::string, uint32_t>> FileReports()
        {
            const std::lock_guard lock(_Mutex);
            return _FileReports;
        }

        /// <summary>What followed the name in the newest file report on each mission file (network/MCDataReport.h).</summary>
        std::map<std::string, std::vector<uint8_t>> DataAnswers()
        {
            const std::lock_guard lock(_Mutex);
            return _DataAnswers;
        }

    private:
        /// <summary>A host's game's groups (MCMultiPlayer.cpp's): everyone's, the Inner Sphere's and the Clan's.</summary>
        static constexpr std::array<std::string_view, 3> GroupNames = {"AllPlayerGroup", "InnerSphereGroup",
                                                                       "ClanGroup"};

        /// <summary>Makes the session's groups, before the listener owns the connection; whether each was made.</summary>
        bool CreateGroups()
        {
            for (size_t group = 0; group < GroupNames.size(); group++)
            {
                if (_DirectPlay.CreateGroup(_Groups.at(group), DPNAME{std::string(GroupNames.at(group)), std::nullopt},
                                            {}, 0) != DP_OK)
                {
                    return false;
                }
            }

            return true;
        }

        /// <summary>A SwitchScreen's screen: the room.</summary>
        static constexpr int32_t SwitchToRoom = 1;

        /// <summary>Sends player <paramref name="to"/> a two-value message of <paramref name="type"/>.</summary>
        void SendTwoLongs(uint32_t to, MCMPMessageType type, int32_t value1, int32_t value2)
        {
            MCMPTwoLongMessage message{};
            message.Header = PlainHeader(type);
            message.Value1 = value1;
            message.Value2 = value2;
            Send(to, message);
        }

        /// <summary>
        /// Sends player <paramref name="to"/> a file name message of <paramref name="type"/> naming
        /// <paramref name="name"/>.
        /// </summary>
        void SendName(uint32_t to, MCMPMessageType type, std::string_view name)
        {
            struct Named
            {
                MCMPFileNameMessage Header{};
                std::array<char, MaxMissionName> Name{};
            } message;

            message.Header.Header = PlainHeader(type);
            std::ranges::copy(name.substr(0, MaxMissionName - 1), message.Name.begin());
            Send(to, message);
        }

        /// <summary>
        /// Counts <paramref name="message"/> from <paramref name="from"/> if it is a guest's Updating or a player joining,
        /// and keeps a guest's word that it seats in place, and a file report.
        /// </summary>
        void Take(uint32_t from, std::span<const uint8_t> message) override
        {
            if (from == DPID_SYSMSG && message.size() >= sizeof(DPMSG_CREATEPLAYERORGROUP))
            {
                const auto created = ReadLinkupMessage<DPMSG_GENERIC>(message);

                if (created.dwType == DPSYS_CREATEPLAYERORGROUP)
                {
                    const std::lock_guard lock(_Mutex);
                    _Joined.push_back(ReadLinkupMessage<DPMSG_CREATEPLAYERORGROUP>(message).dpId);
                }

                return;
            }

            if (message.size() >= sizeof(MCFIGuaranteedMessageHeader))
            {
                const uint16_t type = ReadLinkupMessage<MCFIGuaranteedMessageHeader>(message).Type();

                if (type == static_cast<uint16_t>(MCMPMessageType::SeatsInPlace))
                {
                    const std::lock_guard lock(_Mutex);
                    _SeatingGuests.insert(from);
                    return;
                }

                if (type == static_cast<uint16_t>(MCMPMessageType::FileReport) &&
                    message.size() > sizeof(MCMPFileNameMessage))
                {
                    const std::span<const uint8_t> name = message.subspan(sizeof(MCMPFileNameMessage));
                    const auto value = static_cast<uint32_t>(ReadLinkupMessage<MCMPFileNameMessage>(message).Value);
                    const auto end = std::ranges::find(name, uint8_t{0});
                    const std::string file(name.begin(), end);
                    const std::lock_guard lock(_Mutex);
                    _FileReports.emplace(file, value);
                    _DataAnswers.insert_or_assign(
                        file, std::vector<uint8_t>(end != name.end() ? std::next(end) : end, name.end()));
                    return;
                }

                Counted(type, message);
            }
        }

        /// <summary>The room closed to new players, or opened to them again, when the test asked.</summary>
        void EachPass() override
        {
            const Admit wanted = _AdmitWanted.exchange(Admit::AsIs);

            if (wanted == Admit::AsIs)
            {
                return;
            }

            if (wanted == Admit::Close)
            {
                _Desc.dwFlags |= DPSESSION_NEWPLAYERSDISABLED;
            }
            else
            {
                _Desc.dwFlags &= ~DPSESSION_NEWPLAYERSDISABLED;
            }

            _DirectPlay.SetSessionDesc(_Desc, 0);
        }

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
        /// <summary>Whether its session has groups (<see cref="MakesGroups"/>), and their ids (as GroupNames has them).</summary>
        bool _MakesGroups = false;
        std::array<uint32_t, GroupNames.size()> _Groups{};
    };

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
    /// The messages a guest recorded (<see cref="Guest::RecordAll"/>), a line each: its type, then its bytes in hex, as
    /// the session's ids differ from run to run (platform/MCDirectPlay.cpp: they start at a high word, the session's
    /// <paramref name="idBase"/>, the host's id's: random, unless the test fixed it at <see cref="RecordedIdsHighWord"/>):
    /// each of <paramref name="ids"/> in them (4 bytes, as the wire has it) written as its name in braces, and any other
    /// of the session's (a group's) as "{id n}", n its low word; the session's random <paramref name="instance"/>
    /// (DirectPlay's session description) as "{session}", never read into as an id.
    /// </summary>
    inline std::vector<std::string> DescribedMessages(const std::vector<std::vector<uint8_t>>& messages,
                                                      std::span<const MCNamedId> ids, uint32_t idBase,
                                                      const _GUID& instance)
    {
        constexpr uint32_t HighWord = 0xffff0000u;
        std::vector<std::string> lines;

        for (const std::vector<uint8_t>& message : messages)
        {
            const MCFIMessageHeader header = ReadLinkupMessage<MCFIMessageHeader>(message);
            std::string line = std::format("{}:", header.Type());
            // A guaranteed message's send counters count the link's messages too (latencies, timed by the clock).
            const size_t countersEnd =
                (header.Header & FIMSG_GUARANTEED) != 0 ? sizeof(MCFIGuaranteedMessageHeader) : sizeof(header);

            const auto sessionAt = [&](size_t from)
            {
                return from + sizeof(instance) <= message.size() &&
                       std::memcmp(message.data() + from, &instance, sizeof(instance)) == 0;
            };

            for (size_t at = 0; at < message.size();)
            {
                if (at >= sizeof(header) && at < countersEnd)
                {
                    line += " ..";
                    at++;
                    continue;
                }

                if (sessionAt(at))
                {
                    line += " {session}";
                    at += sizeof(instance);
                    continue;
                }

                uint32_t value = 0;

                // Nor is an id read across the counters (they'd read as one when they match an id's high word), nor
                // into the session's random bytes.
                if (at + sizeof(value) > message.size() || (at < countersEnd && at + sizeof(value) > sizeof(header)) ||
                    std::ranges::any_of(std::views::iota(size_t{1}, sizeof(value)),
                                        [&](size_t ahead) { return sessionAt(at + ahead); }))
                {
                    line += std::format(" {:02x}", message[at]);
                    at++;
                    continue;
                }

                std::memcpy(&value, message.data() + at, sizeof(value));
                const auto named =
                    std::ranges::find_if(ids, [value](const MCNamedId& id) { return id.first == value; });

                if (named != ids.end())
                {
                    line += std::format(" {{{}}}", named->second);
                    at += sizeof(value);
                    continue;
                }

                if ((value & HighWord) == (idBase & HighWord))
                {
                    line += std::format(" {{id {}}}", value & ~HighWord);
                    at += sizeof(value);
                    continue;
                }

                line += std::format(" {:02x}", message[at]);
                at++;
            }

            lines.push_back(std::move(line));
        }

        return lines;
    }

    /// <summary>The messages' types, in order (<see cref="Guest::Recorded"/>).</summary>
    inline std::vector<uint16_t> RecordedTypes(const std::vector<std::vector<uint8_t>>& messages)
    {
        std::vector<uint16_t> types;

        for (const std::vector<uint8_t>& message : messages)
        {
            types.push_back(ReadLinkupMessage<MCFIMessageHeader>(message).Type());
        }

        return types;
    }

    /// <summary>A 64-bit FNV-1a of <paramref name="lines"/>, each ended by a line break.</summary>
    inline uint64_t LinesDigest(std::span<const std::string> lines)
    {
        constexpr uint64_t Basis = 0xcbf29ce484222325ull;
        constexpr uint64_t Prime = 0x100000001b3ull;
        uint64_t digest = Basis;

        for (const std::string& line : lines)
        {
            for (const char c : line + "\n")
            {
                digest = (digest ^ static_cast<uint8_t>(c)) * Prime;
            }
        }

        return digest;
    }

    /// <summary>
    /// Checks that <paramref name="guest"/> recorded the messages of types <paramref name="types"/> in that order, their
    /// bytes (<see cref="DescribedMessages"/> with <paramref name="ids"/>, <paramref name="idBase"/> and
    /// <paramref name="instance"/>) of digest <paramref name="digest"/>; when not, prints what it recorded, a line each,
    /// the types and the digest, for the test to take as its new record.
    /// </summary>
    inline void CheckRecorded(Guest& guest, std::span<const MCNamedId> ids, uint32_t idBase, const _GUID& instance,
                              std::span<const uint16_t> types, uint64_t digest)
    {
        const std::vector<std::vector<uint8_t>> recorded = guest.Recorded();
        const std::vector<std::string> lines = DescribedMessages(recorded, ids, idBase, instance);
        const std::vector<uint16_t> took = RecordedTypes(recorded);
        const uint64_t tookDigest = LinesDigest(lines);
        CHECK(std::ranges::equal(took, types));
        CHECK_EQ(tookDigest, digest);

        if (std::ranges::equal(took, types) && tookDigest == digest)
        {
            return;
        }

        std::string typesLine;

        for (const uint16_t type : took)
        {
            typesLine += std::format("{}, ", type);
        }

        std::cout << std::format("  recorded {} messages, digest {:#018x}, types {{{}}}:\n", lines.size(), tookDigest,
                                 typesLine);

        for (const std::string& line : lines)
        {
            std::cout << "    " << line << "\n";
        }
    }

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

        ~PeerProcess()
        {
            if (_End.valid())
            {
                Passed();
            }
        }

        PeerProcess(const PeerProcess&) = delete;
        PeerProcess& operator=(const PeerProcess&) = delete;

        /// <summary>Whether it has ended.</summary>
        bool Ended() const { return _End.wait_for(std::chrono::seconds(0)) == std::future_status::ready; }

        /// <summary>
        /// Whether its test passed (once it has ended), printing what it said when it didn't, or
        /// <paramref name="always"/>. Asked once.
        /// </summary>
        bool Passed(bool always = false)
        {
            const auto [passed, output] = _End.get();

            if (!passed || always)
            {
                std::cout << "  " << _Who << "'s process:\n" << output;
            }

            return passed;
        }

    private:
        std::string _Who;
        std::future<MCTest::PeerResult> _End;
    };

    /// <summary>
    /// Makes the booted mission a match on the loopback, hosted at <paramref name="port"/> by this game, player 0
    /// named <paramref name="name"/>, in session <paramref name="session"/> of <paramref name="places"/> players: its
    /// game, the server.
    /// </summary>
    inline std::shared_ptr<MCMultiPlayer> HostMatch(std::string_view port, std::string_view name,
                                                    std::string_view session, int32_t places)
    {
        auto game = std::make_shared<MCMultiPlayer>();
        MCGameContext::Current().SetMultiPlayer(game);
        game->Start();
        game->SessionManager->ConnectTcp(std::format(":{}", port));
        REQUIRE_EQ(game->CreateSession(session, name, places), 0);
        game->CheckInId = 0;
        return game;
    }

    /// <summary>Runs one frame of a fifteenth of a second, giving the network a moment first.</summary>
    inline void Step()
    {
        constexpr uint32_t NetworkMs = 3;
        SDL_Delay(NetworkMs);
        MCTestGame::RunFrame(1.0f / 15.0f);
    }

    /// <summary>Runs frames for two seconds of game time, giving the network a moment each; the last frame's hash.</summary>
    inline uint32_t Settle()
    {
        constexpr int32_t Frames = 30;

        for (int32_t frame = 0; frame < Frames; frame++)
        {
            Step();
        }

        return MCScreenInput::ScreenHash();
    }

    /// <summary>
    /// Runs frames until <paramref name="done"/> says so, for <see cref="AnswerWait"/> at most; whether it did.
    /// </summary>
    inline bool SettleUntil(const std::function<bool()>& done)
    {
        const auto deadline = std::chrono::steady_clock::now() + AnswerWait;

        while (!done())
        {
            if (std::chrono::steady_clock::now() >= deadline)
            {
                return false;
            }

            Step();
        }

        return true;
    }

    /// <summary>The player of the session named <paramref name="name"/>, if one is.</summary>
    inline std::shared_ptr<MCFidpPlayer> PlayerNamed(std::string_view name)
    {
        for (const auto& player : MultiPlayer()->SessionManager->GetPlayers(nullptr))
        {
            if (player != nullptr && player->Name == name)
            {
                return player;
            }
        }

        return nullptr;
    }

    /// <summary>Whether the game's room shows player <paramref name="id"/>'s name (the room model's seats).</summary>
    inline bool RoomShows(uint32_t id)
    {
        return GlobalLog()->Room.ShowsName(id);
    }

    /// <summary>
    /// Whether the host's room shows guest <paramref name="id"/> and showed it the room with its game up: no showing
    /// again waits for its ping (which puts the room back on its chat).
    /// </summary>
    inline bool RoomShowsReady(uint32_t id)
    {
        return RoomShows(id) && GlobalLog()->Room.ShownWithGameUp(id);
    }

    /// <summary>Whether <paramref name="screen"/> is the flow's top screen now (MCMenuScreens::Top).</summary>
    inline bool OnScreen(MCScreenFlow::MCScreenId screen)
    {
        return MCMenuScreens::Top() == screen;
    }

    /// <summary>Whether this game is in a session.</summary>
    inline bool InSession()
    {
        return MultiPlayer() != nullptr && MultiPlayer()->SessionManager->CurrentSession() != nullptr;
    }

    // ---- The remade games screens (SPEC-menus.md's stage 3: logistics/MCGamesScreen) ----

    /// <summary>INTERNET's or LAN's screen, once made.</summary>
    inline MCGuiHandle<MCGamesScreen> Games(MCGamesWhere where)
    {
        return MCGamesScreenOf(where);
    }

    /// <summary>
    /// Whether INTERNET's or LAN's screen shows (no 1998 screen shown over it), the change that showed it done with
    /// the input (it holds it while the screens fade).
    /// </summary>
    inline bool OnGames(MCGamesWhere where)
    {
        const MCGuiHandle<MCGamesScreen> screen = MCGamesScreenOf(where);
        return screen && screen->Shown() && !MCScreenChange::HoldsInput();
    }

    inline bool OnLan()
    {
        return OnGames(MCGamesWhere::Lan);
    }

    inline bool OnInternet()
    {
        return OnGames(MCGamesWhere::Internet);
    }

    /// <summary>
    /// MULTIPLAYER (1998's MULTIPLAYER ACCESS, remade in the main menu's panel, stage 7) shown, nothing over it, the
    /// change that showed it over.
    /// </summary>
    inline bool OnAccess()
    {
        return MCMainMenuScreens::Shown(MCMainPanel::Multiplayer) && !OnInternet() && !OnLan() &&
               !MCScreenChange::Running();
    }

    /// <summary>Whether the room shows: the flow's top, the remade room (SPEC-menus.md's stage 4) shown.</summary>
    inline bool InRoom()
    {
        return MCMenuScreens::Top() == MCMenuScreens::Room() && RoomScreenShown();
    }

    /// <summary>The element <paramref name="id"/> in a remade screen's document; none while it isn't open.</summary>
    inline Rml::Element* ElementOf(const MCRmlScreen& screen, const char* id)
    {
        const MCOptionalRef<Rml::ElementDocument> document = screen.Document();
        return document.has_value() ? document->get().GetElementById(id) : nullptr;
    }

    /// <summary>
    /// The rows a screen's list shows (a games screen's <c>#list</c>'s, or the list <paramref name="id"/>'s), the
    /// template left out.
    /// </summary>
    inline std::vector<Rml::Element*> RowsOf(const MCRmlScreen& screen, const char* id = "list")
    {
        Rml::ElementList rows;

        if (Rml::Element* list = ElementOf(screen, id); list != nullptr)
        {
            list->GetElementsByClassName(rows, "list-row");
        }

        std::erase_if(rows, [](Rml::Element* row) { return !row->IsVisible(); });
        return rows;
    }

    /// <summary>The dialog's way back (CANCEL) pressed, and the game settled.</summary>
    inline void PressDialogCancel()
    {
        REQUIRE(MCRmlDialogs::Shown());
        MCRmlDialogs::Dialog()->PressOther();
        Settle();
    }

    /// <summary>
    /// A player's click on the middle of <paramref name="element"/> of a remade screen: SDL's mouse move, button down
    /// and up in the window's points (the menus' context is in its pixels), a frame after each; the left button, or
    /// <paramref name="mouseButton"/> (SDL's: the room's REMOVE is a right-click).
    /// </summary>
    inline void RealClickOn(Rml::Element& element, uint8_t mouseButton = SDL_BUTTON_LEFT)
    {
        SDL_Window& window = MCInput::Display()->Window();
        const float density = std::max(SDL_GetWindowPixelDensity(&window), 1.0f);
        const Rml::Vector2f at = element.GetAbsoluteOffset(Rml::BoxArea::Border) + element.GetBox().GetSize() / 2.0f;
        const float x = at.x / density;
        const float y = at.y / density;
        SDL_Event motion{};
        motion.type = SDL_EVENT_MOUSE_MOTION;
        motion.motion.windowID = SDL_GetWindowID(&window);
        motion.motion.x = x;
        motion.motion.y = y;
        MCInput::HandleEvent(motion);
        Step();

        for (const bool down : {true, false})
        {
            SDL_Event button{};
            button.type = down ? SDL_EVENT_MOUSE_BUTTON_DOWN : SDL_EVENT_MOUSE_BUTTON_UP;
            button.button.windowID = SDL_GetWindowID(&window);
            button.button.button = mouseButton;
            button.button.down = down;
            button.button.clicks = 1;
            button.button.x = x;
            button.button.y = y;
            MCInput::HandleEvent(button);
            Step();
        }
    }

    /// <summary>
    /// A player's click on the remade room's element <paramref name="id"/> ("begin", "leave", "update"), and the game
    /// settled: the room up to date first (its frame).
    /// </summary>
    inline void PressInRoom(const char* id)
    {
        const MCGuiHandle<MCRoomScreen> room = RoomScreen();
        REQUIRE(room);
        REQUIRE(room->Shown());
        Step();
        Rml::Element* element = ElementOf(*room, id);
        REQUIRE(element != nullptr);
        RealClickOn(*element);
        Settle();
    }

    // ---- The remade main menu (SPEC-menus.md's stage 7: logistics/MCMainMenuScreen) ----

    /// <summary>The main menu's <paramref name="panel"/> (the menu, MULTIPLAYER), made.</summary>
    inline MCMainMenuScreen& Panel(MCMainPanel panel)
    {
        const MCOptionalRef<MCMainMenuScreen> screen = MCMainMenuScreens::Screen(panel);
        REQUIRE(screen.has_value());
        return screen->get();
    }

    /// <summary>A player's click on <paramref name="id"/> (a choice, a button) of the main menu's <paramref name="panel"/>.</summary>
    inline void ClickOn(MCMainPanel panel, const char* id)
    {
        Rml::Element* element = ElementOf(Panel(panel), id);
        REQUIRE(element != nullptr);
        RealClickOn(*element);
    }

    // ---- SOLO MISSIONS, a screen of its own (you, 6 Dec: logistics/MCSoloMenu) ----

    /// <summary>SOLO MISSIONS, made.</summary>
    inline MCSoloScreen& SoloScreen()
    {
        const MCOptionalRef<MCSoloScreen> screen = MCSoloMenu::Screen();
        REQUIRE(screen.has_value());
        return screen->get();
    }

    /// <summary>Whether SOLO MISSIONS shows on the menus' layer's top, no change running.</summary>
    inline bool OnSolo()
    {
        const MCOptionalRef<MCSoloScreen> screen = MCSoloMenu::Screen();

        if (!screen.has_value() || !screen->get().Shown() || MCScreenChange::Running())
        {
            return false;
        }

        const MCOptionalRef<MCRmlScreen> top = screen->get().Layer().Top();
        return top.has_value() && &top->get() == &screen->get();
    }

    /// <summary>A player's click on SOLO MISSIONS' <paramref name="id"/> ("main", "back").</summary>
    inline void ClickSolo(const char* id)
    {
        Rml::Element* element = ElementOf(SoloScreen(), id);
        REQUIRE(element != nullptr);
        RealClickOn(*element);
    }

    /// <summary>The source on SOLO MISSIONS' stepper <paramref name="name"/> shown (MechCommander Gold, a package's).</summary>
    inline void ChooseSolo(std::string_view name)
    {
        MCSoloScreen& solo = SoloScreen();
        const auto found = std::ranges::find(solo.Choices(), name, &MCSoloScreen::MCChoice::Name);
        REQUIRE(found != solo.Choices().end());
        solo.Choose(static_cast<int>(found - solo.Choices().begin()));
    }

    /// <summary>MULTIPLAYER's INTERNET and LAN clicked.</summary>
    inline void PressInternet()
    {
        ClickOn(MCMainPanel::Multiplayer, "internet");
    }

    inline void PressLan()
    {
        ClickOn(MCMainPanel::Multiplayer, "lan");
    }

    /// <summary>The most players INTERNET's games are hosted for in the tests.</summary>
    inline constexpr int32_t HostedPlayers = 4;

    /// <summary>INTERNET's HOST GAME, then its window's HOST GAME for <see cref="HostedPlayers"/>: the room. The game's name.</summary>
    inline std::string HostFrom(MCGamesScreen& screen, bool isPublic = true)
    {
        screen.PressHost();
        REQUIRE(screen.HostWindow());
        MCHostWindow::MCHost host = screen.HostWindow()->Choices();
        host.MaxPlayers = HostedPlayers;
        host.Public = isPublic;
        screen.HostWindow()->SetChoices(host);
        screen.HostWindow()->PressHost();
        REQUIRE(SettleUntil(InRoom));
        return host.GameName;
    }

    /// <summary>
    /// The LAN games as a player opens them: MULTIPLAYER (the network taken as there: the room tests play on the
    /// loopback), then its LAN.
    /// </summary>
    inline void OpenLan()
    {
        MCMainMenuModel::SetNetworkForTests(true);
        MCMainMenuScreens::ShowNow(MCMainPanel::Multiplayer);
        const bool access = SettleUntil(OnAccess);
        MCMainMenuModel::SetNetworkForTests(std::nullopt);
        REQUIRE(access);
        PressLan();
        REQUIRE(SettleUntil(OnLan));
    }

    /// <summary>Whether the main menu shows with nothing over it, the change that showed it over.</summary>
    inline bool OnMainMenu()
    {
        return MCMainMenuScreens::MainOnTop() && !MCScreenChange::Running();
    }

    /// <summary>A player's typing of <paramref name="text"/> into the remade screen's box that has the keys (SDL's text event).</summary>
    inline void RealType(std::string_view text)
    {
        const std::string typed(text);
        SDL_Event event{};
        event.type = SDL_EVENT_TEXT_INPUT;
        event.text.windowID = SDL_GetWindowID(&MCInput::Display()->Window());
        event.text.text = typed.c_str();
        MCInput::HandleEvent(event);
        Step();
    }

    /// <summary>The sentence the remade dialog shows; empty with none.</summary>
    inline std::string DialogText()
    {
        return MCRmlDialogs::Shown() ? MCRmlDialogs::Dialog()->Said().Text : std::string();
    }

    /// <summary>The remade dialog's answer (OK) pressed, and the game settled.</summary>
    inline void PressDialogOk()
    {
        REQUIRE(MCRmlDialogs::Shown());
        MCRmlDialogs::Dialog()->PressMain();
        Settle();
    }

    /// <summary>
    /// From the LAN games, hosts a room where the session manager's connection says as <paramref name="player"/>: HOST
    /// GAME's window with the game's name and its most players, then HOST GAME: the room (the session screen) opens,
    /// with no frames run (as the 1998 screen's CREATE GAME, whose room the frames' hashes count from).
    /// </summary>
    inline void HostOnLan(std::string_view player, std::string_view gameName, int32_t maxPlayers)
    {
        REQUIRE(OnLan());
        MCGamesScreen& lan = *Games(MCGamesWhere::Lan);
        lan.SetPlayerName(std::string(player));
        lan.PressHost();
        REQUIRE(lan.HostWindow());
        lan.HostWindow()->SetChoices({.GameName = std::string(gameName), .MaxPlayers = maxPlayers});
        lan.HostWindow()->PressHost();
    }

    /// <summary>
    /// From the LAN games, hosts a room on <paramref name="address"/> as <paramref name="player"/>: HOST GAME's window
    /// with the game's name and its most players, then HOST GAME; the room (the session screen) opens.
    /// </summary>
    inline void HostFromLan(std::string_view address, std::string_view player, std::string_view gameName,
                            int32_t maxPlayers)
    {
        REQUIRE(OnLan());
        MultiPlayer()->SessionManager->ConnectTcp(std::string(address));
        HostOnLan(player, gameName, maxPlayers);
    }

    /// <summary>
    /// The LAN games, searching where the test's host holds its room on <paramref name="port"/>, as
    /// <paramref name="name"/>, once the list's reads (every two seconds) list it: the LAN games' screen.
    /// </summary>
    inline MCGamesScreen& ListOnLan(std::string_view port, std::string_view name)
    {
        REQUIRE(OnLan());
        MCSessionManager& manager = *MultiPlayer()->SessionManager;
        manager.ConnectTcp(std::format("127.0.0.1:{}", port));
        MCGamesScreen& lan = *Games(MCGamesWhere::Lan);
        lan.SetPlayerName(std::string(name));
        REQUIRE(SettleUntil([&] { return !lan.Seen().Rows.empty(); }));
        return lan;
    }

    /// <summary>The LAN games' row <paramref name="row"/> picked and joined: the room (the session screen) opens.</summary>
    inline void JoinLanRow(MCGamesScreen& lan, int32_t row)
    {
        lan.PickRow(row);
        REQUIRE(lan.Seen().CanJoin);
        lan.PressJoin();
        REQUIRE(SettleUntil([] { return OnScreen(MCMenuScreens::Room()) && InSession(); }));
        Settle();
    }

    /// <summary>
    /// From the LAN games, joins the room the test's host holds on <paramref name="port"/> as <paramref name="name"/>,
    /// as a player picking it from the list does: the room (the session screen) opens.
    /// </summary>
    inline void JoinFromLan(std::string_view port, std::string_view name)
    {
        JoinLanRow(ListOnLan(port, name), 0);
    }

    /// <summary>
    /// Boots the game as a lobby's host on <paramref name="port"/> (straight into its room, the session screen) and has
    /// <paramref name="guests"/> join it; whether the room came to show them all (the host shows it again for each).
    /// </summary>
    inline bool HostLobbyRoom(std::string_view port, std::initializer_list<std::reference_wrapper<Guest>> guests)
    {
        if (!MCTestGame::StartLobby(std::format("-host -port {} -player BOB", port)) || MultiPlayer() == nullptr ||
            MultiPlayer()->SessionManager->DirectPlay == nullptr || !OnScreen(MCMenuScreens::Room()))
        {
            return false;
        }

        for (Guest& guest : guests)
        {
            if (!guest.Join(*MultiPlayer()->SessionManager->DirectPlay, std::format("127.0.0.1:{}", port)))
            {
                return false;
            }
        }

        const bool shown = SettleUntil(
            [&guests]
            {
                return std::ranges::all_of(guests, [](const Guest& guest) { return RoomShows(guest.Id()); }) &&
                       std::ranges::all_of(guests, [](const Guest& guest) { return guest.SessionScreens() > 0; });
            });
        Settle();
        return shown && OnScreen(MCMenuScreens::Room());
    }

    /// <summary>
    /// <paramref name="guest"/> joins the game's room at <paramref name="address"/> as this build's game does: its rules,
    /// then its word that it seats a player who joins after it (MCMPMessageType::SeatsInPlace) as its room opens, then
    /// its pings (its room up); whether the game's room came to show it (unless <paramref name="untilShown"/> is false:
    /// whether the host took its word). A game's guaranteed words wait until the host has numbered it
    /// (MCSessionManager's PreIDServerMessages); this peer's plain ones wait until the host knows it.
    /// </summary>
    inline bool JoinSeatingInPlace(Guest& guest, std::string_view address, bool untilShown = true)
    {
        MCSessionManager& manager = *MultiPlayer()->SessionManager;

        if (!guest.Join(*manager.DirectPlay, address, false) ||
            !SettleUntil([&] { return manager.GetPlayer(guest.Id()) != nullptr; }))
        {
            return false;
        }

        guest.SendRules(manager.MyPlayerID, MCMatchRule::Supported);
        guest.SendSeatsInPlace(manager.MyPlayerID);

        if (!SettleUntil([&] { return GlobalLog()->Room.SeatingGuests.contains(guest.Id()); }))
        {
            return false;
        }

        guest.Ping();

        if (!untilShown)
        {
            return true;
        }

        const bool shown = SettleUntil([&] { return RoomShows(guest.Id()); });
        Settle();
        return shown;
    }

    /// <summary>
    /// Port-only (the workspace's SPEC-coop.md, "Joining"): the seat secret (MCCoopSeatSecret) of the copy whose key
    /// <see cref="KeepCoopCopy"/> keeps seat <paramref name="seat"/> (past the first) for, and a test guest asks as.
    /// </summary>
    inline std::string CoopSecretFor(size_t seat)
    {
        return std::format("{:0{}}", seat, MCRandomIdDigits);
    }

    /// <summary>
    /// Port-only (the workspace's SPEC-coop.md, "Seats and the save"): a new co-op campaign's seats begun: its id given
    /// first (each campaign's keys are its own), this game seated in the first as <paramref name="name"/>, player
    /// <paramref name="player"/>, by its key, as MCCoopSession::HostNew seats it.
    /// </summary>
    inline MCCoopCampaign OwnCoopCampaign(std::string_view name, uint32_t player)
    {
        MCCoopCampaign campaign;
        campaign.Id = MCRandomId();
        REQUIRE(campaign.Seat(MCCoopSeatKey(campaign.Id), name, player).has_value());
        return campaign;
    }

    /// <summary>
    /// Port-only (the workspace's SPEC-coop.md, "Hosting"): a co-op campaign of <paramref name="campaign"/>'s kept as a
    /// game keeps one at a mission's end (MCCoopCampaign::KeepCopy), its seats <paramref name="names"/>' (this game's
    /// player first), at mission <paramref name="mission"/> (its index); its id. Its start dealt loads the campaign's
    /// start into the game, which is left as the main menu finds it: no campaign loaded. Port-only ("Joining", "Seats
    /// and the save"): each seat kept by its key: the key in the campaign of the game whose seat secret
    /// <paramref name="copies"/> gives for the seat, else this game's (the first) or CoopSecretFor's.
    /// </summary>
    inline std::string KeepCoopCopy(MCSaves::MCCampaign campaign, std::span<const std::string_view> names,
                                    int32_t mission, std::span<const std::string> copies = {})
    {
        // The other seats' players.
        constexpr uint32_t FirstPlayer = 11;
        MCCoopCampaign kept;
        kept.Id = MCRandomId();

        for (size_t seat = 0; seat < names.size(); seat++)
        {
            const std::string key = seat < copies.size() && !copies[seat].empty() ? MCCoopSeatKey(kept.Id, copies[seat])
                                    : seat == 0 ? MCCoopSeatKey(kept.Id)
                                                : MCCoopSeatKey(kept.Id, CoopSecretFor(seat));
            REQUIRE_EQ(kept.Seat(key, names[seat], FirstPlayer + static_cast<uint32_t>(seat)), std::optional(seat));
        }

        REQUIRE(kept.DealStart(MCSaves::StartFileOf(campaign)));
        // Its image is the game's at the copy's mission.
        kept.Mission = mission;
        GlobalLog()->CurrentMission = mission;
        const std::expected<std::vector<uint8_t>, std::string> image = kept.Image();
        REQUIRE(image.has_value());
        REQUIRE_EQ(MCCoopCampaign::KeepCopy(*image), MCCoopKept::Kept);
        GlobalLog()->CurrentMission = -1;
        return kept.Id;
    }

    /// <summary>Port-only (the r16 review): where a copy blocked (<see cref="BlockCoopCopy"/>) waits, beside its place.</summary>
    inline constexpr std::string_view BlockedCopySuffix = ".held";

    /// <summary>The file of co-op campaign <paramref name="id"/>'s copy in this game's save folder.</summary>
    inline std::filesystem::path CoopCopyFile(std::string_view id)
    {
        return MCFileSystem::ResolveWrite(GamePath(SavePath, id, MCCoopCampaign::CopyExtension));
    }

    /// <summary>
    /// Port-only (the r16 review): where this game keeps co-op campaign <paramref name="id"/>'s copy, a folder made in
    /// place of the file (the copy there set aside): it can't be written, as on a full disk.
    /// </summary>
    inline void BlockCoopCopy(std::string_view id)
    {
        const std::filesystem::path copy = CoopCopyFile(id);

        if (std::filesystem::exists(copy))
        {
            std::filesystem::rename(copy, copy.string() + std::string(BlockedCopySuffix));
        }

        REQUIRE(std::filesystem::create_directory(copy));
    }

    /// <summary>Port-only (the r16 review): campaign <paramref name="id"/>'s copy as before <see cref="BlockCoopCopy"/>: its folder gone, the copy set aside back.</summary>
    inline void UnblockCoopCopy(std::string_view id)
    {
        const std::filesystem::path copy = CoopCopyFile(id);
        const std::filesystem::path held = copy.string() + std::string(BlockedCopySuffix);
        REQUIRE(std::filesystem::remove(copy));

        if (std::filesystem::exists(held))
        {
            std::filesystem::rename(held, copy);
        }
    }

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
    inline void CoopFramesShot(std::string_view name)
    {
        const std::shared_ptr<MCDisplay> display = MCInput::Display();
        REQUIRE(display != nullptr);
        REQUIRE(MCMenusPictures::SetWindowPixels(*display, CoopFramesWindow.Width, CoopFramesWindow.Height));
        Settle();
        std::cout << std::format("  {}: {}\n", name, MCMenusPictures::WindowNow(*display, name));
    }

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
    inline void KeepCoopCopies(size_t count, std::span<const std::string_view> names)
    {
        for (size_t copy = 0; copy < count; copy++)
        {
            KeepCoopCopy(MCSaves::MCCampaign::Original, names, static_cast<int32_t>(copy + 1));
        }
    }

    /// <summary>
    /// Port-only (Redux HD; the workspace's SPEC-coop.md, "Hosting"): <paramref name="screen"/>'s co-op campaign list of
    /// <paramref name="rows"/> rows, more than it shows, its first picked with the keys on it: <see cref="CoopListRows"/>
    /// rows show, the rail beside them, the well inside its column and over what follows it, the fade at its foot; Down
    /// to the last, each row picked whole in view, the fade gone at the end; the wheel over the list scrolls it back up,
    /// the fade again. <paramref name="settle"/> runs the game after each press.
    /// </summary>
    inline void CheckLongCoopList(const MCRmlScreen& screen, size_t rows, const std::function<void()>& settle)
    {
        // How far a row may lie past the list's room and still show whole (RmlUi's layout is floats).
        constexpr float Slack = 0.5f;
        // The wheel turned a notch up, at a frame of the game's 15 a second.
        constexpr int32_t NotchUp = 1;
        constexpr float Frame = 1.0f / 15.0f;
        Rml::Element* list = ElementOf(screen, CoopListId);
        REQUIRE(list != nullptr);
        Rml::Element* fade = list->GetNextSibling();
        REQUIRE((fade != nullptr && fade->IsClassSet("fade")));
        Rml::Element* well = list->GetParentNode();
        REQUIRE(well != nullptr);
        Rml::Element* column = well->GetParentNode();
        REQUIRE(column != nullptr);
        const auto top = [](Rml::Element& element) { return element.GetAbsoluteOffset(Rml::BoxArea::Border).y; };
        const auto foot = [&top](Rml::Element& element)
        { return top(element) + element.GetBox().GetSize(Rml::BoxArea::Border).y; };
        const auto picked = [list] { return list->QuerySelector(".coop-row.picked"); };
        const auto pickedInView = [&]
        {
            Rml::Element* row = picked();
            const float roomTop = top(*list) + list->GetClientTop();
            return row != nullptr && top(*row) >= roomTop - Slack &&
                   foot(*row) <= roomTop + list->GetClientHeight() + Slack;
        };

        Rml::ElementList shown;
        list->GetElementsByClassName(shown, "coop-row");
        std::erase_if(shown, [](Rml::Element* row) { return !row->IsVisible(); });
        REQUIRE(rows > CoopListRows);
        REQUIRE_EQ(shown.size(), rows);
        const float row = shown.front()->GetBox().GetSize(Rml::BoxArea::Margin).y;
        CHECK(std::abs(list->GetClientHeight() - row * static_cast<float>(CoopListRows)) <= Slack);
        CHECK(list->GetScrollHeight() > list->GetClientHeight() + Slack);
        // The rail takes its room at the list's right.
        CHECK(list->GetClientWidth() < list->GetBox().GetSize(Rml::BoxArea::Padding).x);
        CHECK(foot(*well) <= foot(*column) + Slack);

        if (Rml::Element* next = well->GetNextSibling(); next != nullptr)
        {
            CHECK(foot(*well) <= top(*next) + Slack);
        }

        CHECK_EQ(list->GetScrollTop(), 0.0f);
        CHECK(fade->IsVisible());
        REQUIRE(picked() == shown.front());

        for (size_t at = 1; at < rows; at++)
        {
            MCScreenInput::RealKey(SDL_SCANCODE_DOWN);
            settle();
            const MCTest::Scope scope{std::format("row {}", at)};
            CHECK(picked() == shown[at]);
            CHECK(pickedInView());
        }

        CHECK(list->GetScrollTop() + list->GetClientHeight() >= list->GetScrollHeight() - Slack);
        CHECK(!fade->IsVisible());

        const float scrolled = list->GetScrollTop();
        const Rml::Vector2f middle =
            list->GetAbsoluteOffset(Rml::BoxArea::Border) + list->GetBox().GetSize(Rml::BoxArea::Border) / 2.0f;
        MCScreenInput::PixelMove(middle.x, middle.y, Frame);
        MCScreenInput::RealWheel(NotchUp);
        settle();
        CHECK(list->GetScrollTop() < scrolled);
        CHECK(fade->IsVisible());
    }

    /// <summary>
    /// CAMPAIGNS opened from the main menu, package <paramref name="package"/>'s campaign in <paramref name="campaign"/>'s
    /// slot picked and its NEW CAMPAIGN pressed, as a player starts one (SPEC-campaigns.md: the data changed in place).
    /// </summary>
    inline void NewFromCampaigns(std::string_view package, MCSaves::MCCampaign campaign)
    {
        MCCampaignsMenu::Open();
        Settle();
        const MCOptionalRef<MCCampaignsScreen> screen = MCCampaignsMenu::Screen();
        REQUIRE(screen.has_value());
        const std::vector<MCMainMenuModel::MCCampaignEntry>& campaigns = screen->get().Campaigns();
        const auto found = std::ranges::find_if(campaigns, [&](const MCMainMenuModel::MCCampaignEntry& entry)
                                                { return entry.Package == package && entry.Campaign == campaign; });
        REQUIRE(found != campaigns.end());
        screen->get().Pick(static_cast<int>(found - campaigns.begin()));
        std::cout << std::format("  CAMPAIGNS: {} picked ({})\n", found->Name, found->Line());
        screen->get().PressNew();
        Settle();
    }
}
