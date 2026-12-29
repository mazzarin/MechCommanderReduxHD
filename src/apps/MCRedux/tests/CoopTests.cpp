#include "stdafx.h"
#include "ClassicStage.h"
#include "MCCoopHostSide.h"
#include "MCTest.h"
#include "MCMissionModules.h"
#include "MCPort.h"
#include "MCScratchFolder.h"
#include "MCTestGuest.h"
#include "MCTwoGames.h"
#include "RemadeScreens.h"
#include "ScreenInput.h"
#include "TestGame.h"
#include "abl/MCAblCompiler.h"
#include "abl/MCAblCoopLedger.h"
#include "abl/MCAblEffects.h"
#include "abl/MCAblModule.h"
#include "abl/MCAblRuntime.h"
#include "abl/MCAblSymbolTable.h"
#include "ai/MCGlobalMap.h"
#include "ai/MCMoveGeometry.h"
#include "ai/MCMovePath.h"
#include "ai/MCMoveSystem.h"
#include "ai/MCScenarioMap.h"
#include "ai/MCTacticalOrder.h"
#include "engine/MCByteFlag.h"
#include "camera/MCMainWindow.h"
#include "gui/MCGuiStartup.h"
#include "gui/MCGuiSmackerWindow.h"
#include "gui/MCGuiGlobals.h"
#include "gui/MCScreenChange.h"
#include "gui/MCScreenFlow.h"
#include "gui/MCUpdateDisplay.h"
#include "iface/MCBattleModel.h"
#include "iface/MCCoopBanner.h"
#include "iface/MCTacticalInterface.h"
#include "lib/MCFile.h"
#include "lib/MCFitIniFile.h"
#include "lib/MCPacketFile.h"
#include "linkup/MCFidpGroup.h"
#include "linkup/MCFidpMessage.h"
#include "linkup/MCFidpSession.h"
#include "linkup/MCFidpPlayer.h"
#include "linkup/MCSessionManager.h"
#include "logistics/MCCampaignClassic.h"
#include "logistics/MCCampaignMenu.h"
#include "logistics/MCChooseCampaignModel.h"
#include "logistics/MCMissionNames.h"
#include "logistics/MCClassicTokens.h"
#include "logistics/MCComStar.h"
#include "logistics/MCCoopCampaign.h"
#include "logistics/MCCoopOrders.h"
#include "logistics/MCCoopPackages.h"
#include "logistics/MCCoopRoom.h"
#include "logistics/MCCoopSession.h"
#include "logistics/MCCoopTrade.h"
#include "logistics/MCDeploy.h"
#include "logistics/MCLogChat.h"
#include "logistics/MCLogisticsTabs.h"
#include "logistics/MCMainMenuModel.h"
#include "logistics/MCMatchMaps.h"
#include "logistics/MCMechBay.h"
#include "logistics/MCPauseScreen.h"
#include "logistics/MCPlanningActions.h"
#include "logistics/MCCoopRows.h"
#include "logistics/MCMenuScreens.h"
#include "logistics/MCPurMechList.h"
#include "logistics/MCPurPilotList.h"
#include "logistics/MCQuestionWindow.h"
#include "logistics/MCRoomScreen.h"
#include "logistics/MCMissionLogisticsBridge.h"
#include "logistics/MCSaves.h"
#include "logistics/MCSmuti.h"
#include "logistics/MCStore.h"
#include "logistics/MCUnitLimits.h"
#include "main/MCFanCampaign.h"
#include "main/MCGameContext.h"
#include "main/MCGameSession.h"
#include "main/MCGamePaths.h"
#include "main/MCForceMessages.h"
#include "main/MCInventoryList.h"
#include "main/MCLogMech.h"
#include "main/MCLogMechList.h"
#include "main/MCLogVehicle.h"
#include "main/MCLogWarrior.h"
#include "main/MCLogWarriorList.h"
#include "main/MCLogistics.h"
#include "main/MCMissionGlobals.h"
#include "main/MCPrefs.h"
#include "mission/MCCoopIds.h"
#include "mission/MCCoopMission.h"
#include "mission/MCDifficultySettings.h"
#include "mission/MCMission.h"
#include "mission/MCMissionEnd.h"
#include "mission/MCResultsClassic.h"
#include "mission/MCResultsMenu.h"
#include "mission/MCScenario.h"
#include "network/MCCoopListing.h"
#include "network/MCCoopDrift.h"
#include "network/MCCoopMessages.h"
#include "network/MCCoopSeatMessages.h"
#include "network/MCMapUnits.h"
#include "network/MCMatchFeatures.h"
#include "network/MCMechHandover.h"
#include "network/MCMultiPlayer.h"
#include "network/MCMultiPlayerHandlers.h"
#include "network/MCMultiPlayerMessages.h"
#include "network/MCRoomEnd.h"
#include "object/MCArtillery.h"
#include "object/MCBattleMech.h"
#include "object/MCCommander.h"
#include "object/MCContactSystem.h"
#include "object/MCElemental.h"
#include "object/MCForces.h"
#include "object/MCMasterComponent.h"
#include "object/MCMechGameSystem.h"
#include "object/MCMechWarrior.h"
#include "object/MCMiscTerrainObject.h"
#include "object/MCMover.h"
#include "object/MCMoverGroup.h"
#include "object/MCObjectQueue.h"
#include "object/MCObjectSystem.h"
#include "object/MCObjectType.h"
#include "object/MCTeam.h"
#include "object/MCTrain.h"
#include "object/MCTrainCar.h"
#include "object/MCWeaponShotInfo.h"
#include "platform/MCFileSystem.h"
#include "sound/MCRadio.h"
#include "sprite/MCMechActor.h"
#include "sprite/MCMechStops.h"
#include "terrain/MCTerrain.h"
#include "ui/MCMenusStyle.h"
#include "ui/MCRmlDialog.h"

#include <charconv>
#include <cmath>
#include <functional>
#include <map>
#include <mutex>
#include <numeric>
#include <random>
#include <ranges>
#include <regex>
#include <bit>
#include <set>
#include <sstream>
#include <chrono>
#include <thread>
#include <tuple>

#if defined(__APPLE__)
#include <csignal>
#include <cstdio>
#include <dlfcn.h>
#include <execinfo.h>
#include <unistd.h>
#endif

// Port-only (Redux HD; the workspace's SPEC-coop.md): co-op campaigns, two or three players against a campaign
// mission's own forces, the mission script on the host's game alone.

namespace
{
    /// <summary>The two campaigns' master files: 1998's campaign and the expansion's.</summary>
    constexpr std::array<std::string_view, 2> CampaignMasters = {"mechcmdr1", "xmechcmdr1"};

    /// <summary>The missions the two campaigns play: 1998's 30 and the expansion's 12.</summary>
    constexpr size_t CampaignMissions = 42;

    /// <summary>
    /// The missions <paramref name="master"/>'s campaign plays, in order: its scenarios up to its LastScenario (those
    /// after it are never played).
    /// </summary>
    std::vector<std::string> CampaignScenarios(std::string_view master)
    {
        MCFitIniFile file;
        REQUIRE_EQ(file.Open(std::format("data\\missions\\{}.fit", master)), NO_ERR);
        const std::expected<MCMissionLists, int32_t> lists = MCMission::ReadMissionLists(file, true, false);
        REQUIRE(lists.has_value());
        REQUIRE(lists->LastScenario.has_value());
        const size_t played = std::min(lists->Scenarios.size(), size_t{*lists->LastScenario} + 1);
        return {lists->Scenarios.begin(), lists->Scenarios.begin() + static_cast<ptrdiff_t>(played)};
    }
}

TEST_CASE("co-op: the ledger sorts the script routines, each effect with what carries it")
{
    int32_t sorted = 0;

    for (int32_t i = 0; i < static_cast<int32_t>(MCAblRoutineKey::Count); i++)
    {
        const auto key = static_cast<MCAblRoutineKey>(i);
        const MCCoopLedgerEntry entry = MCCoopLedger(key);
        MCTest::Scope routine(std::format("routine {} ({})", i, MCAblRoutineName(key)));

        // An effect names what takes it to the guests; a read carries nothing.
        if (entry.Sort == MCCoopSort::Effect)
        {
            CHECK(entry.Carrier != MCCoopCarrier::None);
        }

        if (entry.Sort == MCCoopSort::Read || entry.Sort == MCCoopSort::Unsorted)
        {
            CHECK_EQ(entry.Carrier, MCCoopCarrier::None);
        }

        // Only a routine a script can name is sorted.
        if (entry.Sort != MCCoopSort::Unsorted)
        {
            CHECK(!MCAblRoutineName(key).empty());
            sorted++;
        }
    }

    // The objectives, the music, Betty and the sides go in co-op's own effects; a script's strike in 1998's chunk.
    CHECK_EQ(MCCoopLedger(MCAblRoutineKey::SetObjectiveStatus),
             (MCCoopLedgerEntry{MCCoopSort::Effect, MCCoopCarrier::CoopEffect}));
    CHECK_EQ(MCCoopLedger(MCAblRoutineKey::CallStrikeEx),
             (MCCoopLedgerEntry{MCCoopSort::Effect, MCCoopCarrier::ArtilleryChunk}));
    CHECK_EQ(MCCoopLedger(MCAblRoutineKey::CheckObjectiveStatus), (MCCoopLedgerEntry{MCCoopSort::Read}));
    CHECK_EQ(MCCoopLedger(MCAblRoutineKey::Random), (MCCoopLedgerEntry{MCCoopSort::Host}));
    CHECK_EQ(MCCoopLedger(MCAblRoutineKey::OrderPowerDown),
             (MCCoopLedgerEntry{MCCoopSort::Host, MCCoopCarrier::UnitUpdates}));
    CHECK_EQ(MCCoopLedger(MCAblRoutineKey::Count), MCCoopLedgerEntry{});
    CHECK(sorted > 150);

    // The unsorted among a script's calls, each once.
    const std::array called = {MCAblRoutineKey::GetTime, MCAblRoutineKey::SetTonnage, MCAblRoutineKey::Repair,
                               MCAblRoutineKey::SetTonnage, MCAblRoutineKey::SetObjectiveStatus};
    CHECK_EQ(MCCoopUnsortedRoutines(called),
             (std::vector<MCAblRoutineKey>{MCAblRoutineKey::SetTonnage, MCAblRoutineKey::Repair}));
}

/// <summary>
/// The effects co-op's host sends in its own message (MCAblEffects) are those of the routines the ledger sends so, each
/// carrying the numbers its routine acts on.
/// </summary>
TEST_CASE("co-op: the script's effects made apart are the routines the ledger sends in co-op's own message")
{
    for (int32_t i = 0; i < static_cast<int32_t>(MCAblRoutineKey::Count); i++)
    {
        const auto key = static_cast<MCAblRoutineKey>(i);
        MCTest::Scope routine(std::format("routine {} ({})", i, MCAblRoutineName(key)));
        // A strike goes both ways: a side's in the chunk, the map's own, by an event, as an effect.
        CHECK_EQ(MCAblEffects::Shape(key).has_value(),
                 MCCoopLedger(key).Carrier == MCCoopCarrier::CoopEffect || key == MCAblRoutineKey::CallStrikeEx);
    }

    // An objective's status: the objective and the status; its place, three reals.
    CHECK(MCAblEffects::WellFormed({.Routine = MCAblRoutineKey::SetObjectiveStatus, .Integers = {2, 1}}));
    CHECK(!MCAblEffects::WellFormed({.Routine = MCAblRoutineKey::SetObjectiveStatus, .Integers = {2}}));
    CHECK(MCAblEffects::WellFormed(
        {.Routine = MCAblRoutineKey::SetObjectivePos, .Integers = {0}, .Reals = {10.0f, 20.0f, 0.0f}}));
    CHECK(!MCAblEffects::WellFormed({.Routine = MCAblRoutineKey::SetObjectivePos,
                                     .Integers = {0},
                                     .Reals = {std::numeric_limits<float>::quiet_NaN(), 20.0f, 0.0f}}));
    CHECK(!MCAblEffects::WellFormed({.Routine = MCAblRoutineKey::GetTime}));
}

/// <summary>
/// The players' strikes in a co-op mission are one pool every player's commander shows: a strike by one spends the kind
/// from each, and none is called once it is gone. Mission 1-1's two commanders stand in for two players' (commander 1 is
/// a co-op guest's).
/// </summary>
TEST_CASE_ISOLATED("game: a co-op player's strike spends its kind from every player's count, none past the pool's end")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    REQUIRE(MCTestGame::StartMission(1));
    constexpr int32_t PlayerMechPart = 0x200;
    constexpr int32_t SmallStrike = 0;
    constexpr int32_t NominalTime = -1;
    constexpr int32_t Pool = 2;
    const std::shared_ptr<MCMover> mech = GetMoverFromPartId(PlayerMechPart);
    REQUIRE(mech != nullptr);
    const std::shared_ptr<MCCommander> host = CommanderById(0);
    const std::shared_ptr<MCCommander> guest = CommanderById(1);
    REQUIRE(host != nullptr);
    REQUIRE(guest != nullptr);
    const auto strikesInWorld = []
    {
        return std::ranges::count_if(ObjectList()->DefaultList(), [](const std::shared_ptr<MCBaseObject>& object)
                                     { return object->ObjectClass == MCObjectClass::Artillery; });
    };

    for (const std::shared_ptr<MCCommander>& player : {host, guest})
    {
        player->SetNumSmallStrikes(Pool);
        player->SetNumLargeStrikes(1);
    }

    MCSetMatchFeaturesInForce(MCMatchFeature::Coop);
    CallArtillery(guest->GetId(), SmallStrike, mech->GetPosition(), NominalTime, 0);
    CHECK_EQ(host->NumSmallStrikes, Pool - 1);
    CHECK_EQ(guest->NumSmallStrikes, Pool - 1);
    CHECK_EQ(host->NumLargeStrikes, 1);
    CallArtillery(host->GetId(), SmallStrike, mech->GetPosition(), NominalTime, 0);
    CHECK_EQ(host->NumSmallStrikes, 0);
    CHECK_EQ(guest->NumSmallStrikes, 0);

    // The pool's end: no strike.
    const auto before = strikesInWorld();
    CallArtillery(guest->GetId(), SmallStrike, mech->GetPosition(), NominalTime, 0);
    CHECK_EQ(strikesInWorld(), before);

    // The script's gift to one player (a captured artillery crate's, in some fan missions) is every player's too, by the
    // mission's number of whichever took it (a guest's own is 3), its other kinds as they were. Red before: the one's
    // alone, on the host's game alone.
    constexpr int32_t LargeStrike = 1;
    constexpr int32_t Given = 2;

    for (const int32_t taker : {0, MCCoopIds::MissionCommander(guest->GetId())})
    {
        MCAblEffects::Apply({.Routine = MCAblRoutineKey::AddStrikes, .Integers = {taker, LargeStrike, Given}});
    }

    CHECK_EQ(host->NumLargeStrikes, 1 + 2 * Given);
    CHECK_EQ(guest->NumLargeStrikes, 1 + 2 * Given);
    CHECK_EQ(host->NumSmallStrikes, 0);
    MCAblEffects::Apply({.Routine = MCAblRoutineKey::SetStrikes, .Integers = {0, LargeStrike, 1}});
    CHECK_EQ(host->NumLargeStrikes, 1);
    CHECK_EQ(guest->NumLargeStrikes, 1);

    // Outside co-op a commander's strikes are its own.
    MCSetMatchFeaturesInForce(0);
    MCAblEffects::Apply({.Routine = MCAblRoutineKey::AddStrikes, .Integers = {0, LargeStrike, Given}});
    CHECK_EQ(host->NumLargeStrikes, 1 + Given);
    CHECK_EQ(guest->NumLargeStrikes, 1);
    host->SetNumSmallStrikes(1);
    guest->SetNumSmallStrikes(1);
    CallArtillery(host->GetId(), SmallStrike, mech->GetPosition(), NominalTime, 0);
    CHECK_EQ(host->NumSmallStrikes, 0);
    CHECK_EQ(guest->NumSmallStrikes, 1);
}

/// <summary>
/// Port-only (Redux HD; the workspace's "Same battle" notes): a co-op host's strike of the Clans' kinds (a mission
/// script's for its enemy) lands as single player's does, while a match keeps 1998's rule that every strike is of the
/// Inner Sphere's kinds. Mission 1-1's commander 1 calls them.
/// </summary>
TEST_CASE_ISOLATED("game: a co-op host's strikes of the Clans' kinds land as single player's, a match's as 1998's")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    REQUIRE(MCTestGame::StartMission(1));
    constexpr int32_t PlayerMechPart = 0x200;
    constexpr int32_t NominalTime = -1;
    // CallArtillery's Clan kinds (small, large, sensor), and the Inner Sphere's kind each stands for in 1998's matches.
    constexpr std::array ClanKinds = {4, 5, 6};
    constexpr int32_t MatchKindShift = 4;
    const std::shared_ptr<MCMover> mech = GetMoverFromPartId(PlayerMechPart);
    REQUIRE(mech != nullptr);
    const std::shared_ptr<MCCommander> clans = CommanderById(1);
    REQUIRE(clans != nullptr);
    // The object type of the strike a call of the kind makes (-1: none).
    const auto strikeType = [&clans, &mech](int32_t kind)
    {
        const auto strikes = []
        {
            std::map<const MCBaseObject*, int32_t> types;

            for (const std::shared_ptr<MCBaseObject>& object : ObjectList()->DefaultList())
            {
                if (object->ObjectClass == MCObjectClass::Artillery)
                {
                    types.emplace(object.get(), static_cast<MCGameObject&>(*object).GetObjectType()->ObjTypeNum);
                }
            }

            return types;
        };

        const std::map<const MCBaseObject*, int32_t> before = strikes();
        clans->SetNumSmallStrikes(1);
        clans->SetNumLargeStrikes(1);
        clans->SetNumSensorStrikes(1);
        CallArtillery(clans->GetId(), kind, mech->GetPosition(), NominalTime, 0);

        for (const auto& [object, type] : strikes())
        {
            if (!before.contains(object))
            {
                return type;
            }
        }

        return -1;
    };

    const auto host = std::make_shared<MCMultiPlayer>();
    host->IsServer = true;
    MCGameContext::Current().SetMultiPlayer(host);

    for (const int32_t kind : ClanKinds)
    {
        MCTest::Scope strike(std::format("strike kind {}", kind));
        MCSetMatchFeaturesInForce(MCMatchFeature::Coop);
        CHECK_EQ(strikeType(kind), ArtilleryTypeTable[static_cast<size_t>(kind)]);

        MCSetMatchFeaturesInForce(0);
        CHECK_EQ(strikeType(kind), ArtilleryTypeTable[static_cast<size_t>(kind - MatchKindShift)]);
    }

    MCGameContext::Current().SetMultiPlayer(nullptr);
}

/// <summary>
/// Port-only (Redux HD; the workspace's "Same battle" notes): a co-op host's computer 'Mechs search their paths with
/// their jumps as single player's do, where 1998's matches gave no mover jumps: with other offsets to try, a search
/// finds other paths (the same-battle sweep's 3-2 and 2-5 parted from single player's by them). On 3-2, its first
/// computer 'Mech with jump jets searches from where it stands to a cell off to one side with its jumps' offsets and
/// comes to single player's path in co-op too; in a match it searches with none.
/// </summary>
TEST_CASE_ISOLATED("game: a co-op host's computer 'Mech finds single player's path, its jumps too")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    constexpr int32_t Mission32 = 14;
    // A local path (the window around the start), standing 'Mechs in the way and path locks costing (PathFinderParams).
    constexpr int32_t LocalPath = 1;
    constexpr uint32_t PathParams = 0xc0;
    // A search's offsets without jumps: the eight neighbours.
    constexpr int32_t Neighbours = 8;
    // The goal's cells off the 'Mech's, each way.
    constexpr int32_t GoalCells = 12;
    REQUIRE(MCTestGame::StartMission(Mission32));
    std::shared_ptr<MCMover> mech;

    for (int32_t partId = MCMover::FirstPartId; partId < MCMover::EndPartId && mech == nullptr; partId++)
    {
        const std::shared_ptr<MCMover> mover = GetMoverFromPartId(partId);
        int32_t offsets = 0;
        int32_t cost = 0;

        if (mover != nullptr && mover->ObjectClass == MCObjectClass::BattleMech && mover->GetPilot() != nullptr &&
            mover->GetPilot()->OnHomeTeam() == 0 && mover->GetJumpRange(offsets, cost) > 0.0f)
        {
            mech = mover;
        }
    }

    REQUIRE(mech != nullptr);
    const MCVector3D start = mech->GetPosition();
    int32_t tileR = 0;
    int32_t tileC = 0;
    int32_t cellR = 0;
    int32_t cellC = 0;
    MCScenarioMap::WorldToMapPos(start, tileR, tileC, cellR, cellC);
    const MCVector3D goal =
        MapCellToWorldPos(tileR * MapCellDim + cellR - GoalCells, tileC * MapCellDim + cellC - GoalCells);
    struct MCSearched
    {
        int32_t Offsets = 0;
        std::vector<std::tuple<int32_t, int32_t, int32_t, int32_t>> Cells;
    };

    const auto searched = [&mech, &start, &goal]
    {
        MCPathSearch search;
        search.MovingObject = mech;
        MCMovePath path;
        const int32_t steps = mech->CalcMovePath(search, path, LocalPath, start, goal, {}, PathParams);
        MCSearched found{.Offsets = PathFindMap().NumOffsets};

        for (int32_t i = 0; i < steps; i++)
        {
            const MCPathStep& step = path.StepList[static_cast<size_t>(i)];
            found.Cells.emplace_back(step.TileR, step.TileC, step.CellR, step.CellC);
        }

        return found;
    };

    const MCSearched singlePlayer = searched();
    REQUIRE(singlePlayer.Offsets > Neighbours);

    const auto host = std::make_shared<MCMultiPlayer>();
    host->IsServer = true;
    MCGameContext::Current().SetMultiPlayer(host);
    MCSetMatchFeaturesInForce(MCMatchFeature::Coop);
    const MCSearched coop = searched();
    CHECK_EQ(coop.Offsets, singlePlayer.Offsets);
    CHECK(coop.Cells == singlePlayer.Cells);

    // A match keeps 1998's: no jumps.
    MCSetMatchFeaturesInForce(0);
    CHECK_EQ(searched().Offsets, Neighbours);
    MCGameContext::Current().SetMultiPlayer(nullptr);
}

/// <summary>
/// Port-only (co-op): the campaign a co-op game read goes with the game (the user's, 9 Dec: RETURN TO GAME read "Original
/// campaign" after a co-op game was left), as starting one let go of single player's.
/// </summary>
TEST_CASE_ISOLATED("game: leaving a co-op game lets go of its campaign: no RETURN TO GAME")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    REQUIRE(MCTestGame::StartLogistics());
    MCGameContext::Current().SetMultiPlayer(std::make_shared<MCMultiPlayer>());
    // The co-op campaign's mission, as its seat's read sets it.
    GlobalLog()->CurrentMission = 0;
    CHECK(MCMainMenuModel::Choices().Returns);
    MCGameContext::Current().SetMultiPlayer(nullptr);
    CHECK_EQ(GlobalLog()->CurrentMission, -1);
    CHECK(!MCMainMenuModel::Choices().Returns);

    // MULTIPLAYER's BACK after a co-op room: the main menu shows no choice of the campaign left.
    MCMainMenuScreens::SwapTo(MCMainPanel::Multiplayer);
    REQUIRE(MultiPlayer() != nullptr);
    GlobalLog()->CurrentMission = 0;
    MCMainMenuModel::ToMainMenu();
    REQUIRE(MCMainMenuScreens::MainOnTop());
    CHECK(MultiPlayer() == nullptr);
    CHECK(!MCRemadeTest::Visible(MCTestGuest::Panel(MCMainPanel::Main), "return"));
    CHECK(!MCRemadeTest::Visible(MCTestGuest::Panel(MCMainPanel::Main), "save"));
}

/// <summary>
/// Port-only (Redux HD; the workspace's "Same battle" notes): a co-op host's update of its units, which it sends at the
/// end of each frame, leaves each pilot's last target and its orders as they are (its status chunk's target, which reads
/// the pilot's), for its own brain to forget a target no longer worth shooting as single player's does; 1998's (a
/// match's) forgot it there and then, and cleared the pilot's attack on it (on 1-3 the host's Saracen dropped its
/// attack on the Commando it had just disabled at 10.13 s, a frame before single player's). On 1-1, a player's 'Mech set
/// on an enemy unit with an attack order on it, the enemy then disabled: after the update its order and target stand in
/// co-op, its own brain then forgetting both; in a match the update forgets them.
/// </summary>
TEST_CASE_ISOLATED(
    "game: a co-op host's update leaves its pilots' targets and orders to their brains, as single player's")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    constexpr int32_t Mission11 = 1;
    REQUIRE(MCTestGame::StartMission(Mission11));
    const std::shared_ptr<MCMover> mech = GetMoverFromPartId(MCMover::FirstPartId);
    REQUIRE(mech != nullptr);
    const std::shared_ptr<MCMechWarrior> pilot = mech->GetPilot();
    REQUIRE(pilot != nullptr);
    std::shared_ptr<MCMover> enemy;

    for (int32_t partId = MCMover::FirstPartId; partId < MCMover::EndPartId && enemy == nullptr; partId++)
    {
        if (const std::shared_ptr<MCMover> mover = GetMoverFromPartId(partId);
            mover != nullptr && mover->GetAlignment() != pilot->Alignment && mover->IsDisabled() == 0)
        {
            enemy = mover;
        }
    }

    REQUIRE(enemy != nullptr);
    constexpr std::string_view BadTarget = " the test's status chunk: bad target type ";
    // Set on the enemy, which is then disabled, as a kill leaves it.
    const auto aimAtDisabled = [&pilot, &enemy]
    {
        enemy->Status = 0;
        pilot->CurTacOrder.Reset(MCOrderOrigin::Player, MCTacticalOrderCode::AttackObject, 0);
        pilot->CurTacOrder.Target = enemy;
        pilot->SetLastTarget(enemy);
        enemy->Status = 1;
    };

    const auto host = std::make_shared<MCMultiPlayer>();
    host->IsServer = true;
    MCGameContext::Current().SetMultiPlayer(host);
    MCSetMatchFeaturesInForce(MCMatchFeature::Coop);
    aimAtDisabled();
    mech->SetStatusChunkTarget(BadTarget);
    CHECK(pilot->CurTacOrder.Code == MCTacticalOrderCode::AttackObject);
    CHECK(LockObject(pilot->LastTarget) == enemy);
    // Its brain's look forgets both.
    CHECK(pilot->GetLastTarget() == nullptr);
    CHECK(!pilot->CurTacOrder.IsCombatOrder());

    // A match's update forgets them.
    MCSetMatchFeaturesInForce(0);
    aimAtDisabled();
    mech->SetStatusChunkTarget(BadTarget);
    CHECK(!pilot->CurTacOrder.IsCombatOrder());
    CHECK(LockObject(pilot->LastTarget) == nullptr);
    enemy->Status = 0;
    MCGameContext::Current().SetMultiPlayer(nullptr);
}

/// <summary>
/// The effects message takes a host's effects to its guests whole and in order, in as many messages as they need, none
/// longer than a message carries; a short, padded or unknown one is refused whole.
/// </summary>
TEST_CASE("co-op: the effects message carries the host's effects in order, and a malformed one is refused")
{
    // One of each routine's, then enough reveals for a second message.
    constexpr int32_t Reveals = 40;
    std::vector<MCAblEffect> effects;

    for (int32_t i = 0; i < static_cast<int32_t>(MCAblRoutineKey::Count); i++)
    {
        const auto key = static_cast<MCAblRoutineKey>(i);

        if (const std::optional<MCAblEffectShape> shape = MCAblEffects::Shape(key); shape.has_value())
        {
            MCAblEffect effect{.Routine = key};

            for (int32_t n = 0; n < shape->Integers; n++)
            {
                effect.Integers.push_back(i * 100 - n);
            }

            for (int32_t n = 0; n < shape->Reals; n++)
            {
                effect.Reals.push_back(static_cast<float>(i) + 0.25f * static_cast<float>(n));
            }

            effects.push_back(std::move(effect));
        }
    }

    for (int32_t i = 0; i < Reveals; i++)
    {
        effects.push_back({.Routine = MCAblRoutineKey::SetRevealed,
                           .Integers = {i % 2},
                           .Reals = {250.0f, static_cast<float>(i), -static_cast<float>(i)}});
    }

    const std::vector<std::vector<uint8_t>> messages = MCCoopEffectsMessages(effects);
    REQUIRE(messages.size() >= 2);
    std::vector<MCAblEffect> received;

    for (const std::vector<uint8_t>& message : messages)
    {
        CHECK(message.size() <= MCMultiPlayer::MaxWireMessage);
        CHECK_EQ(LinkupHeaderOf(message), GuaranteedHeader(MCMPMessageType::CoopEffects));
        const std::optional<std::vector<MCAblEffect>> read = MCReadCoopEffects(message);
        REQUIRE(read.has_value());
        received.insert(received.end(), read->begin(), read->end());
    }

    CHECK(received == effects);
    CHECK(MCCoopEffectsMessages({}).empty());

    // A message cut short, one with a byte past its effects, one counting an effect it hasn't: refused.
    const std::vector<uint8_t>& first = messages.front();
    CHECK(!MCReadCoopEffects(std::span(first).first(first.size() - 1)).has_value());
    std::vector<uint8_t> padded = first;
    padded.push_back(0);
    CHECK(!MCReadCoopEffects(padded).has_value());
    std::vector<uint8_t> overcounted = first;
    // The count follows the header, low byte first.
    overcounted[sizeof(MCFIGuaranteedMessageHeader)]++;
    CHECK(!MCReadCoopEffects(overcounted).has_value());

    // A routine whose effect isn't made apart (a read), and a real that isn't a number: refused.
    std::vector<uint8_t> unknown =
        MCCoopEffectsMessages(std::vector<MCAblEffect>{{.Routine = MCAblRoutineKey::StopMusic}}).front();
    REQUIRE_EQ(unknown.size(), sizeof(MCMPCoopEffectsMessage) + sizeof(uint16_t));
    const auto getTime = static_cast<uint16_t>(MCAblRoutineKey::GetTime);
    std::memcpy(unknown.data() + sizeof(MCMPCoopEffectsMessage), &getTime, sizeof(getTime));
    CHECK(!MCReadCoopEffects(unknown).has_value());
    std::vector<uint8_t> notANumber =
        MCCoopEffectsMessages(
            std::vector<MCAblEffect>{{.Routine = MCAblRoutineKey::SetTrainSpeed, .Integers = {7}, .Reals = {1.0f}}})
            .front();
    const float nan = std::numeric_limits<float>::quiet_NaN();
    std::memcpy(notANumber.data() + notANumber.size() - sizeof(float), &nan, sizeof(nan));
    CHECK(!MCReadCoopEffects(notANumber).has_value());
}

/// <summary>
/// What a co-op mission's script says again every turn goes to the guests once a batch. X3-1's alarm brings its 21
/// pop-up turrets in and shows the ground round each, every turn while it sounds: a host at 240 frames a second sent
/// each 80 times a batch, 94 messages, and one that has 128 unanswered drops its guest. Before them each turn it asks for
/// the vehicles it makes, and with the roadblock's power out it takes the turrets there out. An objective's place goes as
/// it was last set. What was undone between is said again in its order, and a sound is played as often as it was.
/// </summary>
TEST_CASE_ISOLATED("game: a co-op host sends what its script repeats every turn to its guests once a batch")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    REQUIRE(MCTestGame::StartMission(1));
    // Numbers mission 1-1 has no unit by: only what is sent counts here.
    constexpr int32_t FirstTurret = 3000;
    constexpr int32_t Turrets = 21;
    // The first power station's; the rest are the second's.
    constexpr int32_t FirstStationTurrets = 13;
    constexpr int32_t FirstRoadblockTurret = 3100;
    constexpr int32_t RoadblockTurrets = 12;
    constexpr int32_t FirstVehicle = 3200;
    // A lance with no one in it.
    constexpr int32_t Group = 32;
    constexpr int32_t InnerSphere = 1;
    constexpr float RevealMeters = 75.0f;
    constexpr float Apart = 100.0f;
    // A batch, 0.33 s (MCMultiPlayer::WorldStateUpdateFrequency), at 240 frames a second.
    constexpr int32_t BatchTurns = 80;
    constexpr size_t MostMessages = 2;
    const auto game = std::make_shared<MCMultiPlayer>();
    game->IsServer = true;
    MCGameContext::Current().SetMultiPlayer(game);
    MCSetMatchFeaturesInForce(MCMatchFeature::Coop);
    MCAblEffects::ForgetKept();
    const auto active = [](int32_t part, int32_t on)
    { return MCAblEffect{.Routine = MCAblRoutineKey::SetObjectActive, .Integers = {part, on}}; };
    const auto create = [](int32_t part)
    { return MCAblEffect{.Routine = MCAblRoutineKey::ObjectCreate, .Integers = {part}}; };
    const auto reveal = [](float x)
    {
        return MCAblEffect{
            .Routine = MCAblRoutineKey::SetRevealed, .Integers = {InnerSphere}, .Reals = {RevealMeters, x, x}};
    };

    const auto place = [](int32_t objective, float x)
    {
        return MCAblEffect{.Routine = MCAblRoutineKey::SetObjectivePos, .Integers = {objective}, .Reals = {x, x, 0.0f}};
    };

    // What the script made in a batch, and what of it goes to the guests.
    const auto sent = [](const std::vector<MCAblEffect>& made, int32_t turns = 1)
    {
        for (int32_t turn = 0; turn < turns; turn++)
        {
            for (const MCAblEffect& effect : made)
            {
                static_cast<void>(MCAblEffects::Make(effect));
            }
        }

        return MCAblEffects::TakeKept();
    };

    // A turn of X3-1's as its script makes it (mcx0301.abl, 3_1mxcr.abi and 3_1mxst.abi), and what of it the guests need.
    std::vector<MCAblEffect> turn = {create(FirstVehicle), create(FirstVehicle + 1)};

    for (int32_t turret = 0; turret < RoadblockTurrets; turret++)
    {
        turn.push_back(active(FirstRoadblockTurret + turret, 0));
    }

    std::vector<MCAblEffect> alarm = turn;
    std::vector<MCAblEffect> eachInTurn;

    for (const auto [first, end] : {std::pair{0, FirstStationTurrets}, std::pair{FirstStationTurrets, Turrets}})
    {
        for (int32_t turret = first; turret < end; turret++)
        {
            turn.push_back(active(FirstTurret + turret, 1));
        }

        for (int32_t turret = first; turret < end; turret++)
        {
            turn.push_back(reveal(Apart * static_cast<float>(turret)));
        }
    }

    for (int32_t turret = 0; turret < Turrets; turret++)
    {
        alarm.push_back(active(FirstTurret + turret, 1));
        eachInTurn.push_back(active(FirstTurret + turret, 1));
        eachInTurn.push_back(reveal(Apart * static_cast<float>(turret)));
    }

    for (int32_t turret = 0; turret < Turrets; turret++)
    {
        alarm.push_back(reveal(Apart * static_cast<float>(turret)));
    }

    const std::vector<MCAblEffect> kept = sent(turn, BatchTurns);
    CHECK(kept == alarm);
    CHECK(MCCoopEffectsMessages(kept).size() <= MostMessages);

    // The next batch says it again; a script that takes the turrets one by one sends as little.
    CHECK(sent(alarm) == alarm);
    CHECK_EQ(sent(eachInTurn, BatchTurns).size(), eachInTurn.size());

    // An objective that follows a unit (1-3's, 2-5's): where it is now, the other's place its own.
    CHECK((sent({place(0, 1.0f), place(1, 5.0f), place(0, 2.0f), place(0, 3.0f)}) ==
           std::vector{place(1, 5.0f), place(0, 3.0f)}));

    // Undone between, or a unit made between that the first found missing: said again, in its order. The ground is
    // shown once, last, whatever came between.
    const MCAblEffect made = create(FirstTurret);
    const std::vector undone = {active(FirstTurret, 1), active(FirstTurret, 0), active(FirstTurret, 1)};
    CHECK(sent(undone) == undone);
    const std::vector groupUndone = {active(FirstTurret, 1), active(Group, 0), active(FirstTurret, 1)};
    CHECK(sent(groupUndone) == groupUndone);
    CHECK((sent({active(FirstTurret, 1), reveal(Apart), made, active(FirstTurret, 1), reveal(Apart)}) ==
           std::vector{active(FirstTurret, 1), made, active(FirstTurret, 1), reveal(Apart)}));

    const MCAblEffect betty{.Routine = MCAblRoutineKey::PlayBetty, .Integers = {5}};
    CHECK((sent({betty, betty}) == std::vector{betty, betty}));
    MCSetMatchFeaturesInForce(0);
    MCGameContext::Current().SetMultiPlayer(nullptr);
}

/// <summary>
/// Port-only (Redux HD; the workspace's SPEC-coop.md, "The script"): an objective's timer the host's script starts
/// carries the host's scenario time it started at, so a guest's game, which has the effect a moment later (more after a
/// resend), counts down to the host's deadline rather than from the effect's arrival. A timer started here counts from
/// now, as before.
/// </summary>
TEST_CASE_ISOLATED("game: an objective's timer from the host counts down to the host's deadline, however late it comes")
{
    constexpr float Seconds = 60.0f;
    constexpr float Late = 3.0f;
    constexpr float Frame = 1.0f / 15.0f;
    constexpr float Within = 0.01f;
    constexpr float MillisecondsASecond = 1000.0f;

    if (!MCTestGame::Available())
    {
        return;
    }

    REQUIRE(MCTestGame::StartMission(1));
    REQUIRE(Scenario()->Objectives.IsValid(0));
    const float started = ScenarioTime;

    while (ScenarioTime < started + Late)
    {
        MCTestGame::RunFrame(Frame);
    }

    REQUIRE(ScenarioTime > started);
    const MCAblEffect hosts{
        .Routine = MCAblRoutineKey::SetObjectiveTimer, .Integers = {0}, .Reals = {Seconds, started}};
    REQUIRE(MCAblEffects::WellFormed(hosts));
    CHECK_EQ(MCAblEffects::Apply(hosts), 0);
    CHECK(std::abs(Scenario()->CheckObjectiveTimer(0) - (Seconds - (ScenarioTime - started))) < Within);
    CHECK_EQ(Scenario()->SetObjectiveTimer(0, Seconds * MillisecondsASecond), 0);
    CHECK(std::abs(Scenario()->CheckObjectiveTimer(0) - Seconds) < Within);
}

/// <summary>
/// Port-only (Redux HD; the workspace's SPEC-coop.md, "In the mission": voice lines are the same on every screen): a
/// pilot's scripted line reaches every game as the host's effect naming its unit, and each game's pilot says it whoever
/// commands it. 1998's radio line from the host plays only on the game whose player commands the pilot, so a guest never
/// heard the host's own pilots' lines. Mission 1-1's first mech stands in for a pilot another player commands.
/// </summary>
TEST_CASE_ISOLATED("game: a pilot's scripted line from the host is said on a game whose player doesn't command it")
{
    constexpr int32_t FirstMech = 0x200;
    constexpr auto Line = static_cast<int32_t>(MCRadioMessageType::MoveBlocked);

    if (!MCTestGame::Available())
    {
        return;
    }

    REQUIRE(MCTestGame::StartMission(1));
    const std::shared_ptr<MCMover> mech = GetMoverFromPartId(FirstMech);
    REQUIRE(mech != nullptr);
    const std::shared_ptr<MCMechWarrior> pilot = mech->GetPilot();
    REQUIRE(pilot != nullptr);
    REQUIRE(pilot->MaySpeak(Line));
    mech->NetPlayerId = -1;
    REQUIRE(pilot->UnderHomeCommand() == 0);
    pilot->LastMessageType = -1;

    // 1998's line: another player's pilot, not heard here.
    pilot->RadioMessage(Line, 0);
    CHECK_EQ(pilot->LastMessageType, -1);

    // The host's effect: said here.
    const MCAblEffect line{.Routine = MCAblRoutineKey::PlaySpeech, .Integers = {FirstMech, Line}};
    REQUIRE(MCAblEffects::WellFormed(line));
    CHECK_EQ(MCAblEffects::Apply(line), 0);
    CHECK_EQ(pilot->LastMessageType, Line);
    CHECK_EQ(pilot->LastMessageTime, ScenarioTime);
}

namespace
{
    /// <summary>
    /// How far from a withdrawing unit, in world units, the withdrawal tests put the players' units beside it.
    /// </summary>
    constexpr float WithdrawBeside = 300.0f;

    /// <summary>The loaded mission's first unit of the Clans' team, there and not disabled; none if it has none.</summary>
    std::shared_ptr<MCMover> FirstClanUnit()
    {
        for (const std::shared_ptr<MCMover>& mover : ClanTeam()->GetRoster())
        {
            if (mover->IsDisabled() == 0 && mover->GetPilot() != nullptr)
            {
                return mover;
            }
        }

        return nullptr;
    }

    /// <summary>Puts every one of <paramref name="players"/> at <paramref name="place"/>.</summary>
    void PutUnits(std::span<const std::shared_ptr<MCMover>> players, MCVector3D place)
    {
        for (const std::shared_ptr<MCMover>& player : players)
        {
            MCVector3D at = place;
            player->SetPosition(at);
        }
    }
}

/// <summary>
/// A withdrawal counts by the mission's exits, whatever any player's view shows (OB-294; co-op's: the workspace's
/// SPEC-coop.md, "The script"): single player's and a co-op host's withdrawing unit leaves at its way out, where its
/// route from the enemy ends, on the screen or off; a match's, as 1998's, once off this game's screen, wherever it is.
/// Mission 1-1's first Clan unit stands in, the players' units put beside it and then far off.
/// </summary>
TEST_CASE_ISOLATED("game: a withdrawing unit leaves at its way out, whatever the screen shows, but in a match")
{
    /// <summary>How much farther than the route's range the players' units are put off.</summary>
    constexpr float PastRange = 1.2f;

    if (!MCTestGame::Available())
    {
        return;
    }

    REQUIRE(MCTestGame::StartMission(1));
    const std::shared_ptr<MCMover> unit = FirstClanUnit();
    REQUIRE(unit != nullptr);
    const std::vector<std::shared_ptr<MCMover>> players = InnerSphereTeam()->GetRoster();
    REQUIRE(!players.empty());
    const std::shared_ptr<MCMechWarrior> pilot = unit->GetPilot();
    const MCVector3D start = unit->GetPosition();
    const auto putPlayers = [&players](MCVector3D place) { PutUnits(players, place); };
    unit->Withdrawing = true;

    // Beside it, on a side that leaves it open ground to flee across: not at its way out.
    bool cornered = true;

    for (const MCVector3D side : {MCVector3D(WithdrawBeside, 0.0f, 0.0f), MCVector3D(-WithdrawBeside, 0.0f, 0.0f),
                                  MCVector3D(0.0f, WithdrawBeside, 0.0f), MCVector3D(0.0f, -WithdrawBeside, 0.0f)})
    {
        putPlayers(start + side);

        if (pilot->AtWithdrawExit() == MCWithdrawExit::None)
        {
            cornered = false;
            break;
        }
    }

    REQUIRE(!cornered);

    // A match's: this game's screen alone decides.
    MCGameContext::Current().SetMultiPlayer(std::make_shared<MCMultiPlayer>());
    CHECK(unit->WithdrawalEnds(0));
    CHECK(!unit->WithdrawalEnds(1));
    MCGameContext::Current().SetMultiPlayer(nullptr);

    // Single player's and a co-op host's: not off the screen while the enemy is beside it.
    for (const uint32_t rules : {uint32_t{0}, MCMatchFeature::Coop})
    {
        MCSetMatchFeaturesInForce(rules);
        CHECK(!unit->WithdrawalEnds(0));
        CHECK(!unit->WithdrawalEnds(1));
    }

    // Far off, past the route's range: at its way out, on the screen too.
    const float halfSide = WorldUnitsMapSide * 0.5f;
    const float farOff = MCMechWarrior::WithdrawRange * PastRange / MetersPerWorldUnit;
    putPlayers(start + MCVector3D(start.X + farOff <= halfSide ? farOff : -farOff, 0.0f, 0.0f));
    MCVector3D farPlace = players.front()->GetPosition();
    REQUIRE(unit->DistanceFrom(farPlace) > MCMechWarrior::WithdrawRange);

    for (const uint32_t rules : {MCMatchFeature::Coop, uint32_t{0}})
    {
        MCSetMatchFeaturesInForce(rules);
        CHECK(unit->WithdrawalEnds(0));
        CHECK(unit->WithdrawalEnds(1));
    }
}

/// <summary>
/// Port-only (Redux HD; SPEC-coop.md, "The script"): a co-op guest's unit leaves with the host's, which the host's resend
/// gives with its pilot withdrawn: taken off as a withdrawal (not updated, drawn or lost), once.
/// </summary>
TEST_CASE_ISOLATED("game: a co-op guest's unit withdraws when the host's resend has its pilot withdrawn")
{
    constexpr float Frame = 1.0f / 15.0f;

    if (!MCTestGame::Available())
    {
        return;
    }

    REQUIRE(MCTestGame::StartMission(1));
    const std::shared_ptr<MCMover> unit = FirstClanUnit();
    REQUIRE(unit != nullptr);
    const std::shared_ptr<MCMechWarrior> pilot = unit->GetPilot();
    MCCoopUnitState state = MCCoopStateOf(*unit, 0);
    REQUIRE(state.PilotStatus != MCMechWarrior::WithdrawnStatus);
    REQUIRE(MCCoopSetState(*unit, state));
    CHECK(!unit->Withdrawing);

    state.PilotStatus = MCMechWarrior::WithdrawnStatus;
    REQUIRE(MCCoopSetState(*unit, state));
    CHECK(unit->Withdrawing);
    CHECK_EQ(pilot->Status, MCMechWarrior::WithdrawnStatus);
    CHECK_EQ(unit->IsDestroyed(), 0);
    MCTestGame::RunFrame(Frame);
    CHECK_EQ(unit->CollisionsOn, 0);
    CHECK(MCCoopSetState(*unit, state));
    CHECK_EQ(unit->IsDestroyed(), 0);
    CHECK_EQ(pilot->Status, MCMechWarrior::WithdrawnStatus);
}

/// <summary>
/// Port-only (Redux HD; the workspace's SPEC-coop.md, "The script": a retreating unit never vanishes in front of a
/// player's): a co-op host's withdrawing unit cornered at its way out, the map's edge just ahead and the players' units
/// within its route's range, stays while the players see it, and leaves once they don't, on its screen or off. It once
/// left at once, a player's unit beside it. Mission 1-1's first Clan unit stands in, put a tile in from the map's east
/// edge, the players' units inland of it: beside it in sight, then off where their sight doesn't reach it.
/// </summary>
TEST_CASE_ISOLATED("game: a co-op host's cornered withdrawing unit stays while a player sees it, and leaves unseen")
{
    /// <summary>How far, in meters, the players' units stand off out of sight: within the route's range.</summary>
    constexpr float OutOfSight = MCMechWarrior::WithdrawRange * 0.6f;
    /// <summary>The look a unit's sight marks (MCTerrain::MarkSeen's only one): all round.</summary>
    constexpr float AllRound = 360.0f;

    if (!MCTestGame::Available())
    {
        return;
    }

    REQUIRE(MCTestGame::StartMission(1));
    const std::shared_ptr<MCMover> unit = FirstClanUnit();
    REQUIRE(unit != nullptr);
    const std::vector<std::shared_ptr<MCMover>> players = InnerSphereTeam()->GetRoster();
    REQUIRE(!players.empty());
    const std::shared_ptr<MCMechWarrior> pilot = unit->GetPilot();
    MCSetMatchFeaturesInForce(MCMatchFeature::Coop);

    // A tile in from the east edge: the map's last column (columns run with X) less one. It withdraws from there on: put
    // there withdrawing, past the ground a unit may stand on, it would have left (MCMover::SetPosition).
    const float tileSide = 1.0f / MCTerrain::OneOvermetersPerVertex;
    MCVector3D cornerPlace = unit->GetPosition();
    cornerPlace.X += static_cast<float>(GameMap().Width - 2 - MCScenarioMap::TileColumnOf(cornerPlace)) * tileSide;
    unit->SetPosition(cornerPlace);
    unit->Withdrawing = true;
    MCByteFlag* const sight = Terrain()->SideVisibleBits(InnerSphereTeam()->Alignment);
    REQUIRE(sight != nullptr);
    // The players' units at a place, their side's sight what they see from there alone, as each unit marks it.
    const auto putPlayers = [&players, sight](MCVector3D place)
    {
        PutUnits(players, place);
        sight->ResetAll(false);
        Terrain()->MarkSeen(place, MCVector3D(), AllRound, Scenario()->MaxVisualRange,
                            MCTerrain::SeenBy(InnerSphereTeam()->Alignment));
        PotentialContactManager().UpdateStatus();
    };

    // Beside it, inland: cornered, and in their sight.
    putPlayers(cornerPlace - MCVector3D(WithdrawBeside, 0.0f, 0.0f));
    REQUIRE(pilot->AtWithdrawExit() == MCWithdrawExit::Cornered);
    CHECK(unit->SeenByPlayers());
    CHECK(!unit->WithdrawalEnds(0));
    CHECK(!unit->WithdrawalEnds(1));

    // Off inland past their sight, within the route's range: still cornered, unseen, so it leaves.
    putPlayers(cornerPlace - MCVector3D(OutOfSight / MetersPerWorldUnit, 0.0f, 0.0f));
    REQUIRE(pilot->AtWithdrawExit() == MCWithdrawExit::Cornered);
    CHECK(!unit->SeenByPlayers());
    CHECK(unit->WithdrawalEnds(0));
    CHECK(unit->WithdrawalEnds(1));

    // In their sight again (their sight reaching it from beside it): it stays.
    putPlayers(cornerPlace - MCVector3D(WithdrawBeside, 0.0f, 0.0f));
    CHECK(!unit->WithdrawalEnds(1));
    MCSetMatchFeaturesInForce(0);
}

/// <summary>
/// Port-only (Redux HD; SPEC-coop.md, "The script"): a co-op host's withdrawing unit between two of the players' units
/// exactly opposite, as far each side, has nowhere to flee (their pulls cancel out): cornered, not clear of the fight.
/// It once counted as clear, and left in front of them. Mission 1-1's first Clan unit stands in, put on whole world
/// units so the two sides' pulls cancel exactly, the players' other units past the route's range.
/// </summary>
TEST_CASE_ISOLATED(
    "game: a co-op host's withdrawing unit between two enemies whose pulls cancel is cornered, not clear")
{
    /// <summary>How much farther than the route's range the players' other units are put off.</summary>
    constexpr float PastRange = 1.2f;

    if (!MCTestGame::Available())
    {
        return;
    }

    REQUIRE(MCTestGame::StartMission(1));
    const std::shared_ptr<MCMover> unit = FirstClanUnit();
    REQUIRE(unit != nullptr);
    const std::vector<std::shared_ptr<MCMover>> players = InnerSphereTeam()->GetRoster();
    REQUIRE(players.size() >= 2);
    const std::shared_ptr<MCMechWarrior> pilot = unit->GetPilot();
    unit->Withdrawing = true;

    // On whole world units, so its offsets from the two are exact and opposite.
    MCVector3D place = unit->GetPosition();
    place = MCVector3D(std::round(place.X), std::round(place.Y), std::round(place.Z));
    unit->SetPosition(place);
    const float halfSide = WorldUnitsMapSide * 0.5f;
    const float farOff = MCMechWarrior::WithdrawRange * PastRange / MetersPerWorldUnit;
    PutUnits(players, place + MCVector3D(place.X + farOff <= halfSide ? farOff : -farOff, 0.0f, 0.0f));
    MCVector3D farPlace = players.back()->GetPosition();
    REQUIRE(unit->DistanceFrom(farPlace) > MCMechWarrior::WithdrawRange);
    PutUnits(std::span(players).first(1), place + MCVector3D(WithdrawBeside, 0.0f, 0.0f));
    PutUnits(std::span(players).subspan(1, 1), place - MCVector3D(WithdrawBeside, 0.0f, 0.0f));
    const MCVector3D away = pilot->CalcEscapeVector(MCMechWarrior::WithdrawRange);
    REQUIRE(away.X == 0.0f);
    REQUIRE(away.Y == 0.0f);
    REQUIRE(away.Z == 0.0f);

    CHECK(pilot->AtWithdrawExit() == MCWithdrawExit::Cornered);
}

TEST_CASE("co-op: a mission's messages name it in their header, its type and flags kept")
{
    const uint16_t effects = GuaranteedHeader(MCMPMessageType::CoopEffects);

    for (uint16_t mission = 0; mission <= MCCoopMissionBits; mission++)
    {
        const uint16_t tagged = MCCoopTagged(effects, mission);
        CHECK_EQ(MCCoopMissionOf(tagged), mission);
        CHECK_EQ(tagged & FIMSG_TYPE_MASK, static_cast<uint16_t>(MCMPMessageType::CoopEffects));
        CHECK_EQ(tagged & FIMSG_GUARANTEED, FIMSG_GUARANTEED);
        // Tagged again, it names the new mission alone.
        CHECK_EQ(MCCoopTagged(tagged, 0), effects);
    }

    // Counted round: the mission after the last a header holds is the first.
    CHECK_EQ(MCCoopMissionOf(MCCoopTagged(effects, MCCoopMissionBits + 1)), 0);
    CHECK(MCCoopInMission(MCMPMessageType::CoopEffects));
    CHECK(MCCoopInMission(MCMPMessageType::CoopDigest));
    CHECK(MCCoopInMission(MCMPMessageType::MoverUpdate));
    CHECK(MCCoopInMission(MCMPMessageType::PlayerOrder));
    CHECK(MCCoopInMission(MCMPMessageType::EndScenario));
    // Port-only (SPEC-coop.md, "Pause, ending early and marks"): a pause or a mark from a mission before is dropped.
    CHECK(MCCoopInMission(MCMPMessageType::CoopPause));
    CHECK(MCCoopInMission(MCMPMessageType::CoopMark));
    // Port-only (the 0.8.6 trial's review): so are the host's results of a mission before.
    CHECK(MCCoopInMission(MCMPMessageType::CoopResults));
    CHECK(!MCCoopInMission(MCMPMessageType::StartScenario));
    CHECK(!MCCoopInMission(MCMPMessageType::Chat));
    CHECK(!MCCoopInMission(MCMPMessageType::PlayerCheckIn));
}

namespace
{
    /// <summary>A unit's state as a mech's would be (8 body locations, 11 armor), told apart by <paramref name="n"/>.</summary>
    MCCoopUnitState MechState(uint16_t n)
    {
        constexpr size_t BodyLocations = 8;
        constexpr size_t ArmorLocations = 11;
        MCCoopUnitState state{.Index = n,
                              .Status = static_cast<MCCoopStatus>(n % 4),
                              .Exists = 1,
                              .Awake = static_cast<uint8_t>(n % 2),
                              .Alignment = n % 3,
                              .PilotStatus = n % 5,
                              .PilotWounds = static_cast<float>(n % 7) * 0.5f};

        for (size_t i = 0; i < BodyLocations; i++)
        {
            state.DamageStates.push_back(static_cast<uint8_t>((n + i) % 3));
            state.Internal.push_back(static_cast<float>(n + i) * 0.25f);
        }

        for (size_t i = 0; i < ArmorLocations; i++)
        {
            state.Armor.push_back(static_cast<float>(n * 2 + i) * 0.25f);
        }

        return state;
    }

    /// <summary>A train car's state for the messages' test: its two locations and its place, from <paramref name="n"/>.</summary>
    MCCoopUnitState CarState(uint16_t n)
    {
        MCCoopUnitState state{.Index = n,
                              .Status = n % 2 != 0 ? MCCoopStatus::Destroyed : MCCoopStatus::Running,
                              .Exists = 1,
                              .Awake = 1,
                              .Alignment = 1,
                              .DamageStates = {static_cast<uint8_t>(n % 4), 0},
                              .Internal = {static_cast<float>(n) * 0.25f, static_cast<float>(n) * 0.5f}};

        for (size_t i = 0; i < MCCoopMaxPlace; i++)
        {
            state.Place.push_back(static_cast<float>(n * 3 + i) * 0.5f);
        }

        return state;
    }
}

TEST_CASE("co-op: the digest, drift and resend messages carry what they say, and a malformed one is refused")
{
    // Enough units for each kind to take more than one message; every tenth a train car.
    constexpr uint16_t Units = 300;
    constexpr uint16_t CarEvery = 10;
    constexpr uint64_t Objectives = 0x0123456789abcdefull;
    std::vector<uint32_t> digests;
    std::vector<MCCoopUnitState> states;
    MCCoopDriftReport report{.Objectives = true};

    for (uint16_t i = 0; i < Units; i++)
    {
        states.push_back(i % CarEvery == 0 ? CarState(i) : MechState(i));
        digests.push_back(MCCoopUnitDigest(states.back()));
        report.Units.push_back(i);
    }

    // A unit's digest is its state's, wherever it is in the roster, and any change shows.
    MCCoopUnitState moved = states[1];
    moved.Index = 7;
    CHECK_EQ(MCCoopUnitDigest(moved), digests[1]);
    MCCoopUnitState hit = states[1];
    hit.Armor[3] -= 0.25f;
    CHECK(MCCoopUnitDigest(hit) != digests[1]);
    MCCoopUnitState turned = states[1];
    turned.Alignment++;
    CHECK(MCCoopUnitDigest(turned) != digests[1]);
    MCCoopUnitState wounded = states[1];
    wounded.PilotWounds += 1.0f;
    CHECK(MCCoopUnitDigest(wounded) != digests[1]);
    // A train car's place isn't digested (a guest's train runs a moment apart); its flags and damage are.
    MCCoopUnitState rolled = states[CarEvery];
    rolled.Place[static_cast<size_t>(MCCoopPlace::Y)] += 1.0f;
    CHECK_EQ(MCCoopUnitDigest(rolled), digests[CarEvery]);
    MCCoopUnitState derailed = states[CarEvery];
    derailed.DamageStates.front() ^= MCCoopCarDerailed;
    CHECK(MCCoopUnitDigest(derailed) != digests[CarEvery]);
    const std::array<uint32_t, 2> statuses{1, 0};
    const std::array<uint32_t, 2> kinds{1, 1};
    const std::array<uint32_t, 2> met{1, 1};
    CHECK(MCCoopObjectivesDigest(statuses, kinds) != MCCoopObjectivesDigest(met, kinds));

    const std::vector<std::vector<uint8_t>> digestMessages = MCCoopDigestMessages(Objectives, digests);
    REQUIRE(digestMessages.size() >= 2);
    std::vector<uint32_t> digestsRead;

    for (const std::vector<uint8_t>& message : digestMessages)
    {
        CHECK(message.size() <= MCMultiPlayer::MaxWireMessage);
        CHECK_EQ(LinkupHeaderOf(message), PlainHeader(MCMPMessageType::CoopDigest));
        const std::optional<MCCoopDigest> read = MCReadCoopDigest(message);
        REQUIRE(read.has_value());
        CHECK_EQ(read->Objectives, Objectives);
        CHECK_EQ(read->First, digestsRead.size());
        digestsRead.insert(digestsRead.end(), read->Units.begin(), read->Units.end());
    }

    CHECK(digestsRead == digests);
    // No units: one message, the objectives' alone.
    REQUIRE_EQ(MCCoopDigestMessages(Objectives, {}).size(), 1);
    CHECK(MCReadCoopDigest(MCCoopDigestMessages(Objectives, {}).front())->Units.empty());

    const std::vector<std::vector<uint8_t>> driftMessages = MCCoopDriftMessages(report);
    REQUIRE(driftMessages.size() >= 2);
    MCCoopDriftReport reportRead;

    for (const std::vector<uint8_t>& message : driftMessages)
    {
        CHECK(message.size() <= MCMultiPlayer::MaxWireMessage);
        CHECK_EQ(LinkupHeaderOf(message), GuaranteedHeader(MCMPMessageType::CoopDrift));
        const std::optional<MCCoopDriftReport> read = MCReadCoopDrift(message);
        REQUIRE(read.has_value());
        // The objectives ride the first message alone.
        CHECK_EQ(read->Objectives, &message == &driftMessages.front());
        reportRead.Objectives = reportRead.Objectives || read->Objectives;
        reportRead.Units.insert(reportRead.Units.end(), read->Units.begin(), read->Units.end());
    }

    CHECK(reportRead == report);

    const std::vector<std::vector<uint8_t>> unitMessages = MCCoopUnitMessages(states);
    REQUIRE(unitMessages.size() >= 2);
    std::vector<MCCoopUnitState> statesRead;

    for (const std::vector<uint8_t>& message : unitMessages)
    {
        CHECK(message.size() <= MCMultiPlayer::MaxWireMessage);
        CHECK_EQ(LinkupHeaderOf(message), GuaranteedHeader(MCMPMessageType::CoopUnits));
        const std::optional<std::vector<MCCoopUnitState>> read = MCReadCoopUnits(message);
        REQUIRE(read.has_value());
        statesRead.insert(statesRead.end(), read->begin(), read->end());
    }

    CHECK(statesRead == states);

    // Each kind cut short, or with a byte past what it counts: refused.
    for (const std::vector<uint8_t>* message : {&digestMessages.front(), &driftMessages.front(), &unitMessages.front()})
    {
        const std::span<const uint8_t> whole(*message);
        std::vector<uint8_t> padded = *message;
        padded.push_back(0);
        const auto type = static_cast<MCMPMessageType>(LinkupHeaderOf(whole) & FIMSG_TYPE_MASK);
        const auto readable = [type](std::span<const uint8_t> bytes)
        {
            switch (type)
            {
                case MCMPMessageType::CoopDigest:
                    return MCReadCoopDigest(bytes).has_value();
                case MCMPMessageType::CoopDrift:
                    return MCReadCoopDrift(bytes).has_value();
                default:
                    return MCReadCoopUnits(bytes).has_value();
            }
        };

        CHECK(readable(whole));
        CHECK(!readable(whole.first(whole.size() - 1)));
        CHECK(!readable(padded));
        CHECK(!readable(whole.first(sizeof(MCFIMessageHeader))));
    }

    // A unit's state (a mech's) with a status past the last, more locations than a unit has, or armor that isn't a
    // number.
    const std::vector<uint8_t> one = MCCoopUnitMessages(std::span(states).subspan(1, 1)).front();
    const size_t statusAt = sizeof(MCMPCoopUnitsMessage) + sizeof(uint16_t);
    std::vector<uint8_t> badStatus = one;
    badStatus[statusAt] = static_cast<uint8_t>(MCCoopStatus::Destroyed) + 1;
    CHECK(!MCReadCoopUnits(badStatus).has_value());
    // Past the index, status, presence, wakefulness, side and pilot's status: his wounds, then the body's count.
    const size_t woundsAt = statusAt + sizeof(MCCoopStatus) + 2 * sizeof(uint8_t) + 2 * sizeof(int32_t);
    const size_t bodyAt = woundsAt + sizeof(float);
    std::vector<uint8_t> tooMany = one;
    tooMany[bodyAt] = static_cast<uint8_t>(MCCoopMaxLocations + 1);
    CHECK(!MCReadCoopUnits(tooMany).has_value());

    // A pilot's wounds below none, past the most a pilot's file can give him, or not a finite number; the most, taken.
    for (const float wounds : {-1.0f, MCCoopMostWounds + 1.0f, std::numeric_limits<float>::quiet_NaN(),
                               std::numeric_limits<float>::infinity(), MCCoopMostWounds})
    {
        MCTest::Scope entry(std::format("wounds {}", wounds));
        std::vector<uint8_t> hurt = one;
        std::memcpy(hurt.data() + woundsAt, &wounds, sizeof(wounds));
        CHECK_EQ(MCReadCoopUnits(hurt).has_value(), wounds == MCCoopMostWounds);
    }

    std::vector<uint8_t> notANumber = one;
    const float nan = std::numeric_limits<float>::quiet_NaN();
    std::memcpy(notANumber.data() + notANumber.size() - sizeof(float), &nan, sizeof(nan));
    CHECK(!MCReadCoopUnits(notANumber).has_value());
    // A car's (the first unit's) place of more values than a place has, or with a value (each of its position's and
    // speeds', the message's last) that isn't a finite number: past the map's tiles, as a whole tile's, at any.
    const std::vector<uint8_t> car = MCCoopUnitMessages(std::span(states).first(1)).front();
    REQUIRE(MCReadCoopUnits(car).has_value());
    CHECK(MCReadCoopUnits(car)->front() == states.front());
    // After the body's and the armor's counts: the place's.
    const size_t placeAt = bodyAt + 2 * sizeof(uint8_t);
    std::vector<uint8_t> farPlace = car;
    farPlace[placeAt] = static_cast<uint8_t>(MCCoopMaxPlace + 1);
    CHECK(!MCReadCoopUnits(farPlace).has_value());

    for (size_t value = 0; value < MCCoopMaxPlace; value++)
    {
        for (const float notFinite :
             {nan, std::numeric_limits<float>::infinity(), -std::numeric_limits<float>::infinity()})
        {
            MCTest::Scope entry(std::format("place value {}, {}", value, notFinite));
            std::vector<uint8_t> placeNotFinite = car;
            std::memcpy(placeNotFinite.data() + placeNotFinite.size() - (MCCoopMaxPlace - value) * sizeof(float),
                        &notFinite, sizeof(notFinite));
            CHECK(!MCReadCoopUnits(placeNotFinite).has_value());
        }
    }
}

/// <summary>
/// Every routine the two campaigns' 42 missions call (their scripts, the libraries they load and their units' brains, as
/// the scenario compiles them) is sorted in co-op's ledger: a read, an effect sent to the guests, or the host's alone.
/// A mission calling one not sorted couldn't be played in co-op; this lists them.
/// </summary>
TEST_CASE("game: every routine the campaigns' missions' scripts call is sorted in co-op's ledger")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    MCTestGame::OpenFastFiles();
    MCTestContextScope scope;
    std::vector<std::string> missions;

    for (const std::string_view master : CampaignMasters)
    {
        std::ranges::copy(CampaignScenarios(master), std::back_inserter(missions));
    }

    CHECK_EQ(missions.size(), CampaignMissions);
    std::set<MCAblRoutineKey> everyCall;

    for (const std::string& mission : missions)
    {
        MCTest::Scope entry(mission);
        const std::vector<MCAblRoutineKey> called = MCMissionCalls(mission);
        const std::vector<MCAblRoutineKey> unsorted = MCCoopUnsortedRoutines(called);

        if (!unsorted.empty())
        {
            FAIL_CHECK(std::format("not sorted for co-op: {}", MCRoutineNames(unsorted)));
        }

        everyCall.insert(called.begin(), called.end());
    }

    // Each campaign mission's script sets its objectives and reads its timers.
    CHECK(everyCall.contains(MCAblRoutineKey::SetObjectiveStatus));
    CHECK(everyCall.contains(MCAblRoutineKey::CheckTimer));
    std::cout << std::format("  {} missions, {} routines called\n", missions.size(), everyCall.size());
}

/// <summary>
/// Port-only (Redux HD; the workspace's SPEC-coop.md, "The mission's start file"): a co-op mission's units under the
/// match's commanders, the mission's numbers for them both ways. The mission's enemy is the Clans' computer commander's,
/// its allies the Inner Sphere's, its player the host's; the guests' commanders are numbers no mission has, so every
/// number comes back to the same unit. Outside co-op nothing changes.
/// </summary>
TEST_CASE("co-op: a mission's unit numbers name its units under co-op's commanders, both ways")
{
    // Mission 1-1's Uller, its enemy's first unit (commander 1's group 0), is the Clans' computer commander's (7).
    constexpr int32_t Uller = 0x380;
    CHECK_EQ(MCCoopIds::GamePart(Uller), 0xc80);
    CHECK_EQ(MCCoopIds::MissionPart(0xc80), Uller);
    CHECK_EQ(MCCoopIds::GameCommander(1), MCForces::ComputerCommander(MCForces::ClanId));
    CHECK_EQ(MCCoopIds::GameCommander(2), MCForces::ComputerCommander(MCForces::InnerSphereId));
    CHECK_EQ(MCCoopIds::GameCommander(0), 0);
    // The player's units and every number past the movers' (a building's, a group's, the script's own -1) as they are.
    CHECK_EQ(MCCoopIds::GamePart(0x200), 0x200);
    CHECK_EQ(MCCoopIds::GamePart(-1), -1);
    CHECK_EQ(MCCoopIds::GamePart(500), 500);
    CHECK_EQ(MCCoopIds::GamePart(0x1008), 0x1008);

    // Every unit number and commander comes back to itself.
    for (int32_t partId = MCMover::FirstPartId; partId < MCMover::EndPartId; partId++)
    {
        CHECK_EQ(MCCoopIds::MissionPart(MCCoopIds::GamePart(partId)), partId);
    }

    for (int32_t commander = 0; commander < MCCoopIds::Commanders; commander++)
    {
        CHECK_EQ(MCCoopIds::MissionCommander(MCCoopIds::GameCommander(commander)), commander);
    }

    // A guest's units (commanders 1 and 2) are no mission unit's: the mission's numbers past its own commanders.
    CHECK_EQ(MCCoopIds::MissionCommander(1), 3);
    CHECK_EQ(MCCoopIds::MissionCommander(2), 4);

    // In a room left to a guest, the mission's player is its new host's commander; the mission's others are as before.
    for (int32_t host = 0; host < MCForces::MaxPlayerCommanders; host++)
    {
        MCTest::Scope hosting(std::format("commander {} the host's", host));
        CHECK_EQ(MCCoopIds::GameCommander(0, host), host);
        CHECK_EQ(MCCoopIds::GameCommander(1, host), MCCoopIds::GameCommander(1, 0));
        CHECK_EQ(MCCoopIds::GameCommander(2, host), MCCoopIds::GameCommander(2, 0));

        for (int32_t commander = 0; commander < MCCoopIds::Commanders; commander++)
        {
            CHECK_EQ(MCCoopIds::MissionCommander(MCCoopIds::GameCommander(commander, host), host), commander);
        }
    }

    constexpr int32_t SecondCommandersFirst = 0x380;
    CHECK_EQ(MCCoopIds::GamePart(MCMover::FirstPartId, 1), SecondCommandersFirst);
    CHECK_EQ(MCCoopIds::MissionPart(SecondCommandersFirst, 1), MCMover::FirstPartId);

    // Outside co-op, a script's numbers are the game's.
    MCSetMatchFeaturesInForce(0);
    CHECK_EQ(MCCoopIds::FromScript(Uller), Uller);
    CHECK_EQ(MCCoopIds::ToScript(0xc80), 0xc80);
    MCSetMatchFeaturesInForce(MCMatchFeature::Coop);
    CHECK_EQ(MCCoopIds::FromScript(Uller), 0xc80);
    CHECK_EQ(MCCoopIds::CommanderToScript(7), 1);
    MCSetMatchFeaturesInForce(0);
}

/// <summary>
/// Port-only (Redux HD; the workspace's SPEC-coop.md, "The mission's start file"): a co-op lance past a mission's drop
/// zones drops beside one, a step further out each time the lances go round the zones again: on a one-zone mission the
/// third player's lance beside the second's, never on it; with two zones the third beside the first. Each moves across
/// toward the map's middle by the places' width and a place's spacing, its places the zone's own.
/// </summary>
TEST_CASE("co-op drop: lances past a mission's zones drop beside them, a step further each time round")
{
    // 1998's spacing of drop places (MCCoopBesideZone's): four places 71 apart, 213 across, so a step is 284.
    constexpr float Spacing = 71.0f;
    constexpr float Step = 284.0f;
    const MCLogistics::DropZonePosition left{.X = -1000.0f, .Y = 500.0f};
    const MCLogistics::DropZonePosition right{.X = 1500.0f, .Y = -300.0f};
    std::array<MCLogistics::DeploySlotInfo, MCLogistics::LanceSlots> places{};

    for (size_t place = 0; place < places.size(); place++)
    {
        places[place] = {.OffsetX = (static_cast<float>(place) - 1.0f) * Spacing,
                         .OffsetY = static_cast<float>(place),
                         .Rotation = 90.0f};
    }

    std::array<MCLogistics::DropZonePosition, MCLogistics::MaxDropZones> zones{};
    std::array<std::array<MCLogistics::DeploySlotInfo, MCLogistics::LanceSlots>, MCLogistics::MaxDropZones>
        placements{};
    const auto lancesBeside = [&](size_t count)
    {
        zones.fill({});
        placements.fill({});
        zones[0] = left;
        zones[1] = right;
        placements[0] = places;
        placements[1] = places;
        MCCoopLancesBeside(zones, placements, count);
    };

    // One zone: the second lance a step beside it, the third two.
    lancesBeside(1);
    CHECK_EQ(zones[0].X, left.X);
    CHECK_EQ(zones[1].X, left.X + Step);
    CHECK_EQ(zones[2].X, left.X + 2.0f * Step);
    CHECK_EQ(zones[1].Y, left.Y);
    CHECK_EQ(zones[2].Y, left.Y);
    CHECK_EQ(placements[1][3].OffsetX, places[3].OffsetX);
    CHECK_EQ(placements[2][2].OffsetY, places[2].OffsetY);
    CHECK_EQ(placements[2][0].Rotation, places[0].Rotation);

    // Two zones: the third lance a step beside the first; the second the mission's own.
    lancesBeside(2);
    CHECK_EQ(zones[1].X, right.X);
    CHECK_EQ(zones[2].X, left.X + Step);

    // A zone on the map's right half: toward the middle is left.
    CHECK_EQ(MCCoopBesideZone(right, places, 1).Zone.X, right.X - Step);

    // As many zones as lances: none moved.
    lancesBeside(3);
    CHECK_EQ(zones[2].X, 0.0f);
}

/// <summary>
/// Port-only (Redux HD; the workspace's SPEC-coop.md, "The mission's start file"): a co-op player's places past those
/// the mission's drop zone gives stand beside them, none on another (Prometheus's third mission gives two; red before:
/// the rest all at the zone's own spot, on the first).
/// </summary>
TEST_CASE("co-op: a drop zone that gives fewer places than a lance has the rest beside them")
{
    using MCPlaces = std::array<MCLogistics::DeploySlotInfo, MCLogistics::LanceSlots>;
    constexpr float Spacing = 71.0f;
    const MCLogistics::DropZonePosition left{.X = -1000.0f, .Y = 500.0f};
    const MCLogistics::DropZonePosition right{.X = 1500.0f, .Y = -300.0f};
    const MCPlaces whole{{{.OffsetX = 0.0f, .OffsetY = 0.0f, .Rotation = 90.0f},
                          {.OffsetX = 0.0f, .OffsetY = -100.0f, .Rotation = 45.0f},
                          {.OffsetX = 100.0f, .OffsetY = 0.0f},
                          {.OffsetX = 100.0f, .OffsetY = -100.0f}}};
    const auto filled = [&whole](const MCLogistics::DropZonePosition& zone, size_t given)
    {
        MCPlaces places{};
        std::ranges::copy(std::span(whole).first(given), places.begin());
        MCCoopFillPlaces(zone, places, given);
        return places;
    };

    const MCPlaces two = filled(left, 2);
    CHECK_EQ(two[1].OffsetY, whole[1].OffsetY);
    CHECK_EQ(two[2].OffsetX, Spacing);
    CHECK_EQ(two[2].OffsetY, 0.0f);
    CHECK_EQ(two[3].OffsetX, Spacing);
    CHECK_EQ(two[3].OffsetY, whole[1].OffsetY);
    CHECK_EQ(two[3].Rotation, whole[1].Rotation);
    // Toward the map's middle.
    CHECK_EQ(filled(right, 2)[2].OffsetX, -Spacing);

    const MCPlaces three = filled(left, 3);
    CHECK_EQ(three[2].OffsetX, whole[2].OffsetX);
    CHECK_EQ(three[3].OffsetX, whole[2].OffsetX + Spacing);
    CHECK_EQ(three[3].OffsetY, 0.0f);

    // A whole lance's as they are, and none made of nothing.
    CHECK_EQ(filled(left, 4)[3].OffsetX, whole[3].OffsetX);
    CHECK_EQ(filled(left, 0)[3].OffsetX, 0.0f);
}

/// <summary>
/// Port-only (Redux HD; the workspace's SPEC-coop.md, "The mission's start file"): the spot a co-op unit placed off open
/// ground starts at (MCNearestSpot): the place itself when it fits, else the first that does on rings 5 m apart, none
/// past the reach.
/// </summary>
TEST_CASE("co-op drop: a place off open ground moves to the nearest spot that fits, none past the reach")
{
    constexpr float Within = 0.01f;
    constexpr float OpenFromMeters = 12.0f;
    constexpr float FoundAtMeters = 15.0f;
    constexpr float ReachMeters = 100.0f;
    constexpr float ShortReachMeters = 10.0f;
    const MCVector3D point(100.0f, 200.0f, 0.0f);
    const auto open = [&](const MCVector3D& spot) { return spot.X - point.X >= OpenFromMeters * WorldUnitsPerMeter; };

    const std::optional<MCVector3D> itself = MCNearestSpot(point, ReachMeters, [](const MCVector3D&) { return true; });
    REQUIRE(itself.has_value());
    CHECK_EQ(itself->X, point.X);
    CHECK_EQ(itself->Y, point.Y);

    // Open ground 12 m east: the 15 m ring's east spot, the 10 m ring's all short of it.
    const std::optional<MCVector3D> moved = MCNearestSpot(point, ReachMeters, open);
    REQUIRE(moved.has_value());
    CHECK(std::abs(moved->X - (point.X + FoundAtMeters * WorldUnitsPerMeter)) < Within);
    CHECK(std::abs(moved->Y - point.Y) < Within);
    CHECK(!MCNearestSpot(point, ShortReachMeters, open).has_value());
}

/// <summary>
/// Port-only (Redux HD; the workspace's SPEC-coop.md, "The mission's start file"): a co-op unit placed off open ground
/// keeps its distance from every other player's unit (MCCoopOpenSpot), a later part already on open ground too: the
/// first unit on a cliff, the second 71 units east on the only open ground, within 20 units of it. The first finds no
/// spot that far from the second and stays.
/// </summary>
TEST_CASE("co-op drop: a unit moved off a cliff keeps apart from a later unit already on open ground")
{
    constexpr float ApartMeters = 10.0f;
    constexpr float ReachMeters = 100.0f;
    constexpr float SecondEastOf = 71.0f;
    constexpr float OpenWithin = 20.0f;
    const float apart = ApartMeters * WorldUnitsPerMeter;
    const MCVector3D first(100.0f, 200.0f, 0.0f);
    const MCVector3D second(first.X + SecondEastOf, first.Y, 0.0f);
    const std::array<MCVector3D, 2> units{first, second};
    const auto open = [&](const MCVector3D& spot)
    { return std::hypot(spot.X - second.X, spot.Y - second.Y) <= OpenWithin; };

    REQUIRE(!open(first));
    REQUIRE(open(second));
    REQUIRE(apart > OpenWithin);

    const std::optional<MCVector3D> spot = MCCoopOpenSpot(units, 0, ReachMeters, apart, open);
    const MCVector3D starts = spot.value_or(first);
    CHECK(std::hypot(starts.X - second.X, starts.Y - second.Y) >= apart);
    CHECK(!spot.has_value());

    // Open ground wide enough: it starts on it, apart from the second.
    const auto wide = [&](const MCVector3D& place) { return place.X - first.X >= SecondEastOf - 2.0f * apart; };
    const std::optional<MCVector3D> found = MCCoopOpenSpot(units, 0, ReachMeters, apart, wide);
    REQUIRE(found.has_value());
    CHECK(wide(*found));
    CHECK(std::hypot(found->X - second.X, found->Y - second.Y) >= apart);
}

/// <summary>
/// Port-only (Redux HD; the workspace's SPEC-coop.md, "The mission's start file"): a co-op lance beside a zone moves
/// whole (MCNearestGroupMove): not at all when each unit fits where it is, else by the nearest move on MCNearestSpot's
/// rings at which every unit fits, a unit already on open ground moving with its lance; none past the reach.
/// </summary>
TEST_CASE(
    "co-op drop: a lance off open ground moves whole to the nearest spot where every unit fits, none past the reach")
{
    constexpr float Within = 0.01f;
    constexpr float ApartMeters = 20.0f;
    constexpr float OpenNorthOfMeters = 12.0f;
    constexpr float OpenEastOfMeters = 35.0f;
    // The 15 m ring's first spot 12 m north: its fifth, 60 degrees round (13 m north).
    constexpr float FoundAtMeters = 15.0f;
    constexpr float FoundTurn = std::numbers::pi_v<float> / 3.0f;
    constexpr float ReachMeters = 100.0f;
    constexpr float ShortReachMeters = 10.0f;
    const float apart = ApartMeters * WorldUnitsPerMeter;
    const MCVector3D first(100.0f, 200.0f, 0.0f);
    const std::array<MCVector3D, 3> lance{first, MCVector3D(first.X + apart, first.Y, 0.0f),
                                          MCVector3D(first.X + 2.0f * apart, first.Y, 0.0f)};
    // Open ground past a wall 12 m north, and all of it from 35 m east: the lance's last unit is on it.
    const auto open = [&](const MCVector3D& spot)
    {
        return spot.Y - first.Y >= OpenNorthOfMeters * WorldUnitsPerMeter ||
               spot.X - first.X >= OpenEastOfMeters * WorldUnitsPerMeter;
    };

    const auto isNone = [](const std::optional<MCVector3D>& move)
    { return move.has_value() && move->X == 0.0f && move->Y == 0.0f; };

    CHECK(isNone(MCNearestGroupMove(lance, ReachMeters, [](const MCVector3D&) { return true; })));
    CHECK(isNone(MCNearestGroupMove({}, ReachMeters, open)));
    CHECK(open(lance[2]));

    const std::optional<MCVector3D> move = MCNearestGroupMove(lance, ReachMeters, open);
    REQUIRE(move.has_value());
    CHECK(std::abs(move->X - std::cos(FoundTurn) * FoundAtMeters * WorldUnitsPerMeter) < Within);
    CHECK(std::abs(move->Y - std::sin(FoundTurn) * FoundAtMeters * WorldUnitsPerMeter) < Within);
    CHECK(std::ranges::all_of(lance, [&](const MCVector3D& unit)
                              { return open(MCVector3D(unit.X + move->X, unit.Y + move->Y, unit.Z)); }));
    CHECK(!MCNearestGroupMove(lance, ShortReachMeters, open).has_value());
}

/// <summary>
/// Port-only (Redux HD; the workspace's SPEC-coop.md, "The room and the door"): a co-op room's packet names its campaign
/// mission and needs co-op of every game; CHOOSE MAP doesn't list it, and a packet's name says which mission it plays. A
/// guest asked about one writes it again unless it is as this build writes it.
/// </summary>
TEST_CASE_ISOLATED("game: a co-op room's packet names its campaign mission and needs co-op, unlisted in CHOOSE MAP")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    REQUIRE(MCTestGame::StartLogistics());
    CHECK_EQ(MCCoopRoom::PacketName("mis0101"), std::string("COOP_MIS0101"));
    CHECK(MCCoopRoom::MissionOf("data\\savegame\\COOP_MIS0101.mpk") == std::optional<std::string>("mis0101"));
    CHECK(MCCoopRoom::MissionOf("COOP_MIS0101") == std::optional<std::string>("mis0101"));
    CHECK(!MCCoopRoom::MissionOf("ARENA").has_value());
    CHECK(!MCCoopRoom::MissionOf("COOP_").has_value());
    REQUIRE(MCCoopRoom::Write("mis0101"));
    const std::optional<MCMatchMap> map = MCReadMatchMap(MCCoopRoom::PacketName("mis0101"));
    REQUIRE(map.has_value());
    CHECK_EQ(map->Needs.Features, MCCoopNeeds);
    CHECK_EQ(map->MapFile, std::string("M0101"));
    CHECK(!map->Listed);
    // Written again as it is, it is left alone; its text names the mission.
    CHECK(MCCoopRoom::Write("mis0101"));
    const std::optional<std::string> text = MCCoopRoom::PacketText("mis0101");
    REQUIRE(text.has_value());
    CHECK(text->contains("st MissionName = \"mis0101\""));
    CHECK(!MCCoopRoom::PacketText("nosuchmission").has_value());
    // One another build left (its needs then not these) is written again when a host asks about it, so the room's data
    // check finds the host's.
    const std::string packet = GamePath(SavePath, MCCoopRoom::PacketName("mis0101"), MCMatchMapExtension);
    {
        MCFile stale;
        REQUIRE_EQ(stale.Create(packet), 0);
        stale.WriteString("another build's packet");
    }

    CHECK(!MCReadMatchMap(MCCoopRoom::PacketName("mis0101")).has_value());
    MCCoopRoom::Provide(packet);
    const std::optional<MCMatchMap> provided = MCReadMatchMap(MCCoopRoom::PacketName("mis0101"));
    REQUIRE(provided.has_value());
    CHECK_EQ(provided->Needs.Features, MCCoopNeeds);
    CHECK(MCFileSystem::RemoveFile(packet));
}

namespace
{
    /// <summary>How often, in the mission's seconds, the scripted orders are given again.</summary>
    constexpr float OrdersSeconds = 5.0f;

    /// <summary>An objective's status changing, as a scripted run notes it.</summary>
    struct MCObjectiveStep
    {
        int32_t Objective = 0;
        uint32_t Status = 0;

        bool operator==(const MCObjectiveStep&) const = default;
    };

    /// <summary>The enemy unit alive and on the map nearest <paramref name="mover"/>; none when every one is down.</summary>
    std::shared_ptr<MCMover> NearestEnemy(MCMover& mover)
    {
        std::shared_ptr<MCMover> nearest;
        double nearestDistance = std::numeric_limits<double>::max();

        for (int32_t partId = MCMover::FirstPartId; partId < MCMover::EndPartId; partId++)
        {
            const std::shared_ptr<MCMover> other = GetMoverFromPartId(partId);

            if (other == nullptr || other->GetAlignment() == mover.GetAlignment() || other->IsDisabled() != 0 ||
                other->GetExists() == 0)
            {
                continue;
            }

            MCVector3D at = other->GetPosition();

            if (const double distance = mover.DistanceFrom(at); distance < nearestDistance)
            {
                nearest = other;
                nearestDistance = distance;
            }
        }

        return nearest;
    }

    /// <summary>1-1's objectives' buildings, in its objectives' order (its script's getTerrainObjectPartID calls).</summary>
    constexpr std::array<MCTestGame::MCBuildingPlace, 6> MissionOneBuildings{
        {{15, 183}, {15, 162}, {22, 102}, {22, 80}, {21, 98}, {9, 337}}};

    /// <summary>The first of 1-1's objectives' buildings still standing; none when every one is down.</summary>
    std::shared_ptr<MCGameObject> NextObjectiveBuilding()
    {
        for (const MCTestGame::MCBuildingPlace& place : MissionOneBuildings)
        {
            const int32_t part = MCTestGame::TerrainObjectPart(place);

            if (const auto building = std::dynamic_pointer_cast<MCGameObject>(ObjectList()->FindObjectFromPart(part));
                building != nullptr && building->IsDestroyed() == 0)
            {
                return building;
            }
        }

        return nullptr;
    }

    /// <summary>Whether <paramref name="commander"/> is a player's: single player's own, or any co-op player's.</summary>
    bool IsPlayersCommander(int32_t commander)
    {
        return MCCoopIds::InForce() ? MCForces::IsPlayerCommander(commander) : commander == HomeCommander()->GetId();
    }

    /// <summary>
    /// The players' lead: their first unit still up, by part; none when all are down. With <paramref name="inPlay"/>
    /// only a unit in play (awake: not a mission's held part the script hasn't switched on, far off, 1-3's).
    /// </summary>
    std::shared_ptr<MCMover> PlayersLead(bool inPlay = false)
    {
        for (int32_t partId = MCMover::FirstPartId; partId < MCMover::EndPartId; partId++)
        {
            if (const std::shared_ptr<MCMover> mover = GetMoverFromPartId(partId);
                mover != nullptr && IsPlayersCommander(mover->GetCommanderId()) && mover->IsDisabled() == 0 &&
                mover->GetExists() != 0 && (!inPlay || mover->GetAwake() != 0))
            {
                return mover;
            }
        }

        return nullptr;
    }

    /// <summary>
    /// Gives <paramref name="order"/> to each of <paramref name="commander"/>'s units still up, as a player's click does:
    /// straight to the unit on the game that runs them (single player's, the co-op host's), through the host on a guest's.
    /// </summary>
    void OrderUnits(int32_t commander, const MCTacticalOrder& order)
    {
        for (int32_t partId = MCMover::FirstPartId; partId < MCMover::EndPartId; partId++)
        {
            const std::shared_ptr<MCMover> mover = GetMoverFromPartId(partId);

            if (mover == nullptr || mover->GetCommanderId() != commander || mover->IsDisabled() != 0)
            {
                continue;
            }

            MCTacticalOrder own = order;

            if (MultiPlayer() != nullptr && MultiPlayer()->IsServer == 0)
            {
                const std::array<int32_t, 1> parts{partId};
                MultiPlayer()->SendPlayerOrder(own, false, parts, {}, false);
            }
            else
            {
                mover->HandleTacticalOrder(own, 1, 0);
            }
        }
    }

    /// <summary>
    /// Whether 1-1 can't be won any more: one of its objectives' buildings stands, and none of the players' units still up
    /// has a working weapon (shot off, or out of missiles). Its script ends it only won or with the players' force gone,
    /// so it then waits for the player to eject or abort.
    /// </summary>
    bool PlayersUnarmed()
    {
        if (PlayersLead() == nullptr || NextObjectiveBuilding() == nullptr)
        {
            return false;
        }

        for (int32_t partId = MCMover::FirstPartId; partId < MCMover::EndPartId; partId++)
        {
            if (const std::shared_ptr<MCMover> mover = GetMoverFromPartId(partId);
                mover != nullptr && IsPlayersCommander(mover->GetCommanderId()) && mover->IsDisabled() == 0 &&
                mover->GetExists() != 0 && mover->NumWorkingWeapons() > 0)
            {
                return false;
            }
        }

        return true;
    }

    /// <summary>Each of <paramref name="commander"/>'s pilots still up ejects.</summary>
    void OrderEject(int32_t commander)
    {
        MCTacticalOrder order;
        order.Reset(MCOrderOrigin::Player, MCTacticalOrderCode::Eject, 0);
        OrderUnits(commander, order);
    }

    /// <summary>
    /// The scripted orders: each of <paramref name="commander"/>'s units still up attacks the enemy unit nearest the
    /// players' lead (all of them firing at one, on every game), then once none is left the next of 1-1's objectives'
    /// buildings, and pursues it.
    /// </summary>
    void OrderAttackNearest(int32_t commander)
    {
        const std::shared_ptr<MCMover> lead = PlayersLead();

        if (lead == nullptr)
        {
            return;
        }

        std::shared_ptr<MCGameObject> target = NearestEnemy(*lead);

        if (target == nullptr)
        {
            target = NextObjectiveBuilding();
        }

        if (target == nullptr)
        {
            return;
        }

        MCTacticalOrder order;
        order.Reset(MCOrderOrigin::Player, MCTacticalOrderCode::AttackObject, 0);
        order.Target = target;
        order.AttackParams.Type = 1;
        order.AttackParams.Method = 0;
        order.AttackParams.Range = -1;
        order.AttackParams.Pursue = -1;
        OrderUnits(commander, order);
    }

    /// <summary>Notes each objective whose status changed since <paramref name="last"/> in <paramref name="steps"/>.</summary>
    void NoteObjectives(std::vector<uint32_t>& last, std::vector<MCObjectiveStep>& steps)
    {
        const MCObjectiveList& objectives = Scenario()->Objectives;
        last.resize(static_cast<size_t>(objectives.Count()), MCScenarioObjective::Pending);

        for (int32_t i = 0; i < objectives.Count(); i++)
        {
            if (objectives.Status(i) != last[static_cast<size_t>(i)])
            {
                last[static_cast<size_t>(i)] = objectives.Status(i);
                steps.push_back({.Objective = i, .Status = objectives.Status(i)});
            }
        }
    }
}

namespace
{
    /// <summary>
    /// 1-1 on the scripted orders as single player plays it with its starting lance (the recorded run): its three
    /// objectives met in turn, then its script's big win (PLAYER_WIN_BIG).
    /// </summary>
    constexpr std::array<MCObjectiveStep, 3> MissionOneSteps{
        {{.Objective = 0, .Status = MCScenarioObjective::Succeeded},
         {.Objective = 1, .Status = MCScenarioObjective::Succeeded},
         {.Objective = 2, .Status = MCScenarioObjective::Succeeded}}};
    constexpr uint32_t MissionWonBig = 5;
    /// <summary>A mission's result when it's lost (the player's force gone), and the least that's a win.</summary>
    constexpr uint32_t MissionLost = 1;
    constexpr uint32_t MissionWonFrom = 4;
    /// <summary>
    /// The longest a scripted 1-1 is played, in the mission's seconds: past the latest end seen in co-op with lost and
    /// late messages (1146 s, 8 Dec), as a mission cut short would leave its two games' units mid-battle to compare.
    /// </summary>
    constexpr float MissionOneCap = 1500.0f;
    /// <summary>Single player's frame: the game's own fifteenth of a second, whatever the clock on the wall.</summary>
    constexpr float FixedFrameSeconds = 1.0f / 15.0f;
    /// <summary>
    /// The dice single player's run starts its mission with (the test game's own first dice, MCTestGame): the menus
    /// before it can take a frame more or less, waiting on their art, and throw dice in them.
    /// </summary>
    constexpr uint32_t MissionDice = 10;

    /// <summary>One frame of single player's run, so that the same run plays out the same each time.</summary>
    void FixedFrame()
    {
        MCTestGame::RunFrame(FixedFrameSeconds);
    }

    /// <summary>
    /// One frame of single player's mission, as FixedFrame but drawing and showing nothing (MCDrawingNothing): no one
    /// looks, and the play is the same.
    /// </summary>
    void FixedFrameUndrawn()
    {
        const MCTwoGames::MCDrawingNothing undrawn;
        FixedFrame();
    }

    /// <summary>What a scripted run of 1-1 came to: its objectives' steps in turn and its result.</summary>
    struct MCScriptedRun
    {
        std::vector<MCObjectiveStep> Steps;
        uint32_t Result = 0;
    };

    /// <summary>
    /// The players' units mended after every frame (MendPlayersUnits) and their enemies without armor from the battle's
    /// start (StripEnemies), on every game: a force that lives to meet the mission's objectives, so its script's later
    /// parts play too. Its runs are compared with each other only, in an out folder of their own. A guest may ask for a frail
    /// unit: it takes in one frame two hits the host mended it between.
    /// </summary>
    constexpr std::string_view SweepMendedOption = "coop-sweep-mended";
    /// <summary>The enemy's side, against the players' lead's (MCTeam::Alignment: the Inner Sphere's 1, the clan's -1).</summary>
    int32_t EnemySide(MCMover& lead)
    {
        return -lead.GetAlignment();
    }

    /// <summary>
    /// The players' units still up with all their armor, structure and ammunition again (<see cref="SweepMendedOption"/>):
    /// every co-op game does so to its own, so they stay alike.
    /// </summary>
    void MendPlayersUnits()
    {
        for (int32_t partId = MCMover::FirstPartId; partId < MCMover::EndPartId; partId++)
        {
            const std::shared_ptr<MCMover> mover = GetMoverFromPartId(partId);

            if (mover == nullptr || !IsPlayersCommander(mover->GetCommanderId()) || mover->IsDisabled() != 0)
            {
                continue;
            }

            for (MCBodyLocation& location : mover->Body)
            {
                location.CurInternalStructure = static_cast<float>(location.MaxInternalStructure);
            }

            for (MCArmorLocation& location : mover->Armor)
            {
                location.CurArmor = static_cast<float>(location.MaxArmor);
            }

            for (MCAmmoTally& ammo : mover->AmmoTypeTotal)
            {
                ammo.CurAmount = ammo.StartAmount;
            }
        }
    }

    /// <summary>The players' enemies' armor gone, those the script brings later included (SweepMendedOption).</summary>
    void StripEnemies()
    {
        const std::shared_ptr<MCMover> lead = PlayersLead(false);

        if (lead == nullptr)
        {
            return;
        }

        const int32_t enemy = EnemySide(*lead);

        for (int32_t partId = MCMover::FirstPartId; partId < MCMover::EndPartId; partId++)
        {
            if (const std::shared_ptr<MCMover> mover = GetMoverFromPartId(partId);
                mover != nullptr && mover->GetAlignment() == enemy)
            {
                for (MCArmorLocation& location : mover->Armor)
                {
                    location.CurArmor = 0.0f;
                }
            }
        }
    }

    /// <summary>
    /// Plays this game's part of 1-1 on the scripted orders, its frames by <paramref name="frame"/>, until the mission
    /// ends, <see cref="MissionOneCap"/> or <paramref name="stop"/>. Once the players can't win it any more
    /// (PlayersUnarmed) this player's pilots eject, which loses it: attacking on, it ran to the cap (27 Dec: about 1 play
    /// in 100).
    /// </summary>
    MCScriptedRun PlayScripted(
        const std::function<void()>& frame, const std::function<bool()>& stop = [] { return false; })
    {
        const int32_t commander = HomeCommander()->GetId();

        for (int32_t partId = MCMover::FirstPartId; partId < MCMover::EndPartId; partId++)
        {
            if (const std::shared_ptr<MCMover> mover = GetMoverFromPartId(partId);
                mover != nullptr && IsPlayersCommander(mover->GetCommanderId()) && mover->IsDisabled() == 0)
            {
                std::cout << std::format("  player unit {}: {}, {:.0f} tons, commander {}\n", partId, mover->IconName,
                                         mover->GetTonnage(), mover->GetCommanderId());
            }
        }

        MCScriptedRun run;
        std::vector<uint32_t> last;
        float nextOrders = 0.0f;
        // The frames' lengths, said at the end: a frame longer than single player's changes the battle.
        constexpr float LongFrameSeconds = 0.1f;
        size_t frames = 0;
        size_t longFrames = 0;
        float longest = 0.0f;
        const bool mends = MCTest::Option(SweepMendedOption).has_value();

        if (mends)
        {
            StripEnemies();
        }

        while (ScenarioResult == 0 && ScenarioTime < MissionOneCap && !stop())
        {
            if (ScenarioTime >= nextOrders)
            {
                if (PlayersUnarmed())
                {
                    std::cout << std::format("  {:.0f} s: no player's unit has a working weapon; this player's eject\n",
                                             ScenarioTime);
                    OrderEject(commander);
                }
                else
                {
                    OrderAttackNearest(commander);
                }

                nextOrders = ScenarioTime + OrdersSeconds;
            }

            const float before = ScenarioTime;
            frame();
            frames++;
            longFrames += ScenarioTime - before > LongFrameSeconds ? 1 : 0;
            longest = std::max(longest, ScenarioTime - before);
            // (A game that lost its match in that frame has no mission.)
            REQUIRE(Scenario() != nullptr);

            if (mends)
            {
                MendPlayersUnits();
            }

            NoteObjectives(last, run.Steps);
        }

        run.Result = ScenarioResult;
        std::cout << std::format("  1-1 ended {} at {:.0f} s, {} objective steps; {} frames, {} over {} s, the longest "
                                 "{:.3f} s\n",
                                 run.Result, ScenarioTime, run.Steps.size(), frames, longFrames, LongFrameSeconds,
                                 longest);
        return run;
    }

    /// <summary>Whether <paramref name="run"/> is single player's recorded run.</summary>
    bool AsSinglePlayer(const MCScriptedRun& run)
    {
        return std::ranges::equal(run.Steps, MissionOneSteps) && run.Result == MissionWonBig;
    }
}

namespace
{
    /// <summary>
    /// In a co-op game, the drop's groups' labels count a teammate's units shown in them as well as this player's (the
    /// user's, 10 Dec: a teammate's 'Mech's group read "0 T."): more than this player's drop when a teammate's show, else
    /// as much. (The team's tons, MCDeploy::TeamTons, wait on the teammates' own word of theirs, which can come later.)
    /// </summary>
    void CheckGroupLabels()
    {
        if (MultiPlayer() == nullptr || !MCCoopIds::Played())
        {
            return;
        }

        int32_t labelled = 0;
        bool teammates = false;

        for (size_t group = 0; group < MCDeploy::Groups; group++)
        {
            labelled += MCDeploy::ShownGroupTons(group);

            for (size_t place = 0; place < MCDeploy::GroupSlots; place++)
            {
                const MCLogistics::DeploySlot& own = GlobalLog()->DeploySlots[group][place];
                teammates = teammates || (own.Unit < 0 && own.Vehicle < 0 &&
                                          MCDeploy::SlotUnit(group * MCDeploy::GroupSlots + place) != nullptr);
            }
        }

        if (teammates)
        {
            CHECK(labelled > CurDeployTonnage);
        }
        else
        {
            CHECK_EQ(labelled, CurDeployTonnage);
        }
    }

    /// <summary>
    /// The co-op two-game tests' options, the guest's role: the folder the two games share, the host's port and what it
    /// plays after the load (MCCoopPlay's name). The host's port, given to a test run on its own, is its host's too (the
    /// test's own port taken beside a suite).
    /// </summary>
    constexpr std::string_view CoopGuestFolderOption = "coop-guest-folder";
    constexpr std::string_view CoopPortOption = "coop-port";
    constexpr std::string_view CoopPlayOption = "coop-play";
    /// <summary>Each co-op two-game test's port.</summary>
    constexpr std::string_view CoopLoadPort = "29055";
    constexpr std::string_view CoopClassicLoadPort = "29292";
    constexpr std::string_view CoopClassicRepairsPort = "29651";
    constexpr std::string_view CoopTwinsPort = "29655";
    constexpr std::string_view CoopScriptedPort = "29056";
    constexpr std::string_view CoopLossyPort = "29057";
    constexpr std::string_view CoopSeatsPort = "29058";
    constexpr std::string_view CoopOrdersPort = "29059";
    constexpr std::string_view CoopNewerPort = "29060";
    constexpr std::string_view CoopApartPort = "29423";
    constexpr std::string_view CoopLastMissionPort = "29431";
    constexpr std::string_view CoopExpansionPort = "29771";
    constexpr std::string_view CoopGuestLeavesPort = "29434";
    constexpr std::string_view CoopFieldedPort = "29061";
    constexpr std::string_view CoopCampaignPort = "29062";
    /// <summary>The fan campaign's package the campaign test plays on (its tool alone), and that tool's port.</summary>
    constexpr std::string_view CampaignPackageOption = "coop-campaign-package";
    constexpr std::string_view CampaignPackagePort = "29227";

    /// <summary>
    /// Whether the campaign test plays a fan campaign's data (<see cref="CampaignPackageOption"/>), whose start needn't be
    /// 1998's: no 'Mech or MechWarrior in it, a store of other goods, a mission that pays nothing.
    /// </summary>
    bool CampaignOnPackage()
    {
        return MCTest::Option(CampaignPackageOption).has_value();
    }

    constexpr std::string_view CoopHostDropPort = "29080";
    /// <summary>The host-drop test's guest's own room, where it hosts its copy of the campaign again.</summary>
    constexpr std::string_view CoopRehostPort = "29081";
    /// <summary>1998's campaign's start file, which the co-op room's new campaign is dealt from.</summary>
    constexpr std::string_view CoopStartFile = "start0";
    constexpr std::string_view CoopResendPort = "29069";
    constexpr std::string_view CoopDestructionPort = "29070";
    constexpr std::string_view CoopRevivePort = "29071";
    /// <summary>Port-only (the workspace's SPEC-coop.md, "The room and the door"): the difficulty test's.</summary>
    constexpr std::string_view CoopDifficultyPort = "29090";
    /// <summary>Port-only (the workspace's SPEC-coop.md, "Between missions"): the planning screens' test's.</summary>
    constexpr std::string_view CoopScreensPort = "29092";
    constexpr std::string_view CoopScreensSwitchedPort = "29486";
    constexpr std::string_view CoopBigSavePort = "29133";
    constexpr std::string_view CoopBesidePort = "29134";
    constexpr std::string_view CoopThirdLancePort = "29146";
    constexpr std::string_view CoopDigestHitPort = "29075";
    constexpr std::string_view CoopCapturePort = "29076";
    constexpr std::string_view CoopPilotsPort = "29140";
    /// <summary>Port-only (the workspace's SPEC-coop.md, "In the mission"): the pause, marks, strikes and abort test's.</summary>
    constexpr std::string_view CoopTogetherPort = "29176";
    /// <summary>Port-only (the r16 review): the test of a won mission whose save the host's disk doesn't take.</summary>
    constexpr std::string_view CoopSaveBlockedPort = "29317";
    constexpr std::string_view CoopNextMissionPort = "29741";
    constexpr std::string_view CoopNextMissionAlonePort = "29743";
    constexpr std::string_view CoopHostQuitsPort = "29765";
    constexpr std::string_view CoopHostDropsAtEndPort = "29767";
    constexpr std::string_view CoopGuestQuitsPort = "29769";
    /// <summary>Port-only (the r16 review): the tests of a guest whose start file's profiles aren't written, and one that can't read the save.</summary>
    constexpr std::string_view CoopProfileBlockedPort = "29319";
    constexpr std::string_view CoopSaveUnreadPort = "29320";
    /// <summary>Port-only (the release 16 review): the seat states' order test's.</summary>
    constexpr std::string_view CoopSeatSyncPort = "29414";
    constexpr std::string_view CoopHostName = "BOB";
    constexpr std::string_view CoopGuestName = "ANN";
    constexpr std::string_view CoopGameName = "Co-op";
    /// <summary>The campaign's first mission, which the co-op tests play.</summary>
    constexpr std::string_view CoopMission = "mis0101";
    constexpr size_t CoopPlayers = 2;
    /// <summary>The files the two games signal by: the host's room is open; its test has ended; the guest's units.</summary>
    constexpr std::string_view CoopHostingSignal = "hosting";
    constexpr std::string_view CoopHostEndedSignal = "host-ended";
    constexpr std::string_view CoopGuestUnitsFile = "guest-units";
    /// <summary>The file the pilots test's guest says its players' battle pilots in (BattlePilotLines).</summary>
    constexpr std::string_view CoopGuestPilotsFile = "guest-pilots";
    /// <summary>The file the guest says its scripted run's outcome in (Outcome), after how much it asked for.</summary>
    constexpr std::string_view CoopGuestOutcomeFile = "guest-outcome";
    /// <summary>
    /// The files of the campaign's tests: the guest's save (made from the seats it holds) once it holds the host's; its
    /// word that its planning holds its seat; its save after its orders; the further-on copy of the host's campaign it
    /// brings.
    /// </summary>
    constexpr std::string_view CoopGuestSaveFile = "guest-save";
    constexpr std::string_view CoopGuestPlannedSignal = "guest-planned";
    constexpr std::string_view CoopGuestOrderedFile = "guest-ordered";
    constexpr std::string_view CoopNewerCopyFile = "newer-copy";
    /// <summary>
    /// The planning screens' test's words: the guest's 'MECH BAY open, its 'Mech picked; its asks for the damage again
    /// and for the refusal; the host's seat without points; the guest's save at the end.
    /// </summary>
    constexpr std::string_view CoopGuestPickedSignal = "guest-picked";
    constexpr std::string_view CoopGuestDamageSignal = "guest-damage";
    constexpr std::string_view CoopGuestRefusalSignal = "guest-refusal";
    constexpr std::string_view CoopHostLoweredSignal = "host-lowered";
    constexpr std::string_view CoopGuestScreensFile = "guest-screens";
    /// <summary>The CLASSIC repairs' test: the guest ready on its 'MECH BAY.</summary>
    constexpr std::string_view CoopGuestOnBaySignal = "guest-on-bay";
    /// <summary>
    /// The seat states' order test's words: the host's serial noted; its save after its own change (the guest's order
    /// answered before it).
    /// </summary>
    constexpr std::string_view SyncHostReadySignal = "sync-ready";
    constexpr std::string_view SyncHostSaveFile = "sync-host-save";
    /// <summary>
    /// Its refusal's words: the guest's ask for the host's view of its seat without points; the host's save after its
    /// own change then.
    /// </summary>
    constexpr std::string_view SyncGuestLowerSignal = "sync-lower";
    constexpr std::string_view SyncHostLoweredFile = "sync-host-lowered";
    /// <summary>Its one save of two seats' words: the guest is ready for it; the host's save with both.</summary>
    constexpr std::string_view SyncGuestPendingSignal = "sync-guest-pending";
    constexpr std::string_view SyncHostPendingFile = "sync-host-pending";
    /// <summary>The fielded test's guest's word: the units the mission fields from the seats, and its start file.</summary>
    constexpr std::string_view CoopGuestFieldedFile = "guest-fielded";
    /// <summary>The beside test's guest's word: where the guest's lance beside the mission's zone starts (BesideSeen).</summary>
    constexpr std::string_view CoopGuestBesideFile = "guest-beside";
    constexpr std::string_view CoopGuestStartFile = "guest-start";
    /// <summary>
    /// The campaign test's guest's word after each mission (its number after the name): its save once it holds the host's
    /// after the mission, and its scripted run's result.
    /// </summary>
    constexpr std::string_view CoopGuestAfterFile = "guest-after-";
    constexpr std::string_view CoopGuestResultFile = "guest-result-";
    /// <summary>The guest's word of the RP its results showed earned, before the round's number.</summary>
    constexpr std::string_view CoopGuestEarnedFile = "guest-earned-";
    /// <summary>The salvage the guest's results listed, whose it is with it (SalvageShown).</summary>
    constexpr std::string_view CoopGuestSalvageFile = "guest-salvage-";
    /// <summary>The guest's word of the cards its results showed (CardsShown), before the round's number.</summary>
    constexpr std::string_view CoopGuestCardsFile = "guest-cards-";
    /// <summary>The next-mission test's: the guest's results pressed on (its cards said), and its next mission's room.</summary>
    constexpr std::string_view CoopGuestOnFile = "guest-on";
    constexpr std::string_view CoopGuestNextRoomFile = "guest-next-room";
    /// <summary>The next-mission test's: the host's room open again (the guest who chose DONE comes back to it).</summary>
    constexpr std::string_view CoopHostAgainSignal = "host-again";
    /// <summary>The guest's word that its force for a campaign mission is made, before the mission's number.</summary>
    constexpr std::string_view CoopGuestForceFile = "guest-force-";
    /// <summary>
    /// The host-drop test's guest's word: its save from the briefing (said once its mission is up), the copy it keeps
    /// back on the games after the mission has ended under it (the host's game gone), and its own room's mission.
    /// </summary>
    constexpr std::string_view CoopGuestBeforeFile = "guest-before";
    constexpr std::string_view CoopGuestKeptFile = "guest-kept";
    constexpr std::string_view CoopGuestRehostedFile = "guest-rehosted";
    /// <summary>How far into 1-1 the host's game drops, in the mission's seconds.</summary>
    constexpr float HostDropsAt = 20.0f;
    /// <summary>The campaign's first mission (1-1), a new campaign's, where the host-drop test's stays.</summary>
    constexpr int32_t CoopFirstMission = 0;
    /// <summary>How often the host-drop test's host, its game gone, looks for the guest's word.</summary>
    constexpr std::chrono::milliseconds WordPoll{100};
    /// <summary>The missions the campaign test plays in a row: 1-1 and 1-2.</summary>
    constexpr size_t MissionsInARow = 2;
    /// <summary>
    /// The most rounds the campaign test plays them in: a lost mission is played again (REPLAY MISSION), as 1-1 played
    /// to its end is lost about one time in ten.
    /// </summary>
    constexpr size_t MostCampaignRounds = MissionsInARow + 2;
    /// <summary>
    /// The most the campaign test's guest game runs: both missions to their caps at the co-op pace, with their loads and
    /// the planning between them.
    /// </summary>
    constexpr std::chrono::seconds CampaignPeerLife{1800};
    /// <summary>
    /// The host's copy's serial; the guest's further-on copy's (past the saves the host makes seating the room), and the
    /// points that mark the host's seat in it.
    /// </summary>
    constexpr uint32_t CoopOlderSerial = 4;
    constexpr uint32_t CoopNewerSerial = 20;
    constexpr int32_t CoopNewerMark = 4321;
    /// <summary>The apart test's: the guest's copy's serial, below the host's.</summary>
    constexpr uint32_t CoopApartSerial = 2;
    /// <summary>
    /// Port-only (the workspace's SPEC-coop.md, "The room and the door"): the difficulty test's Preferences: the host's
    /// HARD, the guest's own EASY; and the guest's word of the difficulty its mission plays at.
    /// </summary>
    constexpr int32_t CoopHostDifficulty = 2;
    constexpr int32_t CoopGuestDifficulty = 0;
    constexpr std::string_view CoopGuestDifficultyFile = "guest-difficulty";
    /// <summary>
    /// The 'Mechs the big save's test puts in the host's bay (a stock profile's), and the most guaranteed messages a game
    /// holds unverified for a player (MCFidpPlayer::IsVerifyListFull's window), which its save passes.
    /// </summary>
    constexpr int32_t CoopBigSaveMechs = 48;
    constexpr std::string_view CoopBigSaveProfile = "PM100100";
    constexpr size_t CoopMostUnverified = 128;
    /// <summary>
    /// The big save's test's outage: after so many of the save's pieces nothing this game sends reaches the guest for so
    /// long.
    /// </summary>
    constexpr int32_t CoopOutagePieces = 40;
    constexpr std::chrono::milliseconds CoopOutage{3000};
    /// <summary>
    /// The beside test's mission, 1-2 (the campaign's second): its one zone is in a forest clearing its briefing has the
    /// force burn its way out of, and the places beside the zone are outside the clearing but for the last. The key of
    /// its kept campaign's second seat, which the guest takes as a newcomer.
    /// </summary>
    constexpr std::string_view CoopBesideMission = "mis0102";
    constexpr int32_t CoopBesideMissionIndex = 1;
    /// <summary>The unit of 1-2's own its players' first commander has besides its seat's.</summary>
    constexpr size_t CoopBesideHostMissionUnits = 1;
    constexpr std::string_view CoopBesideAwayKey = "c3c3c3c3c3c3c3c3c3c3c3c3c3c3c3c3c3c3c3c3c3c3c3c3c3c3c3c3c3c3c3c3";
    /// <summary>
    /// The third lance's test's mission, 1-5 (the campaign's fifth): the first with a third drop zone, its forward one,
    /// which two players share.
    /// </summary>
    constexpr std::string_view CoopThirdLanceMission = "mis0105";
    constexpr int32_t CoopThirdLanceMissionIndex = 4;
    constexpr size_t CoopThirdLance = 2;
    /// <summary>
    /// Each game's own seat in its planning, as piece 1's two-seat deal of START0 gives it: the host's seat 0 and the
    /// guest's seat 1 (CoopSeatText).
    /// </summary>
    constexpr std::string_view CoopHostSeat = "force Commando A/BEAST, Firestarter W/LYNX; pilots ; points 5000";
    constexpr std::string_view CoopGuestSeat = "force Commando W/HUNTER; pilots HAWK; points 5000";
    /// <summary>The same of the expansion's start file.</summary>
    constexpr std::string_view CoopExpansionHostSeat =
        "force Commando J/ROOSTER, Centurion W/SPICE, JagerMech A/GOBLIN; pilots ; points 10000";
    constexpr std::string_view CoopExpansionGuestSeat =
        "force Raven J/BARON, Bushwacker W/THUNDER; pilots SIREN; points 10000";
    /// <summary>
    /// The 'Mechs each co-op player buys and fields, by chassis: single player's starting lance (START0.PKK) between two,
    /// the host's Firestarter and a Commando and the guest's other Commando, 1-1's whole 85 tons, the players' one pool.
    /// </summary>
    constexpr std::array<std::string_view, 2> CoopHostChassis{"FIRESTARTER", "COMMANDO"};
    constexpr std::array<std::string_view, 1> CoopGuestChassis{"COMMANDO"};
    /// <summary>The 'Mechs of single player's starting lance, the co-op players' between them.</summary>
    constexpr size_t StartingLance = CoopHostChassis.size() + CoopGuestChassis.size();

    /// <summary>The 'Mechs co-op player <paramref name="player"/> (the host 0) fields.</summary>
    std::span<const std::string_view> CoopChassis(int32_t player)
    {
        return player == 0 ? std::span<const std::string_view>(CoopHostChassis) : CoopGuestChassis;
    }

    /// <summary>The unit numbers each commander has (MCScenario::LoadGroups' 0x180 a commander).</summary>
    constexpr int32_t CommanderParts = 0x180;

    /// <summary>
    /// The mission's own units by its numbers, with their commanders: every mate of its enemy's and allies' groups
    /// (MCScenario::LoadGroups' numbering).
    /// </summary>
    std::map<int32_t, int32_t> MissionComputerParts(std::string_view mission)
    {
        MCFitIniFile file;
        REQUIRE_EQ(file.Open(GamePath(MissionPath, mission, ".fit")), NO_ERR);
        std::map<int32_t, int32_t> parts;

        for (const int32_t commander : {1, 2})
        {
            for (int32_t group = 0; file.SeekBlock(std::format("Commander{}Group:{}", commander, group)) == 0; group++)
            {
                std::array<int32_t, MCMoverGroup::MaxMovers> mates{};
                REQUIRE(file.ReadArray<int32_t>("Mates", mates).has_value());

                for (int32_t place = 0; place < MCMoverGroup::MaxMovers; place++)
                {
                    if (mates[static_cast<size_t>(place)] > 0)
                    {
                        parts[MCMover::FirstPartId + commander * CommanderParts + group * MCMoverGroup::MaxMovers +
                              place] = commander;
                    }
                }
            }
        }

        return parts;
    }

    /// <summary>The movers this game has: a line each, its part id and commander.</summary>
    std::string UnitsSeen()
    {
        std::string seen;

        for (int32_t partId = MCMover::FirstPartId; partId < MCMover::EndPartId; partId++)
        {
            if (const std::shared_ptr<MCMover> mover = GetMoverFromPartId(partId); mover != nullptr)
            {
                seen += std::format("{} {}\n", partId, mover->GetCommanderId());
            }
        }

        return seen;
    }

    /// <summary>READY AREA's units single player lets leave it (not a 'Mech with a damaged engine or a destroyed location).</summary>
    std::vector<std::shared_ptr<MCLogPart>> DroppableUnits()
    {
        std::vector<std::shared_ptr<MCLogPart>> units = MCDeploy::ReadyUnits();
        std::erase_if(units, [](const std::shared_ptr<MCLogPart>& unit)
                      { return MCDeploy::CantDrop(*unit) != MCDeploy::MCRefusal::None; });
        return units;
    }

    /// <summary>
    /// On the briefing tab of <paramref name="screen"/>, the first <paramref name="mechs"/> of its units that can leave
    /// READY AREA dropped, and BEGIN MISSION pressed, played in <paramref name="frame"/>s.
    /// </summary>
    void DropAndBegin(MCCampaignScreen& screen, size_t mechs, const std::function<void()>& frame)
    {
        screen.ChooseTab(MCCampaignScreen::MCTab::Briefing);
        frame();
        const std::vector<std::shared_ptr<MCLogPart>> ready = DroppableUnits();

        // (A fan campaign's start may deal a seat fewer than 1998's.)
        if (CampaignOnPackage())
        {
            mechs = std::min(mechs, ready.size());
            REQUIRE(mechs > 0);
        }

        REQUIRE(ready.size() >= mechs);

        for (const std::shared_ptr<MCLogPart>& unit : std::span(ready).first(mechs))
        {
            CHECK(MCDeploy::Lift(*unit) == MCDeploy::MCRefusal::None);
            CHECK(MCDeploy::Send(*unit, std::nullopt) == MCDeploy::MCRefusal::None);
        }

        frame();
        REQUIRE(MCDeploy::CanBegin());
        CheckGroupLabels();
        screen.PressBegin();
    }

    /// <summary>
    /// The briefing, <paramref name="mechs"/> 'Mechs dropped (a co-op player's <paramref name="bought"/> first, by
    /// chassis: it starts with none; else the first of single player's own), and the mission's load, played in
    /// <paramref name="frame"/>s.
    /// </summary>
    void IntoTheMission(size_t mechs, std::span<const std::string_view> bought,
                        const std::function<void()>& frame = MCTwoGames::PacedFrame)
    {
        MCTwoGames::PlayTo("the briefing", [] { return MCCampaignMenu::Shown(); }, frame);
        MCCampaignScreen& screen = MCRemadeTest::CampaignScreen(MCCampaignScreen::MCTab::Briefing);
        // Port-only (co-op in CLASSIC): the planning in the style INTERFACE STYLE picks, a co-op campaign's too.
        CHECK_EQ(screen.DocumentPath() == MCCampaignClassic::Document,
                 MCTestGame::BootOptions.MenusStyle == MCInterfaceStyle::Classic);

        // --classic-shots <folder>: each planning page as this game shows it (tools/classic/hd_check.sh's co-op shots).
        if (const std::optional<std::string_view> folder = MCTest::Option("classic-shots"); folder.has_value())
        {
            std::filesystem::create_directories(*folder);
            const std::string who = MultiPlayer() != nullptr && MCCoopSession::Current().has_value() &&
                                            MCCoopSession::Current()->get().Hosting
                                        ? "host"
                                        : "guest";

            for (const auto& [tab, name] : {std::pair{MCCampaignScreen::MCTab::Purchasing, "purchasing"},
                                            std::pair{MCCampaignScreen::MCTab::MechBay, "mechbay"},
                                            std::pair{MCCampaignScreen::MCTab::Briefing, "briefing"}})
            {
                screen.ChooseTab(tab);
                frame();
                frame();
                CHECK(MCTestGame::SaveWholeWindow(std::filesystem::path(*folder) /
                                                  std::format("coop {} {}.png", who, name)));
            }
        }

        if (!bought.empty())
        {
            MCRemadeTest::FieldChassis(screen, bought);
        }

        DropAndBegin(screen, mechs, frame);
        MCTwoGames::PlayTo(
            "the mission",
            []
            {
                return (MultiPlayer() == nullptr || MultiPlayer()->InMission) && Scenario() != nullptr &&
                       !Scenario()->StartingUp;
            },
            frame);
        CHECK(MCTestGuest::DialogText().empty());
    }

    /// <summary>
    /// The co-op briefing, player <paramref name="player"/>'s 'Mechs dropped (its seat's force, the campaign's deal),
    /// and the mission's load.
    /// </summary>
    void IntoTheCoopMission(int32_t player)
    {
        IntoTheMission(CoopChassis(player).size(), {});
    }

    /// <summary>
    /// The briefing of a mission of three drop zones (the campaign's last): the third lance is open to co-op player
    /// <paramref name="player"/> at its two places when both games take that, and shut when the other is an earlier
    /// build's (the two releases' run, tools/release/two_releases.sh: 0.9.4's beside this one).
    /// </summary>
    void CheckThirdLanceAgreed(int32_t player)
    {
        MCTwoGames::PlayTo("the briefing", [] { return MCCampaignMenu::Shown(); });
        const bool agreed = (MultiPlayer()->Played.Features & MCMatchFeature::CoopLances) != 0;
        CHECK_EQ(agreed, MultiPlayer()->PlayersLacking(MCMatchFeature::CoopLances).empty());
        std::cout << std::format("  the third lance: {}\n", agreed ? "shared" : "shut");

        for (size_t place = 0; place < MCDeploy::GroupSlots; place++)
        {
            const bool own = place / (MCDeploy::GroupSlots / CoopPlayers) == static_cast<size_t>(player);
            CHECK_EQ(MCDeploy::Open(CoopThirdLance * MCDeploy::GroupSlots + place), agreed && own);
        }
    }

    /// <summary>
    /// The third lance's test: the last of co-op player <paramref name="player"/>'s 'Mechs sent to the third lance, the
    /// rest to its own (the guest has none), and the mission's load.
    /// </summary>
    void IntoTheThirdLance(int32_t player)
    {
        MCTwoGames::PlayTo("the briefing", [] { return MCCampaignMenu::Shown(); });
        const std::vector<std::shared_ptr<MCLogPart>> units = DroppableUnits();
        REQUIRE_EQ(units.size(), CoopChassis(player).size());
        REQUIRE(MCDeploy::Lift(*units.back()) == MCDeploy::MCRefusal::None);
        REQUIRE(MCDeploy::Send(*units.back(), CoopThirdLance) == MCDeploy::MCRefusal::None);
        IntoTheMission(units.size() - 1, {});
    }

    /// <summary>
    /// Port-only (the workspace's SPEC-coop.md, "The room and the door"): the difficulty test's word: the difficulty the
    /// mission plays at, its salvage chance, and this game's own Preferences'.
    /// </summary>
    constexpr std::string_view DifficultyFormat = "difficulty {} salvage {} own {}";

    std::string DifficultySeen()
    {
        return std::format(DifficultyFormat, MissionDifficulty(), MechSalvageChance, GameDifficulty);
    }

    /// <summary>The session's co-op campaign.</summary>
    MCCoopSession& CoopSessionHeld()
    {
        const MCOptionalRef<MCCoopSession> session = MCCoopSession::Current();
        REQUIRE(session.has_value());
        return *session;
    }

    /// <summary>
    /// The seat in GlobalLog() in full, for a failure's log: each force 'Mech with its pilot's place and whether it's in
    /// the drop, the bay's 'Mechs, and every MechWarrior with its health.
    /// </summary>
    std::string CoopSeatDetail()
    {
        const MCLogistics& logistics = *GlobalLog();
        std::string text = "force:";

        for (const std::shared_ptr<MCLogMech>& mech : logistics.ForceMechList->Mechs)
        {
            text += std::format(" {} (pilot {}, deployed {})", mech->MechName, mech->PilotIndex, mech->Deployed);
        }

        text += "; bay:";

        for (const std::shared_ptr<MCLogMech>& mech : logistics.MechList->Mechs)
        {
            text += std::format(" {}", mech->MechName);
        }

        for (const auto& [label, list] : {std::pair{"; flying:", logistics.AssignedWarriorList.get()},
                                          std::pair{"; spare:", logistics.WarriorList.get()}})
        {
            text += label;

            for (const std::shared_ptr<MCLogWarrior>& pilot : list->Warriors)
            {
                text +=
                    std::format(" {} ({} health{})", pilot->Callsign, pilot->Health, pilot->Ejected ? ", ejected" : "");
            }
        }

        return text;
    }

    /// <summary>The seat in GlobalLog(): its force, each 'Mech with its pilot, its spare pilots and its points.</summary>
    std::string CoopSeatText()
    {
        const MCLogistics& logistics = *GlobalLog();
        std::string force;
        std::string pilots;

        for (const std::shared_ptr<MCLogMech>& mech : logistics.ForceMechList->Mechs)
        {
            std::shared_ptr<MCLogWarrior> pilot;
            logistics.AssignedWarriorList->GetWarriorInfo(mech->PilotIndex, pilot);
            force += std::format("{}{}/{}", force.empty() ? "" : ", ", mech->FileName,
                                 pilot != nullptr ? pilot->Callsign : "-");
        }

        for (const std::shared_ptr<MCLogWarrior>& pilot : logistics.WarriorList->Warriors)
        {
            pilots += std::format("{}{}", pilots.empty() ? "" : ", ", pilot->Callsign);
        }

        return std::format("force {}; pilots {}; points {}", force, pilots, ResourcePoints);
    }

    /// <summary>
    /// Checks the campaign dealt this game's seat <paramref name="seat"/> (CoopSeatText); a fan campaign's own deal
    /// (<see cref="CampaignPackageOption"/>) is said instead.
    /// </summary>
    void CheckDealt(std::string_view seat)
    {
        if (CampaignOnPackage())
        {
            std::cout << std::format("  dealt: {}\n", CoopSeatText());
            return;
        }

        CHECK_EQ(CoopSeatText(), seat);
    }

    /// <summary>
    /// For a failure's log: where two co-op saves differ (the guest's and the host's, unless <paramref name="first"/>
    /// and <paramref name="second"/> name them): their facts (serial, mission, players), then each seat's image the
    /// same or not, and each differing one's packets' lines that differ.
    /// </summary>
    void SaySaveDifference(std::span<const uint8_t> guests, std::span<const uint8_t> hosts,
                           std::string_view first = "guest's", std::string_view second = "host's");

    /// <summary>
    /// The session's campaign's save as this game makes it from the seats it holds; a guest's, the one it would write from
    /// what its host sent (MCCoopSession::HeldSave) too, once nothing of its own is out.
    /// </summary>
    std::vector<uint8_t> CoopSaveMade()
    {
        MCCoopSession& session = CoopSessionHeld();
        const std::expected<std::vector<uint8_t>, std::string> save = session.MakeSave();
        REQUIRE(save.has_value());

        if (!session.Hosting && !MCPlanningActions::AheadOfHost())
        {
            const std::expected<std::vector<uint8_t>, std::string> held = session.HeldSave();
            CHECK(held == save);

            if (held.has_value() && held != save)
            {
                SaySaveDifference(*held, *save, "save held", "same made again");
            }
        }

        return *save;
    }

    /// <summary>Writes <paramref name="bytes"/> as the file <paramref name="path"/>, whole once it's there.</summary>
    void SayBytes(const std::filesystem::path& path, std::span<const uint8_t> bytes)
    {
        MCTwoGames::Say(path, std::string_view(reinterpret_cast<const char*>(bytes.data()), bytes.size()),
                        std::ios::binary);
    }

    /// <summary>The bytes of the file <paramref name="path"/>.</summary>
    std::vector<uint8_t> BytesSaid(const std::filesystem::path& path)
    {
        const std::string said = MCTwoGames::Heard(path, std::ios::binary);
        return {said.begin(), said.end()};
    }

    /// <summary>The words of the file <paramref name="path"/>, empty before it's there.</summary>
    std::string WordsSaid(const std::filesystem::path& path)
    {
        return MCTwoGames::Heard(path);
    }

    /// <summary>Whether a guest holds the campaign the host's table tells, at its serial, and is seated in it.</summary>
    bool HoldsHostsCampaign()
    {
        const MCOptionalRef<MCCoopSession> session = MCCoopSession::Current();
        return session.has_value() && !session->get().Campaign.Id.empty() &&
               session->get().Campaign.Id == session->get().Table().CampaignId &&
               session->get().Campaign.Serial == session->get().Table().Serial && session->get().OwnSeat().has_value();
    }

    /// <summary>Whether the room's seat table, as its host last told it, seats this game's player.</summary>
    bool SeatedInRoom()
    {
        const uint32_t me = MultiPlayer()->SessionManager->MyPlayerID;
        return std::ranges::any_of(CoopSessionHeld().Table().Rows,
                                   [me](const MCCoopSeatRow& row) { return row.Present && row.Player == me; });
    }

    /// <summary>
    /// The mission as co-op loads it: its own units under the computer commanders, each where the mission's number
    /// finds it; each player's units under its commander, at passable places, the guest's lance beside the mission's one
    /// zone. The host's commander has <paramref name="hostMissionUnits"/> of the mission's own besides its seat's.
    /// </summary>
    void CheckCoopLoaded(std::string_view mission = CoopMission, size_t hostMissionUnits = 0)
    {
        CHECK(MCCoopIds::InForce());
        const std::map<int32_t, int32_t> missionParts = MissionComputerParts(mission);
        REQUIRE(!missionParts.empty());

        for (const auto& [partId, commander] : missionParts)
        {
            MCTest::Scope part(std::format("the mission's unit {}", partId));
            const std::shared_ptr<MCMover> mover = GetMoverFromPartId(MCCoopIds::FromScript(partId));
            REQUIRE(mover != nullptr);
            CHECK_EQ(mover->GetCommanderId(), MCCoopIds::GameCommander(commander));
        }

        for (int32_t player = 0; player < static_cast<int32_t>(CoopPlayers); player++)
        {
            MCTest::Scope commander(std::format("player commander {}", player));
            size_t units = 0;

            for (int32_t partId = MCMover::FirstPartId; partId < MCMover::EndPartId; partId++)
            {
                const std::shared_ptr<MCMover> mover = GetMoverFromPartId(partId);

                if (mover == nullptr || mover->GetCommanderId() != player)
                {
                    continue;
                }

                units++;
                const auto [row, col] = MCTestGame::CellAt(mover->GetPosition());
                CHECK(MCTestGame::CellPassable(row, col));
                std::cout << std::format("  player {}'s unit {} at ({:.0f}, {:.0f})\n", player, partId,
                                         mover->GetPosition().X, mover->GetPosition().Y);
            }

            CHECK_EQ(units, CoopChassis(player).size() + (player == 0 ? hostMissionUnits : 0));
        }
    }

    /// <summary>What a co-op two-game test plays after the load.</summary>
    enum class MCCoopPlay
    {
        /// <summary>Nothing more.</summary>
        Load,
        /// <summary>1-1 on the scripted orders, each game's messages sent at once.</summary>
        Scripted,
        /// <summary>1-1 on the scripted orders, some of each game's messages lost and some late (MakeLossy).</summary>
        Lossy,
        /// <summary>The campaign's seats and save only, to the planning (each game's own seat in it).</summary>
        Seats,
        /// <summary>The seats, then a logistics operation of the host's own and the guest's through the host.</summary>
        Orders,
        /// <summary>The host's kept campaign, the guest bringing a further-on copy of it: the host's played, then kept.</summary>
        Newer,
        /// <summary>The seats' first 'Mechs and MechWarriors changed on the host, then the load: fielded as changed.</summary>
        Fielded,
        /// <summary>1-1 then 1-2 from the campaign's deal, the results taken after each and the room on to the next.</summary>
        Campaign,
        /// <summary>1-1 from the campaign's deal, the host's game dropping in it; the guest hosts its copy.</summary>
        HostDrop,
        /// <summary>The host's resends of a unit with a hit held for the next update (ResendAct).</summary>
        Resend,
        /// <summary>Two 'Mechs' center torsos lost, one disabled and one blown apart on the host's game (DestructionAct).</summary>
        Destruction,
        /// <summary>A guest's 'Mech disabled and a pilot hurt on its game alone, then brought back (ReviveAct).</summary>
        Revive,
        /// <summary>Port-only ("The room and the door"): the load, the host's Preferences HARD and the guest's EASY.</summary>
        Difficulty,
        /// <summary>Port-only ("Between missions"): the seats, then the guest's moves on its planning screens.</summary>
        Screens,
        /// <summary>The same, both games switching between CLASSIC and MODERN as the other shops (F7).</summary>
        ScreensSwitched,
        /// <summary>The host's kept campaign, a save of more pieces than a player may hold unverified, the guest seated.</summary>
        BigSave,
        /// <summary>The host's kept campaign at 1-2, the guest's lance beside its one zone: where it starts.</summary>
        Beside,
        /// <summary>The host's digest and a later hit reaching the guest in one frame, two rounds running (DigestHitAct).</summary>
        DigestHit,
        /// <summary>The load, every seat's MechWarriors given their campaign's state on the host first (GiveSeatsCampaignPilots).</summary>
        Pilots,
        /// <summary>Port-only ("In the mission"): 1-1 paused, marked, resumed, struck from the pool, then aborted (PlayTogetherAsHost).</summary>
        Together,
        /// <summary>Port-only (co-op in CLASSIC): <see cref="Load"/> with both games' INTERFACE STYLE CLASSIC.</summary>
        ClassicLoad,
        /// <summary>Port-only (the r16 review): 1-1 won on the host, whose disk doesn't take the campaign's save.</summary>
        SaveBlocked,
        /// <summary>Port-only (the r16 review): the start, the guest's disk not taking its start file's profiles.</summary>
        ProfileBlocked,
        /// <summary>Port-only (the r16 review): the host's save spoilt on its way to the guest.</summary>
        SaveUnread,
        /// <summary>Port-only (the release 16 review): the seats, then seat states come while the guest's screen is busy.</summary>
        SeatSync,
        /// <summary>As <see cref="Newer"/>, the guest's copy played on apart with fewer saves: the host's serial higher.</summary>
        Apart,
        /// <summary>The host's kept campaign at its last mission, won.</summary>
        LastMission,
        /// <summary>1-1 from the campaign's deal, the guest leaving it; the host plays on.</summary>
        GuestLeaves,
        /// <summary>Port-only (co-op in CLASSIC): both games' repairs on CLASSIC's 'MECH BAY, by its mouse.</summary>
        ClassicRepairs,
        /// <summary>Port-only: 'Mechs with several copies of one weapon, some hit, taken out and put back before 1-1.</summary>
        Twins,
        /// <summary>Port-only (the 0.8.6 trial's playtest): 1-1 won, the guest's NEXT MISSION waiting for the host's.</summary>
        NextMission,
        /// <summary>As <see cref="NextMission"/> in CLASSIC, the guest choosing DONE: the host goes on, the guest back.</summary>
        NextMissionAlone,
        /// <summary>Port-only: 1-1 won, the host quitting the game on its results; the guest's DONE after it.</summary>
        HostQuits,
        /// <summary>Port-only: 1-1 won, the host's game dropping on the results without a word.</summary>
        HostDropsAtEnd,
        /// <summary>Port-only: 1-1 won, the guest quitting the game on its results; the host's NEXT MISSION after it.</summary>
        GuestQuits,
        /// <summary>As <see cref="NextMission"/>, the campaign the expansion, whose missions are named in capitals.</summary>
        Expansion,
        /// <summary>1-1's two buildings to capture and a vehicle, taken by one player or the other (CaptureAsHost).</summary>
        Capture,
        /// <summary>The host's kept campaign at 1-5, each player with a 'Mech in the third lance they share.</summary>
        ThirdLance,
    };

    constexpr std::array<std::string_view, 38> CoopPlayNames{"load",
                                                             "scripted",
                                                             "lossy",
                                                             "seats",
                                                             "orders",
                                                             "newer",
                                                             "fielded",
                                                             "campaign",
                                                             "host-drop",
                                                             "resend",
                                                             "destruction",
                                                             "revive",
                                                             "difficulty",
                                                             "screens",
                                                             "screens-switched",
                                                             "big-save",
                                                             "beside",
                                                             "digest-hit",
                                                             "pilots",
                                                             "together",
                                                             "classic-load",
                                                             "save-blocked",
                                                             "profile-blocked",
                                                             "save-unread",
                                                             "seat-sync",
                                                             "apart",
                                                             "last-mission",
                                                             "guest-leaves",
                                                             "classic-repairs",
                                                             "twins",
                                                             "next-mission",
                                                             "next-mission-alone",
                                                             "host-quits",
                                                             "host-drops-at-end",
                                                             "guest-quits",
                                                             "expansion",
                                                             "capture",
                                                             "third-lance"};

    /// <summary>Whether the guest of <paramref name="play"/> brings a copy of the host's campaign played on apart.</summary>
    bool BringsOwnCopy(MCCoopPlay play)
    {
        return play == MCCoopPlay::Newer || play == MCCoopPlay::Apart;
    }

    /// <summary>Whether <paramref name="play"/> is in CLASSIC on both games from their start.</summary>
    bool InClassic(MCCoopPlay play)
    {
        return play == MCCoopPlay::ClassicLoad || play == MCCoopPlay::ClassicRepairs;
    }

    /// <summary>
    /// Whether the host of <paramref name="play"/> is in CLASSIC from its start: both games' (InClassic), or the host's
    /// alone, as the 0.8.6 trial's playtest had it (the HP hosting in CLASSIC, the Mac's guest in MODERN).
    /// </summary>
    bool HostInClassic(MCCoopPlay play)
    {
        return InClassic(play) || play == MCCoopPlay::NextMissionAlone;
    }

    std::string_view NameOf(MCCoopPlay play)
    {
        return CoopPlayNames[static_cast<size_t>(play)];
    }

    MCCoopPlay PlayNamed(std::string_view name)
    {
        const auto found = std::ranges::find(CoopPlayNames, name);
        REQUIRE(found != CoopPlayNames.end());
        return static_cast<MCCoopPlay>(found - CoopPlayNames.begin());
    }

    /// <summary>The lossy run's lost messages, in percent of each game's, unless a run says another (MakeLossy).</summary>
    constexpr int32_t LossyLostPercent = 10;

    /// <summary>
    /// The lossy run's network, from here on: of this game's messages (guaranteed ones, verifies and resends too),
    /// <paramref name="lostPercent"/> in a hundred lost (one in ten unless given) and one in five held 50 to 300 ms,
    /// later ones passing it; the dice seeded by <paramref name="seed"/>.
    /// </summary>
    void MakeLossy(uint32_t seed, int32_t lostPercent = LossyLostPercent)
    {
        constexpr double Percent = 100.0;
        constexpr double LateShare = 0.2;
        constexpr uint32_t LeastLateMs = 50;
        constexpr uint32_t MostLateMs = 300;
        const double lostShare = lostPercent / Percent;
        const auto dice = std::make_shared<std::mt19937>(seed);
        MultiPlayer()->SessionManager->SendFault = [dice, lostShare](uint32_t, std::span<const uint8_t>)
        {
            const double roll = std::uniform_real_distribution<double>(0.0, 1.0)(*dice);

            if (roll < lostShare)
            {
                return MCSessionManager::MCSendFault{.Lost = true};
            }

            if (roll < lostShare + LateShare)
            {
                return MCSessionManager::MCSendFault{
                    .LateMs = std::uniform_int_distribution<uint32_t>(LeastLateMs, MostLateMs)(*dice)};
            }

            return MCSessionManager::MCSendFault{};
        };
    }

    /// <summary>The lossy run's dice: the host's and the guest's.</summary>
    constexpr uint32_t HostSeed = 1998;
    constexpr uint32_t GuestSeed = 2026;

    /// <summary>
    /// What this game's scripted run of 1-1 came to, and its units' and objectives' co-op digests at its end, a line
    /// each: the same on the host's game and the guest's.
    /// </summary>
    std::string Outcome(const MCScriptedRun& run)
    {
        std::string text;

        for (const MCObjectiveStep& step : run.Steps)
        {
            text += std::format("objective {} {}\n", step.Objective, step.Status);
        }

        text += std::format("result {}\nobjectives {:016x}\n", run.Result, MCMultiPlayer::CoopObjectivesDigest());

        // A game whose session ended has no roster left. The movers, then the train cars (co-op's units: their damage
        // states the cars' flags).
        for (size_t i = 0; MultiPlayer() != nullptr && i < MultiPlayer()->CoopUnitCount(); i++)
        {
            const std::optional<MCCoopUnitState> state = MultiPlayer()->CoopUnitState(i);

            if (!state.has_value())
            {
                text += std::format("unit {} gone\n", i);
                continue;
            }

            const std::shared_ptr<MCMover> mover = MultiPlayer()->RosterMover(static_cast<int32_t>(i));
            text += std::format(
                "unit {} {} status {} exists {} awake {} side {} pilot {} damage {} internal {} armor {} ({:08x})\n", i,
                mover != nullptr ? mover->IconName : std::string("car"), static_cast<int32_t>(state->Status),
                state->Exists, state->Awake, state->Alignment, state->PilotStatus,
                std::ranges::fold_left(state->DamageStates, 0, std::plus{}),
                std::ranges::fold_left(state->Internal, 0.0f, std::plus{}),
                std::ranges::fold_left(state->Armor, 0.0f, std::plus{}), MCCoopUnitDigest(*state));
        }

        return text;
    }

    /// <summary>The line before a guest's outcome: how many units and objectives' sets it asked the host for.</summary>
    std::string AskedLine(uint32_t asked)
    {
        return std::format("asked {}\n", asked);
    }

    /// <summary>
    /// The guest's operations through the host, after the host's own (its seat's state come): parts bought, more than
    /// the points pay for refused, one sold back, a MechWarrior the store doesn't offer (1-1's store offers none) not
    /// there, its 'Mech's MechWarrior out and HAWK aboard, the 'Mech out of the force and back, then out and sold (1-1's
    /// store has no 'Mech 2500 points pay for); each answered as single player's store and 'MECH BAY would, its seat the
    /// host's after each, the points as single player's prices say.
    /// </summary>
    void GuestOrders()
    {
        MCCoopSession& session = CoopSessionHeld();
        MCTwoGames::PlayTo("the host's own order", [&session] { return session.Revision >= 1; });
        uint16_t given = 0;
        const auto give = [&](std::optional<MCCoopAnswer> answer, MCCoopAnswer expected)
        {
            // Sent to the host, never done here.
            CHECK(!answer.has_value());
            ++given;
            MCTwoGames::PlayTo("the host's answer", [&] { return session.OrdersAnswered == given; });
            CHECK_EQ(session.LastAnswer, expected);
        };

        // Two of the last part of the store the points pay for; then more than they pay for, refused.
        const int32_t points = ResourcePoints;
        const std::vector<std::shared_ptr<MCLogInventoryItem>>& parts = GlobalLog()->PurchaseComponents->Items;
        const auto part =
            std::ranges::find_if(std::views::reverse(parts),
                                 [points](const std::shared_ptr<MCLogInventoryItem>& item)
                                 {
                                     return MCStore::MostParts(item->Count) >= 2 &&
                                            2 * MasterComponentList[item->MasterID].ResourcePoints <= points;
                                 });
        REQUIRE(part != std::views::reverse(parts).end());
        const uint8_t masterID = (*part)->MasterID;
        const int32_t each = MasterComponentList[masterID].ResourcePoints;
        give(MCCoopOrders::BuyParts(masterID, 2), MCCoopAnswer::Done);
        CHECK_EQ(ResourcePoints, points - 2 * each);
        const auto tooMany = static_cast<int16_t>(std::min(ResourcePoints / each + 1, 199));
        give(MCCoopOrders::BuyParts(masterID, tooMany), MCCoopAnswer::Refused);
        CHECK_EQ(ResourcePoints, points - 2 * each);
        MCInventoryList& spares = *GlobalLog()->ComponentInventory;
        const std::shared_ptr<MCLogInventoryItem> spare = spares.GetItemInfo(spares.GetIndexFromMasterID(masterID));
        REQUIRE(spare != nullptr);
        const int32_t salePrice = MCStore::Offer(*spare).Each;
        give(MCCoopOrders::SellParts(masterID, 1), MCCoopAnswer::Done);
        const int32_t afterParts = points - 2 * each + salePrice;
        CHECK_EQ(ResourcePoints, afterParts);
        give(MCCoopOrders::HirePilot(0), MCCoopAnswer::NotThere);
        CHECK_EQ(ResourcePoints, afterParts);

        // HUNTER out of the Commando, HAWK aboard.
        give(MCCoopOrders::PilotOut(0), MCCoopAnswer::Done);
        CHECK_EQ(CoopSeatText(), std::format("force Commando W/-; pilots HAWK, HUNTER; points {}", afterParts));
        const std::vector<std::shared_ptr<MCLogWarrior>>& pilots = GlobalLog()->WarriorList->Warriors;
        const auto hawk = std::ranges::find(pilots, std::string("HAWK"), &MCLogWarrior::Callsign);
        REQUIRE(hawk != pilots.end());
        give(MCCoopOrders::BoardPilot(static_cast<int16_t>(hawk - pilots.begin()), 0), MCCoopAnswer::Done);
        CHECK_EQ(CoopSeatText(), std::format("force Commando W/HAWK; pilots HUNTER; points {}", afterParts));

        // The 'Mech out of the force (HAWK freed) and back, then out and sold.
        give(MCCoopOrders::LeaveForce(MCCoopUnitKind::Mech, 0), MCCoopAnswer::Done);
        CHECK_EQ(CoopSeatText(), std::format("force ; pilots HAWK, HUNTER; points {}", afterParts));
        const std::vector<std::shared_ptr<MCLogMech>>& stored = GlobalLog()->MechList->Mechs;
        const auto commando = std::ranges::find(stored, std::string("Commando W"), &MCLogMech::FileName);
        REQUIRE(commando != stored.end());
        give(MCCoopOrders::JoinForce(MCCoopUnitKind::Mech, static_cast<int16_t>(commando - stored.begin())),
             MCCoopAnswer::Done);
        CHECK_EQ(CoopSeatText(), std::format("force Commando W/-; pilots HAWK, HUNTER; points {}", afterParts));
        give(MCCoopOrders::LeaveForce(MCCoopUnitKind::Mech, 0), MCCoopAnswer::Done);
        const std::vector<std::shared_ptr<MCLogMech>>& spareMechs = GlobalLog()->MechList->Mechs;
        const auto sold = std::ranges::find(spareMechs, std::string("Commando W"), &MCLogMech::FileName);
        REQUIRE(sold != spareMechs.end());
        const int32_t mechPrice = MCStore::Offer(**sold).Each;
        give(MCCoopOrders::SellMech(static_cast<int16_t>(sold - spareMechs.begin())), MCCoopAnswer::Done);
        CHECK_EQ(CoopSeatText(), std::format("force ; pilots HAWK, HUNTER; points {}", afterParts + mechPrice));
        CHECK(GlobalLog()->MechList->Mechs.empty());
        std::cout << std::format("  the guest bought two {} at {}, sold one at {}, and its Commando at {}\n",
                                 MasterComponentList[masterID].Name, each, salePrice, mechPrice);
    }

    /// <summary>A MechWarrior's skills' places (MCLogWarrior::Skills, MCMechWarrior::SkillRank).</summary>
    constexpr size_t PilotingSkill = 0;
    constexpr size_t GunnerySkill = 3;
    /// <summary>
    /// The fielded test's change to each seat's force's first 'Mech: its MechWarrior's piloting and gunnery set (START0's
    /// are lower), and armour cut from each of its locations.
    /// </summary>
    constexpr char FieldedPiloting = 66;
    constexpr char FieldedGunnery = 71;
    constexpr uint8_t ArmourCut = 3;

    /// <summary>
    /// The host: seat <paramref name="seat"/>'s force's first 'Mech and its MechWarrior changed as the fielded test
    /// says, on the seat (this game's own in its planning, another's put in), and the seat's state sent; the 'Mech's
    /// armour left.
    /// </summary>
    float ChangeSeatsFirstMech(MCCoopSession& session, size_t seat)
    {
        float armour = 0.0f;

        {
            std::optional<MCCoopSeatInUse> inUse;

            if (session.OwnSeatIn != seat)
            {
                inUse.emplace(session.Campaign.Seats[seat].Company);
            }

            const MCLogistics& logistics = *GlobalLog();
            REQUIRE(!logistics.ForceMechList->Mechs.empty());
            MCLogMech& mech = *logistics.ForceMechList->Mechs.front();
            std::shared_ptr<MCLogWarrior> pilot;
            REQUIRE_EQ(logistics.AssignedWarriorList->GetWarriorInfo(mech.PilotIndex, pilot), 0);
            pilot->Skills[PilotingSkill] = FieldedPiloting;
            pilot->Skills[GunnerySkill] = FieldedGunnery;
            // (Both as a save after a mission reads: the mission's start skills, the damage it arrived with.)
            pilot->StartingSkills = pilot->Skills;

            for (MCLogMech::ArmorPoints& location : mech.Armor)
            {
                location.CurArmor = location.CurArmor > ArmourCut ? location.CurArmor - ArmourCut : 0;
                armour += location.CurArmor;
            }

            mech.TakeArrivalState();

            std::cout << std::format("  seat {}'s {} and {}: piloting {}, gunnery {}, armour {:.0f}\n", seat,
                                     mech.FileName, pilot->Callsign, static_cast<int32_t>(FieldedPiloting),
                                     static_cast<int32_t>(FieldedGunnery), armour);
        }

        session.SeatChanged(seat);
        return armour;
    }

    /// <summary>Whether this game's seat's first 'Mech's MechWarrior is as the fielded test changes it.</summary>
    bool OwnFirstMechChanged()
    {
        const MCLogistics& logistics = *GlobalLog();
        std::shared_ptr<MCLogWarrior> pilot;
        return !logistics.ForceMechList->Mechs.empty() &&
               logistics.AssignedWarriorList->GetWarriorInfo(logistics.ForceMechList->Mechs.front()->PilotIndex,
                                                             pilot) == 0 &&
               pilot->Skills[PilotingSkill] == FieldedPiloting && pilot->Skills[GunnerySkill] == FieldedGunnery;
    }

    /// <summary>
    /// The twins test's: the hits each copy of one weapon has on a seat's first 'Mech (its only weapon), in their order;
    /// and once the guest's player has taken out the first two.
    /// </summary>
    constexpr std::array<uint8_t, 4> TwinHits = {0, 3, 0, 4};
    const std::vector<uint8_t> TwinHitsLeft = {0, 4};

    /// <summary>The weapon with no ammunition that weighs the least.</summary>
    uint8_t LightestEnergyWeapon()
    {
        std::optional<uint8_t> lightest;

        for (size_t id = 0; id < MasterComponentList.size(); id++)
        {
            if (const auto part = static_cast<uint8_t>(id);
                MasterComponentList[id].Form == MCComponentForm::WeaponEnergy &&
                (!lightest.has_value() || MCMechBay::FittedTons(part) < MCMechBay::FittedTons(*lightest)))
            {
                lightest = part;
            }
        }

        REQUIRE(lightest.has_value());
        return *lightest;
    }

    /// <summary>GlobalLog()'s force's first 'Mech's copies of its one weapon, as its payload lists them.</summary>
    std::vector<MCMechBay::MCFittedCopy> TwinsOf(const MCLogistics& logistics)
    {
        if (logistics.ForceMechList->Mechs.empty())
        {
            return {};
        }

        std::vector<MCMechBay::MCFittedCopy> copies = MCMechBay::FittedCopies(*logistics.ForceMechList->Mechs.front());
        std::erase_if(copies, [weapon = LightestEnergyWeapon()](const MCMechBay::MCFittedCopy& copy)
                      { return copy.Item->MasterID != weapon; });
        return copies;
    }

    /// <summary>The hits each of <see cref="TwinsOf"/>'s copies has.</summary>
    std::vector<uint8_t> HitsOfTwins()
    {
        std::vector<uint8_t> hits;
        std::ranges::transform(TwinsOf(*GlobalLog()), std::back_inserter(hits),
                               [](const MCMechBay::MCFittedCopy& copy) { return copy.Copy->Hits; });
        return hits;
    }

    /// <summary>
    /// The host: seat <paramref name="seat"/>'s first 'Mech armed with <see cref="TwinHits"/>' copies of one weapon
    /// alone, on the seat (this game's own in its planning, another's put in), and the seat's state sent.
    /// </summary>
    void GiveSeatTwins(MCCoopSession& session, size_t seat)
    {
        {
            std::optional<MCCoopSeatInUse> inUse;

            if (session.OwnSeatIn != seat)
            {
                inUse.emplace(session.Campaign.Seats[seat].Company);
            }

            REQUIRE(!GlobalLog()->ForceMechList->Mechs.empty());
            MCLogMech& mech = *GlobalLog()->ForceMechList->Mechs.front();

            MCTestGame::StripFitted(mech);

            for (size_t copy = 0; copy < TwinHits.size(); copy++)
            {
                REQUIRE(MCMechBay::Fit(mech, LightestEnergyWeapon()));
            }

            const std::vector<MCMechBay::MCFittedCopy> twins = TwinsOf(*GlobalLog());
            REQUIRE_EQ(twins.size(), TwinHits.size());

            for (size_t copy = 0; copy < twins.size(); copy++)
            {
                twins[copy].Copy->Hits = TwinHits[copy];
            }
        }

        session.SeatChanged(seat);
    }

    /// <summary>
    /// This game's first 'Mech's copy <paramref name="copy"/> of its one weapon picked up, and put down again: among the
    /// spares (<paramref name="toSpares"/>), else back in the 'Mech, as a drag let go of off the spares.
    /// </summary>
    void PickUpTwin(size_t copy, bool toSpares)
    {
        MCLogMech& mech = *GlobalLog()->ForceMechList->Mechs.front();
        const std::vector<MCMechBay::MCFittedCopy> twins = TwinsOf(*GlobalLog());
        REQUIRE(copy < twins.size());
        const auto taken =
            MCPlanningActions::TakeOut(mech, *twins[copy].Item, static_cast<uint8_t>(twins[copy].Copy->ItemNum));
        REQUIRE((taken.has_value() && taken->has_value()));

        if (!toSpares)
        {
            REQUIRE(MCPlanningActions::PutBack(mech, **taken).has_value());
            return;
        }

        std::shared_ptr<MCLogInventoryItem> spare;
        static_cast<void>(MCPlanningActions::ToSpares(**taken, spare));
    }

    /// <summary>The armour mission unit <paramref name="mover"/> has left, all its locations'.</summary>
    float ArmourLeft(MCMover& mover)
    {
        const MCCoopUnitState state = MCCoopStateOf(mover, 0);
        return std::ranges::fold_left(state.Armor, 0.0f, std::plus{});
    }

    /// <summary>Where co-op unit <paramref name="unit"/> starts: its part's place as the mission loaded it.</summary>
    MCVector3D StartOf(const MCCoopFielded& unit)
    {
        REQUIRE(Scenario() != nullptr);
        REQUIRE((unit.Part >= 1 && static_cast<size_t>(unit.Part) < Scenario()->Parts.size()));
        const std::array<float, 3>& at = Scenario()->Parts[static_cast<size_t>(unit.Part)].Position;
        return MCVector3D(at[0], at[1], at[2]);
    }

    /// <summary>Where each unit of a lance beside the mission's zones starts, by its number: "part x y" a line.</summary>
    std::string BesideSeen()
    {
        std::string seen;

        for (const MCCoopFielded& unit : CoopSessionHeld().Fielded)
        {
            if (unit.Beside)
            {
                const MCVector3D at = StartOf(unit);
                seen += std::format("{} {:.1f} {:.1f}\n", unit.PartId, at.X, at.Y);
            }
        }

        return seen;
    }

    /// <summary>
    /// The units the mission fields from the seats (MCCoopSession::Fielded), a line each: whose and which, its numbers,
    /// and what the mission made of it: its unit's commander, its MechWarrior's callsign, piloting and gunnery, and its
    /// armour.
    /// </summary>
    std::string FieldedSeen()
    {
        std::string seen;

        for (const MCCoopFielded& unit : CoopSessionHeld().Fielded)
        {
            const std::shared_ptr<MCMover> mover = GetMoverFromPartId(unit.PartId);
            REQUIRE(mover != nullptr);
            const std::shared_ptr<MCMechWarrior> pilot = mover->GetPilot();
            REQUIRE(pilot != nullptr);
            seen += std::format(
                "seat {} {} {} part {} warrior {} id {} commander {} ({}): {} {} piloting {} gunnery {} "
                "armour {:.0f}\n",
                unit.Seat, unit.Kind == MCCoopUnitKind::Mech ? "mech" : "vehicle", unit.Unit, unit.Part, unit.Warrior,
                unit.PartId, unit.Commander, mover->GetCommanderId(), unit.Name, pilot->Callsign,
                pilot->SkillRank[PilotingSkill], pilot->SkillRank[GunnerySkill], ArmourLeft(*mover));
        }

        return seen;
    }

    /// <summary>
    /// This game's co-op start file ("bridge") and the profiles it wrote for the units it fields (each 'Mech's and its
    /// MechWarrior's), every line naming a unit's ControlType left out (the host's and a guest's differ): the same on
    /// every game.
    /// </summary>
    std::string StartFileSeen()
    {
        constexpr std::string_view StartFile = "bridge";
        constexpr std::string_view ControlTypeKey = "ControlType";
        std::string text;
        const auto add = [&text, ControlTypeKey](const std::string& name)
        {
            MCFile file;
            REQUIRE_EQ(file.Open(GamePath(SaveTempPath, name, ".fit")), NO_ERR);
            std::vector<uint8_t> bytes(file.FileSize());
            file.Read(bytes);
            text += std::format("-- {}\n", name);

            for (const auto line :
                 std::string_view(reinterpret_cast<const char*>(bytes.data()), bytes.size()) | std::views::split('\n'))
            {
                if (const std::string_view said(line.begin(), line.end()); !said.contains(ControlTypeKey))
                {
                    text += std::format("{}\n", said);
                }
            }
        };

        add(std::string(StartFile));

        for (const MCCoopFielded& unit : CoopSessionHeld().Fielded)
        {
            add(std::format("part{}", unit.Part));

            if (unit.Kind == MCCoopUnitKind::Mech)
            {
                add(std::format("warr{:04}", unit.Part));
            }
        }

        return text;
    }

    /// <summary>
    /// The answer to a co-op operation (<paramref name="give"/>, MCCoopOrders'): the host's here, a guest's once the host
    /// has answered it.
    /// </summary>
    MCCoopAnswer Give(const std::function<std::optional<MCCoopAnswer>()>& give)
    {
        MCCoopSession& session = CoopSessionHeld();
        const uint16_t answered = session.OrdersAnswered;

        if (const std::optional<MCCoopAnswer> answer = give(); answer.has_value())
        {
            return *answer;
        }

        MCTwoGames::PlayTo("the host's answer", [&session, answered] { return session.OrdersAnswered != answered; });
        return session.LastAnswer;
    }

    /// <summary>A co-op operation (<paramref name="give"/>) given and done.</summary>
    void GiveDone(const std::function<std::optional<MCCoopAnswer>()>& give)
    {
        REQUIRE_EQ(Give(give), MCCoopAnswer::Done);
    }

    /// <summary>Whether single player won't drop <paramref name="mech"/> for its damage (its engine, a location destroyed).</summary>
    bool DamagedOutOfDrop(const MCLogMech& mech)
    {
        const MCDeploy::MCRefusal refusal = MCDeploy::CantDrop(mech);
        return refusal == MCDeploy::MCRefusal::EngineDamaged || refusal == MCDeploy::MCRefusal::LocationDestroyed;
    }

    /// <summary>
    /// REPAIR ALL through its order (a guest's through the host, its seat sent back) on each of this player's force
    /// 'Mechs single player won't drop for their damage, each said.
    /// </summary>
    void RepairUndroppable(int32_t player)
    {
        // By place, the lists read again each time: a guest's seat comes back from the host after each order, new.
        for (size_t at = 0; at < GlobalLog()->ForceMechList->Mechs.size(); at++)
        {
            if (!DamagedOutOfDrop(*GlobalLog()->ForceMechList->Mechs[at]))
            {
                continue;
            }

            const std::string name = GlobalLog()->ForceMechList->Mechs[at]->MechName;
            const auto mech = static_cast<int16_t>(at);
            GiveDone([mech] { return MCCoopOrders::RepairMech(MCCoopBayList::Force, mech); });
            std::cout << std::format("  player {} repaired its {}: {}; points {}\n", player, name, CoopSeatDetail(),
                                     ResourcePoints);
        }
    }

    /// <summary>Each of this player's force 'Mechs without a MechWarrior boarded by the healthiest spare one, while there's one.</summary>
    void BoardSpares(int32_t player)
    {
        for (size_t at = 0; at < GlobalLog()->ForceMechList->Mechs.size(); at++)
        {
            const std::vector<std::shared_ptr<MCLogWarrior>>& pilots = GlobalLog()->WarriorList->Warriors;

            if (GlobalLog()->ForceMechList->Mechs[at]->PilotIndex >= 0 || pilots.empty())
            {
                continue;
            }

            const auto pilot =
                static_cast<int16_t>(std::ranges::max_element(pilots, {}, &MCLogWarrior::Health) - pilots.begin());
            const std::string callsign = pilots[static_cast<size_t>(pilot)]->Callsign;
            const auto mech = static_cast<int16_t>(at);
            GiveDone([pilot, mech] { return MCCoopOrders::BoardPilot(pilot, mech); });
            std::cout << std::format("  player {}'s {} boarded its force 'Mech {}: {}\n", player, callsign, at,
                                     CoopSeatDetail());
        }
    }

    /// <summary>
    /// This player's 'Mechs made droppable as a player makes them in the 'MECH BAY: REPAIR ALL on each force 'Mech
    /// single player won't drop for its damage; with none droppable still, each stored 'Mech so damaged put back in
    /// the force (the bay works on the force's alone) and repaired; then each force 'Mech without a MechWarrior
    /// boarded.
    /// </summary>
    void RepairForTheDrop(int32_t player)
    {
        RepairUndroppable(player);

        if (DroppableUnits().empty())
        {
            // From the list's end: each joining takes its 'Mech out of the list, the places before it kept.
            for (size_t at = GlobalLog()->MechList->Mechs.size(); at-- > 0;)
            {
                if (DamagedOutOfDrop(*GlobalLog()->MechList->Mechs[at]))
                {
                    const auto spare = static_cast<int16_t>(at);
                    GiveDone([spare] { return MCCoopOrders::JoinForce(MCCoopUnitKind::Mech, spare); });
                }
            }

            RepairUndroppable(player);
        }

        BoardSpares(player);
    }

    /// <summary>The cheapest of the store's <paramref name="goods"/> this player can have; none when there's none.</summary>
    template <class T, class TCanHave, class TPrice>
    std::optional<int16_t> CheapestInStore(const std::vector<std::shared_ptr<T>>& goods, const TCanHave& canHave,
                                           const TPrice& price)
    {
        std::optional<size_t> cheapest;

        for (size_t at = 0; at < goods.size(); at++)
        {
            if (goods[at] != nullptr && canHave(*goods[at]) &&
                (!cheapest.has_value() || price(*goods[at]) < price(*goods[*cheapest])))
            {
                cheapest = at;
            }
        }

        return cheapest.transform([](size_t at) { return static_cast<int16_t>(at); });
    }

    /// <summary>
    /// The store's cheapest of <paramref name="goods"/> had by <paramref name="order"/>; false when there's none. The two
    /// players buy from one store at the same moment: one the other got first is refused, as it is for players, and the
    /// next cheapest is ordered once the store is told without it. The goods are asked for anew each time, as the store's
    /// lists are made again with what the host tells.
    /// </summary>
    template <class TGoods, class TCanHave, class TPrice, class TOrder>
    bool OrderCheapest(const TGoods& goods, const TCanHave& canHave, const TPrice& price, const TOrder& order)
    {
        // The host tells what it bought itself at most every quarter of a second.
        constexpr std::chrono::milliseconds StoreTold{500};
        constexpr int32_t MostTries = 4;

        for (int32_t tried = 0; tried < MostTries; tried++)
        {
            const std::optional<int16_t> cheapest = CheapestInStore(goods(), canHave, price);

            if (!cheapest.has_value())
            {
                return false;
            }

            const MCCoopAnswer answer = Give([&] { return order(*cheapest); });

            if (answer == MCCoopAnswer::Done)
            {
                return true;
            }

            std::cout << std::format("  an order refused ({}): the other player may have had it first\n",
                                     static_cast<int32_t>(answer));
            const auto told = std::chrono::steady_clock::now() + StoreTold;
            MCTwoGames::PlayTo("the store as it is now", [told] { return std::chrono::steady_clock::now() >= told; });
        }

        REQUIRE(false);
        return false;
    }

    /// <summary>
    /// The store's cheapest 'Mech the points pay for bought, put in the force and boarded by the healthiest spare
    /// MechWarrior, one hired first when none is spare; the store's cheapest vehicle where there's no such 'Mech or
    /// MechWarrior; each through its order.
    /// </summary>
    void BuyForTheDrop(int32_t player)
    {
        MCLogistics& logistics = *GlobalLog();
        constexpr auto CanBuy = [](const auto& goods) { return MCStore::WhyNotBuy(goods) == MCStore::MCRefusal::None; };

        if (logistics.WarriorList->Warriors.empty())
        {
            OrderCheapest(
                [&logistics]() -> const auto& { return logistics.PurPilotList->Pilots; }, [](const MCPurPilotData& hire)
                { return MCStore::WhyNotHire(hire) == MCStore::MCRefusal::None; }, [](const MCPurPilotData& hire)
                { return hire.Cost; }, [](int16_t pilot) { return MCCoopOrders::HirePilot(pilot); });
        }

        const bool hasMech =
            !logistics.WarriorList->Warriors.empty() &&
            OrderCheapest([&logistics]() -> const auto& { return logistics.PurMechList->Mechs; }, CanBuy,
                          [](const MCPurMech& goods) { return goods.Variants[goods.CurVariant]->Cost; },
                          [&logistics](int16_t mech)
                          {
                              return MCCoopOrders::BuyMechs(
                                  mech, logistics.PurMechList->Mechs[static_cast<size_t>(mech)]->CurVariant, 1);
                          });

        if (hasMech)
        {
            const std::vector<std::shared_ptr<MCLogMech>>& spares = logistics.MechList->Mechs;
            const auto spare = std::ranges::find_if(spares, [](const std::shared_ptr<MCLogMech>& bought)
                                                    { return !DamagedOutOfDrop(*bought); });
            REQUIRE(spare != spares.end());
            const auto spareIndex = static_cast<int16_t>(spare - spares.begin());
            GiveDone([spareIndex] { return MCCoopOrders::JoinForce(MCCoopUnitKind::Mech, spareIndex); });
            BoardSpares(player);
        }
        else
        {
            const bool hasVehicle =
                OrderCheapest([&logistics]() -> const auto& { return logistics.PurVehicleList->Vehicles; }, CanBuy,
                              [](const MCPurVehicle& goods) { return goods.Data->Cost; },
                              [](int16_t vehicle) { return MCCoopOrders::BuyVehicles(vehicle, 1); });

            if (!hasVehicle)
            {
                std::cout << std::format("  nothing to buy: {}; points {}\n", CoopSeatDetail(), ResourcePoints);
            }

            REQUIRE(hasVehicle);
            REQUIRE(!logistics.VehicleList->Vehicles.empty());
            GiveDone([] { return MCCoopOrders::JoinForce(MCCoopUnitKind::Vehicle, 0); });
        }

        std::cout << std::format("  player {} bought a unit for the mission: {}\n", player, CoopSeatDetail());
    }

    /// <summary>
    /// This player's force for a co-op campaign mission after the first, made at the briefing as a player makes it: the
    /// 'Mechs single player won't drop (a damaged engine, a location destroyed) repaired in the 'MECH BAY
    /// (<see cref="RepairForTheDrop"/>); only when that makes none droppable, the store's cheapest 'Mech bought (<see
    /// cref="BuyForTheDrop"/>). How many it drops: as many as it fielded in 1-1, fewer when it has fewer.
    /// </summary>
    size_t CampaignForce(int32_t player)
    {
        MCTwoGames::PlayTo("the briefing", [] { return MCCampaignMenu::Shown(); });

        if (DroppableUnits().empty())
        {
            RepairForTheDrop(player);
        }

        if (DroppableUnits().empty())
        {
            BuyForTheDrop(player);
        }

        const size_t units = std::min(CoopChassis(player).size(), DroppableUnits().size());

        if (units == 0)
        {
            std::cout << std::format("  no unit to drop: {}\n", CoopSeatDetail());
        }

        REQUIRE(units > 0);
        return units;
    }

    /// <summary>
    /// The seat in GlobalLog() as the 'MECH BAY's orders change it, to compare between the games: each force 'Mech with
    /// its engine's hits, its armour and internal structure left and its MechWarrior, the stored 'Mechs, the spare
    /// MechWarriors and the points.
    /// </summary>
    std::string SeatForceText()
    {
        const MCLogistics& logistics = *GlobalLog();
        std::string text = "force:";

        for (const std::shared_ptr<MCLogMech>& mech : logistics.ForceMechList->Mechs)
        {
            std::shared_ptr<MCLogWarrior> pilot;
            logistics.AssignedWarriorList->GetWarriorInfo(mech->PilotIndex, pilot);
            text += std::format(" {} (engine hits {}, armour {}, structure {}, {})", mech->FileName,
                                MCMechBay::EngineOf(*mech)->Hits, MCMechBay::Points(mech->Armor, false),
                                MCMechBay::Points(mech->Internals, false), pilot != nullptr ? pilot->Callsign : "-");
        }

        text += "; bay:";

        for (const std::shared_ptr<MCLogMech>& mech : logistics.MechList->Mechs)
        {
            text += std::format(" {}", mech->FileName);
        }

        text += "; spare:";

        for (const std::shared_ptr<MCLogWarrior>& pilot : logistics.WarriorList->Warriors)
        {
            text += std::format(" {}", pilot->Callsign);
        }

        return text + std::format("; points {}", ResourcePoints);
    }

    /// <summary>What a co-op seat holds that a mission's results change, as the host's game holds it.</summary>
    /// <summary>A MechWarrior's skills and skill points.</summary>
    using MCPilotSkills =
        std::pair<std::array<char, MCLogWarrior::NumSkills>, std::array<float, MCLogWarrior::NumSkills>>;

    struct MCSeatHeld
    {
        int32_t Points = 0;
        /// <summary>Each MechWarrior's skills and skill points, by callsign.</summary>
        std::map<std::string, MCPilotSkills> Pilots;
        /// <summary>Its spare components' counts, by master id, and its spare 'Mechs' names.</summary>
        std::map<uint8_t, int32_t> Parts;
        std::multiset<std::string> Bay;
    };

    /// <summary>Seat <paramref name="seat"/> as the host's game holds it (its own in the planning, another's put in).</summary>
    MCSeatHeld SeatHeld(MCCoopSession& session, size_t seat)
    {
        std::optional<MCCoopSeatInUse> inUse;

        if (session.OwnSeatIn != seat)
        {
            inUse.emplace(session.Campaign.Seats[seat].Company);
        }

        const MCLogistics& logistics = *GlobalLog();
        MCSeatHeld held{.Points = ResourcePoints};

        for (const MCLogWarriorList* list : {logistics.WarriorList.get(), logistics.AssignedWarriorList.get()})
        {
            for (const std::shared_ptr<MCLogWarrior>& pilot : list->Warriors)
            {
                held.Pilots[pilot->Callsign] = {pilot->Skills, pilot->SkillPoints};
            }
        }

        for (const std::shared_ptr<MCLogInventoryItem>& item : logistics.ComponentInventory->Items)
        {
            if (const int32_t count = logistics.ComponentInventory->GetItemCount(item->MasterID); count != 0)
            {
                held.Parts[item->MasterID] = count;
            }
        }

        for (const std::shared_ptr<MCLogMech>& mech : logistics.MechList->Mechs)
        {
            held.Bay.insert(mech->MechName);
        }

        return held;
    }

    /// <summary>Every seat as the host's game holds it.</summary>
    std::vector<MCSeatHeld> SeatsHeld(MCCoopSession& session)
    {
        std::vector<MCSeatHeld> seats;

        for (size_t seat = 0; seat < session.Campaign.Seats.size(); seat++)
        {
            seats.push_back(SeatHeld(session, seat));
        }

        return seats;
    }

    /// <summary>
    /// Whether this game is in its room again after a co-op mission, in <paramref name="session"/>, the one the mission was
    /// played in: from the menus as from a launcher, nobody leaves it (SPEC-coop.md, "After the mission").
    /// </summary>
    bool InRoomKept(const std::shared_ptr<MCFidpSession>& session)
    {
        const std::shared_ptr<MCMultiPlayer> game = MultiPlayer();
        return session != nullptr && GlobalLog() != nullptr && game != nullptr && game->InMission == 0 &&
               game->SessionManager->CurrentSession() == session && MCTestGuest::InRoom();
    }

    /// <summary>
    /// The host's checks of a co-op mission's results, the campaign saved after it (the room open again): as the rules
    /// say from the seats before it (<paramref name="before"/>) and its deal's turn: each seat's points its own plus its
    /// share of the earnings (split evenly among the finishers); each salvaged 'Mech in the seat of the unit that
    /// disabled it; the parts and the rest dealt in turn from the deal's turn; the turn a seat on; a MechWarrior's skills
    /// changed only if its seat fielded it.
    /// </summary>
    void CheckAfterMission(MCCoopSession& session, const std::vector<MCSeatHeld>& before, uint32_t turn,
                           int32_t mission)
    {
        REQUIRE(session.AfterMission.has_value());
        const MCCoopAfterMission& after = *session.AfterMission;
        const size_t seats = session.Campaign.Seats.size();
        CHECK(after.Applied);
        CHECK_EQ(after.Mission, mission);
        CHECK_EQ(after.DealTurn, turn);
        std::cout << std::format("  mission {}: result {}, {} points among {} finishers from the deal's turn {}\n",
                                 mission, after.Result, after.Earned, after.Finishers.size(), after.DealTurn);

        if (!after.Won)
        {
            // A loss keeps nothing, as single player's: the campaign at the same mission, the deal's turn and every
            // seat as they were.
            CHECK_EQ(session.Campaign.Mission, mission);
            CHECK_EQ(session.Campaign.DealTurn, turn);
            const std::vector<MCSeatHeld> now = SeatsHeld(session);

            for (size_t seat = 0; seat < seats; seat++)
            {
                CHECK_EQ(now[seat].Points, before[seat].Points);
            }

            return;
        }

        CHECK_EQ(session.Campaign.Mission, mission + 1);
        CHECK_EQ(session.Campaign.DealTurn, static_cast<uint32_t>((turn + 1) % seats));
        CHECK_EQ(after.Finishers, (std::vector<size_t>{0, 1}));
        CHECK_EQ(std::ranges::fold_left(after.Shares, 0, std::plus{}), after.Earned);
        CHECK_EQ(after.Shares, MCCoopCampaign::SplitEarnings(after.Earned, after.Finishers, seats, turn));
        const std::vector<MCSeatHeld> now = SeatsHeld(session);
        std::vector<size_t> inTurn;
        std::vector<std::map<uint8_t, int32_t>> partsGiven(seats);
        std::vector<std::multiset<std::string>> mechsGiven(seats);

        for (const MCCoopDealt& dealt : after.Dealt)
        {
            std::cout << std::format("  seat {} given {} {} (disabler {}{})\n", dealt.Seat,
                                     std::to_underlying(dealt.Kind), dealt.What, dealt.Disabler,
                                     dealt.Callsign.empty() ? "" : ", with " + dealt.Callsign);

            if (dealt.Kind == MCCoopDealt::MCKind::SalvagedMech)
            {
                // To the seat of the unit whose hit disabled it.
                const MCOptionalRef<const MCCoopFielded> disabler = session.FieldedPart(dealt.Disabler);
                REQUIRE(disabler.has_value());
                CHECK_EQ(disabler->get().Seat, dealt.Seat);
            }
            else
            {
                inTurn.push_back(dealt.Seat);
            }

            if (dealt.Kind == MCCoopDealt::MCKind::Part)
            {
                partsGiven[dealt.Seat][dealt.MasterId]++;
            }
            else
            {
                mechsGiven[dealt.Seat].insert(dealt.What);
            }
        }

        CHECK_EQ(inTurn, MCCoopCampaign::DealInTurn(after.Finishers, turn, inTurn.size()));
        std::set<std::string> fieldedBy;

        for (size_t seat = 0; seat < seats; seat++)
        {
            MCTest::Scope scope(std::format("seat {} after mission {}", seat, mission));
            const int32_t paid = before[seat].Points + after.Shares[seat];
            // (A seat left with nothing to field, its one vehicle spent, is given the points for a unit: MCCoopTopUp.)
            CHECK((now[seat].Points == paid || (CampaignOnPackage() && now[seat].Points > paid)));

            for (const auto& [id, count] : partsGiven[seat])
            {
                CHECK_EQ(now[seat].Parts.contains(id) ? now[seat].Parts.at(id) : 0,
                         (before[seat].Parts.contains(id) ? before[seat].Parts.at(id) : 0) + count);
            }

            for (const std::string& name : mechsGiven[seat])
            {
                CHECK(now[seat].Bay.count(name) >= before[seat].Bay.count(name) + mechsGiven[seat].count(name));
            }

            // A MechWarrior's experience changes on its own seat alone, and only if that seat fielded it.
            size_t changed = 0;

            for (const auto& [callsign, skills] : before[seat].Pilots)
            {
                const auto still = now[seat].Pilots.find(callsign);

                if (still == now[seat].Pilots.end() || still->second == skills)
                {
                    continue;
                }

                changed++;
                const bool fielded = std::ranges::any_of(session.Fielded, [&](const MCCoopFielded& unit)
                                                         { return unit.Seat == seat && unit.Callsign == callsign; });
                CHECK(fielded);
            }

            std::cout << std::format("  seat {}: {} -> {} points (share {}), {} MechWarriors' skills changed\n", seat,
                                     before[seat].Points, now[seat].Points, after.Shares[seat], changed);
            std::optional<MCCoopSeatInUse> inUse;

            if (session.OwnSeatIn != seat)
            {
                inUse.emplace(session.Campaign.Seats[seat].Company);
            }

            std::cout << std::format("    {}\n", CoopSeatDetail());
        }
    }

    /// <summary>
    /// The salvage this game's co-op results list, a line each, whose it is first: in one order, so two games' compare
    /// (each lists its own player's first).
    /// </summary>
    std::string SalvageShown()
    {
        const MCOptionalRef<MCResultsScreen> results = MCResultsMenu::Screen();
        REQUIRE(results.has_value());
        std::vector<std::string> lines;
        std::string whose;

        for (const MCResultsScreen::MCSalvageRow& row : results->get().Salvage())
        {
            whose = row.Head.empty() ? whose : row.Head;
            CHECK(!whose.empty());
            lines.push_back(std::format("{}: {}, {}\n", whose, row.Name, row.Note));
        }

        // CLASSIC's, wreck by wreck: what's whole aboard one is the same on every game.
        for (const MCSalvageLines::MCLine& line : results->get().Wrecks())
        {
            if (line.Kind == MCSalvageLines::MCKind::Player)
            {
                whose = line.Text;
            }
            else if (line.Kind != MCSalvageLines::MCKind::Blank)
            {
                lines.push_back(std::format("{}: {}\n", whose, line.Text));
            }
        }

        std::ranges::sort(lines);
        std::string text;

        for (const std::string& line : lines)
        {
            text += line;
        }

        return text;
    }

    /// <summary>
    /// A co-op mission's results on this game (<paramref name="result"/>), the campaign's as single player's are: the
    /// objectives listed, the tonnage bonus after them when a win earned one, what the mission gave every player and no
    /// match's places, and a line for each of this game's seat's fielded 'Mechs' MechWarriors alone. The RP they show
    /// earned.
    /// </summary>
    int32_t CheckCoopResults(const MCCoopSession& session, uint32_t result, int32_t played)
    {
        const MCOptionalRef<MCResultsScreen> results = MCResultsMenu::Screen();
        REQUIRE(results.has_value());
        const MCResultsScreen& screen = *results;
        // Headed as single player's: the operation and the mission's number in it, no room's name.
        const MCSaves::MCSave save = MCSaves::Unsaved(MCSaves::MCCampaign::Original, played, 0);
        REQUIRE(save.Read);
        CHECK(
            screen.Eyebrow().starts_with(std::format(MCResultsMenu::EyebrowFormat, save.Operation, save.Mission, "")));
        CHECK(screen.Places().empty());
        CHECK_EQ(screen.Salvage().size(), session.Given.has_value() ? session.Given->size() : 0);
        CHECK(session.Given.has_value() == (result >= MissionWonFrom));
        CHECK(!screen.Objectives().empty());
        const MCObjectiveList& objectives = Scenario()->Objectives;
        const MCScenarioObjective& bonus = objectives[objectives.Count()];
        const bool bonusEarned =
            result >= MissionWonFrom && bonus.Type == MCScenarioObjective::TonnageBonus && bonus.Points > 0;
        CHECK_EQ(std::ranges::count(screen.Objectives(), std::string(MCResultsMenu::BonusHead),
                                    &MCResultsScreen::MCObjectiveRow::Head),
                 bonusEarned ? 1 : 0);
        std::set<std::string> fielded;

        for (const MCCoopFielded& unit : session.Fielded)
        {
            const std::shared_ptr<MCMechWarrior> pilot =
                MCMissionLogisticsBridge::ScenarioWarrior(static_cast<uint32_t>(unit.Warrior));
            const auto mech =
                pilot != nullptr ? std::static_pointer_cast<MCMover>(LockObject(pilot->Vehicle)) : nullptr;

            if (unit.Kind == MCCoopUnitKind::Mech && session.OwnSeat() == unit.Seat && mech != nullptr &&
                mech->GetAwake() != 0)
            {
                fielded.insert(pilot->Callsign);
            }
        }

        std::set<std::string> lines;

        for (const MCMissionPilotResult& line : screen.Results().Pilots)
        {
            const std::shared_ptr<MCMechWarrior> pilot = line.Warrior.lock();
            REQUIRE(pilot != nullptr);
            lines.insert(pilot->Callsign);
        }

        CHECK((!fielded.empty() || CampaignOnPackage()));
        CHECK(lines == fielded);
        return screen.Results().ResourcePointsEarned;
    }

    /// <summary>
    /// A co-op mission's briefing heading (<paramref name="read"/>), single player's: the campaign's mission
    /// <paramref name="played"/>'s operation and number in it, and its briefing's title as single player's names it.
    /// </summary>
    void CheckCoopHeading(const MCCampaignMenu::MCMissionRead& read, int32_t played)
    {
        const MCSaves::MCSave save = MCSaves::Unsaved(MCSaves::MCCampaign::Original, played, 0);
        REQUIRE(save.Read);
        CHECK_EQ(read.Operation, save.Operation);
        CHECK_EQ(read.Mission, save.Mission);
        const std::string path = GlobalLog()->BriefingTextPath;
        const std::string file = path.substr(path.find_last_of("\\/") + 1);
        CHECK_EQ(read.Title, MCMissionNames::Title(file, MCSmuti::ReadFile(path), ""));
    }

    /// <summary>The mission's fielded 'Mechs' MechWarriors' skills (their ranks) and skill points, by seat and callsign.</summary>
    using MCFieldedSkills = std::map<std::pair<size_t, std::string>, MCPilotSkills>;

    MCFieldedSkills FieldedBattleSkills(const MCCoopSession& session)
    {
        MCFieldedSkills skills;

        for (const MCCoopFielded& unit : session.Fielded)
        {
            if (unit.Kind != MCCoopUnitKind::Mech)
            {
                continue;
            }

            const std::shared_ptr<MCMechWarrior> pilot =
                MCMissionLogisticsBridge::ScenarioWarrior(static_cast<uint32_t>(unit.Warrior));
            REQUIRE(pilot != nullptr);
            MCPilotSkills& held = skills[{unit.Seat, unit.Callsign}];

            for (size_t skill = 0; skill < MCLogWarrior::NumSkills; skill++)
            {
                held.first[skill] = static_cast<char>(static_cast<int32_t>(pilot->SkillRank[skill]));
                held.second[skill] = pilot->SkillPoints[skill];
            }
        }

        return skills;
    }

    /// <summary>The mission's fielded 'Mechs' MechWarriors' ranks, by seat and callsign.</summary>
    using MCFieldedRanks = std::map<std::pair<size_t, std::string>, int32_t>;

    MCFieldedRanks FieldedRanks(const MCCoopSession& session)
    {
        MCFieldedRanks ranks;

        for (const MCCoopFielded& unit : session.Fielded)
        {
            if (unit.Kind == MCCoopUnitKind::Mech)
            {
                const std::shared_ptr<MCMechWarrior> pilot =
                    MCMissionLogisticsBridge::ScenarioWarrior(static_cast<uint32_t>(unit.Warrior));
                REQUIRE(pilot != nullptr);
                ranks[{unit.Seat, unit.Callsign}] = static_cast<int8_t>(pilot->Rank);
            }
        }

        return ranks;
    }

    /// <summary>A results card as the campaign test compares them: its name, each skill's value and gain, a promotion.</summary>
    std::string CardLine(const MCResultsScreen::MCPilotCard& card)
    {
        std::string line = std::format("{}:", card.Name);

        for (const MCResultsScreen::MCSkill& skill : card.Skills)
        {
            line += std::format(" {} {}{}", skill.Name, skill.Value, skill.Gain);
        }

        return card.Promoted ? line + " promoted" : line;
    }

    /// <summary><paramref name="cards"/>' lines (CardLine) in order, one a line.</summary>
    std::string CardsText(std::vector<std::string> cards)
    {
        std::ranges::sort(cards);
        std::string text;

        for (const std::string& card : cards)
        {
            text += card + "\n";
        }

        return text;
    }

    /// <summary>A results page as the tests compare them: its name, then its cards (CardsText).</summary>
    std::string PageText(std::string_view name, std::string_view cards)
    {
        return std::format("{}\n{}", name, cards);
    }

    /// <summary>
    /// This game's results screen's pages (PageText): Port-only (the 0.8.6 trial's playtest), a co-op mission's every
    /// player's, this game's own first.
    /// </summary>
    std::vector<std::string> PagesShown()
    {
        const MCOptionalRef<MCResultsScreen> results = MCResultsMenu::Screen();
        REQUIRE(results.has_value());
        std::vector<std::string> pages;

        for (const MCResultsScreen::MCPilotPage& page : results->get().Pages())
        {
            std::vector<std::string> cards;

            for (const MCResultsScreen::MCPilotCard& card : page.Cards)
            {
                cards.push_back(CardLine(card));
            }

            pages.push_back(PageText(page.Name, CardsText(std::move(cards))));
        }

        return pages;
    }

    /// <summary>
    /// NEXT MISSION right of DONE after a co-op mission, and the one main button, which Enter presses (the user's, 24 Dec).
    /// </summary>
    void CheckNextMissionLeads(const MCResultsScreen& results)
    {
        CHECK(results.RematchLeads());
        Rml::Element* rematch = MCRemadeTest::Find(results, "rematch");
        Rml::Element* done = MCRemadeTest::Find(results, "move-on");
        REQUIRE(rematch != nullptr);
        REQUIRE(done != nullptr);
        CHECK(rematch->IsClassSet("main"));
        CHECK(!done->IsClassSet("main"));
        CHECK(rematch->GetAbsoluteLeft() > done->GetAbsoluteLeft());
    }

    /// <summary>
    /// The same results in CLASSIC, by F7, and back: every player's name on a tab over the pilots' boxes, a tab's page its
    /// player's MechWarriors; the salvage under each player's name (with <c>--shots</c> saved as <paramref name="shot"/>).
    /// </summary>
    void CheckClassicCoopResults(const MCCoopSession& session, const std::string& shot)
    {
        const MCTest::Scope scope(shot);
        const MCOptionalRef<MCResultsScreen> shown = MCResultsMenu::Screen();
        REQUIRE(shown.has_value());
        MCResultsScreen& results = *shown;
        const auto press = [](SDL_Scancode key)
        {
            MCScreenInput::RealKey(key);
            MCTwoGames::PacedFrame();
            MCTwoGames::PacedFrame();
        };

        const auto writes = [&results](std::string_view words)
        {
            const MCOptionalRef<MCResultsClassic> classic = results.Classic();
            REQUIRE(classic.has_value());
            return std::ranges::contains(classic->get().Seen().Words, words);
        };

        press(SDL_SCANCODE_F7);
        CheckNextMissionLeads(results);
        MCScreenInput::SaveWindowShot(shot);

        for (size_t page = 0; page < results.Pages().size(); ++page)
        {
            CHECK_EQ(results.PageShown(), page);
            // (The players' names head their pages, where there's more than this game's own.)
            CHECK((results.Pages().size() < session.Campaign.Seats.size() ||
                   std::ranges::all_of(session.Campaign.Seats,
                                       [&writes](const auto& seat) { return writes(seat.Name); })));
            CHECK(std::ranges::all_of(results.Pages()[page].Cards, [&writes](const MCResultsScreen::MCPilotCard& card)
                                      { return writes(card.Name); }));
            press(SDL_SCANCODE_C);
        }

        CHECK_EQ(results.PageShown(), size_t{0});
        press(SDL_SCANCODE_F7);
        CHECK(!results.Classic().has_value());
    }

    /// <summary>The cards this game's results screen shows, its pages in order (PagesShown).</summary>
    std::string CardsShown()
    {
        std::string text;

        for (const std::string& page : PagesShown())
        {
            text += page;
        }

        return text;
    }

    /// <summary>
    /// The cards seat <paramref name="seat"/>'s results show by this game's (the host's) MechWarriors (CardsText): each
    /// fielded 'Mech's that woke, its skills and rank from the mission's start (<paramref name="started"/>,
    /// <paramref name="startedRanks"/>) to its results (<paramref name="ended"/>, <paramref name="endedRanks"/>).
    /// </summary>
    std::string CardsOf(const MCCoopSession& session, size_t seat, const MCFieldedSkills& started,
                        const MCFieldedSkills& ended, const MCFieldedRanks& startedRanks,
                        const MCFieldedRanks& endedRanks)
    {
        std::vector<std::string> cards;

        for (const MCCoopFielded& unit : session.Fielded)
        {
            const std::shared_ptr<MCMechWarrior> pilot =
                MCMissionLogisticsBridge::ScenarioWarrior(static_cast<uint32_t>(unit.Warrior));
            const auto mech =
                pilot != nullptr ? std::static_pointer_cast<MCMover>(LockObject(pilot->Vehicle)) : nullptr;

            if (unit.Kind != MCCoopUnitKind::Mech || unit.Seat != seat || mech == nullptr || mech->GetAwake() == 0)
            {
                continue;
            }

            const std::pair<size_t, std::string> key{unit.Seat, unit.Callsign};
            REQUIRE(started.contains(key));
            REQUIRE(ended.contains(key));
            MCResultsScreen::MCPilotCard card{.Name = pilot->Callsign,
                                              .Promoted = startedRanks.at(key) < endedRanks.at(key)};

            for (size_t at = 0; at < ResultsSkillOrder.size(); at++)
            {
                const auto skill = static_cast<size_t>(ResultsSkillOrder[at]);
                const auto was = static_cast<int32_t>(started.at(key).first[skill]);
                const auto now = static_cast<int32_t>(ended.at(key).first[skill]);
                card.Skills.push_back({.Name = std::string(MCResultsMenu::SkillNames[at]),
                                       .Value = std::to_string(now),
                                       .Gain = now > was ? std::format("+{}", now - was) : std::string()});
            }

            cards.push_back(CardLine(card));
        }

        return CardsText(std::move(cards));
    }

    /// <summary>
    /// The campaign test's experience: each fielded 'Mech's MechWarrior given its gunnery's rank in skill points more,
    /// so a won mission's results raise its gunnery (MCCoopSession::GiveExperience, single player's skill-ups) whatever
    /// its battle earns.
    /// </summary>
    void GiveFieldedExperience(const MCCoopSession& session)
    {
        for (const MCCoopFielded& unit : session.Fielded)
        {
            if (unit.Kind == MCCoopUnitKind::Mech)
            {
                const std::shared_ptr<MCMechWarrior> pilot =
                    MCMissionLogisticsBridge::ScenarioWarrior(static_cast<uint32_t>(unit.Warrior));
                REQUIRE(pilot != nullptr);
                pilot->SkillPoints[GunnerySkill] += pilot->SkillRank[GunnerySkill];
            }
        }
    }

    /// <summary>
    /// The host's check of a won co-op mission's MechWarriors, the campaign saved after it (MCCoopSession::Gather,
    /// MCMissionLogisticsBridge::CoopSeatResultsWriter and MissionResultsWarriorProfileWriter, the seat read back):
    /// each fielded 'Mech's MechWarrior went into the mission with its seat's skills (<paramref name="before"/>, against
    /// its battle pilot's at the start, <paramref name="started"/>), and its seat holds those skills plus what it earned
    /// (its battle pilot's at the results, its skill-ups given, <paramref name="ended"/>, less its start) and its skill
    /// points left at the
    /// results; each one's gunnery risen (GiveFieldedExperience). One killed in the mission has left its seat.
    /// </summary>
    void CheckPilotsEarned(MCCoopSession& session, const std::vector<MCSeatHeld>& before,
                           const MCFieldedSkills& started, const MCFieldedSkills& ended)
    {
        const std::vector<MCSeatHeld> now = SeatsHeld(session);
        const auto ranks = [](const std::array<char, MCLogWarrior::NumSkills>& skills)
        {
            std::array<int32_t, MCLogWarrior::NumSkills> each{};
            std::ranges::transform(skills, each.begin(), [](char skill) { return static_cast<int32_t>(skill); });
            return each;
        };

        size_t checked = 0;

        for (const auto& [key, end] : ended)
        {
            const auto& [seat, callsign] = key;
            MCTest::Scope scope(std::format("seat {}'s {}", seat, callsign));
            REQUIRE(seat < before.size());
            REQUIRE(started.contains(key));
            REQUIRE(before[seat].Pilots.contains(callsign));

            if (!now[seat].Pilots.contains(callsign))
            {
                std::cout << std::format("  seat {}'s {} killed in the mission\n", seat, callsign);
                continue;
            }

            const MCPilotSkills& pre = before[seat].Pilots.at(callsign);
            const MCPilotSkills& start = started.at(key);
            const MCPilotSkills& post = now[seat].Pilots.at(callsign);
            CHECK_EQ(ranks(start.first), ranks(pre.first));
            // Its skills before the mission plus what it earned in it.
            std::array<int32_t, MCLogWarrior::NumSkills> earned = ranks(pre.first);

            for (size_t skill = 0; skill < MCLogWarrior::NumSkills; skill++)
            {
                earned[skill] += ranks(end.first)[skill] - ranks(start.first)[skill];
            }

            CHECK_EQ(ranks(post.first), earned);
            CHECK_EQ(post.second, end.second);
            CHECK(post.first[GunnerySkill] > pre.first[GunnerySkill]);
            checked++;
            std::cout << std::format(
                "  seat {}'s {}: gunnery {} -> {}, piloting {} -> {}\n", seat, callsign,
                static_cast<int32_t>(pre.first[GunnerySkill]), static_cast<int32_t>(post.first[GunnerySkill]),
                static_cast<int32_t>(pre.first[PilotingSkill]), static_cast<int32_t>(post.first[PilotingSkill]));
        }

        CHECK((checked > 0 || CampaignOnPackage()));
    }

    /// <summary>Packet file image <paramref name="image"/>'s packets, unpacked; none when it doesn't open.</summary>
    std::vector<std::string> ImagePackets(std::span<const uint8_t> image)
    {
        MCPacketFile file;
        std::vector<std::string> packets;

        if (file.OpenImage("a seat's image", {image.begin(), image.end()}) != NO_ERR)
        {
            return packets;
        }

        for (int32_t packet = 0; packet < file.GetNumPackets(); packet++)
        {
            file.SeekPacket(packet);
            std::vector<uint8_t> bytes(static_cast<size_t>(std::max(file.GetPacketSize(), 0)));
            file.ReadPacket(packet, bytes);
            packets.emplace_back(bytes.begin(), bytes.end());
        }

        return packets;
    }

    /// <summary>
    /// For a failure's log: packet <paramref name="packet"/>'s lines that differ, the guest's then the host's, after the
    /// one before them (what a block's second line is of).
    /// </summary>
    void SayLinesDiffering(size_t packet, std::string_view guests, std::string_view hosts)
    {
        constexpr size_t MostLines = 12;
        const auto lines = [](std::string_view text)
        {
            std::vector<std::string_view> split;

            for (const auto line : text | std::views::split('\n'))
            {
                split.emplace_back(line.begin(), line.end());
            }

            return split;
        };

        const std::vector<std::string_view> guestLines = lines(guests);
        const std::vector<std::string_view> hostLines = lines(hosts);
        std::cout << std::format("    packet {} differs ({} lines and {})\n", packet, guestLines.size(),
                                 hostLines.size());
        size_t said = 0;

        for (size_t line = 0; line < std::max(guestLines.size(), hostLines.size()) && said < MostLines; line++)
        {
            const std::string_view guest = line < guestLines.size() ? guestLines[line] : "";
            const std::string_view host = line < hostLines.size() ? hostLines[line] : "";

            if (guest != host)
            {
                std::cout << std::format("      line {}, after \"{}\": \"{}\" and \"{}\"\n", line,
                                         line > 0 && line <= guestLines.size() ? guestLines[line - 1] : "", guest,
                                         host);
                said++;
            }
        }
    }

    void SaySaveDifference(std::span<const uint8_t> guests, std::span<const uint8_t> hosts, std::string_view first,
                           std::string_view second)
    {
        for (const auto& [whose, save] : {std::pair{first, guests}, std::pair{second, hosts}})
        {
            if (const std::expected<MCCoopCopy, std::string> facts = MCCoopCampaign::Facts(save); facts.has_value())
            {
                std::cout << std::format("  the {} save: serial {}, mission {} ({}), planet {}, {} seats\n", whose,
                                         facts->Serial, facts->Mission, facts->Scenario, facts->Planet,
                                         facts->Names.size());
            }
            else
            {
                std::cout << std::format("  the {} save isn't read: {}\n", whose, facts.error());
            }
        }

        // Every seat's image, then each opening's (a player's still to join).
        const auto seats = [](const MCCoopImages& images)
        {
            std::vector<std::vector<uint8_t>> all = images.Seats;
            std::ranges::copy(images.Openings, std::back_inserter(all));
            return all;
        };

        const auto guestSeats = MCCoopCampaign::Images(guests).transform(seats);
        const auto hostSeats = MCCoopCampaign::Images(hosts).transform(seats);

        if (!guestSeats.has_value() || !hostSeats.has_value())
        {
            return;
        }

        for (size_t seat = 0; seat < std::min(guestSeats->size(), hostSeats->size()); seat++)
        {
            const bool same = (*guestSeats)[seat] == (*hostSeats)[seat];
            std::cout << std::format("  seat {}'s images: {} bytes and {}, {}\n", seat, (*guestSeats)[seat].size(),
                                     (*hostSeats)[seat].size(), same ? "the same" : "differing");

            if (same)
            {
                continue;
            }

            const std::vector<std::string> guestPackets = ImagePackets((*guestSeats)[seat]);
            const std::vector<std::string> hostPackets = ImagePackets((*hostSeats)[seat]);
            std::cout << std::format("    {} packets and {}\n", guestPackets.size(), hostPackets.size());

            for (size_t packet = 0; packet < std::min(guestPackets.size(), hostPackets.size()); packet++)
            {
                if (guestPackets[packet] != hostPackets[packet])
                {
                    SayLinesDiffering(packet, guestPackets[packet], hostPackets[packet]);
                }
            }
        }
    }

    /// <summary>
    /// The mission ended on the host's game (its script runs there alone) as a big win, its objectives met as its script
    /// meets them (every game told, before the end), the result sent so every game ends, as the match tests end a match
    /// their script doesn't.
    /// </summary>
    void EndOnHostAsWin()
    {
        const MCObjectiveList& objectives = Scenario()->Objectives;

        for (int32_t i = 0; i < objectives.Count(); i++)
        {
            static_cast<void>(
                MCAblEffects::Make({.Routine = MCAblRoutineKey::SetObjectiveStatus,
                                    .Integers = {i, static_cast<int32_t>(MCScenarioObjective::Succeeded)}}));
        }

        MultiPlayer()->SendCoopEffects();
        ScenarioResult = MissionWonBig;
        MultiPlayer()->SendEndScenario(static_cast<int32_t>(ScenarioResult));
    }

    /// <summary>
    /// The mission ended on the host's game as a loss, the result sent so every game ends (<see cref="EndOnHostAsWin"/>).
    /// </summary>
    void EndOnHostAsLoss()
    {
        ScenarioResult = MissionLost;
        MultiPlayer()->SendEndScenario(static_cast<int32_t>(ScenarioResult));
    }

    /// <summary>
    /// How long the campaign test's first round plays 1-1 before the host ends it as a loss, in the mission's seconds:
    /// so that every run plays a lost mission again (REPLAY MISSION), the campaign kept at its start.
    /// </summary>
    constexpr float CampaignLostRoundSeconds = 30.0f;

    /// <summary>
    /// The host: the campaign test's first round, 1-1 on the scripted orders for <see cref="CampaignLostRoundSeconds"/>,
    /// then ended on the host as a loss (<see cref="EndOnHostAsLoss"/>), unless it has ended by then.
    /// </summary>
    MCScriptedRun PlayLostRound(MCTestGuest::PeerProcess& ann)
    {
        MCScriptedRun run = PlayScripted(MCTwoGames::PacedFrame,
                                         [&ann] { return ann.Ended() || ScenarioTime >= CampaignLostRoundSeconds; });

        if (run.Result == 0)
        {
            std::cout << "  the first round played its seconds: ended on the host as a loss\n";
            EndOnHostAsLoss();
            run.Result = ScenarioResult;
        }

        return run;
    }

    /// <summary>
    /// How long the campaign test plays 1-2, in the mission's seconds: its lances dropped and on their way, which is all
    /// the test's checks of the second mission need (its results' rules, the skills, both games' saves). Played to its
    /// cap, 1-2 ended at 1500 s on the host's word all the same, nothing salvaged or dealt (9 Dec), in six minutes.
    /// </summary>
    constexpr float CampaignSecondMissionSeconds = 60.0f;
    /// <summary>The same with the players' units mended (SweepMendedOption): long enough to destroy some and salvage.</summary>
    constexpr float CampaignMendedSeconds = 150.0f;

    /// <summary>
    /// The host: plays 1-2 on the scripted orders for <see cref="CampaignSecondMissionSeconds"/>; unless it has ended by
    /// then, ended on the host's game as a big win (<see cref="EndOnHostAsWin"/>). 1-2's script decides an objective
    /// only while it's undecided, so marking them met wouldn't end it, and its time run out ends it as a loss, which
    /// keeps nothing to compare. Said which it was.
    /// </summary>
    MCScriptedRun PlayCampaignMission(MCTestGuest::PeerProcess& ann)
    {
        const float seconds =
            MCTest::Option(SweepMendedOption).has_value() ? CampaignMendedSeconds : CampaignSecondMissionSeconds;
        MCScriptedRun run =
            PlayScripted(MCTwoGames::PacedFrame, [&ann, seconds] { return ann.Ended() || ScenarioTime >= seconds; });

        if (run.Result != 0)
        {
            std::cout << std::format("  the mission ended on its own: result {}\n", run.Result);
            return run;
        }

        std::cout << "  the mission played its seconds: ended on the host as a big win, its objectives met\n";
        EndOnHostAsWin();
        run.Result = ScenarioResult;
        return run;
    }

    /// <summary>
    /// The guest's part of the campaign test, round by round until the campaign has played 1-1 and 1-2 (a lost one
    /// played again): the first from the campaign's deal, saying after each its result and its save once it holds the
    /// host's after the mission; then in the host's room until its test ends.
    /// </summary>
    void PlayCampaignAsGuest(const std::filesystem::path& folder)
    {
        for (size_t round = 0;
             round < MostCampaignRounds && std::cmp_less(CoopSessionHeld().Campaign.Mission, MissionsInARow); round++)
        {
            if (round == 0)
            {
                IntoTheCoopMission(1);
            }
            else
            {
                // The force made, the seat as this game holds it said: the host's copy of it must be the same.
                const size_t units = CampaignForce(1);
                MCTwoGames::Say(folder / std::format("{}{}", CoopGuestForceFile, round), SeatForceText());
                IntoTheMission(units, {});
            }

            // The save the mission started from, its force made (a force's orders can make a newer one).
            const uint32_t serial = CoopSessionHeld().Campaign.Serial;
            const int32_t played = CoopSessionHeld().Campaign.Mission;

            MCScriptedRun run =
                PlayScripted(MCTwoGames::PacedFrame, [] { return std::filesystem::exists(MCTwoGames::HostEnded); });

            // On until the host ends the mission (PlayCampaignMission).
            if (run.Result == 0)
            {
                MCTwoGames::PlayTo("the host's end of the mission", [] { return ScenarioResult != 0; });
                run.Result = ScenarioResult;
            }

            // Its results its own seat's (CheckCoopResults), said before its result, so they're up while it checks.
            MCTwoGames::PlayTo("the results", [] { return Mission()->ResultsUp(); });
            MCTwoGames::Say(folder / std::format("{}{}", CoopGuestCardsFile, round), CardsShown());
            MCTwoGames::Say(folder / std::format("{}{}", CoopGuestEarnedFile, round),
                            std::format("{}", CheckCoopResults(CoopSessionHeld(), run.Result, played)));
            MCTwoGames::Say(folder / std::format("{}{}", CoopGuestSalvageFile, round), SalvageShown());
            MCTwoGames::Say(folder / std::format("{}{}", CoopGuestResultFile, round), std::format("{}", run.Result));
            // The host's rematch (REPLAY MISSION after a loss): back in its room, the same session, the campaign's save
            // after the mission taken: a newer one after a win, the same after a loss, which keeps nothing.
            const std::shared_ptr<MCFidpSession> matchRoom = MultiPlayer()->SessionManager->CurrentSession();
            const bool won = run.Result >= MissionWonFrom;
            MCTwoGames::PlayTo("the host's save after the mission",
                               [serial, won, &matchRoom]
                               {
                                   const uint32_t now = CoopSessionHeld().Campaign.Serial;
                                   // (Read, not only told of: a loss's save is the one held before.)
                                   return HoldsHostsCampaign() && (won ? now > serial : now == serial) &&
                                          InRoomKept(matchRoom) &&
                                          GlobalLog()->CurrentMission == CoopSessionHeld().Campaign.Mission;
                               });
            SayBytes(folder / std::format("{}{}", CoopGuestAfterFile, round), CoopSaveMade());
        }

        // Back in the room after the last mission until the host has seen it seated (the next mission's file checked on
        // this game too) and compared the saves: leaving sooner would hold the host's room on its check.
        MCTwoGames::PlayTo("the host's test's end", [] { return std::filesystem::exists(MCTwoGames::HostEnded); });
    }

    /// <summary>
    /// The host's part of the campaign test, the room's first planning begun, round by round: 1-1 lost after its first
    /// seconds (<see cref="PlayLostRound"/>), played again to its end, then 1-2, a lost one played again; after each, the
    /// room again in the same session (NEXT MISSION, or REPLAY MISSION after a loss) at the campaign's mission, the guest back in its seat,
    /// both games' saves byte for byte the same, and the results as the rules say (<see cref="CheckAfterMission"/>).
    /// </summary>
    void PlayCampaignAsHost(const std::filesystem::path& folder, MCTestGuest::PeerProcess& ann)
    {
        MCCoopSession& session = CoopSessionHeld();
        MCSessionManager& manager = *MultiPlayer()->SessionManager;

        for (size_t round = 0; std::cmp_less(session.Campaign.Mission, MissionsInARow); round++)
        {
            REQUIRE(round < MostCampaignRounds);
            const int32_t played = session.Campaign.Mission;
            MCTest::Scope scope(std::format("campaign round {}, mission {}", round, played));
            const uint32_t turn = session.Campaign.DealTurn;
            // The seats before it, as the planning holds them, every player's force made.
            MCTwoGames::PlayTo("the briefing", [] { return MCCampaignMenu::Shown(); });
            CheckCoopHeading(MCCampaignMenu::ReadMission(), played);
            size_t units = CoopChassis(0).size();

            if (round > 0)
            {
                units = CampaignForce(0);
                const std::filesystem::path guestForce = folder / std::format("{}{}", CoopGuestForceFile, round);
                MCTwoGames::PlayTo("the guest's force",
                                   [&guestForce, &ann] { return std::filesystem::exists(guestForce) || ann.Ended(); });

                // The guest's seat after its orders, as its game holds it (the seat states the host sent it) and as
                // this game does.
                const std::shared_ptr<MCFidpPlayer> guest = MCTestGuest::PlayerNamed(CoopGuestName);
                REQUIRE(guest != nullptr);
                const std::optional<size_t> guestSeat = session.Campaign.SeatOf(guest->Id);
                REQUIRE(guestSeat.has_value());
                std::string hostsView;

                {
                    const MCCoopSeatInUse inUse(session.Campaign.Seats[*guestSeat].Company);
                    hostsView = SeatForceText();
                }

                CHECK_EQ(WordsSaid(guestForce), hostsView);
            }

            const std::vector<MCSeatHeld> before = SeatsHeld(session);
            IntoTheMission(units, {});
            // The save the mission started from, every force made (a force's orders can make a newer one).
            const uint32_t serial = session.Campaign.Serial;
            const MCFieldedSkills started = FieldedBattleSkills(session);
            const MCFieldedRanks startedRanks = FieldedRanks(session);
            GiveFieldedExperience(session);

            const MCScriptedRun run = round == 0 ? PlayLostRound(ann)
                                      : played == 0 && !MCTest::Option(SweepMendedOption).has_value()
                                          ? PlayScripted(MCTwoGames::PacedFrame, [&ann] { return ann.Ended(); })
                                          : PlayCampaignMission(ann);
            REQUIRE(run.Result != 0);
            std::cout << std::format("  campaign mission {} ended {} at {:.0f} s\n", played, run.Result, ScenarioTime);
            const std::filesystem::path guestResult = folder / std::format("{}{}", CoopGuestResultFile, round);
            MCTwoGames::PlayTo("the guest's result",
                               [&guestResult, &ann] { return std::filesystem::exists(guestResult) || ann.Ended(); });
            CHECK_EQ(WordsSaid(guestResult), std::format("{}", run.Result));

            // NEXT MISSION (REMATCH's place: a co-op room's way on with everyone, REPLAY MISSION after a loss; no
            // player chooses alone) from the results: the guest told, the room again in its session at the campaign's mission.
            MCTwoGames::PlayTo("the results", [] { return Mission()->ResultsUp() && MCRoomEnd::OffersRematch(); });
            const int32_t earned = CheckCoopResults(session, run.Result, played);
            const MCFieldedSkills ended = FieldedBattleSkills(session);
            // Port-only (the 0.8.6 trial's review): the guest's results showed its MechWarriors' gains and promotions as
            // this game gave them (its own battle, which counts none of the guest's hits nor this test's experience,
            // gives less).
            // Port-only (the 0.8.6 trial's playtest): every player's MechWarriors on each player's, a page each under
            // the player's name, their own first.
            const MCFieldedRanks endedRanks = FieldedRanks(session);
            const std::string guestCards = CardsOf(session, 1, started, ended, startedRanks, endedRanks);
            const std::string hostCards = CardsOf(session, 0, started, ended, startedRanks, endedRanks);
            CHECK((!guestCards.empty() || CampaignOnPackage()));
            CHECK((!hostCards.empty() || CampaignOnPackage()));
            const std::string guestPage = PageText(session.Campaign.Seats[1].Name, guestCards);
            const std::string hostPage = PageText(session.Campaign.Seats[0].Name, hostCards);
            // (Another player's who sent vehicles alone has no page.)
            CHECK_EQ(WordsSaid(folder / std::format("{}{}", CoopGuestCardsFile, round)),
                     guestPage + (hostCards.empty() ? "" : hostPage));
            CHECK_EQ(CardsShown(), hostPage + (guestCards.empty() ? "" : guestPage));
            // Who got which salvage, the same on both.
            CHECK_EQ(WordsSaid(folder / std::format("{}{}", CoopGuestSalvageFile, round)), SalvageShown());
            std::cout << std::format("  salvage listed on both games:\n{}", SalvageShown());
            // The screen as its counts end, for a look at it (--shots).
            MCResultsMenu::Screen()->get().Skip();
            MCTwoGames::PacedFrame();
            MCScreenInput::SaveWindowShot(std::format("coop_results_{}", round));
            CheckClassicCoopResults(session, std::format("coop_results_classic_{}", round));
            CHECK(!MCRoomEnd::OffersRematchAll());
            const MCOptionalRef<MCResultsScreen> results = MCResultsMenu::Screen();
            REQUIRE(results.has_value());
            CHECK(results->get().RematchShown());
            CheckNextMissionLeads(*results);
            CHECK_EQ(results->get().RematchWord(), std::string(MCMissionEnd::Lost() ? MCResultsMenu::ReplayMissionWord
                                                                                    : MCResultsMenu::NextMissionWord));
            const std::shared_ptr<MCFidpSession> matchRoom = manager.CurrentSession();
            MCRoomEnd::Rematch();
            MCTwoGames::PlayTo("the room again", [&matchRoom] { return InRoomKept(matchRoom); });
            MCTwoGames::PlayTo("the guest back and seated",
                               []
                               {
                                   return MCTestGuest::PlayerNamed(CoopGuestName) != nullptr &&
                                          GlobalLog()->Room.CanStart && MCTestGuest::DialogText().empty();
                               });

            // A win's save is a newer one; a loss keeps the one before it.
            if (session.AfterMission.has_value() && session.AfterMission->Won)
            {
                CHECK(session.Campaign.Serial > serial);
            }
            else
            {
                CHECK_EQ(session.Campaign.Serial, serial);
            }

            CHECK_EQ(session.Campaign.SeatOf(manager.MyPlayerID), std::optional<size_t>(0));
            CHECK_EQ(session.Campaign.SeatOf(MCTestGuest::PlayerNamed(CoopGuestName)->Id), std::optional<size_t>(1));
            CheckAfterMission(session, before, turn, played);

            if (session.AfterMission.has_value() && session.AfterMission->Won)
            {
                CheckPilotsEarned(session, before, started, ended);
                // Each game's results showed the share its seat was paid.
                REQUIRE_EQ(session.AfterMission->Shares.size(), size_t{2});
                CHECK_EQ(earned, session.AfterMission->Shares[0]);
                CHECK((earned > 0 || CampaignOnPackage()));
                CHECK_EQ(WordsSaid(folder / std::format("{}{}", CoopGuestEarnedFile, round)),
                         std::format("{}", session.AfterMission->Shares[1]));
            }

            // Every game's copy of the save the same, the host's kept.
            const std::filesystem::path guestSave = folder / std::format("{}{}", CoopGuestAfterFile, round);
            MCTwoGames::PlayTo("the guest's save after the mission",
                               [&guestSave, &ann] { return std::filesystem::exists(guestSave) || ann.Ended(); });
            const std::vector<uint8_t> hostSave = CoopSaveMade();
            const std::vector<uint8_t> guestsSave = BytesSaid(guestSave);
            CHECK(guestsSave == hostSave);

            if (guestsSave != hostSave)
            {
                SaySaveDifference(guestsSave, hostSave);
            }

            const std::expected<std::vector<uint8_t>, std::string> kept = MCCoopCampaign::ReadCopy(session.Campaign.Id);
            CHECK((kept.has_value() && *kept == hostSave));

            if (std::cmp_less(session.Campaign.Mission, MissionsInARow))
            {
                const MCGuiHandle<MCRoomScreen> screen = RoomScreen();
                REQUIRE(screen);
                MCTwoGames::PlayTo("BEGIN PLANNING", [&screen] { return screen->Seen().CanBegin; });
                screen->PressBegin();
            }
        }
    }

    /// <summary>The file a guest says in whether it left the match (and the dialog it was left with) or played on.</summary>
    constexpr std::string_view CoopGuestLeftFile = "guest-left";
    /// <summary>The guest's word when it left the match, before the dialog's words.</summary>
    constexpr std::string_view LeftWord = "left: ";

    /// <summary>Whether this game is in no session (it left the match).</summary>
    bool OutOfTheSession()
    {
        return MultiPlayer() == nullptr || MultiPlayer()->SessionManager->CurrentSession() == nullptr;
    }

    /// <summary>
    /// The guest's word on its way into the match (<see cref="CoopGuestLeftFile"/>): it left (out of the session, the
    /// dialog it shows), or it went on into <paramref name="went"/>.
    /// </summary>
    void SayLeftOr(const std::filesystem::path& folder, std::string_view went)
    {
        MCTwoGames::Say(folder / CoopGuestLeftFile, OutOfTheSession()
                                                        ? std::format("{}{}", LeftWord, MCTestGuest::DialogText())
                                                        : std::string(went));
    }

    /// <summary>
    /// The host: the guest's word that it left the match (<see cref="SayLeftOr"/>), and the guest gone from the session.
    /// </summary>
    void CheckGuestLeft(const std::filesystem::path& folder, MCTestGuest::PeerProcess& ann)
    {
        const std::filesystem::path word = folder / CoopGuestLeftFile;
        MCTwoGames::PlayTo("the guest's word", [&word, &ann] { return std::filesystem::exists(word) || ann.Ended(); });
        const std::string said = WordsSaid(word);
        std::cout << std::format("  the guest: {}\n", said);
        CHECK(said.starts_with(LeftWord));
        MCTwoGames::PlayTo("the guest gone", [] { return MCTestGuest::PlayerNamed(CoopGuestName) == nullptr; });
    }

    /// <summary>The most profiles the profile-blocked test's guest can't write (warr0001 on): past any mission's parts.</summary>
    constexpr int32_t BlockedProfiles = 400;

    /// <summary>
    /// The guest's part of the profile-blocked test, the briefing up: its disk refusing every MechWarrior profile a
    /// start file writes (a folder in each one's place, as a full disk refuses them), its 'Mechs dropped and BEGIN
    /// MISSION pressed: once the host starts, its start file fails and it leaves the match, saying so.
    /// </summary>
    void PlayProfileBlockedAsGuest(const std::filesystem::path& folder)
    {
        for (int32_t part = 1; part <= BlockedProfiles; part++)
        {
            std::filesystem::create_directories(
                MCFileSystem::ResolveWrite(GamePath(SaveTempPath, std::format("warr{:04}", part), ".fit")));
        }

        DropAndBegin(MCRemadeTest::CampaignScreen(MCCampaignScreen::MCTab::Briefing), CoopChassis(1).size(),
                     MCTwoGames::PacedFrame);
        MCTwoGames::PlayTo("the match left or its mission",
                           []
                           {
                               return OutOfTheSession() ||
                                      (MultiPlayer()->InMission && Scenario() != nullptr && !Scenario()->StartingUp);
                           });
        SayLeftOr(folder, "played");
        MCTwoGames::PlayTo("the host's test's end", [] { return std::filesystem::exists(MCTwoGames::HostEnded); });
    }

    /// <summary>
    /// The guest's part of the save-unread test: each piece of the host's co-op save spoilt as it comes (as a save this
    /// game can't read is): it joins, asks for its seat and, the save refused, leaves the room, saying so.
    /// </summary>
    void PlaySaveUnreadAsGuest(const std::filesystem::path& folder, std::string_view port)
    {
        MCSessionManager& manager = *MultiPlayer()->SessionManager;
        manager.ApplicationCallback = [taken = manager.ApplicationCallback](MCFidpMessage& message)
        {
            if (static_cast<MCMPMessageType>(message.Type()) == MCMPMessageType::CoopSave)
            {
                message.Bytes().back() ^= 0xff;
            }

            taken(message);
        };

        MCTestGuest::JoinFromLan(port, CoopGuestName);
        MCTwoGames::PlayTo("the match left or its briefing",
                           [] { return OutOfTheSession() || MCCampaignMenu::Shown(); });
        SayLeftOr(folder, "planned");
        MCTwoGames::PlayTo("the host's test's end", [] { return std::filesystem::exists(MCTwoGames::HostEnded); });
    }

    /// <summary>How long the save-blocked test plays 1-1 before the host ends it as a big win, in the mission's seconds.</summary>
    constexpr float SaveBlockedSeconds = 5.0f;

    /// <summary>
    /// The guest's part of the save-blocked test, the briefing up: into 1-1, played until the host ends it; back in the
    /// host's room, its save said once it holds the host's again (<see cref="PlaySaveBlockedAsHost"/>); then in the room
    /// until the host's test ends.
    /// </summary>
    void PlaySaveBlockedAsGuest(const std::filesystem::path& folder)
    {
        IntoTheCoopMission(1);
        const MCScriptedRun run =
            PlayScripted(MCTwoGames::PacedFrame, [] { return std::filesystem::exists(MCTwoGames::HostEnded); });

        if (run.Result == 0)
        {
            MCTwoGames::PlayTo("the host's end of the mission", [] { return ScenarioResult != 0; });
        }

        const std::shared_ptr<MCFidpSession> matchRoom = MultiPlayer()->SessionManager->CurrentSession();
        MCTwoGames::PlayTo("the host's room again",
                           [&matchRoom] { return HoldsHostsCampaign() && InRoomKept(matchRoom); });
        // The win they had together isn't the campaign's: said to the guest too.
        MCTwoGames::PlayTo("the chat saying it",
                           []
                           {
                               return std::ranges::any_of(MultiPlayer()->Chat.Lines,
                                                          [](const MCLogChat::HistoryLine& line)
                                                          { return line.Text == MCCoopSession::HostNotSavedText; });
                           });
        // (The host's table, at this game's serial already, comes before its save, which this game's is made from.)
        MCTwoGames::PlayTo("the host's save read", [] { return GlobalLog()->CurrentMission >= 0; });
        SayBytes(folder / std::format("{}{}", CoopGuestAfterFile, 0), CoopSaveMade());
        MCTwoGames::PlayTo("the host's test's end", [] { return std::filesystem::exists(MCTwoGames::HostEnded); });
    }

    /// <summary>
    /// The host's part of the save-blocked test, the room's first planning begun: 1-1 played a few seconds, then its copy
    /// of the campaign made unwritable (a folder in its place, as a full disk refuses it) and the mission ended as a big
    /// win. NEXT MISSION opens the room again with the campaign where it was: its mission and serial the same, the copy
    /// kept the one from before, the chat saying the campaign wasn't saved; the guest back in its seat holds the same save
    /// (red before: the campaign moved on to 1-2 and was sent, though no disk kept it).
    /// </summary>
    void PlaySaveBlockedAsHost(const std::filesystem::path& folder, MCTestGuest::PeerProcess& ann)
    {
        MCCoopSession& session = CoopSessionHeld();
        MCSessionManager& manager = *MultiPlayer()->SessionManager;
        const int32_t played = session.Campaign.Mission;
        const std::string id = session.Campaign.Id;
        IntoTheCoopMission(0);
        const uint32_t serial = session.Campaign.Serial;
        const std::expected<std::vector<uint8_t>, std::string> keptBefore = MCCoopCampaign::ReadCopy(id);
        REQUIRE(keptBefore.has_value());
        const MCScriptedRun run =
            PlayScripted(MCTwoGames::PacedFrame, [&ann] { return ann.Ended() || ScenarioTime >= SaveBlockedSeconds; });
        REQUIRE_EQ(run.Result, 0u);
        MCTestGuest::BlockCoopCopy(id);
        EndOnHostAsWin();

        MCTwoGames::PlayTo("the results", [] { return Mission()->ResultsUp() && MCRoomEnd::OffersRematch(); });

        // Said over the results as they come up, and again when it's tried again; then gone on without.
        for (int32_t asked = 0; asked < 2; asked++)
        {
            MCTwoGames::PlayTo("the dialog saying it", [] { return MCRmlDialogs::Shown(); });
            REQUIRE(MCRmlDialogs::Shown());
            CHECK_EQ(MCRmlDialogs::Dialog(MCRmlFlow::MCOn::Mission)->Said().Text,
                     std::string(MCCoopSession::NotSavedText));
            CHECK_EQ(session.Campaign.Mission, played);
            CHECK_EQ(session.Campaign.Serial, serial);

            if (asked == 0)
            {
                // The guest's seat's results not on the disk either: written again as it's tried again.
                std::string& results = session.AfterMission->ResultsFiles.back();
                const std::string path = GamePath(SavePath, std::exchange(results, {}), ".pkk");
                REQUIRE(MCFileSystem::RemoveFile(path));
                MCRmlDialogs::Dialog(MCRmlFlow::MCOn::Mission)->PressMain();
                CHECK(!results.empty());
                CHECK(FileExists(path));
            }
            else
            {
                MCRmlDialogs::Dialog(MCRmlFlow::MCOn::Mission)->PressOther();
            }
        }

        const std::shared_ptr<MCFidpSession> matchRoom = manager.CurrentSession();
        MCRoomEnd::Rematch();
        MCTwoGames::PlayTo("the room again", [&matchRoom] { return InRoomKept(matchRoom); });

        // The win's results dropped: the campaign where it was, said in the chat.
        REQUIRE(session.AfterMission.has_value());
        CHECK(session.AfterMission->Won);
        CHECK_EQ(session.Campaign.Mission, played);
        CHECK_EQ(session.Campaign.Serial, serial);
        MCTwoGames::PlayTo("the chat saying it",
                           []
                           {
                               return std::ranges::any_of(MultiPlayer()->Chat.Lines,
                                                          [](const MCLogChat::HistoryLine& line)
                                                          { return line.Text == MCCoopSession::NotSavedText; });
                           });

        // The disk takes it again: the copy kept is the one from before, the guest back and seated holds the same save.
        MCTestGuest::UnblockCoopCopy(id);
        CHECK(MCCoopCampaign::ReadCopy(id) == keptBefore);
        MCTwoGames::PlayTo("the guest back and seated",
                           []
                           {
                               return MCTestGuest::PlayerNamed(CoopGuestName) != nullptr &&
                                      GlobalLog()->Room.CanStart && MCTestGuest::DialogText().empty();
                           });
        const std::filesystem::path guestSave = folder / std::format("{}{}", CoopGuestAfterFile, 0);
        MCTwoGames::PlayTo("the guest's save after the mission",
                           [&guestSave, &ann] { return std::filesystem::exists(guestSave) || ann.Ended(); });
        CHECK(BytesSaid(guestSave) == CoopSaveMade());
        CHECK_EQ(session.Campaign.Serial, serial);
    }

    /// <summary>How long the next-mission test plays 1-1 before the host ends it as a big win, in the mission's seconds.</summary>
    constexpr float NextMissionSeconds = 5.0f;
    /// <summary>The frames the host's results show their ways on for, once the guest has chosen, before it presses on.</summary>
    constexpr int32_t NextMissionLooks = 30;

    /// <summary>
    /// The guest's part of the next-mission test, the briefing up: into 1-1, played until the host ends it as a win. Its
    /// results show NEXT MISSION (the host's word too), and every player's MechWarriors, its own first. Pressed, it
    /// waits, saying for whom (red before: DONE alone, which left the campaign); the host's NEXT MISSION takes it to the
    /// next mission's room, the campaign at 1-2 and this game in its seat. Choosing DONE instead
    /// (<paramref name="choosesDone"/>; in MODERN, its host in CLASSIC, as the 0.8.6 trial's playtest), once the host's
    /// save is kept, it leaves for the LAN games, then joins the host's room, open again, and sits in its seat at once.
    /// </summary>
    void PlayNextMissionAsGuest(const std::filesystem::path& folder, std::string_view port, bool choosesDone)
    {
        const int32_t played = CoopSessionHeld().Campaign.Mission;
        const std::string id = CoopSessionHeld().Campaign.Id;
        const uint32_t serial = CoopSessionHeld().Campaign.Serial;
        IntoTheCoopMission(1);
        const MCScriptedRun run =
            PlayScripted(MCTwoGames::PacedFrame, [] { return std::filesystem::exists(MCTwoGames::HostEnded); });

        if (run.Result == 0)
        {
            MCTwoGames::PlayTo("the host's end of the mission", [] { return ScenarioResult != 0; });
        }

        MCTwoGames::PlayTo("the results", [] { return Mission()->ResultsUp(); });
        const MCOptionalRef<MCResultsScreen> results = MCResultsMenu::Screen();
        REQUIRE(results.has_value());
        MCResultsScreen& screen = *results;
        CHECK(screen.RematchShown());
        CHECK_EQ(screen.RematchWord(), std::string(MCResultsMenu::NextMissionWord));
        CHECK_EQ(screen.MoveOnWord(), std::string(MCResultsMenu::DoneWord));
        const std::shared_ptr<MCFidpSession> matchRoom = MultiPlayer()->SessionManager->CurrentSession();

        if (choosesDone)
        {
            // (Kept at the results, MCCoopSession::TakeHostSave; taken on the way back.)
            MCTwoGames::PlayTo("the host's save kept",
                               [&id, serial]
                               {
                                   const std::expected<std::vector<uint8_t>, std::string> copy =
                                       MCCoopCampaign::ReadCopy(id);

                                   if (!copy.has_value())
                                   {
                                       return false;
                                   }

                                   const std::expected<MCCoopCopy, std::string> facts = MCCoopCampaign::Facts(*copy);
                                   return facts.has_value() && facts->Serial > serial;
                               });
            MCTwoGames::Say(folder / CoopGuestOnFile, CardsShown());
            screen.MoveOn();
            MCTwoGames::PlayTo("the LAN games", [] { return MCTestGuest::OnLan(); });
            MCTwoGames::PlayTo("the host's room open again",
                               [&folder] { return std::filesystem::exists(folder / CoopHostAgainSignal); });
            MCGamesScreen& lan = MCTestGuest::ListOnLan(port, CoopGuestName);
            MCTwoGames::PlayTo("the room listed again",
                               [&lan]
                               {
                                   lan.PickRow(0);
                                   return lan.Seen().CanJoin;
                               });
            MCTestGuest::JoinLanRow(lan, 0);
        }
        else
        {
            screen.Rematch();
            MCTwoGames::PlayTo("the choice shown", [&screen] { return !screen.ChoicesText().empty(); });
            CHECK(screen.RematchChosen());
            CHECK(screen.ChoicesText().ends_with(std::format("Waiting for {}.", CoopHostName)));
            MCTwoGames::Say(folder / CoopGuestOnFile, CardsShown());
            MCTwoGames::PlayTo("the host's room again", [&matchRoom] { return InRoomKept(matchRoom); });
        }

        // The campaign's next mission, this game in its seat, in MODERN's room.
        MCTwoGames::PlayTo("the next mission's room",
                           [&id, played]
                           {
                               return HoldsHostsCampaign() && CoopSessionHeld().Campaign.Id == id &&
                                      CoopSessionHeld().Campaign.Mission == played + 1 &&
                                      CoopSessionHeld().OwnSeat() == std::optional<size_t>{1};
                           });
        const MCGuiHandle<MCRoomScreen> room = RoomScreen();
        REQUIRE(room);
        CHECK(!room->Classic().has_value());
        MCTwoGames::Say(folder / CoopGuestNextRoomFile, std::to_string(CoopSessionHeld().Campaign.Mission));
        MCTwoGames::PlayTo("the host's test's end", [] { return std::filesystem::exists(MCTwoGames::HostEnded); });
    }

    /// <summary>
    /// The host's part of the next-mission test, the room's first planning begun: 1-1 played a few seconds, then ended
    /// as a big win. Its results show every player's MechWarriors, its own first, and NEXT MISSION, kept when the guest
    /// chose DONE and left (<paramref name="guestDone"/>; red before: DONE alone). Pressed, the room opens again at
    /// 1-2 and the guest is back in its seat: waiting on its results, or joining from the LAN games.
    /// </summary>
    void PlayNextMissionAsHost(const std::filesystem::path& folder, MCTestGuest::PeerProcess& ann, uint32_t guest,
                               bool guestDone)
    {
        MCCoopSession& session = CoopSessionHeld();
        MCSessionManager& manager = *MultiPlayer()->SessionManager;
        const int32_t played = session.Campaign.Mission;
        IntoTheCoopMission(0);
        const MCScriptedRun run =
            PlayScripted(MCTwoGames::PacedFrame, [&ann] { return ann.Ended() || ScenarioTime >= NextMissionSeconds; });
        REQUIRE_EQ(run.Result, 0u);
        EndOnHostAsWin();
        MCTwoGames::PlayTo("the results", [] { return Mission()->ResultsUp(); });
        const MCOptionalRef<MCResultsScreen> results = MCResultsMenu::Screen();
        REQUIRE(results.has_value());
        MCResultsScreen& screen = *results;

        // Every player's MechWarriors on each player's results, a page each under the player's name, their own first.
        const std::filesystem::path guestOn = folder / CoopGuestOnFile;
        MCTwoGames::PlayTo("the guest's results pressed on",
                           [&guestOn, &ann] { return std::filesystem::exists(guestOn) || ann.Ended(); });
        const std::vector<MCResultsScreen::MCPilotPage>& pages = screen.Pages();
        REQUIRE_EQ(pages.size(), size_t{2});
        CHECK_EQ(pages[0].Name, session.Campaign.Seats[0].Name);
        CHECK_EQ(pages[1].Name, session.Campaign.Seats[1].Name);
        CHECK(!pages[0].Cards.empty());
        CHECK(!pages[1].Cards.empty());
        const std::vector<std::string> shown = PagesShown();
        CHECK_EQ(WordsSaid(guestOn), shown[1] + shown[0]);

        // NEXT MISSION stays, the guest gone or waiting.
        if (guestDone)
        {
            MCTwoGames::PlayTo("the guest's leaving",
                               [&manager, guest] { return manager.GetPlayer(guest) == nullptr; });
        }

        for (int32_t frame = 0; frame < NextMissionLooks; frame++)
        {
            MCTwoGames::PacedFrame();
        }

        REQUIRE(screen.RematchShown());
        CHECK_EQ(screen.RematchWord(), std::string(MCResultsMenu::NextMissionWord));
        const std::shared_ptr<MCFidpSession> matchRoom = manager.CurrentSession();
        screen.Rematch();
        MCTwoGames::PlayTo("the room again", [&matchRoom] { return InRoomKept(matchRoom); });
        CHECK_EQ(session.Campaign.Mission, played + 1);
        MCTwoGames::Say(folder / CoopHostAgainSignal, "1");
        MCTwoGames::PlayTo("the guest back and seated",
                           []
                           {
                               return MCTestGuest::PlayerNamed(CoopGuestName) != nullptr &&
                                      GlobalLog()->Room.CanStart && MCTestGuest::DialogText().empty();
                           });
        const MCGuiHandle<MCRoomScreen> room = RoomScreen();
        REQUIRE(room);
        CHECK_EQ(room->Classic().has_value(), guestDone);
        const std::filesystem::path guestRoom = folder / CoopGuestNextRoomFile;
        MCTwoGames::PlayTo("the guest's next mission's room",
                           [&guestRoom, &ann] { return std::filesystem::exists(guestRoom) || ann.Ended(); });
        CHECK_EQ(WordsSaid(guestRoom), std::to_string(played + 1));
    }

    /// <summary>The games' words in the tests of a win's results left early: the guest's are up; a game has gone.</summary>
    constexpr std::string_view CoopGuestResultsSignal = "guest-results";
    constexpr std::string_view CoopGoneSignal = "gone";

    /// <summary>The mission this game's copy of campaign <paramref name="id"/> is at, as its file reads.</summary>
    int32_t CopysMission(const std::string& id)
    {
        const std::expected<std::vector<uint8_t>, std::string> copy = MCCoopCampaign::ReadCopy(id);
        REQUIRE(copy.has_value());
        const std::expected<MCCoopCopy, std::string> facts = MCCoopCampaign::Facts(*copy);
        REQUIRE(facts.has_value());
        return facts->Mission;
    }

    /// <summary>
    /// The guest's part of a win whose results a game leaves early, the briefing up: 1-1, ended as a win. It quits on its
    /// results itself (<paramref name="play"/> GuestQuits), its copy whole: at the mission or the next. Else the host's
    /// game goes: its results stay up, the win in its copy, and DONE goes to the LAN games.
    /// </summary>
    void PlayLeftResultsAsGuest(const std::filesystem::path& folder, MCCoopPlay play)
    {
        const std::string id = CoopSessionHeld().Campaign.Id;
        const int32_t played = CoopSessionHeld().Campaign.Mission;
        IntoTheCoopMission(1);
        MCTwoGames::Say(folder / CoopGuestUnitsFile, "1");
        MCTwoGames::PlayTo("the results", [] { return Mission()->ResultsUp(); });
        MCTwoGames::Say(folder / CoopGuestResultsSignal, "1");

        if (play == MCCoopPlay::GuestQuits)
        {
            StopGame();
            MCTwoGames::Say(folder / CoopGoneSignal, "1");
            const int32_t kept = CopysMission(id);
            CHECK(kept == played || kept == played + 1);
            return;
        }

        MCTwoGames::PlayTo("the host's game gone",
                           [&folder] { return std::filesystem::exists(folder / CoopGoneSignal); });
        CHECK(Mission()->ResultsUp());
        const MCOptionalRef<MCResultsScreen> results = MCResultsMenu::Screen();
        REQUIRE(results.has_value());
        results->get().MoveOn();
        MCTwoGames::PlayTo("the LAN games", MCTestGuest::OnLan);
        CHECK(Scenario() == nullptr);
        CHECK_EQ(CopysMission(id), played + 1);
    }

    /// <summary>
    /// The host's part: 1-1 ended as a win once the guest is in it, then, both games' results up, this game quits or
    /// drops (<paramref name="play"/>), the win in its copy; or the guest has quit, and NEXT MISSION goes on alone.
    /// </summary>
    void PlayLeftResultsAsHost(const std::filesystem::path& folder, MCTestGuest::PeerProcess& ann, MCCoopPlay play)
    {
        const std::string id = CoopSessionHeld().Campaign.Id;
        const int32_t played = CoopSessionHeld().Campaign.Mission;
        IntoTheCoopMission(0);
        const auto said = [&](std::string_view word) { return std::filesystem::exists(folder / word) || ann.Ended(); };
        MCTwoGames::PlayTo("the guest's mission", [&] { return said(CoopGuestUnitsFile); });
        EndOnHostAsWin();
        MCTwoGames::PlayTo("the results", [] { return Mission()->ResultsUp(); });
        MCTwoGames::PlayTo("the guest's results", [&] { return said(CoopGuestResultsSignal); });

        if (play == MCCoopPlay::GuestQuits)
        {
            MCTwoGames::PlayTo("the guest gone", [&] { return said(CoopGoneSignal); });
            const MCOptionalRef<MCResultsScreen> results = MCResultsMenu::Screen();
            REQUIRE(results.has_value());
            REQUIRE(results->get().RematchShown());
            results->get().Rematch();
            MCTwoGames::PlayTo("the next mission's room",
                               [] { return GlobalLog() != nullptr && MCTestGuest::InRoom(); });
            CHECK_EQ(CoopSessionHeld().Campaign.Mission, played + 1);
        }
        else if (play == MCCoopPlay::HostQuits)
        {
            StopGame();
            MCTwoGames::Say(folder / CoopGoneSignal, "1");
        }
        else
        {
            MCSessionManager& manager = *MultiPlayer()->SessionManager;
            manager.HandsOn = true;
            REQUIRE(manager.LeaveSession());
            MCTwoGames::Say(folder / CoopGoneSignal, "1");
        }

        CHECK_EQ(CopysMission(id), played + 1);
        CHECK(ann.Passed());
    }

    /// <summary>Whether <paramref name="play"/> is a win whose results a game leaves early.</summary>
    bool LeavesResultsEarly(MCCoopPlay play)
    {
        return play == MCCoopPlay::HostQuits || play == MCCoopPlay::HostDropsAtEnd || play == MCCoopPlay::GuestQuits;
    }

    /// <summary>How long the host plays on alone once its one guest has left, in the mission's seconds.</summary>
    constexpr float AloneSeconds = 5.0f;

    /// <summary>
    /// The host's part of the guest-leaves test, the planning begun: into 1-1, the guest in it too, then gone; the
    /// mission goes on, no end asked for, the guest's units the host's to command.
    /// </summary>
    void PlayOnAlone(const std::filesystem::path& folder, uint32_t guest, MCTestGuest::PeerProcess& ann)
    {
        IntoTheCoopMission(0);
        const std::filesystem::path guestUnits = folder / CoopGuestUnitsFile;
        MCTwoGames::PlayTo("the guest's mission", [&] { return std::filesystem::exists(guestUnits) || ann.Ended(); });
        const MCMultiPlayer& game = *MultiPlayer();
        MCTwoGames::PlayTo("the guest's leaving",
                           [&game, guest] { return game.SessionManager->GetPlayer(guest) == nullptr; });
        const float left = ScenarioTime;
        MCTwoGames::PlayTo(
            "the mission going on",
            [left] { return ScenarioTime >= left + AloneSeconds || Mission()->State != MCMissionState::Scenario; });
        CHECK(Mission()->State == MCMissionState::Scenario);
        CHECK_EQ(Mission()->EndScenarioRequested, 0);
        size_t handed = 0;

        for (int32_t partId = MCMover::FirstPartId; partId < MCMover::EndPartId; partId++)
        {
            if (const std::shared_ptr<MCMover> mover = GetMoverFromPartId(partId);
                mover != nullptr && mover->GetCommanderId() == 1)
            {
                handed += MCMechHandover::Commands(game, game.CheckInId, *mover) ? 1 : 0;
            }
        }

        CHECK_EQ(handed, CoopChassis(1).size());
        CHECK(ann.Passed());
    }

    /// <summary>
    /// Either game's part of the last mission's test from its results on: DONE alone (no room follows), this game's copy
    /// the campaign finished, at its last mission, newer than serial <paramref name="before"/> and with the mission's
    /// earnings; then the ending and the main menu, out of the session.
    /// </summary>
    void EndTheCampaign(int32_t mission, uint32_t before, int32_t pointsBefore)
    {
        MCTwoGames::PlayTo("the results", [] { return Mission()->ResultsUp(); });
        const std::string id = CoopSessionHeld().Campaign.Id;
        const MCOptionalRef<MCResultsScreen> results = MCResultsMenu::Screen();
        REQUIRE(results.has_value());
        CHECK(!results->get().RematchShown());
        results->get().MoveOn();
        MCTwoGames::PlayTo("the main menu",
                           []
                           {
                               // (The two end movies, each cut short.)
                               if (GuiSystem().SmackerWindow != nullptr)
                               {
                                   GuiSystem().SmackerWindow->EndSmackerMovie();
                               }

                               return Mission()->State == MCMissionState::Logistics && GlobalLog() != nullptr &&
                                      MCMenuScreens::Top() == MCMenuScreens::Main();
                           });
        CHECK(MultiPlayer() == nullptr);
        const std::expected<std::vector<uint8_t>, std::string> kept = MCCoopCampaign::ReadCopy(id);
        REQUIRE(kept.has_value());
        const std::expected<MCCoopCopy, std::string> facts = MCCoopCampaign::Facts(*kept);
        REQUIRE(facts.has_value());
        CHECK(facts->Won);
        CHECK(facts->Serial > before);
        CHECK_EQ(facts->Mission, mission);
        const std::vector<MCCoopRow> rows =
            MCCoopRows::RowsOf(MCSaves::MCCampaign::Original, std::span<const MCCoopCopy>(&*facts, 1));
        CHECK_EQ(rows.front().Line, std::string(MCCoopRows::WonWord));
        std::expected<MCCoopCampaign, std::string> read = MCCoopCampaign::FromImage(*kept);
        REQUIRE(read.has_value());
        CHECK(read->Won);
        CHECK(std::ranges::fold_left(read->Seats, 0, [](int32_t sum, const MCCoopSeat& seat)
                                     { return sum + seat.Company.ResourcePoints; }) > pointsBefore);
    }

    /// <summary>The resource points of every seat of the session's campaign, as a save made now holds them.</summary>
    int32_t SeatsPoints()
    {
        std::expected<MCCoopCampaign, std::string> read = MCCoopCampaign::FromImage(CoopSaveMade());
        REQUIRE(read.has_value());
        return std::ranges::fold_left(read->Seats, 0, [](int32_t sum, const MCCoopSeat& seat)
                                      { return sum + seat.Company.ResourcePoints; });
    }

    /// <summary>
    /// Each unit's control by part id (MCControl::GetControlClass: 1 a player's, 2 the server's brains, 3 the
    /// network's; 0 none): a game that takes a mission over gives every unit the server's (TakeOverMovers).
    /// </summary>
    std::map<int32_t, uint32_t> UnitControls()
    {
        std::map<int32_t, uint32_t> controls;

        for (int32_t partId = MCMover::FirstPartId; partId < MCMover::EndPartId; partId++)
        {
            if (const std::shared_ptr<MCMover> mover = GetMoverFromPartId(partId); mover != nullptr)
            {
                controls[partId] = mover->Control != nullptr ? mover->Control->GetControlClass() : 0;
            }
        }

        return controls;
    }

    /// <summary>
    /// Waits for the guest's word <paramref name="file"/> without running a frame, this game gone as a crash leaves it:
    /// whether it came before the guest's game ended.
    /// </summary>
    bool WordWithoutFrames(const std::filesystem::path& file, MCTestGuest::PeerProcess& ann)
    {
        while (!std::filesystem::exists(file))
        {
            if (ann.Ended())
            {
                return std::filesystem::exists(file);
            }

            std::this_thread::sleep_for(WordPoll);
        }

        return true;
    }

    /// <summary>The host-drop guest's word on its own room: the campaign's mission, and the room's.</summary>
    std::string RehostedLine(int32_t mission, std::string_view roomMission)
    {
        return std::format("campaign mission {}, the room's {}", mission, roomMission);
    }

    /// <summary>
    /// The guest's part of the host-drop test, the briefing up: its save made there (a save needs the logistics: none
    /// in a mission), then into 1-1, saying it once the mission is up. The host's game drops: the mission ends here
    /// with nobody taking it over (no script run here, the session not this game's, the units' controls as they were)
    /// and nothing applied; DONE goes back to the LAN games, where the save its session makes is the one from before
    /// (each made there), and the copy it keeps is that save, byte for byte; then it hosts the copy again in a room of
    /// its own, at the campaign's mission, 1-1.
    /// </summary>
    void PlayHostDropAsGuest(const std::filesystem::path& folder)
    {
        const std::string id = CoopSessionHeld().Campaign.Id;
        const int32_t mission = CoopSessionHeld().Campaign.Mission;
        CHECK_EQ(mission, CoopFirstMission);
        const std::vector<uint8_t> before = CoopSaveMade();
        IntoTheCoopMission(1);
        const std::map<int32_t, uint32_t> controls = UnitControls();
        SayBytes(folder / CoopGuestBeforeFile, before);

        MCTwoGames::PlayTo("the host's game gone", [] { return MultiPlayer()->CoopHostGone; });
        std::cout << std::format("  the host's game gone at {:.0f} s\n", ScenarioTime);
        CHECK(!MCScenario::RunsScript());
        CHECK(!MultiPlayer()->IsServer);
        CHECK(!CoopSessionHeld().Hosting);

        MCTwoGames::PlayTo("the results", [] { return Mission()->ResultsUp(); });
        // Ended undecided (no script ran here to decide it), every unit as its control was.
        CHECK(MultiPlayer()->CoopHostGone);
        CHECK_EQ(ScenarioResult, 0u);
        CHECK(UnitControls() == controls);
        // The session's co-op campaign, held past DONE (which lets go of the game and its session) to make its save
        // there, with the menus' logistics.
        const std::shared_ptr<MCCoopSession> held = MultiPlayer()->CoopSession;
        REQUIRE(held != nullptr);
        const MCOptionalRef<MCResultsScreen> results = MCResultsMenu::Screen();
        REQUIRE(results.has_value());
        CHECK(!results->get().RematchShown());

        // DONE: the games again, nothing applied to the campaign (the save the one from before), the copy kept.
        results->get().MoveOn();
        MCTwoGames::PlayTo("the LAN games", MCTestGuest::OnLan);
        CHECK(Scenario() == nullptr);
        CHECK_EQ(MCTestGuest::DialogText(), std::string());
        CHECK(!held->Hosting);
        CHECK(!held->AfterMission.has_value());
        // The session's save now is the one from before, byte for byte, each made here (a save holds the logistics'
        // mission and shop, MCCoopCampaign::Image: the games' logistics is at none, the campaign's mission put in for
        // both, and has no shop).
        std::expected<MCCoopCampaign, std::string> beforeCampaign = MCCoopCampaign::FromImage(before);
        REQUIRE(beforeCampaign.has_value());
        const int32_t gamesMission = std::exchange(GlobalLog()->CurrentMission, mission);
        const std::expected<std::vector<uint8_t>, std::string> ended = held->MakeSave();
        const std::expected<std::vector<uint8_t>, std::string> beforeHere = beforeCampaign->Image();
        GlobalLog()->CurrentMission = gamesMission;
        REQUIRE(ended.has_value());
        REQUIRE(beforeHere.has_value());
        CHECK(*ended == *beforeHere);

        if (*ended != *beforeHere)
        {
            SaySaveDifference(*ended, *beforeHere, "session's", "one from before's");
        }

        const std::expected<std::vector<uint8_t>, std::string> kept = MCCoopCampaign::ReadCopy(id);
        REQUIRE(kept.has_value());
        CHECK(*kept == before);
        SayBytes(folder / CoopGuestKeptFile, *kept);

        // Hosted again from this game's copy, in a LAN room of its own.
        MCTestGuest::HostFromLan(std::format("127.0.0.1:{}", CoopRehostPort), CoopGuestName, CoopGameName, CoopPlayers);
        MCTwoGames::PlayTo("its own room", MCTestGuest::InRoom);
        MCSessionManager& manager = *MultiPlayer()->SessionManager;
        GlobalLog()->Room.Assign(manager.MyPlayerID, 1, 0);
        REQUIRE(MCCoopSession::HostKept(id));
        MCCoopSession& again = CoopSessionHeld();
        CHECK(again.Hosting);
        CHECK_EQ(again.Campaign.Id, id);
        CHECK_EQ(again.Campaign.Mission, mission);
        CHECK_EQ(again.Campaign.SeatOf(manager.MyPlayerID), std::optional<size_t>(1));
        CHECK_EQ(MultiPlayer()->RoomNeeds.Features, MCCoopNeeds);
        const std::string roomMission = MCCoopRoom::MissionOf(MultiPlayer()->RoomMap.Packet).value_or("none");
        CHECK_EQ(roomMission, std::string(CoopMission));
        MCTwoGames::Say(folder / CoopGuestRehostedFile, RehostedLine(again.Campaign.Mission, roomMission));
    }

    /// <summary>
    /// The host's part of the host-drop test, the briefing up: into 1-1, both games' saves before it the same; some
    /// seconds in, this game drops as a crash leaves it (its links closed without a word, the session rolling over to
    /// the guest's game) and runs no frame again, only waiting for the guest's word: the copy it keeps after the
    /// mission's end the save from before it, and the room it hosts the copy in at mission 1-1.
    /// </summary>
    void PlayHostDropAsHost(const std::filesystem::path& folder, MCTestGuest::PeerProcess& ann)
    {
        const std::vector<uint8_t> before = CoopSaveMade();
        IntoTheCoopMission(0);
        const std::filesystem::path guestBefore = folder / CoopGuestBeforeFile;
        MCTwoGames::PlayTo("the guest's mission",
                           [&guestBefore, &ann] { return std::filesystem::exists(guestBefore) || ann.Ended(); });
        CHECK(BytesSaid(guestBefore) == before);
        MCTwoGames::PlayTo("the mission's first seconds", [] { return ScenarioTime >= HostDropsAt; });

        // The drop: a leave that closes this game's links at once (MCDirectPlay::Leave), as a crash does.
        MCSessionManager& manager = *MultiPlayer()->SessionManager;
        manager.HandsOn = true;
        REQUIRE(manager.LeaveSession());
        std::cout << std::format("  the host's game dropped at {:.0f} s\n", ScenarioTime);

        REQUIRE(WordWithoutFrames(folder / CoopGuestKeptFile, ann));
        CHECK(BytesSaid(folder / CoopGuestKeptFile) == before);

        REQUIRE(WordWithoutFrames(folder / CoopGuestRehostedFile, ann));
        CHECK_EQ(WordsSaid(folder / CoopGuestRehostedFile), RehostedLine(CoopFirstMission, CoopMission));
        CHECK(ann.Passed());
    }

    /// <summary>
    /// Whether <paramref name="play"/> is a focused test of co-op's unit states: after the load, a moment's play around
    /// what one game does to a few units, the guest's game ending with them as the host's has them.
    /// </summary>
    bool IsFocused(MCCoopPlay play)
    {
        return play == MCCoopPlay::Resend || play == MCCoopPlay::Destruction || play == MCCoopPlay::Revive ||
               play == MCCoopPlay::DigestHit;
    }

    /// <summary>
    /// The focused tests' files: the host's (the units it watches, their indexes on its first line, then their lines,
    /// kept as they stand) and the guest's report (how much it asked for, its lines of the same units, what it did after).
    /// </summary>
    constexpr std::string_view FocusHostFile = "focus-host";
    constexpr std::string_view FocusGuestFile = "focus-guest";
    /// <summary>When, in the mission's seconds, a focused test's game acts: the host's digests going by then.</summary>
    constexpr float FocusActAt = 2.0f * MCCoopDigestSeconds;
    /// <summary>
    /// How long, in the mission's seconds, a focused test's guest plays on with its units as the host's has them: three of
    /// the host's digests and its look for each, so that a drift its check finds is asked for first.
    /// </summary>
    constexpr float FocusHoldSeconds = 3.0f * MCCoopDigestSeconds + MCCoopMatchSeconds;
    /// <summary>The armor location of a 'Mech's center torso's front (its armor's first eight its body's, then the rear torsos').</summary>
    constexpr int32_t CenterTorsoFront = MechCenterTorso;
    /// <summary>A hit that goes through any campaign 'Mech's center torso, armor and structure (a hit's most is 255).</summary>
    constexpr float TorsoBreakingDamage = 60.0f;
    /// <summary>A hit that only scratches a 'Mech's leg armor.</summary>
    constexpr float ScratchDamage = 2.0f;
    /// <summary>
    /// How long, in the mission's seconds, a 'Mech's knocked-out engine counts down to blowing (MCBattleMech's
    /// HitInventoryItem): its center torso's loss in that time blows it apart.
    /// </summary>
    constexpr float EngineBlowSeconds = 5.0f;
    /// <summary>
    /// What the staged torsos keep of their structure: a point, under half (damage state 1); a body location's damage
    /// state once destroyed.
    /// </summary>
    constexpr float TorsoStructureLeft = 1.0f;
    constexpr uint8_t TorsoHalfGone = 1;
    constexpr uint8_t LocationGone = 2;
    /// <summary>A 'Mech's status (MCGameObject::Status) disabled, and blown apart.</summary>
    constexpr int32_t DisabledStatus = 1;
    constexpr int32_t DestroyedStatus = 2;
    /// <summary>How far, in tiles, the revived 'Mech is sent, and how far it must walk on the guest's game.</summary>
    constexpr int32_t WalkTiles = 6;
    constexpr float WalkedTiles = 1.5f;

    /// <summary>Commander <paramref name="commander"/>'s 'Mechs, by their index in the match's roster (both games' own).</summary>
    std::vector<uint16_t> CommandersMechs(int32_t commander)
    {
        std::vector<uint16_t> mechs;

        for (size_t i = 0; i < MultiPlayer()->CoopUnitCount(); i++)
        {
            const std::shared_ptr<MCMover> mover = MultiPlayer()->RosterMover(static_cast<int32_t>(i));

            if (mover != nullptr && mover->ObjectClass == MCObjectClass::BattleMech &&
                mover->GetCommanderId() == commander)
            {
                mechs.push_back(static_cast<uint16_t>(i));
            }
        }

        return mechs;
    }

    /// <summary>The 'Mech at roster index <paramref name="index"/>.</summary>
    MCBattleMech& RosterMech(uint16_t index)
    {
        const std::shared_ptr<MCMover> mover = MultiPlayer()->RosterMover(index);
        REQUIRE(mover != nullptr);
        REQUIRE(mover->ObjectClass == MCObjectClass::BattleMech);
        return static_cast<MCBattleMech&>(*mover);
    }

    /// <summary>MechWarrior <paramref name="warrior"/>'s campaign state, as a co-op deploy message carries it.</summary>
    MCDeployPilot PilotStateOf(const MCLogWarrior& warrior)
    {
        return {.Skills = warrior.Skills,
                .OriginalSkills = warrior.OriginalSkills,
                .StartingSkills = warrior.StartingSkills,
                .SkillPoints = warrior.SkillPoints,
                .Wounds = static_cast<uint8_t>(static_cast<int32_t>(warrior.Wounds))};
    }

    /// <summary>Gives MechWarrior <paramref name="warrior"/> campaign state <paramref name="pilot"/>.</summary>
    void GivePilotState(MCLogWarrior& warrior, const MCDeployPilot& pilot)
    {
        warrior.Skills = pilot.Skills;
        warrior.OriginalSkills = pilot.OriginalSkills;
        warrior.StartingSkills = pilot.StartingSkills;
        warrior.SkillPoints = pilot.SkillPoints;
        warrior.SetWounds(static_cast<char>(pilot.Wounds));
        warrior.CalcRank();
    }

    /// <summary>
    /// The pilots test's campaign skills: past every store pilot's own (75 at most), each player's and each 'Mech's apart;
    /// their original skills that much lower; and each player's wounds.
    /// </summary>
    constexpr int32_t CampaignSkill = 80;
    constexpr int32_t CampaignPlayerStep = 4;
    constexpr int32_t CampaignGained = 20;
    constexpr float CampaignPointsStep = 0.25f;
    constexpr int32_t CampaignFirstWounds = 1;

    /// <summary>
    /// The campaign state the pilots test gives player <paramref name="player"/>'s MechWarrior of the 'Mech it drops
    /// <paramref name="unit"/>th: raised skills, experience and a wound, each pilot's own. Its starting skills are its
    /// skills, as every seat a save sends holds them: a save writes them as a profile's LatestSkills, which the
    /// logistics read back as no block of theirs (MCLogWarriorList reads a StartingSkills block, which nothing writes).
    /// </summary>
    MCDeployPilot CampaignPilot(int32_t player, size_t unit)
    {
        MCDeployPilot pilot;
        const int32_t first = CampaignSkill + player * CampaignPlayerStep + static_cast<int32_t>(unit);

        for (size_t skill = 0; skill < MCLogWarrior::NumSkills; skill++)
        {
            const int32_t raised = first + static_cast<int32_t>(skill);
            pilot.Skills[skill] = static_cast<char>(raised);
            pilot.OriginalSkills[skill] = static_cast<char>(raised - CampaignGained);
            pilot.StartingSkills[skill] = pilot.Skills[skill];
            pilot.SkillPoints[skill] = CampaignPointsStep * static_cast<float>(skill + 1) + static_cast<float>(player);
        }

        pilot.Wounds = static_cast<uint8_t>(CampaignFirstWounds + player);
        return pilot;
    }

    /// <summary>
    /// Calls <paramref name="each"/> with each MechWarrior aboard a 'Mech of the seat in GlobalLog()'s force and its
    /// 'Mech's place among them (the order they drop in).
    /// </summary>
    template <typename Each> void ForEachForcePilot(Each each)
    {
        const MCLogistics& logistics = *GlobalLog();
        size_t unit = 0;

        for (const std::shared_ptr<MCLogMech>& mech : logistics.ForceMechList->Mechs)
        {
            if (mech->PilotIndex < 0)
            {
                continue;
            }

            std::shared_ptr<MCLogWarrior> warrior;
            REQUIRE_EQ(logistics.AssignedWarriorList->GetWarriorInfo(mech->PilotIndex, warrior), 0);
            REQUIRE(warrior != nullptr);
            each(*warrior, unit++);
        }
    }

    /// <summary>
    /// The pilots test, on the host: every seat's force's MechWarriors given their campaign state (CampaignPilot, by
    /// seat and the order they drop in), on the seat (this game's own in its planning, another's put in), and each
    /// seat's state sent, this game's own seat first.
    /// </summary>
    void GiveSeatsCampaignPilots(MCCoopSession& session)
    {
        const std::optional<size_t> own = session.OwnSeatIn;
        REQUIRE(own.has_value());
        std::vector<size_t> seats{*own};

        for (size_t seat = 0; seat < session.Campaign.Seats.size(); seat++)
        {
            if (seat != *own)
            {
                seats.push_back(seat);
            }
        }

        for (const size_t seat : seats)
        {
            {
                std::optional<MCCoopSeatInUse> inUse;

                if (seat != *own)
                {
                    inUse.emplace(session.Campaign.Seats[seat].Company);
                }

                ForEachForcePilot([seat](MCLogWarrior& warrior, size_t unit)
                                  { GivePilotState(warrior, CampaignPilot(static_cast<int32_t>(seat), unit)); });
            }

            session.SeatChanged(seat);
        }
    }

    /// <summary>
    /// Whether the MechWarriors of this game's own seat, <paramref name="seat"/>, have the campaign state the pilots
    /// test gives them (GiveSeatsCampaignPilots).
    /// </summary>
    bool SeatPilotsGiven(int32_t seat)
    {
        bool given = true;
        size_t pilots = 0;
        ForEachForcePilot(
            [seat, &given, &pilots](const MCLogWarrior& warrior, size_t unit)
            {
                given = given && PilotStateOf(warrior) == CampaignPilot(seat, unit);
                pilots++;
            });
        return given && pilots > 0;
    }

    /// <summary>A line of MechWarrior state: its skills, original and latest skills, skill points and wounds.</summary>
    template <typename Skill, typename Points>
    std::string PilotStateLine(std::span<const Skill> skills, std::span<const Skill> original,
                               std::span<const Skill> latest, std::span<const Points> points, float wounds)
    {
        std::string line;

        for (const std::span<const Skill> each : {skills, original, latest})
        {
            for (const Skill skill : each)
            {
                line += std::format("{} ", static_cast<int32_t>(skill));
            }
        }

        for (const Points each : points)
        {
            line += std::format("{:.2f} ", static_cast<float>(each));
        }

        return line + std::format("{:.0f}", wounds);
    }

    /// <summary>
    /// The pilots test's lines of this game's players' 'Mechs: a line each, by commander then roster, its pilot's battle
    /// state (MCMechWarrior's skills, original and latest skills, skill points and wounds).
    /// </summary>
    std::string BattlePilotLines()
    {
        std::string lines;

        for (int32_t player = 0; player < static_cast<int32_t>(CoopPlayers); player++)
        {
            const std::vector<uint16_t> mechs = CommandersMechs(player);

            for (size_t unit = 0; unit < mechs.size(); unit++)
            {
                const std::shared_ptr<MCMechWarrior> pilot = RosterMech(mechs[unit]).GetPilot();
                REQUIRE(pilot != nullptr);
                lines +=
                    std::format("{} {} {}\n", player, unit,
                                PilotStateLine<int8_t, float>(pilot->Skills, pilot->OriginalSkills, pilot->LatestSkills,
                                                              pilot->SkillPoints, pilot->Wounds));
            }
        }

        return lines;
    }

    /// <summary>The pilots test's lines as they should be on every game: each player's 'Mechs' campaign state.</summary>
    std::string CampaignPilotLines()
    {
        std::string lines;

        for (int32_t player = 0; player < static_cast<int32_t>(CoopPlayers); player++)
        {
            for (size_t unit = 0; unit < CoopChassis(player).size(); unit++)
            {
                const MCDeployPilot pilot = CampaignPilot(player, unit);
                lines +=
                    std::format("{} {} {}\n", player, unit,
                                PilotStateLine<char, float>(pilot.Skills, pilot.OriginalSkills, pilot.StartingSkills,
                                                            pilot.SkillPoints, static_cast<float>(pilot.Wounds)));
            }
        }

        return lines;
    }

    /// <summary>
    /// Hits <paramref name="mech"/>'s armor location <paramref name="location"/> for <paramref name="damage"/> with its first
    /// weapon's shot from nowhere: as the host's weapons hit, for the guests too when <paramref name="send"/>.
    /// </summary>
    void HitMech(MCBattleMech& mech, int32_t location, float damage, bool send)
    {
        MCWeaponShotInfo shot;
        shot.Init(nullptr, mech.Inventory[mech.NumOther].MasterID, damage, location, 0.0f);
        mech.HandleWeaponHit(shot, send ? 1 : 0);
    }

    /// <summary>A line for each of <paramref name="units"/> (roster indexes): its state as co-op's digest covers it, and the digest.</summary>
    std::string FocusLines(std::span<const uint16_t> units)
    {
        std::string lines;

        for (const uint16_t index : units)
        {
            const std::optional<MCCoopUnitState> state = MultiPlayer()->CoopUnitState(index);
            lines += state.has_value() ? std::format("{} ({:08x})\n", MCCoopDescribe(*state), MCCoopUnitDigest(*state))
                                       : std::format("unit {} gone\n", index);
        }

        return lines;
    }

    /// <summary>The host's file: the indexes of <paramref name="units"/>, then their lines.</summary>
    std::string FocusHostText(std::span<const uint16_t> units)
    {
        std::string text = "units";

        for (const uint16_t index : units)
        {
            text += std::format(" {}", index);
        }

        return text + "\n" + FocusLines(units);
    }

    /// <summary>The host's file's units (its first line's indexes), and their lines (the rest); none before it's there.</summary>
    std::optional<std::pair<std::vector<uint16_t>, std::string>> ReadFocusHost(const std::filesystem::path& path)
    {
        std::istringstream file(WordsSaid(path));
        std::string head;

        if (!std::getline(file, head))
        {
            return std::nullopt;
        }

        std::vector<uint16_t> units;
        std::istringstream indexes(head.substr(head.find(' ') + 1));

        for (uint16_t index = 0; indexes >> index;)
        {
            units.push_back(index);
        }

        return std::pair(units, std::string(std::istreambuf_iterator<char>(file), {}));
    }

    /// <summary>
    /// Whether each of <paramref name="units"/> this game has destroyed has played its death's explosion (a 'Mech's once
    /// its wreck lies still): 1998's effects, which a guest's game plays as the host's resend blows it apart.
    /// </summary>
    bool ExplosionsPlayed(std::span<const uint16_t> units)
    {
        return std::ranges::all_of(units,
                                   [](uint16_t index)
                                   {
                                       const std::shared_ptr<MCMover> mover = MultiPlayer()->RosterMover(index);
                                       return mover == nullptr || mover->IsDestroyed() == 0 ||
                                              mover->DeathExplosionDone;
                                   });
    }

    /// <summary>
    /// Port-only (Redux HD; the workspace's SPEC-coop.md, "Drift"): the resend test's host (the 6 Dec review's c9-6). Its
    /// game hits the guest's 'Mech, the hit held for the next update, and the guest's drift check's ask for it comes in
    /// then (MCMultiPlayerHandlers' own); then hits it again, and resends every unit to every guest, as the mission's end
    /// does. The states carry the hits, which go first (MCMultiPlayer::SendCoopUnits: the sweep's finding 8), so the
    /// guest's game counts each once: its 'Mech as the host's, and nothing asked.
    /// </summary>
    /// <returns>The units watched: the guest's 'Mech.</returns>
    std::vector<uint16_t> ResendAct(uint32_t guest)
    {
        const std::vector<uint16_t> theirs = CommandersMechs(1);
        REQUIRE(!theirs.empty());
        const uint16_t target = theirs.front();
        MCBattleMech& mech = RosterMech(target);
        const float leg = mech.Armor[MechLeftLeg].CurArmor;
        REQUIRE(leg > ScratchDamage);
        HitMech(mech, MechLeftLeg, ScratchDamage, true);
        CHECK_EQ(mech.Armor[MechLeftLeg].CurArmor, leg - ScratchDamage);
        REQUIRE(!MultiPlayer()->WeaponHitChunks.empty());
        const std::vector<std::vector<uint8_t>> ask = MCCoopDriftMessages({.Units = {target}});
        REQUIRE_EQ(ask.size(), 1);
        HandleAppCoopDrift(guest, ask.front());
        CHECK(MultiPlayer()->WeaponHitChunks.empty());

        HitMech(mech, MechRightLeg, ScratchDamage, true);
        std::vector<uint16_t> every(MultiPlayer()->CoopUnitCount());
        std::iota(every.begin(), every.end(), uint16_t{0});
        MultiPlayer()->SendCoopUnits(std::nullopt, every);
        CHECK(MultiPlayer()->WeaponHitChunks.empty());
        return {target};
    }

    /// <summary>
    /// Port-only (Redux HD; the workspace's SPEC-coop.md, "Who decides what"): the destruction test's host (the co-op
    /// sweep's finding 12). Two 'Mechs' center torsos are bared to a point of structure (resent, so the guest's stand
    /// alike) and lost to one hit each, its game deciding each as 1998's does. Its second 'Mech only disabled: its engine
    /// knocked out (a critical hit among the hits: disabled, its pilot out) past its countdown before, and its torso's
    /// first injury then, as X3-3's host had it (on a guest's game the hit lands alone, the torso's first injury and its
    /// loss in one frame, which blew it apart there). The guest's 'Mech blown apart: its torso's first injury and its
    /// loss in one hit, its engine's countdown starting with it.
    /// </summary>
    /// <returns>The units watched: the disabled 'Mech and the one blown apart.</returns>
    std::vector<uint16_t> DestructionAct()
    {
        const std::vector<uint16_t> ours = CommandersMechs(0);
        const std::vector<uint16_t> theirs = CommandersMechs(1);
        REQUIRE(ours.size() >= 2);
        REQUIRE(!theirs.empty());
        const std::array<uint16_t, 2> units{ours.back(), theirs.front()};
        MCBattleMech& disabled = RosterMech(units[0]);
        MCBattleMech& blown = RosterMech(units[1]);

        for (MCBattleMech* mech : {&disabled, &blown})
        {
            mech->Armor[CenterTorsoFront].CurArmor = 0.0f;
            MCBodyLocation& torso = mech->Body[MechCenterTorso];
            torso.CurInternalStructure = TorsoStructureLeft;
            torso.DamageState = TorsoHalfGone;
            CHECK(mech->CenterTorsoInjuredTime < 0.0f);
        }

        MultiPlayer()->SendCoopUnits(std::nullopt, units);
        const std::vector<MCCriticalSpace>& spaces = disabled.Body[MechCenterTorso].CriticalSpaces;
        const auto engine = std::ranges::find(spaces, disabled.Engine, &MCCriticalSpace::InventoryID);
        REQUIRE(engine != spaces.end());
        const auto space = static_cast<int32_t>(engine - spaces.begin());
        disabled.AddCriticalHitChunk(0, MechCenterTorso, space);
        disabled.HandleCriticalHit(MechCenterTorso, space);
        CHECK_EQ(disabled.Status, DisabledStatus);
        const float knockedOut = ScenarioTime;
        MCTwoGames::PlayTo("the engine's countdown",
                           [knockedOut] { return ScenarioTime > knockedOut + EngineBlowSeconds; });

        disabled.CenterTorsoInjuredTime = knockedOut;
        HitMech(disabled, CenterTorsoFront, TorsoBreakingDamage, true);
        HitMech(blown, CenterTorsoFront, TorsoBreakingDamage, true);
        CHECK_EQ(disabled.Body[MechCenterTorso].DamageState, LocationGone);
        CHECK_EQ(disabled.Status, DisabledStatus);
        CHECK_EQ(blown.Status, DestroyedStatus);
        return {units.begin(), units.end()};
    }

    /// <summary>
    /// The revive test's units (the 6 Dec review's c9-7): the guest's 'Mech, which its game alone disables, and the host's
    /// first, whose pilot its game alone hurts.
    /// </summary>
    std::vector<uint16_t> ReviveUnits()
    {
        const std::vector<uint16_t> theirs = CommandersMechs(1);
        const std::vector<uint16_t> ours = CommandersMechs(0);
        REQUIRE(!theirs.empty());
        REQUIRE(!ours.empty());
        return {theirs.front(), ours.front()};
    }

    /// <summary>
    /// Port-only (Redux HD; the workspace's SPEC-coop.md, "Drift"): the revive test's guest acts as a hit counted twice on
    /// its game alone would: its 'Mech's center torso lost (disabled here, its engine knocked out and its pilot out, while
    /// the host's runs on), and the host's first 'Mech's pilot hurt (his wounds alone apart, which the digest once missed).
    /// </summary>
    void ReviveAct(std::span<const uint16_t> units)
    {
        MCBattleMech& mech = RosterMech(units[0]);
        HitMech(mech, CenterTorsoFront, TorsoBreakingDamage, false);
        CHECK_EQ(mech.Status, DisabledStatus);
        CHECK(mech.EngineBlowTime > 0.0f);
        const std::shared_ptr<MCMechWarrior> pilot = RosterMech(units[1]).GetPilot();
        REQUIRE(pilot != nullptr);
        pilot->Injure(1.0f, 0);
    }

    /// <summary>
    /// This game's 'Mech <paramref name="index"/>, up, its engine whole and its pilot in it (the revive test's guest's,
    /// brought back by the host's resends), takes its player's order and walks off: a guest's sent through the host.
    /// </summary>
    void WalkOff(uint16_t index)
    {
        MCBattleMech& mech = RosterMech(index);
        CHECK_EQ(mech.Status, 0);
        CHECK(mech.EngineBlowTime < 0.0f);
        CHECK_EQ(mech.GetPilot()->Status, 0);
        const MCVector3D start = mech.GetPosition();
        const float tileSide = 1.0f / MCTerrain::OneOvermetersPerVertex;
        std::optional<MCVector3D> goal;

        for (const auto [x, y] : {std::pair(1, 0), std::pair(-1, 0), std::pair(0, 1), std::pair(0, -1), std::pair(1, 1),
                                  std::pair(-1, -1), std::pair(1, -1), std::pair(-1, 1)})
        {
            const MCVector3D there(start.X + static_cast<float>(x * WalkTiles) * tileSide,
                                   start.Y + static_cast<float>(y * WalkTiles) * tileSide, start.Z);

            if (const auto [row, col] = MCTestGame::CellAt(there); MCTestGame::CellPassable(row, col))
            {
                goal = there;
                break;
            }
        }

        REQUIRE(goal.has_value());
        const MCWayPathPoint point{*goal, true};
        MCTacticalOrder order;
        order.Reset(MCOrderOrigin::Player, MCTacticalOrderCode::MoveToPoint, 0);
        order.InitWayPath(std::span(&point, 1));
        order.MoveParams.Wait = 0;

        // The host's game gives its own units their orders itself.
        if (MultiPlayer()->IsServer == 0)
        {
            const std::array<int32_t, 1> parts{static_cast<int32_t>(mech.PartId)};
            MultiPlayer()->SendPlayerOrder(order, false, parts, {}, false);
        }
        else
        {
            mech.HandleTacticalOrder(order, 1, 0);
        }

        MCTwoGames::PlayTo("the 'Mech walking off",
                           [&mech, start, tileSide]
                           {
                               const MCVector3D at = mech.GetPosition();
                               return std::hypot(at.X - start.X, at.Y - start.Y) >= WalkedTiles * tileSide;
                           });
    }

    /// <summary>
    /// The digest-and-hit test's files (DigestHitAct): the host's digests held; the guest's frames held for round N, no
    /// look for a digest open (round DigestHitRounds: the act's last look over); the host's digest and hit of round N
    /// sent; what was sent of it taken by the guest. Its rounds: two whose hit follows the digest, then two whose digest
    /// comes between two hits, as a guest asks for what it missed in two digests running.
    /// </summary>
    constexpr std::string_view DigestsHeldFile = "digests-held";
    constexpr std::string_view FramesHeldFile = "frames-held-{}";
    constexpr std::string_view DigestSentFile = "digest-sent-{}";
    constexpr std::string_view DigestTakenFile = "digest-taken-{}";
    constexpr int32_t HitAfterRounds = 2;
    constexpr int32_t DigestHitRounds = 4;
    /// <summary>How long the guest's frames stay held once both are sent, for the loopback to bring them, and its poll.</summary>
    constexpr std::chrono::milliseconds LoopbackWait{100};
    constexpr std::chrono::milliseconds HeldPoll{5};

    /// <summary>The digest-and-hit test's file <paramref name="name"/> of round <paramref name="round"/>.</summary>
    std::filesystem::path RoundFile(const std::filesystem::path& folder, std::string_view name, int32_t round)
    {
        return folder / std::vformat(name, std::make_format_args(round));
    }

    /// <summary>
    /// Waits, this game's frames held, until <paramref name="path"/> is there: whether it came before
    /// MCTwoGames::PeerWait and the host's test's end.
    /// </summary>
    bool WaitHeld(const std::filesystem::path& path)
    {
        const auto deadline = std::chrono::steady_clock::now() + MCTwoGames::PeerWait;

        while (!std::filesystem::exists(path))
        {
            if (std::chrono::steady_clock::now() >= deadline || std::filesystem::exists(MCTwoGames::HostEnded))
            {
                return false;
            }

            std::this_thread::sleep_for(HeldPoll);
        }

        return true;
    }

    /// <summary>
    /// A hit on <paramref name="mech"/>'s right leg that goes with the host's next world-state update and the digest after
    /// it, then one on its torso, and the game a tenth of a second and more on, when shots may go early: that one waits
    /// for the next update, or the digest tells of a state the guest, taking all that was sent in one pass, never has.
    /// </summary>
    void HitDigestHit(MCBattleMech& mech)
    {
        MCMultiPlayer& game = *MultiPlayer();
        constexpr float JustPast = 0.01f;
        HitMech(mech, MechRightLeg, ScratchDamage, true);
        game.NextWorldStateUpdateTime = ScenarioTime - JustPast;
        game.CoopCheck.NextDigestTime = ScenarioTime - JustPast;
        game.UpdateClients();
        CHECK(game.CoopCheck.NextDigestTime > ScenarioTime);
        game.CoopCheck.NextDigestTime = std::numeric_limits<float>::max();
        HitMech(mech, CenterTorsoFront, ScratchDamage, true);
        ScenarioTime += MCMultiPlayer::EarlyShotsSeconds + JustPast;
        game.UpdateClients();
        CHECK(!game.WeaponHitChunks.empty());
    }

    /// <summary>
    /// Port-only (Redux HD; the workspace's SPEC-coop.md, "Drift"): the digest-and-hit test's host (the sweep of 42's
    /// s42-2). Its own digests held, it sends one of its own each round once the guest's frames are held, then hits the
    /// guest's 'Mech and sends the hit at once: the guest takes the two in one frame, as a guest running behind the host
    /// takes a digest and the next update's hits, its 'Mech then past the digest's state. Two rounds running, then two of
    /// a hit and a digest in one update and another hit just after (<see cref="HitDigestHit"/>); then its digests go on
    /// as before.
    /// </summary>
    /// <returns>The units watched: the guest's 'Mech.</returns>
    std::vector<uint16_t> DigestHitAct(const std::filesystem::path& folder)
    {
        const std::vector<uint16_t> theirs = CommandersMechs(1);
        REQUIRE(!theirs.empty());
        MCBattleMech& mech = RosterMech(theirs.front());
        constexpr int32_t HitsEach = std::max(HitAfterRounds, DigestHitRounds - HitAfterRounds);

        for (const int32_t location : std::array<int32_t, 3>{MechLeftLeg, MechRightLeg, CenterTorsoFront})
        {
            REQUIRE(mech.Armor[static_cast<size_t>(location)].CurArmor > static_cast<float>(HitsEach) * ScratchDamage);
        }

        MCMultiPlayer& game = *MultiPlayer();
        game.CoopCheck.NextDigestTime = std::numeric_limits<float>::max();
        MCTwoGames::Say(folder / DigestsHeldFile, "1");

        for (int32_t round = 0; round < DigestHitRounds; round++)
        {
            const std::filesystem::path held = RoundFile(folder, FramesHeldFile, round);
            MCTwoGames::PlayTo("the guest's frames held", [&held] { return std::filesystem::exists(held); });

            if (round < HitAfterRounds)
            {
                game.SendCoopDigest();
                HitMech(mech, MechLeftLeg, ScratchDamage, true);
                game.SendHeldUpdates();
            }
            else
            {
                HitDigestHit(mech);
            }

            // The guest's to take before this game sends any more.
            MCTwoGames::Say(RoundFile(folder, DigestSentFile, round), "1");
            CHECK(WaitHeld(RoundFile(folder, DigestTakenFile, round)));
        }

        const std::filesystem::path over = RoundFile(folder, FramesHeldFile, DigestHitRounds);
        MCTwoGames::PlayTo("the guest's last look over", [&over] { return std::filesystem::exists(over); });
        game.CoopCheck.NextDigestTime = ScenarioTime;
        return {theirs.front()};
    }

    /// <summary>
    /// The digest-and-hit test's guest: each round, with no look for a digest open, holds its frames until the host's
    /// digest and hit (or hits) are sent, then takes all in one frame (the digest's look opened, the hit taken).
    /// </summary>
    void DigestHitGuest(const std::filesystem::path& folder)
    {
        MCTwoGames::PlayTo("the host's digests held",
                           [&folder] { return std::filesystem::exists(folder / DigestsHeldFile); });
        const std::vector<uint16_t> theirs = CommandersMechs(1);
        REQUIRE(!theirs.empty());
        MCBattleMech& mech = RosterMech(theirs.front());
        const MCMultiPlayer::MCCoopCheck& check = MultiPlayer()->CoopCheck;

        for (int32_t round = 0; round <= DigestHitRounds; round++)
        {
            // A frame first: a digest the host sent before holding them comes in, its look then played out.
            MCTwoGames::PacedFrame();
            MCTwoGames::PlayTo("the guest's look over", [&check] { return !check.RoundEnd.has_value(); });
            MCTwoGames::Say(RoundFile(folder, FramesHeldFile, round), "1");

            if (round == DigestHitRounds)
            {
                break;
            }

            REQUIRE(WaitHeld(RoundFile(folder, DigestSentFile, round)));
            std::this_thread::sleep_for(LoopbackWait);
            const MCArmorLocation& leg = mech.Armor[round < HitAfterRounds ? MechLeftLeg : MechRightLeg];
            const float before = leg.CurArmor;
            MCTwoGames::PacedFrame();
            CHECK(check.RoundEnd.has_value());
            CHECK_EQ(leg.CurArmor, before - ScratchDamage);
            MCTwoGames::Say(RoundFile(folder, DigestTakenFile, round), "1");
        }
    }

    /// <summary>What a focused test's guest says after its lines, once done: the revive test's 'Mech walked off.</summary>
    constexpr std::string_view WalkedLine = "walked\n";

    /// <summary>
    /// A focused test's guest: acts (the revive test's), then plays until its units stand as the host's says (its file)
    /// for <see cref="FocusHoldSeconds"/> and each it destroyed has played its explosion, says its report, and ends.
    /// </summary>
    void PlayFocusAsGuest(const std::filesystem::path& folder, MCCoopPlay play)
    {
        MCTwoGames::PlayTo("the focused test's moment", [] { return ScenarioTime >= FocusActAt; });

        if (play == MCCoopPlay::Revive)
        {
            ReviveAct(ReviveUnits());
        }
        else if (play == MCCoopPlay::DigestHit)
        {
            DigestHitGuest(folder);
        }

        std::vector<uint16_t> units;
        std::optional<float> alikeSince;
        MCTwoGames::PlayTo("the units as the host's",
                           [&]
                           {
                               const auto host = ReadFocusHost(folder / FocusHostFile);

                               if (!host.has_value() || FocusLines(host->first) != host->second)
                               {
                                   alikeSince.reset();
                                   return false;
                               }

                               units = host->first;

                               if (!alikeSince.has_value())
                               {
                                   alikeSince = ScenarioTime;
                               }

                               return ScenarioTime >= *alikeSince + FocusHoldSeconds && ExplosionsPlayed(units);
                           });

        std::string after;

        if (play == MCCoopPlay::Revive)
        {
            WalkOff(units.front());
            after = WalkedLine;
        }

        MCTwoGames::Say(folder / FocusGuestFile, AskedLine(MultiPlayer()->CoopCheck.Asked) + FocusLines(units) + after);
    }

    /// <summary>
    /// A focused test's host: acts (the resend and destruction tests'), keeps its file of the units watched as they stand
    /// until the guest's report, and checks it: the guest's units as the host's, asked for none where the host's game
    /// decides, each once where the guest's game drifted on its own (the revive test, whose 'Mech then walked off).
    /// </summary>
    /// <returns>Whether the guest asked for any.</returns>
    bool PlayFocusAsHost(const std::filesystem::path& folder, MCCoopPlay play, uint32_t guest,
                         MCTestGuest::PeerProcess& ann)
    {
        MCTwoGames::PlayTo("the focused test's moment", [] { return ScenarioTime >= FocusActAt; });
        const std::vector<uint16_t> units = play == MCCoopPlay::Resend        ? ResendAct(guest)
                                            : play == MCCoopPlay::Destruction ? DestructionAct()
                                            : play == MCCoopPlay::DigestHit   ? DigestHitAct(folder)
                                                                              : ReviveUnits();
        const std::filesystem::path report = folder / FocusGuestFile;
        std::string said;
        MCTwoGames::PlayTo("the guest's report",
                           [&]
                           {
                               if (const std::string text = FocusHostText(units); text != said)
                               {
                                   MCTwoGames::Say(folder / FocusHostFile, text);
                                   said = text;
                               }

                               return std::filesystem::exists(report) || ann.Ended();
                           });

        std::istringstream theirs(WordsSaid(report));
        std::string asked;
        std::getline(theirs, asked);
        asked += "\n";
        std::cout << std::format("  the guest {}", asked);
        const bool revive = play == MCCoopPlay::Revive;
        CHECK_EQ(asked, AskedLine(revive ? static_cast<uint32_t>(units.size()) : 0));
        CHECK_EQ(std::string(std::istreambuf_iterator<char>(theirs), {}),
                 FocusLines(units) + std::string(revive ? WalkedLine : ""));
        return asked != AskedLine(0);
    }

    /// <summary>
    /// How far from a building, in meters, the 'Mech that takes it and the enemy unit beside it are set down (well within
    /// the range an enemy blocks a capture from), on the host's game, whose moves the guest's warps to.
    /// </summary>
    constexpr float CapturerMeters = 45.0f;
    constexpr float GuardMeters = 60.0f;
    /// <summary>How long, in the mission's seconds, a guest's game may take to show what an order came to.</summary>
    constexpr float CaptureSeenSeconds = 20.0f;
    /// <summary>
    /// The capture test's steps, a file each: the host's word that a step is ready for the guest, the part to take in it,
    /// then what the guest's game shows of that once it has done its part ("capture-guest-N").
    /// </summary>
    constexpr std::string_view CaptureHostFile = "capture-host-{}";
    constexpr std::string_view CaptureGuestFile = "capture-guest-{}";

    enum class MCCaptureStep
    {
        /// <summary>An enemy up beside the guest's building: both games refuse the capture.</summary>
        Guarded,
        /// <summary>The same enemy put to sleep by the script: the guest's order takes the building.</summary>
        Asleep,
        /// <summary>The host's 'Mech has taken the other building.</summary>
        HostTook,
        /// <summary>The guest orders that one captured too: refused with the same line, no enemy near.</summary>
        TakenAlready,
        /// <summary>An unarmed enemy vehicle the script lets the players capture: the guest's order takes it.</summary>
        Vehicle,
        Count,
    };

    /// <summary>
    /// What each step's part is to the players after it, on both games (PrizeSeen's words). A vehicle taken keeps its
    /// side, as in 1998: only a building changes hands.
    /// </summary>
    constexpr std::array<std::string_view, static_cast<size_t>(MCCaptureStep::Count)> CaptureShown{
        "theirs, not captured, to capture, an enemy too near", "ours, captured, nothing to capture, no enemy near",
        "ours, captured, nothing to capture, no enemy near",   "ours, captured, nothing to capture, no enemy near",
        "theirs, captured, nothing to capture, no enemy near",
    };

    /// <summary>The capture test's file <paramref name="name"/> of <paramref name="step"/>.</summary>
    std::filesystem::path CaptureFile(const std::filesystem::path& folder, std::string_view name, MCCaptureStep step)
    {
        return RoundFile(folder, name, static_cast<int32_t>(step));
    }

    /// <summary>What is numbered <paramref name="part"/>, the same on both games.</summary>
    std::shared_ptr<MCGameObject> PrizeOf(int32_t part)
    {
        const auto prize = std::dynamic_pointer_cast<MCGameObject>(ObjectList()->FindObjectFromPart(part));
        REQUIRE(prize != nullptr);
        return prize;
    }

    /// <summary>
    /// 1-1's building to capture <paramref name="which"/> (MCTestGame::MissionOneCaptures): the guest's and then the
    /// host's to take.
    /// </summary>
    std::shared_ptr<MCGameObject> CapturePrize(size_t which)
    {
        return PrizeOf(MCTestGame::TerrainObjectPart(MCTestGame::MissionOneCaptures[which]));
    }

    /// <summary>
    /// The first of the mission's enemy vehicles up without a weapon, by number, as a convoy's to capture (an armed one
    /// up blocks its own capture). An enemy's: an ally's or a neutral one isn't the players' either.
    /// </summary>
    std::shared_ptr<MCGameObject> VehiclePrize()
    {
        for (int32_t partId = MCMover::FirstPartId; partId < MCMover::EndPartId; partId++)
        {
            if (const std::shared_ptr<MCMover> mover = GetMoverFromPartId(partId);
                mover != nullptr && mover->ObjectClass == MCObjectClass::GroundVehicle &&
                mover->GetAlignment() == ClanTeam()->Alignment && mover->NumWeapons == 0 && mover->GetAwake() != 0 &&
                mover->IsDisabled() == 0 && mover->GetExists() != 0)
            {
                return mover;
            }
        }

        FAIL("no enemy vehicle without a weapon in the mission");
        return nullptr;
    }

    /// <summary>
    /// What this game's player is shown of <paramref name="prize"/>, by what the pointer over it goes by: its side,
    /// whether it is captured or to capture, and whether an enemy too near blocks that.
    /// </summary>
    std::string PrizeSeen(MCGameObject& prize)
    {
        const int32_t side = HomeTeam()->Alignment;
        return std::format("{}, {}captured, {}, {}", prize.GetAlignment() == side ? "ours" : "theirs",
                           prize.IsCaptured() != 0 ? "" : "not ",
                           prize.IsCaptureable() != 0 ? "to capture" : "nothing to capture",
                           prize.GetCaptureBlocker(side) != nullptr ? "an enemy too near" : "no enemy near");
    }

    /// <summary>
    /// This player's 'Mech <paramref name="index"/> ordered to capture <paramref name="prize"/>, as a click does.
    /// </summary>
    void OrderCaptureOf(uint16_t index, const std::shared_ptr<MCGameObject>& prize)
    {
        MCBattleMech& mech = RosterMech(index);
        MCTacticalOrder order;
        order.Reset(MCOrderOrigin::Player, MCTacticalOrderCode::Capture, 0);
        order.Target = prize;
        order.MoveParams.WayPath.Mode[0] = 1;

        if (MultiPlayer()->IsServer == 0)
        {
            const std::array<int32_t, 1> parts{static_cast<int32_t>(mech.PartId)};
            MultiPlayer()->SendPlayerOrder(order, false, parts, {}, false);
        }
        else
        {
            mech.HandleTacticalOrder(order, 1, 0);
        }
    }

    /// <summary>
    /// Every enemy unit up near <paramref name="prize"/> put to sleep as the mission's script does it (setObjectActive).
    /// </summary>
    void PutGuardsToSleep(MCGameObject& prize)
    {
        while (const std::shared_ptr<MCGameObject> guard = prize.GetCaptureBlocker(HomeTeam()->Alignment))
        {
            static_cast<void>(MCAblEffects::Make(
                {.Routine = MCAblRoutineKey::SetObjectActive, .Integers = {MCCoopIds::ToScript(guard->PartId), 0}}));
            REQUIRE_EQ(guard->GetAwake(), 0);
        }
    }

    /// <summary>
    /// The capture test's host: an enemy up beside the guest's building refuses the guest's order, as on both games'
    /// pointers; put to sleep by the script, it lets the guest's 'Mech take it. Then the host's own 'Mech takes the other,
    /// the guest's order to take that is refused, and the guest's 'Mech takes a vehicle. After each, the guest's game
    /// shows what was taken, or not, as this one does.
    /// </summary>
    void CaptureAsHost(const std::filesystem::path& folder, const MCTestGuest::PeerProcess& ann)
    {
        MCTwoGames::PlayTo("the capture test's moment", [] { return ScenarioTime >= FocusActAt; });
        const auto guestTakes = [&folder, &ann](MCCaptureStep step, MCGameObject& prize)
        {
            MCTwoGames::Say(CaptureFile(folder, CaptureHostFile, step),
                            std::to_string(static_cast<int32_t>(prize.PartId)));
            const std::filesystem::path said = CaptureFile(folder, CaptureGuestFile, step);
            MCTwoGames::PlayTo("the guest's look at what was taken",
                               [&said, &ann] { return std::filesystem::exists(said) || ann.Ended(); });
            const std::string_view shown = CaptureShown[static_cast<size_t>(step)];
            MCTest::Scope scope(std::format("step {}", static_cast<int32_t>(step)));
            CHECK_EQ(WordsSaid(said), shown);
            CHECK_EQ(PrizeSeen(prize), shown);
        };

        const std::shared_ptr<MCGameObject> guests = CapturePrize(0);
        const std::shared_ptr<MCGameObject> ours = CapturePrize(1);
        REQUIRE(guests->IsCaptureable() != 0);
        REQUIRE(ours->IsCaptureable() != 0);
        REQUIRE(!CommandersMechs(0).empty());
        REQUIRE(!CommandersMechs(1).empty());
        const std::shared_ptr<MCMover> guard = NearestEnemy(RosterMech(CommandersMechs(1).front()));
        REQUIRE(guard != nullptr);
        MCTestGame::SetDownBy(*guard, *guests, GuardMeters);
        MCTestGame::SetDownBy(RosterMech(CommandersMechs(1).front()), *guests, CapturerMeters);
        std::cout << std::format("  an enemy blocks a capture within {:.0f} m\n", BlockCaptureRange);
        REQUIRE(guests->GetCaptureBlocker(HomeTeam()->Alignment) != nullptr);
        guestTakes(MCCaptureStep::Guarded, *guests);

        PutGuardsToSleep(*guests);
        guestTakes(MCCaptureStep::Asleep, *guests);

        PutGuardsToSleep(*ours);
        const uint16_t mech = CommandersMechs(0).front();
        MCTestGame::SetDownBy(RosterMech(mech), *ours, CapturerMeters);
        OrderCaptureOf(mech, ours);
        MCTwoGames::PlayTo("the host's capture", [&ours] { return ours->IsCaptured() != 0; });
        guestTakes(MCCaptureStep::HostTook, *ours);
        guestTakes(MCCaptureStep::TakenAlready, *ours);

        const std::shared_ptr<MCGameObject> vehicle = VehiclePrize();
        static_cast<void>(MCAblEffects::Make(
            {.Routine = MCAblRoutineKey::SetCaptureable, .Integers = {MCCoopIds::ToScript(vehicle->PartId), 1}}));
        PutGuardsToSleep(*vehicle);
        MCTestGame::SetDownBy(RosterMech(CommandersMechs(1).front()), *vehicle, CapturerMeters);
        guestTakes(MCCaptureStep::Vehicle, *vehicle);
    }

    /// <summary>
    /// The capture test's guest: at each step the host readies, once its game shows an enemy near the building or not as
    /// the step has it, orders its 'Mech to capture it (but for the host's own), and says what its game then shows. An
    /// order refused is one its pilot answers with "cannot capture".
    /// </summary>
    void CaptureAsGuest(const std::filesystem::path& folder)
    {
        const uint16_t mech = CommandersMechs(1).front();
        const std::shared_ptr<MCMechWarrior> pilot = RosterMech(mech).GetPilot();
        REQUIRE(pilot != nullptr);
        // Every line the pilot says in a step, in order. The host's come in at the end of a frame and are said in the next,
        // several together where he took a shot as he answered: the last he said may not be his answer.
        std::vector<MCRadioMessageType> lines;
        const auto hearing = [&]
        {
            const MCMover& unit = RosterMech(mech);
            const std::vector<uint8_t> waiting(unit.RadioChunks[1].begin(),
                                               unit.RadioChunks[1].begin() + unit.NumRadioChunks[1]);
            MCTwoGames::PacedFrame();

            // (Said, as the last of them or the refusal itself is the last line he has said.)
            if (!waiting.empty() && pilot->LastMessageTime == ScenarioTime &&
                (pilot->LastMessageType == waiting.back() ||
                 pilot->LastMessageType == static_cast<int32_t>(MCRadioMessageType::CannotCapture)))
            {
                std::ranges::transform(waiting, std::back_inserter(lines),
                                       [](uint8_t line) { return static_cast<MCRadioMessageType>(line); });
            }
        };

        for (int32_t at = 0; at < static_cast<int32_t>(MCCaptureStep::Count); at++)
        {
            const auto step = static_cast<MCCaptureStep>(at);
            const std::filesystem::path word = CaptureFile(folder, CaptureHostFile, step);
            MCTwoGames::PlayTo("the host's word", [&word] { return std::filesystem::exists(word); });
            int32_t part = 0;
            REQUIRE(static_cast<bool>(std::istringstream(WordsSaid(word)) >> part));
            const std::shared_ptr<MCGameObject> prize = PrizeOf(part);
            const float from = ScenarioTime;
            lines.clear();

            if (step != MCCaptureStep::HostTook)
            {
                MCTwoGames::PlayTo("an enemy near the building or not, as the step has it",
                                   [&]
                                   {
                                       return (prize->GetCaptureBlocker(HomeTeam()->Alignment) != nullptr) ==
                                              (step == MCCaptureStep::Guarded);
                                   });
                OrderCaptureOf(mech, prize);
            }

            const auto shown = [&]
            {
                switch (step)
                {
                    case MCCaptureStep::Asleep:
                    case MCCaptureStep::HostTook:
                    case MCCaptureStep::Vehicle:
                        return prize->IsCaptured() != 0;
                    default:
                        return std::ranges::contains(lines, MCRadioMessageType::CannotCapture);
                }
            };

            // What this game is never told of ends the wait too: the host's check then says what is missing.
            MCTwoGames::PlayTo(
                "the step's end on the guest's game",
                [&] { return shown() || ScenarioTime >= from + CaptureSeenSeconds; }, hearing);
            std::string heard;

            for (const MCRadioMessageType line : lines)
            {
                heard += std::format(" {}", std::to_underlying(line));
            }

            std::cout << std::format("  step {}: over in {:.1f} s, the pilot's lines{}\n", at, ScenarioTime - from,
                                     heard.empty() ? " none" : heard);
            CHECK(shown());
            MCTwoGames::Say(CaptureFile(folder, CaptureGuestFile, step), PrizeSeen(*prize));
        }
    }

    /// <summary>
    /// Port-only (the workspace's SPEC-coop.md, "Between missions"): the planning screens' test. The guest's seat as the
    /// host changes it: points enough for a 'Mech of 1-1's store, its first 'Mech's armour cut and a weapon copy hit
    /// (twice); the store stocked with as many of everything (1-1's has no 'Mech left); what a guest's thing says while
    /// its order is out (MCLogisticsTabs').
    /// </summary>
    constexpr int32_t ScreensPoints = 2'000'000;
    constexpr int32_t ScreensStock = 3;
    constexpr uint8_t ScreensArmourCut = 3;
    constexpr uint8_t ScreensWeaponHits = 1;
    constexpr std::string_view PendingWords = "Waiting for the host";
    /// <summary>How far a slider's knob placed again from the points it stands for may be from where it was dragged.</summary>
    constexpr int32_t KnobRounding = 1;
    /// <summary>How many of a part the guest buys in one deal (fewer when the store has fewer).</summary>
    constexpr int32_t ScreensPartsBought = 2;
    /// <summary>The guest's seat in the planning screens' test (the deal's second).</summary>
    constexpr size_t ScreensGuestSeat = 1;
    /// <summary>The 'Mech the guest starts with, which its store buy mustn't share a file with.</summary>
    constexpr std::string_view GuestsCommando = "Commando W";

    /// <summary>The campaign screen this game shows.</summary>
    MCCampaignScreen& CampaignScreenHeld()
    {
        REQUIRE(MCCampaignMenu::Screen().has_value());
        REQUIRE(MCCampaignMenu::Shown());
        return MCCampaignMenu::Screen()->get();
    }

    /// <summary>Whether the planning screens' test switches its look as it goes (ScreensSwitched).</summary>
    bool SwitchesLooks = false;

    /// <summary>The other look shown by the player's switch (F7's), where the test switches.</summary>
    void SwitchLook()
    {
        if (!SwitchesLooks)
        {
            return;
        }

        const bool classic = MCMenusStyle::Classic();
        MCMenusStyle::Press();
        MCTwoGames::PacedFrame();
        // Pressed as the planning comes up, it is done once it's up.
        MCTwoGames::PlayTo("the other look", [classic] { return MCMenusStyle::Classic() != classic; });
        CHECK_EQ(CampaignScreenHeld().Classic().has_value(), !classic);
    }

    /// <summary>
    /// A co-op guest's move on its screen (<paramref name="move"/>): shown here at once (<paramref name="shown"/>, checked
    /// before any answer), one order sent (a knob's within the frames after); then the host's answer,
    /// <paramref name="expected"/>, taken by the screen (its lists filled again).
    /// </summary>
    void Ordered(std::string_view what, const std::function<void()>& move, MCCoopAnswer expected = MCCoopAnswer::Done,
                 const std::function<void()>& shown = {})
    {
        const MCTest::Scope scope(what);
        MCCoopSession& session = CoopSessionHeld();
        const uint16_t sent = session.OrdersSent;
        const uint16_t answered = session.OrdersAnswered;
        move();

        if (shown)
        {
            CHECK_EQ(session.OrdersAnswered, answered);
            shown();
        }

        // F7 with the order out: the other look says its answer.
        const bool switched = SwitchesLooks && !MCRmlDialogs::Shown();
        const bool classic = MCMenusStyle::Classic();

        if (switched)
        {
            MCMenusStyle::Press();
        }

        MCTwoGames::PlayTo(what, [&session, sent]
                           { return session.OrdersSent != sent && session.OrdersAnswered == session.OrdersSent; });
        CHECK_EQ(session.OrdersSent, static_cast<uint16_t>(sent + 1));
        CHECK_EQ(session.LastAnswer, expected);
        MCTwoGames::PacedFrame();
        MCTwoGames::PacedFrame();

        if (switched)
        {
            CHECK_EQ(MCMenusStyle::Classic(), !classic);

            // A refusal is said in the look the switch came to, its message holding the next one till it's closed.
            if (expected == MCCoopAnswer::Refused)
            {
                return;
            }

            SwitchLook();
            MCTwoGames::PacedFrame();
        }
    }

    /// <summary>The row of the force's 'Mech of file <paramref name="file"/> in GlobalLog().</summary>
    size_t ForceRow(std::string_view file)
    {
        const std::vector<std::shared_ptr<MCLogMech>>& force = GlobalLog()->ForceMechList->Mechs;
        const auto found = std::ranges::find(force, file, &MCLogMech::FileName);
        REQUIRE(found != force.end());
        return static_cast<size_t>(found - force.begin());
    }

    /// <summary>The callsign of the MechWarrior aboard the force's 'Mech of file <paramref name="file"/>; "-" with none.</summary>
    std::string AboardFile(std::string_view file)
    {
        // (A 'Mech carrying none has PilotIndex -1, which GetWarriorInfo reads as the first, as 1998's did.)
        const MCLogistics& logistics = *GlobalLog();
        const int32_t index = logistics.ForceMechList->Mechs[ForceRow(file)]->PilotIndex;
        std::shared_ptr<MCLogWarrior> pilot;
        logistics.AssignedWarriorList->GetWarriorInfo(index, pilot);
        return index >= 0 && pilot != nullptr ? pilot->Callsign : std::string("-");
    }

    /// <summary>Whether <paramref name="callsign"/> is among GlobalLog()'s spare MechWarriors.</summary>
    bool SpareWarrior(std::string_view callsign)
    {
        return std::ranges::contains(GlobalLog()->WarriorList->Warriors, callsign, &MCLogWarrior::Callsign);
    }

    /// <summary>The row of the screen's INVENTORY named <paramref name="who"/> (a part's name, a MechWarrior's callsign).</summary>
    size_t StockRow(const MCLogisticsTabs& tabs, std::string_view who)
    {
        const std::vector<MCLogisticsTabs::MCGood>& goods = tabs.StockGoods();
        const auto found = std::ranges::find(goods, who, &MCLogisticsTabs::MCGood::Who);
        REQUIRE(found != goods.end());
        return static_cast<size_t>(found - goods.begin());
    }

    /// <summary>The store's row of part <paramref name="masterID"/>.</summary>
    size_t StorePartRow(uint8_t masterID)
    {
        const std::vector<std::shared_ptr<MCLogInventoryItem>> store = MCStore::ListedParts();
        const auto found = std::ranges::find(store, masterID, &MCLogInventoryItem::MasterID);
        REQUIRE(found != store.end());
        return static_cast<size_t>(found - store.begin());
    }

    /// <summary>The spares of part <paramref name="masterID"/> in GlobalLog().</summary>
    std::shared_ptr<MCLogInventoryItem> SparePart(uint8_t masterID)
    {
        MCInventoryList& spares = *GlobalLog()->ComponentInventory;
        return spares.GetItemInfo(spares.GetIndexFromMasterID(masterID));
    }

    /// <summary>How many spares of part <paramref name="masterID"/> this game's lists hold.</summary>
    int32_t SpareCount(uint8_t masterID)
    {
        const std::shared_ptr<MCLogInventoryItem> spare = SparePart(masterID);
        return spare != nullptr ? spare->Count : 0;
    }

    /// <summary>The 'Mech in the 'MECH BAY's lab.</summary>
    MCLogMech& LabMech(const MCLogisticsTabs& tabs)
    {
        const std::shared_ptr<MCLogPart> unit = tabs.LabUnit();
        REQUIRE(unit != nullptr);
        REQUIRE_EQ(unit->PartType, 1);
        return static_cast<MCLogMech&>(*unit);
    }

    /// <summary>The PURCHASING deal on <paramref name="place"/>'s row <paramref name="row"/>, <paramref name="count"/> of it, confirmed.</summary>
    void Deal(MCLogisticsTabs& tabs, MCLogisticsTabs::MCPlace place, size_t row, int count = 1)
    {
        tabs.Pick(place, row);

        if (place == MCLogisticsTabs::MCPlace::Store)
        {
            tabs.PressDeal();
        }
        else
        {
            tabs.Sell();
        }

        REQUIRE(tabs.DealOpen());
        tabs.DealCount(count);
        tabs.DealConfirm();
    }

    /// <summary>
    /// The planning screens' test's guest: each move on its PURCHASING and 'MECH BAY an order through the host, as a
    /// player makes it (the screen's own calls), its thing waiting meanwhile; the seat replaced under its open 'MECH BAY
    /// by the host, the pick kept; a buy the host refuses said in a sentence. Its save said at the end.
    /// </summary>
    void PlanOnScreensAsGuest(const std::filesystem::path& folder)
    {
        using MCPlace = MCLogisticsTabs::MCPlace;
        using MCKnob = MCMechBay::MCKnob;
        MCCoopSession& session = CoopSessionHeld();
        MCCampaignScreen& screen = CampaignScreenHeld();
        MCLogisticsTabs& tabs = screen.Logistics();
        const auto show = [&screen](MCCampaignScreen::MCTab tab)
        {
            screen.ChooseTab(tab);
            MCTwoGames::PacedFrame();
        };

        // The 'MECH BAY, the Commando picked; the host changes the seat under it (points, damage): the same 'Mech picked.
        show(MCCampaignScreen::MCTab::MechBay);
        tabs.Pick(MCPlace::Force, 0);
        MCTwoGames::PacedFrame();
        const std::shared_ptr<MCLogPart> picked = tabs.LabUnit();
        REQUIRE(picked != nullptr);
        REQUIRE_EQ(picked->FileName, std::string(GuestsCommando));
        MCTwoGames::Say(folder / CoopGuestPickedSignal, "1");
        MCTwoGames::PlayTo("the host's change of this seat", [] { return ResourcePoints == ScreensPoints; });
        MCTwoGames::PacedFrame();
        CHECK(tabs.LabUnit() != picked);
        CHECK(tabs.LabUnit() == GlobalLog()->ForceMechList->Mechs.front());
        REQUIRE(!tabs.Rows().empty());
        CHECK(tabs.Rows().front().Picked);
        REQUIRE(MCMechBay::StructureDamaged(LabMech(tabs)));
        REQUIRE(MCMechBay::ItemsDamaged(LabMech(tabs)));

        // The armour slider dragged (the user's, 9 Dec: "show it now"): shown at once, nothing waiting, the drag's places
        // sent as one order (its last).
        const int32_t pointsBefore = ResourcePoints;
        const int32_t armourBefore = MCMechBay::Points(LabMech(tabs).Armor, false);
        const int32_t knob = MCMechBay::KnobAt(LabMech(tabs), MCKnob::Armor);
        const int32_t halfway = knob + (MCMechBay::KnobRight - knob) / 2;
        REQUIRE(halfway > knob + 1);
        const uint16_t sent = session.OrdersSent;
        tabs.MoveSlider(MCKnob::Armor, halfway - 1);
        CHECK(ResourcePoints < pointsBefore);
        CHECK(tabs.Rows().front().What != PendingWords);
        tabs.MoveSlider(MCKnob::Armor, halfway);
        CHECK(std::abs(MCMechBay::KnobAt(LabMech(tabs), MCKnob::Armor) - halfway) <= KnobRounding);
        CHECK_EQ(session.OrdersSent, sent);
        MCTwoGames::PlayTo("the slider's last place", [&session, sent]
                           { return session.OrdersSent == sent + 1 && session.OrdersAnswered == session.OrdersSent; });
        MCTwoGames::PacedFrame();
        CHECK(std::abs(MCMechBay::KnobAt(LabMech(tabs), MCKnob::Armor) - halfway) <= KnobRounding);
        CHECK(tabs.Rows().front().What != PendingWords);
        CHECK(ResourcePoints < pointsBefore);
        CHECK(MCMechBay::Points(LabMech(tabs).Armor, false) > armourBefore);

        // Taken back to its floor, as in single player: the repair refunded (the damage the 'Mech came with is kept
        // through the seat's states).
        Ordered("the armour slider taken back", [&tabs] { tabs.MoveSlider(MCKnob::Armor, MCMechBay::KnobLeft); });
        CHECK_EQ(ResourcePoints, pointsBefore);
        CHECK_EQ(MCMechBay::Points(LabMech(tabs).Armor, false), armourBefore);

        // REPAIR ALL; REFIT ALL, its window's REFIT the order.
        Ordered("REPAIR ALL", [&tabs] { tabs.RepairAll(); });
        CHECK(!MCMechBay::StructureDamaged(LabMech(tabs)));
        const auto refit = [](const std::function<void()>& press)
        {
            return [press]
            {
                press();
                MCTwoGames::PacedFrame();

                if (MCRmlDialogs::Shown())
                {
                    MCRmlDialogs::Dialog()->PressMain();
                }
            };
        };

        Ordered("REFIT ALL", refit([&tabs] { tabs.RefitAll(); }));
        CHECK(!MCMechBay::ItemsDamaged(LabMech(tabs)));

        // Damaged again by the host: REPAIR FORCE and REFIT FORCE.
        MCTwoGames::Say(folder / CoopGuestDamageSignal, "1");
        MCTwoGames::PlayTo("the host's second change",
                           [] { return MCMechBay::StructureDamaged(*GlobalLog()->ForceMechList->Mechs.front()); });
        MCTwoGames::PacedFrame();
        Ordered("REPAIR FORCE", [&tabs] { tabs.RepairForce(); });
        Ordered("REFIT FORCE", refit([&tabs] { tabs.RefitForce(); }));
        CHECK(!MCMechBay::StructureDamaged(*GlobalLog()->ForceMechList->Mechs.front()));
        CHECK(!MCMechBay::ItemsDamaged(*GlobalLog()->ForceMechList->Mechs.front()));

        // PURCHASING: two of a part, the store's most stocked (the host's buy and the refits have taken some), its row
        // waiting (pressed again meanwhile, no deal and nothing sent); one sold back.
        show(MCCampaignScreen::MCTab::Purchasing);
        tabs.ChooseKind(MCLogisticsTabs::MCKind::Components);
        MCTwoGames::PacedFrame();
        const std::vector<std::shared_ptr<MCLogInventoryItem>> store = MCStore::ListedParts();
        const auto part = std::ranges::max_element(store, {}, [](const std::shared_ptr<MCLogInventoryItem>& item)
                                                   { return MCStore::MostParts(item->Count); });
        REQUIRE(part != store.end());
        const int32_t copies = std::min(ScreensPartsBought, MCStore::MostParts((*part)->Count));
        REQUIRE(copies > 0);
        const uint8_t masterID = (*part)->MasterID;
        const std::string partName = MasterComponentList[masterID].Name;
        const int32_t each = MasterComponentList[masterID].ResourcePoints;
        const int32_t points = ResourcePoints;
        Ordered(
            "parts bought", [&] { Deal(tabs, MCPlace::Store, StorePartRow(masterID), copies); }, MCCoopAnswer::Done,
            [&]
            {
                CHECK_EQ(ResourcePoints, points - copies * each);
                CHECK(tabs.StoreGoods()[StorePartRow(masterID)].Why.empty());
            });
        CHECK_EQ(ResourcePoints, points - copies * each);
        CHECK(tabs.StoreGoods()[StorePartRow(masterID)].Why.empty());
        const std::shared_ptr<MCLogInventoryItem> spare = SparePart(masterID);
        REQUIRE(spare != nullptr);
        const int32_t salePrice = MCStore::Offer(*spare).Each;
        Ordered("a part sold", [&] { Deal(tabs, MCPlace::Stock, StockRow(tabs, partName)); });
        CHECK_EQ(ResourcePoints, points - copies * each + salePrice);

        // A 'Mech bought; at the 'MECH BAY into the force (the lab's then), the Commando's MechWarrior moved into it,
        // HAWK aboard the Commando, the new one's MechWarrior out.
        tabs.ChooseKind(MCLogisticsTabs::MCKind::Mechs);
        MCTwoGames::PacedFrame();
        const std::vector<MCLogisticsTabs::MCGood>& mechGoods = tabs.StoreGoods();
        const auto mechGood = std::ranges::find_if(mechGoods, [](const MCLogisticsTabs::MCGood& good)
                                                   { return !good.Off && !good.Who.contains("Commando"); });
        REQUIRE(mechGood != mechGoods.end());
        const size_t mechRow = static_cast<size_t>(mechGood - mechGoods.begin());
        REQUIRE(GlobalLog()->MechList->Mechs.empty());
        Ordered("a 'Mech bought", [&] { Deal(tabs, MCPlace::Store, mechRow); });
        REQUIRE_EQ(GlobalLog()->MechList->Mechs.size(), 1u);
        const std::string bought = GlobalLog()->MechList->Mechs.front()->FileName;
        REQUIRE(bought != GuestsCommando);

        show(MCCampaignScreen::MCTab::MechBay);
        tabs.ChooseStock(MCLogisticsTabs::MCStock::Mechs);
        MCTwoGames::PacedFrame();
        Ordered("the 'Mech into the force", [&tabs] { tabs.Send(MCPlace::Stored, 0); });
        REQUIRE_EQ(GlobalLog()->ForceMechList->Mechs.size(), 2u);
        CHECK_EQ(tabs.LabUnit()->FileName, bought);
        Ordered("HUNTER into the new 'Mech",
                [&] { tabs.Drop(MCPlace::Aboard, ForceRow(GuestsCommando), MCPlace::Force, ForceRow(bought)); });
        CHECK_EQ(AboardFile(GuestsCommando), std::string("-"));
        CHECK_EQ(AboardFile(bought), std::string("HUNTER"));
        tabs.Pick(MCPlace::Force, ForceRow(GuestsCommando));
        tabs.ChooseStock(MCLogisticsTabs::MCStock::MechWarriors);
        MCTwoGames::PacedFrame();
        Ordered("HAWK aboard the Commando", [&tabs] { tabs.Send(MCPlace::Stock, StockRow(tabs, "HAWK")); });
        CHECK_EQ(AboardFile(GuestsCommando), std::string("HAWK"));
        Ordered("HUNTER out", [&] { tabs.Send(MCPlace::Aboard, ForceRow(bought)); });
        CHECK_EQ(AboardFile(bought), std::string("-"));
        CHECK(SpareWarrior("HUNTER"));

        // A part out of the Commando to the spares, and fitted again.
        tabs.Pick(MCPlace::Force, ForceRow(GuestsCommando));
        tabs.ChooseStock(MCLogisticsTabs::MCStock::Components);
        MCTwoGames::PacedFrame();
        const size_t fitted = tabs.FittedRows().size();
        REQUIRE(fitted > 0);
        const uint8_t taken = MCMechBay::FittedCopies(LabMech(tabs)).front().Item->MasterID;
        Ordered("a part taken out", [&tabs] { tabs.Send(MCPlace::Fitted, 0); });
        CHECK_EQ(tabs.FittedRows().size(), fitted - 1);
        // The copy fitted off the spares at once, as on CLASSIC, before the host's answer: none fitted twice (red before:
        // the spare still there till the answer).
        const int32_t spares = SpareCount(taken);
        REQUIRE(spares > 0);
        Ordered(
            "the part fitted again",
            [&] { tabs.Send(MCPlace::Stock, StockRow(tabs, MasterComponentList[taken].Name)); }, MCCoopAnswer::Done,
            [&] { CHECK_EQ(SpareCount(taken), spares - 1); });
        CHECK_EQ(tabs.FittedRows().size(), fitted);
        CHECK_EQ(SpareCount(taken), spares - 1);

        // The new 'Mech out of the force and sold; HUNTER dismissed.
        Ordered("the 'Mech out of the force", [&] { tabs.Send(MCPlace::Force, ForceRow(bought)); });
        REQUIRE_EQ(GlobalLog()->MechList->Mechs.size(), 1u);
        show(MCCampaignScreen::MCTab::Purchasing);
        tabs.ChooseKind(MCLogisticsTabs::MCKind::Mechs);
        MCTwoGames::PacedFrame();
        const int32_t beforeSale = ResourcePoints;
        Ordered("the 'Mech sold", [&tabs] { Deal(tabs, MCPlace::Stored, 0); });
        CHECK(GlobalLog()->MechList->Mechs.empty());
        CHECK(ResourcePoints > beforeSale);
        tabs.ChooseKind(MCLogisticsTabs::MCKind::MechWarriors);
        MCTwoGames::PacedFrame();
        Ordered("HUNTER dismissed", [&tabs] { Deal(tabs, MCPlace::Stock, StockRow(tabs, "HUNTER")); });
        CHECK(!SpareWarrior("HUNTER"));

        // The host's view of the seat ahead (its points none): a buy refused, said in a sentence naming the part.
        MCTwoGames::Say(folder / CoopGuestRefusalSignal, "1");
        MCTwoGames::PlayTo("the host's seat without points",
                           [&folder] { return std::filesystem::exists(folder / CoopHostLoweredSignal); });
        tabs.ChooseKind(MCLogisticsTabs::MCKind::Components);
        MCTwoGames::PacedFrame();
        Ordered(
            "a buy the host refuses", [&] { Deal(tabs, MCPlace::Store, StorePartRow(masterID)); },
            MCCoopAnswer::Refused);
        const std::string refusal = std::format("{} wasn't bought: not enough RP.", partName);
        CHECK_EQ(ResourcePoints, 0);

        if (const MCOptionalRef<MCCampaignClassic> classic = screen.Classic(); classic.has_value())
        {
            CHECK_EQ(classic->get().MessageWords(), refusal);
            MCScreenInput::RealKey(SDL_SCANCODE_RETURN);
            CHECK(classic->get().MessageWords().empty());
        }
        else
        {
            CHECK_EQ(MCTestGuest::DialogText(), refusal);
            MCTestGuest::PressDialogOk();
        }

        std::cout << std::format("  the guest's screens: {}; {} bought and sold; HUNTER dismissed\n", CoopSeatText(),
                                 bought);
        SayBytes(folder / CoopGuestScreensFile, CoopSaveMade());
    }

    /// <summary>
    /// GlobalLog()'s force's first 'Mech comes back damaged: its armour cut, its first weapon or equipment hit, its
    /// engine hit <paramref name="engineHits"/> times, where no spare of that weapon is left.
    /// </summary>
    void DamageFirstMech(uint8_t engineHits = 0)
    {
        const MCLogistics& logistics = *GlobalLog();
        REQUIRE(!logistics.ForceMechList->Mechs.empty());
        MCLogMech& mech = *logistics.ForceMechList->Mechs.front();

        for (MCLogMech::ArmorPoints& location : mech.Armor)
        {
            location.CurArmor =
                location.CurArmor > ScreensArmourCut ? static_cast<uint8_t>(location.CurArmor - ScreensArmourCut) : 0;
        }

        const std::vector<MCMechBay::MCFittedCopy> copies = MCMechBay::FittedCopies(mech);
        REQUIRE(!copies.empty());
        copies.front().Copy->Hits = ScreensWeaponHits;
        MCMechBay::EngineOf(mech)->Hits = engineHits;

        if (const std::shared_ptr<MCLogInventoryItem> spare = SparePart(copies.front().Item->MasterID);
            engineHits != 0 && spare != nullptr)
        {
            spare->Count = 0;
            GlobalLog()->ReIndexInventory();
        }

        // (The damage it arrived with, its sliders there, as a save after a mission reads.)
        mech.TakeArrivalState();
        MCMechBay::PlaceKnobs(mech);
    }

    /// <summary>
    /// The planning screens' test's host: seat <see cref="ScreensGuestSeat"/>'s first 'Mech's armour cut and a weapon
    /// copy hit (and its points <paramref name="points"/>), and the seat's state sent.
    /// </summary>
    void DamageGuestSeat(MCCoopSession& session, std::optional<int32_t> points, uint8_t engineHits = 0)
    {
        {
            const MCCoopSeatInUse inUse(session.Campaign.Seats[ScreensGuestSeat].Company);
            DamageFirstMech(engineHits);

            if (points.has_value())
            {
                ResourcePoints = *points;
            }
        }

        session.SeatChanged(ScreensGuestSeat);
    }

    /// <summary>
    /// The planning screens' test's host: its own buy on its PURCHASING done at once (its seat sent once the frame's
    /// actions are done); the guest's seat changed under the guest's open 'MECH BAY, damaged again, then its points none
    /// in the host's save alone (the guest's view behind); both games' saves the same at the end.
    /// </summary>
    void PlanOnScreensAsHost(const std::filesystem::path& folder, MCCoopSession& session, MCTestGuest::PeerProcess& ann)
    {
        MCCampaignScreen& screen = CampaignScreenHeld();
        MCLogisticsTabs& tabs = screen.Logistics();
        screen.ChooseTab(MCCampaignScreen::MCTab::Purchasing);
        tabs.ChooseKind(MCLogisticsTabs::MCKind::Components);
        MCTwoGames::PacedFrame();
        const std::vector<std::shared_ptr<MCLogInventoryItem>> store = MCStore::ListedParts();
        const int32_t points = ResourcePoints;
        const auto part = std::ranges::find_if(
            store, [points](const std::shared_ptr<MCLogInventoryItem>& item)
            { return item->Count != 0 && MasterComponentList[item->MasterID].ResourcePoints <= points; });
        REQUIRE(part != store.end());
        const int32_t cost = MasterComponentList[(*part)->MasterID].ResourcePoints;
        const uint32_t revision = session.Revision;
        Deal(tabs, MCLogisticsTabs::MCPlace::Store, static_cast<size_t>(part - store.begin()));
        CHECK_EQ(ResourcePoints, points - cost);
        CHECK(!MCPlanningActions::Waiting());
        MCTwoGames::PlayTo("the host's seat sent", [&session, revision] { return session.Revision > revision; });

        const auto word = [&folder, &ann](std::string_view name)
        {
            MCTwoGames::PlayTo(name,
                               [&]
                               {
                                   // Switched as the guest's orders come, each a frame or so apart.
                                   SwitchLook();
                                   return std::filesystem::exists(folder / name) || ann.Ended();
                               });
            REQUIRE(std::filesystem::exists(folder / name));
        };

        word(CoopGuestPickedSignal);
        MCTestGame::StockStore(ScreensStock);
        DamageGuestSeat(session, ScreensPoints);
        word(CoopGuestDamageSignal);
        DamageGuestSeat(session, std::nullopt);

        // The guest's seat without points in this game's save alone, not told: its answers carry it.
        word(CoopGuestRefusalSignal);
        session.Campaign.Seats[ScreensGuestSeat].Company.ResourcePoints = 0;
        REQUIRE(session.HoldChange(ScreensGuestSeat));
        MCTwoGames::Say(folder / CoopHostLoweredSignal, "1");

        word(CoopGuestScreensFile);
        CHECK(BytesSaid(folder / CoopGuestScreensFile) == CoopSaveMade());
        CHECK(ann.Passed());
    }

    // ---- Port-only (Redux HD; co-op in CLASSIC): both games' repairs on CLASSIC's 'MECH BAY, by its mouse ----

    /// <summary>The engine's hits each game mends, and a drag's end at no place of its slider's: short of the track's.</summary>
    constexpr uint8_t ClassicEngineHits = 2;
    constexpr int32_t ClassicWholeEngine = MCMechBay::KnobRight - 4;
    /// <summary>A place past the engine's last level but one's, at none of its places either.</summary>
    constexpr int32_t ClassicWornEngine = 0x115;

    /// <summary>GlobalLog()'s force's first 'Mech, which CLASSIC's 'MECH BAY picks (a seat state makes it anew).</summary>
    MCLogMech& FirstForceMech()
    {
        REQUIRE(!GlobalLog()->ForceMechList->Mechs.empty());
        return *GlobalLog()->ForceMechList->Mechs.front();
    }

    /// <summary>The middle of a 'Mech row's lines <paramref name="rows"/>.</summary>
    constexpr int32_t MiddleOf(std::pair<int, int> rows)
    {
        return (rows.first + rows.second) / 2;
    }

    /// <summary>CLASSIC's 'MECH BAY, shown whole, its first 'Mech picked.</summary>
    void ShowClassicBay()
    {
        MCCampaignScreen& screen = CampaignScreenHeld();
        REQUIRE(screen.Classic().has_value());
        screen.ChooseTab(MCCampaignScreen::MCTab::MechBay);
        MCTwoGames::PacedFrame();
        MCTwoGames::PlayTo("CLASSIC's 'MECH BAY", [&screen] { return !screen.Classic()->get().Sliding(); });
        MCTwoGames::PacedFrame();
        REQUIRE(screen.Classic()->get().MechBay().PickedMech().get() == &FirstForceMech());
    }

    /// <summary>The first 'Mech's slider dragged with the mouse from where it is to <paramref name="place"/> on its track.</summary>
    void DragClassicSlider(MCMechBay::MCKnob knob, int32_t place)
    {
        const auto rows = MCClassicTokens::MechBay::KnobRows[static_cast<size_t>(knob)];
        const auto [x, y] = MCClassicStage::OnFirstRow(MCMechBay::KnobAt(FirstForceMech(), knob), MiddleOf(rows));
        MCClassicStage::StageDrag(x, y, MCClassicTokens::MechBay::UnitsLeft + place, y,
                                  MCClassicStage::LogisticsDragFrames);
    }

    /// <summary>One of the first 'Mech's buttons (<paramref name="rows"/>: REPAIR ALL's or REFIT ALL's) clicked.</summary>
    void ClickClassicButton(std::pair<int, int> rows)
    {
        constexpr int32_t FromRight = 20;
        const auto [x, y] =
            MCClassicStage::OnFirstRow(MCClassicTokens::MechBay::ButtonsRight - FromRight, MiddleOf(rows));
        MCClassicStage::StageClick(x, y);
    }

    /// <summary>
    /// The seat's damaged first 'Mech (DamageFirstMech, <see cref="ClassicEngineHits"/>) mended on CLASSIC's 'MECH BAY with
    /// the mouse: the armour's slider dragged on and taken back, the engine's dragged to the track's end between two of its
    /// places and back a level in one drag, REPAIR ALL, and REFIT ALL with its question's OK. <paramref name="settled"/>:
    /// the step's orders done, where they are a guest's.
    /// </summary>
    void MendOnClassicBay(const std::function<void(std::string_view)>& settled)
    {
        using MCKnob = MCMechBay::MCKnob;
        const int32_t points = ResourcePoints;
        const int32_t armour = MCMechBay::Points(FirstForceMech().Armor, false);
        const int32_t start = MCMechBay::KnobAt(FirstForceMech(), MCKnob::Armor);
        const int32_t engineCost = GlobalLog()->EngineCost;
        REQUIRE_EQ(MCMechBay::EngineOf(FirstForceMech())->Hits, ClassicEngineHits);

        // The armour part of the way, then back to its floor: refunded.
        DragClassicSlider(MCKnob::Armor, start + (MCMechBay::KnobRight - start) / 2);
        CHECK(ResourcePoints < points);
        settled("the armour's slider dragged");
        CHECK(MCMechBay::Points(FirstForceMech().Armor, false) > armour);
        CHECK(ResourcePoints < points);
        DragClassicSlider(MCKnob::Armor, MCMechBay::KnobLeft);
        settled("the armour's slider taken back");
        CHECK_EQ(MCMechBay::Points(FirstForceMech().Armor, false), armour);
        CHECK_EQ(ResourcePoints, points);

        // The engine whole, let go between two of the slider's places.
        DragClassicSlider(MCKnob::Engine, ClassicWholeEngine);
        settled("the engine's slider dragged");
        CHECK_EQ(MCMechBay::EngineOf(FirstForceMech())->Hits, 0);
        CHECK_EQ(ResourcePoints, points - ClassicEngineHits * engineCost);

        // Down a level, up again and down, in one drag: its last place the one it was first at.
        {
            const int32_t y = MCClassicTokens::MechBay::UnitsTop +
                              MiddleOf(MCClassicTokens::MechBay::KnobRows[static_cast<size_t>(MCKnob::Engine)]);
            const auto at = [y](int32_t place)
            { return MCClassicStage::OnStage(MCClassicTokens::MechBay::UnitsLeft + place, y); };
            const auto [x, pixelY] = at(MCMechBay::KnobAt(FirstForceMech(), MCKnob::Engine));
            MCScreenInput::PixelMove(x, pixelY, MCClassicStage::Frame);
            MCScreenInput::PixelButton(MCClassicStage::LeftButton, true, x, pixelY, MCClassicStage::Frame);
            float last = x;

            for (const int32_t place : {ClassicWornEngine, ClassicWholeEngine, ClassicWornEngine})
            {
                last = at(place).first;
                MCScreenInput::PixelMove(last, pixelY, MCClassicStage::Frame);
            }

            MCScreenInput::PixelButton(MCClassicStage::LeftButton, false, last, pixelY, MCClassicStage::Frame);
        }

        settled("the engine's slider down, up and down");
        CHECK_EQ(MCMechBay::EngineOf(FirstForceMech())->Hits, 1);
        CHECK_EQ(ResourcePoints, points - (ClassicEngineHits - 1) * engineCost);

        ClickClassicButton(MCClassicTokens::MechBay::RepairRows);
        settled("REPAIR ALL");
        CHECK(!MCMechBay::StructureDamaged(FirstForceMech()));
        CHECK(ResourcePoints < points - ClassicEngineHits * engineCost);

        // No spare for the weapon: the store's offered at its price. Cancelled, nothing changed; its OK buys and fits it.
        REQUIRE(MCMechBay::ItemsDamaged(FirstForceMech()));
        const size_t fitted = MCMechBay::FittedCopies(FirstForceMech()).size();
        const int32_t before = ResourcePoints;
        const int32_t price = MCMechBay::PlanRefit({GlobalLog()->ForceMechList->Mechs.front()}).Cost;
        REQUIRE(price > 0);
        const auto ask = []
        {
            ClickClassicButton(MCClassicTokens::MechBay::RefitRows);
            // (A guest's answers wait for the question to close.)
            MCTwoGames::PacedFrame();
            return CampaignScreenHeld().Classic()->get().MessageWords();
        };

        const std::string offer = std::format("Buy 1 part for {} RP?", MCGroupedPoints(price));
        CHECK_EQ(ask(), offer);
        MCScreenInput::RealKey(SDL_SCANCODE_ESCAPE);
        MCTwoGames::PacedFrame();
        CHECK(MCMechBay::ItemsDamaged(FirstForceMech()));
        CHECK_EQ(ResourcePoints, before);
        CHECK_EQ(ask(), offer);
        MCScreenInput::RealKey(SDL_SCANCODE_RETURN);
        settled("REFIT ALL and its offer's OK");
        CHECK(!MCMechBay::ItemsDamaged(FirstForceMech()));
        CHECK_EQ(MCMechBay::FittedCopies(FirstForceMech()).size(), fitted);
        CHECK_EQ(ResourcePoints, before - price);
    }

    /// <summary>
    /// The CLASSIC repairs' test's guest: on its 'MECH BAY as the host damages its seat, then mended there, each step's
    /// orders done by the host; its save said at the end.
    /// </summary>
    void RepairInClassicAsGuest(const std::filesystem::path& folder)
    {
        MCCoopSession& session = CoopSessionHeld();
        ShowClassicBay();
        MCTwoGames::Say(folder / CoopGuestOnBaySignal, "1");
        MCTwoGames::PlayTo("the host's change of this seat", [] { return ResourcePoints == ScreensPoints; });
        MCTwoGames::PacedFrame();
        uint16_t sent = session.OrdersSent;
        MendOnClassicBay(
            [&session, &sent](std::string_view step)
            {
                MCTwoGames::PlayTo(step, [&session, sent]
                                   { return session.OrdersSent != sent && !MCPlanningActions::AheadOfHost(); });
                MCTwoGames::PacedFrame();
                CHECK_EQ(session.LastAnswer, MCCoopAnswer::Done);
                CHECK(MCTestGuest::DialogText().empty());
                sent = session.OrdersSent;
            });
        SayBytes(folder / CoopGuestScreensFile, CoopSaveMade());
        MCTwoGames::PlayTo("the host's test's end", [] { return std::filesystem::exists(MCTwoGames::HostEnded); });
    }

    /// <summary>
    /// The CLASSIC repairs' test's host: its own damaged 'Mech mended on its 'MECH BAY, then the guest's seat damaged and
    /// mended by the guest; both games' saves the same at the end.
    /// </summary>
    void RepairInClassicAsHost(const std::filesystem::path& folder, MCCoopSession& session,
                               MCTestGuest::PeerProcess& ann)
    {
        const auto word = [&folder, &ann](std::string_view name)
        {
            MCTwoGames::PlayTo(name, [&] { return std::filesystem::exists(folder / name) || ann.Ended(); });
            REQUIRE(std::filesystem::exists(folder / name));
        };

        word(CoopGuestOnBaySignal);
        DamageFirstMech(ClassicEngineHits);
        ResourcePoints = ScreensPoints;
        session.OwnSeatChanged();
        ShowClassicBay();
        const uint32_t revision = session.Revision;
        MendOnClassicBay([](std::string_view) { MCTwoGames::PacedFrame(); });
        MCTwoGames::PlayTo("the host's seat sent", [&session, revision]
                           { return session.Revision > revision && !MCPlanningActions::AheadOfHost(); });

        DamageGuestSeat(session, ScreensPoints, ClassicEngineHits);
        word(CoopGuestScreensFile);
        CHECK(BytesSaid(folder / CoopGuestScreensFile) == CoopSaveMade());
    }

    // ---- Port-only (Redux HD; the release 16 review): seat states come while a guest's screen is busy ----

    /// <summary>The host's seat in the campaign (its first: CoopHostName's).</summary>
    constexpr size_t SyncHostSeat = 0;

    /// <summary>A guest's frame with its screen holding something (a deal's window, a carried thing, a knob).</summary>
    void BusyFrame()
    {
        MCPlanningActions::Busy();
        MCTwoGames::PacedFrame();
    }

    /// <summary>The host's own purchase: one of the first part of the store its points pay for, done and sent at once.</summary>
    void HostBuysAPart()
    {
        const std::vector<std::shared_ptr<MCLogInventoryItem>> store = MCStore::ListedParts();
        const int32_t points = ResourcePoints;
        const auto part = std::ranges::find_if(
            store, [points](const std::shared_ptr<MCLogInventoryItem>& item)
            { return item->Count != 0 && MasterComponentList[item->MasterID].ResourcePoints <= points; });
        REQUIRE(part != store.end());
        CHECK(MCCoopOrders::BuyParts((*part)->MasterID, 1) == std::optional(MCCoopAnswer::Done));
    }

    /// <summary>
    /// The seat states' order test's guest: its screen busy, its order's answer held, then the host's own change (a
    /// newer serial, the shop changed); its screen let go: the campaign's serial, its copy and its save the host's
    /// newest. Then busy again, the host's change, and a buy shown here that the host refuses: once let go, the copy
    /// kept is the host's, without the buy.
    /// </summary>
    void SyncSeatsAsGuest(const std::filesystem::path& folder)
    {
        MCCoopSession& session = CoopSessionHeld();
        const std::optional<size_t> own = session.OwnSeatIn;
        REQUIRE(own.has_value());
        const std::optional<size_t> hosts = SyncHostSeat;
        MCTwoGames::PlayTo("the host's serial noted",
                           [&folder] { return std::filesystem::exists(folder / SyncHostReadySignal); });

        // A part bought through the host, its answer held behind the busy screen.
        const int32_t points = ResourcePoints;
        const std::vector<std::shared_ptr<MCLogInventoryItem>> store = MCStore::ListedParts();
        const auto part = std::ranges::find_if(
            store, [points](const std::shared_ptr<MCLogInventoryItem>& item)
            { return item->Count != 0 && MasterComponentList[item->MasterID].ResourcePoints <= points; });
        REQUIRE(part != store.end());
        BusyFrame();
        CHECK(!MCCoopOrders::BuyParts((*part)->MasterID, 1).has_value());
        MCTwoGames::PlayTo("the answer held", [&session, own] { return session.HoldsStateOf(*own); }, BusyFrame);

        // The host's own change after it: taken (or, held too) while the screen is busy.
        const std::filesystem::path hostSave = folder / SyncHostSaveFile;
        MCTwoGames::PlayTo("the host's change", [&] { return std::filesystem::exists(hostSave); }, BusyFrame);
        const std::vector<uint8_t> newest = BytesSaid(hostSave);
        const std::expected<MCCoopCopy, std::string> facts = MCCoopCampaign::Facts(newest);
        REQUIRE(facts.has_value());
        MCTwoGames::PlayTo(
            "the host's change come",
            [&] { return session.HoldsStateOf(*hosts) || session.Campaign.Serial == facts->Serial; }, BusyFrame);

        // The screen let go: every state taken, the host's newest last.
        MCTwoGames::PlayTo("the held states taken",
                           [&]
                           {
                               return !session.HoldsStateOf(*own) && !session.HoldsStateOf(*hosts) &&
                                      session.OrdersAnswered == session.OrdersSent;
                           });
        MCTwoGames::PacedFrame();
        CHECK_EQ(session.Campaign.Serial, facts->Serial);
        MCCoopHostSide::WriteCopy(session);
        const std::expected<std::vector<uint8_t>, std::string> copy = MCCoopCampaign::ReadCopy(session.Campaign.Id);
        CHECK((copy.has_value() && *copy == newest));
        CHECK(CoopSaveMade() == newest);

        // The host's view of this seat without points, and its own change (a newer serial); then, the screen busy, a
        // buy shown here at once that the host refuses (its answer at that serial, after the change).
        MCTwoGames::Say(folder / SyncGuestLowerSignal, "1");
        const std::filesystem::path lowered = folder / SyncHostLoweredFile;
        MCTwoGames::PlayTo("the host's second change", [&] { return std::filesystem::exists(lowered); }, BusyFrame);
        const std::vector<uint8_t> refusing = BytesSaid(lowered);
        const std::expected<MCCoopCopy, std::string> later = MCCoopCampaign::Facts(refusing);
        REQUIRE(later.has_value());
        MCTwoGames::PlayTo(
            "the host's second change come",
            [&] { return session.HoldsStateOf(*hosts) || session.Campaign.Serial == later->Serial; }, BusyFrame);
        const std::vector<std::shared_ptr<MCLogInventoryItem>>& shop = GlobalLog()->PurchaseComponents->Items;
        const auto cheap = std::ranges::find_if(
            shop, [points = ResourcePoints](const std::shared_ptr<MCLogInventoryItem>& item)
            { return item->Count != 0 && MasterComponentList[item->MasterID].ResourcePoints <= points; });
        REQUIRE(cheap != shop.end());
        std::shared_ptr<MCLogInventoryItem> spare;
        CHECK(MCPlanningActions::BuyParts(**cheap, 1, MasterComponentList[(*cheap)->MasterID].ResourcePoints, spare)
                  .has_value());
        MCTwoGames::PlayTo("the refusal held", [&session, own] { return session.HoldsStateOf(*own); }, BusyFrame);

        // Let go: the buy undone, the copy kept the host's (its view of this seat), not this game's with the buy.
        MCTwoGames::PlayTo("the refusal taken",
                           [&]
                           {
                               return !session.HoldsStateOf(*own) && !session.HoldsStateOf(*hosts) &&
                                      session.OrdersAnswered == session.OrdersSent;
                           });
        MCTwoGames::PacedFrame();
        CHECK_EQ(session.LastAnswer, MCCoopAnswer::Refused);
        CHECK_EQ(ResourcePoints, 0);
        MCCoopHostSide::WriteCopy(session);
        const std::expected<std::vector<uint8_t>, std::string> kept = MCCoopCampaign::ReadCopy(session.Campaign.Id);
        CHECK((kept.has_value() && *kept == refusing));
        CHECK(CoopSaveMade() == refusing);

        if (!MCTestGuest::DialogText().empty())
        {
            MCTestGuest::PressDialogOk();
        }

        // A change of this seat's sent as one of the host's own waits (0.9.4's host: both at one serial), then that one: the
        // copy kept is the host's once both have come.
        MCTwoGames::Say(folder / SyncGuestPendingSignal, "1");
        const std::filesystem::path pending = folder / SyncHostPendingFile;
        MCTwoGames::PlayTo("the host's third change", [&pending] { return std::filesystem::exists(pending); });
        const std::vector<uint8_t> together = BytesSaid(pending);
        MCTwoGames::PlayTo("both seats of the one save", [&together] { return CoopSaveMade() == together; });
        MCTwoGames::PacedFrame();
        MCCoopHostSide::WriteCopy(session);
        const std::expected<std::vector<uint8_t>, std::string> whole = MCCoopCampaign::ReadCopy(session.Campaign.Id);
        CHECK((whole.has_value() && *whole == together));
        MCTwoGames::Say(folder / CoopGuestPlannedSignal, "1");
    }

    /// <summary>
    /// The seat states' order test's host: the guest's order answered, then its own change, its save said; then the
    /// guest's seat without points here alone, its own change again, its save said.
    /// </summary>
    void SyncSeatsAsHost(const std::filesystem::path& folder, MCCoopSession& session, MCTestGuest::PeerProcess& ann)
    {
        const uint32_t serial = session.Campaign.Serial;
        MCTwoGames::Say(folder / SyncHostReadySignal, "1");
        MCTwoGames::PlayTo("the guest's order answered",
                           [&session, &ann, serial] { return session.Campaign.Serial != serial || ann.Ended(); });
        REQUIRE(session.Campaign.Serial != serial);
        HostBuysAPart();
        SayBytes(folder / SyncHostSaveFile, CoopSaveMade());

        // The guest's seat without points in this game's save alone, then a change of its own (a newer serial, saved
        // with it): the guest's next buy is refused.
        MCTwoGames::PlayTo("the guest's ask", [&folder, &ann]
                           { return std::filesystem::exists(folder / SyncGuestLowerSignal) || ann.Ended(); });
        REQUIRE(std::filesystem::exists(folder / SyncGuestLowerSignal));
        const std::optional<size_t> guestSeat = session.Campaign.SeatOf(MCTestGuest::PlayerNamed(CoopGuestName)->Id);
        REQUIRE(guestSeat.has_value());
        session.Campaign.Seats[*guestSeat].Company.ResourcePoints = 0;
        REQUIRE(session.HoldChange(*guestSeat));
        HostBuysAPart();
        SayBytes(folder / SyncHostLoweredFile, CoopSaveMade());

        // A change of its own waiting to be sent as the guest's seat is changed and sent: no part of that one's save, its
        // own a newer one, sent after.
        MCTwoGames::PlayTo("the guest's copy kept", [&folder, &ann]
                           { return std::filesystem::exists(folder / SyncGuestPendingSignal) || ann.Ended(); });
        REQUIRE(std::filesystem::exists(folder / SyncGuestPendingSignal));
        ResourcePoints++;
        session.Campaign.Seats[*guestSeat].Company.ResourcePoints = 1;
        session.SeatChanged(*guestSeat);
        const uint32_t guests = session.Campaign.Serial;
        MCTwoGames::PacedFrame();
        session.OwnSeatChanged();
        CHECK_EQ(session.Campaign.Serial, guests + 1);
        SayBytes(folder / SyncHostPendingFile, CoopSaveMade());
        MCTwoGames::PlayTo("the guest's checks", [&folder, &ann]
                           { return std::filesystem::exists(folder / CoopGuestPlannedSignal) || ann.Ended(); });
        CHECK(ann.Passed());
    }

    // ---- Port-only (Redux HD; the workspace's SPEC-coop.md, "In the mission"): the players' controls together ----

    /// <summary>When, in the mission's seconds, the together test's host pauses: its start-up long over on both games.</summary>
    constexpr float TogetherPauseAt = 3.0f;
    /// <summary>The pool's strikes of each kind the together test gives every player's commander on both games.</summary>
    constexpr int32_t TogetherStrikes = 2;
    /// <summary>Frames a paused game is watched for, its time held (two seconds of the game's).</summary>
    constexpr int32_t TogetherWatchFrames = 30;
    /// <summary>Frames for a style's battle interface to be made and drawn before a shot.</summary>
    constexpr int32_t StyleFrames = 3;
    /// <summary>The supports the test's players call (MCBattleModel::SupportCommands): the host a small strike, the guest a sensor probe.</summary>
    constexpr int32_t TogetherHostSupport = MCBattleModel::SupportCommands[0];
    constexpr int32_t TogetherGuestSupport = MCBattleModel::SupportCommands[2];
    /// <summary>1-1's Clan Uller by the mission's number (MCCoopIds::FromScript gives the game's), whose pilot ejects.</summary>
    constexpr int32_t TogetherUllerPart = 896;
    /// <summary>
    /// A mover's salvage roll before any (MCMover::SalvageRoll), its status standing, and once blown apart (MCMover::Disable).
    /// </summary>
    constexpr int32_t NotRolled = -999;
    constexpr int32_t StandingStatus = 0;
    constexpr int32_t BlownApartStatus = 2;
    /// <summary>The window the together test's games play in: the shots' 1920x1080.</summary>
    constexpr int TogetherWindowWidth = 1920;
    constexpr int TogetherWindowHeight = 1080;
    /// <summary>CheckMouse's event for the mouse moving (MCScreenInput::SendMouse).</summary>
    constexpr int32_t MouseMove = 7;
    /// <summary>
    /// The together test's words: the host's pause and mark (its mark's spot), the guest's mark, its word it was held
    /// still under the banner (RESUME waits for it), the guest's pool once both strikes are called, the host's Uller as
    /// its salvage roll left it and the guest's sight of it alike, and the guest's end.
    /// </summary>
    constexpr std::string_view TogetherPausedFile = "together-paused";
    constexpr std::string_view TogetherMarkedFile = "together-marked";
    constexpr std::string_view TogetherHeldFile = "together-held";
    constexpr std::string_view TogetherMarkedAgainFile = "together-marked-again";
    constexpr std::string_view TogetherStruckFile = "together-struck";
    constexpr std::string_view TogetherSalvageFile = "together-salvage";
    constexpr std::string_view TogetherSalvageSeenFile = "together-salvage-seen";
    constexpr std::string_view TogetherEndedFile = "together-ended";
    /// <summary>What a line naming a strike's caller would hold: no game's chat has one.</summary>
    constexpr std::string_view StrikeCalledWords = " called ";
    /// <summary>What a guest's game says at its end.</summary>
    constexpr std::string_view TogetherEndedLine = "result 3 requested 0 session 1 results 1\n";

    /// <summary>The interface style's name in a shot's name.</summary>
    std::string_view StyleName(MCInterfaceStyle style)
    {
        return style == MCInterfaceStyle::Modern ? "modern" : "classic";
    }

    /// <summary>Player <paramref name="player"/>'s mark on this game's minimap now, if it shows one.</summary>
    std::optional<MCMapMark> MarkOf(int32_t player)
    {
        const std::vector<MCMapMark>& marks = TacticalInterface()->Battle().MarksAt(std::chrono::steady_clock::now());
        const auto mark = std::ranges::find(marks, player, &MCMapMark::PlayerNumber);
        return mark != marks.end() ? std::optional(*mark) : std::nullopt;
    }

    /// <summary>Where commander <paramref name="player"/>'s first unit (its lance's) stands.</summary>
    MCVector3D LanceSpot(int32_t player)
    {
        const int32_t lance = MCMover::FirstPartId + player * CommanderParts;

        for (int32_t partId = lance; partId < lance + MCMoverGroup::MaxMovers; partId++)
        {
            if (const std::shared_ptr<MCMover> mover = GetMoverFromPartId(partId);
                mover != nullptr && mover->GetCommanderId() == player)
            {
                return mover->GetPosition();
            }
        }

        FAIL(std::format("player {} has no unit in its lance", player));
        return {};
    }

    /// <summary>A spot's words in the test's files: its X and Y, as sent.</summary>
    std::string SpotWords(float x, float y)
    {
        return std::format("{} {}\n", x, y);
    }

    /// <summary>Every player's commander given the test's strikes of each kind the players call (the pool, alike on each).</summary>
    void GiveTogetherStrikes()
    {
        for (int32_t player = 0; player < MCForces::MaxPlayerCommanders; player++)
        {
            if (const std::shared_ptr<MCCommander> commander = CommanderById(player); commander != nullptr)
            {
                commander->SetNumSmallStrikes(TogetherStrikes);
                commander->SetNumSensorStrikes(TogetherStrikes);
            }
        }
    }

    /// <summary>Whether this game's chat has a line holding <paramref name="words"/>.</summary>
    bool ChatHas(std::string_view words)
    {
        return std::ranges::any_of(MultiPlayer()->Chat.Lines,
                                   [words](const MCLogChat::HistoryLine& line) { return line.Text.contains(words); });
    }

    /// <summary>A pool's words in the test's files: its small strikes and sensor probes left.</summary>
    std::string PoolOf(int32_t small, int32_t sensor)
    {
        return std::format("small {} sensor {}\n", small, sensor);
    }

    /// <summary>This game's pool as its own commander shows it.</summary>
    std::string PoolWords()
    {
        return PoolOf(HomeCommander()->NumSmallStrikes, HomeCommander()->NumSensorStrikes);
    }

    /// <summary>The together test's pool once the host's small strike and the guest's sensor probe are spent.</summary>
    std::string TogetherPoolSpent()
    {
        return PoolOf(TogetherStrikes - 1, TogetherStrikes - 1);
    }

    /// <summary>The three-game test's pool once CAT's sensor probe is spent.</summary>
    std::string ThreePoolSpent()
    {
        return PoolOf(TogetherStrikes, TogetherStrikes - 1);
    }

    /// <summary>The pause shown over the mission, if any.</summary>
    std::shared_ptr<MCPauseScreen> MissionPause()
    {
        return MCPauseScreen::Shows() ? MCRemadeTest::OnTop<MCPauseScreen>(MCRemadeTest::MCLayer::Mission) : nullptr;
    }

    /// <summary>The early end's question over the pause, if it shows.</summary>
    std::shared_ptr<MCQuestionWindow> MissionQuestion()
    {
        return MCRemadeTest::OnTop<MCQuestionWindow>(MCRemadeTest::MCLayer::Mission);
    }

    /// <summary>1-1's Uller on this game.</summary>
    std::shared_ptr<MCBattleMech> TogetherUller()
    {
        auto uller =
            std::dynamic_pointer_cast<MCBattleMech>(GetMoverFromPartId(MCCoopIds::FromScript(TogetherUllerPart)));
        REQUIRE(uller != nullptr);
        return uller;
    }

    /// <summary>A unit's state as the salvage roll leaves it: disabled, or blown apart.</summary>
    std::string SalvageWords(MCMover& mover)
    {
        return std::format("disabled {} status {}\n", mover.IsDisabled() != 0, mover.Status);
    }

    /// <summary>This game's battle in <paramref name="style"/>, drawn, saved as shot <paramref name="name"/>_style.</summary>
    void ShotInStyle(MCInterfaceStyle style, std::string_view name)
    {
        TacticalInterface()->SetStyle(style);
        // Drawn, so the shot is of these frames (the games kept in step draw nothing otherwise).
        MCTwoGames::DrawSteps = true;

        for (int32_t frame = 0; frame < StyleFrames; frame++)
        {
            MCTwoGames::PacedFrame();
        }

        MCTwoGames::DrawSteps = false;
        MCScreenInput::SaveWindowShot(std::format("{}_{}", name, StyleName(style)));
    }

    /// <summary>
    /// The capture test's salvage, a file a step for each game's list: the Uller on it, left whole; the Uller blown apart
    /// since, each game's SALVAGE page opened; the Uller taken off it by its salvage roll.
    /// </summary>
    enum class MCSalvageStep : uint8_t
    {
        Whole,
        Wrecked,
        RolledOff
    };

    constexpr std::string_view SalvageHostFile = "salvage-host-";
    constexpr std::string_view SalvageGuestFile = "salvage-guest-";
    /// <summary>How long the page stays open in a style, in the mission's seconds: past its look over the list (0.5 s).</summary>
    constexpr float SalvageOpenSeconds = 1.0f;

    /// <summary>
    /// This game's salvage as its SALVAGE page lists it, in its order: each thing's part as the mission's script numbers
    /// it, then its lines.
    /// </summary>
    std::string SalvageListed()
    {
        std::string text;

        for (const std::shared_ptr<MCGameObject>& object : TacticalInterface()->Battle().Salvage.Pins())
        {
            REQUIRE(object != nullptr);
            text += std::format("{}:", MCCoopIds::ToScript(object->PartId));

            for (const MCSalvageLines::MCLine& line : MCSalvageLines::Of(*object))
            {
                text += std::format(" [{}]", line.Text);
            }

            text += "\n";
        }

        return text;
    }

    /// <summary>What the mission's end would deal of this game's salvage: its 'Mechs' parts, then each component and how many.</summary>
    std::string SalvageDealt()
    {
        const MCMissionLogisticsBridge::MCMissionSalvage salvage = MCMissionLogisticsBridge::MissionSalvage();
        std::string text;

        for (const std::shared_ptr<MCBattleMech>& mech : salvage.Mechs)
        {
            text += std::format("mech {}\n", MCCoopIds::ToScript(mech->PartId));
        }

        for (const auto& [id, count] : salvage.Parts)
        {
            text += std::format("component {}: {}\n", id, count);
        }

        return text;
    }

    /// <summary>The SALVAGE page open in both styles, saved as shot <paramref name="name"/>_style.</summary>
    void OpenSalvage(std::string_view name)
    {
        TacticalInterface()->ShowPage(MCTacmapPage::Salvage);

        for (const MCInterfaceStyle style : {MCInterfaceStyle::Modern, MCInterfaceStyle::Classic})
        {
            const float from = ScenarioTime;
            MCTwoGames::PlayTo("SALVAGE open a while", [from] { return ScenarioTime >= from + SalvageOpenSeconds; });
            ShotInStyle(style, name);
        }
    }

    /// <summary>A game's file (SalvageHostFile, SalvageGuestFile) for <paramref name="step"/>.</summary>
    std::filesystem::path SalvageFile(const std::filesystem::path& folder, std::string_view whose, MCSalvageStep step)
    {
        return folder / std::format("{}{}", whose, static_cast<int32_t>(step));
    }

    /// <summary>The host's list, said to the guest: its game's comes to the same, line for line, in the same order.</summary>
    void SalvageAlike(const std::filesystem::path& folder, MCSalvageStep step, const MCTestGuest::PeerProcess& ann)
    {
        MCTest::Scope scope(std::format("salvage step {}", static_cast<int32_t>(step)));
        const std::string listed = SalvageListed();
        std::cout << std::format("  the salvage:\n{}", listed);
        MCTwoGames::Say(SalvageFile(folder, SalvageHostFile, step), listed);
        const std::filesystem::path seen = SalvageFile(folder, SalvageGuestFile, step);
        MCTwoGames::PlayTo("the guest's salvage",
                           [&seen, &ann] { return std::filesystem::exists(seen) || ann.Ended(); });
        CHECK_EQ(WordsSaid(seen), listed);
    }

    /// <summary>
    /// The guest's list, said to the host once it is the host's for <paramref name="step"/>, or after as long as a step
    /// gets.
    /// </summary>
    void SaySalvageAsHosts(const std::filesystem::path& folder, MCSalvageStep step)
    {
        const std::filesystem::path hosts = SalvageFile(folder, SalvageHostFile, step);
        MCTwoGames::PlayTo("the host's salvage", [&hosts] { return std::filesystem::exists(hosts); });
        const float from = ScenarioTime;
        MCTwoGames::PlayTo(
            "the same salvage on the guest's game",
            [&] { return SalvageListed() == WordsSaid(hosts) || ScenarioTime >= from + CaptureSeenSeconds; });
        MCTwoGames::Say(SalvageFile(folder, SalvageGuestFile, step), SalvageListed());
    }

    /// <summary>
    /// The capture test's end on its host: the Uller's pilot ejects, leaving it whole (its roll pinned), so it is salvage
    /// beside what the players took; the guest's list is the same, line for line, in the same order. Then it is blown
    /// apart, and each game's SALVAGE page opened: the lists stay alike, and what the end would deal is as before (the 25
    /// Dec review's 1: an open page took the wreck off the list the host deals from). Last, standing again on this game,
    /// it is blown apart by its salvage roll, as one the mission's script had listed: off both lists.
    /// </summary>
    void SalvageAsHost(const std::filesystem::path& folder, const MCTestGuest::PeerProcess& ann)
    {
        const std::shared_ptr<MCBattleMech> uller = TogetherUller();
        uller->SalvageRoll = 1;
        uller->HandleEjection();
        MCTwoGames::PlayTo("the Uller disabled", [&uller] { return uller->IsDisabled() != 0; });
        CHECK(std::ranges::contains(TacticalInterface()->Battle().Salvage.Pins(),
                                    std::static_pointer_cast<MCGameObject>(uller)));
        SalvageAlike(folder, MCSalvageStep::Whole, ann);
        const std::string dealt = SalvageDealt();
        std::cout << std::format("  dealt at the end:\n{}", dealt);
        OpenSalvage("coop_salvage");
        CHECK_EQ(SalvageDealt(), dealt);

        uller->GetObjectType()->HandleDestruction(*uller, 0);
        REQUIRE_EQ(uller->Status, BlownApartStatus);
        REQUIRE(uller->NetRosterIndex >= 0);
        const std::array<uint16_t, 1> wreck{static_cast<uint16_t>(uller->NetRosterIndex)};
        MultiPlayer()->SendCoopUnits(std::nullopt, wreck);
        OpenSalvage("coop_salvage_wreck");
        CHECK_EQ(SalvageDealt(), dealt);
        SalvageAlike(folder, MCSalvageStep::Wrecked, ann);

        uller->Status = StandingStatus;
        uller->SalvageRoll = 0;
        uller->Disable(0);
        CHECK_EQ(uller->Status, BlownApartStatus);
        CHECK(!std::ranges::contains(TacticalInterface()->Battle().Salvage.Pins(),
                                     std::static_pointer_cast<MCGameObject>(uller)));
        SalvageAlike(folder, MCSalvageStep::RolledOff, ann);
    }

    /// <summary>
    /// The capture test's end on its guest: what its SALVAGE page lists once that is the host's list, then once the Uller is
    /// blown apart here too, the page left open, and once it is off the host's. It stays in the mission until the host's checks are done.
    /// </summary>
    void SalvageAsGuest(const std::filesystem::path& folder)
    {
        SaySalvageAsHosts(folder, MCSalvageStep::Whole);
        OpenSalvage("coop_salvage_guest");
        const std::shared_ptr<MCBattleMech> uller = TogetherUller();
        MCTwoGames::PlayTo("the Uller blown apart here", [&uller] { return uller->Status == BlownApartStatus; });
        OpenSalvage("coop_salvage_guest_wreck");
        SaySalvageAsHosts(folder, MCSalvageStep::Wrecked);
        SaySalvageAsHosts(folder, MCSalvageStep::RolledOff);
        MCTwoGames::PlayTo("the host's test's end", [] { return std::filesystem::exists(MCTwoGames::HostEnded); });
    }

    /// <summary>An aborted mission's results left with REPLAY MISSION: its room again, in the same session.</summary>
    void BackToTheMissionsRoom()
    {
        const MCOptionalRef<MCResultsScreen> results = MCResultsMenu::Screen();
        REQUIRE(results.has_value());
        REQUIRE(results->get().RematchShown());
        const int32_t played = CoopSessionHeld().Campaign.Mission;
        const std::shared_ptr<MCFidpSession> matchRoom = MultiPlayer()->SessionManager->CurrentSession();
        results->get().Rematch();
        MCTwoGames::PlayTo("the mission's room again", [&matchRoom] { return InRoomKept(matchRoom); });
        CHECK_EQ(CoopSessionHeld().Campaign.Mission, played);
    }

    /// <summary>The together test's last part, its battle's units let go of: REPLAY MISSION on both games.</summary>
    void ReplayAsHost(const std::filesystem::path& folder, MCTestGuest::PeerProcess& ann)
    {
        BackToTheMissionsRoom();
        const std::filesystem::path guestRoom = folder / CoopGuestNextRoomFile;
        MCTwoGames::PlayTo("the guest in the room",
                           [&guestRoom, &ann] { return std::filesystem::exists(guestRoom) || ann.Ended(); });
        CHECK_EQ(WordsSaid(guestRoom), std::to_string(CoopSessionHeld().Campaign.Mission));
    }

    void ReplayAsGuest(const std::filesystem::path& folder)
    {
        BackToTheMissionsRoom();
        MCTwoGames::Say(folder / CoopGuestNextRoomFile, std::to_string(CoopSessionHeld().Campaign.Mission));
        MCTwoGames::PlayTo("the host's test's end", [] { return std::filesystem::exists(MCTwoGames::HostEnded); });
    }

    /// <summary>
    /// The together test's guest: its game paused by the host's (its time held, a banner naming the host in either
    /// style, no pause of its own to give), the host's mark on its minimap and its own sent back, the battle again at the
    /// host's resume, a sensor probe called from the pool and both strikes spent from it, the Uller's salvage as the
    /// host's roll left it (this game rolling none), then the host's abort: the mission over as single player's loss
    /// (3), this game still in the session, at the results.
    /// </summary>
    void PlayTogetherAsGuest(const std::filesystem::path& folder)
    {
        MCTwoGames::PlayTo("the host's pause", [] { return MCCoopMission::PausedByHost(); });
        CHECK(GamePaused);
        CHECK(!MCCoopMission::CanPause());
        const std::shared_ptr<MCCoopBanner> banner = MCCoopBanner::Made();
        REQUIRE(banner != nullptr);
        GiveTogetherStrikes();
        const float held = ScenarioTime;
        bool stood = true;
        const auto watched = [held, &stood](const std::function<bool()>& done)
        {
            return [held, &stood, done]
            {
                stood = stood && (!GamePaused || ScenarioTime == held);
                return done();
            };
        };

        // The host's mark, where the host said; this game's own sent back.
        MCTwoGames::PlayTo(
            "the host's mark",
            watched([&folder]
                    { return MarkOf(0).has_value() && std::filesystem::exists(folder / TogetherPausedFile); }));
        const std::optional<MCMapMark> hosts = MarkOf(0);
        REQUIRE(hosts.has_value());
        CHECK_EQ(SpotWords(hosts->X, hosts->Y), WordsSaid(folder / TogetherPausedFile));
        const MCVector3D spot = LanceSpot(HomeCommander()->GetId());
        MCCoopMission::Mark(spot);
        REQUIRE(MarkOf(1).has_value());
        MCTwoGames::Say(folder / TogetherMarkedFile, SpotWords(spot.X, spot.Y));

        // The banner over either style's battlefield, naming the host.
        for (const MCInterfaceStyle style : {MCInterfaceStyle::Modern, MCInterfaceStyle::Classic})
        {
            MCTest::Scope scope(StyleName(style));
            ShotInStyle(style, "coop_pause_banner");
            CHECK(banner->PlateShown());
            CHECK_EQ(banner->Words(), std::format("{} paused the mission.", CoopHostName));
            stood = stood && ScenarioTime == held;
        }

        // Enter, 1998's way out of its pause, ends nothing here.
        MCScreenInput::RealKey(SDL_SCANCODE_RETURN);

        for (int32_t frame = 0; frame < TogetherWatchFrames && GamePaused; frame++)
        {
            MCTwoGames::PacedFrame();
            stood = stood && (!GamePaused || ScenarioTime == held);
        }

        CHECK(GamePaused);
        CHECK_EQ(Mission()->EndScenarioRequested, 0);
        CHECK_EQ(ScenarioResult, 0u);
        // Its word that it was held throughout, which the host's RESUME waits for.
        MCTwoGames::Say(folder / TogetherHeldFile, "1");

        // RESUME on the host's game: the battle again here, the banner gone.
        MCTwoGames::PlayTo("the host's resume", watched([] { return !GamePaused && !MCCoopMission::PausedByHost(); }));
        CHECK(stood);
        CHECK(!banner->PlateShown());

        // Its mark again, at the map's middle, away from both lances, for the host's shot of both marks (the first's
        // few seconds are over by now).
        const MCVector3D middle;
        MCCoopMission::Mark(middle);
        MCTwoGames::Say(folder / TogetherMarkedAgainFile, SpotWords(middle.X, middle.Y));

        // A sensor probe from the pool: it and the host's strike spent here as on the host's game, the chat saying
        // nothing of either.
        MCTacticalInterface::CallStrike(TogetherGuestSupport, spot, nullptr, true, false, 0.0f);
        MCTwoGames::PlayTo("both strikes spent from the pool", [] { return PoolWords() == TogetherPoolSpent(); });
        CHECK(!ChatHas(StrikeCalledWords));
        MCTwoGames::Say(folder / TogetherStruckFile, PoolWords());

        // The Uller's salvage as the host's roll left it, this game rolling none.
        const std::shared_ptr<MCBattleMech> uller = TogetherUller();
        const std::filesystem::path salvage = folder / TogetherSalvageFile;
        MCTwoGames::PlayTo("the Uller as the host's roll left it", [&uller, &salvage]
                           { return std::filesystem::exists(salvage) && SalvageWords(*uller) == WordsSaid(salvage); });
        CHECK_EQ(uller->SalvageRoll, NotRolled);
        MCTwoGames::Say(folder / TogetherSalvageSeenFile, SalvageWords(*uller));

        // The host's ABORT: the mission over for everyone, a loss; this game stays in the session for the results.
        MCTwoGames::PlayTo("the host's abort", [] { return ScenarioResult != 0; });
        CHECK_EQ(ScenarioResult, MCCoopMission::EarlyEndResult);
        const int32_t requested = Mission()->EndScenarioRequested;
        MCTwoGames::PlayTo("the results", [] { return Mission()->ResultsUp(); });
        MCTwoGames::Say(folder / TogetherEndedFile,
                        std::format("result {} requested {} session {} results {}\n", ScenarioResult, requested,
                                    MCTestGuest::InSession() ? 1 : 0, Mission()->ResultsUp() ? 1 : 0));
    }

    /// <summary>
    /// The together test's host: pauses 1-1 for both games from its pause (PAUSED, its time held) and marks its first
    /// unit's spot, sees the guest's mark come back, resumes, marks the battlefield's middle with X (in either style),
    /// calls a small strike from the pool, sees both strikes spent and the pool alike on both games, ejects the Uller's
    /// pilot and rolls its salvage as single player's, then ABORT MISSION: the question naming the mission (in either
    /// style; CANCEL keeps the pause), and the mission over on both games as single player's loss, the guest still in
    /// the session at the results.
    /// </summary>
    void PlayTogetherAsHost(const std::filesystem::path& folder, MCTestGuest::PeerProcess& ann)
    {
        MCTwoGames::PlayTo("the pause's moment", [] { return ScenarioTime >= TogetherPauseAt; });
        REQUIRE(MCCoopMission::CanPause());
        GiveTogetherStrikes();
        MCScreenInput::RealKey(SDL_SCANCODE_ESCAPE);
        MCTwoGames::PlayTo("the pause", [] { return MissionPause() != nullptr; });
        const std::shared_ptr<MCPauseScreen> pause = MissionPause();
        CHECK_EQ(MCRemadeTest::Words(*pause, "name"), "Paused");
        CHECK_EQ(MCRemadeTest::Words(*pause, "leave"), "Abort mission");
        CHECK(GamePaused);
        CHECK(!TacticalInterface()->Battle().PausedBy.has_value());
        const float held = ScenarioTime;
        const float clock = ActualTime;
        const MCVector3D spot = LanceSpot(HomeCommander()->GetId());
        MCCoopMission::Mark(spot);
        MCTwoGames::Say(folder / TogetherPausedFile, SpotWords(spot.X, spot.Y));

        // The guest's mark, where it said, the battle and the script's clock held still meanwhile.
        const std::filesystem::path marked = folder / TogetherMarkedFile;
        MCTwoGames::PlayTo("the guest's mark", [&marked, &ann]
                           { return (MarkOf(1).has_value() && std::filesystem::exists(marked)) || ann.Ended(); });
        const std::optional<MCMapMark> guests = MarkOf(1);
        REQUIRE(guests.has_value());
        CHECK_EQ(SpotWords(guests->X, guests->Y), WordsSaid(marked));
        CHECK_EQ(ScenarioTime, held);
        CHECK_EQ(ActualTime, clock);
        const std::filesystem::path guestHeld = folder / TogetherHeldFile;
        MCTwoGames::PlayTo("the guest's banner and Enter",
                           [&guestHeld, &ann] { return std::filesystem::exists(guestHeld) || ann.Ended(); });
        CHECK_EQ(ScenarioTime, held);

        // RESUME.
        MCScreenInput::RealKey(SDL_SCANCODE_ESCAPE);
        MCTwoGames::PlayTo("the battle again", [] { return !GamePaused && MissionPause() == nullptr; });

        // The guest's mark again, at the map's middle, as the shots' second.
        const std::filesystem::path markedAgain = folder / TogetherMarkedAgainFile;
        MCTwoGames::PlayTo("the guest's mark again",
                           [&markedAgain, &ann]
                           {
                               const std::optional<MCMapMark> mark = MarkOf(1);
                               return (std::filesystem::exists(markedAgain) && mark.has_value() &&
                                       SpotWords(mark->X, mark->Y) == WordsSaid(markedAgain)) ||
                                      ann.Ended();
                           });
        CHECK(std::filesystem::exists(markedAgain));

        // X over the battlefield's middle: this player's mark there, on the minimap in either style.
        const std::shared_ptr<MCGuiObject> view = MainHolder()->GetActivePane();
        REQUIRE(view != nullptr);
        MCScreenInput::SendMouse(MouseMove, view->GlobalX() + view->Width() / 2, view->GlobalY() + view->Height() / 2,
                                 false);
        MCTwoGames::PacedFrame();
        const std::optional<MCVector3D> under = TacticalInterface()->SpotUnder(MouseScreenX, MouseScreenY);
        REQUIRE(under.has_value());
        MCScreenInput::RealKey(SDL_SCANCODE_X);
        MCTwoGames::PacedFrame();
        const std::optional<MCMapMark> keyed = MarkOf(0);
        REQUIRE(keyed.has_value());
        CHECK_EQ(SpotWords(keyed->X, keyed->Y), SpotWords(under->X, under->Y));

        for (const MCInterfaceStyle style : {MCInterfaceStyle::Modern, MCInterfaceStyle::Classic})
        {
            ShotInStyle(style, "coop_marks");
        }

        // A small strike from the pool where the host's first unit stands, the guest's sensor probe through this game.
        MCTacticalInterface::CallStrike(TogetherHostSupport, LanceSpot(HomeCommander()->GetId()), nullptr, true, false,
                                        0.0f);
        const std::filesystem::path struck = folder / TogetherStruckFile;
        MCTwoGames::PlayTo(
            "both strikes spent here and on the guest's game", [&struck, &ann]
            { return (PoolWords() == TogetherPoolSpent() && std::filesystem::exists(struck)) || ann.Ended(); });
        CHECK(!ChatHas(StrikeCalledWords));
        CHECK_EQ(PoolWords(), TogetherPoolSpent());
        CHECK_EQ(WordsSaid(struck), PoolWords());

        // The Uller's pilot ejects: this game rolls its salvage as single player's, the guest's game rolling none.
        const std::shared_ptr<MCBattleMech> uller = TogetherUller();
        REQUIRE_EQ(uller->SalvageRoll, NotRolled);
        uller->HandleEjection();
        MCTwoGames::PlayTo("the Uller disabled", [&uller] { return uller->IsDisabled() != 0; });
        CHECK(uller->SalvageRoll != NotRolled);
        const bool salvaged = std::ranges::contains(TacticalInterface()->Battle().Salvage.Pins(),
                                                    std::static_pointer_cast<MCGameObject>(uller));
        CHECK((salvaged || uller->Status == BlownApartStatus));
        MCTwoGames::Say(folder / TogetherSalvageFile, SalvageWords(*uller));
        const std::filesystem::path seen = folder / TogetherSalvageSeenFile;
        MCTwoGames::PlayTo("the guest's Uller", [&seen, &ann] { return std::filesystem::exists(seen) || ann.Ended(); });
        CHECK_EQ(WordsSaid(seen), SalvageWords(*uller));

        // ABORT MISSION asks first, the mission named (CANCEL keeps the pause), in either style.
        for (const MCInterfaceStyle style : {MCInterfaceStyle::Modern, MCInterfaceStyle::Classic})
        {
            MCTest::Scope scope(StyleName(style));
            TacticalInterface()->SetStyle(style);
            MCScreenInput::RealKey(SDL_SCANCODE_ESCAPE);
            MCTwoGames::PlayTo("the pause again", [] { return MissionPause() != nullptr; });
            REQUIRE(MCRemadeTest::Press(*MissionPause(), "leave"));
            MCTwoGames::PlayTo("the question", [] { return MissionQuestion() != nullptr; });
            CHECK_EQ(MCRemadeTest::Words(*MissionQuestion(), "heading"), "Abort Operation 1, Mission 1 for everyone?");
            CHECK_EQ(MCRemadeTest::Words(*MissionQuestion(), "yes"), "Abort");
            ShotInStyle(style, "coop_end_early");
            MCScreenInput::RealKey(SDL_SCANCODE_ESCAPE);
            MCTwoGames::PlayTo("the pause, the question gone", [] { return MissionQuestion() == nullptr; });
            CHECK(MissionPause() != nullptr);
            CHECK(GamePaused);
            CHECK_EQ(ScenarioResult, 0u);
            MCScreenInput::RealKey(SDL_SCANCODE_ESCAPE);
            MCTwoGames::PlayTo("the battle again", [] { return !GamePaused && MissionPause() == nullptr; });
        }

        // ABORT: the mission over on both games, a loss, nobody leaving the session.
        MCScreenInput::RealKey(SDL_SCANCODE_ESCAPE);
        MCTwoGames::PlayTo("the pause again", [] { return MissionPause() != nullptr; });
        REQUIRE(MCRemadeTest::Press(*MissionPause(), "leave"));
        MCTwoGames::PlayTo("the question", [] { return MissionQuestion() != nullptr; });
        REQUIRE(MCRemadeTest::Press(*MissionQuestion(), "yes"));
        CHECK_EQ(ScenarioResult, MCCoopMission::EarlyEndResult);
        CHECK_EQ(Mission()->EndScenarioRequested, 0);
        const std::filesystem::path ended = folder / TogetherEndedFile;
        MCTwoGames::PlayTo("the guest's end", [&ended, &ann] { return std::filesystem::exists(ended) || ann.Ended(); });
        CHECK_EQ(WordsSaid(ended), TogetherEndedLine);
        CHECK(Mission()->ResultsUp());
    }

    // ---- Port-only (Redux HD; the workspace's SPEC-coop.md, "In the mission" and "Leaving"): three games ----

    /// <summary>The three-game test's ports: BOB's room, and CAT's when it hosts the campaign again.</summary>
    constexpr std::string_view CoopThreePort = "29170";
    constexpr std::string_view CoopThreeRehostPort = "29179";
    /// <summary>The three-game test's option naming a guest's game (ANN's or CAT's), and the third player's name.</summary>
    constexpr std::string_view CoopThreeNameOption = "coop-three-name";
    constexpr std::string_view CoopThirdName = "CAT";
    constexpr size_t ThreePlayers = 3;
    /// <summary>
    /// The three-game test's words, each guest's with its name after: ANN seated (CAT then joins); a guest's save once
    /// it holds the host's, before the mission, and kept after it; the host's pause and mark; a guest's mark, its sight
    /// of all three, its pool once CAT's probe is spent; CAT's room open again; ANN's save in it; CAT's checks done.
    /// </summary>
    constexpr std::string_view ThreeAnnSeatedSignal = "three-ann-seated";
    constexpr std::string_view ThreeSaveFile = "three-save-";
    constexpr std::string_view ThreeBeforeFile = "three-before-";
    constexpr std::string_view ThreePausedFile = "three-paused";
    constexpr std::string_view ThreeMarkedFile = "three-marked-";
    constexpr std::string_view ThreeSawFile = "three-saw-";
    constexpr std::string_view ThreeStruckFile = "three-struck-";
    constexpr std::string_view ThreeKeptFile = "three-kept-";
    constexpr std::string_view ThreeRehostingSignal = "three-rehosting";
    constexpr std::string_view ThreeRejoinedFile = "three-rejoined";
    constexpr std::string_view ThreeRehostedFile = "three-rehosted";
    /// <summary>
    /// How old a player's own mark may grow before the three-game test marks again (a new mark replaces it), so that each
    /// game shows all three at once however the three games' frames fall.
    /// </summary>
    constexpr std::chrono::seconds MarkRefresh{2};

    /// <summary>The three-game test's file <paramref name="file"/> of player <paramref name="name"/>.</summary>
    std::filesystem::path ThreeWord(const std::filesystem::path& folder, std::string_view file, std::string_view name)
    {
        return folder / std::format("{}{}", file, name);
    }

    /// <summary>The network's player number of <paramref name="name"/> on this game (its marks' colour).</summary>
    int32_t PlayerNumberOf(std::string_view name)
    {
        const std::shared_ptr<MCFidpPlayer> player = MCTestGuest::PlayerNamed(name);
        REQUIRE(player != nullptr);
        return player->PlayerNumber;
    }

    /// <summary>This game's mark at <paramref name="spot"/> made again once it is <see cref="MarkRefresh"/> old.</summary>
    void KeepMark(const MCVector3D& spot)
    {
        const std::optional<MCMapMark> own = MarkOf(MultiPlayer()->SessionManager->MyPlayer()->PlayerNumber);

        if (!own.has_value() || std::chrono::steady_clock::now() - own->Made >= MarkRefresh)
        {
            MCCoopMission::Mark(spot);
        }
    }

    /// <summary>Whether this game's minimap shows the marks of all three players, BOB's, ANN's and CAT's.</summary>
    bool ShowsThreeMarks()
    {
        return std::ranges::all_of(std::array{CoopHostName, CoopGuestName, CoopThirdName},
                                   [](std::string_view name) { return MarkOf(PlayerNumberOf(name)).has_value(); });
    }

    /// <summary>The briefing up, every 'Mech this seat may drop dropped, and the mission's load on every game.</summary>
    void IntoThreeMission()
    {
        MCTwoGames::PlayTo("the briefing", [] { return MCCampaignMenu::Shown(); });
        IntoTheMission(DroppableUnits().size(), {});
    }

    /// <summary>
    /// A guest of a three-game test, ANN or CAT (<paramref name="name"/>), seated in BOB's new campaign at
    /// <paramref name="port"/> in turn (ANN seat 1, then CAT seat 2), the host's save held.
    /// </summary>
    void SitInThreeRoom(const std::filesystem::path& folder, std::string_view name, std::string_view port)
    {
        const bool third = name == CoopThirdName;
        const size_t seat = third ? 2 : 1;
        MCTwoGames::HostEnded = folder / CoopHostEndedSignal;
        REQUIRE(MCTestGame::StartLogistics());
        MCTestGuest::OpenLan();
        const std::filesystem::path before = third ? folder / ThreeAnnSeatedSignal : folder / CoopHostingSignal;
        MCTwoGames::PlayTo("its turn to join", [&before] { return std::filesystem::exists(before); });
        MCTestGuest::JoinFromLan(port, name);
        MCTwoGames::PlayTo("the host's campaign", HoldsHostsCampaign);
        CHECK_EQ(CoopSessionHeld().OwnSeat(), std::optional<size_t>(seat));
        // The save once the room's three are seated (ANN's is dealt again as CAT takes seat 2).
        MCTwoGames::PlayTo("every seat taken", [] { return CoopSessionHeld().Campaign.Seats.size() == ThreePlayers; });
        SayBytes(ThreeWord(folder, ThreeSaveFile, name), CoopSaveMade());
    }

    /// <summary>
    /// A guest's part of the three-game test, ANN's or CAT's (<paramref name="name"/>): seated in BOB's new campaign
    /// in turn (ANN seat 1, then CAT seat 2), the host's save held; in 1-1, paused by the host under its banner, its
    /// mark sent and all three shown, the battle again at the host's resume, CAT's probe named and the pool alike; then
    /// the host's game gone: the mission ended, nothing applied, the copy kept the one from before. CAT hosts it again
    /// from the briefing, ANN joins it in its own seat, and the room plays CAT's copy (the host's).
    /// </summary>
    void PlayThreeAsGuest(const std::filesystem::path& folder, std::string_view name)
    {
        const bool third = name == CoopThirdName;
        const size_t seat = third ? 2 : 1;
        SitInThreeRoom(folder, name, CoopThreePort);

        MCTwoGames::PlayTo("the briefing", [] { return MCCampaignMenu::Shown(); });
        const std::string id = CoopSessionHeld().Campaign.Id;
        const int32_t mission = CoopSessionHeld().Campaign.Mission;
        const std::vector<uint8_t> saved = CoopSaveMade();
        IntoThreeMission();
        SayBytes(ThreeWord(folder, ThreeBeforeFile, name), saved);

        // The host's pause: held still under the banner naming BOB.
        MCTwoGames::PlayTo("the host's pause", [] { return MCCoopMission::PausedByHost(); });
        const std::shared_ptr<MCCoopBanner> banner = MCCoopBanner::Made();
        REQUIRE(banner != nullptr);
        CHECK(banner->PlateShown());
        CHECK(banner->Words().contains(std::format("{} paused the mission.", CoopHostName)));
        GiveTogetherStrikes();
        const float held = ScenarioTime;
        bool stood = true;
        const MCVector3D spot = LanceSpot(HomeCommander()->GetId());
        MCCoopMission::Mark(spot);
        MCTwoGames::Say(ThreeWord(folder, ThreeMarkedFile, name), SpotWords(spot.X, spot.Y));
        MCTwoGames::PlayTo("all three marks",
                           [&]
                           {
                               KeepMark(spot);
                               stood = stood && (!GamePaused || ScenarioTime == held);
                               return ShowsThreeMarks() && std::filesystem::exists(folder / ThreePausedFile);
                           });
        std::istringstream paused(WordsSaid(folder / ThreePausedFile));
        float hostX = 0.0f;
        float hostY = 0.0f;
        paused >> hostX >> hostY;
        const std::optional<MCMapMark> hosts = MarkOf(PlayerNumberOf(CoopHostName));
        REQUIRE(hosts.has_value());
        CHECK_EQ(SpotWords(hosts->X, hosts->Y), SpotWords(hostX, hostY));
        MCTwoGames::Say(ThreeWord(folder, ThreeSawFile, name), "1");
        MCTwoGames::PlayTo("the host's resume",
                           [&]
                           {
                               stood = stood && (!GamePaused || ScenarioTime == held);
                               return !GamePaused && !MCCoopMission::PausedByHost();
                           });
        CHECK(stood);
        CHECK(!banner->PlateShown());

        // CAT's sensor probe from the pool, spent on every game.
        if (third)
        {
            MCTacticalInterface::CallStrike(TogetherGuestSupport, spot, nullptr, true, false, 0.0f);
        }

        MCTwoGames::PlayTo("CAT's probe spent from the pool", [] { return PoolWords() == ThreePoolSpent(); });
        MCTwoGames::Say(ThreeWord(folder, ThreeStruckFile, name), PoolWords());

        // The host's game gone: the mission over here, nothing applied, the copy kept the one from before.
        const int32_t dropped = MCDeploy::TeamTons();
        MCTwoGames::PlayTo("the host's game gone", [] { return MultiPlayer()->CoopHostGone; });
        CHECK(!MCScenario::RunsScript());
        MCTwoGames::PlayTo("the results", [] { return Mission()->ResultsUp(); });
        CHECK_EQ(ScenarioResult, 0u);

        // The weight left for the tonnage bonus is the drop's, BOB's tons still in it (the scan's co-op 13).
        {
            const std::shared_ptr<const MCScenario> scenario = Scenario();
            const auto bonus =
                std::ranges::find_if(std::views::iota(0, MCObjectiveList::MaxObjectives), [&scenario](int32_t slot)
                                     { return scenario->Objectives[slot].Type == MCScenarioObjective::TonnageBonus; });
            REQUIRE(bonus != std::views::iota(0, MCObjectiveList::MaxObjectives).end());
            CHECK(MCDeploy::TeamTons() < dropped);
            CHECK_EQ(scenario->Objectives[*bonus].Points,
                     (MaxDeployTonnage - dropped) / scenario->BonusTonnageDivisor * scenario->BonusPointsPerTon);
        }

        const MCOptionalRef<MCResultsScreen> results = MCResultsMenu::Screen();
        REQUIRE(results.has_value());
        results->get().MoveOn();
        MCTwoGames::PlayTo("the LAN games", MCTestGuest::OnLan);
        const std::expected<std::vector<uint8_t>, std::string> kept = MCCoopCampaign::ReadCopy(id);
        REQUIRE(kept.has_value());
        CHECK(*kept == saved);
        SayBytes(ThreeWord(folder, ThreeKeptFile, name), *kept);

        if (third)
        {
            // CAT hosts its copy again, at its mission: ANN, whom the campaign knows, sits in its own seat.
            MCTestGuest::HostFromLan(std::format("127.0.0.1:{}", CoopThreeRehostPort), name, CoopGameName,
                                     static_cast<int32_t>(ThreePlayers));
            MCTwoGames::PlayTo("its own room", MCTestGuest::InRoom);
            MCSessionManager& manager = *MultiPlayer()->SessionManager;
            GlobalLog()->Room.Assign(manager.MyPlayerID, 1, 0);
            REQUIRE(MCCoopSession::HostKept(id));
            CHECK_EQ(CoopSessionHeld().Campaign.SeatOf(manager.MyPlayerID), std::optional<size_t>(seat));
            CHECK_EQ(CoopSessionHeld().Campaign.Mission, mission);
            std::ofstream(folder / ThreeRehostingSignal).put('1');
            MCTwoGames::PlayTo("ANN in its own seat",
                               []
                               {
                                   const std::shared_ptr<MCFidpPlayer> ann = MCTestGuest::PlayerNamed(CoopGuestName);
                                   return ann != nullptr &&
                                          CoopSessionHeld().Campaign.SeatOf(ann->Id) == std::optional<size_t>(1);
                               });
            GlobalLog()->Room.Assign(MCTestGuest::PlayerNamed(CoopGuestName)->Id, 1, 1);
            const std::filesystem::path rejoined = folder / ThreeRejoinedFile;
            MCTwoGames::PlayTo("ANN's save", [&rejoined] { return std::filesystem::exists(rejoined); });
            const bool same = BytesSaid(rejoined) == CoopSaveMade();
            CHECK(same);
            MCTwoGames::Say(folder / ThreeRehostedFile,
                            std::format("{}, ANN's save the host's: {}\n", RehostedLine(mission, CoopMission), same));
            return;
        }

        // ANN joins CAT's room: seated by its key in its own seat, the room's save CAT's copy, the one from before.
        MCTwoGames::PlayTo("CAT's room", [&folder] { return std::filesystem::exists(folder / ThreeRehostingSignal); });
        MCTestGuest::JoinFromLan(CoopThreeRehostPort, name);
        MCTwoGames::PlayTo("CAT's campaign", HoldsHostsCampaign);
        CHECK_EQ(CoopSessionHeld().OwnSeat(), std::optional<size_t>(seat));
        CHECK_EQ(CoopSessionHeld().Campaign.Id, id);
        CHECK_EQ(CoopSessionHeld().Campaign.Mission, mission);
        const std::vector<uint8_t> again = CoopSaveMade();
        CHECK(again == saved);
        SayBytes(folder / ThreeRejoinedFile, again);
        MCTwoGames::PlayTo("CAT's checks", [&folder] { return std::filesystem::exists(folder / ThreeRehostedFile); });
    }

    /// <summary>The games of a three-game test's guests, ANN's then CAT's, their words in <paramref name="folder"/>.</summary>
    std::vector<std::unique_ptr<MCTestGuest::PeerProcess>> ThreeGuests(const std::filesystem::path& folder)
    {
        std::vector<std::unique_ptr<MCTestGuest::PeerProcess>> guests;

        for (const std::string_view name : {CoopGuestName, CoopThirdName})
        {
            guests.push_back(std::make_unique<MCTestGuest::PeerProcess>(
                name, std::vector<std::pair<std::string, std::string>>{
                          {std::string(CoopGuestFolderOption), MCFileSystem::ToUtf8(folder)},
                          {std::string(CoopThreeNameOption), std::string(name)}}));
        }

        return guests;
    }

    /// <summary>
    /// The host of a three-game test: BOB's new campaign in a room of three at <paramref name="port"/>, ANN then CAT
    /// seated as they come (<see cref="SitInThreeRoom"/>), ready for its planning.
    /// </summary>
    void OpenThreeRoom(const std::filesystem::path& folder, std::string_view port,
                       const std::function<bool()>& guestEnded)
    {
        // BOB's new campaign, ANN and then CAT seated as they come (seats 1 and 2), each holding its save.
        REQUIRE(MCTestGame::StartLogistics());
        MCTestGuest::OpenLan();
        MCTestGuest::HostFromLan(std::format("127.0.0.1:{}", port), CoopHostName, CoopGameName,
                                 static_cast<int32_t>(ThreePlayers));
        MCTwoGames::PlayTo("the room", MCTestGuest::InRoom);
        MCSessionManager& manager = *MultiPlayer()->SessionManager;
        MCRoomModel& room = GlobalLog()->Room;
        room.Assign(manager.MyPlayerID, 1, 0);
        REQUIRE(MCCoopSession::HostNew(CoopStartFile));
        std::ofstream(folder / CoopHostingSignal).put('1');

        for (size_t seat = 1; seat < ThreePlayers; seat++)
        {
            const std::string_view name = seat == 1 ? CoopGuestName : CoopThirdName;
            MCTwoGames::PlayTo(std::format("{} seated", name),
                               [&]
                               {
                                   const std::shared_ptr<MCFidpPlayer> player = MCTestGuest::PlayerNamed(name);
                                   return (player != nullptr && MCTestGuest::RoomShowsReady(player->Id) &&
                                           CoopSessionHeld().Campaign.SeatOf(player->Id) == std::optional(seat)) ||
                                          guestEnded();
                               });
            REQUIRE(MCTestGuest::PlayerNamed(name) != nullptr);
            room.Assign(MCTestGuest::PlayerNamed(name)->Id, 1, static_cast<int32_t>(seat));

            if (seat == 1)
            {
                std::ofstream(folder / ThreeAnnSeatedSignal).put('1');
            }
        }

        MCTwoGames::PlayTo("the mission's data check",
                           [&room] { return room.CanStart && MCTestGuest::DialogText().empty(); });
    }

    /// <summary>
    /// The host's part of the three-game test: BOB's new campaign in a room of three, ANN then CAT seated as they come,
    /// every game holding its save; 1-1 loaded on all three, paused here (PAUSED, the time held) and marked, all three
    /// marks shown on every game in three colours, resumed; CAT's probe spent and the pool alike on every game; then
    /// this game drops as a crash leaves it: each guest's mission ends, each keeps the copy from before, and CAT's room
    /// hosts it again with ANN in its own seat, playing CAT's copy.
    /// </summary>
    void PlayThreeAsHost()
    {
        MCScratchFolder folder("mc_tests_coop_three", CoopThreePort);
        // Before this game opens its sockets, which the peers would hold too.
        const std::vector<std::unique_ptr<MCTestGuest::PeerProcess>> guests = ThreeGuests(folder.Path());

        struct MCHostEnd
        {
            std::filesystem::path Signal;
            ~MCHostEnd() { std::ofstream(Signal).put('1'); }
        } const ended{folder.Path() / CoopHostEndedSignal};
        const auto guestEnded = [&guests]
        { return std::ranges::any_of(guests, [](const auto& guest) { return guest->Ended(); }); };

        // BOB's new campaign, ANN and then CAT seated as they come (seats 1 and 2), each holding its save.
        OpenThreeRoom(folder.Path(), CoopThreePort, guestEnded);
        MCSessionManager& manager = *MultiPlayer()->SessionManager;
        CHECK_EQ(PlayerNumberOf(CoopGuestName), 1);
        CHECK_EQ(PlayerNumberOf(CoopThirdName), 2);
        const std::vector<uint8_t> saved = CoopSaveMade();

        for (const std::string_view name : {CoopGuestName, CoopThirdName})
        {
            const std::filesystem::path said = ThreeWord(folder.Path(), ThreeSaveFile, name);
            MCTwoGames::PlayTo(std::format("{}'s save", name),
                               [&said, &guestEnded] { return std::filesystem::exists(said) || guestEnded(); });
            CHECK(BytesSaid(said) == saved);
        }

        const MCGuiHandle<MCRoomScreen> screen = RoomScreen();
        REQUIRE(screen);
        MCTwoGames::PlayTo("BEGIN PLANNING", [&screen] { return screen->Seen().CanBegin; });
        screen->PressBegin();
        const std::vector<uint8_t> before = CoopSaveMade();
        IntoThreeMission();

        for (const std::string_view name : {CoopGuestName, CoopThirdName})
        {
            const std::filesystem::path said = ThreeWord(folder.Path(), ThreeBeforeFile, name);
            MCTwoGames::PlayTo(std::format("{}'s mission", name),
                               [&said, &guestEnded] { return std::filesystem::exists(said) || guestEnded(); });
            CHECK(BytesSaid(said) == before);
        }

        // The pause, and every player's mark on every game in its own colour.
        MCTwoGames::PlayTo("the pause's moment", [] { return ScenarioTime >= TogetherPauseAt; });
        GiveTogetherStrikes();
        MCScreenInput::RealKey(SDL_SCANCODE_ESCAPE);
        MCTwoGames::PlayTo("the pause", [] { return MissionPause() != nullptr; });
        CHECK_EQ(MCRemadeTest::Words(*MissionPause(), "name"), "Paused");
        const float held = ScenarioTime;
        const MCVector3D spot = LanceSpot(HomeCommander()->GetId());
        MCCoopMission::Mark(spot);
        MCTwoGames::Say(folder.Path() / ThreePausedFile, SpotWords(spot.X, spot.Y));
        const auto sawBoth = [&folder]
        {
            return std::ranges::all_of(
                std::array{CoopGuestName, CoopThirdName}, [&folder](std::string_view name)
                { return std::filesystem::exists(ThreeWord(folder.Path(), ThreeSawFile, name)); });
        };

        MCTwoGames::PlayTo("all three marks here and the guests'",
                           [&]
                           {
                               KeepMark(spot);
                               return (ShowsThreeMarks() && sawBoth()) || guestEnded();
                           });
        CHECK(ShowsThreeMarks());
        CHECK_EQ(ScenarioTime, held);
        const std::set<uint8_t> colours{MCCoopMission::MarkColor(0), MCCoopMission::MarkColor(1),
                                        MCCoopMission::MarkColor(2)};
        CHECK_EQ(colours.size(), ThreePlayers);

        for (const std::string_view name : {CoopGuestName, CoopThirdName})
        {
            const std::optional<MCMapMark> mark = MarkOf(PlayerNumberOf(name));
            REQUIRE(mark.has_value());
            CHECK_EQ(SpotWords(mark->X, mark->Y), WordsSaid(ThreeWord(folder.Path(), ThreeMarkedFile, name)));
        }

        MCScreenInput::RealKey(SDL_SCANCODE_ESCAPE);
        MCTwoGames::PlayTo("the battle again", [] { return !GamePaused && MissionPause() == nullptr; });

        // CAT's probe: the pool alike on all three.
        const auto struck = [&folder]
        {
            return std::ranges::all_of(
                std::array{CoopGuestName, CoopThirdName}, [&folder](std::string_view name)
                { return std::filesystem::exists(ThreeWord(folder.Path(), ThreeStruckFile, name)); });
        };

        MCTwoGames::PlayTo("CAT's probe spent on every game",
                           [&] { return (PoolWords() == ThreePoolSpent() && struck()) || guestEnded(); });
        CHECK_EQ(PoolWords(), ThreePoolSpent());

        for (const std::string_view name : {CoopGuestName, CoopThirdName})
        {
            CHECK_EQ(WordsSaid(ThreeWord(folder.Path(), ThreeStruckFile, name)), PoolWords());
        }

        // The drop: this game's links closed at once, as a crash does, and no frame again.
        manager.HandsOn = true;
        REQUIRE(manager.LeaveSession());
        std::cout << std::format("  the host's game dropped at {:.0f} s\n", ScenarioTime);

        for (size_t guest = 0; guest < guests.size(); guest++)
        {
            const std::string_view name = guest == 0 ? CoopGuestName : CoopThirdName;
            const std::filesystem::path kept = ThreeWord(folder.Path(), ThreeKeptFile, name);
            REQUIRE(WordWithoutFrames(kept, *guests[guest]));
            CHECK(BytesSaid(kept) == before);
        }

        const std::filesystem::path rehosted = folder.Path() / ThreeRehostedFile;
        REQUIRE(WordWithoutFrames(rehosted, *guests[1]));
        CHECK_EQ(WordsSaid(rehosted),
                 std::format("{}, ANN's save the host's: true\n", RehostedLine(CoopFirstMission, CoopMission)));

        for (const std::unique_ptr<MCTestGuest::PeerProcess>& guest : guests)
        {
            CHECK(guest->Passed());
        }
    }

    /// <summary>The planning test of three games: its port, and a guest's word that its planning is up.</summary>
    constexpr std::string_view ThreePlanningPort = "29424";
    constexpr std::string_view ThreePlannedFile = "three-planned-";

    /// <summary>
    /// A guest's part of the planning test of three games: seated, its planning up; then the host's game gone: its
    /// planning over too, the LAN games up saying why, its copy the host's last save.
    /// </summary>
    void PlanThreeAsGuest(const std::filesystem::path& folder, std::string_view name)
    {
        SitInThreeRoom(folder, name, ThreePlanningPort);
        MCTwoGames::PlayTo("the briefing", [] { return MCCampaignMenu::Shown(); });
        const std::string id = CoopSessionHeld().Campaign.Id;
        const std::vector<uint8_t> saved = CoopSaveMade();

        // Port fix (the user's 21 Dec): the host named in UTF-8 as typed, its ™ too (it was in the chat's bytes, not
        // UTF-8): this game's copy of the host's name given one before the host leaves.
        constexpr std::string_view TradeMarkUtf8 = "\xe2\x84\xa2";
        MCSessionManager& session = *MultiPlayer()->SessionManager;
        const auto host =
            std::ranges::find(session.Players, CoopHostName, [](const auto& player) { return player->Name; });
        REQUIRE(host != session.Players.end());
        const std::string hostName = std::string(CoopHostName) + std::string(TradeMarkUtf8);
        (*host)->Name = hostName;

        MCTwoGames::Say(ThreeWord(folder, ThreePlannedFile, name), "1");
        MCTwoGames::PlayTo("the LAN games", [] { return MCTestGuest::OnLan() && !MCScreenChange::Running(); });
        CHECK(MCTestGuest::DialogText().contains(hostName));
        const std::expected<std::vector<uint8_t>, std::string> kept = MCCoopCampaign::ReadCopy(id);
        REQUIRE(kept.has_value());
        CHECK(*kept == saved);
        SayBytes(ThreeWord(folder, ThreeKeptFile, name), *kept);
    }

    /// <summary>
    /// The host's part of the planning test of three games: BOB's room of three into its planning, which its game then
    /// leaves, as EXIT does; each guest's copy its last save.
    /// </summary>
    void PlanThreeAsHost()
    {
        MCScratchFolder folder("mc_tests_coop_three_planning", ThreePlanningPort);
        const std::vector<std::unique_ptr<MCTestGuest::PeerProcess>> guests = ThreeGuests(folder.Path());

        const auto guestEnded = [&guests]
        { return std::ranges::any_of(guests, [](const auto& guest) { return guest->Ended(); }); };
        OpenThreeRoom(folder.Path(), ThreePlanningPort, guestEnded);
        const MCGuiHandle<MCRoomScreen> screen = RoomScreen();
        REQUIRE(screen);
        MCTwoGames::PlayTo("BEGIN PLANNING", [&screen] { return screen->Seen().CanBegin; });
        screen->PressBegin();
        MCTwoGames::PlayTo("the briefing", [] { return MCCampaignMenu::Shown(); });
        const std::vector<uint8_t> saved = CoopSaveMade();

        for (const std::string_view name : {CoopGuestName, CoopThirdName})
        {
            const std::filesystem::path planned = ThreeWord(folder.Path(), ThreePlannedFile, name);
            MCTwoGames::PlayTo(std::format("{}'s planning", name),
                               [&planned, &guestEnded] { return std::filesystem::exists(planned) || guestEnded(); });
        }

        MCSessionManager& manager = *MultiPlayer()->SessionManager;
        manager.HandsOn = true;
        REQUIRE(manager.LeaveSession());

        for (size_t guest = 0; guest < guests.size(); guest++)
        {
            const std::filesystem::path kept =
                ThreeWord(folder.Path(), ThreeKeptFile, guest == 0 ? CoopGuestName : CoopThirdName);
            REQUIRE(WordWithoutFrames(kept, *guests[guest]));
            CHECK(BytesSaid(kept) == saved);
        }

        for (const std::unique_ptr<MCTestGuest::PeerProcess>& guest : guests)
        {
            CHECK(guest->Passed());
        }
    }

    /// <summary>The trades' tests of three games: their ports, and their words, a guest's with its name after.</summary>
    constexpr std::string_view ThreeTradesPort = "29546";
    constexpr std::string_view ThreeTradesLossyPort = "29548";
    constexpr std::string_view ThreeTradedFile = "three-traded-";
    constexpr std::string_view ThreeTradesSaveFile = "three-trades-save";
    constexpr std::string_view ThreeTradesHeldFile = "three-trades-held-";
    /// <summary>ANN's loan, its gift to CAT, and what it asks CAT for the Mad Cat, in RP.</summary>
    constexpr int32_t TradesLoan = 10'000;
    constexpr int32_t TradesGift = 1'000;
    constexpr int32_t TradesPrice = 500;
    constexpr size_t AnnsSeat = 1;
    constexpr size_t CatsSeat = 2;

    /// <summary>This game's trade <paramref name="trade"/> sent, the last word of its own answered first; its number.</summary>
    uint32_t SendTrade(const MCCoopTrade& trade)
    {
        MCCoopSession& session = CoopSessionHeld();
        std::optional<uint32_t> number;
        MCTwoGames::PlayTo("a trade sent",
                           [&]
                           {
                               number = session.SayOfTrade(MCCoopTradeAct::Make, trade);
                               return number.has_value();
                           });
        return *number;
    }

    /// <summary>Plays until the host's last word on this game's trade <paramref name="number"/> is <paramref name="word"/>.</summary>
    void PlayToWord(uint32_t number, MCCoopTradeAct word)
    {
        MCTwoGames::PlayTo(std::format("word {} on trade {}", static_cast<int>(word), number),
                           [&] { return CoopSessionHeld().WordOnOwnTrade(number) == std::optional(word); });
    }

    /// <summary>Plays until seat <paramref name="from"/>'s offer to this game is out, and says <paramref name="act"/> of it.</summary>
    void AnswerOfferOf(size_t from, MCCoopTradeAct act)
    {
        MCCoopSession& session = CoopSessionHeld();
        MCTwoGames::PlayTo("an offer to answer", [&] { return session.Offers().contains(from); });
        const MCCoopTrade offered = session.Offers().at(from).Trade;
        CHECK_EQ(static_cast<size_t>(offered.To), *session.OwnSeatIn);
        REQUIRE_EQ(session.SayOfTrade(act, offered), std::optional(offered.Number));
        MCTwoGames::PlayTo("the offer gone", [&] { return !session.Offers().contains(from); });
    }

    /// <summary>
    /// ANN's part of the trades: RP borrowed and a Mad Cat leased; RP given to CAT; the Mad Cat offered to CAT for RP, and
    /// gone once it's accepted, the lease still ANN's; CAT's offer declined.
    /// </summary>
    void TradeAsAnn()
    {
        MCCoopSession& session = CoopSessionHeld();
        const int32_t points = ResourcePoints;
        REQUIRE(MCPlanningActions::Borrow(TradesLoan).has_value());
        REQUIRE(MCPlanningActions::Lease().has_value());
        MCTwoGames::PlayTo("ComStar's word", [] { return !MCPlanningActions::AheadOfHost(); });
        CHECK_EQ(ResourcePoints, points + TradesLoan);
        CHECK_EQ(MCComStar::Owed(), TradesLoan);

        const auto to = static_cast<uint8_t>(CatsSeat);
        PlayToWord(SendTrade({.To = to, .Gives = {.Points = TradesGift}}), MCCoopTradeAct::Done);
        CHECK_EQ(ResourcePoints, points + TradesLoan - TradesGift);

        const std::shared_ptr<MCLogMech> leased = MCComStar::LeasedMech();
        REQUIRE(leased != nullptr);
        const MCOptionalRef<const MCCoopCompany> before = session.SeatToShow(CatsSeat);
        REQUIRE(before.has_value());
        const int32_t units = MCCoopHoldings(*before).Units();
        const uint32_t offer =
            SendTrade({.To = to,
                       .Gives = {.Things = {{.Kind = MCCoopThing::Mech, .Thing = leased->SeatNumber}}},
                       .Asks = {.Points = TradesPrice}});
        PlayToWord(offer, MCCoopTradeAct::Done);
        CHECK_EQ(ResourcePoints, points + TradesLoan - TradesGift + TradesPrice);
        CHECK(MCComStar::LeasedMech() == nullptr);
        CHECK(MCComStar::Leasing());

        // CAT's seat as TRADE shows it here, read again from the state the host sent.
        const MCOptionalRef<const MCCoopCompany> after = session.SeatToShow(CatsSeat);
        REQUIRE(after.has_value());
        CHECK_EQ(MCCoopHoldings(*after).Units(), units + 1);

        AnswerOfferOf(CatsSeat, MCCoopTradeAct::Decline);
    }

    /// <summary>
    /// CAT's part of the trades: ANN's gift come; its offer accepted, the Mad Cat here; an offer of its own declined; the
    /// Mad Cat offered back, then sold: the offer off.
    /// </summary>
    void TradeAsCat()
    {
        const int32_t points = ResourcePoints;
        const size_t spares = GlobalLog()->MechList->Mechs.size();
        MCTwoGames::PlayTo("ANN's gift", [points] { return ResourcePoints == points + TradesGift; });
        AnswerOfferOf(AnnsSeat, MCCoopTradeAct::Accept);
        CHECK_EQ(ResourcePoints, points + TradesGift - TradesPrice);
        REQUIRE_EQ(GlobalLog()->MechList->Mechs.size(), spares + 1);
        const auto madCat = [] { return GlobalLog()->MechList->Mechs.back(); };
        // Not CAT's lease: a 'Mech of its own.
        CHECK(!MCComStar::Leasing());

        const auto to = static_cast<uint8_t>(AnnsSeat);
        PlayToWord(SendTrade({.To = to, .Gives = {.Points = 1}, .Asks = {.Points = 2}}), MCCoopTradeAct::Declined);
        const uint32_t offer =
            SendTrade({.To = to,
                       .Gives = {.Things = {{.Kind = MCCoopThing::Mech, .Thing = madCat()->SeatNumber}}},
                       .Asks = {.Points = 1}});
        PlayToWord(offer, MCCoopTradeAct::Out);
        REQUIRE(MCPlanningActions::SellUnit(*madCat()).has_value());
        PlayToWord(offer, MCCoopTradeAct::Off);
        CHECK_EQ(GlobalLog()->MechList->Mechs.size(), spares);
    }

    /// <summary>
    /// A guest's part of the trades' tests of three games: seated, its trades made (<see cref="TradeAsAnn"/>,
    /// <see cref="TradeAsCat"/>), then the host's save held byte for byte.
    /// </summary>
    void TradeThreeAsGuest(const std::filesystem::path& folder, std::string_view name, std::string_view port,
                           bool lossy)
    {
        SitInThreeRoom(folder, name, port);
        MCTwoGames::PlayTo("the briefing", [] { return MCCampaignMenu::Shown(); });
        REQUIRE(CoopSessionHeld().TradesHere());
        const bool third = name == CoopThirdName;

        if (lossy)
        {
            MakeLossy(GuestSeed + (third ? 1 : 0));
        }

        if (third)
        {
            TradeAsCat();
        }
        else
        {
            TradeAsAnn();
        }

        MCTwoGames::Say(ThreeWord(folder, ThreeTradedFile, name), "1");
        const std::filesystem::path hosts = folder / ThreeTradesSaveFile;
        MCTwoGames::PlayTo("the host's save", [&hosts] { return std::filesystem::exists(hosts); });
        const std::vector<uint8_t> save = BytesSaid(hosts);
        MCTwoGames::PlayTo("the same save here", [&save] { return CoopSaveMade() == save; });
        MCTwoGames::Say(ThreeWord(folder, ThreeTradesHeldFile, name), "1");
        MCTwoGames::PlayTo("the host's checks", [] { return std::filesystem::exists(MCTwoGames::HostEnded); });
    }

    /// <summary>
    /// The host's part of the trades' tests of three games: every guest's word done by its game, its own seat as it was;
    /// ANN owes its loan and has its lease, CAT neither; no offer left; its save the guests' too.
    /// </summary>
    void TradeThreeAsHost(std::string_view port, bool lossy)
    {
        MCScratchFolder folder("mc_tests_coop_three_trades", port);
        const std::vector<std::unique_ptr<MCTestGuest::PeerProcess>> guests = ThreeGuests(folder.Path());

        // Says this test is over however it ends, so the guests don't wait for it.
        struct MCHostEnd
        {
            std::filesystem::path Signal;
            void Say() const { std::ofstream(Signal).put('1'); }
            ~MCHostEnd() { Say(); }
        } const ended{folder.Path() / CoopHostEndedSignal};

        const auto guestEnded = [&guests]
        { return std::ranges::any_of(guests, [](const auto& guest) { return guest->Ended(); }); };
        const auto bothSaid = [&](std::string_view file)
        {
            for (const std::string_view name : {CoopGuestName, CoopThirdName})
            {
                const std::filesystem::path word = ThreeWord(folder.Path(), file, name);
                MCTwoGames::PlayTo(std::format("{}{}", file, name),
                                   [&] { return std::filesystem::exists(word) || guestEnded(); });
                REQUIRE(std::filesystem::exists(word));
            }
        };

        OpenThreeRoom(folder.Path(), port, guestEnded);
        const MCGuiHandle<MCRoomScreen> screen = RoomScreen();
        REQUIRE(screen);
        MCTwoGames::PlayTo("BEGIN PLANNING", [&screen] { return screen->Seen().CanBegin; });
        screen->PressBegin();
        MCTwoGames::PlayTo("the briefing", [] { return MCCampaignMenu::Shown(); });
        const MCCoopSession& session = CoopSessionHeld();
        const std::string own = CoopSeatText();
        const auto pointsOf = [&session](size_t seat) { return session.Campaign.Seats[seat].Company.ResourcePoints; };
        const int32_t between = pointsOf(AnnsSeat) + pointsOf(CatsSeat);

        if (lossy)
        {
            MakeLossy(HostSeed);
        }

        bothSaid(ThreeTradedFile);
        CHECK(session.Offers().empty());
        CHECK_EQ(CoopSeatText(), own);
        const MCCoopCompany& ann = session.Campaign.Seats[AnnsSeat].Company;
        const MCCoopCompany& cat = session.Campaign.Seats[CatsSeat].Company;
        CHECK_EQ(ann.ComStar.Owed, TradesLoan);
        CHECK(ann.ComStar.Leased != 0);
        CHECK((cat.ComStar == MCComStarAccount{}));
        // The loan and the Mad Cat's sale are all the two have more between them.
        CHECK(pointsOf(AnnsSeat) + pointsOf(CatsSeat) > between + TradesLoan);
        SayBytes(folder.Path() / ThreeTradesSaveFile, CoopSaveMade());
        bothSaid(ThreeTradesHeldFile);
        ended.Say();

        for (const std::unique_ptr<MCTestGuest::PeerProcess>& guest : guests)
        {
            CHECK(guest->Passed());
        }
    }

    /// <summary>A trades' test of three games: a guest's part when its options say so, else the host's.</summary>
    void TradeThree(std::string_view port, bool lossy)
    {
        if (!MCTestGame::Available())
        {
            return;
        }

        if (const auto name = MCTest::Option(CoopThreeNameOption); name.has_value())
        {
            const auto folder = MCTest::Option(CoopGuestFolderOption);
            REQUIRE(folder.has_value());
            REQUIRE((*name == CoopGuestName || *name == CoopThirdName));
            TradeThreeAsGuest(MCFileSystem::FromUtf8(*folder), *name, port, lossy);
            return;
        }

        TradeThreeAsHost(port, lossy);
    }

    /// <summary>
    /// The test of three games whose room's host leaves it: its port; ANN's word that the room goes on under its game;
    /// CAT's order answered there; the save of ANN's planning after it.
    /// </summary>
    constexpr std::string_view ThreeCarriedPort = "29646";
    constexpr std::string_view ThreeCarriedSignal = "three-carried";
    /// <summary>BOB's word that it left ANN's room again and is back in it.</summary>
    constexpr std::string_view ThreeBackAgainSignal = "three-back-again";
    constexpr std::string_view ThreeOrderedSignal = "three-ordered";
    constexpr std::string_view ThreeAfterFile = "three-after";

    /// <summary>Whether player <paramref name="name"/> sits in seat <paramref name="seat"/> of the campaign this game hosts.</summary>
    bool SitsIn(std::string_view name, size_t seat)
    {
        const std::shared_ptr<MCFidpPlayer> player = MCTestGuest::PlayerNamed(name);
        return player != nullptr && CoopSessionHeld().Campaign.SeatOf(player->Id) == std::optional(seat);
    }

    /// <summary>Into the planning of ANN's room, and its save once CAT's order is in it: this game's the same.</summary>
    void PlanInCarriedRoom(const std::filesystem::path& folder)
    {
        MCTwoGames::PlayTo("the briefing", [] { return MCCampaignMenu::Shown(); });
        const std::filesystem::path after = folder / ThreeAfterFile;
        MCTwoGames::PlayTo("the save with CAT's order",
                           [&after] { return std::filesystem::exists(after) && CoopSaveMade() == BytesSaid(after); });
    }

    /// <summary>
    /// ANN's part of the test of three games whose room's host leaves: the campaign hosted on by its game, CAT seated
    /// again and BOB's seat kept, then BOB back in it, the planning begun and CAT's order done.
    /// </summary>
    void CarryRoomOn(const std::filesystem::path& folder, const std::vector<uint8_t>& saved,
                     const MCCoopSeatTable& told)
    {
        MCTwoGames::PlayTo("the room this game's",
                           [] { return MultiPlayer()->IsHost != 0 && CoopSessionHeld().Hosting; });
        MCCoopSession& session = CoopSessionHeld();
        CHECK(CoopSaveMade() == saved);
        CHECK_EQ(session.OwnSeat(), std::optional<size_t>(1));
        const MCGuiHandle<MCRoomScreen> screen = RoomScreen();
        REQUIRE(screen);
        MCTwoGames::PlayTo("CAT seated again",
                           [&screen] { return SitsIn(CoopThirdName, 2) && screen->Coop().Seen().CanBegin; });
        CHECK(!session.Campaign.Seats[0].Present);
        CHECK_EQ(session.Campaign.Seats.size(), ThreePlayers);
        CHECK(session.TableShown().Nonce != told.Nonce);
        CHECK(MCCoopListings::Hosted().has_value());
        CHECK(std::ranges::any_of(MultiPlayer()->Chat.Lines, [](const MCLogChat::HistoryLine& line)
                                  { return line.Text.contains("BOB has left the game."); }));
        // The campaign still a new one, its save the same: nobody dealt again for coming back.
        CHECK(CoopSaveMade() == saved);
        std::ofstream(folder / ThreeCarriedSignal).put('1');
        MCTwoGames::PlayTo("BOB back in its seat, again",
                           [&folder, &screen]
                           {
                               return std::filesystem::exists(folder / ThreeBackAgainSignal) &&
                                      SitsIn(CoopHostName, 0) && screen->Coop().Seen().CanBegin;
                           });
        CHECK_EQ(session.Campaign.Seats.size(), ThreePlayers);
        CHECK(CoopSaveMade() == saved);
        screen->PressBegin();
        MCTwoGames::PlayTo("CAT's order", [&folder] { return std::filesystem::exists(folder / ThreeOrderedSignal); });
        CHECK(CoopSaveMade() != saved);
        SayBytes(folder / ThreeAfterFile, CoopSaveMade());
    }

    /// <summary>
    /// A guest's part of the test of three games whose room's host leaves: seated in BOB's new campaign, then ANN's
    /// (<see cref="CarryRoomOn"/>), or CAT's, in its seat of ANN's room with the same save, a part of the store bought by
    /// its order in the planning; its copy at the end ANN's.
    /// </summary>
    void CarryThreeAsGuest(const std::filesystem::path& folder, std::string_view name)
    {
        SitInThreeRoom(folder, name, ThreeCarriedPort);
        const MCCoopSeatTable told = CoopSessionHeld().Table();
        const std::vector<uint8_t> saved = CoopSaveMade();
        const std::string id = told.CampaignId;

        if (name == CoopGuestName)
        {
            CarryRoomOn(folder, saved, told);
        }
        else
        {
            MCTwoGames::PlayTo(
                "ANN's room", [&told]
                { return HoldsHostsCampaign() && CoopSessionHeld().Table().Nonce != told.Nonce && SeatedInRoom(); });
            CHECK_EQ(CoopSessionHeld().OwnSeat(), std::optional<size_t>(2));
            CHECK_EQ(CoopSessionHeld().Table().CampaignId, id);
            CHECK(CoopSaveMade() == saved);
            MCTwoGames::PlayTo("the briefing", [] { return MCCampaignMenu::Shown(); });
            const std::vector<std::shared_ptr<MCLogInventoryItem>> parts = MCStore::ListedParts();
            const auto part = std::ranges::find_if(
                parts, [](const std::shared_ptr<MCLogInventoryItem>& item)
                { return item->Count != 0 && MasterComponentList[item->MasterID].ResourcePoints <= ResourcePoints; });
            REQUIRE(part != parts.end());
            CHECK(!MCCoopOrders::BuyParts((*part)->MasterID, 1).has_value());
            MCTwoGames::PlayTo("ANN's answer", [] { return CoopSessionHeld().OrdersAnswered == 1; });
            CHECK_EQ(CoopSessionHeld().LastAnswer, MCCoopAnswer::Done);
            std::ofstream(folder / ThreeOrderedSignal).put('1');
            PlanInCarriedRoom(folder);
        }

        MCCoopHostSide::WriteCopy(CoopSessionHeld());
        const std::expected<std::vector<uint8_t>, std::string> kept = MCCoopCampaign::ReadCopy(id);
        REQUIRE(kept.has_value());
        CHECK(*kept == BytesSaid(folder / ThreeAfterFile));
        SayBytes(ThreeWord(folder, ThreeKeptFile, name), *kept);
        MCTwoGames::PlayTo("the test's end", [] { return std::filesystem::exists(MCTwoGames::HostEnded); });
    }

    /// <summary>
    /// The host's part of the test of three games whose room's host leaves: BOB's room of three left by its EXIT; once
    /// it goes on under ANN's game, BOB joins it and sits in its own seat with the same save, leaves it and comes back to
    /// its seat again, and plans with the others.
    /// </summary>
    void CarryThreeAsHost()
    {
        MCScratchFolder folder("mc_tests_coop_three_carried", ThreeCarriedPort);
        const std::vector<std::unique_ptr<MCTestGuest::PeerProcess>> guests = ThreeGuests(folder.Path());

        struct MCHostEnd
        {
            std::filesystem::path Signal;
            ~MCHostEnd() { std::ofstream(Signal).put('1'); }
        };

        const auto guestEnded = [&guests]
        { return std::ranges::any_of(guests, [](const auto& guest) { return guest->Ended(); }); };

        {
            const MCHostEnd ended{folder.Path() / CoopHostEndedSignal};
            OpenThreeRoom(folder.Path(), ThreeCarriedPort, guestEnded);
            const std::vector<uint8_t> saved = CoopSaveMade();
            const auto wait = [&](std::string_view what, const std::filesystem::path& said)
            {
                MCTwoGames::PlayTo(what, [&] { return std::filesystem::exists(said) || guestEnded(); });
                REQUIRE(std::filesystem::exists(said));
            };

            for (const std::string_view name : {CoopGuestName, CoopThirdName})
            {
                const std::filesystem::path said = ThreeWord(folder.Path(), ThreeSaveFile, name);
                wait("a guest's save", said);
                CHECK(BytesSaid(said) == saved);
            }

            // EXIT: the room goes on under ANN's game, which BOB finds on the LAN as it was.
            MCRoomEnd::Leave();
            MCTwoGames::PlayTo("the LAN games", [] { return MCTestGuest::OnLan() && !MCScreenChange::Running(); });
            wait("ANN's room", folder.Path() / ThreeCarriedSignal);
            const auto joinAnns = [&guestEnded, &saved](std::string_view step)
            {
                const MCTest::Scope scope(step);
                // (LAN's search, as the list's: a game that has taken a room over takes joins on a port of its own, which
                // an address typed doesn't give.)
                MultiPlayer()->SessionManager->ConnectTcp(std::format(":{}", ThreeCarriedPort));
                MCGamesScreen& lan = *MCTestGuest::Games(MCGamesWhere::Lan);
                lan.SetPlayerName(std::string(CoopHostName));
                MCTwoGames::PlayTo("ANN's room on the list", [&lan] { return !lan.Seen().Rows.empty(); });
                MCTestGuest::JoinLanRow(lan, 0);
                MCTwoGames::PlayTo("its seat in ANN's room",
                                   [&guestEnded] { return (HoldsHostsCampaign() && SeatedInRoom()) || guestEnded(); });
                CHECK(!CoopSessionHeld().Hosting);
                CHECK_EQ(CoopSessionHeld().OwnSeat(), std::optional<size_t>(0));
                CHECK(CoopSaveMade() == saved);
            };

            joinAnns("back once");
            // Out of the room and into it again, the same room still.
            MCRoomEnd::Leave();
            MCTwoGames::PlayTo("the LAN games again",
                               [] { return MCTestGuest::OnLan() && !MCScreenChange::Running(); });
            joinAnns("back twice");
            std::ofstream(folder.Path() / ThreeBackAgainSignal).put('1');
            PlanInCarriedRoom(folder.Path());

            for (const std::string_view name : {CoopGuestName, CoopThirdName})
            {
                const std::filesystem::path kept = ThreeWord(folder.Path(), ThreeKeptFile, name);
                wait("a guest's copy", kept);
                CHECK(BytesSaid(kept) == CoopSaveMade());
            }
        }

        for (const std::unique_ptr<MCTestGuest::PeerProcess>& guest : guests)
        {
            CHECK(guest->Passed());
        }
    }

    /// <summary>
    /// The guest's game: joins the host's co-op room at <paramref name="port"/>, is seated in its campaign and takes its
    /// save, loads the mission, says the units it has, and plays on as <paramref name="play"/> says, saying its outcome.
    /// </summary>
    void PlayCoopAsGuest(const std::filesystem::path& folder, std::string_view port, MCCoopPlay play)
    {
        MCTwoGames::HostEnded = folder / CoopHostEndedSignal;
        MCTwoGames::KeepInStep(folder, CoopGuestName);

        // The together test's games play at the shots' window.
        if (play == MCCoopPlay::Together)
        {
            MCTestGame::BootOptions.WindowWidth = TogetherWindowWidth;
            MCTestGame::BootOptions.WindowHeight = TogetherWindowHeight;
        }

        if (InClassic(play))
        {
            MCTestGame::BootOptions.MenusStyle = MCInterfaceStyle::Classic;
        }

        REQUIRE(MCTestGame::StartLogistics());
        MCTestGuest::OpenLan();
        MCTwoGames::PlayTo("the host's room",
                           [&folder] { return std::filesystem::exists(folder / CoopHostingSignal); });

        // A further-on copy of the host's campaign, kept before joining.
        if (BringsOwnCopy(play))
        {
            REQUIRE_EQ(MCCoopCampaign::KeepCopy(BytesSaid(folder / CoopNewerCopyFile)), MCCoopKept::Kept);
        }

        // The difficulty test: this game's own Preferences EASY, the host's HARD.
        if (play == MCCoopPlay::Difficulty)
        {
            GameDifficulty = CoopGuestDifficulty;
        }

        if (play == MCCoopPlay::SaveUnread)
        {
            PlaySaveUnreadAsGuest(folder, port);
            return;
        }

        MCTestGuest::JoinFromLan(port, CoopGuestName);
        MCTwoGames::PlayTo("the host's campaign", HoldsHostsCampaign);
        SayBytes(folder / CoopGuestSaveFile, CoopSaveMade());

        // In the room until the host has seen this game seated and compared the saves (leaving at once, its seat could
        // go before the host looked).
        if (play == MCCoopPlay::BigSave)
        {
            MCTwoGames::PlayTo("the host's test's end", [] { return std::filesystem::exists(MCTwoGames::HostEnded); });
            return;
        }

        // Port-only (Redux HD; the workspace's SPEC-coop.md, "Seats and the save"): the room plays the host's save, not
        // the further-on copy this game brought, which stays its copy until the planning begins.
        if (BringsOwnCopy(play))
        {
            CHECK(CoopSessionHeld().Campaign.Seats[0].Company.ResourcePoints != CoopNewerMark);
            const std::expected<std::vector<uint8_t>, std::string> copy =
                MCCoopCampaign::ReadCopy(CoopSessionHeld().Campaign.Id);
            CHECK((copy.has_value() && *copy == BytesSaid(folder / CoopNewerCopyFile)));
        }

        MCTwoGames::PlayTo("the briefing", [] { return MCCampaignMenu::Shown(); });
        CheckDealt(play == MCCoopPlay::Expansion ? CoopExpansionGuestSeat : CoopGuestSeat);

        if (play == MCCoopPlay::Seats)
        {
            MCTwoGames::Say(folder / CoopGuestPlannedSignal, "1");
            return;
        }

        if (play == MCCoopPlay::Orders || BringsOwnCopy(play))
        {
            GuestOrders();

            // Port-only (Redux HD; the workspace's SPEC-coop.md, "Seats and the save"): once the planning has begun, the
            // host's save is this game's copy, the further-on copy it brought kept beside it as its one backup.
            if (BringsOwnCopy(play))
            {
                MCTwoGames::PlayTo("the host's save kept",
                                   []
                                   {
                                       MCCoopHostSide::WriteCopy(CoopSessionHeld());
                                       const std::expected<std::vector<uint8_t>, std::string> copy =
                                           MCCoopCampaign::ReadCopy(CoopSessionHeld().Campaign.Id);
                                       return copy.has_value() && *copy == CoopSaveMade();
                                   });
                // (This campaign's alone: another test's may be left in the folder.)
                const std::vector<std::string> backups = MCFileSystem::FindFiles(GamePath(
                    SavePath, std::format("{}-*", CoopSessionHeld().Campaign.Id), MCCoopCampaign::BackupExtension));
                REQUIRE_EQ(backups.size(), size_t{1});
                CHECK(
                    backups[0].starts_with(std::format("{}-{}-", CoopSessionHeld().Campaign.Id,
                                                       play == MCCoopPlay::Apart ? CoopApartSerial : CoopNewerSerial)));
                CHECK(BytesSaid(MCFileSystem::Resolve(GamePath(SavePath, backups[0]))) ==
                      BytesSaid(folder / CoopNewerCopyFile));
            }

            SayBytes(folder / CoopGuestOrderedFile, CoopSaveMade());
            return;
        }

        if (play == MCCoopPlay::Screens || play == MCCoopPlay::ScreensSwitched)
        {
            SwitchesLooks = play == MCCoopPlay::ScreensSwitched;
            PlanOnScreensAsGuest(folder);
            return;
        }

        if (play == MCCoopPlay::ClassicRepairs)
        {
            RepairInClassicAsGuest(folder);
            return;
        }

        if (play == MCCoopPlay::SeatSync)
        {
            SyncSeatsAsGuest(folder);
            return;
        }

        if (play == MCCoopPlay::Campaign)
        {
            PlayCampaignAsGuest(folder);
            return;
        }

        if (play == MCCoopPlay::HostDrop)
        {
            PlayHostDropAsGuest(folder);
            return;
        }

        if (play == MCCoopPlay::GuestLeaves)
        {
            IntoTheCoopMission(1);
            MCTwoGames::Say(folder / CoopGuestUnitsFile, "1");
            REQUIRE(MultiPlayer()->SessionManager->LeaveSession());
            return;
        }

        if (play == MCCoopPlay::LastMission)
        {
            const int32_t points = SeatsPoints();
            CheckThirdLanceAgreed(1);
            IntoTheCoopMission(1);
            const int32_t mission = CoopSessionHeld().Campaign.Mission;
            const uint32_t serial = CoopSessionHeld().Campaign.Serial;
            MCTwoGames::Say(folder / CoopGuestUnitsFile, "1");
            EndTheCampaign(mission, serial, points);
            return;
        }

        if (play == MCCoopPlay::SaveBlocked)
        {
            PlaySaveBlockedAsGuest(folder);
            return;
        }

        if (play == MCCoopPlay::NextMission || play == MCCoopPlay::NextMissionAlone || play == MCCoopPlay::Expansion)
        {
            PlayNextMissionAsGuest(folder, port, play == MCCoopPlay::NextMissionAlone);
            return;
        }

        if (LeavesResultsEarly(play))
        {
            PlayLeftResultsAsGuest(folder, play);
            return;
        }

        if (play == MCCoopPlay::ProfileBlocked)
        {
            PlayProfileBlockedAsGuest(folder);
            return;
        }

        // The fielded test: this seat's first 'Mech as the host changed it (the host's own changed first, its state
        // ahead of this seat's).
        if (play == MCCoopPlay::Fielded)
        {
            MCTwoGames::PlayTo("the host's change of this seat", OwnFirstMechChanged);
        }

        // The twins test: this player takes out its 'Mech's first two copies of the weapon one right after the other (a
        // whole one, then the hit one behind it), then picks another up and lets it go back into the 'Mech.
        if (play == MCCoopPlay::Twins)
        {
            MCTwoGames::PlayTo("the host's change of this seat",
                               [] { return HitsOfTwins().size() == TwinHits.size(); });
            PickUpTwin(0, true);
            PickUpTwin(0, true);
            CHECK_EQ(HitsOfTwins(), TwinHitsLeft);
            // The whole one's spare fitted again on the 'MECH BAY as a player does, off the spares at once (red before:
            // the spare still there, to be fitted twice), and that copy taken out as it lands in front of them.
            MCCampaignScreen& screen = CampaignScreenHeld();
            MCLogisticsTabs& tabs = screen.Logistics();
            screen.ChooseTab(MCCampaignScreen::MCTab::MechBay);
            tabs.Pick(MCLogisticsTabs::MCPlace::Force, 0);
            tabs.ChooseStock(MCLogisticsTabs::MCStock::Components);
            MCTwoGames::PacedFrame();
            // (An answer that came at that frame's end replaced the lists: the lab finds its 'Mech again on the next.)
            MCTwoGames::PlayTo("the lab's 'Mech found again", [&tabs] { return tabs.LabUnit() != nullptr; });
            const uint8_t weapon = LightestEnergyWeapon();
            const int32_t spares = SpareCount(weapon);
            REQUIRE(spares > 0);
            tabs.Send(MCLogisticsTabs::MCPlace::Stock, StockRow(tabs, MasterComponentList[weapon].Name));
            CHECK_EQ(SpareCount(weapon), spares - 1);
            REQUIRE_EQ(HitsOfTwins().size(), TwinHitsLeft.size() + 1);
            PickUpTwin(0, true);
            CHECK_EQ(HitsOfTwins(), TwinHitsLeft);
            // (Each state on the way has the orders still out done again on it.)
            bool asLeft = true;
            MCTwoGames::PlayTo("the host's answers",
                               [&asLeft]
                               {
                                   asLeft = asLeft && HitsOfTwins() == TwinHitsLeft;
                                   return !MCPlanningActions::Waiting();
                               });
            CHECK(asLeft);
            CHECK_EQ(HitsOfTwins(), TwinHitsLeft);
            PickUpTwin(0, false);
            CHECK_EQ(HitsOfTwins(), TwinHitsLeft);
        }

        // The pilots test: this seat's MechWarriors as the host gave them their campaign state (the host's own seat's
        // given first, so ahead of this seat's).
        if (play == MCCoopPlay::Pilots)
        {
            MCTwoGames::PlayTo("the host's campaign pilots of this seat", [] { return SeatPilotsGiven(1); });
        }

        if (play == MCCoopPlay::ThirdLance)
        {
            IntoTheThirdLance(1);
            CheckCoopLoaded(CoopThirdLanceMission);
        }
        else
        {
            IntoTheCoopMission(1);

            if (play == MCCoopPlay::Beside)
            {
                CheckCoopLoaded(CoopBesideMission, CoopBesideHostMissionUnits);
            }
            else
            {
                CheckCoopLoaded();
            }
        }

        if (play == MCCoopPlay::Fielded || play == MCCoopPlay::Twins || play == MCCoopPlay::ThirdLance)
        {
            MCTwoGames::Say(folder / CoopGuestStartFile, StartFileSeen());
            MCTwoGames::Say(folder / CoopGuestFieldedFile, FieldedSeen());
        }

        MCTwoGames::Say(folder / CoopGuestUnitsFile, UnitsSeen());

        if (play == MCCoopPlay::Difficulty)
        {
            MCTwoGames::Say(folder / CoopGuestDifficultyFile, DifficultySeen());
            return;
        }

        if (play == MCCoopPlay::Beside)
        {
            MCTwoGames::Say(folder / CoopGuestBesideFile, BesideSeen());
            return;
        }

        if (play == MCCoopPlay::Pilots)
        {
            MCTwoGames::Say(folder / CoopGuestPilotsFile, BattlePilotLines());
            return;
        }

        if (play == MCCoopPlay::Together)
        {
            PlayTogetherAsGuest(folder);
            ReplayAsGuest(folder);
            return;
        }

        if (play == MCCoopPlay::ThirdLance)
        {
            MCTwoGames::PlayTo("the host's test's end", [] { return std::filesystem::exists(MCTwoGames::HostEnded); });
            return;
        }

        if (play == MCCoopPlay::Load || play == MCCoopPlay::ClassicLoad || play == MCCoopPlay::Twins)
        {
            MCCheckLoadedAsListed(CoopMission, MCMissionStart::Mission);
            return;
        }

        if (IsFocused(play))
        {
            PlayFocusAsGuest(folder, play);
            return;
        }

        if (play == MCCoopPlay::Capture)
        {
            CaptureAsGuest(folder);
            SalvageAsGuest(folder);
            return;
        }

        if (play == MCCoopPlay::Lossy)
        {
            MakeLossy(GuestSeed);
        }

        const MCScriptedRun run =
            PlayScripted(MCTwoGames::PacedFrame, [] { return std::filesystem::exists(MCTwoGames::HostEnded); });
        MCTwoGames::Say(folder / CoopGuestOutcomeFile, AskedLine(MultiPlayer()->CoopCheck.Asked) + Outcome(run));
    }

    /// <summary>
    /// The host's checks of the beside test, 1-2 loaded on both games: each of the guest's units, its lance beside the
    /// mission's one zone, starts on open ground that walks to the host's first unit (in the zone's forest clearing,
    /// not outside it), and the guest's game starts them at the same places (in
    /// <paramref name="folder"/>, as it said them).
    /// </summary>
    void CheckBeside(const std::filesystem::path& folder)
    {
        const std::vector<MCCoopFielded>& fielded = CoopSessionHeld().Fielded;
        const auto host = std::ranges::find_if(fielded, [](const MCCoopFielded& unit) { return unit.Lance == 0; });
        REQUIRE(host != fielded.end());
        const MCVector3D hostStart = StartOf(*host);
        size_t beside = 0;

        for (const MCCoopFielded& unit : fielded)
        {
            if (!unit.Beside)
            {
                continue;
            }

            MCTest::Scope scope(std::format("the guest's unit {}", unit.PartId));
            beside++;
            CHECK_EQ(unit.Seat, size_t{1});
            const MCVector3D start = StartOf(unit);
            const auto [row, col] = MCTestGame::CellAt(start);
            CHECK(MCTestGame::CellPassable(row, col));
            CHECK(GlobalMoveMap().Connects(hostStart, start));
        }

        CHECK_EQ(beside, CoopChassis(1).size());
        const std::string ours = BesideSeen();
        std::cout << ours;
        const std::filesystem::path theirsFile = folder / CoopGuestBesideFile;
        MCTwoGames::PlayTo("the guest's lance", [&theirsFile] { return std::filesystem::exists(theirsFile); });
        CHECK_EQ(WordsSaid(theirsFile), ours);
    }

    /// <summary>
    /// The host's check that the guest's game, its mission loaded, wrote the start file and the profiles this one did
    /// (each 'Mech's weapons and their hits by location among them), but for each unit's ControlType (in
    /// <paramref name="folder"/>, as it said them).
    /// </summary>
    void CheckSameStart(const std::filesystem::path& folder)
    {
        const std::string start = StartFileSeen();
        CHECK_EQ(WordsSaid(folder / CoopGuestStartFile), start);
    }

    /// <summary>
    /// The host's checks of the fielded test, the mission loaded on both games: every unit of single player's starting
    /// lance fielded from its seat; each seat's changed 'Mech (<paramref name="changed"/>: by seat, its armour left) in
    /// the mission with its MechWarrior's changed skills and its armour as cut; and the guest's game the same: its
    /// units fielded from the same seats under the same numbers, as changed, and its start file and the profiles it
    /// wrote the host's, but for each unit's ControlType (in <paramref name="folder"/>, as it said them).
    /// </summary>
    void CheckFielded(const std::filesystem::path& folder, const std::map<size_t, float>& changed)
    {
        const std::vector<MCCoopFielded>& fielded = CoopSessionHeld().Fielded;
        CHECK_EQ(fielded.size(), StartingLance);

        for (const auto& [seat, armour] : changed)
        {
            MCTest::Scope scope(std::format("seat {}'s first 'Mech", seat));
            const auto unit = std::ranges::find_if(fielded, [seat](const MCCoopFielded& each)
                                                   { return each.Seat == seat && each.Unit == 0; });
            REQUIRE(unit != fielded.end());
            CHECK_EQ(unit->Kind, MCCoopUnitKind::Mech);
            const std::shared_ptr<MCMover> mover = GetMoverFromPartId(unit->PartId);
            REQUIRE(mover != nullptr);
            CHECK_EQ(mover->GetCommanderId(), unit->Commander);
            const std::shared_ptr<MCMechWarrior> pilot = mover->GetPilot();
            REQUIRE(pilot != nullptr);
            CHECK_EQ(pilot->Callsign, unit->Callsign);
            CHECK_EQ(pilot->SkillRank[PilotingSkill], static_cast<float>(FieldedPiloting));
            CHECK_EQ(pilot->SkillRank[GunnerySkill], static_cast<float>(FieldedGunnery));
            CHECK_EQ(ArmourLeft(*mover), armour);
            CHECK(CoopSessionHeld().FieldedPart(unit->PartId).has_value());
        }

        // The guest's 'Mech is its seat's Commando W, HUNTER aboard.
        const auto guests = std::ranges::find(fielded, size_t{1}, &MCCoopFielded::Seat);
        REQUIRE(guests != fielded.end());
        CHECK_EQ(guests->Name, std::string("Commando W"));
        CHECK_EQ(guests->Callsign, std::string("HUNTER"));

        const std::string ours = FieldedSeen();
        std::cout << ours;
        const std::filesystem::path theirsFile = folder / CoopGuestFieldedFile;
        MCTwoGames::PlayTo("the guest's fielded units", [&theirsFile] { return std::filesystem::exists(theirsFile); });
        CHECK_EQ(WordsSaid(theirsFile), ours);
        CheckSameStart(folder);
    }

    /// <summary>
    /// The host's checks of the third lance's test, 1-5 loaded on both games: the host's first 'Mech in its own lance,
    /// its second and the guest's in the third they share, at its first and third places in the mission's third zone;
    /// each its player's, numbered in its player's groups (the host's two, the guest's one) and in its paint; and the
    /// guest's game fields the same (in <paramref name="folder"/>, as it said them).
    /// </summary>
    void CheckThirdLance(const std::filesystem::path& folder)
    {
        struct MCExpected
        {
            size_t Seat;
            size_t Lance;
            size_t Place;
            int32_t Group;
        };

        constexpr std::array<MCExpected, StartingLance> Expected{
            {{0, 0, 0, 0}, {0, CoopThirdLance, 0, 1}, {1, CoopThirdLance, 2, 0}}};
        const std::vector<MCCoopFielded>& fielded = CoopSessionHeld().Fielded;
        REQUIRE_EQ(fielded.size(), Expected.size());
        MCFitIniFile mission;
        REQUIRE_EQ(mission.Open(GamePath(MissionPath, CoopThirdLanceMission, ".fit")), NO_ERR);
        MCFitIniFile start;
        REQUIRE_EQ(start.Open(GamePath(SaveTempPath, "bridge", ".fit")), NO_ERR);

        for (size_t index = 0; index < Expected.size(); index++)
        {
            MCTest::Scope scope(std::format("unit {}", index));
            const MCExpected& expected = Expected[index];
            const MCCoopFielded& unit = fielded[index];
            const auto player = static_cast<int32_t>(expected.Seat);
            CHECK_EQ(unit.Seat, expected.Seat);
            CHECK_EQ(unit.Lance, expected.Lance);
            CHECK(!unit.Beside);
            CHECK_EQ(unit.PartId, MCUnitPartId(player, expected.Group, static_cast<int32_t>(expected.Place)));
            const std::shared_ptr<MCMover> mover = GetMoverFromPartId(unit.PartId);
            REQUIRE(mover != nullptr);
            CHECK_EQ(mover->GetCommanderId(), player);
            CHECK(LockObject(Scenario()->Parts[static_cast<size_t>(unit.Part)].Object) == mover);
            // Its own place at the mission's zone.
            constexpr float Within = 0.5f;
            REQUIRE_EQ(mission.SeekBlock(std::format("DropZone{}", expected.Lance)), 0);
            REQUIRE_EQ(start.SeekBlock(std::format("Part{}", unit.Part)), 0);

            for (const std::string_view axis : {"X", "Y"})
            {
                const float zone = mission.Read<float>(std::format("Position{}", axis)).value_or(0.0f);
                const float offset =
                    mission.Read<float>(std::format("Offset{}{}", axis, expected.Place)).value_or(0.0f);
                const float at = start.Read<float>(std::format("Position{}", axis)).value_or(0.0f);
                CHECK(std::abs(at - (zone + offset)) < Within);
            }

            CHECK_EQ(start.Read<int32_t>("PaintScheme").value_or(-1), MultiPlayerColors[expected.Seat]);
        }

        const std::string ours = FieldedSeen();
        std::cout << ours;
        CHECK_EQ(WordsSaid(folder / CoopGuestFieldedFile), ours);
        CheckSameStart(folder);
    }

    /// <summary>
    /// The big save's test: the host seats <paramref name="guest"/>, sent the save; after CoopOutagePieces of its pieces
    /// nothing the host sends reaches the guest for CoopOutage. The host's frames go on meanwhile, BEGIN PLANNING off until
    /// the guest has the whole save.
    /// </summary>
    void SeatThroughOutage(MCSessionManager& manager, uint32_t guest, const MCRoomModel& room)
    {
        using Clock = std::chrono::steady_clock;
        const auto pieces = std::make_shared<int32_t>(0);
        const auto back = std::make_shared<std::optional<Clock::time_point>>();
        manager.SendFault = [pieces, back](uint32_t, std::span<const uint8_t> message)
        {
            if (back->has_value())
            {
                return MCSessionManager::MCSendFault{.Lost = Clock::now() < **back};
            }

            if (ReadLinkupMessage<MCFIMessageHeader>(message).Type() ==
                    static_cast<uint16_t>(MCMPMessageType::CoopSave) &&
                ++*pieces == CoopOutagePieces)
            {
                *back = Clock::now() + CoopOutage;
            }

            return MCSessionManager::MCSendFault{};
        };

        const auto ms = [](Clock::duration time) { return std::chrono::duration<double, std::milli>(time).count(); };
        const Clock::time_point seating = Clock::now();
        REQUIRE(MCCoopSession::SeatPlayer(guest, 1));
        const Clock::duration seat = Clock::now() - seating;
        REQUIRE(back->has_value());
        // The call didn't wait for the guest: it came back with pieces still to go.
        REQUIRE(manager.GetPlayer(guest) != nullptr);
        CHECK(!manager.GetPlayer(guest)->Waiting.empty());
        Clock::duration worst{};
        bool beganEarly = false;
        MCTwoGames::PlayTo(
            "the save after the outage", [&room] { return room.CanStart; },
            [&]
            {
                std::this_thread::sleep_for(MCTestGuest::LeastClockFrame);
                const Clock::time_point before = Clock::now();
                MCTestGame::RunFrame(std::chrono::duration<float>(MCTestGuest::LeastClockFrame).count());
                worst = std::max(worst, Clock::now() - before);
                beganEarly = beganEarly || (room.CanStart && Clock::now() < **back);
            });
        manager.SendFault = nullptr;
        CHECK(!beganEarly);
        std::cout << std::format(
            "  the big save: the seat and its save {:.1f} ms, the host's longest frame after {:.1f}\n", ms(seat),
            ms(worst));
    }

    /// <summary>
    /// The host's game of a co-op two-game test at <paramref name="port"/>: hosts the campaign's first mission's co-op
    /// room, the guest's game (this test in its role) joining, loads it, checks both games' units, and plays on as
    /// <paramref name="play"/> says: 1-1 on the scripted orders ends on both games as single player's run does, with
    /// the same units' states at its end.
    /// </summary>
    void PlayCoopAsHost(std::string_view port, MCCoopPlay play)
    {
        MCScratchFolder folder("mc_tests_coop", port);
        // The two games' missions in step with each other, as fast as the slower runs them, not the wall's clock.
        MCTwoGames::KeepInStep(folder.Path(), CoopHostName);
        // Before this game opens its sockets, which the peer would hold too.
        const std::optional<std::string> package =
            play == MCCoopPlay::Campaign
                ? MCTest::Option(CampaignPackageOption).transform([](std::string_view id) { return std::string(id); })
                : std::nullopt;
        std::vector<std::pair<std::string, std::string>> asked = {
            {std::string(CoopGuestFolderOption), MCFileSystem::ToUtf8(folder.Path())},
            {std::string(CoopPortOption), std::string(port)},
            {std::string(CoopPlayOption), std::string(NameOf(play))}};

        if (package.has_value())
        {
            asked.emplace_back(CampaignPackageOption, *package);

            if (MCTest::Option(SweepMendedOption).has_value())
            {
                asked.emplace_back(SweepMendedOption, "1");
            }
        }

        MCTestGuest::PeerProcess ann(CoopGuestName, std::move(asked),
                                     play == MCCoopPlay::Campaign ? std::optional(CampaignPeerLife) : std::nullopt);
        // Says this game's test is over when it ends, so a test that fails doesn't leave ANN's game waiting for it.
        struct MCHostEnd
        {
            std::filesystem::path Signal;
            void Say() const { std::ofstream(Signal).put('1'); }
            ~MCHostEnd() { Say(); }
        } const ended{folder.Path() / CoopHostEndedSignal};

        if (play == MCCoopPlay::Together)
        {
            MCTestGame::BootOptions.WindowWidth = TogetherWindowWidth;
            MCTestGame::BootOptions.WindowHeight = TogetherWindowHeight;
        }

        if (HostInClassic(play))
        {
            MCTestGame::BootOptions.MenusStyle = MCInterfaceStyle::Classic;
        }

        REQUIRE(MCTestGame::StartLogistics());

        // The difficulty test: this game's Preferences HARD, the guest's own EASY.
        if (play == MCCoopPlay::Difficulty)
        {
            GameDifficulty = CoopHostDifficulty;
        }

        // The further-on copy's test: the host keeps a copy of a campaign, its second seat's player away (as the orders'
        // test's seats are dealt), the guest a further-on one (its host's seat marked).
        std::string kept;

        if (BringsOwnCopy(play))
        {
            MCCoopCampaign campaign = MCTestGuest::OwnCoopCampaign(CoopHostName, 0);
            REQUIRE(campaign.Seat(CoopBesideAwayKey, CoopGuestName, 1).has_value());
            REQUIRE(campaign.DealStart(CoopStartFile));
            campaign.Serial = CoopOlderSerial;
            const std::expected<std::vector<uint8_t>, std::string> older = campaign.Image();
            REQUIRE(older.has_value());
            REQUIRE_EQ(MCCoopCampaign::KeepCopy(*older), MCCoopKept::Kept);
            campaign.Seats[0].Company.ResourcePoints = CoopNewerMark;
            campaign.Serial = play == MCCoopPlay::Apart ? CoopApartSerial : CoopNewerSerial;
            const std::expected<std::vector<uint8_t>, std::string> newer = campaign.Image();
            REQUIRE(newer.has_value());
            SayBytes(folder.Path() / CoopNewerCopyFile, *newer);
            kept = campaign.Id;
        }

        // The beside test: the host keeps a campaign at 1-2, START0 dealt between its seat and one the guest takes; the
        // third lance's at 1-5.
        if (play == MCCoopPlay::Beside || play == MCCoopPlay::ThirdLance)
        {
            MCCoopCampaign campaign = MCTestGuest::OwnCoopCampaign(CoopHostName, 0);
            REQUIRE(campaign.Seat(CoopBesideAwayKey, CoopGuestName, 1).has_value());
            REQUIRE(campaign.DealStart(CoopStartFile));
            // Its image holds the logistics' mission, which the room's planning then loads.
            campaign.Mission = play == MCCoopPlay::Beside ? CoopBesideMissionIndex : CoopThirdLanceMissionIndex;
            const int32_t mission = std::exchange(GlobalLog()->CurrentMission, campaign.Mission);
            const std::expected<std::vector<uint8_t>, std::string> image = campaign.Image();
            GlobalLog()->CurrentMission = mission;
            REQUIRE(image.has_value());
            REQUIRE_EQ(MCCoopCampaign::KeepCopy(*image), MCCoopKept::Kept);
            kept = campaign.Id;
        }

        // The last mission's test: the host keeps a campaign at it, START0 dealt as the beside test's.
        if (play == MCCoopPlay::LastMission)
        {
            MCCoopCampaign campaign = MCTestGuest::OwnCoopCampaign(CoopHostName, 0);
            REQUIRE(campaign.Seat(CoopBesideAwayKey, CoopGuestName, 1).has_value());
            REQUIRE(campaign.DealStart(CoopStartFile));
            campaign.Mission = static_cast<int32_t>(Mission()->LastScenario);
            const int32_t mission = std::exchange(GlobalLog()->CurrentMission, campaign.Mission);
            const std::expected<std::vector<uint8_t>, std::string> image = campaign.Image();
            GlobalLog()->CurrentMission = mission;
            REQUIRE(image.has_value());
            REQUIRE_EQ(MCCoopCampaign::KeepCopy(*image), MCCoopKept::Kept);
            kept = campaign.Id;
        }

        // The big save's test: the host keeps a campaign whose seat has CoopBigSaveMechs stock 'Mechs more in its bay, a
        // save of more pieces than the guest may hold unverified, which the guest is sent when seated.
        if (play == MCCoopPlay::BigSave)
        {
            MCCoopCampaign campaign = MCTestGuest::OwnCoopCampaign(CoopHostName, 0);
            REQUIRE(campaign.DealStart(CoopStartFile));
            {
                const MCCoopSeatInUse inUse(campaign.Seats[0].Company);

                for (int32_t mech = 0; mech < CoopBigSaveMechs; mech++)
                {
                    REQUIRE(GlobalLog()->MechList->AddMech(CoopBigSaveProfile, false, true, true) != nullptr);
                }
            }

            const std::expected<std::vector<uint8_t>, std::string> image = campaign.Image();
            REQUIRE(image.has_value());
            CHECK(MCCoopImageMessages(MCMPMessageType::CoopSave, MCCoopImageHead{}, *image).size() >
                  CoopMostUnverified);
            REQUIRE_EQ(MCCoopCampaign::KeepCopy(*image), MCCoopKept::Kept);
            kept = campaign.Id;
        }

        MCTestGuest::OpenLan();
        MCTestGuest::HostFromLan(std::format("127.0.0.1:{}", port), CoopHostName, CoopGameName, CoopPlayers);
        MCTwoGames::PlayTo("the room", MCTestGuest::InRoom);
        std::ofstream(folder.Path() / CoopHostingSignal).put('1');

        MCTwoGames::PlayTo("the guest",
                           [&ann] { return MCTestGuest::PlayerNamed(CoopGuestName) != nullptr || ann.Ended(); });
        REQUIRE(MCTestGuest::PlayerNamed(CoopGuestName) != nullptr);
        const uint32_t guest = MCTestGuest::PlayerNamed(CoopGuestName)->Id;
        MCSessionManager& manager = *MultiPlayer()->SessionManager;
        MCTwoGames::PlayTo("the guest in the room",
                           [&]
                           {
                               const std::shared_ptr<MCFidpGroup> everyone =
                                   manager.GetGroup(MultiPlayer()->AllPlayerGroupID);
                               return MCTestGuest::RoomShowsReady(guest) && everyone != nullptr &&
                                      std::ranges::contains(everyone->Players, guest);
                           });

        // Both players on one side; the campaign mission's co-op room, its packet and data the same on both.
        MCRoomModel& room = GlobalLog()->Room;
        room.Assign(manager.MyPlayerID, 1, 0);
        room.Assign(guest, 1, 1);
        // The co-op campaign hosted (a new one, START0 dealt; or the copy kept), its mission the room's; the guest seated
        // by its key and sent the save, the room's start waiting for it.
        const std::string_view startFile =
            play == MCCoopPlay::Expansion ? MCSaves::StartFileOf(MCSaves::MCCampaign::Expansion) : CoopStartFile;
        // (On a fan campaign's data: its package laid first, which the guest's game lays by the room's packet.)
        REQUIRE((!package.has_value() || MCCoopPackages::Lay(package)));
        REQUIRE((kept.empty() ? MCCoopSession::HostNew(startFile) : MCCoopSession::HostKept(kept)));

        // Port-only (the workspace's SPEC-coop.md, "Joining"): a kept campaign's guest is new to it (no copy keeps a seat
        // for its key: the further-on copy's, the big save's, the beside test's): it waits, BEGIN PLANNING off, until
        // the host seats it in seat 2 (the big save's next new seat; the further-on copy's and the beside test's, its
        // player away).
        if (!kept.empty())
        {
            MCTwoGames::PlayTo("the guest waiting", [&] { return CoopSessionHeld().Asked(guest) || ann.Ended(); });
            CHECK(!CoopSessionHeld().Campaign.SeatOf(guest).has_value());
            CHECK(!room.CanStart);

            if (play == MCCoopPlay::BigSave)
            {
                SeatThroughOutage(manager, guest, room);
            }
            else
            {
                REQUIRE(MCCoopSession::SeatPlayer(guest, 1));
            }
        }

        // Port-only (the r16 review): the guest that can't read the host's save leaves; BEGIN PLANNING was never on.
        if (play == MCCoopPlay::SaveUnread)
        {
            bool began = false;
            MCTwoGames::PlayTo("the guest gone",
                               [&]
                               {
                                   const bool there = MCTestGuest::PlayerNamed(CoopGuestName) != nullptr;
                                   began = began || (there && room.CanStart);
                                   return !there;
                               });
            CHECK(!began);
            CheckGuestLeft(folder.Path(), ann);
            ended.Say();
            CHECK(ann.Passed());
            return;
        }

        MCTwoGames::PlayTo("the mission's data check and the guest seated",
                           [&room] { return room.CanStart && MCTestGuest::DialogText().empty(); });
        CHECK_EQ(MultiPlayer()->RoomNeeds.Features, package.has_value() ? MCCoopPackageNeeds : MCCoopNeeds);
        MCCoopSession& session = CoopSessionHeld();
        CHECK_EQ(session.Campaign.SeatOf(manager.MyPlayerID), std::optional<size_t>(0));
        CHECK_EQ(session.Campaign.SeatOf(guest), std::optional<size_t>(1));
        CHECK_EQ(session.Campaign.Seats[0].Name, std::string(CoopHostName));
        CHECK_EQ(session.Campaign.Seats[1].Name, std::string(CoopGuestName));

        // Both games hold the same save: the guest's made from the seats it holds is the host's, byte for byte.
        const std::filesystem::path guestSave = folder.Path() / CoopGuestSaveFile;

        MCTwoGames::PlayTo("the guest's save",
                           [&guestSave, &ann] { return std::filesystem::exists(guestSave) || ann.Ended(); });
        const std::vector<uint8_t> hostSave = CoopSaveMade();
        CHECK(BytesSaid(guestSave) == hostSave);
        const std::expected<std::vector<uint8_t>, std::string> keptSave = MCCoopCampaign::ReadCopy(session.Campaign.Id);
        CHECK((keptSave.has_value() && *keptSave == hostSave));

        // The big save reached the guest whole (its save is the host's, above), the guest still in the game.
        if (play == MCCoopPlay::BigSave)
        {
            const std::shared_ptr<MCFidpPlayer> stayed = manager.GetPlayer(guest);
            CHECK((stayed != nullptr && stayed->HasPlayerNumber));
            // The guest stays in the room until this game's checks are done.
            ended.Say();
            CHECK(ann.Passed());
            return;
        }

        // Port-only (Redux HD; the workspace's SPEC-coop.md, "Seats and the save"): the room plays this game's save, not
        // the guest's further-on copy (the host's seat as marked in it); on to the planning (the orders' test's).
        if (BringsOwnCopy(play))
        {
            CHECK(session.Campaign.Seats[0].Company.ResourcePoints != CoopNewerMark);
        }

        const MCGuiHandle<MCRoomScreen> screen = RoomScreen();
        REQUIRE(screen);
        MCTwoGames::PlayTo("BEGIN PLANNING", [&screen] { return screen->Seen().CanBegin; });
        screen->PressBegin();
        MCTwoGames::PlayTo("the briefing", [] { return MCCampaignMenu::Shown(); });
        CheckDealt(play == MCCoopPlay::Expansion ? CoopExpansionHostSeat : CoopHostSeat);

        if (play == MCCoopPlay::Seats)
        {
            MCTwoGames::PlayTo(
                "the guest's planning", [&folder, &ann]
                { return std::filesystem::exists(folder.Path() / CoopGuestPlannedSignal) || ann.Ended(); });
            CHECK(ann.Passed());
            return;
        }

        if (play == MCCoopPlay::Orders || BringsOwnCopy(play))
        {
            // The host's own operation: done here, its seat's state sent; then the guest's through it.
            const std::vector<std::shared_ptr<MCLogInventoryItem>>& parts = GlobalLog()->PurchaseComponents->Items;
            const int32_t points = ResourcePoints;
            const auto part = std::ranges::find_if(
                parts, [points](const std::shared_ptr<MCLogInventoryItem>& item)
                { return item->Count != 0 && MasterComponentList[item->MasterID].ResourcePoints <= points; });
            REQUIRE(part != parts.end());
            const int32_t cost = MasterComponentList[(*part)->MasterID].ResourcePoints;
            CHECK(MCCoopOrders::BuyParts((*part)->MasterID, 1) == std::optional(MCCoopAnswer::Done));
            CHECK_EQ(ResourcePoints, points - cost);
            const std::filesystem::path ordered = folder.Path() / CoopGuestOrderedFile;
            MCTwoGames::PlayTo("the guest's orders",
                               [&ordered, &ann] { return std::filesystem::exists(ordered) || ann.Ended(); });
            CHECK(BytesSaid(ordered) == CoopSaveMade());
            CHECK(ann.Passed());
            return;
        }

        if (play == MCCoopPlay::Screens || play == MCCoopPlay::ScreensSwitched)
        {
            SwitchesLooks = play == MCCoopPlay::ScreensSwitched;
            PlanOnScreensAsHost(folder.Path(), session, ann);
            return;
        }

        if (play == MCCoopPlay::ClassicRepairs)
        {
            RepairInClassicAsHost(folder.Path(), session, ann);
            // The guest stays in the room until this game's checks are done.
            ended.Say();
            CHECK(ann.Passed());
            return;
        }

        if (play == MCCoopPlay::SeatSync)
        {
            SyncSeatsAsHost(folder.Path(), session, ann);
            return;
        }

        if (play == MCCoopPlay::Campaign)
        {
            PlayCampaignAsHost(folder.Path(), ann);
            // The guest stays in the room until this game's checks are done (PlayCampaignAsGuest).
            ended.Say();
            CHECK(ann.Passed());
            return;
        }

        if (play == MCCoopPlay::HostDrop)
        {
            PlayHostDropAsHost(folder.Path(), ann);
            return;
        }

        // Port-only (the r16 review): the guest whose start file fails leaves; this game plays the mission without it.
        if (play == MCCoopPlay::ProfileBlocked)
        {
            IntoTheCoopMission(0);
            CheckGuestLeft(folder.Path(), ann);
            ended.Say();
            CHECK(ann.Passed());
            return;
        }

        if (play == MCCoopPlay::GuestLeaves)
        {
            PlayOnAlone(folder.Path(), guest, ann);
            return;
        }

        if (play == MCCoopPlay::LastMission)
        {
            const int32_t points = SeatsPoints();
            CheckThirdLanceAgreed(0);
            IntoTheCoopMission(0);
            const int32_t mission = session.Campaign.Mission;
            const uint32_t serial = session.Campaign.Serial;
            CHECK_EQ(mission, static_cast<int32_t>(Mission()->LastScenario));
            const std::filesystem::path guestUnits = folder.Path() / CoopGuestUnitsFile;
            MCTwoGames::PlayTo("the guest's mission",
                               [&] { return std::filesystem::exists(guestUnits) || ann.Ended(); });
            EndOnHostAsWin();
            EndTheCampaign(mission, serial, points);
            CHECK(ann.Passed());
            return;
        }

        if (play == MCCoopPlay::SaveBlocked)
        {
            PlaySaveBlockedAsHost(folder.Path(), ann);
            // The guest stays in the room until this game's checks are done (PlaySaveBlockedAsGuest).
            ended.Say();
            CHECK(ann.Passed());
            return;
        }

        if (play == MCCoopPlay::NextMission || play == MCCoopPlay::NextMissionAlone || play == MCCoopPlay::Expansion)
        {
            PlayNextMissionAsHost(folder.Path(), ann, guest, play == MCCoopPlay::NextMissionAlone);
            // The guest stays in the next mission's room until this game's checks are done (PlayNextMissionAsGuest).
            ended.Say();
            CHECK(ann.Passed());
            return;
        }

        if (LeavesResultsEarly(play))
        {
            PlayLeftResultsAsHost(folder.Path(), ann, play);
            return;
        }

        // The fielded test: the host's own first 'Mech and its MechWarrior changed here, the guest's on its seat.
        std::map<size_t, float> changed;

        if (play == MCCoopPlay::Fielded)
        {
            const std::optional<size_t> own = session.OwnSeatIn;
            REQUIRE(own.has_value());
            changed[*own] = ChangeSeatsFirstMech(session, *own);
            changed[1] = ChangeSeatsFirstMech(session, 1);
        }

        // The twins test: the host's and the guest's first 'Mech with several copies of one weapon, some of them hit; this
        // player picks one up and lets it go back into the 'Mech.
        if (play == MCCoopPlay::Twins)
        {
            GiveSeatTwins(session, 0);
            GiveSeatTwins(session, 1);
            PickUpTwin(0, false);
            CHECK_EQ(HitsOfTwins(), std::vector<uint8_t>(TwinHits.begin(), TwinHits.end()));
        }

        // The pilots test: every seat's MechWarriors given their campaign state here, on its seat, this game's own first.
        if (play == MCCoopPlay::Pilots)
        {
            GiveSeatsCampaignPilots(session);
        }

        if (play == MCCoopPlay::ThirdLance)
        {
            IntoTheThirdLance(0);
            CheckCoopLoaded(CoopThirdLanceMission);
        }
        else
        {
            IntoTheCoopMission(0);

            if (play == MCCoopPlay::Beside)
            {
                CheckCoopLoaded(CoopBesideMission, CoopBesideHostMissionUnits);
            }
            else
            {
                CheckCoopLoaded();
            }
        }

        const std::filesystem::path guestUnits = folder.Path() / CoopGuestUnitsFile;
        MCTwoGames::PlayTo("the guest's units", [&guestUnits] { return std::filesystem::exists(guestUnits); });
        CHECK_EQ(WordsSaid(guestUnits), UnitsSeen());

        // Port-only (the workspace's SPEC-coop.md, "The room and the door"): both games play the mission at the host's
        // difficulty (HARD), the guest's own Preferences EASY.
        if (play == MCCoopPlay::Difficulty)
        {
            CHECK(DifficultySettings.SalvageChance[0] != DifficultySettings.SalvageChance[1]);
            const std::string expected =
                std::format(DifficultyFormat, CoopHostDifficulty, DifficultySettings.Salvage(0, CoopHostDifficulty),
                            CoopGuestDifficulty);
            CHECK_EQ(MissionDifficulty(), CoopHostDifficulty);
            CHECK_EQ(MechSalvageChance, DifficultySettings.Salvage(0, CoopHostDifficulty));
            const std::filesystem::path guestDifficulty = folder.Path() / CoopGuestDifficultyFile;
            MCTwoGames::PlayTo("the guest's difficulty", [&guestDifficulty, &ann]
                               { return std::filesystem::exists(guestDifficulty) || ann.Ended(); });
            CHECK_EQ(WordsSaid(guestDifficulty), expected);
            CHECK(ann.Passed());
            return;
        }

        if (play == MCCoopPlay::Beside)
        {
            CheckBeside(folder.Path());
            CHECK(ann.Passed());
            return;
        }

        if (play == MCCoopPlay::ThirdLance)
        {
            CheckThirdLance(folder.Path());
            // The guest's units stay its own until this game's checks are done.
            ended.Say();
            CHECK(ann.Passed());
            return;
        }

        if (play == MCCoopPlay::Together)
        {
            PlayTogetherAsHost(folder.Path(), ann);
            ReplayAsHost(folder.Path(), ann);
            // The guest stays in the room until this game's checks are done (ReplayAsGuest).
            ended.Say();
            CHECK(ann.Passed());
            return;
        }

        if (play == MCCoopPlay::Fielded)
        {
            CheckFielded(folder.Path(), changed);
            CHECK(ann.Passed());
            return;
        }

        if (play == MCCoopPlay::Twins)
        {
            CheckSameStart(folder.Path());
            CHECK(ann.Passed());
            return;
        }

        // Every player's MechWarriors fight with their campaign's state on both games: the host's, which rolls the hits,
        // and the guest's, which shows them.
        if (play == MCCoopPlay::Pilots)
        {
            const std::string campaign = CampaignPilotLines();
            CHECK_EQ(BattlePilotLines(), campaign);
            const std::filesystem::path guestPilots = folder.Path() / CoopGuestPilotsFile;
            MCTwoGames::PlayTo("the guest's pilots",
                               [&guestPilots, &ann] { return std::filesystem::exists(guestPilots) || ann.Ended(); });
            CHECK_EQ(WordsSaid(guestPilots), campaign);
        }

        // Whether the guest asked for a resend: its process's output is then printed, its drift lines with it.
        bool guestAsked = false;

        if (IsFocused(play))
        {
            guestAsked = PlayFocusAsHost(folder.Path(), play, guest, ann);
        }
        else if (play == MCCoopPlay::Capture)
        {
            CaptureAsHost(folder.Path(), ann);
            SalvageAsHost(folder.Path(), ann);
            // The guest stays in the mission until this game's checks are done (SalvageAsGuest).
            ended.Say();
        }
        else if (play != MCCoopPlay::Load && play != MCCoopPlay::ClassicLoad && play != MCCoopPlay::Pilots)
        {
            if (play == MCCoopPlay::Lossy)
            {
                MakeLossy(HostSeed);
            }

            const MCScriptedRun run = PlayScripted(MCTwoGames::PacedFrame, [&ann] { return ann.Ended(); });
            const std::string ours = Outcome(run);

            // The mission ends, the same on both games (the guest's outcome below), clean or lossy (SPEC-coop.md, "Done
            // means": every game in the room ends alike). Whether it ended as single player's is said, not checked: a
            // guest's orders reach the host a frame or two late, so its battle parts from single player's within
            // seconds (the workspace's "Same battle" notes), won big most times and not always (8 Dec: the force fell
            // in about 1 of 10 runs, clean once at 890 s; with lost and late messages, whose resends come six seconds
            // of the mission later at the tests' pace, likewise).
            CHECK(run.Result != 0);
            std::cout << std::format("  as single player's: {}\n", AsSinglePlayer(run) ? "yes" : "no");

            if (!AsSinglePlayer(run))
            {
                std::cout << ours;
            }

            const std::filesystem::path guestOutcome = folder.Path() / CoopGuestOutcomeFile;
            MCTwoGames::PlayTo("the guest's outcome",
                               [&guestOutcome, &ann] { return std::filesystem::exists(guestOutcome) || ann.Ended(); });
            std::istringstream said(WordsSaid(guestOutcome));
            std::string asked;
            std::getline(said, asked);
            std::cout << std::format("  the guest {}\n", asked);
            guestAsked = asked + "\n" != AskedLine(0);

            // A clean run's two games show the same throughout: the guest's drift check finds nothing to ask for. With
            // lost and late messages, what it asked for is said, not checked.
            if (play == MCCoopPlay::Scripted)
            {
                CHECK_EQ(asked + "\n", AskedLine(0));
            }

            CHECK_EQ(std::string(std::istreambuf_iterator<char>(said), {}), ours);
        }

        CHECK(ann.Passed(guestAsked));
    }

    /// <summary>Plays a co-op two-game test: the guest's role when its options say so, else the host's.</summary>
    void PlayCoop(std::string_view port, MCCoopPlay play)
    {
        if (!MCTestGame::Available())
        {
            return;
        }

        if (const auto folder = MCTest::Option(CoopGuestFolderOption); folder.has_value())
        {
            const auto guestPort = MCTest::Option(CoopPortOption);
            const auto guestPlay = MCTest::Option(CoopPlayOption);
            REQUIRE(guestPort.has_value());
            REQUIRE(guestPlay.has_value());
            PlayCoopAsGuest(MCFileSystem::FromUtf8(*folder), *guestPort, PlayNamed(*guestPlay));
            return;
        }

        PlayCoopAsHost(MCTest::Option(CoopPortOption).value_or(port), play);
    }
}

/// <summary>
/// Port-only (Redux HD; the workspace's SPEC-coop.md, "The mission's start file"): two games play the campaign's first
/// mission in co-op, the guest's this test in its role: the host's co-op room on the loopback, the mission's packet and
/// data checked on both, each player's 'Mechs bought and dropped from the mission's weight, the players' one pool
/// (single player's starting lance between them: the host's Firestarter and a Commando, the guest's other Commando),
/// and the load. On both, the mission's own units are the computer commanders', each where its script's number finds
/// it, and each player's 'Mechs are its own commander's at passable places: the host's at the mission's drop zone, the
/// guest's beside it; both games have the same units under the same commanders.
/// </summary>
TEST_CASE_ISOLATED(
    "game: two games load a campaign mission in co-op, the mission's units under the computer commanders")
{
    PlayCoop(CoopLoadPort, MCCoopPlay::Load);
}

/// <summary>
/// Port-only (co-op in CLASSIC; SPEC-coop.md: every co-op screen in both styles): as the load test before, with both
/// games' INTERFACE STYLE CLASSIC: the co-op campaign's planning opens release 12's pages on both, the players' one
/// pool dropped through them, and the mission loads alike.
/// </summary>
TEST_CASE_ISOLATED("game: two games load a campaign mission in co-op through CLASSIC's pages")
{
    PlayCoop(CoopClassicLoadPort, MCCoopPlay::ClassicLoad);
}

/// <summary>
/// Port-only (Redux HD; the workspace's SPEC-coop.md, "Done means"): two games play 1-1 in co-op over the loopback on
/// the scripted orders, each its own 'Mechs (the host's game running the script and the units' brains, the guest's
/// orders through it) to the mission's end: on both, the same objectives decided in the same order and the same
/// result, the guest's drift check asking for nothing throughout, and the same units' states and objectives' digest at
/// the end; whether it ended as single player's run did is said.
/// </summary>
TEST_CASE_ISOLATED("game: two games play 1-1 in co-op on the scripted orders, both ending alike")
{
    PlayCoop(CoopScriptedPort, MCCoopPlay::Scripted);
}

/// <summary>
/// Port-only (Redux HD; the workspace's SPEC-coop.md, "The mission's start file", and its "Same battle" notes): two games
/// load 1-1 in co-op, each player's MechWarriors given their campaign's state first (skills past any store pilot's,
/// original and starting skills, experience and a wound): on both games, the host's, which rolls the hits, and the
/// guest's, which shows them, every player's battle pilots have them, as single player's start file gives its own
/// (red before: each start file named its pilots' profiles, so every pilot fought with its first skills and no wound).
/// </summary>
TEST_CASE_ISOLATED("game: two games load a co-op mission, every player's MechWarriors with their campaign's skills")
{
    PlayCoop(CoopPilotsPort, MCCoopPlay::Pilots);
}

/// <summary>
/// Port-only (Redux HD; the workspace's SPEC-coop.md, "In the mission"): two games play 1-1 in co-op and use the
/// players' controls together: the host's pause stops both (the guest's game held still under a banner naming the
/// host), each player's mark shows on both minimaps, the host's resume lets both go, a strike each from the players'
/// pool is spent on both alike, the chat saying nothing of who called it, and the host's ABORT MISSION, asked
/// first, ends the mission on both games as single player's loss, nobody leaving the session.
/// </summary>
TEST_CASE_ISOLATED("game: two co-op games pause, mark, strike and abort the mission together")
{
    PlayCoop(CoopTogetherPort, MCCoopPlay::Together);
}

/// <summary>
/// Port-only (Redux HD; the workspace's SPEC-coop.md, "In the mission" and "Leaving"): three games, BOB hosting 1-1
/// with ANN and CAT: the host's pause holds both guests' games under its banner, each player's mark shows on all three
/// minimaps in its own colour, CAT's probe from the pool is spent on every game alike; then the host's
/// game drops mid-mission: the mission ends on both guests' games, each keeping the copy from before, and CAT hosts it
/// again from the briefing with ANN in its own seat, the room playing CAT's copy (the host's).
/// </summary>
TEST_CASE_ISOLATED("game: three co-op games pause and mark together, then go on from the dropped host's mission")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    if (const auto name = MCTest::Option(CoopThreeNameOption); name.has_value())
    {
        const auto folder = MCTest::Option(CoopGuestFolderOption);
        REQUIRE(folder.has_value());
        REQUIRE((*name == CoopGuestName || *name == CoopThirdName));
        PlayThreeAsGuest(MCFileSystem::FromUtf8(*folder), *name);
        return;
    }

    PlayThreeAsHost();
}

/// <summary>
/// Port-only (Redux HD; the workspace's SPEC-coop.md, "Leaving"): three games planning a co-op mission, and the host's
/// game gone: the planning ends on both guests' games, each back at the LAN games told who left, its copy the host's
/// last save (the scan's co-op 7: their planning stayed up, every order waiting on no host, and couldn't begin).
/// </summary>
TEST_CASE_ISOLATED("game: a co-op planning whose host leaves ends on both guests' games, each with its last save")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    if (const auto name = MCTest::Option(CoopThreeNameOption); name.has_value())
    {
        const auto folder = MCTest::Option(CoopGuestFolderOption);
        REQUIRE(folder.has_value());
        REQUIRE((*name == CoopGuestName || *name == CoopThirdName));
        PlanThreeAsGuest(MCFileSystem::FromUtf8(*folder), *name);
        return;
    }

    PlanThreeAsHost();
}

/// <summary>
/// Port-only (Redux HD; the workspace's SPEC-coop.md, "Trades and ComStar"): three games planning a co-op mission, two
/// guests trading through the host: ANN borrows and leases, gives CAT RP and sells it the leased Mad Cat; CAT's offer is
/// declined, and its next is off once it sells what it offered. Every game ends with the host's save, byte for byte.
/// </summary>
TEST_CASE_ISOLATED("game: two guests of three games trade in a co-op planning, every game the same after")
{
    TradeThree(ThreeTradesPort, false);
}

/// <summary>Port-only (Redux HD): the same trades with some of each game's messages lost and some late (MakeLossy).</summary>
TEST_CASE_ISOLATED("game: two guests of three games trade in a co-op planning with lost and late messages")
{
    TradeThree(ThreeTradesLossyPort, true);
}

/// <summary>
/// Port-only (Redux HD; the workspace's SPEC-coop.md, "Leaving"): three games in a co-op room, and the host leaves it:
/// the room goes on under the next player's game with the campaign, new still, from the save it holds: the third player
/// seated again by its key, the host's seat kept, open, and theirs again as they come back to the room. The planning
/// then begins, and the third player's order is done by the new host, the three games' saves and copies the same.
/// Red before: the room rolled over to a game that hosted no campaign, seated nobody and answered no order.
/// </summary>
TEST_CASE_ISOLATED("game: a co-op room whose host leaves goes on with its campaign under the next player's game")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    if (const auto name = MCTest::Option(CoopThreeNameOption); name.has_value())
    {
        const auto folder = MCTest::Option(CoopGuestFolderOption);
        REQUIRE(folder.has_value());
        REQUIRE((*name == CoopGuestName || *name == CoopThirdName));
        CarryThreeAsGuest(MCFileSystem::FromUtf8(*folder), *name);
        return;
    }

    CarryThreeAsHost();
}

/// <summary>
/// Port-only (Redux HD; the workspace's SPEC-coop.md, "Done means"): as the test before, with one in ten of each game's
/// messages lost and one in five late (50-300 ms, later ones passing them): the mission played to its own end, the
/// same objectives in the same order, the same result and the same digests on both games. Whether it ended as single
/// player's is said, not checked: a lost message is sent again seconds of the mission later, so the battle is another
/// (the workspace's coop-engine notes, "Finding 11 (8 Dec)").
/// </summary>
TEST_CASE_ISOLATED("game: two games play 1-1 in co-op with lost and late messages to its end, the two games alike")
{
    PlayCoop(CoopLossyPort, MCCoopPlay::Lossy);
}

/// <summary>
/// Port-only (Redux HD; the workspace's SPEC-coop.md, "Seats and the save"): a new co-op campaign hosted (START0 dealt
/// to the host's seat), the guest joining is seated by its key in seat 1 and the campaign dealt again between the two;
/// both games hold the same save (the guest's made from the seats it holds is the host's, byte for byte), and each
/// game's planning holds its own seat: the host's Commando A and Firestarter, the guest's Commando W and HAWK, 2500
/// points each.
/// </summary>
TEST_CASE_ISOLATED("game: co-op campaign: the guest is seated by its key, both games hold the same save, each its seat")
{
    PlayCoop(CoopSeatsPort, MCCoopPlay::Seats);
}

/// <summary>
/// Port-only (Redux HD; the workspace's SPEC-coop.md, "Seats and the save"): in a co-op campaign's planning the host's
/// own purchase is done on its game and its seat sent; the guest's operations go to the host, which does them on the
/// guest's seat as single player would and sends it back: a MechWarrior hired (the points paying the store's price),
/// hired again (not there any more, nothing paid), boarded on the guest's 'Mech, a 'Mech bought and sold back. Both
/// games' saves are the same after.
/// </summary>
TEST_CASE_ISOLATED("game: co-op campaign: a guest's purchases and pilots go through the host, both games the same")
{
    PlayCoop(CoopOrdersPort, MCCoopPlay::Orders);
}

/// <summary>
/// Port-only (Redux HD; the workspace's SPEC-coop.md, "Between missions"): a co-op guest's planning screens act through
/// the host, each move one order (the screen's own calls on its seat as single player's), shown at once (the user's, 9
/// Dec: "show it now"), nothing waiting: under its open 'MECH BAY the seat replaced by the host (points, damage) keeps
/// the pick; a repair slider dragged (its places one order, its last), REPAIR ALL, REFIT ALL (its window's REFIT the
/// order), REPAIR FORCE and REFIT FORCE; two parts bought (paid for before the answer) and one sold; a 'Mech bought and into the force, a
/// MechWarrior moved into it, another boarded, one out, a part taken out and fitted again, the 'Mech out and sold, a
/// MechWarrior dismissed. A buy the host refuses (the guest's view behind) is undone and says so in a sentence naming the part. The
/// host's own buy is done at once. Both games hold the same save at the end, byte for byte.
/// </summary>
TEST_CASE_ISOLATED("game: a co-op guest's planning screens act through the host, each move waiting on its answer")
{
    PlayCoop(CoopScreensPort, MCCoopPlay::Screens);
}

/// <summary>
/// Port-only (co-op in CLASSIC; SPEC-coop.md: every co-op screen in both styles): the host's and the guest's CLASSIC
/// 'MECH BAY mends their 'Mechs as single player's does, each with its own mouse: the armour's slider dragged on and taken
/// back (refunded), the engine's let go between two of its places, and dragged down, up and down again, REPAIR ALL, REFIT
/// ALL and its question's OK; the host does every order of the guest's, and both games hold the same save at the end (red
/// before: the sliders and both buttons did nothing in co-op).
/// </summary>
TEST_CASE_ISOLATED("game: a co-op host and guest repair and refit on CLASSIC's 'MECH BAY")
{
    PlayCoop(CoopClassicRepairsPort, MCCoopPlay::ClassicRepairs);
}

/// <summary>
/// Port-only (SPEC-menus.md's INTERFACE STYLE): the same planning with both games switching between CLASSIC and MODERN:
/// the guest with each order still out, the switch done when its answer comes, and back; the host at every frame it waits,
/// as the guest's orders come. The same seats, points and saves.
/// </summary>
TEST_CASE_ISOLATED("game: a co-op planning's host and guest switch looks as each other's orders come")
{
    PlayCoop(CoopScreensSwitchedPort, MCCoopPlay::ScreensSwitched);
}

/// <summary>
/// Port-only (Redux HD; the workspace's SPEC-coop.md, "Seats and the save"): the host hosts the copy it keeps of a
/// campaign; the guest joining keeps a further-on copy of it (a higher serial, the host's seat marked): the room plays
/// the host's, both games holding its save, the guest's copy its own until the planning begins. Then the host's next
/// save is the guest's copy, whatever its serial, the copy it brought kept beside it as a backup. Port-only
/// ("Joining"): neither copy keeps a seat for the guest's key, so it waits, the room's start off, until the host seats
/// it in the campaign's next new seat.
/// </summary>
TEST_CASE_ISOLATED("game: co-op campaign: the room plays the host's save, a guest's further-on copy kept as a backup")
{
    PlayCoop(CoopNewerPort, MCCoopPlay::Newer);
}

/// <summary>
/// Port-only (Redux HD; the workspace's SPEC-coop.md, "Seats and the save"): as the test before, the guest's copy played
/// on apart with fewer saves than the host's since (the scan's co-op 3): a lower serial says nothing of how far on it
/// is, so it's backed up all the same, not lost to the host's.
/// </summary>
TEST_CASE_ISOLATED("game: co-op campaign: a guest's copy played on apart is backed up, its serial below the host's too")
{
    PlayCoop(CoopApartPort, MCCoopPlay::Apart);
}

/// <summary>
/// Port-only (Redux HD; the workspace's SPEC-coop.md, "The room and the door"): the host's Preferences HARD, the
/// guest's own EASY: both games load the campaign's mission at the host's difficulty (its salvage chance HARD's), the
/// guest's Preferences left as they were.
/// </summary>
TEST_CASE_ISOLATED("game: co-op campaign: every game plays the mission at the host's difficulty, never its own")
{
    PlayCoop(CoopDifficultyPort, MCCoopPlay::Difficulty);
}

/// <summary>
/// Port-only (Redux HD; the workspace's SPEC-coop.md, "The mission's start file"): two games load 1-2 of a kept co-op
/// campaign; the guest's lance, beside the mission's one zone, moves whole to open ground that walks to the host's
/// lance in the zone's forest clearing, the same on both games. Unit by unit, its places outside the clearing stayed
/// there, cut off from the host's lance by the forest it must burn through, and only its last was in the clearing.
/// bertbargo1-YES's MechCommanderCoop first found 1-2's lances beside the zone off open ground.
/// </summary>
TEST_CASE_ISOLATED("game: co-op drop: a lance beside a zone starts whole on open ground the host's lance walks to")
{
    PlayCoop(CoopBesidePort, MCCoopPlay::Beside);
}

/// <summary>
/// Port-only (Redux HD; the workspace's SPEC-coop.md, "The mission's start file"): two games load 1-5 of a kept co-op
/// campaign, each player with a 'Mech in the third lance they share, at the mission's forward zone: a group each lance a
/// player has units in, the same units under the same numbers on both games. (One group a player before: a unit of the
/// third lance would have taken the place, and the number, of its player's own lance's.)
/// </summary>
TEST_CASE_ISOLATED("game: co-op drop: two players' units in the third lance they share start there on both games")
{
    PlayCoop(CoopThirdLancePort, MCCoopPlay::ThirdLance);
}

/// <summary>
/// Port-only (Redux HD; the workspace's SPEC-coop.md, "Seats and the save"): the host hosts a kept campaign whose save
/// is more pieces than the 128 guaranteed messages a game holds unverified for a player (48 'Mechs more in its bay); the
/// guest joining is seated and sent it, each piece once the guest has room for it: the guest stays in the game and
/// both games hold the same save. Sent in one frame, 1998's linkup removed the guest at the 129th piece. The fan co-op
/// fork (bertbargo1-YES's MechCommanderCoop) found such saves.
/// </summary>
TEST_CASE_ISOLATED("game: co-op campaign: a save of more pieces than a guest may hold unverified reaches it whole")
{
    PlayCoop(CoopBigSavePort, MCCoopPlay::BigSave);
}

/// <summary>
/// Port-only (Redux HD; the workspace's SPEC-coop.md, "The mission's start file"): before the mission, the host changes
/// its own seat's first 'Mech (in its planning) and the guest's seat's (put in), each MechWarrior's piloting and
/// gunnery up and the 'Mech's armour cut, and sends each seat's state; the guest's game takes its seat. Both games load
/// 1-1 with each player's own units as their seats hold them: the changed MechWarriors' skills and the 'Mechs' armour
/// in the mission on both, every unit recorded as its seat's under the same numbers, and the two games' start files and
/// the profiles they wrote the same but for each unit's ControlType.
/// </summary>
TEST_CASE_ISOLATED("game: co-op campaign: each seat's units are fielded as its seat holds them, the same on both games")
{
    PlayCoop(CoopFieldedPort, MCCoopPlay::Fielded);
}

/// <summary>
/// Port-only (Redux HD; the workspace's SPEC-coop.md, "Between missions"): each seat's first 'Mech carries several copies
/// of one weapon, some hit. The guest's player takes two of them out one right after the other: the ones picked go, each
/// the host's too, though the host's save between them numbers the rest again. Each player then picks one up and lets it
/// go back into the 'Mech: the copies keep their order. Both games start 1-1 from the same files, each weapon's hits in
/// the same location (red before: the second went for the sound copy behind it, and one let go went in another order).
/// </summary>
TEST_CASE_ISOLATED("game: co-op campaign: a 'Mech's hit and whole copies of one weapon stay apart on both games")
{
    PlayCoop(CoopTwinsPort, MCCoopPlay::Twins);
}

/// <summary>
/// Port-only (Redux HD; the workspace's SPEC-coop.md, "After the mission" and "Done means"): two games play the new
/// campaign's 1-1 on the scripted orders, then 1-2 from the campaign's deal: each player's 'Mechs 1-1 left undroppable
/// repaired in the 'MECH BAY first (REPAIR ALL through its order, a guest's seat the same on both games after), boarded
/// if their MechWarrior left them; 1-1 lost on the host after its first 30 s and played again (REPLAY MISSION), the
/// campaign kept at its start; 1-2 played its first minute, then ended on the host as a big win.
/// After each, the host's NEXT MISSION opens the room again in its session at the campaign's next mission, the guest back
/// in its seat by its key; both games' saves are byte for byte the same; each seat's points are its own plus its share of the
/// earnings, each salvaged 'Mech is in the seat of the unit that disabled it, the parts and the rest are dealt in turn
/// from the deal's turn, which moves on a seat, and a MechWarrior's skills change only on the seat that fielded it; a
/// loss keeps nothing.
/// </summary>
TEST_CASE_ISOLATED("game: co-op campaign: two games play 1-1 then 1-2, the results each seat's as the rules say")
{
    PlayCoop(CoopCampaignPort, MCCoopPlay::Campaign);
}

/// <summary>
/// Tool (Redux HD; the workspace's SPEC-coop.md, "Done means"): <c>--coop-campaign-package lostech</c> plays the test
/// above on a fan campaign's data (<c>--game</c>'s Campaigns\): its own 'Mechs, parts and MechWarriors through the deal,
/// the battle, the salvage, the results and both games' saves. LosTech's first two missions are 1998's, its battles as the
/// test's; with <c>--coop-sweep-mended 1</c> a harder campaign's are won too, its 1-1 played as long as its 1-2.
/// </summary>
TEST_CASE_ISOLATED(
    "tool: --coop-campaign-package plays a fan campaign's 1-1 then 1-2 in co-op, the results as the rules")
{
    if (CampaignOnPackage())
    {
        PlayCoop(CampaignPackagePort, MCCoopPlay::Campaign);
    }
}

/// <summary>
/// Port-only (the r16 review): two games start 1-1 of a new co-op campaign, the guest's disk refusing the MechWarrior
/// profiles its start file writes (a folder in each one's place, as a full disk refuses them): the guest leaves the match
/// as one whose mission wouldn't load, and the host plays on without it (red before: the guest left its 'Mech out of its
/// start file, the units after it numbered apart from the host's, and played a battle the host didn't).
/// </summary>
TEST_CASE_ISOLATED("game: co-op campaign: a guest whose start file can't be written leaves the match")
{
    PlayCoop(CoopProfileBlockedPort, MCCoopPlay::ProfileBlocked);
}

/// <summary>
/// Port-only (the r16 review): a co-op guest whose game can't read the host's save leaves the room, saying so; the host's
/// BEGIN PLANNING, off until every guest has the save, isn't held up by it for good.
/// </summary>
TEST_CASE_ISOLATED("game: co-op campaign: a guest that can't read the host's save leaves the room")
{
    PlayCoop(CoopSaveUnreadPort, MCCoopPlay::SaveUnread);
}

/// <summary>
/// Port-only (the r16 review): two games play 1-1 of a new co-op campaign; the host's disk refuses the campaign's save
/// (a folder where its copy goes, as a full disk refuses it) when the mission is won. The win's results are dropped: the
/// campaign stays at 1-1 at its serial on both games, the host's copy the one from before, and its chat says the
/// campaign wasn't saved (red before: the campaign moved on to 1-2 and was sent to the guest, though the host's disk
/// kept the 1-1 copy it would restart from).
/// </summary>
TEST_CASE_ISOLATED("game: co-op campaign: a win the host's disk can't save is dropped on every game, and said")
{
    PlayCoop(CoopSaveBlockedPort, MCCoopPlay::SaveBlocked);
}

/// <summary>
/// Port-only (the 0.8.6 trial's playtest; the workspace's SPEC-coop.md, "After the mission"): two games win 1-1 in co-op.
/// Each one's results show every player's MechWarriors, a page each under the player's name, its own first; the guest's
/// show NEXT MISSION too, which waits for the host's, saying so (red before: DONE alone, which left the campaign). The
/// host's NEXT MISSION takes both games to the campaign's next mission's room, 1-2, the guest in its seat.
/// </summary>
TEST_CASE_ISOLATED("game: co-op campaign: past a won mission's results, both games are in the next mission's room")
{
    PlayCoop(CoopNextMissionPort, MCCoopPlay::NextMission);
}

/// <summary>
/// Port-only (the 0.8.6 trial's playtest, its order): as the test before, the host in CLASSIC and the guest in MODERN,
/// the guest choosing DONE on its results once the host's save has come: the host's NEXT MISSION stays, alone (red
/// before: both games' results DONE alone, the playtest's), and opens the next mission's room in CLASSIC, where the
/// guest, joining from the LAN games, sits in its seat at once.
/// </summary>
TEST_CASE_ISOLATED("game: co-op campaign: a guest who chose DONE comes back to its seat in the next mission's room")
{
    PlayCoop(CoopNextMissionAlonePort, MCCoopPlay::NextMissionAlone);
}

/// <summary>
/// Port-only (a 0.9.3 player's report): as "past a won mission's results", in the expansion's campaign, whose missions
/// its file names in capitals ("MCX0101"): the room's data check passes the guest, both play the first mission, and its
/// win takes both to the second's room (red before: "game data differs", COOP_MCX0101.mpk, for every guest at every
/// mission of it).
/// </summary>
TEST_CASE_ISOLATED("game: co-op campaign: two games play the expansion's first mission, then are in its second's room")
{
    PlayCoop(CoopExpansionPort, MCCoopPlay::Expansion);
}

/// <summary>
/// Port-only (Redux HD): a co-op room's packet is the same file from the host, which has the mission's name as the
/// campaign spells it, as from a guest, which has it from the packet's own: for every mission the two campaigns play. The
/// expansion's are in capitals ("MCX0101", the main campaign's "mis0101"), and the room's data check refused each guest.
/// </summary>
TEST_CASE_ISOLATED(
    "game: a co-op room's packet is the same file from the host as from a guest, every campaign mission's")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    REQUIRE(MCTestGame::StartLogistics());
    std::vector<std::string> missions;

    for (const std::string_view master : CampaignMasters)
    {
        std::ranges::copy(CampaignScenarios(master), std::back_inserter(missions));
    }

    REQUIRE_EQ(missions.size(), CampaignMissions);
    // In capitals: what the test is for.
    REQUIRE(std::ranges::contains(missions, std::string("MCX0101")));

    const auto bytesOf = [](const std::string& path) -> std::optional<std::vector<uint8_t>>
    {
        MCFile file;

        if (file.Open(path) != 0)
        {
            return std::nullopt;
        }

        std::vector<uint8_t> bytes(file.GetLength());
        REQUIRE_EQ(file.Read(bytes), static_cast<int32_t>(bytes.size()));
        return bytes;
    };

    for (const std::string& mission : missions)
    {
        MCTest::Scope scope(mission);
        const std::string packet = GamePath(SavePath, MCCoopRoom::PacketName(mission), MCMatchMapExtension);
        REQUIRE(MCCoopRoom::Write(mission));
        const std::optional<std::vector<uint8_t>> hosts = bytesOf(packet);
        REQUIRE(hosts.has_value());
        REQUIRE(MCFileSystem::RemoveFile(packet));
        MCCoopRoom::Provide(packet);
        const std::optional<std::vector<uint8_t>> guests = bytesOf(packet);
        REQUIRE(guests.has_value());
        CHECK(*hosts == *guests);
        // The host's own again after a guest's (a player who joined one before): left as it is.
        CHECK(MCCoopRoom::Write(mission));
        CHECK(bytesOf(packet) == hosts);
        CHECK(MCFileSystem::RemoveFile(packet));
    }
}

/// <summary>
/// Port-only: two games win 1-1 in co-op and the host quits the game on its results (its window closed): the win is in
/// both games' copies, the guest's results stay up, and its DONE goes to the LAN games.
/// </summary>
TEST_CASE_ISOLATED("game: co-op campaign: a win whose host quits on the results is in both games' copies")
{
    PlayCoop(CoopHostQuitsPort, MCCoopPlay::HostQuits);
}

/// <summary>The same, the host's game dropping on the results without a word, as a crash or a lost connection.</summary>
TEST_CASE_ISOLATED("game: co-op campaign: a win whose host drops on the results is in both games' copies")
{
    PlayCoop(CoopHostDropsAtEndPort, MCCoopPlay::HostDropsAtEnd);
}

/// <summary>
/// Two games win 1-1 in co-op and the guest quits the game on its results: the host's NEXT MISSION goes on alone to the
/// next mission's room.
/// </summary>
TEST_CASE_ISOLATED("game: co-op campaign: a win whose guest quits on the results goes on for its host")
{
    PlayCoop(CoopGuestQuitsPort, MCCoopPlay::GuestQuits);
}

/// <summary>
/// A LAN co-op mission whose one guest leaves (the scan's co-op 6): the host plays on with their units, as a launcher's
/// co-op does. Red before: the mission ended there, as a match down to one player does.
/// </summary>
TEST_CASE_ISOLATED("game: a co-op mission goes on for its host when its only guest leaves, their units the host's")
{
    PlayCoop(CoopGuestLeavesPort, MCCoopPlay::GuestLeaves);
}

/// <summary>
/// The campaign's last mission won in co-op (the scan's co-op 2): its results taken as they come up, both games' copies
/// the campaign finished; then the ending and the main menu. Red before: no copy had the win, nor what it earned.
/// </summary>
TEST_CASE_ISOLATED("game: co-op campaign: its last mission's win is kept on both games, the campaign finished")
{
    PlayCoop(CoopLastMissionPort, MCCoopPlay::LastMission);
}

/// <summary>
/// Port-only (Redux HD; the workspace's SPEC-coop.md, "Leaving"): two games play 1-1 of a new co-op campaign; some
/// seconds in, the host's game drops (its links closed without a word, as a crash leaves them: the session rolls over
/// to the guest's game). The guest's mission ends with nobody taking it over (no script run anew, its units' controls
/// as they were, its session not the host's) and nothing applied: back on the LAN games (DONE), the save its session
/// makes is the one from before the mission, and the copy it keeps is that save, byte for byte. It hosts the copy
/// again in a room of its own, at the same mission, 1-1.
/// </summary>
TEST_CASE_ISOLATED(
    "game: co-op campaign: the host's game dropping mid-mission ends it, and the guest hosts its copy again")
{
    PlayCoop(CoopHostDropPort, MCCoopPlay::HostDrop);
}

namespace
{
    /// <summary>
    /// Port-only (Redux HD; the workspace's SPEC-coop.md, "After the mission"): the launcher co-op tests' ports (29055 to
    /// 29119 are the other two-game tests'); the guest's words: its mission up, and its room again after the host's NEXT
    /// MISSION (<see cref="LauncherRoomLine"/>); and the host's word that its checks of the room are done.
    /// </summary>
    constexpr std::string_view CoopLauncherPort = "29120";
    constexpr std::string_view CoopLauncherDonePort = "29482";
    constexpr std::string_view CoopLauncherPlanningPort = "29122";
    /// <summary>The launcher's room's players: MCO's launcher's own number.</summary>
    constexpr int32_t LauncherRoomPlayers = 6;
    constexpr std::string_view LauncherGuestMissionSignal = "guest-mission";
    constexpr std::string_view LauncherGuestRoomFile = "guest-room";
    /// <summary>The host's word that the mission is about to end: a slow guest stands still over it.</summary>
    constexpr std::string_view LauncherEndingSignal = "ending";
    constexpr std::string_view LauncherHostCheckedSignal = "host-checked";
    /// <summary>The host's word in the planning test that its planning is up (the guest leaves it then).</summary>
    constexpr std::string_view LauncherHostPlanningSignal = "host-planning";
    /// <summary>
    /// How long the host's game is watched after its guest left its planning: past the five seconds 1998's "has left"
    /// dialog took to end a launcher's match.
    /// </summary>
    constexpr std::chrono::seconds LostPlayerWatch{8};
    /// <summary>How long the launcher test's 1-1 plays before its host ends it as a win, in the mission's seconds.</summary>
    constexpr float LauncherMissionSeconds = 5.0f;
    /// <summary>The campaign's mission after 1-1 won: 1-2.</summary>
    constexpr int32_t CoopSecondMission = 1;
    /// <summary>The option that tells the launcher test's guest it chooses DONE on its results.</summary>
    constexpr std::string_view CoopGuestDoneOption = "coop-guest-done";

    /// <summary>How the launcher test's guest leaves its results: on its host's NEXT MISSION, or by its own DONE.</summary>
    enum class MCLauncherGuest
    {
        FollowsNextMission,
        ChoosesDone,
    };

    /// <summary>
    /// The exit code a launcher's game ends with once <paramref name="act"/> runs, frames played after it for
    /// <paramref name="wait"/> at most; none if it went on.
    /// </summary>
    std::optional<int32_t> GameEndOn(const std::function<void()>& act, std::chrono::seconds wait = MCTwoGames::PeerWait)
    {
        const auto deadline = std::chrono::steady_clock::now() + wait;

        try
        {
            act();

            while (std::chrono::steady_clock::now() < deadline)
            {
                MCTwoGames::PacedFrame();
            }
        }
        catch (const MCGameQuit& ended)
        {
            return ended.ExitCode;
        }

        return std::nullopt;
    }

    /// <summary>
    /// The launcher test's guest's word on its room: the campaign's mission, its seat, and whether it's the session and
    /// the player it played the mission in.
    /// </summary>
    std::string LauncherRoomLine(int32_t mission, std::optional<size_t> seat, bool sameSession)
    {
        return std::format("mission {}, seat {}, same session {}", mission,
                           seat.has_value() ? std::to_string(*seat) : std::string("none"), sameSession);
    }

    /// <summary>
    /// Waits without frames (no game booted yet) for the host's word <paramref name="file"/>, <see
    /// cref="MCTwoGames::PeerWait"/> at most: whether it came.
    /// </summary>
    bool WordBeforeBoot(const std::filesystem::path& file)
    {
        const auto deadline = std::chrono::steady_clock::now() + MCTwoGames::PeerWait;

        while (!std::filesystem::exists(file))
        {
            if (std::chrono::steady_clock::now() >= deadline)
            {
                return false;
            }

            std::this_thread::sleep_for(WordPoll);
        }

        return true;
    }

    /// <summary>
    /// The launcher tests' guest started by its launcher (-join) into the host's room once the host says it's hosting.
    /// </summary>
    void JoinLauncherCoop(const std::filesystem::path& folder, std::string_view port)
    {
        MCTwoGames::HostEnded = folder / CoopHostEndedSignal;
        REQUIRE(WordBeforeBoot(folder / CoopHostingSignal));
        REQUIRE(MCTestGame::StartLobby(std::format("-join 127.0.0.1 -port {} -player {}", port, CoopGuestName)));
        REQUIRE(LaunchedFromLobby);
        MCTwoGames::PlayTo("the host's room", [] { return MCTestGuest::InSession() && MCTestGuest::InRoom(); });
    }

    /// <summary>
    /// The launcher tests' host started by its launcher (-host) into its room for six, <paramref name="ann"/>'s game in
    /// it: a new co-op campaign chosen there (CHOOSE CAMPAIGN), the room one for three from then on, the guest seated by
    /// its key and sent the save, and BEGIN PLANNING pressed; the guest's player.
    /// </summary>
    uint32_t HostLauncherCoopToPlanning(const std::filesystem::path& folder, std::string_view port,
                                        MCTestGuest::PeerProcess& ann)
    {
        REQUIRE(MCTestGame::StartLobby(
            std::format("-host -port {} -player {} -maxplayers {}", port, CoopHostName, LauncherRoomPlayers)));
        REQUIRE(LaunchedFromLobby);
        std::ofstream(folder / CoopHostingSignal).put('1');

        MCTwoGames::PlayTo("the guest",
                           [&ann] { return MCTestGuest::PlayerNamed(CoopGuestName) != nullptr || ann.Ended(); });
        REQUIRE(MCTestGuest::PlayerNamed(CoopGuestName) != nullptr);
        const uint32_t guest = MCTestGuest::PlayerNamed(CoopGuestName)->Id;
        MCSessionManager& manager = *MultiPlayer()->SessionManager;
        MCTwoGames::PlayTo("the guest in the room",
                           [&]
                           {
                               const std::shared_ptr<MCFidpGroup> everyone =
                                   manager.GetGroup(MultiPlayer()->AllPlayerGroupID);
                               return MCTestGuest::RoomShowsReady(guest) && everyone != nullptr &&
                                      std::ranges::contains(everyone->Players, guest);
                           });

        REQUIRE(MCChooseCampaignModel::Offered(GlobalLog()->Room));
        REQUIRE(MCChooseCampaignModel::Host({.Campaign = MCSaves::MCCampaign::Original}));
        CHECK_EQ(GlobalLog()->Room.Most(), static_cast<int32_t>(MCCoopCampaign::MostSeats));
        MCTwoGames::PlayTo("the guest seated",
                           [] { return GlobalLog()->Room.CanStart && MCTestGuest::DialogText().empty(); });
        const MCGuiHandle<MCRoomScreen> screen = RoomScreen();
        REQUIRE(screen);
        MCTwoGames::PlayTo("BEGIN PLANNING", [&screen] { return screen->Seen().CanBegin; });
        screen->PressBegin();
        return guest;
    }

    /// <summary>
    /// The launcher test's guest: started by its launcher (-join) into the host's room, seated in the new campaign, into
    /// 1-1. On its results (the host's end of the mission) it has NEXT MISSION, and DONE, which ends its game where it
    /// chooses it (<paramref name="leaving"/>); else at the host's NEXT MISSION they close into its room in the same
    /// session, as the same player, the campaign at 1-2 and its seat kept, and once the host has checked the room, its
    /// LEAVE asks and ends the game.
    /// </summary>
    void PlayLauncherCoopAsGuest(const std::filesystem::path& folder, std::string_view port, MCLauncherGuest leaving)
    {
        JoinLauncherCoop(folder, port);
        MCSessionManager& manager = *MultiPlayer()->SessionManager;
        const std::shared_ptr<MCFidpSession> session = manager.CurrentSession();
        const uint32_t me = manager.MyPlayerID;
        MCTwoGames::PlayTo("the host's campaign", HoldsHostsCampaign);
        // Its room says three players at most too, joined as one for six (0.9.4's test hosts one for two).
        CHECK(GlobalLog()->Room.Most() <= static_cast<int32_t>(MCCoopCampaign::MostSeats));
        IntoTheCoopMission(1);
        MCTwoGames::Say(folder / LauncherGuestMissionSignal, "1");

        // The host's end of the mission: its results, with NEXT MISSION, which waits for the host's, and DONE.
        // This game slow as it comes: the end and the host's save with the win reach it in one frame.
        const auto slowAtTheEnd = [&folder, stood = false]() mutable
        {
            constexpr auto Stands = std::chrono::milliseconds(1500);

            if (!stood && std::filesystem::exists(folder / LauncherEndingSignal))
            {
                stood = true;
                std::this_thread::sleep_for(Stands);
            }

            MCTwoGames::PacedFrame();
        };

        MCTwoGames::PlayTo("the results", [] { return Mission()->ResultsUp(); }, slowAtTheEnd);
        const MCOptionalRef<MCResultsScreen> results = MCResultsMenu::Screen();
        REQUIRE(results.has_value());
        CHECK(results->get().RematchShown());
        CHECK(!MCMissionEnd::TimesOut());

        // DONE ends a launcher's co-op game at its results, as a launcher's match's.
        if (leaving == MCLauncherGuest::ChoosesDone)
        {
            const std::string id = CoopSessionHeld().Campaign.Id;
            CHECK(GameEndOn([&results] { results->get().MoveOn(); }) == std::optional<int32_t>(0));
            // The win in its copy, though it left before the host moved on (the scan's co-op 1).
            const std::expected<std::vector<uint8_t>, std::string> kept = MCCoopCampaign::ReadCopy(id);
            REQUIRE(kept.has_value());
            const std::expected<MCCoopCopy, std::string> facts = MCCoopCampaign::Facts(*kept);
            REQUIRE(facts.has_value());
            CHECK_EQ(facts->Mission, CoopSecondMission);
            return;
        }

        const uint32_t serial = CoopSessionHeld().Campaign.Serial;
        results->get().Rematch();
        CHECK(Mission()->ResultsUp());

        // The host's NEXT MISSION: the co-op room again, holding the campaign's save after the mission, seated again.
        MCTwoGames::PlayTo("the co-op room again",
                           [serial]
                           {
                               return MultiPlayer()->InMission == 0 && GlobalLog() != nullptr &&
                                      MCTestGuest::InRoom() && HoldsHostsCampaign() &&
                                      CoopSessionHeld().Campaign.Serial > serial;
                           });
        const MCCoopSession& held = CoopSessionHeld();
        MCTwoGames::Say(folder / LauncherGuestRoomFile,
                        LauncherRoomLine(held.Campaign.Mission, held.OwnSeat(),
                                         manager.CurrentSession() == session && manager.MyPlayerID == me));

        // The host's checks done: LEAVE asks, and its LEAVE ends a launcher's game.
        MCTwoGames::PlayTo("the host's checks",
                           [&folder] { return std::filesystem::exists(folder / LauncherHostCheckedSignal); });
        REQUIRE(MCScreenFlow::Back());
        MCTwoGames::PacedFrame();
        REQUIRE(MCRmlDialogs::Shown());
        CHECK_EQ(MCRmlDialogs::Dialog()->Said().Heading, std::string(MCMenuScreens::LeaveGameQuestion));
        CHECK(GameEndOn([] { MCRmlDialogs::Dialog()->PressMain(); }) == std::optional<int32_t>(0));
    }

    /// <summary>
    /// The launcher test's host: started by its launcher (-host) into its room for two, a new co-op campaign hosted and
    /// the guest seated, 1-1 played a few seconds and ended as a win. Its results offer NEXT MISSION and stay up for it.
    /// A guest that chooses DONE (<paramref name="leaving"/>) leaves the session, the results staying up; NEXT MISSION
    /// then takes this game alone back to the co-op room in the same session, the campaign at 1-2 with it in its seat.
    /// Else NEXT MISSION takes both games back to the co-op room in the same session as the same players, the session
    /// taking joins again, the campaign at 1-2 with each player in their seat by key; the guest's LEAVE then ends its
    /// game, its player gone from the room.
    /// </summary>
    void PlayLauncherCoopAsHost(std::string_view port, MCLauncherGuest leaving)
    {
        MCScratchFolder folder("mc_tests_coop", port);
        std::vector<std::pair<std::string, std::string>> options = {
            {std::string(CoopGuestFolderOption), MCFileSystem::ToUtf8(folder.Path())},
            {std::string(CoopPortOption), std::string(port)}};

        if (leaving == MCLauncherGuest::ChoosesDone)
        {
            options.emplace_back(std::string(CoopGuestDoneOption), "1");
        }

        // Before this game opens its sockets, which the peer would hold too.
        MCTestGuest::PeerProcess ann(CoopGuestName, options);
        // Says this game's test is over when it ends, so a test that fails doesn't leave ANN's game waiting for it.
        struct MCHostEnd
        {
            std::filesystem::path Signal;
            ~MCHostEnd() { std::ofstream(Signal).put('1'); }
        } const ended{folder.Path() / CoopHostEndedSignal};
        const uint32_t guest = HostLauncherCoopToPlanning(folder.Path(), port, ann);
        MCSessionManager& manager = *MultiPlayer()->SessionManager;
        const std::shared_ptr<MCFidpSession> session = manager.CurrentSession();
        const uint32_t me = manager.MyPlayerID;
        IntoTheCoopMission(0);
        const std::filesystem::path guestMission = folder.Path() / LauncherGuestMissionSignal;
        MCTwoGames::PlayTo("the guest's mission",
                           [&guestMission, &ann] { return std::filesystem::exists(guestMission) || ann.Ended(); });
        MCTwoGames::PlayTo("the mission's first seconds", [] { return ScenarioTime >= LauncherMissionSeconds; });
        const uint32_t serial = CoopSessionHeld().Campaign.Serial;
        // (The guest standing still before the end goes.)
        MCTwoGames::Say(folder.Path() / LauncherEndingSignal, "1");
        constexpr auto GuestSees = std::chrono::milliseconds(200);
        std::this_thread::sleep_for(GuestSees);
        EndOnHostAsWin();

        // The results: NEXT MISSION, theirs to press, never closing by themselves; the game doesn't end at them.
        MCTwoGames::PlayTo("the results", [] { return Mission()->ResultsUp() && MCRoomEnd::OffersRematch(); });
        const MCOptionalRef<MCResultsScreen> results = MCResultsMenu::Screen();
        REQUIRE(results.has_value());
        CHECK(results->get().RematchShown());
        CHECK_EQ(results->get().RematchWord(), std::string(MCResultsMenu::NextMissionWord));
        CHECK(!MCMissionEnd::TimesOut());
        CHECK(MCRoomEnd::TakesOnAfterMatch());

        // The guest's DONE ends its game: its player leaves the session, these results staying up with NEXT MISSION.
        if (leaving == MCLauncherGuest::ChoosesDone)
        {
            MCTwoGames::PlayTo("the guest's DONE", [guest, &manager] { return manager.GetPlayer(guest) == nullptr; });
            CHECK(Mission()->ResultsUp());
            CHECK(MCRoomEnd::OffersRematch());
        }

        // Its first word of NEXT MISSION to the guest lost, as a network may lose a plain message: said again, the guest
        // still follows.
        const auto lost = std::make_shared<bool>(false);

        if (leaving == MCLauncherGuest::FollowsNextMission)
        {
            manager.SendFault = [lost](uint32_t, std::span<const uint8_t> message)
            {
                const bool goesOn =
                    message.size() >= sizeof(MCMPLongMessage) &&
                    ReadLinkupMessage<MCFIMessageHeader>(message).Type() ==
                        static_cast<uint16_t>(MCMPMessageType::RoomEnds) &&
                    ReadLinkupMessage<MCMPLongMessage>(message).Value == std::to_underlying(MCRoomEnd::MCHow::GoesOn);
                const bool lose = goesOn && !*lost;
                *lost = *lost || lose;
                return MCSessionManager::MCSendFault{.Lost = lose};
            };
        }

        results->get().Rematch();

        // The co-op room again, in the same session, as the same player, the session taking joins again.
        MCTwoGames::PlayTo(
            "the co-op room again",
            [] { return MultiPlayer()->InMission == 0 && GlobalLog() != nullptr && MCTestGuest::InRoom(); });
        manager.SendFault = nullptr;
        CHECK(manager.CurrentSession() == session);
        CHECK_EQ(manager.MyPlayerID, me);
        CHECK(!manager.SessionLocked());
        CHECK((session->SessionDesc.dwFlags & DPSESSION_NEWPLAYERSDISABLED) == 0);
        CHECK_EQ(GlobalLog()->Room.Most(), static_cast<int32_t>(MCCoopCampaign::MostSeats));

        // Alone: the campaign at 1-2, this player in its seat.
        if (leaving == MCLauncherGuest::ChoosesDone)
        {
            const MCCoopSession& alone = CoopSessionHeld();
            CHECK(alone.Campaign.Serial > serial);
            CHECK_EQ(alone.Campaign.Mission, CoopSecondMission);
            CHECK_EQ(alone.Campaign.SeatOf(me), std::optional<size_t>(0));
            CHECK(ann.Passed());
            return;
        }

        CHECK(*lost);

        // The campaign at 1-2, the room's mission, each player in their seat by key once the guest asked again.
        MCTwoGames::PlayTo(
            "the guest seated again",
            [&ann] { return (GlobalLog()->Room.CanStart && MCTestGuest::DialogText().empty()) || ann.Ended(); });
        const MCCoopSession& held = CoopSessionHeld();
        CHECK(held.Campaign.Serial > serial);
        CHECK_EQ(held.Campaign.Mission, CoopSecondMission);
        CHECK_EQ(held.Campaign.SeatOf(me), std::optional<size_t>(0));
        CHECK_EQ(held.Campaign.SeatOf(guest), std::optional<size_t>(1));
        const std::optional<std::string> roomMission = MCCoopRoom::MissionOf(GlobalLog()->Room.LoadedMission);
        REQUIRE(roomMission.has_value());
        CHECK(MCIEquals(*roomMission, Mission()->Scenarios[static_cast<size_t>(CoopSecondMission)]));

        // The guest's word: its room at 1-2 in its seat, in the same session as the same player.
        const std::filesystem::path guestRoom = folder.Path() / LauncherGuestRoomFile;
        MCTwoGames::PlayTo("the guest's room",
                           [&guestRoom, &ann] { return std::filesystem::exists(guestRoom) || ann.Ended(); });
        CHECK_EQ(WordsSaid(guestRoom), LauncherRoomLine(CoopSecondMission, size_t{1}, true));

        // The guest's LEAVE ends its game: its player leaves the session, this room going on.
        MCTwoGames::Say(folder.Path() / LauncherHostCheckedSignal, "1");
        MCTwoGames::PlayTo("the guest's leave",
                           [guest] { return MultiPlayer()->SessionManager->GetPlayer(guest) == nullptr; });
        CHECK(MCTestGuest::InRoom());
        CHECK(ann.Passed());
    }

    /// <summary>
    /// The planning test's guest: from its launcher into the host's room, seated, and once the host's planning is up,
    /// out of the game from its own (its launcher's game ends).
    /// </summary>
    void PlayLauncherCoopLeavingAsGuest(const std::filesystem::path& folder, std::string_view port)
    {
        JoinLauncherCoop(folder, port);
        MCTwoGames::PlayTo("the host's campaign", HoldsHostsCampaign);
        MCTwoGames::PlayTo("the briefing", [] { return MCCampaignMenu::Shown(); });
        MCTwoGames::PlayTo("the host's planning",
                           [&folder] { return std::filesystem::exists(folder / LauncherHostPlanningSignal); });
        CHECK(GameEndOn([] { KillTheGame(); }) == std::optional<int32_t>(0));
    }

    /// <summary>
    /// The planning test's host: from its launcher into its room, the guest seated in a new co-op campaign, BEGIN
    /// PLANNING; the guest's game ending in the planning leaves this game's planning going on, its game not ended.
    /// </summary>
    void PlayLauncherCoopLeavingAsHost(std::string_view port)
    {
        MCScratchFolder folder("mc_tests_coop", port);
        MCTestGuest::PeerProcess ann(CoopGuestName,
                                     {{std::string(CoopGuestFolderOption), MCFileSystem::ToUtf8(folder.Path())},
                                      {std::string(CoopPortOption), std::string(port)}});
        // Says this game's test is over when it ends, so a test that fails doesn't leave ANN's game waiting for it.
        struct MCHostEnd
        {
            std::filesystem::path Signal;
            ~MCHostEnd() { std::ofstream(Signal).put('1'); }
        } const ended{folder.Path() / CoopHostEndedSignal};
        const uint32_t guest = HostLauncherCoopToPlanning(folder.Path(), port, ann);
        MCTwoGames::PlayTo("the briefing", [] { return MCCampaignMenu::Shown(); });
        MCTwoGames::Say(folder.Path() / LauncherHostPlanningSignal, "1");
        MCTwoGames::PlayTo("the guest's leaving",
                           [guest] { return MultiPlayer()->SessionManager->GetPlayer(guest) == nullptr; });

        // The planning goes on: no game end past 1998's five seconds, the briefing still up, the campaign held.
        CHECK(!GameEndOn([] {}, LostPlayerWatch).has_value());
        CHECK(MCCampaignMenu::Shown());
        CHECK(MCCoopSession::Playing());
        CHECK(ann.Passed());
    }
}

/// <summary>
/// Port-only (Redux HD; the workspace's SPEC-coop.md, "Leaving"): a co-op campaign played from a launcher goes on
/// without a guest who leaves its planning, as a LAN one does (their seat waits in the save).
/// </summary>
TEST_CASE_ISOLATED("game: a launcher's co-op planning goes on when its guest's game ends there")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    if (const auto folder = MCTest::Option(CoopGuestFolderOption); folder.has_value())
    {
        const auto port = MCTest::Option(CoopPortOption);
        REQUIRE(port.has_value());
        PlayLauncherCoopLeavingAsGuest(MCFileSystem::FromUtf8(*folder), *port);
        return;
    }

    PlayLauncherCoopLeavingAsHost(CoopLauncherPlanningPort);
}

/// <summary>
/// Port-only (Redux HD; the workspace's SPEC-coop.md, "After the mission"): a co-op campaign played from a launcher (its
/// session the launcher's, which can't be left and hosted again): 1-1 ended as a win, the host's results offer NEXT
/// MISSION and neither game's close by themselves; NEXT MISSION takes both back to the co-op room in the same session,
/// as the same players, the campaign at 1-2 with each in their seat, the session taking joins again. The guest's LEAVE
/// there ends its game.
/// </summary>
TEST_CASE_ISOLATED(
    "game: a launcher's co-op host's NEXT MISSION takes both games back to the co-op room in the session")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    if (const auto folder = MCTest::Option(CoopGuestFolderOption); folder.has_value())
    {
        const auto port = MCTest::Option(CoopPortOption);
        REQUIRE(port.has_value());
        PlayLauncherCoopAsGuest(MCFileSystem::FromUtf8(*folder), *port, MCLauncherGuest::FollowsNextMission);
        return;
    }

    PlayLauncherCoopAsHost(CoopLauncherPort, MCLauncherGuest::FollowsNextMission);
}

/// <summary>
/// Port-only (Redux HD; the workspace's SPEC-coop.md, "After the mission"): a launcher's co-op guest's DONE on its
/// results ends its game, as a launcher's match's results do; its host's results stay up, and NEXT MISSION takes the host
/// alone back to the co-op room in the same session, the campaign at 1-2.
/// </summary>
TEST_CASE_ISOLATED("game: a launcher's co-op guest's DONE ends its game, its host's NEXT MISSION going on alone")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    if (const auto folder = MCTest::Option(CoopGuestFolderOption); folder.has_value())
    {
        const auto port = MCTest::Option(CoopPortOption);
        REQUIRE(port.has_value());
        REQUIRE(MCTest::Option(CoopGuestDoneOption).has_value());
        PlayLauncherCoopAsGuest(MCFileSystem::FromUtf8(*folder), *port, MCLauncherGuest::ChoosesDone);
        return;
    }

    PlayLauncherCoopAsHost(CoopLauncherDonePort, MCLauncherGuest::ChoosesDone);
}

/// <summary>
/// Port-only (Redux HD; the workspace's SPEC-coop.md, "Drift"): two games load 1-1 in co-op, and the host's game resends
/// the guest's 'Mech with a hit held for the next update: answering the guest's drift check's ask, and with every unit
/// to every guest, as the mission's end does. The hits go first, so the guest's game counts each once: its 'Mech as the
/// host's, its drift check asking for nothing (the 6 Dec review's c9-6, fixed with the sweep's finding 8).
/// </summary>
TEST_CASE_ISOLATED("game: two games in co-op, a unit resent with a hit held counts the hit once on the guest")
{
    PlayCoop(CoopResendPort, MCCoopPlay::Resend);
}

/// <summary>
/// Port-only (Redux HD; the workspace's SPEC-coop.md, "Who decides what"): two games load 1-1 in co-op, and two 'Mechs
/// lose their center torsos on the host's game: one disabled (its torso's first injury frames before), one blown apart
/// (the first injury and the loss in one hit). The guest's game takes each hit on its own and decides neither: the
/// disabled 'Mech stays disabled there (the co-op sweep's X3-3 blew it apart on the guest, the torso's first injury and
/// its loss landing in one frame), and the other is blown apart by the host's resend, its wreck's explosion played; the
/// two games alike, nothing asked.
/// </summary>
TEST_CASE_ISOLATED("game: two games in co-op, a 'Mech's lost center torso blows it apart or disables it as on the host")
{
    PlayCoop(CoopDestructionPort, MCCoopPlay::Destruction);
}

/// <summary>
/// Port-only (Redux HD; the workspace's SPEC-coop.md, "Drift"): two games load 1-1 in co-op, and the guest's game alone
/// loses its 'Mech's center torso (disabled there, its engine out and its pilot ejected) and hurts the host's first
/// 'Mech's pilot, as a hit counted twice would. Its drift check asks for both, once each: the host's resend brings its
/// 'Mech back as the host's has it (running, its pilot in it), which then walks off on its player's order, and gives the
/// pilot the host's wounds, which co-op's digest now covers (the 6 Dec review's c9-7).
/// </summary>
TEST_CASE_ISOLATED(
    "game: two games in co-op, a guest's unit disabled or hurt on its game alone comes back as the host's")
{
    PlayCoop(CoopRevivePort, MCCoopPlay::Revive);
}

/// <summary>
/// Port-only (Redux HD; the workspace's SPEC-coop.md, "Drift"): two games load 1-1 in co-op, and twice running the
/// guest's game takes the host's digest and a hit the host sent after it in one frame, as a guest running behind the
/// host does (the sweep of 42's s42-2: X3-3's guest asked for an enemy 'Mech under fire). Its 'Mech is past the
/// digest's state by its look, a moment later; it looks as the digest comes in, so it finds the 'Mech and asks for
/// nothing. Then twice more with a hit in the digest's own update, which comes to it after the digest: the host sends
/// the next hit with its next update and no sooner, so the 'Mech is as the digest says at the look (red before: the hit
/// went a tenth of a second after the digest, and the guest asked for a 'Mech it had right).
/// </summary>
TEST_CASE_ISOLATED(
    "game: two games in co-op, a guest taking the host's digest and the hits around it in one frame asks nothing")
{
    PlayCoop(CoopDigestHitPort, MCCoopPlay::DigestHit);
}

/// <summary>
/// Port-only (Redux HD; the workspace's SPEC-coop.md, "The script"): two games load 1-1 in co-op, and each player's
/// 'Mech captures one of the two buildings its script lets them take. An enemy up beside the guest's refuses it on both
/// games, the same one asleep doesn't, and both games then show each building taken: on the players' side, nothing left
/// to capture. So too a vehicle the guest takes. Red before: a guest's game was never told of a capture, its own or the
/// host's, so its pointer went on offering it and the host refused the order as if an enemy were too near. Then a 'Mech
/// left whole by its pilot: with what was taken, both games' SALVAGE lists alike (fork issue 9; red before, the guest's
/// was empty).
/// </summary>
TEST_CASE_ISOLATED("game: two games in co-op, what either player captures is captured on both")
{
    PlayCoop(CoopCapturePort, MCCoopPlay::Capture);
}

/// <summary>
/// Port-only (Redux HD; the workspace's SPEC-coop.md, "Drift"): the host's state of a shut-down unit, resent to a guest
/// whose unit is shut down too (as each resend and the mission's end send every unit), leaves it shut down: waking a
/// unit powers it up (MCMover::SetAwake), so only a change of the awake flag wakes it. The 6 Dec sweep's 5-5 ended with
/// its four ambushing mechs shut down on the host and running on the guests, started by the end's resend.
/// </summary>
TEST_CASE_ISOLATED("game: a co-op resend of a shut-down unit's own state leaves it shut down")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    REQUIRE(MCTestGame::StartMission(1));
    const std::shared_ptr<MCMover> mech = GetMoverFromPartId(MCMover::FirstPartId);
    REQUIRE(mech != nullptr);
    constexpr int32_t ShutDownStatus = 5;
    constexpr int32_t MostFrames = 150;
    mech->ShutDown();

    for (int32_t frame = 0; frame < MostFrames && mech->Status != ShutDownStatus; frame++)
    {
        MCTestGame::RunFrame(FixedFrameSeconds);
    }

    REQUIRE_EQ(mech->Status, ShutDownStatus);
    CHECK(MCCoopSetState(*mech, MCCoopStateOf(*mech, 0)));
    CHECK_EQ(mech->Status, ShutDownStatus);
    MCTestGame::RunFrame(FixedFrameSeconds);
    CHECK_EQ(mech->Status, ShutDownStatus);
    CHECK_EQ(MCCoopStateOf(*mech, 0).Status, MCCoopStatus::ShutDown);
}

/// <summary>
/// Port-only (Redux HD; the workspace's SPEC-coop.md, "Drift"): a resend that wakes a shut-down unit, the host's awake
/// and still shut down (its heat, say), only sets its awake flag: the unit stays shut down, as the host's is, rather than
/// being ordered to power up (MCMover::SetAwake) and shut down again by the next resend.
/// </summary>
TEST_CASE_ISOLATED("game: a co-op resend that wakes a shut-down unit leaves it shut down, awake")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    REQUIRE(MCTestGame::StartMission(1));
    const std::shared_ptr<MCMover> mech = GetMoverFromPartId(MCMover::FirstPartId);
    REQUIRE(mech != nullptr);
    constexpr int32_t ShutDownStatus = 5;
    constexpr int32_t MostFrames = 150;
    mech->ShutDown();

    for (int32_t frame = 0; frame < MostFrames && mech->Status != ShutDownStatus; frame++)
    {
        MCTestGame::RunFrame(FixedFrameSeconds);
    }

    REQUIRE_EQ(mech->Status, ShutDownStatus);
    MCCoopUnitState hosts = MCCoopStateOf(*mech, 0);
    hosts.Awake = 1;
    mech->SetAwake(0);
    CHECK(MCCoopSetState(*mech, hosts));
    CHECK(mech->GetAwake() != 0);

    for (int32_t frame = 0; frame < MostFrames; frame++)
    {
        MCTestGame::RunFrame(FixedFrameSeconds);
    }

    CHECK_EQ(mech->Status, ShutDownStatus);
}

/// <summary>
/// Port-only (Redux HD; the workspace's SPEC-coop.md, "The mission's start file"): a co-op start file has the mission's
/// inactive player-side parts as single player's force of one lance has them, the host's (commander 0) in its second
/// group: 2-1's Hunchback IIC, whose escort its script watches as that group's first unit (PLAYER_LANCE1; without it
/// co-op failed the objective at once), and 1-2's APC, each where the mission has it, inactive, a 'Mech's pilot the
/// mission's and not the players' yet, a vehicle's crew its profile's; 1-1 has none, so nothing.
/// </summary>
TEST_CASE_ISOLATED("game: a co-op start file has the mission's inactive player-side parts, the host's, inactive")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    REQUIRE(MCTestGame::StartLogistics());
    // Past a start file's own warriors and parts, as the players' would be.
    constexpr int32_t Warriors = 40;
    constexpr int32_t Parts = 30;
    constexpr uint32_t HostsControl = 2;
    const std::string written = GamePath(SaveTempPath, "coopheld", ".fit");

    struct MCHeldCase
    {
        std::string_view Mission;
        std::string_view Profile;
        uint32_t DataType;
        float X;
        float Y;
        std::string_view Pilot;
    };

    for (const MCHeldCase& held : {MCHeldCase{"mis0201", "PM203100", 1, -5000.0f, 700.0f, "PMW00071"},
                                   MCHeldCase{"mis0102", "PV20600", 2, 0.0f, 0.0f, "PCREWB"}})
    {
        MCTest::Scope entry(held.Mission);
        MCFitIniFile mission;
        REQUIRE_EQ(mission.Open(GamePath(MissionPath, held.Mission, ".fit")), NO_ERR);
        MCFitIniFile out;
        REQUIRE_EQ(out.Create(written), NO_ERR);
        const MCLogistics::MCHeldParts numbers =
            MCLogistics::WriteCoopHeldParts(mission, out, Warriors, Parts, HostsControl);
        out.Close();
        CHECK_EQ(numbers.Warriors, Warriors + 1);
        CHECK_EQ(numbers.Parts, Parts + 1);

        MCFitIniFile file;
        REQUIRE_EQ(file.Open(written), NO_ERR);
        REQUIRE_EQ(file.SeekBlock(std::format("Part{}", Parts + 1)), 0);
        CHECK_EQ(file.Read<std::string>("ObjectProfile").value_or(""), held.Profile);
        CHECK_EQ(file.Read<uint32_t>("ControlDataType").value_or(0), held.DataType);
        CHECK_EQ(file.Read<uint32_t>("ControlType").value_or(0), HostsControl);
        CHECK_EQ(file.Read<char>("CommanderId").value_or(-1), 0);
        CHECK_EQ(file.Read<int32_t>("Active").value_or(-1), 0);
        CHECK_EQ(file.Read<uint32_t>("Pilot").value_or(0), static_cast<uint32_t>(Warriors + 1));

        if (held.DataType == 1)
        {
            CHECK_EQ(file.Read<float>("PositionX").value_or(0.0f), held.X);
            CHECK_EQ(file.Read<float>("PositionY").value_or(0.0f), held.Y);
        }

        REQUIRE_EQ(file.SeekBlock(std::format("Warrior{}", Warriors + 1)), 0);
        CHECK_EQ(file.Read<std::string>("Profile").value_or(""), held.Pilot);
        CHECK(!file.Read<std::string>("Brain").value_or("").empty());
        CHECK_EQ(file.Read<bool>("NotMineYet").value_or(false), held.DataType == 1);
        REQUIRE_EQ(file.SeekBlock("Commander0Group:1"), 0);
        std::array<int32_t, MCMoverGroup::MaxMovers> mates{};
        REQUIRE(file.ReadArray<int32_t>("Mates", mates).has_value());
        CHECK_EQ(mates[0], Parts + 1);
        CHECK_EQ(mates[1], 0);
    }

    // After a host with units in two lances: its third group.
    {
        constexpr int32_t AfterTwoLances = 2;
        MCFitIniFile mission;
        REQUIRE_EQ(mission.Open(GamePath(MissionPath, "mis0201", ".fit")), NO_ERR);
        MCFitIniFile out;
        REQUIRE_EQ(out.Create(written), NO_ERR);
        MCLogistics::WriteCoopHeldParts(mission, out, Warriors, Parts, HostsControl, AfterTwoLances);
        out.Close();
        MCFitIniFile file;
        REQUIRE_EQ(file.Open(written), NO_ERR);
        CHECK(file.SeekBlock("Commander0Group:1") != 0);
        CHECK_EQ(file.SeekBlock("Commander0Group:2"), 0);
    }

    MCFitIniFile mission;
    REQUIRE_EQ(mission.Open(GamePath(MissionPath, CoopMission, ".fit")), NO_ERR);
    MCFitIniFile out;
    REQUIRE_EQ(out.Create(written), NO_ERR);
    const MCLogistics::MCHeldParts none = MCLogistics::WriteCoopHeldParts(mission, out, Warriors, Parts, HostsControl);
    out.Close();
    CHECK_EQ(none.Warriors, Warriors);
    CHECK_EQ(none.Parts, Parts);
}

/// <summary>
/// Port-only (Redux HD; the workspace's SPEC-coop.md, "The mission's start file"): a held part's object is its profile's,
/// as single player's force has it, whatever the mission says: fan missions (X-Ray's) give a held truck a Commando's
/// (red before: the start file gave it that, and each game stopped loading the mission: "Bad Profile File").
/// </summary>
TEST_CASE_ISOLATED("game: a co-op start file gives the mission's inactive parts their profiles' objects")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    REQUIRE(MCTestGame::StartLogistics());
    constexpr uint32_t WrongObject = 44;
    const std::string wrong = GamePath(SaveTempPath, "coopwrong", ".fit");
    const std::string written = GamePath(SaveTempPath, "coopheldwrong", ".fit");
    std::string text =
        "FITini\r\n[Parts]\r\nul NumParts = 1\r\n[Part1]\r\nul ObjectNumber = 44\r\nst ObjectProfile = \"PV20600\"\r\n"
        "ul Pilot = 1\r\nc TeamId = 0\r\nl Active = 0\r\nf PositionX = 10.0\r\nf PositionY = 20.0\r\n"
        "f Rotation = 0.0\r\nFITend\r\n";
    MCFile made;
    REQUIRE_EQ(made.Create(wrong), NO_ERR);
    REQUIRE_EQ(made.Write(std::span(reinterpret_cast<const uint8_t*>(text.data()), text.size())),
               static_cast<int32_t>(text.size()));
    made.Close();
    MCFitIniFile mission;
    REQUIRE_EQ(mission.Open(wrong), NO_ERR);
    MCFitIniFile out;
    REQUIRE_EQ(out.Create(written), NO_ERR);
    MCLogistics::WriteCoopHeldParts(mission, out, 0, 0, 2);
    out.Close();

    MCFitIniFile file;
    REQUIRE_EQ(file.Open(written), NO_ERR);
    REQUIRE_EQ(file.SeekBlock("Part1"), 0);
    MCFitIniFile vehicle;
    REQUIRE_EQ(vehicle.Open(GamePath(ProfilePath, "PV20600", ".fit")), NO_ERR);
    REQUIRE_EQ(vehicle.SeekBlock("General"), 0);
    const uint32_t chassis = vehicle.Read<uint32_t>("Chassis").value_or(WrongObject);
    REQUIRE(chassis != WrongObject);
    CHECK_EQ(file.Read<uint32_t>("ObjectNumber").value_or(0), chassis);
}

/// <summary>
/// Port-only (Redux HD; the workspace's SPEC-coop.md, "The mission's start file"): a held vehicle's crew has up to eight
/// letters, as single player's reads it (red before: seven; LosTech's trucks, whose crews are PCREW206 and the like, went
/// into co-op's battles without one).
/// </summary>
TEST_CASE_ISOLATED("game: a co-op start file keeps a held vehicle's crew of eight letters")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    REQUIRE(MCTestGame::StartLogistics());
    constexpr std::string_view Crew = "PCREWEIG";
    // The test's own files, in its user folder, taken away after.
    const std::string vehicle = GamePath(ProfilePath, "PVCREWED", ".fit");
    const std::string crew = GamePath(WarriorPath, Crew, ".fit");
    const std::string mission = GamePath(SaveTempPath, "coopcrewed", ".fit");
    const std::string written = GamePath(SaveTempPath, "coopheldcrewed", ".fit");
    const auto make = [](const std::string& path, std::string_view lines)
    {
        const std::string text = std::format("FITini\r\n{}FITend\r\n", lines);
        MCFile file;
        REQUIRE_EQ(file.Create(path), NO_ERR);
        REQUIRE_EQ(file.Write(std::span(reinterpret_cast<const uint8_t*>(text.data()), text.size())),
                   static_cast<int32_t>(text.size()));
        file.Close();
    };

    make(vehicle, std::format("[General]\r\nul Chassis = 206\r\nst Crew = \"{}\"\r\n", Crew));
    make(crew, "[General]\r\nst Brain = \"pbrain\"\r\n");
    make(mission,
         "[Parts]\r\nul NumParts = 1\r\n[Part1]\r\nul ObjectNumber = 206\r\nst ObjectProfile = \"PVCREWED\"\r\n"
         "ul Pilot = 1\r\nc TeamId = 0\r\nl Active = 0\r\nf PositionX = 10.0\r\nf PositionY = 20.0\r\n"
         "f Rotation = 0.0\r\n");
    MCFitIniFile in;
    REQUIRE_EQ(in.Open(mission), NO_ERR);
    MCFitIniFile out;
    REQUIRE_EQ(out.Create(written), NO_ERR);
    MCLogistics::WriteCoopHeldParts(in, out, 0, 0, 2);
    out.Close();
    in.Close();

    MCFileSystem::RemoveFile(vehicle);
    MCFileSystem::RemoveFile(crew);

    MCFitIniFile file;
    REQUIRE_EQ(file.Open(written), NO_ERR);
    REQUIRE_EQ(file.SeekBlock("Warrior1"), 0);
    CHECK_EQ(file.Read<std::string>("Profile").value_or(""), std::string(Crew));
    CHECK_EQ(file.Read<std::string>("Brain").value_or(""), std::string("pbrain"));
}

/// <summary>
/// Port-only (Redux HD; the workspace's SPEC-coop.md, "The mission's start file", and its "Same battle" notes): a co-op
/// start file holds 3-5's two Pegasus and Mine Layer (its parts 36 to 38, in that order) as single player's Raven system
/// does: the last first, at the first's place, so the Mine Layer stands where the mission puts the first Pegasus, its
/// unit numbered first, and that Pegasus where the Mine Layer is; each with its own crew (red before: the mission's
/// order and places, the Mine Layer last; single player's battle then parted from the host's at frame 0).
/// </summary>
TEST_CASE_ISOLATED("game: a co-op start file holds 3-5's vehicles as single player does, the Mine Layer first")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    REQUIRE(MCTestGame::StartLogistics());
    constexpr int32_t Warriors = 40;
    constexpr int32_t Parts = 30;
    constexpr uint32_t HostsControl = 2;
    const std::string written = GamePath(SaveTempPath, "coopheld35", ".fit");

    struct MCHeldVehicle
    {
        std::string_view Profile;
        float X;
        float Y;
    };

    // Single player's, as its trace has them at frame 0: unit 524 the Mine Layer, 525 and 526 the Pegasus.
    constexpr std::array<MCHeldVehicle, 3> SinglePlayers{
        {{"PV22900", -187.0f, -2233.0f}, {"PV21800", -187.0f, -2333.0f}, {"PV21800", -187.0f, -2433.0f}}};
    MCFitIniFile mission;
    REQUIRE_EQ(mission.Open(GamePath(MissionPath, "mis0305", ".fit")), NO_ERR);
    MCFitIniFile out;
    REQUIRE_EQ(out.Create(written), NO_ERR);
    const MCLogistics::MCHeldParts numbers =
        MCLogistics::WriteCoopHeldParts(mission, out, Warriors, Parts, HostsControl);
    out.Close();
    CHECK_EQ(numbers.Warriors, Warriors + static_cast<int32_t>(SinglePlayers.size()));
    CHECK_EQ(numbers.Parts, Parts + static_cast<int32_t>(SinglePlayers.size()));

    MCFitIniFile file;
    REQUIRE_EQ(file.Open(written), NO_ERR);

    for (size_t held = 0; held < SinglePlayers.size(); held++)
    {
        MCTest::Scope entry(std::format("held part {}", held));
        const int32_t number = Parts + 1 + static_cast<int32_t>(held);
        REQUIRE_EQ(file.SeekBlock(std::format("Part{}", number)), 0);
        const std::string profile = file.Read<std::string>("ObjectProfile").value_or("");
        CHECK_EQ(profile, SinglePlayers[held].Profile);
        CHECK_EQ(file.Read<float>("PositionX").value_or(0.0f), SinglePlayers[held].X);
        CHECK_EQ(file.Read<float>("PositionY").value_or(0.0f), SinglePlayers[held].Y);
        CHECK_EQ(file.Read<int32_t>("Active").value_or(-1), 0);
        const uint32_t pilot = file.Read<uint32_t>("Pilot").value_or(0);
        CHECK_EQ(pilot, static_cast<uint32_t>(Warriors + 1 + static_cast<int32_t>(held)));

        // Its crew its own profile's.
        MCFitIniFile vehicle;
        REQUIRE_EQ(vehicle.Open(GamePath(ProfilePath, profile, ".fit")), NO_ERR);
        REQUIRE_EQ(vehicle.SeekBlock("General"), 0);
        const std::string crew = vehicle.Read<std::string>("Crew").value_or("?");
        REQUIRE_EQ(file.SeekBlock(std::format("Warrior{}", pilot)), 0);
        CHECK(MCPort::StrICmp(file.Read<std::string>("Profile").value_or(""), crew) == 0);
    }

    REQUIRE_EQ(file.SeekBlock("Commander0Group:1"), 0);
    std::array<int32_t, MCMoverGroup::MaxMovers> mates{};
    REQUIRE(file.ReadArray<int32_t>("Mates", mates).has_value());
    CHECK_EQ(mates[0], Parts + 1);
    CHECK_EQ(mates[2], Parts + 3);
    CHECK_EQ(mates[3], 0);
}

/// <summary>
/// Port-only (Redux HD; the workspace's SPEC-coop.md, "The mission's start file", and its "Same battle" notes): a co-op
/// start file numbers the players' pilots as single player's numbers its force's, by the drop's slots (each lance's in
/// turn, each of its slots in turn) whatever the roster's order, so the host's units think on the frames single
/// player's do: each pilot's first runs are spread by its number (MCMechWarrior's). The starting lance's 'Mechs drop in
/// the roster's reverse order.
/// </summary>
TEST_CASE_ISOLATED("game: a co-op start file numbers the players' pilots by the drop's slots, as single player's")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    REQUIRE(MCTestGame::StartLogistics());
    MCTwoGames::PlayTo("the main menu", [] { return !MCScreenChange::Running(); }, FixedFrame);
    NewCampaign();
    // The briefing: the force holds the campaign's starting lance, each 'Mech's MechWarrior aboard.
    MCTwoGames::PlayTo("the briefing", [] { return MCCampaignMenu::Shown(); }, FixedFrame);
    MCLogistics& logistics = *GlobalLog();
    // Past a start file's own warriors and parts, as the players' are.
    constexpr int32_t Warriors = 40;
    constexpr int32_t Parts = 30;
    const auto host = std::make_shared<MCMultiPlayer>();
    host->IsServer = true;
    host->CheckInId = 0;
    MCGameContext::Current().SetMultiPlayer(host);
    // A host's list of the other players' pilots, as its match's logistics make it: none sent yet.
    logistics.MpWarriorList = std::make_unique<MCLogWarriorList>();

    for (auto& lance : logistics.DeploySlots)
    {
        lance.fill({.Unit = -1, .Vehicle = -1});
    }

    const auto emptyDropSlots = [&logistics]
    {
        for (auto& lance : logistics.DropSlots)
        {
            for (MCDropSlot& slot : lance)
            {
                slot.Part.reset();
            }
        }
    };

    emptyDropSlots();

    // The first lance's slots take the force's 'Mechs last first; each slot's pilot, and the roster's order of them.
    const auto dropped =
        std::min(logistics.ForceMechList->GetMechCount(), static_cast<int32_t>(MCLogistics::LanceSlots));
    REQUIRE(dropped >= 2);
    std::vector<std::string> pilots;
    std::vector<std::string> fileNames;
    std::vector<int32_t> rosterPlaces;

    for (int32_t slot = 0; slot < dropped; slot++)
    {
        const int32_t unit = dropped - 1 - slot;
        logistics.DeploySlots[0][static_cast<size_t>(slot)] = {.Unit = unit, .Vehicle = -1};
        const int32_t pilot = logistics.ForceMechList->GetMechPilotIndex(unit);
        std::shared_ptr<MCLogWarrior> warrior;
        REQUIRE_EQ(logistics.AssignedWarriorList->GetWarriorInfo(pilot, warrior), 0);
        pilots.push_back(warrior->Callsign);
        fileNames.push_back(warrior->FileName);
        rosterPlaces.push_back(pilot);
    }

    // The slots' order isn't the roster's, or the check below shows nothing.
    REQUIRE(!std::ranges::is_sorted(rosterPlaces));

    const MCLogistics::MCCoopForce force = logistics.CoopForceText(Warriors, Parts);
    CHECK_EQ(force.Warriors, Warriors + dropped);
    CHECK_EQ(force.Parts, Parts + dropped);
    const std::string written = GamePath(SaveTempPath, "coopforce", ".fit");
    MCFitIniFile out;
    REQUIRE_EQ(out.Create(written), NO_ERR);
    REQUIRE(out.WriteText(force.Text) > 0);
    out.Close();

    MCFitIniFile file;
    REQUIRE_EQ(file.Open(written), NO_ERR);

    for (int32_t slot = 0; slot < dropped; slot++)
    {
        MCTest::Scope entry(std::format("slot {}", slot));
        REQUIRE_EQ(file.SeekBlock(std::format("Part{}", Parts + 1 + slot)), 0);
        CHECK_EQ(file.Read<uint32_t>("Pilot").value_or(0), static_cast<uint32_t>(Warriors + 1 + slot));
        REQUIRE_EQ(file.SeekBlock(std::format("Warrior{}", Warriors + 1 + slot)), 0);
        // The pilot's own profile, written for its part (CoopForceText).
        const std::string profile = file.Read<std::string>("Profile").value_or("");
        CHECK_EQ(profile, std::format("warr{:04}", Parts + 1 + slot));
        MCFitIniFile pilot;
        REQUIRE_EQ(pilot.Open(GamePath(SaveTempPath, profile, ".fit")), NO_ERR);
        REQUIRE_EQ(pilot.SeekBlock("General"), 0);
        CHECK_EQ(pilot.Read<std::string>("Callsign").value_or(""), pilots[static_cast<size_t>(slot)]);
    }

    // The host's units in one lance, then its last in the third too: a group each, which the mission's held parts' follow.
    CHECK_EQ(force.HostGroups, 1);
    std::swap(logistics.DeploySlots[0][static_cast<size_t>(dropped - 1)], logistics.DeploySlots[2][0]);
    emptyDropSlots();
    const MCLogistics::MCCoopForce apart = logistics.CoopForceText(Warriors, Parts);
    CHECK_EQ(apart.Parts, force.Parts);
    CHECK_EQ(apart.HostGroups, 2);
    CHECK(apart.Text.contains("[Commander0Group:1]"));
    CHECK(!apart.Text.contains("[Commander0Group:2]"));

    // Each MechWarrior keeps its own file's name (the next mission's start writes its profile again).
    for (int32_t slot = 0; slot < dropped; slot++)
    {
        std::shared_ptr<MCLogWarrior> warrior;
        REQUIRE_EQ(logistics.AssignedWarriorList->GetWarriorInfo(rosterPlaces[static_cast<size_t>(slot)], warrior), 0);
        CHECK_EQ(warrior->FileName, fileNames[static_cast<size_t>(slot)]);
    }

    logistics.MpWarriorList.reset();
    MCGameContext::Current().SetMultiPlayer(nullptr);
}

/// <summary>
/// The co-op 1-1 tests' reference: single player's campaign, new, plays its first mission with its starting lance (the
/// 'Mechs the co-op players field between them) on the scripted orders (the players' 'Mechs all fire at the enemy unit
/// nearest their lead, then at the objectives' buildings in turn, ordered again every 5 seconds), to its recorded end.
/// </summary>
TEST_CASE_ISOLATED("game: single player plays 1-1 with its starting lance on the scripted orders, as recorded")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    REQUIRE(MCTestGame::StartLogistics());
    // Fixed frames all the way, and the same dice at the mission's start: the paced frames of the two-game tests follow
    // the wall clock, and with them the mission started a fraction of a frame apart from run to run, its orders and
    // moves drifting from there (won at 722-799 s, lost or unfinished now and then, under the suite's load).
    MCTwoGames::PlayTo("the main menu", [] { return !MCScreenChange::Running(); }, FixedFrame);
    NewCampaign();
    IntoTheMission(StartingLance, {}, FixedFrame);
    MCPort::SeedRand(MissionDice);
    const MCScriptedRun run = PlayScripted(FixedFrameUndrawn);

    for (const MCObjectiveStep& step : run.Steps)
    {
        std::cout << std::format("  objective {}: {}\n", step.Objective, step.Status);
    }

    CHECK(AsSinglePlayer(run));
}

namespace
{
    /// <summary>
    /// The co-op sweep's options (SPEC-coop.md, "Done means": a sweep outside the suite): the mission it plays (its file's
    /// name, as "mis0101" or "mcx0302"); what it plays (SweepPlayNames); the folder single player's reference and each
    /// run's outcome go in; the host's port; the mission seconds each run plays at most; the players in co-op.
    /// </summary>
    constexpr std::string_view SweepOption = "coop-sweep";
    constexpr std::string_view SweepPlayOption = "coop-sweep-play";
    constexpr std::string_view SweepOutOption = "coop-sweep-out";
    constexpr std::string_view SweepPortOption = "coop-sweep-port";
    constexpr std::string_view SweepSecondsOption = "coop-sweep-seconds";
    constexpr std::string_view SweepPlayersOption = "coop-sweep-players";
    /// <summary>The co-op games' pace (SweepSpeed unless given): the mission's whole seconds in one of the clock's.</summary>
    constexpr std::string_view SweepSpeedOption = "coop-sweep-speed";
    /// <summary>
    /// The lossy play's lost messages, in percent of each game's (MakeLossy's one in ten unless given): the sweep's
    /// finding 11 against a real link's few percent.
    /// </summary>
    constexpr std::string_view SweepLossOption = "coop-sweep-loss";
    /// <summary>
    /// What the orders aim at before anything else (SweepAimTrain), on every game; without it, the orders' own aims
    /// (OrderSweep).
    /// </summary>
    constexpr std::string_view SweepAimOption = "coop-sweep-aim";
    /// <summary>
    /// The aim at the mission's train: a car behind its front one once the train is near, until a car is destroyed
    /// (TrainAimed), so a test sees the train shot off its rails and split as soon as the force reaches it, whatever the
    /// battle around it does.
    /// </summary>
    constexpr std::string_view SweepAimTrain = "train";
    /// <summary>
    /// The package whose campaign the mission is of ("dh42"), in the game folder: a fan campaign's sweep,
    /// its data laid as a co-op host lays them. Its guests' games aren't told: the room's packet has them lay it.
    /// </summary>
    constexpr std::string_view SweepPackageOption = "coop-sweep-package";
    /// <summary>
    /// The mission's seconds a run's trace (MCSweepTrace) notes every unit in every frame, as "from-to"; else once a
    /// second.
    /// </summary>
    constexpr std::string_view SweepDetailOption = "coop-sweep-detail";
    /// <summary>
    /// The split play's frames between an order to its second lance (a guest's in co-op) and the frame it's taken in,
    /// as a co-op host takes a guest's at the end of a frame; none unless given.
    /// </summary>
    constexpr std::string_view SweepLagOption = "coop-sweep-lag";
    /// <summary>
    /// A file of the orders a co-op host took from its guest, a line each, "&lt;second lance's part&gt; &lt;time taken&gt;
    /// &lt;order's code&gt; &lt;its target's unit, -1 for none&gt;": the split play takes each of its second lance's
    /// orders when that co-op host took the same one, stamped then, as a host stamps a guest's (MCTacticalOrder::Unpack).
    /// </summary>
    constexpr std::string_view SweepLagFromOption = "coop-sweep-lag-from";
    /// <summary>A guest's role: the folder the games share and its seat (1 or 2).</summary>
    constexpr std::string_view SweepGuestOption = "coop-sweep-guest";
    constexpr std::string_view SweepSeatOption = "coop-sweep-seat";
    constexpr std::string_view SweepDefaultPort = "29063";
    /// <summary>A sweep run's result when its game's session ended under it, the mission gone (no mission's result).</summary>
    constexpr uint32_t SweepSessionLost = 99;
    constexpr int32_t SweepDefaultSeconds = 1500;
    /// <summary>The sweep's tool, a test of its own that a test may run in a process of its own.</summary>
    constexpr std::string_view SweepTestName =
        "tool: --coop-sweep plays a campaign mission in single player and in co-op on the same orders";
    /// <summary>
    /// The shutdowns test's run: 5-1's single-player reference (the 6 Dec sweep's: its force, and its end at the cap: no
    /// objective done yet), its host's port and the mission seconds it plays, past the first two digests after its
    /// brains' shutdowns (at 7 s; the guest asked at 10.7 s when they went only by asking).
    /// </summary>
    constexpr std::string_view ShutdownsMission = "mis0501";
    constexpr std::string_view ShutdownsReference =
        "mission mis0501\nplay sp\nweight 500\nslots 12\nsteps -\nresult 0\n"
        "unit\tM\tATLAS\tHAWK\t100\t-\nunit\tM\tATLAS\tBEAST\t100\t-\n"
        "unit\tM\tATLAS\tHUNTER\t100\t-\nunit\tM\tATLAS\tLYNX\t100\t-\n";
    constexpr std::string_view ShutdownsPort = "29064";
    constexpr std::string_view ShutdownsSeconds = "20";
    /// <summary>The most a guest's game runs: past a capped mission's play at the sweep's pace, with its loads.</summary>
    constexpr std::chrono::seconds SweepPeerLife{3600};
    /// <summary>The co-op games' pace: the mission's seconds in one of the clock's.</summary>
    constexpr float SweepSpeed = 4.0f;
    /// <summary>This run's pace (<see cref="SweepSpeedOption"/>).</summary>
    float SweepPace = SweepSpeed;
    /// <summary>
    /// Whether the mission is played at that pace too, as the lossy play's is: a lost message is sent again by the wall's
    /// clock, and games twenty times as fast as it gave each other up over messages a real game has long had.
    /// </summary>
    bool SweepKeepsPace = false;
    /// <summary>This run's lost messages in the lossy play, in percent (<see cref="SweepLossOption"/>).</summary>
    int32_t SweepLostPercent = LossyLostPercent;
    /// <summary>Whether this run's orders aim at the train first (<see cref="SweepAimOption"/>).</summary>
    bool SweepAimsAtTrain = false;
    /// <summary>Whether this run's players' units are mended every frame (<see cref="SweepMendedOption"/>).</summary>
    bool SweepMends = false;
    /// <summary>This run's lag of its second lance's orders (<see cref="SweepLagOption"/>), in frames.</summary>
    int32_t SweepLagFrames = 0;

    /// <summary>
    /// An order held for the split's second lance until its frame (SweepLagFrames) or time (<see
    /// cref="SweepLagFromOption"/>'s).
    /// </summary>
    struct MCLaggedOrder
    {
        int32_t Due = 0;
        std::optional<float> DueTime;
        int32_t PartId = 0;
        MCTacticalOrder Order;
    };

    /// <summary>The orders held, in the order given.</summary>
    std::vector<MCLaggedOrder> SweepLagged;

    /// <summary>An order a co-op host took from its guest (<see cref="SweepLagFromOption"/>'s line).</summary>
    struct MCTakenOrder
    {
        float Time = 0.0f;
        int32_t Code = 0;
        int32_t Aim = -1;
    };

    /// <summary>Each second-lance part's orders taken in co-op, in turn (<see cref="SweepLagFromOption"/>).</summary>
    std::map<int32_t, std::vector<MCTakenOrder>> SweepTaken;
    /// <summary>How many of each part's <see cref="SweepTaken"/> are behind it.</summary>
    std::map<int32_t, size_t> SweepTakenNext;

    /// <summary>Reads <see cref="SweepLagFromOption"/>'s file into <see cref="SweepTaken"/>.</summary>
    void ReadTakenOrders(const std::filesystem::path& path)
    {
        std::ifstream file(path);
        REQUIRE(file.is_open());
        int32_t partId = 0;
        MCTakenOrder taken;

        while (file >> partId >> taken.Time >> taken.Code >> taken.Aim)
        {
            SweepTaken[partId].push_back(taken);
        }

        REQUIRE(!SweepTaken.empty());
    }

    /// <summary>
    /// Whether <paramref name="partId"/> is of single player's second lance, its player's second group's (a group's
    /// parts numbered in a run of MCMoverGroup::MaxMovers): the units co-op deals a guest, in the split play.
    /// </summary>
    bool InSecondLance(int32_t partId)
    {
        constexpr int32_t First = MCMover::FirstPartId + MCMoverGroup::MaxMovers;
        return First <= partId && partId < First + MCMoverGroup::MaxMovers;
    }

    int32_t SweepUnitId(const MCGameObject& object);

    /// <summary>
    /// Holds <paramref name="order"/> for <paramref name="partId"/> of the second lance: SweepLagFrames' frames, else
    /// until the co-op host took the same one (the part's next taken with its code and target; never when none).
    /// </summary>
    void HoldOrder(int32_t partId, const MCTacticalOrder& order)
    {
        if (SweepTaken.empty())
        {
            SweepLagged.push_back({.Due = Turn + SweepLagFrames, .PartId = partId, .Order = order});
            return;
        }

        const std::shared_ptr<MCGameObject> aim = order.Target.lock();
        const int32_t aimId = aim != nullptr ? SweepUnitId(*aim) : -1;
        const std::vector<MCTakenOrder>& taken = SweepTaken[partId];
        size_t& next = SweepTakenNext[partId];
        const auto same = std::ranges::find_if(
            taken.begin() + static_cast<std::ptrdiff_t>(next), taken.end(), [&](const MCTakenOrder& each)
            { return each.Code == static_cast<int32_t>(order.Code) && each.Aim == aimId; });

        if (same == taken.end())
        {
            std::cout << std::format("  {:.4f} s: part {}'s order {} on {} never taken in co-op\n", ScenarioTime,
                                     partId, static_cast<int32_t>(order.Code), aimId);
            return;
        }

        next = static_cast<size_t>(same - taken.begin()) + 1;
        SweepLagged.push_back({.DueTime = same->Time, .PartId = partId, .Order = order});
    }

    /// <summary>
    /// The held orders whose frame or time has come, each to its unit (one disabled since takes none); one held to a
    /// time stamped then, as a co-op host stamps a guest's.
    /// </summary>
    void TakeLaggedOrders()
    {
        std::erase_if(SweepLagged,
                      [](MCLaggedOrder& lagged)
                      {
                          // Within half a frame of the time taken.
                          const float slack = FrameLength / 2.0f;

                          if (lagged.DueTime.has_value() ? ScenarioTime < *lagged.DueTime - slack : Turn < lagged.Due)
                          {
                              return false;
                          }

                          if (lagged.DueTime.has_value())
                          {
                              lagged.Order.Time = ScenarioTime;
                          }

                          if (const std::shared_ptr<MCMover> mover = GetMoverFromPartId(lagged.PartId);
                              mover != nullptr && mover->IsDisabled() == 0)
                          {
                              mover->HandleTacticalOrder(lagged.Order, 1, 0);
                          }

                          return true;
                      });
    }

    /// <summary>The most units a run fields between its players, and the lightest 'Mech a unit's share counts on.</summary>
    constexpr size_t SweepMostUnits = 4;
    constexpr int32_t SweepLightestMech = 25;
    /// <summary>The points each player is given to buy the force with: past any force's price.</summary>
    constexpr int32_t SweepMoney = 50'000'000;
    /// <summary>
    /// Within this many meters of the players' lead, an enemy unit is fought before anything else; and the objectives'
    /// places count as reached.
    /// </summary>
    constexpr double SweepEngageMeters = 600.0;
    constexpr double SweepReachedMeters = 100.0;
    /// <summary>
    /// The orders give their aim up when the players' lead has kept within <c>SweepStuckMeters</c> of one place for
    /// <c>SweepStuckSeconds</c> (out of reach, out of sight, or a fight going nowhere), for SweepGiveUpSeconds.
    /// </summary>
    constexpr double SweepStuckMeters = 20.0;
    constexpr float SweepStuckSeconds = 60.0f;
    constexpr float SweepGiveUpSeconds = 600.0f;

    /// <summary>The aims the orders have given up, by key (an object's part, or PlaceKey's), until the mission's time.</summary>
    std::map<int32_t, float> SweepGaveUp;

    /// <summary>Whether the orders have given aim <paramref name="key"/> up for now.</summary>
    bool GivenUp(int32_t key)
    {
        const auto found = SweepGaveUp.find(key);
        return found != SweepGaveUp.end() && ScenarioTime < found->second;
    }

    /// <summary>The key of objective <paramref name="objective"/>'s place among the aims (below every part).</summary>
    int32_t PlaceKey(int32_t objective)
    {
        return -1 - objective;
    }

    /// <summary>The players' names in co-op, by seat.</summary>
    constexpr std::array<std::string_view, 3> SweepNames{"BOB", "ANN", "CAT"};
    /// <summary>The internet's update periods (MCMultiPlayer::InitUpdateFrequencies' off a LAN): the traffic run's.</summary>
    constexpr float InternetMoverSeconds = 0.33f;
    constexpr float InternetWorldStateSeconds = 0.75f;
    constexpr float InternetTurretSeconds = 1.0f;

    /// <summary>
    /// What a sweep run plays: single player's reference, co-op clean, with lost and late messages, or traffic; co-op
    /// clean with every unit the host's (Host: a guest in the game owning none, so the drop is single player's and no
    /// order goes through another game); or single player with the reference's force dropped as co-op deals it (Split:
    /// the guest's units in the second lance, at the mission's second zone or beside its first, as co-op drops a guest's).
    /// </summary>
    enum class MCSweepPlay
    {
        Single,
        Coop,
        Lossy,
        Traffic,
        Host,
        Split,
    };

    constexpr std::array<std::string_view, 6> SweepPlayNames{"sp", "coop", "lossy", "traffic", "host", "split"};

    MCSweepPlay SweepPlayNamed(std::string_view name)
    {
        const auto found = std::ranges::find(SweepPlayNames, name);
        REQUIRE(found != SweepPlayNames.end());
        return static_cast<MCSweepPlay>(found - SweepPlayNames.begin());
    }

    /// <summary>
    /// A unit the sweep fields: a 'Mech's chassis or a vehicle's name as the store shows it, and its MechWarrior; or a
    /// unit the mission makes single player take (a gift its purchase file requires), which co-op buys.
    /// </summary>
    struct MCSweepUnit
    {
        bool Vehicle = false;
        std::string Name;
        std::string Pilot;
        int32_t Tons = 0;
        bool Required = false;
        /// <summary>
        /// A 'Mech's MechWarrior's campaign state as single player's reference fielded it (its skills, experience and
        /// wounds), which co-op's game gives the MechWarrior it hires by that name: on this branch a co-op room's pilots
        /// are its store's, at their profiles' first skills, where the campaign's (the expansion's veterans) have more.
        /// None in a reference made before it was written.
        /// </summary>
        std::optional<MCDeployPilot> Campaign;
    };

    /// <summary>The chassis the sweep fields, heaviest first: the Inner Sphere's 'Mechs, then two light vehicles.</summary>
    struct MCSweepChassis
    {
        std::string_view Name;
        bool Vehicle = false;
    };

    constexpr std::array<MCSweepChassis, 12> SweepLadder{{{"ATLAS", false},
                                                          {"AWESOME", false},
                                                          {"JAGERMECH", false},
                                                          {"CATAPULT", false},
                                                          {"CENTURION", false},
                                                          {"HUNCHBACK", false},
                                                          {"HOLLANDER", false},
                                                          {"RAVEN", false},
                                                          {"FIRESTARTER", false},
                                                          {"COMMANDO", false},
                                                          {"PEGASUS", true},
                                                          {"SWIFTWIND", true}}};

    bool SameName(std::string_view a, std::string_view b)
    {
        return std::ranges::equal(
            a, b, [](char x, char y)
            { return std::toupper(static_cast<unsigned char>(x)) == std::toupper(static_cast<unsigned char>(y)); });
    }

    /// <summary>A store row's tons: the number its Weight stat starts with; none without one.</summary>
    std::optional<int32_t> GoodTons(const MCLogisticsTabs::MCGood& good)
    {
        if (good.Stats.empty())
        {
            return std::nullopt;
        }

        const std::string& text = good.Stats.front().Value;
        int32_t tons = 0;
        const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), tons);
        return error == std::errc() && end != text.data() ? std::optional(tons) : std::nullopt;
    }

    /// <summary>The store's row of <paramref name="kind"/> named <paramref name="name"/>; none when it has none.</summary>
    std::optional<size_t> StoreRow(MCCampaignScreen& screen, MCLogisticsTabs::MCKind kind, std::string_view name)
    {
        MCLogisticsTabs& tabs = screen.Logistics();
        screen.ChooseTab(MCCampaignScreen::MCTab::Purchasing);
        tabs.ChooseKind(kind);
        MCTestGame::RunFrame(FixedFrameSeconds);
        const std::vector<MCLogisticsTabs::MCGood>& goods = tabs.StoreGoods();
        const auto found = std::ranges::find_if(goods, [name](const MCLogisticsTabs::MCGood& good)
                                                { return SameName(good.Who, name) && !good.Off; });
        return found != goods.end() ? std::optional(static_cast<size_t>(found - goods.begin())) : std::nullopt;
    }

    /// <summary>
    /// The Inner Sphere's 'Mechs put in a store that sells no unit (Exodus's: its campaign is played with what it starts
    /// with), so the sweep has a force to buy, as a co-op room's store has them.
    /// </summary>
    void StockEmptyStore()
    {
        // Each chassis's A, J and W, lightest first: profiles PM10n100, 300 and 400.
        constexpr std::array<std::string_view, 9> Chassis{"PM100", "PM101", "PM102", "PM103", "PM104",
                                                          "PM105", "PM106", "PM107", "PM108"};
        MCLogistics& logistics = *GlobalLog();

        if (!logistics.PurMechList->Mechs.empty() || !logistics.PurVehicleList->Vehicles.empty())
        {
            return;
        }

        for (const std::string_view chassis : Chassis)
        {
            logistics.PurMechList->AddMech(std::format("{}100", chassis), 1, std::format("{}300", chassis), 1,
                                           std::format("{}400", chassis), 1);
        }
    }

    /// <summary>Prints the store's rows of <paramref name="kind"/>: what a sweep that found none of a name had.</summary>
    void PrintStore(MCCampaignScreen& screen, MCLogisticsTabs::MCKind kind)
    {
        screen.ChooseTab(MCCampaignScreen::MCTab::Purchasing);
        screen.Logistics().ChooseKind(kind);
        MCTestGame::RunFrame(FixedFrameSeconds);

        for (const MCLogisticsTabs::MCGood& good : screen.Logistics().StoreGoods())
        {
            std::cout << std::format("  the store has {} ({}){}\n", good.Who,
                                     good.Stats.empty() ? std::string() : good.Stats.front().Value,
                                     good.Off ? ", none left" : "");
        }
    }

    /// <summary>
    /// The MechWarriors the sweep could crew 'Mechs with: the store's for hire, and the company's own fit to fight, spare
    /// or in the force (a fan campaign may start with vehicles alone and none for hire).
    /// </summary>
    size_t MechWarriorsAtHand(MCCampaignScreen& screen)
    {
        screen.ChooseTab(MCCampaignScreen::MCTab::Purchasing);
        screen.Logistics().ChooseKind(MCLogisticsTabs::MCKind::MechWarriors);
        MCTestGame::RunFrame(FixedFrameSeconds);
        const auto fit = [](const std::shared_ptr<MCLogWarrior>& warrior)
        { return warrior->WarriorStatus != MCLogWarrior::StatusKilled && warrior->Health > 0; };
        const MCLogistics& logistics = *GlobalLog();
        return static_cast<size_t>(std::ranges::count_if(screen.Logistics().StoreGoods(),
                                                         [](const MCLogisticsTabs::MCGood& good)
                                                         { return good.CanBuy; }) +
                                   std::ranges::count_if(logistics.WarriorList->Warriors, fit) +
                                   std::ranges::count_if(logistics.AssignedWarriorList->Warriors, fit));
    }

    /// <summary>
    /// The sweep's force for a drop of <paramref name="weight"/> tons with <paramref name="slots"/> places: as many units
    /// as the weight gives a light 'Mech each (one at least, four at most), each the heaviest of the ladder whose store
    /// row weighs its share or less, vehicles where there aren't MechWarriors for as many 'Mechs, or as many 'Mechs as
    /// there are MechWarriors where the store sells no vehicle. Their MechWarriors are picked as they're bought.
    /// </summary>
    std::vector<MCSweepUnit> ChooseForce(MCCampaignScreen& screen, int32_t weight, size_t slots)
    {
        const size_t crews = MechWarriorsAtHand(screen);
        const size_t most =
            GlobalLog()->PurVehicleList->Vehicles.empty() ? std::min(SweepMostUnits, crews) : SweepMostUnits;
        const size_t units = std::clamp<size_t>(
            std::min({most, slots, static_cast<size_t>(std::max(weight, 0) / SweepLightestMech)}), 1, SweepMostUnits);
        const int32_t share = weight / static_cast<int32_t>(units);
        const bool crewed = crews >= units;

        for (const MCSweepChassis& chassis : SweepLadder)
        {
            if (!chassis.Vehicle && !crewed)
            {
                continue;
            }

            const MCLogisticsTabs::MCKind kind =
                chassis.Vehicle ? MCLogisticsTabs::MCKind::Vehicles : MCLogisticsTabs::MCKind::Mechs;
            const std::optional<size_t> row = StoreRow(screen, kind, chassis.Name);

            if (!row.has_value())
            {
                continue;
            }

            const std::optional<int32_t> tons = GoodTons(screen.Logistics().StoreGoods()[*row]);

            if (tons.has_value() && *tons <= share)
            {
                std::cout << std::format("  the force: {} of {} ({} tons each) for {} tons\n", units, chassis.Name,
                                         *tons, weight);
                return std::vector<MCSweepUnit>(
                    units, MCSweepUnit{.Vehicle = chassis.Vehicle, .Name = std::string(chassis.Name), .Tons = *tons});
            }
        }

        // A store with none of them (a fan campaign's the clans' own): the heaviest it has at a share or less, by name
        // among its equals so every run picks the same.
        std::optional<MCSweepUnit> heaviest;

        for (const MCLogisticsTabs::MCKind kind : {MCLogisticsTabs::MCKind::Mechs, MCLogisticsTabs::MCKind::Vehicles})
        {
            if (kind == MCLogisticsTabs::MCKind::Mechs && !crewed)
            {
                continue;
            }

            screen.ChooseTab(MCCampaignScreen::MCTab::Purchasing);
            screen.Logistics().ChooseKind(kind);
            MCTestGame::RunFrame(FixedFrameSeconds);

            for (const MCLogisticsTabs::MCGood& good : screen.Logistics().StoreGoods())
            {
                const std::optional<int32_t> tons = GoodTons(good);

                if (good.Off || !tons.has_value() || *tons > share ||
                    (heaviest.has_value() && std::tie(*tons, good.Who) <= std::tie(heaviest->Tons, heaviest->Name)))
                {
                    continue;
                }

                heaviest =
                    MCSweepUnit{.Vehicle = kind == MCLogisticsTabs::MCKind::Vehicles, .Name = good.Who, .Tons = *tons};
            }

            if (heaviest.has_value())
            {
                std::cout << std::format("  the force: {} of the store's {} ({} tons each) for {} tons\n", units,
                                         heaviest->Name, heaviest->Tons, weight);
                return std::vector<MCSweepUnit>(units, *heaviest);
            }
        }

        PrintStore(screen, MCLogisticsTabs::MCKind::Mechs);
        PrintStore(screen, MCLogisticsTabs::MCKind::Vehicles);
        FAIL(std::format("no unit in the store weighs {} tons or less", share));
        return {};
    }

    /// <summary>The newest of <paramref name="now"/> not in <paramref name="before"/>; null when none is new.</summary>
    template <typename T>
    std::shared_ptr<T> NewOne(const std::vector<std::shared_ptr<T>>& before, const std::vector<std::shared_ptr<T>>& now)
    {
        for (const std::shared_ptr<T>& one : now)
        {
            if (!std::ranges::contains(before, one))
            {
                return one;
            }
        }

        return nullptr;
    }

    /// <summary>PURCHASING's deal on the store's row <paramref name="row"/> of the kind chosen: bought.</summary>
    void BuyRow(MCCampaignScreen& screen, size_t row)
    {
        MCLogisticsTabs& tabs = screen.Logistics();
        tabs.Pick(MCLogisticsTabs::MCPlace::Store, row);
        tabs.PressDeal();
        REQUIRE(tabs.DealOpen());
        tabs.DealConfirm();
        MCTestGame::RunFrame(FixedFrameSeconds);
    }

    /// <summary>
    /// The company's MechWarrior for a 'Mech bought when none is for hire, the one named <paramref name="wanted"/> first
    /// (the reference's, so the split play crews each unit as co-op does): a spare fit to fight, else one taken out of a
    /// force 'Mech not among <paramref name="fielded"/> (a starting 'Mech left at base).
    /// </summary>
    std::shared_ptr<MCLogWarrior> SpareWarrior(std::span<const std::shared_ptr<MCLogPart>> fielded,
                                               std::string_view wanted)
    {
        MCLogistics& logistics = *GlobalLog();
        const std::vector<std::shared_ptr<MCLogWarrior>>& spares = logistics.WarriorList->Warriors;
        const auto fits = [wanted](const MCLogWarrior& warrior, bool named)
        { return !named || warrior.Callsign == wanted; };

        // The named one, then any.
        for (const bool named : {true, false})
        {
            if (named && wanted.empty())
            {
                continue;
            }

            if (const auto spare = std::ranges::find_if(spares,
                                                        [&](const std::shared_ptr<MCLogWarrior>& warrior)
                                                        {
                                                            return warrior->WarriorStatus !=
                                                                       MCLogWarrior::StatusKilled &&
                                                                   warrior->Health > 0 && fits(*warrior, named);
                                                        });
                spare != spares.end())
            {
                return *spare;
            }

            for (const std::shared_ptr<MCLogMech>& mech : std::vector(logistics.ForceMechList->Mechs))
            {
                std::shared_ptr<MCLogWarrior> aboard;

                if (mech->PilotIndex < 0 || std::ranges::contains(fielded, std::static_pointer_cast<MCLogPart>(mech)) ||
                    logistics.AssignedWarriorList->GetWarriorInfo(mech->PilotIndex, aboard) != 0 || aboard == nullptr ||
                    !fits(*aboard, named))
                {
                    continue;
                }

                if (std::shared_ptr<MCLogWarrior> pilot = MCMechBay::PilotOut(*mech); pilot != nullptr)
                {
                    logistics.NumberPilots();
                    return pilot;
                }
            }
        }

        return nullptr;
    }

    /// <summary>
    /// Buys <paramref name="units"/> at PURCHASING, each 'Mech with a MechWarrior (its Pilot's, else the store's first, whose
    /// name it's given), and puts them in the force, each 'Mech's MechWarrior aboard (MCMechBay's, as the 'MECH BAY's
    /// drags do): the units, in turn, to drop.
    /// </summary>
    std::vector<std::shared_ptr<MCLogPart>> FieldUnits(MCCampaignScreen& screen, std::span<MCSweepUnit> units)
    {
        MCLogistics& logistics = *GlobalLog();
        std::vector<std::shared_ptr<MCLogPart>> fielded;

        for (MCSweepUnit& unit : units)
        {
            MCTest::Scope scope(std::format("fielding {}", unit.Name));
            const MCLogisticsTabs::MCKind kind =
                unit.Vehicle ? MCLogisticsTabs::MCKind::Vehicles : MCLogisticsTabs::MCKind::Mechs;
            const std::optional<size_t> row = StoreRow(screen, kind, unit.Name);

            if (!row.has_value())
            {
                PrintStore(screen, kind);
            }

            REQUIRE(row.has_value());

            if (unit.Vehicle)
            {
                const std::vector<std::shared_ptr<MCLogVehicle>> before = logistics.VehicleList->Vehicles;
                BuyRow(screen, *row);
                const std::shared_ptr<MCLogVehicle> vehicle = NewOne(before, logistics.VehicleList->Vehicles);
                REQUIRE(vehicle != nullptr);
                screen.ChooseTab(MCCampaignScreen::MCTab::MechBay);
                MCTestGame::RunFrame(FixedFrameSeconds);
                REQUIRE(MCMechBay::JoinForce(*vehicle));
                fielded.push_back(vehicle);
                continue;
            }

            const std::vector<std::shared_ptr<MCLogMech>> before = logistics.MechList->Mechs;
            BuyRow(screen, *row);
            const std::shared_ptr<MCLogMech> mech = NewOne(before, logistics.MechList->Mechs);
            REQUIRE(mech != nullptr);

            std::optional<size_t> pilotRow;

            if (!unit.Pilot.empty())
            {
                pilotRow = StoreRow(screen, MCLogisticsTabs::MCKind::MechWarriors, unit.Pilot);

                if (!pilotRow.has_value())
                {
                    std::cout << std::format("  the store has no {}: its first MechWarrior instead\n", unit.Pilot);
                }
            }

            if (!pilotRow.has_value())
            {
                screen.ChooseTab(MCCampaignScreen::MCTab::Purchasing);
                screen.Logistics().ChooseKind(MCLogisticsTabs::MCKind::MechWarriors);
                MCTestGame::RunFrame(FixedFrameSeconds);
                const std::vector<MCLogisticsTabs::MCGood>& goods = screen.Logistics().StoreGoods();

                if (const auto first =
                        std::ranges::find_if(goods, [](const MCLogisticsTabs::MCGood& good) { return good.CanBuy; });
                    first != goods.end())
                {
                    pilotRow = static_cast<size_t>(first - goods.begin());
                }
            }

            std::shared_ptr<MCLogWarrior> warrior;

            if (pilotRow.has_value())
            {
                const std::vector<std::shared_ptr<MCLogWarrior>> hired = logistics.WarriorList->Warriors;
                BuyRow(screen, *pilotRow);
                warrior = NewOne(hired, logistics.WarriorList->Warriors);
            }
            else
            {
                // None for hire (a campaign's first missions): the company's own, as a player would crew it.
                warrior = SpareWarrior(fielded, unit.Pilot);
                std::cout << std::format("  none for hire: the company's {} aboard\n",
                                         warrior != nullptr ? warrior->Callsign : std::string("(none)"));
            }

            if (warrior == nullptr)
            {
                std::cout << MCTestGame::BooksOf(logistics);
            }

            REQUIRE(warrior != nullptr);
            unit.Pilot = warrior->Callsign;

            // The reference's MechWarrior's state, given to co-op's of the same name; else this one's, written for it.
            if (unit.Campaign.has_value())
            {
                GivePilotState(*warrior, *unit.Campaign);
            }
            else
            {
                unit.Campaign = PilotStateOf(*warrior);
            }

            screen.ChooseTab(MCCampaignScreen::MCTab::MechBay);
            MCTestGame::RunFrame(FixedFrameSeconds);
            REQUIRE(MCMechBay::JoinForce(*mech));
            logistics.NumberMechs();
            REQUIRE(MCMechBay::CanBoard(*mech));
            MCMechBay::Assign(*warrior);
            MCMechBay::Board(*warrior, *mech, mech->SlotIndex);
            logistics.NumberPilots();
            REQUIRE(mech->PilotIndex >= 0);
            fielded.push_back(mech);
        }

        MCTestGame::RunFrame(FixedFrameSeconds);
        return fielded;
    }

    /// <summary>
    /// Single player's units the mission requires (its purchase file's gifts, the APC from 1-3 on), joined to the force
    /// to be dropped with the rest: the units, and their lines for co-op to buy.
    /// </summary>
    std::pair<std::vector<std::shared_ptr<MCLogPart>>, std::vector<MCSweepUnit>> RequiredUnits()
    {
        MCLogistics& logistics = *GlobalLog();
        std::vector<std::shared_ptr<MCLogPart>> parts;

        for (const std::shared_ptr<MCLogVehicle>& vehicle : std::vector(logistics.VehicleList->Vehicles))
        {
            if (vehicle->Required)
            {
                REQUIRE(MCMechBay::JoinForce(*vehicle));
            }
        }

        for (const std::shared_ptr<MCLogVehicle>& vehicle : logistics.ForceVehicleList->Vehicles)
        {
            if (vehicle->Required)
            {
                parts.push_back(vehicle);
            }
        }

        // A required 'Mech would want a MechWarrior aboard: none of the campaigns' missions gives one.
        for (const auto* list : {&logistics.MechList->Mechs, &logistics.ForceMechList->Mechs})
        {
            for (const std::shared_ptr<MCLogMech>& mech : *list)
            {
                CHECK(!mech->Required);
            }
        }

        std::vector<MCSweepUnit> lines;

        for (const std::shared_ptr<MCLogPart>& part : parts)
        {
            std::cout << std::format("  the mission requires {} ({:.0f} tons)\n", part->FileName, part->CurTonnage);
            lines.push_back(MCSweepUnit{.Vehicle = true,
                                        .Name = part->FileName,
                                        .Tons = static_cast<int32_t>(std::lround(part->CurTonnage)),
                                        .Required = true});
        }

        return {parts, lines};
    }

    /// <summary>The drop's places open to this player.</summary>
    size_t OpenSlots()
    {
        size_t open = 0;

        for (size_t slot = 0; slot < MCDeploy::Slots; slot++)
        {
            open += MCDeploy::Open(slot) ? 1 : 0;
        }

        return open;
    }

    void BeginDropped(MCCampaignScreen& screen, const std::function<void()>& frame);

    /// <summary>
    /// <paramref name="units"/> into the drop in turn, on BRIEFING, then BEGIN MISSION, and the mission's load in
    /// <paramref name="frame"/>s.
    /// </summary>
    void DropAndBegin(MCCampaignScreen& screen, std::span<const std::shared_ptr<MCLogPart>> units,
                      const std::function<void()>& frame)
    {
        screen.ChooseTab(MCCampaignScreen::MCTab::Briefing);
        frame();

        for (const std::shared_ptr<MCLogPart>& unit : units)
        {
            CHECK(MCDeploy::Lift(*unit) == MCDeploy::MCRefusal::None);
            CHECK(MCDeploy::Send(*unit, std::nullopt) == MCDeploy::MCRefusal::None);
        }

        BeginDropped(screen, frame);
    }

    /// <summary>BEGIN MISSION on the drop made, and the mission's load in <paramref name="frame"/>s.</summary>
    void BeginDropped(MCCampaignScreen& screen, const std::function<void()>& frame)
    {
        frame();

        if (!MCDeploy::CanBegin())
        {
            std::cout << std::format(
                "  the drop can't begin: {} tons of {} (the team's {}), required units there: {}\n", CurDeployTonnage,
                MaxDeployTonnage, MCDeploy::TeamTons(), GlobalLog()->RequiredAssigned());
        }

        REQUIRE(MCDeploy::CanBegin());
        CheckGroupLabels();
        screen.PressBegin();
        MCTwoGames::PlayTo(
            "the mission",
            []
            {
                return (MultiPlayer() == nullptr || MultiPlayer()->InMission) && Scenario() != nullptr &&
                       !Scenario()->StartingUp;
            },
            frame);
        CHECK(MCTestGuest::DialogText().empty());
    }

    /// <summary>
    /// <paramref name="drop"/>'s units each into its slot, on BRIEFING, then BEGIN MISSION, and the mission's load in
    /// <paramref name="frame"/>s.
    /// </summary>
    void DropAndBegin(MCCampaignScreen& screen, std::span<const std::pair<std::shared_ptr<MCLogPart>, size_t>> drop,
                      const std::function<void()>& frame)
    {
        screen.ChooseTab(MCCampaignScreen::MCTab::Briefing);
        frame();

        for (const auto& [unit, slot] : drop)
        {
            CHECK(MCDeploy::Lift(*unit) == MCDeploy::MCRefusal::None);
            CHECK(MCDeploy::Place(*unit, slot) == MCDeploy::MCRefusal::None);
        }

        BeginDropped(screen, frame);
    }

    /// <summary>The store's 'Mechs each shown as their first variant (A), as a match's store shows them.</summary>
    void ShowFirstVariants()
    {
        for (const auto& mech : GlobalLog()->PurMechList->Mechs)
        {
            if (mech->Variants.front() != nullptr && mech->Variants.front()->NumAvailable != 0)
            {
                mech->CurVariant = 0;
            }
        }
    }

    /// <summary>
    /// The co-op games' frame: the game's own fifteenth of a second, paced at SweepPace by the clock, so both games' play
    /// goes on together. Frames fallen behind (the game busy, or waiting in the menus) catch up a quarter of a second at
    /// most, then keep pace from there. In the mission, the games keep in step with each other instead
    /// (MCTwoGames::StepFrame), as fast as they go, but for the lossy play's (SweepKeepsPace).
    /// </summary>
    void SweepFrame()
    {
        using Clock = std::chrono::steady_clock;
        constexpr std::chrono::milliseconds MostBehind{250};
        const auto interval =
            std::chrono::duration_cast<Clock::duration>(std::chrono::duration<double>(FixedFrameSeconds / SweepPace));
        static Clock::time_point due = Clock::now();

        const bool stepped = MCTwoGames::StepFrame();

        if (stepped && !SweepKeepsPace)
        {
            due = Clock::now();
            return;
        }

        std::this_thread::sleep_until(due);

        if (stepped)
        {
            due = std::max(due + interval, Clock::now() - std::chrono::duration_cast<Clock::duration>(MostBehind));
            return;
        }

        MCTestGame::RunFrame(FixedFrameSeconds);
        due = std::max(due + interval, Clock::now() - std::chrono::duration_cast<Clock::duration>(MostBehind));
    }

    /// <summary>The enemy unit up and on the map nearest <paramref name="lead"/>, and how far; none when every one is down.</summary>
    std::pair<std::shared_ptr<MCMover>, double> NearestEnemyUnit(MCMover& lead)
    {
        std::shared_ptr<MCMover> nearest;
        double nearestDistance = std::numeric_limits<double>::max();

        for (int32_t partId = MCMover::FirstPartId; partId < MCMover::EndPartId; partId++)
        {
            const std::shared_ptr<MCMover> other = GetMoverFromPartId(partId);

            if (other == nullptr || other->GetAlignment() != EnemySide(lead) || other->IsDisabled() != 0 ||
                other->GetExists() == 0 || GivenUp(partId))
            {
                continue;
            }

            MCVector3D at = other->GetPosition();

            if (const double distance = lead.DistanceFrom(at); distance < nearestDistance)
            {
                nearest = other;
                nearestDistance = distance;
            }
        }

        return {nearest, nearestDistance};
    }

    /// <summary>
    /// The building or turret nearest <paramref name="lead"/> that <paramref name="wanted"/> takes, standing; none when
    /// none is.
    /// </summary>
    std::shared_ptr<MCGameObject> NearestBuilding(MCMover& lead, const std::function<bool(MCGameObject&)>& wanted)
    {
        std::shared_ptr<MCGameObject> nearest;
        double nearestDistance = std::numeric_limits<double>::max();
        ObjectList()->FindIf(
            [&](MCBaseObject& object)
            {
                if (object.ObjectClass != MCObjectClass::Building && object.ObjectClass != MCObjectClass::Turret)
                {
                    return false;
                }

                const auto building = std::dynamic_pointer_cast<MCGameObject>(object.shared_from_this());

                if (building == nullptr || building->IsDestroyed() != 0 ||
                    GivenUp(static_cast<int32_t>(building->PartId)) || !wanted(*building))
                {
                    return false;
                }

                MCVector3D at = building->GetPosition();

                if (const double distance = lead.DistanceFrom(at); distance < nearestDistance)
                {
                    nearest = building;
                    nearestDistance = distance;
                }

                return false;
            });
        return nearest;
    }

    /// <summary>An objective's place on the map, and the objective's number.</summary>
    struct MCSweepPlace
    {
        MCVector3D At;
        int32_t Objective = 0;
    };

    /// <summary>
    /// The first objective still pending whose place the script has set and the lead hasn't reached (nor the orders given
    /// up).
    /// </summary>
    std::optional<MCSweepPlace> NextObjectivePlace(MCMover& lead)
    {
        // A place the script hasn't set (MCScenarioObjective::Position's -99s).
        constexpr float Unset = -99.0f;
        const MCObjectiveList& objectives = Scenario()->Objectives;

        for (int32_t i = 0; i < objectives.Count(); i++)
        {
            const std::array<float, 3>& at = objectives[i].Position;

            if (objectives.Status(i) != MCScenarioObjective::Pending || (at[0] == Unset && at[1] == Unset) ||
                (at[0] == 0.0f && at[1] == 0.0f) || GivenUp(PlaceKey(i)))
            {
                continue;
            }

            MCVector3D place(at[0], at[1], at[2]);

            if (lead.DistanceFrom(place) > SweepReachedMeters)
            {
                return MCSweepPlace{.At = place, .Objective = i};
            }
        }

        return std::nullopt;
    }

    /// <summary>
    /// The terrain objects the mission's script names (its getTerrainObjectPartID calls' blocks and indices), by part: the
    /// buildings its objectives watch. Read once, from the script's file.
    /// </summary>
    const std::set<int32_t>& ScriptBuildings()
    {
        static const std::set<int32_t> parts = []
        {
            MCFile file;
            REQUIRE_EQ(file.Open(GamePath(MissionPath, Scenario()->ScenarioScript, ".abl")), NO_ERR);
            std::string text(file.FileSize(), '\0');
            REQUIRE_EQ(file.Read(std::span(reinterpret_cast<uint8_t*>(text.data()), text.size())),
                       static_cast<int32_t>(text.size()));
            const std::regex call(R"(getterrainobjectpartid\s*\(\s*(\d+)\s*,\s*(\d+)\s*\))", std::regex::icase);
            std::set<int32_t> found;

            for (auto match = std::sregex_iterator(text.begin(), text.end(), call); match != std::sregex_iterator();
                 ++match)
            {
                found.insert(MCTestGame::TerrainObjectPart(
                    {.Block = std::stoi((*match)[1].str()), .Index = std::stoi((*match)[2].str())}));
            }

            return found;
        }();
        return parts;
    }

    /// <summary>
    /// Whether the orders give aim <paramref name="key"/> up: the players' lead (the same unit) has kept within
    /// SweepStuckMeters of one place for SweepStuckSeconds, whatever the aims meanwhile, so this one is given up for
    /// SweepGiveUpSeconds. Ground gained in place (<paramref name="groundGained"/>: a forest burnt down) starts the clock
    /// again.
    /// </summary>
    bool GiveUpWhenStuck(MCMover& lead, int32_t key, bool groundGained)
    {
        static int32_t leadPart = 0;
        static MCVector3D anchor;
        static float anchored = 0.0f;

        if (groundGained || static_cast<int32_t>(lead.PartId) != leadPart ||
            lead.DistanceFrom(anchor) > SweepStuckMeters)
        {
            leadPart = static_cast<int32_t>(lead.PartId);
            anchor = lead.GetPosition();
            anchored = ScenarioTime;
            return false;
        }

        if (ScenarioTime - anchored < SweepStuckSeconds)
        {
            return false;
        }

        SweepGaveUp[key] = ScenarioTime + SweepGiveUpSeconds;
        anchored = ScenarioTime;
        return true;
    }

    /// <summary>
    /// The tiles of the open ground the players' lead can walk to when it is boxed in: the passable cells reached from its
    /// own, stepping as the path finder does (a diagonal step past an open side), fewer than one sector of the global map
    /// holds. None when the ground reaches that far: the lead isn't boxed in. 1-2 drops the force in a forest clearing of
    /// 23 tiles, which its briefing has it burn its way out of (1998's design).
    /// </summary>
    std::optional<std::vector<bool>> BoxedInGround(MCMover& lead)
    {
        const MCScenarioMap& map = GameMap();
        const int32_t rows = map.Height * MapCellDim;
        const int32_t cols = map.Width * MapCellDim;
        const int32_t sector = GlobalMoveMap().SectorDim;
        const size_t mostCells = static_cast<size_t>(sector * sector * MapCellDim * MapCellDim);
        const auto open = [&map, rows, cols](int32_t r, int32_t c)
        {
            return r >= 0 && r < rows && c >= 0 && c < cols &&
                   map.TileAt(r / MapCellDim, c / MapCellDim).GetCellPassable(r % MapCellDim, c % MapCellDim) != 0;
        };

        int32_t tileR = 0;
        int32_t tileC = 0;
        int32_t cellR = 0;
        int32_t cellC = 0;
        MCScenarioMap::WorldToMapPos(lead.GetPosition(), tileR, tileC, cellR, cellC);

        // Off the map (a unit leaving it): no ground of its own to be boxed in on.
        if (!map.OnMap(tileR, tileC))
        {
            return std::nullopt;
        }

        const auto index = [cols](int32_t r, int32_t c) { return static_cast<size_t>(r * cols + c); };
        std::vector<bool> seen(static_cast<size_t>(rows * cols));
        std::vector<std::pair<int32_t, int32_t>> reached{{tileR * MapCellDim + std::clamp(cellR, 0, MapCellDim - 1),
                                                          tileC * MapCellDim + std::clamp(cellC, 0, MapCellDim - 1)}};
        seen[index(reached.front().first, reached.front().second)] = true;

        for (size_t next = 0; next < reached.size(); next++)
        {
            if (reached.size() >= mostCells)
            {
                return std::nullopt;
            }

            const auto [r, c] = reached[next];

            for (int32_t dr = -1; dr <= 1; dr++)
            {
                for (int32_t dc = -1; dc <= 1; dc++)
                {
                    const bool diagonal = dr != 0 && dc != 0;

                    if ((dr == 0 && dc == 0) || !open(r + dr, c + dc) || seen[index(r + dr, c + dc)] ||
                        (diagonal && !open(r + dr, c) && !open(r, c + dc)))
                    {
                        continue;
                    }

                    seen[index(r + dr, c + dc)] = true;
                    reached.emplace_back(r + dr, c + dc);
                }
            }
        }

        std::vector<bool> tiles(static_cast<size_t>(map.Width * map.Height));

        for (const auto& [r, c] : reached)
        {
            tiles[static_cast<size_t>((r / MapCellDim) * map.Width + c / MapCellDim)] = true;
        }

        return tiles;
    }

    /// <summary>
    /// Whether <paramref name="forest"/> is alight: it burns down by itself, its cells opening when the fire ends
    /// (MCFire's end, MCMiscTerrainObject::SetDamage); more hits only make it burn longer. A hit reaching its damage
    /// level marks it destroyed (IsDestroyed) while it still burns, its cells still shut.
    /// </summary>
    bool Alight(MCMiscTerrainObject& forest)
    {
        return !forest.Destroyed && (forest.FireObject != nullptr || forest.IsDestroyed() != 0);
    }

    /// <summary>
    /// The forest the players' lead burns its way out through, as a player does: when it is boxed in (BoxedInGround) and
    /// <paramref name="aim"/> is off its ground, the forest on or beside that ground nearest the aim whose cells are still
    /// shut (one alight among them: Alight), not given up. None when the lead isn't boxed in, the aim is on or beside its
    /// ground, or no forest borders it.
    /// </summary>
    std::shared_ptr<MCMiscTerrainObject> ForestInTheWay(MCMover& lead, MCVector3D aim)
    {
        const std::optional<std::vector<bool>> ground = BoxedInGround(lead);

        if (!ground.has_value())
        {
            return nullptr;
        }

        const MCScenarioMap& map = GameMap();
        const auto onOrBeside = [&map, &ground](int32_t tileR, int32_t tileC)
        {
            for (int32_t r = tileR - 1; r <= tileR + 1; r++)
            {
                for (int32_t c = tileC - 1; c <= tileC + 1; c++)
                {
                    if (map.OnMap(r, c) && (*ground)[static_cast<size_t>(r * map.Width + c)])
                    {
                        return true;
                    }
                }
            }

            return false;
        };

        int32_t tileR = 0;
        int32_t tileC = 0;
        int32_t cellR = 0;
        int32_t cellC = 0;
        MCScenarioMap::WorldToMapPos(aim, tileR, tileC, cellR, cellC);

        if (onOrBeside(tileR, tileC))
        {
            return nullptr;
        }

        std::shared_ptr<MCMiscTerrainObject> nearest;
        double nearestDistance = std::numeric_limits<double>::max();
        ObjectList()->FindIf(
            [&](MCBaseObject& object)
            {
                if (object.ObjectClass != MCObjectClass::MiscTerrainObject)
                {
                    return false;
                }

                const auto forest = std::dynamic_pointer_cast<MCMiscTerrainObject>(object.shared_from_this());

                if (forest == nullptr || forest->Kind != MCMiscTerrainKind::Forest || forest->Destroyed ||
                    GivenUp(static_cast<int32_t>(forest->PartId)))
                {
                    return false;
                }

                int32_t forestR = 0;
                int32_t forestC = 0;
                int32_t forestCellR = 0;
                int32_t forestCellC = 0;
                MCScenarioMap::WorldToMapPos(forest->GetPosition(), forestR, forestC, forestCellR, forestCellC);

                if (!onOrBeside(forestR, forestC))
                {
                    return false;
                }

                MCVector3D at = aim;

                if (const double distance = forest->DistanceFrom(at); distance < nearestDistance)
                {
                    nearest = forest;
                    nearestDistance = distance;
                }

                return false;
            });
        return nearest;
    }

    /// <summary>
    /// The train car the train's aim attacks (SweepAimTrain) once a car on its rails is near the players' lead (within
    /// SweepEngageMeters; till then the orders' own aims, which make for the train and fight what's in the way): the car
    /// on its rails nearest the lead but a train's front one, so the cars ahead of it run on once it is shot off its
    /// rails, its train split. None once one of the mission's cars is destroyed.
    /// </summary>
    std::shared_ptr<MCTrainCar> TrainAimed(MCMover& lead)
    {
        std::shared_ptr<MCTrainCar> nearest;
        double nearestDistance = std::numeric_limits<double>::max();
        bool destroyed = false;
        ObjectList()->FindIf(
            [&lead, &nearest, &nearestDistance, &destroyed](MCBaseObject& object)
            {
                if (object.ObjectClass != MCObjectClass::TrainCar)
                {
                    return false;
                }

                const auto car = std::static_pointer_cast<MCTrainCar>(object.shared_from_this());
                destroyed = destroyed || car->IsDestroyed() != 0;
                const std::shared_ptr<MCTrain> train = car->Train.lock();

                if (car->Derailed || car->IsDestroyed() != 0 || train == nullptr || train->PinCars().front() == car)
                {
                    return false;
                }

                MCVector3D at = car->GetPosition();

                if (const double distance = lead.DistanceFrom(at); distance < nearestDistance)
                {
                    nearest = car;
                    nearestDistance = distance;
                }

                return false;
            });
        return destroyed || nearestDistance > SweepEngageMeters ? nullptr : nearest;
    }

    /// <summary>
    /// The sweep's orders, the same for every mission and on every game: each of <paramref name="commander"/>'s units still
    /// up, as a player's click orders it, attacks the train when the run aims at it and it is near (TrainAimed); else
    /// fights the enemy unit nearest the players' lead when one is near; else captures
    /// the nearest building the script has made capturable; else makes for the next objective's place the script has
    /// set; else attacks the enemy unit nearest the lead wherever it is; else the nearest building the script names that
    /// isn't the players' (nor to capture); else the enemy's nearest building or turret. A lead boxed in away from its aim
    /// burns the forest in the way first (ForestInTheWay). An aim the lead gets nowhere with is given up for a while
    /// (GiveUpWhenStuck).
    /// </summary>
    void OrderSweep(int32_t commander)
    {
        const std::shared_ptr<MCMover> lead = PlayersLead(true);

        if (lead == nullptr)
        {
            return;
        }

        const int32_t enemy = EnemySide(*lead);
        const auto [unit, distance] = NearestEnemyUnit(*lead);
        MCTacticalOrder order;
        std::shared_ptr<MCGameObject> target = SweepAimsAtTrain ? TrainAimed(*lead) : nullptr;

        if (target == nullptr && distance <= SweepEngageMeters)
        {
            target = unit;
        }

        std::optional<MCSweepPlace> place;
        MCTacticalOrderCode code = MCTacticalOrderCode::AttackObject;

        if (target == nullptr)
        {
            target = NearestBuilding(*lead,
                                     [&lead](MCGameObject& building)
                                     {
                                         return building.IsCaptureable() != 0 &&
                                                building.GetAlignment() != lead->GetAlignment() &&
                                                building.GetCaptureBlocker(lead->GetAlignment()) == nullptr;
                                     });
            code = target != nullptr ? MCTacticalOrderCode::Capture : code;
        }

        if (target == nullptr)
        {
            place = NextObjectivePlace(*lead);
        }

        if (target == nullptr && !place.has_value())
        {
            target = unit;
        }

        if (target == nullptr && !place.has_value())
        {
            target = NearestBuilding(*lead,
                                     [&lead](MCGameObject& building)
                                     {
                                         return ScriptBuildings().contains(static_cast<int32_t>(building.PartId)) &&
                                                building.GetAlignment() != lead->GetAlignment() &&
                                                building.IsCaptureable() == 0;
                                     });
        }

        if (target == nullptr && !place.has_value())
        {
            target =
                NearestBuilding(*lead, [enemy](MCGameObject& building) { return building.GetAlignment() == enemy; });
        }

        if (target == nullptr && !place.has_value())
        {
            return;
        }

        // Each change of the orders' aim, logged as the mission's time and what it is, and once a minute while it holds.
        constexpr float AimSaidEvery = 60.0f;
        static std::string aim;
        static float aimSaid = 0.0f;
        MCVector3D at = place.has_value() ? place->At : target->GetPosition();
        const std::shared_ptr<MCMiscTerrainObject> forest = ForestInTheWay(*lead, at);
        // The last round's forest burnt down since, its cells open: ground gained, though the lead hasn't moved.
        static std::weak_ptr<MCMiscTerrainObject> burning;
        const std::shared_ptr<MCMiscTerrainObject> burnt = burning.lock();
        const bool groundGained = burnt != nullptr && burnt->Destroyed;
        burning = forest;

        if (forest != nullptr)
        {
            target = forest;
            place.reset();
            code = MCTacticalOrderCode::AttackObject;
            at = target->GetPosition();
        }

        const bool waitForFire = forest != nullptr && Alight(*forest);
        std::string now =
            place.has_value() ? std::format("make for ({:.0f}, {:.0f})", at.X, at.Y)
            : waitForFire ? std::format("wait for forest part {} to burn down", static_cast<int32_t>(target->PartId))
            : forest != nullptr ? std::format("burn forest part {}", static_cast<int32_t>(target->PartId))
            : code == MCTacticalOrderCode::Capture
                ? std::format("capture part {}", static_cast<int32_t>(target->PartId))
                : std::format("attack part {}", static_cast<int32_t>(target->PartId));

        if (now != aim || ScenarioTime - aimSaid >= AimSaidEvery)
        {
            const MCVector3D from = lead->GetPosition();
            std::cout << std::format("  {:.0f} s: {}{}, {:.0f} m from the lead at ({:.0f}, {:.0f})\n", ScenarioTime,
                                     now == aim ? "still " : "", now, lead->DistanceFrom(at), from.X, from.Y);
            aim = std::move(now);
            aimSaid = ScenarioTime;
        }

        // The forest in the way is alight: no orders until it burns down (more fire would only make it burn longer).
        if (waitForFire)
        {
            return;
        }

        if (GiveUpWhenStuck(*lead,
                            place.has_value() ? PlaceKey(place->Objective) : static_cast<int32_t>(target->PartId),
                            groundGained))
        {
            std::cout << std::format("  {:.0f} s: gave {} up for {:.0f} s\n", ScenarioTime, aim, SweepGiveUpSeconds);
            aim.clear();
            return;
        }

        if (place.has_value())
        {
            const MCWayPathPoint point{place->At, true};
            order.Reset(MCOrderOrigin::Player, MCTacticalOrderCode::MoveToPoint, 0);
            order.InitWayPath(std::span(&point, 1));
            order.MoveParams.Wait = 0;
        }
        else if (code == MCTacticalOrderCode::Capture)
        {
            order.Reset(MCOrderOrigin::Player, MCTacticalOrderCode::Capture, 0);
            order.Target = target;
            order.MoveParams.WayPath.Mode[0] = 1;
        }
        else
        {
            order.Reset(MCOrderOrigin::Player, MCTacticalOrderCode::AttackObject, 0);
            order.Target = target;
            // As a player's click sets them (MCTacticalInterfaceClicks.cpp's initAttack, and a forest's as an enemy
            // object's): the default range, pursuing.
            order.AttackParams.Type = 1;
            order.AttackParams.Method = 0;
            order.AttackParams.Range = -4;
            order.AttackParams.Pursue = 1;
        }

        for (int32_t partId = MCMover::FirstPartId; partId < MCMover::EndPartId; partId++)
        {
            const std::shared_ptr<MCMover> mover = GetMoverFromPartId(partId);

            if (mover == nullptr || mover->GetCommanderId() != commander || mover->IsDisabled() != 0)
            {
                continue;
            }

            if (MultiPlayer() != nullptr && MultiPlayer()->IsServer == 0)
            {
                std::array<int32_t, 1> parts{partId};
                MultiPlayer()->SendPlayerOrder(order, false, parts, {}, false);
            }
            else if ((SweepLagFrames > 0 || !SweepTaken.empty()) && InSecondLance(partId))
            {
                HoldOrder(partId, order);
            }
            else
            {
                MCTacticalOrder own = order;
                mover->HandleTacticalOrder(own, 1, 0);
            }
        }
    }

    /// <summary>The units up at a run's end, as "players up/fielded enemies up/on the map" (the enemy the other side).</summary>
    std::string UnitsUp()
    {
        std::array<int32_t, 4> counts{};

        // The commanders' groups' numbers only: single player keeps movers of its own past them (0xff3 on, 2-1).
        for (int32_t partId = MCMover::FirstPartId;
             partId < MCMover::FirstPartId + MCCoopIds::Commanders * CommanderParts; partId++)
        {
            const std::shared_ptr<MCMover> mover = GetMoverFromPartId(partId);

            if (mover == nullptr || mover->GetExists() == 0)
            {
                continue;
            }

            const bool player = IsPlayersCommander(mover->GetCommanderId());

            if (player || mover->GetAlignment() == -HomeTeam()->Alignment)
            {
                const size_t side = player ? 0 : 2;
                counts[side] += mover->IsDisabled() == 0 ? 1 : 0;
                counts[side + 1]++;
            }
        }

        return std::format("{}/{} {}/{}", counts[0], counts[1], counts[2], counts[3]);
    }

    /// <summary>
    /// What a run's withdrawals came to on this game (the workspace's SPEC-coop.md, "The script": a withdrawal counts by
    /// the mission's exits, whatever any player's view shows): the units whose pilots withdrew, when each did, and how
    /// many of them are gone from this game (withdrawing, so neither updated nor drawn).
    /// </summary>
    class MCSweepWithdrawals
    {
    public:
        /// <summary>Notes the units whose pilots have withdrawn since the last frame's note, and when.</summary>
        void Note()
        {
            for (int32_t partId = MCMover::FirstPartId;
                 partId < MCMover::FirstPartId + MCCoopIds::Commanders * CommanderParts; partId++)
            {
                const std::shared_ptr<MCMover> mover = GetMoverFromPartId(partId);
                const std::shared_ptr<MCMechWarrior> pilot = mover != nullptr ? mover->GetPilot() : nullptr;

                if (pilot != nullptr && pilot->Status == MCMechWarrior::WithdrawnStatus)
                {
                    Times.try_emplace(partId, ScenarioTime);
                }
            }
        }

        /// <summary>"N gone G at T1 T2 ...", the seconds in order; "0" for none.</summary>
        std::string Line() const
        {
            if (Times.empty())
            {
                return "0";
            }

            std::vector<float> times;
            int32_t gone = 0;

            for (const auto& [partId, time] : Times)
            {
                times.push_back(time);
                const std::shared_ptr<MCMover> mover = GetMoverFromPartId(partId);
                gone += mover != nullptr && mover->Withdrawing ? 1 : 0;
            }

            std::ranges::sort(times);
            std::string line = std::format("{} gone {} at", Times.size(), gone);

            for (const float time : times)
            {
                line += std::format(" {:.0f}", time);
            }

            return line;
        }

    private:
        /// <summary>When each unit's pilot withdrew, by its part number.</summary>
        std::map<int32_t, float> Times;
    };

    /// <summary>
    /// What a run's Elementals did on this game (the workspace's SPEC-coop.md, "Who decides what": a guest's follow the
    /// host's): how many the mission has, how many moved off their start (a cell's diagonal), jumped, lost health and
    /// died (destroyed, or gone from the game after it).
    /// </summary>
    class MCSweepElementals
    {
    public:
        /// <summary>Notes where each Elemental is, whether it jumps, its health and whether it's dead, a frame's.</summary>
        void Note()
        {
            if (!Found)
            {
                Found = true;

                for (int32_t partId = MCMover::FirstPartId; partId < MCMover::EndPartId; partId++)
                {
                    if (const std::shared_ptr<MCMover> mover = GetMoverFromPartId(partId);
                        mover != nullptr && mover->ObjectClass == MCObjectClass::Elemental)
                    {
                        const auto elemental = std::static_pointer_cast<MCElemental>(mover);
                        Units.push_back(
                            {.Unit = elemental, .Start = elemental->GetPosition(), .Health = elemental->CurHealth});
                    }
                }
            }

            for (MCTracked& tracked : Units)
            {
                const std::shared_ptr<MCElemental> elemental = LockObject(tracked.Unit);

                if (elemental == nullptr || elemental->IsDestroyed() != 0)
                {
                    tracked.Dead = true;
                    continue;
                }

                tracked.Moved = tracked.Moved || elemental->DistanceFrom(tracked.Start) >= MapCellDiagonal();
                tracked.Jumped = tracked.Jumped || elemental->IsJumping() != 0;
                tracked.Hit = tracked.Hit || elemental->CurHealth < tracked.Health;
            }
        }

        /// <summary>"N moved M jumped J hit H dead D", so far.</summary>
        std::string Line() const
        {
            return std::format(
                "{} moved {} jumped {} hit {} dead {}", Units.size(), std::ranges::count_if(Units, &MCTracked::Moved),
                std::ranges::count_if(Units, &MCTracked::Jumped), std::ranges::count_if(Units, &MCTracked::Hit),
                std::ranges::count_if(Units, &MCTracked::Dead));
        }

    private:
        struct MCTracked
        {
            std::weak_ptr<MCElemental> Unit;
            MCVector3D Start;
            /// <summary>Its health at the start.</summary>
            int32_t Health = 0;
            bool Moved = false;
            bool Jumped = false;
            bool Hit = false;
            bool Dead = false;
        };

        bool Found = false;
        std::vector<MCTracked> Units;
    };

    /// <summary>How often, in the mission's seconds, a run notes where each train car is (MCSweepTrains::Places).</summary>
    constexpr float SweepTrainSeconds = 5.0f;

    /// <summary>
    /// What a run's train cars did on this game (the workspace's SPEC-coop.md, "Who decides what": a guest's follow the
    /// host's): how many the mission has, how many moved off their start (a cell's diagonal), were hit, went off the
    /// rails, were destroyed and wrecked; and where each was every SweepTrainSeconds of the mission, which the host
    /// compares with its guests' (TrainsApart).
    /// </summary>
    class MCSweepTrains
    {
    public:
        /// <summary>Notes each car's state, a frame's, and where each is when a note of the places is due.</summary>
        void Note()
        {
            if (!Found)
            {
                Found = true;
                ObjectList()->FindIf(
                    [this](MCBaseObject& object)
                    {
                        if (object.ObjectClass == MCObjectClass::TrainCar)
                        {
                            const auto car = std::static_pointer_cast<MCTrainCar>(object.shared_from_this());
                            Cars.push_back(
                                {.Car = car, .Part = static_cast<int32_t>(car->PartId), .Start = car->GetPosition()});
                        }

                        return false;
                    });
                std::ranges::sort(Cars, {}, &MCTracked::Part);
            }

            const bool sample = !Cars.empty() && ScenarioTime >= NextSample;
            std::string line = sample ? std::format("{:.0f}", ScenarioTime) : std::string();

            for (MCTracked& tracked : Cars)
            {
                const std::shared_ptr<MCTrainCar> car = LockObject(tracked.Car);

                if (car == nullptr)
                {
                    tracked.Dead = true;
                    line += sample ? " - -" : "";
                    continue;
                }

                tracked.Moved = tracked.Moved || car->DistanceFrom(tracked.Start) >= MapCellDiagonal();
                tracked.Hit = tracked.Hit || car->DamageTaken > 0.0f;
                const bool wasDerailed = std::exchange(tracked.Derailed, tracked.Derailed || car->Derailed);
                const bool wasDead = std::exchange(tracked.Dead, tracked.Dead || car->IsDestroyed() != 0);
                tracked.Wrecked = tracked.Wrecked || car->Wrecked;

                if (wasDerailed != tracked.Derailed || wasDead != tracked.Dead)
                {
                    std::cout << std::format("  train car {} {} at {:.1f} s\n", tracked.Part,
                                             tracked.Dead ? "destroyed" : "off the rails", ScenarioTime);
                }

                if (sample)
                {
                    const MCVector3D at = car->GetPosition();
                    line += std::format(" {:.0f} {:.0f}", at.X, at.Y);
                }
            }

            if (sample)
            {
                PlacesNoted += (PlacesNoted.empty() ? "" : ";") + line;
                NextSample += SweepTrainSeconds;
            }
        }

        /// <summary>"N moved M hit H derailed D dead X wrecked W", so far.</summary>
        std::string Line() const
        {
            return std::format(
                "{} moved {} hit {} derailed {} dead {} wrecked {}", Cars.size(),
                std::ranges::count_if(Cars, &MCTracked::Moved), std::ranges::count_if(Cars, &MCTracked::Hit),
                std::ranges::count_if(Cars, &MCTracked::Derailed), std::ranges::count_if(Cars, &MCTracked::Dead),
                std::ranges::count_if(Cars, &MCTracked::Wrecked));
        }

        /// <summary>
        /// Where each car was at each note: "time x y x y ..." (world units, the cars in their parts' order, "- -" for one
        /// gone), the notes split by ';'; "-" for a mission without trains.
        /// </summary>
        std::string Places() const { return PlacesNoted.empty() ? std::string("-") : PlacesNoted; }

    private:
        struct MCTracked
        {
            std::weak_ptr<MCTrainCar> Car;
            int32_t Part = 0;
            MCVector3D Start;
            bool Moved = false;
            bool Hit = false;
            bool Derailed = false;
            bool Dead = false;
            bool Wrecked = false;
        };

        bool Found = false;
        std::vector<MCTracked> Cars;
        float NextSample = 0.0f;
        std::string PlacesNoted;
    };

    /// <summary>A game's notes of its train cars' places (MCSweepTrains::Places), each note's places by its whole second.</summary>
    using MCTrainNotes = std::map<int32_t, std::vector<std::string>>;

    /// <summary>The notes in <paramref name="places"/> (MCSweepTrains::Places).</summary>
    MCTrainNotes TrainNotes(std::string_view places)
    {
        MCTrainNotes byTime;

        for (auto part : std::views::split(places, ';'))
        {
            std::vector<std::string> words;

            for (auto word : std::views::split(std::string_view(part.begin(), part.end()), ' '))
            {
                words.emplace_back(word.begin(), word.end());
            }

            if (words.size() > 1)
            {
                byTime[std::stoi(words.front())] = std::vector(words.begin() + 1, words.end());
            }
        }

        return byTime;
    }

    /// <summary>
    /// How far, in meters, car <paramref name="car"/> (its place among the mission's cars) stands in note
    /// <paramref name="one"/> from where it stands in <paramref name="other"/>; none when it is gone from either.
    /// </summary>
    std::optional<double> CarMeters(const std::vector<std::string>& one, const std::vector<std::string>& other,
                                    size_t car)
    {
        const size_t x = car * 2;

        if (one[x] == "-" || other[x] == "-")
        {
            return std::nullopt;
        }

        const double dx = std::stod(one[x]) - std::stod(other[x]);
        const double dy = std::stod(one[x + 1]) - std::stod(other[x + 1]);
        return std::sqrt(dx * dx + dy * dy) * MetersPerWorldUnit;
    }

    /// <summary>
    /// How far apart two games' train cars stood (MCSweepTrains::Places of each): at the notes both took, the most any
    /// car was from itself, in meters, when, and which car (its place among the mission's cars by part, from 0); and at
    /// the last such note. "-" when they noted none alike.
    /// </summary>
    std::string TrainsApart(std::string_view ours, std::string_view theirs)
    {
        const MCTrainNotes mine = TrainNotes(ours);
        const MCTrainNotes others = TrainNotes(theirs);
        double most = -1.0;
        int32_t mostAt = 0;
        size_t mostCar = 0;
        double last = -1.0;
        int32_t lastTime = 0;
        size_t lastCar = 0;

        for (const auto& [time, places] : mine)
        {
            const auto found = others.find(time);

            if (found == others.end() || found->second.size() != places.size())
            {
                continue;
            }

            double apart = 0.0;
            size_t car = 0;

            for (size_t i = 0; i < places.size() / 2; i++)
            {
                if (const std::optional<double> meters = CarMeters(places, found->second, i); meters > apart)
                {
                    apart = *meters;
                    car = i;
                }
            }

            if (apart > most)
            {
                most = apart;
                mostAt = time;
                mostCar = car;
            }

            last = apart;
            lastTime = time;
            lastCar = car;
        }

        return most < 0.0 ? std::string("-")
                          : std::format("most {:.1f} m at {} s (car {}), last {:.1f} m at {} s (car {})", most, mostAt,
                                        mostCar, last, lastTime, lastCar);
    }

    /// <summary>
    /// The most, in meters, a car moves from one note of its place to the next and still stands (TrainCarsAtEnd).
    /// </summary>
    constexpr double StandingMeters = 1.0;
    /// <summary>A car in TrainCarsAtEnd's lists: one that ran since the note before, one standing, one gone.</summary>
    constexpr char CarRunning = 'r';
    constexpr char CarStanding = 's';
    constexpr char CarGone = '-';

    /// <summary>
    /// Two games' train cars at the last note of their places both took (MCSweepTrains::Places of each, the host's
    /// first): "&lt;time&gt; s, host &lt;cars&gt;, guest &lt;cars&gt;, standing &lt;meters&gt; m apart", each game's cars
    /// a letter each in their parts' order (CarRunning, CarStanding, CarGone: what it did since its game's note before),
    /// and the most a car standing on both games stands from itself, in meters. A guest's car stands where the host's
    /// does (its place sent with each car's change); one still running runs from when the host's order reached it, as far
    /// ahead or behind as the two games' mission clocks are apart. "-" when the games have no two notes alike.
    /// </summary>
    std::string TrainCarsAtEnd(std::string_view ours, std::string_view theirs)
    {
        const MCTrainNotes mine = TrainNotes(ours);
        const MCTrainNotes others = TrainNotes(theirs);
        const auto last = std::find_if(mine.rbegin(), mine.rend(),
                                       [&others](const auto& note)
                                       {
                                           const auto found = others.find(note.first);
                                           return found != others.end() && found->second.size() == note.second.size();
                                       });

        if (last == mine.rend())
        {
            return "-";
        }

        const auto mineAt = std::prev(last.base());
        const auto othersAt = others.find(mineAt->first);

        if (mineAt == mine.begin() || othersAt == others.begin())
        {
            return "-";
        }

        // Each game's cars by what they did since that game's note before the last.
        const auto cars = [](const MCTrainNotes::const_iterator& at)
        {
            const std::vector<std::string>& before = std::prev(at)->second;
            const std::vector<std::string>& now = at->second;
            std::string letters;

            for (size_t car = 0; car < now.size() / 2; car++)
            {
                if (now[car * 2] == "-")
                {
                    letters += CarGone;
                    continue;
                }

                const std::optional<double> moved =
                    before.size() == now.size() ? CarMeters(before, now, car) : std::nullopt;
                letters += moved.has_value() && *moved <= StandingMeters ? CarStanding : CarRunning;
            }

            return letters;
        };

        const std::string ourCars = cars(mineAt);
        const std::string theirCars = cars(othersAt);
        double most = 0.0;

        for (size_t car = 0; car < ourCars.size() && car < theirCars.size(); car++)
        {
            if (ourCars[car] == CarStanding && theirCars[car] == CarStanding)
            {
                most = std::max(most, CarMeters(mineAt->second, othersAt->second, car).value_or(0.0));
            }
        }

        return std::format("{} s, host {}, guest {}, standing {:.1f} m apart", mineAt->first, ourCars, theirCars, most);
    }

    /// <summary>
    /// A unit's number in a run's trace and hits: the mission's (MCCoopIds::ToScript), the same in single player and
    /// co-op for the mission's own units and the host's lance.
    /// </summary>
    int32_t SweepUnitId(const MCGameObject& object)
    {
        return MCCoopIds::ToScript(static_cast<int32_t>(object.PartId));
    }

    /// <summary>A unit's pilot's last target as SweepUnitId has it; -1 for none.</summary>
    int32_t SweepTargetId(MCMover& mover)
    {
        const std::shared_ptr<MCMechWarrior> pilot = mover.GetPilot();
        const std::shared_ptr<MCGameObject> target = pilot != nullptr ? pilot->LastTarget.lock() : nullptr;
        return target != nullptr ? SweepUnitId(*target) : -1;
    }

    /// <summary>A unit's name in a run's lines: its chassis or vehicle's, a word.</summary>
    std::string SweepUnitName(MCMover& mover)
    {
        std::string name(mover.GetIfaceName());
        std::ranges::replace(name, ' ', '_');
        return name.empty() ? std::string("-") : name;
    }

    /// <summary>What a unit has left of its armor, structure and (an Elemental's) health: what a hit takes.</summary>
    float SweepUnitHealth(MCMover& mover)
    {
        float health = 0.0f;

        for (const MCBodyLocation& location : mover.Body)
        {
            health += location.CurInternalStructure;
        }

        for (const MCArmorLocation& location : mover.Armor)
        {
            health += location.CurArmor;
        }

        if (mover.ObjectClass == MCObjectClass::Elemental)
        {
            health += static_cast<float>(static_cast<MCElemental&>(mover).CurHealth);
        }

        return health;
    }

    /// <summary>The movers of a run, by part, each frame (the mission's own, every player's, held parts).</summary>
    template <typename F> void ForEachSweepUnit(F&& each)
    {
        for (int32_t partId = MCMover::FirstPartId; partId < MCMover::EndPartId; partId++)
        {
            if (const std::shared_ptr<MCMover> mover = GetMoverFromPartId(partId); mover != nullptr)
            {
                each(*mover);
            }
        }
    }

    /// <summary>
    /// The hits each unit took on this game, when and from whom (its pilot's attacker noted then, as SweepUnitId has it;
    /// "?" none: a script's strike, or a guest's hit from the host), and when it was disabled and destroyed: so an end
    /// that differs is traced to the first unit that died otherwise.
    /// </summary>
    class MCSweepHits
    {
    public:
        /// <summary>Notes each unit's health, a frame's: a hit when it fell since the last frame.</summary>
        void Note()
        {
            ForEachSweepUnit(
                [this](MCMover& mover)
                {
                    const int32_t id = SweepUnitId(mover);
                    const float health = SweepUnitHealth(mover);
                    auto [unit, made] = Units.try_emplace(id, MCUnit{.Name = SweepUnitName(mover), .Health = health});
                    MCUnit& tracked = unit->second;

                    if (!made && health < tracked.Health)
                    {
                        const std::string by = Attacker(mover);

                        if (!tracked.Hits.empty() && tracked.Hits.back().Time == ScenarioTime &&
                            tracked.Hits.back().By == by)
                        {
                            tracked.Hits.back().Count++;
                        }
                        else
                        {
                            tracked.Hits.push_back({.Time = ScenarioTime, .By = by});
                        }
                    }

                    tracked.Health = health;

                    if (mover.IsDisabled() != 0 && !tracked.Disabled.has_value())
                    {
                        tracked.Disabled = ScenarioTime;
                    }

                    if (mover.IsDestroyed() != 0 && !tracked.Destroyed.has_value())
                    {
                        tracked.Destroyed = ScenarioTime;
                    }
                });
        }

        /// <summary>
        /// A line for each unit hit or down: "id name hits N: time/attacker[xK] ...; disabled T; destroyed T", by id.
        /// </summary>
        std::string Lines() const
        {
            std::string lines;

            for (const auto& [id, unit] : Units)
            {
                if (unit.Hits.empty() && !unit.Disabled.has_value() && !unit.Destroyed.has_value())
                {
                    continue;
                }

                int32_t hits = 0;
                std::string list;

                for (const MCHit& hit : unit.Hits)
                {
                    hits += hit.Count;
                    list += std::format(" {:.1f}/{}{}", hit.Time, hit.By,
                                        hit.Count > 1 ? std::format("x{}", hit.Count) : std::string());
                }

                lines += std::format("{} {} hits {}:{}", id, unit.Name, hits, list);
                lines += unit.Disabled.has_value() ? std::format("; disabled {:.1f}", *unit.Disabled) : "";
                lines += unit.Destroyed.has_value() ? std::format("; destroyed {:.1f}", *unit.Destroyed) : "";
                lines += "\n";
            }

            return lines;
        }

    private:
        struct MCHit
        {
            float Time = 0.0f;
            std::string By;
            int32_t Count = 1;
        };

        struct MCUnit
        {
            std::string Name;
            float Health = 0.0f;
            std::vector<MCHit> Hits;
            std::optional<float> Disabled;
            std::optional<float> Destroyed;
        };

        /// <summary>
        /// The attacker <paramref name="mover"/>'s pilot noted last, if within <see cref="AttackerSeconds"/> (its record
        /// is made as a shot is fired, so a missile hits frames after it); "?" for none (artillery, a mine, the script).
        /// </summary>
        std::string Attacker(MCMover& mover) const
        {
            const std::shared_ptr<MCMechWarrior> pilot = mover.GetPilot();

            if (pilot == nullptr)
            {
                return "?";
            }

            const auto latest = std::ranges::max_element(pilot->Attackers, {}, &MCAttackerRec::LastTime);

            if (latest == pilot->Attackers.end() || latest->LastTime < ScenarioTime - AttackerSeconds)
            {
                return "?";
            }

            return std::to_string(MCCoopIds::ToScript(static_cast<int32_t>(latest->AttackerId)));
        }

        /// <summary>How long, in the mission's seconds, a shot can fly before it hits.</summary>
        static constexpr float AttackerSeconds = 4.0f;

        std::map<int32_t, MCUnit> Units;
    };

    /// <summary>How often, in the mission's seconds, a run's trace notes every unit outside its detail's seconds.</summary>
    constexpr float SweepTraceSeconds = 1.0f;

    /// <summary>
    /// A run's trace, a file of this game's (the workspace's "Same battle" notes: whether a co-op host plays single
    /// player's battle, and where they part): each frame its number, the mission's time, the turn, the dice's state and a
    /// digest of every unit (its number, exact place, status, state as co-op's digest has it, its pilot's status, order
    /// and target), alike from frame to frame only where the battles are; every unit's line once a second, or each
    /// frame in the detail's seconds: its number, name, place, status, health, pilot's status, order and target (in the
    /// detail's, its pilot's way, a 'Mech's legs' gesture and its state as co-op's digest has it too); and each new order a unit takes, when (its
    /// code and target).
    /// </summary>
    class MCSweepTrace
    {
    public:
        MCSweepTrace(const std::filesystem::path& path, std::optional<std::pair<float, float>> detail)
            : File(path), Detail(detail)
        {
        }

        /// <summary>Notes this frame's line, and the units' when they are due.</summary>
        void Note()
        {
            uint64_t digest = 0;
            const bool detailed = Detail.has_value() && ScenarioTime >= Detail->first && ScenarioTime <= Detail->second;
            const bool due = detailed || ScenarioTime >= NextUnits;
            std::string units;
            std::string orders;

            ForEachSweepUnit(
                [&](MCMover& mover)
                {
                    const std::shared_ptr<MCMechWarrior> pilot = mover.GetPilot();
                    const int32_t pilotStatus = pilot != nullptr ? pilot->Status : -1;
                    const int32_t order = pilot != nullptr ? static_cast<int32_t>(pilot->CurTacOrder.Code) : -1;
                    const int32_t target = SweepTargetId(mover);
                    const uint32_t state = MCCoopUnitDigest(MCCoopStateOf(mover, 0));
                    uint64_t unit = Mix(0, static_cast<uint64_t>(SweepUnitId(mover)));
                    unit = Mix(unit, std::bit_cast<uint32_t>(mover.Position.X));
                    unit = Mix(unit, std::bit_cast<uint32_t>(mover.Position.Y));
                    unit = Mix(unit, std::bit_cast<uint32_t>(mover.Position.Z));
                    unit = Mix(unit, static_cast<uint64_t>(mover.Status));
                    unit = Mix(unit, state);
                    unit = Mix(unit, static_cast<uint64_t>(pilotStatus));
                    unit = Mix(unit, static_cast<uint64_t>(order));
                    unit = Mix(unit, static_cast<uint64_t>(target));
                    // A sum: the same whatever order the units come in.
                    digest += unit;

                    // Each new order a unit takes, when it takes it and when it was given (its time): how late a
                    // guest's reaches the host. Single player's orders have no number, so a new one is told by its time.
                    if (pilot != nullptr)
                    {
                        const MCTacticalOrder& taken = pilot->CurTacOrder;
                        const std::shared_ptr<MCGameObject> aim = taken.Target.lock();
                        const int32_t aimId = aim != nullptr ? SweepUnitId(*aim) : -1;
                        const SweepOrder now{taken.Id, std::bit_cast<uint32_t>(taken.Time), order, aimId};
                        const auto [last, made] = Orders.try_emplace(SweepUnitId(mover), now);

                        if (made || last->second != now)
                        {
                            last->second = now;
                            orders += std::format("o {:.4f} {} {} {} {:.4f}\n", ScenarioTime, SweepUnitId(mover), order,
                                                  aimId, taken.Time);
                        }
                    }

                    if (due)
                    {
                        units += std::format("u {:.3f} {} {} {:.{}f} {:.{}f} {} {:.1f} {} {} {}", ScenarioTime,
                                             SweepUnitId(mover), SweepUnitName(mover), mover.Position.X,
                                             detailed ? 4 : 1, mover.Position.Y, detailed ? 4 : 1, mover.Status,
                                             SweepUnitHealth(mover), pilotStatus, order, target);
                        units += detailed && pilot != nullptr ? PathState(*pilot) : std::string();
                        units += detailed ? LegsState(mover) : std::string();
                        units += detailed ? " state " + MCCoopDescribe(MCCoopStateOf(mover, 0)) : std::string();
                        units += "\n";
                    }
                });

            if (Frame == 0)
            {
                File << Pilots();
            }

            File << std::format("f {} {:.4f} {} {:08x} {:016x}\n", Frame++, ScenarioTime, Turn, MCPort::RandState(),
                                digest)
                 << units << orders;

            if (due && !detailed)
            {
                NextUnits = ScenarioTime + SweepTraceSeconds;
            }
        }

    private:
        /// <summary>
        /// A 'Mech's legs, for the detail's lines (its steps' lengths follow their gestures' frames): " legs <gesture>
        /// goal <gesture to move to> frame <frame> time <time into the gesture>"; nothing for another unit.
        /// </summary>
        static std::string LegsState(const MCMover& mover)
        {
            if (mover.ObjectClass != MCObjectClass::BattleMech || mover.Appearance == nullptr)
            {
                return {};
            }

            const auto& actor = static_cast<const MCMechActor&>(*mover.Appearance);
            return std::format(" legs {} goal {} frame {} time {:.4f}", actor.CurrentGesture, actor.GestureGoal,
                               actor.CurrentFrame[MCMechPart::Legs], actor.CurrentTime[MCMechPart::Legs]);
        }

        /// <summary>
        /// A pilot's way, for the detail's lines: " move <state> global <step>/<steps> path <step>/<steps> goal <x> <y>
        /// asked <whether a path is asked for> run <run> yield <state>".
        /// </summary>
        static std::string PathState(const MCMechWarrior& pilot)
        {
            const MCMoveOrders& move = pilot.MoveOrders;
            const MCMovePath* path = move.Path[0].get();
            return std::format(" move {} global {}/{} path {}/{} goal {:.1f} {:.1f} asked {} run {} yield {}",
                               std::to_underlying(move.MoveState), move.CurGlobalStep, move.NumGlobalSteps,
                               path != nullptr ? path->CurStep : -1, path != nullptr ? path->NumSteps : -1,
                               move.GoalLocation.X, move.GoalLocation.Y, pilot.MovePathRequest.expired() ? 0 : 1,
                               move.Run, move.YieldState);
        }

        /// <summary>
        /// The pilots as the battle starts, a line each: "p <unit> <pilot's name> <brain's module> <brain's next run>
        /// <combat's> <movement's> <skills>" (its four skills, gunnery fourth); and "n <pilots made so far> braking
        /// <version>" (each pilot's first runs are spread by its number; the mechs' braking, its version when in force, 0
        /// for none (always none in a match since 7 Dec), changes their strides).
        /// </summary>
        static std::string Pilots()
        {
            // Braking's version when it's in force: 2 (single player's, the only one played since 7 Dec).
            constexpr int32_t BrakingVersionPlayed = 2;
            std::string lines = std::format("n {} braking {}\n", MCMechWarrior::NumWarriors,
                                            MCMechBrakingInForce() ? BrakingVersionPlayed : 0);
            ForEachSweepUnit(
                [&lines](MCMover& mover)
                {
                    const std::shared_ptr<MCMechWarrior> pilot = mover.GetPilot();

                    if (pilot != nullptr)
                    {
                        std::string name = pilot->Name;
                        std::ranges::replace(name, ' ', '_');
                        std::string skills;

                        for (const int8_t skill : pilot->Skills)
                        {
                            skills += std::format("{}{}", skills.empty() ? "" : ",", static_cast<int32_t>(skill));
                        }

                        lines +=
                            std::format("p {} {} {} {:.4f} {:.4f} {:.4f} {}\n", SweepUnitId(mover), name,
                                        pilot->Brain != nullptr ? pilot->Brain->Handle() : -1, pilot->BrainUpdateTime,
                                        pilot->CombatUpdateTime, pilot->MovementUpdateTime, skills);
                    }
                });
            return lines;
        }

        static uint64_t Mix(uint64_t hash, uint64_t value)
        {
            // splitmix64's step over the hash and the value.
            uint64_t z = hash + value + 0x9e3779b97f4a7c15ull;
            z = (z ^ (z >> 30)) * 0xbf58476d1ce4e5b9ull;
            z = (z ^ (z >> 27)) * 0x94d049bb133111ebull;
            return z ^ (z >> 31);
        }

        std::ofstream File;
        std::optional<std::pair<float, float>> Detail;
        int64_t Frame = 0;
        float NextUnits = 0.0f;
        /// <summary>An order as the trace tells one from the next: its number, time (exact), code and target.</summary>
        using SweepOrder = std::tuple<int32_t, uint32_t, int32_t, int32_t>;
        /// <summary>Each unit's last order, by SweepUnitId.</summary>
        std::map<int32_t, SweepOrder> Orders;
    };

    /// <summary>The detail's seconds (SweepDetailOption) of this run, as "from-to"; none without them.</summary>
    std::optional<std::pair<float, float>> SweepDetail()
    {
        const std::optional<std::string_view> detail = MCTest::Option(SweepDetailOption);

        if (!detail.has_value())
        {
            return std::nullopt;
        }

        const size_t dash = detail->find('-');
        REQUIRE(dash != std::string_view::npos);
        // strtod: from_chars reads no floats on the macOS the build targets.
        const std::string from(detail->substr(0, dash));
        const std::string to(detail->substr(dash + 1));
        return std::pair(static_cast<float>(std::strtod(from.c_str(), nullptr)),
                         static_cast<float>(std::strtod(to.c_str(), nullptr)));
    }

    /// <summary>What a sweep run came to: its objectives' steps, when each came, its result, its time and frames.</summary>
    struct MCSweepRun
    {
        std::vector<MCObjectiveStep> Steps;
        std::vector<float> StepTimes;
        uint32_t Result = 0;
        float Time = 0.0f;
        int64_t Frames = 0;
        /// <summary>The players' units and the enemy's up at its end (UnitsUp).</summary>
        std::string Up;
        /// <summary>What its Elementals did (MCSweepElementals::Line).</summary>
        std::string Elementals;
        /// <summary>Its units' withdrawals (MCSweepWithdrawals::Line).</summary>
        std::string Withdrawn;
        /// <summary>What its train cars did, and where they were (MCSweepTrains::Line, Places).</summary>
        std::string Trains;
        std::string TrainPlaces;
        /// <summary>Each unit's hits and end (MCSweepHits::Lines).</summary>
        std::string Hits;
    };

    /// <summary>
    /// Plays this game's part of the mission on the sweep's orders, its frames by <paramref name="frame"/>, until the
    /// mission ends, <paramref name="cap"/> seconds into it or <paramref name="stop"/>.
    /// </summary>
    MCSweepRun PlaySweep(const std::function<void()>& frame, float cap, const std::function<bool()>& stop,
                         const std::filesystem::path& trace)
    {
        const int32_t commander = HomeCommander()->GetId();

        for (int32_t partId = MCMover::FirstPartId; partId < MCMover::EndPartId; partId++)
        {
            if (const std::shared_ptr<MCMover> mover = GetMoverFromPartId(partId);
                mover != nullptr && IsPlayersCommander(mover->GetCommanderId()) && mover->IsDisabled() == 0)
            {
                std::cout << std::format("  player unit {}: {}, {:.0f} tons, commander {}\n", partId, mover->IconName,
                                         mover->GetTonnage(), mover->GetCommanderId());
            }
        }

        MCSweepRun run;
        MCSweepElementals elementals;
        MCSweepTrains trains;
        MCSweepWithdrawals withdrawals;
        MCSweepHits hits;
        MCSweepTrace traced(trace, SweepDetail());
        std::vector<uint32_t> last;
        float nextOrders = 0.0f;
        std::cout << std::format("  the battle starts at {:.4f} s, turn {}, dice {:08x}\n", ScenarioTime, Turn,
                                 MCPort::RandState());

        if (SweepMends)
        {
            StripEnemies();
        }

        traced.Note();
        hits.Note();

        while (ScenarioResult == 0 && ScenarioTime < cap && !stop())
        {
            TakeLaggedOrders();

            if (ScenarioTime >= nextOrders)
            {
                OrderSweep(commander);
                nextOrders = ScenarioTime + OrdersSeconds;
            }

            frame();
            run.Frames++;

            // The session lost under this game (the host's dropped it): the mission is gone, and its end with it.
            if (Scenario() == nullptr)
            {
                std::cout << std::format("  the mission is gone at {:.0f} s: the session ended under this game\n",
                                         ScenarioTime);
                run.Result = SweepSessionLost;
                run.Time = ScenarioTime;
                run.Hits = hits.Lines();
                return run;
            }

            if (SweepMends)
            {
                MendPlayersUnits();
            }

            traced.Note();
            hits.Note();
            elementals.Note();
            trains.Note();
            withdrawals.Note();
            const size_t before = run.Steps.size();
            NoteObjectives(last, run.Steps);
            run.StepTimes.resize(run.Steps.size(), ScenarioTime);

            for (size_t step = before; step < run.Steps.size(); step++)
            {
                std::cout << std::format("  objective {}: {} at {:.0f} s\n", run.Steps[step].Objective,
                                         run.Steps[step].Status, ScenarioTime);
            }
        }

        run.Result = ScenarioResult;
        run.Time = ScenarioTime;
        run.Up = UnitsUp();
        run.Elementals = elementals.Line();
        run.Trains = trains.Line();
        run.Withdrawn = withdrawals.Line();
        run.TrainPlaces = trains.Places();
        run.Hits = hits.Lines();
        std::cout << std::format(
            "  the mission ended {} at {:.0f} s ({} frames), {} objective steps; up {}; elementals {}; trains {}; "
            "withdrawn {}\n",
            run.Result, run.Time, run.Frames, run.Steps.size(), run.Up, run.Elementals, run.Trains, run.Withdrawn);
        return run;
    }

    /// <summary>A run's objectives' steps as a line's words: "objective:status" each, in turn.</summary>
    std::string StepsText(std::span<const MCObjectiveStep> steps)
    {
        std::string text;

        for (const MCObjectiveStep& step : steps)
        {
            text += std::format("{}{}:{}", text.empty() ? "" : " ", step.Objective, step.Status);
        }

        return text.empty() ? std::string("-") : text;
    }

    /// <summary>A run's file's lines, "key value" each: the first line of each key.</summary>
    std::map<std::string, std::string> ReadKeyed(const std::filesystem::path& path)
    {
        std::ifstream file(path);
        std::map<std::string, std::string> keyed;

        for (std::string line; std::getline(file, line);)
        {
            const size_t space = line.find(' ');
            const std::string key = line.substr(0, space);
            keyed.try_emplace(key, space == std::string::npos ? std::string() : line.substr(space + 1));
        }

        return keyed;
    }

    /// <summary>A force line's fields (ForceLines).</summary>
    constexpr size_t ForceFields = 7;
    /// <summary>A MechWarrior's campaign state's values in a force line: three skill sets, the skill points and wounds.</summary>
    constexpr size_t CampaignValues = 4 * MCLogWarrior::NumSkills + 1;

    /// <summary>
    /// MechWarrior state <paramref name="pilot"/> in a force line: its skills, original and starting skills, skill points
    /// (each float as written, exact) and wounds, by commas.
    /// </summary>
    std::string CampaignText(const MCDeployPilot& pilot)
    {
        std::string text;

        for (const auto* skills : {&pilot.Skills, &pilot.OriginalSkills, &pilot.StartingSkills})
        {
            for (const char skill : *skills)
            {
                text += std::format("{},", static_cast<int32_t>(skill));
            }
        }

        for (const float points : pilot.SkillPoints)
        {
            text += std::format("{},", points);
        }

        return text + std::format("{}", pilot.Wounds);
    }

    /// <summary>The MechWarrior state in force line field <paramref name="text"/> (CampaignText).</summary>
    MCDeployPilot ReadCampaignText(std::string_view text)
    {
        std::vector<std::string> values;

        for (auto value : std::views::split(text, ','))
        {
            values.emplace_back(value.begin(), value.end());
        }

        REQUIRE_EQ(values.size(), CampaignValues);
        MCDeployPilot pilot;
        size_t at = 0;

        for (auto* skills : {&pilot.Skills, &pilot.OriginalSkills, &pilot.StartingSkills})
        {
            for (char& skill : *skills)
            {
                skill = static_cast<char>(std::stoi(values[at++]));
            }
        }

        for (float& points : pilot.SkillPoints)
        {
            points = std::stof(values[at++]);
        }

        pilot.Wounds = static_cast<uint8_t>(std::stoi(values[at]));
        return pilot;
    }

    /// <summary>
    /// The force's lines in a run's file: "unit" then its kind (M or V), name, MechWarrior, tons, whether the mission
    /// requires it and its MechWarrior's campaign state (CampaignText, "-" for none), by tabs.
    /// </summary>
    std::string ForceLines(std::span<const MCSweepUnit> units)
    {
        std::string lines;

        for (const MCSweepUnit& unit : units)
        {
            lines += std::format("unit\t{}\t{}\t{}\t{}\t{}\t{}\n", unit.Vehicle ? 'V' : 'M', unit.Name,
                                 unit.Pilot.empty() ? "-" : unit.Pilot, unit.Tons, unit.Required ? "required" : "-",
                                 unit.Campaign.has_value() ? CampaignText(*unit.Campaign) : std::string("-"));
        }

        return lines;
    }

    /// <summary>The force a run's file names (ForceLines).</summary>
    std::vector<MCSweepUnit> ReadForce(const std::filesystem::path& path)
    {
        std::ifstream file(path);
        std::vector<MCSweepUnit> units;

        for (std::string line; std::getline(file, line);)
        {
            if (!line.starts_with("unit\t"))
            {
                continue;
            }

            std::vector<std::string> fields;

            for (auto part : std::views::split(line, '\t'))
            {
                fields.emplace_back(part.begin(), part.end());
            }

            // A reference made before the MechWarriors' state was written has six fields.
            REQUIRE((fields.size() == ForceFields - 1 || fields.size() == ForceFields));
            units.push_back(MCSweepUnit{.Vehicle = fields[1] == "V",
                                        .Name = fields[2],
                                        .Pilot = fields[3] == "-" ? std::string() : fields[3],
                                        .Tons = std::stoi(fields[4]),
                                        .Required = fields[5] == "required",
                                        .Campaign = fields.size() == ForceFields && fields[6] != "-"
                                                        ? std::optional(ReadCampaignText(fields[6]))
                                                        : std::nullopt});
        }

        return units;
    }

    /// <summary>The sweep's mission, the folder its files go in and the seconds it plays at most, from the options.</summary>
    struct MCSweepSetup
    {
        std::string Mission;
        MCSweepPlay Play = MCSweepPlay::Coop;
        std::filesystem::path Out;
        std::string Port;
        float Cap = 0.0f;
        size_t Players = CoopPlayers;
        std::optional<std::string> Package;
    };

    /// <summary>Single player's reference file of <paramref name="setup"/>'s mission.</summary>
    std::filesystem::path ReferencePath(const MCSweepSetup& setup)
    {
        return setup.Out / std::format("{}-sp.txt", setup.Mission);
    }

    /// <summary>
    /// A run's file of <paramref name="kind"/> ("trace": MCSweepTrace's; "hits": MCSweepHits::Lines) from this game, the
    /// host's or single player's, or a guest's in its <paramref name="seat"/>: "mission-play[-guestN]-kind.txt".
    /// </summary>
    std::filesystem::path SweepRunFile(const MCSweepSetup& setup, std::optional<size_t> seat, std::string_view kind)
    {
        return setup.Out / std::format("{}-{}{}-{}.txt", setup.Mission, SweepPlayNames[static_cast<size_t>(setup.Play)],
                                       seat.has_value() ? std::format("-guest{}", *seat) : std::string(), kind);
    }

    /// <summary>
    /// The campaign master <paramref name="mission"/> is played in and its place there: the last, for one listed twice (DSC
    /// Raid's first, whose campaign starts at the second).
    /// </summary>
    std::pair<std::string_view, int32_t> MissionPlace(std::string_view mission)
    {
        for (const std::string_view master : CampaignMasters)
        {
            const std::vector<std::string> scenarios = CampaignScenarios(master);
            const auto found =
                std::ranges::find_if(scenarios | std::views::reverse,
                                     [mission](const std::string& scenario) { return SameName(scenario, mission); });

            if (found != scenarios.rend())
            {
                return {master, static_cast<int32_t>(scenarios.rend() - found) - 1};
            }
        }

        FAIL(std::format("{} is none of the campaigns' missions", mission));
        return {};
    }

    /// <summary>Frames until the campaign's briefing shows, no change of screen running.</summary>
    void PlayToBriefing(const std::function<void()>& frame)
    {
        MCTwoGames::PlayTo("the briefing", [] { return MCCampaignMenu::Shown() && !MCScreenChange::Running(); }, frame);
    }

    /// <summary>
    /// Seat <paramref name="seat"/>'s units of <paramref name="players"/>': the reference's force dealt in turn (unit i to
    /// seat i mod players), as many as the players at least (a unit each where the drop's weight gives fewer: 4-1).
    /// </summary>
    std::vector<MCSweepUnit> SeatUnits(std::span<const MCSweepUnit> force, size_t players, size_t seat)
    {
        std::vector<MCSweepUnit> units;
        const size_t count = std::max(force.size(), players);

        for (size_t unit = seat; unit < count; unit += players)
        {
            units.push_back(force[unit % force.size()]);
        }

        return units;
    }

    /// <summary>
    /// The four drop places of <paramref name="mission"/>'s first zone as co-op reads them (MCLogistics::GetCurrentMission),
    /// a lance's: single player reads only the slots its player may fill, and co-op's zone beside it (MCCoopBesideZone)
    /// is placed past all four (on 1-1, with two to fill, 71 world units further than past single player's).
    /// </summary>
    std::array<MCLogistics::DeploySlotInfo, MCLogistics::LanceSlots> CoopZonePlaces(std::string_view mission)
    {
        MCFitIniFile file;
        REQUIRE_EQ(file.Open(GamePath(MissionPath, mission, ".fit")), NO_ERR);
        REQUIRE_EQ(file.SeekBlock("DropZone0"), NO_ERR);
        std::array<MCLogistics::DeploySlotInfo, MCLogistics::LanceSlots> places{};

        for (size_t slot = 0; slot < places.size(); slot++)
        {
            places[slot].OffsetX = file.Read<float>(std::format("OffsetX{}", slot)).value_or(0.0f);
            places[slot].OffsetY = file.Read<float>(std::format("OffsetY{}", slot)).value_or(0.0f);
            places[slot].Rotation = file.Read<float>(std::format("Rotation{}", slot)).value_or(0.0f);
        }

        return places;
    }

    /// <summary>
    /// The split play's drop (MCSweepPlay::Split): each of the reference's units in the slot co-op's seat dealt it would
    /// fill, as single player's force (the seat's lance, in the order dealt), with the second lance's places where co-op
    /// drops a guest's: the mission's second zone, else beside its first (MCCoopBesideZone; single player has none
    /// there). Its units bought (or the mission's required ones), the drop's weight raised to them where the mission's
    /// gives less, as co-op's (4-1).
    /// </summary>
    /// <returns>The units and their slots, in turn; and the units' lines.</returns>
    std::pair<std::vector<std::pair<std::shared_ptr<MCLogPart>, size_t>>, std::vector<MCSweepUnit>> SplitDrop(
        MCCampaignScreen& screen, const MCSweepSetup& setup, std::span<const std::shared_ptr<MCLogPart>> required)
    {
        const std::vector<MCSweepUnit> force = ReadForce(ReferencePath(setup));
        REQUIRE(!force.empty());
        MCLogistics& logistics = *GlobalLog();

        if (logistics.ZoneMarks.Zones < 2)
        {
            // The first lance past the zones: a step beside it (MCCoopLancesBeside's lance 1 of one zone).
            const MCCoopLance beside =
                MCCoopBesideZone(logistics.DropZonePositions[0], CoopZonePlaces(setup.Mission), 1);
            logistics.DropZonePositions[1] = beside.Zone;
            logistics.DeploySlotPlacements[1] = beside.Places;
        }

        std::vector<std::pair<MCSweepUnit, size_t>> dealt;
        int32_t tons = 0;

        for (size_t seat = 0; seat < setup.Players; seat++)
        {
            const std::vector<MCSweepUnit> units = SeatUnits(force, setup.Players, seat);

            for (size_t place = 0; place < units.size(); place++)
            {
                const size_t slot = seat * MCDeploy::GroupSlots + place;
                logistics.LocalDropSlot[slot] = true;
                dealt.emplace_back(units[place], slot);
                tons += units[place].Tons;
            }
        }

        if (MaxDeployTonnage < tons)
        {
            std::cout << std::format("  the drop's weight raised from {} to {} tons, as co-op's\n", MaxDeployTonnage,
                                     tons);
            MaxDeployTonnage = tons;
        }

        std::vector<MCSweepUnit> bought;

        for (const auto& [unit, slot] : dealt)
        {
            if (!unit.Required)
            {
                bought.push_back(unit);
            }
        }

        const std::vector<std::shared_ptr<MCLogPart>> fielded = FieldUnits(screen, bought);
        std::vector<std::pair<std::shared_ptr<MCLogPart>, size_t>> drop;
        std::vector<MCSweepUnit> lines;
        size_t nextBought = 0;
        size_t nextRequired = 0;

        for (const auto& [unit, slot] : dealt)
        {
            REQUIRE(unit.Required ? nextRequired < required.size() : nextBought < fielded.size());
            drop.emplace_back(unit.Required ? required[nextRequired++] : fielded[nextBought], slot);
            lines.push_back(unit.Required ? unit : bought[nextBought++]);
            std::cout << std::format("  {} to slot {}\n", lines.back().Name, slot);
        }

        return {drop, lines};
    }

    /// <summary>
    /// Single player's reference: a new campaign (the expansion's for its missions) at the mission, saved there and
    /// loaded back as LOAD GAME loads a save; the force chosen and bought, dropped and played on the sweep's orders in the
    /// game's own frames, the dice set at the mission's start; its force, steps and result written for the co-op runs.
    /// The split play (MCSweepPlay::Split) drops the reference's force as co-op deals it (SplitDrop), its result in a file
    /// of its own.
    /// </summary>
    void SweepSinglePlayer(const MCSweepSetup& setup)
    {
        constexpr std::string_view StartSave = "coop-sweep-start";
        constexpr std::string_view JumpSave = "coop-sweep-jump";
        REQUIRE(MCTestGame::StartLogistics());
        MCTwoGames::PlayTo("the main menu", [] { return !MCScreenChange::Running(); }, FixedFrame);
        REQUIRE(!setup.Package.has_value() || MCFanCampaign::Change(setup.Package));
        const auto [master, index] = MissionPlace(setup.Mission);

        if (master == CampaignMasters[1])
        {
            MCMainMenuModel::NewCampaign(MCSaves::MCCampaign::Expansion);
        }
        else
        {
            NewCampaign();
        }

        PlayToBriefing(FixedFrame);

        if (index > 0)
        {
            REQUIRE_EQ(GlobalLog()->SaveCampaign(StartSave), 0);
            LastLogisticsMissionState = 0;
            REQUIRE_EQ(GlobalLog()->LoadCampaign(StartSave, ".sav", false, true), 0);
            GlobalLog()->CurrentMission = index;
            REQUIRE_EQ(GlobalLog()->SaveCampaign(JumpSave), 0);
            LastLogisticsMissionState = 0;
            REQUIRE_EQ(GlobalLog()->LoadCampaign(JumpSave, ".sav", false, true), 0);
            GlobalLog()->SetUpBriefingScreen();
            PlayToBriefing(FixedFrame);
        }

        REQUIRE_EQ(GlobalLog()->CurrentMission, index);
        REQUIRE(SameName(Mission()->Scenarios.at(static_cast<size_t>(Mission()->CurrentScenario)), setup.Mission));
        MCCampaignScreen& screen = MCRemadeTest::CampaignScreen(MCCampaignScreen::MCTab::Briefing);
        ResourcePoints = SweepMoney;
        StockEmptyStore();
        MCTestGame::StockStore(static_cast<int32_t>(SweepMostUnits));
        ShowFirstVariants();
        const int32_t weight = MaxDeployTonnage;
        const size_t slots = OpenSlots();
        auto [required, requiredLines] = RequiredUnits();
        int32_t requiredTons = 0;

        for (const MCSweepUnit& unit : requiredLines)
        {
            requiredTons += unit.Tons;
        }

        REQUIRE(required.size() < slots);
        std::vector<MCSweepUnit> force;

        if (setup.Play == MCSweepPlay::Split)
        {
            auto [drop, lines] = SplitDrop(screen, setup, required);
            force = std::move(lines);
            DropAndBegin(screen, drop, FixedFrame);
        }
        else
        {
            force = ChooseForce(screen, weight - requiredTons, slots - required.size());
            std::vector<std::shared_ptr<MCLogPart>> fielded = FieldUnits(screen, force);
            std::ranges::move(required, std::back_inserter(fielded));
            std::ranges::move(requiredLines, std::back_inserter(force));
            DropAndBegin(screen, fielded, FixedFrame);
        }

        MCPort::SeedRand(MissionDice);
        const auto wall = std::chrono::steady_clock::now();
        std::filesystem::create_directories(setup.Out);
        const MCSweepRun run =
            PlaySweep(FixedFrameUndrawn, setup.Cap, [] { return false; }, SweepRunFile(setup, std::nullopt, "trace"));
        const double seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - wall).count();
        MCTwoGames::Say(SweepRunFile(setup, std::nullopt, "hits"), run.Hits);
        MCTwoGames::Say(setup.Play == MCSweepPlay::Split ? setup.Out / std::format("{}-split.txt", setup.Mission)
                                                         : ReferencePath(setup),
                        std::format("mission {}\nplay {}\nweight {}\nslots {}\nsteps {}\nresult {}\ntime {:.0f}\n"
                                    "frames {}\nwall {:.0f}\nup {}\nelementals {}\ntrains {}\nwithdrawn {}\n{}",
                                    setup.Mission, SweepPlayNames[static_cast<size_t>(setup.Play)], weight, slots,
                                    StepsText(run.Steps), run.Result, run.Time, run.Frames, seconds, run.Up,
                                    run.Elementals, run.Trains, run.Withdrawn, ForceLines(force)));
    }
}

namespace
{
    /// <summary>The files a sweep's games signal by, beside the two-game tests' own: a guest's units and its outcome.</summary>
    constexpr std::string_view SweepGuestUnitsFile = "guest-units-{}";
    constexpr std::string_view SweepGuestOutcomeFile = "guest-outcome-{}";
    /// <summary>The line in a guest's outcome after which its Outcome comes.</summary>
    constexpr std::string_view SweepOutcomeLine = "outcome";
    /// <summary>The key of a guest's line of its trains' places (MCSweepTrains::Places), which the host compares.</summary>
    constexpr std::string_view SweepTrainPlacesKey = "train-places";

    /// <summary>
    /// A sweep's crash prints its call stack and where the program is loaded (atos -l symbolizes it) to the error
    /// stream, which the host's report of a guest shows: the Mac writes no crash report for these processes.
    /// </summary>
    void PrintStackOnCrash()
    {
#if defined(__APPLE__)
        constexpr int CrashStackDepth = 64;
        constexpr size_t CrashLineLength = 96;
        constexpr std::array CrashSignals = {SIGSEGV, SIGBUS, SIGILL, SIGFPE, SIGABRT};
        struct sigaction action{};
        // Returning from the handler (reset to the default by SA_RESETHAND) faults again, ending the process as before.
        action.sa_handler = [](int signal)
        {
            std::array<void*, CrashStackDepth> frames{};
            const int count = backtrace(frames.data(), CrashStackDepth);
            Dl_info info{};
            dladdr(reinterpret_cast<const void*>(&PrintStackOnCrash), &info);
            std::array<char, CrashLineLength> line{};
            const int length =
                std::snprintf(line.data(), line.size(), "crash: signal %d, loaded at %p\n", signal, info.dli_fbase);
            write(STDERR_FILENO, line.data(), static_cast<size_t>(std::max(length, 0)));
            backtrace_symbols_fd(frames.data(), count, STDERR_FILENO);
        };

        sigemptyset(&action.sa_mask);
        action.sa_flags = SA_RESETHAND;

        for (const int signal : CrashSignals)
        {
            sigaction(signal, &action, nullptr);
        }
#endif
    }

    /// <summary>
    /// The units seat <paramref name="seat"/> fields in <paramref name="setup"/>'s play: the reference's force dealt
    /// between the seats (SeatUnits); in the host's play (MCSweepPlay::Host) every one the host's, a guest's none.
    /// </summary>
    std::vector<MCSweepUnit> PlaySeatUnits(const MCSweepSetup& setup, std::span<const MCSweepUnit> force, size_t seat)
    {
        if (setup.Play == MCSweepPlay::Host)
        {
            return seat == 0 ? std::vector<MCSweepUnit>(force.begin(), force.end()) : std::vector<MCSweepUnit>();
        }

        return SeatUnits(force, setup.Players, seat);
    }

    /// <summary>The co-op force's tons, every seat's units together (PlaySeatUnits).</summary>
    int32_t CoopForceTons(const MCSweepSetup& setup, std::span<const MCSweepUnit> force)
    {
        int32_t tons = 0;

        for (size_t seat = 0; seat < setup.Players; seat++)
        {
            for (const MCSweepUnit& unit : PlaySeatUnits(setup, force, seat))
            {
                tons += unit.Tons;
            }
        }

        return tons;
    }

    /// <summary>
    /// The co-op briefing, this seat's <paramref name="units"/> bought and dropped (or none: ready without), and the
    /// mission's load: the drop's weight raised to the co-op force's <paramref name="forceTons"/> where the mission's gives
    /// less (SPEC-coop.md: 4-1's 15 tons, a unit each; stage 2 makes it the game's own).
    /// </summary>
    void IntoSweepCoop(std::vector<MCSweepUnit> units, int32_t forceTons)
    {
        PlayToBriefing(SweepFrame);
        MCCampaignScreen& screen = MCRemadeTest::CampaignScreen(MCCampaignScreen::MCTab::Briefing);
        ResourcePoints = SweepMoney;
        ShowFirstVariants();

        if (MaxDeployTonnage < forceTons)
        {
            std::cout << std::format("  the drop's weight raised from {} to {} tons, a unit each\n", MaxDeployTonnage,
                                     forceTons);
            MaxDeployTonnage = forceTons;
        }

        if (!units.empty())
        {
            const std::vector<std::shared_ptr<MCLogPart>> fielded = FieldUnits(screen, units);
            DropAndBegin(screen, fielded, SweepFrame);
            return;
        }

        // None to field (a guest in the host's play): ready with no drop, as BEGIN MISSION readies one (MCDeploy::Begin),
        // which a drop of no tons can't.
        screen.ChooseTab(MCCampaignScreen::MCTab::Briefing);
        SweepFrame();
        MCDeploy::SetLocked(true);
        MultiPlayer()->SendCoopDrop(0, 0, true);
        MultiPlayer()->SendReadyForBattle();
        MCTwoGames::PlayTo(
            "the mission", [] { return MultiPlayer()->InMission && Scenario() != nullptr && !Scenario()->StartingUp; },
            SweepFrame);
        CHECK(MCTestGuest::DialogText().empty());
    }

    /// <summary>
    /// The mission as co-op loads it (CheckCoopLoaded's, for any mission): its own units under the computer commanders,
    /// each where its number finds it; each player's lance (its commander's first group) as many units as its seat
    /// fields (the host's second group has the mission's held parts, WriteCoopHeldParts).
    /// </summary>
    void CheckSweepLoaded(const MCSweepSetup& setup, std::span<const MCSweepUnit> force)
    {
        CHECK(MCCoopIds::InForce());

        for (const auto& [partId, commander] : MissionComputerParts(setup.Mission))
        {
            MCTest::Scope part(std::format("the mission's unit {}", partId));
            const std::shared_ptr<MCMover> mover = GetMoverFromPartId(MCCoopIds::FromScript(partId));
            REQUIRE(mover != nullptr);
            CHECK_EQ(mover->GetCommanderId(), MCCoopIds::GameCommander(commander));
        }

        for (size_t player = 0; player < setup.Players; player++)
        {
            size_t units = 0;

            const int32_t lance = MCMover::FirstPartId + static_cast<int32_t>(player) * CommanderParts;

            for (int32_t partId = lance; partId < lance + MCMoverGroup::MaxMovers; partId++)
            {
                const std::shared_ptr<MCMover> mover = GetMoverFromPartId(partId);
                units += mover != nullptr && mover->GetCommanderId() == static_cast<int32_t>(player) ? 1 : 0;
            }

            CHECK_EQ(units, PlaySeatUnits(setup, force, player).size());
        }
    }

    /// <summary>A game's bytes and messages sent, by the player sent to (0 everyone), counted as they go.</summary>
    struct MCSweepTraffic
    {
        std::mutex Lock;
        std::map<uint32_t, uint64_t> Bytes;
        std::map<uint32_t, uint64_t> Messages;
    };

    /// <summary>From here on, this game's messages counted as they go (lost or held none).</summary>
    std::shared_ptr<MCSweepTraffic> CountTraffic()
    {
        auto traffic = std::make_shared<MCSweepTraffic>();
        MultiPlayer()->SessionManager->SendFault = [traffic](uint32_t to, std::span<const uint8_t> message)
        {
            std::scoped_lock lock(traffic->Lock);
            traffic->Bytes[to] += message.size();
            traffic->Messages[to]++;
            return MCSessionManager::MCSendFault{};
        };

        return traffic;
    }

    /// <summary>This game's updates at the internet's periods, as a game off a LAN sends them.</summary>
    void UseInternetRates()
    {
        MCMultiPlayer& game = *MultiPlayer();
        game.MoverUpdateFrequency = InternetMoverSeconds;
        game.WorldStateUpdateFrequency = InternetWorldStateSeconds;
        game.TurretUpdateFrequency = InternetTurretSeconds;
    }

    /// <summary>A run's play after the load: lost and late messages, or the traffic counted at the internet's rates.</summary>
    std::shared_ptr<MCSweepTraffic> StartSweepPlay(MCSweepPlay play, uint32_t seed)
    {
        if (play == MCSweepPlay::Lossy)
        {
            MakeLossy(seed, SweepLostPercent);
            SweepKeepsPace = true;
        }

        if (play != MCSweepPlay::Traffic)
        {
            return nullptr;
        }

        UseInternetRates();
        return CountTraffic();
    }

    /// <summary>The traffic's lines: every player sent to (0 everyone), its bytes and messages, over the seconds played.</summary>
    std::string TrafficLines(const std::shared_ptr<MCSweepTraffic>& traffic, float seconds)
    {
        if (traffic == nullptr)
        {
            return {};
        }

        std::scoped_lock lock(traffic->Lock);
        std::string lines = std::format("seconds {:.1f}\n", seconds);

        for (const auto& [to, bytes] : traffic->Bytes)
        {
            lines += std::format("sent-to-{} {} {}\n", to, bytes, traffic->Messages[to]);
        }

        return lines;
    }

    /// <summary>The lines of an Outcome a capped run's games compare: its objectives' steps and its result.</summary>
    std::string StepLines(std::string_view outcome)
    {
        std::string lines;

        for (auto part : std::views::split(outcome, '\n'))
        {
            const std::string_view line(part.begin(), part.end());

            if (line.starts_with("objective ") || line.starts_with("result "))
            {
                lines += std::string(line) + "\n";
            }
        }

        return lines;
    }

    /// <summary>
    /// The guest's game of a sweep's co-op run in seat <paramref name="seat"/>: joins the host's room, fields its share of
    /// single player's force, plays the mission on the sweep's orders and says what it asked for, its traffic and its
    /// outcome.
    /// </summary>
    void SweepGuest(const MCSweepSetup& setup, const std::filesystem::path& folder, size_t seat)
    {
        MCTwoGames::HostEnded = folder / CoopHostEndedSignal;
        MCTwoGames::KeepInStep(folder, SweepNames[seat]);
        const std::vector<MCSweepUnit> force = ReadForce(ReferencePath(setup));
        REQUIRE(!force.empty());
        REQUIRE(MCTestGame::StartLogistics());
        MCTestGuest::OpenLan();
        MCTwoGames::PlayTo(
            "the host's room", [&folder] { return std::filesystem::exists(folder / CoopHostingSignal); }, SweepFrame);
        MCTestGuest::JoinFromLan(setup.Port, SweepNames[seat]);
        IntoSweepCoop(PlaySeatUnits(setup, force, seat), CoopForceTons(setup, force));
        CheckSweepLoaded(setup, force);
        MCTwoGames::Say(folder / std::vformat(SweepGuestUnitsFile, std::make_format_args(seat)), UnitsSeen());
        const std::shared_ptr<MCSweepTraffic> traffic =
            StartSweepPlay(setup.Play, GuestSeed + static_cast<uint32_t>(seat));
        MCPort::SeedRand(MissionDice);
        const float from = ScenarioTime;
        const MCSweepRun run = PlaySweep(
            SweepFrame, setup.Cap, [] { return std::filesystem::exists(MCTwoGames::HostEnded); },
            SweepRunFile(setup, seat, "trace"));
        MCTwoGames::Say(SweepRunFile(setup, seat, "hits"), run.Hits);
        const MCMultiPlayer::MCCoopCheck check =
            MultiPlayer() != nullptr ? MultiPlayer()->CoopCheck : MCMultiPlayer::MCCoopCheck{};
        MCTwoGames::Say(folder / std::vformat(SweepGuestOutcomeFile, std::make_format_args(seat)),
                        std::format("asked {}\nreported {}\ntime {:.0f}\nelementals {}\ntrains {}\nwithdrawn {}\n{} "
                                    "{}\n{}{}\n",
                                    check.Asked, check.Reported ? 1 : 0, run.Time, run.Elementals, run.Trains,
                                    run.Withdrawn, SweepTrainPlacesKey, run.TrainPlaces,
                                    TrafficLines(traffic, run.Time - from), SweepOutcomeLine) +
                            Outcome(MCScriptedRun{.Steps = run.Steps, .Result = run.Result}));
    }

    /// <summary>
    /// The host's game of a sweep's co-op run: the guests' games (this test in their roles) joining its room on the
    /// loopback, the mission's co-op room, single player's force dealt between the seats, the mission played on the
    /// sweep's orders; its games' ends compared with each other and with single player's, written to the out folder.
    /// </summary>
    void SweepHost(const MCSweepSetup& setup)
    {
        REQUIRE(std::filesystem::exists(ReferencePath(setup)));
        std::map<std::string, std::string> reference = ReadKeyed(ReferencePath(setup));
        const std::vector<MCSweepUnit> force = ReadForce(ReferencePath(setup));
        REQUIRE(!force.empty());
        MCScratchFolder folder("mc_tests_coop_sweep", setup.Port);
        std::vector<std::unique_ptr<MCTestGuest::PeerProcess>> guests;

        // Before this game opens its sockets, which the peers would hold too. Each guest's orders aim as the host's.
        for (size_t seat = 1; seat < setup.Players; seat++)
        {
            std::vector<std::pair<std::string, std::string>> options{
                {std::string(SweepGuestOption), MCFileSystem::ToUtf8(folder.Path())},
                {std::string(SweepSeatOption), std::to_string(seat)},
                {std::string(SweepSpeedOption), std::to_string(static_cast<int32_t>(SweepPace))},
                {std::string(SweepLossOption), std::to_string(SweepLostPercent)}};

            if (SweepAimsAtTrain)
            {
                options.emplace_back(SweepAimOption, SweepAimTrain);
            }

            if (SweepMends)
            {
                options.emplace_back(SweepMendedOption, "1");
            }

            guests.push_back(
                std::make_unique<MCTestGuest::PeerProcess>(SweepNames[seat], std::move(options), SweepPeerLife));
        }

        struct MCHostEnd
        {
            std::filesystem::path Signal;
            ~MCHostEnd() { std::ofstream(Signal).put('1'); }
        } const ended{folder.Path() / CoopHostEndedSignal};
        const auto guestEnded = [&guests]
        { return std::ranges::any_of(guests, [](const auto& guest) { return guest->Ended(); }); };

        MCTwoGames::KeepInStep(folder.Path(), SweepNames[0]);
        REQUIRE(MCTestGame::StartLogistics());
        MCTestGuest::OpenLan();
        MCTestGuest::HostFromLan(std::format("127.0.0.1:{}", setup.Port), SweepNames[0], CoopGameName,
                                 static_cast<int32_t>(setup.Players));
        MCTwoGames::PlayTo("the room", MCTestGuest::InRoom, SweepFrame);
        std::ofstream(folder.Path() / CoopHostingSignal).put('1');
        std::vector<uint32_t> ids;

        for (size_t seat = 1; seat < setup.Players; seat++)
        {
            const std::string_view name = SweepNames[seat];
            MCTwoGames::PlayTo(
                std::format("{} in the room", name),
                [name, &guestEnded] { return MCTestGuest::PlayerNamed(name) != nullptr || guestEnded(); }, SweepFrame);
            REQUIRE(MCTestGuest::PlayerNamed(name) != nullptr);
            ids.push_back(MCTestGuest::PlayerNamed(name)->Id);
        }

        MCSessionManager& manager = *MultiPlayer()->SessionManager;
        MCTwoGames::PlayTo(
            "the guests in the room",
            [&]
            {
                const std::shared_ptr<MCFidpGroup> everyone = manager.GetGroup(MultiPlayer()->AllPlayerGroupID);
                return everyone != nullptr &&
                       std::ranges::all_of(
                           ids, [&everyone](uint32_t id)
                           { return MCTestGuest::RoomShowsReady(id) && std::ranges::contains(everyone->Players, id); });
            },
            SweepFrame);

        MCRoomModel& room = GlobalLog()->Room;
        room.Assign(manager.MyPlayerID, 1, 0);

        for (size_t seat = 1; seat < setup.Players; seat++)
        {
            room.Assign(ids[seat - 1], 1, static_cast<int32_t>(seat));
        }

        REQUIRE(MCCoopPackages::Lay(setup.Package));
        REQUIRE(room.ChooseCoopMission(setup.Mission));
        MCTwoGames::PlayTo(
            "the mission's data check", [&room] { return room.CanStart && MCTestGuest::DialogText().empty(); },
            SweepFrame);
        CHECK_EQ(MultiPlayer()->RoomNeeds.Features, setup.Package.has_value() ? MCCoopPackageNeeds : MCCoopNeeds);
        const MCGuiHandle<MCRoomScreen> screen = RoomScreen();
        REQUIRE(screen);
        MCTwoGames::PlayTo("BEGIN PLANNING", [&screen] { return screen->Seen().CanBegin; }, SweepFrame);
        screen->PressBegin();

        IntoSweepCoop(PlaySeatUnits(setup, force, 0), CoopForceTons(setup, force));
        CheckSweepLoaded(setup, force);
        // The battle starts at once, as single player's does: the guests' units are compared after it, with the host's at
        // its start (waiting for them first started it frames later, each run its own number).
        const std::string seen = UnitsSeen();
        const std::shared_ptr<MCSweepTraffic> traffic = StartSweepPlay(setup.Play, HostSeed);
        MCPort::SeedRand(MissionDice);
        const float from = ScenarioTime;
        const auto wall = std::chrono::steady_clock::now();
        const MCSweepRun run = PlaySweep(SweepFrame, setup.Cap, guestEnded, SweepRunFile(setup, std::nullopt, "trace"));
        const double seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - wall).count();
        MCTwoGames::Say(SweepRunFile(setup, std::nullopt, "hits"), run.Hits);

        for (size_t seat = 1; seat < setup.Players; seat++)
        {
            const std::filesystem::path units =
                folder.Path() / std::vformat(SweepGuestUnitsFile, std::make_format_args(seat));
            const MCTestGuest::PeerProcess& guest = *guests[seat - 1];
            MCTwoGames::PlayTo(
                std::format("{}'s units", SweepNames[seat]),
                [&units, &guest] { return std::filesystem::exists(units) || guest.Ended(); }, SweepFrame);
            CHECK_EQ(WordsSaid(units), seen);
        }

        const std::string ours = Outcome(MCScriptedRun{.Steps = run.Steps, .Result = run.Result});
        // A reference without single player's end (a test's stand-in, its force alone) isn't compared: "as-sp -".
        const bool compared = reference.contains("result");
        const bool asSinglePlayer =
            StepsText(run.Steps) == reference["steps"] && std::to_string(run.Result) == reference["result"];
        std::string lines = std::format(
            "mission {}\nplay {}\nplayers {}\nsteps {}\nresult {}\ntime {:.0f}\nframes {}\nwall {:.0f}\n"
            "up {}\nelementals {}\ntrains {}\nwithdrawn {}\nsp-steps {}\nsp-result {}\nsp-time {}\nsp-up {}\n"
            "sp-elementals {}\nsp-trains {}\nsp-withdrawn {}\nas-sp {}\n",
            setup.Mission, SweepPlayNames[static_cast<size_t>(setup.Play)], setup.Players, StepsText(run.Steps),
            run.Result, run.Time, run.Frames, seconds, run.Up, run.Elementals, run.Trains, run.Withdrawn,
            reference["steps"], reference["result"], reference["time"], reference["up"], reference["elementals"],
            reference["trains"], reference["withdrawn"], !compared ? "-" : (asSinglePlayer ? "yes" : "no"));
        lines += TrafficLines(traffic, run.Time - from);
        lines += std::format("host-id {}\n", manager.MyPlayerID);

        for (size_t seat = 1; seat < setup.Players; seat++)
        {
            lines += std::format("guest{}-id {}\n", seat, ids[seat - 1]);
        }

        bool guestsAsked = false;
        bool guestsDiffered = false;

        for (size_t seat = 1; seat < setup.Players; seat++)
        {
            const std::filesystem::path said =
                folder.Path() / std::vformat(SweepGuestOutcomeFile, std::make_format_args(seat));
            const MCTestGuest::PeerProcess& guest = *guests[seat - 1];
            MCTwoGames::PlayTo(
                std::format("{}'s outcome", SweepNames[seat]),
                [&said, &guest] { return std::filesystem::exists(said) || guest.Ended(); }, SweepFrame);
            std::istringstream file(WordsSaid(said));
            std::string theirs;
            std::string head;

            std::string theirPlaces;

            for (std::string line; std::getline(file, line) && line != SweepOutcomeLine;)
            {
                // Its trains' places are compared here, not written out.
                if (line.starts_with(std::format("{} ", SweepTrainPlacesKey)))
                {
                    theirPlaces = line.substr(SweepTrainPlacesKey.size() + 1);
                    continue;
                }

                head += std::format("guest{}-{}\n", seat, line);
            }

            head += std::format("guest{}-trains-apart {}\n", seat, TrainsApart(run.TrainPlaces, theirPlaces));
            head += std::format("guest{}-trains-end {}\n", seat, TrainCarsAtEnd(run.TrainPlaces, theirPlaces));

            theirs.assign(std::istreambuf_iterator<char>(file), {});
            // A mission that ended ends alike on every game, every unit's state the host's (resent before the end); one
            // capped mid-play compares its objectives and result.
            const bool same = run.Result != 0 ? theirs == ours : StepLines(theirs) == StepLines(ours);
            lines += head + std::format("guest{}-same {}\n", seat, same ? "yes" : "no");
            guestsAsked = guestsAsked || !head.contains(std::format("guest{}-asked 0\n", seat));
            guestsDiffered = guestsDiffered || !same;
            CHECK(same);

            if (!same)
            {
                std::cout << std::format("  {}'s outcome:\n{}  ours:\n{}", SweepNames[seat], theirs, ours);
            }
        }

        std::cout << lines;
        MCTwoGames::Say(setup.Out / std::format("{}-{}{}.txt", setup.Mission,
                                                SweepPlayNames[static_cast<size_t>(setup.Play)],
                                                setup.Play == MCSweepPlay::Traffic ? std::format("-{}p", setup.Players)
                                                                                   : std::string()),
                        lines);

        if (setup.Play != MCSweepPlay::Traffic && compared)
        {
            CHECK(asSinglePlayer);
        }

        if (setup.Play == MCSweepPlay::Coop || setup.Play == MCSweepPlay::Host)
        {
            CHECK(!guestsAsked);
        }

        for (const std::unique_ptr<MCTestGuest::PeerProcess>& guest : guests)
        {
            CHECK(guest->Passed(guestsAsked || guestsDiffered));
        }
    }
}

/// <summary>
/// Tool (Redux HD; the workspace's SPEC-coop.md, "Done means": a sweep outside the suite): <c>--coop-sweep
/// &lt;mission&gt;</c> plays one of the campaigns' missions on the sweep's orders (the same for every mission: fight
/// what's near, capture what the script makes capturable, make for the objectives' places it sets, then hunt the
/// enemy's units and buildings; boxed in, burn out through the forest, as 1-2's briefing has the player do), capped at
/// <c>--coop-sweep-seconds</c> of the mission (1500), as <c>--coop-sweep-play</c> says: <c>sp</c> single player's
/// reference (written to <c>--coop-sweep-out</c>'s <c>&lt;mission&gt;-sp.txt</c>: its force, objectives' steps and
/// result), <c>coop</c> two games on the loopback (<c>--coop-sweep-port</c>, 29063) fielding the reference's force
/// between them, <c>lossy</c> the same with lost and late messages (<c>--coop-sweep-loss</c> percent lost, 10),
/// <c>traffic</c> with <c>--coop-sweep-players</c> (2 or 3) at the internet's update rates, counting each game's bytes,
/// <c>host</c> co-op clean with every unit the host's
/// (single player's drop, no order through another game), <c>split</c> single player with the reference's force dropped
/// as co-op deals it between two seats; its games paced at <c>--coop-sweep-speed</c> (4) times the game's own; with
/// <c>--coop-sweep-aim train</c> its orders shoot the train off its rails once near it before anything else, with
/// <c>--coop-sweep-lag frames</c> (split only) its second lance's taken that many frames late, as a co-op host takes a
/// guest's, or with <c>--coop-sweep-lag-from file</c> when a co-op host took each (SweepLagFromOption); with
/// <c>--coop-sweep-package id</c> the mission is a fan campaign's, of that package in the game folder; with
/// <c>--coop-sweep-mended 1</c> the players' units are mended every frame, their enemies' armor gone
/// (SweepMendedOption). A co-op
/// run writes <c>&lt;mission&gt;-&lt;play&gt;.txt</c> there and checks that its games end alike and as single player's
/// did. Every run writes each game's trace and hits there (MCSweepTrace, MCSweepHits: "mission-play[-guestN]-trace.txt"
/// and "-hits.txt"), each unit in every frame of <c>--coop-sweep-detail from-to</c>'s seconds.
/// </summary>
TEST_CASE_ISOLATED(SweepTestName)
{
    const std::optional<std::string_view> mission = MCTest::Option(SweepOption);

    if (!mission.has_value() || !MCTestGame::Available())
    {
        return;
    }

    PrintStackOnCrash();
    MCSweepSetup setup{.Mission = std::string(*mission),
                       .Play = SweepPlayNamed(MCTest::Option(SweepPlayOption).value_or("coop")),
                       .Port = std::string(MCTest::Option(SweepPortOption).value_or(SweepDefaultPort)),
                       .Cap = static_cast<float>(SweepDefaultSeconds)};
    std::ranges::transform(setup.Mission, setup.Mission.begin(),
                           [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    const std::optional<std::string_view> out = MCTest::Option(SweepOutOption);
    REQUIRE(out.has_value());
    setup.Out = MCFileSystem::FromUtf8(*out);
    setup.Package = MCTest::Option(SweepPackageOption).transform([](std::string_view id) { return std::string(id); });

    if (const std::optional<std::string_view> seconds = MCTest::Option(SweepSecondsOption); seconds.has_value())
    {
        int32_t cap = 0;
        std::from_chars(seconds->data(), seconds->data() + seconds->size(), cap);
        REQUIRE(cap > 0);
        setup.Cap = static_cast<float>(cap);
    }

    if (const std::optional<std::string_view> players = MCTest::Option(SweepPlayersOption); players.has_value())
    {
        std::from_chars(players->data(), players->data() + players->size(), setup.Players);
        REQUIRE((setup.Players == 2 || setup.Players == 3));
    }

    SweepPace = SweepSpeed;

    if (const std::optional<std::string_view> speed = MCTest::Option(SweepSpeedOption); speed.has_value())
    {
        int32_t pace = 0;
        std::from_chars(speed->data(), speed->data() + speed->size(), pace);
        REQUIRE(pace > 0);
        SweepPace = static_cast<float>(pace);
    }

    SweepLostPercent = LossyLostPercent;

    if (const std::optional<std::string_view> loss = MCTest::Option(SweepLossOption); loss.has_value())
    {
        constexpr int32_t AllLost = 100;
        SweepLostPercent = -1;
        std::from_chars(loss->data(), loss->data() + loss->size(), SweepLostPercent);
        REQUIRE((SweepLostPercent >= 0 && SweepLostPercent <= AllLost));
    }

    const std::optional<std::string_view> aim = MCTest::Option(SweepAimOption);
    REQUIRE((!aim.has_value() || *aim == SweepAimTrain));
    SweepAimsAtTrain = aim.has_value();
    SweepMends = MCTest::Option(SweepMendedOption).has_value();
    SweepLagFrames = 0;
    SweepLagged.clear();
    SweepTaken.clear();
    SweepTakenNext.clear();

    if (const std::optional<std::string_view> lag = MCTest::Option(SweepLagOption); lag.has_value())
    {
        std::from_chars(lag->data(), lag->data() + lag->size(), SweepLagFrames);
        REQUIRE(SweepLagFrames > 0);
        REQUIRE(setup.Play == MCSweepPlay::Split);
    }

    if (const std::optional<std::string_view> from = MCTest::Option(SweepLagFromOption); from.has_value())
    {
        REQUIRE(SweepLagFrames == 0);
        REQUIRE(setup.Play == MCSweepPlay::Split);
        ReadTakenOrders(MCFileSystem::FromUtf8(*from));
    }

    if (setup.Play == MCSweepPlay::Single || setup.Play == MCSweepPlay::Split)
    {
        SweepSinglePlayer(setup);
        return;
    }

    if (const std::optional<std::string_view> folder = MCTest::Option(SweepGuestOption); folder.has_value())
    {
        const std::optional<std::string_view> seat = MCTest::Option(SweepSeatOption);
        REQUIRE(seat.has_value());
        size_t number = 0;
        std::from_chars(seat->data(), seat->data() + seat->size(), number);
        REQUIRE((number >= 1 && number < setup.Players));
        SweepGuest(setup, MCFileSystem::FromUtf8(*folder), number);
        return;
    }

    SweepHost(setup);
}

/// <summary>
/// Port-only (Redux HD; the workspace's SPEC-coop.md, "Drift"): two games play 5-1's first seconds in co-op on the
/// sweep's orders (its tool, in a process of its own): the five enemy vehicles their brains shut down at about 7 s
/// reach the guest's game as the host's sends them (MCMultiPlayer::SendCoopChanges), and the guest's drift check asks
/// for nothing. 1998's updates don't carry a shutdown: the 6 Dec sweep's guest asked for all five at 10.7 s.
/// </summary>
TEST_CASE_ISOLATED("game: two games play 5-1's start in co-op, the brains' shutdowns on the guest without asking")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    const MCScratchFolder folder("mc_tests_coop_shutdowns", ShutdownsPort);
    std::ofstream(folder.Path() / std::format("{}-sp.txt", ShutdownsMission)) << ShutdownsReference;
    const auto [passed, output] =
        MCTest::StartPeer(SweepTestName, {{std::string(SweepOption), std::string(ShutdownsMission)},
                                          {std::string(SweepPlayOption), "coop"},
                                          {std::string(SweepOutOption), MCFileSystem::ToUtf8(folder.Path())},
                                          {std::string(SweepPortOption), std::string(ShutdownsPort)},
                                          {std::string(SweepSecondsOption), std::string(ShutdownsSeconds)}})
            .get();

    if (!passed)
    {
        std::cout << "  the sweep's process:\n" << output;
    }

    CHECK(passed);
    const std::map<std::string, std::string> result =
        ReadKeyed(folder.Path() / std::format("{}-coop.txt", ShutdownsMission));
    REQUIRE(result.contains("guest1-asked"));
    CHECK_EQ(result.at("guest1-asked"), std::string("0"));
}

namespace
{
    /// <summary>
    /// The Elementals' tests' runs (the workspace's SPEC-coop.md, "Who decides what"): 2-4 (mis0204), the campaigns'
    /// mission whose Elementals jump, are hit and die in single player's sweep run; its reference (7 Dec's sweep's: its
    /// force and end); each test's host port.
    /// </summary>
    constexpr std::string_view ElementalsMission = "mis0204";
    constexpr std::string_view ElementalsForce = "unit\tM\tATLAS\tHAWK\t100\t-\nunit\tM\tATLAS\tBEAST\t100\t-\n"
                                                 "unit\tM\tATLAS\tHUNTER\t100\t-\nunit\tM\tATLAS\tLYNX\t100\t-\n";
    constexpr std::string_view ElementalsEnd = "steps 0:2\nresult 1\ntime 441\n";
    constexpr std::string_view ElementalsPort = "29065";
    /// <summary>
    /// The lossy test's run: at the game's own pace (at the sweep's, four times it, the resends' wait on the clock is a
    /// quarter of the game's, and a message lost four or five times running drops the guest: the sweep's finding 11),
    /// for the mission's first 55 s, by when the host's Elementals have jumped and died (7 Dec: 4 dead at 50 s); its end
    /// there (no objective done), its port.
    /// </summary>
    constexpr std::string_view ElementalsLossySpeed = "1";
    constexpr std::string_view ElementalsLossySeconds = "55";
    constexpr std::string_view ElementalsLossyEnd = "steps -\nresult 0\n";
    constexpr std::string_view ElementalsLossyPort = "29066";
    /// <summary>What an Elementals line counts (MCSweepElementals::Line), after the mission's number.</summary>
    constexpr std::array<std::string_view, 3> ElementalCountNames = {"moved", "jumped", "dead"};

    /// <summary>
    /// An Elementals or trains line's counts by name ("moved 8" as moved: 8); the mission's number of them as "of".
    /// </summary>
    std::map<std::string, int32_t, std::less<>> SweepCounts(std::string_view line)
    {
        std::map<std::string, int32_t, std::less<>> counts;
        std::string name = "of";

        for (auto part : std::views::split(line, ' '))
        {
            const std::string_view word(part.begin(), part.end());
            int32_t number = 0;

            if (std::from_chars(word.data(), word.data() + word.size(), number).ec == std::errc{})
            {
                counts[name] = number;
            }
            else
            {
                name = word;
            }
        }

        return counts;
    }

    /// <summary>
    /// Plays 2-4 in co-op on the sweep's orders (its tool, in a process of its own) with <paramref name="options"/>
    /// (its play, port, pace, cap), single player's reference ending as <paramref name="end"/> says: the guest's game
    /// loads it, and its Elementals move, jump and die as the host's do, the games' ends alike.
    /// </summary>
    /// <returns>The run's file's lines by key.</returns>
    std::map<std::string, std::string> PlayElementals(std::string_view play, std::string_view end,
                                                      std::vector<std::pair<std::string, std::string>> options)
    {
        const MCScratchFolder folder("mc_tests_coop_elementals", play);
        std::ofstream(folder.Path() / std::format("{}-sp.txt", ElementalsMission))
            << std::format("mission {}\nplay sp\n{}", ElementalsMission, end) << ElementalsForce;
        options.insert(options.end(), {{std::string(SweepOption), std::string(ElementalsMission)},
                                       {std::string(SweepPlayOption), std::string(play)},
                                       {std::string(SweepOutOption), MCFileSystem::ToUtf8(folder.Path())}});
        const auto [passed, output] = MCTest::StartPeer(SweepTestName, std::move(options)).get();

        if (!passed)
        {
            std::cout << "  the sweep's process:\n" << output;
        }

        CHECK(passed);
        std::map<std::string, std::string> result =
            ReadKeyed(folder.Path() / std::format("{}-{}.txt", ElementalsMission, play));
        REQUIRE(result.contains("elementals"));
        REQUIRE(result.contains("guest1-elementals"));
        const auto host = SweepCounts(result.at("elementals"));
        const auto guest = SweepCounts(result.at("guest1-elementals"));
        std::cout << std::format("  Elementals: the host's {}, the guest's {}\n", result.at("elementals"),
                                 result.at("guest1-elementals"));

        for (const std::string_view name : ElementalCountNames)
        {
            REQUIRE(host.contains(name));
            REQUIRE(guest.contains(name));
            CHECK(host.find(name)->second > 0);
            CHECK(guest.find(name)->second > 0);
        }

        CHECK_EQ(result.at("guest1-same"), std::string("yes"));
        return result;
    }
}

/// <summary>
/// Port-only (Redux HD; the workspace's SPEC-coop.md, "Who decides what"): two games play 2-4 in co-op on the sweep's
/// orders to its end: the guest's game loads the mission's Elementals (1998's multiplayer had no network control for
/// them, and a guest's game crashed at the load), and on both games they move, jump, are hit and die as the host's
/// decide; the games end alike (every unit's state, so the same digests) and as single player does, the guest's drift
/// check asking for nothing.
/// </summary>
TEST_CASE_ISOLATED("game: two games play 2-4 in co-op, the guest's Elementals moving, jumping and dying as the host's")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    const std::map<std::string, std::string> result =
        PlayElementals("coop", ElementalsEnd, {{std::string(SweepPortOption), std::string(ElementalsPort)}});
    const auto host = SweepCounts(result.at("elementals"));
    const auto guest = SweepCounts(result.at("guest1-elementals"));
    CHECK(result.at("result") != "0");
    CHECK_EQ(result.at("guest1-asked"), std::string("0"));
    // Hit and living on: a guest's game takes two hits in one update where the host's took them frames apart, so only
    // whether some were is compared.
    CHECK(host.find("hit")->second > 0);
    CHECK(guest.find("hit")->second > 0);
    CHECK_EQ(guest.find("dead")->second, host.find("dead")->second);
}

/// <summary>
/// Port-only (Redux HD; the workspace's SPEC-coop.md, "Drift"): two games play 2-4's first 55 s in co-op, at the game's
/// own pace, with one in ten of each game's messages lost and one in five late: the guest's Elementals still move, jump
/// and die as the host's, and the games stand alike at the end.
/// </summary>
TEST_CASE_ISOLATED(
    "game: two games play 2-4 in co-op with lost and late messages, the guest's Elementals as the host's")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    PlayElementals("lossy", ElementalsLossyEnd,
                   {{std::string(SweepPortOption), std::string(ElementalsLossyPort)},
                    {std::string(SweepSpeedOption), std::string(ElementalsLossySpeed)},
                    {std::string(SweepSecondsOption), std::string(ElementalsLossySeconds)}});
}

namespace
{
    /// <summary>
    /// The trains' tests' runs (the workspace's SPEC-coop.md, "Who decides what"): 2-5 (mis0205, "Destroy Supply
    /// Train"), whose train sets off at 17 s. The lossless test's orders aim at it once the force has fought its way to
    /// it (SweepAimTrain): 7 Dec, it turned on the second car at 203-213 s and shot it off its rails at 230-242 s in
    /// four runs, three side by side, the nine behind off with it and the lead running on; on the sweep's own orders
    /// the escorts came first, and since the enemy's pilots answer their attackers (c9-9) the train wasn't reached by
    /// 360 s under the suite's load. Its first 360 s, its reference a stand-in for single player's, the sweep's force
    /// with no end to compare: how the battle ends isn't the test's (8 Dec, a run's force fell at 342 s, its train
    /// alike on both games); each test's host port.
    /// </summary>
    constexpr std::string_view TrainsMission = "mis0205";
    constexpr std::string_view TrainsForce = "unit\tM\tCENTURION\tHAWK\t55\t-\nunit\tM\tCENTURION\tBEAST\t55\t-\n"
                                             "unit\tM\tCENTURION\tHUNTER\t55\t-\nunit\tM\tCENTURION\tLYNX\t55\t-\n";
    constexpr std::string_view TrainsSeconds = "360";
    /// <summary>A trains test given <c>--coop-sweep-port</c> hosts there instead (the test run beside a suite).</summary>
    constexpr std::string_view TrainsPort = "29072";
    /// <summary>
    /// The lossy test's run: at the game's own pace (the sweep's finding 11), for the mission's first 60 s, the train's
    /// first 43 s on the move (its derailing, minutes later, the lossless test's and the sweep's); its port.
    /// </summary>
    constexpr std::string_view TrainsLossySpeed = "1";
    constexpr std::string_view TrainsLossySeconds = "60";
    constexpr std::string_view TrainsLossyPort = "29068";
    /// <summary>What a trains line counts (MCSweepTrains::Line), after the mission's number of cars.</summary>
    constexpr std::array<std::string_view, 5> TrainCountNames = {"moved", "hit", "derailed", "dead", "wrecked"};
    /// <summary>What the lossless run sees happen on both games: the train moves, is hit, leaves its rails, a car dies.</summary>
    constexpr std::array<std::string_view, 4> TrainSeenNames = {"moved", "hit", "derailed", "dead"};
    /// <summary>What the lossy run sees by its end: the train on the move.</summary>
    constexpr std::array<std::string_view, 1> TrainLossySeenNames = {"moved"};
    /// <summary>
    /// The most, in meters, a guest's car standing at the lossless run's last note of their places (TrainCarsAtEnd) may
    /// stand from the host's: the host's place sent with each car's change. A car still running isn't measured: a guest's
    /// train sets off when the host's order reaches it and runs on by itself, its place a snapshot of the host's, not
    /// reckoned forward, as far ahead or behind as the two games' mission clocks are apart. A busy machine slips them
    /// apart (8 Dec, a loaded suite: the lead car, left on its rails, 6.8 m behind the host's), and how many cars a
    /// battle shoots off, the lead's with them or not, decided whether one ran at the end.
    /// </summary>
    constexpr double TrainsMostApartMeters = 1.0;

    /// <summary>Two games' train cars at the end, as TrainCarsAtEnd's line says them.</summary>
    struct MCTrainCarsAtEnd
    {
        /// <summary>The host's cars, a letter each (CarRunning, CarStanding, CarGone).</summary>
        std::string Host;
        /// <summary>The guest's.</summary>
        std::string Guest;
        /// <summary>The most a car standing on both stands from itself, in meters.</summary>
        double StandingApart = 0.0;

        /// <summary>How many cars stand on both games.</summary>
        size_t StandingOnBoth() const
        {
            size_t standing = 0;

            for (size_t car = 0; car < Host.size() && car < Guest.size(); car++)
            {
                standing += Host[car] == CarStanding && Guest[car] == CarStanding ? 1 : 0;
            }

            return standing;
        }
    };

    /// <summary>A TrainCarsAtEnd line read back; none when it says the games had no notes alike.</summary>
    std::optional<MCTrainCarsAtEnd> ReadTrainCarsAtEnd(std::string_view line)
    {
        constexpr std::string_view HostKey = ", host ";
        constexpr std::string_view GuestKey = ", guest ";
        constexpr std::string_view StandingKey = ", standing ";
        const size_t host = line.find(HostKey);
        const size_t guest = line.find(GuestKey);
        const size_t standing = line.find(StandingKey);

        if (host == std::string_view::npos || guest == std::string_view::npos || standing == std::string_view::npos ||
            host > guest || guest > standing)
        {
            return std::nullopt;
        }

        MCTrainCarsAtEnd end{.Host = std::string(line.substr(host + HostKey.size(), guest - host - HostKey.size())),
                             .Guest =
                                 std::string(line.substr(guest + GuestKey.size(), standing - guest - GuestKey.size()))};
        // strtod: from_chars reads no doubles on the macOS the build targets.
        const std::string meters(line.substr(standing + StandingKey.size()));
        char* stop = nullptr;
        end.StandingApart = std::strtod(meters.c_str(), &stop);

        if (stop == meters.c_str())
        {
            return std::nullopt;
        }

        return end;
    }

    /// <summary>
    /// Plays 2-5 in co-op on the sweep's orders (its tool, in a process of its own) with <paramref name="options"/> (its
    /// play, port, pace, cap): the host's game plays the mission's train (1998's multiplayer never had one: the host's
    /// game crashed at its first frame), and the guest's train does as the host's (each of <paramref name="seen"/>
    /// seen), given <paramref name="mostApart"/> its cars standing at the end (some do) within it of where the host's
    /// stand; the games stand alike at the end.
    /// </summary>
    /// <returns>The run's file's lines by key.</returns>
    std::map<std::string, std::string> PlayTrains(std::string_view play, std::span<const std::string_view> seen,
                                                  std::optional<double> mostApart,
                                                  std::vector<std::pair<std::string, std::string>> options)
    {
        const MCScratchFolder folder("mc_tests_coop_trains", play);
        std::ofstream(folder.Path() / std::format("{}-sp.txt", TrainsMission))
            << std::format("mission {}\nplay sp\n", TrainsMission) << TrainsForce;
        options.insert(options.end(), {{std::string(SweepOption), std::string(TrainsMission)},
                                       {std::string(SweepPlayOption), std::string(play)},
                                       {std::string(SweepOutOption), MCFileSystem::ToUtf8(folder.Path())}});
        const auto [passed, output] = MCTest::StartPeer(SweepTestName, std::move(options)).get();

        if (!passed)
        {
            std::cout << "  the sweep's process:\n" << output;
        }

        CHECK(passed);
        std::map<std::string, std::string> result =
            ReadKeyed(folder.Path() / std::format("{}-{}.txt", TrainsMission, play));
        REQUIRE(result.contains("trains"));
        REQUIRE(result.contains("guest1-trains"));
        REQUIRE(result.contains("guest1-trains-apart"));
        REQUIRE(result.contains("guest1-trains-end"));
        const auto host = SweepCounts(result.at("trains"));
        const auto guest = SweepCounts(result.at("guest1-trains"));
        std::cout << std::format("  trains: the host's {}, the guest's {}; apart {}; at the end {}\n",
                                 result.at("trains"), result.at("guest1-trains"), result.at("guest1-trains-apart"),
                                 result.at("guest1-trains-end"));

        for (const std::string_view name : TrainCountNames)
        {
            REQUIRE(host.contains(name));
            REQUIRE(guest.contains(name));
            CHECK_EQ(guest.find(name)->second, host.find(name)->second);
        }

        for (const std::string_view name : seen)
        {
            CHECK(host.find(name)->second > 0);
        }

        if (mostApart.has_value())
        {
            const std::optional<MCTrainCarsAtEnd> end = ReadTrainCarsAtEnd(result.at("guest1-trains-end"));
            REQUIRE(end.has_value());
            CHECK(end->StandingOnBoth() > 0);
            CHECK(end->StandingApart <= *mostApart);
        }

        CHECK_EQ(result.at("guest1-same"), std::string("yes"));
        return result;
    }
}

/// <summary>
/// Port-only (Redux HD; the workspace's SPEC-coop.md, "Who decides what"): two games play 2-5 in co-op on the sweep's
/// orders aimed at the train, without a message lost, until it has been shot off its rails: the host's game plays the
/// mission's train (only movers go in the match's rosters), the guest's leaves its rails and dies as the host's
/// decides, its cars standing at the end where the host's stand, however many the battle shot off (TrainsMostApartMeters);
/// the games stand alike at the end, the guest's drift check asking for nothing.
/// </summary>
TEST_CASE_ISOLATED("game: two games play 2-5 in co-op, the guest's train running, derailing and dying as the host's")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    const std::map<std::string, std::string> result =
        PlayTrains("coop", TrainSeenNames, TrainsMostApartMeters,
                   {{std::string(SweepPortOption), std::string(MCTest::Option(SweepPortOption).value_or(TrainsPort))},
                    {std::string(SweepSecondsOption), std::string(TrainsSeconds)},
                    {std::string(SweepAimOption), std::string(SweepAimTrain)}});
    CHECK_EQ(result.at("guest1-asked"), std::string("0"));
}

/// <summary>
/// Port-only (Redux HD; the workspace's SPEC-coop.md, "Drift"): two games play 2-5 in co-op at the game's own pace, with
/// one in ten of each game's messages lost and one in five late, for its first minute: the guest's train sets off and
/// runs as the host's (a moment behind it: TrainsMostApartMeters), and the games stand alike at the end.
/// </summary>
TEST_CASE_ISOLATED("game: two games play 2-5 in co-op with lost and late messages, the guest's train as the host's")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    PlayTrains("lossy", TrainLossySeenNames, std::nullopt,
               {{std::string(SweepPortOption), std::string(MCTest::Option(SweepPortOption).value_or(TrainsLossyPort))},
                {std::string(SweepSpeedOption), std::string(TrainsLossySpeed)},
                {std::string(SweepSecondsOption), std::string(TrainsLossySeconds)}});
}

/// <summary>
/// Port-only (Redux HD; the 2-5 trains test's check, TrainsMostApartMeters): two games' notes of their train cars'
/// places, read at the last note both took: the lead running on (the guest's well behind the host's, its mission clock
/// apart), the second off its rails and standing (the guest's where the host's stands, a world unit off), the third
/// destroyed. Only the standing car is measured; with no note alike, nothing is.
/// </summary>
TEST_CASE("co-op: the sweep's train cars at the end, a car still running left out of how far apart they stand")
{
    constexpr double MostApart = 0.5;
    const std::string host = "355 1000 0 500 0 400 0;360 1040 0 500 0 - -";
    const std::string guest = "355 977 0 501 0 400 0;360 1017 0 501 0 - -";
    const std::string line = TrainCarsAtEnd(host, guest);
    std::cout << std::format("  {}\n", line);
    const std::optional<MCTrainCarsAtEnd> end = ReadTrainCarsAtEnd(line);
    REQUIRE(end.has_value());
    CHECK_EQ(end->Host, std::string("rs-"));
    CHECK_EQ(end->Guest, std::string("rs-"));
    CHECK_EQ(end->StandingOnBoth(), size_t{1});
    CHECK(end->StandingApart > 0.0);
    CHECK(end->StandingApart <= MostApart);
    CHECK_EQ(TrainCarsAtEnd(host, "350 0 0 0 0 0 0"), std::string("-"));
    CHECK(!ReadTrainCarsAtEnd("-").has_value());
}

namespace
{
    /// <summary>2-5 (TrainsMission) is the campaign's eleventh game segment (its scenario 10).</summary>
    constexpr int32_t TrainsSegment = 11;
    /// <summary>
    /// How near, in world units, a car moved by a place stands to where it was sent (float sums' rounding).
    /// </summary>
    constexpr float MovedWithin = 0.01f;

    /// <summary>The mission's train cars, by part (each train's lead first).</summary>
    std::vector<std::shared_ptr<MCTrainCar>> MissionTrainCars()
    {
        std::vector<std::shared_ptr<MCTrainCar>> cars;
        ObjectList()->FindIf(
            [&cars](MCBaseObject& object)
            {
                if (object.ObjectClass == MCObjectClass::TrainCar)
                {
                    cars.push_back(std::static_pointer_cast<MCTrainCar>(object.shared_from_this()));
                }

                return false;
            });
        std::ranges::sort(cars, {},
                          [](const std::shared_ptr<MCTrainCar>& car) { return static_cast<int32_t>(car->PartId); });
        return cars;
    }

    /// <summary>Where each of <paramref name="cars"/> stands (X, Y).</summary>
    std::vector<std::pair<float, float>> CarPlaces(std::span<const std::shared_ptr<MCTrainCar>> cars)
    {
        std::vector<std::pair<float, float>> place;
        std::ranges::transform(cars, std::back_inserter(place), [](const std::shared_ptr<MCTrainCar>& car)
                               { return std::pair(car->GetPosition().X, car->GetPosition().Y); });
        return place;
    }
}

/// <summary>
/// Port-only (Redux HD; the workspace's SPEC-coop.md, "Drift"): a train car's resend whose place would take a car of its
/// train off the map, or the cells its locks reach past the map's edge, is refused whole: nothing moves, no tile's locks
/// change, and the mission plays on. A bad or hostile host's place once moved a guest's train there, its cells' locks
/// then written outside the map's tiles. A place that keeps the train on the map still moves it, and a car off the map (a
/// train coming onto it) locks no cell. 2-5's train, standing at the mission's start.
/// </summary>
TEST_CASE_ISOLATED("game: a train car's resend that would take its train off the map is refused, the map's tiles kept")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    constexpr int32_t FramesAfter = 30;
    REQUIRE(MCTestGame::StartMission(TrainsSegment));
    const std::vector<std::shared_ptr<MCTrainCar>> cars = MissionTrainCars();
    REQUIRE(!cars.empty());
    MCTrainCar& lead = *cars.front();
    const std::shared_ptr<MCTrain> train = lead.Train.lock();
    REQUIRE(train != nullptr);
    const auto overlays = []
    {
        std::vector<uint32_t> overlay;
        std::ranges::transform(GameMap().Map, std::back_inserter(overlay), &MCMapTile::Overlay);
        return overlay;
    };

    const auto places = [&cars] { return CarPlaces(cars); };

    const std::vector<uint32_t> tiles = overlays();
    const std::vector<std::pair<float, float>> standing = places();
    const MCCoopUnitState own = MCCoopStateOf(lead, 0);
    // Its own place, taken back: on the map, so it is taken, and moves nothing.
    CHECK(MCCoopSetState(lead, own));
    CHECK(places() == standing);
    CHECK(overlays() == tiles);

    // A tile's side in world units, and how far the lead's tile is from the map's last row and column.
    const float tileSide = 1.0f / MCTerrain::OneOvermetersPerVertex;
    const MCVector3D at = lead.GetPosition();
    const auto lastRow = static_cast<float>(GameMap().Height - 1 - MCScenarioMap::TileRowOf(at));
    const auto lastColumn = static_cast<float>(GameMap().Width - 1 - MCScenarioMap::TileColumnOf(at));
    const auto shifted = [&own, &at](float x, float y)
    {
        MCCoopUnitState state = own;
        state.Place[static_cast<size_t>(MCCoopPlace::X)] = x;
        state.Place[static_cast<size_t>(MCCoopPlace::Y)] = y;
        return state;
    };

    constexpr float Far = 1.0e9f;
    const std::array refused{
        std::pair(std::string_view("far past the right"), shifted(Far, at.Y)),
        std::pair(std::string_view("far past the top"), shifted(at.X, Far)),
        std::pair(std::string_view("at the float's end"), shifted(-std::numeric_limits<float>::max(), at.Y)),
        // The lead on the last row or column: on the map, but its locks reach the row or column past it.
        std::pair(std::string_view("on the last row"), shifted(at.X, at.Y - lastRow * tileSide)),
        std::pair(std::string_view("on the last column"), shifted(at.X + lastColumn * tileSide, at.Y)),
    };

    for (const auto& [where, state] : refused)
    {
        MCTest::Scope entry(where);
        CHECK(!MCCoopSetState(lead, state));
        CHECK(places() == standing);
        CHECK(overlays() == tiles);
    }

    // The mission plays on.
    for (int32_t frame = 0; frame < FramesAfter; frame++)
    {
        MCTestGame::RunFrame(FixedFrameSeconds);
    }

    // A place a tile down, on the map: the train on its rails moves there as one.
    const std::vector<std::pair<float, float>> before = places();
    REQUIRE(MCScenarioMap::TileRowOf(at) + 1 + TrackLockReach < GameMap().Height);
    CHECK(MCCoopSetState(lead, shifted(lead.GetPosition().X, lead.GetPosition().Y - tileSide)));
    const std::vector<std::pair<float, float>> after = places();

    for (size_t i = 0; i < cars.size(); i++)
    {
        MCTest::Scope entry(std::format("car {}", static_cast<int32_t>(cars[i]->PartId)));

        if (!cars[i]->Derailed && cars[i]->Train.lock() == train)
        {
            CHECK(std::abs(after[i].first - before[i].first) < MovedWithin);
            CHECK(std::abs(after[i].second - (before[i].second - tileSide)) < MovedWithin);
        }
    }

    // A car off the map, two rows above its top (as a train coming onto it may be), locks no cell: its cells' locks
    // reach the row below, still off it.
    constexpr float RowsAbove = 2.0f;
    MCTrainCar& last = *cars.back();
    const MCVector3D home = last.GetPosition();
    const std::vector<uint32_t> locked = overlays();
    MCVector3D away(home.X, home.Y + static_cast<float>(MCScenarioMap::TileRowOf(home) + RowsAbove) * tileSide, home.Z);
    REQUIRE(MCScenarioMap::TileRowOf(away) + TrackLockReach < 0.0);
    last.SetPosition(away);
    LockTrackCells(last, train->TrackDirection, 1);
    LockTrackCells(last, train->TrackDirection, 0);
    CHECK(overlays() == locked);
    MCVector3D back = home;
    last.SetPosition(back);
}

/// <summary>
/// Port-only (Redux HD; the workspace's SPEC-coop.md, "Drift"): train cars resent off their rails each move alone to
/// the host's place, and the cars ahead of them, still on the rails, run on from where this game has them. On the
/// host's game a car shot off its rails stops there, with the cars behind it it takes along, and the cars ahead run on;
/// by the resend this game's train has run past that place. Moving the first such car with its train took the cars
/// ahead back to where the host's stood at the derailing, behind the host's by the resend's wait (7 Dec, 2-5 for 900 s:
/// 2-3 m to the mission's end). 2-5's train on the move, its third car off its rails and the eight behind it with it,
/// as in that run.
/// </summary>
TEST_CASE_ISOLATED("game: train cars resent off their rails move alone, the cars ahead running on from where they are")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    // The script's speed (mis0205.abl's SetTrainSpeed) and the frames the train runs at it before and after the resend.
    constexpr float TrainSpeed = 8.0f;
    constexpr int32_t FramesRunning = 30;
    // The car off its rails (the third), and how far back along the track, in world units, the host's cars stopped from
    // where this game's have run to.
    constexpr size_t OffCar = 2;
    constexpr float StoppedBehind = 10.0f;
    REQUIRE(MCTestGame::StartMission(TrainsSegment));
    const std::vector<std::shared_ptr<MCTrainCar>> cars = MissionTrainCars();
    REQUIRE(cars.size() > OffCar + 1);
    const std::shared_ptr<MCTrain> train = cars.front()->Train.lock();
    REQUIRE(train != nullptr);
    // As the script's effect sets it (MCAblEffects' SetTrainSpeed): within the train's top speed.
    train->DesiredSpeed = std::min(TrainSpeed, train->MaxSpeed);

    for (int32_t frame = 0; frame < FramesRunning; frame++)
    {
        MCTestGame::RunFrame(FixedFrameSeconds);
    }

    REQUIRE(train->Speed > 0.0f);
    // Forward along the track: from the car off its rails to the one ahead of it.
    const MCVector3D forward = cars[OffCar - 1]->GetPosition() - cars[OffCar]->GetPosition();
    const float length = std::hypot(forward.X, forward.Y);
    REQUIRE(length > 0.0f);
    const float backX = -forward.X / length * StoppedBehind;
    const float backY = -forward.Y / length * StoppedBehind;

    // The host's resend of the cars off their rails, all in one message, each where it stopped.
    const std::vector<std::pair<float, float>> before = CarPlaces(cars);
    std::vector<MCCoopUnitState> sent;

    for (size_t i = OffCar; i < cars.size(); i++)
    {
        MCCoopUnitState state = MCCoopStateOf(*cars[i], static_cast<uint16_t>(i));
        state.DamageStates.front() |= MCCoopCarDerailed;
        state.Place[static_cast<size_t>(MCCoopPlace::X)] = before[i].first + backX;
        state.Place[static_cast<size_t>(MCCoopPlace::Y)] = before[i].second + backY;
        sent.push_back(std::move(state));
    }

    for (const MCCoopUnitState& state : sent)
    {
        CHECK(MCCoopSetState(*cars[state.Index], state));
    }

    const std::vector<std::pair<float, float>> after = CarPlaces(cars);

    for (size_t i = 0; i < cars.size(); i++)
    {
        MCTest::Scope entry(std::format("car {}", static_cast<int32_t>(cars[i]->PartId)));

        if (i < OffCar)
        {
            CHECK(!cars[i]->Derailed);
            CHECK(after[i] == before[i]);
            continue;
        }

        const MCCoopUnitState& state = sent[i - OffCar];
        CHECK(cars[i]->Derailed);
        CHECK(std::abs(after[i].first - state.Place[static_cast<size_t>(MCCoopPlace::X)]) < MovedWithin);
        CHECK(std::abs(after[i].second - state.Place[static_cast<size_t>(MCCoopPlace::Y)]) < MovedWithin);
    }

    // The cars ahead run on along the track; those off it stand.
    for (int32_t frame = 0; frame < FramesRunning; frame++)
    {
        MCTestGame::RunFrame(FixedFrameSeconds);
    }

    const std::vector<std::pair<float, float>> later = CarPlaces(cars);
    const auto along = [&forward, length](std::pair<float, float> from, std::pair<float, float> to)
    { return ((to.first - from.first) * forward.X + (to.second - from.second) * forward.Y) / length; };
    CHECK(along(after.front(), later.front()) > 0.0f);
    CHECK(later.back() == after.back());
}

/// <summary>
/// Port-only (Redux HD; the release 16 review): a co-op guest's screen holds something (a deal's window, a carried
/// thing) while the host answers its order and then makes a change of its own: once let go, the guest's campaign is at
/// the host's newest serial, its copy and save the host's byte for byte. The guest took the host's change at once and
/// its own older state after it, putting the serial and the shop back, and kept the older copy. Then a buy shown on the
/// guest's seat at once, which the host refuses after another change of its own: the copy the guest keeps is the
/// host's, without the buy (it kept its own seat as shown, the buy in it, and the refusal at the same serial didn't
/// keep it again).
/// </summary>
TEST_CASE_ISOLATED("game: co-op campaign: seat states held behind a guest's busy screen leave it at the host's newest")
{
    PlayCoop(CoopSeatSyncPort, MCCoopPlay::SeatSync);
}

namespace
{
    /// <summary>
    /// The test of a room hosted from the menus with two guests from their launcher: its port; the host's words that
    /// both are in and its order given; each guest's words that it has heard everyone and seen the host's 'Mech walk.
    /// </summary>
    constexpr std::string_view ThreeLaunchedPort = "29712";
    constexpr std::string_view LaunchedAllInFile = "launched-all-in";
    constexpr std::string_view LaunchedHeardFile = "launched-heard-";
    constexpr std::string_view LaunchedBattleFile = "launched-battle-";
    constexpr std::string_view LaunchedWalkedFile = "launched-walked-";
    /// <summary>How far the host's 'Mech goes on a guest's screen before it counts as walking, in map tiles.</summary>
    constexpr float LaunchedWalkedTiles = 1.0f;

    /// <summary>What <paramref name="name"/> says in the launcher guests' test's room.</summary>
    std::string LaunchedLine(std::string_view name)
    {
        return std::format("{} reporting.", name);
    }

    /// <summary>Whether this game's room chat has <paramref name="name"/>'s line of the launcher guests' test.</summary>
    bool HeardLaunched(std::string_view name)
    {
        return std::ranges::any_of(MultiPlayer()->Chat.Lines,
                                   [line = LaunchedLine(name)](const MCLogChat::HistoryLine& said)
                                   { return said.Text.contains(line); });
    }

    /// <summary>
    /// The launcher guests' test's battle on this game: every player's 'Mechs in it, and as many movers as
    /// <paramref name="movers"/>, the host's, whose updates go by their places among them.
    /// </summary>
    void CheckLaunchedBattle(int32_t movers)
    {
        for (int32_t player = 0; player < static_cast<int32_t>(ThreePlayers); player++)
        {
            CHECK(!CommandersMechs(player).empty());
        }

        CHECK_EQ(MultiPlayer()->NumMovers, movers);
    }

    /// <summary>
    /// A guest of the launcher guests' test, ANN's or CAT's game (<paramref name="name"/>), started by its launcher
    /// (-join) into the host's room in turn (ANN, then CAT): every player numbered as the host numbers them, both others'
    /// lines in its chat, every player's 'Mechs in its battle, and the host's 'Mech walking there.
    /// </summary>
    void PlayLaunchedGuest(const std::filesystem::path& folder, std::string_view name)
    {
        const bool third = name == CoopThirdName;
        MCTwoGames::HostEnded = folder / CoopHostEndedSignal;
        REQUIRE(WordBeforeBoot(third ? folder / ThreeAnnSeatedSignal : folder / CoopHostingSignal));
        REQUIRE(MCTestGame::StartLobby(std::format("-join 127.0.0.1 -port {} -player {}", ThreeLaunchedPort, name)));
        REQUIRE(LaunchedFromLobby);
        MCTwoGames::PlayTo("the host's room", [] { return MCTestGuest::InSession() && MCTestGuest::InRoom(); });
        MCTwoGames::PlayTo("the host's campaign", HoldsHostsCampaign);
        MCTwoGames::PlayTo("everyone in", [&folder] { return std::filesystem::exists(folder / LaunchedAllInFile); });
        MCTwoGames::PlayTo("every player numbered",
                           []
                           {
                               return std::ranges::all_of(MultiPlayer()->SessionManager->GetPlayers(nullptr),
                                                          [](const std::shared_ptr<MCFidpPlayer>& player)
                                                          { return player->HasPlayerNumber; });
                           });
        CHECK_EQ(PlayerNumberOf(CoopHostName), 0);
        CHECK_EQ(PlayerNumberOf(CoopGuestName), 1);
        CHECK_EQ(PlayerNumberOf(CoopThirdName), 2);
        MultiPlayer()->SendChat(0, LaunchedLine(name), MCChatKind::Said);
        MCTwoGames::PlayTo("the others' lines",
                           [name]
                           {
                               return HeardLaunched(CoopHostName) &&
                                      HeardLaunched(name == CoopThirdName ? CoopGuestName : CoopThirdName);
                           });
        MCTwoGames::Say(ThreeWord(folder, LaunchedHeardFile, name), "1");

        IntoThreeMission();
        const std::filesystem::path begun = ThreeWord(folder, LaunchedBattleFile, CoopHostName);
        MCTwoGames::PlayTo("the host's battle", [&begun] { return std::filesystem::exists(begun); });
        CheckLaunchedBattle(std::stoi(WordsSaid(begun)));
        const std::vector<uint16_t> hosts = CommandersMechs(0);
        REQUIRE(!hosts.empty());
        MCBattleMech& walker = RosterMech(hosts.front());
        const MCVector3D start = walker.GetPosition();
        MCTwoGames::Say(ThreeWord(folder, LaunchedBattleFile, name), "1");
        MCTwoGames::PlayTo("the host's 'Mech walking here",
                           [&walker, start]
                           {
                               const MCVector3D at = walker.GetPosition();
                               return std::hypot(at.X - start.X, at.Y - start.Y) * MCTerrain::OneOvermetersPerVertex >=
                                      LaunchedWalkedTiles;
                           });
        MCTwoGames::Say(ThreeWord(folder, LaunchedWalkedFile, name), "1");
        // In the game until the host is done: the other guest may still be watching.
        MCTwoGames::PlayTo("the host's test's end", [] { return std::filesystem::exists(MCTwoGames::HostEnded); });
    }

    /// <summary>
    /// The host's part of the launcher guests' test: BOB's new campaign in a room of three made from the menus, ANN's and
    /// CAT's games started into it by their launcher; its line in the chat and theirs in it, the mission on all three,
    /// and its 'Mech walked off once both guests are there to see it.
    /// </summary>
    void PlayLaunchedHost()
    {
        MCScratchFolder folder("mc_tests_coop_three_launched", ThreeLaunchedPort);
        // Before this game opens its sockets, which the peers would hold too.
        const std::vector<std::unique_ptr<MCTestGuest::PeerProcess>> guests = ThreeGuests(folder.Path());

        struct MCHostEnd
        {
            std::filesystem::path Signal;
            ~MCHostEnd() { std::ofstream(Signal).put('1'); }
        } const ended{folder.Path() / CoopHostEndedSignal};
        const auto guestEnded = [&guests]
        { return std::ranges::any_of(guests, [](const auto& guest) { return guest->Ended(); }); };
        const auto bothSaid = [&](std::string_view what, std::string_view file)
        {
            MCTwoGames::PlayTo(
                what,
                [&]
                {
                    return guestEnded() ||
                           std::ranges::all_of(
                               std::array{CoopGuestName, CoopThirdName}, [&](std::string_view name)
                               { return std::filesystem::exists(ThreeWord(folder.Path(), file, name)); });
                });
        };

        OpenThreeRoom(folder.Path(), ThreeLaunchedPort, guestEnded);
        REQUIRE(!LaunchedFromLobby);
        MCTwoGames::Say(folder.Path() / LaunchedAllInFile, "1");
        MultiPlayer()->SendChat(0, LaunchedLine(CoopHostName), MCChatKind::Said);
        bothSaid("the guests hearing everyone", LaunchedHeardFile);
        REQUIRE(!guestEnded());
        CHECK(HeardLaunched(CoopGuestName));
        CHECK(HeardLaunched(CoopThirdName));

        const MCGuiHandle<MCRoomScreen> screen = RoomScreen();
        REQUIRE(screen);
        MCTwoGames::PlayTo("BEGIN PLANNING", [&screen] { return screen->Seen().CanBegin; });
        screen->PressBegin();
        IntoThreeMission();
        CheckLaunchedBattle(MultiPlayer()->NumMovers);
        MCTwoGames::Say(ThreeWord(folder.Path(), LaunchedBattleFile, CoopHostName),
                        std::to_string(MultiPlayer()->NumMovers));
        bothSaid("the guests' battles", LaunchedBattleFile);
        REQUIRE(!guestEnded());
        const std::vector<uint16_t> ours = CommandersMechs(0);
        REQUIRE(!ours.empty());
        WalkOff(ours.front());
        bothSaid("the 'Mech walking on both guests' games", LaunchedWalkedFile);
        REQUIRE(!guestEnded());
        MCTwoGames::Say(folder.Path() / CoopHostEndedSignal, "1");

        for (const std::unique_ptr<MCTestGuest::PeerProcess>& guest : guests)
        {
            CHECK(guest->Passed());
        }
    }
}

/// <summary>
/// Port-only (Redux HD): a room hosted from the menus with two guests whose launcher started them (MechCommander
/// Online's), three games: each guest told the number of the player who came after it, so the two hear each other in the
/// chat, have each other's 'Mechs in the battle and see the host's units move. Red before (a player's report, 21 Dec):
/// the host told the numbers to the newcomer alone and a launcher's guest waits for the host's word, so the two dropped
/// each other's messages, and in the battle, short of the other's units, the host's movers' updates too.
/// </summary>
TEST_CASE_ISOLATED("game: a room hosted from the menus tells its launchers' guests of each player after them")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    if (const auto name = MCTest::Option(CoopThreeNameOption); name.has_value())
    {
        const auto folder = MCTest::Option(CoopGuestFolderOption);
        REQUIRE(folder.has_value());
        REQUIRE((*name == CoopGuestName || *name == CoopThirdName));
        PlayLaunchedGuest(MCFileSystem::FromUtf8(*folder), *name);
        return;
    }

    PlayLaunchedHost();
}
