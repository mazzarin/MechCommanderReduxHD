#include "stdafx.h"
#include "BattleState.h"
#include "MCTest.h"
#include "TestGame.h"
#include "ai/MCTacticalOrder.h"
#include "appear/MCAppearanceTypeList.h"
#include "camera/MCCamera.h"
#include "iface/MCBattleModel.h"
#include "iface/MCTacticalInterface.h"
#include "object/MCBattleMech.h"
#include "object/MCContactSystem.h"
#include "object/MCElemental.h"
#include "object/MCForces.h"
#include "object/MCGroundVehicle.h"
#include "object/MCMechWarrior.h"
#include "object/MCMover.h"
#include "object/MCObjectSystem.h"
#include "object/MCPotentialContact.h"
#include "object/MCSensorSystem.h"
#include "object/MCTeam.h"
#include "object/MCTurret.h"
#include "object/MCWeaponShotInfo.h"
#include "platform/MCDisplay.h"
#include "platform/MCInput.h"
#include "platform/MCRenderer.h"
#include "platform/MCVulkanRenderer.h"
#include "sprite/MCMechActor.h"
#include "sprite/MCPUAppearance.h"
#include "terrain/MCTerrain.h"

// Units that leave the mission (MCMover::HasWithdrawn), and those shot down on their way out.

namespace
{
    constexpr float Frame = 1.0f / 15.0f;

    /// <summary>How near the map's edge the tests put a unit about to leave, and how far past it, in world units.</summary>
    constexpr float BesideEdge = 60.0f;

    /// <summary>The first unit of the Clans' team of the class <paramref name="kind"/>, there and running; none if it has none.</summary>
    std::shared_ptr<MCMover> FirstClan(MCObjectClass kind)
    {
        const std::vector<std::shared_ptr<MCMover>> roster = ClanTeam()->GetRoster();
        const auto found = std::ranges::find_if(
            roster, [kind](const std::shared_ptr<MCMover>& unit)
            { return unit->ObjectClass == kind && unit->IsDisabled() == 0 && unit->GetPilot() != nullptr; });
        return found != roster.end() ? *found : nullptr;
    }

    /// <summary><paramref name="at"/> on the ground.</summary>
    MCVector3D Grounded(MCVector3D at)
    {
        at.Z = MCTerrain::GetTerrainElevation(at);
        return at;
    }

    /// <summary>
    /// The point <paramref name="past"/> world units past the map's playable edge (before it, below 0), the way
    /// <paramref name="from"/> lies from the middle.
    /// </summary>
    MCVector3D PastEdge(const MCVector3D& from, float past)
    {
        const float edge = WorldUnitsMapSide * 0.5f - MCMover::EdgeUnits;
        const float scale = (edge + past) / (std::abs(from.X) + std::abs(from.Y));
        return Grounded(MCVector3D(from.X * scale, from.Y * scale, 0.0f));
    }

    /// <summary>What <paramref name="unit"/> has left: its armour and its structure.</summary>
    float Left(const MCMover& unit)
    {
        const auto armor = unit.Armor | std::views::transform(&MCArmorLocation::CurArmor);
        const auto inside = unit.Body | std::views::transform(&MCBodyLocation::CurInternalStructure);
        return std::accumulate(armor.begin(), armor.end(), 0.0f) + std::accumulate(inside.begin(), inside.end(), 0.0f);
    }

    /// <summary>The player's order to attack <paramref name="target"/> and go after it.</summary>
    MCTacticalOrder AttackOrder(const std::shared_ptr<MCMover>& target)
    {
        MCTacticalOrder order;
        order.Reset();
        order.Reset(MCOrderOrigin::Player, MCTacticalOrderCode::AttackObject, 0);
        order.Target = target;
        order.AttackParams.Type = 1;
        order.AttackParams.Method = 0;
        order.AttackParams.Range = -1;
        order.AttackParams.Pursue = -1;
        return order;
    }

    /// <summary>
    /// How many of <paramref name="units"/> have <paramref name="target"/> as their target (as it's kept: GetLastTarget
    /// drops one it no longer holds).
    /// </summary>
    ptrdiff_t AimedAt(std::span<const std::shared_ptr<MCMover>> units, const std::shared_ptr<MCMover>& target)
    {
        return std::ranges::count_if(units, [&target](const std::shared_ptr<MCMover>& unit)
                                     { return unit->GetPilot()->LastTarget.lock() == target; });
    }

    /// <summary>How many of <paramref name="units"/> are on an order to attack <paramref name="target"/>.</summary>
    ptrdiff_t OrderedAt(std::span<const std::shared_ptr<MCMover>> units, const std::shared_ptr<MCMover>& target)
    {
        return std::ranges::count_if(units,
                                     [&target](const std::shared_ptr<MCMover>& unit)
                                     {
                                         const MCTacticalOrder& order = unit->GetPilot()->CurTacOrder;
                                         return order.Code == MCTacticalOrderCode::AttackObject &&
                                                order.Target.lock() == target;
                                     });
    }

    /// <summary>How many of <paramref name="units"/> have <paramref name="target"/> on their sensors.</summary>
    ptrdiff_t Sensing(std::span<const std::shared_ptr<MCMover>> units, MCMover& target)
    {
        return std::ranges::count_if(units,
                                     [&target](const std::shared_ptr<MCMover>& unit)
                                     {
                                         const std::shared_ptr<MCSensorSystem> sensors = unit->SensorSystem.lock();
                                         return sensors != nullptr && sensors->OnSensors(target) != 0;
                                     });
    }

    /// <summary>What the battle's state holds of <paramref name="unit"/> (MCTestGame::PartListing's lines of it).</summary>
    std::string StateOf(const MCMover& unit)
    {
        const std::string listing = MCTestGame::PartListing(MCTestGame::MCStatePart::Units);
        const std::string named = std::format("unit {}.", static_cast<int32_t>(unit.PartId));
        std::string lines;

        for (const auto line : std::views::split(listing, '\n'))
        {
            if (const std::string_view text(line); text.starts_with(named))
            {
                lines += std::format("{}\n", text);
            }
        }

        return lines;
    }
}

/// <summary>
/// OB-323: a Clan unit leaves over the map's edge under fire. The players' units stop shooting at it at once and their
/// order to is over, no side has it in contact any more nor on its sensors, a shot that hits it does nothing, and it
/// keeps no one from capturing what stands there. (1998's fired on at the spot, and the unit nobody saw took their hits,
/// until it broke down.)
/// </summary>
TEST_CASE_ISOLATED("game: units stop shooting at a unit once it has withdrawn")
{
    constexpr int UnderFireFrames = 4 * 15;
    constexpr int AfterFrames = 10 * 15;
    constexpr float LateHit = 20.0f;

    if (!MCTestGame::Available())
    {
        return;
    }

    REQUIRE(MCTestGame::StartMission(1));
    const std::shared_ptr<MCMover> unit = FirstClan(MCObjectClass::BattleMech);
    REQUIRE(unit != nullptr);
    const std::vector<std::shared_ptr<MCMover>> players = InnerSphereTeam()->GetRoster();
    REQUIRE(!players.empty());
    const MCVector3D from = unit->GetPosition();
    MCVector3D beside = PastEdge(from, -BesideEdge);
    unit->SetPosition(beside);
    float inside = 0.88f;

    for (const std::shared_ptr<MCMover>& player : players)
    {
        MCVector3D at = Grounded(MCVector3D(beside.X * inside, beside.Y * inside, 0.0f));
        inside -= 0.02f;
        player->SetPosition(at);
        MCTacticalOrder order = AttackOrder(unit);
        player->GetPilot()->SetPlayerTacOrder(order, 0);
    }

    for (int frame = 0; frame < UnderFireFrames; ++frame)
    {
        MCTestGame::RunFrame(Frame);
    }

    const auto contact = [&unit] { return static_cast<MCContactStatus>(InnerSphereTeam()->GetContactType(*unit)); };
    REQUIRE(AimedAt(players, unit) > 0);
    REQUIRE(OrderedAt(players, unit) > 0);
    REQUIRE(contact() == MCContactStatus::Visual);
    REQUIRE(Sensing(players, *unit) > 0);
    const int32_t side = players.front()->GetAlignment();
    REQUIRE(unit->GetCaptureBlocker(side) == unit);

    unit->Withdrawing = true;
    MCVector3D past = PastEdge(from, BesideEdge);
    unit->SetPosition(past);
    REQUIRE(unit->HasWithdrawn());
    const float left = Left(*unit);
    MCTestGame::RunFrame(Frame);
    CHECK(contact() == MCContactStatus::None);
    CHECK_EQ(Sensing(players, *unit), 0);
    CHECK(unit->GetCaptureBlocker(side) != unit);
    MCTestGame::RunFrame(Frame);
    CHECK_EQ(AimedAt(players, unit), 0);
    CHECK_EQ(OrderedAt(players, unit), 0);
    MCWeaponShotInfo shot;
    shot.Init(players.front(), 1, LateHit, MechCenterTorso, 0.0f);
    unit->HandleWeaponHit(shot, 0);
    CHECK_EQ(Left(*unit), left);

    // Ordered at it again (a click that came as it left), they have nothing to do.
    for (const std::shared_ptr<MCMover>& player : players)
    {
        MCTacticalOrder order = AttackOrder(unit);
        player->GetPilot()->SetPlayerTacOrder(order, 0);
    }

    MCTestGame::RunFrame(Frame);

    for (int frame = 0; frame < AfterFrames; ++frame)
    {
        MCTestGame::RunFrame(Frame);
        CHECK_EQ(AimedAt(players, unit), 0);
        CHECK_EQ(OrderedAt(players, unit), 0);
    }

    CHECK_EQ(Left(*unit), left);
    CHECK_EQ(unit->IsDisabled(), 0);
    CHECK(unit->HasWithdrawn());
}

/// <summary>
/// OB-324: a unit shot down on its way out is destroyed where it stands, as any other, and not withdrawn: a 'Mech blown
/// apart by one frame's hits, and a vehicle. (1998's took it off the map then and there, as got away.)
/// </summary>
TEST_CASE_ISOLATED("game: a unit shot down on its way out is destroyed, not withdrawn")
{
    constexpr float HitDamage = 20.0f;
    constexpr int MostHits = 100;

    if (!MCTestGame::Available())
    {
        return;
    }

    REQUIRE(MCTestGame::StartMission(1));
    const std::shared_ptr<MCMover> shooter = InnerSphereTeam()->GetRoster().front();

    for (const auto& [kind, location] :
         {std::pair{MCObjectClass::BattleMech, static_cast<int32_t>(MechCenterTorso)},
          std::pair{MCObjectClass::GroundVehicle, static_cast<int32_t>(GroundVehicleFront)}})
    {
        const std::shared_ptr<MCMover> unit = FirstClan(kind);
        REQUIRE(unit != nullptr);
        unit->Withdrawing = true;

        for (int hit = 0; hit < MostHits && unit->IsDestroyed() == 0 && !unit->HasWithdrawn(); ++hit)
        {
            MCWeaponShotInfo shot;
            shot.Init(shooter, 1, HitDamage, location, 0.0f);
            unit->HandleWeaponHit(shot, 0);
        }

        // (A pilot hears that his unit withdrew a turn later.)
        MCTestGame::RunFrame(Frame);
        MCTestGame::RunFrame(Frame);
        CHECK(unit->IsDestroyed() != 0);
        CHECK(!unit->HasWithdrawn());
    }
}

/// <summary>
/// OB-324: a 'Mech that breaks down on its way out stays where it fell, salvage as any other, with none of its enemies
/// near. (1998's got away as a wreck, once off the screen.)
/// </summary>
TEST_CASE_ISOLATED("game: a 'Mech that breaks down on its way out stays where it fell")
{
    constexpr int WaitFrames = 5 * 15;
    /// <summary>MCMover::Disable's cause that lists a 'Mech as salvage then and there.</summary>
    constexpr uint32_t SalvagedCause = 2;
    constexpr float FarOff = 1.2f;

    if (!MCTestGame::Available())
    {
        return;
    }

    REQUIRE(MCTestGame::StartMission(1));
    const std::shared_ptr<MCMover> unit = FirstClan(MCObjectClass::BattleMech);
    REQUIRE(unit != nullptr);
    const MCVector3D stands = unit->GetPosition();
    const float halfSide = WorldUnitsMapSide * 0.5f;
    const float away = MCMechWarrior::WithdrawRange * FarOff / MetersPerWorldUnit;

    for (const std::shared_ptr<MCMover>& player : InnerSphereTeam()->GetRoster())
    {
        MCVector3D at = Grounded(stands + MCVector3D(stands.X + away <= halfSide ? away : -away, 0.0f, 0.0f));
        player->SetPosition(at);
    }

    unit->Withdrawing = true;
    // Not blown apart (MCMover::Disable's roll).
    unit->SalvageRoll = 1;
    unit->Disable(SalvagedCause);
    REQUIRE(unit->IsDisabled() != 0);
    const auto listed = [&unit]
    {
        return std::ranges::contains(TacticalInterface()->Battle().Salvage.Pins(),
                                     std::static_pointer_cast<MCGameObject>(unit));
    };

    REQUIRE(listed());
    const MCVector3D fell = unit->GetPosition();

    for (int frame = 0; frame < WaitFrames; ++frame)
    {
        MCTestGame::RunFrame(Frame);
    }

    CHECK(!unit->HasWithdrawn());
    CHECK(unit->IsDisabled() != 0);
    CHECK_EQ(unit->IsDestroyed(), 0);
    CHECK_EQ(unit->GetPosition().X, fell.X);
    CHECK_EQ(unit->GetPosition().Y, fell.Y);
    CHECK(listed());
}

/// <summary>
/// Port-only (Redux HD): a unit that withdraws while the player sees it fades out over MCMover::LeavingSeconds, going on
/// as it was, by its picture alone: it's out of the mission at once, stands where it left, and what the battle's state
/// holds of it changes no more, nor is it among the units in view. One the player didn't see is gone at once.
/// </summary>
TEST_CASE_ISOLATED("game: a unit that withdraws in sight fades out")
{
    constexpr float TorsoTurned = 25.0f;
    constexpr int32_t StandGesture = 2;

    if (!MCTestGame::Available())
    {
        return;
    }

    REQUIRE(MCTestGame::StartMission(1));
    const std::shared_ptr<MCMover> seen = InnerSphereTeam()->GetRoster().front();
    const std::shared_ptr<MCMover> unseen = FirstClan(MCObjectClass::BattleMech);
    REQUIRE(unseen != nullptr);
    MCTestGame::RunFrame(Frame);
    REQUIRE(seen->DrawnLast);
    REQUIRE(!unseen->DrawnLast);

    for (const std::shared_ptr<MCMover>& unit : {seen, unseen})
    {
        unit->Withdrawing = true;
        unit->WithdrawAsHost();
        REQUIRE(unit->HasWithdrawn());
    }

    CHECK_EQ(seen->FadedLeaving().value_or(-1.0f), 0.0f);
    CHECK(!unseen->FadedLeaving().has_value());
    seen->Velocity = MCVector3D(10.0f, 0.0f, 0.0f);

    // As it gets up, which would turn it about and its torso straight.
    auto& mech = static_cast<MCBattleMech&>(*seen);
    auto& actor = static_cast<MCMechActor&>(*seen->Appearance);
    mech.TorsoRotation = TorsoTurned;
    actor.StandTurnPending = true;
    actor.GestureGoal = StandGesture;
    actor.NextGesture = StandGesture;
    actor.InTransition = true;
    actor.GestureDone = true;
    const MCVector3D faces = seen->GetFrame().J;
    // (Its pilot hears that it withdrew a turn later.)
    MCTestGame::RunFrame(Frame);
    REQUIRE(seen->FadedLeaving().has_value());
    const MCVector3D left = seen->GetPosition();
    const std::string state = StateOf(*seen);
    REQUIRE(!state.empty());
    float faded = seen->FadedLeaving().value_or(1.0f);
    int frames = 0;

    while (seen->FadedLeaving().has_value() && frames < 60)
    {
        MCTestGame::RunFrame(Frame);
        ++frames;
        const float now = seen->FadedLeaving().value_or(1.0f);
        CHECK(now > faded);
        faded = now;
        CHECK_EQ(seen->GetPosition().X, left.X);
        CHECK_EQ(seen->GetPosition().Y, left.Y);
        CHECK_EQ(seen->GetPosition().Z, left.Z);
        CHECK_EQ(StateOf(*seen), state);
        CHECK_EQ(mech.TorsoRotation, TorsoTurned);
        CHECK_EQ(seen->GetFrame().J.X, faces.X);
        CHECK_EQ(seen->GetFrame().J.Y, faces.Y);
        CHECK(seen->GetWindowsVisible() != Turn);
        CHECK(!seen->GetAppearance()->Visible);
        CHECK(!unseen->FadedLeaving().has_value());
    }

    // (One of them before the loop.)
    CHECK_EQ(frames + 1, static_cast<int>(std::ceil(MCMover::LeavingSeconds / Frame)));
    CHECK(seen->LeavingPicture == nullptr);
    MCTestGame::RunFrame(Frame);
    CHECK(!seen->DrawnLast);
}

/// <summary>
/// Port-only (Redux HD): a vehicle that looks like a pop-up turret (MCGroundVehicle::GvAppearance off) fades out as the
/// rest do. Its picture once had no copy to fade, and the game ended.
/// </summary>
TEST_CASE_ISOLATED("game: a pop-up turret's vehicle that withdraws in sight fades out")
{
    constexpr int32_t PopUpTurretType = 0x2f2;

    if (!MCTestGame::Available())
    {
        return;
    }

    REQUIRE(MCTestGame::StartMission(1));
    const std::shared_ptr<MCMover> unit = FirstClan(MCObjectClass::GroundVehicle);
    REQUIRE(unit != nullptr);
    MCTestGame::RunFrame(Frame);
    // In view, where the player's units stand.
    MCVector3D inView = InnerSphereTeam()->GetRoster().front()->GetPosition();
    unit->SetPosition(inView);
    // A pop-up turret's picture, as the vehicle's.
    const auto turret = CreateObjectAs<MCTurret>(PopUpTurretType);
    REQUIRE(turret != nullptr);
    REQUIRE(turret->FixedTurret == 0);
    std::shared_ptr<MCAppearanceType> type =
        AppearanceTypeList().GetAppearance(turret->Appearance->GetAppearanceType()->AppearanceNum);
    REQUIRE(type != nullptr);
    const std::weak_ptr<MCAppearanceType> typeSeen = type;
    const int32_t users = type->NumUsers;
    auto picture = std::make_shared<MCPUAppearance>();
    picture->Init(std::move(type), unit);
    unit->Appearance = std::move(picture);
    static_cast<MCGroundVehicle&>(*unit).GvAppearance = false;
    unit->DrawnLast = true;
    unit->Withdrawing = true;
    unit->GetPilot()->Status = MCMechWarrior::WithdrawnStatus;
    REQUIRE(unit->FadedLeaving().has_value());
    int frames = 0;

    while (unit->FadedLeaving().has_value() && frames < 60)
    {
        unit->Update();
        CHECK_EQ(typeSeen.lock()->NumUsers, unit->LeavingPicture != nullptr ? users + 1 : users);
        unit->Render();
        ++frames;
    }

    CHECK_EQ(frames, static_cast<int>(std::ceil(MCMover::LeavingSeconds / Frame)));
    CHECK(unit->LeavingPicture == nullptr);
    CHECK_EQ(typeSeen.lock()->NumUsers, users);
}

/// <summary>
/// Port-only (Redux HD): a unit fading out is drawn whole as it goes, half its pixels gone halfway (a 'Mech and a vehicle,
/// their shadows too) and then not at all, by the GPU pixel for pixel as by the software renderer (mirror mode).
/// </summary>
TEST_CASE_ISOLATED("game: a unit fading out loses its pixels evenly, on the GPU as on the CPU")
{
    constexpr float BesideMeters = 40.0f;
    constexpr int SettleFrames = 15;
    constexpr double HalfWithin = 0.1;

    if (!MCTestGame::Available())
    {
        return;
    }

    MCRenderer::RequestGpuDrawing(MCGpuDrawing::Mirror);
    REQUIRE(MCTestGame::StartMission(1));
    const auto renderer = std::dynamic_pointer_cast<MCVulkanRenderer>(MCRenderer::Hardware());

    if (renderer == nullptr || MCRenderer::GpuDrawing() != MCGpuDrawing::Mirror)
    {
        MCTest::ReportSkip(MCTestGame::NoGpuRenderer);
        return;
    }

    const std::shared_ptr<MCMover> mech = InnerSphereTeam()->GetRoster().front();
    const std::shared_ptr<MCMover> vehicle = FirstClan(MCObjectClass::GroundVehicle);
    REQUIRE(vehicle != nullptr);
    Eye()->ChangeTarget(mech, true);

    for (const std::shared_ptr<MCMover>& unit : {mech, vehicle})
    {
        MCTest::Scope scope(unit == mech ? "a 'Mech" : "a vehicle");

        if (unit == vehicle)
        {
            MCTestGame::SetDownBy(*vehicle, *mech, BesideMeters);
        }

        for (int frame = 0; frame < SettleFrames; ++frame)
        {
            MCTestGame::RunFrame(Frame);
        }

        REQUIRE(unit->DrawnLast);
        unit->Withdrawing = true;
        unit->WithdrawAsHost();
        // (A pilot hears that his unit withdrew a turn later.)
        MCTestGame::RunFrame(Frame);
        REQUIRE(unit->FadedLeaving().has_value());
        unit->Velocity = MCVector3D(0.0f, 0.0f, 0.0f);
        GamePaused = true;

        const auto shownAt = [&unit](float time)
        {
            unit->LeavingTime = time;
            MCTestGame::RunFrame(Frame);
            const auto shown = MCInput::Display()->ReadFrame();
            REQUIRE(shown.has_value());
            return *shown;
        };

        const std::vector<SDL_Color> whole = shownAt(0.0f);
        const std::vector<SDL_Color> half = shownAt(MCMover::LeavingSeconds * 0.5f);
        const std::vector<SDL_Color> gone = shownAt(MCMover::LeavingSeconds);
        CHECK(!unit->DrawnLast);

        const auto differing = [&gone](const std::vector<SDL_Color>& shown)
        {
            REQUIRE_EQ(shown.size(), gone.size());
            int32_t count = 0;

            for (size_t at = 0; at < shown.size(); ++at)
            {
                count += shown[at].r != gone[at].r || shown[at].g != gone[at].g || shown[at].b != gone[at].b ? 1 : 0;
            }

            return count;
        };

        const int32_t all = differing(whole);
        CHECK(all > 0);
        const double left = static_cast<double>(differing(half)) / all;
        CHECK(std::abs(left - 0.5) < HalfWithin);
        GamePaused = false;
    }

    const MCVulkanRenderer::MirrorTally& tally = renderer->Mirror();

    if (tally.DifferentFrames != 0)
    {
        std::cout << std::format("  first difference, frame {}: {}\n", tally.FirstFrame, tally.First);
    }

    CHECK(tally.Frames > 0);
    CHECK_EQ(tally.DifferentFrames, 0);
}
