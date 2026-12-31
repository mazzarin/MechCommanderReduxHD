#pragma once

#include "object/MCMechGameSystem.h"
#include "object/MCObjectType.h"

class MCDynamicsType;
class MCFile;
class MCFitIniFile;

/// <summary>The object type of the sparks a hit item throws (MCBattleMech::HitInventoryItem).</summary>
inline constexpr uint32_t MechHitSparksType = 0x3f;
/// <summary>The object type of each jump jet's flame as a mech jumps (MCBattleMech::CreateJumpFX).</summary>
inline constexpr uint32_t MechJumpJetType = 0x1c6;
/// <summary>The object type of the ejection seat's beam as a pilot ejects (MCBattleMech's ejection).</summary>
inline constexpr uint32_t MechEjectionBeamType = 0x1e4;
/// <summary>The explosion where a jumping mech lands on another unit (MCBattleMechType::HandleCollision).</summary>
inline constexpr uint32_t MechLandingExplosionType = 0x290;

/// <summary>The hot spots at a mech's gun ends that go up with its arms (OB-306), and the shoulders they turn about, in
/// the hot spot files' units, as the art of tree <see cref="Tree"/> (its FIT name) draws them.</summary>
struct MCArmGuns
{
    std::string_view Tree;
    uint32_t Left = 0;
    uint32_t Right = 0;
    float ShoulderFront = 0.0f;
    float ShoulderUp = 0.0f;
};

/// <summary>A mech type: the mech file's header, internal structure, debris, dynamics and movement settings, and the
/// appearance's hot spots.</summary>
/// <remarks>Original source: <c>object\mech.cpp</c>.</remarks>
class MCBattleMechType : public MCObjectType
{
public:
    /// <summary>Debris pieces -1; crash avoidance from the "Mech:Movement" defaults.</summary>
    MCBattleMechType();
    ~MCBattleMechType() override;

    /// <summary>
    /// Reads the mech file: "General" (id, type, name, chassis, tonnage, explosion, endo steel, internal structure
    /// tonnage), "InternalStructure", "Debris", "Dynamics", "MovementSystem", hot spots, then the common type data.
    /// </summary>
    /// <returns>0, -1 for the wrong file type, -0x5fffd for the wrong dynamics type, or the error of the part that
    /// failed.</returns>
    int32_t Init(MCFile& objFile, uint32_t fileSize) override;
    /// <summary>Makes a <see cref="MCBattleMech"/> of this type and gives it the next object id.</summary>
    std::shared_ptr<MCBaseObject> CreateInstance() override;
    /// <summary>
    /// Port-only: <see cref="MCObjectType::MadeTypes"/>, with the type's own: a hit item's sparks, the jump jets' flames,
    /// the ejection seat's beam, a landing's explosion and the arms thrown off (none below 1: 0xffffffff is -1).
    /// </summary>
    std::vector<int32_t> MadeTypes() const override
    {
        return MadeTypesAnd({MechHitSparksType, MechJumpJetType, MechEjectionBeamType, MechLandingExplosionType,
                             RightArmDebrisId, LeftArmDebrisId});
    }

    /// <summary>Ramming, jumping onto, trees, buildings and train cars against a mech of this type.</summary>
    int HandleCollision(MCGameObject& collidee, MCGameObject& collider) override;
    /// <summary>Kills the mech: disables its sensor, alarms its pilot, destroys every location and sets the
    /// friendly/enemy destroyed flag (a withdrawing mech only leaves the interface).</summary>
    int HandleDestruction(MCGameObject& collidee, uint32_t colliderId) override;
    /// <summary>
    /// Reads the appearance's hot spots: the mech file's "HotSpots" block, then the .hsp (hot spot packets), .out
    /// (outlines), .inf (packet counts) and .jmp (jump jet offsets) files.
    /// </summary>
    /// <returns>0, or the first error.</returns>
    int32_t LoadHotSpots(MCFitIniFile& mechFile);
    /// <summary>
    /// Lays out <see cref="HotSpotPackets"/> from the gestures' raw packets as the original read them: a packet
    /// shorter than its declared hot spots reads on into the blocks the type data heap put before it.
    /// </summary>
    void LayOutHotSpotPackets(const std::vector<std::vector<uint8_t>>& packets);
    /// <summary>
    /// OB-305 (fixed): a hot spot's frame further off than a 'Mech could reach takes the frame before's. One of the
    /// Hollander's is 310 billion units up in 1998's file, so a shot from that arm then never came down.
    /// </summary>
    void ReplaceWildHotSpots();
    /// <summary>
    /// OB-305 (fixed): a run whose packet, of hash <paramref name="runPacket"/>, is one 1998 shipped with hot spots in the
    /// wrong place has them where they stand on the body as the 'Mech walks, moving with the run's own body. The Thor's
    /// guns and legs were 120 units up, twice its height: its shots left from the air over it as it ran, and those at
    /// its legs went over it. The Uller's guns were all on its left, its legs 40 units to the left of it.
    /// </summary>
    void PlaceRunHotSpots(uint64_t runPacket);
    /// <summary>
    /// OB-306 (fixed): a 'Mech whose stand packet, of hash <paramref name="standPacket"/>, is the JagerMech's as 1998
    /// shipped it is drawn firing from its arms while it aims (<see cref="ArmGuns"/>). The files have no place for guns
    /// held up, so its shots left from where the arms hang, at its knees: off both its arms and its body.
    /// </summary>
    void FindArmGuns(uint64_t standPacket);
    /// <summary>
    /// OB-306 (fixed): the offset of an arm's hot spot <paramref name="hotSpot"/> (one of <see cref="ArmGuns"/>) with
    /// the arm turned up about its shoulder, <paramref name="raised"/> of the way from hanging (0) to level (1).
    /// </summary>
    MCVector3D RaisedArmOffset(uint32_t hotSpot, float raised) const;
    /// <summary>
    /// Port-only (OB-330): the way the body's left side points at <paramref name="frame"/> of hot spot packet
    /// <paramref name="packet"/> (MCMechActor::GetHotSpotIndex), a unit vector: x its left and y ahead as it stands, z up.
    /// The hot spots on its upper body move as one: the widest three that keep their places from each other say how it
    /// has turned since standing. None where no three do. Left as the drawn parts are named, from the front (the side of
    /// MCMechPart::LeftArm): the mech's own right.
    /// </summary>
    std::optional<MCVector3D> LeftSide(uint32_t packet, int32_t frame) const;
    /// <summary>The hot spot offsets of <paramref name="gesture"/>: frames × hot spots × (x, y, z).</summary>
    std::span<const float> GestureHotSpots(uint32_t gesture) const
    {
        return std::span<const float>(HotSpotPackets[gesture]).subspan(3);
    }

    /// <summary>
    /// The (x, y, z) at place <paramref name="index"/> of <paramref name="gesture"/>'s packet. Place -1 is the three
    /// floats before it, so places count from those.
    /// </summary>
    MCVector3D HotSpotOffset(uint32_t gesture, int32_t index) const
    {
        const auto at = std::span<const float>(HotSpotPackets[gesture]).subspan(static_cast<size_t>(index + 1) * 3, 3);
        return {at[0], at[1], at[2]};
    }

    /// <summary>The outline packet of <paramref name="gesture"/> as floats (the jump and fall heights), empty where
    /// the gesture has none.</summary>
    std::span<const float> GestureOutline(uint32_t gesture) const;

    /// <summary>The offset of jump jet <paramref name="jet"/> at frame <paramref name="frame"/> of the jump, from
    /// <see cref="JumpData"/>; frames past the file's hold its last one.</summary>
    MCVector3D JumpJetOffset(int32_t jet, int32_t frame) const;

    /// <summary>"ID".</summary>
    uint32_t MechId = 0;
    /// <summary>"Name".</summary>
    std::string Name;
    /// <summary>"Type", mapped.</summary>
    uint8_t MechType = 0;
    /// <summary>"Chassis".</summary>
    uint8_t Chassis = 0;
    /// <summary>"TonnageClass".</summary>
    float TonnageClass = 0.0f;
    /// <summary>"EndoSteel".</summary>
    uint32_t EndoSteel = 0;
    /// <summary>"InternalStructureTonnage".</summary>
    float InternalStructureTonnage = 0.0f;
    /// <summary>"InternalStructure" per body location.</summary>
    uint8_t InternalStructure[NumMechBodyLocations] = {};
    /// <summary>The dynamics type ("Dynamics" block, type 1).</summary>
    std::shared_ptr<MCDynamicsType> DynamicsType;
    /// <summary>The hot spot file's last packet: 32 bytes per gesture.</summary>
    std::vector<uint8_t> HotSpotData;
    /// <summary>"numHotSpotPackets" of the .inf file: one per gesture.</summary>
    uint32_t NumHotSpotPackets = 0;
    /// <summary>"numWeapons".</summary>
    uint32_t NumWeapons = 0;
    /// <summary>"numOthers".</summary>
    uint32_t NumOthers = 0;
    /// <summary>"numFramesPerHotSpot" per gesture (one slot more than the gestures, zero).</summary>
    std::vector<uint32_t> NumFramesPerHotSpot;
    /// <summary>The mech file's "weapon%d" hot spot entries: where each weapon is mounted (1 torso, 2 left arm, 3
    /// right arm).</summary>
    std::vector<uint32_t> WeaponHotSpots;
    /// <summary>The .jmp file: the jump jets' offsets per frame.</summary>
    std::vector<float> JumpData;
    /// <summary>The jump jets a .jmp file holds, one after the other: all its frames of one, then the other's.</summary>
    static constexpr size_t JumpJetCount = 2;
    /// <summary>The .out file's packet per gesture (empty where it has none; one slot more than the gestures).</summary>
    std::vector<std::vector<uint8_t>> GestureOutlines;
    /// <summary>"FootprintType".</summary>
    int32_t FootprintType = 1;
    /// <summary>"RightArmPiece": the debris type of the right arm, -1 for none.</summary>
    uint32_t RightArmDebrisId = 0xffffffff;
    /// <summary>"LeftArmPiece".</summary>
    uint32_t LeftArmDebrisId = 0xffffffff;
    /// <summary>"DestroyedPiece".</summary>
    uint32_t DestroyedPiece = 0xffffffff;
    /// <summary>"CrashAvoidSelf".</summary>
    int32_t CrashAvoidSelf = 0;
    /// <summary>"CrashAvoidPath".</summary>
    int32_t CrashAvoidPath = 0;
    /// <summary>"CrashBlockSelf".</summary>
    int32_t CrashBlockSelf = 0;
    /// <summary>"CrashBlockPath".</summary>
    int32_t CrashBlockPath = 0;
    /// <summary>"CrashYieldTime".</summary>
    float CrashYieldTime = 0.0f;
    /// <summary>"ExplosionDamage".</summary>
    float ExplDmg = 0.0f;
    /// <summary>"ExplosionRadius".</summary>
    float ExplRad = 0.0f;
    /// <summary>
    /// Each gesture's hot spot packet as the original read it: three floats before it, then its offsets, then what
    /// lay past it, up to the declared hot spots (see <see cref="LayOutHotSpotPackets"/>). The Commando's (cm.hsp)
    /// gestures 0-14 hold 3 hot spots, not numWeapons + numOthers = 6.
    /// </summary>
    std::vector<std::vector<float>> HotSpotPackets;
    /// <summary>The floats each gesture's packet holds in the file.</summary>
    std::vector<uint32_t> HotSpotPacketShippedFloats;
    /// <summary>OB-306 (fixed): the arms' hot spots that go up with the arms; none but for the JagerMech.</summary>
    std::optional<MCArmGuns> ArmGuns;
};
