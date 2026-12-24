#include "stdafx.h"
#include "MCTest.h"
#include "MCTestLog.h"
#include "fakes/MCFakeMcoHelper.h"
#include "fakes/MCFakeMcoRelay.h"
#include "fakes/MCFakeSignaling.h"
#include "fakes/MCFakeSplitNet.h"
#include "fakes/MCLoopbackTransport.h"
#include "fakes/MCUnansweredNet.h"
#include "lib/MCOptionalRef.h"
#include "linkup/MCSessionManager.h"
#include "main/MCGameContext.h"
#include "network/MCMcoBridge.h"
#include "network/MCMultiPlayer.h"
#include "platform/MCDirectPlay.h"
#include "platform/MCIceTransport.h"
#include "platform/MCSocket.h"
#include <cstring>

// The port's DirectPlay stand-in, driven the way linkup drives DirectPlay 3, with a host and a joiner in one process
// talking over the loopback. The expected behaviour is DirectPlay's: a session is found by enumerating, joined with
// Open, and every machine hears about the others' players and groups through system messages (never about its own),
// never receives its own sends, and learns of a lost host with DPSYS_SESSIONLOST.

namespace
{
    using namespace MCDirectPlayGuids;

    /// <summary>The game id the tests host under (not MechCommander's, so a running game never answers).</summary>
    constexpr _GUID TestApplication{0x12345678, 0x1234, 0x5678, {1, 2, 3, 4, 5, 6, 7, 8}};

    /// <summary>One received message.</summary>
    struct Received
    {
        uint32_t From = 0;
        uint32_t To = 0;
        std::vector<uint8_t> Bytes;

        uint32_t SystemType() const { return reinterpret_cast<const DPMSG_GENERIC*>(Bytes.data())->dwType; }

        template <class T> const T& As() const { return *reinterpret_cast<const T*>(Bytes.data()); }

        std::string Text() const { return std::string(Bytes.begin(), Bytes.end()); }
    };

    /// <summary>Text as the bytes sent.</summary>
    std::span<const uint8_t> Bytes(std::string_view text)
    {
        return std::span(reinterpret_cast<const uint8_t*>(text.data()), text.size());
    }

    /// <summary>Selects the TCP/IP connection to <paramref name="address"/> ("host:port").</summary>
    uint32_t Connect(MCDirectPlay& directPlay, std::string_view address)
    {
        const auto provider = std::bit_cast<std::array<uint8_t, sizeof(_GUID)>>(DPSPGUID_TCPIP);
        std::vector<uint8_t> host(address.begin(), address.end());
        host.push_back(0);
        const std::array<DPCOMPOUNDADDRESSELEMENT, 2> elements{
            DPCOMPOUNDADDRESSELEMENT{DPAID_ServiceProvider, std::vector<uint8_t>(provider.begin(), provider.end())},
            DPCOMPOUNDADDRESSELEMENT{DPAID_INet, host}};
        const std::vector<uint8_t> connection = MCDirectPlay::CreateCompoundAddress(elements);
        CHECK_EQ(connection.size(), size_t{MCDirectPlay::ConnectionDataSize});
        return directPlay.InitializeConnection(connection, 0);
    }

    /// <summary>The flags the game hosts its sessions with (MCFidpSession).</summary>
    constexpr uint32_t GameSessionFlags = DPSESSION_KEEPALIVE | DPSESSION_MIGRATEHOST;

    /// <summary>Hosts a session named <paramref name="name"/> for up to <paramref name="maxPlayers"/>.</summary>
    uint32_t Host(MCDirectPlay& directPlay, std::string_view name, uint32_t maxPlayers,
                  uint32_t flags = GameSessionFlags, const _GUID& application = TestApplication)
    {
        DPSESSIONDESC2 desc{};
        desc.dwSize = sizeof(desc);
        desc.dwFlags = flags;
        desc.guidApplication = application;
        desc.dwMaxPlayers = maxPlayers;
        desc.SessionName = name;
        return directPlay.Open(desc, DPOPEN_CREATE | DPOPEN_RETURNSTATUS);
    }

    uint32_t NewPlayer(MCDirectPlay& directPlay, std::string_view name, uint32_t& id)
    {
        return directPlay.CreatePlayer(id, DPNAME{std::string(name), std::nullopt}, {}, 0);
    }

    /// <summary>The next message for <paramref name="directPlay"/>, pumping <paramref name="other"/> meanwhile.</summary>
    std::optional<Received> Next(MCDirectPlay& directPlay, MCOptionalRef<MCDirectPlay> other = std::nullopt,
                                 uint64_t waitMs = 2000)
    {
        const uint64_t until = SDL_GetTicks() + waitMs;

        for (;;)
        {
            std::array<uint8_t, 512> buffer{};
            uint32_t size = 0;
            Received received;

            if (directPlay.Receive(received.From, received.To, DPRECEIVE_ALL, buffer, size) == DP_OK)
            {
                received.Bytes.assign(buffer.begin(), buffer.begin() + size);
                return received;
            }

            if (SDL_GetTicks() > until)
            {
                return std::nullopt;
            }

            if (other)
            {
                other->get().Pump();
            }

            SDL_Delay(1);
        }
    }

    /// <summary>Whether nothing arrives for <paramref name="directPlay"/> within a short while.</summary>
    bool Quiet(MCDirectPlay& directPlay, MCOptionalRef<MCDirectPlay> other = std::nullopt)
    {
        return !Next(directPlay, other, 150).has_value();
    }

    /// <summary>The searches a LAN game gets to find a session.</summary>
    constexpr int SearchAttempts = 20;

    /// <summary>The sessions an enumeration reports.</summary>
    std::vector<DPSESSIONDESC2> Enumerate(MCDirectPlay& directPlay, MCDirectPlay& host, uint32_t flags,
                                          int attempts = SearchAttempts, const _GUID& application = TestApplication)
    {
        struct Found
        {
            std::vector<DPSESSIONDESC2> Sessions;
            bool TimedOut = false;
        } found;

        DPSESSIONDESC2 desc{};
        desc.dwSize = sizeof(desc);
        desc.guidApplication = application;

        // DirectPlay's enumeration is asynchronous: the host answers when it next pumps, and a later call lists it.
        for (int attempt = 0; attempt < attempts && found.Sessions.empty(); attempt++)
        {
            found = {};
            directPlay.EnumSessions(
                desc, 0,
                [&](const DPSESSIONDESC2& session, uint32_t sessionFlags)
                {
                    if ((sessionFlags & DPESC_TIMEDOUT) != 0)
                    {
                        found.TimedOut = true;
                        return false;
                    }

                    found.Sessions.push_back(session);
                    return true;
                },
                flags);
            host.Pump();
        }

        return found.Sessions;
    }

    /// <summary>Runs <paramref name="call"/> (which blocks on the host) while another thread pumps the host.</summary>
    template <class Call> uint32_t WithHostRunning(MCDirectPlay& host, Call&& call)
    {
        std::atomic<bool> stop = false;
        std::thread pumper(
            [&]
            {
                while (!stop)
                {
                    host.Pump();
                    SDL_Delay(1);
                }
            });
        const uint32_t result = call();
        stop = true;
        pumper.join();
        return result;
    }

    /// <summary>The ids EnumPlayers or EnumGroups lists, with their short names.</summary>
    std::map<uint32_t, std::string> Listed(MCDirectPlay& directPlay, bool groups)
    {
        std::map<uint32_t, std::string> listed;
        auto collect = [&](uint32_t id, uint32_t, const DPNAME& name, uint32_t)
        {
            listed[id] = name.ShortName.value_or("");
            return true;
        };

        if (groups)
        {
            directPlay.EnumGroups(collect, 0);
        }
        else
        {
            directPlay.EnumPlayers(collect, 0);
        }

        return listed;
    }
}

TEST_CASE("directplay: a joiner finds, joins and plays with a host")
{
    MCDirectPlay host;
    MCDirectPlay joiner;
    REQUIRE_EQ(Connect(host, "127.0.0.1:28871"), DP_OK);
    REQUIRE_EQ(Host(host, "Solaris VII", 6), DP_OK);
    uint32_t hostPlayer = 0;
    REQUIRE_EQ(NewPlayer(host, "Commander", hostPlayer), DP_OK);

    // The session is found by name and shows its player count.
    REQUIRE_EQ(Connect(joiner, "127.0.0.1:28871"), DP_OK);
    const std::vector<DPSESSIONDESC2> sessions = Enumerate(joiner, host, DPENUMSESSIONS_AVAILABLE);
    REQUIRE_EQ(sessions.size(), size_t{1});
    CHECK(sessions[0].SessionName == std::optional<std::string>("Solaris VII"));
    CHECK_EQ(sessions[0].dwCurrentPlayers, 1u);
    CHECK_EQ(sessions[0].dwMaxPlayers, 6u);
    CHECK(MCSameGuid(sessions[0].guidApplication, TestApplication));

    DPSESSIONDESC2 join = sessions[0];
    REQUIRE_EQ(WithHostRunning(host, [&] { return joiner.Open(join, DPOPEN_JOIN | DPOPEN_RETURNSTATUS); }), DP_OK);
    uint32_t guestPlayer = 0;
    REQUIRE_EQ(WithHostRunning(host, [&] { return NewPlayer(joiner, "Guest", guestPlayer); }), DP_OK);
    CHECK(guestPlayer != hostPlayer);
    CHECK(guestPlayer > 1u);

    // The host hears of the new player; the joiner hears nothing of its own.
    std::optional<Received> created = Next(host);
    REQUIRE(created.has_value());
    CHECK_EQ(created->From, uint32_t{DPID_SYSMSG});
    CHECK_EQ(created->SystemType(), uint32_t{DPSYS_CREATEPLAYERORGROUP});
    CHECK_EQ(created->As<DPMSG_CREATEPLAYERORGROUP>().dwPlayerType, uint32_t{DPPLAYERTYPE_PLAYER});
    CHECK_EQ(created->As<DPMSG_CREATEPLAYERORGROUP>().dpId, guestPlayer);
    CHECK(MCDirectPlayMessageName(created->Bytes, created->As<DPMSG_CREATEPLAYERORGROUP>().dpnName).ShortName ==
          std::optional<std::string>("Guest"));
    CHECK(Quiet(joiner, host));

    // Both list both players.
    const std::map<uint32_t, std::string> expected{{hostPlayer, "Commander"}, {guestPlayer, "Guest"}};
    CHECK(Listed(host, false) == expected);
    CHECK(Listed(joiner, false) == expected);

    // A message to a player reaches it, from its sender.
    REQUIRE_EQ(joiner.Send(guestPlayer, hostPlayer, 0, Bytes("hello")), DP_OK);
    std::optional<Received> hello = Next(host);
    REQUIRE(hello.has_value());
    CHECK_EQ(hello->From, guestPlayer);
    CHECK_EQ(hello->Text(), std::string("hello"));

    // A message to everyone reaches everyone but the sender.
    REQUIRE_EQ(host.Send(hostPlayer, DPID_ALLPLAYERS, 0, Bytes("all")), DP_OK);
    std::optional<Received> all = Next(joiner, host);
    REQUIRE(all.has_value());
    CHECK_EQ(all->From, hostPlayer);
    CHECK_EQ(all->Text(), std::string("all"));
    CHECK(Quiet(host));

    // Messages arrive in the order they were sent.
    for (int i = 0; i < 50; i++)
    {
        const uint8_t value = static_cast<uint8_t>(i);
        joiner.Send(guestPlayer, hostPlayer, 0, std::span(&value, 1));
    }

    for (int i = 0; i < 50; i++)
    {
        MCTest::Scope scope(std::format("message {}", i));
        std::optional<Received> numbered = Next(host);
        REQUIRE(numbered.has_value());
        CHECK_EQ(numbered->Bytes.size(), size_t{1});
        CHECK_EQ(int{numbered->Bytes[0]}, i);
    }

    // A group the host makes, and a player it adds, are announced to the joiner.
    uint32_t group = 0;
    const DPNAME groupName{std::string("InnerSphereGroup"), std::nullopt};
    REQUIRE_EQ(host.CreateGroup(group, groupName, {}, 0), DP_OK);
    REQUIRE_EQ(host.AddPlayerToGroup(group, guestPlayer), DP_OK);
    std::optional<Received> groupCreated = Next(joiner, host);
    REQUIRE(groupCreated.has_value());
    CHECK_EQ(groupCreated->SystemType(), uint32_t{DPSYS_CREATEPLAYERORGROUP});
    CHECK_EQ(groupCreated->As<DPMSG_CREATEPLAYERORGROUP>().dwPlayerType, uint32_t{DPPLAYERTYPE_GROUP});
    CHECK_EQ(groupCreated->As<DPMSG_CREATEPLAYERORGROUP>().dpId, group);
    std::optional<Received> added = Next(joiner, host);
    REQUIRE(added.has_value());
    CHECK_EQ(added->SystemType(), uint32_t{DPSYS_ADDPLAYERTOGROUP});
    CHECK_EQ(added->As<DPMSG_ADDPLAYERTOGROUP>().dpIdGroup, group);
    CHECK_EQ(added->As<DPMSG_ADDPLAYERTOGROUP>().dpIdPlayer, guestPlayer);
    CHECK(Listed(joiner, true) == (std::map<uint32_t, std::string>{{group, "InnerSphereGroup"}}));

    // A message to the group reaches its members only.
    REQUIRE_EQ(host.Send(hostPlayer, group, 0, Bytes("team")), DP_OK);
    std::optional<Received> team = Next(joiner, host);
    REQUIRE(team.has_value());
    CHECK_EQ(team->Text(), std::string("team"));
    REQUIRE_EQ(joiner.Send(guestPlayer, group, 0, Bytes("self")), DP_OK);
    CHECK(Quiet(host));
    CHECK(Quiet(joiner, host));

    // A joiner that leaves is taken out of its groups, then destroyed, on the host.
    joiner.Close();
    std::optional<Received> removed = Next(host);
    REQUIRE(removed.has_value());
    CHECK_EQ(removed->SystemType(), uint32_t{DPSYS_DELETEPLAYERFROMGROUP});
    CHECK_EQ(removed->As<DPMSG_ADDPLAYERTOGROUP>().dpIdPlayer, guestPlayer);
    std::optional<Received> destroyed = Next(host);
    REQUIRE(destroyed.has_value());
    CHECK_EQ(destroyed->SystemType(), uint32_t{DPSYS_DESTROYPLAYERORGROUP});
    CHECK_EQ(destroyed->As<DPMSG_DESTROYPLAYERORGROUP>().dpId, guestPlayer);
    CHECK(Listed(host, false) == (std::map<uint32_t, std::string>{{hostPlayer, "Commander"}}));
}

/// <summary>
/// An internet game: the stand-in over ICE links (platform/MCIceTransport), the service's signals passed in the process
/// (MCFakeSignalBoard), the host and the joiner on one transport as the other tests share the loopback. The search's
/// first query opens the link, so a search finds the session once it has opened.
/// </summary>
/// <summary>
/// Port-only (Redux HD): a join and its player made without their waits for the host's answers (MCOPEN_NOWAIT,
/// BeginCreatePlayer), which held the game's frames up to 5 s each: under way at once while the host is silent, each call
/// moving them along, done as the host answers; Close calls a join off.
/// </summary>
TEST_CASE("directplay: a join and its player made without waiting go on as the host answers")
{
    constexpr uint32_t JoinFlags = DPOPEN_JOIN | DPOPEN_RETURNSTATUS | MCOPEN_NOWAIT;
    // A call that doesn't wait takes no time to speak of; one that waited for the silent host took its 5 s.
    constexpr uint64_t MostCallMs = 500;
    constexpr int32_t MostPumps = 2000;
    MCDirectPlay host;
    MCDirectPlay joiner;
    REQUIRE_EQ(Connect(host, "127.0.0.1:29023"), DP_OK);
    REQUIRE_EQ(Host(host, "Solaris VII", 6), DP_OK);
    uint32_t hostPlayer = 0;
    REQUIRE_EQ(NewPlayer(host, "Commander", hostPlayer), DP_OK);
    REQUIRE_EQ(Connect(joiner, "127.0.0.1:29023"), DP_OK);
    const std::vector<DPSESSIONDESC2> sessions = Enumerate(joiner, host, DPENUMSESSIONS_AVAILABLE);
    REQUIRE_EQ(sessions.size(), size_t{1});

    // The host silent: under way at once, call after call; another session's join is refused meanwhile.
    const uint64_t start = SDL_GetTicks();
    CHECK_EQ(joiner.Open(sessions[0], JoinFlags), uint32_t{DPERR_CONNECTING});
    CHECK_EQ(joiner.Open(sessions[0], JoinFlags), uint32_t{DPERR_CONNECTING});
    DPSESSIONDESC2 other = sessions[0];
    other.guidInstance.Data1 ^= 1u;
    CHECK_EQ(joiner.Open(other, JoinFlags), uint32_t{DPERR_INVALIDPARAMS});
    CHECK(SDL_GetTicks() - start < MostCallMs);

    // Called off, it starts again afresh.
    REQUIRE_EQ(joiner.Close(), DP_OK);
    CHECK_EQ(joiner.Open(sessions[0], JoinFlags), uint32_t{DPERR_CONNECTING});

    // The host answering: joined.
    uint32_t result = DPERR_CONNECTING;

    for (int32_t pump = 0; pump < MostPumps && result == DPERR_CONNECTING; pump++)
    {
        host.Pump();
        SDL_Delay(1);
        result = joiner.Open(sessions[0], JoinFlags);
    }

    REQUIRE_EQ(result, uint32_t{DP_OK});

    // Its player asked for: under way while the host is silent, made as it answers.
    uint32_t guestPlayer = 0;
    const uint64_t asked = SDL_GetTicks();
    CHECK_EQ(joiner.BeginCreatePlayer(guestPlayer, DPNAME{std::string("Guest"), std::nullopt}, {}, 0),
             uint32_t{DPERR_CONNECTING});
    CHECK_EQ(joiner.CreatedPlayer(guestPlayer), uint32_t{DPERR_CONNECTING});
    CHECK(SDL_GetTicks() - asked < MostCallMs);
    CHECK_EQ(guestPlayer, 0u);
    result = DPERR_CONNECTING;

    for (int32_t pump = 0; pump < MostPumps && result == DPERR_CONNECTING; pump++)
    {
        host.Pump();
        SDL_Delay(1);
        result = joiner.CreatedPlayer(guestPlayer);
    }

    REQUIRE_EQ(result, uint32_t{DP_OK});
    CHECK(guestPlayer > 1u);
    CHECK(guestPlayer != hostPlayer);
    CHECK_EQ(joiner.CreatedPlayer(guestPlayer), uint32_t{DPERR_INVALIDOBJECT});
    const std::map<uint32_t, std::string> expected{{hostPlayer, "Commander"}, {guestPlayer, "Guest"}};
    CHECK(Listed(joiner, false) == expected);
    CHECK(Listed(host, false) == expected);
}

TEST_CASE("directplay: an internet game, over ICE links, is found, joined and played as a LAN one")
{
    // A search a few hundred milliseconds long each time, for up to 15 s, as the link opens.
    constexpr int linkSearchAttempts = 250;
    // A link closed at one end is seen closed at the other within a second or two.
    constexpr uint64_t closeSeenMs = 10000;
    MCTestContextScope scope;
    MCFakeSignalBoard board;
    board.Host("K7QF", "this game");
    scope.Context().SetNet(std::make_unique<MCIceTransport>(board.Endpoint("this game")));
    MCDirectPlay host;
    MCDirectPlay joiner;
    REQUIRE_EQ(Connect(host, "K7QF:28881"), DP_OK);
    REQUIRE_EQ(Host(host, "Over the internet", 6), DP_OK);
    uint32_t hostPlayer = 0;
    REQUIRE_EQ(NewPlayer(host, "Commander", hostPlayer), DP_OK);

    REQUIRE_EQ(Connect(joiner, "K7QF:28881"), DP_OK);
    const std::vector<DPSESSIONDESC2> sessions = Enumerate(joiner, host, DPENUMSESSIONS_AVAILABLE, linkSearchAttempts);
    REQUIRE_EQ(sessions.size(), size_t{1});
    CHECK(sessions[0].SessionName == std::optional<std::string>("Over the internet"));
    CHECK_EQ(sessions[0].dwCurrentPlayers, 1u);
    REQUIRE_EQ(WithHostRunning(host, [&] { return joiner.Open(sessions[0], DPOPEN_JOIN | DPOPEN_RETURNSTATUS); }),
               DP_OK);
    uint32_t guestPlayer = 0;
    REQUIRE_EQ(WithHostRunning(host, [&] { return NewPlayer(joiner, "Guest", guestPlayer); }), DP_OK);

    std::optional<Received> created = Next(host);
    REQUIRE(created.has_value());
    CHECK_EQ(created->SystemType(), uint32_t{DPSYS_CREATEPLAYERORGROUP});
    CHECK_EQ(created->As<DPMSG_CREATEPLAYERORGROUP>().dpId, guestPlayer);
    const std::map<uint32_t, std::string> expected{{hostPlayer, "Commander"}, {guestPlayer, "Guest"}};
    CHECK(Listed(host, false) == expected);
    CHECK(Listed(joiner, false) == expected);

    REQUIRE_EQ(joiner.Send(guestPlayer, hostPlayer, 0, Bytes("hello")), DP_OK);
    std::optional<Received> hello = Next(host);
    REQUIRE(hello.has_value());
    CHECK_EQ(hello->From, guestPlayer);
    CHECK_EQ(hello->Text(), std::string("hello"));
    REQUIRE_EQ(host.Send(hostPlayer, DPID_ALLPLAYERS, 0, Bytes("all")), DP_OK);
    std::optional<Received> all = Next(joiner, host);
    REQUIRE(all.has_value());
    CHECK_EQ(all->From, hostPlayer);
    CHECK_EQ(all->Text(), std::string("all"));

    host.Close();
    std::optional<Received> lost = Next(joiner, std::nullopt, closeSeenMs);
    REQUIRE(lost.has_value());
    CHECK_EQ(lost->SystemType(), uint32_t{DPSYS_SESSIONLOST});
}

TEST_CASE("directplay: joiners lose the session when the host leaves")
{
    MCDirectPlay host;
    MCDirectPlay joiner;
    REQUIRE_EQ(Connect(host, "127.0.0.1:28872"), DP_OK);
    REQUIRE_EQ(Host(host, "Short game", 6), DP_OK);
    uint32_t hostPlayer = 0;
    REQUIRE_EQ(NewPlayer(host, "Commander", hostPlayer), DP_OK);
    REQUIRE_EQ(Connect(joiner, "127.0.0.1:28872"), DP_OK);
    std::vector<DPSESSIONDESC2> sessions = Enumerate(joiner, host, DPENUMSESSIONS_AVAILABLE);
    REQUIRE_EQ(sessions.size(), size_t{1});
    REQUIRE_EQ(WithHostRunning(host, [&] { return joiner.Open(sessions[0], DPOPEN_JOIN); }), DP_OK);
    uint32_t guestPlayer = 0;
    REQUIRE_EQ(WithHostRunning(host, [&] { return NewPlayer(joiner, "Guest", guestPlayer); }), DP_OK);

    host.Close();
    std::optional<Received> lost = Next(joiner);
    REQUIRE(lost.has_value());
    CHECK_EQ(lost->From, uint32_t{DPID_SYSMSG});
    CHECK_EQ(lost->SystemType(), uint32_t{DPSYS_SESSIONLOST});
    CHECK_EQ(joiner.Send(guestPlayer, DPID_ALLPLAYERS, 0, Bytes("x")), uint32_t{DPERR_SESSIONLOST});
}

TEST_CASE("directplay: a locked or full session takes no new players")
{
    MCDirectPlay host;
    MCDirectPlay joiner;
    REQUIRE_EQ(Connect(host, "127.0.0.1:28873"), DP_OK);
    REQUIRE_EQ(Host(host, "Two only", 2), DP_OK);
    uint32_t hostPlayer = 0;
    REQUIRE_EQ(NewPlayer(host, "Commander", hostPlayer), DP_OK);
    REQUIRE_EQ(Connect(joiner, "127.0.0.1:28873"), DP_OK);
    std::vector<DPSESSIONDESC2> sessions = Enumerate(joiner, host, DPENUMSESSIONS_AVAILABLE);
    REQUIRE_EQ(sessions.size(), size_t{1});

    // The host locks the session (SessionManager::LockSession): it is no longer listed as available, and joining
    // it is refused.
    DPSESSIONDESC2 locked{};
    locked.dwSize = sizeof(locked);
    locked.dwFlags = GameSessionFlags | DPSESSION_NEWPLAYERSDISABLED;
    locked.dwMaxPlayers = 2;
    locked.SessionName = "Two only";
    REQUIRE_EQ(host.SetSessionDesc(locked, 0), DP_OK);
    host.Pump();
    SDL_Delay(4100);

    // Enumeration is asynchronous: the first listing may still use an answer the host sent before locking.
    CHECK_EQ(Enumerate(joiner, host, 0).size(), size_t{1});
    CHECK(Enumerate(joiner, host, DPENUMSESSIONS_AVAILABLE).empty());
    CHECK_EQ(WithHostRunning(host, [&] { return joiner.Open(sessions[0], DPOPEN_JOIN); }),
             uint32_t{DPERR_NONEWPLAYERS});
}

/// <summary>
/// A session that asks DirectPlay to drop players who vanish (DPSESSION_KEEPALIVE, as the game's do) has both ends of
/// each link to it kept alive (MCSocket::KeepAlive), so either notices the other machine going; one that doesn't
/// ask has neither.
/// </summary>
TEST_CASE("directplay: both ends of a link to a session that asks for keep-alive are kept alive")
{
    for (const uint32_t flags : {GameSessionFlags, uint32_t{DPSESSION_MIGRATEHOST}})
    {
        MCTestContextScope scope;
        MCLoopbackTransport& net = scope.Context().SetNet(std::make_unique<MCLoopbackTransport>());
        MCDirectPlay host;
        MCDirectPlay joiner;
        REQUIRE_EQ(Connect(host, "127.0.0.1:28874"), DP_OK);
        REQUIRE_EQ(Host(host, "Watched", 6, flags), DP_OK);
        uint32_t hostPlayer = 0;
        REQUIRE_EQ(NewPlayer(host, "Commander", hostPlayer), DP_OK);
        REQUIRE_EQ(Connect(joiner, "127.0.0.1:28874"), DP_OK);
        const std::vector<DPSESSIONDESC2> sessions = Enumerate(joiner, host, DPENUMSESSIONS_AVAILABLE);
        REQUIRE_EQ(sessions.size(), size_t{1});
        CHECK_EQ(net.KeptAliveSockets(), size_t{0});
        REQUIRE_EQ(WithHostRunning(host, [&] { return joiner.Open(sessions[0], DPOPEN_JOIN); }), DP_OK);
        CHECK_EQ(net.KeptAliveSockets(), (flags & DPSESSION_KEEPALIVE) != 0 ? size_t{2} : size_t{0});
    }
}

/// <summary>
/// With a host typed in, only that host's answer lists a session (issue #25): another session's answer, passed on to
/// the searcher from the typed address, names its own port and is ignored.
/// </summary>
TEST_CASE("directplay: a search for a typed host ignores answers about other sessions")
{
    MCTestContextScope scope;
    scope.Context().SetNet(std::make_unique<MCLoopbackTransport>());
    constexpr uint16_t typedPort = 28874;

    // The test stands where the typed host would be, and catches the searcher's question.
    const MCSocket::Handle typed = MCSocket::OpenUdp(typedPort);
    REQUIRE(typed != MCSocket::InvalidHandle);
    MCDirectPlay joiner;
    REQUIRE_EQ(Connect(joiner, std::format("127.0.0.1:{}", typedPort)), DP_OK);
    DPSESSIONDESC2 desc{};
    desc.dwSize = sizeof(desc);
    desc.guidApplication = TestApplication;
    std::vector<std::string> listed;
    const auto search = [&]
    {
        listed.clear();
        joiner.EnumSessions(
            desc, 0,
            [&](const DPSESSIONDESC2& session, uint32_t flags)
            {
                if ((flags & DPESC_TIMEDOUT) == 0)
                {
                    listed.push_back(session.SessionName.value_or(""));
                }

                return (flags & DPESC_TIMEDOUT) == 0;
            },
            0);
    };

    search();
    std::array<uint8_t, 1500> datagram{};
    MCSocket::Address searcher;
    const int questionSize = MCSocket::ReceiveFrom(typed, datagram, searcher);
    REQUIRE(questionSize > 0);
    const std::vector<uint8_t> question(datagram.begin(), datagram.begin() + questionSize);

    // A decoy session elsewhere answers the same question; its answer goes to the searcher from the typed address.
    MCDirectPlay decoy;
    REQUIRE_EQ(Connect(decoy, "127.0.0.1:28875"), DP_OK);
    REQUIRE_EQ(Host(decoy, "Decoy", 6), DP_OK);
    REQUIRE(MCSocket::SendTo(typed, {MCSocket::LoopbackIp, 28875}, question));
    decoy.Pump();
    MCSocket::Address decoyAddress;
    const int answerSize = MCSocket::ReceiveFrom(typed, datagram, decoyAddress);
    REQUIRE(answerSize > 0);
    REQUIRE(MCSocket::SendTo(typed, searcher, std::span(datagram).first(static_cast<size_t>(answerSize))));

    search();
    CHECK(listed.empty());
    MCSocket::Close(typed);
}

// Port-only (Redux HD): the session rolling over to another machine when its host goes (SPEC-host-rollover.md), with
// three machines on the loopback.

namespace
{
    using Machines = std::initializer_list<std::reference_wrapper<MCDirectPlay>>;

    /// <summary>Pumps each of <paramref name="machines"/> once.</summary>
    void PumpEach(Machines machines)
    {
        for (MCDirectPlay& machine : machines)
        {
            machine.Pump();
        }
    }

    /// <summary>The next message for <paramref name="directPlay"/>, pumping <paramref name="others"/> meanwhile.</summary>
    std::optional<Received> NextAmong(MCDirectPlay& directPlay, Machines others, uint64_t waitMs = 2000)
    {
        const uint64_t until = SDL_GetTicks() + waitMs;

        for (;;)
        {
            std::array<uint8_t, 512> buffer{};
            uint32_t size = 0;
            Received received;

            if (directPlay.Receive(received.From, received.To, DPRECEIVE_ALL, buffer, size) == DP_OK)
            {
                received.Bytes.assign(buffer.begin(), buffer.begin() + size);
                return received;
            }

            if (SDL_GetTicks() > until)
            {
                return std::nullopt;
            }

            PumpEach(others);
            SDL_Delay(1);
        }
    }

    /// <summary>Every message <paramref name="directPlay"/> gets until it is quiet, <paramref name="others"/> pumped.</summary>
    std::vector<Received> Drain(MCDirectPlay& directPlay, Machines others)
    {
        constexpr uint64_t quietMs = 150;
        std::vector<Received> all;

        while (std::optional<Received> next = NextAmong(directPlay, others, quietMs))
        {
            all.push_back(std::move(*next));
        }

        return all;
    }

    /// <summary>The system messages' types in <paramref name="messages"/>, in order.</summary>
    std::vector<uint32_t> SystemTypes(const std::vector<Received>& messages)
    {
        std::vector<uint32_t> types;

        for (const Received& message : messages)
        {
            if (message.From == DPID_SYSMSG)
            {
                types.push_back(message.SystemType());
            }
        }

        return types;
    }

    /// <summary>Has <paramref name="joiner"/> find and join the session at <paramref name="address"/> as a new player.</summary>
    uint32_t JoinAs(MCDirectPlay& joiner, MCDirectPlay& host, std::string_view address, std::string_view name)
    {
        uint32_t id = 0;
        REQUIRE_EQ(Connect(joiner, address), DP_OK);
        const std::vector<DPSESSIONDESC2> sessions = Enumerate(joiner, host, DPENUMSESSIONS_AVAILABLE);
        REQUIRE_EQ(sessions.size(), size_t{1});
        REQUIRE_EQ(WithHostRunning(host, [&] { return joiner.Open(sessions[0], DPOPEN_JOIN | DPOPEN_RETURNSTATUS); }),
                   DP_OK);
        REQUIRE_EQ(WithHostRunning(host, [&] { return NewPlayer(joiner, name, id); }), DP_OK);
        return id;
    }

    /// <summary>
    /// A session of three machines at <paramref name="address"/> (a typed host, or a LAN search's ":port"): the host's
    /// Bob, then Ann's machine, then Cat's, the three players in the host's group "Team", each machine's messages so
    /// far taken.
    /// </summary>
    struct ThreeMachines
    {
        explicit ThreeMachines(uint16_t port) : ThreeMachines(std::format("127.0.0.1:{}", port)) {}

        explicit ThreeMachines(std::string address) : Address(std::move(address))
        {
            REQUIRE_EQ(Connect(*Host, Address), DP_OK);
            REQUIRE_EQ(::Host(*Host, "Rolling", 6), DP_OK);
            REQUIRE_EQ(NewPlayer(*Host, "Bob", Bob), DP_OK);
            REQUIRE_EQ(Host->CreateGroup(Team, DPNAME{std::string("Team"), std::nullopt}, {}, 0), DP_OK);
            Ann = JoinAs(AnnMachine, *Host, Address, "Ann");
            Cat = JoinAs(CatMachine, *Host, Address, "Cat");

            for (const uint32_t player : {Bob, Ann, Cat})
            {
                REQUIRE_EQ(Host->AddPlayerToGroup(Team, player), DP_OK);
            }

            Drain(*Host, {AnnMachine, CatMachine});
            Drain(AnnMachine, {*Host, CatMachine});
            Drain(CatMachine, {*Host, AnnMachine});
        }

        std::string Address;
        std::optional<MCDirectPlay> Host{std::in_place};
        MCDirectPlay AnnMachine;
        MCDirectPlay CatMachine;
        uint32_t Bob = 0;
        uint32_t Ann = 0;
        uint32_t Cat = 0;
        uint32_t Team = 0;
    };

    /// <summary>Whether <paramref name="messages"/> hold Bob's leave, flagged as the hub's player, after his group's.</summary>
    bool HubLeft(const std::vector<Received>& messages, uint32_t bob, uint32_t team)
    {
        const auto left = std::ranges::find_if(messages,
                                               [&](const Received& message)
                                               {
                                                   return message.From == DPID_SYSMSG &&
                                                          message.SystemType() == DPSYS_DESTROYPLAYERORGROUP &&
                                                          message.As<DPMSG_DESTROYPLAYERORGROUP>().dpId == bob;
                                               });
        const auto outOfTeam = std::ranges::find_if(messages,
                                                    [&](const Received& message)
                                                    {
                                                        return message.From == DPID_SYSMSG &&
                                                               message.SystemType() == DPSYS_DELETEPLAYERFROMGROUP &&
                                                               message.As<DPMSG_ADDPLAYERTOGROUP>().dpIdPlayer == bob &&
                                                               message.As<DPMSG_ADDPLAYERTOGROUP>().dpIdGroup == team;
                                                    });
        return left != messages.end() && outOfTeam < left &&
               (left->As<DPMSG_DESTROYPLAYERORGROUP>().dwFlags & DPPLAYER_SERVERPLAYER) != 0;
    }

    /// <summary>A frame of the stand-in's own protocol, as a test speaking it raw writes one.</summary>
    std::vector<uint8_t> RawFrame(uint8_t type, std::span<const uint8_t> payload)
    {
        std::vector<uint8_t> frame;
        const auto size = static_cast<uint32_t>(payload.size() + 1);

        for (int shift = 0; shift < 32; shift += 8)
        {
            frame.push_back(static_cast<uint8_t>(size >> shift));
        }

        frame.push_back(type);
        frame.insert(frame.end(), payload.begin(), payload.end());
        return frame;
    }

    /// <summary>Appends a little-endian word, a GUID as the stand-in writes one, or a length-prefixed blob.</summary>
    void PutU32(std::vector<uint8_t>& bytes, uint32_t value)
    {
        for (int shift = 0; shift < 32; shift += 8)
        {
            bytes.push_back(static_cast<uint8_t>(value >> shift));
        }
    }

    void PutGuid(std::vector<uint8_t>& bytes, const _GUID& guid)
    {
        const auto raw = std::bit_cast<std::array<uint8_t, sizeof(_GUID)>>(guid);
        bytes.insert(bytes.end(), raw.begin(), raw.end());
    }

    void PutBlob(std::vector<uint8_t>& bytes, std::span<const uint8_t> blob)
    {
        PutU32(bytes, static_cast<uint32_t>(blob.size()));
        bytes.insert(bytes.end(), blob.begin(), blob.end());
    }

    /// <summary>A rollover's wait in the tests that set one: long enough for the test's steps.</summary>
    constexpr auto RolloverTestWait = std::chrono::milliseconds(10000);

    /// <summary>The frame types the raw tests send and read (MCDirectPlay.cpp's FrameType).</summary>
    constexpr uint8_t JoinRequestFrame = 1;
    constexpr uint8_t JoinReplyFrame = 2;
    constexpr uint8_t CreatePlayerFrame = 3;
    constexpr uint8_t CreateReplyFrame = 5;
    constexpr uint8_t ResumeFrame = 15;
    constexpr uint8_t ResumeReplyFrame = 16;
    /// <summary>The first word of the stand-in's join: "MCG1".</summary>
    constexpr uint32_t RawMagic = 0x3147434d;

    /// <summary>Reads the next whole frame from <paramref name="socket"/> (its type and payload), pumping meanwhile.</summary>
    std::optional<std::pair<uint8_t, std::vector<uint8_t>>> RawRead(MCSocket::Handle socket, Machines pumped)
    {
        constexpr uint64_t waitMs = 2000;
        const uint64_t until = SDL_GetTicks() + waitMs;
        std::vector<uint8_t> input;

        while (SDL_GetTicks() < until)
        {
            std::array<uint8_t, 4096> chunk{};
            const int received = MCSocket::Receive(socket, chunk);

            if (received > 0)
            {
                input.insert(input.end(), chunk.begin(), chunk.begin() + received);
            }

            if (input.size() >= 5)
            {
                const uint32_t size = input[0] | (input[1] << 8) | (input[2] << 16) | (uint32_t{input[3]} << 24);

                if (input.size() >= 4 + size)
                {
                    return std::pair(input[4], std::vector<uint8_t>(input.begin() + 5, input.begin() + 4 + size));
                }
            }

            if (received < 0)
            {
                return std::nullopt;
            }

            PumpEach(pumped);
            SDL_Delay(1);
        }

        return std::nullopt;
    }

    /// <summary>Whether <paramref name="socket"/>'s other end closes it within a while (pumping meanwhile).</summary>
    bool RawClosed(MCSocket::Handle socket, Machines pumped)
    {
        constexpr uint64_t waitMs = 2000;
        const uint64_t until = SDL_GetTicks() + waitMs;

        while (SDL_GetTicks() < until)
        {
            std::array<uint8_t, 4096> chunk{};

            if (MCSocket::Receive(socket, chunk) < 0)
            {
                return true;
            }

            PumpEach(pumped);
            SDL_Delay(1);
        }

        return false;
    }

    /// <summary>The result word a reply frame starts with.</summary>
    uint32_t ReplyResult(std::span<const uint8_t> payload, size_t at = 0)
    {
        return payload.size() < at + 4
                   ? DPERR_GENERIC
                   : payload[at] | (payload[at + 1] << 8) | (payload[at + 2] << 16) | (uint32_t{payload[at + 3]} << 24);
    }
}

/// <summary>
/// Issue #25: the host holds a joiner to what a game sends: one player for its machine, a name its arrival can carry
/// in the game's 0x200-byte messages, and messages no bigger than the game's (a bigger one is dropped, not relayed to
/// fill a slower player's queue until the host drops that player).
/// </summary>
TEST_CASE("directplay: the host takes one player a joiner, named as the game's messages hold, and relays no message "
          "bigger than a game's")
{
    constexpr size_t LongestName = 0x7f;
    constexpr size_t LargestMessage = 0x200;
    ThreeMachines session(28977);
    uint32_t second = 0;
    CHECK_EQ(WithHostRunning(*session.Host, [&] { return NewPlayer(session.AnnMachine, "Ann again", second); }),
             uint32_t{DPERR_CANTCREATEPLAYER});

    // A joiner's player named past what the game's messages carry is refused; one at the longest is taken.
    MCDirectPlay named;
    REQUIRE_EQ(Connect(named, session.Address), DP_OK);
    const std::vector<DPSESSIONDESC2> sessions = Enumerate(named, *session.Host, DPENUMSESSIONS_AVAILABLE);
    REQUIRE_EQ(sessions.size(), size_t{1});
    REQUIRE_EQ(
        WithHostRunning(*session.Host, [&] { return named.Open(sessions[0], DPOPEN_JOIN | DPOPEN_RETURNSTATUS); }),
        DP_OK);
    uint32_t id = 0;
    CHECK_EQ(WithHostRunning(*session.Host, [&] { return NewPlayer(named, std::string(LongestName + 1, 'N'), id); }),
             uint32_t{DPERR_INVALIDPARAMS});
    CHECK_EQ(WithHostRunning(*session.Host, [&] { return NewPlayer(named, std::string(LongestName, 'N'), id); }),
             uint32_t{DP_OK});

    // A message bigger than the game's largest isn't relayed; one of the largest is.
    const std::vector<uint8_t> big(LargestMessage + 1, 0x55);
    const std::vector<uint8_t> largest(LargestMessage, 0x66);
    REQUIRE_EQ(session.AnnMachine.Send(session.Ann, session.Cat, 0, big), DP_OK);
    REQUIRE_EQ(session.AnnMachine.Send(session.Ann, session.Cat, 0, largest), DP_OK);
    std::vector<size_t> fromAnn;

    for (const Received& message : Drain(session.CatMachine, {*session.Host, session.AnnMachine}))
    {
        if (message.From == session.Ann)
        {
            fromAnn.push_back(message.Bytes.size());
        }
    }

    CHECK(fromAnn == std::vector<size_t>{LargestMessage});
}

/// <summary>
/// Issue #25: the session's groups are its host's: a joiner makes none (the game's never asks to). One's with data near a
/// frame's megabyte went into every join's answer after it, which no joiner reads: nobody new could join the room, though
/// that joiner left.
/// </summary>
TEST_CASE("directplay: a joiner makes no group in the session, and new machines still join it")
{
    constexpr size_t HugeData = 600 * 1024;
    ThreeMachines session(29403);
    const std::vector<uint8_t> huge(HugeData, 0x5a);
    const std::map<uint32_t, std::string> groups{{session.Team, "Team"}};

    for (int32_t asked = 0; asked < 2; asked++)
    {
        uint32_t group = 0;
        CHECK_EQ(
            WithHostRunning(
                *session.Host, [&]
                { return session.AnnMachine.CreateGroup(group, DPNAME{std::string("Ann's"), std::nullopt}, huge, 0); }),
            uint32_t{DPERR_CANTCREATEGROUP});
    }

    // The host's own group's data is its own to set.
    REQUIRE_EQ(session.AnnMachine.SetGroupData(session.Team, huge, 0), DP_OK);
    Drain(session.CatMachine, {*session.Host, session.AnnMachine});
    CHECK(Listed(*session.Host, true) == groups);
    CHECK(Listed(session.CatMachine, true) == groups);
    REQUIRE_EQ(session.AnnMachine.Close(), DP_OK);
    MCDirectPlay danMachine;
    JoinAs(danMachine, *session.Host, session.Address, "Dan");
    CHECK(Listed(danMachine, true) == groups);
}

/// <summary>
/// Port fix (Redux HD): the player with the highest id, Cat's, leaves (its game restarts into an update, say, its place in
/// the room kept by that id), and then the host's machine goes: Ann's, which takes the session over, gives the next to
/// join, Dan's, one past it. Red before: it counted from the players still there, and Dan's had Cat's id, and her place.
/// (On the process's own network: a LAN search reaches every machine on the port.)
/// </summary>
TEST_CASE("directplay: a machine that takes the session over gives nobody the id of a player who has left it")
{
    MCTestContextScope scope;
    scope.Context().SetNet(std::make_unique<MCLoopbackTransport>());
    ThreeMachines session(":29995");
    REQUIRE_EQ(session.CatMachine.Close(), DP_OK);
    Drain(session.AnnMachine, {*session.Host});
    const std::map<uint32_t, std::string> without{{session.Bob, "Bob"}, {session.Ann, "Ann"}};
    REQUIRE(Listed(session.AnnMachine, false) == without);
    session.Host.reset();
    Drain(session.AnnMachine, {});
    REQUIRE(session.AnnMachine.IsSessionHostPlayer(session.Ann));
    MCDirectPlay danMachine;
    CHECK(JoinAs(danMachine, session.AnnMachine, session.Address, "Dan") > session.Cat);
}

/// <summary>
/// The host's link cut (its machine gone without a word): the session goes on under Ann's machine, the earliest
/// joined, with the same instance, players, ids and groups; Cat's machine comes back to it. Ann's game hears Bob leave
/// (out of his group first, flagged as the hub's player) and that it hosts; Cat's hears Bob leave. Messages go between
/// the two, the group's still reach its members, and a new machine finds the session on its port and joins it, its
/// player numbered on from the highest. (On the process's own network: a LAN search reaches every machine on the port.)
/// </summary>
TEST_CASE("directplay: the host's link cut, the session rolls over to the earliest joined machine, the same ids kept")
{
    MCTestContextScope scope;
    scope.Context().SetNet(std::make_unique<MCLoopbackTransport>());
    ThreeMachines session(":28961");
    const std::vector<DPSESSIONDESC2> before = Enumerate(session.CatMachine, *session.Host, 0);
    REQUIRE_EQ(before.size(), size_t{1});
    // The host knows whose machine takes over, as the joiners pick it (its MCO room goes to that player's seat).
    CHECK(session.Host->SuccessorPlayer() == std::optional(session.Ann));
    session.Host.reset();

    const std::vector<Received> ann = Drain(session.AnnMachine, {session.CatMachine});
    const std::vector<Received> cat = Drain(session.CatMachine, {session.AnnMachine});
    CHECK(HubLeft(ann, session.Bob, session.Team));
    CHECK(HubLeft(cat, session.Bob, session.Team));
    CHECK(std::ranges::contains(SystemTypes(ann), uint32_t{DPSYS_HOST}));
    CHECK(!std::ranges::contains(SystemTypes(cat), uint32_t{DPSYS_HOST}));
    CHECK(!std::ranges::contains(SystemTypes(cat), uint32_t{DPSYS_SESSIONLOST}));
    CHECK(!session.CatMachine.RollingOver());

    // Ann's player speaks for the session now, on both machines; the players and the group are as they were.
    CHECK(session.AnnMachine.IsSessionHostPlayer(session.Ann));
    CHECK(session.CatMachine.IsSessionHostPlayer(session.Ann));
    CHECK(!session.CatMachine.IsSessionHostPlayer(session.Cat));
    const std::map<uint32_t, std::string> players{{session.Ann, "Ann"}, {session.Cat, "Cat"}};
    CHECK(Listed(session.AnnMachine, false) == players);
    CHECK(Listed(session.CatMachine, false) == players);
    const std::map<uint32_t, std::string> groups{{session.Team, "Team"}};
    CHECK(Listed(session.AnnMachine, true) == groups);
    CHECK(Listed(session.CatMachine, true) == groups);

    REQUIRE_EQ(session.CatMachine.Send(session.Cat, session.Ann, 0, Bytes("to the new host")), DP_OK);
    std::optional<Received> toAnn = NextAmong(session.AnnMachine, {session.CatMachine});
    REQUIRE(toAnn.has_value());
    CHECK_EQ(toAnn->From, session.Cat);
    CHECK_EQ(toAnn->Text(), std::string("to the new host"));
    REQUIRE_EQ(session.AnnMachine.Send(session.Ann, session.Team, 0, Bytes("team")), DP_OK);
    std::optional<Received> toCat = NextAmong(session.CatMachine, {session.AnnMachine});
    REQUIRE(toCat.has_value());
    CHECK_EQ(toCat->From, session.Ann);
    CHECK_EQ(toCat->Text(), std::string("team"));

    // A new machine finds the same session on its port, now Ann's, and joins it.
    MCDirectPlay danMachine;
    REQUIRE_EQ(Connect(danMachine, session.Address), DP_OK);
    const std::vector<DPSESSIONDESC2> after = Enumerate(danMachine, session.AnnMachine, 0);
    REQUIRE_EQ(after.size(), size_t{1});
    CHECK(MCSameGuid(after[0].guidInstance, before[0].guidInstance));
    CHECK_EQ(after[0].dwCurrentPlayers, 2u);
    uint32_t dan = 0;
    REQUIRE_EQ(WithHostRunning(session.AnnMachine,
                               [&] { return danMachine.Open(after[0], DPOPEN_JOIN | DPOPEN_RETURNSTATUS); }),
               DP_OK);
    REQUIRE_EQ(WithHostRunning(session.AnnMachine, [&] { return NewPlayer(danMachine, "Dan", dan); }), DP_OK);
    CHECK(dan > std::max({session.Bob, session.Ann, session.Cat, session.Team}));
    std::optional<Received> danJoined = NextAmong(session.CatMachine, {session.AnnMachine, danMachine});
    REQUIRE(danJoined.has_value());
    CHECK_EQ(danJoined->SystemType(), uint32_t{DPSYS_CREATEPLAYERORGROUP});
    CHECK_EQ(danJoined->As<DPMSG_CREATEPLAYERORGROUP>().dpId, dan);
}

namespace
{
    /// <summary>
    /// The host at <paramref name="address"/> goes and Ann's machine takes the session over, Cat's coming back to it: Dan,
    /// new, finds it at the same address and joins it there, on the port MCO's relay reaches the game on too (HostPort).
    /// Then Ann's machine leaves in its turn: Cat's takes the session over, Dan's coming back to it.
    /// </summary>
    void JoinWhereTheHostWas(std::string address)
    {
        ThreeMachines session(std::move(address));
        session.Host.reset();
        Drain(session.AnnMachine, {session.CatMachine});
        Drain(session.CatMachine, {session.AnnMachine});
        REQUIRE(session.AnnMachine.IsSessionHostPlayer(session.Ann));
        CHECK(!session.CatMachine.RollingOver());

        MCDirectPlay danMachine;
        const uint32_t dan = JoinAs(danMachine, session.AnnMachine, session.Address, "Dan");
        const std::map<uint32_t, std::string> players{{session.Ann, "Ann"}, {session.Cat, "Cat"}, {dan, "Dan"}};
        CHECK(Listed(session.AnnMachine, false) == players);
        CHECK(Listed(danMachine, false) == players);

        // Ann's next session is on the port this one is: where Cat, who came back to it, looks for it as Dan does.
        const std::string onItsPort = std::format(":{}", session.AnnMachine.HostPort());
        CHECK(danMachine.JoinedAddress().value_or("").ends_with(onItsPort));
        CHECK(session.CatMachine.JoinedAddress().value_or("").ends_with(onItsPort));

        REQUIRE_EQ(session.AnnMachine.Leave(), DP_OK);
        Drain(session.CatMachine, {danMachine});
        Drain(danMachine, {session.CatMachine});
        CHECK(session.CatMachine.IsSessionHostPlayer(session.Cat));
        const std::map<uint32_t, std::string> left{{session.Cat, "Cat"}, {dan, "Dan"}};
        CHECK(Listed(session.CatMachine, false) == left);
        CHECK(Listed(danMachine, false) == left);
    }
}

/// <summary>
/// Port-only (Redux HD): a session rolled over takes new machines at its old host's address, one typed on a LAN or an
/// internet game's code: a search there takes no answer naming another port (issue #25), and the new hub's named the one
/// it had listened on as a guest, so nobody new found the room.
/// </summary>
TEST_CASE("directplay: a session rolled over is found and joined at the address its host had")
{
    JoinWhereTheHostWas("127.0.0.1:29401");
}

TEST_CASE("directplay: an internet game rolled over, over its links, is found and joined by its code")
{
    MCTestContextScope scope;
    MCFakeSignalBoard board;
    board.Host("K7QF", "this game");
    scope.Context().SetNet(std::make_unique<MCIceTransport>(board.Endpoint("this game")));
    JoinWhereTheHostWas("K7QF:29402");
}

/// <summary>
/// Port-only (Redux HD): a player the host removes (REMOVE) is out of the machines a rollover picks from at once, though
/// its link stays for the farewell's grace: should the host go meanwhile, the session goes on under the next machine
/// (Cat's), never the removed one (Ann's, the earliest joined), and the removed player isn't in it. Ann's own machine,
/// told no more of the machines, takes nothing over either: the session ends for it. Red before: each took it over.
/// </summary>
TEST_CASE("directplay: a removed player's machine never takes the session over during its farewell's grace")
{
    constexpr auto Grace = std::chrono::milliseconds(10000);
    ThreeMachines session(28994);
    REQUIRE(session.Host->SuccessorPlayer() == std::optional(session.Ann));
    REQUIRE(session.Host->RemovePlayer(session.Ann, Grace));
    CHECK(session.Host->SuccessorPlayer() == std::optional(session.Cat));
    // Cat's machine hears the machines without Ann's before the host goes.
    Drain(session.CatMachine, {*session.Host, session.AnnMachine});
    session.Host.reset();

    const std::vector<Received> cat = Drain(session.CatMachine, {session.AnnMachine});
    CHECK(HubLeft(cat, session.Bob, session.Team));
    CHECK(std::ranges::contains(SystemTypes(cat), uint32_t{DPSYS_HOST}));
    CHECK(session.CatMachine.IsSessionHostPlayer(session.Cat));
    const std::map<uint32_t, std::string> players{{session.Cat, "Cat"}};
    CHECK(Listed(session.CatMachine, false) == players);

    const std::vector<uint32_t> ann = SystemTypes(Drain(session.AnnMachine, {session.CatMachine}));
    CHECK(std::ranges::contains(ann, uint32_t{DPSYS_SESSIONLOST}));
    CHECK(!std::ranges::contains(ann, uint32_t{DPSYS_HOST}));
}

/// <summary>
/// A host that leaves the session (Leave, the game's EXIT and quit) hands it on as one whose link is cut; one that
/// closes it (Close: a host restarting into an update, whose guests wait for it) ends it for everyone.
/// </summary>
TEST_CASE("directplay: a host that leaves hands the session on; one that closes it ends it for everyone")
{
    {
        ThreeMachines session(28962);
        REQUIRE_EQ(session.Host->Leave(), DP_OK);
        const std::vector<Received> ann = Drain(session.AnnMachine, {session.CatMachine});
        const std::vector<Received> cat = Drain(session.CatMachine, {session.AnnMachine});
        CHECK(HubLeft(ann, session.Bob, session.Team));
        CHECK(HubLeft(cat, session.Bob, session.Team));
        CHECK(Listed(session.CatMachine, false) ==
              (std::map<uint32_t, std::string>{{session.Ann, "Ann"}, {session.Cat, "Cat"}}));
    }

    ThreeMachines session(28963);
    REQUIRE_EQ(session.Host->Close(), DP_OK);
    CHECK(SystemTypes(Drain(session.AnnMachine, {session.CatMachine})) ==
          std::vector<uint32_t>{uint32_t{DPSYS_SESSIONLOST}});
    CHECK(SystemTypes(Drain(session.CatMachine, {session.AnnMachine})) ==
          std::vector<uint32_t>{uint32_t{DPSYS_SESSIONLOST}});
}

/// <summary>
/// A host that closes its session with a joiner's message still unread on its link, the joiner sending on before it
/// reads the end: every machine still learns that the session ends, and none takes it over. (A socket closed with bytes
/// unread resets its connection, and Windows then throws away what the other end hadn't read: the word that the session
/// ends with it, so the joiner took over a room its host had closed.)
/// </summary>
TEST_CASE("directplay: a host that closes its session with a joiner's message unread still ends it for everyone")
{
    // Long enough for bytes sent on the loopback to reach the other end's computer.
    constexpr uint32_t ArrivesMs = 100;
    ThreeMachines session(28991);
    const std::vector<uint8_t> message(64, 0x5a);
    REQUIRE_EQ(session.AnnMachine.Send(session.Ann, session.Cat, 0, message), DP_OK);
    SDL_Delay(ArrivesMs);
    REQUIRE_EQ(session.Host->Close(), DP_OK);
    SDL_Delay(ArrivesMs);
    REQUIRE_EQ(session.AnnMachine.Send(session.Ann, session.Cat, 0, message), DP_OK);
    SDL_Delay(ArrivesMs);
    CHECK(SystemTypes(Drain(session.AnnMachine, {session.CatMachine, *session.Host})) ==
          std::vector<uint32_t>{uint32_t{DPSYS_SESSIONLOST}});
    CHECK(SystemTypes(Drain(session.CatMachine, {session.AnnMachine, *session.Host})) ==
          std::vector<uint32_t>{uint32_t{DPSYS_SESSIONLOST}});
}

/// <summary>
/// Only a machine itself comes back as itself: a connection to the new hub asking to be Cat's machine with another key
/// is refused and closed, and Cat's own comes back after it. (Machines are numbered as they join: the host's 0, Ann's
/// 1, Cat's 2.)
/// </summary>
TEST_CASE("directplay: a machine coming back to the new hub with the wrong key is refused")
{
    constexpr uint16_t port = 28964;
    constexpr uint32_t catMachine = 2;
    ThreeMachines session(port);
    const std::vector<DPSESSIONDESC2> sessions = Enumerate(session.CatMachine, *session.Host, 0);
    REQUIRE_EQ(sessions.size(), size_t{1});
    session.Host.reset();

    // Ann's machine takes over; Cat's isn't pumped yet, so its slot waits.
    std::vector<Received> ann = Drain(session.AnnMachine, {});
    REQUIRE(std::ranges::contains(SystemTypes(ann), uint32_t{DPSYS_HOST}));

    // A search on the session's port is answered by the new hub, naming that port: an impostor connects there and
    // asks to be Cat's machine.
    uint16_t hubPort = 0;
    {
        const MCSocket::Handle udp = MCSocket::OpenUdp(0);
        REQUIRE(udp != MCSocket::InvalidHandle);
        std::vector<uint8_t> query;
        PutU32(query, RawMagic);
        query.push_back(1);
        PutGuid(query, TestApplication);
        REQUIRE(MCSocket::SendTo(udp, {MCSocket::LoopbackIp, port}, query));

        for (int attempt = 0; attempt < SearchAttempts * 10 && hubPort == 0; attempt++)
        {
            session.AnnMachine.Pump();
            std::array<uint8_t, 1500> answer{};
            MCSocket::Address from;

            // Magic, kind, then the port joins go to.
            if (MCSocket::ReceiveFrom(udp, answer, from) > 7)
            {
                hubPort = static_cast<uint16_t>(answer[5] | (answer[6] << 8));
            }

            SDL_Delay(1);
        }

        MCSocket::Close(udp);
    }

    REQUIRE(hubPort != 0);
    CHECK_EQ(hubPort, port);
    const MCSocket::Handle impostor = MCSocket::ConnectTcp({MCSocket::LoopbackIp, hubPort}, 1000);
    REQUIRE(impostor != MCSocket::InvalidHandle);
    std::vector<uint8_t> resume;
    PutU32(resume, RawMagic);
    PutGuid(resume, TestApplication);
    PutGuid(resume, sessions[0].guidInstance);
    PutU32(resume, catMachine);
    const std::vector<uint8_t> wrongKey(32, 0x5a);
    PutBlob(resume, wrongKey);
    PutBlob(resume, wrongKey);
    PutU32(resume, 1);
    resume.push_back(0);
    resume.push_back(0);
    REQUIRE_EQ(MCSocket::Send(impostor, RawFrame(ResumeFrame, resume)), static_cast<int>(resume.size() + 5));
    const auto refused = RawRead(impostor, {session.AnnMachine});
    REQUIRE(refused.has_value());
    CHECK_EQ(int{refused->first}, int{ResumeReplyFrame});
    CHECK(ReplyResult(refused->second) != uint32_t{DP_OK});
    CHECK(RawClosed(impostor, {session.AnnMachine}));
    MCSocket::Close(impostor);

    // Cat's own machine comes back, its player Cat's as before.
    const std::vector<Received> cat = Drain(session.CatMachine, {session.AnnMachine});
    CHECK(HubLeft(cat, session.Bob, session.Team));
    CHECK(Listed(session.AnnMachine, false) ==
          (std::map<uint32_t, std::string>{{session.Ann, "Ann"}, {session.Cat, "Cat"}}));
    REQUIRE_EQ(session.CatMachine.Send(session.Cat, session.Ann, 0, Bytes("me")), DP_OK);
    std::optional<Received> me = NextAmong(session.AnnMachine, {session.CatMachine});
    REQUIRE(me.has_value());
    CHECK_EQ(me->From, session.Cat);
}

namespace
{
    /// <summary>
    /// An internet game's service as one machine goes by it (MCDirectPlay::SetHostService): what it has said of the host,
    /// and its answer once asked for the game.
    /// </summary>
    struct ScriptedHostService
    {
        MCHostWords Words;
        /// <summary>The match's battle loads on this machine: what the service says waits.</summary>
        bool Loading = false;
        MCHostAnswer Answer = MCHostAnswer::Given;
        /// <summary>How long it's asked, the host's link gone.</summary>
        std::chrono::milliseconds AskFor = MCSessionManager::InternetRolloverWait;
        int32_t Asked = 0;

        MCHostService Service()
        {
            return {.Words = [this] { return std::optional(Words); },
                    .Loading = [this] { return Loading; },
                    .AskFor = [this] { return AskFor; },
                    .Ask = [this] { Asked++; },
                    .Answer = [this] { return Answer; }};
        }
    };

    /// <summary>
    /// Three machines (<see cref="ThreeMachines"/>) on a network inside the process, each of whose links to the host can
    /// be cut alone, the waits of Ann's and Cat's machines by a clock the test moves.
    /// </summary>
    struct ClockedMachines
    {
        explicit ClockedMachines(uint16_t port)
            : Net(Scope.Context().SetNet(std::make_unique<MCLoopbackTransport>())), Session(port)
        {
            for (MCDirectPlay& machine : {std::ref(Session.AnnMachine), std::ref(Session.CatMachine)})
            {
                machine.SetClockForTests([this] { return Now; });
            }
        }

        /// <summary>Moves the clock on by <paramref name="time"/>.</summary>
        void Pass(std::chrono::milliseconds time) { Now += static_cast<uint64_t>(time.count()); }

        /// <summary>
        /// The session an internet game's from now: its machines hear what its service says of the host
        /// (<see cref="ToAnn"/>, <see cref="ToCat"/>), and wait for each other as the game sets them to.
        /// </summary>
        void OnInternet()
        {
            for (auto& [machine, service] : {std::pair{std::ref(Session.AnnMachine), std::ref(ToAnn)},
                                             std::pair{std::ref(Session.CatMachine), std::ref(ToCat)}})
            {
                machine.get().SetRolloverReach([] { return true; }, MCSessionManager::InternetRolloverWait,
                                               MCSessionManager::InternetReturnWait);
                machine.get().SetHostService(service.get().Service());
            }
        }

        /// <summary>The host says something to everyone, as its pings do.</summary>
        void HostSends() { REQUIRE_EQ(Session.Host->Send(Session.Bob, DPID_ALLPLAYERS, 0, Bytes("ping")), DP_OK); }

        /// <summary>The host says something, and both guests' machines hear it.</summary>
        void HostIsHeard()
        {
            HostSends();
            REQUIRE_EQ(Drain(Session.AnnMachine, {Session.CatMachine}).size(), size_t{1});
            REQUIRE_EQ(Drain(Session.CatMachine, {Session.AnnMachine}).size(), size_t{1});
        }

        /// <summary>Whether Ann's machine takes the session over now, or (<see cref="CatTakesOver"/>) Cat's.</summary>
        bool AnnTakesOver() { return TakesOver(Session.AnnMachine, Session.CatMachine); }
        bool CatTakesOver() { return TakesOver(Session.CatMachine, Session.AnnMachine); }

        static bool TakesOver(MCDirectPlay& machine, MCDirectPlay& other)
        {
            return std::ranges::contains(SystemTypes(Drain(machine, {other})), uint32_t{DPSYS_HOST});
        }

        /// <summary>Cuts a link to the host, the other left as it is: Ann's the first the host accepted, Cat's the second.</summary>
        void CutAnnsLink() { CutLink(0); }
        void CutCatsLink() { CutLink(1); }

        void CutLink(size_t link)
        {
            const std::vector<MCSocket::Handle> accepted = Net.Accepted();
            REQUIRE_EQ(accepted.size(), size_t{2});
            Net.Close(accepted[link]);
        }

        /// <summary>Whether <paramref name="machine"/>'s session is as it was: a joiner's, every player in it, no one told.</summary>
        void CheckAsItWas(MCDirectPlay& machine)
        {
            CHECK(Drain(machine, {}).empty());
            CHECK(machine.IsSessionHostPlayer(Session.Bob));
            CHECK(Listed(machine, false) ==
                  (std::map<uint32_t, std::string>{{Session.Bob, "Bob"}, {Session.Ann, "Ann"}, {Session.Cat, "Cat"}}));
        }

        /// <summary>The same for both guests' machines, their links to the host up.</summary>
        void CheckNothingChanged()
        {
            for (MCDirectPlay& machine : {std::ref(Session.AnnMachine), std::ref(Session.CatMachine)})
            {
                CheckAsItWas(machine);
                CHECK(!machine.RollingOver());
            }
        }

        /// <summary>Whether <paramref name="machine"/> has lost the session, and hears nothing else.</summary>
        static bool Lost(MCDirectPlay& machine)
        {
            return SystemTypes(Drain(machine, {})) == std::vector<uint32_t>{uint32_t{DPSYS_SESSIONLOST}};
        }

        MCTestContextScope Scope;
        MCLoopbackTransport& Net;
        /// <summary>The clock: past any wait counted from 0.</summary>
        uint64_t Now = 100000;
        ThreeMachines Session;
        /// <summary>The service as Ann's game goes by it and as Cat's does (<see cref="OnInternet"/>).</summary>
        ScriptedHostService ToAnn;
        ScriptedHostService ToCat;
    };

    /// <summary>The silence that confirms the service's word (HostSilenceMs), just short of it, and just past.</summary>
    constexpr auto NotYetSilent = std::chrono::milliseconds(4999);
    constexpr auto Silent = std::chrono::milliseconds(5001);
    /// <summary>The gap between two questions to the service (HostAskEveryMs).</summary>
    constexpr auto AskEvery = std::chrono::seconds(2);
    /// <summary>A silence longer than any of the waits.</summary>
    constexpr auto LongSilence = std::chrono::seconds(60);
    /// <summary>How long a question out as the time to ask is up has yet for its answer (HostAnswerMs).</summary>
    constexpr auto AnswerTakes = std::chrono::milliseconds(5000);
}

/// <summary>
/// Port-only (Redux HD): an internet game's host gone, its link still up (the link's own end takes up to 31 seconds).
/// The service's word that the host is away, with 5 seconds of silence after it, has the next in line ask the service for
/// the game and take the session over with its yes; Cat, who isn't, asks nothing and waits however long the silence for
/// the word that the game has a new host, which counts at once. Under the new host that word is spent: silence alone is
/// nothing, and the next word begins it again.
/// </summary>
TEST_CASE(
    "directplay: told its host is away, the next in line takes over after 5 seconds' silence, the others once told")
{
    ClockedMachines machines(29723);
    machines.OnInternet();
    ThreeMachines& session = machines.Session;
    machines.HostIsHeard();
    machines.ToAnn.Words.Away++;
    machines.ToCat.Words.Away++;
    CHECK(!machines.AnnTakesOver());
    machines.Pass(NotYetSilent);
    CHECK(!machines.AnnTakesOver());
    machines.Pass(Silent - NotYetSilent);
    CHECK(machines.AnnTakesOver());

    machines.Pass(LongSilence / 4);
    CHECK(Drain(session.CatMachine, {session.AnnMachine}).empty());
    CHECK(!session.CatMachine.RollingOver());
    CHECK_EQ(machines.ToCat.Asked, 0);
    machines.ToCat.Words.Moved++;
    CHECK(HubLeft(Drain(session.CatMachine, {session.AnnMachine}), session.Bob, session.Team));
    CHECK(!session.CatMachine.RollingOver());

    machines.Pass(LongSilence);
    CHECK(!machines.CatTakesOver());
    machines.ToCat.Words.Away++;
    CHECK(!machines.CatTakesOver());
    machines.Pass(LongSilence);
    CHECK(machines.CatTakesOver());
}

/// <summary>
/// Port-only (Redux HD): the service settles who hosts a game, so nothing of the session changes before it has said yes:
/// Ann's machine asks once and stays a joiner under Bob, however long the answer takes and whatever comes meanwhile: he's
/// heard again, or says goodbye (back too late to a game given away, he leaves his room), or her link to him ends. Red
/// before: his goodbye ended her session, which the service had made her the host of, and her link's end made her a host
/// before the service had said anything.
/// </summary>
TEST_CASE("directplay: the next in line asks the service for its silent host's game, and nothing changes till its yes")
{
    enum class Meanwhile
    {
        Silent,
        Heard,
        Goodbye,
        LinkEnds,
    };

    for (const Meanwhile meanwhile : {Meanwhile::Silent, Meanwhile::Heard, Meanwhile::Goodbye, Meanwhile::LinkEnds})
    {
        ClockedMachines machines(29737);
        machines.OnInternet();
        machines.ToAnn.Answer = MCHostAnswer::Awaited;
        machines.HostIsHeard();
        machines.ToAnn.Words.Away++;
        machines.ToCat.Words.Away++;
        machines.CheckNothingChanged();
        machines.Pass(Silent);
        machines.CheckNothingChanged();
        machines.Pass(LongSilence);
        machines.CheckNothingChanged();

        switch (meanwhile)
        {
            case Meanwhile::Silent:
                break;
            case Meanwhile::Heard:
            {
                machines.HostIsHeard();
                break;
            }
            case Meanwhile::Goodbye:
            {
                REQUIRE_EQ(machines.Session.Host->Close(), DP_OK);
                break;
            }
            case Meanwhile::LinkEnds:
            {
                machines.CutAnnsLink();
                break;
            }
        }

        machines.CheckAsItWas(machines.Session.AnnMachine);
        machines.Pass(Silent);
        machines.CheckAsItWas(machines.Session.AnnMachine);
        CHECK_EQ(machines.ToAnn.Asked, 1);
        CHECK_EQ(machines.ToCat.Asked, 0);
        machines.ToAnn.Answer = MCHostAnswer::Given;
        CHECK(machines.AnnTakesOver());
        CHECK_EQ(machines.ToAnn.Asked, 1);
    }
}

/// <summary>
/// Port-only (Redux HD): the service won't give the game: his socket is in again. With her link to him up the session is
/// as it was, the word forgotten, and only a further word asks again. With his goodbye read meanwhile it ends as he said;
/// with her link gone it goes on without her, and she loses it at once.
/// </summary>
TEST_CASE("directplay: a no from the service, and the next in line leaves the session be until its host is away again")
{
    {
        ClockedMachines machines(29739);
        machines.OnInternet();
        machines.ToAnn.Answer = MCHostAnswer::Refused;
        machines.HostIsHeard();
        machines.ToAnn.Words.Away++;
        machines.CheckNothingChanged();
        machines.Pass(Silent);
        machines.CheckNothingChanged();
        machines.CheckNothingChanged();
        CHECK_EQ(machines.ToAnn.Asked, 1);
        machines.ToAnn.Answer = MCHostAnswer::Given;
        machines.Pass(LongSilence);
        machines.CheckNothingChanged();
        machines.HostIsHeard();
        CHECK_EQ(machines.ToAnn.Asked, 1);

        machines.ToAnn.Words.Away++;
        machines.CheckNothingChanged();
        machines.Pass(Silent);
        CHECK(machines.AnnTakesOver());
        CHECK_EQ(machines.ToAnn.Asked, 2);
    }

    for (const bool goodbye : {true, false})
    {
        ClockedMachines machines(29739);
        machines.OnInternet();
        machines.ToAnn.Answer = MCHostAnswer::Awaited;
        machines.HostIsHeard();
        machines.ToAnn.Words.Away++;
        machines.CheckNothingChanged();
        machines.Pass(Silent);
        machines.CheckNothingChanged();

        if (goodbye)
        {
            REQUIRE_EQ(machines.Session.Host->Close(), DP_OK);
            // (His end closes its links once they've read it, or here at once.)
            machines.Session.Host.reset();
        }
        else
        {
            machines.CutAnnsLink();
        }

        machines.CheckAsItWas(machines.Session.AnnMachine);
        machines.ToAnn.Answer = MCHostAnswer::Refused;
        CHECK(ClockedMachines::Lost(machines.Session.AnnMachine));
        CHECK_EQ(machines.ToAnn.Asked, 1);
    }
}

/// <summary>
/// Port-only (Redux HD): the question for her silent host's game closed with no answer, her link to him up. It's no no:
/// the service may have made her the host, its yes lost on the way, and says nothing more of it unasked. The session is as
/// it was, and she asks again every 2 seconds, until he's heard (he lives, and the word is spent) or the service answers.
/// After half a minute of it, every 10 seconds: the service's tries a minute are her whole network's. His link ended, it's
/// every 2 again. Red before: she took it for a no, and asked nothing more until her link to him ended.
/// </summary>
TEST_CASE("directplay: a question the service never answered is asked again every 2 seconds while the host is silent")
{
    constexpr auto AskSeldom = std::chrono::seconds(10);
    constexpr auto AskOftenFor = std::chrono::seconds(30);
    constexpr auto Just = std::chrono::milliseconds(1);

    for (const bool heard : {false, true})
    {
        const auto tries = heard ? 2 : static_cast<int32_t>(AskOftenFor / AskEvery);
        ClockedMachines machines(29739);
        machines.OnInternet();
        machines.ToAnn.Answer = MCHostAnswer::Unanswered;
        machines.HostIsHeard();
        machines.ToAnn.Words.Away++;
        machines.CheckNothingChanged();
        machines.Pass(Silent);

        for (int32_t asked = 1; asked <= tries; asked++)
        {
            machines.CheckNothingChanged();
            machines.CheckNothingChanged();
            CHECK_EQ(machines.ToAnn.Asked, asked);
            machines.Pass(AskEvery - Just);
            machines.CheckNothingChanged();
            CHECK_EQ(machines.ToAnn.Asked, asked);
            machines.Pass(Just);
        }

        if (heard)
        {
            machines.HostIsHeard();
            machines.Pass(LongSilence);
            machines.CheckNothingChanged();
            CHECK_EQ(machines.ToAnn.Asked, tries);
            continue;
        }

        machines.Pass(AskSeldom - AskEvery - Just);
        machines.CheckNothingChanged();
        CHECK_EQ(machines.ToAnn.Asked, tries);
        machines.Pass(Just);
        machines.CheckNothingChanged();
        CHECK_EQ(machines.ToAnn.Asked, tries + 1);

        machines.CutAnnsLink();
        machines.Pass(AskEvery - Just);
        machines.CheckAsItWas(machines.Session.AnnMachine);
        CHECK_EQ(machines.ToAnn.Asked, tries + 1);
        machines.Pass(Just);
        machines.ToAnn.Answer = MCHostAnswer::Given;
        CHECK(machines.AnnTakesOver());
        CHECK_EQ(machines.ToAnn.Asked, tries + 2);
    }
}

/// <summary>
/// Port-only (Redux HD): Ann's link to Bob ends by itself. She asks the service for his game at once, and is its host with
/// its yes alone; Cat, whose link ends too, asks nothing and comes to her.
/// The first no is no answer yet: he may have left a moment ago, his socket still closing, and she asks again 2 seconds
/// after, no sooner though the service has said by then that he's away. Red before: she was the host as her link ended,
/// whatever the service then said.
/// </summary>
TEST_CASE("directplay: a guest whose link to its host ends asks the service for the game, and hosts with its yes alone")
{
    ClockedMachines machines(28500);
    machines.OnInternet();
    ThreeMachines& session = machines.Session;
    machines.ToAnn.Answer = MCHostAnswer::Awaited;
    machines.HostIsHeard();
    machines.CutAnnsLink();
    machines.CheckAsItWas(session.AnnMachine);
    CHECK_EQ(machines.ToAnn.Asked, 1);
    CHECK(session.AnnMachine.RollingOver());
    machines.ToAnn.Answer = MCHostAnswer::Refused;
    machines.CheckAsItWas(session.AnnMachine);
    machines.CheckAsItWas(session.AnnMachine);
    CHECK_EQ(machines.ToAnn.Asked, 1);

    machines.ToAnn.Answer = MCHostAnswer::Given;
    machines.ToAnn.Words.Away++;
    machines.Pass(AskEvery - std::chrono::milliseconds(1));
    machines.CheckAsItWas(session.AnnMachine);
    CHECK_EQ(machines.ToAnn.Asked, 1);
    machines.Pass(std::chrono::milliseconds(1));
    CHECK(machines.AnnTakesOver());
    CHECK_EQ(machines.ToAnn.Asked, 2);

    machines.CutCatsLink();
    CHECK(HubLeft(Drain(session.CatMachine, {session.AnnMachine}), session.Bob, session.Team));
    CHECK_EQ(machines.ToCat.Asked, 0);
}

/// <summary>
/// Port-only (Redux HD): the service never gives Ann the game of the host her link to has ended: he's still in it, or it
/// can't be reached. She asks every 2 seconds, for 30 in a room and 10 in a battle, and then loses the session: never the
/// host of a second one. Answered at last within that time, she hosts it. A game the service can't give her at all is lost
/// at once, and one whose host is back in after it said he was away. Red before: she was the host all along.
/// </summary>
TEST_CASE("directplay: a guest the service never gives its host's game asks every 2 seconds, then loses the session")
{
    constexpr auto Just = std::chrono::milliseconds(1);
    constexpr auto InARoom = MCSessionManager::InternetRolloverWait;
    constexpr auto InBattle = std::chrono::milliseconds(10000);

    /// <summary>What the service says to every question but the last, for how long it's asked, and whether it gives in.</summary>
    struct Tries
    {
        MCHostAnswer Says;
        std::chrono::milliseconds Wait;
        bool GivenAtLast;
    };

    for (const auto& [says, wait, givenAtLast] :
         {Tries{MCHostAnswer::Refused, InARoom, false}, Tries{MCHostAnswer::Unanswered, InARoom, true},
          Tries{MCHostAnswer::Refused, InBattle, false}})
    {
        ClockedMachines machines(29742);
        machines.OnInternet();
        MCDirectPlay& ann = machines.Session.AnnMachine;
        machines.ToAnn.Answer = says;
        machines.ToAnn.AskFor = wait;
        machines.HostIsHeard();
        machines.CutAnnsLink();
        const auto tries = static_cast<int32_t>(wait / AskEvery);

        for (int32_t asked = 1; asked <= tries; asked++)
        {
            machines.CheckAsItWas(ann);
            CHECK_EQ(machines.ToAnn.Asked, asked);
            machines.Pass(AskEvery - Just);
            machines.CheckAsItWas(ann);
            CHECK_EQ(machines.ToAnn.Asked, asked);

            if (givenAtLast && asked == tries - 1)
            {
                machines.ToAnn.Answer = MCHostAnswer::Given;
                machines.Pass(Just);
                CHECK(machines.AnnTakesOver());
                break;
            }

            machines.Pass(Just);
        }

        CHECK_EQ(ClockedMachines::Lost(ann), !givenAtLast);
    }

    // One whose socket hangs unanswered is given up too, its link to him gone, once its answer has had its time.
    {
        ClockedMachines machines(29742);
        machines.OnInternet();
        machines.ToAnn.Answer = MCHostAnswer::Awaited;
        machines.HostIsHeard();
        machines.CutAnnsLink();
        machines.CheckAsItWas(machines.Session.AnnMachine);
        machines.Pass(MCSessionManager::InternetRolloverWait + AnswerTakes - Just);
        machines.CheckAsItWas(machines.Session.AnnMachine);
        machines.Pass(Just);
        CHECK(ClockedMachines::Lost(machines.Session.AnnMachine));
        CHECK_EQ(machines.ToAnn.Asked, 1);
    }

    // A battle's last question, 8 seconds after her link ended, answered as her time to ask is up: a yes is still one
    // (the service gives a host's game once he has been silent 20 seconds, her link's end taking 13 of them), and with a
    // no she asks no more.
    for (const bool given : {true, false})
    {
        constexpr auto AnswerSlow = std::chrono::milliseconds(2200);
        ClockedMachines machines(29742);
        machines.OnInternet();
        MCDirectPlay& ann = machines.Session.AnnMachine;
        machines.ToAnn.Answer = MCHostAnswer::Refused;
        machines.ToAnn.AskFor = InBattle;
        machines.HostIsHeard();
        machines.CutAnnsLink();
        const auto last = static_cast<int32_t>(InBattle / AskEvery);

        for (int32_t asked = 1; asked < last; asked++)
        {
            machines.CheckAsItWas(ann);
            machines.Pass(AskEvery);
        }

        machines.ToAnn.Answer = MCHostAnswer::Awaited;
        machines.CheckAsItWas(ann);
        CHECK_EQ(machines.ToAnn.Asked, last);
        machines.Pass(AnswerSlow);
        machines.CheckAsItWas(ann);
        machines.ToAnn.Answer = given ? MCHostAnswer::Given : MCHostAnswer::Refused;
        CHECK(given ? machines.AnnTakesOver() : ClockedMachines::Lost(ann));
        CHECK_EQ(machines.ToAnn.Asked, last);
    }

    for (const bool backIn : {true, false})
    {
        ClockedMachines machines(29742);
        machines.OnInternet();
        machines.HostIsHeard();
        machines.CutAnnsLink();

        if (backIn)
        {
            machines.ToAnn.Answer = MCHostAnswer::Refused;
            machines.ToAnn.Words.Away++;
        }
        else
        {
            machines.ToAnn.Answer = MCHostAnswer::Never;
        }

        CHECK(ClockedMachines::Lost(machines.Session.AnnMachine));
        CHECK_EQ(machines.ToAnn.Asked, 1);
    }
}

/// <summary>
/// Port-only (Redux HD): the service has given Bob's game to Ann, and says so to Cat, whose machine hears Bob still, or his
/// goodbye (back too late, he leaves the room that's no longer his), or its link to him end, with it: she comes to Ann at
/// once. Under Ann his goodbye is nothing: she leaves too, and Cat asks for the game as ever. Red before: his goodbye
/// ended her session, the room going on under Ann, and heard, he kept her in a session of their own; read with the word,
/// it was still held against Ann, whose leaving ended Cat's session.
/// </summary>
TEST_CASE("directplay: a guest told the game has a new host goes to it at once, whatever the old one says")
{
    enum class Meanwhile
    {
        Heard,
        Goodbye,
        LinkEnds,
    };

    for (const Meanwhile meanwhile : {Meanwhile::Heard, Meanwhile::Goodbye, Meanwhile::LinkEnds})
    {
        ClockedMachines machines(28502);
        machines.OnInternet();
        ThreeMachines& session = machines.Session;
        machines.HostIsHeard();
        machines.ToAnn.Words.Away++;
        machines.ToCat.Words.Away++;
        CHECK(!machines.AnnTakesOver());
        machines.Pass(Silent);
        REQUIRE(machines.AnnTakesOver());

        switch (meanwhile)
        {
            case Meanwhile::Heard:
            {
                machines.HostSends();
                break;
            }
            case Meanwhile::Goodbye:
            {
                REQUIRE_EQ(session.Host->Close(), DP_OK);
                // (His end closes its links once they've read it, or here at once.)
                session.Host.reset();
                break;
            }
            case Meanwhile::LinkEnds:
            {
                machines.CutCatsLink();
                break;
            }
        }

        machines.ToCat.Words.Moved++;
        CHECK(HubLeft(Drain(session.CatMachine, {session.AnnMachine}), session.Bob, session.Team));
        CHECK(session.CatMachine.IsSessionHostPlayer(session.Ann));

        // What Bob said went with him: Ann leaves in her turn, and Cat, the next in line now, asks for the game.
        CHECK_EQ(machines.ToCat.Asked, 0);
        REQUIRE_EQ(session.AnnMachine.Leave(), DP_OK);
        CHECK(machines.CatTakesOver());
        CHECK_EQ(machines.ToCat.Asked, 1);
    }
}

/// <summary>
/// Port-only (Redux HD): the service gives the game to another guest than the one next in line here (one of the two hadn't
/// heard of a leave): that one isn't a second host as its link ends, and goes to the machine after it.
/// </summary>
TEST_CASE("directplay: the next in line never hosts a game the service has given to another guest")
{
    ClockedMachines machines(29744);
    machines.OnInternet();
    MCDirectPlay& ann = machines.Session.AnnMachine;
    machines.HostIsHeard();
    machines.ToAnn.Words.Moved++;
    machines.CutAnnsLink();
    CHECK(Drain(ann, {machines.Session.CatMachine}).empty());
    CHECK(ann.RollingOver());
    CHECK_EQ(machines.ToAnn.Asked, 0);
    machines.Pass(MCSessionManager::InternetRolloverWait + std::chrono::milliseconds(1));
    CHECK(ClockedMachines::Lost(ann));
}

/// <summary>
/// Port-only (Redux HD; the user's, 23 Dec: "Show it"): a guest whose link to its internet host is gone is told so a
/// moment later (MCDirectPlay::HostLink), whether it asks the service for the game or waits for the game's next host, and
/// for as long: until it hosts the game or comes back to the new host's, or the session is lost. A host who leaves is
/// replaced sooner, so nobody is told; nor of a silence, its link still up. The log says when it starts and ends, with no
/// address in it. Red before: nothing knew.
/// </summary>
TEST_CASE("directplay: a guest whose link to its internet host is gone is told so, until the game goes on or is lost")
{
    constexpr auto Just = std::chrono::milliseconds(1);
    constexpr std::string_view Starts = "; reconnecting";
    constexpr std::string_view Ends = "no longer reconnecting";
    // Ann's question as her link ended had a no: she's told of it by then, and asks again this much later.
    constexpr auto UntilAskedAgain = AskEvery - MCDirectPlay::ReconnectingAfter;
    // The two guests' links gone, both told of it once its moment has passed.
    const auto told = [&](ClockedMachines& machines)
    {
        MCDirectPlay& ann = machines.Session.AnnMachine;
        MCDirectPlay& cat = machines.Session.CatMachine;
        machines.OnInternet();
        machines.ToAnn.Answer = MCHostAnswer::Refused;
        machines.HostIsHeard();
        CHECK(ann.HostLink() == MCHostLink::Up);
        machines.CutAnnsLink();
        machines.CutCatsLink();
        machines.CheckAsItWas(ann);
        machines.CheckAsItWas(cat);
        CHECK(ann.HostLink() == MCHostLink::JustEnded);
        CHECK(cat.HostLink() == MCHostLink::JustEnded);
        machines.Pass(MCDirectPlay::ReconnectingAfter - Just);
        machines.CheckAsItWas(ann);
        machines.CheckAsItWas(cat);
        CHECK(ann.HostLink() == MCHostLink::JustEnded);
        CHECK(cat.HostLink() == MCHostLink::JustEnded);
        machines.Pass(Just);
        machines.CheckAsItWas(ann);
        machines.CheckAsItWas(cat);
        CHECK(ann.HostLink() == MCHostLink::Reconnecting);
        CHECK(cat.HostLink() == MCHostLink::Reconnecting);
    };

    {
        const MCTest::Scope goesOn("the service gives Ann the game, and Cat comes to her");
        const MCTest::LogLines log;
        ClockedMachines machines(28504);
        told(machines);
        machines.ToAnn.Answer = MCHostAnswer::Given;
        machines.ToAnn.Words.Away++;
        machines.Pass(UntilAskedAgain);
        REQUIRE(machines.AnnTakesOver());
        CHECK(machines.Session.AnnMachine.HostLink() == MCHostLink::Up);
        CHECK(HubLeft(Drain(machines.Session.CatMachine, {machines.Session.AnnMachine}), machines.Session.Bob,
                      machines.Session.Team));
        CHECK(machines.Session.CatMachine.HostLink() == MCHostLink::Up);

        for (const std::string_view said : {Starts, Ends})
        {
            const std::vector<std::string> lines = log.Holding(said);
            CHECK_EQ(lines.size(), size_t{2});
            CHECK(std::ranges::none_of(lines, [](const std::string& line) { return line.contains("127.0.0.1"); }));
        }

        // Ann hosts: nothing to tell her, whatever becomes of Cat's link; and Cat is told of that one's end anew.
        MCDirectPlay& cat = machines.Session.CatMachine;
        machines.Pass(2 * MCDirectPlay::ReconnectingAfter);
        machines.ToCat.Answer = MCHostAnswer::Refused;
        machines.Net.Close(machines.Net.Accepted().back());
        CHECK(!Drain(machines.Session.AnnMachine, {}).empty());
        Drain(cat, {});
        CHECK(cat.HostLink() == MCHostLink::JustEnded);
        machines.Pass(MCDirectPlay::ReconnectingAfter);
        Drain(cat, {});
        CHECK(cat.HostLink() == MCHostLink::Reconnecting);
        Drain(machines.Session.AnnMachine, {});
        CHECK(machines.Session.AnnMachine.HostLink() == MCHostLink::Up);
    }

    {
        const MCTest::Scope both("Ann takes the game and Cat back, and goes, before Cat's next look");
        ClockedMachines machines(28504);
        told(machines);
        MCDirectPlay& ann = machines.Session.AnnMachine;
        MCDirectPlay& cat = machines.Session.CatMachine;
        machines.ToAnn.Answer = MCHostAnswer::Given;
        machines.ToAnn.Words.Away++;
        machines.ToCat.Answer = MCHostAnswer::Refused;
        machines.Pass(UntilAskedAgain);
        CHECK(std::ranges::contains(SystemTypes(Drain(ann, {})), uint32_t{DPSYS_HOST}));
        REQUIRE_EQ(ann.Leave(), DP_OK);
        CHECK(!Drain(cat, {}).empty());
        CHECK_EQ(machines.ToCat.Asked, 1);
        CHECK(cat.HostLink() == MCHostLink::JustEnded);
        machines.Pass(MCDirectPlay::ReconnectingAfter);
        CHECK(Drain(cat, {}).empty());
        CHECK(cat.HostLink() == MCHostLink::Reconnecting);
    }

    {
        const MCTest::Scope lost("nobody is given the game");
        ClockedMachines machines(28504);
        told(machines);
        machines.Pass(MCSessionManager::InternetRolloverWait);
        CHECK(ClockedMachines::Lost(machines.Session.AnnMachine));
        // (Her last answer has had its time too, then.)
        machines.Pass(AnswerTakes);
        CHECK(ClockedMachines::Lost(machines.Session.CatMachine));
        CHECK(machines.Session.AnnMachine.HostLink() == MCHostLink::Up);
        CHECK(machines.Session.CatMachine.HostLink() == MCHostLink::Up);
    }

    {
        const MCTest::Scope left("Bob leaves, and Ann has the game at once");
        const MCTest::LogLines log;
        ClockedMachines machines(28504);
        machines.OnInternet();
        machines.HostIsHeard();
        machines.CutAnnsLink();
        machines.CutCatsLink();
        REQUIRE(machines.AnnTakesOver());
        CHECK(machines.Session.AnnMachine.HostLink() == MCHostLink::Up);
        CHECK(!Drain(machines.Session.CatMachine, {machines.Session.AnnMachine}).empty());
        CHECK(machines.Session.CatMachine.HostLink() == MCHostLink::Up);
        CHECK(log.Holding("reconnecting").empty());
    }

    {
        const MCTest::Scope silent("Bob silent, his links up");
        ClockedMachines machines(28504);
        machines.OnInternet();
        machines.HostIsHeard();
        machines.Pass(LongSilence);
        machines.CheckNothingChanged();
        CHECK(machines.Session.AnnMachine.HostLink() == MCHostLink::Up);
        CHECK(machines.Session.CatMachine.HostLink() == MCHostLink::Up);
    }
}

/// <summary>
/// Port-only (Redux HD): Cat, her link to her internet host gone, waits for Ann, the next in line, for as long as Ann can be
/// given the game and no longer: the time it's asked for (30 seconds in a room, 10 in a battle) and the 5 its last answer
/// has. Given it in the last of that, Ann has a rollover's whole wait to be reached, and no more. She goes in her turn, and
/// Cat, next now, asks for as long as anyone. Red before: in a battle Cat waited 30 seconds, 20 of them after Ann had given
/// up.
/// </summary>
TEST_CASE("directplay: a guest waits for the next in line for as long as that one can be given the game")
{
    constexpr auto Just = std::chrono::milliseconds(1);

    enum class Game
    {
        NeverGiven,
        Given,
        GivenAndNeverReached,
    };

    for (const auto askFor : {MCSessionManager::InternetRolloverWait, MCSessionManager::InternetBattleAskFor})
    {
        for (const Game game : {Game::NeverGiven, Game::Given, Game::GivenAndNeverReached})
        {
            const MCTest::Scope scope(std::format("asked for {} ms, way {}", askFor.count(), std::to_underlying(game)));
            ClockedMachines machines(28530);
            machines.OnInternet();
            ThreeMachines& session = machines.Session;
            MCDirectPlay& cat = session.CatMachine;
            machines.ToCat.AskFor = askFor;
            machines.HostIsHeard();
            machines.CutCatsLink();
            machines.CheckAsItWas(cat);
            CHECK(cat.RollingOver());
            machines.Pass(askFor + AnswerTakes);
            machines.CheckAsItWas(cat);
            CHECK(cat.RollingOver());

            if (game != Game::NeverGiven)
            {
                machines.ToCat.Words.Moved++;
                machines.CheckAsItWas(cat);
                machines.Pass(MCSessionManager::InternetRolloverWait);
                machines.CheckAsItWas(cat);
                CHECK(cat.RollingOver());
            }

            if (game != Game::Given)
            {
                machines.Pass(Just);
                CHECK(ClockedMachines::Lost(cat));
                CHECK_EQ(machines.ToCat.Asked, 0);
                continue;
            }

            machines.CutAnnsLink();
            REQUIRE(machines.AnnTakesOver());
            CHECK(HubLeft(Drain(cat, {session.AnnMachine}), session.Bob, session.Team));
            CHECK(cat.IsSessionHostPlayer(session.Ann));

            machines.ToCat.Answer = MCHostAnswer::Refused;
            machines.Net.Close(machines.Net.Accepted().back());
            CHECK(Drain(cat, {}).empty());
            machines.Pass(askFor - Just);
            CHECK(Drain(cat, {}).empty());
            CHECK(cat.RollingOver());
            machines.Pass(Just);
            CHECK(ClockedMachines::Lost(cat));
        }
    }
}

/// <summary>
/// Port-only (Redux HD): Cat's own place in the game is gone from the service for good, while Bob's link goes on. As that
/// ends she could never hear that Ann has the game, so her session is lost at once, and she's told nothing before it; but
/// one that has heard so already goes to Ann. Red before: she waited half a minute for a word that couldn't come.
/// </summary>
TEST_CASE("directplay: a guest with no place in its game on the service doesn't wait to hear of a new host")
{
    for (const bool heard : {false, true})
    {
        const MCTest::Scope scope(heard ? "she has heard that Ann has the game" : "she has heard nothing");
        ClockedMachines machines(28532);
        machines.OnInternet();
        ThreeMachines& session = machines.Session;
        MCDirectPlay& cat = session.CatMachine;
        machines.ToCat.Answer = MCHostAnswer::Never;
        machines.HostIsHeard();
        machines.CheckNothingChanged();
        machines.CutAnnsLink();
        REQUIRE(machines.AnnTakesOver());
        machines.ToCat.Words.Moved += heard ? 1 : 0;
        machines.CutCatsLink();

        if (heard)
        {
            CHECK(HubLeft(Drain(cat, {session.AnnMachine}), session.Bob, session.Team));
            CHECK(cat.IsSessionHostPlayer(session.Ann));
        }
        else
        {
            CHECK(ClockedMachines::Lost(cat));
            CHECK(cat.HostLink() == MCHostLink::Up);
        }

        CHECK_EQ(machines.ToCat.Asked, 0);
    }
}

/// <summary>
/// Port-only (Redux HD): a LAN game's guest, or one of a game of MCO's launcher, never is: no service says who hosts, and
/// the next in line hosts at once; Cat, who waits for her a while, is told nothing of it.
/// </summary>
TEST_CASE("directplay: a LAN guest whose link to its host is gone is never told the game is reconnecting")
{
    ClockedMachines machines(28506);
    machines.HostIsHeard();
    machines.CutCatsLink();
    CHECK(Drain(machines.Session.CatMachine, {}).empty());
    CHECK(machines.Session.CatMachine.RollingOver());
    machines.Pass(2 * MCDirectPlay::ReconnectingAfter);
    CHECK(Drain(machines.Session.CatMachine, {}).empty());
    CHECK(machines.Session.CatMachine.RollingOver());
    CHECK(machines.Session.CatMachine.HostLink() == MCHostLink::Up);
    machines.CutAnnsLink();
    CHECK(machines.AnnTakesOver());
    CHECK(machines.Session.AnnMachine.HostLink() == MCHostLink::Up);
}

/// <summary>
/// Port-only (Redux HD): silence alone never ends the link to a host, however long, nor on a LAN or in a game of MCO's
/// launcher, which have no service to say anything: a host standing still, its game alive, keeps its room.
/// </summary>
TEST_CASE("directplay: a silent host the service says nothing of keeps its session, on the internet and on a LAN")
{
    for (const bool internet : {true, false})
    {
        ClockedMachines machines(internet ? 29724 : 29725);

        if (internet)
        {
            machines.OnInternet();
        }

        machines.HostIsHeard();
        machines.Pass(LongSilence);
        CHECK(!machines.AnnTakesOver());
        CHECK(!machines.CatTakesOver());
        CHECK(!machines.Session.CatMachine.RollingOver());
        machines.HostIsHeard();
    }
}

/// <summary>
/// Port-only (Redux HD): a host heard after the service said it was away (more than a second after, past its last bytes'
/// time on the way) is alive: only its socket to the service had dropped. A later silence is nothing until the service
/// speaks again.
/// </summary>
TEST_CASE(
    "directplay: a host heard after the service said it was away keeps its session, until the service says so again")
{
    constexpr auto PastItsLastBytes = std::chrono::milliseconds(1500);
    ClockedMachines machines(29726);
    machines.OnInternet();
    ThreeMachines& session = machines.Session;
    machines.HostIsHeard();
    machines.ToAnn.Words.Away++;
    machines.ToCat.Words.Away++;
    CHECK(!machines.AnnTakesOver());
    CHECK(!machines.CatTakesOver());
    machines.Pass(PastItsLastBytes);
    machines.HostIsHeard();

    machines.Pass(LongSilence);
    CHECK(!machines.AnnTakesOver());
    CHECK(!machines.CatTakesOver());
    CHECK(!session.CatMachine.RollingOver());

    machines.ToAnn.Words.Away++;
    CHECK(!machines.AnnTakesOver());
    machines.Pass(LongSilence);
    CHECK(machines.AnnTakesOver());
}

/// <summary>
/// Port-only (Redux HD): the same while the battle loads: Bob is heard after the service's word that he was away, and only
/// then goes. The service's no comes before it has heard of that (his socket is still closing), and is no answer yet: Ann
/// asks again as it says he's away. Red before: the word he had outlived made him a host back in, and her session was lost.
/// </summary>
TEST_CASE("directplay: a host heard as the battle loads is not away, and his going then has the service asked till it "
          "knows")
{
    constexpr auto PastItsLastBytes = std::chrono::milliseconds(1500);
    ClockedMachines machines(29781);
    machines.OnInternet();
    machines.ToAnn.Loading = true;
    machines.HostIsHeard();
    machines.ToAnn.Words.Away++;
    machines.CheckNothingChanged();
    machines.Pass(PastItsLastBytes);
    machines.HostIsHeard();

    machines.ToAnn.Answer = MCHostAnswer::Refused;
    machines.CutAnnsLink();
    machines.CheckAsItWas(machines.Session.AnnMachine);
    machines.CheckAsItWas(machines.Session.AnnMachine);
    CHECK_EQ(machines.ToAnn.Asked, 1);
    machines.ToAnn.Answer = MCHostAnswer::Given;
    machines.ToAnn.Words.Away++;
    machines.Pass(AskEvery);
    CHECK(machines.AnnTakesOver());
    CHECK_EQ(machines.ToAnn.Asked, 2);
}

/// <summary>
/// Port-only (Redux HD): Bob is heard after the service's word that he was away, and then he goes, his last packet and the
/// link's end read in one pass of Ann's: the word is spent all the same, before she has asked for his game or with her
/// question out. A no that comes before the service has heard that he went is no answer yet, and she asks again. Red
/// before: the word was spent only with the link up, and only with no question out, so the no made him a host back in, and
/// her session was lost at once.
/// </summary>
TEST_CASE("directplay: a host heard once more as its link ends was not away, and the service is asked till it knows")
{
    constexpr auto PastItsLastBytes = std::chrono::milliseconds(1500);

    for (const bool asked : {false, true})
    {
        ClockedMachines machines(29784);
        machines.OnInternet();
        machines.ToAnn.Answer = asked ? MCHostAnswer::Awaited : MCHostAnswer::Refused;
        machines.HostIsHeard();
        machines.ToAnn.Words.Away++;
        machines.CheckNothingChanged();
        machines.Pass(asked ? Silent : PastItsLastBytes);

        if (asked)
        {
            machines.CheckNothingChanged();
            CHECK_EQ(machines.ToAnn.Asked, 1);
        }

        machines.HostSends();
        machines.CutAnnsLink();
        CHECK_EQ(Drain(machines.Session.AnnMachine, {}).size(), size_t{1});
        machines.ToAnn.Answer = MCHostAnswer::Refused;
        machines.CheckAsItWas(machines.Session.AnnMachine);
        CHECK_EQ(machines.ToAnn.Asked, 1);
        machines.ToAnn.Answer = MCHostAnswer::Given;
        machines.ToAnn.Words.Away++;
        machines.Pass(AskEvery);
        CHECK(machines.AnnTakesOver());
        CHECK_EQ(machines.ToAnn.Asked, 2);
    }
}

/// <summary>
/// Port-only (Redux HD): the host's own line to the internet dropped for 4 seconds, its game alive all along: nothing
/// came from it, and the service hears its socket close only as the line is back, before the players hear it again: its
/// link sends what was lost again within about as long as the line was down (its tries' gaps double). The silence before
/// the word is no proof with it, as one drop makes both: the 5 seconds begin at the word, and the service isn't asked.
/// </summary>
TEST_CASE("directplay: a host whose line dropped for 4 seconds, its socket to the service with it, keeps its session")
{
    constexpr auto LineDown = std::chrono::seconds(4);
    // The try before the last just missed the line, the first of them 0.25 seconds after what was lost.
    constexpr auto SentAgain = std::chrono::milliseconds(3750);
    ClockedMachines machines(29736);
    machines.OnInternet();
    machines.HostIsHeard();
    machines.Pass(LineDown);
    machines.ToAnn.Words.Away++;
    machines.ToCat.Words.Away++;
    CHECK(!machines.AnnTakesOver());
    CHECK(!machines.CatTakesOver());
    machines.Pass(SentAgain);
    CHECK(!machines.AnnTakesOver());
    machines.HostIsHeard();
    machines.Pass(LongSilence);
    CHECK(!machines.AnnTakesOver());
    CHECK(!machines.CatTakesOver());
    CHECK_EQ(machines.ToAnn.Asked, 0);

    // Gone at last.
    machines.HostIsHeard();
    machines.ToAnn.Words.Away++;
    CHECK(!machines.AnnTakesOver());
    machines.Pass(Silent);
    CHECK(machines.AnnTakesOver());
}

/// <summary>
/// Port-only (Redux HD): Ann's own game stood still for 10 seconds, the host's words and the service's both waiting for
/// it: the host was heard now, not 10 seconds ago, so its silence begins now.
/// </summary>
TEST_CASE("directplay: a machine that stood still itself reads what its host sent before it judges its silence")
{
    constexpr auto StoodStill = std::chrono::seconds(10);
    ClockedMachines machines(29727);
    machines.OnInternet();
    machines.HostIsHeard();
    machines.HostSends();
    machines.ToAnn.Words.Away++;
    machines.Pass(StoodStill);
    CHECK(!machines.AnnTakesOver());
    machines.Pass(NotYetSilent);
    CHECK(!machines.AnnTakesOver());
    machines.Pass(Silent - NotYetSilent);
    CHECK(machines.AnnTakesOver());
}

/// <summary>
/// Port-only (Redux HD): what the service says while the battle loads is taken in then, and only acting on it waits: Cat's
/// link to Bob ends in the load, and he comes to Ann, who has taken the match over. The word that brought him there isn't
/// a new one once his battle has started, though Ann, still loading, says nothing. Red before: it counted against her,
/// and he let go of her.
/// </summary>
TEST_CASE(
    "directplay: what the service said of a host while the battle loaded isn't held against the next one after it")
{
    ClockedMachines machines(29774);
    machines.OnInternet();
    ThreeMachines& session = machines.Session;
    machines.HostIsHeard();
    machines.ToCat.Loading = true;
    machines.ToAnn.Words.Away++;
    machines.ToCat.Words.Away++;
    CHECK(!machines.AnnTakesOver());
    machines.Pass(Silent);
    REQUIRE(machines.AnnTakesOver());
    machines.ToCat.Words.Moved++;
    machines.Pass(LongSilence / 2);
    CHECK(Drain(session.CatMachine, {session.AnnMachine}).empty());
    machines.CutCatsLink();
    CHECK(HubLeft(Drain(session.CatMachine, {session.AnnMachine}), session.Bob, session.Team));
    REQUIRE(session.CatMachine.IsSessionHostPlayer(session.Ann));

    machines.ToCat.Loading = false;
    machines.Pass(LongSilence);
    CHECK(!machines.CatTakesOver());
    CHECK_EQ(machines.ToCat.Asked, 0);
    CHECK(session.CatMachine.IsSessionHostPlayer(session.Ann));
}

/// <summary>
/// Port-only (Redux HD): a guest of 0.9.4 or before acts on no word of the service's: it finds the old host gone at its
/// link's own end, up to 31 seconds after the new host, a build that does, took over. Its slot is still there then. Red
/// before: 30 seconds, and it lost the session.
/// </summary>
TEST_CASE(
    "directplay: a new host an internet game's service made early still has the place of a guest who finds out late")
{
    constexpr auto LinksEnd = std::chrono::seconds(31);
    ClockedMachines machines(29728);
    machines.OnInternet();
    ThreeMachines& session = machines.Session;
    machines.HostIsHeard();
    machines.ToAnn.Words.Away++;
    CHECK(!machines.AnnTakesOver());
    machines.Pass(Silent);
    REQUIRE(machines.AnnTakesOver());

    machines.Pass(LinksEnd);
    CHECK(Drain(session.AnnMachine, {}).empty());
    machines.CutCatsLink();
    CHECK(HubLeft(Drain(session.CatMachine, {session.AnnMachine}), session.Bob, session.Team));
    CHECK(Listed(session.AnnMachine, false) ==
          (std::map<uint32_t, std::string>{{session.Ann, "Ann"}, {session.Cat, "Cat"}}));
}

/// <summary>
/// Port-only (Redux HD): a host that ended the session (its CANCEL) is away from the service too, and silent: no one
/// takes over what it ended, whatever the service says as each game reads that it has.
/// </summary>
TEST_CASE("directplay: a session its host ended isn't taken over on the service's word")
{
    ClockedMachines machines(29729);
    machines.OnInternet();
    ThreeMachines& session = machines.Session;
    machines.HostIsHeard();
    REQUIRE_EQ(session.Host->Close(), DP_OK);
    machines.ToAnn.Words.Away++;
    machines.ToCat.Words.Away++;
    machines.Pass(LongSilence);
    CHECK(ClockedMachines::Lost(session.AnnMachine));
    CHECK(ClockedMachines::Lost(session.CatMachine));
    CHECK_EQ(machines.ToAnn.Asked, 0);
}

/// <summary>
/// F048: a guest whose link to the host ended well before the next in line's connects to that machine and is held until
/// it takes the session over: the 10 seconds a connection has to say what it wants begin at the takeover. Red before:
/// they ran while it was held, so the new host dropped it unread as it took over, and it lost the session.
/// </summary>
TEST_CASE("directplay: a machine that found its host gone long before the next in line did comes back to it")
{
    // Past the time a connection has to ask to join (JoinTimeoutMs), within the time it's held (RolloverWaitMs).
    constexpr auto Between = std::chrono::seconds(12);
    ClockedMachines machines(29722);
    ThreeMachines& session = machines.Session;
    machines.CutCatsLink();
    CHECK(Drain(session.CatMachine, {session.AnnMachine}).empty());
    REQUIRE(session.CatMachine.RollingOver());

    machines.Pass(Between);
    session.Host.reset();
    CHECK(std::ranges::contains(SystemTypes(Drain(session.AnnMachine, {})), uint32_t{DPSYS_HOST}));
    CHECK(HubLeft(Drain(session.CatMachine, {session.AnnMachine}), session.Bob, session.Team));
    CHECK(!session.CatMachine.RollingOver());
    CHECK(Listed(session.AnnMachine, false) ==
          (std::map<uint32_t, std::string>{{session.Ann, "Ann"}, {session.Cat, "Cat"}}));
}

/// <summary>
/// An older build's joiner (its join says nothing of the rollover) never takes the session over: its players go with
/// the host's, on the new hub and the machine coming back to it, and its link ends with the host's machine.
/// </summary>
TEST_CASE("directplay: an older build's joiner loses the session as its host goes, its players let go")
{
    constexpr uint16_t port = 28965;
    ThreeMachines session(port);
    const std::vector<DPSESSIONDESC2> sessions = Enumerate(session.CatMachine, *session.Host, 0);
    REQUIRE_EQ(sessions.size(), size_t{1});

    // The older build joins as release 1's did: its join's words end with the password; then its player.
    const MCSocket::Handle older = MCSocket::ConnectTcp({MCSocket::LoopbackIp, port}, 1000);
    REQUIRE(older != MCSocket::InvalidHandle);
    std::vector<uint8_t> join;
    PutU32(join, RawMagic);
    PutGuid(join, TestApplication);
    PutGuid(join, sessions[0].guidInstance);
    PutBlob(join, {});
    MCSocket::Send(older, RawFrame(JoinRequestFrame, join));
    const auto joined = RawRead(older, {*session.Host});
    REQUIRE(joined.has_value());
    CHECK_EQ(int{joined->first}, int{JoinReplyFrame});
    CHECK_EQ(ReplyResult(joined->second), uint32_t{DP_OK});
    std::vector<uint8_t> create;
    PutU32(create, 1);
    PutU32(create, 0);
    PutU32(create, DPPLAYERTYPE_PLAYER);
    PutU32(create, 0);
    PutU32(create, 0);
    const std::string_view name = "Old";
    PutBlob(create, Bytes(name));
    PutBlob(create, {});
    PutBlob(create, {});
    PutU32(create, 0);
    MCSocket::Send(older, RawFrame(CreatePlayerFrame, create));
    const auto created = RawRead(older, {*session.Host});
    REQUIRE(created.has_value());
    CHECK_EQ(int{created->first}, int{CreateReplyFrame});
    REQUIRE_EQ(ReplyResult(created->second, 4), uint32_t{DP_OK});
    const uint32_t old = ReplyResult(created->second, 8);
    Drain(session.AnnMachine, {*session.Host, session.CatMachine});
    Drain(session.CatMachine, {*session.Host, session.AnnMachine});
    REQUIRE(Listed(session.CatMachine, false).contains(old));

    session.Host.reset();
    const auto leftOf = [](const std::vector<Received>& messages, uint32_t id)
    {
        return std::ranges::any_of(messages,
                                   [&](const Received& message)
                                   {
                                       return message.From == DPID_SYSMSG &&
                                              message.SystemType() == DPSYS_DESTROYPLAYERORGROUP &&
                                              message.As<DPMSG_DESTROYPLAYERORGROUP>().dpId == id;
                                   });
    };

    const std::vector<Received> ann = Drain(session.AnnMachine, {session.CatMachine});
    const std::vector<Received> cat = Drain(session.CatMachine, {session.AnnMachine});
    CHECK(leftOf(ann, old));
    CHECK(leftOf(cat, old));
    CHECK(HubLeft(cat, session.Bob, session.Team));
    const std::map<uint32_t, std::string> players{{session.Ann, "Ann"}, {session.Cat, "Cat"}};
    CHECK(Listed(session.AnnMachine, false) == players);
    CHECK(Listed(session.CatMachine, false) == players);
    CHECK(RawClosed(older, {}));
    MCSocket::Close(older);
}

/// <summary>
/// Where a joiner reaches the machine taking over: where its hub saw that machine, but where the hub was for one the
/// hub saw over an internet game's link, or on its own loopback (a second copy of the game on the hub's computer) when
/// the joiner reached the hub from another computer. A LAN search finds a host on the same computer at 127.0.0.1 too,
/// so such a copy joins over the loopback, and its hub shares it as 127.0.0.1: a third computer reaching for it there
/// reached for itself (8 Nov's playtest: the laptop's game lost the session).
/// </summary>
TEST_CASE("directplay: a joiner the host names the session for is told it under that name, as MCO's relay helper "
          "reads a stock game's join, and the session keeps its own")
{
    constexpr uint16_t port = 28986;
    const std::string address = std::format("127.0.0.1:{}", port);
    MCDirectPlay host;
    MCDirectPlay finder;
    REQUIRE_EQ(Connect(host, address), DP_OK);
    REQUIRE_EQ(Host(host, "Falcon's game", 6), DP_OK);
    uint32_t hostPlayer = 0;
    REQUIRE_EQ(NewPlayer(host, "Falcon", hostPlayer), DP_OK);
    constexpr std::string_view matchName = "MCO 0123456789ab";
    std::vector<uint32_t> asked;
    host.SetJoinName(
        [&asked, matchName](uint32_t ip) -> std::optional<std::string>
        {
            asked.push_back(ip);
            return std::string(matchName);
        });
    REQUIRE_EQ(Connect(finder, address), DP_OK);
    const std::vector<DPSESSIONDESC2> sessions = Enumerate(finder, host, 0);
    REQUIRE_EQ(sessions.size(), size_t{1});

    // A stock game's join, as upstream's 0.2.1.61 sends it.
    const MCSocket::Handle stock = MCSocket::ConnectTcp({MCSocket::LoopbackIp, port}, 1000);
    REQUIRE(stock != MCSocket::InvalidHandle);
    std::vector<uint8_t> join;
    PutU32(join, RawMagic);
    PutGuid(join, TestApplication);
    PutGuid(join, sessions[0].guidInstance);
    PutBlob(join, {});
    MCSocket::Send(stock, RawFrame(JoinRequestFrame, join));
    const auto joined = RawRead(stock, {host});
    REQUIRE(joined.has_value());
    CHECK(asked == std::vector<uint32_t>{MCSocket::LoopbackIp});

    // The helper's check of the join reply: the result, the session's and the application's GUIDs, and the name's
    // length and bytes where it reads them.
    constexpr size_t instanceAt = 0x8;
    constexpr size_t applicationAt = 0x18;
    constexpr size_t nameSizeAt = 0x48;
    constexpr size_t nameAt = 0x4c;
    const std::vector<uint8_t>& reply = joined->second;
    CHECK_EQ(int{joined->first}, int{JoinReplyFrame});
    REQUIRE(reply.size() >= nameAt + matchName.size());
    CHECK_EQ(ReplyResult(reply), uint32_t{DP_OK});
    CHECK_EQ(std::memcmp(reply.data() + instanceAt, join.data() + sizeof(uint32_t) + sizeof(_GUID), sizeof(_GUID)), 0);
    CHECK_EQ(std::memcmp(reply.data() + applicationAt, join.data() + sizeof(uint32_t), sizeof(_GUID)), 0);
    CHECK_EQ(ReplyResult(reply, nameSizeAt), uint32_t(matchName.size()));
    CHECK_EQ(std::string_view(reinterpret_cast<const char*>(reply.data() + nameAt), matchName.size()), matchName);

    // Its player: the reply the helper waits on, its token back, no error, an id.
    constexpr uint32_t token = 7;
    std::vector<uint8_t> create;
    PutU32(create, token);
    PutU32(create, 0);
    PutU32(create, DPPLAYERTYPE_PLAYER);
    PutU32(create, 0);
    PutU32(create, 0);
    PutBlob(create, Bytes("Hitman"));
    PutBlob(create, {});
    PutBlob(create, {});
    PutU32(create, 0);
    MCSocket::Send(stock, RawFrame(CreatePlayerFrame, create));
    const auto created = RawRead(stock, {host});
    REQUIRE(created.has_value());
    CHECK_EQ(int{created->first}, int{CreateReplyFrame});
    CHECK_EQ(ReplyResult(created->second), token);
    CHECK_EQ(ReplyResult(created->second, 4), uint32_t{DP_OK});
    CHECK(ReplyResult(created->second, 8) != 0);

    // The session is found under its own name still.
    const std::vector<DPSESSIONDESC2> again = Enumerate(finder, host, 0);
    REQUIRE_EQ(again.size(), size_t{1});
    CHECK(again[0].SessionName == std::optional<std::string>("Falcon's game"));
    MCSocket::Close(stock);
}

namespace
{
    /// <summary>
    /// Moves <paramref name="signIn"/> along, its host pumped meanwhile, until it's in or has failed (or a while has
    /// passed): how far it got.
    /// </summary>
    MCLauncherSignIn::Stage SignedIn(MCLauncherSignIn& signIn, MCDirectPlay& host)
    {
        constexpr uint64_t WaitMs = 3000;
        const uint64_t until = SDL_GetTicks() + WaitMs;
        MCLauncherSignIn::Stage stage = signIn.Update();

        while (stage != MCLauncherSignIn::Stage::In && stage != MCLauncherSignIn::Stage::Failed &&
               SDL_GetTicks() < until)
        {
            host.Pump();
            SDL_Delay(1);
            stage = signIn.Update();
        }

        return stage;
    }
}

/// <summary>
/// The workspace's SPEC-launcher-route.md: a launcher's guest's game that plays over our links signs in to its match over
/// MCO's relay: MCO's helper reads it as the join it waits for, while the session gets no player, machine or taken place
/// of it, and says nothing to it after; its host's answers to searches say that it takes them.
/// </summary>
TEST_CASE(
    "directplay: a launcher's guest signs in to a session that takes it, a join to MCO's helper and nobody to the "
    "session")
{
    constexpr uint16_t port = 28990;
    constexpr uint16_t helperPort = 28991;
    constexpr std::string_view matchName = "MCO 0123456789ab";
    constexpr uint32_t places = 2;
    const std::string address = std::format("127.0.0.1:{}", port);
    MCDirectPlay host;
    MCDirectPlay ann;
    REQUIRE_EQ(Connect(host, address), DP_OK);
    REQUIRE_EQ(Host(host, "Falcon's game", places), DP_OK);
    uint32_t hostPlayer = 0;
    REQUIRE_EQ(NewPlayer(host, "Falcon", hostPlayer), DP_OK);
    host.SetJoinName([matchName](uint32_t) { return std::optional<std::string>(matchName); });
    REQUIRE_EQ(Connect(ann, address), DP_OK);
    std::vector<DPSESSIONDESC2> sessions = Enumerate(ann, host, 0);
    REQUIRE_EQ(sessions.size(), size_t{1});
    CHECK(!ann.TakesSignIns(sessions[0].guidInstance));
    host.SetSignIns([](uint32_t ip) { return ip == MCSocket::LoopbackIp; });
    REQUIRE(WithHostRunning(host,
                            [&]
                            {
                                const uint64_t until = SDL_GetTicks() + 2000;

                                while (!ann.TakesSignIns(sessions[0].guidInstance) && SDL_GetTicks() < until)
                                {
                                    static_cast<void>(Enumerate(ann, ann, 0, 1));
                                    SDL_Delay(5);
                                }

                                return ann.TakesSignIns(sessions[0].guidInstance) ? 1u : 0u;
                            }) == 1u);

    MCFakeMcoHelper::MCHelper helper(helperPort, port, matchName);
    REQUIRE(helper.Listening());
    std::optional<MCLauncherSignIn> signIn(std::in_place, helperPort, sessions[0]);
    CHECK(SignedIn(*signIn, host) == MCLauncherSignIn::Stage::In);
    CHECK(helper.Joined());
    CHECK_EQ(helper.Connections(), size_t{1});
    CHECK_EQ(Listed(host, false).size(), size_t{1});

    // The session's other place is there for its player, who joins over another way.
    REQUIRE_EQ(WithHostRunning(host, [&] { return ann.Open(sessions[0], DPOPEN_JOIN | DPOPEN_RETURNSTATUS); }), DP_OK);
    uint32_t annPlayer = 0;
    REQUIRE_EQ(WithHostRunning(host, [&] { return NewPlayer(ann, "Ann", annPlayer); }), DP_OK);
    CHECK_EQ(Listed(host, false).size(), size_t{2});

    // What the session says goes to its players alone.
    static_cast<void>(Drain(ann, {host}));
    static_cast<void>(Drain(host, {ann}));
    REQUIRE_EQ(host.Send(hostPlayer, DPID_ALLPLAYERS, 0, Bytes("all")), DP_OK);
    const std::optional<Received> heard = Next(ann, host);
    REQUIRE(heard.has_value());
    CHECK_EQ(heard->Text(), "all");
    CHECK(Quiet(host, ann));
    CHECK_EQ(helper.FramesSinceJoined(), size_t{0});
    CHECK(signIn->Update() == MCLauncherSignIn::Stage::In);

    // Its game gone, MCO's launcher sees it, and the session keeps its players.
    signIn.reset();
    CHECK(Quiet(host, ann));
    CHECK(helper.Ended());
    CHECK_EQ(Listed(host, false).size(), size_t{2});
}

TEST_CASE("directplay: a host's game timed by its answers to searches, by the way they come")
{
    constexpr uint16_t port = 28616;
    constexpr uint16_t helperPort = 28994;
    constexpr uint16_t nobodysPort = 28995;
    constexpr uint16_t lossyPort = 28996;
    constexpr auto trip = std::chrono::milliseconds(60);
    // How long an answer is waited for before it's asked for again.
    constexpr auto askedAgain = std::chrono::milliseconds(1000);
    constexpr size_t timedAnswers = 3;
    constexpr uint64_t waitMs = 5000;
    MCDirectPlay host;
    REQUIRE_EQ(Connect(host, std::format("127.0.0.1:{}", port)), DP_OK);
    REQUIRE_EQ(Host(host, "MCO 0123456789ab", 6), DP_OK);
    MCFakeMcoHelper::MCHelper helper(helperPort, port, "MCO 0123456789ab", trip);
    REQUIRE(helper.Listening());
    // As far, its first answer lost on the way.
    MCFakeMcoHelper::MCHelper lossy(lossyPort, port, "MCO 0123456789ab", trip,
                                    [first = true]() mutable { return std::exchange(first, false); });
    REQUIRE(lossy.Listening());
    MCSocketTransport sockets;
    MCSearchTimer straight(sockets, {MCSocket::LoopbackIp, port}, TestApplication);
    MCSearchTimer patient(sockets, {MCSocket::LoopbackIp, lossyPort}, TestApplication);
    MCSearchTimer relayed(sockets, {MCSocket::LoopbackIp, helperPort}, TestApplication);
    MCSearchTimer nobody(sockets, {MCSocket::LoopbackIp, nobodysPort}, TestApplication);
    CHECK(!straight.Middle().has_value());
    const uint64_t until = SDL_GetTicks() + waitMs;
    bool done = false;

    while (!done && SDL_GetTicks() < until)
    {
        const bool straightDone = straight.Update();
        const bool relayedDone = relayed.Update();
        const bool patientDone = patient.Update();
        done = straightDone && relayedDone && patientDone;
        // One of three still awaited: no time to go by yet.
        CHECK_EQ(patient.Middle().has_value(), patientDone);
        CHECK(!nobody.Update());
        host.Pump();
        SDL_Delay(1);
    }

    REQUIRE(done);
    REQUIRE(straight.Middle().has_value());
    REQUIRE(relayed.Middle().has_value());
    CHECK(!nobody.Middle().has_value());
    CHECK(*relayed.Middle() >= static_cast<double>(trip.count()));
    CHECK(*straight.Middle() < *relayed.Middle());
    // The answer lost was asked for once more, and its wait is no part of the time.
    REQUIRE(patient.Middle().has_value());
    CHECK_EQ(lossy.Questions(), timedAnswers + 1);
    CHECK_EQ(lossy.Answers(), timedAnswers);
    CHECK(*patient.Middle() >= static_cast<double>(trip.count()));
    CHECK(*patient.Middle() < static_cast<double>(askedAgain.count()));
    // Asking joins nothing: the helper's one connection is there still.
    CHECK_EQ(helper.Connections(), size_t{0});
}

TEST_CASE("directplay: a sign-in is refused by a host that takes none, for another's session, and past the session's "
          "places")
{
    constexpr uint16_t port = 28992;
    constexpr uint32_t places = 2;
    const std::string address = std::format("127.0.0.1:{}", port);
    MCDirectPlay host;
    MCDirectPlay finder;
    REQUIRE_EQ(Connect(host, address), DP_OK);
    REQUIRE_EQ(Host(host, "MCO 0123456789ab", places), DP_OK);
    uint32_t hostPlayer = 0;
    REQUIRE_EQ(NewPlayer(host, "Falcon", hostPlayer), DP_OK);
    REQUIRE_EQ(Connect(finder, address), DP_OK);
    const std::vector<DPSESSIONDESC2> sessions = Enumerate(finder, host, 0);
    REQUIRE_EQ(sessions.size(), size_t{1});
    const auto refused = [&](const DPSESSIONDESC2& session)
    {
        MCLauncherSignIn signIn(port, session);
        return SignedIn(signIn, host) == MCLauncherSignIn::Stage::Failed && !signIn.Why().empty();
    };

    CHECK(refused(sessions[0]));
    host.SetSignIns([](uint32_t) { return false; });
    CHECK(refused(sessions[0]));
    host.SetSignIns([](uint32_t) { return true; });
    DPSESSIONDESC2 other = sessions[0];
    other.guidInstance.Data1 ^= 1;
    CHECK(refused(other));

    // One for each of its places; another once one has gone.
    MCLauncherSignIn first(port, sessions[0]);
    CHECK(SignedIn(first, host) == MCLauncherSignIn::Stage::In);
    {
        MCLauncherSignIn second(port, sessions[0]);
        CHECK(SignedIn(second, host) == MCLauncherSignIn::Stage::In);
        CHECK(refused(sessions[0]));
    }

    CHECK(Quiet(host));
    MCLauncherSignIn third(port, sessions[0]);
    CHECK(SignedIn(third, host) == MCLauncherSignIn::Stage::In);
    CHECK_EQ(Listed(host, false).size(), size_t{1});
}

TEST_CASE("directplay: a rollover reaches the machine taking over where its host was, for one the host saw on its own "
          "computer or over an internet link")
{
    constexpr uint32_t hub = 0xc0a8320au;       // 192.168.50.10
    constexpr uint32_t other = 0xc0a83214u;     // 192.168.50.20
    constexpr uint32_t hubLink = 0x00000005u;   // an internet game's link, 0.0.0.5
    constexpr uint32_t otherLink = 0x00000007u; // 0.0.0.7
    constexpr uint32_t loopbackOther = 0x7f000002u;

    CHECK(MCDirectPlay::RolloverIp(other, hub) == other);
    CHECK(MCDirectPlay::RolloverIp(MCSocket::LoopbackIp, hub) == hub);
    CHECK(MCDirectPlay::RolloverIp(loopbackOther, hub) == hub);
    CHECK(MCDirectPlay::RolloverIp(MCSocket::LoopbackIp, MCSocket::LoopbackIp) == MCSocket::LoopbackIp);
    CHECK(MCDirectPlay::RolloverIp(other, MCSocket::LoopbackIp) == other);
    CHECK(MCDirectPlay::RolloverIp(otherLink, hubLink) == hubLink);
    CHECK(MCDirectPlay::RolloverIp(otherLink, hub) == hub);
}

/// <summary>
/// A launcher's game reaching its host through the launcher's relay on its own computer (MechCommander Online's: a join
/// at 127.0.0.1) never takes the session over: a host whose every guest joined so has no successor (its leave ends the
/// session, as before the rollover), and its guests lose the session as it goes, without waiting for a machine to take
/// it over.
/// </summary>
TEST_CASE("directplay: guests that never take over leave their host no successor, and lose the session as it goes")
{
    constexpr uint16_t port = 28976;
    const std::string address = std::format("127.0.0.1:{}", port);
    std::optional<MCDirectPlay> host{std::in_place};
    REQUIRE_EQ(Connect(*host, address), DP_OK);
    REQUIRE_EQ(Host(*host, "Relayed", 6), DP_OK);
    uint32_t bob = 0;
    REQUIRE_EQ(NewPlayer(*host, "Bob", bob), DP_OK);
    MCDirectPlay ann;
    MCDirectPlay cat;
    ann.NeverTakeOver();
    cat.NeverTakeOver();
    JoinAs(ann, *host, address, "Ann");
    JoinAs(cat, *host, address, "Cat");
    Drain(*host, {ann, cat});
    Drain(ann, {*host, cat});
    Drain(cat, {*host, ann});
    CHECK(!host->HasSuccessor());
    CHECK(!host->SuccessorPlayer().has_value());

    host.reset();
    const std::vector<uint32_t> annHeard = SystemTypes(Drain(ann, {cat}));
    REQUIRE(!annHeard.empty());
    CHECK_EQ(annHeard.back(), uint32_t{DPSYS_SESSIONLOST});
    CHECK(!ann.RollingOver());
}

/// <summary>
/// Whether a launcher's join goes through this computer's own loopback (where MechCommander Online's relay is), so the
/// game never takes the session over.
/// </summary>
TEST_CASE("directplay: a launcher's join at this computer's own address goes through it")
{
    REQUIRE(MCSocket::Startup());
    CHECK(MCSessionManager::JoinsThroughThisComputer("127.0.0.1"));
    CHECK(MCSessionManager::JoinsThroughThisComputer("127.0.0.1:28800"));
    CHECK(MCSessionManager::JoinsThroughThisComputer("127.0.0.2:28800"));
    CHECK(MCSessionManager::JoinsThroughThisComputer(""));
    CHECK(!MCSessionManager::JoinsThroughThisComputer("192.168.50.10"));
    CHECK(!MCSessionManager::JoinsThroughThisComputer("192.168.50.10:28800"));
}

/// <summary>
/// A rollover whose new hub can't be connected to yet (SetRolloverReach: an internet game's link to the game's new host
/// not yet open) waits for it, within its wait: Cat's machine comes back only once it can, and its game hears nothing
/// meanwhile; one that can't within the wait loses the session.
/// </summary>
TEST_CASE("directplay: a rollover waits until the machine taking over can be reached, within its wait")
{
    constexpr auto shortWait = std::chrono::milliseconds(400);
    ThreeMachines session(28969);
    std::atomic<bool> reachable = false;
    session.CatMachine.SetRolloverReach([&] { return reachable.load(); }, RolloverTestWait, RolloverTestWait);
    session.Host.reset();
    CHECK(SystemTypes(Drain(session.AnnMachine, {})) ==
          (std::vector<uint32_t>{uint32_t{DPSYS_DELETEPLAYERFROMGROUP}, uint32_t{DPSYS_DESTROYPLAYERORGROUP},
                                 uint32_t{DPSYS_HOST}}));
    CHECK(Drain(session.CatMachine, {session.AnnMachine}).empty());
    CHECK(session.CatMachine.RollingOver());
    reachable = true;
    CHECK(HubLeft(Drain(session.CatMachine, {session.AnnMachine}), session.Bob, session.Team));
    CHECK(!session.CatMachine.RollingOver());

    ThreeMachines unreached(28970);
    unreached.CatMachine.SetRolloverReach([] { return false; }, shortWait, shortWait);
    unreached.Host.reset();
    Drain(unreached.AnnMachine, {});
    CHECK(Drain(unreached.CatMachine, {unreached.AnnMachine}).empty());
    CHECK(unreached.CatMachine.RollingOver());
    SDL_Delay(static_cast<uint32_t>(shortWait.count()));
    CHECK(SystemTypes(Drain(unreached.CatMachine, {unreached.AnnMachine})) ==
          std::vector<uint32_t>{uint32_t{DPSYS_SESSIONLOST}});
}

/// <summary>
/// Port-only (Redux HD): a rollover's connection to the machine taking over is begun and looked at over the pumps, never
/// waited for, so a battle's frames go on (an internet game's try waited up to 1 s, a LAN game's 200 ms): one that's
/// never answered holds no pump, and the session is lost after the rollover's wait, its connection closed with it.
/// </summary>
TEST_CASE("directplay: a rollover's connection to a machine taking over that never answers holds no pump")
{
    // Well under a try's connection time (the internet game's, RolloverConnectMs), which a pump waited out.
    constexpr uint64_t LongestPumpMs = 250;
    constexpr auto Wait = std::chrono::milliseconds(2500);
    constexpr uint64_t LostWithinMs = 2000;
    MCNetTransport& system = MCGameContext::Current().Net();
    MCTestContextScope scope;
    MCUnansweredNet& net = scope.Context().SetNet(std::make_unique<MCUnansweredNet>(system));
    ThreeMachines session(29237);
    // An internet game's rollover: the machine taking over reachable at once, by what the service says.
    session.CatMachine.SetRolloverReach([] { return true; }, Wait, Wait);
    net.UnanswerAll();
    session.Host.reset();

    uint64_t longest = 0;
    bool lost = false;
    const uint64_t until = SDL_GetTicks() + static_cast<uint64_t>(Wait.count()) + LostWithinMs;

    while (!lost && SDL_GetTicks() < until)
    {
        session.AnnMachine.Pump();
        std::array<uint8_t, 512> buffer{};
        uint32_t size = 0;
        Received received;
        const uint64_t start = SDL_GetTicks();
        const uint32_t result = session.CatMachine.Receive(received.From, received.To, DPRECEIVE_ALL, buffer, size);
        longest = std::max(longest, SDL_GetTicks() - start);

        if (result == DP_OK)
        {
            received.Bytes.assign(buffer.begin(), buffer.begin() + size);
            lost = received.From == DPID_SYSMSG && received.SystemType() == DPSYS_SESSIONLOST;
        }

        SDL_Delay(1);
    }

    CHECK(longest < LongestPumpMs);
    CHECK(lost);
    CHECK(!session.CatMachine.RollingOver());
    CHECK_EQ(net.Waiting(), size_t{0});
}

/// <summary>
/// Port-only: the connection screens' poll searches every 2 s without waiting for answers (MCENUMSESSIONS_NOWAIT; it
/// waited 60 ms, the screen held each time): the search comes back at once, and the host's answer is listed by the next.
/// The fastest of a few searches is timed, so one held by a busy machine doesn't fail the test.
/// </summary>
TEST_CASE("directplay: a search that doesn't wait comes back at once, the host's session listed by a later one")
{
    constexpr int timedSearches = 5;
    MCDirectPlay host;
    MCDirectPlay joiner;
    REQUIRE_EQ(Connect(host, "127.0.0.1:28876"), DP_OK);
    REQUIRE_EQ(Host(host, "Solaris VII", 6), DP_OK);
    REQUIRE_EQ(Connect(joiner, "127.0.0.1:28876"), DP_OK);
    DPSESSIONDESC2 desc{};
    desc.dwSize = sizeof(desc);
    desc.guidApplication = TestApplication;

    uint64_t fastest = UINT64_MAX;

    for (int search = 0; search < timedSearches; search++)
    {
        const uint64_t start = SDL_GetTicks();
        joiner.EnumSessions(
            desc, 0, [](const DPSESSIONDESC2&, uint32_t flags) { return (flags & DPESC_TIMEDOUT) == 0; },
            DPENUMSESSIONS_AVAILABLE | MCENUMSESSIONS_NOWAIT);
        fastest = std::min(fastest, SDL_GetTicks() - start);
    }

    CHECK(fastest < MCDirectPlay::EnumListenMs);

    const std::vector<DPSESSIONDESC2> sessions =
        Enumerate(joiner, host, DPENUMSESSIONS_AVAILABLE | MCENUMSESSIONS_NOWAIT);
    REQUIRE_EQ(sessions.size(), size_t{1});
    CHECK(sessions[0].SessionName == std::optional<std::string>("Solaris VII"));
}

/// <summary>
/// Port-only (Redux HD): a session through MechCommander Online's match relay, carried by the bridges as MCO's helper
/// carries it (network/MCMcoBridge.h; tests/fakes/MCFakeMcoRelay.h the relay): the host's game on its port, found by
/// MechCommander's own session query as MCO's launcher waits for it; the joiner's game typing the guest bridge's address
/// on this computer (`-join 127.0.0.1:port`), its search, join and play passing through both bridges.
/// </summary>
TEST_CASE(
    "directplay: a session through MechCommander Online's relay, carried by the bridges, is found, joined and played")
{
    constexpr uint16_t port = 28991;
    // Each search's answer crosses both bridges and the relay after the host's next pump.
    constexpr int relaySearchAttempts = 60;
    constexpr int hostGameWaitMs = 5000;
    MCFakeMcoRelay::MCRelay relay;
    MCDirectPlay host;
    REQUIRE_EQ(Connect(host, std::format("127.0.0.1:{}", port)), DP_OK);
    REQUIRE_EQ(Host(host, "Through the relay", 6, GameSessionFlags, MultiPlayerAppGuid), DP_OK);
    uint32_t hostPlayer = 0;
    REQUIRE_EQ(NewPlayer(host, "Commander", hostPlayer), DP_OK);
    const std::atomic<bool> going = false;
    CHECK_EQ(WithHostRunning(host, [&] { return uint32_t{MCMcoBridge::WaitForHostGame(port, hostGameWaitMs, going)}; }),
             1u);

    auto hostBridge = MCMcoBridge::MCHost::Start(relay.Dial(), "host-ticket", port, {});
    REQUIRE(hostBridge.has_value());
    auto guestBridge = MCMcoBridge::MCGuest::Start(relay.Dial(), "join-ticket", {});
    REQUIRE(guestBridge.has_value());

    MCDirectPlay joiner;
    REQUIRE_EQ(Connect(joiner, std::format("127.0.0.1:{}", (*guestBridge)->Port())), DP_OK);
    const std::vector<DPSESSIONDESC2> sessions =
        Enumerate(joiner, host, DPENUMSESSIONS_AVAILABLE, relaySearchAttempts, MultiPlayerAppGuid);
    REQUIRE_EQ(sessions.size(), size_t{1});
    CHECK(sessions[0].SessionName == std::optional<std::string>("Through the relay"));
    CHECK_EQ(sessions[0].dwCurrentPlayers, 1u);

    DPSESSIONDESC2 join = sessions[0];
    REQUIRE_EQ(WithHostRunning(host, [&] { return joiner.Open(join, DPOPEN_JOIN | DPOPEN_RETURNSTATUS); }), DP_OK);
    CHECK((*guestBridge)->Connected());
    uint32_t guestPlayer = 0;
    REQUIRE_EQ(WithHostRunning(host, [&] { return NewPlayer(joiner, "Guest", guestPlayer); }), DP_OK);
    std::optional<Received> created = Next(host);
    REQUIRE(created.has_value());
    CHECK_EQ(created->SystemType(), uint32_t{DPSYS_CREATEPLAYERORGROUP});
    CHECK_EQ(created->As<DPMSG_CREATEPLAYERORGROUP>().dpId, guestPlayer);
    CHECK(Listed(joiner, false) ==
          (std::map<uint32_t, std::string>{{hostPlayer, "Commander"}, {guestPlayer, "Guest"}}));

    REQUIRE_EQ(joiner.Send(guestPlayer, hostPlayer, 0, Bytes("hello")), DP_OK);
    std::optional<Received> hello = Next(host);
    REQUIRE(hello.has_value());
    CHECK_EQ(hello->Text(), std::string("hello"));
    REQUIRE_EQ(host.Send(hostPlayer, DPID_ALLPLAYERS, 0, Bytes("all")), DP_OK);
    std::optional<Received> all = Next(joiner, host);
    REQUIRE(all.has_value());
    CHECK_EQ(all->Text(), std::string("all"));
    CHECK_EQ(relay.Pairs(), size_t{1});
    CHECK((*hostBridge)->Carried().BytesIn > 0);
    CHECK((*guestBridge)->Carried().BytesIn > 0);

    // The joiner leaving reaches the host through the relay: its player is destroyed there.
    joiner.Close();
    std::optional<Received> destroyed = Next(host);
    REQUIRE(destroyed.has_value());
    CHECK_EQ(destroyed->SystemType(), uint32_t{DPSYS_DESTROYPLAYERORGROUP});
    CHECK_EQ(destroyed->As<DPMSG_DESTROYPLAYERORGROUP>().dpId, guestPlayer);
}

/// <summary>
/// Port-only (Redux HD): an internet game hosted on both (SPEC-mco-hosting.md): one guest over the game's own links,
/// another from MechCommander Online through its relay, the host's bridge carrying it into the game's network as a link
/// of its own (MCCarriedLink). The MCO guest's game plays on this computer's sockets, as upstream's does; the two guests
/// meet in one session through its host.
/// </summary>
TEST_CASE("directplay: an internet game takes one guest over its links and one through MCO's relay, carried into its "
          "network, in one session")
{
    constexpr uint16_t gamePort = 28881;
    constexpr int linkSearchAttempts = 250;
    constexpr int relaySearchAttempts = 60;
    MCTestContextScope scope;
    MCFakeSignalBoard board;
    board.Host("K7QF", "this game");
    const auto ice = std::make_shared<MCIceTransport>(board.Endpoint("this game"));
    auto split = std::make_unique<MCFakeSplitNet>(std::make_unique<MCSocketTransport>(), ice);
    MCFakeSplitNet& net = *split;
    scope.Context().SetNet(std::move(split));

    net.OpenOnInternet(true);
    MCDirectPlay host;
    REQUIRE_EQ(Connect(host, std::format("K7QF:{}", gamePort)), DP_OK);
    REQUIRE_EQ(Host(host, "On both", 6, GameSessionFlags, MultiPlayerAppGuid), DP_OK);
    uint32_t hostPlayer = 0;
    REQUIRE_EQ(NewPlayer(host, "Commander", hostPlayer), DP_OK);

    MCFakeMcoRelay::MCRelay relay;
    auto hostBridge =
        MCMcoBridge::MCHost::Start(relay.Dial(), "host-ticket", gamePort, [ice] { return ice->Carry(); }, {});
    REQUIRE(hostBridge.has_value());
    auto guestBridge = MCMcoBridge::MCGuest::Start(relay.Dial(), "join-ticket", {});
    REQUIRE(guestBridge.has_value());

    // MCO's guest: its game on this computer's sockets, joining the guest bridge's address.
    net.OpenOnInternet(false);
    MCDirectPlay mcoGuest;
    REQUIRE_EQ(Connect(mcoGuest, std::format("127.0.0.1:{}", (*guestBridge)->Port())), DP_OK);
    const std::vector<DPSESSIONDESC2> found =
        Enumerate(mcoGuest, host, DPENUMSESSIONS_AVAILABLE, relaySearchAttempts, MultiPlayerAppGuid);
    REQUIRE_EQ(found.size(), size_t{1});
    CHECK(found[0].SessionName == std::optional<std::string>("On both"));
    DPSESSIONDESC2 join = found[0];
    REQUIRE_EQ(WithHostRunning(host, [&] { return mcoGuest.Open(join, DPOPEN_JOIN | DPOPEN_RETURNSTATUS); }), DP_OK);
    CHECK((*guestBridge)->Connected());
    CHECK((*hostBridge)->Carried().Through);
    uint32_t mcoPlayer = 0;
    REQUIRE_EQ(WithHostRunning(host, [&] { return NewPlayer(mcoGuest, "Clanner", mcoPlayer); }), DP_OK);
    std::optional<Received> mcoCreated = Next(host);
    REQUIRE(mcoCreated.has_value());
    CHECK_EQ(mcoCreated->SystemType(), uint32_t{DPSYS_CREATEPLAYERORGROUP});
    CHECK_EQ(mcoCreated->As<DPMSG_CREATEPLAYERORGROUP>().dpId, mcoPlayer);

    // The guest over the game's own links.
    net.OpenOnInternet(true);
    MCDirectPlay linkGuest;
    REQUIRE_EQ(Connect(linkGuest, std::format("K7QF:{}", gamePort)), DP_OK);
    const std::vector<DPSESSIONDESC2> sessions =
        Enumerate(linkGuest, host, DPENUMSESSIONS_AVAILABLE, linkSearchAttempts, MultiPlayerAppGuid);
    REQUIRE_EQ(sessions.size(), size_t{1});
    CHECK_EQ(sessions[0].dwCurrentPlayers, 2u);
    REQUIRE_EQ(WithHostRunning(host, [&] { return linkGuest.Open(sessions[0], DPOPEN_JOIN | DPOPEN_RETURNSTATUS); }),
               DP_OK);
    uint32_t linkPlayer = 0;
    REQUIRE_EQ(WithHostRunning(host, [&] { return NewPlayer(linkGuest, "Bob", linkPlayer); }), DP_OK);
    std::optional<Received> linkCreated = Next(host);
    REQUIRE(linkCreated.has_value());
    CHECK_EQ(linkCreated->As<DPMSG_CREATEPLAYERORGROUP>().dpId, linkPlayer);
    std::optional<Received> seenByMco = Next(mcoGuest, host);
    REQUIRE(seenByMco.has_value());
    CHECK_EQ(seenByMco->SystemType(), uint32_t{DPSYS_CREATEPLAYERORGROUP});
    CHECK_EQ(seenByMco->As<DPMSG_CREATEPLAYERORGROUP>().dpId, linkPlayer);
    const std::map<uint32_t, std::string> everyone{
        {hostPlayer, "Commander"}, {mcoPlayer, "Clanner"}, {linkPlayer, "Bob"}};
    CHECK(Listed(host, false) == everyone);
    CHECK(Listed(linkGuest, false) == everyone);

    // Each guest's messages reach the other through the host.
    REQUIRE_EQ(mcoGuest.Send(mcoPlayer, linkPlayer, 0, Bytes("from mco")), DP_OK);
    std::optional<Received> fromMco = Next(linkGuest, host);
    REQUIRE(fromMco.has_value());
    CHECK_EQ(fromMco->From, mcoPlayer);
    CHECK_EQ(fromMco->Text(), std::string("from mco"));
    REQUIRE_EQ(linkGuest.Send(linkPlayer, DPID_ALLPLAYERS, 0, Bytes("from the link")), DP_OK);
    std::optional<Received> fromLink = Next(mcoGuest, host);
    REQUIRE(fromLink.has_value());
    CHECK_EQ(fromLink->From, linkPlayer);
    CHECK_EQ(fromLink->Text(), std::string("from the link"));
    std::optional<Received> hostsCopy = Next(host);
    REQUIRE(hostsCopy.has_value());
    CHECK_EQ(hostsCopy->Text(), std::string("from the link"));
    CHECK_EQ(relay.Pairs(), size_t{1});

    // The MCO guest leaving reaches the host through the relay and the carried link: its player is destroyed there.
    mcoGuest.Close();
    std::optional<Received> destroyed = Next(host);
    REQUIRE(destroyed.has_value());
    CHECK_EQ(destroyed->SystemType(), uint32_t{DPSYS_DESTROYPLAYERORGROUP});
    CHECK_EQ(destroyed->As<DPMSG_DESTROYPLAYERORGROUP>().dpId, mcoPlayer);
}

/// <summary>
/// Port-only (Redux HD; SPEC-mco-hosting.md's "Our network in an MCO host's battles"): MCO's launcher's game hosting
/// its battle on the game's own links keeps the launcher's port on this computer (MCMcoBridge::MCLoopback), carried
/// into its network: MCO's helper finds the game there, and a game on this computer (the helper's bridge, standing for
/// MCO's players) joins it there, in one session with a guest over the links. The port's one link carries every MCO
/// player's connections, more than a guest link's few.
/// </summary>
TEST_CASE("directplay: an internet game keeps MCO's launcher's port on this computer, carried into its network, in "
          "one session with a guest over its links")
{
    constexpr int linkSearchAttempts = 250;
    constexpr int loopbackSearchAttempts = 60;
    constexpr int hostFoundMs = 5000;
    const uint16_t gamePort = MCMcoBridge::FreeGamePort();
    REQUIRE(gamePort != 0);
    MCTestContextScope scope;
    MCFakeSignalBoard board;
    board.Host("K7QH", "this game");
    const auto ice = std::make_shared<MCIceTransport>(board.Endpoint("this game"));
    auto split = std::make_unique<MCFakeSplitNet>(std::make_unique<MCSocketTransport>(), ice);
    MCFakeSplitNet& net = *split;
    scope.Context().SetNet(std::move(split));

    net.OpenOnInternet(true);
    MCDirectPlay host;
    REQUIRE_EQ(Connect(host, std::format("K7QH:{}", gamePort)), DP_OK);
    REQUIRE_EQ(Host(host, "MCO 0123456789ab", 6, GameSessionFlags, MultiPlayerAppGuid), DP_OK);
    uint32_t hostPlayer = 0;
    REQUIRE_EQ(NewPlayer(host, "Commander", hostPlayer), DP_OK);
    std::vector<std::string> notes;
    auto loopback = MCMcoBridge::MCLoopback::Start(
        gamePort, [ice] { return ice->Carry(MCMcoBridge::MCLoopback::StreamsMost); },
        [&notes](std::string_view note) { notes.emplace_back(note); });
    REQUIRE(loopback.has_value());

    // MCO's helper's check: the launcher's port answers the game's search on this computer.
    const std::atomic<bool> going = false;
    CHECK_EQ(
        WithHostRunning(host, [&] { return MCMcoBridge::WaitForHostGame(gamePort, hostFoundMs, going) ? 1u : 0u; }),
        1u);

    // MCO's players' game on this computer's sockets, joining the launcher's port.
    net.OpenOnInternet(false);
    MCDirectPlay mcoGuest;
    REQUIRE_EQ(Connect(mcoGuest, std::format("127.0.0.1:{}", gamePort)), DP_OK);
    const std::vector<DPSESSIONDESC2> found =
        Enumerate(mcoGuest, host, DPENUMSESSIONS_AVAILABLE, loopbackSearchAttempts, MultiPlayerAppGuid);
    REQUIRE_EQ(found.size(), size_t{1});
    CHECK(found[0].SessionName == std::optional<std::string>("MCO 0123456789ab"));
    DPSESSIONDESC2 join = found[0];
    REQUIRE_EQ(WithHostRunning(host, [&] { return mcoGuest.Open(join, DPOPEN_JOIN | DPOPEN_RETURNSTATUS); }), DP_OK);
    CHECK_EQ((*loopback)->Connections(), size_t{1});
    uint32_t mcoPlayer = 0;
    REQUIRE_EQ(WithHostRunning(host, [&] { return NewPlayer(mcoGuest, "Clanner", mcoPlayer); }), DP_OK);
    std::optional<Received> mcoCreated = Next(host);
    REQUIRE(mcoCreated.has_value());
    CHECK_EQ(mcoCreated->As<DPMSG_CREATEPLAYERORGROUP>().dpId, mcoPlayer);

    // A Redux HD player over the game's own links.
    net.OpenOnInternet(true);
    MCDirectPlay linkGuest;
    REQUIRE_EQ(Connect(linkGuest, std::format("K7QH:{}", gamePort)), DP_OK);
    const std::vector<DPSESSIONDESC2> sessions =
        Enumerate(linkGuest, host, DPENUMSESSIONS_AVAILABLE, linkSearchAttempts, MultiPlayerAppGuid);
    REQUIRE_EQ(sessions.size(), size_t{1});
    REQUIRE_EQ(WithHostRunning(host, [&] { return linkGuest.Open(sessions[0], DPOPEN_JOIN | DPOPEN_RETURNSTATUS); }),
               DP_OK);
    uint32_t linkPlayer = 0;
    REQUIRE_EQ(WithHostRunning(host, [&] { return NewPlayer(linkGuest, "Bob", linkPlayer); }), DP_OK);
    std::optional<Received> linkCreated = Next(host);
    REQUIRE(linkCreated.has_value());
    std::optional<Received> seenByMco = Next(mcoGuest, host);
    REQUIRE(seenByMco.has_value());
    CHECK_EQ(seenByMco->As<DPMSG_CREATEPLAYERORGROUP>().dpId, linkPlayer);

    // Each guest's messages reach the other through the host.
    REQUIRE_EQ(mcoGuest.Send(mcoPlayer, linkPlayer, 0, Bytes("from mco")), DP_OK);
    std::optional<Received> fromMco = Next(linkGuest, host);
    REQUIRE(fromMco.has_value());
    CHECK_EQ(fromMco->Text(), std::string("from mco"));
    REQUIRE_EQ(linkGuest.Send(linkPlayer, mcoPlayer, 0, Bytes("from the link")), DP_OK);
    std::optional<Received> fromLink = Next(mcoGuest, host);
    REQUIRE(fromLink.has_value());
    CHECK_EQ(fromLink->Text(), std::string("from the link"));

    // More connections at once than a guest link takes (MCO's helper's for a full room): all carried, none refused (a
    // refused one is closed at once, out of the count).
    constexpr size_t extraConnections = 6;
    constexpr int connectMs = 1000;
    constexpr int carriedMs = 3000;
    constexpr int refusalMs = 300;
    // On this computer's own sockets, as MCO's helper's (the game's switch has the internet open now).
    MCSocketTransport sockets;
    std::vector<MCSocket::Handle> extra;
    const auto allCarried = [&]
    {
        for (size_t i = 0; i < extraConnections; i++)
        {
            extra.push_back(sockets.ConnectTcp({MCSocket::LoopbackIp, gamePort}, connectMs));
        }

        const uint64_t until = SDL_GetTicks() + carriedMs;

        while ((*loopback)->Connections() != 1 + extraConnections && SDL_GetTicks() < until)
        {
            SDL_Delay(1);
        }

        SDL_Delay(refusalMs);
        return (*loopback)->Connections() == 1 + extraConnections ? 1u : 0u;
    };

    CHECK_EQ(WithHostRunning(host, allCarried), 1u);
    CHECK(std::ranges::none_of(extra, [](MCSocket::Handle socket) { return socket == MCSocket::InvalidHandle; }));

    for (const MCSocket::Handle socket : extra)
    {
        sockets.Close(socket);
    }

    // MCO's guest leaving reaches the host through the port: its player is destroyed there.
    mcoGuest.Close();
    std::optional<Received> destroyed = Next(host);
    REQUIRE(destroyed.has_value());
    CHECK_EQ(destroyed->SystemType(), uint32_t{DPSYS_DESTROYPLAYERORGROUP});
    CHECK_EQ(destroyed->As<DPMSG_DESTROYPLAYERORGROUP>().dpId, mcoPlayer);
    (*loopback)->Stop();
    CHECK_EQ((*loopback)->Connections(), size_t{0});
}

/// <summary>
/// Port-only (hotfix 0.8.1; MCO's launcher can start Redux HD): a Redux HD game come through MechCommander Online's
/// relay, carried into an internet game's network, brings its join card to the host's door as it would over the game's
/// own links: its rules, the data's hash among them, so the host checks its game data (MCMultiPlayer::LearnRules keys
/// a player's rules by its id, whatever way it came; CheckFileReport then hears its hash).
/// </summary>
TEST_CASE("directplay: a Redux HD game come through MCO's relay brings its join card to the host's door")
{
    constexpr uint16_t gamePort = 28882;
    constexpr int relaySearchAttempts = 60;
    MCTestContextScope scope;
    MCFakeSignalBoard board;
    board.Host("K7QG", "this game");
    const auto ice = std::make_shared<MCIceTransport>(board.Endpoint("this game"));
    auto split = std::make_unique<MCFakeSplitNet>(std::make_unique<MCSocketTransport>(), ice);
    MCFakeSplitNet& net = *split;
    scope.Context().SetNet(std::move(split));

    net.OpenOnInternet(true);
    MCDirectPlay host;
    REQUIRE_EQ(Connect(host, std::format("K7QG:{}", gamePort)), DP_OK);
    REQUIRE_EQ(Host(host, "On both", 6, GameSessionFlags, MultiPlayerAppGuid), DP_OK);
    std::vector<std::pair<std::string, std::vector<uint8_t>>> asked;
    host.SetAdmission(
        [&asked](std::string_view name, std::span<const uint8_t> data, uint32_t) -> std::optional<std::string>
        {
            asked.emplace_back(std::string(name), std::vector<uint8_t>(data.begin(), data.end()));
            return std::nullopt;
        });
    uint32_t hostPlayer = 0;
    REQUIRE_EQ(NewPlayer(host, "Commander", hostPlayer), DP_OK);

    MCFakeMcoRelay::MCRelay relay;
    auto hostBridge =
        MCMcoBridge::MCHost::Start(relay.Dial(), "host-ticket", gamePort, [ice] { return ice->Carry(); }, {});
    REQUIRE(hostBridge.has_value());
    auto guestBridge = MCMcoBridge::MCGuest::Start(relay.Dial(), "join-ticket", {});
    REQUIRE(guestBridge.has_value());

    // The Redux HD game MCO's launcher started: on this computer's sockets, joining the guest bridge's address, its
    // player with this build's join card.
    net.OpenOnInternet(false);
    MCDirectPlay mcoGuest;
    REQUIRE_EQ(Connect(mcoGuest, std::format("127.0.0.1:{}", (*guestBridge)->Port())), DP_OK);
    const std::vector<DPSESSIONDESC2> found =
        Enumerate(mcoGuest, host, DPENUMSESSIONS_AVAILABLE, relaySearchAttempts, MultiPlayerAppGuid);
    REQUIRE_EQ(found.size(), size_t{1});
    DPSESSIONDESC2 join = found[0];
    REQUIRE_EQ(WithHostRunning(host, [&] { return mcoGuest.Open(join, DPOPEN_JOIN | DPOPEN_RETURNSTATUS); }), DP_OK);
    CHECK((*hostBridge)->Carried().Through);
    const std::vector<uint8_t> card = MCJoinCard(MCMatchRule::Supported);
    uint32_t mcoPlayer = 0;
    REQUIRE_EQ(
        WithHostRunning(
            host,
            [&] { return mcoGuest.CreatePlayer(mcoPlayer, DPNAME{std::string("Prashant"), std::nullopt}, card, 0); }),
        DP_OK);

    const auto prashant =
        std::ranges::find(asked, std::string("Prashant"), &std::pair<std::string, std::vector<uint8_t>>::first);
    REQUIRE(prashant != asked.end());
    CHECK(prashant->second == card);
    CHECK(MCJoinCardRules(prashant->second) == std::optional(MCMatchRule::Supported));
    CHECK((MCMatchRule::Supported & MCMatchRule::DataHashV2) != 0);
}
