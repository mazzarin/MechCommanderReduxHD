#include "stdafx.h"
#include "save/MCSaveFields.h"
#include "appear/MCAppearance.h"
#include "sprite/MCArmAppearance.h"
#include "sprite/MCElementalActor.h"
#include "sprite/MCGVAppearance.h"
#include "sprite/MCMechActor.h"
#include "sprite/MCPUAppearance.h"
#include "sprite/MCSpriteTree.h"
#include "sprite/MCVfxAppearance.h"
#include "sprite/MCVfxBuildingAppearance.h"
#include "save/MCSaveFieldsParts.h"

// The units' and structures' pictures: the gestures and frames the battle goes by.

auto MCSaveFields::Fields(MCSaveArchive& a, MCAppearance& o) -> void
{
    a.Class("MCAppearance");
    MC_SAVED(Visible);
    MC_SAVED(InView);
    MC_REBUILT(Owner, "its owner sets it as it is made");
    MC_SAVED(ScreenPos);
    MC_SAVED(HighlightTime);
    MC_SAVED(Highlighting);
    MC_SAVED(Highlighted);
    MC_SAVED(UpperLeft);
    MC_SAVED(LowerRight);
    MC_SAVED(DrawnShift);
}

auto MCSaveFields::Fields(MCSaveArchive& a, MCMechActor& o) -> void
{
    Fields(a, static_cast<MCAppearance&>(o));
    a.Class("MCMechActor");
    MC_REBUILT(MechTree, "its type gives it as it is made");
    MC_REBUILT(PartShape, "drawn again from what is saved");
    MC_SAVED(CurrentFrame);
    MC_SAVED(PartOrder);
    MC_SAVED(FrameRate);
    MC_SAVED(CurrentTime);
    MC_SAVED(LastFrame);
    MC_SAVED(Reverse);
    MC_SAVED(ShownReverse);
    MC_SAVED(CurrentGesture);
    MC_SAVED(GestureGoal);
    MC_SAVED(CurrentStateGesture);
    MC_SAVED(TransitionStep);
    MC_SAVED(NextGesture);
    MC_SAVED(JumpVelocity);
    MC_SAVED(HeightsGesture);
    MC_SAVED(InJump);
    MC_SAVED(JumpParameter);
    MC_SAVED(JumpGoal);
    MC_SAVED(JumpDirection);
    MC_SAVED(JumpSetup);
    MC_SAVED(JumpSpeed);
    MC_SAVED(Airborne);
    MC_SAVED(OpeningAsked);
    MC_SAVED(LiftOffFrame);
    MC_SAVED(TouchDownFrame);
    MC_SAVED(RightArmGone);
    MC_SAVED(LeftArmGone);
    MC_SAVED(DrawnRightArm);
    MC_SAVED(DrawnLeftArm);
    MC_SAVED(InTransition);
    MC_SAVED(GestureDone);
    MC_SAVED(PlayBackwards);
    MC_SAVED(GestureSet);
    MC_SAVED(GoalPending);
    MC_SAVED(FadeTableIndex);
    MC_SAVED(LyingStill);
    MC_SAVED(FallTurnPending);
    MC_SAVED(StandTurnPending);
    MC_SAVED(FallStartPending);
    MC_SAVED(FallStartFrame);
    MC_SAVED(BodyTurnLocked);
    MC_SAVED(UpperBodyLocked);
    MC_SAVED(ShapeMinX);
    MC_SAVED(ShapeMinY);
    MC_SAVED(ShapeMaxX);
    MC_SAVED(ShapeMaxY);
    MC_SAVED(Wrecked);
    MC_SAVED(StopCountdown);
    MC_SAVED(InCombatMode);
    MC_SAVED(CombatModeRaising);
    MC_SAVED(CombatModeLowering);
    MC_SAVED(CombatModeChanged);
    MC_SAVED(TurnedFacing);
    MC_SAVED(LegsRotation);
    MC_SAVED(UpperRotation);
    MC_SAVED(DrawnLegs);
    MC_SAVED(DrawnLegsGesture);
    MC_SAVED(PlannedStop);
    MC_SAVED(ExtraWalks);
    MC_SAVED(PlannedWalkRate);
    MC_SAVED(StrideRate);
    MC_SAVED(QuickStopped);
    MC_SAVED(QuickStopAsked);
    MC_SAVED(QuickGiveWay);
    MC_SAVED(QuickEntry);
    MC_SAVED(QuickLoops);
    MC_SAVED(DrawnStride);
    MC_SAVED(LastPosition);
    MC_NOT_NEEDED(Planted, "the drawn 'Mech's own (HDStops): the next it plants is kept");
    MC_SAVED(MovedWay);
    MC_SAVED(DrawnLift);
    MC_SAVED(LiftShare);
    MC_SAVED(WalkLift);
}

auto MCSaveFields::Fields(MCSaveArchive& a, MCGVAppearance& o) -> void
{
    Fields(a, static_cast<MCAppearance&>(o));
    a.Class("MCGVAppearance");
    MC_REBUILT(AppearType, "its type gives it as it is made");
    MC_REBUILT(CurrentShape, "drawn again from what is saved");
    MC_SAVED(CurrentFrame);
    MC_SAVED(NumParts);
    MC_SAVED(TurretOffset);
    MC_SAVED(CurrentTime);
    MC_SAVED(LastFrame);
    MC_SAVED(CurrentState);
    MC_SAVED(BodyRotation);
    MC_SAVED(TurretRotation);
    MC_SAVED(FadeTableIndex);
    MC_SAVED(ShapeMinX);
    MC_SAVED(ShapeMinY);
    MC_SAVED(ShapeMaxX);
    MC_SAVED(ShapeMaxY);
}

auto MCSaveFields::Fields(MCSaveArchive& a, MCElementalActor& o) -> void
{
    Fields(a, static_cast<MCAppearance&>(o));
    a.Class("MCElementalActor");
    MC_REBUILT(AppearType, "its type gives it as it is made");
    MC_REBUILT(CurrentShape, "drawn again from what is saved");
    MC_SAVED(CurrentFrame);
    MC_SAVED(FrameRate);
    MC_SAVED(CurrentTime);
    MC_SAVED(LastFrame);
    MC_SAVED(CurrentGesture);
    MC_SAVED(GestureGoal);
    MC_SAVED(OldGesture);
    MC_SAVED(Velocity);
    MC_SAVED(VelocityPercentage);
    MC_SAVED(Jumping);
    MC_SAVED(JumpSetup);
    MC_SAVED(GoalPending);
    MC_SAVED(FadeTableIndex);
    MC_SAVED(ShapeMinX);
    MC_SAVED(ShapeMinY);
    MC_SAVED(ShapeMaxX);
    MC_SAVED(ShapeMaxY);
}

auto MCSaveFields::Fields(MCSaveArchive& a, MCPUAppearance& o) -> void
{
    Fields(a, static_cast<MCAppearance&>(o));
    a.Class("MCPUAppearance");
    MC_REBUILT(AppearType, "its type gives it as it is made");
    MC_REBUILT(CurrentShape, "drawn again from what is saved");
    MC_SAVED(CurrentFrame);
    MC_SAVED(CurrentTime);
    MC_SAVED(LastFrame);
    MC_SAVED(CurrentState);
    MC_SAVED(Rotation);
    MC_SAVED(FadeTableIndex);
    MC_SAVED(ShapeMinX);
    MC_SAVED(ShapeMinY);
    MC_SAVED(ShapeMaxX);
    MC_SAVED(ShapeMaxY);
}

auto MCSaveFields::Fields(MCSaveArchive& a, MCVfxAppearance& o) -> void
{
    Fields(a, static_cast<MCAppearance&>(o));
    a.Class("MCVfxAppearance");
    MC_REBUILT(AppearType, "its type gives it as it is made");
    MC_REBUILT(CurrentShape, "drawn again from what is saved");
    MC_SAVED(CurrentFrame);
    MC_SAVED(CurrentTime);
    MC_SAVED(FramesAdvanced);
    MC_SAVED(LastFrame);
    MC_SAVED(FrameShare);
    MC_SAVED(Looped);
    MC_SAVED(StartsAsLocked);
    MC_SAVED(LoopStart);
    MC_SAVED(LoopEnd);
    MC_SAVED(CurrentState);
    MC_SAVED(CurrentSubState);
    MC_SAVED(HazeLevel);
    MC_SAVED(DamageSet);
    MC_SAVED(TypeChanged);
    MC_SAVED(Glow);
    MC_SAVED(ShapeMinX);
    MC_SAVED(ShapeMinY);
    MC_SAVED(ShapeMaxX);
    MC_SAVED(ShapeMaxY);
}

auto MCSaveFields::Fields(MCSaveArchive& a, MCVfxBuildingAppearance& o) -> void
{
    Fields(a, static_cast<MCVfxAppearance&>(o));
    a.Class("MCVfxBuildingAppearance");
    MC_SAVED(DamageLevel);
    MC_SAVED(TileNum);
    MC_REBUILT(BuildType, "its type gives it as it is made");
    MC_REBUILT(TileShape, "drawn again from what is saved");
    MC_SAVED(AnimState);
}

auto MCSaveFields::Fields(MCSaveArchive& a, MCArmAppearance& o) -> void
{
    Fields(a, static_cast<MCAppearance&>(o));
    a.Class("MCArmAppearance");
    MC_REBUILT(AppearType, "its type gives it as it is made");
    MC_REBUILT(CurrentShape, "drawn again from what is saved");
    MC_SAVED(CurrentFrame);
    MC_SAVED(Reverse);
    MC_SAVED(CurrentTime);
    MC_SAVED(FrameRate);
    MC_SAVED(LastFrame);
    MC_SAVED(FrameShare);
    MC_SAVED(Rotation);
    MC_SAVED(FadeTableIndex);
    MC_SAVED(ShapeMinX);
    MC_SAVED(ShapeMinY);
    MC_SAVED(ShapeMaxX);
    MC_SAVED(ShapeMaxY);
}

auto MCSaveFields::Fields(MCSaveArchive& a, MCOpeningAsked& o) -> void
{
    a.Class("MCOpeningAsked");
    MC_SAVED(Legs);
    MC_SAVED(Upper);
    MC_SAVED(Frame);
    MC_SAVED(Goal);
    MC_SAVED(TorsoSteps);
}

auto MCSaveFields::Fields(MCSaveArchive& a, MCDrawnFacing& o) -> void
{
    a.Class("MCDrawnFacing");
    MC_SAVED(Degrees);
    MC_SAVED(Mirrored);
}

auto MCSaveFields::Fields(MCSaveArchive& a, MCDrawnStride& o) -> void
{
    a.Class("MCDrawnStride");
    MC_SAVED(Gesture);
    MC_SAVED(Frame);
    MC_SAVED(UpperInCombat);
    MC_SAVED(StillSeconds);
    MC_SAVED(Mode);
    MC_SAVED(MechGesture);
    MC_SAVED(MechFrame);
    MC_SAVED(WalkLeftAt);
    MC_SAVED(RunLeftAt);
}

auto MCSaveFields::Fields(MCSaveArchive& a, MCDrawnArm& o) -> void
{
    a.Class("MCDrawnArm");
    MC_REBUILT(Shape, "drawn again from what is saved");
    MC_SAVED(Frame);
    MC_SAVED(Reverse);
}

auto MCSaveParts::Appearance(MCSaveArchive& a, std::string_view name, MCOptionalRef<MCAppearance> appearance) -> void
{
    OwnedPart<MCMechActor, MCElementalActor, MCGVAppearance, MCPUAppearance, MCVfxBuildingAppearance, MCVfxAppearance,
              MCArmAppearance>(a, name, appearance);
}
