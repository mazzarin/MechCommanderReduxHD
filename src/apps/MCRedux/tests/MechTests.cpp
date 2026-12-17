#include "stdafx.h"
#include "MCTest.h"
#include "TestGame.h"
#include "fakes/MCMemoryFileSource.h"
#include "fakes/MCScriptedRandom.h"
#include "lib/MCFitIniFile.h"
#include "lib/MCPacketFile.h"
#include "main/MCGameContext.h"
#include "main/MCGamePaths.h"
#include "main/MCMissionGlobals.h"
#include "object/MCBattleMech.h"
#include "object/MCBattleMechType.h"
#include "object/MCMechGameSystem.h"
#include "object/MCObjectSystem.h"
#include "object/MCObjectTypeManager.h"
#include "sprite/MCMechActor.h"

namespace
{
    /// <summary>The raw roll (as <c>rand</c> gives it) that makes RandomNumber(<paramref name="range"/>) return
    /// <paramref name="value"/>.</summary>
    int32_t RawRoll(int32_t value, int32_t range)
    {
        return (value * 0x8000 + range - 1) / range;
    }

    /// <summary>Saves a global table's bytes and puts them back when the test ends.</summary>
    template <typename T> class Restore
    {
    public:
        explicit Restore(T& table) : _Table(table) { std::memcpy(_Saved.data(), &table, sizeof(T)); }
        ~Restore() { std::memcpy(&_Table, _Saved.data(), sizeof(T)); }
        Restore(const Restore&) = delete;
        Restore& operator=(const Restore&) = delete;

    private:
        T& _Table;
        std::array<uint8_t, sizeof(T)> _Saved{};
    };

    /// <summary>Saves a global's value and puts it back when the test ends.</summary>
    template <typename T> class RestoreValue
    {
    public:
        explicit RestoreValue(T& value) : _Value(value), _Saved(value) {}
        ~RestoreValue() { _Value = _Saved; }
        RestoreValue(const RestoreValue&) = delete;
        RestoreValue& operator=(const RestoreValue&) = delete;

    private:
        T& _Value;
        T _Saved;
    };

    /// <summary>
    /// The armor location a shot from no one lands on: the dice give the side (the angle, -180..179 degrees) and
    /// the roll (0..99) against the hit location table.
    /// </summary>
    int32_t HitLocation(MCBattleMech& mech, MCScriptedRandom& dice, int32_t attackSource, int32_t angle, int32_t roll)
    {
        dice.Returns({RawRoll(angle + 180, 360), RawRoll(roll, 100)});
        return mech.CalcHitLocation(std::nullopt, -1, attackSource, 0);
    }

    /// <summary>
    /// The hot spots of every 'Mech type of the game's object types, read as the type's load reads them. One type (the
    /// Puma's) has no such files in the game.
    /// </summary>
    std::vector<std::shared_ptr<MCBattleMechType>> EveryMechsHotSpots()
    {
        std::vector<std::shared_ptr<MCBattleMechType>> mechs;
        MCPacketFile types;
        REQUIRE_EQ(types.Open(GamePath(ObjectPath, "object2", ".pak")), 0);

        for (int32_t number = 0; number < types.GetNumPackets(); ++number)
        {
            MCFitIniFile fit;

            if (types.SeekPacket(number) != 0 || types.GetPacketSize() == 0 ||
                fit.Open(types, static_cast<uint32_t>(types.GetPacketSize())) != 0 || fit.SeekBlock("HotSpots") != 0)
            {
                continue;
            }

            auto mech = std::make_shared<MCBattleMechType>();
            mech->Name = fit.Read<std::string>("HotSpotFileName").value_or("");

            if (mech->LoadHotSpots(fit) == 0)
            {
                mechs.push_back(std::move(mech));
            }
        }

        return mechs;
    }

    /// <summary>World units per unit of a hot spot file (MCBattleMech::PlaceHotSpot's).</summary>
    constexpr float HotSpotScale = 20.0f;

    /// <summary>Where a hot spot stands on its 'Mech, in world units: to its front, to its left and up.</summary>
    struct HotSpotPlace
    {
        float Front = 0.0f;
        float Side = 0.0f;
        float Up = 0.0f;
    };

    /// <summary>The mean place of <paramref name="hotSpot"/> over the frames of packet <paramref name="packet"/>.</summary>
    HotSpotPlace MeanHotSpot(const MCBattleMechType& type, uint32_t packet, uint32_t hotSpot)
    {
        const uint32_t frames = type.NumFramesPerHotSpot[packet];
        const std::span<const float> offsets = type.GestureHotSpots(packet).subspan(
            static_cast<size_t>(frames) * hotSpot * 3, static_cast<size_t>(frames) * 3);
        HotSpotPlace mean;

        for (uint32_t frame = 0; frame < frames; ++frame)
        {
            const std::span<const float> at = offsets.subspan(static_cast<size_t>(frame) * 3, 3);
            const float scale = HotSpotScale / static_cast<float>(frames);
            // A 'Mech faces +X and -Y alike in its file (PlaceHotSpot turns it by its facing).
            mean.Front += (at[0] - at[1]) / std::numbers::sqrt2_v<float> * scale;
            mean.Side += (at[0] + at[1]) / std::numbers::sqrt2_v<float> * scale;
            mean.Up += at[2] * scale;
        }

        return mean;
    }
}

/// <summary>
/// Where a shot lands on a mech, by the hit location table (MCX.EXE's, as gamesys.fit has it): a direct-fire shot
/// (attack source 0) hits the middle section, and from the front each of the torsos and arms takes a fifth of the
/// hits; from the left the left torso a quarter, the left arm half, the rear left torso a quarter. A shot from
/// above (attack source 2) hits the high section: from the front the head 30%, the centre torso 20%, the side
/// torsos 25% each; from behind the head and the three rear torsos.
/// </summary>
TEST_CASE("mech: a shot's armor location follows the hit location table for its side and section")
{
    MCTestContextScope scope;
    MCScriptedRandom& dice = scope.Context().SetRandom(std::make_unique<MCScriptedRandom>());
    const auto mech = std::make_shared<MCBattleMech>();

    // The middle section from the front: 20 points each to the centre torso, side torsos and arms.
    const std::array<std::pair<int32_t, int32_t>, 8> front = {{{0, MechCenterTorso},
                                                               {19, MechCenterTorso},
                                                               {20, MechLeftTorso},
                                                               {39, MechLeftTorso},
                                                               {40, MechRightTorso},
                                                               {60, MechLeftArm},
                                                               {80, MechRightArm},
                                                               {99, MechRightArm}}};

    for (const auto& [roll, location] : front)
    {
        MCTest::Scope rollScope(std::format("front roll {}", roll));
        CHECK_EQ(HitLocation(*mech, dice, 0, 0, roll), location);
    }

    // From the left (-90 degrees): the left torso, the left arm, the rear of the left torso.
    const std::array<std::pair<int32_t, int32_t>, 5> left = {
        {{0, MechLeftTorso}, {24, MechLeftTorso}, {25, MechLeftArm}, {74, MechLeftArm}, {75, 9}}};

    for (const auto& [roll, location] : left)
    {
        MCTest::Scope rollScope(std::format("left roll {}", roll));
        CHECK_EQ(HitLocation(*mech, dice, 0, -90, roll), location);
    }

    // From the right (90 degrees): the mirror image.
    CHECK_EQ(HitLocation(*mech, dice, 0, 90, 0), MechRightTorso);
    CHECK_EQ(HitLocation(*mech, dice, 0, 90, 30), MechRightArm);
    CHECK_EQ(HitLocation(*mech, dice, 0, 90, 80), 10);

    // The high section from the front and from behind (-180 degrees).
    CHECK_EQ(HitLocation(*mech, dice, 2, 0, 29), MechHead);
    CHECK_EQ(HitLocation(*mech, dice, 2, 0, 30), MechCenterTorso);
    CHECK_EQ(HitLocation(*mech, dice, 2, 0, 50), MechLeftTorso);
    CHECK_EQ(HitLocation(*mech, dice, 2, 0, 75), MechRightTorso);
    CHECK_EQ(HitLocation(*mech, dice, 2, -180, 29), MechHead);
    CHECK_EQ(HitLocation(*mech, dice, 2, -180, 30), 8);
    CHECK_EQ(HitLocation(*mech, dice, 2, -180, 50), 9);
    CHECK_EQ(HitLocation(*mech, dice, 2, -180, 99), 10);

    // The edges of the sides: 45 degrees is still the front, 135 already the rear.
    CHECK_EQ(HitLocation(*mech, dice, 2, 45, 99), MechRightTorso);
    CHECK_EQ(HitLocation(*mech, dice, 2, 135, 99), 10);
    CHECK_EQ(dice.Remaining(), static_cast<size_t>(0));
}

/// <summary>
/// A hit on a destroyed location passes inward (MechTransferHitTable, MCX.EXE's data): the head and the side torsos
/// to the centre torso, an arm or a leg to its side torso; the centre torso has nowhere to go (-1).
/// </summary>
TEST_CASE("mech: a hit on a destroyed location passes to the location inside it")
{
    const auto mech = std::make_shared<MCBattleMech>();
    CHECK_EQ(mech->TransferHitLocation(MechHead), static_cast<int32_t>(MechCenterTorso));
    CHECK_EQ(mech->TransferHitLocation(MechCenterTorso), -1);
    CHECK_EQ(mech->TransferHitLocation(MechLeftTorso), static_cast<int32_t>(MechCenterTorso));
    CHECK_EQ(mech->TransferHitLocation(MechRightTorso), static_cast<int32_t>(MechCenterTorso));
    CHECK_EQ(mech->TransferHitLocation(MechLeftArm), static_cast<int32_t>(MechLeftTorso));
    CHECK_EQ(mech->TransferHitLocation(MechRightArm), static_cast<int32_t>(MechRightTorso));
    CHECK_EQ(mech->TransferHitLocation(MechLeftLeg), static_cast<int32_t>(MechLeftTorso));
    CHECK_EQ(mech->TransferHitLocation(MechRightLeg), static_cast<int32_t>(MechRightTorso));
}

/// <summary>
/// A new mech has a mech's eight body locations and eleven armor locations, stands on both legs, owns no smoke or
/// jump jet effects, and is of the light class until its profile says otherwise.
/// </summary>
TEST_CASE("mech: a new mech has eight body and eleven armor locations, and nothing burning")
{
    const auto mech = std::make_shared<MCBattleMech>();
    CHECK(mech->ObjectClass == MCObjectClass::BattleMech);
    CHECK_EQ(mech->NumBodyLocations(), NumMechBodyLocations);
    CHECK_EQ(mech->NumArmorLocations(), NumMechArmorLocations);
    CHECK_EQ(static_cast<int32_t>(mech->LegStatus), 0);
    CHECK_EQ(mech->IsCrippled(), 0);
    CHECK_EQ(mech->CanMove(), 1);
    CHECK_EQ(mech->CanJump(), 0);
    CHECK_EQ(static_cast<int32_t>(mech->MechClass), 1);
    CHECK_EQ(mech->JumpTime, -100.0f);

    for (const std::shared_ptr<MCSmoke>& smoke : mech->Smoke)
    {
        CHECK(smoke == nullptr);
    }

    for (const std::shared_ptr<MCGameObject>& jet : mech->JumpFX)
    {
        CHECK(jet == nullptr);
    }

    // The legs: one gone cripples the mech, both stop it.
    mech->LegStatus = 2;
    CHECK_EQ(mech->IsCrippled(), 1);
    CHECK_EQ(mech->CanMove(), 1);
    mech->LegStatus = 3;
    CHECK_EQ(mech->IsCrippled(), 1);
    CHECK_EQ(mech->CanMove(), 0);
    mech->NumJumpJets = 2;
    CHECK_EQ(mech->CanJump(), 1);
}

/// <summary>
/// The mech settings of gamesys.fit. Original behaviour (OB-150): the medium mech bound is read from "MaxHeavyMech"
/// as well, so "MaxMediumMech" is never read. The movement defaults are kept when the file leaves them out; the
/// target move modifiers are five (speed, modifier) pairs.
/// </summary>
TEST_CASE("mech game system: the mech blocks of gamesys.fit, the medium bound read from MaxHeavyMech")
{
    Restore weights(MechClassWeights);
    Restore conditions(MechPilotCheckConditions);
    Restore terrain(MechPilotCheckTerrainEffect);
    Restore attacker(AttackerMoveModifier);
    Restore hitTable(MechHitLocationTable);
    Restore moveTable(TargetMoveModifierTable);
    Restore critical(CriticalHitTable);
    Restore transfer(MechTransferHitTable);
    RestoreValue salvage(MechSalvageChance);
    RestoreValue jumpCost(DefaultMechJumpCost);
    RestoreValue avoidSelf(DefaultMechCrashAvoidSelf);
    RestoreValue avoidPath(DefaultMechCrashAvoidPath);
    RestoreValue yieldTime(DefaultMechCrashYieldTime);
    RestoreValue collision(MechCollisionThreshold);
    RestoreValue object(ObjectCollisionThreshold);
    RestoreValue tonnage(TonnageCollisionThreshold);
    RestoreValue deflection(TreeDeflection);
    RestoreValue pivotAngle(MechPivotAngle);
    RestoreValue pivotThrottle(MechPivotThrottle);
    DefaultMechCrashAvoidSelf = 1;

    MCTestContextScope scope;
    scope.Context()
        .SetFiles(std::make_unique<MCMemoryFileSource>())
        .AddFile("data\\gamesys.fit",
                 "FITini\n[Mech:Class]\nf MaxLightMech = 35.0\nf MaxMediumMech = 55.0\nf MaxHeavyMech = 75.0\n"
                 "[Mech:Movement]\nl JumpCost = 4000\nl CrashAvoidPath = 0\nf CrashYieldTime = 3.5\n"
                 "l[2] PilotCheckConditions = 20, 30\nl[3] PilotCheckTerrainEffect = 5, 6, 7\n"
                 "[Mech:FireWeapon]\nl[9] AttackerMoveModifier = 0, 0, 10, 20, 10, 5, 30, 0, 0\n"
                 "c[2] HitLocationTable = 50, 50\nl[10] TargetMoveModifierTable = 5, 0, 10, 1, 15, 2, 20, 3, 99, 4\n"
                 "[Mech:Damage]\nc[4] CriticalHitTable = 50, 75, 90, 100\nc[8] MechTransferHitTable = 1, -1, 1, 1, 2, "
                 "3, 2, 3\n"
                 "l MechSalvageChance = 60\n"
                 "[Mech:Collision]\nf collisionThreshold = 10.0\nf objectThreshold = 50.0\nf tonnageThreshold = 50.0\n"
                 "f treeDeflection = 45.0\nf pivotAngle = 15.0\nf pivotThrottle = 75.0\nFITend\n");
    MCFitIniFile fit;
    REQUIRE_EQ(fit.Open("data\\gamesys.fit"), 0);
    REQUIRE_EQ(LoadMechGameSystem(fit), 0);

    CHECK_EQ(MechClassWeights[1], 35.0f);
    CHECK_EQ(MechClassWeights[2], 75.0f);
    CHECK_EQ(MechClassWeights[3], 75.0f);
    CHECK_EQ(DefaultMechJumpCost, 4000);
    CHECK_EQ(DefaultMechCrashAvoidSelf, 1);
    CHECK_EQ(DefaultMechCrashAvoidPath, 0);
    CHECK_EQ(DefaultMechCrashYieldTime, 3.5f);
    CHECK_EQ(MechPilotCheckConditions[1], 30);
    CHECK_EQ(MechPilotCheckTerrainEffect[2], 7);
    CHECK_EQ(AttackerMoveModifier[6], 30);
    CHECK_EQ(static_cast<int32_t>(MechHitLocationTable[1]), 50);
    CHECK_EQ(TargetMoveModifierTable[2][0], 15);
    CHECK_EQ(TargetMoveModifierTable[4][1], 4);
    CHECK_EQ(static_cast<int32_t>(CriticalHitTable[0]), 50);
    CHECK_EQ(static_cast<int32_t>(MechTransferHitTable[1]), -1);
    CHECK_EQ(MechSalvageChance, 60);
    CHECK_EQ(TreeDeflection, 45.0f);
    CHECK_EQ(MechPivotThrottle, 75.0f);
}

/// <summary>A required mech setting missing is the error the load stops with; what follows it isn't read.</summary>
TEST_CASE("mech game system: a missing required setting stops the load with its error")
{
    Restore weights(MechClassWeights);
    RestoreValue jumpCost(DefaultMechJumpCost);
    DefaultMechJumpCost = 5000;
    MCTestContextScope scope;
    scope.Context()
        .SetFiles(std::make_unique<MCMemoryFileSource>())
        .AddFile("data\\gamesys.fit",
                 "FITini\n[Mech:Class]\nf MaxLightMech = 30.0\n[Mech:Movement]\nl JumpCost = 4000\nFITend\n");
    MCFitIniFile fit;
    REQUIRE_EQ(fit.Open("data\\gamesys.fit"), 0);
    CHECK_EQ(LoadMechGameSystem(fit), VARIABLE_NOT_FOUND);
    CHECK_EQ(MechClassWeights[1], 30.0f);
    CHECK_EQ(DefaultMechJumpCost, 5000);
}

/// <summary>
/// A mech type's hot spots: each gesture's packet holds frames × hot spots × (x, y, z). A packet holding fewer hot
/// spots than the type declares (cm.hsp's gestures 0-14 hold 3 of 6) reads on, as MCX.EXE did, into the type data
/// heap's blocks before it: past its own block's slack, the 8-byte header of the block before, then that block.
/// </summary>
TEST_CASE("mech type: a short hot spot packet reads on into the blocks the type data heap put before it")
{
    const auto type = std::make_shared<MCBattleMechType>();
    type->NumHotSpotPackets = 2;
    type->NumWeapons = 1;
    type->NumOthers = 1;
    type->NumFramesPerHotSpot = {1, 1, 0};
    type->HotSpotData.assign(2 * 32, 0);
    type->GestureOutlines.assign(3, {});

    // Gesture 0 holds both hot spots, gesture 1 only the first.
    const std::array<float, 6> full = {1.0f, 2.0f, 3.0f, 4.0f, 5.0f, 6.0f};
    const std::array<float, 3> shortPacket = {7.0f, 8.0f, 9.0f};
    std::vector<std::vector<uint8_t>> packets(2);
    packets[0].resize(sizeof(full));
    std::memcpy(packets[0].data(), full.data(), sizeof(full));
    packets[1].resize(sizeof(shortPacket));
    std::memcpy(packets[1].data(), shortPacket.data(), sizeof(shortPacket));
    type->LayOutHotSpotPackets(packets);

    REQUIRE_EQ(type->HotSpotPackets.size(), static_cast<size_t>(2));
    CHECK_EQ(type->HotSpotPacketShippedFloats[0], 6u);
    CHECK_EQ(type->HotSpotPacketShippedFloats[1], 3u);

    const std::span<const float> first = type->GestureHotSpots(0);

    for (size_t i = 0; i < full.size(); i++)
    {
        CHECK_EQ(first[i], full[i]);
    }

    // Gesture 1: its own hot spot, then (its 12-byte block has no slack) the header of gesture 0's block (two zero
    // floats) and gesture 0's first float.
    const std::span<const float> second = type->GestureHotSpots(1);
    CHECK_EQ(second[0], 7.0f);
    CHECK_EQ(second[2], 9.0f);
    CHECK_EQ(second[3], 0.0f);
    CHECK_EQ(second[4], 0.0f);
    CHECK_EQ(second[5], 1.0f);

    // No outline: a gesture's jump heights are null.
    CHECK(type->GestureOutline(0).empty());
}

/// <summary>
/// OB-305: as a 'Mech runs, its hot spots (where its shots leave from and land) stay on the side and about the height
/// they have as it walks. 1998's files have the Thor's guns and legs 120 units over it, twice its height.
/// </summary>
TEST_CASE_ISOLATED("game: a running 'Mech's hot spots stand where they do as it walks")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    REQUIRE(MCTestGame::StartMission(1));
    // The hot spot packets of the walk and the run (MCMechActor::GetHotSpotIndex of gestures 4 and 7).
    constexpr uint32_t WalkPacket = 2;
    constexpr uint32_t RunPacket = 5;
    // No 'Mech's point crosses over as it runs. The Centurion lifts its gun arm, the furthest one goes up.
    constexpr float MostSideways = 6.0f;
    constexpr float MostUp = 25.0f;
    const std::vector<std::shared_ptr<MCBattleMechType>> mechs = EveryMechsHotSpots();
    CHECK(mechs.size() > 20);

    for (const std::shared_ptr<MCBattleMechType>& mech : mechs)
    {
        for (uint32_t hotSpot = 0; hotSpot < mech->NumWeapons + mech->NumOthers; ++hotSpot)
        {
            const auto inFile = [&](uint32_t packet)
            {
                return (hotSpot + 1) * mech->NumFramesPerHotSpot[packet] * 3 <=
                       mech->HotSpotPacketShippedFloats[packet];
            };

            if (!inFile(WalkPacket) || !inFile(RunPacket))
            {
                continue;
            }

            const HotSpotPlace walking = MeanHotSpot(*mech, WalkPacket, hotSpot);
            const HotSpotPlace running = MeanHotSpot(*mech, RunPacket, hotSpot);
            MCTest::Scope scope(std::format("{} hot spot {}: front {:.0f}, side {:.0f}, up {:.0f} walking, {:.0f}, "
                                            "{:.0f}, {:.0f} running",
                                            mech->Name, hotSpot, walking.Front, walking.Side, walking.Up, running.Front,
                                            running.Side, running.Up));
            CHECK(std::fabs(running.Side - walking.Side) <= MostSideways);
            CHECK(std::fabs(running.Up - walking.Up) <= MostUp);
        }
    }
}

/// <summary>
/// OB-306: the JagerMech's shots leave from its gun ends as drawn. While it aims its arms are held level, and 1998's
/// files have the guns only where the arms hang, at its knees; no other 'Mech's points move.
/// </summary>
TEST_CASE_ISOLATED("game: a JagerMech's raised guns fire from where they are drawn")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    REQUIRE(MCTestGame::StartMission(1));

    for (const std::shared_ptr<MCBattleMechType>& mech : EveryMechsHotSpots())
    {
        MCTest::Scope scope(mech->Name);
        CHECK_EQ(mech->ArmGuns.has_value(), mech->Name == "jm");
    }

    // The object type of the JagerMech, and its hot spots: an arm's gun each, and the centre torso's.
    constexpr int32_t JagerMechType = 50;
    constexpr uint32_t LeftGun = 2;
    constexpr uint32_t RightGun = 0;
    constexpr uint32_t CenterTorso = 5;
    const auto type = std::dynamic_pointer_cast<MCBattleMechType>(ObjectTypeManager().Load(JagerMechType, 0));
    REQUIRE(type != nullptr);
    const auto mech = std::dynamic_pointer_cast<MCBattleMech>(type->CreateInstance());
    REQUIRE(mech != nullptr);
    auto& actor = static_cast<MCMechActor&>(*mech->GetAppearance());
    constexpr int32_t Standing = 2;
    constexpr int32_t Walking = 4;
    constexpr int32_t GunChange = 0x1b;
    actor.CurrentGesture = Standing;
    actor.CurrentFrame = {};
    actor.CombatModeChanged = 0;

    // Where a hot spot is from the 'Mech, in world units: along the ground, and up.
    const auto out = [&](uint32_t hotSpot)
    {
        const MCVector3D at = mech->GetPositionFromHS(hotSpot);
        const MCVector3D from = mech->GetPosition();
        return std::pair(std::hypot(at.X - from.X, at.Y - from.Y), at.Z - from.Z);
    };

    // The raised barrels' ends as drawn, measured from the art over every facing: ahead, to the side and up.
    constexpr float DrawnFront = 21.5f;
    constexpr float DrawnSide = 18.7f;
    constexpr float DrawnUp = 49.4f;
    constexpr float Near = 1.5f;
    const float torsoUp = out(CenterTorso).second;

    for (const uint32_t gun : {LeftGun, RightGun})
    {
        MCTest::Scope scope(std::format("hot spot {}", gun));
        actor.InCombatMode = false;
        const auto [hangingOut, hangingUp] = out(gun);
        CHECK(hangingUp < DrawnUp / 2.0f);

        // Level, standing or walking: the upper body holds the pose whatever the legs do.
        actor.InCombatMode = true;

        for (const int32_t legs : {Standing, Walking})
        {
            actor.CurrentGesture = legs;
            CHECK(std::fabs(out(gun).first - std::hypot(DrawnFront, DrawnSide)) <= Near);
            CHECK(std::fabs(out(gun).second - DrawnUp) <= Near);
        }

        actor.CurrentGesture = Standing;
        actor.InCombatMode = false;

        // It climbs with the arm, from where it hangs, and comes down the same way.
        for (const bool raising : {true, false})
        {
            actor.CombatModeRaising = raising;
            actor.CombatModeLowering = !raising;
            float below = hangingUp - Near;

            for (int32_t frame = 0; frame < static_cast<int32_t>(actor.GetNumFramesInGesture(GunChange)); ++frame)
            {
                actor.CurrentFrame[MCMechPart::Torso] = frame;
                const float up = out(gun).second;
                CHECK(up > below);
                below = up;
            }

            CHECK(std::fabs(below - DrawnUp) <= Near);
            actor.CurrentFrame = {};
        }

        actor.CombatModeLowering = false;
        CHECK_EQ(out(gun).second, hangingUp);
    }

    CHECK_EQ(out(CenterTorso).second, torsoUp);

    // A quarter turn of the torso carries both guns a quarter round; one of an arm, its own gun only.
    actor.InCombatMode = true;
    const auto quartered = [&](const MCVector3D& was, uint32_t gun)
    {
        const MCVector3D from = mech->GetPosition();
        const MCVector3D at = mech->GetPositionFromHS(gun);
        const float along = (was.X - from.X) * (at.X - from.X) + (was.Y - from.Y) * (at.Y - from.Y);
        return std::fabs(along) < Near * Near && std::fabs(at.Z - was.Z) < Near;
    };

    constexpr float QuarterTurn = 90.0f;
    const MCVector3D left = mech->GetPositionFromHS(LeftGun);
    const MCVector3D right = mech->GetPositionFromHS(RightGun);
    mech->TorsoRotation = QuarterTurn;
    CHECK(quartered(left, LeftGun));
    CHECK(quartered(right, RightGun));

    // Turned by less than one of the art's 32 facings, they go with it.
    constexpr float SlightTurn = 5.0f;
    mech->TorsoRotation = SlightTurn;
    const MCVector3D slight = mech->GetPositionFromHS(LeftGun);
    CHECK(std::hypot(slight.X - left.X, slight.Y - left.Y) > Near);
    mech->TorsoRotation = 0.0f;
    mech->LeftArmRotation = QuarterTurn;
    CHECK(quartered(left, LeftGun));
    CHECK_EQ(mech->GetPositionFromHS(RightGun).X, right.X);
}

/// <summary>
/// OB-305: no hot spot of any 'Mech's file stands further off than a 'Mech could reach. One frame of the Hollander's in
/// 1998's is 310 billion units up.
/// </summary>
TEST_CASE_ISOLATED("game: no 'Mech's hot spot stands out of its reach at any gesture")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    REQUIRE(MCTestGame::StartMission(1));
    // About three times a 'Mech's height: a falling one's points swing the furthest.
    constexpr float Reach = 200.0f;

    for (const std::shared_ptr<MCBattleMechType>& mech : EveryMechsHotSpots())
    {
        for (uint32_t packet = 0; packet < mech->NumHotSpotPackets; ++packet)
        {
            const std::span<const float> offsets =
                mech->GestureHotSpots(packet).first(mech->HotSpotPacketShippedFloats[packet]);

            for (size_t at = 0; at < offsets.size(); ++at)
            {
                if (!(std::fabs(offsets[at] * HotSpotScale) <= Reach))
                {
                    MCTest::Scope scope(std::format("{} packet {} value {}: {}", mech->Name, packet, at, offsets[at]));
                    CHECK(false);
                }
            }
        }
    }
}
