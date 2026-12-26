#include "stdafx.h"
#include "MCTest.h"
#include "fakes/MCFakeReports.h"
#include "fakes/MCLoopbackTransport.h"
#include "platform/MCManualClock.h"
#include "linkup/MCFidpGroup.h"
#include "linkup/MCFidpMessage.h"
#include "linkup/MCFidpNetworkProtocol.h"
#include "linkup/MCFidpPlayer.h"
#include "linkup/MCFidpSession.h"
#include "linkup/MCSessionManager.h"
#include "lib/MCFatal.h"
#include "main/MCGameContext.h"
#include "network/MCLobbyUpdate.h"
#include "platform/MCDirectPlay.h"
#include "platform/MCFileSystem.h"

// The linkup layer: guaranteed delivery over DirectPlay (each sender numbers its guaranteed messages per receiver,
// the receiver acknowledges them by number and hands them on in order), the players, groups and sessions it keeps,
// and a whole session between two session managers on the in-process network.

namespace
{
    /// <summary>The game id the tests host under.</summary>
    constexpr _GUID TestApplication{0x87654321, 0x4321, 0x8765, {8, 7, 6, 5, 4, 3, 2, 1}};

    /// <summary>The type of the guaranteed messages the burst test sends (one the linkup layer hands to the game).</summary>
    constexpr uint16_t BurstType = 20;

    /// <summary>A DirectPlay name.</summary>
    DPNAME Name(std::string_view shortName)
    {
        return DPNAME{std::string(shortName), std::nullopt};
    }

    /// <summary>A guaranteed message whose send counter for player number <paramref name="number"/> is <paramref name="count"/>.</summary>
    std::shared_ptr<MCFidpMessage> Numbered(int32_t number, uint8_t count)
    {
        auto msg = std::make_shared<MCFidpMessage>(1, 0x200);
        MCFIGuaranteedMessageHeader header;
        header.Header = FIMSG_GUARANTEED | 20;
        header.Tagger.SendCount[number] = count;
        msg->SetMessageBuffer(LinkupBytes(header));
        return msg;
    }

    /// <summary>Runs <paramref name="call"/> while another thread pumps <paramref name="other"/>'s DirectPlay.</summary>
    template <class Call> auto WhilePumping(MCSessionManager& other, Call&& call)
    {
        std::atomic<bool> stop = false;
        std::thread pumper(
            [&]
            {
                while (!stop)
                {
                    other.DirectPlay->Pump();
                    SDL_Delay(1);
                }
            });
        auto result = call();
        stop = true;
        pumper.join();
        return result;
    }

    /// <summary>Lets both machines handle what they were sent until <paramref name="done"/> (at most two seconds).</summary>
    template <class Done> bool Exchange(MCSessionManager& one, MCSessionManager& two, Done&& done)
    {
        for (int round = 0; round < 400; round++)
        {
            one.ProcessMessages();
            two.ProcessMessages();

            if (done())
            {
                return true;
            }

            SDL_Delay(5);
        }

        return false;
    }

    /// <summary>
    /// The first session <paramref name="joiner"/> lists while <paramref name="host"/> pumps (none after 40 tries): the
    /// enumeration is answered when the host next pumps, and a later call lists the session.
    /// </summary>
    std::shared_ptr<MCFidpSession> FindSession(MCSessionManager& host, MCSessionManager& joiner)
    {
        for (int attempt = 0; attempt < 40; attempt++)
        {
            const std::optional<std::vector<std::shared_ptr<MCFidpSession>>> sessions = joiner.GetSessions();

            if (sessions.has_value() && !sessions->empty())
            {
                return sessions->front();
            }

            host.DirectPlay->Pump();
            SDL_Delay(5);
        }

        return nullptr;
    }

    /// <summary>
    /// <paramref name="host"/> hosts a session at <paramref name="address"/> and <paramref name="guest"/> joins it: both
    /// numbered, nothing waiting for a verify; <paramref name="joined"/> runs once the guest is in it, before its number
    /// comes. The guest's player on the host.
    /// </summary>
    std::shared_ptr<MCFidpPlayer> HostWithGuest(
        MCSessionManager& host, MCSessionManager& guest, std::string_view address,
        const std::function<void()>& joined = [] {})
    {
        host.ConnectTcp(address);
        MCFidpSession hosted(TestApplication);
        hosted.SetName("Bursts");
        REQUIRE_EQ(host.HostSession(hosted, "Host"), 0);
        guest.ConnectTcp(address);
        const std::shared_ptr<MCFidpSession> found = FindSession(host, guest);
        REQUIRE(found != nullptr);
        const _GUID instance = found->SessionDesc.guidInstance;
        REQUIRE_EQ(WhilePumping(host, [&] { return guest.JoinSession(instance, "Guest"); }), 0);
        joined();
        REQUIRE(Exchange(host, guest, [&] { return guest.HasPlayerNumber; }));
        std::shared_ptr<MCFidpPlayer> guestOnHost = host.GetPlayer(guest.MyPlayerID);
        REQUIRE(guestOnHost != nullptr);
        REQUIRE(Exchange(host, guest, [&] { return guestOnHost->VerifyList.empty(); }));
        return guestOnHost;
    }

    /// <summary>The guaranteed message that brings <paramref name="value"/>.</summary>
    MCFIValueMessage BurstMessage(uint32_t value)
    {
        MCFIValueMessage message;
        message.Header = FIMSG_GUARANTEED | BurstType;
        message.Value = value;
        return message;
    }

    /// <summary>Sends <paramref name="value"/> from <paramref name="host"/> to <paramref name="guest"/>, guaranteed.</summary>
    void SendBurstMessage(MCSessionManager& host, const MCSessionManager& guest, uint32_t value)
    {
        MCFIValueMessage message = BurstMessage(value);
        host.SendMessageToPlayerGuaranteed(guest.MyPlayerID, LinkupBytes(message), true);
    }

    /// <summary>The values of the burst messages <paramref name="msg"/> brings, into <paramref name="received"/>.</summary>
    void KeepBurstValue(MCFidpMessage& msg, std::vector<uint32_t>& received)
    {
        if ((LinkupHeaderOf(msg.Bytes()) & FIMSG_TYPE_MASK) == BurstType)
        {
            received.push_back(ReadLinkupMessage<MCFIValueMessage>(msg.Bytes()).Value);
        }
    }

    /// <summary>The values 0 to <paramref name="count"/> - 1, in order: what a burst of that many sends.</summary>
    std::vector<uint32_t> InOrder(uint32_t count)
    {
        std::vector<uint32_t> values(count);
        std::iota(values.begin(), values.end(), 0u);
        return values;
    }
}

/// <summary>
/// A guaranteed message waits in the receiver's verify list until a verify names its number; the round trip of one
/// sent once goes into the five-sample latency history, whose mean (500 ms with no samples) is the player's latency.
/// Port-only (Redux HD): the latency a player reads is the mean of what was measured, none before, 0 ms measured too.
/// </summary>
TEST_CASE("linkup: a guaranteed message waits until it is verified by its number, and its round trip is averaged")
{
    MCTestContextScope scope;
    MCManualClock& clock = scope.Context().SetClock(std::make_unique<MCManualClock>());
    MCFidpPlayer player(7, Name("Guest"), 0);
    player.PlayerNumber = 2;
    CHECK_EQ(player.AverageLatency(), 500);
    CHECK(!player.MeasuredLatency().has_value());

    std::vector<std::shared_ptr<MCFidpMessage>> sent;

    for (uint8_t count = 10; count < 13; count++)
    {
        sent.push_back(Numbered(2, count));
        player.AddToVerifyList(sent.back());
        CHECK_EQ(sent.back()->TimesSent, 1);
    }

    player.OutgoingSendCount = 12;
    // The send counter is two past the oldest one waiting (10): 13 - 10.
    CHECK_EQ(player.VerifyCountDifference(), 3);
    CHECK(!player.IsVerifyListFull());

    // 40 ms later the middle one is verified: it leaves the list, and its round trip is the only sample.
    clock.Advance(40'000'000);
    CHECK(player.RemoveFromVerifyList(11) == sent[1]);
    CHECK(player.RemoveFromVerifyList(11) == nullptr);
    CHECK_EQ(player.VerifyList.size(), size_t{2});
    CHECK_EQ(player.LastLatency, 40u);
    CHECK_EQ(player.AverageLatency(), 40);
    CHECK_EQ(player.MeasuredLatency().value_or(-1), 40);

    // A resent message's round trip is not measured.
    sent[0]->WasResent = true;
    clock.Advance(100'000'000);
    CHECK(player.RemoveFromVerifyList(10) == sent[0]);
    CHECK_EQ(player.AverageLatency(), 40);
    CHECK(player.RemoveFromVerifyList(12) == sent[2]);
    CHECK_EQ(player.AverageLatency(), (40 + 140) / 2);
    CHECK_EQ(player.MeasuredLatency().value_or(-1), (40 + 140) / 2);
    CHECK_EQ(player.VerifyCountDifference(), 0);

    // Five samples are kept: the sixth replaces the first.
    for (int i = 0; i < 5; i++)
    {
        auto msg = Numbered(2, 20);
        player.AddToVerifyList(msg);
        clock.Advance(10'000'000);
        CHECK(player.RemoveFromVerifyList(20) == msg);
    }

    CHECK_EQ(player.AverageLatency(), 10);
    CHECK_EQ(player.MeasuredLatency().value_or(-1), 10);

    // A round trip of 0 ms (two games on one computer) is one measured: the server switch still counts it as none.
    MCFidpPlayer beside(8, Name("Beside"), 0);
    beside.PlayerNumber = 2;
    auto quick = Numbered(2, 30);
    beside.AddToVerifyList(quick);
    CHECK(beside.RemoveFromVerifyList(30) == quick);
    CHECK_EQ(beside.AverageLatency(), 500);
    CHECK_EQ(beside.MeasuredLatency().value_or(-1), 0);

    // 128 or more unverified messages fill the list (the receiver's window is 128).
    player.OutgoingSendCount = 0xff;
    auto oldest = Numbered(2, 0x80);
    player.AddToVerifyList(oldest);
    CHECK_EQ(player.VerifyCountDifference(), 0x80);
    CHECK(player.IsVerifyListFull());
}

/// <summary>
/// Guaranteed messages from a player are held by their number and handed on in order; one outside the 128-number
/// window ahead of the next expected, or a duplicate, is refused.
/// </summary>
TEST_CASE("linkup: incoming guaranteed messages are handed on in number order, inside a 128-number window")
{
    MCFidpPlayer sender(5, Name("Host"), 0);
    auto second = Numbered(0, 1);
    auto first = Numbered(0, 0);
    auto third = Numbered(0, 2);

    CHECK(sender.HandleIncomingMessage(second, 1));
    CHECK(sender.NextMessageToProcess() == nullptr);
    CHECK_EQ(int{sender.NextIncomingSendCount}, 0);
    CHECK(!sender.HandleIncomingMessage(second, 1));
    CHECK(sender.HandleIncomingMessage(first, 0));
    // Both are here: the next number expected is past them.
    CHECK_EQ(int{sender.NextIncomingSendCount}, 2);
    CHECK_EQ(sender.NumIncomingMessages, 2);
    CHECK(sender.NextMessageToProcess() == first);
    CHECK(sender.NextMessageToProcess() == second);
    CHECK(sender.NextMessageToProcess() == nullptr);

    // 2 + 127 is the last number of the window; 2 + 128 is out.
    auto far = Numbered(0, 130);
    CHECK(!sender.HandleIncomingMessage(far, 130));
    auto edge = Numbered(0, 129);
    CHECK(sender.HandleIncomingMessage(edge, 129));
    CHECK(sender.HandleIncomingMessage(third, 2));
    CHECK(sender.NextMessageToProcess() == third);
    CHECK_EQ(sender.NumIncomingMessages, 1);
}

/// <summary>A group takes a player once; the player keeps the groups it joined.</summary>
TEST_CASE("linkup: a group takes each player once and a player records the groups it is in")
{
    MCFidpGroup group(40, Name("InnerSphereGroup"), 0);
    CHECK_EQ(group.Name, std::string("InnerSphereGroup"));
    CHECK(group.AddPlayer(3));
    CHECK(group.AddPlayer(9));
    CHECK(!group.AddPlayer(3));
    CHECK(group.Players == (std::vector<uint32_t>{3, 9}));
    CHECK(group.RemovePlayer(3));
    CHECK(!group.RemovePlayer(3));
    CHECK(group.Players == (std::vector<uint32_t>{9}));

    MCFidpPlayer player(9, Name("Guest"), 0);
    player.JoinGroup(40);
    player.JoinGroup(41);
    CHECK(player.IsInGroup(41));
    player.LeaveGroup(41);
    CHECK(!player.IsInGroup(41));
    CHECK(player.IsInGroup(40));

    // DirectPlay's names are cut: a group's short name at 64 characters, a player's at 127.
    const std::string longName(200, 'x');
    CHECK_EQ(MCFidpGroup(1, Name(longName.c_str()), 0).Name.size(), size_t{64});
    CHECK_EQ(MCFidpPlayer(1, Name(longName.c_str()), 0).Name.size(), size_t{127});
}

/// <summary>A session's description holds its own name and password, which are cut to 63 characters.</summary>
TEST_CASE("linkup: a session keeps its own name and password, cut to 63 characters, for its description")
{
    MCFidpSession session(TestApplication);
    CHECK_EQ(session.SessionDesc.dwMaxPlayers, 6u);
    CHECK(!session.SessionDesc.SessionName.has_value());
    const std::string longName(80, 'n');
    session.SetName(longName);
    CHECK_EQ(session.Name.size(), size_t{63});
    CHECK(session.SessionDesc.SessionName == session.Name);
    // Port fix (Redux HD): at a character's start: 16 emoji, 64 bytes, left half of the last one.
    std::string emoji;

    for (int32_t i = 0; i < 16; i++)
    {
        emoji += "\xf0\x9f\x98\x80";
    }

    session.SetName(emoji);
    CHECK_EQ(session.Name, emoji.substr(0, 60));
    session.SetName(longName);
    session.SetPassword("secret");
    CHECK((session.SessionDesc.dwFlags & DPSESSION_PASSWORDREQUIRED) != 0);

    // A copy holds copies, which the copy's description holds too.
    const MCFidpSession copy(session);
    CHECK(copy.SessionDesc.SessionName == session.Name);
    CHECK(copy.SessionDesc.SessionName == copy.Name);
    CHECK(copy.SessionDesc.Password == std::optional<std::string>("secret"));

    // Without a password the flag goes, and the description still holds the password kept.
    session.SetPassword(std::nullopt);
    CHECK((session.SessionDesc.dwFlags & DPSESSION_PASSWORDREQUIRED) == 0);
    CHECK(session.SessionDesc.Password == session.Password);
    session.SetName(std::nullopt);
    CHECK_EQ(session.Name, std::string("No name"));
}

/// <summary>
/// DirectPlay's names were C strings, which the original copied with strncpy: a name ends at its first null, and a
/// missing one is empty (a session's missing name is "No name").
/// </summary>
TEST_CASE("linkup: names end at their first null, as the original's string copies did")
{
    const DPNAME name{std::string("Hunter\0Killer", 13), std::string("Long\0Name", 9)};
    const MCFidpPlayer player(1, name, 0);
    CHECK_EQ(player.Name, std::string("Hunter"));
    CHECK_EQ(player.LongName, std::string("Long"));
    CHECK_EQ(MCFidpGroup(2, name, 0).Name, std::string("Hunter"));

    const MCFidpNetworkProtocol protocol(name, std::vector<uint8_t>{1, 2, 3});
    CHECK_EQ(protocol.ShortName, std::string("Hunter"));
    CHECK_EQ(protocol.LongName, std::string("Long"));
    CHECK(protocol.ConnectionBuffer == (std::vector<uint8_t>{1, 2, 3}));
    const MCFidpNetworkProtocol unnamed(DPNAME{}, {});
    CHECK(unnamed.ShortName.empty());
    CHECK(unnamed.LongName.empty());

    MCFidpSession session(TestApplication);
    session.SetName(std::string_view("Solaris\0VII", 11));
    CHECK_EQ(session.Name, std::string("Solaris"));
    session.SetPassword(std::string_view("pass\0word", 9));
    CHECK_EQ(session.Password, std::string("pass"));
}

/// <summary>
/// Before the server numbers this machine, a guaranteed group message and a server message wait in their queues. The
/// sends set the flags in the caller's own message (a group message is marked so; a server message isn't), and the
/// queued copy holds the message's bytes and its receiver.
/// </summary>
TEST_CASE("linkup: messages sent before this machine has a number wait in their queues, flagged in place")
{
    MCTestContextScope scope;
    scope.Context().SetNet(std::make_unique<MCLoopbackTransport>());
    MCSessionManager manager(TestApplication);
    REQUIRE(!manager.HasPlayerNumber);

    MCFIValueMessage latency;
    latency.Header = LinkupHeader(MCLinkupMessageType::Latency, FIMSG_GUARANTEED);
    latency.Value = 77;
    manager.SendMessageToGroup(9, LinkupBytes(latency));
    CHECK((latency.Header & FIMSG_GROUP_MESSAGE) != 0);
    REQUIRE_EQ(manager.PreIDGroupMessages.size(), size_t{1});
    const MCFidpMessage& queued = *manager.PreIDGroupMessages.front();
    CHECK_EQ(queued.ToID, 9u);
    CHECK(std::ranges::equal(queued.Bytes(), LinkupBytes(latency)));

    MCFIValueMessage plain;
    plain.Header = static_cast<uint16_t>(FIMSG_GROUP_MESSAGE | 20);
    manager.ServerID = 4;
    manager.SendMessageToServer(LinkupBytes(plain));
    CHECK_EQ(plain.Header, uint16_t{20});
    REQUIRE_EQ(manager.PreIDServerMessages.size(), size_t{1});
    CHECK_EQ(manager.PreIDServerMessages.front()->ToID, 4u);
    CHECK_EQ(manager.PreIDServerMessages.front()->MessageSize, uint32_t{sizeof(plain)});
}

/// <summary>
/// Port-only (Redux HD): the latency line shows the mean of each player's last few round trips, dashes before one is
/// measured; and a match's report has the round trips its messages took, a guest's to the host and the host's to its
/// guest, one sent again from when it first went. A guest's way to its host is told by the address it joined: one on
/// this computer a launcher's relay's.
/// </summary>
TEST_CASE("linkup: the latency line shows mean round trips, and a match's report has each message's")
{
    constexpr double PlayedMilliseconds = 130'000.0;
    constexpr uint32_t Messages = 6;
    MCTestContextScope scope;
    scope.Context().SetNet(std::make_unique<MCLoopbackTransport>());
    MCReportsTest::MCFakeReports reports;
    MCReportsTest::StartReporting(reports);
    MCSessionManager host(TestApplication);
    MCSessionManager guest(TestApplication);
    const std::shared_ptr<MCFidpPlayer> guestOnHost = HostWithGuest(host, guest, "127.0.0.1:28894");
    const std::shared_ptr<MCFidpPlayer> hostOnGuest = guest.GetPlayer(host.MyPlayerID);
    REQUIRE(hostOnGuest != nullptr);
    CHECK(guest.RouteToHost() == MCTelemetry::MCMatchRoute::Launcher);

    guestOnHost->LatenciesMeasured = 0;
    hostOnGuest->LatenciesMeasured = 0;
    CHECK_EQ(host.GetStats().value_or(""), std::string("Latencies -- <Guest:   --> "));
    CHECK_EQ(guest.GetStats().value_or(""), std::string("Latency to server (Host) = --"));
    guestOnHost->Latencies = {90, 110, 532, 0, 0};
    guestOnHost->LatenciesMeasured = 3;
    guestOnHost->LastLatency = 532;
    hostOnGuest->Latencies = {80, 90, 100, 110, 120};
    hostOnGuest->LatenciesMeasured = 5;
    hostOnGuest->LastLatency = 120;
    CHECK_EQ(host.GetStats().value_or(""), std::string("Latencies -- <Guest:  244> "));
    CHECK_EQ(guest.GetStats().value_or(""), std::string("Latency to server (Host) = 100"));

    // Each game's match in turn (they share this process's reports): only its own messages are its.
    const auto play = [&](MCSessionManager& from, MCFidpPlayer& to, bool server)
    {
        MCTelemetry::PlayLoading("mc2mp_01", true);
        MCTelemetry::PlayStarted(2, server);
        MCTelemetry::MatchBegan(server,
                                server ? MCTelemetry::MCMatchRoute::Unknown : MCTelemetry::MCMatchRoute::Network);

        for (uint32_t value = 0; value < Messages; value++)
        {
            MCFIValueMessage message;
            message.Header = FIMSG_GUARANTEED | BurstType;
            message.Value = value;
            from.SendMessageToPlayerGuaranteed(to.Id, LinkupBytes(message), true);

            // The last goes twice: its answer is the first one's.
            if (value + 1 == Messages)
            {
                to.VerifyList.back()->WasResent = true;
            }
        }

        REQUIRE(Exchange(host, guest, [&] { return to.VerifyList.empty(); }));
        MCTelemetry::Frame(PlayedMilliseconds);
        MCTelemetry::PlayEnded();
        REQUIRE(!reports.Log->Requests.empty());
        return reports.Log->Requests.back().second;
    };

    const std::string counted = std::format(R"("roundTrips":[{{"count":{},"p50":)", Messages);
    CHECK(play(host, *guestOnHost, true).contains(R"("network":{)" + counted));
    CHECK(play(guest, *hostOnGuest, false).contains(R"("network":{"route":"network",)" + counted));
    CHECK_EQ(reports.Log->Requests.size(), size_t{2});

    guest.ConnectTcp("");
    CHECK(guest.RouteToHost() == MCTelemetry::MCMatchRoute::Network);
    guest.ConnectTcp("192.168.50.10:28800");
    CHECK(guest.RouteToHost() == MCTelemetry::MCMatchRoute::Network);
}

/// <summary>
/// Two machines on the in-process network: the host hosts a session and makes a group; the joiner finds the session,
/// joins it and gets its player number (1, the host being 0) and the group's members from the host; a guaranteed
/// message reaches the host once and is verified; a file transfer is dropped; the host hands the server role to the machine with more memory;
/// and when the joiner leaves the host drops it.
/// </summary>
TEST_CASE("linkup: a joiner joins the host's session, is numbered, verified, made server, and dropped when it leaves")
{
    MCTestContextScope scope;
    scope.Context().SetNet(std::make_unique<MCLoopbackTransport>());
    constexpr std::string_view address = "127.0.0.1:28890";

    MCSessionManager host(TestApplication);
    host.ConnectTcp(address);
    MCFidpSession hosted(TestApplication);
    hosted.SetName("Solaris VII");
    REQUIRE_EQ(host.HostSession(hosted, "Commander"), 0);
    REQUIRE(host.MyPlayer() != nullptr);
    CHECK(host.IsHost);
    CHECK(host.HasPlayerNumber);
    CHECK_EQ(host.MyPlayer()->PlayerNumber, 0);
    CHECK_EQ(host.ServerID, host.MyPlayerID);
    uint32_t group = 0;
    host.CreateGroup(group, "InnerSphereGroup", {}, 0);
    REQUIRE(host.GetGroup(group) != nullptr);
    CHECK(host.AddPlayerToGroup(group, 0));
    CHECK(host.MyPlayer()->IsInGroup(group));

    std::vector<std::vector<uint8_t>> hostReceived;
    host.ApplicationCallback = [&](MCFidpMessage& msg)
    { hostReceived.emplace_back(msg.Bytes().begin(), msg.Bytes().end()); };

    MCSessionManager joiner(TestApplication);
    joiner.ConnectTcp(address);
    const std::shared_ptr<MCFidpSession> found = FindSession(host, joiner);
    REQUIRE(found != nullptr);
    CHECK_EQ(found->Name, std::string("Solaris VII"));
    const _GUID instance = found->SessionDesc.guidInstance;
    REQUIRE_EQ(WhilePumping(host, [&] { return joiner.JoinSession(instance, "Guest"); }), 0);
    REQUIRE(joiner.MyPlayer() != nullptr);
    CHECK(!joiner.IsHost);
    CHECK(!joiner.HasPlayerNumber);

    // The host numbers the new player and tells it; the joiner then knows everyone's number and the server.
    REQUIRE(Exchange(host, joiner, [&] { return joiner.HasPlayerNumber; }));
    CHECK_EQ(joiner.MyPlayer()->PlayerNumber, 1);
    CHECK_EQ(joiner.ServerID, host.MyPlayerID);
    CHECK_EQ(host.Players.size(), size_t{2});
    CHECK_EQ(host.GetPlayer(joiner.MyPlayerID)->PlayerNumber, 1);
    CHECK_EQ(joiner.GetPlayer(host.MyPlayerID)->PlayerNumber, 0);

    // The players of each group follow, so the joiner knows who is on the host's team.
    REQUIRE(Exchange(host, joiner,
                     [&]
                     {
                         const auto listed = joiner.GetPlayer(host.MyPlayerID);
                         return listed != nullptr && listed->IsInGroup(group);
                     }));

    // A guaranteed message to the server arrives once, and the joiner's copy leaves its verify list when the host's
    // verify comes back. The joiner's own system information (sent at the join) went the same way.
    MCFIValueMessage hello;
    hello.Header = FIMSG_GUARANTEED | 20;
    hello.Value = 0x1234;
    joiner.SendMessageToServerGuaranteed(LinkupBytes(hello));
    REQUIRE(Exchange(host, joiner, [&] { return !hostReceived.empty(); }));
    auto hostOnJoiner = joiner.GetPlayer(host.MyPlayerID);
    REQUIRE(Exchange(host, joiner, [&] { return hostOnJoiner->VerifyList.empty(); }));
    REQUIRE_EQ(hostReceived.size(), size_t{1});
    CHECK_EQ(ReadLinkupMessage<MCFIValueMessage>(hostReceived[0]).Value, 0x1234u);
    CHECK_EQ(host.GetPlayer(joiner.MyPlayerID)->TotalPhysicalMemory, MCPort::TotalPhysicalMemory());

    // A file transfer (the original's announcement with its "name\directory", then a piece of the file) is dropped:
    // nothing is written and the game never sees it. The message after it arrives as usual.
    const std::filesystem::path dropped = MCFileSystem::ResolveWrite("mc_tests_dropped.bin");
    std::filesystem::remove(dropped);
    hostReceived.clear();
    std::array<uint8_t, 0x20> begin{};
    MCFIGuaranteedMessageHeader beginHeader;
    beginHeader.Header = LinkupHeader(MCLinkupMessageType::BeginFileTransfer, FIMSG_GUARANTEED);
    std::memcpy(begin.data(), &beginHeader, sizeof(beginHeader));
    constexpr std::string_view droppedName = "mc_tests_dropped.bin";
    std::memcpy(begin.data() + sizeof(beginHeader) + 1, droppedName.data(), droppedName.size());
    joiner.SendMessageToServerGuaranteed(begin);
    std::array<uint8_t, sizeof(MCFIGuaranteedMessageHeader) + 4> piece{};
    MCFIGuaranteedMessageHeader pieceHeader;
    pieceHeader.Header = LinkupHeader(MCLinkupMessageType::FileData, FIMSG_GUARANTEED);
    std::memcpy(piece.data(), &pieceHeader, sizeof(pieceHeader));
    piece[sizeof(pieceHeader) + 1] = 1;
    joiner.SendMessageToServerGuaranteed(piece);
    hello.Value = 0x5678;
    joiner.SendMessageToServerGuaranteed(LinkupBytes(hello));
    REQUIRE(Exchange(host, joiner, [&] { return !hostReceived.empty(); }));
    REQUIRE_EQ(hostReceived.size(), size_t{1});
    CHECK_EQ(ReadLinkupMessage<MCFIValueMessage>(hostReceived[0]).Value, 0x5678u);
    CHECK(!std::filesystem::exists(dropped));

    // Everyone knows the host's player, as DirectPlay marked the server player; a joiner's never is.
    CHECK(joiner.DirectPlay->IsSessionHostPlayer(host.MyPlayerID));
    CHECK(!joiner.DirectPlay->IsSessionHostPlayer(joiner.MyPlayerID));
    CHECK(host.DirectPlay->IsSessionHostPlayer(host.MyPlayerID));
    CHECK(!host.DirectPlay->IsSessionHostPlayer(joiner.MyPlayerID));
    CHECK(host.SpeaksForSession(host.MyPlayerID));
    CHECK(!host.SpeaksForSession(joiner.MyPlayerID));

    // A joiner that isn't the server can't run the session (issue #25): naming itself the server, removing the host
    // from the game, taking the host out of its group or sending more than a message holds all come to nothing, and
    // what it sends after them still arrives.
    hostReceived.clear();
    MCFIValueMessage takeOver;
    takeOver.Header = LinkupHeader(MCLinkupMessageType::NewServer, FIMSG_GUARANTEED);
    takeOver.Value = joiner.MyPlayerID;
    joiner.SendMessageToServerGuaranteed(LinkupBytes(takeOver));
    // (The removal goes straight through DirectPlay: one sent guaranteed takes a number the receiver never orders.)
    MCFIValueMessage remove;
    remove.Header = LinkupHeader(MCLinkupMessageType::PlayerRemoved, FIMSG_GUARANTEED);
    remove.Value = host.MyPlayerID;
    CHECK_EQ(joiner.DirectPlay->Send(joiner.MyPlayerID, host.MyPlayerID, 0, LinkupBytes(remove)), uint32_t{DP_OK});
    CHECK_EQ(joiner.DirectPlay->DeletePlayerFromGroup(group, host.MyPlayerID), uint32_t{DP_OK});
    std::vector<uint8_t> oversized(0x300, 0x55);
    SetLinkupHeader(oversized, 20);
    CHECK_EQ(joiner.DirectPlay->Send(joiner.MyPlayerID, host.MyPlayerID, 0, oversized), uint32_t{DP_OK});
    hello.Value = 0x9abc;
    joiner.SendMessageToServerGuaranteed(LinkupBytes(hello));
    REQUIRE(Exchange(host, joiner, [&] { return !hostReceived.empty(); }));
    REQUIRE_EQ(hostReceived.size(), size_t{1});
    CHECK_EQ(ReadLinkupMessage<MCFIValueMessage>(hostReceived[0]).Value, 0x9abcu);
    CHECK(host.IsHost);
    CHECK_EQ(host.ServerID, host.MyPlayerID);
    CHECK(host.MyPlayer() != nullptr);
    CHECK(host.MyPlayer()->IsInGroup(group));
    CHECK(host.GetGroup(group) != nullptr && std::ranges::contains(host.GetGroup(group)->Players, host.MyPlayerID));

    // The server role goes to the player with the most memory (over 100000): the joiner here.
    host.MyPlayer()->TotalPhysicalMemory = 1;
    host.GetPlayer(joiner.MyPlayerID)->TotalPhysicalMemory = 200000;
    host.SwitchServers();
    CHECK(!host.IsHost);
    CHECK_EQ(host.ServerID, joiner.MyPlayerID);
    REQUIRE(Exchange(host, joiner, [&] { return joiner.IsHost; }));
    CHECK_EQ(joiner.ServerID, joiner.MyPlayerID);

    // Port-only (Redux HD): the session itself is still the first host's, to close and to open: the server says it couldn't.
    CHECK(!joiner.LockSession());
    CHECK(!joiner.ReopenSession());

    // The joiner leaves: the host takes it off its list.
    CHECK(joiner.LeaveSession());
    CHECK(joiner.MyPlayer() == nullptr);
    REQUIRE(Exchange(host, joiner, [&] { return host.Players.size() == 1; }));
    CHECK(host.GetPlayer(host.MyPlayerID) != nullptr);
}

/// <summary>
/// Port fix (Redux HD): a game's free messages are topped up at each session it's in, as a rematch's rooms, each a
/// session, follow one another. Red before: each session added 900 more (450 KB), which stayed until the game closed.
/// </summary>
TEST_CASE("linkup: a game's free messages stay as many however many sessions it's in")
{
    constexpr int32_t Sessions = 3;
    MCTestContextScope scope;
    scope.Context().SetNet(std::make_unique<MCLoopbackTransport>());
    MCSessionManager host(TestApplication);

    for (int32_t session = 0; session < Sessions; session++)
    {
        host.ConnectTcp("127.0.0.1:29873");
        MCFidpSession hosted(TestApplication);
        hosted.SetName("Rematch");
        REQUIRE_EQ(host.HostSession(hosted, "Host"), 0);
        CHECK_EQ(host.FreeMessages(), MCSessionManager::MessagesKeptFree);
        CHECK(host.LeaveSession());
    }
}

/// <summary>
/// Port-only (Redux HD): a host that ends its session (its battle over), its joiner sending on before it reads the
/// end, over the system's own sockets (only they reset a link closed with bytes unread): the host's session manager
/// keeps the joiner's link open after the session's DirectPlay object goes (MCSessionManager::PumpClosed), so the joiner
/// reads that the session ends and doesn't take it over, and lets the link go once the joiner closes its end.
/// (Destroyed with the session, the link was closed with the joiner's bytes unread, which reset it; on Windows the
/// joiner then lost the word that the session ends, and took it over.)
/// </summary>
TEST_CASE("linkup: a host that ends its session keeps its joiner's link until the joiner reads that it ends")
{
    // Long enough for bytes sent on the loopback to reach the other end's computer.
    constexpr uint32_t ArrivesMs = 100;
    constexpr std::string_view address = "127.0.0.1:28995";

    MCSessionManager host(TestApplication);
    host.ConnectTcp(address);
    MCFidpSession hosted(TestApplication);
    hosted.SetName("Solaris VII");
    REQUIRE_EQ(host.HostSession(hosted, "Commander"), 0);

    MCSessionManager joiner(TestApplication);
    joiner.ConnectTcp(address);
    const std::shared_ptr<MCFidpSession> found = FindSession(host, joiner);
    REQUIRE(found != nullptr);
    const _GUID instance = found->SessionDesc.guidInstance;
    REQUIRE_EQ(WhilePumping(host, [&] { return joiner.JoinSession(instance, "Guest"); }), 0);
    REQUIRE(Exchange(host, joiner, [&] { return joiner.HasPlayerNumber; }));

    std::vector<uint32_t> joinerSystem;
    joiner.SystemCallback = [&](MCFidpMessage& msg)
    { joinerSystem.push_back(ReadLinkupMessage<DPMSG_GENERIC>(msg.Bytes()).dwType); };
    MCFIValueMessage hello;
    hello.Header = FIMSG_GUARANTEED | 20;
    joiner.SendMessageToServerGuaranteed(LinkupBytes(hello));
    SDL_Delay(ArrivesMs);
    // The battle over: the session ends for everyone (MCDirectPlay::Close), not handed on.
    host.HandsOn = false;
    CHECK(host.LeaveSession());
    CHECK(host.KeepsClosedLinks());
    joiner.SendMessageToServerGuaranteed(LinkupBytes(hello));
    SDL_Delay(ArrivesMs);

    // Only Windows throws away what the joiner hadn't read when its link resets, so only there does a host that
    // closes the link at once fail these two; the check above fails on every system.
    REQUIRE(Exchange(host, joiner, [&] { return !joinerSystem.empty(); }));
    CHECK(joinerSystem == std::vector<uint32_t>{uint32_t{DPSYS_SESSIONLOST}});
    CHECK(!joiner.IsHost);

    // The joiner's game leaving the lost session closes its end: the host lets the link go.
    CHECK(host.KeepsClosedLinks());
    CHECK(joiner.LeaveSession());
    CHECK(Exchange(host, joiner, [&] { return !host.KeepsClosedLinks(); }));
}

/// <summary>
/// Port fix (Redux HD): a game whose HOST GAME failed (another program holds the port) then joins a room as its guest.
/// Red before: it still took itself for a host, so it gave itself the host's number and heard nothing the host said: the
/// room looked joined, and never worked.
/// </summary>
TEST_CASE("linkup: a game that couldn't host then joins another's session as a guest")
{
    constexpr std::string_view address = "127.0.0.1:29690";
    MCTestContextScope scope;
    scope.Context().SetNet(std::make_unique<MCLoopbackTransport>());
    MCSessionManager host(TestApplication);
    host.ConnectTcp(address);
    MCFidpSession hosted(TestApplication);
    hosted.SetName("Port taken");
    REQUIRE_EQ(host.HostSession(hosted, "Host"), 0);

    MCSessionManager guest(TestApplication);
    guest.ConnectTcp(address);
    REQUIRE(guest.HostSession(hosted, "Guest") != 0);
    CHECK(!guest.IsHost);

    const std::shared_ptr<MCFidpSession> found = FindSession(host, guest);
    REQUIRE(found != nullptr);
    const _GUID instance = found->SessionDesc.guidInstance;
    REQUIRE_EQ(WhilePumping(host, [&] { return guest.JoinSession(instance, "Guest"); }), 0);
    CHECK(Exchange(host, guest, [&] { return guest.HasPlayerNumber; }));
    CHECK_EQ(guest.ServerID, host.MyPlayerID);
    CHECK_EQ(guest.MyPlayer()->PlayerNumber, 1);
}

/// <summary>
/// Port fix (Redux HD): the game back in a room its menus opened (after an update) is the menus' again: the next room it
/// joins, as after a rematch another player hosts, is found whatever its name. Red before: only one named as the first
/// host's was, so the join never found it.
/// </summary>
TEST_CASE("linkup: a room the menus opened doesn't leave its name on the next room's join")
{
    constexpr std::string_view address = "127.0.0.1:29691";
    constexpr int32_t MostTries = 200;
    MCTestContextScope scope;
    scope.Context().SetNet(std::make_unique<MCLoopbackTransport>());
    const MCLobbyLaunchArgs kept = LobbyLaunchArgs;
    MCSessionManager host(TestApplication);
    host.ConnectTcp(address);
    MCFidpSession hosted(TestApplication);
    hosted.SetName("Ann's game");
    REQUIRE_EQ(host.HostSession(hosted, "Ann"), 0);

    LobbyLaunchArgs = {.Active = true, .SessionName = "Bob's game", .Rejoin = true, .FromMenus = true};
    MCLobbyUpdate::BackToMenus();
    MCSessionManager guest(TestApplication);
    guest.ConnectTcp(address);
    MCLobbyJoin tried = MCLobbyJoin::NoRoom;

    for (int32_t tries = 0; tries < MostTries && tried != MCLobbyJoin::Joined; tries++)
    {
        host.DirectPlay->Pump();
        tried = guest.TryLobbyJoin("Guest", false);
        SDL_Delay(1);
    }

    CHECK(tried == MCLobbyJoin::Joined);
    LobbyLaunchArgs = kept;
}

/// <summary>
/// A session holds six players, so only a host that breaks the rules can announce a seventh: a joiner leaves it out and
/// plays on. The original ended the game ("Could not connect to game."); fuzzing the joiner found it (4 Nov).
/// </summary>
TEST_CASE("linkup: a joiner leaves out a seventh player a host announces, where the original's game quit")
{
    MCTestContextScope scope;
    scope.Context().SetNet(std::make_unique<MCLoopbackTransport>());
    constexpr std::string_view address = "127.0.0.1:28891";
    // The host's player and the joiner's take numbers 0 and 1; these take 2 to 5, and the last is the seventh.
    constexpr int32_t extraPlayers = MaxLinkupPlayers - 1;

    MCSessionManager host(TestApplication);
    host.ConnectTcp(address);
    MCFidpSession hosted(TestApplication);
    hosted.SetName("Solaris VII");
    // The rule broken: the host's DirectPlay takes more players than a session holds.
    hosted.SessionDesc.dwMaxPlayers = MaxLinkupPlayers + 2;
    REQUIRE_EQ(host.HostSession(hosted, "Commander"), 0);

    MCSessionManager joiner(TestApplication);
    joiner.ConnectTcp(address);
    const std::shared_ptr<MCFidpSession> found = FindSession(host, joiner);
    REQUIRE(found != nullptr);
    const _GUID instance = found->SessionDesc.guidInstance;
    REQUIRE_EQ(WhilePumping(host, [&] { return joiner.JoinSession(instance, "Guest"); }), 0);
    REQUIRE(Exchange(host, joiner, [&] { return joiner.HasPlayerNumber; }));

    std::vector<std::vector<uint8_t>> joinerReceived;
    joiner.ApplicationCallback = [&](MCFidpMessage& msg)
    { joinerReceived.emplace_back(msg.Bytes().begin(), msg.Bytes().end()); };

    // More players on the host's machine, then a message: when it arrives, the joiner has handled every player.
    std::vector<uint32_t> extras;

    for (int32_t i = 0; i < extraPlayers; i++)
    {
        uint32_t id = 0;
        REQUIRE_EQ(host.DirectPlay->CreatePlayer(id, Name("Extra " + std::to_string(i)), {}, 0), DP_OK);
        extras.push_back(id);
    }

    MCFIValueMessage after;
    after.Header = 20;
    after.Value = 0x7777;
    host.SendMessageToGroup(0, LinkupBytes(after));
    REQUIRE(Exchange(host, joiner, [&] { return !joinerReceived.empty(); }));
    CHECK_EQ(ReadLinkupMessage<MCFIValueMessage>(joinerReceived.front()).Value, 0x7777u);

    CHECK_EQ(joiner.Players.size(), static_cast<size_t>(MaxLinkupPlayers));
    CHECK(joiner.GetPlayer(extras.back()) == nullptr);
    CHECK(joiner.MyPlayer() != nullptr);

    for (int32_t i = 0; i + 1 < extraPlayers; i++)
    {
        const std::shared_ptr<MCFidpPlayer> listed = joiner.GetPlayer(extras[static_cast<size_t>(i)]);
        REQUIRE(listed != nullptr);
        CHECK_EQ(listed->PlayerNumber, i + 2);
    }
}

/// <summary>
/// Port-only (Redux HD): the host's game gone without a word (its machine off), DirectPlay's stand-in rolls the session
/// over to Ann's machine, the earliest joined (MCDirectPlay.h), and on every machine left Ann's player is the next
/// server, though the host's pings had ranked Cat's first: the server and the hub stay one machine. The players keep
/// their numbers and groups, and a guaranteed message reaches the new server.
/// </summary>
TEST_CASE("linkup: the host's game gone, the machine the session rolls over to has the next server, numbers kept")
{
    MCTestContextScope scope;
    scope.Context().SetNet(std::make_unique<MCLoopbackTransport>());
    constexpr std::string_view address = "127.0.0.1:28966";
    std::optional<MCSessionManager> host(std::in_place, TestApplication);
    host->ConnectTcp(address);
    MCFidpSession hosted(TestApplication);
    hosted.SetName("Rolling");
    REQUIRE_EQ(host->HostSession(hosted, "Bob"), 0);
    uint32_t group = 0;
    host->CreateGroup(group, "InnerSphereGroup", {}, 0);
    CHECK(host->AddPlayerToGroup(group, 0));

    MCSessionManager ann(TestApplication);
    MCSessionManager cat(TestApplication);

    for (MCSessionManager& joiner : {std::ref(ann), std::ref(cat)})
    {
        joiner.ConnectTcp(address);
        const std::shared_ptr<MCFidpSession> found = FindSession(*host, joiner);
        REQUIRE(found != nullptr);
        const _GUID instance = found->SessionDesc.guidInstance;
        REQUIRE_EQ(WhilePumping(*host, [&] { return joiner.JoinSession(instance, &joiner == &ann ? "Ann" : "Cat"); }),
                   0);
        REQUIRE(Exchange(*host, joiner, [&] { return joiner.HasPlayerNumber; }));
    }

    CHECK(ann.AddPlayerToGroup(group, 0));
    const uint32_t bob = host->MyPlayerID;
    REQUIRE(Exchange(ann, cat,
                     [&]
                     {
                         host->ProcessMessages();
                         const auto annOnCat = cat.GetPlayer(ann.MyPlayerID);
                         return ann.Players.size() == 3 && cat.Players.size() == 3 && annOnCat != nullptr &&
                                annOnCat->IsInGroup(group);
                     }));
    CHECK_EQ(ann.MyPlayer()->PlayerNumber, 1);
    CHECK_EQ(cat.MyPlayer()->PlayerNumber, 2);

    // The host's pings ranked Cat's machine the fastest: the original's choice would be Cat.
    ann.PlayersByLatency = {0, 2, 1, 3, 4, 5};
    cat.PlayersByLatency = {0, 2, 1, 3, 4, 5};
    host.reset();

    REQUIRE(
        Exchange(ann, cat, [&] { return ann.IsHost && cat.ServerID == ann.MyPlayerID && cat.Players.size() == 2; }));
    CHECK_EQ(ann.ServerID, ann.MyPlayerID);
    CHECK(!cat.IsHost);
    CHECK(ann.GetPlayer(bob) == nullptr);
    CHECK(ann.SpeaksForSession(ann.MyPlayerID));
    CHECK(cat.SpeaksForSession(ann.MyPlayerID));
    CHECK_EQ(cat.GetPlayer(ann.MyPlayerID)->PlayerNumber, 1);
    CHECK_EQ(ann.GetPlayer(cat.MyPlayerID)->PlayerNumber, 2);
    REQUIRE(ann.GetGroup(group) != nullptr);
    CHECK(std::ranges::contains(ann.GetGroup(group)->Players, ann.MyPlayerID));
    CHECK(cat.GetPlayer(ann.MyPlayerID)->IsInGroup(group));

    std::vector<std::vector<uint8_t>> annReceived;
    ann.ApplicationCallback = [&](MCFidpMessage& msg)
    { annReceived.emplace_back(msg.Bytes().begin(), msg.Bytes().end()); };
    MCFIValueMessage hello;
    hello.Header = FIMSG_GUARANTEED | 20;
    hello.Value = 0x2468;
    cat.SendMessageToServerGuaranteed(LinkupBytes(hello));
    REQUIRE(Exchange(ann, cat, [&] { return !annReceived.empty(); }));
    CHECK_EQ(ReadLinkupMessage<MCFIValueMessage>(annReceived[0]).Value, 0x2468u);
}

/// <summary>
/// Port-only (Redux HD): a full room's host gone, its session rolled over to Ann's machine with the five players'
/// numbers kept (1 to 5): the next player to join takes the host's number 0, and the room has its six again. The
/// original's search began at 1, so the newcomer was numbered 6, past the six a session holds, and left out.
/// </summary>
TEST_CASE("linkup: after a rollover the next joiner takes the old host's number 0, so a full room fills again")
{
    MCTestContextScope scope;
    scope.Context().SetNet(std::make_unique<MCLoopbackTransport>());
    constexpr std::string_view address = "127.0.0.1:29273";
    // A search of the network on the port (the process's own network reaches every machine on it): the session's hub
    // is Ann's machine after the rollover, on its own port.
    constexpr std::string_view search = ":29273";
    constexpr auto RoomSize = static_cast<size_t>(MaxLinkupPlayers);
    constexpr size_t GuestCount = RoomSize - 1;
    constexpr std::array<std::string_view, GuestCount> names = {"Ann", "Cat", "Dan", "Eve", "Fay"};
    constexpr int32_t Rounds = 400;
    constexpr uint32_t RoundMs = 5;
    std::optional<MCSessionManager> host(std::in_place, TestApplication);
    host->ConnectTcp(address);
    MCFidpSession hosted(TestApplication);
    hosted.SetName("Rolling full");
    REQUIRE_EQ(host->HostSession(hosted, "Bob"), 0);
    std::array<std::optional<MCSessionManager>, GuestCount> guests;
    std::optional<MCSessionManager> gus;

    // Every machine handles what it was sent until done (at most two seconds).
    const auto everyone = [&](const std::function<bool()>& done)
    {
        for (int32_t round = 0; round < Rounds; round++)
        {
            for (std::optional<MCSessionManager>& machine : guests)
            {
                if (machine.has_value())
                {
                    machine->ProcessMessages();
                }
            }

            if (host.has_value())
            {
                host->ProcessMessages();
            }

            if (gus.has_value())
            {
                gus->ProcessMessages();
            }

            if (done())
            {
                return true;
            }

            SDL_Delay(RoundMs);
        }

        return false;
    };

    // Five guests fill the room's six places, numbered 1 to 5.
    for (size_t index = 0; index < GuestCount; index++)
    {
        MCSessionManager& guest = guests.at(index).emplace(TestApplication);
        guest.ConnectTcp(address);
        const std::shared_ptr<MCFidpSession> found = FindSession(*host, guest);
        REQUIRE(found != nullptr);
        const _GUID instance = found->SessionDesc.guidInstance;
        REQUIRE_EQ(WhilePumping(*host, [&] { return guest.JoinSession(instance, names.at(index)); }), 0);
        REQUIRE(everyone([&] { return guest.HasPlayerNumber; }));
        CHECK_EQ(guest.MyPlayer()->PlayerNumber, static_cast<int32_t>(index + 1));
    }

    REQUIRE(everyone(
        [&]
        {
            return std::ranges::all_of(guests, [](const std::optional<MCSessionManager>& guest)
                                       { return guest->Players.size() == RoomSize; });
        }));

    // The host's game gone: the session rolls over to Ann's machine, the earliest joined, each number kept.
    host.reset();
    MCSessionManager& ann = *guests.front();
    REQUIRE(everyone(
        [&]
        {
            return ann.IsHost &&
                   std::ranges::all_of(
                       guests, [&](const std::optional<MCSessionManager>& guest)
                       { return guest->ServerID == ann.MyPlayerID && guest->Players.size() == GuestCount; });
        }));
    CHECK_EQ(ann.MyPlayer()->PlayerNumber, 1);

    // Gus finds the room, Ann's now: numbered 0, the old host's, and listed on every machine.
    MCSessionManager& joiner = gus.emplace(TestApplication);
    joiner.ConnectTcp(search);
    const std::shared_ptr<MCFidpSession> found = FindSession(ann, joiner);
    REQUIRE(found != nullptr);
    const _GUID instance = found->SessionDesc.guidInstance;
    REQUIRE_EQ(WhilePumping(ann, [&] { return joiner.JoinSession(instance, "Gus"); }), 0);
    CHECK(everyone([&] { return joiner.HasPlayerNumber; }));
    REQUIRE(joiner.MyPlayer() != nullptr);
    CHECK_EQ(joiner.MyPlayer()->PlayerNumber, 0);
    REQUIRE(ann.GetPlayer(joiner.MyPlayerID) != nullptr);
    CHECK_EQ(ann.GetPlayer(joiner.MyPlayerID)->PlayerNumber, 0);
    CHECK(everyone(
        [&]
        {
            return std::ranges::all_of(guests, [](const std::optional<MCSessionManager>& guest)
                                       { return guest->Players.size() == RoomSize; });
        }));
}

/// <summary>
/// OB-282: every guaranteed message from one player that a receive pass finds is taken and verified in that pass,
/// however many: 1998's took 40 (0x28, what one verify holds) and refused the rest, which their sender resent 1.5 s
/// later, and a next burst found more than the 128 a sender holds unverified and removed the receiver from the game.
/// Each verify still holds at most 40. First found by bertbargo1-YES's MechCommanderCoop.
/// </summary>
TEST_CASE("linkup: a burst of guaranteed messages is taken whole in one receive pass, and the next after it (OB-282)")
{
    MCTestContextScope scope;
    scope.Context().SetNet(std::make_unique<MCLoopbackTransport>());
    // Over the 40 one verify holds; two bursts are over the 128 a sender holds unverified.
    constexpr uint32_t Burst = 100;
    constexpr uint32_t Bursts = 2;
    MCSessionManager host(TestApplication);
    MCSessionManager guest(TestApplication);
    const std::shared_ptr<MCFidpPlayer> guestOnHost = HostWithGuest(host, guest, "127.0.0.1:29130");
    std::vector<uint32_t> received;
    guest.ApplicationCallback = [&received](MCFidpMessage& msg) { KeepBurstValue(msg, received); };
    const auto unverified = [&guestOnHost]
    {
        return std::ranges::count_if(guestOnHost->VerifyList, [](const std::shared_ptr<MCFidpMessage>& msg)
                                     { return msg->Type() == BurstType; });
    };

    for (uint32_t burst = 0; burst < Bursts; burst++)
    {
        // The host sends a burst in one frame; the guest's next pass takes all of it, in order, and the host's next
        // pass is told of every one: none waits for a resend, and the guest stays in the game.
        for (uint32_t index = 0; index < Burst; index++)
        {
            SendBurstMessage(host, guest, burst * Burst + index);
        }

        CHECK(guestOnHost->HasPlayerNumber);
        guest.ProcessMessages();
        CHECK(received == InOrder((burst + 1) * Burst));
        host.ProcessMessages();
        CHECK_EQ(unverified(), 0);
    }
}

namespace
{
    /// <summary><paramref name="count"/> burst messages, valued from <paramref name="first"/>, as a co-op image's pieces are made.</summary>
    std::vector<std::vector<uint8_t>> BurstPieces(uint32_t count, uint32_t first = 0)
    {
        std::vector<std::vector<uint8_t>> pieces;

        for (uint32_t index = 0; index < count; index++)
        {
            MCFIValueMessage message;
            message.Header = FIMSG_GUARANTEED | BurstType;
            message.Value = first + index;
            const std::span<uint8_t> bytes = LinkupBytes(message);
            pieces.emplace_back(bytes.begin(), bytes.end());
        }

        return pieces;
    }

    /// <summary>A second guest, <paramref name="other"/>, in the session <paramref name="host"/> hosts at <paramref name="address"/>.</summary>
    std::shared_ptr<MCFidpPlayer> JoinSecond(MCSessionManager& host, MCSessionManager& guest, MCSessionManager& other,
                                             std::string_view address)
    {
        other.ConnectTcp(address);
        const std::shared_ptr<MCFidpSession> found = FindSession(host, other);
        REQUIRE(found != nullptr);
        const _GUID instance = found->SessionDesc.guidInstance;
        REQUIRE_EQ(WhilePumping(host, [&] { return other.JoinSession(instance, "Other"); }), 0);
        REQUIRE(Exchange(host, other,
                         [&]
                         {
                             guest.ProcessMessages();
                             return other.HasPlayerNumber && guest.Players.size() == host.Players.size();
                         }));
        std::shared_ptr<MCFidpPlayer> otherOnHost = host.GetPlayer(other.MyPlayerID);
        REQUIRE(otherOnHost != nullptr);
        return otherOnHost;
    }
}

/// <summary>
/// Port-only (Redux HD; the workspace's SPEC-coop.md, "Seats and the save"): messages sent in turn, as a co-op save's
/// pieces are (<c>SendInTurn</c>), reach an answering player over its frames, however many: 400 here, a save of 180 KB
/// (about 34 'Mechs a seat for three seats). It never holds more than the room unverified; what is sent it after them,
/// alone or to everyone, comes after them, all in order. After bertbargo1-YES's MechCommanderCoop's test.
/// </summary>
TEST_CASE("linkup: messages sent in turn all reach an answering player, in order, what's sent after them last")
{
    MCTestContextScope scope;
    scope.Context().SetNet(std::make_unique<MCLoopbackTransport>());
    constexpr uint32_t Count = 400;
    MCSessionManager host(TestApplication);
    MCSessionManager guest(TestApplication);
    const std::shared_ptr<MCFidpPlayer> guestOnHost = HostWithGuest(host, guest, "127.0.0.1:29131");
    std::vector<uint32_t> received;
    guest.ApplicationCallback = [&received](MCFidpMessage& msg) { KeepBurstValue(msg, received); };

    host.SendInTurn(guest.MyPlayerID, BurstPieces(Count));
    CHECK_EQ(guestOnHost->VerifyCountDifference(), MCSessionManager::RoomInTurn);
    CHECK_EQ(guestOnHost->Waiting.size(), static_cast<size_t>(Count - MCSessionManager::RoomInTurn));
    // One to it alone, then one to everyone, then two more in turn.
    SendBurstMessage(host, guest, Count);
    std::vector<uint8_t> toAll = BurstPieces(1, Count + 1).front();
    host.SendMessageToGroup(0, toAll);
    host.SendInTurn(guest.MyPlayerID, BurstPieces(2, Count + 2));
    int32_t mostUnverified = 0;
    REQUIRE(Exchange(host, guest,
                     [&]
                     {
                         mostUnverified = std::max(mostUnverified, guestOnHost->VerifyCountDifference());
                         return received.size() >= Count + 4;
                     }));
    CHECK(received == InOrder(Count + 4));
    CHECK(mostUnverified <= MCSessionManager::RoomInTurn);
    CHECK(guestOnHost->Waiting.empty());
    CHECK(guestOnHost->HasPlayerNumber);
}

namespace
{
    /// <summary>The passes of the network in which what a game sent, or its going, has surely come (in this process).</summary>
    constexpr int32_t PassesToHear = 10;
}

/// <summary>
/// H010: while a guest's window is held (HoldMessages) its host's messages are verified, more of them than the numbers
/// they have, and none is acted on: they're handed over in order afterwards, all of them. The host leaving in a hold is
/// heard of after it too, behind what it had sent in the frames before. Red before: every leaving was acted on ahead of
/// every message of the hold, and what the leaver had sent went unread.
/// </summary>
TEST_CASE("linkup: messages that come while the window is held are answered then, and acted on afterwards, in order")
{
    MCTestContextScope scope;
    scope.Context().SetNet(std::make_unique<MCLoopbackTransport>());
    constexpr uint32_t Bursts = 6;
    constexpr uint32_t EachBurst = 100;
    constexpr int32_t MostPasses = 400;
    std::optional<MCSessionManager> host(std::in_place, TestApplication);
    MCSessionManager guest(TestApplication);
    const std::shared_ptr<MCFidpPlayer> guestOnHost = HostWithGuest(*host, guest, "127.0.0.1:29139");
    const uint32_t hostId = host->MyPlayerID;
    std::vector<uint32_t> received;
    guest.ApplicationCallback = [&received](MCFidpMessage& msg) { KeepBurstValue(msg, received); };
    const auto holdUntil = [&](auto&& done)
    {
        for (int32_t pass = 0; pass < MostPasses && !done(); pass++)
        {
            if (host.has_value())
            {
                host->ProcessMessages();
            }

            guest.HoldMessages();
            SDL_Delay(5);
        }

        return done();
    };

    for (uint32_t burst = 0; burst < Bursts; burst++)
    {
        for (uint32_t i = 0; i < EachBurst; i++)
        {
            SendBurstMessage(*host, guest, burst * EachBurst + i);
        }

        REQUIRE(holdUntil([&] { return guestOnHost->VerifyList.empty(); }));
        REQUIRE(guestOnHost->HasPlayerNumber);
        CHECK(received.empty());
    }

    guest.ProcessMessages();
    CHECK(received == InOrder(Bursts * EachBurst));

    SendBurstMessage(*host, guest, Bursts * EachBurst);
    REQUIRE(holdUntil([&] { return guestOnHost->VerifyList.empty(); }));
    host->LeaveSession();
    host.reset();
    int32_t passes = 0;
    REQUIRE(holdUntil([&] { return ++passes > PassesToHear; }));
    CHECK(guest.GetPlayer(hostId) != nullptr);
    guest.ProcessMessages();
    CHECK(guest.GetPlayer(hostId) == nullptr);
    CHECK(received == InOrder(Bursts * EachBurst + 1));
}

/// <summary>
/// Port-only (Redux HD): a host's last word to its guest (REMATCH's, say), then the end of its session, both while the
/// guest's window is held: the word is acted on, then the session's end, and nothing of that session after it. Red before:
/// the end came first, and the word went unread: a guest who held the window as its host went on to a REMATCH lost it.
/// </summary>
TEST_CASE("linkup: a host's last word while the window is held is acted on before the end of its session")
{
    MCTestContextScope scope;
    scope.Context().SetNet(std::make_unique<MCLoopbackTransport>());
    std::optional<MCSessionManager> host(std::in_place, TestApplication);
    MCSessionManager guest(TestApplication);
    const std::shared_ptr<MCFidpPlayer> guestOnHost = HostWithGuest(*host, guest, "127.0.0.1:29141");
    std::vector<uint32_t> received;
    std::optional<size_t> receivedAtEnd;
    guest.ApplicationCallback = [&received](MCFidpMessage& msg) { KeepBurstValue(msg, received); };
    guest.SystemCallback = [&](MCFidpMessage& msg)
    {
        if (ReadLinkupMessage<DPMSG_GENERIC>(msg.Buffer()).dwType == DPSYS_SESSIONLOST)
        {
            receivedAtEnd = received.size();
        }
    };

    SendBurstMessage(*host, guest, 0);

    for (int32_t pass = 0; pass < PassesToHear; pass++)
    {
        host->ProcessMessages();
        guest.HoldMessages();
    }

    REQUIRE(guestOnHost->VerifyList.empty());
    host->HandsOn = false;
    host->LeaveSession();
    host.reset();

    for (int32_t pass = 0; pass < PassesToHear; pass++)
    {
        guest.HoldMessages();
    }

    CHECK(received.empty());
    CHECK(!receivedAtEnd.has_value());
    guest.ProcessMessages();
    CHECK(received == InOrder(1));
    CHECK(receivedAtEnd == std::optional<size_t>(1));
}

/// <summary>
/// Port-only (Redux HD): the same with the word and the session's end read in one pass, the window held or not: the word is
/// acted on, then the end, unless the word had the guest leave, whose session is over then without it. Red before: a
/// pass's system messages all went first, the session's end with them, and the word went unread.
/// </summary>
TEST_CASE("linkup: a host's last word read together with the end of its session is acted on before it")
{
    enum class Guest
    {
        Plays,
        HoldsItsWindow,
        LeavesOnTheWord,
    };

    for (const Guest how : {Guest::Plays, Guest::HoldsItsWindow, Guest::LeavesOnTheWord})
    {
        MCTestContextScope scope;
        scope.Context().SetNet(std::make_unique<MCLoopbackTransport>());
        std::optional<MCSessionManager> host(std::in_place, TestApplication);
        MCSessionManager guest(TestApplication);
        HostWithGuest(*host, guest, "127.0.0.1:29144");
        std::vector<uint32_t> received;
        std::vector<size_t> receivedAtEnd;
        guest.ApplicationCallback = [&](MCFidpMessage& msg)
        {
            KeepBurstValue(msg, received);

            if (how == Guest::LeavesOnTheWord)
            {
                guest.LeaveSession();
            }
        };

        guest.SystemCallback = [&](MCFidpMessage& msg)
        {
            if (ReadLinkupMessage<DPMSG_GENERIC>(msg.Buffer()).dwType == DPSYS_SESSIONLOST)
            {
                receivedAtEnd.push_back(received.size());
            }
        };

        // All of it waits for the guest's next pass.
        SendBurstMessage(*host, guest, 0);
        host->ProcessMessages();
        host->HandsOn = false;
        host->LeaveSession();
        host.reset();

        if (how == Guest::HoldsItsWindow)
        {
            guest.HoldMessages();
            CHECK(received.empty());
            CHECK(receivedAtEnd.empty());
        }

        guest.ProcessMessages();
        CHECK(received == InOrder(1));
        CHECK((receivedAtEnd == (how == Guest::LeavesOnTheWord ? std::vector<size_t>{} : std::vector<size_t>{1})));
    }
}

/// <summary>
/// Port fix (Redux HD): a host's last word (the match's end) and its leaving the session to its guest, both read in one
/// pass: the word is acted on, then the leaving. A word that has the guest leave takes the rest along: the next word, the
/// leaving and the session with them. Red before: the leaving came first, and the word went unread.
/// </summary>
TEST_CASE("linkup: a host's last word read together with its leaving is acted on before it")
{
    for (const bool leaves : {false, true})
    {
        MCTestContextScope scope;
        scope.Context().SetNet(std::make_unique<MCLoopbackTransport>());
        std::optional<MCSessionManager> host(std::in_place, TestApplication);
        MCSessionManager guest(TestApplication);
        HostWithGuest(*host, guest, "127.0.0.1:29150");
        std::vector<uint32_t> received;
        std::vector<size_t> receivedAtLeave;
        guest.ApplicationCallback = [&](MCFidpMessage& msg)
        {
            KeepBurstValue(msg, received);

            if (leaves)
            {
                guest.LeaveSession();
            }
        };

        guest.SystemCallback = [&](MCFidpMessage& msg)
        {
            if (ReadLinkupMessage<DPMSG_GENERIC>(msg.Buffer()).dwType == DPSYS_DESTROYPLAYERORGROUP)
            {
                receivedAtLeave.push_back(received.size());
            }
        };

        // All of it waits for the guest's next pass.
        SendBurstMessage(*host, guest, 0);
        SendBurstMessage(*host, guest, 1);
        host->ProcessMessages();
        REQUIRE(host->HandsOn);
        host->LeaveSession();
        host.reset();
        guest.ProcessMessages();
        CHECK(received == InOrder(leaves ? 1 : 2));
        CHECK((receivedAtLeave == (leaves ? std::vector<size_t>{} : std::vector<size_t>{2})));
        CHECK_EQ(guest.IsHost, !leaves);
        CHECK_EQ(guest.MyPlayerID == 0, leaves);
    }
}

/// <summary>
/// Port-only (Redux HD): a guest leaves its session with what came while its window was held not acted on yet: none of it
/// is, then or in the next session. Red before: the first of it was, with no session to act on it in.
/// </summary>
TEST_CASE("linkup: what came while the window was held goes with the session a guest leaves")
{
    MCTestContextScope scope;
    scope.Context().SetNet(std::make_unique<MCLoopbackTransport>());
    MCSessionManager host(TestApplication);
    MCSessionManager guest(TestApplication);
    const std::shared_ptr<MCFidpPlayer> guestOnHost = HostWithGuest(host, guest, "127.0.0.1:29142");
    std::vector<uint32_t> received;
    guest.ApplicationCallback = [&received](MCFidpMessage& msg) { KeepBurstValue(msg, received); };
    SendBurstMessage(host, guest, 0);
    SendBurstMessage(host, guest, 1);

    for (int32_t pass = 0; pass < PassesToHear; pass++)
    {
        host.ProcessMessages();
        guest.HoldMessages();
    }

    REQUIRE(guestOnHost->VerifyList.empty());
    CHECK_EQ(guest.HeldInOrder.size(), size_t{2});
    REQUIRE(guest.LeaveSession());
    guest.ProcessMessages();
    CHECK(received.empty());
    CHECK(guest.HeldInOrder.empty());
}

/// <summary>
/// Port-only (Redux HD; the release 16 review): a player that stops answering holds up neither the host's frames nor the
/// other player's messages; what waits for it never passes the room, and once it has verified nothing for the patience
/// it's removed from the game. The host waited on it, 5 s a send, then passed the linkup's window.
/// </summary>
TEST_CASE("linkup: a player that stops answering holds up no one, and is removed after its patience")
{
    MCTestContextScope scope;
    scope.Context().SetNet(std::make_unique<MCLoopbackTransport>());
    constexpr uint32_t Count = 300;
    constexpr uint64_t PatienceMs = 400;
    constexpr std::string_view Address = "127.0.0.1:29132";
    MCSessionManager host(TestApplication);
    MCSessionManager guest(TestApplication);
    MCSessionManager silent(TestApplication);
    HostWithGuest(host, guest, Address);
    const std::shared_ptr<MCFidpPlayer> silentOnHost = JoinSecond(host, guest, silent, Address);
    host.StallPatienceMs = PatienceMs;
    std::vector<uint32_t> received;
    guest.ApplicationCallback = [&received](MCFidpMessage& msg) { KeepBurstValue(msg, received); };

    // The silent one handles nothing from here on. Nothing here waits for it.
    const auto start = std::chrono::steady_clock::now();
    host.SendInTurn(silent.MyPlayerID, BurstPieces(Count));
    host.SendInTurn(guest.MyPlayerID, BurstPieces(Count));
    REQUIRE(Exchange(host, guest, [&] { return received.size() >= Count; }));
    CHECK(received == InOrder(Count));
    CHECK(!silentOnHost->Waiting.empty());
    CHECK(silentOnHost->VerifyCountDifference() <= MCSessionManager::RoomInTurn);
    CHECK(silentOnHost->HasPlayerNumber);

    REQUIRE(Exchange(host, guest, [&] { return !silentOnHost->HasPlayerNumber; }));
    CHECK(std::chrono::steady_clock::now() - start >= std::chrono::milliseconds(PatienceMs));
    CHECK(silentOnHost->Waiting.empty());
    // Sent nothing more, the others still in.
    host.SendInTurn(silent.MyPlayerID, BurstPieces(1));
    CHECK(silentOnHost->Waiting.empty());
    CHECK(host.GetPlayer(guest.MyPlayerID)->HasPlayerNumber);
}

/// <summary>
/// Port fix (Redux HD): a player removed for the 128 messages it holds unanswered has its link ended too, once it has had
/// the time to hear why: every game hears it leave, as one that dropped out, so who is ready is asked again and its units
/// go to a teammate. Red before: it stayed one of the session's players, in number only.
/// </summary>
TEST_CASE("linkup: a player removed for its unanswered messages leaves the session on every game")
{
    MCTestContextScope scope;
    scope.Context().SetNet(std::make_unique<MCLoopbackTransport>());
    constexpr uint32_t PastTheWindow = 129;
    constexpr std::string_view Address = "127.0.0.1:29733";
    MCSessionManager host(TestApplication);
    MCSessionManager guest(TestApplication);
    MCSessionManager silent(TestApplication);
    HostWithGuest(host, guest, Address);
    const std::shared_ptr<MCFidpPlayer> silentOnHost = JoinSecond(host, guest, silent, Address);

    // The silent one handles nothing from here on.
    for (uint32_t index = 0; index < PastTheWindow; index++)
    {
        SendBurstMessage(host, silent, index);
    }

    CHECK(!silentOnHost->HasPlayerNumber);
    const auto gone = [&]
    { return host.GetPlayer(silent.MyPlayerID) == nullptr && guest.GetPlayer(silent.MyPlayerID) == nullptr; };
    // (The farewell's time is one exchange's.)
    CHECK((Exchange(host, guest, gone) || Exchange(host, guest, gone)));
    CHECK(host.GetPlayer(guest.MyPlayerID) != nullptr);
}

/// <summary>
/// Port-only (Redux HD): what stops the game in a multiplayer session, its room or its battle, shows no message box:
/// its process would stay behind the box, its links still answering, the others all waiting on it. Out of a session, and
/// in single player, the box shows as ever. (What the box is asked by; no test stops a game to look for one.)
/// </summary>
TEST_CASE("linkup: a game stopped in a multiplayer session shows no message box, and one out of it does")
{
    /// <summary>A plain game's message boxes, not a test's, until the test's end.</summary>
    struct MCPlainBoxes
    {
        MCPlainBoxes() { MCNoMessageBoxes = false; }
        ~MCPlainBoxes() { MCNoMessageBoxes = true; }
        MCPlainBoxes(const MCPlainBoxes&) = delete;
        MCPlainBoxes& operator=(const MCPlainBoxes&) = delete;
    };

    const MCPlainBoxes boxes;
    MCTestContextScope scope;
    scope.Context().SetNet(std::make_unique<MCLoopbackTransport>());
    CHECK(MCShowsStopBox());
    MCSessionManager host(TestApplication);
    host.ConnectTcp("127.0.0.1:29734");
    CHECK(MCShowsStopBox());
    MCFidpSession hosted(TestApplication);
    hosted.SetName("Alone");
    REQUIRE_EQ(host.HostSession(hosted, "Host"), 0);
    CHECK(!MCShowsStopBox());
    CHECK(host.LeaveSession());
    CHECK(MCShowsStopBox());

    MCSessionManager another(TestApplication);
    MCSessionManager guest(TestApplication);
    HostWithGuest(another, guest, "127.0.0.1:29735");
    CHECK(!MCShowsStopBox());
    CHECK(guest.LeaveSession());
    CHECK(MCShowsStopBox());
}

/// <summary>
/// Port-only (Redux HD): the host gone, Ann's machine has the session at once, and Cat's comes back to it only later (a
/// build that waits for its link's own end). A battle's messages to her pass the 128 a player is removed at meanwhile,
/// for longer than the patience: they wait for her, none of that time counted, and she has them all in order once back.
/// Red before: removed from the game, her units taken, while on her way.
/// </summary>
TEST_CASE("linkup: a player yet to come back to a new host isn't removed for the messages it can't have answered")
{
    MCTestContextScope scope;
    scope.Context().SetNet(std::make_unique<MCLoopbackTransport>());
    constexpr uint32_t Count = 200;
    constexpr uint64_t PatienceMs = 200;
    constexpr std::string_view Address = "127.0.0.1:29730";
    std::optional<MCSessionManager> host(std::in_place, TestApplication);
    MCSessionManager ann(TestApplication);
    MCSessionManager cat(TestApplication);
    HostWithGuest(*host, ann, Address);
    JoinSecond(*host, ann, cat, Address);
    REQUIRE(Exchange(ann, cat,
                     [&]
                     {
                         host->ProcessMessages();
                         return cat.Players.size() == 3;
                     }));
    ann.StallPatienceMs = PatienceMs;
    std::vector<uint32_t> received;
    cat.ApplicationCallback = [&received](MCFidpMessage& msg) { KeepBurstValue(msg, received); };

    host.reset();
    REQUIRE(Exchange(ann, ann, [&] { return ann.IsHost != 0; }));
    const std::shared_ptr<MCFidpPlayer> catOnAnn = ann.GetPlayer(cat.MyPlayerID);
    REQUIRE(catOnAnn != nullptr);
    REQUIRE(ann.DirectPlay->ComingBack(cat.MyPlayerID));

    for (uint32_t index = 0; index < Count; index++)
    {
        SendBurstMessage(ann, cat, index);
    }

    const auto start = std::chrono::steady_clock::now();
    REQUIRE(Exchange(ann, ann, [&]
                     { return std::chrono::steady_clock::now() - start > std::chrono::milliseconds(3 * PatienceMs); }));
    CHECK(catOnAnn->HasPlayerNumber);
    REQUIRE(Exchange(ann, cat, [&] { return received.size() >= Count; }));
    CHECK(received == InOrder(Count));
    CHECK(catOnAnn->HasPlayerNumber);
}

/// <summary>
/// Port-only (Redux HD): what a guest says once it has left its room (a READY pressed as its host's game went) waits for a
/// number that never comes, and goes no further: the next room's host hears none of it. What it says there between its
/// join and its number still arrives. Red before: the next host heard the last room's words first, as said to it.
/// </summary>
TEST_CASE("linkup: what a guest says after leaving one room isn't said in the next")
{
    MCTestContextScope scope;
    scope.Context().SetNet(std::make_unique<MCLoopbackTransport>());
    constexpr uint32_t AfterLeaving = 1;
    constexpr uint32_t OnTheWayIn = 2;
    MCSessionManager bob(TestApplication);
    MCSessionManager cat(TestApplication);
    MCSessionManager guest(TestApplication);
    std::vector<uint32_t> heard;
    cat.ApplicationCallback = [&heard](MCFidpMessage& msg) { KeepBurstValue(msg, heard); };

    // To the host and to everyone: a line each (MCSessionManager::PreIDServerMessages, PreIDGroupMessages).
    const auto say = [&guest](uint32_t value)
    {
        CHECK(!guest.HasPlayerNumber);
        MCFIValueMessage message = BurstMessage(value);
        guest.SendMessageToServerGuaranteed(LinkupBytes(message));
        message = BurstMessage(value);
        guest.SendMessageToGroup(0, LinkupBytes(message));
    };

    HostWithGuest(bob, guest, "127.0.0.1:29738");
    REQUIRE(guest.LeaveSession());
    say(AfterLeaving);
    HostWithGuest(cat, guest, "127.0.0.1:29739", [&say] { say(OnTheWayIn); });
    REQUIRE(Exchange(cat, guest, [&heard] { return heard.size() >= 2; }));
    CHECK(heard == std::vector<uint32_t>(2, OnTheWayIn));
}

namespace
{
    /// <summary>
    /// Puts <paramref name="message"/> last in <paramref name="queue"/>, one of a session's of what it has still to read, as
    /// player <paramref name="from"/>'s (DPID_SYSMSG: the session's own).
    /// </summary>
    template <typename Message>
    void QueueFrom(uint32_t from, std::deque<std::shared_ptr<MCFidpMessage>>& queue, Message message)
    {
        auto queued = std::make_shared<MCFidpMessage>(0, static_cast<uint32_t>(sizeof(message)));
        queued->SetMessageBuffer(LinkupBytes(message));
        queued->FromID = from;
        queue.push_back(std::move(queued));
    }
}

/// <summary>
/// Port-only (Redux HD): a message that has the game leave its session (a co-op planning's host gone, the session lost,
/// the host closing its room, this player removed) takes what came behind it along, the system's messages and the
/// game's own: nothing is acted on in a session left, and the next one's messages are all heard. Red before: the
/// session's loss, heard in the same pass as its host's leaving, was acted on after it; a player removed heard nothing
/// in the next.
/// </summary>
TEST_CASE("linkup: what came behind the message that had a guest leave its session goes with it")
{
    MCTestContextScope scope;
    scope.Context().SetNet(std::make_unique<MCLoopbackTransport>());
    constexpr uint32_t Behind = 1;
    constexpr uint32_t InNext = 2;
    constexpr auto Removed = static_cast<uint16_t>(MCLinkupMessageType::PlayerRemoved);
    MCSessionManager host(TestApplication);
    MCSessionManager guest(TestApplication);
    // The type of each system message acted on, then of each of the game's, and what those said.
    std::vector<uint32_t> system;
    std::vector<uint32_t> types;
    std::vector<uint32_t> values;
    bool leaves = false;
    const auto leave = [&]
    {
        if (leaves)
        {
            guest.LeaveSession();
        }
    };

    guest.SystemCallback = [&](MCFidpMessage& msg)
    {
        system.push_back(ReadLinkupMessage<DPMSG_GENERIC>(msg.Buffer()).dwType);
        leave();
    };

    guest.ApplicationCallback = [&](MCFidpMessage& msg)
    {
        types.push_back(msg.Type());
        KeepBurstValue(msg, values);
        leave();
    };

    const auto word = [](uint16_t type, uint32_t value)
    {
        MCFIValueMessage message;
        message.Header = type;
        message.Value = value;
        return message;
    };

    // The guest in a session at an address, a message the first it hears there, a loss and a word behind it.
    const auto leavesOn = [&](std::string_view address, std::optional<uint32_t> systemType, uint16_t type)
    {
        HostWithGuest(host, guest, address);
        system.clear();
        types.clear();
        leaves = true;

        if (systemType.has_value())
        {
            QueueFrom(DPID_SYSMSG, guest.SystemMessages,
                      DPMSG_DESTROYPLAYERORGROUP{
                          .dwType = *systemType, .dwPlayerType = DPPLAYERTYPE_PLAYER, .dpId = host.MyPlayerID});
            QueueFrom(DPID_SYSMSG, guest.SystemMessages, DPMSG_GENERIC{.dwType = DPSYS_SESSIONLOST});
        }
        else
        {
            QueueFrom(host.MyPlayerID, guest.ApplicationMessages, word(type, 0));
        }

        QueueFrom(host.MyPlayerID, guest.ApplicationMessages, word(BurstType, Behind));
        guest.ProcessMessages();
        leaves = false;
        CHECK_EQ(guest.MyPlayerID, 0u);
        CHECK(system == (systemType.has_value() ? std::vector{*systemType} : std::vector<uint32_t>{}));
        CHECK(types == (systemType.has_value() ? std::vector<uint32_t>{} : std::vector<uint32_t>{type}));
        CHECK(guest.SystemMessages.empty());
        CHECK(guest.ApplicationMessages.empty());
        REQUIRE(host.LeaveSession());
    };

    leavesOn("127.0.0.1:29716", DPSYS_DESTROYPLAYERORGROUP, 0);
    leavesOn("127.0.0.1:29717", DPSYS_SESSIONLOST, 0);
    leavesOn("127.0.0.1:29889", std::nullopt, BurstType);
    leavesOn("127.0.0.1:29890", std::nullopt, Removed);

    HostWithGuest(host, guest, "127.0.0.1:29891");
    values.clear();
    SendBurstMessage(host, guest, InNext);
    REQUIRE(Exchange(host, guest, [&values] { return !values.empty(); }));
    CHECK(values == std::vector<uint32_t>{InNext});
}

/// <summary>
/// Port fix (Redux HD): what a guest was sent in a room it left before it had its number there goes with that room. In the
/// next, whose host has the number the last one had, it isn't heard as that host's. Red before: it waited for the next
/// room's number, and was its host's first word.
/// </summary>
TEST_CASE("linkup: what a guest was sent before its number in one room isn't heard in the next")
{
    MCTestContextScope scope;
    scope.Context().SetNet(std::make_unique<MCLoopbackTransport>());
    constexpr uint16_t SameIds = 0x5e5e;
    constexpr uint32_t LastRooms = 1;
    constexpr uint32_t ThisRooms = 2;
    MCDirectPlay::SetIdsHighWordForTests(SameIds);
    MCSessionManager bob(TestApplication);
    MCSessionManager cat(TestApplication);
    MCSessionManager guest(TestApplication);
    std::vector<uint32_t> heard;
    std::vector<uint8_t> word;
    guest.ApplicationCallback = [&heard, &word](MCFidpMessage& msg)
    {
        KeepBurstValue(msg, heard);
        word.assign(msg.Bytes().begin(), msg.Bytes().end());
    };

    // The last host's first word after the numbers, held as it is when it comes before them.
    HostWithGuest(bob, guest, "127.0.0.1:29565");
    SendBurstMessage(bob, guest, LastRooms);
    REQUIRE(Exchange(bob, guest, [&heard] { return !heard.empty(); }));
    auto held = std::make_shared<MCFidpMessage>(guest.MyPlayerID, static_cast<uint32_t>(word.size()));
    held->SetMessageBuffer(word);
    held->FromID = bob.MyPlayerID;
    guest.PreIDReceivedMessages.push_back(std::move(held));
    heard.clear();
    REQUIRE(guest.LeaveSession());
    HostWithGuest(cat, guest, "127.0.0.1:29567");
    MCDirectPlay::SetIdsHighWordForTests(std::nullopt);
    REQUIRE_EQ(cat.MyPlayerID, bob.MyPlayerID);
    SendBurstMessage(cat, guest, ThisRooms);
    REQUIRE(Exchange(cat, guest, [&heard] { return !heard.empty(); }));
    CHECK(heard == std::vector<uint32_t>{ThisRooms});
}

/// <summary>
/// Port fix (Redux HD): what still waits to be read as a guest leaves its room, the session's own word (its host gone) and
/// the game's, goes with the room. In the next it isn't read as that one's. Red before: the next room was lost as it was
/// joined, and what the last host had said was heard in it.
/// </summary>
TEST_CASE("linkup: what a guest hadn't read as it left one room isn't read in the next")
{
    MCTestContextScope scope;
    scope.Context().SetNet(std::make_unique<MCLoopbackTransport>());
    constexpr uint32_t LastRooms = 1;
    constexpr uint32_t ThisRooms = 2;
    constexpr int32_t MostHolds = 400;
    std::optional<MCSessionManager> bob(std::in_place, TestApplication);
    MCSessionManager cat(TestApplication);
    MCSessionManager guest(TestApplication);
    std::vector<uint32_t> heard;
    int32_t gone = 0;
    HostWithGuest(*bob, guest, "127.0.0.1:29987");
    const uint32_t bobId = bob->MyPlayerID;
    guest.ApplicationCallback = [&heard](MCFidpMessage& msg) { KeepBurstValue(msg, heard); };
    guest.SystemCallback = [&gone](MCFidpMessage& msg)
    {
        const uint32_t type = ReadLinkupMessage<DPMSG_GENERIC>(msg.Buffer()).dwType;
        gone += type == DPSYS_SESSIONLOST || type == DPSYS_DESTROYPLAYERORGROUP ? 1 : 0;
    };

    MCFIValueMessage plain = BurstMessage(LastRooms);
    plain.Header = BurstType;
    bob->SendPlainMessage(guest.MyPlayerID, LinkupBytes(plain));
    bob->LeaveSession();
    bob.reset();

    const auto holds = [&guest](bool system)
    {
        return std::ranges::any_of(guest.HeldInOrder, [system](const std::shared_ptr<MCFidpMessage>& held)
                                   { return (held->FromID == DPID_SYSMSG) == system; });
    };

    for (int32_t hold = 0; hold < MostHolds && !(holds(true) && holds(false)); hold++)
    {
        guest.HoldMessages();
        SDL_Delay(5);
    }

    REQUIRE(holds(true));
    REQUIRE(holds(false));
    // And in the queues a pass reads from, which a hold empties.
    QueueFrom(DPID_SYSMSG, guest.SystemMessages, DPMSG_GENERIC{.dwType = DPSYS_SESSIONLOST});
    QueueFrom(bobId, guest.ApplicationMessages, plain);
    REQUIRE(guest.LeaveSession());
    HostWithGuest(cat, guest, "127.0.0.1:29989");
    SendBurstMessage(cat, guest, ThisRooms);
    REQUIRE(Exchange(cat, guest, [&] { return std::ranges::contains(heard, ThisRooms); }));
    CHECK(heard == std::vector<uint32_t>{ThisRooms});
    CHECK_EQ(gone, 0);
}

/// <summary>
/// Port fix (Redux HD): a guest removed from one room hears the next one's host. Red before: its removal, which stays at
/// the head of what it reads until it leaves, stayed there in the next room too, and everything said there waited behind
/// it for good.
/// </summary>
TEST_CASE("linkup: a guest removed from one room hears what is said in the next")
{
    MCTestContextScope scope;
    scope.Context().SetNet(std::make_unique<MCLoopbackTransport>());
    constexpr uint32_t ThisRooms = 2;
    MCSessionManager bob(TestApplication);
    MCSessionManager cat(TestApplication);
    MCSessionManager guest(TestApplication);
    std::vector<uint32_t> heard;
    int32_t removals = 0;
    guest.ApplicationCallback = [&heard, &removals](MCFidpMessage& msg)
    {
        KeepBurstValue(msg, heard);
        removals += static_cast<MCLinkupMessageType>(msg.Type()) == MCLinkupMessageType::PlayerRemoved ? 1 : 0;
    };

    const std::shared_ptr<MCFidpPlayer> guestOnBob = HostWithGuest(bob, guest, "127.0.0.1:29991");
    REQUIRE_EQ(bob.RemovePlayerFromGame(*guestOnBob), 0);
    REQUIRE(Exchange(bob, guest, [&removals] { return removals > 0; }));
    REQUIRE(guest.LeaveSession());
    HostWithGuest(cat, guest, "127.0.0.1:29993");
    MCFIValueMessage plain = BurstMessage(ThisRooms);
    plain.Header = BurstType;
    cat.SendPlainMessage(guest.MyPlayerID, LinkupBytes(plain));
    CHECK(Exchange(cat, guest, [&heard] { return !heard.empty(); }));
    CHECK(heard == std::vector<uint32_t>{ThisRooms});
}

/// <summary>
/// Port-only (Redux HD; the release 16 review): no more than MostWaiting messages ever wait for a player that answers
/// slower than it's sent them: one more and it's removed from the game, its line dropped.
/// </summary>
TEST_CASE("linkup: a player more messages wait for than the most is removed")
{
    MCTestContextScope scope;
    scope.Context().SetNet(std::make_unique<MCLoopbackTransport>());
    MCSessionManager host(TestApplication);
    MCSessionManager guest(TestApplication);
    const std::shared_ptr<MCFidpPlayer> guestOnHost = HostWithGuest(host, guest, "127.0.0.1:29136");
    constexpr uint32_t Fits = MCSessionManager::MostWaiting;

    // The room's worth goes at once; the line is then filled to its most.
    host.SendInTurn(guest.MyPlayerID, BurstPieces(Fits));
    host.SendInTurn(guest.MyPlayerID, BurstPieces(MCSessionManager::RoomInTurn));
    CHECK_EQ(guestOnHost->Waiting.size(), MCSessionManager::MostWaiting);
    CHECK(guestOnHost->HasPlayerNumber);
    SendBurstMessage(host, guest, Fits);
    CHECK(guestOnHost->Waiting.empty());
    CHECK(!guestOnHost->HasPlayerNumber);
}

/// <summary>
/// Port-only (Redux HD; the release 16 review): a player that answers slowly, always inside the patience, is waited for
/// as long as it takes and gets every message in order; one that leaves half way takes what waits for it along, and a
/// player joining after it is sent its own from the start.
/// </summary>
TEST_CASE("linkup: messages sent in turn wait for a slow player, and go with one that leaves")
{
    MCTestContextScope scope;
    scope.Context().SetNet(std::make_unique<MCLoopbackTransport>());
    constexpr uint32_t Count = 300;
    constexpr uint64_t PatienceMs = 400;
    constexpr auto GuestFrame = std::chrono::milliseconds(150);
    constexpr std::string_view Address = "127.0.0.1:29135";
    MCSessionManager host(TestApplication);
    std::optional<MCSessionManager> guest(std::in_place, TestApplication);
    const std::shared_ptr<MCFidpPlayer> guestOnHost = HostWithGuest(host, *guest, Address);
    host.StallPatienceMs = PatienceMs;
    std::vector<uint32_t> received;
    guest->ApplicationCallback = [&received](MCFidpMessage& msg) { KeepBurstValue(msg, received); };
    host.SendInTurn(guest->MyPlayerID, BurstPieces(Count));
    auto guestNext = std::chrono::steady_clock::now();

    while (received.size() < Count && guestOnHost->HasPlayerNumber)
    {
        host.ProcessMessages();

        if (std::chrono::steady_clock::now() >= guestNext)
        {
            guest->ProcessMessages();
            guestNext = std::chrono::steady_clock::now() + GuestFrame;
        }

        SDL_Delay(1);
    }

    CHECK(received == InOrder(Count));
    CHECK(guestOnHost->HasPlayerNumber);

    // Half sent, the guest leaves; another joins and is sent its own.
    host.SendInTurn(guest->MyPlayerID, BurstPieces(Count));
    CHECK(!guestOnHost->Waiting.empty());
    const uint32_t left = guest->MyPlayerID;
    guest.reset();
    MCSessionManager next(TestApplication);
    next.ConnectTcp(Address);
    const std::shared_ptr<MCFidpSession> found = FindSession(host, next);
    REQUIRE(found != nullptr);
    const _GUID instance = found->SessionDesc.guidInstance;
    REQUIRE_EQ(WhilePumping(host, [&] { return next.JoinSession(instance, "Next"); }), 0);
    REQUIRE(Exchange(host, next, [&] { return next.HasPlayerNumber && host.GetPlayer(left) == nullptr; }));
    received.clear();
    next.ApplicationCallback = [&received](MCFidpMessage& msg) { KeepBurstValue(msg, received); };
    host.SendInTurn(next.MyPlayerID, BurstPieces(Count));
    REQUIRE(Exchange(host, next, [&] { return received.size() >= Count; }));
    CHECK(received == InOrder(Count));
}

namespace
{
    /// <summary>
    /// A game its launcher started (<c>LaunchedFromLobby</c>) while it lives, for one of several session managers in the
    /// process: the others' calls go outside it.
    /// </summary>
    class MCAsLaunched
    {
    public:
        MCAsLaunched() { LaunchedFromLobby = true; }
        ~MCAsLaunched() { LaunchedFromLobby = false; }
        MCAsLaunched(const MCAsLaunched&) = delete;
        MCAsLaunched& operator=(const MCAsLaunched&) = delete;
    };

    /// <summary>
    /// Runs <paramref name="round"/> until <paramref name="done"/>, a moment between: for the resend of a message (1.5 s)
    /// and more.
    /// </summary>
    bool RoundsUntil(const std::function<void()>& round, const std::function<bool()>& done)
    {
        constexpr int32_t Rounds = 1000;
        constexpr uint32_t RoundMs = 5;

        for (int32_t i = 0; i < Rounds; i++)
        {
            round();

            if (done())
            {
                return true;
            }

            SDL_Delay(RoundMs);
        }

        return false;
    }
}

/// <summary>
/// Port-only (Redux HD): a session hosted from the menus with two guests whose launcher started their games: the host
/// tells the first the second's number as it joins, and their messages reach each other both ways. Red before: the host
/// told the newcomer alone, as 1998's did outside a lobby game, and the first guest, which waits for the server's word,
/// sent the second nothing and dropped what it sent.
/// </summary>
TEST_CASE("linkup: a host outside a lobby game tells its launchers' guests the number of each player after them")
{
    MCTestContextScope scope;
    scope.Context().SetNet(std::make_unique<MCLoopbackTransport>());
    constexpr std::string_view address = "127.0.0.1:29274";
    MCSessionManager host(TestApplication);
    MCSessionManager ann(TestApplication);
    MCSessionManager cat(TestApplication);
    host.ConnectTcp(address);
    MCFidpSession hosted(TestApplication);
    hosted.SetName("Launched");
    REQUIRE_EQ(host.HostSession(hosted, "Bob"), 0);
    const auto round = [&]
    {
        host.ProcessMessages();
        const MCAsLaunched launched;
        ann.ProcessMessages();
        cat.ProcessMessages();
    };

    for (const auto& [guest, name] : {std::pair(&ann, "Ann"), std::pair(&cat, "Cat")})
    {
        guest->ConnectTcp(address);
        const std::shared_ptr<MCFidpSession> found = FindSession(host, *guest);
        REQUIRE(found != nullptr);
        const _GUID instance = found->SessionDesc.guidInstance;

        {
            const MCAsLaunched launched;
            REQUIRE_EQ(WhilePumping(host, [&] { return guest->JoinSession(instance, name); }), 0);
        }

        REQUIRE(RoundsUntil(round, [&] { return guest->HasPlayerNumber; }));
    }

    CHECK_EQ(cat.MyPlayer()->PlayerNumber, 2);
    const auto catOnAnn = [&] { return ann.GetPlayer(cat.MyPlayerID); };
    REQUIRE(RoundsUntil(round, [&] { return catOnAnn() != nullptr && catOnAnn()->HasPlayerNumber; }));
    CHECK_EQ(catOnAnn()->PlayerNumber, 2);

    std::vector<uint32_t> onAnn;
    std::vector<uint32_t> onCat;
    ann.ApplicationCallback = [&onAnn](MCFidpMessage& msg) { KeepBurstValue(msg, onAnn); };
    cat.ApplicationCallback = [&onCat](MCFidpMessage& msg) { KeepBurstValue(msg, onCat); };
    SendBurstMessage(ann, cat, 0);
    SendBurstMessage(cat, ann, 0);
    CHECK(RoundsUntil(round, [&] { return onAnn == InOrder(1) && onCat == InOrder(1); }));
}
