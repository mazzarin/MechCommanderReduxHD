#include "stdafx.h"
#include "save/MCSaveFields.h"
#include "object/MCArtillery.h"
#include "object/MCBattleMech.h"
#include "object/MCGroundVehicle.h"
#include "object/MCElemental.h"
#include "object/MCBuilding.h"
#include "object/MCBullet.h"
#include "object/MCCameraDrone.h"
#include "object/MCExplosion.h"
#include "object/MCFire.h"
#include "object/MCGate.h"
#include "object/MCLaser.h"
#include "object/MCMiscTerrainObject.h"
#include "object/MCObjectSystem.h"
#include "object/MCProjectileLaser.h"
#include "object/MCSmoke.h"
#include "object/MCTerrainObject.h"
#include "object/MCTrain.h"
#include "object/MCTrainCar.h"
#include "object/MCTree.h"
#include "object/MCTreeBuilding.h"
#include "object/MCTurret.h"
#include "save/MCSaveFieldsParts.h"
#include "sprite/MCArmAppearance.h"
#include "sprite/MCGVAppearance.h"
#include "sprite/MCPUAppearance.h"
#include "sprite/MCVfxAppearance.h"
#include "sprite/MCVfxBuildingAppearance.h"

// The structures', trains' and shots' fields.

auto MCSaveFields::Fields(MCSaveArchive& a, MCBuilding& o) -> void
{
    Fields(a, static_cast<MCBigGameObject&>(o));
    a.Class("MCBuilding");
    MC_SAVED(JustCreated);
    MCSaveParts::Appearance(a, "Appearance", MCOptionalOf<MCAppearance>(o.Appearance.get()));
    MC_SAVED(PixelOffsetX);
    MC_SAVED(PixelOffsetY);
    MC_SAVED_WITHIN(VertexNumber, 0, MCSaveLimits::VerticesInABlock() - 1);
    MC_SAVED_WITHIN(BlockNumber, 0, MCTerrain::TotalBlocks - 1);
    MC_SAVED(CellColumn);
    MC_SAVED(CellRow);
    MC_SAVED(VertexWorldX);
    MC_SAVED(VertexWorldY);
    MC_SAVED(CellElevation);
    MC_SAVED(Burning);
    MC_SAVED(FireObject);
    MC_SAVED(BurnTime);
    MC_SAVED(TileNum);
    MC_NOT_NEEDED(SoundHandle, "sounds start again");
    MC_SAVED(SensorSystem);
    MC_SAVED(Captureable);
    MC_SAVED(CommanderId);
    // Its type gives it as it is made, and a mission's script may change it (setbuildingname).
    MC_SAVED(Name);
    MC_SAVED(PrisonSlots);
}

auto MCSaveFields::Fields(MCSaveArchive& a, MCTreeBuilding& o) -> void
{
    Fields(a, static_cast<MCBigGameObject&>(o));
    a.Class("MCTreeBuilding");
    MC_SAVED(JustCreated);
    MCSaveParts::Appearance(a, "Appearance", MCOptionalOf<MCAppearance>(o.Appearance.get()));
    MC_SAVED(PixelOffsetX);
    MC_SAVED(PixelOffsetY);
    MC_SAVED_WITHIN(VertexNumber, 0, MCSaveLimits::VerticesInABlock() - 1);
    MC_SAVED_WITHIN(BlockNumber, 0, MCTerrain::TotalBlocks - 1);
    MC_SAVED(CellColumn);
    MC_SAVED(CellRow);
    MC_SAVED(VertexWorldX);
    MC_SAVED(VertexWorldY);
    MC_SAVED(CellElevation);
    MC_SAVED(Burning);
    MC_SAVED(FireObject);
    MC_SAVED(BurnTime);
    MC_SAVED(TypeTeam);
    MC_SAVED(Collapsing);
    MC_SAVED(Collapsed);
    MC_SAVED(HitOnce);
    MC_SAVED(Frame);
    MC_NOT_NEEDED(SoundHandle, "sounds start again");
    MC_SAVED(SensorSystem);
    MC_SAVED(Captureable);
    MC_SAVED(CommanderId);
    // Its type gives it as it is made, and a mission's script may change it (setbuildingname).
    MC_SAVED(Name);
    MC_SAVED(PrisonSlots);
    MC_SAVED(CanRefit);
    MC_SAVED(MechBay);
    MC_SAVED(RefitBuddy);
}

auto MCSaveFields::Fields(MCSaveArchive& a, MCTree& o) -> void
{
    Fields(a, static_cast<MCBigGameObject&>(o));
    a.Class("MCTree");
    MC_SAVED(JustCreated);
    MCSaveParts::Appearance(a, "Appearance", MCOptionalOf<MCAppearance>(o.Appearance.get()));
    MC_SAVED(PixelOffsetX);
    MC_SAVED(PixelOffsetY);
    MC_SAVED_WITHIN(VertexNumber, 0, MCSaveLimits::VerticesInABlock() - 1);
    MC_SAVED_WITHIN(BlockNumber, 0, MCTerrain::TotalBlocks - 1);
    MC_SAVED(TileCol);
    MC_SAVED(TileRow);
    MC_SAVED(TileWorldX);
    MC_SAVED(TileWorldY);
    MC_SAVED(TileElevation);
    MC_SAVED(FireStarted);
    MC_SAVED(FireObject);
    MC_SAVED(Falling);
    MC_SAVED(Fallen);
    MC_SAVED(Burnt);
    MC_SAVED(TreeFrame);
}

auto MCSaveFields::Fields(MCSaveArchive& a, MCMiscTerrainObject& o) -> void
{
    Fields(a, static_cast<MCGameObject&>(o));
    a.Class("MCMiscTerrainObject");
    MC_SAVED(JustCreated);
    MC_SAVED_WITHIN(VertexNumber, 0, MCSaveLimits::VerticesInABlock() - 1);
    MC_SAVED_WITHIN(BlockNumber, 0, MCTerrain::TotalBlocks - 1);
    const bool shown = o.OverlayDestroyed;
    MC_SAVED(OverlayDestroyed);
    MC_SAVED(Damage);
    MC_SAVED(Kind);

    // The ground shows it broken once more: the map's own has it whole.
    if (a.Reading() && !a.Error() && o.OverlayDestroyed && !shown)
    {
        o.ShowDestroyedOverlay();
        MCTerrain::ForceRedraw = true;
    }

    MC_SAVED(FireObject);
    MC_SAVED(Destroyed);
}

auto MCSaveFields::Fields(MCSaveArchive& a, MCTerrainObject& o) -> void
{
    Fields(a, static_cast<MCBigGameObject&>(o));
    a.Class("MCTerrainObject");
    MC_SAVED(JustCreated);
    MCSaveParts::Appearance(a, "Appearance", MCOptionalOf<MCAppearance>(o.Appearance.get()));
    MC_SAVED(PixelOffsetX);
    MC_SAVED(PixelOffsetY);
    MC_SAVED_WITHIN(VertexNumber, 0, MCSaveLimits::VerticesInABlock() - 1);
    MC_SAVED_WITHIN(BlockNumber, 0, MCTerrain::TotalBlocks - 1);
    MC_SAVED(CellColumn);
    MC_SAVED(CellRow);
    MC_SAVED(VertexWorldX);
    MC_SAVED(VertexWorldY);
    MC_SAVED(CellElevation);
    MC_SAVED(Burning);
    MC_SAVED(FireObject);
}

auto MCSaveFields::Fields(MCSaveArchive& a, MCGate& o) -> void
{
    Fields(a, static_cast<MCBigGameObject&>(o));
    a.Class("MCGate");
    MC_SAVED(JustCreated);
    MCSaveParts::Appearance(a, "Appearance", MCOptionalOf<MCAppearance>(o.Appearance.get()));
    MC_SAVED(PixelOffsetX);
    MC_SAVED(PixelOffsetY);
    MC_SAVED_WITHIN(VertexNumber, 0, MCSaveLimits::VerticesInABlock() - 1);
    MC_SAVED_WITHIN(BlockNumber, 0, MCTerrain::TotalBlocks - 1);
    MC_SAVED(TileCol);
    MC_SAVED(TileRow);
    MC_SAVED(TileWorldX);
    MC_SAVED(TileWorldY);
    MC_SAVED(TileElevation);
    MC_SAVED(FireStarted);
    MC_SAVED(FireObject);
    MC_SAVED(Destroyed);
    MC_SAVED(BlownOpen);
    MC_SAVED(LockedClosed);
    MC_SAVED(OpenRequested);
    MC_SAVED(IsOpen);
    MC_SAVED(IsOpening);
    MC_SAVED(IsClosed);
    MC_SAVED(IsClosing);
    MC_SAVED(Destroying);
    MC_REBUILT(Name, "its type gives it as it is made");
    MC_SAVED(OffendingObject);
}

auto MCSaveFields::Fields(MCSaveArchive& a, MCTurret& o) -> void
{
    Fields(a, static_cast<MCBigGameObject&>(o));
    a.Class("MCTurret");
    MC_SAVED(JustCreated);
    MCSaveParts::Appearance(a, "Appearance", MCOptionalOf<MCAppearance>(o.Appearance.get()));
    MC_SAVED(TileOffsetX);
    MC_SAVED(TileOffsetY);
    MC_SAVED_WITHIN(VertexNumber, 0, MCSaveLimits::VerticesInABlock() - 1);
    MC_SAVED_WITHIN(BlockNumber, 0, MCTerrain::TotalBlocks - 1);
    MC_SAVED(TileCol);
    MC_SAVED(TileRow);
    MC_SAVED(TilePositionX);
    MC_SAVED(TilePositionY);
    MC_SAVED(TileElevation);
    MC_SAVED(OnFire);
    MC_SAVED(FireObject);
    MC_SAVED(Destroyed);
    MC_SAVED(TurretRotation);
    MC_SAVED(Awake);
    MC_SAVED(WeaponDeployed);
    MC_SAVED(FixedTurret);
    MC_SAVED(WeaponEnabled);
    // As a building's.
    MC_SAVED(Name);
    MC_SAVED(MarkedSeenInnerSphere);
    MC_SAVED(MarkedSeenClan);
    MC_SAVED(MarkedSeenRenegades);
    MC_SAVED(Target);
    MC_SAVED(ReadyTime);
    MC_SAVED(SmokeTime);
    MC_SAVED(LastFireTime);
    MCSaveParts::MadeAgain(a, "Smoke", o.Smoke, [] { return CreateObjectAs<MCSmoke>(MCSaveParts::SmokeType); });
    MC_SAVED(NetRosterIndex);
    MC_NOT_NEEDED(WeaponFireChunks, "a match alone sends it");
}

auto MCSaveFields::Fields(MCSaveArchive& a, MCTrainCar& o) -> void
{
    Fields(a, static_cast<MCBigGameObject&>(o));
    a.Class("MCTrainCar");
    MC_REBUILT(Name, "its type gives it as it is made");
    MCSaveParts::Appearance(a, "Appearance", MCOptionalOf<MCAppearance>(o.Appearance.get()));
    MC_SAVED(Frame);
    MC_SAVED(Speed);
    MC_SAVED(Derailed);
    MC_SAVED(Wrecked);
    MC_SAVED(OnMap);
    MC_SAVED(JustCreated);
    MC_SAVED(DamageTaken);
    MC_SAVED(LastHitAngle);
    MC_SAVED(Train);
}

auto MCSaveFields::Fields(MCSaveArchive& a, MCTrain& o) -> void
{
    a.Class("MCTrain");
    MC_SAVED(Cars);
    MC_SAVED_WITHIN(NumCars, 0, std::ssize(o.Cars));
    MC_SAVED(Speed);
    MC_SAVED(MaxAccel);
    MC_SAVED(MaxDecel);
    MC_SAVED(MaxSpeed);
    MC_SAVED(DesiredSpeed);
    MC_SAVED(TrackDirection);
    MC_SAVED(LeadPosition);
}

auto MCSaveFields::Fields(MCSaveArchive& a, MCFireLink& o) -> void
{
    a.Class("MCFireLink");
    // A fire lit but not burning yet (OB-154) is the object's own, on no list.
    MC_SAVED(_Owned);
    MC_SAVED(_Fire);
}

auto MCSaveFields::Fields(MCSaveArchive& a, MCLaser& o) -> void
{
    Fields(a, static_cast<MCBigGameObject&>(o));
    a.Class("MCLaser");
    MC_SAVED(CurrentStage);
    MC_SAVED(StageTimeLeft);
    MC_SAVED(CoolColor);
    MC_SAVED(HotColor);
    MC_SAVED(Source);
    MC_SAVED(SourceHotSpot);
    MC_SAVED(Target);
    MC_SAVED(TargetHotSpot);
    MC_SAVED(TargetPosition);
    MC_SAVED(ShotInfo);
    MC_SAVED(HitEffectCreated);
    MC_SAVED(PpcFrame);
    MC_SAVED(PpcAnimTimeLeft);
    MC_SAVED(PpcFrameTimeLeft);
    MC_SAVED(JustCreated);
    MC_SAVED(DamageApplied);
}

auto MCSaveFields::Fields(MCSaveArchive& a, MCBullet& o) -> void
{
    Fields(a, static_cast<MCBigGameObject&>(o));
    a.Class("MCBullet");
    MC_SAVED(JustCreated);
    MC_SAVED(Owner);
    MC_SAVED(OwnerHotSpot);
    MC_SAVED(Target);
    MC_SAVED(TargetHotSpot);
    MC_SAVED(TargetPosition);
    MC_SAVED(ClosestDistanceSq);
    MCSaveParts::Appearance(a, "Appearance", MCOptionalOf<MCAppearance>(o.Appearance.get()));
    MC_SAVED(Shots);
    MC_NOT_NEEDED(Smoke, "an effect: it starts again");
    MC_SAVED(BulletPosition);
    MC_NOT_NEEDED(Drawn, "as drawn only: a shot under way at a load is drawn where it flies");
    MC_NOT_NEEDED(Light, "an effect: it starts again");
    MC_SAVED(MuzzleFlashLeft);
    MC_SAVED(DrawRotation);
}

auto MCSaveFields::Fields(MCSaveArchive& a, MCProjectileLaser& o) -> void
{
    Fields(a, static_cast<MCBigGameObject&>(o));
    a.Class("MCProjectileLaser");
    MC_SAVED(JustCreated);
    MC_SAVED(Owner);
    MC_SAVED(OwnerHotSpot);
    MC_SAVED(Target);
    MC_SAVED(TargetHotSpot);
    MC_SAVED(TargetPosition);
    MC_SAVED(ClosestDistanceSq);
    MCSaveParts::Appearance(a, "Appearance", MCOptionalOf<MCAppearance>(o.Appearance.get()));
    MC_SAVED(ShotInfo);
    MC_SAVED(HeadPosition);
    MC_SAVED(BulgeSide1);
    MC_SAVED(BulgeSide2);
    MC_SAVED(TailPosition);
    MC_SAVED(BulgeCenter);
    MC_NOT_NEEDED(Drawn, "as drawn only: a shot under way at a load is drawn where it flies");
    MC_NOT_NEEDED(Smoke, "an effect: it starts again");
    MC_SAVED(SmokeDisplacement);
    MC_SAVED(Frame);
    MC_NOT_NEEDED(Light, "an effect: it starts again");
    MC_SAVED(DrawRotation);
}

auto MCSaveFields::Fields(MCSaveArchive& a, MCExplosion& o) -> void
{
    Fields(a, static_cast<MCBigGameObject&>(o));
    a.Class("MCExplosion");
    MCSaveParts::Appearance(a, "Appearance", MCOptionalOf<MCAppearance>(o.Appearance.get()));
    MC_SAVED(JustCreated);
    MC_SAVED(TimeAlive);
    MC_SAVED(DamageChunkSize);
    MC_SAVED(CollisionChecked);
    MC_NOT_NEEDED(Light, "an effect: it starts again");
    MC_SAVED(Burst);
    MC_SAVED(Shakes);
}

auto MCSaveFields::Fields(MCSaveArchive& a, MCArtillery& o) -> void
{
    Fields(a, static_cast<MCBigGameObject&>(o));
    a.Class("MCArtillery");
    MC_SAVED(JustCreated);
    MC_SAVED(CurrentFrame);
    MC_SAVED(FrameTime);
    MC_SAVED(FrameCount);
    MC_SAVED(BoundsLeft);
    MC_SAVED(BoundsTop);
    MC_SAVED(BoundsRight);
    MC_SAVED(BoundsBottom);
    MC_SAVED(TimeToImpact);
    MC_SAVED(TimeToLaunch);
    MC_SAVED(SensorRange);
    MC_SAVED(SensorTime);
    MC_SAVED(SensorSystem);
    MC_SAVED(HasImpacted);
    MC_SAVED(SensorActive);
    MC_SAVED(RandomOffset);
    MC_SAVED(ImpactSoundPlayed);
    MC_SAVED(ExplosionsDone);
}

auto MCSaveFields::Fields(MCSaveArchive& a, MCCameraDrone& o) -> void
{
    Fields(a, static_cast<MCBigGameObject&>(o));
    a.Class("MCCameraDrone");
    MC_SAVED(SpiralDirection);
    MC_SAVED(SpiralLength);
    MC_SAVED(TargetTileRow);
    MC_SAVED(TargetTileCol);
    MC_SAVED(MaxVelocity);
    MC_SAVED(HitPoints);
    MC_SAVED(Frame);
    MC_SAVED(LaunchTime);
    MCSaveParts::Appearance(a, "Appearance", MCOptionalOf<MCAppearance>(o.Appearance.get()));
}

auto MCSaveFields::Fields(MCSaveArchive& a, MCFire& o) -> void
{
    Fields(a, static_cast<MCBigGameObject&>(o));
    a.Class("MCFire");
    MC_SAVED(Flames);
    MC_SAVED(AppearanceClass);
    MC_SAVED(JustCreated);
    MC_SAVED(ExtentRadius);
    MC_SAVED(BurningOut);
    MC_SAVED(BurningObject);
    MC_NOT_NEEDED(Light, "an effect: it starts again");
    MC_SAVED(LastVisibleTurn);
}

auto MCSaveFields::Fields(MCSaveArchive& a, MCFireFlame& o) -> void
{
    a.Class("MCFireFlame");
    MCSaveParts::Appearance(a, "Appearance", MCOptionalOf<MCAppearance>(o.Appearance.get()));
    MC_SAVED(Offset);
    MC_SAVED(StartDelay);
    MC_SAVED(LoopsLeft);
    MC_SAVED(TimeLeftToBurn);
    MC_SAVED(PausedTime);
}

auto MCSaveFields::KindOf(MCObjectClass objectClass) -> std::optional<MCObjectKeeping>
{
    switch (objectClass)
    {
        case MCObjectClass::BattleMech:
        case MCObjectClass::GroundVehicle:
        case MCObjectClass::Elemental:
        case MCObjectClass::Mover:
        case MCObjectClass::Explosion:
        case MCObjectClass::Fire:
        case MCObjectClass::Artillery:
        case MCObjectClass::BigGameObject:
        case MCObjectClass::Laser:
        case MCObjectClass::Building:
        case MCObjectClass::Bullet:
        case MCObjectClass::Tree:
        case MCObjectClass::TerrainObject:
        case MCObjectClass::MiscTerrainObject:
        case MCObjectClass::ProjectileLaser:
        case MCObjectClass::TreeBuilding:
        case MCObjectClass::CameraDrone:
        case MCObjectClass::TrainCar:
        case MCObjectClass::Turret:
        case MCObjectClass::Gate:
        {
            return MCObjectKeeping::Own;
        }
        case MCObjectClass::BaseObject:
        case MCObjectClass::GameObject:
        // (No object is of these three.)
        case MCObjectClass::Unused1:
        case MCObjectClass::Unused14:
        case MCObjectClass::Unused17:
        {
            return MCObjectKeeping::Plain;
        }
        case MCObjectClass::Smoke:
        case MCObjectClass::Light:
        case MCObjectClass::Jet:
        case MCObjectClass::Debris:
        {
            return MCObjectKeeping::StartsAgain;
        }
    }

    return std::nullopt;
}

auto MCSaveFields::Object(MCSaveArchive& a, MCBaseObject& object) -> void
{
    switch (object.ObjectClass)
    {
        case MCObjectClass::BattleMech:
        {
            Fields(a, static_cast<MCBattleMech&>(object));
            break;
        }
        case MCObjectClass::GroundVehicle:
        {
            Fields(a, static_cast<MCGroundVehicle&>(object));
            break;
        }
        case MCObjectClass::Elemental:
        {
            Fields(a, static_cast<MCElemental&>(object));
            break;
        }
        case MCObjectClass::Mover:
        {
            Fields(a, static_cast<MCMover&>(object));
            break;
        }
        case MCObjectClass::Explosion:
        {
            Fields(a, static_cast<MCExplosion&>(object));
            break;
        }
        case MCObjectClass::Fire:
        {
            Fields(a, static_cast<MCFire&>(object));
            break;
        }
        case MCObjectClass::Artillery:
        {
            Fields(a, static_cast<MCArtillery&>(object));
            break;
        }
        case MCObjectClass::BigGameObject:
        {
            Fields(a, static_cast<MCBigGameObject&>(object));
            break;
        }
        case MCObjectClass::Laser:
        {
            Fields(a, static_cast<MCLaser&>(object));
            break;
        }
        case MCObjectClass::Building:
        {
            Fields(a, static_cast<MCBuilding&>(object));
            break;
        }
        case MCObjectClass::Bullet:
        {
            Fields(a, static_cast<MCBullet&>(object));
            break;
        }
        case MCObjectClass::Tree:
        {
            Fields(a, static_cast<MCTree&>(object));
            break;
        }
        case MCObjectClass::TerrainObject:
        {
            Fields(a, static_cast<MCTerrainObject&>(object));
            break;
        }
        case MCObjectClass::MiscTerrainObject:
        {
            Fields(a, static_cast<MCMiscTerrainObject&>(object));
            break;
        }
        case MCObjectClass::ProjectileLaser:
        {
            Fields(a, static_cast<MCProjectileLaser&>(object));
            break;
        }
        case MCObjectClass::TreeBuilding:
        {
            Fields(a, static_cast<MCTreeBuilding&>(object));
            break;
        }
        case MCObjectClass::CameraDrone:
        {
            Fields(a, static_cast<MCCameraDrone&>(object));
            break;
        }
        case MCObjectClass::TrainCar:
        {
            Fields(a, static_cast<MCTrainCar&>(object));
            break;
        }
        case MCObjectClass::Turret:
        {
            Fields(a, static_cast<MCTurret&>(object));
            break;
        }
        case MCObjectClass::Gate:
        {
            Fields(a, static_cast<MCGate&>(object));
            break;
        }
        default:
        {
            Fields(a, static_cast<MCGameObject&>(object));
            break;
        }
    }
}
