#pragma once

#include "MCTest.h"
#include "fakes/MCFakeGamesService.h"
#include "fakes/MCLoopbackTransport.h"
#include "fakes/MCServiceScript.h"
#include "network/MCInternetGame.h"
#include "platform/MCNetSwitch.h"

#include <nlohmann/json.hpp>

#include <array>
#include <chrono>
#include <cstdint>
#include <format>
#include <memory>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

// Where the tests click on INTERNET CONNECTION (the middles of its controls, in the screen's 640x480), its elements (the
// LAN screen's), the games a scripted list (fakes/MCServiceScript.h) shows, and an internet game hosted on the stand-in
// service (Bob's): the internet screens' tests, the REMATCH tests and the HD menus tour share them. MULTIPLAYER (remade, stage 7) is pressed by its elements (MCTestGuest::PressInternet).
namespace MCInternetSpots
{
    /// <summary>
    /// INTERNET CONNECTION's HOST GAME, CANCEL, the host block's PRIVATE (the word, and its check box), and the CODE box.
    /// </summary>
    constexpr int32_t HostX = 558;
    constexpr int32_t HostY = 325;
    constexpr int32_t CancelX = 580;
    constexpr int32_t CancelY = 116;
    constexpr int32_t PrivacyX = 390;
    constexpr int32_t PrivacyY = 335;
    constexpr int32_t PrivacyBoxX = 363;
    constexpr int32_t PrivacyBoxY = 334;
    constexpr int32_t CodeX = 494;
    constexpr int32_t CodeY = 315;

    /// <summary>INTERNET CONNECTION's elements (the LAN screen's).</summary>
    constexpr int32_t GameList = 2;
    constexpr int32_t PlayerList = 3;
    constexpr int32_t PlayerNameEntry = 4;
    constexpr int32_t JoinButton = 6;
    constexpr int32_t CreateButton = 9;
    constexpr int32_t GameNameEntry = 10;
    constexpr int32_t PlayersEntry = 11;

    /// <summary>The version the scripted games' game says it is, and a newer one.</summary>
    constexpr std::string_view Version = "0.6.0 (812)";
    constexpr std::string_view NewerVersion = "0.7.0 (900)";

    /// <summary>The service's path its list is read from.</summary>
    constexpr std::string_view ListPath = "/list";

    /// <summary>
    /// The list's socket scripted (<paramref name="list"/>) and the games' sockets to a stand-in service
    /// (<paramref name="service"/>), for the scope's time: the internet tests' and the recorder's games.
    /// </summary>
    class MCServicesScope
    {
    public:
        MCServicesScope(MCServiceScript::ListScript& list, MCFakeGames::MCFakeGamesService& service)
            : _Scope([toList = MCServiceScript::ListOpener(list), toGames = service.Opener(),
                      listUrl = std::format("{}{}", MCFakeGames::ServiceUrl, ListPath)](const std::string& url)
                     { return url.starts_with(listUrl) ? toList(url) : toGames(url); },
                     MCServiceScript::Answering(R"({"online":1})", _Asked), MCFakeGames::ServiceUrl, Version)
        {
        }

    private:
        std::string _Asked;
        MCServiceScript::SetupScope _Scope;
    };

    /// <summary>The service's list as it sends it: <paramref name="games"/>, and its counts.</summary>
    inline nlohmann::json Listing(nlohmann::json games, int online, int inGames)
    {
        return nlohmann::json{{"t", "list"}, {"online", online}, {"inGames", inGames}, {"games", std::move(games)}};
    }

    /// <summary>
    /// A list of every kind of game, open ones first: one with room (K7QF), a full one (PXYL); then one in battle
    /// (Q4RT); and one on a newer version (W8ZE).
    /// </summary>
    inline nlohmann::json EveryKindOfGame(int online, int inGames)
    {
        return Listing(
            {MCServiceScript::ListedGame("K7QF", "Bob's game", {"Bob", "Ann"}, 6, nullptr, Version),
             MCServiceScript::ListedGame("PXYL", "Full house", {"A", "B", "C", "D"}, 4, nullptr, Version, "NA"),
             MCServiceScript::ListedGame("Q4RT", "Night raid", {"Cat", "Dan"}, 4, 720, Version, "AS", "Lost Outpost"),
             MCServiceScript::ListedGame("W8ZE", "Next version", {"Eve"}, 6, nullptr, NewerVersion, "OC")},
            online, inGames);
    }

    /// <summary>How long a link on the loopback gets to open: one that can't (relays only, and none) fails soon.</summary>
    constexpr auto LoopbackOpen = std::chrono::milliseconds(1500);
    /// <summary>How long Bob's game rests between its steps as it hosts.</summary>
    constexpr auto HostStep = std::chrono::milliseconds(5);
    /// <summary>How long Bob's game gets to be hosted on the stand-in service.</summary>
    constexpr auto HostReady = std::chrono::seconds(10);

    /// <summary>
    /// The internet games' links on the loopback, the service never carrying one (the stand-in has no relays); one that
    /// can't open fails after <paramref name="open"/>.
    /// </summary>
    inline void LinksOnLoopback(std::chrono::milliseconds open = LoopbackOpen)
    {
        MCInternetSetup setup = MCInternetGame::SetupNow();
        setup.BindAddress = "127.0.0.1";
        setup.Deadlines = {.Open = open, .Service = std::nullopt};
        MCInternetGame::Setup(std::move(setup));
    }

    /// <summary>The game's port on its host (MCDirectPlay's), where a host's game listens.</summary>
    constexpr uint16_t GamePort = 28800;

    /// <summary>
    /// Bob's game, on another machine (its own network, here in the process), hosted on the stand-in service, private:
    /// none of its links relayed. It listens on the game's port, as its DirectPlay does (a host answers links then), for
    /// connections and for searches' datagrams, answering none.
    /// </summary>
    struct MCBobsGame
    {
        MCNetSwitch Net{std::make_unique<MCLoopbackTransport>()};
        std::unique_ptr<MCInternetGame> Game;
        /// <summary>Its port's listener and its datagrams' socket, on its internet game's links.</summary>
        MCSocket::Handle Listener = MCSocket::InvalidHandle;
        MCSocket::Handle Datagrams = MCSocket::InvalidHandle;
        /// <summary>The connections its port has taken in (<see cref="Reached"/>), kept open.</summary>
        std::vector<MCSocket::Handle> Taken;
        /// <summary>How many datagrams have reached its port (<see cref="Reached"/>): a search for its session each.</summary>
        int32_t Searches = 0;

        MCBobsGame() : MCBobsGame(std::string_view{}) {}

        /// <summary>
        /// Port-only (Redux HD; SPEC-mco-hosting.md's "Our network in an MCO host's battles"): Bob's game hosting MCO
        /// session <paramref name="mcoSession"/>'s battle, as MCO's launcher's game does: listed nowhere, its links
        /// relayed unless <paramref name="relayed"/> is false (the stand-in has no relays: a test whose link opens), at
        /// <paramref name="port"/> (the launcher's, which the service passes on).
        /// </summary>
        explicit MCBobsGame(std::string_view mcoSession, uint16_t port = GamePort, bool relayed = true)
            : Game(MCInternetGame::Host(Net, !mcoSession.empty() && relayed, mcoSession,
                                        mcoSession.empty() ? uint16_t{0} : port))
        {
            REQUIRE(Game != nullptr);
            Listener = Net.ListenTcp(port);
            REQUIRE(Listener != MCSocket::InvalidHandle);
            Datagrams = Net.OpenUdp(port);
            REQUIRE(Datagrams != MCSocket::InvalidHandle);
            const auto deadline = std::chrono::steady_clock::now() + HostReady;

            while (Game->Update() != MCInternetGame::Stage::Ready && std::chrono::steady_clock::now() < deadline)
            {
                std::this_thread::sleep_for(HostStep);
            }

            REQUIRE(Game->Update() == MCInternetGame::Stage::Ready);
        }

        /// <summary>
        /// A step of its game; whether a game has reached its port over a link: a search for its session (a datagram) or
        /// a connection (taken in).
        /// </summary>
        bool Reached()
        {
            static_cast<void>(Game->Update());
            MCSocket::Address from{};

            if (const MCSocket::Handle stream = Net.AcceptTcp(Listener, from); stream != MCSocket::InvalidHandle)
            {
                Taken.push_back(stream);
            }

            constexpr size_t LargestDatagram = 2048;
            std::array<uint8_t, LargestDatagram> datagram{};

            while (Net.ReceiveFrom(Datagrams, datagram, from) > 0)
            {
                Searches++;
            }

            return !Taken.empty() || Searches > 0;
        }
    };
}
