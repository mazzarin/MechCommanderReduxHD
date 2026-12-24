#include "stdafx.h"
#include "MCTest.h"
#include "MCInternetSpots.h"
#include "MCTestGuest.h"
#include "TestGame.h"
#include "fakes/MCFakeMcoHelper.h"
#include "fakes/MCFakeSplitNet.h"
#include "fakes/MCServiceScript.h"
#include "lib/MCFitIniFile.h"
#include "linkup/MCFidpSession.h"
#include "linkup/MCSessionManager.h"
#include "logistics/MCMenuScreens.h"
#include "main/MCGameContext.h"
#include "main/MCGameSession.h"
#include "network/MCMultiPlayer.h"
#include "platform/MCFileSystem.h"
#include "platform/MCSocket.h"

#include <algorithm>
#include <chrono>
#include <format>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

// Port-only (Redux HD; the workspace's SPEC-launcher-route.md): a match started from MechCommander Online's launcher over
// our links, by PREFS "FastestRoute" (Preferences' NETWORK ROUTE): a guest's game finds its match on our games service by
// the name MCO's launcher gave its host's session, times its host over both, and where ours is sooner joins it there and
// signs in over MCO's relay, where the launcher waits for it; anything short of that joins over MCO's relay as before. And
// a host with a guest on each. Against stand-ins for MCO's helper (tests/fakes/MCFakeMcoHelper.h) and our service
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
    };

    /// <summary>
    /// A match in MCO's launcher: CLANNER's game hosting it on its port, on our games service too, and MCO's helper's
    /// port on ANN's computer, whose game its launcher starts there.
    /// </summary>
    class MCLauncherMatch
    {
    public:
        MCLauncherMatch(uint16_t hostPort, MCMatchHas has)
            : _Helper(uint16_t(hostPort + 1), hostPort, LauncherSession, has.McoTrip)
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

            REQUIRE(Host.Open(std::to_string(hostPort), "CLANNER", std::string(LauncherSession)));
            REQUIRE(_Helper.Listening());

            if (has.OnService)
            {
                _Ours = std::make_unique<MCInternetSpots::MCBobsGame>(SessionKey, hostPort);
                _OursToGame = std::make_unique<MCFakeMcoHelper::MCPortCarry>(
                    MCFakeMcoHelper::MCPortCarry::MCPort{
                        .Net = _Ours->Net, .Listener = _Ours->Listener, .Datagrams = _Ours->Datagrams},
                    _GameSockets, MCSocket::Address{MCSocket::LoopbackIp, hostPort},
                    MCFakeMcoHelper::MCPortCarry::MCOptions{.AnswerPort = {},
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

        MCTestGuest::Host Host;
        MCFakeGames::MCFakeGamesService Games;

    private:
        MCServiceScript::ListScript _List;
        MCInternetSpots::MCServicesScope _Scope{_List, Games};
        MCSocketTransport _GameSockets;
        std::unique_ptr<MCInternetSpots::MCBobsGame> _Ours;
        std::unique_ptr<MCFakeMcoHelper::MCPortCarry> _OursToGame;
        MCFakeMcoHelper::MCHelper _Helper;
    };

    /// <summary>The players in the game's session.</summary>
    size_t Players()
    {
        return MultiPlayer()->SessionManager->GetPlayers(nullptr).size();
    }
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
    MCSessionManager& manager = *MultiPlayer()->SessionManager;
    REQUIRE(manager.Internet != nullptr);
    CHECK(manager.McoMatch);
    CHECK(!manager.IsHost);
    CHECK_EQ(manager.CurrentSession()->Name, std::string(LauncherSession));
    CHECK(match.AskedService());
    CHECK(match.Helper().Joined());
    CHECK_EQ(match.Helper().Connections(), size_t{1});
    CHECK_EQ(match.Host.Joined().size(), size_t{1});
    CHECK_EQ(Players(), size_t{2});

    match.CheckHostHeard();

    // Past a connection's time to ask to join: the sign-in is kept, nothing said on it.
    const auto until = std::chrono::steady_clock::now() + PastJoinTimeout;

    while (std::chrono::steady_clock::now() < until)
    {
        MCTestGuest::Step();
    }

    CHECK(!match.Helper().Ended());
    CHECK_EQ(match.Helper().FramesSinceJoined(), size_t{0});
    CHECK(MCTestGuest::InSession());
    CHECK_EQ(Players(), size_t{2});

    std::optional<int32_t> quit;

    try
    {
        MCMenuScreens::ExitMatch();
    }
    catch (const MCGameQuit& ended)
    {
        quit = ended.ExitCode;
    }

    CHECK(quit == std::optional<int32_t>(0));
    CHECK(!match.Helper().Ended());
    // The game's quit, as StopGame ends its internet game.
    manager.EndInternet();
    CHECK(SettleUntil([&] { return match.Helper().Ended(); }));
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
    constexpr uint16_t HostPort = 28610;
    constexpr size_t EveryoneIn = 3;
    constexpr size_t GuestsTiming = 5;

    MCServiceScript::ListScript list;
    MCFakeGames::MCFakeGamesService games;
    games.CarriesLinks = true;
    const MCInternetSpots::MCServicesScope services{list, games};
    LinksOverService();
    MCTestContextScope scope;
    REQUIRE(MCTestGame::StartLobby(std::format("-host {} -session \"{}\" -player CLANNER", HostPort, LauncherSession)));
    REQUIRE(SettleUntil([] { return MCTestGuest::InSession(); }));
    MCSessionManager& manager = *MultiPlayer()->SessionManager;
    REQUIRE(manager.HostsMcoBattle());

    // The host's sockets stay on its internet game's network; its guests' go on this computer's.
    auto split = std::make_unique<MCFakeSplitNet>(
        std::make_unique<MCSocketTransport>(),
        std::shared_ptr<MCNetTransport>(std::shared_ptr<void>(), &MCGameContext::Current().Net()));
    MCFakeSplitNet& net = scope.Context().SetNet(std::move(split));

    // ANN, over MCO's relay.
    const MCFakeMcoHelper::MCHelper annsHelper(AnnsHelperPort, HostPort, LauncherSession);
    REQUIRE(annsHelper.Listening());
    MCTestGuest::Guest ann("ANN");
    ann.NeverTakesOver();
    REQUIRE(ann.Join(*manager.DirectPlay, std::format("127.0.0.1:{}", AnnsHelperPort)));
    CHECK(annsHelper.Joined());

    // CAT, over our links by the match's code, on a network of its own.
    MCNetSwitch catsNet(std::make_unique<MCSocketTransport>());
    const std::unique_ptr<MCInternetGame> catsGame = MCInternetGame::Join(catsNet, MCFakeGames::GameCode, true);
    REQUIRE(catsGame != nullptr);
    REQUIRE(SettleUntil([&] { return catsGame->Update() == MCInternetGame::Stage::Ready; }));
    const std::optional<uint32_t> hostsLink = catsNet.Resolve(MCFakeGames::GameCode);
    REQUIRE(hostsLink.has_value());
    MCFakeMcoHelper::MCSystemPort catsPort(CatsLinkPort);
    REQUIRE(catsPort.Taken());
    const MCFakeMcoHelper::MCPortCarry catsLink(
        catsPort.Port(), catsNet, MCSocket::Address{*hostsLink, HostPort},
        {.AnswerPort = CatsLinkPort,
         .Passing = {},
         .EachPass = [&game = *catsGame] { static_cast<void>(game.Update()); }});
    MCTestGuest::Guest cat("CAT");
    cat.NeverTakesOver();
    REQUIRE(cat.Join(*manager.DirectPlay, std::format("127.0.0.1:{}", CatsLinkPort)));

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
        CHECK_EQ(annsHelper.Answers(), annsHelper.Questions());
        CHECK_EQ(catsLink.Answers(), catsLink.Questions());
    }

    // CAT's sign-in over MCO's relay.
    const MCFakeMcoHelper::MCHelper catsHelper(CatsHelperPort, HostPort, LauncherSession);
    REQUIRE(catsHelper.Listening());
    // (The session as a guest finds it: the host's own copy hasn't its id.)
    DPSESSIONDESC2 session = manager.CurrentSession()->SessionDesc;
    session.guidInstance = cat.Instance();
    std::optional<MCLauncherSignIn> signIn(std::in_place, CatsHelperPort, session);
    REQUIRE(SettleUntil([&] { return signIn->Update() == MCLauncherSignIn::Stage::In; }));
    CHECK(catsHelper.Joined());
    net.OpenOnInternet(true);
    CHECK(SettleUntil([] { return Players() == EveryoneIn; }));

    const auto until = std::chrono::steady_clock::now() + PastJoinTimeout;

    while (std::chrono::steady_clock::now() < until)
    {
        MCTestGuest::Step();
    }

    CHECK(signIn->Update() == MCLauncherSignIn::Stage::In);
    CHECK_EQ(catsHelper.FramesSinceJoined(), size_t{0});
    CHECK(!catsHelper.Ended());
    CHECK(!annsHelper.Ended());
    CHECK_EQ(Players(), EveryoneIn);
    CHECK(MCTestGuest::PlayerNamed("ANN") != nullptr);
    CHECK(MCTestGuest::PlayerNamed("CAT") != nullptr);

    // The sign-in gone takes nobody from the match.
    signIn.reset();
    REQUIRE(SettleUntil([&] { return catsHelper.Ended(); }));
    MCTestGuest::Settle();
    CHECK_EQ(Players(), EveryoneIn);
}
