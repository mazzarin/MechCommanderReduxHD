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
#include "abl/MCAblRuntime.h"
#include "abl/MCAblSymbolTable.h"
#include "ai/MCTacticalOrder.h"
#include "gui/MCScreenChange.h"
#include "lib/MCFitIniFile.h"
#include "lib/MCPacketFile.h"
#include "linkup/MCFidpGroup.h"
#include "linkup/MCFidpSession.h"
#include "linkup/MCSessionManager.h"
#include "logistics/MCCampaignMenu.h"
#include "logistics/MCCoopCampaign.h"
#include "logistics/MCCoopOrders.h"
#include "logistics/MCCoopRoom.h"
#include "logistics/MCCoopSession.h"
#include "logistics/MCDeploy.h"
#include "logistics/MCMainMenuModel.h"
#include "logistics/MCMatchMaps.h"
#include "logistics/MCPurMechList.h"
#include "logistics/MCPurPilotList.h"
#include "logistics/MCRoomScreen.h"
#include "logistics/MCStore.h"
#include "logistics/MCUnitLimits.h"
#include "main/MCInventoryList.h"
#include "main/MCLogMech.h"
#include "main/MCLogMechList.h"
#include "main/MCLogWarrior.h"
#include "main/MCLogWarriorList.h"
#include "main/MCLogistics.h"
#include "main/MCGameContext.h"
#include "main/MCGamePaths.h"
#include "main/MCMissionGlobals.h"
#include "mission/MCCoopIds.h"
#include "mission/MCMission.h"
#include "mission/MCScenario.h"
#include "network/MCCoopDrift.h"
#include "network/MCCoopMessages.h"
#include "network/MCMatchFeatures.h"
#include "network/MCMultiPlayer.h"
#include "network/MCMultiPlayerMessages.h"
#include "network/MCRoomEnd.h"
#include "lib/MCFile.h"
#include "object/MCArtillery.h"
#include "object/MCCommander.h"
#include "object/MCForces.h"
#include "object/MCMasterComponent.h"
#include "object/MCMechWarrior.h"
#include "object/MCMover.h"
#include "object/MCMoverGroup.h"
#include "object/MCObjectQueue.h"
#include "object/MCObjectSystem.h"
#include "platform/MCFileSystem.h"

#include <functional>
#include <random>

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
                              .PilotStatus = n % 5};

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
}

TEST_CASE("co-op: the digest, drift and resend messages carry what they say, and a malformed one is refused")
{
    // Enough units for each kind to take more than one message.
    constexpr uint16_t Units = 300;
    constexpr uint64_t Objectives = 0x0123456789abcdefull;
    std::vector<uint32_t> digests;
    std::vector<MCCoopUnitState> states;
    MCCoopDriftReport report{.Objectives = true};

    for (uint16_t i = 0; i < Units; i++)
    {
        states.push_back(MechState(i));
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

    // A unit's state with a status past the last, more locations than a unit has, or armor that isn't a number.
    const std::vector<uint8_t> one = MCCoopUnitMessages(std::span(states).first(1)).front();
    const size_t statusAt = sizeof(MCMPCoopUnitsMessage) + sizeof(uint16_t);
    std::vector<uint8_t> badStatus = one;
    badStatus[statusAt] = static_cast<uint8_t>(MCCoopStatus::Destroyed) + 1;
    CHECK(!MCReadCoopUnits(badStatus).has_value());
    // Past the index, status, presence, wakefulness, side and pilot's status: the body's count.
    const size_t bodyAt = statusAt + sizeof(MCCoopStatus) + 2 * sizeof(uint8_t) + 2 * sizeof(int32_t);
    std::vector<uint8_t> tooMany = one;
    tooMany[bodyAt] = static_cast<uint8_t>(MCCoopMaxLocations + 1);
    CHECK(!MCReadCoopUnits(tooMany).has_value());
    std::vector<uint8_t> notANumber = one;
    const float nan = std::numeric_limits<float>::quiet_NaN();
    std::memcpy(notANumber.data() + notANumber.size() - sizeof(float), &nan, sizeof(nan));
    CHECK(!MCReadCoopUnits(notANumber).has_value());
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
/// mission and needs co-op of every game; CHOOSE MAP doesn't list it, and a packet's name says which mission it plays.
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
    CHECK(MCFileSystem::RemoveFile(GamePath(SavePath, MCCoopRoom::PacketName("mis0101"), MCMatchMapExtension)));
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

    /// <summary>The first of 1-1's objectives' buildings still standing; none when every one is down.</summary>
    std::shared_ptr<MCGameObject> NextObjectiveBuilding()
    {
        // As the script's getTerrainObjectPartID works a building's part out.
        constexpr int32_t BlockObjects = 400;
        constexpr int32_t PartsPerObject = 8;
        constexpr int32_t FirstTerrainPart = 0x1000;

        for (const MCBuildingPlace& place : MissionOneBuildings)
        {
            const int32_t part = (place.Block * BlockObjects + place.Index) * PartsPerObject + FirstTerrainPart;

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

    /// <summary>The players' lead: their first unit still up, by part; none when all are down.</summary>
    std::shared_ptr<MCMover> PlayersLead()
    {
        for (int32_t partId = MCMover::FirstPartId; partId < MCMover::EndPartId; partId++)
        {
            if (const std::shared_ptr<MCMover> mover = GetMoverFromPartId(partId);
                mover != nullptr && IsPlayersCommander(mover->GetCommanderId()) && mover->IsDisabled() == 0 &&
                mover->GetExists() != 0)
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
    /// <summary>The longest a scripted 1-1 is played, in the mission's seconds.</summary>
    constexpr float MissionOneCap = 1200.0f;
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

        while (ScenarioResult == 0 && ScenarioTime < MissionOneCap && !stop())
        {
            if (ScenarioTime >= nextOrders)
            {
                OrderAttackNearest(commander);
                nextOrders = ScenarioTime + OrdersSeconds;
            }

            frame();
            NoteObjectives(last, run.Steps);
        }

        run.Result = ScenarioResult;
        std::cout << std::format("  1-1 ended {} at {:.0f} s, {} objective steps\n", run.Result, ScenarioTime,
                                 run.Steps.size());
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
    /// plays after the load (MCCoopPlay's name).
    /// </summary>
    constexpr std::string_view CoopGuestFolderOption = "coop-guest-folder";
    constexpr std::string_view CoopPortOption = "coop-port";
    constexpr std::string_view CoopPlayOption = "coop-play";
    /// <summary>Each co-op two-game test's port.</summary>
    constexpr std::string_view CoopLoadPort = "29055";
    constexpr std::string_view CoopScriptedPort = "29056";
    constexpr std::string_view CoopLossyPort = "29057";
    constexpr std::string_view CoopSeatsPort = "29058";
    constexpr std::string_view CoopOrdersPort = "29059";
    constexpr std::string_view CoopNewerPort = "29060";
    constexpr std::string_view CoopFieldedPort = "29061";
    constexpr std::string_view CoopCampaignPort = "29062";
    /// <summary>1998's campaign's start file, which the co-op room's new campaign is dealt from.</summary>
    constexpr std::string_view CoopStartFile = "start0";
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
    /// <summary>The file the guest says its scripted run's outcome in (Outcome), after how much it asked for.</summary>
    constexpr std::string_view CoopGuestOutcomeFile = "guest-outcome";
    /// <summary>
    /// The files of the campaign's tests: the guest's save (made from the seats it holds) once it holds the host's; its
    /// word that its planning holds its seat; its save after its orders; the newer copy of the host's campaign it brings.
    /// </summary>
    constexpr std::string_view CoopGuestSaveFile = "guest-save";
    constexpr std::string_view CoopGuestPlannedSignal = "guest-planned";
    constexpr std::string_view CoopGuestOrderedFile = "guest-ordered";
    constexpr std::string_view CoopNewerCopyFile = "newer-copy";
    /// <summary>The fielded test's guest's word: the units the mission fields from the seats, and its start file.</summary>
    constexpr std::string_view CoopGuestFieldedFile = "guest-fielded";
    constexpr std::string_view CoopGuestStartFile = "guest-start";
    /// <summary>
    /// The campaign test's guest's word after each mission (its number after the name): its save once it holds the host's
    /// after the mission, and its scripted run's result.
    /// </summary>
    constexpr std::string_view CoopGuestAfterFile = "guest-after-";
    constexpr std::string_view CoopGuestResultFile = "guest-result-";
    /// <summary>The guest's word that its force for a campaign mission is made, before the mission's number.</summary>
    constexpr std::string_view CoopGuestForceFile = "guest-force-";
    /// <summary>The missions the campaign test plays in a row: 1-1 and 1-2.</summary>
    constexpr size_t MissionsInARow = 2;
    /// <summary>
    /// The longest 1-2 is played on the scripted orders after its cap, its objectives set met on the host as its script
    /// sets them, for the script to end it: in the mission's seconds.
    /// </summary>
    constexpr float CampaignEndCap = 120.0f;
    /// <summary>The newer copy's serial, and the points that mark the host's seat in it.</summary>
    constexpr uint32_t CoopNewerSerial = 5;
    constexpr int32_t CoopNewerMark = 4321;
    /// <summary>
    /// Each game's own seat in its planning, as piece 1's two-seat deal of START0 gives it: the host's seat 0 and the
    /// guest's seat 1 (CoopSeatText).
    /// </summary>
    constexpr std::string_view CoopHostSeat = "force Commando A/BEAST, Firestarter W/LYNX; pilots ; points 2500";
    constexpr std::string_view CoopGuestSeat = "force Commando W/HUNTER; pilots HAWK; points 2500";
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

    /// <summary>
    /// The mission's own units by its numbers, with their commanders: every mate of its enemy's and allies' groups
    /// (MCScenario::LoadGroups' numbering).
    /// </summary>
    std::map<int32_t, int32_t> MissionComputerParts(std::string_view mission)
    {
        constexpr int32_t CommanderParts = 0x180;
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
    /// The briefing, <paramref name="mechs"/> 'Mechs dropped (a co-op player's <paramref name="bought"/> first, by
    /// chassis: it starts with none; else the first of single player's own), and the mission's load, played in
    /// <paramref name="frame"/>s.
    /// </summary>
    void IntoTheMission(size_t mechs, std::span<const std::string_view> bought,
                        const std::function<void()>& frame = MCTwoGames::PacedFrame)
    {
        MCTwoGames::PlayTo("the briefing", [] { return MCCampaignMenu::Shown(); }, frame);
        MCCampaignScreen& screen = MCRemadeTest::CampaignScreen(MCCampaignScreen::MCTab::Briefing);

        if (!bought.empty())
        {
            MCRemadeTest::FieldChassis(screen, bought);
        }

        screen.ChooseTab(MCCampaignScreen::MCTab::Briefing);
        frame();
        const std::vector<std::shared_ptr<MCLogPart>> ready = DroppableUnits();
        REQUIRE(ready.size() >= mechs);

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
    /// The co-op briefing, player <paramref name="player"/>'s 'Mechs dropped (its seat's force, the campaign's deal),
    /// and the mission's load.
    /// </summary>
    void IntoTheCoopMission(int32_t player)
    {
        IntoTheMission(CoopChassis(player).size(), {});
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

    /// <summary>The session's campaign's save as this game makes it from the seats it holds.</summary>
    std::vector<uint8_t> CoopSaveMade()
    {
        const std::expected<std::vector<uint8_t>, std::string> save = CoopSessionHeld().MakeSave();
        REQUIRE(save.has_value());
        return *save;
    }

    /// <summary>Writes <paramref name="bytes"/> as the file <paramref name="path"/>, whole once it's there.</summary>
    void SayBytes(const std::filesystem::path& path, std::span<const uint8_t> bytes)
    {
        std::filesystem::path unfinished = path;
        unfinished += ".part";
        std::ofstream(unfinished, std::ios::binary)
            .write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
        std::filesystem::rename(unfinished, path);
    }

    /// <summary>The bytes of the file <paramref name="path"/>.</summary>
    std::vector<uint8_t> BytesSaid(const std::filesystem::path& path)
    {
        std::ifstream file(path, std::ios::binary);
        return {std::istreambuf_iterator<char>(file), {}};
    }

    /// <summary>Whether a guest holds the campaign the host's table tells, at its serial, and is seated in it.</summary>
    bool HoldsHostsCampaign()
    {
        const MCOptionalRef<MCCoopSession> session = MCCoopSession::Current();
        return session.has_value() && !session->get().Campaign.Id.empty() &&
               session->get().Campaign.Id == session->get().Table().CampaignId &&
               session->get().Campaign.Serial == session->get().Table().Serial && session->get().OwnSeat().has_value();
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
        /// <summary>The campaign's seats and save only, to the planning (each game's own seat in it).</summary>
        Seats,
        /// <summary>The seats, then a logistics operation of the host's own and the guest's through the host.</summary>
        Orders,
        /// <summary>The host's kept campaign, the guest bringing a newer copy of it.</summary>
        Newer,
        /// <summary>The seats' first 'Mechs and MechWarriors changed on the host, then the load: fielded as changed.</summary>
        Fielded,
        /// <summary>1-1 then 1-2 from the campaign's deal, the results taken after each and the room on to the next.</summary>
        Campaign,
    };

    constexpr std::array<std::string_view, 8> CoopPlayNames{"load",   "scripted", "lossy",   "seats",
                                                            "orders", "newer",    "fielded", "campaign"};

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

    /// <summary>
    /// The lossy run's network, from here on: of this game's messages (guaranteed ones, verifies and resends too), one in
    /// ten lost and one in five held 50 to 300 ms, later ones passing it; the dice seeded by <paramref name="seed"/>.
    /// </summary>
    void MakeLossy(uint32_t seed)
    {
        constexpr double LostShare = 0.1;
        constexpr double LateShare = 0.2;
        constexpr uint32_t LeastLateMs = 50;
        constexpr uint32_t MostLateMs = 300;
        const auto dice = std::make_shared<std::mt19937>(seed);
        MultiPlayer()->SessionManager->SendFault = [dice](uint32_t, std::span<const uint8_t>)
        {
            const double roll = std::uniform_real_distribution<double>(0.0, 1.0)(*dice);

            if (roll < LostShare)
            {
                return MCSessionManager::MCSendFault{.Lost = true};
            }

            if (roll < LostShare + LateShare)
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

        for (int32_t i = 0; i < MultiPlayer()->NumMovers; i++)
        {
            const std::shared_ptr<MCMover> mover = LockObject(MultiPlayer()->MoverRoster[static_cast<size_t>(i)]);

            if (mover == nullptr)
            {
                text += std::format("unit {} gone\n", i);
                continue;
            }

            const MCCoopUnitState state = MCCoopStateOf(*mover, static_cast<uint16_t>(i));
            text += std::format(
                "unit {} {} status {} exists {} awake {} side {} pilot {} internal {} armor {} ({:08x})\n", i,
                mover->IconName, static_cast<int32_t>(state.Status), state.Exists, state.Awake, state.Alignment,
                state.PilotStatus, std::ranges::fold_left(state.Internal, 0.0f, std::plus{}),
                std::ranges::fold_left(state.Armor, 0.0f, std::plus{}), MCCoopUnitDigest(state));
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
                                     return MCStore::Lists(*item) && MCStore::MostParts(item->Count) >= 2 &&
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
        const int32_t salePrice = MCStore::SalePrice(*spare);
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
        const int32_t mechPrice = MCStore::SalePrice(**sold);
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

            for (MCLogMech::ArmorPoints& location : mech.Armor)
            {
                location.CurArmor = location.CurArmor > ArmourCut ? location.CurArmor - ArmourCut : 0;
                armour += location.CurArmor;
            }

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

    /// <summary>The armour mission unit <paramref name="mover"/> has left, all its locations'.</summary>
    float ArmourLeft(MCMover& mover)
    {
        const MCCoopUnitState state = MCCoopStateOf(mover, 0);
        return std::ranges::fold_left(state.Armor, 0.0f, std::plus{});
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
    /// A co-op operation (<paramref name="give"/>, MCCoopOrders') given and done: the host's here, a guest's once the
    /// host has answered it.
    /// </summary>
    void GiveDone(const std::function<std::optional<MCCoopAnswer>()>& give)
    {
        MCCoopSession& session = CoopSessionHeld();
        const uint16_t answered = session.OrdersAnswered;

        if (const std::optional<MCCoopAnswer> answer = give(); answer.has_value())
        {
            REQUIRE_EQ(*answer, MCCoopAnswer::Done);
            return;
        }

        MCTwoGames::PlayTo("the host's answer", [&session, answered] { return session.OrdersAnswered != answered; });
        REQUIRE_EQ(session.LastAnswer, MCCoopAnswer::Done);
    }

    /// <summary>
    /// This player's force for a co-op campaign mission after the first, made at the briefing as a player makes it: a
    /// 'Mech single player won't drop stays (a damaged engine, a location destroyed: co-op has no repairs yet); when no
    /// unit can drop, the store's cheapest 'Mech the points pay for bought, put in the force and boarded by the
    /// healthiest spare MechWarrior. How many it drops: as many as it fielded in 1-1, fewer when it has fewer.
    /// </summary>
    size_t CampaignForce(int32_t player)
    {
        MCTwoGames::PlayTo("the briefing", [] { return MCCampaignMenu::Shown(); });

        if (DroppableUnits().empty())
        {
            const std::vector<std::shared_ptr<MCPurMech>>& store = GlobalLog()->PurMechList->Mechs;
            std::optional<size_t> cheapest;

            for (size_t mech = 0; mech < store.size(); mech++)
            {
                const auto price = [&store](size_t at) { return store[at]->Variants[store[at]->CurVariant]->Cost; };

                if (store[mech] != nullptr && MCStore::WhyNotBuy(*store[mech]) == MCStore::MCRefusal::None &&
                    (!cheapest.has_value() || price(mech) < price(*cheapest)))
                {
                    cheapest = mech;
                }
            }

            if (!cheapest.has_value())
            {
                std::cout << std::format("  no 'Mech to buy: {}; points {}\n", CoopSeatDetail(), ResourcePoints);
            }

            REQUIRE(cheapest.has_value());
            const MCPurMech& bought = *store[*cheapest];
            const std::string name = bought.Variants[bought.CurVariant]->FileName;
            GiveDone([&] { return MCCoopOrders::BuyMechs(static_cast<int16_t>(*cheapest), bought.CurVariant, 1); });
            const std::vector<std::shared_ptr<MCLogMech>>& spares = GlobalLog()->MechList->Mechs;
            const auto spare = std::ranges::find(spares, name, &MCLogMech::FileName);
            REQUIRE(spare != spares.end());
            const auto spareIndex = static_cast<int16_t>(spare - spares.begin());
            GiveDone([spareIndex] { return MCCoopOrders::JoinForce(MCCoopUnitKind::Mech, spareIndex); });
            const std::vector<std::shared_ptr<MCLogMech>>& force = GlobalLog()->ForceMechList->Mechs;
            const auto joined = std::ranges::find_if(force, [&name](const std::shared_ptr<MCLogMech>& mech)
                                                     { return mech->FileName == name && mech->PilotIndex < 0; });
            const std::vector<std::shared_ptr<MCLogWarrior>>& pilots = GlobalLog()->WarriorList->Warriors;
            const auto healthiest = std::ranges::max_element(pilots, {}, &MCLogWarrior::Health);
            REQUIRE(joined != force.end());
            REQUIRE(healthiest != pilots.end());
            const auto pilot = static_cast<int16_t>(healthiest - pilots.begin());
            const auto mech = static_cast<int16_t>(joined - force.begin());
            GiveDone([pilot, mech] { return MCCoopOrders::BoardPilot(pilot, mech); });
            std::cout << std::format("  player {} bought a {} for the mission: {}\n", player, name, CoopSeatDetail());
        }

        const size_t units = std::min(CoopChassis(player).size(), DroppableUnits().size());

        if (units == 0)
        {
            std::cout << std::format("  no unit to drop: {}\n", CoopSeatDetail());
        }

        REQUIRE(units > 0);
        return units;
    }

    /// <summary>What a co-op seat holds that a mission's results change, as the host's game holds it.</summary>
    struct MCSeatHeld
    {
        int32_t Points = 0;
        /// <summary>Each MechWarrior's skills and skill points, by callsign.</summary>
        std::map<std::string,
                 std::pair<std::array<char, MCLogWarrior::NumSkills>, std::array<float, MCLogWarrior::NumSkills>>>
            Pilots;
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
    /// The host's checks of a co-op mission's results, the campaign saved after it (the room hosted again): as the rules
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
            CHECK_EQ(now[seat].Points, before[seat].Points + after.Shares[seat]);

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

    /// <summary>For a failure's log: packet <paramref name="packet"/>'s lines that differ, the guest's then the host's.</summary>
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
                std::cout << std::format("      line {}: \"{}\" and \"{}\"\n", line, guest, host);
                said++;
            }
        }
    }

    /// <summary>
    /// For a failure's log: where two co-op saves differ: their facts (serial, mission, players), then each seat's image
    /// the same or not, and each differing one's packets' lines that differ.
    /// </summary>
    void SaySaveDifference(std::span<const uint8_t> guests, std::span<const uint8_t> hosts)
    {
        for (const auto& [whose, save] : {std::pair{"guest's", guests}, std::pair{"host's", hosts}})
        {
            if (const std::expected<MCCoopCopy, std::string> facts = MCCoopCampaign::Facts(save); facts.has_value())
            {
                std::cout << std::format("  the {} save: serial {}, mission {}, planet {}, {} seats\n", whose,
                                         facts->Serial, facts->Mission, facts->Planet, facts->Names.size());
            }
            else
            {
                std::cout << std::format("  the {} save isn't read: {}\n", whose, facts.error());
            }
        }

        const auto guestSeats = MCCoopCampaign::SeatImages(guests);
        const auto hostSeats = MCCoopCampaign::SeatImages(hosts);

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
    /// The host: plays 1-2 on the scripted orders; when it hasn't ended within the scripted cap, its objectives set met
    /// on the host's game as its script sets them, the script then ending it (a result sent, so every game ends). Said
    /// which it was.
    /// </summary>
    MCScriptedRun PlayCampaignMission(MCTestGuest::PeerProcess& ann)
    {
        MCScriptedRun run = PlayScripted(MCTwoGames::PacedFrame, [&ann] { return ann.Ended(); });

        if (run.Result != 0)
        {
            std::cout << std::format("  the mission ended on its own: result {}\n", run.Result);
            return run;
        }

        std::cout
            << "  the mission didn't end in its cap: its objectives set met on the host, for its script to end it\n";
        MCObjectiveList& objectives = Scenario()->Objectives;

        for (int32_t i = 0; i < objectives.Count(); i++)
        {
            objectives.SetStatus(i, MCScenarioObjective::Succeeded);
        }

        const float until = ScenarioTime + CampaignEndCap;
        MCTwoGames::PlayTo("the script's end", [until] { return ScenarioResult != 0 || ScenarioTime > until; });
        run.Result = ScenarioResult;
        std::cout << std::format("  the script ended it: result {}\n", run.Result);
        return run;
    }

    /// <summary>
    /// The guest's part of the campaign test: 1-1 then 1-2 from the campaign's deal, saying after each its result and its
    /// save once it holds the host's after the mission.
    /// </summary>
    void PlayCampaignAsGuest(const std::filesystem::path& folder)
    {
        for (size_t mission = 0; mission < MissionsInARow; mission++)
        {
            MCCoopSession& session = CoopSessionHeld();
            const uint32_t serial = session.Campaign.Serial;

            if (mission == 0)
            {
                IntoTheCoopMission(1);
            }
            else
            {
                const size_t units = CampaignForce(1);
                MCTwoGames::Say(folder / std::format("{}{}", CoopGuestForceFile, mission), "made");
                IntoTheMission(units, {});
            }

            const MCScriptedRun run =
                PlayScripted(MCTwoGames::PacedFrame, [] { return std::filesystem::exists(MCTwoGames::HostEnded); });
            MCTwoGames::Say(folder / std::format("{}{}", CoopGuestResultFile, mission), std::format("{}", run.Result));
            // The host's rematch: back in its room, the campaign's save after the mission taken.
            MCTwoGames::PlayTo("the host's save after the mission",
                               [serial]
                               {
                                   return HoldsHostsCampaign() && CoopSessionHeld().Campaign.Serial > serial &&
                                          MultiPlayer()->InMission == 0;
                               });
            SayBytes(folder / std::format("{}{}", CoopGuestAfterFile, mission), CoopSaveMade());
        }
    }

    /// <summary>
    /// The host's part of the campaign test, the room's first planning begun: 1-1 then 1-2, each won or lost as it plays
    /// out; after each, the room hosted again (REMATCH) at the campaign's next mission, the guest back in its seat, both
    /// games' saves byte for byte the same, and the results as the rules say (<see cref="CheckAfterMission"/>).
    /// </summary>
    void PlayCampaignAsHost(const std::filesystem::path& folder, MCTestGuest::PeerProcess& ann)
    {
        MCCoopSession& session = CoopSessionHeld();
        MCSessionManager& manager = *MultiPlayer()->SessionManager;

        for (size_t mission = 0; mission < MissionsInARow; mission++)
        {
            MCTest::Scope scope(std::format("campaign mission {}", mission));
            const auto played = static_cast<int32_t>(mission);
            REQUIRE_EQ(session.Campaign.Mission, played);
            const uint32_t turn = session.Campaign.DealTurn;
            const uint32_t serial = session.Campaign.Serial;
            // The seats before it, as the planning holds them, every player's force made.
            MCTwoGames::PlayTo("the briefing", [] { return MCCampaignMenu::Shown(); });
            size_t units = CoopChassis(0).size();

            if (mission > 0)
            {
                units = CampaignForce(0);
                const std::filesystem::path guestForce = folder / std::format("{}{}", CoopGuestForceFile, mission);
                MCTwoGames::PlayTo("the guest's force",
                                   [&guestForce, &ann] { return std::filesystem::exists(guestForce) || ann.Ended(); });
            }

            const std::vector<MCSeatHeld> before = SeatsHeld(session);
            IntoTheMission(units, {});

            const MCScriptedRun run = mission == 0
                                          ? PlayScripted(MCTwoGames::PacedFrame, [&ann] { return ann.Ended(); })
                                          : PlayCampaignMission(ann);
            REQUIRE(run.Result != 0);
            std::cout << std::format("  campaign mission {} ended {} at {:.0f} s\n", mission, run.Result, ScenarioTime);
            const std::filesystem::path guestResult = folder / std::format("{}{}", CoopGuestResultFile, mission);
            MCTwoGames::PlayTo("the guest's result",
                               [&guestResult, &ann] { return std::filesystem::exists(guestResult) || ann.Ended(); });
            std::ifstream said(guestResult);
            CHECK_EQ(std::string(std::istreambuf_iterator<char>(said), {}), std::format("{}", run.Result));

            // REMATCH from the results: the guest told, the room hosted again at the campaign's mission.
            MCTwoGames::PlayTo("the results", [] { return Mission()->ResultsUp() && MCRoomEnd::OffersRematch(); });
            const std::shared_ptr<MCFidpSession> matchRoom = manager.CurrentSession();
            MCRoomEnd::Rematch();
            MCTwoGames::PlayTo("the room again",
                               [&]
                               {
                                   return GlobalLog() != nullptr && MCTestGuest::InRoom() &&
                                          manager.CurrentSession() != nullptr && manager.CurrentSession() != matchRoom;
                               });
            MCTwoGames::PlayTo("the guest back and seated",
                               []
                               {
                                   return MCTestGuest::PlayerNamed(CoopGuestName) != nullptr &&
                                          GlobalLog()->Room.CanStart && MCTestGuest::DialogText().empty();
                               });
            CHECK(session.Campaign.Serial > serial);
            CHECK_EQ(session.Campaign.SeatOf(manager.MyPlayerID), std::optional<size_t>(0));
            CHECK_EQ(session.Campaign.SeatOf(MCTestGuest::PlayerNamed(CoopGuestName)->Id), std::optional<size_t>(1));
            CheckAfterMission(session, before, turn, played);

            // Every game's copy of the save the same, the host's kept.
            const std::filesystem::path guestSave = folder / std::format("{}{}", CoopGuestAfterFile, mission);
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

            if (mission + 1 < MissionsInARow)
            {
                const MCGuiHandle<MCRoomScreen> screen = RoomScreen();
                REQUIRE(screen);
                MCTwoGames::PlayTo("BEGIN PLANNING", [&screen] { return screen->Seen().CanBegin; });
                screen->PressBegin();
            }
        }
    }

    /// <summary>
    /// The guest's game: joins the host's co-op room at <paramref name="port"/>, is seated in its campaign and takes its
    /// save, loads the mission, says the units it has, and plays on as <paramref name="play"/> says, saying its outcome.
    /// </summary>
    void PlayCoopAsGuest(const std::filesystem::path& folder, std::string_view port, MCCoopPlay play)
    {
        MCTwoGames::HostEnded = folder / CoopHostEndedSignal;
        REQUIRE(MCTestGame::StartLogistics());
        MCTestGuest::OpenLan();
        MCTwoGames::PlayTo("the host's room",
                           [&folder] { return std::filesystem::exists(folder / CoopHostingSignal); });

        // A newer copy of the host's campaign, kept before joining.
        if (play == MCCoopPlay::Newer)
        {
            REQUIRE_EQ(MCCoopCampaign::KeepCopy(BytesSaid(folder / CoopNewerCopyFile)), MCCoopKept::Kept);
        }

        MCTestGuest::JoinFromLan(port, CoopGuestName);
        MCTwoGames::PlayTo("the host's campaign", HoldsHostsCampaign);
        SayBytes(folder / CoopGuestSaveFile, CoopSaveMade());

        if (play == MCCoopPlay::Newer)
        {
            return;
        }

        MCTwoGames::PlayTo("the briefing", [] { return MCCampaignMenu::Shown(); });
        CHECK_EQ(CoopSeatText(), CoopGuestSeat);

        if (play == MCCoopPlay::Seats)
        {
            MCTwoGames::Say(folder / CoopGuestPlannedSignal, "1");
            return;
        }

        if (play == MCCoopPlay::Orders)
        {
            GuestOrders();
            SayBytes(folder / CoopGuestOrderedFile, CoopSaveMade());
            return;
        }

        if (play == MCCoopPlay::Campaign)
        {
            PlayCampaignAsGuest(folder);
            return;
        }

        // The fielded test: this seat's first 'Mech as the host changed it (the host's own changed first, its state
        // ahead of this seat's).
        if (play == MCCoopPlay::Fielded)
        {
            MCTwoGames::PlayTo("the host's change of this seat", OwnFirstMechChanged);
        }

        IntoTheCoopMission(1);
        CheckCoopLoaded();

        if (play == MCCoopPlay::Fielded)
        {
            MCTwoGames::Say(folder / CoopGuestStartFile, StartFileSeen());
            MCTwoGames::Say(folder / CoopGuestFieldedFile, FieldedSeen());
        }

        MCTwoGames::Say(folder / CoopGuestUnitsFile, UnitsSeen());

        if (play == MCCoopPlay::Load)
        {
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
        std::ifstream theirs(theirsFile);
        CHECK_EQ(std::string(std::istreambuf_iterator<char>(theirs), {}), ours);
        std::ifstream theirStart(folder / CoopGuestStartFile);
        const std::string start = StartFileSeen();
        CHECK_EQ(std::string(std::istreambuf_iterator<char>(theirStart), {}), start);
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
        // The newer copy's test: the host keeps a copy of a campaign, the guest a newer one (its host's seat marked).
        std::string kept;

        if (play == MCCoopPlay::Newer)
        {
            MCCoopCampaign campaign;
            REQUIRE(campaign.Seat(MCCoopSeatKey(), CoopHostName, 0).has_value());
            REQUIRE(campaign.DealStart(CoopStartFile));
            campaign.Serial = CoopNewerSerial - 1;
            const std::expected<std::vector<uint8_t>, std::string> older = campaign.Image();
            REQUIRE(older.has_value());
            REQUIRE_EQ(MCCoopCampaign::KeepCopy(*older), MCCoopKept::Kept);
            campaign.Seats[0].Company.ResourcePoints = CoopNewerMark;
            campaign.Serial = CoopNewerSerial;
            const std::expected<std::vector<uint8_t>, std::string> newer = campaign.Image();
            REQUIRE(newer.has_value());
            SayBytes(folder.Path() / CoopNewerCopyFile, *newer);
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
        REQUIRE((kept.empty() ? MCCoopSession::HostNew(CoopStartFile) : MCCoopSession::HostKept(kept)));
        MCTwoGames::PlayTo("the mission's data check and the guest seated",
                           [&room] { return room.CanStart && MCTestGuest::DialogText().empty(); });
        CHECK_EQ(MultiPlayer()->RoomNeeds.Features, MCCoopNeeds);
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

        // The guest's newer copy is the one the room plays: the host's seat as marked in it.
        if (play == MCCoopPlay::Newer)
        {
            CHECK(session.Campaign.Serial >= CoopNewerSerial);
            CHECK_EQ(session.Campaign.Seats[0].Company.ResourcePoints, CoopNewerMark);
            CHECK(ann.Passed());
            return;
        }

        const MCGuiHandle<MCRoomScreen> screen = RoomScreen();
        REQUIRE(screen);
        MCTwoGames::PlayTo("BEGIN PLANNING", [&screen] { return screen->Seen().CanBegin; });
        screen->PressBegin();
        MCTwoGames::PlayTo("the briefing", [] { return MCCampaignMenu::Shown(); });
        CHECK_EQ(CoopSeatText(), CoopHostSeat);

        if (play == MCCoopPlay::Seats)
        {
            MCTwoGames::PlayTo(
                "the guest's planning", [&folder, &ann]
                { return std::filesystem::exists(folder.Path() / CoopGuestPlannedSignal) || ann.Ended(); });
            CHECK(ann.Passed());
            return;
        }

        if (play == MCCoopPlay::Orders)
        {
            // The host's own operation: done here, its seat's state sent; then the guest's through it.
            const std::vector<std::shared_ptr<MCLogInventoryItem>>& parts = GlobalLog()->PurchaseComponents->Items;
            const int32_t points = ResourcePoints;
            const auto part =
                std::ranges::find_if(parts,
                                     [points](const std::shared_ptr<MCLogInventoryItem>& item)
                                     {
                                         return MCStore::Lists(*item) && item->Count != 0 &&
                                                MasterComponentList[item->MasterID].ResourcePoints <= points;
                                     });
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

        if (play == MCCoopPlay::Campaign)
        {
            PlayCampaignAsHost(folder.Path(), ann);
            CHECK(ann.Passed());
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

        IntoTheCoopMission(0);
        CheckCoopLoaded();
        const std::filesystem::path guestUnits = folder.Path() / CoopGuestUnitsFile;
        MCTwoGames::PlayTo("the guest's units", [&guestUnits] { return std::filesystem::exists(guestUnits); });
        std::ifstream theirs(guestUnits);
        CHECK_EQ(std::string(std::istreambuf_iterator<char>(theirs), {}), UnitsSeen());

        if (play == MCCoopPlay::Fielded)
        {
            CheckFielded(folder.Path(), changed);
            CHECK(ann.Passed());
            return;
        }

        // Whether the guest asked for a resend: its process's output is then printed, its drift lines with it.
        bool guestAsked = false;

        if (play != MCCoopPlay::Load)
        {
            if (play == MCCoopPlay::Lossy)
            {
                MakeLossy(HostSeed);
            }

            const MCScriptedRun run = PlayScripted(MCTwoGames::PacedFrame, [&ann] { return ann.Ended(); });
            const std::string ours = Outcome(run);
            CHECK(AsSinglePlayer(run));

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

        PlayCoopAsHost(port, play);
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
/// Port-only (Redux HD; the workspace's SPEC-coop.md, "Done means"): as the test before, with one in ten of each game's
/// messages lost and one in five late (50-300 ms, later ones passing them): still the same objectives in the same
/// order, the same result and the same digests at the end.
/// </summary>
TEST_CASE_ISOLATED("game: two games play 1-1 in co-op with lost and late messages, ending as single player does")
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
/// Port-only (Redux HD; the workspace's SPEC-coop.md, "Seats and the save"): the host hosts the copy it keeps of a
/// campaign; the guest joining keeps a newer copy of it, which it sends: the room plays that one (the host's seat as
/// marked in it), and both games hold the same save.
/// </summary>
TEST_CASE_ISOLATED("game: co-op campaign: a guest's newer copy of the host's campaign is the one the room plays")
{
    PlayCoop(CoopNewerPort, MCCoopPlay::Newer);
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
/// Port-only (Redux HD; the workspace's SPEC-coop.md, "After the mission" and "Done means"): two games play the new
/// campaign's 1-1 on the scripted orders, then 1-2 from the campaign's deal (ended on the host as its script would when
/// it doesn't end in its cap). After each, the host's REMATCH hosts the room again at the campaign's next mission, the
/// guest back in its seat by its key; both games' saves are byte for byte the same; each seat's points are its own plus
/// its share of the earnings, each salvaged 'Mech is in the seat of the unit that disabled it, the parts and the rest
/// are dealt in turn from the deal's turn, which moves on a seat, and a MechWarrior's skills change only on the seat that
/// fielded it.
/// </summary>
TEST_CASE_ISOLATED("game: co-op campaign: two games play 1-1 then 1-2, the results each seat's as the rules say")
{
    PlayCoop(CoopCampaignPort, MCCoopPlay::Campaign);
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
