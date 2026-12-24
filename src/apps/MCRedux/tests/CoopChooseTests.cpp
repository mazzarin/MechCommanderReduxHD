#include "stdafx.h"
#include "MCMenusPictures.h"
#include "MCTest.h"
#include "MCTestGuest.h"
#include "RemadeScreens.h"
#include "ScreenInput.h"
#include "TestGame.h"
#include "ai/MCMoveGeometry.h"
#include "gui/MCGuiGlobals.h"
#include "linkup/MCSessionManager.h"
#include "logistics/MCChooseCampaignModel.h"
#include "logistics/MCChooseCampaignWindow.h"
#include "logistics/MCChooseMapWindow.h"
#include "logistics/MCCoopCampaign.h"
#include "logistics/MCCoopRoom.h"
#include "logistics/MCCoopRoomView.h"
#include "logistics/MCCoopSession.h"
#include "logistics/MCMatchMaps.h"
#include "logistics/MCRoomScreen.h"
#include "logistics/MCSaves.h"
#include "lib/MCFile.h"
#include "main/MCGamePaths.h"
#include "main/MCInventoryList.h"
#include "main/MCLogMech.h"
#include "main/MCLogMechList.h"
#include "main/MCLogistics.h"
#include "main/MCLogisticsShared.h"
#include "main/MCSystemConfig.h"
#include "network/MCGameDataHash.h"
#include "network/MCMatchFeatures.h"
#include "network/MCMultiPlayer.h"
#include "object/MCMasterComponent.h"
#include "platform/MCDisplay.h"
#include "platform/MCFileSystem.h"
#include "platform/MCInput.h"
#include "platform/MCPresenter.h"
#include "ui/MCRmlArt.h"
#include "ui/MCRmlDialog.h"

#include <RmlUi/Core/Context.h>
#include <RmlUi/Core/Element.h>
#include <RmlUi/Core/ElementDocument.h>
#include <RmlUi/Core/StringUtilities.h>

#include <chrono>
#include <filesystem>

// Port-only (Redux HD; the workspace's SPEC-coop.md, "Hosting"): CHOOSE CAMPAIGN, the room's door to a co-op campaign:
// offered to the host of a room of two or three with nothing chosen, its rows (1998's campaigns, the picked one's co-op
// campaigns kept, newest first, then a new one) and keys, CHOOSE making the room co-op (a player seated by key, a
// newcomer waiting), CHANGE switching it to another; and to the host of a launcher's room, whatever its size, while three
// or fewer are in, co-op making it a room for three. With --coop-choose-shots 1 and --shots <folder> the room offering it,
// its window on MechCommander's co-op campaigns and on Desperate Measures' new one are saved at 1920x1080 (the frames b1,
// b2 and b3), and its window on more co-op campaigns than its list shows, scrolled (b4).

using MCTestGuest::Guest;
using MCTestGuest::Settle;
using MCTestGuest::SettleUntil;

namespace
{
    constexpr std::string_view RoomGameName = "Saturday campaign";
    /// <summary>The rooms' PLAYERS: the frames' three, two (the fewest a room has) and four (never co-op).</summary>
    constexpr int32_t RoomPlayers = 3;
    constexpr int32_t PairPlayers = 2;
    constexpr int32_t MatchPlayers = 4;
    /// <summary>A launcher's room's: MCO's launcher's own number, unless its host changes it there.</summary>
    constexpr int32_t LauncherPlayers = 6;
    constexpr std::string_view HostName = "Fox";
    constexpr std::string_view IronsideName = "Ironside";
    constexpr std::string_view KestrelName = "Kestrel";
    constexpr std::string_view TalonName = "Talon";
    constexpr std::array<std::string_view, 3> ThreeSeats = {HostName, IronsideName, KestrelName};
    constexpr std::array<std::string_view, 2> TwoSeats = {HostName, IronsideName};
    /// <summary>The copies' missions, the frames' (their places in 1998's campaign): the newer's, the older's.</summary>
    constexpr int32_t NewerOperation = 2;
    constexpr int32_t NewerOperationMission = 3;
    constexpr int32_t OlderOperation = 4;
    constexpr int32_t OlderOperationMission = 1;
    /// <summary>How long ago the older copy was saved.</summary>
    constexpr std::chrono::hours OlderCopyAgo{24 * 8};
    /// <summary>The seats of the campaigns kept: Fox's (this game's), Ironside's, Kestrel's.</summary>
    constexpr size_t IronsideSeat = 1;
    constexpr size_t KestrelSeat = 2;
    /// <summary>A key the campaigns keep no seat for: a newcomer's.</summary>
    constexpr size_t NewcomerKeySeat = 7;
    constexpr std::string_view HostAddressFormat = "127.0.0.1:{}";
    /// <summary>The rooms' ports (29085-29099 are the co-op room's and co-op orders' tests').</summary>
    constexpr std::string_view ThreePort = "29100";
    constexpr std::string_view PairPort = "29101";
    constexpr std::string_view MatchPort = "29102";
    constexpr std::string_view RowsPort = "29103";
    constexpr std::string_view NewCampaignPort = "29104";
    constexpr std::string_view WaitingPort = "29105";
    constexpr std::string_view ChangePort = "29106";
    constexpr std::string_view OlderGamePort = "29107";
    constexpr std::string_view LongListPort = "29108";
    constexpr std::string_view FailedChangePort = "29699";
    constexpr std::string_view LauncherOfferPort = "28640";
    constexpr std::string_view LauncherFourthPort = "28642";
    constexpr std::string_view LauncherLimitPort = "28644";
    constexpr std::string_view LauncherCalledOffPort = "28648";
    /// <summary>A match's map, and what a game without a map's file (the original game, of a co-op mission's) answers of it.</summary>
    constexpr std::string_view MatchMap = "ARENA";
    constexpr uint32_t NoFile = 0;
    /// <summary>The room's places (room.rml's): CHOOSE MAP, CHOOSE CAMPAIGN, a co-op room's CHANGE; the well's words.</summary>
    constexpr const char* ChooseMapId = "choose-map";
    constexpr const char* ChangeMapId = "change-map";
    constexpr const char* ChooseCampaignId = "choose-campaign";
    constexpr const char* ChangeCampaignId = "change-campaign";
    constexpr const char* WellWords = ".map-empty .map-word";
    /// <summary>The well's buttons' kinds: CHOOSE MAP alone (the room's main), or one of a pair.</summary>
    constexpr const char* MainClass = "main";
    constexpr const char* PairClass = "pair";
    /// <summary>The window's rows' kinds (choose_campaign.rml's): a campaign's, a co-op campaign's.</summary>
    constexpr const char* CampaignRowClass = "camp-row";
    constexpr const char* CoopRowClass = "coop-row";
    constexpr std::string_view NoMapWord = "No map yet";
    constexpr std::string_view NoCampaignWord = "No map or campaign yet";
    /// <summary>What the window reads a campaign and a co-op campaign as (MCChooseCampaignWindow::MCSeen).</summary>
    constexpr std::string_view CampaignSeenFormat = "{} | FASA Interactive · {} missions";
    constexpr std::string_view RowSeenFormat = "{} | Operation {}, Mission {} · {}";
    constexpr std::string_view NewRow = "New campaign | Operation 1, Mission 1";
    /// <summary>The shots' option and window (the frames'), and their names.</summary>
    constexpr std::string_view ShotsOption = "coop-choose-shots";
    constexpr int ShotWidth = 1920;
    constexpr int ShotHeight = 1080;

    bool ShotsWanted()
    {
        return MCTest::Option(ShotsOption).has_value();
    }

    /// <summary>The game started for a test (its saves its own), drawn as every machine draws it for shots.</summary>
    void StartRoomGame(std::optional<MCTestGame::PinnedSaves>& pinned)
    {
        if (ShotsWanted())
        {
            GRenderer = static_cast<int>(MCRendererKind::Software);
        }

        REQUIRE(MCTestGame::StartLogistics([&pinned] { pinned.emplace(); }));
    }

    /// <summary>
    /// The game window, at the frames' size, saved as <paramref name="name"/> (--shots), when shots are wanted: the
    /// presses after it are the screens' own or the keys, which land wherever the window's size puts things.
    /// </summary>
    void Shot(std::string_view name)
    {
        if (!ShotsWanted())
        {
            return;
        }

        const std::shared_ptr<MCDisplay> display = MCInput::Display();
        REQUIRE(display != nullptr);
        REQUIRE(MCMenusPictures::SetWindowPixels(*display, ShotWidth, ShotHeight));
        Settle();
        std::cout << std::format("  {}: {}\n", name, MCMenusPictures::WindowNow(*display, name));
    }

    MCRoomScreen& RoomShown()
    {
        REQUIRE(RoomScreenShown());
        return *RoomScreen();
    }

    MCCoopSession& Session()
    {
        const MCOptionalRef<MCCoopSession> session = MCCoopSession::Current();
        REQUIRE(session.has_value());
        return *session;
    }

    MCChooseCampaignWindow& ChooseShown()
    {
        REQUIRE(ChooseCampaignWindowShown());
        return *ChooseCampaignWindow();
    }

    /// <summary>This game hosts a LAN room of <paramref name="players"/> on <paramref name="port"/> as Fox: the room.</summary>
    MCRoomScreen& HostRoom(std::string_view port, int32_t players)
    {
        MCTestGuest::HostFromLan(std::format(HostAddressFormat, port), HostName, RoomGameName, players);
        REQUIRE(SettleUntil(MCTestGuest::InRoom));
        Settle();
        return RoomShown();
    }

    /// <summary>
    /// A guest who joins this game's room on <paramref name="port"/> as <paramref name="name"/>: its game plays co-op
    /// (as this build's does), unless <paramref name="coop"/> is false (an older build's). Its answer to the co-op
    /// packet's file inquiry is held until the test gives it (<see cref="AnswerPacket"/>): the packet is made by CHOOSE.
    /// </summary>
    std::unique_ptr<Guest> JoinRoom(std::string_view port, std::string_view name, bool coop = true)
    {
        MCSessionManager& manager = *MultiPlayer()->SessionManager;
        auto guest = std::make_unique<Guest>(std::string(name), MCMatchRule::Supported);

        if (coop)
        {
            guest->SayItHas(MCMatchFeature::Supported);
        }

        guest->HoldFileAnswers();
        REQUIRE(guest->Join(*manager.DirectPlay, std::format(HostAddressFormat, port)));
        REQUIRE(SettleUntil([&guest] { return MCTestGuest::RoomShows(guest->Id()) && guest->SessionScreens() > 0; }));
        REQUIRE(manager.AddPlayerToGroup(MultiPlayer()->AllPlayerGroupID, guest->Id()));

        if (coop)
        {
            guest->SendRules(manager.MyPlayerID, MCMatchRule::Supported, MCMatchFeature::Supported);
        }
        else
        {
            guest->SendRules(manager.MyPlayerID, MCMatchRule::Supported);
        }

        Settle();
        return guest;
    }

    /// <summary>
    /// The room's co-op packet's file inquiry answered by <paramref name="guest"/> as a game holding the same data does,
    /// once the room has one other than <paramref name="before"/> (a room switched to another mission's).
    /// </summary>
    void AnswerPacket(Guest& guest, std::string_view before = {})
    {
        REQUIRE(SettleUntil(
            [before] { return !GlobalLog()->Room.MissionFile.empty() && GlobalLog()->Room.MissionFile != before; }));
        guest.AnswerFiles(MCMissionDataHash(GlobalLog()->Room.MissionFile));
        guest.ReleaseFileAnswers();
        Settle();
    }

    /// <summary>
    /// <paramref name="guest"/> answers the room's co-op packet (<see cref="AnswerPacket"/>) and asks for a seat as the
    /// copy whose seat secret (MCCoopSeatSecret) is <paramref name="secret"/>, as a game's guest does once told the
    /// seats; until the host has its ask.
    /// </summary>
    void AnswerAndAsk(Guest& guest, std::string_view secret, std::string_view before = {})
    {
        AnswerPacket(guest, before);
        guest.AskSeat(MultiPlayer()->SessionManager->MyPlayerID, secret);
        REQUIRE(SettleUntil([&guest] { return Session().Asked(guest.Id()); }));
        Settle();
    }

    /// <summary>The index of 1998's campaign's mission <paramref name="mission"/> of operation <paramref name="operation"/>.</summary>
    int32_t MissionAt(int32_t operation, int32_t mission)
    {
        const size_t missions = MCSaves::Game().MissionsOf(MCSaves::MCCampaign::Original, std::nullopt);

        for (int32_t at = 0; static_cast<size_t>(at) < missions; at++)
        {
            const MCSaves::MCSave save = MCSaves::ReleaseMission(MCSaves::MCCampaign::Original, at);

            if (save.Read && save.Operation == operation && save.Mission == mission)
            {
                return at;
            }
        }

        FAIL(std::format("MechCommander has no Operation {}, Mission {}", operation, mission));
        return -1;
    }

    /// <summary>A mission's place as the co-op room says it ("MechCommander · Skyhook, Mission 3").</summary>
    std::string WhereOf(int32_t mission)
    {
        const MCSaves::MCSave save = MCSaves::ReleaseMission(MCSaves::MCCampaign::Original, mission);
        REQUIRE(save.Read);
        return std::format("MechCommander · {}, Mission {}", save.OperationName, save.Mission);
    }

    /// <summary>The briefing map CHOOSE CAMPAIGN shows for a co-op campaign at mission <paramref name="mission"/>.</summary>
    std::string PictureOf(MCSaves::MCCampaign campaign, std::optional<int32_t> mission)
    {
        const MCSaves::MCSave save = MCSaves::ReleaseMission(campaign, mission);
        REQUIRE(save.Read);
        return MCRmlArt::MapSource(save.Scenario, std::nullopt);
    }

    /// <summary>A co-op campaign kept, as CHOOSE CAMPAIGN reads its row: its players, where it stands, when it was saved.</summary>
    std::string SeenRowOf(std::string_view players, const std::string& id)
    {
        const std::vector<MCCoopCopy> copies = MCCoopCampaign::Copies();
        const auto copy = std::ranges::find(copies, id, &MCCoopCopy::Id);
        REQUIRE(copy != copies.end());
        const MCSaves::MCSave save = MCSaves::ReleaseMission(MCSaves::MCCampaign::Original, copy->Mission);
        REQUIRE(save.Read);
        return std::format(RowSeenFormat, players, save.Operation, save.Mission, MCSaves::Game().DateText(copy->Saved));
    }

    /// <summary>The copy kept of campaign <paramref name="id"/> made as if saved <paramref name="ago"/>.</summary>
    void SavedAgo(const std::string& id, std::chrono::hours ago)
    {
        const std::filesystem::path file = MCFileSystem::Resolve(GamePath(SavePath, id, MCCoopCampaign::CopyExtension));
        std::filesystem::last_write_time(file, std::filesystem::file_time_type::clock::now() - ago);
    }

    /// <summary>The place of co-op campaign <paramref name="id"/> among CHOOSE CAMPAIGN's rows (its copy's saved first).</summary>
    int PlaceOf(const MCChooseCampaignWindow& choose, const std::string& id)
    {
        const std::vector<MCCoopRow>& rows = choose.Model().Rows();
        const auto row = std::ranges::find(rows, std::optional(id), &MCCoopRow::Id);
        REQUIRE(row != rows.end());
        return static_cast<int>(row - rows.begin());
    }

    /// <summary>MechCommander's co-op campaign <paramref name="id"/>, kept, as CHOOSE CAMPAIGN chooses it.</summary>
    MCCoopChoice KeptChoice(const std::string& id)
    {
        return MCCoopChoice{.Campaign = MCSaves::MCCampaign::Original, .Kept = id};
    }

    /// <summary>The words the room's well shows with nothing chosen.</summary>
    std::string WellWord(const MCRoomScreen& room)
    {
        const MCOptionalRef<Rml::ElementDocument> document = room.Document();
        REQUIRE(document.has_value());
        Rml::ElementList words;
        document->get().QuerySelectorAll(words, WellWords);
        const auto shown = std::ranges::find_if(words, [](Rml::Element* word) { return word->IsVisible(true); });
        return shown != words.end() ? Rml::StringUtilities::DecodeRml((*shown)->GetInnerRML()) : std::string();
    }

    /// <summary>The element with the keys' focus in <paramref name="screen"/>'s context; none without one.</summary>
    Rml::Element* Focused(const MCRmlScreen& screen)
    {
        const MCOptionalRef<Rml::ElementDocument> document = screen.Document();
        Rml::Context* context = document.has_value() ? document->get().GetContext() : nullptr;
        return context != nullptr ? context->GetFocusElement() : nullptr;
    }

    /// <summary>Whether the keys' focus is on one of the window's rows of kind <paramref name="kind"/>.</summary>
    bool FocusOn(const MCRmlScreen& screen, const char* kind)
    {
        Rml::Element* focused = Focused(screen);
        return focused != nullptr && focused->IsClassSet(kind);
    }

    /// <summary>The window's campaigns as it reads them, each with its missions (the release's own data's).</summary>
    std::vector<std::string> CampaignsSeen()
    {
        MCSaves& saves = MCSaves::Game();
        return {std::format(CampaignSeenFormat, "MechCommander",
                            saves.MissionsOf(MCSaves::MCCampaign::Original, std::nullopt)),
                std::format(CampaignSeenFormat, "Desperate Measures",
                            saves.MissionsOf(MCSaves::MCCampaign::Expansion, std::nullopt))};
    }
}

/// <summary>
/// Port-only (Redux HD; the workspace's SPEC-coop.md, "Hosting"): a room of three or two with nothing chosen offers its
/// host CHOOSE CAMPAIGN under CHOOSE MAP (the well's words naming both); a room of four or more never: CHOOSE MAP alone,
/// as before, and CHOOSE CAMPAIGN's window doesn't open there.
/// </summary>
TEST_CASE_ISOLATED("game: CHOOSE CAMPAIGN is offered in a room of two or three players, never four")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    std::optional<MCTestGame::PinnedSaves> pinned;
    StartRoomGame(pinned);
    MCTestGuest::OpenLan();

    for (const auto& [port, players] :
         {std::pair{ThreePort, RoomPlayers}, std::pair{PairPort, PairPlayers}, std::pair{MatchPort, MatchPlayers}})
    {
        const MCTest::Scope scope{std::format("a room of {}", players)};
        MCRoomScreen& room = HostRoom(port, players);
        const bool offered = players != MatchPlayers;
        CHECK_EQ(MCChooseCampaignModel::Offered(GlobalLog()->Room), offered);
        CHECK_EQ(MCRemadeTest::Visible(room, ChooseCampaignId), offered);
        CHECK(MCRemadeTest::Visible(room, ChooseMapId));
        CHECK_EQ(WellWord(room), offered ? NoCampaignWord : NoMapWord);
        Rml::Element* chooseMap = MCTestGuest::ElementOf(room, ChooseMapId);
        REQUIRE(chooseMap != nullptr);
        CHECK_EQ(chooseMap->IsClassSet(MainClass), !offered);
        CHECK_EQ(chooseMap->IsClassSet(PairClass), offered);

        if (!offered)
        {
            room.PressChooseCampaign();
            Settle();
            CHECK(!ChooseCampaignWindowShown());
        }

        MCTestGuest::PressInRoom("leave");
        REQUIRE(SettleUntil(MCTestGuest::OnLan));
    }
}

/// <summary>
/// Port-only (Redux HD; the workspace's SPEC-coop.md, "Hosting"): CHOOSE CAMPAIGN lists 1998's two campaigns under
/// MECHCOMMANDER GOLD (each with its authors and missions), MechCommander picked; at its right its co-op campaigns this
/// game keeps, newest first (its players over where it stands and when it was saved), then New campaign, the first
/// picked, with the briefing map of the mission it plays next. Up and Down pick a co-op campaign (its map with it), Left
/// and Right go between the lists; Desperate Measures has New campaign alone. Escape goes back, the room as it was.
/// </summary>
TEST_CASE_ISOLATED("game: CHOOSE CAMPAIGN lists the campaigns, their co-op campaigns newest first then a new one")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    std::optional<MCTestGame::PinnedSaves> pinned;
    StartRoomGame(pinned);
    const int32_t newerMission = MissionAt(NewerOperation, NewerOperationMission);
    const int32_t olderMission = MissionAt(OlderOperation, OlderOperationMission);
    const std::string older = MCTestGuest::KeepCoopCopy(MCSaves::MCCampaign::Original, TwoSeats, olderMission);
    SavedAgo(older, OlderCopyAgo);
    const std::string newer = MCTestGuest::KeepCoopCopy(MCSaves::MCCampaign::Original, ThreeSeats, newerMission);
    MCTestGuest::OpenLan();
    MCRoomScreen& room = HostRoom(RowsPort, RoomPlayers);
    REQUIRE(MCRemadeTest::Visible(room, ChooseCampaignId));
    Shot("coop_choose_b1");

    // MechCommander picked, its newest co-op campaign too: its next mission's map.
    room.PressChooseCampaign();
    Settle();
    MCChooseCampaignWindow& choose = ChooseShown();
    MCChooseCampaignWindow::MCSeen seen = choose.Seen();
    CHECK_EQ(seen.Campaigns, CampaignsSeen());
    CHECK_EQ(seen.PickedCampaign, 0);
    CHECK_EQ(seen.Title, "MechCommander");
    CHECK_EQ(seen.Authors, "FASA Interactive");
    CHECK_EQ(seen.Rows, (std::vector<std::string>{SeenRowOf("Fox, Ironside, Kestrel", newer),
                                                  SeenRowOf("Fox, Ironside", older), std::string(NewRow)}));
    CHECK_EQ(seen.PickedRow, 0);
    CHECK_EQ(seen.Picture, PictureOf(MCSaves::MCCampaign::Original, newerMission));
    CHECK(seen.CanChoose);
    CHECK(choose.Model().Choice() == KeptChoice(newer));
    CHECK(FocusOn(choose, CoopRowClass));
    Shot("coop_choose_b2");

    // Down: the older one, its map; Down: New campaign, the campaign's first mission's map; Up: the older again.
    MCScreenInput::RealKey(SDL_SCANCODE_DOWN);
    Settle();
    CHECK_EQ(choose.Seen().PickedRow, 1);
    CHECK_EQ(choose.Seen().Picture, PictureOf(MCSaves::MCCampaign::Original, olderMission));
    MCScreenInput::RealKey(SDL_SCANCODE_DOWN);
    Settle();
    CHECK_EQ(choose.Seen().PickedRow, 2);
    CHECK_EQ(choose.Seen().Picture, PictureOf(MCSaves::MCCampaign::Original, std::nullopt));
    CHECK(choose.Model().Choice() == MCCoopChoice{.Campaign = MCSaves::MCCampaign::Original});
    MCScreenInput::RealKey(SDL_SCANCODE_UP);
    Settle();
    CHECK_EQ(choose.Seen().PickedRow, 1);

    // Left: onto the campaigns; Desperate Measures: its own name, New campaign alone (the copies are MechCommander's).
    MCScreenInput::RealKey(SDL_SCANCODE_LEFT);
    Settle();
    REQUIRE(FocusOn(choose, CampaignRowClass));

    if (choose.Seen().PickedCampaign == 0)
    {
        MCScreenInput::RealKey(SDL_SCANCODE_DOWN);
        Settle();
    }

    seen = choose.Seen();
    CHECK_EQ(seen.PickedCampaign, 1);
    CHECK_EQ(seen.Title, "Desperate Measures");
    CHECK_EQ(seen.Rows, std::vector<std::string>{std::string(NewRow)});
    CHECK_EQ(seen.PickedRow, 0);
    CHECK_EQ(seen.Picture, PictureOf(MCSaves::MCCampaign::Expansion, std::nullopt));
    CHECK(choose.Model().Choice() == MCCoopChoice{.Campaign = MCSaves::MCCampaign::Expansion});
    Shot("coop_choose_b3");

    // Right: onto its co-op campaigns; Up there: MechCommander again (from the campaigns).
    MCScreenInput::RealKey(SDL_SCANCODE_RIGHT);
    Settle();
    CHECK(FocusOn(choose, CoopRowClass));
    MCScreenInput::RealKey(SDL_SCANCODE_LEFT);
    Settle();
    MCScreenInput::RealKey(SDL_SCANCODE_UP);
    Settle();
    CHECK_EQ(choose.Seen().PickedCampaign, 0);
    CHECK_EQ(choose.Seen().Rows.size(), size_t{3});

    // Escape: back to the room, nothing chosen.
    MCScreenInput::RealKey(SDL_SCANCODE_ESCAPE);
    Settle();
    CHECK(!ChooseCampaignWindowShown());
    CHECK(!MCCoopSession::Current().has_value());
    CHECK(!GlobalLog()->Room.HasMission());
    CHECK(MCRemadeTest::Visible(room, ChooseCampaignId));
}

/// <summary>
/// Port-only (Redux HD; the workspace's SPEC-coop.md, "Hosting"): more co-op campaigns kept than CHOOSE CAMPAIGN's list
/// shows: four rows inside the window, a fade at its foot while more lies below; the keys reach the last, the wheel
/// scrolls it back (MCTestGuest::CheckLongCoopList).
/// </summary>
TEST_CASE_ISOLATED("game: CHOOSE CAMPAIGN's co-op campaigns past four scroll inside the window")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    std::optional<MCTestGame::PinnedSaves> pinned;
    StartRoomGame(pinned);
    MCTestGuest::KeepCoopCopies(MCTestGuest::CoopListLongCopies, TwoSeats);
    MCTestGuest::OpenLan();
    MCRoomScreen& room = HostRoom(LongListPort, RoomPlayers);
    room.PressChooseCampaign();
    Settle();
    MCChooseCampaignWindow& choose = ChooseShown();
    REQUIRE(FocusOn(choose, CoopRowClass));
    MCTestGuest::CheckLongCoopList(choose, MCTestGuest::CoopListLongCopies + 1, [] { Settle(); });
    Shot("coop_choose_b4");

    MCScreenInput::RealKey(SDL_SCANCODE_ESCAPE);
    Settle();
    CHECK(!ChooseCampaignWindowShown());
}

/// <summary>
/// Port-only (Redux HD; the workspace's SPEC-coop.md, "Hosting"): in a LAN room of three with a guest, CHOOSE CAMPAIGN's
/// New campaign makes it the co-op room: LAN · CO-OP, its needs co-op's, the guest asking for a seat sat in the new
/// campaign's second; CHOOSE MAP never shows there (nor opens), CHANGE does, the room's campaign kept as its copy.
/// </summary>
TEST_CASE_ISOLATED("game: CHOOSE CAMPAIGN's New campaign makes a LAN room co-op, its guest seated")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    std::optional<MCTestGame::PinnedSaves> pinned;
    StartRoomGame(pinned);
    MCTestGuest::OpenLan();
    MCRoomScreen& room = HostRoom(NewCampaignPort, RoomPlayers);
    const std::unique_ptr<Guest> ironside = JoinRoom(NewCampaignPort, IronsideName);

    // No co-op campaign kept: MechCommander's New campaign alone, picked; CHOOSE.
    MCTestGuest::PressInRoom(ChooseCampaignId);
    MCChooseCampaignWindow& choose = ChooseShown();
    CHECK_EQ(choose.Seen().Rows, std::vector<std::string>{std::string(NewRow)});
    choose.PressChoose();
    Settle();
    CHECK(!ChooseCampaignWindowShown());
    REQUIRE(MCCoopSession::Current().has_value());
    CHECK(Session().Hosting);
    CHECK_EQ(MultiPlayer()->RoomNeeds.Features, MCCoopNeeds);

    // Ironside asks for a seat: the new campaign's second, dealt in.
    AnswerAndAsk(*ironside, MCTestGuest::CoopSecretFor(IronsideSeat));
    CHECK_EQ(Session().Campaign.SeatOf(ironside->Id()), std::optional(IronsideSeat));
    REQUIRE(SettleUntil([&room] { return room.Coop().Seen().Shown; }));
    const MCCoopRoomView::MCSeen seen = room.Coop().Seen();
    REQUIRE(seen.Seats.size() > IronsideSeat);
    CHECK(seen.Seats[0].starts_with(std::format("1 | {} | Host | ", HostName)));
    CHECK(seen.Seats[IronsideSeat].starts_with(std::format("2 | {} |  | ", IronsideName)));
    CHECK(seen.Waiting.empty());
    CHECK_EQ(seen.Where, WhereOf(0));
    CHECK_EQ(room.Seen().Eyebrow, "LAN · Co-op");
    CHECK(MCChooseCampaignModel::RoomsChoice() == KeptChoice(Session().Campaign.Id));
    CHECK(SettleUntil([&room] { return room.Seen().CanBegin; }));

    // A co-op room: no CHOOSE MAP (its press does nothing), no CHOOSE CAMPAIGN; CHANGE under the mission.
    CHECK(!MCRemadeTest::Visible(room, ChooseMapId));
    CHECK(!MCRemadeTest::Visible(room, ChangeMapId));
    CHECK(!MCRemadeTest::Visible(room, ChooseCampaignId));
    CHECK(MCRemadeTest::Visible(room, ChangeCampaignId));
    room.PressChooseMap();
    Settle();
    CHECK(!ChooseMapWindowShown());
}

/// <summary>
/// Port-only (Redux HD; the workspace's SPEC-coop.md, "Hosting" and "Joining"): CHOOSE CAMPAIGN's Enter on a co-op
/// campaign kept whose seats hold no seat for a guest's key: the room plays it, the guest waiting under NOT IN A SEAT.
/// </summary>
TEST_CASE_ISOLATED("game: CHOOSE CAMPAIGN on a kept campaign leaves a guest it keeps no seat for waiting")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    std::optional<MCTestGame::PinnedSaves> pinned;
    StartRoomGame(pinned);
    const int32_t newerMission = MissionAt(NewerOperation, NewerOperationMission);
    const std::string kept = MCTestGuest::KeepCoopCopy(MCSaves::MCCampaign::Original, TwoSeats, newerMission);
    MCTestGuest::OpenLan();
    MCRoomScreen& room = HostRoom(WaitingPort, RoomPlayers);
    const std::unique_ptr<Guest> talon = JoinRoom(WaitingPort, TalonName);

    // The kept one picked first; Enter chooses it.
    MCTestGuest::PressInRoom(ChooseCampaignId);
    MCChooseCampaignWindow& choose = ChooseShown();
    CHECK_EQ(choose.Seen().Rows, (std::vector<std::string>{SeenRowOf("Fox, Ironside", kept), std::string(NewRow)}));
    REQUIRE(choose.Model().Choice() == KeptChoice(kept));
    MCScreenInput::RealKey(SDL_SCANCODE_RETURN);
    Settle();
    CHECK(!ChooseCampaignWindowShown());
    REQUIRE(MCCoopSession::Current().has_value());
    CHECK_EQ(Session().Campaign.Id, kept);

    // Talon, new to it, waits for the host to seat them.
    AnswerAndAsk(*talon, MCTestGuest::CoopSecretFor(NewcomerKeySeat));
    CHECK(!Session().Campaign.SeatOf(talon->Id()).has_value());
    const MCCoopRoomView::MCSeen seen = room.Coop().Seen();
    CHECK_EQ(seen.Waiting, std::vector<std::string>{std::string(TalonName)});
    CHECK_EQ(seen.Where, WhereOf(newerMission));
    CHECK(!room.Seen().CanBegin);
}

/// <summary>
/// Port-only (Redux HD; the workspace's SPEC-coop.md, "Hosting"): a co-op room's host's CHANGE opens CHOOSE CAMPAIGN on
/// the room's campaign; CHOOSE on it leaves the room as it is, its players in their seats; another chosen switches the
/// room to it, its mission shown, and its players asking again sit by their keys.
/// </summary>
TEST_CASE_ISOLATED("game: a co-op room's CHANGE switches it to another kept campaign, its players seated by key")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    std::optional<MCTestGame::PinnedSaves> pinned;
    StartRoomGame(pinned);
    const int32_t newerMission = MissionAt(NewerOperation, NewerOperationMission);
    const int32_t olderMission = MissionAt(OlderOperation, OlderOperationMission);
    const std::string first = MCTestGuest::KeepCoopCopy(MCSaves::MCCampaign::Original, ThreeSeats, newerMission);
    SavedAgo(first, OlderCopyAgo);
    const std::string second = MCTestGuest::KeepCoopCopy(MCSaves::MCCampaign::Original, TwoSeats, olderMission);
    MCTestGuest::OpenLan();
    MCRoomScreen& room = HostRoom(ChangePort, RoomPlayers);
    const std::unique_ptr<Guest> ironside = JoinRoom(ChangePort, IronsideName);

    // The older one (the second row) chosen; Ironside sits in their seat by key. (The room's campaign kept as it plays
    // it: its copy saved now, the newest.)
    MCTestGuest::PressInRoom(ChooseCampaignId);
    MCChooseCampaignWindow& choose = ChooseShown();
    REQUIRE_EQ(PlaceOf(choose, first), 1);
    choose.PickRow(1);
    REQUIRE(choose.Model().Choice() == KeptChoice(first));
    choose.PressChoose();
    Settle();
    REQUIRE(MCCoopSession::Current().has_value());
    REQUIRE_EQ(Session().Campaign.Id, first);
    AnswerAndAsk(*ironside, MCTestGuest::CoopSecretFor(IronsideSeat));
    CHECK_EQ(Session().Campaign.SeatOf(ironside->Id()), std::optional(IronsideSeat));
    CHECK_EQ(room.Coop().Seen().Where, WhereOf(newerMission));

    // CHANGE: the room's campaign picked; CHOOSE on it: the room as it was, Ironside's ask and seat kept.
    REQUIRE(MCRemadeTest::Visible(room, ChangeCampaignId));
    MCTestGuest::PressInRoom(ChangeCampaignId);
    MCChooseCampaignWindow& change = ChooseShown();
    CHECK_EQ(change.Seen().PickedCampaign, 0);
    CHECK_EQ(change.Seen().PickedRow, PlaceOf(change, first));
    CHECK(MCChooseCampaignModel::RoomsChoice() == KeptChoice(first));
    CHECK(change.Model().Choice() == MCChooseCampaignModel::RoomsChoice());
    const uint32_t serial = Session().Campaign.Serial;
    change.PressChoose();
    Settle();
    CHECK_EQ(Session().Campaign.Id, first);
    CHECK_EQ(Session().Campaign.Serial, serial);
    CHECK(Session().Asked(ironside->Id()));
    CHECK_EQ(Session().Campaign.SeatOf(ironside->Id()), std::optional(IronsideSeat));

    // CHANGE again, the newer one chosen: the room plays it, its mission shown; Ironside asks again and sits at once.
    const std::string packet = GlobalLog()->Room.MissionFile;
    ironside->HoldFileAnswers();
    MCTestGuest::PressInRoom(ChangeCampaignId);
    REQUIRE(ChooseCampaignWindowShown());
    change.PickRow(PlaceOf(change, second));
    REQUIRE(change.Model().Choice() == KeptChoice(second));
    change.PressChoose();
    REQUIRE(SettleUntil([&second] { return Session().Campaign.Id == second; }));
    AnswerAndAsk(*ironside, MCTestGuest::CoopSecretFor(IronsideSeat), packet);
    CHECK_EQ(Session().Campaign.SeatOf(ironside->Id()), std::optional(IronsideSeat));
    REQUIRE(SettleUntil([&room, olderMission] { return room.Coop().Seen().Where == WhereOf(olderMission); }));
    const MCCoopRoomView::MCSeen seen = room.Coop().Seen();
    REQUIRE(seen.Seats.size() > IronsideSeat);
    CHECK(seen.Seats[IronsideSeat].starts_with(std::format("2 | {} |  | ", IronsideName)));
    CHECK(seen.Waiting.empty());
    CHECK(SettleUntil([&room] { return room.Seen().CanBegin; }));
}

namespace
{
    /// <summary>
    /// Co-op campaign <paramref name="id"/>'s copy kept again, a save newer, with no engine in any 'Mech past the first
    /// seat's: its facts read, but its load refuses it once the first seat is in.
    /// </summary>
    void KeepWithoutEngines(const std::string& id)
    {
        std::expected<MCCoopCampaign, std::string> campaign = MCCoopCampaign::ReadCopy(id).and_then(
            [](const std::vector<uint8_t>& copy) { return MCCoopCampaign::FromImage(copy); });
        REQUIRE(campaign.has_value());

        for (const MCCoopSeat& seat : campaign->Seats | std::views::drop(1))
        {
            for (const MCLogMechList& mechs :
                 {std::cref(*seat.Company.ForceMechList), std::cref(*seat.Company.MechList)})
            {
                for (const std::shared_ptr<MCLogMech>& mech : mechs.Mechs)
                {
                    std::erase_if(mech->Inventory->Items, [](const std::shared_ptr<MCLogInventoryItem>& item)
                                  { return MasterComponentList[item->MasterID].Form == MCComponentForm::Engine; });
                }
            }
        }

        campaign->Serial++;
        const std::expected<std::vector<uint8_t>, std::string> image = campaign->Image();
        REQUIRE(image.has_value());
        REQUIRE_EQ(MCCoopCampaign::KeepCopy(*image), MCCoopKept::Kept);
        // As the main menu leaves the game (MCTestGuest::KeepCoopCopy).
        GlobalLog()->CurrentMission = -1;
    }

    /// <summary>The co-op campaigns this game keeps, each with its copy's serial.</summary>
    std::map<std::string, uint32_t> CopiesKept()
    {
        std::map<std::string, uint32_t> kept;

        for (const MCCoopCopy& copy : MCCoopCampaign::Copies())
        {
            kept.emplace(copy.Id, copy.Serial);
        }

        return kept;
    }

    /// <summary>
    /// A folder where the room packet of 1998's campaign's mission <paramref name="mission"/> (its index) goes: it can't
    /// be written, as on a full disk. (A packet there goes first: the pinned saves have those of the tests before this one.)
    /// The folder.
    /// </summary>
    std::filesystem::path BlockPacket(int32_t mission)
    {
        const MCSaves::MCSave save = MCSaves::ReleaseMission(MCSaves::MCCampaign::Original, mission);
        REQUIRE(save.Read);
        const std::filesystem::path packet =
            MCFileSystem::ResolveWrite(GamePath(SavePath, MCCoopRoom::PacketName(save.Scenario), MCMatchMapExtension));
        std::filesystem::remove(packet);
        REQUIRE(std::filesystem::create_directory(packet));
        return packet;
    }
}

/// <summary>
/// Port fix (Redux HD): a CHANGE that fails (the disk doesn't take the new mission's room packet, or the campaign isn't
/// read whole) leaves the room on the campaign it plays, its mission, its players seated and its start as they were, and
/// the copies kept as they were; the same campaign chosen again fails again. Red before: the room held the new campaign
/// over the old one's mission, and the second CHOOSE said it was fine; then the game stayed at the new campaign's
/// mission, so the host's next seat move was refused, and the failed campaign's save was kept (a new one more each time).
/// </summary>
TEST_CASE_ISOLATED("game: a co-op room's CHANGE that fails leaves the room on the campaign it plays")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    std::optional<MCTestGame::PinnedSaves> pinned;
    StartRoomGame(pinned);
    const int32_t playedMission = MissionAt(NewerOperation, NewerOperationMission);
    const int32_t otherMission = MissionAt(OlderOperation, OlderOperationMission);
    const std::string played = MCTestGuest::KeepCoopCopy(MCSaves::MCCampaign::Original, ThreeSeats, playedMission);
    const std::string other = MCTestGuest::KeepCoopCopy(MCSaves::MCCampaign::Original, TwoSeats, otherMission);
    const std::string unread = MCTestGuest::KeepCoopCopy(MCSaves::MCCampaign::Original, TwoSeats, otherMission);
    KeepWithoutEngines(unread);
    MCTestGuest::OpenLan();
    MCRoomScreen& room = HostRoom(FailedChangePort, RoomPlayers);
    const std::unique_ptr<Guest> ironside = JoinRoom(FailedChangePort, IronsideName);
    REQUIRE(MCChooseCampaignModel::Host(KeptChoice(played)));
    AnswerAndAsk(*ironside, MCTestGuest::CoopSecretFor(IronsideSeat));
    REQUIRE_EQ(Session().Campaign.SeatOf(ironside->Id()), std::optional(IronsideSeat));
    REQUIRE(SettleUntil([&room] { return room.Seen().CanBegin; }));
    const std::string packet = GlobalLog()->Room.MissionFile;
    const int32_t planet = CurPlanet;
    REQUIRE_EQ(GlobalLog()->CurrentMission, playedMission);
    BlockPacket(otherMission);
    BlockPacket(0);
    size_t seat = IronsideSeat;

    // The other campaign twice; one whose load is refused with its first seat in; a new one.
    for (const MCCoopChoice& choice : {KeptChoice(other), KeptChoice(other), KeptChoice(unread),
                                       MCCoopChoice{.Campaign = MCSaves::MCCampaign::Original}})
    {
        const MCTest::Scope scope(!choice.Kept.has_value() ? "a new campaign"
                                  : *choice.Kept == unread ? "a campaign whose load is refused"
                                                           : "a campaign whose packet isn't written");
        const std::map<std::string, uint32_t> copies = CopiesKept();
        CHECK(!MCChooseCampaignModel::Host(choice));
        Settle();
        CHECK_EQ(Session().Campaign.Id, played);
        CHECK_EQ(GlobalLog()->Room.MissionFile, packet);
        CHECK_EQ(room.Coop().Seen().Where, WhereOf(playedMission));
        CHECK_EQ(Session().Campaign.SeatOf(ironside->Id()), std::optional(seat));
        CHECK(room.Seen().CanBegin);
        CHECK_EQ(GlobalLog()->CurrentMission, playedMission);
        CHECK_EQ(CurPlanet, planet);
        CHECK(CopiesKept() == copies);

        // The host's next seat move, Ironside to the other of the two seats: done, and saved.
        seat = seat == IronsideSeat ? KestrelSeat : IronsideSeat;
        CHECK(room.Coop().PressSeat(ironside->Id(), static_cast<int>(seat + 1)));
        CHECK_EQ(Session().Campaign.SeatOf(ironside->Id()), std::optional(seat));
        REQUIRE(SettleUntil([&room] { return room.Seen().CanBegin; }));
    }
}

namespace
{
    /// <summary>
    /// This game started by its launcher (-host) as the host of a room of <see cref="LauncherPlayers"/> on
    /// <paramref name="port"/>, as Fox, its saves the test's own: the room.
    /// </summary>
    MCRoomScreen& HostLaunchedRoom(std::string_view port, std::optional<MCTestGame::PinnedSaves>& pinned)
    {
        REQUIRE(MCTestGame::StartLobby(
            std::format("-host -port {} -player {} -maxplayers {}", port, HostName, LauncherPlayers)));
        REQUIRE(LaunchedFromLobby);
        pinned.emplace();
        REQUIRE(SettleUntil(MCTestGuest::InRoom));
        Settle();
        CHECK_EQ(GlobalLog()->Room.Most(), LauncherPlayers);
        return RoomShown();
    }

    /// <summary>Whether <paramref name="room"/> offers CHOOSE CAMPAIGN, its model and its button alike.</summary>
    bool OffersCampaign(const MCRoomScreen& room)
    {
        const bool offered = MCChooseCampaignModel::Offered(GlobalLog()->Room);
        CHECK_EQ(MCRemadeTest::Visible(room, ChooseCampaignId), offered);
        return offered;
    }

    /// <summary>CHOOSE CAMPAIGN's New campaign chosen in the room.</summary>
    void ChooseNewCampaign()
    {
        MCTestGuest::PressInRoom(ChooseCampaignId);
        ChooseShown().PressChoose();
        Settle();
        CHECK(!ChooseCampaignWindowShown());
    }

    /// <summary>The room's dialog says <paramref name="text"/>, and nothing after its OK.</summary>
    void CheckRoomSays(std::string_view text)
    {
        CHECK_EQ(MCTestGuest::DialogText(), std::string(text));
        REQUIRE(MCRmlDialogs::Shown());
        MCRmlDialogs::Dialog()->PressMain();
        REQUIRE(SettleUntil([] { return MCTestGuest::DialogText().empty(); }));
    }

    /// <summary>
    /// Whether <paramref name="name"/>'s game, looking for the room on <paramref name="port"/> as a launcher's guest or
    /// LAN's list does, finds it to join and is let in (it leaves again).
    /// </summary>
    bool LetIn(std::string_view port, std::string_view name)
    {
        Guest guest(std::string(name), MCMatchRule::Supported);
        guest.SayItHas(MCMatchFeature::Supported);
        return guest.Join(*MultiPlayer()->SessionManager->DirectPlay, std::format(HostAddressFormat, port));
    }
}

/// <summary>
/// Port-only (Redux HD; the workspace's SPEC-coop.md, "Hosting"): a launcher's room is as big as its launcher makes it
/// (six, unless its host changes it there), so it offers its host CHOOSE CAMPAIGN by who is in: alone, with one guest and
/// with two; not with three, and again once one of them has left. Red before: never in a room of six.
/// </summary>
TEST_CASE_ISOLATED("game: a launcher's room for six offers CHOOSE CAMPAIGN while three players or fewer are in")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    std::optional<MCTestGame::PinnedSaves> pinned;
    MCRoomScreen& room = HostLaunchedRoom(LauncherOfferPort, pinned);
    CHECK(OffersCampaign(room));
    CHECK_EQ(WellWord(room), NoCampaignWord);
    const std::unique_ptr<Guest> ironside = JoinRoom(LauncherOfferPort, IronsideName);
    CHECK(OffersCampaign(room));
    const std::unique_ptr<Guest> kestrel = JoinRoom(LauncherOfferPort, KestrelName);
    CHECK(OffersCampaign(room));

    // The fourth: it goes, and its press does nothing.
    const std::unique_ptr<Guest> talon = JoinRoom(LauncherOfferPort, TalonName);
    CHECK(!OffersCampaign(room));
    CHECK_EQ(WellWord(room), NoMapWord);
    room.PressChooseCampaign();
    Settle();
    CHECK(!ChooseCampaignWindowShown());

    talon->Leave();
    CHECK(SettleUntil([&room] { return MCRemadeTest::Visible(room, ChooseCampaignId); }));
    CHECK(OffersCampaign(room));
}

/// <summary>
/// Port-only (Redux HD; the workspace's SPEC-coop.md, "Hosting"): a fourth player into a launcher's room while its host
/// chooses a campaign: CHOOSE is refused, saying why, the room as it was: no campaign, its size, its host's place.
/// </summary>
TEST_CASE_ISOLATED("game: a campaign chosen in a launcher's room as a fourth player came in is refused, saying why")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    std::optional<MCTestGame::PinnedSaves> pinned;
    MCRoomScreen& room = HostLaunchedRoom(LauncherFourthPort, pinned);
    const uint32_t host = MultiPlayer()->SessionManager->MyPlayerID;
    GlobalLog()->Room.Assign(host, MCRoomModel::Team2, 1);
    const std::unique_ptr<Guest> ironside = JoinRoom(LauncherFourthPort, IronsideName);
    const std::unique_ptr<Guest> kestrel = JoinRoom(LauncherFourthPort, KestrelName);
    MCTestGuest::PressInRoom(ChooseCampaignId);
    MCChooseCampaignWindow& choose = ChooseShown();
    const std::unique_ptr<Guest> talon = JoinRoom(LauncherFourthPort, TalonName);
    REQUIRE(ChooseCampaignWindowShown());
    choose.PressChoose();
    Settle();
    CHECK(!MCCoopSession::Current().has_value());
    CHECK_EQ(GlobalLog()->Room.Most(), LauncherPlayers);
    CHECK_EQ(GlobalLog()->Room.Team2Players[1], host);
    CheckRoomSays("Co-op is for three players at most.");

    // It takes a fifth as before.
    CHECK(LetIn(LauncherFourthPort, "Wolf"));
}

/// <summary>
/// Port-only (Redux HD; the workspace's SPEC-coop.md, "The room and the door"): a campaign chosen in a launcher's room of
/// six makes it a room for three: a fourth is let in no more, one of the three who dropped is. A campaign that can't be
/// hosted leaves the room for six, saying so.
/// </summary>
TEST_CASE_ISOLATED("game: a campaign chosen in a launcher's room for six makes it a room for three")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    std::optional<MCTestGame::PinnedSaves> pinned;
    MCRoomScreen& room = HostLaunchedRoom(LauncherLimitPort, pinned);
    const std::unique_ptr<Guest> ironside = JoinRoom(LauncherLimitPort, IronsideName);
    std::unique_ptr<Guest> kestrel = JoinRoom(LauncherLimitPort, KestrelName);

    // The campaign's room packet can't be written: it isn't hosted, and the room takes a fourth as before.
    const std::filesystem::path blocked = BlockPacket(0);
    ChooseNewCampaign();
    CHECK(!MCCoopSession::Current().has_value());
    CHECK_EQ(GlobalLog()->Room.Most(), LauncherPlayers);
    CheckRoomSays("MechCommander's co-op campaign couldn't be hosted.");
    CHECK(LetIn(LauncherLimitPort, TalonName));
    REQUIRE(SettleUntil([] { return GlobalLog()->Room.PlayersIn() == RoomPlayers; }));
    REQUIRE(std::filesystem::remove(blocked));

    ChooseNewCampaign();
    REQUIRE(MCCoopSession::Current().has_value());
    CHECK_EQ(MultiPlayer()->RoomNeeds.Features, MCCoopNeeds);
    CHECK_EQ(GlobalLog()->Room.Most(), RoomPlayers);
    CHECK_EQ(room.Seen().Facts, std::string("3 of 3 players"));
    CHECK(!LetIn(LauncherLimitPort, TalonName));
    AnswerAndAsk(*ironside, MCTestGuest::CoopSecretFor(IronsideSeat));
    AnswerAndAsk(*kestrel, MCTestGuest::CoopSecretFor(KestrelSeat));

    // One of the three drops and comes back to their seat; there's a place for no other.
    kestrel->Leave();
    REQUIRE(SettleUntil([] { return GlobalLog()->Room.PlayersIn() < RoomPlayers; }));
    kestrel = JoinRoom(LauncherLimitPort, KestrelName);
    CHECK(!LetIn(LauncherLimitPort, TalonName));
    AnswerAndAsk(*kestrel, MCTestGuest::CoopSecretFor(KestrelSeat));
    CHECK_EQ(Session().Campaign.SeatOf(kestrel->Id()), std::optional(KestrelSeat));
    CHECK_EQ(GlobalLog()->Room.Most(), RoomPlayers);
}

/// <summary>
/// Port fix (Redux HD; the workspace's SPEC-coop.md, "Hosting"): a campaign called off in a launcher's room, a guest's game
/// without its mission (the original game's), is let go of as the host chooses a match's map: the room is for six again,
/// its guest stays on Team 2 and it can start. Red before: it stayed for three, the guest was put back on Team 1 and the
/// start waited for a seat nobody would ask for.
/// </summary>
TEST_CASE_ISOLATED(
    "game: a launcher's room whose campaign was called off is a match's again once its host chooses a map")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    std::optional<MCTestGame::PinnedSaves> pinned;
    const MCRoomScreen& shown = HostLaunchedRoom(LauncherCalledOffPort, pinned);
    MCRoomModel& room = GlobalLog()->Room;
    const std::unique_ptr<Guest> ironside = JoinRoom(LauncherCalledOffPort, IronsideName, false);
    ChooseNewCampaign();
    REQUIRE(MCCoopSession::Current().has_value());
    REQUIRE_EQ(room.Most(), RoomPlayers);

    // Ironside's game hasn't the campaign's mission: the host is told whose, and its OK calls the campaign off.
    ironside->AnswerFiles(NoFile);
    ironside->ReleaseFileAnswers();
    REQUIRE(SettleUntil([] { return MCTestGuest::DialogText().ends_with(IronsideName); }));
    MCTestGuest::PressDialogOk();
    REQUIRE(!room.HasMission());

    // A match's map, which Ironside's game has, and the two on a side each.
    ironside->AnswerFiles(MCMissionDataHash(GamePath(SavePath, MatchMap, MCMatchMapExtension)));
    room.ChooseMission(MatchMap);
    REQUIRE(SettleUntil([&ironside] { return ironside->MissionsLoaded() == 1 && MCTestGuest::DialogText().empty(); }));
    room.Assign(MultiPlayer()->SessionManager->MyPlayerID, MCRoomModel::Team1, 0);
    room.Assign(ironside->Id(), MCRoomModel::Team2, 0);
    Settle();
    CHECK(!MCCoopSession::Current().has_value());
    CHECK_EQ(room.Team2Players[0], ironside->Id());
    CHECK(shown.Seen().CanBegin);
    CHECK_EQ(room.Most(), LauncherPlayers);

    // It takes a fourth again.
    const std::unique_ptr<Guest> kestrel = JoinRoom(LauncherCalledOffPort, KestrelName);
    CHECK(LetIn(LauncherCalledOffPort, TalonName));
}

/// <summary>
/// Port-only (Redux HD; the workspace's SPEC-coop.md, "Hosting"): a guest whose game lacks co-op (an older build's) in a
/// room CHOOSE CAMPAIGN makes co-op is told of as for a map it can't play: the host is told to have it upgrade, and the
/// start waits.
/// </summary>
TEST_CASE_ISOLATED("game: a co-op room tells its host to have a guest without co-op upgrade")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    std::optional<MCTestGame::PinnedSaves> pinned;
    StartRoomGame(pinned);
    MCTestGuest::OpenLan();
    MCRoomScreen& room = HostRoom(OlderGamePort, RoomPlayers);
    const std::unique_ptr<Guest> talon = JoinRoom(OlderGamePort, TalonName, false);
    room.PressChooseCampaign();
    Settle();
    ChooseShown().PressChoose();
    Settle();
    REQUIRE(MCCoopSession::Current().has_value());
    AnswerPacket(*talon);
    CHECK(SettleUntil([] { return !GlobalLog()->Room.MapHeldLine().empty(); }));
    CHECK_EQ(GlobalLog()->Room.MapHeldLine(), std::format("Tell {} to upgrade for this map's co-op.", TalonName));
    CHECK(!GlobalLog()->Room.CanStart);
    CHECK(!room.Seen().CanBegin);
}
