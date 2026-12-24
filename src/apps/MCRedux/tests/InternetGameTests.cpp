#include "stdafx.h"
#include "MCTest.h"
#include "fakes/MCFakeGamesService.h"
#include "fakes/MCLoopbackTransport.h"
#include "lib/MCRandomId.h"
#include "linkup/MCSessionManager.h"
#include "main/MCTelemetry.h"
#include "network/MCInternetGame.h"
#include "platform/MCDirectPlay.h"
#include "platform/MCFileSystem.h"
#include "platform/MCNetSwitch.h"

#include <nlohmann/json.hpp>

#include <atomic>
#include <filesystem>
#include <thread>

// An internet game on this machine (network/MCInternetGame): its network switched in under the game's sockets
// (platform/MCNetSwitch), a host's game made and a guest's link to it opened by its code, through a stand-in for the
// games service in the process (tests/fakes/MCFakeGamesService.h), the links real ICE links on the loopback. The real
// service is checked by its own checks and the trials; the service's signals, malformed ones too, by the
// ServiceSignaling tests.

namespace
{
    using Json = nlohmann::json;
    using Clock = std::chrono::steady_clock;

    using MCFakeGames::MCFakeGamesService;
    constexpr std::string_view Service = MCFakeGames::ServiceUrl;
    constexpr std::string_view Code = MCFakeGames::GameCode;
    /// <summary>The copy's ID and version the games say: the test's own, so nothing is kept in a user folder.</summary>
    constexpr std::string_view Copy = "a1b2c3d4e5f60718293a4b5c6d7e8f90";
    constexpr std::string_view Version = "0.6.0 (812)";
    /// <summary>The game's port on its host (MCDirectPlay's).</summary>
    constexpr uint16_t GamePort = 28800;
    /// <summary>A link on the loopback opens in well under a second; a failing one waits out the open deadline.</summary>
    constexpr auto OpenDeadline = std::chrono::milliseconds(3000);
    constexpr auto StepWait = std::chrono::milliseconds(5);
    constexpr auto Patience = std::chrono::seconds(10);
    constexpr int ConnectMs = 5000;
    constexpr size_t ReadBytes = 64;
    /// <summary>How long a join waits for a service that never answers.</summary>
    constexpr auto SilentServiceWait = std::chrono::milliseconds(200);

    /// <summary>A socket to a service that never answers.</summary>
    class MCSilentSocket final : public MCWebSocket
    {
    public:
        void SendText(std::string_view) override {}
        void SendBinary(std::span<const uint8_t>) override {}
        std::vector<Message> Take() override { return {}; }
        State GetState() const override { return _Closed ? State::Closed : State::Open; }
        std::string WhyClosed() const override { return "closed (1000)"; }
        size_t Unsent() const override { return 0; }
        void Close() override { _Closed = true; }
        void CloseAway() override { _Closed = true; }

    private:
        std::atomic<bool> _Closed = false;
    };

    /// <summary>Internet games through <paramref name="service"/>, their links on the loopback, for the test's time.</summary>
    class MCInternetSetupScope
    {
    public:
        explicit MCInternetSetupScope(MCFakeGamesService& service, std::chrono::milliseconds newHostBackWait =
                                                                       MCInternetSetup::DefaultNewHostBackWait)
        {
            MCInternetGame::Setup({.Open = service.Opener(),
                                   .Version = std::string(Version),
                                   .Copy = std::string(Copy),
                                   .Service = std::string(Service),
                                   .Deadlines = {.Open = OpenDeadline, .Service = std::nullopt},
                                   .NewHostBackWait = newHostBackWait,
                                   .BindAddress = "127.0.0.1"});
        }

        ~MCInternetSetupScope() { MCInternetGame::Setup({}); }
        MCInternetSetupScope(const MCInternetSetupScope&) = delete;
        MCInternetSetupScope& operator=(const MCInternetSetupScope&) = delete;
    };

    /// <summary>Moves both games along until <paramref name="done"/> holds, or the test's patience runs out.</summary>
    template <typename Done> bool Until(MCInternetGame& host, MCInternetGame& guest, Done done)
    {
        const auto deadline = Clock::now() + Patience;

        while (!done() && Clock::now() < deadline)
        {
            host.Update();
            guest.Update();
            std::this_thread::sleep_for(StepWait);
        }

        return done();
    }

    std::span<const uint8_t> Bytes(std::string_view text)
    {
        return {reinterpret_cast<const uint8_t*>(text.data()), text.size()};
    }

    /// <summary>What arrives on <paramref name="socket"/> within the test's patience, read whole as text.</summary>
    std::string Read(MCNetTransport& net, MCSocket::Handle socket, size_t wanted)
    {
        std::string got;
        std::array<uint8_t, ReadBytes> buffer{};
        const auto deadline = Clock::now() + Patience;

        while (got.size() < wanted && Clock::now() < deadline)
        {
            const int read = net.Receive(socket, buffer);

            if (read < 0)
            {
                break;
            }

            got.append(reinterpret_cast<const char*>(buffer.data()), static_cast<size_t>(read));
            std::this_thread::sleep_for(StepWait);
        }

        return got;
    }
}

TEST_CASE("net switch: sockets opened before an internet game stay on the system's, and the game's go as it ends")
{
    auto system = std::make_unique<MCLoopbackTransport>();
    MCLoopbackTransport& systemNet = *system;
    MCNetSwitch net(std::move(system));
    const MCSocket::Handle lan = net.OpenUdp(GamePort);
    REQUIRE(lan != MCSocket::InvalidHandle);
    const MCSocket::Handle lanListener = net.ListenTcp(GamePort);
    REQUIRE(lanListener != MCSocket::InvalidHandle);

    auto internet = std::make_shared<MCLoopbackTransport>();
    net.BeginInternet(internet);
    CHECK(net.InternetOn());
    const MCSocket::Handle game = net.OpenUdp(GamePort);
    REQUIRE(game != MCSocket::InvalidHandle);
    CHECK(game != lan);
    CHECK_EQ(systemNet.OpenSockets(), size_t{2});
    CHECK_EQ(internet->OpenSockets(), size_t{1});

    // A LAN connection taken while the game is on is the system's.
    const MCSocket::Handle caller = systemNet.ConnectTcp({MCSocket::LoopbackIp, GamePort}, ConnectMs);
    REQUIRE(caller != MCSocket::InvalidHandle);
    MCSocket::Address callerAt;
    const MCSocket::Handle taken = net.AcceptTcp(lanListener, callerAt);
    REQUIRE(taken != MCSocket::InvalidHandle);
    REQUIRE_EQ(systemNet.Send(caller, Bytes("lan call")), 8);
    CHECK_EQ(Read(net, taken, 8), "lan call");
    net.Close(taken);
    systemNet.Close(caller);

    // Each socket's datagrams go on its own network: the same port on each, and nothing crosses.
    const MCSocket::Address to{MCSocket::LoopbackIp, GamePort};
    REQUIRE(net.SendTo(game, to, Bytes("internet")));
    REQUIRE(net.SendTo(lan, to, Bytes("lan")));
    std::array<uint8_t, ReadBytes> buffer{};
    MCSocket::Address from;
    CHECK_EQ(net.ReceiveFrom(game, buffer, from), static_cast<int>(std::string_view("internet").size()));
    CHECK_EQ(net.ReceiveFrom(lan, buffer, from), static_cast<int>(std::string_view("lan").size()));
    CHECK_EQ(net.ReceiveFrom(game, buffer, from), 0);

    // The game over: its socket reads as gone and closes nothing of the system's; the LAN's goes on.
    net.EndInternet();
    CHECK(!net.InternetOn());
    CHECK_EQ(net.ReceiveFrom(game, buffer, from), -1);
    CHECK(!net.SendTo(game, to, Bytes("late")));
    net.Close(game);
    CHECK_EQ(systemNet.OpenSockets(), size_t{2});
    REQUIRE(net.SendTo(lan, to, Bytes("still")));
    CHECK_EQ(net.ReceiveFrom(lan, buffer, from), static_cast<int>(std::string_view("still").size()));

    // Ending a network that isn't on ends nothing.
    net.BeginInternet(internet);
    net.EndInternet(MCLoopbackTransport());
    CHECK(net.InternetOn());
    net.EndInternet(*internet);
    CHECK(!net.InternetOn());
    net.Close(lan);
    net.Close(lanListener);
    CHECK_EQ(systemNet.OpenSockets(), size_t{0});
}

TEST_CASE("internet game: a host's game made on the service, a guest's link opened by its code, a connection over it")
{
    MCFakeGamesService service;
    const MCInternetSetupScope setup(service);
    MCNetSwitch hostNet(std::make_unique<MCLoopbackTransport>());
    MCNetSwitch guestNet(std::make_unique<MCLoopbackTransport>());

    std::unique_ptr<MCInternetGame> host = MCInternetGame::Host(hostNet, false);
    REQUIRE(host != nullptr);
    CHECK(hostNet.InternetOn());
    const auto hosted = Clock::now() + Patience;

    while (host->Update() == MCInternetGame::Stage::Service && Clock::now() < hosted)
    {
        std::this_thread::sleep_for(StepWait);
    }

    REQUIRE(host->Update() == MCInternetGame::Stage::Ready);
    CHECK_EQ(host->Code(), std::string(Code));
    host->SetRoom({.Name = "BOB'S GAME", .Public = true, .Max = 4, .Players = {"BOB"}});
    const std::optional<Json> room = service.Room();
    REQUIRE(room.has_value());
    CHECK_EQ(room->at("name"), "BOB'S GAME");
    CHECK_EQ(room->at("public"), false);
    const MCSocket::Handle listener = hostNet.ListenTcp(GamePort);
    REQUIRE(listener != MCSocket::InvalidHandle);

    // The code in either case; the link open before the game's own search or connection asks for it.
    std::unique_ptr<MCInternetGame> guest = MCInternetGame::Join(guestNet, "k7qf", false);
    REQUIRE(guest != nullptr);
    CHECK_EQ(guest->Code(), std::string(Code));
    REQUIRE(Until(*host, *guest,
                  [&]
                  {
                      return guest->Update() != MCInternetGame::Stage::Service &&
                             guest->Update() != MCInternetGame::Stage::Reaching;
                  }));
    REQUIRE(guest->Update() == MCInternetGame::Stage::Ready);

    // Port-only (Redux HD): its way to its host, as its match's report says it: straight there. A host has none.
    {
        MCSessionManager session(_GUID{});
        CHECK(host->HostPath() == MCIceLink::Path::None);
        session.Internet = std::move(guest);
        CHECK(session.RouteToHost() == MCTelemetry::MCMatchRoute::Direct);
        guest = std::move(session.Internet);
    }

    // A connection to the code's address, the host taking it on its own thread as a game does.
    std::atomic<MCSocket::Handle> accepted = MCSocket::InvalidHandle;
    std::jthread taker(
        [&](std::stop_token stop)
        {
            while (!stop.stop_requested() && accepted == MCSocket::InvalidHandle)
            {
                MCSocket::Address from;
                accepted = hostNet.AcceptTcp(listener, from);
                std::this_thread::sleep_for(StepWait);
            }
        });
    const std::optional<uint32_t> address = guestNet.Resolve(Code);
    REQUIRE(address.has_value());
    const MCSocket::Handle stream = guestNet.ConnectTcp({*address, GamePort}, ConnectMs);
    taker.request_stop();
    taker.join();
    REQUIRE(stream != MCSocket::InvalidHandle);
    REQUIRE(accepted != MCSocket::InvalidHandle);

    // A guest of a game that isn't public offers its own addresses (the loopback's here).
    CHECK(!guest->Public());
    CHECK(service.GuestOfferedOwnAddress());
    REQUIRE_EQ(guestNet.Send(stream, Bytes("hello")), 5);
    CHECK_EQ(Read(hostNet, accepted, 5), "hello");
    REQUIRE_EQ(hostNet.Send(accepted, Bytes("there")), 5);
    CHECK_EQ(Read(guestNet, stream, 5), "there");

    // The host's game ending, and nobody taking it over: its sockets close as its leaving, the guest told the game is over.
    service.HostLeaveHandsOver = false;
    host->End();
    CHECK(!hostNet.InternetOn());
    CHECK(host->Update() == MCInternetGame::Stage::Failed);
    CHECK(Until(*guest, *guest, [&] { return guest->Update() == MCInternetGame::Stage::Failed; }));
    CHECK(guest->Refusal() == std::optional(MCServiceRefusal::GameOver));
    guest.reset();
    CHECK(!guestNet.InternetOn());
    CHECK_EQ(service.OpenLines(), size_t{0});
}

/// <summary>
/// Port-only (Redux HD; SPEC-mco-hosting.md's "Our network in an MCO host's battles"): an MCO session's battle hosted on
/// the service says its session and its launcher's port as it's made, and is found by it (in either case), with that
/// port, never by another's.
/// </summary>
TEST_CASE("internet game: an MCO session's battle hosted on the service is found by its session, and only by it")
{
    constexpr auto lookupWait = std::chrono::seconds(2);
    constexpr std::string_view session = "0123456789ab";
    MCFakeGamesService service;
    const MCInternetSetupScope setup(service);
    CHECK(!MCInternetGame::McoGame(session, lookupWait).has_value());
    MCNetSwitch hostNet(std::make_unique<MCLoopbackTransport>());
    constexpr uint16_t launcherPort = 28806;
    std::unique_ptr<MCInternetGame> host = MCInternetGame::Host(hostNet, true, session, launcherPort);
    REQUIRE(host != nullptr);
    REQUIRE(Until(*host, *host, [&] { return host->Update() == MCInternetGame::Stage::Ready; }));
    CHECK(std::ranges::any_of(service.PathsSeen(),
                              [&](const std::string& path)
                              {
                                  return path.starts_with("/host?") &&
                                         path.contains(std::format("&mco={}&mcoPort={}", session, launcherPort));
                              }));
    CHECK(MCInternetGame::McoGame("0123456789AB", lookupWait) ==
          std::optional<MCServiceMcoGame>(MCServiceMcoGame{.Code = std::string(Code), .Port = launcherPort}));
    CHECK(!MCInternetGame::McoGame("ba9876543210", lookupWait).has_value());
}

TEST_CASE("internet game: a guest of a public game, or one the service doesn't say is private, offers only its relays")
{
    // No relays from the service: a guest that offers only its relays has no path at all, so its link can't open.
    for (const std::optional<bool> saidPublic : {std::optional<bool>(true), std::optional<bool>()})
    {
        MCFakeGamesService service;
        service.JoinedPublic = saidPublic;
        const MCInternetSetupScope setup(service);
        MCNetSwitch hostNet(std::make_unique<MCLoopbackTransport>());
        MCNetSwitch guestNet(std::make_unique<MCLoopbackTransport>());
        std::unique_ptr<MCInternetGame> host = MCInternetGame::Host(hostNet, false);
        std::unique_ptr<MCInternetGame> guest;
        REQUIRE(Until(*host, *host, [&] { return host->Update() == MCInternetGame::Stage::Ready; }));
        REQUIRE(hostNet.ListenTcp(GamePort) != MCSocket::InvalidHandle);
        guest = MCInternetGame::Join(guestNet, Code, false);
        CHECK(Until(*host, *guest, [&] { return guest->Update() == MCInternetGame::Stage::Failed; }));
        CHECK(guest->Refusal() == std::optional(MCServiceRefusal::Unreachable));
        // What a game made again for it passes on (a rejoin, a rematch, a takeover).
        CHECK(guest->Public());
        CHECK(!service.GuestSignals().empty());
        CHECK(!service.GuestOfferedOwnAddress());
    }
}

/// <summary>
/// A guest that knows its game is public (picked from the service's list, or its guest before a rejoin) offers only its
/// relays, though the service says the game is private (its host made it so after it was listed): the guest's
/// knowledge is never lowered, so no host learns its address.
/// </summary>
TEST_CASE(
    "internet game: a guest that knew its game public offers only its relays, though the service says it's private")
{
    MCFakeGamesService service;
    service.JoinedPublic = false;
    const MCInternetSetupScope setup(service);
    MCNetSwitch hostNet(std::make_unique<MCLoopbackTransport>());
    MCNetSwitch guestNet(std::make_unique<MCLoopbackTransport>());
    std::unique_ptr<MCInternetGame> host = MCInternetGame::Host(hostNet, false);
    REQUIRE(Until(*host, *host, [&] { return host->Update() == MCInternetGame::Stage::Ready; }));
    REQUIRE(hostNet.ListenTcp(GamePort) != MCSocket::InvalidHandle);

    std::unique_ptr<MCInternetGame> guest = MCInternetGame::Join(guestNet, Code, true);
    REQUIRE(guest != nullptr);
    CHECK(guest->Public());
    CHECK(Until(*host, *guest, [&] { return guest->Update() == MCInternetGame::Stage::Failed; }));
    CHECK(guest->Refusal() == std::optional(MCServiceRefusal::Unreachable));
    CHECK(guest->Public());
    CHECK(!service.GuestSignals().empty());
    CHECK(!service.GuestOfferedOwnAddress());
}

/// <summary>
/// A join whose host's socket goes away before the guest's link opens (the host's game restarting into an update) fails
/// at once, as the service's own answer to a join then: the service never says when the host is back, so the guest
/// tries again rather than wait out its link's open deadline. Seen live (7 Nov): the service's joined and away came
/// together, before the guest's link was made.
/// </summary>
TEST_CASE("internet game: a join whose host goes away before its link opens fails at once, to be tried again")
{
    MCFakeGamesService service;
    const MCInternetSetupScope setup(service);
    MCNetSwitch hostNet(std::make_unique<MCLoopbackTransport>());
    MCNetSwitch guestNet(std::make_unique<MCLoopbackTransport>());
    std::unique_ptr<MCInternetGame> host = MCInternetGame::Host(hostNet, false);
    REQUIRE(Until(*host, *host, [&] { return host->Update() == MCInternetGame::Stage::Ready; }));

    // The service takes the guest in, then the host's game quits keeping its place, before the guest hears either.
    std::unique_ptr<MCInternetGame> guest = MCInternetGame::Join(guestNet, Code, false);
    REQUIRE(guest != nullptr);
    host->KeepPlace(true);
    host->End();
    REQUIRE(service.HostPlaceKept());
    const auto away = Clock::now();
    REQUIRE(Until(*guest, *guest, [&] { return guest->Update() == MCInternetGame::Stage::Failed; }));
    CHECK(guest->Refusal() == std::optional(MCServiceRefusal::HostAway));
    CHECK(Clock::now() - away < OpenDeadline);
}

/// <summary>
/// Port-only (the WIP 15 review): the copy's ID (internet.cfg's) is read as the internet games are set up, the game's
/// start, not in the press of each JOIN GAME or HOST GAME: a game hosted after says the setup's, reading no file.
/// </summary>
TEST_CASE("internet game: the copy's ID is read as the games are set up, not at each host or join")
{
    const std::filesystem::path file = MCFileSystem::UserRoot() / "internet.cfg";
    std::error_code error;
    std::filesystem::remove(file, error);
    MCFakeGamesService service;
    MCInternetGame::Setup({.Open = service.Opener(),
                           .Version = std::string(Version),
                           .Service = std::string(Service),
                           .Deadlines = {.Open = OpenDeadline, .Service = std::nullopt},
                           .BindAddress = "127.0.0.1"});
    const std::string id = MCInternetGame::SetupNow().Copy;
    CHECK(MCIsRandomId(id));
    CHECK(std::filesystem::is_regular_file(file));

    // internet.cfg gone: a game hosted says the setup's ID, and makes no file again.
    std::filesystem::remove(file, error);
    MCNetSwitch net(std::make_unique<MCLoopbackTransport>());
    std::unique_ptr<MCInternetGame> host = MCInternetGame::Host(net, false);
    REQUIRE(host != nullptr);
    CHECK(!std::filesystem::exists(file));
    REQUIRE(!service.Paths.empty());
    CHECK(service.Paths.back().contains(std::format("copy={}", id)));
    host.reset();
    MCInternetGame::Setup({});
    std::filesystem::remove(file, error);
}

TEST_CASE("internet game: a code no game has is refused, and a service that never answers fails the join")
{
    MCFakeGamesService service;
    const MCInternetSetupScope setup(service);
    MCNetSwitch net(std::make_unique<MCLoopbackTransport>());
    std::unique_ptr<MCInternetGame> lost = MCInternetGame::Join(net, "ZZZZ", false);
    REQUIRE(lost != nullptr);
    CHECK(Until(*lost, *lost, [&] { return lost->Update() == MCInternetGame::Stage::Failed; }));
    CHECK(lost->Refusal() == std::optional(MCServiceRefusal::NoGame));

    // A socket that opens and hears nothing: the join gives up once the service's time is up.
    MCInternetGame::Setup({.Open = [](const std::string&) -> std::unique_ptr<MCWebSocket>
                           { return std::make_unique<MCSilentSocket>(); },
                           .Version = std::string(Version),
                           .Copy = std::string(Copy),
                           .ServiceWait = SilentServiceWait});
    std::unique_ptr<MCInternetGame> unanswered = MCInternetGame::Join(net, Code, false);
    REQUIRE(unanswered != nullptr);
    CHECK(Until(*unanswered, *unanswered, [&] { return unanswered->Update() == MCInternetGame::Stage::Failed; }));
    CHECK(unanswered->Refusal() == std::optional(MCServiceRefusal::Unreachable));
}

/// <summary>
/// Port-only (Redux HD): a host coming back to its game's place (REMATCH, NEXT MISSION, a restart into an update) whose
/// first connection to the service fails tries again while the place waits, as a dropped host's does, and hosts the same
/// game; one that never gets through fails at its wait's end. Red before: the first failure ended the game.
/// </summary>
TEST_CASE("internet game: a host coming back to its place tries again when its first connection fails")
{
    MCFakeGamesService service;
    service.KeepHostPlace();
    const MCInternetSetupScope restore(service);
    int32_t opened = 0;
    int32_t failing = 1;
    const auto setUp = [&](std::chrono::milliseconds serviceWait)
    {
        MCInternetGame::Setup(
            {.Open = [&, open = service.Opener()](const std::string& url) -> std::unique_ptr<MCWebSocket>
             {
                 if (++opened > failing)
                 {
                     return open(url);
                 }

                 auto refused = std::make_unique<MCSilentSocket>();
                 refused->Close();
                 return refused;
             },
             .Version = std::string(Version),
             .Copy = std::string(Copy),
             .Service = std::string(Service),
             .ServiceWait = serviceWait,
             .Deadlines = {.Open = OpenDeadline, .Service = std::nullopt},
             .BindAddress = "127.0.0.1"});
    };

    const MCInternetPlace place{.Code = std::string(Code), .Token = std::string(MCFakeGames::GameToken)};

    setUp(Patience);
    {
        MCNetSwitch net(std::make_unique<MCLoopbackTransport>());
        const std::unique_ptr<MCInternetGame> host = MCInternetGame::HostAgain(net, false, place);
        REQUIRE(host != nullptr);
        CHECK(host->Update() == MCInternetGame::Stage::Service);
        REQUIRE(Until(*host, *host, [&] { return host->Update() == MCInternetGame::Stage::Ready; }));
        CHECK(host->Place().has_value());
        CHECK_EQ(opened, 2);
    }

    opened = 0;
    failing = std::numeric_limits<int32_t>::max();
    setUp(SilentServiceWait);
    MCNetSwitch net(std::make_unique<MCLoopbackTransport>());
    const std::unique_ptr<MCInternetGame> host = MCInternetGame::HostAgain(net, false, place);
    REQUIRE(host != nullptr);
    CHECK(host->Update() == MCInternetGame::Stage::Service);
    REQUIRE(Until(*host, *host, [&] { return host->Update() == MCInternetGame::Stage::Failed; }));
    CHECK(host->Refusal() == std::optional(MCServiceRefusal::Unreachable));
}

namespace
{
    /// <summary>
    /// Port-only (Redux HD): a connection over <paramref name="net"/> to the game at <paramref name="address"/> gets to
    /// <paramref name="listener"/>, on <paramref name="port"/> of the machine <paramref name="hostNet"/> is, and carries
    /// both ways.
    /// </summary>
    void CheckReaches(MCNetSwitch& net, uint32_t address, MCNetSwitch& hostNet, MCSocket::Handle listener,
                      uint16_t port)
    {
        std::atomic<MCSocket::Handle> accepted = MCSocket::InvalidHandle;
        std::jthread taker(
            [&](std::stop_token stop)
            {
                while (!stop.stop_requested() && accepted == MCSocket::InvalidHandle)
                {
                    MCSocket::Address from;
                    accepted = hostNet.AcceptTcp(listener, from);
                    std::this_thread::sleep_for(StepWait);
                }
            });
        const MCSocket::Handle stream = net.ConnectTcp({address, port}, ConnectMs);
        taker.request_stop();
        taker.join();
        REQUIRE(stream != MCSocket::InvalidHandle);
        REQUIRE(accepted != MCSocket::InvalidHandle);
        REQUIRE_EQ(net.Send(stream, Bytes("back")), 4);
        CHECK_EQ(Read(hostNet, accepted, 4), "back");
        REQUIRE_EQ(hostNet.Send(accepted, Bytes("in")), 2);
        CHECK_EQ(Read(net, stream, 2), "in");
    }

    /// <summary>
    /// <paramref name="game"/> asks the service for the game it's in until it has it, as its session does its host's link
    /// gone (MCDirectPlay::SetHostService), and hosts it; <paramref name="other"/> moved along meanwhile.
    /// </summary>
    void TakesOver(MCInternetGame& game, MCInternetGame& other)
    {
        REQUIRE(Until(game, other,
                      [&]
                      {
                          const MCHostAnswer answer = game.TakeoverAnswer();

                          if (answer == MCHostAnswer::Refused || answer == MCHostAnswer::Unanswered)
                          {
                              game.AskToTakeOver();
                          }

                          return answer == MCHostAnswer::Given;
                      }));
        CHECK(!game.Hosting());
        game.TakeOver();
        CHECK(game.Hosting());
        REQUIRE(game.Place().has_value());
        CHECK_EQ(game.Place()->Code, std::string(Code));
    }

    /// <summary>
    /// Port-only (Redux HD): a host's game on the stand-in service and two guests in it, their links to it open, Ann's
    /// game listening as the next host's does.
    /// </summary>
    struct GameOfThree
    {
        GameOfThree()
        {
            REQUIRE(Host != nullptr);
            REQUIRE(Until(*Host, *Host, [&] { return Host->Update() == MCInternetGame::Stage::Ready; }));
            REQUIRE(HostNet.ListenTcp(GamePort) != MCSocket::InvalidHandle);
            Ann = MCInternetGame::Join(AnnNet, Code, false);
            REQUIRE(Ann != nullptr);
            REQUIRE(Until(*Host, *Ann, [&] { return Ann->Update() == MCInternetGame::Stage::Ready; }));
            Cat = MCInternetGame::Join(CatNet, Code, false);
            REQUIRE(Cat != nullptr);
            REQUIRE(Until(*Host, *Cat, [&] { return Cat->Update() == MCInternetGame::Stage::Ready; }));
            REQUIRE(AnnNet.ListenTcp(GamePort) != MCSocket::InvalidHandle);
        }

        MCNetSwitch HostNet{std::make_unique<MCLoopbackTransport>()};
        MCNetSwitch AnnNet{std::make_unique<MCLoopbackTransport>()};
        MCNetSwitch CatNet{std::make_unique<MCLoopbackTransport>()};
        std::unique_ptr<MCInternetGame> Host = MCInternetGame::Host(HostNet, false);
        std::unique_ptr<MCInternetGame> Ann;
        std::unique_ptr<MCInternetGame> Cat;
    };
}

namespace
{
    /// <summary>A socket to the stand-in service at <paramref name="path"/>, in (or turned away) from now.</summary>
    std::unique_ptr<MCWebSocket> SocketAt(const MCWebSocketOpener& open, std::string_view path)
    {
        std::unique_ptr<MCWebSocket> socket = open(std::format("{}{}", Service, path));
        static_cast<void>(socket->GetState());
        return socket;
    }

    /// <summary>What <paramref name="socket"/> has heard since it was last asked, each message's type in turn.</summary>
    std::string Said(MCWebSocket& socket)
    {
        std::string said;

        for (const MCWebSocket::Message& message : socket.Take())
        {
            said += std::format("{}{}", said.empty() ? "" : " ", Json::parse(message.Data).at("t").get<std::string>());
        }

        return said;
    }

    /// <summary>A guest's place in the game on the stand-in service: its socket, and its name and token as joined says.</summary>
    struct GuestsPlace
    {
        explicit GuestsPlace(const MCWebSocketOpener& open) : Socket(SocketAt(open, std::format("/join/{}?", Code)))
        {
            const std::vector<MCWebSocket::Message> joined = Socket->Take();
            REQUIRE_EQ(joined.size(), size_t{1});
            Name = Json::parse(joined[0].Data).at("guest");
            Token = Json::parse(joined[0].Data).at("token");
        }

        std::unique_ptr<MCWebSocket> Socket;
        std::string Name;
        std::string Token;
    };
}

/// <summary>
/// Port-only (Redux HD): the stand-in service, as the service itself since its second round (the workspace's
/// tools/cloudflare/games/README.md, "/takeover" and "/game"): a new host whose hosted was lost asks again by the same
/// token and is hosted again; each guest it hasn't answered hears host (after an away, unless that was the last it heard)
/// at each return of either; once it has answered one, a question of its come late is refused as anyone's, and that guest
/// is told of it no more.
/// </summary>
TEST_CASE("games service's stand-in: a new host is hosted again, and each guest told of it, until it has answered them")
{
    const std::string signal =
        Json{{"t", "signal"}, {"link", 1}, {"kind", "offer"}, {"text", "v=0"}, {"mid", "0"}}.dump();
    MCFakeGamesService service;
    const MCWebSocketOpener open = service.Opener();
    const std::unique_ptr<MCWebSocket> host = SocketAt(open, "/host?");
    CHECK_EQ(Said(*host), "hosted");
    GuestsPlace ann(open);
    GuestsPlace cat(open);
    CHECK_EQ(Said(*host), "guest guest");
    ann.Socket->SendText(signal);
    const std::string annsQuestion = std::format("/takeover/{}?token={}", Code, ann.Token);
    const std::string annsReturn = std::format("/game/{}?token={}", Code, ann.Token);
    const std::string catsReturn = std::format("/game/{}?token={}", Code, cat.Token);

    // The yes lost with its socket, whether the service saw that go or not.
    service.LoseHost();
    CHECK_EQ(Said(*cat.Socket), "away");
    SocketAt(open, annsQuestion);
    CHECK_EQ(Said(*cat.Socket), "host");
    SocketAt(open, annsQuestion);
    CHECK_EQ(Said(*cat.Socket), "away host");
    service.LoseHost();
    CHECK_EQ(Said(*cat.Socket), "away");
    std::unique_ptr<MCWebSocket> anns = SocketAt(open, annsQuestion);
    CHECK_EQ(Said(*anns), "hosted guest");
    CHECK_EQ(Said(*cat.Socket), "host");

    // Either comes back, the new host not having answered yet.
    cat.Socket->CloseAway();
    cat.Socket = SocketAt(open, catsReturn);
    CHECK_EQ(Said(*cat.Socket), "back host");
    service.LoseHost();
    cat.Socket->CloseAway();
    cat.Socket = SocketAt(open, catsReturn);
    CHECK_EQ(Said(*cat.Socket), "back away");
    anns = SocketAt(open, annsReturn);
    CHECK_EQ(Said(*anns), "back guest");
    CHECK_EQ(Said(*cat.Socket), "host");

    // Answered: the game is hers for good, and Cat's told no more.
    Json answer = Json::parse(signal);
    answer["guest"] = cat.Name;
    anns->SendText(answer.dump());
    CHECK_EQ(Said(*cat.Socket), "signal");
    CHECK_EQ(Said(*SocketAt(open, annsQuestion)), "hostin");
    cat.Socket->CloseAway();
    cat.Socket = SocketAt(open, catsReturn);
    CHECK_EQ(Said(*cat.Socket), "back");
    service.LoseHost();
    anns = SocketAt(open, annsReturn);
    CHECK_EQ(Said(*anns), "back");
    CHECK_EQ(Said(*cat.Socket), "away");

    // And once the guest she answered has left.
    cat.Socket->Close();
    CHECK_EQ(Said(*anns), "left");
    CHECK_EQ(Said(*SocketAt(open, annsQuestion)), "hostin");
}

/// <summary>
/// Port-only (Redux HD): the service gives Ann's game her host's, and its yes is lost with the question's socket. She asks
/// again and hosts it, and Cat's game, told anew, reaches hers.
/// </summary>
TEST_CASE("internet game: a guest whose yes from the service was lost asks again, and hosts the game")
{
    MCFakeGamesService service;
    const MCInternetSetupScope setup(service);
    GameOfThree games;
    const std::unique_ptr<MCInternetGame>& ann = games.Ann;
    const std::unique_ptr<MCInternetGame>& cat = games.Cat;

    // (The host's game is never moved along again: its socket doesn't come back.)
    service.LosesHosted = true;
    service.LoseHost();
    TakesOver(*ann, *cat);
    CHECK(!service.LosesHosted);
    REQUIRE(Until(*ann, *cat, [&] { return cat->HostReached(); }));
}

/// <summary>
/// Port-only (Redux HD): the service is out of reach of a game of three for a while, their links going on, and is back
/// just as the host's game crashes. Ann's game, the next in line, is not back in its place, its next try an hour off: it
/// asks for the game with its place's token all the same, and hosts it. An outage longer than a dropped place waits is the
/// same: each guest goes on trying to come back, and Cat's, back in her place, is told of Ann's game and reaches it. Red
/// before: Ann's asked nothing until its own socket was back, and past that time neither ever tried again.
/// </summary>
TEST_CASE("internet game: a guest not yet back at the service after an outage takes the game over all the same")
{
    constexpr auto Outage = std::chrono::milliseconds(300);
    constexpr auto LongAfter = std::chrono::hours(1);

    for (const bool pastItsPlace : {false, true})
    {
        MCFakeGamesService service;
        const MCInternetSetupScope restore(service);
        MCInternetSetup setup = MCInternetGame::SetupNow();
        setup.Comeback =
            pastItsPlace ? MCServiceComeback{.PlaceKept = StepWait, .Tries = {.First = StepWait, .Most = StepWait}}
                         : MCServiceComeback{.PlaceKept = LongAfter,
                                             .Tries = {.First = LongAfter, .Most = LongAfter, .FirstSpread = StepWait}};
        MCInternetGame::Setup(std::move(setup));
        GameOfThree games;
        const std::unique_ptr<MCInternetGame>& ann = games.Ann;
        const std::unique_ptr<MCInternetGame>& cat = games.Cat;

        service.OutOfReach = true;
        const auto since = Clock::now();
        REQUIRE(Until(*ann, *cat, [&] { return Clock::now() - since > Outage; }));
        CHECK(ann->Update() == MCInternetGame::Stage::Ready);
        CHECK(cat->Update() == MCInternetGame::Stage::Ready);

        // (The host's game is never moved along again: its socket doesn't come back.)
        service.LoseHost();
        service.OutOfReach = false;
        TakesOver(*ann, *cat);

        if (pastItsPlace)
        {
            REQUIRE(Until(*ann, *cat, [&] { return cat->HostReached(); }));
        }
    }
}

/// <summary>
/// Port-only (Redux HD): the host's game leaves (SPEC-host-rollover.md): the service keeps the game, its guests told the
/// host is away, and Ann's game, which the session rolled over to, takes it over as its host, the same code, its room
/// for the list its own; Cat's game is told the game has a new host and reaches it there by the code, a new link, which
/// carries a connection to Ann's game's own listener (where its DirectPlay takes the session's machines back).
/// </summary>
TEST_CASE("internet game: a guest takes the game over on the service as its host leaves, and another guest reaches it")
{
    constexpr uint16_t annsPort = 28971;
    MCFakeGamesService service;
    const MCInternetSetupScope setup(service);
    MCNetSwitch hostNet(std::make_unique<MCLoopbackTransport>());
    MCNetSwitch annNet(std::make_unique<MCLoopbackTransport>());
    MCNetSwitch catNet(std::make_unique<MCLoopbackTransport>());
    std::unique_ptr<MCInternetGame> host = MCInternetGame::Host(hostNet, false);
    REQUIRE(host != nullptr);
    REQUIRE(Until(*host, *host, [&] { return host->Update() == MCInternetGame::Stage::Ready; }));
    // The game's DirectPlay listens on each machine: the host's on the game's port, each guest's on one of its own.
    const MCSocket::Handle hostsListener = hostNet.ListenTcp(GamePort);
    REQUIRE(hostsListener != MCSocket::InvalidHandle);
    std::unique_ptr<MCInternetGame> ann = MCInternetGame::Join(annNet, Code, false);
    REQUIRE(ann != nullptr);
    REQUIRE(Until(*host, *ann, [&] { return ann->Update() == MCInternetGame::Stage::Ready; }));
    std::unique_ptr<MCInternetGame> cat = MCInternetGame::Join(catNet, Code, false);
    REQUIRE(cat != nullptr);
    REQUIRE(Until(*host, *cat, [&] { return cat->Update() == MCInternetGame::Stage::Ready; }));
    const MCSocket::Handle annsListener = annNet.ListenTcp(annsPort);
    REQUIRE(annsListener != MCSocket::InvalidHandle);

    // Before the host has gone, no new host to reach.
    CHECK(!cat->HostReached());
    host->End();
    REQUIRE(Until(*ann, *cat, [&] { return service.OpenLines() == 2; }));
    CHECK(!cat->HostReached());

    TakesOver(*ann, *cat);
    CHECK(ann->Update() == MCInternetGame::Stage::Ready);
    ann->SetRoom({.Name = "ANN'S GAME", .Public = true, .Max = 4, .Players = {"ANN", "CAT"}});
    const std::optional<Json> room = service.Room();
    REQUIRE(room.has_value());
    CHECK_EQ(room->at("name"), "ANN'S GAME");
    CHECK_EQ(room->at("public"), false);

    REQUIRE(Until(*ann, *cat, [&] { return cat->HostReached(); }));
    const std::optional<uint32_t> address = catNet.Resolve(Code);
    REQUIRE(address.has_value());
    CheckReaches(catNet, *address, annNet, annsListener, annsPort);
}

/// <summary>
/// Port-only (Redux HD): the host's game goes, and Ann's takes the game over, while Cat's link to the old host still looks
/// open (a link's own end takes up to half a minute), kept by the socket her game searches with. She lets go of it as she
/// reaches for the new host, and her connection gets to Ann's game's own listener; the link to Ann stays as she asks
/// again. Red before: the old link was taken for the new host's, and her connection went to the game that's gone.
/// </summary>
TEST_CASE("internet game: a guest whose link to the old host still looks open reaches the new host over another")
{
    constexpr uint16_t annsPort = 28972;
    MCFakeGamesService service;
    const MCInternetSetupScope setup(service);
    MCNetSwitch hostNet(std::make_unique<MCLoopbackTransport>());
    MCNetSwitch annNet(std::make_unique<MCLoopbackTransport>());
    MCNetSwitch catNet(std::make_unique<MCLoopbackTransport>());
    std::unique_ptr<MCInternetGame> host = MCInternetGame::Host(hostNet, false);
    REQUIRE(host != nullptr);
    REQUIRE(Until(*host, *host, [&] { return host->Update() == MCInternetGame::Stage::Ready; }));
    REQUIRE(hostNet.ListenTcp(GamePort) != MCSocket::InvalidHandle);
    std::unique_ptr<MCInternetGame> ann = MCInternetGame::Join(annNet, Code, false);
    REQUIRE(ann != nullptr);
    REQUIRE(Until(*host, *ann, [&] { return ann->Update() == MCInternetGame::Stage::Ready; }));
    std::unique_ptr<MCInternetGame> cat = MCInternetGame::Join(catNet, Code, false);
    REQUIRE(cat != nullptr);
    REQUIRE(Until(*host, *cat, [&] { return cat->Update() == MCInternetGame::Stage::Ready; }));
    const MCSocket::Handle annsListener = annNet.ListenTcp(annsPort);
    REQUIRE(annsListener != MCSocket::InvalidHandle);
    const std::optional<uint32_t> address = catNet.Resolve(Code);
    REQUIRE(address.has_value());
    const MCSocket::Handle search = catNet.OpenUdp(0);
    REQUIRE(catNet.SendTo(search, {*address, GamePort}, Bytes("who hosts?")));

    // The host's game stops, its end of each link left up, and answers no more.
    service.LoseHost();
    TakesOver(*ann, *cat);
    REQUIRE(Until(*ann, *cat, [&] { return cat->HostWords()->Moved > 0; }));
    REQUIRE(Until(*ann, *cat, [&] { return cat->HostReached(); }));
    CheckReaches(catNet, *address, annNet, annsListener, annsPort);
    CHECK(cat->HostReached());
}

/// <summary>
/// Port-only (Redux HD): the host's computer goes without a word (a lost connection, a power cut): its socket to the
/// service still looks open, so the service won't hand the game on yet (hostin). Ann's game, the next in line, is a guest
/// still however often it asks, and takes the game over once the service finds the host's socket silent and gives it;
/// Cat's game is told and reaches it there.
/// </summary>
TEST_CASE("internet game: a guest takes the game over when its host's computer goes without a word, asking until the "
          "service lets it")
{
    constexpr int refusalsFirst = 2;
    constexpr uint16_t annsPort = 28984;
    MCFakeGamesService service;
    const MCInternetSetupScope setup(service);
    MCNetSwitch hostNet(std::make_unique<MCLoopbackTransport>());
    MCNetSwitch annNet(std::make_unique<MCLoopbackTransport>());
    MCNetSwitch catNet(std::make_unique<MCLoopbackTransport>());
    std::unique_ptr<MCInternetGame> host = MCInternetGame::Host(hostNet, false);
    REQUIRE(host != nullptr);
    REQUIRE(Until(*host, *host, [&] { return host->Update() == MCInternetGame::Stage::Ready; }));
    const MCSocket::Handle hostsListener = hostNet.ListenTcp(GamePort);
    REQUIRE(hostsListener != MCSocket::InvalidHandle);
    std::unique_ptr<MCInternetGame> ann = MCInternetGame::Join(annNet, Code, false);
    REQUIRE(ann != nullptr);
    REQUIRE(Until(*host, *ann, [&] { return ann->Update() == MCInternetGame::Stage::Ready; }));
    std::unique_ptr<MCInternetGame> cat = MCInternetGame::Join(catNet, Code, false);
    REQUIRE(cat != nullptr);
    REQUIRE(Until(*host, *cat, [&] { return cat->Update() == MCInternetGame::Stage::Ready; }));

    // The host's game is never moved along again, its socket left open.
    REQUIRE(Until(*ann, *cat,
                  [&]
                  {
                      if (ann->TakeoverAnswer() != MCHostAnswer::Awaited)
                      {
                          ann->AskToTakeOver();
                      }

                      return service.TakeoversRefused() >= refusalsFirst;
                  }));
    ann->TakeOver();
    CHECK(!ann->Hosting());
    CHECK(!ann->Place().has_value());
    CHECK(ann->Update() != MCInternetGame::Stage::Failed);
    CHECK(!cat->HostReached());

    service.HostSilent = true;
    TakesOver(*ann, *cat);
    const MCSocket::Handle annsListener = annNet.ListenTcp(annsPort);
    REQUIRE(annsListener != MCSocket::InvalidHandle);
    REQUIRE(Until(*ann, *cat, [&] { return cat->HostReached(); }));
    const std::optional<uint32_t> address = catNet.Resolve(Code);
    REQUIRE(address.has_value());
    CheckReaches(catNet, *address, annNet, annsListener, annsPort);

    // The silence was the old host's: Ann's game is in, so Cat's isn't given it.
    cat->AskToTakeOver();
    REQUIRE(Until(*ann, *cat, [&] { return cat->TakeoverAnswer() != MCHostAnswer::Awaited; }));
    CHECK(cat->TakeoverAnswer() == MCHostAnswer::Refused);
    CHECK(ann->Update() != MCInternetGame::Stage::Failed);
}

/// <summary>
/// Port-only (Redux HD): Ann's game takes the game over and answers Cat's as its socket to the service drops, before their
/// link has opened. The service says Ann's away, and never that she's back: Cat's game tries on, and reaches her once she
/// is. Once their link has opened, a host that goes is no longer reached for: the next one is waited for. Red before: Cat's
/// game waited for a word that never came.
/// </summary>
TEST_CASE(
    "internet game: a guest reaches its new host once that one's socket is back, though the service never says so")
{
    constexpr auto WhileAway = std::chrono::milliseconds(300);
    constexpr auto BackWait = std::chrono::milliseconds(100);
    MCFakeGamesService service;
    const MCInternetSetupScope setup(service, BackWait);
    GameOfThree games;
    const std::unique_ptr<MCInternetGame>& ann = games.Ann;
    const std::unique_ptr<MCInternetGame>& cat = games.Cat;

    service.LoseHost();
    TakesOver(*ann, *cat);
    REQUIRE(Until(*ann, *cat, [&] { return cat->HostWords()->Moved > 0; }));

    // Cat's offer is answered, and the answer waits for her with the word that Ann's away.
    const size_t before = service.GuestSignals().size();
    CHECK(!cat->HostReached());
    REQUIRE(Until(*cat, *cat, [&] { return service.GuestSignals().size() > before; }));
    REQUIRE(Until(*ann, *ann, [&] { return service.NewHostAnswered(); }));
    service.LoseHost();
    REQUIRE(Until(*ann, *cat, [&] { return cat->HostReached(); }));
    CHECK_EQ(cat->HostWords()->Moved, 1);

    // Ann's game goes in its turn: no link to her is begun again.
    const int32_t aways = cat->HostWords()->Away;
    service.LoseHost();
    ann->End();
    REQUIRE(Until(*cat, *cat, [&] { return cat->HostWords()->Away > aways && !cat->HostReached(); }));
    const size_t after = service.GuestSignals().size();
    const auto since = Clock::now();
    REQUIRE(Until(*cat, *cat,
                  [&]
                  {
                      CHECK(!cat->HostReached());
                      return Clock::now() - since > WhileAway;
                  }));
    CHECK_EQ(service.GuestSignals().size(), after);
}

/// <summary>
/// Port-only (Redux HD): Ann's game takes the game over, and her line drops and is back before her link to Cat's has
/// opened, the service still thinking her old socket in: it says away as she's back, and host once it has made her relays
/// for Cat. Cat's game begins nothing in between: with its link to her open by then it would leave her for what looks like
/// yet another host. Red before: it reached for her at once.
/// </summary>
TEST_CASE("internet game: a guest told that its new host is away gives it time to come back before it reaches for it")
{
    constexpr auto Between = std::chrono::milliseconds(700);
    MCFakeGamesService service;
    const MCInternetSetupScope setup(service);
    GameOfThree games;
    const std::unique_ptr<MCInternetGame>& ann = games.Ann;
    const std::unique_ptr<MCInternetGame>& cat = games.Cat;

    service.LoseHost();
    TakesOver(*ann, *cat);
    REQUIRE(Until(*ann, *cat, [&] { return cat->HostWords()->Moved > 0; }));
    CHECK(!cat->HostReached());
    const int32_t aways = cat->HostWords()->Away;
    service.TellGuests(R"({"t":"away"})");
    REQUIRE(Until(*ann, *cat, [&] { return cat->HostWords()->Away > aways; }));

    const size_t before = service.GuestSignals().size();
    const auto since = Clock::now();
    bool reached = false;
    REQUIRE(Until(*ann, *cat,
                  [&]
                  {
                      reached = cat->HostReached() || reached;
                      return Clock::now() - since > Between;
                  }));
    CHECK(!reached);
    CHECK_EQ(service.GuestSignals().size(), before);

    service.TellGuests(R"({"t":"host"})");
    REQUIRE(Until(*ann, *cat, [&] { return cat->HostReached(); }));
}

namespace
{
    /// <summary>A socket to the stand-in service at <paramref name="path"/>, as a game's opens one.</summary>
    std::unique_ptr<MCWebSocket> LineAt(MCFakeGamesService& service, std::string_view path)
    {
        return service.Opener()(std::format("{}{}", MCFakeGames::ServiceUrl, path));
    }

    /// <summary>The first message <paramref name="line"/> has heard since it was last asked; null for none.</summary>
    Json Heard(MCWebSocket& line)
    {
        const std::vector<MCWebSocket::Message> heard = line.Take();
        return heard.empty() ? Json() : Json::parse(heard.front().Data);
    }

    std::string TypeOf(const Json& message)
    {
        return message.is_object() ? message.value("t", std::string()) : std::string();
    }

    /// <summary>A room as a host's game says it: "BOB'S GAME", one player of four, no mission picked.</summary>
    Json RoomSaid()
    {
        return Json{
            {"t", "room"},   {"name", "BOB'S GAME"}, {"public", true}, {"max", 4}, {"players", Json::array({"BOB"})},
            {"mission", ""}, {"battle", false}};
    }
}

/// <summary>
/// The tests' games service turns away what the real one does (the workspace's tools/cloudflare/games: game.js's join
/// and comeBack, protocol.js's parseRoom), so a game that joins, comes back or says its room wrongly fails here as it
/// would for a player: a game in battle or full takes no guest, a room that isn't one ends its host's game, a guest whose
/// socket dropped is back in its place by its token, one that left isn't, and only one that has spoken takes a game over.
/// </summary>
TEST_CASE("internet game: the tests' service takes and refuses what the real one does")
{
    constexpr std::string_view HostPath = "/host?proto=1";
    const std::string joinPath = std::format("/join/{}?proto=1", MCFakeGames::GameCode);
    const auto returnPath = [](const Json& joined)
    { return std::format("/game/{}?proto=1&token={}", MCFakeGames::GameCode, joined.value("token", std::string())); };

    // What a room may say: each change to a good one, and whether it's still taken.
    const std::string longest(24, 'A');
    const std::vector<std::tuple<std::string_view, Json, bool>> rooms{
        {"as a game says it", Json::object(), true},
        {"the longest name", {{"name", longest}}, true},
        {"a campaign that isn't one, left out alone", {{"coop", "none"}}, true},
        {"a name too long", {{"name", longest + "A"}}, false},
        {"a name of spaces", {{"name", "  "}}, false},
        {"a name past ASCII", {{"name", "Jos\u00c3\u00a9"}}, false},
        {"no word of its being public", {{"public", nullptr}}, false},
        {"seven players at most", {{"max", 7}}, false},
        {"one player at most", {{"max", 1}}, false},
        {"no players", {{"players", Json::array()}}, false},
        {"more players than its most", {{"max", 2}, {"players", Json::array({"A", "B", "C"})}}, false},
        {"a player's name too long", {{"players", Json::array({std::string(17, 'A')})}}, false},
        {"a mission's name too long", {{"mission", std::string(49, 'A')}}, false},
        {"no word of its battle", {{"battle", "no"}}, false},
    };

    for (const auto& [what, change, taken] : rooms)
    {
        const MCTest::Scope scope(what);
        MCFakeGamesService service;
        const std::unique_ptr<MCWebSocket> host = LineAt(service, HostPath);
        const std::unique_ptr<MCWebSocket> guest = LineAt(service, joinPath);
        REQUIRE_EQ(TypeOf(Heard(*host)), "hosted");
        REQUIRE_EQ(TypeOf(Heard(*guest)), "joined");
        Json room = RoomSaid();
        room.update(change);
        host->SendText(room.dump());
        CHECK_EQ(service.Room().has_value(), taken);
        CHECK((host->GetState() == MCWebSocket::State::Open) == taken);
        CHECK_EQ(TypeOf(Heard(*guest)), taken ? "" : "gone");
    }

    // Who may join: a room's players and battle, as its host says them, and the service's own most.
    {
        MCFakeGamesService service;
        const std::unique_ptr<MCWebSocket> host = LineAt(service, HostPath);
        REQUIRE_EQ(TypeOf(Heard(*host)), "hosted");
        const auto joins = [&](Json change)
        {
            Json room = RoomSaid();
            room.update(change);
            host->SendText(room.dump());
            const std::unique_ptr<MCWebSocket> guest = LineAt(service, joinPath);
            return TypeOf(Heard(*guest));
        };

        CHECK_EQ(joins(Json::object()), "joined");
        CHECK_EQ(joins({{"battle", true}}), "battle");
        CHECK_EQ(joins({{"max", 2}, {"players", Json::array({"BOB", "ANN"})}}), "full");
        CHECK_EQ(joins(Json::object()), "joined");
    }

    constexpr size_t MostGuests = 7;
    MCFakeGamesService service;
    const std::unique_ptr<MCWebSocket> host = LineAt(service, HostPath);
    REQUIRE_EQ(TypeOf(Heard(*host)), "hosted");
    std::vector<std::unique_ptr<MCWebSocket>> guests;
    std::vector<Json> places;

    for (size_t guest = 0; guest < MostGuests; ++guest)
    {
        guests.push_back(LineAt(service, joinPath));
        places.push_back(Heard(*guests.back()));
        REQUIRE_EQ(TypeOf(places.back()), "joined");
    }

    CHECK_EQ(TypeOf(Heard(*LineAt(service, joinPath))), "full");

    // A guest whose socket dropped comes back to its place while the service has room for it; one that left has none.
    guests[0]->CloseAway();
    const std::unique_ptr<MCWebSocket> another = LineAt(service, joinPath);
    CHECK_EQ(TypeOf(Heard(*another)), "joined");
    CHECK_EQ(TypeOf(Heard(*LineAt(service, returnPath(places[0])))), "full");
    guests[1]->Close();
    // By its token whole and in its own field, the first of the name: the service looks up no part of one.
    const std::string token = places[0].at("token").get<std::string>();

    for (const std::string& field :
         {std::format("token={}0", token), std::format("xtoken={}", token), std::format("token=0&token={}", token)})
    {
        const MCTest::Scope scope(field);
        CHECK_EQ(TypeOf(Heard(*LineAt(service, std::format("/game/{}?proto=1&{}", MCFakeGames::GameCode, field)))),
                 "expired");
    }

    const std::unique_ptr<MCWebSocket> back = LineAt(service, returnPath(places[0]));
    const Json again = Heard(*back);
    CHECK_EQ(TypeOf(again), "back");
    CHECK_EQ(again.value("guest", std::string()), places[0].at("guest").get<std::string>());
    CHECK_EQ(TypeOf(Heard(*LineAt(service, returnPath(places[1])))), "expired");

    // A guest that has said something to its host is one that takes its game over once it's gone; not while a host that
    // said it hosts again at once is on its way back.
    back->SendText(Json{{"t", "signal"}, {"link", 1}, {"kind", "offer"}, {"text", "hello"}, {"mid", ""}}.dump());
    const auto takes = [&](const Json& place)
    {
        const std::unique_ptr<MCWebSocket> taker =
            LineAt(service, std::format("/takeover/{}?proto=1&token={}", MCFakeGames::GameCode,
                                        place.at("token").get<std::string>()));
        return TypeOf(Heard(*taker));
    };

    host->CloseAway();
    CHECK_EQ(takes(places[0]), "hostin");
    const std::unique_ptr<MCWebSocket> hostsAgain =
        LineAt(service, returnPath(Json{{"token", std::string(MCFakeGames::GameToken)}}));
    CHECK_EQ(TypeOf(Heard(*hostsAgain)), "back");
    service.LoseHost();
    CHECK_EQ(takes(places[2]), "expired");
    CHECK_EQ(takes(Json{{"token", token + "0"}}), "expired");
    CHECK_EQ(takes(places[0]), "hosted");
}
