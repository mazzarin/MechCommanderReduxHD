#include "stdafx.h"
#include "MCRefusedNames.h"
#include "MCTest.h"
#include "MCInternetSpots.h"
#include "MCMenusPictures.h"
#include "MCTestGuest.h"
#include "RemadeScreens.h"
#include "ScreenInput.h"
#include "TestGame.h"
#include "fakes/MCFakeMcoRelay.h"
#include "fakes/MCFakeMcoService.h"
#include "fakes/MCFakeSplitNet.h"
#include "fakes/MCServiceScript.h"
#include "linkup/MCFidpSession.h"
#include "linkup/MCSessionManager.h"
#include "logistics/MCChatView.h"
#include "logistics/MCLogChat.h"
#include "logistics/MCGamesScreen.h"
#include "logistics/MCMenuScreens.h"
#include "logistics/MCQuestionWindow.h"
#include "logistics/MCRegistrySettings.h"
#include "logistics/MCRoomScreen.h"
#include "main/MCGameContext.h"
#include "main/MCGameSession.h"
#include "main/MCLogistics.h"
#include "mission/MCMission.h"
#include "mission/MCResultsMenu.h"
#include "network/MCMcoBridge.h"
#include "network/MCMcoKeys.h"
#include "network/MCMcoRooms.h"
#include "network/MCMcoSeats.h"
#include "network/MCMcoSwitch.h"
#include "network/MCMultiPlayer.h"
#include "network/MCRemove.h"
#include "network/MCRoomEnd.h"
#include "platform/MCFileSystem.h"
#include "platform/MCServiceSignaling.h"
#include "platform/MCSocket.h"
#include "sprite/MCSceneLights.h"
#include "sprite/MCWeather.h"
#include "ui/MCRmlDialog.h"

#include <atomic>
#include <filesystem>
#include <format>
#include <functional>
#include <span>
#include <thread>
#include <vector>

// Port-only (Redux HD; SPEC-mco-rooms.md): MechCommander Online's rooms in INTERNET's list like any other game, its
// player a guest under INTERNET's name with no sign-in: the rooms beside the service's games, JOIN GAME on an open room
// and a locked one (its password's window), the room's players and whom it waits for, its chat, LEAVE, the room closing
// under the player or its host removing them, and a match joined through the stand-in relay (tests/fakes/MCFakeMcoRelay.h) into the session screen and
// back to the room. Against a stand-in MCO (tests/fakes/MCFakeMcoService.h). --shots saves each step's screen.

using MCTestGuest::DialogText;
using MCTestGuest::HostFrom;
using MCTestGuest::InRoom;
using MCTestGuest::OnInternet;
using MCTestGuest::PressDialogCancel;
using MCTestGuest::PressDialogOk;
using MCTestGuest::Settle;
using MCTestGuest::SettleUntil;
using Json = nlohmann::json;
using Rows = std::vector<std::string>;

namespace
{
    constexpr std::string_view Service = MCFakeGames::ServiceUrl;
    constexpr auto PollLeast = std::chrono::milliseconds(20);
    constexpr auto PollMost = std::chrono::milliseconds(30);
    /// <summary>Room polls enough to have heard what the room has to say.</summary>
    constexpr int PollsHeld = 10;
    /// <summary>A game's code the list pairs with an MCO room before its host changes.</summary>
    constexpr std::string_view EarlyCode = "QQ2Q";
    /// <summary>Past MCGamesList::McoListWait by this, the wait is surely over.</summary>
    constexpr auto PastWait = MCGamesList::McoListWait + std::chrono::milliseconds(500);

    const std::string SolarisId(MCMcoApi::ClientIdDigits, '1');
    const std::string BunkerId(MCMcoApi::ClientIdDigits, '2');
    const std::string RaidId(MCMcoApi::ClientIdDigits, '3');
    constexpr std::string_view BunkerPassword = "rook";

    /// <summary>The window the shots are drawn at, as a player's 16:9 one.</summary>
    constexpr MCMenusPictures::MCWindowSize ShotWindow{1280, 720};

    /// <summary>What the menus show now, drawn on the software path; --shots saves it as <paramref name="name"/>.</summary>
    void Shot(std::string_view name)
    {
        // The hash isn't checked: these frames are for the eye.
        static_cast<void>(MCMenusPictures::MenusDrawnAt(ShotWindow, name));
    }

    /// <summary>MCO in the test's game for the scope's time (its thread stopped as it ends).</summary>
    struct MCMcoScope
    {
        explicit MCMcoScope(MCMcoSetup setup) { MCMcoRooms::Setup(std::move(setup)); }
        ~MCMcoScope() { MCMcoRooms::Release(); }
        MCMcoScope(const MCMcoScope&) = delete;
        MCMcoScope& operator=(const MCMcoScope&) = delete;
    };

    /// <summary>
    /// MCO's switch as a game that has heard nothing, however the test ends (the user folder is the next test's).
    /// </summary>
    struct MCSwitchRestore
    {
        MCSwitchRestore() = default;
        MCSwitchRestore(const MCSwitchRestore&) = delete;
        MCSwitchRestore& operator=(const MCSwitchRestore&) = delete;
        ~MCSwitchRestore()
        {
            MCMcoSwitch::Heard({.Rooms = true, .Hosts = false});
            // Its write done, so the next test's folder has it.
            MCMcoSwitch::ReadAgainForTests();
        }
    };

    /// <summary>
    /// MCO's lobby as these tests have it: BOB's Solaris Night (BOB READY, CLANNER not), ANN's Bunker (locked), and
    /// CAT's Night raid, in battle.
    /// </summary>
    void ThreeRooms(MCFakeMcoService::MCService& mco)
    {
        MCFakeMcoService::MCService::MCRoom solaris = MCFakeMcoService::OthersRoom(SolarisId, "Solaris Night");
        solaris.HostRegion = "NA";
        mco.AddRoom(std::move(solaris));
        mco.AddPlayer(SolarisId, "BOB", true, true);
        mco.AddPlayer(SolarisId, "CLANNER", false);
        MCFakeMcoService::MCService::MCRoom bunker = MCFakeMcoService::OthersRoom(BunkerId, "Bunker");
        bunker.MaxPlayers = 4;
        bunker.Password = std::string(BunkerPassword);
        mco.AddRoom(std::move(bunker));
        mco.AddPlayer(BunkerId, "ANN", true, true);
        mco.AddRoom(MCFakeMcoService::OthersRoom(RaidId, "Night raid"));
        mco.AddPlayer(RaidId, "CAT", true, true);
        mco.AddPlayer(RaidId, "DAN", true);
        mco.AddPlayer(RaidId, "EVE", true);
        mco.StartMatch(RaidId);
    }

    /// <summary>Whether <see cref="MCStandIns"/> have MCO's relay, for the matches a host's LET IN starts.</summary>
    enum class MCRelayed : uint8_t
    {
        No,
        Yes,
    };

    /// <summary>
    /// INTERNET's stand-ins for the scope's time: the service's scripted list, its games' stand-in (for a game hosted),
    /// and MCO's lobby with <see cref="ThreeRooms"/>, its player MCO's guest; MCO's relay when asked for.
    /// </summary>
    struct MCStandIns
    {
        MCServiceScript::ListScript List;
        MCFakeGames::MCFakeGamesService Games;
        MCInternetSpots::MCServicesScope Scope{List, Games};
        MCFakeMcoService::MCService Mco;
        std::optional<MCFakeMcoRelay::MCRelay> Relay;
        std::optional<MCMcoScope> McoScope;

        explicit MCStandIns(MCRelayed relayed = MCRelayed::No)
        {
            ThreeRooms(Mco);
            std::function<MCMcoBridge::MCDial(const MCMcoApi::MCMatch&)> dial;

            if (relayed == MCRelayed::Yes)
            {
                Relay.emplace();
                REQUIRE(Relay->Port() != 0);
                dial = [this](const MCMcoApi::MCMatch&) { return Relay->Dial(); };
            }

            McoScope.emplace(MCFakeMcoService::Setup(Mco, std::make_shared<MCFakeMcoService::MCMemoryKeys>(),
                                                     std::move(dial), MCFakeMcoService::Content, PollLeast, PollMost));
        }

        MCStandIns(const MCStandIns&) = delete;
        MCStandIns& operator=(const MCStandIns&) = delete;
    };

    /// <summary>What the service says to turn a game away for good, and what INTERNET then reads.</summary>
    struct MCTurnedAway
    {
        std::string_view Said;
        std::string_view Reads;
        /// <summary>Whether the service's games list is held to it too: a blocked copy still gets the list.</summary>
        bool ListHeld;
    };

    constexpr std::array TurnedAway = {MCTurnedAway{"update", "Update to play online.", true},
                                       MCTurnedAway{"banned", "This copy is blocked from online games.", false}};

    /// <summary>INTERNET's screen (made by its first opening).</summary>
    MCGamesScreen& Internet()
    {
        const MCGuiHandle<MCGamesScreen> screen = MCTestGuest::Games(MCGamesWhere::Internet);
        REQUIRE(screen);
        return *screen;
    }

    /// <summary>The service's list with its one game, Bob's.</summary>
    Json BobsListing()
    {
        // An array by name: one JSON value in braces is that value itself to MSVC.
        return MCInternetSpots::Listing(
            Json::array({MCServiceScript::ListedGame("K7QF", "Bob's game", {"Bob", "Ann"}, 6, nullptr,
                                                     MCInternetSpots::Version)}),
            3, 0);
    }

    /// <summary>INTERNET opened from MULTIPLAYER, the service's list not yet come.</summary>
    MCGamesScreen& OpenInternet()
    {
        MCMainMenuScreens::ShowNow(MCMainPanel::Multiplayer);
        Settle();
        MCTestGuest::PressInternet();
        REQUIRE(SettleUntil([] { return OnInternet(); }));
        return Internet();
    }

    /// <summary>INTERNET opened from MULTIPLAYER, the service's one game listed and MCO's three rooms with it.</summary>
    MCGamesScreen& OpenWithRooms(MCServiceScript::ListScript& list, size_t rows)
    {
        MCGamesScreen& screen = OpenInternet();
        list.Send(BobsListing());
        REQUIRE(SettleUntil([&] { return screen.Seen().Rows.size() == rows; }));
        return screen;
    }

    /// <summary>BOB's game, on another computer: it hosts the match's session on its port, its MCO helper's bridge on
    /// the relay, ready for BOB's START.</summary>
    struct MCBobsGame
    {
        MCTestGuest::Host Game;
        std::unique_ptr<MCMcoBridge::MCHost> Bridge;

        explicit MCBobsGame(MCFakeMcoRelay::MCRelay& relay)
        {
            const uint16_t port = MCMcoBridge::FreeGamePort();
            REQUIRE(port != 0);
            Game.MakesGroups();
            REQUIRE(Game.Open(std::to_string(port), "BOB", "MCO 0123456789ab", 0, 3));
            auto bridge = MCMcoBridge::MCHost::Start(relay.Dial(), "host-ticket", port, {});
            REQUIRE(bridge.has_value());
            Bridge = std::move(*bridge);
        }

        ~MCBobsGame() { Bridge->Stop(); }
        MCBobsGame(const MCBobsGame&) = delete;
        MCBobsGame& operator=(const MCBobsGame&) = delete;
    };

    /// <summary>MCO with the relay's dial, in the test's game.</summary>
    MCMcoSetup RelaySetup(MCFakeMcoService::MCService& mco, MCFakeMcoRelay::MCRelay& relay)
    {
        return MCFakeMcoService::Setup(
            mco, std::make_shared<MCFakeMcoService::MCMemoryKeys>(), [&relay](const MCMcoApi::MCMatch&)
            { return relay.Dial(); }, MCFakeMcoService::Content, PollLeast, PollMost);
    }

    /// <summary>
    /// MCO's word on why the player is out of its room (MCMcoSeen::Left) at the moment the match's link to the relay is
    /// let go: what the game finds when it notices the lost link first. Kept from <see cref="Watch"/> on.
    /// </summary>
    class MCWordAtLinksEnd
    {
    public:
        void Watch() { _Watching = true; }

        std::string Heard() const
        {
            const std::scoped_lock lock(_Lock);
            return _Heard;
        }

        void LinkEnds()
        {
            if (_Watching.exchange(false))
            {
                const std::scoped_lock lock(_Lock);
                _Heard = MCMcoRooms::Now().Seen().Left;
            }
        }

    private:
        std::atomic<bool> _Watching = false;
        mutable std::mutex _Lock;
        std::string _Heard;
    };

    /// <summary>A link to the relay (<paramref name="link"/>) that tells <paramref name="word"/> as it's let go.</summary>
    class MCToldStream final : public MCMcoBridge::MCStream
    {
    public:
        MCToldStream(std::unique_ptr<MCMcoBridge::MCStream> link, MCWordAtLinksEnd& word)
            : _Link(std::move(link)), _Word(word)
        {
        }

        ~MCToldStream() override { _Word.LinkEnds(); }
        MCToldStream(const MCToldStream&) = delete;
        MCToldStream& operator=(const MCToldStream&) = delete;

        MCSocket::Handle Socket() const override { return _Link->Socket(); }
        bool Buffered() const override { return _Link->Buffered(); }
        int Read(std::span<uint8_t> data) override { return _Link->Read(data); }

        std::expected<void, std::string> Write(std::span<const uint8_t> data, int timeoutMs) override
        {
            return _Link->Write(data, timeoutMs);
        }

    private:
        std::unique_ptr<MCMcoBridge::MCStream> _Link;
        MCWordAtLinksEnd& _Word;
    };

    bool Has(const Rows& rows, std::string_view row)
    {
        return std::ranges::find(rows, row) != rows.end();
    }

    /// <summary>
    /// The row of the game named <paramref name="name"/>, picked as a player picks it: a click, the focus with the pick
    /// (a window closed over INTERNET gives the focus back to its row, which picks again).
    /// </summary>
    void PickNamed(MCGamesScreen& screen, std::string_view name)
    {
        Settle();
        const std::span<const MCListedGame> games = screen.List().Games();
        const auto found = std::ranges::find(games, name, &MCListedGame::Name);
        REQUIRE(found != games.end());
        const std::vector<Rml::Element*> rows = MCTestGuest::RowsOf(screen);
        const auto row = static_cast<size_t>(found - games.begin());
        REQUIRE(row < rows.size());
        MCTestGuest::RealClickOn(*rows[row]);
        Settle();
        REQUIRE_EQ(screen.Seen().PickName, std::string(name));
    }
}

TEST_CASE_ISOLATED("game: INTERNET lists MechCommander Online's rooms with the service's games, its player a guest "
                   "under INTERNET's name, and joins one: its players and whom it waits for, then LEAVE")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    MCServiceScript::ListScript list;
    std::string asked;
    MCServiceScript::SetupScope scope(MCServiceScript::ListOpener(list),
                                      MCServiceScript::Answering(R"({"online":3})", asked), Service,
                                      MCInternetSpots::Version);
    MCFakeMcoService::MCService mco;
    ThreeRooms(mco);
    const auto keys = std::make_shared<MCFakeMcoService::MCMemoryKeys>();
    const MCMcoScope mcoScope(MCFakeMcoService::Setup(mco, keys, {}, MCFakeMcoService::Content, PollLeast, PollMost));
    REQUIRE(MCTestGame::StartLogistics());
    // A player who entered a name before (the worker's user folder may hold none, or an earlier test's).
    SaveUserName("Commander");

    // One list: the service's game and MCO's rooms, open ones first, a locked one so, the one in battle last. No
    // sign-in: the player is MCO's guest under INTERNET's name, kept for the next start.
    MCGamesScreen& screen = OpenWithRooms(list, 4);
    CHECK((screen.Seen().Rows == Rows{"Bob's game | 2/6 | Europe | Open", "Solaris Night | 2/6 | N. America | Open",
                                      "Bunker | 1/4 |  | Locked", "Night raid | 3/6 |  | In battle"}));
    REQUIRE(keys->Now().has_value());
    CHECK(keys->Now()->AccountToken.empty());
    CHECK_EQ(keys->Now()->Username, screen.PlayerName());
    CHECK_EQ(mco.LastFields("register_peer")["username"], screen.PlayerName());
    CHECK(DialogText().empty());
    Shot("mco internet 1 list");

    // A room picked: its host, and how many play.
    PickNamed(screen, "Solaris Night");
    CHECK_EQ(screen.Seen().PickName, "Solaris Night");
    CHECK((screen.Seen().PickPlayers == Rows{"BOB"}));
    CHECK((screen.Seen().PickLines == Rows{"Public, hosted in N. America"}));
    CHECK(screen.Seen().CanJoin);
    PickNamed(screen, "Bunker");
    CHECK((screen.Seen().PickLines == Rows{"Needs a password"}));
    Shot("mco internet 2 locked picked");
    PickNamed(screen, "Night raid");
    CHECK(!screen.Seen().CanJoin);

    // JOIN GAME on the open room, under the name typed: the list becomes its players, READY or not (the player READY
    // throughout, as MCO's launcher is), the line says whom it waits for, and LEAVE takes the buttons' place.
    screen.SetPlayerName("Hawkeye");
    PickNamed(screen, "Solaris Night");
    screen.PressJoin();
    REQUIRE(SettleUntil([&] { return screen.Seen().InRoom && screen.Seen().RoomPlayers.size() == 3; }));
    CHECK_EQ(screen.Seen().RoomName, "Solaris Night");
    CHECK_EQ(screen.Seen().RoomLine, "Waiting for BOB to start.");
    CHECK((screen.Seen().RoomPlayers == Rows{"BOB | HOST | Ready", "CLANNER | Not ready", "Hawkeye | Ready"}));
    CHECK_EQ(mco.LastFields("register_peer")["username"], "Hawkeye");
    CHECK_EQ(keys->Now()->Username, "Hawkeye");
    CHECK(DialogText().empty());
    CHECK(OnInternet());

    // The room's chat under whom it waits for: MCO's own lines and the players', the keys in its box from the start.
    mco.Say(SolarisId, "BOB", "gl hf");
    REQUIRE(SettleUntil([&] { return Has(screen.Seen().RoomChat, "BOB: gl hf"); }));
    CHECK((screen.Seen().RoomChat == Rows{"Hawkeye joined the room.", "BOB: gl hf"}));
    Rml::Element* say = MCTestGuest::ElementOf(screen, "room-say");
    REQUIRE(say != nullptr);
    REQUIRE(say->GetContext() != nullptr);
    CHECK(say->GetContext()->GetFocusElement() == say);
    Rows hints;

    for (const MCRmlKeyHint& hint : screen.Keys)
    {
        hints.push_back(std::format("{} {}", hint.Key, hint.Does));
    }

    CHECK((hints == Rows{"ENTER Say", "ESC Leave"}));

    // Typed and Enter: said in MCO's room, the box emptied, the keys still in it.
    MCTestGuest::RealClickOn(*say);
    MCTestGuest::RealType("On my way");
    MCScreenInput::RealKey(SDL_SCANCODE_RETURN);
    REQUIRE(SettleUntil([&] { return Has(screen.Seen().RoomChat, "Hawkeye: On my way"); }));
    CHECK(SettleUntil(
        [&]
        {
            const std::vector<Json> lines = mco.MessagesIn(SolarisId);
            return !lines.empty() && lines.back().value("message", std::string()) == "On my way";
        }));
    CHECK_EQ(say->GetAttribute<Rml::String>("value", "unread"), std::string());
    CHECK(say->GetContext()->GetFocusElement() == say);
    Shot("mco internet 3 room");

    // LEAVE: the list again, out of MCO's room. Port-only (the WIP 15 review): a line typed and not sent stays in that
    // room: its box (hidden out of a room) empty for the next.
    MCTestGuest::RealType("Wait for me");
    Settle();
    REQUIRE_EQ(say->GetAttribute<Rml::String>("value", ""), std::string("Wait for me"));
    screen.PressLeave();
    REQUIRE(SettleUntil([&] { return !screen.Seen().InRoom; }));
    CHECK_EQ(say->GetAttribute<Rml::String>("value", "unread"), std::string());
    CHECK(!MCMcoRooms::Now().Seen().Room.has_value());
    CHECK_EQ(screen.Seen().Rows.size(), size_t{4});
    CHECK(OnInternet());
}

/// <summary>
/// Port-only (Redux HD): a player name MCO refuses as another's is said on INTERNET, once, its box typed in again; another
/// typed there, and the box left, lists MCO's rooms with no more asked. Not asked with while it's being typed: MCO keeps
/// each name it's asked with for the player who asked.
/// </summary>
TEST_CASE_ISOLATED("game: INTERNET says a player name taken in MechCommander Online, and lists its rooms under another")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    MCStandIns standIns;
    standIns.Mco.TakeName("FALCON");
    REQUIRE(MCTestGame::StartLogistics());
    SaveUserName("FALCON");
    MCGamesScreen& screen = OpenInternet();
    standIns.List.Send(BobsListing());
    REQUIRE(SettleUntil([] { return !DialogText().empty(); }));
    CHECK_EQ(DialogText(),
             std::string("The name FALCON is taken in MechCommander Online. Type another to see its rooms "
                         "and have yours listed there."));
    CHECK_EQ(screen.Seen().Rows.size(), size_t{1});
    Shot("mco internet name taken");
    MCRmlDialogs::Dialog()->PressMain();
    REQUIRE(SettleUntil([] { return DialogText().empty(); }));

    Rml::Element* name = MCTestGuest::ElementOf(screen, "name");
    REQUIRE(name != nullptr);
    CHECK(name->GetContext()->GetFocusElement() == name);
    MCTestGuest::RealType("47");
    Settle();
    CHECK_EQ(screen.PlayerName(), std::string("FALCON47"));
    CHECK_EQ(standIns.Mco.LastFields("register_peer")["username"], std::string("FALCON"));
    CHECK(DialogText().empty());

    Rml::Element* code = MCTestGuest::ElementOf(screen, "code");
    REQUIRE(code != nullptr);
    MCTestGuest::RealClickOn(*code);
    REQUIRE(SettleUntil([&] { return screen.Seen().Rows.size() == 4; }));
    CHECK_EQ(standIns.Mco.LastFields("register_peer")["username"], std::string("FALCON47"));
    CHECK(DialogText().empty());
}

/// <summary>
/// Port-only (Redux HD): offensive names on INTERNET: MCO's room's, its players' and one in MCO's own sentence, and a game
/// the service listed under one (its words an earlier list's). Each is GAME or PLAYER and its number, on the list, its
/// page, in the room and its chat and as it's left; joining asks MCO for the room under the name MCO has for it, and the
/// service's own game's MCO room, found by its name there, stays hidden.
/// </summary>
TEST_CASE_ISOLATED(
    "game: INTERNET shows offensive room and player names as GAME and PLAYER with their numbers, and joins "
    "MechCommander Online's room under the name it has there")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    const std::vector<std::string> refused = MCRefusedNames::Slurs(3);
    const std::string rawRoom = std::format("{}'s room", refused[0]);
    const std::string rawGame = std::format("{}'s game", refused[1]);
    const std::string roomName = MCNameFilter::GameName(rawRoom);
    const std::string gameName = MCNameFilter::GameName(rawGame);
    const std::string host = MCNameFilter::PlayerName(refused[1]);
    const std::string other = MCNameFilter::PlayerName(refused[2]);
    const std::string theirsId(MCMcoApi::ClientIdDigits, '4');
    const std::string oursId(MCMcoApi::ClientIdDigits, '5');
    MCServiceScript::ListScript list;
    std::string asked;
    MCServiceScript::SetupScope scope(MCServiceScript::ListOpener(list),
                                      MCServiceScript::Answering(R"({"online":3})", asked), Service,
                                      MCInternetSpots::Version);
    MCFakeMcoService::MCService mco;
    mco.AddRoom(MCFakeMcoService::OthersRoom(theirsId, rawRoom));
    mco.AddPlayer(theirsId, refused[1], true, true);
    mco.AddPlayer(theirsId, refused[2], false);
    mco.AddRoom(MCFakeMcoService::OthersRoom(oursId, rawGame));
    mco.AddPlayer(oursId, refused[1], true, true);
    const MCMcoScope mcoScope(MCFakeMcoService::Setup(mco, std::make_shared<MCFakeMcoService::MCMemoryKeys>(), {},
                                                      MCFakeMcoService::Content, PollLeast, PollMost));
    REQUIRE(MCTestGame::StartLogistics());
    SaveUserName("Commander");
    MCGamesScreen& screen = OpenInternet();
    Json listing =
        MCInternetSpots::Listing(Json::array({MCServiceScript::ListedGame("K7QF", rawGame, {refused[1], "Ann"}, 6,
                                                                          nullptr, MCInternetSpots::Version)}),
                                 3, 0);
    listing["mcoRooms"] = Json::array({Json{{"id", oursId}, {"name", rawGame}, {"code", "K7QF"}}});
    list.Send(listing);
    REQUIRE(SettleUntil([&] { return screen.Seen().Rows.size() == 2; }));
    Settle();
    const auto clean = [&]
    {
        REQUIRE(screen.Document().has_value());
        const std::string words = screen.Document()->get().GetInnerRML() + DialogText();
        return std::ranges::none_of(refused,
                                    [&](const std::string& name) { return MCRefusedNames::Holds(words, name); });
    };

    CHECK((screen.Seen().Rows ==
           Rows{std::format("{} | 2/6 | Europe | Open", gameName), std::format("{} | 2/6 |  | Open", roomName)}));
    PickNamed(screen, gameName);
    CHECK((screen.Seen().PickPlayers == Rows{host, "Ann"}));
    CHECK(clean());
    PickNamed(screen, roomName);
    CHECK((screen.Seen().PickPlayers == Rows{host}));
    CHECK(clean());

    // JOIN GAME: MCO's room by its own name.
    screen.PressJoin();
    REQUIRE(SettleUntil([&] { return screen.Seen().InRoom && screen.Seen().RoomPlayers.size() == 3; }));
    CHECK_EQ(mco.LastFields("register_peer")["room"], rawRoom);
    CHECK_EQ(screen.Seen().RoomName, roomName);
    CHECK_EQ(screen.Seen().RoomLine, std::format("Waiting for {} to start.", host));
    CHECK((screen.Seen().RoomPlayers ==
           Rows{std::format("{} | HOST | Ready", host), std::format("{} | Not ready", other), "Commander | Ready"}));

    // Its chat: a player's line, MCO's word of one joining, and a sentence of MCO's own with a name in it.
    mco.Say(theirsId, refused[1], "gl hf");
    mco.AddLine(theirsId, {{"sender_client_id", ""},
                           {"username", "System"},
                           {"message", ""},
                           {"room_event", "joined"},
                           {"event_player", refused[2]}});
    mco.AddLine(theirsId, {{"sender_client_id", ""},
                           {"username", "System"},
                           {"message", std::format("{} changed the map.", refused[2])}});
    const std::string starred = MCNameFilter::Starred(std::format("{} changed the map.", refused[2]));
    REQUIRE(starred.starts_with("***"));
    REQUIRE(SettleUntil([&] { return Has(screen.Seen().RoomChat, starred); }));
    CHECK(Has(screen.Seen().RoomChat, std::format("{}: gl hf", host)));
    CHECK(Has(screen.Seen().RoomChat, std::format("{} joined the room.", other)));
    Settle();
    CHECK(clean());

    // Its host takes the player out.
    mco.Kick(theirsId, "Commander", refused[1]);
    REQUIRE(SettleUntil([] { return !DialogText().empty(); }));
    CHECK_EQ(DialogText(), std::format("{} removed you from the room.", host));
    CHECK(clean());
}

TEST_CASE_ISOLATED("game: a locked MechCommander Online room asks for its password, a wrong one is refused, and the "
                   "room closing under the player says so over the list")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    MCServiceScript::ListScript list;
    std::string asked;
    MCServiceScript::SetupScope scope(MCServiceScript::ListOpener(list),
                                      MCServiceScript::Answering(R"({"online":3})", asked), Service,
                                      MCInternetSpots::Version);
    MCFakeMcoService::MCService mco;
    ThreeRooms(mco);
    const MCMcoScope mcoScope(MCFakeMcoService::Setup(mco, std::make_shared<MCFakeMcoService::MCMemoryKeys>(), {},
                                                      MCFakeMcoService::Content, PollLeast, PollMost));
    REQUIRE(MCTestGame::StartLogistics());
    MCGamesScreen& screen = OpenWithRooms(list, 4);

    // JOIN GAME on the locked room: its window, the room named over PASSWORD.
    PickNamed(screen, "Bunker");
    screen.PressJoin();
    Settle();
    REQUIRE(screen.PasswordWindow());
    CHECK(screen.PasswordWindow()->Document().has_value());
    Shot("mco internet 4 password");

    // A wrong password: MCO's refusal said over the list, the player not in the room.
    screen.PasswordWindow()->SetTyped("knight");
    screen.PasswordWindow()->PressJoin();
    REQUIRE(SettleUntil([] { return DialogText() == "Wrong room password."; }));
    CHECK(!screen.Seen().InRoom);
    Shot("mco internet 5 wrong password");
    PressDialogOk();

    // The right one, typed and Enter (the window's JOIN GAME, as its hint says): in the room.
    screen.PressJoin();
    Settle();
    REQUIRE(screen.PasswordWindow());
    Rml::Element* box = MCTestGuest::ElementOf(*screen.PasswordWindow().Lock(), "password");
    REQUIRE(box != nullptr);
    MCTestGuest::RealClickOn(*box);
    MCTestGuest::RealType(BunkerPassword);
    MCScreenInput::RealKey(SDL_SCANCODE_RETURN);
    REQUIRE(SettleUntil([&] { return screen.Seen().InRoom; }));
    CHECK_EQ(screen.Seen().RoomLine, "Waiting for ANN to start.");

    // Its host leaves: the room closes, said over the list, which is back.
    mco.HostLeaves(BunkerId);
    REQUIRE(SettleUntil([] { return DialogText() == "ANN left. The room has closed."; }));
    CHECK(!screen.Seen().InRoom);
    Shot("mco internet 6 room closed");
    PressDialogOk();
    REQUIRE(SettleUntil([&] { return DialogText().empty(); }));
    CHECK(OnInternet());
}

TEST_CASE_ISOLATED("game: the host's START in a MechCommander Online room takes the game through the relay into the "
                   "match's session screen, its chat carrying on from the room's, and its host's game leaving comes "
                   "back to the room")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    MCServiceScript::ListScript list;
    std::string asked;
    MCServiceScript::SetupScope scope(MCServiceScript::ListOpener(list),
                                      MCServiceScript::Answering(R"({"online":3})", asked), Service,
                                      MCInternetSpots::Version);
    MCFakeMcoService::MCService mco;
    ThreeRooms(mco);
    MCFakeMcoRelay::MCRelay relay;
    REQUIRE(relay.Port() != 0);
    const MCMcoScope mcoScope(RelaySetup(mco, relay));
    REQUIRE(MCTestGame::StartLogistics());
    MCGamesScreen& screen = OpenWithRooms(list, 4);
    screen.SetPlayerName("Hawkeye");
    PickNamed(screen, "Solaris Night");
    screen.PressJoin();
    REQUIRE(SettleUntil([&] { return screen.Seen().InRoom; }));
    mco.Say(SolarisId, "BOB", "gl hf");
    REQUIRE(SettleUntil([&] { return Has(screen.Seen().RoomChat, "BOB: gl hf"); }));
    MCBobsGame bobs(relay);

    // BOB's START: the game connects through the relay and opens the match's session screen, in the match as BOB's
    // room's players see it (its polls say its game is running).
    mco.StartMatch(SolarisId);
    REQUIRE(SettleUntil([] { return InRoom(); }));

    // The room's chat goes on in the match's (the session screen's and the briefing's), as INTERNET showed it: MCO's
    // own line the game's, BOB's line his, named (hotfix 0.8.1).
    Rows carried;

    for (const MCChatView::MCLine& line : MCChatView::Read(MultiPlayer()->Chat))
    {
        carried.push_back(line.Game ? line.Text : std::format("{} said {}", line.Name, line.Text));
    }

    CHECK((carried == Rows{"Hawkeye joined the room.", "BOB said gl hf"}));
    REQUIRE(MultiPlayer() != nullptr);
    CHECK(MultiPlayer()->SessionManager->CurrentSession() != nullptr);
    CHECK_EQ(MCMcoRooms::Now().Seen().Match, MCMcoMatchStage::Playing);
    CHECK(SettleUntil(
        [&] { return mco.LastFieldsFrom("room_poll", screen.PlayerName())["redux_process_running"] == "1"; }));
    CHECK_EQ(bobs.Game.Joined().size(), size_t{1});
    CHECK_EQ(RoomPlace(), "Internet");

    // Port-only (hotfix 0.8.1; the tester's note): a line to all in the match's ready room is said in MCO's room too,
    // from the game's own seat, where a base Redux host on its READY ROOM (no chat) reads it; a team's line isn't.
    // Port-only (Redux HD; SPEC-mco-hosting.md's "The chat"): nor is another screen's (the briefing's: MCChatView's
    // alone), said first so that it would be there by the room's line.
    const auto inMco = [&](std::string_view text)
    {
        return std::ranges::any_of(
            mco.MessagesIn(SolarisId), [&](const Json& line)
            { return line.value("username", "") == screen.PlayerName() && line.value("message", "") == text; });
    };

    // The player on a team with BOB (alone, TEAM's line goes to nobody): numbered and set up by BOB's game, then seated.
    MCMultiPlayer& game = *MultiPlayer();
    const uint32_t me = game.SessionManager->MyPlayerID;
    bobs.Game.SendNumbers(me, {bobs.Game.Id(), me});
    REQUIRE(SettleUntil([&] { return game.SessionManager->HasPlayerNumber; }));
    bobs.Game.SendSetup(me);
    REQUIRE(SettleUntil([&] { return game.InnerSphereGroupID != 0; }));
    GlobalLog()->Room.AssignPlayer(me, MCRoomModel::Team1, 0, false);
    GlobalLog()->Room.AssignPlayer(bobs.Game.Id(), MCRoomModel::Team1, 1, false);
    MCChatView::Say("briefing stays native", false);
    MCRoomScreen::Say("to my team", true);
    MCRoomScreen::Say("on my way", false);
    CHECK(SettleUntil([&] { return inMco("on my way"); }));
    CHECK(!inMco("to my team"));
    CHECK(std::ranges::contains(MCChatView::Read(MultiPlayer()->Chat), "to my team", &MCChatView::MCLine::Text));
    CHECK(!inMco("briefing stays native"));
    CHECK_EQ(std::ranges::count_if(MCChatView::Read(MultiPlayer()->Chat),
                                   [](const MCChatView::MCLine& line) { return line.Text == "on my way"; }),
             1);
    Shot("mco internet 7 match");

    // BOB's game leaving: back to INTERNET, in BOB's room, the match closed played.
    bobs.Game.Close();
    REQUIRE(SettleUntil([&] { return OnInternet() && screen.Seen().InRoom; }));
    CHECK(SettleUntil([&] { return MCMcoRooms::Now().Seen().Match == MCMcoMatchStage::None; }));
    CHECK_EQ(screen.Seen().RoomName, "Solaris Night");
    Shot("mco internet 8 back in room");
}

/// <summary>
/// Removed in the match, the player's game may notice its lost link before anything else: MCO's word is there by then, so
/// the one dialog says who removed them. Red before: the word came after the link's end, and a game quick to notice said
/// it had lost the connection to BOB's game.
/// </summary>
TEST_CASE_ISOLATED("game: a player removed from a MechCommander Online room is told who removed them over INTERNET's "
                   "list, in the room or in its match, in one dialog")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    MCServiceScript::ListScript list;
    std::string asked;
    MCServiceScript::SetupScope scope(MCServiceScript::ListOpener(list),
                                      MCServiceScript::Answering(R"({"online":3})", asked), Service,
                                      MCInternetSpots::Version);
    MCFakeMcoService::MCService mco;
    ThreeRooms(mco);
    MCFakeMcoRelay::MCRelay relay;
    REQUIRE(relay.Port() != 0);
    MCWordAtLinksEnd word;
    MCMcoSetup setup = RelaySetup(mco, relay);
    setup.Dial = [&](const MCMcoApi::MCMatch&) -> MCMcoBridge::MCDial
    {
        return [dial = relay.Dial(), &word]() -> std::expected<std::unique_ptr<MCMcoBridge::MCStream>, std::string>
        {
            return dial().transform(
                [&word](std::unique_ptr<MCMcoBridge::MCStream> link) -> std::unique_ptr<MCMcoBridge::MCStream>
                { return std::make_unique<MCToldStream>(std::move(link), word); });
        };
    };

    const MCMcoScope mcoScope(std::move(setup));
    REQUIRE(MCTestGame::StartLogistics());
    MCGamesScreen& screen = OpenWithRooms(list, 4);
    screen.SetPlayerName("Hawkeye");

    // In the room: BOB removes the player, said over the list, which is back.
    PickNamed(screen, "Solaris Night");
    screen.PressJoin();
    REQUIRE(SettleUntil([&] { return screen.Seen().InRoom; }));
    mco.Kick(SolarisId, "Hawkeye", "BOB");
    REQUIRE(SettleUntil([] { return DialogText() == "BOB removed you from the room."; }));
    CHECK(!screen.Seen().InRoom);
    Shot("mco internet 9 removed");
    PressDialogOk();
    REQUIRE(SettleUntil([&] { return DialogText().empty(); }));
    CHECK(OnInternet());
    CHECK_EQ(screen.Seen().Rows.size(), size_t{4});

    // Back in, and in BOB's match: removed there, the match ends and INTERNET's list is back, with that one line.
    screen.PressJoin();
    REQUIRE(SettleUntil([&] { return screen.Seen().InRoom; }));
    MCBobsGame bobs(relay);
    mco.StartMatch(SolarisId);
    REQUIRE(SettleUntil([] { return InRoom(); }));
    REQUIRE(SettleUntil([] { return MCMcoRooms::Now().Seen().Match == MCMcoMatchStage::Playing; }));
    word.Watch();
    mco.Kick(SolarisId, "Hawkeye", "BOB");
    REQUIRE(SettleUntil([] { return OnInternet() && !DialogText().empty(); }));
    CHECK_EQ(word.Heard(), "BOB removed you from the room.");
    CHECK_EQ(DialogText(), "BOB removed you from the room.");
    CHECK(!screen.Seen().InRoom);
    CHECK(MultiPlayer() == nullptr || MultiPlayer()->SessionManager->CurrentSession() == nullptr);
    PressDialogOk();
    REQUIRE(SettleUntil([&] { return DialogText().empty(); }));
    // No second dialog (the match's own ending) after it.
    Settle();
    CHECK(DialogText().empty());
    CHECK(OnInternet());
}

/// <summary>
/// SPEC-mco-hosting.md's "The switch": its hosts part is the host's MCO room's (off until the list says), its rooms part
/// INTERNET's, kept in the user folder for the next start.
/// </summary>
TEST_CASE("mco internet: the switch's hosts part turns hosting on MCO on or off, and its rooms part is kept for the "
          "next start")
{
    const MCSwitchRestore restore;
    MCMcoSwitch::Heard({.Rooms = false, .Hosts = true});
    CHECK(!MCMcoSwitch::RoomsOn());
    CHECK(MCMcoSeats::HostsOn());
    MCMcoSwitch::ReadAgainForTests();
    CHECK(!MCMcoSwitch::RoomsOn());

    MCMcoSwitch::Heard({.Rooms = true, .Hosts = false});
    CHECK(MCMcoSwitch::RoomsOn());
    CHECK(!MCMcoSeats::HostsOn());
    MCMcoSwitch::ReadAgainForTests();
    CHECK(MCMcoSwitch::RoomsOn());
}

/// <summary>
/// SPEC-mco-hosting.md's "The switch": its rooms part is kept in a file of its own, so the device's seed in mco.cfg is
/// never written over by it (MCO would see a new device each start), nor the switch by the seed (a switch turned off
/// would come back on); an earlier build's switch found in mco.cfg is moved to the switch's file.
/// </summary>
TEST_CASE_ISOLATED("game: MCO's switch and the device's seed are kept in two files, neither written over by the other")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    // The test's settings folder plays the user folder, which keeps both files in a plain start.
    const MCSwitchRestore restore;
    const std::filesystem::path user = MCTest::SettingsFolder();
    REQUIRE(!user.empty());
    const auto seed = MCMcoDeviceSeed(user);
    REQUIRE(seed.has_value());
    CHECK_EQ(MCMcoDeviceSeed(user), seed);

    // The switch turned off and kept: the seed stays, and the switch reads off at the next start.
    MCMcoSwitch::Heard({.Rooms = false, .Hosts = false});
    // Port-only (Redux HD): written on a thread of its own; done by the next start's read.
    MCMcoSwitch::ReadAgainForTests();
    REQUIRE(std::filesystem::exists(user / MCMcoSwitchFile));
    CHECK_EQ(MCMcoDeviceSeed(user), seed);
    MCMcoSwitch::ReadAgainForTests();
    CHECK(!MCMcoSwitch::RoomsOn());

    // An earlier build's switch in the seed's place: moved to the switch's file, still off, and a new seed made.
    std::filesystem::rename(user / MCMcoSwitchFile, user / MCMcoSeedFile);
    const auto made = MCMcoDeviceSeed(user);
    REQUIRE(made.has_value());
    CHECK(made != seed);
    CHECK_EQ(MCMcoDeviceSeed(user), made);
    MCMcoSwitch::ReadAgainForTests();
    CHECK(!MCMcoSwitch::RoomsOn());
}

/// <summary>
/// SPEC-mco-hosting.md's "The switch", in INTERNET: MCO's rooms show while its rooms part is on (on until the service has
/// said), hidden and out of MCO's lobby while it's off, the last said kept for the next start; INTERNET's games are hosted
/// on MCO only once the service has said its hosts part is on.
/// </summary>
TEST_CASE_ISOLATED(
    "game: INTERNET shows MechCommander Online's rooms only while the service's switch says so, and hosts "
    "there only once it has said")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    const MCSwitchRestore restore;
    MCStandIns standIns;
    REQUIRE(MCTestGame::StartLogistics());

    // A list that says nothing of the switch: MCO's rooms show, and nothing is hosted there.
    MCGamesScreen& screen = OpenWithRooms(standIns.List, 4);
    CHECK(!MCMcoSeats::HostsOn());
    const auto withSwitch = [](bool rooms, bool hosts)
    {
        Json listing = BobsListing();
        listing["mco"] = {{"rooms", rooms}, {"hosts", hosts}};
        return listing;
    };

    // MCO's rooms off: the service's game alone; hosting on MCO on. Kept for the next start.
    standIns.List.Send(withSwitch(false, true));
    REQUIRE(SettleUntil([&] { return screen.Seen().Rows.size() == 1; }));
    CHECK((screen.Seen().Rows == Rows{"Bob's game | 2/6 | Europe | Open"}));
    CHECK(MCMcoSeats::HostsOn());
    MCMcoSwitch::ReadAgainForTests();
    CHECK(!MCMcoSwitch::RoomsOn());

    // On again: MCO's rooms back; hosting there off.
    standIns.List.Send(withSwitch(true, false));
    REQUIRE(SettleUntil([&] { return screen.Seen().Rows.size() == 4; }));
    CHECK(!MCMcoSeats::HostsOn());
}

/// <summary>
/// SPEC-mco-hosting.md's "On MCO": a game on both shows once, MCO's room of it left out as the service's list passes on
/// its id and name (a private game's too, unlisted); the same id under another name shows, so a game naming another's
/// room hides nothing.
/// </summary>
TEST_CASE_ISOLATED("game: INTERNET leaves out MechCommander Online's room of a game on the service, by its id and name "
                   "together")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    MCStandIns standIns;
    REQUIRE(MCTestGame::StartLogistics());
    MCGamesScreen& screen = OpenWithRooms(standIns.List, 4);

    // Solaris Night's id and name: a game of the service's (private, so not listed); Bunker's id under another name.
    Json listing = BobsListing();
    listing["mcoRooms"] = Json::array(
        {Json{{"id", SolarisId}, {"name", "Solaris Night"}}, Json{{"id", BunkerId}, {"name", "Not the bunker"}}});
    standIns.List.Send(listing);
    REQUIRE(SettleUntil([&] { return screen.Seen().Rows.size() == 3; }));
    CHECK((screen.Seen().Rows ==
           Rows{"Bob's game | 2/6 | Europe | Open", "Bunker | 1/4 |  | Locked", "Night raid | 3/6 |  | In battle"}));

    // That game gone from the service: MCO's room shows again.
    standIns.List.Send(BobsListing());
    REQUIRE(SettleUntil([&] { return screen.Seen().Rows.size() == 4; }));
}

/// <summary>
/// SPEC-mco-hosting.md's "On MCO": the internet game's own MCO room is the room screen's. INTERNET never shows it, not
/// while it's hosted nor as it's let go after the host's LEAVE (the live test of 27 Nov showed it there a few seconds).
/// </summary>
TEST_CASE_ISOLATED("game: INTERNET never shows the internet game's own MechCommander Online room, nor as it's let go")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    constexpr uint16_t GamePort = 29819;
    MCStandIns standIns;
    REQUIRE(MCTestGame::StartLogistics());
    MCGamesScreen& screen = OpenWithRooms(standIns.List, 4);

    MCMcoRooms::Now().HostBoth({.Name = "Steel Rain", .MaxPlayers = 6, .Password = "K7QF", .GamePort = GamePort});
    REQUIRE(SettleUntil(
        []
        {
            const MCMcoSeen seen = MCMcoRooms::Now().Seen();
            return seen.Room.has_value() && seen.Room->Both;
        }));
    Settle();
    CHECK(!screen.Seen().InRoom);
    CHECK(DialogText().empty());

    MCMcoRooms::Now().LeaveBoth();
    REQUIRE(SettleUntil([] { return !MCMcoRooms::Now().Seen().Room.has_value(); }));
    Settle();
    CHECK(!screen.Seen().InRoom);
    CHECK(DialogText().empty());
}

/// <summary>
/// SPEC-mco-hosting.md's "On MCO": MCO's rooms wait for the service's list (its games' own MCO rooms are in it), at most
/// MCGamesList::McoListWait: none while it waits, then MCO's rooms alone; the list come, MCO's copy of its game goes.
/// </summary>
TEST_CASE_ISOLATED("game: INTERNET's MechCommander Online rooms wait for the service's list, 3 seconds at most, and "
                   "its games' copies go as it comes")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    MCStandIns standIns;
    REQUIRE(MCTestGame::StartLogistics());
    // Taken before INTERNET opens: the list starts its wait later.
    const std::chrono::steady_clock::time_point opened = std::chrono::steady_clock::now();
    MCGamesScreen& screen = OpenInternet();

    // The list not come: nothing yet, MCO not even asked (unless the machine took the whole wait to get here).
    Settle();
    const bool waiting = std::chrono::steady_clock::now() - opened < MCGamesList::McoListWait;
    CHECK((screen.Seen().Rows.empty() || !waiting));
    CHECK((standIns.Mco.Asked("register_peer") == 0 || !waiting));

    // The wait over: MCO's rooms alone.
    REQUIRE(SettleUntil([&] { return screen.Seen().Rows.size() == 3; }));
    CHECK(std::chrono::steady_clock::now() - opened >= MCGamesList::McoListWait);
    CHECK((screen.Seen().Rows == Rows{"Solaris Night | 2/6 | N. America | Open", "Bunker | 1/4 |  | Locked",
                                      "Night raid | 3/6 |  | In battle"}));
    Shot("mco internet 10 past the wait");

    // The list comes: its game, and Solaris Night gone as its game's copy.
    Json listing = BobsListing();
    listing["mcoRooms"] = Json::array({Json{{"id", SolarisId}, {"name", "Solaris Night"}}});
    standIns.List.Send(listing);
    REQUIRE(SettleUntil([&] { return screen.Seen().Rows.front() == "Bob's game | 2/6 | Europe | Open"; }));
    CHECK((screen.Seen().Rows ==
           Rows{"Bob's game | 2/6 | Europe | Open", "Bunker | 1/4 |  | Locked", "Night raid | 3/6 |  | In battle"}));
}

/// <summary>
/// Port-only (Redux HD): the service turning this game away for good (it must update, or its copy is blocked) with MCO's
/// rooms listed already, as after a list slow to come: they go, the pick and JOIN GAME with them, and the room whose
/// password was being typed isn't joined; the player reads why instead.
/// </summary>
TEST_CASE_ISOLATED("game: INTERNET lists and joins no MechCommander Online room once the service has turned this game "
                   "away")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    MCStandIns standIns;
    REQUIRE(MCTestGame::StartLogistics());

    for (const MCTurnedAway& turned : TurnedAway)
    {
        const MCTest::Scope scope(std::format("the service says \"{}\"", turned.Said));
        MCGamesScreen& screen = OpenInternet();
        // The wait for the list over: MCO's rooms alone, one's password asked.
        REQUIRE(SettleUntil([&] { return screen.Seen().Rows.size() == 3; }));
        PickNamed(screen, "Bunker");
        CHECK(screen.Seen().CanJoin);
        screen.PressJoin();
        Settle();
        REQUIRE(screen.PasswordWindow());

        standIns.List.Send(Json{{"t", turned.Said}});
        REQUIRE(SettleUntil([&] { return screen.Seen().Empty == turned.Reads; }));
        CHECK(screen.Seen().Rows.empty());
        CHECK(screen.List().Games().empty());
        CHECK(screen.Seen().PickName.empty());
        CHECK(!screen.Seen().CanJoin);
        // Nor is its password asked for any longer.
        CHECK(!screen.PasswordWindow()->Shown());

        // Typed all the same: MCO isn't asked.
        const size_t joins = standIns.Mco.Asked("register_peer");
        screen.PasswordWindow()->SetTyped(std::string(BunkerPassword));
        screen.PasswordWindow()->PressJoin();
        Settle();
        CHECK(!MCMcoRooms::Now().Seen().Room.has_value());
        CHECK_EQ(standIns.Mco.Asked("register_peer"), joins);
        // Nor its lobby any longer.
        REQUIRE(SettleUntil([] { return !MCMcoRooms::Now().Seen().Listed; }));

        screen.Back();
        REQUIRE(SettleUntil([] { return !OnInternet(); }));
        // It holds while the game runs: the next word is another game's.
        MCServiceTurnedAway::Forget();
    }
}

/// <summary>
/// Port-only (Redux HD): the service turning this game away while MCO's room is being joined, MCO slow to answer: the join
/// is called off, its wait gone from over the list, and MCO's late answer seats no one.
/// </summary>
TEST_CASE_ISOLATED("game: a join of a MechCommander Online room under way is called off as the service turns this game "
                   "away")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    MCStandIns standIns;
    REQUIRE(MCTestGame::StartLogistics());
    MCGamesScreen& screen = OpenInternet();
    REQUIRE(SettleUntil([&] { return screen.Seen().Rows.size() == 3; }));
    PickNamed(screen, "Solaris Night");
    const size_t registered = standIns.Mco.Asked("register_peer");
    const uint64_t seats = MCMcoRooms::Now().Seen().Seats;
    standIns.Mco.Hold("register_peer");
    screen.PressJoin();
    REQUIRE(SettleUntil([] { return MCMcoRooms::Now().Seen().Busy; }));
    CHECK_EQ(DialogText(), std::string("Joining Solaris Night..."));

    standIns.List.Send(Json{{"t", "update"}});
    REQUIRE(SettleUntil([&] { return screen.Seen().Empty == "Update to play online."; }));
    CHECK(DialogText().empty());

    const size_t left = standIns.Mco.Asked("unregister_peer");
    standIns.Mco.LetGo();
    // Out of the room, then of the lobby.
    REQUIRE(SettleUntil([&] { return standIns.Mco.Asked("unregister_peer") > left; }));
    CHECK(standIns.Mco.Asked("register_peer") > registered);
    Settle();
    CHECK(!MCMcoRooms::Now().Seen().Room.has_value());
    // Not for a moment either.
    CHECK_EQ(MCMcoRooms::Now().Seen().Seats, seats);
    CHECK(!screen.Seen().InRoom);
    CHECK(DialogText().empty());
}

/// <summary>
/// Port-only (Redux HD): CANCEL on a join of MCO's room that waits behind a request MCO is slow to answer: MCO is never
/// asked for the room.
/// </summary>
TEST_CASE_ISOLATED(
    "game: a join of a MechCommander Online room called off before MechCommander Online is asked is never "
    "asked for")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    MCStandIns standIns;
    REQUIRE(MCTestGame::StartLogistics());
    MCGamesScreen& screen = OpenWithRooms(standIns.List, 4);
    PickNamed(screen, "Solaris Night");
    const size_t polls = standIns.Mco.Asked("lobby_poll");
    // The poll under way is answered, and the next waits.
    standIns.Mco.Hold("lobby_poll");
    std::this_thread::sleep_for(PollMost * 2);
    const size_t registered = standIns.Mco.Asked("register_peer");
    screen.PressJoin();
    REQUIRE(SettleUntil([] { return MCMcoRooms::Now().Seen().Busy; }));
    PressDialogCancel();
    standIns.Mco.LetGo();
    REQUIRE(SettleUntil([] { return !MCMcoRooms::Now().Seen().Busy; }));
    REQUIRE(SettleUntil([&] { return standIns.Mco.Asked("lobby_poll") > polls + 1; }));
    CHECK_EQ(standIns.Mco.Asked("register_peer"), registered);
    CHECK(!screen.Seen().InRoom);
    CHECK(DialogText().empty());
    CHECK_EQ(screen.Seen().Rows.size(), size_t{4});
}

/// <summary>
/// Port-only (Redux HD): CANCEL on a join of MCO's room, then JOIN GAME again before MCO has answered: the first's end
/// doesn't end the second's wait, and the player is in the room.
/// </summary>
TEST_CASE_ISOLATED(
    "game: a MechCommander Online room joined again right after its join was called off keeps its wait up "
    "until the player is in it")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    MCStandIns standIns;
    REQUIRE(MCTestGame::StartLogistics());
    MCGamesScreen& screen = OpenWithRooms(standIns.List, 4);
    PickNamed(screen, "Solaris Night");
    // The poll under way is answered, and the next waits, the joins behind it.
    standIns.Mco.Hold("lobby_poll");
    std::this_thread::sleep_for(PollMost * 2);
    const size_t registered = standIns.Mco.Asked("register_peer");
    screen.PressJoin();
    REQUIRE(SettleUntil([] { return MCMcoRooms::Now().Seen().Busy; }));
    PressDialogCancel();
    screen.PressJoin();
    Settle();
    CHECK_EQ(DialogText(), std::string("Joining Solaris Night..."));

    // The first is over, and MCO slow with the second.
    standIns.Mco.Hold("register_peer");
    std::this_thread::sleep_for(PollMost * 2);
    Settle();
    CHECK(MCMcoRooms::Now().Seen().Busy);
    CHECK_EQ(DialogText(), std::string("Joining Solaris Night..."));

    standIns.Mco.LetGo();
    REQUIRE(SettleUntil([&] { return screen.Seen().InRoom; }));
    CHECK_EQ(standIns.Mco.Asked("register_peer"), registered + 1);
    CHECK(DialogText().empty());
}

/// <summary>
/// Port-only (Redux HD): the service turning this game away while its player waits in MCO's room, which it stays in: LEAVE
/// then takes it out of MCO's lobby too, not back into it.
/// </summary>
TEST_CASE_ISOLATED("game: a player who leaves a MechCommander Online room after the service has turned this game away "
                   "isn't put back in its lobby")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    MCStandIns standIns;
    REQUIRE(MCTestGame::StartLogistics());
    MCGamesScreen& screen = OpenWithRooms(standIns.List, 4);
    PickNamed(screen, "Solaris Night");
    screen.PressJoin();
    REQUIRE(SettleUntil([&] { return screen.Seen().InRoom; }));
    standIns.List.Send(Json{{"t", "update"}});
    REQUIRE(SettleUntil([&] { return screen.List().TurnedAway(); }));
    Settle();
    CHECK(screen.Seen().InRoom);

    const size_t left = standIns.Mco.Asked("unregister_peer");
    screen.Back();
    REQUIRE(SettleUntil([&] { return !screen.Seen().InRoom; }));
    CHECK(SettleUntil([&] { return standIns.Mco.Asked("unregister_peer") > left; }));
    CHECK_EQ(screen.Seen().Empty, std::string("Update to play online."));
}

/// <summary>
/// Port-only (Redux HD): the service turning this game away for good on a game's own socket (JOIN GAME), the list's still
/// open: INTERNET lists nothing and leaves MCO's lobby, and stays so left and come back to with the list slow to come.
/// A list on a socket opened since says an update is no longer asked for; of a block it says nothing.
/// </summary>
TEST_CASE_ISOLATED("game: a game's own socket turned away for good closes INTERNET's list too, left and come back to, "
                   "until the service takes this game again")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    MCStandIns standIns;
    REQUIRE(MCTestGame::StartLogistics());

    for (const MCTurnedAway& turned : TurnedAway)
    {
        const MCTest::Scope scope(std::format("the service says \"{}\"", turned.Said));
        MCGamesScreen& screen = OpenWithRooms(standIns.List, 4);
        standIns.Games.RefuseJoinsWith = std::string(turned.Said);
        PickNamed(screen, "Bob's game");
        screen.PressJoin();
        REQUIRE(SettleUntil([&] { return DialogText() == turned.Reads; }));

        // INTERNET stays up: UPDATE, the first button when it's offered, would open its page.
        if (turned.Said == "update")
        {
            PressDialogCancel();
        }
        else
        {
            PressDialogOk();
        }

        Settle();
        CHECK(OnInternet());
        CHECK_EQ(screen.Seen().Empty, std::string(turned.Reads));
        CHECK(screen.Seen().Rows.empty());
        CHECK(!screen.Seen().CanJoin);
        CHECK(SettleUntil([] { return !MCMcoRooms::Now().Seen().Listed; }));
        // The list's socket was let in before that: what it still hears doesn't say this game is taken again.
        standIns.List.Send(MCInternetSpots::Listing(Json::array(), 2, 0));
        REQUIRE(SettleUntil([&] { return standIns.List.Inbox.empty(); }));
        CHECK_EQ(screen.Seen().Empty, std::string(turned.Reads));

        screen.Back();
        REQUIRE(SettleUntil([] { return !OnInternet(); }));
        const size_t registered = standIns.Mco.Asked("register_peer");
        MCGamesScreen& again = OpenInternet();
        CHECK_EQ(again.Seen().Empty, std::string(turned.Reads));
        // Past the wait for the list, after which MCO's rooms would show without it.
        const auto past = std::chrono::steady_clock::now() + MCGamesList::McoListWait + PollMost * 2;
        REQUIRE(SettleUntil([&] { return std::chrono::steady_clock::now() >= past; }));
        CHECK(again.Seen().Rows.empty());
        CHECK_EQ(standIns.Mco.Asked("register_peer"), registered);

        standIns.Games.RefuseJoinsWith.reset();
        standIns.List.Send(BobsListing());

        if (turned.ListHeld)
        {
            // Taken again: the list, and MCO's rooms with it.
            CHECK(SettleUntil([&] { return again.Seen().Rows.size() == 4; }));
        }
        else
        {
            // The list says nothing of a block.
            REQUIRE(SettleUntil([&] { return standIns.List.Inbox.empty(); }));
            CHECK_EQ(again.Seen().Empty, std::string(turned.Reads));
            CHECK(again.Seen().Rows.empty());
            CHECK_EQ(standIns.Mco.Asked("register_peer"), registered);
        }

        again.Back();
        REQUIRE(SettleUntil([] { return !OnInternet(); }));
        MCServiceTurnedAway::Forget();
    }
}

/// <summary>
/// SPEC-mco-hosting.md's "The switch": its rooms part heard off before (kept in the user folder) keeps MCO's rooms hidden
/// past the wait; the list's switch on shows them.
/// </summary>
TEST_CASE_ISOLATED("game: INTERNET keeps MechCommander Online's rooms hidden past the wait while the switch last heard "
                   "is off")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    const MCSwitchRestore restore;
    MCStandIns standIns;
    REQUIRE(MCTestGame::StartLogistics());
    MCMcoSwitch::Heard({.Rooms = false, .Hosts = false});
    MCMcoSwitch::ReadAgainForTests();
    MCGamesScreen& screen = OpenInternet();
    const std::chrono::steady_clock::time_point opened = std::chrono::steady_clock::now();

    // Past the wait, no list: nothing, and MCO never asked.
    REQUIRE(SettleUntil([&] { return std::chrono::steady_clock::now() - opened >= PastWait; }));
    CHECK(screen.Seen().Rows.empty());
    CHECK_EQ(standIns.Mco.Asked("register_peer"), size_t{0});

    // The list says MCO's rooms are on: shown with its game.
    Json listing = BobsListing();
    listing["mco"] = {{"rooms", true}, {"hosts", false}};
    standIns.List.Send(listing);
    REQUIRE(SettleUntil([&] { return screen.Seen().Rows.size() == 4; }));
}

/// <summary>
/// SPEC-mco-hosting.md's "The switch": INTERNET asks MCO nothing (no lobby registration, no guest's profile made) until
/// the service's list has said its switch, so a switch turned off is never crossed, even by a new install that has
/// heard none: the list saying MCO's rooms are off, MCO is never asked.
/// </summary>
TEST_CASE_ISOLATED("game: INTERNET asks MechCommander Online nothing before the service's list says its switch, and "
                   "nothing at all when it says off")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    constexpr auto WithinWait = std::chrono::milliseconds(1000);
    const MCSwitchRestore restore;
    MCStandIns standIns;
    REQUIRE(MCTestGame::StartLogistics());
    REQUIRE(MCMcoSwitch::RoomsOn());
    MCGamesScreen& screen = OpenInternet();
    const std::chrono::steady_clock::time_point opened = std::chrono::steady_clock::now();

    // A moment into the wait, no list: MCO not asked.
    REQUIRE(SettleUntil([&] { return std::chrono::steady_clock::now() - opened >= WithinWait; }));
    CHECK_EQ(standIns.Mco.Asked("register_peer"), size_t{0});

    // The list says MCO's rooms are off: past the wait, still never asked, the service's game alone.
    Json listing = BobsListing();
    listing["mco"] = {{"rooms", false}, {"hosts", false}};
    standIns.List.Send(listing);
    REQUIRE(SettleUntil([&] { return std::chrono::steady_clock::now() - opened >= PastWait; }));
    CHECK((screen.Seen().Rows == Rows{"Bob's game | 2/6 | Europe | Open"}));
    CHECK_EQ(standIns.Mco.Asked("register_peer"), size_t{0});

    // On: MCO's lobby, and its rooms with the game.
    listing["mco"] = {{"rooms", true}, {"hosts", false}};
    standIns.List.Send(listing);
    REQUIRE(SettleUntil([&] { return screen.Seen().Rows.size() == 4; }));
    CHECK(standIns.Mco.Asked("register_peer") > 0);
}

namespace
{
    /// <summary>Emoji in UTF-8, as an MCO player's launcher sends them (by Unicode's names).</summary>
    constexpr std::string_view McoThumbsUp = "\xf0\x9f\x91\x8d";   // U+1F44D thumbs up
    constexpr std::string_view McoSkinTone = "\xf0\x9f\x8f\xbd";   // U+1F3FD medium skin tone
    constexpr std::string_view McoTearsOfJoy = "\xf0\x9f\x98\x82"; // U+1F602 face with tears of joy

    /// <summary>How many of the room's chat lines hold <paramref name="text"/>.</summary>
    size_t ChatLinesWith(std::string_view text)
    {
        return static_cast<size_t>(std::ranges::count_if(
            MultiPlayer()->Chat.Lines, [&](const MCLogChat::HistoryLine& line) { return line.Text.contains(text); }));
    }

    /// <summary>
    /// The internet game's own MCO room once the host's seat is in it: the one beside the lobby's three. Empty when it
    /// doesn't come.
    /// </summary>
    std::string OwnMcoRoom(const MCFakeMcoService::MCService& mco)
    {
        std::string roomId;
        const bool hosted = SettleUntil(
            [&]
            {
                for (const std::string& id : mco.RoomIds())
                {
                    roomId = id != SolarisId && id != BunkerId && id != RaidId ? id : roomId;
                }

                const MCMcoSeen seen = MCMcoRooms::Now().Seen();
                return !roomId.empty() && seen.Room.has_value() && seen.Room->RoomId == roomId;
            });
        return hosted ? roomId : std::string();
    }

    /// <summary>MCO's own line in a room's chat: <paramref name="event"/> (its room_event) of <paramref name="player"/>.</summary>
    Json McoEvent(std::string_view event, std::string_view player)
    {
        return {{"sender_client_id", ""},
                {"username", "System"},
                {"message", ""},
                {"room_event", event},
                {"event_player", player}};
    }
}

/// <summary>
/// SPEC-mco-hosting.md's "The chat": a game hosted from INTERNET on both brings MCO's room lines into its room only from
/// MCO's waiting players, with MCO's own about them ("KERENSKY joined.", "KERENSKY left."), their emoji as short
/// text; its own line in the ready room is said in MCO's room from its seat there while someone reads it there, and
/// never comes back; another screen's line stays in the session.
/// </summary>
TEST_CASE_ISOLATED("game: an internet game hosted on MechCommander Online too has its room's chat both ways, no line "
                   "twice")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    const MCSwitchRestore restore;
    MCStandIns standIns;
    REQUIRE(MCTestGame::StartLogistics());
    MCMcoSeats::SetHostsOn(true);
    MCGamesScreen& screen = OpenWithRooms(standIns.List, 4);
    // A name typed first, as in the other INTERNET tests: a fresh user folder's box is empty, MCO's seat then "Player".
    screen.SetPlayerName("Hawkeye");
    const std::string player = screen.PlayerName();
    HostFrom(screen);

    // Its MCO room: the one beside the lobby's three, the host's seat in it.
    const std::string roomId = OwnMcoRoom(standIns.Mco);
    REQUIRE(!roomId.empty());

    // KERENSKY (not the lobby's CLANNER: the stand-in names a line's sayer by name) waits in it and says something: both
    // in the room, once.
    standIns.Mco.AddPlayer(roomId, "KERENSKY", false);
    standIns.Mco.AddLine(roomId, McoEvent("joined", "KERENSKY"));
    standIns.Mco.Say(roomId, "KERENSKY", "anyone up for a match");
    REQUIRE(SettleUntil([] { return ChatLinesWith("KERENSKY: anyone up for a match") == 1; }));
    CHECK_EQ(ChatLinesWith("KERENSKY joined."), size_t{1});
    Shot("mco internet 11 waiting player's lines");

    // Port-only (Redux HD): KERENSKY's emoji as short text, its skin tone no extra mark; a line of one emoji not blank.
    standIns.Mco.Say(roomId, "KERENSKY", std::format("nice {}{}", McoThumbsUp, McoSkinTone));
    standIns.Mco.Say(roomId, "KERENSKY", std::string(McoTearsOfJoy));
    REQUIRE(SettleUntil([] { return ChatLinesWith("KERENSKY: (laughing)") == 1; }));
    CHECK_EQ(ChatLinesWith("KERENSKY: nice (thumbs up)"), size_t{1});

    // The host's line: in MCO's room from its seat, and MCO's copy never back in the room. Another screen's line (the
    // briefing's: MCChatView's alone) isn't, said first so that it would be there by the room's.
    const auto inMco = [&](std::string_view text)
    {
        return std::ranges::any_of(
            standIns.Mco.MessagesIn(roomId), [&](const Json& line)
            { return line.value("username", "") == player && line.value("message", "") == text; });
    };

    MCChatView::Say("briefing stays native", false);
    MCRoomScreen::Say("gl hf", false);
    REQUIRE(SettleUntil(
        [&]
        {
            const std::optional<MCMcoRoomSeen> room = MCMcoRooms::Now().Seen().Room;
            return room.has_value() && std::ranges::any_of(room->Chat, [](const MCMcoChatLine& line)
                                                           { return line.Id != 0 && line.Text == "gl hf"; });
        }));
    CHECK(inMco("gl hf"));
    CHECK(!inMco("briefing stays native"));
    Settle();
    CHECK_EQ(ChatLinesWith("gl hf"), size_t{1});
    CHECK_EQ(ChatLinesWith("KERENSKY: anyone up for a match"), size_t{1});

    // KERENSKY taken out of MCO's room: gone, said once.
    standIns.Mco.Kick(roomId, "KERENSKY", player);
    REQUIRE(SettleUntil([] { return ChatLinesWith("KERENSKY left.") == 1; }));
    Settle();
    CHECK_EQ(ChatLinesWith("KERENSKY left."), size_t{1});
    CHECK_EQ(ChatLinesWith("KERENSKY joined."), size_t{1});

    // Port-only (Redux HD; SPEC-mco-hosting.md's "The chat"): no one waiting, and no player in the session but the
    // host: its line stays in the session. Asked at each line: someone waiting again, the next line is said there.
    REQUIRE(SettleUntil([] { return MCMcoSeats::Waiting().empty(); }));
    MCRoomScreen::Say("anyone else", false);
    standIns.Mco.AddPlayer(roomId, "CAMERON", false);
    REQUIRE(SettleUntil([] { return !MCMcoSeats::Waiting().empty(); }));
    MCRoomScreen::Say("welcome", false);
    CHECK(SettleUntil([&] { return inMco("welcome"); }));
    CHECK(!inMco("anyone else"));
    CHECK_EQ(ChatLinesWith("anyone else"), size_t{1});
}

/// <summary>
/// Port fix (Redux HD): what a player waiting in the MCO room said just before they left it is in the host's room, and
/// nothing a player the host removed says, though MCO's room lists a line of theirs yet. Red before: a sayer gone went by
/// their name, so the removed player's was said too.
/// </summary>
TEST_CASE_ISOLATED(
    "game: the last words of a player gone from the host's MechCommander Online room are in its chat, and "
    "none of one the host removed")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    const MCSwitchRestore restore;
    MCStandIns standIns;
    REQUIRE(MCTestGame::StartLogistics());
    MCMcoSeats::SetHostsOn(true);
    HostFrom(OpenWithRooms(standIns.List, 4));
    const std::string roomId = OwnMcoRoom(standIns.Mco);
    REQUIRE(!roomId.empty());

    // Each waits; a line of theirs then comes once they're out of the room, the first gone alone, the second removed.
    for (const auto& [name, removed] : {std::pair{"KERENSKY", false}, std::pair{"CAMERON", true}})
    {
        const MCTest::Scope scope(name);
        standIns.Mco.AddPlayer(roomId, name, false);
        REQUIRE(SettleUntil([] { return !MCMcoSeats::Waiting().empty(); }));
        const std::string id = MCMcoSeats::Waiting().front().ClientId;
        REQUIRE(!id.empty());

        if (removed)
        {
            REQUIRE(MCRemove::Waiting(name, id));
        }
        else
        {
            standIns.Mco.Leave(roomId, name);
        }

        REQUIRE(SettleUntil([&] { return ChatLinesWith(std::format("{} left.", name)) == 1; }));
        CHECK(MCMcoSeats::Waiting().empty());
        standIns.Mco.AddLine(
            roomId, {{"sender_client_id", id}, {"username", name}, {"message", "one last thing"}, {"type", "text"}});
        standIns.Mco.AddPlayer(roomId, "SHINOBI", false);
        standIns.Mco.Say(roomId, "SHINOBI", std::format("after {}", name));
        REQUIRE(SettleUntil([&] { return ChatLinesWith(std::format("SHINOBI: after {}", name)) == 1; }));
        CHECK_EQ(ChatLinesWith(std::format("{}: one last thing", name)), size_t{removed ? 0u : 1u});
        standIns.Mco.Leave(roomId, "SHINOBI");
        REQUIRE(SettleUntil([] { return MCMcoSeats::Waiting().empty(); }));
    }
}

/// <summary>
/// SPEC-mco-hosting.md's "The chat": the host's lines from its MCO room are the room's and the planning's: one that comes
/// in a battle isn't in the game's chat, which the battle shows.
/// </summary>
TEST_CASE_ISOLATED("game: a line from MechCommander Online that comes in a battle isn't in its chat")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    const MCSwitchRestore restore;
    MCStandIns standIns;
    REQUIRE(MCTestGame::StartLogistics());
    HostFrom(OpenWithRooms(standIns.List, 4));
    const std::shared_ptr<MCMultiPlayer> game = MultiPlayer();
    MCSessionManager& manager = *game->SessionManager;

    // This game a guest's, the line its host's.
    constexpr uint32_t Host = 0x1000;
    const auto hostSays = [&](std::string_view line)
    {
        const bool wasHost = std::exchange(manager.IsHost, false);
        const uint32_t wasServer = std::exchange(manager.ServerID, Host);
        MCMPMcoChatMessage message = MCMcoSeats::ChatMessage(line);
        MCMcoSeats::HostSaidChat(Host, LinkupBytes(message));
        manager.IsHost = wasHost;
        manager.ServerID = wasServer;
    };

    hostSays("KERENSKY: in the room");
    CHECK_EQ(ChatLinesWith("KERENSKY: in the room"), size_t{1});

    // The mission, the room's screens let go (a campaign's stands in for the match's).
    MCGameContext::Current().SetMultiPlayer(nullptr);
    const bool started = MCTestGame::StartCampaignMission();
    MCGameContext::Current().SetMultiPlayer(game);
    REQUIRE(started);
    REQUIRE(GlobalLog() == nullptr);
    hostSays("KERENSKY: in the battle");
    CHECK_EQ(ChatLinesWith("KERENSKY: in the battle"), size_t{0});
}

/// <summary>
/// SPEC-mco-hosting.md's "When MCO doesn't answer": the internet game's MCO room given up as MCO stops answering takes
/// its waiting players with it: their cards go (LET IN back to BEGIN PLANNING), our list counts no one for them, and a
/// grey line says why, once.
/// </summary>
TEST_CASE_ISOLATED("game: an internet game whose MechCommander Online room is lost as MCO stops answering lets its "
                   "waiting players go, said once in the room")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    constexpr std::string_view UnreachableLine = "MechCommander Online can't be reached.";
    const MCSwitchRestore restore;
    MCStandIns standIns;
    REQUIRE(MCTestGame::StartLogistics());
    MCMcoSeats::SetHostsOn(true);
    MCGamesScreen& screen = OpenWithRooms(standIns.List, 4);
    HostFrom(screen);
    const std::string roomId = OwnMcoRoom(standIns.Mco);
    REQUIRE(!roomId.empty());

    // KERENSKY waits, READY: the room's LET IN, and our list counts him.
    standIns.Mco.AddPlayer(roomId, "KERENSKY", true);
    REQUIRE(SettleUntil([] { return MCMcoSeats::Waiting().size() == 1; }));
    CHECK(GlobalLog()->Room.LetsIn());
    MCServiceRoom listed{.Max = MCTestGuest::HostedPlayers, .Players = {"host"}};
    MCMcoSeats::FillRoom(listed);
    CHECK((listed.Players == std::vector<std::string>{"host", "KERENSKY"}));

    // MCO stops answering: the room is given up, and KERENSKY with it.
    standIns.Mco.Unreachable = true;
    REQUIRE(SettleUntil([] { return MCMcoSeats::Waiting().empty(); }));
    CHECK(MCMcoRooms::Now().Seen().BothUnreachable);
    CHECK(!GlobalLog()->Room.LetsIn());
    listed = {.Max = MCTestGuest::HostedPlayers, .Players = {"host"}};
    MCMcoSeats::FillRoom(listed);
    CHECK((listed.Players == std::vector<std::string>{"host"}));
    CHECK(listed.Mco.empty());
    REQUIRE(SettleUntil([&] { return ChatLinesWith(UnreachableLine) == 1; }));
    Settle();
    CHECK_EQ(ChatLinesWith(UnreachableLine), size_t{1});
    standIns.Mco.Unreachable = false;
}

/// <summary>
/// Port fix (Redux HD): a game that left MechCommander Online as its planning began (MCO couldn't start its match) is
/// hosted there again once its room is back, not half a minute into the planning: a room nobody could be let in from
/// stayed listed through the battle. Red before: hosted again as the planning went on.
/// </summary>
TEST_CASE_ISOLATED("game: an internet game off MechCommander Online for its battle isn't hosted there again until its "
                   "room is back")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    const MCSwitchRestore restore;
    MCStandIns standIns;
    REQUIRE(MCTestGame::StartLogistics());
    MCMcoSeats::SetHostsOn(true);
    HostFrom(OpenWithRooms(standIns.List, 4));
    REQUIRE(!OwnMcoRoom(standIns.Mco).empty());
    const auto rooms = [&] { return standIns.Mco.RoomIds().size(); };
    const auto off = [] { return !MCMcoRooms::Now().Seen().Room.has_value(); };
    const size_t others = rooms() - 1;

    // The planning begun with none of its players in MCO's room: MCO can't start the match, and the game leaves it. It
    // isn't asked for in the planning, nor in the load after it.
    MCMcoSeats::MatchStarts();
    MultiPlayer()->InLogistics = true;
    REQUIRE(SettleUntil([&] { return off() && rooms() == others; }));
    constexpr int32_t Looks = 5;

    for (const bool loading : {false, true})
    {
        const MCTest::Scope scope(loading ? "in the load" : "in the planning");
        MultiPlayer()->InLogistics = !loading;
        MultiPlayer()->PrepareScenarioReceived = loading;
        MCMcoSeats::RehostDueForTests();

        for (int32_t look = 0; look < Looks; look++)
        {
            Settle();
        }

        CHECK_EQ(rooms(), others);
        CHECK(off());
    }

    // Back in the room, it's hosted there again.
    MultiPlayer()->PrepareScenarioReceived = false;
    CHECK(!OwnMcoRoom(standIns.Mco).empty());
}

/// <summary>
/// Port-only (Redux HD; review #16, #17): LET IN holds the places of MCO's players let in, BEGIN PLANNING off, while MCO
/// starts their match; MCO refusing it brings their cards back with LET IN's failure said, and the next LET IN asks again.
/// </summary>
TEST_CASE_ISOLATED("game: LET IN holds the MechCommander Online players' places while their match starts, and its "
                   "failure brings their cards back, said")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    constexpr std::string_view KerenskyFailed = "Couldn't let KERENSKY in. Try again.";
    const MCSwitchRestore restore;
    MCStandIns standIns;
    REQUIRE(MCTestGame::StartLogistics());
    MCMcoSeats::SetHostsOn(true);
    MCGamesScreen& screen = OpenWithRooms(standIns.List, 4);
    HostFrom(screen);
    const std::string roomId = OwnMcoRoom(standIns.Mco);
    REQUIRE(!roomId.empty());
    standIns.Mco.AddPlayer(roomId, "KERENSKY", true);
    REQUIRE(SettleUntil([] { return MCMcoSeats::Waiting().size() == 1; }));
    MCRoomModel& room = GlobalLog()->Room;
    REQUIRE(room.CanLetIn());

    // LET IN, MCO taking its time over the match: KERENSKY's card goes, his place still held and BEGIN PLANNING off.
    standIns.Mco.HoldSessions = true;
    room.LetIn();
    REQUIRE(SettleUntil([] { return MCMcoSeats::Waiting().empty(); }));
    CHECK(room.Admitting());
    MCServiceRoom listed{.Max = MCTestGuest::HostedPlayers, .Players = {"host"}};
    MCMcoSeats::FillRoom(listed);
    CHECK((listed.Players == std::vector<std::string>{"host", "KERENSKY"}));
    Settle();
    REQUIRE(RoomScreen());
    CHECK(!RoomScreen()->Seen().CanBegin);

    // MCO refuses it: KERENSKY waits again, LET IN on, and its failure said.
    standIns.Mco.SessionRefused = true;
    standIns.Mco.HoldSessions = false;
    REQUIRE(SettleUntil([&] { return room.LetInFailed(); }));
    CHECK(!room.Admitting());
    CHECK_EQ(MCMcoSeats::Waiting().size(), size_t{1});
    CHECK(room.CanLetIn());
    REQUIRE(SettleUntil([&] { return RoomScreen()->Seen().Status == KerenskyFailed; }));

    // The next LET IN asks MCO again.
    const size_t asked = standIns.Mco.Asked("create_session");
    room.LetIn();
    REQUIRE(SettleUntil([&] { return standIns.Mco.Asked("create_session") == asked + 1; }));
    REQUIRE(SettleUntil([&] { return room.LetInFailed(); }));
    standIns.Mco.SessionRefused = false;
}

/// <summary>
/// Port-only (Redux HD; review WIP 15's MCO 2): a LET IN whose MCO players all leave MCO's room before their games join is
/// called off then, MCO's match closed and the places let go, and the next MCO player to come waits with LET IN for her
/// (no failure said: no one it let in is left to name). It was left on, MCO's match too: no card and no LET IN until the
/// battle's end or the host's leaving.
/// </summary>
TEST_CASE_ISOLATED("game: a LET IN whose MechCommander Online players all leave MCO's room before joining is called "
                   "off, and the next player waits for LET IN")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    const MCSwitchRestore restore;
    MCStandIns standIns(MCRelayed::Yes);
    REQUIRE(MCTestGame::StartLogistics());
    MCMcoSeats::SetHostsOn(true);
    MCGamesScreen& screen = OpenWithRooms(standIns.List, 4);
    HostFrom(screen);
    const std::string roomId = OwnMcoRoom(standIns.Mco);
    REQUIRE(!roomId.empty());
    standIns.Mco.AddPlayer(roomId, "KERENSKY", true);
    REQUIRE(SettleUntil([] { return MCMcoSeats::Waiting().size() == 1; }));
    MCRoomModel& room = GlobalLog()->Room;
    REQUIRE(room.CanLetIn());

    // LET IN: MCO's match on through the relay, KERENSKY's place held while his game comes.
    room.LetIn();
    // (MCO's own thread says what the room hears on the game's next frame, here and as the match is called off.)
    REQUIRE(SettleUntil([] { return MCMcoRooms::Now().Seen().Match == MCMcoMatchStage::Playing; }));
    REQUIRE(SettleUntil([&room] { return room.Admitting(); }));
    CHECK(MCMcoSeats::Waiting().empty());

    // KERENSKY leaves MCO's room before his game joins: the match is called off then, not ArriveWait later.
    const size_t closed = standIns.Mco.Closed().size();
    standIns.Mco.Leave(roomId, "KERENSKY");
    REQUIRE(SettleUntil([] { return MCMcoRooms::Now().Seen().Match == MCMcoMatchStage::None; }));
    CHECK_EQ(standIns.Mco.Closed().size(), closed + 1);
    CHECK(SettleUntil([&room] { return !room.Admitting(); }));
    CHECK(!MCMcoSeats::LetInFailed());

    // VANESSA comes to the room: she waits, LET IN in BEGIN PLANNING's place for her, with no failure said.
    standIns.Mco.AddPlayer(roomId, "VANESSA", true);
    REQUIRE(SettleUntil([] { return MCMcoSeats::Waiting().size() == 1; }));
    CHECK_EQ(MCMcoSeats::Waiting().front().Name, std::string("VANESSA"));
    CHECK(room.CanLetIn());
    CHECK(!room.LetInFailed());
}

/// <summary>
/// Port-only (Redux HD; SPEC-mco-hosting.md's "The rematch"): an internet game's host's REMATCH keeps the game's MCO room
/// through the match's session's end, and the room hosted again in its place on the service takes it over: the same MCO
/// room, neither left nor hosted afresh, and KERENSKY, who waited in it, waits in the rematch's room for LET IN. Left as
/// the match's session ended, it closed with him in it, and the room hosted again was a new one he wasn't in. The game's
/// room isn't kept, as with a player of an earlier version.
/// </summary>
TEST_CASE_ISOLATED("game: an internet host's REMATCH keeps its MechCommander Online room, its waiting player waiting "
                   "in the room hosted again")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    const MCTestGuest::SaysKeepsRoom unsaid(false);
    const MCSwitchRestore restore;
    MCStandIns standIns;
    REQUIRE(MCTestGame::StartLogistics());
    MCMcoSeats::SetHostsOn(true);
    MCGamesScreen& screen = OpenWithRooms(standIns.List, 4);
    HostFrom(screen);
    const std::string roomId = OwnMcoRoom(standIns.Mco);
    REQUIRE(!roomId.empty());
    standIns.Mco.AddPlayer(roomId, "KERENSKY", true);
    REQUIRE(SettleUntil([] { return MCMcoSeats::Waiting().size() == 1; }));
    MCSessionManager& manager = *MultiPlayer()->SessionManager;
    GlobalLog()->Room.LoadMission("ARENA");
    REQUIRE(SettleUntil([] { return DialogText().empty(); }));
    // The match's session, kept: the rematch's room is another. Hosting an MCO room, and leaving one, register again.
    const std::shared_ptr<MCFidpSession> firstRoom = manager.CurrentSession();
    const size_t registered = standIns.Mco.Asked("register_peer");

    // The match starts (its lock and its hook) and ends; the host's REMATCH at its results.
    REQUIRE(manager.LockSession());
    MCRoomEnd::MatchStarts();
    MCRoomEnd::Rematch();
    REQUIRE(SettleUntil(
        [&]
        {
            return InRoom() && manager.CurrentSession() != nullptr && manager.CurrentSession() != firstRoom &&
                   manager.HostedInternetCode().has_value();
        }));
    Settle();

    // The same MCO room, KERENSKY waiting in it for the rematch: LET IN in BEGIN PLANNING's place.
    CHECK(SettleUntil([] { return MCMcoSeats::Waiting().size() == 1; }));
    CHECK(GlobalLog()->Room.LetsIn());
    const std::optional<MCMcoRoomSeen> room = MCMcoRooms::Now().Seen().Room;
    REQUIRE(room.has_value());
    CHECK_EQ(room->RoomId, roomId);
    CHECK(room->Both);
    CHECK(std::ranges::none_of(standIns.Mco.Closed(), [&](const auto& closed) { return closed.first == roomId; }));
    CHECK_EQ(standIns.Mco.Asked("register_peer"), registered);
    Shot("mco internet 13 rematch keeps the room");
}

namespace
{
    /// <summary>
    /// The host's match started from its room and ended, its features in force <paramref name="features"/> (co-op's: a
    /// co-op mission), and its remade results' REMATCH (co-op's NEXT MISSION) clicked. The campaign's first mission
    /// stands in for it, started as a campaign's (the multiplayer game set aside meanwhile: with one, the campaign's
    /// files are read as a match's), then the match's.
    /// </summary>
    void PlayToRematch(const std::shared_ptr<MCMultiPlayer>& host, uint32_t features)
    {
        constexpr uint32_t BothSidesLost = 3;
        constexpr int32_t MostFramesToResults = 300;
        constexpr float FrameSeconds = 1.0f / 15.0f;
        host->Played.Features = features;
        MCRoomEnd::MatchStarts();
        MCGameContext::Current().SetMultiPlayer(nullptr);
        const bool started = MCTestGame::StartCampaignMission();
        MCGameContext::Current().SetMultiPlayer(host);
        REQUIRE(started);
        host->InMission = true;
        IsMPlayerGame = true;
        ScenarioResult = BothSidesLost;
        Mission()->EndScenarioRequested = 0;

        for (int32_t frame = 0; frame < MostFramesToResults && Mission()->State != MCMissionState::Results; frame++)
        {
            MCTestGame::RunFrame(FrameSeconds);
        }

        REQUIRE(Mission()->State == MCMissionState::Results);
        const std::shared_ptr<MCResultsScreen> results =
            MCRemadeTest::OnTop<MCResultsScreen>(MCRemadeTest::MCLayer::Mission);
        REQUIRE(results != nullptr);
        REQUIRE(results->RematchShown());
        Rml::Element* rematch = MCRemadeTest::Find(*results, "rematch");
        REQUIRE(rematch != nullptr);
        MCTestGuest::RealClickOn(*rematch);
    }
}

namespace
{
    /// <summary>
    /// An internet host's match, KERENSKY waiting in its room's MCO room, and REMATCH on its results: the room again, its
    /// MCO room the same and KERENSKY in it. <paramref name="kept"/>: the host's room stays open, its session the match's;
    /// otherwise it's hosted again, as 0.9.4's.
    /// </summary>
    void RematchWithMcoRoom(bool kept)
    {
        const MCTestGuest::SaysKeepsRoom says(kept);
        const MCSwitchRestore restore;
        const MCTestGame::SaveGameCleanup saves;
        MCStandIns standIns;
        REQUIRE(MCTestGame::StartLogistics());
        MCMcoSeats::SetHostsOn(true);
        MCGamesScreen& screen = OpenWithRooms(standIns.List, 4);
        HostFrom(screen);
        const std::string roomId = OwnMcoRoom(standIns.Mco);
        REQUIRE(!roomId.empty());
        standIns.Mco.AddPlayer(roomId, "KERENSKY", true);
        REQUIRE(SettleUntil([] { return MCMcoSeats::Waiting().size() == 1; }));
        const std::shared_ptr<MCMultiPlayer> host = MultiPlayer();
        REQUIRE(host != nullptr);
        MCSessionManager& manager = *host->SessionManager;
        const std::shared_ptr<MCFidpSession> matchRoom = manager.CurrentSession();

        // The match starts from the room and ends: its remade results, REMATCH offered.
        PlayToRematch(host, 0);

        // The room again, its MCO room the same, KERENSKY waiting in it: LET IN in BEGIN PLANNING's place.
        REQUIRE(SettleUntil(
            [&]
            {
                return InRoom() && manager.CurrentSession() != nullptr &&
                       (manager.CurrentSession() == matchRoom) == kept && manager.HostedInternetCode().has_value();
            }));
        CHECK(SettleUntil([] { return MCMcoSeats::Waiting().size() == 1; }));
        CHECK(GlobalLog()->Room.LetsIn());
        const std::optional<MCMcoRoomSeen> mcoRoom = MCMcoRooms::Now().Seen().Room;
        REQUIRE(mcoRoom.has_value());
        CHECK_EQ(mcoRoom->RoomId, roomId);
        IsMPlayerGame = false;
    }
}

/// <summary>
/// Port-only (Redux HD; review WIP 15's MCO 9): an internet host whose only other players are MCO's is offered REMATCH on
/// its match's results, clicked as a player does: its room again, keeping its MCO room, KERENSKY waiting in it for LET IN.
/// With no Redux HD guest to take a rematch, the results offered none, and the host hosted afresh.
/// </summary>
TEST_CASE_ISOLATED("game: an internet host whose other players are MechCommander Online's is offered REMATCH on its "
                   "results, which keeps its MCO room")
{
    if (MCTestGame::Available())
    {
        RematchWithMcoRoom(true);
    }
}

/// <summary>Port-only (Redux HD): the same where its room isn't kept, as with an earlier version's player: hosted again.</summary>
TEST_CASE_ISOLATED("game: a room hosted again for its REMATCH keeps its MCO room")
{
    if (MCTestGame::Available())
    {
        RematchWithMcoRoom(false);
    }
}

namespace
{
    /// <summary>
    /// An internet host's room with KERENSKY let in, for the scope's time: his launcher's game, on this computer's own
    /// network, joined over MCO's relay by his helper's bridge. The session is locked, as a match's start leaves it.
    /// </summary>
    struct MCKerenskyLetIn
    {
        /// <summary>Made before the game's scope, so they are there while its game ends.</summary>
        MCStandIns StandIns{MCRelayed::Yes};
        /// <summary>The game's own, its network the two games' from KERENSKY's join on.</summary>
        MCTestContextScope Scope;
        std::string RoomId;
        std::shared_ptr<MCMultiPlayer> Host;
        std::unique_ptr<MCMcoBridge::MCGuest> Bridge;
        MCTestGuest::Guest Kerensky{"KERENSKY", MCMatchRule::Supported};

        MCKerenskyLetIn()
        {
            REQUIRE(MCTestGame::StartLogistics());
            MCMcoSeats::SetHostsOn(true);
            HostFrom(OpenWithRooms(StandIns.List, 4));
            RoomId = OwnMcoRoom(StandIns.Mco);
            REQUIRE(!RoomId.empty());
            StandIns.Mco.AddPlayer(RoomId, "KERENSKY", true);
            REQUIRE(SettleUntil([] { return MCMcoSeats::Waiting().size() == 1; }));
            Host = MultiPlayer();
            REQUIRE(Host != nullptr);
            GlobalLog()->Room.LetIn();
            REQUIRE(SettleUntil([] { return MCMcoRooms::Now().Seen().Match == MCMcoMatchStage::Playing; }));

            // The host's sockets stay on its internet game's network, KERENSKY's go on this computer's.
            auto split = std::make_unique<MCFakeSplitNet>(
                std::make_unique<MCSocketTransport>(),
                std::shared_ptr<MCNetTransport>(std::shared_ptr<void>(), &MCGameContext::Current().Net()));
            MCFakeSplitNet& net = Scope.Context().SetNet(std::move(split));
            auto bridge = MCMcoBridge::MCGuest::Start(StandIns.Relay->Dial(), "join-ticket", {});
            REQUIRE(bridge.has_value());
            Bridge = std::move(*bridge);
            Kerensky.SayItHas(MCMatchFeature::Supported & ~MCMatchFeature::FromMenus);
            Kerensky.NeverTakesOver();
            REQUIRE(Kerensky.Join(*Manager().DirectPlay, std::format("127.0.0.1:{}", Bridge->Port())));
            net.OpenOnInternet(true);
            REQUIRE(SettleUntil([&] { return Host->PlayerFeatures.contains(Kerensky.Id()); }));
            REQUIRE(Manager().LockSession());
        }

        MCKerenskyLetIn(const MCKerenskyLetIn&) = delete;
        MCKerenskyLetIn& operator=(const MCKerenskyLetIn&) = delete;

        ~MCKerenskyLetIn() { IsMPlayerGame = false; }

        MCSessionManager& Manager() const { return *Host->SessionManager; }
    };
}

/// <summary>
/// Port-only (Redux HD; the workspace's SPEC-coop.md, "After the mission"): an internet co-op host's NEXT MISSION with
/// KERENSKY let in: his launcher's game can't join a room hosted again, so the room goes on in the same session, he told
/// so (GoesOn) and still in it, MCO's match and its relay left open for him. Red before: the room was hosted again and
/// MCO's match closed, his game left on its results. Then he leaves the room, and MCO's match is over: VANESSA, waiting
/// in MCO's room, can be let in. Red before: no one could until a whole mission later.
/// </summary>
TEST_CASE_ISOLATED(
    "game: an internet co-op host's NEXT MISSION takes a MechCommander Online player let in along, in the "
    "same session, MCO's match kept open")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    const MCSwitchRestore restore;
    const MCTestGame::SaveGameCleanup saves;
    MCKerenskyLetIn game;
    MCSessionManager& manager = game.Manager();
    MCFakeMcoService::MCService& mco = game.StandIns.Mco;
    const std::shared_ptr<MCFidpSession> session = manager.CurrentSession();
    CHECK(MCMcoSeats::CameByRelay(game.Kerensky.Id()));
    CHECK(!MCMcoSeats::CameByRelay(manager.MyPlayerID));
    const size_t closed = mco.Closed().size();
    const size_t started = mco.Asked("create_session");

    // The mission over: NEXT MISSION tells his game the room goes on in the session, and waits for its room.
    PlayToRematch(game.Host, MCCoopNeeds);
    REQUIRE(SettleUntil([&] { return !game.Kerensky.RoomEnds().empty(); }));
    CHECK_EQ(game.Kerensky.RoomEnds().back(), std::to_underlying(MCRoomEnd::MCHow::GoesOn));
    CHECK(Mission()->State == MCMissionState::Results);
    game.Kerensky.SendSeatsInPlace(manager.MyPlayerID);
    REQUIRE(SettleUntil([] { return InRoom(); }));
    Settle();

    // The room again in the session, open to more, KERENSKY in it and MCO's match on.
    CHECK(manager.CurrentSession() == session);
    CHECK(!manager.SessionLocked());
    CHECK(manager.GetPlayer(game.Kerensky.Id()) != nullptr);
    CHECK(!game.Kerensky.Lost());
    // The host's leave hands this room on as any other's, the battle's end no longer ending the session with it.
    CHECK(manager.HandsOn);
    CHECK(manager.HostedInternetCode().has_value());
    CHECK_EQ(MCMcoRooms::Now().Seen().Match, MCMcoMatchStage::Playing);
    CHECK_EQ(mco.Closed().size(), closed);
    CHECK_EQ(mco.Asked("create_session"), started);

    // KERENSKY leaves, from MCO's room too: its match is over, and VANESSA can be let in. Not while the match is planned,
    // when nobody can be: MCO shows it In Progress still.
    mco.AddPlayer(game.RoomId, "VANESSA", true);
    Settle();
    CHECK(MCMcoSeats::Waiting().empty());
    game.Host->InLogistics = true;
    game.Kerensky.Leave();
    mco.Leave(game.RoomId, "KERENSKY");
    REQUIRE(SettleUntil([&] { return manager.GetPlayer(game.Kerensky.Id()) == nullptr; }));
    Settle();
    CHECK_EQ(MCMcoRooms::Now().Seen().Match, MCMcoMatchStage::Playing);
    CHECK_EQ(mco.Closed().size(), closed);
    game.Host->InLogistics = false;
    REQUIRE(SettleUntil([] { return MCMcoSeats::Waiting().size() == 1; }));
    CHECK_EQ(MCMcoSeats::Waiting().front().Name, std::string("VANESSA"));
    CHECK_EQ(MCMcoRooms::Now().Seen().Match, MCMcoMatchStage::None);
    CHECK_EQ(mco.Closed().size(), closed + 1);
    CHECK(GlobalLog()->Room.CanLetIn());
}

/// <summary>
/// Port-only (Redux HD; the same): a guest still on its results as the host stops waiting for it is shown the room again
/// as its own opens: its team and the mission, told while it had no room, were lost (red before), and its planning had no
/// drop slots. Then the host's LEAVE, KERENSKY its only guest, who can't take the room over: its goodbye over, its MCO
/// room is closed too. Red before: it stayed there, the host in it, in no other MCO room until the game was closed.
/// </summary>
TEST_CASE_ISOLATED(
    "game: a co-op guest late back from its results is shown the room again, and the host's LEAVE closes "
    "its MechCommander Online room too")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    const MCSwitchRestore restore;
    const MCTestGame::SaveGameCleanup saves;
    MCKerenskyLetIn game;
    PlayToRematch(game.Host, MCCoopNeeds);
    REQUIRE(SettleUntil([&] { return !game.Kerensky.RoomEnds().empty(); }));

    // The wait over, by the clock moved on: the room again without him.
    MCRoomEnd::SetClock([] { return std::chrono::steady_clock::now() + MCRoomEnd::ReturnWait; });
    REQUIRE(SettleUntil([] { return InRoom(); }));
    MCRoomEnd::SetClock(nullptr);
    Settle();
    const int32_t shown = game.Kerensky.SessionScreens();
    game.Kerensky.SendSeatsInPlace(game.Manager().MyPlayerID);
    CHECK(SettleUntil([&] { return game.Kerensky.SessionScreens() == shown + 1; }));

    // Once: his word that it's open again isn't late.
    game.Kerensky.SendSeatsInPlace(game.Manager().MyPlayerID);
    Settle();
    CHECK_EQ(game.Kerensky.SessionScreens(), shown + 1);

    // The host's LEAVE: KERENSKY told, and once the goodbye is over, the MCO room closed.
    const auto closed = [&] { return !std::ranges::contains(game.StandIns.Mco.RoomIds(), game.RoomId); };

    CHECK(!closed());
    RoomScreen()->PressLeave();
    REQUIRE(SettleUntil([] { return OnInternet(); }));
    CHECK(SettleUntil([&] { return !MCMcoRooms::Now().Seen().Room.has_value(); }));
    CHECK(SettleUntil(closed));
}

/// <summary>
/// Port-only (Redux HD; the same): with an earlier build's game from the menus in the room too, which doesn't follow in
/// the session, the host's NEXT MISSION hosts the room again for it, as before: KERENSKY isn't told the room goes on.
/// </summary>
TEST_CASE_ISOLATED("game: an internet co-op host's NEXT MISSION hosts the room again for an earlier build's guest, a "
                   "MechCommander Online player let in or not")
{
    constexpr uint32_t EarlierId = 77;

    if (!MCTestGame::Available())
    {
        return;
    }

    const MCSwitchRestore restore;
    const MCTestGame::SaveGameCleanup saves;
    MCKerenskyLetIn game;
    game.Manager().Players.push_back(std::make_shared<MCFidpPlayer>(EarlierId, DPNAME{"ANN", "ANN"}, 0));
    PlayToRematch(game.Host, MCCoopNeeds);
    REQUIRE(SettleUntil([&] { return !game.Kerensky.RoomEnds().empty(); }));
    CHECK_EQ(game.Kerensky.RoomEnds().front(), std::to_underlying(MCRoomEnd::MCHow::Rematch));
}

/// <summary>
/// Port-only (hotfix 0.8.1; you: "So B. Then the room has a chance to change and re invite"): a game MCO's relay
/// carried that the host refuses at the door (its game can't play a row the host chose) is told why in the MCO room
/// where its player waits, from the host's seat there: each row by its MATCH OPTIONS name, and the game that plays them,
/// Redux HD for base Redux's (no join card), a newer Redux HD for a Redux HD game's.
/// </summary>
TEST_CASE_ISOLATED("game: a game MechCommander Online's relay carried, refused at the door, is told why in MCO's room")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    const MCSwitchRestore restore;
    MCStandIns standIns;
    REQUIRE(MCTestGame::StartLogistics());
    MCMcoSeats::SetHostsOn(true);
    MCGamesScreen& screen = OpenWithRooms(standIns.List, 4);
    screen.SetPlayerName("Hawkeye");
    const std::string player = screen.PlayerName();
    HostFrom(screen);
    const std::string roomId = OwnMcoRoom(standIns.Mco);
    REQUIRE(!roomId.empty());
    REQUIRE(MultiPlayer() != nullptr);
    MCMultiPlayer& game = *MultiPlayer();
    game.MatchOptions = MCMatchOptions{.Weather = MCWeatherKind::Snow, .TimeOfDay = MCTimeOfDay::Night};
    const auto saidInMco = [&](std::string_view text)
    {
        return std::ranges::any_of(
            standIns.Mco.MessagesIn(roomId), [&](const Json& line)
            { return line.value("username", "") == player && line.value("message", "") == text; });
    };

    // Prashant's base Redux: both rows.
    game.SayRefusedInMco("Prashant", {});
    CHECK(SettleUntil(
        [&] { return saidInMco("Prashant can't join: this match's WEATHER and TIME OF DAY need Redux HD."); }));

    // Ann's Redux HD without the weather: the one row, a newer Redux HD.
    game.SayRefusedInMco("Ann", MCJoinCard(MCMatchRule::Supported & ~MCMatchRule::WeatherRules));
    CHECK(SettleUntil([&] { return saidInMco("Ann can't join: this match's WEATHER needs a newer Redux HD."); }));

    // Nothing refused, nothing said.
    const size_t said = standIns.Mco.MessagesIn(roomId).size();
    game.SayRefusedInMco("Cal", MCJoinCard(MCMatchRule::Supported));
    Settle();
    CHECK_EQ(standIns.Mco.MessagesIn(roomId).size(), said);
}

namespace
{
    /// <summary>The question about an MCO player's request for the room, as it stands open; null with none.</summary>
    std::shared_ptr<MCQuestionWindow> HostQuestion()
    {
        return MCRemadeTest::OnTop<MCQuestionWindow>();
    }

    /// <summary>Whether INTERNET's room view lists <paramref name="name"/> as its host.</summary>
    bool HostedBy(MCGamesScreen& screen, std::string_view name)
    {
        const std::string host = std::format("{} | HOST", name);
        return screen.Seen().InRoom && std::ranges::any_of(screen.Seen().RoomPlayers, [&](const std::string& row)
                                                           { return row.starts_with(host); });
    }
}

/// <summary>
/// SPEC-mco-hosting.md's "When an MCO player asks to host": the host of an internet game on MCO too is asked while its
/// room waits, "KERENSKY asks to host the room.", DECLINE and ACCEPT. Escape declines: MCO rejects it, the room stays the
/// game's. ACCEPT ends the game on our side: INTERNET shows KERENSKY's room with the host in it, saying "KERENSKY is now
/// the host.".
/// </summary>
TEST_CASE_ISOLATED("game: an MCO player's request to host is put to the internet game's host: Escape declines, ACCEPT "
                   "hands the room on and INTERNET shows it under its new host")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    const MCSwitchRestore restore;
    MCStandIns standIns;
    REQUIRE(MCTestGame::StartLogistics());
    MCMcoSeats::SetHostsOn(true);
    MCGamesScreen& screen = OpenWithRooms(standIns.List, 4);
    screen.SetPlayerName("Hawkeye");
    HostFrom(screen);
    const std::string roomId = OwnMcoRoom(standIns.Mco);
    REQUIRE(!roomId.empty());
    standIns.Mco.AddPlayer(roomId, "KERENSKY", false);
    REQUIRE(SettleUntil([] { return MCMcoSeats::Waiting().size() == 1; }));
    CHECK(HostQuestion() == nullptr);

    standIns.Mco.AskForHost(roomId, "KERENSKY");
    REQUIRE(SettleUntil([] { return HostQuestion() != nullptr; }));
    CHECK_EQ(MCRemadeTest::Words(*HostQuestion(), "heading"), std::string("KERENSKY asks to host the room."));
    CHECK_EQ(MCRemadeTest::Words(*HostQuestion(), "yes"), std::string("Accept"));
    CHECK_EQ(MCRemadeTest::Words(*HostQuestion(), "no"), std::string("Decline"));
    Shot("mco internet 15 host request");

    // Escape: DECLINE's. MCO rejects it, and the room stays the game's.
    MCScreenInput::RealKey(SDL_SCANCODE_ESCAPE);
    REQUIRE(SettleUntil(
        [&]
        {
            const auto ask = standIns.Mco.HostAskOf(roomId);
            return ask.has_value() && ask->Status == MCMcoApi::HostRequestRejected;
        }));
    Settle();
    CHECK(HostQuestion() == nullptr);
    CHECK(InRoom());
    CHECK_EQ(standIns.Mco.HostNameOf(roomId), std::string("Hawkeye"));

    // Asked again; gone unanswered as KERENSKY stops asking.
    standIns.Mco.AskForHost(roomId, "KERENSKY");
    REQUIRE(SettleUntil([] { return HostQuestion() != nullptr; }));
    standIns.Mco.DropHostAsk(roomId);
    REQUIRE(SettleUntil([] { return HostQuestion() == nullptr; }));
    CHECK(InRoom());

    // ACCEPT: the game ends on our side, and INTERNET shows KERENSKY's room with the player in it.
    standIns.Mco.AskForHost(roomId, "KERENSKY");
    REQUIRE(SettleUntil([] { return HostQuestion() != nullptr; }));
    REQUIRE(MCRemadeTest::Press(*HostQuestion(), "yes"));
    REQUIRE(SettleUntil([] { return !MCTestGuest::InSession() && OnInternet(); }));
    REQUIRE(SettleUntil([] { return DialogText() == "KERENSKY is now the host."; }));
    CHECK_EQ(standIns.Mco.HostNameOf(roomId), std::string("KERENSKY"));
    CHECK(standIns.Mco.SeatOf(roomId, "Hawkeye").has_value());
    MCGamesScreen& internet = Internet();
    REQUIRE(SettleUntil([&] { return HostedBy(internet, "KERENSKY"); }));
    const MCMcoSeen seen = MCMcoRooms::Now().Seen();
    REQUIRE(seen.Room.has_value());
    CHECK_EQ(seen.Room->RoomId, roomId);
    CHECK(!seen.Room->Hosting);
    CHECK(!seen.HandedOn.has_value());
    Shot("mco internet 16 handed on");
    PressDialogOk();
}

/// <summary>
/// SPEC-mco-hosting.md's "Handing the room to an MCO player and back", a guest's side: BOB's internet game is an MCO room
/// too, this game's quiet seat in it. BOB hands the room to CLANNER: his word (McoHandedOn, then the room's end, ToMco)
/// takes this game to INTERNET, which shows CLANNER's room with this game's seat kept in it, saying "BOB handed the room
/// to CLANNER.".
/// </summary>
TEST_CASE_ISOLATED("game: an internet guest whose host hands its room to an MCO player lands in that room on INTERNET, "
                   "its seat kept, saying so")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    constexpr std::string_view Port = "29801";
    const std::string bobsRoom(MCMcoApi::ClientIdDigits, '4');
    const MCSwitchRestore restore;
    MCStandIns standIns;
    MCInternetSpots::LinksOnLoopback();
    standIns.Mco.AddRoom(MCFakeMcoService::OthersRoom(bobsRoom, "Steel Rain"));
    standIns.Mco.AddPlayer(bobsRoom, "BOB", true, true);
    standIns.Mco.AddPlayer(bobsRoom, "CLANNER", true);
    REQUIRE(MCTestGame::StartLogistics());
    MCMcoSeats::SetHostsOn(true);
    MCTestGuest::OpenLan();

    // BOB's room, joined; his build Redux HD's, with the hand-over.
    MCTestGuest::Host bob;
    REQUIRE(bob.Open(Port, "BOB", "BOB'S GAME"));
    MCTestGuest::JoinFromLan(Port, "ANN");
    MCSessionManager& manager = *MultiPlayer()->SessionManager;
    MCMPPlayerRulesMessage rules{};
    rules.Header = PlainHeader(MCMPMessageType::PlayerRules);
    rules.Value = static_cast<int32_t>(MCMatchRule::Supported);
    rules.Features = MCMatchFeature::Supported;
    bob.SendTo(manager.MyPlayerID, rules);
    bob.SendNumbers(manager.MyPlayerID, {bob.Id(), manager.MyPlayerID});
    REQUIRE(SettleUntil([&] { return !MultiPlayer()->PlayerFeatures.empty() && manager.ServerID == bob.Id(); }));

    // The room's internet game: Bob's, joined. His word of its MCO room: this game sits in it quietly.
    MCInternetSpots::MCBobsGame bobsGame;
    REQUIRE(manager.BeginInternet(false, MCFakeGames::GameCode, false));
    REQUIRE(SettleUntil(
        [&]
        {
            static_cast<void>(bobsGame.Game->Update());
            return manager.Internet != nullptr && manager.Internet->Update() == MCInternetGame::Stage::Ready;
        }));
    bob.SendTo(manager.MyPlayerID,
               MCMcoSeats::RoomMessage({.RoomId = bobsRoom, .Name = "Steel Rain", .Password = {}, .MaxPlayers = 6}));
    REQUIRE(SettleUntil([&] { return standIns.Mco.SeatOf(bobsRoom, "ANN").has_value(); }));
    CHECK(MCMcoRooms::Now().Seen().Seated);

    // BOB hands it to CLANNER: his word, then the room's end.
    standIns.Mco.MoveHost(bobsRoom, "CLANNER");
    bob.SendTo(manager.MyPlayerID, MCMcoSeats::HandedOnMessage({.RoomId = bobsRoom, .Host = "CLANNER"}));
    bob.SendRoomEnds(manager.MyPlayerID, std::to_underlying(MCRoomEnd::MCHow::ToMco));
    REQUIRE(SettleUntil([] { return !MCTestGuest::InSession() && OnInternet(); }));
    REQUIRE(SettleUntil([] { return DialogText() == "BOB handed the room to CLANNER."; }));

    // The seat kept, an ordinary one: INTERNET shows CLANNER's room with this game in it.
    MCGamesScreen& internet = Internet();
    REQUIRE(SettleUntil([&] { return HostedBy(internet, "CLANNER"); }));
    CHECK_EQ(internet.Seen().RoomName, std::string("Steel Rain"));
    CHECK(standIns.Mco.SeatOf(bobsRoom, "ANN").has_value());
    CHECK(!MCMcoRooms::Now().Seen().Seated);
    PressDialogOk();
    bob.Close();
}

namespace
{
    /// <summary>
    /// Port-only (Redux HD; SPEC-mco-hosting.md's "Our network in an MCO host's battles"): an MCO session as MCO's
    /// launcher names it to the host's game, its key on our games service, and the session in full.
    /// </summary>
    constexpr std::string_view LauncherSession = "MCO 0123456789AB";
    constexpr std::string_view SessionKey = "0123456789ab";
    constexpr std::string_view SessionHex = "0123456789abcdef0123456789abcdef";
    /// <summary>How long MCO's helper's search for the host's game, and a game's connection on its port, may take.</summary>
    constexpr int HelperWaitMs = 5000;
    constexpr int ConnectMs = 2000;
    /// <summary>A Redux HD room of MCO's own client's, and how long a game looks for its battle on our service.</summary>
    const std::string FieldBaseId(MCMcoApi::ClientIdDigits, '4');
    constexpr std::string_view HdRoomBuild = "hd-0.9.0.2891";
    constexpr auto OursWait = std::chrono::milliseconds(1500);

    /// <summary>Whether the stand-in games service was asked for <paramref name="start"/> with <paramref name="part"/>.</summary>
    bool Asked(MCFakeGames::MCFakeGamesService& games, std::string_view start, std::string_view part)
    {
        return std::ranges::any_of(games.PathsSeen(), [&](const std::string& path)
                                   { return path.starts_with(start) && path.contains(part); });
    }
}

/// <summary>
/// Port-only (Redux HD; SPEC-mco-hosting.md's "Our network in an MCO host's battles"): MCO's launcher's game hosting a
/// session's battle hosts it on our games service too, unlisted and keyed by the session, and keeps the launcher's port
/// on this computer for MCO's players: MCO's helper finds the game there, and a game connects there. The battle's end
/// closes the game.
/// </summary>
TEST_CASE_ISOLATED("game: MCO's launcher's game hosts its battle on our games service too, keyed by its session, its "
                   "port on this computer kept for MCO's players")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    MCServiceScript::ListScript list;
    MCFakeGames::MCFakeGamesService games;
    const MCInternetSpots::MCServicesScope scope{list, games};
    MCInternetSpots::LinksOnLoopback();
    const uint16_t port = MCMcoBridge::FreeGamePort();
    REQUIRE(port != 0);
    REQUIRE(MCTestGame::StartLobby(std::format("-host {} -session \"{}\" -player CLANNER", port, LauncherSession)));
    REQUIRE(SettleUntil([] { return MCTestGuest::InSession(); }));
    MCSessionManager& manager = *MultiPlayer()->SessionManager;
    CHECK(manager.HostsMcoBattle());
    CHECK_EQ(manager.HostedInternetCode(), std::optional<std::string>(std::string(MCFakeGames::GameCode)));
    CHECK(Asked(games, "/host?", std::format("&mco={}", SessionKey)));
    CHECK(Asked(games, "/host?", std::format("&mcoPort={}", port)));

    // MCO's helper finds the game on the launcher's port, and MCO's player's game connects there.
    std::atomic<int32_t> found = -1;
    const std::atomic<bool> going = false;
    std::jthread helper([&] { found = MCMcoBridge::WaitForHostGame(port, HelperWaitMs, going) ? 1 : 0; });
    REQUIRE(SettleUntil([&] { return found >= 0; }));
    CHECK_EQ(found.load(), 1);
    MCSocketTransport sockets;
    const MCSocket::Handle player = sockets.ConnectTcp(MCSocket::Address{MCSocket::LoopbackIp, port}, ConnectMs);
    REQUIRE(player != MCSocket::InvalidHandle);
    CHECK(SettleUntil([&] { return manager.McoLoopback != nullptr && manager.McoLoopback->Connections() == 1; }));
    sockets.Close(player);

    // The battle's end closes the game, as a launcher's does.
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
    CHECK(!MCTestGuest::InSession());
}

/// <summary>
/// Port-only (Redux HD; SPEC-mco-hosting.md's "Our network in an MCO host's battles"): a Redux HD player's game in a
/// Redux HD room of MCO's, its host's START heard, looks for the battle on our games service by its session and joins it
/// there by its code, at the port MCO's launcher gave the host's game; a link that doesn't open in time (the stand-in
/// has no relays) leaves it to MCO's relay, which takes the game into the match as before.
/// </summary>
TEST_CASE_ISOLATED("game: a START in a Redux HD MechCommander Online room looks for the battle on our games service by "
                   "its session and joins it there, else through MCO's relay")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    MCServiceScript::ListScript list;
    MCFakeGames::MCFakeGamesService games;
    const MCInternetSpots::MCServicesScope scope{list, games};
    MCInternetSpots::LinksOnLoopback();
    MCFakeMcoService::MCService mco;
    ThreeRooms(mco);
    MCFakeMcoService::MCService::MCRoom field = MCFakeMcoService::OthersRoom(FieldBaseId, "Clan Field Base");
    field.Engine = std::string(MCMcoApi::ReduxHdEngine);
    field.Build = std::string(HdRoomBuild);
    mco.AddRoom(std::move(field));
    mco.AddPlayer(FieldBaseId, "GUS", true, true);
    MCFakeMcoRelay::MCRelay relay;
    REQUIRE(relay.Port() != 0);
    MCMcoSetup setup = RelaySetup(mco, relay);
    setup.OursWait = OursWait;
    const MCMcoScope mcoScope(std::move(setup));
    REQUIRE(MCTestGame::StartLogistics());
    MCGamesScreen& screen = OpenWithRooms(list, 5);
    screen.SetPlayerName("Hawkeye");
    PickNamed(screen, "Clan Field Base");
    screen.PressJoin();
    REQUIRE(SettleUntil([&] { return screen.Seen().InRoom; }));

    // GUS's game hosts the battle on our games service under its session, at its launcher's port (not the game's own),
    // and on its port for MCO's relay.
    constexpr uint16_t LauncherPort = 29811;
    MCInternetSpots::MCBobsGame ours(SessionKey, LauncherPort);
    MCBobsGame bobs(relay);
    mco.StartMatch(FieldBaseId, SessionHex);

    // The battle found by its session and joined by its code; its link never opening, the game goes through the relay
    // into the match's session screen.
    std::string joinedAt;
    REQUIRE(SettleUntil(
        [&]
        {
            joinedAt = MultiPlayer()->SessionManager->TcpAddress();
            return Asked(games, std::format("/join/{}?", MCFakeGames::GameCode), "");
        }));
    CHECK_EQ(joinedAt, std::format("{}:{}", MCFakeGames::GameCode, LauncherPort));
    CHECK(Asked(games, std::format("/mco/{}", SessionKey), ""));
    REQUIRE(SettleUntil([] { return InRoom(); }));
    CHECK_EQ(MCMcoRooms::Now().Seen().Match, MCMcoMatchStage::Playing);
    CHECK_EQ(bobs.Game.Joined().size(), size_t{1});
    CHECK(MultiPlayer()->SessionManager->Internet == nullptr);
    CHECK(MultiPlayer()->SessionManager->McoMatch);
}

/// <summary>
/// Port-only (Redux HD; SPEC-mco-hosting.md's "Our network in an MCO host's battles"): the code a launcher's host shows
/// ("Friends can join with code K7QF."), typed on INTERNET: the host's game is looked for at the port MCO's launcher gave
/// it, which the service says as the guest joins. Red before (a player's report, 23 Dec): it was looked for at the game's
/// own port, where that host never listens, so the code let nobody in.
/// </summary>
TEST_CASE_ISOLATED("game: a launcher's host's code typed on INTERNET looks for its game at the launcher's port")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    MCServiceScript::ListScript list;
    MCFakeGames::MCFakeGamesService games;
    const MCInternetSpots::MCServicesScope scope{list, games};
    MCInternetSpots::LinksOnLoopback();
    REQUIRE(MCTestGame::StartLogistics());
    MCGamesScreen& screen = OpenInternet();
    constexpr uint16_t LauncherPort = 28807;
    MCInternetSpots::MCBobsGame bob(SessionKey, LauncherPort, false);
    screen.SetPlayerName("Hawkeye");
    screen.SetCode(std::string(MCFakeGames::GameCode));
    Settle();
    REQUIRE(screen.Seen().CanJoin);
    screen.PressJoin();
    CHECK(SettleUntil([&] { return bob.Reached(); }));
    CHECK(bob.Searches > 0);
    // Its match is MCO's, as a guest's from the room is: its end goes back to INTERNET.
    CHECK(MCRoomEnd::GamesOf() == MCRoomEnd::MCGames::Mco);
    PressDialogCancel();
    CHECK(MultiPlayer()->SessionManager->Internet == nullptr);
}

namespace
{
    /// <summary>The room's host's card in MCO's room on INTERNET, while it offers REQUEST HOST; none otherwise.</summary>
    Rml::Element* AskableHostCard(MCGamesScreen& screen)
    {
        Rml::Element* players = MCTestGuest::ElementOf(screen, "room-players");
        return players != nullptr ? players->QuerySelector(".list-row.askable") : nullptr;
    }

    /// <summary>The hint line's left (what the mouse does with what it points at), with the mouse on the room's first card.</summary>
    std::string HintOnFirstCard(MCGamesScreen& screen)
    {
        Rml::Element* players = MCTestGuest::ElementOf(screen, "room-players");
        Rml::Element* card = players != nullptr ? players->QuerySelector(".list-row") : nullptr;

        if (card == nullptr || !screen.Document().has_value())
        {
            return {};
        }

        SDL_Window& window = MCInput::Display()->Window();
        const float density = std::max(SDL_GetWindowPixelDensity(&window), 1.0f);
        const Rml::Vector2f at = card->GetAbsoluteOffset(Rml::BoxArea::Border) + card->GetBox().GetSize() / 2.0f;
        SDL_Event motion{};
        motion.type = SDL_EVENT_MOUSE_MOTION;
        motion.motion.windowID = SDL_GetWindowID(&window);
        motion.motion.x = at.x / density;
        motion.motion.y = at.y / density;
        MCInput::HandleEvent(motion);
        Settle();
        const Rml::Element* hints = screen.Document()->get().QuerySelector(".hints .mouse-hints");
        return hints != nullptr ? hints->GetInnerRML() : std::string();
    }
}

/// <summary>
/// SPEC-mco-hosting.md's "Getting it back": REQUEST HOST on the host's card in an MCO room, by its right-click: "You
/// asked BOB for the room."; BOB rejects it: "BOB rejected your host request.", MCO's wait counted on the card. Asked
/// again once it's over (ENTER with the card's keys), BOB accepts: the game hosts the room as an internet game named as
/// it, its MCO room that room as it was (none hosted anew), which the game's room on the service names.
/// </summary>
TEST_CASE_ISOLATED("game: REQUEST HOST on an MCO room's host's card: asked, rejected with MCO's wait on the card, then "
                   "accepted: the game hosts the room as an internet game, its MCO room that one")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    const MCSwitchRestore restore;
    MCStandIns standIns;
    standIns.Mco.HostCooldownSeconds = 2;
    REQUIRE(MCTestGame::StartLogistics());
    MCMcoSeats::SetHostsOn(true);
    MCGamesScreen& screen = OpenWithRooms(standIns.List, 4);
    screen.SetPlayerName("Hawkeye");
    PickNamed(screen, "Solaris Night");
    screen.PressJoin();
    REQUIRE(SettleUntil([&] { return screen.Seen().InRoom; }));
    REQUIRE(SettleUntil([&] { return AskableHostCard(screen) != nullptr; }));
    CHECK_EQ(screen.Seen().HostCardAsk, std::string(MCGamesScreen::RequestHostWord));
    CHECK_EQ(AskableHostCard(screen)->GetAttribute<Rml::String>("data-hint-right", ""), std::string("Request host"));
    const size_t registered = standIns.Mco.Asked("register_peer");

    // A left click asks nothing; the right-click asks.
    MCTestGuest::RealClickOn(*AskableHostCard(screen));
    Settle();
    CHECK_EQ(standIns.Mco.Asked("request_room_host"), size_t{0});
    MCTestGuest::RealClickOn(*AskableHostCard(screen), SDL_BUTTON_RIGHT);
    REQUIRE(SettleUntil([&] { return Has(screen.Seen().RoomChat, "You asked BOB for the room."); }));
    CHECK(screen.Seen().HostCardAsk.empty());
    CHECK(AskableHostCard(screen) == nullptr);
    CHECK_EQ(standIns.Mco.Asked("request_room_host"), size_t{1});
    Shot("mco internet 17 host requested");

    // Rejected: said, and MCO's wait counted on the card.
    standIns.Mco.AnswerHostAsk(SolarisId, false);
    REQUIRE(SettleUntil([&] { return Has(screen.Seen().RoomChat, "BOB rejected your host request."); }));
    REQUIRE(SettleUntil([&] { return screen.Seen().HostCardAsk.starts_with("Request host in 0:0"); }));
    CHECK(AskableHostCard(screen) == nullptr);
    CHECK(HintOnFirstCard(screen).contains("Request host in 0:0"));
    Shot("mco internet 18 host request rejected");

    // The wait over, ENTER with the card's keys asks again (the hint line says so); BOB accepts.
    REQUIRE(SettleUntil([&] { return AskableHostCard(screen) != nullptr; }));
    AskableHostCard(screen)->Focus(true);
    Settle();
    REQUIRE(!screen.Keys.empty());
    CHECK_EQ(screen.Keys.front().Does, std::string("Request host"));
    MCScreenInput::RealKey(SDL_SCANCODE_RETURN);
    REQUIRE(SettleUntil([&] { return standIns.Mco.Asked("request_room_host") == 2; }));
    REQUIRE(SettleUntil(
        [&]
        {
            const auto ask = standIns.Mco.HostAskOf(SolarisId);
            return ask.has_value() && ask->Status == MCMcoApi::HostRequestPending;
        }));
    standIns.Mco.AnswerHostAsk(SolarisId, true);

    // The game hosts the room: an internet game named as it, its MCO room the same one.
    REQUIRE(SettleUntil([] { return MCTestGuest::InSession() && MultiPlayer()->SessionManager->IsHost; }));
    REQUIRE(SettleUntil(
        []
        {
            const MCMcoSeen seen = MCMcoRooms::Now().Seen();
            return seen.Room.has_value() && seen.Room->Both;
        }));
    const MCMcoSeen seen = MCMcoRooms::Now().Seen();
    CHECK_EQ(seen.Room->RoomId, SolarisId);
    CHECK(seen.Room->Hosting);
    CHECK(!seen.Reclaim.has_value());
    CHECK_EQ(standIns.Mco.HostNameOf(SolarisId), std::string("Hawkeye"));
    CHECK_EQ(standIns.Mco.Asked("register_peer"), registered);
    REQUIRE(SettleUntil(
        [&]
        {
            const std::optional<Json> room = standIns.Games.Room();
            return room.has_value() && room->value("mco", "") == SolarisId;
        }));
    CHECK_EQ(standIns.Games.Room()->at("name"), "Solaris Night");
    CHECK_EQ(standIns.Games.Room()->at("public"), true);
    REQUIRE(SettleUntil([] { return InRoom(); }));
    Shot("mco internet 19 room taken back");
}

/// <summary>
/// SPEC-mco-hosting.md's "Getting it back": a Redux HD player in an MCO room that the service's list shows is an internet
/// game's room (its MCO room id paired with the listed public game's code) moves into that game once the room's host
/// changes (the room taken back), joined by its code as JOIN GAME joins (its links, relays only as a listed game's, don't
/// open on the stand-in, which has none). A game paired with the room before the change (a hand-over's ended game, listed
/// a moment longer, or one claiming the room ahead) is never followed, nor a room another game (an unlisted or private
/// one, its pair without a code) claims too.
/// </summary>
TEST_CASE_ISOLATED("game: a player in an MCO room the service's list shows is an internet game's moves into that game "
                   "once its host changes")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    const MCSwitchRestore restore;
    MCStandIns standIns;
    MCInternetSpots::LinksOnLoopback();
    REQUIRE(MCTestGame::StartLogistics());
    MCGamesScreen& screen = OpenWithRooms(standIns.List, 4);
    screen.SetPlayerName("Hawkeye");
    PickNamed(screen, "Solaris Night");
    screen.PressJoin();
    REQUIRE(SettleUntil([&] { return screen.Seen().InRoom; }));
    MCInternetSpots::MCBobsGame bobs;

    // The list: an internet game "Solaris Night" carries that MCO room while its host is BOB, as when shown: it stays.
    // With claimedToo, an unlisted game of the same name claims the room as well (its pair has no code); with full, the
    // game has no place left.
    const auto listing = [](std::string_view code, bool claimedToo = false, bool full = false)
    {
        const std::vector<std::string> players = full ? std::vector<std::string>{"CLANNER", "BOB", "ANN", "SHINOBI"}
                                                      : std::vector<std::string>{"CLANNER", "BOB"};
        Json listed = MCInternetSpots::Listing(
            Json::array({MCServiceScript::ListedGame(code, "Solaris Night", players, full ? 4 : 6, nullptr,
                                                     MCInternetSpots::Version)}),
            3, 0);
        listed["mcoRooms"] = Json::array({Json{{"id", SolarisId}, {"name", "Solaris Night"}, {"code", code}}});

        if (claimedToo)
        {
            listed["mcoRooms"].push_back(Json{{"id", SolarisId}, {"name", "Solaris Night"}});
        }

        return listed;
    };

    const auto joinAsked = [&](std::string_view code)
    {
        return std::ranges::any_of(standIns.Games.PathsSeen(), [&](const std::string& path)
                                   { return path.starts_with(std::format("/join/{}?", code)); });
    };

    const auto hold = []
    {
        const std::chrono::steady_clock::time_point from = std::chrono::steady_clock::now();
        return SettleUntil([&] { return std::chrono::steady_clock::now() - from >= PollMost * PollsHeld; });
    };

    standIns.List.Send(listing(EarlyCode));
    REQUIRE(hold());
    CHECK(!joinAsked(EarlyCode));
    CHECK(screen.Seen().InRoom);

    // CLANNER takes the room: the game paired before is still not followed, nor CLANNER's while another game claims the
    // room too; listed alone, it is joined.
    standIns.Mco.MoveHost(SolarisId, "CLANNER");
    REQUIRE(hold());
    CHECK(!joinAsked(EarlyCode));
    standIns.List.Send(listing(MCFakeGames::GameCode, true));
    REQUIRE(hold());
    CHECK(!joinAsked(MCFakeGames::GameCode));
    // Alone but full: not yet; a place open, joined.
    standIns.List.Send(listing(MCFakeGames::GameCode, false, true));
    REQUIRE(hold());
    CHECK(!joinAsked(MCFakeGames::GameCode));
    standIns.List.Send(listing(MCFakeGames::GameCode));
    REQUIRE(SettleUntil([&] { return joinAsked(MCFakeGames::GameCode); }));
    CHECK(!joinAsked(EarlyCode));
}

/// <summary>
/// Port-only (Redux HD): a game hosted from INTERNET whose player name is another's in MCO says so in its own chat, once,
/// however often it's asked for again.
/// </summary>
TEST_CASE_ISOLATED(
    "game: an internet game's host whose name is taken in MechCommander Online is told in its room's chat")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    const MCSwitchRestore restore;
    MCStandIns standIns;
    REQUIRE(MCTestGame::StartLogistics());
    MCMcoSeats::SetHostsOn(true);
    SaveUserName("ANN");
    MCGamesScreen& screen = OpenWithRooms(standIns.List, 4);
    standIns.Mco.TakeName("FALCON");
    screen.SetPlayerName("FALCON");
    HostFrom(screen);
    constexpr std::string_view Said =
        "Your player name is taken in MechCommander Online, so this room isn't listed there. Leave and type another.";
    REQUIRE(SettleUntil([&] { return ChatLinesWith(Said) == 1; }));
    Shot("mco internet host's name taken");
    const size_t asked = standIns.Mco.Asked("register_peer");
    MCMcoSeats::RehostDueForTests();
    REQUIRE(SettleUntil([&] { return standIns.Mco.Asked("register_peer") > asked; }));
    Settle();
    CHECK_EQ(ChatLinesWith(Said), size_t{1});

    // As it says: LEAVE, another name, and hosted again: the room is there, the last one's refusal not said of it.
    RoomScreen()->PressLeave();
    REQUIRE(SettleUntil([] { return OnInternet(); }));
    screen.SetPlayerName("HAWK");
    HostFrom(screen);
    REQUIRE(!OwnMcoRoom(standIns.Mco).empty());
    Settle();
    CHECK_EQ(ChatLinesWith(Said), size_t{0});
}

/// <summary>
/// Port fix (Redux HD): a kept guest's name MCO now refuses, and the name box emptied and left: MCO isn't asked again and
/// again under the name kept. Red before: a request each time it answered.
/// </summary>
TEST_CASE_ISOLATED(
    "game: INTERNET with no player name typed doesn't keep asking MechCommander Online under a refused one")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    MCStandIns standIns;
    REQUIRE(MCTestGame::StartLogistics());
    SaveUserName("FALCON");
    OpenWithRooms(standIns.List, 4).Back();
    REQUIRE(SettleUntil([] { return !OnInternet(); }));
    standIns.Mco.TakeName("FALCON");
    MCGamesScreen& screen = OpenInternet();
    standIns.List.Send(BobsListing());
    REQUIRE(SettleUntil([] { return !DialogText().empty(); }));
    screen.SetPlayerName("");
    MCRmlDialogs::Dialog()->PressMain();
    REQUIRE(SettleUntil([] { return DialogText().empty(); }));
    Rml::Element* code = MCTestGuest::ElementOf(screen, "code");
    REQUIRE(code != nullptr);
    MCTestGuest::RealClickOn(*code);
    const size_t asked = standIns.Mco.Asked("register_peer");

    for (int32_t i = 0; i < 5; i++)
    {
        Settle();
    }

    CHECK_EQ(standIns.Mco.Asked("register_peer"), asked);
}
