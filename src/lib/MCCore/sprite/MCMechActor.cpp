#include "stdafx.h"
#include "sprite/MCMechActor.h"
#include "ai/MCMoveSystem.h"
#include "ai/MCTacticalOrder.h"
#include "appear/MCAppearanceTypeList.h"
#include "camera/MCCamera.h"
#include "color/MCPalette.h"
#include "engine/MCElementBuffer.h"
#include "engine/MCEllipseElement.h"
#include "engine/MCLineElement.h"
#include "engine/MCPolygonElement.h"
#include "engine/MCVfxElement.h"
#include "main/MCMissionGlobals.h"
#include "mission/MCNightLights.h"
#include "mission/MCScenario.h"
#include "network/MCMultiPlayer.h"
#include "object/MCBattleMech.h"
#include "object/MCBattleMechType.h"
#include "object/MCElementalGameSystem.h"
#include "object/MCMechGameSystem.h"
#include "object/MCObjectSystem.h"
#include "object/MCObjectQueue.h"
#include "object/MCForces.h"
#include "object/MCMechWarrior.h"
#include "object/MCMoverGameSystem.h"
#include "sound/MCSoundSystem.h"
#include "platform/MCRenderer.h"
#include "sprite/MCHdArt.h"
#include "sprite/MCMechStops.h"
#include "sprite/MCParticles.h"
#include "sprite/MCSceneLights.h"
#include "sprite/MCShape.h"
#include "sprite/MCSpriteMath.h"
#include "sprite/MCWeather.h"
#include "terrain/MCMapBlockManager.h"
#include "terrain/MCTerrain.h"
#include "vfx/MCVfxFunctions.h"

int SingleStepMode = 1;

namespace
{
    /// <summary>Per gesture, the gesture outline (jump and fall heights) and hot spot table it uses.</summary>
    constexpr std::array<uint8_t, 28> HotSpotFinderArray = {0,  0,  0,  1,  2,  3,  4,  5,  6,  2,  3,  7, 8,  9,
                                                            10, 11, 12, 13, 14, 15, 16, 17, 18, 11, 10, 0, 19, 19};

    /// <summary>Per gesture, the state gesture it counts as for the transitions (-1: none).</summary>
    constexpr std::array<int32_t, 10> EquivalentGestureArray = {0, -1, 1, -1, 2, -1, -1, 3, -1, 0};

    /// <summary>The gesture goals that fall (forward, then backward; MCMechActor::SetGestureGoal).</summary>
    constexpr int32_t FirstFallGoal = 7;
    constexpr int32_t LastFallGoal = 8;

    /// <summary>
    /// Port-only (SPEC-first-use.md): how many of the frames a gesture to come starts on are read ahead sooner, at the
    /// facings either side too (MCMechActor::ReadAhead): the first draws the frame the gesture starts, the next a game
    /// step on, by when what the first's draw has read next (its follow) is in.
    /// </summary>
    constexpr int32_t NextFirstFrames = 2;

    /// <summary>The gestures (the tree's gesture numbers).</summary>
    constexpr int32_t GestureStand = 2;
    /// <summary>The walk backwards (a move's reverse state: the stand to reverse, 10, then this).</summary>
    constexpr int32_t GestureReverse = 9;
    constexpr int32_t GestureJump = 20;
    constexpr int32_t GestureFall = 21;
    constexpr int32_t GestureGetUp = 22;
    constexpr int32_t GestureCombat = 0x1a;
    constexpr int32_t GestureCombatChange = 0x1b;

    /// <summary>
    /// Whether a gesture has the mech down: falling (14 to 19), rolling over (21), getting up (22) or lying (23, 24).
    /// </summary>
    bool MCKnockedDown(int32_t gesture)
    {
        constexpr int32_t FirstFall = 14;
        constexpr int32_t LastFall = 19;
        constexpr int32_t LastLying = 24;
        return (gesture >= FirstFall && gesture <= LastFall) || (gesture >= GestureFall && gesture <= LastLying);
    }

    /// <summary>The parts in the order they're drawn: the legs, the far arm (the left one with
    /// <paramref name="leftFar"/>), the torso and the near arm.</summary>
    std::array<MCMechPart, MechPartCount> MCPartsBackToFront(bool leftFar)
    {
        return leftFar ? std::array<MCMechPart, MechPartCount>{MCMechPart::Legs, MCMechPart::LeftArm, MCMechPart::Torso,
                                                               MCMechPart::RightArm}
                       : std::array<MCMechPart, MechPartCount>{MCMechPart::Legs, MCMechPart::RightArm,
                                                               MCMechPart::Torso, MCMechPart::LeftArm};
    }

    /// <summary>World units per unit of an outline's heights (a jump's).</summary>
    constexpr float OutlineHeightScale = 30.0f;

    /// <summary>The number of gestures in a state's row of the transition table.</summary>
    constexpr int32_t TransitionRow = 10;

    /// <summary>A turn, in degrees.</summary>
    constexpr float TurnDegrees = 360.0f;

    /// <summary>
    /// Port-only (MCMechActor::MovesAhead): the finest step between a part's stored facings, in degrees: the torso's and
    /// arms' 32 round (the legs' 16, mirrored), so a turn's facings this far apart pass every drawing on its way.
    /// </summary>
    constexpr float TurnStepDegrees = 11.25f;
    /// <summary>
    /// Port-only (MCMechActor::MovesAhead): how soon a moving mech turns at its path's next corner for the facings it
    /// turns through to be asked for, in seconds at its top speed: enough for the readers to have them in, and no
    /// sooner, so that a force's corners don't hold up its first steps.
    /// </summary>
    constexpr float CornerAheadSeconds = 1.0f;
    /// <summary>Port-only (MCMechActor::MovesAhead): half a turn, in degrees.</summary>
    constexpr float HalfTurnDegrees = 180.0f;
    /// <summary>Port-only (MCMechActor::MovesAhead): the steps of TurnStepDegrees in a whole turn.</summary>
    constexpr auto TurnSteps = static_cast<int32_t>(TurnDegrees / TurnStepDegrees);
    /// <summary>
    /// Port-only (MCMechActor::MovesAhead): the frames of a standing mech's move's first gesture read whichever way it
    /// may be sent: those it draws as it sets off, before the asks its order makes have the rest in (its turn and first
    /// steps take a game step each).
    /// </summary>
    constexpr int32_t OpeningStepFrames = 3;
    /// <summary>
    /// Port-only (MCMechActor::MovesAhead): the frames of a jump drawn at each facing it turns through in the air, from
    /// its lift-off: a mech turns its legs a facing or more a game step.
    /// </summary>
    constexpr int32_t JumpTurnFrames = 3;
    /// <summary>
    /// Port-only (MCMechActor::MovesAhead): the frames from its lift-off a jump draws first where it lands (and either
    /// side), as its turn in the air brings it there: read with those it turns through, ahead of the landing's rest (in
    /// the walk tool's jumps, the landing's frames drawn late were up to four past the lift-off).
    /// </summary>
    constexpr int32_t LandingFirstFrames = 2 * JumpTurnFrames;

    /// <summary>
    /// Port-only (MCMechActor::MovesAhead): the facings a turn from <paramref name="from"/> to <paramref name="to"/>
    /// passes, the shorter way round, <see cref="TurnStepDegrees"/> or less apart, <paramref name="to"/> last.
    /// </summary>
    auto TurnWay(float from, float to) -> std::vector<float>
    {
        const float turn = std::remainder(to - from, TurnDegrees);
        const int32_t steps = std::max(1, static_cast<int32_t>(std::ceil(std::fabs(turn) / TurnStepDegrees)));
        std::vector<float> way;

        for (int32_t step = 1; step <= steps; ++step)
        {
            way.push_back(
                std::remainder(from + turn * static_cast<float>(step) / static_cast<float>(steps), TurnDegrees));
        }

        return way;
    }

    /// <summary>Half a turn: MCX.EXE's constant for pi (a little short of it).</summary>
    constexpr double TurnAngle = 3.1415926535820002;

    /// <summary>Turns <paramref name="mech"/>'s frame half a turn about its up axis (the reversed gestures end
    /// facing the other way) and clears its torso and arm rotations.</summary>
    auto TurnAround(MCBattleMech& mech) -> void
    {
        MCFrameOfRef frame = mech.GetFrame();
        const float s = static_cast<float>(std::sin(TurnAngle));
        const float c = static_cast<float>(std::cos(TurnAngle));
        const MCVector3D oldI = frame.I;
        frame.I.X = frame.J.X * s + oldI.X * c;
        frame.I.Y = frame.J.Y * s + oldI.Y * c;
        frame.I.Z = frame.J.Z * s + oldI.Z * c;
        frame.J.X = frame.J.X * c - oldI.X * s;
        frame.J.Y = frame.J.Y * c - oldI.Y * s;
        frame.J.Z = frame.J.Z * c - oldI.Z * s;
        mech.SetFrame(frame);
    }

    /// <summary>Clears the mech's torso and arm rotations.</summary>
    auto ClearRotations(MCBattleMech& mech) -> void
    {
        mech.LeftArmRotation = 0.0f;
        mech.RightArmRotation = 0.0f;
        mech.TorsoRotation = 0.0f;
    }

    /// <summary>The outline table of <paramref name="mech"/> for gesture <paramref name="gesture"/> (the jump and
    /// fall heights), or empty.</summary>
    auto GestureHeights(MCGameObject& mech, int32_t gesture) -> std::span<const float>
    {
        auto& type = static_cast<MCBattleMechType&>(*mech.GetObjectType());

        if (type.GestureOutlines.empty())
        {
            return {};
        }

        return type.GestureOutline(static_cast<uint32_t>(HotSpotFinderArray[gesture]));
    }

    /// <summary>
    /// The stride rule (FollowStride): whether stride gesture <paramref name="data"/>'s mirrored parts run half a
    /// cycle off the parts they follow (not when both its arms and its body are symmetrical).
    /// </summary>
    auto StrideHalfOff(const MCGestureData& data) -> bool
    {
        return !(data.ArmSymmetrical != 0 && data.Symmetrical != 0);
    }

    /// <summary>
    /// The stride rule (FollowStride): the frame a mirrored part of a stride gesture of <paramref name="numFrames"/>
    /// frames is on, half a cycle off the part it follows, on <paramref name="frame"/>, played
    /// <paramref name="backwards"/> or not.
    /// </summary>
    auto HalfStrideOn(uint32_t numFrames, int32_t frame, bool backwards) -> int32_t
    {
        if (!backwards)
        {
            const uint32_t shifted = (numFrames >> 1) + static_cast<uint32_t>(frame);
            return static_cast<int32_t>(numFrames - 1 < shifted ? shifted % numFrames : shifted);
        }

        const int32_t shifted = frame - static_cast<int32_t>(numFrames >> 1);
        return shifted < 0 ? static_cast<int32_t>(numFrames - static_cast<uint32_t>(-shifted) % numFrames) : shifted;
    }

    /// <summary>
    /// The stride rule, for part <paramref name="part"/> of <paramref name="frames"/> in stride gesture
    /// <paramref name="gesture"/> (played <paramref name="backwards"/>): a mirrored part runs half a cycle off the part it
    /// follows, so the stride alternates; an unmirrored one keeps in step with it. The part followed is one whose art
    /// has every facing of its own, so it's never mirrored and never moved by this: the rule gives the same in whatever
    /// order the parts are stepped, and again on frames it has stepped.
    /// </summary>
    auto FollowStride(const MCSpriteTree& tree, MCMechParts<int32_t>& frames, MCMechPart part, int32_t gesture,
                      bool mirrored, bool backwards) -> void
    {
        const MCGestureData& data = tree.Gestures[gesture];

        if (!StrideHalfOff(data))
        {
            return;
        }

        const int32_t reference = frames[data.ArmSymmetrical == 0 ? MCMechPart::LeftArm : MCMechPart::Torso];

        // OB-299 (fixed): in the limp a mirrored part keeps in step too. The original ran it half a cycle off, as in a
        // walk, but a limp's halves aren't alike (one leg drags), so a mech limping to the screen's left (Nova Cat, Fire
        // Falcon, Shadow Cat and six more) leaned and swung its arms, body and legs against each other, with gaps between
        // them.
        if (!mirrored || gesture == MCLimpGesture)
        {
            frames[part] = reference;
            return;
        }

        if (frames[part] != reference)
        {
            return;
        }

        frames[part] = HalfStrideOn(data.NumFrames, frames[part], backwards);
    }

    /// <summary>
    /// The stride rule (FollowStride): the frame the part followed is on when a mirrored part is on
    /// <paramref name="frame"/> (<see cref="HalfStrideOn"/> the other way).
    /// </summary>
    auto HalfStrideBack(uint32_t numFrames, int32_t frame, bool backwards) -> int32_t
    {
        const uint32_t half = numFrames >> 1;
        return static_cast<int32_t>((static_cast<uint32_t>(frame) + (backwards ? half : numFrames - half)) % numFrames);
    }

    /// <summary>Port-only (HDStops): the most gestures a stride drawn on goes through in an update.</summary>
    constexpr int32_t MostDrawnPasses = 4;

    /// <summary>
    /// Port-only (HDStops): the stride, or standing, gesture <paramref name="gesture"/> heads for (itself for a stride or
    /// standing); none for a gesture beyond walking, running and standing.
    /// </summary>
    auto HeadsFor(int32_t gesture) -> std::optional<int32_t>
    {
        switch (gesture)
        {
            case MCStopGesture::Stand:
            case MCStopGesture::WalkToStand:
                return MCStopGesture::Stand;
            case MCStopGesture::StandToWalk:
            case MCStopGesture::Walk:
            case MCStopGesture::RunToWalk:
                return MCStopGesture::Walk;
            case MCStopGesture::WalkToRun:
            case MCStopGesture::Run:
                return MCStopGesture::Run;
            default:
                return std::nullopt;
        }
    }

    /// <summary>
    /// Port-only (HDStops): the stride or standing gesture of state <paramref name="state"/> (MCMechActor's state
    /// gestures: 1 standing, 2 walking, 3 running); none for another.
    /// </summary>
    auto StateGesture(int32_t state) -> std::optional<int32_t>
    {
        switch (state)
        {
            case MCStopState::Stand:
                return MCStopGesture::Stand;
            case MCStopState::Walk:
                return MCStopGesture::Walk;
            case MCStopState::Run:
                return MCStopGesture::Run;
            default:
                return std::nullopt;
        }
    }

    /// <summary>Port-only (HDStops): a step of a stride drawn on to the next gesture.</summary>
    struct MCDrawnStep
    {
        /// <summary>The next gesture.</summary>
        int32_t Next = 0;
        /// <summary>The legs' frame the gesture gives way at (its frame count: its end).</summary>
        int32_t At = 0;
        /// <summary>The frame the next starts at.</summary>
        int32_t Start = 0;
    };

    /// <summary>
    /// Port-only (HDStops): the next gesture a stride drawn on in gesture <paramref name="from"/> plays toward
    /// <paramref name="goal"/> (a stride, or standing) through <paramref name="tree"/>'s art, as update moves the mech's
    /// own on (with the stopping art, MCStopTransition); none once there, or from a gesture beyond walking, running and
    /// standing.
    /// </summary>
    auto NextDrawnStep(MCSpriteTree& tree, int32_t from, int32_t goal) -> std::optional<MCDrawnStep>
    {
        if (from == goal)
        {
            return std::nullopt;
        }

        const MCMechSpecialInfo& info = tree.SpecialInfo;
        const auto end = [&](int32_t gesture) { return static_cast<int32_t>(tree.Gestures[gesture].NumFrames); };
        const auto special = [&](uint32_t frame, int32_t gesture)
        { return frame != NoFrame ? static_cast<int32_t>(frame) : end(gesture); };

        switch (from)
        {
            case MCStopGesture::Stand:
                return MCDrawnStep{MCStopGesture::StandToWalk, 0, 0};
            case MCStopGesture::StandToWalk:
                return MCDrawnStep{MCStopGesture::Walk, end(MCStopGesture::StandToWalk),
                                   info.SWToWalkFrame != NoFrame ? static_cast<int32_t>(info.SWToWalkFrame) : 0};
            case MCStopGesture::Walk:
            {
                if (goal == MCStopGesture::Run)
                {
                    return MCHasGestureArt(tree, MCStopGesture::WalkToRun)
                               ? MCDrawnStep{MCStopGesture::WalkToRun, static_cast<int32_t>(info.WalkToWRFrame), 0}
                               : MCDrawnStep{MCStopGesture::Run, end(MCStopGesture::Walk), 0};
                }

                return MCHasGestureArt(tree, MCStopGesture::WalkToStand)
                           ? MCDrawnStep{MCStopGesture::WalkToStand, special(info.WalkToWSFrame, MCStopGesture::Walk),
                                         0}
                           : MCDrawnStep{MCStopGesture::Stand, end(MCStopGesture::Walk), 0};
            }
            case MCStopGesture::Run:
            {
                // Without a run to walk drawn, braking, into the walk by the one made (shown to its cut frame).
                if (const std::optional<MCMadeRunToWalk> made = MCRunToWalkMade(tree, MCMechBrakingInForce());
                    made.has_value())
                {
                    return MCDrawnStep{MCStopGesture::Walk, static_cast<int32_t>(made->RunFrame) + 1,
                                       static_cast<int32_t>(made->WalkFrame)};
                }

                const std::optional<uint32_t> runToWalk = MCRunToWalkFrame(tree, MCMechBrakingInForce());
                const int32_t at = runToWalk.has_value() ? static_cast<int32_t>(*runToWalk) : end(MCStopGesture::Run);
                return MCHasGestureArt(tree, MCStopGesture::RunToWalk)
                           ? MCDrawnStep{MCStopGesture::RunToWalk, at, 0}
                           : MCDrawnStep{MCStopGesture::Walk, end(MCStopGesture::Run), 0};
            }
            case MCStopGesture::WalkToRun:
                return MCDrawnStep{MCStopGesture::Run, end(MCStopGesture::WalkToRun),
                                   info.SpecialDuaneFlag != 0 ? end(MCStopGesture::Run) / 2 : 0};
            case MCStopGesture::RunToWalk:
                return MCDrawnStep{MCStopGesture::Walk, end(MCStopGesture::RunToWalk), 0};
            case MCStopGesture::WalkToStand:
                return MCDrawnStep{MCStopGesture::Stand, end(MCStopGesture::WalkToStand), 0};
            default:
                return std::nullopt;
        }
    }

    /// <summary>Port-only (HDStops): a move shorter than this, metres, leaves a mech standing still.</summary>
    constexpr float StillMetres = 0.001f;
    /// <summary>Port-only (HDStops): the frames within which a stride drawn on is put on the stride played.</summary>
    constexpr float InStepFrames = 0.5f;

    /// <summary>Port-only (HDStops): Hermite's smooth step of <paramref name="share"/> (0 to 1, clamped).</summary>
    auto SmoothStep(float share) -> float
    {
        const float t = std::clamp(share, 0.0f, 1.0f);
        return t * t * (3.0f - 2.0f * t);
    }

    /// <summary>Port-only (HDStops): whether gesture <paramref name="gesture"/> is walking or running.</summary>
    auto WalkOrRun(int32_t gesture) -> bool
    {
        return gesture == MCStopGesture::Walk || gesture == MCStopGesture::Run;
    }

    /// <summary>
    /// Port-only (HDStops): the legs' frame stride drawn <paramref name="drawn"/> gives way to <paramref name="next"/>
    /// at from gesture <paramref name="gesture"/>: for a walk or run the mech left, where it left it, else where the art
    /// leaves it.
    /// </summary>
    auto LeaveFrame(const MCDrawnStride& drawn, int32_t gesture, const MCDrawnStep& next) -> int32_t
    {
        if (gesture == MCStopGesture::Walk)
        {
            return drawn.WalkLeftAt.value_or(next.At);
        }

        return gesture == MCStopGesture::Run ? drawn.RunLeftAt.value_or(next.At) : next.At;
    }

    /// <summary>
    /// Port-only (HDStops): where a stride drawn on settling to standing goes from gesture <paramref name="gesture"/>
    /// played backwards to its start, the way it came: from a start to standing, from a walk speeding up to the walk (at
    /// the frame it sped up from); none for a gesture that settles forward.
    /// </summary>
    auto SettleBack(const MCSpriteTree& tree, int32_t gesture) -> std::optional<MCDrawnStep>
    {
        if (gesture == MCStopGesture::StandToWalk)
        {
            return MCDrawnStep{MCStopGesture::Stand, 0, 0};
        }

        if (gesture != MCStopGesture::WalkToRun)
        {
            return std::nullopt;
        }

        const auto walkFrames = static_cast<int32_t>(tree.Gestures[MCStopGesture::Walk].NumFrames);
        const auto walkToRun = static_cast<int32_t>(tree.SpecialInfo.WalkToWRFrame);
        return MCDrawnStep{MCStopGesture::Walk, 0, std::clamp(walkToRun, 0, std::max(walkFrames - 1, 0))};
    }

    /// <summary>
    /// Port-only (HDStops): the frames a stride settling in place steps the short way round (backwards, maybe) to where
    /// it gives way at, frame <paramref name="at"/>, from frame <paramref name="frame"/> of its
    /// <paramref name="count"/>: backwards below 0.
    /// </summary>
    auto SettleSteps(float frame, float at, float count) -> float
    {
        return std::remainder(at - frame, count);
    }

    /// <summary>
    /// Port-only (HDStops): whether stride drawn <paramref name="drawn"/> settles to standing through
    /// <paramref name="tree"/>'s art stepping no longer than <see cref="SettleMostSeconds"/> in any stride on the way.
    /// </summary>
    auto SettlesNear(MCSpriteTree& tree, const MCDrawnStride& drawn) -> bool
    {
        int32_t gesture = drawn.Gesture;
        float frame = drawn.Frame[MCMechPart::Legs];

        for (int32_t pass = 0; pass < MostDrawnPasses; ++pass)
        {
            const std::optional<MCDrawnStep> back = SettleBack(tree, gesture);
            const std::optional<MCDrawnStep> next =
                back.has_value() ? back : NextDrawnStep(tree, gesture, MCStopGesture::Stand);

            if (!next.has_value())
            {
                return true;
            }

            if (WalkOrRun(gesture))
            {
                const MCGestureData& data = tree.Gestures[static_cast<size_t>(gesture)];
                const auto count = static_cast<float>(data.NumFrames);
                const auto at = static_cast<float>(LeaveFrame(drawn, gesture, *next));

                if (std::fabs(SettleSteps(frame, at, count)) >
                    SettleMostSeconds * std::fabs(data.FrameRate) * MaxStrideRate)
                {
                    return false;
                }
            }

            gesture = next->Next;
            frame = static_cast<float>(next->Start);
        }

        return true;
    }

    /// <summary>
    /// The frame a transition's gesture <paramref name="gesture"/> starts on as the transition hands over to it, before
    /// any special frame (SpecialStart), and whether it plays backwards: from its last frame when the gesture after it,
    /// <paramref name="next"/>, is its reverse result, or when it is the transition's last (<paramref name="next"/> -1)
    /// and its frame rate is negative; else from its first.
    /// </summary>
    auto HandOverDirection(const MCSpriteTree& tree, int32_t gesture, int32_t next) -> MCGestureStart
    {
        const MCGestureData& data = tree.Gestures[static_cast<size_t>(gesture)];
        const bool backwards = next == -1 ? data.FrameRate < 0.0
                                          : static_cast<uint32_t>(data.ReverseResult) == static_cast<uint32_t>(next);
        return MCGestureStart{0, backwards, backwards ? static_cast<int32_t>(data.NumFrames) - 1 : 0};
    }

    /// <summary>
    /// The special frame (the tree's MCMechSpecialInfo) a transition's gesture <paramref name="gesture"/> starts on after
    /// <paramref name="previous"/>, if any: a walk after the stand to walk (or a run going into the walk by the one made
    /// for a tree without a run to walk drawn: <paramref name="madeCut"/>), a run after the walk to run half way through
    /// where the tree says, the walk backwards at the walk to stand's frame.
    /// </summary>
    auto SpecialStart(const MCSpriteTree& tree, int32_t previous, int32_t gesture,
                      const std::optional<MCMadeRunToWalk>& madeCut) -> std::optional<int32_t>
    {
        const MCMechSpecialInfo& info = tree.SpecialInfo;

        switch (gesture)
        {
            case MCStopGesture::Walk:
            {
                if (madeCut.has_value())
                {
                    return static_cast<int32_t>(madeCut->WalkFrame);
                }

                if (previous == MCStopGesture::StandToWalk && info.SWToWalkFrame != NoFrame)
                {
                    return static_cast<int32_t>(info.SWToWalkFrame);
                }

                return std::nullopt;
            }
            case MCStopGesture::Run:
            {
                if (info.SpecialDuaneFlag != 0 && previous == MCStopGesture::WalkToRun)
                {
                    return static_cast<int32_t>(tree.Gestures[MCStopGesture::Run].NumFrames >> 1);
                }

                return std::nullopt;
            }
            case GestureReverse:
            {
                if (info.WalkToWSFrame != NoFrame)
                {
                    return static_cast<int32_t>(info.WalkToWSFrame);
                }

                return std::nullopt;
            }
            default:
            {
                return std::nullopt;
            }
        }
    }
}

auto MCMechActor::HitMech(int32_t) -> int
{
    return 0;
}

auto MCMechActor::SetGesture(uint32_t gesture) -> int32_t
{
    if (GestureSet)
    {
        return static_cast<int32_t>(0xeade0004);
    }

    GestureSet = true;
    CurrentGesture = static_cast<int32_t>(gesture);
    CurrentStateGesture = EquivalentGestureArray[gesture];
    return 0;
}

auto MCMechActor::GetNumFramesInGesture(uint32_t gesture) const -> float
{
    return static_cast<float>(MechTree->Gestures[gesture].NumFrames);
}

auto MCMechActor::GetVelocityOfGesture(uint32_t gesture) const -> float
{
    if (static_cast<int32_t>(gesture) < static_cast<int32_t>(MechTree->NumGestures))
    {
        return MechTree->Gestures[gesture].StartVelocity;
    }

    return -1.0f;
}

auto MCMechActor::GetHotSpotIndex(uint32_t location) -> uint32_t
{
    return HotSpotFinderArray[location];
}

auto MCMechActor::PrepareHdArt() const -> void
{
    MechTree->PrepareHdArt();
}

auto MCMechActor::SetGestureGoal(int32_t goal) -> int32_t
{
    if (GoalPending)
    {
        return static_cast<int32_t>(0xeada0005);
    }

    const int32_t state = CurrentStateGesture;

    if (state == goal)
    {
        return static_cast<int32_t>(0xeade0001);
    }

    // Port-only (MechBraking): a fall doesn't wait out a braked stop.
    if (goal >= FirstFallGoal && goal <= LastFallGoal && PlannedStop && InTransition && MCMechBrakingInForce())
    {
        CutBrakedStop();
    }

    if (InTransition)
    {
        return static_cast<int32_t>(0xeade0002);
    }

    if (goal == 6)
    {
        if (!JumpSetup)
        {
            return static_cast<int32_t>(0xeada0006);
        }
    }
    else if (goal < 0 || goal > 8)
    {
        return static_cast<int32_t>(0xeade0003);
    }

    // Running backwards (the torso turned past the side) is walking backwards for mirrored gestures.
    const auto mech = std::static_pointer_cast<MCBattleMech>(Owner.lock());
    const double facing = MCActorFacing(*mech) + mech->TorsoRotation;

    if (!(facing >= 0.0f) || facing >= 180.0)
    {
        const MCGestureData& data = MechTree->Gestures[goal];

        if ((data.Symmetrical != 0 || data.ArmSymmetrical != 0) && goal == 8)
        {
            goal = 7;
        }
    }

    TransitionStep = 0;

    // Faithful: a leftover test of the transition table index that can't fail.
    if ((goal + state * 9) * 10 == -1)
    {
        return static_cast<int32_t>(0xeade0003);
    }

    GestureGoal = goal;
    GoalPending = true;
    return 0;
}

auto MCMechActor::Init(std::shared_ptr<MCAppearanceType> tree, std::weak_ptr<MCGameObject> obj) -> int32_t
{
    Visible = false;
    Owner = std::move(obj);
    MechTree = std::static_pointer_cast<MCSpriteTree>(std::move(tree));

    RightArmGone = false;
    LeftArmGone = false;
    GestureSet = false;
    FadeTableIndex = -1;
    Wrecked = false;

    for (int32_t i = 0; i < MechPartCount; i++)
    {
        PartShape[i].reset();
        CurrentFrame[i] = -1;
        CurrentTime[i] = 0.0f;
        LastFrame[i] = 0;
        FrameRate[i] = 15.0f;
        PartOrder[i] = MCMechPart::Legs;
    }

    Visible = false;
    ShapeMinY = -25.0f;
    ShapeMinX = -25.0f;
    JumpVelocity = 0.0f;
    GoalPending = false;
    CurrentGesture = 0;
    GestureGoal = -1;
    CurrentStateGesture = 0;
    InTransition = false;
    GestureDone = false;
    NextGesture = -1;
    PlayBackwards = false;
    LyingStill = false;
    FallTurnPending = false;
    StandTurnPending = false;
    HeightsGesture = -1;
    InJump = false;
    JumpSetup = false;
    JumpGoal.Z = 0.0f;
    JumpGoal.Y = 0.0f;
    JumpGoal.X = 0.0f;
    JumpParameter = 0.0f;
    JumpSpeed = 0.0f;
    Airborne = false;
    BodyTurnLocked = false;
    UpperBodyLocked = false;
    ShapeMaxY = 25.0f;
    ShapeMaxX = 25.0f;
    InView = false;
    StopCountdown = 0.0f;
    InCombatMode = false;
    CombatModeRaising = false;
    CombatModeLowering = false;
    return 0;
}

auto MCMechActor::SetCombatMode(bool combatMode) -> void
{
    int32_t gesture;

    if (!combatMode)
    {
        if (!InCombatMode)
        {
            return;
        }

        if (!CombatModeLowering)
        {
            InCombatMode = false;
            CombatModeLowering = true;
            CombatModeChanged = 1;
        }

        gesture = CurrentGesture;

        if (gesture < 2)
        {
            CombatModeLowering = false;
            InCombatMode = false;
            CombatModeChanged = 0;
            return;
        }
    }
    else
    {
        if (InCombatMode)
        {
            return;
        }

        gesture = CurrentGesture;

        if (gesture < 2 || gesture > 11)
        {
            return;
        }

        // Only from the stand, walk and run gestures the mech has a gun pose for.
        const MCMechSpecialInfo& info = MechTree->SpecialInfo;

        if (info.StandToGunPose == 0 && gesture == 2)
        {
            return;
        }

        if (info.WalkToGunPose == 0 && gesture > 2 && gesture < 6)
        {
            return;
        }

        if (gesture > 8)
        {
            return;
        }

        if (info.RunToGunPose == 0 && gesture > 5 && gesture < 9)
        {
            return;
        }

        if (!CombatModeRaising)
        {
            CombatModeRaising = true;
            CombatModeChanged = 1;
        }
    }

    if (gesture < 12)
    {
        return;
    }

    CombatModeLowering = false;
    InCombatMode = false;
    CombatModeChanged = 0;
}

auto MCMechActor::SetJumpParameters(const MCVector3D& goal) -> int32_t
{
    if (InJump)
    {
        return static_cast<int32_t>(0xeada0007);
    }

    JumpParameter = 4.0f;
    JumpSetup = true;
    JumpGoal = goal;
    return 0;
}

auto MCMechActor::GetVelocityMagnitude() -> float
{
    const int32_t gesture = CurrentGesture;

    if (gesture == GestureJump || gesture == 12 || gesture == 13)
    {
        return JumpVelocity;
    }

    // Gestures 14 to 19 have no velocity of their own. Port: the speed eased over the gesture is MCFrameSpeed (with
    // MechBraking, the expansion's stopping gestures slow down: OB-186).
    if (gesture >= 14 && gesture <= 19)
    {
        return 0.0f;
    }

    const bool known = gesture < MechTree->NumGestures;
    const MCGestureVelocities velocities =
        known ? MCStopVelocities(*MechTree, gesture, MCMechBrakingInForce()) : MCGestureVelocities{-1.0f, -1.0f};
    const uint32_t numFrames = known ? MechTree->Gestures[gesture].NumFrames : 0;
    return MCFrameSpeed(velocities, numFrames, CurrentFrame[MCMechPart::Legs]);
}

auto MCMechActor::SetMovePath(const MCMovePath& path) -> int32_t
{
    if (path.NumSteps != 0 && path.CurStep < path.NumSteps)
    {
        StopCountdown = 5.0f;
        QuickStopAsked = false;
        return 0;
    }

    StopCountdown = 0.0f;
    return 0;
}

auto MCMechActor::CheckStop() const -> bool
{
    return StopCountdown == 0.0 && CurrentGesture > 2 && CurrentGesture < 12 && GestureGoal < 7 &&
           !(PlannedStop && InTransition);
}

namespace
{
    /// <summary>
    /// Port-only (MechBraking): the legs' frame gesture <paramref name="gesture"/> gives way at in a stop whose next
    /// gesture is <paramref name="next"/>, as update tests it: a walk's frame to stand from, a run's to walk from, the
    /// frame after a made run to walk's run frame, else its end.
    /// </summary>
    auto StopStepFrame(MCSpriteTree& tree, int32_t gesture, int32_t next) -> int32_t
    {
        const auto frames = static_cast<int32_t>(tree.Gestures[static_cast<size_t>(gesture)].NumFrames);
        const MCMechSpecialInfo& info = tree.SpecialInfo;

        if (gesture == MCStopGesture::Walk && next == MCStopGesture::WalkToStand && info.WalkToWSFrame != NoFrame)
        {
            return std::min(static_cast<int32_t>(info.WalkToWSFrame), frames);
        }

        if (gesture == MCStopGesture::Run && next == MCStopGesture::RunToWalk)
        {
            if (const std::optional<uint32_t> frame = MCRunToWalkFrame(tree, true); frame.has_value())
            {
                return std::min(static_cast<int32_t>(*frame), frames);
            }
        }

        // Without a run to walk drawn, past the made one's run frame: it shows for its whole frame, at running speed.
        if (gesture == MCStopGesture::Run && next == MCStopGesture::Walk)
        {
            if (const std::optional<MCMadeRunToWalk> made = MCRunToWalkMade(tree, true); made.has_value())
            {
                return static_cast<int32_t>(made->RunFrame) + 1;
            }
        }

        return frames;
    }

    /// <summary>
    /// Port-only (MechBraking): the frame gesture <paramref name="gesture"/> of a stop starts at after
    /// <paramref name="previous"/>, as update starts it: a walk after a run the made run to walk's walk frame, else 0.
    /// </summary>
    auto StopStartFrame(MCSpriteTree& tree, int32_t previous, int32_t gesture) -> float
    {
        if (previous == MCStopGesture::Run && gesture == MCStopGesture::Walk)
        {
            if (const std::optional<MCMadeRunToWalk> made = MCRunToWalkMade(tree, true); made.has_value())
            {
                return static_cast<float>(made->WalkFrame);
            }
        }

        return 0.0f;
    }

    /// <summary>
    /// Port-only (MechBraking): the metres gesture <paramref name="gesture"/> covers from <paramref name="from"/> (its
    /// frame and how far into it) until its frame next reaches <paramref name="until"/> (round from its end to its
    /// start, a stride's, when past it), at its own rate.
    /// </summary>
    auto MetresUntil(const MCSpriteTree& tree, int32_t gesture, float from, int32_t until) -> float
    {
        const float end = MCGestureMetres(tree, gesture, static_cast<float>(until), true);
        const float rest = MCGestureMetres(tree, gesture, from, true) - end;
        return from <= static_cast<float>(until) ? rest : rest + MCGestureMetres(tree, gesture, 0.0f, true);
    }

    /// <summary>
    /// Port-only (MechBraking): the gesture at step <paramref name="step"/> of a planned stop from state
    /// <paramref name="state"/> (MCStopTransition), with its walk stride played <paramref name="extraWalks"/> more times
    /// before its walk to stand (MCMechActor::ExtraWalks).
    /// </summary>
    auto StopGestureAt(MCSpriteTree& tree, int32_t state, int32_t step, int32_t extraWalks) -> int32_t
    {
        const auto transition = [&](int32_t k) { return MCStopTransition(tree, MCStopState::Stand, state, k, true); };

        if (extraWalks > 0)
        {
            for (int32_t walk = 0; transition(walk) != -1; ++walk)
            {
                if (transition(walk) == MCStopGesture::Walk && transition(walk + 1) == MCStopGesture::WalkToStand)
                {
                    if (step > walk && step <= walk + extraWalks)
                    {
                        return MCStopGesture::Walk;
                    }

                    return transition(step > walk ? step - extraWalks : step);
                }
            }
        }

        return transition(step);
    }

    /// <summary>
    /// Port-only (MechBraking): the metres a planned stop's gestures from step <paramref name="step"/> of its transition
    /// (from state <paramref name="state"/>) on cover, each played from where it starts to where it gives way: with
    /// <paramref name="extraWalks"/> walk strides more, a run's at pace <paramref name="walkRate"/>.
    /// </summary>
    auto StopMetresFrom(MCSpriteTree& tree, int32_t state, int32_t step, int32_t extraWalks = 0, float walkRate = 1.0f)
        -> float
    {
        float metres = 0.0f;
        int32_t previous =
            step > 0 ? StopGestureAt(tree, state, step - 1, extraWalks) : StateGesture(state).value_or(-1);

        for (int32_t gesture = StopGestureAt(tree, state, step, extraWalks); gesture != -1;)
        {
            const int32_t next = StopGestureAt(tree, state, ++step, extraWalks);
            // A run's stop's walk strides at the pace planned.
            metres += MetresUntil(tree, gesture, StopStartFrame(tree, previous, gesture),
                                  StopStepFrame(tree, gesture, next)) /
                      (gesture == MCStopGesture::Walk && state == MCStopState::Run ? walkRate : 1.0f);
            previous = gesture;
            gesture = next;
        }

        return metres;
    }
} // namespace

auto MCMechActor::FitStop(std::optional<float> metresLeft) -> bool
{
    if (!MCMechBrakingInForce() || CurrentFrame[MCMechPart::Legs] < 0)
    {
        PlannedStop = false;
        StrideRate = 1.0f;
        return false;
    }

    MCSpriteTree& tree = *MechTree;
    const float legsRate = FrameRate[MCMechPart::Legs] * StrideRate;
    const float frame = static_cast<float>(CurrentFrame[MCMechPart::Legs]) +
                        std::clamp(CurrentTime[MCMechPart::Legs] * legsRate, 0.0f, 1.0f);

    if (PlannedStop && InTransition)
    {
        // Under way: fit the gesture playing to the room its part of the stop has left, until the move is done.
        if (!metresLeft.has_value())
        {
            return false;
        }

        const float own = MetresUntil(tree, CurrentGesture, frame, StopStepFrame(tree, CurrentGesture, NextGesture));
        const float room =
            *metresLeft - StopMetresFrom(tree, CurrentStateGesture, TransitionStep, ExtraWalks, PlannedWalkRate);

        // Still in the stride, with further to go than it can be slowed to fill: walk on (planned again).
        if (TransitionStep == 0 && room > 0.0f && own / room < MinStrideRate)
        {
            CancelPlannedStop();
            return false;
        }

        StrideRate = room > 0.0f ? std::clamp(own / room, MinStrideRate, MaxStrideRate) : MaxStrideRate;
        return false;
    }

    PlannedStop = false;
    ExtraWalks = 0;
    PlannedWalkRate = 1.0f;
    StrideRate = 1.0f;
    const bool walking = CurrentGesture == MCStopGesture::Walk && CurrentStateGesture == MCStopState::Walk;
    const bool running = CurrentGesture == MCStopGesture::Run && CurrentStateGesture == MCStopState::Run;

    if (!metresLeft.has_value() || InTransition || !(walking || running))
    {
        return false;
    }

    // The stop starts where the stride gives way to its first gesture (without the art, it stops dead as the original).
    const int32_t next = MCStopTransition(tree, MCStopState::Stand, CurrentStateGesture, 0, true);

    if (next == -1 || next == MCStopGesture::Stand)
    {
        return false;
    }

    const int32_t until = StopStepFrame(tree, CurrentGesture, next);
    const auto strideFrames = static_cast<int32_t>(tree.Gestures[static_cast<size_t>(CurrentGesture)].NumFrames);
    const float framesLeft = frame <= static_cast<float>(until) ? static_cast<float>(until) - frame
                                                                : static_cast<float>(until + strideFrames) - frame;
    const float speed = MCFrameSpeed(MCStopVelocities(tree, CurrentGesture, true), static_cast<uint32_t>(strideFrames),
                                     CurrentFrame[MCMechPart::Legs]);
    // Port-only (MechBraking): a run's stop that its strides can't fit plays walk strides more, the fewest that
    // fit, each paced as a stride is (at its own pace first).
    const bool walksMore = running;
    constexpr std::array<float, 3> WalkRates{1.0f, MinStrideRate, MaxStrideRate};
    std::optional<MCStridePlan> plan;
    int32_t extraWalks = 0;
    float walkRate = 1.0f;

    for (int32_t extra = 0; !plan.has_value() && extra <= (walksMore ? StopWalksMost : 0); ++extra)
    {
        for (size_t pace = 0; !plan.has_value() && pace < (walksMore ? WalkRates.size() : 1); ++pace)
        {
            plan = MCPlanStride(framesLeft, strideFrames, speed / FrameRate[MCMechPart::Legs],
                                *metresLeft - StopMetresFrom(tree, CurrentStateGesture, 0, extra, WalkRates[pace]));
            extraWalks = extra;
            walkRate = WalkRates[pace];
        }
    }

    if (!plan.has_value())
    {
        return false;
    }

    StrideRate = plan->Rate;

    // The stride that ends in the stop, before the frame it gives way at (a transition doesn't go round past its end).
    if (plan->Strides != 0 || frame > static_cast<float>(until))
    {
        return false;
    }

    PlannedStop = true;
    ExtraWalks = extraWalks;
    PlannedWalkRate = walkRate;
    return true;
}

auto MCMechActor::ClaimMetres() -> std::optional<float>
{
    const bool walking = CurrentGesture == MCStopGesture::Walk && CurrentStateGesture == MCStopState::Walk;
    const bool running = CurrentGesture == MCStopGesture::Run && CurrentStateGesture == MCStopState::Run;

    if (CurrentFrame[MCMechPart::Legs] < 0 || !(walking || running))
    {
        return std::nullopt;
    }

    MCSpriteTree& tree = *MechTree;
    return StopMetresFrom(tree, CurrentStateGesture, 0) +
           std::max(ClaimStrides * MCGestureMetres(tree, CurrentGesture, 0.0f, true), ClaimLeastMetres);
}

auto MCMechActor::StopAndStrides(int32_t state, float strides) -> std::optional<float>
{
    const std::optional<int32_t> gesture = StateGesture(state);

    if (!gesture.has_value() || (state != MCStopState::Walk && state != MCStopState::Run))
    {
        return std::nullopt;
    }

    MCSpriteTree& tree = *MechTree;
    return StopMetresFrom(tree, state, 0) + strides * MCGestureMetres(tree, *gesture, 0.0f, true);
}

auto MCMechActor::CancelPlannedStop() -> bool
{
    if (!PlannedStop || !InTransition || TransitionStep != 0)
    {
        return false;
    }

    InTransition = false;
    GestureGoal = -1;
    NextGesture = -1;
    GestureDone = false;
    PlannedStop = false;
    ExtraWalks = 0;
    PlannedWalkRate = 1.0f;
    StrideRate = 1.0f;
    return true;
}

auto MCMechActor::QuickStop(MCBattleMech& mech) -> void
{
    const bool planned = PlannedStop && InTransition;

    if (!MCMechBrakingInForce() || StopCountdown != 0.0f || CurrentFrame[MCMechPart::Legs] < 0 ||
        static_cast<uint8_t>(mech.Status) == 4 || mech.IsDisabled() != 0 || mech.MoveHeldUp() ||
        (planned && QuickStopped))
    {
        return;
    }

    const int32_t state = CurrentStateGesture;
    const bool striding = !InTransition && !PlayBackwards && GestureGoal < 7 &&
                          ((CurrentGesture == MCStopGesture::Walk && state == MCStopState::Walk) ||
                           (CurrentGesture == MCStopGesture::Run && state == MCStopState::Run));

    if (!planned && !striding)
    {
        return;
    }

    // A planned stop whose move ended while its stride still went (a unit took the move's end after the stop was
    // fitted; on plan the stopping art is under way by then) halts below. In the stopping art it plays on; in a run's
    // run to walk, on to the walk, which then halts.
    if (planned && (PlayBackwards || (CurrentGesture != MCStopGesture::Walk && CurrentGesture != MCStopGesture::Run)))
    {
        return;
    }

    // Not told to STOP: the move ended for a unit in its way (crash avoidance ends it, or takes its end after the
    // stop was fitted). Braking on past there walks into that unit, so it stops where the original stops it.
    if (!QuickStopAsked)
    {
        if (planned)
        {
            EndQuickStop();
        }

        return;
    }

    QuickStopAsked = false;

    MCSpriteTree& tree = *MechTree;
    const auto transition = [&](int32_t step) { return MCStopTransition(tree, MCStopState::Stand, state, step, true); };
    int32_t stopStep = 0;

    while (transition(stopStep) != -1 && transition(stopStep) != MCStopGesture::WalkToStand)
    {
        ++stopStep;
    }

    // The stride on to its next frame drawn as one of the stop's, round its end if need be: the stop goes in there.
    // Without one, or the art, it stops dead, as the original.
    const std::vector<int32_t>& entries = MCStopEntries(tree, CurrentGesture);
    const auto frames = static_cast<int32_t>(entries.size());
    const int32_t from = CurrentFrame[MCMechPart::Legs];
    const float strideSpeed =
        MCFrameSpeed(MCStopVelocities(tree, CurrentGesture, true), static_cast<uint32_t>(frames), from);
    const MCGestureVelocities stopVelocities = MCStopVelocities(tree, MCStopGesture::WalkToStand, true);
    const auto stopFrames = tree.Gestures[static_cast<size_t>(MCStopGesture::WalkToStand)].NumFrames;
    std::optional<int32_t> ahead;

    for (int32_t i = 0; i < frames && from < frames && !ahead.has_value(); ++i)
    {
        const int32_t entry = entries[static_cast<size_t>((from + i) % frames)];

        if (entry >= 0 && MCFrameSpeed(stopVelocities, stopFrames, entry) >= QuickEntryShare * strideSpeed)
        {
            ahead = i;
        }
    }

    const std::optional<int32_t> at =
        ahead.has_value() ? std::optional<int32_t>((from + *ahead) % frames) : std::optional<int32_t>();

    if (!at.has_value() || transition(stopStep) != MCStopGesture::WalkToStand)
    {
        if (planned)
        {
            EndQuickStop();
        }

        return;
    }

    PlannedStop = true;
    ExtraWalks = 0;
    PlannedWalkRate = 1.0f;
    QuickStopped = true;
    GestureGoal = MCStopState::Stand;
    InTransition = true;
    TransitionStep = stopStep;
    NextGesture = MCStopGesture::WalkToStand;
    QuickGiveWay = *at;
    QuickEntry = entries[static_cast<size_t>(*at)];
    QuickLoops = from + *ahead >= frames;
    GestureDone = *ahead == 0;
    StrideRate = MaxStrideRate;
}

auto MCMechActor::EndQuickStop() -> void
{
    PlannedStop = false;
    ExtraWalks = 0;
    PlannedWalkRate = 1.0f;
    QuickStopped = false;
    QuickGiveWay.reset();
    QuickEntry.reset();
    QuickLoops = false;
    StrideRate = 1.0f;
}

auto MCMechActor::CutBrakedStop() -> void
{
    const bool runs = CurrentGesture == MCStopGesture::Run || CurrentGesture == MCStopGesture::RunToWalk;
    CurrentStateGesture = runs ? MCStopState::Run : MCStopState::Walk;
    InTransition = false;
    GestureGoal = -1;
    NextGesture = -1;
    TransitionStep = 0;
    GestureDone = false;
    EndQuickStop();
}

int GHdStops = 0;

auto MCMechActor::HoldStride(const MCBattleMech& mech) -> void
{
    if (GHdStops == 0)
    {
        DrawnStride.reset();
        return;
    }

    // Held as last drawn (render keeps a stride's parts' frames in step); one drawn on already goes on as it was.
    const bool stride = WalkOrRun(CurrentGesture) && !PlayBackwards;

    if (DrawnStride.has_value() || !stride || !mech.MoveHeldUp())
    {
        return;
    }

    MCDrawnStride drawn{CurrentGesture, {}, InCombatMode || CombatModeRaising || CombatModeLowering};
    drawn.MechGesture = MCStopGesture::Stand;

    for (int32_t part = 0; part < MechPartCount; ++part)
    {
        drawn.Frame[part] = static_cast<float>(std::max(CurrentFrame[part], 0));
    }

    DrawnStride = drawn;
}

auto MCMechActor::StepDrawnStride(const MCBattleMech& mech) -> void
{
    const MCVector3D position = mech.Position;
    const float moved =
        LastPosition.has_value()
            ? static_cast<float>(std::hypot(position.X - LastPosition->X, position.Y - LastPosition->Y) *
                                 MetersPerWorldUnit)
            : 0.0f;

    if (moved > 0.0f)
    {
        const float dx = position.X - LastPosition->X;
        const float dy = position.Y - LastPosition->Y;
        const float length = std::hypot(dx, dy);
        MovedWay = std::array<float, 2>{dx / length, dy / length};
    }

    LastPosition = position;

    if (!DrawnStride.has_value())
    {
        return;
    }

    MCDrawnStride& drawn = *DrawnStride;
    const std::optional<int32_t> headsFor = PlayBackwards ? std::nullopt : HeadsFor(CurrentGesture);

    if (GHdStops == 0 || !headsFor.has_value() ||
        (drawn.Gesture == MCStopGesture::Stand && CurrentGesture == MCStopGesture::Stand))
    {
        DrawnStride.reset();
        return;
    }

    // Where the mech left its walk or run for the gesture after (the frame it was last on), for the drawn to leave them
    // there too; dropping to standing (as the original stops) leaves it no frame to go from.
    if (CurrentGesture != drawn.MechGesture && CurrentGesture != MCStopGesture::Stand && WalkOrRun(drawn.MechGesture))
    {
        std::optional<int32_t>& left = drawn.MechGesture == MCStopGesture::Run ? drawn.RunLeftAt : drawn.WalkLeftAt;
        left = left.value_or(drawn.MechFrame);
    }

    drawn.MechGesture = CurrentGesture;
    drawn.MechFrame = CurrentFrame[MCMechPart::Legs];

    // Standing, setting off, or on the way from standing to the stride drawn.
    const std::optional<int32_t> going =
        InTransition && CurrentStateGesture == MCStopState::Stand ? StateGesture(GestureGoal) : std::nullopt;
    const bool restart = CurrentGesture == MCStopGesture::Stand || CurrentGesture == MCStopGesture::StandToWalk ||
                         (going == drawn.Gesture && CurrentGesture != drawn.Gesture);
    const bool drawnStride = WalkOrRun(drawn.Gesture);
    drawn.StillSeconds = restart && moved < StillMetres ? drawn.StillSeconds + FrameLength : 0.0f;
    const bool still = CurrentGesture == MCStopGesture::Stand && moved < StillMetres;
    MCDrawnMode mode = MCDrawnMode::Following;

    if (restart && drawn.Gesture != MCStopGesture::Stand)
    {
        // Settles once still too long or with nowhere to go, and keeps on settling while the mech stands still.
        const bool settles = drawn.StillSeconds > HoldMostSeconds ||
                             (CurrentGesture == MCStopGesture::Stand && !InTransition && !mech.MoveHeldUp()) ||
                             (drawn.Mode == MCDrawnMode::Settling && still);
        mode = settles ? MCDrawnMode::Settling : MCDrawnMode::Held;
    }

    // Settling from further than a moment's steps would walk on the spot: it drops to standing as the original does.
    if (mode == MCDrawnMode::Settling && drawn.Mode != MCDrawnMode::Settling && !SettlesNear(*MechTree, drawn))
    {
        DrawnStride.reset();
        return;
    }

    if (mode == MCDrawnMode::Held && drawn.Mode != MCDrawnMode::Held)
    {
        drawn.WalkLeftAt.reset();
        drawn.RunLeftAt.reset();
    }

    drawn.Mode = mode;
    const MCGestureData& data = MechTree->Gestures[static_cast<size_t>(drawn.Gesture)];
    const auto frames = static_cast<float>(data.NumFrames);
    const float timeStep = std::fabs(data.FrameRate) * FrameLength;
    const float legs = drawn.Frame[MCMechPart::Legs];
    const bool combat = InCombatMode || CombatModeRaising || CombatModeLowering;

    // The gun lowered, the upper body takes the legs' frame (as update has it do).
    if (drawn.UpperInCombat && !combat)
    {
        for (int32_t part = 1; part < MechPartCount; ++part)
        {
            drawn.Frame[part] = legs;
        }
    }

    drawn.UpperInCombat = combat;

    if (!(frames > 0.0f))
    {
        DrawnStride.reset();
        return;
    }

    if (mode == MCDrawnMode::Held)
    {
        // A stride by the ground covered, its frames a metre; between strides on to the next at its own rate.
        const bool byGround = drawnStride && data.StartVelocity > 0.0f;
        const int32_t goal = drawnStride ? drawn.Gesture : HeadsFor(drawn.Gesture).value_or(drawn.Gesture);
        PlayDrawnStride(byGround ? moved * std::fabs(data.FrameRate) / data.StartVelocity : timeStep, goal, false);
        return;
    }

    if (mode == MCDrawnMode::Settling)
    {
        PlayDrawnStride(timeStep * MaxStrideRate, MCStopGesture::Stand, true);
        return;
    }

    // Following: faster than the mech's gestures play, closing on its own once in it the shorter way (a stride round
    // either way): faster behind it, slower ahead of it.
    float step = timeStep * MaxStrideRate * (drawn.Gesture == CurrentGesture ? StrideRate : 1.0f);

    if (drawn.Gesture == CurrentGesture)
    {
        const auto mechFrame = static_cast<float>(CurrentFrame[MCMechPart::Legs]);
        const float behind = drawnStride ? std::remainder(mechFrame - legs, frames) : mechFrame - legs;

        if (std::fabs(behind) < InStepFrames)
        {
            // On it, exactly, so that its frame floors to the mech's (render hands back to it).
            const float onto = std::remainder(mechFrame - legs, frames);

            for (int32_t part = 0; part < MechPartCount; ++part)
            {
                drawn.Frame[part] = std::fmod(drawn.Frame[part] + onto + frames, frames);
            }

            drawn.Frame[MCMechPart::Legs] = mechFrame;
            return;
        }

        step *= behind < 0.0f ? MinStrideRate / MaxStrideRate : 1.0f;
    }

    PlayDrawnStride(step, *headsFor, false);
}

auto MCMechActor::PlayDrawnStride(float frames, int32_t goal, bool settling) -> void
{
    MCDrawnStride& drawn = *DrawnStride;

    for (int32_t pass = 0; pass < MostDrawnPasses && frames > 0.0f; ++pass)
    {
        const int32_t gesture = drawn.Gesture;
        const auto count = static_cast<float>(MechTree->Gestures[static_cast<size_t>(gesture)].NumFrames);
        const bool stride = WalkOrRun(gesture);
        const std::optional<MCDrawnStep> next = NextDrawnStep(*MechTree, gesture, goal);
        const float legs = drawn.Frame[MCMechPart::Legs];

        if (!(count > 0.0f))
        {
            return;
        }

        // Each part on by `by` frames: a stride round, anything else up to its end (its last frame, once there).
        const float last = next.has_value() ? std::nextafter(count, 0.0f) : count - 1.0f;
        const auto advance = [&](float by)
        {
            for (int32_t part = 0; part < MechPartCount; ++part)
            {
                const float frame = drawn.Frame[part] + by;
                drawn.Frame[part] =
                    stride ? std::fmod(std::fmod(frame, count) + count, count) : std::clamp(frame, 0.0f, last);
            }
        };

        if (!next.has_value())
        {
            advance(frames);
            return;
        }

        // Where it gives way (LeaveFrame): a stride forward round to there (settling, the short way round, backwards
        // maybe: SettleSteps), anything else on to it. Settling, a start or a walk speeding up goes back the way it came
        // (SettleBack).
        const std::optional<MCDrawnStep> back = settling ? SettleBack(*MechTree, gesture) : std::nullopt;
        const auto at = static_cast<float>(LeaveFrame(drawn, gesture, *next));
        const float steps = settling && stride ? SettleSteps(legs, at, count) : 0.0f;
        const float toward = back.has_value()     ? legs
                             : settling && stride ? std::fabs(steps)
                             : stride             ? std::fmod(at - legs + count, count)
                                                  : std::max(at - legs, 0.0f);
        const float way = back.has_value() || steps < 0.0f ? -1.0f : 1.0f;
        const MCDrawnStep onTo = back.value_or(*next);

        if (frames < toward)
        {
            advance(frames * way);
            return;
        }

        // On to the next gesture, every part at its start (as update has it).
        frames -= toward;
        drawn.Gesture = onTo.Next;

        for (int32_t part = 0; part < MechPartCount; ++part)
        {
            drawn.Frame[part] = static_cast<float>(onTo.Start);
        }

        if (gesture == MCStopGesture::Walk)
        {
            drawn.WalkLeftAt.reset();
        }
        else if (gesture == MCStopGesture::Run)
        {
            drawn.RunLeftAt.reset();
        }
    }
}

auto MCMechActor::DrawnSettlesNear() const -> bool
{
    return DrawnStride.has_value() && SettlesNear(*MechTree, *DrawnStride);
}

auto MCMechActor::DrawnGesture() const -> int32_t
{
    return DrawnStride.has_value() ? DrawnStride->Gesture : CurrentGesture;
}

auto MCMechActor::DrawnLegsFrame() const -> int32_t
{
    return DrawnStride.has_value() ? static_cast<int32_t>(std::floor(DrawnStride->Frame[MCMechPart::Legs]))
                                   : CurrentFrame[MCMechPart::Legs];
}

auto MCMechActor::LegsAt() const -> float
{
    if (DrawnStride.has_value())
    {
        return DrawnStride->Frame[MCMechPart::Legs];
    }

    const float legsRate = FrameRate[MCMechPart::Legs] * StrideRate;
    const float share = std::clamp(CurrentTime[MCMechPart::Legs] * legsRate, 0.0f, std::nextafter(1.0f, 0.0f));
    return static_cast<float>(std::max(CurrentFrame[MCMechPart::Legs], 0)) + share;
}

auto MCMechActor::PlantedLift(const MCBattleMech& mech) -> std::optional<float>
{
    const int32_t gesture = DrawnGesture();
    const std::optional<float> metres =
        WalkOrRun(gesture) && MovedWay.has_value() && CurrentGesture != GestureJump && !PlayBackwards
            ? MCDrawnStrideMetres(*MechTree, gesture)
            : std::nullopt;
    const std::optional<MCDrawnFeet> feet = metres.has_value() ? mech.DrawnFeet(true) : std::nullopt;

    const MCGestureData& data = MechTree->Gestures[static_cast<size_t>(gesture)];
    const auto count = static_cast<float>(data.NumFrames);

    if (!feet.has_value() || feet->Gesture != gesture || !(count > 0.0f) || !(std::fabs(data.FrameRate) > 0.0f))
    {
        Planted.reset();
        return std::nullopt;
    }

    // The frames since each foot came down, round the gesture; the planted foot is the one down last.
    const float legs = LegsAt();
    const auto since = [&](const MCFootStep& foot)
    { return std::fmod(std::fmod(legs - static_cast<float>(foot.Frame), count) + count, count); };
    const size_t planted = since(feet->Feet[0]) <= since(feet->Feet[1]) ? 0 : 1;
    const MCFootStep& plantedFoot = feet->Feet[planted];
    const MCFootStep& nextFoot = feet->Feet[1 - planted];
    const float until = count - since(nextFoot);

    // Each foot's step put where it was or will be: the ground the mech covers a frame of its legs (fitted to a stop by
    // StrideRate, its speed the gesture's), back or on.
    const float frameUnits = data.StartVelocity / (std::fabs(data.FrameRate) * StrideRate) * WorldUnitsPerMeter;
    const auto stepAt = [&](const MCFootStep& foot, float frames)
    {
        MCVector3D at = mech.FootPoint(foot, feet->Degrees);
        at.X += (*MovedWay)[0] * frames * frameUnits;
        at.Y += (*MovedWay)[1] * frames * frameUnits;
        // Off the map, the mech's own height: no ground to stand on there.
        return TerrainElevationOnMap(at).value_or(mech.Position.Z);
    };

    // A foot just down: the ground under it, where it came down (put back by the ground covered since).
    if (!Planted.has_value() || Planted->Gesture != gesture || Planted->Foot != planted)
    {
        Planted = PlantedFoot{gesture, planted, stepAt(plantedFoot, -since(plantedFoot))};
    }

    const float plantedHeight = Planted->Height;
    const float landing = SmoothStep(1.0f - until / (LandingEaseShare * count));
    const float height = landing > 0.0f ? std::lerp(plantedHeight, stepAt(nextFoot, until), landing) : plantedHeight;
    return height - mech.Position.Z;
}

auto MCMechActor::StepDrawnHeight(const MCBattleMech& mech) -> void
{
    if (GHdStops == 0)
    {
        DrawnLift = 0.0f;
        LiftShare = 0.0f;
        Planted.reset();
        return;
    }

    const std::optional<float> lift = PlantedLift(mech);

    if (lift.has_value())
    {
        WalkLift = *lift;
    }

    const float eased = FrameLength / LiftEaseSeconds;
    LiftShare = std::clamp(LiftShare + (lift.has_value() ? eased : -eased), 0.0f, 1.0f);
    DrawnLift = SmoothStep(LiftShare) * WalkLift;
}

auto MCMechActor::RecalcBounds(MCOptionalRef<MCCamera> view) -> int
{
    if (!view.has_value())
    {
        return 0;
    }

    const MCCamera& cam = view->get();
    const MCVector2D pos = Owner.lock()->GetScreenPos(cam.CameraId - 1);
    LowerRight.Y = pos.Y;
    UpperLeft.X = pos.X;
    UpperLeft.Y = pos.Y;
    LowerRight.X = pos.X;

    // The bounds are taken once, from every part's first frames seen.
    if (!InView)
    {
        for (int32_t i = 0; i < MechPartCount; i++)
        {
            const MCMechPart part = PartOrder[i];

            const std::shared_ptr<MCShape> shape = PartShape[part].lock();

            if (shape == nullptr || shape->FrameList().empty())
            {
                continue;
            }

            const std::span<const uint8_t> shapeTable = shape->FrameList();
            int32_t frame = CurrentFrame[part];

            if (frame < 0)
            {
                frame = 0;
            }

            const int32_t numShapeFrames = VfxShapeCount(shapeTable);

            if (numShapeFrames <= frame)
            {
                frame = numShapeFrames - 1;
            }

            const int32_t minXY = VfxShapeMinxy(shapeTable, frame);

            if (static_cast<float>(minXY >> 16) < ShapeMinX)
            {
                ShapeMinX = static_cast<float>(minXY >> 16);
            }

            if (static_cast<float>(static_cast<int16_t>(minXY)) < ShapeMinY)
            {
                ShapeMinY = static_cast<float>(static_cast<int16_t>(minXY));
            }

            const int32_t size = VfxShapeResolution(shapeTable, frame);

            if (ShapeMaxX < static_cast<float>(size >> 16))
            {
                ShapeMaxX = static_cast<float>(size >> 16);
            }

            if (ShapeMaxY < static_cast<float>(static_cast<int16_t>(size)))
            {
                ShapeMaxY = static_cast<float>(static_cast<int16_t>(size));
            }
        }

        InView = true;
    }

    // Faithful: the top-left offset is added twice.
    UpperLeft.X = ShapeMinX + ShapeMinX + UpperLeft.X;
    UpperLeft.Y = ShapeMinY + ShapeMinY + UpperLeft.Y;
    LowerRight.X = ShapeMaxX + LowerRight.X;
    LowerRight.Y = ShapeMaxY + LowerRight.Y;

    if (0.0f <= LowerRight.X && 0.0f <= LowerRight.Y &&
        UpperLeft.X <= static_cast<float>(static_cast<int32_t>(std::floor(cam.ViewWidth))) &&
        UpperLeft.Y <= static_cast<float>(static_cast<int32_t>(std::floor(cam.ViewHeight))))
    {
        return 1;
    }

    // OB-192 (fixed): the bounds above are taken the first time they're asked for, before any part is drawn, so they
    // stay the default box (25 pixels each way, its top-left counted twice) and a mech came in with much of it in view
    // already. Near the view its parts' own frames are tested as well.
    if (const auto mech = std::static_pointer_cast<MCBattleMech>(Owner.lock());
        NearView(pos, cam) && PartsShowInView(*mech, pos, cam))
    {
        return 1;
    }

    return 0;
}

auto MCMechActor::PartsShowInView(MCBattleMech& mech, MCVector2D place, const MCCamera& view) -> bool
{
    if (MechTree == nullptr)
    {
        return false;
    }

    // As it stands now: the parts it was last drawn with can be another gesture's, or none after a load.
    MCMechParts<int32_t> reverse = ShownReverse;
    MCMechParts<float> rate = FrameRate;
    const MCMechParts<std::shared_ptr<MCShape>> shapes =
        PartShapes(mech, CurrentGesture, UpperGesture(), reverse, rate);

    for (int32_t part = 0; part < MechPartCount; part++)
    {
        if (shapes[part] == nullptr || shapes[part]->FrameList().empty())
        {
            continue;
        }

        const std::span<const uint8_t> shapeTable = shapes[part]->FrameList();
        const MCFrameBounds bounds = MCShapeFrameBounds(shapeTable, MCClampShapeFrame(shapeTable, CurrentFrame[part]));
        // A mirrored frame is drawn flipped about the mech's place.
        const float left = reverse[part] != 0 ? place.X - bounds.MinX - bounds.Width : place.X + bounds.MinX;
        const float top = place.Y + bounds.MinY;

        if (ShowsInView(MCVector2D(left, top), MCVector2D(left + bounds.Width, top + bounds.Height), std::nullopt,
                        view))
        {
            return true;
        }
    }

    return false;
}

auto MCMechActor::PartShapes(MCBattleMech& mech, int32_t legsGesture, int32_t upper, MCMechParts<int32_t>& reverse,
                             MCMechParts<float>& rate) -> MCMechParts<std::shared_ptr<MCShape>>
{
    // The 90-pixel part PAKs, the full size ones (the small ones were the original's zoomed-out mode's).
    constexpr bool largeSprites = true;
    const float torso = TorsoFacing(mech);
    const auto [rotation2, rotation3] = ArmRotations(mech, torso);
    MCMechParts<std::shared_ptr<MCShape>> found;
    found[MCMechPart::Legs] = MechTree->GetGesture(legsGesture, 0, LegsFacing(mech), reverse[MCMechPart::Legs],
                                                   rate[MCMechPart::Legs], largeSprites);
    found[MCMechPart::Torso] =
        MechTree->GetGesture(upper, 1, torso, reverse[MCMechPart::Torso], rate[MCMechPart::Torso], largeSprites);
    // A mirrored arm is drawn from the other arm's sprites (ArmSwapped; OB-179 fixed).
    const bool swapRightArm = ArmSwapped(legsGesture, upper, 3, rotation2);
    const bool swapLeftArm = ArmSwapped(legsGesture, upper, 2, rotation3);

    if (!RightArmGone)
    {
        found[MCMechPart::RightArm] =
            MechTree->GetGesture(upper, swapRightArm ? 3 : 2, rotation2, reverse[MCMechPart::RightArm],
                                 rate[MCMechPart::RightArm], largeSprites);
    }

    if (!LeftArmGone && swapLeftArm)
    {
        found[MCMechPart::LeftArm] = MechTree->GetGesture(upper, 2, rotation3, reverse[MCMechPart::LeftArm],
                                                          rate[MCMechPart::LeftArm], largeSprites);
    }
    else if (!LeftArmGone)
    {
        // Faithful: asked for twice, first with the legs' gesture.
        found[MCMechPart::LeftArm] = MechTree->GetGesture(legsGesture, 3, rotation3, reverse[MCMechPart::LeftArm],
                                                          rate[MCMechPart::LeftArm], largeSprites);
        found[MCMechPart::LeftArm] = MechTree->GetGesture(upper, 3, rotation3, reverse[MCMechPart::LeftArm],
                                                          rate[MCMechPart::LeftArm], largeSprites);
    }

    if (Wrecked)
    {
        found[MCMechPart::Torso].reset();
    }

    return found;
}

auto MCLeftArmDrawnFar(float rotation) -> bool
{
    // OB-284 (fixed): the original took the side from the facing as it was, which the torso's twist and the arm's turn
    // carry past half a turn (a Mad Cat facing the camera, aiming to its right: -180 - 21 - 30 = -231 degrees). Its art
    // is the facing taken round (129, the other side's), so the arm on the near side was drawn behind the torso and the
    // far one over it.
    constexpr float FullTurn = 360.0f;
    return std::remainder(rotation, FullTurn) < 0.0f;
}

auto MCLeftArmFar(const MCVector3D& left, const MCDrawnFacing& facing) -> std::optional<bool>
{
    // The camera looks down 1 in the square root of 2: this much of the way to it is level, and this much up.
    constexpr float Level = 0.816497f;
    constexpr float Up = 0.577350f;
    constexpr float Clear = 0.05f;
    const float turn = std::fabs(facing.Degrees) * std::numbers::pi_v<float> / 180.0f;
    const float nearer = Level * (left.X * std::sin(turn) + left.Y * std::cos(turn)) + Up * left.Z;

    // So written that a place that isn't a number says neither.
    if (!(std::fabs(nearer) >= Clear))
    {
        return std::nullopt;
    }

    return facing.Mirrored == (nearer > 0.0f);
}

auto MCFindJumpFrames(std::span<const float> heights) -> MCJumpFrames
{
    // From the bottom of the crouch to the top of the climb.
    MCJumpFrames frames;
    bool descended = false;
    bool climbing = false;

    for (int32_t i = 0; i < static_cast<int32_t>(heights.size()); i++)
    {
        const float change = i != 0 ? heights[i] - heights[i - 1] : 0.0f;

        if (change < 0.0 && !descended)
        {
            descended = true;
        }

        if (change >= 0.0 && !climbing && descended)
        {
            climbing = true;
            frames.LiftOff = i;
        }

        if (change < 0.0 && climbing)
        {
            frames.TouchDown = i;
            break;
        }
    }

    return frames;
}

auto CalcRotation(float rotation, int32_t numRotations) -> int32_t
{
    double degrees = rotation;

    if (degrees > 180.0)
    {
        degrees -= 360.0;
    }
    else if (degrees < -180.0)
    {
        degrees += 360.0;
    }

    if (degrees < 0.0)
    {
        degrees += 360.0;
    }

    int32_t index = static_cast<int16_t>(
        static_cast<int32_t>(std::floor(degrees * static_cast<double>(numRotations + 1) * (1.0 / 360.0))));

    if (index > 0x1f)
    {
        index = 0x1f;
    }

    return index;
}

auto MCMechActor::FrameHeights() const -> std::span<const float>
{
    if (HeightsGesture < 0)
    {
        return {};
    }

    return GestureHeights(*Owner.lock(), HeightsGesture);
}

auto MCMechActor::FrameHeight(int32_t frame) const -> float
{
    const std::span<const float> heights = FrameHeights();

    if (heights.empty())
    {
        return 0.0f;
    }

    return heights[std::min(static_cast<size_t>(std::max(frame, 0)), heights.size() - 1)];
}

auto MCMechActor::StepJump() -> void
{
    if (LiftOffFrame <= CurrentFrame[MCMechPart::Legs])
    {
        JumpVelocity = JumpSpeed;
        Airborne = true;
    }

    if (TouchDownFrame <= CurrentFrame[MCMechPart::Legs] && Airborne)
    {
        JumpVelocity = 0.0f;
        Airborne = false;
    }
}

auto MCMechActor::EndTurn() -> void
{
    if (CurrentGesture == GestureJump && !FrameHeights().empty())
    {
        StepJump();
    }

    // Walking and running: a mirrored part runs half a cycle off the part it follows, so the stride alternates; an
    // unmirrored one keeps in step with it. By the mech's own facing: which drawing shows may follow late (HDTurns).
    const auto mech = std::static_pointer_cast<MCBattleMech>(Owner.lock());
    const bool strides = MCStrideGesture(CurrentGesture) && UpperGesture() == CurrentGesture;
    const auto facing = static_cast<float>(MCActorFacing(*mech));
    const float torso = facing + mech->TorsoRotation;
    const auto [rightArm, leftArm] = ArmRotations(*mech, torso);
    const auto endPart = [&](MCMechPart part, int32_t treePart, float rotation)
    {
        const std::optional<MCGesturePacket> shown = MechTree->GesturePacket(UpperGesture(), treePart, rotation);

        // A part with no art isn't drawn, and keeps its frame.
        if (!shown.has_value() || !MechTree->HasPartArt(*shown))
        {
            return;
        }

        if (strides)
        {
            FollowStride(*MechTree, CurrentFrame, part, CurrentGesture, shown->Reverse, PlayBackwards);
        }

        CurrentFrame[part] = std::max(CurrentFrame[part], 0);
    };

    endPart(MCMechPart::Legs, 0, facing);

    if (!Wrecked)
    {
        endPart(MCMechPart::Torso, 1, torso);
    }

    if (!RightArmGone)
    {
        endPart(MCMechPart::RightArm, ArmSwapped(CurrentGesture, UpperGesture(), 3, rightArm) ? 3 : 2, rightArm);
    }

    if (!LeftArmGone)
    {
        endPart(MCMechPart::LeftArm, ArmSwapped(CurrentGesture, UpperGesture(), 2, leftArm) ? 2 : 3, leftArm);
    }
}

auto MCMechActor::RenderJump() -> void
{
    if (FrameHeights().empty())
    {
        return;
    }

    // The original also turns i and j by 45 degrees here, then drops them.
    const auto mech = std::static_pointer_cast<MCBattleMech>(Owner.lock());
    const MCFrameOfRef frame = mech->GetFrame();

    if (CurrentGesture != GestureJump)
    {
        return;
    }

    const int32_t frameNum = CurrentFrame[MCMechPart::Legs];
    const float height = FrameHeight(frameNum) * OutlineHeightScale;

    // Project the mech raised along its up axis by the jump height.
    const MCVector3D offset(frame.K.X * height, frame.K.Y * height, frame.K.Z * height);
    const MCVector3D position = mech->GetPosition();
    const MCVector3D raised(position.X + offset.X, position.Y + offset.Y, position.Z + offset.Z);
    const MCCamera& cam = *Eye();
    const MCVector3D camPosition = cam.Position;
    const MCVector3D relative(raised.X - camPosition.X, raised.Y - camPosition.Y, raised.Z - camPosition.Z);
    const float y = ((relative.X * cam.SinAngle + cam.HalfHeight) - relative.Y * cam.SinAngle) - relative.Z;
    ScreenPos.X = relative.Y * cam.CosAngle + relative.X * cam.CosAngle + cam.HalfWidth;
    const float x = ScreenPos.X;
    UpperLeft.X = ScreenPos.X;
    LowerRight.X = x;
    ScreenPos.Y = y;
    UpperLeft.Y = y;
    LowerRight.Y = y;
    UpperLeft.X = ShapeMinX + ShapeMinX + x;
    UpperLeft.Y = ShapeMinY + ShapeMinY + y;
    LowerRight.X = ShapeMaxX + x;
    LowerRight.Y = ShapeMaxY + y;
}

int GHdTurns = 0;
int GHdSmoothPlace = 0;

auto MCEaseFacing(float shown, float facing, float maxTurn, float lagMost) -> float
{
    constexpr float Round = 360.0f;
    constexpr float Half = 180.0f;
    const auto wrap = [](float degrees) { return degrees - Round * std::floor((degrees + Half) / Round); };
    const float gap = wrap(facing - shown);
    const float turned = std::clamp(gap, -maxTurn, maxTurn);
    return wrap(facing - std::clamp(gap - turned, -lagMost, lagMost));
}

namespace
{
    /// <summary>Port-only: whether mechs are drawn where they are (HDSmoothMotion, or HDSmoothPlace alone).</summary>
    bool SmoothPlaced()
    {
        return GHdSmoothMotion != 0 || GHdSmoothPlace != 0;
    }

    /// <summary>
    /// Port-only (HDSmoothPlace): with it on, how far past the whole window pixel MCVfxElement rounds it down to a part
    /// drawn at <paramref name="at"/> lies (0 to 1, across and down); none with it off.
    /// </summary>
    std::optional<std::array<float, 2>> SmoothPlace(const MCVector2D& at)
    {
        if (!SmoothPlaced())
        {
            return std::nullopt;
        }

        return std::array{at.X - std::floor(at.X), at.Y - std::floor(at.Y)};
    }

    /// <summary>
    /// The float error a frame time's sum may carry: a step of the legs' in-betweens is taken this much early, so 60 a
    /// second lands on each step's start rather than just short of it.
    /// </summary>
    constexpr float LegsStepSlack = 1e-3f;

    /// <summary>A frame's box round its hot spot: its first column and row, and those past its last.</summary>
    struct FrameBox
    {
        float MinX = 0.0f;
        float MinY = 0.0f;
        float MaxX = 0.0f;
        float MaxY = 0.0f;
    };

    /// <summary>
    /// The box of frame <paramref name="frame"/> of <paramref name="table"/>, <paramref name="mirrored"/> about the hot
    /// spot (spanning -xMax..-xMin, as AGShapeTransform draws it); none for an empty frame.
    /// </summary>
    std::optional<FrameBox> BoxOf(std::span<const uint8_t> table, int32_t frame, bool mirrored)
    {
        const MCFrameBounds bounds = MCShapeFrameBounds(table, frame);

        if (bounds.Width <= 0.0f || bounds.Height <= 0.0f)
        {
            return std::nullopt;
        }

        const float minX = mirrored ? -(bounds.MinX + bounds.Width - 1.0f) : bounds.MinX;
        return FrameBox{minX, bounds.MinY, minX + bounds.Width, bounds.MinY + bounds.Height};
    }

    /// <summary>The box round both <paramref name="a"/> and <paramref name="b"/>.</summary>
    FrameBox Together(const FrameBox& a, const FrameBox& b)
    {
        return {std::min(a.MinX, b.MinX), std::min(a.MinY, b.MinY), std::max(a.MaxX, b.MaxX), std::max(a.MaxY, b.MaxY)};
    }

    /// <summary>Where an in-between over <paramref name="box"/> lies round the frame boxed by <paramref name="own"/>.</summary>
    MCInBetweenBounds BoundsRound(const FrameBox& own, const FrameBox& box)
    {
        return {static_cast<int32_t>(own.MinX - box.MinX), static_cast<int32_t>(own.MinY - box.MinY),
                static_cast<int32_t>(box.MaxX - box.MinX), static_cast<int32_t>(box.MaxY - box.MinY)};
    }
} // namespace

auto MCLegsStepOf(int32_t frame, int32_t frames, int32_t drawn, float share, bool backwards, bool loops)
    -> std::optional<MCLegsStep>
{
    if (frames < 2 || drawn < 1 || frame < 0 || frame >= frames)
    {
        return std::nullopt;
    }

    const int32_t step =
        std::clamp(static_cast<int32_t>(std::floor(share * static_cast<float>(LegsInBetweenSteps) + LegsStepSlack)), 0,
                   LegsInBetweenSteps - 1);

    if (step == 0)
    {
        return std::nullopt;
    }

    const auto shown = [&](int32_t at) -> std::optional<int32_t>
    {
        if (at >= 0 && at < frames)
        {
            return at;
        }

        return loops ? std::optional((at % frames + frames) % frames) : std::nullopt;
    };

    // Some art draws fewer frames than its gesture plays (Thor's and Hunchback's limp, a frame short): a frame past its
    // last shows its last, so the step is between the frames shown, and none while the art holds its last. Some draws
    // more (the Mad Cat's walk, 27 of legs90/10's 28, which the Vulture plays whole): the loop's step round from the
    // last played to the first is its wrap, not the art's next frame's.
    const bool artGoesOn = drawn > frames;
    const auto drawnStep = [&](int32_t from, int32_t to, int32_t at, bool round) -> std::optional<MCLegsStep>
    {
        const int32_t fromShown = std::min(from, drawn - 1);
        const int32_t toShown = std::min(to, drawn - 1);
        return fromShown != toShown ? std::optional(MCLegsStep{fromShown, toShown, at, round && artGoesOn})
                                    : std::nullopt;
    };

    if (backwards)
    {
        const std::optional<int32_t> from = shown(frame - 1);
        return from.has_value() ? drawnStep(*from, frame, LegsInBetweenSteps - step, frame == 0) : std::nullopt;
    }

    const std::optional<int32_t> to = shown(frame + 1);
    return to.has_value() ? drawnStep(frame, *to, step, frame == frames - 1) : std::nullopt;
}

auto MCMechActor::LegsStepNow(int32_t frame, int32_t frames, int32_t drawn) const -> std::optional<MCLegsStep>
{
    // Port-only (MechBraking): at the rate the legs play (Update's legsRate).
    const float rate = FrameRate[MCMechPart::Legs] * StrideRate;

    if (SingleStepMode != 0 || GestureDone || LyingStill || !(rate > 0.0f))
    {
        return std::nullopt;
    }

    // The legs loop but in a transition, where past either end the next gesture's frame comes next (Update).
    return MCLegsStepOf(frame, frames, drawn, CurrentTime[MCMechPart::Legs] * rate, PlayBackwards, !InTransition);
}

auto MCMechActor::LegsInBetween(int32_t gesture, int32_t frameNow, float facing, const MCShape& legs, bool asPlayed)
    -> MCLegsDrawn
{
    DrawnLegs = MechTree->DrawnFacing(gesture, 0, facing);
    DrawnLegsGesture = gesture;
    const std::span<const uint8_t> table = legs.FrameList();
    const int32_t frame = MCClampShapeFrame(table, frameNow);

    if (!MCHdArt::BattlefieldDrawn() || !DrawnLegs.has_value())
    {
        return {frame, std::nullopt};
    }

    // HDTurns: the turn middle, and the shape of the facing it is halfway to.
    std::optional<MCTurnMiddle> middle = GHdTurns != 0 ? MechTree->TurnMiddle(gesture, facing) : std::nullopt;
    std::shared_ptr<MCShape> toward;

    if (middle.has_value())
    {
        int32_t reverse = 0;
        float frameRate = 0.0f;
        toward = MechTree->GetGesture(gesture, 0, middle->TowardRotation, reverse, frameRate, true);

        if (toward == nullptr)
        {
            middle.reset();
        }
    }

    const auto frames = static_cast<int32_t>(MechTree->Gestures[gesture].NumFrames);

    // The box frame at draws over: its own, or with the turn middle's neighbour (in a stride, a mirrored neighbour leads
    // with the other leg: its frame half a cycle on leads with this one's, as tools/upscale/make_turn_middles.py pairs
    // them).
    const auto boxOf = [&](int32_t at) -> std::optional<FrameBox>
    {
        const std::optional<FrameBox> own = BoxOf(table, at, false);

        if (!own.has_value() || !middle.has_value())
        {
            return own;
        }

        // Half a cycle of the art's frames, as the maker pairs them (a tree may play fewer).
        const int32_t drawnToward = VfxShapeCount(toward->FrameList());
        const bool halfOn = middle->TowardMirrored && MCStrideGesture(gesture) && drawnToward > 0;
        const int32_t towardFrame =
            MCClampShapeFrame(toward->FrameList(), halfOn ? (at + drawnToward / 2) % drawnToward : at);
        const std::optional<FrameBox> other = BoxOf(toward->FrameList(), towardFrame, middle->TowardMirrored);
        return other.has_value() ? std::optional(Together(*own, *other)) : std::nullopt;
    };

    // The pack's in-between of frame at named step over box, if it has it.
    const auto found = [&](int32_t at, int32_t next, int32_t step, const FrameBox& box) -> std::optional<MCInBetween>
    {
        const std::optional<FrameBox> own = BoxOf(table, at, false);

        if (!own.has_value())
        {
            return std::nullopt;
        }

        const MCInBetweenBounds bounds = BoundsRound(*own, box);

        if (MCHdArt::Find(table, at, bounds.Width, bounds.Height, step) == nullptr)
        {
            return std::nullopt;
        }

        if (middle.has_value())
        {
            DrawnLegs->Degrees = middle->Degrees;
        }

        return MCInBetween{at, next, step, bounds};
    };

    // On the way to the next frame: the in-between over both frames' boxes (or their turn middles'). Only where the GPU
    // draws the pack's frames: drawn by the CPU, the frame itself (played backwards, not the one before it). Stepped by
    // the frame as played, between the frames the art draws (never past its last: the frame there would be read from
    // beyond the table).
    const bool gpuDraws = MCRenderer::GpuDrawing() == MCGpuDrawing::On;

    if (const std::optional<MCLegsStep> step =
            asPlayed && gpuDraws ? LegsStepNow(frameNow, frames, VfxShapeCount(table)) : std::nullopt;
        step.has_value())
    {
        const std::optional<FrameBox> from = boxOf(step->From);
        const std::optional<FrameBox> to = boxOf(step->To);

        if (from.has_value() && to.has_value())
        {
            const int32_t name =
                step->Named(middle.has_value() ? TurnBetweenStep(middle->Step, step->Step) : step->Step);

            if (const std::optional<MCInBetween> between = found(step->From, step->To, name, Together(*from, *to));
                between.has_value())
            {
                return {step->From, between};
            }
        }
    }

    if (!middle.has_value())
    {
        return {frame, std::nullopt};
    }

    const std::optional<FrameBox> box = boxOf(frame);
    return {frame, box.has_value() ? found(frame, frame, middle->Step, *box) : std::nullopt};
}

auto MCMechActor::DrawnFacing(MCBattleMech& mech) const -> float
{
    return GHdTurns != 0 && TurnedFacing.has_value() ? *TurnedFacing : static_cast<float>(MCActorFacing(mech));
}

auto MCMechActor::LegsFacing(MCBattleMech& mech) const -> float
{
    return GHdTurns != 0 && LegsRotation.has_value() ? *LegsRotation : DrawnFacing(mech);
}

auto MCMechActor::TorsoFacing(MCBattleMech& mech) const -> float
{
    return GHdTurns != 0 && UpperRotation.has_value() ? *UpperRotation : DrawnFacing(mech) + mech.TorsoRotation;
}

auto MCMechActor::UpperGesture() const -> int32_t
{
    return UpperGestureOver(CurrentGesture);
}

auto MCMechActor::UpperGestureOver(int32_t legs) const -> int32_t
{
    return InCombatMode ? GestureCombat : (CombatModeRaising || CombatModeLowering) ? GestureCombatChange : legs;
}

auto MCMechActor::GunArmDrawn(MCBattleMech& mech, bool left) const -> std::optional<MCGunArm>
{
    // The slots are named from the front: the mech's left arm (the tree's part 2) is drawn in the right arm's.
    const MCMechPart slot = left ? MCMechPart::RightArm : MCMechPart::LeftArm;
    const auto other = static_cast<int32_t>(left ? MCMechPart::LeftArm : MCMechPart::RightArm);
    const int32_t upper = UpperGesture();

    if (MechTree == nullptr || upper == CurrentGesture || (left ? RightArmGone : LeftArmGone))
    {
        return std::nullopt;
    }

    const auto [leftTurn, rightTurn] = ArmRotations(mech, TorsoFacing(mech));
    const float turn = left ? leftTurn : rightTurn;
    // Mirrored arms trade drawings, as PartShapes has them.
    const int32_t part = ArmSwapped(CurrentGesture, upper, other, turn) ? other : static_cast<int32_t>(slot);
    const std::optional<MCGesturePacket> shown = MechTree->GesturePacket(upper, part, turn);

    if (!shown.has_value() || shown->Facings < 2 || !MechTree->HasPartArt(*shown))
    {
        return std::nullopt;
    }

    // Its drawings go evenly round from straight ahead, to straight back where the other way is their mirror.
    constexpr float FullTurn = 360.0f;
    const float step = shown->Mirrored ? FullTurn * 0.5f / static_cast<float>(shown->Facings - 1)
                                       : FullTurn / static_cast<float>(shown->Facings);
    const float degrees = static_cast<float>(shown->Packet - shown->FirstPacket) * step;
    const int32_t last = static_cast<int32_t>(MechTree->Gestures[GestureCombatChange].NumFrames) - 1;
    const bool level = InCombatMode || last < 1;
    MCGunArm arm;
    arm.Raised =
        level ? 1.0f : std::clamp(static_cast<float>(CurrentFrame[slot]) / static_cast<float>(last), 0.0f, 1.0f);
    arm.Degrees = shown->Reverse ? -degrees : degrees;
    arm.Lift =
        DrawnLift +
        (CurrentGesture == GestureJump ? FrameHeight(CurrentFrame[MCMechPart::Legs]) * OutlineHeightScale : 0.0f);
    return arm;
}

auto MCMechActor::UpperStrideFrame() const -> int32_t
{
    const int32_t legsFrame = CurrentFrame[MCMechPart::Legs];

    if (!MCStrideGesture(CurrentGesture) || CurrentGesture == MCLimpGesture)
    {
        return legsFrame;
    }

    const MCGestureData& data = MechTree->Gestures[CurrentGesture];
    const bool halfOff = StrideHalfOff(data) && Reverse[MCMechPart::Legs] != 0;
    return halfOff ? HalfStrideBack(data.NumFrames, legsFrame, PlayBackwards) : legsFrame;
}

auto MCMechActor::ArmRotations(const MCBattleMech& mech, float torso) -> std::pair<float, float>
{
    return {torso + mech.LeftArmRotation, torso + mech.RightArmRotation};
}

auto MCMechActor::PartsBackToFront(float leftArmRotation) const -> std::array<MCMechPart, MechPartCount>
{
    // Legs first, then the arm on the far side, the torso and the near arm.
    return MCPartsBackToFront(CurrentGesture == GestureFall || MCLeftArmDrawnFar(leftArmRotation));
}

auto MCMechActor::LeftSideDown(const MCBattleMech& mech) const -> std::optional<MCVector3D>
{
    // Getting up, the original's order is right already, and the Masakari's hot spots are the wrong way round.
    if (!MCKnockedDown(CurrentGesture) || CurrentGesture == GestureGetUp || MechTree == nullptr ||
        static_cast<size_t>(CurrentGesture) >= MechTree->Gestures.size())
    {
        return std::nullopt;
    }

    // The hot spots have a frame or two fewer than the art; further apart, they are another mech's (two of 1998's types
    // are drawn with one mech's art and have another's hot spots).
    constexpr int32_t MostFramesApart = 2;
    const auto& type = mech.TypeAs<MCBattleMechType>();
    const uint32_t packet = GetHotSpotIndex(static_cast<uint32_t>(CurrentGesture));
    const auto frames = static_cast<int32_t>(MechTree->Gestures[CurrentGesture].NumFrames);
    const int32_t spotFrames =
        packet < type.NumFramesPerHotSpot.size() ? static_cast<int32_t>(type.NumFramesPerHotSpot[packet]) : 0;

    if (spotFrames < 2 || std::abs(frames - spotFrames) > MostFramesApart)
    {
        return std::nullopt;
    }

    const int32_t frame = std::clamp(CurrentFrame[MCMechPart::Torso], 0, spotFrames - 1);

    if (CurrentGesture == GestureFall)
    {
        const std::optional<MCVector3D> first = type.LeftSide(packet, 0);
        const std::optional<MCVector3D> last = type.LeftSide(packet, spotFrames - 1);

        if (first.has_value() && last.has_value() && first->X > 0.0f && last->X > 0.0f)
        {
            // The Turkina's hot spots stay as they were while its art rolls over, its left side up: turned evenly over.
            const float turn =
                std::numbers::pi_v<float> * static_cast<float>(frame) / static_cast<float>(spotFrames - 1);
            return MCVector3D(std::cos(turn), 0.0f, std::sin(turn));
        }
    }

    return type.LeftSide(packet, frame);
}

auto MCMechActor::PartsDrawn(const MCBattleMech& mech, float leftArmRotation) const
    -> std::array<MCMechPart, MechPartCount>
{
    // OB-330 (fixed): the original drew a mech rolling over with the RightArm part last whichever way it lay, and one falling
    // by its facing alone, as if it stood: the arm under a mech on its side was drawn over it. Its hot spots say which
    // arm is up. Drawn only: the parts are still stepped in the original's order (PartOrder).
    // An arm's facing, not the torso's: the two are mirrored by flags of their own (ArmSwapped).
    constexpr int32_t ArmPart = 2;
    const std::optional<MCVector3D> left = LeftSideDown(mech);
    std::optional<MCDrawnFacing> facing =
        left.has_value() ? MechTree->DrawnFacing(CurrentGesture, ArmPart, leftArmRotation) : std::nullopt;

    if (!facing.has_value())
    {
        return PartsBackToFront(leftArmRotation);
    }

    // The facing's way is given as the start of what shows it, a little short of it.
    constexpr float DownFacingStep = 45.0f;
    facing->Degrees = std::round(facing->Degrees / DownFacingStep) * DownFacingStep;
    const std::optional<bool> leftFar = MCLeftArmFar(*left, *facing);
    return leftFar.has_value() ? MCPartsBackToFront(*leftFar) : PartsBackToFront(leftArmRotation);
}

auto MCMechActor::ArmSwapped(int32_t legsGesture, int32_t upper, int32_t otherPart, float rotation) const -> bool
{
    const std::optional<MCGesturePacket> packet = MechTree->GesturePacket(upper, otherPart, rotation);
    return MechTree->Gestures[legsGesture].ArmSymmetrical != 0 && packet.has_value() && packet->Reverse;
}

auto MCMechActor::ForEachPartDrawn(MCBattleMech& mech, int32_t legs, int32_t upper,
                                   const std::function<void(int32_t, int32_t, float)>& part) const -> void
{
    ForEachPartAt(mech, legs, upper, LegsFacing(mech), TorsoFacing(mech), part);
}

auto MCMechActor::ForEachPartAt(MCBattleMech& mech, int32_t legs, int32_t upper, float legsFacing, float torsoFacing,
                                const std::function<void(int32_t, int32_t, float)>& part) const -> void
{
    const auto isGesture = [&](int32_t gesture)
    { return gesture >= 0 && static_cast<size_t>(gesture) < MechTree->Gestures.size(); };

    if (MechTree == nullptr || !isGesture(legs) || !isGesture(upper))
    {
        return;
    }

    const auto [rotation2, rotation3] = ArmRotations(mech, torsoFacing);
    part(legs, 0, legsFacing);

    if (!Wrecked)
    {
        part(upper, 1, torsoFacing);
    }

    if (!RightArmGone)
    {
        part(upper, ArmSwapped(legs, upper, 3, rotation2) ? 3 : 2, rotation2);
    }

    if (!LeftArmGone)
    {
        part(upper, ArmSwapped(legs, upper, 2, rotation3) ? 2 : 3, rotation3);
    }
}

auto MCMechActor::DrawnPackets() -> std::vector<MCGesturePacket>
{
    const auto mech = std::static_pointer_cast<MCBattleMech>(Owner.lock());
    std::vector<MCGesturePacket> packets;

    if (mech == nullptr || MechTree == nullptr)
    {
        return packets;
    }

    ForEachPartDrawn(*mech, CurrentGesture, UpperGesture(),
                     [&](int32_t gesture, int32_t part, float rotation)
                     {
                         if (const std::optional<MCGesturePacket> where =
                                 MechTree->GesturePacket(gesture, part, rotation))
                         {
                             packets.push_back(*where);
                         }
                     });
    return packets;
}

auto MCMechActor::ReadAhead() -> void
{
    const auto mech = std::static_pointer_cast<MCBattleMech>(Owner.lock());

    if (mech == nullptr || MechTree == nullptr)
    {
        return;
    }

    std::vector<MCHdArt::PacketAhead> soon;
    std::vector<MCHdArt::PacketAhead> later;

    // Each part's packets with the legs in gesture legs and the upper parts in upper, and with turns the facings either
    // side, to be read as as (the tree asks each once, unless asked again more urgently).
    const auto add = [&](int32_t legs, int32_t upper, bool turns, std::vector<MCHdArt::PacketAhead>& packets,
                         MCHdArt::ReadAs as, std::optional<MCGestureStart> start = std::nullopt)
    {
        ForEachPartDrawn(*mech, legs, upper, [&](int32_t gesture, int32_t part, float rotation)
                         { MechTree->PacketsAhead(gesture, part, rotation, turns, packets, start, as); });
    };

    // Port-only (SPEC-first-use.md: a turn's frames by its direction): where its move turns it next, its first steps'
    // first of all, then whole after what's drawn now. Asked before the rest, as an ask is made once and these may be
    // wanted sooner than a set; not asked at all while off.
    const bool movesAhead = MCHdArt::MovesAheadOn();
    std::vector<MCHdArt::PacketAhead> moveStarts;
    std::vector<MCHdArt::PacketAhead> moveSoon;
    std::vector<MCHdArt::PacketAhead> moveOpening;
    const MCMovesAsked moves =
        movesAhead ? MovesAhead(*mech, moveStarts, moveSoon, later, moveOpening) : MCMovesAsked{};

    // Port-only (SPEC-first-use.md): a gesture to come as a set, whole at the part's facing, and the frames it starts on
    // sooner at the facings either side too (its last with fromEnd: one played backwards): one starts drawing the
    // frame it's chosen, often a facing on from the one asked for (the canyon's force raising every torso and arm at
    // once), and a set may not be read by then.
    std::vector<MCHdArt::PacketAhead> heads;
    const auto addLater = [&](int32_t legs, int32_t upper, bool fromEnd = false)
    {
        add(legs, upper, false, later, MCHdArt::ReadAs::Set);
        add(legs, upper, true, heads, MCHdArt::ReadAs::Soon, MCGestureStart{NextFirstFrames, fromEnd});
    };

    // Port-only (SPEC-first-use.md: what comes next where a turn takes it): the frames the next gesture starts on, at
    // the part's facing and those a turn comes to. A mech sent off turns as it plays its transition (its legs a facing in
    // about 30 ms, the torso and arms faster as they turn to its aim too), and the next gesture starts at the facing it
    // has turned to by then, at the frame the hand-over gives it (a walk after the stand to walk part way through):
    // asked only where it's drawn now, that one's first frames are read the frame they're drawn. Read as Starts with the
    // moves' read-ahead (moveStarts), else as Soon (below).
    std::vector<MCHdArt::PacketAhead> starts;
    const MCHdArt::ReadAs startsAs = movesAhead ? MCHdArt::ReadAs::Starts : MCHdArt::ReadAs::Soon;

    // A start, and with a stride gesture (a walk or run) its mirrored parts' too, which run half a cycle off the parts
    // they follow (the stride rule, FollowStride): at a mirrored facing a walk's legs start half way round. A
    // stride is a cycle, so a start near its last frame goes on from its first.
    const auto addStart = [&](int32_t legs, int32_t upper, const MCGestureStart& start)
    {
        add(legs, upper, true, starts, startsAs, start);

        if (legs < 0 || static_cast<size_t>(legs) >= MechTree->Gestures.size() || !MCStrideGesture(legs))
        {
            return;
        }

        const MCGestureData& data = MechTree->Gestures[static_cast<size_t>(legs)];
        const auto frames = static_cast<int32_t>(data.NumFrames);

        if (frames <= 0)
        {
            return;
        }

        const int32_t count = std::clamp(start.Count, 0, frames);
        const int32_t first = start.FromEnd ? frames - count : std::clamp(start.First, 0, frames - 1);
        const auto onFromFirst = [&](int32_t from)
        {
            if (from + count > frames)
            {
                add(legs, upper, true, starts, startsAs, MCGestureStart{count});
            }
        };

        onFromFirst(first);

        // A limp's mirrored parts keep in step (OB-299).
        if (!StrideHalfOff(data) || legs == MCLimpGesture)
        {
            return;
        }

        const int32_t half = HalfStrideOn(data.NumFrames, first, start.FromEnd);
        add(legs, upper, true, starts, startsAs, MCGestureStart{count, false, half});
        onFromFirst(half);
    };

    // Port-only (HDStops): a stride drawn on its own (held while the move is held up, settling, or following the mech's
    // gestures back) draws its own gesture and frame, as Render takes them, not the mech's: from the frame it's on, then
    // whole, at the facings a turn comes to too (a held walk taken up again where it was left, at the facing the mech
    // has turned to meanwhile). Soon, ahead of the mech's own gesture, which isn't drawn meanwhile.
    if (DrawnStride.has_value())
    {
        const bool combat = InCombatMode || CombatModeRaising || CombatModeLowering;
        const int32_t drawnUpper = combat ? UpperGesture() : DrawnStride->Gesture;
        addStart(DrawnStride->Gesture, drawnUpper, MCGestureStart{NextFirstFrames, false, DrawnLegsFrame()});
        add(DrawnStride->Gesture, drawnUpper, true, soon, MCHdArt::ReadAs::Soon);
    }

    // Soon: the gestures drawn now, at their facing and those a turn comes to, and the one a transition plays next (a
    // jump's by where they're drawn when MovesAhead asked for them).
    if (!(moves.Jump && CurrentGesture == GestureJump))
    {
        add(CurrentGesture, UpperGesture(), true, soon, MCHdArt::ReadAs::Soon);
    }

    if (InTransition && !(moves.Jump && NextGesture == GestureJump))
    {
        add(NextGesture, UpperGestureOver(NextGesture), false, soon, MCHdArt::ReadAs::Soon);
        addStart(NextGesture, UpperGestureOver(NextGesture), NextGestureStart());
    }

    // Later, as sets: a move's first gesture from standing, walking or running to either of the others, and the upper
    // parts raised for combat or lowered from it.
    if (!InTransition && CurrentStateGesture >= MCStopState::Stand && CurrentStateGesture <= MCStopState::Run)
    {
        for (const int32_t goal : {MCStopState::Stand, MCStopState::Walk, MCStopState::Run})
        {
            if (goal != CurrentStateGesture && goal != moves.FirstSteps)
            {
                const int32_t first = MCStopTransition(*MechTree, goal, CurrentStateGesture, 0, MCMechBrakingInForce());
                addLater(first, UpperGestureOver(first));
            }
        }
    }

    // The gun raised plays the change from its start, lowered from its end (Update, on CombatModeChanged); as it's
    // raised, the gun up from its first frame next (Update), at the facing the torso has turned to by then.
    if (!CombatModeRaising && !CombatModeLowering)
    {
        addLater(CurrentGesture, GestureCombatChange, InCombatMode);

        if (!InCombatMode)
        {
            addLater(CurrentGesture, GestureCombat);
        }
    }
    else if (CombatModeRaising)
    {
        add(CurrentGesture, GestureCombat, true, starts, startsAs, MCGestureStart{NextFirstFrames});
    }

    // The readers' settings only when there are some, as they're read under the readers' lock.
    if (!heads.empty() || !starts.empty())
    {
        const MCHdArt::ReaderSettings settings = MCHdArt::GetReaderSettings();

        if (settings.FirstFramesSoon)
        {
            soon.insert(soon.end(), heads.begin(), heads.end());
        }

        // A few frames each, and the hand-over may draw them the next frame: ahead of every mech's whole packets as
        // starts, or first in this one's.
        if (settings.NextStartsAhead)
        {
            std::vector<MCHdArt::PacketAhead>& first = movesAhead ? moveStarts : soon;
            first.insert(first.begin(), starts.begin(), starts.end());
        }
    }

    soon.insert(soon.end(), moveSoon.begin(), moveSoon.end());
    MCHdArt::ReadPacketsAhead(moveStarts, MCHdArt::ReadAs::Starts);
    MCHdArt::ReadPacketsAhead(soon, MCHdArt::ReadAs::Soon);
    MCHdArt::ReadPacketsAhead(later, MCHdArt::ReadAs::Set);
    MCHdArt::ReadPacketsAhead(moveOpening, MCHdArt::ReadAs::Opening);
}

auto MCMechActor::MovesAhead(MCBattleMech& mech, std::vector<MCHdArt::PacketAhead>& starts,
                             std::vector<MCHdArt::PacketAhead>& soon, std::vector<MCHdArt::PacketAhead>& later,
                             std::vector<MCHdArt::PacketAhead>& opening) -> MCMovesAsked
{
    MCMovesAsked asked;

    const MCMoveAhead ahead = mech.MoveAhead();

    // With no pilot it never moves again.
    if (ahead.Goal == 0)
    {
        return asked;
    }

    // The player's side's mechs: those the player moves and jumps. Of the others, a jump to come alone: its first frame
    // follows the stand it stops in by a few refreshes, too late to read it then (two at 240 Hz, 27 Dec).
    const bool players = HomeTeam() != nullptr && mech.GetAlignment() == HomeTeam()->Alignment;

    if (!players && !ahead.Landing.has_value())
    {
        return asked;
    }

    const float legsNow = LegsFacing(mech);
    // The torso keeps its turn from the legs as they turn.
    const float torsoTurn = TorsoFacing(mech) - legsNow;

    // Each part's packet of the legs in gesture legs facing legsFacing and the upper parts in upper turned with them,
    // with turns the facings either side too.
    // Each list is read as its kind (ReadAhead), which the tree asks each packet once as, unless asked again more
    // urgently (a first step's as its move starts).
    const auto at = [&](int32_t legs, int32_t upper, float legsFacing, bool turns,
                        std::vector<MCHdArt::PacketAhead>& packets, std::optional<MCGestureStart> start = std::nullopt)
    {
        const MCHdArt::ReadAs as = &packets == &starts    ? MCHdArt::ReadAs::Starts
                                   : &packets == &soon    ? MCHdArt::ReadAs::Soon
                                   : &packets == &opening ? MCHdArt::ReadAs::Opening
                                                          : MCHdArt::ReadAs::Set;
        ForEachPartAt(mech, legs, upper, legsFacing, legsFacing + torsoTurn,
                      [&](int32_t gesture, int32_t part, float rotation)
                      { MechTree->PacketsAhead(gesture, part, rotation, turns, packets, start, as); });
    };

    const MCGestureStart firstFrames{NextFirstFrames};

    // The gestures the transition from state to goal plays, in turn.
    const auto transition = [&](int32_t goal, int32_t state)
    {
        std::vector<int32_t> gestures;

        for (int32_t step = 0; step < TransitionRow; ++step)
        {
            const int32_t gesture = MCStopTransition(*MechTree, goal, state, step, MCMechBrakingInForce());

            if (gesture < 0)
            {
                break;
            }

            gestures.push_back(gesture);
        }

        return gestures;
    };

    // The legs' way to the path's next turn: each facing it passes, along the path's facings up to and with the first
    // that turns it (a turn in place to the path, or the next corner), and the seconds before it turns there. Walking,
    // a mech turns 720 degrees a second: a corner's facings are drawn a few frames each. None for another side's mech.
    std::vector<float> way;
    float turnsIn = 0.0f;
    float facing = legsNow;

    for (size_t step = 0; players && step < ahead.Facings.size(); ++step)
    {
        const float next = ahead.Facings[step];
        const std::vector<float> turn = TurnWay(facing, next);
        way.insert(way.end(), turn.begin(), turn.end());
        facing = next;

        if (turn.size() > 1 || std::fabs(std::remainder(next - legsNow, TurnDegrees)) >= TurnStepDegrees)
        {
            turnsIn = ahead.Seconds[step];
            break;
        }
    }

    // Standing with nowhere to go yet (as a mission opens): what it asks for it may never be sent to do.
    const bool nowhereYet =
        !InTransition && CurrentStateGesture == MCStopState::Stand && way.empty() && !ahead.Landing.has_value();

    if (!InTransition && CurrentStateGesture == MCStopState::Stand && !way.empty())
    {
        // A move to come from standing: it turns in place first, a facing or two a step, the stand drawn from the frame
        // it's on at each facing it passes; where the turn ends, the move's first gesture from its start, at the facings
        // either side its first frames, and what follows it whole.
        const MCGestureStart standing{NextFirstFrames, false, std::max(CurrentFrame[MCMechPart::Legs], 0)};

        for (const float on : way)
        {
            at(CurrentGesture, UpperGesture(), on, false, starts, standing);
        }

        const std::vector<int32_t> first = transition(ahead.Goal, MCStopState::Stand);
        asked.FirstSteps = ahead.Goal;

        if (!first.empty())
        {
            at(first.front(), UpperGestureOver(first.front()), way.back(), false, starts);
            at(first.front(), UpperGestureOver(first.front()), way.back(), true, starts, firstFrames);
        }

        for (size_t gesture = 1; gesture < first.size(); ++gesture)
        {
            at(first[gesture], UpperGestureOver(first[gesture]), way.back(), false, soon);
        }
    }
    else if (nowhereYet)
    {
        // Standing with nowhere to go yet (as a mission opens): its first steps whichever way it's sent, at every facing
        // its parts are drawn at: the stand from the frame it's on, and the first frames of its move's first gesture,
        // forward (a walk or a run, as its orders say) or back (a reverse, as it backs off from a target), from the frame
        // the hand-over starts each on. Its order's own asks have the rest in as it turns.
        const MCGestureStart standing{NextFirstFrames, false, std::max(CurrentFrame[MCMechPart::Legs], 0)};
        asked.FirstSteps = ahead.Goal;

        if (const MCOpeningAsked state{CurrentGesture, UpperGesture(), standing.First, ahead.Goal,
                                       static_cast<int32_t>(std::lround(torsoTurn / TurnStepDegrees))};
            OpeningAsked != state)
        {
            OpeningAsked = state;
            std::vector<std::pair<int32_t, MCGestureStart>> setOffs;

            for (const int32_t goal : {ahead.Goal, MCGestureGoal::Reverse})
            {
                if (const std::vector<int32_t> first = transition(goal, MCStopState::Stand); !first.empty())
                {
                    MCGestureStart start =
                        HandOverDirection(*MechTree, first.front(), first.size() > 1 ? first[1] : -1);
                    start.Count = OpeningStepFrames;
                    setOffs.emplace_back(first.front(), start);
                }
            }

            for (int32_t step = 1; step <= TurnSteps; ++step)
            {
                const float on = -HalfTurnDegrees + static_cast<float>(step) * TurnStepDegrees;
                at(CurrentGesture, UpperGesture(), on, false, opening, standing);

                for (const auto& [gesture, start] : setOffs)
                {
                    at(gesture, UpperGestureOver(gesture), on, false, opening, start);
                }
            }
        }
    }
    else if (!way.empty() && turnsIn <= CornerAheadSeconds)
    {
        // Moving to a corner near now (or turning as a transition plays): at each facing on its way, whole, the gesture
        // it walks there, the one a transition plays next once it's played.
        const int32_t gesture = InTransition ? NextGesture : CurrentGesture;

        for (const float on : way)
        {
            at(gesture, UpperGestureOver(gesture), on, false, soon);
        }
    }

    // A jump: it doesn't turn on the ground, but turns in the air toward where it lands.
    // A jump's frames by where they're drawn: those to its lift-off (as SetJumpParameters finds it) where it takes off;
    // from there, a few as it turns at each facing on its way; and the rest where it lands and at the facings either
    // side, which it may sway about.
    const bool jumps = static_cast<size_t>(GestureJump) < MechTree->Gestures.size() &&
                       (ahead.Landing.has_value() || mech.CanJump() != 0);
    const auto jumpFrames =
        jumps ? static_cast<int32_t>(MechTree->Gestures[static_cast<size_t>(GestureJump)].NumFrames) : 0;
    const std::span<const float> heights = jumps ? GestureHeights(mech, GestureJump) : std::span<const float>{};
    const int32_t liftOff =
        heights.empty()
            ? 0
            : MCFindJumpFrames(heights.first(std::min(heights.size(), static_cast<size_t>(std::max(jumpFrames, 0)))))
                  .LiftOff;
    // To its lift-off and a turn's worth past it, where it takes off.
    const MCGestureStart toLiftOff{liftOff + JumpTurnFrames};

    if (ahead.Landing.has_value() && jumps)
    {
        asked.Jump = true;
        // In the air, from the facing it takes off at, in the order they're drawn: a few frames from its lift-off at each
        // facing it turns through, and its first in the air where it lands (and either side), first; then the landing's
        // rest.
        const auto air = [&](float from)
        {
            const std::vector<float> turn = TurnWay(from, *ahead.Landing);

            for (size_t on = 0; on + 1 < turn.size(); ++on)
            {
                at(GestureJump, UpperGestureOver(GestureJump), turn[on], false, starts,
                   MCGestureStart{JumpTurnFrames, false, liftOff});
            }

            at(GestureJump, UpperGestureOver(GestureJump), *ahead.Landing, true, starts,
               MCGestureStart{LandingFirstFrames, false, liftOff});
            at(GestureJump, UpperGestureOver(GestureJump), *ahead.Landing, true, soon,
               MCGestureStart{std::max(jumpFrames - liftOff, 0), false, liftOff});
        };

        // Where it takes off: the jump to its lift-off and a turn's worth past it, first.
        const auto takingOff = [&](float takeOff)
        { at(GestureJump, UpperGestureOver(GestureJump), takeOff, false, starts, toLiftOff); };

        // On the path: the gestures into it where it takes off (where its path's last step before the jump faces),
        // their first frames first, then the jump.
        if (!InJump && !JumpSetup)
        {
            const float takeOff = ahead.Facings.empty() ? legsNow : ahead.Facings.back();
            const int32_t state = ahead.Facings.empty() ? CurrentStateGesture : ahead.Goal;

            for (const int32_t gesture : transition(MCGestureGoal::Jump, state))
            {
                if (gesture == GestureJump)
                {
                    takingOff(takeOff);
                    continue;
                }

                at(gesture, UpperGestureOver(gesture), takeOff, false, starts, firstFrames);
                at(gesture, UpperGestureOver(gesture), takeOff, false, soon);
            }

            air(takeOff);
        }

        // Under way (set up from its order, it may not have played a frame of it yet): until it's in the air, the jump
        // where it stands, and in it the frames it draws next as it faces now (one the view comes to there had none asked
        // for yet); then the jump in the air, and where it lands what follows the landing: the stand, its move's
        // first gestures from there, and the falls its piloting check may end it in (MCBattleMech's PilotingCheck: the
        // pilot's jumping roll, harder with a leg or the gyro hurt), their first frames at the landing's facing and those
        // either side, the falls whole as sets.
        else
        {
            if (!Airborne)
            {
                takingOff(legsNow);
            }
            else
            {
                at(GestureJump, UpperGestureOver(GestureJump), legsNow, false, starts,
                   MCGestureStart{JumpTurnFrames, false, std::max(CurrentFrame[MCMechPart::Legs], 0)});
            }

            air(legsNow);

            at(GestureStand, UpperGestureOver(GestureStand), *ahead.Landing, true, starts, firstFrames);

            if (const std::vector<int32_t> first = transition(ahead.Goal, MCStopState::Stand); !first.empty())
            {
                at(first.front(), UpperGestureOver(first.front()), *ahead.Landing, true, starts, firstFrames);
            }

            for (const int32_t goal : {MCGestureGoal::FallForward, MCGestureGoal::FallBackward})
            {
                for (const int32_t gesture : transition(goal, MCStopState::Stand))
                {
                    at(gesture, UpperGestureOver(gesture), *ahead.Landing, true, starts, firstFrames);
                    at(gesture, UpperGestureOver(gesture), *ahead.Landing, false, later);
                }
            }
        }
    }

    // Any of the player's side's that can jump, standing, walking or running: the first frames of the first gesture into
    // a jump from there (the jump's to its lift-off), at its facing and those either side (a jump ordered takes off where
    // the mech faces). Standing with nowhere to go yet, with its first steps: a jump is one way it may be sent.
    else if (jumps && !InTransition && CurrentStateGesture >= MCStopState::Stand &&
             CurrentStateGesture <= MCStopState::Run)
    {
        if (const std::vector<int32_t> into = transition(MCGestureGoal::Jump, CurrentStateGesture); !into.empty())
        {
            at(into.front(), UpperGestureOver(into.front()), legsNow, true, nowhereYet ? opening : soon,
               into.front() == GestureJump ? toLiftOff : firstFrames);
        }
    }

    return asked;
}

auto MCMechActor::TransitionGesture(int32_t goal, int32_t step) const -> int32_t
{
    // Port-only (MechBraking): a planned stop's extra walk strides.
    return goal == MCStopState::Stand && PlannedStop && ExtraWalks > 0
               ? StopGestureAt(*MechTree, CurrentStateGesture, step, ExtraWalks)
               : MCStopTransition(*MechTree, goal, CurrentStateGesture, step, TransitionBrakes(goal));
}

auto MCMechActor::TransitionBrakes(int32_t goal) const -> bool
{
    return goal == MCStopState::Stand ? PlannedStop : MCMechBrakingInForce();
}

auto MCMechActor::NextGestureStart() const -> MCGestureStart
{
    const MCSpriteTree& tree = *MechTree;

    if (NextGesture < 0 || static_cast<size_t>(NextGesture) >= tree.Gestures.size())
    {
        return MCGestureStart{NextFirstFrames};
    }

    const int32_t after = TransitionGesture(GestureGoal, TransitionStep + 1);
    // As Update hands over: a run into the walk by the one made for a tree without a run to walk drawn goes on at its walk
    // frame.
    const std::optional<MCMadeRunToWalk> madeCut =
        CurrentGesture == MCStopGesture::Run && NextGesture == MCStopGesture::Walk
            ? MCRunToWalkMade(*MechTree, TransitionBrakes(GestureGoal))
            : std::nullopt;
    MCGestureStart start = HandOverDirection(tree, NextGesture, after);
    start.Count = NextFirstFrames;

    // A special frame starts it there, played either way: the frames from it on, or back from it.
    if (const std::optional<int32_t> special = SpecialStart(tree, CurrentGesture, NextGesture, madeCut))
    {
        start.First = start.FromEnd ? std::max(0, *special - (NextFirstFrames - 1)) : *special;
        start.FromEnd = false;
    }

    return start;
}

auto MCMechActor::Render(int32_t depthFixup) -> int32_t
{
    const auto mech = std::static_pointer_cast<MCBattleMech>(Owner.lock());
    ScreenPos = mech->GetScreenPos(Eye()->CameraId - 1);
    const float x = ScreenPos.X;
    const float y = ScreenPos.Y;
    RenderJump();

    // Port-only (HDSmoothPlace): the parts drawn where the mech is, ScreenPos moved by what the original's projection
    // rounded off (MCBattleMech::OnScreen's ProjectToScreen; not a jump, which RenderJump places by the camera).
    MCVector2D placed = ScreenPos;

    if (SmoothPlaced() && CurrentGesture != GestureJump && UseOldProject == 0 && Terrain() != nullptr)
    {
        const MCVector3D position = mech->GetPosition();
        const MCVector2D exact = MCTerrain::ProjectTerrainUnrounded(position);
        const MCVector2D rounded = MCTerrain::ProjectTerrain(position);
        placed.X += exact.X - rounded.X;
        placed.Y += exact.Y - rounded.Y;
    }

    // Port-only (HDStops): drawn at the height of the ground its planted foot stands on (StepDrawnHeight).
    const float lift = DrawnLift;
    placed.Y -= lift;
    DrawnShift = MCVector2D(placed.X - ScreenPos.X, placed.Y - ScreenPos.Y);

    const float facing = DrawnFacing(*mech);

    // The torso and arms play the combat gestures while the gun is up or moving.
    const bool combatAnim = InCombatMode || CombatModeRaising || CombatModeLowering;
    const int32_t upperGesture = UpperGesture();

    MCMechParts<int32_t> shownFrame = CurrentFrame;
    MCMechParts<float> shownRate = FrameRate;
    const MCMechParts<std::shared_ptr<MCShape>> shapes =
        PartShapes(*mech, CurrentGesture, upperGesture, ShownReverse, shownRate);
    const std::array<MCMechPart, MechPartCount> order =
        PartsDrawn(*mech, ArmRotations(*mech, TorsoFacing(*mech)).second);

    for (int32_t part = 0; part < MechPartCount; part++)
    {
        PartShape[part] = shapes[part];
    }

    // Port-only (HDStops): the stride drawn on, by the legs and (but in the gun pose) the upper body; each part as drawn
    // in drawnShape, drawnFrame and drawnReverse.
    MCMechParts<std::shared_ptr<MCShape>> drawnShape = shapes;
    MCMechParts<int32_t> drawnFrame{};
    MCMechParts<int32_t> drawnReverse = ShownReverse;
    MCMechParts<int32_t> heldFrame{};
    const auto held = [&](MCMechPart part)
    { return DrawnStride.has_value() && (part == MCMechPart::Legs || !combatAnim); };

    if (DrawnStride.has_value())
    {
        MCMechParts<float> rate = FrameRate;
        const MCMechParts<std::shared_ptr<MCShape>> stride = PartShapes(
            *mech, DrawnStride->Gesture, combatAnim ? upperGesture : DrawnStride->Gesture, drawnReverse, rate);

        for (int32_t part = 0; part < MechPartCount; part++)
        {
            heldFrame[part] = static_cast<int32_t>(std::floor(DrawnStride->Frame[part]));

            if (held(static_cast<MCMechPart>(part)))
            {
                drawnShape[part] = stride[part];
            }
        }
    }

    // The shadow, one of 32 facings. Port-only (sun shadows): with HD art drawn by the GPU, the mech casts its parts'
    // own shadow instead, the sun's way (added once the parts' frames are known, below), when the pack has every part (a
    // mech it lacks, a mod's, keeps the blob) and the sun casts any (at night, the blob).
    const bool sunShadow = MCSceneLights::SunCasts() && MCHdArt::Active() &&
                           MCRenderer::GpuDrawing() == MCGpuDrawing::On &&
                           std::ranges::all_of(drawnShape, [](const auto& shape)
                                               { return shape == nullptr || MCHdArt::Attached(shape->FrameList()); });
    const auto shadowDepth = static_cast<int16_t>(static_cast<int32_t>(std::floor(static_cast<double>(-y))));
    ElementList().OpenGroup(shadowDepth, true);

    if (!sunShadow)
    {
        auto& shadow = ElementList().Make<MCVfxElement>(SpriteManager()->MechShadow(0), x, y,
                                                        CalcRotation(facing, 0x20), 0, std::nullopt, 0);

        ElementList().Add(shadow);
    }

    const auto partsDepth = static_cast<int16_t>(
        static_cast<int32_t>(std::floor(static_cast<double>(static_cast<float>(depthFixup) - ScreenPos.Y))));
    ElementList().OpenGroup(partsDepth, true);
    // Port-only (HD lighting's headlights): the parts stand on the mech's feet.
    const std::optional<float> feet =
        MCSceneLights::FeetRow(*this, mech->Position).transform([&](float row) { return row - lift; });
    // Port-only (HD art): the legs' in-between as drawn (a turn middle, or on the way to the next frame), which their sun
    // shadow casts too.
    std::optional<MCInBetween> legsMiddle;
    // OB-299 (fixed): how far each part is drawn from its own place (a limp's, beside mirrored ones).
    MCMechParts<MCVector2D> shift{};
    const auto partsRow = static_cast<int16_t>(static_cast<int32_t>(std::floor(static_cast<double>(-placed.Y))));

    for (int32_t i = 0; i < MechPartCount; i++)
    {
        const MCMechPart part = order[i];

        if (shapes[part] == nullptr)
        {
            continue;
        }

        std::optional<MCColorTable> fadeTable;

        if (FadeTableIndex != -1 && FadeTableIndex >= 0)
        {
            fadeTable = GamePalette().GetFadeTable(FadeTableIndex);
        }

        // Its stride's steps by the drawing shown (port-only, HDTurns: maybe not yet its facing's, EndTurn).
        if (MCStrideGesture(CurrentGesture) && !combatAnim)
        {
            FollowStride(*MechTree, shownFrame, part, CurrentGesture, ShownReverse[part] != 0, PlayBackwards);
        }

        shownFrame[part] = std::max(shownFrame[part], 0);
        drawnFrame[part] = shownFrame[part];

        // Port-only (HDStops): the stride drawn on keeps its parts' steps by the same rule.
        if (held(part))
        {
            if (!combatAnim && MCStrideGesture(DrawnStride->Gesture))
            {
                FollowStride(*MechTree, heldFrame, part, DrawnStride->Gesture, drawnReverse[part] != 0, false);
            }

            DrawnStride->Frame[part] += static_cast<float>(heldFrame[part]) - std::floor(DrawnStride->Frame[part]);
            drawnFrame[part] = heldFrame[part];

            // Its stride plays again, in step with it: hand back to it.
            if (part == MCMechPart::Legs && CurrentGesture == DrawnStride->Gesture &&
                drawnFrame[part] == shownFrame[part])
            {
                DrawnStride.reset();
            }
        }
        else
        {
            drawnShape[part] = shapes[part];
            drawnReverse[part] = ShownReverse[part];
        }

        if (drawnShape[part] == nullptr)
        {
            continue;
        }

        // OB-301 (fixed): the Centurion's arms have its body drawn in them, over its torso's, which shows round them where
        // it is mirrored: a second helmet behind its own, and shoulders beside them.
        if (part == MCMechPart::Torso && drawnReverse[part] != 0 &&
            (shapes[MCMechPart::RightArm] != nullptr || shapes[MCMechPart::LeftArm] != nullptr) &&
            MechTree->ArmsHoldBody())
        {
            drawnShape[part].reset();
            continue;
        }

        // Port-only (HD art): the legs as the pack's in-between, a turn middle or the way to the next frame (drawn as
        // they play, the frame before when played backwards).
        if (part == MCMechPart::Legs)
        {
            const bool asPlayed = drawnShape[part] == shapes[part] && drawnFrame[part] == shownFrame[part];
            const MCLegsDrawn legs =
                LegsInBetween(DrawnGesture(), drawnFrame[part], LegsFacing(*mech), *drawnShape[part], asPlayed);
            drawnFrame[part] = legs.Frame;
            legsMiddle = legs.InBetween;
        }

        const bool arm = part == MCMechPart::RightArm || part == MCMechPart::LeftArm;

        if (part != MCMechPart::Legs && (held(part) ? DrawnStride->Gesture : upperGesture) == MCLimpGesture &&
            drawnReverse[part] == 0)
        {
            // The tree's part 2 is the left arm's sprites, which the right arm is drawn from, and 3 the right's.
            const int32_t treePart = part == MCMechPart::Torso ? 1 : part == MCMechPart::RightArm ? 2 : 3;
            const MCVector2D moved = MechTree->LimpShift(treePart, TorsoFacing(*mech), drawnFrame[part]);
            // To part of a pixel where parts are placed so: whole ones made a slowly swaying arm shudder.
            shift[part] = SmoothPlaced() ? moved : MCVector2D(std::round(moved.X), std::round(moved.Y));
        }

        const MCVector2D at(placed.X + shift[part].X, placed.Y + shift[part].Y);
        auto& element = ElementList().Make<MCVfxElement>(drawnShape[part]->FrameList(), at.X, at.Y, drawnFrame[part],
                                                         drawnReverse[part], fadeTable, 1);
        // OB-299: a moved part keeps its place in the parts' order, which the group sorts by how high each is drawn.
        element.Depth = partsRow;
        element.Feet = feet;
        element.SubPixel = SmoothPlace(at);

        if (part == MCMechPart::Legs)
        {
            element.InBetween = legsMiddle;
        }
        else if (arm)
        {
            // Named first: GCC takes no braces assigned to a conditional. (From Lukas-tek-no-logic's Linux build, pull
            // request 7.)
            MCDrawnArm& drawn = part == MCMechPart::RightArm ? DrawnRightArm : DrawnLeftArm;
            drawn = {drawnShape[part], drawnFrame[part], drawnReverse[part]};
        }

        ElementList().Add(element);
    }

    // Port-only (sun shadows): the parts' shadow, on the ground before any unit or object is drawn; then on with the
    // parts' group.
    if (sunShadow)
    {
        ElementList().OpenGroup(MCSceneLights::ShadowDepth, false);
        const MCSceneLights::MCLighting lighting = MCSceneLights::ShownLighting();

        for (int32_t i = 0; i < MechPartCount; i++)
        {
            const MCMechPart part = order[i];

            if (shapes[part] == nullptr || drawnShape[part] == nullptr)
            {
                continue;
            }

            // An arm drawn lower by its shift casts as much nearer the feet.
            const MCVector2D at(placed.X + shift[part].X - lighting.SunShadowRight * shift[part].Y,
                                placed.Y + lighting.SunShadowUp * shift[part].Y);
            auto& element = ElementList().Make<MCVfxElement>(drawnShape[part]->FrameList(), at.X, at.Y,
                                                             drawnFrame[part], drawnReverse[part], std::nullopt, 1);
            element.SunShadow = true;
            element.SubPixel = SmoothPlace(at);

            if (part == MCMechPart::Legs)
            {
                element.InBetween = legsMiddle;
            }

            ElementList().Add(element);
        }

        ElementList().OpenGroup(partsDepth, true);
    }

    // Port-only (HD weather): the parts as drawn, which the rain lands on and drips off.
    std::array<MCSceneLights::MCSunShadowPart, MechPartCount> wetParts{};
    size_t wetCount = 0;

    for (int32_t i = 0; i < MechPartCount; i++)
    {
        const MCMechPart part = order[i];

        if (shapes[part] != nullptr && drawnShape[part] != nullptr)
        {
            wetParts[wetCount++] = {drawnShape[part]->FrameList(),
                                    ScreenPos.X + shift[part].X,
                                    ScreenPos.Y + shift[part].Y,
                                    drawnFrame[part],
                                    drawnReverse[part],
                                    1};
        }
    }

    MCWeather::AddUnit(std::span(wetParts.data(), wetCount), mech->Position, ScreenPos.X, ScreenPos.Y, partsDepth);

    // Port-only (Redux HD): fading out, withdrawn (MCMover::FadedLeaving), it has no marks and shines no light.
    if (mech->HasWithdrawn())
    {
        return 0;
    }

    // Selection: -1 and 1 draw the bars; 3 white brackets; anything else the alignment's brackets.
    const int32_t selected = mech->Selected;
    bool attackerBars = true;

    if (selected == -1 || selected == 1)
    {
        DrawBars();
        attackerBars = false;
    }
    else if (selected == 3)
    {
        RecalcBounds(EyeRef());
        DrawSelectBrackets(0xf8);
    }
    else if (selected != 0)
    {
        RecalcBounds(EyeRef());
        const std::shared_ptr<MCBattleMech>& obj = mech;
        const int32_t alignment = obj->GetAlignment();

        if (alignment == -1)
        {
            DrawSelectBrackets(0xfd);
        }
        else if (alignment == 0)
        {
            DrawSelectBrackets(0xfe);
        }
        else if (alignment == 1)
        {
            DrawSelectBrackets(obj->GetAlignment() == HomeTeam()->Alignment ? 0xfc : 0xfb);
        }
    }

    if (attackerBars && mech->GetNumAttackers() > 0)
    {
        RecalcBounds(EyeRef());
        DrawBars();
    }

    // Port-only (HD lighting): the mech casts shadows from the lights by it, and at night, while it runs, shines its
    // headlight from its cockpit, turned with its torso, unless its LIGHTS are off (mission/MCNightLights.h). (HD
    // particles): it wades through water.
    MCSceneLights::AddCaster(*this, mech->Position);

    if (MCNightLights::Shines(*mech))
    {
        MCSceneLights::AddHeadlight(*this, mech->Position, mech->GetFrame(), mech->TorsoRotation,
                                    mech->CockpitPosition(), depthFixup);
    }

    MCParticles::AddMover(MCAddressKey::Of(*this), mech->Position, ShapeMaxX * 0.5f);

    if (Highlighting)
    {
        if (HighlightTime > 0.0f)
        {
            HighlightTime -= FrameLength;
            DrawSelectBox(0xfc);
            return 0;
        }

        Highlighted = true;
    }

    return 0;
}

auto MCMechActor::TurnArtAround(MCBattleMech& mech) -> void
{
    TurnAround(mech);
    TurnedFacing = static_cast<float>(MCActorFacing(mech));
    LegsRotation.reset();
    UpperRotation.reset();
}

auto MCMechActor::Update() -> int32_t
{
    const auto mech = std::static_pointer_cast<MCBattleMech>(Owner.lock());
    const std::shared_ptr<MCSpriteTree> tree = MechTree;
    GoalPending = false;

    // Port-only (HDTurns): the facing drawn follows the mech's.
    const auto ownFacing = static_cast<float>(MCActorFacing(*mech));
    TurnedFacing = GHdTurns != 0 && TurnedFacing.has_value()
                       ? MCEaseFacing(*TurnedFacing, ownFacing, TurnEaseRate * FrameLength, TurnLagMost)
                       : ownFacing;
    // The legs and torso show their drawings nearest it (the torso's turned with it), each held a little past halfway to
    // the next.
    const bool held = GHdTurns != 0 && tree != nullptr;
    LegsRotation = held ? std::optional(tree->ShownRotation(CurrentGesture, 0, *TurnedFacing, LegsRotation,
                                                            MCHdArt::Active(), TurnHoldPast))
                        : std::nullopt;
    UpperRotation = held ? std::optional(tree->ShownRotation(UpperGesture(), 1, *TurnedFacing + mech->TorsoRotation,
                                                             UpperRotation, false, TurnHoldPast))
                         : std::nullopt;

    // Port-only (MechBraking): a move ended without warning brakes through the stopping art, or halts.
    QuickStop(*mech);

    // Moving with nowhere to go: stand. Port-only (HDStops): drawn holding its stride while its move is held up.
    if (CheckStop())
    {
        HoldStride(*mech);
        CurrentGesture = GestureStand;
        CurrentStateGesture = 1;

        if (static_cast<uint8_t>(mech->Status) != 4)
        {
            GestureGoal = -1;
            NextGesture = -1;
            InTransition = false;

            if (mech->IsDisabled() == 0)
            {
                mech->Status = 0;
            }
        }
    }

    // Start the transition to the goal: the table lists the gestures from the state to it. Port-only (MechBraking): a
    // planned stop, and a run slowing to a walk, through the stopping art (MCStopTransition).
    int32_t goal = GestureGoal;
    const auto braking = [&] { return TransitionBrakes(goal); };
    const auto transition = [&](int32_t step) { return TransitionGesture(goal, step); };

    if (goal != -1 && !InTransition && NextGesture == -1)
    {
        InTransition = true;
        TransitionStep = 0;
        NextGesture = transition(0);

        if (NextGesture == -1)
        {
            GestureGoal = -1;
            InTransition = false;
        }

        goal = GestureGoal;
        GestureDone = false;

        if (goal > 6)
        {
            GestureDone = true;
        }
    }

    // Port-only (Redux HD): the picture of one that has withdrawn (MCMover::FadedLeaving) ends in the gesture it's in: the
    // next one may turn the unit about, or fire its jump jets.
    if (InTransition && GestureDone && !mech->HasWithdrawn())
    {
        // The last gesture played out: on to the next one. Port-only (MechBraking): a run into the walk by the one made
        // for a tree without a run to walk drawn goes on at its walk frame.
        const std::optional<MCMadeRunToWalk> madeCut =
            CurrentGesture == MCStopGesture::Run && NextGesture == MCStopGesture::Walk
                ? MCRunToWalkMade(*tree, braking())
                : std::nullopt;
        const int32_t prevGesture = CurrentGesture;
        CurrentGesture = NextGesture;
        TransitionStep++;
        NextGesture = transition(TransitionStep);

        if (NextGesture == -1)
        {
            // Arrived.
            CurrentStateGesture = goal;

            if (goal == 6)
            {
                CurrentStateGesture = 1;
            }

            GestureGoal = -1;
            InTransition = false;
            PlannedStop = false;
            ExtraWalks = 0;
            PlannedWalkRate = 1.0f;
            QuickStopped = false;
            StrideRate = 1.0f;

            if (mech->IsDisabled() == 0)
            {
                if (CurrentStateGesture == 1 && static_cast<uint8_t>(mech->Status) != 4)
                {
                    mech->Status = 0;
                }
                else if (CurrentStateGesture == 0)
                {
                    mech->Status = 5;
                }
            }
        }

        // The gesture plays backwards from its end when the next one is its reverse result, or, the last, when its frame
        // rate is negative.
        const MCGestureStart direction = HandOverDirection(*tree, CurrentGesture, NextGesture);
        int32_t startFrame = direction.First;
        PlayBackwards = direction.FromEnd;
        HeightsGesture = -1;
        uint32_t gesture = static_cast<uint32_t>(CurrentGesture);

        if (Wrecked && gesture != 0x17 && gesture != 0x18)
        {
            InTransition = false;
            GestureDone = false;
            GestureGoal = -1;
            CurrentGesture = static_cast<int32_t>((gesture & 1) + 0x17);
        }

        const MCMechSpecialInfo& info = tree->SpecialInfo;
        // The special frames a gesture starts at, per gesture (-1: none).
        auto setSpecialStart = [this](uint32_t frame)
        {
            if (frame != NoFrame)
            {
                FallStartPending = 1;
                FallStartFrame = static_cast<int32_t>(frame);
            }
        };

        auto clearCombat = [this]()
        {
            CombatModeChanged = 0;
            InCombatMode = false;
            CombatModeRaising = false;
            CombatModeLowering = false;
        };

        switch (CurrentGesture)
        {
            case 0:
            case 1:
            case 2:
            {
                BodyTurnLocked = false;
                UpperBodyLocked = false;

                if (StandTurnPending)
                {
                    TurnArtAround(*mech);
                    StandTurnPending = false;
                    ClearRotations(*mech);
                }
                break;
            }
            case 4:
            case 7:
            {
                BodyTurnLocked = false;
                UpperBodyLocked = false;
                startFrame = SpecialStart(*tree, prevGesture, CurrentGesture, madeCut).value_or(startFrame);
                break;
            }
            case 9:
            {
                BodyTurnLocked = false;
                UpperBodyLocked = false;
                startFrame = SpecialStart(*tree, prevGesture, CurrentGesture, madeCut).value_or(startFrame);
                break;
            }
            case 11:
            {
                BodyTurnLocked = false;
                UpperBodyLocked = false;
                break;
            }
            case 12:
            case 13:
            case 23:
            case 24:
            {
                BodyTurnLocked = true;
                UpperBodyLocked = true;
                clearCombat();
                break;
            }
            case 14:
            case 15:
            {
                if (FallStartPending != 0)
                {
                    startFrame = FallStartFrame;
                }

                if (info.ReallyStupidJamieReverseFlag != 0)
                {
                    FallTurnPending = true;
                }

                FallStartPending = 0;
                BodyTurnLocked = true;
                UpperBodyLocked = true;
                ClearRotations(*mech);
                clearCombat();
                break;
            }
            case 16:
            case 18:
            {
                setSpecialStart(CurrentGesture == 16 ? info.RFbWFbFrame : info.SFbWFbFrame);

                if (info.ReallyStupidJamieReverseFlag != 0)
                {
                    StandTurnPending = true;
                }

                ClearRotations(*mech);
                BodyTurnLocked = true;
                UpperBodyLocked = true;
                clearCombat();
                break;
            }
            case 17:
            case 19:
            {
                setSpecialStart(CurrentGesture == 17 ? info.RFfWFfFrame : info.SFfWFfFrame);

                if (info.ReallyStupidJamieReverseFlag != 0)
                {
                    FallTurnPending = true;
                }

                ClearRotations(*mech);
                BodyTurnLocked = true;
                UpperBodyLocked = true;
                clearCombat();
                break;
            }
            case GestureJump:
            {
                InJump = true;
                JumpSetup = false;

                if (mech->GetPilot()->CurTacOrder.Code == MCTacticalOrderCode::JumpToPoint)
                {
                    mech->GetPilot()->CurTacOrder.Stage = 2;
                }

                // Head for the goal: the distance, and the direction in jumpDirection.
                const MCVector3D position = mech->GetPosition();
                JumpDirection.X = JumpGoal.X - position.X;
                JumpDirection.Y = JumpGoal.Y - position.Y;
                JumpDirection.Z = JumpGoal.Z - position.Z;
                const double length = std::sqrt((static_cast<double>(JumpDirection.X) * JumpDirection.X +
                                                 static_cast<double>(JumpDirection.Y) * JumpDirection.Y) +
                                                static_cast<double>(JumpDirection.Z) * JumpDirection.Z);
                const float pathLength = static_cast<float>(length);

                if (length < 0.0 || length > 0.0)
                {
                    JumpDirection.X = static_cast<float>(JumpDirection.X / length);
                    JumpDirection.Y = static_cast<float>(JumpDirection.Y / length);
                    JumpDirection.Z = static_cast<float>(JumpDirection.Z / length);
                }

                const float distance = static_cast<float>(pathLength * 0.3 + pathLength);

                HeightsGesture = GestureJump;
                const std::span<const float> heights = FrameHeights();
                const MCGestureData& jump = tree->Gestures[GestureJump];
                // Port fix: the original reads a missing height table.
                const MCJumpFrames air =
                    !heights.empty() ? MCFindJumpFrames(heights.first(std::min<size_t>(heights.size(), jump.NumFrames)))
                                     : MCJumpFrames{};
                LiftOffFrame = air.LiftOff;
                TouchDownFrame = air.TouchDown;

                const int32_t airFrames = (TouchDownFrame - LiftOffFrame) + 5;
                const double speed =
                    (distance / (static_cast<double>(airFrames) / jump.FrameRate)) * MetersPerWorldUnit;
                JumpSpeed = static_cast<float>(speed);
                JumpParameter = static_cast<float>(distance / speed);
                mech->CreateJumpFX();
                BodyTurnLocked = false;
                UpperBodyLocked = false;
                break;
            }

            case GestureFall:
            {
                FallTurnPending = true;
                HeightsGesture = GestureFall;
                BodyTurnLocked = true;
                UpperBodyLocked = true;

                if (info.OtherJamieReverseFlag != 0 || info.ReallyStupidJamieReverseFlag != 0)
                {
                    FallTurnPending = false;
                }

                if (FallTurnPending && info.StupidJamieReverseFlag != 0)
                {
                    TurnArtAround(*mech);
                    FallTurnPending = false;
                    ClearRotations(*mech);
                }

                clearCombat();
                break;
            }

            case 22:
            {
                if (FallTurnPending && info.StupidJamieReverseFlag == 0)
                {
                    TurnArtAround(*mech);
                    FallTurnPending = false;
                    ClearRotations(*mech);
                }

                BodyTurnLocked = true;
                UpperBodyLocked = true;
                clearCombat();

                if (tree->SpecialInfo.ReallyStupidJamieReverseFlag != 0)
                {
                    StandTurnPending = true;
                }
                break;
            }
            case 3:
            case 5:
            case 6:
            case 8:
            case 10:
            {
                BodyTurnLocked = false;
                UpperBodyLocked = false;
                break;
            }
            default:
                break;
        }

        // Port-only (MechBraking): a quick stop goes into the stop at the frame drawn as its stride's.
        if (CurrentGesture == MCStopGesture::WalkToStand && QuickEntry.has_value())
        {
            startFrame = *QuickEntry;
        }

        QuickGiveWay.reset();
        QuickEntry.reset();
        QuickLoops = false;
        GestureDone = false;

        for (int32_t i = 0; i < MechPartCount; i++)
        {
            CurrentFrame[i] = startFrame;
        }
    }

    // The gun going up starts the upper body at the change gesture's start, going down at its end.
    if (CombatModeChanged != 0 && (CombatModeRaising || CombatModeLowering))
    {
        const int32_t frame =
            CombatModeRaising ? 0 : static_cast<int32_t>(tree->Gestures[GestureCombatChange].NumFrames) - 1;
        CurrentFrame[MCMechPart::LeftArm] = frame;
        CurrentFrame[MCMechPart::RightArm] = frame;
        CurrentFrame[MCMechPart::Torso] = frame;
        CombatModeChanged = 0;
    }

    FrameRate[MCMechPart::Legs] = tree->Gestures[CurrentGesture].FrameRate;

    if (FrameRate[MCMechPart::Legs] < 0.0)
    {
        FrameRate[MCMechPart::Legs] = -FrameRate[MCMechPart::Legs];
    }

    // Each part's mirroring and rate at its facing.
    const float torso = ownFacing + mech->TorsoRotation;
    const auto [rotation2, rotation3] = ArmRotations(*mech, torso);
    tree->SetGesture(CurrentGesture, 0, ownFacing, Reverse[MCMechPart::Legs], FrameRate[MCMechPart::Legs]);
    const int32_t upperGesture = InCombatMode                                ? GestureCombat
                                 : (CombatModeRaising || CombatModeLowering) ? GestureCombatChange
                                                                             : CurrentGesture;
    tree->SetGesture(upperGesture, 1, torso, Reverse[MCMechPart::Torso], FrameRate[MCMechPart::Torso]);

    if (!LeftArmGone)
    {
        tree->SetGesture(upperGesture, 3, rotation3, Reverse[MCMechPart::LeftArm], FrameRate[MCMechPart::LeftArm]);
    }

    if (!RightArmGone)
    {
        tree->SetGesture(upperGesture, 2, rotation2, Reverse[MCMechPart::RightArm], FrameRate[MCMechPart::RightArm]);
    }

    const int32_t gesture = CurrentGesture;

    if (gesture == GestureJump)
    {
        StepJump();
    }

    LyingStill = false;

    if (CurrentFrame[MCMechPart::Legs] == -1)
    {
        CurrentFrame[MCMechPart::Legs] = 0;

        if (!InCombatMode && !CombatModeRaising && !CombatModeLowering)
        {
            CurrentFrame[MCMechPart::Torso] = 0;
            CurrentFrame[MCMechPart::RightArm] = 0;
            CurrentFrame[MCMechPart::LeftArm] = 0;
        }
    }
    else if (!InTransition && (gesture == 0x17 || gesture == 0x18))
    {
        // Lying down: hold the last frame.
        const int32_t last = static_cast<int32_t>(tree->Gestures[gesture].NumFrames) - 1;

        for (int32_t i = 0; i < MechPartCount; i++)
        {
            CurrentFrame[i] = last;
        }

        LyingStill = true;
    }
    else
    {
        // The frames to step: from the legs' frame rate, or one at a time in single-step mode.
        int32_t step = 0;

        if (SingleStepMode == 0)
        {
            // Port-only (MechBraking): at the rate the stride and stop are fitted with (StrideRate, else 1).
            const float legsRate = FrameRate[MCMechPart::Legs] * StrideRate;
            const double interval = 1.0 / legsRate;
            const double time = static_cast<double>(FrameLength) + CurrentTime[MCMechPart::Legs];
            CurrentTime[MCMechPart::Legs] = static_cast<float>(time);

            if (interval <= time)
            {
                step = static_cast<int32_t>(time * legsRate);
                // Original behaviour (OB-055): the time left is time / step - interval, not time - step * interval.
                CurrentTime[MCMechPart::Legs] = static_cast<float>(time / step - interval);
            }

            // Port-only (MechBraking): a planned stop's legs land on the frame their gesture gives way at, not past it.
            if (PlannedStop && InTransition && step > 1)
            {
                const int32_t until = QuickGiveWay.value_or(StopStepFrame(*tree, CurrentGesture, NextGesture)) +
                                      (QuickLoops ? static_cast<int32_t>(tree->Gestures[CurrentGesture].NumFrames) : 0);
                const int32_t legsFrame = CurrentFrame[MCMechPart::Legs];
                step = legsFrame < until ? std::min(step, until - legsFrame) : step;
            }

            // The footstep of the fall-down gestures.
            if (CurrentFrame[MCMechPart::Legs] == 10 && (gesture == 0xe || gesture == 0xf))
            {
                SoundSystem()->PlayDigitalSample(0x1d, 1, *mech, false, false);
            }
        }
        else if (NextStep != 0)
        {
            step = 1;
        }
        else if (PrevStep != 0)
        {
            step = -1;
        }

        // Port-only (MechBraking): whether the legs play a planned stop's gesture out this step. The parts that reach
        // its end with them hold its last frame too: looped, the torso and arms showed its first frame for a step (the
        // stop's forward lean again as it ended).
        const int32_t legsStepped = CurrentFrame[MCMechPart::Legs] + (PlayBackwards ? -step : step);
        const bool legsPlayOut = PlannedStop && InTransition && !QuickLoops &&
                                 static_cast<int32_t>(tree->Gestures[CurrentGesture].NumFrames) <= legsStepped;
        // Port-only (MechBraking): a run going into the walk by the one made for a tree without a run to walk drawn
        // goes on round to the frame it's cut at, and gives way there.
        const std::optional<MCMadeRunToWalk> madeCut =
            InTransition && !PlayBackwards && CurrentGesture == MCStopGesture::Run && NextGesture == MCStopGesture::Walk
                ? MCRunToWalkMade(*tree, braking())
                : std::nullopt;
        // Already on that frame, the legs hold it as it gives way; the parts they lead hold it with them, in step.
        const bool cutHeld = madeCut.has_value() && step != 0 &&
                             CurrentFrame[MCMechPart::Legs] == static_cast<int32_t>(madeCut->RunFrame);

        // Whether the guns came down this step, the upper body with the legs again.
        bool lowered = false;

        for (int32_t i = 0; i < MechPartCount; i++)
        {
            const MCMechPart part = PartOrder[i];

            // The upper body plays the gun change on its own.
            if (part != MCMechPart::Legs)
            {
                if (lowered)
                {
                    continue;
                }

                if (CombatModeRaising)
                {
                    CurrentFrame[part] += step;

                    if (static_cast<int32_t>(tree->Gestures[GestureCombatChange].NumFrames) <= CurrentFrame[part])
                    {
                        CurrentFrame[MCMechPart::Torso] = 0;
                        CurrentFrame[MCMechPart::RightArm] = 0;
                        CurrentFrame[MCMechPart::LeftArm] = 0;
                        CombatModeRaising = false;
                        InCombatMode = true;
                    }

                    continue;
                }

                if (CombatModeLowering)
                {
                    const int32_t frame = CurrentFrame[part] - step;
                    CurrentFrame[part] = frame;

                    if (frame < 1)
                    {
                        // OB-300 (fixed): the upper body takes the stride up where the legs are. The original gave it
                        // the legs' frame even where the legs are mirrored and run half a stride off it (FollowStride),
                        // and stepped the parts still to come on once more: walking to the screen's left, a Centurion's
                        // legs jumped half a stride as the guns came down, and a Hunchback's, Hollander II's and
                        // (running) Thor's body and right arm kept out of step with the legs until the stride ended.
                        const int32_t legsFrame = UpperStrideFrame();
                        lowered = true;
                        CombatModeLowering = false;
                        CurrentFrame[MCMechPart::Torso] = legsFrame;
                        CurrentFrame[MCMechPart::RightArm] = legsFrame;
                        CurrentFrame[MCMechPart::LeftArm] = legsFrame;
                        InCombatMode = false;
                    }

                    continue;
                }

                if (InCombatMode)
                {
                    continue;
                }
            }

            if (step == 0)
            {
                continue;
            }

            const int32_t delta = PlayBackwards ? -step : step;
            const int32_t from = CurrentFrame[part];
            CurrentFrame[part] += delta;
            const uint32_t numFrames = tree->Gestures[CurrentGesture].NumFrames;
            // Port-only (MechBraking): in a planned stop the legs alone move the gestures on (a part half a stride off
            // them, mirrored, would cut their stride short); the other parts loop, or hold the end with the legs.
            const bool leads = !PlannedStop || part == MCMechPart::Legs;

            if (cutHeld && !leads)
            {
                CurrentFrame[part] = from;
                continue;
            }

            if (madeCut.has_value() && leads)
            {
                const auto count = static_cast<int32_t>(numFrames);
                const auto cutAt = static_cast<int32_t>(madeCut->RunFrame);

                if (((cutAt - from) % count + count) % count <= delta)
                {
                    CurrentFrame[part] = cutAt;
                    GestureDone = true;
                }
                else
                {
                    CurrentFrame[part] %= count;
                }

                continue;
            }

            if (static_cast<int32_t>(numFrames) <= CurrentFrame[part])
            {
                if (legsPlayOut && !leads)
                {
                    CurrentFrame[part] = static_cast<int32_t>(numFrames) - 1;
                }
                else if (QuickLoops && leads)
                {
                    // A quick stop's stride round its end to where it gives way.
                    CurrentFrame[part] = static_cast<int32_t>(static_cast<uint32_t>(CurrentFrame[part]) % numFrames);
                    QuickLoops = false;
                }
                else if (!InTransition || !leads)
                {
                    // Loop.
                    CurrentFrame[part] = static_cast<int32_t>(static_cast<uint32_t>(CurrentFrame[part]) % numFrames);

                    if (CurrentGesture == GestureJump)
                    {
                        GestureDone = false;
                    }
                }
                else
                {
                    // Played out: the transition goes on.
                    GestureDone = true;
                    CurrentFrame[part] = static_cast<int32_t>(numFrames) - 1;

                    if (CurrentGesture == GestureJump)
                    {
                        InJump = false;
                        CurrentStateGesture = 1;

                        if (mech->GetPilot()->CurTacOrder.Code == MCTacticalOrderCode::JumpToPoint)
                        {
                            mech->GetPilot()->CurTacOrder.Stage = 3;
                        }
                    }
                }
            }

            // Some transitions go on from a special frame instead of the gesture's end.
            const int32_t inTransition = InTransition && leads;

            if (inTransition != 0)
            {
                const MCMechSpecialInfo& info = tree->SpecialInfo;
                const int32_t frame = CurrentFrame[part];

                if (CurrentGesture == 4 && NextGesture == 6)
                {
                    GestureDone = static_cast<int32_t>(info.WalkToWRFrame) <= frame;
                }

                if (CurrentGesture == 4 && NextGesture == 5 && info.WalkToWSFrame != NoFrame)
                {
                    GestureDone = static_cast<int32_t>(info.WalkToWSFrame) <= frame;
                }

                // Port-only (MechBraking): the expansion's mechs leave the frame 0, and braking, their run plays out.
                const std::optional<uint32_t> runToWalk = MCRunToWalkFrame(*tree, MCMechBrakingInForce());

                if (NextGesture == 8 && CurrentGesture == 7 && runToWalk.has_value())
                {
                    GestureDone = static_cast<int32_t>(*runToWalk) <= frame;
                }

                // Port-only (MechBraking): a quick stop gives way where its stride is drawn as the stop.
                if (QuickGiveWay.has_value() && NextGesture == MCStopGesture::WalkToStand)
                {
                    GestureDone = !QuickLoops && *QuickGiveWay <= frame;
                }
            }

            if (CurrentFrame[part] < 0)
            {
                if (inTransition == 0)
                {
                    // Backwards past the start: wrap to the end.
                    const int32_t frame = CurrentFrame[part];
                    const uint32_t magnitude = static_cast<uint32_t>(frame < 0 ? -frame : frame);
                    const uint32_t count = tree->Gestures[CurrentGesture].NumFrames;
                    CurrentFrame[part] = static_cast<int32_t>(count - magnitude % count);
                }
                else
                {
                    GestureDone = true;
                    CurrentFrame[part] = 0;
                }
            }
        }
    }

    PartOrder = PartsBackToFront(rotation3);

    if (Visible && mech->IsCaptured() != 0 && !Highlighted && !Highlighting)
    {
        Highlighting = true;
        HighlightTime = 3.0f;
    }

    StepDrawnStride(*mech);
    StepDrawnHeight(*mech);
    return 1;
}

auto MCMechActor::Copy() const -> std::shared_ptr<MCAppearance>
{
    if (MechTree != nullptr)
    {
        ++MechTree->NumUsers;
    }

    return std::make_shared<MCMechActor>(*this);
}

MCMechActor::~MCMechActor()
{
    if (MechTree != nullptr)
    {
        AppearanceTypeList().RemoveAppearance(*MechTree);
    }
}

auto MCMechActor::DrawBars() -> void
{
    // Port: the bar is an overlay, on the screen over the view: it follows the sprite through the zoom, its size
    // doesn't change.
    constexpr float barWidth = 38.0f;
    constexpr float barHeight = 4.0f;
    const float barY = (MCOverlayY(UpperLeft.Y + DrawnShift.Y) - 24.0f) - barHeight;
    const float barX =
        static_cast<float>(std::floor(static_cast<double>(MCOverlayX(ScreenPos.X + DrawnShift.X) - barWidth * 0.5f)));

    const auto mech = std::static_pointer_cast<MCMover>(Owner.lock());

    if (mech == nullptr || mech->WeaponEffectiveness < 0.0f || mech->MaxWeaponEffectiveness < mech->WeaponEffectiveness)
    {
        return;
    }

    const float health = mech->GetTotalEffectiveness();
    const int32_t barColor = MCHealthBarColor(health);

    ElementList().OpenGroup(-50000, true);
    MCPolyElementData data;
    data.NumVertices = 0;
    data.TextureMapOff = false;
    data.Texture = {};
    data.FadeTable = std::nullopt;
    data.Translate = false;
    data.StatusBar = true;
    data.BarColor = barColor;
    auto floorInt = [](float value)
    {
        return static_cast<int32_t>(static_cast<int16_t>(static_cast<int32_t>(std::floor(static_cast<double>(value)))));
    };

    data.Vertices[0].X = floorInt(barX - 1.0f);
    data.Vertices[0].Y = floorInt(barY - 1.0f);
    data.Vertices[1].X = floorInt(barX + barWidth + 1.0f);
    data.Vertices[1].Y = floorInt(barY + barHeight + 1.0f);
    const int32_t barLength = floorInt(health * barWidth);
    data.BarPercent = barLength;
    data.MeasuredBar = health * barWidth;

    // A mech that isn't quite dead shows at least one pixel.
    if (static_cast<double>(barLength) < 1.0 && health > 0.001)
    {
        data.BarPercent = 1;
    }

    if (mech->IsDisabled() == 0 && mech->IsDestroyed() == 0)
    {
        ElementList().Add(ElementList().Make<MCPolygonElement>(data, -50000));
    }
}
