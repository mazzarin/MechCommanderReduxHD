#include "stdafx.h"
#include "iface/MCTacticalInterface.h"
#include "object/MCMover.h"
#include "abl/MCAblEffects.h"
#include "ai/MCMoveGeometry.h"
#include "ai/MCTacticalOrder.h"
#include "camera/MCCamera.h"
#include "engine/MCByteFlag.h"
#include "engine/MCElementBuffer.h"
#include "engine/MCLineElement.h"
#include "engine/MCVfxElement.h"
#include "lib/MCFatal.h"
#include "main/MCMissionGlobals.h"
#include "main/MCGameStrings.h"
#include "mission/MCMission.h"
#include "mission/MCScenario.h"
#include "mission/MCCoopIds.h"
#include "network/MCMatchFeatures.h"
#include "network/MCMultiPlayer.h"
#include "object/MCContactSystem.h"
#include "object/MCForces.h"
#include "object/MCMasterComponent.h"
#include "object/MCMechWarrior.h"
#include "object/MCMoverGameSystem.h"
#include "object/MCMoverGroup.h"
#include "object/MCObjectEvent.h"
#include "object/MCObjectQueue.h"
#include "object/MCObjectSystem.h"
#include "object/MCObjectType.h"
#include "object/MCSensorSystem.h"
#include "object/MCTeam.h"
#include "object/MCWeaponChunkDebug.h"
#include "object/MCBattleMech.h"
#include "object/MCBattleMechType.h"
#include "object/MCMechGameSystem.h"
#include "sound/MCRadio.h"
#include "sound/MCSoundSystem.h"
#include "terrain/MCTacticalMap.h"
#include "terrain/MCTerrain.h"
#include "vfx/MCVfxFunctions.h"

int32_t TargetRolo = -1;
const std::array<float, 4> EntryAngleTable = {0.0f, 180.0f, -90.0f, 90.0f};
// Cleared at startup as WeaponFireChunk::init clears: no hit location.
MCWeaponFireChunk CurMoverWeaponFireChunk = {0, 0, 0, 0, 0, {0, 0}, 0, 0, 0, 0, 0, 0, -1, 0};

namespace
{
    /// <summary>
    /// OB-307 (fixed): how much farther than its reach a player's jump may land, in meters: the margin of 1999's
    /// jump patch (02.99.10.0602), which takes in a lance member's goal off the point clicked and a queued jump that
    /// starts short of its way point (MoveMarginOfError).
    /// </summary>
    constexpr double JumpReachSlackMeters = 25.6;
}

auto GetMoverFromPartId(int32_t partId) -> std::shared_ptr<MCMover>
{
    // The original indexed MoverRoster from part id 0, reading the memory before it for ids under 0x200.
    if (partId >= MCMover::FirstPartId && partId < MCMover::EndPartId)
    {
        return LockObject(MoverRoster[partId - MCMover::FirstPartId]);
    }

    return nullptr;
}

auto MCMover::LineOfSight(MCGameObject& target) -> int
{
    return Team.lock()->LineOfSight(target.GetPosition());
}

auto MCMover::LineOfSight(MCVector3D point) -> int
{
    return Team.lock()->LineOfSight(point);
}

auto MCMover::ForcePilotingCheck() -> void
{
    if (PilotCheckModifier < 0)
    {
        PilotCheckModifier = 0;
    }
}

auto MCMover::SetAlignment(int32_t newAlignment) -> void
{
    MCBigGameObject::SetAlignment(newAlignment);

    if (Pilot.lock() != nullptr)
    {
        Pilot.lock()->Alignment = static_cast<int8_t>(newAlignment);
    }
}

auto MCMover::RelViewFacingTo(MCVector3D goal) -> float
{
    return MCGameObject::RelFacingTo(goal, -1);
}

auto MCMover::GetJumpRange(int32_t& numOffsets, int32_t& jumpCost) -> float
{
    numOffsets = 8;

    jumpCost = 0;

    return 0.0f;
}

auto MCMover::RefuseJumpOutOfReach(MCVector3D& goal) -> bool
{
    std::shared_ptr<MCMechWarrior> pilot = GetPilot();
    const bool runsBattle = MultiPlayer() == nullptr || MultiPlayer()->IsServer != 0;

    if (!runsBattle || pilot == nullptr || pilot->CurTacOrder.Origin != MCOrderOrigin::Player ||
        (CanJump() != 0 && DistanceFrom(goal) <= JumpReachMeters() + JumpReachSlackMeters))
    {
        return false;
    }

    // As a move that gives up (MCMechWarrior::MovementDecisionTree): the pilot says so, and the order ends.
    pilot->RadioMessage(MCRadioMessageType::IllegalOrder, 1);
    pilot->RefusedTacOrderId = pilot->CurTacOrder.Id;
    pilot->ClearCurTacOrder(1, 0);
    return true;
}

auto MCMover::CalcSpriteSpeed(float, uint32_t, int32_t& state, int32_t& throttle) -> int32_t
{
    state = 0;
    throttle = 100;
    return -1;
}

auto MCMover::GetPositionFromHS(uint32_t) -> MCVector3D
{
    MCVector3D position;
    position.X = 0.0f;
    position.Y = 0.0f;
    position.Z = 0.0f;
    return position;
}

MCMover::MCMover()
{
    // The base objects' fields (their inits are inline and not called).
    IdNumber = 0;
    Position = MCVector3D(0.0f, 0.0f, 0.0f);
    AssignPartId(-1);
    ObjType = nullptr;
    Selected = 0;
    Alignment = 0;
    Status = 0;
    ObjectClass = MCObjectClass::Mover;
    Team.reset();
    CurCV = 0;
    MaxCV = 0;
    CollisionsOn = 1;
    Frame.ResetToWorldFrame();
    MoveChunk.Reset();

    if (MultiPlayer() != nullptr)
    {
        NetName = LoadGameString(0xb9, 0xfe);
    }
}

auto MCMover::SetPartId(int32_t newPartId) -> void
{
    RefileRangeLocks(newPartId);
    AssignPartId(newPartId);

    // The original stored ids under 0x200 before MoverRoster (see getMoverFromPartId).
    if (newPartId >= FirstPartId && newPartId < EndPartId)
    {
        MoverRoster[newPartId - FirstPartId] = SharedAs<MCMover>();
    }
}

auto MCMover::SetPartId(int32_t commanderId, int32_t groupId, int32_t index) -> void
{
    SetPartId(index + 0x200 + (commanderId * 32 + groupId) * 12);
}

auto MCMover::SetPosition(MCVector3D& newPosition) -> void
{
    // Kept on the map; a mover pushed off it (or into the corners, which the map's diamond cuts off) is destroyed
    // when the mover is withdrawing.
    const float halfSide = WorldUnitsMapSide * 0.5f;
    const float negHalfSide = -halfSide;
    const float startX = newPosition.X;

    if (startX < negHalfSide)
    {
        newPosition.X = negHalfSide;
    }

    const float clampedX = newPosition.X;

    if (halfSide < clampedX)
    {
        newPosition.X = halfSide;
    }

    const float startY = newPosition.Y;

    if (negHalfSide > startY)
    {
        newPosition.Y = negHalfSide;
    }

    bool onMap = false;

    if (newPosition.Y <= halfSide)
    {
        if (negHalfSide <= startY && halfSide >= clampedX && negHalfSide <= startX)
        {
            const double limit = static_cast<double>(MCTerrain::VerticesBlockSide) * MCTerrain::BlocksMapSide *
                                     MCTerrain::MetersPerVertex * 0.5f -
                                 EdgeUnits;
            const double diff = static_cast<double>(newPosition.Y) - newPosition.X;
            const float sum = newPosition.X + newPosition.Y;
            const float negLimit = static_cast<float>(-limit);
            onMap = !(diff > limit) && diff >= negLimit && !(sum > limit) && sum >= negLimit;
        }
    }
    else
    {
        newPosition.Y = halfSide;
    }

    if (!onMap && Withdrawing != 0)
    {
        ObjType->HandleDestruction(*this, 0);
    }

    Position = newPosition;

    if (ObjPosition.lock() != nullptr)
    {
        GameObjectMap().UpdateObject(*this);
    }
}

auto MCMover::SetAwake(int awake) -> void
{
    Flags &= 0xfe;

    if (awake == 0)
    {
        return;
    }

    Flags |= 1;

    if (Pilot.lock() != nullptr && static_cast<uint8_t>(Status) == 5)
    {
        Pilot.lock()->OrderPowerUp(0, MCOrderOrigin::Self);
    }
}

auto MCMover::SetAwakeFlag(bool awake) -> void
{
    Flags = static_cast<decltype(Flags)>((Flags & 0xfe) | (awake ? 1 : 0));
}

auto MCMover::RelFacingDelta(MCVector3D goalPos, MCVector3D targetPos) -> float
{
    const float goalFacing = RelFacingTo(goalPos, -1);
    const float targetFacing = RelFacingTo(targetPos, -1);

    // The angle between the two facings, at most 180 when they're on opposite sides.
    if (goalFacing < 0.0f)
    {
        if (targetFacing >= 0.0f)
        {
            const float delta = targetFacing - goalFacing;
            return 180.0f < delta ? 180.0f : delta;
        }

        if (targetFacing < goalFacing)
        {
            return goalFacing - targetFacing;
        }
    }
    else
    {
        if (targetFacing < 0.0f)
        {
            const float delta = goalFacing - targetFacing;
            return 180.0f < delta ? 180.0f : delta;
        }

        if (targetFacing < goalFacing)
        {
            return goalFacing - targetFacing;
        }
    }

    return targetFacing - goalFacing;
}

namespace
{
    /// <summary>A quarter turn's half, as MCX.EXE stores it (a hair over pi / 4).</summary>
    constexpr double EIGHTH_TURN = 0x1.921fb5443e88cp-1;
    /// <summary>Radians to degrees.</summary>
    constexpr double RADIANS_TO_DEGREES = 0x1.ca5dc1a6402aap+5;
    /// <summary>Radians to degrees, the float-rounded copy.</summary>
    constexpr double RADIANS_TO_DEGREES_F = 0x1.ca5dc2p+5;

    /// <summary>The frame turned an eighth of a turn about its up axis (the facing the art is drawn at).</summary>
    MCFrameOfRef TurnedFrame(const MCFrameOfRef& frame)
    {
        const float s = static_cast<float>(std::sin(EIGHTH_TURN));
        const float c = static_cast<float>(std::cos(EIGHTH_TURN));
        MCFrameOfRef turned = frame;
        turned.I = frame.I * c + frame.J * s;
        turned.J = frame.J * c - frame.I * s;
        return turned;
    }
}

auto MCMover::RelFacingTo(MCVector3D goal, int32_t) -> float
{
    return RelFacingFrom(Position, goal);
}

auto MCMover::RelFacingFrom(MCVector3D from, MCVector3D goal) const -> float
{
    const float x = from.X;
    const float y = from.Y;
    const MCFrameOfRef turned = TurnedFrame(Frame);
    MCVector3D facing;
    facing.X = -turned.J.X;
    facing.Y = -turned.J.Y;
    facing.Z = -turned.J.Z;

    MCVector3D toGoal;
    toGoal.X = goal.X - x;
    toGoal.Y = goal.Y - y;
    toGoal.Z = 0.0f;
    const double length =
        std::sqrt((static_cast<double>(toGoal.X) * toGoal.X + static_cast<double>(toGoal.Y) * toGoal.Y) +
                  static_cast<double>(toGoal.Z) * toGoal.Z);

    if (length != 0.0)
    {
        toGoal.X = static_cast<float>(toGoal.X / length);
        toGoal.Y = static_cast<float>(toGoal.Y / length);
        toGoal.Z = static_cast<float>(toGoal.Z / length);
    }

    const double cosine = static_cast<double>(toGoal.Z) * facing.Z + static_cast<double>(toGoal.Y) * facing.Y +
                          static_cast<double>(toGoal.X) * facing.X;
    const float angle = static_cast<float>(AcosMatherr(cosine) * RADIANS_TO_DEGREES_F);

    // Negative to the left.
    if ((facing & toGoal).Z >= 0.0f)
    {
        return -angle;
    }

    return angle;
}

auto MCMover::GetTerrainAngle() -> float
{
    return static_cast<float>(AcosMatherr(static_cast<double>(TerrainNormal.Z)) * RADIANS_TO_DEGREES);
}

auto MCMover::GetVelocityTilt() -> float
{
    const MCFrameOfRef turned = TurnedFrame(Frame);
    const double cosine = static_cast<double>(turned.J.Z) * TerrainNormal.Z +
                          static_cast<double>(turned.J.Y) * TerrainNormal.Y +
                          static_cast<double>(turned.J.X) * TerrainNormal.X;
    return static_cast<float>(AcosMatherr(cosine) * RADIANS_TO_DEGREES);
}

auto MCMover::GetFireArc() -> float
{
    switch (ObjectClass)
    {
        case MCObjectClass::BattleMech:
            return FireArc[0];
        case MCObjectClass::GroundVehicle:
            return FireArc[1];
        case MCObjectClass::Elemental:
            return FireArc[2];
        default:
            return 60.0f;
    }
}

MCMover::~MCMover()
{
    if (SensorSystem.lock() != nullptr)
    {
        SensorSystemManager().FreeSensor(*SensorSystem.lock());
        SensorSystem.reset();
    }

    if (EcmTracker.lock() != nullptr)
    {
        Team.lock()->RemoveEcm(*EcmTracker.lock());
        EcmTracker.reset();
    }

    if (JammerTracker.lock() != nullptr)
    {
        Team.lock()->RemoveJammer(*JammerTracker.lock());
        JammerTracker.reset();
    }

    if (PotentialContact.lock() != nullptr)
    {
        PotentialContactManager().Remove(*PotentialContact.lock());
        PotentialContact.reset();
    }
}

auto MCMover::RelativePosition(float angle, float distance, uint32_t flags) -> MCVector3D
{
    // The point distance meters away at angle: flag 1, an absolute angle in radians; else degrees from the
    // mover's facing. The x87 keeps some of the sums below at extended precision, done here in double.
    const float reach = -(WorldUnitsPerMeter * distance);
    const float x = Position.X;
    const float y = Position.Y;
    double offsetX;
    float offsetY;

    if ((flags & 1) != 0)
    {
        const double sine = std::sin(static_cast<double>(angle));
        const float cosine = static_cast<float>(std::cos(static_cast<double>(angle)));
        offsetX = (sine + 0.0) * reach;
        offsetY = cosine * reach;
    }
    else
    {
        MCFrameOfRef turned = Frame;
        const double radians = (static_cast<double>(angle) + 45.0) * 0x1.1df46a2526c7ap-6;
        const float s = static_cast<float>(std::sin(radians));
        const float c = static_cast<float>(std::cos(radians));
        const MCVector3D oldI = turned.I;
        turned.I = turned.I * c + turned.J * s;
        turned.J = turned.J * c - oldI * s;
        const MCVector3D offset = turned.J * reach;
        offsetX = offset.X;
        offsetY = offset.Y;
    }

    const double targetX = offsetX + x;
    const float targetY = static_cast<float>(static_cast<double>(offsetY) + y);

    // Flag 2 walks from the mover out to the point; otherwise from the point back to the mover.
    MCVector2D start;
    MCVector2D end;

    if ((flags & 2) != 0)
    {
        end.X = static_cast<float>(targetX);
        start.X = x;
        start.Y = y;
        end.Y = targetY;
    }
    else
    {
        start.Y = targetY;
        start.X = static_cast<float>(targetX);
        end.X = x;
        end.Y = y;
    }

    // Half a map cell per step.
    const double deltaX = static_cast<double>(end.X) - start.X;
    const float deltaXf = static_cast<float>(deltaX);
    const float deltaY = end.Y - start.Y;
    const float length =
        static_cast<float>(std::sqrt(static_cast<double>(deltaY) * deltaY + static_cast<double>(deltaXf) * deltaXf));
    double directionX = deltaX;
    float directionY = deltaY;

    if (length != 0.0)
    {
        directionX = static_cast<double>(deltaXf) / length;
        directionY = static_cast<float>(static_cast<double>(deltaY) / length);
    }

    const float stepLength = static_cast<float>(static_cast<double>(MCTerrain::MetersPerVertex) * 0.33333334f * 0.5);
    const float stepX = static_cast<float>(directionX * stepLength);
    const double stepYExact = static_cast<double>(directionY) * stepLength;
    const float stepY = static_cast<float>(stepYExact);

    if (std::sqrt(stepYExact * stepY + static_cast<double>(stepX) * stepX) == 0.0)
    {
        MCVector3D result;
        result.X = x;
        result.Y = y;
        result.Z = 0.0f;
        return result;
    }

    const MCVector2D span = start - end;
    const float maxDistance =
        static_cast<float>(std::sqrt(static_cast<double>(span.X) * span.X + static_cast<double>(span.Y) * span.Y));
    float traveled = 0.0f;
    MCVector2D current = start;

    // Whether the cell under current is passable.
    auto cellPassable = [&]()
    {
        MCVector3D point;
        point.X = current.X;
        point.Y = current.Y;
        point.Z = 0.0f;
        int32_t tileR;
        int32_t tileC;
        int32_t cellR;
        int32_t cellC;
        MCScenarioMap::WorldToMapPos(point, tileR, tileC, cellR, cellC);

        // Port fix: the walk can leave the map, where the original reads outside it. Off the map is impassable.
        if (!GameMap().OnMap(tileR, tileC))
        {
            return 0u;
        }

        return GameMap().Map[GameMap().Width * tileR + tileC].GetCellPassable(cellR, cellC);
    };

    uint32_t passable = cellPassable();
    MCVector2D previous = start;
    // Walk until the cell changes kind (or the distance runs out); the answer is the step before.
    const uint32_t keepGoingWhile = (flags & 2) != 0 ? 1u : 0u;

    if ((passable != 0) == (keepGoingWhile != 0))
    {
        while (traveled < maxDistance)
        {
            previous = current;
            current.X = stepX + current.X;
            current.Y = stepY + current.Y;
            const double dx = static_cast<double>(current.X) - start.X;
            const double dy = static_cast<double>(current.Y) - start.Y;
            traveled = static_cast<float>(std::sqrt(dx * dx + dy * dy));
            passable = cellPassable();

            if ((passable != 0) != (keepGoingWhile != 0))
            {
                break;
            }
        }
    }

    MCVector3D ground;
    ground.X = previous.X;
    ground.Y = previous.Y;
    ground.Z = 0.0f;
    MCVector3D result;
    result.X = previous.X;
    result.Y = previous.Y;
    result.Z = GameMap().GetTerrainElevation(ground);
    return result;
}

auto MCMover::LineOfFire(MCGameObject& target) -> int
{
    int32_t tileR;
    int32_t tileC;
    int32_t cellR;
    int32_t cellC;
    MCScenarioMap::WorldToMapPos(target.GetPosition(), tileR, tileC, cellR, cellC);
    target.ClearLineOfFire();
    const int result = GameMap().LineOfFire(Position, target.GetPosition());
    target.RestoreLineOfFire();
    return result;
}

auto MCMover::LineOfFire(MCVector3D point) -> int
{
    int32_t tileR;
    int32_t tileC;
    int32_t cellR;
    int32_t cellC;
    MCScenarioMap::WorldToMapPos(point, tileR, tileC, cellR, cellC);
    return GameMap().LineOfFire(Position, point);
}

auto MCMover::LineOfSensor(MCGameObject& target, int32_t& sensorResult, int32_t& losResult) -> void
{
    // Eye to eye, ten meters up; neither blocks itself.
    MCVector3D start;
    start.X = Position.X;
    start.Y = Position.Y;
    start.Z = static_cast<float>(static_cast<double>(WorldUnitsPerMeter) * 10.0 + Position.Z);
    const MCVector3D targetPosition = target.GetPosition();
    MCVector3D end;
    end.X = targetPosition.X;
    end.Y = targetPosition.Y;
    end.Z = static_cast<float>(static_cast<double>(WorldUnitsPerMeter) * 10.0 + targetPosition.Z);
    SetUseMe(0);
    target.SetUseMe(0);
    GameMap().LineOfSensor(start, end, sensorResult, losResult);
    SetUseMe(1);
    target.SetUseMe(1);
}

auto MCMover::HandleEvent(MCObjectEvent& event) -> int32_t
{
    switch (event.Type)
    {
        case 0:
        {
            // Interface events.
            switch (event.Id)
            {
                case 0x1c:
                {
                    Selected = 1;
                    SelectionIndex = event.SelectionIndex;
                    return 0;
                }
                case 0x1d:
                {
                    SetSelected(0);
                    SelectionIndex = -1;
                    return 0;
                }
                case 0x1e:
                case 0x1f:
                {
                    return 0;
                }
                default:
                {
                    if (event.Id < 0 || event.Id > 0x1b)
                    {
                        Fatal(2, " Bad ObjectEvent GUI Code ");
                    }

                    return 0;
                }
            }
        }
        case 1:
        {
            if (event.Id != 6 && event.Id != 7)
            {
                Fatal(0, " Bad ObjectEvent Message Code ");
            }

            return 0;
        }
        case 2:
        {
            if (event.Id < 0 || event.Id > 8)
            {
                Fatal(3, " Bad ObjectEvent Combat Code ");
            }

            return 0;
        }
        default:
        {
            Fatal(1, std::format("Mover::handleEvent->Bad ObjectEvent Type ({})", event.Type));
        }
    }
}

auto MCMover::HandleTacticalOrder(MCTacticalOrder tacOrder, int32_t priority, int queuePlayerOrder) -> int32_t
{
    if (queuePlayerOrder != 0)
    {
        tacOrder.Pack();
    }

    // A client checks the order survives packing (the result isn't used).
    if (MultiPlayer() != nullptr && MultiPlayer()->IsServer == 0)
    {
        tacOrder.Pack();
        MCTacticalOrder check;
        check.Reset();
        check.Data[0] = tacOrder.Data[0];
        check.Data[1] = tacOrder.Data[1];
        check.Unpack();
    }

    int32_t radioMessageId = -1;
    int giveOrder = 1;
    bool checkCanMove = false;

    switch (tacOrder.Code)
    {
        case MCTacticalOrderCode::Wait:
        case MCTacticalOrderCode::Escort:
        case MCTacticalOrderCode::Follow:
        case MCTacticalOrderCode::Guard:
        case MCTacticalOrderCode::Stop:
        case MCTacticalOrderCode::PowerUp:
        case MCTacticalOrderCode::PowerDown:
        case MCTacticalOrderCode::WayPointsDone:
        case MCTacticalOrderCode::Eject:
        case MCTacticalOrderCode::AttackPoint:
        case MCTacticalOrderCode::HoldFire:
        case MCTacticalOrderCode::Withdraw:
        case MCTacticalOrderCode::Capture:
        case MCTacticalOrderCode::Refit:
        case MCTacticalOrderCode::GetFixed:
        case MCTacticalOrderCode::LoadIntoCarrier:
        case MCTacticalOrderCode::DeployElementals:
            break;
        case MCTacticalOrderCode::MoveToPoint:
        {
            // A group member's delayed start.
            const int32_t delay = SelectionIndex;

            if (delay != -1)
            {
                tacOrder.DelayedTime = static_cast<float>(delay) * DelayedOrderTime + ScenarioTime;
            }

            if (IsDisabled() != 0 && CanMove() == 0)
            {
                radioMessageId = 0x1f;
                giveOrder = 0;
            }
            break;
        }

        case MCTacticalOrderCode::JumpToPoint:
        case MCTacticalOrderCode::JumpToObject:
        {
            // Only mechs jump, not onto their own side, within range, onto an open cell.
            int canJumpThere = ObjectClass == MCObjectClass::BattleMech ? 1 : 0;
            std::shared_ptr<MCGameObject> target = LockObject(tacOrder.Target);

            if (target != nullptr && IsMoverClass(target->ObjectClass) && target->GetTeam() == GetTeam())
            {
                canJumpThere = 0;
            }

            const float jumpRange = GetJumpRange();
            MCVector3D jumpGoal = tacOrder.GetWayPoint(0);

            // Port fix (Redux HD): a queued jump's reach is judged where it starts from, as it starts
            // (RefuseJumpOutOfReach), as single player's is. A guest's was judged here, from where the 'Mech was as the
            // host heard of it: one queued at the end of a long walk was lost, its marker left on the guest's map.
            if (queuePlayerOrder == 0 && jumpRange < DistanceFrom(jumpGoal))
            {
                canJumpThere = 0;
            }

            bool cellOpen = true;

            if (ObjectClass == MCObjectClass::BattleMech)
            {
                int32_t tileR;
                int32_t tileC;
                int32_t cellR;
                int32_t cellC;
                MCScenarioMap::WorldToMapPos(tacOrder.GetWayPoint(0), tileR, tileC, cellR, cellC);
                // Port fix: the player's jump point can be off the map, where the original reads outside it.
                cellOpen = GameMap().OnMap(tileR, tileC) &&
                           GameMap().Map[GameMap().Width * tileR + tileC].GetCellPassable(cellR, cellC) != 0;
            }

            if (!cellOpen || canJumpThere == 0)
            {
                radioMessageId = 0x1b;
                giveOrder = 0;
            }

            checkCanMove = true;
            break;
        }

        case MCTacticalOrderCode::MoveToObject:
        case MCTacticalOrderCode::TraversePath:
        case MCTacticalOrderCode::PatrolPath:
            checkCanMove = true;
            break;
        case MCTacticalOrderCode::AttackObject:
        {
            // An attack by jumping (method 1) becomes a jump onto the target.
            if (tacOrder.AttackParams.Method == 1)
            {
                tacOrder.Code = MCTacticalOrderCode::JumpToObject;
                tacOrder.MoveParams.Wait = 0;
                tacOrder.MoveParams.WayPath.Mode[0] = 0;

                if (LockObject(tacOrder.Target) != nullptr)
                {
                    tacOrder.SetWayPoint(0, LockObject(tacOrder.Target)->GetPosition());
                }
            }
            break;
        }
        default:
        {
            Assert(false, 1,
                   std::format("Mover::handleTacticalOrder->Bad TacOrder Code ({})", static_cast<int>(tacOrder.Code)));
            return 1;
        }
    }

    if (checkCanMove && IsDisabled() != 0 && CanMove() == 0)
    {
        radioMessageId = 0x1f;
        giveOrder = 0;
    }

    std::shared_ptr<MCMechWarrior> vehiclePilot = Pilot.lock();

    if (vehiclePilot != nullptr)
    {
        vehiclePilot->RadioMessage(radioMessageId, 1);
    }

    if (MultiPlayer() != nullptr)
    {
        tacOrder.SetId(*vehiclePilot);
    }

    if (giveOrder != 0)
    {
        switch (tacOrder.Origin)
        {
            case MCOrderOrigin::Player:
            {
                if (queuePlayerOrder != 0)
                {
                    vehiclePilot->AddQueuedTacOrder(tacOrder);
                    vehiclePilot->TacOrderQueueExecuting = true;
                    return 0;
                }

                vehiclePilot->SetPlayerTacOrder(tacOrder, 0);
                break;
            }
            case MCOrderOrigin::Commander:
            {
                vehiclePilot->SetGeneralTacOrder(tacOrder);
                return 0;
            }
            case MCOrderOrigin::Self:
            {
                vehiclePilot->SetAlarmTacOrder(tacOrder, priority);
                return 0;
            }
            default:
                break;
        }
    }

    return 0;
}

auto MCMover::ReduceAntiMissileAmmo(int32_t numShots) -> void
{
    if (numShots > 0)
    {
        ReduceAmmo(MasterComponentList[Inventory[AntiMissileSystem[0]].MasterID].AmmoMasterId, numShots);
    }
}

auto MCMover::FireAntiMissileSystem(int32_t numMissiles, int32_t& antiMissileShots) -> int32_t
{
    for (int32_t i = 0; i < NumAntiMissileSystems; i++)
    {
        const MCInventoryItem& system = Inventory[AntiMissileSystem[i]];

        // Port fix: the original read its ammunition's total at -1 where nothing the unit carries has that ammunition.
        if (numMissiles <= 0 || system.AmmoIndex < 0 || AmmoTypeTotal[system.AmmoIndex].CurAmount <= 0)
        {
            continue;
        }

        // Each volley stops one to six missiles.
        const int32_t clan = system.MasterID == MasterClanAntiMissileSystemID ? 1 : 0;

        for (int32_t volley = 0; volley < AntiMissileSystemStats[clan][0]; volley++)
        {
            numMissiles += -1 - RandomNumber(6);
        }

        antiMissileShots = (RandomNumber(6) + 1) * AntiMissileSystemStats[clan][1];
    }

    if (numMissiles < 0)
    {
        numMissiles = 0;
    }

    return numMissiles;
}

auto MCMover::PilotingCheck(uint32_t, float) -> void
{
    PilotingCheckPending = false;
}

auto MCMover::UpdateDamageTakenRate() -> void
{
    if (!(DamageRateCheckTime < ScenarioTime))
    {
        return;
    }

    const int32_t damageRate = static_cast<int32_t>(static_cast<double>(DamageRateTally) / DamageRateFrequency);

    if (damageRate > 10)
    {
        Pilot.lock()->TriggerAlarm(MCPilotAlarmType::DamageTakenRate, static_cast<uint32_t>(damageRate));
    }

    DamageRateTally = 0.0f;
    DamageRateCheckTime = DamageRateFrequency + DamageRateCheckTime;
}

auto MCMover::SetTeam(std::shared_ptr<MCTeam> newTeam) -> int32_t
{
    Team = newTeam;
    SetAlignment(newTeam->Alignment);

    if (SensorSystem.lock() != nullptr)
    {
        SensorSystem.lock()->SetTeam(Team.lock());
        SensorSystem.lock()->ScanFrequency = ContactUpdateFrequency;
    }

    if (Team.lock() != nullptr)
    {
        if (Ecm != 0xff)
        {
            EcmTracker = Team.lock()->AddEcm(SharedAs<MCGameObject>(), Inventory[Ecm].MasterID);
        }

        if (Jammer != 0xff)
        {
            JammerTracker = Team.lock()->AddJammer(SharedAs<MCGameObject>(), Inventory[Jammer].MasterID);
        }
    }

    if (Pilot.lock() != nullptr)
    {
        Pilot.lock()->SetTeam(newTeam);
    }

    return 0;
}

auto MCMover::SetGroup(std::shared_ptr<MCMoverGroup> newGroup) -> int32_t
{
    Group = newGroup;

    if (newGroup != nullptr && Pilot.lock() != nullptr)
    {
        Pilot.lock()->ClearCurTacOrder(0, 0);
        Pilot.lock()->OrderState = MCOrderState::General;
    }

    return 0;
}

auto MCMover::SetPilot(std::shared_ptr<MCMechWarrior> newPilot) -> void
{
    Pilot = newPilot;

    if (SensorSystem.lock() != nullptr)
    {
        SensorSystem.lock()->SetRange(SensorSystem.lock()->Range);
    }

    newPilot->Alignment = static_cast<int8_t>(Alignment);
    newPilot->SetVehicle(SharedAs<MCGameObject>());
}

auto MCMover::GetPoint() const -> std::shared_ptr<MCMover>
{
    if (Group.lock() != nullptr)
    {
        return Group.lock()->GetPoint();
    }

    return nullptr;
}

auto MCMover::AddWeaponFireChunk(int32_t which, MCWeaponFireChunk& chunk) -> int32_t
{
    if (NumWeaponFireChunks[which] == MaxWeaponFireChunks)
    {
        Fatal(0, " Mover::addWeaponFireChunk--Too many weaponfire chunks ");
    }

    chunk.Pack();
    WeaponFireChunks[which][NumWeaponFireChunks[which]] = chunk.Data;
    NumWeaponFireChunks[which]++;
    return NumWeaponFireChunks[which];
}

auto MCMover::QueueWeaponFireChunk(MCWeaponFireChunk& chunk, std::string_view badChunk) -> void
{
    chunk.Pack();
    MCWeaponFireChunk check;
    check.Init();
    check.Data = chunk.Data;
    check.Unpack(*this);

    if (chunk.EqualTo(check) == 0)
    {
        Fatal(0, badChunk);
    }

    AddWeaponFireChunk(0, chunk);
}

auto MCMover::AddWeaponFireChunks(int32_t which, std::span<const uint64_t> packedChunks) -> int32_t
{
    // The chunks come from the server; those that don't fit are dropped (the original was fatal).
    if (NumWeaponFireChunks[which] + std::ssize(packedChunks) > MaxWeaponFireChunks - 1)
    {
        packedChunks =
            packedChunks.first(static_cast<size_t>(std::max(MaxWeaponFireChunks - 1 - NumWeaponFireChunks[which], 0)));
    }

    for (const uint64_t packed : packedChunks)
    {
        WeaponFireChunks[which][NumWeaponFireChunks[which]] = packed;
        NumWeaponFireChunks[which]++;
        // Unpacked into a scratch chunk (the result isn't kept).
        MCWeaponFireChunk chunk;
        chunk.Init();
        chunk.Data = packed;
        chunk.Unpack(*this);
    }

    return NumWeaponFireChunks[which];
}

auto MCMover::GrabWeaponFireChunks(int32_t which, std::span<uint64_t> packedChunks) -> int32_t
{
    // Port fix (OB-277): the ones left move to the front, to go in the next message. The original only dropped the
    // count, so the ones left were the first ones again: a mover whose shots didn't all fit in a message (ten 12-weapon
    // 'Mechs firing together fill one) sent its first shots twice and its last never, and the other players' games
    // replayed the wrong weapons, their ammunition and recycling drifting.
    const int32_t numChunks = NumWeaponFireChunks[which];
    const int32_t numGrabbed = std::min(static_cast<int32_t>(packedChunks.size()), numChunks);

    // No room, or none queued: nothing moves (a copy onto itself isn't allowed).
    if (numGrabbed == 0)
    {
        return 0;
    }

    const auto queued = WeaponFireChunks[which].begin();
    std::copy_n(queued, numGrabbed, packedChunks.begin());
    std::copy(queued + numGrabbed, queued + numChunks, queued);
    NumWeaponFireChunks[which] = numChunks - numGrabbed;
    return numGrabbed;
}

auto MCMover::UpdateWeaponFireChunks(int32_t which) -> int32_t
{
    // Replays the weapon fire the network sent: each chunk's shot, on its target.
    for (int32_t i = 0; i < NumWeaponFireChunks[which]; i++)
    {
        MCWeaponFireChunk chunk = {0, 0, 0, 0, 0, {0, 0}, 0, 0, 0, 0, 0, 0, -1, 0};
        chunk.Data = WeaponFireChunks[which][i];
        chunk.Unpack(*this);
        CurMoverWeaponFireChunk = chunk;

        const int32_t weaponIndex = NumOther + chunk.WeaponIndex;

        if (IsWeaponIndex(weaponIndex) == 0)
        {
            continue;
        }

        TargetRolo = chunk.TargetType;

        switch (chunk.TargetType)
        {
            case 0:
            case 1:
            case 2:
            {
                std::shared_ptr<MCBaseObject> target;
                std::string_view missing;

                if (chunk.TargetType == 0)
                {
                    target = MultiPlayer()->RosterMover(chunk.TargetId);
                    missing = " Mover.updateWeaponFireChunks: NULL Mover Target (save wfchunk.dbg file) ";
                }
                else
                {
                    target = ObjectList()->FindObjectFromPart(chunk.TargetId);
                    missing = chunk.TargetType == 1
                                  ? " Mover.updateWeaponFireChunks: NULL Terrain Target (save wfchunk.dbg file) "
                                  : " Mover.updateWeaponFireChunks: NULL Special Target (save wfchunk.dbg file) ";
                }

                if (target == nullptr)
                {
                    DebugWeaponFireChunk(chunk, std::nullopt, SharedAs<MCGameObject>());
                    Assert(false, 0, missing);
                }

                // The chunk came from the server, so a target that isn't there, or a hit on an armor location the
                // target doesn't have, is skipped (the original went on with them).
                const auto gameTarget = std::dynamic_pointer_cast<MCGameObject>(target);
                const auto moverTarget = std::dynamic_pointer_cast<MCMover>(target);

                if (gameTarget == nullptr ||
                    (chunk.Hit != 0 && moverTarget != nullptr && !moverTarget->IsHitLocation(chunk.HitLocation)))
                {
                    continue;
                }

                HandleWeaponFire(weaponIndex, gameTarget, std::nullopt, chunk.Hit, EntryAngleTable[chunk.EntryAngle],
                                 chunk.NumMissiles, chunk.NumMissilesPastAms, chunk.NumAntiMissileShots,
                                 chunk.HitLocation);
                break;
            }

            case 3:
            {
                // A point on the ground: the middle of the target cell.
                const float halfSide = WorldUnitsMapSide * 0.5f;
                MCVector3D point;
                point.X =
                    static_cast<float>((chunk.TargetCell[1] + 0.5f) * static_cast<double>(MetersPerCell()) - halfSide);
                point.Y = static_cast<float>(
                    (static_cast<double>(halfSide) - chunk.TargetCell[0] * static_cast<double>(MetersPerCell())) -
                    static_cast<double>(MetersPerCell()) * 0.5f);
                point.Z = 0.0f;
                point.Z = GameMap().GetTerrainElevation(point);
                HandleWeaponFire(weaponIndex, nullptr, point, chunk.Hit, 0.0f, chunk.NumMissiles,
                                 chunk.NumMissilesPastAms, 0, 0);
                break;
            }

            default:
            {
                break;
            }
        }
    }

    NumWeaponFireChunks[which] = 0;
    return 0;
}

auto MCMover::ClearCriticalHitChunks(int32_t which) -> int32_t
{
    const int32_t numChunks = NumCriticalHitChunks[which];
    NumCriticalHitChunks[which] = 0;
    return numChunks;
}

auto MCMover::AddCriticalHitChunk(int32_t which, int32_t bodyLocation, int32_t criticalSpace) -> int32_t
{
    // Port-only (Redux HD; the workspace's SPEC-coop.md, "Drift"): a host's critical hit goes among its weapon hits,
    // where it falls, so a guest's game makes it in the host's order. In its own queue it went after every hit of the
    // update, and a guest's game made it after hits the host's made after it (a location destroyed first there, or its
    // pilot out before the wounds of the ammunition that blew up).
    if (which == 0 && MultiPlayer() != nullptr && MCMultiPlayer::HitsInOrder())
    {
        MultiPlayer()->AddCriticalHitChunk(*this, bodyLocation, criticalSpace);
        return NumCriticalHitChunks[which];
    }

    if (NumCriticalHitChunks[which] == MaxWeaponFireChunks)
    {
        Fatal(0, " Mover::addCriticalHitChunk--Too many criticalhit chunks ");
    }

    CriticalHitChunks[which][NumCriticalHitChunks[which]] =
        static_cast<uint8_t>(bodyLocation * CriticalSpacesPerLocation + criticalSpace);
    NumCriticalHitChunks[which]++;
    return NumCriticalHitChunks[which];
}

auto MCMover::AddCriticalHitChunks(int32_t which, std::span<const uint8_t> packedChunks) -> int32_t
{
    // The chunks come from the server; those that don't fit are dropped (the original was fatal).
    if (NumCriticalHitChunks[which] + std::ssize(packedChunks) > MaxWeaponFireChunks - 1)
    {
        packedChunks =
            packedChunks.first(static_cast<size_t>(std::max(MaxWeaponFireChunks - 1 - NumCriticalHitChunks[which], 0)));
    }

    std::ranges::copy(packedChunks, CriticalHitChunks[which].begin() + NumCriticalHitChunks[which]);
    NumCriticalHitChunks[which] += static_cast<int32_t>(packedChunks.size());
    return NumCriticalHitChunks[which];
}

auto MCMover::GrabCriticalHitChunks(int32_t which, std::span<uint8_t> packedChunks) -> int32_t
{
    const int32_t numChunks = NumCriticalHitChunks[which];
    std::copy_n(CriticalHitChunks[which].begin(), numChunks, packedChunks.begin());
    return numChunks;
}

auto MCMover::UpdateCriticalHitChunks(int32_t which) -> int32_t
{
    NumCriticalHitChunks[which] = 0;
    return 0;
}

auto MCMover::ClearRadioChunks(int32_t which) -> int32_t
{
    const int32_t numChunks = NumRadioChunks[which];
    NumRadioChunks[which] = 0;
    return numChunks;
}

auto MCMover::AddRadioChunk(int32_t which, uint8_t msg) -> int32_t
{
    if (NumRadioChunks[which] == MaxRadioChunks)
    {
        return MaxRadioChunks;
    }

    RadioChunks[which][NumRadioChunks[which]] = msg;
    NumRadioChunks[which]++;
    return NumRadioChunks[which];
}

auto MCMover::AddRadioChunks(int32_t which, std::span<const uint8_t> packedChunks) -> int32_t
{
    for (const uint8_t msg : packedChunks)
    {
        AddRadioChunk(which, msg);
    }

    return NumRadioChunks[which];
}

auto MCMover::GrabRadioChunks(int32_t which, std::span<uint8_t> packedChunks) -> int32_t
{
    const int32_t numChunks = NumRadioChunks[which];
    std::copy_n(RadioChunks[which].begin(), numChunks, packedChunks.begin());
    return numChunks;
}

auto MCMover::BuildPathMoveChunk(std::string_view badChunk) -> void
{
    MoveChunk.Reset();

    if (Pilot.lock() != nullptr)
    {
        Pilot.lock()->GetMovePath();
        MoveChunk.Build(*this, *Pilot.lock()->MoveOrders.Path[0], *Pilot.lock()->MoveOrders.Path[1]);
    }

    PackMoveChunk(badChunk);
}

auto MCMover::PackMoveChunk(std::string_view badChunk) -> void
{
    MoveChunk.Pack(*this);

    // Checks the chunk unpacks to what was packed; a chunk that can't is replaced by an empty one.
    MCMoveChunk check;
    check.StepPos[0][0] = -1;
    check.StepPos[0][1] = -1;
    check.Run = 0;
    check.NumSteps = 0;
    check.Data = MoveChunk.Data;

    if (check.Unpack(*this))
    {
        if (MoveChunk.EqualTo(*this, check) == 0)
        {
            Fatal(0, badChunk);
        }
    }
    else
    {
        MoveChunk.Reset();
        MoveChunk.Build(*this);
        MoveChunk.Pack(*this);
    }
}

auto MCMover::FollowMoveChunk(uint32_t chunk) -> void
{
    MoveChunk.Reset();
    MoveChunk.Data = chunk;

    // Steps off the map, from the server's message, are ignored.
    if (MoveChunk.Unpack(*this) && MoveChunk.OnMap())
    {
        MCMovePath& path = GetPilot()->GetMovePath();
        path.SetMoveChunk(MoveChunk);

        // Skip ahead to the step nearest the mover.
        if (path.NumStepsWhenNotPaused > 1)
        {
            int32_t step = path.NumStepsWhenNotPaused;

            do
            {
                step--;

                if (step < 1)
                {
                    break;
                }
            } while (MapCellDiagonal() < DistanceFrom(path.StepList[step].Destination));

            path.CurStep = step;
        }

        NewMoveChunk = true;
    }
}

auto MCMover::SetStatusChunkTarget(std::string_view badTarget) -> void
{
    if (Pilot.lock() == nullptr)
    {
        return;
    }

    // Port-only (Redux HD; the workspace's "Same battle" notes): a co-op host's update reads its pilot's last target and
    // changes nothing, so the host's battle stays single player's; 1998's (a match's) forgets one no longer worth
    // shooting there and then, and the pilot's attack order on it, a frame or more before the pilot's brain would.
    std::shared_ptr<MCGameObject> target =
        MCCoopIds::InForce() ? Pilot.lock()->PeekLastTarget() : Pilot.lock()->GetLastTarget();

    if (target == nullptr)
    {
        return;
    }

    const MCObjectClass targetClass = target->ObjectClass;

    switch (targetClass)
    {
        case MCObjectClass::Unused1:
        case MCObjectClass::Building:
        case MCObjectClass::Debris:
        case MCObjectClass::Tree:
        case MCObjectClass::TerrainObject:
        case MCObjectClass::Unused17:
        case MCObjectClass::MiscTerrainObject:
        case MCObjectClass::Jet:
        case MCObjectClass::TreeBuilding:
        case MCObjectClass::Turret:
        case MCObjectClass::Gate:
        case MCObjectClass::Light:
        {
            // A terrain object: its block, vertex and item from the part id.
            StatusChunk.TargetType = 2;
            StatusChunk.TargetId = target->PartId;
            const int32_t terrainPart = target->PartId - 0x1000;
            StatusChunk.TargetBlockOrTrainNumber = terrainPart / 0xc80;
            const int32_t inBlock = terrainPart % 0xc80;
            StatusChunk.TargetVertexOrCarNumber = inBlock / 8;
            StatusChunk.TargetItemNumber = static_cast<uint8_t>(inBlock % 8);
            break;
        }

        case MCObjectClass::BattleMech:
        case MCObjectClass::GroundVehicle:
        case MCObjectClass::Elemental:
        {
            StatusChunk.TargetType = 1;
            StatusChunk.TargetId = std::static_pointer_cast<MCMover>(target)->NetRosterIndex;
            break;
        }
        case MCObjectClass::CameraDrone:
        {
            StatusChunk.TargetType = 3;
            StatusChunk.TargetId = target->PartId;
            StatusChunk.TargetBlockOrTrainNumber = 0x80;
            StatusChunk.TargetVertexOrCarNumber = target->PartId - 0x802c8;
            break;
        }
        case MCObjectClass::TrainCar:
        {
            StatusChunk.TargetType = 3;
            StatusChunk.TargetId = target->PartId;
            const int32_t trainPart = target->PartId - 0x7d000;
            StatusChunk.TargetBlockOrTrainNumber = trainPart / 100;
            StatusChunk.TargetVertexOrCarNumber = trainPart % 100;
            break;
        }

        default:
            Fatal(static_cast<int32_t>(targetClass), badTarget);
    }
}

auto MCMover::SetStatusChunkJump(MCVector3D landing) -> void
{
    StatusChunk.JumpOrder = 1;
    int32_t cellR = 0;
    int32_t cellC = 0;
    WorldCoordToMapCell(landing, cellR, cellC);
    StatusChunk.TargetCellRC[0] = static_cast<int16_t>(cellR);
    StatusChunk.TargetCellRC[1] = static_cast<int16_t>(cellC);
}

auto MCMover::TakeStatusChunkTarget() -> void
{
    int32_t targetPartId = 0;

    if (StatusChunk.JumpOrder == 0 && static_cast<int8_t>(StatusChunk.TargetType) > 0)
    {
        if (StatusChunk.TargetType == 1)
        {
            targetPartId = LockObject(MultiPlayer()->MoverRoster[StatusChunk.TargetId])->PartId;
        }
        else if (StatusChunk.TargetType < 4)
        {
            targetPartId = StatusChunk.TargetId;
        }
    }

    if (Pilot.lock() == nullptr)
    {
        return;
    }

    std::shared_ptr<MCGameObject> target;
    int keepTarget = 0;

    if (targetPartId != 0)
    {
        std::shared_ptr<MCGameObject> lastTarget = Pilot.lock()->GetLastTarget();

        if (lastTarget != nullptr && lastTarget->PartId == targetPartId)
        {
            keepTarget = 1;
        }
        else
        {
            target = std::static_pointer_cast<MCGameObject>(ObjectList()->FindObjectFromPart(targetPartId));
        }
    }

    if (keepTarget == 0)
    {
        Pilot.lock()->SetLastTarget(target, 0, 0);
    }
}

auto MCMover::PackStatusChunk(std::string_view badChunk) -> void
{
    if (HasWithdrawn() && IsMatchsComputer())
    {
        StatusChunk.BodyState = MCStatusChunk::WithdrawnBodyState;
    }

    StatusChunk.Pack();

    // Checks the chunk unpacks to what was packed.
    MCStatusChunk check;
    check.Data = StatusChunk.Data;
    check.Unpack();

    if (!StatusChunk.EqualTo(check))
    {
        Fatal(0, badChunk);
    }
}

auto MCMover::TakeStatusChunk(uint32_t chunk) -> bool
{
    StatusChunk.Reset();
    StatusChunk.Data = chunk;
    StatusChunk.Unpack();

    if (StatusChunkUnpackErr != 0 || TakeWithdrawal())
    {
        return false;
    }

    TakeStatusChunkTarget();
    return true;
}

auto MCMover::UpdateRadioChunks(int32_t which) -> int32_t
{
    if (NetPlayerId >= 0)
    {
        for (int32_t i = 0; i < NumRadioChunks[which]; i++)
        {
            PlayMessage(static_cast<MCRadioMessageType>(RadioChunks[which][i]), 0);
        }
    }

    NumRadioChunks[which] = 0;
    return 0;
}

auto MCMover::PlayMessage(MCRadioMessageType messageId, int propogateIfMultiplayer) const -> void
{
    if (Pilot.lock() != nullptr)
    {
        Pilot.lock()->RadioMessage(messageId, propogateIfMultiplayer);
    }
}

namespace
{
    /// <summary>Whether <paramref name="bits"/> shows any corner of the tile the object stands on.</summary>
    int TileVisible(MCByteFlag& bits, const MCObjectPosition& objPosition)
    {
        const uint32_t row = static_cast<uint32_t>(objPosition.TileR);
        const uint32_t col = static_cast<uint32_t>(objPosition.TileC);

        if (bits.GetFlag(row, col) != 0)
        {
            return 1;
        }

        if (bits.GetFlag(row + 1, col) != 0)
        {
            return 1;
        }

        if (bits.GetFlag(row + 1, col + 1) != 0)
        {
            return 1;
        }

        return bits.GetFlag(row, col + 1) != 0 ? 1 : 0;
    }
}

auto MCMover::IsRevealed() -> int
{
    // Port fix: a unit the mission's script has yet to bring in has no place on the map, so it's never seen (its card
    // shows where the mission was started without logistics, and a right-click puts the camera on it).
    const std::shared_ptr<const MCObjectPosition> position = ObjPosition.lock();

    if (position == nullptr)
    {
        return 0;
    }

    // The home side's visibility bits (the names are the original's, swapped).
    MCByteFlag& bits = Terrain()->HomeVisibleBits();
    return TileVisible(bits, *position);
}

auto MCMover::GetDamageClass(int32_t& damageClass, int& shutDown) -> void
{
    const double quotient = static_cast<double>(CurCV) / MaxCV;
    const float health = static_cast<float>(quotient);

    if (quotient > 0.9)
    {
        damageClass = 0;
    }
    else if (health > 0.75)
    {
        damageClass = 1;
    }
    else if (health > 0.5)
    {
        damageClass = 2;
    }
    else if (health > 0.1)
    {
        damageClass = 3;
    }
    else
    {
        damageClass = 4;
    }

    shutDown = Status == 5 ? 1 : 0;
}

auto MCMover::GetInventoryDamage(int32_t itemIndex) -> int32_t
{
    if (itemIndex >= NumAmmos + NumWeapons + NumOther)
    {
        return 0;
    }

    const MCInventoryItem& item = Inventory[itemIndex];
    return static_cast<int8_t>(MasterComponentList[item.MasterID].Health) - item.Health;
}

auto MCMover::GetProbeEffect() -> float
{
    if (Probe != 0xff && Inventory[Probe].Disabled == 0)
    {
        return MasterComponentList[Inventory[Probe].MasterID].RangeOrHeat;
    }

    return 0.0f;
}

auto MCMover::GetVisualRange() -> float
{
    return GetProbeEffect() + MaxVisualRadius;
}

auto MCMover::GetChallenger() -> std::shared_ptr<MCGameObject>
{
    std::shared_ptr<MCGameObject> current = LockObject(Challenger);

    if (current != nullptr && current->IsDisabled() != 0)
    {
        Challenger.reset();
        return nullptr;
    }

    return current;
}

namespace
{
    /// <summary>
    /// Port-only (Redux HD; the workspace's SPEC-coop.md, "Artillery and salvage"): whether this game rolls a disabled
    /// enemy 'Mech's salvage: single player's, and a co-op mission's host's (a match's never).
    /// </summary>
    bool RollsSalvage()
    {
        const std::shared_ptr<MCMultiPlayer> game = MultiPlayer();
        return game == nullptr || (MCCoopIds::InForce() && game->IsServer != 0);
    }

    /// <summary>
    /// Port-only (Redux HD; the workspace's SPEC-coop.md, "Drift"): a co-op host's 'Mech blown apart by its salvage roll,
    /// which only the host's game rolls, sent to every guest as it now is.
    /// </summary>
    void TellBlownApart(const MCMover& mover)
    {
        const std::shared_ptr<MCMultiPlayer> game = MultiPlayer();

        if (game == nullptr)
        {
            return;
        }

        for (int32_t index = 0; index < game->NumMovers; index++)
        {
            if (LockObject(game->MoverRoster[static_cast<size_t>(index)]).get() == &mover)
            {
                const std::array<uint16_t, 1> unit{static_cast<uint16_t>(index)};
                game->SendCoopUnits(std::nullopt, unit);
                return;
            }
        }

        SDL_Log("MCMover: co-op salvage %d blown apart isn't in the roster; the guests learn it from the digest",
                static_cast<int32_t>(mover.PartId));
    }

    /// <summary>
    /// Port-only (Redux HD; the workspace's SPEC-coop.md, "Artillery and salvage"): tells a co-op host's guests, for their
    /// SALVAGE pages, that it has listed <paramref name="mover"/> as salvage, or taken it off its list.
    /// </summary>
    void TellSalvage(const MCMover& mover, bool listed)
    {
        MCAblEffects::Tell({.Routine = MCAblRoutineKey::SetSalvageStatus,
                            .Integers = {MCCoopIds::ToScript(mover.PartId), listed ? 1 : 0}});
    }
}

auto MCMover::Disable(uint32_t cause) -> void
{
    if (IsDisabled() != 0)
    {
        return;
    }

    if (Pilot.lock() != nullptr)
    {
        Pilot.lock()->HandleAlarm(MCPilotAlarmType::VehicleIncapacitated, cause);
    }

    Status = 1;
    DisableThisFrame = true;

    if (Alignment == HomeTeam()->Alignment)
    {
        FriendlyDestroyed = 1;
    }
    else
    {
        // An enemy mech is salvage, unless the roll (or the cause) blows it apart.
        // Port-only (Redux HD; the workspace's SPEC-coop.md, "Artillery and salvage"): a co-op mission's host rolls it
        // as single player does.
        if (RollsSalvage() && ObjectClass == MCObjectClass::BattleMech)
        {
            if (SalvageRoll == -999)
            {
                SalvageRoll = RollDice(MechSalvageChance);
            }

            if (cause == 3 || cause == 2)
            {
                if (SalvageRoll == 0 && CantBlowSalvage == 0)
                {
                    for (int32_t i = 0; i < NumBodyLocations(); i++)
                    {
                        DestroyBodyLocation(i);
                    }

                    Status = 2;
                    TellBlownApart(*this);
                }
                else
                {
                    TacticalInterface()->AddSalvage(SharedAs<MCGameObject>());
                    TellSalvage(*this, true);
                }
            }
            else if (CantBlowSalvage == 0 && SalvageRoll == 0)
            {
                for (int32_t i = 0; i < NumBodyLocations(); i++)
                {
                    DestroyBodyLocation(i);
                }

                Status = 2;

                if (TacticalInterface()->RemoveSalvage(*this, 1) != 0)
                {
                    TellSalvage(*this, false);
                }

                TellBlownApart(*this);
            }
        }

        EnemyDestroyed = 1;
    }

    if (SensorSystem.lock() != nullptr)
    {
        SensorSystem.lock()->Disable();
    }
}

auto MCMover::ShutDown() -> void
{
    if (IsDisabled() == 0 && Status != 5 && Status != 4)
    {
        Status = 4;
        ShutDownThisFrame = true;
    }
}

auto MCMover::StartUp() -> void
{
    if (IsDisabled() == 0 && Status != 3 && Status != 0)
    {
        Status = 3;
        StartUpThisFrame = true;
    }
}

auto MCMover::FollowsHost() -> bool
{
    return MultiPlayer() != nullptr && MultiPlayer()->IsServer == 0 && MCCoopIds::InForce();
}

auto MCMover::IsWithdrawing() -> int
{
    return Pilot.lock()->CurTacOrder.Code == MCTacticalOrderCode::Withdraw ? 1 : 0;
}

auto MCMover::IsMatchsComputer() -> bool
{
    return MultiPlayer() != nullptr && !MCCoopIds::InForce() && !MCForces::IsPlayerCommander(GetCommanderId());
}

auto MCMover::HasWithdrawn() const -> bool
{
    const std::shared_ptr<MCMechWarrior> pilot = Pilot.lock();
    return Withdrawing && pilot != nullptr && pilot->Status == MCMechWarrior::WithdrawnStatus;
}

auto MCMover::FadedLeaving() const -> std::optional<float>
{
    return HasWithdrawn() && DrawnLast && LeavingTime < LeavingSeconds ? std::optional(LeavingTime / LeavingSeconds)
                                                                       : std::nullopt;
}

auto MCMover::UpdateLeaving() -> void
{
    CollisionsOn = 0;
    // Nothing the mouse finds.
    Appearance->Visible = false;

    if (DrawnLast)
    {
        LeavingTime += FrameLength;
    }

    if (!FadedLeaving().has_value())
    {
        LeavingPicture.reset();
        return;
    }

    const MCLeavingPlace place(*this);
    OnScreen();
    Appearance->Update();
}

MCMover::MCLeavingPlace::MCLeavingPlace(MCMover& unit)
    : _Unit(unit), _Left(unit.Position), _Status(unit.Status), _OrderStage(unit.GetPilot()->CurTacOrder.Stage)
{
    if (unit.LeavingPicture == nullptr)
    {
        unit.LeavingPicture = unit.Appearance->Copy();
    }

    std::swap(unit.Appearance, unit.LeavingPicture);
    const float gone = unit.LeavingTime * WorldUnitsPerMeter;
    unit.Position.X += unit.Velocity.X * gone;
    unit.Position.Y += unit.Velocity.Y * gone;
    unit.Position.Z = MCTerrain::GetTerrainElevation(unit.Position);
}

MCMover::MCLeavingPlace::~MCLeavingPlace()
{
    std::swap(_Unit.Appearance, _Unit.LeavingPicture);
    _Unit.Position = _Left;
    _Unit.Status = _Status;
    _Unit.GetPilot()->CurTacOrder.Stage = _OrderStage;
    // Not one of those in view (Select Visible Mechs').
    _Unit.WindowsVisible = 0;
}

auto MCMover::WithdrawalEnds(int visibleNow) -> bool
{
    const std::shared_ptr<MCMultiPlayer> game = MultiPlayer();

    // Original behaviour: a withdrawing unit left once off the player's screen. A match's players' still do, on each
    // player's own; single player's and co-op's go by the battle (OB-294), and so do a match map's computer units, whose
    // host alone knows they withdraw: by its screen, they left while other players watched them.
    if (game != nullptr && !MCCoopIds::InForce())
    {
        if (!IsMatchsComputer())
        {
            return visibleNow == 0;
        }

        if (game->IsServer == 0)
        {
            return false;
        }
    }

    const std::shared_ptr<MCMechWarrior> pilot = Pilot.lock();

    if (!MCScenario::RunsScript() || pilot == nullptr)
    {
        return false;
    }

    // Cornered, it stays while any player sees it, as single player's stays on the player's screen.
    const MCWithdrawExit exit = pilot->AtWithdrawExit();

    if (exit == MCWithdrawExit::None || (exit == MCWithdrawExit::Cornered && SeenByPlayers()))
    {
        return false;
    }

    SDL_Log("MCMover: part %d withdraws at its way out at %.1f s, %s", static_cast<int32_t>(PartId), ScenarioTime,
            exit == MCWithdrawExit::Clear ? "no enemy within its route's range" : "cornered, unseen");
    return true;
}

auto MCMover::SeenByPlayers() -> bool
{
    // Their own side's units are drawn on their screens wherever they are; another side's only in their sight.
    const auto isSeenBy = [this](const std::shared_ptr<MCTeam>& players)
    {
        return players != nullptr &&
               (GetAlignment() == players->Alignment ||
                static_cast<MCContactStatus>(GetContactType(players->Id)) == MCContactStatus::Visual);
    };

    if (IsMatchsComputer())
    {
        return isSeenBy(Forces().Team(MCForces::InnerSphereId)) || isSeenBy(Forces().Team(MCForces::ClanId));
    }

    // The co-op host's team: every player's, on one side.
    return isSeenBy(HomeTeam());
}

auto MCMover::WithdrawAsHost() -> void
{
    Withdrawing = true;
    ObjType->HandleDestruction(*this, 0);
}

auto MCMover::TakeWithdrawal() -> bool
{
    if (StatusChunk.BodyState != MCStatusChunk::WithdrawnBodyState || !IsMatchsComputer())
    {
        return false;
    }

    if (!HasWithdrawn())
    {
        WithdrawAsHost();
    }

    return true;
}

auto MCMover::GetGroupId() -> int32_t
{
    if (Group.lock() != nullptr)
    {
        return Group.lock()->GetId();
    }

    return -1;
}

auto MCMover::GetVitalInfo(std::span<uint8_t> vitalInfo) -> int32_t
{
    int32_t size = MCBigGameObject::GetVitalInfo({});
    size = static_cast<int32_t>(DebugStatus.size() + 1) + size + (static_cast<int32_t>(IconName.size() + 1) - 2) +
           (NumAmmos + NumWeapons + 9 + NumOther) * 0x1c;

    for (const int32_t criticalSpaces : NumLocationCriticalSpaces)
    {
        size += criticalSpaces * 8;
    }

    if (!vitalInfo.empty())
    {
        MCBigGameObject::GetVitalInfo(vitalInfo);
    }

    return size;
}

auto MCMover::SetSelected(int32_t newSelected) -> void
{
    // Deselection takes a second (not for network players' movers).
    if (newSelected == 0 && NetPlayerId < 0)
    {
        DeselectTime = ScenarioTime + 1.0f;
        return;
    }

    Selected = newSelected;
    DeselectTime = 0.0f;
}

auto MCMover::EyeProject(const MCVector3D& point) -> MCVector2D
{
    const float sx = point.X - Eye()->Position.X;
    const float sy = point.Y - Eye()->Position.Y;
    const float dz = point.Z - Eye()->Position.Z;
    MCVector2D screen;
    screen.X = sx * Eye()->CosAngle + sy * Eye()->CosAngle + Eye()->HalfWidth;
    screen.Y = ((sx * Eye()->SinAngle + Eye()->HalfHeight) - sy * Eye()->SinAngle) - dz;
    return screen;
}

auto MCMover::DrawQueuedOrders() -> void
{
    // The waypoint markers' shapes: the jump's, the others by the way their path goes; one more is the marker with its line.
    constexpr int32_t JumpMarker = 4;
    constexpr int32_t LineColor = 0xeb;
    constexpr int32_t MarkerDepth = -100000;
    constexpr int32_t LineDepth = -99999;

    // Port fix (Redux HD): a unit of this game's player's by its slot too, as one handed over by a player who left keeps
    // that player's commander (MCMechHandover). Not another player's (B1): pointed at, it showed the host its plans, as the
    // host's copy of a guest's unit has its orders too.
    const bool ours = GetCommanderId() == HomeCommander()->GetId() || NetPlayerId >= 0;
    const std::shared_ptr<MCMechWarrior> pilot = Pilot.lock();

    if (!ours || WaypointMarkerShapes().empty() || Selected == 0 || pilot == nullptr)
    {
        return;
    }

    MCTacticalOrder tacOrder;
    tacOrder.Reset();
    MCVector2D fromScreen = EyeProject(Position);

    for (const MCQueuedTacOrder& queued : pilot->GetTacOrderQueue())
    {
        const MCVector2D toScreen = EyeProject(queued.Point);
        tacOrder.Data[0] = queued.PackedData[0];
        tacOrder.Data[1] = queued.PackedData[1];
        tacOrder.Unpack();
        const bool jumps =
            tacOrder.Code == MCTacticalOrderCode::JumpToPoint || tacOrder.Code == MCTacticalOrderCode::JumpToObject;
        int32_t marker = jumps ? JumpMarker : tacOrder.MoveParams.WayPath.Mode[0] << 1;

        if (DrawOrderLines != 0)
        {
            ElementList().OpenGroup(LineDepth, true);
            ElementList().Add(
                ElementList().Make<MCLineElement>(fromScreen, toScreen, LineColor, std::nullopt, MarkerDepth, -1));
            fromScreen = toScreen;
            marker++;
        }

        const int32_t bounds = VfxShapeBounds(WaypointMarkerShapes(), marker);
        ElementList().OpenGroup(MarkerDepth, true);
        ElementList().Add(ElementList().Make<MCVfxElement>(
            WaypointMarkerShapes(), static_cast<float>((bounds >> 16) / 2) + toScreen.X,
            toScreen.Y - static_cast<float>(bounds >> 1 & 0x7fff), marker, 1, std::nullopt, 1));
    }
}

auto MCMover::EnemyMineSide() const -> int32_t
{
    if (Alignment == MCRenegadesAlignment)
    {
        return RenegadesMineSide;
    }

    return Alignment == -1 ? 1 : -1;
}

auto MCMover::OnEnemyMine(const MCScenarioMap& map) -> bool
{
    const auto mineOf = [this, &map](int32_t side)
    {
        const auto at = ObjPosition.lock();
        return (side == 1 ? map.GetInnerSphereMine(at->TileR, at->TileC, at->CellR, at->CellC)
                          : map.GetClanMine(at->TileR, at->TileC, at->CellR, at->CellC)) != 0;
    };

    if (Alignment != MCRenegadesAlignment)
    {
        return mineOf(EnemyMineSide());
    }

    for (const int32_t side : {-1, 1})
    {
        if (mineOf(side))
        {
            RenegadesMineSide = side;
            return true;
        }
    }

    return false;
}
