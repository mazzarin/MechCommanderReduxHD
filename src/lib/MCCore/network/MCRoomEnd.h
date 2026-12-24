#pragma once

// Port-only (Redux HD): where a game the menus took to its room goes when the room or its match ends
// (SPEC-in-game-lobby.md's "LAN and INTERNET alike"): back to the games screen it came from (the LAN games, or INTERNET
// CONNECTION), never the main menu.
//
// - The room ends under a guest (its host's game gone, whatever the cause, and nobody took over): back to the games,
//   saying why: "Bob closed the game." when the host said so as it left (its LEAVE tells the guests whose builds take
//   it, MCMatchRule::Rematch, with MCMPMessageType::RoomEnds, and goes at once, its session kept apart a moment until
//   they have left: MCSessionManager::LeaveAfterGoodbye), else "Lost the connection to Bob's game.". A match ended so
//   goes back to the games once its scenario has ended.
// - At the match's results the battle is over: a session lost there leaves the results up, and DONE goes back to the
//   games.
// - REMATCH: the host's results give it beside DONE when a guest still there takes it (its build has
//   MCMatchRule::Rematch). It tells the room (RoomEnds), waits a moment for its guests to leave, and hosts the same room
//   again, a new session as each battle's is (SPEC-in-game-lobby.md's "No link outlives its battle"): its name, size
//   and port, or an internet game's code (its place on the service kept through the leave, MCInternetGame::KeepPlace),
//   and the picks the match started with: the mission, the points, the tech bases, the match options, and each player's
//   team and slot by its number at START (MCRematch::AtStart), taken again as it returns. The room keeps its guests'
//   places for a while, as it does for guests away updating (network/MCLobbyUpdate.h). Each guest's results close, and its
//   game joins the room again as a guest whose host restarts into an update does; one that doesn't come back is said over
//   the games.
// - Port-only (Redux HD; SPEC-rematch.md): REMATCH for every player, between builds with MCMatchFeature::RematchAll
//   (network/MCRematch.h keeps the choices). The host's game hosts the room's next session under its results, as they
//   show when every guest's build takes it, else at the first REMATCH: it tells the room (RoomEnds, Rematch), waits for
//   its guests to leave the battle's session (LeaveWait at most) and hosts the next on its port, or an internet game back
//   in its place on the service. Each guest whose build and its host's take it follows underneath, its results up,
//   joining the next session by the host's address or code until it's in. A game on its results sits in the next
//   session without its room; its REMATCH closes the results into the room, opened on the session it's in (the host's
//   with the match's picks), its DONE leaves it (the host's handing it on). An older guest is told as before: its
//   results close and it rejoins through its games list.
// - A launcher's game (-host, -join) keeps the original's way: its room is the launcher's (the original's message,
//   whose OK ends the game; the game ends after the results), and it has no REMATCH. Its host's LEAVE tells its guests
//   as the menus' does, and the game ends once they have left (RunGame waits for it, the window gone).
// - Port-only (Redux HD; the workspace's SPEC-coop.md, "After the mission"): a launcher's co-op campaign goes on in the
//   launcher's session, which can't be left and hosted again. Its host's results offer NEXT MISSION (REPLAY MISSION
//   after a loss), and neither the host's nor a guest's close by themselves. NEXT MISSION tells the guests (RoomEnds,
//   GoesOn); each closes its results into its room in the session, and the host's close once every guest's room is
//   open again (or it left), ReturnWait at most: its room opens again in the session, which takes joins again (a guest
//   who dropped mid-mission comes back by its launcher), at the campaign's mission, every player seated again by key.
//   DONE, and LEAVE in the room, end a launcher's game as before. A co-op host from the menus goes on so too, alone or
//   with guests whose games all follow (GoesOnInSession): every one's from the menus since 0.9.3, and an MCO player's
//   let in, whose launcher's can't join a room hosted again; its MCO match stays open for them (KeepsMcoMatch), so
//   MCO's other players wait for LET IN until it's over. With an earlier build's guest the room is hosted again.

class MCRoomModel;
struct MCRoomPicks;

namespace MCRoomEnd
{
    /// <summary>The games screen a game's room was reached from.</summary>
    enum class MCGames : uint8_t
    {
        /// <summary>None of the menus' (a launcher's game, a modem or serial game): the original's way.</summary>
        None,
        Lan,
        Internet,
        /// <summary>
        /// MechCommander Online's match (SPEC-mco-rooms.md), joined from its room in INTERNET's list: back to that
        /// room, which MCO keeps (network/MCMcoRooms).
        /// </summary>
        Mco,
    };

    /// <summary>What a host's MCMPMessageType::RoomEnds says (its value).</summary>
    enum class MCHow : int32_t
    {
        /// <summary>The host closes its room (its LEAVE).</summary>
        Closed = 0,
        /// <summary>The host hosts its room again for a rematch (REMATCH at the results): its guests join it again.</summary>
        Rematch = 1,
        /// <summary>
        /// Port-only (Redux HD; SPEC-mco-hosting.md's "REMOVE"): to one guest, the host removed its player: it leaves,
        /// saying who removed it. An earlier build ignores it, and its link closes a moment later.
        /// </summary>
        Removed = 2,
        /// <summary>
        /// Port-only (Redux HD; SPEC-rematch.md): to a game still on its results in the room's next session, the host's
        /// START: the rematch has started without it. It leaves the session, its REMATCH gone.
        /// </summary>
        Started = 3,
        /// <summary>
        /// Port-only (Redux HD; the workspace's SPEC-coop.md, "After the mission"): a co-op host's NEXT MISSION, a
        /// launcher's or one's from the menus whose guests can all stay: the room goes on in the same session; each guest's
        /// results close into its room there. An earlier build's game from the menus ignores it.
        /// </summary>
        GoesOn = 4,
        /// <summary>
        /// Port-only (Redux HD; SPEC-mco-hosting.md's "Handing the room to an MCO player and back"): the host handed its
        /// MCO room to an MCO player: each guest leaves into that room (its seat there kept: MCMcoSeats::HostSaidHandedOn),
        /// saying so. Sent only to a build with MCMatchFeature::McoHandOn; an earlier one is told Closed.
        /// </summary>
        ToMco = 5,
    };

    /// <summary>
    /// How long a host that told its guests the room ends waits at most for them to leave, so the word reaches them
    /// before its links close (a guest's game busy a moment takes it late): its REMATCH at the results, and its LEAVE's
    /// goodbye, kept apart from the screens (MCSessionManager::LeaveAfterGoodbye).
    /// </summary>
    inline constexpr std::chrono::milliseconds LeaveWait{2000};

    /// <summary>
    /// Port-only (Redux HD; the workspace's SPEC-coop.md, "After the mission"): how long a launcher's co-op host, its
    /// NEXT MISSION told, waits at most on its results for its guests' rooms to open again in the session (each guest's
    /// results closing and its way back), so that its room's mission and seats reach every game in its room.
    /// </summary>
    inline constexpr std::chrono::seconds ReturnWait{15};

    /// <summary>
    /// Port-only (Redux HD): a room left for good: its match, its next session, its choices, what its host said and the
    /// places it kept are forgotten together. Not one whose host restarts, until it's known not to come back
    /// (network/MCLobbyUpdate.h).
    /// </summary>
    void ForgetRoom();

    /// <summary>
    /// Port-only (Redux HD): whether a room before left anything of itself here, which the next would take for its own:
    /// asked at its door (MCGameJoin::Begin).
    /// </summary>
    bool LeftBehind();

    /// <summary>The games screen this game's room was reached from, as the room stands now.</summary>
    MCGames GamesOf();

    /// <summary>
    /// Shows <paramref name="games"/> (the LAN games, or INTERNET CONNECTION), a multiplayer game made for it if there is
    /// none, and says <paramref name="line"/> over it (nothing when empty); <paramref name="then"/> runs once they show
    /// (the change of screen's work).
    /// </summary>
    void ShowGames(MCGames games, std::string_view line, std::function<void()> then = {});

    /// <summary>
    /// Port-only (SPEC-menus.md, "In the room"): the host's LEAVE from its room, as it goes (logistics/MCConnectMenu.h's
    /// LeaveToGames, a launcher's <see cref="LeaveLauncherGame"/>): with guests whose builds take its word, it tells
    /// them the room closes and leaves the session at once, the goodbye kept apart until they have left
    /// (<see cref="LeaveWait"/> at most: MCSessionManager::LeaveAfterGoodbye). Nothing on the host's screen waits for it.
    /// </summary>
    /// <returns>Whether it said goodbye (the session left); false: none to tell, or the room handed on, the leave the caller's.</returns>
    bool CloseRoom();

    /// <summary>
    /// Port-only (Redux HD; SPEC-mco-hosting.md's "Handing the room to an MCO player and back"): the host's MCO room is
    /// the MCO player <paramref name="host"/>'s now: the game ends on our side without a rollover, each guest told
    /// (<see cref="MCHow::ToMco"/>), its goodbye behind it (<see cref="LeaveWait"/> at most), and INTERNET shows that
    /// room, saying "CLANNER is now the host.".
    /// </summary>
    /// <returns>Whether it ended (false: this game hosts no room the menus opened).</returns>
    bool HandToMco(std::string_view host);

    /// <summary>
    /// Port-only (SPEC-menus.md, "In the room"): a launcher's LEAVE ("Leave the game?" answered): the host's goodbye
    /// (<see cref="CloseRoom"/>), then the game ends; RunGame waits for the goodbye with the window gone
    /// (<see cref="FinishGoodbye"/>).
    /// </summary>
    [[noreturn]] void LeaveLauncherGame();

    /// <summary>
    /// Port-only (Redux HD; SPEC-mco-hosting.md's "Our network in an MCO host's battles"): MCO's launcher's game, its
    /// battle over and hosted on our games service too, leaves its session with a goodbye, as a launcher's LEAVE does:
    /// its guests over our links read that it ends (none takes it over) before the game ends (<see cref="FinishGoodbye"/>).
    /// Nothing for any other game.
    /// </summary>
    void EndMcoBattle();

    /// <summary>
    /// Port-only (SPEC-menus.md, "In the room"): the game's end (RunGame) with a host's goodbye under way (a launcher's
    /// LEAVE, or a LEAVE just before quitting): the window goes, then the process waits for the goodbye
    /// (MCSessionManager::FinishGoodbye; an internet game's leaving up to <paramref name="internetWait"/>), nothing on
    /// the screen waiting for it. Nothing happens without one.
    /// </summary>
    void FinishGoodbye(std::chrono::milliseconds internetWait);

    /// <summary>The host tells player <paramref name="playerId"/> it removed it (MCHow::Removed).</summary>
    void TellRemoved(uint32_t playerId);

    /// <summary>
    /// The host's MCMPMessageType::RoomEnds from player <paramref name="fromId"/>, saying <paramref name="how"/>.
    /// </summary>
    /// <returns>Whether the room ends here now (the host closed it): the game leaves as it does when the session is lost.</returns>
    bool HostSaid(uint32_t fromId, int32_t how);

    /// <summary>
    /// The session is lost under this game (DPSYS_SESSIONLOST, or its host's word): at the results it leaves the session
    /// and the results stay; in a game the menus took to its room, back to its games screen, saying why (after the
    /// scenario's end, in a match).
    /// </summary>
    /// <returns>Whether it took it; false: the original's way (the main menu and its message).</returns>
    bool SessionLost();

    /// <summary>
    /// Port-only (Redux HD): the host's game, its player <paramref name="name"/> (none unknown), has left, and this one's
    /// session goes with it, taken a moment later (TakeHeldSessionLoss): its end names that host, though the session is
    /// another's by then.
    /// </summary>
    void HostLeft(std::optional<std::string> name);

    /// <summary>
    /// Port-only (SPEC-menus.md's stage 2): what a guest says as its room ends under it ("Bob closed the game.", or
    /// "Lost the connection to Bob's game."): for a launcher's guest, whose room is the stack's end, the original's
    /// message's text, its OK ending the game. Asked before <see cref="SessionLost"/>, which takes the host's word.
    /// </summary>
    std::string GuestLine();

    /// <summary>
    /// Port-only (Redux HD; the user's, 23 Dec: "Show it"): what a guest of an internet game reads, wherever it is, while its
    /// link to its host is gone and its game still tries to go on ("Reconnecting to BOB's game...", the name as typed, in
    /// UTF-8); empty otherwise, and on the results of a co-op mission that ended with its host's game. When is
    /// MCDirectPlay::HostLink's to say: the screens ask each frame. <paramref name="named"/> false: without his name, for a
    /// place too narrow for it.
    /// </summary>
    std::string ReconnectingLine(bool named = true);

    /// <summary>
    /// Port-only (Redux HD): what a host says over its games as it leaves a room whose place on the games service has gone
    /// while its connection was away: to another player's game, or for good (it can't tell which).
    /// </summary>
    inline constexpr std::string_view RoomTakenText = "The connection was lost for too long, so your room closed.";

    /// <summary>
    /// Leaves the room this game is in as its EXIT does, its screens' own cleared, and shows the games screen it came
    /// from, saying <paramref name="line"/> (a match's mission that wouldn't load: MCMultiPlayerHandlers' LeaveUnloadedMatch).
    /// </summary>
    /// <returns>Whether it left; false: not a room the menus opened, so the original's way is the caller's.</returns>
    bool LeaveRoomSaying(std::string_view line);

    /// <summary>What every game's chat says as a match whose other team has left goes back to its room.</summary>
    inline constexpr std::string_view NoOpponentsText = "There's nobody left on the other team.";

    /// <summary>
    /// Port-only (Redux HD): the host's match goes back from its planning to its room, in the same session, for every
    /// player (nobody is left on one of its teams, so it can't start): the session takes joins again, each guest's game is
    /// told to show the room (SwitchScreen, as any build takes it), and the host's picks stand. The chat says why.
    /// </summary>
    /// <returns>Whether it did; false: not a room the menus opened, or not its host's game.</returns>
    bool PlanningBackToRoom();

    /// <summary>
    /// The match starts (host and guest, as the match's state is published): the room it is played from, and the host's
    /// picks, which a rematch takes again.
    /// </summary>
    void MatchStarts();

    /// <summary>
    /// Whether the host's results offer REMATCH: a game the menus took to its room, the room's host, with a guest still in
    /// the session whose build takes it, or (Port-only, Redux HD) an internet game's MCO players to let in again
    /// (MCMcoSeats::HoldsMcoPlayers). Port-only (the workspace's SPEC-coop.md, "After the mission"): a launcher's co-op
    /// host's, its NEXT MISSION in the same session, with its guests or none; (the 0.8.6 trial's playtest) a co-op
    /// room's host's too, every guest gone or not: the campaign's next mission's room, where a guest who left comes back
    /// to their seat.
    /// </summary>
    bool OffersRematch();

    /// <summary>
    /// Port-only (the 0.8.6 trial's playtest): whether this game's results wait for its host's NEXT MISSION (REPLAY
    /// MISSION after a loss), which takes it on as it always did: a co-op room's guest's (a launcher's too), its host still
    /// in the session and the campaign not ended. The guest's own NEXT MISSION says it waits; its DONE leaves the room (a
    /// launcher's ends its game).
    /// </summary>
    bool WaitsForHost();
    /// <summary>
    /// Port-only (Redux HD; SPEC-mco-hosting.md's "LET IN and the match"): whether the host's MCO match stays open as its
    /// mission's results close: its room goes on in the session (<see cref="MCHow::GoesOn"/>) with an MCO player let in,
    /// whose relay the match's end closes.
    /// </summary>
    bool KeepsMcoMatch();
    /// <summary>The host this game's results wait for (<see cref="WaitsForHost"/>), its name as typed; empty with none.</summary>
    std::string WaitedHostName();

    /// <summary>
    /// Port-only (Redux HD; SPEC-rematch.md): whether this game's results offer REMATCH for every player: a match the
    /// menus took to its room (not MCO's, not a launcher's), whose host's build and this one's have
    /// MCMatchFeature::RematchAll, the rematch not started without it.
    /// </summary>
    bool OffersRematchAll();

    /// <summary>
    /// The results' REMATCH. Port-only (Redux HD; SPEC-rematch.md), for every player (<see cref="OffersRematchAll"/>):
    /// the choice told to everyone, and the results close into the room once this game is in the room's next session.
    /// Otherwise, the host's: the room is told, and once its guests have left (<see cref="LeaveWait"/> at most) the
    /// results close and the room is hosted again (<see cref="AfterMatch"/>). Port-only (the workspace's SPEC-coop.md,
    /// "After the mission"): a co-op host's NEXT MISSION in its session: its guests told (<see cref="MCHow::GoesOn"/>), and
    /// once each has its room open again (<see cref="RoomOpenedBy"/>) or has left, <see cref="ReturnWait"/> at most, the
    /// results close into the room in the same session.
    /// </summary>
    void Rematch();

    /// <summary>
    /// Port fix (Redux HD): the match leaves the room: every player's is closed until its game says it's open again
    /// (MCFidpPlayer::RoomClosed). At START, and as the battle starts, once what was on its way at START is in.
    /// </summary>
    void RoomsClose();

    /// <summary>
    /// Port-only (Redux HD; the workspace's SPEC-coop.md, "After the mission"), the host: guest
    /// <paramref name="playerId"/>'s room has opened (its MCMPMessageType::SeatsInPlace): a co-op host's NEXT
    /// MISSION waits for it no longer, and its game is told the campaign's seats again.
    /// </summary>
    void RoomOpenedBy(uint32_t playerId);

    /// <summary>
    /// Port-only (Redux HD): whether the match just played is a co-op mission, as it was at START: its results offer by it
    /// what follows, whatever the host picks meanwhile in the room opened again (the match options MCCoopIds::Played
    /// reads).
    /// </summary>
    bool PlayedCoop();

    /// <summary>
    /// Port-only (Redux HD): whether the room of the match last started stays open after it, its players in it: a LAN or
    /// internet room of the menus, no co-op, every game in it at START saying it keeps its room
    /// (MCMatchFeature::KeepsRoom). Every game answers alike, by the host's word just before START, until the next START,
    /// whoever leaves or takes the room over meanwhile.
    /// </summary>
    bool KeepsRoom();

    /// <summary>
    /// Port-only (Redux HD): the match is over: in a kept room (<see cref="KeepsRoom"/>) its session is the room's next one
    /// already (<see cref="InNextSession"/>), everyone in it as they were, a leave from then on handing it on.
    /// </summary>
    /// <returns>Whether this game stays: not in another room, nor once a rematch has started without it.</returns>
    bool StaysInRoom();

    /// <summary>
    /// Port-only (Redux HD): a player has left the room as well as the session: in a kept room, one of the match's who
    /// joined again before their old self was gone (a dropped line, given up only half a minute later) is that player from
    /// now on, their REMATCH and their place theirs again.
    /// </summary>
    void PlayerGone();

    /// <summary>
    /// Port-only (Redux HD): the match goes back from its planning to its room: nothing of it is left for the room, nor for
    /// what follows a match.
    /// </summary>
    void ForgetMatch();

    /// <summary>
    /// Port fix (Redux HD): DONE pressed on a match's results, which may wait a moment before they close (a co-op guest's,
    /// for its host's save). A co-op guest's, or a launcher's co-op game's, stands from then: its host's NEXT MISSION
    /// (<see cref="MCHow::GoesOn"/>, or <see cref="MCHow::Rematch"/> with an older guest in the room) no longer takes it
    /// along, one heard and not acted on yet included. Nobody is told.
    /// </summary>
    void DonePressed();

    /// <summary>
    /// Port-only (Redux HD; SPEC-rematch.md): the results' DONE in a match: in one offering REMATCH for every player, the
    /// choice told to everyone before this game leaves.
    /// </summary>
    /// <returns>
    /// Whether the results close now. A host's DONE while its step to the room's next session is under way waits for it,
    /// so that it hands the room on (<see cref="Frame"/> closes them).
    /// </returns>
    bool Done();

    /// <summary>
    /// Port-only (Redux HD; SPEC-rematch.md): whether this game is in its room's next session (hosted or followed),
    /// its results still up or its room open on it.
    /// </summary>
    bool InNextSession();

    /// <summary>
    /// Port-only (Redux HD; SPEC-rematch.md): what the results say at the end of their choices line: the rematch started
    /// without this game, or its room couldn't be reached or hosted; empty while REMATCH stands.
    /// </summary>
    std::string ResultsLine();

    /// <summary>
    /// Port-only (Redux HD; SPEC-rematch.md): whether player <paramref name="playerId"/> of the room's next session is one
    /// of the match's still on its results (its build chooses, and it hasn't chosen REMATCH): its game has no room open, so
    /// no room seats it until its REMATCH (its room's MCMPMessageType::SeatsInPlace).
    /// </summary>
    bool OnResults(uint32_t playerId);

    /// <summary>Port-only (SPEC-rematch.md): whether any player of the room's next session is still on its results.</summary>
    bool AnyOnResults();

    /// <summary>
    /// Port-only (SPEC-rematch.md): player <paramref name="playerId"/> leaves this game's session: one of the match's
    /// gone without REMATCH chose DONE, unless the room is moving to its next session (it's following).
    /// </summary>
    void PlayerLeft(uint32_t playerId);

    /// <summary>
    /// Port-only (SPEC-rematch.md): whether the host's room is opening on its match's next session, giving the room in
    /// place (MCRoomModel::Activate): no word to show it afresh, which would set up the rooms its guests have open there.
    /// </summary>
    bool OpensInPlace();

    /// <summary>
    /// Port-only (SPEC-rematch.md): a guest's room on its match's next session seats the players come into it at once
    /// (MCRoomModel::SeatArrivals), as their choices are heard and each frame, not on its tick: a host back from its
    /// results goes from its place there straight to its slot.
    /// </summary>
    void SeatArrivals();

    /// <summary>Port-only (SPEC-rematch.md): a place the room shows for a match's player not in it yet.</summary>
    struct MCAway
    {
        std::string Name;
        std::string Colour;
        /// <summary>Its team (1 or 2) and slot in the match's picks; team 0: none.</summary>
        int8_t Team = 0;
        int32_t Slot = 0;
        /// <summary>What the room says of it: *On results*, or *Rejoining* (chose REMATCH, not in the session yet).</summary>
        std::string Note;

        bool operator==(const MCAway&) const = default;
    };

    /// <summary>
    /// Port-only (SPEC-rematch.md): the match's players the room shows as away, in the match's order: those still on
    /// their results, and rematchers not in the next session yet. None outside a room opened on its next session.
    /// </summary>
    std::vector<MCAway> AwayPlaces();

    /// <summary>
    /// Port-only (SPEC-rematch.md): START's question while the match's players are still on their results ("Cal is still
    /// on the results. Start without Cal?"); empty when none is.
    /// </summary>
    std::string StartQuestion();

    /// <summary>
    /// Port-only (SPEC-rematch.md): START goes on without the players still on their results: each is told the rematch
    /// has started (RoomEnds, Started) and taken out of the session once it has had the word.
    /// </summary>
    void StartWithout();

    /// <summary>Whether a rematch is under way from the results (DONE then does nothing).</summary>
    bool Rematching();

    /// <summary>
    /// A room is shown again (MCRoomModel::ShowRoomAgain), or a newcomer seated in it (MCRoomModel::SeatNewcomer): a
    /// rematch's player who returned goes back to its team and slot, once each time it comes (<see cref="LeftSlot"/>). The
    /// host tells everyone; a guest's room shows it there too.
    /// </summary>
    void PlaceReturning(MCRoomModel& room);

    /// <summary>
    /// Port fix (Redux HD): player <paramref name="playerId"/> has left the room from slot <paramref name="slot"/> of team
    /// <paramref name="team"/> (MCRoomModel::Team1 or Team2): the slot is its own again if it had it at the match's START,
    /// so back before the next, it goes back to it (<see cref="PlaceReturning"/>). It did the first time alone.
    /// </summary>
    void LeftSlot(uint32_t playerId, int8_t team, size_t slot);

    /// <summary>
    /// Leaves the session (the room's way out, the original's CancelToConnect): from the LAN games back to the main menu,
    /// from a LAN game's room (or the ready room) back to the games, an internet game's room back to INTERNET.
    /// </summary>
    void LeaveToGames();

    /// <summary>Leaves the game for the multiplayer lobby that launched it (the original's CancelToMPlayer).</summary>
    void LeaveForLauncher();

    /// <summary>
    /// Port-only (the personal build): the room's EXIT outside a lobby's game: a LAN game's
    /// goes back to the games (<see cref="LeaveToGames"/>), a modem or serial game's to the main menu, as the original's.
    /// Port-only (SPEC-menus.md's stage 3): <paramref name="line"/>, when given, is said over the screen it goes back to.
    /// </summary>
    void Leave(std::string line = {});

    /// <summary>
    /// The match's scenario has ended (MCMission::EndScenario, logistics' main menu up): a game the menus took to its
    /// room goes back to its games screen, or its rematch's room (the host hosting it again, a guest joining it).
    /// </summary>
    /// <returns>
    /// Whether it took it; false: the original's way (a launcher's game ends). Port-only (the workspace's SPEC-coop.md,
    /// "After the mission"): a launcher's co-op game on its host's NEXT MISSION is taken to its room in the same session.
    /// </returns>
    bool AfterMatch();

    /// <summary>Whether <see cref="AfterMatch"/> would take the game on now (doing nothing).</summary>
    bool TakesOnAfterMatch();

    /// <summary>
    /// Whether <see cref="AfterMatch"/> takes the game to its rematch's room (the host hosting it again, a guest joining
    /// it), which plays the match's map again: its held art is kept (MCMission::KeepsHoldPastEnd).
    /// </summary>
    bool RematchAfterMatch();

    /// <summary>
    /// Each frame, in the menus and at the results: a host's wait for its guests to leave on its word, its internet
    /// game's way back to its place on the service, and a guest's leave on its host's REMATCH; port-only
    /// (SPEC-rematch.md): the room's next session hosted and followed, and a host's DONE once it can hand the room on.
    /// </summary>
    void Frame();

    /// <summary>Tests' hook: the waits go by <paramref name="clock"/> (none: the steady clock).</summary>
    void SetClock(std::function<std::chrono::steady_clock::time_point()> clock);

    /// <summary>
    /// Tests' hook: the match's <paramref name="picks"/>, as its room had them (a test's match starts with no room on the
    /// screen).
    /// </summary>
    void SetMatchPicks(const MCRoomPicks& picks);
}
