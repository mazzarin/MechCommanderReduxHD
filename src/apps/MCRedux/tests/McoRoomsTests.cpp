#include "stdafx.h"
#include "MCScratchFolder.h"
#include "MCRefusedNames.h"
#include "MCTest.h"
#include "fakes/MCFakeMcoRelay.h"
#include "fakes/MCFakeMcoService.h"
#include "network/MCMcoRoomPing.h"
#include "network/MCMcoRooms.h"

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <filesystem>
#include <format>
#include <fstream>
#include <memory>
#include <mutex>
#include <system_error>
#include <thread>

// Port-only (Redux HD; SPEC-mco-rooms.md): MechCommander Online in the game (network/MCMcoRooms.h) against a stand-in
// for MCO's services (tests/fakes/MCFakeMcoService.h) and its relay (tests/fakes/MCFakeMcoRelay.h): the account, the
// lobby's rooms, a room joined and hosted, and a match from the host's START to a guest's game answered through the
// relay.

namespace
{
    using Clock = std::chrono::steady_clock;
    using MCFakeMcoService::MCService;
    using Json = nlohmann::json;

    /// <summary>How long the model gets to hear MCO (each of its polls comes every 20-30 ms here).</summary>
    constexpr int HeardMs = 5000;
    constexpr auto PollLeast = std::chrono::milliseconds(20);
    constexpr auto PollMost = std::chrono::milliseconds(30);
    constexpr auto LookEvery = std::chrono::milliseconds(5);
    /// <summary>How long the host's game is waited for in these tests.</summary>
    constexpr int HostGameMs = 3000;
    using MCFakeMcoService::Content;
    using MCFakeMcoService::MCMemoryKeys;
    using MCFakeMcoService::OtherContent;
    using MCFakeMcoService::OthersRoom;
    constexpr _GUID TestGame{0x12345678, 0x1234, 0x5678, {1, 2, 3, 4, 5, 6, 7, 8}};

    template <class Done> bool Within(int ms, Done&& done)
    {
        const Clock::time_point until = Clock::now() + std::chrono::milliseconds(ms);

        while (!done())
        {
            if (Clock::now() >= until)
            {
                return false;
            }

            std::this_thread::sleep_for(LookEvery);
        }

        return true;
    }

    /// <summary>Port-only (Redux HD): two Redux HD builds, an older and a newer.</summary>
    constexpr std::string_view OlderHd = "hd-0.9.0.2891";
    constexpr std::string_view NewerHd = "hd-0.9.1.2950";

    MCMcoSetup TestSetup(MCService& mco, std::shared_ptr<MCMcoKeys> keys,
                         MCOptionalRef<MCFakeMcoRelay::MCRelay> relay = std::nullopt, std::string content = Content,
                         std::function<uint16_t()> port = {})
    {
        MCMcoSetup setup = MCFakeMcoService::Setup(mco, std::move(keys), {}, std::move(content), PollLeast, PollMost);
        setup.GamePort = std::move(port);
        setup.HostGameMs = HostGameMs;

        if (relay)
        {
            setup.Dial = [&relay = relay->get()](const MCMcoApi::MCMatch&) { return relay.Dial(); };
        }

        return setup;
    }

    /// <summary>Signed in to the stand-in's account, the lobby open; whether the rooms came.</summary>
    bool SignedInWithLobby(MCMcoRooms& rooms)
    {
        rooms.OpenLobby();
        rooms.SignIn(std::string(MCFakeMcoService::Email), std::string(MCFakeMcoService::Password));
        return Within(HeardMs,
                      [&]
                      {
                          const MCMcoSeen seen = rooms.Seen();
                          return seen.Account == MCMcoAccount::SignedIn && seen.Listed;
                      });
    }

}

TEST_CASE("mco rooms: signing in keeps the account's tokens, never its password, and while "
          "INTERNET is open the lobby lists MCO's Redux rooms on its stock build")
{
    MCService mco;
    mco.AddRoom(OthersRoom(std::string(32, '1'), "Solaris Night"));
    mco.AddRoom(
        {.RoomId = std::string(32, '2'), .Name = "Old build", .Build = "official-0.2.1.50", .Content = Content});
    mco.AddPlayer(std::string(32, '1'), "BOB", true, true);
    const auto keys = std::make_shared<MCMemoryKeys>();
    MCMcoRooms rooms(TestSetup(mco, keys));

    REQUIRE(SignedInWithLobby(rooms));
    const MCMcoSeen seen = rooms.Seen();
    CHECK_EQ(seen.Username, std::string(MCFakeMcoService::AccountName));
    CHECK(!seen.Busy);
    REQUIRE_EQ(seen.Rooms.size(), size_t{1});
    CHECK_EQ(seen.Rooms[0].Name, std::string("Solaris Night"));
    CHECK_EQ(seen.Rooms[0].Host, std::string("BOB"));
    CHECK_EQ(seen.Rooms[0].Players, 1);

    // The tokens kept; the password nowhere in them.
    const std::optional<MCMcoKept> kept = keys->Now();
    REQUIRE(kept.has_value());
    CHECK(MCMcoApi::IsHex(kept->AccountToken, MCMcoApi::TokenDigits));
    CHECK(MCMcoApi::IsHex(kept->PeerToken, MCMcoApi::TokenDigits));
    CHECK(!MCMcoKeptText(*kept).contains(MCFakeMcoService::Password));
    CHECK(MCMcoKeptFrom(MCMcoKeptText(*kept)) == kept);
    CHECK(mco.Asked("activate") == 1);
    CHECK(mco.LastFields("activate")["take_over"] == "false");
    CHECK(mco.Asked("register_peer") >= 1);
    CHECK(mco.Asked("redux_stock_status") == 1);

    // INTERNET closed: out of the lobby, its polls stopped.
    rooms.CloseLobby();
    REQUIRE(Within(HeardMs, [&] { return mco.Asked("unregister_peer") == 1; }));
    const size_t polls = mco.Asked("lobby_poll");
    std::this_thread::sleep_for(PollMost * 4);
    CHECK_EQ(mco.Asked("lobby_poll"), polls);
    CHECK(!rooms.Seen().Listed);
}

TEST_CASE("mco rooms: a wrong password, MCO unreachable and the three-account limit are each said in a sentence")
{
    MCService mco;
    MCMcoRooms rooms(TestSetup(mco, std::make_shared<MCMemoryKeys>()));

    rooms.SignIn(std::string(MCFakeMcoService::Email), "wrong");
    REQUIRE(Within(HeardMs, [&] { return !rooms.Seen().Refusal.empty(); }));
    CHECK_EQ(rooms.Seen().Refusal, std::string(MCMcoRooms::WrongSignInText));
    CHECK_EQ(rooms.Seen().Account, MCMcoAccount::SignedOut);

    mco.CanCreate = false;
    rooms.CreateAccount("MAVERICK", "new@example.com", "a password");
    REQUIRE(Within(HeardMs, [&] { return rooms.Seen().Refusal == MCMcoRooms::ThreeAccountsText; }));
    CHECK_EQ(mco.Asked("create"), size_t{0});

    mco.Unreachable = true;
    rooms.SignIn(std::string(MCFakeMcoService::Email), std::string(MCFakeMcoService::Password));
    REQUIRE(Within(HeardMs, [&] { return rooms.Seen().Refusal == MCMcoRooms::UnreachableText; }));
    CHECK(!rooms.Seen().Busy);

    // MCO's own words otherwise; a reply MCO's launcher couldn't read is MCO having changed.
    CHECK_EQ(MCMcoRooms::RefusalText({.Message = "That room is gone.", .Code = "room_not_found", .Status = 403}),
             std::string("That room is gone."));
    CHECK_EQ(MCMcoRooms::RefusalText({.Code = std::string(MCMcoApi::InvalidResponseCode)}),
             std::string(MCMcoRooms::ChangedText));
    CHECK_EQ(MCMcoRooms::RefusalText({.Status = 429}), std::string(MCMcoRooms::TooManyText));
    CHECK_EQ(MCMcoRooms::RefusalText({.Status = 503}), std::string(MCMcoRooms::UnreachableText));
}

TEST_CASE("mco rooms: an account signed in on another computer asks first, and moves here only when told")
{
    MCService mco;
    mco.ActiveElsewhere = true;
    const auto keys = std::make_shared<MCMemoryKeys>();
    MCMcoRooms rooms(TestSetup(mco, keys));

    rooms.SignIn(std::string(MCFakeMcoService::Email), std::string(MCFakeMcoService::Password));
    REQUIRE(Within(HeardMs, [&] { return rooms.Seen().Account == MCMcoAccount::OtherComputer; }));
    CHECK(!keys->Now().has_value());

    // CANCEL: signed out, nothing taken.
    rooms.TakeOver(false);
    REQUIRE(Within(HeardMs, [&] { return rooms.Seen().Account == MCMcoAccount::SignedOut; }));
    CHECK_EQ(mco.Asked("activate"), size_t{1});

    // SIGN IN HERE: activated taking it over.
    rooms.SignIn(std::string(MCFakeMcoService::Email), std::string(MCFakeMcoService::Password));
    REQUIRE(Within(HeardMs, [&] { return rooms.Seen().Account == MCMcoAccount::OtherComputer; }));
    rooms.TakeOver(true);
    REQUIRE(Within(HeardMs, [&] { return rooms.Seen().Account == MCMcoAccount::SignedIn; }));
    CHECK(mco.LastFields("activate")["take_over"] == "true");
    CHECK(keys->Now().has_value());
}

TEST_CASE("mco rooms: a later start resumes the kept sign-in, an account's through MCO and a guest's as it was; SIGN "
          "OUT forgets it")
{
    MCService mco;
    const auto keys = std::make_shared<MCMemoryKeys>();

    {
        MCMcoRooms first(TestSetup(mco, keys));
        REQUIRE(SignedInWithLobby(first));
    }

    {
        MCMcoRooms later(TestSetup(mco, keys));
        later.Resume();
        REQUIRE(Within(HeardMs, [&] { return later.Seen().Account == MCMcoAccount::SignedIn; }));
        CHECK_EQ(mco.Asked("login"), size_t{1});
        CHECK_EQ(mco.Asked("session"), size_t{1});
        CHECK_EQ(later.Seen().Username, std::string(MCFakeMcoService::AccountName));

        later.SignOut();
        REQUIRE(Within(HeardMs, [&] { return mco.Asked("logout") == 1; }));
        REQUIRE(Within(HeardMs, [&] { return !keys->Now().has_value(); }));
        CHECK_EQ(later.Seen().Account, MCMcoAccount::SignedOut);
    }

    // A guest's profile: kept with its own client id and peer token, back at the next start without asking MCO.
    {
        MCMcoRooms guest(TestSetup(mco, keys));
        guest.OpenLobby();
        guest.PlayAsGuest("HAWKEYE");
        REQUIRE(Within(HeardMs, [&] { return guest.Seen().Account == MCMcoAccount::Guest && guest.Seen().Listed; }));
        const std::optional<MCMcoKept> kept = keys->Now();
        REQUIRE(kept.has_value());
        CHECK(kept->AccountToken.empty());
        CHECK_EQ(kept->Username, std::string("HAWKEYE"));
        CHECK(MCMcoApi::IsHex(kept->ClientId, MCMcoApi::ClientIdDigits));
    }

    const size_t asked = mco.Actions().size();
    MCMcoRooms again(TestSetup(mco, keys));
    again.Resume();
    REQUIRE(Within(HeardMs, [&] { return again.Seen().Account == MCMcoAccount::Guest; }));
    CHECK_EQ(again.Seen().Username, std::string("HAWKEYE"));
    CHECK_EQ(mco.Actions().size(), asked);

    // A name MCO wouldn't take is said, and nothing asked.
    MCMcoRooms named(TestSetup(mco, std::make_shared<MCMemoryKeys>()));
    named.PlayAsGuest(std::string(MCMcoApi::NameMost + 1, 'X'));
    REQUIRE(Within(HeardMs, [&] { return !named.Seen().Refusal.empty(); }));
    CHECK_EQ(named.Seen().Account, MCMcoAccount::SignedOut);
}

TEST_CASE(
    "mco rooms: an offensive name never goes out as MCO's guest: one kept by an earlier version is Player, and one "
    "asked for is refused")
{
    const std::string refused = MCRefusedNames::Slurs(1).front();
    MCService mco;
    const auto keys = std::make_shared<MCMemoryKeys>();

    {
        MCMcoRooms first(TestSetup(mco, keys));
        first.OpenLobby("HAWKEYE");
        REQUIRE(Within(HeardMs, [&] { return first.Seen().Account == MCMcoAccount::Guest; }));
    }

    REQUIRE(keys->Now().has_value());
    MCMcoKept earlier = *keys->Now();
    earlier.Username = refused;
    keys->Save(earlier);

    // Back as it was kept, then in the lobby: the same guest, as Player.
    MCMcoRooms again(TestSetup(mco, keys));
    const size_t registered = mco.Asked("register_peer");
    again.OpenLobby();
    REQUIRE(Within(HeardMs, [&] { return again.Seen().Account == MCMcoAccount::Guest && again.Seen().Listed; }));
    CHECK_EQ(again.Seen().Username, std::string(MCMcoRooms::GuestNameNone));
    CHECK_EQ(mco.LastFields("register_peer")["client_id"], earlier.ClientId);

    if (mco.Asked("register_peer") > registered)
    {
        CHECK_EQ(mco.LastFields("register_peer")["username"], std::string(MCMcoRooms::GuestNameNone));
    }

    // INTERNET's name, were it one: the guest is Player too.
    MCMcoRooms named(TestSetup(mco, std::make_shared<MCMemoryKeys>()));
    named.OpenLobby(refused);
    REQUIRE(Within(HeardMs, [&] { return named.Seen().Account == MCMcoAccount::Guest; }));
    CHECK_EQ(named.Seen().Username, std::string(MCMcoRooms::GuestNameNone));
    CHECK_EQ(mco.LastFields("register_peer")["username"], std::string(MCMcoRooms::GuestNameNone));

    // Asked for by itself: refused with the games screens' sentence, and nothing asked of MCO.
    MCMcoRooms asked(TestSetup(mco, std::make_shared<MCMemoryKeys>()));
    asked.PlayAsGuest(refused);
    REQUIRE(Within(HeardMs, [&] { return !asked.Seen().Refusal.empty(); }));
    CHECK_EQ(asked.Seen().Refusal, std::string("That player name isn't allowed."));
    CHECK_EQ(asked.Seen().Account, MCMcoAccount::SignedOut);
}

TEST_CASE("mco rooms: joining a room with an offensive name, and being told it's full, say GAME and its number")
{
    const std::string raw = std::format("{}'s room", MCRefusedNames::Slurs(1).front());
    const std::string shown = MCNameFilter::GameName(raw);
    const std::string roomId(MCMcoApi::ClientIdDigits, '1');
    MCService mco;
    MCService::MCRoom room = OthersRoom(roomId, raw);
    room.MaxPlayers = 1;
    mco.AddRoom(std::move(room));
    mco.AddPlayer(roomId, "BOB", true, true);
    MCMcoRooms rooms(TestSetup(mco, std::make_shared<MCMemoryKeys>()));
    rooms.OpenLobby("HAWKEYE");
    REQUIRE(Within(HeardMs, [&] { return rooms.Seen().Rooms.size() == 1; }));
    // The room itself keeps the name MCO knows it by.
    CHECK_EQ(rooms.Seen().Rooms.front().Name, raw);

    // Said as it's asked for (the refusal, the worker's, may be there already).
    rooms.Join(roomId, "");
    const MCMcoSeen seen = rooms.Seen();
    CHECK(
        (seen.Doing == std::vformat(MCMcoRooms::JoiningFormat, std::make_format_args(shown)) || !seen.Refusal.empty()));
    REQUIRE(Within(HeardMs, [&] { return !rooms.Seen().Refusal.empty(); }));
    CHECK_EQ(rooms.Seen().Refusal, std::vformat(MCMcoRooms::FullFormat, std::make_format_args(shown)));
}

/// <summary>
/// Port-only (Redux HD; review WIP 15, MCO 4): a kept sign-in MCO can't take for a moment (unreachable, too busy) is
/// kept and tried again once its wait has passed, so the run's MCO isn't lost to one failed resume; one MCO says has
/// ended is forgotten.
/// </summary>
TEST_CASE("mco rooms: a kept sign-in MCO doesn't take for a moment is kept and resumed later; one it says has ended is "
          "forgotten")
{
    MCService mco;
    const auto keys = std::make_shared<MCMemoryKeys>();

    {
        MCMcoRooms first(TestSetup(mco, keys));
        REQUIRE(SignedInWithLobby(first));
    }

    // MCO unreachable at the start, then too busy: the sign-in kept through both.
    mco.Unreachable = true;
    MCMcoRooms later(TestSetup(mco, keys));
    later.Resume();
    REQUIRE(Within(HeardMs, [&] { return later.Seen().Refusal == MCMcoRooms::UnreachableText; }));
    CHECK(keys->Now().has_value());
    mco.Unreachable = false;
    mco.SessionBusy = true;
    const size_t busy = mco.Asked("session");
    REQUIRE(Within(HeardMs,
                   [&]
                   {
                       later.OpenLobby("HAWKEYE");
                       std::this_thread::sleep_for(PollMost);
                       return mco.Asked("session") > busy;
                   }));
    REQUIRE(keys->Now().has_value());
    CHECK(!keys->Now()->AccountToken.empty());

    // MCO answering again: the next ask once due resumes the account, never a guest in its place.
    mco.SessionBusy = false;
    REQUIRE(Within(HeardMs,
                   [&]
                   {
                       later.OpenLobby("HAWKEYE");
                       std::this_thread::sleep_for(PollMost);
                       return later.Seen().Account == MCMcoAccount::SignedIn;
                   }));
    CHECK_EQ(later.Seen().Username, std::string(MCFakeMcoService::AccountName));
    REQUIRE(Within(HeardMs, [&] { return later.Seen().Listed; }));

    // A sign-in MCO says has ended (its token no longer good): forgotten.
    const auto ended = std::make_shared<MCMemoryKeys>();
    REQUIRE(ended->Save({.ClientId = std::string(MCMcoApi::ClientIdDigits, 'c'),
                         .AccountToken = std::string(MCMcoApi::TokenDigits, 'd'),
                         .Username = std::string(MCFakeMcoService::AccountName)}));
    MCMcoRooms stale(TestSetup(mco, ended));
    stale.Resume();
    REQUIRE(Within(HeardMs, [&] { return !ended->Now().has_value(); }));
    CHECK_EQ(stale.Seen().Account, MCMcoAccount::SignedOut);
}

TEST_CASE("mco rooms: a room on other game data is refused; a joined room's players are polled, and its host leaving "
          "closes it with a sentence naming them")
{
    MCService mco;
    const std::string roomId(32, '1');
    const std::string otherId(32, '2');
    mco.AddRoom(OthersRoom(roomId, "Solaris Night"));
    mco.AddRoom(OthersRoom(otherId, "Other data", OtherContent));
    mco.AddPlayer(roomId, "BOB", true, true);
    MCMcoRooms rooms(TestSetup(mco, std::make_shared<MCMemoryKeys>()));
    REQUIRE(SignedInWithLobby(rooms));
    REQUIRE(Within(HeardMs, [&] { return rooms.Seen().Rooms.size() == 2; }));

    rooms.Join(otherId, "");
    REQUIRE(Within(HeardMs, [&] { return !rooms.Seen().Refusal.empty(); }));
    CHECK_EQ(rooms.Seen().Refusal, std::string(MCMcoRooms::OtherDataText));
    CHECK(!rooms.Seen().Room.has_value());

    rooms.Join(roomId, "");
    REQUIRE(Within(HeardMs, [&] { return rooms.Seen().Room && rooms.Seen().Room->Players.size() == 2; }));
    MCMcoRoomSeen room = *rooms.Seen().Room;
    CHECK_EQ(room.Name, std::string("Solaris Night"));
    CHECK_EQ(room.Host, std::string("BOB"));
    CHECK(!room.Hosting);
    // Redux HD's player is READY throughout, as MCO's launcher is by default.
    CHECK(mco.LastFields("register_peer")["is_ready"] == "1");
    CHECK(mco.LastFields("register_peer")["engine_content"] == Content);

    mco.HostLeaves(roomId);
    REQUIRE(Within(HeardMs, [&] { return !rooms.Seen().Left.empty(); }));
    CHECK_EQ(rooms.Seen().Left, std::string("BOB left. The room has closed."));
    CHECK(!rooms.Seen().Room.has_value());
    rooms.ClearLeft();
    REQUIRE(Within(HeardMs, [&] { return rooms.Seen().Left.empty(); }));
}

TEST_CASE("mco rooms: INTERNET's lobby plays as MCO's guest under its player name with no sign-in, the same guest each "
          "start, and a new name is the guest's")
{
    MCService mco;
    const std::string roomId(32, '1');
    mco.AddRoom(OthersRoom(roomId, "Solaris Night"));
    mco.AddPlayer(roomId, "BOB", true, true);
    const auto keys = std::make_shared<MCMemoryKeys>();
    std::string clientId;

    {
        MCMcoRooms rooms(TestSetup(mco, keys));
        rooms.OpenLobby("HAWKEYE");
        REQUIRE(Within(HeardMs, [&] { return rooms.Seen().Rooms.size() == 1; }));
        CHECK(rooms.Seen().Account == MCMcoAccount::Guest);
        CHECK_EQ(rooms.Seen().Username, std::string("HAWKEYE"));
        REQUIRE(keys->Now().has_value());
        CHECK(keys->Now()->AccountToken.empty());
        CHECK_EQ(keys->Now()->Username, std::string("HAWKEYE"));
        clientId = keys->Now()->ClientId;
        CHECK_EQ(mco.LastFields("register_peer")["username"], std::string("HAWKEYE"));

        // A name typed in INTERNET before JOIN GAME is the guest's in the room, and kept.
        rooms.Join(roomId, "", "MAVERICK");
        REQUIRE(Within(HeardMs, [&] { return rooms.Seen().Room.has_value(); }));
        CHECK_EQ(mco.LastFields("register_peer")["username"], std::string("MAVERICK"));
        CHECK_EQ(keys->Now()->Username, std::string("MAVERICK"));
        rooms.Leave();
        REQUIRE(Within(HeardMs, [&] { return !rooms.Seen().Room.has_value(); }));
    }

    // The next start: the same guest, under the name INTERNET has now.
    MCMcoRooms again(TestSetup(mco, keys));
    again.OpenLobby("GOOSE");
    REQUIRE(Within(HeardMs, [&] { return again.Seen().Username == "GOOSE" && again.Seen().Rooms.size() == 1; }));
    CHECK_EQ(keys->Now()->ClientId, clientId);
    CHECK_EQ(mco.LastFields("register_peer")["client_id"], clientId);

    // A name MCO won't take: the guest is "Player", as MCO's launcher names its new guests.
    MCMcoRooms unnamed(TestSetup(mco, std::make_shared<MCMemoryKeys>()));
    unnamed.OpenLobby(" ");
    REQUIRE(Within(HeardMs, [&] { return unnamed.Seen().Account == MCMcoAccount::Guest; }));
    CHECK_EQ(unnamed.Seen().Username, std::string(MCMcoRooms::GuestNameNone));
}

namespace
{
    /// <summary>Port-only (Redux HD): how a full match's room is hosted: the host's HD build, and the result.</summary>
    struct MCHostedAs
    {
        std::string HdBuild;
        std::string Engine = std::string(MCMcoApi::ReduxEngine);
        std::string Build = std::string(MCFakeMcoService::StockBuild);
    };

    /// <summary>
    /// A room hosted <paramref name="as"/> says, a guest READY, the host's START, both games through the relay, the
    /// match played and closed, then LEAVE: the room named as hosted at each step.
    /// </summary>
    void PlayFullMatch(const MCHostedAs& as)
    {
        MCService mco;
        mco.LatencyReporting = true;
        MCFakeMcoRelay::MCRelay relay;
        REQUIRE(relay.Port() != 0);
        const MCFakeMcoRelay::MCAnsweringGame hostGame;
        const auto port = [&] { return hostGame.Port(); };
        MCMcoSetup hostSetup = TestSetup(mco, std::make_shared<MCMemoryKeys>(), relay, Content, port);
        hostSetup.HdBuild = as.HdBuild;
        MCMcoRooms host(std::move(hostSetup));
        MCMcoRooms guest(TestSetup(mco, std::make_shared<MCMemoryKeys>(), relay));

        REQUIRE(SignedInWithLobby(host));
        host.Host("Night Raid", 4, "");
        REQUIRE(Within(HeardMs, [&] { return host.Seen().Room.has_value(); }));
        CHECK(host.Seen().Room->Hosting);
        CHECK_EQ(mco.LastFields("register_peer")["engine"], as.Engine);
        CHECK_EQ(mco.LastFields("register_peer")["engine_build"], as.Build);
        // One player alone can't START.
        CHECK(!MCMcoRooms::Startable(*host.Seen().Room));

        guest.OpenLobby();
        guest.PlayAsGuest("SHINOBI");
        REQUIRE(Within(HeardMs, [&] { return guest.Seen().Rooms.size() == 1; }));
        guest.Join(guest.Seen().Rooms[0].RoomId, "");
        REQUIRE(Within(HeardMs, [&] { return host.Seen().Room && host.Seen().Room->Players.size() == 2; }));
        REQUIRE(MCMcoRooms::Startable(*host.Seen().Room));

        // The guest joined the room as it's hosted.
        CHECK_EQ(mco.LastFieldsFrom("register_peer", "SHINOBI")["engine"], as.Engine);
        CHECK_EQ(mco.LastFieldsFrom("register_peer", "SHINOBI")["engine_build"], as.Build);

        host.Start();
        REQUIRE(Within(HeardMs, [&] { return host.Seen().Match == MCMcoMatchStage::Playing; }));
        CHECK_EQ(mco.LastFields("create_session")["engine"], as.Engine);
        CHECK_EQ(mco.LastFields("create_session")["engine_build"], as.Build);
        const MCMcoSeen hosting = host.Seen();
        CHECK_EQ(hosting.GamePort, hostGame.Port());
        CHECK(hosting.SessionName.starts_with("MCO "));
        CHECK_EQ(hosting.Capacity, 2);
        CHECK_EQ(hosting.MatchName, std::string(MCFakeMcoService::AccountName));
        CHECK_EQ(mco.Asked("publish_ready"), size_t{1});

        // The guest hears the start: its bridge listens for its game.
        REQUIRE(Within(HeardMs, [&] { return guest.Seen().Match == MCMcoMatchStage::JoinGame; }));
        const uint16_t guestPort = guest.Seen().GamePort;
        CHECK(guestPort != 0);
        CHECK_EQ(guest.Seen().MatchName, std::string("SHINOBI"));

        // The guest's game asks for the session at its bridge: the host's game answers through the relay.
        MCSocketTransport sockets;
        const MCSocket::Handle guestGame = sockets.OpenUdpOn(MCSocket::LoopbackIp, 0);
        const MCSocket::Address bridge{MCSocket::LoopbackIp, guestPort};
        sockets.SendTo(guestGame, bridge, MCMcoRelay::Query(TestGame));
        std::array<uint8_t, MCMcoRelay::DatagramMost> datagram{};
        MCSocket::Address from;
        int size = 0;
        REQUIRE(Within(HeardMs, [&] { return (size = sockets.ReceiveFrom(guestGame, datagram, from)) > 0; }));
        CHECK(MCMcoRelay::IsAnswer(std::span(datagram).first(static_cast<size_t>(size))));
        CHECK_EQ(MCMcoRelay::AnswerPort(std::span(datagram).first(static_cast<size_t>(size))), guestPort);
        sockets.Close(guestGame);
        CHECK(relay.Hellos().size() >= 4);

        guest.GameInMatch();
        REQUIRE(Within(HeardMs, [&] { return guest.Seen().Match == MCMcoMatchStage::Playing; }));
        // Each polls its room saying its game is in the match, as MCO's launcher does (or the room drops the player).
        CHECK(Within(HeardMs,
                     [&] { return mco.LastFieldsFrom("room_poll", "SHINOBI")["redux_process_running"] == "1"; }));
        CHECK(Within(HeardMs,
                     [&]
                     {
                         return mco.LastFieldsFrom("room_poll",
                                                   MCFakeMcoService::AccountName)["redux_process_running"] == "1";
                     }));
        CHECK(!mco.LastFieldsFrom("room_poll", "SHINOBI")["redux_process_session"].empty());
        // Port-only (Redux HD): MCO asked for the players' pings: each tells its round trip to the relay, its game in.
        REQUIRE(Within(HeardMs, [&] { return mco.Pings("SHINOBI").size() == 1; }));
        REQUIRE(Within(HeardMs, [&] { return mco.Pings(MCFakeMcoService::AccountName).size() == 1; }));
        CHECK(std::stod(mco.Pings("SHINOBI")[0]) > 0.0);
        // More polls with the games in the match tell no more.
        const size_t polls = mco.Asked("room_poll");
        REQUIRE(Within(HeardMs, [&] { return mco.Asked("room_poll") >= polls + 4; }));
        CHECK_EQ(mco.Pings("SHINOBI").size(), size_t{1});
        CHECK_EQ(mco.Pings(MCFakeMcoService::AccountName).size(), size_t{1});

        // The match over: each back in the room, the host's closed as played (with the room's engine).
        guest.GameEnded();
        host.GameEnded();
        REQUIRE(Within(HeardMs, [&] { return host.Seen().Match == MCMcoMatchStage::None; }));
        REQUIRE(Within(HeardMs, [&] { return guest.Seen().Match == MCMcoMatchStage::None; }));
        REQUIRE(Within(HeardMs, [&] { return mco.Closed().size() == 1; }));
        CHECK_EQ(mco.Closed()[0].second, as.Build);
        CHECK(host.Seen().Room.has_value());
        CHECK_EQ(mco.LastFields("close_session")["engine"], as.Engine);
        CHECK(!mco.LastFields("close_session").contains("session_interrupted"));
        CHECK(guest.Seen().Room.has_value());
        // The match isn't played again while its signal stays.
        std::this_thread::sleep_for(PollMost * 4);
        CHECK_EQ(guest.Seen().Match, MCMcoMatchStage::None);

        // LEAVE: the guest is back in the lobby; the host's leaving closes the room.
        guest.Leave();
        REQUIRE(Within(HeardMs, [&] { return !guest.Seen().Room.has_value(); }));
        host.Leave();
        REQUIRE(Within(HeardMs, [&] { return !host.Seen().Room.has_value(); }));
    }
}

TEST_CASE("mco rooms: the host's START with every guest READY carries the match: the host's game hosts on its port, "
          "the host's bridge opens, and the guest's game is answered through the relay; the match closes played")
{
    PlayFullMatch({});
}

TEST_CASE("mco rooms: a game hosts as an HD room on its own build, though MCO approves no HD build; the guest joins, "
          "and the match is started and closed as an HD room")
{
    PlayFullMatch({.HdBuild = std::string(NewerHd),
                   .Engine = std::string(MCMcoApi::ReduxHdEngine),
                   .Build = std::string(NewerHd)});
}

TEST_CASE("mco rooms: the lobby lists the HD rooms MCO's own client hosts, whatever their build, and joins one as an "
          "HD room")
{
    MCService mco;
    const std::string roomId(32, '1');
    MCService::MCRoom hd = OthersRoom(roomId, "Clan Field Base");
    hd.Engine = std::string(MCMcoApi::ReduxHdEngine);
    hd.Build = "hd-0.9.0.2891";
    mco.AddRoom(std::move(hd));
    mco.AddPlayer(roomId, "BOB", true, true);
    // Beside it, the ordinary rooms as before: the stock build's listed, another build's and the original game's not.
    mco.AddRoom(OthersRoom(std::string(32, '2'), "Solaris Night"));
    mco.AddRoom(
        {.RoomId = std::string(32, '3'), .Name = "Old build", .Build = "official-0.2.1.50", .Content = Content});
    MCService::MCRoom gold = OthersRoom(std::string(32, '4'), "Gold game");
    gold.Engine = "gold";
    mco.AddRoom(std::move(gold));
    MCMcoRooms rooms(TestSetup(mco, std::make_shared<MCMemoryKeys>()));

    REQUIRE(SignedInWithLobby(rooms));
    std::vector<std::string> listed;

    for (const auto& room : rooms.Seen().Rooms)
    {
        listed.push_back(room.Name);
    }

    std::ranges::sort(listed);
    const std::vector<std::string> shown{"Clan Field Base", "Solaris Night"};
    CHECK(listed == shown);

    rooms.Join(roomId, "");
    REQUIRE(Within(HeardMs, [&] { return rooms.Seen().Room.has_value(); }));
    CHECK_EQ(mco.LastFields("register_peer")["engine"], std::string(MCMcoApi::ReduxHdEngine));
    CHECK_EQ(mco.LastFields("register_peer")["engine_build"], std::string("hd-0.9.0.2891"));
}

TEST_CASE("mco rooms: a match the host's game couldn't host is called off, and the room stays")
{
    MCService mco;
    MCFakeMcoRelay::MCRelay relay;
    // A port nothing answers on: the game never hosts.
    MCMcoRooms host(TestSetup(mco, std::make_shared<MCMemoryKeys>(), relay, Content, [] { return uint16_t{1}; }));
    REQUIRE(SignedInWithLobby(host));
    host.Host("Night Raid", 2, "secret");
    REQUIRE(Within(HeardMs, [&] { return host.Seen().Room.has_value(); }));
    CHECK(mco.LastFields("register_peer")["password"] == "secret");
    mco.AddPlayer(mco.RoomIds().at(0), "BOB", true);
    REQUIRE(Within(HeardMs, [&] { return host.Seen().Room->Players.size() == 2; }));

    host.Start();
    REQUIRE(Within(HeardMs, [&] { return host.Seen().Match == MCMcoMatchStage::HostGame; }));
    host.GameFailed();
    REQUIRE(Within(HeardMs, [&] { return host.Seen().Match == MCMcoMatchStage::None; }));
    CHECK_EQ(host.Seen().Refusal, std::string(MCMcoRooms::NoMatchText));
    REQUIRE(Within(HeardMs, [&] { return mco.Closed().size() == 1; }));
    CHECK(mco.Closed()[0].second.empty());
    CHECK(!mco.LastFields("close_session").contains("session_interrupted"));
    CHECK(host.Seen().Room.has_value());
}

namespace
{
    /// <summary>The room's chat as INTERNET shows it: "BOB: gl hf", or MCO's own line.</summary>
    std::vector<std::string> ChatOf(const MCMcoSeen& seen)
    {
        std::vector<std::string> lines;

        if (seen.Room)
        {
            for (const MCMcoChatLine& line : seen.Room->Chat)
            {
                lines.push_back(line.Name.empty() ? line.Text : std::format("{}: {}", line.Name, line.Text));
            }
        }

        return lines;
    }

    bool Has(const std::vector<std::string>& lines, std::string_view line)
    {
        return std::ranges::find(lines, line) != lines.end();
    }
}

TEST_CASE("mco rooms: a joined room's chat: what was said before joining, the player's own line at once and MCO's copy "
          "in its place, others' lines, MCO's own sentences, and a refused line saying why")
{
    MCService mco;
    const std::string roomId(32, '1');
    mco.AddRoom(OthersRoom(roomId, "Solaris Night"));
    mco.AddPlayer(roomId, "BOB", true, true);
    mco.Say(roomId, "BOB", "gl hf");
    MCMcoRooms rooms(TestSetup(mco, std::make_shared<MCMemoryKeys>()));
    rooms.OpenLobby("HAWKEYE");
    REQUIRE(Within(HeardMs, [&] { return rooms.Seen().Rooms.size() == 1; }));

    // Before joining, the room's history: as MCO's launcher's room window, the room's last lines.
    rooms.Join(roomId, "");
    REQUIRE(Within(HeardMs, [&] { return Has(ChatOf(rooms.Seen()), "HAWKEYE joined the room."); }));
    CHECK((ChatOf(rooms.Seen()) == std::vector<std::string>{"BOB: gl hf", "HAWKEYE joined the room."}));

    // The player's own line: shown at once, then MCO's copy in its place (once, with MCO's id).
    rooms.Say("  ready when you are  ");
    CHECK(Has(ChatOf(rooms.Seen()), "HAWKEYE: ready when you are"));
    REQUIRE(Within(HeardMs, [&] { return rooms.Seen().Room->Chat.back().Id != 0; }));
    CHECK_EQ(std::ranges::count(ChatOf(rooms.Seen()), std::string("HAWKEYE: ready when you are")), 1);
    const std::vector<Json> said = mco.MessagesIn(roomId);
    REQUIRE(!said.empty());
    CHECK_EQ(said.back()["message"].get<std::string>(), std::string("ready when you are"));
    CHECK_EQ(mco.LastFields("send_message")["rich_text_version"], std::string("1"));
    // A blank line isn't sent.
    rooms.Say("   ");
    CHECK_EQ(mco.Asked("send_message"), size_t{1});

    // Others' lines, a GIF as what it was, and MCO's own sentences.
    mco.Say(roomId, "BOB", "launching in 10");
    mco.AddLine(roomId, {{"username", "BOB"}, {"message", ""}, {"type", "gif"}});
    mco.AddPlayer(roomId, "CLANNER", true);
    mco.AddLine(roomId, {{"sender_client_id", ""},
                         {"username", "System"},
                         {"message", ""},
                         {"room_event", "joined"},
                         {"event_player", "CLANNER"}});
    REQUIRE(Within(HeardMs, [&] { return Has(ChatOf(rooms.Seen()), "CLANNER joined the room."); }));
    const std::vector<std::string> chat = ChatOf(rooms.Seen());
    CHECK(Has(chat, "BOB: launching in 10"));
    CHECK(Has(chat, "BOB sent a GIF."));

    // A line MCO refuses gives way to MCO's sentence.
    mco.ChatRefused = true;
    rooms.Say("can anyone hear me");
    REQUIRE(Within(HeardMs, [&] { return Has(ChatOf(rooms.Seen()), "You can't chat in this room."); }));
    CHECK(!Has(ChatOf(rooms.Seen()), "HAWKEYE: can anyone hear me"));
}

/// <summary>The stale removals a test answers with in a row.</summary>
constexpr int32_t StaleAnswers = 3;

TEST_CASE("mco rooms: a line MCO takes back leaves the room's chat, and a copy of it coming with or after the taking "
          "back never shows; a removal while MCO still seats the player in the room is ignored")
{
    MCService mco;
    const std::string roomId(32, '1');
    mco.AddRoom(OthersRoom(roomId, "Solaris Night"));
    mco.AddPlayer(roomId, "BOB", true, true);
    mco.Say(roomId, "BOB", "gl hf");
    MCMcoRooms rooms(TestSetup(mco, std::make_shared<MCMemoryKeys>()));
    rooms.OpenLobby("HAWKEYE");
    REQUIRE(Within(HeardMs, [&] { return rooms.Seen().Rooms.size() == 1; }));
    rooms.Join(roomId, "");
    REQUIRE(Within(HeardMs, [&] { return Has(ChatOf(rooms.Seen()), "HAWKEYE joined the room."); }));
    CHECK_EQ(mco.LastFields("room_poll")["chat_deletion_protocol"], std::string("2"));

    // Shown, then taken back (its sayer's or a moderator's): gone from the chat.
    mco.Say(roomId, "BOB", "rude words");
    REQUIRE(Within(HeardMs, [&] { return Has(ChatOf(rooms.Seen()), "BOB: rude words"); }));
    mco.Unsay(roomId, mco.MessagesIn(roomId).back()["id"].get<int64_t>());
    REQUIRE(Within(HeardMs, [&] { return !Has(ChatOf(rooms.Seen()), "BOB: rude words"); }));
    CHECK(Has(ChatOf(rooms.Seen()), "BOB: gl hf"));

    // Taken back before its copy came, the copy in a later answer that no longer says so: never shown.
    const size_t polls = mco.Asked("room_poll");
    mco.Unsay(roomId, mco.NextMessageId());
    REQUIRE(Within(HeardMs, [&] { return mco.Asked("room_poll") >= polls + 2; }));
    mco.ForgetUnsaid(roomId);
    mco.Say(roomId, "BOB", "more rude words", true);
    mco.Say(roomId, "BOB", "sorry");
    REQUIRE(Within(HeardMs, [&] { return Has(ChatOf(rooms.Seen()), "BOB: sorry"); }));
    CHECK(!Has(ChatOf(rooms.Seen()), "BOB: more rude words"));

    // The player's own line taken back before MCO's copy came (MCO sends no copy of a line taken back): its place,
    // shown at once with the id send_message gave it, goes too.
    mco.PollsFailing = true;
    rooms.Say("delete me");
    REQUIRE(Within(HeardMs,
                   [&]
                   {
                       const std::vector<MCMcoChatLine> chat = rooms.Seen().Room->Chat;
                       return std::ranges::any_of(chat, [](const MCMcoChatLine& line)
                                                  { return line.Id != 0 && line.Text == "delete me"; });
                   }));
    mco.Unsay(roomId, mco.MessagesIn(roomId).back()["id"].get<int64_t>());
    mco.PollsFailing = false;
    REQUIRE(Within(HeardMs, [&] { return !Has(ChatOf(rooms.Seen()), "HAWKEYE: delete me"); }));

    // A removal whose own registration still names the room: stale, its answer (no players) set aside whole, as MCO's
    // launcher 4.0.6.9 does: the room and its players stay through several.
    const size_t players = rooms.Seen().Room->Players.size();
    mco.RemoveStale("HAWKEYE", StaleAnswers);
    bool kept = true;
    REQUIRE(Within(HeardMs,
                   [&]
                   {
                       const MCMcoSeen seen = rooms.Seen();
                       kept = kept && seen.Room.has_value() && seen.Room->Players.size() == players;
                       return mco.StaleRemovalsLeft() == 0;
                   }));
    CHECK(kept);
    std::this_thread::sleep_for(PollMost * 2);
    CHECK(rooms.Seen().Room.has_value());
}

/// <summary>
/// A room's line with a NUL in it (JSON's \u0000, should MCO pass one through) shows with it replaced: its line is made
/// (Printable) as the poll's answer is read, away from the lock the screens read MCO through.
/// </summary>
TEST_CASE("mco rooms: a joined room's line with a NUL in it shows with the NUL replaced")
{
    using namespace std::string_literals;
    MCService mco;
    const std::string roomId(32, '1');
    mco.AddRoom(OthersRoom(roomId, "Solaris Night"));
    mco.AddPlayer(roomId, "BOB", true, true);
    MCMcoRooms rooms(TestSetup(mco, std::make_shared<MCMemoryKeys>()));
    rooms.OpenLobby("HAWKEYE");
    REQUIRE(Within(HeardMs, [&] { return rooms.Seen().Rooms.size() == 1; }));
    rooms.Join(roomId, "");
    REQUIRE(Within(HeardMs, [&] { return Has(ChatOf(rooms.Seen()), "HAWKEYE joined the room."); }));

    mco.Say(roomId, "BOB", "gl\0hf"s);
    REQUIRE(Within(HeardMs, [&] { return Has(ChatOf(rooms.Seen()), "BOB: gl?hf"); }));
}

TEST_CASE("mco rooms: a player removed from the room hears who removed them, and is back in the lobby")
{
    MCService mco;
    const std::string roomId(32, '1');
    mco.AddRoom(OthersRoom(roomId, "Solaris Night"));
    mco.AddPlayer(roomId, "BOB", true, true);
    MCMcoRooms rooms(TestSetup(mco, std::make_shared<MCMemoryKeys>()));
    rooms.OpenLobby("HAWKEYE");
    REQUIRE(Within(HeardMs, [&] { return rooms.Seen().Rooms.size() == 1; }));
    rooms.Join(roomId, "");
    REQUIRE(Within(HeardMs, [&] { return rooms.Seen().Room.has_value(); }));

    mco.Kick(roomId, "HAWKEYE", "BOB");
    REQUIRE(Within(HeardMs, [&] { return !rooms.Seen().Left.empty(); }));
    CHECK_EQ(rooms.Seen().Left, std::string("BOB removed you from the room."));
    CHECK(!rooms.Seen().Room.has_value());
    // The room's other players heard it in its chat.
    CHECK(Has(
        [&]
        {
            std::vector<std::string> events;

            for (const Json& line : mco.MessagesIn(roomId))
            {
                events.push_back(line.value("room_event", std::string()) + " " +
                                 line.value("event_player", std::string()));
            }

            return events;
        }(),
        "removed HAWKEYE"));

    // Removed without MCO saying by whom: the room's host is named.
    CHECK_EQ(MCMcoRooms::LeftText("kicked", "BOB", false), std::string("BOB removed you from the room."));
    CHECK_EQ(MCMcoRooms::LeftText("kicked", "", true), std::string("The host removed you from the room."));
}

// Port-only (Redux HD; SPEC-mco-hosting.md): an internet game on MCO too.

namespace
{
    /// <summary>The internet game the tests host on both: private, its code the room's password.</summary>
    MCMcoBoth SteelRain()
    {
        return {.Name = "Steel Rain", .MaxPlayers = 6, .Password = "K7QF", .GamePort = 28881};
    }

    /// <summary>The one room on the stand-in (the internet game's), once it's there.</summary>
    std::string OnlyRoom(const MCService& mco)
    {
        const std::vector<std::string> ids = mco.RoomIds();
        return ids.size() == 1 ? ids[0] : std::string();
    }
}

TEST_CASE("mco rooms: an internet game hosted on both is a room there, locked with its code, hosted under the name "
          "typed on INTERNET and described with its mission, with nothing of it on the screens")
{
    MCService mco;
    const auto keys = std::make_shared<MCMemoryKeys>();
    MCMcoRooms host(TestSetup(mco, keys));
    // The lobby opened with the computer's name (INTERNET's first), the game hosted under the one typed after.
    host.OpenLobby("ANN");
    REQUIRE(Within(HeardMs, [&] { return host.Seen().Listed; }));

    MCMcoBoth both = SteelRain();
    both.GuestName = "FALCON";
    host.HostBoth(std::move(both));
    REQUIRE(Within(HeardMs, [&] { return host.Seen().Room.has_value() && !OnlyRoom(mco).empty(); }));
    const MCMcoSeen hosting = host.Seen();
    CHECK(hosting.Room->Both);
    CHECK(hosting.Room->Hosting);
    CHECK(!hosting.Busy);
    CHECK(hosting.Refusal.empty());
    CHECK(!hosting.ClientId.empty());
    std::map<std::string, std::string> asked = mco.LastFields("register_peer");
    CHECK_EQ(asked["is_host"], std::string("1"));
    CHECK_EQ(asked["password"], std::string("K7QF"));
    CHECK_EQ(asked["room"], std::string("Steel Rain"));
    CHECK_EQ(asked["username"], std::string("FALCON"));
    CHECK_EQ(host.Seen().Username, std::string("FALCON"));
    REQUIRE(keys->Load().has_value());
    CHECK_EQ(keys->Load()->Username, std::string("FALCON"));
    const std::string roomId = OnlyRoom(mco);
    REQUIRE(Within(HeardMs, [&] { return host.Seen().Room->RoomId == roomId; }));

    // The mission picked is the room's description; the same again isn't asked twice; fewer seats are told.
    host.Describe("Arena", 6);
    REQUIRE(Within(HeardMs, [&] { return mco.RoomOf(roomId)->Description == "Arena"; }));
    host.Describe("Arena", 6);
    host.Describe("Arena", 4);
    REQUIRE(Within(HeardMs, [&] { return mco.RoomOf(roomId)->MaxPlayers == 4; }));
    CHECK_EQ(mco.Asked("update_room"), size_t{2});
    CHECK_EQ(mco.LastFields("update_room")["new_name"], std::string("Steel Rain"));
    CHECK_EQ(mco.LastFields("update_room")["room_id"], roomId);
    CHECK(!mco.LastFields("update_room").contains("password"));

    host.Leave();
    REQUIRE(Within(HeardMs, [&] { return mco.RoomIds().empty(); }));
    // The room goes on MCO as it's asked; the host's own copy goes once the answer is back.
    REQUIRE(Within(HeardMs, [&] { return !host.Seen().Room.has_value(); }));
    CHECK(host.Seen().Left.empty());
}

/// <summary>
/// Port-only (Redux HD): the internet game's host never asks MCO to take its own seat out of its room, whoever names it
/// (a guest's word of its seat); another's seat is taken out as asked.
/// </summary>
TEST_CASE("mco rooms: an internet game's room never takes its host's own seat out")
{
    MCService mco;
    MCMcoRooms host(TestSetup(mco, std::make_shared<MCMemoryKeys>()));
    host.OpenLobby("ANN");
    REQUIRE(Within(HeardMs, [&] { return host.Seen().Listed; }));
    host.HostBoth(SteelRain());
    REQUIRE(Within(HeardMs, [&] { return host.Seen().Room.has_value() && !OnlyRoom(mco).empty(); }));
    const std::string roomId = OnlyRoom(mco);
    mco.AddPlayer(roomId, "CLANNER", false);
    const auto clannerSeat = [&]() -> std::string
    {
        const std::optional<MCMcoRoomSeen> room = host.Seen().Room;

        if (!room.has_value())
        {
            return {};
        }

        const auto seat = std::ranges::find(room->Players, "CLANNER", &MCMcoApi::MCRoomPlayer::Username);
        return seat != room->Players.end() ? seat->ClientId : std::string();
    };

    REQUIRE(Within(HeardMs, [&] { return !clannerSeat().empty(); }));
    const std::string clanner = clannerSeat();

    host.Kick(host.Seen().ClientId);
    host.Kick(clanner);
    REQUIRE(Within(HeardMs, [&] { return mco.Asked("kick_peer") > 0; }));
    CHECK_EQ(mco.Asked("kick_peer"), size_t{1});
    CHECK_EQ(mco.LastFields("kick_peer")["target_client_id"], clanner);
}

/// <summary>
/// Port-only (Redux HD; review's MCO 3): the lobby's revision changes only as its rooms do, so INTERNET's list isn't
/// made again at each of MCO's polls.
/// </summary>
TEST_CASE("mco rooms: an unchanged lobby leaves its revision as it was; a room more changes it")
{
    MCService mco;
    const std::string roomId(32, '1');
    mco.AddRoom(OthersRoom(roomId, "Solaris Night"));
    mco.AddPlayer(roomId, "BOB", true, true);
    MCMcoRooms rooms(TestSetup(mco, std::make_shared<MCMemoryKeys>()));
    rooms.OpenLobby("HAWKEYE");
    REQUIRE(Within(HeardMs, [&] { return rooms.Seen().Rooms.size() == 1; }));
    const uint64_t listed = rooms.LobbyRevision();
    const size_t polls = mco.Asked("lobby_poll");
    REQUIRE(Within(HeardMs, [&] { return mco.Asked("lobby_poll") >= polls + 3; }));
    CHECK_EQ(rooms.LobbyRevision(), listed);
    CHECK_EQ(rooms.Seen().LobbyRevision, listed);

    mco.AddRoom(OthersRoom(std::string(32, '2'), "Bunker"));
    REQUIRE(Within(HeardMs, [&] { return rooms.Seen().Rooms.size() == 2; }));
    CHECK(rooms.LobbyRevision() != listed);
    CHECK_EQ(rooms.ListedRooms().size(), size_t{2});
}

/// <summary>
/// Port-only (Redux HD; review WIP 15, MCO 6): the lobby's rooms are capped (MCMcoApi::RoomsKept) among MCO's Redux rooms
/// on its stock build, so one listed past as many rooms of other builds still shows.
/// </summary>
TEST_CASE("mco rooms: a Redux room MCO lists past the cap's worth of rooms on other builds still shows")
{
    constexpr std::string_view OtherBuild = "official-0.2.1.50";
    MCService mco;

    // The stand-in lists its rooms by id: the others' first, Solaris Night last.
    for (size_t room = 1; room <= MCMcoApi::RoomsKept; room++)
    {
        mco.AddRoom({.RoomId = std::format("{:032x}", room),
                     .Name = std::format("Old build {}", room),
                     .Build = std::string(OtherBuild),
                     .Content = Content});
    }

    const std::string solaris(MCMcoApi::ClientIdDigits, 'f');
    mco.AddRoom(OthersRoom(solaris, "Solaris Night"));
    mco.AddPlayer(solaris, "BOB", true, true);
    MCMcoRooms rooms(TestSetup(mco, std::make_shared<MCMemoryKeys>()));
    rooms.OpenLobby("HAWKEYE");
    REQUIRE(Within(HeardMs, [&] { return rooms.Seen().Listed; }));
    const std::vector<MCMcoApi::MCRoom> listed = rooms.ListedRooms();
    REQUIRE_EQ(listed.size(), size_t{1});
    CHECK_EQ(listed[0].RoomId, solaris);
}

/// <summary>
/// Port-only (Redux HD; review WIP 15, MCO 5): a stock build MCO fails to say is asked again at its own retry times,
/// further apart each time, not at each lobby poll; once said, it's kept.
/// </summary>
TEST_CASE("mco rooms: the stock build MCO fails to say is asked again further apart, not at each lobby poll")
{
    constexpr size_t Polls = 20;
    // At each poll the build would be asked twenty times; doubling from the polls' cadence, about five.
    constexpr size_t BackedOffMost = 8;
    MCService mco;
    mco.StockFailing = true;
    MCMcoRooms rooms(TestSetup(mco, std::make_shared<MCMemoryKeys>()));
    rooms.OpenLobby("HAWKEYE");
    REQUIRE(Within(HeardMs, [&] { return rooms.Seen().Listed; }));
    const size_t polls = mco.Asked("lobby_poll");
    REQUIRE(Within(HeardMs, [&] { return mco.Asked("lobby_poll") >= polls + Polls; }));
    CHECK(mco.Asked("redux_stock_status") >= 2);
    CHECK(mco.Asked("redux_stock_status") <= BackedOffMost);

    mco.StockFailing = false;
    const size_t asked = mco.Asked("redux_stock_status");
    REQUIRE(Within(HeardMs, [&] { return mco.Asked("redux_stock_status") == asked + 1; }));
    const size_t answered = mco.Asked("lobby_poll");
    REQUIRE(Within(HeardMs, [&] { return mco.Asked("lobby_poll") >= answered + Polls; }));
    CHECK_EQ(mco.Asked("redux_stock_status"), asked + 1);
}

/// <summary>
/// Review #17: a guest whose every try at its host's match fails (the relay unreachable) is told it couldn't connect,
/// never left reading that it waits for the host to start; the host's next START is tried afresh.
/// </summary>
TEST_CASE("mco rooms: a guest whose every try at its host's match fails is told it couldn't connect, and tries the "
          "host's next match afresh")
{
    constexpr int Tries = 5;
    constexpr auto RetryEvery = std::chrono::milliseconds(20);
    MCService mco;
    const std::string roomId(32, '1');
    mco.AddRoom(OthersRoom(roomId, "Solaris Night"));
    mco.AddPlayer(roomId, "BOB", true, true);
    const auto dials = std::make_shared<std::atomic<int>>(0);
    MCMcoSetup setup = TestSetup(mco, std::make_shared<MCMemoryKeys>());
    setup.MatchRetryEvery = RetryEvery;
    setup.Dial = [dials](const MCMcoApi::MCMatch&) -> MCMcoBridge::MCDial
    {
        return [dials]() -> std::expected<std::unique_ptr<MCMcoBridge::MCStream>, std::string>
        {
            (*dials)++;
            return std::unexpected(std::string("the stand-in relay can't be reached"));
        };
    };

    MCMcoRooms guest(std::move(setup));
    guest.OpenLobby("HAWKEYE");
    REQUIRE(Within(HeardMs, [&] { return guest.Seen().Rooms.size() == 1; }));
    guest.Join(roomId, "");
    REQUIRE(Within(HeardMs, [&] { return guest.Seen().Room.has_value(); }));

    mco.StartMatch(roomId);
    REQUIRE(Within(HeardMs, [&] { return guest.Seen().Refusal == MCMcoRooms::NoMatchText; }));
    CHECK_EQ(dials->load(), Tries);
    CHECK_EQ(guest.Seen().Match, MCMcoMatchStage::None);
    std::this_thread::sleep_for(RetryEvery * 4);
    CHECK_EQ(dials->load(), Tries);

    // The host's next START: tried afresh, its last refusal gone as it is.
    mco.StartMatch(roomId);
    REQUIRE(Within(HeardMs, [&] { return dials->load() > Tries; }));
    REQUIRE(Within(HeardMs, [&] { return dials->load() == 2 * Tries; }));
    REQUIRE(Within(HeardMs, [&] { return guest.Seen().Refusal == MCMcoRooms::NoMatchText; }));
}

/// <summary>
/// Port-only (Redux HD; review WIP 15, MCO 3): a guest's failed tries at one of its host's matches are that match's: the
/// host STARTing again mid-way, the new match has all its own tries before it's said the guest couldn't connect.
/// </summary>
TEST_CASE("mco rooms: a guest's failed tries at its host's match don't carry over into the host's next START")
{
    constexpr int Tries = 5;
    constexpr int FailedFirst = 2;
    constexpr auto RetryEvery = std::chrono::milliseconds(20);
    MCService mco;
    const std::string roomId(32, '1');
    mco.AddRoom(OthersRoom(roomId, "Solaris Night"));
    mco.AddPlayer(roomId, "BOB", true, true);
    const auto dials = std::make_shared<std::atomic<int>>(0);
    MCMcoSetup setup = TestSetup(mco, std::make_shared<MCMemoryKeys>());
    setup.MatchRetryEvery = RetryEvery;
    // The relay unreachable throughout; the host STARTs again as the guest's second try fails.
    setup.Dial = [dials, &mco, roomId](const MCMcoApi::MCMatch&) -> MCMcoBridge::MCDial
    {
        return [dials, &mco, roomId]() -> std::expected<std::unique_ptr<MCMcoBridge::MCStream>, std::string>
        {
            if (++(*dials) == FailedFirst)
            {
                mco.StartMatch(roomId);
            }

            return std::unexpected(std::string("the stand-in relay can't be reached"));
        };
    };

    MCMcoRooms guest(std::move(setup));
    guest.OpenLobby("HAWKEYE");
    REQUIRE(Within(HeardMs, [&] { return guest.Seen().Rooms.size() == 1; }));
    guest.Join(roomId, "");
    REQUIRE(Within(HeardMs, [&] { return guest.Seen().Room.has_value(); }));

    mco.StartMatch(roomId);
    REQUIRE(Within(HeardMs, [&] { return guest.Seen().Refusal == MCMcoRooms::NoMatchText; }));
    CHECK_EQ(dials->load(), FailedFirst + Tries);
    std::this_thread::sleep_for(RetryEvery * 4);
    CHECK_EQ(dials->load(), FailedFirst + Tries);
}

TEST_CASE("mco rooms: an internet game's guest sits quietly in its host's room, READY, plays none of its matches, and "
          "goes without a word")
{
    MCService mco;
    MCMcoRooms host(TestSetup(mco, std::make_shared<MCMemoryKeys>()));
    MCMcoRooms guest(TestSetup(mco, std::make_shared<MCMemoryKeys>()));
    host.OpenLobby("ANN");
    guest.OpenLobby("BOB");
    REQUIRE(Within(HeardMs, [&] { return host.Seen().Listed && guest.Seen().Listed; }));
    host.HostBoth(SteelRain());
    REQUIRE(Within(HeardMs, [&] { return !OnlyRoom(mco).empty(); }));
    const std::string roomId = OnlyRoom(mco);
    guest.CloseLobby();

    guest.Sit(roomId, "Steel Rain", 6, "K7QF");
    REQUIRE(Within(HeardMs, [&] { return guest.Seen().Seated; }));
    CHECK(!guest.Seen().Room.has_value());
    CHECK(!guest.Seen().ClientId.empty());
    CHECK(mco.SeatOf(roomId, "BOB") == std::optional<bool>(true));
    REQUIRE(Within(HeardMs, [&] { return host.Seen().Room && host.Seen().Room->Players.size() == 2; }));

    // The room's match goes on without the quiet seat's game, which reports it running: its seat stays.
    mco.StartMatch(roomId);
    std::this_thread::sleep_for(std::chrono::milliseconds(10 * PollMost.count()));
    CHECK(guest.Seen().Match == MCMcoMatchStage::None);
    CHECK(guest.Seen().Seated);
    CHECK(mco.SeatOf(roomId, "BOB").has_value());

    guest.Unsit();
    REQUIRE(Within(HeardMs, [&] { return !guest.Seen().Seated; }));
    CHECK(!mco.SeatOf(roomId, "BOB").has_value());

    // Taken out of the room, the seat goes without a word on the screens.
    guest.Sit(roomId, "Steel Rain", 6, "K7QF");
    REQUIRE(Within(HeardMs, [&] { return guest.Seen().Seated; }));
    mco.Kick(roomId, "BOB", "ANN");
    REQUIRE(Within(HeardMs, [&] { return !guest.Seen().Seated; }));
    CHECK(guest.Seen().Left.empty());
    CHECK(!guest.Seen().Room.has_value());
}

TEST_CASE("mco rooms: an internet game's guest sits in its host's HD room as MCO lists it, on the host's build, "
          "whether or not the guest's lobby is open or MCO says its own builds; without MCO's list, no seat is guessed")
{
    MCService mco;
    MCMcoSetup hostSetup = TestSetup(mco, std::make_shared<MCMemoryKeys>());
    hostSetup.HdBuild = NewerHd;
    MCMcoSetup guestSetup = TestSetup(mco, std::make_shared<MCMemoryKeys>());
    guestSetup.HdBuild = OlderHd;
    MCMcoRooms host(std::move(hostSetup));
    MCMcoRooms guest(std::move(guestSetup));
    host.OpenLobby("ANN");
    REQUIRE(Within(HeardMs, [&] { return host.Seen().Listed; }));
    host.HostBoth(SteelRain());
    REQUIRE(Within(HeardMs, [&] { return !OnlyRoom(mco).empty(); }));
    CHECK_EQ(mco.LastFieldsFrom("register_peer", "ANN")["engine"], std::string(MCMcoApi::ReduxHdEngine));
    CHECK_EQ(mco.LastFieldsFrom("register_peer", "ANN")["engine_build"], std::string(NewerHd));
    const std::string roomId = OnlyRoom(mco);
    // The guest never hears MCO's builds: its seat needs only the host's room as listed.
    mco.StockFailing = true;
    guest.OpenLobby("BOB");
    REQUIRE(Within(HeardMs, [&] { return guest.Seen().Listed; }));
    const auto sitsOnHostsBuild = [&]
    {
        guest.Sit(roomId, "Steel Rain", 6, "K7QF");
        REQUIRE(Within(HeardMs, [&] { return guest.Seen().Seated; }));
        CHECK_EQ(mco.LastFieldsFrom("register_peer", "BOB")["engine"], std::string(MCMcoApi::ReduxHdEngine));
        CHECK_EQ(mco.LastFieldsFrom("register_peer", "BOB")["engine_build"], std::string(NewerHd));
        guest.Unsit();
        REQUIRE(Within(HeardMs, [&] { return !guest.Seen().Seated; }));
    };

    // The room from the guest's lobby, then (the lobby closed) asked of MCO's list.
    sitsOnHostsBuild();
    guest.CloseLobby();
    sitsOnHostsBuild();

    // MCO's list not had: no seat, rather than one on a guessed build.
    const size_t registered = mco.Asked("register_peer");
    mco.PollsFailing = true;
    guest.Sit(roomId, "Steel Rain", 6, "K7QF");
    std::this_thread::sleep_for(PollMost * 2);
    mco.PollsFailing = false;
    CHECK(!guest.Seen().Seated);
    CHECK_EQ(mco.Asked("register_peer"), registered);
}

TEST_CASE("mco rooms: a game with an HD build hosts on it while MCO's stock build can't be had; one without hosts "
          "the stock build")
{
    MCService mco;
    const auto hostedAs = [&](MCMcoRooms& host, std::string_view engine, std::string_view build)
    {
        REQUIRE(SignedInWithLobby(host));
        host.Host("Night Raid", 4, "");
        REQUIRE(Within(HeardMs, [&] { return host.Seen().Room.has_value(); }));
        CHECK_EQ(mco.LastFields("register_peer")["engine"], std::string(engine));
        CHECK_EQ(mco.LastFields("register_peer")["engine_build"], std::string(build));
        host.Leave();
        REQUIRE(Within(HeardMs, [&] { return !host.Seen().Room.has_value(); }));
    };

    {
        mco.StockFailing = true;
        MCMcoSetup setup = TestSetup(mco, std::make_shared<MCMemoryKeys>());
        setup.HdBuild = NewerHd;
        MCMcoRooms hd(std::move(setup));
        hostedAs(hd, MCMcoApi::ReduxHdEngine, NewerHd);
        mco.StockFailing = false;
    }

    MCMcoRooms stock(TestSetup(mco, std::make_shared<MCMemoryKeys>()));
    hostedAs(stock, MCMcoApi::ReduxEngine, MCFakeMcoService::StockBuild);
}

TEST_CASE("mco rooms: a game with an HD build hosts its internet game on MCO without asking the stock build; with "
          "INTERNET open, a stock build MCO changes is heard at its refresh and its rooms listed")
{
    {
        MCService mco;
        MCMcoSetup setup = TestSetup(mco, std::make_shared<MCMemoryKeys>());
        setup.HdBuild = NewerHd;
        MCMcoRooms host(std::move(setup));
        MCMcoBoth both = SteelRain();
        both.GuestName = "ANN";
        host.HostBoth(std::move(both));
        REQUIRE(Within(HeardMs, [&] { return !OnlyRoom(mco).empty(); }));
        CHECK_EQ(mco.LastFieldsFrom("register_peer", "ANN")["engine"], std::string(MCMcoApi::ReduxHdEngine));
        CHECK_EQ(mco.Asked("redux_stock_status"), size_t{0});
    }

    constexpr std::string_view NewStock = "official-0.2.1.62";
    constexpr std::chrono::milliseconds Refresh{50};
    MCService mco;
    const std::string roomId(MCMcoApi::ClientIdDigits, '1');
    mco.AddRoom({.RoomId = roomId, .Name = "New stock", .Build = std::string(NewStock), .Content = Content});
    mco.AddPlayer(roomId, "BOB", true, true);
    MCMcoSetup setup = TestSetup(mco, std::make_shared<MCMemoryKeys>());
    setup.HdBuild = NewerHd;
    setup.StockRefresh = Refresh;
    MCMcoRooms rooms(std::move(setup));
    rooms.OpenLobby("HAWKEYE");
    REQUIRE(Within(HeardMs, [&] { return rooms.Seen().Listed; }));
    CHECK(rooms.Seen().Rooms.empty());
    mco.SayStockBuild(std::string(NewStock));
    REQUIRE(Within(HeardMs, [&] { return rooms.Seen().Rooms.size() == 1; }));
    CHECK_EQ(rooms.Seen().Rooms[0].Name, std::string("New stock"));
}

namespace
{
    /// <summary>
    /// The internet game's room hosted on both by <paramref name="host"/> (ANN), and <paramref name="guest"/> (BOB) sat
    /// quietly in it: the room's id; empty when it didn't come.
    /// </summary>
    std::string HostedWithSeat(MCService& mco, MCMcoRooms& host, MCMcoRooms& guest)
    {
        host.OpenLobby("ANN");
        guest.OpenLobby("BOB");

        if (!Within(HeardMs, [&] { return host.Seen().Listed && guest.Seen().Listed; }))
        {
            return {};
        }

        host.HostBoth(SteelRain());

        if (!Within(HeardMs, [&] { return !OnlyRoom(mco).empty(); }))
        {
            return {};
        }

        const std::string roomId = OnlyRoom(mco);
        guest.CloseLobby();
        guest.Sit(roomId, "Steel Rain", 6, "K7QF");
        return Within(HeardMs, [&] { return guest.Seen().Seated; }) ? roomId : std::string();
    }

    /// <summary>Whether <paramref name="rooms"/> hosts the internet game's room on both, another than <paramref name="notRoom"/>.</summary>
    bool HostsBoth(const MCMcoRooms& rooms, std::string_view notRoom = {})
    {
        const MCMcoSeen seen = rooms.Seen();
        return seen.Room.has_value() && seen.Room->Hosting && seen.Room->Both && !seen.Room->RoomId.empty() &&
               seen.Room->RoomId != notRoom;
    }
}

/// <summary>
/// SPEC-mco-hosting.md's "When the host leaves", by LEAVE: the host hands the internet game's MCO room to the game's new
/// host's quiet seat (transfer_host) and leaves; that game, the internet game rolled over to it, takes the same room as
/// its own, hosted on both, with MCO's waiting player still in it, then describes it and closes it as it leaves.
/// </summary>
TEST_CASE("mco rooms: an internet game's room is handed on with the game to its new host's quiet seat, the same room, "
          "its waiting players still in it")
{
    MCService mco;
    MCMcoRooms host(TestSetup(mco, std::make_shared<MCMemoryKeys>()));
    MCMcoRooms guest(TestSetup(mco, std::make_shared<MCMemoryKeys>()));
    const std::string roomId = HostedWithSeat(mco, host, guest);
    REQUIRE(!roomId.empty());
    mco.AddPlayer(roomId, "CLANNER", true);
    const std::string bob = guest.Seen().ClientId;

    // The new host's game waits to be handed the room; the old host hands it on as it leaves.
    guest.TakeBoth(SteelRain());
    host.HandOnBoth(bob);
    REQUIRE(Within(HeardMs, [&] { return HostsBoth(guest); }));
    const MCMcoSeen taken = guest.Seen();
    CHECK_EQ(taken.Room->RoomId, roomId);
    CHECK(!taken.Seated);
    // A private game's room (Steel Rain's code its password): locked still.
    CHECK(taken.Room->Locked);
    CHECK_EQ(mco.Asked("transfer_host"), size_t{1});
    CHECK_EQ(mco.LastFields("transfer_host")["target_client_id"], bob);
    REQUIRE(Within(HeardMs, [&] { return !host.Seen().Room.has_value() && !mco.SeatOf(roomId, "ANN").has_value(); }));
    CHECK(mco.RoomIds() == std::vector<std::string>{roomId});
    REQUIRE(mco.RoomOf(roomId).has_value());
    CHECK_EQ(mco.RoomOf(roomId)->HostClient, bob);
    CHECK(mco.SeatOf(roomId, "CLANNER").has_value());
    REQUIRE(Within(HeardMs, [&] { return guest.Seen().Room->Players.size() == 2; }));

    // The room is the new host's own: described by it, and closed as it leaves.
    guest.Describe("Arena", 6);
    REQUIRE(Within(HeardMs, [&] { return mco.RoomOf(roomId)->Description == "Arena"; }));
    guest.LeaveBoth();
    REQUIRE(Within(HeardMs, [&] { return mco.RoomIds().empty(); }));
}

/// <summary>
/// SPEC-mco-hosting.md's "When the host leaves", a crash: the game an internet game rolled over to hosts the game's MCO
/// room as a new one when the old host's room is gone (MCO closed it as the host's connection was lost), when it isn't
/// handed on within the wait, or when it had no seat; a hand-on MCO refuses leaves the old host's room to close.
/// </summary>
TEST_CASE(
    "mco rooms: a game an internet game rolled over to hosts a new room when the old host's is gone, isn't handed "
    "on in time, or it had no seat")
{
    const auto keys = [] { return std::make_shared<MCMemoryKeys>(); };

    // The old host crashed: MCO closes its room, and the new host's game hosts its own at once (long before its wait).
    {
        MCService mco;
        MCMcoSetup waiting = TestSetup(mco, keys());
        waiting.HandOnWait = std::chrono::minutes(1);
        MCMcoRooms host(TestSetup(mco, keys()));
        MCMcoRooms guest(std::move(waiting));
        const std::string roomId = HostedWithSeat(mco, host, guest);
        REQUIRE(!roomId.empty());
        guest.TakeBoth(SteelRain());
        mco.HostLeaves(roomId);
        REQUIRE(Within(HeardMs, [&] { return HostsBoth(guest, roomId); }));
        CHECK_EQ(mco.Asked("transfer_host"), size_t{0});
        CHECK_EQ(mco.RoomIds().size(), size_t{1});
        CHECK_EQ(mco.LastFieldsFrom("register_peer", "BOB")["password"], std::string("K7QF"));
    }

    // Not handed on within the wait: the seat let go, and a new room; the old host's hand-on then refused (its new host
    // isn't in its room), its room closes as it leaves.
    {
        MCService mco;
        MCMcoSetup waiting = TestSetup(mco, keys());
        waiting.HandOnWait = std::chrono::milliseconds(200);
        MCMcoRooms host(TestSetup(mco, keys()));
        MCMcoRooms guest(std::move(waiting));
        const std::string roomId = HostedWithSeat(mco, host, guest);
        REQUIRE(!roomId.empty());
        const std::string bob = guest.Seen().ClientId;
        guest.TakeBoth(SteelRain());
        REQUIRE(Within(HeardMs, [&] { return HostsBoth(guest, roomId); }));
        CHECK(!mco.SeatOf(roomId, "BOB").has_value());
        CHECK_EQ(mco.RoomIds().size(), size_t{2});

        host.HandOnBoth(bob);
        REQUIRE(Within(HeardMs, [&] { return mco.RoomIds().size() == 1; }));
        CHECK(!mco.RoomOf(roomId).has_value());
        REQUIRE(Within(HeardMs, [&] { return !host.Seen().Room.has_value(); }));
        CHECK(host.Seen().Left.empty());
        CHECK(HostsBoth(guest, roomId));
    }

    // No seat in the old host's room: a new room at once.
    {
        MCService mco;
        MCMcoRooms solo(TestSetup(mco, keys()));
        solo.OpenLobby("CAT");
        REQUIRE(Within(HeardMs, [&] { return solo.Seen().Listed; }));
        solo.TakeBoth(SteelRain());
        REQUIRE(Within(HeardMs, [&] { return HostsBoth(solo) && !OnlyRoom(mco).empty(); }));
        CHECK_EQ(mco.Asked("transfer_host"), size_t{0});
    }
}

/// <summary>
/// SPEC-mco-hosting.md's "The chat": the internet game's room lines said in MCO's room from each game's own seat, the
/// host's and a guest's quiet one, nothing of it shown; a game with no such seat says nothing there.
/// </summary>
TEST_CASE("mco rooms: an internet game's lines are said in its MCO room from the host's seat and a guest's quiet one, "
          "and nowhere without a seat")
{
    MCService mco;
    MCMcoRooms host(TestSetup(mco, std::make_shared<MCMemoryKeys>()));
    MCMcoRooms guest(TestSetup(mco, std::make_shared<MCMemoryKeys>()));
    host.OpenLobby("ANN");
    guest.OpenLobby("BOB");
    REQUIRE(Within(HeardMs, [&] { return host.Seen().Listed && guest.Seen().Listed; }));

    // No seat yet: nothing said.
    guest.SayBoth("too early");
    host.HostBoth(SteelRain());
    REQUIRE(Within(HeardMs, [&] { return !OnlyRoom(mco).empty(); }));
    const std::string roomId = OnlyRoom(mco);
    guest.CloseLobby();
    guest.Sit(roomId, "Steel Rain", 6, "K7QF");
    REQUIRE(Within(HeardMs, [&] { return guest.Seen().Seated; }));
    const auto saidBy = [&](std::string_view name, std::string_view text)
    {
        const std::vector<Json> said = mco.MessagesIn(roomId);
        return std::ranges::any_of(said, [&](const Json& line)
                                   { return line.value("username", "") == name && line.value("message", "") == text; });
    };

    host.SayBoth("  gl hf  ");
    guest.SayBoth("on my way");
    REQUIRE(Within(HeardMs, [&] { return saidBy("ANN", "gl hf") && saidBy("BOB", "on my way"); }));
    CHECK(!saidBy("BOB", "too early"));
    CHECK_EQ(mco.Asked("send_message"), size_t{2});
    // Nothing shown as said: the quiet seat has no room, and the host's lines are MCO's copies only.
    CHECK(!guest.Seen().Room.has_value());
    CHECK(std::ranges::none_of(host.Seen().Room->Chat, [](const MCMcoChatLine& line) { return line.Id == 0; }));

    // A blank line isn't sent; nor one MCO refuses said anywhere.
    host.SayBoth("   ");
    mco.ChatRefused = true;
    guest.SayBoth("can anyone hear me");
    REQUIRE(Within(HeardMs, [&] { return mco.Asked("send_message") == 3; }));
    CHECK(!guest.Seen().Room.has_value());
    CHECK(guest.Seen().Seated);
}

TEST_CASE("mco rooms: an internet game's room starts on MCO at LET IN, its bridge open on the game's own port and its "
          "match's name for MCO's players, closes played at the match's end, and leaves MCO quietly for a battle MCO "
          "won't start")
{
    MCService mco;
    MCFakeMcoRelay::MCRelay relay;
    REQUIRE(relay.Port() != 0);
    MCMcoRooms host(TestSetup(mco, std::make_shared<MCMemoryKeys>(), relay));
    MCMcoRooms guest(TestSetup(mco, std::make_shared<MCMemoryKeys>(), relay));
    host.OpenLobby("ANN");
    guest.OpenLobby("BOB");
    REQUIRE(Within(HeardMs, [&] { return host.Seen().Listed && guest.Seen().Listed; }));
    MCMcoBoth both = SteelRain();
    size_t carried = 0;
    both.Carry = [&carried]
    {
        carried++;
        return std::shared_ptr<MCCarriedLink>();
    };

    host.HostBoth(std::move(both));
    REQUIRE(Within(HeardMs, [&] { return !OnlyRoom(mco).empty(); }));
    const std::string roomId = OnlyRoom(mco);

    // Alone in MCO's room, LET IN can't start it: said, the room kept.
    host.StartBoth(false);
    REQUIRE(Within(HeardMs, [&] { return !host.Seen().Refusal.empty(); }));
    CHECK_EQ(host.Seen().Refusal, std::string(MCMcoRooms::LetInFailedText));
    CHECK_EQ(mco.Asked("create_session"), size_t{0});
    CHECK(host.Seen().Room.has_value());

    // With the internet game's guest seated, READY: LET IN starts it, the game already hosting (no wait on its port).
    guest.CloseLobby();
    guest.Sit(roomId, "Steel Rain", 6, "K7QF");
    REQUIRE(Within(HeardMs, [&] { return host.Seen().Room && host.Seen().Room->Players.size() == 2; }));
    REQUIRE_EQ(host.Seen().Refusal, std::string(MCMcoRooms::LetInFailedText));
    host.StartBoth(false);
    // LET IN asks afresh: the last one's failure goes at once (the room says it until then).
    CHECK(host.Seen().Refusal.empty());
    REQUIRE(Within(HeardMs, [&] { return host.Seen().Match == MCMcoMatchStage::Playing; }));
    CHECK(host.Seen().Refusal.empty());
    CHECK_EQ(host.Seen().GamePort, uint16_t{0});
    CHECK_EQ(mco.Asked("create_session"), size_t{1});
    CHECK_EQ(mco.Asked("publish_ready"), size_t{1});
    // MCO's players join the internet game under the match's name, as MCO's relay helper wants (MCMcoSeats::JoinName).
    CHECK(host.Seen().SessionName.starts_with("MCO "));
    CHECK_EQ(host.Seen().SessionName.size(), std::string_view("MCO 0123456789ab").size());
    // Started already: the battle's start asks nothing more; the quiet seat plays none of it.
    host.StartBoth(true);
    std::this_thread::sleep_for(PollMost * 2);
    CHECK_EQ(mco.Asked("create_session"), size_t{1});
    CHECK(guest.Seen().Seated);
    CHECK_EQ(guest.Seen().Match, MCMcoMatchStage::None);

    // The room described during the match (a mission picked, a seat gone): MCO edits no room in a match, so it's told
    // once the match closes, never asked meanwhile.
    const size_t described = mco.Asked("update_room");
    host.Describe("Arena", 4);
    std::this_thread::sleep_for(PollMost * 2);
    CHECK_EQ(mco.Asked("update_room"), described);

    // The match over: closed as played, with the room's engine; the room waits again, then is described.
    host.BothMatchOver();
    REQUIRE(Within(HeardMs, [&] { return mco.Closed().size() == 1; }));
    REQUIRE(Within(HeardMs, [&] { return mco.RoomOf(roomId)->Description == "Arena"; }));
    CHECK_EQ(mco.RoomOf(roomId)->MaxPlayers, 4);
    CHECK_EQ(mco.Asked("update_room"), described + 1);
    CHECK_EQ(mco.Closed()[0].second, std::string(MCFakeMcoService::StockBuild));
    CHECK(!mco.LastFields("close_session").contains("session_interrupted"));
    REQUIRE(Within(HeardMs, [&] { return host.Seen().Match == MCMcoMatchStage::None; }));
    CHECK(host.Seen().Room.has_value());
    CHECK(host.Seen().SessionName.empty());

    // The guest gone, the battle's start finds MCO's room alone: it leaves MCO for the battle, without a word.
    guest.Unsit();
    REQUIRE(Within(HeardMs, [&] { return host.Seen().Room && host.Seen().Room->Players.size() == 1; }));
    host.StartBoth(true);
    REQUIRE(Within(HeardMs, [&] { return mco.RoomIds().empty(); }));
    REQUIRE(Within(HeardMs, [&] { return !host.Seen().Room.has_value(); }));
    CHECK(host.Seen().Refusal.empty());
    CHECK(host.Seen().Left.empty());
    CHECK_EQ(mco.Asked("create_session"), size_t{1});
    CHECK_EQ(carried, size_t{0});
}

/// <summary>
/// Review #20: the relay dropping the host's bridge while MCO's players are let in ends the internet game's match: the
/// room waits again, LET IN said to have failed and on again, never stuck in a match no one can reach.
/// </summary>
TEST_CASE("mco rooms: an internet game's match ends as the relay drops its host's bridge, the room waiting again and "
          "LET IN said to have failed")
{
    MCService mco;
    MCFakeMcoRelay::MCRelay relay;
    REQUIRE(relay.Port() != 0);
    MCMcoRooms host(TestSetup(mco, std::make_shared<MCMemoryKeys>(), relay));
    MCMcoRooms guest(TestSetup(mco, std::make_shared<MCMemoryKeys>(), relay));
    const std::string roomId = HostedWithSeat(mco, host, guest);
    REQUIRE(!roomId.empty());
    REQUIRE(Within(HeardMs, [&] { return host.Seen().Room && host.Seen().Room->Players.size() == 2; }));

    host.StartBoth(false);
    REQUIRE(Within(HeardMs, [&] { return host.Seen().Match == MCMcoMatchStage::Playing; }));

    // The relay drops the host: the match is called off on MCO, the room kept, LET IN's failure said.
    relay.Close("host");
    REQUIRE(Within(HeardMs, [&] { return host.Seen().Match == MCMcoMatchStage::None; }));
    REQUIRE(Within(HeardMs, [&] { return host.Seen().Refusal == MCMcoRooms::LetInFailedText; }));
    CHECK_EQ(mco.Closed().size(), size_t{1});
    // Cut short: said so, with the room's engine, as MCO's launcher 4.0.6.9 does for its match history.
    CHECK_EQ(mco.LastFields("close_session")["session_interrupted"], std::string("1"));
    CHECK_EQ(mco.LastFields("close_session")["engine"], std::string(MCMcoApi::ReduxEngine));
    CHECK(host.Seen().Room.has_value());
    CHECK(host.Seen().SessionName.empty());

    // LET IN again starts a new match.
    host.StartBoth(false);
    REQUIRE(Within(HeardMs, [&] { return host.Seen().Match == MCMcoMatchStage::Playing; }));
    CHECK_EQ(mco.Asked("create_session"), size_t{2});
}

namespace
{
    /// <summary>The scratch folders' group for the sign-in's file.</summary>
    constexpr std::string_view KeysGroup = "mco_keys_tests";

    /// <summary>A guest's sign-in as MCO could give it, named <paramref name="name"/>.</summary>
    MCMcoKept GuestKept(std::string name)
    {
        return {.ClientId = std::string(MCMcoApi::ClientIdDigits, 'a'),
                .PeerToken = std::string(MCMcoApi::TokenDigits, 'b'),
                .Username = std::move(name)};
    }

    /// <summary>Writes <paramref name="text"/> as the whole of <paramref name="file"/>.</summary>
    void WriteWhole(const std::filesystem::path& file, std::string_view text)
    {
        std::ofstream out(file, std::ios::binary | std::ios::trunc);
        out << text;
        REQUIRE(out.good());
    }
}

TEST_CASE("mco rooms: the sign-in is kept in the user folder's file, only its owner may read it, a later start reads "
          "it back and SIGN OUT removes it")
{
    const MCScratchFolder scratch(KeysGroup, "kept");
    // The user folder not made yet: the first save makes it.
    const std::filesystem::path user = scratch.Path() / "user";
    const std::filesystem::path file = user / MCMcoKeysFile::FileName;
    MCMcoKeysFile keys(user);
    CHECK(!keys.Load().has_value());

    const MCMcoKept guest = GuestKept("HAWKEYE");
    REQUIRE(keys.Save(guest));
    CHECK(MCMcoKeysFile(user).Load() == guest);
    CHECK(!std::filesystem::exists(std::filesystem::path(file).concat(".writing")));
#ifndef _WIN32
    CHECK(std::filesystem::status(file).permissions() ==
          (std::filesystem::perms::owner_read | std::filesystem::perms::owner_write));
#endif

    // An account's in its place.
    const MCMcoKept account{.ClientId = std::string(MCMcoApi::ClientIdDigits, 'c'),
                            .PeerToken = std::string(MCMcoApi::TokenDigits, 'd'),
                            .AccountToken = std::string(MCMcoApi::TokenDigits, 'e'),
                            .Username = "FALCON"};
    REQUIRE(keys.Save(account));
    CHECK(MCMcoKeysFile(user).Load() == account);

    keys.Erase();
    CHECK(!std::filesystem::exists(file));
    CHECK(!MCMcoKeysFile(user).Load().has_value());
    // Signed out already: nothing to remove.
    keys.Erase();
}

TEST_CASE("mco rooms: a sign-in file that isn't one reads as none, and the next sign-in kept replaces it")
{
    const MCScratchFolder scratch(KeysGroup, "unread");
    const std::filesystem::path file = scratch.Path() / MCMcoKeysFile::FileName;
    MCMcoKeysFile keys(scratch.Path());

    WriteWhole(file, "not a sign-in");
    CHECK(!keys.Load().has_value());
    WriteWhole(file, MCMcoKeptText({.ClientId = "short", .PeerToken = std::string(MCMcoApi::TokenDigits, 'b')}));
    CHECK(!keys.Load().has_value());
    // Too long to be one, whatever it starts with.
    WriteWhole(file, MCMcoKeptText(GuestKept("HAWKEYE")) + std::string(8192, ' '));
    CHECK(!keys.Load().has_value());

    // A save cut short at an earlier start, readable by anyone: the next save is made anew.
    const std::filesystem::path writing = std::filesystem::path(file).concat(".writing");
    WriteWhole(writing, "{\"client_id\":");
#ifndef _WIN32
    std::filesystem::permissions(writing, std::filesystem::perms::others_read, std::filesystem::perm_options::add);
#endif
    REQUIRE(keys.Save(GuestKept("FALCON")));
    CHECK(keys.Load() == GuestKept("FALCON"));
    CHECK(!std::filesystem::exists(writing));
}

TEST_CASE("mco rooms: a guest kept in the user folder's file is back at the next start without asking MCO")
{
    const MCScratchFolder scratch(KeysGroup, "resumed");
    MCService mco;

    {
        MCMcoRooms guest(TestSetup(mco, std::make_shared<MCMcoKeysFile>(scratch.Path())));
        guest.OpenLobby();
        guest.PlayAsGuest("HAWKEYE");
        REQUIRE(Within(HeardMs, [&] { return guest.Seen().Account == MCMcoAccount::Guest && guest.Seen().Listed; }));
    }

    const size_t registered = mco.Asked("register_peer");
    MCMcoRooms later(TestSetup(mco, std::make_shared<MCMcoKeysFile>(scratch.Path())));
    later.Resume();
    REQUIRE(Within(HeardMs, [&] { return later.Seen().Account == MCMcoAccount::Guest; }));
    CHECK_EQ(later.Seen().Username, std::string("HAWKEYE"));
    CHECK_EQ(mco.Asked("register_peer"), registered);
}

/// <summary>
/// SPEC-mco-hosting.md's "The switch" with its rooms off and its hosts on: INTERNET never opens MCO's lobby, yet the
/// internet game is hosted there by the sign-in kept from the last start (never a new guest saved over it), and a guest
/// sits in its room as a guest under its player's name.
/// </summary>
TEST_CASE("mco rooms: an internet game hosted and sat in with MCO's lobby never opened takes the kept sign-in, never "
          "a new guest over it")
{
    MCService mco;
    const auto keys = std::make_shared<MCMemoryKeys>();
    std::string kept;

    {
        MCMcoRooms first(TestSetup(mco, keys));
        first.OpenLobby("ANN");
        REQUIRE(Within(HeardMs, [&] { return first.Seen().Listed; }));
        REQUIRE(keys->Load().has_value());
        kept = keys->Load()->ClientId;
    }

    // The next start: no lobby, the game hosted on both all the same, as the guest kept.
    MCMcoRooms host(TestSetup(mco, keys));
    MCMcoBoth both = SteelRain();
    both.GuestName = "ANN";
    host.HostBoth(std::move(both));
    REQUIRE(Within(HeardMs, [&] { return HostsBoth(host) && !OnlyRoom(mco).empty(); }));
    CHECK_EQ(host.Seen().ClientId, kept);
    REQUIRE(keys->Load().has_value());
    CHECK_EQ(keys->Load()->ClientId, kept);
    CHECK(!host.Seen().Busy);

    // A guest whose lobby never opened sits in it, a guest under its player's name.
    const std::string roomId = OnlyRoom(mco);
    MCMcoRooms guest(TestSetup(mco, std::make_shared<MCMemoryKeys>()));
    guest.Sit(roomId, "Steel Rain", 6, "K7QF", "BOB");
    REQUIRE(Within(HeardMs, [&] { return guest.Seen().Seated; }));
    CHECK(mco.SeatOf(roomId, "BOB").has_value());
    CHECK_EQ(guest.Seen().Username, std::string("BOB"));
}

/// <summary>
/// SPEC-mco-hosting.md's "When MCO doesn't answer": a host whose guest MCO signs out (peer_auth_failed) while the
/// internet game lives plays as a guest again under the host's name at its next try, quietly, and the game's room is
/// hosted there again; its tries don't each give up at once on the token MCO took away.
/// </summary>
TEST_CASE("mco rooms: an internet game's host MCO signed out plays as a guest again at its next try, and the room is "
          "hosted there again")
{
    MCService mco;
    MCMcoRooms host(TestSetup(mco, std::make_shared<MCMemoryKeys>()));
    host.OpenLobby("ANN");
    REQUIRE(Within(HeardMs, [&] { return host.Seen().Listed; }));
    MCMcoBoth both = SteelRain();
    both.GuestName = "ANN";
    host.HostBoth(both);
    REQUIRE(Within(HeardMs, [&] { return HostsBoth(host); }));
    const std::string first = host.Seen().Room->RoomId;
    const std::string firstClient = host.Seen().ClientId;

    // MCO forgets the host's guest: the room's poll is refused, and the room is let go with the sign-in.
    mco.ForgetPlayer("ANN");
    REQUIRE(Within(HeardMs, [&] { return !host.Seen().Room.has_value(); }));
    CHECK(host.Seen().Account == MCMcoAccount::SignedOut);

    // The host's next try: a guest again under its name, and the room hosted.
    host.HostBoth(both);
    REQUIRE(Within(HeardMs, [&] { return HostsBoth(host, first); }));
    const MCMcoSeen again = host.Seen();
    CHECK(again.Account == MCMcoAccount::Guest);
    CHECK_EQ(again.Username, std::string("ANN"));
    CHECK(again.ClientId != firstClient);
    CHECK(!again.Busy);
    CHECK(!again.BothUnreachable);
}

/// <summary>
/// Port-only (Redux HD): a guest MCO signs out while it sits quietly in its host's room loses the seat with the sign-in,
/// whole: the next room it joins from INTERNET shows its players and its chat, as any room does.
/// </summary>
TEST_CASE("mco rooms: a guest MCO signs out in its quiet seat joins its next room afresh, the room's players and chat "
          "shown")
{
    MCService mco;
    MCMcoRooms host(TestSetup(mco, std::make_shared<MCMemoryKeys>()));
    MCMcoRooms guest(TestSetup(mco, std::make_shared<MCMemoryKeys>()));
    const std::string roomId = HostedWithSeat(mco, host, guest);
    REQUIRE(!roomId.empty());

    // MCO forgets BOB's guest: the quiet seat's poll is refused, and the seat goes with the sign-in.
    mco.ForgetPlayer("BOB");
    REQUIRE(Within(HeardMs, [&] { return guest.Seen().Account == MCMcoAccount::SignedOut; }));
    CHECK(!guest.Seen().Seated);
    CHECK_EQ(guest.Seen().SeatRoom, roomId);

    // INTERNET again: a guest anew, and a launcher's room joined is shown whole.
    const std::string otherId(MCMcoApi::ClientIdDigits, '1');
    mco.AddRoom(OthersRoom(otherId, "Solaris Night"));
    mco.AddPlayer(otherId, "CAT", true, true);
    mco.Say(otherId, "CAT", "hello there");
    guest.OpenLobby("BOB");
    REQUIRE(Within(HeardMs,
                   [&]
                   {
                       const MCMcoSeen seen = guest.Seen();
                       return seen.Account == MCMcoAccount::Guest && seen.Listed &&
                              std::ranges::any_of(seen.Rooms,
                                                  [&](const MCMcoApi::MCRoom& room) { return room.RoomId == otherId; });
                   }));
    guest.Join(otherId, "");
    REQUIRE(Within(HeardMs,
                   [&]
                   {
                       const std::optional<MCMcoRoomSeen> room = guest.Seen().Room;
                       return room.has_value() && room->Players.size() == 2 &&
                              std::ranges::any_of(room->Chat,
                                                  [](const MCMcoChatLine& line) { return line.Text == "hello there"; });
                   }));
    CHECK_EQ(guest.Seen().Room->Host, std::string("CAT"));
}

/// <summary>
/// SPEC-mco-hosting.md's "When MCO doesn't answer": the internet game's room given up after its polls fail says MCO
/// isn't answering (MCMcoSeats lets its waiting players go and says so); hosted again once MCO answers, it no longer does.
/// </summary>
TEST_CASE("mco rooms: an internet game's room given up as MCO stops answering says so until it's hosted there again")
{
    MCService mco;
    MCMcoRooms host(TestSetup(mco, std::make_shared<MCMemoryKeys>()));
    host.OpenLobby("ANN");
    REQUIRE(Within(HeardMs, [&] { return host.Seen().Listed; }));
    host.HostBoth(SteelRain());
    REQUIRE(Within(HeardMs, [&] { return HostsBoth(host); }));
    const std::string first = host.Seen().Room->RoomId;
    CHECK(!host.Seen().BothUnreachable);

    mco.Unreachable = true;
    REQUIRE(Within(HeardMs, [&] { return !host.Seen().Room.has_value(); }));
    CHECK(host.Seen().BothUnreachable);
    CHECK(host.Seen().Left.empty());

    mco.Unreachable = false;
    host.HostBoth(SteelRain());
    REQUIRE(Within(HeardMs, [&] { return HostsBoth(host, first); }));
    CHECK(!host.Seen().BothUnreachable);
}

/// <summary>
/// MCO's retry_after: a poll MCO refuses as too busy waits as long as MCO asked before the next, and the launcher's
/// cadence (about once a second; 20-30 ms here) is back once MCO answers.
/// </summary>
TEST_CASE("mco rooms: a poll MCO turns away as too busy waits as long as MCO asks before the next, then polls at its "
          "cadence again")
{
    constexpr int BusySeconds = 1;
    // A poll turned away within the first of these (each comes every 20-30 ms), then well within the second it asked.
    constexpr auto FirstTurnedAway = std::chrono::milliseconds(100);
    constexpr auto WellWithinWait = std::chrono::milliseconds(500);
    constexpr size_t PollsAtCadence = 5;
    MCService mco;
    MCMcoRooms rooms(TestSetup(mco, std::make_shared<MCMemoryKeys>()));
    rooms.OpenLobby("ANN");
    REQUIRE(Within(HeardMs, [&] { return rooms.Seen().Listed; }));

    // Turned away: the next poll waits the second MCO asked (at the cadence, some twenty would come meanwhile).
    mco.BusyForSeconds = BusySeconds;
    std::this_thread::sleep_for(FirstTurnedAway);
    const size_t turnedAway = mco.Asked("lobby_poll");
    std::this_thread::sleep_for(WellWithinWait);
    CHECK_EQ(mco.Asked("lobby_poll"), turnedAway);

    // Answered again: back at its cadence.
    mco.BusyForSeconds = 0;
    REQUIRE(Within(HeardMs, [&] { return mco.Asked("lobby_poll") >= turnedAway + PollsAtCadence; }));
    CHECK(rooms.Seen().Listed);
}

TEST_CASE("mco rooms: each failure in a row waits twice as long before MCO is asked again, about half a minute at most")
{
    constexpr auto Cadence = std::chrono::milliseconds(1000);
    CHECK_EQ(MCMcoRooms::FailureGap(Cadence, 0), Cadence);
    CHECK_EQ(MCMcoRooms::FailureGap(Cadence, 1), Cadence);
    CHECK_EQ(MCMcoRooms::FailureGap(Cadence, 2), Cadence * 2);
    CHECK_EQ(MCMcoRooms::FailureGap(Cadence, 3), Cadence * 4);
    CHECK_EQ(MCMcoRooms::FailureGap(Cadence, MCMcoRooms::FailureDoublingsMost + 1), Cadence * 32);
    CHECK_EQ(MCMcoRooms::FailureGap(Cadence, 1000), Cadence * 32);
}

/// <summary>
/// Port-only (Redux HD): MCO failing at once with no retry_after (a server error) isn't asked at the launcher's cadence
/// throughout: each poll in a row it fails waits twice as long before the next, and its cadence is back once it answers.
/// </summary>
TEST_CASE("mco rooms: polls MCO fails at once without asking to wait come further apart each time, and at its "
          "cadence once it answers")
{
    // At the cadence (20-30 ms here) some forty would come in a second; doubling from it, about six.
    constexpr auto Watched = std::chrono::milliseconds(1000);
    constexpr size_t BackedOffMost = 10;
    constexpr size_t PollsAtCadence = 5;
    MCService mco;
    MCMcoRooms rooms(TestSetup(mco, std::make_shared<MCMemoryKeys>()));
    rooms.OpenLobby("ANN");
    REQUIRE(Within(HeardMs, [&] { return rooms.Seen().Listed; }));

    mco.PollsFailing = true;
    const size_t before = mco.Asked("lobby_poll");
    std::this_thread::sleep_for(Watched);
    const size_t failed = mco.Asked("lobby_poll") - before;
    CHECK(failed >= 2);
    CHECK(failed <= BackedOffMost);
    CHECK(!rooms.Seen().LobbyTrouble.empty());

    mco.PollsFailing = false;
    REQUIRE(Within(HeardMs, [&] { return rooms.Seen().LobbyTrouble.empty(); }));
    const size_t answered = mco.Asked("lobby_poll");
    REQUIRE(Within(HeardMs, [&] { return mco.Asked("lobby_poll") >= answered + PollsAtCadence; }));
}

/// <summary>
/// Port-only (Redux HD): a room is given up after its polls have failed for a time (MCMcoSetup::RoomLostAfter), not a
/// number of them: MCO asking each to wait a second gives the room up within a few seconds, not ten polls' ten.
/// </summary>
TEST_CASE("mco rooms: a room whose polls MCO keeps turning away is given up after a time, not a count of them")
{
    constexpr int BusySeconds = 1;
    constexpr int GivenUpWithinMs = 4000;
    MCService mco;
    MCMcoSetup setup = TestSetup(mco, std::make_shared<MCMemoryKeys>());
    setup.RoomLostAfter = std::chrono::milliseconds(500);
    MCMcoRooms host(std::move(setup));
    host.OpenLobby("ANN");
    REQUIRE(Within(HeardMs, [&] { return host.Seen().Listed; }));
    host.HostBoth(SteelRain());
    REQUIRE(Within(HeardMs, [&] { return HostsBoth(host); }));

    mco.BusyForSeconds = BusySeconds;
    CHECK(Within(GivenUpWithinMs, [&] { return !host.Seen().Room.has_value(); }));
    CHECK(host.Seen().BothUnreachable);
    mco.BusyForSeconds = 0;
}

/// <summary>
/// Port-only (Redux HD; review WIP 15, MCO 5): a room whose poll MCO turns away asking to wait long (its two minutes) is
/// given up once its polls have failed for MCMcoSetup::RoomLostAfter, not at the next poll, so the internet game's
/// waiting cards go in time.
/// </summary>
TEST_CASE("mco rooms: a room MCO asks to wait long for is given up after the room's time, not at its next poll")
{
    constexpr int BusySeconds = 120;
    constexpr int GivenUpWithinMs = 3000;
    MCService mco;
    MCMcoRooms host(TestSetup(mco, std::make_shared<MCMemoryKeys>()));
    host.OpenLobby("ANN");
    REQUIRE(Within(HeardMs, [&] { return host.Seen().Listed; }));
    host.HostBoth(SteelRain());
    REQUIRE(Within(HeardMs, [&] { return HostsBoth(host); }));

    mco.BusyForSeconds = BusySeconds;
    const size_t polls = mco.Asked("room_poll");
    CHECK(Within(GivenUpWithinMs, [&] { return !host.Seen().Room.has_value(); }));
    CHECK(host.Seen().BothUnreachable);
    CHECK(mco.Asked("room_poll") <= polls + 1);
    mco.BusyForSeconds = 0;
}

/// <summary>
/// Port-only (Redux HD): a room description MCO turns away asking to wait (retry_after) isn't asked again before then,
/// however often its polls are answered meanwhile; once due, it's asked and taken.
/// </summary>
TEST_CASE("mco rooms: an internet game's room description MCO asks to wait for is asked again only once that's passed")
{
    constexpr int WaitSeconds = 1;
    constexpr auto WellWithinWait = std::chrono::milliseconds(600);
    MCService mco;
    MCMcoRooms host(TestSetup(mco, std::make_shared<MCMemoryKeys>()));
    host.OpenLobby("ANN");
    REQUIRE(Within(HeardMs, [&] { return host.Seen().Listed; }));
    host.HostBoth(SteelRain());
    REQUIRE(Within(HeardMs, [&] { return HostsBoth(host) && !OnlyRoom(mco).empty(); }));
    const std::string roomId = OnlyRoom(mco);

    mco.UpdateRoomBusy = 1;
    mco.UpdateRoomRetryAfter = WaitSeconds;
    host.Describe("Arena", 4);
    REQUIRE(Within(HeardMs, [&] { return mco.Asked("update_room") == 1; }));
    const size_t polled = mco.Asked("room_poll");
    std::this_thread::sleep_for(WellWithinWait);
    CHECK(mco.Asked("room_poll") > polled);
    CHECK_EQ(mco.Asked("update_room"), size_t{1});

    // A newer description meanwhile waits too, and is the one asked.
    host.Describe("Bunker", 4);
    REQUIRE(Within(HeardMs, [&] { return mco.RoomOf(roomId)->Description == "Bunker"; }));
    CHECK_EQ(mco.Asked("update_room"), size_t{2});
    CHECK_EQ(mco.RoomOf(roomId)->MaxPlayers, 4);
}

/// <summary>
/// SPEC-mco-hosting.md's "Seats": the internet game's room's description and most players MCO was too busy to take
/// are asked again at its next poll's answer, so MCO's room never takes more players than the game has room for.
/// </summary>
TEST_CASE("mco rooms: an internet game's room description MCO was too busy for is asked again until it's taken")
{
    MCService mco;
    MCMcoRooms host(TestSetup(mco, std::make_shared<MCMemoryKeys>()));
    host.OpenLobby("ANN");
    REQUIRE(Within(HeardMs, [&] { return host.Seen().Listed; }));
    host.HostBoth(SteelRain());
    REQUIRE(Within(HeardMs, [&] { return HostsBoth(host) && !OnlyRoom(mco).empty(); }));
    const std::string roomId = OnlyRoom(mco);

    mco.UpdateRoomBusy = 1;
    host.Describe("Arena", 4);
    REQUIRE(Within(HeardMs, [&] { return mco.RoomOf(roomId)->MaxPlayers == 4; }));
    CHECK_EQ(mco.RoomOf(roomId)->Description, std::string("Arena"));
    CHECK_EQ(mco.Asked("update_room"), size_t{2});
}

namespace
{
    /// <summary>A transfer whose every request MCO accepts and never answers, until it's cancelled (or a long while).</summary>
    class MCStalledTransfer final : public MCHttpSource::MCGet
    {
    public:
        /// <summary>Longer than any test waits, and the real transfers' 30 s idle timeout's stand-in.</summary>
        static constexpr auto StallFor = std::chrono::seconds(20);

        std::expected<void, MCHttpSource::MCGetError> Get(const std::string& url, uint64_t /*from*/,
                                                          MCHttpSource::MCReply& reply) override
        {
            return Post(url, {}, reply);
        }

        std::expected<void, MCHttpSource::MCGetError> Post(const std::string& /*url*/,
                                                           const MCHttpSource::MCPost& /*post*/,
                                                           MCHttpSource::MCReply& /*reply*/) override
        {
            std::unique_lock lock(_Lock);
            Asked = true;
            _Woken.wait_for(lock, StallFor, [this] { return _Cancelled; });
            return std::unexpected(MCHttpSource::MCGetError{.Reason = "stopped"});
        }

        void Cancel() override
        {
            {
                const std::scoped_lock lock(_Lock);
                _Cancelled = true;
            }

            _Woken.notify_all();
        }

        /// <summary>A request is under way (or was).</summary>
        std::atomic<bool> Asked = false;

    private:
        std::mutex _Lock;
        std::condition_variable _Woken;
        bool _Cancelled = false;
    };
}

/// <summary>
/// Quitting never waits on MCO: a request under way when MCO in the game stops (MCO accepted it and stalls) is cut
/// short, so the game's exit isn't held up to the transfer's 30 s.
/// </summary>
TEST_CASE("mco rooms: quitting cuts short a request MCO stalls on rather than waiting for it")
{
    constexpr auto QuitMost = std::chrono::seconds(5);
    MCService mco;
    MCStalledTransfer* stalled = nullptr;
    MCMcoSetup setup = TestSetup(mco, std::make_shared<MCMemoryKeys>());
    setup.Get = [&stalled]
    {
        auto transfer = std::make_unique<MCStalledTransfer>();
        stalled = transfer.get();
        return transfer;
    };

    auto rooms = std::make_unique<MCMcoRooms>(std::move(setup));
    rooms->OpenLobby("ANN");
    REQUIRE(stalled != nullptr);
    REQUIRE(Within(HeardMs, [&] { return stalled->Asked.load(); }));

    const Clock::time_point quit = Clock::now();
    rooms.reset();
    CHECK(Clock::now() - quit < QuitMost);
}

/// <summary>
/// Port-only (Redux HD; SPEC-mco-hosting.md's "Seats"): quitting lets go of the seat the game still holds in an MCO
/// room, a guest's quiet seat leaving the room and the host's closing it, without signing out; one MCO stalls on is
/// waited for a moment at most.
/// </summary>
TEST_CASE("mco rooms: quitting lets go of the room's seat still held, a moment at most, never signing out")
{
    /// <summary>A quit's wait past QuitSeatWait at most: the job's own turn and the clock's grain.</summary>
    constexpr auto QuitSlack = std::chrono::milliseconds(800);
    MCService mco;
    MCMcoRooms host(TestSetup(mco, std::make_shared<MCMemoryKeys>()));
    MCMcoRooms guest(TestSetup(mco, std::make_shared<MCMemoryKeys>()));
    host.OpenLobby("ANN");
    guest.OpenLobby("BOB");
    REQUIRE(Within(HeardMs, [&] { return host.Seen().Listed && guest.Seen().Listed; }));
    host.HostBoth(SteelRain());
    REQUIRE(Within(HeardMs, [&] { return !OnlyRoom(mco).empty(); }));
    const std::string roomId = OnlyRoom(mco);
    guest.CloseLobby();
    guest.Sit(roomId, "Steel Rain", 6, "K7QF");
    REQUIRE(Within(HeardMs, [&] { return guest.Seen().Seated; }));
    REQUIRE(mco.SeatOf(roomId, "BOB").has_value());

    // The guest's quiet seat: out of the room by the time the quit goes on, the room still the host's.
    const size_t unregistered = mco.Asked("unregister_peer");
    guest.LetSeatGoAtQuit();
    CHECK(!mco.SeatOf(roomId, "BOB").has_value());
    CHECK_EQ(mco.Asked("unregister_peer"), unregistered + 1);
    CHECK(mco.RoomOf(roomId).has_value());

    // The host's seat, MCO stalling on it: the quit waits a moment at most; the room closes once MCO takes it.
    mco.Hold("unregister_peer");
    const Clock::time_point quit = Clock::now();
    host.LetSeatGoAtQuit();
    CHECK(Clock::now() - quit < MCMcoRooms::QuitSeatWait + QuitSlack);
    CHECK(mco.RoomOf(roomId).has_value());
    mco.LetGo();
    REQUIRE(Within(HeardMs, [&] { return mco.RoomIds().empty(); }));
    CHECK_EQ(mco.Asked("logout"), size_t{0});
}

/// <summary>
/// Port-only (Redux HD; SPEC-mco-hosting.md's "Seats"): a LEAVE asked before the quit goes first; the seat it let go
/// isn't asked out again, nor a game with no seat.
/// </summary>
TEST_CASE("mco rooms: quitting after a LEAVE already asked lets it go first and asks nothing more")
{
    MCService mco;
    MCMcoRooms host(TestSetup(mco, std::make_shared<MCMemoryKeys>()));
    MCMcoRooms lobby(TestSetup(mco, std::make_shared<MCMemoryKeys>()));
    host.OpenLobby("ANN");
    lobby.OpenLobby("BOB");
    REQUIRE(Within(HeardMs, [&] { return host.Seen().Listed && lobby.Seen().Listed; }));
    host.HostBoth(SteelRain());
    REQUIRE(Within(HeardMs, [&] { return !OnlyRoom(mco).empty(); }));

    host.Leave();
    host.LetSeatGoAtQuit();
    CHECK(mco.RoomIds().empty());
    lobby.LetSeatGoAtQuit();
    CHECK_EQ(mco.Asked("unregister_peer"), size_t{0});
}

/// <summary>
/// Port-only (Redux HD; SPEC-mco-hosting.md's "The chat"): a line said from a quiet seat while it's being left, the
/// next seat asked for behind it, isn't sent from the seat taken next; that seat's own lines are.
/// </summary>
TEST_CASE("mco rooms: a line said from a seat being left isn't sent from the seat taken next")
{
    MCService mco;
    MCMcoRooms host(TestSetup(mco, std::make_shared<MCMemoryKeys>()));
    MCMcoRooms other(TestSetup(mco, std::make_shared<MCMemoryKeys>()));
    MCMcoRooms guest(TestSetup(mco, std::make_shared<MCMemoryKeys>()));
    host.OpenLobby("ANN");
    other.OpenLobby("CID");
    guest.OpenLobby("BOB");
    REQUIRE(Within(HeardMs, [&] { return host.Seen().Listed && other.Seen().Listed && guest.Seen().Listed; }));
    host.HostBoth(SteelRain());
    REQUIRE(Within(HeardMs, [&] { return !OnlyRoom(mco).empty(); }));
    const std::string steelRain = OnlyRoom(mco);
    other.HostBoth({.Name = "Night Raid", .MaxPlayers = 6, .Password = "Q2ZX", .GamePort = 28882});
    REQUIRE(Within(HeardMs, [&] { return mco.RoomIds().size() == 2; }));
    const std::vector<std::string> rooms = mco.RoomIds();
    const std::string nightRaid = rooms[0] == steelRain ? rooms[1] : rooms[0];
    guest.CloseLobby();
    guest.Sit(steelRain, "Steel Rain", 6, "K7QF");
    REQUIRE(Within(HeardMs, [&] { return mco.SeatOf(steelRain, "BOB").has_value() && guest.Seen().Seated; }));
    const auto saidIn = [&](const std::string& roomId, std::string_view text)
    {
        return std::ranges::any_of(mco.MessagesIn(roomId),
                                   [&](const Json& line) { return line.value("message", "") == text; });
    };

    // Its leaving held at MCO, the next seat asked for behind it, and a line said meanwhile from the seat still shown.
    mco.Hold("register_peer");
    guest.Unsit();
    guest.Sit(nightRaid, "Night Raid", 6, "Q2ZX");
    guest.SayBoth("for steel rain");
    mco.LetGo();
    REQUIRE(Within(HeardMs, [&] { return mco.SeatOf(nightRaid, "BOB").has_value(); }));
    guest.SayBoth("for night raid");
    REQUIRE(Within(HeardMs, [&] { return saidIn(nightRaid, "for night raid"); }));
    CHECK(!saidIn(nightRaid, "for steel rain"));
    CHECK(!saidIn(steelRain, "for steel rain"));
}

// Port-only (Redux HD; SPEC-mco-hosting.md's "When an MCO player asks to host" and "Handing the room to an MCO player
// and back"): MCO's host requests and its host followed.

namespace
{
    /// <summary>The internet game's room hosted by <paramref name="host"/> as ANN, with MCO's CLANNER in it; its id.</summary>
    std::string HostedWithClanner(MCService& mco, MCMcoRooms& host)
    {
        host.OpenLobby("ANN");

        if (!Within(HeardMs, [&] { return host.Seen().Listed; }))
        {
            return {};
        }

        host.HostBoth(SteelRain());

        if (!Within(HeardMs, [&] { return HostsBoth(host) && !OnlyRoom(mco).empty(); }))
        {
            return {};
        }

        const std::string roomId = OnlyRoom(mco);
        mco.AddPlayer(roomId, "CLANNER", true);
        return Within(HeardMs, [&] { return host.Seen().Room->Players.size() == 2; }) ? roomId : std::string();
    }
}

/// <summary>
/// SPEC-mco-hosting.md's "When an MCO player asks to host": CLANNER's request is put to the internet game's host while MCO
/// names it pending, and goes as MCO stops naming it; DECLINE rejects it (MCO keeps CLANNER waiting), the room still the
/// game's.
/// </summary>
TEST_CASE("mco rooms: an MCO player's request for the internet game's room is put to its host while MCO names it "
          "pending; declined, MCO rejects it and the room stays the game's")
{
    MCService mco;
    MCMcoRooms host(TestSetup(mco, std::make_shared<MCMemoryKeys>()));
    const std::string roomId = HostedWithClanner(mco, host);
    REQUIRE(!roomId.empty());
    CHECK(!host.HostAsk().has_value());

    const std::string asked = mco.AskForHost(roomId, "CLANNER");
    REQUIRE(Within(HeardMs, [&] { return host.HostAsk().has_value(); }));
    CHECK(host.HostAsk() == (MCMcoHostAsk{.Id = asked, .Name = "CLANNER"}));
    CHECK(host.Seen().HostAsk == host.HostAsk());

    // Gone as MCO stops naming it (CLANNER left, or MCO's five minutes ran out).
    mco.DropHostAsk(roomId);
    REQUIRE(Within(HeardMs, [&] { return !host.HostAsk().has_value(); }));

    const std::string again = mco.AskForHost(roomId, "CLANNER");
    REQUIRE(Within(HeardMs, [&] { return host.HostAsk().has_value() && host.HostAsk()->Id == again; }));
    host.AnswerHost(again, false);
    REQUIRE(Within(HeardMs, [&] { return mco.Asked("respond_room_host") == 1; }));
    CHECK_EQ(mco.LastFields("respond_room_host")["room_id"], roomId);
    CHECK_EQ(mco.LastFields("respond_room_host")["request_id"], again);
    CHECK_EQ(mco.LastFields("respond_room_host")["decision"], std::string("rejected"));
    REQUIRE(mco.HostAskOf(roomId).has_value());
    CHECK_EQ(mco.HostAskOf(roomId)->Status, std::string(MCMcoApi::HostRequestRejected));
    CHECK_EQ(mco.HostAskOf(roomId)->RejectedBy, std::string("ANN"));

    // Declining changes nothing of the room's (no seats asked again of MCO), which stays the game's.
    std::this_thread::sleep_for(PollMost * 4);
    CHECK(!host.HostAsk().has_value());
    CHECK(HostsBoth(host));
    CHECK(!host.Seen().HandedOn.has_value());
    CHECK_EQ(mco.HostNameOf(roomId), std::string("ANN"));
}

/// <summary>
/// SPEC-mco-hosting.md's "Handing the room to an MCO player and back", ACCEPT: MCO's seats go back to the game's own
/// count while the game may still edit the room, then respond_room_host; MCO names CLANNER host, so the game's seat is
/// a guest's, the room MCO's (said for the game to hand its players on), never described or left as the game's again.
/// </summary>
/// <summary>
/// SPEC-mco-hosting.md's "Handing the room to an MCO player and back": an ACCEPT MCO doesn't take (the request gone as
/// it's answered) leaves the room the game's, its seats back to the game's count.
/// </summary>
TEST_CASE("mco rooms: an ACCEPT MCO doesn't take puts the room's seats back to the game's count, the room still the "
          "game's")
{
    MCService mco;
    MCMcoRooms host(TestSetup(mco, std::make_shared<MCMemoryKeys>()));
    const std::string roomId = HostedWithClanner(mco, host);
    REQUIRE(!roomId.empty());
    host.Describe("Arena", 5);
    REQUIRE(Within(HeardMs, [&] { return mco.RoomOf(roomId)->Description == "Arena"; }));
    const size_t described = mco.Asked("update_room");
    const std::string asked = mco.AskForHost(roomId, "CLANNER");
    REQUIRE(Within(HeardMs, [&] { return host.HostAsk().has_value(); }));

    mco.DropHostAsk(roomId);
    host.AnswerHost(asked, true);
    REQUIRE(Within(HeardMs, [&] { return mco.Asked("update_room") == described + 2; }));
    CHECK_EQ(mco.Asked("respond_room_host"), size_t{1});
    CHECK_EQ(mco.RoomOf(roomId)->MaxPlayers, 5);
    REQUIRE(Within(HeardMs, [&] { return host.Seen().Room && host.Seen().Room->MaxPlayers == 5; }));
    CHECK(host.Seen().Room->Hosting);
    CHECK(!host.Seen().HandedOn.has_value());
    CHECK(mco.HostNameOf(roomId) != "CLANNER");
}

TEST_CASE("mco rooms: an accepted request hands the internet game's room to its asker: its seats back to the game's "
          "count first, then the host's seat a guest's in it, the game told")
{
    MCService mco;
    MCMcoRooms host(TestSetup(mco, std::make_shared<MCMemoryKeys>()));
    const std::string roomId = HostedWithClanner(mco, host);
    REQUIRE(!roomId.empty());
    // One of the game's players has no seat there: MCO's room takes one fewer.
    host.Describe("Arena", 5);
    REQUIRE(Within(HeardMs, [&] { return mco.RoomOf(roomId)->Description == "Arena"; }));
    REQUIRE_EQ(mco.RoomOf(roomId)->MaxPlayers, 5);

    const std::string asked = mco.AskForHost(roomId, "CLANNER");
    REQUIRE(Within(HeardMs, [&] { return host.HostAsk().has_value(); }));
    host.AnswerHost(asked, true);
    REQUIRE(Within(HeardMs, [&] { return host.Seen().HandedOn.has_value(); }));

    // The game's own count told before the room went (CLANNER's game may edit it after, ANN's can't).
    CHECK_EQ(mco.RoomOf(roomId)->MaxPlayers, 6);
    CHECK_EQ(mco.LastFields("respond_room_host")["decision"], std::string("accepted"));
    CHECK_EQ(mco.HostNameOf(roomId), std::string("CLANNER"));

    const MCMcoSeen seen = host.Seen();
    CHECK(seen.HandedOn == (MCMcoHandedOn{.RoomId = roomId, .Host = "CLANNER"}));
    CHECK(!seen.HostAsk.has_value());
    REQUIRE(seen.Room.has_value());
    CHECK_EQ(seen.Room->RoomId, roomId);
    CHECK(!seen.Room->Hosting);
    CHECK(!seen.Room->Both);
    CHECK_EQ(seen.Room->Host, std::string("CLANNER"));

    // The room is no longer the game's: not described, nor left as the game ends.
    host.Describe("Other", 4);
    host.LeaveBoth();
    std::this_thread::sleep_for(PollMost * 4);
    CHECK_EQ(mco.RoomOf(roomId)->Description, std::string("Arena"));
    CHECK(mco.SeatOf(roomId, "ANN").has_value());

    host.ClearHandedOn();
    REQUIRE(Within(HeardMs, [&] { return !host.Seen().HandedOn.has_value(); }));
    CHECK(host.Seen().Room.has_value());
}

/// <summary>
/// SPEC-mco-hosting.md's "Following MCO's host": MCO's moderators move a room's host. The game's seat follows MCO both
/// ways: the host moved away is a guest's seat (the internet game's room handed on, as at ACCEPT; a room of MCO's own
/// only shown so), and a guest made host hosts its room.
/// </summary>
TEST_CASE("mco rooms: a room's seat follows the host MCO names: the host moved away is a guest, a guest made host "
          "hosts")
{
    // The internet game's room moved to CLANNER: handed on, as at ACCEPT.
    {
        MCService mco;
        MCMcoRooms host(TestSetup(mco, std::make_shared<MCMemoryKeys>()));
        const std::string roomId = HostedWithClanner(mco, host);
        REQUIRE(!roomId.empty());
        mco.MoveHost(roomId, "CLANNER");
        REQUIRE(Within(HeardMs, [&] { return host.Seen().HandedOn.has_value(); }));
        CHECK_EQ(host.Seen().HandedOn->Host, std::string("CLANNER"));
        CHECK(!host.Seen().Room->Hosting);
        CHECK_EQ(mco.Asked("respond_room_host"), size_t{0});
    }

    // A room of MCO's own: its host moved to the guest and back, each seat following.
    {
        MCService mco;
        MCMcoRooms host(TestSetup(mco, std::make_shared<MCMemoryKeys>()));
        MCMcoRooms guest(TestSetup(mco, std::make_shared<MCMemoryKeys>()));
        REQUIRE(SignedInWithLobby(host));
        host.Host("Night Raid", 4, "");
        REQUIRE(Within(HeardMs, [&] { return host.Seen().Room.has_value() && !OnlyRoom(mco).empty(); }));
        const std::string roomId = OnlyRoom(mco);
        guest.OpenLobby();
        guest.PlayAsGuest("SHINOBI");
        REQUIRE(Within(HeardMs, [&] { return guest.Seen().Rooms.size() == 1; }));
        guest.Join(roomId, "");
        REQUIRE(
            Within(HeardMs, [&] { return guest.Seen().Room.has_value() && host.Seen().Room->Players.size() == 2; }));
        CHECK(!guest.Seen().Room->Hosting);

        mco.MoveHost(roomId, "SHINOBI");
        REQUIRE(Within(HeardMs, [&] { return guest.Seen().Room->Hosting && !host.Seen().Room->Hosting; }));
        CHECK_EQ(host.Seen().Room->Host, std::string("SHINOBI"));
        // Not the internet game's room: nothing to hand on.
        CHECK(!host.Seen().HandedOn.has_value());

        mco.MoveHost(roomId, std::string(MCFakeMcoService::AccountName));
        REQUIRE(Within(HeardMs, [&] { return host.Seen().Room->Hosting && !guest.Seen().Room->Hosting; }));
    }
}

/// <summary>
/// SPEC-mco-hosting.md's "Handing the room to an MCO player and back", step 5: a guest's quiet seat in the room handed
/// on becomes an ordinary seat in place: the room shown, its chat read from its start; its game's end no longer lets it
/// go. A game without a quiet seat there keeps what it has.
/// </summary>
TEST_CASE("mco rooms: a guest's quiet seat kept as its room is handed on is an ordinary seat in place, its chat read "
          "from the start")
{
    MCService mco;
    MCMcoRooms host(TestSetup(mco, std::make_shared<MCMemoryKeys>()));
    MCMcoRooms guest(TestSetup(mco, std::make_shared<MCMemoryKeys>()));
    const std::string roomId = HostedWithSeat(mco, host, guest);
    REQUIRE(!roomId.empty());
    mco.AddPlayer(roomId, "CLANNER", true);
    mco.Say(roomId, "CLANNER", "good luck all");
    std::this_thread::sleep_for(PollMost * 4);
    // A quiet seat shows nothing.
    CHECK(!guest.Seen().Room.has_value());

    guest.KeepSeat(roomId, 6, "CLANNER");
    const auto said = [&]
    {
        const MCMcoSeen seen = guest.Seen();
        return seen.Room.has_value() && std::ranges::any_of(seen.Room->Chat, [](const MCMcoChatLine& line)
                                                            { return line.Text == "good luck all"; });
    };

    REQUIRE(Within(HeardMs, said));
    const MCMcoSeen seen = guest.Seen();
    CHECK(!seen.Seated);
    CHECK_EQ(seen.Room->RoomId, roomId);
    CHECK_EQ(seen.Room->Name, std::string("Steel Rain"));
    CHECK_EQ(seen.Room->MaxPlayers, 6);
    CHECK(!seen.Room->Hosting);
    CHECK(!seen.Room->Both);
    // A private game's room, sat in by its code: locked as before.
    CHECK(seen.Room->Locked);
    CHECK_EQ(seen.Room->Players.size(), size_t{3});

    // The game's end lets go of quiet seats only: this one stays.
    guest.Unsit();
    std::this_thread::sleep_for(PollMost * 4);
    CHECK(mco.SeatOf(roomId, "BOB").has_value());
    CHECK(guest.Seen().Room.has_value());

    // No quiet seat there: nothing changes.
    host.KeepSeat(roomId, 6, "CLANNER");
    std::this_thread::sleep_for(PollMost * 4);
    CHECK(HostsBoth(host));
}

namespace
{
    /// <summary>
    /// SPEC-mco-hosting.md's "Getting it back": MCO's own room <paramref name="roomId"/>, Solaris Night, CLANNER its host
    /// (MCO's launcher), and <paramref name="guest"/> in it as SHINOBI, an ordinary seat; whether it got there.
    /// </summary>
    bool InClannersRoom(MCService& mco, MCMcoRooms& guest, const std::string& roomId)
    {
        mco.AddRoom(OthersRoom(roomId, "Solaris Night"));
        mco.AddPlayer(roomId, "CLANNER", true, true);
        guest.OpenLobby();
        guest.PlayAsGuest("SHINOBI");

        if (!Within(HeardMs, [&] { return guest.Seen().Rooms.size() == 1; }))
        {
            return false;
        }

        guest.Join(roomId, "");
        return Within(HeardMs,
                      [&]
                      {
                          const MCMcoSeen seen = guest.Seen();
                          return seen.Room.has_value() && seen.Room->Players.size() == 2;
                      });
    }

    /// <summary>How many times the game's own line <paramref name="text"/> is in <paramref name="guest"/>'s room's chat.</summary>
    size_t SaidInRoom(const MCMcoRooms& guest, std::string_view text)
    {
        const MCMcoSeen seen = guest.Seen();
        return seen.Room.has_value()
                   ? static_cast<size_t>(std::ranges::count_if(seen.Room->Chat, [&](const MCMcoChatLine& line)
                                                               { return line.Name.empty() && line.Text == text; }))
                   : size_t{0};
    }
}

/// <summary>
/// SPEC-mco-hosting.md's "Getting it back": a guest's REQUEST HOST asks MCO for the room, naming its host; the room's
/// chat says so, then the host's rejection, once. Asked again while one waits, or in MCO's wait after a rejection, it asks
/// nothing.
/// </summary>
TEST_CASE("mco rooms: a guest's REQUEST HOST asks MCO for the room, says so in its chat, and its rejection; MCO's wait "
          "holds the next")
{
    MCService mco;
    MCMcoRooms guest(TestSetup(mco, std::make_shared<MCMemoryKeys>()));
    const std::string roomId(MCMcoApi::ClientIdDigits, '5');
    REQUIRE(InClannersRoom(mco, guest, roomId));

    guest.RequestHost();
    REQUIRE(Within(HeardMs, [&] { return SaidInRoom(guest, "You asked CLANNER for the room.") == 1; }));
    CHECK(guest.Seen().HostAsked);
    CHECK_EQ(mco.Asked("request_room_host"), size_t{1});
    CHECK_EQ(mco.LastFields("request_room_host")["room_id"], roomId);
    CHECK_EQ(mco.LastFields("request_room_host")["expected_host_id"], mco.ClientIdOf(roomId, "CLANNER"));
    const std::optional<MCService::MCHostAsk> ask = mco.HostAskOf(roomId);
    REQUIRE(ask.has_value());
    CHECK_EQ(ask->Asker, mco.ClientIdOf(roomId, "SHINOBI"));

    // Asked again while it waits: nothing more.
    guest.RequestHost();
    std::this_thread::sleep_for(PollMost * 4);
    CHECK_EQ(mco.Asked("request_room_host"), size_t{1});
    CHECK(guest.Seen().HostAsked);

    // CLANNER rejects it: said once, and MCO's wait before the next.
    mco.AnswerHostAsk(roomId, false);
    REQUIRE(Within(HeardMs, [&] { return SaidInRoom(guest, "CLANNER rejected your host request.") == 1; }));
    std::this_thread::sleep_for(PollMost * 4);
    const MCMcoSeen seen = guest.Seen();
    CHECK(!seen.HostAsked);
    REQUIRE(seen.AskAgainAt.has_value());
    CHECK(*seen.AskAgainAt > Clock::now() + std::chrono::seconds(30));
    CHECK_EQ(SaidInRoom(guest, "CLANNER rejected your host request."), size_t{1});
    CHECK(!seen.Room->Hosting);

    guest.RequestHost();
    std::this_thread::sleep_for(PollMost * 4);
    CHECK_EQ(mco.Asked("request_room_host"), size_t{1});
}

/// <summary>
/// SPEC-mco-hosting.md's "Getting it back": a guest MCO makes host (its REQUEST HOST accepted) takes the room as an
/// internet game: the screens are told to host one named as the room, and the internet game's room, once hosted, is
/// that room as it is (no room hosted anew), described for the game's players.
/// </summary>
TEST_CASE("mco rooms: a guest MCO makes host takes its room as an internet game, the game's room tied to it as it is")
{
    MCService mco;
    MCMcoRooms guest(TestSetup(mco, std::make_shared<MCMemoryKeys>()));
    const std::string roomId(MCMcoApi::ClientIdDigits, '5');
    REQUIRE(InClannersRoom(mco, guest, roomId));
    guest.RequestHost();
    REQUIRE(Within(HeardMs, [&] { return mco.HostAskOf(roomId).has_value(); }));
    const size_t registered = mco.Asked("register_peer");

    mco.AnswerHostAsk(roomId, true);
    REQUIRE(Within(HeardMs, [&] { return guest.Seen().Reclaim.has_value(); }));
    MCMcoSeen seen = guest.Seen();
    CHECK_EQ(seen.Reclaim->RoomId, roomId);
    CHECK_EQ(seen.Reclaim->Name, std::string("Solaris Night"));
    CHECK_EQ(seen.Reclaim->MaxPlayers, MCMcoApi::RoomMost);
    CHECK(!seen.Reclaim->Locked);
    CHECK(seen.Room->Hosting);
    CHECK(!seen.Room->Both);
    CHECK(!seen.HostAsked);

    guest.HostBoth(MCMcoBoth{.Name = "Solaris Night", .MaxPlayers = 4, .GamePort = 28890});
    REQUIRE(Within(HeardMs,
                   [&]
                   {
                       const MCMcoSeen now = guest.Seen();
                       return now.Room.has_value() && now.Room->Both && !now.Reclaim.has_value();
                   }));
    seen = guest.Seen();
    CHECK_EQ(seen.Room->RoomId, roomId);
    CHECK(seen.Room->Hosting);
    CHECK_EQ(mco.Asked("register_peer"), registered);

    guest.Describe("Ice Station", 4);
    REQUIRE(Within(HeardMs, [&] { return mco.Asked("update_room") > 0; }));
    CHECK_EQ(mco.LastFields("update_room")["room_id"], roomId);
    // A public game's room keeps no password: none sent.
    CHECK(!mco.LastFields("update_room").contains("password"));
}

/// <summary>
/// SPEC-mco-hosting.md's "Getting it back": a room taken back as a private internet game is locked by the game's code,
/// as a room the game hosted is (4.0.6.9's Edit Room sets its password), so the game's guests sit in it by its code.
/// </summary>
TEST_CASE("mco rooms: a room taken back as a private internet game is locked by the game's code")
{
    MCService mco;
    MCMcoRooms guest(TestSetup(mco, std::make_shared<MCMemoryKeys>()));
    const std::string roomId(MCMcoApi::ClientIdDigits, '5');
    REQUIRE(InClannersRoom(mco, guest, roomId));
    mco.MoveHost(roomId, "SHINOBI");
    REQUIRE(Within(HeardMs, [&] { return guest.Seen().Reclaim.has_value(); }));

    guest.HostBoth(MCMcoBoth{.Name = "Solaris Night", .MaxPlayers = 4, .Password = "K7QF", .GamePort = 28890});
    REQUIRE(Within(HeardMs,
                   [&]
                   {
                       const MCMcoSeen now = guest.Seen();
                       return now.Room.has_value() && now.Room->Both && !now.Reclaim.has_value();
                   }));
    CHECK(guest.Seen().Room->Locked);
    CHECK_EQ(mco.LastFields("update_room")["password"], std::string("K7QF"));
    CHECK_EQ(mco.LastFields("update_room")["room_id"], roomId);
    CHECK_EQ(mco.RoomOf(roomId)->Password, std::string("K7QF"));
}

/// <summary>
/// SPEC-mco-hosting.md's "Getting it back": a taken-back room's password MCO doesn't take at once (busy) is asked again
/// with the room's description until it does.
/// </summary>
TEST_CASE("mco rooms: a taken-back room's password MCO is too busy for is asked again until it's set")
{
    MCService mco;
    MCMcoRooms guest(TestSetup(mco, std::make_shared<MCMemoryKeys>()));
    const std::string roomId(MCMcoApi::ClientIdDigits, '5');
    REQUIRE(InClannersRoom(mco, guest, roomId));
    mco.MoveHost(roomId, "SHINOBI");
    REQUIRE(Within(HeardMs, [&] { return guest.Seen().Reclaim.has_value(); }));

    // MCO busy for 2 s: its guests not told the room meanwhile (PasswordDue), asked again once that's up.
    mco.UpdateRoomRetryAfter = 2;
    mco.UpdateRoomBusy = 1;
    guest.HostBoth(MCMcoBoth{.Name = "Solaris Night", .MaxPlayers = 4, .Password = "K7QF", .GamePort = 28890});
    REQUIRE(Within(HeardMs, [&] { return guest.Seen().Room.has_value() && guest.Seen().Room->Both; }));
    const auto tied = std::chrono::steady_clock::now();
    CHECK(guest.Seen().Room->PasswordDue);
    REQUIRE(Within(HeardMs, [&] { return mco.RoomOf(roomId)->Password == "K7QF"; }));
    CHECK(std::chrono::steady_clock::now() - tied >= std::chrono::milliseconds(1500));
    CHECK(mco.Asked("update_room") >= size_t{2});
    CHECK(guest.Seen().Room->Locked);
    REQUIRE(Within(HeardMs, [&] { return !guest.Seen().Room->PasswordDue; }));

    // Set: a later description sends none.
    guest.Describe("Arena", 4);
    REQUIRE(Within(HeardMs, [&] { return mco.RoomOf(roomId)->Description == "Arena"; }));
    CHECK(!mco.LastFields("update_room").contains("password"));
}

/// <summary>
/// SPEC-mco-hosting.md's "Following MCO's host": MCO's moderators moving the internet game's room's host mid-battle is
/// followed once the battle is over (the room handed on then), never during it: the battle's players keep their links.
/// The room, a private game's, shows locked.
/// </summary>
TEST_CASE("mco rooms: a host move mid-battle is followed once the battle is over")
{
    MCService mco;
    MCFakeMcoRelay::MCRelay relay;
    REQUIRE(relay.Port() != 0);
    MCMcoRooms host(TestSetup(mco, std::make_shared<MCMemoryKeys>(), relay));
    MCMcoRooms guest(TestSetup(mco, std::make_shared<MCMemoryKeys>(), relay));
    host.OpenLobby("ANN");
    guest.OpenLobby("BOB");
    REQUIRE(Within(HeardMs, [&] { return host.Seen().Listed && guest.Seen().Listed; }));
    MCMcoBoth both = SteelRain();
    both.Carry = [] { return std::shared_ptr<MCCarriedLink>(); };
    host.HostBoth(std::move(both));
    REQUIRE(Within(HeardMs, [&] { return !OnlyRoom(mco).empty(); }));
    const std::string roomId = OnlyRoom(mco);
    REQUIRE(Within(HeardMs, [&] { return host.Seen().Room.has_value(); }));
    CHECK(host.Seen().Room->Locked);

    guest.CloseLobby();
    guest.Sit(roomId, "Steel Rain", 6, "K7QF");
    REQUIRE(Within(HeardMs, [&] { return host.Seen().Room && host.Seen().Room->Players.size() == 2; }));
    host.StartBoth(false);
    REQUIRE(Within(HeardMs, [&] { return host.Seen().Match == MCMcoMatchStage::Playing; }));

    mco.MoveHost(roomId, "BOB");
    std::this_thread::sleep_for(PollMost * 4);
    CHECK(!host.Seen().HandedOn.has_value());
    CHECK(host.Seen().Room->Hosting);
    CHECK_EQ(host.Seen().Match, MCMcoMatchStage::Playing);

    host.BothMatchOver();
    REQUIRE(Within(HeardMs, [&] { return host.Seen().HandedOn.has_value(); }));
    CHECK_EQ(host.Seen().HandedOn->Host, std::string("BOB"));
    CHECK(!host.Seen().Room->Hosting);
}

/// <summary>
/// SPEC-mco-hosting.md's "Getting it back": MCO's moderators' host moves are followed both ways: the guest's seat made
/// host takes the room as REQUEST HOST's acceptance does; moved back before its game hosts it, it's a guest again, the
/// room not taken (no hand-over said: the internet game never had it).
/// </summary>
TEST_CASE("mco rooms: MCO's moderators' host moves are followed both ways by a guest's seat")
{
    MCService mco;
    MCMcoRooms guest(TestSetup(mco, std::make_shared<MCMemoryKeys>()));
    const std::string roomId(MCMcoApi::ClientIdDigits, '5');
    REQUIRE(InClannersRoom(mco, guest, roomId));

    mco.MoveHost(roomId, "SHINOBI");
    REQUIRE(Within(HeardMs, [&] { return guest.Seen().Reclaim.has_value(); }));
    CHECK(guest.Seen().Room->Hosting);

    mco.MoveHost(roomId, "CLANNER");
    REQUIRE(Within(HeardMs, [&] { return !guest.Seen().Reclaim.has_value(); }));
    const MCMcoSeen seen = guest.Seen();
    REQUIRE(seen.Room.has_value());
    CHECK(!seen.Room->Hosting);
    CHECK_EQ(seen.Room->Host, std::string("CLANNER"));
    CHECK(!seen.HandedOn.has_value());
}

/// <summary>
/// SPEC-mco-hosting.md's "Getting it back": a guest of the internet game that took an MCO room over, already in that
/// room as an ordinary seat, sits quietly there in place: no seat taken anew.
/// </summary>
TEST_CASE("mco rooms: a guest already in its internet game's MCO room as an ordinary seat sits quietly there in place")
{
    MCService mco;
    MCMcoRooms guest(TestSetup(mco, std::make_shared<MCMemoryKeys>()));
    const std::string roomId(MCMcoApi::ClientIdDigits, '5');
    REQUIRE(InClannersRoom(mco, guest, roomId));
    const size_t registered = mco.Asked("register_peer");

    guest.Sit(roomId, "Solaris Night", 6, "");
    REQUIRE(Within(HeardMs,
                   [&]
                   {
                       const MCMcoSeen seen = guest.Seen();
                       return seen.Seated && !seen.Room.has_value();
                   }));
    CHECK_EQ(guest.Seen().SeatRoom, roomId);
    CHECK_EQ(mco.Asked("register_peer"), registered);
    CHECK(mco.SeatOf(roomId, "SHINOBI").has_value());
}

/// <summary>
/// Port-only (Redux HD): MCO keeps each name a guest had for that guest: an internet game's host under another's name is
/// told so, whether it's a new guest, a kept one's next start or one renamed in the lobby; asked again under a name of its
/// own, its room is there, the refusal gone from the moment it's asked.
/// </summary>
TEST_CASE("mco rooms: an internet game's host whose name is another player's is told so, and under another is hosted")
{
    enum class MCFrom
    {
        NewGuest,
        KeptGuest,
        Lobby,
    };

    for (const MCFrom from : {MCFrom::NewGuest, MCFrom::KeptGuest, MCFrom::Lobby})
    {
        MCService mco;
        const auto keys = std::make_shared<MCMemoryKeys>();

        if (from == MCFrom::KeptGuest)
        {
            MCMcoRooms first(TestSetup(mco, keys));
            first.OpenLobby("FALCON");
            REQUIRE(Within(HeardMs, [&] { return first.Seen().Listed; }));
        }

        MCMcoRooms host(TestSetup(mco, keys));

        if (from == MCFrom::Lobby)
        {
            host.OpenLobby("ANN");
            REQUIRE(Within(HeardMs, [&] { return host.Seen().Listed; }));
        }

        mco.TakeName("FALCON");
        MCMcoBoth both = SteelRain();
        both.GuestName = "FALCON";
        host.HostBoth(both);
        REQUIRE(Within(HeardMs, [&] { return host.Seen().BothRefusal == MCMcoBothRefusal::NameTaken; }));
        CHECK_EQ(host.Seen().NameTaken, std::string("FALCON"));
        CHECK(!host.Seen().Room.has_value());
        CHECK(mco.RoomIds().empty());

        both.GuestName = "HAWK";
        host.HostBoth(both);
        CHECK(host.Seen().BothRefusal == MCMcoBothRefusal::None);
        REQUIRE(Within(HeardMs, [&] { return HostsBoth(host); }));
        CHECK(host.Seen().BothRefusal == MCMcoBothRefusal::None);
        CHECK(host.Seen().NameTaken.empty());
        CHECK_EQ(mco.SeatOf(OnlyRoom(mco), "HAWK").has_value(), true);
    }
}

/// <summary>Port-only (Redux HD): MCO not answering is no refusal: the host isn't told to do anything about it.</summary>
TEST_CASE("mco rooms: an internet game's room MCO can't be asked for isn't refused")
{
    MCService mco;
    mco.Unreachable = true;
    MCMcoRooms host(TestSetup(mco, std::make_shared<MCMemoryKeys>()));
    MCMcoBoth both = SteelRain();
    both.GuestName = "FALCON";
    const uint64_t before = host.Seen().Revision;
    host.HostBoth(both);
    // The ask, then the name heard of: two changes.
    REQUIRE(Within(HeardMs, [&] { return host.Seen().Revision >= before + 2; }));
    CHECK(host.Seen().BothRefusal == MCMcoBothRefusal::None);
    CHECK(host.Seen().NameTaken.empty());
}

/// <summary>
/// Port-only (Redux HD): an internet game's room MCO itself refuses is told to its host; one it's too busy for, fails at or
/// wants a sign-in for isn't.
/// </summary>
TEST_CASE("mco rooms: only MCO's own refusal of an internet game's room is told to its host")
{
    for (const auto& [status, told] :
         std::vector<std::pair<int, bool>>{{403, true}, {401, false}, {408, false}, {429, false}, {500, false}})
    {
        MCService mco;
        MCMcoRooms host(TestSetup(mco, std::make_shared<MCMemoryKeys>()));
        host.OpenLobby("ANN");
        REQUIRE(Within(HeardMs, [&] { return host.Seen().Listed; }));
        mco.HostingRefused = status;
        const size_t asked = mco.Asked("register_peer");
        host.HostBoth(SteelRain());
        REQUIRE(Within(HeardMs, [&] { return mco.Asked("register_peer") > asked; }));
        std::this_thread::sleep_for(std::chrono::milliseconds(50));
        CHECK_EQ(host.Seen().BothRefusal == MCMcoBothRefusal::Refused, told);
        CHECK(host.Seen().NameTaken.empty());
    }
}

/// <summary>Port-only (Redux HD): a measure that fails on its own thread is no answer, and ends no game.</summary>
TEST_CASE("mco rooms: a room's ping whose measure can't start its own thread is told as failed")
{
    const MCMcoRoomPing::MCMeasure measure = []() -> std::optional<MCMcoApi::MCMilliseconds>
    { throw std::system_error(std::make_error_code(std::errc::resource_unavailable_try_again)); };
    const MCMcoApi::MCRoomPingOffer offer{
        .Scope = {.RoomId = std::string(32, 'a'), .JoinOrder = 1, .Host = "relay.example.com", .Port = 4443},
        .NextSequence = 1};
    MCMcoRoomPing ping({.FirstMost = std::chrono::milliseconds(0)});
    const MCMcoRoomPing::Clock::time_point now = MCMcoRoomPing::Clock::now();
    ping.Follow(offer, false, measure, now);
    // Done by the next poll, it goes with it: nothing followed between.
    REQUIRE(Within(HeardMs,
                   [&]
                   {
                       ping.Collect(now);
                       return ping.Due(now).has_value();
                   }));
    CHECK(!ping.Due(now)->get().RoundTrip.has_value());
}

/// <summary>Port-only (Redux HD): a room MCO names only as it's first polled is hosted all the same.</summary>
TEST_CASE("mco rooms: an internet game's room is hosted though only its first poll names it")
{
    MCService mco;
    mco.NamesRoomLate = true;
    MCMcoRooms host(TestSetup(mco, std::make_shared<MCMemoryKeys>()));
    MCMcoBoth both = SteelRain();
    both.GuestName = "ANN";
    host.HostBoth(both);
    REQUIRE(Within(HeardMs, [&] { return HostsBoth(host); }));
    CHECK_EQ(host.Seen().Room->RoomId, OnlyRoom(mco));
    CHECK(host.Seen().BothRefusal == MCMcoBothRefusal::None);
}

/// <summary>
/// Port-only (Redux HD): a room's ping is measured soon after it's asked for, told until MCO asks for the next, then
/// measured again when that's due; not while the player is in a match, and never told for another seat or once old.
/// </summary>
TEST_CASE("mco rooms: a room's ping is measured when due, told once, and not while its player is in a match")
{
    using namespace std::chrono_literals;
    using Ping = MCMcoRoomPing;
    std::atomic<int> measured = 0;
    std::atomic<bool> answers = true;
    const Ping::MCMeasure measure = [&]() -> std::optional<MCMcoApi::MCMilliseconds>
    {
        const bool answered = answers;
        ++measured;
        return answered ? std::optional(MCMcoApi::MCMilliseconds(40.0)) : std::nullopt;
    };

    MCMcoApi::MCRoomPingOffer offer{
        .Scope = {.RoomId = std::string(32, 'a'), .JoinOrder = 1, .Host = "relay.example.com", .Port = 4443},
        .NextSequence = 1};
    Ping ping({.FirstMost = 2000ms,
               .AgainLeast = 55000ms,
               .AgainMost = 65000ms,
               .FailedLeast = 15000ms,
               .FailedMost = 22000ms,
               .Fresh = 100000ms});
    const Ping::Clock::time_point start = Ping::Clock::now();
    // The measure's own thread: followed again until it's taken, at the one time.
    const auto due = [&](Ping::Clock::time_point now)
    {
        return Within(HeardMs,
                      [&]
                      {
                          ping.Collect(now);
                          ping.Follow(offer, false, measure, now);
                          return ping.Due(now).has_value();
                      });
    };

    // Not in a match: then within its first 2 seconds.
    ping.Follow(offer, true, measure, start);
    ping.Follow(offer, true, measure, start + 3s);
    CHECK_EQ(measured.load(), 0);
    REQUIRE(due(start + 3s));
    CHECK_EQ(measured.load(), 1);
    CHECK(ping.Due(start + 3s)->get().Offer == offer);
    CHECK(ping.Due(start + 3s)->get().RoundTrip == std::optional(MCMcoApi::MCMilliseconds(40.0)));
    CHECK(!ping.Due(start + 104s).has_value());

    // Told: the next, no sooner than 55 seconds on.
    offer.NextSequence = 2;
    ping.Follow(offer, false, measure, start + 57s);
    CHECK(!ping.Due(start + 57s).has_value());
    std::this_thread::sleep_for(20ms);
    CHECK_EQ(measured.load(), 1);
    answers = false;
    REQUIRE(due(start + 69s));
    CHECK_EQ(measured.load(), 2);
    CHECK(!ping.Due(start + 69s)->get().RoundTrip.has_value());

    // A relay that didn't answer: sooner.
    offer.NextSequence = 3;
    ping.Follow(offer, false, measure, start + 83s);
    std::this_thread::sleep_for(20ms);
    CHECK_EQ(measured.load(), 2);
    answers = true;
    REQUIRE(due(start + 92s));
    CHECK_EQ(measured.load(), 3);

    // Another seat in the room: the last one's ping isn't its. The room left: nothing to tell.
    offer.Scope.JoinOrder = 2;
    ping.Follow(offer, true, measure, start + 93s);
    CHECK(!ping.Due(start + 93s).has_value());
    REQUIRE(due(start + 96s));
    ping.Clear();
    CHECK(!ping.Due(start + 96s).has_value());
    ping.Follow(std::nullopt, false, measure, start + 200s);
    std::this_thread::sleep_for(20ms);
    CHECK_EQ(measured.load(), 4);
}

/// <summary>
/// Port-only (Redux HD): a player waiting in an HD room tells MCO the ping it asks for, measured to the relay it names,
/// one number after another; a relay that doesn't answer is told as that.
/// </summary>
TEST_CASE("mco rooms: a player waiting in an HD room tells its ping as MCO asks for it")
{
    for (const bool answers : {true, false})
    {
        MCService mco;
        mco.AsksRoomPing = true;
        MCFakeMcoRelay::MCRelay relay;
        REQUIRE(relay.Port() != 0);

        if (!answers)
        {
            relay.Refuse("busy");
        }

        MCMcoSetup setup = TestSetup(mco, std::make_shared<MCMemoryKeys>(), relay);
        setup.HdBuild = std::string(NewerHd);
        const std::chrono::milliseconds soon{5};
        setup.RoomPing = {
            .FirstMost = soon, .AgainLeast = soon, .AgainMost = soon, .FailedLeast = soon, .FailedMost = soon};
        MCMcoRooms host(std::move(setup));
        MCMcoBoth both = SteelRain();
        both.GuestName = "ANN";
        host.HostBoth(both);
        REQUIRE(Within(HeardMs, [&] { return mco.RoomPings().size() >= 2; }));
        const std::vector<std::string> told = mco.RoomPings();
        const std::string relayNamed = std::format("{}:{}", MCFakeMcoService::RelayHost, MCFakeMcoService::RelayPort);
        CHECK_EQ(told[0], std::format("1 {} {}", answers ? "ms" : "failed", relayNamed));
        CHECK_EQ(told[1], std::format("2 {} {}", answers ? "ms" : "failed", relayNamed));
        CHECK(HostsBoth(host));
    }
}

/// <summary>
/// Port-only (Redux HD): the room's ping isn't told while its match is on (LET IN's), whose players have the match's own.
/// </summary>
TEST_CASE("mco rooms: a player's room ping stops once the room's match is on")
{
    MCService mco;
    mco.AsksRoomPing = true;
    MCFakeMcoRelay::MCRelay relay;
    REQUIRE(relay.Port() != 0);
    const auto setup = [&]
    {
        MCMcoSetup made = TestSetup(mco, std::make_shared<MCMemoryKeys>(), relay);
        made.HdBuild = std::string(NewerHd);
        const std::chrono::milliseconds soon{5};
        made.RoomPing = {
            .FirstMost = soon, .AgainLeast = soon, .AgainMost = soon, .FailedLeast = soon, .FailedMost = soon};
        return made;
    };

    MCMcoRooms host(setup());
    MCMcoRooms guest(setup());
    guest.OpenLobby("BOB");
    REQUIRE(Within(HeardMs, [&] { return guest.Seen().Listed; }));
    MCMcoBoth both = SteelRain();
    both.GuestName = "ANN";
    host.HostBoth(both);
    REQUIRE(Within(HeardMs, [&] { return HostsBoth(host); }));
    guest.CloseLobby();
    guest.Sit(OnlyRoom(mco), "Steel Rain", 6, "K7QF");
    REQUIRE(Within(HeardMs, [&] { return host.Seen().Room && host.Seen().Room->Players.size() == 2; }));
    REQUIRE(Within(HeardMs, [&] { return mco.RoomPings().size() >= 2; }));
    const auto quiet = [&]
    {
        // The polls under way as it started.
        std::this_thread::sleep_for(PollMost * 2);
        const size_t told = mco.RoomPings().size();
        const size_t polled = mco.Asked("room_poll");
        return Within(HeardMs, [&] { return mco.Asked("room_poll") >= polled + 6; }) && mco.RoomPings().size() == told;
    };

    // The internet game in its battle with no match of MCO's (its room came late), and back in the room.
    host.SetBattle(true);
    CHECK(quiet());
    host.SetBattle(false);
    const size_t before = mco.RoomPings().size();
    REQUIRE(Within(HeardMs, [&] { return mco.RoomPings().size() > before; }));

    host.StartBoth(false);
    REQUIRE(Within(HeardMs, [&] { return host.Seen().Match == MCMcoMatchStage::Playing; }));
    CHECK(quiet());
}

/// <summary>
/// Port-only (Redux HD): a room left with a measure under way has nothing to tell once it's done, and the game's quit
/// waits for it, never leaving its thread behind.
/// </summary>
TEST_CASE("mco rooms: a room's ping under way as the room is left is never told, and is waited for at the quit")
{
    std::atomic<bool> held = true;
    std::atomic<bool> measuring = false;
    std::atomic<int> measured = 0;
    const MCMcoRoomPing::MCMeasure measure = [&]() -> std::optional<MCMcoApi::MCMilliseconds>
    {
        measuring = true;

        while (held)
        {
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }

        ++measured;
        return MCMcoApi::MCMilliseconds(40.0);
    };

    const MCMcoApi::MCRoomPingOffer offer{
        .Scope = {.RoomId = std::string(32, 'a'), .JoinOrder = 1, .Host = "relay.example.com", .Port = 4443},
        .NextSequence = 1};
    const MCMcoRoomPing::Clock::time_point now = MCMcoRoomPing::Clock::now();

    {
        MCMcoRoomPing ping({.FirstMost = std::chrono::milliseconds(0)});
        ping.Follow(offer, false, measure, now);
        const bool started = Within(HeardMs, [&] { return measuring.load(); });
        ping.Clear();
        held = false;
        REQUIRE(started);
        REQUIRE(Within(HeardMs, [&] { return measured == 1; }));
        // The same seat asked for again before the old one is taken: still not told.
        ping.Follow(offer, true, measure, now);
        std::this_thread::sleep_for(std::chrono::milliseconds(20));
        ping.Collect(now);
        CHECK(!ping.Due(now).has_value());
        ping.Follow(offer, false, measure, now);
    }

    const int atQuit = measured;
    std::this_thread::sleep_for(std::chrono::milliseconds(20));
    CHECK_EQ(measured.load(), atQuit);
}

/// <summary>
/// Port-only (Redux HD): an internet game left while MCO still answers for its room: its refusal, come late, isn't the
/// next game's.
/// </summary>
TEST_CASE("mco rooms: an internet game's late refusal isn't said of the next game")
{
    MCService mco;
    MCMcoRooms host(TestSetup(mco, std::make_shared<MCMemoryKeys>()));
    host.OpenLobby("ANN");
    REQUIRE(Within(HeardMs, [&] { return host.Seen().Listed; }));
    mco.TakeName("FALCON");
    std::atomic<bool> said = false;
    std::atomic<bool> over = false;
    std::thread watch(
        [&]
        {
            while (!over)
            {
                said = said || (mco.Asked("register_peer") > 0 && host.Seen().BothRefusal != MCMcoBothRefusal::None);
            }
        });
    MCMcoBoth first = SteelRain();
    first.GuestName = "FALCON";
    MCMcoBoth next = SteelRain();
    next.GuestName = "HAWK";
    // Both asked before the first is answered: its refusal comes with the next under way.
    host.HostBoth(first);
    host.HostBoth(next);
    said = false;
    const bool hosted = Within(HeardMs, [&] { return HostsBoth(host); });
    over = true;
    watch.join();
    REQUIRE(hosted);
    CHECK(!said);
}
