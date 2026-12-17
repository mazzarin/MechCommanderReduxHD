#include "stdafx.h"
#include "sprite/MCSpriteTree.h"
#include "main/MCMissionGlobals.h"
#include "sprite/MCHdArt.h"
#include "sprite/MCInBetween.h"
#include "sprite/MCMechActor.h"
#include "sprite/MCMechStops.h"
#include "sprite/MCShape.h"
#include "sprite/MCSpriteMath.h"

namespace
{
    /// <summary>Leg rotations per gesture.</summary>
    constexpr int32_t LegRotationCount = 9;

    /// <summary>The default gesture transition table (a tree's FIT "TransitionArray" replaces it).</summary>
    constexpr MCTransitionTable DefaultTransitions = {
        -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, 1,  2,  -1, -1, -1, -1, -1, -1, -1, -1, 1,  2,  3,  4,  -1, -1, -1, -1,
        -1, -1, 1,  2,  3,  4,  6,  7,  -1, -1, -1, -1, 1,  2,  10, 9,  -1, -1, -1, -1, -1, -1, 1,  2,  3,  11, -1, -1,
        -1, -1, -1, -1, 1,  2,  20, 2,  -1, -1, -1, -1, -1, -1, 19, 15, 23, -1, -1, -1, -1, -1, -1, -1, 18, 14, 24, -1,
        -1, -1, -1, -1, -1, -1, 1,  0,  -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, 3,  4,
        -1, -1, -1, -1, -1, -1, -1, -1, 3,  4,  6,  7,  -1, -1, -1, -1, -1, -1, 10, 9,  -1, -1, -1, -1, -1, -1, -1, -1,
        3,  11, -1, -1, -1, -1, -1, -1, -1, -1, 20, 2,  -1, -1, -1, -1, -1, -1, -1, -1, 19, 15, 23, -1, -1, -1, -1, -1,
        -1, -1, 18, 14, 24, -1, -1, -1, -1, -1, -1, -1, 2,  1,  0,  -1, -1, -1, -1, -1, -1, -1, 2,  -1, -1, -1, -1, -1,
        -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, 6,  7,  -1, -1, -1, -1, -1, -1, -1, -1, 5,  10, 9,  -1,
        -1, -1, -1, -1, -1, -1, 11, -1, -1, -1, -1, -1, -1, -1, -1, -1, 20, 2,  -1, -1, -1, -1, -1, -1, -1, -1, 15, 23,
        -1, -1, -1, -1, -1, -1, -1, -1, 14, 24, -1, -1, -1, -1, -1, -1, -1, -1, 2,  1,  0,  -1, -1, -1, -1, -1, -1, -1,
        2,  -1, -1, -1, -1, -1, -1, -1, -1, -1, 4,  -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1,
        -1, -1, 10, 9,  -1, -1, -1, -1, -1, -1, -1, -1, 11, -1, -1, -1, -1, -1, -1, -1, -1, -1, 20, 2,  -1, -1, -1, -1,
        -1, -1, -1, -1, 17, 15, 23, -1, -1, -1, -1, -1, -1, -1, 16, 14, 24, -1, -1, -1, -1, -1, -1, -1, 2,  1,  0,  -1,
        -1, -1, -1, -1, -1, -1, 2,  -1, -1, -1, -1, -1, -1, -1, -1, -1, 2,  3,  4,  -1, -1, -1, -1, -1, -1, -1, 2,  3,
        4,  6,  7,  -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, 3,  11, -1, -1, -1, -1, -1, -1, -1, -1,
        20, 2,  -1, -1, -1, -1, -1, -1, -1, -1, 3,  15, 23, -1, -1, -1, -1, -1, -1, -1, 3,  14, 24, -1, -1, -1, -1, -1,
        -1, -1, 2,  1,  0,  -1, -1, -1, -1, -1, -1, -1, 2,  -1, -1, -1, -1, -1, -1, -1, -1, -1, 4,  -1, -1, -1, -1, -1,
        -1, -1, -1, -1, 6,  7,  -1, -1, -1, -1, -1, -1, -1, -1, 10, 9,  -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1,
        -1, -1, -1, -1, -1, -1, 20, 2,  -1, -1, -1, -1, -1, -1, -1, -1, 15, 23, -1, -1, -1, -1, -1, -1, -1, -1, 14, 24,
        -1, -1, -1, -1, -1, -1, -1, -1, 1,  0,  -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1,
        3,  4,  -1, -1, -1, -1, -1, -1, -1, -1, 3,  4,  6,  7,  -1, -1, -1, -1, -1, -1, 10, 9,  -1, -1, -1, -1, -1, -1,
        -1, -1, 3,  11, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1,
        -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, 22, 1,  0,  -1, -1, -1, -1, -1, -1, -1, 22, 2,  -1, -1,
        -1, -1, -1, -1, -1, -1, 22, 3,  4,  -1, -1, -1, -1, -1, -1, -1, 22, 3,  4,  6,  7,  -1, -1, -1, -1, -1, 22, 10,
        9,  -1, -1, -1, -1, -1, -1, -1, 22, 3,  11, -1, -1, -1, -1, -1, -1, -1, 22, 20, 2,  -1, -1, -1, -1, -1, -1, -1,
        -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, 21, 22, 1,  0,  -1, -1, -1, -1,
        -1, -1, 21, 22, 2,  -1, -1, -1, -1, -1, -1, -1, 21, 22, 3,  4,  -1, -1, -1, -1, -1, -1, 21, 22, 3,  4,  6,  7,
        -1, -1, -1, -1, 21, 22, 10, 9,  -1, -1, -1, -1, -1, -1, 21, 22, 3,  11, -1, -1, -1, -1, -1, -1, 21, 22, 20, 2,
        -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1};

    /// <summary>A whole turn and half of one, in degrees.</summary>
    constexpr float FullTurn = 360.0f;
    constexpr float HalfTurn = 180.0f;
    /// <summary>How far a turn middle lies from one facing to the next.</summary>
    constexpr float Halfway = 0.5f;

    /// <summary>Upper-body rotations per gesture: 17 when the part is mirrored, else 32.</summary>
    auto PartRotations(bool symmetrical) -> int32_t
    {
        return symmetrical ? 0x11 : 0x20;
    }

    /// <summary>Whether <paramref name="part"/> (the tree's numbering) is mirrored in the gesture.</summary>
    auto PartSymmetrical(const MCGestureData& data, int32_t part) -> bool
    {
        return (data.Symmetrical && part == 1) || part == 0 || (data.ArmSymmetrical && part > 1);
    }

    /// <summary>
    /// Wraps <paramref name="rotation"/> into -180..180, then mirrors it (returning true) when the part is
    /// <paramref name="symmetrical"/>, or wraps negatives to 0..360 when not.
    /// </summary>
    auto Facing(bool symmetrical, float& rotation) -> bool
    {
        if (rotation > 180.0)
        {
            rotation = (rotation - 180.0f) - 180.0f;
        }
        else if (rotation < -180.0)
        {
            rotation = rotation + 180.0f + 180.0f;
        }

        if (rotation < 0.0 && symmetrical)
        {
            rotation = -rotation;
            return true;
        }

        if (rotation < 0.0)
        {
            rotation = static_cast<float>(rotation + 360.0);
        }

        return false;
    }

    /// <summary>A gesture's frame rate, made positive.</summary>
    auto PositiveRate(const MCGestureData& data) -> float
    {
        return data.FrameRate < 0.0 ? -data.FrameRate : data.FrameRate;
    }

    /// <summary>Whether <paramref name="gesture"/> (falls, deaths and the like: 14..19 and 21..24) has only every fourth facing.</summary>
    auto EveryFourthFacing(int32_t gesture) -> bool
    {
        return (gesture > 0xd && gesture < 0x14) || (gesture > 0x14 && gesture < 0x19);
    }

    /// <summary>
    /// Whether <paramref name="gesture"/> has its two legs do different things (starting, stopping, changing pace, the
    /// limp and the jump), so its art mirrored is another step: the HD pack's turn middles toward a mirrored facing, made
    /// of the two, lose much of a leg (up to two thirds). Standing and an even stride's, half a cycle on, are whole.
    /// </summary>
    auto LeadsWithOneLeg(int32_t gesture) -> bool
    {
        constexpr int32_t StandToBack = 10;
        constexpr int32_t Jump = 20;
        return gesture == MCStopGesture::StandToWalk || gesture == MCStopGesture::WalkToStand ||
               gesture == MCStopGesture::WalkToRun || gesture == MCStopGesture::RunToWalk || gesture == StandToBack ||
               gesture == MCLimpGesture || gesture == Jump;
    }

    /// <summary>The step between the facings a gesture with every fourth facing only has.</summary>
    constexpr int32_t FourthFacingStep = 4;

    /// <summary>
    /// Port-only (HD art's read-ahead, MCHdArt::SetNeighbours; MCSpriteTree::PacketsAhead's whole packets): how many
    /// facings on each side of a part's own have their frames read with it: the legs turn with the mech's way; the torso
    /// and arms with its aim too, and faster.
    /// </summary>
    constexpr int32_t LegNeighbours = 1;
    constexpr int32_t UpperNeighbours = 2;
    /// <summary>Port-only: where a packet's part PAK sits in the key it is asked for by (MCSpriteTree::PacketsAhead).</summary>
    constexpr int32_t PartKeyShift = 32;
    /// <summary>
    /// Port-only: the key's bits for a packet's start asked apart from it whole (MCSpriteTree::PacketsAhead, its first
    /// frames or its last), so one asked for never stops another.
    /// </summary>
    constexpr uint64_t FirstFramesKey = uint64_t{1} << 63;
    constexpr uint64_t LastFramesKey = uint64_t{1} << 62;
    /// <summary>
    /// Port-only: where the frame a packet's start is asked from sits in its key (MCGestureStart::First), above the part
    /// PAK's bits and below the start's own, so starts from different frames are each asked for; and above it the frames
    /// asked for (MCGestureStart::Count), so a longer start from the same frame is asked for too (the readers ask none of
    /// the frames already asked: its frames past the shorter one's).
    /// </summary>
    constexpr int32_t FirstFrameKeyShift = 40;
    constexpr int32_t FirstFrameKeyBits = 12;
    constexpr int32_t CountKeyShift = FirstFrameKeyShift + FirstFrameKeyBits;
    constexpr int32_t CountKeyBits = 10;
    static_assert(CountKeyShift + CountKeyBits <= 62, "a start's frames sit below its own bits (LastFramesKey's)");

    /// <summary>
    /// The fall a fall from a run looks most like when it has no art, and the other way round: the same fall from
    /// standing (back from a run 16 and from standing 18; forward from a run 17 and from standing 19). None for any
    /// other gesture.
    /// </summary>
    auto FallTwin(int32_t gesture) -> std::optional<int32_t>
    {
        constexpr int32_t BackFromRun = 16;
        constexpr int32_t ForwardFromRun = 17;
        constexpr int32_t BackFromStanding = 18;
        constexpr int32_t ForwardFromStanding = 19;

        switch (gesture)
        {
            case BackFromRun:
                return BackFromStanding;
            case BackFromStanding:
                return BackFromRun;
            case ForwardFromRun:
                return ForwardFromStanding;
            case ForwardFromStanding:
                return ForwardFromRun;
            default:
                return std::nullopt;
        }
    }

    /// <summary>Which of a part's facings a rotation shows (its index among the gesture's), and whether mirrored.</summary>
    struct ShownFacing
    {
        int32_t Index = 0;
        bool Reverse = false;
    };

    /// <summary>
    /// The facing part <paramref name="part"/> (the tree's numbering) of gesture <paramref name="gesture"/> (its data
    /// <paramref name="data"/>) shows at <paramref name="rotation"/> degrees.
    /// </summary>
    auto ShowsFacing(const MCGestureData& data, int32_t gesture, int32_t part, float rotation) -> ShownFacing
    {
        const bool symmetrical = PartSymmetrical(data, part);
        bool reverse = Facing(symmetrical, rotation);
        const uint32_t numRotations = data.NumRotations[part];
        int32_t rotationIndex = static_cast<int16_t>(static_cast<int32_t>(
            std::floor(static_cast<double>(static_cast<int32_t>(numRotations + 1)) * rotation * (1.0 / 360.0))));

        if (rotationIndex >= 0x20 && rotation > 180.0 && !symmetrical)
        {
            rotationIndex = 0x1f;

            if (rotationIndex == static_cast<int32_t>(numRotations >> 1))
            {
                reverse = false;
            }
        }
        else if (rotationIndex == 0 || rotationIndex == static_cast<int32_t>(numRotations >> 1))
        {
            // Straight ahead or straight back: no mirroring.
            reverse = false;
        }

        // Gestures 14..19 and 21..24 only have every fourth facing.
        int32_t index = rotationIndex;

        if (EveryFourthFacing(gesture))
        {
            if (rotationIndex < 2)
            {
                index = 0;
            }
            else if (rotationIndex < 6)
            {
                index = 4;
            }
            else if (rotationIndex < 10)
            {
                index = 8;
            }
            else if (rotationIndex < 0xe)
            {
                index = 0xc;
            }
            else if (rotationIndex < 0x12)
            {
                index = 0x10;
            }
            else if (rotationIndex < 0x16)
            {
                index = 0x14;
            }
            else if (rotationIndex > 0x19)
            {
                index = 0x1c;
            }
            else
            {
                index = 0x18;
            }
        }

        return ShownFacing{index, reverse};
    }
}

MCSpriteTree::MCSpriteTree() : ShapeList(TreeShapeCount)
{
}

auto MCSpriteTree::PreloadGestures() -> void
{
    if (GesturesPreloaded)
    {
        return;
    }

    // The shapes load as the large (90-pixel) art, which MCMechActor::Render asks for: the camera scale is pinned
    // to 100. The original loaded the small art here (it started zoomed out), and the cached shape then stood in for
    // the large one, so a preloaded gesture drew at half size.
    const auto self = std::static_pointer_cast<MCSpriteTree>(shared_from_this());
    std::vector<MCTreePacket> packets;

    for (const MCGesturePacket& where : PreloadPackets())
    {
        packets.push_back(MCTreePacket{self, where});
    }

    LoadPacketsTogether(packets, 1);
    GesturesPreloaded = true;
}

auto MCSpriteTree::PreloadPackets() const -> std::vector<MCGesturePacket>
{
    std::vector<MCGesturePacket> packets;
    const auto preloadPart = [&](MCMechPart part, uint32_t gesture, int32_t numRotations)
    {
        if (FileNumbers[part] == NoFileNumber)
        {
            return;
        }

        const auto first = static_cast<uint32_t>(static_cast<int32_t>(PacketFinderArray[gesture]) * numRotations);

        for (int32_t i = 0; i < numRotations; i++)
        {
            const uint32_t packet = first + static_cast<uint32_t>(i);
            // Port-only: stand, walk and run have every facing.
            packets.push_back(MCGesturePacket{part, packet, PartShapeStart[part] + packet, false, first, numRotations,
                                              1, numRotations != PartRotations(false)});
        }
    };

    // Faithful: the torso's "symmetrical" is never cleared once a gesture sets it.
    bool torsoSymmetrical = false;

    // Stand, walk and run.
    for (const uint32_t gesture : {2u, 4u, 7u})
    {
        preloadPart(MCMechPart::Legs, gesture, LegRotationCount);
        const MCGestureData& data = Gestures[gesture];
        torsoSymmetrical = torsoSymmetrical || data.Symmetrical;
        preloadPart(MCMechPart::Torso, gesture, PartRotations(torsoSymmetrical));
        preloadPart(MCMechPart::RightArm, gesture, PartRotations(data.ArmSymmetrical));
        preloadPart(MCMechPart::LeftArm, gesture, PartRotations(data.ArmSymmetrical));
    }

    return packets;
}

auto MCSpriteTree::LoadPacketsTogether(std::span<const MCTreePacket> packets, int32_t turnUsed,
                                       std::span<const MCStoredWanted> stored) -> MCShapesLoaded
{
    const std::shared_ptr<MCSpriteManager> spriteManager = SpriteManager();

    if (spriteManager == nullptr)
    {
        return {};
    }

    // Each tree's shape-list slots not loaded, once each, with the packets to load into them.
    std::vector<MCShapeWanted> wanted;
    std::vector<std::reference_wrapper<const MCTreePacket>> into;
    std::set<std::pair<MCAddressKey, uint32_t>> seen;

    for (const MCTreePacket& packet : packets)
    {
        MCSpriteTree& tree = *packet.Tree;
        const MCGesturePacket& where = packet.Where;
        const uint32_t fileNumber = tree.FileNumbers[where.FilePart];

        if (fileNumber == NoFileNumber || where.ListIndex >= tree.ShapeList.size() ||
            !tree.ShapeList[where.ListIndex].expired() || !seen.emplace(MCAddressKey::Of(tree), where.ListIndex).second)
        {
            continue;
        }

        wanted.push_back(MCShapeWanted{fileNumber, where.Packet, where.FilePart, packet.Tree});
        into.emplace_back(packet);
    }

    MCShapesLoaded loaded = spriteManager->GetMechShapesData(wanted, turnUsed, true, stored);

    for (size_t i = 0; i < into.size(); ++i)
    {
        const MCTreePacket& packet = into[i];
        packet.Tree->SetHdNeighbours(loaded.Shapes[i], packet.Where, true);
        packet.Tree->ShapeList[packet.Where.ListIndex] = loaded.Shapes[i];
    }

    return loaded;
}

auto MCSpriteTree::PrepareHdArt() const -> void
{
    const std::shared_ptr<MCSpriteManager> spriteManager = SpriteManager();

    if (spriteManager == nullptr)
    {
        return;
    }

    for (const MCMechPart part : {MCMechPart::Legs, MCMechPart::Torso, MCMechPart::RightArm, MCMechPart::LeftArm})
    {
        // The large art's, as PreloadGestures loads and MCMechActor::Render draws.
        if (const uint32_t fileNumber = FileNumbers[part]; fileNumber != NoFileNumber)
        {
            MCHdArt::Prepare(MCHdArt::MechShapeKey{spriteManager->PartFileName(part, true), fileNumber, 0});
        }
    }
}

auto MCSpriteTree::HdFolders(bool use90) const -> std::vector<std::filesystem::path>
{
    std::vector<std::filesystem::path> folders;

    for (const MCMechPart part : {MCMechPart::Legs, MCMechPart::Torso, MCMechPart::RightArm, MCMechPart::LeftArm})
    {
        if (const uint32_t fileNumber = FileNumbers[part]; fileNumber != NoFileNumber)
        {
            folders.push_back(MCHdArt::MechArchiveFolder(MCSpriteManager::PartFileOf(part, use90), fileNumber));
        }
    }

    return folders;
}

auto MCSpriteTree::NeighbourPackets(const MCGesturePacket& where, int32_t reach) -> std::vector<uint32_t>
{
    std::vector<uint32_t> packets;
    const int32_t stored = where.Facings;
    const int32_t index = static_cast<int32_t>(where.Packet) - static_cast<int32_t>(where.FirstPacket);

    if (stored <= 0 || index < 0 || index >= stored)
    {
        return packets;
    }

    for (int32_t away = 1; away <= reach; ++away)
    {
        for (const int32_t side : {-1, 1})
        {
            int32_t other = index + side * away * where.FacingStep;

            if (!where.Mirrored)
            {
                other = (other % stored + stored) % stored;
            }

            const auto packet = where.FirstPacket + static_cast<uint32_t>(other);

            if (other >= 0 && other < stored && other != index && std::ranges::find(packets, packet) == packets.end())
            {
                packets.push_back(packet);
            }
        }
    }

    return packets;
}

auto MCSpriteTree::Load(MCFile& apprFile, uint32_t fileSize) -> MCAppearanceLoad
{
    MCAppearanceFit fit(apprFile, fileSize);
    fit.SeekBlock("Main Info");
    Name = fit.Read<std::string>("Name");
    FileNumbers[MCMechPart::Legs] = fit.Read<uint32_t>("legFileNumber");
    FileNumbers[MCMechPart::Torso] = fit.Read<uint32_t>("torsoFileNumber");
    FileNumbers[MCMechPart::RightArm] = fit.Read<uint32_t>("rightArmFileNumber");
    FileNumbers[MCMechPart::LeftArm] = fit.Read<uint32_t>("leftArmFileNumber");
    fit.SeekBlock("Parts");
    NumParts = fit.Read<uint8_t>("NumParts");

    fit.SeekBlock("SpecialInfo");
    MCMechSpecialInfo& info = SpecialInfo;
    info.FbDXlat = fit.Read<float>("fb_d_xlat");
    info.JumpAirborne = fit.Read<uint32_t>("jumpAirborne");
    info.JumpHold = fit.Read<uint32_t>("jumpHold");
    info.JumpStartLandTime = fit.Read<float>("jumpStartLandTime");
    info.JumpMaxDistance = fit.Read<float>("jumpMaxDistance");
    info.JumpGravity = fit.Read<float>("jumpGravity");
    info.JumpStartVel = fit.Read<float>("jumpStartVel");
    info.RFbWFbFrame = fit.Read<uint32_t>("r_fb_w_fb_frame");
    info.RFfWFfFrame = fit.Read<uint32_t>("r_ff_w_ff_frame");
    info.SFbWFbFrame = fit.Read<uint32_t>("s_fb_w_fb_frame");
    info.SFfWFfFrame = fit.Read<uint32_t>("s_ff_w_ff_frame");
    info.WalkToWRFrame = fit.Read<uint32_t>("walk_to_w_r_frame");
    info.RunToRWFrame = fit.Read<uint32_t>("run_to_r_w_frame");
    info.WalkToWSFrame = fit.Read<uint32_t>("walk_to_w_s_frame", NoFrame);
    info.SWToWalkFrame = fit.Read<uint32_t>("s_w_to_walk_frame", NoFrame);
    info.StupidJamieReverseFlag = fit.Read<uint32_t>("stupidJamieReverseFlag", 0);
    info.OtherJamieReverseFlag = fit.Read<uint32_t>("OtherJamieReverseFlag", 0);
    info.ReallyStupidJamieReverseFlag = fit.Read<uint32_t>("reallyStupidJamieReverseFlag", 0);
    info.SpecialDuaneFlag = fit.Read<uint32_t>("specialDuaneFlag", 0);
    info.StandToGunPose = fit.Read<uint32_t>("standToGunPose", 0);
    info.WalkToGunPose = fit.Read<uint32_t>("walkToGunPose", 0);
    info.RunToGunPose = fit.Read<uint32_t>("runToGunPose", 0);

    if (fit.HasBlock("TransitionTable"))
    {
        fit.ReadArray<char>("TransitionArray", std::span(TransitionArray.emplace()));
    }

    fit.SeekBlock("Gestures");
    NumGestures = fit.Read<uint8_t>("NumGestures");

    // Faithful: no gestures fails the load (the original's zero-byte allocation).
    if (!fit.Failed() && NumGestures == 0)
    {
        return std::unexpected("no gestures");
    }

    Gestures.resize(fit.Failed() ? 0 : NumGestures);

    for (size_t i = 0; i < Gestures.size() && !fit.Failed(); i++)
    {
        fit.SeekBlock(std::format("Gestures{}", i));
        MCGestureData& data = Gestures[i];
        data.State = fit.Read<uint8_t>("State");
        data.NumFrames = fit.Read<uint32_t>("NumFrames");
        data.FrameRate = fit.Read<float>("FrameRate");
        data.BasePacketNumber = fit.Read<uint32_t>("BasePacketNumber");
        fit.ReadArray<uint8_t>("NumRotations",
                               std::span(data.NumRotations).first(std::min<size_t>(NumParts, MechPartCount)));
        data.Symmetrical = fit.Read<uint8_t>("Symmetrical") != 0;
        data.ArmSymmetrical = fit.Read<uint8_t>("ArmSymmetrical", 1) != 0;
        data.ForwardResult = fit.Read<uint8_t>("ForwardResult");
        data.ReverseResult = fit.Read<uint8_t>("ReverseResult");
        data.StartVelocity = fit.Read<float>("StartVelocity");
        data.EndVelocity = fit.Read<float>("EndVelocity");
    }

    // Issue #25: the game asks for its gestures by number (0-27) and follows the transition table's numbers, whatever
    // the file holds. A tree with fewer gestures gets empty ones (no frames: nothing drawn), and a table naming a
    // gesture past them refuses the tree.
    if (!fit.Failed() && Gestures.size() < PacketFinderArray.size())
    {
        Gestures.resize(PacketFinderArray.size());
    }

    if (TransitionArray.has_value())
    {
        for (const char next : *TransitionArray)
        {
            if (next < -1 || next >= static_cast<int32_t>(Gestures.size()))
            {
                return std::unexpected(
                    std::format("a transition to gesture {} of {}", static_cast<int32_t>(next), Gestures.size()));
            }
        }
    }

    return fit.Result();
}

auto MCSpriteTree::SetGesture(int32_t gesture, int32_t part, float rotation, int32_t& reverse, float& frameRate) const
    -> void
{
    reverse = 0;
    frameRate = 0.0f;

    if (gesture < 0 || static_cast<size_t>(gesture) >= Gestures.size())
    {
        return;
    }

    const MCGestureData& data = Gestures[gesture];

    if (data.NumFrames == 0)
    {
        return;
    }

    reverse = Facing(PartSymmetrical(data, part), rotation) ? 1 : 0;
    frameRate = PositiveRate(data);
}

auto MCSpriteTree::GesturePacket(int32_t gesture, int32_t part, float rotation) const -> std::optional<MCGesturePacket>
{
    if (gesture < 0 || static_cast<size_t>(gesture) >= std::min(Gestures.size(), PacketFinderArray.size()))
    {
        return std::nullopt;
    }

    const MCGestureData& data = Gestures[gesture];

    if (data.NumFrames == 0 || part < 0 || part >= MechPartCount)
    {
        return std::nullopt;
    }

    const ShownFacing shown = ShowsFacing(data, gesture, part, rotation);
    return PacketAt(gesture, part, shown.Index, shown.Reverse);
}

auto MCSpriteTree::AllPackets() const -> std::vector<MCGesturePacket>
{
    std::vector<MCGesturePacket> packets;
    std::set<std::pair<MCMechPart, uint32_t>> seen;
    const size_t gestures = std::min(Gestures.size(), PacketFinderArray.size());

    // A tree's gestures can name facings past its part PAK's end (the legs90 PAKs hold 189 packets, and gestures with
    // frames name packets 189 on): no mech plays those, so the original never reads them, and none is asked for here.
    // The PAKs are LoadPacketsTogether's, the zoomed-out ones; a part whose PAK doesn't open keeps every packet.
    constexpr bool zoomedOut = true;
    const std::shared_ptr<MCSpriteManager> spriteManager = SpriteManager();
    MCMechParts<std::optional<uint32_t>> held;

    for (const MCMechPart filePart : {MCMechPart::Legs, MCMechPart::Torso, MCMechPart::RightArm, MCMechPart::LeftArm})
    {
        if (spriteManager == nullptr || FileNumbers[filePart] == NoFileNumber)
        {
            continue;
        }

        held[filePart] = spriteManager->MechPacketCount(FileNumbers[filePart], filePart, zoomedOut);
    }

    const auto inPak = [&held](const MCGesturePacket& where)
    { return !held[where.FilePart].has_value() || where.Packet < *held[where.FilePart]; };

    for (size_t gesture = 0; gesture < gestures; ++gesture)
    {
        const MCGestureData& data = Gestures[gesture];

        if (data.NumFrames == 0)
        {
            continue;
        }

        const auto at = static_cast<int32_t>(gesture);
        const int32_t step = EveryFourthFacing(at) ? FourthFacingStep : 1;

        for (int32_t part = 0; part < MechPartCount; ++part)
        {
            const int32_t stored = part == 0 ? LegRotationCount : PartRotations(PartSymmetrical(data, part));

            for (int32_t index = 0; index < stored; index += step)
            {
                if (const std::optional<MCGesturePacket> where = PacketAt(at, part, index, false);
                    where.has_value() && FileNumbers[where->FilePart] != NoFileNumber && inPak(*where) &&
                    seen.emplace(where->FilePart, where->Packet).second)
                {
                    packets.push_back(*where);
                }
            }
        }
    }

    return packets;
}

auto MCSpriteTree::PacketAt(int32_t gesture, int32_t part, int32_t index, bool reverse) const
    -> std::optional<MCGesturePacket>
{
    const MCGestureData& data = Gestures[gesture];
    const bool symmetrical = PartSymmetrical(data, part);

    // The tree's parts 2 and 3 are the left and the right arm's sprites.
    constexpr std::array<MCMechPart, MechPartCount> filePart = {MCMechPart::Legs, MCMechPart::Torso,
                                                                MCMechPart::LeftArm, MCMechPart::RightArm};
    const auto finder = static_cast<int32_t>(PacketFinderArray[gesture]);
    const int32_t rotationsStored = part == 0 ? LegRotationCount : PartRotations(symmetrical);

    // Issue #25: the rotation count is the file's; a facing past the part's stored rotations has no shape.
    if (index < 0 || index >= rotationsStored)
    {
        return std::nullopt;
    }

    const auto first = static_cast<uint32_t>(finder * rotationsStored);
    const uint32_t packet = first + static_cast<uint32_t>(index);
    const MCMechPart file = filePart[part];
    return MCGesturePacket{file,
                           packet,
                           PartShapeStart[file] + packet,
                           reverse,
                           first,
                           rotationsStored,
                           EveryFourthFacing(gesture) ? FourthFacingStep : 1,
                           symmetrical};
}

auto MCSpriteTree::DrawnFacing(int32_t gesture, int32_t part, float rotation) const -> std::optional<MCDrawnFacing>
{
    if (gesture < 0 || static_cast<size_t>(gesture) >= Gestures.size() || part < 0 || part >= MechPartCount ||
        Gestures[gesture].NumFrames == 0)
    {
        return std::nullopt;
    }

    const MCGestureData& data = Gestures[gesture];
    const ShownFacing shown = ShowsFacing(data, gesture, part, rotation);
    const float degrees = static_cast<float>(shown.Index) * FullTurn /
                          static_cast<float>(static_cast<int32_t>(data.NumRotations[part]) + 1);
    return MCDrawnFacing{shown.Reverse ? -degrees : degrees, shown.Reverse};
}

auto MCSpriteTree::TurnMiddle(int32_t gesture, float rotation) const -> std::optional<MCTurnMiddle>
{
    if (gesture < 0 || static_cast<size_t>(gesture) >= Gestures.size() || Gestures[gesture].NumFrames == 0 ||
        EveryFourthFacing(gesture))
    {
        return std::nullopt;
    }

    const MCGestureData& data = Gestures[gesture];
    const ShownFacing shown = ShowsFacing(data, gesture, 0, rotation);
    // The legs are always mirrored for negative facings: the way off straight ahead, either side.
    float away = rotation;
    const bool negative = Facing(true, away);
    const auto count = static_cast<int32_t>(data.NumRotations[0]) + 1;
    const int32_t back = static_cast<int32_t>(data.NumRotations[0]) >> 1;
    const float step = FullTurn / static_cast<float>(count);
    const auto facingOf = [step](int32_t index) { return (static_cast<float>(index) + Halfway) * step; };

    // The second half of a facing's range: halfway to the next facing, the other side's mirrored, from straight ahead.
    if (shown.Index < back && away - static_cast<float>(shown.Index) * step >= step * Halfway)
    {
        const float degrees = facingOf(shown.Index);

        if (negative && shown.Index == 0)
        {
            if (LeadsWithOneLeg(gesture))
            {
                return std::nullopt;
            }

            return MCTurnMiddle{TurnMirroredStep, 1, true, facingOf(1), -degrees};
        }

        return MCTurnMiddle{TurnStep, shown.Index + 1, false, facingOf(shown.Index + 1), negative ? -degrees : degrees};
    }

    // Straight back's range (never mirrored) reaches round to the other side's: its half there (and straight back
    // itself, on neither side) shows straight back.
    if (shown.Index == back && (negative || away >= HalfTurn) && !LeadsWithOneLeg(gesture))
    {
        return MCTurnMiddle{TurnStep, back, true, facingOf(back), HalfTurn};
    }

    return std::nullopt;
}

auto MCSpriteTree::ShownRotation(int32_t gesture, int32_t part, float rotation, std::optional<float> held, bool middles,
                                 float holdPast) const -> float
{
    if (gesture < 0 || static_cast<size_t>(gesture) >= Gestures.size() || part < 0 || part >= MechPartCount ||
        Gestures[gesture].NumFrames == 0 || EveryFourthFacing(gesture))
    {
        return rotation;
    }

    const MCGestureData& data = Gestures[gesture];

    // The way the drawing shown at a rotation points (the legs' turn middle's, else its stored facing's), and how far
    // that is from the part's.
    const auto pointsAt = [&](float at) -> float
    {
        if (const std::optional<MCTurnMiddle> middle = middles && part == 0 ? TurnMiddle(gesture, at) : std::nullopt;
            middle.has_value())
        {
            return middle->Degrees;
        }

        const std::optional<MCDrawnFacing> drawn = DrawnFacing(gesture, part, at);
        return drawn.has_value() ? drawn->Degrees : at;
    };

    const auto off = [&](float at) { return std::fabs(std::remainder(rotation - pointsAt(at), FullTurn)); };

    // The original shows the drawing at or before the rotation, from straight ahead (mirrored parts' either way); the
    // nearest is that one or the next on: half a facing's width on, a turn middle, or a whole one, the next stored facing.
    float away = rotation;
    const float on = Facing(PartSymmetrical(data, part), away) ? -1.0f : 1.0f;
    const float step = FullTurn / static_cast<float>(static_cast<int32_t>(data.NumRotations[part]) + 1);
    float nearest = rotation;

    for (const float ahead : {step * Halfway, step})
    {
        const float next = std::remainder(rotation + on * ahead, FullTurn);

        if (off(next) < off(nearest))
        {
            nearest = next;
        }
    }

    // Past halfway by holdPast, the held drawing is twice that further off than the nearest. Never held further off than
    // the original could show one, the drawings' width apart (half a facing's with turn middles): where they are further
    // apart, either side of straight back, so is halfway.
    const float widest = middles && part == 0 && !LeadsWithOneLeg(gesture) ? step * Halfway : step;
    return held.has_value() && off(*held) <= std::min(off(nearest) + 2.0f * holdPast, widest) ? *held : nearest;
}

auto MCSpriteTree::GetGesture(int32_t gesture, int32_t part, float rotation, int32_t& reverse, float& frameRate,
                              bool zoomedOut) -> std::shared_ptr<MCShape>
{
    reverse = 0;
    frameRate = 0.0f;
    const std::optional<MCGesturePacket> where = GesturePacket(gesture, part, rotation);

    if (!where.has_value())
    {
        return nullptr;
    }

    reverse = where->Reverse ? 1 : 0;
    frameRate = PositiveRate(Gestures[gesture]);
    std::shared_ptr<MCShape> shape = LoadGesturePacket(*where, zoomedOut);

    if (shape == nullptr || shape->HasArt())
    {
        return shape;
    }

    // OB-190 (fixed): a part whose art lists frames it doesn't hold (the Hollander's whole fall back from a run; the
    // Atlas's right arm at one facing of its fall back from standing) is drawn from the art nearest it that has frames,
    // so the mech doesn't vanish as it falls. The original read those frames from whatever followed the table.
    for (const MCGesturePacket& standIn : ArtStandIns(gesture, part, rotation, *where))
    {
        if (std::shared_ptr<MCShape> borrowed = LoadGesturePacket(standIn, zoomedOut);
            borrowed != nullptr && borrowed->HasArt())
        {
            reverse = standIn.Reverse ? 1 : 0;
            return borrowed;
        }
    }

    return shape;
}

namespace
{
    /// <summary>
    /// How far a limping mech's body is from where its other side's art, mirrored, has it, in the art's pixels, on a frame
    /// of its limp: over to its side, and at its shoulders forward by its twist and down by its lean (the other way at the
    /// other shoulder).
    /// </summary>
    struct LimpLean
    {
        float Side = 0.0f;
        float Twist = 0.0f;
        float Lean = 0.0f;
    };

    // Each limp frame's lean, of the nine mechs with some parts mirrored and some not, fitted over every facing. The
    // first three have a mirrored body and arms of their own: both arms' art was laid over the other's mirrored, and they
    // land within a pixel of it (the Fire Falcon's, whose two arms are less alike, two). The Centurion's arms have its
    // body drawn in them, so they move as one. The other five have a body of their own on mirrored legs, which moves with
    // the arms that aren't mirrored, by its own sway.
    constexpr std::array<LimpLean, 29> AwesomeLimp = {
        {{-1.3f, 2.7f, 0.9f}, {-1.2f, 2.8f, 0.8f}, {-1.0f, 2.8f, 0.9f}, {-1.0f, 2.9f, 0.7f}, {-1.0f, 2.9f, 0.7f},
         {-0.8f, 3.0f, 0.6f}, {-0.8f, 3.0f, 0.6f}, {-0.7f, 3.0f, 0.5f}, {-0.5f, 3.2f, 0.4f}, {-0.5f, 3.2f, 0.2f},
         {-0.2f, 3.2f, 0.0f}, {0.0f, 3.3f, -0.2f}, {0.1f, 3.6f, -0.3f}, {0.3f, 3.7f, -0.3f}, {0.4f, 3.8f, -0.6f},
         {0.6f, 3.9f, -0.7f}, {0.7f, 3.9f, -0.9f}, {0.9f, 4.0f, -1.0f}, {1.0f, 4.1f, -1.1f}, {1.1f, 4.0f, -1.1f},
         {1.1f, 4.1f, -1.1f}, {1.2f, 4.1f, -1.2f}, {1.1f, 4.1f, -1.2f}, {1.2f, 4.1f, -1.2f}, {0.8f, 4.0f, -1.0f},
         {0.4f, 3.8f, -0.5f}, {0.0f, 3.4f, -0.1f}, {-0.5f, 3.1f, 0.3f}, {-0.9f, 3.0f, 0.6f}}};
    constexpr std::array<LimpLean, 22> NovaCatLimp = {
        {{-0.4f, 3.6f, -3.1f}, {-0.4f, 3.8f, -3.0f}, {0.0f, 4.0f, -2.5f}, {0.5f, 4.5f, -1.7f}, {0.9f, 5.1f, -1.0f},
         {1.3f, 5.8f, 0.0f},   {1.7f, 6.3f, 1.0f},   {2.3f, 7.1f, 2.3f},  {2.9f, 7.7f, 3.1f},  {3.4f, 8.2f, 4.0f},
         {4.2f, 8.9f, 4.5f},   {4.9f, 9.7f, 4.9f},   {5.2f, 10.6f, 5.1f}, {5.4f, 11.1f, 5.1f}, {5.6f, 11.8f, 5.1f},
         {5.5f, 12.1f, 5.1f},  {5.9f, 12.6f, 4.9f},  {5.9f, 12.5f, 4.5f}, {5.0f, 11.0f, 3.5f}, {3.8f, 9.0f, 1.4f},
         {1.8f, 6.5f, -0.8f},  {0.3f, 4.5f, -2.4f}}};
    constexpr std::array<LimpLean, 16> FireFalconLimp = {{{2.7f, -7.8f, -0.1f},
                                                          {4.7f, -6.7f, 1.1f},
                                                          {7.1f, -5.1f, 2.3f},
                                                          {10.2f, -2.3f, 2.7f},
                                                          {12.2f, 0.8f, 2.5f},
                                                          {13.5f, 4.1f, 0.5f},
                                                          {14.4f, 6.8f, -2.3f},
                                                          {14.9f, 7.6f, -4.9f},
                                                          {13.9f, 6.0f, -5.3f},
                                                          {12.6f, 3.3f, -5.7f},
                                                          {10.6f, -0.3f, -5.5f},
                                                          {8.9f, -3.2f, -5.0f},
                                                          {6.9f, -5.0f, -4.3f},
                                                          {5.1f, -6.6f, -3.4f},
                                                          {4.2f, -7.4f, -2.4f},
                                                          {3.0f, -7.8f, -1.4f}}};
    constexpr std::array<LimpLean, 25> CenturionLimp = {
        {{0.3f}, {0.2f}, {0.0f}, {0.1f}, {0.6f}, {0.9f}, {1.5f}, {1.7f}, {2.4f}, {2.4f}, {2.3f}, {2.3f}, {2.4f},
         {3.0f}, {2.7f}, {2.8f}, {2.7f}, {2.8f}, {2.9f}, {2.4f}, {2.3f}, {1.8f}, {1.3f}, {0.7f}, {0.3f}}};
    constexpr std::array<LimpLean, 28> ThorLimp = {{{-0.4f}, {-0.6f}, {-0.7f}, {-0.7f}, {-0.6f}, {-0.3f}, {0.0f},
                                                    {0.2f},  {0.4f},  {0.9f},  {1.4f},  {1.8f},  {2.1f},  {2.4f},
                                                    {2.6f},  {2.9f},  {3.1f},  {3.0f},  {3.0f},  {3.2f},  {3.5f},
                                                    {3.6f},  {3.4f},  {2.9f},  {2.1f},  {1.3f},  {0.5f},  {-0.1f}}};
    constexpr std::array<LimpLean, 43> HunchbackLimp = {
        {{2.1f},  {2.9f},  {3.5f},  {4.2f},  {4.7f},  {5.3f},  {5.9f},  {6.4f},  {6.8f}, {7.1f}, {7.3f},
         {7.6f},  {7.8f},  {7.8f},  {8.1f},  {8.6f},  {8.8f},  {8.7f},  {8.4f},  {8.2f}, {8.1f}, {8.0f},
         {7.8f},  {7.6f},  {7.5f},  {7.1f},  {6.5f},  {5.7f},  {4.7f},  {3.5f},  {2.2f}, {0.9f}, {-0.3f},
         {-1.3f}, {-1.9f}, {-2.3f}, {-2.3f}, {-2.1f}, {-1.7f}, {-1.2f}, {-0.5f}, {0.3f}, {1.2f}}};
    constexpr std::array<LimpLean, 30> HollanderLimp = {
        {{-0.5f}, {-0.6f}, {-0.4f}, {0.0f}, {0.3f}, {0.5f}, {0.8f}, {1.1f}, {1.6f}, {2.1f},
         {2.5f},  {2.8f},  {3.2f},  {3.5f}, {3.6f}, {3.6f}, {3.7f}, {4.2f}, {4.4f}, {3.8f},
         {3.2f},  {3.0f},  {3.0f},  {3.2f}, {3.3f}, {3.1f}, {2.3f}, {1.2f}, {0.4f}, {-0.1f}}};
    constexpr std::array<LimpLean, 20> ShadowCatLimp = {{{-3.6f}, {-3.7f}, {-2.0f}, {0.2f},  {2.5f},  {4.7f},  {6.8f},
                                                         {8.6f},  {9.6f},  {10.1f}, {11.0f}, {12.2f}, {13.7f}, {14.4f},
                                                         {14.2f}, {13.4f}, {12.4f}, {10.4f}, {5.9f},  {0.0f}}};
    constexpr std::array<LimpLean, 22> BushwackerLimp = {
        {{-0.8f}, {-1.3f}, {-1.0f}, {-0.5f}, {0.4f},  {1.7f},  {3.4f},  {5.3f}, {7.5f}, {9.7f}, {11.8f},
         {13.4f}, {14.5f}, {15.1f}, {15.1f}, {14.5f}, {13.4f}, {11.7f}, {9.3f}, {6.3f}, {3.2f}, {0.7f}}};

    /// <summary>The limp of the mech whose arms are packet <paramref name="armFile"/> of the arm PAKs (none but the nine).</summary>
    auto LimpOf(uint32_t armFile) -> std::span<const LimpLean>
    {
        switch (armFile)
        {
            case 0:
                return AwesomeLimp;

            case 1:
                return HunchbackLimp;

            case 5:
                return ThorLimp;

            case 10:
                return CenturionLimp;

            case 17:
                return HollanderLimp;

            case 18:
                return FireFalconLimp;

            case 19:
                return ShadowCatLimp;

            case 20:
                return NovaCatLimp;

            case 23:
                return BushwackerLimp;

            default:
                return {};
        }
    }

    /// <summary>The tree's numbering of the parts above the legs.</summary>
    constexpr int32_t TorsoPart = 1;
    constexpr int32_t LeftArmPart = 2;
    constexpr int32_t RightArmPart = 3;
}

auto MCSpriteTree::LimpShift(int32_t part, float torsoRotation, int32_t frame) const -> MCVector2D
{
    const std::span<const LimpLean> limp = LimpOf(FileNumbers[MCMechPart::RightArm]);
    const std::optional<MCGesturePacket> torso = GesturePacket(MCLimpGesture, TorsoPart, torsoRotation);

    // A mod's limp of another length has no known lean.
    if (!torso.has_value() || limp.size() != Gestures[MCLimpGesture].NumFrames || frame < 0 ||
        static_cast<size_t>(frame) >= limp.size())
    {
        return {};
    }

    // The art's facings are a 32nd of a turn apart, and its ground is drawn this much shorter down the screen than across.
    constexpr int32_t ArtFacings = 32;
    constexpr float GroundTilt = 0.6f;
    // The facing the torso's mirrors, if it is on the mirrored side.
    const auto shown = static_cast<int32_t>(torso->Packet - torso->FirstPacket);
    const int32_t facing = torso->Mirrored ? (torso->Reverse ? shown : 0) : ArtFacings - shown;

    if (facing <= 0 || facing >= ArtFacings / 2)
    {
        return {};
    }

    const float turn = static_cast<float>(facing) / static_cast<float>(ArtFacings) * 2.0f * std::numbers::pi_v<float>;
    const float across = std::cos(turn);
    const float along = std::sin(turn);
    const float shoulder = part == RightArmPart ? 1.0f : part == LeftArmPart ? -1.0f : 0.0f;
    const LimpLean& lean = limp[static_cast<size_t>(frame)];
    return {across * lean.Side - shoulder * along * lean.Twist,
            GroundTilt * (along * lean.Side + shoulder * across * lean.Twist) + shoulder * lean.Lean};
}

auto MCSpriteTree::ArmsHoldBody() -> bool
{
    if (ArmsHoldBodyKnown.has_value())
    {
        return *ArmsHoldBodyKnown;
    }

    // By the arms' boxes standing straight ahead: arms with the body drawn in them (the Centurion's) lie over each other,
    // 0.62 of the smaller's area or more, and arms alone 0.15 at most.
    constexpr float MostOfAnArm = 0.5f;
    constexpr bool zoomedOut = true;
    std::array<MCFrameBounds, 2> box{};

    for (size_t i = 0; i < box.size(); ++i)
    {
        const std::optional<MCGesturePacket> where =
            GesturePacket(MCStopGesture::Stand, i == 0 ? LeftArmPart : RightArmPart, 0.0f);
        const std::shared_ptr<MCShape> arm = where.has_value() ? LoadGesturePacket(*where, zoomedOut) : nullptr;

        // Asked again next time: an arm's art can fail to load once.
        if (arm == nullptr || !arm->HasArt())
        {
            return false;
        }

        box[i] = MCShapeFrameBounds(arm->FrameList(), MCClampShapeFrame(arm->FrameList(), 0));
    }

    const auto& [one, other] = box;
    const float across = std::min(one.MinX + one.Width, other.MinX + other.Width) - std::max(one.MinX, other.MinX);
    const float down = std::min(one.MinY + one.Height, other.MinY + other.Height) - std::max(one.MinY, other.MinY);
    const float smaller = std::min(one.Width * one.Height, other.Width * other.Height);
    ArmsHoldBodyKnown = across > 0.0f && down > 0.0f && across * down > smaller * MostOfAnArm;
    return *ArmsHoldBodyKnown;
}

auto MCSpriteTree::LoadGesturePacket(const MCGesturePacket& where, bool zoomedOut) -> std::shared_ptr<MCShape>
{
    const uint32_t fileNumber = FileNumbers[where.FilePart];
    const std::shared_ptr<MCSpriteManager> spriteManager = SpriteManager();

    if (fileNumber == NoFileNumber || spriteManager == nullptr || where.ListIndex >= ShapeList.size())
    {
        return nullptr;
    }

    std::weak_ptr<MCShape>& slot = ShapeList[where.ListIndex];

    if (std::shared_ptr<MCShape> shape = slot.lock())
    {
        shape->LastTurnUsed = Turn;
        return shape;
    }

    std::shared_ptr<MCShape> shape =
        spriteManager->GetMechShapeData(fileNumber, where.Packet, where.FilePart, Turn, weak_from_this(), zoomedOut);
    SetHdNeighbours(shape, where, zoomedOut);
    slot = shape;
    return shape;
}

auto MCSpriteTree::SetHdNeighbours(const std::shared_ptr<MCShape>& shape, const MCGesturePacket& where,
                                   bool zoomedOut) const -> void
{
    const std::shared_ptr<MCSpriteManager> spriteManager = SpriteManager();
    const uint32_t fileNumber = FileNumbers[where.FilePart];

    if (shape == nullptr || spriteManager == nullptr || fileNumber == NoFileNumber)
    {
        return;
    }

    const std::string partFile = spriteManager->PartFileName(where.FilePart, zoomedOut);
    std::vector<std::filesystem::path> folders;

    for (const uint32_t packet :
         NeighbourPackets(where, where.FilePart == MCMechPart::Legs ? LegNeighbours : UpperNeighbours))
    {
        folders.push_back(MCHdArt::FolderOf(MCHdArt::MechShapeKey{partFile, fileNumber, packet}));
    }

    MCHdArt::SetNeighbours(shape, std::move(folders));
}

auto MCSpriteTree::PacketsAhead(int32_t gesture, int32_t part, float rotation, bool turns,
                                std::vector<MCHdArt::PacketAhead>& packets, std::optional<MCGestureStart> start,
                                MCHdArt::ReadAs as) -> void
{
    const std::optional<MCGesturePacket> where = GesturePacket(gesture, part, rotation);

    if (!where.has_value() || FileNumbers[where->FilePart] == NoFileNumber)
    {
        return;
    }

    // Asked for every frame, so nothing is made until a packet is new to this tree: its part's file name (the large
    // art's, as MCMechActor::Render draws) and folder.
    const bool legs = where->FilePart == MCMechPart::Legs;
    const auto frames = static_cast<int32_t>(Gestures[gesture].NumFrames);
    // A start's first frame, within the gesture's frames (and the key's bits for it), and the frames asked for: none
    // asks nothing, so its key stays unspent.
    const int32_t first = start.has_value() && !start->FromEnd
                              ? std::clamp(start->First, 0, std::clamp(frames - 1, 0, (1 << FirstFrameKeyBits) - 1))
                              : 0;
    const int32_t count = start.has_value() ? std::clamp(start->Count, 0, frames - first) : frames;

    if (count <= 0)
    {
        return;
    }

    uint64_t startKey = 0;

    if (start.has_value())
    {
        startKey =
            (start->FromEnd ? LastFramesKey : FirstFramesKey | static_cast<uint64_t>(first) << FirstFrameKeyShift) |
            static_cast<uint64_t>(std::min(count, (1 << CountKeyBits) - 1)) << CountKeyShift;
    }

    std::optional<std::string> partFile;
    const auto add = [&](uint32_t packet)
    {
        const uint64_t key = static_cast<uint64_t>(where->FilePart) << PartKeyShift | packet | startKey;

        if (!_AskedAhead.Ask(key, as))
        {
            return;
        }

        if (!partFile.has_value())
        {
            const std::shared_ptr<MCSpriteManager> spriteManager = SpriteManager();
            partFile = spriteManager == nullptr ? std::string() : spriteManager->PartFileName(where->FilePart, true);
        }

        if (!partFile->empty())
        {
            std::filesystem::path folder =
                MCHdArt::FolderOf(MCHdArt::MechShapeKey{*partFile, FileNumbers[where->FilePart], packet});
            _AskedAhead.NoteFolder(key, folder);
            packets.push_back(MCHdArt::PacketAhead{std::move(folder), count, legs,
                                                   start.has_value() && start->FromEnd ? frames - count : first});
        }
    };

    add(where->Packet);

    if (turns)
    {
        for (const uint32_t packet : NeighbourPackets(*where, legs ? LegNeighbours : UpperNeighbours))
        {
            add(packet);
        }
    }
}

auto MCSpriteTree::ArtStandIns(int32_t gesture, int32_t part, float rotation, const MCGesturePacket& where) const
    -> std::vector<MCGesturePacket>
{
    std::vector<MCGesturePacket> standIns;
    const MCGestureData& data = Gestures[gesture];
    const int32_t stored = part == 0 ? LegRotationCount : PartRotations(PartSymmetrical(data, part));
    const auto first = static_cast<int32_t>(PacketFinderArray[gesture]) * stored;
    const int32_t index = static_cast<int32_t>(where.Packet) - first;
    const int32_t step = EveryFourthFacing(gesture) ? FourthFacingStep : 1;

    // The same gesture's other facings, nearest first (the nearer one toward straight ahead first), drawn the way the
    // facing asked for is.
    for (int32_t away = step; away < stored; away += step)
    {
        for (const int32_t other : {index - away, index + away})
        {
            if (other >= 0 && other < stored)
            {
                MCGesturePacket standIn = where;
                standIn.Packet = static_cast<uint32_t>(first + other);
                standIn.ListIndex = where.ListIndex - static_cast<uint32_t>(index) + static_cast<uint32_t>(other);
                standIns.push_back(standIn);
            }
        }
    }

    // Then the same fall from standing (or from a run), at the facing asked for.
    if (const std::optional<int32_t> twin = FallTwin(gesture); twin.has_value())
    {
        if (const std::optional<MCGesturePacket> twinPacket = GesturePacket(*twin, part, rotation))
        {
            standIns.push_back(*twinPacket);
        }
    }

    return standIns;
}

auto MCSpriteTree::Transition(int32_t index) const -> int32_t
{
    return TransitionArray.has_value() ? (*TransitionArray)[index] : DefaultTransitions[index];
}
