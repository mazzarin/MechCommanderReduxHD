#include "stdafx.h"
#include "MCTest.h"
#include "MCInternetSpots.h"
#include "MCTestGuest.h"
#include "RemadeScreens.h"
#include "TestGame.h"
#include "ai/MCTacticalOrder.h"
#include "fakes/MCFakeMcoHelper.h"
#include "fakes/MCFakeSplitNet.h"
#include "fakes/MCServiceScript.h"
#include "gui/MCGuiStartup.h"
#include "lib/MCFitIniFile.h"
#include "linkup/MCFidpGroup.h"
#include "linkup/MCFidpSession.h"
#include "linkup/MCSessionManager.h"
#include "logistics/MCCampaignMenu.h"
#include "logistics/MCChatView.h"
#include "logistics/MCDeploy.h"
#include "logistics/MCMenuScreens.h"
#include "logistics/MCRoomModel.h"
#include "main/MCForceMessages.h"
#include "main/MCGameContext.h"
#include "main/MCGameSession.h"
#include "main/MCLogMech.h"
#include "main/MCLogistics.h"
#include "mission/MCMission.h"
#include "mission/MCScenario.h"
#include "network/MCMultiPlayer.h"
#include "network/MCMultiPlayerMessages.h"
#include "object/MCForces.h"
#include "object/MCMechWarrior.h"
#include "object/MCMover.h"
#include "platform/MCFileSystem.h"
#include "platform/MCSocket.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cstring>
#include <format>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <ranges>
#include <set>
#include <span>
#include <string>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>

// Port-only (Redux HD; the workspace's SPEC-launcher-route.md): a match started from MechCommander Online's launcher over
// our links, by PREFS "FastestRoute" (Preferences' NETWORK ROUTE): a guest's game finds its match on our games service by
// the name MCO's launcher gave its host's session, times its host over both, and where ours is sooner joins it there and
// signs in over MCO's relay, where the launcher waits for it; anything short of that joins over MCO's relay as before. And
// a host with guests on each, from the room to the battle and its end. Against stand-ins for MCO's helper (tests/fakes/MCFakeMcoHelper.h) and our service
// (tests/fakes/MCFakeGamesService.h).

using MCTestGuest::InRoom;
using MCTestGuest::SettleUntil;

namespace
{
    /// <summary>MCO's session as its launcher names it to the host's game, and its key on our games service.</summary>
    constexpr std::string_view LauncherSession = "MCO 0123456789ab";
    constexpr std::string_view SessionKey = "0123456789ab";
    /// <summary>How soon a link with no path goes over the service in the tests (the stand-in has no relays).</summary>
    constexpr auto ServiceCarriesAfter = std::chrono::milliseconds(200);
    /// <summary>How long a host's game waits for a connection to ask to join (MCDirectPlay's), and a little more.</summary>
    constexpr auto PastJoinTimeout = std::chrono::milliseconds(10500);

    /// <summary>MCO's relay's round trip to a host far from it: well past our links' here, however loaded the machine.</summary>
    constexpr auto FarTrip = std::chrono::milliseconds(400);

    /// <summary>How the service's path begins for a guest's game asking to host a game whose host has gone.</summary>
    constexpr std::string_view TakeOverPath = "/takeover";

    /// <summary>The links on the loopback, one with no path (all those of relays alone) carried by the service.</summary>
    void LinksOverService()
    {
        MCInternetSetup setup = MCInternetGame::SetupNow();
        setup.BindAddress = "127.0.0.1";
        setup.Deadlines = {.Service = ServiceCarriesAfter};
        MCInternetGame::Setup(std::move(setup));
    }

    /// <summary>The player's NETWORK ROUTE in PREFS, before the game starts: it joins its launcher's match as it does.</summary>
    void PrefsRoute(bool fastest)
    {
        MCFitIniFile prefs;
        REQUIRE_EQ(prefs.Create(MCFileSystem::ToUtf8(MCTestGame::PrefsPath())), 0);
        prefs.WriteBlock("MechCommander");
        prefs.WriteIdBoolean("FastestRoute", fastest);
    }

    /// <summary>What becomes of the host's answers over a way while its guest's game times it over both.</summary>
    enum class MCTimed : uint8_t
    {
        AllCome,
        FirstLost,
        AllLost,
    };

    /// <summary>What a launcher's match has that decides a guest's way into it.</summary>
    struct MCMatchHas
    {
        /// <summary>The guest's NETWORK ROUTE.</summary>
        bool Fastest = true;
        /// <summary>Its host takes sign-ins (this build's; an earlier one, and upstream's game, doesn't).</summary>
        bool SignIns = true;
        /// <summary>It's on our games service.</summary>
        bool OnService = true;
        /// <summary>Our links reach it.</summary>
        bool Links = true;
        /// <summary>MCO's relay's round trip to its host.</summary>
        std::chrono::milliseconds McoTrip = FarTrip;
        /// <summary>What becomes of its host's answers as they're timed, over our links and over MCO's relay.</summary>
        MCTimed OursTimed = MCTimed::AllCome;
        MCTimed McoTimed = MCTimed::AllCome;
    };

    /// <summary>The players in the game's session.</summary>
    size_t Players()
    {
        return MultiPlayer()->SessionManager->GetPlayers(nullptr).size();
    }

    /// <summary>
    /// The code the game ends with as <paramref name="act"/> is done, as a launcher's game ends once its match is left;
    /// none when it goes on.
    /// </summary>
    std::optional<int32_t> EndOfGame(const std::function<void()>& act)
    {
        try
        {
            act();
        }
        catch (const MCGameQuit& ended)
        {
            return ended.ExitCode;
        }

        return std::nullopt;
    }

    /// <summary>
    /// A match in MCO's launcher: CLANNER's game hosting it on its port, on our games service too, and MCO's helper's
    /// port on ANN's computer, whose game its launcher starts there.
    /// </summary>
    class MCLauncherMatch
    {
    public:
        MCLauncherMatch(uint16_t hostPort, MCMatchHas has)
            : _Helper(uint16_t(hostPort + 1), hostPort, LauncherSession, has.McoTrip, Loses(has.McoTimed))
        {
            Games.CarriesLinks = has.Links;

            if (has.Links)
            {
                LinksOverService();
            }
            else
            {
                MCInternetSpots::LinksOnLoopback();
            }

            if (has.SignIns)
            {
                Host.TakesSignIns();
            }

            // (Its session as a game's host's: one a guest's machine may take over.)
            REQUIRE(Host.Open(std::to_string(hostPort), "CLANNER", std::string(LauncherSession),
                              DPSESSION_KEEPALIVE | DPSESSION_MIGRATEHOST));
            REQUIRE(_Helper.Listening());

            if (has.OnService)
            {
                _Ours = std::make_unique<MCInternetSpots::MCBobsGame>(SessionKey, hostPort);
                _OursToGame = std::make_unique<MCFakeMcoHelper::MCPortCarry>(
                    MCFakeMcoHelper::MCPortCarry::MCPort{
                        .Net = _Ours->Net, .Listener = _Ours->Listener, .Datagrams = _Ours->Datagrams},
                    _GameSockets, MCSocket::Address{MCSocket::LoopbackIp, hostPort},
                    MCFakeMcoHelper::MCPortCarry::MCOptions{.AnswerPort = {},
                                                            .Loses = Loses(has.OursTimed),
                                                            .Passing = {},
                                                            .EachPass = [game = std::ref(*_Ours->Game)]
                                                            { static_cast<void>(game.get().Update()); }});
            }

            PrefsRoute(has.Fastest);
            REQUIRE(MCTestGame::StartLobby(std::format("-join 127.0.0.1:{} -player ANN", hostPort + 1)));
            REQUIRE(SettleUntil([] { return InRoom() && MCTestGuest::InSession(); }));
        }

        MCLauncherMatch(const MCLauncherMatch&) = delete;
        MCLauncherMatch& operator=(const MCLauncherMatch&) = delete;

        const MCFakeMcoHelper::MCHelper& Helper() const { return _Helper; }

        /// <summary>Whether the game asked our service for the match by its session.</summary>
        bool AskedService()
        {
            return std::ranges::any_of(Games.PathsSeen(), [](const std::string& path)
                                       { return path.starts_with(std::format("/mco/{}", SessionKey)); });
        }

        /// <summary>Whether the game asked our service into the match by its code, its link to be timed.</summary>
        bool JoinedService()
        {
            return std::ranges::any_of(Games.PathsSeen(), [](const std::string& path)
                                       { return path.starts_with(std::format("/join/{}", MCFakeGames::GameCode)); });
        }

        /// <summary>How many of the host's answers were lost on their way as it was timed (<see cref="MCTimed"/>).</summary>
        size_t AnswersLost() const { return _AnswersLost; }

        /// <summary>The host's game numbers its players, and ANN's hears it: the match's own messages come.</summary>
        void CheckHostHeard()
        {
            const MCSessionManager& manager = *MultiPlayer()->SessionManager;
            Host.SendNumbers(manager.MyPlayerID, {Host.Id(), manager.MyPlayerID});
            CHECK(SettleUntil([&] { return manager.ServerID == Host.Id(); }));
        }

        /// <summary>
        /// Joined over MCO's relay alone, on the one connection MCO's helper takes: the match is played there, and no
        /// internet game is left.
        /// </summary>
        void CheckOverMco()
        {
            CHECK(_Helper.Joined());
            CHECK_EQ(_Helper.Connections(), size_t{1});
            CheckHostHeard();
            CHECK(_Helper.FramesSinceJoined() > 0);
            CHECK(MultiPlayer()->SessionManager->Internet == nullptr);
            CHECK_EQ(Host.Joined().size(), size_t{1});
        }

        /// <summary>
        /// Joined over our links, one player there, and signed in over MCO's relay, on the one connection MCO's helper
        /// takes: the match is played there.
        /// </summary>
        void CheckOverOurs()
        {
            const MCSessionManager& manager = *MultiPlayer()->SessionManager;
            REQUIRE(manager.Internet != nullptr);
            CHECK(manager.McoMatch);
            CHECK(!manager.IsHost);
            CHECK_EQ(manager.CurrentSession()->Name, std::string(LauncherSession));
            CHECK(AskedService());
            CHECK(_Helper.Joined());
            CHECK_EQ(_Helper.Connections(), size_t{1});
            CHECK_EQ(Host.Joined().size(), size_t{1});
            CHECK_EQ(Players(), size_t{2});
            CheckHostHeard();
        }

        /// <summary>
        /// The host's game goes, its session left to whichever machine can take it: ANN's can't, on either relay, nor asks
        /// our service for the game. She's told the match is over, and her answer ends her game, as a launcher's does.
        /// </summary>
        void CheckEndsWithHost()
        {
            CHECK(SettleUntil([this] { return !Host.HasSuccessor(); }));
            Host.HandOn();
            // Its internet game goes with it.
            _OursToGame.reset();
            _Ours.reset();
            REQUIRE(SettleUntil([] { return !MCTestGuest::DialogText().empty(); }));
            CHECK_EQ(MCTestGuest::DialogText(), std::string("Lost the connection to CLANNER's game."));
            CHECK(!MultiPlayer()->SessionManager->IsHost);
            CHECK(std::ranges::none_of(Games.PathsSeen(),
                                       [](const std::string& path) { return path.starts_with(TakeOverPath); }));
            // (With the code the original ended with for a session lost.)
            CHECK(EndOfGame([] { MCTestGuest::PressDialogOk(); }).has_value());
        }

        MCTestGuest::Host Host;
        MCFakeGames::MCFakeGamesService Games;

    private:
        /// <summary>
        /// Which answers a way loses (MCPortCarry's Loses): only as ANN's game times both, when it has a guest's place in
        /// the host's game on our service; a search before that finds the match, and one after joins it over MCO's relay.
        /// </summary>
        std::function<bool()> Loses(MCTimed timed)
        {
            return [this, timed, first = true]() mutable
            {
                if (timed == MCTimed::AllCome || Games.Guests().empty())
                {
                    return false;
                }

                const bool lost = timed == MCTimed::AllLost || first;
                first = false;
                _AnswersLost += lost ? 1 : 0;
                return lost;
            };
        }

        MCServiceScript::ListScript _List;
        MCInternetSpots::MCServicesScope _Scope{_List, Games};
        std::atomic<size_t> _AnswersLost = 0;
        MCSocketTransport _GameSockets;
        std::unique_ptr<MCInternetSpots::MCBobsGame> _Ours;
        std::unique_ptr<MCFakeMcoHelper::MCPortCarry> _OursToGame;
        MCFakeMcoHelper::MCHelper _Helper;
    };

    /// <summary>Plays past the time a host's game gives a connection to ask to join.</summary>
    void PlayPastJoinTimeout()
    {
        const auto until = std::chrono::steady_clock::now() + PastJoinTimeout;

        while (std::chrono::steady_clock::now() < until)
        {
            MCTestGuest::Step();
        }
    }

    /// <summary>What a launcher's guest's game of this build says it has.</summary>
    constexpr uint32_t LaunchersFeatures = MCMatchFeature::Supported & ~MCMatchFeature::FromMenus;

    /// <summary>
    /// CLANNER's game as MCO's launcher starts its host's, its match on our service too: its guests come in on this
    /// computer's network until <see cref="GuestsIn"/>, its internet game's sockets stay on their own.
    /// </summary>
    class MCLaunchersHost
    {
    public:
        explicit MCLaunchersHost(uint16_t port) : Port(port)
        {
            Games.CarriesLinks = true;
            LinksOverService();
            REQUIRE(
                MCTestGame::StartLobby(std::format("-host {} -session \"{}\" -player CLANNER", port, LauncherSession)));
            REQUIRE(SettleUntil([] { return MCTestGuest::InSession(); }));
            REQUIRE(Manager().HostsMcoBattle());
            _Net = _Scope.Context().SetNet(std::make_unique<MCFakeSplitNet>(
                std::make_unique<MCSocketTransport>(),
                std::shared_ptr<MCNetTransport>(std::shared_ptr<void>(), &MCGameContext::Current().Net())));
        }

        MCLaunchersHost(const MCLaunchersHost&) = delete;
        MCLaunchersHost& operator=(const MCLaunchersHost&) = delete;

        static MCSessionManager& Manager() { return *MultiPlayer()->SessionManager; }

        /// <summary>Its guests are all in: what its game opens from now on is its internet game's.</summary>
        void GuestsIn() { _Net->get().OpenOnInternet(true); }

        uint16_t Port;
        MCFakeGames::MCFakeGamesService Games;

    private:
        MCServiceScript::ListScript _List;
        MCInternetSpots::MCServicesScope _Services{_List, Games};
        MCTestContextScope _Scope;
        MCOptionalRef<MCFakeSplitNet> _Net;
    };

    /// <summary>
    /// <paramref name="guest"/> joins the host's match at <paramref name="port"/> of its own computer, as a game its
    /// launcher starts does: never to take it over. What it hears of the match is kept.
    /// </summary>
    void JoinsFromLauncher(MCTestGuest::Guest& guest, uint16_t port)
    {
        guest.NeverTakesOver();
        guest.SayItHas(LaunchersFeatures);
        guest.VerifyMessages();

        for (const MCMPMessageType type : {MCMPMessageType::Chat, MCMPMessageType::JoinTeam,
                                           MCMPMessageType::StartScenario, MCMPMessageType::MoverUpdate})
        {
            guest.Watch(type);
        }

        REQUIRE(MCTestGuest::JoinSeatingInPlace(guest, std::format("127.0.0.1:{}", port)));
        // (As its game does itself, once told the group: what the room says to everyone reaches it.)
        REQUIRE(MCLaunchersHost::Manager().AddPlayerToGroup(MultiPlayer()->AllPlayerGroupID, guest.Id()));
    }

    /// <summary>A guest in the host's match over MCO's relay: its launcher's helper's port carries its whole game.</summary>
    struct MCMcoGuest
    {
        MCMcoGuest(const MCLaunchersHost& host, std::string name, uint16_t helperPort)
            : Helper(helperPort, host.Port, LauncherSession), Player(std::move(name), MCMatchRule::Supported)
        {
            REQUIRE(Helper.Listening());
            JoinsFromLauncher(Player, helperPort);
            CHECK(Helper.Joined());
        }

        MCFakeMcoHelper::MCHelper Helper;
        /// <summary>Last: its connection goes before the port it's through.</summary>
        MCTestGuest::Guest Player;
    };

    /// <summary>
    /// A guest in the host's match over our links by the match's code, on a network of its own, and signed in over MCO's
    /// relay, where its launcher's helper waits for its join (<see cref="SignIn"/>).
    /// </summary>
    class MCOurGuest
    {
    public:
        MCOurGuest(const MCLaunchersHost& host, std::string name, uint16_t linkPort, uint16_t helperPort)
            : _HelperPort(helperPort)
            , _Port(linkPort)
            , _Helper(helperPort, host.Port, LauncherSession)
            , Player(std::move(name), MCMatchRule::Supported)
        {
            REQUIRE(_Helper.Listening());
            _Game = MCInternetGame::Join(_Net, MCFakeGames::GameCode, true);
            REQUIRE(_Game != nullptr);
            REQUIRE(SettleUntil([this] { return _Game->Update() == MCInternetGame::Stage::Ready; }));
            const std::optional<uint32_t> hostsLink = _Net.Resolve(MCFakeGames::GameCode);
            REQUIRE(hostsLink.has_value());
            REQUIRE(_Port.Taken());
            _Link = std::make_unique<MCFakeMcoHelper::MCPortCarry>(
                _Port.Port(), _Net, MCSocket::Address{*hostsLink, host.Port},
                MCFakeMcoHelper::MCPortCarry::MCOptions{.AnswerPort = linkPort,
                                                        .Loses = {},
                                                        .Passing = {},
                                                        .EachPass = [&game = *_Game]
                                                        { static_cast<void>(game.Update()); }});
            JoinsFromLauncher(Player, linkPort);
        }

        const MCFakeMcoHelper::MCPortCarry& Link() const { return *_Link; }

        /// <summary>Its sign-in, once in the match, kept until <see cref="SignOut"/>.</summary>
        void SignIn(const MCLaunchersHost& host)
        {
            // (The session as a guest finds it: the host's own copy hasn't its id.)
            DPSESSIONDESC2 session = host.Manager().CurrentSession()->SessionDesc;
            session.guidInstance = Player.Instance();
            _SignIn.emplace(_HelperPort, session);
            REQUIRE(SettleUntil([this] { return _SignIn->Update() == MCLauncherSignIn::Stage::In; }));
            CHECK(_Helper.Joined());
        }

        /// <summary>Signed in still, nothing more said there: its launcher keeps its game.</summary>
        void CheckSignedIn()
        {
            CHECK(_SignIn->Update() == MCLauncherSignIn::Stage::In);
            CHECK_EQ(_Helper.FramesSinceJoined(), size_t{0});
            CHECK(!SignInEnded());
        }

        bool SignInEnded() const { return _Helper.Ended(); }

        void SignOut()
        {
            _SignIn.reset();
            REQUIRE(SettleUntil([this] { return SignInEnded(); }));
        }

    private:
        uint16_t _HelperPort;
        MCNetSwitch _Net{std::make_unique<MCSocketTransport>()};
        std::unique_ptr<MCInternetGame> _Game;
        MCFakeMcoHelper::MCSystemPort _Port;
        std::unique_ptr<MCFakeMcoHelper::MCPortCarry> _Link;
        MCFakeMcoHelper::MCHelper _Helper;
        std::optional<MCLauncherSignIn> _SignIn;

    public:
        /// <summary>Last: its connection goes before the way it's over.</summary>
        MCTestGuest::Guest Player;
    };
}

/// <summary>
/// ANN's game, FASTEST, plays CLANNER's match over our links: one player there, and MCO's helper with the join it waits
/// for on its one connection, kept with nothing more said on it; it ends as the game leaves the match, which ends the
/// game, as a launcher's does.
/// </summary>
TEST_CASE_ISOLATED("launcher route: a guest's game started by MCO's launcher plays its match over our links, signed in "
                   "over MCO's relay")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    MCLauncherMatch match(28600, {});
    match.CheckOverOurs();

    // Past a connection's time to ask to join: the sign-in is kept, nothing said on it.
    PlayPastJoinTimeout();
    CHECK(!match.Helper().Ended());
    CHECK_EQ(match.Helper().FramesSinceJoined(), size_t{0});
    CHECK(MCTestGuest::InSession());
    CHECK_EQ(Players(), size_t{2});

    CHECK(EndOfGame([] { MCMenuScreens::ExitMatch(); }) == std::optional<int32_t>(0));
    CHECK(!match.Helper().Ended());
    // The game's quit, as StopGame ends its internet game: her place on our service, which tells the host, goes while the
    // sign-in is still there. (This game's thread is held there long enough for the helper's to see it end.)
    constexpr std::chrono::milliseconds SeenBy = 50 * MCFakeMcoHelper::Rest;
    std::optional<bool> signedInAsItLeft;
    match.Games.GuestLeaves = [&]
    {
        std::this_thread::sleep_for(SeenBy);
        signedInAsItLeft = !match.Helper().Ended();
    };

    MultiPlayer()->SessionManager->EndInternet();
    match.Games.GuestLeaves = {};
    CHECK(signedInAsItLeft == std::optional(true));
    CHECK(SettleUntil([&] { return match.Helper().Ended(); }));
}

/// <summary>CLANNER's game goes, ANN's playing his match over our links: the match is over, never hers to host.</summary>
TEST_CASE_ISOLATED("launcher route: a match played over our links ends as its host goes, a guest never taking it over")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    MCLauncherMatch match(28630, {});
    match.CheckOverOurs();
    match.CheckEndsWithHost();
}

TEST_CASE_ISOLATED("launcher route: STANDARD joins the launcher's match over MCO's relay, never asking our service")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    MCLauncherMatch match(28602, {.Fastest = false});
    match.CheckOverMco();
    CHECK(!match.AskedService());
    match.CheckEndsWithHost();
}

/// <summary>
/// An earlier Redux HD's host, on our service but taking no sign-ins, and upstream's: MCO's launcher would end a game that
/// played over our links there, never seeing its join.
/// </summary>
TEST_CASE_ISOLATED("launcher route: a match whose host takes no sign-ins is joined over MCO's relay")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    MCLauncherMatch match(28604, {.SignIns = false});
    match.CheckOverMco();
    CHECK(!match.AskedService());
}

TEST_CASE_ISOLATED("launcher route: a match our service doesn't have is joined over MCO's relay")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    MCLauncherMatch match(28606, {.OnService = false});
    match.CheckOverMco();
    CHECK(match.AskedService());
}

TEST_CASE_ISOLATED("launcher route: a match our links don't reach is joined over MCO's relay")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    MCLauncherMatch match(28608, {.Links = false});
    match.CheckOverMco();
    CHECK(match.AskedService());
}

/// <summary>MCO's relay as near the host as our links are: a match isn't moved for nothing.</summary>
TEST_CASE_ISOLATED("launcher route: a match no nearer over our links is joined over MCO's relay")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    MCLauncherMatch match(28614, {.McoTrip = std::chrono::milliseconds(0)});
    match.CheckOverMco();
    CHECK(match.AskedService());
    CHECK(match.JoinedService());
}

/// <summary>An answer lost over each way: asked for again there, both ways timed all the same.</summary>
TEST_CASE_ISOLATED("launcher route: a match is timed though each way loses an answer, and played over our links")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    MCLauncherMatch match(28632, {.OursTimed = MCTimed::FirstLost, .McoTimed = MCTimed::FirstLost});
    match.CheckOverOurs();
    CHECK_EQ(match.AnswersLost(), size_t{2});
}

/// <summary>Our links open to the host's game, whose answers never come over them: they can't be said to be sooner.</summary>
TEST_CASE_ISOLATED("launcher route: a match whose host never answers over our links is joined over MCO's relay")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    MCLauncherMatch match(28634, {.OursTimed = MCTimed::AllLost});
    match.CheckOverMco();
    CHECK(match.JoinedService());
    CHECK(match.AnswersLost() > 0);
}

/// <summary>MCO's relay carries no answer as the two ways are timed: nothing says ours is sooner, and it's back to join.</summary>
TEST_CASE_ISOLATED("launcher route: a match MCO's relay carries no answer from as it's timed is joined over it all the "
                   "same")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    MCLauncherMatch match(28636, {.McoTimed = MCTimed::AllLost});
    match.CheckOverMco();
    CHECK(match.JoinedService());
    CHECK(match.AnswersLost() > 0);
}

/// <summary>
/// CLANNER's game hosts its launcher's match with ANN's (STANDARD) over MCO's relay and CAT's (FASTEST) over our links:
/// one match, each in it once, CAT's sign-in neither a player nor timed out as a connection that never joined, and gone
/// without a word.
/// </summary>
TEST_CASE_ISOLATED("launcher route: a launcher's host plays with a guest over MCO's relay and one over our links")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    constexpr uint16_t AnnsHelperPort = 28611;
    constexpr uint16_t CatsHelperPort = 28612;
    constexpr uint16_t CatsLinkPort = 28613;
    constexpr size_t EveryoneIn = 3;
    constexpr size_t GuestsTiming = 5;

    MCLaunchersHost host(28610);
    const MCMcoGuest ann(host, "ANN", AnnsHelperPort);
    MCOurGuest cat(host, "CAT", CatsLinkPort, CatsHelperPort);

    // More guests timing the host over both ways at once than a LAN's searches are answered: every question answered.
    {
        MCSocketTransport sockets;
        std::vector<std::unique_ptr<MCSearchTimer>> timers;

        for (size_t guest = 0; guest < GuestsTiming; guest++)
        {
            for (const uint16_t port : {AnnsHelperPort, CatsLinkPort})
            {
                timers.push_back(std::make_unique<MCSearchTimer>(sockets, MCSocket::Address{MCSocket::LoopbackIp, port},
                                                                 MultiPlayerAppGuid));
            }
        }

        CHECK(SettleUntil(
            [&]
            {
                return std::ranges::count_if(timers, [](const auto& timer) { return timer->Update(); }) ==
                       std::ssize(timers);
            }));
        CHECK_EQ(ann.Helper.Answers(), ann.Helper.Questions());
        CHECK_EQ(cat.Link().Answers(), cat.Link().Questions());
    }

    cat.SignIn(host);
    host.GuestsIn();
    CHECK(SettleUntil([] { return Players() == EveryoneIn; }));
    PlayPastJoinTimeout();
    cat.CheckSignedIn();
    CHECK(!ann.Helper.Ended());
    CHECK_EQ(Players(), EveryoneIn);
    CHECK(MCTestGuest::PlayerNamed("ANN") != nullptr);
    CHECK(MCTestGuest::PlayerNamed("CAT") != nullptr);

    // The sign-in gone takes nobody from the match.
    cat.SignOut();
    MCTestGuest::Settle();
    CHECK_EQ(Players(), EveryoneIn);
}

namespace
{
    using MCTestGuest::MCRoomPlace;

    /// <summary>A line said in the match's chat, and whether to its sayer's team alone.</summary>
    struct MCLineSaid
    {
        std::string Text;
        bool ToTeam = false;

        bool operator==(const MCLineSaid&) const = default;
    };

    /// <summary>A player of the match, as the chat's check knows them; the host's game has no guest.</summary>
    struct MCSpeaker
    {
        uint32_t Id = 0;
        std::string Name;
        int32_t Team = 0;
        MCOptionalRef<MCTestGuest::Guest> Guest;
    };

    /// <summary>
    /// The lines starting with <paramref name="start"/> that <paramref name="listener"/>'s game has from
    /// <paramref name="sayer"/>, each time one came, in the order they came. (A guaranteed one, the host's, is sent again
    /// until it's acknowledged: the game takes it once, and so does this.)
    /// </summary>
    std::vector<MCLineSaid> LinesHeard(const MCSpeaker& listener, const MCSpeaker& sayer, std::string_view start)
    {
        std::vector<MCLineSaid> lines;

        if (!listener.Guest.has_value())
        {
            for (const MCChatView::MCLine& line : MCChatView::Read(MultiPlayer()->Chat))
            {
                if (line.Name == sayer.Name && line.Text.starts_with(start))
                {
                    lines.push_back({.Text = line.Text, .ToTeam = line.Team});
                }
            }

            return lines;
        }

        for (const MCTestGuest::MCHeard& heard : listener.Guest->get().Heard(MCMPMessageType::Chat))
        {
            const bool sentAgain = heard.Again && (LinkupHeaderOf(heard.Bytes) & FIMSG_GUARANTEED) != 0;
            const std::string_view text = MessageText(heard.Bytes, sizeof(MCMPChatMessage));

            if (heard.From == sayer.Id && !sentAgain && text.starts_with(start))
            {
                lines.push_back(
                    {.Text = std::string(text), .ToTeam = ReadLinkupMessage<MCMPChatMessage>(heard.Bytes).ToAll == 0});
            }
        }

        return lines;
    }

    /// <summary>
    /// Everyone in the match talks, to all and to their team by turns: every player hears each line meant for them once,
    /// whichever way they and its sayer play, each player's in the order they said them, and no line meant for the others.
    /// <paramref name="when"/> starts each line, apart from another round's.
    /// </summary>
    void CheckTalk(std::string_view when, int32_t hostsTeam, std::span<const MCRoomPlace> guests)
    {
        constexpr int32_t LinesEach = 6;
        const MCTest::Scope said(std::format("the lines said in the {}", when));
        MCMultiPlayer& game = *MultiPlayer();
        MCSessionManager& manager = *game.SessionManager;
        std::vector<MCSpeaker> players{{.Id = manager.MyPlayerID,
                                        .Name = manager.GetPlayer(manager.MyPlayerID)->Name,
                                        .Team = hostsTeam,
                                        .Guest = {}}};

        for (const MCRoomPlace& place : guests)
        {
            const uint32_t id = place.Player.get().Id();
            players.push_back(
                {.Id = id, .Name = manager.GetPlayer(id)->Name, .Team = place.Team, .Guest = place.Player});
        }

        const auto lineOf = [when](const MCSpeaker& sayer, int32_t number)
        { return MCLineSaid{.Text = std::format("{} {} {}", when, sayer.Name, number), .ToTeam = number % 2 != 0}; };

        for (int32_t number = 0; number < LinesEach; number++)
        {
            for (const MCSpeaker& sayer : players)
            {
                const MCLineSaid line = lineOf(sayer, number);

                if (!sayer.Guest.has_value())
                {
                    CHECK(game.SayInChat(line.Text, line.ToTeam) ==
                          (line.ToTeam ? MCMultiPlayer::MCSent::Team : MCMultiPlayer::MCSent::Everyone));
                }
                else if (!line.ToTeam)
                {
                    sayer.Guest->get().SendChat(DPID_ALLPLAYERS, line.Text, MCChatKind::Said);
                }
                else
                {
                    for (const MCSpeaker& mate : players)
                    {
                        if (mate.Team == sayer.Team && mate.Id != sayer.Id)
                        {
                            sayer.Guest->get().SendTeamChat(mate.Id, line.Text);
                        }
                    }
                }
            }
        }

        // (A game sends its own player's lines to the others alone: the host's puts his in his chat as he says them.)
        const auto meant = [&](const MCSpeaker& listener, const MCSpeaker& sayer)
        {
            std::vector<MCLineSaid> lines;

            for (int32_t number = 0; number < LinesEach; number++)
            {
                const MCLineSaid line = lineOf(sayer, number);

                if ((listener.Id != sayer.Id || !listener.Guest.has_value()) &&
                    (!line.ToTeam || listener.Team == sayer.Team))
                {
                    lines.push_back(line);
                }
            }

            return lines;
        };

        CHECK(SettleUntil(
            [&]
            {
                return std::ranges::all_of(
                    players,
                    [&](const MCSpeaker& listener)
                    {
                        return std::ranges::all_of(
                            players, [&](const MCSpeaker& sayer)
                            { return LinesHeard(listener, sayer, when).size() >= meant(listener, sayer).size(); });
                    });
            }));
        // Time for one too many to come.
        MCTestGuest::Settle();

        for (const MCSpeaker& listener : players)
        {
            for (const MCSpeaker& sayer : players)
            {
                const MCTest::Scope between(std::format("{}'s lines in {}'s game", sayer.Name, listener.Name));
                CHECK(LinesHeard(listener, sayer, when) == meant(listener, sayer));
            }
        }
    }

    /// <summary>The team each player is on by the host's last word of them to <paramref name="guest"/>.</summary>
    std::map<uint32_t, int32_t> SidesHeard(MCTestGuest::Guest& guest)
    {
        std::map<uint32_t, int32_t> sides;

        for (const std::vector<uint8_t>& message : guest.Watched(MCMPMessageType::JoinTeam))
        {
            const auto join = ReadLinkupMessage<MCMPJoinTeamMessage>(message);
            sides[join.PlayerID] = join.Team;
        }

        return sides;
    }

    /// <summary>Everyone is in the match once and on their side, in the host's game and by its word to every guest's.</summary>
    void CheckSides(int32_t hostsTeam, std::span<const MCRoomPlace> guests)
    {
        std::map<uint32_t, int32_t> sides{{MultiPlayer()->SessionManager->MyPlayerID, hostsTeam}};
        std::map<int32_t, std::set<uint32_t>> teams{{hostsTeam, {MultiPlayer()->SessionManager->MyPlayerID}}};

        for (const MCRoomPlace& place : guests)
        {
            sides.emplace(place.Player.get().Id(), place.Team);
            teams[place.Team].insert(place.Player.get().Id());
        }

        CHECK_EQ(sides.size(), guests.size() + 1);
        CHECK_EQ(Players(), sides.size());
        CHECK(MCTestGuest::TeamsAre(teams[MCRoomModel::Team1], teams[MCRoomModel::Team2]));

        for (const MCRoomPlace& place : guests)
        {
            const MCTest::Scope whose(std::format(
                "the sides as {} hears them", MultiPlayer()->SessionManager->GetPlayer(place.Player.get().Id())->Name));
            CHECK(SettleUntil([&] { return SidesHeard(place.Player) == sides; }));
        }
    }

    /// <summary>
    /// From the match's briefing to its battle: the host drops the store's first 'Mech, each guest one like it in the
    /// first slot of their share of their side's, every game says it's ready, and then that it has loaded.
    /// </summary>
    void IntoBattle(std::span<const MCRoomPlace> guests)
    {
        // The guests' MechWarriors in netwars.rsp's list, none the store's first (the host's own).
        constexpr uint8_t FirstPilot = 5;
        MCMultiPlayer& game = *MultiPlayer();
        const uint32_t hostId = game.SessionManager->MyPlayerID;
        MCCampaignScreen& screen = MCRemadeTest::CampaignScreen(MCCampaignScreen::MCTab::Briefing);
        MCRemadeTest::FieldMechs(screen, 1);
        screen.ChooseTab(MCCampaignScreen::MCTab::Briefing);
        MCTestGuest::Step();
        const std::shared_ptr<MCLogPart> own = MCDeploy::ReadyUnits().front();
        const auto dropped = [&]
        {
            const auto taken = [](const auto& lances)
            {
                return std::ranges::count_if(lances | std::views::join,
                                             [](const MCDropSlot& slot) { return !slot.Part.expired(); });
            };

            return taken(GlobalLog()->DropSlots) + taken(GlobalLog()->OpponentDropSlots);
        };

        REQUIRE_EQ(MCRemadeTest::DeployReady(screen), size_t{1});
        const auto hostsOwn = dropped();
        uint8_t pilot = FirstPilot;

        for (const MCRoomPlace& place : guests)
        {
            place.Player.get().SendDeploy(
                MCTestGuest::DeployForceOf(static_cast<const MCLogMech&>(*own), place.Team,
                                           static_cast<size_t>(place.Slot) * MCDeploy::GroupSlots, pilot++));
        }

        REQUIRE(SettleUntil([&] { return dropped() == hostsOwn + std::ssize(guests); }));
        const auto everyoneSays = [&](MCMPMessageType type)
        {
            for (const MCRoomPlace& place : guests)
            {
                MCTestGuest::Guest& guest = place.Player;
                MCTestGuest::SendCheckIn(guest, hostId, type, game.SessionManager->GetPlayer(guest.Id())->PlayerNumber);
            }
        };

        screen.PressBegin();
        everyoneSays(MCMPMessageType::ReadyForBattle);
        REQUIRE(SettleUntil([&game] { return game.PrepareScenarioReceived; }));
        everyoneSays(MCMPMessageType::PlayerCheckIn);
        REQUIRE(SettleUntil([&game] { return game.InMission; }));
    }

    /// <summary>The players in battle on each side, by the units' commanders there.</summary>
    void CheckBattleSides(int32_t team1, int32_t team2)
    {
        CHECK_EQ(MultiPlayer()->PlayersLeftOn(*InnerSphereTeam()), team1);
        CHECK_EQ(MultiPlayer()->PlayersLeftOn(*ClanTeam()), team2);
    }

    /// <summary>The unit <paramref name="guest"/> dropped, in the host's battle.</summary>
    std::shared_ptr<MCMover> UnitOf(const MCTestGuest::Guest& guest)
    {
        const int32_t number = MultiPlayer()->SessionManager->GetPlayer(guest.Id())->PlayerNumber;
        return LockObject(MultiPlayer()->PlayerMoverRoster[static_cast<size_t>(number)].front());
    }

    /// <summary>The units' updates (MCMultiPlayer::SendMoverUpdate) as a guest's game reads them.</summary>
    struct MCUpdates
    {
        /// <summary>Each update's number, in the order they came.</summary>
        std::vector<uint16_t> Numbers;
        /// <summary>The orders the unit asked about ran, one after the other.</summary>
        std::vector<int32_t> Orders;
    };

    /// <summary>
    /// The updates <paramref name="guest"/> was sent, and which of <paramref name="orders"/> they say the unit at
    /// <paramref name="roster"/> ran.
    /// </summary>
    MCUpdates UpdatesHeard(MCTestGuest::Guest& guest, int32_t roster, const std::vector<int32_t>& orders)
    {
        // The header word and the update's number, then two words a unit, then a byte each: the order it runs.
        constexpr size_t NumberAt = 2;
        constexpr size_t UnitsAt = 4;
        constexpr size_t WordsEach = 2 * sizeof(uint32_t);
        MCUpdates updates;

        for (const MCTestGuest::MCHeard& heard : guest.Heard(MCMPMessageType::MoverUpdate))
        {
            uint16_t number = 0;
            std::memcpy(&number, heard.Bytes.data() + NumberAt, sizeof(number));
            updates.Numbers.push_back(number);
            const size_t units = (heard.Bytes.size() - UnitsAt) / (WordsEach + 1);
            REQUIRE(static_cast<size_t>(roster) < units);
            const int32_t order = heard.Bytes[UnitsAt + units * WordsEach + static_cast<size_t>(roster)];

            if (std::ranges::contains(orders, order) && (updates.Orders.empty() || updates.Orders.back() != order))
            {
                updates.Orders.push_back(order);
            }
        }

        return updates;
    }

    /// <summary>
    /// Each of <paramref name="givers"/> sends their unit to three points in turn, one order after the other: the host's
    /// game takes each once and in that order, and its updates tell every guest's game the unit runs them so. (An order
    /// goes to the host's game alone; the others see it as the unit's.)
    /// </summary>
    void CheckOrders(std::span<const std::reference_wrapper<MCTestGuest::Guest>> givers,
                     std::span<const MCRoomPlace> guests)
    {
        constexpr int32_t OrdersEach = 3;
        // The unit's place on its player's roster (UnitOf's).
        constexpr int32_t FirstUnit = 0;
        // Some 30 m a leg, toward the map's middle: done in seconds.
        constexpr float Leg = 150.0f;
        constexpr float SamePoint = 1.0f;

        struct MCOrdered
        {
            std::string Name;
            std::shared_ptr<MCMover> Unit;
            std::vector<MCVector3D> Points;
            /// <summary>What its pilot was given, as the host's game has it: the orders' numbers and points.</summary>
            std::vector<int32_t> Ids;
            std::vector<MCVector3D> Taken;
        };

        std::vector<MCOrdered> units;

        for (MCTestGuest::Guest& giver : givers)
        {
            const std::shared_ptr<MCFidpPlayer> player = MultiPlayer()->SessionManager->GetPlayer(giver.Id());
            MCOrdered& ordered = units.emplace_back();
            ordered.Name = player->Name;
            ordered.Unit = UnitOf(giver);
            REQUIRE(ordered.Unit != nullptr);
            MCVector3D point = ordered.Unit->GetPosition();
            MCVector3D leg(-point.X, -point.Y, 0.0f);
            leg.Normalize();
            leg *= Leg;

            for (int32_t order = 0; order < OrdersEach; order++)
            {
                point += leg;
                ordered.Points.push_back(point);
                MCTestGuest::SendMoveOrder(giver, static_cast<int8_t>(player->PlayerNumber), std::array{FirstUnit},
                                           point, MCMPPlayerOrderMessage::FromGroup);
            }
        }

        const auto takeNew = [&units]
        {
            for (MCOrdered& ordered : units)
            {
                for (const MCQueuedTacOrder& queued : ordered.Unit->GetPilot()->GetTacOrderQueue())
                {
                    if (!std::ranges::contains(ordered.Ids, queued.Id))
                    {
                        ordered.Ids.push_back(queued.Id);
                        ordered.Taken.push_back(queued.Point);
                    }
                }
            }
        };

        CHECK(SettleUntil(
            [&]
            {
                takeNew();
                return std::ranges::all_of(
                    units,
                    [&](const MCOrdered& ordered)
                    {
                        return ordered.Ids.size() >= OrdersEach &&
                               std::ranges::all_of(guests,
                                                   [&](const MCRoomPlace& place)
                                                   {
                                                       return UpdatesHeard(place.Player, ordered.Unit->NetRosterIndex,
                                                                           ordered.Ids)
                                                                  .Orders.size() >= ordered.Ids.size();
                                                   });
                    });
            }));

        for (const MCOrdered& ordered : units)
        {
            const MCTest::Scope whose(std::format("{}'s orders", ordered.Name));
            CHECK(std::ranges::equal(
                ordered.Taken, ordered.Points, [](const MCVector3D& taken, const MCVector3D& sent)
                { return std::abs(taken.X - sent.X) < SamePoint && std::abs(taken.Y - sent.Y) < SamePoint; }));

            for (const MCRoomPlace& place : guests)
            {
                const MCUpdates updates = UpdatesHeard(place.Player, ordered.Unit->NetRosterIndex, ordered.Ids);
                CHECK(updates.Orders == ordered.Ids);
                // Every update once, none missed.
                CHECK(std::ranges::adjacent_find(updates.Numbers, [](uint16_t one, uint16_t next)
                                                 { return static_cast<uint16_t>(one + 1) != next; }) ==
                      updates.Numbers.end());
            }
        }
    }

    /// <summary>
    /// <paramref name="gone"/>'s players have left the battle: said once, by name, in the host's chat and to each guest
    /// still in it (<paramref name="guests"/>), whose games were told no one else had; and the battle goes on.
    /// </summary>
    void CheckLeft(std::span<const std::pair<uint32_t, std::string_view>> gone, int32_t hostsTeam,
                   std::span<const MCRoomPlace> guests)
    {
        constexpr std::string_view Leaves = " has left the game.";
        std::vector<std::string> said;
        std::ranges::transform(gone, std::back_inserter(said),
                               [Leaves](const auto& player) { return std::format("{}{}", player.second, Leaves); });
        const auto leaving = [Leaves](std::vector<std::string> lines)
        {
            std::erase_if(lines, [Leaves](const std::string& line) { return !line.contains(Leaves); });
            return lines;
        };

        const auto onHost = [&]
        {
            std::vector<std::string> lines;
            std::ranges::transform(MCChatView::Read(MultiPlayer()->Chat), std::back_inserter(lines),
                                   &MCChatView::MCLine::Text);
            return leaving(std::move(lines));
        };

        CHECK(SettleUntil([&] { return Players() == guests.size() + 1 && onHost().size() >= said.size(); }));
        MCTestGuest::Settle();
        CHECK(onHost() == said);

        for (const MCRoomPlace& place : guests)
        {
            MCTestGuest::Guest& guest = place.Player;
            CHECK(leaving(guest.ChatHeard()) == said);
            CHECK(std::ranges::all_of(gone, [&](const auto& player) { return guest.HeardLeave(player.first); }));
            CHECK(std::ranges::none_of(guests, [&](const MCRoomPlace& other)
                                       { return guest.HeardLeave(other.Player.get().Id()); }));
            CHECK(!guest.Lost());
        }

        CheckBattleSides(static_cast<int32_t>(std::ranges::count(guests, MCRoomModel::Team1, &MCRoomPlace::Team)) +
                             (hostsTeam == MCRoomModel::Team1 ? 1 : 0),
                         static_cast<int32_t>(std::ranges::count(guests, MCRoomModel::Team2, &MCRoomPlace::Team)) +
                             (hostsTeam == MCRoomModel::Team2 ? 1 : 0));
        CHECK(MultiPlayer()->InMission);
        CHECK(Mission()->State == MCMissionState::Scenario);
        CHECK_EQ(Mission()->EndScenarioRequested, 0);
        CHECK_EQ(ScenarioResult, 0u);
        CHECK_EQ(MCTestGuest::DialogText(), std::string());
    }
}

/// <summary>
/// A launcher's match three a side, CLANNER's game its host, split between the two relays: ANN and BOB over MCO's; CAT,
/// DAN and EVE over our links, each signed in over MCO's. CLANNER, ANN and CAT play BOB, DAN and EVE, so each side has
/// both. From the room to the battle: the sixth player gets in with the three sign-ins open, a seventh doesn't; everyone
/// is there once, on their side; what one says or orders reaches the others over both relays, once and in order; a guest
/// of each leaves and the battle goes on; and the host's leaving ends it for all, nobody taking it over.
/// </summary>
TEST_CASE_ISOLATED(
    "launcher route: a match three a side is played to its end with its guests split between MCO's relay "
    "and our links")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    // MCO's helper's port on each guest's computer, and ours' own link's.
    constexpr uint16_t HostPort = 28650;
    constexpr uint16_t AnnsHelperPort = 28651;
    constexpr uint16_t BobsHelperPort = 28652;
    constexpr uint16_t CatsHelperPort = 28653;
    constexpr uint16_t CatsLinkPort = 28654;
    constexpr uint16_t DansHelperPort = 28655;
    constexpr uint16_t DansLinkPort = 28656;
    constexpr uint16_t EvesHelperPort = 28657;
    constexpr uint16_t EvesLinkPort = 28658;
    constexpr uint16_t FaysHelperPort = 28659;
    constexpr int32_t ASide = 3;
    constexpr size_t EveryoneIn = 2 * ASide;
    constexpr int32_t Team1 = MCRoomModel::Team1;
    constexpr int32_t Team2 = MCRoomModel::Team2;
    // How long the guests have to hear that the host has gone, and how often they're asked.
    constexpr auto EndWait = std::chrono::seconds(10);
    constexpr auto EndLook = std::chrono::milliseconds(5);

    MCLaunchersHost host(HostPort);
    MCSessionManager& manager = host.Manager();
    REQUIRE_EQ(manager.CurrentSession()->SessionDesc.dwMaxPlayers, static_cast<uint32_t>(EveryoneIn));

    // Ours first, each signed in before the next comes; then MCO's, the last of them the sixth player.
    MCOurGuest cat(host, "CAT", CatsLinkPort, CatsHelperPort);
    cat.SignIn(host);
    MCOurGuest dan(host, "DAN", DansLinkPort, DansHelperPort);
    dan.SignIn(host);
    MCOurGuest eve(host, "EVE", EvesLinkPort, EvesHelperPort);
    eve.SignIn(host);
    MCMcoGuest ann(host, "ANN", AnnsHelperPort);
    CHECK_EQ(Players(), EveryoneIn - 1);
    MCMcoGuest bob(host, "BOB", BobsHelperPort);
    CHECK_EQ(Players(), EveryoneIn);

    // Full, the sign-ins no part of it.
    {
        const MCFakeMcoHelper::MCHelper faysHelper(FaysHelperPort, host.Port, LauncherSession);
        REQUIRE(faysHelper.Listening());
        MCTestGuest::Guest fay("FAY", MCMatchRule::Supported);
        CHECK(!fay.Join(*manager.DirectPlay, std::format("127.0.0.1:{}", FaysHelperPort)));
        MCTestGuest::Settle();
        CHECK_EQ(Players(), EveryoneIn);
    }

    host.GuestsIn();
    PlayPastJoinTimeout();
    const std::array ours{std::ref(cat), std::ref(dan), std::ref(eve)};
    std::ranges::for_each(ours, &MCOurGuest::CheckSignedIn);
    CHECK(!manager.DirectPlay->HasSuccessor());
    std::vector<MCRoomPlace> guests{{.Player = ann.Player, .Team = Team1, .Slot = 1},
                                    {.Player = cat.Player, .Team = Team1, .Slot = 2},
                                    {.Player = bob.Player, .Team = Team2, .Slot = 0},
                                    {.Player = dan.Player, .Team = Team2, .Slot = 1},
                                    {.Player = eve.Player, .Team = Team2, .Slot = 2}};
    MCTestGuest::PlanFromRoom(Team1, guests, "ARENA",
                              [&](MCRoomScreen&)
                              {
                                  CheckSides(Team1, guests);
                                  CheckTalk("room", Team1, guests);
                              });
    IntoBattle(guests);

    for (const MCRoomPlace& place : guests)
    {
        CHECK(SettleUntil([&] { return !place.Player.get().Watched(MCMPMessageType::StartScenario).empty(); }));
        CHECK(UnitOf(place.Player) != nullptr);
    }

    CheckSides(Team1, guests);
    CheckBattleSides(ASide, ASide);
    CheckTalk("battle", Team1, guests);
    CheckOrders(std::array{std::ref(bob.Player), std::ref(cat.Player)}, guests);

    // One of each relay goes.
    const std::array<std::pair<uint32_t, std::string_view>, 2> gone{
        {{ann.Player.Id(), "ANN"}, {dan.Player.Id(), "DAN"}}};
    ann.Player.Leave();
    REQUIRE(SettleUntil([] { return MCTestGuest::PlayerNamed("ANN") == nullptr; }));
    dan.Player.Leave();
    dan.SignOut();
    std::erase_if(guests, [&](const MCRoomPlace& place)
                  { return &place.Player.get() == &ann.Player || &place.Player.get() == &dan.Player; });
    CheckLeft(gone, Team1, guests);
    CheckTalk("rest", Team1, guests);
    cat.CheckSignedIn();
    eve.CheckSignedIn();

    // The host's game quit: the match is over for everyone, over either relay.
    CHECK(!manager.DirectPlay->HasSuccessor());
    StopGame();
    const auto until = std::chrono::steady_clock::now() + EndWait;
    const auto ended = [&]
    {
        return std::ranges::all_of(guests, [](const MCRoomPlace& place) { return place.Player.get().Lost(); }) &&
               bob.Helper.Ended() && cat.SignInEnded() && eve.SignInEnded();
    };

    while (!ended() && std::chrono::steady_clock::now() < until)
    {
        std::this_thread::sleep_for(EndLook);
    }

    for (const MCRoomPlace& place : guests)
    {
        CHECK(place.Player.get().Lost());
        CHECK(!place.Player.get().Hosts());
    }

    CHECK(bob.Helper.Ended());
    CHECK(cat.SignInEnded());
    CHECK(eve.SignInEnded());
    CHECK(std::ranges::none_of(host.Games.PathsSeen(),
                               [](const std::string& path) { return path.starts_with(TakeOverPath); }));
}
