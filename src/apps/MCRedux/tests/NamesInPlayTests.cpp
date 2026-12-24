#include "stdafx.h"
#include "MCMenusPictures.h"
#include "MCRefusedNames.h"
#include "MCTest.h"
#include "MCTestGuest.h"
#include "RemadeScreens.h"
#include "ScreenInput.h"
#include "TestGame.h"
#include "gui/MCGuiStartup.h"
#include "linkup/MCFidpPlayer.h"
#include "linkup/MCFidpSession.h"
#include "linkup/MCSessionManager.h"
#include "logistics/MCChatView.h"
#include "logistics/MCGamesScreen.h"
#include "logistics/MCLogChat.h"
#include "logistics/MCQuestionWindow.h"
#include "logistics/MCRegistrySettings.h"
#include "logistics/MCRoomClassic.h"
#include "logistics/MCRoomScreen.h"
#include "main/MCGamePaths.h"
#include "main/MCGameStrings.h"
#include "main/MCLogistics.h"
#include "main/MCMissionGlobals.h"
#include "mission/MCMissionEnd.h"
#include "mission/MCMissionResults.h"
#include "mission/MCScenario.h"
#include "network/MCGameDataHash.h"
#include "network/MCMatchFeatures.h"
#include "network/MCMcoApi.h"
#include "network/MCMPGameConfiguration.h"
#include "network/MCMultiPlayer.h"
#include "network/MCMultiPlayerHandlers.h"
#include "network/MCNameFilter.h"
#include "network/MCRoomEnd.h"
#include "object/MCMover.h"
#include "platform/MCFileSystem.h"
#include "ui/MCMenusStyle.h"
#include "ui/MCRmlDialog.h"

#include <algorithm>
#include <array>
#include <filesystem>
#include <format>
#include <memory>
#include <ranges>
#include <string>
#include <string_view>
#include <vector>

// Port-only (Redux HD): offensive names in play (network/MCNameFilter.h): another game's (the tests' players, standing
// for an earlier version's or a changed game's) in this game's room, battle and results as its host and as its guest,
// a launcher's words, and one typed on the games screens. MechCommander Online's are McoInternetTests.cpp's and
// McoRoomsTests.cpp's, co-op's CoopRoomTests.cpp's and MainMenuTests.cpp's.

using MCRefusedNames::Holding;
using MCRefusedNames::Holds;
using MCTestGuest::DialogText;
using MCTestGuest::Guest;
using MCTestGuest::Host;
using MCTestGuest::InSession;
using MCTestGuest::OnScreen;
using MCTestGuest::Settle;
using MCTestGuest::SettleUntil;

namespace
{
    constexpr std::string_view HostsRoomPort = "29931";
    constexpr std::string_view BattlePort = "29933";
    constexpr std::string_view GuestsRoomPort = "29935";
    constexpr std::string_view LauncherHostPort = "29937";
    constexpr std::string_view LauncherGuestPort = "29939";
    constexpr std::string_view TypedPort = "29941";
    constexpr std::string_view HandedOnPort = "29947";
    constexpr int32_t RoomPlaces = 6;
    /// <summary>A match map the install has.</summary>
    constexpr std::string_view Map = "ARENA";
    /// <summary>What the dialog says of a name typed.</summary>
    constexpr std::string_view PlayerRefused = "That player name isn't allowed.";
    constexpr std::string_view GameRefused = "That game name isn't allowed.";
    /// <summary>The game's "%s has left the game.", as an earlier build's game sends it: its player's line, unmarked.</summary>
    constexpr uint32_t LeftString = 0x382;
    constexpr int LeftLength = 0xfe;

    /// <summary>The window the pictures are drawn at, as a player's.</summary>
    constexpr MCMenusPictures::MCWindowSize ShotWindow{1920, 1080};
    constexpr std::array<MCInterfaceStyle, 2> Looks = {MCInterfaceStyle::Classic, MCInterfaceStyle::Modern};

    std::string LookNow()
    {
        return MCMenusStyle::Classic() ? "CLASSIC" : "MODERN";
    }

    /// <summary>With --shots, what the menus show now as <paramref name="name"/>, in the look they're in.</summary>
    void Shot(std::string_view name)
    {
        const std::string file = std::format("names {} {}", name, LookNow());

        if (MCMenusPictures::ShotPath(file).has_value())
        {
            // The hash isn't checked: these pictures are for the eye.
            static_cast<void>(MCMenusPictures::MenusDrawnAt(ShotWindow, file));
            Settle();
        }
    }

    std::string LoopbackAt(std::string_view port)
    {
        return std::format("127.0.0.1:{}", port);
    }

    MCSessionManager& Manager()
    {
        REQUIRE(MultiPlayer() != nullptr && MultiPlayer()->SessionManager != nullptr);
        return *MultiPlayer()->SessionManager;
    }

    std::string NameOf(uint32_t id)
    {
        const std::shared_ptr<MCFidpPlayer> player = Manager().GetPlayer(id);
        return player != nullptr ? player->Name : std::string();
    }

    /// <summary>
    /// The name a player entered before the start a test then makes: kept in the tests' user folder, as that start has it
    /// (a launcher's name is kept while the game starts).
    /// </summary>
    void EnteredBefore(std::string_view name)
    {
        std::filesystem::create_directories(MCTestGame::UserFolder());
        MCFileSystem::SetUserRoot(MCTestGame::UserFolder());
        SaveUserName(name);
    }

    /// <summary>This game's player's name as DirectPlay has it, which it tells everyone who joins.</summary>
    std::string TellsAsItsName(MCSessionManager& manager)
    {
        std::string told;
        manager.DirectPlay->EnumPlayers(
            [&](uint32_t id, uint32_t /*type*/, const DPNAME& name, uint32_t /*flags*/)
            {
                told = id == manager.MyPlayerID ? name.ShortName.value_or(std::string()) : told;
                return true;
            },
            0);
        return told;
    }

    std::string LeftLine(std::string_view name)
    {
        return MCFormatPrintf(LoadGameString(LeftString, LeftLength).c_str(), std::string(name).c_str());
    }

    /// <summary>
    /// Everything the room shows in the look it's in, a line each: its document's words, the room as a player reads it,
    /// its foot in CLASSIC, and its chat's lines as each look and the battle draw them.
    /// </summary>
    std::string RoomWords()
    {
        REQUIRE(RoomScreenShown());
        const MCRoomScreen& screen = *RoomScreen();
        REQUIRE(screen.Document().has_value());
        std::string words = screen.Document()->get().GetInnerRML();
        const MCRoomScreen::MCSeen seen = screen.Seen();
        const auto add = [&words](std::string_view line) { words += std::format("\n{}", line); };
        std::ranges::for_each(std::array{seen.Eyebrow, seen.Name, seen.Facts, seen.Status}, add);

        for (const std::vector<std::string>& lines : {seen.Team1, seen.Team2, seen.Pool, seen.Waiting, seen.Chat})
        {
            std::ranges::for_each(lines, add);
        }

        if (const MCOptionalRef<MCRoomClassic> classic = RoomScreen()->Classic(); classic.has_value())
        {
            const MCRoomClassic::MCSeen old = classic->get().Seen();
            add(old.Ticker);
            add(old.Help);
            std::ranges::for_each(old.Waits, add);
        }

        for (const MCLogChat::HistoryLine& line : MultiPlayer()->Chat.Lines)
        {
            const MCChatView::MCLine read = MCChatView::ReadLine(line);
            add(read.Name);
            add(read.Text);
            add(MCChatView::ClassicBytes(line));
            add(line.Text);
        }

        return words;
    }

    /// <summary>The room in the other look (F7).</summary>
    void SwitchLook()
    {
        const bool classic = RoomScreen()->Classic().has_value();
        MCScreenInput::RealKey(SDL_SCANCODE_F7);
        Settle();
        REQUIRE_EQ(RoomScreen()->Classic().has_value(), !classic);
    }

    /// <summary>
    /// In both looks, the room (<paramref name="when"/>, its pictures' name) shows each of <paramref name="shown"/> and none
    /// of <paramref name="refused"/>.
    /// </summary>
    void CheckRoom(std::string_view when, const std::vector<std::string>& shown,
                   const std::vector<std::string>& refused)
    {
        for (int32_t look = 0; look < 2; look++)
        {
            const MCTest::Scope scope(std::format("the room {}, {}", when, LookNow()));
            const std::string words = RoomWords();

            for (const std::string& name : shown)
            {
                CHECK_EQ(Holds(words, name) ? std::string_view(name) : std::string_view("not shown"), name);
            }

            CHECK(std::ranges::none_of(refused, [&words](const std::string& name) { return Holds(words, name); }));
            Shot(std::format("room {}", when));
            SwitchLook();
        }
    }

    /// <summary>REMOVE's question about player <paramref name="id"/>, as it's asked, then called off.</summary>
    std::string RemoveQuestion(uint32_t id)
    {
        RoomScreen()->PressRemove(id);
        Settle();
        const std::shared_ptr<MCQuestionWindow> question = MCRemadeTest::OnTop<MCQuestionWindow>();
        REQUIRE(question != nullptr);
        const std::string asked = MCRemadeTest::Words(*question, "heading");
        MCScreenInput::RealKey(SDL_SCANCODE_ESCAPE);
        Settle();
        return asked;
    }

    /// <summary>The room's LEAVE, back to LAN.</summary>
    void LeaveRoom()
    {
        Settle();
        RoomScreen()->PressLeave();
        REQUIRE(SettleUntil([] { return !InSession() && MCTestGuest::OnLan(); }));
        Settle();
    }

    /// <summary>The name of the text box with the keys; empty with none.</summary>
    std::string Focused(const MCRmlScreen& screen)
    {
        const Rml::Element* focused = screen.Layer().Context().GetFocusElement();
        return focused != nullptr ? focused->GetId() : std::string();
    }

    /// <summary>
    /// The dialog says <paramref name="text"/> headed <paramref name="heading"/>; its OK, and the keys in box
    /// <paramref name="box"/> of <paramref name="screen"/>.
    /// </summary>
    void CheckRefusal(std::string_view heading, std::string_view text, const MCRmlScreen& screen, std::string_view box)
    {
        CHECK_EQ(DialogText(), text);
        REQUIRE(MCRmlDialogs::Shown());
        CHECK_EQ(MCRmlDialogs::Dialog()->Said().Heading, heading);
        Shot(std::format("refusal {}", heading));
        MCTestGuest::PressDialogOk();
        CHECK_EQ(Focused(screen), box);
    }
}

TEST_CASE(
    "network: a room's offensive name is GAME and its number, and MechCommander Online's session names are as they "
    "came")
{
    const auto named = [](std::string_view name)
    {
        DPSESSIONDESC2 desc{};
        desc.dwSize = sizeof(desc);
        desc.SessionName = std::string(name);
        const MCFidpSession session(desc);
        CHECK_EQ(session.SessionDesc.SessionName.value_or(std::string()), session.Name);
        return session.Name;
    };

    const std::string refused = MCRefusedNames::Slurs(1).front() + "'s game";
    CHECK(named(refused).starts_with("GAME "));
    CHECK_EQ(named(refused), MCNameFilter::GameName(refused));
    CHECK_EQ(named("Steel Rain"), std::string("Steel Rain"));
    CHECK_EQ(named("Jos\xc3\xa9's game"), std::string("Jos\xc3\xa9's game"));
    // Swearing is refused only where strangers see it.
    const std::string swearing = MCRefusedNames::NameMarked(MCNameMark::Swearing);
    CHECK_EQ(named(swearing), swearing);

    // MCO's launcher makes its sessions' names (12 random hex digits) and finds them by name: about one in 20,000 has a
    // refused number in it, and stays.
    constexpr size_t CodeDigits = 4;
    const auto digit = [](char c) { return std::isdigit(static_cast<unsigned char>(c)) != 0; };
    size_t refusedKeys = 0;

    for (const MCRefusedNames::MCNameAnswer& answer : MCRefusedNames::NameAnswers)
    {
        if (answer.Mark == MCNameMark::Slur && answer.Name.size() == CodeDigits &&
            std::ranges::all_of(answer.Name, digit))
        {
            const std::string session = std::format("MCO 4D57D{}C11", answer.Name);
            REQUIRE(MCMcoApi::LauncherSessionKey(session).has_value());
            refusedKeys += MCNameFilter::HoldsSlur(session) ? 1 : 0;
            CHECK_EQ(named(session), session);
        }
    }

    CHECK(refusedKeys > 0);
}

/// <summary>
/// A line of MCO's room by a player whose name the chat's letters have nothing of comes with no name before its ": " (from
/// this game's list, and from an earlier version's host): what they say is a player's words, left as they are, not a notice of
/// the game's whose names are starred.
/// </summary>
TEST_CASE(
    "network: a player of MechCommander Online's whose name the chat can't write is Player, what they say as they "
    "said it")
{
    const std::string said = std::format("{} is here", MCRefusedNames::Slurs(1).front());
    MCLogChat chat;

    // Chinese, two words of it, and Cyrillic.
    for (const std::string_view name :
         {"\xe6\x9d\x8e", "\xe6\x9d\x8e \xe9\x9b\xb7", "\xd0\x98\xd0\xb2\xd0\xb0\xd0\xbd"})
    {
        const MCTest::Scope scope(name);
        chat.AddMcoLine(MCChatView::AsChatBytes(std::format("{}: {}", name, said)));
        const MCChatView::MCLine line = MCChatView::ReadLine(chat.Lines.back());
        CHECK(!line.Game);
        CHECK_EQ(line.Name, std::string("Player"));
        CHECK_EQ(line.Text, said);
        CHECK_EQ(MCChatView::ClassicBytes(chat.Lines.back()), std::format("Player: {}", said));
    }

    // One whose name it can write, the same.
    chat.AddMcoLine(MCChatView::AsChatBytes(std::format("Ann: {}", said)));
    CHECK_EQ(MCChatView::ReadLine(chat.Lines.back()).Name, std::string("Ann"));
    CHECK_EQ(MCChatView::ReadLine(chat.Lines.back()).Text, said);

    // MCO's own line about one is still the game's.
    chat.AddMcoLine(MCChatView::AsChatBytes("\xe6\x9d\x8e joined."));
    CHECK(MCChatView::ReadLine(chat.Lines.back()).Game);
}

/// <summary>
/// Two guests whose games send offensive names join this game's LAN room: each is PLAYER and its number in both looks'
/// room, its chat, REMOVE's question and the lines other games send about it; no message this game sends holds either
/// name; and a rematch keeps each one's place, finding it back under the name it joins with again. ANN, whose name is
/// anyone's, is as she was.
/// </summary>
TEST_CASE_ISOLATED("game: a guest whose game sends an offensive name is PLAYER and its number in the host's room, in "
                   "both looks and in every message it sends, and finds its place after a rematch")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    const std::string address = LoopbackAt(HostsRoomPort);
    const std::vector<std::string> refused = MCRefusedNames::Slurs(3);
    const std::vector<std::string> names = {MCNameFilter::PlayerName(refused[0]), MCNameFilter::PlayerName(refused[1])};
    const MCTestGame::KeepPrefs kept;
    MCTestGame::BootOptions.MenusStyle = MCInterfaceStyle::Classic;
    REQUIRE(MCTestGame::StartLogistics());
    MCTestGuest::OpenLan();
    MCTestGuest::HostFromLan(address, "BOB", "BOB'S GAME", RoomPlaces);
    Settle();
    MCSessionManager& manager = Manager();
    const uint32_t me = manager.MyPlayerID;
    const uint32_t mapData = MCMissionDataHash(GamePath(SavePath, Map, ".mpk"));
    REQUIRE(mapData != 0);
    MultiPlayer()->HashSharedDataNow();

    // What each player's game is sent by this one. (DirectPlay's own list of who's in the session, which it tells each
    // computer, keeps the names as they came: it tells the players apart by them after a change of host.)
    std::vector<std::unique_ptr<Guest>> guests;
    const auto join = [&](std::string_view name) -> Guest&
    {
        guests.push_back(std::make_unique<Guest>(std::string(name), MCMatchRule::Supported));
        Guest& guest = *guests.back();
        guest.AnswerFiles(mapData);
        guest.VerifyMessages();
        guest.RecordAll(me);
        REQUIRE(guest.Join(*manager.DirectPlay, address));
        REQUIRE(SettleUntil([&] { return MCTestGuest::RoomShows(guest.Id()) && guest.SessionScreens() > 0; }));
        Settle();
        return guest;
    };

    Guest& ann = join("ANN");
    Guest& first = join(refused[0]);
    CHECK_EQ(NameOf(ann.Id()), std::string("ANN"));
    CHECK_EQ(NameOf(first.Id()), names[0]);

    // Lines: its own, and what earlier builds' games say of it, marked as the game's line and unmarked.
    MCLogChat& chat = MultiPlayer()->Chat;
    const auto says = [&](Guest& guest, const std::string& line, std::optional<MCChatKind> kind)
    {
        const size_t before = chat.Lines.size();
        guest.SendChat(me, line, kind);
        REQUIRE(SettleUntil([&] { return chat.Lines.size() > before; }));
    };

    says(first, "Ready when you are.", MCChatKind::Said);
    says(ann, LeftLine(refused[0]), MCChatKind::Notice);
    says(ann, LeftLine(refused[0]), std::nullopt);
    CHECK_EQ(MCChatView::ReadLine(chat.Lines.back()).Text, LeftLine(std::string(refused[0].size(), '*')));
    says(ann, LeftLine("Ace%%"), MCChatKind::Notice);
    CHECK_EQ(MCChatView::ReadLine(chat.Lines.back()).Text, LeftLine("Ace%"));

    // MCO's room's lines as an earlier build's host brings them in: a player's, and MCO's own of one.
    chat.AddMcoLine(MCChatView::AsChatBytes(std::format("{}: Room for one more?", refused[0])));
    CHECK_EQ(MCChatView::ReadLine(chat.Lines.back()).Name, names[0]);
    CHECK_EQ(MCChatView::ReadLine(chat.Lines.back()).Text, std::string("Room for one more?"));
    chat.AddMcoLine(MCChatView::AsChatBytes(std::format("{} joined.", refused[0])));
    CHECK_EQ(MCChatView::ReadLine(chat.Lines.back()).Text,
             std::format("{} joined.", std::string(refused[0].size(), '*')));
    CheckRoom("of three", {"ANN", names[0]}, refused);
    CHECK_EQ(RemoveQuestion(first.Id()),
             std::format("Remove {} from the game? They can't come back for 10 minutes.", names[0]));

    // Two at once, each its own.
    Guest& second = join(refused[1]);
    CHECK_EQ(NameOf(second.Id()), names[1]);
    CheckRoom("of four", {"ANN", names[0], names[1]}, refused);

    // A third, whose game (an earlier build's, which says nothing of itself) can't play the match's night: kept out at the
    // door, its name in the chat alone.
    MultiPlayer()->MatchOptions = MCMatchOptions{.TimeOfDay = MCTimeOfDay::Night};
    MultiPlayer()->SendMatchOptions();
    Guest older(refused[2]);
    CHECK(!older.Join(*manager.DirectPlay, address));
    Settle();
    CHECK(MCChatView::ReadLine(chat.Lines.back())
              .Text.starts_with(std::format("{} can't join: ", MCNameFilter::PlayerName(refused[2]))));
    MultiPlayer()->MatchOptions = {};
    MultiPlayer()->SendMatchOptions();
    Settle();

    // A match and its REMATCH: their places kept by their names.
    MCRoomModel& room = GlobalLog()->Room;
    room.AssignPlayer(me, 1, 0, false);
    room.AssignPlayer(ann.Id(), 1, 1, false);
    room.AssignPlayer(first.Id(), 2, 0, false);
    room.AssignPlayer(second.Id(), 2, 1, false);
    room.LoadMission(std::string(Map));
    Settle();
    const std::shared_ptr<MCFidpSession> firstRoom = manager.CurrentSession();
    MCRoomEnd::MatchStarts();
    MCRoomEnd::Rematch();

    for (const std::unique_ptr<Guest>& guest : guests)
    {
        REQUIRE(SettleUntil([&] { return !guest->RoomEnds().empty(); }));
        guest->Leave();
    }

    REQUIRE(SettleUntil(
        [&] { return OnScreen(MCMenuScreens::Room()) && InSession() && manager.CurrentSession() != firstRoom; }));
    Settle();
    CHECK(GlobalLog()->Room.StartWaits.contains(names[0]));
    CHECK(GlobalLog()->Room.StartWaits.contains(names[1]));
    CheckRoom("hosted again", {}, refused);
    const uint32_t again = manager.MyPlayerID;

    for (size_t at = 0; at < names.size(); at++)
    {
        guests.push_back(std::make_unique<Guest>(refused[at], MCMatchRule::Supported));
        Guest& back = *guests.back();
        back.AnswerFiles(mapData);
        back.VerifyMessages();
        back.RecordAll(again);
        REQUIRE(MCTestGuest::JoinSeatingInPlace(back, address, false));
        // In the group the room's file inquiries go to, as each game's own group message puts it: a check of everyone still
        // under way as it joins is its check too.
        REQUIRE(manager.AddPlayerToGroup(MultiPlayer()->AllPlayerGroupID, back.Id()));
        // Shown, in its place, and its word that it has the map's file taken: the room gives it five seconds, the host's
        // own look at its files first, then asks everyone again behind a dialog (and seats nobody meanwhile).
        CHECK(MCTestGuest::SettleAsPlayed(
            [&]
            {
                const MCRoomModel& room = GlobalLog()->Room;
                return room.ShowsName(back.Id()) && room.Team2Players[at] == back.Id() && !room.AskingFiles() &&
                       DialogText().empty();
            }));
    }

    Settle();
    CHECK(!GlobalLog()->Room.StartWaits.contains(names[0]));
    CHECK(!GlobalLog()->Room.StartWaits.contains(names[1]));
    CheckRoom("with them back", {names[0], names[1]}, refused);

    for (const std::unique_ptr<Guest>& guest : guests)
    {
        const std::vector<std::vector<uint8_t>> sent = guest->Recorded();
        CHECK(!sent.empty());

        for (const std::string& name : refused)
        {
            CHECK_EQ(Holding(sent, name), size_t{0});
        }
    }
}

/// <summary>
/// The same guest in a battle: its units' tag, and its line on the results while it's there and once it has left. This
/// game's own name, were it one, goes out as PLAYER and its number too, wherever it came from.
/// </summary>
TEST_CASE_ISOLATED("game: a guest whose game sends an offensive name is PLAYER and its number in the battle and on its "
                   "results")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    const std::vector<std::string> names = MCRefusedNames::Slurs(2);
    const std::string& refused = names[0];
    const std::string name = MCNameFilter::PlayerName(refused);
    REQUIRE(MCTestGame::StartMission(1));
    const std::shared_ptr<MCMultiPlayer> game = MCTestGuest::HostMatch(BattlePort, names[1], "BATTLE", 2);
    MCSessionManager& manager = *game->SessionManager;
    CHECK_EQ(TellsAsItsName(manager), MCNameFilter::PlayerName(names[1]));
    Guest guest(refused, MCMatchRule::Supported);
    REQUIRE(guest.Join(*manager.DirectPlay, LoopbackAt(BattlePort), false));
    REQUIRE(SettleUntil([&] { return manager.GetPlayer(guest.Id()) != nullptr; }));
    const int32_t number = manager.GetPlayer(guest.Id())->PlayerNumber;
    REQUIRE(number > 0);

    // A 'Mech of the mission's its, and the match's start.
    std::shared_ptr<MCMover> mover;

    for (uint32_t at = 1; at <= Scenario()->NumParts() && mover == nullptr; at++)
    {
        mover = std::dynamic_pointer_cast<MCMover>(LockObject(Scenario()->Parts[at].Object));

        if (mover != nullptr)
        {
            Scenario()->Parts[at].CommanderId = number;
        }
    }

    REQUIRE(mover != nullptr);
    MCMPStartScenarioMessage start{};
    start.Header = GuaranteedHeader(MCMPMessageType::StartScenario);
    std::vector<uint8_t> message(LinkupBytes(start).begin(), LinkupBytes(start).end());
    message.push_back(0);
    HandleAppStartScenario(manager.MyPlayerID, message);
    CHECK_EQ(mover->NetName, name);

    // What a player types is left alone, whatever it is and whoever's game sent it (one before 0.8.0 marks no line).
    MCLogChat& chat = game->Chat;

    for (const std::optional<MCChatKind> kind : {std::optional(MCChatKind::Said), std::optional<MCChatKind>()})
    {
        chat.ProcessChatString(guest.Id(), refused, MCLogChat::ToAllColour, kind);
        CHECK(!MCChatView::ReadLine(chat.Lines.back()).Game);
        CHECK_EQ(MCChatView::ReadLine(chat.Lines.back()).Name, name);
        CHECK_EQ(MCChatView::ReadLine(chat.Lines.back()).Text, refused);
    }

    MCRoomEnd::MatchStarts();
    MCMissionResults results;
    results.Commanders[0].CommanderId = number;
    results.Commanders[0].Score = 3;
    const auto listed = [&results]
    {
        const std::vector<MCCommanderLine> lines = MCMissionEnd::CommanderLines(results);
        return lines.empty() ? std::string() : lines.front().Name;
    };

    CHECK_EQ(listed(), name);
    guest.Leave();
    REQUIRE(SettleUntil([&] { return manager.GetPlayer(guest.Id()) == nullptr; }));
    CHECK_EQ(listed(), name);
}

/// <summary>
/// This game a guest of a host whose game sends an offensive name for itself and its room: LAN's list and the room, in
/// both looks, show PLAYER and GAME with their numbers, and nothing this game sends back holds them.
/// </summary>
TEST_CASE_ISOLATED("game: a LAN room and its host with offensive names are GAME and PLAYER with their numbers in the "
                   "list and the room, and in every message its guest sends")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    const std::vector<std::string> refused = MCRefusedNames::Slurs(2);
    const std::string hostName = MCNameFilter::PlayerName(refused[0]);
    const std::string rawGame = std::format("{}'s game", refused[1]);
    const std::string gameName = MCNameFilter::GameName(rawGame);
    const MCTestGame::KeepPrefs kept;
    MCTestGame::BootOptions.MenusStyle = MCInterfaceStyle::Classic;
    REQUIRE(MCTestGame::StartLogistics());
    MCTestGuest::OpenLan();
    Host host;
    host.RecordAll();
    REQUIRE(host.Open(GuestsRoomPort, refused[0], rawGame));

    MCGamesScreen& lan = MCTestGuest::ListOnLan(GuestsRoomPort, "ANN");
    lan.PickRow(0);
    REQUIRE(SettleUntil([&] { return !lan.Seen().PickPlayers.empty(); }));
    const MCGamesScreen::MCSeen listed = lan.Seen();
    CHECK(listed.Rows.front().starts_with(gameName));
    CHECK_EQ(listed.PickName, gameName);
    CHECK_EQ(listed.PickPlayers.front(), hostName);
    REQUIRE(lan.Document().has_value());
    const std::string listWords = lan.Document()->get().GetInnerRML();
    CHECK(!Holds(listWords, refused[0]));
    CHECK(!Holds(listWords, refused[1]));

    MCTestGuest::JoinLanRow(lan, 0);
    const uint32_t me = Manager().MyPlayerID;
    host.SendNumbers(me, {host.Id(), me});
    host.SendJoinTeam(me, host.Id(), 1, 0);
    host.SendJoinTeam(me, me, 2, 0);
    Settle();
    CHECK_EQ(NameOf(host.Id()), hostName);
    CHECK_EQ(NameOf(me), std::string("ANN"));
    CheckRoom("of its host", {"ANN", hostName, gameName}, refused);

    // What this game sends: a line, and its goodbye.
    MCRoomScreen::Say("Ready.", false);
    Settle();
    CHECK(Holding(host.Recorded(), "Ready.") > 0);
    LeaveRoom();
    const std::vector<std::vector<uint8_t>> sent = host.Recorded();
    CHECK_EQ(Holding(sent, refused[0]), size_t{0});
    CHECK_EQ(Holding(sent, refused[1]), size_t{0});
    host.Close();
}

/// <summary>
/// The same room left to this game as its host goes (a change of host): the room is this game's to tell of now, so a search
/// for LAN's games hears GAME and its number, and nothing this game sends the next guest holds a name, though DirectPlay
/// here had the room's as it came.
/// </summary>
TEST_CASE_ISOLATED("game: a LAN room with an offensive name its host leaves to this game is GAME and its number to a "
                   "search and to the next guest")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    constexpr uint32_t HandedOnFlags = DPSESSION_KEEPALIVE | DPSESSION_MIGRATEHOST;
    const std::string address = LoopbackAt(HandedOnPort);
    const std::vector<std::string> refused = MCRefusedNames::Slurs(2);
    const std::string rawGame = std::format("{}'s game", refused[1]);
    const std::string gameName = MCNameFilter::GameName(rawGame);
    const MCTestGame::KeepPrefs kept;
    REQUIRE(MCTestGame::StartLogistics());
    MCTestGuest::OpenLan();
    Host host;
    host.MakesGroups();
    REQUIRE(host.Open(HandedOnPort, refused[0], rawGame, HandedOnFlags));
    MCTestGuest::JoinLanRow(MCTestGuest::ListOnLan(HandedOnPort, "ANN"), 0);
    MCSessionManager& manager = Manager();
    const uint32_t me = manager.MyPlayerID;
    host.SendNumbers(me, {host.Id(), me});
    REQUIRE(SettleUntil([&] { return manager.ServerID == host.Id() && manager.HasPlayerNumber; }));
    host.SendSetup(me);
    Settle();
    host.HandOn();
    REQUIRE(SettleUntil([&] { return manager.IsHost && manager.ServerID == me; }));
    Settle();

    MCDirectPlay searcher;
    REQUIRE(MCTestGuest::Connect(searcher, address) == DP_OK);
    DPSESSIONDESC2 wanted{};
    wanted.dwSize = sizeof(wanted);
    wanted.guidApplication = MultiPlayerAppGuid;
    std::string heard;
    REQUIRE(SettleUntil(
        [&]
        {
            searcher.EnumSessions(
                wanted, 0,
                [&heard](const DPSESSIONDESC2& session, uint32_t flags)
                {
                    const bool found = (flags & DPESC_TIMEDOUT) == 0;
                    heard = found ? session.SessionName.value_or(std::string()) : heard;
                    return found;
                },
                MCENUMSESSIONS_NOWAIT);
            return !heard.empty();
        }));
    CHECK_EQ(heard, gameName);

    Guest cat("CAT", MCMatchRule::Supported);
    cat.VerifyMessages();
    cat.RecordAll(me);
    REQUIRE(cat.Join(*manager.DirectPlay, address));
    REQUIRE(SettleUntil([&] { return MCTestGuest::RoomShows(cat.Id()) && cat.SessionScreens() > 0; }));
    Settle();
    CheckRoom("left to this game", {"ANN", "CAT", gameName}, refused);
    const std::vector<std::vector<uint8_t>> sent = cat.Recorded();
    CHECK(!sent.empty());
    CHECK_EQ(Holding(sent, refused[0]), size_t{0});
    CHECK_EQ(Holding(sent, refused[1]), size_t{0});
}

/// <summary>
/// A launcher's offensive -player and -session: the game hosts under PLAYER and GAME with their numbers, its -slot finds
/// the player so the match goes on to its start, and the name the player entered before is kept.
/// </summary>
TEST_CASE_ISOLATED("game: a launcher's offensive player and game names host as PLAYER and GAME with their numbers, its "
                   "match starting and the name entered before kept")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    const std::vector<std::string> refused = MCRefusedNames::Slurs(2);
    const std::string rawGame = std::format("{}'s game", refused[1]);
    EnteredBefore("Falcon");
    REQUIRE(MCTestGame::StartLobby(
        std::format("-host -port {} -player {} -session \"{}\" -matchmap {} -slot {} 1 0 -slot ANN 2 0",
                    LauncherHostPort, refused[0], rawGame, Map, refused[0])));
    MCSessionManager& manager = Manager();
    REQUIRE(manager.DirectPlay != nullptr);
    CHECK_EQ(NameOf(manager.MyPlayerID), MCNameFilter::PlayerName(refused[0]));
    REQUIRE(manager.CurrentSession() != nullptr);
    CHECK_EQ(manager.CurrentSession()->Name, MCNameFilter::GameName(rawGame));

    CHECK_EQ(TellsAsItsName(manager), MCNameFilter::PlayerName(refused[0]));

    Guest ann("ANN", MCMatchRule::Supported);
    ann.SayItHas(MCMatchFeature::Supported);
    ann.RecordAll();
    REQUIRE(ann.Join(*manager.DirectPlay, LoopbackAt(LauncherHostPort)));
    CHECK(SettleUntil([] { return MPConfiguredMatchWaiting(); }));
    Settle();
    CHECK_EQ(Holding(ann.Recorded(), refused[0]), size_t{0});
    CHECK_EQ(Holding(ann.Recorded(), refused[1]), size_t{0});
    CHECK_EQ(SavedPlayerName().value_or(std::string()), std::string("Falcon"));
}

/// <summary>
/// A launcher's guest with an offensive -player, told to join a room an earlier build hosts under one: it's found, the
/// host hears PLAYER and its number alone, and the name entered before is kept. The room full is found so too, as a
/// guest's who can't join is told.
/// </summary>
TEST_CASE_ISOLATED(
    "game: a launcher's guest with an offensive name joins the room it's told to as PLAYER and its number, "
    "though the room's name is offensive too")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    const std::vector<std::string> refused = MCRefusedNames::Slurs(2);
    const std::string rawGame = std::format("{}'s game", refused[1]);
    EnteredBefore("Falcon");
    Host host;
    host.RecordAll();
    constexpr uint32_t TwoPlaces = 2;
    REQUIRE(host.Open(LauncherGuestPort, "BOB", rawGame, 0, TwoPlaces));
    REQUIRE(MCTestGame::StartLobby(
        std::format("-join {} -player {} -session \"{}\"", LoopbackAt(LauncherGuestPort), refused[0], rawGame)));
    REQUIRE(SettleUntil([] { return OnScreen(MCMenuScreens::Room()) && InSession(); }));
    Settle();
    CHECK(DialogText().empty());
    CHECK_EQ(NameOf(Manager().MyPlayerID), MCNameFilter::PlayerName(refused[0]));
    CHECK(Manager().LobbyRoomRefusal() == MCRoomRefusal::Full);
    // Its name as DirectPlay announced it to the host among them.
    CHECK(Holding(host.Recorded(), MCNameFilter::PlayerName(refused[0])) > 0);
    CHECK_EQ(Holding(host.Recorded(), refused[0]), size_t{0});
    CHECK_EQ(SavedPlayerName().value_or(std::string()), std::string("Falcon"));
    host.Close();
}

/// <summary>
/// An offensive name typed on LAN, in both looks: JOIN GAME and HOST GAME say it isn't allowed and go back to its box, with nothing
/// saved, joined or hosted; HOST GAME's window the same for the game's name (swearing passes: LAN is friends). One saved
/// before is none: its box is empty and has the keys.
/// </summary>
TEST_CASE_ISOLATED("game: LAN says an offensive player's or game's name typed isn't allowed in both looks, saving and "
                   "hosting nothing, "
                   "and a saved one's box is empty")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    const std::string refused = MCRefusedNames::Slurs(1).front();
    const MCTestGame::KeepPrefs kept;
    REQUIRE(MCTestGame::StartLogistics());
    SaveUserName("Falcon");
    MCTestGuest::OpenLan();
    Host host;
    host.RecordAll();
    REQUIRE(host.Open(TypedPort, "BOB", "BOB'S GAME"));
    MCGamesScreen& lan = MCTestGuest::ListOnLan(TypedPort, refused);
    lan.PickRow(0);
    REQUIRE(lan.Seen().CanJoin);

    for (const MCInterfaceStyle look : Looks)
    {
        GMenusStyle = std::to_underlying(look);
        const MCTest::Scope scope(LookNow());
        lan.PressJoin();
        CheckRefusal("Player name", PlayerRefused, lan, "name");
    }

    lan.PressHost();
    CHECK(!lan.HostWindow());
    CheckRefusal("Player name", PlayerRefused, lan, "name");
    CHECK(!InSession());
    CHECK(host.Joined().empty());
    CHECK_EQ(SavedPlayerName().value_or(std::string()), std::string("Falcon"));

    // The game's name.
    lan.SetPlayerName("ANN");
    lan.PressHost();
    REQUIRE(lan.HostWindow());
    MCHostWindow& window = *lan.HostWindow();
    window.SetChoices({.GameName = std::format("{}'s game", refused), .MaxPlayers = RoomPlaces});

    for (const MCInterfaceStyle look : Looks)
    {
        GMenusStyle = std::to_underlying(look);
        const MCTest::Scope scope(LookNow());
        window.PressHost();
        CheckRefusal("Game name", GameRefused, window, "game-name");
        CHECK(window.Shown());
        CHECK_EQ(SavedPlayerName().value_or(std::string()), std::string("Falcon"));
    }

    CHECK(!InSession());
    Manager().ConnectTcp(std::format(":{}", TypedPort));
    host.Close();
    const std::string swearing = MCRefusedNames::NameMarked(MCNameMark::Swearing);
    window.SetChoices({.GameName = swearing, .MaxPlayers = RoomPlaces});
    window.PressHost();
    REQUIRE(SettleUntil([] { return OnScreen(MCMenuScreens::Room()) && InSession(); }));
    CHECK(DialogText().empty());
    CHECK_EQ(Manager().CurrentSession()->Name, swearing);
    // Hosted under it, the player's name is kept.
    CHECK_EQ(SavedPlayerName().value_or(std::string()), std::string("ANN"));
    LeaveRoom();

    // One saved before.
    SaveUserName(refused);
    CHECK(!SavedPlayerName().has_value());
    MCTestGuest::OpenLan();
    CHECK(lan.PlayerName().empty());
    CHECK_EQ(Focused(lan), std::string("name"));
}
