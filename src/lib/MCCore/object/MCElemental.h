#pragma once

#include "object/MCMover.h"
#include "object/MCPilotOrders.h"

class MCFitIniFile;

/// <summary>
/// An elemental squad or a marine: infantry that walks, jumps (elementals only), rides in carriers, and is removed
/// from the interface when its health runs out.
/// </summary>
/// <remarks>Original source: <c>object\elemntl.cpp</c>, <c>object\elemntl.h</c>. Its movement is in
/// <c>MCElementalMovement.cpp</c>, its weapons and damage in <c>MCElementalCombat.cpp</c>.</remarks>
class MCElemental : public MCMover
{
public:
    /// <summary>Class ELEMENTAL; health 11 of 11; no jump; not in transport.</summary>
    MCElemental();
    ~MCElemental() override;

    /// <summary>Copies the type's data, makes the dynamics and the ElementalActor appearance.</summary>
    int32_t Init(std::shared_ptr<MCObjectType> objType) override;
    using MCMover::Init;
    /// <summary>
    /// Moves it (the actor in a jump, the dynamics otherwise), marks what it sees; a dead one blows up after its timer,
    /// a marine none of the player's units is near is removed.
    /// </summary>
    int32_t Update() override;
    /// <summary>Whether a unit of the player's side (not a marine) that can still fight is near enough to see it.</summary>
    bool PlayersNear();
    /// <summary>
    /// Draws it when seen (a sensor blip when only sensed), and the move path in the terrain-grid debug view.
    /// </summary>
    void Render() override;
    /// <summary>The elemental's position.</summary>
    MCVector3D GetPositionFromHS(uint32_t hotSpot) override;
    /// <summary>
    /// Reads the profile ("ElementalProfile"): name, tonnage, health, icon, engine, jump range and the inventory.
    /// </summary>
    int32_t LoadProfile(MCFitIniFile& elementalFile) override;
    /// <summary>Projects it to the screen; whether its appearance is on it.</summary>
    int OnScreen() override;
    /// <summary>Always 0 (a squad has one location).</summary>
    int32_t CalcHitLocation(std::optional<MCVector3D> attackerPosition, int32_t weaponIndex, int32_t attackSource,
                            int32_t attackType) override;
    /// <summary>Takes the damage off the health; at 0 the elemental is incapacitated (a marine is removed).</summary>
    int32_t HandleWeaponHit(MCWeaponShotInfo& shotInfo, int addMultiplayChunk) override;
    /// <summary>Replaces the control (1 player, 2 AI, 3 keeps it) and gives it ElementalControlData.</summary>
    int32_t SetControl(uint32_t controlType, uint32_t controlData, int32_t controlParam) override;
    /// <summary>Port-only (Redux HD): its pilot is never told, as it's updated no more once gone.</summary>
    bool HasWithdrawn() const override { return Withdrawing && Removed; }
    /// <summary>Whether it rides in a carrier.</summary>
    int InTransport() override { return LockObject(Transport) != nullptr; }
    /// <summary>A marine is an elemental that can't jump.</summary>
    int IsMarine() override { return CanJump() == 0; }
    /// <summary>Mover's, plus jump range, a zero word, max and current health.</summary>
    int32_t GetVitalInfo(std::span<uint8_t> vitalInfo) override;
    /// <summary>Not while jumping.</summary>
    int CanFireWeapons() override { return IsJumping() == 0; }
    /// <summary>Does nothing: infantry doesn't lock path cells.</summary>
    void UpdatePathLock(int set) override {}
    /// <summary>The frame's movement: jumps, pivots, then follows the move path (an idle marine wanders).</summary>
    void UpdateMovement() override;
    /// <summary>
    /// The combat value: weapons scaled by speed, plus health, tonnage, speed class and the other equipment.
    /// </summary>
    int32_t CalcCV(int calcMax) override;
    /// <summary>Always 0.</summary>
    int32_t GetBodyState() override;
    /// <summary>Mover's, for weapons; -1000 for any other item.</summary>
    float CalcAttackChance(std::shared_ptr<MCGameObject> target, int32_t aimLocation, float targetTime,
                           int32_t weaponIndex, float modifiers, int32_t& range,
                           std::optional<MCVector3D> targetPoint) override;
    /// <summary>Always 0.</summary>
    int HitInventoryItem(int32_t itemIndex, int setupOnly) override;
    /// <summary>
    /// Fires a weapon at the target: the hit roll, missile volleys through anti-missile fire, the effect; a miss lands
    /// nearby.
    /// </summary>
    int32_t FireWeapon(std::shared_ptr<MCGameObject> target, float targetTime, int32_t weaponIndex, int32_t attackType,
                       int32_t aimLocation, std::optional<MCVector3D> targetPoint) override;
    /// <summary>Whether it has a jump range.</summary>
    int CanJump() override { return JumpRange > 0.0; }
    /// <summary>The jump range (one vertex), 32 offsets at cost 20; 0 for a marine.</summary>
    using MCMover::GetJumpRange;
    float GetJumpRange(int32_t& numOffsets, int32_t& jumpCost) override;
    /// <summary>Whether a jump is under way; copies its goal to <paramref name="jumpGoal"/> when given.</summary>
    using MCMover::IsJumping;
    int IsJumping(MCVector3D& jumpGoal) override;
    /// <summary>
    /// Port-only (Redux HD; the workspace's SPEC-coop.md, "Who decides what"): a co-op guest's Elemental replays the
    /// host's shot: its effect from the Elemental (a hit at <paramref name="target"/>, a miss at
    /// <paramref name="targetPoint"/>), its ammunition and recycle, and the target's anti-missile shots. The damage comes
    /// in the host's hits.
    /// </summary>
    int32_t HandleWeaponFire(int32_t weaponIndex, std::shared_ptr<MCGameObject> target,
                             std::optional<MCVector3D> targetPoint, int hit, float entryAngle, int32_t numMissiles,
                             int32_t missilesPastAMS, int32_t antiMissileShots, int32_t hitLocation) override;
    /// <summary>
    /// Port-only (Redux HD; the workspace's SPEC-coop.md): in co-op, its target, or the cell its jump lands on while it
    /// jumps (<see cref="MCStatusChunk::JumpOrder"/>), and whether it rides in its carrier (body state
    /// <see cref="InCarrierBodyState"/>); nothing outside co-op, as 1998's.
    /// </summary>
    int32_t BuildStatusChunk() override;
    /// <summary>
    /// Port-only (Redux HD): a co-op guest's: the host's target, its jump (<see cref="NetUpdateMovement"/> makes it), and
    /// out of its carrier when the host's is.
    /// </summary>
    int32_t HandleStatusChunk(int32_t updateAge, uint32_t chunk) override;
    /// <summary>
    /// Port-only (Redux HD): in co-op, its path's next steps up to a jump (MCMoveChunk::Build), or the jump's landing
    /// while it jumps; nothing outside co-op, as 1998's.
    /// </summary>
    int32_t BuildMoveChunk() override;
    /// <summary>Port-only (Redux HD): a co-op guest's: the host's steps, as a vehicle's (MCMover::FollowMoveChunk).</summary>
    int32_t HandleMoveChunk(uint32_t chunk) override;

    /// <summary>
    /// Drives a jump under way: sets it up, turns toward the landing, and on landing goes back on the path.
    /// </summary>
    int UpdateJump();
    /// <summary>Pivots in place (forward, reverse or toward the target) before moving; nonzero while turning.</summary>
    int PivotTo();
    /// <summary>Back to moving forward, unless pivoting toward a target (or forward) with no path.</summary>
    void UpdateMoveStateGoal();
    /// <summary>Follows the move path: the next step, a jump step, or the turn and throttle toward it.</summary>
    int UpdateMovePath(char& newRotate, char& newThrottleSetting, float& newRotatePerSec, int32_t& newGestureStateGoal,
                       MCMoveState& newMoveState, int32_t& minThrottle, int32_t& maxThrottle);
    /// <summary>At the path's end: on to the next way point, or done moving.</summary>
    void SetNextMovePath(char& newThrottleSetting, int32_t& newGestureStateGoal);
    /// <summary>
    /// Applies the frame's requests to the control data, setting up jumps for jump steps and jump orders.
    /// </summary>
    void SetControlSettings(char& newRotate, char& newThrottleSetting, float& newRotatePerSec,
                            int32_t& newGestureStateGoal, int32_t& minThrottle, int32_t& maxThrottle);
    /// <summary>A marine's death: it is taken off the interface at once, leaving no wreck.</summary>
    /// <param name="deathTime">The death timer to set (0.8 when it goes quietly, 0 when shot).</param>
    void RemoveMarine(float deathTime);
    /// <summary>
    /// Its health run out: its pilot told, a marine taken off the interface, an Elemental destroyed (its type's
    /// destruction).
    /// </summary>
    void Incapacitate();
    /// <summary>
    /// Port-only (Redux HD; the workspace's SPEC-coop.md): a co-op guest's Elemental's movement: the host's jump from where
    /// it is (its status chunk's), then the move chunks' steps, standing at their end till the next.
    /// </summary>
    void NetUpdateMovement();
    /// <summary>
    /// The frame's movement, <see cref="UpdateMovement"/>'s on its own paths or, with <paramref name="hostsChunks"/>,
    /// <see cref="NetUpdateMovement"/>'s on the host's.
    /// </summary>
    void MoveAlong(bool hostsChunks);
    /// <summary>Port-only (Redux HD): a co-op guest's: starts the host's jump (its status chunk's) from where it is.</summary>
    void StartHostsJump();
    /// <summary>
    /// Port-only (Redux HD; the workspace's SPEC-coop.md): out of its carrier, set down at <paramref name="place"/>, as
    /// the carrier's deploy order sets it down on the host's game.
    /// </summary>
    void LeaveCarrier(MCVector3D place);
    /// <summary>Port-only (Redux HD): withdrawn as the host's has, taken off as its own withdrawal takes it.</summary>
    void WithdrawAsHost() override;

    /// <summary>
    /// Port-only (Redux HD): the body state a co-op host's status chunk gives an Elemental riding in its carrier
    /// (Elementals have none of their own: 0).
    /// </summary>
    static constexpr uint32_t InCarrierBodyState = 1;

    /// <summary>Profile "JumpRange"; 0 for marines.</summary>
    float JumpRange = 0.0f;
    /// <summary>-100 to start with.</summary>
    float JumpTime = -100.0f;
    /// <summary>Set while jumping.</summary>
    bool InJump = false;
    /// <summary>Where the jump lands.</summary>
    MCVector3D JumpGoal;
    /// <summary>The type's "MaxHealth" (11 to start with).</summary>
    int32_t MaxHealth = 11;
    /// <summary>Profile "CurHealth" (11 to start with); the damage comes off it.</summary>
    int32_t CurHealth = 11;
    /// <summary>The type's "CanJump": an elemental rather than a marine. A marine is taken off the map when it
    /// dies.</summary>
    bool ElementalCanJump = true;
    /// <summary>Set once the dead elemental has been taken off the interface; update then does nothing more.
    /// </summary>
    bool Removed = false;
    /// <summary>The carrier it rides in (set by the scenario and the deploy orders).</summary>
    std::weak_ptr<MCGameObject> Transport;
};
