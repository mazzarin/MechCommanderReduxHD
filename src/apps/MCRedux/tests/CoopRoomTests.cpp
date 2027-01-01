#include "stdafx.h"
#include "ClassicStage.h"
#include "MCCoopHostSide.h"
#include "MCMenusPictures.h"
#include "MCScratchFolder.h"
#include "MCRefusedNames.h"
#include "MCTest.h"
#include "MCTestGuest.h"
#include "MCTwoGames.h"
#include "NamedBuilding.h"
#include "RemadeScreens.h"
#include "ScreenInput.h"
#include "TestGame.h"
#include "abl/MCAblRoutineList.h"
#include "gui/MCGuiGlobals.h"
#include "gui/MCScreenChange.h"
#include "iface/MCTacticalInterface.h"
#include "lib/MCFirstUse.h"
#include "lib/MCFitIniFile.h"
#include "lib/MCPacketFile.h"
#include "lib/MCRandomId.h"
#include "lib/MCSha256.h"
#include "linkup/MCFidpMessage.h"
#include "linkup/MCFidpPlayer.h"
#include "linkup/MCSessionManager.h"
#include "logistics/MCChatView.h"
#include "logistics/MCCoopOrders.h"
#include "logistics/MCCampaignClassic.h"
#include "logistics/MCCampaignMenu.h"
#include "logistics/MCClassicTokens.h"
#include "logistics/MCCoopCampaign.h"
#include "logistics/MCCoopRoom.h"
#include "logistics/MCCoopRoomModel.h"
#include "logistics/MCCoopRoomView.h"
#include "logistics/MCComStar.h"
#include "logistics/MCCoopSession.h"
#include "logistics/MCDeploy.h"
#include "logistics/MCGamesScreen.h"
#include "logistics/MCLogChat.h"
#include "logistics/MCLogisticsTabs.h"
#include "logistics/MCMainMenuModel.h"
#include "logistics/MCMenuScreens.h"
#include "logistics/MCMechBay.h"
#include "logistics/MCMissionLogisticsBridge.h"
#include "logistics/MCPlanningActions.h"
#include "logistics/MCMatchMaps.h"
#include "logistics/MCPurMechList.h"
#include "logistics/MCPurPilotList.h"
#include "logistics/MCPurVehicleList.h"
#include "logistics/MCRoomScreen.h"
#include "logistics/MCSaves.h"
#include "logistics/MCStore.h"
#include "logistics/MCTradeTab.h"
#include "logistics/MCUnitLimits.h"
#include "main/MCInventoryList.h"
#include "main/MCLogMech.h"
#include "main/MCLogMechList.h"
#include "main/MCForceMessages.h"
#include "main/MCLogVehicle.h"
#include "main/MCLogVehicleList.h"
#include "main/MCLogWarrior.h"
#include "main/MCLogWarriorList.h"
#include "main/MCLogistics.h"
#include "main/MCLogisticsShared.h"
#include "main/MCPrefs.h"
#include "main/MCSystemConfig.h"
#include "main/MCWeaponBans.h"
#include "mission/MCCoopIds.h"
#include "mission/MCCoopMission.h"
#include "mission/MCScenario.h"
#include "network/MCGameDataHash.h"
#include "network/MCInternetCopy.h"
#include "network/MCCoopListing.h"
#include "network/MCCoopSeatMessages.h"
#include "network/MCGamesList.h"
#include "network/MCMatchFeatures.h"
#include "network/MCMultiPlayer.h"
#include "network/MCMultiPlayerHandlers.h"
#include "network/MCRoomEnd.h"
#include "object/MCGroupMoves.h"
#include "object/MCMasterComponent.h"
#include "object/MCMechWarrior.h"
#include "object/MCForces.h"
#include "object/MCMover.h"
#include "object/MCMoverGroup.h"
#include "platform/MCDisplay.h"
#include "platform/MCFileSystem.h"
#include "platform/MCInput.h"
#include "platform/MCPresenter.h"
#include "sound/MCPilotVoices.h"
#include "sound/MCSoundSystem.h"
#include "sprite/MCHdArt.h"
#include "sprite/MCSceneLights.h"
#include "sprite/MCWeather.h"
#include "ui/MCMenusStyle.h"
#include "ui/MCRmlClassic.h"
#include "ui/MCRmlDialog.h"
#include "ui/MCRmlFlow.h"
#include "ui/MCRmlGameFonts.h"
#include "ui/MCRmlKit.h"
#include "ui/MCRmlLayer.h"
#include "ui/MCRmlMenus.h"

#include <RmlUi/Core/Element.h>
#include <RmlUi/Core/ElementDocument.h>

#include <tuple>

// Port-only (Redux HD; the workspace's SPEC-coop.md, "Joining"): the co-op campaign's room, its host's and its guests':
// SEATS, NOT IN A SEAT and the host's seat buttons, the mission from its briefing, DIFFICULTY; a returning player seated
// by key at once, a newcomer waiting until the host seats them. With --coop-room-shots 1 and --shots <folder> the host's
// room, a guest's and a newcomer's waiting are saved at 1920x1080.

using MCCoopHostSide::AsGuestTold;
using MCCoopHostSide::HostElsewhere;
using MCTestGuest::Guest;
using MCTestGuest::Settle;
using MCTestGuest::SettleUntil;

namespace
{
    constexpr std::string_view RoomGameName = "Saturday campaign";
    constexpr int32_t RoomPlayers = 3;
    constexpr std::string_view HostName = "Fox";
    constexpr std::string_view IronsideName = "Ironside";
    constexpr std::string_view KestrelName = "Kestrel";
    constexpr std::string_view TalonName = "Talon";
    constexpr std::array<std::string_view, 3> ThreeSeats = {HostName, IronsideName, KestrelName};
    constexpr std::array<std::string_view, 2> TwoSeats = {HostName, IronsideName};
    /// <summary>The campaign's mission the rooms play (its index in 1998's campaign).</summary>
    constexpr int32_t RoomMission = 5;
    /// <summary>The seats of the campaign kept: Fox's (this game's), Ironside's and Kestrel's.</summary>
    constexpr size_t IronsideSeat = 1;
    constexpr size_t KestrelSeat = 2;
    /// <summary>A key the campaign keeps no seat for: a newcomer's.</summary>
    constexpr size_t NewcomerKeySeat = 7;
    constexpr std::string_view HostAddressFormat = "127.0.0.1:{}";
    /// <summary>The rooms' ports (29055-29084 are other two-game tests').</summary>
    constexpr std::string_view SeatsPort = "29085";
    constexpr std::string_view NewcomerPort = "29086";
    constexpr std::string_view NewSeatPort = "29087";
    constexpr std::string_view GuestPort = "29088";
    constexpr std::string_view WaitingGuestPort = "29089";
    constexpr std::string_view NewerCopyPort = "29091";
    constexpr std::string_view PrintPort = "29093";
    constexpr std::string_view LoneExitPort = "29094";
    /// <summary>Port-only (the r16 review): the room of the guest's order the host's disk can't save.</summary>
    constexpr std::string_view OrderBlockedPort = "29318";
    constexpr std::string_view HostBlockedPort = "29425";
    constexpr std::string_view ReadyBuyPort = "29411";
    constexpr std::string_view DropToldPort = "29412";
    constexpr std::string_view ThirdLancePort = "29416";
    constexpr std::string_view WinWholePort = "29472";
    constexpr std::string_view WinVehiclePort = "29473";
    constexpr std::string_view UnlistedVehiclePort = "29499";
    constexpr std::string_view BoughtVehiclePort = "29501";
    constexpr std::string_view UnlistedMechPort = "29503";
    constexpr std::string_view BusyHandPort = "29505";
    constexpr std::string_view LateStatePort = "29510";
    constexpr std::string_view UnreadPagesPort = "29515";
    constexpr std::string_view OrdersByRowPort = "29474";
    constexpr std::string_view ReplacePort = "29601";
    constexpr std::string_view UnkeptCopyPort = "29602";
    constexpr std::string_view OwnLinePort = "29603";
    constexpr std::string_view NumbersPort = "29475";
    constexpr std::string_view BoughtPort = "29481";
    constexpr std::string_view MovedSeatPort = "29477";
    constexpr std::string_view ArrivedPort = "29478";
    constexpr std::string_view LastMechPort = "29479";
    constexpr std::string_view SameListPort = "29480";
    constexpr std::string_view TopUpPort = "29604";
    constexpr std::string_view PilotPort = "29605";
    /// <summary>The rooms whose host leaves them to this game.</summary>
    constexpr std::string_view LeftHeldPort = "29640";
    constexpr std::string_view LeftNoSavePort = "29641";
    constexpr std::string_view LeftNoSeatPort = "29642";
    constexpr std::string_view LeftOwnLinePort = "29643";
    constexpr std::string_view LeftUnkeptPort = "29644";
    constexpr std::string_view LeftNewcomerPort = "29645";
    constexpr std::string_view LeftNewPort = "29647";
    constexpr std::string_view LeftLostPort = "29665";
    constexpr std::string_view NextHostsOlderPort = "29667";
    constexpr std::string_view LeftAskedPort = "29648";
    constexpr std::string_view LeftAsItOpensPort = "28726";
    /// <summary>The co-op room left for the games, and the ordinary match hosted after it.</summary>
    constexpr std::string_view LeftForGamesPort = "29652";
    constexpr std::string_view LeftPlanningPort = "29654";
    constexpr std::string_view LeftLoadingPort = "29656";
    constexpr std::string_view FreshAwayPort = "29657";
    constexpr std::string_view AllSeatsPort = "29662";
    constexpr std::string_view ClassicHandsPort = "29658";
    constexpr std::string_view StoredWeaponsPort = "29659";
    constexpr std::string_view MatchPicksPort = "29660";
    constexpr std::string_view BannedWeaponsPort = "29663";
    constexpr std::string_view MatchAfterPort = "29653";
    constexpr std::string_view MatchAfterName = "Saturday match";
    constexpr int32_t MatchAfterPlayers = 6;
    constexpr std::string_view MatchAfterMission = "ARENA";
    constexpr std::string_view EveryFieldPort = "29649";
    constexpr std::string_view UndonePort = "29650";
    constexpr std::string_view LoneDifficultyPort = "29670";
    constexpr std::string_view VariantKeptPort = "29671";
    constexpr std::string_view ReadyMendPort = "29672";
    constexpr std::string_view NameOnTickerPort = "29673";
    constexpr std::string_view SmoothFontPort = "29674";
    constexpr std::string_view HostsFirstPort = "29675";
    constexpr std::string_view HireGonePort = "29676";
    constexpr std::string_view DropAndOrdersPort = "29677";
    constexpr std::string_view ReadyWaitsPort = "29678";
    constexpr std::string_view LeftReadyPort = "29681";
    constexpr std::string_view LeftReadyHeldPort = "29682";
    constexpr std::string_view NoFileWorkPort = "28580";
    constexpr std::string_view NoGuestFileWorkPort = "28581";
    constexpr std::string_view ChangesPort = "28582";
    constexpr std::string_view WantedPort = "28583";
    constexpr std::string_view UnreadPort = "28584";
    constexpr std::string_view WriteMomentsPort = "28585";
    constexpr std::string_view WentWithCompanyPort = "28586";
    constexpr std::string_view HeldWritePort = "28587";
    constexpr std::string_view HandSavePort = "28588";
    constexpr std::string_view QuickClicksPort = "28589";
    constexpr std::string_view LastWriteLostPort = "28590";
    constexpr std::string_view GuestVariantPort = "28591";
    constexpr std::string_view ShopBetweenPort = "28592";
    constexpr std::string_view OpeningPilotPort = "28593";
    constexpr std::string_view RetryLostPort = "28594";
    constexpr std::string_view NothingPackedPort = "28595";
    constexpr std::string_view MovedAfterPort = "28596";

    /// <summary>A start file no mission is loaded from.</summary>
    constexpr std::string_view UnusedStartFile = "mc_unused";
    /// <summary>Two vehicles' profiles, of two kinds.</summary>
    constexpr std::array<std::string_view, 2> VehicleProfiles = {"PV20600", "PV21800"};
    /// <summary>The rooms of the ready players who pick again.</summary>
    constexpr std::string_view PickAgainPort = "29427";
    constexpr std::string_view PickAgainClassicPort = "29428";
    constexpr std::string_view GuestPicksAgainPort = "29429";
    constexpr std::string_view PickAgainAsGuestPort = "29430";
    constexpr std::string_view PickAgainFromClassicPort = "29487";
    constexpr std::string_view PickAgainFromModernPort = "29488";
    constexpr std::string_view SwitchedShopPort = "29489";
    constexpr std::string_view HostLeavesLoadingPort = "29444";
    /// <summary>The ports of a mission paused by its host in a guest's first turns, the host then gone, or the session.</summary>
    constexpr std::string_view PausedHostGonePort = "28133";
    constexpr std::string_view PausedSessionLostPort = "28135";
    constexpr std::string_view HostGoneAndLostPort = "29710";
    constexpr std::string_view GuestGoneAtStartPort = "29211";
    constexpr std::string_view GuestGoneAtStartClassicPort = "29217";
    constexpr std::string_view HostGoneAtStartPort = "29213";
    constexpr std::string_view LoadingGoneAndLostPort = "29711";
    constexpr std::string_view LoadingLostPort = "29715";
    constexpr std::string_view LoadingClosedPort = "29714";
    constexpr std::string_view UnlistedGuestPort = "29445";
    constexpr std::string_view CancelledMissionPort = "29494";
    constexpr std::string_view AskedAgainPort = "29688";
    constexpr std::string_view ReturnedPort = "29692";
    constexpr std::string_view ReturnedNewPort = "29693";
    constexpr std::string_view SharedKeyPort = "29875";
    constexpr std::string_view RefusedNamePort = "29943";
    constexpr std::string_view RemovedPort = "29917";
    constexpr std::string_view RosterPort = "29918";
    constexpr std::string_view HostsRosterPort = "29112";
    constexpr std::string_view EscortLeftPort = "29920";
    constexpr std::string_view LeftForMatchPort = "29233";
    constexpr std::string_view HandedOverPort = "29234";
    constexpr std::string_view OwnPlacesPort = "29235";
    /// <summary>What the guest's drop weighs in those rooms.</summary>
    constexpr int32_t GuestDropTons = 20;
    /// <summary>A press's frame, and how long the guest's game is waited for at most to hear this one's ask.</summary>
    constexpr float PressFrame = 1.0f / 15.0f;
    constexpr uint64_t MostAskWaitMs = 5000;
    /// <summary>The store's stock of each part in the lone host's planning tests (MCTestGame::StockStore).</summary>
    constexpr int32_t LoneStock = 4;
    /// <summary>A drop's limit out of a test's way.</summary>
    constexpr int32_t RoomyDropTons = 10000;
    /// <summary>The most units the ready test drops.</summary>
    constexpr size_t ReadyUnits = 2;
    /// <summary>A newer copy's mark: Fox's resource points in it.</summary>
    constexpr int32_t NewerCopyMark = 123'456;
    /// <summary>The shots' option (the frames' window: MCTestGuest::CoopFramesWindow).</summary>
    constexpr std::string_view ShotsOption = "coop-room-shots";
    /// <summary>The two-game tests' host's options: the folder the games signal in, its room's port, the guest's part.</summary>
    constexpr std::string_view FolderOption = "coop-room-folder";
    constexpr std::string_view PortOption = "coop-room-port";
    constexpr std::string_view GuestOption = "coop-room-guest";
    constexpr std::string_view ReturningGuest = "returning";
    constexpr std::string_view NewGuest = "new";
    /// <summary>The copies' tests' guest: one whose copy can't be written, one who brings the campaign's own further line.</summary>
    constexpr std::string_view UnkeptGuest = "unkept";
    constexpr std::string_view OwnLineGuest = "own line";
    /// <summary>
    /// The files the two games signal by: the guest's seat secret (its key's in the campaign: MCCoopSeatKey), the host's
    /// room open, the guest's view seen, done.
    /// </summary>
    constexpr std::string_view GuestCopyFile = "guest-copy";
    constexpr std::string_view HostingSignal = "hosting";
    constexpr std::string_view SeenSignal = "seen";
    constexpr std::string_view DoneSignal = "done";
    /// <summary>The copies' tests' files: the guest's own further line of the campaign, its ask for the host's n-th save.</summary>
    constexpr std::string_view OwnLineFile = "own-line";
    constexpr std::string_view SaveSignalFormat = "save-{}";
    /// <summary>The host's Preferences' difficulty (HARD) in the two-game tests, the guest's own (EASY).</summary>
    constexpr int32_t HostDifficulty = 2;
    constexpr int32_t GuestDifficulty = 0;
    constexpr std::string_view HostDifficultyName = "Hard";

    /// <summary>Whether shots option <paramref name="option"/> asks for them (the room's, or the lists').</summary>
    bool ShotsWanted(std::string_view option = ShotsOption)
    {
        return MCTest::Option(option).has_value();
    }

    /// <summary>
    /// The game started for a co-op room's test (its saves its own), drawn as every machine draws it when shots option
    /// <paramref name="option"/> asks for them.
    /// </summary>
    void StartRoomGame(std::optional<MCTestGame::PinnedSaves>& pinned, std::string_view option = ShotsOption)
    {
        if (ShotsWanted(option))
        {
            GRenderer = static_cast<int>(MCRendererKind::Software);
        }

        REQUIRE(MCTestGame::StartLogistics([&pinned] { pinned.emplace(); }));
        GameDifficulty = MCPrefsDefaults::Difficulty;
    }

    /// <summary>
    /// The game window, at the frames' size, saved as <paramref name="name"/> (--shots), when shots option
    /// <paramref name="option"/> asks for them (MCTestGuest::CoopFramesShot).
    /// </summary>
    void Shot(std::string_view name, std::string_view option = ShotsOption)
    {
        if (ShotsWanted(option))
        {
            MCTestGuest::CoopFramesShot(name);
        }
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

    /// <summary>
    /// This game hosts a LAN room on <paramref name="port"/> as Fox, with its kept copy of a campaign whose seats are
    /// <paramref name="names"/>' (the keys of the games whose copies' ids <paramref name="copies"/> gives, as
    /// MCTestGuest::KeepCoopCopy takes them) at the rooms' mission.
    /// </summary>
    void HostKeptRoom(std::string_view port, std::span<const std::string_view> names,
                      std::span<const std::string> copies = {})
    {
        const std::string kept = MCTestGuest::KeepCoopCopy(MCSaves::MCCampaign::Original, names, RoomMission, copies);
        MCTestGuest::OpenLan();
        MCTestGuest::HostFromLan(std::format(HostAddressFormat, port), HostName, RoomGameName, RoomPlayers);
        REQUIRE(SettleUntil(MCTestGuest::InRoom));
        REQUIRE(MCCoopSession::HostInRoom(MCSaves::StartFileOf(MCSaves::MCCampaign::Original), kept));
        Settle();
    }

    /// <summary>What a build before co-op's changes has (0.9.4's): a seat's state sent it whole.</summary>
    constexpr uint32_t TakesWholeStates = MCMatchFeature::Supported & ~MCMatchFeature::CoopChanges;

    /// <summary>
    /// A guest who joins this game's co-op room on <paramref name="port"/> as <paramref name="name"/> (its game plays
    /// co-op and holds the room's data, as this build's does), told the rules; no seat asked yet. With
    /// <paramref name="features"/>, its build's: none that takes a seat's changes, so every state it's sent is whole, as
    /// 0.9.4's are.
    /// </summary>
    std::unique_ptr<Guest> JoinRoom(std::string_view port, std::string_view name, uint32_t features = TakesWholeStates)
    {
        MCSessionManager& manager = *MultiPlayer()->SessionManager;
        auto guest = std::make_unique<Guest>(std::string(name), MCMatchRule::Supported);
        guest->SayItHas(features);
        guest->AnswerFiles(MCMissionDataHash(GlobalLog()->Room.MissionFile));
        REQUIRE(guest->Join(*manager.DirectPlay, std::format(HostAddressFormat, port)));
        MCTestGuest::IntoRoom(*guest);
        guest->SendRules(manager.MyPlayerID, MCMatchRule::Supported, features);
        return guest;
    }

    /// <summary>
    /// A guest who joins this game's co-op room (<see cref="JoinRoom"/>) and asks for a seat as the copy whose
    /// seat secret (MCCoopSeatSecret) is <paramref name="secret"/>, its key signing the ask for the room.
    /// </summary>
    std::unique_ptr<Guest> JoinAndAsk(std::string_view port, std::string_view name, std::string_view secret,
                                      uint32_t features = TakesWholeStates)
    {
        std::unique_ptr<Guest> guest = JoinRoom(port, name, features);
        guest->AskSeat(MultiPlayer()->SessionManager->MyPlayerID, secret);
        REQUIRE(SettleUntil([&guest] { return Session().Asked(guest->Id()); }));
        Settle();
        return guest;
    }

    /// <summary>Fox alone in its room, Ironside's seat open: BEGIN PLANNING opens the briefing, co-op's.</summary>
    void BeginLonePlanning()
    {
        MCRoomScreen& room = RoomShown();
        REQUIRE(SettleUntil([&room] { return room.Coop().Seen().CanBegin; }));
        room.PressBegin();
        REQUIRE(SettleUntil([] { return MCCampaignMenu::Shown() && !MCScreenChange::Running(); }));
        REQUIRE(MCCoopIds::Played());
    }

    /// <summary>The mission's place, as the room should say it ("MechCommander · Skyhook, Mission 3").</summary>
    std::string RoomMissionWhere()
    {
        const MCSaves::MCSave mission = MCSaves::ReleaseMission(MCSaves::MCCampaign::Original, RoomMission);
        REQUIRE(mission.Read);
        return std::format("MechCommander · {}, Mission {}", mission.OperationName, mission.Mission);
    }

    /// <summary>What a seat's line says before its company: "2 | Ironside |  | ".</summary>
    std::string SeatStart(size_t seat, std::string_view name, std::string_view mark = {})
    {
        return std::format("{} | {} | {} | ", seat + 1, name, mark);
    }

    /// <summary>The company a seat's line ends with (after its third bar).</summary>
    std::string FactsIn(std::string_view line)
    {
        constexpr std::string_view Bar = " | ";
        size_t at = 0;

        for (int bars = 0; bars < 3 && at != std::string_view::npos; bars++)
        {
            at = line.find(Bar, at == 0 ? 0 : at + Bar.size());
        }

        return at != std::string_view::npos ? std::string(line.substr(at + Bar.size())) : std::string();
    }

    /// <summary>The host's seat button <paramref name="word"/> ("Seat 3") on the card of a player not in a seat.</summary>
    Rml::Element* WaitingSeatButton(MCRoomScreen& room, std::string_view word)
    {
        const MCOptionalRef<Rml::ElementDocument> document = room.Document();
        REQUIRE(document.has_value());
        Rml::ElementList buttons;
        document->get().QuerySelectorAll(buttons, "#teams .pool-drop .person .button");
        // The shown one: data-if hides the seats not offered.
        const auto found = std::ranges::find_if(buttons, [word](Rml::Element* button)
                                                { return button->IsVisible(true) && button->GetInnerRML() == word; });
        return found != buttons.end() ? *found : nullptr;
    }

    // ---- A win's results and the orders by row ----

    /// <summary>Where results file <paramref name="name"/> is.</summary>
    std::string ResultsPath(std::string_view name)
    {
        return GamePath(SavePath, name, ".pkk");
    }

    /// <summary>The resource points of the room's campaign's seats, in seat order.</summary>
    std::vector<int32_t> PointsOfSeats()
    {
        std::vector<int32_t> points;
        std::ranges::transform(Session().Campaign.Seats, std::back_inserter(points),
                               [](const MCCoopSeat& seat) { return seat.Company.ResourcePoints; });
        return points;
    }

    /// <summary>How often the chat has said <paramref name="text"/>.</summary>
    ptrdiff_t TimesSaid(std::string_view text)
    {
        return std::ranges::count_if(MultiPlayer()->Chat.Lines,
                                     [text](const MCLogChat::HistoryLine& line) { return line.Text == text; });
    }

    /// <summary>How many of the chat's lines it shows as the game's own sentence <paramref name="text"/>, whoever sent it.</summary>
    ptrdiff_t TimesNoticed(std::string_view text)
    {
        return std::ranges::count_if(MultiPlayer()->Chat.Lines,
                                     [text](const MCLogChat::HistoryLine& line)
                                     {
                                         const MCChatView::MCLine read = MCChatView::ReadLine(line);
                                         return read.Game && read.Text == text;
                                     });
    }

    /// <summary>The profiles of <paramref name="list"/>'s vehicles, in its order.</summary>
    std::vector<std::string> VehiclesIn(const MCLogVehicleList& list)
    {
        std::vector<std::string> names;
        std::ranges::transform(list.Vehicles, std::back_inserter(names),
                               [](const std::shared_ptr<MCLogVehicle>& vehicle) { return vehicle->FileName; });
        return names;
    }

    // ---- The orders by number ----

    /// <summary>The 'Mech the orders' tests give a seat two of, and the head armour of the worn one.</summary>
    constexpr std::string_view AlikeProfile = "PM100100";
    constexpr uint8_t WornArmour = 1;
    /// <summary>The resource points that pay for any one thing of the store, and its stock of each.</summary>
    constexpr int32_t PlentyOfPoints = 5'000'000;
    constexpr int32_t PlentyOfStock = 3;
    /// <summary>A number no seat of the tests has given.</summary>
    constexpr uint32_t NobodysNumber = 4096;

    /// <summary>
    /// The room of the campaign kept for <paramref name="names"/>, in its planning, each guest of them in their seat; the
    /// guests' orders as their games send them, taken by the host, and its answers. The guest of seat
    /// <paramref name="takesChanges"/> is this build's, sent what changed; the others are sent each state whole.
    /// </summary>
    class MCPlanningRoom
    {
    public:
        /// <param name="lacking">The features the guests' builds lack.</param>
        MCPlanningRoom(std::string_view port, std::span<const std::string_view> names,
                       std::optional<size_t> takesChanges = std::nullopt, uint32_t lacking = 0)
        {
            HostKeptRoom(port, names);

            for (size_t seat = IronsideSeat; seat < names.size(); seat++)
            {
                _Guests.push_back(
                    JoinAndAsk(port, names[seat], MCTestGuest::CoopSecretFor(seat),
                               (seat == takesChanges ? MCMatchFeature::Supported : TakesWholeStates) & ~lacking));
                _Guests.back()->Watch(MCMPMessageType::CoopSeatState);
                _Guests.back()->Watch(MCMPMessageType::CoopSeatChange);
                _Guests.back()->Watch(MCMPMessageType::CoopTradeTold);
                REQUIRE_EQ(Session().Campaign.SeatOf(_Guests.back()->Id()), std::optional(seat));
            }

            MCRoomScreen& room = RoomShown();
            REQUIRE(SettleUntil([&room] { return room.Coop().Seen().CanBegin; }));
            room.PressBegin();
            REQUIRE(SettleUntil([] { return MCCampaignMenu::Shown() && !MCScreenChange::Running(); }));
            REQUIRE(Session().OwnSeatIn.has_value());
            MCTestGame::StockStore(PlentyOfStock);
        }

        /// <summary>The player number of the guest who began in seat <paramref name="seat"/>.</summary>
        uint32_t Player(size_t seat) const { return _Guests[seat - IronsideSeat]->Id(); }

        /// <summary>The guest who began in seat <paramref name="seat"/> leaves the session.</summary>
        void Leave(size_t seat) { _Guests[seat - IronsideSeat]->Leave(); }

        /// <summary>The messages of <paramref name="type"/> the guest who began in seat <paramref name="seat"/> was sent.</summary>
        std::vector<std::vector<uint8_t>> Sent(size_t seat, MCMPMessageType type) const
        {
            return _Guests[seat - IronsideSeat]->Watched(type);
        }

        /// <summary>
        /// <paramref name="order"/> from the guest who began in seat <paramref name="seat"/>, made on that seat: the
        /// head of the seat state that answers it, as the guest is sent it.
        /// </summary>
        MCCoopImageHead Order(size_t seat, MCCoopOrder order)
        {
            order.Number = ++_Given;
            order.Seat = static_cast<uint8_t>(seat);
            MCCoopSession::TakeOrder(Player(seat), order);
            std::optional<MCCoopImageHead> answer;
            const auto answered = [&]
            {
                for (const MCMPMessageType type : {MCMPMessageType::CoopSeatState, MCMPMessageType::CoopSeatChange})
                {
                    for (const std::vector<uint8_t>& message : Sent(seat, type))
                    {
                        if (const std::optional<MCCoopImagePiece> piece = MCReadCoopImage(message);
                            piece.has_value() && piece->Head.Order == order.Number)
                        {
                            answer = piece->Head;
                        }
                    }
                }

                return answer.has_value();
            };

            REQUIRE(SettleUntil(answered));
            return *answer;
        }

        /// <summary>The seat states the host has sent, oldest first, by their heads.</summary>
        std::vector<MCCoopImageHead> StatesSent() const
        {
            std::vector<MCCoopImageHead> heads;

            for (const std::vector<uint8_t>& message : _Guests.front()->Watched(MCMPMessageType::CoopSeatState))
            {
                const std::optional<MCCoopImagePiece> piece = MCReadCoopImage(message);
                REQUIRE(piece.has_value());

                if (heads.empty() || heads.back().Revision != piece->Head.Revision)
                {
                    heads.push_back(piece->Head);
                }
            }

            return heads;
        }

        /// <summary>
        /// Seat <paramref name="seat"/> as a guest's game makes it of the state the host sent last, which is that seat's: put
        /// together from its messages and read by the guest's own reading (MCCoopSession::ReadSeatState: its save, given
        /// what it leaves out). Read as another game reads it: the shop in GlobalLog() is the one its save holds
        /// (<see cref="MCCoopHostSide::MCShopAside"/>). With <paramref name="before"/>, the state that many before the last.
        /// </summary>
        MCCoopCompany AsSent(size_t seat, uint32_t before = 0) const
        {
            std::optional<std::pair<MCCoopImageHead, std::vector<uint8_t>>> sent;
            const auto whole = [&]
            {
                MCCoopAssembly assembly;

                for (const std::vector<uint8_t>& message : _Guests.front()->Watched(MCMPMessageType::CoopSeatState))
                {
                    std::optional<MCCoopImagePiece> piece = MCReadCoopImage(message);
                    REQUIRE(piece.has_value());
                    MCCoopImageHead head;

                    if (std::vector<uint8_t> bytes;
                        assembly.Take(std::move(*piece), bytes, head) == MCCoopAssembly::MCTaken::Whole &&
                        head.Revision == Session().Revision - before)
                    {
                        sent.emplace(head, std::move(bytes));
                    }
                }

                return sent.has_value();
            };

            REQUIRE(SettleUntil(whole));
            REQUIRE_EQ(sent->first.Seat, seat);
            std::expected<MCCoopSession::MCSeatRead, std::string> read =
                MCCoopSession::ReadSeatState(sent->second, sent->first.Next);
            REQUIRE(read.has_value());
            return std::move(read->Company);
        }

    private:
        std::vector<std::unique_ptr<Guest>> _Guests;
        uint16_t _Given = 0;
    };

    /// <summary>Seat <paramref name="seat"/>'s company as the host holds it.</summary>
    MCCoopCompany& CompanyOf(size_t seat)
    {
        return Session().Campaign.Seats[seat].Company;
    }

    /// <summary>The numbers of <paramref name="things"/> (a list's), by row.</summary>
    template <class T> std::vector<uint32_t> NumbersIn(const std::vector<std::shared_ptr<T>>& things)
    {
        std::vector<uint32_t> numbers;
        std::ranges::transform(things, std::back_inserter(numbers),
                               [](const std::shared_ptr<T>& thing) { return thing->SeatNumber; });
        return numbers;
    }

    /// <summary>
    /// Seat <paramref name="seat"/> given two 'Mechs alike, a whole one and a worn one after it, its only spares (or the
    /// last two of its force, with <paramref name="force"/>): the host's seat changed and told. Their numbers, the worn
    /// one's first.
    /// </summary>
    std::pair<uint32_t, uint32_t> GiveTwoAlike(size_t seat, bool force = false)
    {
        std::string file;
        {
            const MCCoopSeatInUse inUse(CompanyOf(seat));
            MCLogistics& logistics = *GlobalLog();
            MCLogMechList& list = force ? *logistics.ForceMechList : *logistics.MechList;
            logistics.MechList->Clear();

            for (const bool worn : {false, true})
            {
                const std::shared_ptr<MCLogMech> mech = list.AddMech(AlikeProfile, false, !force, false);
                mech->Armor[0].CurArmor = worn ? WornArmour : mech->Armor[0].MaxArmor;
                mech->Assigned = force;
                mech->TakeArrivalState();
                file = mech->FileName;
            }

            logistics.NumberHoldings();
        }

        Session().SeatChanged(seat);
        const MCLogMechList& list = force ? *CompanyOf(seat).ForceMechList : *CompanyOf(seat).MechList;
        const auto numberOf = [&list, &file](bool worn)
        {
            const auto found =
                std::ranges::find_last_if(
                    list.Mechs, [&](const std::shared_ptr<MCLogMech>& mech)
                    { return mech->FileName == file && (mech->Armor[0].CurArmor == WornArmour) == worn; })
                    .begin();
            REQUIRE(found != list.Mechs.end());
            return (*found)->SeatNumber;
        };

        return {numberOf(true), numberOf(false)};
    }

    /// <summary>The store's 'Mech type, variant and data of file <paramref name="file"/> (none: the first it lists).</summary>
    struct MCStoreMech
    {
        int16_t Row = 0;
        int16_t Variant = 0;
        MCPurMechData& Data;
    };

    MCStoreMech StoreMech(std::string_view file = {})
    {
        const std::vector<std::shared_ptr<MCPurMech>>& mechs = GlobalLog()->PurMechList->Mechs;

        for (size_t row = 0; row < mechs.size(); row++)
        {
            for (size_t variant = 0; variant < mechs[row]->Variants.size(); variant++)
            {
                if (const std::unique_ptr<MCPurMechData>& data = mechs[row]->Variants[variant];
                    data != nullptr && (file.empty() ? data->NumAvailable > 0 : data->FileName == file))
                {
                    return {static_cast<int16_t>(row), static_cast<int16_t>(variant), *data};
                }
            }
        }

        REQUIRE(false);
        std::unreachable();
    }

    /// <summary>The order to buy one of the store's 'Mech <paramref name="file"/> as number <paramref name="first"/>.</summary>
    MCCoopOrder BuyMechOf(std::string_view file, uint32_t first)
    {
        const MCStoreMech mech = StoreMech(file);
        return {.Op = MCCoopOp::BuyMechs,
                .Index = mech.Row,
                .Other = mech.Variant,
                .First = first,
                .Name = std::string(file)};
    }

    /// <summary>The file name of 'Mech number <paramref name="number"/> among seat <paramref name="seat"/>'s spares.</summary>
    std::string SpareFile(size_t seat, uint32_t number)
    {
        const std::vector<std::shared_ptr<MCLogMech>>& mechs = CompanyOf(seat).MechList->Mechs;
        const auto found = std::ranges::find(mechs, number, &MCLogMech::SeatNumber);
        REQUIRE(found != mechs.end());
        return (*found)->FileName;
    }

    /// <summary>The order of <paramref name="op"/> on 'Mech number <paramref name="number"/>, a <paramref name="file"/>.</summary>
    MCCoopOrder MechOrderOf(MCCoopOp op, uint32_t number, std::string_view file)
    {
        return {.Op = op, .Kind = MCCoopUnitKind::Mech, .Unit = number, .Name = std::string(file)};
    }

    /// <summary>How many of part <paramref name="masterID"/> <paramref name="logistics"/>' seat has: spare, and fitted in its force's 'Mechs.</summary>
    int32_t PartsHeld(const MCLogistics& logistics, uint8_t masterID)
    {
        const int32_t row = logistics.ComponentInventory->GetIndexFromMasterID(masterID);
        int32_t held = row >= 0 ? logistics.ComponentInventory->GetItemInfo(row)->Count : 0;

        for (const std::shared_ptr<MCLogMech>& mech : logistics.ForceMechList->Mechs)
        {
            held += static_cast<int32_t>(std::ranges::count_if(MCMechBay::FittedCopies(*mech),
                                                               [masterID](const MCMechBay::MCFittedCopy& copy)
                                                               { return copy.Item->MasterID == masterID; }));
        }

        return held;
    }

    /// <summary><see cref="MCTestGame::BooksOf"/> seat <paramref name="seat"/> as the host holds it.</summary>
    std::string BooksOfSeat(size_t seat)
    {
        const MCCoopSeatInUse inUse(CompanyOf(seat));
        return MCTestGame::BooksOf(*GlobalLog());
    }

    // ---- The two-game tests: the guest's view ----

    /// <summary>
    /// The host's game (the peer's): Fox hosts the campaign kept with Ironside's seat and Kestrel's (the guest's own key,
    /// returning; else a key of hers, away), Preferences HARD; Ironside (on this game's side) seated by key. Then the
    /// guest: a newcomer is seated in Kestrel's seat once the guest has seen itself waiting.
    /// </summary>
    void HostForAGuest(const std::filesystem::path& folder, std::string_view port, bool returning)
    {
        std::optional<MCTestGame::PinnedSaves> pinned;
        REQUIRE(MCTestGame::StartLogistics([&pinned] { pinned.emplace(); }));
        GameDifficulty = HostDifficulty;
        std::array<std::string, 3> copies{};

        if (returning)
        {
            MCTwoGames::PlayTo("the guest's copy",
                               [&folder] { return std::filesystem::exists(folder / GuestCopyFile); });
            copies[KestrelSeat] = MCTwoGames::Heard(folder / GuestCopyFile);
        }

        HostKeptRoom(port, ThreeSeats, copies);
        const std::unique_ptr<Guest> ironside =
            JoinAndAsk(port, IronsideName, MCTestGuest::CoopSecretFor(IronsideSeat));
        MCTwoGames::Say(folder / HostingSignal, "1");

        const std::string_view guestName = returning ? KestrelName : TalonName;
        MCTwoGames::PlayTo("the guest asking for its seat",
                           [guestName]
                           {
                               const std::shared_ptr<MCFidpPlayer> guest = MCTestGuest::PlayerNamed(guestName);
                               return guest != nullptr && Session().Asked(guest->Id);
                           });
        const uint32_t guest = MCTestGuest::PlayerNamed(guestName)->Id;

        if (!returning)
        {
            MCTwoGames::PlayTo("the guest's view", [&folder] { return std::filesystem::exists(folder / SeenSignal); });
            CHECK(!Session().Campaign.SeatOf(guest).has_value());
            CHECK(!GlobalLog()->Room.CanStart);
            REQUIRE(RoomShown().Coop().PressSeat(guest, static_cast<int>(KestrelSeat + 1)));
            REQUIRE(MCRmlDialogs::Shown());
            MCRmlDialogs::Dialog()->PressMain();
        }

        MCTwoGames::PlayTo("the guest seated", [guest] { return Session().Campaign.SeatOf(guest).has_value(); });
        MCTwoGames::PlayTo("the guest done", [&folder] { return std::filesystem::exists(folder / DoneSignal); });
    }

    /// <summary>
    /// The guest's game (this test's): joins Fox's room as Kestrel (<paramref name="returning"/>: the campaign keeps
    /// its key) or as Talon (new to it), its own Preferences EASY; what its room shows, read and saved.
    /// </summary>
    void JoinAsGuest(std::string_view port, bool returning)
    {
        MCScratchFolder folder("mc_tests_coop_room", port);
        // Before this game opens its sockets, which the peer would hold too.
        MCTestGuest::PeerProcess fox(HostName,
                                     {{std::string(FolderOption), MCFileSystem::ToUtf8(folder.Path())},
                                      {std::string(PortOption), std::string(port)},
                                      {std::string(GuestOption), std::string(returning ? ReturningGuest : NewGuest)}});
        std::optional<MCTestGame::PinnedSaves> pinned;
        StartRoomGame(pinned);
        GameDifficulty = GuestDifficulty;

        if (returning)
        {
            MCTwoGames::Say(folder.Path() / GuestCopyFile, MCCoopSeatSecret());
        }

        MCTestGuest::OpenLan();
        MCTwoGames::PlayTo("the host's room", [&folder, &fox]
                           { return std::filesystem::exists(folder.Path() / HostingSignal) || fox.Ended(); });
        REQUIRE(!fox.Ended());
        MCTestGuest::JoinFromLan(port, returning ? KestrelName : TalonName);
        MCRoomScreen& room = RoomShown();
        const std::string_view me = returning ? KestrelName : TalonName;
        MCTwoGames::PlayTo("the co-op room",
                           [&room, returning, me]
                           {
                               const MCCoopRoomView::MCSeen seen = room.Coop().Seen();
                               return seen.Shown && seen.Seats.size() == ThreeSeats.size() && !seen.Title.empty() &&
                                      (returning ? seen.Seats[KestrelSeat].starts_with(SeatStart(KestrelSeat, me))
                                                 : seen.Waiting == std::vector<std::string>{std::string(me)});
                           });

        // The header: where, co-op, the game's name, how many of its most.
        const MCRoomScreen::MCSeen header = room.Seen();
        CHECK_EQ(header.Eyebrow, "LAN · Co-op");
        CHECK_EQ(header.Name, RoomGameName);
        CHECK_EQ(header.Facts, "3 of 3 players");

        // The seats as the host's table tells them; no seat buttons (the host's); the mission from its briefing; the
        // host's difficulty, this game's own Preferences left.
        MCCoopRoomView::MCSeen seen = room.Coop().Seen();
        CHECK(seen.Seats[0].starts_with(SeatStart(0, HostName, "Host")));
        CHECK(seen.Seats[IronsideSeat].starts_with(SeatStart(IronsideSeat, IronsideName)));
        CHECK(seen.Buttons.empty());
        CHECK_EQ(seen.Where, RoomMissionWhere());
        CHECK(seen.Copy.starts_with("Fox's copy, saved "));
        CHECK(!seen.Orders.empty());
        CHECK_EQ(seen.Difficulty, HostDifficultyName);
        CHECK_EQ(MCCoopSession::PlayedDifficulty(), std::optional<int32_t>(HostDifficulty));
        CHECK_EQ(GameDifficulty, GuestDifficulty);
        // The host's alone to change (the 0.8.6 trial's playtest): no switch, and none set from here.
        CHECK(!MCRemadeTest::Visible(room, MCCoopRoomView::DifficultyId));
        CHECK(!MCCoopSession::SetDifficulty(1));
        CHECK_EQ(GameDifficulty, GuestDifficulty);
        CHECK(!MCRemadeTest::Visible(room, "begin"));
        CHECK(!MCRemadeTest::Visible(room, "choose-map"));
        CHECK(!MCRemadeTest::Visible(room, "view-options"));
        CHECK(!MCRemadeTest::Visible(room, "change-campaign"));
        CHECK(MCRemadeTest::Visible(room, "coop-words"));

        if (returning)
        {
            // Seated by its key at once: waiting for the host to begin planning.
            CHECK(seen.Waiting.empty());
            CHECK_EQ(seen.WaitWhat, "to begin planning");
            Shot("coop_room_guest");
        }
        else
        {
            // New to the campaign: not in a seat, Kestrel's seat open with her company, waiting for the host to seat it.
            CHECK(seen.Seats[KestrelSeat].starts_with(SeatStart(KestrelSeat, "Kestrel's seat", "Open")));
            CHECK_EQ(seen.WaitWhat, "to seat you");
            CHECK(!Session().OwnSeat().has_value());
            Shot("coop_room_waiting");
            const std::string kestrels = FactsIn(seen.Seats[KestrelSeat]);
            MCTwoGames::Say(folder.Path() / SeenSignal, "1");

            // The host seats it in Kestrel's seat: her company its own now.
            MCTwoGames::PlayTo("this game seated", [&room]
                               { return room.Coop().Seen().Waiting.empty() && Session().OwnSeat().has_value(); });
            seen = room.Coop().Seen();
            CHECK_EQ(seen.Seats[KestrelSeat], SeatStart(KestrelSeat, me) + kestrels);
            CHECK_EQ(seen.WaitWhat, "to begin planning");
            CHECK_EQ(Session().OwnSeat(), std::optional<size_t>(KestrelSeat));
        }

        MCTwoGames::Say(folder.Path() / DoneSignal, "1");
        CHECK(fox.Passed());
    }

    /// <summary>A two-game test's part: the host's when its options say so, else the guest's.</summary>
    void PlayGuestView(std::string_view port, bool returning)
    {
        if (!MCTestGame::Available())
        {
            return;
        }

        if (const auto folder = MCTest::Option(FolderOption); folder.has_value())
        {
            const auto hostPort = MCTest::Option(PortOption);
            const auto guest = MCTest::Option(GuestOption);
            REQUIRE(hostPort.has_value());
            REQUIRE(guest.has_value());
            HostForAGuest(MCFileSystem::FromUtf8(*folder), *hostPort, *guest == ReturningGuest);
            return;
        }

        JoinAsGuest(port, returning);
    }
}

/// <summary>Port-only (Redux HD; the workspace's SPEC-coop.md, "Joining"): a seat's company as the room words it.</summary>
TEST_CASE("co-op room: a seat's company reads as its mechs, pilots and resource points")
{
    constexpr int32_t SomePoints = 412'800;
    CHECK_EQ(MCCoopRoomModel::FactsOf({.Mechs = 6, .Pilots = 8, .Points = SomePoints}),
             "6 mechs · 8 pilots · 412,800 RP");
    CHECK_EQ(MCCoopRoomModel::FactsOf({.Mechs = 1, .Pilots = 1, .Points = 0}), "1 mech · 1 pilot · 0 RP");
    CHECK_EQ(MCCoopRoomModel::FactsOf({.Points = -1}), "0 mechs · 0 pilots · 0 RP");
    CHECK_EQ(MCCoopRoomModel::DifficultyName(0), "Easy");
    CHECK_EQ(MCCoopRoomModel::DifficultyName(1), "Regular");
    CHECK_EQ(MCCoopRoomModel::DifficultyName(HostDifficulty), "Hard");
    CHECK_EQ(MCCoopRoomModel::DifficultyName(MCCoopDifficulties), "");
}

/// <summary>
/// Port-only (Redux HD; the workspace's SPEC-coop.md, "Hosting" and "Joining"): the host's co-op room shows, in a match's
/// teams, map and match options, SEATS (each numbered, its player's card with HOST beside the host's and its company
/// under the name; an absent player's seat open), the mission from its briefing (its name, the campaign, operation and
/// mission, whose copy and when it was saved, its orders) and OPTIONS with DIFFICULTY; never CHOOSE MAP or the match
/// options. Players the campaign keeps seats for sit in them by key at once, BEGIN PLANNING on once they hold the save;
/// the host's seat buttons move a player (whoever had the seat taking theirs, the companies staying), and a change of
/// the host's Preferences' difficulty shows.
/// </summary>
TEST_CASE_ISOLATED("game: the co-op room shows its seats, mission and difficulty; a returning player sits at once")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    const MCTestGame::KeepPrefs keptPrefs;
    std::optional<MCTestGame::PinnedSaves> pinned;
    StartRoomGame(pinned);
    HostKeptRoom(SeatsPort, ThreeSeats);
    MCRoomScreen& room = RoomShown();

    // Fox alone: Ironside's and Kestrel's seats open.
    MCCoopRoomView::MCSeen seen = room.Coop().Seen();
    REQUIRE(seen.Shown);
    REQUIRE_EQ(seen.Seats.size(), ThreeSeats.size());
    CHECK(seen.Seats[0].starts_with(SeatStart(0, HostName, "Host")));
    CHECK(seen.Seats[IronsideSeat].starts_with(SeatStart(IronsideSeat, "Ironside's seat", "Open")));
    CHECK(seen.Seats[KestrelSeat].starts_with(SeatStart(KestrelSeat, "Kestrel's seat", "Open")));

    // Ironside and Kestrel come back: each in their own seat at once, by key.
    const std::unique_ptr<Guest> ironside =
        JoinAndAsk(SeatsPort, IronsideName, MCTestGuest::CoopSecretFor(IronsideSeat));
    const std::unique_ptr<Guest> kestrel = JoinAndAsk(SeatsPort, KestrelName, MCTestGuest::CoopSecretFor(KestrelSeat));
    CHECK_EQ(Session().Campaign.SeatOf(ironside->Id()), std::optional(IronsideSeat));
    CHECK_EQ(Session().Campaign.SeatOf(kestrel->Id()), std::optional(KestrelSeat));
    REQUIRE(SettleUntil([&room] { return room.Coop().Seen().CanBegin; }));
    CHECK(room.Seen().CanBegin);

    seen = room.Coop().Seen();
    const MCRoomScreen::MCSeen header = room.Seen();
    CHECK_EQ(header.Eyebrow, "LAN · Co-op");
    CHECK_EQ(header.Facts, "3 of 3 players");
    CHECK(seen.Seats[0].starts_with(SeatStart(0, HostName, "Host")));
    CHECK(seen.Seats[IronsideSeat].starts_with(SeatStart(IronsideSeat, IronsideName)));
    CHECK(seen.Seats[KestrelSeat].starts_with(SeatStart(KestrelSeat, KestrelName)));
    CHECK(FactsIn(seen.Seats[0]).ends_with(" RP"));
    CHECK(seen.Waiting.empty());
    CHECK_EQ(seen.Buttons, (std::vector<std::string>{"Fox: Seat 2", "Fox: Seat 3", "Ironside: Seat 1",
                                                     "Ironside: Seat 3", "Kestrel: Seat 1", "Kestrel: Seat 2"}));
    CHECK(!seen.Title.empty());
    CHECK_EQ(seen.Where, RoomMissionWhere());
    CHECK(seen.Copy.starts_with("Fox's copy, saved "));
    CHECK(!seen.Orders.empty());
    CHECK_EQ(seen.Difficulty, "Regular");
    CHECK(!MCRemadeTest::Visible(room, "choose-map"));
    CHECK(!MCRemadeTest::Visible(room, "change-map"));
    CHECK(!MCRemadeTest::Visible(room, "view-options"));
    // Port-only (Redux HD; SPEC-coop.md, "Hosting"): the host's CHANGE under the mission (CHOOSE CAMPAIGN's).
    CHECK(MCRemadeTest::Visible(room, "change-campaign"));
    CHECK(MCRemadeTest::Visible(room, "coop-words"));
    CHECK(MCRemadeTest::Visible(room, "begin"));
    Shot("coop_room_host");

    // The host moves Kestrel to seat 2: Ironside takes seat 3, each seat's company staying.
    const std::string secondCompany = FactsIn(seen.Seats[IronsideSeat]);
    const std::string thirdCompany = FactsIn(seen.Seats[KestrelSeat]);
    REQUIRE(room.Coop().PressSeat(kestrel->Id(), static_cast<int>(IronsideSeat + 1)));
    Settle();
    CHECK_EQ(Session().Campaign.SeatOf(kestrel->Id()), std::optional(IronsideSeat));
    CHECK_EQ(Session().Campaign.SeatOf(ironside->Id()), std::optional(KestrelSeat));
    seen = room.Coop().Seen();
    CHECK_EQ(seen.Seats[IronsideSeat], SeatStart(IronsideSeat, KestrelName) + secondCompany);
    CHECK_EQ(seen.Seats[KestrelSeat], SeatStart(KestrelSeat, IronsideName) + thirdCompany);
    // A seat not offered (a player to their own seat) is refused.
    CHECK(!room.Coop().PressSeat(kestrel->Id(), static_cast<int>(IronsideSeat + 1)));

    // The host's Preferences HARD: shown, and told to every game.
    GameDifficulty = HostDifficulty;
    Settle();
    CHECK_EQ(room.Coop().Seen().Difficulty, HostDifficultyName);
    CHECK_EQ(Session().Table().Difficulty, HostDifficulty);
    CHECK_EQ(MCCoopSession::PlayedDifficulty(), std::optional<int32_t>(HostDifficulty));

    // Port-only (the 0.8.6 trial's playtest: "for coop difficulty, can you make it adjustable"): the host's switch under
    // OPTIONS, on HARD; EASY clicked: Preferences' own setting, saved, and told to every game at once.
    REQUIRE(MCRemadeTest::Visible(room, MCCoopRoomView::DifficultyId));
    Rml::Element* difficulty = room.Document()->get().GetElementById(MCCoopRoomView::DifficultyId);
    REQUIRE(difficulty != nullptr);
    CHECK_EQ(MCRmlKit::Choice(*difficulty), HostDifficulty);
    ironside->Watch(MCMPMessageType::CoopSeats);
    MCTestGuest::RealClickOn(*difficulty->GetChild(GuestDifficulty));
    Settle();
    CHECK_EQ(GameDifficulty, GuestDifficulty);
    CHECK_EQ(Session().Table().Difficulty, GuestDifficulty);
    CHECK_EQ(room.Coop().Seen().Difficulty, std::string("Easy"));
    REQUIRE(SettleUntil([&ironside] { return !ironside->Watched(MCMPMessageType::CoopSeats).empty(); }));
    const std::optional<MCCoopSeatTable> told = MCReadCoopSeats(ironside->Watched(MCMPMessageType::CoopSeats).back());
    REQUIRE(told.has_value());
    CHECK_EQ(told->Difficulty, GuestDifficulty);
    FinishPrefsWrites();
    std::ifstream prefs(MCTestGame::PrefsPath());
    const std::string saved((std::istreambuf_iterator<char>(prefs)), std::istreambuf_iterator<char>());
    CHECK(saved.contains(std::format("Difficulty={}", GuestDifficulty)));

    // From the keys: Right on the switch, REGULAR (Preferences' default, so no longer written).
    difficulty->Focus(true);
    MCScreenInput::RealKey(SDL_SCANCODE_RIGHT);
    Settle();
    CHECK_EQ(GameDifficulty, MCPrefsDefaults::Difficulty);
    CHECK_EQ(Session().Table().Difficulty, MCPrefsDefaults::Difficulty);
    CHECK_EQ(MCRmlKit::Choice(*difficulty), MCPrefsDefaults::Difficulty);
    CHECK_EQ(room.Coop().Seen().Difficulty, std::string("Regular"));
}

/// <summary>
/// Port-only (Redux HD): a co-op save with an offensive seat's name, kept by an earlier version, loads: the seat is
/// PLAYER's and its number's on the copy's row, in the room and in every message sent to the other guest, and its player,
/// joining under the same name, sits in it by its key.
/// </summary>
TEST_CASE_ISOLATED(
    "game: a co-op save with an offensive seat's name loads with PLAYER and its number there, and its player "
    "sits in it by its key")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    const std::string refused = MCRefusedNames::Slurs(1).front();
    const std::string shown = MCNameFilter::PlayerName(refused);
    const std::array<std::string_view, 3> seats = {HostName, refused, KestrelName};
    const MCTestGame::KeepPrefs keptPrefs;
    std::optional<MCTestGame::PinnedSaves> pinned;
    StartRoomGame(pinned);
    HostKeptRoom(RefusedNamePort, seats);
    const std::vector<MCCoopCopy> copies = MCCoopCampaign::Copies();
    REQUIRE_EQ(copies.size(), size_t{1});
    CHECK((copies.front().Names == std::vector<std::string>{std::string(HostName), shown, std::string(KestrelName)}));
    MCRoomScreen& room = RoomShown();
    REQUIRE_EQ(room.Coop().Seen().Seats.size(), seats.size());
    CHECK(room.Coop().Seen().Seats[IronsideSeat].starts_with(
        SeatStart(IronsideSeat, std::format("{}'s seat", shown), "Open")));

    const std::unique_ptr<Guest> kestrel = JoinRoom(RefusedNamePort, KestrelName);
    kestrel->RecordAll(MultiPlayer()->SessionManager->MyPlayerID);
    kestrel->AskSeat(MultiPlayer()->SessionManager->MyPlayerID, MCTestGuest::CoopSecretFor(KestrelSeat));
    REQUIRE(SettleUntil([&kestrel] { return Session().Asked(kestrel->Id()); }));
    const std::unique_ptr<Guest> back = JoinAndAsk(RefusedNamePort, refused, MCTestGuest::CoopSecretFor(IronsideSeat));
    CHECK_EQ(Session().Campaign.SeatOf(back->Id()), std::optional(IronsideSeat));
    CHECK_EQ(Session().Campaign.Seats[IronsideSeat].Name, shown);
    CHECK(room.Coop().Seen().Seats[IronsideSeat].starts_with(SeatStart(IronsideSeat, shown)));
    CHECK(!MCRefusedNames::Holds(room.Document()->get().GetInnerRML(), refused));
    Settle();
    const std::vector<std::vector<uint8_t>> sent = kestrel->Recorded();
    CHECK(MCRefusedNames::Holding(sent, shown) > 0);
    CHECK_EQ(MCRefusedNames::Holding(sent, refused), size_t{0});

    // What a guest reads in an earlier version's host's messages: its table's rows, and an ask's name.
    MCCoopSeatTable table = Session().TableShown();
    table.Rows[IronsideSeat].Name = refused;
    const std::optional<MCCoopSeatTable> read = MCReadCoopSeats(MCCoopSeatsMessage(table));
    REQUIRE(read.has_value());
    CHECK_EQ(read->Rows[IronsideSeat].Name, shown);
    CHECK_EQ(read->Rows[KestrelSeat].Name, KestrelName);
}

/// <summary>
/// Port-only (Redux HD): a co-op host alone in the room, no one joined yet, sets DIFFICULTY: a click on EASY sets it, and
/// CLASSIC's row steps (what it asks: MCCoopSession::CanSetDifficulty). Both did nothing until a guest joined.
/// </summary>
TEST_CASE_ISOLATED("game: a co-op host alone in the room sets the difficulty")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    const MCTestGame::KeepPrefs keptPrefs;
    std::optional<MCTestGame::PinnedSaves> pinned;
    StartRoomGame(pinned);
    HostKeptRoom(LoneDifficultyPort, TwoSeats);
    MCRoomScreen& room = RoomShown();
    REQUIRE_EQ(GameDifficulty, MCPrefsDefaults::Difficulty);
    CHECK(MCCoopSession::CanSetDifficulty());

    REQUIRE(MCRemadeTest::Visible(room, MCCoopRoomView::DifficultyId));
    Rml::Element* difficulty = room.Document()->get().GetElementById(MCCoopRoomView::DifficultyId);
    REQUIRE(difficulty != nullptr);
    MCTestGuest::RealClickOn(*difficulty->GetChild(GuestDifficulty));
    Settle();
    CHECK_EQ(GameDifficulty, GuestDifficulty);
    CHECK_EQ(MCRmlKit::Choice(*difficulty), GuestDifficulty);
    CHECK_EQ(room.Coop().Seen().Difficulty, std::string("Easy"));
}

/// <summary>
/// Port-only (Redux HD; the workspace's SPEC-coop.md, "Joining"): a newcomer to a campaign begun (a key it keeps no
/// seat for) waits under NOT IN A SEAT, BEGIN PLANNING off; the host's REPLACE KESTREL on its card (she being away),
/// pressed from the keys and agreed to, seats it there: Kestrel's company its own, the seat kept for its key, BEGIN
/// PLANNING on.
/// </summary>
TEST_CASE_ISOLATED("game: a co-op room's newcomer waits until the host seats them in an absent player's seat")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    std::optional<MCTestGame::PinnedSaves> pinned;
    StartRoomGame(pinned);
    HostKeptRoom(NewcomerPort, ThreeSeats);
    MCRoomScreen& room = RoomShown();
    const std::unique_ptr<Guest> ironside =
        JoinAndAsk(NewcomerPort, IronsideName, MCTestGuest::CoopSecretFor(IronsideSeat));
    const std::string talonSecret = MCTestGuest::CoopSecretFor(NewcomerKeySeat);
    const std::unique_ptr<Guest> talon = JoinAndAsk(NewcomerPort, TalonName, talonSecret);

    // Talon waits: not in a seat, the room's start off; the host's REPLACE KESTREL (seat 3's, open) on its card alone.
    MCCoopRoomView::MCSeen seen = room.Coop().Seen();
    CHECK_EQ(seen.Waiting, std::vector<std::string>{std::string(TalonName)});
    CHECK(!Session().Campaign.SeatOf(talon->Id()).has_value());
    CHECK(seen.Seats[KestrelSeat].starts_with(SeatStart(KestrelSeat, "Kestrel's seat", "Open")));
    CHECK_EQ(
        std::ranges::count_if(seen.Buttons, [](const std::string& button) { return button.starts_with("Talon: "); }),
        1);
    CHECK(std::ranges::contains(seen.Buttons, "Talon: Replace Kestrel"));
    Settle();
    CHECK(!GlobalLog()->Room.CanStart);
    CHECK(!room.Seen().CanBegin);
    const std::string kestrels = FactsIn(seen.Seats[KestrelSeat]);

    // From the keys: REPLACE KESTREL on Talon's card, Enter; then its question's REPLACE.
    Rml::Element* button = WaitingSeatButton(room, "Replace Kestrel");
    REQUIRE(button != nullptr);
    button->Focus(true);
    MCScreenInput::RealKey(SDL_SCANCODE_RETURN);
    Settle();
    MCTestGuest::PressDialogOk();
    CHECK_EQ(Session().Campaign.SeatOf(talon->Id()), std::optional(KestrelSeat));
    CHECK_EQ(Session().Campaign.Seats[KestrelSeat].Key, MCCoopSeatKey(Session().Campaign.Id, talonSecret));
    CHECK_EQ(Session().Campaign.Seats[KestrelSeat].Name, std::string(TalonName));
    seen = room.Coop().Seen();
    CHECK(seen.Waiting.empty());
    CHECK_EQ(seen.Seats[KestrelSeat], SeatStart(KestrelSeat, TalonName) + kestrels);
    CHECK(SettleUntil([&room] { return room.Seen().CanBegin; }));
}

/// <summary>
/// Port-only (Redux HD; the workspace's SPEC-coop.md, "Joining" and "Done means"): the host's button that gives an absent
/// player's seat to a newcomer names whom it replaces and asks first, saying what the newcomer takes over. CANCEL
/// changes nothing; nor does REPLACE once the absent player has come back, or once the seat is another absent player's;
/// agreed to while they're away, the seat and its company are the newcomer's. Red before: "Seat 3", done unasked.
/// </summary>
TEST_CASE_ISOLATED("game: a co-op room's host is asked before an absent player is replaced for good")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    const MCTestGame::KeepPrefs keptPrefs;
    std::optional<MCTestGame::PinnedSaves> pinned;
    StartRoomGame(pinned);
    HostKeptRoom(ReplacePort, ThreeSeats);
    MCRoomScreen& room = RoomShown();
    const std::string talonSecret = MCTestGuest::CoopSecretFor(NewcomerKeySeat);
    const std::unique_ptr<Guest> talon = JoinAndAsk(ReplacePort, TalonName, talonSecret);
    const std::string id = Session().Campaign.Id;
    const std::string kestrelKey = MCCoopSeatKey(id, MCTestGuest::CoopSecretFor(KestrelSeat));
    constexpr int SeatOfIronside = static_cast<int>(IronsideSeat + 1);
    constexpr int SeatOfKestrel = static_cast<int>(KestrelSeat + 1);

    // What replacing could change: who holds each seat and who sits there, the save and the copy kept.
    const auto holdings = [&id]
    {
        std::vector<std::tuple<std::string, std::string, bool, uint32_t>> seats;
        std::ranges::transform(
            Session().Campaign.Seats, std::back_inserter(seats), [](const MCCoopSeat& seat)
            { return std::tuple(seat.Key, seat.Name, seat.Present, seat.Present ? seat.Player : 0); });
        return std::tuple(seats, Session().Campaign.Serial, Session().SeatImages(), MCCoopCampaign::ReadCopy(id));
    };

    // Ironside's and Kestrel's seats, both away: each button by its player's name.
    CHECK_EQ(
        room.Coop().Seen().Buttons,
        (std::vector<std::string>{"Fox: Seat 2", "Fox: Seat 3", "Talon: Replace Ironside", "Talon: Replace Kestrel"}));
    Rml::Element* button = WaitingSeatButton(room, "Replace Kestrel");
    CHECK(button != nullptr);

    if (button != nullptr)
    {
        button->Focus(true);
        Shot("coop_room_replace");
    }

    // Asked, then cancelled: nothing changed.
    const auto before = holdings();
    REQUIRE(room.Coop().PressSeat(talon->Id(), SeatOfKestrel));
    Settle();
    REQUIRE(MCRmlDialogs::Shown());
    CHECK_EQ(MCRmlDialogs::Dialog()->Said().Eyebrow, RoomGameName);
    CHECK_EQ(MCRmlDialogs::Dialog()->Said().Heading, "Replace Kestrel with Talon?");
    CHECK_EQ(MCRmlDialogs::Dialog()->Said().Text, "Talon takes over Kestrel's seat, with its 'Mechs, pilots and RP.");
    CHECK_EQ(MCRmlDialogs::Dialog()->Said().Main, "Replace");
    CHECK_EQ(MCRmlDialogs::Dialog()->Said().Other, "Cancel");
    Shot("coop_room_replace_question");
    MCRmlDialogs::Dialog()->PressOther();
    Settle();
    CHECK(!MCRmlDialogs::Shown());
    CHECK(holdings() == before);
    CHECK_EQ(room.Coop().Seen().Waiting, std::vector<std::string>{std::string(TalonName)});
    // The button that asks nothing never replaces anyone, whatever drew it.
    CHECK(!MCCoopRoomModel(room.Coop().Model()).Seat(talon->Id(), SeatOfKestrel));
    CHECK(holdings() == before);

    // Asked again with Kestrel in the room, and she takes her seat before the host agrees: hers still, said in the host's
    // chat, under the name she had (its accent the chat's byte, its '%' a letter: a player's game gives any name). (A player
    // joining now would end the question unanswered, the room's file check said in its place.)
    const std::unique_ptr<Guest> kestrel = JoinRoom(ReplacePort, KestrelName);
    Session().Campaign.Seats[KestrelSeat].Name = "Zo\xc3\xab %fc2";
    Settle();
    REQUIRE(room.Coop().PressSeat(talon->Id(), SeatOfKestrel));
    Settle();
    kestrel->AskSeat(MultiPlayer()->SessionManager->MyPlayerID, MCTestGuest::CoopSecretFor(KestrelSeat));
    REQUIRE(SettleUntil([&kestrel] { return Session().Campaign.SeatOf(kestrel->Id()).has_value(); }));
    Settle();
    REQUIRE_EQ(Session().Campaign.SeatOf(kestrel->Id()), std::optional(KestrelSeat));
    const auto back = holdings();
    MCTestGuest::PressDialogOk();
    CHECK(holdings() == back);
    CHECK_EQ(Session().Campaign.Seats[KestrelSeat].Key, kestrelKey);
    CHECK(!Session().Campaign.SeatOf(talon->Id()).has_value());
    constexpr std::string_view KestrelIsBack = "Zo\xeb %%fc2 is back and keeps their seat.";
    CHECK_EQ(TimesSaid(KestrelIsBack), 1);

    // Asked of Ironside's seat, which is then Kestrel's (the host moved her there, and she left): not the player the host
    // agreed to replace, so no one is.
    const std::optional<MCRmlDialog::MCSay> ofIronside =
        room.Coop().Model().ReplaceQuestion(talon->Id(), SeatOfIronside);
    REQUIRE(ofIronside.has_value());
    CHECK_EQ(ofIronside->Heading, "Replace Ironside with Talon?");
    REQUIRE(room.Coop().PressSeat(kestrel->Id(), SeatOfIronside));
    const uint32_t kestrelId = kestrel->Id();
    kestrel->Leave();
    REQUIRE(SettleUntil([kestrelId] { return !Session().Campaign.SeatOf(kestrelId).has_value(); }));
    Settle();
    const auto moved = holdings();
    ofIronside->OnMain();
    Settle();
    CHECK(holdings() == moved);
    CHECK_EQ(Session().Campaign.Seats[IronsideSeat].Key, kestrelKey);
    CHECK_EQ(TimesSaid(KestrelIsBack), 1);

    // Agreed to while she's away: the seat Talon's, its company as it was, Kestrel's key in none.
    CHECK(std::ranges::contains(room.Coop().Seen().Buttons, "Talon: Replace Kestrel"));
    const std::string company = FactsIn(room.Coop().Seen().Seats[IronsideSeat]);
    REQUIRE(room.Coop().PressSeat(talon->Id(), SeatOfIronside));
    Settle();
    MCTestGuest::PressDialogOk();
    CHECK_EQ(Session().Campaign.SeatOf(talon->Id()), std::optional(IronsideSeat));
    CHECK_EQ(Session().Campaign.Seats[IronsideSeat].Key, MCCoopSeatKey(id, talonSecret));
    CHECK(std::ranges::none_of(Session().Campaign.Seats,
                               [&kestrelKey](const MCCoopSeat& seat) { return seat.Key == kestrelKey; }));
    CHECK_EQ(room.Coop().Seen().Seats[IronsideSeat], SeatStart(IronsideSeat, TalonName) + company);
}

/// <summary>
/// Port-only (Redux HD; the workspace's SPEC-coop.md, "Joining"): in a campaign begun with two, a newcomer waits, the
/// campaign's third seat shown as NEW SEAT with the company it would open with; the host's SEAT 3 seats it there.
/// </summary>
TEST_CASE_ISOLATED("game: a co-op room's host seats a newcomer in a third seat of its own")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    std::optional<MCTestGame::PinnedSaves> pinned;
    StartRoomGame(pinned);
    HostKeptRoom(NewSeatPort, TwoSeats);
    MCRoomScreen& room = RoomShown();
    const std::unique_ptr<Guest> ironside =
        JoinAndAsk(NewSeatPort, IronsideName, MCTestGuest::CoopSecretFor(IronsideSeat));
    const std::unique_ptr<Guest> talon =
        JoinAndAsk(NewSeatPort, TalonName, MCTestGuest::CoopSecretFor(NewcomerKeySeat));

    MCCoopRoomView::MCSeen seen = room.Coop().Seen();
    REQUIRE_EQ(seen.Seats.size(), ThreeSeats.size());
    CHECK(seen.Seats[KestrelSeat].starts_with(SeatStart(KestrelSeat, "New seat", "Open")));
    CHECK_EQ(seen.Waiting, std::vector<std::string>{std::string(TalonName)});
    CHECK(std::ranges::contains(seen.Buttons, "Talon: Seat 3"));
    CHECK(!room.Seen().CanBegin);
    const std::string opening = FactsIn(seen.Seats[KestrelSeat]);

    // SEAT 3 pressed (as its click does), asking nothing: the campaign's third seat opened for Talon, with the company
    // it opens with.
    REQUIRE(room.Coop().PressSeat(talon->Id(), static_cast<int>(KestrelSeat + 1)));
    CHECK(!MCRmlDialogs::Shown());
    Settle();
    REQUIRE_EQ(Session().Campaign.Seats.size(), ThreeSeats.size());
    CHECK_EQ(Session().Campaign.SeatOf(talon->Id()), std::optional(KestrelSeat));
    seen = room.Coop().Seen();
    CHECK(seen.Waiting.empty());
    CHECK_EQ(seen.Seats.size(), ThreeSeats.size());
    CHECK_EQ(seen.Seats[KestrelSeat], SeatStart(KestrelSeat, TalonName) + opening);
    CHECK(SettleUntil([&room] { return room.Seen().CanBegin; }));
}

/// <summary>
/// Port-only (Redux HD; the workspace's SPEC-coop.md, "Joining"): a guest whose key the campaign keeps a seat for sits
/// in it at once: its room shows LAN · CO-OP, the seats as the host's table tells them (no seat buttons), the mission
/// from its briefing, the host's difficulty (its own Preferences left), and waits for the host to begin planning.
/// </summary>
TEST_CASE_ISOLATED("game: a co-op room's guest is seated by its key at once, and sees the host's difficulty")
{
    PlayGuestView(GuestPort, true);
}

/// <summary>
/// Port-only (Redux HD; the workspace's SPEC-coop.md, "Joining"): a guest new to the campaign waits under NOT IN A SEAT
/// ("Waiting for Fox to seat you"), Kestrel's seat open with her company; the host seats it there, and it waits for the
/// host to begin planning, Kestrel's company its own.
/// </summary>
TEST_CASE_ISOLATED(
    "game: a co-op room's newcomer waits for the host to seat them, then sits in an absent player's seat")
{
    PlayGuestView(WaitingGuestPort, false);
}

namespace
{
    /// <summary>Fox's resource points <see cref="NewerCopyMark"/> in <paramref name="campaign"/>.</summary>
    void RicherHost(MCCoopCampaign& campaign)
    {
        campaign.Seats[0].Company.ResourcePoints = NewerCopyMark;
    }

    /// <summary>
    /// Port-only (the workspace's SPEC-coop.md, "Seats and the save"): the room's campaign as a copy of it at serial
    /// <paramref name="serial"/>, played apart as <paramref name="play"/> changes it or the shop (Fox richer); seat
    /// <paramref name="seat"/> (the first: Fox's, this game's) kept for key <paramref name="key"/>.
    /// </summary>
    std::vector<uint8_t> NewerCopy(uint32_t serial, std::string_view key, size_t seat = 0,
                                   const std::function<void(MCCoopCampaign&)>& play = RicherHost)
    {
        const std::expected<std::vector<uint8_t>, std::string> kept = MCCoopCampaign::ReadCopy(Session().Campaign.Id);
        REQUIRE(kept.has_value());
        std::expected<MCCoopCampaign, std::string> copy = MCCoopCampaign::FromImage(*kept);
        REQUIRE(copy.has_value());
        copy->Serial = serial;
        copy->Seats.at(seat).Key = key;
        play(*copy);
        // An image is the logistics' at its mission (the room's is the campaign's).
        const int32_t mission = std::exchange(GlobalLog()->CurrentMission, copy->Mission);
        const std::expected<std::vector<uint8_t>, std::string> image = copy->Image();
        GlobalLog()->CurrentMission = mission;
        REQUIRE(image.has_value());
        return *image;
    }
}

namespace
{
    // ---- The two-game tests: the guest's copy ----

    /// <summary>The host's next save: a point more for the guest's seat, which saves the campaign again and tells the guest its serial.</summary>
    void SaveAgain()
    {
        const uint32_t serial = Session().Campaign.Serial;
        Session().Campaign.Seats[IronsideSeat].Company.ResourcePoints++;
        Session().SeatChanged(IronsideSeat);
        CHECK(MCSerialBefore(serial, Session().Campaign.Serial));
    }

    /// <summary>The serial of the copy of campaign <paramref name="id"/> this game keeps; none without one it reads.</summary>
    std::optional<uint32_t> KeptSerial(std::string_view id)
    {
        const std::expected<MCCoopCopy, std::string> facts = MCCoopCampaign::ReadCopy(id).and_then(
            [](const std::vector<uint8_t>& copy) { return MCCoopCampaign::Facts(copy); });
        return facts.has_value() ? std::optional(facts->Serial) : std::nullopt;
    }

    /// <summary>
    /// The host's game's room (the peer's), open for the guest: Fox hosts the campaign kept with the guest's seat
    /// (Ironside's), and with <paramref name="ownLine"/> leaves the guest a further line of it to bring.
    /// </summary>
    void OpenForACopy(const std::filesystem::path& folder, std::string_view port, bool ownLine)
    {
        MCTwoGames::PlayTo("the guest's key", [&folder] { return std::filesystem::exists(folder / GuestCopyFile); });
        std::array<std::string, 2> copies{};
        copies[IronsideSeat] = MCTwoGames::Heard(folder / GuestCopyFile);
        HostKeptRoom(port, TwoSeats, copies);
        const std::string id = Session().Campaign.Id;

        if (ownLine)
        {
            const std::vector<uint8_t> further = NewerCopy(Session().Campaign.Serial + 1, MCCoopSeatKey(id));
            // Whole before the signal its guest waits for.
            std::ofstream file(folder / OwnLineFile, std::ios::binary);
            file.write(reinterpret_cast<const char*>(further.data()), static_cast<std::streamsize>(further.size()));
            REQUIRE(file.good());
        }

        MCTwoGames::Say(folder / HostingSignal, id);
    }

    /// <summary>
    /// The host's game (the peer's): Fox hosts the campaign kept with the guest's seat (Ironside's), and with
    /// <paramref name="ownLine"/> leaves the guest a further line of it to bring. The guest seated and its save taken, kept
    /// or not, BEGIN PLANNING is on and the mission's start would wait for nothing; then a save each time the guest asks.
    /// </summary>
    void HostForACopy(const std::filesystem::path& folder, std::string_view port, bool ownLine)
    {
        std::optional<MCTestGame::PinnedSaves> pinned;
        REQUIRE(MCTestGame::StartLogistics([&pinned] { pinned.emplace(); }));
        OpenForACopy(folder, port, ownLine);
        MCRoomScreen& room = RoomShown();
        MCTwoGames::PlayTo("the guest's save taken",
                           [&room]
                           {
                               const std::shared_ptr<MCFidpPlayer> guest = MCTestGuest::PlayerNamed(IronsideName);
                               return guest != nullptr && Session().Campaign.SeatOf(guest->Id).has_value() &&
                                      room.Coop().Seen().CanBegin;
                           });
        // Told what became of the guest's copy; one held back on purpose isn't a copy its disk didn't take.
        CHECK_EQ(Session().CopyNotKept(MCTestGuest::PlayerNamed(IronsideName)->Id), !ownLine);
        CHECK(MCCoopSession::SavesTaken());
        room.PressBegin();
        MCTwoGames::PlayTo("the host's planning",
                           [] { return MCCampaignMenu::Shown() && Session().OwnSeatIn.has_value(); });

        for (int32_t save = 1; !std::filesystem::exists(folder / DoneSignal); save++)
        {
            const std::filesystem::path asked = folder / std::format(SaveSignalFormat, save);
            MCTwoGames::PlayTo(
                "the guest's next ask, or its end", [&folder, &asked]
                { return std::filesystem::exists(asked) || std::filesystem::exists(folder / DoneSignal); });

            if (std::filesystem::exists(asked))
            {
                SaveAgain();
            }
        }

        CHECK(MCCoopSession::SavesTaken());
    }

    /// <summary>The campaign a guest joins with its own copy (<see cref="JoinWithACopy"/>), and its own further line of it.</summary>
    struct MCJoined
    {
        std::string Id;
        std::vector<uint8_t> OwnLine;
    };

    /// <summary>
    /// The guest's game, started: joins <paramref name="fox"/>'s room (<see cref="OpenForACopy"/>) as Ironside, its folder
    /// not taking the campaign's copy, or (<paramref name="ownLine"/>) with its own further line of the campaign kept;
    /// the host's save held.
    /// </summary>
    MCJoined JoinWithACopy(const std::filesystem::path& folder, MCTestGuest::PeerProcess& fox, std::string_view port,
                           bool ownLine)
    {
        MCTwoGames::Say(folder / GuestCopyFile, MCCoopSeatSecret());
        MCTestGuest::OpenLan();
        MCTwoGames::PlayTo("the host's room",
                           [&] { return std::filesystem::exists(folder / HostingSignal) || fox.Ended(); });
        REQUIRE(!fox.Ended());
        const auto read = [&folder](std::string_view name)
        { return MCTwoGames::Heard(folder / name, std::ios::binary); };

        const std::string own = ownLine ? read(OwnLineFile) : std::string();
        MCJoined joined{.Id = read(HostingSignal), .OwnLine = {own.begin(), own.end()}};

        if (ownLine)
        {
            REQUIRE_EQ(MCCoopCampaign::KeepCopy(joined.OwnLine), MCCoopKept::Kept);
        }
        else
        {
            MCTestGuest::BlockCoopCopy(joined.Id);
        }

        MCTestGuest::JoinFromLan(port, IronsideName);
        MCTwoGames::PlayTo("the host's campaign",
                           [&joined]
                           {
                               const MCOptionalRef<MCCoopSession> session = MCCoopSession::Current();
                               return session.has_value() && session->get().Campaign.Id == joined.Id &&
                                      !session->get().SeatImages().empty();
                           });
        return joined;
    }

    /// <summary>
    /// The guest's game (this test's): joins Fox's room as Ironside, whose seat the campaign keeps, its folder not taking
    /// the campaign's copy, or (<paramref name="ownLine"/>) with its own further line of the campaign kept. Its chat and
    /// its copy through the room and the planning, the host saving again as it asks.
    /// </summary>
    void KeepACopy(std::string_view port, bool ownLine)
    {
        MCScratchFolder folder("mc_tests_coop_copy", port);
        // Before this game opens its sockets, which the peer would hold too.
        MCTestGuest::PeerProcess fox(HostName,
                                     {{std::string(FolderOption), MCFileSystem::ToUtf8(folder.Path())},
                                      {std::string(PortOption), std::string(port)},
                                      {std::string(GuestOption), std::string(ownLine ? OwnLineGuest : UnkeptGuest)}});
        std::optional<MCTestGame::PinnedSaves> pinned;
        StartRoomGame(pinned);
        const auto [id, ownBytes] = JoinWithACopy(folder.Path(), fox, port, ownLine);
        // In the room: told once when the save it took isn't its copy; its own line, held back on purpose, not a word.
        const ptrdiff_t unkept = ownLine ? 0 : 1;
        CHECK(SettleUntil([unkept] { return TimesSaid(MCCoopSession::CopyNotSavedText) == unkept; }));

        // The planning begins for both games all the same.
        MCTwoGames::PlayTo("this game's planning",
                           [] { return MCCampaignMenu::Shown() && Session().OwnSeatIn.has_value(); });
        Settle();
        const ptrdiff_t said = TimesSaid(MCCoopSession::CopyNotSavedText);
        CHECK_EQ(said, unkept);
        int32_t saves = 0;
        const auto nextSave = [&folder, &saves]
        {
            const uint32_t serial = Session().Campaign.Serial;
            MCTwoGames::Say(folder.Path() / std::format(SaveSignalFormat, ++saves), "1");
            MCTwoGames::PlayTo("the host's next save",
                               [serial] { return MCSerialBefore(serial, Session().Campaign.Serial); });
            MCCoopHostSide::WriteCopy(Session());
            Settle();
        };

        if (ownLine)
        {
            // Its own line its copy until the host's next save, kept then: nothing to say through it all.
            CHECK((MCCoopCampaign::ReadCopy(id) == std::expected<std::vector<uint8_t>, std::string>(ownBytes)));
            nextSave();
            CHECK_EQ(KeptSerial(id), std::optional(Session().Campaign.Serial));
            CHECK_EQ(TimesSaid(MCCoopSession::CopyNotSavedText), 0);
        }
        else
        {
            // The next isn't kept either: not said again. The one after, its folder writable, is; nothing to say.
            nextSave();
            CHECK_EQ(TimesSaid(MCCoopSession::CopyNotSavedText), said);
            MCTestGuest::UnblockCoopCopy(id);
            CHECK(!KeptSerial(id).has_value());
            nextSave();
            CHECK_EQ(KeptSerial(id), std::optional(Session().Campaign.Serial));
            CHECK_EQ(TimesSaid(MCCoopSession::CopyNotSavedText), said);

            // One not kept after that is said again.
            MCTestGuest::BlockCoopCopy(id);
            nextSave();
            CHECK_EQ(TimesSaid(MCCoopSession::CopyNotSavedText), said + 1);
            MCTestGuest::UnblockCoopCopy(id);
        }

        MCTwoGames::Say(folder.Path() / DoneSignal, "1");
        CHECK(fox.Passed());
    }

    /// <summary>A copies' test's part: the host's when its options say so, else the guest's.</summary>
    void PlayACopy(std::string_view port, bool ownLine)
    {
        if (!MCTestGame::Available())
        {
            return;
        }

        if (const auto folder = MCTest::Option(FolderOption); folder.has_value())
        {
            const auto hostPort = MCTest::Option(PortOption);
            const auto guest = MCTest::Option(GuestOption);
            REQUIRE(hostPort.has_value());
            REQUIRE(guest.has_value());
            HostForACopy(MCFileSystem::FromUtf8(*folder), *hostPort, *guest == OwnLineGuest);
            return;
        }

        KeepACopy(port, ownLine);
    }
}

/// <summary>
/// Port-only (Redux HD; the workspace's SPEC-coop.md, "Seats and the save" and "Done means"): a guest whose folder can't
/// be written takes the host's save all the same: its chat says once that its copy wasn't saved, the host hears it was
/// taken but not kept, and the planning begins; the next save that can be written is kept, and one that can't after it
/// is said again. Red before: a line in its log alone, the host told the copy was kept.
/// </summary>
TEST_CASE_ISOLATED("game: a co-op guest whose copy can't be saved is told so, plans on, and keeps the next that can")
{
    PlayACopy(UnkeptCopyPort, false);
}

/// <summary>
/// Port-only (Redux HD; the workspace's SPEC-coop.md, "Seats and the save"): a guest whose own line of the campaign is
/// further on keeps it in the room, the host's save held back on purpose until the planning: never called a copy that
/// wasn't saved, in its chat or to the host; the host's next save is its copy.
/// </summary>
TEST_CASE_ISOLATED("game: a co-op guest's own line of the campaign, held back in the room, isn't a copy not saved")
{
    PlayACopy(OwnLinePort, true);
}

namespace
{
    // ---- The room goes on under its next host ----

    /// <summary>The bytes of this game's copy of campaign <paramref name="id"/>; empty without one.</summary>
    std::vector<uint8_t> KeptBytes(std::string_view id)
    {
        return MCCoopCampaign::ReadCopy(id).value_or(std::vector<uint8_t>());
    }

    /// <summary>The save this game's co-op session makes of what it holds.</summary>
    std::vector<uint8_t> SaveHeld()
    {
        return Session().MakeSave().value_or(std::vector<uint8_t>());
    }

    /// <summary>The host elsewhere (MCCoopHostSide::AsGuestTold), Ironside, gone: the room this game's.</summary>
    void HostGone()
    {
        MCCoopHostSide::HostGone(IronsideName);
    }

    /// <summary>The save the host was sending lost with it: none of it held.</summary>
    void LoseSaveHeld()
    {
        Session().Campaign = {};
        Session().HoldImages({});
    }

    /// <summary>The room's mission as the host sees it loaded and BEGIN PLANNING lit, the room listed as the campaign's.</summary>
    void CheckRoomGoesOn()
    {
        REQUIRE(SettleUntil([] { return RoomShown().Coop().Seen().CanBegin; }));
        CHECK(MCCoopListings::Hosted().has_value());
    }

    /// <summary>The room left for the LAN games, which say <paramref name="line"/>.</summary>
    void CheckLeftSaying(std::string_view line)
    {
        CHECK(!Session().Hosting);
        CHECK(!GlobalLog()->Room.CanStart);
        REQUIRE(SettleUntil([] { return MCTestGuest::OnLan() && !MCTestGuest::DialogText().empty(); }));
        CHECK_EQ(MCTestGuest::DialogText(), std::string(line));
    }

    /// <summary>
    /// The host's game (the peer's) of a room it leaves: Fox's (<see cref="OpenForACopy"/>), by its EXIT once the test's
    /// game has seen it.
    /// </summary>
    void HostUntilLeft(const std::filesystem::path& folder, std::string_view port, bool ownLine)
    {
        std::optional<MCTestGame::PinnedSaves> pinned;
        REQUIRE(MCTestGame::StartLogistics([&pinned] { pinned.emplace(); }));
        OpenForACopy(folder, port, ownLine);
        MCTwoGames::PlayTo("the word to leave", [&folder] { return std::filesystem::exists(folder / SeenSignal); });
        MCRoomEnd::Leave();
        Settle();
    }

    /// <summary>The co-op room as its host sees it, in the look shown.</summary>
    void CheckHostsRoom()
    {
        MCRoomScreen& room = RoomShown();
        REQUIRE(SettleUntil([&room] { return room.Coop().Seen().CanBegin; }));
        const MCCoopRoomView::MCSeen seen = room.Coop().Seen();
        REQUIRE_EQ(seen.Seats.size(), size_t{3});
        CHECK(seen.Seats[0].starts_with(SeatStart(0, "Fox's seat", "Open")));
        CHECK(seen.Seats[IronsideSeat].starts_with(SeatStart(IronsideSeat, IronsideName, "Host")));
        CHECK(seen.Copy.starts_with("Ironside's copy"));
        CHECK(seen.CanChange);
        CHECK(room.Seen().Hosting);
        Rml::Element* const begin = MCTestGuest::ElementOf(room, "begin");
        REQUIRE(begin != nullptr);
        CHECK(begin->IsVisible(true));
    }

    /// <summary>
    /// The guest's game (this test's): in Fox's room with its own line of the campaign kept, or
    /// (<paramref name="ownLine"/> false) its folder not taking the campaign's copy; Fox leaves, and this game hosts
    /// Fox's campaign on, in both looks, into its planning.
    /// </summary>
    void CarryOnWithACopy(std::string_view port, bool ownLine)
    {
        MCScratchFolder folder("mc_tests_coop_left", port);
        // Before this game opens its sockets, which the peer would hold too.
        MCTestGuest::PeerProcess fox(HostName,
                                     {{std::string(FolderOption), MCFileSystem::ToUtf8(folder.Path())},
                                      {std::string(PortOption), std::string(port)},
                                      {std::string(GuestOption), std::string(ownLine ? OwnLineGuest : UnkeptGuest)}});
        const MCTestGame::KeepPrefs keptPrefs;
        std::optional<MCTestGame::PinnedSaves> pinned;
        StartRoomGame(pinned);
        const auto [id, ownBytes] = JoinWithACopy(folder.Path(), fox, port, ownLine);
        const std::vector<uint8_t> saved = SaveHeld();
        const uint32_t serial = Session().Campaign.Serial;
        CHECK(saved != ownBytes);
        Settle();
        MCTwoGames::Say(folder.Path() / SeenSignal, "1");
        MCTwoGames::PlayTo("the room this game's", [] { return MultiPlayer()->IsHost != 0 && Session().Hosting; });

        // The campaign everyone was looking at, not the copy on this game's disk.
        CHECK(SaveHeld() == saved);
        CHECK_EQ(Session().Campaign.Serial, serial);
        CHECK(Session().Campaign.Seats[0].Company.ResourcePoints != NewerCopyMark);
        CheckHostsRoom();
        Shot(std::format("left to its guest {} 1", ownLine ? "with its own line" : "unkept"));
        MCMenusStyle::Press();
        Settle();
        CheckHostsRoom();
        Shot(std::format("left to its guest {} 2 the other look", ownLine ? "with its own line" : "unkept"));
        MCMenusStyle::Press();
        Settle();
        CHECK(MCCoopListings::Hosted().has_value());

        // This game's own line stays its copy until the planning, then is backed up.
        CHECK(KeptBytes(id) == ownBytes);
        const ptrdiff_t unkept = TimesSaid(MCCoopSession::NotSavedText);
        RoomShown().PressBegin();
        REQUIRE(SettleUntil([] { return MCCampaignMenu::Shown() && !MCScreenChange::Running(); }));
        REQUIRE(Session().OwnSeatIn.has_value());

        if (ownLine)
        {
            CHECK(KeptBytes(id) == saved);
            const std::vector<std::string> backups =
                MCFileSystem::FindFiles(GamePath(SavePath, std::format("{}-*", id), MCCoopCampaign::BackupExtension));
            REQUIRE_EQ(backups.size(), size_t{1});
            CHECK_EQ(TimesSaid(MCCoopSession::NotSavedText), unkept);
        }
        else
        {
            // Not taken by the disk still: said, and kept with the campaign's next change once it can be.
            CHECK(SettleUntil([unkept] { return TimesSaid(MCCoopSession::NotSavedText) == unkept + 1; }));
            MCTestGuest::UnblockCoopCopy(id);
            Session().SeatChanged(IronsideSeat);
            ResourcePoints++;
            Session().SeatChanged(IronsideSeat);
            CHECK(MCSerialBefore(serial, Session().Campaign.Serial));
            MCCoopHostSide::WriteCopy(Session());
            CHECK_EQ(KeptSerial(id), std::optional(Session().Campaign.Serial));
        }

        CHECK(fox.Passed());
    }

    /// <summary>A left room's test's part: the host's when its options say so, else the guest's.</summary>
    void PlayLeftRoom(std::string_view port, bool ownLine)
    {
        if (!MCTestGame::Available())
        {
            return;
        }

        if (const auto folder = MCTest::Option(FolderOption); folder.has_value())
        {
            const auto hostPort = MCTest::Option(PortOption);
            const auto guest = MCTest::Option(GuestOption);
            REQUIRE(hostPort.has_value());
            REQUIRE(guest.has_value());
            HostUntilLeft(MCFileSystem::FromUtf8(*folder), *hostPort, *guest == OwnLineGuest);
            return;
        }

        CarryOnWithACopy(port, ownLine);
    }
}

/// <summary>
/// Port-only (Redux HD; the workspace's SPEC-coop.md, "Leaving"): a co-op room whose host leaves goes on under this
/// game with the campaign its players were looking at, the host's, not this player's own line of it: the same save and
/// serial, the host's seat kept open for them, BEGIN PLANNING, CHANGE and the rest of the host's in both looks. The own
/// line stays this game's copy until the planning begins, then is kept beside it as a backup. Red before: the new host
/// hosted no campaign (no seats, no orders).
/// </summary>
TEST_CASE_ISOLATED("game: a co-op room's next host carries on its campaign, not their own line of it, which is kept")
{
    PlayLeftRoom(LeftOwnLinePort, true);
}

/// <summary>
/// Port-only (Redux HD; the workspace's SPEC-coop.md, "Leaving"): the same with a disk that didn't take the campaign's
/// copy: the room goes on from the save this game holds, which the chat says isn't saved, until its disk takes it.
/// </summary>
TEST_CASE_ISOLATED("game: a co-op room's next host carries on its campaign though its disk didn't take the copy")
{
    PlayLeftRoom(LeftUnkeptPort, false);
}

/// <summary>
/// Port-only (Redux HD; the workspace's SPEC-coop.md, "Leaving"): the room left to this game goes on from the last whole
/// save its host sent, byte for byte, every seat and the shop: also when the host had just changed the seats, its new
/// save still on its way, and this game's disk has another line of the campaign at that number, with another shop, or
/// alike in all the room shows of it (red before: that line's shop, or the line itself). Its room is a new one, signed
/// by this game's key under a nonce of its own, listed as the campaign's.
/// </summary>
TEST_CASE_ISOLATED("game: a co-op room left to a guest goes on from its host's last save, never its disk's copy")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    const MCTestGame::KeepPrefs keptPrefs;
    std::optional<MCTestGame::PinnedSaves> pinned;
    StartRoomGame(pinned);
    HostKeptRoom(LeftHeldPort, TwoSeats);
    const std::string id = Session().Campaign.Id;
    const std::vector<uint8_t> saved = KeptBytes(id);
    REQUIRE(!saved.empty());

    // This game's own line of the campaign: none (the host's save its copy), or played apart from the same save.
    enum class MCOwnLine : uint8_t
    {
        None,
        OtherShop,
        LooksAlike,
    };

    for (const MCOwnLine line : {MCOwnLine::None, MCOwnLine::OtherShop, MCOwnLine::LooksAlike})
    {
        const MCTest::Scope scope(line == MCOwnLine::None        ? "no line of its own"
                                  : line == MCOwnLine::OtherShop ? "its line's shop another"
                                                                 : "its line alike in all the room shows");
        MCCoopSeatTable told = Session().TableShown();
        std::vector<uint8_t> own = saved;

        if (KeptBytes(id) != saved)
        {
            REQUIRE_EQ(MCCoopCampaign::KeepHostsCopy(saved, false), MCCoopKept::Kept);
        }

        if (line != MCOwnLine::None)
        {
            own = NewerCopy(told.Serial + 1, MCCoopSeatKey(id), 0,
                            [line](MCCoopCampaign& campaign)
                            {
                                if (line == MCOwnLine::OtherShop)
                                {
                                    const auto listed = MCStore::ListedParts();
                                    const auto stocked =
                                        std::ranges::find_if(listed, [](const auto& part) { return part->Count > 0; });
                                    REQUIRE(stocked != listed.end());
                                    --(*stocked)->Count;
                                    return;
                                }

                                campaign.Seats[0].Company.ForceMechList->Mechs.front()->Armor[0].CurArmor = 1;
                            });
            REQUIRE_EQ(MCCoopCampaign::KeepHostsCopy(own, false), MCCoopKept::Kept);
        }

        AsGuestTold(told, saved);

        if (line != MCOwnLine::None)
        {
            // The host's next save, the seats' players told already.
            told.Serial++;

            if (line == MCOwnLine::OtherShop)
            {
                std::swap(told.Rows[0].Name, told.Rows[1].Name);
            }

            MCCoopSession::TakeSeatTable(told);
        }

        HostGone();
        REQUIRE(Session().Hosting);
        CHECK(SaveHeld() == saved);
        CHECK(KeptBytes(id) == own);
        CHECK_EQ(Session().Campaign.SeatOf(MultiPlayer()->SessionManager->MyPlayerID), std::optional<size_t>(0));
        const MCCoopSeatTable table = Session().TableShown();
        CHECK_EQ(table.Serial, MCCoopCampaign::Facts(saved).value_or(MCCoopCopy{}).Serial);
        CHECK(table.Nonce != told.Nonce);
        CHECK(MCCoopTableSigned(table));
        CheckRoomGoesOn();
    }
}

/// <summary>
/// Port-only (Redux HD; the workspace's SPEC-coop.md, "Leaving"): a co-op room's host gone before this game had loaded
/// its mission (its files still being checked): with the host's save the room goes on under this game, at the
/// campaign's mission; without it this game leaves it, saying why (red before: an ordinary room, no campaign, no word).
/// </summary>
TEST_CASE_ISOLATED("game: a co-op room left to a guest before its mission has loaded goes on, or is left saying why")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    const MCTestGame::KeepPrefs keptPrefs;
    std::optional<MCTestGame::PinnedSaves> pinned;
    StartRoomGame(pinned);
    HostKeptRoom(LeftLoadingPort, TwoSeats);
    const std::vector<uint8_t> saved = KeptBytes(Session().Campaign.Id);

    AsGuestTold(Session().TableShown(), saved);
    const std::string mission = std::exchange(GlobalLog()->Room.LoadedMission, {});
    HostGone();
    REQUIRE(Session().Hosting);
    CHECK(SettleUntil([&mission] { return GlobalLog()->Room.LoadedMission == mission; }));
    CheckRoomGoesOn();
    CHECK(SaveHeld() == saved);

    AsGuestTold(Session().TableShown());
    GlobalLog()->Room.LoadedMission.clear();
    HostGone();
    CheckLeftSaying("Ironside left before you had the campaign's save.");
}

/// <summary>
/// Port fix (Redux HD): a co-op host who leaves as the next mission's room opens, before sending the campaign's save again,
/// leaves it to this game, which holds that very save since the last mission: the room goes on, at the same campaign and
/// seats. Red before: the room's first word had this game drop it, and everyone was sent back to their games.
/// </summary>
TEST_CASE_ISOLATED("game: a co-op room left to a guest as its next mission's room opens goes on")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    const MCTestGame::KeepPrefs keptPrefs;
    std::optional<MCTestGame::PinnedSaves> pinned;
    StartRoomGame(pinned);
    HostKeptRoom(LeftAsItOpensPort, TwoSeats);
    const std::vector<uint8_t> saved = KeptBytes(Session().Campaign.Id);
    MCCoopSeatTable next = Session().TableShown();
    AsGuestTold(next, saved);
    MCCoopSignTable(next, MCRandomId(), MCTestGuest::CoopSecretFor(IronsideSeat));
    MCCoopSession::TakeSeatTable(next);
    HostGone();
    REQUIRE(Session().Hosting);
    CHECK(SaveHeld() == saved);
    CheckRoomGoesOn();
}

/// <summary>
/// Port fix (Redux HD; the workspace's SPEC-coop.md, "Leaving"): a room whose host went from a co-op campaign to a
/// match's map, then left, goes on under this game as a match's: the campaign it was told of is let go of as the map is
/// loaded, not as it's asked about. Red before: the room was the campaign's again, or its players sent back to their
/// games where its save hadn't come.
/// </summary>
TEST_CASE_ISOLATED("game: a room that went from a co-op campaign to a match stays a match's when its host leaves")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    const MCTestGame::KeepPrefs keptPrefs;
    std::optional<MCTestGame::PinnedSaves> pinned;
    StartRoomGame(pinned);
    HostKeptRoom(LeftForMatchPort, TwoSeats);
    AsGuestTold(Session().TableShown(), KeptBytes(Session().Campaign.Id));
    constexpr std::string_view Match = "data\\savegame\\ARENA.mpk";
    MCMPFileNameMessage named{};
    named.Header = PlainHeader(MCMPMessageType::LoadMission);
    const std::span<const uint8_t> head = LinkupBytes(named);
    std::vector<uint8_t> load(head.begin(), head.end());
    std::ranges::copy(Match, std::back_inserter(load));
    load.push_back(0);
    static_cast<void>(MCCoopRoom::Provide(Match));
    CHECK(MCCoopSession::RoomTold());
    HandleAppLoadMission(HostElsewhere, load);
    CHECK(!MCCoopSession::Current().has_value());
    HostGone();
    Settle();
    CHECK(!MCCoopSession::Current().has_value());
    CHECK(MCTestGuest::InRoom());
    CHECK_EQ(MCTestGuest::DialogText(), std::string());
    CHECK(!MCCoopRoom::MissionOf(GlobalLog()->Room.LoadedMission).has_value());
}

/// <summary>
/// Port-only (Redux HD; the workspace's SPEC-coop.md, "Joining"): a guest seated before the room lists it (two joining at
/// once: its ask read a moment before the room's seats are filled) keeps its seat, and loses it as it leaves the
/// session. Red before: the host's next look at the room took it for a player gone, and it never asked again.
/// </summary>
TEST_CASE_ISOLATED("game: a co-op guest seated before the room lists it keeps its seat")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    const MCTestGame::KeepPrefs keptPrefs;
    std::optional<MCTestGame::PinnedSaves> pinned;
    StartRoomGame(pinned);
    HostKeptRoom(UnlistedGuestPort, TwoSeats);
    const std::unique_ptr<Guest> ironside =
        JoinAndAsk(UnlistedGuestPort, IronsideName, MCTestGuest::CoopSecretFor(IronsideSeat));
    const uint32_t id = ironside->Id();
    REQUIRE_EQ(Session().Campaign.SeatOf(id), std::optional(IronsideSeat));
    const auto listed = std::ranges::find(GlobalLog()->Room.Seats, id, &MCRoomModel::MCSeat::Id);
    REQUIRE(listed != GlobalLog()->Room.Seats.end());
    listed->Id = MCRoomModel::NoPlayer;
    MCCoopSession::TendRoom();
    CHECK_EQ(Session().Campaign.SeatOf(id), std::optional(IronsideSeat));
    CHECK(Session().Asked(id));

    ironside->Leave();
    REQUIRE(SettleUntil([id] { return !Session().Campaign.SeatOf(id).has_value(); }));
    CHECK(!Session().Asked(id));
}

namespace
{
    /// <summary>
    /// A new campaign hosted at <paramref name="port"/> by this game alone, then by a host elsewhere who goes, with this
    /// game back from a planning of it if <paramref name="planned"/>; then Ironside comes.
    /// </summary>
    void LeaveNewRoom(std::string_view port, bool planned)
    {
        if (!MCTestGame::Available())
        {
            return;
        }

        const MCTestGame::KeepPrefs keptPrefs;
        std::optional<MCTestGame::PinnedSaves> pinned;
        StartRoomGame(pinned);
        MCTestGuest::OpenLan();
        MCTestGuest::HostFromLan(std::format(HostAddressFormat, port), HostName, RoomGameName, RoomPlayers);
        REQUIRE(SettleUntil(MCTestGuest::InRoom));
        REQUIRE(MCCoopSession::HostInRoom(MCSaves::StartFileOf(MCSaves::MCCampaign::Original), std::nullopt));
        Settle();
        const auto mechs = [](size_t seat) { return Session().TableShown().Rows.at(seat).Stock.Mechs; };
        const uint16_t alone = mechs(0);
        AsGuestTold(Session().TableShown(), SaveHeld());

        if (planned)
        {
            REQUIRE(MCCoopSession::PutOwnSeatIn());
            MCCoopSession::TakeOwnSeatOut();
        }

        HostGone();
        REQUIRE(SettleUntil([] { return RoomShown().Coop().Seen().CanBegin; }));
        CHECK(SettleUntil([planned] { return (RoomShown().Coop().Seen().Copy == "New campaign") == !planned; }));
        const std::unique_ptr<Guest> ironside =
            JoinAndAsk(port, IronsideName, MCTestGuest::CoopSecretFor(IronsideSeat));

        if (planned)
        {
            CHECK(!Session().Campaign.SeatOf(ironside->Id()).has_value());
            CHECK_EQ(mechs(0), alone);
            return;
        }

        CHECK_EQ(Session().Campaign.SeatOf(ironside->Id()), std::optional(IronsideSeat));
        // The start's 'Mechs dealt again between the two.
        CHECK_EQ(mechs(0) + mechs(IronsideSeat), int32_t{alone});
        CHECK(mechs(IronsideSeat) > 0);
    }
}

/// <summary>
/// Port-only (Redux HD; the workspace's SPEC-coop.md, "Leaving"): a new campaign's room left to this game before its
/// first planning is a new campaign still: a player who comes then is dealt in at once, as under its first host.
/// </summary>
TEST_CASE_ISOLATED("game: a new co-op campaign's room left to a guest still deals in who comes")
{
    LeaveNewRoom(LeftNewPort, false);
}

/// <summary>
/// Port-only (Redux HD; the workspace's SPEC-coop.md, "Leaving"): the same once its first mission has been planned, then
/// lost, which gives no save and no new table: what the planning bought stays each seat's, never dealt again to who
/// comes. Red before: it was a new campaign still, and the newcomer had half of everything.
/// </summary>
TEST_CASE_ISOLATED("game: a co-op campaign left to a guest after a first mission lost deals nobody's force again")
{
    LeaveNewRoom(LeftLostPort, true);
}

/// <summary>
/// Port-only (Redux HD; the workspace's SPEC-coop.md, "Seats and the save"): a guest's copy from a host who has gone,
/// further on than the save the room's next host goes on from, is this game's own line: held in the room, and backed up
/// as the planning's first save takes its place. Red before: taken for the next host's own, and written over.
/// </summary>
TEST_CASE_ISOLATED("game: a co-op guest's copy further on than the room's next host's save is backed up, not lost")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    const MCTestGame::KeepPrefs keptPrefs;
    std::optional<MCTestGame::PinnedSaves> pinned;
    StartRoomGame(pinned);
    HostKeptRoom(NextHostsOlderPort, TwoSeats);
    const std::string id = Session().Campaign.Id;
    const std::vector<uint8_t> older = KeptBytes(id);
    const MCCoopSeatTable table = Session().TableShown();
    constexpr uint32_t Further = 2;
    const std::vector<uint8_t> further = NewerCopy(table.Serial + Further, MCCoopSeatKey(id));
    const auto playedApart = [&id, &table](uint32_t past)
    {
        return NewerCopy(table.Serial + past, MCCoopSeatKey(id), 0,
                         [](MCCoopCampaign& campaign) { campaign.Seats[IronsideSeat].Company.ResourcePoints++; });
    };

    // The next host's saves since theirs from before: past the copy's serial, without what it has.
    const std::vector<uint8_t> savedSince = playedApart(Further + 1);
    const std::vector<uint8_t> next = playedApart(Further + 2);

    // The first host's last save, taken and kept.
    MCCoopSeatTable first = table;
    first.Serial += Further;
    AsGuestTold(first, further);
    REQUIRE(MCCoopSession::PutOwnSeatIn());
    MCCoopSession::TakeOwnSeatOut();
    AsGuestTold(first, further);
    MCCoopCampaign::FinishKeeping();
    REQUIRE_EQ(MCCoopCampaign::KeepHostsCopy(further, false), MCCoopKept::NotNewer);

    // The next host's room, from the save before: held, and again in that host's room after it (a mission lost, no one's
    // company changed: red before, taken for that host's own by then), and in the one after that, its saves past the
    // copy's serial by then (two seats' players swapped and back; red before, as the first was).
    MCCoopSeatTable second = table;
    second.HostKey = "the next host's";

    for (const auto& [nonce, past, save] :
         {std::tuple{"its room", 0u, &older}, std::tuple{"its room again", 0u, &older},
          std::tuple{"its room, saved in since", Further + 1, &savedSince}})
    {
        const MCTest::Scope scope{std::string(nonce)};
        second.Nonce = nonce;
        second.Serial = table.Serial + past;
        AsGuestTold(second, *save);
        MCCoopCampaign::FinishKeeping();
        CHECK(KeptBytes(id) == further);
    }

    // Its planning's first save.
    REQUIRE(MCCoopSession::PutOwnSeatIn());
    second.Serial++;
    MCCoopSession::TakeSeatTable(second);

    for (const std::vector<uint8_t>& message :
         MCCoopImageMessages(MCMPMessageType::CoopSave, {.CampaignId = id, .Serial = second.Serial}, next))
    {
        std::optional<MCCoopImagePiece> piece = MCReadCoopImage(message);
        REQUIRE(piece.has_value());
        static_cast<void>(MCCoopSession::TakeSavePiece(HostElsewhere, std::move(*piece)));
    }

    MCCoopCampaign::FinishKeeping();
    CHECK(KeptBytes(id) == next);
    const std::vector<std::string> backups = MCFileSystem::FindFiles(
        GamePath(SavePath, std::format("{}-{}-*", id, table.Serial + Further), MCCoopCampaign::BackupExtension));
    CHECK_EQ(backups.size(), size_t{1});
}

/// <summary>
/// Port-only (Redux HD; the workspace's SPEC-coop.md, "Hosting"): the co-op room shows every seat a campaign can have
/// from the start: a new campaign hosted alone, its host's seat, the next new one with its company, and the third open,
/// no company and no one seated there until the second is taken; then with a second player dealt in, the third the next
/// new one. Red before: two rows, the third added once a second player sat.
/// </summary>
TEST_CASE_ISOLATED("game: a co-op room shows all three seats from the start")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    const MCTestGame::KeepPrefs keptPrefs;
    std::optional<MCTestGame::PinnedSaves> pinned;
    StartRoomGame(pinned);
    MCTestGuest::OpenLan();
    MCTestGuest::HostFromLan(std::format(HostAddressFormat, AllSeatsPort), HostName, RoomGameName, RoomPlayers);
    REQUIRE(SettleUntil(MCTestGuest::InRoom));
    REQUIRE(MCCoopSession::HostInRoom(MCSaves::StartFileOf(MCSaves::MCCampaign::Original), std::nullopt));
    Settle();
    REQUIRE_EQ(Session().Campaign.Seats.size(), size_t{1});
    MCCoopRoomView::MCSeen seen = RoomShown().Coop().Seen();
    REQUIRE_EQ(seen.Seats.size(), MCCoopCampaign::MostSeats);
    CHECK(seen.Seats[0].starts_with(SeatStart(0, HostName, "Host")));
    CHECK(seen.Seats[IronsideSeat].starts_with(SeatStart(IronsideSeat, "New seat", "Open")));
    CHECK(FactsIn(seen.Seats[IronsideSeat]).ends_with(" RP"));
    CHECK_EQ(seen.Seats[KestrelSeat], SeatStart(KestrelSeat, "New seat", "Open"));

    // Ironside dealt in: the third the next new seat, its company shown.
    const std::unique_ptr<Guest> ironside =
        JoinAndAsk(AllSeatsPort, IronsideName, MCTestGuest::CoopSecretFor(IronsideSeat));
    REQUIRE_EQ(Session().Campaign.SeatOf(ironside->Id()), std::optional(IronsideSeat));
    Settle();
    seen = RoomShown().Coop().Seen();
    REQUIRE_EQ(seen.Seats.size(), MCCoopCampaign::MostSeats);
    CHECK(seen.Seats[IronsideSeat].starts_with(SeatStart(IronsideSeat, IronsideName)));
    CHECK(seen.Seats[KestrelSeat].starts_with(SeatStart(KestrelSeat, "New seat", "Open")));
    CHECK(FactsIn(seen.Seats[KestrelSeat]).ends_with(" RP"));
}

/// <summary>
/// Port-only (Redux HD; the workspace's SPEC-coop.md, "Joining"): in a new campaign, before its first planning, a
/// player gone from the room keeps their seat for their return: one who comes meanwhile is dealt a new seat, and with
/// three seats waits until the host seats them, asked before the absent player is replaced (red before: the newcomer
/// took the absent player's seat, and that player came back to another).
/// </summary>
TEST_CASE_ISOLATED("game: a new co-op campaign keeps a player's seat when they leave and another comes")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    const MCTestGame::KeepPrefs keptPrefs;
    std::optional<MCTestGame::PinnedSaves> pinned;
    StartRoomGame(pinned);
    MCTestGuest::OpenLan();
    MCTestGuest::HostFromLan(std::format(HostAddressFormat, FreshAwayPort), HostName, RoomGameName, RoomPlayers);
    REQUIRE(SettleUntil(MCTestGuest::InRoom));
    REQUIRE(MCCoopSession::HostInRoom(MCSaves::StartFileOf(MCSaves::MCCampaign::Original), std::nullopt));
    Settle();
    const std::string ironsideSecret = MCTestGuest::CoopSecretFor(IronsideSeat);
    const std::string ironsideKey = MCCoopSeatKey(Session().Campaign.Id, ironsideSecret);
    const auto seatOf = [](const std::unique_ptr<Guest>& guest) { return Session().Campaign.SeatOf(guest->Id()); };
    const auto leaves = [](const std::unique_ptr<Guest>& guest)
    {
        const uint32_t id = guest->Id();
        guest->Leave();
        REQUIRE(SettleUntil([id] { return !Session().Campaign.SeatOf(id).has_value(); }));
        Settle();
    };

    const std::unique_ptr<Guest> ironside = JoinAndAsk(FreshAwayPort, IronsideName, ironsideSecret);
    REQUIRE_EQ(seatOf(ironside), std::optional(IronsideSeat));
    leaves(ironside);

    // Kestrel meanwhile: the third seat, the start dealt again among the three.
    const std::unique_ptr<Guest> kestrel =
        JoinAndAsk(FreshAwayPort, KestrelName, MCTestGuest::CoopSecretFor(KestrelSeat));
    CHECK_EQ(seatOf(kestrel), std::optional(KestrelSeat));
    REQUIRE_EQ(Session().Campaign.Seats.size(), MCCoopCampaign::MostSeats);
    CHECK_EQ(Session().Campaign.Seats[IronsideSeat].Key, ironsideKey);
    CHECK(!Session().Campaign.Seats[IronsideSeat].Present);
    CHECK(Session().TableShown().Rows[KestrelSeat].Stock.Mechs > 0);

    const std::unique_ptr<Guest> ironsideBack = JoinAndAsk(FreshAwayPort, IronsideName, ironsideSecret);
    CHECK_EQ(seatOf(ironsideBack), std::optional(IronsideSeat));
    CHECK_EQ(Session().Campaign.SeatOf(MultiPlayer()->SessionManager->MyPlayerID), std::optional<size_t>(0));

    // Another, with no new seat to open: not in a seat, the host asked before anyone is replaced.
    leaves(kestrel);
    const std::unique_ptr<Guest> talon =
        JoinAndAsk(FreshAwayPort, TalonName, MCTestGuest::CoopSecretFor(NewcomerKeySeat));
    CHECK(!seatOf(talon).has_value());
    CHECK(!RoomShown().Coop().Seen().CanBegin);
    CHECK(std::ranges::contains(RoomShown().Coop().Seen().Buttons, "Talon: Replace Kestrel"));
}

/// <summary>
/// Port fix (Redux HD): a co-op player who lost the connection and joined again before the room knew the old one was gone
/// has their own seat back at once; the old one, still in the room, can be put in no other, and gone after takes nothing
/// with it. Nor does a game with the host's own key (a copy of its user folder) get a seat. Red before: a new campaign
/// gave them a second seat, its start dealt among the two of them, and a kept one left them waiting for the host; then
/// the host's button gave the old connection a second seat under the same key, saved, and a new campaign dealt the
/// host's key one.
/// </summary>
TEST_CASE_ISOLATED("game: a co-op player back before their old connection is gone sits in their own seat")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    const MCTestGame::KeepPrefs keptPrefs;
    std::optional<MCTestGame::PinnedSaves> pinned;
    StartRoomGame(pinned);
    const std::string secret = MCTestGuest::CoopSecretFor(IronsideSeat);

    for (const bool fresh : {false, true})
    {
        const MCTest::Scope scope(fresh ? "a new campaign" : "a kept campaign");
        const std::string_view port = fresh ? ReturnedNewPort : ReturnedPort;

        if (fresh)
        {
            MCTestGuest::HostFromLan(std::format(HostAddressFormat, port), HostName, RoomGameName, RoomPlayers);
            REQUIRE(SettleUntil(MCTestGuest::InRoom));
            REQUIRE(MCCoopSession::HostInRoom(MCSaves::StartFileOf(MCSaves::MCCampaign::Original), std::nullopt));
            Settle();
        }
        else
        {
            HostKeptRoom(port, TwoSeats);
        }

        const std::unique_ptr<Guest> lost = JoinAndAsk(port, IronsideName, secret);
        REQUIRE_EQ(Session().Campaign.SeatOf(lost->Id()), std::optional(IronsideSeat));
        const std::unique_ptr<Guest> back = JoinAndAsk(port, IronsideName, secret);
        CHECK_EQ(Session().Campaign.SeatOf(back->Id()), std::optional(IronsideSeat));
        CHECK(!Session().Campaign.SeatOf(lost->Id()).has_value());
        CHECK_EQ(Session().Campaign.Seats.size(), TwoSeats.size());

        // The old connection waits with no seat button (the third seat is open), and isn't seated if it's pressed.
        const auto offered = [](std::string_view name)
        {
            return std::ranges::contains(RoomShown().Coop().Seen().Buttons,
                                         std::format("{}: Seat {}", name, KestrelSeat + 1));
        };

        CHECK_EQ(RoomShown().Coop().Seen().Waiting, std::vector<std::string>{std::string(IronsideName)});
        CHECK(!offered(IronsideName));
        CHECK(!RoomShown().Coop().PressSeat(lost->Id(), static_cast<int>(KestrelSeat + 1)));
        CHECK(!MCCoopSession::SeatPlayer(lost->Id(), KestrelSeat));
        CHECK(!Session().Campaign.SeatOf(lost->Id()).has_value());

        const auto leaves = [](const std::unique_ptr<Guest>& guest)
        {
            const uint32_t gone = guest->Id();
            guest->Leave();
            REQUIRE(SettleUntil([gone] { return !MCTestGuest::RoomShows(gone); }));
            Settle();
        };

        leaves(lost);
        CHECK_EQ(Session().Campaign.SeatOf(back->Id()), std::optional(IronsideSeat));

        // A game with this one's key: this game's seat stays its own, and the other is given none.
        const std::unique_ptr<Guest> twin = JoinAndAsk(port, TalonName, MCCoopSeatSecret());
        CHECK_EQ(Session().Campaign.SeatOf(MultiPlayer()->SessionManager->MyPlayerID), std::optional<size_t>(0));
        CHECK(!Session().Campaign.SeatOf(twin->Id()).has_value());
        CHECK(!offered(TalonName));
        CHECK(!MCCoopSession::SeatPlayer(twin->Id(), KestrelSeat));
        leaves(twin);
        CHECK(SettleUntil([] { return RoomShown().Coop().Seen().CanBegin; }));

        // The campaign as saved, read again: each key's one seat.
        const std::expected<MCCoopCampaign, std::string> saved =
            MCCoopCampaign::ReadCopy(Session().Campaign.Id)
                .and_then([](const std::vector<uint8_t>& copy) { return MCCoopCampaign::FromImage(copy); });
        REQUIRE(saved.has_value());
        CHECK_EQ(saved->Seats.size(), TwoSeats.size());
        std::set<std::string> keys;
        std::ranges::transform(saved->Seats, std::inserter(keys, keys.end()), &MCCoopSeat::Key);
        CHECK_EQ(keys.size(), saved->Seats.size());
        MCRoomEnd::Leave();
        REQUIRE(SettleUntil([] { return MCTestGuest::OnLan() && !MCScreenChange::Running(); }));
    }
}

/// <summary>
/// Port fix (Redux HD): a campaign an earlier build saved with two seats under one key (two computers with one copied
/// user folder) seats both its players, each in a seat of theirs, a name asked again among them; a CHANGE that fails
/// leaves both there. Red before: the second to ask put the first out of the campaign, and the CHANGE put the first in
/// both seats.
/// </summary>
TEST_CASE_ISOLATED("game: a co-op campaign saved with two seats under one key keeps both its players seated")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    const MCTestGame::KeepPrefs keptPrefs;
    std::optional<MCTestGame::PinnedSaves> pinned;
    StartRoomGame(pinned);
    const std::string id = MCTestGuest::KeepCoopCopy(MCSaves::MCCampaign::Original, ThreeSeats, RoomMission);
    std::expected<MCCoopCampaign, std::string> campaign = MCCoopCampaign::ReadCopy(id).and_then(
        [](const std::vector<uint8_t>& copy) { return MCCoopCampaign::FromImage(copy); });
    REQUIRE(campaign.has_value());
    campaign->Seats[KestrelSeat].Key = campaign->Seats[IronsideSeat].Key;
    campaign->Serial++;
    const std::expected<std::vector<uint8_t>, std::string> image = campaign->Image();
    REQUIRE(image.has_value());
    REQUIRE_EQ(MCCoopCampaign::KeepCopy(*image), MCCoopKept::Kept);
    // As the main menu leaves the game (MCTestGuest::KeepCoopCopy).
    GlobalLog()->CurrentMission = -1;

    MCTestGuest::OpenLan();
    MCTestGuest::HostFromLan(std::format(HostAddressFormat, SharedKeyPort), HostName, RoomGameName, RoomPlayers);
    REQUIRE(SettleUntil(MCTestGuest::InRoom));
    const std::string_view start = MCSaves::StartFileOf(MCSaves::MCCampaign::Original);
    REQUIRE(MCCoopSession::HostInRoom(start, id));
    Settle();

    const std::string secret = MCTestGuest::CoopSecretFor(IronsideSeat);
    const std::unique_ptr<Guest> ironside = JoinAndAsk(SharedKeyPort, IronsideName, secret);
    const std::unique_ptr<Guest> kestrel = JoinAndAsk(SharedKeyPort, KestrelName, secret);
    const auto checkSeated = [&]
    {
        CHECK_EQ(Session().Campaign.SeatOf(MultiPlayer()->SessionManager->MyPlayerID), std::optional<size_t>(0));
        CHECK_EQ(Session().Campaign.SeatOf(ironside->Id()), std::optional(IronsideSeat));
        CHECK_EQ(Session().Campaign.SeatOf(kestrel->Id()), std::optional(KestrelSeat));
        CHECK(SettleUntil([] { return RoomShown().Coop().Seen().CanBegin; }));
    };

    {
        const MCTest::Scope scope("both here");
        checkSeated();
    }

    {
        const MCTest::Scope scope("another name asked");
        ironside->AskSeat(MultiPlayer()->SessionManager->MyPlayerID,
                          MCCoopSignedAsk(Session().TableShown(), secret, TalonName, ironside->Id()));
        REQUIRE(SettleUntil([] { return Session().Campaign.Seats[IronsideSeat].Name == TalonName; }));
        checkSeated();
    }

    {
        const MCTest::Scope scope("a CHANGE that fails");
        CHECK(!MCCoopSession::HostInRoom(start, MCRandomId()));
        Settle();
        checkSeated();
    }
}

/// <summary>
/// Port fix (Redux HD): a seated co-op player's ask sent again does nothing, and one with another name each time (a
/// changed game's) is taken once a few seconds at most. Red before: each ask saved the campaign and sent it to everyone.
/// </summary>
TEST_CASE_ISOLATED("game: a co-op room takes a seated player's ask once, and a new name now and then")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    constexpr int32_t Asks = 20;
    const MCTestGame::KeepPrefs keptPrefs;
    std::optional<MCTestGame::PinnedSaves> pinned;
    StartRoomGame(pinned);
    HostKeptRoom(AskedAgainPort, TwoSeats);
    const std::string secret = MCTestGuest::CoopSecretFor(IronsideSeat);
    const std::unique_ptr<Guest> ironside = JoinAndAsk(AskedAgainPort, IronsideName, secret);
    REQUIRE_EQ(Session().Campaign.SeatOf(ironside->Id()), std::optional(IronsideSeat));
    ironside->Watch(MCMPMessageType::CoopSeats);
    ironside->Watch(MCMPMessageType::CoopSave);
    const uint32_t host = MultiPlayer()->SessionManager->MyPlayerID;
    const uint32_t serial = Session().Campaign.Serial;

    for (int32_t ask = 0; ask < Asks; ask++)
    {
        ironside->AskSeat(host, secret);
    }

    Settle();
    CHECK_EQ(Session().Campaign.Serial, serial);
    CHECK(ironside->Watched(MCMPMessageType::CoopSeats).empty());
    CHECK(ironside->Watched(MCMPMessageType::CoopSave).empty());

    for (int32_t ask = 0; ask < Asks; ask++)
    {
        const std::string name = std::format("{} {}", IronsideName, ask);
        ironside->AskSeat(host, MCCoopSignedAsk(Session().TableShown(), secret, name, ironside->Id()));
    }

    Settle();
    // The first name is taken, the others, a moment after it, aren't.
    const auto name = [] { return Session().Campaign.Seats[IronsideSeat].Name; };
    CHECK_EQ(name(), std::format("{} 0", IronsideName));
    CHECK_EQ(Session().Campaign.Serial, serial + 1);
    CHECK_EQ(Session().Campaign.SeatOf(ironside->Id()), std::optional(IronsideSeat));

    // The next one a while after it is: another ask every so often, until the wait is over.
    const auto takes = [&]
    {
        ironside->AskSeat(host, MCCoopSignedAsk(Session().TableShown(), secret, TalonName, ironside->Id()));
        Settle();
        return name() == TalonName;
    };

    CHECK(SettleUntil(takes));
    CHECK_EQ(Session().Campaign.Serial, serial + 2);
}

/// <summary>
/// Port-only (Redux HD; the workspace's SPEC-coop.md, "Leaving"): a game left a co-op room it holds nothing to carry on
/// from leaves it for its games, saying why in one line: the host's save not here yet, whatever copy its disk has; or no
/// seat in it.
/// </summary>
TEST_CASE_ISOLATED("game: a co-op room left to a guest with no seat, or without its save yet, is left saying why")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    const MCTestGame::KeepPrefs keptPrefs;
    std::optional<MCTestGame::PinnedSaves> pinned;
    StartRoomGame(pinned);
    HostKeptRoom(LeftNoSavePort, TwoSeats);
    const std::string id = Session().Campaign.Id;
    // (Its copy is the save it was sent, the host's last room's: the next room's is a later one.)
    const std::vector<uint8_t> own = KeptBytes(id);
    MCCoopSeatTable next = Session().TableShown();
    AsGuestTold(next, own);
    next.Serial++;
    MCCoopSignTable(next, MCRandomId(), MCTestGuest::CoopSecretFor(IronsideSeat));
    MCCoopSession::TakeSeatTable(next);
    HostGone();
    CheckLeftSaying("Ironside left before you had the campaign's save.");
    CHECK(KeptBytes(id) == own);
    MCTestGuest::PressDialogOk();

    // Not in a seat: none kept for this game's key, the host gone before seating it.
    const std::string kept = MCTestGuest::KeepCoopCopy(MCSaves::MCCampaign::Original, TwoSeats, RoomMission);
    MCTestGuest::HostFromLan(std::format(HostAddressFormat, LeftNoSeatPort), HostName, RoomGameName, RoomPlayers);
    REQUIRE(SettleUntil(MCTestGuest::InRoom));
    REQUIRE(MCCoopSession::HostInRoom(MCSaves::StartFileOf(MCSaves::MCCampaign::Original), kept));
    Settle();
    MCCoopSeatTable table = Session().TableShown();
    table.Rows[0].Present = false;
    table.Rows[0].Player = 0;
    Session().Campaign.Seats[0].Key = MCCoopSeatKey(kept, MCTestGuest::CoopSecretFor(NewcomerKeySeat));
    // (A newcomer keeps no copy of the campaign.)
    MCTestGuest::BlockCoopCopy(kept);
    AsGuestTold(table, SaveHeld());
    HostGone();
    CheckLeftSaying("Ironside left before you had a seat.");
}

/// <summary>
/// Port-only (Redux HD; the workspace's SPEC-coop.md, "Leaving"): a host who leaves its co-op room, or its planning, for
/// the games has let its campaign go: the ordinary match it hosts next keeps its players' teams, can begin and tells its guest of no
/// campaign (red before: the campaign stayed, so every player went to team 1 and the match could never begin).
/// </summary>
TEST_CASE_ISOLATED("game: a host who leaves its co-op room for the games hosts an ordinary match after it")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    const MCTestGame::KeepPrefs keptPrefs;
    std::optional<MCTestGame::PinnedSaves> pinned;
    StartRoomGame(pinned);

    // Out of the planning, then out of the room itself.
    for (const std::string_view port : {LeftPlanningPort, LeftForGamesPort})
    {
        const bool planning = port == LeftPlanningPort;
        const MCTest::Scope scope(planning ? "from the planning" : "from the room");
        HostKeptRoom(port, TwoSeats);

        if (planning)
        {
            BeginLonePlanning();
            MCMenuScreens::ExitToGames();
        }
        else
        {
            MCRoomEnd::Leave();
        }

        REQUIRE(SettleUntil([] { return MCTestGuest::OnLan() && !MCScreenChange::Running(); }));
        CHECK(!MCCoopSession::Current().has_value());
        CHECK_EQ(GlobalLog()->NextSeatNumber, uint32_t{0});
    }

    const std::string address = std::format(HostAddressFormat, MatchAfterPort);
    MCTestGuest::HostFromLan(address, HostName, MatchAfterName, MatchAfterPlayers);
    REQUIRE(SettleUntil(MCTestGuest::InRoom));
    MCSessionManager& manager = *MultiPlayer()->SessionManager;
    const auto ironside = std::make_unique<Guest>(std::string(IronsideName), MCMatchRule::Supported);
    ironside->Watch(MCMPMessageType::CoopSeats);
    ironside->Watch(MCMPMessageType::CoopSave);
    ironside->AnswerFiles(MCMissionDataHash(GamePath(SavePath, MatchAfterMission, ".mpk")));
    REQUIRE(ironside->Join(*manager.DirectPlay, address));
    MCTestGuest::IntoRoom(*ironside);
    MCRoomModel& room = GlobalLog()->Room;
    room.AssignPlayer(manager.MyPlayerID, MCRoomModel::Team1, 0, false);
    room.AssignPlayer(ironside->Id(), MCRoomModel::Team2, 0, false);
    room.LoadMission(std::string(MatchAfterMission));
    REQUIRE(SettleUntil([&ironside] { return ironside->MissionsLoaded() == 1 && MCTestGuest::DialogText().empty(); }));
    Settle();
    CHECK(std::ranges::contains(room.Team2Players, ironside->Id()));
    CHECK(RoomShown().Seen().CanBegin);
    CHECK(ironside->Watched(MCMPMessageType::CoopSeats).empty());
    CHECK(ironside->Watched(MCMPMessageType::CoopSave).empty());
}

/// <summary>
/// Port-only (Redux HD; the workspace's SPEC-coop.md, "Leaving"): the room's next host told in its seat table: this
/// guest asks it for its seat by the save the last host gave it, which seats that host, though its own copy is a line of
/// the campaign the host has no seat in; without that save, or the table unsigned, it isn't asked.
/// </summary>
TEST_CASE_ISOLATED("game: a co-op guest asks the room's next host for its seat, whatever line its own copy is")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    const MCTestGame::KeepPrefs keptPrefs;
    std::optional<MCTestGame::PinnedSaves> pinned;
    StartRoomGame(pinned);
    HostKeptRoom(LeftAskedPort, TwoSeats);
    const std::string id = Session().Campaign.Id;
    const std::string ironsideSecret = MCTestGuest::CoopSecretFor(IronsideSeat);
    const std::unique_ptr<Guest> ironside = JoinAndAsk(LeftAskedPort, IronsideName, ironsideSecret);
    ironside->Watch(MCMPMessageType::CoopSeat);
    const std::string strangerKey = MCCoopSeatKey(id, MCTestGuest::CoopSecretFor(NewcomerKeySeat));
    const std::vector<uint8_t> saved = SaveHeld();
    REQUIRE_EQ(
        MCCoopCampaign::KeepHostsCopy(NewerCopy(Session().Campaign.Serial + 1, strangerKey, IronsideSeat), false),
        MCCoopKept::Kept);

    // Ironside's room now, nobody but Ironside seated in it yet; this game's asks go to it.
    MCCoopSeatTable table = Session().TableShown();
    AsGuestTold(table, saved);
    table.Rows[0].Present = false;
    table.Rows[0].Player = 0;
    MultiPlayer()->SessionManager->ServerID = ironside->Id();
    const auto told = [&table, &ironsideSecret](bool signedByHost)
    {
        MCCoopSignTable(table, MCRandomId(), ironsideSecret);

        if (!signedByHost)
        {
            table.HostSignature[0] ^= 1;
        }

        MCCoopSession::TakeSeatTable(table);
        Settle();
    };

    const auto asks = [&ironside] { return ironside->Watched(MCMPMessageType::CoopSeat).size(); };

    told(false);
    CHECK_EQ(asks(), size_t{0});
    told(true);
    CHECK_EQ(asks(), size_t{1});
    // The same room told again: asked once. In it again as another player, its host's RESTART called off after this game
    // had left to wait for it: asked again.
    const auto toldAgain = [&table]
    {
        MCCoopSession::TakeSeatTable(table);
        Settle();
    };

    toldAgain();
    CHECK_EQ(asks(), size_t{1});
    MCSessionManager& manager = *MultiPlayer()->SessionManager;
    uint32_t backAs = 0;
    REQUIRE_EQ(manager.DirectPlay->CreatePlayer(backAs, DPNAME{std::string(HostName), std::nullopt}, {}, 0), DP_OK);
    const uint32_t me = std::exchange(manager.MyPlayerID, backAs);
    toldAgain();
    toldAgain();
    manager.MyPlayerID = me;
    CHECK_EQ(asks(), size_t{2});

    LoseSaveHeld();
    told(true);
    CHECK_EQ(asks(), size_t{2});
    MultiPlayer()->SessionManager->ServerID = MultiPlayer()->SessionManager->MyPlayerID;
}

/// <summary>
/// Port-only (Redux HD; the workspace's SPEC-coop.md, "Leaving"): Fox's room left to a newcomer not in a seat, another
/// player joined after it: the newcomer's game leaves it, saying why, only once the other's is back from the rollover,
/// so the room goes on to that player's game. Left at once, the other lost the session.
/// </summary>
TEST_CASE_ISOLATED("game: a co-op room left to a newcomer goes on to the next player's game once it's back")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    if (const auto folder = MCTest::Option(FolderOption); folder.has_value())
    {
        HostUntilLeft(MCFileSystem::FromUtf8(*folder), LeftNewcomerPort, false);
        return;
    }

    MCScratchFolder folder("mc_tests_coop_left", LeftNewcomerPort);
    MCTestGuest::PeerProcess fox(HostName, {{std::string(FolderOption), MCFileSystem::ToUtf8(folder.Path())}});
    std::optional<MCTestGame::PinnedSaves> pinned;
    StartRoomGame(pinned);
    // Ironside's seat is another game's: this one is new to the campaign.
    MCTwoGames::Say(folder.Path() / GuestCopyFile, MCTestGuest::CoopSecretFor(IronsideSeat));
    MCTestGuest::OpenLan();
    MCTwoGames::PlayTo("the host's room", [&folder, &fox]
                       { return std::filesystem::exists(folder.Path() / HostingSignal) || fox.Ended(); });
    REQUIRE(!fox.Ended());
    MCTestGuest::JoinFromLan(LeftNewcomerPort, TalonName);
    MCRoomModel& room = GlobalLog()->Room;
    MCTwoGames::PlayTo("the campaign's room",
                       [&room] { return MCCoopRoom::MissionOf(room.LoadedMission).has_value(); });
    Guest ironside(std::string(IronsideName), MCMatchRule::Supported);
    ironside.SayItHas(MCMatchFeature::Supported);
    ironside.AnswerFiles(MCMissionDataHash(GamePath(SavePath, room.LoadedMission, MCMatchMapExtension)));
    MCDirectPlay noHostHere;
    REQUIRE(ironside.Join(noHostHere, std::format(HostAddressFormat, LeftNewcomerPort)));
    REQUIRE(SettleUntil([&ironside] { return MCTestGuest::RoomShows(ironside.Id()); }));
    CHECK(!MCCoopSession::SeatTold());
    // Ironside's game slow to come back: this one still in the room, nothing to begin there.
    ironside.Hold(true);
    MCTwoGames::Say(folder.Path() / SeenSignal, "1");
    MCTwoGames::PlayTo("the room this game's", [] { return MultiPlayer()->IsHost != 0; });
    Settle();
    CHECK(MCTestGuest::InRoom());
    CHECK(!room.CanStart);
    CHECK(!ironside.Hosts());
    ironside.Hold(false);
    MCTwoGames::PlayTo("the LAN games", [] { return MCTestGuest::OnLan() && !MCTestGuest::DialogText().empty(); });
    CHECK_EQ(MCTestGuest::DialogText(), std::string("Fox left before you had a seat."));
    CHECK(SettleUntil([&ironside] { return ironside.Hosts(); }));
    CHECK(fox.Passed());
}

/// <summary>
/// Port-only (Redux HD; the workspace's SPEC-coop.md, "Seats and the save"): the room plays the host's save. A guest's
/// copy of the campaign sent to it, further on and keeping the host's seat, is never taken: nothing of it read, the
/// room's campaign as it was, the guest waiting unseated. The room's table is signed by the host's seat's key, and
/// carries no other seat's.
/// </summary>
TEST_CASE_ISOLATED("game: a co-op room plays the host's save, never a guest's copy sent to it")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    const MCTestGame::KeepPrefs keptPrefs;
    std::optional<MCTestGame::PinnedSaves> pinned;
    StartRoomGame(pinned);
    HostKeptRoom(NewerCopyPort, TwoSeats);
    const std::string id = Session().Campaign.Id;
    const uint32_t serial = Session().Campaign.Serial;
    const std::string hostKey = MCCoopSeatKey(id);
    const std::string talonSecret = MCTestGuest::CoopSecretFor(NewcomerKeySeat);
    const std::vector<uint8_t> further = NewerCopy(serial + 1, hostKey);

    // Talon, new to the campaign, asks for a seat: it waits, unseated.
    MCSessionManager& manager = *MultiPlayer()->SessionManager;
    const uint32_t hostId = manager.MyPlayerID;
    Guest talon(std::string(TalonName), MCMatchRule::Supported);
    talon.SayItHas(MCMatchFeature::Supported);
    talon.AnswerFiles(MCMissionDataHash(GlobalLog()->Room.MissionFile));
    talon.Watch(MCMPMessageType::CoopSeats);
    REQUIRE(talon.Join(*manager.DirectPlay, std::format(HostAddressFormat, NewerCopyPort)));
    MCTestGuest::IntoRoom(talon);
    talon.SendRules(hostId, MCMatchRule::Supported, MCMatchFeature::Supported);
    MCCoopSession::TakeSeatAsk(talon.Id(), MCCoopSignedAsk(Session().TableShown(), talonSecret, TalonName, talon.Id()));
    REQUIRE(Session().Asked(talon.Id()));

    // Its further-on copy, handed to the host's co-op session as the network's handlers would (they drop a save from a
    // guest before it: a test guest's reliable messages after its first carry no send count, so the host's link would
    // drop them as repeats): nothing of it read into the host's logistics, the room's campaign its own.
    const uint64_t imagesRead = MCCoopCompany::ImagesRead();

    for (const std::vector<uint8_t>& message :
         MCCoopImageMessages(MCMPMessageType::CoopSave, {.CampaignId = id, .Serial = serial + 1}, further))
    {
        std::optional<MCCoopImagePiece> piece = MCReadCoopImage(message);
        REQUIRE(piece.has_value());
        MCCoopSession::TakeSavePiece(talon.Id(), std::move(*piece));
    }

    Settle();
    CHECK_EQ(MCCoopCompany::ImagesRead(), imagesRead);
    CHECK_EQ(Session().Campaign.Serial, serial);
    CHECK_EQ(Session().Campaign.Seats[0].Key, hostKey);
    CHECK(Session().Campaign.Seats[0].Company.ResourcePoints != NewerCopyMark);
    CHECK_EQ(Session().Campaign.SeatOf(hostId), std::optional<size_t>(0));
    CHECK(!Session().Campaign.SeatOf(talon.Id()).has_value());

    // The table Talon was sent named the seats, signed by Fox's key; no other seat's key in it.
    REQUIRE(SettleUntil([&talon] { return !talon.Watched(MCMPMessageType::CoopSeats).empty(); }));
    const std::vector<std::vector<uint8_t>> tables = talon.Watched(MCMPMessageType::CoopSeats);
    const std::optional<MCCoopSeatTable> last = MCReadCoopSeats(tables.back());
    REQUIRE(last.has_value());
    REQUIRE(!last->Rows.empty());
    CHECK_EQ(last->Rows[0].Name, std::string(HostName));
    CHECK_EQ(last->HostKey, hostKey);
    CHECK(MCCoopTableSigned(*last));
    const std::optional<MCSha256::MCDigest> otherKey = MCSha256::FromHex(Session().Campaign.Seats[1].Key);
    REQUIRE(otherKey.has_value());
    CHECK(std::ranges::search(tables.back(), *otherKey).empty());
}

/// <summary>
/// Port-only (Redux HD; the workspace's SPEC-coop.md, "Hosting"): a co-op host alone in its room begins planning, then
/// leaves from BRIEFING (EXIT, as its MAIN MENU asks): the room left, the campaign screen drawn through the change out,
/// the LAN games shown. The screen weighs the team's drop each frame; the room's players are gone by then (8 Dec, the
/// Desktop build: the others' tons read the session's own player, null once left, and the game crashed).
/// </summary>
TEST_CASE_ISOLATED("game: a lone co-op host's EXIT from its briefing leaves the room for the LAN games")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    const MCTestGame::KeepPrefs keptPrefs;
    std::optional<MCTestGame::PinnedSaves> pinned;
    StartRoomGame(pinned);
    HostKeptRoom(LoneExitPort, TwoSeats);
    MCRoomScreen& room = RoomShown();

    BeginLonePlanning();

    // EXIT: the room left, the briefing drawn as it goes, the LAN games where it lands.
    MCMenuScreens::LeaveCampaign();
    REQUIRE(MCRmlDialogs::Shown());
    MCRmlDialogs::Dialog()->PressMain();
    REQUIRE(SettleUntil([] { return MCTestGuest::OnLan() && !MCScreenChange::Running(); }));
    CHECK(!MCCampaignMenu::Shown());
    // Out of the room: no player of its own, and no one else's drop the team's.
    REQUIRE(MultiPlayer() != nullptr);
    CHECK(MultiPlayer()->SessionManager->MyPlayer() == nullptr);
    CHECK_EQ(MultiPlayer()->CoopOthersTons(), 0);
}

namespace
{
    /// <summary>
    /// While it lives this game's temp folder takes no file (a file stands in its place), as a full disk's takes none:
    /// with MCTestGuest::BlockCoopCopy, the host's disk takes nothing anywhere.
    /// </summary>
    class MCTempBlocked
    {
    public:
        MCTempBlocked()
            : _Folder(MCFileSystem::ResolveWrite(GamePath(SavePath, MCCoopTempName("blocked"), "")).parent_path())
            , _Held(_Folder)
        {
            _Held += ".held";

            if (std::filesystem::exists(_Folder))
            {
                std::filesystem::rename(_Folder, _Held);
            }

            std::filesystem::create_directories(_Folder.parent_path());
            std::ofstream(_Folder) << "blocked";
            REQUIRE(std::filesystem::is_regular_file(_Folder));
        }

        ~MCTempBlocked()
        {
            std::error_code error;
            std::filesystem::remove(_Folder, error);

            if (std::filesystem::exists(_Held, error))
            {
                std::filesystem::rename(_Held, _Folder, error);
            }
        }

        MCTempBlocked(const MCTempBlocked&) = delete;
        MCTempBlocked& operator=(const MCTempBlocked&) = delete;

    private:
        std::filesystem::path _Folder;
        std::filesystem::path _Held;
    };

    /// <summary>
    /// While it lives no save can be made of the campaign this game hosts (its planet isn't the logistics'), so what changes
    /// it is undone (MCCoopSession::HoldChange).
    /// </summary>
    class MCUnsavable
    {
    public:
        MCUnsavable() { Session().Campaign.Planet++; }
        ~MCUnsavable() { Session().Campaign.Planet--; }
        MCUnsavable(const MCUnsavable&) = delete;
        MCUnsavable& operator=(const MCUnsavable&) = delete;
    };
}

/// <summary>
/// Port-only (Redux HD; the workspace's SPEC-coop.md, "Planning orders"): in a co-op campaign's planning, a guest's buy is
/// done and answered though the host's disk takes no save (a folder where the campaign's copy goes and a temp folder that
/// takes no file, as a full disk refuses both). The host is told once, however often it's tried, until one is written; the
/// first that can be has it all. Red before (0.9.4): the buy refused and undone.
/// </summary>
TEST_CASE_ISOLATED("game: a co-op guest's order is done though the host's disk can't save it, and the host told once")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    const MCTestGame::KeepPrefs keptPrefs;
    std::optional<MCTestGame::PinnedSaves> pinned;
    StartRoomGame(pinned);
    HostKeptRoom(OrderBlockedPort, TwoSeats);
    MCRoomScreen& room = RoomShown();
    const std::unique_ptr<Guest> ironside =
        JoinAndAsk(OrderBlockedPort, IronsideName, MCTestGuest::CoopSecretFor(IronsideSeat));
    REQUIRE_EQ(Session().Campaign.SeatOf(ironside->Id()), std::optional(IronsideSeat));
    ironside->Watch(MCMPMessageType::CoopSeatState);
    REQUIRE(SettleUntil([&room] { return room.Coop().Seen().CanBegin; }));
    room.PressBegin();
    REQUIRE(SettleUntil([] { return MCCampaignMenu::Shown() && !MCScreenChange::Running(); }));
    REQUIRE(Session().OwnSeatIn.has_value());

    // A part of the store's that Ironside's seat can pay for.
    const MCCoopCompany& seat = Session().Campaign.Seats[IronsideSeat].Company;
    const int32_t points = seat.ResourcePoints;
    const std::vector<std::shared_ptr<MCLogInventoryItem>>& parts = GlobalLog()->PurchaseComponents->Items;
    const auto part = std::ranges::find_if(
        parts, [points](const std::shared_ptr<MCLogInventoryItem>& item)
        { return item->Count != 0 && MasterComponentList[item->MasterID].ResourcePoints <= points; });
    REQUIRE(part != parts.end());
    const uint32_t serial = Session().Campaign.Serial;
    const std::vector<uint8_t> image = Session().SeatImages()[IronsideSeat];
    const std::string id = Session().Campaign.Id;

    // Ironside buys it, the host's disk refusing the campaign's save.
    constexpr uint16_t BuyOrder = 1;
    MCTestGuest::BlockCoopCopy(id);
    std::optional<MCTempBlocked> blocked(std::in_place);
    MCCoopSession::TakeOrder(ironside->Id(), MCCoopOrder{.Number = BuyOrder,
                                                         .Op = MCCoopOp::BuyParts,
                                                         .Index = (*part)->MasterID,
                                                         .Seat = static_cast<uint8_t>(IronsideSeat)});
    const auto answered = [&ironside]() -> std::optional<MCCoopImageHead>
    {
        for (const std::vector<uint8_t>& message : ironside->Watched(MCMPMessageType::CoopSeatState))
        {
            if (const std::optional<MCCoopImagePiece> piece = MCReadCoopImage(message);
                piece.has_value() && piece->Head.Order == BuyOrder)
            {
                return piece->Head;
            }
        }

        return std::nullopt;
    };

    REQUIRE(SettleUntil([&answered] { return answered().has_value(); }));
    CHECK_EQ(answered()->Answer, MCCoopAnswer::Done);
    CHECK_EQ(answered()->Serial, serial + 1);
    CHECK_EQ(Session().Campaign.Serial, serial + 1);
    CHECK(Session().SeatImages()[IronsideSeat] != image);
    CHECK(Session().Campaign.Seats[IronsideSeat].Company.ResourcePoints < points);

    // Tried at the planning's moments: said once, nothing undone, the first the disk takes has the buy.
    constexpr int32_t Tries = 3;

    for (int32_t tried = 0; tried < Tries; tried++)
    {
        MCCoopHostSide::WriteCopy(Session());
        CHECK_EQ(TimesSaid(MCCoopSession::NotSavedText), 1);
    }

    CHECK_EQ(Session().Campaign.Serial, serial + 1);
    blocked.reset();
    MCTestGuest::UnblockCoopCopy(id);
    MCCoopHostSide::WriteCopy(Session());
    CHECK_EQ(KeptSerial(id), std::optional(serial + 1));
    CHECK_EQ(TimesSaid(MCCoopSession::NotSavedText), 1);

    // One not written after that is said again.
    MCTestGuest::BlockCoopCopy(id);
    blocked.emplace();
    ResourcePoints++;
    Session().OwnSeatChanged();
    MCCoopHostSide::WriteCopy(Session());
    CHECK_EQ(TimesSaid(MCCoopSession::NotSavedText), 2);
    blocked.reset();
    MCTestGuest::UnblockCoopCopy(id);
}

/// <summary>
/// Port-only (Redux HD; the scan's co-op 8 and 9): two guests' seats swapped in the room of a co-op host whose disk can't
/// save it: undone, said in the chat, and done on a second try. The host's own buy in the planning stays, though its disk
/// can't save it either: said, and written once it can.
/// </summary>
TEST_CASE_ISOLATED("game: a co-op host's seat change its disk can't save is undone, and its buy in the planning isn't")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    const MCTestGame::KeepPrefs keptPrefs;
    std::optional<MCTestGame::PinnedSaves> pinned;
    StartRoomGame(pinned);
    HostKeptRoom(HostBlockedPort, ThreeSeats);
    MCRoomScreen& room = RoomShown();
    const std::unique_ptr<Guest> ironside =
        JoinAndAsk(HostBlockedPort, IronsideName, MCTestGuest::CoopSecretFor(IronsideSeat));
    const std::unique_ptr<Guest> kestrel =
        JoinAndAsk(HostBlockedPort, KestrelName, MCTestGuest::CoopSecretFor(KestrelSeat));
    REQUIRE(SettleUntil([&room] { return room.Coop().Seen().CanBegin; }));
    const std::string id = Session().Campaign.Id;
    const uint32_t serial = Session().Campaign.Serial;
    const std::vector<std::string> seats = room.Coop().Seen().Seats;
    const auto told = []
    {
        return std::ranges::count_if(MultiPlayer()->Chat.Lines, [](const MCLogChat::HistoryLine& line)
                                     { return line.Text == MCCoopSession::NotSavedText; });
    };

    // The seats swapped: as they were, for the room and the save. A number a refused purchase used up since the last
    // save (a planning left for the room) stays used up.
    const uint32_t next = ++CompanyOf(KestrelSeat).NextSeatNumber;
    MCTestGuest::BlockCoopCopy(id);
    static_cast<void>(room.Coop().PressSeat(kestrel->Id(), static_cast<int>(IronsideSeat + 1)));
    Settle();
    CHECK_EQ(Session().Campaign.SeatOf(ironside->Id()), std::optional(IronsideSeat));
    CHECK_EQ(Session().Campaign.SeatOf(kestrel->Id()), std::optional(KestrelSeat));
    CHECK_EQ(Session().Campaign.Serial, serial);
    CHECK_EQ(CompanyOf(KestrelSeat).NextSeatNumber, next);
    CHECK(room.Coop().Seen().Seats == seats);
    CHECK_EQ(told(), 1);
    MCTestGuest::UnblockCoopCopy(id);
    REQUIRE(room.Coop().PressSeat(kestrel->Id(), static_cast<int>(IronsideSeat + 1)));
    Settle();
    CHECK_EQ(Session().Campaign.SeatOf(kestrel->Id()), std::optional(IronsideSeat));
    CHECK_EQ(Session().Campaign.SeatOf(ironside->Id()), std::optional(KestrelSeat));

    // The host's buy: bought all the same, and written once it can be.
    REQUIRE(SettleUntil([&room] { return room.Coop().Seen().CanBegin; }));
    room.PressBegin();
    REQUIRE(SettleUntil([] { return MCCampaignMenu::Shown() && !MCScreenChange::Running(); }));
    REQUIRE(Session().OwnSeatIn.has_value());
    const int32_t points = ResourcePoints;
    const std::vector<std::shared_ptr<MCLogInventoryItem>>& parts = GlobalLog()->PurchaseComponents->Items;
    const auto part = std::ranges::find_if(
        parts, [points](const std::shared_ptr<MCLogInventoryItem>& item)
        { return item->Count > 0 && MasterComponentList[item->MasterID].ResourcePoints <= points; });
    REQUIRE(part != parts.end());
    const uint8_t masterID = (*part)->MasterID;
    const int32_t stocked = (*part)->Count;
    const auto inStore = [masterID]
    {
        const MCInventoryList& store = *GlobalLog()->PurchaseComponents;
        return store.GetItemInfo(store.GetIndexFromMasterID(masterID))->Count;
    };

    const uint32_t planned = Session().Campaign.Serial;
    const auto saidBefore = told();
    MCTestGuest::BlockCoopCopy(id);
    static_cast<void>(MCCoopOrders::BuyParts(masterID, 1));
    Settle();
    MCCoopHostSide::WriteCopy(Session());
    CHECK(ResourcePoints < points);
    CHECK_EQ(inStore(), stocked - 1);
    CHECK(MCSerialBefore(planned, Session().Campaign.Serial));
    CHECK_EQ(told(), saidBefore + 1);
    CHECK(KeptSerial(id) != std::optional(Session().Campaign.Serial));
    MCTestGuest::UnblockCoopCopy(id);
    MCCoopHostSide::WriteCopy(Session());
    CHECK_EQ(KeptSerial(id), std::optional(Session().Campaign.Serial));
}

/// <summary>
/// Port-only (Redux HD; the workspace's SPEC-coop.md, "After the mission"; the scan's co-op 6): a win is every seat's, a
/// player's there or away, or none's. One seat's results that don't read, or weren't written, leave the campaign, every
/// seat and the copy kept as before the mission, said in the chat; tried again whole, each seat has its results once.
/// Red before: the campaign moved on, saved, the one seat's results gone for good, and nothing said.
/// </summary>
TEST_CASE_ISOLATED("game: a co-op win is every seat's or none's, and once when it's tried again")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    constexpr uint32_t Share = 1000;
    const MCTestGame::KeepPrefs keptPrefs;
    std::optional<MCTestGame::PinnedSaves> pinned;
    StartRoomGame(pinned);
    HostKeptRoom(WinWholePort, ThreeSeats);
    const std::string id = Session().Campaign.Id;
    const int32_t mission = Session().Campaign.Mission;
    const uint32_t serial = Session().Campaign.Serial;
    const uint32_t turn = Session().Campaign.DealTurn;
    const std::vector<int32_t> points = PointsOfSeats();
    const std::vector<std::vector<uint8_t>> images = Session().SeatImages();
    const std::expected<std::vector<uint8_t>, std::string> kept = MCCoopCampaign::ReadCopy(id);
    REQUIRE(kept.has_value());

    // Kestrel's, who is away: cut short on the disk, to half or to nothing; then never written.
    constexpr std::array<std::string_view, 3> spoilt = {"half a seat's results", "a seat's results empty",
                                                        "a seat's results not written"};

    for (size_t way = 0; way < spoilt.size(); way++)
    {
        const MCTest::Scope scope(spoilt[way]);
        MCCoopAfterMission after = MCCoopHostSide::WinFor(Session().Campaign, Share);
        const std::vector<std::string> files = after.ResultsFiles;
        const std::filesystem::path kestrels = MCFileSystem::ResolveWrite(ResultsPath(files[KestrelSeat]));

        if (way + 1 < spoilt.size())
        {
            std::filesystem::resize_file(kestrels, way == 0 ? std::filesystem::file_size(kestrels) / 2 : 0);
        }
        else
        {
            MCFileSystem::RemoveFile(ResultsPath(files[KestrelSeat]));
            after.ResultsFiles[KestrelSeat].clear();
        }

        const ptrdiff_t said = TimesSaid(MCCoopSession::NotSavedText);
        Session().AfterMission = std::move(after);
        MCCoopSession::ApplyResults();
        CHECK_EQ(Session().Campaign.Mission, mission);
        CHECK_EQ(Session().Campaign.Serial, serial);
        CHECK_EQ(Session().Campaign.DealTurn, turn);
        CHECK(PointsOfSeats() == points);
        CHECK(Session().SeatImages() == images);
        CHECK(MCCoopCampaign::ReadCopy(id) == kept);
        CHECK(std::ranges::none_of(files, [](const std::string& name)
                                   { return std::filesystem::exists(MCFileSystem::ResolveWrite(ResultsPath(name))); }));
        REQUIRE(SettleUntil([said] { return TimesSaid(MCCoopSession::NotSavedText) == said + 1; }));
    }

    // Whole: each seat's, once, though the way back asks again.
    Session().AfterMission = MCCoopHostSide::WinFor(Session().Campaign, Share);
    MCCoopSession::ApplyResults();
    MCCoopSession::ApplyResults();
    std::vector<int32_t> won = points;
    std::ranges::for_each(won, [](int32_t& seat) { seat += static_cast<int32_t>(Share); });
    CHECK(PointsOfSeats() == won);
    CHECK_EQ(Session().Campaign.Mission, mission + 1);
    CHECK_EQ(Session().Campaign.Serial, serial + 1);
}

/// <summary>
/// Port-only (Redux HD; the workspace's SPEC-coop.md, "Salvage and shares"): a MechWarrior a won mission hands over to
/// one seat (some fan missions'; 1998's hand over none) is hired in the one shop every seat's store shows, as one a
/// player hires. Red before: for hire still, and another seat hired a second of him.
/// </summary>
TEST_CASE_ISOLATED("game: a MechWarrior a co-op win hands over to a seat is for hire to none")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    const MCTestGame::KeepPrefs keptPrefs;
    std::optional<MCTestGame::PinnedSaves> pinned;
    StartRoomGame(pinned);
    HostKeptRoom(HandedOverPort, TwoSeats);
    // How the shop of seat <paramref name="seat"/>'s save has MechWarrior <paramref name="him"/>.
    const auto statusFor = [](size_t seat, int32_t him)
    {
        const MCCoopHostSide::MCShopAside aside;
        const std::vector<uint8_t> image = Session().SeatImages().at(seat);
        REQUIRE(MCCoopCompany::FromImage(image, {}, CompanyOf(seat).NextSeatNumber).has_value());
        const std::vector<std::shared_ptr<MCPurPilotData>>& pilots = GlobalLog()->PurPilotList->Pilots;
        const auto entry = std::ranges::find(pilots, him, &MCPurPilotData::DescIndex);
        REQUIRE(entry != pilots.end());
        return (*entry)->Status;
    };

    for (const size_t seat : {size_t{0}, IronsideSeat})
    {
        const MCTest::Scope scope(std::format("handed to seat {}", seat));
        const auto offered =
            std::ranges::find(GlobalLog()->PurPilotList->Pilots, MCPurPilotData::OffShop, &MCPurPilotData::Status);
        REQUIRE(offered != GlobalLog()->PurPilotList->Pilots.end());
        const int32_t him = (*offered)->DescIndex;
        MCFitIniFile profile;
        REQUIRE_EQ(profile.Open(GamePath(WarriorPath, (*offered)->FileName, ".fit")), 0);
        const auto pilot = std::make_shared<MCMechWarrior>();
        REQUIRE_EQ(pilot->Load(profile), 0);
        REQUIRE_EQ(pilot->DescIndex, him);
        (*offered)->Status = MCPurPilotData::ForHire;
        Session().SeatChanged(0);
        Session().SeatChanged(IronsideSeat);

        MCCoopAfterMission after = MCCoopHostSide::WinFor(Session().Campaign, 0);
        REQUIRE_EQ(MCMissionLogisticsBridge::CoopSeatResultsWriter(after.ResultsFiles[seat], {.Spares = {pilot}},
                                                                   after.FirstSpare[seat]),
                   0);
        after.Spares[seat] = 1;
        const int32_t mission = Session().Campaign.Mission;
        Session().AfterMission = std::move(after);
        MCCoopSession::ApplyResults();
        REQUIRE_EQ(Session().Campaign.Mission, mission + 1);

        for (const size_t each : {size_t{0}, IronsideSeat})
        {
            const MCTest::Scope one(std::format("seat {}", each));
            CHECK_EQ(std::ranges::count(CompanyOf(each).WarriorList->Warriors, him, &MCLogWarrior::DescIndex),
                     each == seat ? 1 : 0);
            CHECK_EQ(statusFor(each, him), MCPurPilotData::Hired);
        }

        // The shop the planning opens on.
        const std::vector<std::shared_ptr<MCPurPilotData>>& pilots = GlobalLog()->PurPilotList->Pilots;
        const auto now = std::ranges::find(pilots, him, &MCPurPilotData::DescIndex);
        REQUIRE(now != pilots.end());
        CHECK_EQ((*now)->Status, MCPurPilotData::Hired);
    }
}

/// <summary>
/// Port-only (Redux HD; the workspace's SPEC-coop.md, "After the mission"): after a won mission each seat with nothing
/// left to field, its player there or away, has its points brought up to the store's cheapest 'Mech and MechWarrior;
/// a seat that can field is as it was. The next planning's chat says so of the players there, once. With one MechWarrior
/// left for hire between the two, the campaign's next is for hire early.
/// </summary>
TEST_CASE_ISOLATED("game: a co-op win leaves nobody with nothing to field, and the chat says who was helped")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    constexpr int32_t Left = 40;
    const MCTestGame::KeepPrefs keptPrefs;
    std::optional<MCTestGame::PinnedSaves> pinned;
    StartRoomGame(pinned);
    HostKeptRoom(TopUpPort, ThreeSeats);

    for (const size_t seat : {size_t{0}, KestrelSeat})
    {
        MCCoopCompany& company = CompanyOf(seat);
        company.ForceMechList->Clear();
        company.MechList->Clear();
        company.WarriorList->Warriors.clear();
        company.AssignedWarriorList->Warriors.clear();
        company.ResourcePoints = Left;
        Session().SeatChanged(seat);
    }

    // Of those the next mission's store has for hire FIEND alone is left; the store after it puts up SPICE.
    for (const std::string_view killed :
         {"SIREN", "ROOSTER", "ISIS", "GUNMAN", "SKATER", "HITMAN", "COUNTESS", "SCARAB"})
    {
        const auto pilot = std::ranges::find(GlobalLog()->PurPilotList->Pilots, killed, &MCPurPilotData::Callsign);
        REQUIRE(pilot != GlobalLog()->PurPilotList->Pilots.end());
        (*pilot)->Status = MCPurPilotData::Killed;
    }

    for (const size_t seat : {size_t{0}, IronsideSeat, KestrelSeat})
    {
        Session().SeatChanged(seat);
    }

    const std::vector<int32_t> before = PointsOfSeats();
    Session().AfterMission = MCCoopHostSide::WinFor(Session().Campaign, 0);
    MCCoopSession::ApplyResults();
    // Two are short: the second cheapest of each, so that whoever shops last can still pay.
    std::vector<int32_t> mechs;
    std::vector<int32_t> hires;
    std::set<std::string> forHire;

    for (const std::shared_ptr<MCPurMech>& sold : GlobalLog()->PurMechList->Mechs)
    {
        for (const std::unique_ptr<MCPurMechData>& variant : sold->Variants)
        {
            if (variant != nullptr)
            {
                mechs.insert(mechs.end(), static_cast<size_t>(std::max(variant->NumAvailable, 0)), variant->Cost);
            }
        }
    }

    for (const std::shared_ptr<MCPurPilotData>& pilot : GlobalLog()->PurPilotList->Pilots)
    {
        if (pilot->Status == MCPurPilotData::ForHire)
        {
            hires.push_back(pilot->Cost);
            forHire.insert(pilot->Callsign);
        }
    }

    CHECK((forHire == std::set<std::string>{"FIEND", "SPICE"}));
    REQUIRE(mechs.size() > 1);
    REQUIRE(hires.size() > 1);
    std::ranges::sort(mechs);
    std::ranges::sort(hires);
    const int32_t mech = mechs[1];
    const int32_t hire = hires[1];
    const std::vector<int32_t> after{mech + hire, before[IronsideSeat], mech + hire};
    CHECK(PointsOfSeats() == after);
    const auto line = [&](std::string_view name)
    { return std::format(MCCoopSession::TopUpFormat, name, MCGroupedPoints(mech + hire - Left)); };
    std::cout << std::format("  {}\n", line(HostName));
    BeginLonePlanning();
    REQUIRE(SettleUntil([&line] { return TimesNoticed(line(HostName)) > 0; }));
    Settle();
    CHECK_EQ(TimesNoticed(line(HostName)), 1);
    CHECK_EQ(TimesNoticed(line(KestrelName)), 0);
}

/// <summary>
/// Port-only (Redux HD; the scan's co-op 4): a seat with two kinds of vehicle in its force loses the one it dropped,
/// though another seat's change was the last save before the mission (which made this seat's image anew from its lists).
/// Red before the units kept their order (CoopCampaignTests's "come back in the order they were"): the other one went.
/// </summary>
TEST_CASE_ISOLATED("game: a co-op win spends the vehicle that was dropped, whoever's order came last")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    const MCTestGame::KeepPrefs keptPrefs;
    std::optional<MCTestGame::PinnedSaves> pinned;
    StartRoomGame(pinned);
    HostKeptRoom(WinVehiclePort, ThreeSeats);

    {
        const MCCoopSeatInUse inUse(Session().Campaign.Seats[IronsideSeat].Company);

        for (const std::string_view profile : VehicleProfiles)
        {
            GlobalLog()->ForceVehicleList->AddVehicle(profile, false, false, false)->Assigned = true;
        }

        GlobalLog()->NumberHoldings();
    }

    Session().SeatChanged(IronsideSeat);

    const std::vector<std::string> force = VehiclesIn(*Session().Campaign.Seats[IronsideSeat].Company.ForceVehicleList);
    REQUIRE_EQ(force.size(), VehicleProfiles.size());

    // Kestrel's order the last.
    Session().Campaign.Seats[KestrelSeat].Company.ResourcePoints++;
    Session().SeatChanged(KestrelSeat);
    MCCoopAfterMission after = MCCoopHostSide::WinFor(Session().Campaign, 0);
    after.GoneVehicles[IronsideSeat] = {
        Session().Campaign.Seats[IronsideSeat].Company.ForceVehicleList->Vehicles.front()->SeatNumber};
    Session().AfterMission = std::move(after);
    MCCoopSession::ApplyResults();
    CHECK(VehiclesIn(*Session().Campaign.Seats[IronsideSeat].Company.ForceVehicleList) ==
          std::vector<std::string>{force.back()});
}

/// <summary>
/// Port-only (Redux HD; the scan's co-op 5, then the workspace's SPEC-coop.md, "Planning orders"): an order takes the
/// unit its player picked, by its number, whatever row it says and though the order before it had the host read the seat
/// anew: two spare 'Mechs of one variant, one worn, a purchase and then the worn one sold, or put in the force, sent
/// together, at the other's row. Red before the units kept their order, then before their numbers: the whole one.
/// </summary>
TEST_CASE_ISOLATED("game: a co-op guest's order on one of two 'Mechs alike takes the one picked, a purchase before it")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    constexpr uint8_t Worn = WornArmour;
    constexpr uint8_t Whole = 7;
    const MCTestGame::KeepPrefs keptPrefs;
    std::optional<MCTestGame::PinnedSaves> pinned;
    StartRoomGame(pinned);
    HostKeptRoom(OrdersByRowPort, TwoSeats);
    MCRoomScreen& room = RoomShown();
    const std::unique_ptr<Guest> ironside =
        JoinAndAsk(OrdersByRowPort, IronsideName, MCTestGuest::CoopSecretFor(IronsideSeat));
    REQUIRE(SettleUntil([&room] { return room.Coop().Seen().CanBegin; }));
    room.PressBegin();
    REQUIRE(SettleUntil([] { return MCCampaignMenu::Shown() && !MCScreenChange::Running(); }));
    REQUIRE(Session().OwnSeatIn.has_value());
    std::string variant;
    const auto ofVariant = [&variant](const MCLogMechList& list, uint8_t armor)
    {
        return std::ranges::find_if(list.Mechs, [&](const std::shared_ptr<MCLogMech>& mech)
                                    { return mech->FileName == variant && mech->Armor[0].CurArmor == armor; });
    };

    const auto holds = [&ofVariant](const MCLogMechList& list, uint8_t armor)
    { return ofVariant(list, armor) != list.Mechs.end(); };
    uint16_t number = 0;

    for (const MCCoopOp op : {MCCoopOp::SellMech, MCCoopOp::JoinForce})
    {
        const MCTest::Scope scope(op == MCCoopOp::SellMech ? "sold" : "put in the force");

        {
            const MCCoopSeatInUse inUse(Session().Campaign.Seats[IronsideSeat].Company);
            MCLogistics& logistics = *GlobalLog();
            logistics.MechList->Clear();

            for (const uint8_t armor : {Worn, Whole})
            {
                const std::shared_ptr<MCLogMech> mech = logistics.MechList->AddMech(AlikeProfile, false, true, false);
                mech->Armor[0].CurArmor = armor;
                variant = mech->FileName;
            }

            logistics.NumberHoldings();
        }

        Session().SeatChanged(IronsideSeat);

        // The row as the guest's game holds it: the seat's image read.
        std::expected<MCCoopCompany, std::string> guests =
            MCCoopCompany::FromImage(Session().SeatImages()[IronsideSeat]);
        REQUIRE(guests.has_value());
        const auto picked = ofVariant(*guests->MechList, Worn);
        REQUIRE(picked != guests->MechList->Mechs.end());
        const uint32_t picks = (*picked)->SeatNumber;
        const auto otherRow =
            static_cast<int16_t>(ofVariant(*guests->MechList, Whole) - guests->MechList->Mechs.begin());
        const std::vector<std::shared_ptr<MCLogInventoryItem>>& parts = GlobalLog()->PurchaseComponents->Items;
        const int32_t points = Session().Campaign.Seats[IronsideSeat].Company.ResourcePoints;
        const auto part = std::ranges::find_if(
            parts, [points](const std::shared_ptr<MCLogInventoryItem>& item)
            { return item->Count > 0 && MasterComponentList[item->MasterID].ResourcePoints <= points; });
        REQUIRE(part != parts.end());
        MCCoopSession::TakeOrder(ironside->Id(), MCCoopOrder{.Number = ++number,
                                                             .Op = MCCoopOp::BuyParts,
                                                             .Index = (*part)->MasterID,
                                                             .Seat = static_cast<uint8_t>(IronsideSeat)});
        MCCoopSession::TakeOrder(ironside->Id(), MCCoopOrder{.Number = ++number,
                                                             .Op = op,
                                                             .Kind = MCCoopUnitKind::Mech,
                                                             .Index = otherRow,
                                                             .Seat = static_cast<uint8_t>(IronsideSeat),
                                                             .Unit = picks,
                                                             .Name = variant});
        const MCCoopCompany& company = Session().Campaign.Seats[IronsideSeat].Company;
        CHECK(!holds(*company.MechList, Worn));
        CHECK(holds(*company.MechList, Whole));
        CHECK_EQ(holds(*company.ForceMechList, Worn), op == MCCoopOp::JoinForce);
    }
}

/// <summary>
/// Port-only (Redux HD; the workspace's SPEC-coop.md, "Planning orders"): an order works on the 'Mech its number names or
/// on none: one not in the seat, one in the force when the order says the spares (and the other way), and one sold
/// already, its twin left alone; the one named sold at its twin's row, a refused purchase before it.
/// </summary>
TEST_CASE_ISOLATED("game: a co-op order works on the 'Mech its number names, never on its twin")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    const MCTestGame::KeepPrefs keptPrefs;
    std::optional<MCTestGame::PinnedSaves> pinned;
    StartRoomGame(pinned);
    MCPlanningRoom room(NumbersPort, TwoSeats);
    const auto [worn, whole] = GiveTwoAlike(IronsideSeat);
    const std::string file = CompanyOf(IronsideSeat).MechList->Mechs.front()->FileName;
    const uint32_t inForce = CompanyOf(IronsideSeat).ForceMechList->Mechs.front()->SeatNumber;
    const std::string forceFile = CompanyOf(IronsideSeat).ForceMechList->Mechs.front()->FileName;
    CHECK(worn != whole);

    // Nothing done: a purchase its points don't pay for, then orders on what isn't there.
    CompanyOf(IronsideSeat).ResourcePoints = 0;
    const std::string before = BooksOfSeat(IronsideSeat);
    CHECK_EQ(
        room.Order(IronsideSeat, BuyMechOf(StoreMech().Data.FileName, CompanyOf(IronsideSeat).NextSeatNumber)).Answer,
        MCCoopAnswer::Refused);

    for (const MCCoopOrder& order :
         {MechOrderOf(MCCoopOp::SellMech, NobodysNumber, file), MechOrderOf(MCCoopOp::SellMech, 0, file),
          MechOrderOf(MCCoopOp::LeaveForce, worn, file), MechOrderOf(MCCoopOp::SellMech, inForce, forceFile),
          MechOrderOf(MCCoopOp::JoinForce, inForce, forceFile)})
    {
        CHECK_EQ(room.Order(IronsideSeat, order).Answer, MCCoopAnswer::NotThere);
    }

    CHECK_EQ(BooksOfSeat(IronsideSeat), before);

    // A screen's picks of the two, found again by their numbers below.
    const auto keyOf = [](uint32_t number)
    {
        const MCCoopSeatInUse inUse(CompanyOf(IronsideSeat));
        const std::vector<std::shared_ptr<MCLogMech>>& mechs = GlobalLog()->MechList->Mechs;
        const auto found = std::ranges::find(mechs, number, &MCLogMech::SeatNumber);
        REQUIRE(found != mechs.end());
        return MCPlanningActions::KeyOf(**found);
    };

    const auto wornKey = keyOf(worn);
    const auto wholeKey = keyOf(whole);
    REQUIRE(wornKey.has_value() && wholeKey.has_value());

    // The worn one sold, its row said the whole one's; sold again (a second click), nothing: the whole one stays.
    MCCoopOrder sale = MechOrderOf(MCCoopOp::SellMech, worn, file);
    sale.Index = CompanyOf(IronsideSeat).MechList->Mechs.front()->SeatNumber == worn ? 1 : 0;
    CHECK_EQ(room.Order(IronsideSeat, sale).Answer, MCCoopAnswer::Done);
    CHECK(NumbersIn(CompanyOf(IronsideSeat).MechList->Mechs) == std::vector{whole});
    CHECK_EQ(room.Order(IronsideSeat, sale).Answer, MCCoopAnswer::NotThere);
    CHECK(NumbersIn(CompanyOf(IronsideSeat).MechList->Mechs) == std::vector{whole});

    // The one sold is no pick any more, its twin not taken for it; the twin is, wherever its row is now.
    const MCCoopSeatInUse inUse(CompanyOf(IronsideSeat));
    CHECK(MCPlanningActions::Find(*wornKey, false) == nullptr);
    const std::shared_ptr<MCLogPart> stays = MCPlanningActions::Find(*wholeKey, false);
    REQUIRE(stays != nullptr);
    CHECK_EQ(stays->SeatNumber, whole);
}

/// <summary>
/// Port-only (Redux HD; the workspace's SPEC-coop.md, "Planning orders"): a guest's purchase takes the seat's next
/// numbers, which its orders sent before the answer use; a purchase refused, or one no save could be made of, uses its
/// numbers up, and an order on what it would have made finds nothing; numbers that aren't the seat's next are refused and
/// use none up. Each answer says the seat's next, and the next save keeps it.
/// </summary>
TEST_CASE_ISOLATED(
    "game: a co-op guest uses what it bought before the answer, and a refused buy's numbers name nothing")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    const MCTestGame::KeepPrefs keptPrefs;
    std::optional<MCTestGame::PinnedSaves> pinned;
    StartRoomGame(pinned);
    MCPlanningRoom room(BoughtPort, TwoSeats);
    CompanyOf(IronsideSeat).ResourcePoints = PlentyOfPoints;
    const std::string file = StoreMech().Data.FileName;
    const uint32_t first = CompanyOf(IronsideSeat).NextSeatNumber;
    const auto force = [] { return NumbersIn(CompanyOf(IronsideSeat).ForceMechList->Mechs); };
    const auto spares = [] { return NumbersIn(CompanyOf(IronsideSeat).MechList->Mechs); };

    // Bought and put in the force, the second order sent with the first still out.
    const MCCoopImageHead bought = room.Order(IronsideSeat, BuyMechOf(file, first));
    CHECK_EQ(bought.Answer, MCCoopAnswer::Done);
    CHECK_EQ(bought.Next, first + 1);
    CHECK(std::ranges::contains(spares(), first));
    const std::string itsFile = SpareFile(IronsideSeat, first);
    CHECK_EQ(room.Order(IronsideSeat, MechOrderOf(MCCoopOp::JoinForce, first, itsFile)).Answer, MCCoopAnswer::Done);
    CHECK(std::ranges::contains(force(), first));

    // Refused for its points: its number used up, an order on it finds nothing.
    CompanyOf(IronsideSeat).ResourcePoints = 0;
    const MCCoopImageHead refused = room.Order(IronsideSeat, BuyMechOf(file, first + 1));
    CHECK_EQ(refused.Answer, MCCoopAnswer::Refused);
    CHECK_EQ(refused.Next, first + 2);
    const std::vector<uint32_t> inForce = force();
    CHECK_EQ(room.Order(IronsideSeat, MechOrderOf(MCCoopOp::JoinForce, first + 1, itsFile)).Answer,
             MCCoopAnswer::NotThere);
    CHECK(force() == inForce);

    // Numbers not the seat's next: refused, none used up.
    CompanyOf(IronsideSeat).ResourcePoints = PlentyOfPoints;

    for (const uint32_t wrong : {first + 1, first + 3, uint32_t{0}})
    {
        const MCCoopImageHead answer = room.Order(IronsideSeat, BuyMechOf(file, wrong));
        CHECK_EQ(answer.Answer, MCCoopAnswer::Refused);
        CHECK_EQ(answer.Next, first + 2);
    }

    // One no save can be made of: undone, its number used up.
    {
        const MCUnsavable unsavable;
        const MCCoopImageHead unsaved = room.Order(IronsideSeat, BuyMechOf(file, first + 2));
        CHECK_EQ(unsaved.Answer, MCCoopAnswer::Refused);
        CHECK_EQ(unsaved.Next, first + 3);
    }

    CHECK_EQ(CompanyOf(IronsideSeat).NextSeatNumber, first + 3);
    CHECK(!std::ranges::contains(spares(), first + 2));
    CHECK_EQ(room.Order(IronsideSeat, MechOrderOf(MCCoopOp::JoinForce, first + 2, itsFile)).Answer,
             MCCoopAnswer::NotThere);

    // The next purchase takes the next, and the save it makes keeps the seat's next.
    CompanyOf(IronsideSeat).ResourcePoints = PlentyOfPoints;
    CHECK_EQ(room.Order(IronsideSeat, BuyMechOf(file, first + 3)).Answer, MCCoopAnswer::Done);
    CHECK(std::ranges::contains(spares(), first + 3));
    const std::expected<MCCoopCompany, std::string> guests =
        MCCoopCompany::FromImage(Session().SeatImages()[IronsideSeat]);
    REQUIRE(guests.has_value());
    CHECK_EQ(guests->NextSeatNumber, first + 4);
    CHECK(NumbersIn(guests->MechList->Mechs) == spares());
    CHECK(NumbersIn(guests->ForceMechList->Mechs) == force());

    // A next number no game gives (a bad message's) isn't taken.
    const std::expected<MCCoopCompany, std::string> bad =
        MCCoopCompany::FromImage(Session().SeatImages()[IronsideSeat], {}, std::numeric_limits<uint32_t>::max());
    CHECK((bad.has_value() && bad->NextSeatNumber == first + 4));
}

/// <summary>
/// Port-only (Redux HD; the workspace's SPEC-coop.md, "Planning orders"): an order made on a seat its player has been
/// moved from since is refused: neither seat changed, though both have a thing of its number.
/// </summary>
TEST_CASE_ISOLATED(
    "game: a co-op order sent before its player is moved to another seat is refused, neither seat changed")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    const MCTestGame::KeepPrefs keptPrefs;
    std::optional<MCTestGame::PinnedSaves> pinned;
    StartRoomGame(pinned);
    MCPlanningRoom room(MovedSeatPort, ThreeSeats);
    GiveTwoAlike(IronsideSeat);
    GiveTwoAlike(KestrelSeat);
    const std::shared_ptr<MCLogMech> spare = CompanyOf(IronsideSeat).MechList->Mechs.front();
    const uint32_t number = spare->SeatNumber;
    const std::string file = spare->FileName;
    REQUIRE(std::ranges::contains(NumbersIn(CompanyOf(KestrelSeat).MechList->Mechs), number) ||
            number < CompanyOf(KestrelSeat).NextSeatNumber);
    REQUIRE(MCCoopSession::SeatPlayer(room.Player(IronsideSeat), KestrelSeat));
    const std::string ironsides = BooksOfSeat(IronsideSeat);
    const std::string kestrels = BooksOfSeat(KestrelSeat);
    CHECK_EQ(room.Order(IronsideSeat, MechOrderOf(MCCoopOp::SellMech, number, file)).Answer, MCCoopAnswer::Refused);
    CHECK_EQ(BooksOfSeat(IronsideSeat), ironsides);
    CHECK_EQ(BooksOfSeat(KestrelSeat), kestrels);
}

/// <summary>
/// Port-only (Redux HD; the workspace's SPEC-coop.md, "Planning orders"): each 'Mech keeps the damage it arrived with (its
/// repair sliders' floor) by its number: the worn one of two alike repaired to match the other, which then leaves the
/// force, still goes back to its own. Red before the numbers: it took the other's, its repair never taken back.
/// </summary>
TEST_CASE_ISOLATED("game: a co-op 'Mech repaired to match its twin keeps the damage it arrived with")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    const MCTestGame::KeepPrefs keptPrefs;
    std::optional<MCTestGame::PinnedSaves> pinned;
    StartRoomGame(pinned);
    MCPlanningRoom room(ArrivedPort, TwoSeats);
    const auto [worn, whole] = GiveTwoAlike(IronsideSeat, true);
    CompanyOf(IronsideSeat).ResourcePoints = PlentyOfPoints;
    const auto mechOf = [](uint32_t number) -> MCLogMech&
    {
        const std::vector<std::shared_ptr<MCLogMech>>& mechs = CompanyOf(IronsideSeat).ForceMechList->Mechs;
        const auto found = std::ranges::find(mechs, number, &MCLogMech::SeatNumber);
        REQUIRE(found != mechs.end());
        return **found;
    };

    const std::string file = mechOf(worn).FileName;
    CHECK_EQ(mechOf(worn).Arrived.Armor[0], int32_t{WornArmour});
    CHECK_EQ(room.Order(IronsideSeat, MechOrderOf(MCCoopOp::RepairMech, worn, file)).Answer, MCCoopAnswer::Done);
    CHECK_EQ(mechOf(worn).Armor[0].CurArmor, mechOf(whole).Armor[0].CurArmor);
    CHECK_EQ(room.Order(IronsideSeat, MechOrderOf(MCCoopOp::LeaveForce, whole, file)).Answer, MCCoopAnswer::Done);
    CHECK_EQ(mechOf(worn).Arrived.Armor[0], int32_t{WornArmour});
}

/// <summary>
/// Port-only (Redux HD; the workspace's SPEC-coop.md, "Planning orders"): a guest's order to move a MechWarrior, or take
/// one out, is for the one its player saw aboard: with another there (the order that put theirs aboard refused, say) it
/// finds nothing and moves nobody. Red before: whoever was aboard went.
/// </summary>
TEST_CASE_ISOLATED("game: a co-op guest's order on a MechWarrior moves the one its player saw aboard, or nobody")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    const MCTestGame::KeepPrefs keptPrefs;
    std::optional<MCTestGame::PinnedSaves> pinned;
    StartRoomGame(pinned);
    MCPlanningRoom room(PilotPort, TwoSeats);
    const uint32_t to = GiveTwoAlike(IronsideSeat, true).first;
    const std::string toFile = std::string(
        (*std::ranges::find(CompanyOf(IronsideSeat).ForceMechList->Mechs, to, &MCLogMech::SeatNumber))->FileName);
    const auto flown = []() -> const MCLogMech&
    {
        const std::vector<std::shared_ptr<MCLogMech>>& mechs = CompanyOf(IronsideSeat).ForceMechList->Mechs;
        const auto found = std::ranges::find_if(mechs, [](const auto& mech) { return mech->PilotIndex >= 0; });
        REQUIRE(found != mechs.end());
        return **found;
    };

    const uint32_t from = flown().SeatNumber;
    const std::string fromFile = flown().FileName;
    const uint32_t aboard = CompanyOf(IronsideSeat).AssignedWarriorList->Warriors.front()->SeatNumber;
    REQUIRE(!CompanyOf(IronsideSeat).WarriorList->Warriors.empty());
    const uint32_t spare = CompanyOf(IronsideSeat).WarriorList->Warriors.front()->SeatNumber;
    REQUIRE(aboard != spare);
    MCCoopOrder move = MechOrderOf(MCCoopOp::MovePilot, from, fromFile);
    move.OtherUnit = to;
    move.OtherName = toFile;
    MCCoopOrder out = MechOrderOf(MCCoopOp::PilotOut, from, fromFile);
    const std::string before = BooksOfSeat(IronsideSeat);

    for (MCCoopOrder* order : {&move, &out})
    {
        order->Pilot = spare;
        CHECK_EQ(room.Order(IronsideSeat, *order).Answer, MCCoopAnswer::NotThere);
        CHECK_EQ(BooksOfSeat(IronsideSeat), before);
    }

    move.Pilot = aboard;
    CHECK_EQ(room.Order(IronsideSeat, move).Answer, MCCoopAnswer::Done);
    CHECK_EQ(flown().SeatNumber, to);
    CHECK_EQ(CompanyOf(IronsideSeat).AssignedWarriorList->Warriors.front()->SeatNumber, aboard);
}

/// <summary>
/// Port-only (Redux HD; the workspace's SPEC-coop.md, "Done means"): two guests buy the last 'Mech of a kind while the
/// host carries a part: the first gets it; the second's buy is refused, and its order on the 'Mech it would have made;
/// its next order on one of two 'Mechs alike is done on that one; and the host's part is still carried, and counted.
/// </summary>
TEST_CASE_ISOLATED("game: two co-op guests buy the last 'Mech of a kind while the host carries a part")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    const MCTestGame::KeepPrefs keptPrefs;
    std::optional<MCTestGame::PinnedSaves> pinned;
    StartRoomGame(pinned);
    MCPlanningRoom room(LastMechPort, ThreeSeats);
    const auto [worn, whole] = GiveTwoAlike(KestrelSeat);
    const std::string twinFile = CompanyOf(KestrelSeat).MechList->Mechs.front()->FileName;
    CompanyOf(IronsideSeat).ResourcePoints = PlentyOfPoints;
    CompanyOf(KestrelSeat).ResourcePoints = PlentyOfPoints;
    const std::string file = StoreMech().Data.FileName;
    StoreMech(file).Data.NumAvailable = 1;

    // The host picks a part up off its first 'Mech.
    const std::shared_ptr<MCLogMech> hosts = GlobalLog()->ForceMechList->Mechs.front();
    const std::vector<MCMechBay::MCFittedCopy> fitted = MCMechBay::FittedCopies(*hosts);
    REQUIRE(!fitted.empty());
    const uint8_t masterID = fitted.front().Item->MasterID;
    const int32_t parts = PartsHeld(*GlobalLog(), masterID);
    const auto taken =
        MCPlanningActions::TakeOut(*hosts, *fitted.front().Item, static_cast<uint8_t>(fitted.front().Copy->ItemNum));
    REQUIRE((taken.has_value() && taken->has_value()));

    // The last one: Ironside's; Kestrel's buy refused, the 'Mech it would have made not there.
    const uint32_t ironsides = CompanyOf(IronsideSeat).NextSeatNumber;
    const uint32_t kestrels = CompanyOf(KestrelSeat).NextSeatNumber;
    CHECK_EQ(room.Order(IronsideSeat, BuyMechOf(file, ironsides)).Answer, MCCoopAnswer::Done);
    CHECK_EQ(room.Order(KestrelSeat, BuyMechOf(file, kestrels)).Answer, MCCoopAnswer::Refused);
    CHECK_EQ(room.Order(KestrelSeat, MechOrderOf(MCCoopOp::JoinForce, kestrels, file)).Answer, MCCoopAnswer::NotThere);
    CHECK_EQ(room.Order(KestrelSeat, MechOrderOf(MCCoopOp::SellMech, worn, twinFile)).Answer, MCCoopAnswer::Done);
    CHECK(std::ranges::contains(NumbersIn(CompanyOf(IronsideSeat).MechList->Mechs), ironsides));
    CHECK(NumbersIn(CompanyOf(KestrelSeat).MechList->Mechs) == std::vector{whole});
    CHECK_EQ(StoreMech(file).Data.NumAvailable, 0);

    // Still in the host's hand, and put down among its spares.
    CHECK_EQ(PartsHeld(*GlobalLog(), masterID), parts - 1);
    std::shared_ptr<MCLogInventoryItem> spare;
    CHECK(MCPlanningActions::ToSpares(**taken, spare).has_value());
    CHECK_EQ(PartsHeld(*GlobalLog(), masterID), parts);
}

/// <summary>
/// Port-only (SPEC-menus.md's INTERFACE STYLE): a guest's buys reaching the host in the very frame it switches looks, and
/// the host's own buy right after each switch: the one stock goes down for both, whichever look shows, and MODERN's store
/// says what is left.
/// </summary>
TEST_CASE_ISOLATED("game: a co-op host switches looks as a guest's buys come, the shop's stock one for both")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    const MCTestGame::KeepPrefs keptPrefs;
    std::optional<MCTestGame::PinnedSaves> pinned;
    StartRoomGame(pinned);
    MCPlanningRoom room(SwitchedShopPort, TwoSeats);
    CompanyOf(IronsideSeat).ResourcePoints = PlentyOfPoints;
    ResourcePoints = PlentyOfPoints;
    MCCampaignScreen& screen = MCCampaignMenu::Screen()->get();
    screen.ChooseTab(MCCampaignScreen::MCTab::Purchasing);
    screen.Logistics().ChooseKind(MCLogisticsTabs::MCKind::Components);
    Settle();
    constexpr int32_t Stocked = 9;
    constexpr int32_t Rounds = 4;
    const uint8_t part = MCStore::ListedParts().front()->MasterID;
    const auto inStore = [part]() -> MCLogInventoryItem&
    {
        const MCInventoryList& store = *GlobalLog()->PurchaseComponents;
        return *store.GetItemInfo(store.GetIndexFromMasterID(part));
    };

    inStore().Count = Stocked;
    const int32_t hosts = PartsHeld(*GlobalLog(), part);

    for (int32_t round = 0; round < Rounds; ++round)
    {
        const MCTest::Scope scope(std::format("round {}", round));
        const bool classic = MCMenusStyle::Classic();
        MCMenusStyle::Press();
        const uint64_t replaced = MCPlanningActions::Replaced();
        CHECK_EQ(room.Order(IronsideSeat, {.Op = MCCoopOp::BuyParts, .Index = part}).Answer, MCCoopAnswer::Done);
        // (The host's screens look again at the shop it bought from: a Buy window open on it, the rows.)
        CHECK(MCPlanningActions::Replaced() > replaced);
        // (The look switches on the next frame: the answer can be in before one has run.)
        REQUIRE(SettleUntil([&screen, classic] { return screen.Classic().has_value() != classic; }));
        static_cast<void>(MCCoopOrders::BuyParts(part, 1));
        Settle();
        CHECK_EQ(inStore().Count, Stocked - 2 * (round + 1));
        CHECK_EQ(PartsHeld(*GlobalLog(), part), hosts + round + 1);

        if (!screen.Classic().has_value())
        {
            CHECK(screen.Logistics().StoreGoods().front().Avail.contains(std::to_string(inStore().Count)));
        }
    }
}

/// <summary>
/// Port-only (Redux HD; the workspace's SPEC-coop.md, "Planning orders"): the host buys, and a guest's order comes in the
/// same frame. Each seat's state holds the shop, so the host's own goes out first, in a save before the one that answers
/// the guest: the answer held a shop without what the host bought, and the guest kept a copy with it in no one's hands.
/// </summary>
TEST_CASE_ISOLATED("game: a co-op host's buy is told before a guest's order of the same frame is answered")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    const MCTestGame::KeepPrefs keptPrefs;
    std::optional<MCTestGame::PinnedSaves> pinned;
    StartRoomGame(pinned);
    MCPlanningRoom room(HostsFirstPort, TwoSeats);
    const std::optional<size_t> hosts = Session().OwnSeatIn;
    CompanyOf(IronsideSeat).ResourcePoints = PlentyOfPoints;
    ResourcePoints = PlentyOfPoints;
    Settle();
    const size_t before = room.StatesSent().size();
    const std::shared_ptr<MCLogInventoryItem> part = MCStore::ListedParts().front();
    std::shared_ptr<MCLogInventoryItem> spare;

    // As the host's screens buy: its seat goes out at a frame's end.
    REQUIRE(
        MCPlanningActions::BuyParts(*part, 1, MasterComponentList[part->MasterID].ResourcePoints, spare).has_value());
    const MCCoopImageHead answer = room.Order(IronsideSeat, {.Op = MCCoopOp::BuyParts, .Index = part->MasterID});
    CHECK_EQ(answer.Answer, MCCoopAnswer::Done);
    Settle();
    const std::vector<MCCoopImageHead> sent = room.StatesSent();
    REQUIRE_EQ(sent.size(), before + 2);
    CHECK_EQ(std::optional<size_t>(sent[before].Seat), hosts);
    CHECK_EQ(sent[before].Order, uint16_t{0});
    CHECK_EQ(size_t{sent.back().Seat}, IronsideSeat);
    CHECK_EQ(sent.back().Order, answer.Order);
    CHECK_EQ(sent[before].Serial + 1, answer.Serial);
}

/// <summary>
/// Port-only (Redux HD): the host's hire window open on a MechWarrior a guest hires meanwhile: it closes, and the host is
/// told, in the words a refused hire has. It closed without a word.
/// </summary>
TEST_CASE_ISOLATED("game: a co-op host is told when a guest hires the MechWarrior its window offers")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    MCTestGame::BootOptions.MenusStyle = MCInterfaceStyle::Modern;
    const MCTestGame::KeepPrefs keptPrefs;
    std::optional<MCTestGame::PinnedSaves> pinned;
    StartRoomGame(pinned);
    MCPlanningRoom room(HireGonePort, TwoSeats);
    CompanyOf(IronsideSeat).ResourcePoints = PlentyOfPoints;
    ResourcePoints = PlentyOfPoints;
    const std::vector<std::shared_ptr<MCPurPilotData>>& pilots = GlobalLog()->PurPilotList->Pilots;

    // One alone to hire.
    for (const std::shared_ptr<MCPurPilotData>& pilot : pilots)
    {
        if (pilot->Status == MCPurPilotData::ForHire)
        {
            pilot->Status = MCPurPilotData::OffShop;
        }
    }

    const auto hire = std::ranges::find(pilots, MCPurPilotData::OffShop, &MCPurPilotData::Status);
    REQUIRE(hire != pilots.end());
    (*hire)->Status = MCPurPilotData::ForHire;
    MCCampaignScreen& screen = MCCampaignMenu::Screen()->get();
    screen.ChooseTab(MCCampaignScreen::MCTab::Purchasing);
    screen.Logistics().ChooseKind(MCLogisticsTabs::MCKind::MechWarriors);
    Settle();
    screen.Logistics().Pick(MCLogisticsTabs::MCPlace::Store, 0);
    screen.Logistics().PressDeal();
    Settle();
    REQUIRE(screen.Logistics().DealOpen());
    CHECK_EQ(room.Order(IronsideSeat, {.Op = MCCoopOp::HirePilot,
                                       .Index = static_cast<int16_t>(hire - pilots.begin()),
                                       .First = CompanyOf(IronsideSeat).NextSeatNumber,
                                       .Name = (*hire)->FileName})
                 .Answer,
             MCCoopAnswer::Done);
    Settle();
    CHECK(!screen.Logistics().DealOpen());
    REQUIRE(MCRmlDialogs::Shown());
    MCRemadeTest::CloseDialog(std::format("{} wasn't hired: none left.", (*hire)->Callsign));
}

namespace
{
    /// <summary>
    /// One of the same list's orders, made on the seat in <paramref name="logistics"/> as its player's screen shows it:
    /// its things' rows, and their numbers where the seat has them.
    /// </summary>
    struct MCListed
    {
        std::string_view What;
        std::function<MCCoopOrder(const MCLogistics& logistics)> Make;
    };

    /// <summary>The order of <paramref name="op"/> on the last thing of <paramref name="list"/> named <paramref name="name"/>.</summary>
    template <class T, class Name>
    MCCoopOrder OnLast(MCCoopOp op, const std::vector<std::shared_ptr<T>>& list, const std::string& name, Name nameOf)
    {
        const auto found =
            std::ranges::find_last_if(list, [&](const std::shared_ptr<T>& thing) { return nameOf(*thing) == name; })
                .begin();
        REQUIRE(found != list.end());
        return {
            .Op = op, .Index = static_cast<int16_t>(found - list.begin()), .Unit = (*found)->SeatNumber, .Name = name};
    }

    const auto PartFile = [](const MCLogPart& part) { return part.FileName; };
    const auto PilotCallsign = [](const MCLogWarrior& warrior) { return warrior.Callsign; };

    /// <summary>The number of the MechWarrior aboard the force's 'Mech at <paramref name="row"/>.</summary>
    uint32_t NumberAboard(const MCLogistics& logistics, int16_t row)
    {
        const auto pilot = static_cast<size_t>(logistics.ForceMechList->Mechs.at(static_cast<size_t>(row))->PilotIndex);
        return logistics.AssignedWarriorList->Warriors.at(pilot)->SeatNumber;
    }

    /// <summary>The first of the names a 'Mech's, and a vehicle's, descriptions give them (MCLogMechList's, MCLogVehicleList's).</summary>
    constexpr int32_t MechNames = 300;
    constexpr int32_t VehicleNames = 700;

    /// <summary>
    /// What one of store profile <paramref name="file"/> is called once it's the player's (MCLogPart::FileName), its
    /// description's name from <paramref name="names"/> on.
    /// </summary>
    std::string NameOwned(std::string_view file, int32_t names)
    {
        MCFitIniFile profile;
        REQUIRE_EQ(profile.Open(GamePath(ProfilePath, file, ".fit")), 0);
        REQUIRE_EQ(profile.SeekBlock("General"), 0);
        const MCFitResult<int32_t> description = profile.Read<int32_t>("DescIndex");
        REQUIRE(description.has_value());
        return LoadLogString(static_cast<uint32_t>(*description + names));
    }

    /// <summary>The damage the list's repairs mend: the engine's, and what each location of armour and structure is left with.</summary>
    constexpr uint8_t EngineHitsTaken = 2;
    constexpr uint8_t PointsLeft = 1;
    /// <summary>The middle of the repair sliders' track.</summary>
    constexpr int32_t KnobMiddle = (MCMechBay::KnobLeft + MCMechBay::KnobRight) / 2;
    /// <summary>How many 'Mechs with damaged parts the list refits: from the spares, bought for, and with the force.</summary>
    constexpr int32_t DamagedMechs = 3;

    /// <summary>
    /// Seat <paramref name="seat"/> ready for the list, and told to the guests: rich, its first 'Mech damaged all over,
    /// <c>DamagedMechs</c> more in its force with a weapon of each kind damaged (one of the first's spare), and a
    /// MechWarrior to hire.
    /// </summary>
    void ReadyForList(size_t seat)
    {
        {
            std::optional<MCCoopSeatInUse> inUse;

            if (Session().OwnSeatIn != seat)
            {
                inUse.emplace(CompanyOf(seat));
            }

            MCLogistics& logistics = *GlobalLog();
            ResourcePoints = PlentyOfPoints;
            MCTestGame::StockStore(PlentyOfStock);
            MCLogMech& first = *logistics.ForceMechList->Mechs.front();
            MCMechBay::EngineOf(first)->Hits = EngineHitsTaken;
            const auto worn = [](MCLogMech::ArmorPoints& location)
            { location.CurArmor = std::min(location.CurArmor, PointsLeft); };
            std::ranges::for_each(first.Armor, worn);
            std::ranges::for_each(first.Internals, worn);
            first.CalcMechCost(true);
            first.TakeArrivalState();

            for (int32_t damaged = 0; damaged < DamagedMechs; damaged++)
            {
                const std::shared_ptr<MCLogMech> mech =
                    logistics.ForceMechList->AddMech(AlikeProfile, false, false, true);
                mech->Assigned = true;
                int32_t spares = 1;

                for (const std::shared_ptr<MCLogInventoryItem>& item : mech->Inventory->Items)
                {
                    if (!IsWeapon(ComponentForm(item->MasterID)))
                    {
                        continue;
                    }

                    item->Stats.front()->Hits = 1;

                    // The first kind has one spare, the others none.
                    const MCInventoryList& held = *logistics.ComponentInventory;
                    const std::shared_ptr<MCLogInventoryItem> spare =
                        held.GetItemInfo(held.GetIndexFromMasterID(item->MasterID));
                    (spare != nullptr ? spare : MCMechBay::AddSpare(item->MasterID))->Count = std::exchange(spares, 0);
                }

                mech->CalcMechCost(true);
                mech->TakeArrivalState();
            }

            // One to hire, as a later mission's store has (the first's has none).
            const auto offShop =
                std::ranges::find(logistics.PurPilotList->Pilots, MCPurPilotData::OffShop, &MCPurPilotData::Status);
            REQUIRE(offShop != logistics.PurPilotList->Pilots.end());
            (*offShop)->Status = MCPurPilotData::ForHire;
            logistics.NumberHoldings();
            logistics.ReIndexInventory();
        }

        Session().SeatChanged(seat);
    }

    /// <summary>The 'Mech the list buys: none of the seats' is one.</summary>
    constexpr std::string_view BoughtProfile = "PM101100";

    /// <summary>The list for what the store sells now: that 'Mech, its first vehicle, MechWarrior and part.</summary>
    std::vector<MCListed> ListFromStore();

    /// <summary>ComStar's orders, a co-op seat's alone (its things numbered): each done, and each refused.</summary>
    std::vector<MCListed> ComStarsList()
    {
        using enum MCCoopOp;
        constexpr int32_t Lent = 5'000;
        const auto lease = [](const MCLogistics& logistics)
        { return MCCoopOrder{.Op = Lease, .First = logistics.NextSeatNumber}; };
        const auto points = [](const MCCoopOrder& order) { return [order](const MCLogistics&) { return order; }; };
        return {{"points lent", points(MCCoopOrders::BorrowOf(Lent))},
                {"more than ComStar lends", points(MCCoopOrders::BorrowOf(MCComStar::MostOwed))},
                {"some paid back", points(MCCoopOrders::PayBackOf(Lent / 2))},
                {"more than is owed", points(MCCoopOrders::PayBackOf(Lent))},
                {"a Mad Cat leased", lease},
                {"a second one", lease},
                {"the lease ended for the 'Mech's price, the seat having it still", [](const MCLogistics& logistics)
                 { return MCCoopOrder{.Op = ReturnLease, .Unit = logistics.ComStar.Leased}; }},
                {"the lease ended", [](const MCLogistics& logistics)
                 {
                     // (The 'Mech leased has the number the lease is named by.)
                     return MCCoopOrder{
                         .Op = ReturnLease, .Unit = logistics.ComStar.Leased, .OtherUnit = logistics.ComStar.Leased};
                 }}};
    }

    /// <summary><see cref="ListFromStore"/>, then <see cref="ComStarsList"/>.</summary>
    std::vector<MCListed> EveryOrdersList()
    {
        std::vector<MCListed> list = ListFromStore();
        std::ranges::move(ComStarsList(), std::back_inserter(list));
        return list;
    }

    /// <summary>
    /// The list done in single player and as a guest's orders, every kind of order in it: a part bought, too many refused,
    /// one sold; two 'Mechs bought, one put in the force and a MechWarrior hired and put aboard; a 'Mech repaired, its
    /// repairs taken back and left part done, then the force's repaired; damaged parts refitted from the spares, taken off,
    /// and bought for; a part taken out and fitted again; a MechWarrior moved, out and dismissed; a vehicle bought, put in
    /// the force, taken out and sold; the 'Mechs bought sold, for what their visit's price gives, and the repaired one.
    /// </summary>
    std::vector<MCListed> SameList(const std::string& mech, const std::string& vehicle, const std::string& pilot,
                                   const std::string& callsign, uint8_t part)
    {
        using enum MCCoopOp;
        const std::string mechName = NameOwned(mech, MechNames);
        const std::string vehicleName = NameOwned(vehicle, VehicleNames);
        const auto aboard = [](MCCoopOrder order, const MCLogistics& logistics, const std::string& file)
        {
            const MCCoopOrder target = OnLast(order.Op, logistics.ForceMechList->Mechs, file, PartFile);
            order.Other = target.Index;
            order.OtherUnit = target.Unit;
            order.OtherName = file;
            return order;
        };

        // The 'Mech that came back damaged, by what it arrived with.
        const auto onWorn = [](MCCoopOp op, const std::vector<std::shared_ptr<MCLogMech>>& mechs)
        {
            const auto worn = std::ranges::find_if(mechs, [](const std::shared_ptr<MCLogMech>& mech)
                                                   { return mech->Arrived.EngineHits == EngineHitsTaken; });
            REQUIRE(worn != mechs.end());
            return MCCoopOrder{.Op = op,
                               .Index = static_cast<int16_t>(worn - mechs.begin()),
                               .Unit = (*worn)->SeatNumber,
                               .Name = (*worn)->FileName,
                               .Place = MCCoopBayList::Force};
        };

        const auto inForce = [](MCCoopOrder order)
        {
            order.Place = MCCoopBayList::Force;
            return order;
        };

        const auto ofVehicles = [](MCCoopOrder order)
        {
            order.Kind = MCCoopUnitKind::Vehicle;
            return order;
        };

        // Its slider moved; the first 'Mech with a part damaged worked on.
        const auto knob = [onWorn](const MCLogistics& logistics, MCMechBay::MCKnob which, int32_t place)
        {
            MCCoopOrder order = onWorn(MoveKnob, logistics.ForceMechList->Mechs);
            order.Other = static_cast<int16_t>(which);
            order.Value = static_cast<int16_t>(place);
            return order;
        };

        const auto onDamaged = [](MCCoopOp op, const MCLogistics& logistics)
        {
            const std::vector<std::shared_ptr<MCLogMech>>& mechs = logistics.ForceMechList->Mechs;
            const auto damaged = std::ranges::find_if(mechs, [](const std::shared_ptr<MCLogMech>& mech)
                                                      { return MCMechBay::ItemsDamaged(*mech); });
            REQUIRE(damaged != mechs.end());
            return MCCoopOrder{.Op = op,
                               .Index = static_cast<int16_t>(damaged - mechs.begin()),
                               .Unit = (*damaged)->SeatNumber,
                               .Name = (*damaged)->FileName,
                               .Place = MCCoopBayList::Force,
                               .Value = 1};
        };

        return {
            {"a part bought",
             [=](const MCLogistics&) { return MCCoopOrder{.Op = BuyParts, .Index = part, .Count = 2}; }},
            {"more than the store has",
             [=](const MCLogistics&) { return MCCoopOrder{.Op = BuyParts, .Index = part, .Count = 199}; }},
            {"a part sold", [=](const MCLogistics&) { return MCCoopOrder{.Op = SellParts, .Index = part}; }},
            {"two 'Mechs bought",
             [=](const MCLogistics& logistics)
             {
                 MCCoopOrder order = BuyMechOf(mech, logistics.NextSeatNumber);
                 order.Count = 2;
                 return order;
             }},
            {"one in the force", [=](const MCLogistics& logistics)
             { return OnLast(JoinForce, logistics.MechList->Mechs, mechName, PartFile); }},
            {"a MechWarrior hired",
             [=](const MCLogistics& logistics)
             {
                 const auto row = std::ranges::find_if(logistics.PurPilotList->Pilots,
                                                       [&](const auto& hire) { return hire->FileName == pilot; });
                 REQUIRE(row != logistics.PurPilotList->Pilots.end());
                 return MCCoopOrder{.Op = HirePilot,
                                    .Index = static_cast<int16_t>(row - logistics.PurPilotList->Pilots.begin()),
                                    .First = logistics.NextSeatNumber,
                                    .Name = pilot};
             }},
            {"aboard the new 'Mech",
             [=](const MCLogistics& logistics)
             {
                 return aboard(OnLast(BoardPilot, logistics.WarriorList->Warriors, callsign, PilotCallsign), logistics,
                               mechName);
             }},
            {"a repair",
             [=](const MCLogistics& logistics) { return onWorn(RepairMech, logistics.ForceMechList->Mechs); }},
            {"the armour's repair taken back", [=](const MCLogistics& logistics)
             { return knob(logistics, MCMechBay::MCKnob::Armor, MCMechBay::KnobLeft); }},
            {"the structure's half done",
             [=](const MCLogistics& logistics) { return knob(logistics, MCMechBay::MCKnob::Internal, KnobMiddle); }},
            {"the engine's taken back", [=](const MCLogistics& logistics)
             { return knob(logistics, MCMechBay::MCKnob::Engine, MCMechBay::EngineKnob(EngineHitsTaken)); }},
            {"the force repaired", [=](const MCLogistics&) { return MCCoopOrder{.Op = RepairForce}; }},
            {"and its armour half done",
             [=](const MCLogistics& logistics) { return knob(logistics, MCMechBay::MCKnob::Armor, KnobMiddle); }},
            {"a 'Mech's parts from the spares",
             [=](const MCLogistics& logistics) { return onDamaged(RefitSpares, logistics); }},
            {"what had no spare off it",
             [=](const MCLogistics& logistics) { return onDamaged(StripUnrepaired, logistics); }},
            {"another's parts bought", [=](const MCLogistics& logistics) { return onDamaged(RefitMech, logistics); }},
            {"the force's parts bought", [=](const MCLogistics&) { return MCCoopOrder{.Op = RefitForce, .Value = 1}; }},
            {"a refit with nothing to refit", [=](const MCLogistics&) { return MCCoopOrder{.Op = RefitForce}; }},
            {"a part out",
             [=](const MCLogistics& logistics)
             {
                 MCCoopOrder order = inForce(OnLast(TakeOutPart, logistics.ForceMechList->Mechs, mechName, PartFile));
                 const std::vector<MCMechBay::MCFittedCopy> copies =
                     MCMechBay::FittedCopies(*logistics.ForceMechList->Mechs[static_cast<size_t>(order.Index)]);
                 REQUIRE(!copies.empty());
                 order.Other = copies.front().Item->MasterID;
                 order.Value = static_cast<uint8_t>(copies.front().Copy->ItemNum);
                 return order;
             }},
            {"and fitted again",
             [=](const MCLogistics& logistics)
             {
                 MCCoopOrder order = inForce(OnLast(FitPart, logistics.ForceMechList->Mechs, mechName, PartFile));
                 const MCLogMech& to = *logistics.ForceMechList->Mechs[static_cast<size_t>(order.Index)];
                 const auto spare = std::ranges::find_if(
                     logistics.ComponentInventory->Items,
                     [&to](const std::shared_ptr<MCLogInventoryItem>& item)
                     {
                         return item->Count > 0 && IsWeapon(ComponentForm(item->MasterID)) &&
                                MCMechBay::WhyNotFit(item->MasterID, MCMechBay::FittedTons(item->MasterID),
                                                     std::cref(to)) == MCMechBay::MCFit::None;
                     });
                 REQUIRE(spare != logistics.ComponentInventory->Items.end());
                 order.Other = (*spare)->MasterID;
                 return order;
             }},
            {"another's MechWarrior aboard it",
             [=](const MCLogistics& logistics)
             {
                 MCCoopOrder order = aboard(onWorn(MovePilot, logistics.ForceMechList->Mechs), logistics, mechName);
                 order.Pilot = NumberAboard(logistics, order.Index);
                 return order;
             }},
            {"the MechWarrior out",
             [=](const MCLogistics& logistics)
             {
                 MCCoopOrder order = OnLast(PilotOut, logistics.ForceMechList->Mechs, mechName, PartFile);
                 order.Pilot = NumberAboard(logistics, order.Index);
                 return order;
             }},
            {"and dismissed", [=](const MCLogistics& logistics)
             { return OnLast(FirePilot, logistics.WarriorList->Warriors, callsign, PilotCallsign); }},
            {"a vehicle bought",
             [=](const MCLogistics& logistics)
             {
                 const auto row = std::ranges::find_if(logistics.PurVehicleList->Vehicles, [&](const auto& sold)
                                                       { return sold->Data->FileName == vehicle; });
                 REQUIRE(row != logistics.PurVehicleList->Vehicles.end());
                 return MCCoopOrder{.Op = BuyVehicles,
                                    .Index = static_cast<int16_t>(row - logistics.PurVehicleList->Vehicles.begin()),
                                    .First = logistics.NextSeatNumber,
                                    .Name = vehicle};
             }},
            {"the vehicle in the force", [=](const MCLogistics& logistics)
             { return ofVehicles(OnLast(JoinForce, logistics.VehicleList->Vehicles, vehicleName, PartFile)); }},
            {"the vehicle out of it", [=](const MCLogistics& logistics)
             { return ofVehicles(OnLast(LeaveForce, logistics.ForceVehicleList->Vehicles, vehicleName, PartFile)); }},
            {"the vehicle sold", [=](const MCLogistics& logistics)
             { return ofVehicles(OnLast(SellVehicle, logistics.VehicleList->Vehicles, vehicleName, PartFile)); }},
            {"the new 'Mech out of the force", [=](const MCLogistics& logistics)
             { return OnLast(LeaveForce, logistics.ForceMechList->Mechs, mechName, PartFile); }},
            {"and sold", [=](const MCLogistics& logistics)
             { return OnLast(SellMech, logistics.MechList->Mechs, mechName, PartFile); }},
            {"the other one sold", [=](const MCLogistics& logistics)
             { return OnLast(SellMech, logistics.MechList->Mechs, mechName, PartFile); }},
            {"the repaired 'Mech out of the force",
             [=](const MCLogistics& logistics) { return onWorn(LeaveForce, logistics.ForceMechList->Mechs); }},
            {"and sold too", [=](const MCLogistics& logistics) { return onWorn(SellMech, logistics.MechList->Mechs); }},
        };
    }

    std::vector<MCListed> ListFromStore()
    {
        const MCLogistics& logistics = *GlobalLog();
        REQUIRE(!logistics.PurVehicleList->Vehicles.empty());
        const auto hire =
            std::ranges::find(logistics.PurPilotList->Pilots, MCPurPilotData::ForHire, &MCPurPilotData::Status);
        REQUIRE(hire != logistics.PurPilotList->Pilots.end());
        const auto part =
            std::ranges::find_if(logistics.PurchaseComponents->Items,
                                 [](const std::shared_ptr<MCLogInventoryItem>& item) { return item->Count >= 2; });
        REQUIRE(part != logistics.PurchaseComponents->Items.end());
        return SameList(std::string(BoughtProfile), logistics.PurVehicleList->Vehicles.front()->Data->FileName,
                        (*hire)->FileName, (*hire)->Callsign, (*part)->MasterID);
    }

    // ---- Every field of a seat and its shop ----

    /// <summary>The bytes <paramref name="points"/> (armour or structure, by location) as they read.</summary>
    template <size_t Locations> std::string PointsText(const std::array<MCLogMech::ArmorPoints, Locations>& points)
    {
        std::string text;

        for (const MCLogMech::ArmorPoints& location : points)
        {
            text += std::format(" {}/{}", location.CurArmor, location.MaxArmor);
        }

        return text;
    }

    /// <summary><paramref name="values"/> as numbers, in order.</summary>
    template <class Values> std::string NumbersText(const Values& values)
    {
        std::string text;

        for (const auto value : values)
        {
            if constexpr (std::is_floating_point_v<std::remove_cvref_t<decltype(value)>>)
            {
                text += std::format(" {}", value);
            }
            else
            {
                text += std::format(" {}", static_cast<int32_t>(value));
            }
        }

        return text;
    }

    /// <summary>The lines of a seat and its shop, each thing's fields by their names: <see cref="EveryField"/>.</summary>
    class MCFieldLines
    {
    public:
        void Thing(std::string thing) { _Thing = std::move(thing); }

        template <class Value> void Add(std::string_view field, const Value& value)
        {
            if constexpr (std::is_same_v<Value, char>)
            {
                Lines.push_back(std::format("{} {}: {}", _Thing, field, static_cast<int32_t>(value)));
            }
            else
            {
                Lines.push_back(std::format("{} {}: {}", _Thing, field, value));
            }
        }

        std::vector<std::string> Lines;

    private:
        std::string _Thing;
    };

    /// <summary>Whose an inventory is: a 'Mech's or a vehicle's parts, or rows with how many there are (the spares, the store's).</summary>
    enum class MCPartsOf : uint8_t
    {
        Mech,
        Vehicle,
        Rows,
    };

    /// <summary>
    /// Every field of an inventory's items, in their order, and of a unit's parts' copies; but not a copy's id (StatID,
    /// NextStatID: a game's own count of those it made, by which it finds them), nor which way it faces (FacesForward,
    /// which the game reads and nothing uses), nor a vehicle's item numbers (no order names its parts), nor, of the spares
    /// and the store's, the one copy that stands for the row.
    /// </summary>
    void AddInventory(MCFieldLines& lines, const std::string& thing, const MCInventoryList& inventory, MCPartsOf of)
    {
        for (size_t row = 0; row < inventory.Items.size(); row++)
        {
            const MCLogInventoryItem& item = *inventory.Items[row];
            lines.Thing(std::format("{} part {} ({})", thing, row, item.Name));
            lines.Add("MasterID", item.MasterID);
            lines.Add("MasterValue", item.MasterValue);
            lines.Add("SortOrder", item.SortOrder);
            lines.Add("Count", item.Count);
            lines.Add("RangeIndex", item.RangeIndex);
            lines.Add("Description", item.Description);
            lines.Add("InventoryIndex", item.InventoryIndex);
            lines.Add("ListIndex", item.ListIndex);

            for (size_t copy = 0; of != MCPartsOf::Rows && copy < item.Stats.size(); copy++)
            {
                const MCLogInventoryStat& stat = *item.Stats[copy];
                lines.Add(std::format("copy {}", copy),
                          std::format("hits {} amount {} at {}", stat.Hits, stat.Amount, stat.Location));

                if (of == MCPartsOf::Mech)
                {
                    lines.Add(std::format("copy {} ItemNum", copy), stat.ItemNum);
                }
            }
        }
    }

    /// <summary>
    /// Every field MCLogPart gives a 'Mech and a vehicle, but its ProfileName (the file its last save wrote it to, named
    /// anew by each), its ListIndex (its row, numbered anew before it is used) and its ResourcePoints (a 'Mech's worked out
    /// as it is offered, MCStore::Offer, which a spare's "sells for" says; a vehicle's are its own field).
    /// </summary>
    void AddPart(MCFieldLines& lines, const MCLogPart& part)
    {
        lines.Add("PartType", part.PartType);
        lines.Add("WeightClassName", part.WeightClassName);
        lines.Add("ChassisClassName", part.ChassisClassName);
        lines.Add("FileName", part.FileName);
        lines.Add("NameIndex", part.NameIndex);
        lines.Add("CurTonnage", part.CurTonnage);
        lines.Add("IconName", part.IconName);
        lines.Add("Status", part.Status);
        lines.Add("Chassis", part.Chassis);
        lines.Add("BaseResourcePoints", part.BaseResourcePoints);
        lines.Add("SeatNumber", part.SeatNumber);
        lines.Add("PartNumber", part.PartNumber);
        lines.Add("DescIndex", part.DescIndex);
        lines.Add("Description", part.Description);
        lines.Add("EngineTonnage", part.EngineTonnage);
        lines.Add("EngineRating", part.EngineRating);
        lines.Add("ArmorType", part.ArmorType);
        lines.Add("ArmorTonnage", part.ArmorTonnage);
        lines.Add("NumOther", part.NumOther);
        lines.Add("NumWeapons", part.NumWeapons);
        lines.Add("NumAmmo", part.NumAmmo);
        lines.Add("BattleRating", part.BattleRating);
        lines.Add("Assigned", part.Assigned);
        lines.Add("Deployed", part.Deployed);
        lines.Add("Required", part.Required);
        lines.Add("NotMineYet", part.NotMineYet);
        lines.Add("LocalPart", part.LocalPart);
        lines.Add("CommanderID", part.CommanderID);
        lines.Add("ReadWithWidgets", part.ReadWithWidgets);
        lines.Add("DropLance", part.DropLance);
        lines.Add("DropSlot", part.DropSlot);

        // (Its row in the force: a spare's is where it last was.)
        if (part.Assigned)
        {
            lines.Add("SlotIndex", part.SlotIndex);
        }
    }

    /// <summary>Every field of a 'Mech's, but its ItemSlots, which each save makes anew of its parts.</summary>

    void AddMech(MCFieldLines& lines, const std::string& thing, const MCLogMech& mech)
    {
        lines.Thing(thing);
        AddPart(lines, mech);
        lines.Add("ExtraName1", mech.ExtraName1);
        lines.Add("ExtraName2", mech.ExtraName2);
        lines.Add("MechName", mech.MechName);
        lines.Add("UsedTonnage", mech.UsedTonnage);
        lines.Add("FreeTonnage", mech.FreeTonnage);
        lines.Add("WeaponTonnage", mech.WeaponTonnage);
        lines.Add("PilotIndex", mech.PilotIndex);
        lines.Add("NameVariant", mech.NameVariant);
        lines.Add("SellValue", mech.SellValue);
        lines.Add("SortKey", mech.SortKey);
        lines.Add("MaxRunSpeed", mech.MaxRunSpeed);
        lines.Add("Armor", PointsText(mech.Armor));
        lines.Add("HasCase", NumbersText(mech.HasCase));
        lines.Add("Internals", PointsText(mech.Internals));
        lines.Add("HotSpotNumber", NumbersText(mech.HotSpotNumber));
        lines.Add("ChassisBR", mech.ChassisBR);
        lines.Add("PilotModifier", mech.PilotModifier);
        lines.Add("Arrived.Armor", NumbersText(mech.Arrived.Armor));
        lines.Add("Arrived.Internals", NumbersText(mech.Arrived.Internals));
        lines.Add("Arrived.EngineHits", mech.Arrived.EngineHits);
        lines.Add("RepairSliders", std::format("{} {} {}", mech.RepairSliders.Armor, mech.RepairSliders.Internal,
                                               mech.RepairSliders.Engine));
        std::string folders;

        for (const std::filesystem::path& folder : mech.HdFolders)
        {
            folders += folder.string() + ";";
        }

        lines.Add("HdFolders", folders);
        AddInventory(lines, thing, *mech.Inventory, MCPartsOf::Mech);
    }

    void AddVehicle(MCFieldLines& lines, const std::string& thing, const MCLogVehicle& vehicle)
    {
        lines.Thing(thing);
        AddPart(lines, vehicle);
        lines.Add("Crew", vehicle.Crew);
        lines.Add("MaxMoveSpeed", vehicle.MaxMoveSpeed);
        lines.Add("CurInternalStructure", NumbersText(vehicle.CurInternalStructure));
        lines.Add("MaxArmorPoints", NumbersText(vehicle.MaxArmorPoints));
        lines.Add("CurArmorPoints", NumbersText(vehicle.CurArmorPoints));
        lines.Add("VehicleResourcePoints", vehicle.VehicleResourcePoints);
        lines.Add("BaseVehicleResourcePoints", vehicle.BaseVehicleResourcePoints);
        lines.Add("WeightClassName (vehicle)", vehicle.WeightClassName);
        lines.Add("ArmorClassName", vehicle.ArmorClassName);
        AddInventory(lines, thing, *vehicle.Inventory, MCPartsOf::Vehicle);
    }

    /// <summary>
    /// Every field of a MechWarrior's, but their FileName and ListIndex (as a unit's ProfileName and ListIndex) and their
    /// Id, a game's own count of those it read.
    /// </summary>
    void AddWarrior(MCFieldLines& lines, const std::string& thing, const MCLogWarrior& warrior)
    {
        lines.Thing(thing);
        lines.Add("Name", warrior.Name);
        lines.Add("SeatNumber", warrior.SeatNumber);
        lines.Add("Callsign", warrior.Callsign);
        lines.Add("Picture", warrior.Picture);
        lines.Add("PilotVideo", warrior.PilotVideo);
        lines.Add("PilotAudio", warrior.PilotAudio);
        lines.Add("Brain", warrior.Brain);
        lines.Add("PaintScheme", warrior.PaintScheme);
        lines.Add("Rank", warrior.Rank);
        lines.Add("NameIndex", warrior.NameIndex);
        lines.Add("DescIndex", warrior.DescIndex);
        lines.Add("Description", warrior.Description);
        lines.Add("Personality", NumbersText(warrior.Personality));
        lines.Add("Skills", NumbersText(warrior.Skills));
        lines.Add("OriginalSkills", NumbersText(warrior.OriginalSkills));
        lines.Add("StartingSkills", NumbersText(warrior.StartingSkills));
        lines.Add("SkillPoints", NumbersText(warrior.SkillPoints));
        lines.Add("MechClass", warrior.MechClass);
        lines.Add("MechType", warrior.MechType);
        lines.Add("WeaponClass", warrior.WeaponClass);
        lines.Add("WeaponTypes", NumbersText(warrior.WeaponTypes));
        lines.Add("Wounds", warrior.Wounds);
        lines.Add("Health", warrior.Health);
        lines.Add("WarriorStatus", warrior.WarriorStatus);
        lines.Add("DropLance", warrior.DropLance);
        lines.Add("DropSlot", warrior.DropSlot);
        lines.Add("Assigned", warrior.Assigned);
        lines.Add("Deployed", warrior.Deployed);
        lines.Add("Sold", warrior.Sold);
        lines.Add("NotMineYet", warrior.NotMineYet);
        lines.Add("Ejected", warrior.Ejected);
    }

    /// <summary>What the store sells, every field the screens show or a purchase uses, in its lists' order.</summary>
    void AddShop(MCFieldLines& lines, const MCLogistics& logistics)
    {
        for (size_t row = 0; row < logistics.PurMechList->Mechs.size(); row++)
        {
            for (const std::unique_ptr<MCPurMechData>& data : logistics.PurMechList->Mechs[row]->Variants)
            {
                if (data != nullptr)
                {
                    lines.Thing(std::format("store 'Mech {}", row));
                    lines.Add("sold", std::format("{} x{} at {} rated {}", data->FileName, data->NumAvailable,
                                                  data->Cost, data->BattleRating));
                }
            }
        }

        for (size_t row = 0; row < logistics.PurVehicleList->Vehicles.size(); row++)
        {
            const MCPurVehicleData& data = *logistics.PurVehicleList->Vehicles[row]->Data;
            lines.Thing(std::format("store vehicle {}", row));
            lines.Add("sold",
                      std::format("{} x{} at {} from {}", data.FileName, data.NumAvailable, data.Cost, data.BaseCost));
        }

        for (size_t row = 0; row < logistics.PurPilotList->Pilots.size(); row++)
        {
            const MCPurPilotData& pilot = *logistics.PurPilotList->Pilots[row];
            lines.Thing(std::format("store MechWarrior {}", row));
            lines.Add("hired", std::format("{} {} at {}", pilot.FileName, pilot.Status, pilot.Cost));
        }

        AddInventory(lines, "store", *logistics.PurchaseComponents, MCPartsOf::Rows);
    }

    /// <summary>
    /// Every field of the seat in GlobalLog() and of the store, a line each, sorted: what the host holds after an order, and what a
    /// guest makes of the state it's sent, must be the same.
    /// </summary>
    std::vector<std::string> EveryField()
    {
        const MCLogistics& logistics = *GlobalLog();
        MCFieldLines lines;
        lines.Thing("seat");
        lines.Add("ResourcePoints", ResourcePoints);
        lines.Add("NextSeatNumber", logistics.NextSeatNumber);
        lines.Add("ComStar's owed", logistics.ComStar.Owed);
        lines.Add("ComStar's leased", logistics.ComStar.Leased);
        lines.Add("ComStar's taken", logistics.ComStar.Taken);
        lines.Add("ComStar's added", logistics.ComStar.Added);
        lines.Add("ComStar's charges", logistics.ComStar.Charges);
        const auto each = [&lines](std::string_view list, const auto& things, const auto& add)
        {
            for (size_t row = 0; row < things.size(); row++)
            {
                add(lines, std::format("{} {}", list, row), *things[row]);
            }
        };

        each("force 'Mech", logistics.ForceMechList->Mechs, AddMech);
        each("spare 'Mech", logistics.MechList->Mechs, AddMech);
        each("force vehicle", logistics.ForceVehicleList->Vehicles, AddVehicle);
        each("spare vehicle", logistics.VehicleList->Vehicles, AddVehicle);
        const auto sells = [](MCFieldLines& add, const std::string& thing, MCLogPart& part)
        {
            add.Thing(thing);
            add.Add("sells for", MCStore::Offer(part).Each);
        };

        each("spare 'Mech", logistics.MechList->Mechs, sells);
        each("spare vehicle", logistics.VehicleList->Vehicles, sells);
        each("MechWarrior aboard", logistics.AssignedWarriorList->Warriors, AddWarrior);
        each("spare MechWarrior", logistics.WarriorList->Warriors, AddWarrior);
        AddInventory(lines, "spares", *logistics.ComponentInventory, MCPartsOf::Rows);
        AddShop(lines, logistics);
        std::ranges::sort(lines.Lines);
        return std::move(lines.Lines);
    }

    /// <summary><see cref="EveryField"/> of seat <paramref name="seat"/> as the host holds it, its shop with it.</summary>
    std::vector<std::string> FieldsOfHosts(size_t seat)
    {
        std::optional<MCCoopSeatInUse> inUse;

        // (The host's own seat is in GlobalLog() already.)
        if (Session().OwnSeatIn != seat)
        {
            inUse.emplace(CompanyOf(seat));
        }

        return EveryField();
    }

    /// <summary>
    /// Checks that <paramref name="one"/> and <paramref name="other"/> (<see cref="EveryField"/>) are the same, saying each
    /// line one has and the other hasn't (<paramref name="ones"/>, <paramref name="others"/>: whose it is).
    /// </summary>
    void CheckSameFields(const std::vector<std::string>& one, std::string_view ones,
                         const std::vector<std::string>& other, std::string_view others)
    {
        const auto alone =
            [](const std::vector<std::string>& has, const std::vector<std::string>& hasnt, std::string_view whose)
        {
            std::vector<std::string> lines;
            std::ranges::set_difference(has, hasnt, std::back_inserter(lines));

            for (const std::string& line : lines)
            {
                FAIL_CHECK(std::format("{} alone: {}", whose, line));
            }
        };

        CHECK(one == other);
        alone(one, other, ones);
        alone(other, one, others);
    }

    /// <summary>
    /// Checks that seat <paramref name="seat"/> as the host holds it, its shop with it, is what a guest of
    /// <paramref name="room"/> makes of the state sent last (that seat's), field by field; and with
    /// <paramref name="saved"/> (an order done: a refused purchase's number used up waits for the next save), that the
    /// guest's save of it is the host's to the byte, as the copies they keep are. With <paramref name="before"/>, the state
    /// that many before the last.
    /// </summary>
    void CheckGuestsHoldAsHost(const MCPlanningRoom& room, size_t seat, bool saved, uint32_t before = 0)
    {
        const std::vector<std::string> hosts = FieldsOfHosts(seat);
        const MCCoopHostSide::MCShopAside shop;
        MCCoopCompany company = room.AsSent(seat, before);
        {
            const MCCoopSeatInUse inUse(company);
            CheckSameFields(hosts, "the host", EveryField(), "the guest");
        }

        if (saved)
        {
            const std::expected<std::vector<uint8_t>, std::string> image = company.Image();
            REQUIRE(image.has_value());
            CHECK(*image == Session().SeatImages()[seat]);
        }
    }
}

namespace
{
    /// <summary>The copies of spares in <paramref name="list"/>, all told.</summary>
    int32_t SparesAllTold(const MCInventoryList& list)
    {
        int32_t spares = 0;

        for (const std::shared_ptr<MCLogInventoryItem>& item : list.Items)
        {
            spares += item->Count;
        }

        return spares;
    }

    /// <summary>A seat's image read as another game reads it, the host's shop kept aside.</summary>
    MCCoopCompany ImageRead(std::span<const uint8_t> image)
    {
        const MCCoopHostSide::MCShopAside shop;
        std::expected<MCCoopCompany, std::string> company = MCCoopCompany::FromImage(image);
        REQUIRE(company.has_value());
        return std::move(*company);
    }

    /// <summary>CLASSIC's page <paramref name="tab"/> of the planning shown, its slide over.</summary>
    const MCCampaignClassic& ClassicPage(MCCampaignScreen::MCTab tab)
    {
        MCCampaignScreen& screen = MCCampaignMenu::Screen()->get();
        REQUIRE(screen.Classic().has_value());
        screen.ChooseTab(tab);
        REQUIRE(SettleUntil([&screen] { return !screen.Classic()->get().Sliding(); }));
        Settle();
        return screen.Classic()->get();
    }

    /// <summary>A store's 'Mech's second variant.</summary>
    constexpr int32_t VariantW = 1;

    /// <summary>The variant the store shows of each of its 'Mechs.</summary>
    std::vector<int32_t> VariantsShown()
    {
        std::vector<int32_t> shown;
        std::ranges::transform(GlobalLog()->PurMechList->Mechs, std::back_inserter(shown),
                               [](const std::shared_ptr<MCPurMech>& mech) { return mech->CurVariant; });
        return shown;
    }

    /// <summary>W pressed on the first row of CLASSIC's PURCHASING's 'Mechs.</summary>
    void PressVariantW()
    {
        MCClassicStage::StageClick(MCClassicTokens::Purchase::StoreLeft +
                                       MCClassicTokens::Purchase::VariantLefts[VariantW] +
                                       MCClassicTokens::Purchase::VariantSize / 2,
                                   MCClassicTokens::Purchase::StoreTop + MCClassicTokens::Purchase::VariantTop +
                                       MCClassicTokens::Purchase::VariantHeight / 2);
        Settle();
    }

    /// <summary>CLASSIC's points: the 'MECH BAY's first 'Mech, PURCHASING's first store row, the inventory and the window's accept.</summary>
    constexpr std::pair<int32_t, int32_t> ClassicFirstMech = {300, 60};
    constexpr std::pair<int32_t, int32_t> ClassicFirstStoreRow = {300, 80};
    constexpr std::pair<int32_t, int32_t> ClassicInventory = {100, 200};
    constexpr std::pair<int32_t, int32_t> ClassicAccept = {316, 299};

    /// <summary>The mouse moved to a point of CLASSIC's stage and its button pressed (<paramref name="down"/>) or let go there.</summary>
    void ClassicButton(std::pair<int32_t, int32_t> at, bool down)
    {
        const auto [x, y] = MCClassicStage::OnStage(at.first, at.second);

        for (int32_t step = 0; step < MCClassicStage::DragFrames; step++)
        {
            MCScreenInput::PixelMove(x, y, MCClassicStage::Frame);
        }

        MCScreenInput::PixelButton(MCClassicStage::LeftButton, down, x, y, MCClassicStage::Frame);
        Settle();
    }
}

/// <summary>
/// Port-only (the workspace's SPEC-coop.md, "Between missions"): a co-op player's 'Mech stored outside the force lists its
/// weapons on the remade 'MECH BAY, as single player's does; a match lists only the force's (1998's ShowsInventory).
/// Red before: the stored 'Mech showed none in co-op.
/// </summary>
TEST_CASE_ISOLATED("game: a co-op player's stored 'Mech lists its weapons on the remade 'MECH BAY")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    const MCTestGame::KeepPrefs keptPrefs;
    MCTestGame::BootOptions.MenusStyle = MCInterfaceStyle::Modern;
    std::optional<MCTestGame::PinnedSaves> pinned;
    StartRoomGame(pinned);
    MCPlanningRoom room(StoredWeaponsPort, TwoSeats);
    MCCampaignScreen& screen = MCCampaignMenu::Screen()->get();
    REQUIRE(!screen.Classic().has_value());
    screen.ChooseTab(MCCampaignScreen::MCTab::MechBay);
    Settle();
    MCLogisticsTabs& tabs = screen.Logistics();
    REQUIRE(!GlobalLog()->ForceMechList->Mechs.empty());
    const std::shared_ptr<MCLogMech> stored = GlobalLog()->ForceMechList->Mechs.front();
    REQUIRE(!MCMechBay::FittedCopies(*stored).empty());
    tabs.Send(MCLogisticsTabs::MCPlace::Force, 0);
    Settle();
    REQUIRE(!tabs.StoredCards().empty());
    size_t index = 0;

    while (index < tabs.StoredCards().size() && tabs.UnitAt(MCLogisticsTabs::MCPlace::Stored, index) != stored)
    {
        ++index;
    }

    REQUIRE(index < tabs.StoredCards().size());
    tabs.Pick(MCLogisticsTabs::MCPlace::Stored, index);
    Settle();
    REQUIRE(tabs.LabUnit() == stored);
    CHECK_EQ(tabs.FittedRows().size(), MCMechBay::FittedCopies(*stored).size());
}

/// <summary>
/// Port-only (the workspace's SPEC-coop.md): a co-op mission plays single player's, none of the host's match options
/// a match before it chose (its weather, time of day, rules and weapon bans), and its planning holds the drop's tonnage
/// limit a match's quick start lifted; a match after it plays the host's picks again (REMATCH's room keeps them). Red
/// before: co-op played the host's picks, and the limit stayed lifted.
/// </summary>
TEST_CASE_ISOLATED("game: a co-op mission plays none of the host's match options and holds the drop's limit")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    const MCTestGame::KeepPrefs keptPrefs;
    std::optional<MCTestGame::PinnedSaves> pinned;
    StartRoomGame(pinned);
    // A match's quick start lifted the drop's limit (its HammerDown1 block), its planning left for the room.
    GlobalLog()->HammerDown = true;
    MCPlanningRoom room(MatchPicksPort, TwoSeats);
    CHECK(MCDeploy::LimitHolds());

    // The host's match options, as a match before chose them.
    MCMultiPlayer& game = *MultiPlayer();
    constexpr uint32_t Picked = MCMatchRule::NoArtillery | MCMatchRule::NoSensors | MCMatchRule::NoMines |
                                MCMatchRule::NoProbes | MCMatchRule::NoElitePilots | MCMatchRule::NoLrms |
                                MCMatchRule::NoLongToms;
    const MCMatchOptions picks{.Weather = MCWeatherKind::Rain,
                               .TimeOfDay = MCTimeOfDay::Night,
                               .Rules = Picked | MCMatchRule::WeatherRules | MCMatchRule::TimeOfDayRules};
    game.MatchOptions = picks;
    game.UpdateMatchOptions();
    CHECK(MCCoopIds::Played());
    // None played: the mission's own weather and time of day, no rule but the night's lights, no weapon banned.
    CHECK(!game.Played.Weather.has_value());
    CHECK(!game.Played.TimeOfDay.has_value());
    CHECK_EQ(game.Played.Rules, std::optional(MCMatchRule::NightLights));
    CHECK_EQ(MCPlayedWeaponBans(), 0u);

    // BETTER PATHFINDING as the host's PREFS has it, whatever its last match played.
    GBetterPathfinding = 1;
    CHECK_EQ(game.PlayedOptions().Rules, std::optional(MCMatchRule::NightLights | MCMatchRule::BetterPathfinding));
    GBetterPathfinding = 0;

    // A match's room after it: the host's picks again.
    const MCMatchNeeds coopNeeds = game.RoomNeeds;
    game.RoomNeeds = {};
    const MCMatchOptions match = game.PlayedOptions();
    CHECK(match.Weather == picks.Weather);
    CHECK(match.TimeOfDay == picks.TimeOfDay);
    CHECK_EQ(match.Rules.value_or(0) & Picked, Picked);
    game.RoomNeeds = coopNeeds;
    game.UpdateMatchOptions();
}

namespace
{
    /// <summary>The weapons (copies of a weapon family's component: MCWeaponFamilyOf) <paramref name="company"/> has.</summary>
    size_t WeaponsIn(const MCCoopCompany& company)
    {
        size_t weapons = 0;
        const auto count = [&weapons](const MCInventoryList& inventory)
        {
            for (const std::shared_ptr<MCLogInventoryItem>& item : inventory.Items)
            {
                if (MCWeaponFamilyOf(MasterComponentList[item->MasterID]) != 0)
                {
                    weapons += item->Stats.size();
                }
            }
        };

        for (const MCLogMechList* list : {company.MechList.get(), company.ForceMechList.get()})
        {
            for (const std::shared_ptr<MCLogMech>& mech : list->Mechs)
            {
                count(*mech->Inventory);
            }
        }

        for (const MCLogVehicleList* list : {company.VehicleList.get(), company.ForceVehicleList.get()})
        {
            for (const std::shared_ptr<MCLogVehicle>& vehicle : list->Vehicles)
            {
                count(*vehicle->Inventory);
            }
        }

        count(*company.ComponentInventory);
        return weapons;
    }

    /// <summary>The weapons every company of <paramref name="campaign"/> has, seats' and openings', in order.</summary>
    std::vector<size_t> WeaponsIn(const MCCoopCampaign& campaign)
    {
        std::vector<size_t> weapons;

        for (const MCCoopSeat& seat : campaign.Seats)
        {
            weapons.push_back(WeaponsIn(seat.Company));
        }

        for (const MCCoopCompany& opening : campaign.Openings)
        {
            weapons.push_back(WeaponsIn(opening));
        }

        return weapons;
    }

    /// <summary>The weapons every company of the co-op campaign whose save is <paramref name="save"/> has.</summary>
    std::vector<size_t> WeaponsIn(std::span<const uint8_t> save)
    {
        const std::expected<MCCoopCampaign, std::string> campaign = MCCoopCampaign::FromImage(save);
        REQUIRE(campaign.has_value());
        return WeaponsIn(*campaign);
    }
}

/// <summary>
/// Port-only (the 0.8.6 trial's review; the workspace's SPEC-coop.md, "Match options"): a kept co-op campaign hosted
/// from a room whose host bans weapons in MATCH OPTIONS keeps every weapon its companies have, in the campaign and in
/// the host's copy, and the bans stay the host's for its next match. Red before: the load took the banned weapons off
/// every company before the room knew it was co-op, and the host's copy was saved without them.
/// </summary>
TEST_CASE_ISOLATED("game: a kept co-op campaign hosted keeps the weapons the host's match options ban")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    const MCTestGame::KeepPrefs keptPrefs;
    std::optional<MCTestGame::PinnedSaves> pinned;
    StartRoomGame(pinned);
    const std::string kept = MCTestGuest::KeepCoopCopy(MCSaves::MCCampaign::Original, TwoSeats, RoomMission);
    const std::vector<size_t> weapons = WeaponsIn(KeptBytes(kept));
    REQUIRE_EQ(weapons.size(), MCCoopCampaign::MostSeats);
    REQUIRE(std::ranges::all_of(weapons, [](size_t count) { return count > 0; }));

    // The host's room bans every weapon before the campaign is chosen: the room's options and the host's own, as MATCH
    // OPTIONS' rows change them (the next map's start at its own).
    MCTestGuest::OpenLan();
    MCTestGuest::HostFromLan(std::format(HostAddressFormat, BannedWeaponsPort), HostName, RoomGameName, RoomPlayers);
    REQUIRE(SettleUntil(MCTestGuest::InRoom));
    MCMultiPlayer& game = *MultiPlayer();
    game.MatchOptions.Rules = game.MatchOptions.Rules.value_or(0) | MCMatchRule::WeaponBans;
    game.OwnOptions.Rules = game.OwnOptions.Rules.value_or(0) | MCMatchRule::WeaponBans;
    game.UpdateMatchOptions();
    REQUIRE_EQ(MCPlayedWeaponBans(), MCMatchRule::WeaponBans);
    REQUIRE(MCCoopSession::HostInRoom(MCSaves::StartFileOf(MCSaves::MCCampaign::Original), kept));
    Settle();
    REQUIRE(MCCoopIds::Played());
    CHECK_EQ(WeaponsIn(Session().Campaign), weapons);
    CHECK_EQ(WeaponsIn(KeptBytes(kept)), weapons);

    // The bans stay the host's: a match's room after it bans them again.
    CHECK_EQ(game.OwnOptions.Rules.value_or(0) & MCMatchRule::WeaponBans, MCMatchRule::WeaponBans);
    const MCMatchNeeds coopNeeds = game.RoomNeeds;
    game.RoomNeeds = {};
    CHECK_EQ(game.PlayedOptions().Rules.value_or(0) & MCMatchRule::WeaponBans, MCMatchRule::WeaponBans);
    game.RoomNeeds = coopNeeds;
}

/// <summary>
/// Port-only (the workspace's SPEC-coop.md): a game joined or hosted from the games list plays nothing of the last
/// room's match options (a co-op mission's kind among them) until its host sends its own; a host that never sends any
/// (1998's, base Redux's) leaves every mission its own. Red before: a guest kept the last room's, co-op's mark too.
/// </summary>
TEST_CASE_ISOLATED("game: a game joined from the games list plays nothing of the last room's match options")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    std::optional<MCTestGame::PinnedSaves> pinned;
    StartRoomGame(pinned);
    const auto game = std::make_shared<MCMultiPlayer>();
    MCGameContext::Current().SetMultiPlayer(game);
    game->Start();
    // The last room's: a co-op mission, a match's weather and rules.
    game->Played = {.Weather = MCWeatherKind::Rain, .Rules = MCMatchRule::NoMines, .Features = MCCoopNeeds};
    REQUIRE(MCCoopIds::Played());
    MCGameJoin join;
    CHECK(join.Begin({.Where = MCGamesWhere::Lan, .Shown = std::string(RoomGameName)}));
    CHECK(game->Played == MCMatchOptions{});
    CHECK(!MCCoopIds::Played());
    MCGameContext::Current().SetMultiPlayer(nullptr);
}

/// <summary>
/// Port-only (Redux HD; the workspace's SPEC-coop.md, "Planning orders"): a co-op host on CLASSIC's screens keeps what it
/// holds as another player's orders are done: a spare carried on the 'MECH BAY is fitted where it's put down, PURCHASING's
/// window stays open and buys, and a part out of its 'Mech and a MechWarrior picked up stay in hand. The saves made
/// meanwhile hold each in its place. What the other player bought since is checked as the host buys: the last one gone,
/// the buy (or the carry's put-down) is refused and said. Where the host's lists are read back (an order no save
/// could be made of, undone), what's held is let go. Red before: each order let go of what the host held, and the saves made
/// meanwhile were one short.
/// </summary>
TEST_CASE_ISOLATED("game: a co-op host's CLASSIC screens keep what it holds as another player's orders come")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    MCTestGame::BootOptions.MenusStyle = MCInterfaceStyle::Classic;
    const MCTestGame::KeepPrefs keptPrefs;
    std::optional<MCTestGame::PinnedSaves> pinned;
    StartRoomGame(pinned);
    MCPlanningRoom room(ClassicHandsPort, TwoSeats);
    CompanyOf(IronsideSeat).ResourcePoints = PlentyOfPoints;
    ResourcePoints = PlentyOfPoints;
    const size_t own = *Session().OwnSeatIn;
    const std::shared_ptr<MCLogInventoryItem> stock = MCStore::ListedParts().front();
    const auto ironsideBuys = [&room, &stock](MCCoopAnswer answer = MCCoopAnswer::Done)
    {
        CHECK_EQ(room.Order(IronsideSeat, {.Op = MCCoopOp::BuyParts, .Index = stock->MasterID}).Answer, answer);
        Settle();
    };

    // A spare the force's first 'Mech takes: one of its own copies, taken out.
    MCLogMech& first = *GlobalLog()->ForceMechList->Mechs.front();
    {
        const std::vector<MCMechBay::MCFittedCopy> fitted = MCMechBay::FittedCopies(first);
        REQUIRE(!fitted.empty());
        REQUIRE(MCCoopOrders::TakeOutPart(MCCoopBayList::Force, 0, fitted.front().Item->MasterID,
                                          static_cast<uint8_t>(fitted.front().Copy->ItemNum)) ==
                std::optional(MCCoopAnswer::Done));
    }

    // Carried on the 'MECH BAY (the first row it comes off) as Ironside buys: put down on the 'Mech, fitted.
    const MCCampaignClassic& classic = ClassicPage(MCCampaignScreen::MCTab::MechBay);
    MCCampaignMenu::Screen()->get().Classic()->get().ShowInventory(MCClassicInventory::MCTab::Components);
    Settle();
    const int32_t spares = SparesAllTold(*GlobalLog()->ComponentInventory);
    const size_t fitted = MCMechBay::FittedCopies(first).size();
    constexpr int32_t RowsShown = MCClassicTokens::InventoryList::Height / MCClassicTokens::InventoryList::RowHeight;

    for (int32_t row = 0; row < RowsShown && !classic.MechBay().Holds(); row++)
    {
        const std::pair<int32_t, int32_t> at = {
            MCClassicTokens::InventoryList::Left + MCClassicTokens::InventoryList::RowWidth / 2,
            MCClassicTokens::InventoryList::Top + MCClassicTokens::InventoryList::RowHeight * row +
                MCClassicTokens::InventoryList::RowHeight / 2};
        ClassicButton(at, true);

        if (!classic.MechBay().Holds())
        {
            ClassicButton(at, false);
        }
    }

    REQUIRE(classic.MechBay().Holds());
    REQUIRE_EQ(SparesAllTold(*GlobalLog()->ComponentInventory), spares - 1);
    // (Busy: a guest's seat states wait, as the host's own seat's send.)
    CHECK(MCPlanningActions::Holding());
    ironsideBuys();
    CHECK(classic.MechBay().Holds());
    const std::vector<uint8_t> carried = Session().SeatImages()[own];
    ClassicButton(ClassicFirstMech, false);
    CHECK_EQ(MCMechBay::FittedCopies(first).size(), fitted + 1);
    CHECK_EQ(SparesAllTold(*GlobalLog()->ComponentInventory), spares - 1);

    // A part out of the 'Mech in hand as Ironside buys, then a MechWarrior off the spares: still in hand, then put back.
    const std::vector<MCMechBay::MCFittedCopy> copies = MCMechBay::FittedCopies(first);
    const MCPlanningActions::MCActed<std::optional<MCMechBay::MCTaken>> taken =
        MCPlanningActions::TakeOut(first, *copies.front().Item, static_cast<uint8_t>(copies.front().Copy->ItemNum));
    REQUIRE((taken.has_value() && taken->has_value()));
    ironsideBuys();
    CHECK_EQ(MCMechBay::FittedCopies(first).size(), copies.size() - 1);
    const std::vector<uint8_t> partHeld = Session().SeatImages()[own];
    REQUIRE(MCPlanningActions::PutBack(first, **taken).has_value());
    CHECK_EQ(MCMechBay::FittedCopies(first).size(), copies.size());

    REQUIRE(MCPlanningActions::PilotOut(*GlobalLog()->ForceMechList->Mechs.back()).has_value());
    REQUIRE(!GlobalLog()->WarriorList->Warriors.empty());
    const std::shared_ptr<MCLogWarrior> warrior = GlobalLog()->WarriorList->Warriors.front();
    const size_t spareWarriors = GlobalLog()->WarriorList->Warriors.size();
    REQUIRE(MCPlanningActions::Assign(*warrior).has_value());
    ironsideBuys();
    CHECK_EQ(GlobalLog()->WarriorList->Warriors.size(), spareWarriors - 1);
    const std::vector<uint8_t> warriorHeld = Session().SeatImages()[own];
    REQUIRE(MCPlanningActions::Unassign(*warrior).has_value());

    // The saves made meanwhile: each thing in its place.
    CHECK_EQ(SparesAllTold(*ImageRead(carried).ComponentInventory), spares);
    CHECK_EQ(MCMechBay::FittedCopies(*ImageRead(partHeld).ForceMechList->Mechs.front()).size(), copies.size());
    CHECK_EQ(ImageRead(warriorHeld).WarriorList->Warriors.size(), spareWarriors);

    // PURCHASING's window on the store's first part, open as Ironside buys one: the host's buy done.
    const MCCampaignClassic& shop = ClassicPage(MCCampaignScreen::MCTab::Purchasing);
    REQUIRE(shop.Purchase().StoreTab() == MCClassicInventory::MCTab::Components);
    const int32_t each = MasterComponentList[stock->MasterID].ResourcePoints;
    const int32_t hosts = PartsHeld(*GlobalLog(), stock->MasterID);
    const auto openDeal = [&shop]
    {
        MCClassicStage::StageDrag(ClassicFirstStoreRow.first, ClassicFirstStoreRow.second, ClassicInventory.first,
                                  ClassicInventory.second, MCClassicStage::LogisticsDragFrames);
        Settle();
        REQUIRE(shop.Purchase().DialogShown());
    };

    stock->Count = 2;
    openDeal();
    CHECK(MCPlanningActions::Holding());
    ironsideBuys();
    CHECK(shop.Purchase().DialogShown());
    MCClassicStage::StageClick(ClassicAccept.first, ClassicAccept.second, true);
    Settle();
    CHECK_EQ(PartsHeld(*GlobalLog(), stock->MasterID), hosts + 1);
    CHECK_EQ(stock->Count, 0);
    const int32_t points = ResourcePoints;
    CHECK_EQ(points, PlentyOfPoints - each);

    // The last one Ironside's while the window is open, then while it's carried off its row: refused and said.
    const std::string gone = std::format("{} wasn't bought: none left.", MasterComponentList[stock->MasterID].Name);
    const auto refused = [&shop, &stock, &gone, hosts, points]
    {
        CHECK(!shop.Purchase().DialogShown());
        CHECK_EQ(shop.MessageWords(), gone);
        CHECK_EQ(PartsHeld(*GlobalLog(), stock->MasterID), hosts + 1);
        CHECK_EQ(stock->Count, 0);
        CHECK_EQ(ResourcePoints, points);
        MCScreenInput::RealKey(SDL_SCANCODE_RETURN);
        Settle();
    };

    stock->Count = 1;
    openDeal();
    ironsideBuys();
    CHECK(shop.Purchase().DialogShown());
    MCClassicStage::StageClick(ClassicAccept.first, ClassicAccept.second, true);
    Settle();
    refused();
    stock->Count = 1;
    ClassicButton(ClassicFirstStoreRow, true);
    REQUIRE(shop.Purchase().Holds());
    ironsideBuys();
    CHECK(shop.Purchase().Holds());
    ClassicButton(ClassicInventory, false);
    refused();

    // Ironside's buy undone, no save made of it (the lists read back): the window let go.
    stock->Count = PlentyOfStock;
    openDeal();
    const MCUnsavable unsavable;
    ironsideBuys(MCCoopAnswer::Refused);
    CHECK(!shop.Purchase().DialogShown());
}

/// <summary>
/// Port-only (Redux HD; the workspace's SPEC-coop.md, "Between missions"): the variant picked on CLASSIC's PURCHASING (W
/// of the store's first 'Mech) stays picked as the co-op campaign's lists are read again. Each went back to A, so the
/// next purchase bought another variant than the one picked.
/// </summary>
TEST_CASE_ISOLATED(
    "game: CLASSIC's PURCHASING keeps the 'Mech variant picked as a co-op campaign's lists are read again")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    MCTestGame::BootOptions.MenusStyle = MCInterfaceStyle::Classic;
    const MCTestGame::KeepPrefs keptPrefs;
    std::optional<MCTestGame::PinnedSaves> pinned;
    StartRoomGame(pinned);
    MCPlanningRoom room(VariantKeptPort, TwoSeats);
    CompanyOf(IronsideSeat).ResourcePoints = PlentyOfPoints;
    const MCCampaignClassic& shop = ClassicPage(MCCampaignScreen::MCTab::Purchasing);
    REQUIRE(shop.Purchase().StoreTab() == MCClassicInventory::MCTab::Mechs);
    REQUIRE_EQ(std::ranges::count(VariantsShown(), VariantW), 0);
    PressVariantW();
    const std::vector<int32_t> picked = VariantsShown();
    REQUIRE_EQ(std::ranges::count(picked, VariantW), 1);

    // Ironside's buy undone, no save made of it: every list read back.
    const uint64_t read = MCCoopCompany::ImagesRead();
    const MCUnsavable unsavable;
    CHECK_EQ(
        room.Order(IronsideSeat, {.Op = MCCoopOp::BuyParts, .Index = MCStore::ListedParts().front()->MasterID}).Answer,
        MCCoopAnswer::Refused);
    Settle();
    REQUIRE(MCCoopCompany::ImagesRead() != read);
    CHECK(VariantsShown() == picked);
}

/// <summary>
/// Port fix: a player's light on CLASSIC's PURCHASING names them on the ticker with their name's ™ (the 1998 fonts' 0x99);
/// it showed the sign's three UTF-8 bytes ("â„¢").
/// </summary>
TEST_CASE_ISOLATED("game: CLASSIC's PURCHASING names a player by their light with the name's trade mark sign")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    MCTestGame::BootOptions.MenusStyle = MCInterfaceStyle::Classic;
    const MCTestGame::KeepPrefs keptPrefs;
    std::optional<MCTestGame::PinnedSaves> pinned;
    StartRoomGame(pinned);
    MCPlanningRoom room(NameOnTickerPort, TwoSeats);
    const MCCampaignClassic& shop = ClassicPage(MCCampaignScreen::MCTab::Purchasing);
    const std::shared_ptr<MCFidpPlayer> player = MultiPlayer()->SessionManager->MyPlayer();
    REQUIRE(player != nullptr);
    player->Name = "Ann\xe2\x84\xa2";
    Settle();

    // The mouse over each light in turn: this player's is one of them.
    std::vector<std::string> named;

    for (size_t light = 0; light < GlobalLog()->Room.Players().size(); light++)
    {
        MCClassicStage::StageMove(MCClassicTokens::Lights::LightsLeft + MCClassicStage::StageExtra() +
                                      static_cast<int32_t>(light) * MCClassicTokens::Lights::LightWidth +
                                      MCClassicTokens::Lights::LightWidth / 2,
                                  MCClassicTokens::Lights::LightHeight / 2);
        Settle();
        named.push_back(shop.HelpLine());
    }

    CHECK_EQ(std::ranges::count(named, "Ann\x99"), 1);
}

/// <summary>
/// SMOOTH FONT switches the words of CLASSIC's screen shown at once, those the game writes and its pictures' labels: smooth
/// with it on, 1998's pixels with it off, each as on a page laid out afresh (its window made another size and back). In a
/// co-op room, whose orders the page itself wraps, at 1080p, where the pixels' lines are shorter, and at 1440p.
/// </summary>
TEST_CASE_ISOLATED("game: SMOOTH FONT switches the words of CLASSIC's co-op room as it's shown")
{
    using MCWay = MCRmlGameFonts::MCLettering::MCWay;

    if (!MCTestGame::Available())
    {
        return;
    }

    // The bar along the top, whose clock runs, in 480ths of the window's height.
    constexpr int32_t BarLines = 20;
    MCTestGame::BootOptions.MenusStyle = MCInterfaceStyle::Classic;
    const MCTestGame::KeepPrefs keptPrefs;
    std::optional<MCTestGame::PinnedSaves> pinned;
    StartRoomGame(pinned);
    HostKeptRoom(SmoothFontPort, TwoSeats);
    REQUIRE(RoomShown().Classic().has_value());
    CHECK(!RoomShown().Coop().Seen().Orders.empty());
    GHdArt = 1;
    MCRmlFlow::Menus();
    // The chat box's caret held still (it blinks by the menus' clock).
    MCRmlMenus::Running()->get().SetClock([] { return 0.0; });
    const auto setWindow = [](int32_t width, int32_t height)
    {
        REQUIRE(MCMenusPictures::SetWindowPixels(*MCInput::Display(), width, height));
        Settle();
    };

    const auto shown = []
    {
        Settle();
        auto screen = MCInput::Display()->ReadWindow();
        REQUIRE(screen.has_value());
        const auto bar = static_cast<size_t>(screen->Width) *
                         static_cast<size_t>(screen->Height * BarLines / MCRmlClassic::ScreenHeight);
        std::fill_n(screen->Pixels.begin(), bar, SDL_Color{});
        return MCMenusPictures::PictureHash(*screen);
    };

    for (const auto& [width, height] : {std::pair{1920, 1080}, std::pair{2560, 1440}})
    {
        MCTest::Scope scope(std::format("{}x{}", width, height));
        const auto afresh = [&](int font)
        {
            GSmoothFont = font;
            setWindow(1280, 720);
            setWindow(width, height);
            return shown();
        };

        const uint32_t smooth = afresh(1);
        CHECK(MCRmlGameFonts::Lettering().Way == MCWay::Strokes);
        const uint32_t pixels = afresh(0);
        CHECK(MCRmlGameFonts::Lettering().Way == MCWay::Whole);
        CHECK(smooth != pixels);

        GSmoothFont = 1;
        CHECK_EQ(shown(), smooth);
        GSmoothFont = 0;
        CHECK_EQ(shown(), pixels);
    }
}

/// <summary>
/// Port-only (Redux HD; the workspace's SPEC-coop.md, "Done means"): the same list of buys, sales, repairs, hires and
/// force changes done in single player (the operations at their rows, nothing numbered) and as a co-op guest's orders
/// gives the same company, store and money after every order, refused ones too, the sales of what was bought with it.
/// </summary>
TEST_CASE_ISOLATED("game: the same list in single player and as a co-op guest's orders gives the same books")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    const MCTestGame::KeepPrefs keptPrefs;
    std::optional<MCTestGame::PinnedSaves> pinned;
    StartRoomGame(pinned);
    MCPlanningRoom room(SameListPort, TwoSeats);

    ReadyForList(IronsideSeat);
    const MCLogistics& logistics = *GlobalLog();
    const std::vector<MCListed> list = ListFromStore();

    // Single player's: the seat as its save reads, nothing numbered, each operation at its row.
    std::vector<std::pair<MCCoopAnswer, std::string>> single;
    {
        std::expected<MCCoopCompany, std::string> company =
            MCCoopCompany::FromImage(Session().SeatImages()[IronsideSeat]);
        REQUIRE(company.has_value());
        company->NextSeatNumber = 0;
        const MCCoopSeatInUse inUse(*company);

        for (const MCListed& listed : list)
        {
            const MCCoopAnswer answer = MCCoopOrders::Apply(listed.Make(logistics));
            single.emplace_back(answer, MCTestGame::BooksOf(logistics));
        }
    }

    // The store as it was before it, then the guest's.
    REQUIRE(MCCoopCompany::FromImage(Session().SeatImages()[IronsideSeat]).has_value());

    for (size_t at = 0; at < list.size(); at++)
    {
        const MCTest::Scope scope(list[at].What);
        MCCoopOrder order;
        {
            const MCCoopSeatInUse inUse(CompanyOf(IronsideSeat));
            order = list[at].Make(logistics);
        }

        CHECK_EQ(room.Order(IronsideSeat, order).Answer, single[at].first);
        CHECK_EQ(BooksOfSeat(IronsideSeat), single[at].second);
    }
}

/// <summary>
/// Port-only (Redux HD; the workspace's SPEC-coop.md, "Planning orders"): the host never reads a seat back from its save
/// after an order, so what it holds must be what its guests make of the state they're sent: every field of the seat and
/// the shop, after every kind of order, done or refused, a guest's and the host's own.
/// </summary>
TEST_CASE_ISOLATED("game: after every kind of co-op order the host's seat is, field by field, the one its guests read")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    const MCTestGame::KeepPrefs keptPrefs;
    std::optional<MCTestGame::PinnedSaves> pinned;
    StartRoomGame(pinned);
    MCPlanningRoom room(EveryFieldPort, TwoSeats);
    const size_t own = *Session().OwnSeatIn;

    for (const size_t seat : {IronsideSeat, own})
    {
        const MCTest::Scope whose(seat == own ? "the host's own" : "a guest's");
        ReadyForList(seat);
        CheckGuestsHoldAsHost(room, seat, true);
        const uint64_t imagesRead = MCCoopCompany::ImagesRead();
        uint64_t guestsRead = 0;
        std::set<MCCoopOp> done;

        for (const MCListed& listed : EveryOrdersList())
        {
            const MCTest::Scope scope(listed.What);
            MCCoopAnswer answer = MCCoopAnswer::None;
            MCCoopOrder order;

            if (seat == own)
            {
                order = listed.Make(*GlobalLog());
                answer = MCCoopOrders::Apply(order);
                Session().OwnSeatChanged();
            }
            else
            {
                {
                    const MCCoopSeatInUse inUse(CompanyOf(seat));
                    order = listed.Make(*GlobalLog());
                }

                answer = room.Order(seat, order).Answer;
            }

            if (answer == MCCoopAnswer::Done)
            {
                done.insert(order.Op);
            }

            // (Read once for the guest, by this check: the host's game reads none.)
            CheckGuestsHoldAsHost(room, seat, answer == MCCoopAnswer::Done);
            CHECK_EQ(MCCoopCompany::ImagesRead() - imagesRead, ++guestsRead);
        }

        // Every kind done once at least (SaveTaken and StateWanted are no operations).
        for (uint8_t op = 0; op < MCCoopOps; op++)
        {
            if (op == static_cast<uint8_t>(MCCoopOp::SaveTaken) || op == static_cast<uint8_t>(MCCoopOp::StateWanted))
            {
                continue;
            }

            const MCTest::Scope scope(std::format("operation {}", op));
            CHECK(done.contains(static_cast<MCCoopOp>(op)));
        }
    }
}

/// <summary>
/// Port-only (Redux HD; the workspace's SPEC-coop.md, "Planning orders"): an order no save can be made of is undone
/// whole, a guest's or the host's own: the seat and the shop are, field by field, as they were, what no save says of them
/// too (what a 'Mech bought sells for, the damage one arrived with, a repair's slider).
/// </summary>
TEST_CASE_ISOLATED("game: a co-op order no save can be made of leaves every field of the seat and the shop as it was")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    const MCTestGame::KeepPrefs keptPrefs;
    std::optional<MCTestGame::PinnedSaves> pinned;
    StartRoomGame(pinned);
    MCPlanningRoom room(UndonePort, TwoSeats);
    const size_t own = *Session().OwnSeatIn;

    for (const size_t seat : {IronsideSeat, own})
    {
        const MCTest::Scope whose(seat == own ? "the host's own" : "a guest's");
        ReadyForList(seat);
        const std::vector<MCListed> list = ListFromStore();
        const auto give = [&room, seat, own](const MCListed& listed)
        {
            if (seat == own)
            {
                static_cast<void>(MCCoopOrders::Apply(listed.Make(*GlobalLog())));
                Session().OwnSeatChanged();
                return;
            }

            MCCoopOrder order;
            {
                const MCCoopSeatInUse inUse(CompanyOf(seat));
                order = listed.Make(*GlobalLog());
            }

            static_cast<void>(room.Order(seat, order));
        };

        // As far as a 'Mech bought and a repair half done; then one more of each kind that touches them, refused.
        const auto last = std::ranges::find(list, std::string_view("the structure's half done"), &MCListed::What);
        REQUIRE(last != list.end());
        std::ranges::for_each(list.begin(), last + 1, give);
        const std::vector<std::string> before = FieldsOfHosts(seat);
        const uint32_t serial = Session().Campaign.Serial;

        for (const std::string_view what : {"and sold", "the engine's taken back", "a vehicle bought"})
        {
            const MCTest::Scope scope(what);
            const auto undone = std::ranges::find(list, what, &MCListed::What);
            REQUIRE(undone != list.end());
            {
                const MCUnsavable unsavable;
                give(*undone);
            }

            CHECK_EQ(Session().Campaign.Serial, serial);
            std::vector<std::string> after = FieldsOfHosts(seat);

            // (A purchase undone uses its numbers up.)
            const auto next = [](std::vector<std::string>& lines)
            { std::erase_if(lines, [](const std::string& line) { return line.contains("NextSeatNumber"); }); };
            std::vector<std::string> was = before;
            next(was);
            next(after);
            CheckSameFields(was, "before", after, "after");
        }
    }
}

/// <summary>
/// Port-only (Redux HD; the workspace's SPEC-coop.md, "Seats and the save"): a copy's key is each campaign's own; a
/// host's table is signed for its campaign and room, and a guest's ask for that room and host alone, neither signature
/// passing for the other.
/// </summary>
TEST_CASE("co-op seats: a copy's key is each campaign's own, and signs for one room alone")
{
    const std::string first = MCRandomId();
    const std::string second = MCRandomId();
    const std::string hostSecret = MCRandomId();
    const std::string guestSecret = MCRandomId();
    const std::string key = MCCoopSeatKey(first, guestSecret);
    CHECK(MCCoopIsKey(key));
    CHECK_EQ(key, MCCoopSeatKey(first, guestSecret));
    CHECK(key != MCCoopSeatKey(second, guestSecret));
    CHECK(key != MCCoopSeatKey(first, hostSecret));

    // The host's table: signed for its campaign and nonce, by its key.
    const std::string nonce = MCRandomId();
    MCCoopSeatTable table{.CampaignId = first};
    MCCoopSignTable(table, nonce, hostSecret);
    CHECK_EQ(table.Nonce, nonce);
    CHECK_EQ(table.HostKey, MCCoopSeatKey(first, hostSecret));
    CHECK(MCCoopTableSigned(table));
    const auto tableWith = [&table](auto change)
    {
        MCCoopSeatTable changed = table;
        change(changed);
        return MCCoopTableSigned(changed);
    };

    CHECK(!tableWith([](MCCoopSeatTable& changed) { changed.Nonce = MCRandomId(); }));
    CHECK(!tableWith([&second](MCCoopSeatTable& changed) { changed.CampaignId = second; }));
    CHECK(!tableWith([&key](MCCoopSeatTable& changed) { changed.HostKey = key; }));
    CHECK(!tableWith([](MCCoopSeatTable& changed) { changed.HostSignature[0] ^= 1; }));
    CHECK(!tableWith([](MCCoopSeatTable& changed) { changed.HostKey.clear(); }));

    // The guest's ask: its key, signed for the room's campaign, nonce and host, and its player there.
    constexpr uint32_t AnnPlayer = 5;
    const MCCoopSeatAsk ask = MCCoopSignedAsk(table, guestSecret, "Ann", AnnPlayer);
    CHECK_EQ(ask.Key, key);
    CHECK_EQ(ask.Name, "Ann");
    CHECK(MCCoopAskSigned(ask, first, nonce, table.HostKey, AnnPlayer));
    CHECK(!MCCoopAskSigned(ask, second, nonce, table.HostKey, AnnPlayer));
    CHECK(!MCCoopAskSigned(ask, first, MCRandomId(), table.HostKey, AnnPlayer));
    CHECK(!MCCoopAskSigned(ask, first, nonce, key, AnnPlayer));
    CHECK(!MCCoopAskSigned(ask, first, nonce, table.HostKey, AnnPlayer + 1));
    // Another seat's key with this ask's signature; the host's own table's signature as an ask.
    MCCoopSeatAsk stolen = ask;
    stolen.Key = MCCoopSeatKey(first, MCRandomId());
    CHECK(!MCCoopAskSigned(stolen, first, nonce, table.HostKey, AnnPlayer));
    const MCCoopSeatAsk hostsOwn{.Key = table.HostKey, .Signature = table.HostSignature};
    CHECK(!MCCoopAskSigned(hostsOwn, first, nonce, table.HostKey, AnnPlayer));
    CHECK(!MCCoopAskSigned({.Key = key}, first, nonce, table.HostKey, AnnPlayer));
}

/// <summary>
/// Port-only (Redux HD; the workspace's SPEC-coop.md, "Seats and the save"): a campaign's save keeps its seats' keys,
/// which every player of the campaign holds and which seat no one alone: an ask with a seat's key and another's
/// signature, or the seat's player's ask made for another room, is dropped; the seat's player, asking in this room,
/// sits in it.
/// </summary>
TEST_CASE_ISOLATED("game: a co-op room seats a player only by an ask its key signed for the room")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    std::optional<MCTestGame::PinnedSaves> pinned;
    StartRoomGame(pinned);
    HostKeptRoom(PrintPort, ThreeSeats);
    const std::string id = Session().Campaign.Id;
    const std::string ironsideSecret = MCTestGuest::CoopSecretFor(IronsideSeat);
    const std::string ironsideKey = MCCoopSeatKey(id, ironsideSecret);

    // The kept save: each seat's key.
    const std::expected<std::vector<uint8_t>, std::string> kept = MCCoopCampaign::ReadCopy(id);
    REQUIRE(kept.has_value());
    CHECK(MCCoopCampaign::Keeps(*kept, ironsideKey));
    CHECK(MCCoopCampaign::Keeps(*kept, MCCoopSeatKey(id)));

    // Kestrel asks with Ironside's key and her own signature, then with Ironside's ask for another room of the campaign:
    // both dropped. Her ask as herself, after them, puts her among the newcomers, Ironside's seat open.
    const std::unique_ptr<Guest> kestrel = JoinRoom(PrintPort, KestrelName);
    const uint32_t hostId = MultiPlayer()->SessionManager->MyPlayerID;
    const std::string newcomerSecret = MCTestGuest::CoopSecretFor(NewcomerKeySeat);
    const MCCoopSeatTable table = Session().TableShown();
    MCCoopSeatAsk stolen = MCCoopSignedAsk(table, newcomerSecret, KestrelName, kestrel->Id());
    stolen.Key = ironsideKey;
    kestrel->AskSeat(hostId, stolen);
    MCCoopSeatTable otherRoom = table;
    otherRoom.Nonce = MCRandomId();
    kestrel->AskSeat(hostId, MCCoopSignedAsk(otherRoom, ironsideSecret, IronsideName, kestrel->Id()));
    // Ironside's ask for this room as another player sends it (a copy of the one his game would send).
    kestrel->AskSeat(hostId, MCCoopSignedAsk(table, ironsideSecret, IronsideName, kestrel->Id() + 1));
    Settle();
    CHECK(!Session().Asked(kestrel->Id()));
    kestrel->AskSeat(hostId, newcomerSecret);
    REQUIRE(SettleUntil([&kestrel] { return Session().Asked(kestrel->Id()); }));
    Settle();
    CHECK(!Session().Campaign.SeatOf(kestrel->Id()).has_value());
    CHECK(!Session().Campaign.Seats[IronsideSeat].Present);
    CHECK_EQ(RoomShown().Coop().Seen().Waiting, std::vector<std::string>{std::string(KestrelName)});

    // Ironside asks, signed for this room: he sits in his seat.
    const std::unique_ptr<Guest> ironside = JoinAndAsk(PrintPort, IronsideName, ironsideSecret);
    CHECK_EQ(Session().Campaign.SeatOf(ironside->Id()), std::optional(IronsideSeat));
    CHECK(!Session().Campaign.SeatOf(kestrel->Id()).has_value());
}

/// <summary>
/// Port-only (Redux HD; the workspace's SPEC-coop.md, "Seats and the save"): a guest asks for a seat only in a room its
/// host's key signed, and, where it keeps a copy of the campaign as new as the room's or newer, only a host seated in
/// that copy; an older copy may predate the host's seat.
/// </summary>
TEST_CASE_ISOLATED("game: a co-op guest asks only in a room its host signed, the host seated in its copy")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    std::optional<MCTestGame::PinnedSaves> pinned;
    StartRoomGame(pinned);
    constexpr std::array<std::string_view, 2> names = {HostName, IronsideName};
    const std::string id = MCTestGuest::KeepCoopCopy(MCSaves::MCCampaign::Original, names, RoomMission);
    const std::expected<std::vector<uint8_t>, std::string> keptFirst = MCCoopCampaign::ReadCopy(id);
    REQUIRE(keptFirst.has_value());
    // The copy a few saves on (an image is the logistics' at its mission).
    constexpr uint32_t CopySerial = 3;
    std::expected<MCCoopCampaign, std::string> copy = MCCoopCampaign::FromImage(*keptFirst);
    REQUIRE(copy.has_value());
    copy->Serial = CopySerial;
    const int32_t mission = std::exchange(GlobalLog()->CurrentMission, copy->Mission);
    const std::expected<std::vector<uint8_t>, std::string> kept = copy->Image();
    GlobalLog()->CurrentMission = mission;
    REQUIRE(kept.has_value());
    const std::expected<MCCoopCopy, std::string> facts = MCCoopCampaign::Facts(*kept);
    REQUIRE(facts.has_value());
    REQUIRE_EQ(facts->Serial, CopySerial);
    const auto room = [&id](uint32_t serial, std::string_view hostSecret, std::string_view campaign = {})
    {
        MCCoopSeatTable table{.CampaignId = campaign.empty() ? id : std::string(campaign), .Serial = serial};
        MCCoopSignTable(table, MCRandomId(), hostSecret);
        return table;
    };

    const std::string ironsideSecret = MCTestGuest::CoopSecretFor(IronsideSeat);
    const std::string strangerSecret = MCTestGuest::CoopSecretFor(NewcomerKeySeat);

    // Ironside, seated in the copy, hosts it: asked, with the copy or none.
    const MCCoopSeatTable ironsides = room(facts->Serial, ironsideSecret);
    CHECK(MCCoopAsksIn(ironsides, *kept));
    CHECK(MCCoopAsksIn(ironsides, {}));

    // The table changed after it was signed, or claiming Ironside's key with a stranger's signature: not asked.
    MCCoopSeatTable changed = ironsides;
    changed.HostSignature[0] ^= 1;
    CHECK(!MCCoopAsksIn(changed, *kept));
    changed = room(facts->Serial, strangerSecret);
    changed.HostKey = ironsides.HostKey;
    CHECK(!MCCoopAsksIn(changed, *kept));

    // A stranger hosting the campaign at the copy's serial or an older one: not asked; at a newer one (the copy may
    // predate its seat), or another campaign, asked.
    CHECK(!MCCoopAsksIn(room(facts->Serial, strangerSecret), *kept));
    CHECK(!MCCoopAsksIn(room(facts->Serial - 1, strangerSecret), *kept));
    CHECK(MCCoopAsksIn(room(facts->Serial + 1, strangerSecret), *kept));
    CHECK(MCCoopAsksIn(room(facts->Serial, strangerSecret, MCRandomId()), *kept));
}

/// <summary>
/// Port-only (Redux HD; the workspace's SPEC-coop.md, "Joining"): a co-op room's LAN words (its session's dwUser1 and
/// dwUser2) read back as its campaign, operation and mission; a match's are 0, and words that aren't a co-op room's
/// (no campaign's number, a number past the lists', another mark) are listed as a match's.
/// </summary>
TEST_CASE("co-op listing: LAN's words carry a co-op room's campaign and mission, read back; a match's say none")
{
    using MCCoopListings::FromLan;
    using MCCoopListings::LanWords;
    using MCCoopListings::MCHosted;
    using MCCoopListings::MCLanWords;

    CHECK(LanWords(std::nullopt) == MCLanWords{});
    CHECK(!FromLan(MCLanWords{}).has_value());

    const MCHosted original{.Planet = 0, .Listing = {.Campaign = "MechCommander", .Operation = 2, .Mission = 3}};
    const MCHosted expansion{
        .Planet = 1, .Listing = {.Campaign = "Desperate Measures", .Operation = MCServiceCoopNumberMost, .Mission = 1}};
    const MCLanWords words = LanWords(original);
    CHECK(words.Mark != 0);
    CHECK(FromLan(words) == std::optional(original.Listing));
    CHECK(FromLan(LanWords(expansion)) == std::optional(expansion.Listing));

    // The second word: the campaign's number (from 1), the operation's and the mission's, a byte each.
    constexpr uint32_t ByteBits = 8;
    const auto facts = [](uint32_t campaign, uint32_t operation, uint32_t mission)
    { return campaign | operation << ByteBits | mission << (2 * ByteBits); };
    CHECK_EQ(words.Facts, facts(1, 2, 3));

    for (const uint32_t wrong :
         {facts(0, 2, 3), facts(5, 2, 3), facts(1, 0, 3), facts(1, 2, 0), facts(1, 100, 3), facts(1, 2, 100)})
    {
        CHECK(!FromLan({.Mark = words.Mark, .Facts = wrong}).has_value());
    }

    CHECK(!FromLan({.Mark = words.Mark + 1, .Facts = words.Facts}).has_value());
}

namespace
{
    /// <summary>
    /// Port-only (Redux HD; the workspace's SPEC-coop.md, "Joining"): the listing tests' rooms' ports (29055-29109 are
    /// other two-game tests').
    /// </summary>
    constexpr std::string_view LanWordsPort = "29110";
    constexpr std::string_view LanListPort = "29476";
    /// <summary>The looks a search on this machine takes for a room's words before giving up (this game's frames between).</summary>
    constexpr int32_t SearchLooks = 200;

    /// <summary>
    /// The words this game's LAN session on <paramref name="probe"/>'s address says, as a search from this machine
    /// reads them, once they read as <paramref name="expected"/>'s room (none: a match's); the last read when they
    /// never do, none when no search finds the session.
    /// </summary>
    std::optional<MCCoopListings::MCLanWords> SearchedWords(MCDirectPlay& probe,
                                                            const std::optional<MCCoopListing>& expected)
    {
        std::optional<MCCoopListings::MCLanWords> words;

        for (int32_t look = 0; look < SearchLooks; look++)
        {
            DPSESSIONDESC2 asked{};
            asked.dwSize = sizeof(asked);
            asked.guidApplication = MultiPlayerAppGuid;
            probe.EnumSessions(
                asked, 0,
                [&words](const DPSESSIONDESC2& session, uint32_t flags)
                {
                    if ((flags & DPESC_TIMEDOUT) == 0)
                    {
                        words = MCCoopListings::MCLanWords{.Mark = session.dwUser1, .Facts = session.dwUser2};
                    }

                    return false;
                },
                DPENUMSESSIONS_AVAILABLE | MCENUMSESSIONS_NOWAIT);

            if (words.has_value() && MCCoopListings::FromLan(*words) == expected)
            {
                break;
            }

            Settle();
        }

        return words;
    }

    /// <summary>A campaign's mission as the lists name it: the campaign's title, its operation's and mission's numbers.</summary>
    MCCoopListing ListingOf(MCSaves::MCCampaign campaign, std::optional<int32_t> mission)
    {
        const MCSaves::MCSave named = MCSaves::ReleaseMission(campaign, mission);
        REQUIRE(named.Read);
        return MCCoopListing{.Campaign = std::string(MCMainMenuModel::TitleOf(campaign)),
                             .Operation = named.Operation,
                             .Mission = named.Mission};
    }
}

/// <summary>
/// Port-only (Redux HD; the workspace's SPEC-coop.md, "Hosting"): the host cancels its co-op room's wait for a guest's
/// files, which drops the mission (MCRoomModel::CancelMission), then chooses the same campaign again: the room is at its
/// mission again, the campaign as it was. Red before: CHOOSE took the room as playing it already, and it could never start.
/// </summary>
TEST_CASE_ISOLATED(
    "game: a co-op room whose mission the host cancelled is at it again once its campaign is chosen again")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    const MCTestGame::KeepPrefs keptPrefs;
    std::optional<MCTestGame::PinnedSaves> pinned;
    StartRoomGame(pinned);
    HostKeptRoom(CancelledMissionPort, TwoSeats);
    MCRoomModel& room = GlobalLog()->Room;
    const std::optional<MCCoopChoice> plays = MCChooseCampaignModel::RoomsChoice();
    REQUIRE(plays.has_value());
    const std::string mission = room.LoadedMission;
    const std::string id = Session().Campaign.Id;
    REQUIRE(room.HasMission());
    const std::unique_ptr<Guest> ironside =
        JoinAndAsk(CancelledMissionPort, IronsideName, MCTestGuest::CoopSecretFor(IronsideSeat));
    REQUIRE_EQ(Session().Campaign.SeatOf(ironside->Id()), std::optional(IronsideSeat));

    // The campaign the room holds is ahead of this game's copy on disk, as one taken over may be.
    Session().Campaign.Serial++;
    const uint32_t serial = Session().Campaign.Serial;
    const auto nonce = Session().TableShown().Nonce;
    room.CancelMission();
    Settle();
    REQUIRE(!room.HasMission());
    CHECK(MCChooseCampaignModel::Host(*plays));
    Settle();
    CHECK(room.HasMission());
    CHECK_EQ(room.LoadedMission, mission);
    CHECK_EQ(Session().Campaign.Id, id);
    CHECK_EQ(Session().Campaign.Serial, serial);
    CHECK(Session().TableShown().Nonce == nonce);
    CHECK_EQ(Session().Campaign.SeatOf(ironside->Id()), std::optional(IronsideSeat));
}

/// <summary>
/// Port-only (Redux HD; the workspace's SPEC-coop.md, "Joining"): a LAN room's host says its co-op campaign in its
/// session, as a search on this machine reads it: none in a match's room (the words 0, as before co-op); the kept
/// campaign's title and the mission it stands before once it's hosted; the new one's as CHANGE switches campaign.
/// </summary>
TEST_CASE_ISOLATED("game: a LAN co-op room's session says its campaign and mission to LAN's search, a match's none")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    std::optional<MCTestGame::PinnedSaves> pinned;
    StartRoomGame(pinned);
    const std::string kept = MCTestGuest::KeepCoopCopy(MCSaves::MCCampaign::Original, ThreeSeats, RoomMission);
    MCTestGuest::OpenLan();
    const std::string address = std::format(HostAddressFormat, LanWordsPort);
    MCTestGuest::HostFromLan(address, HostName, RoomGameName, RoomPlayers);
    REQUIRE(SettleUntil(MCTestGuest::InRoom));
    MCDirectPlay probe;
    REQUIRE_EQ(MCTestGuest::Connect(probe, address), uint32_t{DP_OK});

    // A match's room: its words 0.
    std::optional<MCCoopListings::MCLanWords> words = SearchedWords(probe, std::nullopt);
    REQUIRE(words.has_value());
    CHECK(*words == MCCoopListings::MCLanWords{});

    // The kept campaign hosted: MechCommander, the mission it stands before.
    REQUIRE(MCCoopSession::HostInRoom(MCSaves::StartFileOf(MCSaves::MCCampaign::Original), kept));
    const MCCoopListing original = ListingOf(MCSaves::MCCampaign::Original, RoomMission);
    words = SearchedWords(probe, original);
    REQUIRE(words.has_value());
    CHECK(MCCoopListings::FromLan(*words) == std::optional(original));

    // CHANGE: a new campaign on the expansion, at its first mission.
    REQUIRE(MCCoopSession::HostInRoom(MCSaves::StartFileOf(MCSaves::MCCampaign::Expansion), std::nullopt));
    const MCCoopListing expansion = ListingOf(MCSaves::MCCampaign::Expansion, std::nullopt);
    CHECK(expansion != original);
    words = SearchedWords(probe, expansion);
    REQUIRE(words.has_value());
    CHECK(MCCoopListings::FromLan(*words) == std::optional(expansion));
}

namespace
{
    /// <summary>
    /// The host's game (the peer's) for the LAN list's test: Fox hosts the campaign kept with Ironside, Ironside (on
    /// this game's side) seated by key, until the guest is done.
    /// </summary>
    void HostForTheList(const std::filesystem::path& folder, std::string_view port)
    {
        std::optional<MCTestGame::PinnedSaves> pinned;
        REQUIRE(MCTestGame::StartLogistics([&pinned] { pinned.emplace(); }));
        HostKeptRoom(port, TwoSeats);
        const std::unique_ptr<Guest> ironside =
            JoinAndAsk(port, IronsideName, MCTestGuest::CoopSecretFor(IronsideSeat));
        MCTwoGames::Say(folder / HostingSignal, "1");
        MCTwoGames::PlayTo("the guest done", [&folder] { return std::filesystem::exists(folder / DoneSignal); });
    }

    /// <summary>
    /// The guest's game (this test's) for the LAN list's test: Fox's room listed as co-op, its page naming its campaign,
    /// mission and players (saved at the frames' window with --coop-list-shots 1); JOIN GAME joins it, its room the
    /// co-op campaign's.
    /// </summary>
    void ListAndJoin(std::string_view port)
    {
        MCScratchFolder folder("mc_tests_coop_list", port);
        // Before this game opens its sockets, which the peer would hold too.
        MCTestGuest::PeerProcess fox(HostName, {{std::string(FolderOption), MCFileSystem::ToUtf8(folder.Path())},
                                                {std::string(PortOption), std::string(port)}});
        std::optional<MCTestGame::PinnedSaves> pinned;
        StartRoomGame(pinned, MCTestGuest::CoopListShotsOption);
        MCTestGuest::OpenLan();
        MCTwoGames::PlayTo("the host's room", [&folder, &fox]
                           { return std::filesystem::exists(folder.Path() / HostingSignal) || fox.Ended(); });
        REQUIRE(!fox.Ended());

        // Listed as co-op: its campaign, mission and players on its page.
        MCGamesScreen& lan = MCTestGuest::ListOnLan(port, KestrelName);
        CHECK((lan.Seen().Rows == std::vector<std::string>{std::format("{} | 2/3 | Co-op, open", RoomGameName)}));
        lan.PickRow(0);
        Settle();
        const MCCoopListing listed = ListingOf(MCSaves::MCCampaign::Original, RoomMission);
        CHECK((lan.Seen().PickLines ==
               std::vector<std::string>{"On this network", "Co-op: MechCommander",
                                        std::format("Operation {}, Mission {}", listed.Operation, listed.Mission)}));
        CHECK((lan.Seen().PickPlayers == std::vector<std::string>{std::string(HostName), std::string(IronsideName)}));
        Shot("j2-lan-coop", MCTestGuest::CoopListShotsOption);

        // JOIN GAME: the co-op room.
        MCTestGuest::JoinLanRow(lan, 0);
        MCRoomScreen& room = RoomShown();
        MCTwoGames::PlayTo("the co-op room", [&room] { return room.Coop().Seen().Shown; });
        CHECK_EQ(room.Seen().Eyebrow, "LAN · Co-op");
        MCTwoGames::Say(folder.Path() / DoneSignal, "1");
        CHECK(fox.Passed());
    }
}

/// <summary>
/// Port-only (Redux HD; the workspace's SPEC-coop.md, "Joining"): LAN lists another game's co-op room as co-op
/// ("Co-op, open" under NOW), its page naming its campaign and the mission it stands before, and its players; JOIN GAME
/// joins it as any game, into the co-op room. With --coop-list-shots 1 and --shots <folder> the list with the room
/// picked is saved at 1920x1080 (the frames' j2).
/// </summary>
TEST_CASE_ISOLATED("game: LAN lists a co-op room as co-op, its campaign and mission on its page, and JOIN joins it")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    if (const auto folder = MCTest::Option(FolderOption); folder.has_value())
    {
        const auto port = MCTest::Option(PortOption);
        REQUIRE(port.has_value());
        HostForTheList(MCFileSystem::FromUtf8(*folder), *port);
        return;
    }

    ListAndJoin(LanListPort);
}

/// <summary>
/// Port-only (Redux HD; the release 16 review): a co-op host buys a part on PURCHASING and readies (BEGIN MISSION) in one
/// frame, the seat's change not yet sent: readying sends it, which reads the seat back and puts its drop back, and the
/// drop keeps its units, still ready. The drop was locked first and refused its units going back: the player stayed
/// ready with nothing in the drop (a guest the same, the host's answer to its order coming after its READY).
/// </summary>
TEST_CASE_ISOLATED("game: a co-op host who buys and readies in one frame keeps its drop, ready")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    const MCTestGame::KeepPrefs keptPrefs;
    std::optional<MCTestGame::PinnedSaves> pinned;
    StartRoomGame(pinned);
    HostKeptRoom(ReadyBuyPort, TwoSeats);
    BeginLonePlanning();

    // A part bought as PURCHASING buys it (the seat's change sent at the frame's end).
    MCTestGame::StockStore(LoneStock);
    const std::vector<std::shared_ptr<MCLogInventoryItem>> store = MCStore::ListedParts();
    const int32_t points = ResourcePoints;
    const auto part = std::ranges::find_if(
        store, [points](const std::shared_ptr<MCLogInventoryItem>& item)
        { return item->Count != 0 && MasterComponentList[item->MasterID].ResourcePoints <= points; });
    REQUIRE(part != store.end());
    std::shared_ptr<MCLogInventoryItem> spare;
    REQUIRE(MCPlanningActions::BuyParts(**part, 1, MasterComponentList[(*part)->MasterID].ResourcePoints, spare)
                .has_value());

    // In the same frame, units dropped and READY.
    std::vector<std::shared_ptr<MCLogPart>> units = MCDeploy::ReadyUnits();
    std::erase_if(units, [](const std::shared_ptr<MCLogPart>& unit)
                  { return MCDeploy::CantDrop(*unit) != MCDeploy::MCRefusal::None; });
    REQUIRE(!units.empty());
    units.resize(std::min(units.size(), ReadyUnits));

    for (const std::shared_ptr<MCLogPart>& unit : units)
    {
        REQUIRE(MCDeploy::Lift(*unit) == MCDeploy::MCRefusal::None);
        REQUIRE(MCDeploy::Send(*unit, std::nullopt) == MCDeploy::MCRefusal::None);
    }

    MCDeploy::CountTons();
    const int32_t tons = CurDeployTonnage;
    REQUIRE(tons > 0);
    const uint32_t revision = Session().Revision;
    const uint64_t replaced = MCPlanningActions::Replaced();
    REQUIRE(MCDeploy::Begin() == MCDeploy::MCBegin::Ready);

    // The seat sent as it is, its lists and drop left alone: its units in it, ready.
    CHECK(Session().Revision > revision);
    CHECK_EQ(MCPlanningActions::Replaced(), replaced);
    CHECK(MCDeploy::Locked());
    CHECK_EQ(CurDeployTonnage, tons);

    size_t dropped = 0;

    for (size_t slot = 0; slot < MCDeploy::Slots; slot++)
    {
        dropped += MCDeploy::SlotUnit(slot) != nullptr ? 1 : 0;
    }

    CHECK_EQ(dropped, units.size());
}

/// <summary>
/// Port-only (Redux HD; the release 16 review): a co-op player's drop is told to the other players as each unit goes
/// into it (dragged onto a slot, or sent to a lance) and as one refused over another takes that one out: the tons and
/// units they weigh the team's pool by are the drop's. Only a drop that counted its tons again was told: a guest's
/// units placed showed the host the team's pool without them.
/// </summary>
TEST_CASE_ISOLATED("game: a co-op player's drop is told to the others as each unit goes in or out")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    const MCTestGame::KeepPrefs keptPrefs;
    std::optional<MCTestGame::PinnedSaves> pinned;
    StartRoomGame(pinned);
    HostKeptRoom(DropToldPort, TwoSeats);
    BeginLonePlanning();
    std::vector<std::shared_ptr<MCLogPart>> units = MCDeploy::ReadyUnits();
    std::erase_if(units, [](const std::shared_ptr<MCLogPart>& unit)
                  { return MCDeploy::CantDrop(*unit) != MCDeploy::MCRefusal::None; });
    REQUIRE(units.size() >= ReadyUnits);
    const MCMultiPlayer& game = *MultiPlayer();
    const auto told = [&game](int32_t units)
    { return game.CoopDropSent == std::optional(std::tuple(CurDeployTonnage, units, false)); };

    // The first unit sent to a lance (READY AREA's right click), then taken out again.
    REQUIRE(MCDeploy::Lift(*units[0]) == MCDeploy::MCRefusal::None);
    REQUIRE(MCDeploy::Send(*units[0], std::nullopt) == MCDeploy::MCRefusal::None);
    REQUIRE(CurDeployTonnage > 0);
    CHECK(told(1));
    const std::optional<size_t> slot = MCDeploy::SlotOf(*units[0]);
    REQUIRE(slot.has_value());
    REQUIRE(MCDeploy::TakeOut(*slot));
    CHECK(told(0));

    // Dragged onto the slot.
    REQUIRE(MCDeploy::Lift(*units[0]) == MCDeploy::MCRefusal::None);
    REQUIRE(MCDeploy::Place(*units[0], *slot) == MCDeploy::MCRefusal::None);
    CHECK(told(1));

    // The second dragged over it, too heavy for what's left: the first out, the second not in.
    const int32_t limit = std::exchange(MaxDeployTonnage, static_cast<int32_t>(units[1]->CurTonnage) - 1);
    REQUIRE(MCDeploy::Lift(*units[1]) == MCDeploy::MCRefusal::None);
    CHECK(MCDeploy::Place(*units[1], *slot) == MCDeploy::MCRefusal::TooHeavy);
    MCDeploy::Unlift(*units[1]);
    MaxDeployTonnage = limit;
    CHECK_EQ(CurDeployTonnage, 0);
    CHECK(told(0));
}

namespace
{
    /// <summary>
    /// Fox's room on <paramref name="port"/> with Ironside in its seat, its planning begun (BRIEFING): Ironside's game,
    /// which keeps the drops and the answers it is sent. <paramref name="onTheWay"/> runs with it before the briefing
    /// shows.
    /// </summary>
    std::unique_ptr<Guest> PlanWithIronside(std::string_view port, const std::function<void(Guest&)>& onTheWay = {})
    {
        HostKeptRoom(port, TwoSeats);
        MCRoomScreen& room = RoomShown();
        std::unique_ptr<Guest> ironside = JoinAndAsk(port, IronsideName, MCTestGuest::CoopSecretFor(IronsideSeat));
        REQUIRE_EQ(Session().Campaign.SeatOf(ironside->Id()), std::optional(IronsideSeat));
        ironside->Watch(MCMPMessageType::CoopDrop);
        ironside->Watch(MCMPMessageType::CoopUnready);
        REQUIRE(SettleUntil([&room] { return room.Coop().Seen().CanBegin; }));
        room.PressBegin();

        if (onTheWay)
        {
            onTheWay(*ironside);
        }

        REQUIRE(SettleUntil([] { return MCCampaignMenu::Shown() && !MCScreenChange::Running(); }));
        return ironside;
    }

    /// <summary>
    /// This game made a guest in the planning of <paramref name="host"/>'s, while it lives: its orders, drop and READY go
    /// to that game. (No frame is drawn meanwhile: only the messages are at issue.)
    /// </summary>
    class MCAsGuestOf
    {
    public:
        explicit MCAsGuestOf(const Guest& host)
            : _Host(std::exchange(MultiPlayer()->HostID, host.Id()))
            , _Server(std::exchange(MultiPlayer()->ServerID, host.Id()))
            , _SessionServer(std::exchange(MultiPlayer()->SessionManager->ServerID, host.Id()))
        {
            MultiPlayer()->IsHost = false;
            Session().Hosting = false;
        }

        ~MCAsGuestOf()
        {
            Session().Hosting = true;
            MultiPlayer()->IsHost = true;
            MultiPlayer()->HostID = _Host;
            MultiPlayer()->ServerID = _Server;
            MultiPlayer()->SessionManager->ServerID = _SessionServer;
        }

        MCAsGuestOf(const MCAsGuestOf&) = delete;
        MCAsGuestOf& operator=(const MCAsGuestOf&) = delete;

    private:
        uint32_t _Host;
        uint32_t _Server;
        uint32_t _SessionServer;
    };

    /// <summary>The first of this player's units that can drop, sent into it (to <paramref name="group"/>): its slot.</summary>
    size_t DropOne(std::optional<size_t> group = std::nullopt)
    {
        std::vector<std::shared_ptr<MCLogPart>> units = MCDeploy::ReadyUnits();
        std::erase_if(units, [](const std::shared_ptr<MCLogPart>& unit)
                      { return MCDeploy::CantDrop(*unit) != MCDeploy::MCRefusal::None; });
        REQUIRE(!units.empty());
        REQUIRE(MCDeploy::Lift(*units.front()) == MCDeploy::MCRefusal::None);
        REQUIRE(MCDeploy::Send(*units.front(), group) == MCDeploy::MCRefusal::None);
        const std::optional<size_t> slot = MCDeploy::SlotOf(*units.front());
        REQUIRE(slot.has_value());
        return *slot;
    }

    /// <summary>The guest's drop told (one unit of <paramref name="tons"/>), ready or not, as its game tells it.</summary>
    void GuestDrop(Guest& guest, int32_t tons, bool ready)
    {
        const uint32_t host = MultiPlayer()->SessionManager->MyPlayerID;
        MCMPCoopDropMessage drop{};
        drop.Header = PlainHeader(MCMPMessageType::CoopDrop);
        drop.Tons = tons;
        drop.Units = 1;
        drop.Ready = ready ? 1 : 0;
        guest.SendTo(host, drop);

        if (ready)
        {
            const std::shared_ptr<MCFidpPlayer> player = MultiPlayer()->SessionManager->GetPlayer(guest.Id());
            REQUIRE(player != nullptr);
            MCMPPlayerCheckInMessage checkIn{};
            checkIn.Header = PlainHeader(MCMPMessageType::ReadyForBattle);
            checkIn.CheckInId = static_cast<int8_t>(player->PlayerNumber);
            guest.SendTo(host, checkIn);
        }

        REQUIRE(SettleUntil([&guest, tons] { return MultiPlayer()->CoopDropTons[guest.Id()] == tons; }));
        Settle();
    }

    /// <summary>The guest's word of CoopUnready: its ask, or (as the host) its answer.</summary>
    void GuestUnready(Guest& guest)
    {
        MCMPLongMessage word{};
        word.Header = PlainHeader(MCMPMessageType::CoopUnready);
        guest.SendTo(MultiPlayer()->SessionManager->MyPlayerID, word);
        Settle();
    }

    /// <summary>Whether player <paramref name="id"/> is ready on this (the host's) game.</summary>
    bool CheckedIn(uint32_t id)
    {
        return std::ranges::contains(MultiPlayer()->PlayerCheckedIn, static_cast<int32_t>(id));
    }

    /// <summary>BEGIN MISSION pressed: CLASSIC's by a click on its picture, the remade one's press.</summary>
    void PressBeginMission()
    {
        MCCampaignScreen& screen = *MCCampaignMenu::Screen();
        const MCOptionalRef<MCCampaignClassic> classic = screen.Classic();

        if (!classic.has_value())
        {
            screen.PressBegin();
            Settle();
            return;
        }

        constexpr float Middle = 0.5f;
        constexpr uint8_t LeftButton = 1;
        constexpr auto Button = MCClassicTokens::Campaign::LaunchClick;
        const Rml::Vector2i window = screen.Layer().Context().GetDimensions();
        const int32_t width = MCRmlClassic::ScreenWidth + classic->get().Extra();
        const MCRmlClassic::MCView view = MCRmlClassic::ViewOf(window.x, window.y, width);
        const float stageX =
            Middle * static_cast<float>(Button.Left + Button.Right) + static_cast<float>(classic->get().Extra());
        const float stageY = Middle * static_cast<float>(Button.Top + Button.Bottom);
        const auto x = static_cast<float>(view.X + stageX * view.Width / width);
        const auto y = static_cast<float>(view.Y + stageY * view.Height / MCRmlClassic::ScreenHeight);
        MCScreenInput::PixelMove(x, y, PressFrame);
        MCScreenInput::PixelButton(LeftButton, true, x, y, PressFrame);
        MCScreenInput::PixelButton(LeftButton, false, x, y, PressFrame);
        Settle();
    }

    /// <summary>
    /// The host readies with all the mission's weight, then picks again in <paramref name="style"/>'s BRIEFING: its drop
    /// unlocked and told not ready, a lighter one leaves the guest its tons, and the mission starts once both are ready.
    /// </summary>
    /// <param name="switches">F7 pressed between each press and the next, and in the mission's start's own frame.</param>
    void HostPicksAgain(std::string_view port, MCInterfaceStyle style, bool switches = false)
    {
        MCTestGame::BootOptions.MenusStyle = style;
        const MCTestGame::KeepPrefs keptPrefs;
        std::optional<MCTestGame::PinnedSaves> pinned;
        StartRoomGame(pinned);
        const std::unique_ptr<Guest> ironside = PlanWithIronside(port);
        MCMultiPlayer& game = *MultiPlayer();
        const uint32_t me = game.SessionManager->MyPlayerID;
        const std::string shot = style == MCInterfaceStyle::Classic ? "classic" : "remade";
        const size_t slot = DropOne();
        const auto switchLook = [switches]
        {
            if (!switches)
            {
                return;
            }

            const bool classic = MCMenusStyle::Classic();
            MCScreenInput::RealKey(SDL_SCANCODE_F7);
            CHECK_EQ(MCCampaignMenu::Screen()->get().Classic().has_value(), !classic);
        };

        MaxDeployTonnage = CurDeployTonnage;
        Settle();
        Shot(std::format("{} 1 not ready", shot));

        // All the tons the host's, ready: the guest has none to drop.
        PressBeginMission();
        REQUIRE(MCDeploy::Locked());
        REQUIRE(CheckedIn(me));
        Shot(std::format("{} 2 ready", shot));
        switchLook();
        CHECK(MCDeploy::Locked());
        CHECK(CheckedIn(me));

        // Pressed again: not ready, the drop the player's to change, the guest told.
        PressBeginMission();
        CHECK(!MCDeploy::Locked());
        CHECK(!CheckedIn(me));
        REQUIRE(!ironside->Watched(MCMPMessageType::CoopDrop).empty());
        CHECK_EQ(ReadLinkupMessage<MCMPCoopDropMessage>(ironside->Watched(MCMPMessageType::CoopDrop).back()).Ready, 0);
        switchLook();
        CHECK(!MCDeploy::Locked());
        REQUIRE(MCDeploy::TakeOut(slot));
        MaxDeployTonnage += GuestDropTons;
        DropOne();

        // The guest ready with the tons left, then the host again: the mission starts.
        GuestDrop(*ironside, GuestDropTons, true);
        REQUIRE(CheckedIn(ironside->Id()));
        CHECK(!game.PrepareScenarioReceived);

        if (switches)
        {
            // The start in the switch's own frame.
            MCMenusStyle::Press();
            MCCampaignMenu::Screen()->get().PressBegin();
            Settle();
        }
        else
        {
            PressBeginMission();
        }

        CHECK(game.PrepareScenarioReceived);
    }
}

/// <summary>
/// SPEC-mco-hosting.md's "REMOVE" in co-op's planning: a right-click on Ironside's name asks, and REMOVE takes them out;
/// the planning goes on, their seat and company still the campaign's, in the save too.
/// </summary>
TEST_CASE_ISOLATED("game: a co-op guest the host removes in the planning leaves their company in the campaign's save")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    const MCTestGame::KeepPrefs keptPrefs;
    std::optional<MCTestGame::PinnedSaves> pinned;
    StartRoomGame(pinned);
    const std::unique_ptr<Guest> ironside = PlanWithIronside(RemovedPort);
    const uint32_t id = ironside->Id();
    const std::string company = BooksOfSeat(IronsideSeat);
    const std::vector<uint8_t> save = SaveHeld();
    REQUIRE(!save.empty());
    Rml::ElementList players;
    MCCampaignMenu::Screen()->get().Document()->get().QuerySelectorAll(players, ".players .player");
    const auto name = std::ranges::find_if(
        players, [](Rml::Element* player)
        { return player->IsVisible(true) && player->QuerySelector("span")->GetInnerRML() == IronsideName; });
    REQUIRE(name != players.end());
    MCRemadeTest::ClickOn(**name, SDL_BUTTON_RIGHT);
    CHECK_EQ(MCRemadeTest::Asked(), std::string("Remove Ironside from the game? They can't come back for 10 minutes."));
    MCRemadeTest::Answer(true);
    REQUIRE(SettleUntil([&] { return ironside->Lost() && MultiPlayer()->SessionManager->GetPlayer(id) == nullptr; }));
    Settle();
    CHECK(MCCampaignMenu::Shown());
    REQUIRE_EQ(Session().Campaign.Seats.size(), TwoSeats.size());
    CHECK_EQ(BooksOfSeat(IronsideSeat), company);
    CHECK((SaveHeld() == save));
}

/// <summary>
/// Port-only (Redux HD; the release 16 review): a ready co-op player presses BEGIN MISSION again to pick again, till the
/// mission starts. It stayed down: a player ready with all the mission's weight left a teammate none to be ready with,
/// and neither could start the mission nor change the drop.
/// </summary>
TEST_CASE_ISOLATED("game: a ready co-op player presses BEGIN MISSION again to pick again")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    HostPicksAgain(PickAgainPort, MCInterfaceStyle::Modern);
}

/// <summary>The same on CLASSIC's BRIEFING, whose button comes up.</summary>
TEST_CASE_ISOLATED("game: a ready co-op player presses CLASSIC's BEGIN MISSION again to pick again")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    HostPicksAgain(PickAgainClassicPort, MCInterfaceStyle::Classic);
}

/// <summary>
/// Port-only (Redux HD): a ready co-op player's BRIEFING keeps REPAIR ALL and REFIT ALL dark on the 'Mech shown, a click
/// on them nothing, as its cards are held; picked again, both light and REPAIR ALL repairs it. They mended the 'Mech and
/// took it out of the drop the others wait on, with no way to put it back.
/// </summary>
TEST_CASE_ISOLATED("game: a ready co-op player's BRIEFING repairs and refits nothing till they pick again")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    const MCTestGame::KeepPrefs keptPrefs;
    std::optional<MCTestGame::PinnedSaves> pinned;
    StartRoomGame(pinned);
    const std::unique_ptr<Guest> ironside = PlanWithIronside(ReadyMendPort);
    MCCampaignScreen& screen = MCCampaignMenu::Screen()->get();
    ResourcePoints = PlentyOfPoints;
    // 16:9: a narrower window has the chat in the 'Mech's row's place.
    constexpr int32_t WindowWidth = 1920;
    constexpr int32_t WindowHeight = 1080;
    REQUIRE(MCMenusPictures::SetWindowPixels(*MCInput::Display(), WindowWidth, WindowHeight));
    Settle();

    // The force 'Mech BRIEFING shows, its armour halved and a part of it damaged, in the drop.
    const std::shared_ptr<MCLogPart> shown = screen.PickedUnit();
    const std::vector<std::shared_ptr<MCLogMech>>& force = GlobalLog()->ForceMechList->Mechs;
    const auto found = std::ranges::find_if(force, [&shown](const auto& in) { return in == shown; });
    REQUIRE(found != force.end());
    const std::shared_ptr<MCLogMech> mech = *found;

    for (MCLogMech::ArmorPoints& armor : mech->Armor)
    {
        armor.CurArmor = static_cast<uint8_t>(armor.MaxArmor / 2);
    }

    const std::vector<MCMechBay::MCFittedCopy> fitted = MCMechBay::FittedCopies(*mech);
    REQUIRE(!fitted.empty());
    fitted.front().Copy->Hits = 1;
    mech->TakeArrivalState();
    REQUIRE((MCMechBay::StructureDamaged(*mech) && MCMechBay::ItemsDamaged(*mech)));
    REQUIRE(MCDeploy::Lift(*mech) == MCDeploy::MCRefusal::None);
    REQUIRE(MCDeploy::Send(*mech, std::nullopt) == MCDeploy::MCRefusal::None);
    const std::optional<size_t> slot = MCDeploy::SlotOf(*mech);
    REQUIRE(slot.has_value());
    Settle();
    // Its slot's card with the keys: its row under the groups.
    Rml::Element* card = MCRemadeTest::Find(screen, std::format("slot{}", *slot));
    REQUIRE((card != nullptr && card->Focus(true)));
    Settle();
    REQUIRE(screen.PickedUnit() == mech);
    const auto button = [&screen](const char* selector) -> Rml::Element&
    {
        Rml::Element* foot = MCRemadeTest::Find(screen, "bf-foot");
        REQUIRE(foot != nullptr);
        Rml::Element* found = foot->QuerySelector(selector);
        REQUIRE(found != nullptr);
        REQUIRE(found->IsVisible(true));
        return *found;
    };

    CHECK(!button(".repair").IsClassSet("dark"));
    CHECK(!button(".refit").IsClassSet("dark"));

    const auto unmended = [&mech, slot]
    {
        CHECK(MCDeploy::SlotUnit(*slot) == mech);
        CHECK(MCMechBay::StructureDamaged(*mech));
        CHECK(MCMechBay::ItemsDamaged(*mech));
        CHECK_EQ(ResourcePoints, PlentyOfPoints);
        CHECK(!MCRmlDialogs::Shown());
    };

    // Ready: a click on either nothing, in BEGIN MISSION's own frame (not dark yet) and after, both dark.
    screen.PressBegin();
    REQUIRE(MCDeploy::Locked());

    for (const char* selector : {".repair", ".refit"})
    {
        const MCTest::Scope scope{selector};
        CHECK(!button(selector).IsClassSet("dark"));
        button(selector).Click();
        unmended();
    }

    Settle();

    for (const char* selector : {".repair", ".refit"})
    {
        const MCTest::Scope scope{selector};
        CHECK(button(selector).IsClassSet("dark"));
        MCTestGuest::RealClickOn(button(selector));
        Settle();
        unmended();
    }

    // Picked again: lit, and REPAIR ALL repairs it, out of the drop for it.
    PressBeginMission();
    REQUIRE(!MCDeploy::Locked());
    CHECK(!button(".repair").IsClassSet("dark"));
    CHECK(!button(".refit").IsClassSet("dark"));
    MCTestGuest::RealClickOn(button(".repair"));
    Settle();
    CHECK(!MCMechBay::StructureDamaged(*mech));
    CHECK(MCDeploy::SlotUnit(*slot) == nullptr);
}

/// <summary>
/// Port-only (SPEC-menus.md's INTERFACE STYLE): ready in one look, F7, and picked again in the other; the mission's start
/// in a switch's own frame.
/// </summary>
TEST_CASE_ISOLATED("game: a co-op player ready in one look picks again in the other, from CLASSIC")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    HostPicksAgain(PickAgainFromClassicPort, MCInterfaceStyle::Classic, true);
}

/// <summary>The same from MODERN.</summary>
TEST_CASE_ISOLATED("game: a co-op player ready in one look picks again in the other, from MODERN")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    HostPicksAgain(PickAgainFromModernPort, MCInterfaceStyle::Modern, true);
}

/// <summary>
/// Port-only (Redux HD; the release 16 review): the other order: the guest ready first with all the weight asks the host
/// to pick again, which answers with its check-in cleared; with a lighter drop both are ready and the mission starts. An
/// ask that comes after the start was sent gets no answer, and changes nothing: the guest's drop goes as every game has
/// it.
/// </summary>
TEST_CASE_ISOLATED("game: a ready co-op guest picks again till the host starts the mission, not after")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    const MCTestGame::KeepPrefs keptPrefs;
    std::optional<MCTestGame::PinnedSaves> pinned;
    StartRoomGame(pinned);
    const std::unique_ptr<Guest> ironside = PlanWithIronside(GuestPicksAgainPort);
    MCMultiPlayer& game = *MultiPlayer();
    const auto answers = [&ironside] { return ironside->Watched(MCMPMessageType::CoopUnready).size(); };
    DropOne();
    MaxDeployTonnage = CurDeployTonnage + GuestDropTons;
    GuestDrop(*ironside, MaxDeployTonnage, true);
    REQUIRE(CheckedIn(ironside->Id()));
    REQUIRE(!MCDeploy::CanBegin());

    // Its ask answered, the guest no longer ready; with its lighter drop the host can be.
    GuestUnready(*ironside);
    CHECK_EQ(answers(), size_t{1});
    CHECK(!CheckedIn(ironside->Id()));
    GuestDrop(*ironside, GuestDropTons, false);
    REQUIRE(MCDeploy::CanBegin());
    PressBeginMission();
    CHECK(!game.PrepareScenarioReceived);

    // The guest ready again: the start sent. A late ask changes nothing, nor does the host's own press.
    GuestDrop(*ironside, GuestDropTons, true);
    REQUIRE(game.PrepareScenarioReceived);
    const size_t before = answers();
    GuestUnready(*ironside);
    CHECK_EQ(answers(), before);
    CHECK_EQ(game.CoopDropTons[ironside->Id()], GuestDropTons);
    CHECK(!MCDeploy::PickAgain());
    CHECK(MCDeploy::Locked());
}

namespace
{
    /// <summary>This game made a guest of <paramref name="host"/>'s for good: its leaving is then the host's.</summary>
    void MakeGuestOf(const Guest& host)
    {
        MCMultiPlayer& game = *MultiPlayer();
        game.HostID = host.Id();
        game.ServerID = host.Id();
        game.SessionManager->ServerID = host.Id();
        game.IsHost = false;
        game.IsServer = false;
    }

    /// <summary><paramref name="words"/> as this game's session queues them, from player <paramref name="from"/>.</summary>
    template <typename Words> std::shared_ptr<MCFidpMessage> Queued(Words words, uint32_t from = DPID_SYSMSG)
    {
        auto message = std::make_shared<MCFidpMessage>(0, static_cast<uint32_t>(sizeof(words)));
        message->SetMessageBuffer(LinkupBytes(words));
        message->FromID = from;
        return message;
    }

    /// <summary>
    /// This game told that its host <paramref name="gone"/> (if any) has left and that its session is lost, in one
    /// frame.
    /// </summary>
    void LoseSession(MCOptionalRef<const Guest> gone)
    {
        std::deque<std::shared_ptr<MCFidpMessage>>& messages = MultiPlayer()->SessionManager->SystemMessages;

        if (gone.has_value())
        {
            messages.push_back(Queued(DPMSG_DESTROYPLAYERORGROUP{
                .dwType = DPSYS_DESTROYPLAYERORGROUP, .dwPlayerType = DPPLAYERTYPE_PLAYER, .dpId = gone->get().Id()}));
        }

        messages.push_back(Queued(DPMSG_GENERIC{.dwType = DPSYS_SESSIONLOST}));
        MCTestGuest::Step();
    }

    /// <summary>
    /// Fox's and Ironside's co-op mission on <paramref name="port"/> begun, both ready, its load yet to come: Ironside's
    /// game, this one the guest from here on.
    /// </summary>
    std::unique_ptr<Guest> BeginAsGuestOfIronside(std::string_view port)
    {
        std::unique_ptr<Guest> ironside = PlanWithIronside(port);
        DropOne();
        MaxDeployTonnage = CurDeployTonnage + GuestDropTons;
        GuestDrop(*ironside, GuestDropTons, true);
        MCCampaignMenu::Screen()->get().PressBegin();
        REQUIRE(SettleUntil([] { return MultiPlayer()->PrepareScenarioReceived; }));
        REQUIRE(Scenario() == nullptr);
        MakeGuestOf(*ironside);
        return ironside;
    }

    /// <summary>Whether this game is back at the LAN games, a line over them.</summary>
    bool BackAtLanGames()
    {
        return MCTestGuest::OnLan() && !MCTestGuest::DialogText().empty();
    }

    /// <summary>The mission lost before its load loads on, and ends at the LAN games, saying <paramref name="line"/>.</summary>
    void LoadsOnToLanGames(std::string_view line)
    {
        REQUIRE(SettleUntil(BackAtLanGames));
        Settle();
        CHECK(MCTestGuest::OnLan());
        CHECK(Scenario() == nullptr);
        CHECK_EQ(MCTestGuest::DialogText(), line);
    }

    /// <summary>What this game says over the games once Ironside's is lost.</summary>
    std::string LostIronside()
    {
        return std::format("Lost the connection to {}'s game.", IronsideName);
    }
}

/// <summary>
/// Port-only (Redux HD; the workspace's SPEC-coop.md, "Leaving"): a co-op guest told in one frame that its planning's
/// host has left and that the session is lost (the game that takes it over goes as well, its planning ended too) goes
/// back to the LAN games, told who left. Red before: the loss was acted on in the session the leave had this game
/// leave, which has no players to ask (an assertion). The last change its host told, a moment before, is in its copy.
/// </summary>
TEST_CASE_ISOLATED("game: a co-op planning whose host leaves as the session is lost ends at the LAN games, saying who")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    const MCTestGame::KeepPrefs keptPrefs;
    std::optional<MCTestGame::PinnedSaves> pinned;
    StartRoomGame(pinned);
    const std::unique_ptr<Guest> ironside = PlanWithIronside(HostGoneAndLostPort);
    MakeGuestOf(*ironside);
    Session().Hosting = false;
    const std::string id = Session().Campaign.Id;
    MCCoopHostSide::MCHostsGame host;
    host.Change([] { ResourcePoints++; });
    host.TellWhole();
    const std::expected<std::vector<uint8_t>, std::string> told = Session().HeldSave();
    REQUIRE(told.has_value());
    CHECK(MCCoopCampaign::ReadCopy(id) != told);
    LoseSession(*ironside);
    REQUIRE(SettleUntil(BackAtLanGames));
    Settle();
    CHECK(MCTestGuest::OnLan());
    CHECK_EQ(MCTestGuest::DialogText(), std::format("{} has left the game.", IronsideName));
    CHECK(MCCoopCampaign::ReadCopy(id) == told);
}

namespace
{
    /// <summary>
    /// Fox's co-op planning on <paramref name="port"/> in INTERFACE STYLE <paramref name="style"/>, Ironside's game gone
    /// as START is pressed: it goes on, the chat saying once who left.
    /// </summary>
    void LosesGuestAtStart(MCInterfaceStyle style, std::string_view port)
    {
        if (!MCTestGame::Available())
        {
            return;
        }

        const MCTestGame::KeepPrefs keptPrefs;
        MCTestGame::BootOptions.MenusStyle = style;
        std::optional<MCTestGame::PinnedSaves> pinned;
        StartRoomGame(pinned);
        PlanWithIronside(port, [](Guest& ironside) { MCTestGuest::GoneBeforeBriefing(ironside); });
        REQUIRE_EQ(MCCampaignMenu::Screen()->get().Classic().has_value(), style == MCInterfaceStyle::Classic);
        MCTestGuest::PlanningGoesOn();
        CHECK(MCCoopSession::Playing());
        CHECK_EQ(std::ranges::count(MCChatView::Read(MultiPlayer()->Chat),
                                    std::format("{} has left the game.", IronsideName), &MCChatView::MCLine::Text),
                 1);
    }
}

/// <summary>
/// Port-only (Redux HD): a co-op guest whose game goes as START is pressed, before the briefing shows: the planning goes
/// on without them, the chat saying who left, as once it is up.
/// </summary>
TEST_CASE_ISOLATED("game: a co-op planning goes on when a guest's game goes as its host presses START")
{
    LosesGuestAtStart(MCInterfaceStyle::Modern, GuestGoneAtStartPort);
}

/// <summary>The same through CLASSIC's pages.</summary>
TEST_CASE_ISOLATED("game: a co-op planning goes on when a guest's game goes as its host presses START, in CLASSIC")
{
    LosesGuestAtStart(MCInterfaceStyle::Classic, GuestGoneAtStartClassicPort);
}

/// <summary>
/// Port-only (Redux HD): a co-op host whose game goes there: the planning ends on its guest's game as it would once the
/// briefing is up, back at the LAN games, saying who left.
/// </summary>
TEST_CASE_ISOLATED("game: a co-op planning whose host's game goes at START ends at the LAN games, saying who")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    const MCTestGame::KeepPrefs keptPrefs;
    std::optional<MCTestGame::PinnedSaves> pinned;
    StartRoomGame(pinned);
    HostKeptRoom(HostGoneAtStartPort, TwoSeats);
    MCRoomScreen& room = RoomShown();
    const std::unique_ptr<Guest> ironside =
        JoinAndAsk(HostGoneAtStartPort, IronsideName, MCTestGuest::CoopSecretFor(IronsideSeat));
    REQUIRE(SettleUntil([&room] { return room.Coop().Seen().CanBegin; }));
    room.PressBegin();
    MakeGuestOf(*ironside);
    Session().Hosting = false;
    MCTestGuest::GoneBeforeBriefing(*ironside);
    REQUIRE(SettleUntil(BackAtLanGames));
    Settle();
    CHECK(MCTestGuest::OnLan());
    CHECK(!MCCampaignMenu::Shown());
    CHECK_EQ(MCTestGuest::DialogText(), std::format("{} has left the game.", IronsideName));
}

/// <summary>
/// Port-only (Redux HD; the workspace's SPEC-coop.md, "Leaving"): the same told between the mission's start and its
/// load: the mission loads on and goes back to the LAN games, saying whose game was lost. Red before: the loss ended a
/// mission not made yet (a crash).
/// </summary>
TEST_CASE_ISOLATED(
    "game: a co-op mission whose host leaves as the session is lost, before it loads, goes to the LAN games")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    const MCTestGame::KeepPrefs keptPrefs;
    std::optional<MCTestGame::PinnedSaves> pinned;
    StartRoomGame(pinned);
    const std::unique_ptr<Guest> ironside = BeginAsGuestOfIronside(LoadingGoneAndLostPort);
    LoseSession(*ironside);
    LoadsOnToLanGames(LostIronside());
}

/// <summary>
/// Port-only (Redux HD): the session's loss alone there (this player's own connection gone) does the same. Red before,
/// as the test above.
/// </summary>
TEST_CASE_ISOLATED("game: a mission whose session is lost before it loads goes to the LAN games")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    const MCTestGame::KeepPrefs keptPrefs;
    std::optional<MCTestGame::PinnedSaves> pinned;
    StartRoomGame(pinned);
    const std::unique_ptr<Guest> ironside = BeginAsGuestOfIronside(LoadingLostPort);
    LoseSession(std::nullopt);
    LoadsOnToLanGames(LostIronside());
}

/// <summary>
/// Port-only (Redux HD): the host's word there that it closes its room does the same, saying so. Red before, as the
/// tests above.
/// </summary>
TEST_CASE_ISOLATED("game: a mission whose host closes its room before it loads goes to the LAN games, saying so")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    const MCTestGame::KeepPrefs keptPrefs;
    std::optional<MCTestGame::PinnedSaves> pinned;
    StartRoomGame(pinned);
    const std::unique_ptr<Guest> ironside = BeginAsGuestOfIronside(LoadingClosedPort);
    MCMPLongMessage closed{};
    closed.Header = PlainHeader(MCMPMessageType::RoomEnds);
    closed.Value = std::to_underlying(MCRoomEnd::MCHow::Closed);
    MultiPlayer()->SessionManager->ApplicationMessages.push_back(Queued(closed, ironside->Id()));
    MCTestGuest::Step();
    LoadsOnToLanGames(std::format("{} closed the game.", IronsideName));
}

/// <summary>
/// Port-only (Redux HD; the workspace's SPEC-coop.md, "Leaving"): a co-op mission's host leaving as it loads: this game,
/// its guest's, loads on and goes back to the LAN games, saying whose game was lost. Ironside, whose game the
/// mission waits for, is made the host to it, as in CampaignMenuTests' match whose host leaves. Red before: the game
/// crashed on the planning's way out, whose screens had gone.
/// </summary>
TEST_CASE_ISOLATED("game: a co-op mission whose host leaves as it loads goes back to the LAN games, saying so")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    const MCTestGame::KeepPrefs keptPrefs;
    std::optional<MCTestGame::PinnedSaves> pinned;
    StartRoomGame(pinned);
    std::unique_ptr<Guest> ironside = PlanWithIronside(HostLeavesLoadingPort);
    MCMultiPlayer& game = *MultiPlayer();
    DropOne();
    MaxDeployTonnage = CurDeployTonnage + GuestDropTons;
    GuestDrop(*ironside, GuestDropTons, true);
    PressBeginMission();
    REQUIRE(game.PrepareScenarioReceived);
    REQUIRE(SettleUntil([] { return Scenario() != nullptr && GlobalLog() == nullptr; }));
    REQUIRE(!game.InMission);
    MakeGuestOf(*ironside);
    ironside->Leave();
    REQUIRE(SettleUntil(BackAtLanGames));
    CHECK(Scenario() == nullptr);
    CHECK_EQ(MCTestGuest::DialogText(), LostIronside());
}

namespace
{
    /// <summary>
    /// Port fix (Redux HD): this game, Ironside's guest on <paramref name="port"/>, still in its mission's first turns as
    /// his, quicker, is paused there, everyone's: he goes then, or the session with him
    /// (<paramref name="sessionLost"/>), and the mission ends here as at any other time.
    /// </summary>
    void HostGoneUnderItsPause(std::string_view port, bool sessionLost)
    {
        const MCTestGame::KeepPrefs keptPrefs;
        std::optional<MCTestGame::PinnedSaves> pinned;
        StartRoomGame(pinned);
        const std::unique_ptr<Guest> ironside = PlanWithIronside(port);
        MCMultiPlayer& game = *MultiPlayer();
        DropOne();
        MaxDeployTonnage = CurDeployTonnage + GuestDropTons;
        GuestDrop(*ironside, GuestDropTons, true);
        PressBeginMission();
        REQUIRE(game.PrepareScenarioReceived);
        REQUIRE(SettleUntil([] { return Scenario() != nullptr && GlobalLog() == nullptr; }));
        MakeGuestOf(*ironside);
        const uint32_t me = game.SessionManager->MyPlayerID;
        MCMPStartScenarioMessage start{};
        start.Header = PlainHeader(MCMPMessageType::StartScenario);
        ironside->SendTo(me, start);
        REQUIRE(SettleUntil([&game] { return game.InMission; }));
        MCMPLongMessage pause{};
        pause.Header = PlainHeader(MCMPMessageType::CoopPause);
        pause.Value = 1;
        ironside->SendTo(me, pause);
        REQUIRE(SettleUntil([] { return MCCoopMission::PausedByHost(); }));
        REQUIRE(Scenario()->StartingUp);
        REQUIRE(GamePaused);

        if (sessionLost)
        {
            LoseSession(std::nullopt);
        }
        else
        {
            ironside->Leave();
        }

        CHECK(SettleUntil([] { return Mission()->State != MCMissionState::Scenario; }));
        CHECK(!GamePaused);
        CHECK(!MCCoopMission::PausedByHost());
    }
}

/// <summary>
/// Port fix (Redux HD; the workspace's SPEC-coop.md, "Pause, ending early and marks"): a co-op guest paused by its host in
/// its mission's first turns, the host then gone: the pause goes with him, and the mission ends. Red before: nobody was
/// left to end the pause, and the mission, which ends only once its first turns are over, stood still for good.
/// </summary>
TEST_CASE_ISOLATED("game: a co-op guest paused by its host in the first turns is let go as the host leaves")
{
    if (MCTestGame::Available())
    {
        HostGoneUnderItsPause(PausedHostGonePort, false);
    }
}

/// <summary>Port fix (Redux HD): the same with the session lost, the host's leaving not heard. Red before, as above.</summary>
TEST_CASE_ISOLATED("game: a co-op guest paused by its host in the first turns is let go as the session is lost")
{
    if (MCTestGame::Available())
    {
        HostGoneUnderItsPause(PausedSessionLostPort, true);
    }
}

/// <summary>
/// Port-only (Redux HD; the release 16 review): a ready co-op guest's BEGIN MISSION pressed again asks the host, once,
/// and the drop stays as it was ready till the host's answer: a start on its way finds the drop every game has. The
/// answer gives the drop back; one that comes after the start changes nothing.
/// </summary>
TEST_CASE_ISOLATED("game: a ready co-op guest's drop stays as it is till the host lets it pick again")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    const MCTestGame::KeepPrefs keptPrefs;
    std::optional<MCTestGame::PinnedSaves> pinned;
    StartRoomGame(pinned);
    const std::unique_ptr<Guest> ironside = PlanWithIronside(PickAgainAsGuestPort);
    MCMultiPlayer& game = *MultiPlayer();
    MCSessionManager& manager = *game.SessionManager;
    DropOne();
    MCCampaignScreen& screen = *MCCampaignMenu::Screen();
    screen.PressBegin();
    REQUIRE(MCDeploy::Locked());
    // Ready in one look, its ask made in the other.
    const bool classic = MCMenusStyle::Classic();
    MCScreenInput::RealKey(SDL_SCANCODE_F7);
    REQUIRE_EQ(screen.Classic().has_value(), !classic);
    REQUIRE(MCDeploy::Locked());

    // From here on this game is the guest, Ironside's the host.
    const MCAsGuestOf guest(*ironside);
    const auto asks = [&ironside] { return ironside->Watched(MCMPMessageType::CoopUnready).size(); };
    const auto answer = [&ironside]
    {
        MCMPLongMessage word{};
        word.Header = PlainHeader(MCMPMessageType::CoopUnready);
        HandleAppCoopUnready(ironside->Id(), LinkupBytes(word));
    };

    // Asked once, however often it's pressed; the drop still ready.
    screen.PressBegin();
    screen.PressBegin();
    CHECK(MCDeploy::Locked());

    for (uint64_t until = SDL_GetTicks() + MostAskWaitMs; asks() == 0 && SDL_GetTicks() < until;)
    {
        SDL_Delay(1);
    }

    CHECK_EQ(asks(), size_t{1});

    // The host's answer gives it back. One never asked for changes nothing.
    answer();
    CHECK(!MCDeploy::Locked());
    CHECK(game.CoopDropSent == std::optional(std::tuple(CurDeployTonnage, 1, false)));
    MCDeploy::SetLocked(true);
    answer();
    CHECK(MCDeploy::Locked());

    // The start heard before the answer: the drop goes as it was ready.
    screen.PressBegin();
    game.PrepareScenarioReceived = true;
    answer();
    CHECK(MCDeploy::Locked());
    game.PrepareScenarioReceived = false;
}

namespace
{
    /// <summary>The first 'Mech's first armour worn, a spare vehicle, and points for a part: what the guest's orders below act on.</summary>
    std::shared_ptr<MCLogVehicle> SeatForOrders()
    {
        MCLogistics& logistics = *GlobalLog();
        MCTestGame::StockStore(LoneStock);
        ResourcePoints = PlentyOfPoints;
        MCStore::BuyVehicles(*logistics.PurVehicleList->Vehicles.front(), 1, 0);
        MCLogMech& mech = *logistics.ForceMechList->Mechs.front();
        mech.Armor[0].CurArmor = WornArmour;
        mech.TakeArrivalState();
        logistics.NumberHoldings();
        logistics.ReIndexInventory();
        logistics.LocalDropSlot.fill(true);
        MaxDeployTonnage = RoomyDropTons;
        MCDeploy::Changed();
        return logistics.VehicleList->Vehicles.front();
    }

    /// <summary>One of the store's part on <paramref name="row"/> bought, as the screens buy it.</summary>
    void BuyOnePart(size_t row = 0)
    {
        MCLogInventoryItem& part = *MCStore::ListedParts().at(row);
        std::shared_ptr<MCLogInventoryItem> spare;
        REQUIRE(MCPlanningActions::BuyParts(part, 1, MasterComponentList[part.MasterID].ResourcePoints, spare));
    }

    /// <summary>
    /// The spare <paramref name="vehicle"/> put in the force, as the 'MECH BAY does, and into the first open slot of the
    /// drop (of <paramref name="group"/>).
    /// </summary>
    void JoinAndDrop(const std::shared_ptr<MCLogVehicle>& vehicle, std::optional<size_t> group = std::nullopt)
    {
        const MCPlanningActions::MCActed<bool> joined = MCPlanningActions::JoinForce(*vehicle);
        REQUIRE(joined.has_value());
        REQUIRE(*joined);
        REQUIRE(MCDeploy::Lift(*vehicle) == MCDeploy::MCRefusal::None);
        REQUIRE(MCDeploy::Send(*vehicle, group) == MCDeploy::MCRefusal::None);
    }
}

/// <summary>
/// Port-only (Redux HD; the workspace's SPEC-coop.md, "Between missions"): two co-op players share the third lance of a
/// mission with a third drop zone, two places each, the host's first (a 0.9.4 player's report: neither could use 1-5's
/// forward zone), where the host says so. It stays shut on a mission without one, beside a build that would write its
/// units over the other lance's, which hears nothing of it, and for a player alone; a third player's lance is its own, as
/// before. Each player's sends to it find its own places.
/// </summary>
TEST_CASE_ISOLATED("game: two co-op players share a mission's third lance, two places each")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    const MCTestGame::KeepPrefs keptPrefs;
    std::optional<MCTestGame::PinnedSaves> pinned;
    StartRoomGame(pinned);
    const std::unique_ptr<Guest> ironside = PlanWithIronside(ThirdLancePort);
    MCLogistics& logistics = *GlobalLog();
    MCMultiPlayer& game = *MultiPlayer();
    // 1-5 (three zones, the third of two places), 1-1 (one zone).
    constexpr std::string_view ThreeZones = "mis0105";
    constexpr std::string_view OneZone = "mis0101";
    constexpr size_t ThirdLance = 2;
    const auto openIn = [&logistics](std::string_view mission)
    {
        const std::string planned = std::exchange(logistics.MpMissionName, std::string(mission));
        logistics.GetCurrentMission();
        logistics.MpMissionName = planned;
        std::vector<size_t> open;

        for (size_t slot = 0; slot < MCDeploy::Slots; slot++)
        {
            if (MCDeploy::Open(slot))
            {
                open.push_back(slot);
            }
        }

        return open;
    };

    const std::vector<size_t> ownLance{0, 1, 2, 3};
    const auto openOwnLance = [&logistics]
    {
        logistics.LocalDropSlot.fill(false);
        std::fill_n(logistics.LocalDropSlot.begin(), MCLogistics::LanceSlots, true);
    };

    // Both games have it: agreed as the room started.
    CHECK((game.Played.Features & MCMatchFeature::CoopLances) != 0);
    CHECK_EQ(openIn(ThreeZones), (std::vector<size_t>{0, 1, 2, 3, 8, 9}));
    CHECK_EQ(openIn(OneZone), ownLance);

    // The guest's places, as its game works them out (its own lance's are set as its match's logistics start).
    const uint32_t host = std::exchange(game.SessionManager->MyPlayerID, ironside->Id());
    CHECK_EQ(openIn(ThreeZones), (std::vector<size_t>{0, 1, 2, 3, 10, 11}));

    // Its unit sent to the lance goes past the host's places there.
    constexpr size_t GuestsFirst = 10;
    CHECK_EQ(DropOne(ThirdLance), GuestsFirst);
    MCDeploy::CountTons();
    CHECK_EQ(CurDeployTonnage, static_cast<int32_t>(MCDeploy::SlotUnit(GuestsFirst)->CurTonnage));
    CHECK(MCDeploy::TakeOut(GuestsFirst));
    game.SessionManager->MyPlayerID = host;

    // A vehicle alone in it is weighed.
    const std::shared_ptr<MCLogVehicle> vehicle = SeatForOrders();
    openOwnLance();
    CHECK_EQ(openIn(ThreeZones), (std::vector<size_t>{0, 1, 2, 3, 8, 9}));
    MaxDeployTonnage = RoomyDropTons;
    JoinAndDrop(vehicle, ThirdLance);
    MCDeploy::CountTons();
    CHECK(CurDeployTonnage > 0);
    CHECK_EQ(CurDeployTonnage, static_cast<int32_t>(vehicle->CurTonnage));

    // A build before it in the room (0.9.4's): the host says it's shut, but not to that build, which is told nothing new.
    CHECK((ironside->MatchFeatures() & MCMatchFeature::CoopLances) != 0);
    game.LearnFeatures(ironside->Id(), MCMatchFeature::Supported & ~MCMatchFeature::CoopLances, "the test");
    game.UpdateMatchOptions();
    Settle();
    CHECK_EQ(game.Played.Features & (MCMatchFeature::CoopLances | MCCoopNeeds), MCCoopNeeds);
    CHECK((ironside->MatchFeatures() & MCMatchFeature::CoopLances) != 0);
    CHECK_EQ(openIn(ThreeZones), ownLance);
    game.LearnFeatures(ironside->Id(), MCMatchFeature::Supported, "the test");
    game.UpdateMatchOptions();
    CHECK_EQ(openIn(ThreeZones), (std::vector<size_t>{0, 1, 2, 3, 8, 9}));

    // A third player's lance is the third, all its own: the host says nothing of sharing it.
    constexpr uint32_t Third = 0x7001;
    const uint32_t sharedFeatures = std::exchange(game.Played.Features, MCCoopNeeds);
    logistics.LocalDropSlot.fill(false);
    std::fill_n(logistics.LocalDropSlot.begin() + ThirdLance * MCLogistics::LanceSlots, MCLogistics::LanceSlots, true);
    game.Match.Team1Players[2] = Third;
    CHECK_EQ(openIn(ThreeZones), (std::vector<size_t>{8, 9, 10, 11}));
    game.Match.Team1Players[2] = MCRoomModel::NoPlayer;
    game.Played.Features = sharedFeatures;

    // The host alone: nobody to share it with.
    CHECK((game.PlayedOptions().Features & MCMatchFeature::CoopLances) != 0);
    ironside->Leave();
    REQUIRE(SettleUntil([&game] { return game.SessionManager->OtherIds().empty(); }));
    CHECK((game.PlayedOptions().Features & MCMatchFeature::CoopLances) == 0);
}

/// <summary>
/// Port-only (Redux HD; the workspace's SPEC-coop.md, "The mission's start file"): a co-op mission read has its own drop
/// zones and places alone, whatever mission this game read before: every game of the room has the same. Red before: the
/// zones past its own kept the last one's.
/// </summary>
TEST_CASE_ISOLATED("game: a co-op mission's drop zones and places are its own, none left from the one before")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    const MCTestGame::KeepPrefs keptPrefs;
    std::optional<MCTestGame::PinnedSaves> pinned;
    StartRoomGame(pinned);
    const std::unique_ptr<Guest> ironside = PlanWithIronside(OwnPlacesPort);
    MCLogistics& logistics = *GlobalLog();
    constexpr float Left = 1234.0f;
    // Every zone's and place's numbers after 1-1 (one zone) is read over ones that say <paramref name="before"/>.
    const auto readOver = [&logistics](float before)
    {
        for (size_t zone = 0; zone < MCLogistics::MaxDropZones; zone++)
        {
            logistics.DropZonePositions[zone] = {.X = before, .Y = before};
            logistics.DeploySlotPlacements[zone].fill({.OffsetX = before, .OffsetY = before, .Rotation = before});
        }

        const std::string planned = std::exchange(logistics.MpMissionName, "mis0101");
        logistics.GetCurrentMission();
        logistics.MpMissionName = planned;
        std::vector<float> numbers;

        for (size_t zone = 0; zone < MCLogistics::MaxDropZones; zone++)
        {
            numbers.insert(numbers.end(), {logistics.DropZonePositions[zone].X, logistics.DropZonePositions[zone].Y});

            for (const MCLogistics::DeploySlotInfo& place : logistics.DeploySlotPlacements[zone])
            {
                numbers.insert(numbers.end(), {place.OffsetX, place.OffsetY, place.Rotation});
            }
        }

        return numbers;
    };

    const std::vector<float> fresh = readOver(0.0f);
    CHECK(readOver(Left) == fresh);
    CHECK(!std::ranges::contains(fresh, Left));
}

/// <summary>
/// Port-only (Redux HD; the workspace's SPEC-coop.md, "Planning orders"): a co-op guest buys a part, puts a spare vehicle in
/// the force and in the drop beside its 'Mech. The host's answer to the purchase comes with the vehicle's order still
/// out, so its state has the vehicle a spare: the order is shown again on it before the drop goes back into its slots, and
/// the other players are told of no change. The vehicle was missing, and the whole drop was emptied.
/// </summary>
TEST_CASE_ISOLATED("game: a co-op guest's drop stays whole as the host answers one order with another still out")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    const MCTestGame::KeepPrefs keptPrefs;
    std::optional<MCTestGame::PinnedSaves> pinned;
    StartRoomGame(pinned);
    const std::unique_ptr<Guest> ironside = PlanWithIronside(DropAndOrdersPort);
    const MCMultiPlayer& game = *MultiPlayer();
    const std::shared_ptr<MCLogVehicle> vehicle = SeatForOrders();
    const MCAsGuestOf guest(*ironside);
    MCCoopHostSide::MCHostsGame host;
    REQUIRE_EQ(DropOne(), size_t{0});
    const std::string mech = MCDeploy::SlotUnit(0)->FileName;
    BuyOnePart();
    JoinAndDrop(vehicle);
    REQUIRE_EQ(MCPlanningActions::OrdersOut().size(), size_t{2});
    const int32_t tons = CurDeployTonnage;
    const auto told = game.CoopDropSent;
    REQUIRE((told == std::optional(std::tuple(tons, 2, false))));
    const auto dropsTold = [&ironside] { return ironside->Watched(MCMPMessageType::CoopDrop); };
    const auto waitFor = [](const std::function<bool()>& done)
    {
        for (const uint64_t until = SDL_GetTicks() + MostAskWaitMs; !done() && SDL_GetTicks() < until;)
        {
            SDL_Delay(1);
        }

        return done();
    };

    REQUIRE(waitFor(
        [&dropsTold, tons]
        { return !dropsTold().empty() && ReadLinkupMessage<MCMPCoopDropMessage>(dropsTold().back()).Tons == tons; }));
    const size_t before = dropsTold().size();
    host.TakeOrders();

    for (const size_t out : {size_t{1}, size_t{0}})
    {
        const MCTest::Scope scope(std::format("{} still out", out));
        CHECK_EQ(host.Answer(), MCCoopAnswer::Done);
        CHECK_EQ(MCPlanningActions::OrdersOut().size(), out);
        REQUIRE(MCDeploy::SlotUnit(0) != nullptr);
        CHECK_EQ(MCDeploy::SlotUnit(0)->FileName, mech);
        REQUIRE(MCDeploy::SlotUnit(1) != nullptr);
        CHECK_EQ(MCDeploy::SlotUnit(1)->FileName, vehicle->FileName);
        CHECK_EQ(CurDeployTonnage, tons);
        CHECK(game.CoopDropSent == told);
    }

    // (What the others were told, up to the next change: nothing.)
    REQUIRE(MCDeploy::TakeOut(1));
    REQUIRE(waitFor([&dropsTold] { return ReadLinkupMessage<MCMPCoopDropMessage>(dropsTold().back()).Units == 1; }));
    CHECK_EQ(dropsTold().size(), before + 1);
}

/// <summary>
/// Port-only (Redux HD; the workspace's SPEC-coop.md, "Planning orders"): a co-op guest presses BEGIN MISSION with orders the
/// host hasn't answered, a repair's slider's last place not even sent. That goes first; the guest is held as a ready
/// player from the press (its button too), and says it's ready once every order is answered, its drop as the answers left
/// it. Pressed again meanwhile, it picks again at once. A drop that can't begin any more isn't ready; nor is one on a seat
/// the host's answer couldn't be read for.
/// </summary>
TEST_CASE_ISOLATED(
    "game: a co-op guest says it's ready once the host has answered its orders, its slider's place first")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    const MCTestGame::KeepPrefs keptPrefs;
    std::optional<MCTestGame::PinnedSaves> pinned;
    StartRoomGame(pinned);
    const std::unique_ptr<Guest> ironside = PlanWithIronside(ReadyWaitsPort);
    MCMultiPlayer& game = *MultiPlayer();
    const uint32_t me = game.SessionManager->MyPlayerID;
    const std::shared_ptr<MCLogVehicle> vehicle = SeatForOrders();
    const MCAsGuestOf guest(*ironside);
    MCCoopHostSide::MCHostsGame host;
    const std::shared_ptr<MCLogMech> mech = GlobalLog()->ForceMechList->Mechs.front();
    BuyOnePart();
    const auto moved =
        MCPlanningActions::MoveKnob(*mech, MCMechBay::KnobsOf(*mech), MCMechBay::MCKnob::Armor, MCMechBay::KnobRight);
    REQUIRE(moved.has_value());
    REQUIRE(moved->has_value());
    REQUIRE(MCDeploy::Lift(*mech) == MCDeploy::MCRefusal::None);
    REQUIRE(MCDeploy::Send(*mech, std::nullopt) == MCDeploy::MCRefusal::None);
    REQUIRE_EQ(MCPlanningActions::OrdersOut().size(), size_t{1});
    const auto toldReady = [&game] { return game.CoopDropSent.has_value() && std::get<2>(*game.CoopDropSent); };

    MCCampaignScreen& screen = *MCCampaignMenu::Screen();
    screen.PressBegin();
    CHECK(MCDeploy::Locked());
    CHECK(MCDeploy::CanPickAgain());
    CHECK_EQ(MCPlanningActions::OrdersOut().size(), size_t{2});
    CHECK(MCPlanningActions::OrdersOut().back().Op == MCCoopOp::MoveKnob);
    host.TakeOrders();

    for (const size_t out : {size_t{2}, size_t{1}})
    {
        const MCTest::Scope scope(std::format("{} out", out));
        MCPlanningActions::Tend();
        CHECK_EQ(MCPlanningActions::OrdersOut().size(), out);
        CHECK(MCDeploy::Locked());
        CHECK(!CheckedIn(me));
        CHECK(!toldReady());
        CHECK_EQ(host.Answer(), MCCoopAnswer::Done);
    }

    MCPlanningActions::Tend();
    CHECK(MCDeploy::Locked());
    CHECK(CheckedIn(me));
    CHECK(toldReady());
    const MCLogMech::ArmorPoints& armour = GlobalLog()->ForceMechList->Mechs.front()->Armor[0];
    CHECK_EQ(armour.CurArmor, armour.MaxArmor);
    CHECK(MCDeploy::SlotUnit(0) == GlobalLog()->ForceMechList->Mechs.front());

    // The same again, taken back before the answer: no word to the host is needed, and the answer readies no one.
    const auto unready = []
    {
        MCDeploy::PickAgain();
        MCMPLongMessage word{};
        word.Header = PlainHeader(MCMPMessageType::CoopUnready);
        HandleAppCoopUnready(MultiPlayer()->HostID, LinkupBytes(word));
        REQUIRE(!MCDeploy::Locked());
    };

    unready();
    REQUIRE(!CheckedIn(me));
    BuyOnePart();
    screen.PressBegin();
    CHECK(MCDeploy::Locked());
    CHECK(!CheckedIn(me));
    screen.PressBegin();
    CHECK(!MCDeploy::Locked());
    CHECK_EQ(host.AnswerAll(), MCCoopAnswer::Done);
    MCPlanningActions::Tend();
    CHECK(!MCDeploy::Locked());
    CHECK(!CheckedIn(me));

    // Over the drop's limit by the time it's answered: not ready, the drop the player's again.
    BuyOnePart();
    screen.PressBegin();
    REQUIRE(MCDeploy::Locked());
    // (The mission's own limit not weighed again meanwhile: it holds this drop.)
    MCCoopSession::Weigh(0);
    MaxDeployTonnage = CurDeployTonnage - 1;
    CHECK_EQ(host.AnswerAll(), MCCoopAnswer::Done);
    MCPlanningActions::Tend();
    CHECK(!MCDeploy::Locked());
    CHECK(!CheckedIn(me));
    CHECK(!toldReady());

    // A vehicle in the drop that the host refused the force, its state not one this game can read: the vehicle is still
    // there, so this game isn't ready with it, however often it's pressed, until a state that can be read puts it right.
    MaxDeployTonnage = RoomyDropTons;
    REQUIRE(!GlobalLog()->VehicleList->Vehicles.empty());
    const std::shared_ptr<MCLogVehicle> spare = GlobalLog()->VehicleList->Vehicles.front();
    host.Change([] { GlobalLog()->VehicleList->Vehicles.clear(); });
    JoinAndDrop(spare);
    const int32_t withVehicle = CurDeployTonnage;
    screen.PressBegin();
    CHECK_EQ(host.AnswerAll(false), MCCoopAnswer::NotThere);

    for (const bool again : {false, true})
    {
        const MCTest::Scope scope(again ? "pressed again" : "as the answer comes");

        if (again)
        {
            screen.PressBegin();
            CHECK(!MCDeploy::Locked());
            screen.PressBegin();
        }

        MCPlanningActions::Tend();
        CHECK(MCDeploy::Locked());
        CHECK(MCDeploy::CanPickAgain());
        CHECK_EQ(CurDeployTonnage, withVehicle);
        CHECK(!CheckedIn(me));
        CHECK(!toldReady());
    }

    screen.PressBegin();
    REQUIRE(!MCDeploy::Locked());
    BuyOnePart();
    CHECK_EQ(host.AnswerAll(), MCCoopAnswer::Done);
    CHECK(GlobalLog()->ForceVehicleList->Vehicles.empty());
    DropOne();
    screen.PressBegin();
    CHECK(MCDeploy::Locked());
    CHECK(CheckedIn(me));
    CHECK(toldReady());
}

namespace
{
    /// <summary>
    /// A co-op guest with READY waiting for its orders' answers confirms EXIT as the last comes: the match is left at once,
    /// its co-op seat only once the screens have changed. The answer is taken before the EXIT, or (<paramref name="held"/>)
    /// held under CLASSIC's question, as a window open holds it, and taken after; that one refuses the drop's vehicle.
    /// </summary>
    void LeaveWithReadyWaiting(std::string_view port, bool held)
    {
        const MCTestGame::KeepPrefs keptPrefs;
        std::optional<MCTestGame::PinnedSaves> pinned;
        StartRoomGame(pinned);
        const std::unique_ptr<Guest> ironside = PlanWithIronside(port);
        const std::shared_ptr<MCLogVehicle> vehicle = SeatForOrders();
        std::optional<MCAsGuestOf> guest(std::in_place, *ironside);
        MCCoopHostSide::MCHostsGame host;

        if (held)
        {
            host.Change([] { GlobalLog()->VehicleList->Vehicles.clear(); });
        }

        JoinAndDrop(vehicle);
        MCCampaignMenu::Screen()->get().PressBegin();
        REQUIRE(MCDeploy::Locked());
        REQUIRE(MCPlanningActions::Waiting());
        MCMenuScreens::LeaveCampaign();
        REQUIRE(MCRmlDialogs::Shown());

        if (held)
        {
            MCPlanningActions::Busy();
        }

        CHECK_EQ(host.AnswerAll(), held ? MCCoopAnswer::NotThere : MCCoopAnswer::Done);
        CHECK_EQ(MCPlanningActions::Waiting(), held);
        MCRmlDialogs::Dialog()->PressMain();
        REQUIRE(MultiPlayer()->SessionManager->MyPlayer() == nullptr);
        REQUIRE(MCCoopSession::Current().has_value());

        // (What a window held is taken on the second frame after it.)
        for (int32_t frame = 0; frame < 2; ++frame)
        {
            MCPlanningActions::Tend();
            CHECK(!MCDeploy::Locked());
        }

        guest.reset();
        REQUIRE(SettleUntil([] { return MCTestGuest::OnLan() && !MCScreenChange::Running(); }));
        CHECK(!MCCoopSession::Current().has_value());
    }
}

/// <summary>
/// Port-only (Redux HD; the workspace's SPEC-coop.md, "Planning orders"): READY still waiting for the host's answers goes
/// with the match as the guest leaves it: the answer, come as the guest confirmed EXIT, readied a player no longer there,
/// and the game crashed.
/// </summary>
TEST_CASE_ISOLATED("game: a co-op guest leaves its planning with READY still waiting, as the host's answer comes")
{
    if (MCTestGame::Available())
    {
        LeaveWithReadyWaiting(LeftReadyPort, false);
    }
}

/// <summary>The same with the answer held under a window, and one that takes the drop's vehicle away.</summary>
TEST_CASE_ISOLATED("game: a co-op guest leaves its planning with READY still waiting, a refusal held under a window")
{
    if (MCTestGame::Available())
    {
        LeaveWithReadyWaiting(LeftReadyHeldPort, true);
    }
}

namespace
{
    /// <summary>
    /// <paramref name="what"/> done, each file the game's thread opens, reads or writes meanwhile a failure (the guard's
    /// count, lib/MCFirstUse.h): a frame waits on the disk for none of it. But the profile of a 'Mech or a MechWarrior it
    /// makes, out of the game's archive.
    /// </summary>
    void CheckNoFileWork(const std::function<void()>& what)
    {
        static_cast<void>(MCFirstUses::Take());
        MCFirstUses::PlayStarted();
        what();
        MCFirstUses::PlayEnded();

        for (const MCFirstUse& use : MCFirstUses::Take())
        {
            std::string file = use.What;
            std::ranges::replace(file, '\\', '/');

            if (use.Kind != MCFirstUseKind::Write && (file.contains("profiles/") || file.contains("warriors/")))
            {
                continue;
            }

            if (use.Kind == MCFirstUseKind::Open || use.Kind == MCFirstUseKind::Read ||
                use.Kind == MCFirstUseKind::Write)
            {
                FAIL_CHECK(std::format("the game's thread: {} {}, {} bytes, {:.2f} ms", MCFirstUses::KindName(use.Kind),
                                       use.What, use.Bytes, use.Ms));
            }
        }
    }
}

/// <summary>
/// Port-only (Redux HD; the workspace's SPEC-coop.md, "Planning orders"): the host does every kind of order, a guest's and
/// its own, and saves the campaign after each, with no file opened, read or written by the game's thread; each save takes
/// the last one's place. (What a company is read with is read once: another guest does the list before.)
/// </summary>
TEST_CASE_ISOLATED("game: a co-op host does every kind of order with no file work on the game's thread")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    const MCTestGame::KeepPrefs keptPrefs;
    std::optional<MCTestGame::PinnedSaves> pinned;
    StartRoomGame(pinned);
    MCPlanningRoom room(NoFileWorkPort, ThreeSeats);
    const size_t own = *Session().OwnSeatIn;

    const auto give = [&room, own](size_t seat, const MCListed& listed)
    {
        if (seat == own)
        {
            static_cast<void>(MCCoopOrders::Apply(listed.Make(*GlobalLog())));
            Session().OwnSeatChanged();
            return;
        }

        MCCoopOrder order;
        {
            const MCCoopSeatInUse inUse(CompanyOf(seat));
            order = listed.Make(*GlobalLog());
        }

        static_cast<void>(room.Order(seat, order));
    };

    ReadyForList(KestrelSeat);
    std::ranges::for_each(ListFromStore(), [&give](const MCListed& listed) { give(KestrelSeat, listed); });

    for (const size_t seat : {IronsideSeat, own})
    {
        const MCTest::Scope whose(seat == own ? "the host's own" : "a guest's");
        ReadyForList(seat);

        for (const MCListed& listed : ListFromStore())
        {
            const MCTest::Scope scope(listed.What);
            CheckNoFileWork(
                [&]
                {
                    give(seat, listed);
                    Session().SaveIfDue(true);
                });
        }
    }

    // The last of them all is the disk's, whenever the game ends.
    MCCoopHostSide::WriteCopy(Session());
    CHECK_EQ(KeptSerial(Session().Campaign.Id), std::optional(Session().Campaign.Serial));
    // Each save takes the last one's place, none of them backed up beside it.
    CHECK(MCFileSystem::FindFiles(
              GamePath(SavePath, std::format("{}-*", Session().Campaign.Id), MCCoopCampaign::BackupExtension))
              .empty());
}

/// <summary>
/// Port-only (Redux HD; the workspace's SPEC-coop.md, "Planning orders"): a guest takes the host's answers, to its own
/// orders and to other players', and saves the campaign after each, with no file opened, read or written by the game's
/// thread; its copy is the campaign as the host holds it. (Its copy judged and each profile read once before, as the
/// room and the planning's start do.)
/// </summary>
TEST_CASE_ISOLATED("game: a co-op guest takes the host's answers with no file work on the game's thread")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    const MCTestGame::KeepPrefs keptPrefs;
    std::optional<MCTestGame::PinnedSaves> pinned;
    StartRoomGame(pinned);
    const std::unique_ptr<Guest> ironside = PlanWithIronside(NoGuestFileWorkPort);
    static_cast<void>(SeatForOrders());
    const MCAsGuestOf guest(*ironside);
    MCCoopHostSide::MCHostsGame host;
    const std::string id = Session().Campaign.Id;
    const auto answer = [&host]
    {
        CHECK_EQ(host.Answer(), MCCoopAnswer::Done);
        MCPlanningActions::Tend();
        Session().SaveIfDue(true);
    };

    const auto answered = [&host, &id, &answer](std::string_view what)
    {
        const MCTest::Scope scope(what);
        host.TakeOrders();
        const uint32_t serial = Session().Campaign.Serial;
        CheckNoFileWork(answer);
        CHECK(!MCPlanningActions::Waiting());
        CHECK(MCSerialBefore(serial, Session().Campaign.Serial));
        const std::expected<std::vector<uint8_t>, std::string> made = Session().MakeSave();
        REQUIRE(made.has_value());
        CHECK(Session().HeldSave() == made);
        CHECK(MCCoopCampaign::ReadCopy(id) == made);
    };

    // (Another player's purchase with it: the seat and the shop read.)
    host.Change([] { GlobalLog()->PurchaseComponents->Items.front()->Count++; });
    BuyOnePart();
    host.TakeOrders();
    answer();
    BuyOnePart();
    answered("a part bought, the seat already as the host has it");
    const MCPlanningActions::MCActed<bool> joined =
        MCPlanningActions::JoinForce(*GlobalLog()->VehicleList->Vehicles.front());
    REQUIRE(joined.has_value());
    REQUIRE(*joined);
    answered("a vehicle put in the force");

    // The shop another player bought from: the seat and the shop read again.
    host.Change([] { GlobalLog()->PurchaseComponents->Items.front()->Count++; });
    const uint64_t imagesRead = MCCoopCompany::ImagesRead();
    BuyOnePart();
    answered("a part bought from a shop changed since");
    CHECK(MCCoopCompany::ImagesRead() > imagesRead);
}

namespace
{
    /// <summary>
    /// The seats' states as a guest's game makes them of the messages it's sent, whole or as changes, from the campaign's
    /// save it took (<paramref name="images"/>).
    /// </summary>
    class MCStatesTold
    {
    public:
        explicit MCStatesTold(std::span<const std::vector<uint8_t>> images) { _States.Begin(images); }

        /// <summary>Those of <paramref name="messages"/>, all of one type so far, that came since the last call taken.</summary>
        void Take(const std::vector<std::vector<uint8_t>>& messages, bool changes)
        {
            MCCoopAssembly& pieces = _Pieces[changes ? 1 : 0];

            for (size_t& at = _Read[changes ? 1 : 0]; at < messages.size(); at++)
            {
                std::optional<MCCoopImagePiece> piece = MCReadCoopImage(messages[at]);
                REQUIRE(piece.has_value());
                std::vector<uint8_t> image;
                MCCoopImageHead head;

                if (pieces.Take(std::move(*piece), image, head) != MCCoopAssembly::MCTaken::Whole)
                {
                    continue;
                }

                if (!changes)
                {
                    _States.Hold(head.Seat, image);
                    Seats[head.Seat] = std::move(image);
                    continue;
                }

                const std::optional<MCCoopSeatChange> change = MCReadCoopChange(image);
                REQUIRE(change.has_value());
                std::expected<std::vector<uint8_t>, std::string> state = _States.Take(head.Seat, *change);
                REQUIRE(state.has_value());
                Seats[head.Seat] = std::move(*state);
            }
        }

        /// <summary>Each seat's last state told (MCCoopStateImage).</summary>
        std::map<size_t, std::vector<uint8_t>> Seats;

    private:
        MCCoopStates _States;
        std::array<MCCoopAssembly, 2> _Pieces;
        std::array<size_t, 2> _Read{};
    };

    /// <summary>The bytes of <paramref name="messages"/> together.</summary>
    size_t BytesOf(const std::vector<std::vector<uint8_t>>& messages)
    {
        return std::accumulate(messages.begin(), messages.end(), size_t{0},
                               [](size_t bytes, const std::vector<uint8_t>& message)
                               { return bytes + message.size(); });
    }
}

/// <summary>
/// Port-only (Redux HD; the workspace's SPEC-coop.md, "Planning orders"): every kind of order, a guest's and the host's
/// own, is told in one message to a game that takes a seat's changes, and whole to an earlier build's, both making the
/// same state of it. A guest whose change doesn't make the host's state asks for that seat, and is sent it whole; an ask
/// for no seat there is, is dropped.
/// </summary>
TEST_CASE_ISOLATED(
    "game: a co-op order is told as what it changed to a game that takes changes, and whole to one before it")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    // (A whole state is 21 to 33 messages: at least this many times a change's bytes, over the list.)
    constexpr size_t LessSent = 20;
    // The most messages one order's change takes.
    constexpr size_t MostChangeMessages = 3;
    const MCTestGame::KeepPrefs keptPrefs;
    std::optional<MCTestGame::PinnedSaves> pinned;
    StartRoomGame(pinned);
    MCPlanningRoom room(ChangesPort, ThreeSeats, IronsideSeat);
    const size_t own = *Session().OwnSeatIn;
    const auto changes = [&room] { return room.Sent(IronsideSeat, MCMPMessageType::CoopSeatChange); };
    const auto wholes = [&room](size_t seat) { return room.Sent(seat, MCMPMessageType::CoopSeatState); };
    MCStatesTold byChanges(Session().SeatImages());
    MCStatesTold byWholes(Session().SeatImages());
    // Every state the host has told come to both, and the same on both.
    const auto same = [&]
    {
        const auto last = [](const std::vector<std::vector<uint8_t>>& messages)
        { return messages.empty() ? uint32_t{0} : MCReadCoopImage(messages.back())->Head.Revision; };

        REQUIRE(SettleUntil(
            [&]
            {
                const uint32_t revision = Session().Revision;
                return last(wholes(KestrelSeat)) == revision &&
                       std::max(last(changes()), last(wholes(IronsideSeat))) == revision;
            }));
        Settle();
        byChanges.Take(changes(), true);
        byChanges.Take(wholes(IronsideSeat), false);
        byWholes.Take(wholes(KestrelSeat), false);
        CHECK(byChanges.Seats == byWholes.Seats);
    };

    for (const size_t seat : {IronsideSeat, own})
    {
        const MCTest::Scope whose(seat == own ? "the host's own" : "a guest's");
        ReadyForList(seat);
        same();

        for (const MCListed& listed : ListFromStore())
        {
            const MCTest::Scope scope(listed.What);
            const size_t before = changes().size();
            const uint32_t revision = Session().Revision;
            const uint64_t packed = MCCoopImagesPacked();

            if (seat == own)
            {
                static_cast<void>(MCCoopOrders::Apply(listed.Make(*GlobalLog())));
                Session().OwnSeatChanged();
            }
            else
            {
                MCCoopOrder order;
                {
                    const MCCoopSeatInUse inUse(CompanyOf(seat));
                    order = listed.Make(*GlobalLog());
                }

                static_cast<void>(room.Order(seat, order));
            }

            // (The seat told, for the game that takes no changes.)
            CHECK_EQ(MCCoopImagesPacked() - packed, uint64_t{Session().Revision - revision});
            same();
            // (Two 'Mechs' profiles are more than a message holds.)
            const size_t told = changes().size() - before;
            CHECK(told >= size_t{Session().Revision - revision});
            CHECK(told <= MostChangeMessages * size_t{Session().Revision - revision});
        }
    }

    CHECK(wholes(IronsideSeat).empty());
    CHECK(room.Sent(KestrelSeat, MCMPMessageType::CoopSeatChange).empty());
    CHECK(BytesOf(changes()) * LessSent < BytesOf(wholes(KestrelSeat)));

    // Asked for whole: each seat, to every guest; then the next change is of it.
    const auto ask = [&room](size_t seat)
    {
        MCCoopSession::TakeOrder(room.Player(IronsideSeat),
                                 {.Number = 1, .Op = MCCoopOp::StateWanted, .Index = static_cast<int16_t>(seat)});
    };

    for (const size_t seat : {IronsideSeat, own})
    {
        const size_t before = wholes(IronsideSeat).size();
        ask(seat);
        same();
        CHECK(wholes(IronsideSeat).size() > before);
        CHECK_EQ(MCReadCoopImage(wholes(IronsideSeat).back())->Head.Order, 0);
    }

    const uint32_t revision = Session().Revision;
    ask(ThreeSeats.size());
    CHECK_EQ(Session().Revision, revision);
    const size_t before = changes().size();
    CHECK_EQ(
        room.Order(IronsideSeat, {.Op = MCCoopOp::BuyParts, .Index = MCStore::ListedParts().front()->MasterID}).Answer,
        MCCoopAnswer::Done);
    same();
    CHECK_EQ(changes().size(), before + 1);
}

/// <summary>
/// Port-only (Redux HD; the workspace's SPEC-coop.md, "Planning orders"): every kind of order, a guest's and the host's
/// own, is done and told with nothing of the campaign's save packed on the game's thread: the thread that writes it does
/// that, and what it writes is the campaign as it stands, the seat still to open too.
/// </summary>
TEST_CASE_ISOLATED(
    "game: a co-op host's orders pack no save, and the one its writer packs is the campaign as it stands")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    const MCTestGame::KeepPrefs keptPrefs;
    std::optional<MCTestGame::PinnedSaves> pinned;
    StartRoomGame(pinned);
    MCPlanningRoom room(NothingPackedPort, std::span(ThreeSeats).first(ThreeSeats.size() - 1), IronsideSeat);
    const size_t own = *Session().OwnSeatIn;
    const std::string id = Session().Campaign.Id;
    CHECK(!Session().Campaign.Openings.empty());

    for (const size_t seat : {IronsideSeat, own})
    {
        const MCTest::Scope whose(seat == own ? "the host's own" : "a guest's");
        ReadyForList(seat);

        for (const MCListed& listed : ListFromStore())
        {
            const MCTest::Scope scope(listed.What);
            const uint64_t packed = MCCoopImagesPacked();

            if (seat == own)
            {
                static_cast<void>(MCCoopOrders::Apply(listed.Make(*GlobalLog())));
                Session().OwnSeatChanged();
            }
            else
            {
                MCCoopOrder order;
                {
                    const MCCoopSeatInUse inUse(CompanyOf(seat));
                    order = listed.Make(*GlobalLog());
                }

                static_cast<void>(room.Order(seat, order));
            }

            Session().SaveIfDue(true);
            CHECK_EQ(MCCoopImagesPacked(), packed);
            MCCoopCampaign::FinishKeeping();
            // The campaign's companies each packed again, as they are.
            const std::expected<std::vector<uint8_t>, std::string> made = Session().MakeSave();
            REQUIRE(made.has_value());
            CHECK(MCCoopCampaign::ReadCopy(id) == made);
        }
    }

    // Asked for here, the same.
    const std::expected<std::vector<uint8_t>, std::string> made = Session().MakeSave();
    CHECK(Session().HeldSave() == made);
    const std::expected<MCCoopImages, std::string> images = made.and_then(MCCoopCampaign::Images);
    REQUIRE(images.has_value());
    CHECK(Session().SeatImages() == images->Seats);
}

/// <summary>
/// Port-only (Redux HD; the workspace's SPEC-coop.md, "Planning orders"): a player moved to another seat after a planning's
/// order, whose save is packed only as it's asked for, is a newer save, on the disk as the campaign stands. When the disk
/// doesn't take it, the seats are as the save with the order has them.
/// </summary>
TEST_CASE_ISOLATED("game: a co-op player moved to another seat after an order is a newer save, or undone")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    const MCTestGame::KeepPrefs keptPrefs;
    std::optional<MCTestGame::PinnedSaves> pinned;
    StartRoomGame(pinned);
    const MCPlanningRoom room(MovedAfterPort, ThreeSeats);
    const std::string id = Session().Campaign.Id;
    const uint32_t player = room.Player(IronsideSeat);
    const auto changeOne = []
    {
        ResourcePoints++;
        Session().OwnSeatChanged();
        MCCoopHostSide::WriteCopy(Session());
    };

    changeOne();
    const uint32_t serial = Session().Campaign.Serial;
    CHECK(MCCoopCampaign::ReadCopy(id) == Session().MakeSave());
    REQUIRE(MCCoopSession::SeatPlayer(player, KestrelSeat));
    CHECK_EQ(Session().Campaign.Serial, serial + 1);
    CHECK(MCCoopCampaign::ReadCopy(id) == Session().MakeSave());

    changeOne();
    const std::expected<std::vector<uint8_t>, std::string> before = Session().MakeSave();
    REQUIRE(before.has_value());
    MCTestGuest::BlockCoopCopy(id);
    std::optional<MCTempBlocked> blocked(std::in_place);
    CHECK(!MCCoopSession::SeatPlayer(player, IronsideSeat));
    blocked.reset();
    MCTestGuest::UnblockCoopCopy(id);
    CHECK_EQ(Session().Campaign.SeatOf(player), std::optional(KestrelSeat));
    CHECK(Session().MakeSave() == before);
}

/// <summary>
/// Port-only (Redux HD; the workspace's SPEC-coop.md, "Planning orders"): a co-op guest takes the host's answers as
/// changes. One that doesn't make the host's state of its seat isn't taken: the seat is asked for whole, once, the
/// guest's screen as it is meanwhile and its orders still out; with it come the answers of every change since.
/// </summary>
TEST_CASE_ISOLATED("game: a co-op guest asks for its seat whole when a change doesn't make the host's state of it")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    const MCTestGame::KeepPrefs keptPrefs;
    std::optional<MCTestGame::PinnedSaves> pinned;
    StartRoomGame(pinned);
    const std::unique_ptr<Guest> ironside = PlanWithIronside(WantedPort);
    ironside->Watch(MCMPMessageType::CoopOrder);
    static_cast<void>(SeatForOrders());
    // (More than the test buys.)
    MCTestGame::StockStore(2 * PlentyOfStock);
    const MCAsGuestOf guest(*ironside);
    MCCoopHostSide::MCHostsGame host;
    // The asks this game has sent its host.
    const auto asked = [&ironside]
    {
        std::vector<int32_t> seats;

        for (const std::vector<uint8_t>& message : ironside->Watched(MCMPMessageType::CoopOrder))
        {
            if (const std::optional<MCCoopOrder> order = MCReadCoopOrder(message);
                order.has_value() && order->Op == MCCoopOp::StateWanted)
            {
                seats.push_back(order->Index);
            }
        }

        return seats;
    };

    const auto asHosts = []
    {
        const std::expected<std::vector<uint8_t>, std::string> made = Session().MakeSave();
        REQUIRE(made.has_value());
        CHECK(Session().HeldSave() == made);
    };

    // The first whole, the next as what changed.
    BuyOnePart();
    host.TakeOrders();
    CHECK_EQ(host.Answer(), MCCoopAnswer::Done);
    BuyOnePart();
    host.TakeOrders();
    CHECK_EQ(host.AnswerAsChange(), MCCoopAnswer::Done);
    CHECK(!MCPlanningActions::Waiting());
    CHECK_EQ(Session().LastAnswer, MCCoopAnswer::Done);
    asHosts();
    // (Its own hold of it: it leaves that list as it joins.)
    const std::shared_ptr<MCLogVehicle> vehicle = GlobalLog()->VehicleList->Vehicles.front();
    JoinAndDrop(vehicle);
    CHECK_EQ(host.AnswerAll(), MCCoopAnswer::Done);
    CHECK_EQ(GlobalLog()->PrepareScenario(GlobalLog()->MpMissionName, UnusedStartFile), 0);

    // One of a state this game doesn't hold, and one after it.
    const std::string id = Session().Campaign.Id;
    const std::expected<std::vector<uint8_t>, std::string> before = Session().HeldSave();
    REQUIRE(before.has_value());
    const int32_t points = ResourcePoints;
    BuyOnePart();
    BuyOnePart();
    const int32_t left = ResourcePoints;
    CHECK(left < points);
    host.TakeOrders();
    CHECK_EQ(host.AnswerAsChange(false), MCCoopAnswer::Done);
    CHECK_EQ(host.AnswerAsChange(), MCCoopAnswer::Done);
    CHECK(MCPlanningActions::Waiting());
    CHECK_EQ(ResourcePoints, left);

    for (const uint64_t until = SDL_GetTicks() + MostAskWaitMs; asked().empty() && SDL_GetTicks() < until;)
    {
        SDL_Delay(1);
    }

    CHECK((asked() == std::vector{static_cast<int32_t>(*Session().OwnSeatIn)}));
    // What it held before is written; till the seat comes, nothing more and no mission from it: its seats aren't of one
    // moment of the host's.
    Session().SaveIfDue(true);
    MCCoopCampaign::FinishKeeping();
    CHECK(MCCoopCampaign::ReadCopy(id) == before);
    CHECK(!Session().HoldsEverySeat());
    CHECK(GlobalLog()->PrepareScenario(GlobalLog()->MpMissionName, UnusedStartFile) != 0);
    CHECK(MCCoopCampaign::ReadCopy(id) == before);
    host.TellWhole();
    CHECK(Session().HoldsEverySeat());
    Session().SaveIfDue(true);
    MCCoopCampaign::FinishKeeping();
    CHECK(MCCoopCampaign::ReadCopy(id) == Session().HeldSave());
    CHECK(!MCPlanningActions::Waiting());
    CHECK_EQ(Session().OrdersAnswered, Session().OrdersSent);
    CHECK_EQ(Session().LastAnswer, MCCoopAnswer::Done);
    CHECK_EQ(ResourcePoints, left);
    asHosts();

    // Then changes again.
    BuyOnePart();
    host.TakeOrders();
    CHECK_EQ(host.AnswerAsChange(), MCCoopAnswer::Done);
    CHECK(!MCPlanningActions::Waiting());
    asHosts();
    CHECK_EQ(asked().size(), size_t{1});
}

/// <summary>
/// Port-only (Redux HD; the workspace's SPEC-coop.md, "Planning orders"): a co-op guest with a window open (its seats'
/// states held back) when another player buys, then gone: what the host told it is in its copy, the window open or not.
/// </summary>
TEST_CASE_ISOLATED("game: a co-op guest's copy has what its host told it while a window was open")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    const MCTestGame::KeepPrefs keptPrefs;
    std::optional<MCTestGame::PinnedSaves> pinned;
    StartRoomGame(pinned);
    const std::unique_ptr<Guest> ironside = PlanWithIronside(HeldWritePort);
    static_cast<void>(SeatForOrders());
    const std::string id = Session().Campaign.Id;
    const MCAsGuestOf guest(*ironside);
    MCCoopHostSide::MCHostsGame host;
    const int32_t points = ResourcePoints;
    const uint32_t serial = Session().Campaign.Serial;
    MCPlanningActions::Busy();
    host.Change([] { ResourcePoints++; });
    host.TellWhole();
    CHECK_EQ(ResourcePoints, points);
    CHECK_EQ(Session().Campaign.Serial, serial);
    const std::expected<std::vector<uint8_t>, std::string> told = Session().HeldSave();
    REQUIRE(told.has_value());
    Session().SaveIfDue(true);
    MCCoopCampaign::FinishKeeping();
    CHECK(MCCoopCampaign::ReadCopy(id) == told);

    // The window closed: the seat is as that copy has it.
    MCPlanningActions::Tend();
    MCPlanningActions::Tend();
    CHECK_EQ(ResourcePoints, points + 1);
    CHECK_EQ(KeptSerial(id), std::optional(Session().Campaign.Serial));
    CHECK(Session().HeldSave() == told);
}

/// <summary>
/// Port-only (Redux HD; the workspace's SPEC-coop.md, "Planning orders"): a co-op host whose change is still under its
/// hand (a repair's slider held, a window open) when its save is due, and when it leaves the planning: the change is in
/// its save.
/// </summary>
TEST_CASE_ISOLATED("game: a co-op host's change made under its hand is saved as it leaves the planning")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    const MCTestGame::KeepPrefs keptPrefs;
    std::optional<MCTestGame::PinnedSaves> pinned;
    StartRoomGame(pinned);
    MCPlanningRoom room(HandSavePort, TwoSeats);
    const std::string id = Session().Campaign.Id;
    const size_t own = *Session().OwnSeatIn;
    ResourcePoints = PlentyOfPoints;
    MCTestGame::StockStore(PlentyOfStock);
    // The seat's points in the campaign's copy.
    const auto kept = [&id, own]
    {
        MCCoopCampaign::FinishKeeping();
        const std::expected<std::vector<uint8_t>, std::string> copy = MCCoopCampaign::ReadCopy(id);
        REQUIRE(copy.has_value());
        const std::expected<MCCoopImages, std::string> images = MCCoopCampaign::Images(*copy);
        REQUIRE(images.has_value());
        const MCCoopHostSide::MCShopAside aside;
        const std::expected<MCCoopCompany, std::string> company = MCCoopCompany::FromImage(images->Seats[own]);
        REQUIRE(company.has_value());
        return company->ResourcePoints;
    };

    // Due at once.
    const uint64_t gap = std::exchange(Session().WriteAfter, 0);
    MCPlanningActions::Busy();
    BuyOnePart();
    REQUIRE(MCPlanningActions::HandBusy());
    const int32_t first = ResourcePoints;
    CHECK(first < PlentyOfPoints);
    MCPlanningActions::Tend();
    CHECK_EQ(kept(), first);

    // Left with another.
    Session().WriteAfter = gap;
    MCPlanningActions::Busy();
    BuyOnePart();
    const int32_t points = ResourcePoints;
    CHECK(points < first);
    MCPlanningActions::SendOwnSeat();
    // (LEAVE's order: the session first, and this game's number in it.)
    MultiPlayer()->LeaveSession();
    MCCoopSession::TakeOwnSeatOut();
    CHECK_EQ(CompanyOf(own).ResourcePoints, points);
    CHECK_EQ(kept(), points);
}

/// <summary>
/// Port-only (Redux HD; the workspace's SPEC-coop.md, "Planning orders"): a co-op guest's quick clicks: the answers that
/// come while later orders are out are taken as they come, the seat left as shown; the last finds it the host's. No
/// company is read. A refused one among them is undone at once.
/// </summary>
TEST_CASE_ISOLATED("game: a co-op guest's quick purchases are answered with its company never read again")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    constexpr int32_t Clicks = 3;
    const MCTestGame::KeepPrefs keptPrefs;
    std::optional<MCTestGame::PinnedSaves> pinned;
    StartRoomGame(pinned);
    const std::unique_ptr<Guest> ironside = PlanWithIronside(QuickClicksPort);
    static_cast<void>(SeatForOrders());
    MCTestGame::StockStore(2 * PlentyOfStock);
    const MCAsGuestOf guest(*ironside);
    MCCoopHostSide::MCHostsGame host;
    // (The store just stocked is the host's too once a first purchase is answered.)
    BuyOnePart();
    CHECK_EQ(host.AnswerAll(), MCCoopAnswer::Done);

    for (int32_t click = 0; click < Clicks; click++)
    {
        BuyOnePart();
    }

    const int32_t points = ResourcePoints;
    host.TakeOrders();
    const uint64_t read = MCCoopCompany::ImagesRead();

    for (int32_t click = 0; click < Clicks; click++)
    {
        CHECK(MCPlanningActions::Waiting());
        CHECK_EQ(host.Answer(), MCCoopAnswer::Done);
        CHECK_EQ(ResourcePoints, points);
    }

    CHECK(!MCPlanningActions::Waiting());
    CHECK_EQ(MCCoopCompany::ImagesRead(), read);
    const std::expected<std::vector<uint8_t>, std::string> made = Session().MakeSave();
    REQUIRE(made.has_value());
    CHECK(Session().HeldSave() == made);
}

namespace
{
    /// <summary>A change of Ironside's seat on the host: the seat's image after it, and the change as this game is sent it.</summary>
    struct MCIronsides
    {
        std::vector<uint8_t> Image;
        std::vector<uint8_t> Change;
    };

    /// <summary><see cref="ChangeIronsides"/> for each of <paramref name="changes"/> in turn, on what the one before left.</summary>
    std::vector<MCIronsides> ChangeIronsidesInTurn(const std::vector<std::function<void(MCCoopCompany&)>>& changes)
    {
        MCCoopStates told;
        told.Begin(Session().SeatImages());
        MCCoopUnsaved unsaved;
        std::vector<uint8_t> image = Session().SeatImages()[IronsideSeat];
        std::vector<MCIronsides> made;

        for (const std::function<void(MCCoopCompany&)>& change : changes)
        {
            {
                const MCCoopHostSide::MCShopAside aside;
                std::expected<MCCoopSession::MCSeatRead, std::string> read =
                    MCCoopSession::ReadSeatState(MCCoopStateImage(unsaved, image), NobodysNumber);
                REQUIRE(read.has_value());
                change(read->Company);
                std::expected<std::vector<uint8_t>, std::string> written = read->Company.Image();
                REQUIRE(written.has_value());
                image = std::move(*written);
                unsaved = MCCoopUnsaved::Of(read->Company);
            }

            const std::optional<MCCoopSeatChange> changed = told.Tell(IronsideSeat, unsaved, *MCCoopImageParts(image));
            REQUIRE(changed.has_value());
            made.push_back({.Image = image, .Change = MCCoopChangeImage(*changed)});
        }

        return made;
    }

    /// <summary>
    /// Ironside's seat and the shop (in GlobalLog()) changed on the host by <paramref name="change"/>, as what changed
    /// since the states this game holds.
    /// </summary>
    MCIronsides ChangeIronsides(const std::function<void(MCCoopCompany&)>& change)
    {
        return ChangeIronsidesInTurn({change}).front();
    }

    /// <summary>This game, a guest, told <paramref name="ironsides"/>.</summary>
    void TellIronsides(const MCIronsides& ironsides)
    {
        const MCCoopSession& session = Session();

        for (const std::vector<uint8_t>& message : MCCoopImageMessages(MCMPMessageType::CoopSeatChange,
                                                                       {.CampaignId = session.Campaign.Id,
                                                                        .Serial = session.Campaign.Serial + 1,
                                                                        .Revision = session.Revision + 1,
                                                                        .Seat = static_cast<uint8_t>(IronsideSeat),
                                                                        .Next = NobodysNumber},
                                                                       ironsides.Change))
        {
            std::optional<MCCoopImagePiece> piece = MCReadCoopImage(message);
            REQUIRE(piece.has_value());
            MCCoopSession::TakeSeatChangePiece(std::move(*piece));
        }
    }
}

/// <summary>
/// Port-only (Redux HD; the workspace's SPEC-coop.md, "Between missions"): the variant a co-op guest picked on CLASSIC's
/// PURCHASING stays picked as another player buys, which reads the guest's shop again.
/// </summary>
TEST_CASE_ISOLATED("game: a co-op guest's 'Mech variant picked on CLASSIC's PURCHASING stays as another player buys")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    MCTestGame::BootOptions.MenusStyle = MCInterfaceStyle::Classic;
    const MCTestGame::KeepPrefs keptPrefs;
    std::optional<MCTestGame::PinnedSaves> pinned;
    StartRoomGame(pinned);
    const std::unique_ptr<Guest> ironside = PlanWithIronside(GuestVariantPort);
    REQUIRE(ClassicPage(MCCampaignScreen::MCTab::Purchasing).Purchase().StoreTab() == MCClassicInventory::MCTab::Mechs);
    // Made before the pick: it reads the seat as the host's game, which the screen would take for every list read again.
    const MCIronsides purchase =
        ChangeIronsides([](MCCoopCompany&) { GlobalLog()->PurchaseComponents->Items.front()->Count++; });
    Settle();
    PressVariantW();
    const std::vector<int32_t> picked = VariantsShown();
    REQUIRE_EQ(std::ranges::count(picked, VariantW), 1);

    // Ironside's purchase told: the shop alone read again.
    {
        const MCAsGuestOf guest(*ironside);
        const std::weak_ptr<MCPurMech> first = GlobalLog()->PurMechList->Mechs.front();
        const uint64_t read = MCCoopCompany::ImagesRead();
        TellIronsides(purchase);
        REQUIRE(first.expired());
        REQUIRE_EQ(MCCoopCompany::ImagesRead(), read);
    }

    Settle();
    CHECK(VariantsShown() == picked);
}

/// <summary>
/// Port-only (Redux HD; the workspace's SPEC-coop.md, "Planning orders"): a co-op guest buys the last of a part and more,
/// and another player's purchase is told it before the host has done its first: the shop it's read from has the part
/// still. The first answer puts that right, the later order still out: it's gone from the store.
/// </summary>
TEST_CASE_ISOLATED(
    "game: a part a co-op guest bought the last of doesn't come back to its store with another's purchase")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    const MCTestGame::KeepPrefs keptPrefs;
    std::optional<MCTestGame::PinnedSaves> pinned;
    StartRoomGame(pinned);
    const std::unique_ptr<Guest> ironside = PlanWithIronside(ShopBetweenPort);
    static_cast<void>(SeatForOrders());
    MCTestGame::StockStore(1);
    const uint8_t part = MCStore::ListedParts().front()->MasterID;
    const auto inStore = [part]
    {
        const std::vector<std::shared_ptr<MCLogInventoryItem>>& items = GlobalLog()->PurchaseComponents->Items;
        const auto found = std::ranges::find(items, part, &MCLogInventoryItem::MasterID);
        return found != items.end() ? (*found)->Count : 0;
    };

    const MCAsGuestOf guest(*ironside);
    MCCoopHostSide::MCHostsGame host;
    REQUIRE_EQ(inStore(), 1);
    BuyOnePart();
    BuyOnePart(1);
    REQUIRE_EQ(MCPlanningActions::OrdersOut().size(), size_t{2});
    REQUIRE_EQ(inStore(), 0);
    // Ironside's purchase, this game's first not done yet.
    TellIronsides(ChangeIronsides(
        [](MCCoopCompany&)
        {
            MCTestGame::StockStore(1);
            GlobalLog()->PurchaseComponents->Items.back()->Count = 0;
        }));
    CHECK_EQ(inStore(), 1);
    host.TakeOrders();
    CHECK_EQ(host.Answer(), MCCoopAnswer::Done);
    CHECK(MCPlanningActions::Waiting());
    CHECK_EQ(inStore(), 0);
    CHECK_EQ(host.Answer(), MCCoopAnswer::Done);
    CHECK(!MCPlanningActions::Waiting());
    CHECK_EQ(inStore(), 0);
}

/// <summary>
/// Port-only (Redux HD; the workspace's SPEC-coop.md, "Seats and the save"): a MechWarrior a co-op guest's seat lost, whom
/// the seat not opened yet has a copy of, alive: the save the guest would write is the host's to the byte all the same.
/// </summary>
TEST_CASE_ISOLATED("game: a co-op guest's save is the host's with a MechWarrior lost that the unopened seat still has")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    const MCTestGame::KeepPrefs keptPrefs;
    std::optional<MCTestGame::PinnedSaves> pinned;
    StartRoomGame(pinned);
    const std::unique_ptr<Guest> ironside = PlanWithIronside(OpeningPilotPort);
    REQUIRE_EQ(Session().Campaign.Openings.size(), size_t{1});
    const MCAsGuestOf guest(*ironside);
    MCCoopHostSide::MCHostsGame host;
    int32_t lost = -1;
    host.Change(
        [&lost]
        {
            MCLogistics& logistics = *GlobalLog();
            const MCCoopCompany& opening = Session().Campaign.Openings.front();

            // (Each held here: the lost one leaves that list.)
            for (const std::shared_ptr<MCLogWarrior> warrior : logistics.AssignedWarriorList->Warriors)
            {
                if (OwnPilotStatus(*opening.WarriorList, *opening.AssignedWarriorList, warrior->DescIndex, -1) != -1)
                {
                    lost = warrior->DescIndex;
                    warrior->Health = 0.0f;
                    warrior->WarriorStatus = MCLogWarrior::StatusKilled;
                    logistics.ReleaseFallen();
                    REQUIRE_EQ(logistics.WarriorList->RemoveWarrior(*warrior), 0);
                    break;
                }
            }

            logistics.PurPilotList->SetPilotStatus(lost, MCPurPilotData::Killed);
        });
    REQUIRE(lost != -1);
    host.TellWhole();
    const std::expected<std::vector<uint8_t>, std::string> held = Session().HeldSave();
    REQUIRE(held.has_value());
    CHECK(Session().MakeSave() == held);
}

/// <summary>
/// Port-only (Redux HD; the workspace's SPEC-coop.md, "Planning orders"): another player's purchase comes to a co-op
/// guest: the shop is the host's at once, and that player's company isn't read until it's needed (the mission's start).
/// The save the guest would write meanwhile is the host's, the shop one in every seat of it; the planning over, it's
/// written.
/// </summary>
TEST_CASE_ISOLATED("game: a co-op guest reads another player's company only when it's needed, its save the host's")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    constexpr int32_t TheirPoints = 4321;
    const MCTestGame::KeepPrefs keptPrefs;
    std::optional<MCTestGame::PinnedSaves> pinned;
    StartRoomGame(pinned);
    const std::unique_ptr<Guest> ironside = PlanWithIronside(UnreadPort);
    const MCAsGuestOf guest(*ironside);
    MCCoopSession& session = Session();
    const std::string id = session.Campaign.Id;
    MCLogInventoryItem& part = *GlobalLog()->PurchaseComponents->Items.front();
    const int32_t stocked = part.Count;

    // Ironside's seat and the shop changed on the host.
    const MCIronsides ironsides = ChangeIronsides(
        [](MCCoopCompany& company)
        {
            company.ResourcePoints = TheirPoints;
            GlobalLog()->PurchaseComponents->Items.front()->Count++;
        });
    const std::vector<uint8_t>& image = ironsides.Image;
    const uint32_t serial = session.Campaign.Serial + 1;
    const uint64_t imagesRead = MCCoopCompany::ImagesRead();
    const int32_t before = CompanyOf(IronsideSeat).ResourcePoints;
    TellIronsides(ironsides);
    CHECK_EQ(session.Campaign.Serial, serial);
    CHECK(session.SeatImages()[IronsideSeat] == image);
    CHECK_EQ(GlobalLog()->PurchaseComponents->Items.front()->Count, stocked + 1);
    CHECK_EQ(MCCoopCompany::ImagesRead(), imagesRead);
    CHECK_EQ(CompanyOf(IronsideSeat).ResourcePoints, before);

    // Its save, the shop the newest in every seat.
    const std::expected<std::vector<uint8_t>, std::string> held = session.HeldSave();
    REQUIRE(held.has_value());
    const std::expected<MCCoopImages, std::string> images = MCCoopCampaign::Images(*held);
    REQUIRE(images.has_value());

    for (const std::vector<uint8_t>& seat : images->Seats)
    {
        CHECK(MCCoopShopOf(seat) == MCCoopShopOf(image));
    }

    CHECK_EQ(MCCoopCompany::ImagesRead(), imagesRead);

    // Read when it's needed: the same save made of it.
    session.ReadSeats();
    CHECK_EQ(MCCoopCompany::ImagesRead(), imagesRead + 1);
    CHECK_EQ(CompanyOf(IronsideSeat).ResourcePoints, TheirPoints);
    CHECK(session.MakeSave() == held);

    // The planning over: written.
    CHECK(MCCoopCampaign::ReadCopy(id) != held);
    MCCoopSession::TakeOwnSeatOut();
    CHECK(MCCoopCampaign::ReadCopy(id) == held);
}

/// <summary>
/// Port-only (Redux HD; the workspace's SPEC-coop.md, "Planning orders"): a co-op planning's changes are written to the
/// campaign's copy once the oldest has waited (MCCoopSession::WriteGap), not with each order, and at once when the
/// planning is over: one file, with nothing beside it.
/// </summary>
TEST_CASE_ISOLATED("game: a co-op planning's changes are saved together after a while, and as the planning ends")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    constexpr int32_t Orders = 5;
    const MCTestGame::KeepPrefs keptPrefs;
    std::optional<MCTestGame::PinnedSaves> pinned;
    StartRoomGame(pinned);
    MCPlanningRoom room(WriteMomentsPort, TwoSeats);
    MCTestGame::StockStore(Orders + 1);
    CompanyOf(IronsideSeat).ResourcePoints = PlentyOfPoints;
    const std::string id = Session().Campaign.Id;
    MCCoopHostSide::WriteCopy(Session());
    const auto buy = [&room]
    {
        const uint32_t serial = Session().Campaign.Serial;
        CHECK_EQ(room.Order(IronsideSeat, {.Op = MCCoopOp::BuyParts, .Index = MCStore::ListedParts().front()->MasterID})
                     .Answer,
                 MCCoopAnswer::Done);
        CHECK(MCSerialBefore(serial, Session().Campaign.Serial));
    };

    const std::optional<uint32_t> first = KeptSerial(id);
    CHECK_EQ(first, std::optional(Session().Campaign.Serial));

    for (int32_t order = 0; order < Orders; order++)
    {
        buy();
        CHECK_EQ(KeptSerial(id), first);
    }

    // The oldest has waited: all of them in one save.
    Session().WriteAfter = 0;
    CHECK(SettleUntil([&id] { return KeptSerial(id) == std::optional(Session().Campaign.Serial); }));
    Session().WriteAfter = MCCoopSession::WriteGap;

    // The planning over (its start and every way out of it): at once.
    buy();
    CHECK(KeptSerial(id) != std::optional(Session().Campaign.Serial));
    MCCoopSession::TakeOwnSeatOut();
    CHECK_EQ(KeptSerial(id), std::optional(Session().Campaign.Serial));
    CHECK(
        MCFileSystem::FindFiles(GamePath(SavePath, std::format("{}-*", id), MCCoopCampaign::BackupExtension)).empty());
    CHECK_EQ(MCFileSystem::FindFiles(GamePath(SavePath, std::format("{}*", id), MCCoopCampaign::CopyExtension)).size(),
             size_t{1});
}

namespace
{
    /// <summary>
    /// A co-op guest whose host is lost, the last change it was told refused by its own disk, and with
    /// <paramref name="refusedBefore"/> once in the planning already: told so at the LAN games, after who left.
    /// </summary>
    void LoseHostWithDiskFull(std::string_view port, bool refusedBefore)
    {
        const MCTestGame::KeepPrefs keptPrefs;
        std::optional<MCTestGame::PinnedSaves> pinned;
        StartRoomGame(pinned);
        const std::unique_ptr<Guest> ironside = PlanWithIronside(port);
        MakeGuestOf(*ironside);
        Session().Hosting = false;
        const std::string id = Session().Campaign.Id;
        MCCoopHostSide::MCHostsGame host;
        host.Change([] { ResourcePoints++; });
        host.TellWhole();
        MCTestGuest::BlockCoopCopy(id);

        if (refusedBefore)
        {
            Session().SaveIfDue(true);
            MCCoopCampaign::FinishKeeping();
            Session().SaveIfDue(false);
        }

        LoseSession(*ironside);
        REQUIRE(SettleUntil(BackAtLanGames));
        CHECK_EQ(MCTestGuest::DialogText(), std::format("{} has left the game.", IronsideName));
        MCRmlDialogs::Dialog()->PressMain();
        CHECK(SettleUntil([] { return MCTestGuest::DialogText() == MCCoopSession::CopyNotSavedText; }));
        MCTestGuest::UnblockCoopCopy(id);
    }
}

/// <summary>
/// Port-only (Redux HD; the workspace's SPEC-coop.md, "Leaving"): a co-op guest whose host is lost, the last change it was
/// told refused by its own disk: said at the LAN games, after who left, the room's chat having gone with the room.
/// </summary>
TEST_CASE_ISOLATED("game: a co-op guest whose last copy isn't saved as the room goes is told so at the LAN games")
{
    if (MCTestGame::Available())
    {
        LoseHostWithDiskFull(LastWriteLostPort, false);
    }
}

/// <summary>
/// Port-only (Redux HD; the workspace's SPEC-coop.md, "Leaving"): the same, its chat having said once in the planning that
/// the copy wasn't saved: tried once more as the room goes, and refused again.
/// </summary>
TEST_CASE_ISOLATED("game: a co-op guest told once its copy isn't saved is told again when the last try fails too")
{
    if (MCTestGame::Available())
    {
        LoseHostWithDiskFull(RetryLostPort, true);
    }
}

/// <summary>
/// Port-only (Redux HD; the workspace's SPEC-coop.md, "Leaving"): a co-op player who goes during the planning, a purchase
/// just made: their company as it then stood is in every save after it, still kept for them, as the others' orders go on.
/// </summary>
TEST_CASE_ISOLATED("game: a co-op player who leaves the planning has their company kept as it stood")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    const MCTestGame::KeepPrefs keptPrefs;
    std::optional<MCTestGame::PinnedSaves> pinned;
    StartRoomGame(pinned);
    MCPlanningRoom room(WentWithCompanyPort, ThreeSeats, IronsideSeat);
    const std::string id = Session().Campaign.Id;
    const std::string key = MCCoopSeatKey(id, MCTestGuest::CoopSecretFor(IronsideSeat));
    const uint32_t player = room.Player(IronsideSeat);
    const auto buys = [&room](size_t seat)
    {
        CompanyOf(seat).ResourcePoints = PlentyOfPoints;
        CHECK_EQ(room.Order(seat, {.Op = MCCoopOp::BuyParts, .Index = MCStore::ListedParts().front()->MasterID}).Answer,
                 MCCoopAnswer::Done);
    };

    buys(IronsideSeat);
    const std::vector<uint8_t> left = Session().SeatImages()[IronsideSeat];
    const int32_t points = CompanyOf(IronsideSeat).ResourcePoints;
    CHECK(points < PlentyOfPoints);
    room.Leave(IronsideSeat);
    REQUIRE(SettleUntil([player] { return MultiPlayer()->SessionManager->GetPlayer(player) == nullptr; }));
    CHECK_EQ(CompanyOf(IronsideSeat).ResourcePoints, points);
    buys(KestrelSeat);
    MCCoopHostSide::WriteCopy(Session());
    const std::expected<std::vector<uint8_t>, std::string> copy = MCCoopCampaign::ReadCopy(id);
    REQUIRE(copy.has_value());
    CHECK(MCCoopCampaign::Keeps(*copy, key));
    const std::expected<MCCoopImages, std::string> images = MCCoopCampaign::Images(*copy);
    REQUIRE(images.has_value());
    // (Kestrel's purchase changed the shop every seat's image holds, and nothing else of Ironside's.)
    const std::expected<std::vector<uint8_t>, std::string> shop = MCCoopShopOf(images->Seats[IronsideSeat]);
    REQUIRE(shop.has_value());
    CHECK(
        (MCCoopWithShop(left, *shop) == std::expected<std::vector<uint8_t>, std::string>(images->Seats[IronsideSeat])));
}

namespace
{
    /// <summary>The first unit of <paramref name="player"/>'s commander's group <paramref name="group"/>.</summary>
    constexpr int32_t FirstOf(int32_t player, int32_t group)
    {
        constexpr int32_t CommanderParts = 0x180;
        return MCMover::FirstPartId + player * CommanderParts + group * static_cast<int32_t>(MCMoverGroup::MaxMovers);
    }

    /// <summary>
    /// This game's planning in its room on <paramref name="port"/> with Ironside and Kestrel, a unit of its own and one
    /// of Kestrel's in the drop.
    /// </summary>
    struct MCThreePlanning
    {
        std::unique_ptr<Guest> Ironside;
        std::unique_ptr<Guest> Kestrel;
    };

    MCThreePlanning PlanWithTwo(std::string_view port)
    {
        HostKeptRoom(port, ThreeSeats);
        MCThreePlanning with{.Ironside = JoinAndAsk(port, IronsideName, MCTestGuest::CoopSecretFor(IronsideSeat)),
                             .Kestrel = JoinAndAsk(port, KestrelName, MCTestGuest::CoopSecretFor(KestrelSeat))};
        REQUIRE_EQ(Session().Campaign.SeatOf(with.Kestrel->Id()), std::optional(KestrelSeat));
        with.Ironside->Watch(MCMPMessageType::PrepareScenario);
        MCRoomScreen& room = RoomShown();
        REQUIRE(SettleUntil([&room] { return room.Coop().Seen().CanBegin; }));
        room.PressBegin();
        REQUIRE(SettleUntil([] { return MCCampaignMenu::Shown() && !MCScreenChange::Running(); }));
        DropOne();
        // Kestrel's first piloted 'Mech, in the third lance's first place, as its game tells it.
        Session().ReadSeats();
        const std::vector<std::shared_ptr<MCLogMech>>& mechs = CompanyOf(KestrelSeat).ForceMechList->Mechs;
        const auto piloted = std::ranges::find_if(mechs, [](const auto& mech) { return mech->PilotIndex >= 0; });
        REQUIRE(piloted != mechs.end());
        MCCoopSession::TakeDropPlaced(with.Kestrel->Id(), KestrelSeat, 0, true,
                                      static_cast<uint32_t>((*piloted)->SeatNumber));
        return with;
    }

    /// <summary>Kestrel gone from the session, as this game hears it; the planning goes on.</summary>
    void KestrelLeaves(Guest& kestrel)
    {
        kestrel.Leave();
        REQUIRE(SettleUntil([&kestrel] { return MultiPlayer()->SessionManager->GetPlayer(kestrel.Id()) == nullptr; }));
        CHECK(MCCampaignMenu::Shown());
    }

    /// <summary>The players' commanders the start file written as <paramref name="name"/> has a group for.</summary>
    std::vector<int32_t> CommandersFielded(std::string_view name)
    {
        MCFitIniFile start;
        REQUIRE_EQ(start.Open(GamePath(SaveTempPath, name, ".fit")), NO_ERR);
        std::vector<int32_t> fielded;

        for (int32_t commander = 0; commander < MCForces::MaxPlayerCommanders; commander++)
        {
            if (start.SeekBlock(std::format("Commander{}Group:0", commander)) == 0)
            {
                fielded.push_back(commander);
            }
        }

        return fielded;
    }
}

/// <summary>
/// Port fix (Redux HD; the workspace's SPEC-coop.md, "The mission's start file"): a co-op guest's mission has the units
/// of every seat its host's word to load names, a player's this game has already seen leave too: the host's has them, its
/// player still there as it said so. Red before: this game left them out, and the two played with different units.
/// </summary>
TEST_CASE_ISOLATED("game: a co-op guest's mission has the units its host's has, a player's gone as it loads too")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    const MCTestGame::KeepPrefs keptPrefs;
    std::optional<MCTestGame::PinnedSaves> pinned;
    StartRoomGame(pinned);
    const MCThreePlanning with = PlanWithTwo(RosterPort);
    MCMultiPlayer& game = *MultiPlayer();
    const int32_t kestrel = game.SessionManager->GetPlayer(with.Kestrel->Id())->PlayerNumber;
    const int32_t ironside = game.SessionManager->GetPlayer(with.Ironside->Id())->PlayerNumber;
    KestrelLeaves(*with.Kestrel);
    MakeGuestOf(*with.Ironside);

    MCMPPrepareCoopMessage prepare{};
    prepare.Header = PlainHeader(MCMPMessageType::PrepareScenario);
    prepare.Roster.Host = static_cast<int8_t>(ironside);
    prepare.Roster.Seats[static_cast<size_t>(game.CheckInId)] = 0;
    prepare.Roster.Seats[static_cast<size_t>(ironside)] = static_cast<int8_t>(IronsideSeat);
    prepare.Roster.Seats[static_cast<size_t>(kestrel)] = static_cast<int8_t>(KestrelSeat);

    // The campaign's own only: a seat twice, one it hasn't, this game's under another's commander or no such host isn't.
    const auto refused = [&prepare](const std::function<void(MCCoopRoster&)>& change)
    {
        MCCoopRoster changed = prepare.Roster;
        change(changed);
        return !MCCoopSession::HasRoster(changed);
    };

    const auto own = static_cast<size_t>(game.CheckInId);
    CHECK(MCCoopSession::HasRoster(prepare.Roster));
    CHECK(refused([kestrel](MCCoopRoster& roster) { roster.Seats[static_cast<size_t>(kestrel)] = IronsideSeat; }));
    CHECK(refused([kestrel](MCCoopRoster& roster)
                  { roster.Seats[static_cast<size_t>(kestrel)] = static_cast<int8_t>(ThreeSeats.size()); }));
    CHECK(refused([kestrel](MCCoopRoster& roster) { roster.Seats[static_cast<size_t>(kestrel)] = -2; }));
    CHECK(refused([own](MCCoopRoster& roster) { std::swap(roster.Seats[own], roster.Seats.back()); }));
    CHECK(refused([](MCCoopRoster& roster) { roster.Host = -1; }));
    CHECK(refused([](MCCoopRoster& roster) { roster.Host = MaxLinkupPlayers; }));
    CHECK(refused([](MCCoopRoster& roster) { roster.Host = MaxLinkupPlayers - 1; }));

    with.Ironside->SendTo(game.SessionManager->MyPlayerID, prepare);
    REQUIRE(SettleUntil([] { return Scenario() != nullptr && GlobalLog() == nullptr; }));
    CHECK(GetMoverFromPartId(FirstOf(game.CheckInId, 0)) != nullptr);
    const std::shared_ptr<MCMover> left = GetMoverFromPartId(FirstOf(kestrel, 0));
    REQUIRE(left != nullptr);
    CHECK_EQ(left->GetCommanderId(), kestrel);
    // In its player's roster, for the host's game to hand on.
    CHECK(LockObject(game.PlayerMoverRoster[static_cast<size_t>(kestrel)][0]) == left);
}

/// <summary>
/// Port fix (Redux HD; the workspace's SPEC-coop.md, "The mission's start file"): a co-op host's word to load names the
/// seats in the mission, and its own start file, written again as the mission loads, has them still, one gone since too.
/// Red before: the word named nobody, and the host's second file left the gone player's units out.
/// </summary>
TEST_CASE_ISOLATED("game: a co-op host's word to load says who plays, and its own mission has them though one has gone")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    const MCTestGame::KeepPrefs keptPrefs;
    std::optional<MCTestGame::PinnedSaves> pinned;
    StartRoomGame(pinned);
    const MCThreePlanning with = PlanWithTwo(HostsRosterPort);
    MCMultiPlayer& game = *MultiPlayer();
    MCSessionManager& manager = *game.SessionManager;
    const int32_t kestrel = manager.GetPlayer(with.Kestrel->Id())->PlayerNumber;
    const int32_t ironside = manager.GetPlayer(with.Ironside->Id())->PlayerNumber;

    // The host's commander is the mission's player's: a room left to a guest (commander 3 here). Beside an earlier build
    // there's no roster.
    constexpr int32_t LeftTo = 3;
    const int32_t numbered = std::exchange(game.CheckInId, LeftTo);
    CHECK_EQ(MCCoopSession::RosterNow().value_or(MCCoopRoster()).Host, LeftTo);
    game.LearnFeatures(with.Ironside->Id(), MCMatchFeature::Supported & ~MCMatchFeature::CoopRoster, "the test");
    CHECK(!MCCoopSession::RosterNow().has_value());
    game.LearnFeatures(with.Ironside->Id(), MCMatchFeature::Supported, "the test");
    game.CheckInId = numbered;
    // Nor is one the host has taken out of the game in it.
    const std::shared_ptr<MCFidpPlayer> removed = manager.GetPlayer(with.Kestrel->Id());
    removed->HasPlayerNumber = false;
    CHECK_EQ(MCCoopSession::RosterNow().value_or(MCCoopRoster()).Seats[static_cast<size_t>(kestrel)],
             MCCoopRoster::NoSeat);
    removed->HasPlayerNumber = true;

    constexpr int32_t KestrelTons = 45;
    game.CoopDropTons[with.Kestrel->Id()] = KestrelTons;
    game.SendPrepareScenario();
    REQUIRE(game.PrepareScenarioReceived);
    // Kestrel out of the session before the load, its leave not handled yet.
    REQUIRE_EQ(std::erase_if(manager.Players, [&](const auto& player) { return player->Id == with.Kestrel->Id(); }),
               1u);
    const MCBuildingLabel label{.PartId = 0x1000, .Text = "West Pump"};
    {
        const MCNamedBuilding named(GlobalLog()->MpMissionName, label);
        REQUIRE_EQ(GlobalLog()->PrepareScenario(GlobalLog()->MpMissionName, UnusedStartFile), 0);
    }

    CHECK((CommandersFielded(UnusedStartFile) == std::vector{game.CheckInId, kestrel}));
    // Its map maker's names for buildings go with it, as with a single player's.
    CHECK(MCNamedBuilding::InStart(UnusedStartFile) == std::vector{label});
    // Their weight is dropped with them: the bonus for tons left over is the mission's.
    CHECK_EQ(game.CoopOthersTons(), KestrelTons);

    for (const uint64_t until = SDL_GetTicks() + MostAskWaitMs;
         with.Ironside->Watched(MCMPMessageType::PrepareScenario).empty() && SDL_GetTicks() < until;)
    {
        SDL_Delay(1);
    }

    const std::vector<std::vector<uint8_t>> heard = with.Ironside->Watched(MCMPMessageType::PrepareScenario);
    REQUIRE_EQ(heard.size(), size_t{1});
    REQUIRE_EQ(heard.front().size(), sizeof(MCMPPrepareCoopMessage));
    MCCoopRoster expected;
    expected.Seats[static_cast<size_t>(game.CheckInId)] = 0;
    expected.Seats[static_cast<size_t>(ironside)] = static_cast<int8_t>(IronsideSeat);
    expected.Seats[static_cast<size_t>(kestrel)] = static_cast<int8_t>(KestrelSeat);
    CHECK((ReadLinkupMessage<MCMPPrepareCoopMessage>(heard.front()).Roster == expected));

    // A seat the campaign hasn't, as after a table of fewer, is nobody's.
    CHECK(MCCoopSession::InRoster(with.Kestrel->Id()));
    game.CoopRoster->Seats[static_cast<size_t>(kestrel)] = static_cast<int8_t>(ThreeSeats.size());
    CHECK(!MCCoopSession::InRoster(with.Kestrel->Id()));
}

/// <summary>
/// Port fix (Redux HD; the workspace's SPEC-coop.md, "Leaving"): a mission played in a room left to this game, its host
/// commander 1, has the mission's held units in its host's second group, where the scripts look for them, and the
/// scripts' names for the player's units are its host's. Red before: they went to commander 0's, nobody's now, past a
/// first group it hadn't, and in none: 2-1 fails its escort at once so.
/// </summary>
TEST_CASE_ISOLATED("game: a co-op room left to a guest plays 2-1 with its held 'Mech, its new host's")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    if (const auto folder = MCTest::Option(FolderOption); folder.has_value())
    {
        HostUntilLeft(MCFileSystem::FromUtf8(*folder), EscortLeftPort, true);
        return;
    }

    MCScratchFolder folder("mc_tests_coop_held", EscortLeftPort);
    // Before this game opens its sockets, which the peer would hold too.
    MCTestGuest::PeerProcess fox(HostName, {{std::string(FolderOption), MCFileSystem::ToUtf8(folder.Path())}});
    const MCTestGame::KeepPrefs keptPrefs;
    std::optional<MCTestGame::PinnedSaves> pinned;
    StartRoomGame(pinned);
    static_cast<void>(JoinWithACopy(folder.Path(), fox, EscortLeftPort, true));
    Settle();
    MCTwoGames::Say(folder.Path() / SeenSignal, "1");
    MCTwoGames::PlayTo("the room this game's", [] { return MultiPlayer()->IsHost != 0 && Session().Hosting; });
    CHECK(fox.Passed());

    // The campaign at 2-1, a unit of this game's in the drop.
    constexpr std::string_view Escort = "mis0201";
    const std::vector<std::string>& missions = Mission()->Scenarios;
    const auto escort = std::ranges::find_if(missions, [Escort](const std::string& mission)
                                             { return MCPort::StrICmp(mission, Escort) == 0; });
    REQUIRE(escort != missions.end());
    Session().Campaign.Mission = static_cast<int32_t>(escort - missions.begin());
    Session().ChooseMission();
    REQUIRE(SettleUntil(
        [Escort]
        {
            return MCCoopRoom::MissionOf(GlobalLog()->Room.LoadedMission) == std::string(Escort) &&
                   RoomShown().Coop().Seen().CanBegin;
        }));
    RoomShown().PressBegin();
    REQUIRE(SettleUntil([] { return MCCampaignMenu::Shown() && !MCScreenChange::Running(); }));
    DropOne();
    PressBeginMission();
    REQUIRE(SettleUntil([] { return Scenario() != nullptr && GlobalLog() == nullptr; }));

    constexpr int32_t NextHost = 1;
    constexpr int32_t PlayersSecondLance = 2;
    REQUIRE_EQ(MultiPlayer()->CheckInId, NextHost);
    const std::vector<std::shared_ptr<MCMover>> held = GetGroupMovers(PlayersSecondLance);
    REQUIRE_EQ(held.size(), size_t{1});
    CHECK_EQ(held.front()->PartId, FirstOf(NextHost, 1));
    CHECK_EQ(held.front()->GetCommanderId(), NextHost);
    // By the mission's own numbers: the held 'Mech, and the player's first unit.
    CHECK(GetMoverFromPartId(MCCoopIds::FromScript(FirstOf(0, 1))) == held.front());
    const std::shared_ptr<MCMover> own = GetMoverFromPartId(MCCoopIds::FromScript(FirstOf(0, 0)));
    REQUIRE(own != nullptr);
    CHECK_EQ(own->PartId, FirstOf(NextHost, 0));
    CHECK_EQ(MCCoopIds::ToScript(own->PartId), FirstOf(0, 0));
    // The script's lists of the players' units have the host's first.
    constexpr int32_t PlayersFirstLance = 1;
    CHECK(ScriptGroups(PlayersFirstLance).front() == CommanderById(NextHost)->GetGroup(0));

    // The script, some seconds of it: no objective failed.
    constexpr float Played = 5.0f;
    MCTwoGames::PlayTo("the mission", [] { return MultiPlayer()->InMission && !Scenario()->StartingUp; });
    const float started = ScenarioTime;
    MCTwoGames::PlayTo("some seconds of it", [started] { return ScenarioTime > started + Played; });

    for (int32_t objective = 0; Scenario()->Objectives.IsValid(objective); objective++)
    {
        MCTest::Scope which(std::format("objective {}", objective));
        CHECK(Scenario()->Objectives.Status(objective) != MCScenarioObjective::Failed);
    }

    // A strike the script calls for the player is its host's.
    constexpr int32_t SmallStrikeObject = 0xf9;
    const std::shared_ptr<MCCommander> commander = CommanderById(NextHost);
    commander->SetNumSmallStrikes(1);
    MCTacticalInterface::CallStrike(SmallStrikeObject, own->GetPosition(), nullptr, false, false, 0);
    CHECK_EQ(commander->NumSmallStrikes, 0);
}

// ---- Trades and ComStar (the workspace's SPEC-coop.md) ----

namespace
{
    constexpr std::string_view TradePort = "29532";
    constexpr std::string_view OffersPort = "29534";
    constexpr std::string_view NoTradesPort = "29536";
    constexpr std::string_view ComStarPort = "29538";
    constexpr std::string_view GuestsTradePort = "29540";
    /// <summary>What an offer asks, and what its other seat has. (Not a test's own: Visual C++ has none of those as a
    /// parameter's default.)</summary>
    constexpr int32_t OfferPoints = 500;

    /// <summary>The trades <paramref name="room"/>'s guest of seat <paramref name="seat"/> was told, with the word on each.</summary>
    std::vector<std::pair<MCCoopTradeAct, uint32_t>> TradesTold(const MCPlanningRoom& room, size_t seat)
    {
        std::vector<std::pair<MCCoopTradeAct, uint32_t>> told;

        for (const std::vector<uint8_t>& message : room.Sent(seat, MCMPMessageType::CoopTradeTold))
        {
            const auto trade = MCReadCoopTrade(message);
            REQUIRE(trade.has_value());
            told.emplace_back(trade->first, trade->second.Number);
        }

        return told;
    }

    /// <summary>
    /// The last word the guests of <paramref name="room"/> were told, both alike but for what was refused one alone, once
    /// it's on trade <paramref name="number"/>.
    /// </summary>
    MCCoopTradeAct LastTold(const MCPlanningRoom& room, uint32_t number)
    {
        std::optional<MCCoopTradeAct> word;
        const auto told = [&]
        {
            auto one = TradesTold(room, IronsideSeat);
            auto other = TradesTold(room, KestrelSeat);

            for (auto* const words : {&one, &other})
            {
                std::erase_if(*words, [](const auto& said) { return said.first == MCCoopTradeAct::Refused; });
            }

            if (one.empty() || one != other || one.back().second != number)
            {
                return false;
            }

            word = one.back().first;
            return true;
        };

        REQUIRE(SettleUntil(told));
        return *word;
    }

    /// <summary>
    /// Whether the guests of <paramref name="room"/> come to be told <paramref name="act"/> of trade
    /// <paramref name="number"/>, last of all.
    /// </summary>
    bool Told(const MCPlanningRoom& room, uint32_t number, MCCoopTradeAct act)
    {
        return SettleUntil([&] { return LastTold(room, number) == act; });
    }

    /// <summary>One <paramref name="kind"/> thing numbered <paramref name="number"/>, given or asked for.</summary>
    MCCoopTraded One(MCCoopThing kind, uint32_t number)
    {
        return {.Kind = kind, .Thing = number};
    }

    /// <summary>What every seat holds between them: a line for each unit, MechWarrior and part, and the points, none by its seat or number.</summary>
    std::vector<std::string> AllHeld()
    {
        std::vector<std::string> held;
        std::map<uint8_t, int32_t> parts;
        int64_t points = 0;

        for (size_t seat = 0; seat < Session().Campaign.Seats.size(); seat++)
        {
            std::optional<MCCoopSeatInUse> inUse;

            if (Session().OwnSeatIn != seat)
            {
                inUse.emplace(CompanyOf(seat));
            }

            const MCLogistics& logistics = *GlobalLog();

            for (const MCLogMechList& list : {std::cref(*logistics.MechList), std::cref(*logistics.ForceMechList)})
            {
                for (const std::shared_ptr<MCLogMech>& mech : list.Mechs)
                {
                    held.push_back(std::format("'Mech {} armour {}", mech->FileName, mech->Armor[0].CurArmor));
                }
            }

            for (const MCLogVehicleList& list :
                 {std::cref(*logistics.VehicleList), std::cref(*logistics.ForceVehicleList)})
            {
                for (const std::shared_ptr<MCLogVehicle>& vehicle : list.Vehicles)
                {
                    held.push_back(std::format("vehicle {}", vehicle->FileName));
                }
            }

            for (const MCLogWarriorList& list :
                 {std::cref(*logistics.WarriorList), std::cref(*logistics.AssignedWarriorList)})
            {
                for (const std::shared_ptr<MCLogWarrior>& pilot : list.Warriors)
                {
                    held.push_back(std::format("MechWarrior {}", pilot->Callsign));
                }
            }

            for (const std::shared_ptr<MCLogInventoryItem>& item : logistics.ComponentInventory->Items)
            {
                parts[item->MasterID] += item->Count;
            }

            points += ResourcePoints;
        }

        for (const auto& [part, count] : parts)
        {
            held.push_back(std::format("part {} x{}", part, count));
        }

        held.push_back(std::format("points {}", points));
        std::ranges::sort(held);
        return held;
    }

    /// <summary>Seat <paramref name="seat"/>, a guest's, given a spare vehicle, MechWarrior, 'Mech (worn) and copies of a part to trade, and points.</summary>
    struct MCToTrade
    {
        explicit MCToTrade(size_t seat, int32_t points = PlentyOfPoints)
        {
            {
                const MCCoopSeatInUse inUse(CompanyOf(seat));
                MCLogistics& logistics = *GlobalLog();
                const std::shared_ptr<MCLogVehicle> vehicle =
                    logistics.VehicleList->AddVehicle(VehicleProfiles.front(), false, true, false);
                const auto hired =
                    std::ranges::find(logistics.PurPilotList->Pilots, MCPurPilotData::OffShop, &MCPurPilotData::Status);
                REQUIRE(hired != logistics.PurPilotList->Pilots.end());
                (*hired)->Status = MCPurPilotData::ForHire;
                ResourcePoints = std::numeric_limits<int32_t>::max() / 2;
                MCStore::HirePilot(**hired, 0);
                // (A part each of the two guests' seats has a row for: a new kind's row is the last till the seat is next read.)
                const auto shared = std::ranges::find_if(
                    logistics.ComponentInventory->Items,
                    [](const std::shared_ptr<MCLogInventoryItem>& item)
                    {
                        return std::ranges::all_of(
                            std::array{IronsideSeat, KestrelSeat}, [&item](size_t each)
                            { return CompanyOf(each).ComponentInventory->GetIndexFromMasterID(item->MasterID) >= 0; });
                    });
                REQUIRE(shared != logistics.ComponentInventory->Items.end());
                MasterID = (*shared)->MasterID;
                (*shared)->Count = Copies;
                logistics.MechList->Clear();
                const std::shared_ptr<MCLogMech> worn = logistics.MechList->AddMech(AlikeProfile, false, true, true);
                worn->Armor[0].CurArmor = WornArmour;
                worn->TakeArrivalState();
                logistics.MechList->AddMech(AlikeProfile, false, true, true);
                logistics.NumberHoldings();
                logistics.GiveSeatNumbers();
                ResourcePoints = points;
                Mech = worn->SeatNumber;
                Vehicle = vehicle->SeatNumber;
                Pilot = logistics.WarriorList->Warriors.back()->SeatNumber;
                Callsign = logistics.WarriorList->Warriors.back()->Callsign;
            }

            Session().SeatChanged(seat);
        }

        static constexpr int32_t Copies = 3;
        uint32_t Mech = 0;
        uint32_t Vehicle = 0;
        uint32_t Pilot = 0;
        std::string Callsign;
        uint8_t MasterID = 0;
    };
}

/// <summary>
/// Port-only (Redux HD; the workspace's SPEC-coop.md, "Trades and ComStar"): a gift of every kind of thing is done at once,
/// a swap once the other player accepts, a guest's with a guest and with the host: each thing in one seat alone, nothing made or lost
/// between them, the MechWarrior for hire to none, and every seat the guests read the host's field by field.
/// </summary>
TEST_CASE_ISOLATED(
    "game: a co-op trade moves 'Mechs, vehicles, MechWarriors, parts and points between seats, none lost")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    constexpr int32_t Points = 500;
    const MCTestGame::KeepPrefs keptPrefs;
    std::optional<MCTestGame::PinnedSaves> pinned;
    StartRoomGame(pinned);
    const MCPlanningRoom room(TradePort, ThreeSeats);
    const MCToTrade has(IronsideSeat);
    const std::vector<std::string> before = AllHeld();

    // Ironside to Kestrel, for nothing: done as it's asked.
    MCCoopTrade gift{.Number = 1,
                     .From = static_cast<uint8_t>(IronsideSeat),
                     .To = static_cast<uint8_t>(KestrelSeat),
                     .Gives = {.Things = {One(MCCoopThing::Mech, has.Mech),
                                          One(MCCoopThing::Vehicle, has.Vehicle),
                                          One(MCCoopThing::MechWarrior, has.Pilot),
                                          {.Kind = MCCoopThing::Part, .Thing = has.MasterID, .Count = 2}},
                               .Points = Points}};
    const int32_t kestrels = CompanyOf(KestrelSeat).ResourcePoints;
    MCCoopSession::TakeTrade(room.Player(IronsideSeat), MCCoopTradeAct::Make, gift);
    CHECK(Told(room, 1, MCCoopTradeAct::Done));
    CheckGuestsHoldAsHost(room, IronsideSeat, true, 1);
    CheckGuestsHoldAsHost(room, KestrelSeat, true);
    CHECK(AllHeld() == before);
    // (A guest's copy written between the two, half the trade in it, is no newer than a whole one.)
    const std::vector<MCCoopImageHead> states = room.StatesSent();
    REQUIRE(states.size() >= 2);
    CHECK_EQ(states.back().Serial, Session().Campaign.Serial);
    CHECK_EQ(states[states.size() - 2].Serial, Session().Campaign.Serial - 1);
    const MCCoopCompany& kestrel = CompanyOf(KestrelSeat);
    const MCCoopCompany& ironside = CompanyOf(IronsideSeat);
    REQUIRE(!kestrel.MechList->Mechs.empty());
    const auto worn = std::ranges::find_if(kestrel.MechList->Mechs, [](const std::shared_ptr<MCLogMech>& mech)
                                           { return mech->Armor[0].CurArmor == WornArmour; });
    REQUIRE(worn != kestrel.MechList->Mechs.end());
    CHECK((*worn)->SeatNumber != 0);
    CHECK(!std::ranges::contains(NumbersIn(ironside.MechList->Mechs), has.Mech));
    CHECK(std::ranges::contains(kestrel.WarriorList->Warriors, has.Callsign, &MCLogWarrior::Callsign));
    CHECK(!std::ranges::contains(ironside.WarriorList->Warriors, has.Callsign, &MCLogWarrior::Callsign));
    CHECK_EQ(kestrel.ResourcePoints, kestrels + Points);
    CHECK_EQ(ironside.ResourcePoints, PlentyOfPoints - Points);
    const auto entry = std::ranges::find(GlobalLog()->PurPilotList->Pilots, has.Callsign, &MCPurPilotData::Callsign);
    REQUIRE(entry != GlobalLog()->PurPilotList->Pilots.end());
    CHECK_EQ((*entry)->Status, MCPurPilotData::Hired);

    // Ironside's whole 'Mech for the host's points: done once the host accepts.
    ResourcePoints = PlentyOfPoints;
    Session().OwnSeatChanged();
    const std::vector<std::string> then = AllHeld();
    REQUIRE(!ironside.MechList->Mechs.empty());
    const size_t hosts = GlobalLog()->MechList->Mechs.size();
    const MCCoopTrade swap{.Number = 2,
                           .From = static_cast<uint8_t>(IronsideSeat),
                           .To = static_cast<uint8_t>(*Session().OwnSeatIn),
                           .Gives = {.Things = {One(MCCoopThing::Mech, ironside.MechList->Mechs.back()->SeatNumber)}},
                           .Asks = {.Points = Points}};
    MCCoopSession::TakeTrade(room.Player(IronsideSeat), MCCoopTradeAct::Make, swap);
    CHECK(Told(room, 2, MCCoopTradeAct::Out));
    REQUIRE_EQ(Session().Offers().size(), size_t{1});
    CHECK(Session().Offers().at(IronsideSeat).Trade == swap);
    CHECK(AllHeld() == then);
    REQUIRE(Session().SayOfTrade(MCCoopTradeAct::Accept, swap).has_value());
    CHECK(Told(room, 2, MCCoopTradeAct::Done));
    CHECK(Session().Offers().empty());
    CHECK(!Session().TradeUnanswered());
    CHECK_EQ(GlobalLog()->MechList->Mechs.size(), hosts + 1);
    CHECK_EQ(ResourcePoints, PlentyOfPoints - Points);
    CHECK(AllHeld() == then);
    CheckGuestsHoldAsHost(room, IronsideSeat, true, 1);
    CheckGuestsHoldAsHost(room, *Session().OwnSeatIn, true);

    // The host's own gift, and its line in everyone's chat.
    REQUIRE_EQ(Session().SayOfTrade(MCCoopTradeAct::Make,
                                    {.To = static_cast<uint8_t>(KestrelSeat), .Gives = {.Points = Points}}),
               std::optional(uint32_t{1}));
    CHECK(Told(room, 1, MCCoopTradeAct::Done));
    CHECK((Session().WordOnOwnTrade(1) == std::optional(MCCoopTradeAct::Done)));
    CHECK_EQ(kestrel.ResourcePoints, kestrels + 2 * Points);
    CHECK_EQ(TimesNoticed(std::format(MCCoopSession::TradeGivenFormat, HostName, KestrelName, "500 RP")), 1);

    // A gift to the host while its player holds something waits for their hand, and its maker's next word with it out is
    // refused, however many come: never done under the host's hand.
    const int32_t hosts0 = ResourcePoints;
    const auto toHost = [](uint32_t number)
    {
        return MCCoopTrade{.Number = number,
                           .From = static_cast<uint8_t>(IronsideSeat),
                           .To = static_cast<uint8_t>(*Session().OwnSeatIn),
                           .Gives = {.Points = Points}};
    };

    MCPlanningActions::Busy();

    for (const uint32_t number : {3U, 4U, 5U})
    {
        MCCoopSession::TakeTrade(room.Player(IronsideSeat), MCCoopTradeAct::Make, toHost(number));
    }

    REQUIRE(SettleUntil(
        [&room] { return TradesTold(room, IronsideSeat).back() == std::pair(MCCoopTradeAct::Refused, uint32_t{5}); }));
    CHECK_EQ(ResourcePoints, hosts0);

    for (int frame = 0; frame < 3; ++frame)
    {
        MCPlanningActions::Tend();
    }

    CHECK(Told(room, 3, MCCoopTradeAct::Done));
    CHECK_EQ(ResourcePoints, hosts0 + Points);
}

/// <summary>
/// Port-only (Redux HD; the workspace's SPEC-coop.md, "Trades and ComStar"): an offer stands until it's answered, taken
/// back or replaced by its maker's next, and goes everywhere as soon as it couldn't be done: a thing in it sold or in the
/// force, points spent, a player gone. One the seats don't hold, or one answered by another's player or as it isn't, is
/// refused, nothing moved.
/// </summary>
TEST_CASE_ISOLATED("game: a co-op offer goes everywhere once it's answered, replaced or couldn't be done any more")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    const MCTestGame::KeepPrefs keptPrefs;
    std::optional<MCTestGame::PinnedSaves> pinned;
    StartRoomGame(pinned);
    MCPlanningRoom room(OffersPort, ThreeSeats);
    const MCToTrade has(IronsideSeat);
    CompanyOf(KestrelSeat).ResourcePoints = OfferPoints;
    Session().SeatChanged(KestrelSeat);
    const std::vector<std::string> before = AllHeld();
    const auto offerOf = [](uint32_t number, const MCCoopTraded& thing, int32_t asks = OfferPoints)
    {
        return MCCoopTrade{.Number = number,
                           .From = static_cast<uint8_t>(IronsideSeat),
                           .To = static_cast<uint8_t>(KestrelSeat),
                           .Gives = {.Things = {thing}},
                           .Asks = {.Points = asks}};
    };

    // The word a guest's gets: told to both, but one refused to them alone.
    const auto say = [&room](size_t seat, MCCoopTradeAct act, const MCCoopTrade& trade)
    {
        const size_t before = TradesTold(room, seat).size();
        const size_t other = seat == IronsideSeat ? KestrelSeat : IronsideSeat;
        const size_t others = TradesTold(room, other).size();
        MCCoopSession::TakeTrade(room.Player(seat), act, trade);
        REQUIRE(SettleUntil([&] { return TradesTold(room, seat).size() > before; }));
        const auto [word, number] = TradesTold(room, seat).back();
        CHECK_EQ(number, trade.Number);

        if (word != MCCoopTradeAct::Refused)
        {
            return LastTold(room, trade.Number);
        }

        CHECK_EQ(TradesTold(room, other).size(), others);
        return word;
    };

    const MCCoopTraded mech = One(MCCoopThing::Mech, has.Mech);
    const MCCoopTraded vehicle = One(MCCoopThing::Vehicle, has.Vehicle);

    // Not there, more than there is, more points than the other has.
    CHECK_EQ(say(IronsideSeat, MCCoopTradeAct::Make, offerOf(1, One(MCCoopThing::Mech, has.Vehicle + 1000))),
             MCCoopTradeAct::Refused);
    CHECK_EQ(say(IronsideSeat, MCCoopTradeAct::Make,
                 offerOf(2, {.Kind = MCCoopThing::Part, .Thing = has.MasterID, .Count = 1000})),
             MCCoopTradeAct::Refused);
    CHECK_EQ(say(IronsideSeat, MCCoopTradeAct::Make, offerOf(3, mech, OfferPoints + 1)), MCCoopTradeAct::Refused);
    CHECK(Session().Offers().empty());

    // Out: another's word on it, and an answer to one that isn't it, do nothing.
    const MCCoopTrade first = offerOf(4, mech);
    CHECK_EQ(say(IronsideSeat, MCCoopTradeAct::Make, first), MCCoopTradeAct::Out);
    CHECK_EQ(say(IronsideSeat, MCCoopTradeAct::Accept, first), MCCoopTradeAct::Refused);
    CHECK_EQ(say(KestrelSeat, MCCoopTradeAct::TakeBack, first), MCCoopTradeAct::Refused);
    CHECK_EQ(say(KestrelSeat, MCCoopTradeAct::Accept, offerOf(4, mech, 1)), MCCoopTradeAct::Refused);
    CHECK_EQ(Session().Offers().size(), size_t{1});

    // Declined; taken back; replaced, an answer to the one before refused.
    CHECK_EQ(say(KestrelSeat, MCCoopTradeAct::Decline, first), MCCoopTradeAct::Declined);
    CHECK(Session().Offers().empty());
    CHECK_EQ(say(KestrelSeat, MCCoopTradeAct::Accept, first), MCCoopTradeAct::Refused);
    const MCCoopTrade second = offerOf(5, mech);
    CHECK_EQ(say(IronsideSeat, MCCoopTradeAct::Make, second), MCCoopTradeAct::Out);
    CHECK_EQ(say(IronsideSeat, MCCoopTradeAct::TakeBack, second), MCCoopTradeAct::TakenBack);
    const MCCoopTrade third = offerOf(6, mech);
    const MCCoopTrade fourth = offerOf(7, vehicle);
    CHECK_EQ(say(IronsideSeat, MCCoopTradeAct::Make, third), MCCoopTradeAct::Out);
    CHECK_EQ(say(IronsideSeat, MCCoopTradeAct::Make, fourth), MCCoopTradeAct::Out);
    REQUIRE_EQ(Session().Offers().size(), size_t{1});
    CHECK(Session().Offers().at(IronsideSeat).Trade == fourth);
    CHECK_EQ(say(KestrelSeat, MCCoopTradeAct::Accept, third), MCCoopTradeAct::Refused);
    CHECK(AllHeld() == before);

    // A thing of it put in the force, sold; the other's points spent: off everywhere.
    const std::string vehicleFile = VehiclesIn(*CompanyOf(IronsideSeat).VehicleList).back();
    MCCoopOrder joins{
        .Op = MCCoopOp::JoinForce, .Kind = MCCoopUnitKind::Vehicle, .Unit = has.Vehicle, .Name = vehicleFile};
    joins.Seat = static_cast<uint8_t>(IronsideSeat);
    // (At once: taken out again in the same frame, it isn't what was offered.)
    MCCoopSession::TakeOrder(room.Player(IronsideSeat), joins);
    CHECK(Session().Offers().empty());
    CHECK(Told(room, 7, MCCoopTradeAct::Off));
    CHECK_EQ(say(IronsideSeat, MCCoopTradeAct::Make, offerOf(8, mech)), MCCoopTradeAct::Out);
    CHECK_EQ(
        room.Order(IronsideSeat, MechOrderOf(MCCoopOp::SellMech, has.Mech, SpareFile(IronsideSeat, has.Mech))).Answer,
        MCCoopAnswer::Done);
    CHECK(Told(room, 8, MCCoopTradeAct::Off));
    const MCCoopTraded pilot = One(MCCoopThing::MechWarrior, has.Pilot);
    CHECK_EQ(say(IronsideSeat, MCCoopTradeAct::Make, offerOf(9, pilot)), MCCoopTradeAct::Out);
    CompanyOf(KestrelSeat).ResourcePoints = 0;
    Session().SeatChanged(KestrelSeat);
    MCPlanningActions::Tend();
    CHECK(Told(room, 9, MCCoopTradeAct::Off));

    // Its other player gone: off, and nothing for one who isn't there.
    CompanyOf(KestrelSeat).ResourcePoints = OfferPoints;
    Session().SeatChanged(KestrelSeat);
    CHECK_EQ(say(IronsideSeat, MCCoopTradeAct::Make, offerOf(10, pilot)), MCCoopTradeAct::Out);
    const uint32_t ironside = room.Player(IronsideSeat);
    room.Leave(KestrelSeat);
    REQUIRE(SettleUntil(
        []
        {
            MCPlanningActions::Tend();
            return Session().Offers().empty();
        }));
    const auto toldIronside = [&room] { return TradesTold(room, IronsideSeat).back(); };
    REQUIRE(SettleUntil([&] { return toldIronside() == std::pair(MCCoopTradeAct::Off, uint32_t{10}); }));
    MCCoopSession::TakeTrade(ironside, MCCoopTradeAct::Make, offerOf(11, pilot, 0));
    REQUIRE(SettleUntil([&] { return toldIronside() == std::pair(MCCoopTradeAct::Refused, uint32_t{11}); }));
}

/// <summary>
/// Port-only (Redux HD; the workspace's SPEC-coop.md, "Trades and ComStar"): with a game in the room whose build has no
/// trades nobody trades; ComStar's orders are the seat's own, and a debt grows whatever the room's builds.
/// </summary>
TEST_CASE_ISOLATED("game: a co-op room with a game that has no trades trades nothing")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    const MCTestGame::KeepPrefs keptPrefs;
    std::optional<MCTestGame::PinnedSaves> pinned;
    StartRoomGame(pinned);
    MCPlanningRoom room(NoTradesPort, ThreeSeats, std::nullopt, MCMatchFeature::CoopTrades);
    CompanyOf(IronsideSeat).ResourcePoints = PlentyOfPoints;
    Session().SeatChanged(IronsideSeat);
    const std::vector<std::string> before = AllHeld();
    CHECK(!Session().TradesHere());
    CHECK(!Session().SayOfTrade(MCCoopTradeAct::Make, {.To = 1, .Gives = {.Points = 1}}).has_value());
    MCCoopSession::TakeTrade(room.Player(IronsideSeat), MCCoopTradeAct::Make,
                             {.Number = 1, .From = 1, .To = 2, .Gives = {.Points = 1}});
    REQUIRE(SettleUntil([&room] { return !TradesTold(room, IronsideSeat).empty(); }));
    CHECK((TradesTold(room, IronsideSeat).back() == std::pair(MCCoopTradeAct::Refused, uint32_t{1})));
    CHECK(TradesTold(room, KestrelSeat).empty());
    // Nor does ComStar lend there.
    CHECK_EQ(room.Order(IronsideSeat, {.Op = MCCoopOp::Borrow, .Name = "1000"}).Answer, MCCoopAnswer::Refused);
    CHECK_EQ(CompanyOf(IronsideSeat).ComStar.Owed, 0);
    CHECK(AllHeld() == before);
}

/// <summary>
/// Port-only (Redux HD; the workspace's SPEC-coop.md, "Trades and ComStar"): after a won mission each player who finished
/// it pays ComStar its interest and lease from their points, the mission's among them, owing what those don't cover; one who
/// was away pays nothing.
/// </summary>
TEST_CASE_ISOLATED("game: a co-op win takes ComStar's interest and lease from its finishers' points, and no one else's")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    constexpr int32_t Owed = 10'000;
    constexpr int32_t Held = 50'000;
    // The mission's pay, all Ironside has: less than their interest.
    constexpr int32_t Share = 1'000;
    const MCTestGame::KeepPrefs keptPrefs;
    std::optional<MCTestGame::PinnedSaves> pinned;
    StartRoomGame(pinned);
    HostKeptRoom(ComStarPort, ThreeSeats);

    for (const size_t seat : {size_t{0}, IronsideSeat, KestrelSeat})
    {
        {
            const MCCoopSeatInUse inUse(CompanyOf(seat));
            REQUIRE(MCComStar::Borrow(Owed));
            REQUIRE((seat == IronsideSeat || MCComStar::Lease()));
        }

        CompanyOf(seat).ResourcePoints = seat == IronsideSeat ? 0 : Held;
        Session().SeatChanged(seat);
    }

    MCCoopAfterMission after = MCCoopHostSide::WinFor(Session().Campaign, Share);
    after.Finishers = {0, IronsideSeat};
    Session().AfterMission = std::move(after);
    MCCoopSession::ApplyResults();
    const auto stands = [](size_t seat, int32_t points, int32_t taken, int32_t owed)
    {
        const MCTest::Scope whose(std::format("seat {}", seat));
        CHECK_EQ(CompanyOf(seat).ResourcePoints, points);
        CHECK_EQ(CompanyOf(seat).ComStar.Taken, taken);
        CHECK_EQ(CompanyOf(seat).ComStar.Owed, owed);
        CHECK_EQ(CompanyOf(seat).ComStar.Added, owed - Owed);
    };

    stands(0, Held + Share - 16'500, 16'500, Owed);
    stands(IronsideSeat, 0, Share, Owed + 500);
    stands(KestrelSeat, Held + Share, 0, Owed);

    // The first planning of a session tells its player, once.
    REQUIRE(MCCoopSession::PutOwnSeatIn());
    MCPlanningActions::Tend();
    MCPlanningActions::Tend();
    CHECK_EQ(TimesNoticed(std::format(MCCoopSession::TakenFormat, "16,500")), 1);
    CHECK(CompanyOf(KestrelSeat).ComStar.Leased != 0);
}

/// <summary>
/// Port-only (Redux HD; the workspace's SPEC-coop.md, "Trades and ComStar"): a guest's screen borrows, pays back, leases and
/// ends the lease at once on its own view, each an order the host does, the seat the host's after each answer; what can't
/// be done now sends nothing. Its word on a trade goes to the host, one at a time, and the host's answer clears it.
/// </summary>
TEST_CASE_ISOLATED("game: a co-op guest borrows, leases and trades through the host, on its own screen at once")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    constexpr int32_t Lent = 5'000;
    const MCTestGame::KeepPrefs keptPrefs;
    std::optional<MCTestGame::PinnedSaves> pinned;
    StartRoomGame(pinned);
    const std::unique_ptr<Guest> ironside = PlanWithIronside(GuestsTradePort);
    ironside->Watch(MCMPMessageType::CoopTradeAsk);
    static_cast<void>(SeatForOrders());
    const MCAsGuestOf guest(*ironside);
    MCCoopHostSide::MCHostsGame host;
    const MCComStarAccount& account = GlobalLog()->ComStar;
    const int32_t held = ResourcePoints;
    const auto answered = [&host]
    {
        // (But the numbers of a 'Mech's fitted copies, which each save gives anew.)
        const auto fields = []
        {
            std::vector<std::string> lines = EveryField();
            std::erase_if(lines, [](const std::string& line) { return line.contains(" ItemNum: "); });
            return lines;
        };

        const std::vector<std::string> shown = fields();
        CHECK_EQ(host.AnswerAll(), MCCoopAnswer::Done);
        CheckSameFields(shown, "the guest's screen", fields(), "the host's answer");
    };

    CHECK(!MCPlanningActions::PayBack(1).has_value());
    CHECK(!MCPlanningActions::ReturnLease().has_value());
    CHECK(MCPlanningActions::OrdersOut().empty());
    REQUIRE(MCPlanningActions::Borrow(Lent).has_value());
    CHECK_EQ(ResourcePoints, held + Lent);
    CHECK_EQ(account.Owed, Lent);
    answered();
    REQUIRE(MCPlanningActions::PayBack(Lent).has_value());
    CHECK_EQ(account.Owed, 0);
    answered();
    REQUIRE(MCPlanningActions::Lease().has_value());
    CHECK(MCComStar::LeasedMech() != nullptr);
    CHECK(!MCPlanningActions::Lease().has_value());
    answered();
    CHECK(MCComStar::LeasedMech() != nullptr);
    REQUIRE(MCPlanningActions::ReturnLease().has_value());
    CHECK(!MCComStar::Leasing());
    CHECK_EQ(account.Owed, 0);
    answered();
    // Leased again and sold: ended for its price, on this view as on the host's.
    REQUIRE(MCPlanningActions::Lease().has_value());
    answered();
    REQUIRE(MCPlanningActions::SellUnit(*MCComStar::LeasedMech()).has_value());
    answered();
    REQUIRE(MCPlanningActions::ReturnLease().has_value());
    CHECK(!MCComStar::Leasing());
    CHECK_EQ(account.Owed, MCComStar::MechPrice);
    answered();

    // Its word on a trade: one out at a time, the host's answer its own.
    MCCoopSession& session = Session();
    const auto host0 = static_cast<uint8_t>(0);
    const MCCoopTrade trade{.To = host0, .Gives = {.Points = 1}, .Asks = {.Points = 2}};
    const std::optional<uint32_t> number = session.SayOfTrade(MCCoopTradeAct::Make, trade);
    REQUIRE(number.has_value());
    CHECK(session.TradeUnanswered());
    CHECK(!session.SayOfTrade(MCCoopTradeAct::Make, trade).has_value());
    MCCoopTrade made = trade;
    made.Number = *number;
    made.From = static_cast<uint8_t>(*session.OwnSeatIn);
    MCCoopSession::TakeTrade(HostElsewhere, MCCoopTradeAct::Out, made);
    CHECK(!session.TradeUnanswered());
    CHECK((session.WordOnOwnTrade(*number) == std::optional(MCCoopTradeAct::Out)));
    CHECK_EQ(session.Offers().size(), size_t{1});
    CHECK_EQ(session.SayOfTrade(MCCoopTradeAct::TakeBack, made), number);
    MCCoopSession::TakeTrade(HostElsewhere, MCCoopTradeAct::TakenBack, made);
    CHECK(session.Offers().empty());
    CHECK(!session.TradeUnanswered());

    // Taken as its CANCEL was on the way: that's refused, and the trade stays done.
    REQUIRE(session.SayOfTrade(MCCoopTradeAct::Make, trade).has_value());
    made.Number++;
    MCCoopSession::TakeTrade(HostElsewhere, MCCoopTradeAct::Out, made);
    REQUIRE(session.SayOfTrade(MCCoopTradeAct::TakeBack, made).has_value());
    MCCoopSession::TakeTrade(HostElsewhere, MCCoopTradeAct::Done, made);
    MCCoopSession::TakeTrade(HostElsewhere, MCCoopTradeAct::Refused, made);
    CHECK((session.WordOnOwnTrade(made.Number) == std::optional(MCCoopTradeAct::Done)));

    // One refused says so to its maker alone.
    REQUIRE(session.SayOfTrade(MCCoopTradeAct::Make, trade).has_value());
    made.Number++;
    CHECK_EQ(TimesNoticed(MCCoopSession::TradeRefusedText), 0);
    MCCoopSession::TakeTrade(HostElsewhere, MCCoopTradeAct::Refused, made);
    CHECK_EQ(TimesNoticed(MCCoopSession::TradeRefusedText), 1);
    CHECK(session.Offers().empty());

    // What the last mission took for ComStar, and what it added to the debt, are said once, each when it's something: at the
    // next planning's start, in one the host's save reaches late, and in a session that takes the campaign up again. Not
    // again for a mission lost, nor for one that charged nothing.
    constexpr int32_t Added = 750;
    constexpr int32_t Taken = 1'234;
    const auto charge = [](MCComStarAccount& charged, int32_t taken, int32_t added)
    {
        charged.Taken = taken;
        charged.Added = added;
        charged.Charges += taken + added > 0 ? 1 : 0;
    };

    const auto planAgain = [&session](const std::function<void(MCComStarAccount&)>& mission)
    {
        const size_t own = *session.OwnSeatIn;
        MCCoopSession::TakeOwnSeatOut();
        mission(session.Campaign.Seats[own].Company.ComStar);
        // (The host's to change: its state of the seat is what a planning starts from.)
        session.Hosting = true;
        session.SeatChanged(own);
        session.Hosting = false;
        REQUIRE(MCCoopSession::PutOwnSeatIn());
        MCPlanningActions::Tend();
        MCPlanningActions::Tend();
    };

    const auto won = [&charge](int32_t taken, int32_t added)
    { return [&charge, taken, added](MCComStarAccount& charged) { charge(charged, taken, added); }; };
    const auto lost = [](MCComStarAccount&) {};
    const std::string grown = std::format(MCCoopSession::DebtGrownFormat, Added);
    const std::string took = std::format(MCCoopSession::TakenFormat, MCGroupedPoints(Taken));
    const auto told = [&grown, &took] { return std::pair(TimesNoticed(took), TimesNoticed(grown)); };
    planAgain(lost);
    CHECK((told() == std::pair(0, 0)));
    planAgain(won(Taken, 0));
    CHECK((told() == std::pair(1, 0)));
    planAgain(lost);
    CHECK((told() == std::pair(1, 0)));
    planAgain(won(0, Added));
    CHECK((told() == std::pair(1, 1)));
    planAgain(won(0, 0));
    CHECK((told() == std::pair(1, 1)));
    charge(GlobalLog()->ComStar, Taken, Added);
    MCPlanningActions::Tend();
    MCPlanningActions::Tend();
    CHECK((told() == std::pair(2, 2)));
}

// ---- TRADE in MODERN ----

namespace
{
    constexpr std::string_view TradeTabPort = "29542";
    /// <summary>The option that saves TRADE's pictures (with --shots and --hd-pack), and their windows.</summary>
    constexpr std::string_view TradeShotsOption = "trade-shots";
    constexpr std::array<std::pair<int, int>, 4> TradeWindows = {
        {{1920, 1080}, {1280, 960}, {2560, 1080}, {3840, 1080}}};

    /// <summary>TRADE as it shows, saved as <paramref name="name"/> in each window, when they're asked for.</summary>
    void TradeShot(const std::string& name, bool everyWindow = false)
    {
        if (!MCTest::Option(TradeShotsOption).has_value())
        {
            return;
        }

        for (const auto& [width, height] : TradeWindows)
        {
            REQUIRE(MCMenusPictures::SetWindowPixels(*MCInput::Display(), width, height));
            Settle();
            Settle();
            MCMenusPictures::WindowNow(*MCInput::Display(), std::format("trade {} {}", name, width));

            if (!everyWindow)
            {
                break;
            }
        }

        REQUIRE(MCMenusPictures::SetWindowPixels(*MCInput::Display(), TradeWindows[0].first, TradeWindows[0].second));
        Settle();
    }

    /// <summary>The host's spare 'Mech the store sells first by <paramref name="chassis"/>'s name, bought for nothing.</summary>
    void BuyFor(std::string_view chassis)
    {
        for (const std::shared_ptr<MCPurMech>& mech : GlobalLog()->PurMechList->Mechs)
        {
            if (std::string_view(mech->Variants[static_cast<size_t>(mech->CurVariant)]->Name).starts_with(chassis))
            {
                ResourcePoints = std::numeric_limits<int32_t>::max() / 2;
                MCStore::BuyMechs(*mech, 1, 0);
                ResourcePoints = PlentyOfPoints;
                return;
            }
        }

        FAIL(std::format("the store has no {}", chassis));
    }

    /// <summary>
    /// A co-op planning of three in a style of the menus, with things to trade: the host's (two spare 'Mechs bought, plenty
    /// of points), Ironside's and Kestrel's, in the pictures' first window.
    /// </summary>
    struct MCTradePlanning
    {
        MCTradePlanning(MCInterfaceStyle style, std::string_view port)
            : Game(style), Room(port, ThreeSeats), Ironsides(IronsideSeat), Kestrels(KestrelSeat)
        {
            REQUIRE(
                MCMenusPictures::SetWindowPixels(*MCInput::Display(), TradeWindows[0].first, TradeWindows[0].second));
            BuyFor("Commando");
            BuyFor("Hollander");
            GlobalLog()->NumberHoldings();
            GlobalLog()->GiveSeatNumbers();
            ResourcePoints = PlentyOfPoints;
            Session().OwnSeatChanged();
            Settle();
        }

        /// <summary>The game started in the style, its saves pinned while it's played.</summary>
        struct MCStarted
        {
            explicit MCStarted(MCInterfaceStyle style)
            {
                MCTestGame::BootOptions.MenusStyle = style;
                StartRoomGame(Pinned);

                if (const std::optional<std::string_view> pack = MCTest::Option("hd-pack"); pack.has_value())
                {
                    GHdArt = 1;
                    MCHdArt::SetPackFolder(std::filesystem::absolute(std::filesystem::path(*pack)));
                }
            }

            std::optional<MCTestGame::PinnedSaves> Pinned;
        };

        MCStarted Game;
        MCPlanningRoom Room;
        MCToTrade Ironsides;
        MCToTrade Kestrels;
    };

    /// <summary>TRADE's table once its stage is <paramref name="stage"/> and its buttons take a press.</summary>
    void SettleTable(const MCTradeTable& table, MCTradeTable::MCStage stage)
    {
        REQUIRE(SettleUntil([&] { return table.Stage() == stage && table.Settled(); }));
        Settle();
    }

    /// <summary>ComStar's 'Mech leased and sold, its counter showing: the lease running with nothing to give back.</summary>
    void LeaseAndSell(const MCTradeTable& table)
    {
        REQUIRE(MCPlanningActions::Lease().has_value());
        REQUIRE(MCPlanningActions::SellUnit(*MCComStar::LeasedMech()).has_value());
        SettleTable(table, MCTradeTable::MCStage::ComStar);
    }

    /// <summary>What Ironside asks for the 'Mech of their offer.</summary>
    constexpr int32_t OfferedFor = 10'000;

    /// <summary>Ironside's offer <paramref name="number"/> to the host: their 'Mech for points.</summary>
    void OfferFromIronside(const MCPlanningRoom& room, uint32_t number, uint32_t mech)
    {
        MCCoopSession::TakeTrade(room.Player(IronsideSeat), MCCoopTradeAct::Make,
                                 {.Number = number,
                                  .From = static_cast<uint8_t>(IronsideSeat),
                                  .To = static_cast<uint8_t>(*Session().OwnSeatIn),
                                  .Gives = {.Things = {One(MCCoopThing::Mech, mech)}},
                                  .Asks = {.Points = OfferedFor}});
        REQUIRE(SettleUntil([] { return Session().Offers().size() == 1; }));
        Settle();
    }

    /// <summary>Card <paramref name="id"/> of TRADE's lists as it shows (a row has a unit's card and a good's, one hidden).</summary>
    Rml::Element& TradeCard(const MCRmlScreen& screen, const std::string& id)
    {
        Rml::ElementList cards;
        REQUIRE(screen.Document().has_value());
        screen.Document()->get().QuerySelectorAll(cards, "#" + id);
        const auto shown = std::ranges::find_if(cards, [](const Rml::Element* card) { return card->IsVisible(true); });
        REQUIRE(shown != cards.end());
        return **shown;
    }
}

/// <summary>
/// Port-only (Redux HD; the workspace's SPEC-coop.md, "Trades and ComStar"): TRADE in MODERN, played with the mouse and the
/// keys: the names to trade with, a thing put on the table and off it by a right-click, a drag and Enter, gone from its
/// list while it's there; points by the arrows; a gift done at once, an offer waited on and taken back, another's answered;
/// ComStar's points borrowed and paid back, its 'Mech leased and returned.
/// </summary>
TEST_CASE_ISOLATED("game: TRADE in MODERN gives, asks, offers and answers, and has ComStar's counter")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    using MCTab = MCCampaignScreen::MCTab;
    using MCSide = MCTradeTable::MCSide;
    using MCStage = MCTradeTable::MCStage;
    const MCTestGame::KeepPrefs keptPrefs;
    const MCTradePlanning planning(MCInterfaceStyle::Modern, TradeTabPort);
    const MCPlanningRoom& room = planning.Room;
    const MCToTrade& has = planning.Ironsides;

    // Its tab, right of the 'MECH BAY's: the names, the first one's things beside the table.
    MCCampaignScreen& screen = MCCampaignMenu::Screen()->get();
    MCTradeTab& tab = screen.Logistics().Trade();
    const MCTradeTable& table = screen.Open().Trade;
    const auto spares = [] { return GlobalLog()->MechList->Mechs.size(); };
    REQUIRE(MCRemadeTest::ClickChoice(screen, "tabs", static_cast<int>(MCTab::Trade)));
    REQUIRE(SettleUntil([&screen] { return screen.Tab() == MCTab::Trade; }));
    CHECK_EQ(MCMenuScreens::ShownName(), "trade");
    screen.Logistics().ChooseStock(MCLogisticsTabs::MCStock::Mechs);
    Settle();
    REQUIRE_EQ(tab.Names().size(), size_t{3});
    CHECK_EQ(tab.Names()[0].Name, IronsideName);
    CHECK_EQ(tab.Names()[1].Name, KestrelName);
    CHECK_EQ(tab.Names()[2].Name, MCTradeTable::ComStarName);
    CHECK_EQ(MCRemadeTest::ChosenWords(screen, MCTradeTab::PartnersId), IronsideName);
    CHECK_EQ(tab.Theirs().size(), CompanyOf(IronsideSeat).MechList->Mechs.size());
    TradeShot("empty", true);

    // A right-click puts a 'Mech of the player's on the table; it leaves the INVENTORY; Enter there takes it back.
    const size_t own = screen.Logistics().StoredCards().size();
    REQUIRE_EQ(own, spares());
    MCRemadeTest::ClickOn(TradeCard(screen, "stored0"), SDL_BUTTON_RIGHT);
    Settle();
    CHECK_EQ(tab.Side(MCSide::Give).Things.size(), size_t{1});
    CHECK_EQ(screen.Logistics().StoredCards().size(), own - 1);
    REQUIRE(MCRemadeTest::KeyOn(screen, "give0", SDL_SCANCODE_RETURN));
    Settle();
    CHECK(tab.Side(MCSide::Give).Things.empty());
    CHECK_EQ(screen.Logistics().StoredCards().size(), own);

    // Dragged onto the table, and one of theirs; its card picked shows in INVENTORY INFORMATION.
    MCRemadeTest::DragTo(TradeCard(screen, "stored0"), MCRemadeTest::ElementOf(screen, MCTradeTab::TableId));
    MCRemadeTest::DragTo(TradeCard(screen, "theirs0"), MCRemadeTest::ElementOf(screen, MCTradeTab::TableId));
    Settle();
    REQUIRE_EQ(tab.Side(MCSide::Give).Things.size(), size_t{1});
    REQUIRE_EQ(tab.Side(MCSide::Get).Things.size(), size_t{1});
    MCRemadeTest::ClickOn(TradeCard(screen, "get0"));
    Settle();
    CHECK(tab.Side(MCSide::Get).Things.front().Card.Picked);

    // Points by the arrows, a thousand a press.
    const auto arrow = [&screen](std::string_view stepper, int which) -> Rml::Element&
    {
        Rml::ElementList arrows;
        MCRemadeTest::ElementOf(screen, std::string(stepper)).GetElementsByClassName(arrows, "arrow");
        REQUIRE_EQ(arrows.size(), size_t{2});
        return *arrows[static_cast<size_t>(which)];
    };

    MCRemadeTest::ClickOn(arrow("givepoints", 1));
    MCRemadeTest::ClickOn(arrow("givepoints", 1));
    MCRemadeTest::ClickOn(arrow("givepoints", 0));
    Settle();
    CHECK_EQ(table.On(MCSide::Give).Points, MCTradeTable::PointsStep);
    CHECK_EQ(MCRemadeTest::StepWords(screen, "givepoints"), MCGroupedPoints(MCTradeTable::PointsStep));
    TradeShot("swap", true);

    // TRADE offers it; CANCEL takes it back.
    REQUIRE(MCRemadeTest::Press(screen, "tr-trade"));
    SettleTable(table, MCStage::Waiting);
    CHECK(MCRemadeTest::Visible(screen, "tr-cancel"));
    CHECK(!MCRemadeTest::Visible(screen, "tr-trade"));
    TradeShot("waiting", true);
    REQUIRE(MCRemadeTest::Press(screen, "tr-cancel"));
    SettleTable(table, MCStage::Making);
    CHECK(Session().Offers().empty());

    // For nothing: done at once.
    REQUIRE(MCRemadeTest::Press(screen, "tr-clear"));
    Settle();
    CHECK(tab.Side(MCSide::Give).Things.empty());
    REQUIRE(MCRemadeTest::ClickChoice(screen, MCTradeTab::PartnersId, 1));
    Settle();
    CHECK_EQ(table.PartnerName(), KestrelName);
    const size_t before = spares();
    MCRemadeTest::ClickOn(TradeCard(screen, "stored0"), SDL_BUTTON_RIGHT);
    REQUIRE(MCRemadeTest::Press(screen, "tr-trade"));
    REQUIRE(SettleUntil([&] { return spares() == before - 1; }));
    Settle();
    CHECK(tab.Side(MCSide::Give).Things.empty());

    // The other kinds: both lists show them.
    REQUIRE(MCRemadeTest::ClickChoice(screen, "stock-kinds", static_cast<int>(MCLogisticsTabs::MCStock::MechWarriors)));
    Settle();
    CHECK_EQ(tab.Theirs().size(), CompanyOf(KestrelSeat).WarriorList->Warriors.size());
    REQUIRE(SettleUntil([&tab] { return !tab.Theirs().empty() && !tab.Theirs().front().Unit; }));
    MCRemadeTest::ClickOn(TradeCard(screen, "theirs0"), SDL_BUTTON_RIGHT);
    REQUIRE(MCRemadeTest::ClickChoice(screen, "stock-kinds", static_cast<int>(MCLogisticsTabs::MCStock::Components)));
    Settle();
    MCRemadeTest::ClickOn(TradeCard(screen, "theirs0"), SDL_BUTTON_RIGHT);
    Settle();
    CHECK_EQ(tab.Side(MCSide::Get).Things.size(), size_t{2});
    TradeShot("parts", true);
    REQUIRE(MCRemadeTest::ClickChoice(screen, "stock-kinds", static_cast<int>(MCLogisticsTabs::MCStock::Mechs)));

    // Another's offer: on the table as TRADE is opened, declined.
    REQUIRE(MCRemadeTest::ClickChoice(screen, "tabs", static_cast<int>(MCTab::MechBay)));
    OfferFromIronside(room, 7, has.Mech);
    REQUIRE(MCRemadeTest::ClickChoice(screen, "tabs", static_cast<int>(MCTab::Trade)));
    REQUIRE(SettleUntil([&screen] { return screen.Tab() == MCTab::Trade; }));
    Settle();
    CHECK_EQ(table.Stage(), MCStage::Offered);
    CHECK_EQ(table.PartnerName(), IronsideName);
    CHECK(table.CanAccept());
    REQUIRE(MCRemadeTest::Press(screen, "tr-decline"));
    SettleTable(table, MCStage::Making);

    // And one accepted.
    const size_t held = spares();
    const int32_t had = ResourcePoints;
    OfferFromIronside(room, 8, has.Mech);
    SettleTable(table, MCStage::Offered);
    TradeShot("offered", true);
    REQUIRE(MCRemadeTest::Press(screen, "tr-accept"));
    REQUIRE(SettleUntil([&] { return spares() == held + 1; }));
    Settle();
    CHECK_EQ(table.Stage(), MCStage::Making);
    CHECK_EQ(ResourcePoints, had - OfferedFor);

    // ComStar's counter.
    REQUIRE(MCRemadeTest::ClickChoice(screen, MCTradeTab::PartnersId, 2));
    SettleTable(table, MCStage::ComStar);
    TradeShot("comstar", true);
    const int32_t points = ResourcePoints;
    REQUIRE(MCRemadeTest::Press(screen, "tr-borrow"));
    Settle();
    CHECK_EQ(ResourcePoints, points + MCTradeTable::FirstAmount);
    CHECK_EQ(MCComStar::Owed(), MCTradeTable::FirstAmount);
    const size_t unleased = spares();
    MCRemadeTest::ClickOn(TradeCard(screen, "theirs0"), SDL_BUTTON_RIGHT);
    Settle();
    CHECK_EQ(spares(), unleased + 1);
    CHECK_EQ(MCRemadeTest::Words(screen, "tr-lease"), "Return");
    TradeShot("leased", true);
    SettleTable(table, MCStage::ComStar);
    REQUIRE(MCRemadeTest::Press(screen, "tr-lease"));
    Settle();
    CHECK_EQ(spares(), unleased);
    SettleTable(table, MCStage::ComStar);
    REQUIRE(MCRemadeTest::Press(screen, "tr-payback"));
    Settle();
    CHECK_EQ(MCComStar::Owed(), 0);
    CHECK_EQ(ResourcePoints, points);
    // The leased one sold: the button ends the lease, at the price beside it.
    CHECK_EQ(MCRemadeTest::Words(screen, "tr-lease-cost"), "15,000 RP per mission");
    LeaseAndSell(table);
    CHECK_EQ(MCRemadeTest::Words(screen, "tr-lease"), "End lease");
    CHECK_EQ(MCRemadeTest::Words(screen, "tr-lease-cost"), "92,790 RP to end");
    TradeShot("sold", true);
    REQUIRE(MCRemadeTest::Press(screen, "tr-lease"));
    Settle();
    CHECK_EQ(MCComStar::Owed(), MCComStar::MechPrice);
    CHECK_EQ(MCRemadeTest::Words(screen, "tr-lease"), "Lease");
    CHECK_EQ(MCRemadeTest::Words(screen, "tr-lease-cost"), "15,000 RP per mission");

    // An amount the keys were on takes none of them on another tab.
    REQUIRE(MCRemadeTest::ClickChoice(screen, MCTradeTab::PartnersId, 1));
    Settle();
    REQUIRE(MCRemadeTest::KeyOn(screen, "givepoints", SDL_SCANCODE_RIGHT));
    Settle();
    REQUIRE_EQ(table.On(MCSide::Give).Points, MCTradeTable::PointsStep);

    for (const auto& [key, other] :
         {std::pair{SDL_SCANCODE_Q, MCTab::MechBay}, std::pair{SDL_SCANCODE_E, MCTab::Briefing}})
    {
        REQUIRE(MCRemadeTest::KeyOn(screen, "givepoints", key));
        REQUIRE(SettleUntil([&screen, other] { return screen.Tab() == other; }));
        MCScreenInput::RealKey(SDL_SCANCODE_RIGHT);
        Settle();
        REQUIRE(MCRemadeTest::ClickChoice(screen, "tabs", static_cast<int>(MCTab::Trade)));
        REQUIRE(SettleUntil([&screen] { return screen.Tab() == MCTab::Trade; }));
        Settle();
        CHECK_EQ(table.On(MCSide::Give).Points, MCTradeTable::PointsStep);
    }

    // The next mission's table has nothing of this one's.
    screen.Logistics().StartAtMechs();
    CHECK(table.On(MCSide::Give).Empty());
}

namespace
{
    constexpr std::string_view TradeTablePort = "29554";
}

/// <summary>
/// Port-only (Redux HD; the workspace's SPEC-coop.md, "Trades and ComStar"): TRADE's table, with no screen: an amount that's
/// no round thousand is what it says; a gift clicked twice in a frame is given once; a trade done while another was made is
/// off the table too; and a button pressed for one thing (a trade with a 'Mech asked for, LEASE) doesn't do the next one's,
/// however long it's held.
/// </summary>
TEST_CASE_ISOLATED("game: TRADE's table lets go of what's done, and takes no press made for what it showed before")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    using MCSide = MCTradeTable::MCSide;
    using MCAmount = MCTradeTable::MCAmount;
    using MCButton = MCTradeTable::MCButton;
    using MCStage = MCTradeTable::MCStage;
    constexpr int32_t Odd = 1'500;
    constexpr size_t Ironside = 0;
    constexpr size_t Kestrel = 1;
    constexpr size_t ComStar = 2;
    const MCTestGame::KeepPrefs keptPrefs;
    std::optional<MCTestGame::PinnedSaves> pinned;
    StartRoomGame(pinned);
    MCPlanningRoom room(TradeTablePort, ThreeSeats);
    const MCToTrade ironsides(IronsideSeat);
    const MCToTrade kestrels(KestrelSeat);
    MCTradeTable table;
    const auto have = [&table](int32_t points)
    {
        ResourcePoints = points;
        Session().OwnSeatChanged();
        static_cast<void>(table.Follow());
    };

    // The arrows go to all there is, and it's shown so.
    table.Open();
    REQUIRE_EQ(table.PartnerName(), IronsideName);
    have(Odd);
    REQUIRE(table.StepPoints(MCSide::Give, 1));
    REQUIRE(table.StepPoints(MCSide::Give, 1));
    CHECK_EQ(table.On(MCSide::Give).Points, Odd);
    CHECK_EQ(table.After(MCAmount::Give, 0), Odd);
    CHECK_EQ(table.After(MCAmount::Give, -1), MCTradeTable::PointsStep);
    REQUIRE(table.StepPoints(MCSide::Give, -1));
    have(PlentyOfPoints);

    // Two clicks on TRADE before the next frame.
    const int32_t had = CompanyOf(IronsideSeat).ResourcePoints;
    CHECK(table.Press(MCButton::Trade));
    CHECK(!table.Press(MCButton::Trade));
    CHECK_EQ(CompanyOf(IronsideSeat).ResourcePoints, had + MCTradeTable::PointsStep);

    // An offer to Ironside, a gift to Kestrel meanwhile, then Ironside accepts.
    static_cast<void>(table.Follow());
    REQUIRE(table.Put(MCSide::Get, One(MCCoopThing::Mech, ironsides.Mech)));
    REQUIRE(table.StepPoints(MCSide::Give, 1));
    REQUIRE(table.Press(MCButton::Trade));
    CHECK_EQ(table.Stage(), MCStage::Waiting);
    REQUIRE_EQ(Session().Offers().size(), size_t{1});
    const MCCoopTrade offer = Session().Offers().begin()->second.Trade;
    table.Choose(Kestrel);
    REQUIRE(table.StepPoints(MCSide::Give, 1));
    REQUIRE(table.Press(MCButton::Trade));
    MCCoopSession::TakeTrade(room.Player(IronsideSeat), MCCoopTradeAct::Accept, offer);
    REQUIRE(Session().Offers().empty());
    table.Choose(Ironside);
    CHECK(table.On(MCSide::Give).Empty());
    CHECK(table.On(MCSide::Get).Empty());

    // TRADE held down as the 'Mech asked for goes: what's left would be a gift.
    table.Choose(Kestrel);
    REQUIRE(table.Put(MCSide::Get, One(MCCoopThing::Mech, kestrels.Mech)));
    REQUIRE(table.StepPoints(MCSide::Give, 1));
    static_cast<void>(table.Follow());
    REQUIRE(table.Settled());
    CHECK_EQ(
        room.Order(KestrelSeat, MechOrderOf(MCCoopOp::SellMech, kestrels.Mech, SpareFile(KestrelSeat, kestrels.Mech)))
            .Answer,
        MCCoopAnswer::Done);
    static_cast<void>(table.Follow());
    CHECK(table.On(MCSide::Get).Empty());
    CHECK(table.CanPress(MCButton::Trade));
    CHECK(!table.Press(MCButton::Trade));
    constexpr uint64_t HeldMs = 700;
    const uint64_t from = SDL_GetTicks();
    REQUIRE(SettleUntil(
        [&]
        {
            table.HoldButton();
            return SDL_GetTicks() - from >= HeldMs;
        }));
    CHECK(!table.Press(MCButton::Trade));
    REQUIRE(SettleUntil([&table] { return table.Settled(); }));
    CHECK(table.Press(MCButton::Trade));

    // LEASE clicked twice.
    table.Choose(ComStar);
    CHECK(table.Press(MCButton::Lease));
    CHECK(!table.Press(MCButton::Lease));
    static_cast<void>(table.Follow());
    CHECK(!table.Press(MCButton::Lease));
    REQUIRE(MCComStar::LeasedMech() != nullptr);

    // RETURN held down as a trade takes that Mad Cat: the player's own, which it would give back now, stays.
    const std::shared_ptr<MCLogMech> own = GlobalLog()->MechList->AddMech(MCComStar::LeasedProfile, false, true, true);
    GlobalLog()->GiveSeatNumbers();
    REQUIRE(SettleUntil(
        [&table]
        {
            static_cast<void>(table.Follow());
            return table.Settled();
        }));
    REQUIRE(MCPlanningActions::SellUnit(*MCComStar::LeasedMech()).has_value());
    REQUIRE(MCComStar::LeasedMech() == own);
    CHECK(table.CanPress(MCButton::Lease));
    CHECK(!table.Press(MCButton::Lease));
    CHECK(MCComStar::LeasedMech() == own);
}

// ---- TRADE in CLASSIC ----

namespace
{
    constexpr std::string_view TradeClassicPort = "29544";
    constexpr std::string_view TradeStylesPort = "29550";
    constexpr std::string_view TradelessPort = "29552";
    constexpr std::string_view TradeHeldPort = "29556";

    /// <summary>TRADE's points in 1998's places: its lists' first rows, its slots, its names, its arrows, its buttons.</summary>
    constexpr std::pair<int32_t, int32_t> TradeButton = {100, 97};
    constexpr std::pair<int32_t, int32_t> TradeMechsTab = {201, 126};
    constexpr std::pair<int32_t, int32_t> TradePilotsTab = {201, 195};
    /// <summary>The inventory's tabs: 'Mechs, MechWarriors, components, vehicles.</summary>
    constexpr std::array<std::pair<int32_t, int32_t>, MCClassicInventory::Tabs> TradeTabs = {
        {TradeMechsTab, TradePilotsTab, {201, 281}, {201, 350}}};
    constexpr std::pair<int32_t, int32_t> TradeOwnRow = {100, 145};
    constexpr std::pair<int32_t, int32_t> TradeGiveSlot = {300, 80};
    constexpr std::pair<int32_t, int32_t> TradeGetSlot = {500, 80};
    constexpr std::pair<int32_t, int32_t> TradeTheirRow = {300, 285};
    constexpr std::pair<int32_t, int32_t> TradeKestrel = {376, 33};
    constexpr std::pair<int32_t, int32_t> TradeComStar = {593, 33};
    constexpr std::pair<int32_t, int32_t> TradeGiveUp = {295, 182};
    constexpr std::pair<int32_t, int32_t> TradeGiveDown = {295, 190};
    constexpr std::pair<int32_t, int32_t> TradeGetColumnDown = {620, 163};
    constexpr std::pair<int32_t, int32_t> TradeMain = {583, 228};
    constexpr std::pair<int32_t, int32_t> TradeClear = {500, 228};
    constexpr std::pair<int32_t, int32_t> TradeDecline = {494, 228};
    constexpr std::pair<int32_t, int32_t> TradePayBack = {494, 104};
    constexpr std::pair<int32_t, int32_t> TradeBorrow = {583, 104};
    constexpr std::pair<int32_t, int32_t> TradeLease = {575, 160};

    /// <summary>A spare vehicle, component and MechWarrior bought, beside the 'Mechs there are.</summary>
    void BuyEachKind()
    {
        MCLogistics& logistics = *GlobalLog();
        const std::shared_ptr<MCLogInventoryItem> part = MCStore::ListedParts().front();
        std::shared_ptr<MCLogInventoryItem> spare;
        REQUIRE(MCPlanningActions::BuyParts(*part, 1, MasterComponentList[part->MasterID].ResourcePoints, spare)
                    .has_value());
        MCStore::BuyVehicles(*logistics.PurVehicleList->Vehicles.front(), 1, 0);
        REQUIRE(!logistics.WarriorList->Warriors.empty());
        ResourcePoints = PlentyOfPoints;
        Settle();
    }

    /// <summary>
    /// Gives the spare MechWarriors Isis's voice and another's name.
    /// </summary>
    /// <returns>What one then says picked up: the order's taking, not "This is Isis."</returns>
    std::vector<uint8_t> GiveIsisVoice()
    {
        constexpr std::string_view Voice = "pilote";

        for (const std::shared_ptr<MCLogWarrior>& spare : GlobalLog()->WarriorList->Warriors)
        {
            spare->PilotAudio = Voice;
            spare->Callsign = "CLEO";
        }

        MCPacketFile voice;
        REQUIRE(voice.Open(GamePath(CDsoundPath, Voice, ".pak")) == 0);
        REQUIRE(voice.SeekPacket(MCPilotVoices::OrderTakenLine) == 0);
        std::vector<uint8_t> line(static_cast<size_t>(voice.GetPacketSize()));
        voice.ReadPacket(MCPilotVoices::OrderTakenLine, line);
        SoundSystem()->PilotLogisticsSpeech.clear();
        return line;
    }

    void ClassicMove(std::pair<int32_t, int32_t> at)
    {
        MCClassicStage::StageMove(at.first, at.second);
        Settle();
    }

    void ClassicClick(std::pair<int32_t, int32_t> at)
    {
        MCClassicStage::StageClick(at.first, at.second);
        Settle();
    }

    void ClassicRightClick(std::pair<int32_t, int32_t> at)
    {
        MCClassicStage::StageRightClick(at.first, at.second);
        Settle();
    }

    void ClassicDrag(std::pair<int32_t, int32_t> from, std::pair<int32_t, int32_t> to)
    {
        MCClassicStage::StageDrag(from.first, from.second, to.first, to.second, MCClassicStage::LogisticsDragFrames);
        Settle();
    }
}

/// <summary>
/// Port-only (Redux HD; the workspace's SPEC-coop.md, "Trades and ComStar"): TRADE in CLASSIC, played with the mouse: things
/// dragged and right-clicked on and off the table, gone from their lists while they're on it, more than three a side
/// scrolled; points by the arrows; an offer waited on and taken back, a gift done at once, another's offer told on the red
/// line, declined and accepted; ComStar's points borrowed and paid back, its 'Mech leased and returned.
/// </summary>
TEST_CASE_ISOLATED("game: TRADE in CLASSIC gives, asks, offers and answers, and has ComStar's counter")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    using MCTab = MCCampaignScreen::MCTab;
    using MCSide = MCTradeTable::MCSide;
    using MCStage = MCTradeTable::MCStage;
    const MCTestGame::KeepPrefs keptPrefs;
    const MCTradePlanning planning(MCInterfaceStyle::Classic, TradeClassicPort);
    MCCampaignScreen& screen = MCCampaignMenu::Screen()->get();
    const MCTradeTable& table = screen.Open().Trade;
    const auto spares = [] { return GlobalLog()->MechList->Mechs.size(); };
    const auto things = [&table](MCSide side) { return table.On(side).Things.size(); };
    const MCCampaignClassic& classic = ClassicPage(MCTab::Trade);
    const MCTradeClassic& page = classic.TradePage();
    REQUIRE((screen.Tab() == MCTab::Trade));
    REQUIRE((page.ShownTab() == MCClassicInventory::MCTab::Mechs));
    CHECK_EQ(table.PartnerName(), IronsideName);
    CHECK_EQ(page.Rows().size(), spares());
    const size_t theirs = page.Shown(MCTradeClassic::TheirList);
    CHECK(theirs > 0);
    TradeShot("empty", true);

    // Dragged onto the table and back to the inventory; dropped nowhere, it stays where it was.
    ClassicDrag(TradeOwnRow, TradeGiveSlot);
    CHECK_EQ(things(MCSide::Give), size_t{1});
    CHECK_EQ(page.Shown(MCTradeClassic::GiveList), size_t{1});
    CHECK_EQ(page.Rows().size(), spares() - 1);
    ClassicDrag(TradeGiveSlot, TradeTheirRow);
    CHECK_EQ(things(MCSide::Give), size_t{1});
    ClassicDrag(TradeGiveSlot, TradeOwnRow);
    CHECK_EQ(things(MCSide::Give), size_t{0});
    CHECK_EQ(page.Rows().size(), spares());
    ClassicDrag(TradeOwnRow, TradeTheirRow);
    CHECK_EQ(things(MCSide::Give), size_t{0});

    // One of each player's on it, and points.
    ClassicDrag(TradeOwnRow, TradeGiveSlot);
    ClassicDrag(TradeTheirRow, TradeGiveSlot);
    CHECK_EQ(things(MCSide::Get), size_t{1});
    CHECK_EQ(page.Shown(MCTradeClassic::TheirList), theirs - 1);
    ClassicClick(TradeGiveUp);
    ClassicClick(TradeGiveUp);
    ClassicClick(TradeGiveDown);
    CHECK_EQ(table.On(MCSide::Give).Points, MCTradeTable::PointsStep);
    TradeShot("swap", true);

    // INVENTORY INFORMATION has the labels of the thing pointed at, whichever tab is open.
    ClassicClick(TradePilotsTab);
    REQUIRE((page.ShownTab() == MCClassicInventory::MCTab::Pilots));

    for (const std::pair<int32_t, int32_t>& mech : {TradeGiveSlot, TradeGetSlot, TradeTheirRow})
    {
        ClassicMove(TradeOwnRow);
        CHECK((page.InfoTab() == MCClassicInventory::MCTab::Pilots));
        ClassicMove(mech);
        CHECK((page.InfoTab() == MCClassicInventory::MCTab::Mechs));
    }

    TradeShot("labels", true);
    ClassicClick(TradeMechsTab);
    ClassicMove(TradeOwnRow);
    CHECK((page.InfoTab() == MCClassicInventory::MCTab::Mechs));

    // So have things of the other kinds: each on the table, pointed at with each tab open.
    ClassicClick(TradeClear);
    BuyEachKind();
    REQUIRE_EQ(things(MCSide::Give) + things(MCSide::Get), size_t{0});

    for (size_t kind = 0; kind < TradeTabs.size(); kind++)
    {
        ClassicClick(TradeTabs[kind]);
        REQUIRE_EQ(static_cast<size_t>(page.ShownTab()), kind);
        const std::vector<uint8_t> pickedUp = GiveIsisVoice();
        ClassicDrag(TradeOwnRow, TradeGiveSlot);
        REQUIRE_EQ(things(MCSide::Give), size_t{1});
        CHECK((SoundSystem()->PilotLogisticsSpeech == pickedUp) ==
              (page.ShownTab() == MCClassicInventory::MCTab::Pilots));

        for (size_t open = 0; open < TradeTabs.size(); open++)
        {
            ClassicClick(TradeTabs[open]);
            REQUIRE_EQ(static_cast<size_t>(page.ShownTab()), open);
            ClassicMove(TradeGiveSlot);
            CHECK_EQ(page.InfoTab().transform([](auto tab) { return static_cast<size_t>(tab); }), std::optional(kind));
        }

        TradeShot(std::format("labels-{}", kind), true);
        ClassicClick(TradeClear);
    }

    ClassicClick(TradeMechsTab);
    ClassicDrag(TradeOwnRow, TradeGiveSlot);
    ClassicDrag(TradeTheirRow, TradeGiveSlot);
    ClassicClick(TradeGiveUp);

    // TRADE offers it; CANCEL takes it back; CLEAR empties the table.
    ClassicClick(TradeMain);
    SettleTable(table, MCStage::Waiting);
    TradeShot("waiting", true);
    ClassicRightClick(TradeGiveSlot);
    CHECK_EQ(things(MCSide::Give), size_t{1});
    ClassicClick(TradeMain);
    SettleTable(table, MCStage::Making);
    CHECK(Session().Offers().empty());
    CHECK_EQ(things(MCSide::Give), size_t{1});
    ClassicClick(TradeClear);
    CHECK_EQ(things(MCSide::Give) + things(MCSide::Get), size_t{0});
    CHECK_EQ(table.On(MCSide::Give).Points, 0);

    // For nothing: done at once.
    ClassicClick(TradeKestrel);
    CHECK_EQ(table.PartnerName(), KestrelName);
    const size_t before = spares();
    ClassicRightClick(TradeOwnRow);
    CHECK_EQ(things(MCSide::Give), size_t{1});
    TradeShot("gift");
    ClassicClick(TradeMain);
    REQUIRE(SettleUntil([&] { return spares() == before - 1; }));
    Settle();
    CHECK_EQ(things(MCSide::Give), size_t{0});

    // More than three asked for: the side scrolls, at the last one put there; a right-click there takes it off.
    for (size_t asked = 1; asked <= 5; ++asked)
    {
        ClassicRightClick(TradeTheirRow);
        CHECK_EQ(things(MCSide::Get), asked);
    }

    TradeShot("many", true);
    ClassicRightClick(TradeGetSlot);
    CHECK_EQ(things(MCSide::Get), size_t{4});
    ClassicClick(TradeGetColumnDown);
    ClassicRightClick(TradeGetSlot);
    CHECK_EQ(things(MCSide::Get), size_t{3});
    ClassicClick(TradeClear);

    // Another's offer: the red line tells of it on every page, TRADE opens on it.
    ClassicPage(MCTab::Briefing);
    OfferFromIronside(planning.Room, 7, planning.Ironsides.Mech);
    CHECK_EQ(classic.TickerLine(), std::format("{} offers you a trade.", IronsideName));
    TradeShot("told");
    ClassicPage(MCTab::Trade);
    CHECK_EQ(table.Stage(), MCStage::Offered);
    CHECK_EQ(table.PartnerName(), IronsideName);
    CHECK(!classic.TickerLine().contains("offers"));
    TradeShot("offered", true);
    ClassicClick(TradeDecline);
    SettleTable(table, MCStage::Making);

    // And one accepted.
    const size_t held = spares();
    const int32_t had = ResourcePoints;
    OfferFromIronside(planning.Room, 8, planning.Ironsides.Mech);
    SettleTable(table, MCStage::Offered);
    ClassicClick(TradeMain);
    REQUIRE(SettleUntil([&] { return spares() == held + 1; }));
    Settle();
    CHECK_EQ(table.Stage(), MCStage::Making);
    CHECK_EQ(ResourcePoints, had - OfferedFor);

    // ComStar's counter.
    ClassicClick(TradeComStar);
    CHECK_EQ(table.Stage(), MCStage::ComStar);
    TradeShot("comstar", true);
    const int32_t points = ResourcePoints;
    ClassicClick(TradeBorrow);
    CHECK_EQ(ResourcePoints, points + MCTradeTable::FirstAmount);
    CHECK_EQ(MCComStar::Owed(), MCTradeTable::FirstAmount);
    const size_t unleased = spares();
    constexpr std::pair<int32_t, int32_t> LeaseRow = {300, 160};
    ClassicDrag(LeaseRow, TradeOwnRow);
    CHECK_EQ(spares(), unleased + 1);
    CHECK(MCCampaignMenu::Screen()->get().Classic()->get().HelpLine().empty());
    TradeShot("leased", true);
    SettleTable(table, MCStage::ComStar);
    ClassicClick(TradeLease);
    CHECK_EQ(spares(), unleased);
    SettleTable(table, MCStage::ComStar);
    // A double click leases it once: RETURN, in LEASE's place, takes no press at once. (No frames between the two: on a
    // slow machine they'd take the half second.)
    MCClassicStage::StageClick(TradeLease.first, TradeLease.second);
    ClassicClick(TradeLease);
    CHECK_EQ(spares(), unleased + 1);
    SettleTable(table, MCStage::ComStar);
    ClassicClick(TradeLease);
    SettleTable(table, MCStage::ComStar);
    ClassicClick(TradePayBack);
    CHECK_EQ(MCComStar::Owed(), 0);
    CHECK_EQ(ResourcePoints, points);
    // The leased one sold: the button ends the lease, at the price beside it.
    LeaseAndSell(table);
    TradeShot("sold", true);
    ClassicClick(TradeLease);
    CHECK(!MCComStar::Leasing());
    CHECK_EQ(MCComStar::Owed(), MCComStar::MechPrice);
}

/// <summary>
/// Port-only (Redux HD; the workspace's SPEC-coop.md, "Trades and ComStar"): F7 switches between TRADE's two looks with
/// what's on the table kept; an arrow held in CLASSIC goes on stepping; a press as an offer comes or goes isn't its answer;
/// and a trade that would give a player more units than they may have isn't made, and says whose they are.
/// </summary>
TEST_CASE_ISOLATED("game: TRADE keeps its table between the two styles, and says when there's no room for a unit")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    using MCTab = MCCampaignScreen::MCTab;
    using MCSide = MCTradeTable::MCSide;
    using MCStage = MCTradeTable::MCStage;
    const MCTestGame::KeepPrefs keptPrefs;
    const MCTradePlanning planning(MCInterfaceStyle::Classic, TradeStylesPort);
    const auto shown = []() -> MCCampaignScreen& { return MCCampaignMenu::Screen()->get(); };
    const auto table = [&shown]() -> const MCTradeTable& { return shown().Open().Trade; };
    const auto switchStyle = [&shown]
    {
        const bool classic = shown().Classic().has_value();
        MCScreenInput::RealKey(SDL_SCANCODE_F7);
        REQUIRE(SettleUntil([&] { return shown().Classic().has_value() != classic; }));
        Settle();
        CHECK((shown().Tab() == MCTab::Trade));
    };

    // Whether TRADE slides in over PURCHASING, its button pressed.
    const auto slidesIn = [&]
    {
        ClassicPage(MCTab::Purchasing);
        MCClassicStage::StageClick(TradeButton.first, TradeButton.second);
        REQUIRE(SettleUntil([&] { return shown().Tab() == MCTab::Trade; }));
        const bool slid = shown().Classic()->get().Sliding();
        REQUIRE(SettleUntil([&] { return !shown().Classic()->get().Sliding(); }));
        Settle();
        return slid;
    };

    // On a 32:9 window the other's list, under the table, still has its rows.
    CHECK(slidesIn());
    const auto [wide, high] = TradeWindows.back();
    REQUIRE(MCMenusPictures::SetWindowPixels(*MCInput::Display(), wide, high));
    Settle();
    ClassicRightClick(TradeTheirRow);
    CHECK_EQ(table().On(MCSide::Get).Things.size(), size_t{1});
    ClassicClick(TradeClear);
    CHECK(table().On(MCSide::Get).Things.empty());
    // (No slide there: its right part is another size than PURCHASING's.)
    CHECK(!slidesIn());
    REQUIRE(MCMenusPictures::SetWindowPixels(*MCInput::Display(), TradeWindows[0].first, TradeWindows[0].second));
    Settle();

    // A 'Mech on the table, and points from an arrow held: more than its press's one step.
    ClassicRightClick(TradeOwnRow);
    MCClassicStage::StageDrag(TradeGiveUp.first, TradeGiveUp.second, TradeGiveUp.first, TradeGiveUp.second, 1, false);
    REQUIRE(SettleUntil([&] { return table().On(MCSide::Give).Points >= 3 * MCTradeTable::PointsStep; }));
    MCClassicStage::StageLetGo(TradeGiveUp.first, TradeGiveUp.second);
    Settle();
    const MCCoopTradeSide give = table().On(MCSide::Give);
    REQUIRE_EQ(give.Things.size(), size_t{1});
    Settle();
    CHECK((table().On(MCSide::Give) == give));

    // MODERN shows the same table, and CLASSIC again.
    switchStyle();
    CHECK((table().On(MCSide::Give) == give));
    CHECK_EQ(shown().Logistics().Trade().Side(MCSide::Give).Things.size(), size_t{1});
    CHECK_EQ(MCRemadeTest::StepWords(shown(), "givepoints"), MCGroupedPoints(give.Points));
    switchStyle();
    CHECK((table().On(MCSide::Give) == give));
    CHECK_EQ(shown().Classic()->get().TradePage().Shown(MCTradeClassic::GiveList), size_t{1});
    ClassicClick(TradeClear);

    // An offer that comes as TRADE is about to be pressed: ACCEPT, in its place, takes no press at once, nor DECLINE; an
    // offer gone, TRADE takes none.
    ClassicRightClick(TradeOwnRow);
    MCTradeTable& own = shown().Open().Trade;
    const auto offer = [&](uint32_t number, MCCoopTradeAct act)
    {
        MCCoopSession::TakeTrade(planning.Room.Player(IronsideSeat), act,
                                 {.Number = number,
                                  .From = static_cast<uint8_t>(IronsideSeat),
                                  .To = static_cast<uint8_t>(*Session().OwnSeatIn),
                                  .Gives = {.Points = 1},
                                  .Asks = {.Points = 1}});
    };

    offer(5, MCCoopTradeAct::Make);
    REQUIRE(SettleUntil([&] { return table().Stage() == MCStage::Offered; }));
    REQUIRE(!table().Settled());
    CHECK(table().CanPress(MCTradeTable::MCButton::Accept));
    CHECK(!own.Press(MCTradeTable::MCButton::Accept));
    CHECK(!own.Press(MCTradeTable::MCButton::Decline));
    SettleTable(table(), MCStage::Offered);
    offer(5, MCCoopTradeAct::TakeBack);
    REQUIRE(SettleUntil([&] { return table().Stage() == MCStage::Making; }));
    REQUIRE(!table().Settled());
    CHECK(table().CanPress(MCTradeTable::MCButton::Trade));
    CHECK(!own.Press(MCTradeTable::MCButton::Trade));
    SettleTable(table(), MCStage::Making);
    ClassicClick(TradeClear);

    // As many units as a player may have: another 'Mech asked for isn't, and both styles say why.
    while (NumUnits() < MaxUnits())
    {
        BuyFor("Commando");
    }

    GlobalLog()->NumberHoldings();
    GlobalLog()->GiveSeatNumbers();
    Session().OwnSeatChanged();
    Settle();
    ClassicRightClick(TradeTheirRow);
    REQUIRE_EQ(table().On(MCSide::Get).Things.size(), size_t{1});
    ClassicClick(TradeMain);
    CHECK(shown().Classic()->get().Holds());
    MCScreenInput::RealKey(SDL_SCANCODE_ESCAPE);
    Settle();
    CHECK(!shown().Classic()->get().Holds());
    CHECK_EQ(table().Stage(), MCStage::Making);
    switchStyle();
    REQUIRE(MCRemadeTest::Press(shown(), "tr-trade"));
    Settle();
    MCRemadeTest::CloseDialog(UnitLimitText());
    CHECK_EQ(table().Stage(), MCStage::Making);

    // One of the player's own for it, there's room.
    MCRemadeTest::ClickOn(TradeCard(shown(), "stored0"), SDL_BUTTON_RIGHT);
    Settle();
    REQUIRE_EQ(table().On(MCSide::Give).Things.size(), size_t{1});
    REQUIRE(MCRemadeTest::Press(shown(), "tr-trade"));
    SettleTable(table(), MCStage::Waiting);
    REQUIRE(MCRemadeTest::Press(shown(), "tr-cancel"));
    SettleTable(table(), MCStage::Making);
    REQUIRE(MCRemadeTest::Press(shown(), "tr-clear"));
    Settle();

    // Ironside with as many as they may have: it's said of them.
    {
        const MCCoopSeatInUse inUse(CompanyOf(IronsideSeat));

        while (NumUnits() < MaxUnits())
        {
            BuyFor("Commando");
        }

        GlobalLog()->NumberHoldings();
        GlobalLog()->GiveSeatNumbers();
    }

    Session().SeatChanged(IronsideSeat);
    Settle();
    MCRemadeTest::ClickOn(TradeCard(shown(), "stored0"), SDL_BUTTON_RIGHT);
    REQUIRE(MCRemadeTest::Press(shown(), "tr-trade"));
    Settle();
    MCRemadeTest::CloseDialog(std::format("{} can't have more than {} 'Mechs and vehicles.", IronsideName, MaxUnits()));
    CHECK_EQ(table().Stage(), MCStage::Making);
}

/// <summary>
/// Port-only (Redux HD; the workspace's SPEC-coop.md, "Trades and ComStar"): an amount's arrow held as the player it's for
/// leaves steps nothing of the next one's, in either style; nor does CLASSIC's go on once a message has taken its release.
/// </summary>
TEST_CASE_ISOLATED("game: TRADE's held arrow steps no one else's points, nor any after a message took its release")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    using MCSide = MCTradeTable::MCSide;
    constexpr uint64_t HeldMs = 1'000;
    const MCTestGame::KeepPrefs keptPrefs;
    const MCTradePlanning planning(MCInterfaceStyle::Classic, TradeHeldPort);
    const auto shown = []() -> MCCampaignScreen& { return MCCampaignMenu::Screen()->get(); };
    const auto table = [&shown]() -> const MCTradeTable& { return shown().Open().Trade; };
    const auto stepped = [&table] { return table().On(MCSide::Give).Points >= 3 * MCTradeTable::PointsStep; };
    const auto wait = []
    {
        const uint64_t from = SDL_GetTicks();
        REQUIRE(SettleUntil([from] { return SDL_GetTicks() - from >= HeldMs; }));
    };

    // Held for Ironside, who leaves: Kestrel's table comes under it, and stays empty.
    const auto ironsideLeaves = [&]
    {
        REQUIRE_EQ(table().PartnerName(), IronsideName);
        REQUIRE(SettleUntil(stepped));
        Session().Campaign.Seats[IronsideSeat].Present = false;
        REQUIRE(SettleUntil([&table] { return table().PartnerName() == KestrelName; }));
        wait();
        CHECK_EQ(table().On(MCSide::Give).Points, 0);
    };

    ClassicPage(MCCampaignScreen::MCTab::Trade);
    const auto hold = []
    {
        MCClassicStage::StageDrag(TradeGiveUp.first, TradeGiveUp.second, TradeGiveUp.first, TradeGiveUp.second, 1,
                                  false);
    };

    hold();
    ironsideLeaves();
    MCClassicStage::StageLetGo(TradeGiveUp.first, TradeGiveUp.second);
    Settle();

    // A message up as one is held: its OK takes the release.
    hold();
    REQUIRE(SettleUntil(stepped));
    shown().Classic()->get().Ask("Held.", {});
    const int32_t held = table().On(MCSide::Give).Points;
    MCClassicStage::StageLetGo(TradeGiveUp.first, TradeGiveUp.second);
    MCScreenInput::RealKey(SDL_SCANCODE_ESCAPE);
    wait();
    CHECK(!shown().Classic()->get().Holds());
    CHECK_EQ(table().On(MCSide::Give).Points, held);
    ClassicClick(TradeClear);

    // Let go of while the right button carries a thing.
    hold();
    REQUIRE(SettleUntil(stepped));
    const auto right = [](bool down)
    {
        const auto [x, y] = MCClassicStage::OnStage(TradeOwnRow.first, TradeOwnRow.second);
        MCScreenInput::PixelButton(SDL_BUTTON_RIGHT, down, x, y, MCRemadeTest::MouseFrame);
    };

    MCClassicStage::StageMove(TradeOwnRow.first, TradeOwnRow.second);
    right(true);
    MCClassicStage::StageLetGo(TradeOwnRow.first, TradeOwnRow.second);
    const int32_t carried = table().On(MCSide::Give).Points;
    right(false);
    wait();
    CHECK_EQ(table().On(MCSide::Give).Things.size(), size_t{1});
    CHECK_EQ(table().On(MCSide::Give).Points, carried);
    ClassicClick(TradeClear);

    // MODERN's.
    Session().Campaign.Seats[IronsideSeat].Present = true;
    MCScreenInput::RealKey(SDL_SCANCODE_F7);
    REQUIRE(SettleUntil([&shown] { return !shown().Classic().has_value(); }));
    Settle();
    REQUIRE(MCRemadeTest::ClickChoice(shown(), MCTradeTab::PartnersId, 0));
    Settle();
    Rml::ElementList arrows;
    MCRemadeTest::ElementOf(shown(), "givepoints").GetElementsByClassName(arrows, "arrow");
    REQUIRE_EQ(arrows.size(), size_t{2});
    const Rml::Element& on = *arrows.back();
    MCRemadeTest::DragTo(on, on, false);
    ironsideLeaves();

    // Slid off it and back, the mouse still down.
    const Rml::Vector2f at = MCRemadeTest::Middle(on);
    const Rml::Vector2f off = MCRemadeTest::Middle(MCRemadeTest::ElementOf(shown(), MCTradeTab::TableId));
    MCScreenInput::PixelMove(off.x, off.y, MCRemadeTest::MouseFrame);
    Settle();
    MCScreenInput::PixelMove(at.x, at.y, MCRemadeTest::MouseFrame);
    wait();
    CHECK_EQ(table().On(MCSide::Give).Points, 0);
    MCScreenInput::PixelButton(SDL_BUTTON_LEFT, false, at.x, at.y, MCRemadeTest::MouseFrame);
    Settle();
    CHECK_EQ(table().On(MCSide::Give).Points, 0);
}

/// <summary>
/// Port-only (Redux HD): with a game in the room that has no trades, neither style has TRADE: its tab isn't there, and
/// CLASSIC's bar and lists are 1998's.
/// </summary>
TEST_CASE_ISOLATED("game: TRADE isn't in either style with a game in the room that has no trades")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    using MCTab = MCCampaignScreen::MCTab;
    const MCTestGame::KeepPrefs keptPrefs;
    std::optional<MCTestGame::PinnedSaves> pinned;
    MCTestGame::BootOptions.MenusStyle = MCInterfaceStyle::Classic;
    StartRoomGame(pinned);
    MCPlanningRoom room(TradelessPort, ThreeSeats, std::nullopt, MCMatchFeature::CoopTrades);
    const MCCampaignClassic& classic = ClassicPage(MCTab::MechBay);
    CHECK_EQ(classic.RowsDown(), 0);
    ClassicClick(TradeButton);
    CHECK((MCCampaignMenu::Screen()->get().Tab() == MCTab::MechBay));
    MCScreenInput::RealKey(SDL_SCANCODE_F7);
    REQUIRE(SettleUntil([] { return !MCCampaignMenu::Screen()->get().Classic().has_value(); }));
    Settle();
    MCCampaignScreen& screen = MCCampaignMenu::Screen()->get();
    // (The tab bar keeps a place for it, hidden: a press sent there does nothing either.)
    CHECK(!MCRemadeTest::ElementOf(screen, "tabs").GetChild(static_cast<int>(MCTab::Trade))->IsVisible(true));
    static_cast<void>(MCRemadeTest::ClickChoice(screen, "tabs", static_cast<int>(MCTab::Trade)));
    Settle();
    CHECK((screen.Tab() == MCTab::MechBay));

    // The games without trades gone, it's there, ComStar's counter alone.
    room.Leave(IronsideSeat);
    room.Leave(KestrelSeat);
    REQUIRE(SettleUntil(
        [&screen]
        { return MCRemadeTest::ElementOf(screen, "tabs").GetChild(static_cast<int>(MCTab::Trade))->IsVisible(true); }));
    REQUIRE(MCRemadeTest::ClickChoice(screen, "tabs", static_cast<int>(MCTab::Trade)));
    REQUIRE(SettleUntil([&screen] { return screen.Tab() == MCTab::Trade; }));
    CHECK((screen.Open().Trade.Stage() == MCTradeTable::MCStage::ComStar));
}

/// <summary>
/// Port fix (Redux HD): a co-op player's vehicle the net vehicle list has none for (a Mobile Artillery, as LosTech:
/// Prometheus sells) comes as its seat's own, which ended the other players' games; so does one the list has another for.
/// </summary>
TEST_CASE_ISOLATED("game: a co-op player's unlisted vehicle comes as its seat's own")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    constexpr std::array<std::string_view, 2> Unlisted = {"PV21150", "PV22200"};
    const MCTestGame::KeepPrefs keptPrefs;
    std::optional<MCTestGame::PinnedSaves> pinned;
    StartRoomGame(pinned);
    const std::unique_ptr<Guest> ironside = PlanWithIronside(UnlistedVehiclePort);

    {
        const MCCoopSeatInUse inUse(Session().Campaign.Seats[IronsideSeat].Company);

        for (const std::string_view profile : Unlisted)
        {
            GlobalLog()->ForceVehicleList->AddVehicle(profile, false, false, false)->Assigned = true;
        }

        GlobalLog()->NumberHoldings();
        GlobalLog()->GiveSeatNumbers();
    }

    size_t slot = 0;

    while (slot < MCDeploy::Slots && MCDeploy::Open(slot))
    {
        ++slot;
    }

    slot = slot < MCDeploy::Slots ? slot : MCDeploy::Slots - 1;
    const auto& vehicles = Session().Campaign.Seats[IronsideSeat].Company.ForceVehicleList->Vehicles;
    REQUIRE_EQ(vehicles.size(), Unlisted.size());

    for (const std::shared_ptr<MCLogVehicle>& vehicle : vehicles)
    {
        const MCTest::Scope named(vehicle->FileName);
        REQUIRE(vehicle->SeatNumber != 0);
        const MCDeployForce force{.Lance = static_cast<uint8_t>(slot / MCDeploy::GroupSlots),
                                  .Slot = static_cast<uint8_t>(slot % MCDeploy::GroupSlots),
                                  .NameIndex = static_cast<uint8_t>(vehicle->NameIndex),
                                  .SeatUnit = vehicle->SeatNumber};
        GlobalLog()->HandleDeployForceMessage(ironside->Id(), PackDeployForce(force));
        const std::shared_ptr<MCLogPart> shown = MCDeploy::SlotUnit(slot);
        REQUIRE(shown != nullptr);
        CHECK(shown != vehicle);
        CHECK_EQ(shown->FileName, vehicle->FileName);
        CHECK_EQ(shown->CurTonnage, vehicle->CurTonnage);
        CHECK_EQ(shown->CommanderID, MultiPlayer()->SessionManager->GetPlayer(ironside->Id())->PlayerNumber);
        GlobalLog()->HandleRemoveForceMessage(ironside->Id(), PackRemoveForce(force.Lance, force.Slot));
        CHECK(MCDeploy::SlotUnit(slot) == nullptr);
    }

    CHECK_EQ(vehicles.size(), Unlisted.size());
}

namespace
{
    /// <summary>
    /// OB-331: a vehicle another player bought since a co-op guest last read that seat, which waits unread
    /// (MCCoopSession::TakeStateUnread), comes as itself too as it's dropped.
    /// </summary>
    void UnitsComeAsTheyAre(bool handBusy)
    {
        constexpr std::string_view Bought = "PV21150";
        const MCTestGame::KeepPrefs keptPrefs;
        std::optional<MCTestGame::PinnedSaves> pinned;
        StartRoomGame(pinned);
        const std::unique_ptr<Guest> ironside = PlanWithIronside(handBusy ? BusyHandPort : BoughtVehiclePort);
        uint32_t number = 0;
        uint32_t spareNumber = 0;
        std::string name;
        uint8_t nameIndex = 0;
        // A 'Mech the guest has already, its armor changed too.
        constexpr uint8_t ArmorLeft = 1;
        uint32_t mechNumber = 0;
        MCDeployForce mechSent{.IsMech = true};
        const MCIronsides purchase = ChangeIronsides(
            [&](MCCoopCompany& company)
            {
                const MCCoopSeatInUse inUse(company);
                const std::shared_ptr<MCLogVehicle> vehicle =
                    GlobalLog()->ForceVehicleList->AddVehicle(Bought, false, false, false);
                vehicle->Assigned = true;
                const std::shared_ptr<MCLogVehicle> spare =
                    GlobalLog()->VehicleList->AddVehicle(Bought, false, false, false);
                GlobalLog()->NumberHoldings();
                GlobalLog()->GiveSeatNumbers();
                number = vehicle->SeatNumber;
                spareNumber = spare->SeatNumber;
                name = vehicle->FileName;
                nameIndex = static_cast<uint8_t>(vehicle->NameIndex);
                MCLogMech& mech = *GlobalLog()->ForceMechList->Mechs.front();
                mech.Armor[0].CurArmor = ArmorLeft;
                mechNumber = mech.SeatNumber;
                std::shared_ptr<MCLogWarrior> pilot;
                GlobalLog()->AssignedWarriorList->GetWarriorInfo(mech.PilotIndex, pilot);
                mechSent.NameIndex = static_cast<uint8_t>(mech.NameIndex);
                mechSent.NameVariant = static_cast<uint8_t>(mech.NameVariant);
                mechSent.PilotNameIndex = static_cast<uint8_t>(pilot->NameIndex);
                mechSent.SeatUnit = mech.SeatNumber;
            });
        REQUIRE(mechNumber != 0);
        REQUIRE(number != 0);

        const MCAsGuestOf guest(*ironside);
        const size_t slot = MCDeploy::Slots - 1;
        const size_t left = slot - 1;
        // The one just bought, which no list names.
        const auto placeBought = [&](size_t at)
        {
            GlobalLog()->HandleDeployForceMessage(
                ironside->Id(), PackDeployForce({.Lance = static_cast<uint8_t>(at / MCDeploy::GroupSlots),
                                                 .Slot = static_cast<uint8_t>(at % MCDeploy::GroupSlots),
                                                 .NameIndex = std::numeric_limits<uint8_t>::max(),
                                                 .SeatUnit = number}));
        };

        // No company is read whole for any of it: each unit alone.
        const uint64_t companiesRead = MCCoopCompany::ImagesRead();

        if (handBusy)
        {
            // Placed before its seat's state comes, which then waits behind the guest's hand.
            placeBought(left);
            CHECK(MCDeploy::SlotUnit(left) == nullptr);
            MCPlanningActions::Busy();
        }

        TellIronsides(purchase);
        const auto& seat = Session().Campaign.Seats[IronsideSeat].Company;
        const auto holds = [&seat, number]
        { return std::ranges::contains(seat.ForceVehicleList->Vehicles, number, &MCLogVehicle::SeatNumber); };
        REQUIRE(!holds());
        mechSent.Lance = static_cast<uint8_t>(slot / MCDeploy::GroupSlots);
        mechSent.Slot = static_cast<uint8_t>(slot % MCDeploy::GroupSlots);
        const auto freeHand = []
        {
            // (Busy for the frame it's said in and the next.)
            MCPlanningActions::Tend();
            MCPlanningActions::Tend();
            REQUIRE(!MCPlanningActions::HandBusy());
        };

        GlobalLog()->HandleDeployForceMessage(ironside->Id(), PackDeployForce(mechSent));
        const auto mechShown = [slot] { return std::dynamic_pointer_cast<MCLogMech>(MCDeploy::SlotUnit(slot)); };

        if (handBusy)
        {
            // As the state behind the hand has them, the one placed before it too; one taken out again stays out.
            REQUIRE(mechShown() != nullptr);
            CHECK_EQ(mechShown()->Armor[0].CurArmor, ArmorLeft);
            const auto takeOut = [&](size_t at)
            {
                GlobalLog()->HandleRemoveForceMessage(ironside->Id(),
                                                      PackRemoveForce(static_cast<uint8_t>(at / MCDeploy::GroupSlots),
                                                                      static_cast<uint8_t>(at % MCDeploy::GroupSlots)));
            };

            const size_t taken = slot - 2;
            placeBought(taken);
            CHECK(MCDeploy::SlotUnit(taken) != nullptr);
            takeOut(taken);
            MCPlanningActions::Tend();
            REQUIRE(MCPlanningActions::HandBusy());
            CHECK(MCDeploy::SlotUnit(taken) == nullptr);
            const std::shared_ptr<MCLogPart> bought = MCDeploy::SlotUnit(left);
            REQUIRE(bought != nullptr);
            CHECK_EQ(bought->FileName, name);

            // The hand free, the state's taken: nothing shown again for it.
            freeHand();
            CHECK(MCDeploy::SlotUnit(left) == bought);
            CHECK_EQ(GlobalLog()->CoopDeploys.size(), 2U);
            takeOut(left);
        }

        REQUIRE(mechShown() != nullptr);
        CHECK_EQ(mechShown()->Armor[0].CurArmor, ArmorLeft);
        const auto othersUnits = []
        {
            size_t units = 0;

            for (size_t player = 0; player < MCLogistics::SidePlayers; player++)
            {
                const auto& mechs = GlobalLog()->MpMechLists[0][player];
                const auto& vehicles = GlobalLog()->MpVehicleLists[0][player];
                units += (mechs != nullptr ? mechs->Mechs.size() : 0) +
                         (vehicles != nullptr ? vehicles->Vehicles.size() : 0);
            }

            return units;
        };

        CHECK_EQ(othersUnits(), 1U);

        // The vehicle in the same place with no removal between: one unit there still.
        const std::vector<uint8_t> vehicleSent =
            PackDeployForce({.Lance = static_cast<uint8_t>(slot / MCDeploy::GroupSlots),
                             .Slot = static_cast<uint8_t>(slot % MCDeploy::GroupSlots),
                             .NameIndex = nameIndex,
                             .SeatUnit = number});
        GlobalLog()->HandleDeployForceMessage(ironside->Id(), vehicleSent);
        const std::shared_ptr<MCLogPart> shown = MCDeploy::SlotUnit(slot);
        REQUIRE(shown != nullptr);
        CHECK_EQ(shown->FileName, name);
        CHECK_EQ(othersUnits(), 1U);

        // One not in the force yet isn't shown.
        REQUIRE(spareNumber != 0);
        const auto place = [&](size_t at, uint32_t unit)
        {
            GlobalLog()->HandleDeployForceMessage(
                ironside->Id(), PackDeployForce({.Lance = static_cast<uint8_t>(at / MCDeploy::GroupSlots),
                                                 .Slot = static_cast<uint8_t>(at % MCDeploy::GroupSlots),
                                                 .NameIndex = nameIndex,
                                                 .SeatUnit = unit}));
        };

        const size_t other = slot - 3;
        place(other, spareNumber);
        CHECK(MCDeploy::SlotUnit(other) == nullptr);

        // One come for a place another player's unit has goes there once that's out of it.
        const auto inTheWay = std::make_shared<MCLogVehicle>();
        inTheWay->CommanderID = MCLogistics::SidePlayers;
        auto& dropSlot = GlobalLog()->DropSlots[other / MCDeploy::GroupSlots][other % MCDeploy::GroupSlots];
        dropSlot.Part = inTheWay;
        place(other, number);
        CHECK(MCDeploy::SlotUnit(other) == inTheWay);
        dropSlot.Part.reset();
        MCDeploy::Changed();
        MCPlanningActions::Tend();
        REQUIRE(MCDeploy::SlotUnit(other) != nullptr);
        CHECK_EQ(MCDeploy::SlotUnit(other)->FileName, name);
        CHECK(!holds());
        CHECK_EQ(MCCoopCompany::ImagesRead(), companiesRead);
    }
}

TEST_CASE_ISOLATED("game: another player's unlisted vehicle just bought comes as itself to a co-op guest")
{
    if (MCTestGame::Available())
    {
        UnitsComeAsTheyAre(false);
    }
}

/// <summary>Port fix (Redux HD): the same with the guest's hand on something, which left it off its DEPLOY.</summary>
TEST_CASE_ISOLATED("game: another player's unit placed while a co-op guest's hand is busy shows at once")
{
    if (MCTestGame::Available())
    {
        UnitsComeAsTheyAre(true);
    }
}

/// <summary>
/// Port fix (Redux HD): a unit another player placed shows what changes in it after (a repair's state come behind it),
/// the unit BRIEFING's box has staying in it; and goes with its player, as they leave the planning.
/// </summary>
TEST_CASE_ISOLATED("game: another co-op player's placed unit follows its seat, and goes as they leave")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    constexpr uint8_t ArmorLeft = 1;
    const MCTestGame::KeepPrefs keptPrefs;
    std::optional<MCTestGame::PinnedSaves> pinned;
    StartRoomGame(pinned);
    const std::unique_ptr<Guest> ironside = PlanWithIronside(LateStatePort);
    const size_t slot = MCDeploy::Slots - 1;
    MCDeployForce sent{.IsMech = true,
                       .Lance = static_cast<uint8_t>(slot / MCDeploy::GroupSlots),
                       .Slot = static_cast<uint8_t>(slot % MCDeploy::GroupSlots)};
    const auto repaired = [&sent](MCCoopCompany& company)
    {
        const MCCoopSeatInUse inUse(company);
        MCLogMech& mech = *GlobalLog()->ForceMechList->Mechs.front();
        mech.Armor[0].CurArmor = ArmorLeft;
        std::shared_ptr<MCLogWarrior> pilot;
        GlobalLog()->AssignedWarriorList->GetWarriorInfo(mech.PilotIndex, pilot);
        sent.NameIndex = static_cast<uint8_t>(mech.NameIndex);
        sent.NameVariant = static_cast<uint8_t>(mech.NameVariant);
        sent.PilotNameIndex = static_cast<uint8_t>(pilot->NameIndex);
        sent.SeatUnit = mech.SeatNumber;
    };

    // Then points spent on something else.
    const auto spent = [](MCCoopCompany& company)
    {
        const MCCoopSeatInUse inUse(company);
        ResourcePoints--;
    };

    constexpr uint8_t ArmorSaved = 2;
    const auto saved = [](MCCoopCompany& company)
    { company.ForceMechList->Mechs.front()->Armor[0].CurArmor = ArmorSaved; };
    const std::vector<MCIronsides> changes = ChangeIronsidesInTurn({repaired, spent, saved});
    REQUIRE(sent.SeatUnit != 0U);
    const auto shown = [slot] { return std::dynamic_pointer_cast<MCLogMech>(MCDeploy::SlotUnit(slot)); };

    const MCAsGuestOf guest(*ironside);
    const uint64_t companiesRead = MCCoopCompany::ImagesRead();
    GlobalLog()->HandleDeployForceMessage(ironside->Id(), PackDeployForce(sent));
    REQUIRE(shown() != nullptr);
    CHECK(shown()->Armor[0].CurArmor != ArmorLeft);
    MCPlanningActions::MCOpen& open = MCCampaignMenu::Screen()->get().Open();
    open.Unit = MCDeploy::SlotUnit(slot);

    // Nothing changed: the same unit.
    const std::shared_ptr<MCLogMech> first = shown();
    MCPlanningActions::Tend();
    CHECK(shown() == first);

    // Sent again as it is: in the box still.
    GlobalLog()->HandleDeployForceMessage(ironside->Id(), PackDeployForce(sent));
    CHECK(shown() != first);
    CHECK(open.Unit.Get() == shown());

    // Not off BRIEFING (DEPLOY's page); with an order out as without.
    using MCTab = MCCampaignScreen::MCTab;
    MCCampaignScreen& screen = MCCampaignMenu::Screen()->get();
    screen.ChooseTab(MCTab::Purchasing);
    TellIronsides(changes.front());
    MCPlanningActions::Tend();
    CHECK(shown()->Armor[0].CurArmor != ArmorLeft);
    screen.ChooseTab(MCTab::Briefing);
    Session().OrdersSent++;
    MCPlanningActions::Tend();
    Session().OrdersSent--;
    REQUIRE(shown() != nullptr);
    CHECK_EQ(shown()->Armor[0].CurArmor, ArmorLeft);
    CHECK(open.Unit.Get() == shown());

    // A change of the seat's that leaves the unit as it was: the same unit.
    const std::shared_ptr<MCLogMech> mended = shown();
    const uint32_t revision = Session().Revision;
    TellIronsides(changes[1]);
    CHECK_EQ(Session().Revision, revision + 1);
    MCPlanningActions::Tend();
    CHECK(shown() == mended);

    // The host's whole save come after it was placed, with no state of the seat told: as that has it.
    MCCoopImages images{.Seats = Session().SeatImages(), .Openings = {}};
    images.Seats[IronsideSeat] = changes.back().Image;
    Session().HoldImages(std::move(images));
    MCPlanningActions::Tend();
    REQUIRE(shown() != nullptr);
    CHECK_EQ(shown()->Armor[0].CurArmor, ArmorSaved);
    CHECK_EQ(MCCoopCompany::ImagesRead(), companiesRead);

    GlobalLog()->HandleLostPlayer(ironside->Id(), 0);
    CHECK(MCDeploy::SlotUnit(slot) == nullptr);
    CHECK(GlobalLog()->CoopDeploys.empty());
}

/// <summary>
/// Port fix (Redux HD): another player's change reads their company again on no page of a co-op guest's but TRADE, which
/// shows it whole, as it opens: CLASSIC read it to know TRADE's pictures, whatever its page.
/// </summary>
TEST_CASE_ISOLATED("game: a co-op guest's pages read no other player's company whole but TRADE's")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    using MCTab = MCCampaignScreen::MCTab;
    MCTestGame::BootOptions.MenusStyle = MCInterfaceStyle::Classic;
    const MCTestGame::KeepPrefs keptPrefs;
    std::optional<MCTestGame::PinnedSaves> pinned;
    StartRoomGame(pinned);
    const std::unique_ptr<Guest> ironside = PlanWithIronside(UnreadPagesPort);
    const MCIronsides spent = ChangeIronsides(
        [](MCCoopCompany& company)
        {
            const MCCoopSeatInUse inUse(company);
            ResourcePoints--;
        });
    const auto shown = []() -> MCCampaignScreen& { return MCCampaignMenu::Screen()->get(); };
    Settle();

    const MCAsGuestOf guest(*ironside);
    const uint64_t companiesRead = MCCoopCompany::ImagesRead();
    const uint32_t revision = Session().Revision;
    TellIronsides(spent);
    REQUIRE_EQ(Session().Revision, revision + 1);

    for (const bool classic : {true, false})
    {
        const MCTest::Scope named(classic ? "CLASSIC" : "MODERN");

        if (shown().Classic().has_value() != classic)
        {
            MCScreenInput::RealKey(SDL_SCANCODE_F7);
            REQUIRE(SettleUntil([&] { return shown().Classic().has_value() == classic; }));
        }

        for (const MCTab tab : {MCTab::Purchasing, MCTab::MechBay, MCTab::Briefing})
        {
            shown().ChooseTab(tab);
            REQUIRE(SettleUntil([&] { return shown().Tab() == tab; }));
            Settle();

            if (classic)
            {
                // As it comes back from a window over it.
                shown().Classic()->get().Resume(tab);
                Settle();
            }

            CHECK_EQ(MCCoopCompany::ImagesRead(), companiesRead);
        }
    }

    shown().ChooseTab(MCTab::Trade);
    REQUIRE(SettleUntil([&] { return shown().Tab() == MCTab::Trade; }));
    Settle();
    CHECK_EQ(MCCoopCompany::ImagesRead(), companiesRead + 1);
}

/// <summary>
/// Port fix (Redux HD): a co-op player's 'Mech and MechWarrior the net lists have none for (LosTech: Prometheus hires out
/// four such) were left off the other players' DEPLOY, and a 'Mech the lists have another for showed as that one. Both
/// come as their seat's own, and a MechWarrior other than the message's (changed since the seat was read) doesn't.
/// </summary>
TEST_CASE_ISOLATED("game: a co-op player's unlisted 'Mech and MechWarrior come as their seat's own")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    // Past the lists' ends, as a campaign's own are numbered; 0 is another 'Mech's and another MechWarrior's.
    constexpr int32_t PastTheLists = 232;
    constexpr int32_t Anothers = 0;
    const MCTestGame::KeepPrefs keptPrefs;
    std::optional<MCTestGame::PinnedSaves> pinned;
    StartRoomGame(pinned);
    const std::unique_ptr<Guest> ironside = PlanWithIronside(UnlistedMechPort);
    const MCCoopCompany& company = Session().Campaign.Seats[IronsideSeat].Company;
    const std::shared_ptr<MCLogMech> mech = company.ForceMechList->Mechs.front();
    std::shared_ptr<MCLogWarrior> pilot;
    REQUIRE_EQ(company.AssignedWarriorList->GetWarriorInfo(mech->PilotIndex, pilot), 0);
    REQUIRE(pilot != nullptr);
    REQUIRE(mech->SeatNumber != 0);
    const size_t slot = MCDeploy::Slots - 1;
    // One component hit: its damage isn't in the message.
    constexpr uint8_t Hits = 1;
    REQUIRE(!mech->Inventory->Items.empty());
    mech->Inventory->Items.front()->Stats.front()->Hits = Hits;
    std::vector<uint8_t> items;

    for (const std::shared_ptr<MCLogInventoryItem>& item : mech->Inventory->Items)
    {
        items.insert(items.end(), item->Stats.size(), item->MasterID);
    }

    const auto shownFor = [&](uint8_t pilotNameIndex)
    {
        const MCDeployForce force{.IsMech = true,
                                  .NameVariant = static_cast<uint8_t>(mech->NameVariant),
                                  .Lance = static_cast<uint8_t>(slot / MCDeploy::GroupSlots),
                                  .Slot = static_cast<uint8_t>(slot % MCDeploy::GroupSlots),
                                  .NameIndex = static_cast<uint8_t>(mech->NameIndex),
                                  .PilotNameIndex = pilotNameIndex,
                                  .Items = items,
                                  .SeatUnit = mech->SeatNumber};
        GlobalLog()->HandleDeployForceMessage(ironside->Id(), PackDeployForce(force));
        return MCDeploy::SlotUnit(slot);
    };

    const auto empty = [&]
    {
        GlobalLog()->HandleRemoveForceMessage(ironside->Id(),
                                              PackRemoveForce(static_cast<uint8_t>(slot / MCDeploy::GroupSlots),
                                                              static_cast<uint8_t>(slot % MCDeploy::GroupSlots)));
        CHECK(MCDeploy::SlotUnit(slot) == nullptr);
    };

    for (const int32_t index : {PastTheLists, Anothers})
    {
        const MCTest::Scope named(std::format("name index {}", index));
        mech->NameIndex = index;
        pilot->NameIndex = index;
        const std::shared_ptr<MCLogPart> shown = shownFor(static_cast<uint8_t>(index));
        REQUIRE(shown != nullptr);
        CHECK(shown != mech);
        CHECK_EQ(shown->FileName, mech->FileName);
        CHECK_EQ(shown->CurTonnage, mech->CurTonnage);
        CHECK(!shown->LocalPart);
        REQUIRE(!shown->Inventory->Items.empty());
        CHECK_EQ(shown->Inventory->Items.front()->Stats.front()->Hits, Hits);
        const auto& shownMech = static_cast<const MCLogMech&>(*shown);
        CHECK_EQ(shownMech.PilotIndex, -1);
        const std::shared_ptr<MCLogWarrior> aboard = shownMech.NetworkPilot.lock();
        REQUIRE(aboard != nullptr);
        CHECK(aboard != pilot);
        CHECK_EQ(aboard->Callsign, pilot->Callsign);
        CHECK(aboard->Id != pilot->Id);
        empty();
    }

    // The message's MechWarrior isn't the one this game has aboard: the list's, not the seat's.
    constexpr uint8_t Listed = 1;
    const std::shared_ptr<MCLogPart> changed = shownFor(Listed);
    REQUIRE(changed != nullptr);
    const std::shared_ptr<MCLogWarrior> listed = static_cast<const MCLogMech&>(*changed).NetworkPilot.lock();
    REQUIRE(listed != nullptr);
    CHECK_EQ(listed->NameIndex, static_cast<int32_t>(Listed));
    empty();
    CHECK_EQ(company.ForceMechList->Mechs.front(), mech);
    CHECK_EQ(mech->PilotIndex >= 0, true);
}
