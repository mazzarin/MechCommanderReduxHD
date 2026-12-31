#include "stdafx.h"
#include "MCTest.h"
#include "ScreenInput.h"
#include "TestGame.h"
#include "fixtures/MCRegisteredData.h"
#include "ai/MCMoveChunk.h"
#include "ai/MCMoveGeometry.h"
#include "ai/MCMovePath.h"
#include "ai/MCTacticalOrder.h"
#include "appear/MCAppearanceTypeList.h"
#include "camera/MCCamera.h"
#include "engine/MCDeltaElement.h"
#include "engine/MCElementBuffer.h"
#include "engine/MCPolygonElement.h"
#include "engine/MCVfxElement.h"
#include "fakes/MCMemoryFileSource.h"
#include "fixtures/MCRetailData.h"
#include "lib/MCFile.h"
#include "lib/MCPacketFile.h"
#include "main/MCGameContext.h"
#include "main/MCGamePaths.h"
#include "main/MCMissionGlobals.h"
#include "mission/MCScenario.h"
#include "network/MCMultiPlayer.h"
#include "object/MCBattleMech.h"
#include "object/MCBattleMechType.h"
#include "object/MCBuilding.h"
#include "object/MCBuildingType.h"
#include "object/MCMechGameSystem.h"
#include "object/MCMechWarrior.h"
#include "object/MCMover.h"
#include "object/MCMoverMath.h"
#include "object/MCObjectList.h"
#include "object/MCObjectSystem.h"
#include "object/MCTree.h"
#include "object/MCTreeBuilding.h"
#include "object/MCTreeType.h"
#include "object/MCTurret.h"
#include "object/MCTurretType.h"
#include "platform/MCDisplay.h"
#include "platform/MCInput.h"
#include "platform/MCRenderer.h"
#include "sprite/MCGVAppearance.h"
#include "sprite/MCHdArt.h"
#include "sprite/MCMechActor.h"
#include "sprite/MCMechStops.h"
#include "sprite/MCPUAppearance.h"
#include "sprite/MCShape.h"
#include "sprite/MCSpriteManager.h"
#include "sprite/MCSpriteMath.h"
#include "sprite/MCSpriteTree.h"
#include "sprite/MCVfxAppearance.h"
#include "vfx/MCAgShape.h"
#include "vfx/MCVfxClip.h"
#include "vfx/MCVfxFunctions.h"

#include <random>

namespace
{
    /// <summary>
    /// Calls <paramref name="seen"/> with each part of <paramref name="actor"/> and its element among those made from
    /// <paramref name="from"/> on, but for its sun shadow's.
    /// </summary>
    void ForEachPartElement(const MCMechActor& actor, size_t from,
                            const std::function<void(int32_t, const MCVfxElement&)>& seen)
    {
        for (size_t i = from; i < ElementList().MadeCount(); ++i)
        {
            const auto* element = dynamic_cast<const MCVfxElement*>(&ElementList().Made(i));

            if (element == nullptr || element->SunShadow || element->ShapeTable.empty())
            {
                continue;
            }

            for (int32_t part = 0; part < MechPartCount; ++part)
            {
                const std::shared_ptr<MCShape> shape = actor.PartShape[part].lock();

                if (shape != nullptr && shape->FrameList().data() == element->ShapeTable.data())
                {
                    seen(part, *element);
                }
            }
        }
    }

    /// <summary>Appends <paramref name="value"/> little-endian.</summary>
    void Put32(std::vector<uint8_t>& data, int32_t value)
    {
        for (int i = 0; i < 4; ++i)
        {
            data.push_back(static_cast<uint8_t>(static_cast<uint32_t>(value) >> (8 * i)));
        }
    }

    /// <summary>A one-frame VFX shape table whose frame's left edge is <paramref name="tag"/>: it names the packet.</summary>
    std::vector<uint8_t> Shape(int32_t tag)
    {
        std::vector<uint8_t> table = {'1', '.', '1', '0'};
        Put32(table, 1);  // count
        Put32(table, 16); // frame 0's offset
        Put32(table, 0);  // no palette
        Put32(table, (1 << 16) | 1);
        Put32(table, 0);
        Put32(table, tag);
        Put32(table, 0);
        Put32(table, tag);
        Put32(table, 0);
        table.insert(table.end(), {3, 1, 0});
        return table;
    }

    /// <summary>The tag of a shape made by <see cref="Shape"/>.</summary>
    int32_t Tag(const std::shared_ptr<MCShape>& shape)
    {
        return VfxShapeMinxy(shape->FrameList(), 0) >> 16;
    }

    /// <summary>
    /// Writes the PAK <paramref name="name"/> of <paramref name="packets"/> (an empty one stores nothing). Written
    /// files go to disk (the memory source's scratch folder), where a PAK's packets open as PAKs of their own, as the
    /// game's loose sprite files do; a file held in memory takes no such children.
    /// </summary>
    void WritePak(std::string_view name, const std::vector<std::vector<uint8_t>>& packets)
    {
        MCPacketFile pak;
        REQUIRE_EQ(pak.Create(name), NO_ERR);
        pak.Reserve(static_cast<int32_t>(packets.size()));

        for (size_t i = 0; i < packets.size(); ++i)
        {
            pak.WritePacket(static_cast<int32_t>(i), packets[i], MCPacketStorage::Raw);
        }
    }

    /// <summary>A PAK of <paramref name="packets"/>, as the bytes of its file.</summary>
    /// <remarks>
    /// The file is written in a scratch folder of its own: callers build PAKs before their test's file source is
    /// installed (as constructor arguments), and the real one would write into the game's folder.
    /// </remarks>
    std::vector<uint8_t> Pak(const std::vector<std::vector<uint8_t>>& packets)
    {
        MCTestContextScope scope;
        scope.Context().SetFiles(std::make_unique<MCMemoryFileSource>());
        static int32_t made = 0;
        const std::string name = std::format("spritetest{}.pak", made++);
        WritePak(name, packets);
        MCFile file;
        REQUIRE_EQ(file.Open(name), NO_ERR);
        std::vector<uint8_t> bytes(file.FileSize());
        file.Read(bytes);
        return bytes;
    }

    /// <summary>A PAK of the shapes tagged <paramref name="tags"/>.</summary>
    std::vector<uint8_t> ShapePak(std::initializer_list<int32_t> tags)
    {
        std::vector<std::vector<uint8_t>> shapes;

        for (const int32_t tag : tags)
        {
            shapes.push_back(Shape(tag));
        }

        return Pak(shapes);
    }

    /// <summary>The bytes of the FIT text <paramref name="text"/>.</summary>
    std::vector<uint8_t> Fit(std::string_view text)
    {
        return {text.begin(), text.end()};
    }

    /// <summary>The packets of each mech part PAK's mech (SpriteFiles).</summary>
    constexpr int32_t PartPackets = 0x100;

    /// <summary>
    /// A context with the files a sprite manager opens: the sprite PAKs <c>test90.pak</c> and <c>test.pak</c>, the part
    /// PAKs (one mech, each part's packets tagged by part), the shadows, and the type PAK <c>types.pak</c>.
    /// </summary>
    struct SpriteFiles
    {
        SpriteFiles(std::vector<std::vector<uint8_t>> preferred, std::vector<std::vector<uint8_t>> fallback,
                    std::vector<std::vector<uint8_t>> types, int32_t partPackets = PartPackets)
        {
            // A PAK has at least one packet.
            for (std::vector<std::vector<uint8_t>>& packets :
                 {std::ref(preferred), std::ref(fallback), std::ref(types)})
            {
                if (packets.empty())
                {
                    packets.emplace_back();
                }
            }

            scope.Context().SetFiles(std::make_unique<MCMemoryFileSource>());
            WritePak("test90.pak", preferred);
            WritePak("test.pak", fallback);
            WritePak("types.pak", types);
            WritePak("shadow.pak", {Shape(900), Shape(901)});

            for (const std::string_view part : {"legs", "torsos", "rArms", "lArms"})
            {
                std::vector<std::vector<uint8_t>> packets;

                for (int32_t i = 0; i < partPackets; ++i)
                {
                    packets.push_back(Shape(1000 * (static_cast<int32_t>(part[0]) % 10) + i));
                }

                WritePak(std::format("{}.pak", part), {Pak(packets)});
            }

            std::expected<std::unique_ptr<MCSpriteManager>, std::string> manager =
                MCSpriteManager::Create("test", false);
            REQUIRE(manager.has_value());
            scope.Context().SetSpriteManager(std::move(*manager));
            std::expected<std::unique_ptr<MCAppearanceTypeList>, std::string> list =
                MCAppearanceTypeList::Create("types");
            REQUIRE(list.has_value());
            scope.Context().SetAppearanceTypeList(std::move(*list));
        }

        ~SpriteFiles() { Turn = savedTurn; }

        MCTestContextScope scope;
        int32_t savedTurn = Turn;
    };

    /// <summary>A VFX type: 5 states, 8 facings each, the normal state mirrored; blowing up 1 has 4 frames, 2 has 3.</summary>
    constexpr std::string_view VfxFit = "FITini\n"
                                        "[Main Info]\n"
                                        "[States]\n"
                                        "uc NumStates = 5\n"
                                        "[State0]\nuc State = 0\nul NumFrames = 1\nf FrameRate = 10.0\n"
                                        "ul BasePacketNumber = 0\nuc NumRotations = 8\nuc Symmetrical = 1\n"
                                        "[State1]\nuc State = 1\nul NumFrames = 4\nf FrameRate = 10.0\n"
                                        "ul BasePacketNumber = 8\nuc NumRotations = 8\nuc Symmetrical = 0\n"
                                        "[State2]\nuc State = 2\nul NumFrames = 1\nf FrameRate = 10.0\n"
                                        "ul BasePacketNumber = 16\nuc NumRotations = 8\nuc Symmetrical = 0\n"
                                        "[State3]\nuc State = 3\nul NumFrames = 3\nf FrameRate = 10.0\n"
                                        "ul BasePacketNumber = 24\nuc NumRotations = 8\nuc Symmetrical = 0\n"
                                        "[State4]\nuc State = 4\nul NumFrames = 1\nf FrameRate = 10.0\n"
                                        "ul BasePacketNumber = 32\nuc NumRotations = 8\nuc Symmetrical = 0\n"
                                        "FITend\n";

    /// <summary>40 shapes tagged by packet number.</summary>
    std::vector<uint8_t> FortyShapes()
    {
        std::vector<std::vector<uint8_t>> shapes;

        for (int32_t i = 0; i < 40; ++i)
        {
            shapes.push_back(Shape(i));
        }

        return Pak(shapes);
    }
}

TEST_CASE("sprites: a sensor blip plays 15 poses a second at any frame rate, every pose shown at 15 frames a second "
          "or more (OB-188)")
{
    // The poses a run of frames (their seconds) moves a blip on, and the most in one frame.
    const auto play = [](const std::vector<float>& frames)
    {
        float carried = 0.0f;
        int32_t poses = 0;
        int32_t most = 0;

        for (const float seconds : frames)
        {
            const int32_t moved = MCSensorBlipPoses(carried, seconds);
            poses += moved;
            most = std::max(most, moved);
        }

        return std::pair{poses, most};
    };

    constexpr int32_t Seconds = 10;
    constexpr auto PosesPlayed = static_cast<int32_t>(SensorBlipPosesPerSecond) * Seconds;

    for (const int32_t rate : {15, 30, 60, 144})
    {
        const std::vector<float> frames(static_cast<size_t>(rate * Seconds), 1.0f / static_cast<float>(rate));
        const auto [poses, most] = play(frames);
        CHECK(std::abs(poses - PosesPlayed) <= 1);
        CHECK_EQ(most, 1);
    }

    // At the original's 15 frames a second, a pose every frame.
    float carried = 0.0f;

    for (int32_t frame = 0; frame < PosesPlayed; ++frame)
    {
        CHECK_EQ(MCSensorBlipPoses(carried, 1.0f / SensorBlipPosesPerSecond), 1);
    }

    // Uneven frames, from 200 to 16 a second.
    constexpr uint32_t Seed = 188;
    std::mt19937 random(Seed);
    std::uniform_real_distribution<float> length(1.0f / 200.0f, 1.0f / 16.0f);
    std::vector<float> frames;
    double played = 0.0;

    while (played < Seconds)
    {
        frames.push_back(length(random));
        played += frames.back();
    }

    const auto [poses, most] = play(frames);
    CHECK(std::abs(poses - played * SensorBlipPosesPerSecond) <= 1.0);
    CHECK_EQ(most, 1);

    // A hitch moves it on by the poses it took, the rest carried; a frame of no time, or none, moves nothing.
    carried = 0.0f;
    CHECK_EQ(MCSensorBlipPoses(carried, 0.5f), 7);
    CHECK(std::abs(carried - 0.5f) < 1e-4f);
    CHECK_EQ(MCSensorBlipPoses(carried, 0.0f), 0);
    CHECK_EQ(MCSensorBlipPoses(carried, std::numeric_limits<float>::quiet_NaN()), 0);
    CHECK_EQ(MCSensorBlipPoses(carried, 1.0f / 30.0f), 1);
}

TEST_CASE("sprites: a shape packet takes its table, after a gesture header if it has one")
{
    const std::vector<uint8_t> table = Shape(7);
    MCRegisteredBlock bare(table.size(), MCDataKind::Shapes);
    std::ranges::copy(table, bare.Bytes().begin());
    const MCAddressKey packetStart = MCAddressKey::OfData(bare.Bytes());
    const MCShape plain(std::move(bare), {}, 3);
    CHECK(MCAddressKey::OfData(plain.FrameList()) == packetStart);
    CHECK_EQ(plain.FrameList().size(), table.size());
    CHECK_EQ(plain.LastTurnUsed, 3);
    CHECK(MCIsRegistered(MCAddressKey::OfData(plain.FrameList())));

    MCRegisteredBlock headed(table.size() + 6, MCDataKind::Shapes);
    std::ranges::copy(table, headed.Bytes().begin() + 6);
    const MCAddressKey headedStart = MCAddressKey::OfData(headed.Bytes());
    const MCShape gesture(std::move(headed), {}, 0);
    CHECK(MCAddressKey::OfData(gesture.FrameList()) == headedStart + 6);
    CHECK_EQ(gesture.FrameList().size(), table.size());

    // A first frame past the end of the packet: no table.
    std::vector<uint8_t> broken = table;
    broken.resize(16);
    MCRegisteredBlock short_(broken.size(), MCDataKind::Shapes);
    std::ranges::copy(broken, short_.Bytes().begin());
    CHECK(MCShape(std::move(short_), {}, 0).FrameList().empty());
}

TEST_CASE("sprites: a registered block is registered with the renderers for its lifetime")
{
    MCAddressKey data;
    {
        MCRegisteredBlock block(64, MCDataKind::Shapes);
        data = MCAddressKey::OfData(block.Bytes());
        REQUIRE(data);
        CHECK(std::ranges::all_of(block.Bytes(), [](uint8_t value) { return value == 0; }));
        const std::optional<MCDataBlock> registered = MCRegisteredBlockOf(data);
        REQUIRE(registered.has_value());
        CHECK(registered->End == data + 64);

        MCRegisteredBlock moved = std::move(block);
        CHECK(block.Empty());
        CHECK(MCAddressKey::OfData(moved.Bytes()) == data);
        CHECK(MCIsRegistered(data));
    }

    CHECK(!MCIsRegistered(data));
    CHECK(MCRegisteredBlock(0, MCDataKind::Shapes).Empty());
}

TEST_CASE("sprites: an appearance's shapes come from the 90-pixel sprite PAK, else from the full-size one")
{
    // Appearance 0 is in the preferred PAK; appearance 1's packet there is empty, so it comes from the other.
    SpriteFiles files({ShapePak({10, 11}), {}}, {ShapePak({20}), ShapePak({30, 31})}, {});
    MCSpriteManager& manager = *SpriteManager();
    CHECK_EQ(manager.NumAppearances(), 3);
    CHECK_EQ(manager.GetNumShapes(0), 2);
    CHECK_EQ(manager.GetNumShapes(1), 2);
    CHECK_EQ(manager.GetNumShapes(2), 0);

    std::shared_ptr<MCShape> shape = manager.GetShapeData(0, 1, 4, {});
    REQUIRE(shape != nullptr);
    CHECK_EQ(Tag(shape), 11);
    CHECK_EQ(shape->LastTurnUsed, 4);
    shape = manager.GetShapeData(1, 0, 4, {});
    REQUIRE(shape != nullptr);
    CHECK_EQ(Tag(shape), 30);

    // A missing packet or appearance gives nothing.
    CHECK(manager.GetShapeData(0, 2, 4, {}) == nullptr);
    CHECK(manager.GetShapeData(7, 0, 4, {}) == nullptr);
    CHECK_EQ(manager.Shapes().size(), 2u);

    // The shadows come with the manager.
    REQUIRE(!manager.MechShadow(1).empty());
    CHECK_EQ(VfxShapeMinxy(manager.MechShadow(1), 0) >> 16, 901);
    CHECK(manager.MechShadow(2).empty());
}

TEST_CASE("sprites: a part shape comes from the mech's packet of that part's PAK")
{
    SpriteFiles files({}, {}, {});
    const std::shared_ptr<MCShape> legs = SpriteManager()->GetMechShapeData(0, 5, MCMechPart::Legs, 1, {}, false);
    REQUIRE(legs != nullptr);
    CHECK_EQ(Tag(legs), 8005); // 'l' % 10 = 8
    const std::shared_ptr<MCShape> torso = SpriteManager()->GetMechShapeData(0, 6, MCMechPart::Torso, 1, {}, true);
    REQUIRE(torso != nullptr);
    CHECK_EQ(Tag(torso), 6006); // 't' % 10 = 6; no 90-pixel parts, so zoomed out gives the same art
    CHECK(SpriteManager()->GetMechShapeData(1, 0, MCMechPart::RightArm, 1, {}, false) == nullptr);
}

/// <summary>
/// Port-only (SPEC-first-use.md: the camera's surroundings): while an MCAskingAhead lives, a type's shape lookups load
/// nothing (the packet's HD frames are asked for instead) and give a shape only when it's loaded already; after it, they
/// load as before.
/// </summary>
TEST_CASE("sprites: asked ahead, a type's shape lookup loads nothing and gives only a shape already loaded")
{
    SpriteFiles files({FortyShapes()}, {{}}, {Fit(VfxFit)});
    auto type = std::static_pointer_cast<MCVfxAppearanceType>(AppearanceTypeList().GetAppearance(0x02000000));
    REQUIRE(type != nullptr);
    float frameRate = 0.0f;
    bool reverse = false;

    {
        const MCAppearanceType::MCAskingAhead asking;
        CHECK(type->GetShape(MCActorState::Damaged, NoSubState, 0, frameRate, reverse) == nullptr);
        CHECK(SpriteManager()->Shapes().empty());
    }

    const std::shared_ptr<MCShape> shape = type->GetShape(MCActorState::Damaged, NoSubState, 0, frameRate, reverse);
    REQUIRE(shape != nullptr);
    CHECK_EQ(SpriteManager()->Shapes().size(), 1u);

    {
        const MCAppearanceType::MCAskingAhead asking;
        CHECK(type->GetShape(MCActorState::Damaged, NoSubState, 0, frameRate, reverse) == shape);
        CHECK(type->GetShape(MCActorState::Normal, NoSubState, 0, frameRate, reverse) == nullptr);
        CHECK_EQ(SpriteManager()->Shapes().size(), 1u);
    }

    CHECK(type->GetShape(MCActorState::Normal, NoSubState, 0, frameRate, reverse) != nullptr);
    CHECK_EQ(SpriteManager()->Shapes().size(), 2u);
}

TEST_CASE("sprites: a type finds its shapes once, and the cache drops shapes unused for two turns")
{
    SpriteFiles files({FortyShapes()}, {{}}, {Fit(VfxFit)});
    auto type = std::static_pointer_cast<MCVfxAppearanceType>(AppearanceTypeList().GetAppearance(0x02000000));
    REQUIRE(type != nullptr);
    CHECK_EQ(type->ShapeList.size(), 40u);
    CHECK(AppearanceTypeList().GetAppearance(0x02000000) == type);
    CHECK_EQ(type->NumUsers, 2);

    Turn = 10;
    float frameRate = 0.0f;
    bool reverse = false;
    std::shared_ptr<MCShape> shape = type->GetShape(MCActorState::Damaged, NoSubState, 0, frameRate, reverse);
    REQUIRE(shape != nullptr);
    CHECK_EQ(Tag(shape), 16);
    CHECK(shape->Owner.lock() == type);
    CHECK_EQ(SpriteManager()->Shapes().size(), 1u);

    // A hit: the same shape, marked used this turn.
    Turn = 11;
    CHECK(type->GetShape(MCActorState::Damaged, NoSubState, 0, frameRate, reverse) == shape);
    CHECK_EQ(shape->LastTurnUsed, 11);
    CHECK_EQ(SpriteManager()->Shapes().size(), 1u);

    auto appearance = std::make_unique<MCVfxAppearance>();
    appearance->Init(type);
    appearance->CurrentShape = shape;
    shape.reset();

    // Used last turn: kept. Two turns ago: dropped, and the type and its users forget it.
    Turn = 12;
    SpriteManager()->DumpLru();
    CHECK_EQ(SpriteManager()->Shapes().size(), 1u);
    Turn = 13;
    SpriteManager()->DumpLru();
    CHECK(SpriteManager()->Shapes().empty());
    CHECK(type->ShapeList[16].expired());
    CHECK(appearance->CurrentShape.expired());

    // When the type goes, its shapes stay cached without an owner, and the next dump frees them.
    shape = type->GetShape(MCActorState::Normal, NoSubState, 0, frameRate, reverse);
    REQUIRE(shape != nullptr);
    shape.reset();
    appearance.reset();
    CHECK_EQ(AppearanceTypeList().RemoveAppearance(*type), 0);
    CHECK(AppearanceTypeList().Types().empty());
    type.reset();
    REQUIRE_EQ(SpriteManager()->Shapes().size(), 1u);
    CHECK(SpriteManager()->Shapes()[0]->Owner.expired());
    SpriteManager()->DumpLru();
    CHECK(SpriteManager()->Shapes().empty());
}

TEST_CASE("sprites: a VFX state's packet follows the facing, mirrored in a symmetrical state")
{
    SpriteFiles files({FortyShapes()}, {{}}, {Fit(VfxFit)});
    auto type = std::static_pointer_cast<MCVfxAppearanceType>(AppearanceTypeList().GetAppearance(0x02000000));
    REQUIRE(type != nullptr);
    float frameRate = 0.0f;
    bool reverse = true;

    // 8 facings of 45 degrees: 90 degrees is the third.
    CHECK_EQ(Tag(type->GetShape(MCActorState::Normal, NoSubState, 90, frameRate, reverse)), 2);
    CHECK(!reverse);
    CHECK_EQ(frameRate, 10.0f);
    // The normal state is symmetrical: -90 is 90 mirrored.
    CHECK_EQ(Tag(type->GetShape(MCActorState::Normal, NoSubState, -90, frameRate, reverse)), 2);
    CHECK(reverse);
    // The damaged state isn't: -90 is 270, the seventh facing.
    CHECK_EQ(Tag(type->GetShape(MCActorState::Damaged, NoSubState, -90, frameRate, reverse)), 16 + 6);
    CHECK(!reverse);
    // A state the type hasn't gives no shape.
    CHECK(type->GetShape(MCActorState::FallenDamaged, NoSubState, 0, frameRate, reverse) == nullptr);
}

TEST_CASE("sprites: a VFX appearance shows damage as blowing up 1, then 2, then destroyed")
{
    SpriteFiles files({FortyShapes()}, {{}}, {Fit(VfxFit)});
    MCVfxAppearance appearance;
    appearance.Init(AppearanceTypeList().GetAppearance(0x02000000));
    REQUIRE(appearance.AppearType != nullptr);

    // Blowing up 1 has 4 frames, blowing up 2 has 3: each damage level is one of their frames.
    const std::vector<std::tuple<uint32_t, MCActorState, int32_t>> levels = {
        {0, MCActorState::Normal, -1},     {2, MCActorState::BlowingUp1, 2}, {3, MCActorState::BlowingUp1, 3},
        {4, MCActorState::BlowingUp2, 0},  {6, MCActorState::BlowingUp2, 2}, {7, MCActorState::Destroyed, -1},
        {20, MCActorState::Destroyed, -1},
    };

    for (const auto& [level, state, frame] : levels)
    {
        MCTest::Scope scope(std::format("damage level {}", level));
        appearance.SetDamageLvl(level);
        CHECK(appearance.CurrentState == state);
        CHECK_EQ(appearance.CurrentFrame, frame);
        CHECK(appearance.DamageSet);
    }

    CHECK_EQ(appearance.StateExists(MCActorState::BlowingUp2), 3);
    CHECK_EQ(appearance.StateExists(MCActorState::FallenDamaged), 0);
}

/// <summary>
/// OB-187: a VFX state started as under the original's frame lock (StartsAsLocked) takes the lock's 15th of a second for
/// its first step. A state of 15 frames a second then starts on its second frame at any frame rate, as the lock's
/// first step draws it, and plays out when the lock's does (within a frame); started as before, frames faster than the
/// lock's draw its first frame first.
/// </summary>
TEST_CASE("sprites: a VFX state started as under the frame lock takes the lock's frame for its first step (OB-187)")
{
    constexpr std::string_view SlowRate = "f FrameRate = 10.0";
    std::string fit(VfxFit);
    fit.replace(fit.find(SlowRate, fit.find("[State1]")), SlowRate.size(), "f FrameRate = 15.0");
    SpriteFiles files({FortyShapes()}, {{}}, {Fit(fit)});

    struct RestoreFrameLength
    {
        float Saved = FrameLength;
        ~RestoreFrameLength() { FrameLength = Saved; }
    } restore;

    // Blowing up 1 has 4 frames: under the lock it plays out three 15ths after its first step.
    constexpr int32_t BlowingUpFrames = 4;
    constexpr float LockPlayedOut = static_cast<float>(BlowingUpFrames - 1) * LockedFrameLength;
    constexpr float Slack = 1e-4f;
    constexpr int32_t MostSteps = 100;

    for (const float length : {1.0f / 60.0f, 1.0f / 30.0f, LockedFrameLength, 1.0f / 10.0f})
    {
        for (const bool locked : {true, false})
        {
            MCTest::Scope scope(
                std::format("frames of {:.4f} s, {}", length, locked ? "started as locked" : "as before"));
            MCVfxAppearance appearance;
            appearance.Init(AppearanceTypeList().GetAppearance(0x02000000));
            REQUIRE(appearance.AppearType != nullptr);
            appearance.SetTypeId(MCActorState::BlowingUp1, NoSubState);
            appearance.StartsAsLocked = locked;
            FrameLength = length;
            appearance.Update();
            CHECK_EQ(appearance.CurrentFrame, locked || LockedFrameLength <= length ? 1 : 0);

            if (!locked)
            {
                continue;
            }

            // Update gives 0 as the state loops: the step that plays it out.
            int32_t steps = 1;

            while (appearance.Update() != 0)
            {
                ++steps;
                REQUIRE(steps < MostSteps);
            }

            const float playedOut = static_cast<float>(steps) * length;
            CHECK(LockPlayedOut - Slack <= playedOut);
            CHECK(playedOut <= LockPlayedOut + length + Slack);
        }
    }

    // A state set again starts as before unless asked.
    MCVfxAppearance appearance;
    appearance.Init(AppearanceTypeList().GetAppearance(0x02000000));
    appearance.StartsAsLocked = true;
    appearance.SetTypeId(MCActorState::BlowingUp1, NoSubState);
    CHECK(!appearance.StartsAsLocked);
}

/// <summary>
/// OB-187: a tree a mech knocks over starts its fall as under the original's frame lock: with frames of a 30th of a
/// second the first it draws is the fall's second (the expansion's trees' first is empty), as the lock's first step draws.
/// </summary>
TEST_CASE_ISOLATED("game: a knocked-over tree starts its fall as under the original's frame lock (OB-187)")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    REQUIRE(MCTestGame::StartMission(1));
    constexpr float FrameSeconds = 1.0f / 30.0f;
    const std::shared_ptr<MCMover> mech = GetMoverFromPartId(0x200);
    REQUIRE(mech != nullptr);
    std::shared_ptr<MCTree> tree;

    for (const std::shared_ptr<MCObjectList>& list : ObjectList()->Lists())
    {
        for (const std::shared_ptr<MCBaseObject> object : *list)
        {
            if (tree == nullptr && object != nullptr && object->ObjectClass == MCObjectClass::Tree)
            {
                tree = std::static_pointer_cast<MCTree>(object);
            }
        }
    }

    REQUIRE(tree != nullptr);
    Eye()->SetPosition(tree->GetPosition());
    MCTestGame::RunFrame(FrameSeconds);
    REQUIRE(!tree->Falling);
    REQUIRE(!tree->Burnt);
    tree->TypeAs<MCTreeType>().HandleCollision(*tree, *mech);
    REQUIRE(tree->Falling);
    MCTestGame::RunFrame(FrameSeconds);
    CHECK(tree->Appearance->CurrentState == MCActorState::BlowingUp1);
    CHECK_EQ(tree->Appearance->CurrentFrame, 1);
}

/// <summary>
/// OB-326: a gas tower no script has turned on or off is drawn whole. Its one frame at rest is its animation's first
/// shape, which leaves out all that moves: it's drawn with the animation's first change over it, as the tower's first
/// frame of starting up is. Destroyed, its frame is whole and drawn alone. At the view's edge, where it's drawn without
/// an update, it's whole from the start of a state too. A type that isn't scaled rests as before.
/// </summary>
TEST_CASE_ISOLATED("game: a gas tower no script has turned on is drawn whole (OB-326)")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    REQUIRE(MCTestGame::StartMission(1));
    constexpr float FrameSeconds = 1.0f / 15.0f;
    constexpr int32_t GasTowerType = 640;
    constexpr uint8_t StartingUp = 0;
    std::shared_ptr<MCTreeBuilding> tower;

    for (const std::shared_ptr<MCObjectList>& list : ObjectList()->Lists())
    {
        for (const std::shared_ptr<MCBaseObject> object : *list)
        {
            if (object != nullptr && object->ObjectClass == MCObjectClass::TreeBuilding &&
                std::static_pointer_cast<MCTreeBuilding>(object)->GetObjectType()->ObjTypeNum == GasTowerType)
            {
                tower = std::static_pointer_cast<MCTreeBuilding>(object);
            }
        }
    }

    REQUIRE(tower != nullptr);
    RevealAll();
    Eye()->ChangeTarget(nullptr, false);
    Eye()->SetPosition(tower->GetPosition());
    MCTestGame::RunFrame(FrameSeconds);

    // The changes drawn over the tower's first shape in a frame of the given state, and its frames drawn alone.
    struct TowerDraws
    {
        std::vector<int32_t> Changes;
        size_t Alone = 0;
        const uint8_t* Shapes = nullptr;
    };

    // Of the draws made from the given one on.
    const auto drawnFrom = [&](size_t first)
    {
        const std::shared_ptr<MCShape> shape = tower->Appearance->CurrentShape.lock();
        REQUIRE(shape != nullptr);
        TowerDraws draws;
        draws.Shapes = shape->FrameList().data();

        for (size_t i = first; i < ElementList().MadeCount(); ++i)
        {
            const MCElement& element = ElementList().Made(i);

            if (const auto* delta = dynamic_cast<const MCDeltaElement*>(&element);
                delta != nullptr && delta->ShapeTable.data() == draws.Shapes)
            {
                draws.Changes.push_back(delta->FrameNum);
            }
            else if (const auto* frame = dynamic_cast<const MCVfxElement*>(&element);
                     frame != nullptr && frame->ShapeTable.data() == draws.Shapes)
            {
                draws.Alone++;
            }
        }

        return draws;
    };

    const auto drawnIn = [&](MCActorState state, uint8_t subState)
    {
        tower->Appearance->SetTypeId(state, subState);
        MCTestGame::RunFrame(FrameSeconds);
        return drawnFrom(0);
    };

    const auto drawnAtEdgeIn = [&](MCActorState state, uint8_t subState)
    {
        tower->Appearance->SetTypeId(state, subState);
        const size_t made = ElementList().MadeCount();
        tower->RenderAtEdge();
        return drawnFrom(made);
    };

    const std::vector<int32_t> firstChange = {0};
    const TowerDraws atRest = drawnIn(MCActorState::Normal, NoSubState);
    CHECK(atRest.Changes == firstChange);
    CHECK_EQ(atRest.Alone, 0u);

    const TowerDraws starting = drawnIn(MCActorState::Normal, StartingUp);
    CHECK(starting.Changes == firstChange);
    CHECK_EQ(starting.Shapes, atRest.Shapes);

    CHECK(drawnAtEdgeIn(MCActorState::Normal, NoSubState).Changes == firstChange);
    CHECK(drawnAtEdgeIn(MCActorState::Normal, StartingUp).Changes == firstChange);

    bool& scaled = tower->Appearance->AppearType->Scaled;
    REQUIRE(scaled);
    scaled = false;
    const TowerDraws unscaled = drawnIn(MCActorState::Normal, NoSubState);
    scaled = true;
    CHECK(unscaled.Changes.empty());
    CHECK_EQ(unscaled.Alone, 1u);

    const TowerDraws destroyed = drawnIn(MCActorState::Destroyed, NoSubState);
    CHECK(destroyed.Changes.empty());
    CHECK(destroyed.Alone > 0);
}

TEST_CASE(
    "sprites: a ground vehicle's turret follows the body's facings, and only a type with 4 states has the extra one")
{
    constexpr std::string_view gvFit = "FITini\n"
                                       "[Main Info]\nul NumParts = 2\nf TurretOffset = 1.5\n"
                                       "[States]\nuc NumStates = 3\n"
                                       "[State0]\nuc State = 0\nul NumFrames = 1\nf FrameRate = 10.0\n"
                                       "ul BasePacketNumber = 0\nuc NumRotations = 8\n"
                                       "[State1]\nuc State = 1\nul NumFrames = 1\nf FrameRate = 10.0\n"
                                       "ul BasePacketNumber = 16\nuc NumRotations = 8\n"
                                       "[State2]\nuc State = 2\nul NumFrames = 2\nf FrameRate = 10.0\n"
                                       "ul BasePacketNumber = 32\nuc NumRotations = 4\n"
                                       "FITend\n";
    SpriteFiles files({FortyShapes()}, {{}}, {Fit(gvFit)});
    auto type = std::static_pointer_cast<MCGVAppearanceType>(AppearanceTypeList().GetAppearance(0x05000000));
    REQUIRE(type != nullptr);
    CHECK(!type->HasExtraState);
    float frameRate = 0.0f;

    // Body packets 0..7, the turret's 8..15; 135 degrees is the fourth facing, -45 is 315 (the eighth).
    CHECK_EQ(Tag(type->GetShape(MCGVActorState::Normal, 135, 0, frameRate)), 3);
    CHECK_EQ(Tag(type->GetShape(MCGVActorState::Normal, 135, 1, frameRate)), 8 + 3);
    CHECK_EQ(Tag(type->GetShape(MCGVActorState::Damaged, -45, 1, frameRate)), 16 + 8 + 7);
    CHECK(type->GetShape(MCGVActorState::Normal, 0, 2, frameRate) == nullptr);

    MCGVAppearance appearance;
    appearance.Init(type);
    CHECK_EQ(appearance.NumParts, 2);
    appearance.SetTypeId(MCGVActorState::Destroyed);
    CHECK(appearance.CurrentState == MCGVActorState::Destroyed);
    CHECK_EQ(appearance.StateExists(MCGVActorState::Destroyed), 2);
    // No extra state: the state stays.
    appearance.SetTypeId(MCGVActorState::Extra);
    CHECK(appearance.CurrentState == MCGVActorState::Destroyed);
    CHECK_EQ(appearance.StateExists(MCGVActorState::Extra), 0);
}

namespace
{
    /// <summary>
    /// A mech tree: gesture 2 (stand) with 8 leg facings and 16 upper-body ones, symmetrical; gesture 14 (a fall) with
    /// 32 facings, not symmetrical. Parts in its own PAK files 0.
    /// </summary>
    std::string MechFit(bool withTable)
    {
        std::string fit = "FITini\n"
                          "[Main Info]\nst Name = \"Test Mech\"\nul legFileNumber = 0\nul torsoFileNumber = 0\n"
                          "ul rightArmFileNumber = 0\nul leftArmFileNumber = 0\n"
                          "[Parts]\nuc NumParts = 4\n"
                          "[SpecialInfo]\nf fb_d_xlat = 0.0\nul jumpAirborne = 0\nul jumpHold = 0\n"
                          "f jumpStartLandTime = 0.0\nf jumpMaxDistance = 0.0\nf jumpGravity = 0.0\n"
                          "f jumpStartVel = 0.0\nul r_fb_w_fb_frame = 1\nul r_ff_w_ff_frame = 2\n"
                          "ul s_fb_w_fb_frame = 3\nul s_ff_w_ff_frame = 4\nul walk_to_w_r_frame = 5\n"
                          "ul run_to_r_w_frame = 6\n";

        if (withTable)
        {
            fit += "[TransitionTable]\nc[3] TransitionArray = 7, 8, 9\n";
        }

        fit += "[Gestures]\nuc NumGestures = 15\n";

        for (int32_t i = 0; i < 15; ++i)
        {
            const bool fall = i == 14;
            fit += std::format("[Gestures{}]\nuc State = 0\nul NumFrames = {}\nf FrameRate = {}\n"
                               "ul BasePacketNumber = 0\nuc[4] NumRotations = {}\nuc Symmetrical = {}\n"
                               "uc ArmSymmetrical = {}\nuc ForwardResult = 0\nuc ReverseResult = 0\n"
                               "f StartVelocity = 0.0\nf EndVelocity = 0.0\n",
                               i, i == 2 || fall ? 10 : 0, fall ? "-15.0" : "15.0",
                               fall ? "32, 32, 32, 32" : "8, 16, 16, 16", fall ? 0 : 1, fall ? 0 : 1);
        }

        return fit + "FITend\n";
    }
}

/// <summary>
/// Port-only (SPEC-first-use.md: the camera's surroundings): the packets a mech part has read ahead (MCSpriteTree::
/// PacketsAhead) are its gesture's at its facing and, with turns, those of the facings a turn comes to (the legs' one
/// either side, the upper parts' two), each its gesture's frames whole, the legs' with their turn middles; each is asked
/// for once (the tree's, for any mech of it).
/// </summary>
TEST_CASE("sprites: a part's packets read ahead are its facing's and those a turn comes to, each asked for once")
{
    SpriteFiles files({}, {}, {Fit(MechFit(false))});
    auto tree = std::static_pointer_cast<MCSpriteTree>(AppearanceTypeList().GetAppearance(0x01000000));
    REQUIRE(tree != nullptr);
    constexpr int32_t Stand = 2;
    const auto folderOf = [&](MCMechPart part, uint32_t packet)
    {
        return MCHdArt::FolderOf(
            MCHdArt::MechShapeKey{SpriteManager()->PartFileName(part, true), tree->FileNumbers[part], packet});
    };

    const std::optional<MCGesturePacket> legs = tree->GesturePacket(Stand, 0, 90.0f);
    REQUIRE(legs.has_value());
    std::vector<uint32_t> expected{legs->Packet};
    std::ranges::copy(MCSpriteTree::NeighbourPackets(*legs, 1), std::back_inserter(expected));
    std::vector<MCHdArt::PacketAhead> packets;
    tree->PacketsAhead(Stand, 0, 90.0f, true, packets);
    REQUIRE_EQ(packets.size(), expected.size());

    for (size_t at = 0; at < packets.size(); ++at)
    {
        MCTest::Scope scope(std::format("packet {}", expected[at]));
        CHECK(packets[at].Folder == folderOf(MCMechPart::Legs, expected[at]));
        CHECK(packets[at].Frames == std::optional(static_cast<int32_t>(tree->Gestures[Stand].NumFrames)));
        CHECK(packets[at].TurnMiddles);
    }

    // Asked for again, by any mech of the tree: none.
    packets.clear();
    tree->PacketsAhead(Stand, 0, 90.0f, true, packets);
    CHECK(packets.empty());

    // The torso: its own facing's alone without turns, with no turn middles; with them, two facings either side.
    const std::optional<MCGesturePacket> torso = tree->GesturePacket(Stand, 1, 90.0f);
    REQUIRE(torso.has_value());
    tree->PacketsAhead(Stand, 1, 90.0f, false, packets);
    REQUIRE_EQ(packets.size(), 1u);
    CHECK(packets.front().Folder == folderOf(MCMechPart::Torso, torso->Packet));
    CHECK(!packets.front().TurnMiddles);
    packets.clear();
    tree->PacketsAhead(Stand, 1, 90.0f, true, packets);
    CHECK_EQ(packets.size(), MCSpriteTree::NeighbourPackets(*torso, 2).size());
}

/// <summary>
/// Port-only (SPEC-first-use.md; the guard's canyon, the force's guns raised at once): a gesture to come has the frames it
/// starts on read sooner (MCSpriteTree::PacketsAhead with an MCGestureStart): its first, or its last for one played
/// backwards, each asked for apart from the packet whole and from the other end, once; no more than the gesture has.
/// </summary>
TEST_CASE("sprites: the frames a gesture starts on are asked for apart from its packet whole, its first or its last")
{
    SpriteFiles files({}, {}, {Fit(MechFit(false))});
    auto tree = std::static_pointer_cast<MCSpriteTree>(AppearanceTypeList().GetAppearance(0x01000000));
    REQUIRE(tree != nullptr);
    constexpr int32_t Stand = 2;
    constexpr int32_t Torso = 1;
    constexpr int32_t Legs = 0;
    constexpr int32_t StartFrames = 2;
    constexpr float Facing = 90.0f;
    const auto frames = static_cast<int32_t>(tree->Gestures[Stand].NumFrames);
    REQUIRE(frames > StartFrames);
    std::vector<MCHdArt::PacketAhead> packets;

    // Whole, then its first frames and its last: each asked for.
    tree->PacketsAhead(Stand, Torso, Facing, false, packets);
    tree->PacketsAhead(Stand, Torso, Facing, false, packets, MCGestureStart{StartFrames});
    tree->PacketsAhead(Stand, Torso, Facing, false, packets, MCGestureStart{StartFrames, true});
    REQUIRE_EQ(packets.size(), 3u);
    CHECK(packets[0].Frames == std::optional(frames));
    CHECK_EQ(packets[0].First, 0);
    CHECK(packets[1].Frames == std::optional(StartFrames));
    CHECK_EQ(packets[1].First, 0);
    CHECK(packets[2].Frames == std::optional(StartFrames));
    CHECK_EQ(packets[2].First, frames - StartFrames);
    CHECK(packets[1].Folder == packets[0].Folder);
    CHECK(packets[2].Folder == packets[0].Folder);

    // Asked for again: none.
    packets.clear();
    tree->PacketsAhead(Stand, Torso, Facing, false, packets, MCGestureStart{StartFrames});
    tree->PacketsAhead(Stand, Torso, Facing, false, packets, MCGestureStart{StartFrames, true});
    CHECK(packets.empty());

    // More frames than the gesture has: its frames, from its first.
    tree->PacketsAhead(Stand, Legs, Facing, false, packets, MCGestureStart{frames + 1, true});
    REQUIRE_EQ(packets.size(), 1u);
    CHECK(packets[0].Frames == std::optional(frames));
    CHECK_EQ(packets[0].First, 0);
}

/// <summary>
/// Port-only (SPEC-first-use.md: what comes next where a turn takes it): a gesture a hand-over starts part way through
/// (a walk after the stand to walk, a stride taken up again) has the frames it starts on asked for from that frame,
/// apart from its first frames, once; up to its last frame at most; none asked uses nothing up.
/// </summary>
TEST_CASE("sprites: a gesture started part way through is asked for from the frame it starts on")
{
    SpriteFiles files({}, {}, {Fit(MechFit(false))});
    auto tree = std::static_pointer_cast<MCSpriteTree>(AppearanceTypeList().GetAppearance(0x01000000));
    REQUIRE(tree != nullptr);
    constexpr int32_t Stand = 2;
    constexpr int32_t Torso = 1;
    constexpr int32_t StartFrames = 2;
    constexpr int32_t From = 1;
    constexpr int32_t PastEnd = 5;
    constexpr float Facing = 90.0f;
    const auto frames = static_cast<int32_t>(tree->Gestures[Stand].NumFrames);
    REQUIRE(frames > From + StartFrames);
    std::vector<MCHdArt::PacketAhead> packets;

    // No frames: nothing asked, and the start can still be asked for.
    tree->PacketsAhead(Stand, Torso, Facing, false, packets, MCGestureStart{0, false, From});
    CHECK(packets.empty());

    // From its first frame and from another: each asked for, once.
    tree->PacketsAhead(Stand, Torso, Facing, false, packets, MCGestureStart{StartFrames});
    tree->PacketsAhead(Stand, Torso, Facing, false, packets, MCGestureStart{StartFrames, false, From});
    tree->PacketsAhead(Stand, Torso, Facing, false, packets, MCGestureStart{StartFrames, false, From});
    REQUIRE_EQ(packets.size(), 2u);
    CHECK_EQ(packets[0].First, 0);
    CHECK_EQ(packets[1].First, From);
    CHECK(packets[1].Frames == std::optional(StartFrames));
    CHECK(packets[1].Folder == packets[0].Folder);

    // Past the end: its last frame alone, the same start as from its last.
    packets.clear();
    tree->PacketsAhead(Stand, Torso, Facing, false, packets, MCGestureStart{StartFrames, false, frames + PastEnd});
    tree->PacketsAhead(Stand, Torso, Facing, false, packets, MCGestureStart{StartFrames, false, frames - 1});
    REQUIRE_EQ(packets.size(), 1u);
    CHECK_EQ(packets[0].First, frames - 1);
    CHECK(packets[0].Frames == std::optional(1));
}

/// <summary>
/// Port-only (the first-use rule's load, 760ed525: every gesture read at the load): the packets a mech's gestures can
/// give (MCSpriteTree::AllPackets) are only those its part PAK holds. A tree's gestures can name facings past the PAK's
/// end (the legs90 PAKs hold 189 packets, and gestures with frames name 189 on): no mech plays them, and the original
/// never reads them, so the load asks for none (the guard counted each as an original read, its folder having no record).
/// </summary>
TEST_CASE("sprites: the packets a mech's gestures give at the load are only those its part PAKs hold")
{
    const auto legsPackets = [](int32_t partPackets)
    {
        SpriteFiles files({}, {}, {Fit(MechFit(false))}, partPackets);
        auto tree = std::static_pointer_cast<MCSpriteTree>(AppearanceTypeList().GetAppearance(0x01000000));
        REQUIRE(tree != nullptr);
        std::vector<uint32_t> legs;

        for (const MCGesturePacket& where : tree->AllPackets())
        {
            if (where.FilePart == MCMechPart::Legs)
            {
                legs.push_back(where.Packet);
            }
        }

        return legs;
    };

    // With every packet held, the legs' last is the PAK's end for the next try.
    const std::vector<uint32_t> all = legsPackets(PartPackets);
    REQUIRE(!all.empty());
    const uint32_t last = std::ranges::max(all);
    REQUIRE(last < static_cast<uint32_t>(PartPackets));

    // A PAK ending at that packet: it and any past it left out, every other kept.
    const std::vector<uint32_t> held = legsPackets(static_cast<int32_t>(last));
    CHECK(std::ranges::all_of(held, [last](uint32_t packet) { return packet < last; }));
    CHECK_EQ(held.size(),
             static_cast<size_t>(std::ranges::count_if(all, [last](uint32_t packet) { return packet < last; })));
    CHECK(held.size() < all.size());
}

/// <summary>
/// Port-only (the first-use rule's load, 760ed525: every loaded type's appearance's packets read at the load): a type
/// that draws none of its shapes asks for none (MCAppearanceType::DrawsShapes). The Catapult's arms are frameless arm
/// types over PAKs of blank packets, never drawn; the guard counted each packet as an original read.
/// </summary>
TEST_CASE("sprites: a frameless arm type asks for none of its packets at the load, an arm with frames for them")
{
    constexpr uint32_t ArmAppearance = 0x06000000;
    // Whether an arm type of <frames> frames draws its shapes, and how many packets it asks for at the load.
    const auto armAsks = [](uint32_t frames)
    {
        SpriteFiles files(
            {FortyShapes()}, {{}},
            {Fit(std::format("FITini\n[Main Info]\n[State]\nul NumFrames = {}\nf FrameRate = 10.0\n"
                             "ul BasePacketNumber = 0\nuc NumRotations = 32\nul Symmetrical = 1\nFITend\n",
                             frames))});
        const std::shared_ptr<MCAppearanceType> type = AppearanceTypeList().GetAppearance(ArmAppearance);
        REQUIRE(type != nullptr);
        return std::pair(type->DrawsShapes(), type->ShapesUnloaded().size());
    };

    const auto [drawn, drawnAsks] = armAsks(1);
    CHECK(drawn);
    CHECK(drawnAsks > 0u);
    const auto [frameless, framelessAsks] = armAsks(0);
    CHECK(!frameless);
    CHECK_EQ(framelessAsks, 0u);
}

TEST_CASE("sprites: a mech part's packet follows its gesture and facing, mirrored where the gesture is symmetrical")
{
    SpriteFiles files({}, {}, {Fit(MechFit(false))});
    auto tree = std::static_pointer_cast<MCSpriteTree>(AppearanceTypeList().GetAppearance(0x01000000));
    REQUIRE(tree != nullptr);
    CHECK_EQ(tree->NumGestures, 15);
    CHECK(!tree->TransitionArray.has_value());
    CHECK_EQ(tree->SpecialInfo.WalkToWSFrame, NoFrame);

    // Stand (gesture 2, the third gesture stored): the legs have 9 stored facings, the mirrored upper body 17.
    std::optional<MCGesturePacket> where = tree->GesturePacket(2, 0, 90.0f);
    REQUIRE(where.has_value());
    CHECK(where->FilePart == MCMechPart::Legs);
    CHECK_EQ(where->Packet, 2u * 9 + 2);
    CHECK_EQ(where->ListIndex, PartShapeStart[MCMechPart::Legs] + 2 * 9 + 2);
    CHECK(!where->Reverse);
    where = tree->GesturePacket(2, 0, -90.0f);
    CHECK_EQ(where->Packet, 2u * 9 + 2);
    CHECK(where->Reverse);
    // Straight ahead is never mirrored.
    CHECK(!tree->GesturePacket(2, 0, -1.0f)->Reverse);

    // The tree's parts 2 and 3 are the left and the right arm's sprites.
    where = tree->GesturePacket(2, 2, 45.0f);
    CHECK(where->FilePart == MCMechPart::LeftArm);
    CHECK_EQ(where->Packet, 2u * 17 + 2);
    CHECK_EQ(where->ListIndex, PartShapeStart[MCMechPart::LeftArm] + 2 * 17 + 2);
    CHECK(tree->GesturePacket(2, 3, 45.0f)->FilePart == MCMechPart::RightArm);

    // A fall (gesture 14, the 13th stored) has only every fourth facing, unmirrored: 100 degrees is facing 9, drawn as 8.
    where = tree->GesturePacket(14, 1, 100.0f);
    CHECK_EQ(where->Packet, 12u * 32 + 8);
    where = tree->GesturePacket(14, 1, -100.0f);
    CHECK_EQ(where->Packet, 12u * 32 + 24);
    CHECK(!where->Reverse);

    // The way the drawn facing points: its first angle, mirrored with the sprite.
    int32_t reverse = 0;
    float frameRate = 0.0f;
    std::optional<MCDrawnFacing> drawn = tree->DrawnFacing(2, 0, 90.0f);
    REQUIRE(drawn.has_value());
    CHECK_EQ(drawn->Degrees, 80.0f);
    CHECK(!drawn->Mirrored);
    drawn = tree->DrawnFacing(2, 0, -90.0f);
    CHECK_EQ(drawn->Degrees, -80.0f);
    CHECK(drawn->Mirrored);
    // Just left of straight ahead: drawn as straight ahead, though the frame's mirroring (SetGesture's) mirrors it.
    drawn = tree->DrawnFacing(2, 0, -1.0f);
    CHECK_EQ(drawn->Degrees, 0.0f);
    CHECK(!drawn->Mirrored);
    tree->SetGesture(2, 0, -1.0f, reverse, frameRate);
    CHECK_EQ(reverse, 1);
    CHECK_EQ(tree->DrawnFacing(14, 1, 100.0f)->Degrees, 8 * 360.0f / 33.0f);

    // Turn middles (the legs' 9 facings round, 40 degrees apart): none in a facing's first half; in its second, halfway
    // to the next facing, mirrored on the other side; from straight ahead on the other side, halfway to the next facing
    // mirrored; on the other side of straight back, straight back.
    constexpr float Apart = 40.0f;
    CHECK(!tree->TurnMiddle(2, 10.0f).has_value());
    std::optional<MCTurnMiddle> middle = tree->TurnMiddle(2, 25.0f);
    REQUIRE(middle.has_value());
    CHECK_EQ(middle->Step, TurnStep);
    CHECK_EQ(middle->Toward, 1);
    CHECK(!middle->TowardMirrored);
    CHECK_EQ(middle->Degrees, Apart / 2);
    where = tree->GesturePacket(2, 0, middle->TowardRotation);
    CHECK_EQ(where->Packet, 2u * 9 + 1);
    CHECK(!where->Reverse);
    middle = tree->TurnMiddle(2, -25.0f);
    REQUIRE(middle.has_value());
    CHECK_EQ(middle->Step, TurnMirroredStep);
    CHECK_EQ(middle->Toward, 1);
    CHECK(middle->TowardMirrored);
    CHECK_EQ(middle->Degrees, -Apart / 2);
    middle = tree->TurnMiddle(2, -70.0f);
    REQUIRE(middle.has_value());
    CHECK_EQ(middle->Step, TurnStep);
    CHECK_EQ(middle->Toward, 2);
    CHECK(!middle->TowardMirrored);
    CHECK_EQ(middle->Degrees, -1.5f * Apart);
    CHECK(!tree->TurnMiddle(2, 165.0f).has_value());
    middle = tree->TurnMiddle(2, -165.0f);
    REQUIRE(middle.has_value());
    CHECK_EQ(middle->Step, TurnStep);
    CHECK_EQ(middle->Toward, 4);
    CHECK(middle->TowardMirrored);
    CHECK_EQ(middle->Degrees, 180.0f);
    // A fall has every fourth facing only; a gesture without frames, none.
    CHECK(!tree->TurnMiddle(14, 25.0f).has_value());
    CHECK(!tree->TurnMiddle(3, 25.0f).has_value());

    // HDTurns' parts (ShownRotation): the drawing nearest the way the part faces, where the original shows the one before
    // it; held until it is HoldPast past halfway to the next, so a walk wobbling a few degrees either side of a facing
    // keeps it. The legs' first, with and without turn middles.
    constexpr float HoldPast = 4.0f;
    const auto pointsAt = [&](float rotation, bool middles)
    {
        const std::optional<MCTurnMiddle> turn = middles ? tree->TurnMiddle(2, rotation) : std::nullopt;
        return turn.has_value() ? turn->Degrees : tree->DrawnFacing(2, 0, rotation)->Degrees;
    };

    for (const bool middles : {false, true})
    {
        MCTest::Scope scope(std::format("turn middles {}", middles));
        const float near40 = tree->ShownRotation(2, 0, 39.0f, std::nullopt, middles, HoldPast);
        CHECK_EQ(pointsAt(near40, middles), Apart);
        CHECK_EQ(tree->DrawnFacing(2, 0, 39.0f)->Degrees, 0.0f);
        CHECK_EQ(pointsAt(tree->ShownRotation(2, 0, -39.0f, std::nullopt, middles, HoldPast), middles), -Apart);

        for (const float wobble : {37.0f, 43.0f, 36.5f, 44.0f, 41.0f})
        {
            CHECK_EQ(tree->ShownRotation(2, 0, wobble, near40, middles, HoldPast), near40);
        }

        // Without middles halfway is 20 degrees (to 0), with them 30 (to the middle at 20).
        const float halfway = middles ? Apart * 0.75f : Apart / 2;
        CHECK_EQ(tree->ShownRotation(2, 0, halfway - HoldPast + 1.0f, near40, middles, HoldPast), near40);
        const float past = tree->ShownRotation(2, 0, halfway - HoldPast - 1.0f, near40, middles, HoldPast);
        CHECK_EQ(pointsAt(past, middles), middles ? Apart / 2 : 0.0f);
    }

    // Just short of straight back: straight back, a middle; the stored facing before it without middles. A fall's legs:
    // the original's.
    CHECK_EQ(pointsAt(tree->ShownRotation(2, 0, 178.0f, std::nullopt, true, HoldPast), true), 180.0f);
    CHECK_EQ(pointsAt(tree->ShownRotation(2, 0, 178.0f, std::nullopt, false, HoldPast), false), 4 * Apart);
    CHECK_EQ(tree->ShownRotation(14, 0, 100.0f, std::nullopt, true, HoldPast), 100.0f);

    // The torso, its 17 facings round (~21.2 degrees apart; mirrored), walking the canyon's Mad Cat's diagonal: its way
    // wobbles 41.6 to 47.3 degrees about the facing at 42.4, which the original showed the facing before (21.2) below
    // 42.4, turning the torso back a facing's width against its sway; nearest and held, it keeps 42.4.
    const float torsoStep = 360.0f / 17;
    CHECK_EQ(tree->DrawnFacing(2, 1, 41.6f)->Degrees, torsoStep);
    const float torso = tree->ShownRotation(2, 1, 46.9f, std::nullopt, false, HoldPast);
    CHECK_EQ(tree->DrawnFacing(2, 1, torso)->Degrees, 2 * torsoStep);

    for (const float way : {41.6f, 46.5f, 40.9f, 47.25f, 42.0f, 45.75f})
    {
        CHECK_EQ(tree->ShownRotation(2, 1, way, torso, false, HoldPast), torso);
    }

    // Turned on past halfway (53 degrees) by HoldPast, the next.
    const float on = tree->ShownRotation(2, 1, 2.5f * torsoStep + HoldPast + 1.0f, torso, false, HoldPast);
    CHECK_EQ(tree->DrawnFacing(2, 1, on)->Degrees, 3 * torsoStep);

    // Never held further off than the original could show one (a facing's width): on the mirrored side the legs' next
    // drawing after -120 is straight back's, 160, 80 degrees round; at -161 the held -120 is 41 off, past 40.
    const float backSide = tree->ShownRotation(2, 0, -125.0f, std::nullopt, false, HoldPast);
    CHECK_EQ(pointsAt(backSide, false), -3 * Apart);
    CHECK_EQ(tree->ShownRotation(2, 0, -159.0f, backSide, false, HoldPast), backSide);
    CHECK_EQ(pointsAt(tree->ShownRotation(2, 0, -161.0f, backSide, false, HoldPast), false), 4 * Apart);
    CHECK(MCStrideGesture(4));
    CHECK(!MCStrideGesture(2));

    // A gesture without frames has no shapes; the frame rate is made positive.
    CHECK(!tree->GesturePacket(3, 0, 0.0f).has_value());
    CHECK(!tree->DrawnFacing(3, 0, 0.0f).has_value());
    tree->SetGesture(14, 1, 10.0f, reverse, frameRate);
    CHECK_EQ(frameRate, 15.0f);

    // The shape is the mech's packet of that part PAK.
    const std::shared_ptr<MCShape> shape = tree->GetGesture(2, 0, 90.0f, reverse, frameRate, false);
    REQUIRE(shape != nullptr);
    CHECK_EQ(Tag(shape), 8000 + 2 * 9 + 2);
    CHECK(tree->GetGesture(2, 0, 90.0f, reverse, frameRate, false) == shape);
}

TEST_CASE("sprites: a mech's drawn facing eases toward its own the short way round, never lagging too far")
{
    constexpr float Step = 9.0f;
    constexpr float Lag = 90.0f;
    // Short of the step, it arrives; else it turns a step, across straight back if that is the short way.
    CHECK_EQ(MCEaseFacing(0.0f, 5.0f, Step, Lag), 5.0f);
    CHECK_EQ(MCEaseFacing(10.0f, 0.0f, Step, Lag), 1.0f);
    CHECK_EQ(MCEaseFacing(170.0f, -170.0f, Step, Lag), 179.0f);
    CHECK_EQ(MCEaseFacing(-175.0f, 175.0f, Step, Lag), 176.0f);
    // A turn too far to follow leaves it the lag behind.
    CHECK_EQ(MCEaseFacing(0.0f, 150.0f, Step, Lag), 60.0f);
    CHECK_EQ(MCEaseFacing(0.0f, -150.0f, Step, Lag), -60.0f);
}

/// <summary>
/// Port-only (HD art's walk in-betweens): legs part of the way through a frame show the step of the way to the next frame
/// they show: at 60 a second (the frame time summed as the game sums it) the 15-a-second art's frame, then its three
/// in-betweens; from a looping gesture's last frame toward its first; played backwards, from the frame before, the rest
/// of the way; none past the end of a gesture that gives way there.
/// </summary>
TEST_CASE("sprites: legs part of the way to their next frame show that step's in-between of the way")
{
    constexpr int32_t Frames = 23;
    constexpr float ArtRate = 15.0f;
    constexpr float FrameSeconds60 = 1.0f / 60.0f;
    float seconds = 0.0f;

    for (int32_t step = 0; step < LegsInBetweenSteps; ++step)
    {
        const std::optional<MCLegsStep> shown = MCLegsStepOf(5, Frames, Frames, seconds * ArtRate, false, true);
        MCTest::Scope scope(std::format("step {}", step));

        if (step == 0)
        {
            CHECK(!shown.has_value());
        }
        else
        {
            CHECK((shown == MCLegsStep{5, 6, step}));
            CHECK((MCLegsStepOf(5, Frames, Frames, seconds * ArtRate, true, true) ==
                   MCLegsStep{4, 5, LegsInBetweenSteps - step}));
        }

        seconds += FrameSeconds60;
    }

    constexpr float Quarter = 0.25f;
    CHECK((MCLegsStepOf(Frames - 1, Frames, Frames, Quarter, false, true) == MCLegsStep{Frames - 1, 0, 1}));
    CHECK(!MCLegsStepOf(Frames - 1, Frames, Frames, Quarter, false, false).has_value());
    CHECK((MCLegsStepOf(0, Frames, Frames, Quarter, true, true) == MCLegsStep{Frames - 1, 0, LegsInBetweenSteps - 1}));
    CHECK(!MCLegsStepOf(0, Frames, Frames, Quarter, true, false).has_value());
    // A share past the frame's end (frames stepped late) keeps to its last step; a lone frame has nowhere to go.
    CHECK((MCLegsStepOf(5, Frames, Frames, 1.5f, false, true) == MCLegsStep{5, 6, LegsInBetweenSteps - 1}));
    CHECK(!MCLegsStepOf(0, 1, 1, Quarter, false, true).has_value());
    CHECK(!MCLegsStepOf(Frames, Frames, Frames, Quarter, false, true).has_value());
}

/// <summary>
/// Port-only (HD art's walk in-betweens): art drawing fewer frames than its gesture plays (Thor's limp plays 22, its art
/// draws 21; Hollander's gesture 10 plays 17 over 10) steps only between the frames it draws, a frame past its last
/// showing its last: none while it holds its last, from its last toward the first as the loop comes round, never toward
/// a frame past it (read from beyond the shape table, release 4's crash).
/// </summary>
TEST_CASE("sprites: legs whose art draws fewer frames than they play step only between the frames drawn")
{
    constexpr float Quarter = 0.25f;
    constexpr int32_t Limp = 22;
    constexpr int32_t LimpDrawn = 21;
    // Held at the art's last frame (20) while 20 and 21 play; from it toward the first as 21 plays toward 0.
    CHECK(!MCLegsStepOf(LimpDrawn - 1, Limp, LimpDrawn, Quarter, false, true).has_value());
    CHECK((MCLegsStepOf(Limp - 1, Limp, LimpDrawn, Quarter, false, true) == MCLegsStep{LimpDrawn - 1, 0, 1}));
    CHECK((MCLegsStepOf(5, Limp, LimpDrawn, Quarter, false, true) == MCLegsStep{5, 6, 1}));
    // Backwards: 0 from 21, shown as 20; none from 21 to 20, both shown as 20.
    CHECK((MCLegsStepOf(0, Limp, LimpDrawn, Quarter, true, true) ==
           MCLegsStep{LimpDrawn - 1, 0, LegsInBetweenSteps - 1}));
    CHECK(!MCLegsStepOf(Limp - 1, Limp, LimpDrawn, Quarter, true, true).has_value());

    constexpr int32_t Played = 17;
    constexpr int32_t Drawn = 10;

    for (int32_t frame = 0; frame < Played; ++frame)
    {
        MCTest::Scope scope(std::format("frame {}", frame));

        for (const bool backwards : {false, true})
        {
            const std::optional<MCLegsStep> step = MCLegsStepOf(frame, Played, Drawn, Quarter, backwards, false);

            if (step.has_value())
            {
                CHECK(step->From < Drawn);
                CHECK(step->To < Drawn);
                CHECK(step->From != step->To);
            }
            else
            {
                // Only at the ends of the frames drawn, or past them, is there none.
                CHECK((frame >= Drawn - 1 || (backwards && frame == 0)));
            }
        }
    }

    CHECK(!MCLegsStepOf(0, Limp, 0, Quarter, false, true).has_value());
}

/// <summary>
/// Port-only (HD art's walk in-betweens): art drawing more frames than its gesture plays (legs90/10's walk draws 28, the
/// Mad Cat plays 27 of them, the Vulture all 28) steps round its loop from the last frame played to the first as its
/// wrap, whose in-between the pack keeps apart from the art's next frame's (<c>26_wrap_1</c>, not <c>26_1</c>, which is
/// 26 toward 27), either way round; every other step, and the whole art's loop, as before.
/// </summary>
TEST_CASE("sprites: legs whose art draws more frames than they play step round their loop as its wrap")
{
    constexpr float Quarter = 0.25f;
    constexpr int32_t Drawn = 28;
    constexpr int32_t MadCat = 27;
    CHECK((MCLegsStepOf(MadCat - 1, MadCat, Drawn, Quarter, false, true) == MCLegsStep{MadCat - 1, 0, 1, true}));
    CHECK((MCLegsStepOf(0, MadCat, Drawn, Quarter, true, true) ==
           MCLegsStep{MadCat - 1, 0, LegsInBetweenSteps - 1, true}));
    CHECK((MCLegsStepOf(MadCat - 2, MadCat, Drawn, Quarter, false, true) == MCLegsStep{MadCat - 2, MadCat - 1, 1}));
    CHECK((MCLegsStepOf(Drawn - 1, Drawn, Drawn, Quarter, false, true) == MCLegsStep{Drawn - 1, 0, 1}));
    CHECK((MCLegsStepOf(MadCat - 1, Drawn, Drawn, Quarter, false, true) == MCLegsStep{MadCat - 1, Drawn - 1, 1}));
    CHECK(!MCLegsStepOf(MadCat - 1, MadCat, Drawn, Quarter, false, false).has_value());

    // The name it asks the pack for: the step's own, or its wrap's (a turn middle's in-between's too).
    const MCLegsStep wrap{MadCat - 1, 0, 2, true};
    CHECK_EQ(wrap.Named(wrap.Step), WrapBetweenStep(2));
    CHECK_EQ(wrap.Named(TurnBetweenStep(TurnStep, 2)), WrapBetweenStep(TurnBetweenStep(TurnStep, 2)));
    CHECK_EQ((MCLegsStep{3, 4, 2}.Named(2)), 2);
}

TEST_CASE("sprites: a mech's transitions come from its own table when it has one")
{
    SpriteFiles files({}, {}, {Fit(MechFit(true))});
    auto withTable = std::static_pointer_cast<MCSpriteTree>(AppearanceTypeList().GetAppearance(0x01000000));
    REQUIRE(withTable != nullptr);
    REQUIRE(withTable->TransitionArray.has_value());
    CHECK_EQ(withTable->Transition(1), 8);
    CHECK_EQ(withTable->Transition(3), 0);

    // The default table: from standing (state 1) to walking (goal 2), stand then walk.
    MCSpriteTree plain;
    const int32_t row = (2 + 1 * 9) * 10;
    CHECK_EQ(plain.Transition(row), 3);
    CHECK_EQ(plain.Transition(row + 1), 4);
    CHECK_EQ(plain.Transition(row + 2), -1);
}

TEST_CASE("sprites: a stride fitted to a stop plays its frames over the room left, its rate nearest 1 within bounds")
{
    constexpr int32_t StrideFrames = 30;
    constexpr float MetresPerFrame = 0.5f;
    constexpr float Close = 0.0001f;

    // 10 frames left of the stride over 5 m: as drawn, the stop starts at the stride's end.
    std::optional<MCStridePlan> plan = MCPlanStride(10.0f, StrideFrames, MetresPerFrame, 5.0f);
    REQUIRE(plan.has_value());
    CHECK(std::fabs(plan->Rate - 1.0f) < Close);
    CHECK_EQ(plan->Strides, 0);

    // Over 20 m: a whole stride more first.
    plan = MCPlanStride(10.0f, StrideFrames, MetresPerFrame, 20.0f);
    REQUIRE(plan.has_value());
    CHECK(std::fabs(plan->Rate - 1.0f) < Close);
    CHECK_EQ(plan->Strides, 1);

    // Over 4.5 m: the stride played a ninth faster (its feet slide a little).
    plan = MCPlanStride(10.0f, StrideFrames, MetresPerFrame, 4.5f);
    REQUIRE(plan.has_value());
    CHECK(std::fabs(plan->Rate - 10.0f / 9.0f) < Close);
    CHECK_EQ(plan->Strides, 0);

    // Over 2 m the stride would play 2.5 times as fast, over 11.5 m too slow or, a stride more, too fast: no fit.
    CHECK(!MCPlanStride(10.0f, StrideFrames, MetresPerFrame, 2.0f).has_value());
    CHECK(!MCPlanStride(10.0f, StrideFrames, MetresPerFrame, 11.5f).has_value());
    CHECK(!MCPlanStride(10.0f, StrideFrames, MetresPerFrame, 0.0f).has_value());
}

TEST_CASE("sprites: braking, the expansion's stops slow down (OB-186), and a stop's metres follow its eased speed")
{
    // The Turkina's walk, walk to stand and run to walk, which keep their start speed to the end.
    MCSpriteTree tree;
    constexpr int32_t Gestures = 9;
    tree.NumGestures = Gestures;
    tree.Gestures.resize(Gestures);
    tree.Gestures[MCStopGesture::Walk] = {
        .NumFrames = 30, .FrameRate = 15.0f, .StartVelocity = 7.5f, .EndVelocity = 7.5f};
    tree.Gestures[MCStopGesture::WalkToStand] = {
        .NumFrames = 14, .FrameRate = 15.0f, .StartVelocity = 7.5f, .EndVelocity = 7.5f};
    tree.Gestures[MCStopGesture::RunToWalk] = {
        .NumFrames = 6, .FrameRate = 15.0f, .StartVelocity = 15.0f, .EndVelocity = 15.0f};
    constexpr float Close = 0.0001f;

    const auto velocities = [&](int32_t gesture, bool braking)
    {
        const MCGestureVelocities v = MCStopVelocities(tree, gesture, braking);
        return std::pair(v.Start, v.End);
    };

    CHECK(velocities(MCStopGesture::WalkToStand, false) == std::pair(7.5f, 7.5f));
    CHECK(velocities(MCStopGesture::WalkToStand, true) == std::pair(7.5f, 0.0f));
    CHECK(velocities(MCStopGesture::RunToWalk, true) == std::pair(15.0f, 7.5f));
    CHECK(velocities(MCStopGesture::Walk, true) == std::pair(7.5f, 7.5f));

    // Half way through the walk to stand, half the speed; braking it covers 0.5 m a frame less a fourteenth each frame.
    CHECK(std::fabs(MCFrameSpeed({7.5f, 0.0f}, 14, 7) - 3.75f) < Close);
    CHECK(std::fabs(MCGestureMetres(tree, MCStopGesture::WalkToStand, 0.0f, true) - 3.75f) < Close);
    CHECK(std::fabs(MCGestureMetres(tree, MCStopGesture::WalkToStand, 0.0f, false) - 7.0f) < Close);
    CHECK(std::fabs(MCGestureMetres(tree, MCStopGesture::Walk, 10.5f, true) - 9.75f) < Close);

    // Without the art drawn (no part shapes here), braking keeps the tree's own transitions: a walk stands at once.
    const int32_t walkToStand = MCStopTransition(tree, MCStopState::Stand, MCStopState::Walk, 0, true);
    CHECK_EQ(walkToStand, tree.Transition((MCStopState::Stand + MCStopState::Walk * 9) * 10));
    CHECK_EQ(walkToStand, MCStopGesture::Stand);
}

TEST_CASE("sprites: a jump leaves the ground at the bottom of its crouch and lands at the top of its climb")
{
    // Down for two frames, up for three, then down again.
    const std::array<float, 8> heights = {0.0f, -1.0f, -2.0f, -1.0f, 1.0f, 2.0f, 1.5f, 0.0f};
    const MCJumpFrames frames = MCFindJumpFrames(heights);
    CHECK_EQ(frames.LiftOff, 3);
    CHECK_EQ(frames.TouchDown, 6);

    // No crouch: it never leaves the ground.
    const std::array<float, 3> flat = {0.0f, 1.0f, 2.0f};
    CHECK_EQ(MCFindJumpFrames(flat).LiftOff, 0);
    CHECK_EQ(MCFindJumpFrames(flat).TouchDown, 0);
}

/// The .jmp file holds each jet's frames in a row the file's frames long, and the jump gesture's extra last frame
/// (OB-175) keeps the jets where the file's last frame put them.
TEST_CASE("sprites: a jump jet's offset comes from its own row of the jump file, held past the file's last frame")
{
    MCBattleMechType type;
    // Two jets of three frames: x is 10 * jet + frame, y and z mark the jet.
    type.JumpData = {0.0f,  1.0f, 2.0f, 1.0f,  1.0f, 2.0f, 2.0f,  1.0f, 2.0f,
                     10.0f, 3.0f, 4.0f, 11.0f, 3.0f, 4.0f, 12.0f, 3.0f, 4.0f};

    CHECK_EQ(type.JumpJetOffset(0, 0).X, 0.0f);
    CHECK_EQ(type.JumpJetOffset(0, 2).X, 2.0f);
    CHECK_EQ(type.JumpJetOffset(1, 0).X, 10.0f);
    CHECK_EQ(type.JumpJetOffset(1, 1).Y, 3.0f);
    CHECK_EQ(type.JumpJetOffset(1, 2).Z, 4.0f);

    // The gesture's frame past the file holds the last one, for either jet.
    CHECK_EQ(type.JumpJetOffset(0, 3).X, 2.0f);
    CHECK_EQ(type.JumpJetOffset(1, 3).X, 12.0f);

    // No file: no offset.
    MCBattleMechType empty;
    CHECK_EQ(empty.JumpJetOffset(1, 5).X, 0.0f);
}

TEST_CASE("sprites: the shadow facing is one of 32, wrapped and clamped")
{
    CHECK_EQ(CalcRotation(0.0f, 0x20), 0);
    CHECK_EQ(CalcRotation(90.0f, 0x20), 8);
    // -90 is 270: 33 * 270 / 360 = 24.75.
    CHECK_EQ(CalcRotation(-90.0f, 0x20), 24);
    CHECK_EQ(CalcRotation(359.0f, 0x20), 31);
}

namespace
{
    /// <summary>What one mech part drew: its shape (numbered in the order first seen), frame and mirroring.</summary>
    struct DrawnPart
    {
        int32_t Shape = -1;
        int32_t Frame = 0;
        int32_t Reverse = 0;

        bool operator==(const DrawnPart&) const = default;
    };

    /// <summary>Numbers each shape the first time it is seen, so a log can tell shapes apart.</summary>
    struct ShapeNumbers
    {
        int32_t Number(const std::weak_ptr<MCShape>& shape)
        {
            const std::shared_ptr<MCShape> pinned = shape.lock();

            if (pinned == nullptr)
            {
                return -1;
            }

            const auto found = std::ranges::find(_Seen, pinned.get(),
                                                 [](const std::weak_ptr<MCShape>& seen) { return seen.lock().get(); });

            if (found != _Seen.end())
            {
                return static_cast<int32_t>(found - _Seen.begin());
            }

            _Seen.push_back(pinned);
            return static_cast<int32_t>(_Seen.size()) - 1;
        }

        std::vector<std::weak_ptr<MCShape>> _Seen;
    };
}

/// <summary>
/// Diagnostic for a report of a mech drawing one arm (or an arm on the wrong side) while it faces down the screen. The
/// mech of mission 1 is given the tree of --mech &lt;name&gt; (default "madcat"), turned through every facing standing
/// and walking, and each frame's arms are logged; two arms drawing the same shape, frame and mirroring draw one arm.
/// </summary>
TEST_CASE_ISOLATED("game: a mech draws both arms at every facing, standing and walking")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    // --gpudraw off|on|mirror: who draws the frame surfaces (the shots are the CPU's picture, so "on" leaves out what
    // only the GPU drew).
    if (const std::optional<std::string_view> drawing = MCTest::Option("gpudraw"); drawing.has_value())
    {
        const std::optional<MCGpuDrawing> kind = MCGpuDrawingFromName(*drawing);
        REQUIRE(kind.has_value());
        MCRenderer::RequestGpuDrawing(*kind);
    }

    REQUIRE(MCTestGame::StartMission(1));

    // --window <width>x<height>: the (hidden) window's size, which the mission's screen follows.
    if (const std::optional<std::string_view> window = MCTest::Option("window"); window.has_value())
    {
        int32_t width = 0;
        int32_t height = 0;
        const size_t x = window->find('x');
        REQUIRE(x != std::string_view::npos);
        std::from_chars(window->data(), window->data() + x, width);
        std::from_chars(window->data() + x + 1, window->data() + window->size(), height);
        REQUIRE(SDL_SetWindowSize(&MCInput::Display()->Window(), width, height));
        SDL_SyncWindow(&MCInput::Display()->Window());

        for (int32_t frame = 0; frame < 4; ++frame)
        {
            MCTestGame::RunFrame(1.0f / 15.0f);
        }
    }

    std::cout << std::format("  renderer {}, gpu drawing {}, screen {}x{}\n", MCInput::Display()->RendererName(),
                             static_cast<int32_t>(MCRenderer::GpuDrawing()), MCInput::Display()->Screen().XMax + 1,
                             MCInput::Display()->Screen().YMax + 1);
    // One of the player's mechs, which takes move orders.
    const std::shared_ptr<MCMover> mover = GetMoverFromPartId(0x200);
    REQUIRE(mover != nullptr);
    REQUIRE(mover->ObjectClass == MCObjectClass::BattleMech);
    const auto mech = std::static_pointer_cast<MCBattleMech>(mover);
    const auto actor = std::static_pointer_cast<MCMechActor>(mech->Appearance);
    REQUIRE(actor != nullptr);

    const std::string treeName(MCTest::Option("mech").value_or("madcat"));
    const std::shared_ptr<MCSpriteTree> tree = MCTestGame::FindMechTree(treeName);
    REQUIRE(tree != nullptr);
    tree->PreloadGestures();
    REQUIRE_EQ(actor->Init(tree, mech), 0);
    Eye()->ChangeTarget(mech, true);

    ShapeNumbers numbers;
    int32_t oneArm = 0;

    // Runs a frame and logs (and checks) what each part drew.
    const auto step = [&](std::string_view what, float aim, std::optional<std::string> shotName)
    {
        MCTestGame::RunFrame(1.0f / 15.0f);
        MCMechParts<DrawnPart> drawn;

        for (int32_t part = 0; part < MechPartCount; ++part)
        {
            drawn[part] = {numbers.Number(actor->PartShape[part]), actor->CurrentFrame[part],
                           actor->ShownReverse[part]};
        }

        const DrawnPart& right = drawn[MCMechPart::RightArm];
        const DrawnPart& left = drawn[MCMechPart::LeftArm];
        const bool same = right.Shape >= 0 && right == left;
        const bool missing = (right.Shape < 0 && !actor->RightArmGone) || (left.Shape < 0 && !actor->LeftArmGone);

        if (same || missing)
        {
            oneArm++;
        }

        std::cout << std::format(
            "  {:8} {:7.2f} actor {:8.3f} torso {:6.2f} g{:2} | legs s{:3} f{:2} r{} | torso s{:3} f{:2} r{} | "
            "rarm s{:3} f{:2} r{} | larm s{:3} f{:2} r{} | order {}{}{}{}{}\n",
            what, aim, MCActorFacing(*mech), mech->TorsoRotation, actor->CurrentGesture, drawn[MCMechPart::Legs].Shape,
            drawn[MCMechPart::Legs].Frame, drawn[MCMechPart::Legs].Reverse, drawn[MCMechPart::Torso].Shape,
            drawn[MCMechPart::Torso].Frame, drawn[MCMechPart::Torso].Reverse, right.Shape, right.Frame, right.Reverse,
            left.Shape, left.Frame, left.Reverse, static_cast<int32_t>(actor->PartOrder[0]),
            static_cast<int32_t>(actor->PartOrder[1]), static_cast<int32_t>(actor->PartOrder[2]),
            static_cast<int32_t>(actor->PartOrder[3]),
            same ? "  <-- one arm (both the same)" : (missing ? "  <-- an arm has no shape" : ""));

        if (shotName.has_value())
        {
            MCScreenInput::SaveShot(*shotName, MCScreenInput::ScreenHash());
            MCScreenInput::SaveShownShot(*shotName + "_shown");
        }
    };

    // Standing, turned through every facing (0 faces the camera, 180 away from it).
    for (int32_t tenths = -1800; tenths < 1800; tenths += 25)
    {
        const float facing = static_cast<float>(tenths) / 10.0f;
        MCTest::Scope scope(std::format("standing at {}", facing));

        for (int32_t frame = 0; frame < 2; ++frame)
        {
            MCTestGame::FaceMech(*mech, facing);
            step("standing", facing, std::nullopt);
        }
    }

    // --arm-gone right|left: the walks are made with that arm blown off (as BattleMech::update marks it).
    if (const std::optional<std::string_view> gone = MCTest::Option("arm-gone"); gone.has_value())
    {
        actor->RightArmGone = *gone == "right";
        actor->LeftArmGone = *gone == "left";
    }

    // Walking, ordered 500 units each way.
    const std::shared_ptr<MCMechWarrior> pilot = mech->GetPilot();
    REQUIRE(pilot != nullptr);

    for (const float direction : {0.0f, 180.0f, 90.0f, -90.0f, 45.0f, -45.0f, 5.0f, -5.0f})
    {
        MCTest::Scope scope(std::format("walking toward {}", direction));
        const MCVector3D start = mech->GetPosition();
        const double radians = static_cast<double>(direction) * std::numbers::pi / 180.0;
        const MCVector3D goal(start.X + static_cast<float>(500.0 * std::cos(radians)),
                              start.Y + static_cast<float>(500.0 * std::sin(radians)), start.Z);
        pilot->OrderMoveToPoint(0, 1, MCOrderOrigin::Player, goal, -1, 0);

        for (int32_t frame = 0; frame < 90; ++frame)
        {
            // Shots while it faces within 10 degrees of the camera, where the arms swap sprites.
            std::optional<std::string> shotName;

            if (std::abs(MCActorFacing(*mech)) < 10.0)
            {
                shotName = std::format("walk_{:+04.0f}_{:02}_facing_{:+06.2f}", direction, frame, MCActorFacing(*mech));
            }

            step("walking", direction, shotName);
        }
    }

    std::cout << std::format("  {} frames drew one arm\n", oneArm);
    CHECK_EQ(oneArm, 0);
}

TEST_CASE("sprites: the left arm is the far one at a facing to the mech's left, taken round past half a turn (OB-284)")
{
    CHECK(MCLeftArmDrawnFar(-90.0f));
    CHECK(!MCLeftArmDrawnFar(90.0f));
    CHECK(!MCLeftArmDrawnFar(0.0f));
    // Past half a turn: the other side's art, and its side's order.
    CHECK(!MCLeftArmDrawnFar(-231.0f));
    CHECK(MCLeftArmDrawnFar(219.75f));
    CHECK(MCLeftArmDrawnFar(-180.0f));
    CHECK(!MCLeftArmDrawnFar(180.0f));
}

/// <summary>
/// OB-284: a Mad Cat facing the camera with its torso and arms turned to one side draws its near arm in front of its
/// torso and its far arm behind (the fork's issue 6: the far arm's gun was drawn over the near missile pod).
/// </summary>
TEST_CASE_ISOLATED("game: a mech turned past facing the camera draws its near arm in front of its torso (OB-284)")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    REQUIRE(MCTestGame::StartMission(1));
    const std::shared_ptr<MCMover> mover = GetMoverFromPartId(0x200);
    REQUIRE(mover != nullptr);
    const auto mech = std::static_pointer_cast<MCBattleMech>(mover);
    const auto actor = std::static_pointer_cast<MCMechActor>(mech->Appearance);
    REQUIRE(actor != nullptr);
    const std::shared_ptr<MCSpriteTree> tree = MCTestGame::FindMechTree("madcat");
    REQUIRE(tree != nullptr);
    tree->PreloadGestures();
    REQUIRE_EQ(actor->Init(tree, mech), 0);

    // The mech's facing, its torso's twist (the Mad Cat's most, which the game turns back toward the middle) and its
    // arms' turn, the arm drawn first, and whether the turns carry the arms' facing past half a turn.
    struct Pose
    {
        float Facing;
        float Twist;
        float Arms;
        MCMechPart Far;
        bool PastHalfTurn;
    };

    constexpr float MostTwist = 21.0f;
    constexpr float ArmTurn = 30.0f;
    constexpr float NearlyHalfTurn = 168.75f;
    constexpr int32_t FramesHeld = 3;

    for (const Pose& pose :
         {Pose{-180.0f, -MostTwist, -ArmTurn, MCMechPart::RightArm, true},
          Pose{NearlyHalfTurn, MostTwist, ArmTurn, MCMechPart::LeftArm, true},
          Pose{-90.0f, 0.0f, 0.0f, MCMechPart::LeftArm, false}, Pose{90.0f, 0.0f, 0.0f, MCMechPart::RightArm, false}})
    {
        MCTest::Scope scope(std::format("facing {}, torso {}, arms {}", pose.Facing, pose.Twist, pose.Arms));

        for (int32_t frame = 0; frame < FramesHeld; ++frame)
        {
            MCTestGame::FaceMech(*mech, pose.Facing);
            mech->TorsoRotation = pose.Twist;
            mech->LeftArmRotation = pose.Arms;
            mech->RightArmRotation = pose.Arms;
            actor->InCombatMode = true;
            MCTestGame::RunFrame(1.0f / 15.0f);
        }

        constexpr float HalfTurn = 180.0f;
        const float armFacing = static_cast<float>(MCActorFacing(*mech)) + mech->TorsoRotation + mech->RightArmRotation;
        CHECK_EQ(std::fabs(armFacing) > HalfTurn, pose.PastHalfTurn);
        CHECK_EQ(actor->PartOrder[1], pose.Far);
        CHECK_EQ(actor->PartOrder[2], MCMechPart::Torso);
    }
}

/// <summary>
/// OB-330: a Mad Cat rolling over draws the arm that is up over its torso and the one under it behind, at every facing;
/// the parts are stepped in the original's order.
/// </summary>
TEST_CASE_ISOLATED("game: a mech rolling over draws the arm under it behind its torso (OB-330)")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    constexpr int32_t MadCatType = 52;
    REQUIRE(MCTestGame::StartMission(1));
    const std::shared_ptr<MCMover> mover = GetMoverFromPartId(0x200);
    REQUIRE(mover != nullptr);
    const auto mech = std::static_pointer_cast<MCBattleMech>(mover);
    const auto actor = std::static_pointer_cast<MCMechActor>(mech->Appearance);
    REQUIRE(actor != nullptr);
    const std::shared_ptr<MCSpriteTree> tree = MCTestGame::FindMechTree("madcat");
    REQUIRE(tree != nullptr);
    tree->PreloadGestures();
    // Of the Mad Cat's type too, whose hot spots say how it lies.
    mech->ObjType = ObjectTypeManager().Load(MadCatType, 0);
    REQUIRE(mech->ObjType != nullptr);
    REQUIRE_EQ(actor->Init(tree, mech), 0);

    constexpr int32_t RollOver = 21;
    constexpr int32_t Walking = 4;
    constexpr float FacingStep = 45.0f;
    constexpr float Inside = 1.0f;
    const auto frames = static_cast<int32_t>(tree->Gestures[RollOver].NumFrames);
    const auto last = [&](float facing) { return actor->PartsDrawn(*mech, facing).back(); };
    constexpr int32_t ArmPart = 2;
    int32_t mirrored = 0;

    for (int32_t step = 0; step <= 4; ++step)
    {
        // Just past each stored facing, on either side: the mirrored one draws the other arm on top.
        const float facing = static_cast<float>(step) * FacingStep + (step == 4 ? -Inside : Inside);
        std::string shown;

        for (int32_t frame = 0; frame < frames; ++frame)
        {
            actor->CurrentGesture = RollOver;
            actor->CurrentFrame[MCMechPart::Torso] = frame;
            const std::optional<MCVector3D> left =
                mech->TypeAs<MCBattleMechType>().LeftSide(MCMechActor::GetHotSpotIndex(RollOver), frame);
            REQUIRE(left.has_value());
            shown += last(facing) == MCMechPart::LeftArm ? 'L' : 'R';
            CHECK_EQ(actor->PartsBackToFront(facing).back(), MCMechPart::RightArm);

            const std::optional<MCDrawnFacing> here = tree->DrawnFacing(RollOver, ArmPart, facing);
            const std::optional<MCDrawnFacing> there = tree->DrawnFacing(RollOver, ArmPart, -facing);
            REQUIRE(here.has_value() && there.has_value());

            if (here->Mirrored != there->Mirrored && std::fabs(here->Degrees + there->Degrees) < Inside)
            {
                // But where neither arm is clearly the nearer: both sides then have the original's order.
                const float shownAt = std::round(here->Degrees / FacingStep) * FacingStep;
                const bool clear = MCLeftArmFar(*left, {shownAt, here->Mirrored}).has_value();
                mirrored += clear ? 1 : 0;
                CHECK_EQ(last(facing) != last(-facing), clear);
            }
        }

        std::cout << std::format("  facing {:+.0f}: {}\n", facing, shown);
    }

    CHECK(mirrored > 0);

    // Side on, the LeftArm part (named from the front) is up as it starts to roll and RightArm once it is over; from the
    // other side, mirrored, the other arm's art is.
    constexpr float SideOn = 91.0f;
    constexpr int32_t OnItsSide = 6;
    const int32_t rolledOver = frames - 2;
    const auto lastAt = [&](float facing, int32_t frame)
    {
        actor->CurrentFrame[MCMechPart::Torso] = frame;
        return last(facing);
    };

    CHECK_EQ(lastAt(SideOn, OnItsSide), MCMechPart::LeftArm);
    CHECK_EQ(lastAt(SideOn, rolledOver), MCMechPart::RightArm);
    CHECK_EQ(lastAt(-SideOn, OnItsSide), MCMechPart::RightArm);
    CHECK_EQ(lastAt(-SideOn, rolledOver), MCMechPart::LeftArm);

    // On screen: rolling over and falling, the parts are drawn in that order, and still stepped in the original's.
    constexpr float FrameSeconds = 1.0f / 15.0f;
    Eye()->ChangeTarget(mech, true);

    for (const int32_t gesture : {15, 17, 19, RollOver})
    {
        int32_t changed = 0;

        for (const float turned : {-135.0f, -45.0f, 45.0f, 135.0f})
        {
            MCTest::Scope scope(std::format("gesture {} facing {}", gesture, turned));
            MCTestGame::FaceMech(*mech, turned);
            mech->TorsoRotation = 0.0f;
            mech->LeftArmRotation = 0.0f;
            mech->RightArmRotation = 0.0f;
            actor->CurrentGesture = gesture;
            MCTestGame::RunFrame(FrameSeconds);
            const float arm = actor->ArmRotations(*mech, actor->TorsoFacing(*mech)).second;
            CHECK(actor->PartOrder == actor->PartsBackToFront(arm));
            actor->CurrentGesture = gesture;

            for (int32_t frame = 0; frame < static_cast<int32_t>(tree->Gestures[gesture].NumFrames); ++frame)
            {
                for (int32_t part = 0; part < MechPartCount; ++part)
                {
                    actor->CurrentFrame[part] = frame;
                }

                const auto stepped = actor->PartOrder;
                const size_t drawnFrom = ElementList().MadeCount();
                actor->Render(0);
                std::vector<MCMechPart> drawn;
                ForEachPartElement(*actor, drawnFrom, [&](int32_t part, const MCVfxElement&)
                                   { drawn.push_back(static_cast<MCMechPart>(part)); });
                const std::array<MCMechPart, MechPartCount> order = actor->PartsDrawn(*mech, arm);
                CHECK(std::ranges::equal(drawn, order));
                CHECK(actor->PartOrder == stepped);
                changed += order != actor->PartsBackToFront(arm) ? 1 : 0;
            }
        }

        CHECK(changed > 0);
    }

    // Up, the order is the original's.
    actor->CurrentGesture = Walking;

    for (const float facing : {-90.0f, 90.0f, 0.0f})
    {
        CHECK_EQ(last(facing), actor->PartsBackToFront(facing).back());
    }
}

TEST_CASE("sprites: the arm nearer the camera is the one on the side that is up, or toward it (OB-330)")
{
    constexpr MCVector3D Up(0.0f, 0.0f, 1.0f);
    constexpr MCVector3D Down(0.0f, 0.0f, -1.0f);
    constexpr MCVector3D Level(1.0f, 0.0f, 0.0f);
    CHECK(MCLeftArmFar(Up, {0.0f, false}) == false);
    CHECK(MCLeftArmFar(Down, {0.0f, false}) == true);
    // Mirrored, the art is the other side's.
    CHECK(MCLeftArmFar(Up, {-90.0f, true}) == true);
    CHECK(MCLeftArmFar(Down, {-90.0f, true}) == false);
    // Level and square to the camera, neither is.
    CHECK(MCLeftArmFar(Level, {90.0f, false}) == false);
    CHECK(!MCLeftArmFar(Level, {0.0f, false}).has_value());
}

namespace
{
    /// <summary>Points <c>SpritePath</c> at <paramref name="path"/> for its lifetime.</summary>
    struct SpritePathScope
    {
        explicit SpritePathScope(std::string_view path) : _Saved(SpritePath) { SpritePath = path; }

        ~SpritePathScope() { SpritePath = _Saved; }

        std::string _Saved;
    };
}

TEST_CASE("game: every mech sprite tree in the retail sprite PAK loads and finds its standing shapes")
{
    std::unique_ptr<MCMemoryFileSource> data =
        MCRetailData::Load({"data\\sprites\\sprites.pak", "data\\sprites\\shapes.pak", "data\\sprites\\shapes90.pak",
                            "data\\sprites\\legs.pak", "data\\sprites\\torsos.pak", "data\\sprites\\rarms.pak",
                            "data\\sprites\\larms.pak", "data\\sprites\\shadow.pak"});

    if (data == nullptr)
    {
        return;
    }

    // The sprite files are loose on disk in the install, where their packets open as PAKs: write them out.
    std::vector<std::pair<std::string, std::vector<uint8_t>>> images;

    for (const std::string_view name : {"sprites", "shapes", "shapes90", "legs", "torsos", "rarms", "larms", "shadow"})
    {
        const std::string gamePath = std::format("data\\sprites\\{}.pak", name);
        const std::optional<std::span<const uint8_t>> image = data->FindImage(gamePath);
        REQUIRE(image.has_value());
        images.emplace_back(gamePath, std::vector<uint8_t>(image->begin(), image->end()));
    }

    MCTestContextScope scope;
    scope.Context().SetFiles(std::move(data));

    for (const auto& [gamePath, bytes] : images)
    {
        MCFile file;
        REQUIRE_EQ(file.Create(gamePath), NO_ERR);
        file.Write(bytes);
    }

    const SpritePathScope spritePath("data\\sprites\\");
    std::expected<std::unique_ptr<MCSpriteManager>, std::string> manager = MCSpriteManager::Create("shapes", false);
    std::expected<std::unique_ptr<MCAppearanceTypeList>, std::string> list = MCAppearanceTypeList::Create("sprites");
    REQUIRE(manager.has_value());
    REQUIRE(list.has_value());

    scope.Context().SetSpriteManager(std::move(*manager));
    scope.Context().SetAppearanceTypeList(std::move(*list));
    MCPacketFile pak;
    REQUIRE_EQ(pak.Open("data\\sprites\\sprites.pak"), NO_ERR);
    int32_t trees = 0;

    for (int32_t packet = 0; packet < pak.GetNumPackets(); ++packet)
    {
        // A tree is the packet whose FIT has a "Parts" block.
        MCFitIniFile fit;

        if (pak.SeekPacket(packet) != 0 || pak.GetPacketSize() == 0 ||
            fit.Open(pak, static_cast<uint32_t>(pak.GetPacketSize())) != 0 || fit.SeekBlock("Parts") != 0)
        {
            continue;
        }

        MCTest::Scope entry(std::format("packet {}", packet));
        auto tree = std::static_pointer_cast<MCSpriteTree>(AppearanceTypeList().GetAppearance(0x01000000u | packet));
        REQUIRE(tree != nullptr);
        CHECK(!tree->Gestures.empty());

        for (int32_t part = 0; part < MechPartCount; ++part)
        {
            for (float facing = -180.0f; facing < 180.0f; facing += 22.5f)
            {
                int32_t reverse = 0;
                float frameRate = 0.0f;
                CHECK(tree->GetGesture(2, part, facing, reverse, frameRate, true) != nullptr);
            }
        }

        trees++;
    }

    std::cout << std::format("  {} mech trees\n", trees);
    CHECK(trees > 0);
}

namespace
{
    /// <summary>A frame of a mech's move to a halt: its gesture, legs frame, speed, where it is and each part's frame.</summary>
    struct StopFrame
    {
        int32_t Gesture = 0;
        int32_t Frame = 0;
        float Speed = 0.0f;
        float StrideRate = 1.0f;
        MCVector3D Position;
        MCMechParts<int32_t> Parts{};

        /// <summary>Whether the torso and arms show the legs' frame.</summary>
        bool InStep() const
        {
            return std::ranges::all_of(Parts, [this](int32_t part) { return part == Frame; });
        }
    };

    /// <summary>
    /// Moves mission 1's player mech, drawn and moving as <paramref name="treeName"/>, <paramref name="metres"/> along
    /// <paramref name="way"/> degrees (running when <paramref name="run"/>) until it stands still, and hands each frame;
    /// <paramref name="end"/> gets where its path ended.
    /// </summary>
    std::vector<StopFrame> MoveToHalt(std::string_view treeName, bool run, float way, float metres, MCVector3D& end)
    {
        const auto mech = std::static_pointer_cast<MCBattleMech>(GetMoverFromPartId(0x200));
        REQUIRE(mech != nullptr);
        const auto actor = std::static_pointer_cast<MCMechActor>(mech->Appearance);
        const std::shared_ptr<MCSpriteTree> tree = MCTestGame::FindMechTree(treeName);
        REQUIRE(tree != nullptr);
        tree->PreloadGestures();
        REQUIRE_EQ(actor->Init(tree, mech), 0);
        const std::shared_ptr<MCMechWarrior> pilot = mech->GetPilot();
        constexpr float FrameSeconds = 1.0f / 15.0f;
        constexpr int32_t SettleFrames = 15;
        constexpr int32_t MostFrames = 1200;
        constexpr int32_t StillFrames = 15;
        constexpr uint32_t RunParam = 1;

        for (int32_t frame = 0; frame < SettleFrames; ++frame)
        {
            MCTestGame::RunFrame(FrameSeconds);
        }

        const double radians = way * MCMoverMath::DegreesToRadians;
        const MCVector3D from = mech->GetPosition();
        const float units = metres * WorldUnitsPerMeter;
        pilot->OrderMoveToPoint(0, 1, MCOrderOrigin::Player,
                                MCVector3D(from.X + static_cast<float>(std::cos(radians)) * units,
                                           from.Y + static_cast<float>(std::sin(radians)) * units, from.Z),
                                -1, run ? RunParam : 0);
        std::vector<StopFrame> frames;
        int32_t still = 0;
        bool moved = false;

        for (int32_t frame = 0; frame < MostFrames && still < StillFrames; ++frame)
        {
            MCTestGame::RunFrame(FrameSeconds);
            const MCMovePath& path = pilot->GetMovePath();

            if (path.NumStepsWhenNotPaused > 0)
            {
                end = path.StepList[static_cast<size_t>(path.NumStepsWhenNotPaused - 1)].Destination;
            }

            frames.push_back({actor->CurrentGesture, actor->CurrentFrame[MCMechPart::Legs],
                              actor->GetVelocityMagnitude(), actor->StrideRate, mech->GetPosition(),
                              actor->CurrentFrame});
            moved = moved || actor->CurrentGesture != MCStopGesture::Stand;
            still = moved && actor->CurrentGesture == MCStopGesture::Stand && !actor->InTransition ? still + 1 : 0;
        }

        REQUIRE(moved);
        REQUIRE(still == StillFrames);
        return frames;
    }

    /// <summary>The frames' gestures, a run of each once, for the log.</summary>
    std::string GestureRuns(const std::vector<StopFrame>& frames)
    {
        std::string runs;

        for (size_t i = 0; i < frames.size(); ++i)
        {
            if (i == 0 || frames[i].Gesture != frames[i - 1].Gesture)
            {
                runs += std::format(" {}@{}", frames[i].Gesture, frames[i].Frame);
            }
        }

        return runs;
    }
} // namespace

/// <summary>
/// With MechBraking a mech whose move ends brakes to a halt through its stopping art: mission 1's mech, drawn as an
/// original mech, one that leaves its stride part way for the stop (commando), one with its own stops in its table
/// (madcat), and expansion mechs whose stops never slow in their data (OB-186), with (ShadowCat) and without (Turkina)
/// a run to walk, walks 120 metres or runs 240 and halts. Braking, its stride gives way to the stop where that starts
/// (the walk's end or its frame for the stop, the run's frame for its run to walk or, without, the made one's), it never
/// drops from a stride to standing, it only slows from there, it stands where the original stops (within the slack),
/// and its stride is never fitted beyond the rate bounds; without, it plays no stop, its legs dropping from the stride
/// to standing as the original's. Braking, a torso and arms in step with the legs stay in step through a gesture, its
/// end too (they looped to the gesture's first frame as the legs held its last: the stop's forward lean flashed as it
/// ended).
/// </summary>
TEST_CASE_ISOLATED("game: with MechBraking a mech brakes to a halt through its stopping art where its move ends")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    REQUIRE(MCTestGame::StartMission(1));
    constexpr float WalkMetres = 120.0f;
    constexpr float RunMetres = 240.0f;
    constexpr float Slack = 0.01f;
    std::vector<std::pair<std::string, bool>> cases = {{"atlas", false},    {"commando", false}, {"Turkina", false},
                                                       {"atlas", true},     {"madcat", true},    {"commando", true},
                                                       {"ShadowCat", true}, {"Turkina", true}};

    // --stop-mechs walk|run: every mech of the retail PAK instead, walking or running.
    if (const std::optional<std::string_view> every = MCTest::Option("stop-mechs"); every.has_value())
    {
        cases.clear();
        std::set<std::string> names;

        for (const auto& [treeName, packet] : MCTestGame::MechTrees())
        {
            if (names.insert(treeName).second)
            {
                cases.emplace_back(treeName, *every == "run");
            }
        }
    }

    float way = 10.0f;

    for (const auto& [treeName, run] : cases)
    {
        for (const int braking : {1, 0})
        {
            MCTest::Scope scope(std::format("{} {} MechBraking {}", treeName, run ? "running" : "walking", braking));
            GMechBraking = braking;
            MCVector3D end;
            const std::vector<StopFrame> frames = MoveToHalt(treeName, run, way, run ? RunMetres : WalkMetres, end);
            way += 180.0f;
            std::cout << std::format("  {} {} braking {}:{}\n", treeName, run ? "run" : "walk", braking,
                                     GestureRuns(frames));
            const std::shared_ptr<MCSpriteTree> tree = MCTestGame::FindMechTree(treeName);
            const auto stride = [](int32_t gesture)
            { return gesture == MCStopGesture::Walk || gesture == MCStopGesture::Run; };
            const auto stopping = [](int32_t gesture)
            { return gesture == MCStopGesture::WalkToStand || gesture == MCStopGesture::RunToWalk; };
            const auto played = std::ranges::any_of(frames, [&](const StopFrame& f) { return stopping(f.Gesture); });

            if (braking == 0)
            {
                CHECK(!played);
                continue;
            }

            REQUIRE(played);

            // A torso and arms in step with the legs stay in step through a gesture, its end too.
            for (size_t i = 1; i < frames.size(); ++i)
            {
                if (frames[i].Gesture == frames[i - 1].Gesture && frames[i - 1].InStep())
                {
                    // (Part by part: GCC 14's library formats no ranges. From Lukas-tek-no-logic's Linux build,
                    // pull request 7.)
                    const auto& parts = frames[i].Parts;
                    const auto& before = frames[i - 1].Parts;
                    MCTest::Scope at(std::format("frame {} (gesture {}, parts [{}, {}, {}, {}] after [{}, {}, {}, {}])",
                                                 i, frames[i].Gesture, parts[0], parts[1], parts[2], parts[3],
                                                 before[0], before[1], before[2], before[3]));
                    CHECK(frames[i].InStep());
                }
            }

            for (size_t i = 1; i < frames.size(); ++i)
            {
                CHECK(!(stride(frames[i - 1].Gesture) && frames[i].Gesture == MCStopGesture::Stand));
            }

            // Where the stride gives way: the frame after the move's last run, or its walk's before the stop.
            const int32_t strideGesture = run ? MCStopGesture::Run : MCStopGesture::Walk;
            const auto stopped = std::ranges::find_if(frames, [&](const StopFrame& f) { return stopping(f.Gesture); });
            const auto lastStride = std::find_if(std::make_reverse_iterator(stopped), frames.rend(),
                                                 [&](const StopFrame& f) { return f.Gesture == strideGesture; });
            REQUIRE(lastStride != frames.rend());
            const auto first = static_cast<size_t>(std::distance(frames.begin(), lastStride.base()));
            const MCMechSpecialInfo& info = tree->SpecialInfo;
            const auto strideFrames = static_cast<int32_t>(tree->Gestures[strideGesture].NumFrames);
            const int32_t walkGivesWay =
                info.WalkToWSFrame != NoFrame ? static_cast<int32_t>(info.WalkToWSFrame) : strideFrames - 1;
            const std::optional<MCMadeRunToWalk> made = MCRunToWalkMade(*tree, true);
            const int32_t runGivesWay = frames[first].Gesture == MCStopGesture::RunToWalk && info.RunToRWFrame != 0
                                            ? static_cast<int32_t>(info.RunToRWFrame)
                                        : made.has_value() ? static_cast<int32_t>(made->RunFrame)
                                                           : strideFrames - 1;
            CHECK_EQ(frames[first - 1].Frame, run ? runGivesWay : walkGivesWay);

            // Without a run to walk drawn, the walk goes on from the made one's walk frame (shown as an update steps:
            // at 15 frames a second, up to two on).
            if (run && made.has_value())
            {
                constexpr int32_t UpdateStep = 2;
                CHECK_EQ(frames[first].Gesture, MCStopGesture::Walk);
                const auto walkFrames = static_cast<int32_t>(tree->Gestures[MCStopGesture::Walk].NumFrames);
                CHECK((frames[first].Frame - static_cast<int32_t>(made->WalkFrame) + walkFrames) % walkFrames <=
                      UpdateStep);
            }

            for (size_t i = first + 1; i < frames.size(); ++i)
            {
                CHECK(frames[i].Speed <= frames[i - 1].Speed + Slack);
            }

            for (const StopFrame& frame : frames)
            {
                CHECK(frame.StrideRate >= MinStrideRate - Slack);
                CHECK(frame.StrideRate <= MaxStrideRate + Slack);
            }

            // Where the original stops it: its last step's margin of error short of the end.
            const MCVector3D last = frames.back().Position;
            const float off = std::hypot(last.X - end.X, last.Y - end.Y) * MetersPerWorldUnit - MoveMarginOfError[1];
            std::cout << std::format("    stop at {} ends {:.2f} m off where the original stops\n", first, off);
            CHECK(frames.back().Speed == 0.0f);
            CHECK(std::fabs(off) <= BrakeArrivalSlack);
        }
    }

    GMechBraking = 0;
}

namespace
{
    /// <summary>A mech's frame in a crowd's move: where it is, its speed over the ground, and how it moves.</summary>
    struct CrowdFrame
    {
        MCVector3D Position;
        float Speed = 0.0f;
        int32_t Gesture = 0;
        bool Following = false;
        bool QuickStopped = false;
        int32_t ExtraWalks = 0;
    };

    /// <summary>The metres between two points on the ground.</summary>
    float GroundMetres(const MCVector3D& a, const MCVector3D& b)
    {
        return std::hypot(a.X - b.X, a.Y - b.Y) * MetersPerWorldUnit;
    }

    /// <summary>The point <paramref name="metres"/> from <paramref name="from"/> along <paramref name="way"/> degrees.</summary>
    MCVector3D PointAlong(const MCVector3D& from, float way, float metres)
    {
        const double radians = way * MCMoverMath::DegreesToRadians;
        const float units = metres * WorldUnitsPerMeter;
        return {from.X + static_cast<float>(std::cos(radians)) * units,
                from.Y + static_cast<float>(std::sin(radians)) * units, from.Z};
    }

    /// <summary>
    /// Runs frames of <paramref name="seconds"/> until every one of <paramref name="mechs"/> has stood with no move
    /// left for a second (a minute and a half of game time at most), and hands each mech's frames.
    /// </summary>
    std::vector<std::vector<CrowdFrame>> RunUntilStill(std::span<const std::shared_ptr<MCBattleMech>> mechs,
                                                       float seconds)
    {
        constexpr float MostSeconds = 90.0f;
        constexpr float StillSeconds = 1.0f;
        // Standing, with no move left (none asked for, not yielding).
        const auto stands = [](MCBattleMech& mech)
        {
            const auto& actor = static_cast<const MCMechActor&>(*mech.Appearance);
            const std::shared_ptr<MCMechWarrior> pilot = mech.GetPilot();
            const MCMovePath& path = pilot->GetMovePath();
            const bool going = path.NumStepsWhenNotPaused > 0 && path.CurStep < path.NumStepsWhenNotPaused;
            return actor.CurrentGesture == MCStopGesture::Stand && !actor.InTransition && !going &&
                   pilot->MovePathRequest.lock() == nullptr && pilot->MoveOrders.YieldTime <= -1.0f;
        };

        std::vector<std::vector<CrowdFrame>> frames(mechs.size());
        std::vector<int32_t> still(mechs.size(), 0);
        bool moved = !std::ranges::all_of(mechs, [&](const auto& mech) { return stands(*mech); });

        for (int32_t frame = 0; static_cast<float>(frame) * seconds < MostSeconds; ++frame)
        {
            std::vector<MCVector3D> before;

            for (const auto& mech : mechs)
            {
                before.push_back(mech->GetPosition());
            }

            MCTestGame::RunFrame(seconds);
            bool allStill = true;

            for (size_t i = 0; i < mechs.size(); ++i)
            {
                MCBattleMech& mech = *mechs[i];
                const auto& actor = static_cast<const MCMechActor&>(*mech.Appearance);
                const bool standing = stands(mech);
                moved = moved || !standing;
                frames[i].push_back({mech.GetPosition(), GroundMetres(mech.GetPosition(), before[i]) / seconds,
                                     actor.CurrentGesture, mech.Following, actor.QuickStopped, actor.ExtraWalks});
                still[i] = standing ? still[i] + 1 : 0;
                allStill = allStill && static_cast<float>(still[i]) * seconds >= StillSeconds;
            }

            if (moved && allStill)
            {
                return frames;
            }
        }

        FAIL("the mechs never all stood still");
        return frames;
    }

    /// <summary>The speed a mech's frames last came to rest from (0 if it never moved).</summary>
    float HaltSpeed(const std::vector<CrowdFrame>& frames)
    {
        constexpr float Moving = 0.05f;
        float halt = 0.0f;

        for (size_t i = 1; i < frames.size(); ++i)
        {
            halt = frames[i].Speed < Moving && frames[i - 1].Speed >= Moving ? frames[i - 1].Speed : halt;
        }

        return halt;
    }

    /// <summary>
    /// Orders <paramref name="mechs"/> to <paramref name="goal"/> as a player's click on it with them selected orders
    /// them: each ranked by its distance to it, nearest first.
    /// </summary>
    void OrderGroupMove(std::span<const std::shared_ptr<MCBattleMech>> mechs, const MCVector3D& goal, bool run)
    {
        std::vector<std::pair<float, size_t>> ranked;

        for (size_t i = 0; i < mechs.size(); ++i)
        {
            ranked.emplace_back(GroundMetres(mechs[i]->GetPosition(), goal), i);
        }

        std::ranges::sort(ranked);

        for (size_t rank = 0; rank < ranked.size(); ++rank)
        {
            MCTacticalOrder order;
            const MCWayPathPoint point{goal, run};
            order.Reset(MCOrderOrigin::Player, MCTacticalOrderCode::MoveToPoint, 0);
            order.InitWayPath(std::span(&point, 1));
            order.MoveParams.Wait = 0;
            order.SelectionIndex = static_cast<int32_t>(rank);
            mechs[ranked[rank].second]->HandleTacticalOrder(order, 1, 0);
        }
    }

    /// <summary>The metres between the nearest two of <paramref name="mechs"/>.</summary>
    float ClosestPair(std::span<const std::shared_ptr<MCBattleMech>> mechs)
    {
        float closest = std::numeric_limits<float>::max();

        for (size_t i = 0; i < mechs.size(); ++i)
        {
            for (size_t j = i + 1; j < mechs.size(); ++j)
            {
                closest = std::min(closest, GroundMetres(mechs[i]->GetPosition(), mechs[j]->GetPosition()));
            }
        }

        return closest;
    }
} // namespace

/// <summary>
/// With MechBraking a lance's group move ends as the original's does,
/// every mech a cell or so from the others, each braked to a halt through its stopping art rather than stopped dead:
/// mission 1's three mechs, ordered as a player's click orders them, walk and run to points round them at 60 frames a
/// second. The first to near the goal claims it (MCBattleMech::ClaimedCell) and the others end their moves short of it,
/// fitted there; a running mech walks behind a slower one ahead on its path; a run's stop plays walk strides where its
/// run's can't reach. Release 8's braking (version 1, no longer played) fitted the
/// stops to the goal, so a mech whose end another took glided on past where crash avoidance ended its move, onto that
/// mech (two mechs under 5 m apart in 58 of 69 of these moves; the original none, its closest 7.8 m), or, fitted short,
/// stopped dead when its end was taken late.
/// </summary>
TEST_CASE_ISOLATED("game: with MechBraking a lance's group move brakes each mech to a halt a cell or so from the "
                   "others, as the original halts them")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    REQUIRE(MCTestGame::StartMission(1));
    GMechBraking = 1;
    REQUIRE(MCMechBrakingInForce());
    constexpr float FrameSeconds = 1.0f / 60.0f;
    // A mech that stops dead halts from walking speed (5.9 m/s and up); one braked from its stopping art's last frame.
    constexpr float DeadHalt = 5.0f;
    std::vector<std::shared_ptr<MCBattleMech>> mechs;

    for (int32_t part = 0x200; part < 0x203; ++part)
    {
        mechs.push_back(std::static_pointer_cast<MCBattleMech>(GetMoverFromPartId(part)));
        REQUIRE(mechs.back() != nullptr);
    }

    for (float time = 0.0f; time < 1.0f; time += FrameSeconds)
    {
        MCTestGame::RunFrame(FrameSeconds);
    }

    struct Move
    {
        float Way = 0.0f;
        float Metres = 0.0f;
        bool Run = false;
    };

    const std::array moves = {Move{200.0f, 120.0f, false}, Move{20.0f, 150.0f, true},  Move{290.0f, 100.0f, false},
                              Move{110.0f, 200.0f, true},  Move{240.0f, 120.0f, true}, Move{60.0f, 120.0f, false}};
    bool followed = false;

    for (const Move& move : moves)
    {
        MCTest::Scope scope(
            std::format("{} {} m at {} degrees", move.Run ? "running" : "walking", move.Metres, move.Way));
        MCVector3D middle;

        for (const auto& mech : mechs)
        {
            middle.X += mech->GetPosition().X / static_cast<float>(mechs.size());
            middle.Y += mech->GetPosition().Y / static_cast<float>(mechs.size());
            middle.Z = mech->GetPosition().Z;
        }

        OrderGroupMove(mechs, PointAlong(middle, move.Way, move.Metres), move.Run);
        const std::vector<std::vector<CrowdFrame>> frames = RunUntilStill(mechs, FrameSeconds);
        std::string halts;

        for (size_t i = 0; i < mechs.size(); ++i)
        {
            const float halt = HaltSpeed(frames[i]);
            followed = followed || std::ranges::any_of(frames[i], &CrowdFrame::Following);
            halts += std::format(" {:#x} {:.1f}", mechs[i]->PartId, halt);
            CHECK(halt < DeadHalt);
        }

        const float closest = ClosestPair(mechs);
        std::cout << std::format("  {} {} m at {}: halts (m/s){}; closest {:.1f} m\n", move.Run ? "run" : "walk",
                                 move.Metres, move.Way, halts, closest);
        CHECK(closest >= MapCellDiagonal() * MetersPerWorldUnit / 2.0f);
    }

    CHECK(followed);
    GMechBraking = 0;
}

/// <summary>
/// With MechBraking a Mad Cat ordered to run 145 m, where no stop from its run's strides fits (a run's stop starts only
/// at one frame of its stride, the stride paced 0.8 to 1.25 times: 145 m falls between), plays a walk stride more before
/// its walk to stand and halts where the original stops it; release 8's braking found no stop, so it ran to the end and
/// dropped from its stride to standing, as without braking. Mission 1's own mech told to STOP as it walks brakes through
/// its stopping art from its stride's next frame drawn as one of the art's (MCMechActor::QuickStop) rather than stopping
/// dead, as without braking and with release 8's (a run has no frame drawn close enough to the walk to stand: a running
/// mech told to STOP still stops dead).
/// </summary>
TEST_CASE_ISOLATED(
    "game: with MechBraking a run's stop plays walk strides more where its run's can't reach, and a STOP "
    "brakes through the stopping art")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    REQUIRE(MCTestGame::StartMission(1));
    GMechBraking = 1;
    constexpr float RunMetres = 145.0f;
    constexpr float Slack = 0.01f;
    const auto stopping = [](int32_t gesture)
    { return gesture == MCStopGesture::WalkToStand || gesture == MCStopGesture::RunToWalk; };
    const auto stride = [](int32_t gesture) { return gesture == MCStopGesture::Walk || gesture == MCStopGesture::Run; };
    const auto mech = std::static_pointer_cast<MCBattleMech>(GetMoverFromPartId(0x200));
    const auto actor = std::static_pointer_cast<MCMechActor>(mech->Appearance);
    float way = 30.0f;

    for (const int braking : {1, 0})
    {
        MCTest::Scope scope(std::format("MechBraking {}", braking));
        GMechBraking = braking;
        MCVector3D end;
        const std::vector<StopFrame> frames = MoveToHalt("madcat", true, way, RunMetres, end);
        way += 180.0f;
        std::cout << std::format("  madcat run {} m, braking {}:{}\n", RunMetres, braking, GestureRuns(frames));
        const bool played = std::ranges::any_of(frames, [&](const StopFrame& f) { return stopping(f.Gesture); });
        const bool dropped = std::ranges::adjacent_find(
                                 frames, [&](const StopFrame& a, const StopFrame& b)
                                 { return stride(a.Gesture) && b.Gesture == MCStopGesture::Stand; }) != frames.end();

        if (braking == 0)
        {
            CHECK(!played);
            CHECK(dropped);
            continue;
        }

        REQUIRE(played);
        CHECK(!dropped);

        // A walk stride more than the stop's own between its run to walk and walk to stand.
        const auto toWalk = std::ranges::find(frames, MCStopGesture::RunToWalk, &StopFrame::Gesture);
        const auto toStand = std::ranges::find(frames, MCStopGesture::WalkToStand, &StopFrame::Gesture);
        REQUIRE(toWalk < toStand);
        const std::shared_ptr<MCSpriteTree> tree = MCTestGame::FindMechTree("madcat");
        const auto walkFrames = static_cast<int32_t>(tree->Gestures[MCStopGesture::Walk].NumFrames);
        CHECK(std::count_if(toWalk, toStand, [](const StopFrame& f) { return f.Gesture == MCStopGesture::Walk; }) >
              walkFrames);

        for (const StopFrame& frame : frames)
        {
            CHECK(frame.StrideRate >= MinStrideRate - Slack);
            CHECK(frame.StrideRate <= MaxStrideRate + Slack);
        }

        const MCVector3D last = frames.back().Position;
        const float off = GroundMetres(last, end) - MoveMarginOfError[1];
        std::cout << std::format("    ends {:.2f} m off where the original stops\n", off);
        CHECK(frames.back().Speed == 0.0f);
        CHECK(std::fabs(off) <= BrakeArrivalSlack);
    }

    // Mission 1's own mech (not drawn as the Mad Cat), told to STOP a second into its walk.
    constexpr float FrameSeconds = 1.0f / 60.0f;
    constexpr float WalkFor = 1.0f;
    constexpr float MostSeconds = 15.0f;
    const auto walker = std::static_pointer_cast<MCBattleMech>(GetMoverFromPartId(0x201));
    const auto walkerActor = std::static_pointer_cast<MCMechActor>(walker->Appearance);
    const std::array crowd = {walker};

    for (const int braking : {1, 0})
    {
        MCTest::Scope scope(std::format("STOP, MechBraking {}", braking));
        GMechBraking = braking;
        walker->GetPilot()->OrderMoveToPoint(0, 1, MCOrderOrigin::Player,
                                             PointAlong(walker->GetPosition(), way, 200.0f), -1, 0);
        way += 180.0f;
        float walking = 0.0f;

        for (float time = 0.0f; time < MostSeconds && walking < WalkFor; time += FrameSeconds)
        {
            MCTestGame::RunFrame(FrameSeconds);
            walking = walkerActor->CurrentGesture == MCStopGesture::Walk ? walking + FrameSeconds : 0.0f;
        }

        REQUIRE(walking >= WalkFor);
        walker->GetPilot()->OrderStop(1, 1);
        const std::vector<std::vector<CrowdFrame>> frames = RunUntilStill(crowd, FrameSeconds);
        const bool quick = std::ranges::any_of(frames[0], &CrowdFrame::QuickStopped);
        const bool played = std::ranges::any_of(frames[0], [&](const CrowdFrame& f) { return stopping(f.Gesture); });
        std::cout << std::format("  STOP walking, braking {}: braked {}, first frame's gesture {}\n", braking, quick,
                                 frames[0].front().Gesture);
        CHECK_EQ(quick, braking != 0);
        CHECK_EQ(played, braking != 0);
        CHECK_EQ(frames[0].front().Gesture == MCStopGesture::Stand, braking == 0);
    }

    GMechBraking = 0;
}

/// <summary>
/// With MechBraking a mech sent to capture isn't braked (MCMechWarrior::MoveUnbraked): it plans no stop for its path's
/// end, which it never reaches, and runs on until the capture halts it inside 30 m of its prize, dropping from its
/// stride to standing as the original's does. Braked, it slowed 50 to 100 m out and came to every prize later (the
/// capture review, 7 Dec). Mission 1's player mech, drawn as the Mad Cat, runs to capture the nearest building past
/// 90 m, the mission's other units asleep (none blocks the capture) and its turrets on the mech's side.
/// </summary>
TEST_CASE_ISOLATED("game: with MechBraking a mech sent to capture isn't braked: it runs until the capture halts it")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    REQUIRE(MCTestGame::StartMission(1));
    GMechBraking = 1;
    REQUIRE(MCMechBrakingInForce());
    const auto mech = std::static_pointer_cast<MCBattleMech>(GetMoverFromPartId(0x200));
    REQUIRE(mech != nullptr);
    const auto actor = std::static_pointer_cast<MCMechActor>(mech->Appearance);
    const std::shared_ptr<MCSpriteTree> tree = MCTestGame::FindMechTree("madcat");
    REQUIRE(tree != nullptr);
    tree->PreloadGestures();
    REQUIRE_EQ(actor->Init(tree, mech), 0);
    const int32_t side = mech->GetAlignment();
    constexpr float NearestMetres = 90.0f;
    std::shared_ptr<MCBuilding> prize;
    float prizeMetres = std::numeric_limits<float>::max();
    static_cast<void>(ObjectList()->FindIf(
        [&](MCBaseObject& object)
        {
            const auto* game = dynamic_cast<MCGameObject*>(&object);
            const auto shared =
                game != nullptr
                    ? std::dynamic_pointer_cast<MCGameObject>(ObjectList()->FindObjectFromPart(game->PartId))
                    : nullptr;

            if (shared == nullptr || shared == mech)
            {
                return false;
            }

            if (const auto building = std::dynamic_pointer_cast<MCBuilding>(shared); building != nullptr)
            {
                const float metres = GroundMetres(building->GetPosition(), mech->GetPosition());
                prize = metres >= NearestMetres && metres < prizeMetres ? building : prize;
                prizeMetres = prize == building ? metres : prizeMetres;
            }
            else if (const auto turret = std::dynamic_pointer_cast<MCTurret>(shared); turret != nullptr)
            {
                turret->SetAlignment(side);
            }
            else if (const auto mover = std::dynamic_pointer_cast<MCMover>(shared); mover != nullptr)
            {
                if (mover->GetPilot() != nullptr)
                {
                    mover->GetPilot()->ClearMoveOrders();
                    mover->GetPilot()->ClearAttackOrders();
                }

                mover->SetAwake(0);
            }

            return false;
        }));
    REQUIRE(prize != nullptr);
    prize->Captureable = true;
    prize->SetAlignment(side == 0 ? 1 : 0);
    std::cout << std::format("  capturing {} from {:.0f} m\n", prize->Name, prizeMetres);

    constexpr float FrameSeconds = 1.0f / 15.0f;
    constexpr int32_t MostFrames = 900;
    constexpr int32_t AfterFrames = 15;
    constexpr uint8_t Runs = 1;
    MCTacticalOrder order;
    order.Reset(MCOrderOrigin::Player, MCTacticalOrderCode::Capture, 0);
    order.Target = prize;
    order.MoveParams.WayPath.Mode[0] = Runs;
    mech->HandleTacticalOrder(order, 1, 0);
    const std::shared_ptr<MCMechWarrior> pilot = mech->GetPilot();
    const auto captured = [&] { return prize->IsCaptured() != 0 || prize->GetAlignment() == side; };
    bool unbraked = false;
    bool planned = false;
    bool walkToStand = false;
    bool dropped = false;
    int32_t after = 0;

    for (int32_t frame = 0; frame < MostFrames && after < AfterFrames; ++frame)
    {
        const int32_t before = actor->CurrentGesture;
        MCTestGame::RunFrame(FrameSeconds);
        unbraked = unbraked || pilot->MoveUnbraked();
        planned = planned || actor->PlannedStop;
        walkToStand = walkToStand || actor->CurrentGesture == MCStopGesture::WalkToStand;
        dropped = dropped || ((before == MCStopGesture::Walk || before == MCStopGesture::Run) &&
                              actor->CurrentGesture == MCStopGesture::Stand);
        after = captured() ? after + 1 : 0;
    }

    std::cout << std::format("  captured {}, braked {}, stood {} m from it\n", captured(), planned,
                             static_cast<int32_t>(GroundMetres(mech->GetPosition(), prize->GetPosition())));
    REQUIRE(captured());
    CHECK(unbraked);
    CHECK(!pilot->MoveUnbraked());
    CHECK(!planned);
    CHECK(!walkToStand);
    CHECK(dropped);
    CHECK(GroundMetres(mech->GetPosition(), prize->GetPosition()) < 30.0f);
    GMechBraking = 0;
}

/// <summary>
/// With MechBraking a mech knocked down as it brakes to a halt falls at once (MCMechActor::CutBrakedStop), as from its
/// stride. A braked stop plays as one transition, which a fall once waited out, the mech walking on with its fall
/// waiting (the capture review's live fire, 7 Dec: 12 of 206 runs, up to 44 m). Mission 1's player mech, drawn as the
/// Mad Cat, runs 145 m and fails a piloting check (MCMover::PilotingCheckPending) as its run to walk plays, and on the
/// next run as its walk to stand plays.
/// </summary>
TEST_CASE_ISOLATED("game: with MechBraking a mech knocked down as it brakes to a halt falls at once")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    REQUIRE(MCTestGame::StartMission(1));
    GMechBraking = 1;
    const auto mech = std::static_pointer_cast<MCBattleMech>(GetMoverFromPartId(0x200));
    REQUIRE(mech != nullptr);
    const auto actor = std::static_pointer_cast<MCMechActor>(mech->Appearance);
    const std::shared_ptr<MCSpriteTree> tree = MCTestGame::FindMechTree("madcat");
    REQUIRE(tree != nullptr);
    tree->PreloadGestures();
    REQUIRE_EQ(actor->Init(tree, mech), 0);
    constexpr float FrameSeconds = 1.0f / 15.0f;
    constexpr float RunMetres = 145.0f;
    constexpr int32_t MostFrames = 900;
    constexpr int32_t FallFrames = 2;
    constexpr uint32_t RunParam = 1;
    // The fall gestures the transition table lists first from a run, a walk or a stand.
    constexpr int32_t FirstFall = 14;
    constexpr int32_t LastFall = 19;
    const auto stands = [&] { return actor->CurrentGesture == MCStopGesture::Stand && !actor->InTransition; };
    float way = 30.0f;

    for (const int32_t knockedIn : {MCStopGesture::RunToWalk, MCStopGesture::WalkToStand})
    {
        MCTest::Scope scope(std::format("knocked down in gesture {}", knockedIn));
        int32_t frame = 0;

        // Up and standing first (after the last fall, it gets up).
        for (; frame < MostFrames && !stands(); ++frame)
        {
            MCTestGame::RunFrame(FrameSeconds);
        }

        REQUIRE(stands());
        mech->GetPilot()->OrderMoveToPoint(0, 1, MCOrderOrigin::Player, PointAlong(mech->GetPosition(), way, RunMetres),
                                           -1, RunParam);
        way += 180.0f;

        for (frame = 0; frame < MostFrames && !(actor->PlannedStop && actor->CurrentGesture == knockedIn); ++frame)
        {
            MCTestGame::RunFrame(FrameSeconds);
        }

        REQUIRE(actor->PlannedStop);
        REQUIRE_EQ(actor->CurrentGesture, knockedIn);
        mech->PilotingCheckPending = true;

        for (frame = 0;
             frame < FallFrames && !(actor->CurrentGesture >= FirstFall && actor->CurrentGesture <= LastFall); ++frame)
        {
            MCTestGame::RunFrame(FrameSeconds);
        }

        std::cout << std::format("  knocked down in {}: gesture {} after {} frames\n", knockedIn, actor->CurrentGesture,
                                 frame);
        CHECK(actor->CurrentGesture >= FirstFall);
        CHECK(actor->CurrentGesture <= LastFall);
        CHECK(!actor->PlannedStop);
        CHECK(!mech->PilotingCheckPending);
    }

    GMechBraking = 0;
}

namespace
{
    /// <summary>The pixels a frame of a shape draws, as offsets from its hot spot, in order.</summary>
    using PixelSet = std::vector<std::pair<int32_t, int32_t>>;

    PixelSet FramePixelSet(const MCShape& shape, int32_t frame)
    {
        PixelSet pixels;
        VfxShapeVisit(shape.FrameList(), frame, [&](int32_t x, int32_t y, uint8_t) { pixels.emplace_back(x, y); });
        std::ranges::sort(pixels);
        pixels.erase(std::ranges::unique(pixels).begin(), pixels.end());
        return pixels;
    }

    /// <summary>The pixels two frames both draw, and those either does.</summary>
    std::pair<int64_t, int64_t> SharedAndEither(const PixelSet& a, const PixelSet& b)
    {
        PixelSet both;
        std::ranges::set_intersection(a, b, std::back_inserter(both));
        const auto shared = static_cast<int64_t>(both.size());
        return {shared, static_cast<int64_t>(a.size() + b.size()) - shared};
    }
} // namespace

/// <summary>
/// With MechBraking the mechs without a run to walk drawn (the expansion's Wendigo, Turkina, BushWhacker and Mauler list
/// one with no shapes; ShadowCat's and FireFalcon's are blank, so a ShadowCat slowing from a run vanished) slow from a
/// run by one made from their own run and walk: the run frame and walk frame most alike, the legs' and torso's pixels at
/// the sixteen facings taken together (counted here pixel by pixel), the run shown to that frame and the walk going on
/// from the next of its own. Every other mech has its own; none is made without braking. Against the steps into and out
/// of it, the cut changes the legs and torso less than the cut without one does (the run's last frame into the walk's
/// first, as the original goes from a run to a walk): 0.9 to 1.9 times the steps beside it, against 1.3 to 2.6.
/// </summary>
TEST_CASE_ISOLATED("game: with MechBraking a mech without a run to walk drawn slows from a run by one made from its "
                   "own run and walk, cut where the two are most alike")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    REQUIRE(MCTestGame::StartMission(1));
    const std::set<std::string_view> without = {"Wendigo", "Turkina",   "BushWhacker",
                                                "Mauler",  "ShadowCat", "FireFalcon"};
    constexpr int32_t Facings = 16;
    constexpr float Turn = 360.0f;
    std::set<std::string> seen;
    int32_t cuts = 0;

    for (const auto& [treeName, packet] : MCTestGame::MechTrees())
    {
        if (!seen.insert(treeName).second)
        {
            continue;
        }

        MCTest::Scope scope(treeName);
        const std::shared_ptr<MCSpriteTree> tree = MCTestGame::FindMechTree(treeName);
        REQUIRE(tree != nullptr);
        const bool lacks = without.contains(treeName);
        CHECK(MCHasGestureArt(*tree, MCStopGesture::RunToWalk) == !lacks);
        CHECK(!MCRunToWalkMade(*tree, false).has_value());
        const std::optional<MCMadeRunToWalk> cut = MCRunToWalkMade(*tree, true);
        REQUIRE(cut.has_value() == lacks);

        if (!cut.has_value())
        {
            continue;
        }

        // Each pair's shared and either pixels over every facing, legs and torso.
        const auto runFrames = static_cast<int32_t>(tree->Gestures[MCStopGesture::Run].NumFrames);
        const auto walkFrames = static_cast<int32_t>(tree->Gestures[MCStopGesture::Walk].NumFrames);
        std::vector<std::pair<int64_t, int64_t>> pairs(static_cast<size_t>(runFrames * walkFrames));
        std::vector<std::pair<int64_t, int64_t>> walkSteps(static_cast<size_t>(walkFrames));
        std::vector<std::pair<int64_t, int64_t>> runSteps(static_cast<size_t>(runFrames));

        for (int32_t facing = 0; facing < Facings; ++facing)
        {
            for (const int32_t part : {0, 1})
            {
                int32_t reverse = 0;
                float rate = 0.0f;
                const float rotation = Turn * static_cast<float>(facing) / Facings;
                const std::shared_ptr<MCShape> run =
                    tree->GetGesture(MCStopGesture::Run, part, rotation, reverse, rate, true);
                const std::shared_ptr<MCShape> walk =
                    tree->GetGesture(MCStopGesture::Walk, part, rotation, reverse, rate, true);
                REQUIRE(run != nullptr);
                REQUIRE(walk != nullptr);
                std::vector<PixelSet> runs;
                std::vector<PixelSet> walks;

                for (int32_t r = 0; r < runFrames; ++r)
                {
                    runs.push_back(FramePixelSet(*run, r));
                }

                for (int32_t w = 0; w < walkFrames; ++w)
                {
                    walks.push_back(FramePixelSet(*walk, w));
                }

                for (int32_t r = 0; r < runFrames; ++r)
                {
                    for (int32_t w = 0; w < walkFrames; ++w)
                    {
                        const auto [shared, either] = SharedAndEither(runs[r], walks[w]);
                        pairs[static_cast<size_t>(r * walkFrames + w)].first += shared;
                        pairs[static_cast<size_t>(r * walkFrames + w)].second += either;
                    }
                }

                for (int32_t w = 0; w < walkFrames; ++w)
                {
                    const auto [shared, either] = SharedAndEither(walks[w], walks[(w + 1) % walkFrames]);
                    walkSteps[static_cast<size_t>(w)].first += shared;
                    walkSteps[static_cast<size_t>(w)].second += either;
                }

                for (int32_t r = 0; r < runFrames; ++r)
                {
                    const auto [shared, either] = SharedAndEither(runs[r], runs[(r + 1) % runFrames]);
                    runSteps[static_cast<size_t>(r)].first += shared;
                    runSteps[static_cast<size_t>(r)].second += either;
                }
            }
        }

        const auto likeness = [](std::pair<int64_t, int64_t> counts)
        { return counts.second > 0 ? static_cast<double>(counts.first) / static_cast<double>(counts.second) : 0.0; };
        const auto best =
            std::ranges::max_element(pairs, [&](const auto& a, const auto& b) { return likeness(a) < likeness(b); });
        const auto at = static_cast<int32_t>(std::distance(pairs.begin(), best));
        CHECK_EQ(cut->RunFrame, static_cast<uint32_t>(at / walkFrames));
        CHECK_EQ(cut->WalkFrame, static_cast<uint32_t>((at % walkFrames + 1) % walkFrames));

        // How much the cut changes the legs and torso (the run's frame into the walk's next) over the steps into and
        // out of it, against the cut without one (the run's last frame into the walk's first).
        const auto pairAt = [&](int32_t r, int32_t w)
        { return likeness(pairs[static_cast<size_t>(r * walkFrames + w)]); };
        const auto change = [&](int32_t r, int32_t w)
        {
            const double into = 1.0 - likeness(runSteps[static_cast<size_t>((r + runFrames - 1) % runFrames)]);
            const double outOf = 1.0 - likeness(walkSteps[static_cast<size_t>(w)]);
            return (1.0 - pairAt(r, w)) / ((into + outOf) / 2.0);
        };

        const double made = change(static_cast<int32_t>(cut->RunFrame), static_cast<int32_t>(cut->WalkFrame));
        const double plain = change(runFrames - 1, 0);
        std::cout << std::format(
            "  {}: run frame {} into walk frame {} (most alike {:.2f}): it changes {:.2f} times the "
            "steps beside it, without one {:.2f}\n",
            treeName, cut->RunFrame, cut->WalkFrame, likeness(*best), made, plain);
        CHECK(made < plain);
        cuts++;
    }

    CHECK_EQ(cuts, static_cast<int32_t>(without.size()));
}

namespace
{
    /// <summary>
    /// A frame of a held up mech: its gesture, legs frame, and its legs as drawn (HDStops), with whether they'd settle in
    /// place from there (MCMechActor::DrawnSettlesNear).
    /// </summary>
    struct HeldFrame
    {
        int32_t Gesture = 0;
        int32_t Frame = 0;
        int32_t DrawnGesture = 0;
        int32_t DrawnFrame = 0;
        bool Held = false;
        MCDrawnMode Mode = MCDrawnMode::Held;
        bool Still = false;
        bool Near = false;
    };

    /// <summary>A held up move: how the mech goes, how long it is held up, and how it goes on.</summary>
    struct HoldUp
    {
        std::string_view Name;
        bool Run = false;
        int32_t PausedFrames = 0;
        /// <summary>How it goes on: as it was, or ordered anew, running or walking, so many metres on.</summary>
        std::optional<bool> OnRunning;
        float OnMetres = 0.0f;
        bool Braking = false;
    };

    /// <summary>
    /// Moves mission 1's player mech 120 metres along <paramref name="way"/> degrees as <paramref name="hold"/> has it,
    /// paused once it has gone a stride, in the middle of the next (as waiting on its lance's point mech pauses it,
    /// MCBattleMech's UpdateMovePath, a unit in its way much the same, CrashAvoidanceSystem), then going on, until it
    /// stands still, drawn as it plays; hands each frame, and <paramref name="paused"/> the frame it was paused at.
    /// </summary>
    std::vector<HeldFrame> MoveHeldUp(const HoldUp& hold, float way, int32_t& paused)
    {
        const auto mech = std::static_pointer_cast<MCBattleMech>(GetMoverFromPartId(0x200));
        REQUIRE(mech != nullptr);
        const auto actor = std::static_pointer_cast<MCMechActor>(mech->Appearance);
        const std::shared_ptr<MCMechWarrior> pilot = mech->GetPilot();
        constexpr float FrameSeconds = 1.0f / 15.0f;
        constexpr int32_t SettleFrames = 15;
        constexpr int32_t MostFrames = 1200;
        constexpr int32_t StillFrames = 15;
        constexpr float Metres = 120.0f;
        constexpr uint32_t RunParam = 1;
        // MCMoveOrders::WaitForPointTime waiting for the point mech, and not.
        constexpr float WaitingForPoint = 999999.0f;
        constexpr float NotWaiting = -1.0f;

        for (int32_t frame = 0; frame < SettleFrames; ++frame)
        {
            MCTestGame::RunFrame(FrameSeconds);
        }

        const double radians = way * MCMoverMath::DegreesToRadians;
        const auto along = [&](float metres)
        {
            const MCVector3D from = mech->GetPosition();
            const float units = metres * WorldUnitsPerMeter;
            return MCVector3D(from.X + static_cast<float>(std::cos(radians)) * units,
                              from.Y + static_cast<float>(std::sin(radians)) * units, from.Z);
        };

        pilot->OrderMoveToPoint(0, 1, MCOrderOrigin::Player, along(Metres), -1, hold.Run ? RunParam : 0);
        const int32_t stride = hold.Run ? MCStopGesture::Run : MCStopGesture::Walk;
        const int32_t strideFrames = static_cast<int32_t>(actor->MechTree->Gestures[stride].NumFrames);
        std::vector<HeldFrame> frames;
        int32_t strode = 0;
        int32_t still = 0;
        paused = -1;
        MCVector3D last = mech->GetPosition();

        for (int32_t frame = 0; frame < MostFrames && still < StillFrames; ++frame)
        {
            const auto now = static_cast<int32_t>(frames.size());
            const bool midStride = actor->CurrentGesture == stride &&
                                   std::abs(actor->CurrentFrame[MCMechPart::Legs] - strideFrames / 2) <= 1;
            strode += actor->CurrentGesture == stride ? 1 : 0;

            if (paused < 0 && strode > strideFrames && midStride)
            {
                paused = now;
            }

            // Kept waiting: a mech with no point mech is let go at once.
            if (paused >= 0 && now < paused + hold.PausedFrames)
            {
                pilot->PausePath();
                pilot->MoveOrders.WaitForPointTime = WaitingForPoint;
            }
            else if (paused >= 0 && now == paused + hold.PausedFrames)
            {
                pilot->MoveOrders.WaitForPointTime = NotWaiting;

                if (hold.OnRunning.has_value())
                {
                    pilot->OrderMoveToPoint(0, 1, MCOrderOrigin::Player, along(hold.OnMetres), -1,
                                            *hold.OnRunning ? RunParam : 0);
                }
                else
                {
                    pilot->ResumePath();
                }
            }

            MCTestGame::RunFrame(FrameSeconds);
            const MCVector3D at = mech->GetPosition();
            frames.push_back({actor->CurrentGesture, actor->CurrentFrame[MCMechPart::Legs], actor->DrawnGesture(),
                              actor->DrawnLegsFrame(), actor->DrawnStride.has_value(),
                              actor->DrawnStride.has_value() ? actor->DrawnStride->Mode : MCDrawnMode::Held,
                              at.X == last.X && at.Y == last.Y, actor->DrawnSettlesNear()});
            last = at;
            still = paused >= 0 && now > paused + hold.PausedFrames && actor->CurrentGesture == MCStopGesture::Stand &&
                            !actor->InTransition && !actor->DrawnStride.has_value()
                        ? still + 1
                        : 0;
        }

        REQUIRE(paused >= 0);
        REQUIRE(still == StillFrames);
        return frames;
    }
} // namespace

/// <summary>
/// With HDStops a mech walking or running on plays its legs at its gesture's own rate, as the original does (and as
/// without): its planted feet slide, the 1998 art's foot moving back less than the ground covered (MCDrawnStrideMetres).
/// Paced by the ground covered instead, the feet stayed put but the legs went 1.2 to 1.6 times as fast as 1998's, which
/// read as the mechs moving too fast (you, 12 Dec).
/// </summary>
TEST_CASE_ISOLATED("game: with HDStops a walking or running mech's legs keep the original's pace")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    REQUIRE(MCTestGame::StartMission(1));
    const auto mech = std::static_pointer_cast<MCBattleMech>(GetMoverFromPartId(0x200));
    REQUIRE(mech != nullptr);
    const auto actor = std::static_pointer_cast<MCMechActor>(mech->Appearance);
    MCSpriteTree& tree = *actor->MechTree;
    const std::shared_ptr<MCMechWarrior> pilot = mech->GetPilot();
    Eye()->ChangeTarget(mech, true);
    constexpr float FrameSeconds = 1.0f / 15.0f;
    constexpr int32_t SettleFrames = 15;
    constexpr int32_t MostFrames = 1500;
    constexpr int32_t StillFrames = 15;
    constexpr int32_t SteadyFrames = 45;
    // The move, out and back along one line, and the metres measured: short of where braking claims the move's end and
    // fits its strides to it (ClaimLeastMetres, or two strides).
    constexpr float Metres = 300.0f;
    constexpr float UnmeasuredMetres = 100.0f;
    constexpr uint32_t RunParam = 1;
    // The slopes on the way change the original's own pace by 2 or 3 in a hundred; pacing by the ground made it 20 or more.
    constexpr float PaceTolerance = 0.05f;
    // The least a 1998 stride's planted foot slides, a share of the ground (every tree's 14% or more): with room.
    constexpr float LeastSlide = 0.1f;
    constexpr float TurnWay = 180.0f;
    float way = 10.0f;

    for (const bool run : {false, true})
    {
        for (const int stops : {1, 0})
        {
            MCTest::Scope scope(std::format("{}, HDStops {}", run ? "running" : "walking", stops));
            GHdStops = stops;
            GMechBraking = 1;

            for (int32_t frame = 0; frame < SettleFrames; ++frame)
            {
                MCTestGame::RunFrame(FrameSeconds);
            }

            const int32_t stride = run ? MCStopGesture::Run : MCStopGesture::Walk;
            const auto count = static_cast<float>(tree.Gestures[static_cast<size_t>(stride)].NumFrames);
            const std::optional<float> footMetres = MCDrawnStrideMetres(tree, stride);
            REQUIRE(footMetres.has_value());
            const double radians = way * MCMoverMath::DegreesToRadians;
            way += TurnWay;
            MCVector3D last = mech->GetPosition();
            const MCVector3D start = last;
            const float units = Metres * WorldUnitsPerMeter;
            pilot->OrderMoveToPoint(0, 1, MCOrderOrigin::Player,
                                    MCVector3D(last.X + static_cast<float>(std::cos(radians)) * units,
                                               last.Y + static_cast<float>(std::sin(radians)) * units, last.Z),
                                    -1, run ? RunParam : 0);
            float metres = 0.0f;
            float frames = 0.0f;
            int32_t steady = 0;
            int32_t drawnApart = 0;
            std::optional<float> lastLegs;
            int32_t still = 0;

            for (int32_t frame = 0; frame < MostFrames && still < StillFrames; ++frame)
            {
                MCTestGame::RunFrame(FrameSeconds);
                const MCVector3D at = mech->GetPosition();
                const float moved = std::hypot(at.X - last.X, at.Y - last.Y) * MetersPerWorldUnit;
                last = at;
                // The legs as drawn: the stride drawn on's frame and how far into it, else the mech's own frame.
                const bool drawnOn = actor->DrawnStride.has_value();
                const float legs = drawnOn ? actor->DrawnStride->Frame[MCMechPart::Legs]
                                           : static_cast<float>(actor->CurrentFrame[MCMechPart::Legs]);
                const bool measured =
                    std::hypot(at.X - start.X, at.Y - start.Y) * MetersPerWorldUnit < Metres - UnmeasuredMetres;
                const bool striding = measured && actor->CurrentGesture == stride && !actor->InTransition &&
                                      actor->DrawnGesture() == stride;

                if (striding && lastLegs.has_value())
                {
                    const float step = std::fmod(legs - *lastLegs + count, count);
                    frames += step;
                    metres += moved;
                    ++steady;
                    drawnApart += drawnOn ? 1 : 0;
                }

                lastLegs = striding ? std::optional(legs) : std::nullopt;
                still = actor->CurrentGesture == MCStopGesture::Stand && !actor->InTransition ? still + 1 : 0;
            }

            REQUIRE(still == StillFrames);
            REQUIRE(steady >= SteadyFrames);
            const float paced = frames * *footMetres / metres;
            const MCGestureData& data = tree.Gestures[static_cast<size_t>(stride)];
            const float own = std::fabs(data.FrameRate) * metres / data.StartVelocity;
            std::cout << std::format("  {}, HDStops {}: {:.1f} frames over {:.1f} metres, {:.1f} at the gesture's own "
                                     "rate, {:.3f} of the art's pace\n",
                                     run ? "running" : "walking", stops, frames, metres, own, paced);
            // Walking on, the mech's own frames are what's drawn.
            CHECK_EQ(drawnApart, 0);
            CHECK(std::fabs(frames / own - 1.0f) < PaceTolerance);
            CHECK(paced < 1.0f - LeastSlide);
            CHECK(!actor->DrawnStride.has_value());
        }
    }

    GHdStops = 0;
    GMechBraking = 0;
}

/// <summary>
/// With HDStops a mech whose move is held up mid-stride (its path paused, as a unit in its way pauses it) holds its
/// stride as drawn while it stands, then goes on from it: mission 1's mech walks or runs 120 metres, paused in the middle
/// of a stride for a second, or five (it settles to standing; from a run, too far to step in place, it drops to standing
/// as the original, rather than walk on the spot), then going on as it was, or ordered to run or walk on, or to walk just 15
/// metres more, braking (MechBraking). Held, its legs stay at the frame they stopped on while it stands still and go on
/// with it; they never jump: from frame to frame a frame or two on, or on to the next gesture through the art between
/// them (walk to run, run to walk, the stop), the way the mech's own go, but for that drop; they hand back to its own
/// gestures once in step; and it stands still at its move's end, drawn as it plays. Without, it drops to standing as
/// the original.
/// </summary>
TEST_CASE_ISOLATED("game: with HDStops a mech held up mid-stride holds its stride, then walks on from it")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    REQUIRE(MCTestGame::StartMission(1));
    const auto mech = std::static_pointer_cast<MCBattleMech>(GetMoverFromPartId(0x200));
    REQUIRE(mech != nullptr);
    const auto actor = std::static_pointer_cast<MCMechActor>(mech->Appearance);
    MCSpriteTree& tree = *actor->MechTree;
    Eye()->ChangeTarget(mech, true);
    constexpr int32_t Second = 15;
    constexpr int32_t Settled = 75;
    constexpr float BrakingMetres = 15.0f;
    // A frame's step, and those a stride drawn on closes in by.
    constexpr int32_t MostJump = 2;
    const std::vector<HoldUp> holds = {
        {"walking, a second", false, Second},
        {"walking, five seconds", false, Settled},
        {"running, five seconds", true, Settled},
        {"running, a second, on walking", true, Second, false, 120.0f},
        {"walking, a second, on running", false, Second, true, 120.0f},
        {"walking, a second, on 15 metres braking", false, Second, false, BrakingMetres, true},
    };

    // The gestures the drawn legs go from one to the next by: the tree's art between them (settling, a start and a walk
    // speeding up back the way they came), or straight on without it.
    const auto byArt = [&](int32_t from, int32_t to)
    {
        using namespace MCStopGesture;
        static constexpr std::array<std::pair<int32_t, int32_t>, 10> Art = {{{Stand, StandToWalk},
                                                                             {StandToWalk, Walk},
                                                                             {Walk, WalkToStand},
                                                                             {WalkToStand, Stand},
                                                                             {Walk, WalkToRun},
                                                                             {WalkToRun, Run},
                                                                             {Run, RunToWalk},
                                                                             {RunToWalk, Walk},
                                                                             {StandToWalk, Stand},
                                                                             {WalkToRun, Walk}}};
        return std::ranges::find(Art, std::pair{from, to}) != Art.end() ||
               (from == Walk && to == Stand && !MCHasGestureArt(tree, WalkToStand)) ||
               (from == Run && to == Walk && !MCHasGestureArt(tree, RunToWalk)) ||
               (from == Walk && to == Run && !MCHasGestureArt(tree, WalkToRun));
    };

    float way = 10.0f;

    for (const HoldUp& hold : holds)
    {
        for (const int stops : {1, 0})
        {
            MCTest::Scope scope(std::format("{}, HDStops {}", hold.Name, stops));
            GHdStops = stops;
            GMechBraking = hold.Braking ? 1 : 0;
            int32_t paused = -1;
            const std::vector<HeldFrame> frames = MoveHeldUp(hold, way, paused);
            way += 180.0f;
            const auto pause = frames.begin() + paused;
            const auto heldFrames = std::ranges::count_if(frames, &HeldFrame::Held);
            std::string drawn;

            for (auto f = pause; f != frames.end(); ++f)
            {
                if (f == pause || f->DrawnGesture != (f - 1)->DrawnGesture || f->Held != (f - 1)->Held)
                {
                    drawn += std::format(" {}{}@{}", f->Held ? "" : "=", f->DrawnGesture, f->DrawnFrame);
                }
            }

            std::cout << std::format("  {}, HDStops {}: held {} frames, drawn{}\n", hold.Name, stops, heldFrames,
                                     drawn);

            // Stopped dead, as the original stops it.
            const auto stood =
                std::find_if(pause, frames.end(), [](const HeldFrame& f) { return f.Gesture == MCStopGesture::Stand; });
            REQUIRE(stood != frames.end());
            CHECK(std::distance(pause, stood) <= MostJump);
            CHECK(!frames.back().Held);

            if (stops == 0)
            {
                CHECK(heldFrames == 0);
                continue;
            }

            // Held at the frame its legs stopped on, and still while the mech is, but settling.
            const int32_t stride = hold.Run ? MCStopGesture::Run : MCStopGesture::Walk;
            const auto strideFrames = static_cast<int32_t>(tree.Gestures[stride].NumFrames);
            CHECK(stood->Held);
            CHECK(stood->DrawnGesture == stride);
            CHECK((stood->DrawnFrame - (pause - 1)->DrawnFrame + strideFrames) % strideFrames <= MostJump);

            for (auto f = pause + 1; f != frames.end(); ++f)
            {
                const auto prev = f - 1;

                if (!f->Held && !prev->Held)
                {
                    continue;
                }

                MCTest::Scope at(std::format("frame {}", std::distance(frames.begin(), f)));

                if (f->DrawnGesture != prev->DrawnGesture)
                {
                    // Or dropped to standing as the original stops, the mech standing still, from too far to settle.
                    const bool dropped = !f->Held && f->Gesture == MCStopGesture::Stand && f->Still && !prev->Near;
                    CHECK((byArt(prev->DrawnGesture, f->DrawnGesture) || dropped));
                    continue;
                }

                const auto count = static_cast<int32_t>(tree.Gestures[f->DrawnGesture].NumFrames);
                const int32_t step = (f->DrawnFrame - prev->DrawnFrame + count) % count;
                CHECK(std::min(step, count - step) <= MostJump);

                if (f->Still && prev->Held && f->Mode == MCDrawnMode::Held && prev->Mode == MCDrawnMode::Held)
                {
                    CHECK(step == 0);
                }
            }

            const auto played = [&](int32_t gesture)
            {
                return std::ranges::any_of(frames,
                                           [&](const HeldFrame& f) { return f.Held && f.DrawnGesture == gesture; });
            };

            if (hold.PausedFrames == Settled)
            {
                // Settled to standing while it waited, through its stop; too far from it to step there in place, dropped
                // once held as long as a stride is (from a run).
                const auto settled = std::find_if(stood, pause + Settled, [](const HeldFrame& f) { return !f.Held; });
                CHECK(settled != pause + Settled);
                CHECK(stood->Near == !hold.Run);
                CHECK(played(MCStopGesture::WalkToStand) ==
                      (MCHasGestureArt(tree, MCStopGesture::WalkToStand) && stood->Near));

                if (!stood->Near)
                {
                    CHECK(std::distance(stood, settled) >= static_cast<int32_t>(HoldMostSeconds * Second));
                }
            }

            if (hold.Run && hold.OnRunning == false)
            {
                CHECK(played(MCStopGesture::RunToWalk) == MCHasGestureArt(tree, MCStopGesture::RunToWalk));
            }

            if (!hold.Run && hold.OnRunning == true)
            {
                CHECK(played(MCStopGesture::WalkToRun) == MCHasGestureArt(tree, MCStopGesture::WalkToRun));
            }
        }
    }

    GHdStops = 0;
    GMechBraking = 0;
}

TEST_CASE_ISOLATED(
    "game: a sensor contact's blip shows each pose of its art in turn, 15 a second, at 15 or 60 frames a "
    "second (OB-188)")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    REQUIRE(MCTestGame::StartMission(1));
    const auto mech = std::static_pointer_cast<MCBattleMech>(GetMoverFromPartId(0x200));
    REQUIRE(mech != nullptr);
    const std::span<uint8_t> shape = SensorBlipShape(mech->GetTonnage());
    const int32_t poses = VfxShapeCount(shape);
    REQUIRE(poses > 1);
    const float keptFrameLength = FrameLength;
    constexpr int32_t Seconds = 4;
    constexpr auto PosesPlayed = static_cast<int32_t>(SensorBlipPosesPerSecond) * Seconds;

    for (const int32_t rate : {15, 60})
    {
        FrameLength = 1.0f / static_cast<float>(rate);
        mech->BlipFrame = 0;
        mech->BlipTime = 0.0f;
        int32_t moved = 0;
        int32_t most = 0;
        int32_t last = 0;

        for (int32_t frame = 0; frame < rate * Seconds; ++frame)
        {
            // The pose drawn: where the blip stands, round to the first again past the art's last.
            const int32_t pose = mech->BlipFrame % poses;
            const int32_t step = (pose - last + poses) % poses;
            moved += step;
            most = std::max(most, step);
            last = pose;
            mech->RenderSensorBlip(shape);
        }

        CHECK(std::abs(moved - PosesPlayed) <= 1);
        CHECK_EQ(most, 1);
    }

    FrameLength = keptFrameLength;
}

/// <summary>
/// With HDStops a multiplayer guest holds the stride of a mech held up mid-move, not of one at its move's end: the
/// server sends each mover's next cells (up to four, its own first), ever fewer as it closes on its move's end, then its
/// own cell alone; a mover held up (its path paused) sends its own cell straight after a full chunk. The guest takes the
/// move as held up while the latest chunk with a cell to go was full, and as there once one showed the end; a chunk of
/// its own cell alone keeps the last word. A mech yet to move isn't held up. A server that says so in a
/// chunk with room left (MCChunkWord) is taken at its word: a mech held up in its move's last cells is sent its own cell
/// with the move going on, and a chunk ending at a leg's end before the next leg is planned goes on too (the guest's
/// mech once stood there, or braked to a halt the host's never made); its own cell where the move ends is there.
/// </summary>
TEST_CASE_ISOLATED("game: a multiplayer guest takes a mech's move as going on when the server's moves stop short, and "
                   "as ending where they count down to (held strides let go)")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    REQUIRE(MCTestGame::StartMission(1));
    const auto mech = std::static_pointer_cast<MCBattleMech>(GetMoverFromPartId(0x200));
    REQUIRE(mech != nullptr);
    // A guest's game: a multiplayer game that isn't the server.
    MCGameContext::Current().SetMultiPlayer(std::make_shared<MCMultiPlayer>());
    REQUIRE(MultiPlayer()->IsServer == 0);

    // Whether the guest takes the move as going on past the server's chunk of <cells> cells on east, from <from> cells
    // east of the mech's own: held up (HDStops), and so not ending there.
    constexpr int32_t East = 2;
    const auto goesOn = [&](int32_t cells, int32_t from, MCChunkWord word = MCChunkWord::None)
    {
        MCMoveChunk chunk;
        chunk.Build(*mech);
        chunk.Word = word;
        const int32_t column = chunk.StepPos[0][1] * MapCellDim + chunk.StepPos[0][3] + from;
        chunk.StepPos[0][1] = column / MapCellDim;
        chunk.StepPos[0][3] = column % MapCellDim;
        chunk.NumSteps = cells;
        chunk.StepRelPos.fill(East);
        chunk.Pack(*mech);
        mech->HandleMoveChunk(chunk.Data);
        REQUIRE(mech->MoveChunk.NumSteps == cells);
        return mech->MoveHeldUp();
    };

    constexpr int32_t Full = MCMoveChunk::MaxSteps;
    CHECK(!mech->MoveHeldUp());
    CHECK(!goesOn(1, 0));

    // Moving on, then held up: its own cell straight after a full chunk, for as long as it waits.
    CHECK(goesOn(Full, 0));
    CHECK(goesOn(1, 1));
    CHECK(goesOn(1, 1));

    // Going on, then counting down to the move's end (three cells east), and there: past a chunk of the step being
    // walked into (a leg's end) or of the cell it stands in.
    CHECK(goesOn(Full, 0));
    CHECK(!goesOn(3, 1));
    CHECK(!goesOn(1, 2));
    CHECK(!goesOn(2, 2));
    CHECK(!goesOn(1, 3));

    // A move shorter than a chunk from the start, there; then a long move again, its end not shown.
    CHECK(!goesOn(2, 0));
    CHECK(!goesOn(1, 1));
    CHECK(goesOn(Full, 1));

    // The server's word. Counting down to the end, then held up in the last cells: its own cell, going on; walking on,
    // the end shown again.
    constexpr MCChunkWord EndsHere = MCChunkWord::EndsHere;
    constexpr MCChunkWord GoesOn = MCChunkWord::GoesOn;
    CHECK(!goesOn(3, 1, EndsHere));
    CHECK(goesOn(1, 2, GoesOn));
    CHECK(!goesOn(2, 2, EndsHere));

    // A leg's last cells before the next leg is planned: going on, then the next leg's cells.
    CHECK(goesOn(Full, 0));
    CHECK(goesOn(3, 1, GoesOn));
    CHECK(goesOn(1, 3, GoesOn));
    CHECK(goesOn(Full, 3));

    // Stopped short of what was shown: its own cell, where the move ends.
    CHECK(!goesOn(1, 1, EndsHere));

    MCGameContext::Current().SetMultiPlayer(nullptr);
}

/// <summary>
/// The server's chunk with room left says whether the mech's move ends at its last step or goes on past it
/// (MCChunkWord): mission 1's mech walking a short move is sent ever fewer cells, each ending the move, then its own
/// cell where it stands; held up on the way (its path paused, as for a unit in its way), mid-move or in its last cells,
/// its own cell with the move going on, and the server sends again early once it walks on (MCMoveChunk::AwaitsMore);
/// with a way point queued after it, or a next leg of a long move not planned yet, the chunks ending at the path's end
/// go on. A full chunk says nothing (it shows the move going on).
/// </summary>
TEST_CASE_ISOLATED("game: a server's move chunk with room left says whether the mech's move ends at its last cell or "
                   "goes on past it")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    REQUIRE(MCTestGame::StartMission(1));
    const auto mech = std::static_pointer_cast<MCBattleMech>(GetMoverFromPartId(0x200));
    REQUIRE(mech != nullptr);
    const std::shared_ptr<MCMechWarrior> pilot = mech->GetPilot();
    const MCMoveChunk& chunk = mech->MoveChunk;
    constexpr float FrameSeconds = 1.0f / 15.0f;
    constexpr int32_t SettleFrames = 15;
    constexpr int32_t MostFrames = 900;
    constexpr int32_t Full = MCMoveChunk::MaxSteps;

    for (int32_t frame = 0; frame < SettleFrames; ++frame)
    {
        MCTestGame::RunFrame(FrameSeconds);
    }

    const auto orderMove = [&](float metres)
    {
        const MCVector3D from = mech->GetPosition();
        pilot->OrderMoveToPoint(0, 1, MCOrderOrigin::Player,
                                MCVector3D(from.X + metres * WorldUnitsPerMeter, from.Y, from.Z), -1, 0);
    };

    // Held up for a moment (its path paused, as for a unit in its way): its own cell, the move going on; walking on,
    // the server has more to send.
    const auto heldUp = [&]
    {
        pilot->PausePath();
        mech->BuildMoveChunk();
        CHECK_EQ(chunk.NumSteps, 1);
        CHECK(chunk.Word == MCChunkWord::GoesOn);
        CHECK(!chunk.AwaitsMore(*pilot));
        pilot->ResumePath();
        CHECK(chunk.AwaitsMore(*pilot));
        mech->BuildMoveChunk();
    };

    // A short move, held up once mid-move and once in its last cells.
    constexpr float ShortMetres = 60.0f;
    orderMove(ShortMetres);
    bool heldMidMove = false;
    bool heldNearEnd = false;
    int32_t endsHere = 0;
    int32_t frame = 0;

    for (; frame < MostFrames; ++frame)
    {
        MCTestGame::RunFrame(FrameSeconds);
        mech->BuildMoveChunk();

        if (chunk.NumSteps == Full)
        {
            CHECK(chunk.Word == MCChunkWord::None);

            if (!heldMidMove)
            {
                heldUp();
                CHECK_EQ(chunk.NumSteps, Full);
                heldMidMove = true;
            }

            continue;
        }

        if (!heldMidMove)
        {
            continue;
        }

        CHECK(chunk.Word == MCChunkWord::EndsHere);
        endsHere++;

        if (chunk.NumSteps > 1 && !heldNearEnd)
        {
            heldUp();
            CHECK(chunk.Word == MCChunkWord::EndsHere);
            heldNearEnd = true;
        }

        if (pilot->GetMovePath().NumSteps == 0)
        {
            break;
        }
    }

    CHECK(heldMidMove);
    CHECK(heldNearEnd);
    CHECK(endsHere > 1);
    REQUIRE(frame < MostFrames);
    CHECK_EQ(chunk.NumSteps, 1);
    CHECK(chunk.Word == MCChunkWord::EndsHere);

    // Two way points queued (the first starts at once): the chunks ending at the first's path's end go on; the queue
    // cleared, they end there.
    const auto wayPoint = [&](float metres)
    {
        const MCVector3D from = mech->GetPosition();
        MCTacticalOrder order;
        order.Reset(MCOrderOrigin::Player, MCTacticalOrderCode::MoveToPoint, 0);
        order.SetWayPoint(0, MCVector3D(from.X + metres * WorldUnitsPerMeter, from.Y, from.Z));
        order.Pack();
        return order;
    };

    REQUIRE_EQ(pilot->AddQueuedTacOrder(wayPoint(-ShortMetres)), 0);
    REQUIRE_EQ(pilot->AddQueuedTacOrder(wayPoint(-2.0f * ShortMetres)), 0);
    bool endInView = false;

    for (frame = 0; frame < MostFrames && !endInView; ++frame)
    {
        MCTestGame::RunFrame(FrameSeconds);
        mech->BuildMoveChunk();
        endInView = chunk.NumSteps > 1 && chunk.NumSteps < Full;
    }

    REQUIRE(endInView);
    CHECK(chunk.Word == MCChunkWord::GoesOn);
    pilot->ClearTacOrderQueue();
    mech->BuildMoveChunk();
    CHECK(chunk.Word == MCChunkWord::EndsHere);

    // The last cells of a long move's leg, its next leg not planned yet.
    MCMoveOrders& orders = pilot->MoveOrders;
    MCMovePath& path = *orders.Path[0];
    const int8_t keptType = orders.PathType;
    const int8_t keptLegs = orders.NumGlobalSteps;
    const int32_t keptLeg = path.GlobalStep;
    orders.PathType = 2;
    orders.NumGlobalSteps = 2;
    path.GlobalStep = 0;
    orders.Path[1]->NumStepsWhenNotPaused = 0;
    mech->BuildMoveChunk();
    CHECK(chunk.Word == MCChunkWord::GoesOn);
    path.GlobalStep = 1;
    mech->BuildMoveChunk();
    CHECK(chunk.Word == MCChunkWord::EndsHere);
    orders.PathType = keptType;
    orders.NumGlobalSteps = keptLegs;
    path.GlobalStep = keptLeg;
}

namespace
{
    /// <summary>
    /// A VFX shape table listing <paramref name="held"/> 1x1 frames it holds, then <paramref name="missing"/> it doesn't
    /// (their directory entries at the table's end, as the retail Hollander's fall back from a run has them).
    /// </summary>
    std::vector<uint8_t> TableWithMissingFrames(int32_t held, int32_t missing)
    {
        std::vector<uint8_t> table = {'1', '.', '1', '0'};
        const auto put = [&table](int32_t value)
        {
            for (int32_t byte = 0; byte < 4; ++byte)
            {
                table.push_back(static_cast<uint8_t>(static_cast<uint32_t>(value) >> (8 * byte)));
            }
        };

        constexpr int32_t DirectoryAt = 8;
        constexpr int32_t EntryBytes = 8;
        constexpr int32_t HeaderBytes = 0x18;
        constexpr int32_t OnePixelOneRow = (1 << 16) | 1;
        // One pixel of colour 0x40, then the row's end.
        constexpr std::array<uint8_t, 3> Row = {3, 0x40, 0};
        const int32_t count = held + missing;
        const int32_t end = DirectoryAt + EntryBytes * count + held * (HeaderBytes + static_cast<int32_t>(Row.size()));
        put(count);

        for (int32_t frame = 0; frame < count; ++frame)
        {
            put(frame < held
                    ? DirectoryAt + EntryBytes * count + frame * (HeaderBytes + static_cast<int32_t>(Row.size()))
                    : end);
            put(0);
        }

        for (int32_t frame = 0; frame < held; ++frame)
        {
            for (const int32_t value : {OnePixelOneRow, 0, 0, 0, 0, 0})
            {
                put(value);
            }

            table.insert(table.end(), Row.begin(), Row.end());
        }

        return table;
    }

    /// <summary>
    /// An MCShape over a copy of <paramref name="table"/>, behind a mech gesture packet's 6-byte header when
    /// <paramref name="gestureHeader"/> (as the retail Hollander's are: legs, 23 frames).
    /// </summary>
    std::shared_ptr<MCShape> ShapeOf(std::span<const uint8_t> table, bool gestureHeader = false)
    {
        constexpr std::array<uint8_t, 6> Header = {0, 0, 0x17, 0, 0, 0};
        const size_t start = gestureHeader ? Header.size() : 0;
        MCRegisteredBlock block(start + table.size(), MCDataKind::Shapes);

        if (gestureHeader)
        {
            std::ranges::copy(Header, block.Bytes().begin());
        }

        std::ranges::copy(table, block.Bytes().begin() + static_cast<std::ptrdiff_t>(start));
        return std::make_shared<MCShape>(std::move(block), std::weak_ptr<MCAppearanceType>(), 0);
    }
}

/// <summary>
/// OB-190 (fixed): a frame its table lists but doesn't hold (its directory entry at the table's end) has no header to
/// read: it is no shape (MCVfxHasShape), has no size and draws nothing; an MCShape counts only the frames up to the last
/// it holds, so a gesture playing past it shows that one, and a table holding none counts none (no art).
/// </summary>
TEST_CASE("sprites: a frame its shape table lists but doesn't hold is no shape, and isn't counted")
{
    const std::vector<uint8_t> table = TableWithMissingFrames(1, 2);
    CHECK(VfxShapeCount(table) == 3);
    CHECK(MCVfxHasShape(table, 0));
    CHECK(!MCVfxHasShape(table, 1));
    CHECK(!MCVfxHasShape(table, 2));
    CHECK(!MCVfxHasShape(table, 3));
    CHECK(!MCVfxHasShape(table, -1));
    CHECK(VfxShapeBounds(table, 0) == ((1 << 16) | 1));
    CHECK(VfxShapeBounds(table, 1) == 0);
    CHECK(MCShapeFrameBounds(table, 1).Width <= 0.0f);
    CHECK(!MCAgShapeIsAlpha(table, 2));
    int32_t pixels = 0;
    VfxShapeVisit(table, 1, [&pixels](int32_t, int32_t, uint8_t) { ++pixels; });
    CHECK(pixels == 0);
    VfxShapeVisit(table, 0, [&pixels](int32_t, int32_t, uint8_t) { ++pixels; });
    CHECK(pixels == 1);

    const std::shared_ptr<MCShape> shape = ShapeOf(table);
    CHECK(VfxShapeCount(shape->FrameList()) == 1);
    CHECK(shape->HasArt());
    CHECK(MCClampShapeFrame(shape->FrameList(), 2) == 0);

    const std::shared_ptr<MCShape> behind = ShapeOf(table, true);
    CHECK(VfxShapeCount(behind->FrameList()) == 1);
    CHECK(behind->HasArt());

    // Holding none: a bare table is refused (its first frame at its end), one behind a gesture header (whose 6 bytes
    // the first frame's check counts) counts none.
    const std::vector<uint8_t> empty = TableWithMissingFrames(0, 23);
    const std::shared_ptr<MCShape> refused = ShapeOf(empty);
    CHECK(refused->FrameList().empty());
    CHECK(!refused->HasArt());
    const std::shared_ptr<MCShape> none = ShapeOf(empty, true);
    CHECK(!none->FrameList().empty());
    CHECK(VfxShapeCount(none->FrameList()) == 0);
    CHECK(!none->HasArt());
    CHECK(!MCVfxHasShape(none->FrameList(), 0));
    CHECK(VfxShapeCount({}) == 0);
}

/// <summary>
/// OB-190 (fixed): a mech part whose art lists frames it doesn't hold is drawn from the art nearest it that has frames:
/// the Hollander's fall back from a run (gesture 16, every part at every facing, none held) from its fall back from
/// standing (18), at the same rate as the fall it plays; the Atlas's right arm at one facing of its fall back from
/// standing (18) from a neighbouring facing. Every part of both falls has art at every facing, in both sprite sizes, and
/// every frame either plays is held by the table it is drawn from.
/// </summary>
TEST_CASE_ISOLATED("game: a mech part whose art lists frames it doesn't hold is drawn from the art nearest it")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    REQUIRE(MCTestGame::StartMission(1));
    constexpr int32_t BackFromRun = 16;
    constexpr int32_t BackFromStanding = 18;
    constexpr float FacingStep = 11.25f;
    constexpr float HalfTurn = 180.0f;

    for (const std::string_view name : {"hollander", "atlas"})
    {
        MCTest::Scope mech(name);
        const std::shared_ptr<MCSpriteTree> tree = MCTestGame::FindMechTree(name);
        REQUIRE(tree != nullptr);
        int32_t borrowed = 0;

        for (const int32_t gesture : {BackFromRun, BackFromStanding})
        {
            const auto frames = static_cast<int32_t>(tree->Gestures[gesture].NumFrames);

            for (const bool zoomedOut : {false, true})
            {
                for (int32_t part = 0; part < MechPartCount; ++part)
                {
                    for (float facing = -HalfTurn; facing < HalfTurn; facing += FacingStep)
                    {
                        MCTest::Scope scope(std::format("gesture {} zoomed out {} part {} facing {}", gesture,
                                                        zoomedOut, part, facing));
                        int32_t reverse = 0;
                        float rate = 0.0f;
                        const std::shared_ptr<MCShape> shape =
                            tree->GetGesture(gesture, part, facing, reverse, rate, zoomedOut);
                        REQUIRE(shape != nullptr);
                        CHECK(shape->HasArt());
                        CHECK(rate == std::abs(tree->Gestures[gesture].FrameRate));

                        for (int32_t frame = 0; frame < frames; ++frame)
                        {
                            CHECK(MCVfxHasShape(shape->FrameList(), MCClampShapeFrame(shape->FrameList(), frame)));
                        }

                        // Borrowed: not the shape at the gesture's own packet.
                        const std::optional<MCGesturePacket> own = tree->GesturePacket(gesture, part, facing);
                        REQUIRE(own.has_value());
                        const std::shared_ptr<MCShape> ownShape = tree->ShapeList[own->ListIndex].lock();
                        REQUIRE(ownShape != nullptr);

                        if (ownShape != shape)
                        {
                            CHECK(!ownShape->HasArt());
                            ++borrowed;

                            if (name == "hollander")
                            {
                                CHECK(gesture == BackFromRun);
                                int32_t standingReverse = 0;
                                float standingRate = 0.0f;
                                CHECK(tree->GetGesture(BackFromStanding, part, facing, standingReverse, standingRate,
                                                       zoomedOut) == shape);
                                CHECK(standingReverse == reverse);
                            }
                            else
                            {
                                CHECK(gesture == BackFromStanding);
                                CHECK(part == 3);
                            }
                        }
                        else if (name == "hollander")
                        {
                            CHECK(gesture != BackFromRun);
                        }
                    }
                }
            }
        }

        CHECK(borrowed > 0);
    }
}

namespace
{
    /// <summary>A mech whose mirrored parts run half a stride off the part they follow in a walk (FollowStride).</summary>
    struct HalfStrideMech
    {
        const char* Name;
        uint32_t Appearance;
        /// <summary>Whether it raises its guns in a walk or a run (the gun pose's art).</summary>
        bool GunPose;
    };

    constexpr uint32_t CenturionAppearance = 0x0100000F;

    /// <summary>All of the game's.</summary>
    constexpr std::array<HalfStrideMech, 9> HalfStrideMechs = {{{"Thor", 0x01000001, true},
                                                                {"Awesome", 0x01000003, false},
                                                                {"Hunchback", 0x01000009, true},
                                                                {"Centurion", CenturionAppearance, true},
                                                                {"Hollander II", 0x010001AA, true},
                                                                {"Nova Cat", 0x01000394, false},
                                                                {"Shadow Cat", 0x01000397, false},
                                                                {"Fire Falcon", 0x0100039A, false},
                                                                {"Bushwacker", 0x010003A0, false}}};

    /// <summary>A place in mission 1 on open ground, and the facings a mech is sent off there at: its way has its art
    /// mirrored from the first, and not from the second.</summary>
    constexpr float OpenGroundX = -2600.0f;
    constexpr float OpenGroundY = 2600.0f;
    constexpr float MirroredFacing = 132.0f;
    constexpr float OwnFacing = -100.0f;

    /// <summary>Draws <paramref name="mech"/> as the mech of <paramref name="appearance"/>.</summary>
    std::shared_ptr<MCMechActor> DrawnAs(const std::shared_ptr<MCBattleMech>& mech, uint32_t appearance)
    {
        const std::shared_ptr<MCAppearanceType> tree = AppearanceTypeList().GetAppearance(appearance);
        REQUIRE(tree != nullptr);
        const auto actor = std::make_shared<MCMechActor>();
        REQUIRE_EQ(actor->Init(tree, mech), 0);
        mech->Appearance = actor;
        return actor;
    }

    /// <summary>Sends <paramref name="mech"/> off from the open ground facing <paramref name="facing"/>, running or
    /// walking, the camera on it (Render's stride rule steps only what's drawn).</summary>
    void SendOff(const std::shared_ptr<MCBattleMech>& mech, float facing, bool run)
    {
        constexpr float Way = 1000.0f;
        MCVector3D place(OpenGroundX, OpenGroundY, 0.0f);
        place.Z = MCTerrain::GetTerrainElevation(place);
        mech->GetPilot()->ClearMoveOrders();
        mech->SetPosition(place);
        MCTestGame::FaceMech(*mech, facing);
        Eye()->ChangeTarget(mech, true);
        const MCFrameOfRef frame = mech->GetFrame();
        MCVector3D goal = mech->GetPosition();
        goal.X += frame.J.X * Way;
        goal.Y += frame.J.Y * Way;
        mech->GetPilot()->OrderMoveToPoint(0, 1, MCOrderOrigin::Player, goal, -1, run ? 1 : 0);
    }

    /// <summary>The pixels <paramref name="actor"/>'s parts are drawn on by the elements made from the
    /// <paramref name="from"/>th on, each from the mech's place.</summary>
    MCMechParts<std::vector<std::pair<int32_t, int32_t>>> PartPixels(const MCMechActor& actor, size_t from)
    {
        constexpr int32_t Side = 300;
        constexpr int32_t Middle = Side / 2;
        constexpr uint8_t Clear = 255;
        MCMechParts<std::vector<std::pair<int32_t, int32_t>>> pixels;

        ForEachPartElement(actor, from,
                           [&](int32_t part, const MCVfxElement& element)
                           {
                               const std::shared_ptr<MCWindow> window = MCWindow::Make(Side, Side);
                               std::ranges::fill(window->Bytes(), Clear);
                               VfxShapeDraw(MCPane::Over(window), element.ShapeTable, element.FrameNum, Middle, Middle);
                               const int32_t right = element.X - static_cast<int32_t>(std::floor(actor.ScreenPos.X));
                               const int32_t down = element.Y - static_cast<int32_t>(std::floor(actor.ScreenPos.Y));

                               for (int32_t y = 0; y < Side; ++y)
                               {
                                   for (int32_t x = 0; x < Side; ++x)
                                   {
                                       if (window->Bytes()[static_cast<size_t>(y * Side + x)] != Clear)
                                       {
                                           const int32_t across = element.Reverse != 0 ? Middle - x : x - Middle;
                                           pixels[part].emplace_back(across + right, y - Middle + down);
                                       }
                                   }
                               }
                           });

        return pixels;
    }

    /// <summary>The gap between <paramref name="part"/> and the nearest of the others, in pixels.</summary>
    int32_t GapOf(const MCMechParts<std::vector<std::pair<int32_t, int32_t>>>& pixels, MCMechPart part)
    {
        constexpr int32_t Most = 20;
        std::set<std::pair<int32_t, int32_t>> others;

        for (int32_t other = 0; other < MechPartCount; ++other)
        {
            // An arm hangs on the body, not on the other arm.
            if (other != static_cast<int32_t>(part) && other != static_cast<int32_t>(MCMechPart::RightArm) &&
                other != static_cast<int32_t>(MCMechPart::LeftArm))
            {
                others.insert(pixels[other].begin(), pixels[other].end());
            }
        }

        for (int32_t reach = 1; reach < Most; ++reach)
        {
            for (const auto& [x, y] : pixels[part])
            {
                for (int32_t by = -reach; by <= reach; ++by)
                {
                    if (others.contains({x + by, y - reach}) || others.contains({x + by, y + reach}) ||
                        others.contains({x - reach, y + by}) || others.contains({x + reach, y + by}) ||
                        others.contains({x, y}))
                    {
                        return reach - 1;
                    }
                }
            }
        }

        return Most;
    }

    /// <summary>A frame's palette indices round its hot spot, the middle of a square (<see cref="Clear"/>: nothing drawn).</summary>
    struct ArtGrid
    {
        static constexpr int32_t Side = 300;
        static constexpr int32_t Middle = Side / 2;
        static constexpr uint8_t Clear = 255;

        ArtGrid(std::span<const uint8_t> table, int32_t frame) : Window(MCWindow::Make(Side, Side))
        {
            std::ranges::fill(Window->Bytes(), Clear);
            VfxShapeDraw(MCPane::Over(Window), table, frame, Middle, Middle);
        }

        uint8_t At(int32_t right, int32_t down) const
        {
            const int32_t x = Middle + right;
            const int32_t y = Middle + down;
            return x >= 0 && x < Side && y >= 0 && y < Side ? Window->Bytes()[static_cast<size_t>(y * Side + x)]
                                                            : Clear;
        }

        std::shared_ptr<MCWindow> Window;
    };

    /// <summary>
    /// How far, in pixels (the further of across and down), <paramref name="part"/>, as drawn from the mech's place
    /// (<paramref name="right"/>, <paramref name="down"/>), is from where it looks most like
    /// <paramref name="other"/>, the other side's art, mirrored there as the other parts are.
    /// </summary>
    int32_t PartOff(const ArtGrid& part, int32_t right, int32_t down, const ArtGrid& other)
    {
        constexpr int32_t Reach = 6;
        // Standing, where every part is right, a mirrored one is a pixel right of its own.
        constexpr int32_t MirrorRight = 1;
        constexpr float Unlike = 37.0f;
        constexpr float Overlap = 0.3f;
        const std::span<const MCVfxRgb> colors = GamePalette().Colors();
        float best = -1.0f;
        int32_t off = 0;

        for (int32_t dy = -Reach; dy <= Reach; ++dy)
        {
            for (int32_t dx = -Reach; dx <= Reach; ++dx)
            {
                float like = 0.0f;

                for (int32_t y = -ArtGrid::Middle; y < ArtGrid::Middle; ++y)
                {
                    for (int32_t x = -ArtGrid::Middle; x < ArtGrid::Middle; ++x)
                    {
                        const uint8_t own = part.At(x, y);

                        if (own == ArtGrid::Clear)
                        {
                            continue;
                        }

                        const uint8_t theirs = other.At(-(x + right + dx + MirrorRight), y + down + dy);

                        if (theirs != ArtGrid::Clear)
                        {
                            const MCVfxRgb& a = colors[own];
                            const MCVfxRgb& b = colors[theirs];
                            const auto apart =
                                static_cast<float>(std::abs(a.R - b.R) + std::abs(a.G - b.G) + std::abs(a.B - b.B));
                            like += Overlap + std::max(0.0f, 1.0f - apart / Unlike);
                        }
                    }
                }

                if (like > best)
                {
                    best = like;
                    off = std::max(std::abs(dx), std::abs(dy));
                }
            }
        }

        return off;
    }
}

/// <summary>
/// OB-299 (fixed): each mech whose mirrored parts run half a stride off in a walk limps with all its parts on one frame
/// the way its art is mirrored too, no arm or leg comes away from the body, its far arm stays behind it, and its
/// shoulders are where the other side's art has them. OB-301 (fixed): the Centurion, whose arms have its body drawn in
/// them, is drawn with one body.
/// </summary>
TEST_CASE_ISOLATED("game: a mech limping the way its art is mirrored keeps its parts in step and together")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    // The Hunchback's arm stands that far off its body in the art itself.
    constexpr int32_t MostGap = 2;
    // How far a mech's parts may be off the other side's on average, in pixels, looked at every few frames.
    constexpr float MostOff = 2.0f;
    constexpr int32_t ComparedFrameStep = 4;
    constexpr float FrameSeconds = 1.0f / 15.0f;
    REQUIRE(MCTestGame::StartMission(1));
    const auto mech = std::static_pointer_cast<MCBattleMech>(GetMoverFromPartId(0x200));
    REQUIRE(mech != nullptr);
    mech->GetPilot()->ClearMoveOrders();
    Eye()->ChangeTarget(mech, true);

    for (const HalfStrideMech& kind : HalfStrideMechs)
    {
        const std::shared_ptr<MCMechActor> actor = DrawnAs(mech, kind.Appearance);

        int32_t pixelsOff = 0;
        int32_t compared = 0;

        // Across the screen to its left, where the art is mirrored.
        for (const float facing : {-150.0f, -100.0f, -60.0f, -30.0f})
        {
            MCTest::Scope scope(std::format("{} facing {}", kind.Name, facing));
            MCTestGame::FaceMech(*mech, facing);
            mech->TorsoRotation = 0.0f;
            MCTestGame::RunFrame(FrameSeconds);
            actor->CurrentGesture = MCLimpGesture;
            const auto frames = static_cast<int32_t>(actor->MechTree->Gestures[MCLimpGesture].NumFrames);
            REQUIRE(frames > 0);

            for (int32_t frame = 0; frame < frames; ++frame)
            {
                for (int32_t part = 0; part < MechPartCount; ++part)
                {
                    actor->CurrentFrame[part] = frame;
                }

                const size_t drawnFrom = ElementList().MadeCount();
                actor->Render(0);
                CHECK(actor->Reverse[MCMechPart::Legs] != 0);

                for (int32_t part = 0; part < MechPartCount; ++part)
                {
                    CHECK_EQ(actor->CurrentFrame[part], frame);
                }

                // The far arm behind the body: parts at one depth are drawn in the parts' order.
                CHECK_EQ(actor->PartOrder[1], MCMechPart::LeftArm);
                const bool bodyInArms = kind.Appearance == CenturionAppearance;
                MCMechParts<const MCVfxElement*> drawn{};
                ForEachPartElement(*actor, drawnFrom,
                                   [&](int32_t part, const MCVfxElement& element) { drawn[part] = &element; });
                REQUIRE(drawn[MCMechPart::Legs] != nullptr);
                REQUIRE(drawn[MCMechPart::RightArm] != nullptr);
                REQUIRE(drawn[MCMechPart::LeftArm] != nullptr);
                CHECK_EQ(drawn[MCMechPart::Torso] == nullptr, bodyInArms);

                for (int32_t part = 0; part < MechPartCount; ++part)
                {
                    CHECK(drawn[part] == nullptr || drawn[part]->Depth == drawn[MCMechPart::Legs]->Depth);
                }

                if (bodyInArms)
                {
                    CHECK_EQ(drawn[MCMechPart::RightArm]->X, drawn[MCMechPart::LeftArm]->X);
                    CHECK_EQ(drawn[MCMechPart::RightArm]->Y, drawn[MCMechPart::LeftArm]->Y);
                }
                else if (frame % ComparedFrameStep == 0)
                {
                    // The parts that aren't mirrored against the other side's, as the mirrored ones have it: a torso of its
                    // own, else each arm (with a torso of its own, its arms twist as it does).
                    const bool torsoItself = drawn[MCMechPart::Torso]->Reverse == 0;

                    for (const MCMechPart part : {MCMechPart::Torso, MCMechPart::RightArm, MCMechPart::LeftArm})
                    {
                        if ((part == MCMechPart::Torso) != torsoItself)
                        {
                            continue;
                        }

                        CHECK_EQ(drawn[part]->Reverse, 0);
                        const int32_t otherTreePart = torsoItself ? 1 : part == MCMechPart::RightArm ? 3 : 2;
                        int32_t reverse = 0;
                        float frameRate = 0.0f;
                        const std::shared_ptr<MCShape> other = actor->MechTree->GetGesture(
                            MCLimpGesture, otherTreePart, -actor->TorsoFacing(*mech), reverse, frameRate, true);
                        REQUIRE(other != nullptr);
                        const MCVfxElement& own = *drawn[part];
                        pixelsOff += PartOff(ArtGrid(own.ShapeTable, own.FrameNum),
                                             own.X - static_cast<int32_t>(std::floor(actor->ScreenPos.X)),
                                             own.Y - static_cast<int32_t>(std::floor(actor->ScreenPos.Y)),
                                             ArtGrid(other->FrameList(), frame));
                        ++compared;
                    }
                }

                const auto pixels = PartPixels(*actor, drawnFrom);

                for (const MCMechPart part : {MCMechPart::Legs, MCMechPart::RightArm, MCMechPart::LeftArm})
                {
                    REQUIRE(!pixels[part].empty());
                    CHECK(bodyInArms || GapOf(pixels, part) <= MostGap);
                }
            }

            actor->CurrentGesture = MCStopGesture::Stand;
        }

        if (compared > 0)
        {
            MCTest::Scope scope(std::format("{}'s parts {} pixels off over {}", kind.Name, pixelsOff, compared));
            CHECK(static_cast<float>(pixelsOff) <= MostOff * static_cast<float>(compared));
        }
    }
}

/// <summary>
/// Port-only (HDTurns): where a gesture's two legs do different things (a limp, a start, a stop), no mech's legs are
/// drawn as the turn middle toward a mirrored facing, which is made of two different steps and lacks much of a leg; they
/// are between the other facings, and toward a mirrored one in an even stride.
/// </summary>
TEST_CASE_ISOLATED("game: a mech's legs turning past straight ahead keep both legs whole")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    constexpr float JustLeftOfAhead = -15.0f;
    constexpr float JustLeftOfBack = -175.0f;
    constexpr float BetweenOthers = -60.0f;
    REQUIRE(MCTestGame::StartMission(1));
    const auto mech = std::static_pointer_cast<MCBattleMech>(GetMoverFromPartId(0x200));
    REQUIRE(mech != nullptr);

    for (const HalfStrideMech& kind : HalfStrideMechs)
    {
        MCTest::Scope scope(kind.Name);
        const std::shared_ptr<MCSpriteTree> tree = DrawnAs(mech, kind.Appearance)->MechTree;

        for (const int32_t gesture : {MCLimpGesture, MCStopGesture::StandToWalk, MCStopGesture::WalkToStand,
                                      MCStopGesture::WalkToRun, MCStopGesture::RunToWalk})
        {
            CHECK(!tree->TurnMiddle(gesture, JustLeftOfAhead).has_value());
            CHECK(!tree->TurnMiddle(gesture, JustLeftOfBack).has_value());
            CHECK_EQ(tree->TurnMiddle(gesture, BetweenOthers).has_value(), tree->Gestures[gesture].NumFrames != 0);
        }

        for (const int32_t gesture : {MCStopGesture::Stand, MCStopGesture::Walk})
        {
            CHECK(tree->TurnMiddle(gesture, JustLeftOfAhead).has_value());
            CHECK(tree->TurnMiddle(gesture, JustLeftOfBack).has_value());
        }
    }
}

/// <summary>
/// OB-300 (fixed): a mech walking or running with its legs mirrored lowers its guns with no jump in its legs' stride, and
/// its upper body takes the stride up in step with them: the mirrored parts half a stride off the others.
/// </summary>
TEST_CASE_ISOLATED("game: a mech on the move lowers its guns with its stride unbroken")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    constexpr float FrameSeconds = 1.0f / 60.0f;
    constexpr int32_t MostFrames = 400;
    constexpr int32_t FramesAfter = 30;
    REQUIRE(MCTestGame::StartMission(1));
    const auto mech = std::static_pointer_cast<MCBattleMech>(GetMoverFromPartId(0x200));
    REQUIRE(mech != nullptr);

    for (const HalfStrideMech& kind : HalfStrideMechs)
    {
        if (!kind.GunPose)
        {
            continue;
        }

        for (const float facing : {MirroredFacing, OwnFacing})
        {
            MCTest::Scope scope(std::format("{} facing {}", kind.Name, facing));
            // The Thor's gun pose is its run's.
            const bool run = kind.Appearance == HalfStrideMechs.front().Appearance;
            const int32_t stride = run ? MCStopGesture::Run : MCStopGesture::Walk;
            const std::shared_ptr<MCMechActor> actor = DrawnAs(mech, kind.Appearance);
            SendOff(mech, facing, run);
            const auto mirroredLegs = [&] { return actor->Reverse[MCMechPart::Legs] != 0; };

            for (int32_t i = 0;
                 i < MostFrames && !(actor->CurrentGesture == stride && mirroredLegs() == (facing == MirroredFacing));
                 ++i)
            {
                MCTestGame::RunFrame(FrameSeconds);
            }

            REQUIRE_EQ(actor->CurrentGesture, stride);
            REQUIRE(mirroredLegs() == (facing == MirroredFacing));
            // The guns all but down.
            actor->CombatModeRaising = false;
            actor->InCombatMode = false;
            actor->CombatModeLowering = true;

            for (const MCMechPart part : {MCMechPart::Torso, MCMechPart::RightArm, MCMechPart::LeftArm})
            {
                actor->CurrentFrame[part] = 1;
            }

            const auto frames = static_cast<int32_t>(actor->MechTree->Gestures[stride].NumFrames);
            // A mirrored part is half a stride on from the others.
            const int32_t othersApart = mirroredLegs() ? frames - frames / 2 : frames / 2;
            int32_t legs = actor->CurrentFrame[MCMechPart::Legs];
            int32_t after = 0;

            for (int32_t i = 0; i < FramesAfter && actor->CurrentGesture == stride; ++i)
            {
                MCTestGame::RunFrame(FrameSeconds);
                const int32_t now = actor->CurrentFrame[MCMechPart::Legs];
                const int32_t stepped = (now - legs + frames) % frames;
                CHECK(stepped <= 1);
                legs = now;

                if (actor->CombatModeLowering || actor->CurrentGesture != stride)
                {
                    continue;
                }

                ++after;

                for (const MCMechPart part : {MCMechPart::Torso, MCMechPart::RightArm, MCMechPart::LeftArm})
                {
                    const bool asLegs = (actor->Reverse[part] != 0) == mirroredLegs();
                    const int32_t apart = (actor->CurrentFrame[part] - legs + frames) % frames;
                    CHECK_EQ(apart, asLegs ? 0 : othersApart);
                }
            }

            CHECK(after > 0);
        }
    }
}

namespace
{
    /// <summary>A <typeparamref name="T"/> of <paramref name="type"/>, as its map makes it.</summary>
    template <class T> class OfType : public T
    {
    public:
        OfType(MCObjectClass objectClass, std::shared_ptr<MCObjectType> type)
        {
            this->ObjectClass = objectClass;
            this->ObjType = std::move(type);
        }
    };

    /// <summary>The colour of the last bar the draw list was given; none without one.</summary>
    std::optional<int32_t> LastBarColor()
    {
        const size_t made = ElementList().MadeCount();
        const auto* bar = made > 0 ? dynamic_cast<const MCPolygonElement*>(&ElementList().Made(made - 1)) : nullptr;
        return bar != nullptr && bar->Data.StatusBar ? std::optional(bar->Data.BarColor) : std::nullopt;
    }
}

/// <summary>
/// Port-only (Redux HD; the user's, 23 Dec): with HD art a building's health bar is yellow below half and red at a fifth, as
/// a turret's, a vehicle's and a 'Mech's; without it, green to the end, as 1998's. Red before: green however damaged.
/// </summary>
TEST_CASE("sprites: a building's health bar turns yellow and red as a turret's with HD art, and stays green without")
{
    constexpr uint32_t DamageLevel = 100;
    constexpr int32_t Green = 0x101;
    constexpr int32_t Yellow = 0x102;
    constexpr int32_t Red = 0x103;
    constexpr std::array<std::pair<float, int32_t>, 6> Shares = {
        {{0.0f, Green}, {50.0f, Green}, {51.0f, Yellow}, {79.0f, Yellow}, {80.0f, Red}, {99.0f, Red}}};

    struct HdArtScope
    {
        ~HdArtScope() { GHdArt = 0; }
    } const back;

    MCTestContextScope scope;
    scope.Context().SetElementList(std::make_unique<MCElementBuffer>());
    const auto buildingType = std::make_shared<MCBuildingType>();
    buildingType->DmgLevel = DamageLevel;
    const auto building = std::make_shared<OfType<MCBuilding>>(MCObjectClass::Building, buildingType);
    const auto turretType = std::make_shared<MCTurretType>();
    turretType->DmgLevel = DamageLevel;
    const auto turret = std::make_shared<OfType<MCTurret>>(MCObjectClass::Turret, turretType);
    MCPUAppearance turretLook;
    turretLook.Owner = turret;
    const MCAppearance look;

    for (const auto& [damage, color] : Shares)
    {
        const MCTest::Scope share(std::format("{} of {} damage", damage, DamageLevel));
        building->Damage = damage;
        turret->Damage = damage;
        turretLook.DrawBars();
        CHECK_EQ(LastBarColor().value_or(0), color);

        for (const bool hdArt : {true, false})
        {
            GHdArt = hdArt ? 1 : 0;
            MCDrawDamageBar(look, nullptr, building);
            CHECK_EQ(LastBarColor().value_or(0), hdArt ? color : Green);
        }
    }
}
