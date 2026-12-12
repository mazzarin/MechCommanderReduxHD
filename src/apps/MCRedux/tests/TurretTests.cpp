#include "stdafx.h"
#include "MCTest.h"
#include "MCTestGuest.h"
#include "TestGame.h"
#include "ai/MCMoveGeometry.h"
#include "fakes/MCMemoryFileSource.h"
#include "lib/MCFile.h"
#include "lib/MCFitIniFile.h"
#include "main/MCGameContext.h"
#include "main/MCMissionGlobals.h"
#include "object/MCBattleMech.h"
#include "object/MCElemental.h"
#include "object/MCGroundVehicle.h"
#include "object/MCMasterComponent.h"
#include "object/MCLaser.h"
#include "object/MCObjectSystem.h"
#include "object/MCProjectileLaser.h"
#include "object/MCBullet.h"
#include "object/MCTurret.h"
#include "object/MCTurretType.h"
#include "object/MCWeaponFireChunk.h"
#include "network/MCMatchFeatures.h"
#include "network/MCMultiPlayer.h"
#include "engine/MCByteFlag.h"
#include "terrain/MCTerrain.h"
#include "platform/MCUtf8Path.h"

namespace
{
    /// <summary>
    /// A type file written to a scratch file outside the game install (a type loads from a child of its file, which
    /// an in-memory file can't have), open at its start; deleted when the test ends.
    /// </summary>
    struct TypeFile
    {
        explicit TypeFile(std::string_view text)
            : Path(MCFileSystem::ToUtf8(std::filesystem::temp_directory_path() / "mc_type_test.fit"))
        {
            {
                std::ofstream out(Path, std::ios::binary);
                out << text;
            }

            Result = File.Open(Path);
        }

        ~TypeFile()
        {
            File.Close();
            std::error_code ignored;
            std::filesystem::remove(Path, ignored);
        }

        TypeFile(const TypeFile&) = delete;
        TypeFile& operator=(const TypeFile&) = delete;

        std::string Path;
        MCFile File;
        int32_t Result = 0;
    };

    /// <summary>The object type block every type file ends with.</summary>
    constexpr std::string_view ObjectTypeBlock =
        "[ObjectType]\nl Type = 30\nl Appearance = 83886080\nl ExplosionObject = -1\nl DestroyedObject = -1\n"
        "f ExtentRadius = 0.0\nFITend\n";

    /// <summary>A turret type file with the required entries and <paramref name="extra"/>.</summary>
    std::string TurretFile(std::string_view extra)
    {
        return std::string("FITini\n[TurretData]\nul DmgLevel = 40\nf AttackRadius = 300.0\nf MaxTurretYawRate = 45.0\n"
                           "l WeaponType = 12\nl PilotSkill = 10\n") +
               std::string(extra) + std::string(ObjectTypeBlock);
    }

    /// <summary>The booted mission's first turret whose weapon isn't a missile launcher, or none.</summary>
    std::shared_ptr<MCTurret> GunTurret()
    {
        for (const std::shared_ptr<MCObjectList>& list : ObjectList()->Lists())
        {
            for (const std::shared_ptr<MCBaseObject>& object : *list)
            {
                const auto turret = std::dynamic_pointer_cast<MCTurret>(object);

                if (turret != nullptr && turret->Destroyed == 0 &&
                    MasterComponentList[turret->TypeAs<MCTurretType>().WeaponType].Form !=
                        MCComponentForm::WeaponMissile)
                {
                    return turret;
                }
            }
        }

        return nullptr;
    }

    /// <summary>The point the weapon effect <paramref name="shot"/> flies to.</summary>
    std::optional<MCVector3D> LandingOf(const std::shared_ptr<MCBaseObject>& shot)
    {
        if (const auto bolt = std::dynamic_pointer_cast<MCProjectileLaser>(shot); bolt != nullptr)
        {
            return bolt->TargetPosition;
        }

        if (const auto beam = std::dynamic_pointer_cast<MCLaser>(shot); beam != nullptr)
        {
            return beam->TargetPosition;
        }

        const auto bullet = std::dynamic_pointer_cast<MCBullet>(shot);
        return bullet != nullptr ? bullet->TargetPosition : std::nullopt;
    }

    /// <summary>Every shot in the air now.</summary>
    std::vector<std::shared_ptr<MCBaseObject>> ShotsInTheAir()
    {
        std::vector<std::shared_ptr<MCBaseObject>> shots;

        for (const std::shared_ptr<MCBaseObject>& shot : *WeaponList())
        {
            shots.push_back(shot);
        }

        return shots;
    }

    /// <summary>Where the one shot in the air that isn't among <paramref name="before"/> flies to.</summary>
    std::optional<MCVector3D> NewLanding(const std::vector<std::shared_ptr<MCBaseObject>>& before)
    {
        for (const std::shared_ptr<MCBaseObject>& shot : ShotsInTheAir())
        {
            if (!std::ranges::contains(before, shot))
            {
                return LandingOf(shot);
            }
        }

        return std::nullopt;
    }
}

/// <summary>
/// A turret type's optional entries take their defaults when missing: 20 tons, a little extent of 20, the turret
/// name string 0xa4, no offsets, and a closed damage level equal to the open one.
/// </summary>
TEST_CASE("turret type: missing optional entries take their defaults")
{
    TypeFile file(TurretFile(""));
    REQUIRE_EQ(file.Result, 0);
    const auto type = std::make_shared<MCTurretType>();
    REQUIRE_EQ(type->Init(file.File, file.File.FileSize()), 0);
    CHECK_EQ(type->DmgLevel, 40u);
    CHECK_EQ(type->DmgLevelClosed, 40u);
    CHECK_EQ(type->Tonnage, 20.0f);
    CHECK_EQ(type->LittleExtent, 20.0f);
    CHECK_EQ(type->BuildingName, 0xa4);
    CHECK_EQ(type->FireOffsetX, 0);
    CHECK_EQ(type->AttackRadius, 300.0f);
    CHECK_EQ(type->WeaponType, 12);
    CHECK_EQ(type->PilotSkill, 10);
    CHECK_EQ(type->TypeClass, 30);
}

/// <summary>
/// Original behaviour (OB-011): the blown, normal and damage effect ids are kept only when the file has a
/// "DmgLevelClosed"; without one all three are none (-1), whatever the file says. With one, a missing effect id
/// reads as 0.
/// </summary>
TEST_CASE("turret type: the effect ids need DmgLevelClosed (OB-011)")
{
    {
        TypeFile file(TurretFile("ul BlownEffectId = 300\nul DamageEffectId = 73\n"));
        REQUIRE_EQ(file.Result, 0);
        const auto type = std::make_shared<MCTurretType>();
        REQUIRE_EQ(type->Init(file.File, file.File.FileSize()), 0);
        CHECK_EQ(type->BlownEffectId, 0xffffffffu);
        CHECK_EQ(type->NormalEffectId, 0xffffffffu);
        CHECK_EQ(type->DamageEffectId, 0xffffffffu);
    }

    {
        TypeFile file(TurretFile("ul DmgLevelClosed = 80\nul BlownEffectId = 300\nul DamageEffectId = 73\n"));
        REQUIRE_EQ(file.Result, 0);
        const auto type = std::make_shared<MCTurretType>();
        REQUIRE_EQ(type->Init(file.File, file.File.FileSize()), 0);
        CHECK_EQ(type->DmgLevelClosed, 80u);
        CHECK_EQ(type->BlownEffectId, 300u);
        CHECK_EQ(type->NormalEffectId, 0u);
        CHECK_EQ(type->DamageEffectId, 73u);
    }
}

/// <summary>A required turret entry missing is the error the load stops with.</summary>
TEST_CASE("turret type: a missing required entry stops the load")
{
    TypeFile file(std::string("FITini\n[TurretData]\nul DmgLevel = 40\nf AttackRadius = 300.0\n") +
                  std::string(ObjectTypeBlock));
    REQUIRE_EQ(file.Result, 0);
    const auto type = std::make_shared<MCTurretType>();
    CHECK_EQ(type->Init(file.File, file.File.FileSize()), VARIABLE_NOT_FOUND);
}

/// <summary>
/// A new turret is armed (OB-014: the port's turrets always are), open, awake, off the network roster, with no
/// target and nothing burning; its weapon is ready once the recycle time has passed, and only while it is open.
/// </summary>
TEST_CASE("turret: a new turret is armed and open, and ready once its weapon has recycled")
{
    const float scenarioTime = ScenarioTime;
    const auto turret = std::make_shared<MCTurret>();
    CHECK(turret->WeaponEnabled);
    CHECK(turret->WeaponDeployed);
    CHECK(turret->Awake);
    CHECK(turret->JustCreated);
    CHECK_EQ(turret->NetRosterIndex, -1);
    CHECK(LockObject(turret->Target) == nullptr);
    CHECK(turret->FireObject == nullptr);
    CHECK(turret->Smoke == nullptr);

    ScenarioTime = 10.0f;
    turret->ReadyTime = 12.0f;
    CHECK_EQ(turret->IsWeaponReady(), 0);
    ScenarioTime = 12.0f;
    CHECK_EQ(turret->IsWeaponReady(), 1);
    turret->WeaponDeployed = false;
    CHECK_EQ(turret->IsWeaponReady(), 0);
    ScenarioTime = scenarioTime;
}

/// <summary>
/// A turret's weapon fire chunks queue without a limit (the original's lists held 8 but were checked against 128):
/// a network update copies out as many as its buffer holds, and clearing a list says how many it held.
/// </summary>
TEST_CASE("turret: the weapon fire chunks queue past eight and are copied out as far as the buffer holds")
{
    const auto turret = std::make_shared<MCTurret>();

    for (uint32_t i = 0; i < 10; i++)
    {
        turret->WeaponFireChunks[0].push_back(0x100 + i);
    }

    std::array<uint64_t, 16> buffer{};
    CHECK_EQ(turret->GrabWeaponFireChunks(0, buffer), 10);
    CHECK_EQ(buffer[9], 0x109u);
    CHECK_EQ(buffer[10], 0u);
    std::array<uint64_t, 4> small{};
    CHECK_EQ(turret->GrabWeaponFireChunks(0, small), 4);
    CHECK_EQ(small[3], 0x103u);
    CHECK_EQ(turret->ClearWeaponFireChunks(0), 10);
    CHECK(turret->WeaponFireChunks[0].empty());
    CHECK_EQ(turret->ClearWeaponFireChunks(1), 0);
}

/// <summary>
/// A turret picks its target from what enters its range: an enemy (the other side) mech, vehicle or elemental that
/// is neither disabled nor destroyed, when it is nearer than the current target. Its own side, and wrecks, never.
/// </summary>
TEST_CASE("turret: the nearest whole enemy that comes into range becomes its target")
{
    const auto type = std::make_shared<MCTurretType>();
    const auto turret = std::make_shared<MCTurret>();
    turret->Alignment = -1;
    turret->Position = MCVector3D(0.0f, 0.0f, 0.0f);

    const auto mover = [](const auto& object, float x, int32_t alignment)
    {
        object->Alignment = alignment;
        object->Position = MCVector3D(x, 0.0f, 0.0f);
    };

    const auto friendly = std::make_shared<MCBattleMech>();
    mover(friendly, 10.0f, -1);
    CHECK_EQ(type->HandleCollision(*turret, *friendly), 1);
    CHECK(LockObject(turret->Target) == nullptr);

    const auto far = std::make_shared<MCBattleMech>();
    mover(far, 100.0f, 1);
    type->HandleCollision(*turret, *far);
    CHECK(LockObject(turret->Target) == far);

    const auto farther = std::make_shared<MCBattleMech>();
    mover(farther, 200.0f, 1);
    type->HandleCollision(*turret, *farther);
    CHECK(LockObject(turret->Target) == far);

    const auto disabled = std::make_shared<MCGroundVehicle>();
    mover(disabled, 50.0f, 1);
    disabled->Status = 1;
    type->HandleCollision(*turret, *disabled);
    CHECK(LockObject(turret->Target) == far);

    const auto near = std::make_shared<MCElemental>();
    mover(near, 30.0f, 1);
    type->HandleCollision(*turret, *near);
    CHECK(LockObject(turret->Target) == near);

    // Changing sides drops the target.
    turret->SetAlignment(1);
    CHECK(LockObject(turret->Target) == nullptr);
}

/// <summary>
/// Port-only (Redux HD): a turret on the Renegades' side (MCRenegadesAlignment) takes the nearest whole unit of either
/// team for its target, and no side's units never; put on a team's side (a captured control's script), it leaves that
/// team's units alone.
/// </summary>
TEST_CASE("turret: one on the Renegades' side targets both teams' units")
{
    const auto type = std::make_shared<MCTurretType>();
    const auto turret = std::make_shared<MCTurret>();
    turret->SetAlignment(MCRenegadesAlignment);
    turret->Position = MCVector3D(0.0f, 0.0f, 0.0f);

    const auto unit = [](float x, int32_t alignment)
    {
        const auto mech = std::make_shared<MCBattleMech>();
        mech->Alignment = alignment;
        mech->Position = MCVector3D(x, 0.0f, 0.0f);
        return mech;
    };

    const auto innerSphere = unit(100.0f, 1);
    type->HandleCollision(*turret, *innerSphere);
    CHECK(LockObject(turret->Target) == innerSphere);

    const auto clan = unit(50.0f, -1);
    type->HandleCollision(*turret, *clan);
    CHECK(LockObject(turret->Target) == clan);

    const auto neutral = unit(10.0f, 0);
    type->HandleCollision(*turret, *neutral);
    CHECK(LockObject(turret->Target) == clan);

    // Captured by the Clans: their units are friends, the Inner Sphere's still targets.
    turret->SetAlignment(-1);
    type->HandleCollision(*turret, *clan);
    CHECK(LockObject(turret->Target) == nullptr);
    type->HandleCollision(*turret, *innerSphere);
    CHECK(LockObject(turret->Target) == innerSphere);
}

/// <summary>
/// A turret's shot that misses lands by its target on the other players' games as on the host's, a laser's or cannon's
/// and a missile volley's: the point the host sends is its own shot's (OB-012), and a guest's shot flies to that cell,
/// at the ground's height there (OB-286). The original sent a laser's or cannon's point before moving it to the target,
/// so a guest saw every such miss fly off to the middle of the map, and replayed no missed volley at all.
/// </summary>
TEST_CASE_ISOLATED("game: a host's turret's missed shot lands by its target on a guest's game too (OB-012, OB-286)")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    constexpr int32_t TargetPart = 0x200;
    constexpr float TargetOff = 200.0f;
    constexpr int32_t NeverHits = -1000;
    // The scatter's reach: up to 50 on the host; a guest's adds its own, up to 10, round the middle of the sent cell.
    constexpr float HostReach = 51.0f;
    constexpr float GuestExtra = 11.0f;
    constexpr float HeightSlack = 0.01f;

    REQUIRE(MCTestGame::StartMission(1));
    const std::shared_ptr<MCTurret> turret = GunTurret();
    REQUIRE(turret != nullptr);
    const auto target = std::dynamic_pointer_cast<MCMover>(ObjectList()->FindObjectFromPart(TargetPart));
    REQUIRE(target != nullptr);
    MCVector3D place = turret->GetPosition();
    place.X += TargetOff;
    target->SetPosition(place);
    turret->SetAlignment(-1);
    Terrain()->ClanVisibleBits->ResetAll(true);
    auto& type = turret->TypeAs<MCTurretType>();
    type.PilotSkill = NeverHits;
    const auto launcher = std::ranges::find_if(
        MasterComponentList, [](const MCMasterComponent& part)
        { return part.Form == MCComponentForm::WeaponMissile && (part.WeaponFlags & 1) == 0 && part.NumMissiles > 0; });
    REQUIRE(launcher != MasterComponentList.end());
    const auto missiles = static_cast<int32_t>(std::distance(MasterComponentList.begin(), launcher));
    const std::shared_ptr<MCMultiPlayer> game = MCTestGuest::HostMatch("29174", "BOB", "TURRETMISS", 2);

    for (const int32_t weapon : {type.WeaponType, missiles})
    {
        type.WeaponType = weapon;
        turret->ClearWeaponFireChunks(0);
        std::vector<std::shared_ptr<MCBaseObject>> before = ShotsInTheAir();
        turret->FireWeapon(target);
        const std::optional<MCVector3D> hosts = NewLanding(before);
        REQUIRE(hosts.has_value());
        CHECK(std::abs(hosts->X - place.X) <= HostReach);
        CHECK(std::abs(hosts->Y - place.Y) <= HostReach);

        // The point sent is the host's shot's.
        REQUIRE_EQ(turret->WeaponFireChunks[0].size(), 1u);
        MCWeaponFireChunk sent;
        sent.Init();
        sent.Data = turret->WeaponFireChunks[0].front();
        sent.Unpack(*turret);
        int32_t cellR = 0;
        int32_t cellC = 0;
        WorldCoordToMapCell(*hosts, cellR, cellC);
        CHECK_EQ(int32_t{sent.TargetCell[0]}, cellR);
        CHECK_EQ(int32_t{sent.TargetCell[1]}, cellC);

        // A guest's game replays it there, on the ground.
        game->IsServer = 0;
        before = ShotsInTheAir();
        turret->WeaponFireChunks[1] = {sent.Data};
        turret->UpdateWeaponFireChunks(1);
        game->IsServer = 1;
        const std::optional<MCVector3D> guests = NewLanding(before);
        CHECK(guests.has_value());

        if (!guests.has_value())
        {
            continue;
        }

        const float reach = static_cast<float>(MetersPerCell()) + GuestExtra;
        CHECK(std::abs(guests->X - hosts->X) <= reach);
        CHECK(std::abs(guests->Y - hosts->Y) <= reach);
        const float halfSide = WorldUnitsMapSide * 0.5f;
        MCVector3D middle;
        middle.X = (static_cast<float>(sent.TargetCell[1]) + 0.5f) * MetersPerCell() - halfSide;
        middle.Y = halfSide - (static_cast<float>(sent.TargetCell[0]) + 0.5f) * MetersPerCell();
        CHECK(std::abs(guests->Z - GameMap().GetTerrainElevation(middle)) <= HeightSlack);
    }
}
