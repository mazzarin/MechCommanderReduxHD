#include "stdafx.h"
#include "MCTest.h"
#include "MCFakeUpdaterBackend.h"
#include "MCInternetSpots.h"
#include "MCMenusPictures.h"
#include "MCTestGuest.h"
#include "MCTestLog.h"
#include "RemadeScreens.h"
#include "ScreenInput.h"
#include "TestGame.h"
#include "fakes/MCLoopbackTransport.h"
#include "gui/MCGuiEvent.h"
#include "gui/MCGuiPort.h"
#include "gui/MCGuiSystem.h"
#include "gui/MCScreenChange.h"
#include "gui/MCScreenFlow.h"
#include "iface/MCTacticalInterface.h"
#include "lib/MCFile.h"
#include "lib/MCRandomId.h"
#include "linkup/MCFidpGroup.h"
#include "linkup/MCFidpMessage.h"
#include "linkup/MCFidpPlayer.h"
#include "linkup/MCFidpSession.h"
#include "linkup/MCSessionManager.h"
#include "logistics/MCCampaignClassic.h"
#include "logistics/MCCampaignMenu.h"
#include "logistics/MCCoopSession.h"
#include "logistics/MCGamesScreen.h"
#include "logistics/MCLoadingMenu.h"
#include "logistics/MCLogChat.h"
#include "logistics/MCMainMenuScreen.h"
#include "logistics/MCMenuDialog.h"
#include "logistics/MCMenuScreens.h"
#include "logistics/MCRoomClassic.h"
#include "logistics/MCRoomScreen.h"
#include "logistics/MCSaves.h"
#include "MCPort.h"
#include "main/MCGameContext.h"
#include "main/MCGamePaths.h"
#include "main/MCGameSession.h"
#include "main/MCLogistics.h"
#include "mission/MCCoopIds.h"
#include "mission/MCMission.h"
#include "mission/MCMissionEnd.h"
#include "mission/MCResultsClassic.h"
#include "mission/MCResultsMenu.h"
#include "mission/MCScenario.h"
#include "network/MCCoopSeatMessages.h"
#include "network/MCInternetGame.h"
#include "network/MCGameDataHash.h"
#include "network/MCLobbyUpdate.h"
#include "network/MCMultiPlayer.h"
#include "network/MCRejoinNote.h"
#include "network/MCRematch.h"
#include "network/MCRemove.h"
#include "network/MCRoomEnd.h"
#include "object/MCForces.h"
#include "platform/MCDirectPlay.h"
#include "sprite/MCWeather.h"
#include "ui/MCMenusStyle.h"
#include "ui/MCRmlDialog.h"
#include "ui/MCRmlFlow.h"

#include <RmlUi/Core/ElementUtilities.h>
#include <thread>

// Port-only (Redux HD): where a game the menus took to its room goes when the room ends (network/MCRoomEnd.h): back to
// the games screen it came from, saying why. The game's side is the test game; the others' are the tests' players
// (tests/MCTestGuest.h) on the loopback. --shots saves each step's screen.

using namespace MCScreenInput;
using MCTestGuest::DialogText;
using MCTestGuest::Guest;
using MCTestGuest::Host;
using MCTestGuest::InSession;
using MCTestGuest::JoinFromLan;
using MCTestGuest::OnLan;
using MCTestGuest::OnScreen;
using MCTestGuest::PressDialogOk;
using MCTestGuest::SaysKeepsRoom;
using MCTestGuest::Settle;
using MCTestGuest::SettleUntil;
using MCTestGuest::Step;
using MCTestGuest::TeamsAre;

namespace
{
    /// <summary>From the LAN games, hosts a room on <paramref name="port"/> as COMMANDER: the room opens.</summary>
    void HostFromLan(std::string_view port)
    {
        MCTestGuest::HostFromLan(std::format("127.0.0.1:{}", port), "COMMANDER", "COMMANDER'S GAME", 4);
        Settle();
        REQUIRE(OnScreen(MCMenuScreens::Room()));
    }

    /// <summary>How the host leaves its remade room: LEAVE clicked, or Escape pressed.</summary>
    enum class MCLeaveBy
    {
        Click,
        Escape,
    };

    /// <summary>The most frames a change of screen runs here (its fades go by the clock, the frames milliseconds apart).</summary>
    constexpr int32_t MostChangeFrames = 300;

    /// <summary>
    /// The host leaves its remade room as a player does (<paramref name="by"/>), <paramref name="during"/> done as the
    /// screen begins to change, then the frames while it changes: how long from the press until the change was done.
    /// </summary>
    std::chrono::steady_clock::duration LeaveTheRoom(MCLeaveBy by, const std::function<void()>& during = {})
    {
        const MCGuiHandle<MCRoomScreen> room = RoomScreen();
        REQUIRE(room);
        REQUIRE(room->Shown());
        Step();
        const auto pressed = std::chrono::steady_clock::now();

        if (by == MCLeaveBy::Click)
        {
            Rml::Element* leave = MCTestGuest::ElementOf(*room, "leave");
            REQUIRE(leave != nullptr);
            MCTestGuest::RealClickOn(*leave);
        }
        else
        {
            RealKey(SDL_SCANCODE_ESCAPE);
        }

        Step();
        REQUIRE(MCScreenChange::Running());

        if (during != nullptr)
        {
            during();
        }

        for (int32_t frame = 0; frame < MostChangeFrames && MCScreenChange::Running(); frame++)
        {
            Step();
        }

        Step();
        return std::chrono::steady_clock::now() - pressed;
    }

    /// <summary>
    /// A LAN search at <paramref name="address"/>, the game's frames between its asks (a host's goodbye answers in them):
    /// whether a search for any room hears of one there, then whether one for open rooms, as the LAN games' is, lists it.
    /// </summary>
    std::pair<bool, bool> LanSearchHears(std::string_view address)
    {
        constexpr int32_t MostLooks = 30;
        MCDirectPlay searcher;
        REQUIRE(MCTestGuest::Connect(searcher, address) == DP_OK);
        DPSESSIONDESC2 desc{};
        desc.dwSize = sizeof(desc);
        desc.guidApplication = MultiPlayerAppGuid;
        const auto look = [&](uint32_t flags)
        {
            bool heard = false;
            searcher.EnumSessions(
                desc, 0,
                [&heard](const DPSESSIONDESC2& /*session*/, uint32_t found)
                {
                    heard = heard || (found & DPESC_TIMEDOUT) == 0;
                    return (found & DPESC_TIMEDOUT) == 0;
                },
                flags | MCENUMSESSIONS_NOWAIT);
            return heard;
        };

        bool heard = false;

        for (int32_t asked = 0; asked < MostLooks && !heard; asked++)
        {
            heard = look(0);
            Step();
        }

        return {heard, look(DPENUMSESSIONS_AVAILABLE)};
    }

    /// <summary>A clock the tests move on by hand: the room's end's waits, and the lobby updates' (a guest's rejoin).</summary>
    class ManualClock
    {
    public:
        ManualClock()
        {
            MCRoomEnd::SetClock([this] { return _Now; });
            MCLobbyUpdate::SetClock([this] { return _Now; });
        }

        ~ManualClock()
        {
            MCRoomEnd::SetClock(nullptr);
            MCLobbyUpdate::SetClock(nullptr);
        }

        ManualClock(const ManualClock&) = delete;
        ManualClock& operator=(const ManualClock&) = delete;

        void Advance(std::chrono::milliseconds by) { _Now += by; }

    private:
        std::chrono::steady_clock::time_point _Now = std::chrono::steady_clock::now();
    };
}

/// <summary>
/// A guest the LAN games took to its room, whose host's game goes (whatever the cause, nobody taking over): back to the
/// LAN games, never the main menu, saying why over them: the host's game lost ("Lost the connection to BOB's game."),
/// or closed by its host, who said so as it left ("BOB closed the game.").
/// </summary>
TEST_CASE_ISOLATED("game: a LAN guest whose room ends goes back to the LAN games, saying why")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    constexpr std::string_view Port = "28951";
    REQUIRE(MCTestGame::StartLogistics());
    MCTestGuest::OpenLan();

    // BOB's game goes without a word: its connection lost.
    auto bob = std::make_unique<Host>();
    REQUIRE(bob->Open(Port, "BOB", "BOB'S GAME"));
    JoinFromLan(Port, "ANN");
    bob->Close();
    bob.reset();
    REQUIRE(SettleUntil([] { return OnLan(); }));
    Settle();
    CHECK(!InSession());
    CHECK_EQ(DialogText(), std::string("Lost the connection to BOB's game."));
    SaveShot("room end 0 host lost", ScreenHash());
    PressDialogOk();
    Settle();
    CHECK(DialogText().empty());
    CHECK(OnLan());

    // BOB hosts again, and closes his room, saying so first: this game leaves on his word.
    Host again;
    REQUIRE(again.Open(Port, "BOB", "BOB'S GAME"));
    JoinFromLan(Port, "ANN");
    again.SendRoomEnds(MultiPlayer()->SessionManager->MyPlayerID, std::to_underlying(MCRoomEnd::MCHow::Closed));
    REQUIRE(SettleUntil([] { return !InSession(); }));
    Settle();
    CHECK(OnLan());
    CHECK_EQ(DialogText(), std::string("BOB closed the game."));
    SaveShot("room end 1 host closed", ScreenHash());
    again.Close();
}

/// <summary>
/// Port-only (SPEC-menus.md's stage 2): a launcher's guest, whose room is the stack's end, whose host closes the room
/// saying so: the game's last message says why ("BOB closed the game.", over the remade room), its OK ending the game
/// as the original's did.
/// </summary>
TEST_CASE_ISOLATED("game: a launcher's guest whose host closes the room says so as the game ends")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    constexpr std::string_view Port = "28958";
    Host bob;
    REQUIRE(bob.Open(Port, "BOB", "BOB'S GAME"));
    REQUIRE(MCTestGame::StartLobby(std::format("-join 127.0.0.1 -port {} -player ANN", Port)));
    REQUIRE(SettleUntil([] { return InSession() && OnScreen(MCMenuScreens::Room()); }));

    bob.SendRoomEnds(MultiPlayer()->SessionManager->MyPlayerID, std::to_underlying(MCRoomEnd::MCHow::Closed));
    REQUIRE(SettleUntil([] { return !InSession(); }));
    Settle();
    CHECK_EQ(DialogText(), std::string("BOB closed the game."));
    bob.Close();
}

/// <summary>
/// Port fix (Redux HD): a launcher's guest that loses its host in the battle, no remade screen up, reads the host's name
/// as typed. Red before: the line was made in capitals there, and the dialog wrote "Lost the connection to fox's game.".
/// </summary>
TEST_CASE_ISOLATED("game: a guest who loses its host in the battle reads the host's name as typed")
{
    REQUIRE(!MCRmlFlow::Showing());
    MCRoomEnd::HostLeft("Fox");
    CHECK_EQ(MCRmlDialogs::AsSentence(MCRoomEnd::GuestLine()), std::string("Lost the connection to Fox's game."));
    MCRoomEnd::ForgetRoom();
    CHECK_EQ(MCRmlDialogs::AsSentence(MCRoomEnd::GuestLine()), std::string("Lost the connection to the host's game."));
}

/// <summary>
/// A LAN guest whose host starts a mission its game can't load (a hostile host, or a start without the file check):
/// the guest leaves the room for the LAN games, saying so ("COULDN'T LOAD THE HOST'S MISSION."), where it went on into
/// the mech bay with nothing loaded and the scenario's start quit the game (an empty mission's name, a Fatal); and a
/// scenario's start with no mission loaded is refused, the guest staying in the room.
/// </summary>
TEST_CASE_ISOLATED("game: a LAN guest whose host starts a mission it can't load leaves the room, saying so")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    constexpr std::string_view Port = "28956";
    REQUIRE(MCTestGame::StartLogistics());
    MCTestGuest::OpenLan();
    Host bob;
    REQUIRE(bob.Open(Port, "BOB", "BOB'S GAME"));
    JoinFromLan(Port, "ANN");
    const uint32_t ann = MultiPlayer()->SessionManager->MyPlayerID;

    bob.SendPrepareScenario(ann);
    Settle();
    CHECK(InSession());
    CHECK(OnScreen(MCMenuScreens::Room()));
    CHECK(Scenario() == nullptr);

    // BOB puts ANN on the first team.
    bob.SendJoinTeam(ann, ann, 1, 0);
    Settle();

    {
        // The game logs the file it can't open as it refuses it.
        const MCTest::ExpectAssert unopened("campaign file NOT Valid", 1);
        bob.SendStart(ann, "NOSUCHMISSION");
        REQUIRE(SettleUntil([] { return !InSession(); }));
    }

    Settle();
    CHECK(OnLan());
    CHECK_EQ(DialogText(), std::string("Couldn't load the host's mission."));
    SaveShot("room end 2 mission unloaded", ScreenHash());
    bob.Close();
}

/// <summary>
/// Port-only (SPEC-menus.md, "In the room"): the host's LEAVE from a LAN room. A guest's game takes the room over
/// (MCDirectPlay::HasSuccessor): the host leaves at once, telling no one. Where no game can take it over (here the
/// host's leave set not to hand on), the host is on the LAN games as the change of screen ends, its session left, and its
/// goodbye goes behind it: the guests whose builds take its word are told the room closes, the session kept apart until
/// they have left on it, none losing its link first (an older build's guest is told nothing, and loses the session as
/// before). A guest who doesn't leave is waited for only a moment, and a room hosted again ends the goodbye at once.
/// </summary>
TEST_CASE_ISOLATED(
    "game: a LAN host's LEAVE goes at once to the LAN games, its goodbye kept until its guests have left")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    constexpr std::string_view RollingPort = "28955";
    constexpr std::string_view Port = "28952";
    const std::string address = std::format("127.0.0.1:{}", Port);
    REQUIRE(MCTestGame::StartLogistics());
    MCTestGuest::OpenLan();

    // A room another game can take over: LEAVE leaves it to them at once, the room told nothing.
    HostFromLan(RollingPort);
    Guest eve("EVE", MCMatchRule::Supported);
    REQUIRE(eve.Join(*MultiPlayer()->SessionManager->DirectPlay, std::format("127.0.0.1:{}", RollingPort)));
    REQUIRE(SettleUntil([&] { return MCTestGuest::RoomShows(eve.Id()); }));
    MCTestGuest::PressInRoom("leave");
    REQUIRE(SettleUntil([] { return OnLan(); }));
    CHECK(!InSession());
    CHECK(!MCSessionManager::SaysGoodbye());
    CHECK(eve.RoomEnds().empty());
    eve.Leave();

    // A room no game can take over.
    HostFromLan(Port);
    MCSessionManager& manager = *MultiPlayer()->SessionManager;
    Guest ann("ANN", MCMatchRule::Supported);
    Guest cal("CAL", MCMatchRule::Supported & ~MCMatchRule::Rematch);
    REQUIRE(ann.Join(*manager.DirectPlay, address));
    REQUIRE(cal.Join(*manager.DirectPlay, address));
    REQUIRE(SettleUntil([&] { return MCTestGuest::RoomShows(ann.Id()) && MCTestGuest::RoomShows(cal.Id()); }));
    manager.HandsOn = false;

    // LEAVE: the LAN games as the change of screen ends, nothing waiting for ANN. She's told, her link kept for her to
    // leave on the word (the word goes to everyone; CAL's older game ignores it, and isn't waited for).
    const std::chrono::steady_clock::duration took = LeaveTheRoom(MCLeaveBy::Click);
    CHECK(OnLan());
    CHECK(!InSession());
    CHECK(took < MCRoomEnd::LeaveWait);
    CHECK(MCSessionManager::SaysGoodbye());
    SaveShot("room end 3 left at once", ScreenHash());

    // Off the LAN's lists meanwhile: the room answers a search as shut to new players, and the LAN games ask for open
    // rooms only.
    const auto [answers, listed] = LanSearchHears(address);
    CHECK(answers);
    CHECK(!listed);
    REQUIRE(SettleUntil([&] { return !ann.RoomEnds().empty(); }));
    CHECK(ann.RoomEnds() == std::vector<int32_t>{std::to_underlying(MCRoomEnd::MCHow::Closed)});
    CHECK(!ann.Lost());
    CHECK(!cal.Lost());
    CHECK(MCSessionManager::SaysGoodbye());

    // She leaves on it: the goodbye ends, the host still on the LAN games, nothing said; CAL's session ends with it.
    ann.Leave();
    REQUIRE(SettleUntil([&] { return !MCSessionManager::SaysGoodbye(); }));
    CHECK(OnLan());
    CHECK(DialogText().empty());
    CHECK(SettleUntil([&] { return cal.Lost(); }));
    cal.Leave();

    // Hosted again with a guest who never leaves: the goodbye waits for him only a moment.
    HostFromLan(Port);
    Guest dan("DAN", MCMatchRule::Supported);
    REQUIRE(dan.Join(*MultiPlayer()->SessionManager->DirectPlay, address));
    REQUIRE(SettleUntil([&] { return MCTestGuest::RoomShows(dan.Id()); }));
    MultiPlayer()->SessionManager->HandsOn = false;
    LeaveTheRoom(MCLeaveBy::Click);
    CHECK(OnLan());
    REQUIRE(SettleUntil([&] { return !dan.RoomEnds().empty(); }));
    CHECK(SettleUntil([] { return !MCSessionManager::SaysGoodbye(); }));
    CHECK(SettleUntil([&] { return dan.Lost(); }));
    dan.Leave();

    // A room hosted again during a goodbye ends it first, its port the new room's.
    HostFromLan(Port);
    Guest eli("ELI", MCMatchRule::Supported);
    REQUIRE(eli.Join(*MultiPlayer()->SessionManager->DirectPlay, address));
    REQUIRE(SettleUntil([&] { return MCTestGuest::RoomShows(eli.Id()); }));
    MultiPlayer()->SessionManager->HandsOn = false;
    LeaveTheRoom(MCLeaveBy::Click);
    REQUIRE(MCSessionManager::SaysGoodbye());
    REQUIRE(SettleUntil([&] { return !eli.RoomEnds().empty(); }));
    HostFromLan(Port);
    CHECK(InSession());
    CHECK(!MCSessionManager::SaysGoodbye());
    CHECK(SettleUntil([&] { return eli.Lost(); }));
}

/// <summary>
/// Port-only (SPEC-menus.md, "In the room"): Escape in the host's remade room is its LEAVE, and goes at once too. The
/// room is gone as the change of screen ends, so nothing in it is left to press meanwhile: BEGIN PLANNING clicked and
/// Escape pressed again as the screen changes start no match and say no second goodbye.
/// </summary>
TEST_CASE_ISOLATED("game: a LAN host's Escape leaves its remade room at once, nothing in it left to press")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    constexpr std::string_view Port = "28959";
    constexpr std::string_view Mission = "ARENA";
    const std::string address = std::format("127.0.0.1:{}", Port);
    REQUIRE(MCTestGame::StartLogistics());
    MCTestGuest::OpenLan();
    HostFromLan(Port);
    MCSessionManager& manager = *MultiPlayer()->SessionManager;
    manager.HandsOn = false;
    const uint32_t sameData = MCMissionDataHash(GamePath(SavePath, Mission, ".mpk"));
    REQUIRE(sameData != 0);

    // ANN on team 2 with the mission's file: BEGIN PLANNING lit.
    Guest ann("ANN", MCMatchRule::Supported);
    REQUIRE(ann.Join(*manager.DirectPlay, address));
    REQUIRE(SettleUntil([&] { return MCTestGuest::RoomShows(ann.Id()) && ann.SessionScreens() == 1; }));
    REQUIRE(manager.AddPlayerToGroup(MultiPlayer()->AllPlayerGroupID, ann.Id()));
    ann.AnswerFiles(sameData);
    GlobalLog()->Room.AssignPlayer(manager.MyPlayerID, 1, 0, false);
    GlobalLog()->Room.AssignPlayer(ann.Id(), 2, 0, false);
    GlobalLog()->Room.LoadMission(Mission);
    REQUIRE(SettleUntil([&] { return ann.MissionsLoaded() == 1 && DialogText().empty(); }));
    Settle();
    const MCGuiHandle<MCRoomScreen> remade = RoomScreen();
    REQUIRE(remade);
    REQUIRE(remade->Seen().CanBegin);

    // Escape, then BEGIN PLANNING and Escape again as the screen changes: the LAN games, ANN told once, no match.
    Rml::Element* begin = MCTestGuest::ElementOf(*remade, "begin");
    REQUIRE(begin != nullptr);
    const std::chrono::steady_clock::duration took = LeaveTheRoom(MCLeaveBy::Escape,
                                                                  [begin]
                                                                  {
                                                                      MCTestGuest::RealClickOn(*begin);
                                                                      RealKey(SDL_SCANCODE_ESCAPE);
                                                                  });
    CHECK(OnLan());
    CHECK(!InSession());
    CHECK(took < MCRoomEnd::LeaveWait);
    CHECK(!remade->Shown());
    CHECK(!GlobalLog()->Question->IsShowing());
    CHECK(DialogText().empty());
    REQUIRE(SettleUntil([&] { return !ann.RoomEnds().empty(); }));
    Settle();
    CHECK(OnLan());
    CHECK(ann.RoomEnds() == std::vector<int32_t>{std::to_underlying(MCRoomEnd::MCHow::Closed)});
    CHECK(!ann.Lost());

    // She leaves on the word: the goodbye ends.
    ann.Leave();
    CHECK(SettleUntil([] { return !MCSessionManager::SaysGoodbye(); }));
    CHECK(OnLan());
}

/// <summary>
/// Port-only (SPEC-menus.md, "In the room"): the host's goodbye outlives its game. LEAVE, then straight on to the main
/// menu (Escape on the LAN games, then on MULTIPLAYER), which drops the multiplayer game: the goodbye goes on, the guest
/// told and her link kept until she leaves on the word, so her game says "Bob closed the game.", never a lost
/// connection.
/// </summary>
TEST_CASE_ISOLATED("game: a LAN host's goodbye goes on after its LEAVE and a way back to the main menu")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    constexpr std::string_view Port = "29853";
    REQUIRE(MCTestGame::StartLogistics());
    MCTestGuest::OpenLan();
    HostFromLan(Port);
    Guest ann("ANN", MCMatchRule::Supported);
    REQUIRE(ann.Join(*MultiPlayer()->SessionManager->DirectPlay, std::format("127.0.0.1:{}", Port)));
    REQUIRE(SettleUntil([&] { return MCTestGuest::RoomShows(ann.Id()); }));
    MultiPlayer()->SessionManager->HandsOn = false;

    // LEAVE, then Escape on the LAN games and on MULTIPLAYER: the main menu, the multiplayer game gone, the goodbye on.
    LeaveTheRoom(MCLeaveBy::Click);
    REQUIRE(OnLan());
    RealKey(SDL_SCANCODE_ESCAPE);
    REQUIRE(SettleUntil(MCTestGuest::OnAccess));
    RealKey(SDL_SCANCODE_ESCAPE);
    REQUIRE(SettleUntil(MCTestGuest::OnMainMenu));
    REQUIRE(MultiPlayer() == nullptr);
    CHECK(MCSessionManager::SaysGoodbye());

    // ANN is told, her link kept until she leaves on the word; then the goodbye ends.
    REQUIRE(SettleUntil([&] { return !ann.RoomEnds().empty(); }));
    CHECK(ann.RoomEnds() == std::vector<int32_t>{std::to_underlying(MCRoomEnd::MCHow::Closed)});
    CHECK(!ann.Lost());
    CHECK(MCSessionManager::SaysGoodbye());
    ann.Leave();
    CHECK(SettleUntil([] { return !MCSessionManager::GoodbyeLingers(); }));
    CHECK(MCTestGuest::OnMainMenu());
}

/// <summary>
/// Port-only (SPEC-menus.md, "In the room"): a launcher's host's LEAVE ("Leave the game?" answered LEAVE) tells its
/// guests the room closes and ends the game; the goodbye goes on apart, and the game's end waits for it (RunGame's
/// MCRoomEnd::FinishGoodbye, the window gone) until the guest has left on the word, its link kept until then, and no
/// longer: the game ends as she leaves, not when the goodbye's time is up.
/// </summary>
TEST_CASE_ISOLATED("game: a launcher host's LEAVE tells its guests the room closes, the game ending once they've left")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    constexpr std::string_view Port = "28973";
    REQUIRE(MCTestGame::StartLobby(std::format("-host -port {} -player BOB", Port)));
    REQUIRE(SettleUntil([] { return InSession() && OnScreen(MCMenuScreens::Room()); }));
    MCSessionManager& manager = *MultiPlayer()->SessionManager;
    Guest ann("ANN", MCMatchRule::Supported);
    REQUIRE(ann.Join(*manager.DirectPlay, std::format("127.0.0.1:{}", Port)));
    REQUIRE(SettleUntil([&] { return MCTestGuest::RoomShows(ann.Id()); }));
    manager.HandsOn = false;

    // A dialog the room opens with (a new key's question) answered first; then LEAVE asks, and LEAVE ends the game.
    while (GlobalLog()->Message->IsShowing())
    {
        GlobalLog()->Message->Deactivate(0);
        Step();
    }

    REQUIRE(MCScreenFlow::Back());
    Step();
    REQUIRE(MCRmlDialogs::Shown());
    REQUIRE(MCRmlDialogs::Dialog()->Said().Heading == MCMenuScreens::LeaveGameQuestion);
    std::optional<int32_t> quit;

    try
    {
        MCRmlDialogs::Dialog()->PressMain();
    }
    catch (const MCGameQuit& ended)
    {
        quit = ended.ExitCode;
    }

    CHECK(quit == std::optional<int32_t>(0));
    CHECK(!InSession());
    REQUIRE(MCSessionManager::SaysGoodbye());

    // ANN leaves once she has the word, her link still up then; the game's end waits for her, not for the wait's end.
    bool lostFirst = false;
    std::chrono::steady_clock::time_point left;
    std::jthread guest(
        [&]
        {
            const auto until = std::chrono::steady_clock::now() + MCTestGuest::AnswerWait;

            while (ann.RoomEnds().empty() && std::chrono::steady_clock::now() < until)
            {
                std::this_thread::sleep_for(std::chrono::milliseconds(1));
            }

            lostFirst = ann.Lost();
            left = std::chrono::steady_clock::now();
            ann.Leave();
        });
    MCRoomEnd::FinishGoodbye({});
    const auto finished = std::chrono::steady_clock::now();
    guest.join();
    CHECK(ann.RoomEnds() == std::vector<int32_t>{std::to_underlying(MCRoomEnd::MCHow::Closed)});
    CHECK(!lostFirst);
    CHECK(!MCSessionManager::GoodbyeLingers());
    CHECK(finished - left < MCRoomEnd::LeaveWait / 2);
}

/// <summary>
/// The host's REMATCH (its results' button, here once the match's start has been taken): its guests are told, and once they have
/// left the same room is hosted again, a new session on the same port with the same name and size, the host alone in it
/// on its team, with the match's mission, points and tech bases, keeping the guests' places ("WAITING FOR ANN TO
/// REJOIN.", START asking); a guest returning goes back to its team and slot. Port-only (SPEC-rematch.md):
/// ANN's build says no features (an earlier build's), so she's told and rejoins as before.
/// </summary>
TEST_CASE_ISOLATED("game: a LAN host's REMATCH hosts its room again with the match's picks, and its guests return to "
                   "their teams")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    constexpr std::string_view Port = "28953";
    constexpr std::string_view Mission = "ARENA";
    constexpr int32_t Team1Points = 12000;
    constexpr int32_t Team2Points = 9000;
    constexpr uint16_t RematchIdsHighWord = MCTestGuest::RecordedIdsHighWord + 1;
    const std::string address = std::format("127.0.0.1:{}", Port);
    REQUIRE(MCTestGame::StartLogistics());
    MCTestGuest::OpenLan();
    // The sessions' ids where no message's other bytes look like one (as CheckRecorded reads them), the rematch's its
    // own, as random ones differ.
    MCDirectPlay::SetIdsHighWordForTests(MCTestGuest::RecordedIdsHighWord);
    HostFromLan(Port);
    MCSessionManager& manager = *MultiPlayer()->SessionManager;
    // The match's session, kept: the rematch's room is another (a host's session has no instance of its own here).
    const std::shared_ptr<MCFidpSession> firstRoom = manager.CurrentSession();
    const uint32_t firstHost = manager.MyPlayerID;
    const uint32_t sameData = MCMissionDataHash(GamePath(SavePath, Mission, ".mpk"));
    REQUIRE(sameData != 0);

    // ANN joins and is picked for team 2's second slot; the host takes team 1, Inner Sphere for team 2, a mission and
    // the points.
    Guest ann("ANN", MCMatchRule::Supported);
    ann.RecordAll();
    REQUIRE(ann.Join(*manager.DirectPlay, address));
    REQUIRE(SettleUntil([&] { return MCTestGuest::RoomShows(ann.Id()) && ann.SessionScreens() == 1; }));
    REQUIRE(manager.AddPlayerToGroup(MultiPlayer()->AllPlayerGroupID, ann.Id()));
    ann.AnswerFiles(sameData);
    GlobalLog()->Room.AssignPlayer(manager.MyPlayerID, 1, 0, false);
    GlobalLog()->Room.AssignPlayer(ann.Id(), 2, 1, false);
    GlobalLog()->Room.SetTeamTechBase(2, 1);
    GlobalLog()->Room.LoadMission(Mission);
    REQUIRE(SettleUntil([&] { return ann.MissionsLoaded() == 1 && DialogText().empty(); }));
    GlobalLog()->Room.SetTeam1RP(Team1Points);
    GlobalLog()->Room.SetTeam2RP(Team2Points);
    Settle();
    REQUIRE(GlobalLog()->Room.CanStart);

    // The match starts (its hook alone: the test's guest plays no match) and ends; the results' REMATCH: ANN's game is
    // told, and the host waits for it to leave.
    MCRoomEnd::MatchStarts();
    CHECK(MCRoomEnd::OffersRematch());
    MCDirectPlay::SetIdsHighWordForTests(RematchIdsHighWord);
    MCRoomEnd::Rematch();
    REQUIRE(SettleUntil([&] { return !ann.RoomEnds().empty(); }));
    CHECK(ann.RoomEnds() == std::vector<int32_t>{std::to_underlying(MCRoomEnd::MCHow::Rematch)});
    CHECK(MCRoomEnd::Rematching());
    ann.Leave();

    // The room again: a new session, the host alone on team 1 with the match's picks, ANN's place kept.
    REQUIRE(SettleUntil(
        [&] { return OnScreen(MCMenuScreens::Room()) && InSession() && manager.CurrentSession() != firstRoom; }));
    Settle();
    CHECK(!MCRoomEnd::Rematching());
    CHECK_EQ(manager.CurrentSession()->Name, std::string("COMMANDER'S GAME"));
    CHECK_EQ(manager.CurrentSession()->SessionDesc.dwMaxPlayers, 4u);
    CHECK_EQ(manager.GetPlayers(nullptr).size(), 1u);
    CHECK(MultiPlayer()->IsHost);
    CHECK(GlobalLog()->Room.Team1Players[0] == manager.MyPlayerID);
    CHECK(!GlobalLog()->Room.MissionFile.empty());
    CHECK_EQ(GlobalLog()->Room.Team2TechBase, 1);
    CHECK_EQ(GlobalLog()->Room.PointsText[0], std::to_string(Team1Points));
    CHECK_EQ(GlobalLog()->Room.PointsText[1], std::to_string(Team2Points));
    CHECK_EQ(GlobalLog()->Room.StartWaits, std::string("WAITING FOR ANN TO REJOIN."));
    CHECK_EQ(MCLobbyUpdate::StartQuestion(), std::string("ANN isn't back yet. Start without ANN?"));
    SaveShot("rematch 0 room again", ScreenHash());

    // ANN's game joins again, as this build's does (it seats a player who joins after it, so she is seated in place):
    // given the room, back on team 2's second slot, her place no longer kept.
    Guest annAgain("ANN", MCMatchRule::Supported);
    annAgain.RecordAll();
    annAgain.AnswerFiles(sameData);
    REQUIRE(MCTestGuest::JoinSeatingInPlace(annAgain, address));
    REQUIRE(SettleUntil(
        [&] { return MCTestGuest::RoomShows(annAgain.Id()) && GlobalLog()->Room.Team2Players[1] == annAgain.Id(); }));
    Settle();
    CHECK(GlobalLog()->Room.StartWaits.empty());
    CHECK(MCLobbyUpdate::StartQuestion().empty());
    CHECK(GlobalLog()->Room.Team1Players[0] == manager.MyPlayerID);
    CHECK(annAgain.MissionsLoaded() == 1);
    CHECK(GlobalLog()->Room.CanStart);
    SaveShot("rematch 1 guest back", ScreenHash());

    // The room's messages (SPEC-menus.md's stage 9, step 2): what ANN's game was sent in the match's room, in the same
    // order and bytes as the 1998 session screen sent them (recorded from it before the room's logic left it; the same
    // in every run), but for the mission's file asked once the host's own hash of it is worked out (port-only, Redux HD:
    // over the frames after the pick, so after the tech bases or the match's options sent in the pick's frame); and
    // (port-only, Redux HD) in the rematch's, where she is seated in place: her team first, told to everyone, then the
    // room as it stands, to her alone: the mission's file asked of her, and once she has it, the mission to load and the
    // points. Port-only (Redux HD): each game's match features after the rules (MCMatchFeature: the join card's 4th
    // word, the players' rules' (50) and the match options' (49) tails; before them, 0xf321f48773a2a874 and
    // 0xecc081f9d7177017; with the host's features 0x3, before ComputerUnits and ManyUnits, 0xaad620479d71051b and
    // 0x17ec5604676edc05; with 0xf, before Renegades, 0xc7f922d142df74de and 0x7d198e68b84a95bb; with 0x1f, before
    // MoreUnits, AlliedSide, WeatherPlay and NightLights, 0x6fc04f3b78e69d51 and 0xcc4d6819022e5c29; with 0x3f, MoreUnits
    // alone, 0xe74ee902099ffb03 and 0x227ea185d3cc7781; with 0x5f, AlliedSide alone, 0xa13cbf6d7dc2f1cd and
    // 0x01df8e011f831ce9; with 0x19f, WeatherPlay and NightLights alone, 0x80738711ae059b0a and 0xb8b7c2d2672df943;
    // with 0x1ff, before Coop and RematchAll, 0x2b168199adc0d87b and 0x56c03abe17620789; with 0x3ff, Coop alone,
    // 0x8a07a9d249093979 and 0x01dc63d915283b01; with 0x5ff, RematchAll alone, 0xd9a403709a5f3b5f and
    // 0x33a1b01eb24567d9; with 0x7ff, before UnitOrders and the rules' DataHashV3, 0xfc2e3507e2c6f74d and
    // 0x82e56eb0527b4651; with UnitOrders and DataHashV3, before 9 Dec, 0x44ebb713b4bb680e and 0x663481153c61819b). Since
    // 9 Dec no braking in the match's rules, and the host's game says braking's old rules (MCMatchRule::Said) among its
    // own. With 0xfff, before CoopNumbers, 0xab1dd4213d4c24a0 and 0x99e341bc4ad5ac57; with
    // 0x1fff, before AllTech, 0x023d73ae4cf18ca5 and 0xb94ad6ff64d24ee5; with 0x3fff, before CoopStates,
    // 0x7526116993acba8b and 0x8dfeeb0925254535; with 0x7fff, before McoHandOn, 0x0d5a0439299ca985 and
    // 0xed5373c54e9af8e5; with 0xffff, before FromMenus, 0x15c256ce7a219d90 and 0xadf0402097fa8477; with 0x1ffff, before
    // HitsInOrder and CoopChanges, 0x31344d283b3f3f39 and 0xba167b624fbc6c9d; with 0x5ffff, HitsInOrder alone,
    // 0x2ce252c3fe5f65fd and 0x75f4159cc35665cd; with 0x9ffff, CoopChanges alone, 0xc95b9c64ae281c61 and
    // 0xd7d0445e1c508ccd; with 0xdffff, before TeamsBySlots, 0xc0471f8360c59724 and 0xb5c2efd96a57b6bf; with 0x1dffff,
    // before KeepsRoom, 0xcc15fe8692bb5b53 and 0xec72bb053397eb1d; with 0x1fffff, before CoopLances, 0x70e744367973e87d
    // and 0x9a245a8610787679; with 0x3fffff, before CoopRoster, 0xcfc8d10a4951315f and 0x41a40c021910f9f1; with 0x7fffff, before Disasters,
    // 0x67b94285b2e321a3 and 0x846c6e4e20332a09; with 0xffffff, before EditorOrders,
    // 0x69b6e8ce782ec260 and 0x470182ebd8323567; with 0x1ffffff, before CoopPackages, 0x80ed15fb08f916af and
    // 0x4cc9a88a6051c2f1; with 0x3ffffff, before CoopTrades, 0xddb455061e8c318d and
    // 0xd54732ced1c82239; with 0x7ffffff, before UnitStrikes, 0xc5d60c64620a9d19 and
    // 0x678e9628bb2a9c11: the same messages but for those bits.
    const std::array firstIds = {MCTestGuest::MCNamedId{firstHost, "HOST"}, MCTestGuest::MCNamedId{ann.Id(), "ANN"}};
    const std::array againIds = {MCTestGuest::MCNamedId{manager.MyPlayerID, "HOST"},
                                 MCTestGuest::MCNamedId{annAgain.Id(), "ANN"}};
    constexpr std::array<uint16_t, 24> FirstTypes = {2,  3, 3,  3,  50, 16, 42, 49, 44, 44, 7,  7,
                                                     41, 7, 41, 43, 43, 37, 39, 43, 43, 43, 43, 55};
    constexpr uint64_t FirstDigest = 0x6334c813a49d7aa2ull;
    constexpr std::array<uint16_t, 17> AgainTypes = {2, 3, 3, 3, 50, 16, 50, 7, 41, 41, 44, 44, 49, 37, 39, 43, 43};
    constexpr uint64_t AgainDigest = 0x35e4880e52733493ull;
    MCTestGuest::CheckRecorded(ann, firstIds, firstHost, ann.Instance(), FirstTypes, FirstDigest);
    MCTestGuest::CheckRecorded(annAgain, againIds, manager.MyPlayerID, annAgain.Instance(), AgainTypes, AgainDigest);
}

/// <summary>
/// The host's REMATCH from the match's own results, where the mission has no logistics (it dropped it as the scenario
/// loaded): once its guests have left, the results close and the room is hosted again, keeping their places. The wait's
/// end asked for the logistics first and, finding none, dropped the rematch: the results stayed up with NEXT MISSION
/// alone and the room never came back (an internet game's kept place listed as a greyed room meanwhile; the 20 Nov
/// playtest, 2 of 2). A campaign mission's results, both sides lost, stand in for the match's. ANN's build says no
/// features: one from before REMATCH for every player (SPEC-rematch.md).
/// </summary>
TEST_CASE_ISOLATED("game: a host's REMATCH from its match's results hosts the room again")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    constexpr std::string_view Port = "28957";
    constexpr uint32_t BothSidesLost = 3;
    const std::string address = std::format("127.0.0.1:{}", Port);
    const MCTestGame::SaveGameCleanup saves;
    // A match from before its end: its way on is settled with its result.
    auto host = std::make_shared<MCMultiPlayer>();
    REQUIRE(MCTestGame::ReachFirstResults(BothSidesLost,
                                          [&host]
                                          {
                                              MCGameContext::Current().SetMultiPlayer(host);
                                              REQUIRE_EQ(host->Start(), 0);
                                              host->InMission = true;
                                          }));
    REQUIRE(GlobalLog() == nullptr);

    // The match's room, as the LAN games host it (here once the results are up, with no screens to host from), and ANN
    // in it; the match under way since the room's start.
    MCSessionManager& manager = *host->SessionManager;
    manager.ConnectTcp(address);
    REQUIRE_EQ(host->CreateSession("COMMANDER'S GAME", "COMMANDER", 4), 0);
    REQUIRE(MCRoomEnd::GamesOf() == MCRoomEnd::MCGames::Lan);
    const std::shared_ptr<MCFidpSession> matchRoom = manager.CurrentSession();
    Guest ann("ANN", MCMatchRule::Supported);
    REQUIRE(ann.Join(*manager.DirectPlay, address));
    REQUIRE(SettleUntil([&] { return host->PlayerRules.contains(ann.Id()); }));
    MCRoomEnd::MatchStarts();
    host->InMission = true;
    IsMPlayerGame = true;

    // The results' REMATCH: ANN is told and leaves.
    REQUIRE(MCRoomEnd::OffersRematch());
    MCRoomEnd::Rematch();
    REQUIRE(SettleUntil([&] { return !ann.RoomEnds().empty(); }));
    CHECK(ann.RoomEnds() == std::vector<int32_t>{std::to_underlying(MCRoomEnd::MCHow::Rematch)});
    ann.Leave();

    // The results close, and the room is hosted again: a new session, the host alone in it, ANN's place kept.
    CHECK(SettleUntil([&] { return Mission()->State == MCMissionState::Logistics && GlobalLog() != nullptr; }));
    REQUIRE(SettleUntil(
        [&]
        {
            return GlobalLog() != nullptr && OnScreen(MCMenuScreens::Room()) && InSession() &&
                   manager.CurrentSession() != matchRoom;
        }));
    Settle();
    CHECK(!MCRoomEnd::Rematching());
    CHECK(Scenario() == nullptr);
    CHECK(MultiPlayer()->IsHost);
    CHECK_EQ(manager.CurrentSession()->Name, std::string("COMMANDER'S GAME"));
    CHECK_EQ(manager.GetPlayers(nullptr).size(), 1u);
    CHECK_EQ(GlobalLog()->Room.StartWaits, std::string("WAITING FOR ANN TO REJOIN."));
    SaveShot("rematch 3 room again from the results", ScreenHash());
    IsMPlayerGame = false;
}

/// <summary>
/// Port-only (SPEC-menus.md's stage 9): the host's REMATCH on its match's remade results, clicked as a player does: the
/// results offer it (a guest can have it), ANN is told and leaves, the results close and the room is hosted again. ANN's
/// build says no features: one from before REMATCH for every player (SPEC-rematch.md).
/// </summary>
TEST_CASE_ISOLATED("game: a host's REMATCH clicked on its match's remade results hosts the room again")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    constexpr std::string_view Port = "28933";
    constexpr uint32_t BothSidesLost = 3;
    constexpr int32_t MostFramesToResults = 300;
    const std::string address = std::format("127.0.0.1:{}", Port);
    const MCTestGame::SaveGameCleanup saves;
    REQUIRE(MCTestGame::StartLogistics());
    REQUIRE(MCTestGame::StartCampaignMission());

    // The match's room with ANN in it, the match under way (the campaign mission standing in for it).
    auto host = std::make_shared<MCMultiPlayer>();
    MCGameContext::Current().SetMultiPlayer(host);
    REQUIRE_EQ(host->Start(), 0);
    MCSessionManager& manager = *host->SessionManager;
    manager.ConnectTcp(address);
    REQUIRE_EQ(host->CreateSession("COMMANDER'S GAME", "COMMANDER", 4), 0);
    const std::shared_ptr<MCFidpSession> matchRoom = manager.CurrentSession();
    Guest ann("ANN", MCMatchRule::Supported);
    REQUIRE(ann.Join(*manager.DirectPlay, address));
    REQUIRE(SettleUntil([&] { return host->PlayerRules.contains(ann.Id()); }));
    MCRoomEnd::MatchStarts();
    host->InMission = true;
    IsMPlayerGame = true;

    // The match's end: its remade results, REMATCH offered.
    ScenarioResult = BothSidesLost;
    Mission()->EndScenarioRequested = 0;

    for (int32_t frame = 0; frame < MostFramesToResults && Mission()->State != MCMissionState::Results; frame++)
    {
        Step();
    }

    REQUIRE(Mission()->State == MCMissionState::Results);
    const std::shared_ptr<MCResultsScreen> results =
        MCRemadeTest::OnTop<MCResultsScreen>(MCRemadeTest::MCLayer::Mission);
    REQUIRE(results != nullptr);
    REQUIRE(results->RematchShown());
    Rml::Element* rematch = MCRemadeTest::Find(*results, "rematch");
    REQUIRE(rematch != nullptr);
    MCTestGuest::RealClickOn(*rematch);
    REQUIRE(SettleUntil([&] { return !ann.RoomEnds().empty(); }));
    CHECK(ann.RoomEnds() == std::vector<int32_t>{std::to_underlying(MCRoomEnd::MCHow::Rematch)});
    ann.Leave();

    // The results close, and the room is hosted again: a new session, the host alone in it.
    CHECK(SettleUntil([&] { return Mission()->State == MCMissionState::Logistics && GlobalLog() != nullptr; }));
    REQUIRE(SettleUntil(
        [&]
        {
            return GlobalLog() != nullptr && OnScreen(MCMenuScreens::Room()) && InSession() &&
                   manager.CurrentSession() != matchRoom;
        }));
    Settle();
    CHECK(!MCRoomEnd::Rematching());
    CHECK(Scenario() == nullptr);
    CHECK(MultiPlayer()->IsHost);
    CHECK_EQ(manager.GetPlayers(nullptr).size(), 1u);
    IsMPlayerGame = false;
}

/// <summary>
/// A guest whose host has a rematch: its game leaves the session at once, waits over the LAN games ("Rejoining BOB's game
/// for a rematch...") and joins the room the host hosts again; a room that doesn't come back in time is said over the
/// games.
/// </summary>
TEST_CASE_ISOLATED("game: a LAN guest whose host has a rematch joins its room again")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    constexpr std::string_view Port = "28954";
    REQUIRE(MCTestGame::StartLogistics());
    MCTestGuest::OpenLan();
    auto bob = std::make_unique<Host>();
    REQUIRE(bob->Open(Port, "BOB", "BOB'S GAME"));
    JoinFromLan(Port, "ANN");

    // BOB's REMATCH at the results (his room locked since the match started): this game leaves, and waits over the LAN
    // games.
    bob->Lock();
    bob->SendRoomEnds(MultiPlayer()->SessionManager->MyPlayerID, std::to_underlying(MCRoomEnd::MCHow::Rematch));
    REQUIRE(SettleUntil([] { return !InSession(); }));
    Settle();
    CHECK(OnLan());
    CHECK_EQ(DialogText(), std::string("Rejoining BOB's game for a rematch..."));
    SaveShot("rematch 2 guest waiting", ScreenHash());

    // BOB's game hosts the room again: this game joins it, straight into the room.
    bob->Close();
    bob.reset();
    Host again;
    REQUIRE(again.Open(Port, "BOB", "BOB'S GAME"));
    REQUIRE(SettleUntil([] { return InSession() && OnScreen(MCMenuScreens::Room()); }));
    CHECK(DialogText().empty());
    REQUIRE(SettleUntil([&] { return !again.Joined().empty(); }));
    CHECK_EQ(MultiPlayer()->SessionManager->MyPlayer()->Name, std::string("ANN"));
    CHECK(!MultiPlayer()->IsHost);

    // Another rematch, whose room never comes back: said over the LAN games once the wait is over.
    ManualClock clock;
    again.Lock();
    again.SendRoomEnds(MultiPlayer()->SessionManager->MyPlayerID, std::to_underlying(MCRoomEnd::MCHow::Rematch));
    REQUIRE(SettleUntil([] { return !InSession(); }));
    again.Close();
    Settle();
    CHECK_EQ(DialogText(), std::string("Rejoining BOB's game for a rematch..."));
    clock.Advance(MCLobbyUpdate::RejoinWait);
    REQUIRE(SettleUntil([] { return DialogText() == "Couldn't join the room again: it has closed."; }));
    CHECK(OnLan());
    CHECK(!InSession());

    // Its OK, which the waiting message had hidden, closes it with a click.
    PressDialogOk();
    CHECK(DialogText().empty());
}

namespace
{
    /// <summary>The seats of a co-op campaign of BOB's, this game in one of them as ANN.</summary>
    MCCoopSeatTable BobsSeatTable()
    {
        constexpr std::string_view HostKey = "b2b2b2b2b2b2b2b2b2b2b2b2b2b2b2b2b2b2b2b2b2b2b2b2b2b2b2b2b2b2b2b2";
        return {.CampaignId = MCRandomId(),
                .Nonce = MCRandomId(),
                .HostKey = std::string(HostKey),
                .Rows = {{.Name = "BOB", .Player = 1, .Present = true},
                         {.Name = "ANN", .Player = MultiPlayer()->SessionManager->MyPlayerID, .Present = true}}};
    }
}

/// <summary>
/// Port-only (the 0.8.6 trial's review; the workspace's SPEC-coop.md, "Leaving"): a co-op guest whose host's NEXT MISSION
/// room never comes back lets the campaign go once its wait is over, and a game joining another from the games list
/// holds no campaign of a room before: an ordinary match left to it is that match (red before: the campaign stayed, and
/// the match's room, its host gone, was taken for the campaign's and left).
/// </summary>
TEST_CASE_ISOLATED("game: a co-op guest whose rejoin fails holds no campaign in the next game it joins")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    constexpr std::string_view Port = "29664";
    constexpr std::string_view OtherPort = "29666";
    REQUIRE(MCTestGame::StartLogistics());
    MCTestGuest::OpenLan();
    auto bob = std::make_unique<Host>();
    REQUIRE(bob->Open(Port, "BOB", "BOB'S GAME"));
    JoinFromLan(Port, "ANN");

    // BOB's room plays a co-op campaign, this game seated in it.
    const MCCoopSeatTable table = BobsSeatTable();
    MCCoopSession::TakeSeatTable(table);
    REQUIRE(MCCoopSession::SeatTold());

    // BOB's NEXT MISSION: the campaign kept for the room hosted again, which never comes back.
    ManualClock clock;
    bob->Lock();
    bob->SendRoomEnds(MultiPlayer()->SessionManager->MyPlayerID, std::to_underlying(MCRoomEnd::MCHow::Rematch));
    REQUIRE(SettleUntil([] { return !InSession(); }));
    CHECK(MCCoopSession::RoomTold());
    bob->Close();
    bob.reset();
    Settle();
    clock.Advance(MCLobbyUpdate::RejoinWait);
    REQUIRE(SettleUntil([] { return DialogText() == "Couldn't join the room again: it has closed."; }));
    CHECK(!MCCoopSession::Current().has_value());
    PressDialogOk();

    // A campaign held all the same: joining CARL's match from the LAN games lets it go, and CARL's room, left to this
    // game, is CARL's match.
    MCCoopSession::TakeSeatTable(table);
    REQUIRE(MCCoopSession::RoomTold());
    Host carl;
    REQUIRE(carl.Open(OtherPort, "CARL", "CARL'S GAME"));
    JoinFromLan(OtherPort, "ANN");
    CHECK(!MCCoopSession::Current().has_value());
    MultiPlayer()->IsHost = 1;
    GlobalLog()->Room.TakeOverRoom("CARL");
    CHECK(!GlobalLog()->Room.CoopEnds.has_value());
    CHECK(!MCCoopSession::Current().has_value());
}

/// <summary>
/// Port-only (Redux HD): a LAN guest whose host's room, hosted again, turns its computer away at the door (the host
/// removed it) says how long it's kept out yet, as JOIN does; it said its game lacked the match's "removed 421".
/// </summary>
TEST_CASE_ISOLATED("game: a LAN guest rejoining a room whose host's door keeps it out says how long is left")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    constexpr std::string_view Port = "29281";
    REQUIRE(MCTestGame::StartLogistics());
    MCTestGuest::OpenLan();
    auto bob = std::make_unique<Host>();
    REQUIRE(bob->Open(Port, "BOB", "BOB'S GAME"));
    JoinFromLan(Port, "ANN");
    bob->Lock();
    bob->SendRoomEnds(MultiPlayer()->SessionManager->MyPlayerID, std::to_underlying(MCRoomEnd::MCHow::Rematch));
    REQUIRE(SettleUntil([] { return !InSession(); }));
    bob->Close();
    bob.reset();

    Host again;
    again.RefuseWith(MCRemove::DoorReason(std::chrono::seconds(421)));
    REQUIRE(again.Open(Port, "BOB", "BOB'S GAME"));
    REQUIRE(SettleUntil([] { return DialogText() == "You were removed from the room. Try again in 8 minutes."; }));
    CHECK(OnLan());
    CHECK(!InSession());
}

namespace
{
    /// <summary>Port-only (SPEC-rematch.md): a player's choice on its results, as its game says it.</summary>
    MCMPLongMessage RematchChoice(MCRematch::MCChoice choice)
    {
        MCMPLongMessage message{};
        message.Header = PlainHeader(MCMPMessageType::RematchChoice);
        message.Value = std::to_underlying(choice);
        return message;
    }

    /// <summary>The remade results, when this game is on them.</summary>
    std::shared_ptr<MCResultsScreen> ResultsShown()
    {
        return Mission()->State == MCMissionState::Results
                   ? MCRemadeTest::OnTop<MCResultsScreen>(MCRemadeTest::MCLayer::Mission)
                   : nullptr;
    }

    /// <summary>Port-only (SPEC-rematch.md): the match's end, played on to its remade results; the results.</summary>
    std::shared_ptr<MCResultsScreen> PlayToResults()
    {
        constexpr uint32_t BothSidesLost = 3;
        constexpr int32_t MostFramesToResults = 300;
        ScenarioResult = BothSidesLost;
        Mission()->EndScenarioRequested = 0;

        for (int32_t frame = 0; frame < MostFramesToResults && Mission()->State != MCMissionState::Results; frame++)
        {
            Step();
        }

        return ResultsShown();
    }

    /// <summary>
    /// Port-only (SPEC-rematch.md): this game hosting the match's room on <paramref name="address"/>, for
    /// <paramref name="players"/>.
    /// </summary>
    MCSessionManager& HostMatchRoom(const std::string& address, int32_t players = 4)
    {
        auto host = std::make_shared<MCMultiPlayer>();
        MCGameContext::Current().SetMultiPlayer(host);
        REQUIRE_EQ(host->Start(), 0);
        MCSessionManager& manager = *host->SessionManager;
        manager.ConnectTcp(address);
        REQUIRE_EQ(host->CreateSession("COMMANDER'S GAME", "COMMANDER", players), 0);
        return manager;
    }

    /// <summary>
    /// This game's internet game: Bob's (<paramref name="bobsGame"/>), joined by its code on the stand-in service, its link
    /// open.
    /// </summary>
    void JoinBobsInternetGame(MCSessionManager& manager, const MCInternetSpots::MCBobsGame& bobsGame)
    {
        REQUIRE(manager.BeginInternet(false, MCFakeGames::GameCode, false));
        REQUIRE(SettleUntil(
            [&]
            {
                static_cast<void>(bobsGame.Game->Update());
                return manager.Internet != nullptr && manager.Internet->Update() == MCInternetGame::Stage::Ready;
            }));
    }

    /// <summary>
    /// The room this game hosts is an internet game's too, on the stand-in service, its place there confirmed: what its
    /// RESTART comes back to.
    /// </summary>
    void HostOnService(MCSessionManager& manager)
    {
        REQUIRE(manager.BeginInternet(true, {}, false));
        REQUIRE(SettleUntil([&manager] { return manager.Internet->Place().has_value(); }));
    }

    /// <summary>An update found, downloaded and ready to install (its backend the test's stand-in).</summary>
    void UpdateReady()
    {
        MCUpdater::Found("0.6.1 (830)", "Rooms come back after an update.");
        MCUpdater::Answer(MCUpdater::MCAnswer::Install);
        MCUpdater::Ready();
    }

    /// <summary>BOB's room opens: his game says the match's options, as a host's does.</summary>
    void BobsRoomOpens(Host& bob, const MCSessionManager& manager)
    {
        MCMPMatchFeaturesMessage options{};
        options.Header = PlainHeader(MCMPMessageType::MatchOptions);
        options.Weather = MCMPMatchOptionsMessage::MissionOwn;
        options.TimeOfDay = MCMPMatchOptionsMessage::MissionOwn;
        bob.SendTo(manager.MyPlayerID, options);
    }

    /// <summary>BOB's game tells this one which rules and features it has: this build's.</summary>
    void BobSaysWhatItHas(Host& bob, const MCSessionManager& manager)
    {
        MCMPPlayerRulesMessage rules{};
        rules.Header = PlainHeader(MCMPMessageType::PlayerRules);
        rules.Value = static_cast<int32_t>(MCMatchRule::Supported);
        rules.Features = MCMatchFeature::Supported;
        bob.SendTo(manager.MyPlayerID, rules);
    }

    /// <summary>
    /// Port-only (SPEC-rematch.md): this game in <paramref name="bob"/>'s match on <paramref name="port"/> as ANN, BOB's
    /// build taking REMATCH for every player, the match started (the campaign mission standing in for it), its mission
    /// needing <paramref name="features"/> (MCMatchFeature bits).
    /// </summary>
    MCSessionManager& JoinBobsMatch(Host& bob, std::string_view port, uint32_t features = 0)
    {
        auto game = std::make_shared<MCMultiPlayer>();
        MCGameContext::Current().SetMultiPlayer(game);
        REQUIRE_EQ(game->Start(), 0);
        MCSessionManager& manager = *game->SessionManager;
        manager.ConnectTcp(std::format("127.0.0.1:{}", port));
        REQUIRE(SettleUntil([&] { return manager.TryLobbyJoin("ANN", false) == MCLobbyJoin::Joined; }));
        game->InMission = true;
        IsMPlayerGame = true;
        BobSaysWhatItHas(bob, manager);
        REQUIRE(SettleUntil([&] { return !game->PlayerFeatures.empty(); }));
        game->Played.Features = features;
        MCRoomEnd::MatchStarts();
        return manager;
    }
}

/// <summary>
/// Port-only (SPEC-rematch.md): REMATCH for every player, the host's side. As its results show, every guest's build taking
/// it, the host tells the room and, its guests gone, hosts the room's next session underneath. ANN's game joins it and
/// chooses REMATCH; BOB's joins, still on his results: the host's results say so in the line under their title. The
/// host's REMATCH opens the room on that session: ANN seated, BOB shown on his results; START asks first, and its OK tells
/// BOB the rematch has started.
/// </summary>
TEST_CASE_ISOLATED(
    "game: REMATCH for every player: a LAN host hosts the room's next session under its results, and its "
    "REMATCH opens the room on it")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    constexpr std::string_view Port = "29841";
    const std::string address = std::format("127.0.0.1:{}", Port);
    const MCTestGame::SaveGameCleanup saves;
    REQUIRE(MCTestGame::StartLogistics());
    REQUIRE(MCTestGame::StartCampaignMission());

    // The match's room with ANN and BOB in it, their builds this one's, the match under way (the campaign mission
    // standing in for it).
    MCSessionManager& manager = HostMatchRoom(address);
    const std::shared_ptr<MCMultiPlayer> host = MultiPlayer();
    const std::shared_ptr<MCFidpSession> matchRoom = manager.CurrentSession();
    Guest ann("ANN", MCMatchRule::Supported);
    Guest bob("BOB", MCMatchRule::Supported);
    ann.SayItHas(MCMatchFeature::Supported);
    bob.SayItHas(MCMatchFeature::Supported);
    REQUIRE(ann.Join(*manager.DirectPlay, address));
    REQUIRE(bob.Join(*manager.DirectPlay, address));
    REQUIRE(SettleUntil(
        [&] { return host->PlayerFeatures.contains(ann.Id()) && host->PlayerFeatures.contains(bob.Id()); }));
    MCRoomEnd::MatchStarts();
    host->InMission = true;
    IsMPlayerGame = true;

    // The match's end: as the results show, ANN and BOB are told, and once they've left the room's next session is hosted
    // under the results, REMATCH still offered and nobody's choice to show yet.
    const std::shared_ptr<MCResultsScreen> results = PlayToResults();
    REQUIRE(results != nullptr);
    REQUIRE(SettleUntil([&] { return !ann.RoomEnds().empty() && !bob.RoomEnds().empty(); }));
    CHECK(ann.RoomEnds() == std::vector<int32_t>{std::to_underlying(MCRoomEnd::MCHow::Rematch)});
    ann.Leave();
    bob.Leave();
    REQUIRE(SettleUntil([] { return MCRoomEnd::InNextSession(); }));
    CHECK(manager.CurrentSession() != matchRoom);
    CHECK_EQ(manager.CurrentSession()->Name, std::string("COMMANDER'S GAME"));
    CHECK(Mission()->State == MCMissionState::Results);
    CHECK(results->RematchShown());
    CHECK(results->ChoicesText().empty());

    // ANN's game follows and chooses REMATCH; BOB's follows, still on his results.
    Guest annNext("ANN", MCMatchRule::Supported);
    Guest bobNext("BOB", MCMatchRule::Supported);
    annNext.SayItHas(MCMatchFeature::Supported);
    bobNext.SayItHas(MCMatchFeature::Supported);
    REQUIRE(annNext.Join(*manager.DirectPlay, address));
    REQUIRE(bobNext.Join(*manager.DirectPlay, address));
    REQUIRE(SettleUntil(
        [&] { return manager.GetPlayer(annNext.Id()) != nullptr && manager.GetPlayer(bobNext.Id()) != nullptr; }));
    annNext.SendTo(manager.MyPlayerID, RematchChoice(MCRematch::MCChoice::Rematch));
    REQUIRE(SettleUntil([&] { return !results->ChoicesText().empty(); }));
    CHECK_EQ(results->ChoicesText(), std::string("ANN Rematch, BOB"));
    SaveShot("rematch all 0 host's results", ScreenHash());

    // The host's REMATCH: its results close into the room, opened on the session it's in: ANN seated, BOB shown on his
    // results.
    const std::shared_ptr<MCFidpSession> nextRoom = manager.CurrentSession();
    MCRoomEnd::Rematch();
    REQUIRE(SettleUntil([] { return GlobalLog() != nullptr && OnScreen(MCMenuScreens::Room()); }));
    Settle();
    CHECK(manager.CurrentSession() == nextRoom);
    CHECK(MultiPlayer()->IsHost);
    CHECK(MCTestGuest::RoomShows(annNext.Id()));
    CHECK(!MCTestGuest::RoomShows(bobNext.Id()));

    // Given in place: ANN's room, open already, isn't told to show it afresh (her teams and map cleared until the host's
    // picks came again), nor is BOB's game, still on his results.
    for (int32_t frame = 0; frame < MostChangeFrames / 10; frame++)
    {
        Step();
    }

    CHECK_EQ(annNext.SessionScreens(), 0);
    CHECK_EQ(bobNext.SessionScreens(), 0);
    CHECK(MCRoomEnd::OnResults(bobNext.Id()));
    const std::vector<MCRoomEnd::MCAway> away = MCRoomEnd::AwayPlaces();
    REQUIRE_EQ(away.size(), 1u);
    CHECK_EQ(away.front().Name, std::string("BOB"));
    CHECK_EQ(away.front().Note, std::string("On results"));
    CHECK_EQ(MCRoomEnd::StartQuestion(), std::string("BOB is still on the results. Start without BOB?"));
    SaveShot("rematch all 1 host's room", ScreenHash());

    // START's OK: BOB's game is told the rematch has started, and leaves; nobody is on their results then.
    MCRoomEnd::StartWithout();
    REQUIRE(SettleUntil([&] { return !bobNext.RoomEnds().empty(); }));
    CHECK(bobNext.RoomEnds() == std::vector<int32_t>{std::to_underlying(MCRoomEnd::MCHow::Started)});
    bobNext.Leave();
    REQUIRE(SettleUntil([] { return !MCRoomEnd::AnyOnResults(); }));
    CHECK(MCRoomEnd::StartQuestion().empty());
    CHECK(MCRoomEnd::AwayPlaces().empty());
    IsMPlayerGame = false;
}

/// <summary>
/// Port-only (SPEC-rematch.md): REMATCH for every player, a guest's side. BOB's word at the results: this game leaves the
/// battle's session and joins his room's next session once it's hosted, its results still up, BOB's REMATCH in the line
/// under their title; its own REMATCH opens the room on it.
/// </summary>
TEST_CASE_ISOLATED("game: REMATCH for every player: a LAN guest follows its host's next session under its results, and "
                   "its REMATCH opens the room on it")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    constexpr std::string_view Port = "29845";
    const MCTestGame::SaveGameCleanup saves;
    REQUIRE(MCTestGame::StartLogistics());
    REQUIRE(MCTestGame::StartCampaignMission());

    // BOB's match, which this game joins as ANN (the campaign mission standing in for the match); BOB's build takes
    // REMATCH for every player.
    auto bob = std::make_unique<Host>();
    REQUIRE(bob->Open(Port, "BOB", "BOB'S GAME"));
    MCSessionManager& manager = JoinBobsMatch(*bob, Port);
    const std::shared_ptr<MCResultsScreen> results = PlayToResults();
    REQUIRE(results != nullptr);
    REQUIRE(MCRoomEnd::OffersRematchAll());

    // BOB's word: this game leaves the battle's session and joins his next one once he hosts it, its results still up.
    bob->Lock();
    bob->SendRoomEnds(manager.MyPlayerID, std::to_underlying(MCRoomEnd::MCHow::Rematch));
    REQUIRE(SettleUntil([] { return !InSession(); }));
    bob->Close();
    bob.reset();
    auto bobNext = std::make_unique<Host>();
    REQUIRE(bobNext->Open(Port, "BOB", "BOB'S GAME"));
    REQUIRE(SettleUntil([] { return MCRoomEnd::InNextSession(); }));
    CHECK(Mission()->State == MCMissionState::Results);
    CHECK(results->RematchShown());
    bobNext->SendTo(manager.MyPlayerID, RematchChoice(MCRematch::MCChoice::Rematch));
    REQUIRE(SettleUntil([&] { return !results->ChoicesText().empty(); }));
    CHECK_EQ(results->ChoicesText(), std::string("BOB Rematch"));
    SaveShot("rematch all 2 guest's results", ScreenHash());

    // This game's REMATCH: its results close into the room, on the session it's in, and BOB is told it seats in place.
    MCRoomEnd::Rematch();
    const std::shared_ptr<MCFidpSession> nextRoom = manager.CurrentSession();
    REQUIRE(SettleUntil([] { return GlobalLog() != nullptr && OnScreen(MCMenuScreens::Room()); }));
    CHECK(manager.CurrentSession() == nextRoom);
    CHECK(!MultiPlayer()->IsHost);
    CHECK(MCRoomEnd::AwayPlaces().empty());
    SaveShot("rematch all 3 guest's room", ScreenHash());

    // BOB's room opening shows it again (his word to show it: HandleAppSwitchScreen), set up at once where it shows: its
    // palette kept, which put in again would fade the screen down for a second as he comes back.
    MCMenuScreens::OpenRoom("room");
    CHECK(GuiSystem().PendingPalette.empty());
    CHECK(OnScreen(MCMenuScreens::Room()));
    IsMPlayerGame = false;
}

/// <summary>
/// Port-only (SPEC-rematch.md): a guest's REMATCH before its host's. Its room is drawn at once from the match: the map,
/// both teams' places, the tech bases and the points as BOB set them, BOB in his place on his results. His REMATCH puts
/// him in his slot at once, no frame showing anyone on no team; his room's word, given in place (no word to show the room
/// afresh), leaves the room as it was.
/// </summary>
TEST_CASE_ISOLATED(
    "game: REMATCH for every player: a LAN guest's room opened before its host's is drawn from the match, "
    "and its host comes back to his slot")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    constexpr std::string_view Port = "28934";
    constexpr std::string_view Mission = "CPTRBASE";
    constexpr int32_t Team1Points = 250'000;
    constexpr int32_t Team2Points = 350'000;
    const MCTestGame::SaveGameCleanup saves;
    REQUIRE(MCTestGame::StartLogistics());
    REQUIRE(MCTestGame::StartCampaignMission());

    // BOB's match of Capture Base: BOB on team 1, the Inner Sphere's; ANN (this game) on team 2, the Clan's; the points
    // as BOB set them, not the map's 300,000.
    auto bob = std::make_unique<Host>();
    REQUIRE(bob->Open(Port, "BOB", "BOB'S GAME"));
    MCSessionManager& manager = JoinBobsMatch(*bob, Port);
    MCRoomPicks picks{.Mission = std::string(Mission),
                      .TechBases = {MCRoomModel::InnerSphere, MCRoomModel::Clan},
                      .Points = {Team1Points, Team2Points}};
    picks.Team1.front() = bob->Id();
    picks.Team2.front() = manager.MyPlayerID;
    MCRoomEnd::SetMatchPicks(picks);
    const std::shared_ptr<MCResultsScreen> results = PlayToResults();
    REQUIRE(results != nullptr);

    // BOB's word: this game follows into his next session, where he numbers it, still on his results.
    bob->Lock();
    bob->SendRoomEnds(manager.MyPlayerID, std::to_underlying(MCRoomEnd::MCHow::Rematch));
    REQUIRE(SettleUntil([] { return !InSession(); }));
    bob->Close();
    bob.reset();
    Host bobNext;
    REQUIRE(bobNext.Open(Port, "BOB", "BOB'S GAME"));
    REQUIRE(SettleUntil([] { return MCRoomEnd::InNextSession(); }));
    const uint32_t ann = manager.MyPlayerID;
    bobNext.SendNumbers(ann, {bobNext.Id(), ann});
    REQUIRE(SettleUntil([&] { return manager.ServerID == bobNext.Id(); }));

    // This game's REMATCH: its room drawn from the match at once, BOB shown on his results in his place.
    MCRoomEnd::Rematch();
    REQUIRE(SettleUntil([] { return GlobalLog() != nullptr && RoomScreenShown(); }));
    Settle();
    const auto drawnFromTheMatch = [](const MCRoomScreen::MCSeen& seen)
    {
        CHECK_EQ(seen.Map, std::string("Capture Base"));
        CHECK_EQ(seen.Tech1, std::string("Inner Sphere"));
        CHECK_EQ(seen.Tech2, std::string("Clan"));
        CHECK_EQ(seen.Points1, std::string("250,000"));
        CHECK_EQ(seen.Points2, std::string("350,000"));
        CHECK(seen.Pool.empty());
        REQUIRE(!seen.Team2.empty());
        CHECK_EQ(seen.Team2.front(), std::string("ANN"));
    };

    MCRoomScreen::MCSeen seen = RoomScreen()->Seen();
    drawnFromTheMatch(seen);
    REQUIRE(!seen.Team1.empty());
    CHECK_EQ(seen.Team1.front(), std::string("BOB | On results"));
    CHECK_EQ(GlobalLog()->Room.LoadedMission, std::string(Mission));
    SaveShot("rematch all 4 guest's room before its host's", ScreenHash());

    // BOB's REMATCH: in his slot from the frame his word is heard, nobody on no team in any frame.
    bobNext.SendTo(ann, RematchChoice(MCRematch::MCChoice::Rematch));
    bool everOnNoTeam = false;
    REQUIRE(SettleUntil(
        [&]
        {
            seen = RoomScreen()->Seen();
            everOnNoTeam = everOnNoTeam || !seen.Pool.empty() || seen.Map.empty();
            return !seen.Team1.empty() && seen.Team1.front() == "BOB (host)";
        }));
    CHECK(!everOnNoTeam);
    drawnFromTheMatch(seen);

    // His room's word in place, as it opens: the teams, the tech bases, the map once every game has its file, the
    // points. The room as it was.
    bobNext.SendJoinTeam(ann, bobNext.Id(), MCRoomModel::Team1, 0);
    bobNext.SendJoinTeam(ann, ann, MCRoomModel::Team2, 0);
    bobNext.SendTechBase(ann, MCRoomModel::Team1, MCRoomModel::InnerSphere);
    bobNext.SendTechBase(ann, MCRoomModel::Team2, MCRoomModel::Clan);
    bobNext.SendLoadMission(ann, GamePath(SavePath, Mission, ".mpk"));
    MCMPTwoLongMessage points{};
    points.Header = PlainHeader(MCMPMessageType::RPUpdate);
    points.Value1 = Team1Points;
    points.Value2 = MCRoomModel::Team1;
    bobNext.SendTo(ann, points);
    points.Value1 = Team2Points;
    points.Value2 = MCRoomModel::Team2;
    bobNext.SendTo(ann, points);

    for (int32_t frame = 0; frame < MostChangeFrames / 10; frame++)
    {
        Step();
        seen = RoomScreen()->Seen();
        everOnNoTeam = everOnNoTeam || !seen.Pool.empty() || seen.Map.empty();
    }

    CHECK(!everOnNoTeam);
    drawnFromTheMatch(seen);
    CHECK_EQ(seen.Team1.front(), std::string("BOB (host)"));
    CHECK(OnScreen(MCMenuScreens::Room()));
    IsMPlayerGame = false;
}

/// <summary>
/// Port-only (SPEC-rematch.md): an internet guest follows its host's next session over its game's link. Leaving the
/// battle's session leaves DirectPlay with no connection: the follow sets it to the host's code, as JOIN GAME does, before
/// the link, so its search for the session goes over the link (none did, and the host closed the link as unused). BOB's
/// match here is on the loopback, this game's internet game a join of Bob's on the stand-in service.
/// </summary>
TEST_CASE_ISOLATED("game: REMATCH for every player: an internet guest's search for its host's next session goes over "
                   "its game's link")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    constexpr std::string_view Port = "28932";
    MCServiceScript::ListScript list;
    MCFakeGames::MCFakeGamesService service;
    const MCInternetSpots::MCServicesScope scope(list, service);
    MCInternetSpots::LinksOnLoopback();
    const MCTestGame::SaveGameCleanup saves;
    REQUIRE(MCTestGame::StartLogistics());
    REQUIRE(MCTestGame::StartCampaignMission());
    auto bob = std::make_unique<Host>();
    REQUIRE(bob->Open(Port, "BOB", "BOB'S GAME"));
    MCSessionManager& manager = JoinBobsMatch(*bob, Port);

    // The match's internet game: Bob's, joined, its link open.
    MCInternetSpots::MCBobsGame bobsGame;
    JoinBobsInternetGame(manager, bobsGame);
    const std::shared_ptr<MCResultsScreen> results = PlayToResults();
    REQUIRE(results != nullptr);

    // BOB's word, then his leave: this game follows his room's next session on the game's code, its search reaching
    // Bob's port over the link.
    bob->Lock();
    bob->SendRoomEnds(manager.MyPlayerID, std::to_underlying(MCRoomEnd::MCHow::Rematch));
    REQUIRE(SettleUntil([] { return !InSession(); }));
    bob->Close();
    bob.reset();
    REQUIRE(SettleUntil([&] { return bobsGame.Reached(); }));
    CHECK_EQ(manager.TcpAddress(), std::string(MCFakeGames::GameCode));
    CHECK(Mission()->State == MCMissionState::Results);
    CHECK(results->RematchShown());
    IsMPlayerGame = false;
}

/// <summary>
/// Port-only (Redux HD): a guest whose RESTART into an update was called off (BOB's START crossed it) has used its room's
/// one kept place: no RESTART there again. The rematch's room is another, whose host has kept no one's place, and so is
/// the next one it joins: RESTART in both. Red before: none in either, until the game was closed. BOB's rooms are on the
/// loopback, this game's internet game a join of Bob's on the stand-in service, as RESTART comes back to internet rooms.
/// </summary>
TEST_CASE_ISOLATED("game: a guest whose restart was called off has RESTART in the rematch's room and in the next one")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    constexpr std::string_view Port = "29877";
    constexpr std::string_view NextPort = "29879";
    MCServiceScript::ListScript list;
    MCFakeGames::MCFakeGamesService service;
    const MCInternetSpots::MCServicesScope scope(list, service);
    MCInternetSpots::LinksOnLoopback();
    const MCTestUpdater::MCFakeUpdater updater;
    const MCTestGame::SaveGameCleanup saves;
    REQUIRE(MCTestGame::StartLogistics());
    REQUIRE(MCTestGame::StartCampaignMission());
    auto bob = std::make_unique<Host>();
    REQUIRE(bob->Open(Port, "BOB", "BOB'S GAME"));
    MCSessionManager& manager = JoinBobsMatch(*bob, Port);
    const MCInternetSpots::MCBobsGame bobsGame;
    JoinBobsInternetGame(manager, bobsGame);
    UpdateReady();

    // RESTART in the room, before the match (at the results here, no frame of a match played meanwhile); BOB's START
    // crosses it: called off, the room's place for this game used.
    REQUIRE(PlayToResults() != nullptr);
    const std::shared_ptr<MCMultiPlayer> match = MultiPlayer();
    match->InMission = false;
    BobsRoomOpens(*bob, manager);
    REQUIRE(SettleUntil(MCLobbyUpdate::CanRestart));

    {
        ManualClock clock;
        REQUIRE(MCLobbyUpdate::Restart());
        match->InMission = true;
        clock.Advance(MCLobbyUpdate::SendTime);
        MCLobbyUpdate::Frame();
        REQUIRE(SettleUntil([&bob] { return bob->RestartOffs() == 1; }));
    }

    match->InMission = false;
    CHECK(!MCLobbyUpdate::CanRestart());
    match->InMission = true;

    // REMATCH: BOB's next session, on the loopback, and its room. The internet game's gone from under the match's session
    // first, for this game to look for the next there (EndInternet would leave the match's too).
    manager.Internet->End();
    manager.Internet.reset();
    bob->Lock();
    bob->SendRoomEnds(manager.MyPlayerID, std::to_underlying(MCRoomEnd::MCHow::Rematch));
    REQUIRE(SettleUntil([] { return !InSession(); }));
    bob->Close();
    bob.reset();
    Host bobNext;
    REQUIRE(bobNext.Open(Port, "BOB", "BOB'S GAME"));
    REQUIRE(SettleUntil([] { return MCRoomEnd::InNextSession(); }));
    MCRoomEnd::Rematch();
    REQUIRE(SettleUntil([] { return GlobalLog() != nullptr && MCTestGuest::InRoom(); }));
    JoinBobsInternetGame(manager, bobsGame);
    const auto restartsIn = [](Host& host)
    {
        BobSaysWhatItHas(host, *MultiPlayer()->SessionManager);
        return SettleUntil(MCLobbyUpdate::CanRestart);
    };

    bobNext.SendTo(manager.MyPlayerID, RematchChoice(MCRematch::MCChoice::Rematch));
    CHECK(restartsIn(bobNext));

    // LEAVE, then another host's room.
    manager.EndInternet();
    MCRoomEnd::Leave();
    REQUIRE(SettleUntil(OnLan));
    Host cat;
    REQUIRE(cat.Open(NextPort, "CAT", "CAT'S GAME"));
    JoinFromLan(NextPort, "ANN");
    JoinBobsInternetGame(*MultiPlayer()->SessionManager, bobsGame);
    CHECK(restartsIn(cat));
    IsMPlayerGame = false;
}

namespace
{
    /// <summary>How BOB's internet game falls silent (<see cref="CheckHostSilent"/>).</summary>
    enum class MCBobGoes
    {
        /// <summary>It crashes.</summary>
        Crashed,
        /// <summary>It crashes as the match's battle loads.</summary>
        CrashedInLoad,
        /// <summary>His line drops, his socket to the service with it, which is back before anything of his session's.</summary>
        LineDropped,
        /// <summary>This game's link to him ends, and he plays on: his socket to the service is in all along.</summary>
        LinkEnds,
        /// <summary>His computer goes: this game's link to him ends, his socket to the service still looking open a while.</summary>
        WithoutAWord,
        /// <summary>His game goes, and this game can't reach the service either.</summary>
        ServiceToo,
    };

    /// <summary>
    /// Port-only (Redux HD): this game in BOB's internet match, the next in line, as his game says nothing more
    /// (<paramref name="how"/>): his socket to the stand-in service closes, while his session's link stays up, silent, as a
    /// link does for up to half a minute. Crashed, the match is this game's within seconds; not while its battle loads,
    /// when every game stands still for seconds, his too if it were alive; and never with his socket back in, or its link to
    /// him alone gone. Played at the results, which outlast a match of two with one gone.
    /// </summary>
    void CheckHostSilent(std::string_view port, MCBobGoes how)
    {
        // The silence, and the takeover's steps.
        constexpr auto Soon = std::chrono::seconds(8);
        // Longer than the silence, so the load alone holds it.
        constexpr auto Loading = std::chrono::seconds(6);
        // The gap between two questions to the service.
        constexpr auto OneTry = std::chrono::seconds(2);
        const bool loading = how == MCBobGoes::CrashedInLoad;
        MCServiceScript::ListScript list;
        MCFakeGames::MCFakeGamesService service;
        const MCInternetSpots::MCServicesScope scope(list, service);
        MCInternetSpots::LinksOnLoopback();
        const MCTestGame::SaveGameCleanup saves;
        REQUIRE(MCTestGame::StartLogistics());
        REQUIRE(MCTestGame::StartCampaignMission());
        Host bob;
        REQUIRE(bob.Open(port, "BOB", "BOB'S GAME", DPSESSION_KEEPALIVE | DPSESSION_MIGRATEHOST));
        MCSessionManager& manager = JoinBobsMatch(bob, port);
        const std::shared_ptr<MCMultiPlayer> match = MultiPlayer();
        MCInternetSpots::MCBobsGame bobsGame;
        JoinBobsInternetGame(manager, bobsGame);
        REQUIRE(PlayToResults() != nullptr);
        match->PrepareScenarioReceived = loading;
        match->InMission = !loading;

        // His game speaks up to its end, as one does with its pings.
        BobSaysWhatItHas(bob, manager);

        if (how == MCBobGoes::LineDropped)
        {
            service.LoseHost();
            REQUIRE(SettleUntil(
                [&]
                {
                    static_cast<void>(bobsGame.Game->Update());
                    return service.TakeoversRefused() > 0;
                }));
            Settle();
            CHECK(!manager.Internet->Hosting());
            CHECK(manager.DirectPlay->IsSessionHostPlayer(bob.Id()));
            CHECK(manager.GetPlayer(bob.Id()) != nullptr);
            CHECK(bobsGame.Game->Update() == MCInternetGame::Stage::Ready);
            IsMPlayerGame = false;
            return;
        }

        if (how == MCBobGoes::LinkEnds || how == MCBobGoes::WithoutAWord || how == MCBobGoes::ServiceToo)
        {
            const bool answers = how != MCBobGoes::ServiceToo;
            service.OutOfReach = !answers;
            const auto ended = std::chrono::steady_clock::now();
            const auto passed = [&] { return std::chrono::steady_clock::now() - ended; };
            bob.HandOn();
            REQUIRE(SettleUntil([&] { return !answers || service.TakeoversRefused() > 0; }));
            Settle();
            CHECK(InSession());
            CHECK(!manager.Internet->Hosting());
            CHECK_EQ(manager.DirectPlay->HostPort(), 0);

            if (how == MCBobGoes::WithoutAWord)
            {
                service.HostSilent = true;
                REQUIRE(SettleUntil([&] { return manager.Internet->Place().has_value(); }));
                CHECK(manager.DirectPlay->HostPort() != 0);
            }
            else
            {
                REQUIRE(SettleUntil([&] { return passed() > MCSessionManager::InternetBattleAskFor - OneTry; }));
                CHECK(InSession());
                REQUIRE(SettleUntil([] { return !InSession(); }));
                CHECK(passed() >= MCSessionManager::InternetBattleAskFor);
                CHECK(passed() < MCSessionManager::InternetBattleAskFor + OneTry);
                CHECK((!answers || bobsGame.Game->Update() == MCInternetGame::Stage::Ready));
            }

            IsMPlayerGame = false;
            return;
        }

        service.HostCrashed = true;
        bobsGame.Game->End();
        auto since = std::chrono::steady_clock::now();

        if (loading)
        {
            REQUIRE(SettleUntil([&] { return std::chrono::steady_clock::now() - since > Loading; }));
            CHECK(!manager.Internet->Hosting());
            match->PrepareScenarioReceived = false;
            match->InMission = true;
            since = std::chrono::steady_clock::now();
        }

        // The session rolled over to this game, and the service gave it Bob's.
        REQUIRE(SettleUntil([&] { return manager.Internet->Place().has_value(); }));
        CHECK(std::chrono::steady_clock::now() - since < Soon);
        IsMPlayerGame = false;
    }
}

/// <summary>
/// Port-only (Redux HD): an internet host's game crashed: the service says he's away, his game has been silent for 5
/// seconds, and the next in line has his match. Red before: 31 seconds, his link's own end.
/// </summary>
TEST_CASE_ISOLATED("game: an internet host's game gone without a word, the next in line has his match within seconds")
{
    if (MCTestGame::Available())
    {
        CheckHostSilent("29731", MCBobGoes::Crashed);
    }
}

/// <summary>Port-only (Redux HD): the same as the match's battle loads: the word waits for the battle to start.</summary>
TEST_CASE_ISOLATED(
    "game: an internet host's game gone as the battle loads, his match is taken over once it has started")
{
    if (MCTestGame::Available())
    {
        CheckHostSilent("29732", MCBobGoes::CrashedInLoad);
    }
}

/// <summary>
/// Port-only (Redux HD): an internet host's line dropped, his game alive, his socket to the service back before anything
/// of his session's: the next in line asks for his match, the service says he's in, and the match is still his, everyone
/// in it. Red before: it was taken over with him alive, and asked for after.
/// </summary>
TEST_CASE_ISOLATED("game: an internet host whose line dropped keeps his match, his socket to the service back in")
{
    if (MCTestGame::Available())
    {
        CheckHostSilent("29773", MCBobGoes::LineDropped);
    }
}

/// <summary>
/// Port-only (Redux HD): only this game's own link to its internet host broke: the service says he's in as often as it's
/// asked, and after 10 seconds this game is out of his match, the service's game his all along. Red before: this game was
/// its host at once, of a match nobody else could find.
/// </summary>
TEST_CASE_ISOLATED("game: a guest whose link to its internet host breaks never hosts his match while he's in it")
{
    if (MCTestGame::Available())
    {
        CheckHostSilent("29777", MCBobGoes::LinkEnds);
    }
}

/// <summary>
/// Port-only (Redux HD): the host of an internet match of two gone and the service out of reach: this game asks for 10
/// seconds and is out of the match, waiting for no one. Red before: it was the host of a match the service didn't have.
/// </summary>
TEST_CASE_ISOLATED("game: an internet host gone and the service out of reach, the guest left alone is soon out of his "
                   "match")
{
    if (MCTestGame::Available())
    {
        CheckHostSilent("29780", MCBobGoes::ServiceToo);
    }
}

/// <summary>
/// Port-only (Redux HD): an internet host's computer goes without a word: this game's link to him ends, and the service has
/// him in a while longer. This game is his guest until the service gives it his game. Red before: it was a host at once, one
/// the service knew nothing of.
/// </summary>
TEST_CASE_ISOLATED("game: an internet host's computer gone without a word, the next in line has his match once the "
                   "service gives it")
{
    if (MCTestGame::Available())
    {
        CheckHostSilent("29778", MCBobGoes::WithoutAWord);
    }
}

namespace
{
    /// <summary>Where this game's player is as its link to its host's game breaks (<see cref="CheckReconnecting"/>).</summary>
    enum class MCPlayerAt
    {
        Room,
        Planning,
        /// <summary>The loading screen, this game's load done, waiting for the others' games.</summary>
        Loading,
        Battle,
        Results,
    };

    /// <summary>How the wait after that ends.</summary>
    enum class MCLinkWait
    {
        /// <summary>BOB's game goes, and the service gives it to this one.</summary>
        NewHost,
        /// <summary>BOB plays on: the service never gives his game to this one.</summary>
        GivenUp,
    };

    constexpr std::string_view ReconnectingToBob = "Reconnecting to BOB's game...";
    /// <summary>The same in CLASSIC's room, whose foot is in capitals.</summary>
    constexpr std::string_view ReconnectingToBobCapitals = "RECONNECTING TO BOB'S GAME...";

    /// <summary>
    /// Port-only (Redux HD): this game in BOB's game on <paramref name="port"/> as ANN, the next in line, its player
    /// <paramref name="at"/> (a battle's and its results' the campaign mission standing in for the match), after whoever
    /// <paramref name="othersJoin"/> brings into it.
    /// </summary>
    MCSessionManager& IntoBobsGame(
        Host& bob, std::string_view port, MCPlayerAt at, const std::function<void()>& othersJoin = [] {})
    {
        static constexpr std::string_view Map = "ARENA";
        const bool fought = at == MCPlayerAt::Battle || at == MCPlayerAt::Results;
        REQUIRE(MCTestGame::StartLogistics());

        if (fought)
        {
            REQUIRE(MCTestGame::StartCampaignMission());
        }
        else
        {
            MCTestGuest::OpenLan();
        }

        REQUIRE(bob.Open(port, "BOB", "BOB'S GAME", DPSESSION_KEEPALIVE | DPSESSION_MIGRATEHOST));
        othersJoin();

        if (fought)
        {
            JoinBobsMatch(bob, port);
        }
        else
        {
            JoinFromLan(port, "ANN");
        }

        const std::shared_ptr<MCMultiPlayer> game = MultiPlayer();
        MCSessionManager& manager = *game->SessionManager;
        const uint32_t me = manager.MyPlayerID;
        bob.SendNumbers(me, {bob.Id(), me});
        REQUIRE(SettleUntil([&] { return manager.ServerID == bob.Id() && manager.HasPlayerNumber; }));
        game->HostID = game->ServerID = bob.Id();

        if (at == MCPlayerAt::Results)
        {
            REQUIRE(PlayToResults() != nullptr);
        }

        if (at == MCPlayerAt::Battle)
        {
            // (A match of three, as the battle counts them: one of two ends as BOB's game leaves it.)
            NumLanPlayers = 3;
            // The battle's controls made again in the match, which has CHAT for SALVAGE, and its page up.
            const MCInterfaceStyle style = MCTestGame::BootOptions.BattleStyle;
            TacticalInterface()->SetStyle(style == MCInterfaceStyle::Classic ? MCInterfaceStyle::Modern
                                                                             : MCInterfaceStyle::Classic);
            TacticalInterface()->SetStyle(style);
            Settle();
            RealKey(SDL_SCANCODE_RETURN);
        }

        if (!fought)
        {
            bob.SendLoadMission(me, GamePath(SavePath, Map, ".mpk"));
            bob.SendJoinTeam(me, bob.Id(), MCRoomModel::Team1, 0);
            bob.SendJoinTeam(me, me, MCRoomModel::Team2, 0);
            REQUIRE(SettleUntil(
                [me] { return GlobalLog()->Room.LoadedMission == Map && GlobalLog()->Room.Team2Players[0] == me; }));
        }

        game->Chat.ProcessChatString(bob.Id(), "Everyone ready?", MCLogChat::ToAllColour);

        if (at == MCPlayerAt::Planning || at == MCPlayerAt::Loading)
        {
            bob.SendStart(me, Map);
            REQUIRE(SettleUntil([] { return MCCampaignMenu::Shown() && !MCScreenChange::Running(); }));
            game->InLogistics = true;
        }

        // (BOB's game has no groups of its teams for this one to start on: its loading screen is put up as its start does.)
        if (at == MCPlayerAt::Loading)
        {
            game->PrepareScenarioReceived = true;
            MCLoadingMenu::Show();
            MCLoadingMenu::Loaded();
            Settle();
            REQUIRE(MCLoadingMenu::Shown());
            CHECK_EQ(MCLoadingMenu::Screen()->get().What(), std::string(MCLoadingMenu::WaitingForOthersText));
        }

        Settle();
        return manager;
    }

    /// <summary>What the player reads where it would say that the game is reconnecting: the screen's line, or the last of
    /// the battle's chat.</summary>
    std::string ReadWhere(MCPlayerAt at)
    {
        switch (at)
        {
            case MCPlayerAt::Room:
            {
                const MCGuiHandle<MCRoomScreen> room = RoomScreen();
                REQUIRE(room);
                const MCOptionalRef<MCRoomClassic> classic = room->Classic();
                std::string foot;

                for (const std::string& line :
                     classic.has_value() ? classic->get().Seen().Waits : std::vector{room->Seen().Status})
                {
                    foot += (foot.empty() ? "" : " ") + line;
                }

                return foot;
            }

            case MCPlayerAt::Planning:
            {
                const MCOptionalRef<MCCampaignScreen> screen = MCCampaignMenu::Screen();
                REQUIRE(screen.has_value());
                const MCOptionalRef<MCCampaignClassic> classic = screen->get().Classic();
                return classic.has_value() ? classic->get().TickerLine() : screen->get().Reconnecting();
            }

            case MCPlayerAt::Loading:
            {
                REQUIRE(MCLoadingMenu::Screen().has_value());
                return MCLoadingMenu::Screen()->get().What();
            }

            case MCPlayerAt::Battle:
            {
                const auto& lines = MultiPlayer()->Chat.Lines;
                return lines.empty() ? std::string() : MCChatView::ReadLine(lines.back()).Text;
            }

            case MCPlayerAt::Results:
            {
                const MCOptionalRef<MCResultsScreen> results = MCResultsMenu::Screen();
                REQUIRE(results.has_value());
                return results->get().ChoicesText();
            }
        }

        return {};
    }

    /// <summary>
    /// Whether <paramref name="read"/> has it that the game is reconnecting, to whomever's game, in either look's letters.
    /// </summary>
    bool SaysReconnecting(std::string_view read)
    {
        return read.contains("Reconnecting") || read.contains("RECONNECTING");
    }

    /// <summary>How many of the chat's lines are <paramref name="text"/>.</summary>
    ptrdiff_t TimesInChat(std::string_view text)
    {
        return std::ranges::count_if(MultiPlayer()->Chat.Lines,
                                     [text](const auto& line) { return MCChatView::ReadLine(line).Text == text; });
    }

    /// <summary>A look's name in its pictures' names.</summary>
    std::string_view LookOf(bool classic)
    {
        return classic ? "classic" : "modern";
    }

    /// <summary>
    /// Checks that <paramref name="line"/> shows whole inside the row it's in, right of <paramref name="beside"/>.
    /// </summary>
    void CheckWholeBeside(Rml::Element& line, Rml::Element& beside)
    {
        // RmlUi's layout is floats.
        constexpr float Slack = 0.5f;
        const auto left = [](Rml::Element& element) { return element.GetAbsoluteOffset(Rml::BoxArea::Border).x; };
        const auto right = [&left](Rml::Element& element)
        { return left(element) + element.GetBox().GetSize(Rml::BoxArea::Border).x; };
        CHECK(line.IsVisible(true));
        CHECK(line.GetScrollWidth() <= line.GetClientWidth() + Slack);
        CHECK(right(line) <= right(*line.GetParentNode()) + Slack);
        CHECK(right(beside) <= left(line) + Slack);
    }

    /// <summary>
    /// Whether RmlUi draws <paramref name="text"/> cut in <paramref name="element"/>, which cuts what it has no room for: by
    /// its own measure (ElementText's), the least part of a pixel short.
    /// </summary>
    bool IsCut(Rml::Element& element, std::string_view text)
    {
        return static_cast<float>(Rml::ElementUtilities::GetStringWidth(&element, std::string(text))) >
               element.GetBox().GetSize(Rml::BoxArea::Padding).x;
    }

    /// <summary>
    /// Port-only (Redux HD): the results of a match of six, the five other players' names in the match's own list all
    /// <paramref name="name"/>, before any has chosen and with REMATCH beside each: the line stands whole at its row's end,
    /// each name still there and giving way to it (whole itself if the row has room for all: <paramref name="fits"/>), and
    /// the results' own screen (the mission's) has nothing spilling, at 4:3, 16:9 and 21:9, and at an interface size of
    /// 1.25. A picture of each in <paramref name="look"/>'s name, asked for.
    /// </summary>
    void CheckLineWholeOnResultsOfSix(std::string_view name, bool fits, std::string_view look)
    {
        constexpr size_t PlayersMost = 6;
        // The match's players' ids, none of the session's own.
        constexpr uint32_t FirstOfSix = 9000;
        constexpr std::array<MCMenusPictures::MCWindowSize, 4> Windows{
            {{640, 480}, {1280, 720}, {1680, 720}, {2560, 1440}}};
        const std::span<const MCRematch::MCPlayer> now = MCRematch::Players();
        const std::vector<MCRematch::MCPlayer> match(now.begin(), now.end());
        std::vector<MCRematch::MCPlayer> six(PlayersMost, MCRematch::MCPlayer{.Name = std::string(name)});
        six.front().Me = true;

        for (size_t player = 0; player < six.size(); player++)
        {
            six[player].HeardFrom = FirstOfSix + static_cast<uint32_t>(player);
        }

        MCDisplay& display = *MCInput::Display();
        int width = 0;
        int height = 0;
        REQUIRE(SDL_GetWindowSizeInPixels(&display.Window(), &width, &height));
        const MCRmlLayer& mission = MCMenusPictures::GameMenus().Mission();

        for (const bool chosen : {false, true})
        {
            MCRematch::MatchStarts(six);

            for (const MCRematch::MCPlayer& player : six)
            {
                if (chosen && !player.Me)
                {
                    MCRematch::Heard(player.HeardFrom, std::to_underlying(MCRematch::MCChoice::Rematch));
                }
            }

            for (const auto& [windowWidth, windowHeight] : Windows)
            {
                const MCTest::Scope scope(
                    std::format("{}x{}, {}", windowWidth, windowHeight, chosen ? "chosen" : "none chosen"));
                REQUIRE(MCMenusPictures::SetWindowPixels(display, windowWidth, windowHeight));
                Settle();
                const MCResultsScreen& results = MCResultsMenu::Screen()->get();

                if (MCTest::Option("shots").has_value())
                {
                    SaveWindowShot(std::format("results of six {} {} {}x{}{}", look, name, windowWidth, windowHeight,
                                               chosen ? " chosen" : ""));
                }

                // CLASSIC paints it (each frame's own check: nothing cut, nothing over anything): the line whole, and the
                // names there's room for.
                if (const MCOptionalRef<MCResultsClassic> classic = results.Classic(); classic.has_value())
                {
                    const std::vector<std::string> words = classic->get().Seen().Words;
                    CHECK(std::ranges::contains(words, results.ChoicesSaid()));
                    CHECK((!fits || std::ranges::count(words, name) == PlayersMost - 1));
                    continue;
                }

                Rml::Element* row = MCRemadeTest::Find(results, "choices");
                REQUIRE(row != nullptr);
                Rml::Element* line = row->QuerySelector(".said");
                REQUIRE(line != nullptr);
                Rml::ElementList others;
                row->QuerySelectorAll(others, ".who");
                // (The hidden element that the list's rows are made from is among them.)
                std::erase_if(others, [](Rml::Element* other) { return !other->IsVisible(); });
                REQUIRE_EQ(others.size(), PlayersMost - 1);
                CheckWholeBeside(*line, *others.back());
                CHECK(std::ranges::all_of(others, [](Rml::Element* other)
                                          { return other->GetFirstChild()->GetBox().GetSize().x > 0.0f; }));
                CHECK((!fits || std::ranges::none_of(others, [&name](Rml::Element* other)
                                                     { return IsCut(*other->GetFirstChild(), name); })));
                CHECK_EQ(MCRmlChecks::BoxProblems(mission.Context()) +
                             MCRmlChecks::Illegible(mission.Context(), mission.Unit()),
                         "");
            }
        }

        REQUIRE(MCMenusPictures::SetWindowPixels(display, width, height));
        MCRematch::MatchStarts(match);
        Settle();
    }

    /// <summary>
    /// Port-only (Redux HD): MODERN's planning in a match of six, each name as long as the host's: at every window the
    /// players' reports name, the line stands whole at the bar's right, the teams' names giving way to it.
    /// </summary>
    void CheckLineWholeBesideSix(MCCampaignScreen& screen)
    {
        constexpr int32_t PlayersATeam = 3;
        REQUIRE(screen.Document().has_value());
        Rml::ElementDocument& document = screen.Document()->get();
        Rml::ElementList teams;
        document.QuerySelectorAll(teams, ".players .team");
        REQUIRE_EQ(teams.size(), size_t{2});

        for (Rml::Element* team : teams)
        {
            for (int32_t player = 1; player < PlayersATeam; ++player)
            {
                team->AppendChild(team->QuerySelector(".player")->Clone());
            }
        }

        Rml::Element* line = document.QuerySelector(".players .lost-link");
        REQUIRE(line != nullptr);

        for (const MCMenusPictures::MCWindowSize& window : MCMenusPictures::PlayersWindows)
        {
            const MCTest::Scope scope(std::format("{}x{}", window.Width, window.Height));
            MCMenusPictures::MenusAt(window);
            CheckWholeBeside(*line, *teams.back());
        }
    }

    /// <summary>
    /// Port-only (Redux HD): a screen's line with its host's name the longest there is, and the widest: whole, nothing over
    /// anything else or past its room at every window the players' reports name (the remade screens'), nor beside five other
    /// players' as long on the results; CLASSIC's ticker, as wide as 1998's at 4:3, without the name where it has no room
    /// for it.
    /// </summary>
    void CheckLongNameFits(MCPlayerAt at, MCFidpPlayer& host, bool classic)
    {
        const std::string name = host.Name;

        for (const std::string_view longest : {"WOLFHOUND LEADER", "WWWWWWWWWWWWWWWW"})
        {
            host.Name = std::string(longest);
            Settle();
            const std::string line = ReadWhere(at);
            const MCTest::Scope scope(line);
            CHECK((line.contains(longest) ||
                   (classic && at == MCPlayerAt::Planning && line == "Reconnecting to the host's game...")));

            if (at == MCPlayerAt::Results)
            {
                CheckLineWholeOnResultsOfSix(longest, false, LookOf(classic));
            }
            else if (!classic)
            {
                CHECK_EQ(MCMenusPictures::MenusProblems(), "");
            }
        }

        if (!classic && at == MCPlayerAt::Planning)
        {
            CheckLineWholeBesideSix(MCCampaignMenu::Screen()->get());
        }

        host.Name = name;
        Settle();

        if (at == MCPlayerAt::Results)
        {
            CheckLineWholeOnResultsOfSix("DAN", true, LookOf(classic));
        }
    }

    /// <summary>
    /// Port-only (Redux HD; the user's, 23 Dec: "Show it"): this game's own link to BOB's breaks, its player
    /// <paramref name="at"/>, the menus and the battle in <paramref name="style"/>: nothing at first, then "Reconnecting to
    /// BOB's game..." where the screen says what it waits for (the battle's chat: once), until this game hosts his or gives
    /// it up (<paramref name="ends"/>), which reads as it always has.
    /// </summary>
    void CheckReconnecting(std::string_view port, MCPlayerAt at, MCInterfaceStyle style, MCLinkWait ends)
    {
        // Longer than the silence that has the battle's chat say that it waits for the host.
        constexpr auto SilentHost = std::chrono::milliseconds(MCMultiPlayer::HostSilentMs + 500);
        const bool classic = style == MCInterfaceStyle::Classic;
        const std::string shot = std::format("reconnecting {} {}", std::to_underlying(at), LookOf(classic));
        const MCTest::Scope scope(shot);
        MCTestGame::BootOptions.MenusStyle = style;
        MCTestGame::BootOptions.BattleStyle = style;
        MCServiceScript::ListScript list;
        MCFakeGames::MCFakeGamesService service;
        const MCInternetSpots::MCServicesScope services(list, service);
        MCInternetSpots::LinksOnLoopback();
        const MCTestGame::SaveGameCleanup saves;
        std::optional<MCTest::ExpectAssert> campaign;

        if (at == MCPlayerAt::Battle)
        {
            // The campaign mission's pilots follow the orders it gave them, which a match's guest leaves to the server.
            campaign.emplace("mainDecisionTree: client", MCTest::ExpectAssert::AnyCount);
        }

        Host bob;
        MCSessionManager& manager = IntoBobsGame(bob, port, at);
        // (Kept past the session's end, which lets go of it.)
        const std::shared_ptr<MCMultiPlayer> match = MultiPlayer();
        MCInternetSpots::MCBobsGame bobsGame;
        JoinBobsInternetGame(manager, bobsGame);
        // The computer's clock, which a wait can be skipped on, and which can be held.
        const auto skipped = std::make_shared<uint64_t>(0);
        const auto held = std::make_shared<std::optional<uint64_t>>();
        manager.DirectPlay->SetClockForTests([skipped, held] { return held->value_or(SDL_GetTicks()) + *skipped; });
        // (F7 changes the look, and the room's letters with it.)
        const auto reads = [&]
        {
            return ReadWhere(at).contains(MCMenusStyle::Classic() && at == MCPlayerAt::Room ? ReconnectingToBobCapitals
                                                                                            : ReconnectingToBob);
        };

        const auto says = [at] { return SaysReconnecting(ReadWhere(at)); };
        const auto waits = [] { return TimesInChat("Waiting for BOB's game."); };

        if (at == MCPlayerAt::Room || at == MCPlayerAt::Planning)
        {
            CHECK_EQ(MCMenusStyle::Classic(), classic);
        }

        // His game speaks up to its end, as one does with its pings.
        BobSaysWhatItHas(bob, manager);
        Settle();
        CHECK(!says());
        const ptrdiff_t waited = waits();

        bob.HandOn();
        REQUIRE(SettleUntil([&] { return manager.DirectPlay->RollingOver(); }));
        CHECK(!says());
        REQUIRE(SettleUntil(reads));
        CHECK(!manager.Internet->Hosting());

        if (MCTest::Option("shots").has_value())
        {
            MCTestGuest::CoopFramesShot(shot);
        }

        if (at != MCPlayerAt::Battle)
        {
            const std::shared_ptr<MCFidpPlayer> host = manager.GetPlayer(bob.Id());
            REQUIRE(host != nullptr);
            // The wait stands still meanwhile: on a busy computer all those windows take longer than it.
            *held = SDL_GetTicks();
            CheckLongNameFits(at, *host, classic);
            *skipped -= SDL_GetTicks() - **held;
            held->reset();
        }

        // F7 in the middle of it: the other look says it too, and this one again.
        if (at == MCPlayerAt::Room || at == MCPlayerAt::Planning)
        {
            for (const bool other : {true, false})
            {
                RealKey(SDL_SCANCODE_F7);
                Settle();
                CHECK_EQ(MCMenusStyle::Classic(), classic != other);
                CHECK(reads());
            }
        }

        // The results of a co-op mission that ended with its host's game have nothing to come back to: DONE alone.
        if (at == MCPlayerAt::Results)
        {
            match->CoopHostGone = true;
            Settle();
            CHECK(!says());
            match->CoopHostGone = false;
            Settle();
            CHECK(reads());
        }

        // The battle's chat says it once, and not that it waits for a silent host too, his link known to be gone.
        if (at == MCPlayerAt::Battle)
        {
            const auto said = std::chrono::steady_clock::now();
            REQUIRE(SettleUntil([&] { return std::chrono::steady_clock::now() - said > SilentHost; }));
            CHECK_EQ(TimesInChat(ReconnectingToBob), ptrdiff_t{1});
            CHECK_EQ(waits(), waited);
        }

        if (ends == MCLinkWait::NewHost)
        {
            service.HostSilent = true;
            REQUIRE(SettleUntil([&] { return manager.Internet->Place().has_value(); }));
            Settle();
            CHECK(InSession());
            CHECK((at == MCPlayerAt::Battle || !says()));
        }
        else
        {
            *skipped = static_cast<uint64_t>(MCSessionManager::InternetRolloverWait.count());
            REQUIRE(SettleUntil([] { return !InSession(); }));
            Settle();

            if (at == MCPlayerAt::Results)
            {
                CHECK(Mission()->State == MCMissionState::Results);
                CHECK(!says());
            }
            else
            {
                CHECK_EQ(DialogText(), std::string("Lost the connection to BOB's game."));
            }
        }

        // (Before the stand-in service goes: its game's sockets are to it.)
        manager.LeaveSession();
        IsMPlayerGame = false;
    }

    /// <summary>
    /// Port-only (Redux HD): this game's player in the room, BOB's game gone from it: whether the room says that it's
    /// reconnecting, in any frame until <paramref name="done"/> and for longer than it waits before saying so after.
    /// </summary>
    bool RoomSaysReconnecting(const std::function<bool()>& done)
    {
        bool read = false;
        const auto looked = [&read](const std::function<bool()>& until)
        {
            return SettleUntil(
                [&]
                {
                    read = read || SaysReconnecting(ReadWhere(MCPlayerAt::Room));
                    return until();
                });
        };

        REQUIRE(looked(done));
        const auto since = std::chrono::steady_clock::now();
        REQUIRE(looked([&] { return std::chrono::steady_clock::now() - since > 2 * MCDirectPlay::ReconnectingAfter; }));
        return read;
    }
}

/// <summary>
/// Port-only (Redux HD; <see cref="CheckReconnecting"/>): in the room, at its foot. Red before: the room
/// stood as it was for the half minute, and then was gone.
/// </summary>
TEST_CASE_ISOLATED("game: a guest whose link to its internet host is gone reads that it's reconnecting, in the room")
{
    if (MCTestGame::Available())
    {
        CheckReconnecting("28508", MCPlayerAt::Room, MCInterfaceStyle::Modern, MCLinkWait::NewHost);
    }
}

/// <summary>Port-only (Redux HD): the same in CLASSIC, whose foot has 1998's capitals.</summary>
TEST_CASE_ISOLATED(
    "game: a guest whose link to its internet host is gone reads that it's reconnecting, in the room in CLASSIC")
{
    if (MCTestGame::Available())
    {
        CheckReconnecting("28510", MCPlayerAt::Room, MCInterfaceStyle::Classic, MCLinkWait::GivenUp);
    }
}

/// <summary>Port-only (Redux HD): the same in the planning, on MODERN's bar.</summary>
TEST_CASE_ISOLATED("game: a guest whose link to its internet host is gone reads that it's reconnecting, as it plans")
{
    if (MCTestGame::Available())
    {
        CheckReconnecting("28512", MCPlayerAt::Planning, MCInterfaceStyle::Modern, MCLinkWait::GivenUp);
    }
}

/// <summary>Port-only (Redux HD): the same in CLASSIC, on its ticker.</summary>
TEST_CASE_ISOLATED(
    "game: a guest whose link to its internet host is gone reads that it's reconnecting, as it plans in CLASSIC")
{
    if (MCTestGame::Available())
    {
        CheckReconnecting("28514", MCPlayerAt::Planning, MCInterfaceStyle::Classic, MCLinkWait::NewHost);
    }
}

/// <summary>Port-only (Redux HD): the same as the battle loads, on the loading screen's foot (one look for both).</summary>
TEST_CASE_ISOLATED("game: a guest whose link to its internet host is gone reads that it's reconnecting, as it loads")
{
    if (MCTestGame::Available())
    {
        CheckReconnecting("28516", MCPlayerAt::Loading, MCInterfaceStyle::Modern, MCLinkWait::NewHost);
        MCLoadingMenu::Hide();
    }
}

/// <summary>Port-only (Redux HD): the same in the battle, once in its chat.</summary>
TEST_CASE_ISOLATED("game: a guest whose link to its internet host is gone reads that it's reconnecting, in the battle")
{
    if (MCTestGame::Available())
    {
        CheckReconnecting("28518", MCPlayerAt::Battle, MCInterfaceStyle::Modern, MCLinkWait::NewHost);
    }
}

/// <summary>Port-only (Redux HD): the same in CLASSIC.</summary>
TEST_CASE_ISOLATED(
    "game: a guest whose link to its internet host is gone reads that it's reconnecting, in the battle in CLASSIC")
{
    if (MCTestGame::Available())
    {
        CheckReconnecting("28520", MCPlayerAt::Battle, MCInterfaceStyle::Classic, MCLinkWait::GivenUp);
    }
}

/// <summary>Port-only (Redux HD): the same on the match's results, which stay up once it's given up.</summary>
TEST_CASE_ISOLATED("game: a guest whose link to its internet host is gone reads that it's reconnecting, on its results")
{
    if (MCTestGame::Available())
    {
        CheckReconnecting("28522", MCPlayerAt::Results, MCInterfaceStyle::Modern, MCLinkWait::NewHost);
    }
}

/// <summary>Port-only (Redux HD): the same in CLASSIC.</summary>
TEST_CASE_ISOLATED(
    "game: a guest whose link to its internet host is gone reads that it's reconnecting, on its results in CLASSIC")
{
    if (MCTestGame::Available())
    {
        CheckReconnecting("28524", MCPlayerAt::Results, MCInterfaceStyle::Classic, MCLinkWait::GivenUp);
    }
}

/// <summary>
/// Port-only (Redux HD): an internet game's host who leaves is replaced before the guest reads anything of it: the service
/// gives this game his at once.
/// </summary>
TEST_CASE_ISOLATED("game: a guest whose internet host leaves never reads that it's reconnecting")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    MCServiceScript::ListScript list;
    MCFakeGames::MCFakeGamesService service;
    const MCInternetSpots::MCServicesScope services(list, service);
    MCInternetSpots::LinksOnLoopback();
    Host bob;
    MCSessionManager& manager = IntoBobsGame(bob, "28526", MCPlayerAt::Room);
    MCInternetSpots::MCBobsGame bobsGame;
    JoinBobsInternetGame(manager, bobsGame);
    service.HostSilent = true;
    bob.HandOn();
    CHECK(!RoomSaysReconnecting([&] { return manager.IsHost; }));
    CHECK(InSession());
    manager.LeaveSession();
}

/// <summary>
/// Port-only (Redux HD): this game was away from the games service for longer than its place there is kept, its link to BOB's
/// game up. That one goes too, CAT the next in line: this game could never hear who has his game, so its session is lost at
/// once, in the same words, and nobody reads that it's reconnecting. Red before: it said so for half a minute first.
/// </summary>
TEST_CASE_ISOLATED("game: a guest whose place on the games service is gone for good never reads that it's reconnecting")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    constexpr std::string_view Port = "28536";
    MCServiceScript::ListScript list;
    MCFakeGames::MCFakeGamesService service;
    const MCInternetSpots::MCServicesScope services(list, service);
    MCInternetSpots::LinksOnLoopback();
    Host bob;
    Guest cat("CAT");
    MCDirectPlay noHostHere;
    MCSessionManager& manager = IntoBobsGame(bob, Port, MCPlayerAt::Room,
                                             [&] { REQUIRE(cat.Join(noHostHere, std::format("127.0.0.1:{}", Port))); });
    MCInternetSpots::MCBobsGame bobsGame;
    JoinBobsInternetGame(manager, bobsGame);
    // (What a player back in touch too late is told: until then it tries on.)
    service.TellGuests(R"({"t":"expired"})");
    REQUIRE(SettleUntil([&] { return manager.Internet->Refusal() == MCServiceRefusal::PlaceGone; }));
    CHECK(InSession());

    cat.Hold(true);
    bob.HandOn();
    bool read = false;
    REQUIRE(SettleUntil(
        [&]
        {
            read = read || (RoomScreen() && SaysReconnecting(ReadWhere(MCPlayerAt::Room)));
            return !InSession();
        }));
    CHECK(!read);
    REQUIRE(SettleUntil([] { return MCTestGuest::OnInternet() || OnLan(); }));
    Settle();
    CHECK_EQ(DialogText(), std::string("Lost the connection to BOB's game."));
}

/// <summary>
/// Port-only (Redux HD): a LAN game's guest reads nothing of it, however long it waits: BOB leaves, and CAT, whose game is
/// to have his, is slow to take it.
/// </summary>
TEST_CASE_ISOLATED("game: a LAN guest who waits for the game's next host never reads that it's reconnecting")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    constexpr std::string_view Port = "28528";
    Host bob;
    Guest cat("CAT");
    MCDirectPlay noHostHere;
    MCSessionManager& manager = IntoBobsGame(bob, Port, MCPlayerAt::Room,
                                             [&] { REQUIRE(cat.Join(noHostHere, std::format("127.0.0.1:{}", Port))); });
    cat.Hold(true);
    bob.HandOn();
    CHECK(!RoomSaysReconnecting([&] { return manager.DirectPlay->RollingOver(); }));
    CHECK(manager.DirectPlay->RollingOver());
    CHECK(InSession());
    manager.LeaveSession();
}

/// <summary>
/// Port-only (SPEC-rematch.md): a guest still in battle as its host moves the room: BOB's word, then his leave, come
/// before this game's results; its battle plays on to them, and it follows his room's next session once they show.
/// </summary>
TEST_CASE_ISOLATED("game: REMATCH for every player: a LAN guest still in battle as its host moves the room follows "
                   "once its own results show")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    constexpr std::string_view Port = "28926";
    const MCTestGame::SaveGameCleanup saves;
    REQUIRE(MCTestGame::StartLogistics());
    REQUIRE(MCTestGame::StartCampaignMission());
    auto bob = std::make_unique<Host>();
    REQUIRE(bob->Open(Port, "BOB", "BOB'S GAME"));
    MCSessionManager& manager = JoinBobsMatch(*bob, Port);

    // BOB's word and his REMATCH (heard after it), then his leave, this game still in battle.
    bob->Lock();
    bob->SendRoomEnds(manager.MyPlayerID, std::to_underlying(MCRoomEnd::MCHow::Rematch));
    bob->SendTo(manager.MyPlayerID, RematchChoice(MCRematch::MCChoice::Rematch));
    REQUIRE(SettleUntil([] { return MCRematch::ChoiceOf("BOB") == MCRematch::MCChoice::Rematch; }));
    bob->Close();
    bob.reset();
    REQUIRE(SettleUntil([] { return !InSession(); }));
    CHECK(Mission()->State != MCMissionState::Results);
    REQUIRE(MultiPlayer() != nullptr);

    // Its results, the battle's session gone before them: REMATCH offered, and BOB's next session joined underneath once
    // hosted.
    const std::shared_ptr<MCResultsScreen> results = PlayToResults();
    REQUIRE(results != nullptr);
    CHECK(manager.CurrentSession() == nullptr);
    CHECK(results->RematchShown());
    auto bobNext = std::make_unique<Host>();
    REQUIRE(bobNext->Open(Port, "BOB", "BOB'S GAME"));
    REQUIRE(SettleUntil([] { return MCRoomEnd::InNextSession(); }));
    CHECK(Mission()->State == MCMissionState::Results);
    CHECK_EQ(results->ChoicesText(), std::string("BOB Rematch"));
    IsMPlayerGame = false;
}

/// <summary>
/// Port fix (Redux HD): the match's end, BOB's word that his room goes on and his leave read by one frame, as after this
/// game's window was held for a few seconds: its battle ends, with the result he said, and it follows him. Red before: his
/// leave, read last, took the end with it, and the battle stood still for good.
/// </summary>
TEST_CASE_ISOLATED(
    "game: REMATCH for every player: a LAN guest whose window is held as the match ends and its host moves "
    "the room has its results, and follows")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    constexpr std::string_view Port = "28544";
    constexpr uint32_t Result = 2;
    const MCTestGame::SaveGameCleanup saves;
    REQUIRE(MCTestGame::StartLogistics());
    REQUIRE(MCTestGame::StartCampaignMission());
    auto bob = std::make_unique<Host>();
    REQUIRE(bob->Open(Port, "BOB", "BOB'S GAME"));
    MCSessionManager& manager = JoinBobsMatch(*bob, Port);

    MCMPLongMessage end{};
    end.Header = PlainHeader(MCMPMessageType::EndScenario);
    end.Value = Result;
    bob->Lock();
    bob->SendTo(manager.MyPlayerID, end);
    bob->SendRoomEnds(manager.MyPlayerID, std::to_underlying(MCRoomEnd::MCHow::Rematch));
    bob->Close();
    bob.reset();
    const auto lost = [&held = manager.HeldInOrder]
    {
        return !held.empty() && held.back()->FromID == DPID_SYSMSG &&
               ReadLinkupMessage<DPMSG_GENERIC>(held.back()->Bytes()).dwType == DPSYS_SESSIONLOST;
    };

    const auto until = std::chrono::steady_clock::now() + MCTestGuest::AnswerWait;

    while (!lost() && std::chrono::steady_clock::now() < until)
    {
        manager.HoldMessages();
        SDL_Delay(1);
    }

    REQUIRE(lost());
    REQUIRE(Mission()->State == MCMissionState::Scenario);
    REQUIRE(SettleUntil([] { return ResultsShown() != nullptr; }));
    CHECK_EQ(ScenarioResult, Result);
    CHECK(!InSession());
    CHECK(ResultsShown()->RematchShown());

    Host bobNext;
    REQUIRE(bobNext.Open(Port, "BOB", "BOB'S GAME"));
    CHECK(SettleUntil([] { return MCRoomEnd::InNextSession(); }));
    CHECK(Mission()->State == MCMissionState::Results);
    IsMPlayerGame = false;
}

/// <summary>
/// Port-only (SPEC-rematch.md): a guest that hasn't chosen REMATCH, its host's room's next session never hosted, stops
/// trying after a minute: its REMATCH goes, its results saying it couldn't reach the room.
/// </summary>
TEST_CASE_ISOLATED("game: REMATCH for every player: a LAN guest whose host's next session never comes stops trying "
                   "after a minute, its results saying so")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    constexpr std::string_view Port = "28928";
    // FollowWait (network/MCRoomEnd.cpp).
    constexpr std::chrono::minutes FollowWait{1};
    const MCTestGame::SaveGameCleanup saves;
    REQUIRE(MCTestGame::StartLogistics());
    REQUIRE(MCTestGame::StartCampaignMission());
    ManualClock clock;
    auto bob = std::make_unique<Host>();
    REQUIRE(bob->Open(Port, "BOB", "BOB'S GAME"));
    MCSessionManager& manager = JoinBobsMatch(*bob, Port);
    const std::shared_ptr<MCResultsScreen> results = PlayToResults();
    REQUIRE(results != nullptr);

    // BOB's word, then his leave, and no next session: tries until the minute is up, then none.
    bob->Lock();
    bob->SendRoomEnds(manager.MyPlayerID, std::to_underlying(MCRoomEnd::MCHow::Rematch));
    REQUIRE(SettleUntil([] { return !InSession(); }));
    bob->Close();
    bob.reset();
    Settle();
    CHECK(results->RematchShown());
    clock.Advance(FollowWait);
    REQUIRE(SettleUntil([&] { return !results->RematchShown(); }));
    CHECK_EQ(results->ChoicesText(), std::string("BOB | Couldn't reach BOB's room."));
    CHECK(!MCRoomEnd::OffersRematchAll());
    IsMPlayerGame = false;
}

/// <summary>
/// Port-only (SPEC-rematch.md): a guest whose REMATCH never reaches its host's room is back at its games, told so, and
/// the next room it hosts there seats who joins. Red before: the game kept its match's object, in its mission still, and
/// that room seated nobody.
/// </summary>
TEST_CASE_ISOLATED("game: REMATCH for every player: a LAN guest who couldn't reach its host's room hosts its own next")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    constexpr std::string_view Port = "29347";
    constexpr std::string_view OwnPort = "29349";
    const MCTestGame::SaveGameCleanup saves;
    REQUIRE(MCTestGame::StartLogistics());
    REQUIRE(MCTestGame::StartCampaignMission());
    ManualClock clock;
    auto bob = std::make_unique<Host>();
    REQUIRE(bob->Open(Port, "BOB", "BOB'S GAME"));
    MCSessionManager& manager = JoinBobsMatch(*bob, Port);
    REQUIRE(PlayToResults() != nullptr);

    // BOB's word, then his leave, and no next session; this game's REMATCH, its wait over.
    bob->Lock();
    bob->SendRoomEnds(manager.MyPlayerID, std::to_underlying(MCRoomEnd::MCHow::Rematch));
    REQUIRE(SettleUntil([] { return !InSession(); }));
    bob->Close();
    bob.reset();
    MCRoomEnd::Rematch();
    Settle();
    clock.Advance(MCLobbyUpdate::RejoinWait);
    REQUIRE(SettleUntil([] { return OnLan(); }));
    IsMPlayerGame = false;
    CHECK_EQ(DialogText(), std::string("Couldn't reach BOB's room."));
    PressDialogOk();
    REQUIRE(MultiPlayer() != nullptr);
    CHECK(!MultiPlayer()->InMission);

    // Its own room, hosted from there: CAL joins it and is seated.
    HostFromLan(OwnPort);
    Guest cal("CAL", MCMatchRule::Supported);
    CHECK(MCTestGuest::JoinSeatingInPlace(cal, std::format("127.0.0.1:{}", OwnPort)));
    cal.Leave();
}

namespace
{
    /// <summary>The flags of a session a game hosts: another game can take it over (SPEC-host-rollover.md).</summary>
    constexpr uint32_t GameSessionFlags = DPSESSION_KEEPALIVE | DPSESSION_MIGRATEHOST;

    /// <summary>Port-only (SPEC-rematch.md): <paramref name="name"/>'s game, of this build, in this game's session.</summary>
    std::unique_ptr<Guest> JoinAs(std::string_view name, std::string_view address)
    {
        MCSessionManager& manager = *MultiPlayer()->SessionManager;
        auto guest = std::make_unique<Guest>(std::string(name), MCMatchRule::Supported);
        guest->SayItHas(MCMatchFeature::Supported);
        REQUIRE(guest->Join(*manager.DirectPlay, address));
        REQUIRE(SettleUntil([&] { return manager.GetPlayer(guest->Id()) != nullptr; }));
        return guest;
    }

    /// <summary>Port-only (SPEC-rematch.md): <paramref name="guest"/>'s game leaves this game's session.</summary>
    void LeaveSession(Guest& guest)
    {
        guest.Leave();
        REQUIRE(SettleUntil([&] { return MultiPlayer()->SessionManager->GetPlayer(guest.Id()) == nullptr; }));
    }

    /// <summary>
    /// Port-only (SPEC-rematch.md): this game's match on <paramref name="address"/> with the players
    /// <paramref name="names"/> (the campaign mission standing in for it), <paramref name="started"/> done as it starts,
    /// played to its results: they've left the battle's session on its word, and the room's next session is hosted under
    /// them.
    /// </summary>
    void HostNextSession(const std::string& address, std::initializer_list<std::string_view> names,
                         const std::function<void(std::span<const std::unique_ptr<Guest>>)>& started = {})
    {
        REQUIRE(MCTestGame::StartLogistics());
        REQUIRE(MCTestGame::StartCampaignMission());
        HostMatchRoom(address);
        std::vector<std::unique_ptr<Guest>> guests;

        for (const std::string_view name : names)
        {
            guests.push_back(JoinAs(name, address));
        }

        MCRoomEnd::MatchStarts();

        if (started != nullptr)
        {
            started(guests);
        }

        MultiPlayer()->InMission = true;
        IsMPlayerGame = true;
        REQUIRE(PlayToResults() != nullptr);
        REQUIRE(SettleUntil(
            [&]
            {
                return std::ranges::none_of(guests, [](const std::unique_ptr<Guest>& guest)
                                            { return guest->RoomEnds().empty(); });
            }));

        for (const std::unique_ptr<Guest>& guest : guests)
        {
            guest->Leave();
        }

        REQUIRE(SettleUntil([] { return MCRoomEnd::InNextSession(); }));
    }

    /// <summary>
    /// Port-only (SPEC-rematch.md): each team's players by slot, as the match's room had them at START (a test's match
    /// starts with no room on the screen).
    /// </summary>
    void SeatAtStart(std::initializer_list<uint32_t> team1, std::initializer_list<uint32_t> team2,
                     std::string_view mission = {})
    {
        MCRoomPicks picks{.Mission = std::string(mission)};
        std::ranges::copy(team1, picks.Team1.begin());
        std::ranges::copy(team2, picks.Team2.begin());
        MCRoomEnd::SetMatchPicks(picks);
    }

    /// <summary>
    /// CAL and DAN join the match <paramref name="host"/> hosts at <paramref name="address"/> and start it with this game's
    /// ANN, CAL on her team and DAN on the host's.
    /// </summary>
    void SeatCalAndDan(Host& host, const std::string& address, std::vector<std::unique_ptr<Guest>>& played)
    {
        MCMultiPlayer& match = *MultiPlayer();

        for (const std::string_view name : {"CAL", "DAN"})
        {
            played.push_back(JoinAs(name, address));
            match.LearnFeatures(played.back()->Id(), MCMatchFeature::Supported, "the test");
        }

        // The match's players are these from its start.
        MCRoomEnd::MatchStarts();
        SeatAtStart({host.Id(), played[1]->Id()}, {match.SessionManager->MyPlayerID, played[0]->Id()});
    }

    /// <summary>Port-only (SPEC-rematch.md): this game's REMATCH in the room's next session: its room opens on it.</summary>
    void OpenRematchRoom()
    {
        MCRoomEnd::Rematch();
        REQUIRE(SettleUntil([] { return GlobalLog() != nullptr && OnScreen(MCMenuScreens::Room()); }));
        IsMPlayerGame = false;
        Settle();
    }
}

/// <summary>
/// Port-only (SPEC-rematch.md): a match's player who left its rematch (CAL's DONE, DAN's game closed on its results) and
/// joins the room again before START, the host still on its results or its room open, is seated as any newcomer: nobody is
/// on the results. Red before: the room showed them "On results" and gave them no seat, and START removed them.
/// </summary>
TEST_CASE_ISOLATED("game: REMATCH for every player: a player who had left the rematch joins its room again and is "
                   "seated")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    constexpr std::string_view Address = "127.0.0.1:29351";
    const MCTestGame::SaveGameCleanup saves;
    HostNextSession(std::string(Address), {"ANN", "CAL", "DAN"});
    const uint32_t host = MultiPlayer()->SessionManager->MyPlayerID;
    const std::unique_ptr<Guest> ann = JoinAs("ANN", Address);
    const std::unique_ptr<Guest> cal = JoinAs("CAL", Address);
    const std::unique_ptr<Guest> dan = JoinAs("DAN", Address);
    ann->SendTo(host, RematchChoice(MCRematch::MCChoice::Rematch));
    cal->SendTo(host, RematchChoice(MCRematch::MCChoice::Done));
    REQUIRE(SettleUntil(
        []
        {
            return MCRematch::ChoiceOf("ANN") == MCRematch::MCChoice::Rematch &&
                   MCRematch::ChoiceOf("CAL") == MCRematch::MCChoice::Done;
        }));
    LeaveSession(*cal);
    LeaveSession(*dan);

    // DAN's game back while the host is still on its results: seated as its room opens.
    const std::unique_ptr<Guest> danAgain = JoinAs("DAN", Address);
    OpenRematchRoom();
    CHECK(MCTestGuest::RoomShows(ann->Id()));
    CHECK(MCTestGuest::RoomShows(danAgain->Id()));

    // CAL back in the open room.
    Guest calAgain("CAL", MCMatchRule::Supported);
    calAgain.SayItHas(MCMatchFeature::Supported);
    CHECK(MCTestGuest::JoinSeatingInPlace(calAgain, Address));
    CHECK(!MCRoomEnd::AnyOnResults());
    CHECK(MCRoomEnd::AwayPlaces().empty());
    CHECK(MCRoomEnd::StartQuestion().empty());
}

/// <summary>
/// Port-only (SPEC-rematch.md): a host's LEAVE from its rematch's room lets the match go: ANN, who had pressed DONE, is
/// just another player in the next room, one of hers this game joins or one this game hosts. Red before: every room after
/// it showed her "On results", and this game's gave her no seat. Nor is a place kept in the next room for CAL, who chose
/// REMATCH and wasn't back yet. Red before: for the rest of his 30 s it waited for him, START asking first.
/// </summary>
TEST_CASE_ISOLATED("game: REMATCH for every player: a rematch's room left by its LEAVE keeps nothing of the match for "
                   "the next room")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    constexpr std::string_view AnnsPort = "29355";
    constexpr std::string_view NextPort = "29357";
    const std::string address = "127.0.0.1:29353";
    const MCTestGame::SaveGameCleanup saves;
    HostNextSession(address, {"ANN", "CAL"});
    const uint32_t host = MultiPlayer()->SessionManager->MyPlayerID;
    const std::unique_ptr<Guest> ann = JoinAs("ANN", address);
    const std::unique_ptr<Guest> cal = JoinAs("CAL", address);
    ann->SendTo(host, RematchChoice(MCRematch::MCChoice::Done));
    cal->SendTo(host, RematchChoice(MCRematch::MCChoice::Rematch));
    REQUIRE(SettleUntil(
        []
        {
            return MCRematch::ChoiceOf("ANN") == MCRematch::MCChoice::Done &&
                   MCRematch::ChoiceOf("CAL") == MCRematch::MCChoice::Rematch;
        }));
    LeaveSession(*ann);
    LeaveSession(*cal);
    OpenRematchRoom();
    CHECK(MCLobbyUpdate::KeepsPlaceOf("CAL"));
    MCTestGuest::PressInRoom("leave");
    REQUIRE(SettleUntil([] { return OnLan(); }));
    CHECK(!MCRoomEnd::InNextSession());
    CHECK(!MCRematch::Kept());
    CHECK(MCLobbyUpdate::StartWaitsLine().empty());
    CHECK(MCLobbyUpdate::StartQuestion().empty());

    // ANN's own room, joined from the LAN games.
    Host annsRoom;
    REQUIRE(annsRoom.Open(AnnsPort, "ANN", "ANN'S GAME"));
    JoinFromLan(AnnsPort, "COMMANDER");
    CHECK(!MCRoomEnd::OnResults(annsRoom.Id()));
    CHECK(MCRoomEnd::AwayPlaces().empty());
    MCTestGuest::PressInRoom("leave");
    REQUIRE(SettleUntil([] { return OnLan(); }));
    annsRoom.Close();

    // This game's next room, ANN joining it.
    HostFromLan(NextPort);
    Guest again("ANN", MCMatchRule::Supported);
    again.SayItHas(MCMatchFeature::Supported);
    CHECK(MCTestGuest::JoinSeatingInPlace(again, std::format("127.0.0.1:{}", NextPort)));
    CHECK(MCRoomEnd::StartQuestion().empty());
    again.Leave();
}

namespace
{
    /// <summary>
    /// Port-only (SPEC-rematch.md): <paramref name="bob"/>'s word at the results that his room goes on to its next session,
    /// which this game leaves the battle's on (<paramref name="manager"/>); his game's gone from it then.
    /// </summary>
    void BobMovesHisRoom(std::unique_ptr<Host>& bob, const MCSessionManager& manager)
    {
        bob->Lock();
        bob->SendRoomEnds(manager.MyPlayerID, std::to_underlying(MCRoomEnd::MCHow::Rematch));
        REQUIRE(SettleUntil([] { return !InSession(); }));
        bob->Close();
        bob.reset();
    }

    /// <summary>
    /// Port-only (SPEC-rematch.md): BOB's match on <paramref name="port"/> with this game in it as ANN (the campaign mission
    /// standing in for it), <paramref name="played"/> done as it starts, played to its results; then his room's next
    /// session, this game in it on its results, its number there not come yet: BOB's game there.
    /// </summary>
    std::unique_ptr<Host> FollowBobsUnnumbered(std::string_view port, const std::function<void(Host& bob)>& played)
    {
        auto bob = std::make_unique<Host>();
        REQUIRE(bob->Open(port, "BOB", "BOB'S GAME"));
        MCSessionManager& manager = JoinBobsMatch(*bob, port);
        played(*bob);
        REQUIRE(PlayToResults() != nullptr);
        BobMovesHisRoom(bob, manager);
        auto bobNext = std::make_unique<Host>();
        bobNext->MakesGroups();
        REQUIRE(bobNext->Open(port, "BOB", "BOB'S GAME", GameSessionFlags));
        REQUIRE(SettleUntil([] { return MCRoomEnd::InNextSession(); }));
        return bobNext;
    }

    /// <summary>
    /// Port-only (SPEC-rematch.md): the same (<see cref="FollowBobsUnnumbered"/>), BOB's game having numbered this one and
    /// set it up.
    /// </summary>
    std::unique_ptr<Host> FollowBobsNextSession(std::string_view port, const std::function<void(Host& bob)>& played)
    {
        std::unique_ptr<Host> bobNext = FollowBobsUnnumbered(port, played);
        MCSessionManager& manager = *MultiPlayer()->SessionManager;
        const uint32_t ann = manager.MyPlayerID;
        bobNext->SendNumbers(ann, {bobNext->Id(), ann});
        REQUIRE(SettleUntil([&] { return manager.ServerID == bobNext->Id() && manager.HasPlayerNumber; }));
        bobNext->SendSetup(ann);
        return bobNext;
    }

    /// <summary>
    /// Port-only (SPEC-rematch.md): the same (<see cref="FollowBobsNextSession"/>), BOB leaving it to this game at once
    /// (his DONE), what he sent it as it joined coming with his leave.
    /// </summary>
    MCSessionManager& TakeBobsNextSession(std::string_view port, const std::function<void(Host& bob)>& played)
    {
        const std::unique_ptr<Host> bobNext = FollowBobsNextSession(port, played);
        MCSessionManager& manager = *MultiPlayer()->SessionManager;
        bobNext->HandOn();
        REQUIRE(SettleUntil([&] { return manager.IsHost && manager.ServerID == manager.MyPlayerID; }));
        CHECK(Mission()->State == MCMissionState::Results);
        return manager;
    }
}

/// <summary>
/// Port-only (Redux HD): the room's next session, this game in it on its results, passes from BOB's game to CAT's, and then
/// CAT's goes too, nobody given its game: the results say "Reconnecting to CAT's game..." and then that the connection to
/// CAT's game is lost. Red before: to BOB's, whom it had followed.
/// </summary>
TEST_CASE_ISOLATED(
    "game: REMATCH for every player: the results name one host as the link to the next session's goes and "
    "as it's given up")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    constexpr std::string_view Port = "28534";
    MCServiceScript::ListScript list;
    MCFakeGames::MCFakeGamesService service;
    const MCInternetSpots::MCServicesScope services(list, service);
    MCInternetSpots::LinksOnLoopback();
    const MCTestGame::SaveGameCleanup saves;
    REQUIRE(MCTestGame::StartLogistics());
    REQUIRE(MCTestGame::StartCampaignMission());
    auto bob = std::make_unique<Host>();
    REQUIRE(bob->Open(Port, "BOB", "BOB'S GAME"));
    MCSessionManager& manager = JoinBobsMatch(*bob, Port);
    const std::shared_ptr<MCResultsScreen> results = PlayToResults();
    REQUIRE(results != nullptr);
    BobMovesHisRoom(bob, manager);

    // CAT is in his next session before this game, so it's hers as he leaves it.
    Host bobNext;
    REQUIRE(bobNext.Open(Port, "BOB", "BOB'S GAME", GameSessionFlags));
    auto cat = std::make_unique<Guest>("CAT");
    MCDirectPlay noHostHere;
    REQUIRE(cat->Join(noHostHere, std::format("127.0.0.1:{}", Port)));
    REQUIRE(SettleUntil([] { return MCRoomEnd::InNextSession(); }));
    const uint32_t cats = cat->Id();
    bobNext.HandOn();
    REQUIRE(SettleUntil([&] { return manager.DirectPlay->IsSessionHostPlayer(cats); }));

    // On the internet from here, where this game asks the service for her game as it goes, and isn't given it.
    MCInternetSpots::MCBobsGame bobsGame;
    JoinBobsInternetGame(manager, bobsGame);
    const auto skipped = std::make_shared<uint64_t>(0);
    manager.DirectPlay->SetClockForTests([skipped] { return SDL_GetTicks() + *skipped; });
    cat.reset();
    REQUIRE(SettleUntil([&] { return SaysReconnecting(results->ChoicesText()); }));
    CHECK(results->ChoicesText().contains("Reconnecting to CAT's game..."));
    *skipped = static_cast<uint64_t>(MCSessionManager::InternetRolloverWait.count());
    REQUIRE(SettleUntil([] { return !InSession(); }));
    Settle();
    CHECK(Mission()->State == MCMissionState::Results);
    CHECK(results->ChoicesText().contains("Lost the connection to CAT's game."));
    IsMPlayerGame = false;
}

/// <summary>
/// Port fix (Redux HD): the host takes ANN off her team in the rematch's room while CAL is on his results. CAL's REMATCH
/// puts him alone back on his team: she stays off it, in the room and in the session, and CAL's game, whose room opens
/// drawn from the match, is told so. Red before: every player of the match was put back by name as any came back.
/// </summary>
TEST_CASE_ISOLATED("game: REMATCH for every player: a player the host took off a team stays off as another comes back")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    const std::string address = "127.0.0.1:29617";
    const MCTestGame::SaveGameCleanup saves;
    HostNextSession(address, {"ANN", "CAL"}, [](std::span<const std::unique_ptr<Guest>> guests)
                    { SeatAtStart({MultiPlayer()->SessionManager->MyPlayerID}, {guests[0]->Id(), guests[1]->Id()}); });
    const uint32_t host = MultiPlayer()->SessionManager->MyPlayerID;
    const std::unique_ptr<Guest> ann = JoinAs("ANN", address);
    const std::unique_ptr<Guest> cal = JoinAs("CAL", address);
    ann->SendTo(host, RematchChoice(MCRematch::MCChoice::Rematch));
    ann->SendSeatsInPlace(host);
    REQUIRE(SettleUntil([] { return MCRematch::ChoiceOf("ANN") == MCRematch::MCChoice::Rematch; }));
    OpenRematchRoom();
    MCRoomModel& room = GlobalLog()->Room;
    REQUIRE(SettleUntil([&] { return room.Team2Players[0] == ann->Id(); }));
    CHECK(TeamsAre({host}, {ann->Id()}));
    room.AssignPlayer(ann->Id(), MCRoomModel::NoTeam, 0, false);
    CHECK(TeamsAre({host}, {}));

    cal->Watch(MCMPMessageType::JoinTeam);
    cal->SendTo(host, RematchChoice(MCRematch::MCChoice::Rematch));
    cal->SendSeatsInPlace(host);
    REQUIRE(SettleUntil([&] { return room.Team2Players[1] == cal->Id(); }));
    Settle();
    CHECK_EQ(room.Team2Players[0], MCRoomModel::NoPlayer);
    CHECK(TeamsAre({host}, {cal->Id()}));
    CHECK(SettleUntil(
        [&]
        {
            return std::ranges::any_of(cal->Watched(MCMPMessageType::JoinTeam),
                                       [&](const std::vector<uint8_t>& message)
                                       {
                                           const auto told = ReadLinkupMessage<MCMPJoinTeamMessage>(message);
                                           return told.PlayerID == ann->Id() && told.Team == MCRoomModel::NoTeam;
                                       });
        }));
}

/// <summary>
/// Port fix (Redux HD): CAL, back in the rematch's room, is put on the other team by the host as his own room, drawn from
/// the match, puts him back on the one he had (as every game's does till its host's room opens): he's on the team the
/// room shows, alone. Red before: he was on both, so ANN shared her team's points and weight with him.
/// </summary>
TEST_CASE_ISOLATED("game: REMATCH for every player: a player the host moved is on one team, though his own room, just "
                   "open, puts him back on the other")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    const std::string address = "127.0.0.1:28121";
    const MCTestGame::SaveGameCleanup saves;
    HostNextSession(address, {"ANN", "CAL"}, [](std::span<const std::unique_ptr<Guest>> guests)
                    { SeatAtStart({MultiPlayer()->SessionManager->MyPlayerID}, {guests[0]->Id(), guests[1]->Id()}); });
    MCMultiPlayer& game = *MultiPlayer();
    const uint32_t host = game.SessionManager->MyPlayerID;
    const std::unique_ptr<Guest> ann = JoinAs("ANN", address);
    const std::unique_ptr<Guest> cal = JoinAs("CAL", address);

    for (const std::unique_ptr<Guest>& guest : std::array{std::cref(ann), std::cref(cal)})
    {
        guest->SendTo(host, RematchChoice(MCRematch::MCChoice::Rematch));
        guest->SendSeatsInPlace(host);
    }

    OpenRematchRoom();
    MCRoomModel& room = GlobalLog()->Room;
    REQUIRE(SettleUntil([&] { return room.Team2Players[0] == ann->Id() && room.Team2Players[1] == cal->Id(); }));
    room.AssignPlayer(cal->Id(), MCRoomModel::Team1, 1, false);
    cal->PutInGroup(game.ClanGroupID, cal->Id(), true);
    Settle();
    Settle();
    CHECK_EQ(room.Team1Players[1], cal->Id());
    CHECK(TeamsAre({host, cal->Id()}, {ann->Id()}));
    CHECK(game.IsMyTeammate(cal->Id()));
    CHECK(!game.IsMyTeammate(ann->Id()));
}

/// <summary>
/// Port fix (Redux HD): a match's player who comes back to the rematch's room, drops and joins again goes back to the
/// slot they had, each time; not once the host has moved them off it, nor when another has it. Red before: the slot was
/// theirs once, and from the second time on they were on no team.
/// </summary>
TEST_CASE_ISOLATED("game: REMATCH for every player: a player who drops from the rematch's room goes back to their team "
                   "each time")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    const std::string address = "127.0.0.1:29969";
    const MCTestGame::SaveGameCleanup saves;
    HostNextSession(address, {"ANN", "CAL"}, [](std::span<const std::unique_ptr<Guest>> guests)
                    { SeatAtStart({MultiPlayer()->SessionManager->MyPlayerID}, {guests[0]->Id(), guests[1]->Id()}); });
    OpenRematchRoom();
    MCRoomModel& room = GlobalLog()->Room;
    const auto joins = [&address](std::string_view name)
    {
        auto guest = std::make_unique<Guest>(std::string(name), MCMatchRule::Supported);
        guest->SayItHas(MCMatchFeature::Supported);
        REQUIRE(MCTestGuest::JoinSeatingInPlace(*guest, address));
        return guest;
    };

    for (int32_t time = 0; time < 3; time++)
    {
        const std::unique_ptr<Guest> ann = joins("ANN");
        CHECK_EQ(room.Team2Players[0], ann->Id());
        LeaveSession(*ann);
        CHECK_EQ(room.Team2Players[0], MCRoomModel::NoPlayer);
    }

    // Taken off by the host.
    std::unique_ptr<Guest> ann = joins("ANN");
    CHECK_EQ(room.Team2Players[0], ann->Id());
    room.AssignPlayer(ann->Id(), MCRoomModel::NoTeam, 0, false);
    LeaveSession(*ann);
    ann = joins("ANN");
    CHECK_EQ(room.Team2Players[0], MCRoomModel::NoPlayer);

    // Gone, and the slot given to ANN.
    std::unique_ptr<Guest> cal = joins("CAL");
    CHECK_EQ(room.Team2Players[1], cal->Id());
    LeaveSession(*cal);
    room.AssignPlayer(ann->Id(), MCRoomModel::Team2, 1, false);
    cal = joins("CAL");
    CHECK_EQ(room.Team2Players[1], ann->Id());
    CHECK_EQ(room.Team2Players[0], MCRoomModel::NoPlayer);

    // ANN gone from it: a slot is given back by whose it was at START, so not his again by her leave.
    LeaveSession(*ann);
    LeaveSession(*cal);
    cal = joins("CAL");
    CHECK(TeamsAre({MultiPlayer()->SessionManager->MyPlayerID}, {}));
}

/// <summary>
/// Port fix (Redux HD): two players of one name, on a team each, the match going back from its planning to its room: each
/// is on its own team again, by its number. Red before: by name, the first of them took the first slot, so they changed
/// teams, and the session had both on both.
/// </summary>
TEST_CASE_ISOLATED("game: two players of one name keep their own teams as a match goes back from its planning")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    constexpr std::string_view Port = "29619";
    const std::string address = std::format("127.0.0.1:{}", Port);
    REQUIRE(MCTestGame::StartLogistics());
    MCTestGuest::OpenLan();
    HostFromLan(Port);
    MCSessionManager& manager = *MultiPlayer()->SessionManager;
    const uint32_t host = manager.MyPlayerID;
    Guest first("CAL", MCMatchRule::Supported);
    Guest second("CAL", MCMatchRule::Supported);
    REQUIRE(first.Join(*manager.DirectPlay, address));
    REQUIRE(second.Join(*manager.DirectPlay, address));
    REQUIRE(SettleUntil([&] { return MCTestGuest::RoomShows(first.Id()) && MCTestGuest::RoomShows(second.Id()); }));
    MCRoomModel& room = GlobalLog()->Room;
    room.AssignPlayer(host, MCRoomModel::Team1, 0, false);
    room.AssignPlayer(second.Id(), MCRoomModel::Team1, 1, false);
    room.AssignPlayer(first.Id(), MCRoomModel::Team2, 0, false);
    CHECK(TeamsAre({host, second.Id()}, {first.Id()}));

    REQUIRE(MCRoomEnd::PlanningBackToRoom());
    Settle();
    CHECK_EQ(room.Team1Players[0], host);
    CHECK_EQ(room.Team1Players[1], second.Id());
    CHECK_EQ(room.Team2Players[0], first.Id());
    CHECK(TeamsAre({host, second.Id()}, {first.Id()}));
}

/// <summary>
/// Port fix (Redux HD): a host and his guest of one name, the guest still on the match's results as the rematch's room
/// opens: the host has his row there and his team, and the guest alone is on the results. Red before: the host took
/// himself for the other, with no row, no team and no START, and stayed so once the guest had come back.
/// </summary>
TEST_CASE_ISOLATED(
    "game: REMATCH for every player: a host is in his rematch's room though a guest of his name isn't back")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    const std::string address = "127.0.0.1:29957";
    const MCTestGame::SaveGameCleanup saves;
    HostNextSession(address, {"COMMANDER"}, [](std::span<const std::unique_ptr<Guest>> guests)
                    { SeatAtStart({MultiPlayer()->SessionManager->MyPlayerID}, {guests[0]->Id()}); });
    const uint32_t host = MultiPlayer()->SessionManager->MyPlayerID;
    const std::unique_ptr<Guest> other = JoinAs("COMMANDER", address);
    OpenRematchRoom();
    CHECK(!MCRoomEnd::OnResults(host));
    CHECK(MCRoomEnd::OnResults(other->Id()));
    CHECK(MCTestGuest::RoomShows(host));
    CHECK_EQ(GlobalLog()->Room.Team1Players[0], host);
    REQUIRE_EQ(MCRoomEnd::AwayPlaces().size(), 1u);
    CHECK_EQ(MCRoomEnd::AwayPlaces().front().Team, MCRoomModel::Team2);

    other->SendTo(host, RematchChoice(MCRematch::MCChoice::Rematch));
    other->SendSeatsInPlace(host);
    REQUIRE(SettleUntil([&] { return GlobalLog()->Room.Team2Players[0] == other->Id(); }));
    CHECK(TeamsAre({host}, {other->Id()}));
    CHECK(MCRoomEnd::AwayPlaces().empty());
}

/// <summary>
/// Port fix (Redux HD): two guests of one name, both still on the match's results as the host's room opens: both are shown
/// away, and one alone once the other is back. Red before: told apart by their numbers, not yet known, one was shown.
/// </summary>
TEST_CASE_ISOLATED("game: REMATCH for every player: two guests of one name still on the results are both shown away")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    constexpr std::string_view Address = "127.0.0.1:29963";
    const MCTestGame::SaveGameCleanup saves;
    HostNextSession(std::string(Address), {"CAL", "CAL"}, [](std::span<const std::unique_ptr<Guest>> guests)
                    { SeatAtStart({MultiPlayer()->SessionManager->MyPlayerID}, {guests[0]->Id(), guests[1]->Id()}); });
    const uint32_t host = MultiPlayer()->SessionManager->MyPlayerID;
    const std::unique_ptr<Guest> first = JoinAs("CAL", Address);
    const std::unique_ptr<Guest> second = JoinAs("CAL", Address);
    OpenRematchRoom();
    CHECK_EQ(MCRoomEnd::AwayPlaces().size(), 2u);

    for (const auto& [guest, away] : {std::pair{first.get(), size_t{1}}, std::pair{second.get(), size_t{0}}})
    {
        guest->SendTo(host, RematchChoice(MCRematch::MCChoice::Rematch));
        guest->SendSeatsInPlace(host);
        REQUIRE(SettleUntil([&] { return MCTestGuest::RoomShows(guest->Id()); }));
        CHECK_EQ(MCRoomEnd::AwayPlaces().size(), away);
    }

    CHECK(TeamsAre({host}, {first->Id(), second->Id()}));
}

/// <summary>
/// Port fix (Redux HD): ANN's room, open on the rematch before BOB's, shows her and then him in their slots at once, as
/// the match had them, but only shows him there: on the session's teams she is on hers, by her own game, and he where his
/// word puts him; it then puts her off her team, and on his, and her game counts by that. Red before: her room put them on
/// the match's teams for every game, BOB's too, whose START counted a player on the team he had taken them off.
/// </summary>
TEST_CASE_ISOLATED("game: REMATCH for every player: a guest's room drawn from the match puts nobody else on a team")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    const MCTestGame::SaveGameCleanup saves;
    REQUIRE(MCTestGame::StartLogistics());
    REQUIRE(MCTestGame::StartCampaignMission());
    const std::unique_ptr<Host> bob = FollowBobsNextSession(
        "29621", [](Host& played) { SeatAtStart({played.Id()}, {MultiPlayer()->SessionManager->MyPlayerID}); });
    const uint32_t ann = MultiPlayer()->SessionManager->MyPlayerID;
    OpenRematchRoom();
    const MCRoomModel& room = GlobalLog()->Room;
    CHECK_EQ(room.Team2Players[0], ann);
    bob->SendTo(ann, RematchChoice(MCRematch::MCChoice::Rematch));
    REQUIRE(SettleUntil([&] { return room.Team1Players[0] == bob->Id(); }));
    CHECK(TeamsAre({}, {ann}));

    bob->SendJoinTeam(ann, ann, MCRoomModel::NoTeam, 0);
    REQUIRE(SettleUntil([&] { return room.Team2Players[0] == MCRoomModel::NoPlayer; }));
    const MCMultiPlayer& game = *MultiPlayer();
    CHECK_EQ(game.TeamOf(ann), MCRoomModel::NoTeam);
    CHECK(!game.IsMyTeammate(bob->Id()));
    bob->SendJoinTeam(ann, bob->Id(), MCRoomModel::Team1, 0);
    bob->SendJoinTeam(ann, ann, MCRoomModel::Team1, 1);
    REQUIRE(SettleUntil([&] { return room.Team1Players[1] == ann; }));
    CHECK_EQ(game.TeamOf(ann), MCRoomModel::Team1);
    CHECK(game.IsMyTeammate(bob->Id()));
    CHECK_EQ(game.HomeTeamShares(), 2);
}

/// <summary>
/// Port fix (Redux HD): a 0.9.4 BOB's rematch: he takes the slot ANN's room was drawn with her in, then puts her on the
/// other team. She is on that one alone, by her own game, as a 0.9.4 guest's does it: his only adds her there. Red before:
/// she was on both, and he had half his team's points and drop weight, his lines to it hers to read.
/// </summary>
TEST_CASE_ISOLATED(
    "game: REMATCH for every player: a guest an earlier build's host moves off the team her room was drawn "
    "with is on one team")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    const MCTestGame::SaveGameCleanup saves;
    REQUIRE(MCTestGame::StartLogistics());
    REQUIRE(MCTestGame::StartCampaignMission());
    const std::unique_ptr<Host> bob = FollowBobsNextSession(
        "28746", [](Host& played) { SeatAtStart({played.Id()}, {MultiPlayer()->SessionManager->MyPlayerID}); });
    MCMultiPlayer& game = *MultiPlayer();
    const uint32_t ann = game.SessionManager->MyPlayerID;
    game.LearnFeatures(bob->Id(), MCMatchFeature::Supported & ~MCMatchFeature::TeamsBySlots, "the test");
    OpenRematchRoom();
    const MCRoomModel& room = GlobalLog()->Room;
    bob->SendTo(ann, RematchChoice(MCRematch::MCChoice::Rematch));
    REQUIRE(SettleUntil([&] { return room.Team1Players[0] == bob->Id(); }));
    CHECK(TeamsAre({}, {ann}));

    bob->PutInGroup(game.ClanGroupID, bob->Id(), true);
    bob->SendJoinTeam(ann, bob->Id(), MCRoomModel::Team2, 0);
    REQUIRE(SettleUntil([&] { return room.Team2Players[0] == bob->Id(); }));
    bob->PutInGroup(game.InnerSphereGroupID, ann, true);
    bob->SendJoinTeam(ann, ann, MCRoomModel::Team1, 0);
    REQUIRE(SettleUntil([&] { return room.Team1Players[0] == ann; }));
    Settle();
    CHECK(TeamsAre({ann}, {bob->Id()}));
}

/// <summary>
/// Port fix (Redux HD): ANN's and CAL's rooms, open on the rematch before BOB's, show them on the team they had: what she
/// says to it there reaches CAL, and not DAN on the other. Red before: her room drew her on it and put her on none, so
/// her line, TEAM on, went to everyone.
/// </summary>
TEST_CASE_ISOLATED(
    "game: REMATCH for every player: what's said to a team in a guest's room drawn from the match goes to "
    "that team alone")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    constexpr std::string_view Port = "29981";
    const std::string address = std::format("127.0.0.1:{}", Port);
    const MCTestGame::SaveGameCleanup saves;
    REQUIRE(MCTestGame::StartLogistics());
    REQUIRE(MCTestGame::StartCampaignMission());
    std::vector<std::unique_ptr<Guest>> played;
    const std::unique_ptr<Host> bob =
        FollowBobsNextSession(Port, [&](Host& host) { SeatCalAndDan(host, address, played); });
    MCMultiPlayer& game = *MultiPlayer();
    const uint32_t ann = game.SessionManager->MyPlayerID;
    OpenRematchRoom();
    const MCRoomModel& room = GlobalLog()->Room;
    REQUIRE_EQ(room.Team2Players[0], ann);
    const std::unique_ptr<Guest> cal = JoinAs("CAL", address);
    const std::unique_ptr<Guest> dan = JoinAs("DAN", address);
    cal->Watch(MCMPMessageType::Chat);
    dan->Watch(MCMPMessageType::Chat);
    // Each says REMATCH as his own room opens, and is shown where he was.
    cal->SendTo(ann, RematchChoice(MCRematch::MCChoice::Rematch));
    dan->SendTo(ann, RematchChoice(MCRematch::MCChoice::Rematch));
    REQUIRE(SettleUntil([&] { return room.Team2Players[1] == cal->Id() && room.Team1Players[1] == dan->Id(); }));

    CHECK(game.SayInChat("They'll come by the bridge.", true) == MCMultiPlayer::MCSent::Team);
    CHECK(SettleUntil([&] { return !cal->Watched(MCMPMessageType::Chat).empty(); }));
    Settle();
    CHECK(dan->Watched(MCMPMessageType::Chat).empty());
}

/// <summary>
/// Port fix (Redux HD): CAL is back in BOB's room, and off his team again by BOB's word, before ANN's game hears CAL's
/// REMATCH. He stays off it in her room, as in BOB's, as DAN comes back after him. Red before: seated by BOB's word, CAL
/// still had his slot of the match waiting for him there, and went back to it.
/// </summary>
TEST_CASE_ISOLATED(
    "game: REMATCH for every player: a guest's room keeps a player off the team its host took him off, the "
    "host's word ahead of his")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    constexpr std::string_view Port = "29983";
    const std::string address = std::format("127.0.0.1:{}", Port);
    const MCTestGame::SaveGameCleanup saves;
    REQUIRE(MCTestGame::StartLogistics());
    REQUIRE(MCTestGame::StartCampaignMission());
    std::vector<std::unique_ptr<Guest>> played;
    const std::unique_ptr<Host> bob =
        FollowBobsNextSession(Port, [&](Host& host) { SeatCalAndDan(host, address, played); });
    const uint32_t ann = MultiPlayer()->SessionManager->MyPlayerID;
    OpenRematchRoom();
    const MCRoomModel& room = GlobalLog()->Room;
    const std::unique_ptr<Guest> cal = JoinAs("CAL", address);
    REQUIRE(!MCTestGuest::RoomShows(cal->Id()));
    bob->SendJoinTeam(ann, cal->Id(), MCRoomModel::Team2, 1);
    REQUIRE(SettleUntil([&] { return room.Team2Players[1] == cal->Id(); }));
    bob->SendJoinTeam(ann, cal->Id(), MCRoomModel::NoTeam, 0);
    REQUIRE(SettleUntil([&] { return room.Team2Players[1] == MCRoomModel::NoPlayer; }));
    cal->SendTo(ann, RematchChoice(MCRematch::MCChoice::Rematch));
    REQUIRE(SettleUntil([] { return MCRematch::ChoiceOf("CAL") == MCRematch::MCChoice::Rematch; }));

    const std::unique_ptr<Guest> dan = JoinAs("DAN", address);
    dan->SendTo(ann, RematchChoice(MCRematch::MCChoice::Rematch));
    REQUIRE(SettleUntil([&] { return room.Team1Players[1] == dan->Id(); }));
    CHECK_EQ(room.Team2Players[1], MCRoomModel::NoPlayer);
}

/// <summary>
/// Port fix (Redux HD): BOB moves DAN to ANN's team and goes before his word of it reaches her: the session has DAN on
/// both teams. The room is ANN's then, and each team's players are those her room shows, alone. Red before: DAN stayed
/// on both, and her team shared its points and its weight with one player more than it had.
/// </summary>
TEST_CASE_ISOLATED("game: a room left to a guest has each team's players as it shows them")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    constexpr std::string_view Port = "29623";
    const MCTestGame::SaveGameCleanup saves;
    REQUIRE(MCTestGame::StartLogistics());
    REQUIRE(MCTestGame::StartCampaignMission());
    const std::unique_ptr<Host> bob = FollowBobsNextSession(Port, [](Host&) {});
    MCMultiPlayer& game = *MultiPlayer();
    MCSessionManager& manager = *game.SessionManager;
    const uint32_t ann = manager.MyPlayerID;
    const std::unique_ptr<Guest> dan = JoinAs("DAN", std::format("127.0.0.1:{}", Port));
    OpenRematchRoom();
    MCRoomModel& room = GlobalLog()->Room;
    bob->SendNumbers(ann, {bob->Id(), ann, dan->Id()});
    REQUIRE(SettleUntil([&] { return MCTestGuest::RoomShows(dan->Id()); }));
    bob->SendJoinTeam(ann, dan->Id(), MCRoomModel::Team1, 0);
    bob->SendJoinTeam(ann, ann, MCRoomModel::Team2, 0);
    REQUIRE(SettleUntil([&] { return room.Team2Players[0] == ann && room.Team1Players[0] == dan->Id(); }));
    REQUIRE(manager.AddPlayerToGroup(game.ClanGroupID, dan->Id()));

    bob->HandOn();
    REQUIRE(SettleUntil([&] { return game.IsHost && dan->SessionScreens() > 0; }));
    Settle();
    CHECK_EQ(room.Team1Players[0], dan->Id());
    CHECK_EQ(room.Team2Players[0], ann);
    CHECK(TeamsAre({dan->Id()}, {ann}));
    CHECK_EQ(game.HomeTeamShares(), 1);
}

/// <summary>
/// Port-only (Redux HD): this game, back first in its rematch's room, picks a co-op campaign there. ANN's REMATCH seats her
/// while her game is still on its results, which drop the seats she's told: she's told them again once her room is open.
/// Red before: told once, her game asked for no seat, and START never lit. ("Told again" went by the match just played.)
/// </summary>
TEST_CASE_ISOLATED("game: a rematch's room gone on to a co-op campaign tells a guest its seats as her room opens")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    constexpr std::string_view Address = "127.0.0.1:29373";
    const MCTestGame::KeepPrefs prefs;
    const MCTestGame::SaveGameCleanup saves;
    HostNextSession(std::string(Address), {"ANN"});
    const uint32_t host = MultiPlayer()->SessionManager->MyPlayerID;
    const std::unique_ptr<Guest> ann = JoinAs("ANN", Address);
    ann->Watch(MCMPMessageType::CoopSeats);
    OpenRematchRoom();
    REQUIRE(MCRoomEnd::OnResults(ann->Id()));
    REQUIRE(MCCoopSession::HostInRoom(MCSaves::StartFileOf(MCSaves::MCCampaign::Original), std::nullopt));

    ann->SendTo(host, RematchChoice(MCRematch::MCChoice::Rematch));
    REQUIRE(SettleUntil([&] { return !ann->Watched(MCMPMessageType::CoopSeats).empty(); }));
    Settle();
    const size_t onResults = ann->Watched(MCMPMessageType::CoopSeats).size();
    ann->SendSeatsInPlace(host);
    CHECK(SettleUntil([&] { return ann->Watched(MCMPMessageType::CoopSeats).size() > onResults; }));
}

/// <summary>
/// Port fix (Redux HD): BOB, back first in his room, picks a co-op campaign there. ANN's results are her match's still:
/// its REMATCH, which opens his room. Red before: they read what his room plays, so REMATCH went and NEXT MISSION came,
/// waiting for BOB, for a match.
/// </summary>
TEST_CASE_ISOLATED("game: REMATCH for every player: a match's results stay its own whatever its host picks in the room")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    const MCTestGame::SaveGameCleanup saves;
    REQUIRE(MCTestGame::StartLogistics());
    REQUIRE(MCTestGame::StartCampaignMission());
    const std::unique_ptr<Host> bob = FollowBobsNextSession("28574", [](Host& /*bob*/) {});
    MCMPMatchFeaturesMessage campaign{};
    campaign.Header = PlainHeader(MCMPMessageType::MatchOptions);
    campaign.Features = MCCoopNeeds;
    bob->SendTo(MultiPlayer()->SessionManager->MyPlayerID, campaign);
    REQUIRE(SettleUntil([] { return MCCoopIds::Played(); }));
    Settle();
    CHECK(MCRoomEnd::OffersRematchAll());
    CHECK(!MCRoomEnd::WaitsForHost());
    OpenRematchRoom();
    CHECK(MCRoomEnd::InNextSession());
}

namespace
{
    /// <summary>
    /// BOB's game (<paramref name="bob"/>) leaves the rematch's room this game is in to restart into an update: this game
    /// waits for him.
    /// </summary>
    void WaitForBobsUpdate(Host& bob)
    {
        bob.Lock();
        bob.SendUpdating(MultiPlayer()->SessionManager->MyPlayerID);
        REQUIRE(SettleUntil([] { return !InSession(); }));
        bob.Close();
    }
}

/// <summary>
/// Port fix (Redux HD): BOB's new version hosts a new room: ANN's game, back with him there, has nothing of the rematch
/// left. Red before: her room took itself for the rematch's still, and showed BOB on his results. The wait here is a
/// launcher's guest's, which looks for him on the network (the stand-in service carries no session): an internet guest's
/// is the same once its link is open.
/// </summary>
TEST_CASE_ISOLATED("game: a rematch's room hosted anew by its host's update keeps nothing of the match before")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    constexpr std::string_view Port = "29953";
    const MCTestGame::SaveGameCleanup saves;
    REQUIRE(MCTestGame::StartLogistics());
    REQUIRE(MCTestGame::StartCampaignMission());
    std::unique_ptr<Host> bob = FollowBobsNextSession(Port, [](Host& /*bob*/) {});
    OpenRematchRoom();
    REQUIRE(MCRoomEnd::InNextSession());
    LobbyLaunchArgs.Active = true;
    LobbyLaunchArgs.PlayerName = "ANN";
    LobbyLaunchArgs.SessionName = "BOB'S GAME";
    WaitForBobsUpdate(*bob);
    bob.reset();
    Host again;
    again.MakesGroups();
    REQUIRE(again.Open(Port, "BOB", "BOB'S GAME", GameSessionFlags));
    REQUIRE(SettleUntil([] { return InSession() && OnScreen(MCMenuScreens::Room()); }));
    Settle();
    CHECK(!MCRoomEnd::InNextSession());
    CHECK(!MCRoomEnd::OnResults(again.Id()));
    CHECK(!MCRoomEnd::LeftBehind());
}

/// <summary>
/// Port fix (Redux HD): the same, BOB never back: the wait over, his room is forgotten as any room left is. Red before:
/// the next room ANN's game was in took itself for his rematch's. His room is on the loopback, this game's internet game
/// a join of Bob's on the stand-in service, as an update's rejoin is an internet room's.
/// </summary>
TEST_CASE_ISOLATED("game: a rematch's room whose host never comes back from its update is forgotten")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    MCServiceScript::ListScript list;
    MCFakeGames::MCFakeGamesService service;
    const MCInternetSpots::MCServicesScope scope(list, service);
    MCInternetSpots::LinksOnLoopback();
    const MCTestGame::SaveGameCleanup saves;
    REQUIRE(MCTestGame::StartLogistics());
    REQUIRE(MCTestGame::StartCampaignMission());
    std::unique_ptr<Host> bob = FollowBobsNextSession("29955", [](Host& /*bob*/) {});
    OpenRematchRoom();
    const MCInternetSpots::MCBobsGame bobsGame;
    JoinBobsInternetGame(*MultiPlayer()->SessionManager, bobsGame);
    WaitForBobsUpdate(*bob);
    bob.reset();
    CHECK_EQ(DialogText(), std::string("BOB is updating."));
    ManualClock clock;
    clock.Advance(MCLobbyUpdate::RejoinWait);
    REQUIRE(SettleUntil([] { return DialogText() == "Couldn't join the room again: it has closed."; }));
    CHECK(!MCRoomEnd::InNextSession());
    CHECK(!MCRoomEnd::LeftBehind());
}

/// <summary>
/// Port fix (Redux HD): BOB's game goes once ANN's is in his room's next session, before her number there has come: the
/// session goes with him, her results saying so at once, with no REMATCH. Red before: her REMATCH stayed, the session her
/// machine's though her game never knew it: a room nobody hosted.
/// </summary>
TEST_CASE_ISOLATED("game: REMATCH for every player: a host gone before a guest had its number in the next session is "
                   "said to be")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    const MCTestGame::SaveGameCleanup saves;
    REQUIRE(MCTestGame::StartLogistics());
    REQUIRE(MCTestGame::StartCampaignMission());
    std::unique_ptr<Host> bob = FollowBobsUnnumbered("29959", [](Host& /*bob*/) {});
    const std::shared_ptr<MCResultsScreen> results = ResultsShown();
    REQUIRE(results != nullptr);
    REQUIRE(results->RematchShown());
    bob.reset();
    CHECK(SettleUntil([] { return !InSession(); }));
    CHECK_EQ(MCRoomEnd::ResultsLine(), std::string("Lost the connection to BOB's game."));
    CHECK(SettleUntil([&] { return !results->RematchShown(); }));
    CHECK(Mission()->State == MCMissionState::Results);
    IsMPlayerGame = false;
}

/// <summary>
/// Port-only (SPEC-rematch.md): BOB hosts the rematch's room and leaves it (his DONE) to this game, ANN's, still on its
/// results. DAN joins before ANN's REMATCH: he's set up as in any room (his number and the team groups, his build's
/// rules and features known), and ANN's REMATCH opens the room with him in it, where START lights. Red before: nobody set
/// him up; then, BOB's set-up of ANN's game lost with him (his leave is heard before what he sent just before it), he was
/// told of no groups, and START never lit.
/// </summary>
TEST_CASE_ISOLATED(
    "game: REMATCH for every player: a player joining the room handed to a guest still on its results is "
    "set up")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    constexpr std::string_view Port = "29359";
    constexpr std::string_view MatchMission = "ARENA";
    const MCTestGame::SaveGameCleanup saves;
    REQUIRE(MCTestGame::StartLogistics());
    REQUIRE(MCTestGame::StartCampaignMission());
    // The process's own network from here: DAN's search below reaches every machine on the port.
    MCTestContextScope scope;
    scope.Context().SetNet(std::make_unique<MCLoopbackTransport>());
    MCSessionManager& manager =
        TakeBobsNextSession(Port, [&](const Host& bob)
                            { SeatAtStart({bob.Id()}, {MultiPlayer()->SessionManager->MyPlayerID}, MatchMission); });
    const uint32_t ann = manager.MyPlayerID;

    // DAN comes in, at the address BOB's room had.
    Guest dan("DAN", MCMatchRule::Supported);
    dan.SayItHas(MCMatchFeature::Supported);
    dan.Watch(MCMPMessageType::PlayerSetup);
    dan.AnswerFiles(MCMissionDataHash(GamePath(SavePath, MatchMission, ".mpk")));
    REQUIRE(dan.Join(*manager.DirectPlay, std::format("127.0.0.1:{}", Port)));
    REQUIRE(SettleUntil([&] { return manager.GetPlayer(dan.Id()) != nullptr; }));
    REQUIRE(SettleUntil([&] { return !dan.Watched(MCMPMessageType::PlayerSetup).empty(); }));
    CHECK(MultiPlayer()->PlayerFeatures.contains(dan.Id()));
    CHECK(MultiPlayer()->PlayerRules.contains(dan.Id()));

    // His set-up names the session's groups; his game goes into everyone's, as it does on it.
    const auto setup = ReadLinkupMessage<MCMPPlayerSetupMessage>(dan.Watched(MCMPMessageType::PlayerSetup).front());

    for (const auto& [id, name] : {std::pair{uint32_t{setup.AllPlayerGroupID}, "AllPlayerGroup"},
                                   std::pair{uint32_t{setup.InnerSphereGroupID}, "InnerSphereGroup"},
                                   std::pair{uint32_t{setup.ClanGroupID}, "ClanGroup"}})
    {
        const std::shared_ptr<MCFidpGroup> group = manager.GetGroup(id);
        REQUIRE(group != nullptr);
        CHECK_EQ(group->Name, std::string(name));
    }

    REQUIRE(manager.AddPlayerToGroup(setup.AllPlayerGroupID, dan.Id()));
    CHECK_EQ(MultiPlayer()->CheckInId, manager.MyPlayer()->PlayerNumber);

    // ANN's REMATCH: the room is hers, DAN in it; on a team each with the match's map, START lights.
    OpenRematchRoom();
    CHECK(MultiPlayer()->IsHost);
    CHECK_EQ(MultiPlayer()->HostID, ann);
    REQUIRE(SettleUntil([&] { return MCTestGuest::RoomShows(dan.Id()); }));
    GlobalLog()->Room.AssignPlayer(dan.Id(), MCRoomModel::Team1, 0, false);
    CHECK(GlobalLog()->Room.Team2Players[0] == ann);
    CHECK(SettleUntil([] { return GlobalLog()->Room.CanStart; }));
}

/// <summary>
/// Port-only (SPEC-rematch.md): a rematch's room left to this game, ANN's, still on its results, goes on with BOB's match
/// options (his RAIN, his SENSORS off), as a room left to it while open does; the next room it hosts from the games starts
/// at its own. Red before: ANN's REMATCH opened the room with her own.
/// </summary>
TEST_CASE_ISOLATED(
    "game: REMATCH for every player: the room handed to a guest still on its results keeps its host's match "
    "options")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    constexpr std::string_view Port = "29367";
    constexpr std::string_view OwnPort = "29369";
    const MCTestGame::SaveGameCleanup saves;
    REQUIRE(MCTestGame::StartLogistics());
    REQUIRE(MCTestGame::StartCampaignMission());
    const MCMatchOptions own{.Rules = MCMatchRule::NoMines};
    TakeBobsNextSession(Port,
                        [&](Host& bob)
                        {
                            MCMultiPlayer& game = *MultiPlayer();
                            game.OwnOptions = game.MatchOptions = own;
                            MCMPMatchOptionsMessage bobs{};
                            bobs.Header = PlainHeader(MCMPMessageType::MatchOptions);
                            bobs.Weather = static_cast<int8_t>(MCWeatherKind::Rain);
                            bobs.Rules = MCMatchRule::NoSensors;
                            bob.SendTo(game.SessionManager->MyPlayerID, bobs);
                            REQUIRE(SettleUntil([&] { return game.Played.Weather == MCWeatherKind::Rain; }));
                        });

    // ANN's REMATCH: her room plays by BOB's (Played says the build's own rules besides).
    OpenRematchRoom();
    REQUIRE(MultiPlayer()->IsHost);

    for (const MCMatchOptions& options : {MultiPlayer()->MatchOptions, MultiPlayer()->Played})
    {
        constexpr uint32_t Bans = MCMatchRule::NoSensors | MCMatchRule::NoMines;
        CHECK(options.Weather == MCWeatherKind::Rain);
        CHECK_EQ(options.Rules.value_or(0) & Bans, uint32_t{MCMatchRule::NoSensors});
    }

    // Her LEAVE, then a room of her own.
    MCTestGuest::PressInRoom("leave");
    REQUIRE(SettleUntil([] { return OnLan(); }));
    HostFromLan(OwnPort);
    CHECK(MultiPlayer()->OwnOptions == own);
    CHECK(MultiPlayer()->MatchOptions == own);
}

/// <summary>
/// Port-only (Redux HD): a room its host leaves to this game goes on with that host's match options; the next room this
/// player hosts from the games starts at its own. Red before: every room it hosted after kept the old host's, his RAIN
/// and bans.
/// </summary>
TEST_CASE_ISOLATED("game: a player a room was left to hosts its next one with match options of its own")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    constexpr std::string_view Port = "29361";
    constexpr std::string_view OwnPort = "29363";
    REQUIRE(MCTestGame::StartLogistics());
    MCTestGuest::OpenLan();
    const MCMatchOptions own{.Rules = MCMatchRule::NoMines};
    MultiPlayer()->OwnOptions = MultiPlayer()->MatchOptions = own;

    // BOB's room, in RAIN with SENSORS off, and this game in it (the numbers and the host as a host's game gives them).
    auto bob = std::make_unique<Host>();
    REQUIRE(bob->Open(Port, "BOB", "BOB'S GAME", GameSessionFlags));
    JoinFromLan(Port, "ANN");
    MCMultiPlayer& game = *MultiPlayer();
    MCSessionManager& manager = *game.SessionManager;
    bob->SendNumbers(manager.MyPlayerID, {bob->Id(), manager.MyPlayerID});
    REQUIRE(SettleUntil([&] { return manager.ServerID == bob->Id() && manager.HasPlayerNumber; }));
    game.HostID = game.ServerID = bob->Id();
    MCMPMatchOptionsMessage bobs{};
    bobs.Header = PlainHeader(MCMPMessageType::MatchOptions);
    bobs.Weather = static_cast<int8_t>(MCWeatherKind::Rain);
    bobs.Rules = MCMatchRule::NoSensors;
    bob->SendTo(manager.MyPlayerID, bobs);
    REQUIRE(SettleUntil([&] { return game.Played.Weather == MCWeatherKind::Rain; }));

    // BOB leaves it to this game: the room plays on as it did.
    bob.reset();
    REQUIRE(SettleUntil([&] { return game.IsHost != 0; }));
    CHECK(game.MatchOptions.Weather == MCWeatherKind::Rain);
    CHECK(game.MatchOptions.Rules == std::optional<uint32_t>(MCMatchRule::NoSensors));

    // Its LEAVE, then a room of its own.
    MCTestGuest::PressInRoom("leave");
    REQUIRE(SettleUntil([] { return OnLan(); }));
    HostFromLan(OwnPort);
    CHECK(MultiPlayer()->OwnOptions == own);
    CHECK(MultiPlayer()->MatchOptions == own);
}

namespace
{
    /// <summary>Where a match is as its host leaves it (<see cref="CheckOptionsKept"/>).</summary>
    enum class MCLeftIn : uint8_t
    {
        Planning,
        Loading,
        Battle,
    };

    /// <summary>
    /// Port-only (SPEC-rematch.md): a match its host leaves (<paramref name="where"/>) goes on with his match options (his
    /// RAIN, his SENSORS off) under the player it's left to, whose room after it then plays by them, as a room left to a
    /// player does.
    /// </summary>
    void CheckOptionsKept(std::string_view port, MCLeftIn where)
    {
        const MCTestGame::SaveGameCleanup saves;
        REQUIRE(MCTestGame::StartLogistics());
        REQUIRE(MCTestGame::StartCampaignMission());
        auto bob = std::make_unique<Host>();
        REQUIRE(bob->Open(port, "BOB", "BOB'S GAME", GameSessionFlags));
        MCSessionManager& manager = JoinBobsMatch(*bob, port);
        MCMultiPlayer& game = *MultiPlayer();
        const uint32_t ann = manager.MyPlayerID;
        bob->SendNumbers(ann, {bob->Id(), ann});
        REQUIRE(SettleUntil([&] { return manager.ServerID == bob->Id() && manager.HasPlayerNumber; }));
        game.HostID = game.ServerID = bob->Id();
        const MCMatchOptions own{.Rules = MCMatchRule::NoMines};
        game.OwnOptions = game.MatchOptions = own;
        game.Played.Weather = MCWeatherKind::Rain;
        game.Played.Rules = MCMatchRule::NoSensors;
        game.InMission = where == MCLeftIn::Battle;
        game.InLogistics = !game.InMission;
        game.PrepareScenarioReceived = where == MCLeftIn::Loading;

        bob.reset();
        REQUIRE(SettleUntil([&] { return game.IsHost != 0; }));

        for (const MCMatchOptions& options : {game.OwnOptions, game.MatchOptions})
        {
            CHECK(options.Weather == MCWeatherKind::Rain);
            CHECK_EQ(options.Rules.value_or(0), uint32_t{MCMatchRule::NoSensors});
        }

        CHECK(game.OptionsBeforeTakeOver == own);
        IsMPlayerGame = false;
    }
}

/// <summary>
/// Port-only (SPEC-rematch.md): <see cref="CheckOptionsKept"/> in battle. Red before: ANN's own were in force, so the
/// rematch was hers.
/// </summary>
TEST_CASE_ISOLATED("game: a match left in battle by its host keeps his match options under its new host")
{
    if (MCTestGame::Available())
    {
        CheckOptionsKept("29371", MCLeftIn::Battle);
    }
}

/// <summary>
/// Port fix (Redux HD): the same in the planning, which goes back to the room as a team of it is empty. Red before: that
/// room played by ANN's own.
/// </summary>
TEST_CASE_ISOLATED("game: a match left in its planning by its host keeps his match options under its new host")
{
    if (MCTestGame::Available())
    {
        CheckOptionsKept("29921", MCLeftIn::Planning);
    }
}

/// <summary>Port fix (Redux HD): the same as the battle loads. Red before: the rematch played by ANN's own.</summary>
TEST_CASE_ISOLATED("game: a match left by its host as its battle loads keeps his match options under its new host")
{
    if (MCTestGame::Available())
    {
        CheckOptionsKept("29923", MCLeftIn::Loading);
    }
}

namespace
{
    /// <summary>
    /// This game stands still, only its links going on, until they say player <paramref name="id"/> has left its session
    /// (another player's game holding it then): all that came meanwhile waits for its next frame.
    /// </summary>
    void StandStillUntilGone(uint32_t id)
    {
        MCDirectPlay& links = *MultiPlayer()->SessionManager->DirectPlay;
        const auto until = std::chrono::steady_clock::now() + MCTestGuest::AnswerWait;
        const auto gone = [&links, id] { return !links.PlayerIp(id).has_value() && !links.RollingOver(); };

        while (!gone() && std::chrono::steady_clock::now() < until)
        {
            links.Pump();
        }

        REQUIRE(gone());
    }

    /// <summary>
    /// BOB's session says player <paramref name="server"/>'s game runs the match, as a 0.9.3 host's does at START: the
    /// machine with the most memory, the session still its own.
    /// </summary>
    void MoveServer(Host& bob, uint32_t server)
    {
        MCSessionManager& manager = *MultiPlayer()->SessionManager;
        MCFIValueMessage moved;
        moved.Header = LinkupHeader(MCLinkupMessageType::NewServer);
        moved.Value = server;
        bob.SendTo(manager.MyPlayerID, moved);
        MCMPLongMessage told{};
        told.Header = PlainHeader(MCMPMessageType::NewServer);
        told.Value = static_cast<int32_t>(server);
        bob.SendTo(manager.MyPlayerID, told);
        REQUIRE(SettleUntil([&] { return manager.ServerID == server && MultiPlayer()->ServerID == server; }));
    }

    /// <summary>
    /// This game in <paramref name="bob"/>'s match on <paramref name="port"/> as ANN, in the battle, with
    /// <paramref name="others"/> after her, whose builds are this one's: each numbered in that order after BOB, and
    /// ANN's game set up by him as a host's guest is, his match's server moved first (<see cref="MoveServer"/>) to the
    /// first of them where <paramref name="moved"/>.
    /// </summary>
    std::vector<std::unique_ptr<Guest>> JoinBobsMatchWith(Host& bob, std::string_view port,
                                                          std::initializer_list<std::string_view> others,
                                                          bool moved = false)
    {
        bob.MakesGroups();
        REQUIRE(bob.Open(port, "BOB", "BOB'S GAME", GameSessionFlags));
        MCSessionManager& manager = JoinBobsMatch(bob, port);
        MCMultiPlayer& game = *MultiPlayer();
        std::vector<uint32_t> numbered{bob.Id(), manager.MyPlayerID};
        std::vector<std::unique_ptr<Guest>> guests;

        for (const std::string_view name : others)
        {
            guests.push_back(JoinAs(name, std::format("127.0.0.1:{}", port)));
            numbered.push_back(guests.back()->Id());
            game.LearnRules(numbered.back(), MCMatchRule::Supported, "the test");
            game.LearnFeatures(numbered.back(), MCMatchFeature::Supported, "the test");
        }

        bob.SendNumbers(manager.MyPlayerID, numbered);
        REQUIRE(SettleUntil([&] { return manager.ServerID == bob.Id() && manager.HasPlayerNumber; }));

        if (moved)
        {
            MoveServer(bob, guests.front()->Id());
        }

        bob.SendSetup(manager.MyPlayerID);
        REQUIRE(SettleUntil([&] { return game.HostID != 0; }));
        // The match's players are these from its start.
        MCRoomEnd::MatchStarts();
        return guests;
    }
}

namespace
{
    /// <summary>When ANN presses REMATCH on the results BOB's game goes from (<see cref="CheckRoomLeftAtResults"/>).</summary>
    enum class MCPressed : uint8_t
    {
        BeforeHeGoes,
        OnceHosting,
    };

    /// <summary>
    /// Port-only (SPEC-rematch.md): BOB's game gone from his match's results before his room's next session: the session is
    /// ANN's, the next in line, and so is the room: her game tells DAN at once and hosts the next session, and her REMATCH
    /// (<paramref name="pressed"/>) opens the room with BOB's match options. DAN's game slow to come back to hers is waited
    /// for: the session left before then was lost to him, unheard.
    /// </summary>
    void CheckRoomLeftAtResults(std::string_view port, MCPressed pressed)
    {
        const MCTestGame::SaveGameCleanup saves;
        REQUIRE(MCTestGame::StartLogistics());
        REQUIRE(MCTestGame::StartCampaignMission());
        auto bob = std::make_unique<Host>();
        const std::vector<std::unique_ptr<Guest>> others = JoinBobsMatchWith(*bob, port, {"DAN"});
        Guest& dan = *others.front();
        MCMultiPlayer& game = *MultiPlayer();
        game.OwnOptions = game.MatchOptions = MCMatchOptions{.Rules = MCMatchRule::NoMines};
        game.Played.Weather = MCWeatherKind::Rain;
        const std::shared_ptr<MCResultsScreen> results = PlayToResults();
        REQUIRE(results != nullptr);
        CHECK(dan.RoomEnds().empty());

        ManualClock clock;

        if (pressed == MCPressed::BeforeHeGoes)
        {
            results->Rematch();
        }

        dan.Hold(true);
        bob.reset();
        REQUIRE(SettleUntil([&] { return game.SessionManager->IsHost; }));
        CHECK(game.IsHost);
        CHECK(game.IsServer);
        CHECK_EQ(game.HostID, game.SessionManager->MyPlayerID);
        CHECK(Mission()->State == MCMissionState::Results);
        CHECK(results->RematchShown());

        if (pressed == MCPressed::OnceHosting)
        {
            results->Rematch();
        }

        // Past a guest's wait for its host's word, and a host's for its guests' leaves.
        Settle();
        clock.Advance(MCLobbyUpdate::RejoinWait);
        Settle();
        CHECK(!MCRoomEnd::InNextSession());
        REQUIRE(Mission()->State == MCMissionState::Results);

        // DAN follows ANN's room as he'd have followed BOB's.
        dan.Hold(false);
        REQUIRE(SettleUntil([&] { return !dan.RoomEnds().empty(); }));
        CHECK_EQ(dan.RoomEnds().front(), std::to_underlying(MCRoomEnd::MCHow::Rematch));
        dan.Leave();
        REQUIRE(SettleUntil([] { return GlobalLog() != nullptr && OnScreen(MCMenuScreens::Room()); }));
        CHECK(MCRoomEnd::InNextSession());
        CHECK(MultiPlayer()->IsHost);
        CHECK(MultiPlayer()->MatchOptions.Weather == MCWeatherKind::Rain);
        IsMPlayerGame = false;
    }
}

/// <summary>
/// Port fix (SPEC-rematch.md): <see cref="CheckRoomLeftAtResults"/>, REMATCH pressed once BOB has gone. Red before: her
/// game never took itself for the host, so her REMATCH waited half a minute for one who had gone and went to the games
/// ("Couldn't reach the host's room.").
/// </summary>
TEST_CASE_ISOLATED("game: REMATCH for every player: a host gone from his match's results leaves the room to the next "
                   "in line")
{
    if (MCTestGame::Available())
    {
        CheckRoomLeftAtResults("29925", MCPressed::OnceHosting);
    }
}

/// <summary>
/// Port fix (SPEC-rematch.md): the same, REMATCH pressed just before he went. Red before: that half minute ran on though
/// the room was hers by then, and took her to the games.
/// </summary>
TEST_CASE_ISOLATED("game: REMATCH for every player: a REMATCH the host's leaving left waiting opens the room under the "
                   "next in line")
{
    if (MCTestGame::Available())
    {
        CheckRoomLeftAtResults("29977", MCPressed::BeforeHeGoes);
    }
}

namespace
{
    /// <summary>
    /// Port-only (Redux HD): <see cref="CheckRoomLeftAtResults"/> in an internet game, whose next host the games service
    /// names: BOB leaves his match's results, and ANN's game is given his game on the service. The room is hers: her
    /// REMATCH (<paramref name="pressed"/>) opens it, on the game's code, with BOB's match options. (No DAN: this
    /// process's connections are all her internet game's, so his game couldn't come back to hers.)
    /// </summary>
    void CheckInternetRoomLeftAtResults(
        std::string_view port, MCPressed pressed,
        const std::function<void(Host&)>& starts = [](Host&) { MCRoomEnd::MatchStarts(); })
    {
        MCServiceScript::ListScript list;
        MCFakeGames::MCFakeGamesService service;
        const MCInternetSpots::MCServicesScope scope(list, service);
        MCInternetSpots::LinksOnLoopback();
        const MCTestGame::SaveGameCleanup saves;
        REQUIRE(MCTestGame::StartLogistics());
        REQUIRE(MCTestGame::StartCampaignMission());
        auto bob = std::make_unique<Host>();
        REQUIRE(JoinBobsMatchWith(*bob, port, {}).empty());
        MCMultiPlayer& game = *MultiPlayer();
        MCInternetSpots::MCBobsGame bobsGame;
        JoinBobsInternetGame(*game.SessionManager, bobsGame);
        // The room is an internet game's from the match's start.
        starts(*bob);
        game.OwnOptions = game.MatchOptions = MCMatchOptions{.Rules = MCMatchRule::NoMines};
        game.Played.Weather = MCWeatherKind::Rain;
        const std::shared_ptr<MCResultsScreen> results = PlayToResults();
        REQUIRE(results != nullptr);

        if (pressed == MCPressed::BeforeHeGoes)
        {
            results->Rematch();
        }

        bobsGame.Game->End();
        bob.reset();
        REQUIRE(SettleUntil([&] { return game.SessionManager->IsHost; }));
        CHECK(game.IsHost);
        CHECK(game.IsServer);
        CHECK_EQ(game.HostID, game.SessionManager->MyPlayerID);

        if (pressed == MCPressed::OnceHosting)
        {
            CHECK(service.HostIn());
            CHECK(Mission()->State == MCMissionState::Results);
            CHECK(results->RematchShown());
            results->Rematch();
        }

        REQUIRE(SettleUntil([] { return GlobalLog() != nullptr && OnScreen(MCMenuScreens::Room()); }));
        CHECK(MCRoomEnd::InNextSession());
        CHECK(MultiPlayer()->IsHost);
        CHECK(MultiPlayer()->MatchOptions.Weather == MCWeatherKind::Rain);
        MCSessionManager& manager = *MultiPlayer()->SessionManager;
        REQUIRE(manager.Internet != nullptr);
        CHECK(manager.Internet->Hosting());
        const std::optional<MCInternetPlace> place = manager.Internet->Place();
        REQUIRE(place.has_value());
        CHECK_EQ(place->Code, std::string(MCFakeGames::GameCode));
        CHECK(service.HostIn());
        // (Before the stand-in service goes: this game's sockets are to it.)
        manager.LeaveSession();
        IsMPlayerGame = false;
    }
}

/// <summary>Port-only (Redux HD): <see cref="CheckInternetRoomLeftAtResults"/>, REMATCH pressed once BOB has gone.</summary>
TEST_CASE_ISOLATED(
    "game: REMATCH for every player: an internet host gone from his match's results leaves the room to the "
    "next in line")
{
    if (MCTestGame::Available())
    {
        CheckInternetRoomLeftAtResults("28540", MCPressed::OnceHosting);
    }
}

/// <summary>Port-only (Redux HD): the same, REMATCH pressed just before he went.</summary>
TEST_CASE_ISOLATED(
    "game: REMATCH for every player: a REMATCH an internet host's leaving left waiting opens the room under "
    "the next in line")
{
    if (MCTestGame::Available())
    {
        CheckInternetRoomLeftAtResults("28542", MCPressed::BeforeHeGoes);
    }
}

namespace
{
    /// <summary>How long DONE waits at most for a session that changes hosts (MCRoomEnd's HandOnWait).</summary>
    constexpr std::chrono::seconds DoneWaits{5};

    /// <summary>DONE pressed on this game's <paramref name="results"/>: whether they're still up and it's in the session.</summary>
    bool DoneIsHeld(MCResultsScreen& results)
    {
        results.MoveOn();
        Settle();
        return Mission()->State == MCMissionState::Results && InSession();
    }

    /// <summary>
    /// DONE's time runs out from here (<paramref name="clock"/>): the results stay up to its last moment, and then close,
    /// once.
    /// </summary>
    void CheckDoneRunsOut(ManualClock& clock)
    {
        clock.Advance(DoneWaits - std::chrono::milliseconds(1));
        Settle();
        CHECK(Mission()->State == MCMissionState::Results);
        clock.Advance(std::chrono::milliseconds(1));
        CHECK(SettleUntil([] { return Mission()->State != MCMissionState::Results; }));
        REQUIRE(SettleUntil([] { return OnLan() || MCTestGuest::OnInternet(); }));
        IsMPlayerGame = false;
    }

    /// <summary>
    /// Port fix (Redux HD): BOB's game gone from his match's results, ANN's has his match, and DAN's isn't back to hers yet
    /// as she presses DONE: her results stay until he is (<paramref name="comes"/>), with the match's end she had for him,
    /// or for DONE's 5 seconds.
    /// </summary>
    void CheckDoneAsNewHost(std::string_view port, bool comes)
    {
        constexpr int32_t TheirSideWon = 1;
        const MCTestGame::SaveGameCleanup saves;
        REQUIRE(MCTestGame::StartLogistics());
        REQUIRE(MCTestGame::StartCampaignMission());
        auto bob = std::make_unique<Host>();
        const std::vector<std::unique_ptr<Guest>> others = JoinBobsMatchWith(*bob, port, {"DAN"});
        Guest& dan = *others.front();
        dan.Watch(MCMPMessageType::EndScenario);
        MCMultiPlayer& game = *MultiPlayer();
        const std::shared_ptr<MCResultsScreen> results = PlayToResults();
        REQUIRE(results != nullptr);
        ManualClock clock;
        dan.Hold(true);
        bob.reset();
        REQUIRE(SettleUntil([&] { return game.IsHost != 0; }));
        game.SendEndScenario(TheirSideWon);
        REQUIRE(DoneIsHeld(*results));
        // A second press changes nothing, and REMATCH is gone.
        CHECK(DoneIsHeld(*results));
        CHECK(!results->RematchShown());
        CHECK(MCRematch::Own() == MCRematch::MCChoice::Done);

        if (!comes)
        {
            CheckDoneRunsOut(clock);
            return;
        }

        dan.Hold(false);
        CHECK(SettleUntil([] { return Mission()->State != MCMissionState::Results; }));
        CHECK(SettleUntil([&] { return !dan.Watched(MCMPMessageType::EndScenario).empty(); }));
        // Nor is he told of a rematch she's leaving, as her results fade out.
        CHECK(dan.RoomEnds().empty());
        IsMPlayerGame = false;
    }
}

/// <summary>
/// Port fix (Redux HD): <see cref="CheckDoneAsNewHost"/>, DAN's game back a moment later. Red before: her results closed at
/// once, and the session with them, before he had read that he won; and then, in their fade, her game hosted the rematch's
/// room, told him to follow, and left it.
/// </summary>
TEST_CASE_ISOLATED("game: DONE on the new host's results waits for a guest's game on its way back to it")
{
    if (MCTestGame::Available())
    {
        CheckDoneAsNewHost("28700", true);
    }
}

/// <summary>
/// Port fix (Redux HD): ANN presses DONE with nothing to wait for, and BOB's game goes as her results fade out: made the
/// host in that moment, her game calls DAN to no rematch she is leaving. Red before: it hosted the rematch's room and told
/// him to follow.
/// </summary>
TEST_CASE_ISOLATED("game: a host gone as a guest's results close on DONE leaves no rematch begun by that guest")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    const MCTestGame::SaveGameCleanup saves;
    REQUIRE(MCTestGame::StartLogistics());
    REQUIRE(MCTestGame::StartCampaignMission());
    auto bob = std::make_unique<Host>();
    const std::vector<std::unique_ptr<Guest>> others = JoinBobsMatchWith(*bob, "28672", {"DAN"});
    Guest& dan = *others.front();
    MCMultiPlayer& game = *MultiPlayer();
    const std::shared_ptr<MCResultsScreen> results = PlayToResults();
    REQUIRE(results != nullptr);
    results->MoveOn();
    REQUIRE(Mission()->LeavingResults());
    bob.reset();
    REQUIRE(SettleUntil([&] { return game.IsHost != 0 || Mission()->State != MCMissionState::Results; }));
    CHECK(game.IsHost != 0);
    CHECK(SettleUntil([] { return Mission()->State != MCMissionState::Results; }));
    Settle();
    CHECK(dan.RoomEnds().empty());
    IsMPlayerGame = false;
}

/// <summary>Port fix (Redux HD): the same, DAN's game never back: DONE goes 5 seconds after its press. Red before: at once.</summary>
TEST_CASE_ISOLATED("game: DONE on the new host's results waits 5 seconds at most for a guest's game to come back")
{
    if (MCTestGame::Available())
    {
        CheckDoneAsNewHost("28702", false);
    }
}

/// <summary>
/// Port fix (Redux HD): BOB, alone against ANN and DAN, quits the battle he hosts: her game takes it over and they've
/// won, DAN's game still on its way back to hers as she presses DONE. He is told so too, before she goes. Red with her
/// DONE not waiting: her leave ended his session first; and before the side's end: the battle went on.
/// </summary>
TEST_CASE_ISOLATED("game: a host who quits against two loses, and the one slow to come back hears it though DONE is "
                   "pressed at once")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    constexpr int32_t ClansWin = 2;
    constexpr int32_t Dans = 2;
    const MCTestGame::SaveGameCleanup saves;
    REQUIRE(MCTestGame::StartLogistics());
    REQUIRE(MCTestGame::StartCampaignMission());
    auto bob = std::make_unique<Host>();
    const std::vector<std::unique_ptr<Guest>> others = JoinBobsMatchWith(*bob, "28708", {"DAN"});
    Guest& dan = *others.front();
    dan.Watch(MCMPMessageType::EndScenario);

    // BOB's number is the Inner Sphere's commander's, ANN's and DAN's the Clans'.
    while (CommanderById(Dans) == nullptr)
    {
        Forces().Commanders.push_back(std::make_shared<MCCommander>(NumCommanders()));
    }

    CommanderById(Dans)->SetTeam(ClanTeam());
    // (As a joined game counts them.)
    NumLanPlayers = static_cast<int32_t>(MultiPlayer()->SessionManager->GetPlayers(nullptr).size());
    const ManualClock clock;
    dan.Hold(true);
    bob.reset();
    REQUIRE(SettleUntil([] { return Mission()->State == MCMissionState::Results; }));
    const std::shared_ptr<MCResultsScreen> results = ResultsShown();
    REQUIRE(results != nullptr);
    CHECK_EQ(ScenarioResult, static_cast<uint32_t>(ClansWin));
    REQUIRE(DoneIsHeld(*results));
    dan.Hold(false);
    CHECK(SettleUntil([] { return Mission()->State != MCMissionState::Results; }));
    REQUIRE(SettleUntil([&] { return !dan.Watched(MCMPMessageType::EndScenario).empty(); }));
    CHECK_EQ(ReadLinkupMessage<MCMPLongMessage>(dan.Watched(MCMPMessageType::EndScenario)[0]).Value, ClansWin);
    IsMPlayerGame = false;
}

namespace
{
    /// <summary>
    /// Port fix (Redux HD): this game, DAN's, on its way from BOB's to CAT's, the next in line and slow to take it, as he
    /// presses DONE on the results: they stay until CAT's game has him back (<paramref name="comes"/>) and hears that he
    /// leaves, or for DONE's 5 seconds.
    /// </summary>
    void CheckDoneOnTheWay(std::string_view port, bool comes)
    {
        const std::string address = std::format("127.0.0.1:{}", port);
        const MCTestGame::SaveGameCleanup saves;
        REQUIRE(MCTestGame::StartLogistics());
        REQUIRE(MCTestGame::StartCampaignMission());
        auto bob = std::make_unique<Host>();
        bob->MakesGroups();
        REQUIRE(bob->Open(port, "BOB", "BOB'S GAME", GameSessionFlags));
        Guest cat("CAT", MCMatchRule::Supported);
        cat.SayItHas(MCMatchFeature::Supported);
        MCDirectPlay noHostHere;
        REQUIRE(cat.Join(noHostHere, address));
        MCSessionManager& manager = JoinBobsMatch(*bob, port);
        const uint32_t dan = manager.MyPlayerID;
        bob->SendNumbers(dan, {bob->Id(), cat.Id(), dan});
        REQUIRE(SettleUntil([&] { return manager.ServerID == bob->Id() && manager.HasPlayerNumber; }));
        const std::shared_ptr<MCResultsScreen> results = PlayToResults();
        REQUIRE(results != nullptr);
        ManualClock clock;
        cat.Hold(true);
        bob.reset();
        REQUIRE(SettleUntil([&] { return manager.DirectPlay->RollingOver(); }));
        REQUIRE(DoneIsHeld(*results));

        if (!comes)
        {
            CheckDoneRunsOut(clock);
            return;
        }

        cat.Hold(false);
        CHECK(SettleUntil([] { return Mission()->State != MCMissionState::Results; }));
        CHECK(SettleUntil([&] { return cat.HeardLeave(dan); }));
        IsMPlayerGame = false;
    }
}

/// <summary>
/// Port fix (Redux HD): <see cref="CheckDoneOnTheWay"/>. Red before: DAN left at once, nobody there to hear it, and CAT's
/// game kept him in the match's session, on his results, until his place was given up.
/// </summary>
TEST_CASE_ISOLATED("game: DONE on a guest's results waits until the match's next host can hear it")
{
    if (MCTestGame::Available())
    {
        CheckDoneOnTheWay("28704", true);
    }
}

/// <summary>Port fix (Redux HD): the same, CAT's game never taking it: DONE goes after 5 seconds. Red before: at once.</summary>
TEST_CASE_ISOLATED("game: DONE on a guest's results waits 5 seconds at most for the match's next host")
{
    if (MCTestGame::Available())
    {
        CheckDoneOnTheWay("28706", false);
    }
}

namespace
{
    /// <summary>How the games service is asked for BOB's game as ANN presses DONE (<see cref="CheckDoneAsked"/>).</summary>
    enum class MCAsked : uint8_t
    {
        /// <summary>His link is dead: the service has him in, refuses, and is asked again.</summary>
        LinkDead,
        /// <summary>His link is only silent, the question out, its answer still to come.</summary>
        LinkSilent,
    };

    /// <summary>
    /// Port fix (Redux HD): BOB's internet game gone from his match's results, ANN's the next in line and DAN's in it, the
    /// service asked for the game (<paramref name="asked"/>) as she presses DONE: her results stay. Given it
    /// (<paramref name="given"/>), her game has the match, and DAN isn't back to it: the same 5 seconds go on, no new ones.
    /// </summary>
    void CheckDoneAsked(std::string_view port, MCAsked asked, bool given)
    {
        constexpr std::chrono::seconds UntilGiven{2};
        MCServiceScript::ListScript list;
        MCFakeGames::MCFakeGamesService service;
        const MCInternetSpots::MCServicesScope scope(list, service);
        MCInternetSpots::LinksOnLoopback();
        const MCTestGame::SaveGameCleanup saves;
        REQUIRE(MCTestGame::StartLogistics());
        REQUIRE(MCTestGame::StartCampaignMission());
        Host bob;
        const std::vector<std::unique_ptr<Guest>> others = JoinBobsMatchWith(bob, port, {"DAN"});
        MCSessionManager& manager = *MultiPlayer()->SessionManager;
        MCInternetSpots::MCBobsGame bobsGame;
        JoinBobsInternetGame(manager, bobsGame);
        // The room is an internet game's from the match's start.
        MCRoomEnd::MatchStarts();
        const std::shared_ptr<MCResultsScreen> results = PlayToResults();
        REQUIRE(results != nullptr);
        ManualClock clock;

        if (asked == MCAsked::LinkDead)
        {
            bob.HandOn();
            REQUIRE(SettleUntil([&] { return service.TakeoversRefused() > 0; }));
        }
        else
        {
            // (Held, he passes nothing of DAN's on: silent.)
            bob.Hold(true);
            service.HoldsTakeovers = true;
            service.HostCrashed = true;
            bobsGame.Game->End();
            REQUIRE(SettleUntil([&] { return manager.Internet->TakeoverAnswer() == MCHostAnswer::Awaited; }));
            REQUIRE(!manager.DirectPlay->RollingOver());
        }

        REQUIRE(DoneIsHeld(*results));
        CHECK(!manager.IsHost);

        if (given)
        {
            clock.Advance(UntilGiven);
            service.HostSilent = true;
            service.HoldsTakeovers = false;
            REQUIRE(SettleUntil([&] { return manager.IsHost; }));
            Settle();
            CHECK(Mission()->State == MCMissionState::Results);
            clock.Advance(DoneWaits - UntilGiven);
            CHECK(SettleUntil([] { return Mission()->State != MCMissionState::Results; }));
            IsMPlayerGame = false;
            return;
        }

        CheckDoneRunsOut(clock);
    }
}

/// <summary>
/// Port fix (Redux HD): <see cref="CheckDoneAsked"/>, the link dead and the game given in the end. Red before: her results
/// closed at once, and nobody was left to have the match.
/// </summary>
TEST_CASE_ISOLATED("game: DONE by an internet match's next in line waits while its game asks for the host's place")
{
    if (MCTestGame::Available())
    {
        CheckDoneAsked("28738", MCAsked::LinkDead, true);
    }
}

/// <summary>Port fix (Redux HD): the same, BOB's link only silent. Red before: at once.</summary>
TEST_CASE_ISOLATED("game: DONE by an internet match's next in line waits for the answer though the host's link is up")
{
    if (MCTestGame::Available())
    {
        CheckDoneAsked("28710", MCAsked::LinkSilent, true);
    }
}

/// <summary>Port fix (Redux HD): the same, never given: DONE goes after 5 seconds, either way. Red before: at once.</summary>
TEST_CASE_ISOLATED("game: DONE by an internet match's next in line waits 5 seconds at most, its host's link gone")
{
    if (MCTestGame::Available())
    {
        CheckDoneAsked("28712", MCAsked::LinkDead, false);
    }
}

/// <summary>Port fix (Redux HD): the same with no answer, BOB's link only silent.</summary>
TEST_CASE_ISOLATED("game: DONE by an internet match's next in line waits 5 seconds at most for the answer")
{
    if (MCTestGame::Available())
    {
        CheckDoneAsked("28714", MCAsked::LinkSilent, false);
    }
}

/// <summary>
/// Port-only (Redux HD): an internet match of two, BOB's link dead and ANN's game asking for his: nobody else waits for
/// it, so her DONE goes at once.
/// </summary>
TEST_CASE_ISOLATED("game: DONE goes at once in a match of two whose host has gone")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    MCServiceScript::ListScript list;
    MCFakeGames::MCFakeGamesService service;
    const MCInternetSpots::MCServicesScope scope(list, service);
    MCInternetSpots::LinksOnLoopback();
    const MCTestGame::SaveGameCleanup saves;
    REQUIRE(MCTestGame::StartLogistics());
    REQUIRE(MCTestGame::StartCampaignMission());
    Host bob;
    REQUIRE(JoinBobsMatchWith(bob, "28716", {}).empty());
    MCSessionManager& manager = *MultiPlayer()->SessionManager;
    const MCInternetSpots::MCBobsGame bobsGame;
    JoinBobsInternetGame(manager, bobsGame);
    MCRoomEnd::MatchStarts();
    const std::shared_ptr<MCResultsScreen> results = PlayToResults();
    REQUIRE(results != nullptr);
    const ManualClock clock;
    bob.HandOn();
    REQUIRE(SettleUntil([&] { return service.TakeoversRefused() > 0; }));
    REQUIRE(manager.DirectPlay->RollingOver());
    CHECK(MCRoomEnd::Done());
    manager.LeaveSession();
    IsMPlayerGame = false;
}

/// <summary>
/// Port-only (Redux HD): a launcher's match, whose room is the launcher's: its DONE goes at once as it did, though DAN's
/// game isn't back to it.
/// </summary>
TEST_CASE_ISOLATED("game: DONE goes at once on a launcher's match's results though its host has gone")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    const MCTestGame::SaveGameCleanup saves;
    REQUIRE(MCTestGame::StartLogistics());
    REQUIRE(MCTestGame::StartCampaignMission());
    auto bob = std::make_unique<Host>();
    const std::vector<std::unique_ptr<Guest>> others = JoinBobsMatchWith(*bob, "28718", {"DAN"});
    LaunchedFromLobby = true;
    MCRoomEnd::MatchStarts();
    REQUIRE(PlayToResults() != nullptr);
    others.front()->Hold(true);
    bob.reset();
    REQUIRE(SettleUntil([] { return MultiPlayer()->SessionManager->AnyComingBack(); }));
    CHECK(MCRoomEnd::Done());
    LaunchedFromLobby = false;
    IsMPlayerGame = false;
}

/// <summary>
/// Port fix (Redux HD): the same with ANN's game a launcher's, which hosts no rematch: DAN's game, from the menus, hears so
/// as the room comes to hers, as in the match. Red before: his REMATCH stayed, for a room that never came.
/// </summary>
TEST_CASE_ISOLATED("game: a launcher's game left its match's results by the host says it hosts no rematch")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    const MCTestGame::SaveGameCleanup saves;
    REQUIRE(MCTestGame::StartLogistics());
    REQUIRE(MCTestGame::StartCampaignMission());
    auto bob = std::make_unique<Host>();
    const std::vector<std::unique_ptr<Guest>> others = JoinBobsMatchWith(*bob, "29951", {"DAN"});
    Guest& dan = *others.front();
    MCMultiPlayer& game = *MultiPlayer();
    const uint32_t ann = game.SessionManager->MyPlayerID;
    LaunchedFromLobby = true;
    REQUIRE(PlayToResults() != nullptr);
    dan.Watch(MCMPMessageType::PlayersRules);
    bob.reset();
    REQUIRE(SettleUntil([&] { return game.SessionManager->IsHost; }));
    REQUIRE(SettleUntil([&] { return !dan.Watched(MCMPMessageType::PlayersRules).empty(); }));
    const auto said = ReadLinkupMessage<MCMPPlayersFeaturesMessage>(dan.Watched(MCMPMessageType::PlayersRules).front());
    const auto own = std::ranges::find(said.Players, ann, &MCMPPlayersFeaturesMessage::Said::PlayerId);
    REQUIRE(own != said.Players.end());
    CHECK_EQ(said.Features[static_cast<size_t>(own - said.Players.begin())] & MCMatchFeature::RematchAll, 0u);
    LaunchedFromLobby = false;
    IsMPlayerGame = false;
}

namespace
{
    /// <summary>
    /// This game in <paramref name="bob"/>'s match on <paramref name="port"/> as ANN, CAT there before it: hers takes over
    /// as his goes. CAT's.
    /// </summary>
    std::unique_ptr<Guest> JoinBobsMatchAfterCat(Host& bob, std::string_view port)
    {
        bob.MakesGroups();
        REQUIRE(bob.Open(port, "BOB", "BOB'S GAME", GameSessionFlags));
        auto cat = std::make_unique<Guest>("CAT", MCMatchRule::Supported);
        cat->SayItHas(MCMatchFeature::Supported);
        MCDirectPlay noHostHere;
        REQUIRE(cat->Join(noHostHere, std::format("127.0.0.1:{}", port)));
        MCSessionManager& manager = JoinBobsMatch(bob, port);
        bob.SendNumbers(manager.MyPlayerID, {bob.Id(), cat->Id(), manager.MyPlayerID});
        REQUIRE(SettleUntil([&] { return manager.ServerID == bob.Id() && manager.HasPlayerNumber; }));
        bob.SendSetup(manager.MyPlayerID);
        REQUIRE(SettleUntil([] { return MultiPlayer()->HostID != 0; }));
        return cat;
    }

    /// <summary>BOB's end of the match, the Clans' win, said to this game: his next in order after its set-up.</summary>
    constexpr uint32_t ClansWon = 2;
    void SendBobsEnd(Host& bob)
    {
        constexpr uint8_t AfterItsSetup = 2;
        MCMPLongMessage end{};
        end.Header = GuaranteedHeader(MCMPMessageType::EndScenario);
        end.Tagger.SendCount.fill(AfterItsSetup);
        end.Value = static_cast<int32_t>(ClansWon);
        bob.SendTo(MultiPlayer()->SessionManager->MyPlayerID, end);
    }

    /// <summary>Whose game reads BOB's end and his leaving in one pass (<see cref="CheckEndHeardAsHeGoes"/>).</summary>
    enum class MCHeardBy : uint8_t
    {
        /// <summary>ANN's, the next in line, DAN's after her.</summary>
        NextInLine,
        /// <summary>ANN's, CAT's the next in line.</summary>
        AnotherGuest,
        /// <summary>ANN's, nobody else in the match.</summary>
        OneOfTwo,
    };

    /// <summary>
    /// Port fix (Redux HD): BOB ends the match, which ANN has lost, and goes, her game held up for a moment
    /// (<paramref name="by"/>): it reads the end and his leaving in one pass, and her match ends by it, said to nobody
    /// else (each heard it from him). Without his end (<paramref name="ends"/>), his leaving alone.
    /// </summary>
    void CheckEndHeardAsHeGoes(std::string_view port, MCHeardBy by, bool ends = true)
    {
        const MCTestGame::SaveGameCleanup saves;
        REQUIRE(MCTestGame::StartLogistics());
        REQUIRE(MCTestGame::StartCampaignMission());
        auto bob = std::make_unique<Host>();
        std::unique_ptr<Guest> cat;
        std::vector<std::unique_ptr<Guest>> others;

        if (by == MCHeardBy::AnotherGuest)
        {
            cat = JoinBobsMatchAfterCat(*bob, port);
        }
        else if (by == MCHeardBy::NextInLine)
        {
            others = JoinBobsMatchWith(*bob, port, {"DAN"});
            others.front()->Watch(MCMPMessageType::EndScenario);
        }
        else
        {
            others = JoinBobsMatchWith(*bob, port, {});
        }

        MCMultiPlayer& game = *MultiPlayer();
        // (As a joined game counts them.)
        NumLanPlayers = static_cast<int32_t>(game.SessionManager->GetPlayers(nullptr).size());
        REQUIRE(Mission()->State == MCMissionState::Scenario);

        if (ends)
        {
            SendBobsEnd(*bob);
        }

        bob->HandOn();
        StandStillUntilGone(bob->Id());
        REQUIRE_EQ(game.ScenarioResult, 0);
        CHECK(SettleUntil([] { return Mission()->State == MCMissionState::Results; }));
        CHECK_EQ(ScenarioResult, ends ? ClansWon : 0u);
        CHECK_EQ(MCMissionEnd::Lost(), ends);

        if (by == MCHeardBy::NextInLine)
        {
            Settle();
            CHECK(others.front()->Watched(MCMPMessageType::EndScenario).empty());
        }

        IsMPlayerGame = false;
    }
}

/// <summary>
/// Port fix (Redux HD): <see cref="CheckEndHeardAsHeGoes"/>, ANN next in line. Red before: the leaving came first and the
/// end went unread, and her game, the match's server then, ran its script on.
/// </summary>
TEST_CASE_ISOLATED("game: a match's end and its host's leaving, read at once by the next in line, end it by his result")
{
    if (MCTestGame::Available())
    {
        CheckEndHeardAsHeGoes("28750", MCHeardBy::NextInLine);
    }
}

/// <summary>Port fix (Redux HD): the same, CAT next in line. Red before: ANN fought on in a battle nobody ran.</summary>
TEST_CASE_ISOLATED("game: a match's end and its host's leaving, read at once by another guest, end it by his result")
{
    if (MCTestGame::Available())
    {
        CheckEndHeardAsHeGoes("28752", MCHeardBy::AnotherGuest);
    }
}

/// <summary>
/// Port fix (Redux HD): the same in a match of two, which his leaving ends by itself. Red before, and with the going still
/// ending it: no result, and ANN read that she had won.
/// </summary>
TEST_CASE_ISOLATED("game: a match of two's end and its host's leaving, read at once, say who lost it")
{
    if (MCTestGame::Available())
    {
        CheckEndHeardAsHeGoes("28754", MCHeardBy::OneOfTwo);
    }
}

/// <summary>A match of two whose host goes with nothing said ends by his leaving, the one left the winner.</summary>
TEST_CASE_ISOLATED("game: a match of two whose host leaves the battle is over, and won")
{
    if (MCTestGame::Available())
    {
        CheckEndHeardAsHeGoes("28756", MCHeardBy::OneOfTwo, false);
    }
}

namespace
{
    /// <summary>What a game that keeps its room says it has.</summary>
    constexpr uint32_t WithRoomKept = MCMatchFeature::Supported | MCMatchFeature::KeepsRoom;

    /// <summary>START, as the room's host presses it: its word on who starts, then the match.</summary>
    void HostStarts()
    {
        MultiPlayer()->SendPlayersRules(true);
        MCRoomEnd::MatchStarts();
    }

    /// <summary>
    /// What a guest told <paramref name="message"/> (the host's word just before START) makes of the room: kept if every
    /// game named keeps it.
    /// </summary>
    bool SaysRoomKept(const std::vector<uint8_t>& message)
    {
        const auto said = ReadLinkupMessage<MCMPPlayersFeaturesMessage>(message);
        return std::ranges::all_of(std::span(said.Features).first(said.Count),
                                   [](uint32_t features) { return (features & MCMatchFeature::KeepsRoom) != 0; });
    }

    /// <summary>BOB's word to this game, just before his START, on what each of <paramref name="starters"/> has.</summary>
    void SendStarters(Host& bob, const std::vector<std::pair<uint32_t, uint32_t>>& starters)
    {
        MCMPPlayersFeaturesMessage said{};
        said.Header = PlainHeader(MCMPMessageType::PlayersRules);

        for (const auto& [id, features] : starters)
        {
            said.Features[said.Count] = features;
            said.Players[said.Count++] = {.PlayerId = id, .Rules = MCMatchRule::Supported};
        }

        MCMultiPlayer& game = *MultiPlayer();
        game.PlayerFeatures.clear();
        bob.SendTo(game.SessionManager->MyPlayerID, said);
        REQUIRE(SettleUntil([&] { return game.PlayerFeatures.size() == starters.size(); }));
    }
}

/// <summary>
/// Port-only (Redux HD): a match's room stays open after it only with every game that starts in it keeping its room. The
/// host says who starts and what each has just before START, and every game goes by that: one game of an older build, a
/// launcher's, MCO's player's, base Redux's or 1998's (the last three say nothing) and nobody keeps it, nor in a co-op
/// campaign or in MCO's match.
/// </summary>
TEST_CASE_ISOLATED("game: a match's room is kept after it only with every game that starts in it keeping its room")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    struct MCStarter
    {
        std::string_view Whose;
        std::optional<uint32_t> Rules;
        uint32_t Features = 0;
    };

    constexpr uint32_t Of092 = MCMatchFeature::Supported & ~(MCMatchFeature::FromMenus | MCMatchFeature::McoHandOn);
    constexpr std::array starters = {
        MCStarter{"this build's", MCMatchRule::Supported, WithRoomKept},
        MCStarter{"0.9.2's", MCMatchRule::Supported, Of092},
        MCStarter{"0.9.3's or 0.9.4's", MCMatchRule::Supported, MCMatchFeature::Supported},
        MCStarter{"a launcher's", MCMatchRule::Supported, MCMatchFeature::Supported & ~MCMatchFeature::FromMenus},
        MCStarter{"MCO's, base Redux's or 1998's", std::nullopt},
    };

    const std::string address = "127.0.0.1:29611";
    const MCTestGame::SaveGameCleanup saves;
    REQUIRE(MCTestGame::StartLogistics());
    REQUIRE(MCTestGame::StartCampaignMission());
    MCSessionManager& manager = HostMatchRoom(address);
    MCMultiPlayer& game = *MultiPlayer();
    Guest ann("ANN", MCMatchRule::Supported);
    ann.SayItHas(WithRoomKept);
    REQUIRE(ann.Join(*manager.DirectPlay, address));
    REQUIRE(SettleUntil([&] { return game.PlayerFeatures.contains(ann.Id()); }));

    {
        const SaysKeepsRoom unsaid(false);
        HostStarts();
        CHECK(!MCRoomEnd::KeepsRoom());
    }

    const SaysKeepsRoom says;
    ann.Watch(MCMPMessageType::PlayersRules);
    std::vector<std::string_view> kept;
    std::vector<std::string_view> keptByAnn;

    for (const MCStarter& starter : starters)
    {
        Guest cal("CAL", starter.Rules);
        cal.SayItHas(starter.Features);
        REQUIRE(cal.Join(*manager.DirectPlay, address));
        REQUIRE(SettleUntil([&] { return manager.GetPlayer(cal.Id()) != nullptr; }));
        Settle();
        const size_t before = ann.Watched(MCMPMessageType::PlayersRules).size();
        HostStarts();
        REQUIRE(SettleUntil([&] { return ann.Watched(MCMPMessageType::PlayersRules).size() > before; }));

        if (MCRoomEnd::KeepsRoom())
        {
            kept.push_back(starter.Whose);
        }

        if (SaysRoomKept(ann.Watched(MCMPMessageType::PlayersRules).back()))
        {
            keptByAnn.push_back(starter.Whose);
        }

        LeaveSession(cal);
    }

    CHECK(kept == std::vector{starters.front().Whose});
    CHECK(keptByAnn == kept);

    // ANN's alone: kept again, but not a co-op campaign's room, nor MCO's match's, whose game doesn't say it.
    HostStarts();
    CHECK(MCRoomEnd::KeepsRoom());
    game.Played.Features = MCCoopNeeds;
    HostStarts();
    CHECK(!MCRoomEnd::KeepsRoom());
    game.Played.Features = 0;
    manager.McoMatch = true;
    HostStarts();
    CHECK(!MCRoomEnd::KeepsRoom());
    CHECK_EQ(MCOwnFeatures(), MCMatchFeature::Supported);
}

/// <summary>
/// Port-only (Redux HD): DAN's older game leaves BOB's room as he presses START. BOB's game counts him; ANN's reads his
/// leave first, and still answers as BOB's: nobody keeps the room. Kept or not then stands until the next START, whoever
/// takes the match over and whatever its new host says.
/// </summary>
TEST_CASE_ISOLATED("game: a match's room is kept or not as its host said at START, a leave read first or a new host "
                   "after it aside")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    const SaysKeepsRoom says;
    const MCTestGame::SaveGameCleanup saves;
    REQUIRE(MCTestGame::StartLogistics());
    REQUIRE(MCTestGame::StartCampaignMission());
    Host bob;
    std::vector<std::unique_ptr<Guest>> others = JoinBobsMatchWith(bob, "29613", {"CAL", "DAN"});
    MCSessionManager& manager = *MultiPlayer()->SessionManager;
    const uint32_t ann = manager.MyPlayerID;
    const uint32_t cal = others.front()->Id();
    const uint32_t dan = others.back()->Id();
    LeaveSession(*others.back());
    SendStarters(
        bob, {{bob.Id(), WithRoomKept}, {ann, WithRoomKept}, {cal, WithRoomKept}, {dan, MCMatchFeature::Supported}});
    MCRoomEnd::MatchStarts();
    CHECK(!MCRoomEnd::KeepsRoom());

    // The next START, DAN gone for all: kept, an older game's word as the match's new host changing nothing in it.
    SendStarters(bob, {{bob.Id(), WithRoomKept}, {ann, WithRoomKept}, {cal, WithRoomKept}});
    MCRoomEnd::MatchStarts();
    CHECK(MCRoomEnd::KeepsRoom());
    SendStarters(bob, {{ann, MCMatchFeature::Supported}, {cal, MCMatchFeature::Supported}});
    CHECK(MCRoomEnd::KeepsRoom());

    // That game's START, whose list leaves out what it doesn't know: not kept. Nor under a host that sends no list.
    MCRoomEnd::MatchStarts();
    CHECK(!MCRoomEnd::KeepsRoom());
    MultiPlayer()->ForgetPlayersRules();
    MCRoomEnd::MatchStarts();
    CHECK(!MCRoomEnd::KeepsRoom());
    IsMPlayerGame = false;
}

namespace
{
    /// <summary>
    /// BOB's START, of a match with <paramref name="others"/> and this game in it, every game of it keeping its room: his
    /// session takes no one until the room opens again.
    /// </summary>
    void StartKept(Host& bob, std::span<const std::unique_ptr<Guest>> others)
    {
        std::vector<std::pair<uint32_t, uint32_t>> starters{{bob.Id(), WithRoomKept},
                                                            {MultiPlayer()->SessionManager->MyPlayerID, WithRoomKept}};
        std::ranges::transform(others, std::back_inserter(starters), [](const std::unique_ptr<Guest>& guest)
                               { return std::pair{guest->Id(), WithRoomKept}; });
        SendStarters(bob, starters);
        bob.Lock();
        MCRoomEnd::MatchStarts();
        REQUIRE(MCRoomEnd::KeepsRoom());
        // As a real one's: what the room opened again must put back.
        MultiPlayer()->InLogistics = true;
    }

    /// <summary>
    /// This game's match on <paramref name="address"/> with the players <paramref name="names"/>, every game of it keeping
    /// its room, in its battle: this game's player on one team, the others on the other.
    /// </summary>
    std::vector<std::unique_ptr<Guest>> HostKept(const std::string& address,
                                                 std::initializer_list<std::string_view> names)
    {
        REQUIRE(MCTestGame::StartLogistics());
        REQUIRE(MCTestGame::StartCampaignMission());
        MCSessionManager& manager = HostMatchRoom(address, MCRoomModel::MaxPlayers);
        MCMultiPlayer& game = *MultiPlayer();
        std::vector<std::unique_ptr<Guest>> guests;
        MCRoomPicks picks;
        picks.Team1[0] = manager.MyPlayerID;

        for (const std::string_view name : names)
        {
            guests.push_back(JoinAs(name, address));
            const uint32_t id = guests.back()->Id();
            guests.back()->SendRules(manager.MyPlayerID, MCMatchRule::Supported, WithRoomKept);
            REQUIRE(SettleUntil([&] { return (game.PlayerFeatures[id] & MCMatchFeature::KeepsRoom) != 0; }));
            picks.Team2[guests.size() - 1] = id;
        }

        manager.LockSession();
        HostStarts();
        REQUIRE(MCRoomEnd::KeepsRoom());
        MCRoomEnd::SetMatchPicks(picks);
        game.InLogistics = true;
        game.InMission = true;
        IsMPlayerGame = true;
        return guests;
    }

    /// <summary>A guest's REMATCH in a kept room: said as its room opens there.</summary>
    void OpensItsRoom(Guest& guest)
    {
        const uint32_t host = MultiPlayer()->SessionManager->MyPlayerID;
        guest.SendTo(host, RematchChoice(MCRematch::MCChoice::Rematch));
        guest.SendSeatsInPlace(host);
        Settle();
    }

    /// <summary>This game's session takes new players.</summary>
    bool TakesJoins()
    {
        const MCSessionManager& manager = *MultiPlayer()->SessionManager;
        const std::shared_ptr<MCFidpSession> session = manager.CurrentSession();
        return session != nullptr && !manager.Started(*session);
    }

    /// <summary>What the log says each time the session is opened to new players again.</summary>
    constexpr std::string_view OpenedAgain = "takes new players again";
    /// <summary>What START tells a player it goes without.</summary>
    constexpr std::string_view StartedText = "The rematch has started.";
}

/// <summary>
/// Port-only (Redux HD): the match over, a kept room's host is in the room's next session, which is the match's own: nobody
/// is told to leave it, it takes a new player while everyone is on their results, and it's opened to them once. REMATCH,
/// ANN's before his and CAL's after, opens the room there, each shown it once and in their old place; START closes it for
/// good. Red before: the guests were told he hosts the room again, and EVE was turned away.
/// </summary>
TEST_CASE_ISOLATED(
    "game: a kept room: the match's session goes on as the room's, takes new players, and REMATCH opens it")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    const std::string address = "127.0.0.1:28762";
    const SaysKeepsRoom says;
    const MCTest::LogLines log;
    const MCTestGame::SaveGameCleanup saves;
    const std::vector<std::unique_ptr<Guest>> guests = HostKept(address, {"ANN", "CAL"});
    Guest& ann = *guests[0];
    Guest& cal = *guests[1];
    ann.Watch(MCMPMessageType::RematchChoice);
    const MCMultiPlayer& game = *MultiPlayer();
    const uint32_t host = game.SessionManager->MyPlayerID;
    const std::shared_ptr<MCFidpSession> session = game.SessionManager->CurrentSession();
    const std::shared_ptr<MCResultsScreen> results = PlayToResults();
    REQUIRE(results != nullptr);
    CHECK(MCRoomEnd::InNextSession());
    CHECK(SettleUntil(TakesJoins));
    CHECK(results->RematchShown());
    const std::unique_ptr<Guest> eve = JoinAs("EVE", address);

    OpensItsRoom(ann);
    CHECK_EQ(ann.SessionScreens(), 0);
    // Said as his room opens, not at the press.
    MCRoomEnd::Rematch();
    CHECK(MCRematch::Own() == MCRematch::MCChoice::None);
    REQUIRE(SettleUntil([] { return GlobalLog() != nullptr && OnScreen(MCMenuScreens::Room()); }));
    IsMPlayerGame = false;
    Settle();
    CHECK(game.SessionManager->CurrentSession() == session);
    CHECK(!ann.Watched(MCMPMessageType::RematchChoice).empty());
    CHECK(TeamsAre({host}, {ann.Id()}));
    CHECK(MCRoomEnd::OnResults(cal.Id()));
    OpensItsRoom(cal);
    CHECK(TeamsAre({host}, {ann.Id(), cal.Id()}));
    CHECK_EQ(ann.SessionScreens(), 1);
    CHECK_EQ(cal.SessionScreens(), 1);
    CHECK(MCRoomEnd::StartQuestion().empty());
    CHECK(ann.RoomEnds().empty());
    CHECK(cal.RoomEnds().empty());
    CHECK_EQ(log.Holding(OpenedAgain).size(), size_t{1});

    game.SessionManager->LockSession();
    HostStarts();
    Settle();
    CHECK(!TakesJoins());
    CHECK_EQ(log.Holding(OpenedAgain).size(), size_t{1});
}

namespace
{
    /// <summary>When the host's START without ANN, still on her results, reaches her game.</summary>
    enum class MCStartHeard : uint8_t
    {
        /// <summary>In her battle, which has yet to hear its end.</summary>
        BeforeTheEnd,
        /// <summary>The same, and she is out of the session before the end comes.</summary>
        OutBeforeTheEnd,
        OnResults,
        /// <summary>As her results close into the room.</summary>
        ResultsClosing,
        InTheRoom,
    };

    /// <summary>
    /// BOB's START without ANN's game, heard at <paramref name="heard"/>: she reads that the rematch has started, once, on
    /// her results with DONE alone or over the LAN games, and is out of his session.
    /// </summary>
    void CheckStartedWithout(std::string_view port, MCStartHeard heard)
    {
        const MCTestGame::SaveGameCleanup saves;
        REQUIRE(MCTestGame::StartLogistics());
        REQUIRE(MCTestGame::StartCampaignMission());
        Host bob;
        const std::vector<std::unique_ptr<Guest>> others = JoinBobsMatchWith(bob, port, {"DAN"});
        StartKept(bob, others);
        MCMultiPlayer& game = *MultiPlayer();
        const uint32_t ann = game.SessionManager->MyPlayerID;
        const auto says = [&bob, ann] { bob.SendRoomEnds(ann, std::to_underlying(MCRoomEnd::MCHow::Started)); };

        if (heard == MCStartHeard::BeforeTheEnd || heard == MCStartHeard::OutBeforeTheEnd)
        {
            says();
            REQUIRE(SettleUntil(MCRematch::HasStarted));
            CHECK(Mission()->State == MCMissionState::Scenario);
        }

        if (heard == MCStartHeard::OutBeforeTheEnd)
        {
            bob.Close();
            REQUIRE(SettleUntil([] { return OnLan(); }));
            Settle();
            CHECK(!InSession());
            CHECK_EQ(DialogText(), std::string(StartedText));
            IsMPlayerGame = false;
            return;
        }

        const std::shared_ptr<MCResultsScreen> results = PlayToResults();
        REQUIRE(results != nullptr);

        if (heard == MCStartHeard::BeforeTheEnd || heard == MCStartHeard::OnResults)
        {
            CHECK_EQ(MCRoomEnd::InNextSession(), heard == MCStartHeard::OnResults);

            if (heard == MCStartHeard::OnResults)
            {
                CHECK(results->RematchShown());
                says();
            }
            else
            {
                bob.Close();
            }

            REQUIRE(SettleUntil([] { return !InSession(); }));
            Settle();
            CHECK(Mission()->State == MCMissionState::Results);
            CHECK(!results->RematchShown());
            CHECK_EQ(MCRoomEnd::ResultsLine(), std::string(StartedText));
            results->MoveOn();
            REQUIRE(SettleUntil([] { return OnLan(); }));
            Settle();
            CHECK(DialogText().empty());
            IsMPlayerGame = false;
            return;
        }

        if (heard == MCStartHeard::InTheRoom)
        {
            OpenRematchRoom();
            says();
        }
        else
        {
            MCRoomEnd::Rematch();
            MCRoomEnd::HostSaid(bob.Id(), std::to_underlying(MCRoomEnd::MCHow::Started));
        }

        REQUIRE(SettleUntil([] { return OnLan(); }));
        Settle();
        CHECK(!InSession());
        CHECK_EQ(DialogText(), std::string(StartedText));
        // Nothing of it left for the next match.
        CHECK(MCRoomEnd::ResultsLine().empty());
        IsMPlayerGame = false;
    }
}

/// <summary>
/// Port-only (Redux HD): a kept room's START without ANN (<see cref="CheckStartedWithout"/>), read before the match's end,
/// which comes in order behind it. Red before: ignored, and then a lost connection.
/// </summary>
TEST_CASE_ISOLATED("game: a kept room: START without a player whose match is still ending is on their results")
{
    if (MCTestGame::Available())
    {
        CheckStartedWithout("28764", MCStartHeard::BeforeTheEnd);
    }
}

/// <summary>Port-only (Redux HD): the same, the end never heard. Red before: over the games, a lost connection.</summary>
TEST_CASE_ISOLATED("game: a kept room: START without a player put out in their battle is said over the games")
{
    if (MCTestGame::Available())
    {
        CheckStartedWithout("28766", MCStartHeard::OutBeforeTheEnd);
    }
}

/// <summary>Port-only (Redux HD): the same, on the results. Red before: she wasn't in the room's next session.</summary>
TEST_CASE_ISOLATED("game: a kept room: START without a player on their results is said there, with DONE alone")
{
    if (MCTestGame::Available())
    {
        CheckStartedWithout("28768", MCStartHeard::OnResults);
    }
}

/// <summary>Port-only (Redux HD): the same, her REMATCH just pressed. Red before: she waited for BOB's word.</summary>
TEST_CASE_ISOLATED("game: a kept room: START without a player as their results close is said over the games")
{
    if (MCTestGame::Available())
    {
        CheckStartedWithout("28770", MCStartHeard::ResultsClosing);
    }
}

/// <summary>Port-only (Redux HD): the same, her room just open. Red before: ignored there.</summary>
TEST_CASE_ISOLATED("game: a kept room: START without a player whose room has just opened is said over the games")
{
    if (MCTestGame::Available())
    {
        CheckStartedWithout("28772", MCStartHeard::InTheRoom);
    }
}

/// <summary>
/// Port-only (Redux HD): BOB changes his room's options while ANN is on her results, and goes (his DONE): the room is hers,
/// takes EVE, though he never opened it to anyone, and has REMATCH, which opens it as the match was played, his changes gone
/// with him. DAN, on his results still, is in it, and START asks about him. Red before: no room there; and without its
/// parts, EVE is turned away, or the room has the match's map in BOB's weather.
/// </summary>
TEST_CASE_ISOLATED("game: a kept room: its host gone at the results, the next in line has it as the match was played")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    constexpr std::string_view Port = "28774";
    const MCTestGame::SaveGameCleanup saves;
    REQUIRE(MCTestGame::StartLogistics());
    REQUIRE(MCTestGame::StartCampaignMission());
    // The process's own network from here: EVE's search below reaches every machine on the port.
    MCTestContextScope network;
    network.Context().SetNet(std::make_unique<MCLoopbackTransport>());
    auto bob = std::make_unique<Host>();
    const std::vector<std::unique_ptr<Guest>> others = JoinBobsMatchWith(*bob, Port, {"DAN"});
    Guest& dan = *others.front();
    StartKept(*bob, others);
    MCMultiPlayer& game = *MultiPlayer();
    MCSessionManager& manager = *game.SessionManager;
    const uint32_t ann = manager.MyPlayerID;
    SeatAtStart({ann}, {bob->Id(), dan.Id()});
    game.Played.Weather = MCWeatherKind::Rain;
    const std::shared_ptr<MCFidpSession> session = manager.CurrentSession();
    const std::shared_ptr<MCResultsScreen> results = PlayToResults();
    REQUIRE(results != nullptr);
    CHECK(MCRoomEnd::InNextSession());
    CHECK(manager.CurrentSession() == session);

    // His room open, with weather of its own: hers has the match's.
    BobsRoomOpens(*bob, manager);
    const std::shared_ptr<MCFidpPlayer> his = manager.GetPlayer(bob->Id());
    REQUIRE(his != nullptr);
    REQUIRE(SettleUntil([&his] { return !his->RoomClosed; }));
    CHECK(game.Played.Weather == MCWeatherKind::Rain);

    bob->HandOn();
    REQUIRE(SettleUntil([&game] { return game.IsHost != 0; }));
    CHECK(SettleUntil(TakesJoins));
    CHECK(manager.HandsOn);
    CHECK(results->RematchShown());
    const std::unique_ptr<Guest> eve = JoinAs("EVE", std::format("127.0.0.1:{}", Port));
    OpenRematchRoom();
    CHECK(manager.CurrentSession() == session);
    CHECK(game.MatchOptions.Weather == MCWeatherKind::Rain);
    CHECK(TeamsAre({ann}, {}));
    CHECK_EQ(MCRoomEnd::StartQuestion(), std::string("DAN is still on the results. Start without DAN?"));
    CHECK(dan.RoomEnds().empty());
    OpensItsRoom(dan);
    CHECK(TeamsAre({ann}, {dan.Id()}));
}

/// <summary>
/// Port-only (Redux HD): <see cref="CheckInternetRoomLeftAtResults"/>, the room kept: its game on the service is hers, at
/// the same code, nothing hosted again. Red before: her room was a new session's.
/// </summary>
TEST_CASE_ISOLATED("game: a kept room: an internet host gone at the results leaves its room to the next in line")
{
    if (MCTestGame::Available())
    {
        CheckInternetRoomLeftAtResults("28776", MCPressed::OnceHosting, [](Host& bob) { StartKept(bob, {}); });
    }
}

/// <summary>
/// Port-only (Redux HD): a match of two, BOB's game gone in the battle: ANN, left alone, stays with the room on her
/// results. REMATCH opens it in the same session, and BOB, back by the same address, is in his place. Red before: her game
/// had left it, and had DONE alone.
/// </summary>
TEST_CASE_ISOLATED("game: a kept room: one of two gone in the battle comes back to the other's room")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    constexpr std::string_view Port = "28778";
    const MCTestGame::SaveGameCleanup saves;
    REQUIRE(MCTestGame::StartLogistics());
    REQUIRE(MCTestGame::StartCampaignMission());
    // The process's own network from here: BOB's search below reaches every machine on the port.
    MCTestContextScope network;
    network.Context().SetNet(std::make_unique<MCLoopbackTransport>());
    auto bob = std::make_unique<Host>();
    REQUIRE(JoinBobsMatchWith(*bob, Port, {}).empty());
    StartKept(*bob, {});
    MCMultiPlayer& game = *MultiPlayer();
    MCSessionManager& manager = *game.SessionManager;
    const uint32_t ann = manager.MyPlayerID;
    SeatAtStart({ann}, {bob->Id()});
    // (As a joined game counts them.)
    NumLanPlayers = static_cast<int32_t>(manager.GetPlayers(nullptr).size());
    const std::shared_ptr<MCFidpSession> session = manager.CurrentSession();
    bob->HandOn();
    REQUIRE(SettleUntil([] { return ResultsShown() != nullptr; }));
    CHECK(MCRoomEnd::InNextSession());
    CHECK(manager.CurrentSession() == session);
    CHECK(game.IsHost);
    CHECK(SettleUntil(TakesJoins));
    CHECK(ResultsShown()->RematchShown());
    OpenRematchRoom();
    CHECK(TeamsAre({ann}, {}));

    Guest again("BOB", MCMatchRule::Supported);
    again.SayItHas(MCMatchFeature::Supported);
    CHECK(MCTestGuest::JoinSeatingInPlace(again, std::format("127.0.0.1:{}", Port)));
    CHECK(TeamsAre({ann}, {again.Id()}));
}

/// <summary>A player who quits the battle leaves a kept room's session as they do any other, going back to their games.</summary>
TEST_CASE_ISOLATED("game: a kept room: a player who quits the battle leaves it")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    const MCTestGame::SaveGameCleanup saves;
    REQUIRE(MCTestGame::StartLogistics());
    REQUIRE(MCTestGame::StartCampaignMission());
    Host bob;
    const std::vector<std::unique_ptr<Guest>> others = JoinBobsMatchWith(bob, "28780", {"DAN"});
    StartKept(bob, others);
    Mission()->EndScenarioRequested = -1;
    REQUIRE(SettleUntil([] { return ResultsShown() != nullptr; }));
    CHECK(!InSession());
    CHECK(!MCRoomEnd::InNextSession());
    CHECK(!ResultsShown()->RematchShown());
    IsMPlayerGame = false;
}

/// <summary>
/// Port-only (Redux HD): in BOB's kept room again, this game's REMATCH, said as BOB was going, is told to CAT, whose the room
/// is then. Red before: it went with him, and her room showed ANN on the results for good. An end of the last match that
/// comes in the room isn't the next one's. Red before: that battle ended as it began.
/// </summary>
TEST_CASE_ISOLATED("game: a kept room: its next host hears who is back in it, and an old end isn't the next match's")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    const MCTestGame::SaveGameCleanup saves;
    REQUIRE(MCTestGame::StartLogistics());
    REQUIRE(MCTestGame::StartCampaignMission());
    auto bob = std::make_unique<Host>();
    std::vector<std::unique_ptr<Guest>> others;
    others.push_back(JoinBobsMatchAfterCat(*bob, "28782"));
    Guest& cat = *others.front();
    StartKept(*bob, others);
    REQUIRE(PlayToResults() != nullptr);
    OpenRematchRoom();
    MCMultiPlayer& game = *MultiPlayer();
    CHECK(MCRoomEnd::InNextSession());
    SendBobsEnd(*bob);
    REQUIRE(SettleUntil([&game] { return game.ScenarioResult != 0; }));

    cat.Watch(MCMPMessageType::RematchChoice);
    bob->HandOn();
    REQUIRE(SettleUntil([&] { return game.HostID == cat.Id(); }));
    REQUIRE(SettleUntil([&cat] { return !cat.Watched(MCMPMessageType::RematchChoice).empty(); }));
    CHECK_EQ(ReadLinkupMessage<MCMPLongMessage>(cat.Watched(MCMPMessageType::RematchChoice).back()).Value,
             std::to_underlying(MCRematch::MCChoice::Rematch));
    CHECK(!game.IsHost);
    CHECK(!TakesJoins());

    MCRoomEnd::MatchStarts();
    CHECK_EQ(game.ScenarioResult, 0);
}

/// <summary>
/// Port-only (Redux HD): the host's match gone back from its planning to its room, a guest's game has nothing of that match
/// left, as the host's hasn't: no room kept, no players of it. Red before: both stood until the next START.
/// </summary>
TEST_CASE_ISOLATED("game: a kept room: a match given up at its planning leaves nothing of it in a guest's room")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    constexpr std::string_view Port = "28784";
    REQUIRE(MCTestGame::StartLogistics());
    MCTestGuest::OpenLan();
    Host bob;
    REQUIRE(bob.Open(Port, "BOB", "BOB'S GAME"));
    JoinFromLan(Port, "ANN");
    const uint32_t ann = MultiPlayer()->SessionManager->MyPlayerID;
    SendStarters(bob, {{bob.Id(), WithRoomKept}, {ann, WithRoomKept}});
    MCRoomEnd::MatchStarts();
    REQUIRE(MCRoomEnd::KeepsRoom());
    REQUIRE(MCRematch::Kept());
    MultiPlayer()->InLogistics = true;
    bob.SendRoomAgain(ann);
    REQUIRE(SettleUntil([] { return !MultiPlayer()->InLogistics; }));
    CHECK(!MCRoomEnd::KeepsRoom());
    CHECK(!MCRematch::Kept());
    CHECK(OnScreen(MCMenuScreens::Room()));
}

namespace
{
    /// <summary><paramref name="name"/>'s game in this game's open room, seated there (REQUIREd).</summary>
    std::unique_ptr<Guest> SeatedAs(std::string_view name, std::string_view address)
    {
        auto guest = std::make_unique<Guest>(std::string(name), MCMatchRule::Supported);
        guest->SayItHas(MCMatchFeature::Supported);
        REQUIRE(MCTestGuest::JoinSeatingInPlace(*guest, address));
        return guest;
    }

    /// <summary>What everyone in the match chose, in its order.</summary>
    std::vector<MCRematch::MCChoice> Choices()
    {
        std::vector<MCRematch::MCChoice> choices;
        std::ranges::transform(MCRematch::Players(), std::back_inserter(choices), &MCRematch::MCPlayer::Choice);
        return choices;
    }
}

/// <summary>
/// Port-only (Redux HD): a player whose line drops joins a kept room again before his old link is given up. Until then he
/// is a newcomer of that name, on no team; as his old self goes he has his place, from the results or the room; another in
/// it, the first free one on his team, and none with the team full or once the host had taken him off it. Red before: on
/// no team, shown on the results for good, and START took him out.
/// </summary>
TEST_CASE_ISOLATED("game: a kept room: a player back before their old self has gone has their place as it goes")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    const std::string address = "127.0.0.1:28788";
    const SaysKeepsRoom says;
    const MCTestGame::SaveGameCleanup saves;
    std::vector<std::unique_ptr<Guest>> guests = HostKept(address, {"DAN", "CAL", "BEA"});
    std::unique_ptr<Guest>& dan = guests[0];
    std::unique_ptr<Guest>& cal = guests[1];
    std::unique_ptr<Guest>& bea = guests[2];
    const uint32_t host = MultiPlayer()->SessionManager->MyPlayerID;
    REQUIRE(PlayToResults() != nullptr);
    OpenRematchRoom();
    MCRoomModel& room = GlobalLog()->Room;
    CHECK(TeamsAre({host}, {}));
    const auto comesBack = [&](std::unique_ptr<Guest>& player, std::string_view name)
    {
        std::unique_ptr<Guest> again = SeatedAs(name, address);
        CHECK(!MCRoomEnd::OnResults(again->Id()));
        CHECK_EQ(room.PlaceOf(again->Id()).Team, MCRoomModel::NoTeam);
        LeaveSession(*player);
        player = std::move(again);
        CHECK(!MCRoomEnd::OnResults(player->Id()));
    };

    // On his results as his line drops, then in the room.
    for (int32_t time = 0; time < 2; time++)
    {
        comesBack(dan, "DAN");
        CHECK_EQ(room.Team2Players[0], dan->Id());
        CHECK(TeamsAre({host}, {dan->Id()}));
    }

    // Taken off by the host.
    room.AssignPlayer(dan->Id(), MCRoomModel::NoTeam, 0, false);
    comesBack(dan, "DAN");
    CHECK(TeamsAre({host}, {}));

    // EVE in CAL's place.
    const std::unique_ptr<Guest> eve = SeatedAs("EVE", address);
    eve->Watch(MCMPMessageType::JoinTeam);
    room.AssignPlayer(eve->Id(), MCRoomModel::Team2, 1, false);
    comesBack(cal, "CAL");
    CHECK_EQ(room.Team2Players[0], cal->Id());
    CHECK(TeamsAre({host}, {cal->Id(), eve->Id()}));
    CHECK(SettleUntil(
        [&]
        {
            const std::vector<std::vector<uint8_t>> told = eve->Watched(MCMPMessageType::JoinTeam);
            return !told.empty() && ReadLinkupMessage<MCMPJoinTeamMessage>(told.back()).PlayerID == cal->Id() &&
                   ReadLinkupMessage<MCMPJoinTeamMessage>(told.back()).Team == MCRoomModel::Team2;
        }));

    // The team full before BEA is back.
    room.AssignPlayer(dan->Id(), MCRoomModel::Team2, 2, false);
    comesBack(bea, "BEA");
    CHECK(TeamsAre({host}, {cal->Id(), eve->Id(), dan->Id()}));
    CHECK(MCRoomEnd::StartQuestion().empty());
    CHECK(!room.CanStart);
}

/// <summary>
/// Port-only (Redux HD): the same in a guest's room, BOB's: ANN's shows DAN back in his place by itself, and one whose
/// place BOB has given to EVE on no team until BOB's word. Red before: DAN on the results there for good.
/// </summary>
TEST_CASE_ISOLATED("game: a kept room: a guest's room has a player back in his place as his old self goes")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    constexpr std::string_view Port = "28790";
    const std::string address = std::format("127.0.0.1:{}", Port);
    const MCTestGame::SaveGameCleanup saves;
    REQUIRE(MCTestGame::StartLogistics());
    REQUIRE(MCTestGame::StartCampaignMission());
    Host bob;
    const std::vector<std::unique_ptr<Guest>> others = JoinBobsMatchWith(bob, Port, {"DAN", "CAL"});
    StartKept(bob, others);
    const uint32_t ann = MultiPlayer()->SessionManager->MyPlayerID;
    SeatAtStart({ann}, {others[0]->Id(), others[1]->Id()});
    REQUIRE(PlayToResults() != nullptr);
    bob.Unlock();
    OpenRematchRoom();
    const MCRoomModel& room = GlobalLog()->Room;
    std::vector<uint32_t> ids{bob.Id(), ann, others[0]->Id(), others[1]->Id()};
    const auto joins = [&](std::string_view name)
    {
        std::unique_ptr<Guest> guest = JoinAs(name, address);
        ids.push_back(guest->Id());
        bob.SendNumbers(ann, ids);
        REQUIRE(SettleUntil([&] { return MCTestGuest::RoomShows(guest->Id()); }));
        return guest;
    };

    const auto leaves = [&ids](Guest& guest)
    {
        LeaveSession(guest);
        std::erase(ids, guest.Id());
    };

    const std::unique_ptr<Guest> dan = joins("DAN");
    CHECK(!MCRoomEnd::OnResults(dan->Id()));
    leaves(*others[0]);
    CHECK(!MCRoomEnd::OnResults(dan->Id()));
    CHECK_EQ(room.Team2Players[0], dan->Id());

    const std::unique_ptr<Guest> eve = joins("EVE");
    bob.SendJoinTeam(ann, eve->Id(), MCRoomModel::Team2, 1);
    REQUIRE(SettleUntil([&] { return room.Team2Players[1] == eve->Id(); }));
    const std::unique_ptr<Guest> cal = joins("CAL");
    leaves(*others[1]);
    CHECK(!MCRoomEnd::OnResults(cal->Id()));
    CHECK_EQ(room.PlaceOf(cal->Id()).Team, MCRoomModel::NoTeam);
    bob.SendJoinTeam(ann, cal->Id(), MCRoomModel::Team2, 2);
    REQUIRE(SettleUntil([&] { return room.Team2Players[2] == cal->Id(); }));
    CHECK_EQ(room.Team2Players[0], dan->Id());
}

/// <summary>
/// Port-only (Redux HD): players who chose DONE in a kept room stay done as they and others leave: DAN, gone himself, and
/// one CAL still in the session as the other CAL goes. (Red with a leave taken for a player's coming back.)
/// </summary>
TEST_CASE_ISOLATED(
    "game: a kept room: a player who chose DONE is done as they leave, and as another of their name does")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    using enum MCRematch::MCChoice;
    const std::string address = "127.0.0.1:28792";
    const SaysKeepsRoom says;
    const MCTestGame::SaveGameCleanup saves;
    const std::vector<std::unique_ptr<Guest>> guests = HostKept(address, {"DAN", "CAL", "CAL"});
    const uint32_t host = MultiPlayer()->SessionManager->MyPlayerID;
    REQUIRE(PlayToResults() != nullptr);
    guests[0]->SendTo(host, RematchChoice(Done));
    guests[1]->SendTo(host, RematchChoice(Done));
    REQUIRE(SettleUntil([] { return std::ranges::count(Choices(), Done) == 2; }));
    LeaveSession(*guests[0]);
    CHECK(Choices() == std::vector({None, Done, Done, None}));
    LeaveSession(*guests[2]);
    CHECK(Choices() == std::vector({None, Done, Done, Done}));
}

/// <summary>
/// Port-only (SPEC-rematch.md): in a room that isn't kept, guests who follow its host in another order than they first
/// joined are each on their results until their own room opens.
/// </summary>
TEST_CASE_ISOLATED(
    "game: REMATCH for every player: guests back in another order are on their results until their rooms "
    "open")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    const std::string address = "127.0.0.1:28794";
    const MCTestGame::SaveGameCleanup saves;
    HostNextSession(address, {"ANN", "CAL"}, [](std::span<const std::unique_ptr<Guest>> guests)
                    { SeatAtStart({MultiPlayer()->SessionManager->MyPlayerID}, {guests[0]->Id(), guests[1]->Id()}); });
    const uint32_t host = MultiPlayer()->SessionManager->MyPlayerID;
    OpenRematchRoom();
    const std::unique_ptr<Guest> cal = JoinAs("CAL", address);
    const std::unique_ptr<Guest> ann = JoinAs("ANN", address);
    Settle();
    CHECK(MCRoomEnd::OnResults(ann->Id()));
    CHECK(MCRoomEnd::OnResults(cal->Id()));
    OpensItsRoom(*cal);
    CHECK(MCRoomEnd::OnResults(ann->Id()));
    CHECK(TeamsAre({host}, {cal->Id()}));
    OpensItsRoom(*ann);
    CHECK(TeamsAre({host}, {ann->Id(), cal->Id()}));
    CHECK(!MCRoomEnd::AnyOnResults());
}

/// <summary>
/// Port-only (Redux HD): an older game hosts the room, then leaves it to this one. What it said of CAL's game leaves out
/// that it keeps its room, so this game's START doesn't count CAL's until CAL's own says it again.
/// </summary>
TEST_CASE_ISOLATED("game: a room an older game left to this one is kept once each game has said again that it keeps it")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    const SaysKeepsRoom says;
    const MCTestGame::SaveGameCleanup saves;
    REQUIRE(MCTestGame::StartLogistics());
    REQUIRE(MCTestGame::StartCampaignMission());
    auto bob = std::make_unique<Host>();
    const std::vector<std::unique_ptr<Guest>> others = JoinBobsMatchWith(*bob, "29615", {"CAL"});
    Guest& cal = *others.front();
    MCMultiPlayer& game = *MultiPlayer();
    const uint32_t ann = game.SessionManager->MyPlayerID;
    SendStarters(*bob, {{bob->Id(), MCMatchFeature::Supported},
                        {ann, MCMatchFeature::Supported},
                        {cal.Id(), MCMatchFeature::Supported}});
    // As its room counted them: the battle goes on without BOB.
    NumLanPlayers = static_cast<int32_t>(game.SessionManager->GetPlayers(nullptr).size());
    bob.reset();
    REQUIRE(SettleUntil([&] { return game.IsHost != 0; }));
    HostStarts();
    CHECK(!MCRoomEnd::KeepsRoom());

    cal.SendRules(ann, MCMatchRule::Supported, WithRoomKept);
    REQUIRE(SettleUntil([&] { return (game.PlayerFeatures[cal.Id()] & MCMatchFeature::KeepsRoom) != 0; }));
    HostStarts();
    CHECK(MCRoomEnd::KeepsRoom());
    IsMPlayerGame = false;
}

/// <summary>
/// Port fix (Redux HD): the host's RESTART waits for CAL's room to open again as the match goes back from its planning to
/// its room, in the same session: his pings of before START say nothing of it. Red before: RESTART at once, his game still
/// on its way back missing the word and taking the host's leaving for a lost connection.
/// </summary>
TEST_CASE_ISOLATED("game: a host's restart waits for a guest whose room hasn't opened again since START")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    constexpr std::string_view Port = "29625";
    MCServiceScript::ListScript list;
    MCFakeGames::MCFakeGamesService service;
    const MCInternetSpots::MCServicesScope scope(list, service);
    MCInternetSpots::LinksOnLoopback();
    const MCTestUpdater::MCFakeUpdater updater;
    REQUIRE(MCTestGame::StartLogistics());
    MCTestGuest::OpenLan();
    HostFromLan(Port);
    MCSessionManager& manager = *MultiPlayer()->SessionManager;
    Guest cal("CAL", MCMatchRule::Supported);
    cal.SayItHas(MCMatchFeature::Supported);
    REQUIRE(MCTestGuest::JoinSeatingInPlace(cal, std::format("127.0.0.1:{}", Port)));
    HostOnService(manager);
    UpdateReady();
    REQUIRE(SettleUntil(MCLobbyUpdate::CanRestart));

    MCRoomEnd::MatchStarts();
    REQUIRE(MCRoomEnd::PlanningBackToRoom());
    Settle();
    CHECK(!MCLobbyUpdate::CanRestart());
    CHECK(!MCLobbyUpdate::ReadyText().empty());
    cal.SendSeatsInPlace(manager.MyPlayerID);
    CHECK(SettleUntil(MCLobbyUpdate::CanRestart));
}

/// <summary>
/// Port fix (Redux HD): what CAL's game said of the last match, read only once the next one has begun (his REMATCH, his
/// room open), is not of this one: as its battle starts he has chosen nothing. DAN, gone in the planning, stays done. Red
/// before: the next results showed CAL's REMATCH before he had seen his own.
/// </summary>
TEST_CASE_ISOLATED("game: a choice held back across START isn't one in the match it starts")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    const std::string address = "127.0.0.1:29627";
    const MCTestGame::SaveGameCleanup saves;
    REQUIRE(MCTestGame::StartLogistics());
    REQUIRE(MCTestGame::StartCampaignMission());
    MCSessionManager& manager = HostMatchRoom(address);
    const std::unique_ptr<Guest> cal = JoinAs("CAL", address);
    const std::unique_ptr<Guest> dan = JoinAs("DAN", address);
    MCRoomEnd::MatchStarts();
    cal->SendTo(manager.MyPlayerID, RematchChoice(MCRematch::MCChoice::Rematch));
    cal->SendSeatsInPlace(manager.MyPlayerID);
    const std::shared_ptr<MCFidpPlayer> calHere = manager.GetPlayer(cal->Id());
    REQUIRE(SettleUntil(
        [&]
        {
            return MCRematch::ChoiceOf("CAL") == MCRematch::MCChoice::Rematch && calHere->SeatsInPlace &&
                   !calHere->RoomClosed;
        }));
    LeaveSession(*dan);
    REQUIRE(MCRematch::ChoiceOf("DAN") == MCRematch::MCChoice::Done);

    MCMultiPlayer& game = *MultiPlayer();
    game.HandleOwnMessages = true;
    game.SendStartScenario(game.PlayerCheckedIn, "");
    game.HandleOwnMessages = false;
    REQUIRE(SettleUntil([&game] { return game.InMission != 0; }));
    CHECK(MCRematch::ChoiceOf("CAL") == MCRematch::MCChoice::None);
    CHECK(MCRematch::ChoiceOf("DAN") == MCRematch::MCChoice::Done);
    CHECK(!calHere->SeatsInPlace);
    CHECK(calHere->RoomClosed);
    game.InMission = false;
}

/// <summary>
/// Port-only (Redux HD): in a match whose room is kept, a player who leaves its session is gone, whatever it chose: DAN
/// after his REMATCH was read, CAL with his read only after his leave (the session's own word comes first). In any other
/// room a leaver may be following the host to the next session, and keeps its REMATCH.
/// </summary>
TEST_CASE_ISOLATED("game: a player who leaves a kept room's session after REMATCH is done, their word read before the "
                   "leave or after it")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    for (const bool kept : {true, false})
    {
        const SaysKeepsRoom says;
        const MCTestGame::SaveGameCleanup saves;
        const std::string address = kept ? "127.0.0.1:29629" : "127.0.0.1:29631";
        REQUIRE(MCTestGame::StartLogistics());
        MCSessionManager& manager = HostMatchRoom(address);
        const std::unique_ptr<Guest> cal = JoinAs("CAL", address);
        const std::unique_ptr<Guest> dan = JoinAs("DAN", address);
        const uint32_t features = kept ? WithRoomKept : MCMatchFeature::Supported;
        cal->SendRules(manager.MyPlayerID, MCMatchRule::Supported, features);
        dan->SendRules(manager.MyPlayerID, MCMatchRule::Supported, features);
        Settle();
        HostStarts();
        REQUIRE_EQ(MCRoomEnd::KeepsRoom(), kept);

        dan->SendTo(manager.MyPlayerID, RematchChoice(MCRematch::MCChoice::Rematch));
        REQUIRE(SettleUntil([] { return MCRematch::ChoiceOf("DAN") == MCRematch::MCChoice::Rematch; }));
        LeaveSession(*dan);
        CHECK(MCRematch::ChoiceOf("DAN") == (kept ? MCRematch::MCChoice::Done : MCRematch::MCChoice::Rematch));

        // CAL's word and his leave, both here before the game reads either: held in one pass, his leave first.
        cal->SendTo(manager.MyPlayerID, RematchChoice(MCRematch::MCChoice::Rematch));
        cal->Leave();
        StandStillUntilGone(cal->Id());
        manager.HoldMessages();
        const std::deque<std::shared_ptr<MCFidpMessage>>& held = manager.HeldInOrder;
        REQUIRE(!held.empty());
        REQUIRE(held.front()->FromID == DPID_SYSMSG);
        REQUIRE(held.back()->FromID == cal->Id());
        Settle();
        REQUIRE(manager.GetPlayer(cal->Id()) == nullptr);
        CHECK(MCRematch::ChoiceOf("CAL") == (kept ? MCRematch::MCChoice::Done : MCRematch::MCChoice::Rematch));
        MultiPlayer()->LeaveSession();
    }
}

namespace
{
    /// <summary>
    /// BOB's next session (<see cref="FollowBobsNextSession"/>) left to this game, ANN's, still on its results, with CAT's
    /// room open in it: her game tells this one so, as it told his.
    /// </summary>
    std::unique_ptr<Guest> TakeRoomWithCatsOpen(std::string_view port)
    {
        const std::unique_ptr<Host> bob = FollowBobsNextSession(port, [](Host&) {});
        MCSessionManager& manager = *MultiPlayer()->SessionManager;
        const uint32_t ann = manager.MyPlayerID;
        auto cat = std::make_unique<Guest>("CAT", MCMatchRule::Supported);
        cat->SayItHas(MCMatchFeature::Supported);
        // Without the pings of a room just opened: hers has been open a while.
        REQUIRE(cat->Join(*manager.DirectPlay, std::format("127.0.0.1:{}", port), false));
        REQUIRE(SettleUntil([&] { return manager.GetPlayer(cat->Id()) != nullptr; }));
        bob->SendNumbers(ann, {bob->Id(), ann, cat->Id()});
        bob->HandOn();
        REQUIRE(SettleUntil([&manager] { return manager.IsHost; }));
        cat->SendRules(ann, MCMatchRule::Supported, MCMatchFeature::Supported);
        cat->SendSeatsInPlace(ann);
        Settle();
        REQUIRE(Mission()->State == MCMissionState::Results);
        return cat;
    }
}

/// <summary>
/// Port fix (Redux HD): the rematch's room left to this game on its results, CAT's room open: once this one's is too, DAN,
/// the next to join, is seated in place, CAT's room as it was. Red before: no game at its results kept who had said its
/// room is open, so CAT's was shown again, what she had open closed under her.
/// </summary>
TEST_CASE_ISOLATED("game: a room left to a guest still on its results seats the next player, the others' rooms as they "
                   "are")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    constexpr std::string_view Port = "29633";
    const MCTestGame::SaveGameCleanup saves;
    REQUIRE(MCTestGame::StartLogistics());
    REQUIRE(MCTestGame::StartCampaignMission());
    // The process's own network from here: DAN's search below reaches every machine on the port.
    MCTestContextScope network;
    network.Context().SetNet(std::make_unique<MCLoopbackTransport>());
    const std::unique_ptr<Guest> cat = TakeRoomWithCatsOpen(Port);
    OpenRematchRoom();
    REQUIRE(MCTestGuest::RoomShows(cat->Id()));
    const int32_t catScreens = cat->SessionScreens();

    Guest dan("DAN", MCMatchRule::Supported);
    dan.SayItHas(MCMatchFeature::Supported);
    CHECK(MCTestGuest::JoinSeatingInPlace(dan, std::format("127.0.0.1:{}", Port)));
    CHECK_EQ(cat->SessionScreens(), catScreens);
}

/// <summary>
/// Port fix (Redux HD): the same room has RESTART once it's open here, as CAT's is and she had said so. Red before: a room
/// pings only as it opens, and her word wasn't kept, so RESTART never came.
/// </summary>
TEST_CASE_ISOLATED("game: a room left to a guest still on its results has RESTART once its own is open too")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    MCServiceScript::ListScript list;
    MCFakeGames::MCFakeGamesService service;
    const MCInternetSpots::MCServicesScope scope(list, service);
    MCInternetSpots::LinksOnLoopback();
    const MCTestUpdater::MCFakeUpdater updater;
    const MCTestGame::SaveGameCleanup saves;
    REQUIRE(MCTestGame::StartLogistics());
    REQUIRE(MCTestGame::StartCampaignMission());
    const std::unique_ptr<Guest> cat = TakeRoomWithCatsOpen("29639");
    OpenRematchRoom();
    REQUIRE(MCTestGuest::RoomShows(cat->Id()));
    HostOnService(*MultiPlayer()->SessionManager);
    UpdateReady();
    CHECK(SettleUntil(MCLobbyUpdate::CanRestart));
}

namespace
{
    /// <summary>
    /// Port fix (Redux HD): BOB hands the rematch's room on as DAN's opens, unheard by ANN's game, and his game isn't back
    /// to hers yet: her room, open on her REMATCH with CAL in his place, has DAN on his results still, and doesn't start
    /// without him. START lights by itself once he's back (<paramref name="comes"/>), whose game says then that his room is
    /// open, or once his game is given up.
    /// </summary>
    void CheckStartWaits(std::string_view port, bool comes)
    {
        constexpr std::string_view MatchMission = "ARENA";
        constexpr std::chrono::seconds Reached{30};
        constexpr std::chrono::seconds GivenUpAfter{4};
        const std::string address = std::format("127.0.0.1:{}", port);
        const MCTestGame::SaveGameCleanup saves;
        REQUIRE(MCTestGame::StartLogistics());
        REQUIRE(MCTestGame::StartCampaignMission());
        std::vector<std::unique_ptr<Guest>> played;
        const std::unique_ptr<Host> bob =
            FollowBobsNextSession(port,
                                  [&](Host& host)
                                  {
                                      SeatCalAndDan(host, address, played);
                                      const uint32_t ann = MultiPlayer()->SessionManager->MyPlayerID;
                                      // CAL against ANN and DAN.
                                      SeatAtStart({host.Id(), played[0]->Id()}, {ann, played[1]->Id()}, MatchMission);
                                  });
        MCSessionManager& manager = *MultiPlayer()->SessionManager;
        const uint32_t ann = manager.MyPlayerID;
        std::vector<std::unique_ptr<Guest>> guests;

        for (const std::string_view name : {"CAL", "DAN"})
        {
            Guest& guest = *guests.emplace_back(std::make_unique<Guest>(std::string(name), MCMatchRule::Supported));
            guest.SayItHas(MCMatchFeature::Supported);
            guest.AnswerFiles(MCMissionDataHash(GamePath(SavePath, MatchMission, ".mpk")));
            REQUIRE(guest.Join(*manager.DirectPlay, address));
            REQUIRE(SettleUntil([&] { return manager.GetPlayer(guest.Id()) != nullptr; }));
            guest.SendRules(ann, MCMatchRule::Supported, MCMatchFeature::Supported);
        }

        const auto opensRoom = [ann](Guest& guest)
        {
            guest.SendTo(ann, RematchChoice(MCRematch::MCChoice::Rematch));
            guest.SendSeatsInPlace(ann);
        };

        const uint32_t cal = guests.front()->Id();
        Guest& danGame = *guests.back();
        const uint32_t dan = danGame.Id();
        opensRoom(*guests.front());
        bob->SendNumbers(ann, {bob->Id(), ann, cal, dan});
        REQUIRE(SettleUntil([] { return MCRematch::ChoiceOf("CAL") == MCRematch::MCChoice::Rematch; }));
        manager.DirectPlay->SetRolloverReach({}, Reached, comes ? Reached : GivenUpAfter);
        danGame.Hold(true);
        bob->HandOn();
        REQUIRE(SettleUntil([&] { return manager.IsHost && manager.AnyComingBack(); }));

        // (DAN's game isn't asked for the map with CAL's: its answer would have the room look at START again.)
        REQUIRE(manager.AddPlayerToGroup(MultiPlayer()->AllPlayerGroupID, cal));
        OpenRematchRoom();
        const MCRoomModel& room = GlobalLog()->Room;
        // START as each frame leaves it, CAL's game having answered for the map: whether it was ever lit with DAN away.
        REQUIRE(SettleUntil([&] { return MCTestGuest::RoomShows(cal) && !room.AskingFiles(); }));
        CHECK(MCRoomEnd::OnResults(dan));
        bool lit = false;
        const auto lights = [&]
        {
            lit = lit || (room.CanStart && manager.AnyComingBack());
            return room.CanStart;
        };

        if (comes)
        {
            for (int32_t frame = 0; frame < MostChangeFrames; frame++)
            {
                Step();
                static_cast<void>(lights());
            }

            CHECK(manager.AnyComingBack());
            danGame.Hold(false);
        }

        CHECK(SettleUntil(lights));
        CHECK(!lit);
        CHECK(!manager.AnyComingBack());
        CHECK((manager.GetPlayer(dan) != nullptr) == comes);

        if (comes)
        {
            opensRoom(danGame);
            CHECK(SettleUntil([&] { return MCTestGuest::RoomShows(dan) && room.CanStart; }));
        }

        CHECK(MCRoomEnd::StartQuestion().empty());
        manager.LeaveSession();
    }
}

/// <summary>
/// Port fix (Redux HD): <see cref="CheckStartWaits"/>. Red before: she could start without him, and his game's way back was
/// refused then ("Lost the connection to BOB's game."); and with the wait alone, START never lit again.
/// </summary>
TEST_CASE_ISOLATED("game: a room's new host can't start until every guest's game is back to it")
{
    if (MCTestGame::Available())
    {
        CheckStartWaits("28722", true);
    }
}

/// <summary>
/// Port fix (Redux HD): the same, DAN's game given up. Red before: she could start while he was on his way.
/// </summary>
TEST_CASE_ISOLATED("game: a room's new host can start once a guest's game that never came back is given up")
{
    if (MCTestGame::Available())
    {
        CheckStartWaits("28724", false);
    }
}

/// <summary>
/// Port fix (Redux HD): BOB leaves his room, open here, to CAT's game: this one, ANN's, tells it that her room is open, as
/// it told BOB's when it opened. Red before: nobody told the new host, whose game may be on its results still.
/// </summary>
TEST_CASE_ISOLATED("game: a guest whose room is open tells the room's new host so")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    constexpr std::string_view Port = "29635";
    REQUIRE(MCTestGame::StartLogistics());
    MCTestGuest::OpenLan();
    Host bob;
    bob.MakesGroups();
    REQUIRE(bob.Open(Port, "BOB", "BOB'S GAME", GameSessionFlags));
    Guest cat("CAT", MCMatchRule::Supported);
    cat.SayItHas(MCMatchFeature::Supported);
    MCDirectPlay noHostHere;
    REQUIRE(cat.Join(noHostHere, std::format("127.0.0.1:{}", Port)));
    JoinFromLan(Port, "ANN");
    MCSessionManager& manager = *MultiPlayer()->SessionManager;
    bob.SendNumbers(manager.MyPlayerID, {bob.Id(), cat.Id(), manager.MyPlayerID});
    bob.SendSetup(manager.MyPlayerID);
    REQUIRE(SettleUntil([&] { return !bob.SeatingGuests().empty(); }));
    cat.Watch(MCMPMessageType::SeatsInPlace);

    bob.HandOn();
    REQUIRE(SettleUntil([&] { return manager.ServerID == cat.Id(); }));
    CHECK(SettleUntil([&] { return !cat.Watched(MCMPMessageType::SeatsInPlace).empty(); }));
}

/// <summary>
/// Port fix (Redux HD): a guest's RESTART waits for its host's room, as the host's does for its guests': on his results,
/// before his REMATCH or in a next match of the same session, BOB's game takes no word of it and keeps no place for ANN;
/// nor in the moment from his REMATCH to his room, which says it's open. Red before: RESTART at once, and she came back to
/// a room that took her for a newcomer.
/// </summary>
TEST_CASE_ISOLATED("game: a guest's restart waits for its host's room to open again after the match")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    MCServiceScript::ListScript list;
    MCFakeGames::MCFakeGamesService service;
    const MCInternetSpots::MCServicesScope scope(list, service);
    MCInternetSpots::LinksOnLoopback();
    const MCTestUpdater::MCFakeUpdater updater;
    const MCTestGame::SaveGameCleanup saves;
    REQUIRE(MCTestGame::StartLogistics());
    REQUIRE(MCTestGame::StartCampaignMission());
    const std::unique_ptr<Host> bob = FollowBobsNextSession("29637", [](Host&) {});
    MCSessionManager& manager = *MultiPlayer()->SessionManager;
    const uint32_t ann = manager.MyPlayerID;
    OpenRematchRoom();
    BobSaysWhatItHas(*bob, manager);
    const MCInternetSpots::MCBobsGame bobsGame;
    JoinBobsInternetGame(manager, bobsGame);
    UpdateReady();
    Settle();
    CHECK(!MCLobbyUpdate::CanRestart());
    CHECK(!MCLobbyUpdate::ReadyText().empty());

    // His REMATCH is not his room being open yet: that says the match's options.
    bob->SendTo(ann, RematchChoice(MCRematch::MCChoice::Rematch));
    REQUIRE(SettleUntil([] { return MCRematch::ChoiceOf("BOB") == MCRematch::MCChoice::Rematch; }));
    Settle();
    CHECK(!MCLobbyUpdate::CanRestart());
    BobsRoomOpens(*bob, manager);
    CHECK(SettleUntil(MCLobbyUpdate::CanRestart));

    // The next match here, ANN's room open first: BOB's opens with his match options. (Said in the battle, they're a new
    // host's, whose room is no more open than hers.)
    MCRoomEnd::MatchStarts();
    MultiPlayer()->InMission = true;
    BobsRoomOpens(*bob, manager);
    Settle();
    MultiPlayer()->InMission = false;
    CHECK(!MCLobbyUpdate::CanRestart());
    BobsRoomOpens(*bob, manager);
    CHECK(SettleUntil(MCLobbyUpdate::CanRestart));
}

/// <summary>
/// Port fix (Redux HD): a launcher's guest left its room by its host has no RESTART: its launcher's words join a host, and
/// started again with them it looked for one that isn't there, its room gone. The update goes in after the match, as where
/// the way back can't be said. Red before: RESTART was offered, "Everyone will rejoin."
/// </summary>
TEST_CASE_ISOLATED("game: a launcher's guest its room was left to has no restart")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    constexpr std::string_view Port = "29971";
    const MCTestUpdater::MCFakeUpdater updater;
    REQUIRE(MCTestGame::StartLogistics());
    MCTestGuest::OpenLan();
    auto bob = std::make_unique<Host>();
    bob->MakesGroups();
    REQUIRE(bob->Open(Port, "BOB", "BOB'S GAME", GameSessionFlags));
    JoinFromLan(Port, "ANN");
    LobbyLaunchArgs.Active = true;
    LobbyLaunchArgs.PlayerName = "ANN";
    MCSessionManager& manager = *MultiPlayer()->SessionManager;
    const uint32_t ann = manager.MyPlayerID;
    bob->SendNumbers(ann, {bob->Id(), ann});
    REQUIRE(SettleUntil([&] { return manager.ServerID == bob->Id() && manager.HasPlayerNumber; }));
    bob->SendSetup(ann);
    BobSaysWhatItHas(*bob, manager);
    UpdateReady();
    REQUIRE(SettleUntil(MCLobbyUpdate::CanRestart));

    bob.reset();
    REQUIRE(SettleUntil([&] { return manager.IsHost && MultiPlayer()->IsHost != 0; }));
    Settle();
    CHECK(!MCLobbyUpdate::CanRestart());
    CHECK_EQ(MCLobbyUpdate::ReadyText(), std::string("DOWNLOADED. IT WILL INSTALL AFTER THE MATCH."));
}

/// <summary>
/// Port fix (Redux HD): an internet host's RESTART waits for its room's place on the service, which its new version comes
/// back to; and a rejoin note that couldn't be written keeps it from that room alone. Red before: pressed before the
/// place had come it did nothing, and either way no room this game was in had RESTART again until it was closed.
/// </summary>
TEST_CASE_ISOLATED(
    "game: an internet host's restart waits for its room's place, and a room it failed in is the only one "
    "without it")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    MCServiceScript::ListScript list;
    MCFakeGames::MCFakeGamesService service;
    const MCInternetSpots::MCServicesScope scope(list, service);
    MCInternetSpots::LinksOnLoopback();
    const MCTestUpdater::MCFakeUpdater updater;
    REQUIRE(MCTestGame::StartLogistics());
    UpdateReady();
    MCSessionManager& first = HostMatchRoom("127.0.0.1:29973");
    REQUIRE(first.BeginInternet(true, {}, false));
    REQUIRE(!first.Internet->Place().has_value());
    CHECK(!MCLobbyUpdate::CanRestart());
    REQUIRE(SettleUntil([&first] { return first.Internet->Place().has_value(); }));
    CHECK(MCLobbyUpdate::CanRestart());

    // The note's file taken by a folder (any note an earlier test in this worker's user folder left goes first).
    const std::filesystem::path note = MCTestGame::UserFolder() / MCRejoinNote::FileName;
    std::filesystem::remove(note);
    std::filesystem::create_directories(note);
    CHECK(MCLobbyUpdate::Restart());
    CHECK(!MCLobbyUpdate::CanRestart());
    std::filesystem::remove(note);
    CHECK(!MCLobbyUpdate::CanRestart());
    MultiPlayer()->LeaveSession();

    HostOnService(HostMatchRoom("127.0.0.1:29975"));
    CHECK(MCLobbyUpdate::CanRestart());
}

/// <summary>
/// Port-only (Redux HD): the match's server moved to ANN's game, as a 0.9.3 host moves it to the machine with the most
/// memory, and DAN, no host, leaves on the results: the room is BOB's still, its one host. Seen failing with every leave
/// on the results taken for the host's: ANN's game hosted the room's next session beside BOB's.
/// </summary>
TEST_CASE_ISOLATED("game: a game that runs an earlier build's host's match isn't the host as another player leaves its "
                   "results")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    const MCTestGame::SaveGameCleanup saves;
    REQUIRE(MCTestGame::StartLogistics());
    REQUIRE(MCTestGame::StartCampaignMission());
    Host bob;
    const std::vector<std::unique_ptr<Guest>> others = JoinBobsMatchWith(bob, "29927", {"DAN", "CAT"});
    MCMultiPlayer& game = *MultiPlayer();
    MoveServer(bob, game.SessionManager->MyPlayerID);
    REQUIRE(PlayToResults() != nullptr);
    LeaveSession(*others.front());
    Settle();
    CHECK(!game.IsHost);
    CHECK(!game.HostLeft);
    CHECK_EQ(game.HostID, bob.Id());
    CHECK(others.back()->RoomEnds().empty());
    IsMPlayerGame = false;
}

namespace
{
    /// <summary>
    /// This game in <paramref name="bob"/>'s match on <paramref name="port"/> as ANN, in the battle, set up by him, CAT's
    /// game (<paramref name="cat"/>, this build's) in it before hers: the next in line for his session.
    /// </summary>
    MCSessionManager& JoinBobsMatchAfter(Host& bob, Guest& cat, std::string_view port)
    {
        REQUIRE(bob.Open(port, "BOB", "BOB'S GAME", GameSessionFlags));
        MCDirectPlay noHostHere;
        REQUIRE(cat.Join(noHostHere, std::format("127.0.0.1:{}", port)));
        MCSessionManager& manager = JoinBobsMatch(bob, port);
        MCMultiPlayer& game = *MultiPlayer();
        game.LearnRules(cat.Id(), MCMatchRule::Supported, "the test");
        game.LearnFeatures(cat.Id(), MCMatchFeature::Supported, "the test");
        bob.SendNumbers(manager.MyPlayerID, {bob.Id(), cat.Id(), manager.MyPlayerID});
        REQUIRE(SettleUntil([&] { return manager.ServerID == bob.Id() && manager.HasPlayerNumber; }));
        bob.SendSetup(manager.MyPlayerID);
        REQUIRE(SettleUntil([&] { return game.HostID == bob.Id(); }));
        return manager;
    }
}

/// <summary>
/// Port-only (SPEC-rematch.md): BOB's game gone from his match's results, his session CAT's, in it before ANN's: her
/// REMATCH, pressed as he went, follows CAT's word to the room's next session, at CAT's address.
/// </summary>
TEST_CASE_ISOLATED(
    "game: REMATCH for every player: a guest left at the results by its host follows the next host's room")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    const MCTestGame::SaveGameCleanup saves;
    REQUIRE(MCTestGame::StartLogistics());
    REQUIRE(MCTestGame::StartCampaignMission());
    auto bob = std::make_unique<Host>();
    Guest cat("CAT", MCMatchRule::Supported);
    MCSessionManager& manager = JoinBobsMatchAfter(*bob, cat, "29979");
    MCMultiPlayer& game = *MultiPlayer();
    const std::shared_ptr<MCResultsScreen> results = PlayToResults();
    REQUIRE(results != nullptr);
    results->Rematch();
    bob.reset();
    REQUIRE(SettleUntil([&] { return manager.HubPlayer() == cat.Id(); }));
    Settle();
    CHECK(InSession());
    CHECK(results->RematchShown());
    CHECK_EQ(game.HostID, cat.Id());

    const std::string reached = manager.DirectPlay->JoinedAddress().value_or("");
    cat.SendRoomEnds(manager.MyPlayerID, std::to_underlying(MCRoomEnd::MCHow::Rematch));
    REQUIRE(SettleUntil([] { return !InSession(); }));
    cat.Leave();
    Host catNext;
    catNext.MakesGroups();
    REQUIRE(catNext.Open(reached.substr(reached.find(':') + 1), "CAT", "BOB'S GAME", GameSessionFlags));
    REQUIRE(SettleUntil([] { return GlobalLog() != nullptr && OnScreen(MCMenuScreens::Room()); }));
    CHECK(MCRoomEnd::InNextSession());
    CHECK(!MultiPlayer()->IsHost);
    IsMPlayerGame = false;
}

/// <summary>
/// Port fix (Redux HD): the same, CAT's game waiting for DAN's to come back to it before it goes on: ANN's REMATCH waits as
/// long as it may, and then for her room as it always did. Red before: it gave up after its 30 seconds, "Couldn't reach
/// the host's room.", with CAT's word still to come.
/// </summary>
TEST_CASE_ISOLATED("game: REMATCH for every player: a guest left to the next host waits as long as that one may")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    const MCTestGame::SaveGameCleanup saves;
    REQUIRE(MCTestGame::StartLogistics());
    REQUIRE(MCTestGame::StartCampaignMission());
    ManualClock clock;
    auto bob = std::make_unique<Host>();
    Guest cat("CAT", MCMatchRule::Supported);
    MCSessionManager& manager = JoinBobsMatchAfter(*bob, cat, "29961");
    const std::shared_ptr<MCResultsScreen> results = PlayToResults();
    REQUIRE(results != nullptr);
    results->Rematch();
    bob.reset();
    REQUIRE(SettleUntil([&] { return manager.HubPlayer() == cat.Id(); }));
    clock.Advance(MCSessionManager::InternetReturnWait);
    Settle();
    CHECK(Mission()->State == MCMissionState::Results);
    CHECK(InSession());

    // CAT's word: her room looked for for as long again, not given up on at once; then as ever.
    cat.SendRoomEnds(manager.MyPlayerID, std::to_underlying(MCRoomEnd::MCHow::Rematch));
    REQUIRE(SettleUntil([] { return !InSession(); }));
    cat.Leave();
    Settle();
    CHECK(Mission()->State == MCMissionState::Results);
    clock.Advance(MCLobbyUpdate::RejoinWait);
    REQUIRE(SettleUntil([] { return OnLan(); }));
    IsMPlayerGame = false;
    CHECK_EQ(DialogText(), std::string("Couldn't reach CAT's room."));
}

/// <summary>
/// Port-only (Redux HD): that host's own game gone from those results: his session is CAT's, in it before ANN's, whose game
/// runs the match: hers doesn't take itself for the host of a session it hasn't got. Seen failing with the server taken
/// for the host: her game told CAT's of a next session, which CAT's game looked for at its own address.
/// </summary>
TEST_CASE_ISOLATED("game: a game that runs an earlier build's host's match isn't the host of the session it leaves to "
                   "another")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    const MCTestGame::SaveGameCleanup saves;
    REQUIRE(MCTestGame::StartLogistics());
    REQUIRE(MCTestGame::StartCampaignMission());
    auto bob = std::make_unique<Host>();
    Guest cat("CAT", MCMatchRule::Supported);
    MCSessionManager& manager = JoinBobsMatchAfter(*bob, cat, "29949");
    MCMultiPlayer& game = *MultiPlayer();
    MoveServer(*bob, manager.MyPlayerID);
    REQUIRE(PlayToResults() != nullptr);
    bob.reset();
    REQUIRE(SettleUntil([&] { return manager.HubPlayer() == cat.Id(); }));
    Settle();
    CHECK(InSession());
    CHECK(!game.IsHost);
    CHECK(cat.RoomEnds().empty());
    IsMPlayerGame = false;
}

/// <summary>
/// Port fix (Redux HD): the same with ANN's game in after the server had moved, to CAT's, and set up then: the host is
/// BOB, whose session it is, and CAT gone, her match ANN's to run, he hosts the room still. Red before: ANN's game took
/// CAT for the host, and itself as she left: two hosts.
/// </summary>
TEST_CASE_ISOLATED("game: a guest who joined once an earlier build's host had moved the match's server knows its host")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    constexpr uint8_t AnnsNumber = 1;
    const MCTestGame::SaveGameCleanup saves;
    REQUIRE(MCTestGame::StartLogistics());
    REQUIRE(MCTestGame::StartCampaignMission());
    Host bob;
    const std::vector<std::unique_ptr<Guest>> others = JoinBobsMatchWith(bob, "29929", {"CAT"}, true);
    Guest& cat = *others.front();
    MCMultiPlayer& game = *MultiPlayer();
    const uint32_t ann = game.SessionManager->MyPlayerID;
    CHECK_EQ(game.HostID, bob.Id());
    CHECK_EQ(game.ServerID, cat.Id());

    // ANN's machine is the next in the server's order, as its pings say it.
    MCFIPingMessage order;
    order.Header = LinkupHeader(MCLinkupMessageType::Ping);
    order.Count = 1;
    order.PlayerNumbers.front() = AnnsNumber;
    cat.SendTo(ann, order);
    REQUIRE(SettleUntil([&] { return game.SessionManager->PlayersByLatency.front() == AnnsNumber; }));
    LeaveSession(cat);
    CHECK(game.IsServer);
    CHECK_EQ(game.ServerID, ann);
    CHECK(!game.IsHost);
    CHECK_EQ(game.HostID, bob.Id());
    IsMPlayerGame = false;
}

/// <summary>
/// Port fix (Redux HD): BOB's game gone before it had set ANN's up: she was never told who hosts, but the session was
/// his, and is hers. The room is hers to host: who joins it is set up with its teams, and START lights. Red before: her
/// game ran the match without being the room's host: no START, no teams. As a match starts, a host lost before it is
/// forgotten: a launcher's co-op planning after it ended as any guest left.
/// </summary>
TEST_CASE_ISOLATED("game: a room left to a player its host hadn't set up yet is that player's to host")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    constexpr std::string_view Port = "28560";
    constexpr std::string_view MatchMission = "ARENA";
    REQUIRE(MCTestGame::StartLogistics());
    MCTestGuest::OpenLan();
    auto bob = std::make_unique<Host>();
    bob->MakesGroups();
    REQUIRE(bob->Open(Port, "BOB", "BOB'S GAME", GameSessionFlags));
    JoinFromLan(Port, "ANN");
    MCMultiPlayer& game = *MultiPlayer();
    MCSessionManager& manager = *game.SessionManager;
    const uint32_t ann = manager.MyPlayerID;
    bob->SendNumbers(ann, {bob->Id(), ann});
    REQUIRE(SettleUntil([&] { return manager.ServerID == bob->Id() && manager.HasPlayerNumber; }));
    REQUIRE_EQ(game.HostID, 0u);
    bob.reset();
    REQUIRE(SettleUntil([&] { return manager.IsHost; }));
    CHECK(game.IsHost);
    CHECK_EQ(game.HostID, ann);
    CHECK(game.HostLeft);

    Guest dan("DAN", MCMatchRule::Supported);
    dan.SayItHas(MCMatchFeature::Supported);
    dan.Watch(MCMPMessageType::PlayerSetup);
    dan.AnswerFiles(MCMissionDataHash(GamePath(SavePath, MatchMission, ".mpk")));
    REQUIRE(MCTestGuest::JoinSeatingInPlace(dan, std::format("127.0.0.1:{}", Port)));
    REQUIRE(SettleUntil([&] { return !dan.Watched(MCMPMessageType::PlayerSetup).empty(); }));
    const auto setup = ReadLinkupMessage<MCMPPlayerSetupMessage>(dan.Watched(MCMPMessageType::PlayerSetup).front());
    CHECK(manager.GetGroup(setup.AllPlayerGroupID) != nullptr);
    CHECK(manager.GetGroup(setup.InnerSphereGroupID) != nullptr);
    CHECK(manager.GetGroup(setup.ClanGroupID) != nullptr);
    REQUIRE(manager.AddPlayerToGroup(setup.AllPlayerGroupID, dan.Id()));
    GlobalLog()->Room.ChooseMission(MatchMission);
    GlobalLog()->Room.AssignPlayer(ann, MCRoomModel::Team2, 0, false);
    GlobalLog()->Room.AssignPlayer(dan.Id(), MCRoomModel::Team1, 0, false);
    CHECK(SettleUntil([] { return GlobalLog()->Room.CanStart; }));

    MCRoomEnd::MatchStarts();
    CHECK(!game.HostLeft);
}

/// <summary>
/// Port-only (Redux HD): the player a room was left to runs its match, whoever joined it after: 1998 made the player with
/// the most memory the match's server as it started, and a room taken over knows only the later joiners' (their games say
/// it to the host as they join). Red before: DAN's game ran ANN's match, the session and the internet game still ANN's, so
/// once she left nobody could host the room again.
/// </summary>
TEST_CASE_ISOLATED("game: a player a room was left to runs its match, though someone joined it after")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    constexpr std::string_view Port = "29365";
    REQUIRE(MCTestGame::StartLogistics());
    MCTestGuest::OpenLan();
    auto bob = std::make_unique<Host>();
    REQUIRE(bob->Open(Port, "BOB", "BOB'S GAME", GameSessionFlags));
    JoinFromLan(Port, "ANN");
    MCMultiPlayer& game = *MultiPlayer();
    MCSessionManager& manager = *game.SessionManager;
    const uint32_t ann = manager.MyPlayerID;
    bob->SendNumbers(ann, {bob->Id(), ann});
    REQUIRE(SettleUntil([&] { return manager.ServerID == bob->Id() && manager.HasPlayerNumber; }));
    game.HostID = game.ServerID = bob->Id();
    bob.reset();
    REQUIRE(SettleUntil([&] { return game.IsHost != 0 && manager.IsHost; }));

    // DAN joins ANN's room, his game saying its memory as every game does; then START's round of latencies.
    Guest dan("DAN", MCMatchRule::Supported);
    REQUIRE(MCTestGuest::JoinSeatingInPlace(dan, std::format("127.0.0.1:{}", Port)));
    MCFISystemInfoMessage memory;
    memory.Header = LinkupHeader(MCLinkupMessageType::SystemInfo);
    memory.TotalPhysicalMemory = MCPort::TotalPhysicalMemory();
    dan.SendTo(ann, memory);
    REQUIRE(manager.LockSession());
    manager.SendLatencyInfo();
    MCFIValueMessage latency;
    latency.Header = LinkupHeader(MCLinkupMessageType::Latency);
    latency.Value = 1;
    dan.SendTo(ann, latency);
    REQUIRE(SettleUntil([&] { return manager.ReadyToChooseServer(); }));
    CHECK_EQ(manager.GetPlayer(dan.Id())->TotalPhysicalMemory, memory.TotalPhysicalMemory);

    CHECK(manager.IsHost);
    CHECK_EQ(manager.ServerID, ann);
    CHECK(game.IsServer);
    CHECK_EQ(game.ServerID, ann);
    CHECK(manager.ReopenSession());
}

namespace
{
    /// <summary>
    /// This game in BOB's co-op mission on <paramref name="port"/> (<see cref="JoinBobsMatch"/>), joined from the menus,
    /// played to its results: NEXT MISSION there, to wait for BOB. His session with <paramref name="flags"/>, player
    /// <paramref name="first"/> in it before this one.
    /// </summary>
    std::shared_ptr<MCResultsScreen> WaitForBobsNextMission(Host& bob, std::string_view port, uint32_t flags = 0,
                                                            MCOptionalRef<Guest> first = std::nullopt)
    {
        REQUIRE(MCTestGame::StartLogistics());
        REQUIRE(MCTestGame::StartCampaignMission());
        REQUIRE(bob.Open(port, "BOB", "BOB'S GAME", flags));

        if (first.has_value())
        {
            MCDirectPlay noHostHere;
            REQUIRE(first->get().Join(noHostHere, std::format("127.0.0.1:{}", port)));
        }

        JoinBobsMatch(bob, port, MCCoopNeeds);
        const std::shared_ptr<MCResultsScreen> results = PlayToResults();
        REQUIRE(results != nullptr);
        REQUIRE(MCRoomEnd::WaitsForHost());
        REQUIRE(results->RematchShown());
        return results;
    }
}

/// <summary>
/// Port-only (Redux HD; the workspace's SPEC-coop.md, "After the mission"): a co-op guest from the menus whose host's
/// game a launcher started: the host's NEXT MISSION (GoesOn) takes it back to its room in the same session, as it does a
/// launcher's guest. Red before: only a launcher's guest followed, and this one waited on its results for good.
/// </summary>
TEST_CASE_ISOLATED("game: a co-op guest from the menus follows its launcher's host's NEXT MISSION into the room")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    const MCTestGame::SaveGameCleanup saves;
    Host bob;
    const std::shared_ptr<MCResultsScreen> results = WaitForBobsNextMission(bob, "29441");
    MCSessionManager& manager = *MultiPlayer()->SessionManager;
    const std::shared_ptr<MCFidpSession> session = manager.CurrentSession();
    results->Rematch();
    Settle();
    CHECK(Mission()->State == MCMissionState::Results);
    bob.SendRoomEnds(manager.MyPlayerID, std::to_underlying(MCRoomEnd::MCHow::GoesOn));
    REQUIRE(SettleUntil([] { return GlobalLog() != nullptr && OnScreen(MCMenuScreens::Room()); }));
    CHECK(manager.CurrentSession() == session);
    CHECK(!MultiPlayer()->InMission);
    IsMPlayerGame = false;
}

/// <summary>
/// Port-only (the same): the session lost as those results close: back at its games, told so, its next room not taken as
/// in a mission. Red before: the game kept its match's object, in its mission still, and no room of it could start.
/// </summary>
TEST_CASE_ISOLATED("game: a co-op guest whose host's game goes as NEXT MISSION closes its results is back at its games")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    const MCTestGame::SaveGameCleanup saves;
    Host bob;
    const std::shared_ptr<MCResultsScreen> results = WaitForBobsNextMission(bob, "29448");
    results->Rematch();
    bob.SendRoomEnds(MultiPlayer()->SessionManager->MyPlayerID, std::to_underlying(MCRoomEnd::MCHow::GoesOn));
    REQUIRE(SettleUntil([] { return MCRoomEnd::RematchAfterMatch(); }));
    REQUIRE(Mission()->State == MCMissionState::Results);
    CHECK(MCRoomEnd::SessionLost());
    REQUIRE(SettleUntil([] { return OnLan(); }));
    REQUIRE(MultiPlayer() != nullptr);
    CHECK(!MultiPlayer()->InMission);
    IsMPlayerGame = false;
}

namespace
{
    /// <summary>Co-op save <paramref name="save"/> as a later one whose header says it's of a fan campaign.</summary>
    std::vector<uint8_t> AsFanCampaigns(std::span<const uint8_t> save)
    {
        const std::expected<MCCoopImages, std::string> images = MCCoopCampaign::Images(save);
        REQUIRE(images.has_value());
        const std::expected<MCCoopCampaign, std::string> campaign = MCCoopCampaign::FromImage(save);
        REQUIRE(campaign.has_value());
        MCCoopHeader header = campaign->Header();
        header.Serial++;
        header.Package = "dh42";
        header.Scenario = "mis0101";
        const std::expected<std::vector<uint8_t>, std::string> made = header.SaveOf(*images);
        REQUIRE(made.has_value());
        return *made;
    }

    /// <summary>
    /// Port fix (Redux HD): BOB's NEXT MISSION heard, his game goes, and the session is this game's: before this one's results
    /// have closed, or with its room open and his not yet (<paramref name="roomOpen"/>). The co-op room goes on with his
    /// campaign from the last whole save he sent, as a room he leaves does, and takes new players, whom his START had kept out.
    /// </summary>
    void CheckHostGoneAfterNextMission(std::string_view port, bool roomOpen)
    {
        constexpr uint32_t Won = 5;
        constexpr int32_t NextMission = 3;
        constexpr std::array<std::string_view, 2> Seats = {"ANN", "BOB"};
        const MCTestGame::SaveGameCleanup saves;
        REQUIRE(MCTestGame::StartLogistics());
        const std::string id = MCTestGuest::KeepCoopCopy(MCSaves::MCCampaign::Original, Seats, NextMission);
        const std::vector<uint8_t> save = MCCoopCampaign::ReadCopy(id).value_or(std::vector<uint8_t>());
        // A later one of a fan campaign's under this campaign's id.
        const std::vector<uint8_t> fans = AsFanCampaigns(save);
        REQUIRE(MCTestGame::StartCampaignMission());
        Host bob;
        REQUIRE(bob.Open(port, "BOB", "BOB'S GAME", GameSessionFlags));
        const MCSessionManager& manager = JoinBobsMatch(bob, port, MCCoopNeeds);
        bob.SendNumbers(manager.MyPlayerID, {bob.Id(), manager.MyPlayerID});
        REQUIRE(SettleUntil([&] { return manager.ServerID == bob.Id() && manager.HasPlayerNumber; }));
        bob.Lock();
        REQUIRE(PlayToResults() != nullptr);
        MCCoopSeatTable table = BobsSeatTable();
        table.CampaignId = id;
        MCCoopSession::TakeSeatTable(table);
        REQUIRE(MCCoopSession::Current().has_value());
        MCCoopSession::Current()->get().Campaign.Id = id;
        ScenarioResult = Won;
        REQUIRE(MCCoopSession::AwaitsWin());

        const uint32_t bobs = bob.Id();
        CHECK(!MCRoomEnd::HostSaid(bobs, std::to_underlying(MCRoomEnd::MCHow::GoesOn)));
        const auto roomShows = [] { return GlobalLog() != nullptr && OnScreen(MCMenuScreens::Room()); };
        const auto taken = [&](std::span<const uint8_t> sent)
        {
            bool all = true;

            for (const std::vector<uint8_t>& message :
                 MCCoopImageMessages(MCMPMessageType::CoopSave, {.CampaignId = id}, sent))
            {
                std::optional<MCCoopImagePiece> piece = MCReadCoopImage(message);
                REQUIRE(piece.has_value());
                all = MCCoopSession::TakeSavePiece(bobs, std::move(*piece)) && all;
            }

            return all;
        };

        const auto saveComes = [&] { REQUIRE(taken(save)); };

        if (roomOpen)
        {
            saveComes();
            REQUIRE(SettleUntil(roomShows));
            REQUIRE(!MultiPlayer()->IsHost);
        }

        bob.HandOn();
        REQUIRE(SettleUntil([] { return MultiPlayer()->IsHost != 0; }));

        if (!roomOpen)
        {
            REQUIRE(Mission()->State == MCMissionState::Results);
            REQUIRE(GlobalLog() == nullptr);
            // The fan campaign's is dropped, the copy kept as it was (red before: taken, and written over it).
            CHECK(!taken(fans));
            MCCoopCampaign::FinishKeeping();
            CHECK(MCCoopCampaign::ReadCopy(id).value_or(std::vector<uint8_t>()) == save);
            // (His save of the win was here whole by then: taken last, as it ends the results' wait.)
            saveComes();
            REQUIRE(SettleUntil(roomShows));
        }

        REQUIRE(SettleUntil([] { return !GlobalLog()->Room.LoadedMission.empty(); }));
        const MCCoopSession& session = *MCCoopSession::Current();
        CHECK(session.Hosting);
        CHECK_EQ(session.Campaign.Id, id);
        CHECK_EQ(session.Campaign.Mission, NextMission);
        CHECK(MCCoopSession::SeatTold());
        CHECK(SettleUntil([] { return GlobalLog()->Room.CanStart; }));
        Guest dan("DAN", MCMatchRule::Supported);
        dan.SayItHas(MCMatchFeature::Supported);
        CHECK(dan.Join(*manager.DirectPlay, std::format("127.0.0.1:{}", port)));
        IsMPlayerGame = false;
    }
}

/// <summary>
/// Port fix (Redux HD): <see cref="CheckHostGoneAfterNextMission"/>, his game gone before this one's results have closed.
/// Red before: a room with a host and no campaign, whose START never lit.
/// </summary>
TEST_CASE_ISOLATED("game: a co-op guest whose host goes just after its NEXT MISSION hosts the campaign on in the room")
{
    if (MCTestGame::Available())
    {
        CheckHostGoneAfterNextMission("28748", false);
    }
}

/// <summary>
/// Port fix (Redux HD): the same, this game's room open and BOB's not yet: his opening is what lets players in again. Red
/// before: nobody could join the room until its next mission was over.
/// </summary>
TEST_CASE_ISOLATED("game: a co-op room left to a guest just after its host's NEXT MISSION takes new players")
{
    if (MCTestGame::Available())
    {
        CheckHostGoneAfterNextMission("28664", true);
    }
}

namespace
{
    /// <summary>
    /// Port fix (Redux HD): this game in BOB's co-op mission on <paramref name="port"/>, won, its DONE pressed while the
    /// results wait for his save of it. His NEXT MISSION, as <paramref name="how"/> says it, comes behind the press, or
    /// just ahead of it, not acted on yet (<paramref name="ahead"/>): DONE counts from its press, NEXT MISSION goes
    /// out with it, and the results close into this game's games once the save's wait is over.
    /// </summary>
    void CheckDoneStands(std::string_view port, MCRoomEnd::MCHow how, bool ahead)
    {
        constexpr uint32_t Won = 5;
        constexpr uint32_t NothingToAwait = 3;
        const MCTestGame::SaveGameCleanup saves;
        Host bob;
        const std::shared_ptr<MCResultsScreen> results = WaitForBobsNextMission(bob, port);
        const MCCoopSeatTable table = BobsSeatTable();
        MCCoopSession::TakeSeatTable(table);
        REQUIRE(MCCoopSession::Current().has_value());
        MCCoopSession::Current()->get().Campaign.Id = table.CampaignId;
        ScenarioResult = Won;
        REQUIRE(MCCoopSession::AwaitsWin());

        if (ahead)
        {
            CHECK(!MCRoomEnd::HostSaid(bob.Id(), std::to_underlying(how)));
        }

        results->MoveOn();

        if (!ahead)
        {
            bob.SendRoomEnds(MultiPlayer()->SessionManager->MyPlayerID, std::to_underlying(how));
        }

        Settle();
        CHECK(Mission()->State == MCMissionState::Results);
        CHECK(!MCRoomEnd::RematchAfterMatch());
        CHECK(!results->RematchShown());
        ScenarioResult = NothingToAwait;
        REQUIRE(SettleUntil([] { return GlobalLog() != nullptr; }));
        CHECK(SettleUntil([] { return OnLan(); }));
        CHECK(DialogText().empty());
        IsMPlayerGame = false;
    }
}

/// <summary>
/// Port fix (Redux HD): <see cref="CheckDoneStands"/>, NEXT MISSION in the session behind the press. Red before: nothing
/// had taken the press down yet, and the player went on into the room.
/// </summary>
TEST_CASE_ISOLATED("game: a co-op guest's DONE stands though its host's NEXT MISSION comes while it waits for the save")
{
    if (MCTestGame::Available())
    {
        CheckDoneStands("28566", MCRoomEnd::MCHow::GoesOn, false);
    }
}

/// <summary>
/// Port fix (Redux HD): the same with the room hosted again, as a host with a 0.9.2 guest does. Red before: the player
/// left the session for the host's new room.
/// </summary>
TEST_CASE_ISOLATED("game: a co-op guest's DONE stands though its host hosts the room again while it waits for the save")
{
    if (MCTestGame::Available())
    {
        CheckDoneStands("28568", MCRoomEnd::MCHow::Rematch, false);
    }
}

/// <summary>Port fix (Redux HD): the same, NEXT MISSION heard and not acted on yet as DONE is pressed.</summary>
TEST_CASE_ISOLATED("game: a co-op guest's DONE takes back its host's NEXT MISSION just heard")
{
    if (MCTestGame::Available())
    {
        CheckDoneStands("28570", MCRoomEnd::MCHow::GoesOn, true);
    }
}

/// <summary>Port fix (Redux HD): the same, the room hosted again.</summary>
TEST_CASE_ISOLATED("game: a co-op guest's DONE takes back its host's room hosted again just heard")
{
    if (MCTestGame::Available())
    {
        CheckDoneStands("28572", MCRoomEnd::MCHow::Rematch, true);
    }
}

/// <summary>
/// Port-only (the same): its host's game gone from those results, NEXT MISSION goes with it, not pressed. Red before: it
/// stayed, and went as it was pressed.
/// </summary>
TEST_CASE_ISOLATED("game: a co-op guest's NEXT MISSION goes from its results with its host")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    const MCTestGame::SaveGameCleanup saves;
    Host bob;
    const std::shared_ptr<MCResultsScreen> results = WaitForBobsNextMission(bob, "29442");
    bob.Close();
    REQUIRE(SettleUntil([] { return !InSession(); }));
    Settle();
    CHECK(Mission()->State == MCMissionState::Results);
    CHECK(!MCRoomEnd::WaitsForHost());
    CHECK(!results->RematchShown());
    IsMPlayerGame = false;
}

namespace
{
    /// <summary>
    /// Port fix (Redux HD): this game in BOB's co-op mission on <paramref name="port"/>, its launcher's
    /// (<paramref name="launchers"/>) or joined from the menus, his game gone from its results and his session this
    /// game's: DONE alone is left, the campaign being his to go on with.
    /// </summary>
    void CheckDoneAlone(std::string_view port, bool launchers)
    {
        const MCTestGame::SaveGameCleanup saves;
        auto bob = std::make_unique<Host>();
        const std::shared_ptr<MCResultsScreen> results = WaitForBobsNextMission(*bob, port, GameSessionFlags);
        MCMultiPlayer& game = *MultiPlayer();
        const uint32_t ann = game.SessionManager->MyPlayerID;
        bob->SendNumbers(ann, {bob->Id(), ann});
        REQUIRE(SettleUntil([&] { return game.SessionManager->HasPlayerNumber; }));
        LaunchedFromLobby = launchers;
        bob.reset();
        REQUIRE(SettleUntil([&] { return game.SessionManager->IsHost; }));
        Settle();
        CHECK(Mission()->State == MCMissionState::Results);
        CHECK(!MCRoomEnd::WaitsForHost());
        CHECK(!MCRoomEnd::OffersRematch());
        CHECK(!results->RematchShown());
        CHECK(MCRoomEnd::Done());
        LaunchedFromLobby = false;
        IsMPlayerGame = false;
    }
}

/// <summary>
/// Port fix (Redux HD): <see cref="CheckDoneAlone"/>. Red before: NEXT MISSION stayed, waiting for this player's own name.
/// </summary>
TEST_CASE_ISOLATED("game: a co-op guest whose host's session comes to it at the results has DONE alone")
{
    if (MCTestGame::Available())
    {
        CheckDoneAlone("28562", false);
    }
}

/// <summary>
/// Port fix (Redux HD): BOB's session come to DAN's game instead, in it before this one: DONE alone here too, as DAN has.
/// Seen failing with the first host's leave not asked: NEXT MISSION waited for DAN, who hasn't the campaign.
/// </summary>
TEST_CASE_ISOLATED("game: a co-op guest whose host's session comes to another guest at the results has DONE alone")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    const MCTestGame::SaveGameCleanup saves;
    auto bob = std::make_unique<Host>();
    Guest dan("DAN", MCMatchRule::Supported);
    const std::shared_ptr<MCResultsScreen> results = WaitForBobsNextMission(*bob, "28576", GameSessionFlags, dan);
    MCMultiPlayer& game = *MultiPlayer();
    bob->SendNumbers(game.SessionManager->MyPlayerID, {bob->Id(), dan.Id(), game.SessionManager->MyPlayerID});
    REQUIRE(SettleUntil([&] { return game.SessionManager->HasPlayerNumber; }));
    bob.reset();
    REQUIRE(SettleUntil([&] { return game.SessionManager->ServerID == dan.Id(); }));
    Settle();
    CHECK(InSession());
    CHECK(!game.IsHost);
    CHECK_EQ(game.HostID, dan.Id());
    CHECK(!MCRoomEnd::WaitsForHost());
    CHECK(!results->RematchShown());
    CHECK(MCRoomEnd::Done());
    IsMPlayerGame = false;
}

/// <summary>
/// Port-only (Redux HD): a co-op mission's DONE never waits for a next host: with BOB gone there is nothing to go on with,
/// though DAN's game, the next in line, is slow to have the session.
/// </summary>
TEST_CASE_ISOLATED("game: a co-op guest's DONE goes at once though its host's session is on its way to another guest")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    const MCTestGame::SaveGameCleanup saves;
    auto bob = std::make_unique<Host>();
    Guest dan("DAN", MCMatchRule::Supported);
    REQUIRE(WaitForBobsNextMission(*bob, "28720", GameSessionFlags, dan) != nullptr);
    MCSessionManager& manager = *MultiPlayer()->SessionManager;
    bob->SendNumbers(manager.MyPlayerID, {bob->Id(), dan.Id(), manager.MyPlayerID});
    REQUIRE(SettleUntil([&] { return manager.HasPlayerNumber; }));
    dan.Hold(true);
    bob.reset();
    REQUIRE(SettleUntil([&] { return manager.DirectPlay->RollingOver(); }));
    CHECK(MCRoomEnd::Done());
    IsMPlayerGame = false;
}

/// <summary>
/// Port fix (Redux HD): the same in a launcher's game, whose campaign's host goes on in its session. Red before, as
/// above; and with this game the room's host, NEXT MISSION was offered for a campaign it hasn't got to host.
/// </summary>
TEST_CASE_ISOLATED("game: a launcher's co-op guest whose host's session comes to it at the results has DONE alone")
{
    if (MCTestGame::Available())
    {
        CheckDoneAlone("28564", true);
    }
}

namespace
{
    /// <summary>
    /// This game hosting a co-op mission from the menus on <paramref name="port"/>, played to its results: ANN's game in
    /// it with <paramref name="ann"/>'s features and BOB's, this build's.
    /// </summary>
    struct MCCoopResultsHosted
    {
        Guest Ann{"ANN", MCMatchRule::Supported};
        Guest Bob{"BOB", MCMatchRule::Supported};
        std::shared_ptr<MCFidpSession> Session;
        std::shared_ptr<MCResultsScreen> Results;

        /// <summary><paramref name="fromMco"/>: a match of MCO's this game has taken over.</summary>
        MCCoopResultsHosted(std::string_view port, uint32_t ann, bool fromMco = false)
        {
            REQUIRE(MCTestGame::StartLogistics());
            REQUIRE(MCTestGame::StartCampaignMission());
            const std::string address = std::format("127.0.0.1:{}", port);
            MCSessionManager& manager = HostMatchRoom(address);
            Session = manager.CurrentSession();
            Ann.SayItHas(ann);
            Bob.SayItHas(MCMatchFeature::Supported);
            REQUIRE(Ann.Join(*manager.DirectPlay, address));
            REQUIRE(Bob.Join(*manager.DirectPlay, address));
            const std::shared_ptr<MCMultiPlayer> host = MultiPlayer();
            REQUIRE(SettleUntil(
                [&] { return host->PlayerFeatures.contains(Ann.Id()) && host->PlayerFeatures.contains(Bob.Id()); }));
            REQUIRE(manager.LockSession());
            manager.McoMatch = fromMco;
            host->Played.Features = MCCoopNeeds;
            MCRoomEnd::MatchStarts();
            host->InMission = true;
            IsMPlayerGame = true;
            Results = PlayToResults();
            REQUIRE(Results != nullptr);
            REQUIRE_EQ(Results->RematchShown(), !fromMco);
        }

        MCCoopResultsHosted(const MCCoopResultsHosted&) = delete;
        MCCoopResultsHosted& operator=(const MCCoopResultsHosted&) = delete;

        ~MCCoopResultsHosted() { IsMPlayerGame = false; }
    };

    /// <summary>A co-op host's room open again in <paramref name="session"/>, taking joins.</summary>
    void CheckRoomKept(const std::shared_ptr<MCFidpSession>& session)
    {
        REQUIRE(SettleUntil([] { return GlobalLog() != nullptr && OnScreen(MCMenuScreens::Room()); }));
        const MCSessionManager& manager = *MultiPlayer()->SessionManager;
        CHECK(manager.CurrentSession() == session);
        CHECK(!manager.SessionLocked());
        CHECK(manager.HandsOn);
        CHECK(!MultiPlayer()->InMission);
    }
}

/// <summary>
/// Port-only (Redux HD; SPEC-coop.md, "After the mission"): a co-op host's NEXT MISSION from the menus with its guests
/// from the menus too: the room goes on in its session, each told so (GoesOn), the host's results waiting for every
/// guest's room. Red before: the room was hosted again, everyone leaving it to join again. ANN's room open first is no
/// choice of hers on the host's results, as a match's REMATCH would be.
/// </summary>
TEST_CASE_ISOLATED("game: a co-op host's NEXT MISSION from the menus keeps the room's session and everyone in it")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    const MCTestGame::SaveGameCleanup saves;
    MCCoopResultsHosted game("29491", MCMatchFeature::Supported);
    MCSessionManager& manager = *MultiPlayer()->SessionManager;
    game.Results->Rematch();
    REQUIRE(SettleUntil([&] { return !game.Ann.RoomEnds().empty() && !game.Bob.RoomEnds().empty(); }));
    CHECK_EQ(game.Ann.RoomEnds().front(), std::to_underlying(MCRoomEnd::MCHow::GoesOn));
    CHECK_EQ(game.Bob.RoomEnds().front(), std::to_underlying(MCRoomEnd::MCHow::GoesOn));

    game.Ann.SendSeatsInPlace(manager.MyPlayerID);
    Settle();
    CHECK(Mission()->State == MCMissionState::Results);
    CHECK(game.Results->ChoicesText().empty());

    game.Bob.SendSeatsInPlace(manager.MyPlayerID);
    CheckRoomKept(game.Session);
    CHECK(manager.GetPlayer(game.Ann.Id()) != nullptr);
    CHECK(manager.GetPlayer(game.Bob.Id()) != nullptr);
    CHECK(!game.Ann.Lost());
    CHECK(!game.Bob.Lost());
}

/// <summary>
/// Port-only (Redux HD): a co-op host's room open again after the mission without BOB's, his game past the wait and still
/// on its results: the host's RESTART into an update waits for his room, as it waits for a joiner's game to open it. His
/// results would miss the word and he'd take the host's leaving for a lost connection. ANN's is open, and is no wait. Red
/// before: his pings from the room before the mission counted. This game's internet game is a join of Bob's on the
/// stand-in service, as RESTART comes back to internet rooms.
/// </summary>
TEST_CASE_ISOLATED("game: a co-op host's restart waits for a guest whose room hasn't opened again after the mission")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    MCServiceScript::ListScript list;
    MCFakeGames::MCFakeGamesService service;
    const MCInternetSpots::MCServicesScope scope(list, service);
    MCInternetSpots::LinksOnLoopback();
    const MCTestUpdater::MCFakeUpdater updater;
    const MCTestGame::SaveGameCleanup saves;
    MCCoopResultsHosted game("29881", MCMatchFeature::Supported);
    MCSessionManager& manager = *MultiPlayer()->SessionManager;
    REQUIRE(SettleUntil(
        [&] { return manager.GetPlayer(game.Ann.Id())->HeardPing && manager.GetPlayer(game.Bob.Id())->HeardPing; }));
    ManualClock clock;
    game.Results->Rematch();
    REQUIRE(SettleUntil([&] { return !game.Ann.RoomEnds().empty() && !game.Bob.RoomEnds().empty(); }));
    game.Ann.SendSeatsInPlace(manager.MyPlayerID);
    Settle();
    clock.Advance(MCRoomEnd::ReturnWait);
    CheckRoomKept(game.Session);

    HostOnService(manager);
    UpdateReady();
    Settle();
    CHECK(!MCLobbyUpdate::CanRestart());
    CHECK(!MCLobbyUpdate::ReadyText().empty());

    game.Bob.SendSeatsInPlace(manager.MyPlayerID);
    CHECK(SettleUntil(MCLobbyUpdate::CanRestart));
}

/// <summary>
/// Port-only (Redux HD): a co-op campaign's last mission won: its end movies, then the main menu, the room behind this
/// game as after any way out of one. Red before: the match stayed for the next room (LeftBehind).
/// </summary>
TEST_CASE_ISOLATED("game: a co-op campaign's end leaves nothing of its room for the next")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    const MCTestGame::SaveGameCleanup saves;
    REQUIRE(MCTestGame::StartLogistics());
    REQUIRE(MCTestGame::StartCampaignMission());
    HostMatchRoom("127.0.0.1:29498");
    MultiPlayer()->Played.Features = MCCoopNeeds;
    MCRoomEnd::MatchStarts();
    MultiPlayer()->InMission = true;
    IsMPlayerGame = true;
    Mission()->GameOver = true;
    const std::shared_ptr<MCResultsScreen> results = PlayToResults();
    REQUIRE(results != nullptr);
    CHECK(MCRoomEnd::LeftBehind());
    results->MoveOn();
    REQUIRE(SettleUntil([] { return GlobalLog() != nullptr && OnScreen(MCMenuScreens::Main()); }));
    IsMPlayerGame = false;
    CHECK(MultiPlayer() == nullptr);
    CHECK(!MCRoomEnd::LeftBehind());
}

/// <summary>
/// Port-only (the same): with a guest of 0.9.2 or earlier (no FromMenus), whose game doesn't go on in the session, the
/// room is hosted again for everyone, as before: both guests told to join it again.
/// </summary>
TEST_CASE_ISOLATED("game: a co-op host's NEXT MISSION hosts the room again for a guest whose build can't stay in it")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    const MCTestGame::SaveGameCleanup saves;
    MCCoopResultsHosted game("29492", MCMatchFeature::Supported & ~MCMatchFeature::FromMenus);
    game.Results->Rematch();
    REQUIRE(SettleUntil([&] { return !game.Ann.RoomEnds().empty() && !game.Bob.RoomEnds().empty(); }));
    CHECK_EQ(game.Ann.RoomEnds().front(), std::to_underlying(MCRoomEnd::MCHow::Rematch));
    CHECK_EQ(game.Bob.RoomEnds().front(), std::to_underlying(MCRoomEnd::MCHow::Rematch));
    game.Ann.Leave();
    game.Bob.Leave();
    REQUIRE(SettleUntil([] { return GlobalLog() != nullptr && OnScreen(MCMenuScreens::Room()); }));
    CHECK(MultiPlayer()->SessionManager->CurrentSession() != nullptr);
    CHECK(MultiPlayer()->SessionManager->CurrentSession() != game.Session);
}

/// <summary>
/// Port fix (Redux HD): the same in an internet room, whose game comes back to its place on the service over the games:
/// its host is on the team it started on. Red before: back at the games it had forgotten who the match's players were, and
/// was on no team in its own room; the co-op room puts only the others on theirs.
/// </summary>
TEST_CASE_ISOLATED("game: a co-op host's internet room, hosted again for a guest whose build can't stay in it, has its "
                   "host on the team")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    const std::string address = "127.0.0.1:29985";
    MCServiceScript::ListScript list;
    MCFakeGames::MCFakeGamesService service;
    const MCInternetSpots::MCServicesScope scope(list, service);
    MCInternetSpots::LinksOnLoopback();
    const MCTestGame::SaveGameCleanup saves;
    REQUIRE(MCTestGame::StartLogistics());
    REQUIRE(MCTestGame::StartCampaignMission());
    MCSessionManager& manager = HostMatchRoom(address);
    const std::shared_ptr<MCFidpSession> session = manager.CurrentSession();
    Guest ann("ANN", MCMatchRule::Supported);
    ann.SayItHas(MCMatchFeature::Supported & ~MCMatchFeature::FromMenus);
    REQUIRE(ann.Join(*manager.DirectPlay, address));
    REQUIRE(SettleUntil([&] { return MultiPlayer()->PlayerFeatures.contains(ann.Id()); }));
    REQUIRE(manager.BeginInternet(true, {}, false));
    REQUIRE(SettleUntil([&] { return service.Room().has_value(); }));
    REQUIRE(manager.LockSession());
    MultiPlayer()->Played.Features = MCCoopNeeds;
    MCRoomEnd::MatchStarts();
    SeatAtStart({manager.MyPlayerID, ann.Id()}, {});
    MultiPlayer()->InMission = true;
    IsMPlayerGame = true;
    const std::shared_ptr<MCResultsScreen> results = PlayToResults();
    REQUIRE(results != nullptr);
    results->Rematch();
    REQUIRE(SettleUntil([&] { return !ann.RoomEnds().empty(); }));
    CHECK_EQ(ann.RoomEnds().front(), std::to_underlying(MCRoomEnd::MCHow::Rematch));
    ann.Leave();

    REQUIRE(SettleUntil(
        [&session]
        {
            return GlobalLog() != nullptr && OnScreen(MCMenuScreens::Room()) && InSession() &&
                   MultiPlayer()->SessionManager->CurrentSession() != session;
        }));
    IsMPlayerGame = false;
    Settle();
    CHECK_EQ(GlobalLog()->Room.Team1Players[0], MultiPlayer()->SessionManager->MyPlayerID);
}

/// <summary>
/// Port-only (the same): a match of MCO's taken over by a game from the menus has nothing to go on to (MCO's own games
/// quit after theirs), its guests' games able to stay or not: DONE alone, as before the room could stay open.
/// </summary>
TEST_CASE_ISOLATED("game: a co-op mission of MechCommander Online's taken over from the menus offers no NEXT MISSION")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    const MCTestGame::SaveGameCleanup saves;
    MCCoopResultsHosted game("29495", MCMatchFeature::Supported, true);
    CHECK(!MCRoomEnd::OffersRematch());
}

/// <summary>Port-only (the same): every guest gone from the results, NEXT MISSION goes on in the session alone.</summary>
TEST_CASE_ISOLATED("game: a co-op host's NEXT MISSION with its guests gone keeps the room's session")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    const MCTestGame::SaveGameCleanup saves;
    MCCoopResultsHosted game("29493", MCMatchFeature::Supported);
    game.Ann.Leave();
    game.Bob.Leave();
    REQUIRE(SettleUntil([] { return MultiPlayer()->SessionManager->GetPlayers(nullptr).size() == 1; }));
    CHECK(game.Results->RematchShown());
    game.Results->Rematch();
    CheckRoomKept(game.Session);
}

/// <summary>
/// Port-only (SPEC-rematch.md): the host's DONE as its results show, its step to the room's next session under way:
/// its results stay until the step is over and ANN's game is in the next session, then close, handing the room on.
/// </summary>
TEST_CASE_ISOLATED("game: REMATCH for every player: a LAN host's DONE during its step to the next session waits to "
                   "hand the room on")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    constexpr std::string_view Port = "28930";
    const std::string address = std::format("127.0.0.1:{}", Port);
    const MCTestGame::SaveGameCleanup saves;
    REQUIRE(MCTestGame::StartLogistics());
    REQUIRE(MCTestGame::StartCampaignMission());
    ManualClock clock;
    MCSessionManager& manager = HostMatchRoom(address);
    Guest ann("ANN", MCMatchRule::Supported);
    ann.SayItHas(MCMatchFeature::Supported);
    REQUIRE(ann.Join(*manager.DirectPlay, address));
    REQUIRE(SettleUntil([&] { return MultiPlayer()->PlayerFeatures.contains(ann.Id()); }));
    MCRoomEnd::MatchStarts();
    MultiPlayer()->InMission = true;
    IsMPlayerGame = true;

    // DONE as ANN is told: the results stay, REMATCH gone, through the step and the next session's first moments.
    const std::shared_ptr<MCResultsScreen> results = PlayToResults();
    REQUIRE(results != nullptr);
    REQUIRE(SettleUntil([&] { return !ann.RoomEnds().empty(); }));
    results->MoveOn();
    Settle();
    CHECK(Mission()->State == MCMissionState::Results);
    CHECK(!results->RematchShown());
    ann.Leave();
    REQUIRE(SettleUntil([] { return MCRoomEnd::InNextSession(); }));
    Settle();
    CHECK(Mission()->State == MCMissionState::Results);

    // ANN's game in: the results close onto the games, the room handed on.
    Guest annNext("ANN", MCMatchRule::Supported);
    annNext.SayItHas(MCMatchFeature::Supported);
    REQUIRE(annNext.Join(*manager.DirectPlay, address));
    REQUIRE(SettleUntil([] { return Mission()->State != MCMissionState::Results; }));
    IsMPlayerGame = false;
}

namespace
{
    /// <summary>
    /// BACK clicked (or Escape pressed) on <paramref name="where"/>'s games after a match: MULTIPLAYER, the main menu
    /// under it, and nothing asked.
    /// </summary>
    void GoBackFromGames(MCGamesWhere where, MCLeaveBy by)
    {
        Settle();
        const bool lan = where == MCGamesWhere::Lan;
        CHECK_EQ(MCScreenFlow::StackText(),
                 std::string(lan ? "main > multiplayer > lan" : "main > multiplayer > internet"));
        CHECK(!MCMainMenuScreens::Shown(MCMainPanel::Main));

        if (by == MCLeaveBy::Click)
        {
            const MCGuiHandle<MCGamesScreen> games = MCTestGuest::Games(where);
            REQUIRE(games);
            Rml::Element* back = MCTestGuest::ElementOf(*games, "back");
            REQUIRE(back != nullptr);
            MCTestGuest::RealClickOn(*back);
        }
        else
        {
            RealKey(SDL_SCANCODE_ESCAPE);
        }

        CHECK(SettleUntil([] { return MCTestGuest::OnAccess(); }));
        CHECK_EQ(MCScreenFlow::StackText(), std::string("main > multiplayer"));
        CHECK(DialogText().empty());
    }

    /// <summary>DONE on a match's results, <paramref name="where"/>'s games shown, then the way back from them.</summary>
    void DoneThenBack(MCGamesWhere where, MCLeaveBy by)
    {
        const std::shared_ptr<MCResultsScreen> results = PlayToResults();
        REQUIRE(results != nullptr);
        results->MoveOn();
        REQUIRE(SettleUntil([&] { return MCTestGuest::OnGames(where); }));
        IsMPlayerGame = false;
        GoBackFromGames(where, by);
    }
}

/// <summary>
/// The LAN games a host's DONE goes to after its match, its guests gone (a co-op battle's the same): BACK goes to
/// MULTIPLAYER. It asked "Quit the game?", the main menu left shown under the games.
/// </summary>
TEST_CASE_ISOLATED("game: BACK on the LAN games after a host's match goes to MULTIPLAYER")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    const MCTestGame::SaveGameCleanup saves;
    REQUIRE(MCTestGame::StartLogistics());
    REQUIRE(MCTestGame::StartCampaignMission());
    HostMatchRoom("127.0.0.1:28942");
    MCRoomEnd::MatchStarts();
    MultiPlayer()->InMission = true;
    IsMPlayerGame = true;
    DoneThenBack(MCGamesWhere::Lan, MCLeaveBy::Click);
}

/// <summary>The same for a guest, its host's game still there at its DONE: Escape on the LAN games.</summary>
TEST_CASE_ISOLATED("game: Escape on the LAN games after a guest's match goes to MULTIPLAYER")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    constexpr std::string_view Port = "28936";
    const MCTestGame::SaveGameCleanup saves;
    REQUIRE(MCTestGame::StartLogistics());
    REQUIRE(MCTestGame::StartCampaignMission());
    Host bob;
    REQUIRE(bob.Open(Port, "BOB", "BOB'S GAME"));
    JoinBobsMatch(bob, Port);
    DoneThenBack(MCGamesWhere::Lan, MCLeaveBy::Escape);
    bob.Close();
}

/// <summary>
/// The same for a guest whose host's game goes in the middle of the battle: the LAN games say why, then BACK.
/// </summary>
TEST_CASE_ISOLATED("game: BACK on the LAN games after a match lost with its host goes to MULTIPLAYER")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    constexpr std::string_view Port = "28938";
    const MCTestGame::SaveGameCleanup saves;
    REQUIRE(MCTestGame::StartLogistics());
    REQUIRE(MCTestGame::StartCampaignMission());
    Host bob;
    REQUIRE(bob.Open(Port, "BOB", "BOB'S GAME"));
    JoinBobsMatch(bob, Port);
    bob.Close();
    REQUIRE(SettleUntil([] { return GlobalLog() != nullptr && OnLan(); }));
    IsMPlayerGame = false;
    Settle();
    CHECK_EQ(DialogText(), std::string("Lost the connection to BOB's game."));
    PressDialogOk();
    GoBackFromGames(MCGamesWhere::Lan, MCLeaveBy::Click);
}

/// <summary>The same on INTERNET, after an internet game's match.</summary>
TEST_CASE_ISOLATED("game: BACK on INTERNET after a match goes to MULTIPLAYER")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    constexpr std::string_view Port = "28940";
    MCServiceScript::ListScript list;
    MCFakeGames::MCFakeGamesService service;
    const MCInternetSpots::MCServicesScope scope(list, service);
    MCInternetSpots::LinksOnLoopback();
    const MCTestGame::SaveGameCleanup saves;
    REQUIRE(MCTestGame::StartLogistics());
    REQUIRE(MCTestGame::StartCampaignMission());
    Host bob;
    REQUIRE(bob.Open(Port, "BOB", "BOB'S GAME"));
    MCSessionManager& manager = JoinBobsMatch(bob, Port);

    // The match's internet game: Bob's, joined, its link open; the match started in it.
    MCInternetSpots::MCBobsGame bobsGame;
    JoinBobsInternetGame(manager, bobsGame);
    MCRoomEnd::MatchStarts();
    DoneThenBack(MCGamesWhere::Internet, MCLeaveBy::Click);
    bob.Close();
}

/// <summary>
/// Port-only (Redux HD): this game hosts an internet room, its line and its socket to the service both down long enough
/// for another player's game to take the room over. Back, the service says its place is gone: it leaves the room, over for
/// ANN too, who is still in it (she doesn't take it over in her turn), and is at the games, saying so. Red before: it
/// stayed in the room, a second one nobody could find. A match already on plays on.
/// </summary>
TEST_CASE_ISOLATED("game: an internet host whose room another player's game took over leaves it, back at the games")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    for (const bool started : {true, false})
    {
        const std::string address = std::format("127.0.0.1:{}", started ? 29775 : 29776);
        MCServiceScript::ListScript list;
        MCFakeGames::MCFakeGamesService service;
        const MCInternetSpots::MCServicesScope scope(list, service);
        MCInternetSpots::LinksOnLoopback();
        REQUIRE(MCTestGame::StartLogistics());
        MCSessionManager& manager = HostMatchRoom(address);
        const std::unique_ptr<Guest> ann = JoinAs("ANN", address);
        REQUIRE(manager.BeginInternet(true, {}, false));
        REQUIRE(SettleUntil([&] { return service.Room().has_value(); }));

        if (started)
        {
            REQUIRE(manager.LockSession());
        }

        service.GiveHostsGameAway();

        if (started)
        {
            REQUIRE(SettleUntil([&] { return manager.Internet->Refusal() == MCServiceRefusal::PlaceGone; }));
            Settle();
            CHECK(InSession());
            CHECK(!ann->Lost());
            // (Before the stand-in service goes: its game's sockets are to it.)
            manager.LeaveSession();
            continue;
        }

        REQUIRE(SettleUntil([] { return MCTestGuest::OnInternet(); }));
        Settle();
        CHECK(!InSession());
        CHECK_EQ(DialogText(), std::string("The connection was lost for too long, so your room closed."));
        CHECK(SettleUntil([&] { return ann->Lost(); }));
        CHECK(!ann->Hosts());
    }
}

namespace
{
    /// <summary>
    /// Port-only (Redux HD): a guest's internet game, on another machine (its own network, here in the process), in the
    /// one this game hosts: its place on the stand-in service, and its link to this game open.
    /// </summary>
    struct MCGuestsGame
    {
        MCGuestsGame()
        {
            // (A host's links are answered while something listens on the game's network, as its DirectPlay does.)
            REQUIRE(MCGameContext::Current().Net().ListenTcp(MCInternetSpots::GamePort) != MCSocket::InvalidHandle);
            REQUIRE(Game != nullptr);
            REQUIRE(SettleUntil([&] { return Game->Update() == MCInternetGame::Stage::Ready; }));
        }

        MCNetSwitch Net{std::make_unique<MCLoopbackTransport>()};
        std::unique_ptr<MCInternetGame> Game = MCInternetGame::Join(Net, MCFakeGames::GameCode, false);
    };
}

/// <summary>
/// Port-only (Redux HD): the games service is out of reach for longer than it keeps a dropped player's place, with ANN,
/// who joined through it, still linked to this game's waiting room. The room stays as it is, ready to START; the service
/// in reach again, the room is back in its place there, and ANN in hers, or it closes as the service says its place has
/// gone. Red before: it closed while the service was still out, and ANN's game gave her place up.
/// </summary>
TEST_CASE_ISOLATED("game: an internet host's room stays up while the games service is out of reach, however long")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    constexpr auto PlaceKept = std::chrono::milliseconds(100);
    constexpr auto Outage = PlaceKept * 5;

    for (const bool placeGone : {false, true})
    {
        const std::string address = std::format("127.0.0.1:{}", placeGone ? 29789 : 29895);
        MCServiceScript::ListScript list;
        MCFakeGames::MCFakeGamesService service;
        const MCInternetSpots::MCServicesScope scope(list, service);
        MCInternetSpots::LinksOnLoopback();
        MCInternetSetup setup = MCInternetGame::SetupNow();
        setup.Comeback = {.PlaceKept = PlaceKept, .Tries = {.First = PlaceKept / 10, .Most = PlaceKept / 10}};
        MCInternetGame::Setup(std::move(setup));
        REQUIRE(MCTestGame::StartLogistics());
        MCSessionManager& manager = HostMatchRoom(address);
        const std::unique_ptr<Guest> ann = JoinAs("ANN", address);
        REQUIRE(manager.BeginInternet(true, {}, false));
        REQUIRE(SettleUntil([&] { return service.Room().has_value(); }));
        MCGuestsGame annsGame;
        const size_t everyoneIn = service.OpenLines();
        CHECK_EQ(everyoneIn, size_t{2});

        service.OutOfReach = true;
        const auto since = std::chrono::steady_clock::now();
        REQUIRE(SettleUntil(
            [&]
            {
                static_cast<void>(annsGame.Game->Update());
                return std::chrono::steady_clock::now() - since > Outage;
            }));
        REQUIRE(InSession());
        CHECK(!ann->Lost());
        CHECK(annsGame.Game->Update() == MCInternetGame::Stage::Ready);
        CHECK_EQ(service.OpenLines(), size_t{0});
        CHECK_EQ(DialogText(), std::string());

        if (placeGone)
        {
            service.GiveHostsGameAway();
        }

        service.OutOfReach = false;
        REQUIRE(SettleUntil([&] { return placeGone ? !InSession() : service.HostIn(); }));
        Settle();
        CHECK_EQ(InSession(), !placeGone);
        CHECK_EQ(DialogText(),
                 std::string(placeGone ? "The connection was lost for too long, so your room closed." : ""));

        if (!placeGone)
        {
            CHECK(!ann->Lost());
            REQUIRE(SettleUntil(
                [&]
                {
                    return annsGame.Game->Update() == MCInternetGame::Stage::Ready && service.OpenLines() == everyoneIn;
                }));
            // (Before the stand-in service goes: its game's sockets are to it.)
            manager.LeaveSession();
        }
    }
}

/// <summary>
/// Port-only (Redux HD): the room this game hosts under its results for the rematch, taken over by another player's game
/// while this one was off the service: it leaves it, its results staying up and saying why there's no REMATCH. Red before:
/// it kept the room under them, a second one nobody could find, and REMATCH opened it.
/// </summary>
TEST_CASE_ISOLATED(
    "game: REMATCH for every player: an internet host on its results whose next room another player's game "
    "took over leaves it, its results saying so")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    MCServiceScript::ListScript list;
    MCFakeGames::MCFakeGamesService service;
    const MCInternetSpots::MCServicesScope scope(list, service);
    MCInternetSpots::LinksOnLoopback();
    const MCTestGame::SaveGameCleanup saves;
    HostNextSession("127.0.0.1:29779", {"ANN"});
    MCSessionManager& manager = *MultiPlayer()->SessionManager;
    REQUIRE(manager.BeginInternet(true, {}, false));
    REQUIRE(SettleUntil([&] { return service.Room().has_value(); }));
    CHECK(Mission()->State == MCMissionState::Results);
    service.GiveHostsGameAway();

    REQUIRE(SettleUntil([] { return !InSession(); }));
    Settle();
    CHECK(Mission()->State == MCMissionState::Results);
    CHECK(!MCRoomEnd::InNextSession());
    CHECK(!MCRoomEnd::OffersRematchAll());
    CHECK_EQ(MCRoomEnd::ResultsLine(), std::string("The connection was lost for too long, so your room closed."));
    IsMPlayerGame = false;
}
