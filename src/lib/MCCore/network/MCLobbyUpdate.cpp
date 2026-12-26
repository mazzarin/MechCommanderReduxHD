#include "stdafx.h"
#include "gui/MCScreenFlow.h"
#include "logistics/MCMenuScreens.h"
#include "network/MCLobbyUpdate.h"
#include "network/MCRoomEnd.h"
#include "ui/MCRmlFlow.h"
#include "gui/MCGuiStartup.h"
#include "linkup/MCFidpPlayer.h"
#include "linkup/MCFidpSession.h"
#include "linkup/MCSessionManager.h"
#include "logistics/MCInternetMenu.h"
#include "logistics/MCLogChat.h"
#include "logistics/MCChatView.h"
#include "logistics/MCCoopPackages.h"
#include "logistics/MCCoopSession.h"
#include "logistics/MCMenuDialog.h"
#include "main/MCGameStrings.h"
#include "main/MCLogistics.h"
#include "main/MCUpdater.h"
#include "network/MCMultiPlayer.h"
#include "network/MCInternetGame.h"
#include "network/MCRemove.h"
#include "network/MCMultiPlayerMessages.h"
#include "network/MCRejoinNote.h"
#include "platform/MCDirectPlay.h"
#include "platform/MCFileSystem.h"
#include "sprite/MCHdArt.h"

namespace
{
    using Clock = std::chrono::steady_clock;
    using MCLobbyUpdate::SendTime;
    using MCLobbyUpdate::TryEvery;

    /// <summary>The logistics state of the room's waiting screen (the connect screen), as a lobby's start shows it.</summary>
    constexpr int32_t WaitingState = 0xe;
    /// <summary>The original's "Your connection to the game was unsuccesful..." (a lobby's join that failed).</summary>
    constexpr uint32_t JoinFailedString = 0x370;
    constexpr int32_t StringBuffer = 0xfe;

    /// <summary>What a rejoin that failed says: no room at the address, a full one, one whose match started.</summary>
    constexpr std::string_view RoomGoneText = "Couldn't join the room again: it has closed.";
    /// <summary>Port-only (Redux HD): the room a removed guest is kept out of (MCRemove::KeptOutLine).</summary>
    constexpr std::string_view TheRoom = "the room";
    constexpr std::string_view RoomFullText = "Couldn't join the room again: it is full.";
    /// <summary>Port-only (Redux HD): what a launcher's guest whose room stayed full is told, never in it before.</summary>
    constexpr std::string_view LobbyRoomFullText = "Couldn't join: the room is full.";
    constexpr std::string_view RoomStartedText = "Couldn't join the room again: its match has started.";
    /// <summary>What a host's rejoin that failed says: it couldn't host the room on its port again.</summary>
    constexpr std::string_view RoomNotReopenedText = "Couldn't reopen your room.";

    /// <summary>The UPDATE page's line for an update ready to join a game the INTERNET screen picked.</summary>
    constexpr std::string_view JoinAfterFormat = "DOWNLOADED. RESTART TO INSTALL IT AND JOIN {}.";
    /// <summary>The remade UPDATE's, in sentence case (MCLobbyUpdate::JoinAfterLine).</summary>
    constexpr std::string_view JoinAfterLineFormat = "Downloaded. Restart to install it and join {}.";

    /// <summary>The UPDATE page's line for an update ready in a room (MCLobbyUpdate::ReadyText).</summary>
    constexpr std::string_view AfterMatchText = "DOWNLOADED. IT WILL INSTALL AFTER THE MATCH.";
    /// <summary>...for a program in already (main/MCUpdater.h's MCGoesIn), and one whose setup waits for the player's start.</summary>
    constexpr std::string_view NextMatchFormat = "VERSION {} IS IN. IT PLAYS FROM YOUR NEXT MATCH.";
    constexpr std::string_view PlayersStartFormat = "VERSION {} INSTALLS WHEN YOU START REDUX HD YOURSELF.";
    constexpr std::string_view GuestRestartText = "DOWNLOADED. RESTART TO INSTALL IT AND REJOIN THIS ROOM.";
    constexpr std::string_view HostAloneRestartText = "DOWNLOADED. RESTART TO INSTALL IT; YOUR ROOM WILL REOPEN.";
    constexpr std::string_view HostRestartText = "DOWNLOADED. RESTART TO INSTALL IT; EVERYONE WILL REJOIN.";

    /// <summary>
    /// The session screen's line while the room waits for guests away updating (or, after the host's restart was called
    /// off, waiting for it).
    /// </summary>
    constexpr std::string_view StartWaitsFormat = "WAITING FOR {} TO REJOIN.";
    /// <summary>What START asks while several guests are away updating (one: its name, as UpdatingText says it).</summary>
    constexpr std::string_view StartWithoutThemFormat = "{} ARE UPDATING. START WITHOUT THEM?";
    /// <summary>What START asks of one guest away updating, after UpdatingText.</summary>
    constexpr std::string_view StartWithoutOneFormat = "{} START WITHOUT {}?";
    /// <summary>Port-only (Redux HD): what START asks of a rematch's guest not back yet, and of several.</summary>
    constexpr std::string_view NotBackYetFormat = "{} ISN'T BACK YET. START WITHOUT {}?";
    constexpr std::string_view NotBackYetThemFormat = "{} AREN'T BACK YET. START WITHOUT THEM?";
    /// <summary>Port-only (SPEC-menus.md's stage 4): the same over the remade room, as sentences, names as typed.</summary>
    constexpr std::string_view StartWaitsSentence = "Waiting for {} to rejoin.";
    constexpr std::string_view StartWithoutThemSentence = "{} are updating. Start without them?";
    constexpr std::string_view StartWithoutOneSentence = "{} Start without {}?";
    constexpr std::string_view NotBackYetSentence = "{} isn't back yet. Start without {}?";
    constexpr std::string_view NotBackYetThemSentence = "{} aren't back yet. Start without them?";
    /// <summary>What the room's other games say of player <paramref name="name"/> whose restart into an update is off.</summary>
    constexpr std::string_view UpdateOffFormat = "{} ISN'T UPDATING AFTER ALL.";
    /// <summary>What the room's games say of player <paramref name="name"/> whose time to rejoin is over.</summary>
    constexpr std::string_view NotBackFormat = "{} DIDN'T REJOIN IN TIME.";

    /// <summary>A guest restarting into an update, whose place the room keeps until it is back or the wait is over.</summary>
    struct MCComing
    {
        uint32_t Id = 0;
        std::string Name;
        Clock::time_point Until;
        /// <summary>Port-only (Redux HD): a rematch's guest (MCLobbyUpdate::KeepPlacesFor), not one away updating.</summary>
        bool Rematch = false;
    };

    /// <summary>A guest whose place the room has kept, by its id and its name (it comes back with another id).</summary>
    struct MCKept
    {
        uint32_t Id = 0;
        std::string Name;
    };

    /// <summary>
    /// How often a guest of an internet game tries its restarting host's code: the service lets an address try 30 codes
    /// a minute.
    /// </summary>
    constexpr std::chrono::milliseconds InternetTryEvery{2000};

    /// <summary>
    /// What MCLobbyUpdate::RematchHandoff covers beyond its host's waits: the results' close, the room's first listing
    /// out of battle (the service's pace) and the gap to this guest's next try.
    /// </summary>
    constexpr std::chrono::seconds HandoffMargin{5};
    static_assert(MCLobbyUpdate::RematchHandoff >=
                      MCRoomEnd::LeaveWait + MCInternetSetup::DefaultServiceWait + HandoffMargin,
                  "a rematch's guest tries its host's room in battle for as long as the host's handoff can last");
    static_assert(MCLobbyUpdate::RematchHandoff < MCLobbyUpdate::RejoinWait,
                  "a match started without the guest is said before its wait is over");

    /// <summary>A guest's wait for its host, restarting into an update (or, port-only, hosting a rematch).</summary>
    struct MCHostWait
    {
        Clock::time_point Until;
        Clock::time_point NextTry;
        /// <summary>
        /// Port-only (Redux HD): a rematch's wait: until when the service's "in battle" is the host still handing its
        /// room over (MCLobbyUpdate::RematchHandoff), tried again rather than said.
        /// </summary>
        std::optional<Clock::time_point> HandoffUntil;
        /// <summary>
        /// Port-only (Redux HD): what the service said of the last try (Unreached: no word, or none yet), and a removal's
        /// seconds left: a wait that runs out says them.
        /// </summary>
        MCRoomRefusal Refused = MCRoomRefusal::Unreached;
        std::optional<std::chrono::seconds> KeptOut;
        /// <summary>The name this guest joins with again.</summary>
        std::string PlayerName;
        /// <summary>An internet game's code: the host comes back to it (its place kept on the service).</summary>
        std::optional<std::string> Code;
        /// <summary>The internet game is public, as this guest knew it: each try's links take relays only.</summary>
        bool RelayOnly = false;
        /// <summary>Where the room is looked for again: the code, or the host's address.</summary>
        std::string Address;
        /// <summary>
        /// Port-only (the WIP 16 review): the player this guest was in the room (0: none known), said on each try's card
        /// (MCJoinCard): the host keeps its places by id, and a card saying 0 was a newcomer's.
        /// </summary>
        uint32_t WasId = 0;
    };

    /// <summary>RESTART was taken: when the update installs; this game then quits.</summary>
    std::optional<Clock::time_point> RestartAt;
    bool Restarting = false;
    /// <summary>
    /// Port-only (Redux HD): the player a guest restarting into its room is there, which its new version says again
    /// (MCRejoinNote::WasSwitch) so the room takes it back as itself; none for a host's restart, or none under way.
    /// </summary>
    std::optional<uint32_t> RestartsAs;
    /// <summary>The players in the room at RESTART, the host's guests: their places are kept if the restart is called off.</summary>
    std::vector<MCComing> RoomAtRestart;
    /// <summary>
    /// The session whose room's rejoin note couldn't be written: RESTART waits for the match's end in it from then on. Port
    /// fix (Redux HD): in that room alone; in any, until the game was closed.
    /// </summary>
    std::weak_ptr<MCFidpSession> NoteUnwrittenIn;
    /// <summary>The guests restarting into an update, by the order they said so.</summary>
    std::vector<MCComing> Coming;
    /// <summary>
    /// The guests whose places the room has kept: once each a match, so no game holds the room's start again and again
    /// with its Updating (one after its wait was over, or after it came back, is ignored).
    /// </summary>
    std::vector<MCKept> KeptOnce;
    /// <summary>
    /// Port fix (Redux HD): the session whose room those are: another numbers its players afresh, and has kept no one's
    /// place (<see cref="KeptHere"/>).
    /// </summary>
    std::weak_ptr<MCFidpSession> KeptOnceIn;
    /// <summary>
    /// The room (its session's instance) that has kept this guest's place once already: it said it restarts and called it
    /// off, or it is back from its update (the start with -rejoin). Its next update then installs after the match, as the
    /// room would keep no place for it. Another room has kept none: a restarted host's new one, a rematch's, the next one
    /// joined; one whose host's restart is called off is the same, and its host remembers.
    /// </summary>
    std::optional<_GUID> OwnPlaceKept;
    std::optional<MCHostWait> HostWait;
    /// <summary>
    /// The room (its session's instance) this guest left to wait for its restarting host: back in it, the host's restart
    /// was called off and the room's places kept stand; another is the host's new version's, which has kept none.
    /// </summary>
    std::optional<_GUID> RoomLeft;
    /// <summary>
    /// A guest away updating left the session: the session screen looks again at the next frame, once the session has
    /// let it go (its leave is told before then), so it no longer counts for START.
    /// </summary>
    bool AwayLeft = false;
    /// <summary>A game the INTERNET screen picked that needs the update: the new version joins it.</summary>
    std::optional<MCLobbyUpdate::MCJoinAfter> JoinAfter;
    /// <summary>The tests' clock, when one is set (MCLobbyUpdate::SetClock).</summary>
    MCLobbyUpdate::MCClock TestClock;

    /// <summary>Now, for the room's waits.</summary>
    Clock::time_point Now()
    {
        return TestClock ? TestClock() : Clock::now();
    }

    /// <summary><paramref name="text"/> in capitals, as the menus write names.</summary>
    std::string Upper(std::string_view text)
    {
        return MCUpperText(text);
    }

    /// <summary>What the room's other games say of a player restarting into an update: over the remade screens, and in
    /// 1998's capitals.</summary>
    constexpr std::string_view UpdatingSentence = "{} is updating.";
    constexpr std::string_view UpdatingCapitals = "{} IS UPDATING.";

    /// <summary>What the room's other games say of player <paramref name="name"/> restarting into an update.</summary>
    std::string UpdatingText(std::string_view name)
    {
        // Port-only (SPEC-menus.md's stage 4): over the remade screens, a sentence with the name as typed.
        if (MCRmlFlow::Showing())
        {
            return std::format(UpdatingSentence, name);
        }

        return std::format(UpdatingCapitals, Upper(name));
    }

    /// <summary>
    /// <see cref="UpdatingText"/> for the chat: the name alone in the chat's 1998 bytes (as typed, or in capitals while
    /// UTF-8), so the sentence's words are never cut by a long name's conversion.
    /// </summary>
    std::string UpdatingBytes(std::string_view name)
    {
        return MCRmlFlow::Showing() ? std::format(UpdatingSentence, MCChatView::AsNameBytes(name))
                                    : std::format(UpdatingCapitals, MCChatView::AsUpperNameBytes(name));
    }

    /// <summary>
    /// The places kept changed: the session screen's line names whom the room waits for (MCRoomModel::CheckGoodToGo).
    /// </summary>
    void PlacesChanged()
    {
        if (const std::shared_ptr<MCLogistics> logistics = GlobalLog(); logistics != nullptr && logistics->Room.Made())
        {
            logistics->Room.CheckGoodToGo();
        }
    }

    /// <summary>
    /// The room's last kept place went: the room closes again if a match closed it (the session locked at START); before
    /// START it takes players anyway.
    /// </summary>
    void CloseRoomAgain()
    {
        if (MCSessionManager& manager = *MultiPlayer()->SessionManager; manager.SessionLocked())
        {
            manager.AdmitNewPlayers(false);
        }
    }

    /// <summary>
    /// The match starts while places are kept (START's OK, a configured match, or a start that crossed a guest's
    /// Updating): they go, a guest still away leaves its team (its slots would be counted for a player
    /// who can't come back), and the room takes no new players again.
    /// </summary>
    void DropPlaces()
    {
        SDL_Log("Lobby updates: the match starts: the room no longer keeps %zu updating players' places",
                Coming.size());

        for (const MCComing& coming : Coming)
        {
            if (MCLobbyUpdate::Away(coming.Id) && GlobalLog()->Room.Made())
            {
                GlobalLog()->Room.RemovePlayer(coming.Id);
            }
        }

        Coming.clear();

        if (MultiPlayer()->IsHost)
        {
            MultiPlayer()->SessionManager->AdmitNewPlayers(false);
        }

        PlacesChanged();
    }

    /// <summary>
    /// Whether <paramref name="player"/>'s build can rejoin around a restart into an update: it keeps a restarting
    /// guest's place, and waits for its restarting host.
    /// </summary>
    bool Rejoins(const MCFidpPlayer& player)
    {
        const auto said = MultiPlayer()->PlayerRules.find(player.Id);
        return said != MultiPlayer()->PlayerRules.end() && (said->second & MCMatchRule::RejoinsHost) != 0;
    }

    /// <summary>
    /// Whether the games that must hear the room's word are up to hear it: on the host, each guest's has said its room's
    /// screen is up (MCFidpPlayer::HeardPing, SeatsInPlace). A joiner's game still opening the room would miss the host's
    /// restart, and take its leave for a lost connection. Port fix (Redux HD): as would one still on the match's results,
    /// whose word is of the room before it (MCFidpPlayer::RoomClosed); and on a guest, the host's, which keeps its place
    /// only in its room.
    /// </summary>
    bool RoomsUp()
    {
        const MCMultiPlayer& game = *MultiPlayer();

        if (!game.IsHost)
        {
            const std::shared_ptr<MCFidpPlayer> host = game.SessionManager->GetPlayer(game.HostID);
            return host == nullptr || (!host->RoomClosed && !MCRoomEnd::OnResults(host->Id));
        }

        return std::ranges::all_of(game.SessionManager->OtherPlayers(), [](const std::shared_ptr<MCFidpPlayer>& player)
                                   { return !player->RoomClosed && (player->HeardPing || player->SeatsInPlace); });
    }

    /// <summary>The room this guest is in has kept its place, now or as it came back to it (OwnPlaceKept).</summary>
    void NoteOwnPlaceKept()
    {
        const std::shared_ptr<MCFidpSession> room = MultiPlayer()->SessionManager->CurrentSession();

        if (!MultiPlayer()->IsHost && room != nullptr)
        {
            OwnPlaceKept = room->SessionDesc.guidInstance;
        }
    }

    /// <summary>
    /// Whether this game is a guest whose room has kept its place once already (OwnPlaceKept). Port fix (Redux HD): that
    /// room alone; any room's was every later one's, so a guest had no RESTART in a rematch's room, nor in another host's.
    /// </summary>
    bool OwnPlaceUsed()
    {
        const std::shared_ptr<MCFidpSession> room = MultiPlayer()->SessionManager->CurrentSession();
        return !MultiPlayer()->IsHost && OwnPlaceKept.has_value() && room != nullptr &&
               MCSameGuid(room->SessionDesc.guidInstance, *OwnPlaceKept);
    }

    /// <summary>The guests whose places this session's room has kept (KeptOnce).</summary>
    std::vector<MCKept>& KeptHere()
    {
        if (const std::shared_ptr<MCFidpSession> session = MultiPlayer()->SessionManager->CurrentSession();
            KeptOnceIn.lock() != session)
        {
            KeptOnce.clear();
            KeptOnceIn = session;
        }

        return KeptOnce;
    }

    /// <summary>
    /// Whether the room has kept a place for <paramref name="player"/> before, by its id (moved to its new one on a
    /// recognised return). The WIP 16 review: by its name too, a second player of the name got no place kept.
    /// </summary>
    bool KeptBefore(const MCFidpPlayer& player)
    {
        return std::ranges::contains(KeptHere(), player.Id, &MCKept::Id);
    }

    /// <summary>Sends this game's <paramref name="type"/> (Updating or RestartOff, a header alone) to every player.</summary>
    void SendToRoom(MCMPMessageType type)
    {
        MCMPLongMessage message{};
        message.Header = PlainHeader(type);
        MultiPlayer()->SessionManager->SendPlainMessage(0, LinkupBytes(message));
    }

    /// <summary>
    /// Port (Redux HD): whether this game is in an internet game's room the menus opened (the INTERNET screen's), which
    /// restarts into an update and comes back as a lobby's does.
    /// </summary>
    bool InMenusInternetRoom()
    {
        const std::shared_ptr<MCMultiPlayer> game = MultiPlayer();
        return !LobbyLaunchArgs.Active && game != nullptr && game->SessionManager != nullptr &&
               game->SessionManager->Internet != nullptr;
    }

    /// <summary>
    /// The words a restart into an update starts with to come back to the room: a lobby's own, or an internet room's the
    /// menus opened (a host's game back in its place on the service); none when the room can't be named yet.
    /// </summary>
    std::optional<std::string> RoomCommandLine()
    {
        const std::shared_ptr<MCMultiPlayer> game = MultiPlayer();

        if (game == nullptr || game->SessionManager == nullptr)
        {
            SDL_Log("Lobby updates: no multiplayer session to come back to after the restart");
            return std::nullopt;
        }

        MCSessionManager& manager = *game->SessionManager;

        if (LobbyLaunchArgs.Active)
        {
            // A lobby's guest of a game it found public comes back to it through relays only, as it played it.
            if (!LobbyLaunchArgs.IsHost && !LobbyLaunchArgs.Public && manager.Internet != nullptr &&
                manager.Internet->Public())
            {
                MCLobbyLaunchArgs args = LobbyLaunchArgs;
                args.CommandLine = std::format("{} {}", args.CommandLine, MCRejoinNote::PublicSwitch);
                args.Public = true;
                return MCRejoinNote::LobbyCommandLine(args);
            }

            return MCRejoinNote::LobbyCommandLine(LobbyLaunchArgs);
        }

        const std::optional<MCRejoinNote::MCRoom> room = MCLobbyUpdate::RoomNow();

        if (manager.Internet == nullptr || !room.has_value() || (room->Hosting && !room->Place.has_value()))
        {
            return std::nullopt;
        }

        return MCRejoinNote::InternetRoomCommandLine(*room);
    }

    /// <summary>
    /// A host's internet game keeps its place on the service through a restart (its sockets close as drops), or no
    /// longer does (the restart called off).
    /// </summary>
    void KeepInternetPlace(bool kept)
    {
        if (const std::shared_ptr<MCMultiPlayer> game = MultiPlayer();
            game != nullptr && game->IsHost && game->SessionManager->Internet != nullptr)
        {
            game->SessionManager->Internet->KeepPlace(kept);
        }
    }

    /// <summary>The name this game takes in the room (as SetupLobbyConnection takes it).</summary>
    std::string PlayerName()
    {
        return LaunchPlayerName();
    }

    /// <summary>
    /// The address of the room (as SetupLobbyConnection joins it). Port-only (Redux HD): the host as this guest reached
    /// it, when it's in its session: a name typed (or a launcher's) is looked up no more, as the rejoin's first search
    /// did in its frame (each connection's DirectPlay looks a name up afresh).
    /// </summary>
    std::string RoomAddress(const MCSessionManager& manager)
    {
        constexpr std::string_view OwnMachine = "127.0.0.1";

        if (const std::optional<std::string> reached =
                manager.DirectPlay != nullptr ? manager.DirectPlay->JoinedAddress() : std::nullopt;
            reached.has_value())
        {
            return *reached;
        }

        return !LobbyLaunchArgs.Address.empty() ? LobbyLaunchArgs.Address : std::string(OwnMachine);
    }

    /// <summary>The room's waiting screen, as a lobby's start shows it (its button ends the game).</summary>
    void ShowWaitingScreen()
    {
        // Port-only (SPEC-menus.md's stage 2): through the flow, with the one fade.
        MCScreenFlow::Change("waiting",
                             []
                             {
                                 MCLogistics& logistics = *GlobalLog();
                                 logistics.NoteTop(MCMenuScreens::ReadyRoom());
                                 logistics.LogisticsState = WaitingState;
                                 logistics.ShowLogScreen(true, true);
                             });
    }

    /// <summary>
    /// The host (<paramref name="hostId"/>) restarts into an update: this guest leaves the room at once, says so, and
    /// joins the same address again (Frame) for MCLobbyUpdate::RejoinWait.
    /// </summary>
    void WaitForHost(uint32_t hostId)
    {
        MCMultiPlayer& game = *MultiPlayer();
        MCSessionManager& manager = *game.SessionManager;
        const std::shared_ptr<MCFidpPlayer> host = manager.GetPlayer(hostId);
        const std::string name = host != nullptr ? host->Name : std::string("THE HOST");
        // Port (Redux HD): an internet game's host comes back to the same code, its place kept on the service; a public
        // game's guest joins it again through relays only.
        std::optional<std::string> code =
            manager.Internet != nullptr ? std::optional(manager.Internet->Code()) : std::nullopt;
        const bool relayOnly = manager.Internet != nullptr && manager.Internet->Public();
        const std::string address = code.value_or(RoomAddress(manager));
        const std::shared_ptr<MCFidpPlayer> self = manager.MyPlayer();
        const std::string playerName = LobbyLaunchArgs.Active || self == nullptr ? PlayerName() : self->Name;
        SDL_Log("Lobby updates: the host %s restarts into an update; joining %s again", name.c_str(), address.c_str());
        // Known: the room is this game's (Updating takes only a room's).
        RoomLeft = manager.CurrentSession()->SessionDesc.guidInstance;
        GlobalLog()->DestroyMultiplayer();
        game.LeaveSession();
        // The places this guest saw kept: the room's guests back (or not) while it is away go unseen. Which places the
        // room has kept stands until this guest knows whether it comes back to the same room (TryHostAgain).
        Coming.clear();
        manager.ConnectTcp(address);

        // A lobby's game waits on the lobby's waiting screen; the menus' on the INTERNET screen it came from.
        if (LobbyLaunchArgs.Active)
        {
            ShowWaitingScreen();
        }
        else
        {
            ShowInternetScreen();
        }

        ShowWaitingDialog(UpdatingText(name));
        const Clock::time_point now = Now();
        HostWait = MCHostWait{.Until = now + MCLobbyUpdate::RejoinWait,
                              .NextTry = now,
                              .PlayerName = playerName,
                              .Code = std::move(code),
                              .RelayOnly = relayOnly,
                              .Address = address,
                              .WasId = self != nullptr ? self->Id : 0};
        manager.PlayerData = MCOwnJoinCard(HostWait->WasId);
    }

    /// <summary>The guest's wait for its host is over: its joins' card says no player again.</summary>
    void EndHostWait()
    {
        HostWait.reset();

        if (const std::shared_ptr<MCMultiPlayer> game = MultiPlayer(); game != nullptr)
        {
            game->SessionManager->PlayerData = MCOwnJoinCard();
        }
    }

    /// <summary>
    /// Says a join failed with <paramref name="text"/>: a lobby's game's OK ends the game, back to the lobby; the menus'
    /// says it over the INTERNET screen.
    /// </summary>
    void ShowJoinFailed(std::string_view text)
    {
        if (LobbyLaunchArgs.Active)
        {
            ShowOkDialog(*GlobalLog()->Message, text, MCRoomEnd::LeaveForLauncher);
            return;
        }

        GlobalLog()->Message->Deactivate(0);
        ShowMenuMessage(text);
    }

    /// <summary>
    /// The guest's wait for its host's room is over without it (ShowJoinFailed's <paramref name="text"/>). Port-only
    /// (SPEC-memory.md's "Between missions"): no match plays next, so a rematch's held art is let go of. Port-only (the
    /// 0.8.6 trial's review; the workspace's SPEC-coop.md, "Leaving"): a co-op campaign kept for the room goes with it,
    /// as from a room left for the games: the next game joined is never taken for the campaign's room.
    /// </summary>
    void GiveUpHostWait(std::string_view text)
    {
        EndHostWait();
        MCRoomEnd::ForgetRoom();
        MCHdArt::LetGoHold();
        MCCoopSession::LetGo();
        ShowJoinFailed(text);
    }

    /// <summary>
    /// Port (Redux HD): an internet guest's try at its host's code: the service's answer and the link, across frames,
    /// before the room is looked for over it. Whether the link is open; otherwise the next try is set.
    /// </summary>
    bool ReachHost(Clock::time_point now)
    {
        MCSessionManager& manager = *MultiPlayer()->SessionManager;

        if (manager.Internet == nullptr && !manager.BeginInternet(false, *HostWait->Code, HostWait->RelayOnly))
        {
            HostWait->NextTry = now + InternetTryEvery;
            return false;
        }

        const MCInternetGame::Stage stage = manager.Internet->Update();
        // What the service said of the game goes with each try after this one.
        HostWait->RelayOnly = HostWait->RelayOnly || manager.Internet->Public();

        if (stage == MCInternetGame::Stage::Ready)
        {
            return true;
        }

        // The host still away (the service says so), or no link: tried again afresh. Port-only (Redux HD): a refusal
        // waiting doesn't clear (its match started, this game removed) ends the wait now, as JOIN says it
        // (MCRoomRefusalOf); the last one kept, for a wait that runs out.
        if (stage == MCInternetGame::Stage::Failed)
        {
            const MCRoomRefusal refusal = MCRoomRefusalOf(manager.Internet->Refusal());
            const std::optional<std::chrono::seconds> keptOut = manager.Internet->KeptOut();
            manager.EndInternet();
            HostWait->Refused = refusal;
            HostWait->KeptOut = keptOut;
            // Port-only (Redux HD): a rematch's room in battle while its host can still be handing it over is its last
            // match's, tried again.
            const bool handingOver = refusal == MCRoomRefusal::Started && HostWait->HandoffUntil.has_value() &&
                                     now < *HostWait->HandoffUntil;

            if (MCRefusalLasts(refusal) && !handingOver)
            {
                SDL_Log("Lobby updates: the host's game refused this one for good");
                GiveUpHostWait(MCLobbyUpdate::RejoinFailedText(refusal, keptOut));
                return false;
            }

            if (handingOver)
            {
                SDL_Log("Lobby updates: the host's room is still in its last match; trying again");
            }

            HostWait->NextTry = now + InternetTryEvery;
            return false;
        }

        HostWait->NextTry = now;
        return false;
    }

    /// <summary>The guest's next try at joining its host's room again, or the end of its wait.</summary>
    void TryHostAgain(Clock::time_point now)
    {
        MCSessionManager& manager = *MultiPlayer()->SessionManager;

        if (HostWait->Code.has_value() && !ReachHost(now))
        {
            // Given up at a refusal that lasts.
            if (!HostWait.has_value())
            {
                return;
            }

            // Port-only (Redux HD): as the service last said (full, in battle), else the room has closed.
            if (now >= HostWait->Until)
            {
                SDL_Log("Lobby updates: the host's game didn't come back");
                manager.EndInternet();
                GiveUpHostWait(MCLobbyUpdate::RejoinFailedText(HostWait->Refused, HostWait->KeptOut));
            }

            return;
        }

        // Port-only (Redux HD): over the menus, a try doesn't wait for the host's answers to its join (which held the
        // frames): the join under way is moved along the next frame.
        const MCLobbyJoin tried = manager.TryLobbyJoin(HostWait->PlayerName, false);

        if (tried == MCLobbyJoin::Joining)
        {
            HostWait->NextTry = now;
            return;
        }

        if (tried == MCLobbyJoin::Joined)
        {
            // The host's new version opens a new room, which has kept no one's place; back in the same room (the host's
            // restart called off), its host remembers whose it has kept, this guest's too.
            const std::shared_ptr<MCFidpSession> room = manager.CurrentSession();
            const bool sameRoom =
                room != nullptr && RoomLeft.has_value() && MCSameGuid(room->SessionDesc.guidInstance, *RoomLeft);
            SDL_Log("Lobby updates: back in the room (%s)", sameRoom ? "the same one" : "the host's new one");

            if (!sameRoom)
            {
                MCRoomEnd::ForgetRoom();
            }

            RoomLeft.reset();
            EndHostWait();

            // A lobby's game is the lobby's again; port-only (Redux HD): the menus' is theirs, as their JOIN GAME leaves
            // it (the host's setup names its host and server).
            if (LobbyLaunchArgs.Active)
            {
                MultiPlayer()->StartLobbyGame();
            }
            else
            {
                NumLanPlayers = static_cast<int32_t>(manager.GetPlayers(nullptr).size());
            }

            DestroyConnectStatusWindow();
            // Straight into the room, which its host shows again with this guest in it.
            // Port-only (SPEC-menus.md's stage 2): through the flow, the room landing where a launcher's (or the
            // menus') room is.
            MCScreenFlow::Land(MCMenuScreens::RoomStack());
            MCMenuScreens::OpenRoom("room");
            return;
        }

        // A host's new version whose match this game can't play refused it at the door: waiting changes nothing.
        if (tried == MCLobbyJoin::Refused && manager.LastRoomRefusal == MCRoomRefusal::Lacks)
        {
            SDL_Log("Lobby updates: the host's room refused this game: it lacks %s", manager.RefusalReason().c_str());
            GiveUpHostWait(MCLobbyUpdate::RejoinFailedText(MCRoomRefusal::Lacks));
            return;
        }

        // A room that refused the join (the host's old one, closed, still answering) is asked again afresh.
        if (tried == MCLobbyJoin::Refused)
        {
            manager.EndInternet();
            manager.ConnectTcp(HostWait->Address);
        }

        if (now < HostWait->Until)
        {
            HostWait->NextTry = now + TryEvery;
            return;
        }

        // Over the menus: by what the tries' searches heard, without waiting for answers.
        const MCRoomRefusal refusal = manager.LobbyRoomRefusal(false);
        SDL_Log("Lobby updates: the host's room didn't come back");
        manager.EndInternet();
        GiveUpHostWait(MCLobbyUpdate::RejoinFailedText(refusal));
    }

    /// <summary>
    /// The places kept for guests away updating: one past its wait goes. The guest is gone from the room: its name and its
    /// place on a team go too, so the room's start waits no more; the room says so, and a host left alone waits for
    /// others.
    /// </summary>
    void KeepPlaces(Clock::time_point now)
    {
        MCMultiPlayer& game = *MultiPlayer();

        for (auto coming = Coming.begin(); coming != Coming.end();)
        {
            if (now < coming->Until)
            {
                ++coming;
                continue;
            }

            // A guest still here never left (its host's restart was called off before it went).
            const bool stayed = game.SessionManager->GetPlayer(coming->Id) != nullptr;
            SDL_Log("Lobby updates: %s %s", coming->Name.c_str(), stayed ? "stayed" : "didn't rejoin in time");
            const MCComing gone = *coming;
            coming = Coming.erase(coming);

            if (game.IsHost && Coming.empty())
            {
                CloseRoomAgain();
            }

            if (!stayed && GlobalLog()->Room.Made())
            {
                GlobalLog()->Room.RemovePlayer(gone.Id);
            }

            PlacesChanged();

            if (stayed)
            {
                continue;
            }

            // Port-only (the WIP 15 review): the name in the chat's 1998 bytes, as a said line's sender's.
            if (const MCOptionalRef<MCLogChat> chat = MenusChat(); chat.has_value())
            {
                chat->get().AddLine(std::format(NotBackFormat, MCChatView::AsUpperNameBytes(gone.Name)));
            }
        }
    }

    /// <summary>
    /// RESTART is off (<paramref name="why"/>): the update failed, or the room can't rejoin now. The note goes, the room
    /// is told so that it drops the place it keeps for this game, and a host keeps its guests' places: they left to wait
    /// for it, and join the same address again.
    /// </summary>
    void CallOff(std::string_view why)
    {
        SDL_Log("Lobby updates: the restart is off: %.*s", static_cast<int>(why.size()), why.data());
        RestartAt.reset();
        Restarting = false;
        RestartsAs.reset();
        MCRejoinNote::Withdraw(MCFileSystem::UserRoot());
        KeepInternetPlace(false);

        if (!MCLobbyUpdate::InRoom())
        {
            RoomAtRestart.clear();
            return;
        }

        SendToRoom(MCMPMessageType::RestartOff);

        // The room kept this guest's place once: it keeps none again.
        NoteOwnPlaceKept();

        if (MultiPlayer()->IsHost && !RoomAtRestart.empty())
        {
            const Clock::time_point until = Now() + MCLobbyUpdate::RejoinWait;

            for (MCComing& guest : RoomAtRestart)
            {
                guest.Until = until;
                Coming.push_back(std::move(guest));
            }

            MultiPlayer()->SessionManager->AdmitNewPlayers(true);
            PlacesChanged();
        }

        RoomAtRestart.clear();
    }
}

auto MCLobbyUpdate::InRoom() -> bool
{
    const std::shared_ptr<MCMultiPlayer> game = MultiPlayer();
    return (LobbyLaunchArgs.Active || InMenusInternetRoom()) && game != nullptr &&
           game->SessionManager->CurrentSession() != nullptr;
}

auto MCLobbyUpdate::MatchUnderWay() -> bool
{
    const std::shared_ptr<MCMultiPlayer> game = MultiPlayer();
    const std::shared_ptr<MCLogistics> logistics = GlobalLog();
    return game != nullptr &&
           (game->InLogistics || game->InMission || (logistics != nullptr && logistics->MultiplayerInitialized));
}

namespace
{
    /// <summary>
    /// Port fix (Redux HD): whether this game is a launcher's guest its room was left to by its host: its launcher's words
    /// join a host, so started again with them it looked for one at an address that has none, its room gone.
    /// </summary>
    bool HostsAsLaunchersGuest()
    {
        return LobbyLaunchArgs.Active && !LobbyLaunchArgs.IsHost && MultiPlayer()->IsHost != 0;
    }

    /// <summary>
    /// Whether the room can restart into the update, but for a game that hasn't opened it yet (RoomsUp): a guest away
    /// updating can't be told, so the room restarts only once it is back; the new version comes back only with the
    /// note, which needs the build it starts as; a room keeps a guest's place once. Never into an update that waits for a
    /// start of the player's own: one that comes back to the room is as short as a launcher's.
    /// </summary>
    bool RoomRejoins()
    {
        return MCLobbyUpdate::InRoom() && MCUpdater::CanStartAgain() &&
               MCUpdater::Status().GoesIn != MCUpdater::MCGoesIn::PlayersStart && !MCLobbyUpdate::MatchUnderWay() &&
               !HostsAsLaunchersGuest() && Coming.empty() &&
               NoteUnwrittenIn.lock() != MultiPlayer()->SessionManager->CurrentSession() && !OwnPlaceUsed() &&
               MCUpdater::ExpectedBuild().has_value() &&
               std::ranges::all_of(MultiPlayer()->SessionManager->OtherPlayers(),
                                   [](const auto& player) { return Rejoins(*player); });
    }

    /// <summary>
    /// Whether the update's restart joins the game picked to play once it's in: one that needs a newer version, so only a
    /// new program gets in, never new game files under the same one; nor where the game can't start again (a launcher's
    /// start), with no RESTART to join by.
    /// </summary>
    bool JoinsAfter()
    {
        return JoinAfter.has_value() && MCUpdater::CanStartAgain() &&
               MCUpdater::Status().Brings == MCUpdater::MCBrings::Version && MCUpdater::ExpectedBuild().has_value();
    }
}

auto MCLobbyUpdate::ReadyText() -> std::string
{
    if (!InRoom())
    {
        return JoinsAfter() ? std::format(JoinAfterFormat, Upper(JoinAfter->Name)) : std::string();
    }

    // A lobby's game exits after the match, installing it; the menus' installs it as it restarts or quits. A joiner's
    // game still opening the room holds RESTART back for a moment, the text as it will be.
    if (!RoomRejoins())
    {
        if (!LobbyLaunchArgs.Active)
        {
            return {};
        }

        switch (const MCUpdater::MCStatus& status = MCUpdater::Status(); status.GoesIn)
        {
            case MCUpdater::MCGoesIn::NextStart:
                return std::format(NextMatchFormat, status.Version);
            case MCUpdater::MCGoesIn::PlayersStart:
                return std::format(PlayersStartFormat, status.Version);
            case MCUpdater::MCGoesIn::AsItQuits:
                break;
        }

        return std::string(AfterMatchText);
    }

    if (!MultiPlayer()->IsHost)
    {
        return std::string(GuestRestartText);
    }

    return std::string(MultiPlayer()->SessionManager->OtherPlayers().empty() ? HostAloneRestartText : HostRestartText);
}

auto MCLobbyUpdate::JoinAfterLine() -> std::string
{
    return !InRoom() && JoinsAfter() ? std::format(JoinAfterLineFormat, JoinAfter->Name) : std::string();
}

auto MCLobbyUpdate::CanRestart() -> bool
{
    // Port fix (Redux HD): and the room can be named: a host's internet game has its place on the service, which its new
    // version comes back to. Offered before that, RESTART failed, and none came after.
    return RoomRejoins() && RoomsUp() && RoomCommandLine().has_value();
}

namespace
{
    /// <summary>The guests away updating, named as the menus write names ("ANN, CAL").</summary>
    std::string ComingNames()
    {
        return MCNamedPlayers(
            Coming, [](const MCComing&) { return true; }, [](const MCComing& coming) { return Upper(coming.Name); });
    }

    /// <summary>Port-only (SPEC-menus.md's stage 4): the same as a sentence lists them, as typed ("Ann, Cal and Dan").</summary>
    std::string ComingNamesTyped()
    {
        return MCNamedInSentence(
            Coming, [](const MCComing&) { return true; }, [](const MCComing& coming) { return coming.Name; });
    }
}

auto MCLobbyUpdate::StartWaitsText() -> std::string
{
    return Coming.empty() ? std::string() : std::format(StartWaitsFormat, ComingNames());
}

auto MCLobbyUpdate::StartWaitsLine() -> std::string
{
    return Coming.empty() ? std::string() : std::format(StartWaitsSentence, ComingNamesTyped());
}

auto MCLobbyUpdate::StartQuestion() -> std::string
{
    if (Coming.empty())
    {
        return {};
    }

    // Port-only (SPEC-menus.md's stage 4): over the remade room, sentences with the names as typed.
    const bool sentences = MCRmlFlow::Showing();
    const std::string names = sentences ? ComingNamesTyped() : ComingNames();
    const bool one = Coming.size() == 1;

    // Port-only (Redux HD): a rematch's guests aren't updating.
    if (Coming.front().Rematch)
    {
        const std::string_view format = one ? (sentences ? NotBackYetSentence : NotBackYetFormat)
                                            : (sentences ? NotBackYetThemSentence : NotBackYetThemFormat);
        return one ? std::vformat(format, std::make_format_args(names, names))
                   : std::vformat(format, std::make_format_args(names));
    }

    if (one)
    {
        const std::string updating = UpdatingText(Coming.front().Name);
        return std::vformat(sentences ? StartWithoutOneSentence : StartWithoutOneFormat,
                            std::make_format_args(updating, names));
    }

    return std::vformat(sentences ? StartWithoutThemSentence : StartWithoutThemFormat, std::make_format_args(names));
}

auto MCLobbyUpdate::Away(uint32_t playerId) -> bool
{
    const std::shared_ptr<MCMultiPlayer> game = MultiPlayer();
    return std::ranges::contains(Coming, playerId, &MCComing::Id) && game != nullptr &&
           game->SessionManager != nullptr && game->SessionManager->GetPlayer(playerId) == nullptr;
}

auto MCLobbyUpdate::RoomNow() -> std::optional<MCRejoinNote::MCRoom>
{
    const std::shared_ptr<MCMultiPlayer> game = MultiPlayer();

    if (game == nullptr || game->SessionManager == nullptr)
    {
        return std::nullopt;
    }

    const MCSessionManager& manager = *game->SessionManager;
    const std::shared_ptr<MCFidpSession> session = manager.CurrentSession();
    const std::shared_ptr<MCFidpPlayer> self = manager.MyPlayer();

    if (session == nullptr || self == nullptr)
    {
        return std::nullopt;
    }

    MCRejoinNote::MCRoom room{.Hosting = game->IsHost != 0,
                              .PlayerName = self->Name,
                              .Name = session->Name,
                              .MaxPlayers = static_cast<int32_t>(session->SessionDesc.dwMaxPlayers),
                              .McoMatch = manager.McoMatch};

    // The port it hosts on (the internet game's own HostPort is a guest's word from the service, none on a host).
    if (const uint16_t port = manager.DirectPlay != nullptr ? manager.DirectPlay->HostPort() : uint16_t{0};
        port != MCDirectPlay::DefaultPort)
    {
        room.Port = port;
    }

    if (manager.Internet != nullptr)
    {
        room.Address = manager.Internet->Code();
        room.Public = manager.Internet->Public();
        room.Place = room.Hosting ? manager.Internet->Place() : std::nullopt;
        return room;
    }

    // A LAN guest's host's address as it reached it, else the connection's own.
    const std::optional<std::string> reached =
        !room.Hosting && manager.DirectPlay != nullptr ? manager.DirectPlay->JoinedAddress() : std::nullopt;
    room.Address = reached.value_or(manager.TcpAddress());
    return room;
}

auto MCLobbyUpdate::Restart() -> bool
{
    if (!InRoom())
    {
        // Port (Redux HD): a game the INTERNET screen picked, joined by the new version (the page then installs).
        if (JoinsAfter())
        {
            const std::string words = MCRejoinNote::InternetRoomCommandLine({.Address = JoinAfter->Code,
                                                                             .Public = JoinAfter->RelayOnly,
                                                                             .PlayerName = JoinAfter->PlayerName,
                                                                             .Rejoin = false});

            if (const auto written = MCRejoinNote::Write(
                    MCFileSystem::UserRoot(),
                    {.CommandLine = words, .Build = *MCUpdater::ExpectedBuild(), .Time = MCRejoinNote::Now()});
                !written)
            {
                SDL_Log("Lobby updates: the game to join after the update isn't noted (%s)", written.error().c_str());
            }
            else
            {
                SDL_Log("Lobby updates: restarting into the update, to join game %s", JoinAfter->Code.c_str());
            }
        }

        return false;
    }

    if (RestartAt.has_value() || Restarting)
    {
        return true;
    }

    if (!CanRestart())
    {
        SDL_Log("Lobby updates: RESTART waits: the update installs as the game exits after the match");
        return true;
    }

    // Known: CanRestart.
    const uint64_t build = *MCUpdater::ExpectedBuild();
    // Port-only (Redux HD): a guest's new version says the player it was in the room, so the room takes it back as
    // itself, not by its name.
    const std::optional<uint32_t> was =
        MultiPlayer()->IsHost ? std::nullopt : std::optional(MultiPlayer()->SessionManager->MyPlayerID);
    const std::optional<std::string> roomWords = RoomCommandLine().transform(
        [was](std::string words)
        { return was.has_value() ? std::format("{} {} {}", words, MCRejoinNote::WasSwitch, *was) : words; });
    const std::string commandLine = roomWords.value_or(std::string());

    if (const auto written =
            roomWords.has_value()
                ? MCRejoinNote::Write(MCFileSystem::UserRoot(),
                                      {.CommandLine = commandLine, .Build = build, .Time = MCRejoinNote::Now()})
                : std::expected<void, std::string>(std::unexpected("the room's game isn't on the service yet"));
        !written)
    {
        SDL_Log(
            "Lobby updates: RESTART waits: no rejoin note (%s): the update installs as the game exits after the match",
            written.error().c_str());
        NoteUnwrittenIn = MultiPlayer()->SessionManager->CurrentSession();
        return true;
    }

    // Port (Redux HD): a host's internet game keeps its place on the service, for the new version to come back to.
    KeepInternetPlace(true);
    RestartsAs = was;

    // Every game in the room: the host's guests wait for it, a guest's place is kept.
    SendToRoom(MCMPMessageType::Updating);
    RoomAtRestart.clear();

    if (MultiPlayer()->IsHost)
    {
        for (const std::shared_ptr<MCFidpPlayer>& guest : MultiPlayer()->SessionManager->OtherPlayers())
        {
            RoomAtRestart.push_back({.Id = guest->Id, .Name = guest->Name});
        }
    }

    // What it starts, not its words: a host's place's token is among them (and a room's name may hold anything).
    SDL_Log("Lobby updates: restarting into the update, to start again %s", LobbyStartLogged(commandLine).c_str());
    RestartAt = Now() + SendTime;
    return true;
}

namespace
{
    /// <summary>The guests in a host's room at its RESTART still in it (none have left to wait for it yet).</summary>
    std::string GuestsStaying()
    {
        const std::shared_ptr<MCMultiPlayer> game = MultiPlayer();
        return game == nullptr ? std::string()
                               : MCNamedPlayers(
                                     RoomAtRestart, [&game](const MCComing& guest)
                                     { return game->SessionManager->GetPlayer(guest.Id) != nullptr; },
                                     [](const MCComing& guest) { return Upper(guest.Name); });
    }
}

auto MCLobbyUpdate::Frame() -> void
{
    const Clock::time_point now = Now();

    // A host's restart waits for its guests to leave to wait for it (LeaveWait at most): one whose game takes the word
    // late would find its link gone with the word unread.
    if (RestartAt.has_value() && now >= *RestartAt)
    {
        const std::string staying = GuestsStaying();

        if (staying.empty() || now >= *RestartAt + LeaveWait)
        {
            if (!staying.empty())
            {
                SDL_Log("Lobby updates: installing without waiting longer for %s to leave", staying.c_str());
            }

            // The room may have changed meanwhile: its match started (a guest's RESTART crossing the host's START).
            if (!CanRestart())
            {
                CallOff("the room can't rejoin now");
            }
            else
            {
                RestartAt.reset();
                MCUpdater::Answer(MCUpdater::MCAnswer::Install);
                Restarting = true;
            }
        }
    }

    // An update no longer installing (it failed, meanwhile or since) leaves the room as it was.
    if (Restarting && MCUpdater::Status().Stage != MCUpdater::MCStage::Installing)
    {
        CallOff(MCUpdater::Status().Stage == MCUpdater::MCStage::Failed ? MCUpdater::Status().Error
                                                                        : std::string("the update isn't ready"));
    }

    if (MultiPlayer() == nullptr || GlobalLog() == nullptr)
    {
        return;
    }

    if (HostWait.has_value() && now >= HostWait->NextTry)
    {
        TryHostAgain(now);
    }

    if (!Coming.empty() && MatchUnderWay())
    {
        DropPlaces();
    }

    if (AwayLeft)
    {
        AwayLeft = false;
        PlacesChanged();
    }

    KeepPlaces(now);
}

auto MCLobbyUpdate::Updating(uint32_t fromId) -> void
{
    if (!InRoom() || GlobalLog() == nullptr || MatchUnderWay() || Restarting || RestartAt.has_value())
    {
        return;
    }

    MCMultiPlayer& game = *MultiPlayer();

    if (!game.IsHost && (fromId == game.ServerID || fromId == game.HostID))
    {
        WaitForHost(fromId);
        return;
    }

    const std::shared_ptr<MCFidpPlayer> player = game.SessionManager->GetPlayer(fromId);

    if (player == nullptr || std::ranges::contains(Coming, fromId, &MCComing::Id))
    {
        return;
    }

    // A kept place has START ask and opens the room: only for a build that comes back (its rules said so), and once a
    // room, so no guest keeps the room open again and again.
    if (!Rejoins(*player))
    {
        SDL_Log("Lobby updates: %s's Updating ignored: its game isn't known to rejoin", player->Name.c_str());
        return;
    }

    if (KeptBefore(*player))
    {
        SDL_Log("Lobby updates: %s's Updating ignored: the room has kept its place once already", player->Name.c_str());
        return;
    }

    SDL_Log("Lobby updates: %s restarts into an update; the room keeps its place", player->Name.c_str());
    KeptHere().push_back({.Id = fromId, .Name = player->Name});
    Coming.push_back({.Id = fromId, .Name = player->Name, .Until = Now() + RejoinWait});

    if (game.IsHost)
    {
        game.SessionManager->AdmitNewPlayers(true);
    }

    PlacesChanged();

    // Port-only (the WIP 15 review): the name in the chat's 1998 bytes, as a said line's sender's.
    if (const MCOptionalRef<MCLogChat> chat = MenusChat(); chat.has_value())
    {
        chat->get().AddLine(UpdatingBytes(player->Name));
    }
}

auto MCLobbyUpdate::RestartOff(uint32_t fromId) -> void
{
    // Only the sender's own place, by its id (a session never numbers two players alike).
    const auto coming = std::ranges::find(Coming, fromId, &MCComing::Id);

    if (!InRoom() || GlobalLog() == nullptr || coming == Coming.end())
    {
        return;
    }

    SDL_Log("Lobby updates: %s's restart is off; it stays in the room", coming->Name.c_str());
    const std::string name = coming->Name;
    Coming.erase(coming);

    if (MultiPlayer()->IsHost && Coming.empty())
    {
        CloseRoomAgain();
    }

    PlacesChanged();

    // Port-only (the WIP 15 review): the name in the chat's 1998 bytes, as a said line's sender's.
    if (const MCOptionalRef<MCLogChat> chat = MenusChat(); chat.has_value())
    {
        chat->get().AddLine(std::format(UpdateOffFormat, MCChatView::AsUpperNameBytes(name)));
    }
}

auto MCLobbyUpdate::SetClock(MCClock clock) -> void
{
    TestClock = std::move(clock);
}

auto MCLobbyUpdate::MatchStarts() -> void
{
    // Port-only (Redux HD): a place is kept once a match: the room its end goes back to may be the same session's.
    KeptOnce.clear();
    OwnPlaceKept.reset();

    if (MultiPlayer() != nullptr && GlobalLog() != nullptr && !Coming.empty())
    {
        DropPlaces();
    }
}

auto MCLobbyUpdate::LeftToUpdate(uint32_t playerId) -> bool
{
    return Restarting || RestartAt.has_value() || std::ranges::contains(Coming, playerId, &MCComing::Id);
}

auto MCLobbyUpdate::PlayerLeft(uint32_t playerId) -> void
{
    AwayLeft = AwayLeft || std::ranges::contains(Coming, playerId, &MCComing::Id);
}

auto MCLobbyUpdate::PlayerJoined(uint32_t playerId, std::optional<uint32_t> was) -> void
{
    const std::shared_ptr<MCMultiPlayer> game = MultiPlayer();
    const std::shared_ptr<MCFidpPlayer> player = game != nullptr ? game->SessionManager->GetPlayer(playerId) : nullptr;

    if (player == nullptr)
    {
        return;
    }

    // Port-only (Redux HD): the guest back by the player its card says it was, where a newcomer of its name was taken
    // for it; one whose card says it was no one here is a newcomer; a card that doesn't say (an older build's), and a
    // rematch's guest (numbered afresh in the room hosted again), by its name.
    const auto coming = std::ranges::find_if(Coming,
                                             [&](const MCComing& kept)
                                             {
                                                 if (was.has_value() && *was != 0)
                                                 {
                                                     return !kept.Rematch && kept.Id == *was;
                                                 }

                                                 return kept.Name == player->Name && (kept.Rematch || !was.has_value());
                                             });

    if (coming == Coming.end())
    {
        return;
    }

    SDL_Log("Lobby updates: %s is back from its update", player->Name.c_str());
    const MCComing back = *coming;
    Coming.erase(coming);

    // The place kept once is this player's under its new id.
    for (MCKept& kept : KeptHere())
    {
        if (kept.Id == back.Id)
        {
            kept.Id = playerId;
        }
    }

    // Port-only (Redux HD): its seat, kept under its old id, goes from every game's room, its team slot kept by name
    // (MCRoomModel::PlayerBack). Left, the room held it twice, and every file check after waited on the old id. A
    // rematch's guest had no seat in the room hosted again, whose session numbers its players afresh.
    if (!back.Rematch && back.Id != playerId && GlobalLog() != nullptr && GlobalLog()->Room.Made())
    {
        GlobalLog()->Room.PlayerBack(back.Id, playerId);
    }

    // The session screen shows it the room as it shows any player who joins (MCRoomModel::WatchRoom).
    if (game->IsHost && Coming.empty())
    {
        CloseRoomAgain();
    }

    PlacesChanged();
}

auto MCLobbyUpdate::RestartWords() -> std::vector<std::string>
{
    // A start with the lobby's words alone takes no note: they say it (one the menus opened takes the note's). Port fix
    // (Redux HD): that it rejoins, too. Without it a room full or started meanwhile wasn't told from no room, and RESTART
    // was offered in the room again, which keeps its place once.
    if (!RestartsAs.has_value() || !LobbyLaunchArgs.Active)
    {
        return {};
    }

    return {std::string(MCRejoinNote::WasSwitch), std::to_string(*RestartsAs), std::string(MCRejoinNote::RejoinSwitch)};
}

auto MCLobbyUpdate::RejoinFailedText(MCRoomRefusal refusal, std::optional<std::chrono::seconds> keptOut) -> std::string
{
    if (const std::optional<std::string_view> own = MCServiceOwnText(refusal); own.has_value())
    {
        return std::string(*own);
    }

    switch (refusal)
    {
        case MCRoomRefusal::Full:
            return std::string(RoomFullText);
        case MCRoomRefusal::Started:
            return std::string(RoomStartedText);
        case MCRoomRefusal::Lacks:
        {
            // Port-only (Redux HD): a LAN host's door keeping this removed computer out says how long, as JOIN does
            // (MCGamesList's DoorText).
            const std::string reason = MultiPlayer()->SessionManager->RefusalReason();
            const std::optional<std::chrono::seconds> left = MCRemove::DoorLeft(reason);
            return left.has_value() ? MCRemove::KeptOutLine(TheRoom, *left)
                                    : MCCoopPackages::LackingNamed(reason).value_or(MCRefusedText(reason));
        }
        case MCRoomRefusal::Removed:
            return MCRemove::KeptOutLine(TheRoom, keptOut.value_or(MCRemove::KeptOutFor));
        default:
            break;
    }

    return std::string(RoomGoneText);
}

auto MCLobbyUpdate::JoinFailed() -> void
{
    // Port: a host that refused this game at the door said why. Port-only (Redux HD): a removed game's seconds left
    // too, kept through the internet game's end (MCSessionManager::LastKeptOut).
    const MCSessionManager& manager = *MultiPlayer()->SessionManager;
    const MCRoomRefusal refusal = manager.LastRoomRefusal;
    std::string text;

    if (refusal == MCRoomRefusal::Lacks)
    {
        text = RejoinFailedText(refusal);
    }
    else if (LobbyLaunchArgs.Rejoin)
    {
        text =
            LobbyLaunchArgs.IsHost ? std::string(RoomNotReopenedText) : RejoinFailedText(refusal, manager.LastKeptOut);
    }
    else
    {
        // Port-only (Redux HD; the workspace's SPEC-coop.md, "Hosting"): a full room says so (a launcher offers Join to a
        // co-op room with its three in); any other failure is the original's one line.
        text = refusal == MCRoomRefusal::Full ? std::string(LobbyRoomFullText)
                                              : LoadGameString(JoinFailedString, StringBuffer);
    }

    // Port (Redux HD): a room the menus opened that the game couldn't come back to: the INTERNET screen, saying why.
    if (LobbyLaunchArgs.FromMenus)
    {
        BackToMenus();
        // Port-only (SPEC-menus.md's stage 2): through the flow, landing on INTERNET with MULTIPLAYER ACCESS and the
        // main menu under it.
        MCScreenFlow::Land(MCMenuScreens::GamesStack(true, false));
        MCScreenFlow::Change("internet",
                             [text]
                             {
                                 ShowInternetScreen();
                                 ShowMenuMessage(text);
                             });
        return;
    }

    ShowJoinFailed(text);
}

auto MCLobbyUpdate::JoinAfterUpdate(std::optional<MCJoinAfter> game) -> void
{
    JoinAfter = std::move(game);
}

auto MCLobbyUpdate::BackToMenus() -> void
{
    SDL_Log("Lobby updates: the room was the menus': the game is the menus' again");
    LaunchedFromLobby = false;
    // Port-only (Redux HD): nor is it a lobby's game after its match (the results' timeout, the game's end).
    IsMPlayerGame = false;
    LobbyLaunchArgs.Active = false;
    LobbyLaunchArgs.FromMenus = false;
    LobbyLaunchArgs.Place.reset();
    // Port fix (Redux HD): and the next room it joins is another (TryLobbyJoin looks for the one named).
    LobbyLaunchArgs.SessionName.clear();
}

auto MCLobbyUpdate::KeepsPlaceOf(std::string_view name) -> bool
{
    return std::ranges::any_of(Coming,
                               [name](const MCComing& coming) { return coming.Rematch && coming.Name == name; });
}

auto MCLobbyUpdate::KeepPlacesFor(std::span<const MCPlace> guests) -> void
{
    const Clock::time_point until = Now() + RejoinWait;
    // Port fix (Redux HD): a new room, which has kept no one's place: one kept in the match's came along by its player's
    // name (PlayerJoined), and the player's next update had none.
    KeptOnce.clear();

    for (const MCPlace& guest : guests)
    {
        SDL_Log("Lobby updates: the room keeps %s's place for the rematch", guest.Name.c_str());
        Coming.push_back({.Id = guest.Id, .Name = guest.Name, .Until = until, .Rematch = true});
    }

    PlacesChanged();
}

auto MCLobbyUpdate::BackInRoom() -> void
{
    NoteOwnPlaceKept();
}

auto MCLobbyUpdate::ForgetPlaces() -> void
{
    Coming.clear();
    KeptOnce.clear();
    RoomLeft.reset();
}

auto MCLobbyUpdate::KeepsPlaces() -> bool
{
    return !Coming.empty() || !KeptOnce.empty() || RoomLeft.has_value();
}

auto MCLobbyUpdate::WaitForRoom(const MCRoomAgain& room) -> void
{
    MCSessionManager& manager = *MultiPlayer()->SessionManager;
    SDL_Log("Lobby updates: joining the host's room at %s again", room.Address.c_str());
    // A new room, which has kept no one's place.
    ForgetPlaces();
    manager.ConnectTcp(room.Address);
    ShowWaitingDialog(room.Text);
    const Clock::time_point now = Now();
    HostWait = MCHostWait{.Until = now + RejoinWait,
                          .NextTry = now,
                          .HandoffUntil = now + RematchHandoff,
                          .PlayerName = room.PlayerName,
                          .Code = room.Internet ? std::optional(room.Address) : std::nullopt,
                          .RelayOnly = room.Internet && room.RelayOnly,
                          .Address = room.Address};
}
