#include "stdafx.h"
#include "MCTest.h"
#include "MCFakeUpdaterBackend.h"
#include "MCInternetSpots.h"
#include "MCMenusPictures.h"
#include "MCTestGuest.h"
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
#include "MCPort.h"
#include "main/MCGameContext.h"
#include "main/MCGamePaths.h"
#include "main/MCGameSession.h"
#include "main/MCLogistics.h"
#include "mission/MCMission.h"
#include "mission/MCResultsMenu.h"
#include "mission/MCScenario.h"
#include "network/MCInternetGame.h"
#include "network/MCGameDataHash.h"
#include "network/MCLobbyUpdate.h"
#include "network/MCMultiPlayer.h"
#include "network/MCRematch.h"
#include "network/MCRemove.h"
#include "network/MCRoomEnd.h"
#include "platform/MCDirectPlay.h"
#include "sprite/MCWeather.h"
#include "ui/MCMenusStyle.h"
#include "ui/MCRmlDialog.h"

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
using MCTestGuest::Settle;
using MCTestGuest::SettleUntil;
using MCTestGuest::Step;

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
    // 0xed5373c54e9af8e5; with 0xffff, before FromMenus, 0x15c256ce7a219d90 and 0xadf0402097fa8477: the same messages
    // but for those bits.
    const std::array firstIds = {MCTestGuest::MCNamedId{firstHost, "HOST"}, MCTestGuest::MCNamedId{ann.Id(), "ANN"}};
    const std::array againIds = {MCTestGuest::MCNamedId{manager.MyPlayerID, "HOST"},
                                 MCTestGuest::MCNamedId{annAgain.Id(), "ANN"}};
    constexpr std::array<uint16_t, 24> FirstTypes = {2,  3, 3,  3,  50, 16, 42, 49, 44, 44, 7,  7,
                                                     41, 7, 41, 43, 43, 37, 39, 43, 43, 43, 43, 55};
    constexpr uint64_t FirstDigest = 0x31344d283b3f3f39ull;
    constexpr std::array<uint16_t, 17> AgainTypes = {2, 3, 3, 3, 50, 16, 50, 7, 41, 41, 44, 44, 49, 37, 39, 43, 43};
    constexpr uint64_t AgainDigest = 0xba167b624fbc6c9dull;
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
    constexpr std::string_view HostKey = "b2b2b2b2b2b2b2b2b2b2b2b2b2b2b2b2b2b2b2b2b2b2b2b2b2b2b2b2b2b2b2b2";
    REQUIRE(MCTestGame::StartLogistics());
    MCTestGuest::OpenLan();
    auto bob = std::make_unique<Host>();
    REQUIRE(bob->Open(Port, "BOB", "BOB'S GAME"));
    JoinFromLan(Port, "ANN");

    // BOB's room plays a co-op campaign, this game seated in it.
    const MCCoopSeatTable table{
        .CampaignId = MCRandomId(),
        .Nonce = MCRandomId(),
        .HostKey = std::string(HostKey),
        .Rows = {{.Name = "BOB", .Player = 1, .Present = true},
                 {.Name = "ANN", .Player = MultiPlayer()->SessionManager->MyPlayerID, .Present = true}}};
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

        return Mission()->State == MCMissionState::Results
                   ? MCRemadeTest::OnTop<MCResultsScreen>(MCRemadeTest::MCLayer::Mission)
                   : nullptr;
    }

    /// <summary>Port-only (SPEC-rematch.md): this game hosting the match's room on <paramref name="address"/>.</summary>
    MCSessionManager& HostMatchRoom(const std::string& address)
    {
        auto host = std::make_shared<MCMultiPlayer>();
        MCGameContext::Current().SetMultiPlayer(host);
        REQUIRE_EQ(host->Start(), 0);
        MCSessionManager& manager = *host->SessionManager;
        manager.ConnectTcp(address);
        REQUIRE_EQ(host->CreateSession("COMMANDER'S GAME", "COMMANDER", 4), 0);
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

    /// <summary>An update found, downloaded and ready to install (its backend the test's stand-in).</summary>
    void UpdateReady()
    {
        MCUpdater::Found("0.6.1 (830)", "Rooms come back after an update.");
        MCUpdater::Answer(MCUpdater::MCAnswer::Install);
        MCUpdater::Ready();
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
    /// build taking REMATCH for every player, the match started (the campaign mission standing in for it).
    /// </summary>
    MCSessionManager& JoinBobsMatch(Host& bob, std::string_view port)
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
    picks.Team1.front() = "BOB";
    picks.Team2.front() = "ANN";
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
    REQUIRE(MCLobbyUpdate::CanRestart());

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
                Rml::Element* row = MCRemadeTest::Find(MCResultsMenu::Screen()->get(), "choices");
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

                if (MCTest::Option("shots").has_value())
                {
                    SaveWindowShot(std::format("results of six {} {} {}x{}{}", look, name, windowWidth, windowHeight,
                                               chosen ? " chosen" : ""));
                }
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
    /// <paramref name="names"/> (the campaign mission standing in for it), played to its results: they've left the
    /// battle's session on its word, and the room's next session is hosted under them.
    /// </summary>
    void HostNextSession(const std::string& address, std::initializer_list<std::string_view> names)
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
    /// session, this game in it on its results, which BOB leaves to it at once (his DONE), what he sent it as it joined
    /// coming with his leave.
    /// </summary>
    MCSessionManager& TakeBobsNextSession(std::string_view port, const std::function<void(Host& bob)>& played)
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
        const uint32_t ann = manager.MyPlayerID;
        bobNext->SendNumbers(ann, {bobNext->Id(), ann});
        REQUIRE(SettleUntil([&] { return manager.ServerID == bobNext->Id() && manager.HasPlayerNumber; }));
        bobNext->SendSetup(ann);
        bobNext->HandOn();
        REQUIRE(SettleUntil([&] { return manager.IsHost && manager.ServerID == ann; }));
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
    MCSessionManager& manager = TakeBobsNextSession(Port,
                                                    [&](Host& /*bob*/)
                                                    {
                                                        MCRoomPicks picks{.Mission = std::string(MatchMission)};
                                                        picks.Team1.front() = "BOB";
                                                        picks.Team2.front() = "ANN";
                                                        MCRoomEnd::SetMatchPicks(picks);
                                                    });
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

/// <summary>
/// Port-only (SPEC-rematch.md): a match whose host leaves in battle goes on with his match options (his RAIN, his SENSORS
/// off) under the player it's left to, whose REMATCH then opens the room with them, as a room left at the results does.
/// Red before: ANN's own were in force, so the rematch was hers.
/// </summary>
TEST_CASE_ISOLATED("game: a match left in battle by its host keeps his match options under its new host")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    constexpr std::string_view Port = "29371";
    const MCTestGame::SaveGameCleanup saves;
    REQUIRE(MCTestGame::StartLogistics());
    REQUIRE(MCTestGame::StartCampaignMission());
    auto bob = std::make_unique<Host>();
    REQUIRE(bob->Open(Port, "BOB", "BOB'S GAME", GameSessionFlags));
    MCSessionManager& manager = JoinBobsMatch(*bob, Port);
    MCMultiPlayer& game = *MultiPlayer();
    const uint32_t ann = manager.MyPlayerID;
    bob->SendNumbers(ann, {bob->Id(), ann});
    REQUIRE(SettleUntil([&] { return manager.ServerID == bob->Id() && manager.HasPlayerNumber; }));
    game.HostID = game.ServerID = bob->Id();
    const MCMatchOptions own{.Rules = MCMatchRule::NoMines};
    game.OwnOptions = game.MatchOptions = own;
    game.Played.Weather = MCWeatherKind::Rain;
    game.Played.Rules = MCMatchRule::NoSensors;

    bob.reset();
    REQUIRE(SettleUntil([&] { return game.IsHost != 0; }));
    REQUIRE(game.InMission);

    for (const MCMatchOptions& options : {game.OwnOptions, game.MatchOptions})
    {
        CHECK(options.Weather == MCWeatherKind::Rain);
        CHECK_EQ(options.Rules.value_or(0), uint32_t{MCMatchRule::NoSensors});
    }

    CHECK(game.OptionsBeforeTakeOver == own);
    IsMPlayerGame = false;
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
    /// played to its results: NEXT MISSION pressed there, waiting for BOB.
    /// </summary>
    std::shared_ptr<MCResultsScreen> WaitForBobsNextMission(Host& bob, std::string_view port)
    {
        REQUIRE(MCTestGame::StartLogistics());
        REQUIRE(MCTestGame::StartCampaignMission());
        REQUIRE(bob.Open(port, "BOB", "BOB'S GAME"));
        JoinBobsMatch(bob, port);
        MultiPlayer()->Played.Features = MCCoopNeeds;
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
            MCRoomEnd::MatchStarts();
            host->Played.Features = MCCoopNeeds;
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

    const MCInternetSpots::MCBobsGame bobsGame;
    JoinBobsInternetGame(manager, bobsGame);
    UpdateReady();
    Settle();
    CHECK(!MCLobbyUpdate::CanRestart());
    CHECK(!MCLobbyUpdate::ReadyText().empty());

    game.Bob.SendSeatsInPlace(manager.MyPlayerID);
    CHECK(SettleUntil(MCLobbyUpdate::CanRestart));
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
