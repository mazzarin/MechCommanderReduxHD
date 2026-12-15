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

namespace
{
    /// <summary>The last gesture a 'Mech's art has.</summary>
    int64_t LastGesture(const MCMechActor& actor)
    {
        return actor.MechTree != nullptr ? std::ssize(actor.MechTree->Gestures) - 1 : 0;
    }

    /// <summary>
    /// Whether a 'Mech's legs are at a frame of their gesture, or at none yet. (A gesture played backwards past its
    /// start goes on from the frame after its last.) One gone into at the frame the next is to start from, as standing
    /// is, can be past its last until it steps: where its speed is one throughout, so none is reckoned from the frame.
    /// </summary>
    bool FitsGesture(const MCMechActor& actor)
    {
        const int32_t frame = actor.CurrentFrame[MCMechPart::Legs];

        if (actor.MechTree == nullptr || actor.CurrentGesture < 0 ||
            std::cmp_greater_equal(actor.CurrentGesture, actor.MechTree->Gestures.size()))
        {
            return false;
        }

        const auto& gestures = actor.MechTree->Gestures;
        const MCGestureVelocities speeds =
            MCStopVelocities(*actor.MechTree, actor.CurrentGesture, MCMechBrakingInForce());
        const uint32_t frames =
            speeds.Start == speeds.End
                ? std::ranges::max_element(gestures, {}, [](const auto& gesture) { return gesture.NumFrames; })
                      ->NumFrames
                : gestures[static_cast<size_t>(actor.CurrentGesture)].NumFrames;
        return frame >= -1 && std::cmp_less_equal(std::max(frame, 0), frames);
    }

    /// <summary>
    /// Whether an effect's frames played are no more than its time played has: the game stops at one that has more
    /// (MCVfxAppearance::Update). One of a single frame counts neither, whatever its file's rate.
    /// </summary>
    bool FitsTimePlayed(const MCVfxAppearance& effect)
    {
        const MCActorData& state = effect.AppearType->StateData(effect.CurrentState);
        const uint32_t frames = effect.CurrentSubState != NoSubState
                                    ? effect.AppearType->SubStates[effect.CurrentSubState].NumFrames
                                    : state.NumFrames;
        return frames <= 1 || static_cast<float>(effect.LastFrame) <= effect.CurrentTime * state.FrameRate;
    }

    /// <summary>Whether the bounds saved with it were measured: they are at its first draw, and kept.</summary>
    void Measured(MCSaveArchive& a, MCAppearance& o)
    {
        if (!a.Noting())
        {
            a.Value("InView", o.InView);
        }
    }

    /// <summary>
    /// Whether it was drawn, and its picture then found again: one drawn before counts as in view wherever it is
    /// (1998's), so a fire out of view is still heard.
    /// </summary>
    void Drawn(MCSaveArchive& a, std::weak_ptr<MCShape>& shape, const std::function<std::shared_ptr<MCShape>()>& find)
    {
        if (a.Noting())
        {
            return;
        }

        bool drawn = !shape.expired();
        a.Value("Drawn", drawn);

        if (a.Reading())
        {
            shape = drawn ? find() : nullptr;
        }
    }
}

auto MCSaveFields::Fields(MCSaveArchive& a, MCAppearance& o) -> void
{
    a.Class("MCAppearance");
    MC_NOT_NEEDED(Visible, "set each time it is drawn");
    MC_SAVED_APART(InView,
                   "with the bounds measured at the first draw; one whose pictures are measured at each has none");
    MC_REBUILT(Owner, "its owner sets it as it is made");
    MC_NOT_NEEDED(ScreenPos, "where it was last drawn");
    MC_SAVED(HighlightTime);
    MC_SAVED(Highlighting);
    MC_SAVED(Highlighted);
    MC_NOT_NEEDED(UpperLeft, "where it was last drawn");
    MC_NOT_NEEDED(LowerRight, "where it was last drawn");
    MC_NOT_NEEDED(DrawnShift, "where it was last drawn");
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
    MC_SAVED_WITHIN(CurrentGesture, 0, LastGesture(o));
    MC_SAVED_WITHIN(GestureGoal, -1, MCSaveLimits::MostStateGesture);
    MC_SAVED_WITHIN(CurrentStateGesture, -1, MCSaveLimits::MostStateGesture);
    MC_SAVED(TransitionStep);
    MC_SAVED_WITHIN(NextGesture, -1, LastGesture(o));
    MC_SAVED(JumpVelocity);
    MC_SAVED_WITHIN(HeightsGesture, -1, LastGesture(o));
    // The legs' frame is their gesture's: how fast it walks, and how high it jumps, go by it.
    MC_EXPECT("CurrentFrame", FitsGesture(o));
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
    MC_EXPECT("InTransition",
              !o.InTransition || (o.GestureGoal >= 0 && o.CurrentStateGesture >= 0 && o.TransitionStep >= 0 &&
                                  o.TransitionStep < MCSaveLimits::TransitionSteps));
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
    Measured(a, o);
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
    MC_SAVED_WITHIN(NumParts, 0, std::ssize(o.CurrentFrame));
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
    Measured(a, o);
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
    Measured(a, o);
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
    Measured(a, o);
}

auto MCSaveFields::Fields(MCSaveArchive& a, MCVfxAppearance& o) -> void
{
    Fields(a, static_cast<MCAppearance&>(o));
    a.Class("MCVfxAppearance");
    MC_REBUILT(AppearType, "its type gives it as it is made");
    MC_SAVED_APART(CurrentShape, "whether it was drawn, and its picture then found again");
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
    MC_EXPECT("CurrentState", o.CurrentState >= MCActorState::Normal && o.AppearType != nullptr &&
                                  std::cmp_less(std::to_underlying(o.CurrentState), o.AppearType->States.size()));
    MC_SAVED(CurrentSubState);
    MC_EXPECT("CurrentSubState", o.CurrentSubState == NoSubState ||
                                     (o.AppearType != nullptr && o.CurrentSubState < o.AppearType->SubStates.size()));
    MC_EXPECT("LastFrame", a.Error() || FitsTimePlayed(o));
    MC_SAVED(HazeLevel);
    MC_SAVED(DamageSet);
    MC_SAVED(TypeChanged);
    MC_SAVED(Glow);
    MC_NOT_NEEDED(ShapeMinX, "measured each time it is drawn");
    MC_NOT_NEEDED(ShapeMinY, "measured each time it is drawn");
    MC_NOT_NEEDED(ShapeMaxX, "measured each time it is drawn");
    MC_NOT_NEEDED(ShapeMaxY, "measured each time it is drawn");

    // (A building's is found by its damage, below. With the fields only noted there is no appearance to ask.)
    if (!a.Noting() && !a.Error() && dynamic_cast<MCVfxBuildingAppearance*>(&o) == nullptr)
    {
        Drawn(a, o.CurrentShape,
              [&o]
              {
                  float frameRate = 0.0f;
                  bool reverse = false;
                  return o.AppearType != nullptr && !o.Owner.expired() ? o.ShapeToDraw(frameRate, reverse) : nullptr;
              });
    }
}

auto MCSaveFields::Fields(MCSaveArchive& a, MCVfxBuildingAppearance& o) -> void
{
    Fields(a, static_cast<MCVfxAppearance&>(o));
    a.Class("MCVfxBuildingAppearance");
    MC_SAVED(DamageLevel);
    MC_SAVED(TileNum);
    MC_REBUILT(BuildType, "its type gives it as it is made");
    MC_SAVED_APART(TileShape, "with its own picture");
    MC_SAVED(AnimState);
    Drawn(a, o.CurrentShape,
          [&o]
          {
              o.TileShape = o.BuildType->GetTileShape(o.TileNum);
              return o.BuildType->GetShape(o.DamageLevel);
          });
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
    Measured(a, o);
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
