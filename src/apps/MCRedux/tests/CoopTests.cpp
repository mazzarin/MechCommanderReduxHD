#include "stdafx.h"
#include "MCTest.h"
#include "MCMissionModules.h"
#include "MCPort.h"
#include "MCScratchFolder.h"
#include "MCTestGuest.h"
#include "MCTwoGames.h"
#include "RemadeScreens.h"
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
#include "gui/MCScreenChange.h"
#include "lib/MCFile.h"
#include "lib/MCFitIniFile.h"
#include "linkup/MCFidpGroup.h"
#include "linkup/MCSessionManager.h"
#include "logistics/MCCampaignMenu.h"
#include "logistics/MCCoopRoom.h"
#include "logistics/MCDeploy.h"
#include "logistics/MCLogisticsTabs.h"
#include "logistics/MCMainMenuModel.h"
#include "logistics/MCMatchMaps.h"
#include "logistics/MCMechBay.h"
#include "logistics/MCPurMechList.h"
#include "logistics/MCRoomScreen.h"
#include "logistics/MCSaves.h"
#include "logistics/MCUnitLimits.h"
#include "main/MCGameContext.h"
#include "main/MCGamePaths.h"
#include "main/MCForceMessages.h"
#include "main/MCLogMech.h"
#include "main/MCLogVehicle.h"
#include "main/MCLogWarrior.h"
#include "main/MCLogistics.h"
#include "main/MCMissionGlobals.h"
#include "mission/MCCoopIds.h"
#include "mission/MCMission.h"
#include "mission/MCScenario.h"
#include "network/MCCoopDrift.h"
#include "network/MCCoopMessages.h"
#include "network/MCMatchFeatures.h"
#include "network/MCMultiPlayer.h"
#include "network/MCMultiPlayerHandlers.h"
#include "network/MCMultiPlayerMessages.h"
#include "object/MCArtillery.h"
#include "object/MCBattleMech.h"
#include "object/MCCommander.h"
#include "object/MCContactSystem.h"
#include "object/MCElemental.h"
#include "object/MCForces.h"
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

    /// <summary>The names of <paramref name="keys"/>, between commas.</summary>
    std::string RoutineNames(std::span<const MCAblRoutineKey> keys)
    {
        std::string names;

        for (const MCAblRoutineKey key : keys)
        {
            names += std::format("{}{}", names.empty() ? "" : ", ", MCAblRoutineName(key));
        }

        return names;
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
        CHECK_EQ(MCAblEffects::Shape(key).has_value(), MCCoopLedger(key).Carrier == MCCoopCarrier::CoopEffect);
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

    // Outside co-op a commander's strikes are its own.
    MCSetMatchFeaturesInForce(0);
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
/// Port-only (Redux HD; the workspace's SPEC-coop.md, "The script": a withdrawal counts by the mission's exits, whatever
/// any player's view shows): a co-op host's withdrawing unit leaves at its way out, where its route from the enemy ends,
/// on its screen or off; 1998's leaves once off this game's screen, wherever it is. Mission 1-1's first Clan unit stands
/// in, the players' units put beside it and then far off.
/// </summary>
TEST_CASE_ISOLATED("game: a co-op host's withdrawing unit leaves at its way out, whatever its screen shows")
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

    // 1998's: this game's screen alone decides.
    CHECK(unit->WithdrawalEnds(0));
    CHECK(!unit->WithdrawalEnds(1));

    // A co-op host's: not off its screen while the enemy is beside it.
    MCSetMatchFeaturesInForce(MCMatchFeature::Coop);
    CHECK(!unit->WithdrawalEnds(0));
    CHECK(!unit->WithdrawalEnds(1));

    // Far off, past the route's range: at its way out, on the screen too.
    const float halfSide = WorldUnitsMapSide * 0.5f;
    const float farOff = MCMechWarrior::WithdrawRange * PastRange / MetersPerWorldUnit;
    putPlayers(start + MCVector3D(start.X + farOff <= halfSide ? farOff : -farOff, 0.0f, 0.0f));
    MCVector3D farPlace = players.front()->GetPosition();
    REQUIRE(unit->DistanceFrom(farPlace) > MCMechWarrior::WithdrawRange);
    CHECK(unit->WithdrawalEnds(0));
    CHECK(unit->WithdrawalEnds(1));
    MCSetMatchFeaturesInForce(0);
    CHECK(!unit->WithdrawalEnds(1));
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
    unit->Withdrawing = true;
    MCSetMatchFeaturesInForce(MCMatchFeature::Coop);

    // A tile in from the east edge: the map's last column (columns run with X) less one.
    const float tileSide = 1.0f / MCTerrain::OneOvermetersPerVertex;
    MCVector3D cornerPlace = unit->GetPosition();
    cornerPlace.X += static_cast<float>(GameMap().Width - 2 - MCScenarioMap::TileColumnOf(cornerPlace)) * tileSide;
    unit->SetPosition(cornerPlace);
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
        const std::optional<MCMissionModules> loaded =
            MCReadMissionModules(MCLowerPath(std::format("data\\missions\\{}.fit", mission)));
        REQUIRE(loaded.has_value());
        AblInit();
        std::vector<MCAblRoutineKey> called;

        for (const std::string& library : loaded->Libraries)
        {
            REQUIRE_EQ(AblLoadLibrary(library), 0);
        }

        // The libraries' calls, as the runtime registered them.
        for (int32_t handle = 0; handle < AblRuntime()->ModuleCount(); handle++)
        {
            std::ranges::copy(AblRuntime()->Module(handle).RoutinesCalled, std::back_inserter(called));
        }

        for (const std::string& module : loaded->Modules)
        {
            MCTest::Scope moduleEntry(module);
            auto compiled = MCAblCompiler::Compile(module, {});
            REQUIRE(compiled.has_value());
            std::ranges::copy(compiled->RoutinesCalled, std::back_inserter(called));
        }

        const std::vector<MCAblRoutineKey> unsorted = MCCoopUnsortedRoutines(called);

        if (!unsorted.empty())
        {
            FAIL_CHECK(std::format("not sorted for co-op: {}", RoutineNames(unsorted)));
        }

        everyCall.insert(called.begin(), called.end());
        AblClose();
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

    /// <summary>A building's place on the map, as mission 1-1's script names its objectives' (block, index).</summary>
    struct MCBuildingPlace
    {
        int32_t Block = 0;
        int32_t Index = 0;
    };

    /// <summary>1-1's objectives' buildings, in its objectives' order (its script's getTerrainObjectPartID calls).</summary>
    constexpr std::array<MCBuildingPlace, 6> MissionOneBuildings{
        {{15, 183}, {15, 162}, {22, 102}, {22, 80}, {21, 98}, {9, 337}}};

    /// <summary>A terrain object's part, as the script's getTerrainObjectPartID works it out from its block and index.</summary>
    int32_t TerrainObjectPart(int32_t block, int32_t index)
    {
        constexpr int32_t BlockObjects = 400;
        constexpr int32_t PartsPerObject = 8;
        constexpr int32_t FirstTerrainPart = 0x1000;
        return (block * BlockObjects + index) * PartsPerObject + FirstTerrainPart;
    }

    /// <summary>The first of 1-1's objectives' buildings still standing; none when every one is down.</summary>
    std::shared_ptr<MCGameObject> NextObjectiveBuilding()
    {
        for (const MCBuildingPlace& place : MissionOneBuildings)
        {
            const int32_t part = TerrainObjectPart(place.Block, place.Index);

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
    /// The scripted orders: each of <paramref name="commander"/>'s units still up attacks the enemy unit nearest the
    /// players' lead (all of them firing at one, on every game), then once none is left the next of 1-1's objectives'
    /// buildings, and pursues it, as a player's click orders it: straight to the unit on the game that runs them
    /// (single player's, the co-op host's), through the host on a guest's.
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

        for (int32_t partId = MCMover::FirstPartId; partId < MCMover::EndPartId; partId++)
        {
            const std::shared_ptr<MCMover> mover = GetMoverFromPartId(partId);

            if (mover == nullptr || mover->GetCommanderId() != commander || mover->IsDisabled() != 0)
            {
                continue;
            }

            MCTacticalOrder order;
            order.Reset(MCOrderOrigin::Player, MCTacticalOrderCode::AttackObject, 0);
            order.Target = target;
            order.AttackParams.Type = 1;
            order.AttackParams.Method = 0;
            order.AttackParams.Range = -1;
            order.AttackParams.Pursue = -1;

            if (MultiPlayer() != nullptr && MultiPlayer()->IsServer == 0)
            {
                std::array<int32_t, 1> parts{partId};
                MultiPlayer()->SendPlayerOrder(order, false, parts, {}, false);
            }
            else
            {
                mover->HandleTacticalOrder(order, 1, 0);
            }
        }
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

    /// <summary>What a scripted run of 1-1 came to: its objectives' steps in turn and its result.</summary>
    struct MCScriptedRun
    {
        std::vector<MCObjectiveStep> Steps;
        uint32_t Result = 0;
    };

    /// <summary>
    /// Plays this game's part of 1-1 on the scripted orders, its frames by <paramref name="frame"/>, until the mission
    /// ends, <see cref="MissionOneCap"/> or <paramref name="stop"/>.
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

        while (ScenarioResult == 0 && ScenarioTime < MissionOneCap && !stop())
        {
            if (ScenarioTime >= nextOrders)
            {
                OrderAttackNearest(commander);
                nextOrders = ScenarioTime + OrdersSeconds;
            }

            const float before = ScenarioTime;
            frame();
            frames++;
            longFrames += ScenarioTime - before > LongFrameSeconds ? 1 : 0;
            longest = std::max(longest, ScenarioTime - before);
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
    /// The co-op two-game tests' options, the guest's role: the folder the two games share, the host's port and what it
    /// plays after the load (MCCoopPlay's name). The host's port, given to a test run on its own, is its host's too (the
    /// test's own port taken beside a suite).
    /// </summary>
    constexpr std::string_view CoopGuestFolderOption = "coop-guest-folder";
    constexpr std::string_view CoopPortOption = "coop-port";
    constexpr std::string_view CoopPlayOption = "coop-play";
    /// <summary>Each co-op two-game test's port.</summary>
    constexpr std::string_view CoopLoadPort = "29055";
    constexpr std::string_view CoopScriptedPort = "29056";
    constexpr std::string_view CoopLossyPort = "29057";
    constexpr std::string_view CoopResendPort = "29069";
    constexpr std::string_view CoopDestructionPort = "29070";
    constexpr std::string_view CoopRevivePort = "29071";
    constexpr std::string_view CoopDigestHitPort = "29075";
    constexpr std::string_view CoopPilotsPort = "29140";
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

    /// <summary>What a test does to the units it's about to drop, in the order they drop.</summary>
    using MCBeforeDrop = std::function<void(std::span<const std::shared_ptr<MCLogPart>> units)>;

    /// <summary>
    /// The briefing, <paramref name="mechs"/> 'Mechs dropped (a co-op player's <paramref name="bought"/> first, by
    /// chassis: it starts with none; else the first of single player's own; <paramref name="beforeDrop"/> done to them
    /// first), and the mission's load, played in <paramref name="frame"/>s.
    /// </summary>
    void IntoTheMission(size_t mechs, std::span<const std::string_view> bought,
                        const std::function<void()>& frame = MCTwoGames::PacedFrame,
                        const MCBeforeDrop& beforeDrop = nullptr)
    {
        MCTwoGames::PlayTo("the briefing", [] { return MCCampaignMenu::Shown(); }, frame);
        MCCampaignScreen& screen = MCRemadeTest::CampaignScreen(MCCampaignScreen::MCTab::Briefing);

        if (!bought.empty())
        {
            MCRemadeTest::FieldChassis(screen, bought);
        }

        screen.ChooseTab(MCCampaignScreen::MCTab::Briefing);
        frame();
        const std::vector<std::shared_ptr<MCLogPart>> ready = MCDeploy::ReadyUnits();
        REQUIRE(ready.size() >= mechs);

        if (beforeDrop != nullptr)
        {
            beforeDrop(std::span(ready).first(mechs));
        }

        for (const std::shared_ptr<MCLogPart>& unit : std::span(ready).first(mechs))
        {
            CHECK(MCDeploy::Lift(*unit) == MCDeploy::MCRefusal::None);
            CHECK(MCDeploy::Send(*unit, std::nullopt) == MCDeploy::MCRefusal::None);
        }

        frame();
        REQUIRE(MCDeploy::CanBegin());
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
    /// The co-op briefing, player <paramref name="player"/>'s 'Mechs bought and dropped (<paramref name="beforeDrop"/>
    /// done to them first), and the mission's load.
    /// </summary>
    void IntoTheCoopMission(int32_t player, const MCBeforeDrop& beforeDrop = nullptr)
    {
        const std::span<const std::string_view> chassis = CoopChassis(player);
        IntoTheMission(chassis.size(), chassis, MCTwoGames::PacedFrame, beforeDrop);
    }

    /// <summary>
    /// The mission as co-op loads it: its own units under the computer commanders, each where the mission's number
    /// finds it; each player's units under its commander, at passable places, the guest's lance beside the mission's one
    /// zone.
    /// </summary>
    void CheckCoopLoaded()
    {
        CHECK(MCCoopIds::InForce());
        const std::map<int32_t, int32_t> missionParts = MissionComputerParts(CoopMission);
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

            CHECK_EQ(units, CoopChassis(player).size());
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
        /// <summary>The host's resends of a unit with a hit held for the next update (ResendAct).</summary>
        Resend,
        /// <summary>Two 'Mechs' center torsos lost, one disabled and one blown apart on the host's game (DestructionAct).</summary>
        Destruction,
        /// <summary>A guest's 'Mech disabled and a pilot hurt on its game alone, then brought back (ReviveAct).</summary>
        Revive,
        /// <summary>The host's digest and a later hit reaching the guest in one frame, two rounds running (DigestHitAct).</summary>
        DigestHit,
        /// <summary>The load, each player's MechWarriors given their campaign's state first (GiveCampaignPilots).</summary>
        Pilots,
    };

    constexpr std::array<std::string_view, 8> CoopPlayNames{"load",        "scripted", "lossy",      "resend",
                                                            "destruction", "revive",   "digest-hit", "pilots"};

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
    /// their original skills that much lower; their starting skills (as the mission before began) a little lower; and
    /// each player's wounds.
    /// </summary>
    constexpr int32_t CampaignSkill = 80;
    constexpr int32_t CampaignPlayerStep = 4;
    constexpr int32_t CampaignGained = 20;
    constexpr int32_t CampaignLastGain = 2;
    constexpr float CampaignPointsStep = 0.25f;
    constexpr int32_t CampaignFirstWounds = 1;

    /// <summary>
    /// The campaign state the pilots test gives player <paramref name="player"/>'s MechWarrior of the 'Mech it drops
    /// <paramref name="unit"/>th: raised skills, experience and a wound, each pilot's own.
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
            pilot.StartingSkills[skill] = static_cast<char>(raised - CampaignLastGain);
            pilot.SkillPoints[skill] = CampaignPointsStep * static_cast<float>(skill + 1) + static_cast<float>(player);
        }

        pilot.Wounds = static_cast<uint8_t>(CampaignFirstWounds + player);
        return pilot;
    }

    /// <summary>
    /// What the pilots test does to player <paramref name="player"/>'s 'Mechs before they drop: each MechWarrior aboard
    /// given its campaign state (CampaignPilot), in the order they drop.
    /// </summary>
    MCBeforeDrop GiveCampaignPilots(int32_t player)
    {
        return [player](std::span<const std::shared_ptr<MCLogPart>> units)
        {
            MCLogistics& logistics = *GlobalLog();

            for (size_t unit = 0; unit < units.size(); unit++)
            {
                REQUIRE(units[unit]->PartType == 1);
                const auto& mech = static_cast<const MCLogMech&>(*units[unit]);
                std::shared_ptr<MCLogWarrior> warrior;
                REQUIRE_EQ(logistics.AssignedWarriorList->GetWarriorInfo(mech.PilotIndex, warrior), 0);
                REQUIRE(warrior != nullptr);
                GivePilotState(*warrior, CampaignPilot(player, unit));
            }
        };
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
        std::ifstream file(path);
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
    /// The revive test's guest, its 'Mech brought back by the host's resends: up, its engine whole, its pilot in it, and
    /// it takes its player's order (sent through the host, as a guest's are), walking off on both games.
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
        const std::array<int32_t, 1> parts{static_cast<int32_t>(mech.PartId)};
        MultiPlayer()->SendPlayerOrder(order, false, parts, {}, false);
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
    /// sent. Its rounds: two, as a guest asks for what it missed in two digests running.
    /// </summary>
    constexpr std::string_view DigestsHeldFile = "digests-held";
    constexpr std::string_view FramesHeldFile = "frames-held-{}";
    constexpr std::string_view DigestSentFile = "digest-sent-{}";
    constexpr int32_t DigestHitRounds = 2;
    /// <summary>How long the guest's frames stay held once both are sent, for the loopback to bring them, and its poll.</summary>
    constexpr std::chrono::milliseconds LoopbackWait{100};
    constexpr std::chrono::milliseconds HeldPoll{5};

    /// <summary>The digest-and-hit test's file <paramref name="name"/> of round <paramref name="round"/>.</summary>
    std::filesystem::path RoundFile(const std::filesystem::path& folder, std::string_view name, int32_t round)
    {
        return folder / std::vformat(name, std::make_format_args(round));
    }

    /// <summary>
    /// Port-only (Redux HD; the workspace's SPEC-coop.md, "Drift"): the digest-and-hit test's host (the sweep of 42's
    /// s42-2). Its own digests held, it sends one of its own each round once the guest's frames are held, then hits the
    /// guest's 'Mech and sends the hit at once: the guest takes the two in one frame, as a guest running behind the host
    /// takes a digest and the next update's hits, its 'Mech then past the digest's state. Two rounds running, then its
    /// digests go on as before.
    /// </summary>
    /// <returns>The units watched: the guest's 'Mech.</returns>
    std::vector<uint16_t> DigestHitAct(const std::filesystem::path& folder)
    {
        const std::vector<uint16_t> theirs = CommandersMechs(1);
        REQUIRE(!theirs.empty());
        MCBattleMech& mech = RosterMech(theirs.front());
        REQUIRE(mech.Armor[MechLeftLeg].CurArmor > static_cast<float>(DigestHitRounds) * ScratchDamage);
        MCMultiPlayer& game = *MultiPlayer();
        game.CoopCheck.NextDigestTime = std::numeric_limits<float>::max();
        MCTwoGames::Say(folder / DigestsHeldFile, "1");

        for (int32_t round = 0; round < DigestHitRounds; round++)
        {
            const std::filesystem::path held = RoundFile(folder, FramesHeldFile, round);
            MCTwoGames::PlayTo("the guest's frames held", [&held] { return std::filesystem::exists(held); });
            game.SendCoopDigest();
            HitMech(mech, MechLeftLeg, ScratchDamage, true);
            game.SendHeldUpdates();
            MCTwoGames::Say(RoundFile(folder, DigestSentFile, round), "1");
        }

        const std::filesystem::path over = RoundFile(folder, FramesHeldFile, DigestHitRounds);
        MCTwoGames::PlayTo("the guest's last look over", [&over] { return std::filesystem::exists(over); });
        game.CoopCheck.NextDigestTime = ScenarioTime;
        return {theirs.front()};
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
    /// The digest-and-hit test's guest: each round, with no look for a digest open, holds its frames until the host's
    /// digest and hit are sent, then takes both in one frame (the digest's look opened, the hit taken).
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
            const float leg = mech.Armor[MechLeftLeg].CurArmor;
            MCTwoGames::PacedFrame();
            CHECK(check.RoundEnd.has_value());
            CHECK_EQ(mech.Armor[MechLeftLeg].CurArmor, leg - ScratchDamage);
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

        std::ifstream theirs(report);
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
    /// The guest's game: joins the host's co-op room at <paramref name="port"/>, loads the mission, says the units it
    /// has, and plays on as <paramref name="play"/> says, saying its outcome.
    /// </summary>
    void PlayCoopAsGuest(const std::filesystem::path& folder, std::string_view port, MCCoopPlay play)
    {
        MCTwoGames::HostEnded = folder / CoopHostEndedSignal;
        REQUIRE(MCTestGame::StartLogistics());
        MCTestGuest::OpenLan();
        MCTwoGames::PlayTo("the host's room",
                           [&folder] { return std::filesystem::exists(folder / CoopHostingSignal); });
        MCTestGuest::JoinFromLan(port, CoopGuestName);
        IntoTheCoopMission(1, play == MCCoopPlay::Pilots ? GiveCampaignPilots(1) : nullptr);
        CheckCoopLoaded();
        MCTwoGames::Say(folder / CoopGuestUnitsFile, UnitsSeen());

        if (play == MCCoopPlay::Pilots)
        {
            MCTwoGames::Say(folder / CoopGuestPilotsFile, BattlePilotLines());
            return;
        }

        if (play == MCCoopPlay::Load)
        {
            return;
        }

        if (IsFocused(play))
        {
            PlayFocusAsGuest(folder, play);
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
    /// The host's game of a co-op two-game test at <paramref name="port"/>: hosts the campaign's first mission's co-op
    /// room, the guest's game (this test in its role) joining, loads it, checks both games' units, and plays on as
    /// <paramref name="play"/> says: 1-1 on the scripted orders ends on both games as single player's run does, with
    /// the same units' states at its end.
    /// </summary>
    void PlayCoopAsHost(std::string_view port, MCCoopPlay play)
    {
        MCScratchFolder folder("mc_tests_coop", port);
        // Before this game opens its sockets, which the peer would hold too.
        MCTestGuest::PeerProcess ann(CoopGuestName,
                                     {{std::string(CoopGuestFolderOption), MCFileSystem::ToUtf8(folder.Path())},
                                      {std::string(CoopPortOption), std::string(port)},
                                      {std::string(CoopPlayOption), std::string(NameOf(play))}});
        // Says this game's test is over when it ends, so a test that fails doesn't leave ANN's game waiting for it.
        struct MCHostEnd
        {
            std::filesystem::path Signal;
            ~MCHostEnd() { std::ofstream(Signal).put('1'); }
        } const ended{folder.Path() / CoopHostEndedSignal};
        REQUIRE(MCTestGame::StartLogistics());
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
        REQUIRE(room.ChooseCoopMission(CoopMission));
        MCTwoGames::PlayTo("the mission's data check",
                           [&room] { return room.CanStart && MCTestGuest::DialogText().empty(); });
        CHECK_EQ(MultiPlayer()->RoomNeeds.Features, MCCoopNeeds);
        const MCGuiHandle<MCRoomScreen> screen = RoomScreen();
        REQUIRE(screen);
        MCTwoGames::PlayTo("BEGIN PLANNING", [&screen] { return screen->Seen().CanBegin; });
        screen->PressBegin();

        IntoTheCoopMission(0, play == MCCoopPlay::Pilots ? GiveCampaignPilots(0) : nullptr);
        CheckCoopLoaded();
        const std::filesystem::path guestUnits = folder.Path() / CoopGuestUnitsFile;
        MCTwoGames::PlayTo("the guest's units", [&guestUnits] { return std::filesystem::exists(guestUnits); });
        std::ifstream theirs(guestUnits);
        CHECK_EQ(std::string(std::istreambuf_iterator<char>(theirs), {}), UnitsSeen());

        // Every player's MechWarriors fight with their campaign's state on both games: the host's, which rolls the hits,
        // and the guest's, which shows them.
        if (play == MCCoopPlay::Pilots)
        {
            const std::string campaign = CampaignPilotLines();
            CHECK_EQ(BattlePilotLines(), campaign);
            const std::filesystem::path guestPilots = folder.Path() / CoopGuestPilotsFile;
            MCTwoGames::PlayTo("the guest's pilots",
                               [&guestPilots, &ann] { return std::filesystem::exists(guestPilots) || ann.Ended(); });
            std::ifstream pilots(guestPilots);
            CHECK_EQ(std::string(std::istreambuf_iterator<char>(pilots), {}), campaign);
        }

        // Whether the guest asked for a resend: its process's output is then printed, its drift lines with it.
        bool guestAsked = false;

        if (IsFocused(play))
        {
            guestAsked = PlayFocusAsHost(folder.Path(), play, guest, ann);
        }
        else if (play != MCCoopPlay::Load && play != MCCoopPlay::Pilots)
        {
            if (play == MCCoopPlay::Lossy)
            {
                MakeLossy(HostSeed);
            }

            const MCScriptedRun run = PlayScripted(MCTwoGames::PacedFrame, [&ann] { return ann.Ended(); });
            const std::string ours = Outcome(run);

            // A clean run ends as single player's. With lost and late messages a guest's lost order, move or shot is
            // sent again 1.5 s of the clock later, six of the mission's at the tests' pace, so its battle is another
            // from its first seconds, won big most times and not always (8 Dec: the force fell in 1 of 10 runs, and in
            // a loaded suite on 7 Dec, every time the two games alike): whether it ended as single player's is said, and
            // the end checked, the mission's own, the same on both games.
            if (play == MCCoopPlay::Scripted)
            {
                CHECK(AsSinglePlayer(run));
            }
            else
            {
                CHECK(run.Result != 0);
                std::cout << std::format("  as single player's: {}\n", AsSinglePlayer(run) ? "yes" : "no");
            }

            if (!AsSinglePlayer(run))
            {
                std::cout << ours;
            }

            const std::filesystem::path guestOutcome = folder.Path() / CoopGuestOutcomeFile;
            MCTwoGames::PlayTo("the guest's outcome",
                               [&guestOutcome, &ann] { return std::filesystem::exists(guestOutcome) || ann.Ended(); });
            std::ifstream said(guestOutcome);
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
/// Port-only (Redux HD; the workspace's SPEC-coop.md, "Done means"): two games play 1-1 in co-op over the loopback on
/// the scripted orders, each its own 'Mechs (the host's game running the script and the units' brains, the guest's
/// orders through it): on both, the same objectives decided in the same order and the same result as single player's
/// run, the guest's drift check asking for nothing throughout, and the same units' states and objectives' digest at
/// the end.
/// </summary>
TEST_CASE_ISOLATED("game: two games play 1-1 in co-op on the scripted orders, ending as single player does")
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
/// nothing.
/// </summary>
TEST_CASE_ISOLATED(
    "game: two games in co-op, a guest taking the host's digest and a later hit in one frame asks nothing")
{
    PlayCoop(CoopDigestHitPort, MCCoopPlay::DigestHit);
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

    for (auto& lance : logistics.DropSlots)
    {
        for (MCDropSlot& slot : lance)
        {
            slot.Part.reset();
        }
    }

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
    const MCScriptedRun run = PlayScripted(FixedFrame);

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
    /// <summary>This run's lost messages in the lossy play, in percent (<see cref="SweepLossOption"/>).</summary>
    int32_t SweepLostPercent = LossyLostPercent;
    /// <summary>Whether this run's orders aim at the train first (<see cref="SweepAimOption"/>).</summary>
    bool SweepAimsAtTrain = false;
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
    /// The sweep's force for a drop of <paramref name="weight"/> tons with <paramref name="slots"/> places: as many units
    /// as the weight gives a light 'Mech each (one at least, four at most), each the heaviest of the ladder whose store
    /// row weighs its share or less. Their MechWarriors are picked as they're bought.
    /// </summary>
    std::vector<MCSweepUnit> ChooseForce(MCCampaignScreen& screen, int32_t weight, size_t slots)
    {
        const size_t units = std::clamp<size_t>(
            std::min({SweepMostUnits, slots, static_cast<size_t>(std::max(weight, 0) / SweepLightestMech)}), 1,
            SweepMostUnits);
        const int32_t share = weight / static_cast<int32_t>(units);

        for (const MCSweepChassis& chassis : SweepLadder)
        {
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
    /// most, then keep pace from there.
    /// </summary>
    void SweepFrame()
    {
        using Clock = std::chrono::steady_clock;
        constexpr std::chrono::milliseconds MostBehind{250};
        const auto interval =
            std::chrono::duration_cast<Clock::duration>(std::chrono::duration<double>(FixedFrameSeconds / SweepPace));
        static Clock::time_point due = Clock::now();
        std::this_thread::sleep_until(due);
        MCTestGame::RunFrame(FixedFrameSeconds);
        due = std::max(due + interval, Clock::now() - std::chrono::duration_cast<Clock::duration>(MostBehind));
    }

    /// <summary>The enemy's side, against the players' lead's (MCTeam::Alignment: the Inner Sphere's 1, the clan's -1).</summary>
    int32_t EnemySide(MCMover& lead)
    {
        return -lead.GetAlignment();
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
                found.insert(TerrainObjectPart(std::stoi((*match)[1].str()), std::stoi((*match)[2].str())));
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
        /// <version>" (each pilot's first runs are spread by its number; the mechs' braking, MechBraking's version, 0 for
        /// none, changes their strides).
        /// </summary>
        static std::string Pilots()
        {
            std::string lines = std::format("n {} braking {}\n", MCMechWarrior::NumWarriors, MCMechBrakingVersion());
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

    /// <summary>The campaign master <paramref name="mission"/> is played in and its place there.</summary>
    std::pair<std::string_view, int32_t> MissionPlace(std::string_view mission)
    {
        for (const std::string_view master : CampaignMasters)
        {
            const std::vector<std::string> scenarios = CampaignScenarios(master);
            const auto found = std::ranges::find_if(scenarios, [mission](const std::string& scenario)
                                                    { return SameName(scenario, mission); });

            if (found != scenarios.end())
            {
                return {master, static_cast<int32_t>(found - scenarios.begin())};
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
            const MCCoopLance beside = MCCoopBesideZone(logistics.DropZonePositions[0], CoopZonePlaces(setup.Mission));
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
            PlaySweep(FixedFrame, setup.Cap, [] { return false; }, SweepRunFile(setup, std::nullopt, "trace"));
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

        REQUIRE(room.ChooseCoopMission(setup.Mission));
        MCTwoGames::PlayTo(
            "the mission's data check", [&room] { return room.CanStart && MCTestGuest::DialogText().empty(); },
            SweepFrame);
        CHECK_EQ(MultiPlayer()->RoomNeeds.Features, MCCoopNeeds);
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
            std::ifstream theirs(units);
            CHECK_EQ(std::string(std::istreambuf_iterator<char>(theirs), {}), seen);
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
            std::ifstream file(said);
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
/// guest's, or with <c>--coop-sweep-lag-from file</c> when a co-op host took each (SweepLagFromOption). A co-op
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
