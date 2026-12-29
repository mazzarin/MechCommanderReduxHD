#pragma once

#include "linkup/MCFidpPlayer.h"
#include "logistics/MCGamesScreen.h"
#include "logistics/MCMainMenuModel.h"
#include "logistics/MCMainMenuScreen.h"
#include "logistics/MCMenuScreens.h"
#include "logistics/MCSaves.h"
#include "logistics/MCSoloMenu.h"

#include <RmlUi/Core/Element.h>

#include <chrono>

// The tests' way through the menus as a player goes, by presses on what they show. Apart from MCTestGuest.h, its network
// players, so a change to those doesn't compile the tests that only use the menus again (HdArtTests.cpp's 25,000 lines
// among them).

namespace MCTestGuest
{
    /// <summary>
    /// How long a test waits for the network's answers (<see cref="SettleUntil"/>): they come in real time, slower on a
    /// loaded machine.
    /// </summary>
    inline constexpr std::chrono::seconds AnswerWait{10};

    /// <summary>Runs one frame of a fifteenth of a second, giving the network a moment first.</summary>
    void Step();

    /// <summary>Runs frames for two seconds of game time, giving the network a moment each; the last frame's hash.</summary>
    uint32_t Settle();

    /// <summary>
    /// Runs frames until <paramref name="done"/> says so, for <paramref name="longest"/> at most; whether it did.
    /// </summary>
    bool SettleUntil(const std::function<bool()>& done, std::chrono::seconds longest = AnswerWait);

    /// <summary>The least a frame by the clock on the wall takes (<see cref="ClockFrame"/>).</summary>
    inline constexpr std::chrono::milliseconds LeastClockFrame{16};

    /// <summary>
    /// Runs a frame as long as the wall's clock has gone on since <paramref name="last"/>, <paramref name="speed"/> times
    /// over (the game's longest frame at most), and sets <paramref name="last"/> to now.
    /// </summary>
    void ClockFrame(std::chrono::steady_clock::time_point& last, float speed);

    /// <summary>The most <see cref="SettleAsPlayed"/> waits: longer than the game does for anything in its room.</summary>
    inline constexpr std::chrono::seconds PlayedWait{60};

    /// <summary>
    /// <see cref="SettleUntil"/> with the game's clock never ahead of the wall's, as in play: for what the game itself gives
    /// up on after some seconds of its clock, as a guest's word that it has the mission file. The tests' other frames, each
    /// a fifteenth of a second done in a few milliseconds, run those seconds out before a slow machine has read its files.
    /// </summary>
    bool SettleAsPlayed(const std::function<bool()>& done);

    /// <summary>The player of the session named <paramref name="name"/>, if one is.</summary>
    std::shared_ptr<MCFidpPlayer> PlayerNamed(std::string_view name);

    /// <summary>Whether the game's room shows player <paramref name="id"/>'s name (the room model's seats).</summary>
    bool RoomShows(uint32_t id);

    /// <summary>
    /// Whether the host's room shows guest <paramref name="id"/> and showed it the room with its game up: no showing
    /// again waits for its ping (which puts the room back on its chat).
    /// </summary>
    bool RoomShowsReady(uint32_t id);

    /// <summary>Whether <paramref name="screen"/> is the flow's top screen now (MCMenuScreens::Top).</summary>
    bool OnScreen(MCScreenFlow::MCScreenId screen);

    /// <summary>Whether this game is in a session.</summary>
    bool InSession();

    // ---- The remade games screens (SPEC-menus.md's stage 3: logistics/MCGamesScreen) ----

    /// <summary>INTERNET's or LAN's screen, once made.</summary>
    MCGuiHandle<MCGamesScreen> Games(MCGamesWhere where);

    /// <summary>
    /// Whether INTERNET's or LAN's screen shows (no 1998 screen shown over it), the change that showed it done with
    /// the input (it holds it while the screens fade).
    /// </summary>
    bool OnGames(MCGamesWhere where);

    bool OnLan();

    bool OnInternet();

    /// <summary>
    /// MULTIPLAYER (1998's MULTIPLAYER ACCESS, remade in the main menu's panel, stage 7) shown, nothing over it, the
    /// change that showed it over.
    /// </summary>
    bool OnAccess();

    /// <summary>Whether the room shows: the flow's top, the remade room (SPEC-menus.md's stage 4) shown.</summary>
    bool InRoom();

    /// <summary>The element <paramref name="id"/> in a remade screen's document; none while it isn't open.</summary>
    Rml::Element* ElementOf(const MCRmlScreen& screen, const char* id);

    /// <summary>
    /// The rows a screen's list shows (a games screen's <c>#list</c>'s, or the list <paramref name="id"/>'s), the
    /// template left out.
    /// </summary>
    std::vector<Rml::Element*> RowsOf(const MCRmlScreen& screen, const char* id = "list");

    /// <summary>The dialog's way back (CANCEL) pressed, and the game settled.</summary>
    void PressDialogCancel();

    /// <summary>
    /// A player's click on the middle of <paramref name="element"/> of a remade screen: SDL's mouse move, button down
    /// and up in the window's points (the menus' context is in its pixels), a frame after each; the left button, or
    /// <paramref name="mouseButton"/> (SDL's: the room's REMOVE is a right-click).
    /// </summary>
    void RealClickOn(Rml::Element& element, uint8_t mouseButton = SDL_BUTTON_LEFT);

    /// <summary>
    /// A player's click on the remade room's element <paramref name="id"/> ("begin", "leave", "update"), and the game
    /// settled: the room up to date first (its frame).
    /// </summary>
    void PressInRoom(const char* id);

    // ---- The remade main menu (SPEC-menus.md's stage 7: logistics/MCMainMenuScreen) ----

    /// <summary>The main menu's <paramref name="panel"/> (the menu, MULTIPLAYER), made.</summary>
    MCMainMenuScreen& Panel(MCMainPanel panel);

    /// <summary>A player's click on <paramref name="id"/> (a choice, a button) of the main menu's <paramref name="panel"/>.</summary>
    void ClickOn(MCMainPanel panel, const char* id);

    // ---- SOLO MISSIONS, a screen of its own (you, 6 Dec: logistics/MCSoloMenu) ----

    /// <summary>SOLO MISSIONS, made.</summary>
    MCSoloScreen& SoloScreen();

    /// <summary>Whether SOLO MISSIONS shows on the menus' layer's top, no change running.</summary>
    bool OnSolo();

    /// <summary>A player's click on SOLO MISSIONS' <paramref name="id"/> ("main", "back").</summary>
    void ClickSolo(const char* id);

    /// <summary>The source on SOLO MISSIONS' stepper <paramref name="name"/> shown (MechCommander Gold, a package's).</summary>
    void ChooseSolo(std::string_view name);

    /// <summary>MULTIPLAYER's INTERNET and LAN clicked.</summary>
    void PressInternet();

    void PressLan();

    /// <summary>The most players INTERNET's games are hosted for in the tests.</summary>
    inline constexpr int32_t HostedPlayers = 4;

    /// <summary>INTERNET's HOST GAME, then its window's HOST GAME for <see cref="HostedPlayers"/>: the room. The game's name.</summary>
    std::string HostFrom(MCGamesScreen& screen, bool isPublic = true);

    /// <summary>
    /// The LAN games as a player opens them: MULTIPLAYER (the network taken as there: the room tests play on the
    /// loopback), then its LAN.
    /// </summary>
    void OpenLan();

    /// <summary>Whether the main menu shows with nothing over it, the change that showed it over.</summary>
    bool OnMainMenu();

    /// <summary>A player's typing of <paramref name="text"/> into the remade screen's box that has the keys (SDL's text event).</summary>
    void RealType(std::string_view text);
    /// <summary>As <see cref="RealType"/>, without a frame after: more comes in the same one.</summary>
    void SendText(std::string_view text);

    /// <summary>The sentence the remade dialog shows; empty with none.</summary>
    std::string DialogText();

    /// <summary>The remade dialog's answer (OK) pressed, and the game settled.</summary>
    void PressDialogOk();

    /// <summary>
    /// From the LAN games, hosts a room where the session manager's connection says as <paramref name="player"/>: HOST
    /// GAME's window with the game's name and its most players, then HOST GAME: the room (the session screen) opens,
    /// with no frames run (as the 1998 screen's CREATE GAME, whose room the frames' hashes count from).
    /// </summary>
    void HostOnLan(std::string_view player, std::string_view gameName, int32_t maxPlayers);

    /// <summary>
    /// From the LAN games, hosts a room on <paramref name="address"/> as <paramref name="player"/>: HOST GAME's window
    /// with the game's name and its most players, then HOST GAME; the room (the session screen) opens.
    /// </summary>
    void HostFromLan(std::string_view address, std::string_view player, std::string_view gameName, int32_t maxPlayers);

    /// <summary>
    /// The LAN games, searching where the test's host holds its room on <paramref name="port"/>, as
    /// <paramref name="name"/>, once the list's reads (every two seconds) list it: the LAN games' screen.
    /// </summary>
    MCGamesScreen& ListOnLan(std::string_view port, std::string_view name);

    /// <summary>The LAN games' row <paramref name="row"/> picked and joined: the room (the session screen) opens.</summary>
    void JoinLanRow(MCGamesScreen& lan, int32_t row);

    /// <summary>
    /// From the LAN games, joins the room the test's host holds on <paramref name="port"/> as <paramref name="name"/>,
    /// as a player picking it from the list does: the room (the session screen) opens.
    /// </summary>
    void JoinFromLan(std::string_view port, std::string_view name);

    /// <summary>
    /// CAMPAIGNS opened from the main menu, package <paramref name="package"/>'s campaign in <paramref name="campaign"/>'s
    /// slot picked and its NEW CAMPAIGN pressed, as a player starts one (SPEC-campaigns.md: the data changed in place).
    /// </summary>
    void NewFromCampaigns(std::string_view package, MCSaves::MCCampaign campaign);
}
