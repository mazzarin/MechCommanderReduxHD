#include "stdafx.h"
#include "save/MCSaveFields.h"
#include "object/MCAIControl.h"
#include "object/MCBaseObject.h"
#include "object/MCBattleMech.h"
#include "object/MCBattleMechType.h"
#include "object/MCBigGameObject.h"
#include "object/MCControl.h"
#include "object/MCDynamics.h"
#include "object/MCElemental.h"
#include "object/MCElementalControlData.h"
#include "object/MCElementalDynamics.h"
#include "object/MCGameObject.h"
#include "object/MCGroundVehicle.h"
#include "object/MCGroundVehicleControlData.h"
#include "object/MCGroundVehicleDynamics.h"
#include "object/MCGroundVehicleGameSystem.h"
#include "object/MCJet.h"
#include "object/MCMasterComponent.h"
#include "object/MCMechControlData.h"
#include "object/MCMechDynamics.h"
#include "object/MCMechGameSystem.h"
#include "object/MCMover.h"
#include "object/MCMoverParts.h"
#include "object/MCObjectSystem.h"
#include "object/MCPlayerControl.h"
#include "object/MCSalvageItem.h"
#include "object/MCSmoke.h"
#include "object/MCWeaponShotInfo.h"
#include "save/MCSaveFieldsParts.h"

// The units' fields: what a mover is, carries and how it is driven.

namespace
{
    /// <summary>The jet of a jump under way.</summary>
    std::shared_ptr<MCGameObject> MakeJet(MCBattleMech& mech)
    {
        std::shared_ptr<MCGameObject> jet = CreateObject(static_cast<int32_t>(MechJumpJetType));
        static_cast<MCJet&>(*jet).SetOwner(mech);
        return jet;
    }
}

auto MCSaveFields::Fields(MCSaveArchive& a, MCBaseObject& o) -> void
{
    a.Class("MCBaseObject");
    MC_REBUILT(ObjectClass, "its type gives it as it is made");
    MC_SAVED(IdNumber);
    MC_REBUILT(PartId, "its key, set as it is made or found");
    MC_NOT_NEEDED(_Removed, "an object taken out of the battle is not saved");
    MC_REBUILT(_List, "the lists are filled in their saved order");
}

auto MCSaveFields::Fields(MCSaveArchive& a, MCGameObject& o) -> void
{
    Fields(a, static_cast<MCBaseObject&>(o));
    a.Class("MCGameObject");
    MC_REBUILT(ObjType, "its type gives it as it is made");
    MC_SAVED(Position);
    MC_SAVED(CollisionsOn);
    MC_SAVED(Selected);
    MC_SAVED_WITHIN(Status, 0, MCSaveLimits::MostStatus);
    MC_SAVED(Alignment);
}

auto MCSaveFields::Fields(MCSaveArchive& a, MCBigGameObject& o) -> void
{
    Fields(a, static_cast<MCGameObject&>(o));
    a.Class("MCBigGameObject");
    MC_SAVED(Tonnage);
    MC_REBUILT(ObjPosition, "the object map is filled in its saved order");
    MC_SAVED(Team);
    MC_SAVED(PotentialContact);
    MC_SAVED(Damage);
    MC_SAVED(CollisionFreeFrom);
    MC_SAVED(CollisionFreeTime);
    MC_NOT_NEEDED(ScreenPos, "where it was last drawn");
    MC_SAVED(Flags);
    MC_NOT_NEEDED(WindowsVisible, "the turn it was last drawn");
    MC_SAVED(ExplRadius);
    MC_SAVED(ExplDamage);
    MC_SAVED(Salvage);
    MC_SAVED(MaxCV);
    MC_SAVED(CurCV);
    MC_SAVED(BlipFrame);
    MC_SAVED(BlipTime);
    MC_SAVED(NumAttackers);
}

auto MCSaveFields::Fields(MCSaveArchive& a, MCMover& o) -> void
{
    Fields(a, static_cast<MCBigGameObject&>(o));
    a.Class("MCMover");
    MC_SAVED(TerrainNormal);
    MC_SAVED(Velocity);
    MC_SAVED(Frame);
    MC_NOT_NEEDED(DebugStatus, "a debugging line");
    MC_REBUILT(IconName, "the mission's own load reads it");
    MC_SAVED_WITHIN(Chassis, 0, std::ssize(TileThrottleMultiplier) - 1);
    MC_SAVED(EndoSteel);
    MC_SAVED(TonnageClass);
    MC_SAVED(InternalStructureTonnage);
    MC_SAVED(DamageRateTally);
    MC_SAVED(DamageRateCheckTime);
    MC_SAVED(TotalDamageTaken);
    MC_SAVED_AS_LONG(Body);
    MC_SAVED(ArmorType);
    MC_SAVED(ArmorTonnage);
    MC_SAVED_AS_LONG(Armor);
    MC_SAVED_AS_LONG(Inventory);
    MC_SAVED(NumOther);
    MC_SAVED(NumWeapons);
    MC_SAVED(NumAmmos);
    MC_SAVED_AS_LONG(AmmoTypeTotal);
    MC_SAVED(Pilot);
    MC_SAVED(SensorSystem);
    MC_REBUILT(JammerTracker, "its team's trackers are made again, and give it its own");
    MC_REBUILT(EcmTracker, "its team's trackers are made again, and give it its own");
    MC_SAVED(Cockpit);
    MC_SAVED(Engine);
    MC_SAVED(LifeSupport);
    MC_SAVED(Sensor);
    MC_SAVED(Ecm);
    MC_SAVED(Probe);
    MC_SAVED(Jammer);
    MC_SAVED(MaxMinRange);
    MC_SAVED(LongestRangeWeapon);
    MC_SAVED(ShortestRangeWeapon);
    MC_SAVED(MaxWeaponEffectiveness);
    MC_SAVED(WeaponEffectiveness);
    MC_SAVED(OptimalRange);
    MC_SAVED_WITHIN(NumAntiMissileSystems, 0, MCMover::MaxAntiMissileSystems);
    MC_SAVED(AntiMissileSystem);
    MC_SAVED(EngineTonnage);
    MC_SAVED(EngineRating);
    MC_SAVED(EngineBlowTime);
    MC_SAVED(MaxRunSpeed);
    MC_SAVED(ShutDownThisFrame);
    MC_SAVED(StartUpThisFrame);
    MC_SAVED(DisableThisFrame);
    MC_SAVED(Group);
    MC_SAVED(RenegadesMineSide);
    MC_SAVED(SelectionIndex);
    MC_SAVED(CommanderId);
    MC_SAVED(PilotCheckModifier);
    MC_SAVED(PilotingCheckPending);
    MC_SAVED(LastWeaponEffectivenessCalc);
    MC_SAVED(LastOptimalRangeCalc);
    MC_SAVED(Challenger);
    MCSaveParts::Appearance(a, "Appearance", MCOptionalOf<MCAppearance>(o.Appearance.get()));
    MCSaveParts::Control(a, "Control", MCOptionalOf<MCControl>(o.Control.get()));
    MCSaveParts::Dynamics(a, "Dynamics", MCOptionalOf<MCDynamics>(o.Dynamics.get()));
    MC_SAVED(NetOwnerID);
    MC_REBUILT(NetName, "the mission's own load reads it");
    MC_SAVED(NetPlayerId);
    MC_SAVED(NetRosterIndex);
    MC_NOT_NEEDED(StatusChunk, "a match alone sends it");
    MC_NOT_NEEDED(NewMoveChunk, "a match alone takes one");
    MC_NOT_NEEDED(MoveChunk, "a match alone sends it");
    MC_NOT_NEEDED(NumWeaponFireChunks, "a match alone sends it");
    MC_NOT_NEEDED(WeaponFireChunks, "a match alone sends it");
    MC_NOT_NEEDED(NumCriticalHitChunks, "a match alone sends it");
    MC_NOT_NEEDED(CriticalHitChunks, "a match alone sends it");
    MC_NOT_NEEDED(NumRadioChunks, "a match alone sends it");
    MC_NOT_NEEDED(RadioChunks, "a match alone sends it");
    MC_SAVED(EjectOrderGiven);
    MC_SAVED(DeathTimer);
    MC_SAVED(DeathExplosionDone);
    MC_SAVED(Withdrawing);
    MC_NOT_NEEDED(DrawnLast, "whether the last frame drew it");
    MC_NOT_NEEDED(LeavingTime, "a unit that withdrew is gone from a save's battle");
    MC_NOT_NEEDED(LeavingPicture, "a unit that withdrew is gone from a save's battle");
    MC_SAVED(LastValidPosition);
    MC_SAVED(PivotDirection);
    MC_SAVED(LastHustleTime);
    MC_SAVED(AmmoTruck);
    MC_SAVED(DistanceSinceMarkSeen);
    MC_SAVED(LightsOn);
    MC_SAVED(LitMarkedAt);
    MC_SAVED(RefitBuddy);
    MC_SAVED(CrashAvoidSelf);
    MC_SAVED(CrashAvoidPath);
    MC_SAVED_WITHIN(PathLockLevel, 0, MCSaveLimits::MostPathLock);
    MC_SAVED(PathLockRange);
    MC_SAVED(CrashYieldTime);
    MC_SAVED(PathRangeLocks);
    MC_SAVED_WITHIN(OverlayWeightClass, 0, NumMoveLevels - 1);
    MC_SAVED(DeselectTime);
    MC_SAVED(StationaryTime);
    MC_SAVED(StationaryTarget);
    MC_SAVED(SalvageRoll);
    MC_SAVED(Disabler);
    MC_SAVED(DrawOrderLines);
}

auto MCSaveFields::Fields(MCSaveArchive& a, MCBattleMech& o) -> void
{
    Fields(a, static_cast<MCMover&>(o));
    a.Class("MCBattleMech");
    MC_SAVED_WITHIN(MechClass, 0, std::ssize(RankVersusChassisCombatModifier[0]) - 1);
    MC_SAVED(ChassisBR);
    MC_SAVED(LegStatus);
    MC_SAVED(TorsoStatus);
    MC_SAVED(LeftArmActuator);
    MC_SAVED(RightArmActuator);
    MC_SAVED(LeftLegActuator);
    MC_SAVED(RightLegActuator);
    MC_SAVED(Gyro);
    MC_SAVED(NumJumpJets);
    MC_SAVED(JumpTime);
    MC_SAVED(InJump);
    MC_SAVED(JumpGoal);
    MC_SAVED(CenterTorsoInjuredTime);
    MC_SAVED(HitFromBehindThisFrame);
    MC_SAVED(HitFromFrontThisFrame);
    MC_SAVED(LeftArmBlownThisFrame);
    MC_SAVED(RightArmBlownThisFrame);
    MC_SAVED(RightArmBlow);
    MC_SAVED(LeftArmBlow);
    MC_SAVED(SecondStepPrinted);
    MC_SAVED(FirstStepPrinted);
    MC_SAVED(TorsoRotation);
    MC_SAVED(RightArmRotation);
    MC_SAVED(LeftArmRotation);
    MC_SAVED(LyingDead);
    MC_SAVED(WreckDone);
    MCSaveParts::MadeAgain(a, "Smoke", o.Smoke, [] { return CreateObjectAs<MCSmoke>(MCSaveParts::SmokeType); });
    MC_SAVED(SmokeHotSpot);
    MC_SAVED(SmokeTime);
    MCSaveParts::MadeAgain(a, "JumpFX", o.JumpFX, [&o] { return MakeJet(o); });
    MC_SAVED(MaxTargetDamage);
    MC_REBUILT(IfaceName, "the mission's own load reads it");
    MC_SAVED(PilotId);
    MC_SAVED(Captureable);
    MC_SAVED(NotMineYet);
    MC_SAVED(SteppedOnMine);
    MC_SAVED(DescIndex);
    MC_SAVED(NameIndex);
    MC_SAVED(NameVariant);
    MC_SAVED(ChunkShowedMoveEnd);
    MC_SAVED(StopStep);
    MC_SAVED(ClaimedCell);
    MC_SAVED(EndStopStep);
    MC_SAVED(Following);
    MC_SAVED(HeldToWalk);
}

auto MCSaveFields::Fields(MCSaveArchive& a, MCGroundVehicle& o) -> void
{
    Fields(a, static_cast<MCMover&>(o));
    a.Class("MCGroundVehicle");
    MC_SAVED(MovementEnabled);
    MC_SAVED(TurretEnabled);
    MC_SAVED(TurretRotation);
    MC_SAVED(WeaponsDeployed);
    MC_SAVED(GvAppearance);
    MCSaveParts::MadeAgain(a, "Smoke", o.Smoke, [] { return CreateObjectAs<MCSmoke>(MCSaveParts::SmokeType); });
    MC_SAVED(Captureable);
    MC_SAVED(Refitter);
    MC_SAVED(Refitting);
    MC_SAVED(MineSweeper);
    MC_SAVED(SweepTime);
    MC_SAVED(MineLayer);
    MC_SAVED(MinesToLay);
    MC_SAVED(CellColToMine);
    MC_SAVED(CellRowToMine);
    MC_SAVED(ElementalCarrier);
    MC_SAVED(Elementals);
    MC_SAVED(Passengers);
    MC_SAVED(Seats);
    MC_REBUILT(CrewName, "the mission's own load reads it");
    MC_SAVED(NotMineYet);
    MC_SAVED(VehiclePilot);
    MC_SAVED(MineCellHandled);
    MC_SAVED(BattleRating);
    MC_SAVED(DescIndex);
    MC_SAVED(NameIndex);
    MC_SAVED(MineLayTime);
}

auto MCSaveFields::Fields(MCSaveArchive& a, MCElemental& o) -> void
{
    Fields(a, static_cast<MCMover&>(o));
    a.Class("MCElemental");
    MC_SAVED(JumpRange);
    MC_SAVED(JumpTime);
    MC_SAVED(InJump);
    MC_SAVED(JumpGoal);
    MC_SAVED(MaxHealth);
    MC_SAVED(CurHealth);
    MC_SAVED(ElementalCanJump);
    MC_SAVED(Removed);
    MC_SAVED(Transport);
}

auto MCSaveFields::Fields(MCSaveArchive& a, MCBodyLocation& o) -> void
{
    a.Class("MCBodyLocation");
    MC_SAVED(HasCase);
    MC_SAVED(TotalSpaces);
    MC_SAVED(CriticalSpaces);
    MC_SAVED(CurInternalStructure);
    MC_SAVED(HotSpotNumber);
    MC_SAVED(MaxInternalStructure);
    MC_SAVED(DamageState);
}

auto MCSaveFields::Fields(MCSaveArchive& a, MCCriticalSpace& o) -> void
{
    a.Class("MCCriticalSpace");
    MC_SAVED(InventoryID);
    MC_SAVED(Hit);
}

auto MCSaveFields::Fields(MCSaveArchive& a, MCArmorLocation& o) -> void
{
    a.Class("MCArmorLocation");
    MC_SAVED(CurArmor);
    MC_SAVED(MaxArmor);
}

auto MCSaveFields::Fields(MCSaveArchive& a, MCInventoryItem& o) -> void
{
    a.Class("MCInventoryItem");
    MC_SAVED_WITHIN(MasterID, 0, std::ssize(MasterComponentList) - 1);
    MC_SAVED(Health);
    MC_SAVED(Disabled);
    MC_SAVED(FacesForward);
    MC_SAVED(StartAmount);
    MC_SAVED(Amount);
    MC_SAVED(AmmoIndex);
    MC_SAVED(ReadyTime);
    MC_SAVED(BodyLocation);
    MC_SAVED(Effectiveness);
    MC_SAVED(RangeRatings);
}

auto MCSaveFields::Fields(MCSaveArchive& a, MCAmmoTally& o) -> void
{
    a.Class("MCAmmoTally");
    MC_SAVED(MasterId);
    MC_SAVED(CurAmount);
    MC_SAVED(StartAmount);
}

auto MCSaveFields::Fields(MCSaveArchive& a, MCPathRangeLock& o) -> void
{
    a.Class("MCPathRangeLock");
    MC_SAVED_WITHIN(TileR, 0, GameMap().Height - 1);
    MC_SAVED_WITHIN(TileC, 0, GameMap().Width - 1);
    MC_SAVED_WITHIN(CellR, 0, MapCellDim - 1);
    MC_SAVED_WITHIN(CellC, 0, MapCellDim - 1);
}

auto MCSaveFields::Fields(MCSaveArchive& a, MCControl& o) -> void
{
    a.Class("MCControl");
    MC_REBUILT(Me, "its owner sets it as it is made");
    MCSaveParts::ControlData(a, "ControlData", MCOptionalOf<MCControlData>(o.ControlData.get()));
}

auto MCSaveFields::Fields(MCSaveArchive& a, MCMechAIControl& o) -> void
{
    Fields(a, static_cast<MCControl&>(o));
    a.Class("MCMechAIControl");
    MC_SAVED(Pilot);
    MC_EXPECT("Pilot", !o.Pilot.expired());
    MC_REBUILT(DynamicsType, "its type gives it as it is made");
}

auto MCSaveFields::Fields(MCSaveArchive& a, MCGroundVehicleAIControl& o) -> void
{
    Fields(a, static_cast<MCControl&>(o));
    a.Class("MCGroundVehicleAIControl");
    MC_SAVED(Pilot);
    MC_EXPECT("Pilot", !o.Pilot.expired());
    MC_REBUILT(DynamicsType, "its type gives it as it is made");
}

auto MCSaveFields::Fields(MCSaveArchive& a, MCElementalAIControl& o) -> void
{
    Fields(a, static_cast<MCControl&>(o));
    a.Class("MCElementalAIControl");
    MC_SAVED(Pilot);
    MC_EXPECT("Pilot", !o.Pilot.expired());
    MC_REBUILT(DynamicsType, "its type gives it as it is made");
}

auto MCSaveFields::Fields(MCSaveArchive& a, MCPlayerControl& o) -> void
{
    Fields(a, static_cast<MCControl&>(o));
    a.Class("MCPlayerControl");
}

auto MCSaveFields::Fields(MCSaveArchive& a, MCControlData&) -> void
{
    a.Class("MCControlData");
}

auto MCSaveFields::Fields(MCSaveArchive& a, MCMechControlData& o) -> void
{
    Fields(a, static_cast<MCControlData&>(o));
    a.Class("MCMechControlData");
    MC_SAVED(ButtonState);
    MC_SAVED(TorsoRotate);
    MC_SAVED(Throttle);
    MC_SAVED(Rotate);
    MC_SAVED(RightArmRotate);
    MC_SAVED(LeftArmRotate);
    MC_SAVED(GestureGoal);
    MC_SAVED(BlowLeftArm);
    MC_SAVED(BlowRightArm);
    MC_SAVED(Pivot);
}

auto MCSaveFields::Fields(MCSaveArchive& a, MCGroundVehicleControlData& o) -> void
{
    Fields(a, static_cast<MCControlData&>(o));
    a.Class("MCGroundVehicleControlData");
    MC_SAVED(ButtonState);
    MC_SAVED(TurretRotate);
    MC_SAVED(Throttle);
    MC_SAVED(Rotate);
    MC_SAVED(Pivot);
    MC_SAVED(Walk);
}

auto MCSaveFields::Fields(MCSaveArchive& a, MCElementalControlData& o) -> void
{
    Fields(a, static_cast<MCControlData&>(o));
    a.Class("MCElementalControlData");
    MC_SAVED(Jump);
    MC_SAVED(JumpDistance);
    MC_SAVED(Throttle);
    MC_SAVED(Rotate);
}

auto MCSaveFields::Fields(MCSaveArchive& a, MCDynamics& o) -> void
{
    a.Class("MCDynamics");
    MC_REBUILT(Type, "its type gives it as it is made");
    MC_REBUILT(Me, "its owner sets it as it is made");
}

auto MCSaveFields::Fields(MCSaveArchive& a, MCMechDynamics& o) -> void
{
    Fields(a, static_cast<MCDynamics&>(o));
    a.Class("MCMechDynamics");
}

auto MCSaveFields::Fields(MCSaveArchive& a, MCGroundVehicleDynamics& o) -> void
{
    Fields(a, static_cast<MCDynamics&>(o));
    a.Class("MCGroundVehicleDynamics");
    MC_SAVED(Accel);
    MC_SAVED(Velocity);
}

auto MCSaveFields::Fields(MCSaveArchive& a, MCElementalDynamics& o) -> void
{
    Fields(a, static_cast<MCDynamics&>(o));
    a.Class("MCElementalDynamics");
    MC_SAVED(Accel);
    MC_SAVED(Velocity);
}

auto MCSaveFields::Fields(MCSaveArchive& a, MCSalvageItem& o) -> void
{
    a.Class("MCSalvageItem");
    MC_SAVED(ItemId);
    MC_SAVED(NumItems);
}

auto MCSaveFields::Fields(MCSaveArchive& a, MCWeaponShotInfo& o) -> void
{
    a.Class("MCWeaponShotInfo");
    MC_SAVED(Attacker);
    MC_SAVED(MasterId);
    // (Below zero: no weapon, but what else did it, ammunition or a fall.)
    MC_EXPECT("MasterId", o.MasterId < std::ssize(MasterComponentList));
    MC_SAVED(Damage);
    MC_SAVED_WITHIN(HitLocation, -1, MCSaveLimits::MostHitLocation);
    MC_SAVED(EntryAngle);
}

auto MCSaveParts::Control(MCSaveArchive& a, std::string_view name, MCOptionalRef<MCControl> control) -> void
{
    OwnedPart<MCMechAIControl, MCGroundVehicleAIControl, MCElementalAIControl, MCPlayerControl, MCControl>(a, name,
                                                                                                           control);
}

auto MCSaveParts::ControlData(MCSaveArchive& a, std::string_view name, MCOptionalRef<MCControlData> data) -> void
{
    OwnedPart<MCMechControlData, MCGroundVehicleControlData, MCElementalControlData>(a, name, data);
}

auto MCSaveParts::Dynamics(MCSaveArchive& a, std::string_view name, MCOptionalRef<MCDynamics> dynamics) -> void
{
    OwnedPart<MCMechDynamics, MCGroundVehicleDynamics, MCElementalDynamics, MCDynamics>(a, name, dynamics);
}
