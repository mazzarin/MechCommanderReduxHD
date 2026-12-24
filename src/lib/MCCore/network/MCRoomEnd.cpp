#include "stdafx.h"
#include "gui/MCScreenFlow.h"
#include "logistics/MCCoopSession.h"
#include "logistics/MCMenuScreens.h"
#include "network/MCRoomEnd.h"
#include "ui/MCRmlFlow.h"
#include "gui/MCGuiSystem.h"
#include "linkup/MCFidpPlayer.h"
#include "linkup/MCFidpSession.h"
#include "linkup/MCSessionManager.h"
#include "logistics/MCChatView.h"
#include "logistics/MCGamesScreen.h"
#include "logistics/MCInternetMenu.h"
#include "logistics/MCLogChat.h"
#include "logistics/MCMainMenuScreen.h"
#include "logistics/MCMainMenuModel.h"
#include "logistics/MCMenuDialog.h"
#include "logistics/MCRoomModel.h"
#include "main/MCGameContext.h"
#include "main/MCGameSession.h"
#include "main/MCLogistics.h"
#include "mission/MCCoopIds.h"
#include "mission/MCMission.h"
#include "network/MCInternetGame.h"
#include "network/MCLobbyUpdate.h"
#include "network/MCMcoRooms.h"
#include "network/MCMcoSeats.h"
#include "network/MCMultiPlayer.h"
#include "network/MCMultiPlayerMessages.h"
#include "network/MCRejoinNote.h"
#include "network/MCRematch.h"
#include "network/MCRemove.h"
#include "platform/MCDirectPlay.h"
#include "platform/MCDisplay.h"
#include "platform/MCInput.h"
#include "sprite/MCHdArt.h"

namespace
{
    using Clock = std::chrono::steady_clock;

    /// <summary>What a guest says of its host <paramref name="name"/>, who closed the room as it left.</summary>
    constexpr std::string_view ClosedFormat = "{} CLOSED THE GAME.";
    /// <summary>What a guest says of its host <paramref name="name"/>, whose game it lost (or lost its own connection).</summary>
    constexpr std::string_view LostFormat = "LOST THE CONNECTION TO {}'S GAME.";
    /// <summary>The host's name when the game doesn't know it.</summary>
    constexpr std::string_view SomeHost = "THE HOST";
    /// <summary>
    /// Port-only (SPEC-menus.md's stage 3): the same over the remade games list, in sentence case with the host's name as
    /// typed ("Bob closed the game.").
    /// </summary>
    constexpr std::string_view ClosedSentence = "{} closed the game.";
    constexpr std::string_view LostSentence = "Lost the connection to {}'s game.";
    constexpr std::string_view SomeHostSentence = "the host";
    /// <summary>Port-only (Redux HD): what a guest reads while its link to its host is gone and its game still tries.</summary>
    constexpr std::string_view ReconnectingFormat = "Reconnecting to {}'s game...";
    /// <summary>Port-only (Redux HD; SPEC-mco-hosting.md): the room handed to an MCO player, as its host and guests say it.</summary>
    constexpr std::string_view NowHostSentence = "{} is now the host.";
    constexpr std::string_view HandedOnSentence = "{} handed the room to {}.";
    /// <summary>
    /// What a guest says while it joins its host <paramref name="name"/>'s room again for a rematch, over the games list
    /// (remade: SPEC-menus.md's stage 3, a sentence with the name as typed).
    /// </summary>
    constexpr std::string_view RejoiningFormat = "Rejoining {}'s game for a rematch...";
    /// <summary>What a host says over the games list while its internet game's place on the service comes back, and if it can't.</summary>
    constexpr std::string_view ReopeningText = "Opening your room again...";
    constexpr std::string_view NotReopenedText = "Couldn't open your room again.";
    /// <summary>
    /// Port-only (Redux HD; SPEC-rematch.md): what a rematcher whose host's room couldn't be reached says over its games,
    /// and what the results say once the rematch has started without this game.
    /// </summary>
    constexpr std::string_view CouldntReachFormat = "Couldn't reach {}'s room.";
    constexpr std::string_view RematchStartedText = "The rematch has started.";
    // Port-only (SPEC-rematch.md): the room's notes on a match's player not in it yet, and START's question about them.
    constexpr std::string_view OnResultsNote = "On results";
    constexpr std::string_view RejoiningNote = "Rejoining";
    constexpr std::string_view StillOnResultsFormat = "{} is still on the results. Start without {}?";
    constexpr std::string_view StillOnResultsThemFormat = "{} are still on the results. Start without them?";
    /// <summary>
    /// The room's line as a match's player not in it yet arrives, its name as typed, as 1998's own "%s has entered the
    /// mission." has it (the chat writes a line all in capitals as a sentence, which made MAC Mac).
    /// </summary>
    constexpr std::string_view IsBackFormat = "{} is back.";
    /// <summary>
    /// Port-only (SPEC-rematch.md): how often a game on its results tries the room's next session: a LAN game's every
    /// half second; an internet game's every second, past InternetFollowSlowAfter every 2 s, past MCLobbyUpdate's
    /// RejoinWait every 4 s, as the games service lets an address try 30 codes a minute.
    /// </summary>
    constexpr std::chrono::milliseconds FollowTryEvery{500};
    constexpr std::chrono::milliseconds InternetFollowEvery{1000};
    constexpr std::chrono::milliseconds InternetFollowSlowly{2000};
    constexpr std::chrono::milliseconds InternetFollowSlowest{4000};
    constexpr std::chrono::seconds InternetFollowSlowAfter{5};
    /// <summary>The codes the games service lets an address try in a minute.</summary>
    constexpr int32_t ServiceCodesAMinute = 30;
    /// <summary>
    /// Port-only (SPEC-rematch.md): a follower that hasn't chosen REMATCH stops trying the room's next session after this
    /// long (a rematcher after MCLobbyUpdate::RejoinWait from its REMATCH): its REMATCH goes, its results saying so.
    /// </summary>
    constexpr std::chrono::minutes FollowWait{1};
    static_assert(InternetFollowSlowAfter / InternetFollowEvery +
                          (MCLobbyUpdate::RejoinWait - InternetFollowSlowAfter) / InternetFollowSlowly +
                          (FollowWait - MCLobbyUpdate::RejoinWait) / InternetFollowSlowest <=
                      ServiceCodesAMinute,
                  "a follower's tries stay within the games service's codes a minute");
    /// <summary>
    /// Port-only (SPEC-rematch.md): the host's DONE in its room's next session, nobody else in it yet, waits this long at
    /// most for a follower to hand the room to. Port-only (Redux HD): and any DONE, from its press, while the session goes
    /// from its host who's gone to the next (<see cref="ChangingHands"/>).
    /// </summary>
    constexpr std::chrono::seconds HandOnWait{5};

    /// <summary>A host's REMATCH: its wait for its guests to leave on its word, then the room hosted again.</summary>
    struct MCEnding
    {
        /// <summary>The guests told, by id: the wait ends when none is left in the session.</summary>
        std::vector<uint32_t> Told;
        Clock::time_point Until;
        /// <summary>Port-only (SPEC-rematch.md): the room's next session is hosted under the results once they have left.</summary>
        bool UnderResults = false;
    };

    /// <summary>
    /// Port-only (Redux HD; SPEC-rematch.md): the room's next session under the results: hosted by the room's host,
    /// followed by each guest whose build and its host's have MCMatchFeature::RematchAll.
    /// </summary>
    struct MCNext
    {
        /// <summary>This game hosts it.</summary>
        bool Hosting = false;
        /// <summary>This game is in it (hosted, or joined).</summary>
        bool In = false;
        /// <summary>A host's internet game coming back to its place on the service before the session is made.</summary>
        bool Reopening = false;
        /// <summary>The games screen the room came from.</summary>
        MCRoomEnd::MCGames From = MCRoomEnd::MCGames::None;
        /// <summary>A follower's way in: the host's address or the game's code, and the name it joins with.</summary>
        MCLobbyUpdate::MCRoomAgain Room;
        /// <summary>The host's name as typed, for what a rematcher says if the room can't be reached.</summary>
        std::string HostName;
        /// <summary>A follower's tries: since when, and the next.</summary>
        Clock::time_point Since;
        Clock::time_point NextTry;
        /// <summary>A follower has set its connection to the host's address (an internet game's code).</summary>
        bool Connected = false;
        /// <summary>A rematcher not in by then goes to its games, saying so.</summary>
        std::optional<Clock::time_point> GiveUpAt;
        /// <summary>
        /// A follower tells its choice again once its host has numbered it (MCSessionManager::HasPlayerNumber): before, the
        /// host may not know it yet, and drops what it says.
        /// </summary>
        bool TellWhenNumbered = false;
        /// <summary>The host's DONE waits until then for a follower to hand the room to (HandOnWait from its hosting).</summary>
        std::optional<Clock::time_point> HandOnBy;
    };

    /// <summary>A match's room ended under it: the games screen to go back to after the scenario, and why.</summary>
    struct MCBackToGames
    {
        MCRoomEnd::MCGames Games = MCRoomEnd::MCGames::None;
        std::string Line;
    };

    /// <summary>Port-only (Redux HD): where a match's room goes on after its mission.</summary>
    enum class MCRoomWay : uint8_t
    {
        /// <summary>The games screen, saying why (<see cref="MCBackToGames"/>): the room ended, or couldn't be reached.</summary>
        Games,
        /// <summary>A launcher's co-op NEXT MISSION: the room again in the same session.</summary>
        SameSession,
        /// <summary>REMATCH for every player (SPEC-rematch.md): the room opens on the next session this game is in.</summary>
        NextSession,
        /// <summary>The host's REMATCH, its guests gone: the room is hosted again.</summary>
        HostAgain,
        /// <summary>A guest's host's rematch: it joins the room hosted again.</summary>
        JoinAgain
    };

    /// <summary>The room a match is played from (MCRoomEnd::MatchStarts), which its end goes back to.</summary>
    struct MCMatchRoom : MCRejoinNote::MCRoom
    {
        MCRoomEnd::MCGames From = MCRoomEnd::MCGames::None;
        /// <summary>The host's picks as the match started.</summary>
        MCRoomPicks Picks;
        /// <summary>The guests whose places the rematch's room keeps.</summary>
        std::vector<MCLobbyUpdate::MCPlace> Guests;
    };

    /// <summary>A guest's way back to its host's room hosted again for a rematch: its games screen, and the room.</summary>
    struct MCRejoin
    {
        MCRoomEnd::MCGames From = MCRoomEnd::MCGames::None;
        MCLobbyUpdate::MCRoomAgain Room;
    };

    std::optional<MCEnding> Ending;
    /// <summary>Port-only (SPEC-rematch.md): the room's next session under the results.</summary>
    std::optional<MCNext> Next;
    /// <summary>Port-only (SPEC-rematch.md): a guest told the next session is hosted, leaving the battle's once at its results.</summary>
    bool FollowHeard = false;
    /// <summary>Port-only (SPEC-rematch.md): a guest's REMATCH before its host's word: given up if it doesn't come by then.</summary>
    std::optional<Clock::time_point> RematchWanted;
    /// <summary>Port-only (SPEC-rematch.md): what the results say instead of REMATCH (started, couldn't be hosted).</summary>
    std::string NextLine;
    /// <summary>
    /// Port-only (SPEC-rematch.md): when this game's room opened on the next session: a rematcher not in it is shown
    /// *Rejoining* for MCLobbyUpdate::RejoinWait from then, as long as the host keeps its place.
    /// </summary>
    std::optional<Clock::time_point> NextRoomOpened;
    /// <summary>Port-only (SPEC-rematch.md): the match's players the room showed away last frame, by name.</summary>
    std::vector<std::string> AwayBefore;
    /// <summary>
    /// Port-only (SPEC-rematch.md): the host's room opening on the next session (MCRoomEnd::OpensInPlace), set while it
    /// opens.
    /// </summary>
    bool OpeningInPlace = false;
    /// <summary>
    /// Port-only (SPEC-rematch.md): when DONE was pressed, while it waits: the host's for its step to the room's next
    /// session, so that it hands the room on, or any player's while the session changes hosts (HandingOnWaits); the results
    /// close once it's over (MCRoomEnd::Frame).
    /// </summary>
    std::optional<Clock::time_point> DoneWanted;
    /// <summary>The host said it closed the room (its name), the guest's leave coming.</summary>
    std::optional<std::string> ClosedBy;
    /// <summary>
    /// Port-only (Redux HD): the host whose game left as this one's co-op mission loaded, or before this one had its number
    /// in the session (MCRoomEnd::HostLeft): named as the session's end is said, the session being another's by then.
    /// </summary>
    std::optional<std::string> GoneHost;
    /// <summary>Port-only (Redux HD): the host said it removed this game's player (its name), the guest's leave coming.</summary>
    std::optional<std::string> RemovedBy;

    /// <summary>Port-only (Redux HD): the host who handed its room to an MCO player, and that player.</summary>
    struct MCHandedToMco
    {
        std::string From;
        std::string To;
    };

    /// <summary>Port-only (Redux HD): the host said it handed its room to an MCO player (MCHow::ToMco), the guest's leave coming.</summary>
    std::optional<MCHandedToMco> HandedToMco;
    std::optional<MCMatchRoom> MatchRoom;
    /// <summary>
    /// Port-only (Redux HD): where the room goes on once the match's mission has ended, one place, the first asked for
    /// (<see cref="Ask"/>); none: DONE's, its games (<see cref="MCRoomEnd::AfterMatch"/>).
    /// </summary>
    std::optional<MCRoomWay> Way;
    /// <summary>With <see cref="MCRoomWay::Games"/>: which, and why.</summary>
    MCBackToGames ToGames;
    /// <summary>The host's internet game coming back to its place on the service, the room then opened.</summary>
    std::optional<MCMatchRoom> Reopening;
    /// <summary>
    /// The match's picks, whose slots its players take again as they return to its rematch's room, each once (until the next
    /// match): the host's, and a guest's, which shows the room by them and may be left it.
    /// </summary>
    std::optional<MCRoomPicks> Returning;
    /// <summary>A guest's host said it hosts its room again: the guest leaves (its results closed) and joins it.</summary>
    std::optional<MCRejoin> Rejoin;
    bool RejoinHeard = false;

    /// <summary>
    /// Port-only (Redux HD; the workspace's SPEC-coop.md, "After the mission"): a co-op host's NEXT MISSION in its
    /// session: the guests it told whose rooms haven't opened again in the session, and how long it waits for them.
    /// </summary>
    struct MCGoingOn
    {
        std::vector<uint32_t> Told;
        Clock::time_point Until;
        /// <summary>When it next says it again to the guests still on their results (GoesOnAgain).</summary>
        Clock::time_point Again;
    };

    /// <summary>
    /// Port-only (the same): how often a co-op host says NEXT MISSION again to a guest whose room hasn't opened
    /// again: the word is plain, and a guest that missed it would stay on its results.
    /// </summary>
    constexpr std::chrono::seconds GoesOnAgain{1};

    std::optional<MCGoingOn> GoingOn;
    /// <summary>
    /// Port-only (the same): the guests the host's room opened again without (MCRoomEnd::ReturnWait up), by id, until each
    /// one's room opens (MCRoomEnd::RoomOpenedBy).
    /// </summary>
    std::vector<uint32_t> LateBack;
    /// <summary>Port-only (the same): a co-op guest told its launcher's host goes on: its results close into its room.</summary>
    bool GoOnHeard = false;
    /// <summary>
    /// Port-only (the same): a co-op guest chose DONE, or a launcher's co-op game: it goes its own way, whatever its host
    /// says after.
    /// </summary>
    bool DoneChosen = false;
    /// <summary>Port-only (Redux HD): the match last started is a co-op mission (MCRoomEnd::PlayedCoop).</summary>
    bool CoopMatch = false;
    /// <summary>Port-only (Redux HD): the room of the match last started stays open after it (MCRoomEnd::KeepsRoom).</summary>
    bool RoomKept = false;
    std::function<Clock::time_point()> TestClock;

    /// <summary>
    /// Port-only (Redux HD): the one list of what a room leaves behind here. Not a room on its way back: the host's
    /// (Reopening), which its games show over; a guest's is taken before they do (JoinAgain).
    /// </summary>
    auto OfTheRoom()
    {
        return std::tie(Ending, Next, FollowHeard, RematchWanted, NextLine, NextRoomOpened, AwayBefore, DoneWanted,
                        ClosedBy, GoneHost, RemovedBy, HandedToMco, MatchRoom, Way, Returning, Rejoin, RejoinHeard,
                        GoingOn, LateBack, GoOnHeard, DoneChosen, CoopMatch, RoomKept);
    }

    /// <summary>Whether <paramref name="field"/>, one of those, holds anything.</summary>
    template <class Field> bool Holds(const Field& field)
    {
        if constexpr (requires { field.empty(); })
        {
            return !field.empty();
        }
        else
        {
            return static_cast<bool>(field);
        }
    }

    Clock::time_point Now()
    {
        return TestClock ? TestClock() : Clock::now();
    }

    /// <summary><paramref name="text"/> in capitals, as the menus write names.</summary>
    std::string Upper(std::string_view text)
    {
        std::string upper(text);
        std::ranges::transform(upper, upper.begin(),
                               [](char c) { return static_cast<char>(std::toupper(static_cast<unsigned char>(c))); });
        return upper;
    }

    /// <summary>
    /// What a guest says of its room's end: closed by its host <paramref name="closedBy"/>, as it said, else its
    /// connection to <paramref name="host"/>'s game lost.
    /// </summary>
    std::string LineOf(const std::optional<std::string>& closedBy, std::string_view host)
    {
        return closedBy.has_value() ? std::format(ClosedFormat, *closedBy) : std::format(LostFormat, host);
    }

    /// <summary>
    /// <see cref="LineOf"/> over the remade games list: <paramref name="host"/> as typed, in a sentence. A name the host
    /// said (<paramref name="closedBy"/>) is its own.
    /// </summary>
    std::string SentenceOf(const std::optional<std::string>& closedBy, std::string_view host)
    {
        return closedBy.has_value() ? std::format(ClosedSentence, *closedBy) : std::format(LostSentence, host);
    }

    /// <summary>
    /// The host's name in the menus' capitals, as the session has it: its host's player (as the transport marks it), or
    /// the game's host or server; none when the session holds none of them.
    /// </summary>
    std::optional<std::string> FoundHostName(const MCMultiPlayer& game, bool capitals)
    {
        const auto named = [capitals](std::string_view name) { return capitals ? Upper(name) : std::string(name); };
        MCSessionManager& manager = *game.SessionManager;
        const uint32_t hub = manager.HubPlayer();

        for (const uint32_t id : {hub != manager.MyPlayerID ? hub : 0, game.HostID, game.ServerID, manager.ServerID})
        {
            if (const std::shared_ptr<MCFidpPlayer> host = id != 0 ? manager.GetPlayer(id) : nullptr; host != nullptr)
            {
                return named(host->Name);
            }
        }

        return std::nullopt;
    }

    /// <summary>The host's name (<see cref="FoundHostName"/>), or a host's without one.</summary>
    std::string HostName(const MCMultiPlayer& game, bool capitals = true)
    {
        return FoundHostName(game, capitals).value_or(std::string(capitals ? SomeHost : SomeHostSentence));
    }

    /// <summary>Whether player <paramref name="id"/>'s build takes the host's word that the room ends.</summary>
    bool HearsRoomEnds(const MCMultiPlayer& game, uint32_t id)
    {
        const auto said = game.PlayerRules.find(id);
        return said != game.PlayerRules.end() && (said->second & MCMatchRule::Rematch) != 0;
    }

    /// <summary>Whether the match's results are up (the battle over).</summary>
    bool AtResults()
    {
        const std::shared_ptr<MCMission> mission = Mission();
        return mission != nullptr && mission->AtResults();
    }

    /// <summary>
    /// Port-only (Redux HD): the room goes on <paramref name="way"/> after the mission, unless it goes another already, or
    /// the player's DONE is closing the results (said in the log): whether it does. A room gone or out of reach goes to
    /// its games (<see cref="MCRoomWay::Games"/>) whatever was asked for before: there is nowhere else left to go.
    /// </summary>
    bool Choose(MCRoomWay way)
    {
        if (way != MCRoomWay::Games && (Way.has_value() || (Mission() != nullptr && Mission()->LeavingResults())))
        {
            SDL_Log("Room end: way %d asked for after another; the first stands", static_cast<int>(way));
            return false;
        }

        Way = way;
        return true;
    }

    /// <summary>
    /// Port-only (Redux HD): the mission's end asked to go on to the room's <paramref name="way"/>: from its results, in
    /// their own change of screen (MCMission::AskToGoOn); with them gone already and the menus up, at once. Between the
    /// two the mission is on its way, and comes to it (MCRoomEnd::AfterMatch).
    /// </summary>
    void Ask(MCRoomWay way)
    {
        if (!Choose(way))
        {
            return;
        }

        if (AtResults())
        {
            Mission()->AskToGoOn();
        }
        else if (GlobalLog() != nullptr)
        {
            MCRoomEnd::AfterMatch();
        }
    }

    /// <summary>Tells player <paramref name="to"/> (0: every player) the room ends, <paramref name="how"/>.</summary>
    void SendRoomEnds(MCMultiPlayer& game, MCRoomEnd::MCHow how, uint32_t to = 0)
    {
        MCMPLongMessage message{};
        message.Header = PlainHeader(MCMPMessageType::RoomEnds);
        message.Value = std::to_underlying(how);
        game.SessionManager->SendPlainMessage(to, LinkupBytes(message));
    }

    /// <summary>
    /// Port-only (Redux HD): who removed this game's player, if its host did: as its host said, or as an internet game's
    /// service said (its copy kept out of the game), the host <paramref name="host"/> then.
    /// </summary>
    std::optional<std::string> RemovedByHost(const MCMultiPlayer& game, std::string_view host)
    {
        if (RemovedBy.has_value())
        {
            return RemovedBy;
        }

        // A joined guest's internet game plays on over its links when the service ends its socket: what the service
        // said is the socket's.
        const MCSessionManager& manager = *game.SessionManager;
        return manager.Internet != nullptr && manager.Internet->KeptOut().has_value() ? std::optional(std::string(host))
                                                                                      : std::nullopt;
    }

    /// <summary>
    /// Takes down the message up from the room (a player gone, a wait), unanswered: the room it was about has gone (its
    /// answer could end the multiplayer game the games screens need).
    /// </summary>
    void DropMessage(MCLogistics& logistics)
    {
        MCMenuDialog& dialog = *logistics.Message;

        if (dialog.IsShowing() != 0)
        {
            dialog.Callback = nullptr;
            dialog.Deactivate(0);
        }
    }

    /// <summary>The room's own, as its EXIT clears them: its timers and the players' lights.</summary>
    void ClearRoom(MCLogistics& logistics)
    {
        // Original behaviour (OB-167), as LeaveToGames: the same timer is removed twice.
        logistics.Room.StopBoxTimers();
        logistics.Room.StopTick();
        logistics.ResetPlayerLights();
    }

    /// <summary>Leaves the room this game is in, its screens' own cleared, as its EXIT does.</summary>
    void LeaveRoomNow(MCMultiPlayer& game)
    {
        MCLogistics& logistics = *GlobalLog();
        game.InLogistics = false;
        logistics.DestroyMultiplayer();
        ClearRoom(logistics);
        game.LeaveSession();
    }

    /// <summary>The guests in <paramref name="game"/>'s session whose builds take the host's word.</summary>
    std::vector<MCLobbyUpdate::MCPlace> TakingGuests(MCMultiPlayer& game)
    {
        std::vector<MCLobbyUpdate::MCPlace> guests;

        for (const std::shared_ptr<MCFidpPlayer>& player : game.SessionManager->OtherPlayers())
        {
            if (HearsRoomEnds(game, player->Id))
            {
                guests.push_back({.Id = player->Id, .Name = player->Name});
            }
        }

        return guests;
    }

    /// <summary>The room this game is in as it stands, as a match is started from it or a rematch rejoins it.</summary>
    std::optional<MCMatchRoom> RoomNow()
    {
        const MCRoomEnd::MCGames from = MCRoomEnd::GamesOf();
        std::optional<MCRejoinNote::MCRoom> now = MCLobbyUpdate::RoomNow();

        if (from == MCRoomEnd::MCGames::None || !now.has_value())
        {
            return std::nullopt;
        }

        MCMatchRoom room{std::move(*now), from};

        // Port-only (SPEC-rematch.md): every game's, so whoever hosts the room's next session takes them again.
        if (GlobalLog() != nullptr && GlobalLog()->Room.Made())
        {
            room.Picks = GlobalLog()->Room.Picks();
        }

        return room;
    }

    /// <summary>The host's rematch's room can't be opened again: the games, saying so.</summary>
    void NotReopened(MCRoomEnd::MCGames from)
    {
        SDL_Log("Room end: the room couldn't be hosted again for the rematch");
        // Port-only (SPEC-memory.md's "Between missions"): no rematch, so nothing plays the match's held art next.
        MCHdArt::LetGoHold();

        if (const std::shared_ptr<MCMultiPlayer> game = MultiPlayer(); game != nullptr)
        {
            game->SessionManager->EndInternet();
        }

        // Port-only (Redux HD): the MCO room kept for the rematch goes too, with or without an internet game ended.
        MCMcoSeats::Ended();
        MCRoomEnd::ShowGames(from, NotReopenedText);
    }

    /// <summary>
    /// The host's rematch's session made (on its port, or over its internet game back in its place): the room opens,
    /// takes the match's picks, and keeps its guests' places.
    /// </summary>
    void OpenAgain(const MCMatchRoom& room)
    {
        MCMultiPlayer& game = *MultiPlayer();

        if (game.CreateSession(room.Name, room.PlayerName, room.MaxPlayers) != 0)
        {
            NotReopened(room.From);
            return;
        }

        SDL_Log("Room end: \"%s\" hosted again for the rematch; keeping %zu guests' places", room.Name.c_str(),
                room.Guests.size());
        DropMessage(*GlobalLog());
        // Port-only (SPEC-menus.md's stage 2): through the flow, the room landing on the games and the main menu.
        // Set up at once (the picks and the guests' places after it), shown through the flow.
        MCScreenFlow::Land(MCMenuScreens::RoomStack());
        MCMenuScreens::OpenRoom("room again");
        // Port-only (Redux HD): the match's map gave its starting values to the host's options already: loaded again
        // with the picks, it leaves them as the host changed them (MCMultiPlayer::TakeMapOptions).
        Returning = room.Picks;
        game.MapOptionsFrom = Returning->Mission;
        GlobalLog()->Room.TakePicks(*Returning);
        // Port-only (Redux HD; the workspace's SPEC-coop.md, "After the mission"): a co-op campaign's room goes on to its
        // mission (the next after a win), every player seated by their key again.
        MCCoopSession::RoomReopened();
        MCLobbyUpdate::KeepPlacesFor(room.Guests);
    }

    /// <summary>
    /// The host's rematch, its results closed: the match's session left (an internet game's socket closing as a drop,
    /// its place kept) and the same room hosted again.
    /// </summary>
    void HostAgain()
    {
        const std::shared_ptr<MCMultiPlayer> game = MultiPlayer();

        if (game == nullptr || !MatchRoom.has_value())
        {
            return;
        }

        const MCMatchRoom room = *MatchRoom;
        MCSessionManager& manager = *game->SessionManager;
        SDL_Log("Room end: hosting \"%s\" again for the rematch", room.Name.c_str());
        LeaveRoomNow(*game);

        if (room.From == MCRoomEnd::MCGames::Internet)
        {
            // As INTERNET CONNECTION hosts: the connection first, then the game back in its place.
            manager.ConnectTcp({});

            if (!room.Place.has_value() || !manager.BeginInternet(true, room.Place->Code, room.Public, room.Place))
            {
                NotReopened(room.From);
                return;
            }

            Reopening = room;
            // Its wait over the games once they show, unless the room has opened meanwhile.
            MCRoomEnd::ShowGames(room.From, {},
                                 []
                                 {
                                     if (Reopening.has_value())
                                     {
                                         ShowWaitingDialog(ReopeningText);
                                     }
                                 });
            return;
        }

        manager.ConnectTcp(room.Address);
        OpenAgain(room);
    }

    /// <summary>Moves the host's internet game back to its place on the service along; the room opens once it's there.</summary>
    void TendReopening()
    {
        const std::shared_ptr<MCMultiPlayer> game = MultiPlayer();
        const MCInternetGame::Stage stage = game != nullptr && game->SessionManager->Internet != nullptr
                                                ? game->SessionManager->Internet->Update()
                                                : MCInternetGame::Stage::Failed;

        if (stage != MCInternetGame::Stage::Ready && stage != MCInternetGame::Stage::Failed)
        {
            return;
        }

        const MCMatchRoom room = std::move(*Reopening);
        Reopening.reset();

        if (stage == MCInternetGame::Stage::Failed)
        {
            NotReopened(room.From);
            return;
        }

        OpenAgain(room);
    }

    /// <summary>
    /// A guest whose host hosts its room again: out of the session (from the room; the results' close has left it),
    /// over its games screen, it joins the room again.
    /// </summary>
    void JoinAgain()
    {
        const std::optional<MCRejoin> rejoin = std::exchange(Rejoin, std::nullopt);
        const std::shared_ptr<MCMultiPlayer> game = MultiPlayer();

        if (!rejoin.has_value() || game == nullptr)
        {
            return;
        }

        if (game->SessionManager->CurrentSession() != nullptr)
        {
            LeaveRoomNow(*game);
        }

        // The wait (its REJOINING line) over the games once they show.
        MCRoomEnd::ShowGames(rejoin->From, {}, [room = rejoin->Room] { MCLobbyUpdate::WaitForRoom(room); });
    }

    /// <summary>Whether player <paramref name="id"/>'s build has <paramref name="feature"/> (MCMatchFeature), as it said.</summary>
    bool PlayerHas(const MCMultiPlayer& game, uint32_t id, uint32_t feature)
    {
        const auto said = game.PlayerFeatures.find(id);
        return said != game.PlayerFeatures.end() && (said->second & feature) != 0;
    }

    /// <summary>Port-only (SPEC-rematch.md): whether player <paramref name="id"/>'s build takes REMATCH for every player.</summary>
    bool TakesRematchAll(const MCMultiPlayer& game, uint32_t id)
    {
        return PlayerHas(game, id, MCMatchFeature::RematchAll);
    }

    /// <summary>
    /// Whether everyone who starts <paramref name="game"/>'s match keeps its room, as the host said just before START: who
    /// starts is that list's, not the session's, a leave that came before it being read first here and after it elsewhere.
    /// None from an older host, whose list leaves the feature out, or one that sends no list.
    /// </summary>
    bool AllKeepRoom(const MCMultiPlayer& game)
    {
        return game.PlayerFeatures.contains(game.SessionManager->MyPlayerID) &&
               std::ranges::all_of(game.PlayerFeatures | std::views::values,
                                   [](uint32_t features) { return (features & MCMatchFeature::KeepsRoom) != 0; });
    }

    /// <summary>Port-only (SPEC-rematch.md): whether this game's host's build takes REMATCH for every player.</summary>
    bool HostTakesRematchAll(const MCMultiPlayer& game)
    {
        return game.HostHas(MCMatchFeature::RematchAll);
    }

    /// <summary>
    /// Port-only (Redux HD): whether the session of a match from the menus' LAN or INTERNET rooms is on its way from a host
    /// who's gone to the next: this game between the two, or the new host with a guest's game not back to it yet. A leave
    /// then is heard by nobody, the next in line's leaves nobody to host, and the new host's takes the match's end from a
    /// guest who hasn't read it. A match of two has nobody else to wait for: the host gone is still listed, so it takes three.
    /// </summary>
    bool ChangingHands()
    {
        const std::shared_ptr<MCMultiPlayer> game = MultiPlayer();

        if (CoopMatch || !MatchRoom.has_value() || MatchRoom->From == MCRoomEnd::MCGames::Mco || game == nullptr ||
            game->SessionManager == nullptr || game->SessionManager->DirectPlay == nullptr)
        {
            return false;
        }

        constexpr size_t HostGoneAndThisGame = 2;
        const MCSessionManager& manager = *game->SessionManager;
        // (Asked as the host's link is only silent, the service may name this game as it leaves.)
        const bool betweenHosts =
            manager.DirectPlay->RollingOver() ||
            (manager.Internet != nullptr && manager.Internet->TakeoverAnswer() == MCHostAnswer::Awaited);
        return manager.AnyComingBack() ||
               (betweenHosts && game->SessionManager->GetPlayers(nullptr).size() > HostGoneAndThisGame);
    }

    /// <summary>
    /// Port-only (SPEC-rematch.md): whether DONE waits: while the session changes hosts, for HandOnWait at most from its
    /// press (<see cref="ChangingHands"/>); the host's, so that it hands the room on, while its step to the room's next
    /// session is under way (its guests leaving the battle's, its internet game back to its place), then in it, nobody
    /// else in yet, for HandOnWait at most while a follower may still come (one whose build chooses, not DONE).
    /// </summary>
    bool HandingOnWaits()
    {
        if (Now() < DoneWanted.value_or(Now()) + HandOnWait && ChangingHands())
        {
            return true;
        }

        if (Ending.has_value() && Ending->UnderResults)
        {
            return true;
        }

        if (!Next.has_value() || !Next->Hosting)
        {
            return false;
        }

        if (!Next->In)
        {
            return true;
        }

        const std::shared_ptr<MCMultiPlayer> game = MultiPlayer();
        const bool alone =
            game == nullptr || game->SessionManager == nullptr || game->SessionManager->GetPlayers(nullptr).size() <= 1;
        const bool oneMayCome =
            std::ranges::any_of(MCRematch::Players(), [](const MCRematch::MCPlayer& player)
                                { return !player.Me && player.Chooses && player.Choice != MCRematch::MCChoice::Done; });
        return alone && oneMayCome && Next->HandOnBy.has_value() && Now() < *Next->HandOnBy;
    }

    /// <summary>
    /// Port-only (SPEC-rematch.md): no room's next session, nor anything waiting on one, as a match starts (a way back to
    /// the games forgets the whole room: MCRoomEnd::ForgetRoom).
    /// </summary>
    void ForgetNext()
    {
        Next.reset();
        FollowHeard = false;
        RematchWanted.reset();

        if (Way == MCRoomWay::NextSession)
        {
            Way.reset();
        }

        NextLine.clear();
        NextRoomOpened.reset();
        AwayBefore.clear();
        DoneWanted.reset();

        if (Ending.has_value() && Ending->UnderResults)
        {
            Ending.reset();
        }
    }

    /// <summary>
    /// Port-only (SPEC-rematch.md): the results close into the room's next session's room (AfterMatch opens it); with the
    /// results gone already, at once.
    /// </summary>
    void CloseIntoRoom()
    {
        SDL_Log("Room end: the results close into the room's next session");
        Ask(MCRoomWay::NextSession);
    }

    /// <summary>
    /// Port-only (SPEC-rematch.md): the host's room's next session couldn't be hosted: the results say so, DONE their
    /// way on.
    /// </summary>
    void NotHostedNext()
    {
        SDL_Log("Room end: the room's next session couldn't be hosted under the results");
        Next.reset();

        if (const std::shared_ptr<MCMultiPlayer> game = MultiPlayer(); game != nullptr)
        {
            game->SessionManager->EndInternet();
        }

        MCMcoSeats::Ended();
        NextLine = std::string(NotReopenedText);
    }

    /// <summary>
    /// Port-only (SPEC-rematch.md): the host's next session made, on its port or over its internet game back in its
    /// place: this game is in it under its results; its REMATCH pressed meanwhile, the results close into the room.
    /// </summary>
    void MakeNextSession()
    {
        const std::shared_ptr<MCMultiPlayer> game = MultiPlayer();

        if (game == nullptr || !MatchRoom.has_value() || !Next.has_value())
        {
            SDL_Log("Room end: the room's next session can't be hosted: the match's room or game has gone");
            NotHostedNext();
            return;
        }

        const MCMatchRoom& room = *MatchRoom;

        if (game->CreateSession(room.Name, room.PlayerName, room.MaxPlayers) != 0)
        {
            NotHostedNext();
            return;
        }

        game->InMission = GlobalLog() == nullptr;
        Next->In = true;
        Next->Reopening = false;
        Next->HandOnBy = Now() + HandOnWait;
        SDL_Log("Room end: \"%s\"'s next session hosted under the results", room.Name.c_str());

        if (MCRematch::Own() == MCRematch::MCChoice::Rematch)
        {
            CloseIntoRoom();
        }
    }

    /// <summary>
    /// Port-only (SPEC-rematch.md): the host's guests have left the battle's session on its word: it leaves it too (an
    /// internet game's place kept) and hosts the room's next session, its results still up.
    /// </summary>
    void HostNext()
    {
        const std::shared_ptr<MCMultiPlayer> game = MultiPlayer();

        if (game == nullptr || !MatchRoom.has_value())
        {
            return;
        }

        const MCMatchRoom room = *MatchRoom;
        MCSessionManager& manager = *game->SessionManager;
        SDL_Log("Room end: hosting \"%s\"'s next session under the results", room.Name.c_str());

        // The results stay up over it; the room, where the step is begun from it (no results), is left as a rematch's is.
        if (GlobalLog() != nullptr)
        {
            LeaveRoomNow(*game);
        }
        else
        {
            game->LeaveSession();
            game->InMission = true;
        }

        Next = MCNext{.Hosting = true, .From = room.From};

        if (room.From == MCRoomEnd::MCGames::Internet)
        {
            // As INTERNET CONNECTION hosts: the connection first, then the game back in its place.
            manager.ConnectTcp({});

            if (!room.Place.has_value() || !manager.BeginInternet(true, room.Place->Code, room.Public, room.Place))
            {
                NotHostedNext();
                return;
            }

            Next->Reopening = true;
            return;
        }

        manager.ConnectTcp(room.Address);
        MakeNextSession();
    }

    /// <summary>Port-only (SPEC-rematch.md): the host's internet game along to its place; the next session made once there.</summary>
    void TendNextReopening()
    {
        const std::shared_ptr<MCMultiPlayer> game = MultiPlayer();
        const MCInternetGame::Stage stage = game != nullptr && game->SessionManager->Internet != nullptr
                                                ? game->SessionManager->Internet->Update()
                                                : MCInternetGame::Stage::Failed;

        if (stage == MCInternetGame::Stage::Failed)
        {
            NotHostedNext();
        }
        else if (stage == MCInternetGame::Stage::Ready)
        {
            MakeNextSession();
        }
    }

    /// <summary>
    /// Port-only (SPEC-rematch.md): the host begins its room's next session: it tells the room (RoomEnds, Rematch) and,
    /// once its guests have left the battle's (LeaveWait at most), hosts it under its results (HostNext).
    /// </summary>
    void BeginNext()
    {
        const std::shared_ptr<MCMultiPlayer> game = MultiPlayer();

        if (game == nullptr || !game->IsHost || !MatchRoom.has_value() || Next.has_value() || Ending.has_value() ||
            Way == MCRoomWay::HostAgain || !NextLine.empty())
        {
            return;
        }

        // Taken over from a host just gone, and a guest's game hasn't come back to this one yet: told once it has (NextDue).
        if (game->SessionManager->AnyComingBack())
        {
            return;
        }

        MatchRoom->Guests = TakingGuests(*game);

        // An internet game keeps its place on the service through the leave, to come back to with the same code.
        if (MatchRoom->From == MCRoomEnd::MCGames::Internet)
        {
            const std::unique_ptr<MCInternetGame>& internet = game->SessionManager->Internet;
            MatchRoom->Place = internet != nullptr ? internet->Place() : std::nullopt;

            if (!MatchRoom->Place.has_value())
            {
                SDL_Log("Room end: the room's next session can't be hosted: the room's game isn't on the service");
                NextLine = std::string(NotReopenedText);
                return;
            }

            internet->KeepPlace(true);
            // Port-only (Redux HD): its MCO room too, MCO's players waiting in it let into the rematch as into the match.
            MCMcoSeats::KeepForRematch();
        }

        std::vector<uint32_t> told;
        std::ranges::transform(MatchRoom->Guests, std::back_inserter(told), &MCLobbyUpdate::MCPlace::Id);
        SDL_Log("Room end: the room's next session: telling %zu guests, then hosting it under the results",
                told.size());

        if (game->SessionManager->CurrentSession() != nullptr)
        {
            SendRoomEnds(*game, MCRoomEnd::MCHow::Rematch);
        }

        Ending = MCEnding{.Told = std::move(told), .Until = Now() + MCRoomEnd::LeaveWait, .UnderResults = true};
    }

    /// <summary>
    /// Port-only (SPEC-rematch.md): whether the host begins its room's next session now, its results up: someone chose
    /// REMATCH, or every guest's build takes REMATCH for every player (an older guest is pulled to it only on a REMATCH).
    /// </summary>
    bool NextDue(MCMultiPlayer& game)
    {
        if (!game.IsHost || Next.has_value() || Ending.has_value() || !AtResults() ||
            game.SessionManager->CurrentSession() == nullptr || !MCRoomEnd::OffersRematchAll())
        {
            return false;
        }

        if (std::ranges::any_of(MCRematch::Players(), [](const MCRematch::MCPlayer& player)
                                { return player.Choice == MCRematch::MCChoice::Rematch; }))
        {
            return true;
        }

        const std::vector<MCLobbyUpdate::MCPlace> guests = TakingGuests(game);
        return !guests.empty() && std::ranges::all_of(guests, [&game](const MCLobbyUpdate::MCPlace& guest)
                                                      { return TakesRematchAll(game, guest.Id); });
    }

    /// <summary>
    /// Port fix (Redux HD): how much longer a guest's REMATCH waits once its host has left the match's room to another
    /// player's game: as long as that one may wait for the others' to come back to it before it goes on to the next session
    /// (BeginNext). It gave up in those seconds.
    /// </summary>
    Clock::duration NextHostsWait(const MCMultiPlayer& game)
    {
        return game.HostLeft ? Clock::duration(MCSessionManager::InternetReturnWait) : Clock::duration::zero();
    }

    /// <summary>
    /// Port-only (SPEC-rematch.md): a rematcher whose host's room couldn't be reached: its results close onto its games,
    /// saying so (AfterMatch).
    /// </summary>
    void CouldntReach()
    {
        const std::string host = Next.has_value() ? Next->HostName : std::string(SomeHostSentence);
        const MCRoomEnd::MCGames from = Next.has_value()        ? Next->From
                                        : MatchRoom.has_value() ? MatchRoom->From
                                                                : MCRoomEnd::MCGames::None;
        SDL_Log("Room end: the room's next session couldn't be reached; back to the games");
        Next.reset();
        RematchWanted.reset();

        if (const std::shared_ptr<MCMultiPlayer> game = MultiPlayer(); game != nullptr)
        {
            game->SessionManager->EndInternet();
        }

        ToGames = MCBackToGames{.Games = from, .Line = std::format(CouldntReachFormat, host)};
        Ask(MCRoomWay::Games);
    }

    /// <summary>
    /// Port-only (SPEC-rematch.md): a follower that hasn't chosen REMATCH, its host's room's next session not reached in
    /// FollowWait (never hosted, or started): it stops trying, its results saying so instead of REMATCH.
    /// </summary>
    void StopFollowing()
    {
        SDL_Log("Room end: the room's next session couldn't be reached; no REMATCH");
        NextLine = std::format(CouldntReachFormat, Next.has_value() ? Next->HostName : std::string(SomeHostSentence));
        Next.reset();

        if (const std::shared_ptr<MCMultiPlayer> game = MultiPlayer(); game != nullptr)
        {
            game->SessionManager->EndInternet();
        }
    }

    /// <summary>Port-only (SPEC-rematch.md): a follower in its room's next session, its results up.</summary>
    void FollowedIn()
    {
        MCMultiPlayer& game = *MultiPlayer();
        Next->In = true;
        game.InMission = true;
        NumLanPlayers = static_cast<int32_t>(game.SessionManager->GetPlayers(nullptr).size());

        // Port fix (Redux HD): its host's room isn't open there until it says so, by the match's options
        // (HandleAppMatchOptions): RESTART took his REMATCH for it, a moment before.
        if (const std::shared_ptr<MCFidpPlayer> host = game.SessionManager->GetPlayer(game.SessionManager->HubPlayer());
            host != nullptr)
        {
            host->RoomClosed = true;
        }

        SDL_Log("Room end: in the room's next session under the results");
        Next->TellWhenNumbered = true;

        if (MCRematch::Own() == MCRematch::MCChoice::Rematch)
        {
            CloseIntoRoom();
        }
    }

    /// <summary>
    /// Port-only (SPEC-rematch.md): a follower's next try at its room's next session, by the host's address or the
    /// game's code; a rematcher past its wait goes to its games.
    /// </summary>
    void TryFollow()
    {
        MCMultiPlayer& game = *MultiPlayer();
        MCSessionManager& manager = *game.SessionManager;
        MCNext& next = *Next;
        const Clock::time_point now = Now();

        if (now < next.NextTry)
        {
            return;
        }

        if (next.GiveUpAt.has_value() && now >= *next.GiveUpAt)
        {
            CouldntReach();
            return;
        }

        const Clock::duration since = now - next.Since;

        if (!next.GiveUpAt.has_value() && since >= FollowWait)
        {
            StopFollowing();
            return;
        }

        const Clock::duration pace = !next.Room.Internet                 ? Clock::duration(FollowTryEvery)
                                     : since < InternetFollowSlowAfter   ? Clock::duration(InternetFollowEvery)
                                     : since < MCLobbyUpdate::RejoinWait ? Clock::duration(InternetFollowSlowly)
                                                                         : Clock::duration(InternetFollowSlowest);

        // Leaving the battle's session made DirectPlay afresh, with no connection: it's set to the host's address, an
        // internet game's code as the links name it, before the link (as JOIN GAME sets it: setting it again would end
        // the link). Without it, a search never went over the link, which the host closed as unused.
        if (!next.Connected)
        {
            manager.ConnectTcp(next.Room.Address);
            next.Connected = true;
        }

        if (next.Room.Internet)
        {
            if (manager.Internet == nullptr && !manager.BeginInternet(false, next.Room.Address, next.Room.RelayOnly))
            {
                next.NextTry = now + pace;
                return;
            }

            const MCInternetGame::Stage stage = manager.Internet->Update();
            next.Room.RelayOnly = next.Room.RelayOnly || manager.Internet->Public();

            if (stage == MCInternetGame::Stage::Failed)
            {
                manager.EndInternet();
                next.NextTry = now + pace;
                return;
            }

            // Under way: moved along the next frame.
            if (stage != MCInternetGame::Stage::Ready)
            {
                next.NextTry = now;
                return;
            }
        }

        // A try that doesn't wait for the host's answers (over the results, as over the menus): moved along each frame.
        const MCLobbyJoin tried = manager.TryLobbyJoin(next.Room.PlayerName, false);

        if (tried == MCLobbyJoin::Joining)
        {
            next.NextTry = now;
            return;
        }

        if (tried == MCLobbyJoin::Joined)
        {
            FollowedIn();
            return;
        }

        // A room that refused the join (the battle's, closing; the next not yet hosted) is asked again afresh, as a
        // rejoin's is.
        if (tried == MCLobbyJoin::Refused)
        {
            manager.EndInternet();
            manager.ConnectTcp(next.Room.Address);
        }

        next.NextTry = now + pace;
    }

    /// <summary>
    /// Port-only (SPEC-rematch.md): the room's line for each of the match's players shown away last frame who is in the
    /// session and not away now ("Ann is back.").
    /// </summary>
    void SayWhoIsBack(MCMultiPlayer& game)
    {
        std::vector<std::string> away;
        std::ranges::transform(MCRoomEnd::AwayPlaces(), std::back_inserter(away), &MCRoomEnd::MCAway::Name);
        const auto& players = game.SessionManager->GetPlayers(nullptr);
        const MCOptionalRef<MCLogChat> chat = MenusChat();

        for (const std::string& name : AwayBefore)
        {
            const bool in = std::ranges::any_of(players, [&name](const std::shared_ptr<MCFidpPlayer>& player)
                                                { return player != nullptr && player->Name == name; });

            if (in && !std::ranges::contains(away, name) && chat.has_value())
            {
                SDL_Log("Room end: %s is back in the room", name.c_str());
                chat->get().AddLine(std::format(IsBackFormat, MCChatView::AsNameBytes(name)));
            }
        }

        AwayBefore = std::move(away);
    }

    /// <summary>
    /// Port-only (SPEC-rematch.md): the room opens on the next session this game is in, its results closed: a host's
    /// (one handed it too) takes the match's picks, each player back in its slot as its room opens, the rooms of its guests
    /// there given the room in place; a guest's is drawn from the match's picks, then given the room by its host (it seats
    /// in place: MCMPMessageType::SeatsInPlace).
    /// </summary>
    void OpenNextRoom()
    {
        const std::shared_ptr<MCMultiPlayer> game = MultiPlayer();

        if (game == nullptr || !Next.has_value() || !Next->In || game->SessionManager->CurrentSession() == nullptr)
        {
            const MCRoomEnd::MCGames from = Next.has_value()        ? Next->From
                                            : MatchRoom.has_value() ? MatchRoom->From
                                                                    : MCRoomEnd::MCGames::Lan;
            SDL_Log("Room end: the room's next session went before its room opened; back to the games");
            // (Copied: ShowGames forgets the room, and it with it.)
            MCRoomEnd::ShowGames(from, std::string(NextLine));
            return;
        }

        MCSessionManager& manager = *game->SessionManager;

        // The match's own session, kept: the match's state goes first (InLogistics, the start's: the room took no team,
        // map or points).
        if (RoomKept)
        {
            game->ResetForNewGame();
        }

        game->TakeSessionHost();
        game->InMission = false;

        // REMATCH there is said only now, the room opening for whoever hears it (MCRoomEnd::Rematch).
        if (RoomKept)
        {
            MCRematch::Choose(MCRematch::MCChoice::Rematch);
        }

        if (MatchRoom.has_value())
        {
            Returning = MatchRoom->Picks;
        }

        SDL_Log("Room end: the room opens on its next session, as its %s", game->IsHost ? "host" : "guest");
        DropMessage(*GlobalLog());
        MCScreenFlow::Land(MCMenuScreens::RoomStack());
        OpeningInPlace = game->IsHost != 0;
        MCMenuScreens::OpenRoom(game->IsHost ? "room again" : "room");
        OpeningInPlace = false;

        NextRoomOpened = Now();
        AwayBefore.clear();

        if (game->IsHost && Returning.has_value())
        {
            game->MapOptionsFrom = Returning->Mission;
            GlobalLog()->Room.TakePicks(*Returning);
        }

        // A guest's drawn at once from the match, as its host's room places everyone (its word comes as it can: once
        // the host is back from its results, the mission once every game has checked its file).
        if (!game->IsHost && Returning.has_value() && GlobalLog()->Room.Made())
        {
            GlobalLog()->Room.ShowPicks(*Returning);
        }

        // The host keeps the places of the guests it told who aren't in yet: an older build's (rejoining through its
        // games, as before), and a rematcher's, for MCLobbyUpdate::RejoinWait ("Talon isn't back yet." at START).
        if (game->IsHost && MatchRoom.has_value())
        {
            const auto& players = manager.GetPlayers(nullptr);
            std::vector<MCLobbyUpdate::MCPlace> kept;

            for (const MCLobbyUpdate::MCPlace& guest : MatchRoom->Guests)
            {
                const MCRematch::MCPlayer* player = MCRematch::Other(guest.Name);
                const bool in = std::ranges::any_of(players, [&guest](const std::shared_ptr<MCFidpPlayer>& present)
                                                    { return present != nullptr && present->Name == guest.Name; });

                if (!in && (player == nullptr || !player->Chooses || player->Choice == MCRematch::MCChoice::Rematch))
                {
                    kept.push_back(guest);
                }
            }

            if (!kept.empty())
            {
                SDL_Log("Room end: keeping %zu guests' places in the room's next session", kept.size());
                MCLobbyUpdate::KeepPlacesFor(kept);
            }
        }
    }

    /// <summary>
    /// Port-only (Redux HD; the workspace's SPEC-coop.md, "After the mission"): whether this game plays a co-op campaign in
    /// a launcher's session (-host, -join), which it can't leave and host again: its host's NEXT MISSION goes on in it.
    /// </summary>
    bool LauncherCoop()
    {
        return LaunchedFromLobby && CoopMatch;
    }

    /// <summary>
    /// Port-only (the same): whether this co-op host's NEXT MISSION goes on in its session: a launcher's always, and one's
    /// from the menus if every guest's game follows there: one from the menus says so (MCMatchFeature::FromMenus), and an
    /// MCO player's let in does, whose launcher's game can't join a room hosted again. With an earlier build's (0.9.2's or
    /// before) in it the room is hosted again, everyone joining it again.
    /// </summary>
    bool GoesOnInSession(MCMultiPlayer& game)
    {
        if (LauncherCoop())
        {
            return true;
        }

        if (!CoopMatch || game.SessionManager == nullptr)
        {
            return false;
        }

        return std::ranges::all_of(
            game.SessionManager->OtherIds(), [&game](uint32_t id)
            { return MCMcoSeats::CameByRelay(id) || (game.FeaturesOf(id) & MCMatchFeature::FromMenus) != 0; });
    }

    /// <summary>
    /// Port-only (the same): whether this game's results offer its host NEXT MISSION in the session (GoesOnInSession): a
    /// launcher's, or one's from the menus who hosted the mission from its start. A match of MCO's it took over has none,
    /// nor has a game whose session came to it at the results: the campaign is its first host's to go on with.
    /// </summary>
    bool OffersGoingOn()
    {
        const std::shared_ptr<MCMultiPlayer> game = MultiPlayer();
        const MCOptionalRef<MCCoopSession> coop = MCCoopSession::Current();
        const bool hosted =
            LauncherCoop() ? coop.has_value() && coop->get().Hosting
                           : MatchRoom.has_value() && MatchRoom->Hosting && MatchRoom->From != MCRoomEnd::MCGames::Mco;

        if (!hosted)
        {
            return false;
        }

        return game != nullptr && game->IsHost && GoesOnInSession(*game) && !GoingOn.has_value() &&
               !Ending.has_value() && Way != MCRoomWay::SameSession && !DoneChosen && game->SessionManager != nullptr &&
               game->SessionManager->CurrentSession() != nullptr;
    }

    /// <summary>
    /// Port-only (the same): the host's NEXT MISSION in its session: its guests told (RoomEnds, GoesOn), each closing its
    /// results into its room there; this game's close once every one has opened it again or left (TendGoingOn).
    /// </summary>
    void GoOn(MCMultiPlayer& game)
    {
        std::vector<uint32_t> told;
        std::ranges::transform(TakingGuests(game), std::back_inserter(told), &MCLobbyUpdate::MCPlace::Id);
        SDL_Log("Room end: NEXT MISSION in the same session: telling %zu guests, then the co-op room again",
                told.size());

        if (!told.empty())
        {
            SendRoomEnds(game, MCRoomEnd::MCHow::GoesOn);
        }

        GoingOn =
            MCGoingOn{.Told = std::move(told), .Until = Now() + MCRoomEnd::ReturnWait, .Again = Now() + GoesOnAgain};
    }

    /// <summary>
    /// Port-only (the same): the host's wait on its results for its guests' rooms: once every guest told has its room
    /// open again (MCRoomEnd::RoomOpenedBy) or has left, or MCRoomEnd::ReturnWait is up, its results close into the room
    /// (MCRoomEnd::AfterMatch).
    /// </summary>
    void TendGoingOn()
    {
        const std::shared_ptr<MCMultiPlayer> game = MultiPlayer();

        if (game != nullptr && game->SessionManager != nullptr)
        {
            std::erase_if(GoingOn->Told,
                          [&game](uint32_t id) { return game->SessionManager->GetPlayer(id) == nullptr; });
        }

        if (!GoingOn->Told.empty() && Now() < GoingOn->Until)
        {
            // Said again to each guest still on its results (a room it opened meanwhile takes the word as nothing).
            if (game != nullptr && game->SessionManager != nullptr && Now() >= GoingOn->Again)
            {
                for (const uint32_t id : GoingOn->Told)
                {
                    SendRoomEnds(*game, MCRoomEnd::MCHow::GoesOn, id);
                }

                GoingOn->Again = Now() + GoesOnAgain;
            }

            return;
        }

        if (!GoingOn->Told.empty())
        {
            SDL_Log("Room end: not waiting longer for %zu guests' rooms to open again", GoingOn->Told.size());
        }

        LateBack = std::move(GoingOn->Told);
        GoingOn.reset();
        Ask(MCRoomWay::SameSession);
    }

    /// <summary>
    /// Port-only (the same): a co-op game's results closed on its host's NEXT MISSION in the session (its way back's new
    /// logistics up, the campaign's results applied): its room again in the same session, the last mission's state gone
    /// (MCMultiPlayer::ResetForNewGame). The host's session takes joins again (a guest who dropped mid-mission comes back
    /// as it joined) and its co-op room goes on to the campaign's mission, every player seated again by key
    /// (MCCoopSession::RoomReopened, as a room hosted again). Whether it opened: not with the session gone.
    /// </summary>
    bool OpenRoomInSession()
    {
        const std::shared_ptr<MCMultiPlayer> game = MultiPlayer();

        if (game == nullptr || game->SessionManager == nullptr || game->SessionManager->CurrentSession() == nullptr ||
            GlobalLog() == nullptr)
        {
            SDL_Log("Room end: the session went before the co-op room opened again in it");
            return false;
        }

        const bool hosting = game->IsHost;
        SDL_Log("Room end: the co-op room again in the same session, as its %s", hosting ? "host" : "guest");
        game->ResetForNewGame();
        // The battle's end said this game's leave ends the session for everyone (MCMissionEnd::LeaveBattle): in the room
        // again, a host's leave hands it on, as any room's.
        game->SessionManager->HandsOn = true;

        if (hosting && !game->SessionManager->ReopenSession())
        {
            SDL_Log("Room end: the session couldn't take joins again");
        }

        DropMessage(*GlobalLog());
        MCScreenFlow::Land(MCMenuScreens::RoomStack());
        MCMenuScreens::OpenRoom(hosting ? "room again" : "room");

        // The co-op room's players on one side, the host's first (its guests put there by the room's tick), as hosting it
        // did (MCCoopSession::HostInRoom).
        if (hosting)
        {
            GlobalLog()->Room.JoinTeam(game->SessionManager->MyPlayerID, MCRoomModel::Team1);

            // Port fix (Redux HD): the host gone since its NEXT MISSION, its session this game's: its campaign is hosted on
            // here, as in a room it leaves. The room opened with a host and no campaign.
            if (const MCOptionalRef<MCCoopSession> coop = MCCoopSession::Current();
                coop.has_value() && !coop->get().Hosting)
            {
                GlobalLog()->Room.TakeOverRoom({});
            }
            else
            {
                MCCoopSession::RoomReopened();
            }
        }

        return true;
    }
}

auto MCRoomEnd::HostLeft(std::optional<std::string> name) -> void
{
    GoneHost = std::move(name);
}

auto MCRoomEnd::GuestLine() -> std::string
{
    // The launcher's guest says it in the 1998 dialog's capitals (the name kept as typed, for the games list's line).
    // Port-only (SPEC-menus.md's stage 4): over the remade room, in a sentence with the names as typed.
    const std::shared_ptr<MCMultiPlayer> game = MultiPlayer();

    // Port-only (Redux HD; SPEC-mco-hosting.md's "REMOVE"): removed, the host named (its OK ends the game all the same).
    if (game != nullptr && game->SessionManager != nullptr)
    {
        if (const std::optional<std::string> removedBy = RemovedByHost(*game, HostName(*game, false));
            removedBy.has_value())
        {
            const std::string line = MCRemove::RemovedLine(*removedBy);
            return MCRmlFlow::Showing() ? line : Upper(line);
        }
    }

    if (MCRmlFlow::Showing())
    {
        return SentenceOf(ClosedBy, GoneHost.has_value() ? *GoneHost
                                    : game != nullptr && game->SessionManager != nullptr
                                        ? HostName(*game, false)
                                        : std::string(SomeHostSentence));
    }

    const std::optional<std::string> closedBy = ClosedBy.has_value() ? std::optional(Upper(*ClosedBy)) : std::nullopt;
    return LineOf(closedBy, GoneHost.has_value()                                 ? Upper(*GoneHost)
                            : game != nullptr && game->SessionManager != nullptr ? HostName(*game)
                                                                                 : std::string(SomeHost));
}

auto MCRoomEnd::ForgetRoom() -> void
{
    std::apply([](auto&... field) { ((field = {}), ...); }, OfTheRoom());
    MCLobbyUpdate::ForgetPlaces();

    // Port fix (Redux HD): not with the host's own room on its way back over the games, which puts the match's players in
    // their slots again by who they were at START (MCRematch::AtStart). Forgotten, its host was on no team in it.
    if (!Reopening.has_value())
    {
        MCRematch::Forget();
    }
}

auto MCRoomEnd::LeftBehind() -> bool
{
    return std::apply([](const auto&... field) { return (Holds(field) || ...); }, OfTheRoom()) || MCRematch::Kept() ||
           MCLobbyUpdate::KeepsPlaces();
}

auto MCRoomEnd::GamesOf() -> MCGames
{
    const std::shared_ptr<MCMultiPlayer> game = MultiPlayer();

    if (LaunchedFromLobby || game == nullptr || game->SessionManager == nullptr)
    {
        return MCGames::None;
    }

    // Port-only (Redux HD; SPEC-mco-hosting.md's "Our network in an MCO host's battles"): MCO's match joined over our
    // links is MCO's all the same, taken over by this game too.
    if (game->SessionManager->McoMatch)
    {
        return MCGames::Mco;
    }

    if (game->SessionManager->Internet != nullptr)
    {
        return MCGames::Internet;
    }

    // MCO's match, though the room has gone under it (the player taken out mid-match ends it from MCO's side first).
    if (MCMcoRooms::InMatch())
    {
        return MCGames::Mco;
    }

    const MCNetProtocol connection = game->SessionManager->CurrentConnection;
    return connection == MCNetProtocol::TcpIp || connection == MCNetProtocol::Ipx ? MCGames::Lan : MCGames::None;
}

auto MCRoomEnd::ShowGames(MCGames games, std::string_view line, std::function<void()> then) -> void
{
    MCLogistics& logistics = *GlobalLog();
    // Back at the games, the room is behind this game (a guest on its way to its host's room hosted again has taken that
    // before: JoinAgain).
    ForgetRoom();

    // MCO's match is over for this game: its player is back in MCO's room, which INTERNET shows.
    if (games == MCGames::Mco && MCMcoRooms::Available())
    {
        MCMcoRooms::Now().GameEnded();
    }

    // Still its match's (its rematch's room not reached, or its session lost as the results closed): done with, as DONE's
    // is, or the next room hosted or joined would take itself as in a mission, seating nobody.
    if (const std::shared_ptr<MCMultiPlayer> game = MultiPlayer(); game != nullptr && game->InMission)
    {
        MCGameContext::Current().SetMultiPlayer(nullptr);
    }

    // The games screens find and join games through the multiplayer game, as MULTIPLAYER makes it.
    if (MultiPlayer() == nullptr)
    {
        MCGameContext::Current().SetMultiPlayer(std::make_shared<MCMultiPlayer>());
        MultiPlayer()->Start();
    }

    // Port-only (SPEC-menus.md's stage 2): through the flow, with the one fade (at once on the way back from a match,
    // dark already), landing on the games with MULTIPLAYER ACCESS and the main menu under them.
    MCScreenFlow::Land(MCMenuScreens::GamesStack(games != MCGames::Lan, false));
    MCScreenFlow::Change("games",
                         [games, line = std::string(line), then = std::move(then)]
                         {
                             DropMessage(*GlobalLog());

                             // Port-only (the workspace's SPEC-coop.md, "Leaving"): back at the games to stay, a co-op
                             // campaign goes with its room; on the way to the room hosted again (then's wait) it's kept.
                             if (then == nullptr)
                             {
                                 MCCoopSession::LetGo();
                             }

                             if (games != MCGames::Lan)
                             {
                                 ShowInternetScreen();
                             }
                             else
                             {
                                 ShowLanScreen();
                             }

                             if (!line.empty())
                             {
                                 ShowMenuMessage(line);
                             }

                             if (then != nullptr)
                             {
                                 then();
                             }
                         });
}

auto MCRoomEnd::CloseRoom() -> bool
{
    const std::shared_ptr<MCMultiPlayer> game = MultiPlayer();
    // A rematch's room left: its picks are no one's.
    Returning.reset();

    if (Ending.has_value() || game == nullptr || !game->IsHost || game->SessionManager == nullptr ||
        game->SessionManager->CurrentSession() == nullptr)
    {
        return false;
    }

    MCSessionManager& manager = *game->SessionManager;

    // The room goes on under another game when one can take it over (MCDirectPlay::HasSuccessor): nothing to tell.
    if (manager.LeaveHandsOn())
    {
        SDL_Log("Room end: the host's LEAVE hands the room on");
        return false;
    }

    std::vector<uint32_t> told;
    std::ranges::transform(TakingGuests(*game), std::back_inserter(told), &MCLobbyUpdate::MCPlace::Id);

    if (told.empty())
    {
        return false;
    }

    // Port-only (SPEC-menus.md, "In the room"): the word first, then the session left at once, its goodbye kept apart
    // until the guests have left on it (LeaveWait at most): they say "Bob closed the game." as they go.
    SDL_Log("Room end: the host closes its room; its goodbye to %zu guests goes behind it", told.size());
    SendRoomEnds(*game, MCHow::Closed);
    manager.LeaveAfterGoodbye(std::move(told), LeaveWait);
    return true;
}

auto MCRoomEnd::HandToMco(std::string_view host) -> bool
{
    const std::shared_ptr<MCMultiPlayer> game = MultiPlayer();
    const std::string to(host);

    if (game == nullptr || !game->IsHost || game->SessionManager == nullptr ||
        game->SessionManager->CurrentSession() == nullptr || GlobalLog() == nullptr)
    {
        SDL_Log("Room end: the room went to %s on MechCommander Online; this game hosts no room the menus opened",
                to.c_str());
        return false;
    }

    MCSessionManager& manager = *game->SessionManager;
    std::vector<uint32_t> told;

    for (const MCLobbyUpdate::MCPlace& guest : TakingGuests(*game))
    {
        SendRoomEnds(*game, PlayerHas(*game, guest.Id, MCMatchFeature::McoHandOn) ? MCHow::ToMco : MCHow::Closed,
                     guest.Id);
        told.push_back(guest.Id);
    }

    SDL_Log(
        "Room end: the room is %s's on MechCommander Online now; the game ends, its goodbye to %zu guests behind it",
        to.c_str(), told.size());
    // No rollover: the game's players carry on in that room.
    manager.HandsOn = false;

    if (!told.empty())
    {
        manager.LeaveAfterGoodbye(std::move(told), LeaveWait);
    }

    LeaveRoomNow(*game);
    ShowGames(MCGames::Internet, std::format(NowHostSentence, to));
    return true;
}

auto MCRoomEnd::LeaveLauncherGame() -> void
{
    CloseRoom();
    KillTheGame();
}

auto MCRoomEnd::EndMcoBattle() -> void
{
    const std::shared_ptr<MCMultiPlayer> game = MultiPlayer();

    if (game == nullptr || game->SessionManager == nullptr || !game->SessionManager->HostsMcoBattle())
    {
        return;
    }

    MCSessionManager& manager = *game->SessionManager;
    std::vector<uint32_t> told = manager.OtherIds();
    SDL_Log("Room end: MechCommander Online's battle over; its session ends with a goodbye to its %zu guests",
            told.size());
    manager.LeaveAfterGoodbye(std::move(told), LeaveWait);
}

auto MCRoomEnd::FinishGoodbye(std::chrono::milliseconds internetWait) -> void
{
    if (!MCSessionManager::GoodbyeLingers())
    {
        return;
    }

    SDL_Log("Room end: the game ends once its goodbye to its room has gone, its window hidden meanwhile");

    if (const std::shared_ptr<MCDisplay> display = MCInput::Display(); display != nullptr)
    {
        SDL_HideWindow(&display->Window());
    }

    MCSessionManager::FinishGoodbye(internetWait);
}

void MCRoomEnd::TellRemoved(uint32_t playerId)
{
    if (const std::shared_ptr<MCMultiPlayer> game = MultiPlayer(); game != nullptr && game->IsHost && playerId != 0)
    {
        SendRoomEnds(*game, MCHow::Removed, playerId);
    }
}

auto MCRoomEnd::HostSaid(uint32_t fromId, int32_t how) -> bool
{
    const std::shared_ptr<MCMultiPlayer> game = MultiPlayer();

    if (game == nullptr || game->IsHost ||
        (fromId != game->ServerID && fromId != game->HostID && !game->SessionManager->SpeaksForSession(fromId)))
    {
        SDL_Log("Room end: a room's end from player %u, not this game's host, ignored", fromId);
        return false;
    }

    // Port fix (Redux HD): its host's NEXT MISSION in its session, or the room hosted again as an older guest makes it.
    if (DoneChosen && (how == std::to_underlying(MCHow::Rematch) || how == std::to_underlying(MCHow::GoesOn)))
    {
        SDL_Log("Room end: the host goes on (%d), ignored: this game chose DONE", how);
        return false;
    }

    if (how == std::to_underlying(MCHow::Rematch))
    {
        const std::optional<MCMatchRoom> room = RoomNow();

        if (!room.has_value())
        {
            SDL_Log("Room end: the host's rematch, ignored: not a room the menus opened");
            return false;
        }

        // Port-only (Redux HD; SPEC-rematch.md): both builds take REMATCH for every player: this game follows the room's
        // next session under its results, leaving the battle's once they're up (MCRoomEnd::Frame). Not a co-op room's,
        // whose host says so only when a guest's game can't stay in the session (GoesOnInSession): this one rejoins it, below.
        if (HostTakesRematchAll(*game) && !CoopMatch && MatchRoom.has_value() && MCRematch::Kept() && !Next.has_value())
        {
            SDL_Log("Room end: the host hosts the room's next session; following it under the results");
            const Clock::time_point now = Now();
            Next = MCNext{.From = room->From,
                          .Room = {.Address = room->Address,
                                   .Internet = room->From == MCGames::Internet,
                                   .RelayOnly = room->Public,
                                   .PlayerName = room->PlayerName},
                          .HostName = HostName(*game, false),
                          .Since = now,
                          .NextTry = now,
                          .GiveUpAt = std::exchange(RematchWanted, std::nullopt)
                                          .transform([&game](Clock::time_point giveUp)
                                                     { return giveUp + NextHostsWait(*game); })};
            FollowHeard = true;
            return false;
        }

        // The session goes once the results are closed (MCRoomEnd::Frame).
        SDL_Log("Room end: the host hosts its room again for a rematch");
        Rejoin = MCRejoin{.From = room->From,
                          .Room = {.Address = room->Address,
                                   .Internet = room->From == MCGames::Internet,
                                   .RelayOnly = room->Public,
                                   .PlayerName = room->PlayerName,
                                   .Text = std::format(RejoiningFormat, HostName(*game, false))}};
        RejoinHeard = true;
        return false;
    }

    // Port-only (Redux HD; the workspace's SPEC-coop.md, "After the mission"): a co-op host's NEXT MISSION in its session:
    // this game's results close into its room in the same session once they're up (MCRoomEnd::Frame), a guest's from the
    // menus as a launcher's (it waited on its results for good while the launchers' went on).
    if (how == std::to_underlying(MCHow::GoesOn))
    {
        if (!CoopMatch)
        {
            SDL_Log("Room end: the host's NEXT MISSION in its session, ignored: not a co-op game");
            return false;
        }

        SDL_Log("Room end: the host goes on to the campaign's next mission in this session");
        GoOnHeard = true;
        return false;
    }

    // Port-only (Redux HD; SPEC-rematch.md): the rematch has started without this game: on its results it leaves the
    // room's next session, its REMATCH gone; in its room, just open, it goes back to its games, told the same. Between the
    // two, or in the battle still (a kept room's: the word overtakes the match's end), the line waits for its removal.
    if (how == std::to_underlying(MCHow::Started))
    {
        if (!Next.has_value() && !(RoomKept && game->InMission))
        {
            SDL_Log("Room end: the host's start of the rematch, ignored: this game isn't after a match");
            return false;
        }

        MCRematch::Started();
        NextLine = std::string(RematchStartedText);
        LeaveRoomSaying(RematchStartedText);
        return false;
    }

    // Port-only (Redux HD; SPEC-mco-hosting.md's "Handing the room to an MCO player and back"): the host handed its room
    // to an MCO player: this game leaves, its seat in that room kept (MCMcoSeats::HostSaidHandedOn), saying so.
    if (how == std::to_underlying(MCHow::ToMco))
    {
        const std::string from = HostName(*game, false);

        if (std::optional<std::string> to = MCMcoSeats::TakeHandedTo(); to.has_value())
        {
            SDL_Log("Room end: %s handed the room to %s on MechCommander Online", from.c_str(), to->c_str());
            HandedToMco = MCHandedToMco{.From = from, .To = std::move(*to)};
        }
        else
        {
            SDL_Log("Room end: %s handed the room on without naming its new host; taken as closed", from.c_str());
            ClosedBy = from;
        }

        return true;
    }

    // Port-only (Redux HD; SPEC-mco-hosting.md's "REMOVE"): the host removed this game's player: it leaves as the host
    // closing the room would make it.
    if (how == std::to_underlying(MCHow::Removed))
    {
        RemovedBy = HostName(*game, false);
        SDL_Log("Room end: %s removed this game's player", RemovedBy->c_str());

        // Its place on the games service stays for the host's removal, which frees it and keeps this copy out: that comes
        // later than the word when the host's own socket there is down, and would find nobody to keep out.
        if (const auto& internet = game->SessionManager->Internet; internet != nullptr)
        {
            internet->KeepPlace(true);
        }

        return true;
    }

    if (how != std::to_underlying(MCHow::Closed))
    {
        SDL_Log("Room end: the host's word %d isn't one this game knows", how);
        return false;
    }

    // At the results the battle is over: the session goes as it does when lost there.
    ClosedBy = HostName(*game, false);
    SDL_Log("Room end: %s closed the room", ClosedBy->c_str());
    return true;
}

auto MCRoomEnd::ReconnectingLine(bool named) -> std::string
{
    const std::shared_ptr<MCMultiPlayer> game = MultiPlayer();

    if (game == nullptr || game->SessionManager == nullptr ||
        game->SessionManager->HostLink() != MCHostLink::Reconnecting)
    {
        return {};
    }

    // A co-op mission ends with its host's game, and its results have DONE alone: nothing to come back to.
    if (game->CoopHostGone && AtResults())
    {
        return {};
    }

    return std::format(ReconnectingFormat, named ? HostName(*game, false) : std::string(SomeHostSentence));
}

auto MCRoomEnd::SessionLost() -> bool
{
    const std::shared_ptr<MCMultiPlayer> game = MultiPlayer();
    const std::optional<std::string> closedBy = std::exchange(ClosedBy, std::nullopt);
    const std::optional<std::string> goneHost = std::exchange(GoneHost, std::nullopt);
    // Port-only (Redux HD; SPEC-mco-hosting.md's "REMOVE"): removed by its host, as it said or the service did.
    const std::optional<std::string> removedBy = game != nullptr && game->SessionManager != nullptr
                                                     ? RemovedByHost(*game, HostName(*game, false))
                                                     : std::nullopt;
    RemovedBy.reset();
    const std::optional<MCHandedToMco> handedToMco = std::exchange(HandedToMco, std::nullopt);

    // Only the room's own screens need the logistics (below): a mission has none while it plays and through its results
    // (MCMission drops it as the scenario loads). Asked first, it sent every match's end the original's way, which ended
    // the scenario under the results still up: their next draw read the home team it took (a guest's crash, 8 Nov).
    if (game == nullptr)
    {
        return false;
    }

    // Port-only (SPEC-rematch.md): a follower's battle's session closing behind it: it follows the next.
    if (FollowHeard && Next.has_value())
    {
        SDL_Log("Room end: the battle's session closed; following the room's next session");
        FollowHeard = false;
        // Port fix (Redux HD): the match's end, read in this same frame, is still to end the battle (MCScenario::Run): the
        // leave forgot it, and nobody was left to say it again.
        const int32_t result = game->ScenarioResult;
        game->LeaveSession();
        game->ScenarioResult = result;
        game->InMission = true;
        Next->Since = Now();
        Next->NextTry = Next->Since;
        return true;
    }

    // The battle is over: the results stay, and DONE goes on as it does (the session already gone).
    if (AtResults())
    {
        SDL_Log("Room end: the session is lost at the results; they stay");

        // Port-only (SPEC-rematch.md): the room's next session gone under the results (nobody took it on): no REMATCH.
        if (Next.has_value() && Next->In)
        {
            // (The host it has now, as ReconnectingLine names it: another player's game may have had it from the one followed.)
            // Gone before this game had its number there, the session is this machine's by now: the host is the one named then.
            NextLine = SentenceOf(closedBy, goneHost.value_or(HostName(*game, false)));
            Next.reset();
        }

        game->LeaveSession();
        game->InMission = true;
        return true;
    }

    const MCGames games = GamesOf();

    if (games == MCGames::None)
    {
        return false;
    }

    // The host said REMATCH while this game was still in the battle, then hosted its room again: the end is that, and
    // this game joins the room once its scenario has ended (AfterMatch), as it would from its results.
    if (RejoinHeard && Rejoin.has_value() && (game->PrepareScenarioReceived || game->InMission))
    {
        SDL_Log("Room end: the host's room went for its rematch; joining it after the battle");
        RejoinHeard = false;
        Choose(MCRoomWay::JoinAgain);
        game->InMission = false;
        game->LeaveSession();
        Mission()->EndScenario();
        return true;
    }

    // Said over the games list (remade: SPEC-menus.md's stage 3), in a sentence. MCO's match's link closing mid-match is
    // its host leaving, as MCO says it (SPEC-mco-rooms.md).
    // When MCO said why the player is out of its room (taken out, the room closed), INTERNET says that instead.
    const bool mcoMatch = games == MCGames::Mco && (game->PrepareScenarioReceived || game->InMission);
    const bool mcoSaid = games == MCGames::Mco && MCMcoRooms::Available() && !MCMcoRooms::Now().Seen().Left.empty();
    const std::string hostName = goneHost.value_or(HostName(*game, false));
    std::string line = !NextLine.empty()         ? NextLine
                       : removedBy.has_value()   ? MCRemove::RemovedLine(*removedBy)
                       : handedToMco.has_value() ? std::format(HandedOnSentence, handedToMco->From, handedToMco->To)
                       : mcoSaid                 ? std::string()
                       : mcoMatch                ? std::format(MCMcoRooms::MatchEndedFormat, hostName)
                                                 : SentenceOf(closedBy, hostName);
    SDL_Log("Room end: the room ended under this game (%s)", line.c_str());

    // A match: back to the games once its scenario has ended (MCRoomEnd::AfterMatch).
    if (game->PrepareScenarioReceived || game->InMission)
    {
        ToGames = MCBackToGames{.Games = games, .Line = std::move(line)};
        Choose(MCRoomWay::Games);
        game->InMission = false;
        game->LeaveSession();
        Mission()->EndScenario();
        return true;
    }

    const std::shared_ptr<MCLogistics> logisticsHeld = GlobalLog();

    if (logisticsHeld == nullptr)
    {
        SDL_Log("Room end: the room ended outside a match with no screens up; the original's way");
        return false;
    }

    LeaveRoomNow(*game);
    ShowGames(games, line);
    return true;
}

auto MCRoomEnd::LeaveRoomSaying(std::string_view line) -> bool
{
    const std::shared_ptr<MCMultiPlayer> game = MultiPlayer();

    // Port-only (SPEC-rematch.md): the room's next session, under the results: they stay, with this and no REMATCH.
    if (game != nullptr && InNextSession() && AtResults())
    {
        NotHostedNext();
        NextLine = std::string(line);
        game->LeaveSession();
        game->InMission = true;
        return true;
    }

    if (game == nullptr || GlobalLog() == nullptr)
    {
        return false;
    }

    const MCGames games = GamesOf();

    if (games == MCGames::None)
    {
        return false;
    }

    LeaveRoomNow(*game);
    ShowGames(games, line);
    return true;
}

auto MCRoomEnd::PlanningBackToRoom() -> bool
{
    const std::shared_ptr<MCMultiPlayer> game = MultiPlayer();
    const MCGames games = GamesOf();

    if (game == nullptr || !game->IsHost || GlobalLog() == nullptr || !GlobalLog()->Room.Made() ||
        (games != MCGames::Lan && games != MCGames::Internet))
    {
        return false;
    }

    SDL_Log("Room end: nobody is left on one of the match's teams; back to the room");
    MCRoomPicks picks = GlobalLog()->Room.Picks();
    ForgetMatch();
    game->ResetForNewGame();

    if (!game->SessionManager->ReopenSession())
    {
        SDL_Log("Room end: the session couldn't take joins again");
    }

    DropMessage(*GlobalLog());
    MCScreenFlow::Land(MCMenuScreens::RoomStack());
    // Its set-up tells the guests to show the room (MCRoomModel::Activate).
    MCMenuScreens::OpenRoom("room again");
    // The map gave its starting values to the host's options already (as a rematch's).
    game->MapOptionsFrom = picks.Mission;
    GlobalLog()->Room.TakePicks(picks);
    game->HandleOwnMessages = true;
    game->SendChat(0, std::string(NoOpponentsText), MCChatKind::Notice);
    game->HandleOwnMessages = false;
    return true;
}

auto MCRoomEnd::ForgetMatch() -> void
{
    MatchRoom.reset();
    RoomKept = false;
    MCRematch::Forget();
    MCMcoSeats::MatchOver();
}

auto MCRoomEnd::MatchStarts() -> void
{
    MatchRoom = RoomNow();
    CoopMatch = MCCoopIds::Played();
    RoomKept = MatchRoom.has_value() && !CoopMatch &&
               (MatchRoom->From == MCGames::Lan || MatchRoom->From == MCGames::Internet) && AllKeepRoom(*MultiPlayer());
    Returning.reset();
    // A rematch's hosting is the last match's way back, never this one's; port-only (the workspace's SPEC-coop.md, "After
    // the mission"): nor a launcher's co-op NEXT MISSION or DONE.
    Way.reset();
    GoingOn.reset();
    LateBack.clear();
    GoOnHeard = false;
    DoneChosen = false;
    // Port-only (Redux HD; SPEC-rematch.md): the match's players, none chosen; no next session yet.
    ForgetNext();
    std::vector<MCRematch::MCPlayer> players;

    if (const std::shared_ptr<MCMultiPlayer> game = MultiPlayer(); game != nullptr && game->SessionManager != nullptr)
    {
        // Port fix (Redux HD): the host this match loses, not one lost before it (its room's, or an earlier match's).
        game->HostLeft = false;
        // Port-only (Redux HD): nor the last match's end, heard in the room (a next host's, who played that match out).
        game->ScenarioResult = 0;
        game->NamesAtStart.clear();
        RoomsClose();

        for (const std::shared_ptr<MCFidpPlayer>& player : game->SessionManager->GetPlayers(nullptr))
        {
            if (player != nullptr)
            {
                const bool me = player->Id == game->SessionManager->MyPlayerID;
                game->NamesAtStart[player->PlayerNumber] = player->Name;
                players.push_back(MCRematch::MCPlayer{.Name = player->Name,
                                                      .Me = me,
                                                      .Colour = MCChatView::ColourOf(player->PlayerNumber),
                                                      .Chooses = me || TakesRematchAll(*game, player->Id),
                                                      .HeardFrom = player->Id,
                                                      .AtStart = player->Id});
            }
        }
    }

    if (MatchRoom.has_value())
    {
        MCRematch::MatchStarts(std::move(players));
    }
    else
    {
        MCRematch::Forget();
    }
}

auto MCRoomEnd::OffersRematchAll() -> bool
{
    const std::shared_ptr<MCMultiPlayer> game = MultiPlayer();

    if (game == nullptr || game->SessionManager == nullptr || LaunchedFromLobby || !MatchRoom.has_value() ||
        MatchRoom->From == MCGames::None || MatchRoom->From == MCGames::Mco || !MCRematch::Kept() ||
        MCRematch::HasStarted() || !NextLine.empty() || DoneWanted)
    {
        return false;
    }

    // Port-only (Redux HD; the workspace's SPEC-coop.md, "After the mission"): a co-op room goes on with everyone at its
    // host's NEXT MISSION (OffersRematch; GoOn, else HostAgain: MCCoopSession::RoomReopened), the campaign's next mission;
    // no player chooses alone.
    if (CoopMatch)
    {
        return false;
    }

    // Hosting or following the next session already: its host took it.
    if (Next.has_value())
    {
        return true;
    }

    return game->SessionManager->CurrentSession() != nullptr && HostTakesRematchAll(*game);
}

auto MCRoomEnd::PlayedCoop() -> bool
{
    return CoopMatch;
}

auto MCRoomEnd::KeepsRoom() -> bool
{
    return RoomKept;
}

auto MCRoomEnd::StaysInRoom() -> bool
{
    const std::shared_ptr<MCMultiPlayer> game = MultiPlayer();

    if (!RoomKept || !MatchRoom.has_value() || !NextLine.empty() || game == nullptr ||
        game->SessionManager == nullptr || game->SessionManager->CurrentSession() == nullptr)
    {
        return false;
    }

    SDL_Log("Room end: the match is over; its room stays open under the results");
    game->SessionManager->HandsOn = true;
    Next = MCNext{.In = true, .From = MatchRoom->From};
    return true;
}

auto MCRoomEnd::DonePressed() -> void
{
    const std::shared_ptr<MCMultiPlayer> game = MultiPlayer();

    if (LauncherCoop() || (CoopMatch && game != nullptr && !game->IsHost))
    {
        DoneChosen = true;
        GoOnHeard = false;
        RejoinHeard = false;
    }
}

auto MCRoomEnd::Done() -> bool
{
    if (DoneWanted.has_value())
    {
        return false;
    }

    DonePressed();

    if (OffersRematchAll())
    {
        MCRematch::Choose(MCRematch::MCChoice::Done);
    }

    if (HandingOnWaits())
    {
        SDL_Log("Room end: DONE waits for the room's next session or host, to hand it on");
        DoneWanted = Now();
        return false;
    }

    return true;
}

auto MCRoomEnd::InNextSession() -> bool
{
    return Next.has_value() && Next->In;
}

auto MCRoomEnd::ResultsLine() -> std::string
{
    return NextLine;
}

auto MCRoomEnd::PlayerLeft(uint32_t playerId) -> void
{
    // A player gone from the battle's session as its host moves the room to the next is following it, not done.
    const bool moving = (Next.has_value() && !Next->In) || (Ending.has_value() && Ending->UnderResults);

    if (!moving)
    {
        MCRematch::PlayerLeft(playerId);
    }
}

auto MCRoomEnd::PlayerGone() -> void
{
    const std::shared_ptr<MCMultiPlayer> game = MultiPlayer();

    if (!RoomKept || !InNextSession() || game == nullptr || game->SessionManager == nullptr)
    {
        return;
    }

    std::ranges::for_each(game->SessionManager->OtherIds(), MCRematch::JoinedAgain);

    if (GlobalLog() != nullptr && GlobalLog()->Room.Made())
    {
        PlaceReturning(GlobalLog()->Room);
    }
}

auto MCRoomEnd::OnResults(uint32_t playerId) -> bool
{
    const std::shared_ptr<MCMultiPlayer> game = MultiPlayer();

    if (!Next.has_value() || !Next->In || game == nullptr || game->SessionManager == nullptr)
    {
        return false;
    }

    const MCRematch::MCPlayer* other =
        game->SessionManager->GetPlayer(playerId) != nullptr ? MCRematch::OtherOf(playerId) : nullptr;
    return other != nullptr && other->Chooses && other->Choice != MCRematch::MCChoice::Rematch;
}

auto MCRoomEnd::AnyOnResults() -> bool
{
    const std::shared_ptr<MCMultiPlayer> game = MultiPlayer();
    return game != nullptr && game->SessionManager != nullptr &&
           std::ranges::any_of(game->SessionManager->GetPlayers(nullptr),
                               [](const std::shared_ptr<MCFidpPlayer>& player)
                               { return player != nullptr && OnResults(player->Id); });
}

auto MCRoomEnd::AwayPlaces() -> std::vector<MCAway>
{
    const std::shared_ptr<MCMultiPlayer> game = MultiPlayer();
    std::vector<MCAway> away;

    if (!Next.has_value() || !Next->In || !MatchRoom.has_value() || game == nullptr ||
        game->SessionManager == nullptr || game->InMission)
    {
        return away;
    }

    MCSessionManager& manager = *game->SessionManager;
    const auto& players = manager.GetPlayers(nullptr);

    for (const MCRematch::MCPlayer& player : MCRematch::Players())
    {
        // (By its number, not its name: this game's own may be another of that name. One of two of a name, neither heard
        // from yet, is either.)
        const auto inSession = std::ranges::find_if(
            players,
            [&](const std::shared_ptr<MCFidpPlayer>& present)
            {
                const MCRematch::MCPlayer* other = present != nullptr ? MCRematch::OtherOf(present->Id) : nullptr;
                return other == &player ||
                       (other != nullptr && other->HeardFrom != present->Id && present->Name == player.Name &&
                        manager.GetPlayer(player.HeardFrom) == nullptr);
            });
        const bool in = inSession != players.end();
        // Still on its results in the session, or a rematcher not in it yet; any other is in the room, or gone.
        const bool rejoining = !in && player.Choice == MCRematch::MCChoice::Rematch && NextRoomOpened.has_value() &&
                               Now() < *NextRoomOpened + MCLobbyUpdate::RejoinWait &&
                               (!game->IsHost || MCLobbyUpdate::KeepsPlaceOf(player.Name));
        const std::string_view note = in && OnResults((*inSession)->Id) ? OnResultsNote
                                      : rejoining                       ? RejoiningNote
                                                                        : std::string_view();

        if (player.Me || note.empty())
        {
            continue;
        }

        MCAway place{.Name = player.Name, .Colour = player.Colour, .Note = std::string(note)};

        for (int8_t team = MCRoomModel::Team1; team <= MCRoomModel::Team2; ++team)
        {
            const auto& starters = team == MCRoomModel::Team1 ? MatchRoom->Picks.Team1 : MatchRoom->Picks.Team2;

            if (const auto slot = std::ranges::find(starters, player.AtStart); slot != starters.end())
            {
                place.Team = team;
                place.Slot = static_cast<int32_t>(slot - starters.begin());
            }
        }

        away.push_back(std::move(place));
    }

    return away;
}

auto MCRoomEnd::OpensInPlace() -> bool
{
    return OpeningInPlace;
}

auto MCRoomEnd::SeatArrivals() -> void
{
    const std::shared_ptr<MCMultiPlayer> game = MultiPlayer();

    if (game != nullptr && game->IsHost == 0 && Next.has_value() && Next->In && !game->InMission &&
        GlobalLog() != nullptr && GlobalLog()->Room.Made())
    {
        GlobalLog()->Room.SeatArrivals();
    }
}

auto MCRoomEnd::StartQuestion() -> std::string
{
    const std::shared_ptr<MCMultiPlayer> game = MultiPlayer();

    if (game == nullptr || !game->IsHost || game->SessionManager == nullptr)
    {
        return {};
    }

    const auto& players = game->SessionManager->GetPlayers(nullptr);
    const auto onResults = [](const std::shared_ptr<MCFidpPlayer>& player)
    { return player != nullptr && OnResults(player->Id); };
    const std::string names =
        MCNamedInSentence(players, onResults, [](const std::shared_ptr<MCFidpPlayer>& player) { return player->Name; });

    if (names.empty())
    {
        return {};
    }

    return std::ranges::count_if(players, onResults) == 1
               ? std::vformat(StillOnResultsFormat, std::make_format_args(names, names))
               : std::vformat(StillOnResultsThemFormat, std::make_format_args(names));
}

auto MCRoomEnd::StartWithout() -> void
{
    const std::shared_ptr<MCMultiPlayer> game = MultiPlayer();

    if (game == nullptr || !game->IsHost || game->SessionManager == nullptr)
    {
        return;
    }

    MCSessionManager& manager = *game->SessionManager;

    for (const std::shared_ptr<MCFidpPlayer>& player : manager.GetPlayers(nullptr))
    {
        if (player != nullptr && OnResults(player->Id))
        {
            SDL_Log("Room end: the rematch starts without %s, still on the results", player->Name.c_str());
            SendRoomEnds(*game, MCHow::Started, player->Id);

            if (manager.DirectPlay != nullptr)
            {
                manager.DirectPlay->RemovePlayer(player->Id, LeaveWait);
            }
        }
    }
}

auto MCRoomEnd::OffersRematch() -> bool
{
    // Port-only (Redux HD): nothing follows a co-op campaign's last mission won but the ending.
    if (MCCoopSession::CampaignWon())
    {
        return false;
    }

    // Port-only (Redux HD; the workspace's SPEC-coop.md, "After the mission"): a co-op host's NEXT MISSION goes on in its
    // session, with its guests or none (one who dropped mid-mission comes back to the room there).
    if (OffersGoingOn())
    {
        return true;
    }

    const std::shared_ptr<MCMultiPlayer> game = MultiPlayer();
    // MCO's matches have none: MCO's own games quit after theirs. Port-only (Redux HD): an internet game's MCO players
    // come back to it through LET IN, its MCO room kept for the rematch (MCMcoSeats::KeepForRematch), so a host whose
    // other players are all MCO's has it too.
    // Port-only (the 0.8.6 trial's playtest): a co-op room's host goes on to the campaign's next mission alone too, its
    // guests who chose DONE coming back to their seats there (the playtest's host was left with DONE alone).
    return game != nullptr && game->IsHost && !LaunchedFromLobby && MatchRoom.has_value() && MatchRoom->Hosting &&
           MatchRoom->From != MCGames::Mco && !Ending.has_value() && !GoingOn.has_value() && !DoneWanted &&
           game->SessionManager->CurrentSession() != nullptr &&
           (!TakingGuests(*game).empty() || CoopMatch ||
            (MatchRoom->From == MCGames::Internet && MCMcoSeats::HoldsMcoPlayers()));
}

auto MCRoomEnd::WaitsForHost() -> bool
{
    const std::shared_ptr<MCMultiPlayer> game = MultiPlayer();
    // A launcher's co-op guest too: it had DONE alone, which ends its game, and the host's NEXT MISSION takes it along.
    // Not once DONE is pressed, the results still up for the host's save: the player is leaving.
    return game != nullptr && game->SessionManager != nullptr && !game->IsHost && !game->HostLeft &&
           !game->CoopHostGone && CoopMatch && !MCCoopSession::CampaignWon() && !DoneWanted && !DoneChosen &&
           game->SessionManager->CurrentSession() != nullptr && !WaitedHostName().empty();
}

auto MCRoomEnd::KeepsMcoMatch() -> bool
{
    const std::shared_ptr<MCMultiPlayer> game = MultiPlayer();
    return Way == MCRoomWay::SameSession && game != nullptr && game->SessionManager != nullptr &&
           game->SessionManager->CurrentSession() != nullptr &&
           std::ranges::any_of(game->SessionManager->OtherIds(), MCMcoSeats::CameByRelay);
}

auto MCRoomEnd::WaitedHostName() -> std::string
{
    const std::shared_ptr<MCMultiPlayer> game = MultiPlayer();
    return game != nullptr && game->SessionManager != nullptr && !game->IsHost
               ? FoundHostName(*game, false).value_or(std::string())
               : std::string();
}

auto MCRoomEnd::Rematch() -> void
{
    const std::shared_ptr<MCMultiPlayer> game = MultiPlayer();

    if (DoneWanted)
    {
        SDL_Log("Room end: REMATCH, ignored: this game chose DONE");
        return;
    }

    // Port-only (Redux HD; the workspace's SPEC-coop.md, "After the mission"): a co-op host's NEXT MISSION in the same
    // session.
    if (OffersGoingOn())
    {
        GoOn(*game);
        return;
    }

    // Port-only (Redux HD; SPEC-rematch.md): REMATCH for every player: the choice told; the results close into the room
    // once this game is in the room's next session (the host's begins it, its room opening once it's hosted).
    if (OffersRematchAll())
    {
        // A kept room's is said as this game's room opens (OpenNextRoom): said now, a host whose own opens a moment later
        // showed everyone the room again, and this game's match, not over yet, took it off its team.
        if (!RoomKept)
        {
            MCRematch::Choose(MCRematch::MCChoice::Rematch);
        }

        if (Next.has_value() && Next->In)
        {
            CloseIntoRoom();
            return;
        }

        if (game->IsHost)
        {
            BeginNext();
            return;
        }

        const Clock::time_point giveUp = Now() + MCLobbyUpdate::RejoinWait;

        if (Next.has_value())
        {
            Next->GiveUpAt = giveUp;
        }
        else
        {
            RematchWanted = giveUp;
        }

        return;
    }

    if (game == nullptr || !game->IsHost || LaunchedFromLobby || !MatchRoom.has_value() || !MatchRoom->Hosting ||
        Ending.has_value() || GoingOn.has_value() || Way.has_value())
    {
        SDL_Log("Room end: REMATCH, ignored: not the host of a room the menus opened, or one under way");
        return;
    }

    MatchRoom->Guests = TakingGuests(*game);

    // An internet game keeps its place on the service through the leave, to come back to with the same code.
    if (MatchRoom->From == MCGames::Internet)
    {
        const std::unique_ptr<MCInternetGame>& internet = game->SessionManager->Internet;
        MatchRoom->Place = internet != nullptr ? internet->Place() : std::nullopt;

        if (!MatchRoom->Place.has_value())
        {
            SDL_Log("Room end: REMATCH, ignored: the room's game isn't on the service");
            return;
        }

        internet->KeepPlace(true);
        // Port-only (Redux HD): its MCO room too, MCO's players waiting in it let into the rematch as into the match.
        MCMcoSeats::KeepForRematch();
    }

    std::vector<uint32_t> told;
    std::ranges::transform(MatchRoom->Guests, std::back_inserter(told), &MCLobbyUpdate::MCPlace::Id);
    SDL_Log("Room end: REMATCH: telling %zu guests, then hosting the room again", told.size());

    if (game->SessionManager->CurrentSession() != nullptr)
    {
        SendRoomEnds(*game, MCHow::Rematch);
    }

    Ending = MCEnding{.Told = std::move(told), .Until = Now() + LeaveWait};
}

auto MCRoomEnd::Rematching() -> bool
{
    // Port-only (SPEC-rematch.md): the step to the room's next session under the results leaves DONE to the player (a
    // host's waits for it in MCRoomEnd::Done, to hand the room on), but the host's own REMATCH waits on it as before.
    return (Ending.has_value() && (!Ending->UnderResults || MCRematch::Own() == MCRematch::MCChoice::Rematch)) ||
           RematchAfterMatch() || GoingOn.has_value();
}

auto MCRoomEnd::RoomsClose() -> void
{
    const std::shared_ptr<MCMultiPlayer> game = MultiPlayer();

    if (game == nullptr || game->SessionManager == nullptr)
    {
        return;
    }

    for (const std::shared_ptr<MCFidpPlayer>& player : game->SessionManager->GetPlayers(nullptr))
    {
        if (player != nullptr)
        {
            player->SeatsInPlace = false;
            player->RoomClosed = true;
        }
    }
}

auto MCRoomEnd::RoomOpenedBy(uint32_t playerId) -> void
{
    if (GoingOn.has_value() && std::erase(GoingOn->Told, playerId) != 0)
    {
        SDL_Log("Room end: player %u's room is open again in the session", playerId);
    }

    // A guest whose room opened after its host's (it was still on its results) lost the seats it was told meanwhile, and
    // its team and the mission with them: everyone is shown the room again (MCRoomModel::WatchRoom), as for a guest shown
    // it before its game was up. Without a team its planning had no drop slots.
    const bool late = std::erase(LateBack, playerId) != 0;

    if (late && GlobalLog() != nullptr)
    {
        SDL_Log("Room end: player %u's room opened after this one: shown the room again", playerId);
        GlobalLog()->Room.ShownReady.erase(playerId);
    }

    // Whatever was played before: a match's results drop the seats they're told as a co-op mission's do.
    MCCoopSession::TellSeatsAgain(playerId);
}

auto MCRoomEnd::LeaveToGames() -> void
{
    // Port-only (the personal build): a LAN game's room (the session screen; the ready room's) goes back to the games.
    // The modem and serial screens (shown only without a network) go back to the connection screen, as in the original.
    // Port-only (SPEC-menus.md's stage 3): the remade LAN screen's own way back is its kind's (logistics/MCGamesScreen).
    const MCNetProtocol connection = MultiPlayer()->SessionManager->CurrentConnection;
    const MCScreenFlow::MCScreenId top = MCMenuScreens::Top();
    const bool fromRoom = top == MCMenuScreens::Room();
    const bool fromLanGame = (fromRoom || top == MCMenuScreens::ReadyRoom()) &&
                             (connection == MCNetProtocol::TcpIp || connection == MCNetProtocol::Ipx);
    // Port (Redux HD): an internet game's room goes back to the INTERNET screen; MCO's match's to its MCO room there.
    const bool fromMcoGame = fromRoom && GamesOf() == MCGames::Mco;
    const bool fromInternetGame = fromRoom && (MultiPlayer()->SessionManager->Internet != nullptr || fromMcoGame);
    // Original behaviour (OB-167): the same timer is removed twice (team 2's is left).
    GlobalLog()->Room.StopBoxTimers();

    // Port-only (SPEC-menus.md, "In the room"): a host's goodbye to its room goes behind its way out (network/MCRoomEnd.h's
    // CloseRoom), which leaves the session at once: the leave below then finds none to leave.
    if (fromRoom)
    {
        CloseRoom();
    }

    MultiPlayer()->LeaveSession();
    MCCoopSession::LetGo();
    // Port-only (SPEC-rematch.md): what the room left goes with it, as on every way back to the games (ShowGames), or the
    // next room would take itself for that match's.
    ForgetRoom();

    GlobalLog()->ResetPlayerLights();

    // The room's own timer.
    if (fromRoom)
    {
        GlobalLog()->Room.StopTick();
    }

    if (fromMcoGame && MCMcoRooms::Available())
    {
        MCMcoRooms::Now().GameEnded();
    }

    // The room hides as the games show (MCLogistics::NoteTop).
    if (fromInternetGame)
    {
        ShowInternetScreen();
        return;
    }

    if (fromLanGame)
    {
        // The games found again, the names as typed.
        DoTheTcpThang();
        return;
    }

    // Port-only (stage 7): the remade MULTIPLAYER (the modem's and serial's screens aren't made), shown at once: the way
    // to it runs in a change's dark work.
    MCMainMenuScreens::ShowNow(MCMainPanel::Multiplayer);
}

auto MCRoomEnd::LeaveForLauncher() -> void
{
    KillTheGame();
}

auto MCRoomEnd::Leave(std::string line) -> void
{
    // Port-only (SPEC-menus.md's stage 2): the way out through the flow, with the one fade; (SPEC-menus.md, "In the
    // room") a host's goodbye to its guests goes behind it, nothing waiting for it (LeaveToGames).
    MCScreenFlow::Change("room back",
                         [line = std::move(line)]
                         {
                             const MCNetProtocol connection = MultiPlayer()->SessionManager->CurrentConnection;

                             if (connection == MCNetProtocol::TcpIp || connection == MCNetProtocol::Ipx)
                             {
                                 LeaveToGames();
                             }
                             else
                             {
                                 Cancel();
                             }

                             if (!line.empty())
                             {
                                 ShowMenuMessage(line);
                             }
                         });
}

auto MCRoomEnd::PlaceReturning(MCRoomModel& room) -> void
{
    if (Returning.has_value())
    {
        room.PlaceReturning(*Returning);
    }
}

auto MCRoomEnd::LeftSlot(uint32_t playerId, int8_t team, size_t slot) -> void
{
    if (!Returning.has_value() || !MatchRoom.has_value())
    {
        return;
    }

    const auto starters = team == MCRoomModel::Team1 ? &MCRoomPicks::Team1 : &MCRoomPicks::Team2;
    const uint32_t starter = (MatchRoom->Picks.*starters)[slot];

    if (starter != MCRoomModel::NoPlayer && MCRematch::AtStart(playerId) == starter)
    {
        ((*Returning).*starters)[slot] = starter;
    }
}

auto MCRoomEnd::TakesOnAfterMatch() -> bool
{
    if (Way.has_value())
    {
        return true;
    }

    // Port-only (Redux HD; the workspace's SPEC-coop.md, "After the mission"): a launcher's co-op mission's results go on
    // to the room at the host's NEXT MISSION; its DONE ends the game at them, as a launcher's match's results do.
    const std::shared_ptr<MCMultiPlayer> game = MultiPlayer();
    return game != nullptr && game->InMission &&
           ((!LaunchedFromLobby && MatchRoom.has_value() && MatchRoom->From != MCGames::None) ||
            (LauncherCoop() && !DoneChosen));
}

auto MCRoomEnd::RematchAfterMatch() -> bool
{
    return Way.has_value() && Way != MCRoomWay::Games;
}

auto MCRoomEnd::AfterMatch() -> bool
{
    if (const std::optional<MCRoomWay> way = std::exchange(Way, std::nullopt); way.has_value())
    {
        switch (*way)
        {
            case MCRoomWay::Games:
            {
                const MCBackToGames back = std::exchange(ToGames, {});
                ShowGames(back.Games, back.Line);
                return true;
            }
            case MCRoomWay::SameSession:
            {
                const MCGames from = MatchRoom.has_value() ? MatchRoom->From : MCGames::None;
                MatchRoom.reset();

                if (OpenRoomInSession())
                {
                    return true;
                }

                // The session gone meanwhile: a game from the menus goes back to its games, told so; a launcher's ends.
                if (LaunchedFromLobby || from == MCGames::None)
                {
                    return false;
                }

                NotReopened(from);
                return true;
            }
            case MCRoomWay::NextSession:
            {
                OpenNextRoom();
                return true;
            }
            case MCRoomWay::HostAgain:
            {
                HostAgain();
                return true;
            }
            case MCRoomWay::JoinAgain:
            {
                JoinAgain();
                return true;
            }
        }
    }

    const std::shared_ptr<MCMultiPlayer> game = MultiPlayer();
    const MCGames from = MatchRoom.has_value() ? MatchRoom->From : MCGames::None;
    MatchRoom.reset();

    if (game == nullptr || !game->InMission || LaunchedFromLobby || from == MCGames::None)
    {
        return false;
    }

    // Port-only (SPEC-rematch.md): DONE from the room's next session: left as a room is (a host's handed on).
    if (Next.has_value() && Next->In && game->SessionManager->CurrentSession() != nullptr)
    {
        SDL_Log("Room end: leaving the room's next session");
        game->LeaveSession();
    }

    // DONE: the session left (an internet game's place on the service with it), the games again.
    SDL_Log("Room end: the match is over; back to the games");
    MCGameContext::Current().SetMultiPlayer(nullptr);
    ShowGames(from, {});
    return true;
}

auto MCRoomEnd::Frame() -> void
{
    if (Reopening.has_value())
    {
        TendReopening();
    }

    // Port-only (Redux HD): a REMOVE waiting for its player's game to come back after a takeover.
    MCRemove::Frame();

    // Port-only (Redux HD; the workspace's SPEC-coop.md, "After the mission"): a co-op guest told its launcher's host
    // goes on: its results close into its room in the same session once they're up; the host's close once its guests'
    // rooms are open again.
    if (GoOnHeard && AtResults())
    {
        SDL_Log("Room end: the results close into the co-op room in the same session");
        GoOnHeard = false;
        Ask(MCRoomWay::SameSession);
    }

    if (GoingOn.has_value())
    {
        TendGoingOn();
    }

    // A guest's host's REMATCH: its results close, leaving the session first, then it joins the room again
    // (AfterMatch); told in the room, it joins straight away; in battle, its results come first.
    if (const std::shared_ptr<MCMultiPlayer> guest = MultiPlayer(); RejoinHeard && guest != nullptr)
    {
        if (AtResults())
        {
            RejoinHeard = false;

            if (Choose(MCRoomWay::JoinAgain))
            {
                guest->LeaveSession();
                Mission()->AskToGoOn();
            }
        }
        else if (!guest->InMission && !guest->PrepareScenarioReceived && GlobalLog() != nullptr)
        {
            RejoinHeard = false;
            JoinAgain();
        }
    }

    // Port-only (Redux HD; SPEC-rematch.md): the room's next session under the results.
    if (const std::shared_ptr<MCMultiPlayer> game = MultiPlayer(); game != nullptr && game->SessionManager != nullptr)
    {
        // The host begins it as its results show, or at the first REMATCH; its internet game back in its place first.
        if (NextDue(*game))
        {
            BeginNext();
        }

        if (Next.has_value() && Next->Hosting && Next->Reopening)
        {
            TendNextReopening();
        }

        // A guest told leaves the battle's session once its results are up, then tries the next until it's in.
        if (Next.has_value() && !Next->Hosting && FollowHeard && AtResults())
        {
            SDL_Log("Room end: leaving the battle's session to follow the room's next");
            FollowHeard = false;
            game->LeaveSession();
            game->InMission = true;
            Next->Since = Now();
            Next->NextTry = Next->Since;
        }
        else if (Next.has_value() && !Next->Hosting && !FollowHeard && !Next->In && AtResults())
        {
            TryFollow();
        }

        // A kept room's session takes joins again as its match ends, whoever hosts it by then. Not in a match: START forgets
        // the next session as it closes this one.
        if (const std::shared_ptr<MCFidpSession> session = game->SessionManager->CurrentSession();
            RoomKept && MCRoomEnd::InNextSession() && game->IsHost && session != nullptr &&
            game->SessionManager->Started(*session))
        {
            game->SessionManager->ReopenSession();
        }

        // A REMATCH whose host never said it hosts the next session. Not once the room is this game's to host, which begins
        // it itself, maybe after a slow game is back (BeginNext).
        if (RematchWanted.has_value() && !game->IsHost && !Next.has_value() &&
            Now() >= *RematchWanted + NextHostsWait(*game) && AtResults())
        {
            CouldntReach();
        }

        // A guest's room seats who has come back from their results at once, in their places from the match; the room
        // says who is back, or has rejoined (who left, the host's line says).
        if (Next.has_value() && Next->In && !game->InMission && GlobalLog() != nullptr)
        {
            MCRoomEnd::SeatArrivals();
            SayWhoIsBack(*game);
        }

        // A follower's choice told again once its host has numbered it, its results up or its room open.
        if (Next.has_value() && Next->In && Next->TellWhenNumbered && game->SessionManager->HasPlayerNumber)
        {
            Next->TellWhenNumbered = false;
            MCRematch::TellAgain();
        }

        // A DONE that waited: the host's step over (the room's next session hosted, someone in it to take it, or neither),
        // or the session with its new host: the results close, handing the room on (AfterMatch).
        if (DoneWanted.has_value() && !HandingOnWaits() && AtResults())
        {
            SDL_Log("Room end: DONE, nothing more to wait for");
            DoneWanted.reset();
            Mission()->AskToGoOn();
        }
    }

    if (!Ending.has_value())
    {
        return;
    }

    const std::shared_ptr<MCMultiPlayer> game = MultiPlayer();
    const bool left =
        game == nullptr || std::ranges::none_of(Ending->Told, [&game](uint32_t id)
                                                { return game->SessionManager->GetPlayer(id) != nullptr; });

    if (!left && Now() < Ending->Until)
    {
        return;
    }

    if (!left)
    {
        SDL_Log("Room end: not waiting longer for every guest to leave");
    }

    const bool underResults = Ending->UnderResults;
    Ending.reset();

    if (game == nullptr)
    {
        return;
    }

    // Port-only (SPEC-rematch.md): the room's next session, hosted under the results.
    if (underResults)
    {
        HostNext();
        return;
    }

    // The rematch: the results close, and the room is hosted again (AfterMatch, once the menus are back); with them gone
    // already, at once. At the results the mission has no menus (it dropped them as the scenario loaded): asking for them
    // first dropped the rematch there, the room never hosted again.
    Ask(MCRoomWay::HostAgain);
}

auto MCRoomEnd::SetClock(std::function<Clock::time_point()> clock) -> void
{
    TestClock = std::move(clock);
}

auto MCRoomEnd::SetMatchPicks(const MCRoomPicks& picks) -> void
{
    if (MatchRoom.has_value())
    {
        MatchRoom->Picks = picks;
    }
}
