#pragma once

#include "appear/MCAppearance.h"
#include "main/MCOriginalBugFixes.h"
#include "sprite/MCInBetween.h"
#include "sprite/MCSpriteTree.h"

#include <bit>

class MCBattleMech;
class MCMovePath;

/// <summary>Port-only (HDStops): how a stride drawn on (<see cref="MCDrawnStride"/>) moves on.</summary>
enum class MCDrawnMode : uint8_t
{
    /// <summary>Held while the mech stands or sets off with its move held up: moved on by the ground it covers.</summary>
    Held,
    /// <summary>
    /// After the mech's gestures, through the tree's art between them, behind them and faster than they play until in
    /// step with them.
    /// </summary>
    Following,
    /// <summary>Settling where the mech stands: stepped the short way round to where its stop starts, then the stop.</summary>
    Settling,
};

/// <summary>
/// Port-only (HD art's arms): an arm as its mech last drew it, for MCDebris to throw off as it was: its shape (none until
/// drawn), frame and mirroring.
/// </summary>
struct MCDrawnArm
{
    std::shared_ptr<MCShape> Shape;
    int32_t Frame = 0;
    int32_t Reverse = 0;
};

/// <summary>OB-306 (fixed): an arm in the gun pose as drawn (MCMechActor::GunArmDrawn).</summary>
struct MCGunArm
{
    /// <summary>How far up it is, from 0 (hanging) to 1 (level).</summary>
    float Raised = 0.0f;
    /// <summary>The way its drawing points, in degrees.</summary>
    float Degrees = 0.0f;
    /// <summary>How far above its place the mech is drawn: a jump's height, and its DrawnLift.</summary>
    float Lift = 0.0f;
};

/// <summary>Port-only (HD art): the legs' frame drawn and the HD art pack's in-between drawn over it, if any.</summary>
struct MCLegsDrawn
{
    int32_t Frame = 0;
    std::optional<MCInBetween> InBetween;
};

/// <summary>
/// Port-only (HD art): the in-between of a mech's legs on their way between two frames: from frame
/// <see cref="From"/> toward <see cref="To"/>, step <see cref="Step"/> of <see cref="LegsInBetweenSteps"/>;
/// <see cref="Wrap"/> where it is the loop's last frame played toward its first while the art draws more frames (the
/// Mad Cat's walk plays 27 of legs90/10's 28), whose in-between the pack keeps apart from the art's next frame's
/// (sprite/MCInBetween.h's WrapStep).
/// </summary>
struct MCLegsStep
{
    int32_t From = 0;
    int32_t To = 0;
    int32_t Step = 0;
    bool Wrap = false;

    /// <summary>The step that names its in-between in the pack (<see cref="Step"/>, or its wrap's).</summary>
    int32_t Named(int32_t step) const { return Wrap ? WrapBetweenStep(step) : step; }

    bool operator==(const MCLegsStep&) const = default;
};

/// <summary>
/// Port-only (HD art): legs at frame <paramref name="frame"/> of <paramref name="frames"/>, <paramref name="share"/> of
/// the way through it (0 to 1), the in-between of the way to the next frame they show (<see cref="LegsInBetweenSteps"/>):
/// from the frame toward the one after it; played <paramref name="backwards"/>, from the frame before it toward it, the
/// rest of the way. Past either end, round to the other end when the gesture <paramref name="loops"/>, else none (the
/// next gesture's frame comes next). None in a frame's first step. The art draws <paramref name="drawn"/> frames, which
/// may be fewer than the gesture plays (a frame past its last shows its last, as MCClampShapeFrame has it): the step
/// is between the frames shown, and none where both show the same one. Or more: then the loop's step round from the
/// last frame played to the first is its wrap (<see cref="MCLegsStep::Wrap"/>).
/// </summary>
std::optional<MCLegsStep> MCLegsStepOf(int32_t frame, int32_t frames, int32_t drawn, float share, bool backwards,
                                       bool loops);

/// <summary>
/// Port-only (HDStops): a stride drawn on while its mech stands with its move held up: each part's frame as last drawn,
/// moved on by the ground the mech covers, so that the mech stops mid-stride and picks its stride up where it stopped;
/// then drawn after the mech's own gestures until in step with them, or settled to standing in place.
/// </summary>
struct MCDrawnStride
{
    /// <summary>The gesture drawn: the walk or the run, or the tree's art between them and standing.</summary>
    int32_t Gesture = 0;
    /// <summary>Each part's frame, and how far into it.</summary>
    MCMechParts<float> Frame{};
    /// <summary>Whether the upper body was last in the gun pose (drawn as it plays; the stride's again once lowered).</summary>
    bool UpperInCombat = false;
    /// <summary>The seconds the mech has stood still, held.</summary>
    float StillSeconds = 0.0f;
    /// <summary>How it moved on at the last update.</summary>
    MCDrawnMode Mode = MCDrawnMode::Held;
    /// <summary>The mech's gesture and legs' frame at the last update.</summary>
    int32_t MechGesture = 0;
    int32_t MechFrame = 0;
    /// <summary>The legs' frame the mech last left its walk and run at since held (where the drawn leaves them).</summary>
    std::optional<int32_t> WalkLeftAt;
    std::optional<int32_t> RunLeftAt;
};

/// <summary>The value of the mech actor's fields the original left uninitialised (0 with the port's fix).</summary>
inline constexpr int32_t ActorUnset = FixUninitializedMechActor ? 0 : -1;
/// <summary>The same for float fields.</summary>
inline constexpr float ActorUnsetF = FixUninitializedMechActor ? 0.0f : std::bit_cast<float>(0xffffffffu);

/// <summary>
/// The gesture goals past MCStopState's stand, walk and run (MCMechActor::SetGestureGoal): a move's reverse and limp,
/// a jump, and the falls forward and backward.
/// </summary>
namespace MCGestureGoal
{
    inline constexpr int32_t Reverse = 4;
    inline constexpr int32_t Limp = 5;
    inline constexpr int32_t Jump = 6;
    inline constexpr int32_t FallForward = 7;
    inline constexpr int32_t FallBackward = 8;
} // namespace MCGestureGoal

/// <summary>
/// Port-only (MCMechActor::MovesAhead): the state a standing mech last had its first steps whichever way it's sent asked
/// for in: its legs' and upper parts' gestures, the legs' frame, its move's goal and its torso's turn from its legs in
/// whole facings. They're asked for again only once it changes, not each frame it stands so (an ask is made once
/// anyway: the rest only look their keys up).
/// </summary>
struct MCOpeningAsked
{
    int32_t Legs = 0;
    int32_t Upper = 0;
    int32_t Frame = 0;
    int32_t Goal = 0;
    int32_t TorsoSteps = 0;

    bool operator==(const MCOpeningAsked&) const = default;
};

/// <summary>
/// Port-only (SPEC-first-use.md: a turn's frames by its direction): what MCMechActor::MovesAhead asked for in place of
/// the asks MCMechActor::ReadAhead makes of any mech, which it then leaves out.
/// </summary>
struct MCMovesAsked
{
    /// <summary>
    /// The jump's frames by where they're drawn (to its lift-off where it takes off, the rest where it lands), not the
    /// whole jump at the facings either side of the one it's drawn at now.
    /// </summary>
    bool Jump = false;
    /// <summary>
    /// The gesture goal whose first gesture from standing it asks for: its first frames whichever way the mech is sent,
    /// the rest once its order says where, not the whole gesture as a set where it stands.
    /// </summary>
    std::optional<int32_t> FirstSteps;
};

/// <summary>
/// A BattleMech's appearance: legs, torso and arms drawn from the part PAKs through its <see cref="MCSpriteTree"/>,
/// animated by gestures (stand, walk, run, jump, fall...) with transitions between them, plus its shadow, jump
/// arc and damage marks.
/// </summary>
/// <remarks>Original source: <c>sprite\mactor.cpp</c>, <c>sprite\mactor.h</c>.</remarks>
class MCMechActor : public MCAppearance
{
public:
    MCMechActor() = default;
    /// <summary>Drops the actor's use of its tree.</summary>
    ~MCMechActor() override;

    /// <summary>Another of it, a user of its type too (its end takes one off).</summary>
    std::shared_ptr<MCAppearance> Copy() const override;

    /// <summary>Binds to the tree and resets every part.</summary>
    int32_t Init(std::shared_ptr<MCAppearanceType> tree = nullptr, std::weak_ptr<MCGameObject> obj = {}) override;

    /// <summary>Advances the parts' animations, the gesture transitions, jumps and falls.</summary>
    int32_t Update() override;

    /// <summary>Adds the shadow, the parts and the selection marks to the draw list.</summary>
    int32_t Render(int32_t depthFixup = 0) override;

    std::shared_ptr<MCAppearanceType> GetAppearanceType() override { return MechTree; }

    /// <summary>Draws the mech's damage bar.</summary>
    void DrawBars() override;

    int RecalcBounds(MCOptionalRef<MCCamera> view) override;

    /// <summary>
    /// Port-only (SPEC-first-use.md: the camera's surroundings): has HD art's readers read whole, ahead of their frames'
    /// first draws, the packets each part draws now (its gesture and facing as Render takes them) and those a turn comes
    /// to, and the next gesture's a transition plays, all soon (MCHdArt::ReadAs::Soon), with the frames that next gesture
    /// starts on at the facings a turn comes to too, as the gun up's are while it's raised; and as sets, a move's first
    /// gesture from standing, walking or running, and the upper parts raised for combat or lowered from it. The mech is
    /// in or near the view (MCAppearance::ReadAheadNear), which a pan or its walk brings it into. Each packet is asked
    /// for once (MCSpriteTree::PacketsAhead).
    /// </summary>
    void ReadAhead() override;

    /// <summary>
    /// Port-only (SPEC-first-use.md: a turn's frames by its direction): ReadAhead's asks for a mech of the player's
    /// side: where its move turns it next (MCBattleMech::MoveAhead) to its path's next turn, its first steps as it turns
    /// in place, a jump's and the falls a landing may end in, added to <paramref name="starts"/> (a gesture's first
    /// frames: MCHdArt::ReadAs::Starts), <paramref name="soon"/> (whole) and <paramref name="later"/> (whole, as sets);
    /// standing with nowhere to go yet, its first steps whichever way it's sent (and a jump's take-off where it can
    /// jump) to <paramref name="opening"/> (MCHdArt::ReadAs::Opening: read after the load's own and the sets as a mission
    /// opens, never waited for), its first steps once while it stands so. For another side's mech, a jump ordered or on
    /// its path alone, and what follows it.
    /// </summary>
    /// <returns>What it asked for in place of ReadAhead's own asks.</returns>
    MCMovesAsked MovesAhead(MCBattleMech& mech, std::vector<MCHdArt::PacketAhead>& starts,
                            std::vector<MCHdArt::PacketAhead>& soon, std::vector<MCHdArt::PacketAhead>& later,
                            std::vector<MCHdArt::PacketAhead>& opening);

    /// <summary>
    /// Step <paramref name="step"/> of the transition from the legs' state toward state <paramref name="goal"/>: the
    /// table's gesture, or a stop's through the stopping art (MechBraking: MCStopTransition, and a planned stop's extra
    /// strides); -1 past its end.
    /// </summary>
    int32_t TransitionGesture(int32_t goal, int32_t step) const;

    /// <summary>
    /// Port-only (MechBraking): whether a transition toward state <paramref name="goal"/> brakes through the stopping
    /// art: a planned stop's to standing, else as braking's setting says.
    /// </summary>
    bool TransitionBrakes(int32_t goal) const;

    /// <summary>
    /// Port-only (SPEC-first-use.md: a transition's next gesture): the frames the transition's next gesture
    /// (NextGesture) starts on when the one now hands over to it, as Update's hand-over chooses them: its first
    /// NextFirstFrames from its start frame, or its last when it plays backwards.
    /// </summary>
    MCGestureStart NextGestureStart() const;

    /// <summary>
    /// Port-only (SPEC-first-use.md: a unit's first frames): the packets each part draws now, as Render takes them (the
    /// tree's part at its rotation, an arm from the other's sprites when mirrored; a part gone none), for a mission's load
    /// to read with the rest.
    /// </summary>
    std::vector<MCGesturePacket> DrawnPackets();

    /// <summary>Port-only (HDTurns): the facing <paramref name="mech"/> is drawn at (eased by update).</summary>
    float DrawnFacing(MCBattleMech& mech) const;

    /// <summary>
    /// Port-only (HDTurns): the facing <paramref name="mech"/>'s legs are drawn at: <see cref="LegsRotation"/>, else
    /// <see cref="DrawnFacing"/>.
    /// </summary>
    float LegsFacing(MCBattleMech& mech) const;

    /// <summary>
    /// Port-only (HDTurns): the way <paramref name="mech"/>'s torso is drawn turned: <see cref="UpperRotation"/>, else
    /// <see cref="DrawnFacing"/> with the torso's turn.
    /// </summary>
    float TorsoFacing(MCBattleMech& mech) const;

    /// <summary>
    /// Port-only: <paramref name="part"/>(gesture, the tree's part, rotation) for each part <paramref name="mech"/> draws
    /// with its legs in gesture <paramref name="legs"/> and its upper parts in <paramref name="upper"/>, as Render takes
    /// them: the legs, the torso (not a wreck's), each arm it has (from the other's sprites when mirrored).
    /// </summary>
    void ForEachPartDrawn(MCBattleMech& mech, int32_t legs, int32_t upper,
                          const std::function<void(int32_t, int32_t, float)>& part) const;

    /// <summary>
    /// Port-only (SPEC-first-use.md: a turn's frames by its direction): <see cref="ForEachPartDrawn"/>'s parts with the
    /// legs facing <paramref name="legsFacing"/> and the torso <paramref name="torsoFacing"/>, the arms turned from it.
    /// </summary>
    void ForEachPartAt(MCBattleMech& mech, int32_t legs, int32_t upper, float legsFacing, float torsoFacing,
                       const std::function<void(int32_t, int32_t, float)>& part) const;

    /// <summary>
    /// Each part's shape <paramref name="mech"/> is drawn with, as Render takes them: the legs in gesture
    /// <paramref name="legsGesture"/> and the upper body in <paramref name="upper"/>, each part's mirroring and rate set in
    /// <paramref name="reverse"/> and <paramref name="rate"/>; a part gone (or a wreck's torso) none.
    /// </summary>
    MCMechParts<std::shared_ptr<MCShape>> PartShapes(MCBattleMech& mech, int32_t legsGesture, int32_t upper,
                                                     MCMechParts<int32_t>& reverse, MCMechParts<float>& rate);

    /// <summary>
    /// OB-192 (fixed): whether any part of <paramref name="mech"/> placed at <paramref name="place"/> shows in
    /// <paramref name="view"/> at its frame now: the parts last drawn, or before its first draw, near the view, those that
    /// draw will take.
    /// </summary>
    bool PartsShowInView(MCBattleMech& mech, MCVector2D place, const MCCamera& view);

    /// <summary>The upper body's gesture: the combat gestures while the gun is up or moving, else the legs'.</summary>
    int32_t UpperGesture() const;

    /// <summary>
    /// The upper body's gesture over the legs' gesture <paramref name="legs"/>: the combat gestures while the gun is up or
    /// moving, else <paramref name="legs"/> (UpperGesture's with the legs' gesture now).
    /// </summary>
    int32_t UpperGestureOver(int32_t legs) const;

    /// <summary>
    /// OB-306 (fixed): the arm of <paramref name="mech"/>, its <paramref name="left"/> or its right, as drawn in the gun
    /// pose or on its way there or back; none with the arms in the legs' gesture, or with that arm gone.
    /// </summary>
    std::optional<MCGunArm> GunArmDrawn(MCBattleMech& mech, bool left) const;

    /// <summary>
    /// OB-300 (fixed): the frame the torso and arms take the legs' gesture up on as the guns come down: the legs', or in
    /// a stride whose legs are mirrored and run half a cycle off the part they follow (the stride rule, FollowStride),
    /// the one that leaves the legs where they are.
    /// </summary>
    int32_t UpperStrideFrame() const;

    /// <summary>
    /// The arms' rotations as drawn, the original's rotation2 and rotation3: the torso's, <paramref name="torso"/> (the
    /// facing with the torso's turn), with the left arm's, then the right arm's; the right arm is drawn at the first and
    /// the left at the second.
    /// </summary>
    static std::pair<float, float> ArmRotations(const MCBattleMech& mech, float torso);

    /// <summary>
    /// Whether an arm is drawn from the other arm's sprites (part <paramref name="otherPart"/> of the tree) in the upper
    /// gesture <paramref name="upper"/> at <paramref name="rotation"/>, under legs gesture
    /// <paramref name="legsGesture"/>: when the gesture's arms are symmetrical and that sprite is mirrored. OB-179 fixed:
    /// the original swapped on the sign of the angle alone, also facing straight ahead or back, where the sprite isn't
    /// mirrored, so a lone arm jumped sides.
    /// </summary>
    bool ArmSwapped(int32_t legsGesture, int32_t upper, int32_t otherPart, float rotation) const;

    /// <summary>Jumps to gesture <paramref name="gesture"/> (once until the next update).</summary>
    /// <returns>0, or 0xEADE0004 (negative) when a gesture was already set this update.</returns>
    int32_t SetGesture(uint32_t gesture) override;

    /// <summary>
    /// Sets the gesture to move to through the transition table (6, the jump, only after
    /// <see cref="SetJumpParameters"/>); fails while one is pending or in transition. Port-only (MechBraking):
    /// a fall (7, 8) first cuts a braked stop (<see cref="CutBrakedStop"/>).
    /// </summary>
    int32_t SetGestureGoal(int32_t goal) override;

    /// <summary>The legs' frame.</summary>
    int32_t GetFrameNumber() override { return CurrentFrame[MCMechPart::Legs]; }

    /// <summary>Always 0.</summary>
    static int HitMech(int32_t hitLocation);

    /// <summary>The frames of gesture <paramref name="gesture"/>.</summary>
    float GetNumFramesInGesture(uint32_t gesture) const;

    /// <summary>The start velocity of gesture <paramref name="gesture"/> (-1 for a gesture the tree hasn't).</summary>
    float GetVelocityOfGesture(uint32_t gesture) const;

    /// <summary>The hot spot (weapon mount) table index for <paramref name="location"/>.</summary>
    static uint32_t GetHotSpotIndex(uint32_t location);

    /// <summary>Port-only: opens the tree's HD art archives (MCSpriteTree::PrepareHdArt).</summary>
    void PrepareHdArt() const;

    /// <summary>Raises (<paramref name="combatMode"/>) or lowers the arms into the gun pose.</summary>
    void SetCombatMode(bool combatMode);

    /// <summary>Prepares a jump to <paramref name="jumpGoal"/>.</summary>
    /// <returns>0, or 0xEADA0007 (negative) while already jumping.</returns>
    int32_t SetJumpParameters(const MCVector3D& jumpGoal);

    /// <summary>The mech's ground speed from its gesture and frame.</summary>
    float GetVelocityMagnitude();

    /// <summary>Starts the stop countdown when <paramref name="path"/> has steps left, else clears it.</summary>
    int32_t SetMovePath(const MCMovePath& path);

    /// <summary>
    /// Whether the mech is walking or running with nowhere to go, and stands. Port-only (MechBraking): not while it
    /// brakes to a halt (<see cref="PlannedStop"/>).
    /// </summary>
    bool CheckStop() const;

    /// <summary>
    /// Port-only (MechBraking): fits the stride and stop to end where the mech's move does, <paramref name="metresLeft"/>
    /// on (none when the move doesn't end there, or has ended): the stride's frame rate (<see cref="StrideRate"/>) so
    /// that a stride's end starts the stop at the spot the stop then ends on, and once the stop is under way each of its
    /// gestures'. True when the stop should start now: the mover asks for the stand (<see cref="PlannedStop"/> set).
    /// Gives a stop up while the stride still plays out when the move goes on further.
    /// </summary>
    bool FitStop(std::optional<float> metresLeft);
    /// <summary>
    /// Port-only (MechBraking): within how many metres of its move's end a striding mech claims it: its stop's
    /// from a stride's end, plus <see cref="ClaimStrides"/> strides or <see cref="ClaimLeastMetres"/>, whichever is
    /// more (none unless walking or running).
    /// </summary>
    std::optional<float> ClaimMetres();
    /// <summary>
    /// Port-only (MechBraking): the metres of a stop from state
    /// <paramref name="state"/> (walking or running) plus <paramref name="strides"/> of its strides; none without the art.
    /// </summary>
    std::optional<float> StopAndStrides(int32_t state, float strides);

    /// <summary>
    /// Port-only (MechBraking): gives up the stop planned (<see cref="PlannedStop"/>) while the stride is still being
    /// played out, back to walking or running on; true when it did.
    /// </summary>
    bool CancelPlannedStop();

    /// <summary>
    /// Port-only (MechBraking): a move that ends without warning, not held up. Told to STOP
    /// (<see cref="QuickStopAsked"/>), the mech brakes through its stopping art from where it is: its
    /// stride on, at <see cref="MaxStrideRate"/>, to its next frame drawn as one of the stopping art's (MCStopEntries,
    /// from where the art still has <see cref="QuickEntryShare"/> of the stride's speed), round its end if need be, and
    /// into the art there. Without the art, or such a frame, it stops dead as the original. A planned stop whose move
    /// ended for a unit in its way (its end taken after the stop was fitted) halts where the original halts it.
    /// </summary>
    void QuickStop(MCBattleMech& mech);

    /// <summary>
    /// Port-only (MechBraking): gives up a quick stop (<see cref="QuickStop"/>), or a planned stop whose move
    /// ended early: the mech stops dead there, as the original.
    /// </summary>
    void EndQuickStop();

    /// <summary>
    /// Port-only (MechBraking): ends a braked stop under way (<see cref="PlannedStop"/>, a quick stop's too)
    /// in the gesture it is in, taken as its stride's state: a run, or a run slowing to a walk, runs; else it walks. A
    /// braked stop plays as one long transition, which a fall would wait out (the original's own are short); cut, the
    /// mech falls at once, as from its stride.
    /// </summary>
    void CutBrakedStop();

    /// <summary>
    /// Port-only (HDStops): as the mech stands from a stride (<see cref="CheckStop"/>) with its move held up
    /// (MCBattleMech::MoveHeldUp), holds the stride as drawn (<see cref="DrawnStride"/>); one drawn on already goes on as
    /// it was (<see cref="StepDrawnStride"/> holds or settles it). A mech standing at its move's end is drawn standing, as
    /// the original.
    /// </summary>
    void HoldStride(const MCBattleMech& mech);

    /// <summary>
    /// Port-only (HDStops): moves the stride drawn on: held (<see cref="MCDrawnMode::Held"/>) by the ground the mech
    /// covers while it stands or sets off with its move held up; after its gestures (Following) once it goes on, through
    /// the tree's art between them, played faster or slower (<see cref="MaxStrideRate"/>, <see cref="MinStrideRate"/>)
    /// until in step (render hands back to them); settled to standing in place (Settling), briskly, once the mech has
    /// stood still <see cref="HoldMostSeconds"/> or stands with nowhere to go, if it's near where its art stops (else
    /// dropped to standing, as the original stops). Dropped on a gesture beyond walking, running and standing.
    /// </summary>
    void StepDrawnStride(const MCBattleMech& mech);

    /// <summary>
    /// Port-only (HDStops): lifts the mech as drawn (<see cref="DrawnLift"/>) to the ground its planted foot stands on,
    /// where the 1998 art draws it at the ground under its middle with its feet for flat ground, so on a slope the
    /// planted foot sinks into it or floats over it as the mech walks on. Walking or running, at the height of the
    /// ground under the foot that last stepped (its step put back by the ground covered since:
    /// <see cref="PlantedLift"/>), eased to the next foot's as that comes down (<see cref="LandingEaseShare"/>), so the
    /// body steps up and down a hill; eased in and out over <see cref="LiftEaseSeconds"/> as the mech starts and stops.
    /// </summary>
    void StepDrawnHeight(const MCBattleMech& mech);

    /// <summary>
    /// Port-only (HDStops): walking or running as drawn, how far the ground under its planted foot is above the mech's
    /// height, eased to the next foot's as that comes down; none in another gesture, or with legs the strides table
    /// doesn't know (MCDrawnStrideMetres). The planted foot's ground is taken as it comes down (<see cref="Planted"/>),
    /// so a turn of the legs while it's down doesn't move it.
    /// </summary>
    std::optional<float> PlantedLift(const MCBattleMech& mech);

    /// <summary>
    /// Port-only (HDStops): the legs' frame, and how far into it, as the mech plays them: the stride drawn on's, else
    /// its own by its time in the frame.
    /// </summary>
    float LegsAt() const;

    /// <summary>
    /// Port-only (HDStops): plays the stride drawn on <paramref name="frames"/> of its gestures' frames toward gesture
    /// <paramref name="goal"/> (a stride, or standing), through the tree's art between them, leaving a stride where the
    /// mech left it; <paramref name="settling"/>, a start or a walk speeding up goes back the way it came.
    /// </summary>
    void PlayDrawnStride(float frames, int32_t goal, bool settling);

    /// <summary>
    /// Port-only (HDStops): whether the stride drawn on would settle to standing in place from where it is, its steps on
    /// the way no longer than <see cref="SettleMostSeconds"/> (else it drops to standing); false with none.
    /// </summary>
    bool DrawnSettlesNear() const;

    /// <summary>Port-only (HDStops): the gesture the legs are drawn in (the stride drawn on, else the playing one).</summary>
    int32_t DrawnGesture() const;

    /// <summary>Port-only (HDStops): the legs' frame as drawn.</summary>
    int32_t DrawnLegsFrame() const;

    /// <summary>Lifts off and touches down as a jump's legs come to those frames.</summary>
    void StepJump();
    /// <summary>
    /// Port-only (OB-294 fixed): the actor's part of the turn's end (<see cref="MCBaseObject::EndTurn"/>): what the
    /// original did to a mech as it drew it: a jump lifting off or touching down at the frame its legs have just come to,
    /// and a stride's mirrored parts kept half a cycle off, which decides when its gestures end.
    /// </summary>
    void EndTurn();
    /// <summary>Draws the jump's arc and landing point.</summary>
    void RenderJump();
    /// <summary>
    /// The parts in the order they're drawn (legs, then the arm nearer the back first), the left arm turned
    /// <paramref name="leftArmRotation"/>: the original's, which update steps the parts in too (<see cref="PartOrder"/>).
    /// </summary>
    std::array<MCMechPart, MechPartCount> PartsBackToFront(float leftArmRotation) const;
    /// <summary>
    /// Port-only (OB-330): the way the left side (as the parts are named, from the front) of
    /// <paramref name="mech"/>'s body points as it is down
    /// (MCBattleMechType::LeftSide); none while it is up or getting up, or where its hot spots aren't its art's.
    /// </summary>
    std::optional<MCVector3D> LeftSideDown(const MCBattleMech& mech) const;
    /// <summary>
    /// The order the parts are drawn in: <see cref="PartsBackToFront"/>, but for a mech that is down the arms by the way
    /// <paramref name="mech"/>'s body lies (OB-330).
    /// </summary>
    std::array<MCMechPart, MechPartCount> PartsDrawn(const MCBattleMech& mech, float leftArmRotation) const;

    /// <summary>
    /// Port-only (HD art): notes how the legs (shape <paramref name="legs"/>, in gesture <paramref name="gesture"/> at
    /// frame <paramref name="frame"/>) are drawn at <paramref name="facing"/> (<see cref="DrawnLegs"/>), and the frame
    /// and HD art pack's in-between to draw them as, where the pack has it: with HDTurns, the turn middle
    /// (MCSpriteTree::TurnMiddle); and drawn as they play (<paramref name="asPlayed"/>), the in-between of the way
    /// through their frame toward the next (<see cref="LegsStepNow"/>), of the turn middle too, so the foot they stand
    /// on stays put while the mech moves between frames. Each with where it lies round its frame.
    /// </summary>
    MCLegsDrawn LegsInBetween(int32_t gesture, int32_t frame, float facing, const MCShape& legs, bool asPlayed);

    /// <summary>
    /// Port-only (HD art): playing <paramref name="frames"/> frames, at frame <paramref name="frame"/>, the step of the
    /// way to the next frame its legs show (<see cref="LegsInBetweenSteps"/>), from the frame toward it; played
    /// backwards, from the frame before toward this one, the rest of the way. Between the frames the legs' art draws
    /// (<paramref name="drawn"/> of them: <see cref="MCLegsStepOf"/>). None in a frame's first step, when the next frame
    /// shown is the next gesture's, or stepped by hand.
    /// </summary>
    std::optional<MCLegsStep> LegsStepNow(int32_t frame, int32_t frames, int32_t drawn) const;

    /// <summary>
    /// The jump's or fall's height per frame of the legs: the mech type's gesture outline of
    /// <see cref="HeightsGesture"/>; empty when there is none.
    /// </summary>
    std::span<const float> FrameHeights() const;

    /// <summary>The height of <paramref name="frame"/> in <see cref="FrameHeights"/>; frames past the table hold its
    /// last height (OB-175: every mech's jump gesture has one frame more than its outline). 0 without a table.</summary>
    float FrameHeight(int32_t frame) const;

    /// <summary>The tree.</summary>
    std::shared_ptr<MCSpriteTree> MechTree;
    /// <summary>Each part's shape (expired once the cache drops it).</summary>
    MCMechParts<std::weak_ptr<MCShape>> PartShape{};
    /// <summary>Each part's frame (-1: not started).</summary>
    MCMechParts<int32_t> CurrentFrame{{-1, -1, -1, -1}};
    /// <summary>The order update steps the parts in: as they are drawn at the mech's own facing
    /// (<see cref="PartsBackToFront"/>).</summary>
    std::array<MCMechPart, MechPartCount> PartOrder{};
    /// <summary>Each part's frame rate (15 after init).</summary>
    MCMechParts<float> FrameRate{{15.0f, 15.0f, 15.0f, 15.0f}};
    /// <summary>Each part's time into its gesture.</summary>
    MCMechParts<float> CurrentTime{};
    /// <summary>Each part's frames played so far.</summary>
    MCMechParts<int32_t> LastFrame{};
    /// <summary>Each part's mirroring at its facing (update sets it); read by BattleMech::update.</summary>
    MCMechParts<int32_t> Reverse{{ActorUnset, ActorUnset, ActorUnset, ActorUnset}};
    /// <summary>Port-only: each part's mirroring as last drawn.</summary>
    MCMechParts<int32_t> ShownReverse{{ActorUnset, ActorUnset, ActorUnset, ActorUnset}};
    /// <summary>The gesture playing.</summary>
    int32_t CurrentGesture = 0;
    /// <summary>The gesture to move to (-1: none).</summary>
    int32_t GestureGoal = -1;
    /// <summary>The playing gesture's state gesture, used by the transitions.</summary>
    int32_t CurrentStateGesture = 0;
    /// <summary>The transition's step: the column of the transition table row that gave the playing gesture.</summary>
    int32_t TransitionStep = ActorUnset;
    /// <summary>The transition's next gesture (-1: the playing one is its last, or no transition).</summary>
    int32_t NextGesture = -1;
    /// <summary>
    /// The speed GetVelocityMagnitude gives for the jump and gestures 12 and 13: <see cref="JumpSpeed"/> while
    /// airborne, else 0.
    /// </summary>
    float JumpVelocity = 0.0f;
    /// <summary>The gesture whose outline gives <see cref="FrameHeights"/> (the jump or the fall), -1 for none.</summary>
    int32_t HeightsGesture = -1;
    /// <summary>Whether the mech is jumping (read by BattleMech::setControlSettings).</summary>
    bool InJump = false;
    /// <summary>Set to 4 by <see cref="SetJumpParameters"/>.</summary>
    float JumpParameter = 0.0f;
    /// <summary>Where the jump lands.</summary>
    MCVector3D JumpGoal;
    /// <summary>The unit vector from where the jump started towards <see cref="JumpGoal"/>.</summary>
    MCVector3D JumpDirection{ActorUnsetF, ActorUnsetF, ActorUnsetF};
    /// <summary>Set once <see cref="SetJumpParameters"/> has set a jump up.</summary>
    bool JumpSetup = false;
    /// <summary>The jump's ground speed (set when the jump gesture starts; JumpVelocity takes it once airborne).</summary>
    float JumpSpeed = 0.0f;
    /// <summary>Set from <see cref="LiftOffFrame"/> to <see cref="TouchDownFrame"/> of the jump.</summary>
    bool Airborne = false;
    /// <summary>Port-only (MovesAhead): the state its first steps whichever way it's sent were last asked for in.</summary>
    std::optional<MCOpeningAsked> OpeningAsked;
    /// <summary>The jump's first climbing frame after the crouch.</summary>
    int32_t LiftOffFrame = ActorUnset;
    /// <summary>The jump's first frame going down again after the climb.</summary>
    int32_t TouchDownFrame = ActorUnset;
    /// <summary>Set when the right arm is blown off: it is no longer drawn or animated.</summary>
    bool RightArmGone = false;
    /// <summary>Set when the left arm is blown off: it is no longer drawn or animated.</summary>
    bool LeftArmGone = false;
    /// <summary>Port-only (HD art's arms): the right and left arms as last drawn.</summary>
    MCDrawnArm DrawnRightArm;
    MCDrawnArm DrawnLeftArm;
    /// <summary>Whether a transition plays (SetGestureGoal fails).</summary>
    bool InTransition = false;
    /// <summary>
    /// Set when the playing gesture has played out (or reached the special frame its transition leaves at): the next
    /// update moves on to <see cref="NextGesture"/>.
    /// </summary>
    bool GestureDone = false;
    /// <summary>Whether the gesture plays from its last frame to its first.</summary>
    bool PlayBackwards = false;
    /// <summary>Set by <see cref="SetGesture"/> until the next update.</summary>
    bool GestureSet = false;
    /// <summary>Whether a gesture goal is pending.</summary>
    bool GoalPending = false;
    /// <summary>
    /// The paint scheme: which fade table render draws the 'Mech through (-1 = none). Set from the part's or the
    /// pilot's <c>PaintScheme</c> by <c>Scenario::createPartObject</c>.
    /// </summary>
    int32_t FadeTableIndex = -1;
    /// <summary>Set while the mech lies on the ground holding the last frame of gesture 0x17 or 0x18.</summary>
    bool LyingStill = false;
    /// <summary>
    /// The fall (or a fall-down gesture of a mech with a reverse flag) still has to turn the mech round: done by the
    /// fall gesture or gesture 22, depending on <c>StupidJamieReverseFlag</c>.
    /// </summary>
    bool FallTurnPending = false;
    /// <summary>The mech has to turn round when it next reaches a standing gesture (0 to 2).</summary>
    bool StandTurnPending = false;
    /// <summary>Set when a gesture leads into a fall-down one that starts at <see cref="FallStartFrame"/>.</summary>
    int32_t FallStartPending = ActorUnset;
    /// <summary>The frame the next fall-down gesture starts at (valid while FallStartPending is set).</summary>
    int32_t FallStartFrame = ActorUnset;
    /// <summary>Set by the falling and getting-up gestures: the body can't turn (MechDynamics).</summary>
    bool BodyTurnLocked = false;
    /// <summary>Set with <see cref="BodyTurnLocked"/>: the torso and arms can't turn either.</summary>
    bool UpperBodyLocked = false;
    /// <summary>The shape's top-left offset from its hotspot (-25 before a shape).</summary>
    float ShapeMinX = -25.0f;
    float ShapeMinY = -25.0f;
    /// <summary>The shape's size (25 before a shape).</summary>
    float ShapeMaxX = 25.0f;
    float ShapeMaxY = 25.0f;
    /// <summary>
    /// Set by BattleMech::update when the dead mech blows up: the torso is no longer drawn and the mech stays in a
    /// lying gesture (0x17 or 0x18).
    /// </summary>
    bool Wrecked = false;
    /// <summary>The stop countdown (5 when a path has steps left; 0 stops).</summary>
    float StopCountdown = 0.0f;
    /// <summary>Whether the arms are in the gun pose.</summary>
    bool InCombatMode = false;
    /// <summary>The arms are going up into the gun pose.</summary>
    bool CombatModeRaising = false;
    /// <summary>The arms are coming down from the gun pose.</summary>
    bool CombatModeLowering = false;
    /// <summary>Set when the gun pose starts changing: the next update starts the upper body's change gesture.</summary>
    int32_t CombatModeChanged = ActorUnset;
    /// <summary>
    /// Port-only (HDTurns): the facing the mech is drawn at, following its own (MCActorFacing) at
    /// <see cref="TurnEaseRate"/>, never more than <see cref="TurnLagMost"/> behind; its own while HDTurns is off. Set
    /// by each update.
    /// </summary>
    std::optional<float> TurnedFacing;
    /// <summary>
    /// Turns <paramref name="mech"/> half round at once for a gesture whose art is drawn the other way round (getting up
    /// off its front). Port-only (HDTurns): as drawn too, not eased, or it would swing round where it lies.
    /// </summary>
    auto TurnArtAround(MCBattleMech& mech) -> void;
    /// <summary>
    /// Port-only (HDTurns): the facing the legs are drawn at, showing their drawing nearest <see cref="TurnedFacing"/>,
    /// held until it is <see cref="TurnHoldPast"/> past halfway to the next (MCSpriteTree::ShownRotation). Set by each
    /// update; none while HDTurns is off.
    /// </summary>
    std::optional<float> LegsRotation;
    /// <summary>
    /// Port-only (HDTurns): the way the torso is drawn turned, as <see cref="LegsRotation"/>: its drawing nearest
    /// <see cref="TurnedFacing"/> with the torso's turn, held; the arms are drawn turned from it.
    /// </summary>
    std::optional<float> UpperRotation;
    /// <summary>
    /// Port-only (HDFootprints): how the legs were last drawn, in gesture <see cref="DrawnLegsGesture"/>: the way their
    /// facing (or turn middle) points and whether mirrored (MCSpriteTree::DrawnFacing). Set by each render.
    /// </summary>
    std::optional<MCDrawnFacing> DrawnLegs;
    int32_t DrawnLegsGesture = -1;
    /// <summary>
    /// Port-only (MechBraking): set by the mover (MCBattleMech::PlanStop) while the mech brakes to a halt where its move
    /// ends: the transition to a stand plays out the stride, then the stopping art (MCStopTransition), and the move
    /// ending doesn't stop it dead (<see cref="CheckStop"/>). Cleared once it stands.
    /// </summary>
    bool PlannedStop = false;
    /// <summary>
    /// Port-only (MechBraking): the walk strides a run's planned stop plays beyond its own before its walk to
    /// stand (up to <see cref="StopWalksMost"/>). Cleared with the stop.
    /// </summary>
    int32_t ExtraWalks = 0;
    /// <summary>
    /// Port-only (MechBraking): the pace planned for a run's stop's walk strides (a scale on their frame rate,
    /// as a stride's). Cleared with the stop.
    /// </summary>
    float PlannedWalkRate = 1.0f;
    /// <summary>
    /// Port-only (MechBraking): the scale on the legs' frame rate the mover fits the stride and stop with (1 as the
    /// original).
    /// </summary>
    float StrideRate = 1.0f;
    /// <summary>Port-only (MechBraking): the stop playing is a quick stop (<see cref="QuickStop"/>).</summary>
    bool QuickStopped = false;
    /// <summary>
    /// Port-only (MechBraking): the pilot was told to STOP (MCMechWarrior::OrderStop), so the move's end is
    /// the player's, not a unit in its way: <see cref="QuickStop"/> brakes it. Till a new move.
    /// </summary>
    bool QuickStopAsked = false;
    /// <summary>Port-only (MechBraking): the stride's frame a quick stop gives way at.</summary>
    std::optional<int32_t> QuickGiveWay;
    /// <summary>Port-only (MechBraking): the walk to stand's frame a quick stop goes in at.</summary>
    std::optional<int32_t> QuickEntry;
    /// <summary>Port-only (MechBraking): a quick stop's stride goes round its end before it gives way.</summary>
    bool QuickLoops = false;
    /// <summary>
    /// Port-only (HDStops): the stride drawn on while the mech stands with its move held up, and until its stride is in
    /// step with it again (<see cref="StepDrawnStride"/>); none while the mech is drawn as it plays.
    /// </summary>
    std::optional<MCDrawnStride> DrawnStride;
    /// <summary>Port-only (HDStops): where the mech was at the last update.</summary>
    std::optional<MCVector3D> LastPosition;
    /// <summary>
    /// Port-only (HDStops): the foot a walking or running mech stands on, and the ground's height under it.
    /// </summary>
    struct PlantedFoot
    {
        int32_t Gesture = 0;
        size_t Foot = 0;
        float Height = 0.0f;
    };

    /// <summary>Port-only (HDStops): the foot the mech last stood on (<see cref="PlantedLift"/>).</summary>
    std::optional<PlantedFoot> Planted;
    /// <summary>Port-only (HDStops): the way the mech last moved, along the ground (a unit long).</summary>
    std::optional<std::array<float, 2>> MovedWay;
    /// <summary>
    /// Port-only (HDStops): how far above the mech's height (the ground's under its middle) it is drawn, world units
    /// (a window pixel each, up): <see cref="StepDrawnHeight"/>'s.
    /// </summary>
    float DrawnLift = 0.0f;
    /// <summary>Port-only (HDStops): how far the lift is eased in, 0 to 1 (<see cref="LiftEaseSeconds"/>).</summary>
    float LiftShare = 0.0f;
    /// <summary>Port-only (HDStops): the lift the mech last walked or ran at, eased out as it stops.</summary>
    float WalkLift = 0.0f;

    /// <summary>
    /// Port-only (HDStops): the seconds the lift eases in over as the mech walks off, and out as it stops.
    /// </summary>
    static constexpr float LiftEaseSeconds = 0.3f;
    /// <summary>
    /// Port-only (HDStops): the share of a walk's or run's frames over which the height eases to the next foot's before
    /// it comes down.
    /// </summary>
    static constexpr float LandingEaseShare = 0.25f;
};

/// <summary>
/// Port-only: PREFS "HDStops": 1 has a mech that stops dead mid-stride with its move held up (yielding to a unit in its
/// way, or waiting on its next path) hold its stride as drawn, and walk on from it, its legs following the ground it
/// covers, rather than drop to standing and start a stride afresh; 0 as the original. Off by default.
/// </summary>
extern int GHdStops;

/// <summary>
/// Port-only (HDStops): the longest a mech stands still with its stride held, seconds (a mech yields to a unit in its way
/// for its CrashYieldTime, 2): then it settles to standing in place.
/// </summary>
inline constexpr float HoldMostSeconds = 3.0f;

/// <summary>
/// Port-only (HDStops): the longest a stride settling in place steps on (or back) to where it gives way to stopping,
/// seconds (it steps faster than it plays, MaxStrideRate); from further it would walk on the spot, so it drops to standing
/// as the original does.
/// </summary>
inline constexpr float SettleMostSeconds = 0.4f;

/// <summary>
/// Port-only: PREFS "HDTurns": 1 eases a mech's turns as drawn (<see cref="TurnEaseRate"/>; it turns as the original
/// does, and its torso and arms are drawn turned from the eased facing as from its own), draws its legs halfway
/// between their stored facings where the HD art pack has those middles (MCSpriteTree::TurnMiddle), and draws each part
/// (legs, torso, the arms from the torso) at its drawing nearest the way it faces, held a little past halfway to the
/// next (MCSpriteTree::ShownRotation), where the original shows the one before it: a mech walking a diagonal a degree
/// or two either side of a stored facing swapped between it and the one before, its stride jumping and its torso
/// turning back against its sway; 0 as the original. Off by default.
/// </summary>
extern int GHdTurns;

/// <summary>
/// Port-only (HDSmoothMotion's mechs, camera/MCCamera.h; alone, the tool flag --hd-smooth-place): 1 draws a mech's parts,
/// their sun shadows and its overlays where it is, past the whole window pixel the original rounds it down to
/// (MCElement::SubPixel, MCAppearance::DrawnShift), so a walking mech moves evenly instead of a pixel at a time; 0 as
/// the original.
/// </summary>
extern int GHdSmoothPlace;

/// <summary>
/// Port-only (HDTurns): how fast a mech's drawn facing follows its facing, degrees a second (its pivot rate's floor; it
/// turns walking at 720 or more, a corner in a frame or two).
/// </summary>
inline constexpr float TurnEaseRate = 180.0f;

/// <summary>Port-only (HDTurns): how far a mech's drawn facing may lag its facing, in degrees.</summary>
inline constexpr float TurnLagMost = 90.0f;

/// <summary>
/// Port-only (HDTurns): how far past halfway to the next of a part's drawings the way it faces goes before it shows that
/// one, in degrees (MCSpriteTree::ShownRotation): a mech walking a diagonal wobbles about 3 either side of its way (the
/// canyon's Mad Cat 41.6 to 46.9).
/// </summary>
inline constexpr float TurnHoldPast = 4.0f;

/// <summary>
/// Port-only (HDTurns): <paramref name="shown"/> turned the short way toward <paramref name="facing"/> by at most
/// <paramref name="maxTurn"/> degrees, then brought within <paramref name="lagMost"/> of it; -180 to 180.
/// </summary>
float MCEaseFacing(float shown, float facing, float maxTurn, float lagMost);

/// <summary>The frames of a jump in the air.</summary>
struct MCJumpFrames
{
    /// <summary>The first frame climbing after the crouch (0 when there is none).</summary>
    int32_t LiftOff = 0;
    /// <summary>The first frame going down again after the climb (0 when there is none).</summary>
    int32_t TouchDown = 0;
};

/// <summary>Where a jump leaves the ground and comes down, from the height of each of its frames.</summary>
MCJumpFrames MCFindJumpFrames(std::span<const float> heights);

/// <summary>
/// Whether a mech's left arm is drawn before its torso, as the far arm, when it faces <paramref name="rotation"/> degrees:
/// at a facing to the mech's left side, taken round to -180..180 as its art is (OB-284).
/// </summary>
bool MCLeftArmDrawnFar(float rotation);

/// <summary>
/// Whether a mech's left arm is further from the camera than its right, the way its body's left side points
/// (<paramref name="left"/>, MCBattleMechType::LeftSide) as drawn at <paramref name="facing"/>: mirrored, the other arm's
/// art at the other side's facing (OB-330). None where they are about as far, which a frame's tilt would change.
/// </summary>
std::optional<bool> MCLeftArmFar(const MCVector3D& left, const MCDrawnFacing& facing);

/// <summary>The index of <paramref name="rotation"/> degrees among <paramref name="numRotations"/> + 1 facings (at most 31).</summary>
int32_t CalcRotation(float rotation, int32_t numRotations);

/// <summary>Debug single-stepping of mech animation (the scenario's "SingleStep").</summary>
extern int SingleStepMode;
