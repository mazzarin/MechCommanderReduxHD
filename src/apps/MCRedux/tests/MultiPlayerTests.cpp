#include "stdafx.h"
#include "MCTest.h"
#include "MCMock.h"
#include "abl/MCAblEffects.h"
#include "abl/MCAblRuntime.h"
#include "fakes/MCFakeReports.h"
#include "fakes/MCLoopbackTransport.h"
#include "platform/MCManualClock.h"
#include "fixtures/MCTinyMap.h"
#include "TestGame.h"
#include "BusyBattle.h"
#include "ai/MCGlobalMap.h"
#include "ai/MCMoveGeometry.h"
#include "ai/MCMoveSystem.h"
#include "ai/MCRefit.h"
#include "ai/MCScenarioMap.h"
#include "ai/MCTacticalOrder.h"
#include "MCScratchFolder.h"
#include "fakes/MCMemoryFileSource.h"
#include "lib/MCFastFileSet.h"
#include "lib/MCFatal.h"
#include "lib/MCFitIniFile.h"
#include "lib/MCPacketFile.h"
#include "linkup/MCFidpMessage.h"
#include "linkup/MCFidpPlayer.h"
#include "linkup/MCFidpSession.h"
#include "network/MCCoopDrift.h"
#include "network/MCRematch.h"
#include "linkup/MCSessionManager.h"
#include "logistics/MCChatView.h"
#include "main/MCGameContext.h"
#include "main/MCGamePaths.h"
#include "main/MCMatchComputerUnits.h"
#include "network/MCMapUnits.h"
#include "main/MCMissionGlobals.h"
#include "mission/MCScenario.h"
#include "mission/MCScenarioPart.h"
#include "mission/MCScriptCheck.h"
#include "mission/MCWeatherPlay.h"
#include "network/MCGameDataHash.h"
#include "network/MCMapPacket.h"
#include "network/MCMapSettings.h"
#include "network/MCMoreUnitsMessages.h"
#include "network/MCMultiPlayer.h"
#include "network/MCMultiPlayerHandlers.h"
#include "network/MCWideMoverMessages.h"
#include "network/MCWideTurretMessages.h"
#include "object/MCGroupMoves.h"
#include "object/MCArtillery.h"
#include "object/MCArtilleryChunk.h"
#include "object/MCBrainParameters.h"
#include "object/MCCollisionSystem.h"
#include "object/MCCommander.h"
#include "object/MCForces.h"
#include "object/MCBattleMech.h"
#include "object/MCMechGameSystem.h"
#include "object/MCEffectSystem.h"
#include "object/MCFire.h"
#include "object/MCMasterComponent.h"
#include "object/MCMechWarrior.h"
#include "object/MCMoverGameSystem.h"
#include "object/MCMiscTerrainObject.h"
#include "object/MCMiscTerrainObjectType.h"
#include "object/MCObjectBlockManager.h"
#include "object/MCObjectQueue.h"
#include "object/MCObjectSystem.h"
#include "object/MCObjectTypeManager.h"
#include "object/MCSensorSystem.h"
#include "object/MCStatusChunk.h"
#include "object/MCTrainCar.h"
#include "object/MCTurret.h"
#include "object/MCTurretType.h"
#include "object/MCWeaponFireChunk.h"
#include "object/MCWeaponShotInfo.h"
#include "platform/MCFileSystem.h"
#include "sprite/MCMechStops.h"
#include "sprite/MCSceneLights.h"
#include "sprite/MCWeather.h"
#include "terrain/MCTerrain.h"
// The editor's dusk and night sight (header-only), for the game's own to be held to.
#include "../../MCEditor/MissionTimeOfDay.h"
// xxHash, header-only: the tests' own working of the data check's version 2, as releases 9-13 worked it.
#define XXH_INLINE_ALL
#include "xxhash.h"

#include <numbers>

// The game's side of multiplayer: the packed world-state and weapon-hit chunks the server sends, the queues they wait
// in, and the handlers that apply the server's updates on a client.

namespace
{
    /// <summary>Gives <paramref name="scope"/> a new multiplayer game (no session).</summary>
    MCMultiPlayer& InstallGame(MCTestContextScope& scope)
    {
        scope.Context().SetMultiPlayer(std::make_shared<MCMultiPlayer>());
        return *scope.Context().MultiPlayer();
    }

    /// <summary>A mover whose network updates the test can watch, in play (as the game sets a unit it creates).</summary>
    class FakeMover : public MCBattleMech
    {
    public:
        FakeMover() { SetExists(1); }

        int32_t HandleMoveChunk(uint32_t chunk) override
        {
            MoveChunks(chunk);
            return 0;
        }

        int32_t HandleStatusChunk(int32_t updateAge, uint32_t chunk) override
        {
            StatusChunks(updateAge, chunk);
            return 0;
        }

        std::shared_ptr<MCMechWarrior> GetPilot() override { return FakePilot; }

        MCMock::Calls<uint32_t> MoveChunks;
        MCMock::Calls<int32_t, uint32_t> StatusChunks;
        std::shared_ptr<MCMechWarrior> FakePilot = std::make_shared<MCMechWarrior>();
    };

    /// <summary>A client of a two-player LAN game in a running mission.</summary>
    struct ClientGame
    {
        ClientGame()
        {
            Scope.Context().SetScenario(std::make_unique<MCScenario>());
            InstallGame(Scope);
            Game = Scope.Context().MultiPlayer();
            NumLanPlayers = 2;
            Game->InMission = true;
        }

        ~ClientGame() { NumLanPlayers = 1; }

        MCTestContextScope Scope;
        /// <summary>The game, pinned until the scope ends.</summary>
        std::shared_ptr<MCMultiPlayer> Game;
    };

    /// <summary>The match's features in force (MCSetMatchFeaturesInForce) until the scope ends, then none.</summary>
    struct MCFeaturesInForce
    {
        explicit MCFeaturesInForce(uint32_t features) { MCSetMatchFeaturesInForce(features); }
        ~MCFeaturesInForce() { MCSetMatchFeaturesInForce(0); }

        MCFeaturesInForce(const MCFeaturesInForce&) = delete;
        MCFeaturesInForce& operator=(const MCFeaturesInForce&) = delete;
    };

    /// <summary>A message of the game's: its header word, then <paramref name="body"/>.</summary>
    std::vector<uint8_t> Message(MCMPMessageType type, std::initializer_list<uint8_t> body)
    {
        std::vector<uint8_t> bytes{static_cast<uint8_t>(type), 0};
        bytes.insert(bytes.end(), body);
        return bytes;
    }

    /// <summary>Appends a little-endian word.</summary>
    void PutWord(std::vector<uint8_t>& bytes, uint32_t word)
    {
        for (int i = 0; i < 4; i++)
        {
            bytes.push_back(static_cast<uint8_t>(word >> (8 * i)));
        }
    }

    /// <summary>A chunk packed, then unpacked again from its word alone.</summary>
    MCWorldStateChunk RoundTrip(MCWorldStateChunk& chunk)
    {
        chunk.Pack();
        MCWorldStateChunk received;
        received.Data = chunk.Data;
        received.Unpack();
        return received;
    }
}

/// <summary>
/// Each world event packs into one word, the 4-bit type at the bottom: a mine (column 4-13, row 14-23, state 24-26,
/// team 27), a terrain fire (item 4-6, vertex 7-15, block 16-23, seconds 24-31), an artillery strike (column, row,
/// seconds + 1 at 24-28, strike type 29-31), a script message (message 4-11, value + 32000 at 12-27) and a pilot's kill
/// (kind 4-6, mover 7-11).
/// </summary>
TEST_CASE("network: each world-state chunk packs into its word and unpacks to the same event")
{
    MCWorldStateChunk mine;
    mine.BuildMine(5, 7, 1, 3, 2);
    MCWorldStateChunk received = RoundTrip(mine);
    CHECK_EQ(mine.Data, (7u << 4) | (5u << 14) | (5u << 24) | (1u << 27));
    CHECK(received.EqualTo(mine));
    CHECK_EQ(received.Param2, 5);

    // A fire on terrain object 0x1000 + block 3 * 0xc80 + vertex 17 * 8 + item 5, for 40 seconds.
    const auto burning = std::make_shared<MCBattleMech>();
    burning->SetPartId(0x1000 + 3 * 0xc80 + 17 * 8 + 5);
    MCWorldStateChunk fire;
    fire.BuildTerrainFire(*burning, 40);
    received = RoundTrip(fire);
    CHECK_EQ(fire.Data, 1u | (5u << 4) | (17u << 7) | (3u << 16) | (40u << 24));
    CHECK(received.EqualTo(fire));
    CHECK_EQ(received.ObjectWid, burning->PartId);

    // OB-104 (kept): only 6 of the seconds' 8 bits are unpacked, so 100 seconds come back as 36.
    fire.BuildTerrainFire(*burning, 100);
    CHECK_EQ(RoundTrip(fire).Param1, 100 - 64);

    // Commander 3's strike of type 6 at cell (100, 200), in 30 seconds; and one landing now (-1).
    MCWorldStateChunk strike;
    strike.Type = MCWorldStateChunk::Artillery + 3;
    strike.TileRow = 100;
    strike.TileCol = 200;
    strike.Param1 = 6;
    strike.Param2 = 30;
    received = RoundTrip(strike);
    CHECK_EQ(strike.Data, 5u | (200u << 4) | (100u << 14) | (31u << 24) | (6u << 29));
    CHECK(received.EqualTo(strike));
    strike.Param2 = -1;
    CHECK_EQ(RoundTrip(strike).Param2, -1);

    // Port-only (Redux HD; co-op): a computer commander's strike, a co-op mission's script's, has a type of its own:
    // the Clans' 11, the Inner Sphere's 10. Older builds, which never play co-op, drop both. A match's third side's, a
    // unit's own (OB-332), is 12.
    CHECK_EQ(MCWorldStateChunk::ArtilleryCommander(MCWorldStateChunk::Artillery + 3), 3);
    CHECK_EQ(MCWorldStateChunk::ArtilleryCommander(MCWorldStateChunk::LastComputerArtillery),
             MCForces::RenegadesCommander);
    CHECK_EQ(MCWorldStateChunk::ArtilleryCommander(MCWorldStateChunk::LastComputerArtillery - 1),
             MCForces::ComputerCommander(MCForces::ClanId));
    CHECK_EQ(MCWorldStateChunk::ArtilleryCommander(MCWorldStateChunk::ComputerArtillery),
             MCForces::ComputerCommander(MCForces::InnerSphereId));
    CHECK_EQ(MCWorldStateChunk::ArtilleryCommander(MCWorldStateChunk::MissionScriptMessage), -1);
    strike.Type = MCWorldStateChunk::LastComputerArtillery;
    strike.Param2 = 30;
    received = RoundTrip(strike);
    CHECK_EQ(strike.Data, 12u | (200u << 4) | (100u << 14) | (31u << 24) | (6u << 29));
    CHECK(received.EqualTo(strike));

    MCWorldStateChunk script;
    script.BuildMissionScriptMessage(200, -1234);
    received = RoundTrip(script);
    CHECK_EQ(script.Data, 8u | (200u << 4) | (static_cast<uint32_t>(32000 - 1234) << 12));
    CHECK_EQ(received.Param2, -1234);
    script.BuildMissionScriptMessage(0, 32000);
    CHECK_EQ(RoundTrip(script).Param2, 32000);

    MCWorldStateChunk kill;
    kill.BuildPilotKillStat(17, 4, 24);
    received = RoundTrip(kill);
    CHECK_EQ(kill.Data, 9u | (4u << 4) | (17u << 7));
    CHECK(received.EqualTo(kill));
}

/// <summary>
/// A hit on a mover packs, from the low bit: target type 0 (2 bits), damage in quarter points (10), the roster index
/// (12-16), cause + 7 (17-19), hit location + 2 (20-23), entry angle (24-25) and the refit flag (26).
/// </summary>
TEST_CASE("network: a weapon hit on a mover packs its damage in quarter points and its roster index")
{
    MCTestContextScope scope;
    MCMultiPlayer& game = InstallGame(scope);
    game.NumMovers = 4;

    MCWeaponHitChunk hit = EmptyWeaponHitChunk();
    hit.TargetType = 0;
    hit.TargetId = 3;
    hit.Cause = -2;
    hit.Damage = 12.25f;
    hit.HitLocation = 4;
    hit.EntryAngle = 2;
    CHECK_EQ(game.AddWeaponHitChunk(hit), 1);
    CHECK_EQ(hit.Data, 0u | (49u << 2) | (3u << 12) | (5u << 17) | (6u << 20) | (2u << 24));

    MCWeaponHitChunk received = EmptyWeaponHitChunk();
    received.Data = hit.Data;
    received.Unpack();
    CHECK(received.EqualTo(hit) != 0);
    CHECK_EQ(received.Damage, 12.25f);
}

/// <summary>
/// Port fix (Redux HD): a value a world event's or a hit's bits can't carry (a script's message past 255 or 32,000, a
/// strike off the map's edge, a hit past 255.75 points) is left out, and the ones after it still go. Red before: it
/// ended the host's game, and with it everyone's match.
/// </summary>
TEST_CASE("network: a world event or hit whose value doesn't fit is left out, and the host plays on")
{
    constexpr int32_t Movers = 4;
    MCTestContextScope scope;
    MCMultiPlayer& game = InstallGame(scope);
    game.NumMovers = Movers;

    {
        const MCTest::ExpectAssert badCode("bad message Code", 1);
        CHECK_EQ(game.AddMissionScriptMessageChunk(256, 0), 0);
    }

    {
        const MCTest::ExpectAssert badValue("bad message Param", 1);
        CHECK_EQ(game.AddMissionScriptMessageChunk(12, 40000), 0);
    }

    MCWorldStateChunk strike;
    strike.Type = MCWorldStateChunk::Artillery;
    strike.TileRow = -3;
    strike.TileCol = 10;
    CHECK_EQ(game.AddWorldStateChunk(strike), 0);
    CHECK_EQ(game.AddMissionScriptMessageChunk(12, 5), 1);
    CHECK_EQ(game.WorldStateChunks.size(), size_t{1});

    MCWeaponHitChunk hit = EmptyWeaponHitChunk();
    hit.TargetType = 0;
    hit.TargetId = 3;
    hit.Damage = 300.0f;
    CHECK_EQ(game.AddWeaponHitChunk(hit), 0);
    hit.Damage = 12.25f;
    CHECK_EQ(game.AddWeaponHitChunk(hit), 1);
}

/// <summary>
/// Port-only (Redux HD; the workspace's SPEC-coop.md, "Drift"): a co-op host's critical hit travels among its weapon hits
/// as target type 3: its critical space at bits 2-5, its body location at 6-9, the mover's roster index at 10-19, the
/// roster's last index included; it carries no damage.
/// </summary>
TEST_CASE("network: a co-op critical hit packs its space, location and roster index among the weapon hits, an ejection "
          "its flag")
{
    MCTestContextScope scope;
    MCMultiPlayer& game = InstallGame(scope);
    constexpr int32_t lastMover = MCMultiPlayer::MaxMovers - 1;
    constexpr int32_t location = MechLeftTorso;

    MCWeaponHitChunk hit = EmptyWeaponHitChunk();
    hit.BuildCriticalHit(lastMover, location, MCBattleMech::DestroyedSpace);
    CHECK_EQ(game.AddWeaponHitChunk(hit), 1);
    CHECK_EQ(hit.Data, 3u | (15u << 2) | (2u << 6) | (255u << 10));

    MCWeaponHitChunk received = EmptyWeaponHitChunk();
    received.Data = hit.Data;
    received.Unpack();
    CHECK(received.EqualTo(hit) != 0);
    CHECK_EQ(received.TargetType, MCWeaponHitChunk::CriticalHit);
    CHECK_EQ(received.TargetId, lastMover);
    CHECK_EQ(static_cast<int32_t>(received.HitLocation), location);
    CHECK_EQ(static_cast<int32_t>(received.CriticalSpace), MCBattleMech::DestroyedSpace);
    CHECK_EQ(received.Damage, 0.0f);
    CHECK_EQ(received.Ejection, 0);

    MCWeaponHitChunk ejection = EmptyWeaponHitChunk();
    ejection.BuildEjection(lastMover);
    CHECK_EQ(game.AddWeaponHitChunk(ejection), 2);
    CHECK_EQ(ejection.Data, 3u | (255u << 10) | (1u << 20));

    MCWeaponHitChunk ejected = EmptyWeaponHitChunk();
    ejected.Data = ejection.Data;
    ejected.Unpack();
    CHECK(ejected.EqualTo(ejection) != 0);
    CHECK(ejected.EqualTo(hit) == 0);
    CHECK_EQ(ejected.TargetType, MCWeaponHitChunk::CriticalHit);
    CHECK_EQ(ejected.TargetId, lastMover);
    CHECK_EQ(ejected.Ejection, 1);
}

/// <summary>
/// A hit on anything but a mover goes by the target's class: a building, tree, turret or gate as a terrain object
/// (item at bits 12-14, vertex 15-23, block 24-31), a train car by train (20-27) and car (12-19) with the entry quadrant
/// (28-29), a camera drone as train 0x80; the damage in quarter points sits at bits 2-11 for all of them.
/// </summary>
TEST_CASE("network: a weapon hit on a terrain object, train car or camera drone packs the target by its class")
{
    MCTestContextScope scope;
    InstallGame(scope);
    MCWeaponShotInfo shot;
    shot.Damage = 6.5f;
    shot.EntryAngle = 180.0f;

    const auto building = std::make_shared<MCBattleMech>();
    building->ObjectClass = MCObjectClass::Building;
    building->SetPartId(0x1000 + 3 * 0xc80 + 17 * 8 + 5);
    MCWeaponHitChunk hit = EmptyWeaponHitChunk();
    hit.Build(*building, shot, 0);
    hit.Pack();
    CHECK_EQ(hit.Data, 1u | (26u << 2) | (5u << 12) | (17u << 15) | (3u << 24));
    MCWeaponHitChunk received = EmptyWeaponHitChunk();
    received.Data = hit.Data;
    received.Unpack();
    CHECK(received.EqualTo(hit) != 0);
    CHECK_EQ(received.TargetId, building->PartId);

    const auto car = std::make_shared<MCBattleMech>();
    car->ObjectClass = MCObjectClass::TrainCar;
    car->SetPartId(0x7d000 + 7 * 100 + 12);
    hit = EmptyWeaponHitChunk();
    hit.Build(*car, shot, 0);
    hit.Pack();
    CHECK_EQ(hit.Data, 2u | (26u << 2) | (12u << 12) | (7u << 20) | (1u << 28));
    received = EmptyWeaponHitChunk();
    received.Data = hit.Data;
    received.Unpack();
    CHECK(received.EqualTo(hit) != 0);
    CHECK_EQ(received.TargetId, car->PartId);

    const auto drone = std::make_shared<MCBattleMech>();
    drone->ObjectClass = MCObjectClass::CameraDrone;
    drone->SetPartId(0x802c8 + 3);
    hit = EmptyWeaponHitChunk();
    hit.Build(*drone, shot, 0);
    hit.Pack();
    CHECK_EQ(hit.Data, 2u | (26u << 2) | (3u << 12) | (0x80u << 20) | (1u << 28));
    received = EmptyWeaponHitChunk();
    received.Data = hit.Data;
    received.Unpack();
    CHECK_EQ(received.TargetId, drone->PartId);
    CHECK_EQ(received.Damage, 6.5f);
}

namespace
{
    /// <summary>A weapon fire chunk packed, then unpacked again from its word alone for <paramref name="attacker"/>.</summary>
    MCWeaponFireChunk RoundTrip(MCWeaponFireChunk& chunk, MCBigGameObject& attacker)
    {
        chunk.Pack();
        MCWeaponFireChunk received;
        received.Init();
        received.Data = chunk.Data;
        received.Unpack(attacker);
        return received;
    }
}

/// <summary>
/// A weapon fired packs, from the low bit: the target type (2 bits), the weapon index (5) and the hit flag (1), then
/// the target: a mover's roster index (5 bits), hit location + 2 (4) and entry quadrant (2); a terrain object's item
/// (3), vertex (9) and block (8); a train car's car (8), train (8) and quadrant (2), a camera drone being train 0x80;
/// a map cell's column (10) and row (10). A missile weapon puts its counts below the target, 4 bits each: on a mover
/// the anti-missile shots, the missiles past them and the missiles fired; on anything else the missiles fired alone.
/// The receiver knows the weapon fires missiles from the attacker's own weapon.
/// </summary>
TEST_CASE("network: a weapon fire chunk packs its target, weapon and missiles, and unpacks to the same shot")
{
    MCTestContextScope scope;
    MCMultiPlayer& game = InstallGame(scope);
    game.NumMovers = 8;

    // A turret attacker whose weapon is a laser, then a missile launcher.
    const std::vector<MCMasterComponent> savedComponents = MasterComponentList;
    MasterComponentList.assign(2, MCMasterComponent{});
    MasterComponentList[0].Form = MCComponentForm::WeaponEnergy;
    MasterComponentList[1].Form = MCComponentForm::WeaponMissile;
    const auto turretType = std::make_shared<MCTurretType>();
    turretType->WeaponType = 0;
    const auto attacker = std::make_shared<MCTurret>();
    attacker->ObjectClass = MCObjectClass::Turret;
    attacker->ObjType = turretType;

    // Weapon 7 hits roster mover 5 in location 3, from the right (100 degrees).
    const auto target = std::make_shared<MCBattleMech>();
    target->NetRosterIndex = 5;
    MCWeaponFireChunk fire;
    fire.Init();
    fire.BuildMoverTarget(*target, 7, 1, 100.0f, 0, 0, 0, 3);
    MCWeaponFireChunk received = RoundTrip(fire, *attacker);
    CHECK_EQ(fire.Data, 0u | (7u << 2) | (1u << 7) | (5u << 8) | (5u << 13) | (3u << 17));
    CHECK(received.EqualTo(fire) != 0);

    // A missed shot at terrain object 0x1000 + block 3 * 0xc80 + vertex 17 * 8 + item 5.
    const auto building = std::make_shared<MCBattleMech>();
    building->SetPartId(0x1000 + 3 * 0xc80 + 17 * 8 + 5);
    fire.Init();
    fire.BuildTerrainTarget(*building, 2, 0, 0);
    received = RoundTrip(fire, *attacker);
    CHECK_EQ(fire.Data, 1u | (2u << 2) | (5u << 8) | (17u << 11) | (3u << 20));
    CHECK(received.EqualTo(fire) != 0);
    CHECK_EQ(received.TargetId, building->PartId);

    // Car 12 of train 7, from behind; and camera drone 3 (train 0x80), from the left.
    const auto car = std::make_shared<MCBattleMech>();
    car->SetPartId(0x7d000 + 7 * 100 + 12);
    fire.Init();
    fire.BuildTrainTarget(*car, 1, 1, 180.0f, 0);
    received = RoundTrip(fire, *attacker);
    CHECK_EQ(fire.Data, 2u | (1u << 2) | (1u << 7) | (12u << 8) | (7u << 16) | (1u << 24));
    CHECK(received.EqualTo(fire) != 0);
    CHECK_EQ(received.TargetId, car->PartId);

    const auto drone = std::make_shared<MCBattleMech>();
    drone->SetPartId(0x802c8 + 3);
    fire.Init();
    fire.BuildCameraDroneTarget(*drone, 1, 1, -90.0f, 0);
    received = RoundTrip(fire, *attacker);
    CHECK_EQ(fire.Data, 2u | (1u << 2) | (1u << 7) | (3u << 8) | (0x80u << 16) | (2u << 24));
    CHECK_EQ(received.TargetId, drone->PartId);
    CHECK_EQ(received.EntryAngle, 2);

    // Map cell (row 300, column 700).
    fire.Init();
    fire.TargetType = 3;
    fire.TargetCell = {300, 700};
    fire.WeaponIndex = 4;
    received = RoundTrip(fire, *attacker);
    CHECK_EQ(fire.Data, 3u | (4u << 2) | (700u << 8) | (300u << 18));
    CHECK(received.TargetCell == fire.TargetCell);

    // With the missile launcher: 9 missiles at the mover, 2 shot down by 3 anti-missile shots, from the front.
    turretType->WeaponType = 1;
    fire.Init();
    fire.BuildMoverTarget(*target, 7, 1, 0.0f, 9, 7, 3, 3);
    received = RoundTrip(fire, *attacker);
    CHECK_EQ(fire.Data, 0u | (7u << 2) | (1u << 7) | (3u << 8) | (7u << 12) | (9u << 16) | (5u << 20) | (5u << 25));
    CHECK(received.EqualTo(fire) != 0);

    // Port-only (Redux HD; co-op): a flight the anti-missile systems take out whole, as a co-op host's Elemental sends
    // it (no hit location drawn): 6 missiles, none past 4 shots; the guest spends the shot and the shots as the host.
    fire.Init();
    fire.BuildTarget(target, std::nullopt, 7, 1, 0.0f, 6, 0, 4, -1);
    received = RoundTrip(fire, *attacker);
    CHECK(received.EqualTo(fire) != 0);
    CHECK_EQ(received.NumMissiles, 6);
    CHECK_EQ(received.NumMissilesPastAms, 0);
    CHECK_EQ(received.NumAntiMissileShots, 4);
    CHECK_EQ(received.HitLocation, -1);

    // At a map cell, only the missiles fired go: all of them count as past the anti-missile systems.
    fire.Init();
    fire.TargetType = 3;
    fire.TargetCell = {300, 700};
    fire.NumMissiles = 6;
    fire.NumMissilesPastAms = 6;
    received = RoundTrip(fire, *attacker);
    CHECK_EQ(fire.Data, 3u | (6u << 8) | (700u << 12) | (300u << 22));
    CHECK_EQ(received.NumMissiles, 6);
    CHECK_EQ(received.NumMissilesPastAms, 6);
    CHECK(received.TargetCell == fire.TargetCell);

    attacker->ObjType = nullptr;
    MasterComponentList = savedComponents;
}

/// <summary>
/// A mover's queued weapon fire goes out a message's room at a time, each shot once and in order: what didn't fit waits
/// for the next message. The original left the first shots queued again, so a mover whose shots straddled a message
/// sent its first ones twice and its last never (OB-277).
/// </summary>
TEST_CASE("network: a mover's weapon fire that doesn't fit one message goes in the next, each shot once in order")
{
    const auto mover = std::make_shared<FakeMover>();
    const std::vector<uint64_t> shots = {0x11, 0x22, 0x33, 0x44, 0x55};

    for (const uint64_t shot : shots)
    {
        mover->WeaponFireChunks[0][static_cast<size_t>(mover->NumWeaponFireChunks[0]++)] = shot;
    }

    // Room for three in this message, the rest in the next.
    std::vector<uint64_t> first(3);
    REQUIRE_EQ(mover->GrabWeaponFireChunks(0, first), 3);
    CHECK_EQ(first[0], 0x11u);
    CHECK_EQ(first[1], 0x22u);
    CHECK_EQ(first[2], 0x33u);
    CHECK_EQ(mover->NumWeaponFireChunks[0], 2);

    std::vector<uint64_t> next(3);
    REQUIRE_EQ(mover->GrabWeaponFireChunks(0, next), 2);
    CHECK_EQ(next[0], 0x44u);
    CHECK_EQ(next[1], 0x55u);
    CHECK_EQ(mover->NumWeaponFireChunks[0], 0);
    CHECK_EQ(mover->GrabWeaponFireChunks(0, next), 0);
}

/// <summary>
/// An artillery strike packs into one word: the commander (bits 0-2), the strike type (3-5), the cell's column (6-15)
/// and row (16-25), and the seconds to impact + 1 (26-31), so -1 (the type's own time) goes as 0.
/// </summary>
TEST_CASE("network: an artillery strike packs its commander, type, cell and seconds into one word")
{
    MCArtilleryChunk strike;
    strike.CommanderId = 3;
    strike.StrikeType = 2;
    strike.CellRow = 300;
    strike.CellCol = 700;
    strike.Seconds = 20;
    strike.Pack();
    CHECK_EQ(strike.Data, 3u | (2u << 3) | (700u << 6) | (300u << 16) | (21u << 26));

    MCArtilleryChunk received;
    received.Data = strike.Data;
    received.Unpack();
    CHECK(received.EqualTo(strike) != 0);

    strike.Seconds = -1;
    strike.Pack();
    CHECK_EQ(strike.Data >> 26, 0u);
    received.Data = strike.Data;
    received.Unpack();
    CHECK_EQ(received.Seconds, -1);
    CHECK_EQ(received.CellRow, 300);
}

/// <summary>
/// The server sends a shot's damage in quarter points (rounded down) and its entry angle as a quadrant: front from -45
/// to 45 degrees, left from -135 to -45, right from 45 to 135, the rest the rear; the angle it keeps is the quadrant's
/// middle (0, -90, 90, 180). A client, or a single-player game, keeps both as they are.
/// </summary>
TEST_CASE("network: the server rounds a shot's damage to quarter points and its angle to the quadrant's middle")
{
    const std::array<std::tuple<float, int8_t, float>, 9> angles = {{{0.0f, 0, 0.0f},
                                                                     {45.0f, 0, 0.0f},
                                                                     {-45.0f, 0, 0.0f},
                                                                     {-46.0f, 2, -90.0f},
                                                                     {-134.0f, 2, -90.0f},
                                                                     {46.0f, 3, 90.0f},
                                                                     {134.0f, 3, 90.0f},
                                                                     {135.0f, 1, 180.0f},
                                                                     {-170.0f, 1, 180.0f}}};

    for (const auto& [angle, quadrant, middle] : angles)
    {
        MCTest::Scope scope(std::format("angle {}", angle));
        CHECK_EQ(AngleQuadrant(angle), quadrant);
        CHECK_EQ(SnapAngle(angle), middle);
    }

    CHECK_EQ(QuarterPoints(12.3f), 12.25f);
    CHECK_EQ(QuarterPoints(12.74f), 12.5f);
    CHECK_EQ(QuarterPoints(3.0f), 3.0f);

    MCWeaponShotInfo shot;
    shot.SetDamage(7.6f);
    shot.SetEntryAngle(100.0f);
    CHECK_EQ(shot.Damage, 7.6f);
    CHECK_EQ(shot.EntryAngle, 100.0f);

    MCTestContextScope scope;
    MCMultiPlayer& game = InstallGame(scope);
    shot.SetDamage(7.6f);
    CHECK_EQ(shot.Damage, 7.6f);
    game.IsServer = true;
    shot.SetDamage(7.6f);
    shot.SetEntryAngle(100.0f);
    CHECK_EQ(shot.Damage, 7.5f);
    CHECK_EQ(shot.EntryAngle, 90.0f);
    shot.Init(nullptr, 4, 9.9f, 2, -100.0f);
    CHECK_EQ(shot.Damage, 9.75f);
    CHECK_EQ(shot.EntryAngle, -90.0f);
    CHECK_EQ(shot.MasterId, 4);
    CHECK_EQ(shot.HitLocation, 2);
}

/// <summary>
/// The server's chunks wait in queues without a limit: world events with a tally per type (sent all at once, the
/// tally then cleared), weapon hits handed out a message's worth at a time, oldest first.
/// </summary>
TEST_CASE("network: chunks queue in order, world events tallied by type, hits taken a message's worth at a time")
{
    MCTestContextScope scope;
    MCMultiPlayer& game = InstallGame(scope);
    game.NumMovers = 4;

    for (int32_t i = 0; i < 1100; i++)
    {
        game.AddMineChunk(i % 1000, 7, 0, 1, 0);
    }

    CHECK_EQ(game.AddMissionScriptMessageChunk(3, 9), 1101);
    const auto mover = std::make_shared<FakeMover>();
    mover->NetRosterIndex = 1;
    CHECK_EQ(game.AddPilotKillStat(*mover, 2), 1102);
    CHECK_EQ(game.WorldStateChunkTally[MCWorldStateChunk::Mine], 1100);
    CHECK_EQ(game.WorldStateChunkTally[MCWorldStateChunk::MissionScriptMessage], 1);
    CHECK_EQ(game.WorldStateChunkTally[MCWorldStateChunk::PilotKillStat], 1);
    CHECK_EQ(game.WorldStateChunks[1] >> 14 & 0x3ff, 1u);

    for (int32_t i = 0; i < 3; i++)
    {
        MCWeaponHitChunk hit = EmptyWeaponHitChunk();
        hit.TargetId = i;
        hit.Damage = static_cast<float>(i + 1);
        game.AddWeaponHitChunk(hit);
    }

    const std::vector<uint32_t> queued = game.WeaponHitChunks;
    std::array<uint32_t, 2> first{};
    CHECK_EQ(game.GrabWeaponHitChunks(first), size_t{2});
    CHECK_EQ(first[0], queued[0]);
    CHECK_EQ(first[1], queued[1]);
    CHECK(game.WeaponHitChunks == (std::vector<uint32_t>{queued[2]}));

    // A new game starts with empty queues.
    game.ResetForNewGame();
    CHECK(game.WorldStateChunks.empty());
    CHECK(game.WeaponHitChunks.empty());
}

/// <summary>
/// Port-only (Redux HD): what a match left goes with it: a start that waited on a guest's co-op save as the room goes on
/// to another match, and what the players' builds said as this game leaves the room, whichever way it leaves. (That a
/// co-op mission's host was lost stays: its results, up after the leave, read it.)
/// </summary>
TEST_CASE("network: a start left waiting goes with its match, and the players' rules with their room")
{
    constexpr uint32_t Guest = 7;
    MCTestContextScope scope;
    scope.Context().SetNet(std::make_unique<MCLoopbackTransport>());
    MCMultiPlayer& game = InstallGame(scope);
    REQUIRE_EQ(game.Start(), 0);
    game.PrepareWaits = true;
    game.ResetForNewGame();
    CHECK(!game.PrepareWaits);

    game.PrepareWaits = true;
    game.CoopHostGone = true;
    game.LearnRules(Guest, MCMatchRule::Supported, "the test");
    game.LearnFeatures(Guest, MCMatchFeature::Supported, "the test");
    game.LeaveSession();
    CHECK(!game.PrepareWaits);
    CHECK(game.PlayerRules.empty());
    CHECK(game.PlayerFeatures.empty());
    CHECK(game.CoopHostGone);
}

/// <summary>
/// A world update of more chunks than one message holds goes in pages of 125, in order, each a world-state update as
/// every game reads one: its count at byte 8 and its chunks from byte 10, within the 0x200 bytes a message carries. The
/// original sent the whole queue in one update, whose chunks past the 125th were lost (and at 256, every one).
/// </summary>
TEST_CASE("network: a world update of more chunks than a message holds goes in pages of 125, each read as before")
{
    constexpr size_t ChunkOffset = 10;
    constexpr int32_t Mines = 300;
    MCTestContextScope scope;
    scope.Context().SetNet(std::make_unique<MCLoopbackTransport>());
    scope.Context().SetScenario(std::make_unique<MCScenario>());
    MCMultiPlayer& game = InstallGame(scope);
    REQUIRE_EQ(game.Start(), 0);

    for (int32_t i = 0; i < Mines; i++)
    {
        game.AddMineChunk(i % 100, i / 100, 0, 1, 0);
    }

    game.AddMissionScriptMessageChunk(3, 9);
    const std::vector<uint32_t> queued = game.WorldStateChunks;
    REQUIRE_EQ(game.SendWorldStateUpdate(), 0);
    std::vector<size_t> counts;
    std::vector<uint32_t> received;

    // Unnumbered in no session yet, the game's session manager keeps what it sends to everyone.
    for (const std::shared_ptr<MCFidpMessage>& message : game.SessionManager->PreIDGroupMessages)
    {
        const std::span<const uint8_t> bytes = message->Bytes();
        CHECK_EQ(message->Type(), std::to_underlying(MCMPMessageType::WorldStateUpdate));
        REQUIRE(bytes.size() > ChunkOffset);
        CHECK(bytes.size() <= MCMultiPlayer::MaxWireMessage);
        const size_t count = bytes[8];
        REQUIRE_EQ(bytes.size(), ChunkOffset + count * sizeof(uint32_t));
        counts.push_back(count);

        for (size_t i = 0; i < count; i++)
        {
            uint32_t chunk = 0;
            std::memcpy(&chunk, bytes.data() + ChunkOffset + i * sizeof(uint32_t), sizeof(chunk));
            received.push_back(chunk);
        }
    }

    CHECK(counts == std::vector<size_t>({125, 125, 51}));
    CHECK(received == queued);
    CHECK(game.WorldStateChunks.empty());
    CHECK_EQ(game.WorldStateChunkTally[MCWorldStateChunk::Mine], 0);
}

/// <summary>
/// A match's end goes after the hits, kills and critical hits its server still held for the next update, so its guests
/// take them while their games still count them (the scan's multiplayer 3: the end was sent in the script's turn, the
/// last shots after it, and the unit whose loss ended the match stood whole in the guests' results).
/// </summary>
TEST_CASE("network: a match's end goes after the hits and kills its server still holds")
{
    MCTestContextScope scope;
    scope.Context().SetNet(std::make_unique<MCLoopbackTransport>());
    scope.Context().SetScenario(std::make_unique<MCScenario>());
    MCMultiPlayer& game = InstallGame(scope);
    REQUIRE_EQ(game.Start(), 0);
    game.IsServer = true;
    game.NumMovers = 1;
    const auto mover = std::make_shared<FakeMover>();
    mover->NetRosterIndex = 0;
    game.MoverRoster[0] = mover;
    MCWeaponHitChunk hit = EmptyWeaponHitChunk();
    hit.Damage = 5.0f;
    game.AddWeaponHitChunk(hit);
    game.AddPilotKillStat(*mover, 2);
    constexpr std::array<uint8_t, 1> Critical{0x10};
    mover->AddCriticalHitChunks(0, Critical);
    constexpr int32_t Won = 4;
    game.SendEndScenario(Won);

    std::vector<MCMPMessageType> sent;

    for (const std::shared_ptr<MCFidpMessage>& message : game.SessionManager->PreIDGroupMessages)
    {
        sent.push_back(static_cast<MCMPMessageType>(message->Type()));
    }

    CHECK(std::ranges::contains(sent, MCMPMessageType::WeaponHitUpdate));
    CHECK(std::ranges::contains(sent, MCMPMessageType::WorldStateUpdate));
    CHECK(std::ranges::contains(sent, MCMPMessageType::MoverCriticalHitUpdate));
    REQUIRE(!sent.empty());
    CHECK(sent.back() == MCMPMessageType::EndScenario);
    CHECK(game.WeaponHitChunks.empty());
}

namespace
{
    /// <summary>The loaded mission's first mover of <paramref name="kind"/> that has a weapon, whole.</summary>
    std::shared_ptr<MCMover> FirstArmed(MCObjectClass kind)
    {
        for (int32_t part = MCMover::FirstPartId; part < MCMover::EndPartId; part++)
        {
            const std::shared_ptr<MCMover> mover = GetMoverFromPartId(part);

            if (mover != nullptr && mover->ObjectClass == kind && mover->NumWeapons > 0 && mover->IsDisabled() == 0 &&
                mover->GetPilot() != nullptr)
            {
                return mover;
            }
        }

        return nullptr;
    }

    /// <summary>
    /// A match's server has <paramref name="shooter"/> fire missiles at <paramref name="target"/>, beside it, whose
    /// anti-missile systems take every flight out whole, till <paramref name="flights"/> have gone: each round spent is
    /// a shot sent to the guests, so their games spend it too.
    /// </summary>
    void CheckFlightsShotDown(MCMover& shooter, const std::shared_ptr<MCMover>& target, int32_t flights)
    {
        // The shooter's first weapon a missile launcher with ammunition, whatever it was.
        const auto launcher = std::ranges::find_if(
            MasterComponentList, [](const MCMasterComponent& part)
            { return part.Form == MCComponentForm::WeaponMissile && part.MissileType != 0 && part.NumMissiles > 0; });
        REQUIRE(launcher != MasterComponentList.end());
        constexpr int32_t Rounds = 1000;
        const int32_t weapon = shooter.NumOther;
        MCInventoryItem& fired = shooter.Inventory[static_cast<size_t>(weapon)];
        fired.MasterID = static_cast<uint8_t>(launcher - MasterComponentList.begin());
        fired.AmmoIndex = static_cast<int16_t>(shooter.NumAmmoTypes());
        shooter.AmmoTypeTotal.push_back(
            {.MasterId = launcher->AmmoMasterId, .CurAmount = Rounds, .StartAmount = Rounds});

        // The target's: a Clan system that stops every missile.
        constexpr int32_t Volleys = 30;
        AntiMissileSystemStats[1][0] = Volleys;
        MCInventoryItem& system = target->Inventory[static_cast<size_t>(target->NumOther)];
        system.MasterID = static_cast<uint8_t>(MasterClanAntiMissileSystemID);
        system.AmmoIndex = static_cast<int16_t>(target->NumAmmoTypes());
        target->AmmoTypeTotal.push_back({.MasterId = MasterComponentList[system.MasterID].AmmoMasterId,
                                         .CurAmount = Rounds,
                                         .StartAmount = Rounds});
        target->NumAntiMissileSystems = 1;
        target->AntiMissileSystem[0] = static_cast<uint8_t>(target->NumOther);
        constexpr int8_t SureAim = 100;
        shooter.GetPilot()->Skills[SkillGunnery] = SureAim;
        // Beside the shooter, where its team sees, at the launcher's short range (past its least): a side a try, as the
        // ground hides it on some.
        const float apart = (launcher->WeaponRange[0] + launcher->WeaponRange[1]) * 0.5f * WorldUnitsPerMeter;
        constexpr std::array<std::pair<float, float>, 4> Sides{
            {{1.0f, 0.0f}, {-1.0f, 0.0f}, {0.0f, 1.0f}, {0.0f, -1.0f}}};
        constexpr int32_t MostTries = 400;
        int32_t shotDown = 0;

        for (int32_t tries = 0; tries < MostTries && shotDown < flights; tries++)
        {
            shooter.NumWeaponFireChunks[0] = 0;
            fired.ReadyTime = 0.0f;
            const auto [x, y] = Sides[static_cast<size_t>(tries) % Sides.size()];
            MCVector3D beside = shooter.GetPosition();
            beside.X += x * apart;
            beside.Y += y * apart;
            target->SetPosition(beside);
            const int32_t before = shooter.AmmoTypeTotal[static_cast<size_t>(fired.AmmoIndex)].CurAmount;
            shooter.FireWeapon(target, 0.0f, weapon, 0, -1, std::nullopt);
            const int32_t round = before - shooter.AmmoTypeTotal[static_cast<size_t>(fired.AmmoIndex)].CurAmount;
            REQUIRE_EQ(shooter.NumWeaponFireChunks[0], round);

            if (round == 0)
            {
                continue;
            }

            MCWeaponFireChunk shot;
            shot.Init();
            shot.Data = shooter.WeaponFireChunks[0][0];
            shot.Unpack(shooter);

            if (shot.Hit != 0)
            {
                shotDown++;
                CHECK_EQ(shot.NumMissilesPastAms, 0);
                CHECK(shot.NumAntiMissileShots > 0);
                CHECK_EQ(shot.TargetId, target->NetRosterIndex);

                // The shot as a guest's game replays it, from before it: its round spent there too.
                MCAmmoTally& ammo = shooter.AmmoTypeTotal[static_cast<size_t>(fired.AmmoIndex)];
                ammo.CurAmount = before;
                fired.ReadyTime = 0.0f;
                MultiPlayer()->IsServer = false;
                const std::array<uint64_t, 1> sent = {shooter.WeaponFireChunks[0][0]};
                shooter.AddWeaponFireChunks(1, sent);
                shooter.UpdateWeaponFireChunks(1);
                shooter.NumWeaponFireChunks[1] = 0;
                MultiPlayer()->IsServer = true;
                CHECK_EQ(before - ammo.CurAmount, round);
            }
        }

        CHECK_EQ(shotDown, flights);
    }
}

/// <summary>
/// Missiles the target's anti-missile systems take out whole are sent to a match's guests as any shot is (the scan's
/// co-op 12): nothing was, so on a guest's game the 'Mech or vehicle kept the round, and the target the ammunition that
/// stopped it, and a weapon the server's game had empty still showed rounds.
/// </summary>
TEST_CASE_ISOLATED("game: a 'Mech's and a vehicle's missiles all shot down still spend their round on every game")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    REQUIRE(MCTestGame::StartMission(1));
    const std::shared_ptr<MCMover> mech = FirstArmed(MCObjectClass::BattleMech);
    const std::shared_ptr<MCMover> vehicle = FirstArmed(MCObjectClass::GroundVehicle);
    REQUIRE(mech != nullptr);
    REQUIRE(vehicle != nullptr);
    const auto game = std::make_shared<MCMultiPlayer>();
    game->IsServer = true;
    MCGameContext::Current().SetMultiPlayer(game);
    game->AddToMoverRoster(mech);
    game->AddToMoverRoster(vehicle);
    constexpr int32_t Flights = 5;

    {
        MCTest::Scope part("the 'Mech's");
        CheckFlightsShotDown(*mech, vehicle, Flights);
    }

    {
        MCTest::Scope part("the vehicle's");
        CheckFlightsShotDown(*vehicle, mech, Flights);
    }

    MCGameContext::Current().SetMultiPlayer(nullptr);
}

/// <summary>
/// An ammunition truck's round of repairs on a guest's game gives its unit ammunition alone, as the server's did (the
/// scan's multiplayer 6: the guest looked for the truck's mark in the points spent, so it mended armor too, and the unit
/// stood stronger there than on the server's); a repair truck's round mends armor.
/// </summary>
TEST_CASE_ISOLATED("game: an ammunition truck's round on a guest's game reloads its unit and mends nothing")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    REQUIRE(MCTestGame::StartMission(1));
    const std::shared_ptr<MCMover> mech = FirstArmed(MCObjectClass::BattleMech);
    REQUIRE(mech != nullptr);
    REQUIRE(mech->NumAmmoTypes() > 0);
    const auto game = std::make_shared<MCMultiPlayer>();
    game->NumMovers = 1;
    game->MoverRoster[0] = mech;
    mech->NetRosterIndex = 0;
    MCGameContext::Current().SetMultiPlayer(game);
    const int32_t players = NumLanPlayers;
    NumLanPlayers = 2;
    const auto round = [&game](int32_t cause)
    {
        constexpr float Points = 10.0f;
        MCWeaponHitChunk refit = EmptyWeaponHitChunk();
        refit.Cause = static_cast<int8_t>(cause);
        refit.Damage = Points;
        refit.Refit = 1;
        game->WeaponHitChunks.clear();
        game->AddWeaponHitChunk(refit);
        std::vector<uint8_t> message = Message(MCMPMessageType::WeaponHitUpdate, {0, 0, 0, 0, 0, 0, 1});
        PutWord(message, game->WeaponHitChunks.front());
        HandleAppWeaponHitUpdate(1, message);
    };

    const auto totalAmmo = [&mech]
    {
        int32_t total = 0;

        for (const MCAmmoTally& ammo : mech->AmmoTypeTotal)
        {
            total += ammo.CurAmount;
        }

        return total;
    };

    mech->Armor[MechHead].CurArmor = 0.0f;
    const MCAmmoTally& ammo = mech->AmmoTypeTotal.front();
    mech->ReduceAmmo(ammo.MasterId, ammo.CurAmount);
    const int32_t before = totalAmmo();
    round(AmmoRefitCause);
    CHECK_EQ(mech->Armor[MechHead].CurArmor, 0.0f);
    CHECK(totalAmmo() > before);
    round(RefitCause);
    CHECK(mech->Armor[MechHead].CurArmor > 0.0f);
    NumLanPlayers = players;
    MCGameContext::Current().SetMultiPlayer(nullptr);
}

/// <summary>The multiplayer game is a context system: absent in a single-player game, a scope's own while it lasts.</summary>
TEST_CASE("network: the multiplayer game is the context's, and gone with it")
{
    CHECK(MultiPlayer() == nullptr);

    {
        MCTestContextScope scope;
        MCMultiPlayer& game = InstallGame(scope);
        CHECK(MultiPlayer().get() == &game);
        // A new game: nobody checked in, no team, no roles yet.
        CHECK_EQ(game.CheckInId, -1);
        CHECK_EQ(game.HomeTeam, -1);
        CHECK(!game.IsServer);
        CHECK_EQ(NumLanPlayers, 1);
        CHECK(game.SessionManager == nullptr);
        scope.Context().SetMultiPlayer(nullptr);
        CHECK(MultiPlayer() == nullptr);
    }

    CHECK(MultiPlayer() == nullptr);
}

/// <summary>
/// A message is built over the last one in the buffer: the original wrote only the fields it set, so the others keep the
/// earlier message's bytes, and the header is the new type's.
/// </summary>
TEST_CASE("network: a message built in the buffer keeps the bytes of the fields it doesn't set")
{
    MCTestContextScope scope;
    MCMultiPlayer& game = InstallGame(scope);
    game.MsgBuffer.fill(0xab);
    auto start = game.StartGuaranteedMessage<MCMPStartScenarioMessage>(MCMPMessageType::StartScenario);
    CHECK_EQ(start.Header, GuaranteedHeader(MCMPMessageType::StartScenario));
    CHECK_EQ(start.PlayerValues[5], static_cast<int32_t>(0xabababab));
    CHECK_EQ(start.MoverFlags[23], 0xab);
    start.PlayerValues[0] = 7;
    game.PutMessage(start);
    CHECK_EQ(ReadLinkupMessage<MCMPStartScenarioMessage>(game.Built(sizeof(start))).PlayerValues[0], 7);
    CHECK_EQ(ReadLinkupMessage<MCMPStartScenarioMessage>(game.Built(sizeof(start))).PlayerValues[1],
             static_cast<int32_t>(0xabababab));
    // Past the layout the buffer is untouched (a mission name goes there).
    CHECK_EQ(game.MsgBuffer[sizeof(start)], 0xab);
    // A plain message sets only its header word.
    game.MsgBuffer.fill(0xab);
    game.StartPlainMessage(MCMPMessageType::MoverUpdate);
    CHECK_EQ(LinkupHeaderOf(game.Built(2)), PlainHeader(MCMPMessageType::MoverUpdate));
    CHECK_EQ(game.MsgBuffer[2], 0xab);
}

/// <summary>
/// A client applies the server's mover update: each rostered mover gets its move chunk, its status chunk with the
/// update's age, and its pilot the id of the order it runs. An update older than the last one is dropped. Port-only
/// (Redux HD): a mover not in play (a match map's unit its script hasn't brought in) gets no chunks.
/// </summary>
TEST_CASE("network: a client hands each mover its move and status chunks and drops an older update")
{
    ClientGame client;
    MCMultiPlayer& game = *client.Game;
    const auto first = std::make_shared<FakeMover>();
    const auto second = std::make_shared<FakeMover>();
    game.AddToMoverRoster(first);
    game.AddToMoverRoster(second);
    CHECK_EQ(second->NetRosterIndex, 1);
    game.MoverUpdateSequence = 4;

    // Update 6: two move chunks, two status chunks, two order ids.
    std::vector<uint8_t> update = Message(MCMPMessageType::MoverUpdate, {6, 0});
    PutWord(update, 0x11111111);
    PutWord(update, 0x22222222);
    PutWord(update, 0x33333333);
    PutWord(update, 0x44444444);
    update.push_back(9);
    update.push_back(12);
    HandleAppMoverUpdate(1, update);
    CHECK_CALLED_WITH(first->MoveChunks, 0x11111111u);
    CHECK_CALLED_WITH(second->MoveChunks, 0x22222222u);
    // Two updates (4 and 5) were missed: the status is two updates old.
    CHECK_CALLED_WITH(first->StatusChunks, 2, 0x33333333u);
    CHECK_CALLED_WITH(second->StatusChunks, 2, 0x44444444u);
    CHECK_EQ(first->FakePilot->LastTacOrderId, 9);
    CHECK_EQ(second->FakePilot->LastTacOrderId, 12);
    CHECK_EQ(int{game.MoverUpdateSequence}, 7);

    // Update 5 arrives late: nothing happens.
    update[2] = 5;
    HandleAppMoverUpdate(1, update);
    CHECK_CALLED(first->MoveChunks, 1);
    CHECK_EQ(int{game.MoverUpdateSequence}, 7);

    // The server sends these; it doesn't apply them, but counts on from them.
    game.IsServer = true;
    update[2] = 8;
    HandleAppMoverUpdate(1, update);
    CHECK_CALLED(first->MoveChunks, 1);
    CHECK_EQ(int{game.MoverUpdateSequence}, 9);

    // Update 9 with the second mover not in play: only the first takes its chunks.
    game.IsServer = false;
    second->SetExists(0);
    update[2] = 9;
    HandleAppMoverUpdate(1, update);
    CHECK_CALLED(first->MoveChunks, 2);
    CHECK_CALLED(first->StatusChunks, 2);
    CHECK_CALLED(second->MoveChunks, 1);
    CHECK_CALLED(second->StatusChunks, 1);
}

/// <summary>
/// The server sends the next mover update early once a mover whose last chunk said its move goes on past it has more of
/// it planned: its next path or leg, or its wait over (its paths changed since). A chunk that said the move ends there,
/// or a mover whose paths stand as they were, waits for the update's time.
/// </summary>
TEST_CASE("network: the server sends a mover's next cells early once the move it said goes on has more planned")
{
    ClientGame server;
    MCMultiPlayer& game = *server.Game;
    game.IsServer = true;
    const auto mover = std::make_shared<FakeMover>();
    game.AddToMoverRoster(mover);
    MCMechWarrior& pilot = *mover->FakePilot;
    CHECK(!game.MoverCellsAwaited());

    mover->MoveChunk.Word = MCChunkWord::GoesOn;
    mover->MoveChunk.Paths = MCChunkPaths::Of(pilot);
    CHECK(!game.MoverCellsAwaited());

    // The next leg planned.
    constexpr int32_t LegSteps = 5;
    pilot.MoveOrders.Path[1]->NumStepsWhenNotPaused = LegSteps;
    CHECK(game.MoverCellsAwaited());

    // Sent: the chunk it gets now is built from the paths as they stand.
    mover->MoveChunk.Paths = MCChunkPaths::Of(pilot);
    CHECK(!game.MoverCellsAwaited());

    // A wait over: the path paused, then walked on.
    pilot.MoveOrders.Path[0]->NumStepsWhenNotPaused = LegSteps;
    mover->MoveChunk.Paths = MCChunkPaths::Of(pilot);
    pilot.MoveOrders.Path[0]->NumSteps = LegSteps;
    CHECK(game.MoverCellsAwaited());

    // A chunk that said the move ends there is no reason to send early.
    mover->MoveChunk.Word = MCChunkWord::EndsHere;
    CHECK(!game.MoverCellsAwaited());
}

namespace
{
    /// <summary>
    /// A host in a running match with one guest: what it tells the guest is noted by its type, sent nowhere and
    /// unverified until the test says otherwise. Its mover and turret updates are off.
    /// </summary>
    struct HostGame : ClientGame
    {
        HostGame()
        {
            constexpr uint32_t GuestPlayer = 2;
            constexpr float NeverSeconds = 1.0e6f;
            constexpr float WorldStateSeconds = 0.33f;
            MCMultiPlayer& game = *Game;
            REQUIRE_EQ(game.Start(), 0);
            game.IsServer = true;
            game.NextMoverUpdateTime = NeverSeconds;
            game.NextTurretUpdateTime = NeverSeconds;
            game.WorldStateUpdateFrequency = WorldStateSeconds;
            MCSessionManager& session = *game.SessionManager;
            session.HasPlayerNumber = true;

            // The guest alone: the session's own player isn't made here, so it isn't listed.
            Guest = std::make_shared<MCFidpPlayer>(GuestPlayer, DPNAME{std::string("Guest"), std::nullopt}, 0);
            Guest->PlayerNumber = 1;
            session.Players.push_back(Guest);
            session.SendFault = [this](uint32_t, std::span<const uint8_t> message)
            {
                Sent.push_back(static_cast<MCMPMessageType>(message[0]));
                return MCSessionManager::MCSendFault{.Lost = true};
            };

            ScenarioTime = BeganAt;
            game.NextWorldStateUpdateTime = BeganAt + WorldStateSeconds;
        }

        ~HostGame() { ScenarioTime = SavedTime; }

        /// <summary>
        /// Plays frames until the host sends something: how many, <see cref="NothingSent"/> when it sends nothing before
        /// its next world-state update is due, which must leave it a frame to play.
        /// </summary>
        int32_t FramesToSend()
        {
            REQUIRE(ScenarioTime + FrameSeconds < Game->NextWorldStateUpdateTime);
            Sent.clear();

            for (int32_t frame = 1; ScenarioTime + FrameSeconds < Game->NextWorldStateUpdateTime; ++frame)
            {
                ScenarioTime += FrameSeconds;
                Game->UpdateClients();

                if (!Sent.empty())
                {
                    return frame;
                }
            }

            return NothingSent;
        }

        /// <summary>
        /// Plays frames until the host sends something: whether it does as the least time from the sending at
        /// <paramref name="last"/> is over, neither sooner nor more than a frame later.
        /// </summary>
        bool SendsAfterLeastTime(float last)
        {
            constexpr float Rounding = 1.0e-4f;
            const bool sent = FramesToSend() != NothingSent;
            const float waited = ScenarioTime - last;
            return sent && waited > MCMultiPlayer::EarlyShotsSeconds - Rounding &&
                   waited < MCMultiPlayer::EarlyShotsSeconds + FrameSeconds + Rounding;
        }

        /// <summary>Plays on to the world-state update that's due next.</summary>
        void PlayUpdate()
        {
            Sent.clear();
            ScenarioTime = Game->NextWorldStateUpdateTime + FrameSeconds;
            Game->UpdateClients();
        }

        static constexpr float FrameSeconds = 1.0f / 60.0f;
        static constexpr float BeganAt = 100.0f;
        static constexpr int32_t NothingSent = -1;
        const float SavedTime = ScenarioTime;
        std::shared_ptr<MCFidpPlayer> Guest;
        /// <summary>The types of what was sent, in order.</summary>
        std::vector<MCMPMessageType> Sent;
    };
}

/// <summary>
/// Port-only (Redux HD; the workspace's SPEC-coop.md, "The script"): a co-op player's strike called before the script sets
/// the strikes left goes to the guests before the count does, so theirs ends as the host's; with none held the count waits
/// for the next update, as the script's other effects do. Red before: the count first, then the strike off it.
/// </summary>
TEST_CASE("network: a co-op strike goes to the guests before the count its script sets after it")
{
    HostGame host;
    MCMultiPlayer& game = *host.Game;
    const MCFeaturesInForce coop(MCMatchFeature::Coop);
    MCAblEffects::ForgetKept();
    constexpr int32_t SmallStrike = 0;
    constexpr int32_t Left = 2;
    constexpr int32_t TakenAway = -1;

    // (One that adds strikes, or takes them away, as one that sets them.)
    for (const MCAblEffect& change :
         {MCAblEffect{.Routine = MCAblRoutineKey::SetStrikes, .Integers = {0, SmallStrike, Left}},
          MCAblEffect{.Routine = MCAblRoutineKey::AddStrikes, .Integers = {0, SmallStrike, TakenAway}}})
    {
        host.Sent.clear();
        MCAblEffects::Tell(change);
        CHECK(host.Sent.empty());
        game.SendHeldUpdates();
        CHECK(host.Sent == std::vector{MCMPMessageType::CoopEffects});

        // (A computer's too, off the map's own.)
        for (const int8_t type : {MCWorldStateChunk::Artillery, MCWorldStateChunk::ComputerArtillery})
        {
            host.Sent.clear();
            MCWorldStateChunk strike;
            strike.Type = type;
            strike.TileRow = 100;
            strike.TileCol = 200;
            strike.Param1 = SmallStrike;
            strike.Param2 = -1;
            CHECK_EQ(game.AddWorldStateChunk(strike), 1);
            MCAblEffects::Tell(change);
            CHECK(host.Sent == std::vector{MCMPMessageType::WorldStateUpdate});
            game.SendHeldUpdates();
            const std::vector both = {MCMPMessageType::WorldStateUpdate, MCMPMessageType::CoopEffects};
            CHECK(host.Sent == both);
        }
    }
}

/// <summary>
/// Port-only (Redux HD): a host sends its guests shots, hits and critical hits as they happen, not at the next
/// world-state update's time, each early sending at least MCMultiPlayer::EarlyShotsSeconds after the last, with all else
/// it holds in the update's order. The update keeps its own time, and what isn't a shot or a hit waits for it.
/// </summary>
TEST_CASE("network: a host sends its guests shots and hits as they happen")
{
    HostGame host;
    MCMultiPlayer& game = *host.Game;
    const auto mover = std::make_shared<FakeMover>();
    const auto turret = std::make_shared<MCTurret>();
    game.AddToMoverRoster(mover);
    game.AddToTurretRoster(turret);
    constexpr std::array<uint64_t, 1> Shot = {1};
    constexpr std::array<uint8_t, 1> Critical = {1};

    // Nothing held, and something that is no shot, each through an interval of its own: the update's time.
    CHECK_EQ(host.FramesToSend(), HostGame::NothingSent);
    host.PlayUpdate();
    CHECK(host.Sent.empty());
    game.WorldStateChunks.push_back(1);
    CHECK_EQ(host.FramesToSend(), HostGame::NothingSent);
    host.PlayUpdate();
    CHECK(host.Sent == std::vector{MCMPMessageType::WorldStateUpdate});

    // A shot straight after an update waits for the least time between two, and a hit straight after that early one too.
    const float updateDue = game.NextWorldStateUpdateTime;
    float last = ScenarioTime;
    mover->AddWeaponFireChunks(0, Shot);
    CHECK(host.SendsAfterLeastTime(last));
    CHECK(host.Sent == std::vector{MCMPMessageType::MoverWeaponFireUpdate});
    CHECK(!game.HoldsShots());
    last = ScenarioTime;
    game.WeaponHitChunks.push_back(1);
    CHECK(host.SendsAfterLeastTime(last));
    CHECK(host.Sent == std::vector{MCMPMessageType::WeaponHitUpdate});

    // The update keeps its own time, however soon after an early one.
    CHECK_EQ(game.NextWorldStateUpdateTime, updateDue);
    game.WeaponHitChunks.push_back(1);
    host.PlayUpdate();
    CHECK(host.Sent == std::vector{MCMPMessageType::WeaponHitUpdate});

    // Long after the last sending, at once.
    ScenarioTime += MCMultiPlayer::EarlyShotsSeconds + HostGame::FrameSeconds;
    game.WeaponHitChunks.push_back(1);
    CHECK_EQ(host.FramesToSend(), 1);
    CHECK(host.Sent == std::vector{MCMPMessageType::WeaponHitUpdate});

    // A turret's shot and a critical hit alone too.
    host.PlayUpdate();
    turret->AddWeaponFireChunks(0, Shot);
    CHECK(host.SendsAfterLeastTime(ScenarioTime));
    CHECK(host.Sent == std::vector{MCMPMessageType::TurretWeaponFireUpdate});
    host.PlayUpdate();
    mover->AddCriticalHitChunks(0, Critical);
    CHECK(host.SendsAfterLeastTime(ScenarioTime));
    CHECK(host.Sent == std::vector{MCMPMessageType::MoverCriticalHitUpdate});

    // All of it at once, in the update's order.
    const std::vector updateOrder = {MCMPMessageType::WorldStateUpdate, MCMPMessageType::MoverWeaponFireUpdate,
                                     MCMPMessageType::TurretWeaponFireUpdate, MCMPMessageType::WeaponHitUpdate,
                                     MCMPMessageType::MoverCriticalHitUpdate};
    host.PlayUpdate();
    CHECK(host.Sent.empty());
    mover->AddCriticalHitChunks(0, Critical);
    game.WeaponHitChunks.push_back(1);
    turret->AddWeaponFireChunks(0, Shot);
    mover->AddWeaponFireChunks(0, Shot);
    game.WorldStateChunks.push_back(1);
    CHECK(host.SendsAfterLeastTime(ScenarioTime));
    CHECK(host.Sent == updateOrder);

    // The next match's clock starts again from 0: its first shots and mover update wait for nothing from the last one's.
    CHECK(game.NextEarlyShotsTime > 0.0f);
    game.LastMoverUpdateTime = ScenarioTime;
    game.ResetForNewGame();
    CHECK_EQ(game.NextEarlyShotsTime, 0.0f);
    CHECK(!game.LastMoverUpdateTime.has_value());
    game.NextEarlyShotsTime = ScenarioTime;
    game.LastMoverUpdateTime = ScenarioTime;
    game.InitStartupParameters();
    CHECK_EQ(game.NextEarlyShotsTime, 0.0f);
    CHECK(!game.LastMoverUpdateTime.has_value());
}

/// <summary>
/// Port-only (Redux HD): with a guest MCMultiPlayer::EarlyShotsMostUnverified messages behind, its host's shots wait for
/// the world-state update, as 1998's did, so they bring it no nearer being removed; caught up, or gone, they go as they
/// happen again.
/// </summary>
TEST_CASE("network: a host's shots wait for its update while a guest is behind")
{
    HostGame host;
    MCMultiPlayer& game = *host.Game;
    const MCSessionManager& session = *game.SessionManager;
    constexpr int32_t Most = MCMultiPlayer::EarlyShotsMostUnverified;
    const auto mover = std::make_shared<FakeMover>();
    const auto turret = std::make_shared<MCTurret>();
    game.AddToMoverRoster(mover);
    game.AddToTurretRoster(turret);
    const auto shotFrames = [&]
    {
        host.PlayUpdate();
        game.WeaponHitChunks.push_back(1);
        return host.FramesToSend();
    };

    // The guest verifies its oldest until it's so many behind.
    const auto catchUpTo = [&](int32_t behind)
    {
        while (session.MostUnverified() > behind)
        {
            REQUIRE(host.Guest->RemoveFromVerifyList(host.Guest->SendCountOf(*host.Guest->VerifyList.front())) !=
                    nullptr);
        }

        CHECK_EQ(session.MostUnverified(), behind);
    };

    CHECK_EQ(session.MostUnverified(), 0);

    // Unverified, they mount up, one a shot, to one under the most.
    for (int32_t behind = 1; behind < Most; behind++)
    {
        CHECK(shotFrames() != HostGame::NothingSent);
        CHECK_EQ(session.MostUnverified(), behind);
    }

    // Several messages at once from there: they go together, past the most, and the next shot waits for the update.
    constexpr std::array<uint64_t, 1> Shot = {1};
    host.PlayUpdate();
    mover->AddWeaponFireChunks(0, Shot);
    turret->AddWeaponFireChunks(0, Shot);
    game.WeaponHitChunks.push_back(1);
    CHECK(host.FramesToSend() != HostGame::NothingSent);
    const auto together = static_cast<int32_t>(host.Sent.size());
    CHECK(together > 1);
    CHECK_EQ(session.MostUnverified(), Most - 1 + together);
    CHECK_EQ(shotFrames(), HostGame::NothingSent);
    host.PlayUpdate();
    CHECK(host.Sent == std::vector{MCMPMessageType::WeaponHitUpdate});

    // Caught up to the most, they still wait; to one under it, they go as they happen.
    catchUpTo(Most);
    CHECK_EQ(shotFrames(), HostGame::NothingSent);
    host.PlayUpdate();
    catchUpTo(Most - 1);
    CHECK(shotFrames() != HostGame::NothingSent);

    // What waits to be sent it counts too (a co-op campaign's save).
    host.Guest->Waiting.resize(static_cast<size_t>(Most));
    CHECK(session.MostUnverified() > Most);
    host.Guest->Waiting.clear();

    // Removed from the game, it holds no one up.
    game.WeaponHitChunks.clear();
    CHECK(session.MostUnverified() > 0);
    host.Guest->HasPlayerNumber = false;
    CHECK_EQ(session.MostUnverified(), 0);
}

namespace
{
    /// <summary>
    /// A match's host with one of its player's 'Mechs in a mission that plays as single player's: its mover updates
    /// alone, kept as its guests get them and sent nowhere.
    /// </summary>
    struct MCToldOrders
    {
        /// <summary>A mover update: when it went, and the order it says the 'Mech is on.</summary>
        struct MCUpdate
        {
            float Time = 0.0f;
            int32_t Order = 0;
        };

        explicit MCToldOrders(float regularSeconds)
        {
            constexpr float NeverSeconds = 1.0e6f;
            REQUIRE(MCTestGame::StartMission(MCBusyBattle::StageSegment));
            Mech = std::dynamic_pointer_cast<MCBattleMech>(GetMoverFromPartId(MCBusyBattle::PlayerPart));
            REQUIRE(Mech != nullptr);
            Pilot = Mech->GetPilot();
            Game = std::make_shared<MCMultiPlayer>();
            REQUIRE_EQ(Game->Start(), 0);
            Game->IsServer = true;
            Game->InMission = true;
            Game->MoverUpdateFrequency = regularSeconds;
            Game->NextMoverUpdateTime = ScenarioTime;
            Game->NextWorldStateUpdateTime = NeverSeconds;
            Game->NextTurretUpdateTime = NeverSeconds;
            Game->AddToMoverRoster(Mech);
            Game->SessionManager->SendFault = [this](uint32_t, std::span<const uint8_t> message)
            {
                // One mover: the header word, the update's number, its move, its status and its order.
                constexpr size_t OrderOffset = 12;
                REQUIRE_EQ(message.size(), OrderOffset + 1);
                Updates.push_back({.Time = ScenarioTime, .Order = message[OrderOffset]});
                Guest->UpdateClientOrderQueue(message[OrderOffset]);
                return MCSessionManager::MCSendFault{.Lost = true};
            };
        }

        /// <summary>A frame of the mission, then the host's updates.</summary>
        void Frame(float seconds)
        {
            MCTestGame::RunFrame(seconds);
            Game->UpdateClients();
        }

        /// <summary><paramref name="order"/>, numbered, as the host takes a guest's: on the guest's own queue till told.</summary>
        void Give(MCTacticalOrder order)
        {
            order.Id = ++LastId;
            REQUIRE(Guest->QueuedOrders.Push({.Id = order.Id, .Point = order.GetWayPoint(0)}));
            Pilot->SetPlayerTacOrder(order, 0);
        }

        /// <summary>
        /// <paramref name="order"/> queued behind the 'Mech's others (a shift-click), as the host's game takes a guest's:
        /// on the guest's own queue till told.
        /// </summary>
        void Queue(MCTacticalOrder order)
        {
            REQUIRE_EQ(Pilot->NextTacOrderId, LastId + 1);
            REQUIRE(Guest->QueuedOrders.Push({.Id = ++LastId, .Point = order.GetWayPoint(0)}));
            MCGameContext::Current().SetMultiPlayer(Game);
            Mech->HandleTacticalOrder(order, 1, 1);
            MCGameContext::Current().SetMultiPlayer(nullptr);
        }

        /// <summary>
        /// A player's order of <paramref name="code"/> to the first open ground <paramref name="metres"/> away that the
        /// 'Mech can walk to, round the compass.
        /// </summary>
        MCTacticalOrder To(MCTacticalOrderCode code, float metres) const
        {
            return To(code, metres, Mech->GetPosition());
        }

        /// <summary>The same, that far from <paramref name="from"/>.</summary>
        static MCTacticalOrder To(MCTacticalOrderCode code, float metres, const MCVector3D& from)
        {
            constexpr int32_t FullTurn = 360;
            constexpr int32_t TurnStep = 5;
            MCVector3D goal = from;
            bool open = false;

            for (int32_t degrees = 0; degrees < FullTurn && !open; degrees += TurnStep)
            {
                const double angle = 2.0 * std::numbers::pi * degrees / FullTurn;
                goal.X = static_cast<float>(from.X + std::cos(angle) * metres * WorldUnitsPerMeter);
                goal.Y = static_cast<float>(from.Y + std::sin(angle) * metres * WorldUnitsPerMeter);
                open = GameMap().CellPassable(goal) != 0 && GlobalMoveMap().Connects(from, goal);
            }

            REQUIRE(open);
            goal.Z = MCTerrain::GetTerrainElevation(goal);
            MCTacticalOrder order;
            order.Reset(MCOrderOrigin::Player, code, 0);
            order.SetWayPoint(0, goal);
            order.MoveParams.Wait = 0;
            return order;
        }

        std::shared_ptr<MCBattleMech> Mech;
        std::shared_ptr<MCMechWarrior> Pilot;
        std::shared_ptr<MCMultiPlayer> Game;
        /// <summary>The guest's own of that pilot, whose queue holds its orders till the host's word of them.</summary>
        std::shared_ptr<MCMechWarrior> Guest = std::make_shared<MCMechWarrior>();
        std::vector<MCUpdate> Updates;
        int32_t LastId = 0;
    };

    /// <summary>Seconds between a match's regular mover updates on a fast connection, and of a frame at 60 a second.</summary>
    constexpr float MatchUpdateSeconds = 0.2f;
    constexpr float ShortFrame = 1.0f / 60.0f;
}

/// <summary>
/// A player's order that is over before an update tells of it (a stop, done as it's taken) is told by its number all the
/// same, once: the guest's game takes it off its queue (OB-316). Red before: it was told as no order, and the guest's
/// marker of it stayed till its next.
/// </summary>
TEST_CASE_ISOLATED("game: a player's order over before the host tells of it still leaves the guest's queue (OB-316)")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    MCToldOrders host(MatchUpdateSeconds);
    constexpr float AfterUpdate = 3.0f * MatchUpdateSeconds;

    // To straight after an update: the next may not go till the order is over.
    const auto toUpdate = [&host]
    {
        for (host.Updates.clear(); host.Updates.empty();)
        {
            host.Frame(ShortFrame);
        }

        host.Updates.clear();
    };

    // A stop, and a way point the 'Mech is at already.
    for (const bool stop : {true, false})
    {
        MCTest::Scope scope(stop ? "a stop" : "a way point it is at");
        MCTacticalOrder order;

        if (stop)
        {
            order.Reset(MCOrderOrigin::Player, MCTacticalOrderCode::Stop, 0);
        }
        else
        {
            order = host.To(MCTacticalOrderCode::MoveToPoint, 0.0f);
        }

        toUpdate();
        host.Give(order);
        const float from = ScenarioTime;

        while (ScenarioTime < from + AfterUpdate)
        {
            host.Frame(ShortFrame);
            REQUIRE(
                (!host.Updates.empty() || host.Pilot->CurTacOrder.Id == 0 || ScenarioTime < from + 3.0f * ShortFrame));
        }

        REQUIRE(host.Updates.size() >= 2);
        CHECK_EQ(host.Pilot->CurTacOrder.Id, 0);
        CHECK_EQ(std::ranges::count(host.Updates, host.LastId, &MCToldOrders::MCUpdate::Order), 1);
        CHECK_EQ(host.Updates.back().Order, 0);
        CHECK(host.Guest->QueuedOrders.Empty());
    }

    // A jump out of reach refused and the stop after it, both over before an update: it tells of the stop, the later,
    // and both leave the queue (told of the jump, the guest kept the stop's marker).
    constexpr float PastReach = 3.0f;
    const auto reach = static_cast<float>(host.Mech->JumpReachMeters());
    MCTacticalOrder stop;
    stop.Reset(MCOrderOrigin::Player, MCTacticalOrderCode::Stop, 0);
    toUpdate();
    host.Give(host.To(MCTacticalOrderCode::JumpToPoint, PastReach * reach));

    while (host.Pilot->RefusedTacOrderId == 0)
    {
        host.Frame(ShortFrame);
        REQUIRE(host.Updates.empty());
    }

    host.Give(stop);

    for (const float from = ScenarioTime; ScenarioTime < from + AfterUpdate;)
    {
        host.Frame(ShortFrame);
    }

    REQUIRE(!host.Updates.empty());
    CHECK_EQ(host.Updates.front().Order, host.LastId);
    CHECK_EQ(host.Updates.back().Order, 0);
    CHECK(host.Guest->QueuedOrders.Empty());
}

/// <summary>
/// Port fix (Redux HD): a jump a guest queues at the end of a long walk is made there, its reach judged where it starts
/// from, as in single player; one out of reach from there is refused as it starts, and told, so the guest's marker goes.
/// Red before: the host judged it as it came, from where the 'Mech stood then, dropped it, and the marker stayed.
/// </summary>
TEST_CASE_ISOLATED("game: a jump a guest queues at the end of a long walk is made there, or refused there")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    constexpr float MostSeconds = 240.0f;
    constexpr float WithinReach = 0.5f;
    constexpr float PastReach = 2.0f;
    MCToldOrders host(MatchUpdateSeconds);
    const int32_t side = HomeTeam()->Alignment;

    for (int32_t part = MCMover::FirstPartId; part < MCMover::EndPartId; part++)
    {
        if (const std::shared_ptr<MCMover> mover = GetMoverFromPartId(part);
            mover != nullptr && mover->GetAlignment() != side)
        {
            mover->SetAwake(0);
        }
    }

    const auto reach = static_cast<float>(host.Mech->JumpReachMeters());

    for (const bool within : {true, false})
    {
        MCTest::Scope scope(within ? "within its reach from there" : "out of its reach from there");
        // Far enough for the jump's end to be out of reach by the host's old look, whichever way it goes.
        const float walkMetres = host.Mech->GetJumpRange() + PastReach * reach;
        const MCTacticalOrder walk = host.To(MCTacticalOrderCode::MoveToPoint, walkMetres);
        const MCTacticalOrder jump = MCToldOrders::To(MCTacticalOrderCode::JumpToPoint,
                                                      (within ? WithinReach : PastReach) * reach, walk.GetWayPoint(0));
        host.Queue(walk);
        host.Queue(jump);
        const int32_t jumpId = host.LastId;
        bool jumped = false;

        for (const float from = ScenarioTime;
             ScenarioTime < from + MostSeconds &&
             !std::ranges::contains(host.Updates, jumpId, &MCToldOrders::MCUpdate::Order);)
        {
            host.Frame(MCBusyBattle::TurnSeconds);
            jumped = jumped || host.Mech->GetStatusChunk().JumpOrder != 0;
        }

        MCVector3D walked = walk.GetWayPoint(0);
        std::cout << std::format("  {:.0f} m walked for, {:.0f} m from its end as the jump is told\n", walkMetres,
                                 host.Mech->DistanceFrom(walked));
        CHECK(std::ranges::contains(host.Updates, jumpId, &MCToldOrders::MCUpdate::Order));
        CHECK_EQ(jumped, within);

        // The jump over: nothing left of either on the guest's map.
        for (const float from = ScenarioTime; ScenarioTime < from + MostSeconds && host.Pilot->CurTacOrder.Id != 0;)
        {
            host.Frame(MCBusyBattle::TurnSeconds);
        }

        host.Frame(MCBusyBattle::TurnSeconds);
        host.Frame(MatchUpdateSeconds);
        CHECK(host.Guest->QueuedOrders.Empty());
        host.Updates.clear();
    }
}

/// <summary>
/// However late a frame, no two mover updates go closer together than the most often they go: the time is counted from
/// the last one sent, an order's early one and the regular one alike. Red before: counted from when the last one was due,
/// one a frame's length after a late one.
/// </summary>
TEST_CASE_ISOLATED("game: a host's mover updates keep their least time apart after a late frame")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    constexpr float LateFrame = 0.15f;
    constexpr float BeforeDue = 0.04f;
    constexpr int32_t Rounds = 8;
    constexpr int32_t FramesAfter = 5;
    constexpr float LeastSeconds = MatchUpdateSeconds * MCMultiPlayer::EarlyMoverUpdateShare;
    constexpr float WalkMetres = 90.0f;
    MCToldOrders host(MatchUpdateSeconds);
    host.Frame(ShortFrame);
    const float from = ScenarioTime;

    for (int32_t round = 0; round < Rounds; round++)
    {
        // The regular update falls due in the late frame, and an order comes just after it.
        while (host.Game->NextMoverUpdateTime > ScenarioTime + BeforeDue)
        {
            host.Frame(ShortFrame);
        }

        host.Frame(LateFrame);
        host.Give(host.To(MCTacticalOrderCode::MoveToPoint, round % 2 == 0 ? WalkMetres : -WalkMetres));

        for (int32_t frame = 0; frame < FramesAfter; frame++)
        {
            host.Frame(ShortFrame);
        }
    }

    float least = MatchUpdateSeconds;

    for (size_t update = 1; update < host.Updates.size(); update++)
    {
        least = std::min(least, host.Updates[update].Time - host.Updates[update - 1].Time);
    }

    std::cout << std::format("  {} updates in {:.2f} s, {:.0f} ms apart at least\n", host.Updates.size(),
                             ScenarioTime - from, least * 1000.0f);
    // (To the clock's rounding.)
    constexpr float Rounding = 0.0005f;
    CHECK(least >= LeastSeconds - Rounding);
    // As many as the regular ones, at least.
    CHECK(static_cast<float>(host.Updates.size()) >= std::floor((ScenarioTime - from) / MatchUpdateSeconds) - 1.0f);
}

/// <summary>
/// An order far across the map is told as its first leg is planned, though the next leg is asked for in the same frame.
/// Red before: any way asked for held it back, till the next leg was planned too.
/// </summary>
TEST_CASE_ISOLATED("game: a long move is told as its first leg is planned, not its second")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    constexpr float FarMetres = 900.0f;
    constexpr int32_t MostFrames = 10;
    constexpr int8_t ByLegs = 2;
    // Half of it since the last update as the order comes: an early one may go, the next one's time long off.
    constexpr float RegularSeconds = 6.0f;
    MCToldOrders host(RegularSeconds);

    while (host.Updates.empty() || ScenarioTime < host.Updates.back().Time + RegularSeconds / 2.0f)
    {
        host.Frame(MCBusyBattle::TurnSeconds);
    }

    host.Give(host.To(MCTacticalOrderCode::MoveToPoint, FarMetres));
    host.Frame(MCBusyBattle::TurnSeconds);
    host.Updates.clear();

    for (int32_t frame = 0; frame < MostFrames && host.Pilot->MoveOrders.PathType == 0; frame++)
    {
        CHECK(host.Updates.empty());
        host.Frame(MCBusyBattle::TurnSeconds);
    }

    REQUIRE_EQ(host.Pilot->MoveOrders.PathType, ByLegs);
    REQUIRE(host.Pilot->MovePathRequest.lock() != nullptr);
    REQUIRE_EQ(std::ssize(host.Updates), 1);
    CHECK_EQ(host.Updates.front().Order, host.LastId);
}

/// <summary>
/// Port-only (Redux HD; the workspace's SPEC-coop.md, "Drift"): a co-op host's shots and hits after its digest wait for
/// the next world-state update, so a guest that takes a digest and what came after it in one pass, up to a third of a
/// second behind, still finds the state the digest tells of. Red before: they went a tenth of a second after it.
/// </summary>
TEST_CASE("network: a co-op host's shots wait for the update after its digest")
{
    HostGame host;
    MCMultiPlayer& game = *host.Game;
    const MCFeaturesInForce coop(MCMatchFeature::Coop);
    const auto shotFrames = [&]
    {
        game.WeaponHitChunks.push_back(1);
        return host.FramesToSend();
    };

    // The digest goes with the update, after the hits it holds.
    const std::vector hitsThenDigest = {MCMPMessageType::WeaponHitUpdate, MCMPMessageType::CoopDigest};
    game.CoopCheck.NextDigestTime = ScenarioTime;
    game.WeaponHitChunks.push_back(1);
    host.PlayUpdate();
    CHECK(host.Sent == hitsThenDigest);
    CHECK_EQ(shotFrames(), HostGame::NothingSent);
    host.PlayUpdate();
    CHECK(host.Sent == std::vector{MCMPMessageType::WeaponHitUpdate});

    // No digest with that one: as they happen.
    CHECK(shotFrames() != HostGame::NothingSent);
}

namespace
{
    /// <summary>The hits weapon hit update <paramref name="message"/> tells of, ejections (co-op's kind) or the rest.</summary>
    int32_t HitsIn(std::span<const uint8_t> message, bool ejections)
    {
        // The header, the count, then a word a hit (HandleAppWeaponHitUpdate).
        constexpr size_t FirstHitAt = 9;
        int32_t hits = 0;

        for (size_t at = FirstHitAt; at + sizeof(uint32_t) <= message.size(); at += sizeof(uint32_t))
        {
            MCWeaponHitChunk hit = EmptyWeaponHitChunk();
            hit.Data = ReadLinkupMessage<uint32_t>(message.subspan(at));
            hit.Unpack();
            hits += (hit.Ejection != 0) == ejections ? 1 : 0;
        }

        return hits;
    }
}

/// <summary>
/// Port-only (Redux HD): a match's pilot who ejects comes to the same end on a guest's game as on the host's, alive or
/// dead by the last of his wounds, whichever of a hit on his cockpit and his ejection was first. Where every game takes
/// it so, the critical hits and the ejection go among the hits, in their order (MCMatchFeature::HitsInOrder), and the
/// unit's update's flag is left alone. Red before: with the update going in the same pass, or another pilot ejecting
/// before it went, the guest's pilot came to the other end; with a critical hit that wounded him told of in one pass with
/// his ejection; and with his ammunition blown up, whose damage put him out there before its wounds.
///
/// With an older game in the match, the ejection goes to the guests in its unit's next update, the hits in messages of
/// their own: the host sends the hits it holds as he ejects, and none early for a tenth of a second after, by when the
/// update that tells of an ordered one has gone (one that a hit forced the guest's game makes itself). Red before: each
/// of the first three came out the other way on the guest. The two above still do there: they're counted, not held.
/// </summary>
TEST_CASE_ISOLATED("game: a match's pilot who ejects comes to the same end on a guest's game as on the host's")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    REQUIRE(MCTestGame::StartMission(MCBusyBattle::StageSegment));
    constexpr uint32_t GuestPlayer = 2;
    constexpr float FrameSeconds = 1.0f / 60.0f;
    constexpr float MoverSeconds = 0.2f;
    constexpr float WorldStateSeconds = 0.33f;
    constexpr float DeadlyWounds = 6.0f;
    constexpr int32_t Ejected = 3;
    constexpr int32_t Dead = 4;
    constexpr int16_t LoadedRounds = 100;
    const int32_t players = NumLanPlayers;

    struct MCMoment
    {
        std::string_view Name;
        float Wounds = 0.0f;
        int32_t EscapesThruEjection = 0;
        /// <summary>The seconds from the moment to the host's next early shots, and to its next mover update's time.</summary>
        float ToEarlyShots = 0.0f;
        float ToMoverUpdate = 0.0f;
        /// <summary>His player orders him out before the hit, or after it (never, where the hit ejects him).</summary>
        bool OrderedBefore = false;
        bool OrderedAfter = false;
        /// <summary>His wounds and status then (MCMechWarrior::Status), on both games.</summary>
        float EndWounds = 0.0f;
        int32_t EndStatus = 0;
        /// <summary>Another pilot ejects straight after, before the update that tells of him may go.</summary>
        bool AnotherAfter = false;
        /// <summary>With an older game in the match, the guest's pilot may come to the other end.</summary>
        bool RacedWithOlder = false;
        /// <summary>The hit is a critical one on his 'Mech's ammunition (two wounds), not one on his cockpit (one).</summary>
        bool OnAmmunition = false;
        /// <summary>
        /// That ammunition's rounds all there, and no CASE to vent them: they blow up, and the damage passed on to the
        /// centre torso puts him out. What else it blows up wounds him too: his end is the host's, whatever it is.
        /// </summary>
        bool Loaded = false;
        /// <summary>The seconds since the host's last world-state update: its next sends all the host holds.</summary>
        float SinceWorldState = 0.0f;
        /// <summary>What the match has in force: how its ejections are told.</summary>
        uint32_t Features = MCMatchFeature::HitsInOrder;
    };

    constexpr float OnePassSeconds = MoverSeconds * 0.4f;
    std::vector moments{
        // A mover update just gone, no shots lately: the hit went at once, and the ejection's update came after it.
        MCMoment{.Name = "a hit as he ejects costs him nothing",
                 .Wounds = 4.0f,
                 .ToMoverUpdate = MoverSeconds,
                 .OrderedBefore = true,
                 .EndWounds = 5.0f,
                 .EndStatus = Ejected},
        // Shots just gone: the hit waited while the ejection's update went.
        MCMoment{.Name = "a hit just before he ejects kills him",
                 .Wounds = 4.0f,
                 .ToEarlyShots = MCMultiPlayer::EarlyShotsSeconds,
                 .ToMoverUpdate = MoverSeconds * 0.9f,
                 .OrderedAfter = true,
                 .EndWounds = DeadlyWounds,
                 .EndStatus = Dead},
        // The same, the hit itself getting him out: an update first, he had one wound more there.
        MCMoment{.Name = "a hit on his last wound that ejects him kills him",
                 .Wounds = 5.0f,
                 .EscapesThruEjection = 1,
                 .ToEarlyShots = MCMultiPlayer::EarlyShotsSeconds,
                 .ToMoverUpdate = MCMultiPlayer::EarlyShotsSeconds / 2.0f,
                 .EndWounds = DeadlyWounds,
                 .EndStatus = Dead},
        // The last mover update long enough ago for the ejection's to go at once: the guest has both in one pass, and
        // takes the update first.
        MCMoment{.Name = "a hit just before he ejects, told of in one pass, kills him",
                 .Wounds = 4.0f,
                 .ToMoverUpdate = OnePassSeconds,
                 .OrderedAfter = true,
                 .EndWounds = DeadlyWounds,
                 .EndStatus = Dead,
                 .RacedWithOlder = true},
        MCMoment{.Name = "a hit as he ejects, told of in one pass, costs him nothing",
                 .Wounds = 4.0f,
                 .ToMoverUpdate = OnePassSeconds,
                 .OrderedBefore = true,
                 .EndWounds = 5.0f,
                 .EndStatus = Ejected},
        // A mover update just gone: the second ejection sends the hits held, before the first's update.
        MCMoment{.Name = "a hit as he ejects costs him nothing, another ejecting after him",
                 .Wounds = 4.0f,
                 .ToMoverUpdate = MoverSeconds,
                 .OrderedBefore = true,
                 .EndWounds = 5.0f,
                 .EndStatus = Ejected,
                 .AnotherAfter = true,
                 .RacedWithOlder = true},
        MCMoment{.Name = "a hit just before he ejects kills him, another ejecting after him",
                 .Wounds = 4.0f,
                 .ToMoverUpdate = MoverSeconds,
                 .OrderedAfter = true,
                 .EndWounds = DeadlyWounds,
                 .EndStatus = Dead,
                 .AnotherAfter = true},
        // A critical hit in a message of its own waits for the unit's turn on the guest's game: an ejection come in the
        // same pass was made first there.
        MCMoment{.Name = "his ammunition hit just before he ejects, told of in one pass, kills him",
                 .Wounds = 3.0f,
                 .ToMoverUpdate = MoverSeconds,
                 .OrderedAfter = true,
                 .EndWounds = DeadlyWounds,
                 .EndStatus = Dead,
                 .OnAmmunition = true,
                 .SinceWorldState = WorldStateSeconds},
    };

    // Each with every game this build's, then with an older one in the match.
    for (size_t i = 0, count = moments.size(); i < count; i++)
    {
        MCMoment older = moments[i];
        older.Features = 0;
        moments.push_back(older);
    }

    // The damage of the ammunition blown up went before the critical hit that blew it up, and put him out there before
    // its wounds. The last moment: it wrecks both 'Mechs.
    moments.push_back(MCMoment{.Name = "his ammunition blown up puts him out",
                               .Wounds = 1.0f,
                               .ToMoverUpdate = MoverSeconds,
                               .OnAmmunition = true,
                               .Loaded = true});

    // A 'Mech for the host's game and one for the guest's, and another two whose pilots eject after them.
    constexpr size_t MechsNeeded = 4;
    std::vector<std::shared_ptr<MCBattleMech>> mechs;

    for (int32_t part = MCMover::FirstPartId; mechs.size() < MechsNeeded && part < MCBusyBattle::FarEnemyPart; part++)
    {
        if (auto mech = std::dynamic_pointer_cast<MCBattleMech>(GetMoverFromPartId(part));
            mech != nullptr && mech->IsDisabled() == 0 && mech->GetPilot() != nullptr)
        {
            mechs.push_back(std::move(mech));
        }
    }

    REQUIRE_EQ(mechs.size(), MechsNeeded);
    const std::vector staged = mechs;
    const std::array others{staged[2], staged[3]};
    std::vector<MCCoopUnitState> unhurt;
    std::ranges::transform(staged, std::back_inserter(unhurt),
                           [](const std::shared_ptr<MCBattleMech>& mech) { return MCCoopStateOf(*mech, 0); });
    int32_t raced = 0;
    int32_t otherEnds = 0;

    // A critical space that holds ammunition on both.
    const auto ammunitionIn = [](MCBattleMech& mech, int32_t location, int32_t space) -> MCOptionalRef<MCInventoryItem>
    {
        const int32_t first = mech.NumOther + mech.NumWeapons;
        const int32_t item = mech.BodyAt(location).CriticalSpaces[static_cast<size_t>(space)].InventoryID;
        return item >= first && item < first + mech.NumAmmos
                   ? MCOptionalRef<MCInventoryItem>(mech.Inventory[static_cast<size_t>(item)])
                   : std::nullopt;
    };

    std::optional<std::pair<int32_t, int32_t>> ammunition;

    for (int32_t location = 0; location < staged[0]->NumBodyLocations(); location++)
    {
        const size_t spaces = std::min(staged[0]->BodyAt(location).CriticalSpaces.size(),
                                       staged[1]->BodyAt(location).CriticalSpaces.size());

        for (int32_t space = 0; space < static_cast<int32_t>(spaces) && !ammunition.has_value(); space++)
        {
            if (ammunitionIn(*staged[0], location, space) && ammunitionIn(*staged[1], location, space))
            {
                ammunition.emplace(location, space);
            }
        }
    }

    REQUIRE(ammunition.has_value());

    // The same two at every moment.
    mechs.resize(2);

    while (mechs.size() < moments.size() * 2)
    {
        mechs.push_back(staged[mechs.size() % 2]);
    }

    for (size_t i = 0; i < moments.size(); i++)
    {
        const MCMoment& moment = moments[i];
        const MCTest::Scope scope{
            std::format("{}{}", moment.Name, moment.Features == 0 ? ", an older game there" : "")};
        const MCFeaturesInForce told(moment.Features);

        // Unhurt again, their pilots in them (as a co-op host's word brings a unit back).
        for (size_t unit = 0; unit < staged.size(); unit++)
        {
            staged[unit]->GetPilot()->ClearCurTacOrder(0, 0);
            REQUIRE(MCCoopSetState(*staged[unit], unhurt[unit]));
            REQUIRE_EQ(staged[unit]->IsDisabled(), 0);
            REQUIRE_EQ(staged[unit]->EjectOrderGiven, 0);
        }

        MCBattleMech& mech = *mechs[i * 2];
        const std::shared_ptr<MCMechWarrior> pilot = mech.GetPilot();
        const std::shared_ptr<MCMechWarrior> guestPilot = mechs[i * 2 + 1]->GetPilot();

        for (MCMechWarrior* each : {pilot.get(), guestPilot.get()})
        {
            each->Wounds = moment.Wounds;
            each->EscapesThruEjection = moment.EscapesThruEjection;
        }

        const auto host = std::make_shared<MCMultiPlayer>();
        const auto guest = std::make_shared<MCMultiPlayer>();
        MCGameContext::Current().SetMultiPlayer(host);
        REQUIRE_EQ(host->Start(), 0);
        // (A game's start counts itself alone.)
        NumLanPlayers = 2;
        host->IsServer = true;
        host->InMission = true;
        host->MoverUpdateFrequency = MoverSeconds;
        host->WorldStateUpdateFrequency = WorldStateSeconds;
        host->NextWorldStateUpdateTime = ScenarioTime + WorldStateSeconds - moment.SinceWorldState;
        host->NextTurretUpdateTime = ScenarioTime + WorldStateSeconds;
        host->NextEarlyShotsTime = ScenarioTime + moment.ToEarlyShots;
        host->NextMoverUpdateTime = ScenarioTime + moment.ToMoverUpdate;
        host->LastMoverUpdateTime = host->NextMoverUpdateTime - MoverSeconds;
        host->AddToMoverRoster(mechs[i * 2]);
        guest->InMission = true;
        guest->AddToMoverRoster(mechs[i * 2 + 1]);
        host->AddToMoverRoster(others[0]);
        guest->AddToMoverRoster(others[1]);

        // What the host sends, sent nowhere: the guest's game is given it below.
        MCSessionManager& session = *host->SessionManager;
        session.HasPlayerNumber = true;
        const auto listed = std::make_shared<MCFidpPlayer>(GuestPlayer, DPNAME{std::string("Guest"), std::nullopt}, 0);
        listed->PlayerNumber = 1;
        session.Players.push_back(listed);
        std::vector<std::vector<uint8_t>> sent;
        session.SendFault = [&sent](uint32_t, std::span<const uint8_t> message)
        {
            sent.emplace_back(message.begin(), message.end());
            return MCSessionManager::MCSendFault{.Lost = true};
        };

        const auto orderedOut = [&pilot]
        {
            MCTacticalOrder order;
            order.Reset(MCOrderOrigin::Player, MCTacticalOrderCode::Eject, 0);
            order.Id = 1;
            pilot->SetPlayerTacOrder(order, 0);
            pilot->MainDecisionTree();
            CHECK(pilot->HasOrderToTell());
        };

        if (moment.OrderedBefore)
        {
            orderedOut();
        }

        if (moment.OnAmmunition)
        {
            const auto [location, space] = *ammunition;

            // The last of its rounds shot off: it wounds him, and does the 'Mech nothing (or all there).
            for (size_t unit = 0; unit < 2; unit++)
            {
                MCInventoryItem& bin = ammunitionIn(*staged[unit], location, space)->get();
                bin.Health = 1;
                bin.Amount = moment.Loaded ? LoadedRounds : int16_t{0};

                if (moment.Loaded)
                {
                    staged[unit]->BodyAt(location).HasCase = 0;
                }
            }

            mech.AddCriticalHitChunk(0, location, space);
            mech.HandleCriticalHit(location, space);
        }
        else
        {
            constexpr float CockpitDamage = 2.0f;
            MCWeaponShotInfo shot;
            shot.Init(nullptr, mech.Inventory[mech.NumOther].MasterID, CockpitDamage, MechHead, 0.0f);
            mech.HandleWeaponHit(shot, 1);
        }

        if (moment.OrderedAfter)
        {
            orderedOut();
        }

        const float endWounds = moment.Loaded ? pilot->Wounds : moment.EndWounds;
        const int32_t endStatus = moment.Loaded ? pilot->Status : moment.EndStatus;
        CHECK_EQ(pilot->Wounds, endWounds);
        CHECK_EQ(pilot->Status, endStatus);
        CHECK((!moment.Loaded || mech.EjectOrderGiven != 0));

        if (moment.AnotherAfter)
        {
            others[0]->HandleEjection();
        }

        // The guest takes each frame's messages in that frame, the plain ones (the unit's update) first, as its game does
        // (MCSessionManager::ProcessApplicationMessages).
        const float landed = ScenarioTime;
        std::optional<float> hitTold;
        int32_t ejectionsTold = 0;

        while (ScenarioTime < landed + MoverSeconds + FrameSeconds)
        {
            ScenarioTime += FrameSeconds;
            host->UpdateClients();
            const auto isPlain = [](const std::vector<uint8_t>& message)
            { return (LinkupHeaderOf(message) & FIMSG_GUARANTEED) == 0; };
            std::ranges::stable_partition(sent, isPlain);
            MCGameContext::Current().SetMultiPlayer(guest);

            for (const std::vector<uint8_t>& message : sent)
            {
                const auto type = static_cast<MCMPMessageType>(LinkupHeaderOf(message) & FIMSG_TYPE_MASK);

                if (type == MCMPMessageType::MoverUpdate)
                {
                    HandleAppMoverUpdate(1, message);
                }
                else if (type == MCMPMessageType::WeaponHitUpdate)
                {
                    HandleAppWeaponHitUpdate(1, message);
                    ejectionsTold += HitsIn(message, true);

                    if (HitsIn(message, false) != 0)
                    {
                        hitTold = ScenarioTime;
                    }
                }
                else if (type == MCMPMessageType::MoverCriticalHitUpdate)
                {
                    HandleAppMoverCriticalHitUpdate(1, message);
                    hitTold = ScenarioTime;
                }
            }

            // The unit's turn there (MCMechNetControl::Update).
            mechs[i * 2 + 1]->UpdateCriticalHitChunks(1);
            sent.clear();
            MCGameContext::Current().SetMultiPlayer(host);
        }

        if (moment.RacedWithOlder && moment.Features == 0)
        {
            raced++;
            otherEnds += guestPilot->Status != endStatus ? 1 : 0;
        }
        else
        {
            CHECK_EQ(guestPilot->Wounds, endWounds);
            CHECK_EQ(guestPilot->Status, endStatus);
        }

        // An older game is sent none among the hits, which it couldn't read.
        const int32_t ejections = (mech.EjectOrderGiven != 0 ? 1 : 0) + (moment.AnotherAfter ? 1 : 0);
        CHECK_EQ(ejectionsTold, moment.Features == 0 ? 0 : ejections);
        // No hit waits for it longer than for any other early sending.
        REQUIRE(hitTold.has_value());
        CHECK(*hitTold < landed + MCMultiPlayer::EarlyShotsSeconds + 2.0f * FrameSeconds);
    }

    std::cout << std::format("  with an older game there, {} of {} raced moments end the other way on the guest's\n",
                             otherEnds, raced);
    MCGameContext::Current().SetMultiPlayer(nullptr);
    NumLanPlayers = players;
}

/// <summary>
/// Port-only (Redux HD): a match's host tells its guests what came of a player's order as soon as it's known, not at the
/// next mover update's time: a 'Mech's way as it's planned, a group's later unit's once its time has come, a stop, a
/// jump as it begins. Each order is told once, and no sooner after the update before than the most often updates go.
/// </summary>
TEST_CASE_ISOLATED("game: a match's host tells its guests of a player's order as soon as its way is planned")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    REQUIRE(MCTestGame::StartMission(MCBusyBattle::StageSegment));
    const auto mech = std::dynamic_pointer_cast<MCBattleMech>(GetMoverFromPartId(MCBusyBattle::PlayerPart));
    REQUIRE(mech != nullptr);
    REQUIRE(mech->CanJump() != 0);
    const std::shared_ptr<MCMechWarrior> pilot = mech->GetPilot();

    // The host's mover updates alone, counted and sent nowhere; the mission plays as single player's.
    constexpr float NeverSeconds = 1.0e6f;
    constexpr float RegularSeconds = 30.0f;
    const auto game = std::make_shared<MCMultiPlayer>();
    REQUIRE_EQ(game->Start(), 0);
    game->IsServer = true;
    game->InMission = true;
    game->MoverUpdateFrequency = RegularSeconds;
    game->NextWorldStateUpdateTime = NeverSeconds;
    game->NextTurretUpdateTime = NeverSeconds;
    game->AddToMoverRoster(mech);
    int32_t updates = 0;
    game->SessionManager->SendFault = [&updates](uint32_t, std::span<const uint8_t>)
    {
        updates++;
        return MCSessionManager::MCSendFault{.Lost = true};
    };

    constexpr int32_t MostFrames = 30;
    constexpr int32_t NoUpdate = MostFrames + 1;
    const auto framesToUpdate = [&]
    {
        updates = 0;

        for (int32_t frame = 1; frame <= MostFrames; ++frame)
        {
            MCTestGame::RunFrame(MCBusyBattle::TurnSeconds);
            game->UpdateClients();

            if (updates > 0)
            {
                return frame;
            }
        }

        return NoUpdate;
    };

    // Half a regular interval since the last update: the next one's time is long after these frames.
    const auto betweenUpdates = [&]
    {
        game->LastMoverUpdateTime = ScenarioTime - RegularSeconds / 2.0f;
        game->NextMoverUpdateTime = ScenarioTime + RegularSeconds / 2.0f;
    };

    int32_t lastId = 0;
    const auto framesToTell = [&](MCTacticalOrder order)
    {
        order.Id = ++lastId;
        pilot->SetPlayerTacOrder(order, 0);
        const int32_t frames = framesToUpdate();
        CHECK(frames == NoUpdate || !pilot->HasOrderToTell());
        return frames;
    };

    constexpr int32_t FullTurn = 360;
    constexpr int32_t TurnStep = 5;
    const auto orderTo = [&](MCTacticalOrderCode code, float metres)
    {
        const MCVector3D from = mech->GetPosition();
        MCVector3D goal(from.X + metres * WorldUnitsPerMeter, from.Y, 0.0f);

        // The first open point that far away, round the compass.
        for (int32_t degrees = 0; degrees < FullTurn && GameMap().CellPassable(goal) == 0; degrees += TurnStep)
        {
            const double angle = 2.0 * std::numbers::pi * degrees / FullTurn;
            goal.X = static_cast<float>(from.X + std::cos(angle) * metres * WorldUnitsPerMeter);
            goal.Y = static_cast<float>(from.Y + std::sin(angle) * metres * WorldUnitsPerMeter);
        }

        REQUIRE(GameMap().CellPassable(goal) != 0);
        goal.Z = MCTerrain::GetTerrainElevation(goal);
        MCTacticalOrder order;
        order.Reset(MCOrderOrigin::Player, code, 0);
        order.SetWayPoint(0, goal);
        order.MoveParams.Wait = 0;
        return order;
    };

    constexpr float WalkMetres = 90.0f;
    constexpr float JumpMetres = 60.0f;
    // An order is taken in one frame and its way planned in the next.
    constexpr int32_t SoonFrames = 3;

    // Nothing ordered: the update's time.
    betweenUpdates();
    CHECK_EQ(framesToUpdate(), NoUpdate);

    CHECK(framesToTell(orderTo(MCTacticalOrderCode::MoveToPoint, WalkMetres)) <= SoonFrames);
    CHECK(mech->GetMoveChunk().NumSteps > 1);

    // Straight after an update, another order waits for the share of the interval between early ones.
    CHECK_EQ(framesToTell(orderTo(MCTacticalOrderCode::MoveToPoint, -WalkMetres)), NoUpdate);
    CHECK(pilot->HasOrderToTell());
    betweenUpdates();
    CHECK_EQ(framesToUpdate(), 1);

    // Stopped with a full chunk of its way just sent, which promises no more to come (MCMoveChunk::AwaitsMore).
    MCTacticalOrder stop;
    stop.Reset(MCOrderOrigin::Player, MCTacticalOrderCode::Stop, 0);
    betweenUpdates();
    CHECK_EQ(mech->GetMoveChunk().NumSteps, MCMoveChunk::MaxSteps);
    CHECK(framesToTell(stop) <= SoonFrames);
    CHECK_EQ(mech->GetMoveChunk().NumSteps, 1);

    // A group's later unit: not before its time.
    constexpr int32_t DelayFrames = 8;
    MCTacticalOrder later = orderTo(MCTacticalOrderCode::MoveToPoint, WalkMetres);
    later.DelayedTime = ScenarioTime + DelayFrames * MCBusyBattle::TurnSeconds;
    betweenUpdates();
    const int32_t laterFrames = framesToTell(later);
    CHECK(laterFrames >= DelayFrames);
    CHECK(laterFrames <= DelayFrames + SoonFrames);
    CHECK(mech->GetMoveChunk().NumSteps > 1);

    betweenUpdates();
    CHECK(framesToTell(stop) <= SoonFrames);
    betweenUpdates();
    CHECK_EQ(framesToUpdate(), NoUpdate);

    // One sent to an object sets off at once, whatever its place in its group.
    MCTacticalOrder toObject;
    toObject.Reset(MCOrderOrigin::Player, MCTacticalOrderCode::MoveToObject, 0);
    toObject.Target = MCBusyBattle::ObjectOf<MCGameObject>(MCBusyBattle::NearTankPart);
    toObject.DelayedTime = ScenarioTime + MostFrames * MCBusyBattle::TurnSeconds;
    betweenUpdates();
    CHECK(framesToTell(toObject) <= SoonFrames);
    CHECK(mech->GetMoveChunk().NumSteps > 1);
    betweenUpdates();
    CHECK(framesToTell(stop) <= SoonFrames);
    betweenUpdates();
    CHECK_EQ(framesToUpdate(), NoUpdate);

    // A jump, once it begins: the status has it (MCStatusChunk::JumpOrder).
    CHECK(framesToTell(orderTo(MCTacticalOrderCode::JumpToPoint, JumpMetres)) <= SoonFrames);
    CHECK(mech->GetStatusChunk().JumpOrder != 0);
}

/// <summary>
/// A client points each rostered turret at the mover the server's turret update names by roster index; 0xff is no
/// target. Outside a mission with company, the update is ignored.
/// </summary>
TEST_CASE("network: a client aims each turret at the rostered mover the server names")
{
    ClientGame client;
    MCMultiPlayer& game = *client.Game;
    const auto target = std::make_shared<FakeMover>();
    game.AddToMoverRoster(target);
    const auto aiming = std::make_shared<MCTurret>();
    const auto idle = std::make_shared<MCTurret>();
    game.AddToTurretRoster(aiming);
    game.AddToTurretRoster(idle);
    CHECK_EQ(idle->NetRosterIndex, 1);
    idle->Target = target;

    HandleAppTurretUpdate(1, Message(MCMPMessageType::TurretUpdate, {0, 0, 0, 0xff}));
    CHECK(LockObject(aiming->Target) == target);
    CHECK(LockObject(idle->Target) == nullptr);
    CHECK_EQ(int{game.TurretUpdateSequence}, 1);

    // Alone in the session (the other player left), the game is no longer synchronised.
    NumLanPlayers = 1;
    HandleAppTurretUpdate(1, Message(MCMPMessageType::TurretUpdate, {1, 0, 0xff, 0}));
    CHECK(LockObject(aiming->Target) == target);
    CHECK_EQ(int{game.TurretUpdateSequence}, 1);
}

/// <summary>The session messages a client keeps: the planning has started, and the scenario's result.</summary>
TEST_CASE("network: the start-planning and end-scenario messages set the game's state")
{
    ClientGame client;
    MCMultiPlayer& game = *client.Game;
    game.InMission = false;
    HandleAppStartPlanning(1, Message(MCMPMessageType::StartPlanning, {0, 0, 0, 0, 0, 0}));
    CHECK(game.InLogistics);

    std::vector<uint8_t> end = Message(MCMPMessageType::EndScenario, {0, 0, 0, 0, 0, 0});
    PutWord(end, 2);
    HandleAppEndScenario(1, end);
    CHECK_EQ(game.ScenarioResult, 2);
}

namespace
{
    /// <summary>Hands <paramref name="bytes"/> to the game as a message from player <paramref name="fromID"/>.</summary>
    void Deliver(uint32_t fromID, std::span<const uint8_t> bytes)
    {
        MCFidpMessage msg(0, 0x200);
        msg.FromID = fromID;
        msg.SetMessageBuffer(bytes);
        MultiPlayerApplicationCallback(msg);
    }
}

/// <summary>
/// What runs the game (here the planning's start and the scenario's end) is taken only from the server or the session's
/// host; from any other player it is dropped (issue #25: the original took it from anyone).
/// </summary>
TEST_CASE("network: the server's and host's messages are dropped from anyone else")
{
    ClientGame client;
    MCMultiPlayer& game = *client.Game;
    game.InMission = false;
    game.ServerID = 7;
    game.HostID = 8;

    std::vector<uint8_t> end = Message(MCMPMessageType::EndScenario, {0, 0, 0, 0, 0, 0});
    PutWord(end, 3);
    Deliver(9, end);
    CHECK_EQ(game.ScenarioResult, 0);
    Deliver(7, end);
    CHECK_EQ(game.ScenarioResult, 3);
    end[8] = 4;
    Deliver(8, end);
    CHECK_EQ(game.ScenarioResult, 4);

    const std::vector<uint8_t> planning = Message(MCMPMessageType::StartPlanning, {0, 0, 0, 0, 0, 0});
    Deliver(9, planning);
    CHECK(!game.InLogistics);
    Deliver(8, planning);
    CHECK(game.InLogistics);
}

/// <summary>
/// A chat message shorter than its header (another machine's) is dropped before the chat windows read its team flag and
/// its text past the header; a whole one is handed on.
/// </summary>
TEST_CASE("network: a chat message shorter than its header is dropped")
{
    ClientGame client;
    client.Scope.Context().SetNet(std::make_unique<MCLoopbackTransport>());
    REQUIRE_EQ(client.Game->Start(), 0);
    Deliver(9, Message(MCMPMessageType::Chat, {0, 0}));
    CHECK(client.Game->Chat.Lines.empty());
    // The guaranteed header's 8 bytes, the team flag, then the text.
    Deliver(9, Message(MCMPMessageType::Chat, {0, 0, 0, 0, 0, 0, 1, 'h', 'i', 0}));
    REQUIRE_EQ(client.Game->Chat.Lines.size(), 1u);
    CHECK(client.Game->Chat.Lines.front().Text.ends_with("hi"));
}

/// <summary>
/// The server's updates name movers, turrets and targets by index, and events by type; a client skips any it doesn't
/// have (issue #25: the original read and wrote past its rosters, or was fatal), and keeps the ones it does.
/// </summary>
TEST_CASE("network: a client skips update entries that name movers, turrets or events it doesn't have")
{
    ClientGame client;
    MCMultiPlayer& game = *client.Game;
    const auto mover = std::make_shared<FakeMover>();
    game.AddToMoverRoster(mover);
    const auto turret = std::make_shared<MCTurret>();
    game.AddToTurretRoster(turret);
    turret->Target = mover;

    // A turret aimed at roster index 30 (of one) has no target.
    HandleAppTurretUpdate(1, Message(MCMPMessageType::TurretUpdate, {0, 0, 30}));
    CHECK(LockObject(turret->Target) == nullptr);
    HandleAppTurretUpdate(1, Message(MCMPMessageType::TurretUpdate, {1, 0, 0}));
    CHECK(LockObject(turret->Target) == mover);

    // Weapon fire and critical hits for movers 20 and 21, and turret 40: nobody gets them.
    std::vector<uint8_t> fire = Message(MCMPMessageType::MoverWeaponFireUpdate, {0, 0, 0, 0, 0, 0, 20, 2, 1, 1});
    fire.resize(0x22);
    PutWord(fire, 0x12345678);
    PutWord(fire, 0x12345678);
    HandleAppMoverWeaponFireUpdate(1, fire);
    CHECK_EQ(mover->NumWeaponFireChunks[1], 0);
    HandleAppTurretWeaponFireUpdate(
        1, Message(MCMPMessageType::TurretWeaponFireUpdate, {0, 0, 0, 0, 0, 0, 1, 40 << 2 | 1, 0, 0, 0, 0}));
    CHECK(turret->WeaponFireChunks[1].empty());
    std::vector<uint8_t> critical = Message(MCMPMessageType::MoverCriticalHitUpdate, {0, 0, 0, 0, 0, 0, 100, 1, 1});
    critical.resize(0x3b, 0x11);
    {
        // The original's assert on the radio count (0x11 here) still reports.
        MCTest::ExpectAssert badRadio("bad numRDO", 1);
        HandleAppMoverCriticalHitUpdate(1, critical);
    }

    CHECK_EQ(mover->NumCriticalHitChunks[1], 0);

    // Weapon hits on roster mover 31 and of target type 3 hit nothing.
    std::vector<uint8_t> hits = Message(MCMPMessageType::WeaponHitUpdate, {0, 0, 0, 0, 0, 0, 2});
    PutWord(hits, 31u << 12 | 4u << 2);
    PutWord(hits, 3u | 4u << 2);
    {
        // The original's asserts on the unpacked hits still report.
        MCTest::ExpectAssert badTarget("bad targetId", 1);
        MCTest::ExpectAssert badLocation("bad hitLocation", 1);
        HandleAppWeaponHitUpdate(1, hits);
    }

    CHECK_EQ(mover->TotalDamageTaken, 0.0f);

    // A world event of a type the game doesn't have, and a kill of kind 7 (the pilot counts six kinds and the
    // elementals), change nothing; nor does the last strike type's, a side this game hasn't.
    std::vector<uint8_t> world = Message(MCMPMessageType::WorldStateUpdate, {0, 0, 0, 0, 0, 0, 3, 0});
    PutWord(world, MCWorldStateChunk::NumTypes);
    PutWord(world, MCWorldStateChunk::LastComputerArtillery);
    PutWord(world, MCWorldStateChunk::PilotKillStat | 7u << 4);
    HandleAppWorldStateUpdate(1, world);

    for (const auto& kills : mover->FakePilot->NumKilled)
    {
        CHECK_EQ(kills[1], 0);
    }

    // The mover the server does have still gets its fire.
    fire[8] = 0;
    fire[9] = 1;
    HandleAppMoverWeaponFireUpdate(1, fire);
    CHECK_EQ(mover->NumWeaponFireChunks[1], 1);
}

/// <summary>
/// Port-only (Redux HD): the wide turret messages carry every turret's target and weapon fire by a 16-bit roster index,
/// in as many messages as a link carries: an update's targets read back whole from its messages, each numbered on from
/// the first; each turret's fire read back whole, one too big for a message going on in the next. A message shorter
/// than its head or its entries is refused.
/// </summary>
TEST_CASE("network: the wide turret messages carry every turret's target and fire, in messages a link carries")
{
    // 1200 turrets' targets: three messages, numbered 9 to 11.
    constexpr size_t turrets = 1200;
    std::vector<uint8_t> targets(turrets);

    for (size_t i = 0; i < turrets; ++i)
    {
        targets[i] = static_cast<uint8_t>(i % 3 == 0 ? 0xff : i % 24);
    }

    const std::vector<std::vector<uint8_t>> updates = MCWideTurretUpdates(9, targets);
    REQUIRE_EQ(updates.size(), 3u);
    std::vector<uint8_t> read;

    for (size_t i = 0; i < updates.size(); ++i)
    {
        CHECK(updates[i].size() <= MCMultiPlayer::MaxWireMessage);
        CHECK_EQ(updates[i][0], static_cast<uint8_t>(MCMPMessageType::WideTurretUpdate));
        const std::optional<MCWideTurretUpdate> update = MCReadWideTurretUpdate(updates[i]);
        REQUIRE(update.has_value());
        CHECK_EQ(update->Sequence, 9 + i);
        CHECK_EQ(update->First, read.size());
        read.insert(read.end(), update->Targets.begin(), update->Targets.end());
    }

    CHECK(read == targets);
    CHECK(MCWideTurretUpdates(0, {}).empty());
    CHECK(!MCReadWideTurretUpdate(std::span(updates[0]).first(sizeof(MCMPWideTurretUpdateMessage) - 1)).has_value());

    // Fire from turrets past 1998's 64 and up to the last a 16-bit index names; one turret's 300 chunks more than a
    // message holds.
    std::vector<MCUnitFire> fire = {
        {.Index = 0, .Chunks = {0x100}}, {.Index = 64, .Chunks = {0x200, 0x300}}, {.Index = 0xffff, .Chunks = {}}};

    for (uint32_t i = 0; i < 300; ++i)
    {
        fire[2].Chunks.push_back(0x1000 + (i << 8));
    }

    fire.push_back({.Index = 370, .Chunks = {0x400}});
    const std::vector<std::vector<uint8_t>> fires = MCFireMessages(MCMPMessageType::WideTurretFire, fire);
    CHECK(fires.size() > 2);
    std::map<uint16_t, std::vector<uint64_t>> firedBy;

    for (const std::vector<uint8_t>& message : fires)
    {
        CHECK(message.size() <= MCMultiPlayer::MaxWireMessage);
        CHECK_EQ(LinkupHeaderOf(message), GuaranteedHeader(MCMPMessageType::WideTurretFire));
        const std::optional<std::vector<MCUnitFire>> turretsFired = MCReadFireMessage(message);
        REQUIRE(turretsFired.has_value());

        for (const MCUnitFire& turret : *turretsFired)
        {
            CHECK(!turret.Chunks.empty());
            firedBy[turret.Index].insert(firedBy[turret.Index].end(), turret.Chunks.begin(), turret.Chunks.end());
        }
    }

    CHECK_EQ(firedBy.size(), fire.size());

    for (const MCUnitFire& turret : fire)
    {
        CHECK(firedBy[turret.Index] == turret.Chunks);
    }

    CHECK(MCFireMessages(MCMPMessageType::WideTurretFire, {}).empty());

    // Short: under its head; fewer entries than it counts; an entry's chunks past its end.
    const std::vector<uint8_t>& first = fires.front();
    CHECK(!MCReadFireMessage(std::span(first).first(sizeof(MCMPWideTurretFireMessage) - 1)).has_value());
    CHECK(!MCReadFireMessage(std::span(first).first(sizeof(MCMPWideTurretFireMessage) + 1)).has_value());
    CHECK(!MCReadFireMessage(std::span(first).first(first.size() - 1)).has_value());
}

/// <summary>
/// Port-only (Redux HD): in a match whose map needs MCMatchFeature::ManyTurrets, the roster takes turrets past 1998's
/// 64, and a client aims and fires each from the server's wide messages: by its index past 64, an older update
/// dropped, fire for a turret past the roster given to none.
/// </summary>
TEST_CASE("network: a client in a match with many turrets aims and fires them past 1998's 64 from the wide messages")
{
    ClientGame client;
    MCMultiPlayer& game = *client.Game;
    constexpr uint32_t serverId = 1;
    game.ServerID = serverId;
    const MCFeaturesInForce features(MCMatchFeature::ManyTurrets);
    const std::vector<MCMasterComponent> savedComponents = MasterComponentList;
    MasterComponentList.assign(1, MCMasterComponent{});
    MasterComponentList[0].Form = MCComponentForm::WeaponEnergy;
    const auto turretType = std::make_shared<MCTurretType>();
    turretType->WeaponType = 0;
    const auto target = std::make_shared<FakeMover>();
    game.AddToMoverRoster(target);
    constexpr int32_t turrets = 100;
    std::vector<std::shared_ptr<MCTurret>> roster;

    for (int32_t i = 0; i < turrets; ++i)
    {
        const auto turret = std::make_shared<MCTurret>();
        turret->ObjectClass = MCObjectClass::Turret;
        turret->ObjType = turretType;
        game.AddToTurretRoster(turret);
        roster.push_back(turret);
    }

    CHECK_EQ(game.NumTurrets, turrets);
    CHECK_EQ(roster.back()->NetRosterIndex, turrets - 1);

    // Turret 99 aims at the mover; the rest at nothing.
    std::vector<uint8_t> targets(turrets, 0xff);
    targets.back() = 0;
    const std::vector<std::vector<uint8_t>> updates = MCWideTurretUpdates(4, targets);
    REQUIRE_EQ(updates.size(), 1u);
    roster.front()->Target = target;
    Deliver(serverId, updates.front());
    CHECK(LockObject(roster.back()->Target) == target);
    CHECK(LockObject(roster.front()->Target) == nullptr);
    CHECK_EQ(int{game.TurretUpdateSequence}, 5);

    // An older update is dropped.
    targets.back() = 0xff;
    Deliver(serverId, MCWideTurretUpdates(3, targets).front());
    CHECK(LockObject(roster.back()->Target) == target);

    // Turret 99's shot reaches it; turret 200's, past the roster, no one's.
    constexpr uint32_t shot = 0x2a00;
    const std::vector<MCUnitFire> fire = {{.Index = 99, .Chunks = {shot}}, {.Index = 200, .Chunks = {shot}}};
    const std::vector<std::vector<uint8_t>> fires = MCFireMessages(MCMPMessageType::WideTurretFire, fire);
    REQUIRE_EQ(fires.size(), 1u);
    Deliver(serverId, fires.front());
    CHECK(roster.back()->WeaponFireChunks[1] == std::vector<uint64_t>{shot});
    CHECK(roster.front()->WeaponFireChunks[1].empty());

    // One shorter than its entries is dropped.
    Deliver(serverId, std::span(fires.front()).first(fires.front().size() - 1));
    CHECK_EQ(roster.back()->WeaponFireChunks[1].size(), 1u);
    MasterComponentList = savedComponents;
}

/// <summary>
/// Port-only (Redux HD): the wide mover update carries each mover's move chunk, status chunk and order id, as 1998's
/// MoverUpdate does, from a roster index on: in as few messages as a link carries (56 movers to one), split evenly,
/// each numbered as an update of its own. The weapon fire and critical hit updates go a page of 24 movers to a message,
/// so a roster of 24 is 1998's one message; the start-scenario message's flags past 24 follow the mission's name.
/// </summary>
TEST_CASE("network: the wide mover update carries every mover's chunks and order id, in messages a link carries")
{
    // ManyUnits's 64 movers: two messages of 32, numbered 9 and 10.
    std::vector<MCMoverState> movers(MCMultiPlayer::MaxManyMovers);

    for (size_t i = 0; i < movers.size(); ++i)
    {
        movers[i].Move = 0x10000000u + static_cast<uint32_t>(i);
        movers[i].Status = 0x20000000u + static_cast<uint32_t>(i) * 3;
        movers[i].Order = static_cast<uint8_t>(i * 5);
    }

    const std::vector<std::vector<uint8_t>> updates = MCWideMoverUpdates(9, movers);
    REQUIRE_EQ(updates.size(), 2u);
    std::vector<MCMoverState> read;

    for (size_t i = 0; i < updates.size(); ++i)
    {
        CHECK(updates[i].size() <= MCMultiPlayer::MaxWireMessage);
        CHECK_EQ(LinkupHeaderOf(updates[i]), PlainHeader(MCMPMessageType::WideMoverUpdate));
        const std::optional<MCWideMoverUpdate> update = MCReadWideMoverUpdate(updates[i]);
        REQUIRE(update.has_value());
        CHECK_EQ(update->Sequence, 9 + i);
        CHECK_EQ(update->First, std::ssize(read));
        CHECK_EQ(update->Movers.size(), movers.size() / 2);
        read.insert(read.end(), update->Movers.begin(), update->Movers.end());
    }

    CHECK(read == movers);

    // As many as a message holds fill one; one more makes two, split evenly.
    constexpr size_t moverBytes = 9;
    const std::span<const MCMoverState> all(movers);
    const std::vector<std::vector<uint8_t>> full = MCWideMoverUpdates(0, all.first(MCWideMoverUpdateCapacity));
    REQUIRE_EQ(full.size(), 1u);
    CHECK_EQ(full.front().size(), sizeof(MCMPWideMoverUpdateMessage) + MCWideMoverUpdateCapacity * moverBytes);
    CHECK(full.front().size() + moverBytes > MCMultiPlayer::MaxWireMessage);
    const std::vector<std::vector<uint8_t>> split = MCWideMoverUpdates(0, all.first(MCWideMoverUpdateCapacity + 1));
    REQUIRE_EQ(split.size(), 2u);
    CHECK_EQ(MCReadWideMoverUpdate(split[0])->Movers.size(), 29u);
    CHECK_EQ(MCReadWideMoverUpdate(split[1])->First, 29);
    CHECK_EQ(MCReadWideMoverUpdate(split[1])->Movers.size(), 28u);
    CHECK(MCWideMoverUpdates(0, {}).empty());

    // Short: under its head; a byte short of its movers.
    CHECK(!MCReadWideMoverUpdate(std::span(updates[0]).first(sizeof(MCMPWideMoverUpdateMessage) - 1)).has_value());
    CHECK(!MCReadWideMoverUpdate(std::span(updates[0]).first(updates[0].size() - 1)).has_value());

    // The weapon fire and critical hit updates' pages.
    const std::vector<MCMoverPage> pages1998 = {{.First = 0, .Count = 24}};
    const std::vector<MCMoverPage> pages35 = {{.First = 0, .Count = 24}, {.First = 24, .Count = 11}};
    const MCMoverPage lastOf64{.First = 48, .Count = 16};
    CHECK(MCMoverPages(0).empty());
    CHECK(MCMoverPages(MCMultiPlayer::MaxMovers1998) == pages1998);
    CHECK(MCMoverPages(35) == pages35);
    CHECK_EQ(MCMoverPages(MCMultiPlayer::MaxManyMovers).size(), 3u);
    CHECK(MCMoverPages(MCMultiPlayer::MaxManyMovers).back() == lastOf64);

    // The start's flags past 24: what follows the name's end; none when nothing does, or the name has no end.
    MCMPStartScenarioMessage start{};
    start.Header = GuaranteedHeader(MCMPMessageType::StartScenario);
    const std::span<uint8_t> head = LinkupBytes(start);
    std::vector<uint8_t> message(head.begin(), head.end());
    constexpr std::string_view name = "mp0304t";
    message.insert(message.end(), name.begin(), name.end());
    CHECK(MCStartFlagsPast1998(message).empty());
    message.push_back(0);
    CHECK(MCStartFlagsPast1998(message).empty());
    const std::vector<uint8_t> past = {1, 0, 0, 1, 1};
    message.insert(message.end(), past.begin(), past.end());
    CHECK(std::ranges::equal(MCStartFlagsPast1998(message), past));
}

namespace
{
    /// <summary>A mover for the roster of a match with many units.</summary>
    std::shared_ptr<FakeMover> RosterMech(MCMultiPlayer& game)
    {
        const auto mover = std::make_shared<FakeMover>();
        mover->ObjectClass = MCObjectClass::BattleMech;
        game.AddToMoverRoster(mover);
        return mover;
    }
}

/// <summary>
/// Port-only (Redux HD): in a match whose map needs MCMatchFeature::ManyUnits, the roster takes movers past 1998's 24,
/// and a client gives each what the server says of it: its chunks and order id from the wide mover update (an older one
/// dropped, and one naming movers past the roster), its weapon fire from 1998's update paged from the 25th, and its
/// pilot's escape by ejecting from the start-scenario message's flags after the mission's name.
/// </summary>
TEST_CASE("network: a client in a match with many units updates, fires and starts the movers past 1998's 24")
{
    ClientGame client;
    MCMultiPlayer& game = *client.Game;
    constexpr uint32_t serverId = 1;
    game.ServerID = serverId;
    const MCFeaturesInForce features(MCMatchFeature::ManyUnits);
    constexpr int32_t movers = 40;
    std::vector<std::shared_ptr<FakeMover>> roster;

    for (int32_t i = 0; i < movers; ++i)
    {
        roster.push_back(RosterMech(game));
    }

    CHECK_EQ(game.NumMovers, movers);
    CHECK_EQ(roster.back()->NetRosterIndex, movers - 1);
    game.MoverUpdateSequence = 4;

    // Update 6, in one message.
    constexpr uint32_t moveBase = 0x100;
    constexpr uint32_t statusBase = 0x200;
    std::vector<MCMoverState> states(movers);

    for (size_t i = 0; i < states.size(); ++i)
    {
        states[i].Move = moveBase + static_cast<uint32_t>(i);
        states[i].Status = statusBase + static_cast<uint32_t>(i);
        states[i].Order = static_cast<uint8_t>(i);
    }

    const std::vector<std::vector<uint8_t>> updates = MCWideMoverUpdates(6, states);
    REQUIRE_EQ(updates.size(), 1u);
    Deliver(serverId, updates.front());
    CHECK_CALLED_WITH(roster.front()->MoveChunks, moveBase);
    CHECK_CALLED_WITH(roster.back()->MoveChunks, moveBase + movers - 1);
    // Two updates (4 and 5) were missed: the status is two updates old.
    CHECK_CALLED_WITH(roster.back()->StatusChunks, 2, statusBase + movers - 1);
    CHECK_EQ(roster.back()->FakePilot->LastTacOrderId, movers - 1);
    CHECK_EQ(int{game.MoverUpdateSequence}, 7);

    // Update 5 arrives late, and update 8 names a mover past the roster: both dropped.
    Deliver(serverId, MCWideMoverUpdates(5, states).front());
    states.emplace_back();
    Deliver(serverId, MCWideMoverUpdates(8, states).front());
    CHECK_CALLED(roster.back()->MoveChunks, 1);
    CHECK_EQ(int{game.MoverUpdateSequence}, 7);

    // Weapon fire for the page from the 25th: mover 30's shot.
    constexpr size_t fireCounts = 10;
    constexpr size_t fireChunks = 0x22;
    constexpr uint32_t shot = 0x2a00;
    std::vector<uint8_t> fire =
        Message(MCMPMessageType::MoverWeaponFireUpdate,
                {0, 0, 0, 0, 0, 0, MCMultiPlayer::MaxMovers1998, movers - MCMultiPlayer::MaxMovers1998});
    fire.resize(fireChunks, 0);
    fire[fireCounts + 30 - MCMultiPlayer::MaxMovers1998] = 1;
    PutWord(fire, shot);
    HandleAppMoverWeaponFireUpdate(serverId, fire);
    CHECK_EQ(roster[30]->NumWeaponFireChunks[1], 1);
    CHECK_EQ(roster[30]->WeaponFireChunks[1][0], shot);
    CHECK_EQ(roster[30 - MCMultiPlayer::MaxMovers1998]->NumWeaponFireChunks[1], 0);

    // The start: mover 0's and mover 39's pilots escape by ejecting, mover 38's doesn't.
    roster[movers - 2]->FakePilot->EscapesThruEjection = 1;
    MCMPStartScenarioMessage start{};
    start.Header = GuaranteedHeader(MCMPMessageType::StartScenario);
    start.MoverFlags[0] = 1;
    const std::span<uint8_t> head = LinkupBytes(start);
    std::vector<uint8_t> message(head.begin(), head.end());
    constexpr std::string_view name = "mp0304t";
    message.insert(message.end(), name.begin(), name.end());
    message.push_back(0);
    message.resize(message.size() + movers - MCMultiPlayer::MaxMovers1998, 0);
    message.back() = 1;
    game.InMission = false;
    HandleAppStartScenario(serverId, message);
    CHECK(game.InMission);
    CHECK_EQ(roster.front()->FakePilot->EscapesThruEjection, 1);
    CHECK_EQ(roster[1]->FakePilot->EscapesThruEjection, 0);
    CHECK_EQ(roster[movers - 2]->FakePilot->EscapesThruEjection, 0);
    CHECK_EQ(roster.back()->FakePilot->EscapesThruEjection, 1);
}

/// <summary>
/// Port-only (Redux HD): the chunks of a match whose map needs MCMatchFeature::ManyUnits name a mover by six bits of
/// its roster index: a shot keeps the sixth at bit 31 and a hit at bit 27, which no chunk of 1998's sets, the low five
/// where 1998's have them; a status's target, a pilot's kill and an order's target sit at their word's top as before,
/// read in six bits. A mover under 32 packs as 1998's did.
/// </summary>
TEST_CASE("network: the chunks name movers from 32 to 63 in six bits, and those under 32 as 1998's did")
{
    ClientGame client;
    MCMultiPlayer& game = *client.Game;
    const MCFeaturesInForce features(MCMatchFeature::ManyUnits);
    std::vector<std::shared_ptr<FakeMover>> roster;

    for (int32_t i = 0; i < MCMultiPlayer::MaxManyMovers; ++i)
    {
        roster.push_back(RosterMech(game));
    }

    // A turret attacker whose weapon is a laser, then a missile launcher.
    const std::vector<MCMasterComponent> savedComponents = MasterComponentList;
    MasterComponentList.assign(2, MCMasterComponent{});
    MasterComponentList[0].Form = MCComponentForm::WeaponEnergy;
    MasterComponentList[1].Form = MCComponentForm::WeaponMissile;
    const auto turretType = std::make_shared<MCTurretType>();
    turretType->WeaponType = 0;
    const auto attacker = std::make_shared<MCTurret>();
    attacker->ObjectClass = MCObjectClass::Turret;
    attacker->ObjType = turretType;

    // Weapon 7 hits mover 37 (32 + 5) in location 3, from the right; then mover 31, the last 1998's chunks name.
    MCWeaponFireChunk fire;
    fire.Init();
    fire.BuildMoverTarget(*roster[37], 7, 1, 100.0f, 0, 0, 0, 3);
    MCWeaponFireChunk received = RoundTrip(fire, *attacker);
    CHECK_EQ(fire.Data, 0u | (7u << 2) | (1u << 7) | (5u << 8) | (5u << 13) | (3u << 17) | (1u << 31));
    CHECK(received.EqualTo(fire) != 0);
    CHECK_EQ(received.TargetId, 37);
    fire.Init();
    fire.BuildMoverTarget(*roster[31], 7, 1, 100.0f, 0, 0, 0, 3);
    received = RoundTrip(fire, *attacker);
    CHECK_EQ(fire.Data, 0u | (7u << 2) | (1u << 7) | (31u << 8) | (5u << 13) | (3u << 17));
    CHECK_EQ(received.TargetId, 31);

    // The missile launcher's 9 missiles at mover 63: the counts below the target, the sixth bit still at the top.
    turretType->WeaponType = 1;
    fire.Init();
    fire.BuildMoverTarget(*roster[63], 7, 1, 0.0f, 9, 7, 3, 3);
    received = RoundTrip(fire, *attacker);
    CHECK_EQ(fire.Data,
             0u | (7u << 2) | (1u << 7) | (3u << 8) | (7u << 12) | (9u << 16) | (31u << 20) | (5u << 25) | (1u << 31));
    CHECK(received.EqualTo(fire) != 0);
    CHECK_EQ(received.TargetId, 63);
    MasterComponentList = savedComponents;

    // A hit on mover 45 (32 + 13).
    MCWeaponHitChunk hit = EmptyWeaponHitChunk();
    hit.TargetType = 0;
    hit.TargetId = 45;
    hit.Cause = -2;
    hit.Damage = 12.25f;
    hit.HitLocation = 4;
    hit.EntryAngle = 2;
    hit.Pack();
    CHECK_EQ(hit.Data, 0u | (49u << 2) | (13u << 12) | (5u << 17) | (6u << 20) | (2u << 24) | (1u << 27));
    MCWeaponHitChunk hitReceived = EmptyWeaponHitChunk();
    hitReceived.Data = hit.Data;
    hitReceived.Unpack();
    CHECK(hitReceived.EqualTo(hit) != 0);
    CHECK_EQ(hitReceived.TargetId, 45);

    // A status whose target is mover 50 (the check's error a global, which only an unpack clears).
    MCStatusChunk status;
    status.BodyState = 2;
    status.TargetType = 1;
    status.TargetId = 50;
    StatusChunkUnpackErr = 0;
    status.Pack();
    CHECK_EQ(StatusChunkUnpackErr, 0);
    CHECK_EQ(status.Data, 2u | (1u << 5) | (50u << 8));
    MCStatusChunk statusReceived;
    statusReceived.Data = status.Data;
    statusReceived.Unpack();
    CHECK_EQ(StatusChunkUnpackErr, 0);
    CHECK_EQ(statusReceived.TargetId, 50);

    // Mover 60's pilot's kill.
    MCWorldStateChunk kill;
    kill.BuildPilotKillStat(60, 4, MCMultiPlayer::MaxManyMovers);
    const MCWorldStateChunk killed = RoundTrip(kill);
    CHECK_EQ(kill.Data, 9u | (4u << 4) | (60u << 7));
    CHECK_EQ(killed.Param1, 60);

    // An order to attack mover 40.
    MCTacticalOrder order;
    order.Reset(MCOrderOrigin::Player, MCTacticalOrderCode::AttackObject, 1);
    order.Target = roster[40];
    order.Pack();
    MCTacticalOrder orderReceived;
    orderReceived.Data[0] = order.Data[0];
    orderReceived.Data[1] = order.Data[1];
    orderReceived.Unpack();
    CHECK(LockObject(orderReceived.Target) == roster[40]);
}

/// <summary>
/// Port-only (Redux HD): the roster holds 1998's 24 movers, ManyUnits' 64, MoreUnits' 256, by the features in force.
/// </summary>
TEST_CASE("network: the mover roster holds 24, 64 with many units, 256 with more units")
{
    CHECK_EQ(MCMultiPlayer::RosterLimit(), MCMultiPlayer::MaxMovers1998);
    {
        const MCFeaturesInForce features(MCMatchFeature::ManyUnits);
        CHECK_EQ(MCMultiPlayer::RosterLimit(), MCMultiPlayer::MaxManyMovers);
    }

    {
        const MCFeaturesInForce features(MCMatchFeature::MoreUnits);
        CHECK_EQ(MCMultiPlayer::RosterLimit(), MCMultiPlayer::MaxMovers);
    }

    {
        const MCFeaturesInForce features(MCMatchFeature::ManyUnits | MCMatchFeature::MoreUnits);
        CHECK_EQ(MCMultiPlayer::RosterLimit(), MCMultiPlayer::MaxMovers);
    }

    CHECK_EQ(MCMultiPlayer::MaxMovers, 256);
}

/// <summary>
/// Port-only (Redux HD): a match whose map needs MCMatchFeature::MoreUnits names every unit in 16 bits: the mover
/// update's first mover and count, each fire entry (a chunk taking six bytes, its index's rest above the word), each
/// mover's critical hits and radio lines, each turret's target. Each reads back whole from as many messages as a link
/// carries; one shorter than its head or its entries is refused.
/// </summary>
TEST_CASE("network: a match with more units names every unit in 16 bits, in messages a link carries")
{
    // 256 movers' update: five messages of 52 or fewer, numbered 9 to 13, each head's first and count 16 bits.
    std::vector<MCMoverState> movers(MCMultiPlayer::MaxMovers);

    for (size_t i = 0; i < movers.size(); ++i)
    {
        movers[i].Move = 0x10000000u + static_cast<uint32_t>(i);
        movers[i].Status = 0x20000000u + static_cast<uint32_t>(i) * 3;
        movers[i].Order = static_cast<uint8_t>(i * 5);
    }

    const std::vector<std::vector<uint8_t>> updates =
        MCWideMoverUpdates(9, movers, MCMPMessageType::MoreUnitsMoverUpdate);
    REQUIRE_EQ(updates.size(), 5u);
    std::vector<MCMoverState> read;

    for (size_t i = 0; i < updates.size(); ++i)
    {
        CHECK(updates[i].size() <= MCMultiPlayer::MaxWireMessage);
        CHECK_EQ(LinkupHeaderOf(updates[i]), PlainHeader(MCMPMessageType::MoreUnitsMoverUpdate));
        const std::optional<MCWideMoverUpdate> update = MCReadWideMoverUpdate(updates[i]);
        REQUIRE(update.has_value());
        CHECK_EQ(update->Sequence, 9 + i);
        CHECK_EQ(update->First, std::ssize(read));
        read.insert(read.end(), update->Movers.begin(), update->Movers.end());
    }

    CHECK(read == movers);
    CHECK_EQ(MCReadWideMoverUpdate(updates.back())->First, 208);
    CHECK_EQ(updates.back().size(), sizeof(MCMPMoreUnitsMoverUpdateMessage) + 48 * 9);
    CHECK(!MCReadWideMoverUpdate(std::span(updates[0]).first(sizeof(MCMPMoreUnitsMoverUpdateMessage) - 1)).has_value());
    CHECK(!MCReadWideMoverUpdate(std::span(updates[0]).first(updates[0].size() - 1)).has_value());

    // The fire chunks: four bytes in the wide turret fire, six in a MoreUnits match's.
    CHECK_EQ(MCFireChunkBytes(MCMPMessageType::WideTurretFire), sizeof(uint32_t));
    CHECK_EQ(MCFireChunkBytes(MCMPMessageType::MoreUnitsMoverFire), MCMoreUnitsChunkBytes);
    CHECK_EQ(MCFireChunkBytes(MCMPMessageType::MoreUnitsTurretFire), MCMoreUnitsChunkBytes);
    CHECK_EQ(MCFireChunkBytes(MCMPMessageType::MoreUnitsMoverUpdate), 0u);

    // Movers 0 and 255 fire, a shot's index rest up to the 16th bit; mover 255's 300 chunks more than a message holds.
    for (const MCMPMessageType type : {MCMPMessageType::MoreUnitsMoverFire, MCMPMessageType::MoreUnitsTurretFire})
    {
        std::vector<MCUnitFire> fire = {{.Index = 0, .Chunks = {0x100}},
                                        {.Index = 64, .Chunks = {0x200 | (uint64_t{0x3ff} << 32), 0x300}},
                                        {.Index = 255, .Chunks = {}}};

        for (uint64_t i = 0; i < 300; ++i)
        {
            fire[2].Chunks.push_back(0x80001000u + (i << 8) + ((i % 4) << 32));
        }

        fire.push_back({.Index = 0xfffe, .Chunks = {0xffffffffffffull}});
        const std::vector<std::vector<uint8_t>> fires = MCFireMessages(type, fire);
        CHECK(fires.size() > 3);
        std::map<uint16_t, std::vector<uint64_t>> firedBy;
        size_t chunks = 0;

        for (const std::vector<uint8_t>& message : fires)
        {
            CHECK(message.size() <= MCMultiPlayer::MaxWireMessage);
            CHECK_EQ(LinkupHeaderOf(message), GuaranteedHeader(type));
            const std::optional<std::vector<MCUnitFire>> unitsFired = MCReadFireMessage(message);
            REQUIRE(unitsFired.has_value());
            size_t messageChunks = 0;

            for (const MCUnitFire& unit : *unitsFired)
            {
                CHECK(!unit.Chunks.empty());
                messageChunks += unit.Chunks.size();
                firedBy[unit.Index].insert(firedBy[unit.Index].end(), unit.Chunks.begin(), unit.Chunks.end());
            }

            CHECK_EQ(message.size(), sizeof(MCMPWideTurretFireMessage) +
                                         unitsFired->size() * sizeof(MCMPWideTurretFireEntry) +
                                         messageChunks * MCMoreUnitsChunkBytes);
            chunks += messageChunks;
        }

        CHECK_EQ(chunks, 304u);
        CHECK_EQ(firedBy.size(), fire.size());

        for (const MCUnitFire& unit : fire)
        {
            CHECK(firedBy[unit.Index] == unit.Chunks);
        }

        CHECK(MCFireMessages(type, {}).empty());
        const std::vector<uint8_t>& first = fires.front();
        CHECK(!MCReadFireMessage(std::span(first).first(sizeof(MCMPWideTurretFireMessage) - 1)).has_value());
        CHECK(!MCReadFireMessage(std::span(first).first(first.size() - 1)).has_value());
    }

    // 600 turrets' targets, two bytes each: three messages, numbered 4 to 6; movers 255 and none among them.
    std::vector<uint16_t> targets(600);

    for (size_t i = 0; i < targets.size(); ++i)
    {
        targets[i] = i % 3 == 0 ? MCMoreUnitsNoTarget : static_cast<uint16_t>(i % 256);
    }

    const std::vector<std::vector<uint8_t>> aims = MCMoreUnitsTurretUpdates(4, targets);
    REQUIRE_EQ(aims.size(), 3u);
    std::vector<uint16_t> aimed;

    for (size_t i = 0; i < aims.size(); ++i)
    {
        CHECK(aims[i].size() <= MCMultiPlayer::MaxWireMessage);
        CHECK_EQ(LinkupHeaderOf(aims[i]), PlainHeader(MCMPMessageType::MoreUnitsTurretUpdate));
        const std::optional<MCMoreUnitsTurretUpdate> update = MCReadMoreUnitsTurretUpdate(aims[i]);
        REQUIRE(update.has_value());
        CHECK_EQ(update->Sequence, 4 + i);
        CHECK_EQ(update->First, aimed.size());
        aimed.insert(aimed.end(), update->Targets.begin(), update->Targets.end());
    }

    CHECK(aimed == targets);
    CHECK_EQ(std::ranges::count(aimed, uint16_t{255}), 1);
    CHECK(MCMoreUnitsTurretUpdates(0, {}).empty());
    CHECK(!MCReadMoreUnitsTurretUpdate(std::span(aims[0]).first(sizeof(MCMPWideTurretUpdateMessage) - 1)).has_value());

    // Critical hits and radio lines for 40 movers up to 255, the most of each a mover queues: many messages, each mover
    // whole in one.
    std::vector<MCUnitCriticalHits> hits;

    for (uint16_t i = 0; i < 40; ++i)
    {
        MCUnitCriticalHits mover{.Index = static_cast<uint16_t>(255 - i * 6)};
        mover.CriticalHits.assign(i % 2 == 0 ? size_t{MCMover::MaxWeaponFireChunks} : size_t{i},
                                  static_cast<uint8_t>(i));
        mover.Radio.assign(size_t{i} % MCMover::MaxRadioChunks, static_cast<uint8_t>(0x80 + i));
        hits.push_back(std::move(mover));
    }

    const std::vector<std::vector<uint8_t>> criticals = MCMoreUnitsCriticalHitMessages(hits);
    CHECK(criticals.size() > 5);
    std::vector<MCUnitCriticalHits> hitsRead;

    for (const std::vector<uint8_t>& message : criticals)
    {
        CHECK(message.size() <= MCMultiPlayer::MaxWireMessage);
        CHECK_EQ(LinkupHeaderOf(message), GuaranteedHeader(MCMPMessageType::MoreUnitsCriticalHits));
        const std::optional<std::vector<MCUnitCriticalHits>> movers = MCReadMoreUnitsCriticalHits(message);
        REQUIRE(movers.has_value());
        hitsRead.insert(hitsRead.end(), movers->begin(), movers->end());
    }

    CHECK(hitsRead == hits);
    CHECK(MCMoreUnitsCriticalHitMessages({}).empty());
    const std::vector<uint8_t>& first = criticals.front();
    CHECK(
        !MCReadMoreUnitsCriticalHits(std::span(first).first(sizeof(MCMPMoreUnitsCriticalHitsMessage) - 1)).has_value());
    CHECK(
        !MCReadMoreUnitsCriticalHits(std::span(first).first(sizeof(MCMPMoreUnitsCriticalHitsMessage) + 1)).has_value());
    CHECK(!MCReadMoreUnitsCriticalHits(std::span(first).first(first.size() - 1)).has_value());
}

/// <summary>
/// Port-only (Redux HD): in a match whose map needs MCMatchFeature::MoreUnits, the roster takes 256 movers, and a client
/// gives each what the server says of it in 16 bits: its chunks and order id from the mover update, its weapon fire,
/// its critical hits and radio lines, a turret's aim at it, its pilot's escape by ejecting from the start's flags. A
/// mover or turret past the roster gets nothing.
/// </summary>
TEST_CASE("network: a client in a match with more units updates, fires, hits, aims and starts the movers past 64")
{
    ClientGame client;
    MCMultiPlayer& game = *client.Game;
    constexpr uint32_t serverId = 1;
    game.ServerID = serverId;
    const MCFeaturesInForce features(MCMatchFeature::MoreUnits);
    constexpr int32_t movers = MCMultiPlayer::MaxMovers;
    constexpr int32_t last = movers - 1;
    std::vector<std::shared_ptr<FakeMover>> roster;

    for (int32_t i = 0; i < movers; ++i)
    {
        roster.push_back(RosterMech(game));
    }

    CHECK_EQ(game.NumMovers, movers);
    CHECK_EQ(roster.back()->NetRosterIndex, last);
    game.MoverUpdateSequence = 6;

    // Updates 6 to 10, one each message.
    constexpr uint32_t moveBase = 0x100;
    constexpr uint32_t statusBase = 0x200;
    std::vector<MCMoverState> states(movers);

    for (size_t i = 0; i < states.size(); ++i)
    {
        states[i].Move = moveBase + static_cast<uint32_t>(i);
        states[i].Status = statusBase + static_cast<uint32_t>(i);
        states[i].Order = static_cast<uint8_t>(i);
    }

    const std::vector<std::vector<uint8_t>> updates =
        MCWideMoverUpdates(6, states, MCMPMessageType::MoreUnitsMoverUpdate);

    for (const std::vector<uint8_t>& update : updates)
    {
        Deliver(serverId, update);
    }

    CHECK_CALLED_WITH(roster.front()->MoveChunks, moveBase);
    CHECK_CALLED_WITH(roster[200]->MoveChunks, moveBase + 200);
    CHECK_CALLED_WITH(roster.back()->MoveChunks, moveBase + last);
    CHECK_CALLED_WITH(roster.back()->StatusChunks, 0, statusBase + last);
    CHECK_EQ(roster.back()->FakePilot->LastTacOrderId, last);
    CHECK_EQ(int{game.MoverUpdateSequence}, 6 + std::ssize(updates));

    // Weapon fire for movers 200 and 255, its index rest kept; mover 300's, past the roster, no one's.
    constexpr uint64_t shot = 0x2a00 | (uint64_t{3} << 32);
    const std::vector<MCUnitFire> fire = {
        {.Index = 200, .Chunks = {shot}}, {.Index = last, .Chunks = {shot, shot}}, {.Index = 300, .Chunks = {shot}}};
    const std::vector<std::vector<uint8_t>> fires = MCFireMessages(MCMPMessageType::MoreUnitsMoverFire, fire);
    REQUIRE_EQ(fires.size(), 1u);
    Deliver(serverId, fires.front());
    CHECK_EQ(roster[200]->NumWeaponFireChunks[1], 1);
    CHECK_EQ(roster[200]->WeaponFireChunks[1][0], shot);
    CHECK_EQ(roster.back()->NumWeaponFireChunks[1], 2);
    CHECK_EQ(roster[200 - MCMultiPlayer::MaxManyMovers]->NumWeaponFireChunks[1], 0);

    // Critical hits and a radio line for mover 255.
    const std::vector<MCUnitCriticalHits> hits = {{.Index = last, .CriticalHits = {5, 6}, .Radio = {1}},
                                                  {.Index = 300, .CriticalHits = {7}, .Radio = {}}};
    Deliver(serverId, MCMoreUnitsCriticalHitMessages(hits).front());
    CHECK_EQ(roster.back()->NumCriticalHitChunks[1], 2);
    CHECK_EQ(roster.back()->NumRadioChunks[1], 1);

    // A turret aims at mover 255, then at none, then at one past the roster (none).
    const auto turret = std::make_shared<MCTurret>();
    turret->ObjectClass = MCObjectClass::Turret;
    game.AddToTurretRoster(turret);
    Deliver(serverId, MCMoreUnitsTurretUpdates(0, std::vector<uint16_t>{last}).front());
    CHECK(LockObject(turret->Target) == roster.back());
    Deliver(serverId, MCMoreUnitsTurretUpdates(1, std::vector<uint16_t>{MCMoreUnitsNoTarget}).front());
    CHECK(LockObject(turret->Target) == nullptr);
    Deliver(serverId, MCMoreUnitsTurretUpdates(2, std::vector<uint16_t>{last}).front());
    Deliver(serverId, MCMoreUnitsTurretUpdates(3, std::vector<uint16_t>{300}).front());
    CHECK(LockObject(turret->Target) == nullptr);

    // The start: mover 255's pilot escapes by ejecting, its flag the 232nd past the name.
    MCMPStartScenarioMessage start{};
    start.Header = GuaranteedHeader(MCMPMessageType::StartScenario);
    const std::span<uint8_t> head = LinkupBytes(start);
    std::vector<uint8_t> message(head.begin(), head.end());
    constexpr std::string_view name = "mp0304t";
    message.insert(message.end(), name.begin(), name.end());
    message.push_back(0);
    message.resize(message.size() + movers - MCMultiPlayer::MaxMovers1998, 0);
    message.back() = 1;
    CHECK(message.size() <= MCMultiPlayer::MaxWireMessage);
    game.InMission = false;
    HandleAppStartScenario(serverId, message);
    CHECK(game.InMission);
    CHECK_EQ(roster[last - 1]->FakePilot->EscapesThruEjection, 0);
    CHECK_EQ(roster.back()->FakePilot->EscapesThruEjection, 1);
}

/// <summary>
/// Port: update numbers come in RFC 1982's order (MCSerialBefore). Its section 5.2's pairs at 8 bits, the first of each
/// greater; its undefined pairs, half the numbers apart, in neither order; every other pair of different numbers in one.
/// At the updates' 16 bits the number after 65,535 is 0, and later.
/// </summary>
TEST_CASE("network: update numbers come in RFC 1982's order, counted round the top of their bits")
{
    constexpr std::array<std::pair<uint8_t, uint8_t>, 10> greater = {
        {{1, 0}, {44, 0}, {100, 0}, {100, 44}, {200, 100}, {255, 200}, {0, 255}, {100, 255}, {0, 200}, {44, 200}}};

    for (const auto& [later, earlier] : greater)
    {
        CHECK(MCSerialBefore(earlier, later));
        CHECK(!MCSerialBefore(later, earlier));
    }

    constexpr int numbers = UINT8_MAX + 1;
    constexpr int half = numbers / 2;
    int misordered = 0;

    for (int a = 0; a < numbers; ++a)
    {
        for (int b = 0; b < numbers; ++b)
        {
            const auto first = static_cast<uint8_t>(a);
            const auto second = static_cast<uint8_t>(b);
            const int orders = int{MCSerialBefore(first, second)} + int{MCSerialBefore(second, first)};
            const int expected = a == b || std::abs(a - b) == half ? 0 : 1;
            misordered += orders == expected ? 0 : 1;
        }
    }

    CHECK_EQ(misordered, 0);

    constexpr uint16_t top = UINT16_MAX;
    CHECK(MCSerialBefore<uint16_t>(top, 0));
    CHECK(!MCSerialBefore<uint16_t>(0, top));
    CHECK(MCSerialBefore<uint16_t>(top - 1, 1));
    CHECK(MCSerialBefore<uint16_t>(4, 6));
    CHECK(!MCSerialBefore<uint16_t>(6, 4));
    CHECK(!MCSerialBefore<uint16_t>(6, 6));
}

/// <summary>
/// Port-only (Redux HD) (OB-274): a host drops out as the mover and turret updates' numbers come round from 65,535 to 0,
/// its last updates reaching one guest only. That guest, taking the match over, numbers its own on from 0; the other,
/// still awaiting 65,535, takes them from 0 on in every kind of update (1998's, the wide ones and MoreUnits'), and drops
/// the old host's 65,535 when it comes late. The original dropped every update after, and that guest's units stood
/// still for the rest of the match.
/// </summary>
TEST_CASE("network: a client that missed the last updates before their numbers came round to 0 takes the next server's")
{
    ClientGame client;
    MCMultiPlayer& game = *client.Game;
    const std::shared_ptr<FakeMover> mover = RosterMech(game);
    const auto turret = std::make_shared<MCTurret>();
    turret->ObjectClass = MCObjectClass::Turret;
    game.AddToTurretRoster(turret);
    constexpr uint32_t oldServer = 1;
    constexpr uint32_t newServer = 2;
    constexpr uint16_t top = UINT16_MAX;
    constexpr uint8_t moverIndex = 0;
    constexpr uint8_t noTarget = UINT8_MAX;
    constexpr uint8_t orderId = 3;
    constexpr uint32_t moveChunk = 0x100;
    constexpr uint32_t statusChunk = 0x200;

    // 1998's updates for the one mover and the one turret.
    const auto numbered = [](MCMPMessageType type, uint16_t sequence)
    { return Message(type, {static_cast<uint8_t>(sequence), static_cast<uint8_t>(sequence >> CHAR_BIT)}); };
    const auto moverUpdate = [&](uint16_t sequence, uint32_t step)
    {
        std::vector<uint8_t> update = numbered(MCMPMessageType::MoverUpdate, sequence);
        PutWord(update, moveChunk + step);
        PutWord(update, statusChunk + step);
        update.push_back(orderId);
        return update;
    };

    const auto turretUpdate = [&](uint16_t sequence, uint8_t target)
    {
        std::vector<uint8_t> update = numbered(MCMPMessageType::TurretUpdate, sequence);
        update.push_back(target);
        return update;
    };

    const auto states = [&](uint32_t step)
    { return std::vector<MCMoverState>{{.Move = moveChunk + step, .Status = statusChunk + step, .Order = orderId}}; };

    // The guest taking over got the old server's 65,535s: it numbers its own on from 0.
    game.MoverUpdateSequence = top;
    game.TurretUpdateSequence = top;
    HandleAppMoverUpdate(oldServer, moverUpdate(top, 0));
    HandleAppTurretUpdate(oldServer, turretUpdate(top, noTarget));
    CHECK_EQ(int{game.MoverUpdateSequence}, 0);
    CHECK_EQ(int{game.TurretUpdateSequence}, 0);

    // The other guest, still awaiting 65,535, takes the new server's 0 in each kind of update, one update missed.
    game.MoverUpdateSequence = top;
    game.TurretUpdateSequence = top;
    HandleAppMoverUpdate(newServer, moverUpdate(0, 1));
    CHECK_CALLED_WITH(mover->MoveChunks, moveChunk + 1);
    CHECK_CALLED_WITH(mover->StatusChunks, 1, statusChunk + 1);
    CHECK_EQ(int{game.MoverUpdateSequence}, 1);

    game.MoverUpdateSequence = top;
    HandleAppWideMoverUpdate(newServer, MCWideMoverUpdates(0, states(2)).front());
    CHECK_CALLED_WITH(mover->MoveChunks, moveChunk + 2);
    CHECK_CALLED_WITH(mover->StatusChunks, 1, statusChunk + 2);
    CHECK_EQ(int{game.MoverUpdateSequence}, 1);

    game.MoverUpdateSequence = top;
    HandleAppWideMoverUpdate(newServer,
                             MCWideMoverUpdates(0, states(3), MCMPMessageType::MoreUnitsMoverUpdate).front());
    CHECK_CALLED_WITH(mover->MoveChunks, moveChunk + 3);
    CHECK_CALLED_WITH(mover->StatusChunks, 1, statusChunk + 3);
    CHECK_EQ(int{game.MoverUpdateSequence}, 1);

    HandleAppTurretUpdate(newServer, turretUpdate(0, moverIndex));
    CHECK(LockObject(turret->Target) == mover);
    CHECK_EQ(int{game.TurretUpdateSequence}, 1);

    game.TurretUpdateSequence = top;
    HandleAppWideTurretUpdate(newServer, MCWideTurretUpdates(0, std::vector<uint8_t>{noTarget}).front());
    CHECK(LockObject(turret->Target) == nullptr);
    CHECK_EQ(int{game.TurretUpdateSequence}, 1);

    game.TurretUpdateSequence = top;
    HandleAppMoreUnitsTurretUpdate(newServer, MCMoreUnitsTurretUpdates(0, std::vector<uint16_t>{moverIndex}).front());
    CHECK(LockObject(turret->Target) == mover);
    CHECK_EQ(int{game.TurretUpdateSequence}, 1);

    // The old server's 65,535s come late: older, dropped.
    HandleAppMoverUpdate(oldServer, moverUpdate(top, 0));
    HandleAppWideMoverUpdate(oldServer, MCWideMoverUpdates(top, states(0)).front());
    HandleAppTurretUpdate(oldServer, turretUpdate(top, noTarget));
    HandleAppMoreUnitsTurretUpdate(oldServer,
                                   MCMoreUnitsTurretUpdates(top, std::vector<uint16_t>{MCMoreUnitsNoTarget}).front());
    CHECK_CALLED(mover->MoveChunks, 4);
    CHECK(LockObject(turret->Target) == mover);
    CHECK_EQ(int{game.MoverUpdateSequence}, 1);
    CHECK_EQ(int{game.TurretUpdateSequence}, 1);
}

/// <summary>
/// Port-only (Redux HD): the chunks of a match whose map needs MCMatchFeature::MoreUnits name a mover past 63: a shot
/// keeps its index's bits from the seventh on above its word (bits 32-41 of MCWeaponFireChunk::Data, a MoreUnits
/// fire message's six bytes), a hit its bits from the sixth on in its word's spare bits 27-31 (ten bits); a status's
/// target, a pilot's kill and an order's target read 16 bits at their word's top. A mover under 64 packs as a ManyUnits
/// match's did, its word alone.
/// </summary>
TEST_CASE("network: the chunks name movers from 64 to 255 in a match with more units, and those under 64 as before")
{
    ClientGame client;
    MCMultiPlayer& game = *client.Game;
    const MCFeaturesInForce features(MCMatchFeature::MoreUnits);
    std::vector<std::shared_ptr<FakeMover>> roster;

    for (int32_t i = 0; i < MCMultiPlayer::MaxMovers; ++i)
    {
        roster.push_back(RosterMech(game));
    }

    // A turret attacker whose weapon is a laser, then a missile launcher.
    const std::vector<MCMasterComponent> savedComponents = MasterComponentList;
    MasterComponentList.assign(2, MCMasterComponent{});
    MasterComponentList[0].Form = MCComponentForm::WeaponEnergy;
    MasterComponentList[1].Form = MCComponentForm::WeaponMissile;
    const auto turretType = std::make_shared<MCTurretType>();
    turretType->WeaponType = 0;
    const auto attacker = std::make_shared<MCTurret>();
    attacker->ObjectClass = MCObjectClass::Turret;
    attacker->ObjType = turretType;

    // Weapon 7 hits mover 255 (low five 31, sixth 1, rest 3) in location 3, from the right; mover 37 packs as a
    // ManyUnits match's did.
    MCWeaponFireChunk fire;
    fire.Init();
    fire.BuildMoverTarget(*roster[255], 7, 1, 100.0f, 0, 0, 0, 3);
    MCWeaponFireChunk received = RoundTrip(fire, *attacker);
    CHECK_EQ(fire.Data,
             0u | (7u << 2) | (1u << 7) | (31u << 8) | (5u << 13) | (3u << 17) | (1u << 31) | (uint64_t{3} << 32));
    CHECK(received.EqualTo(fire) != 0);
    CHECK_EQ(received.TargetId, 255);
    fire.Init();
    fire.BuildMoverTarget(*roster[37], 7, 1, 100.0f, 0, 0, 0, 3);
    received = RoundTrip(fire, *attacker);
    CHECK_EQ(fire.Data, 0u | (7u << 2) | (1u << 7) | (5u << 8) | (5u << 13) | (3u << 17) | (1u << 31));
    CHECK_EQ(received.TargetId, 37);

    // The missile launcher's 9 missiles at mover 200 (low five 8, sixth 0, rest 3).
    turretType->WeaponType = 1;
    fire.Init();
    fire.BuildMoverTarget(*roster[200], 7, 1, 0.0f, 9, 7, 3, 3);
    received = RoundTrip(fire, *attacker);
    CHECK_EQ(fire.Data, 0u | (7u << 2) | (1u << 7) | (3u << 8) | (7u << 12) | (9u << 16) | (8u << 20) | (5u << 25) |
                            (uint64_t{3} << 32));
    CHECK(received.EqualTo(fire) != 0);
    CHECK_EQ(received.TargetId, 200);
    MasterComponentList = savedComponents;

    // A hit on mover 255 (low five 31, the rest 7 at bit 27); one on mover 45 as a ManyUnits match's.
    MCWeaponHitChunk hit = EmptyWeaponHitChunk();
    hit.TargetType = 0;
    hit.TargetId = 255;
    hit.Cause = -2;
    hit.Damage = 12.25f;
    hit.HitLocation = 4;
    hit.EntryAngle = 2;
    hit.Pack();
    CHECK_EQ(hit.Data, 0u | (49u << 2) | (31u << 12) | (5u << 17) | (6u << 20) | (2u << 24) | (7u << 27));
    MCWeaponHitChunk hitReceived = EmptyWeaponHitChunk();
    hitReceived.Data = hit.Data;
    hitReceived.Unpack();
    CHECK(hitReceived.EqualTo(hit) != 0);
    CHECK_EQ(hitReceived.TargetId, 255);
    hit.TargetId = 45;
    hit.Pack();
    CHECK_EQ(hit.Data, 0u | (49u << 2) | (13u << 12) | (5u << 17) | (6u << 20) | (2u << 24) | (1u << 27));

    // A status whose target is mover 250.
    MCStatusChunk status;
    status.BodyState = 2;
    status.TargetType = 1;
    status.TargetId = 250;
    StatusChunkUnpackErr = 0;
    status.Pack();
    CHECK_EQ(StatusChunkUnpackErr, 0);
    CHECK_EQ(status.Data, 2u | (1u << 5) | (250u << 8));
    MCStatusChunk statusReceived;
    statusReceived.Data = status.Data;
    statusReceived.Unpack();
    CHECK_EQ(StatusChunkUnpackErr, 0);
    CHECK_EQ(statusReceived.TargetId, 250);

    // Mover 255's pilot's kill.
    MCWorldStateChunk kill;
    kill.BuildPilotKillStat(255, 4, MCMultiPlayer::MaxMovers);
    const MCWorldStateChunk killed = RoundTrip(kill);
    CHECK_EQ(kill.Data, 9u | (4u << 4) | (255u << 7));
    CHECK_EQ(killed.Param1, 255);

    // An order to attack mover 254.
    MCTacticalOrder order;
    order.Reset(MCOrderOrigin::Player, MCTacticalOrderCode::AttackObject, 1);
    order.Target = roster[254];
    order.Pack();
    MCTacticalOrder orderReceived;
    orderReceived.Data[0] = order.Data[0];
    orderReceived.Data[1] = order.Data[1];
    orderReceived.Unpack();
    CHECK(LockObject(orderReceived.Target) == roster[254]);
}

/// <summary>
/// The server's fire spreading to a forest tile, a bridge or a wall (a misc terrain object) gives that object's fire
/// more burn time on each client. Clients took the object for a terrain object, another class, and crashed.
/// </summary>
TEST_CASE("network: a client lights the forest tile the server's fire spread to")
{
    ClientGame client;
    client.Scope.Context().SetObjectSystem(std::make_shared<MCObjectSystem>(std::make_unique<MCObjectTypeManager>()));
    client.Scope.Context().SetEffectSystem(std::make_unique<MCEffectSystem>(4, 30.0f));

    // A forest tile in block 3 (vertex 17, item 5), burning with a second left.
    const auto forest = std::make_shared<MCMiscTerrainObject>();
    forest->ObjType = std::make_shared<MCMiscTerrainObjectType>();
    forest->ObjectClass = MCObjectClass::MiscTerrainObject;
    forest->SetPartId(0x1000 + 3 * 0xc80 + 17 * 8 + 5);
    const std::shared_ptr<MCObjectList> block = ObjectList()->FindOrAddList("RBlk3");
    block->Add(forest);
    const auto fire = std::make_shared<MCFire>();
    fire->Flames.resize(1);
    fire->Flames[0].TimeLeftToBurn = 1.0f;
    forest->FireObject.Light(fire);

    MCWorldStateChunk spread;
    spread.BuildTerrainFire(*forest, 10);
    spread.Pack();
    std::vector<uint8_t> world = Message(MCMPMessageType::WorldStateUpdate, {0, 0, 0, 0, 0, 0, 1, 0});
    PutWord(world, spread.Data);
    HandleAppWorldStateUpdate(1, world);
    CHECK_EQ(fire->Flames[0].TimeLeftToBurn, 11.0f);

    CHECK(block->Remove(*forest));
}

/// <summary>
/// A critical hit the server sends names a body location and critical space; one on an empty space (item 0xff) or a
/// location the mech doesn't have is skipped (issue #25: the original hit inventory item -1).
/// </summary>
TEST_CASE("network: a critical hit on an empty critical space hits no item")
{
    ClientGame client;
    const auto mech = std::make_shared<FakeMover>();
    mech->Body.resize(1);
    mech->Body[0].CriticalSpaces.resize(2);
    mech->Body[0].CriticalSpaces[0].InventoryID = 0xff;
    mech->Body[0].CriticalSpaces[1].InventoryID = 3;
    const std::array<uint8_t, 4> chunks{0x00, 0x01, 0x05, 0x70};
    mech->AddCriticalHitChunks(1, chunks);
    CHECK_EQ(mech->NumCriticalHitChunks[1], 4);
    mech->UpdateCriticalHitChunks(1);
    CHECK_EQ(mech->NumCriticalHitChunks[1], 0);
    CHECK(mech->Inventory.empty());
    CHECK_EQ(mech->Body[0].DamageState, 0);
}

namespace
{
    /// <summary>A mech that notes the items its hits reach.</summary>
    class ItemHitMech : public FakeMover
    {
    public:
        int HitInventoryItem(int32_t itemIndex, int) override
        {
            ItemsHit(itemIndex);
            return 0;
        }

        MCMock::Calls<int32_t> ItemsHit;
    };
}

/// <summary>
/// OB-279: a critical hit the server sends marks its space hit on a guest's game, as the server's marks it, so the
/// location's destruction after hits the item there once on both (the original hit it again on the guest's alone).
/// </summary>
TEST_CASE("network: a critical hit from the server marks its space, and the location's destruction skips its item")
{
    ClientGame client;
    constexpr int32_t item = 3;
    constexpr int32_t space = 1;
    const auto mech = std::make_shared<ItemHitMech>();
    mech->Inventory.resize(item + 1);
    mech->Body.resize(NumMechBodyLocations);
    std::vector<MCCriticalSpace>& head = mech->Body[MechHead].CriticalSpaces;
    head.resize(static_cast<size_t>(NumLocationCriticalSpaces[MechHead]));

    for (MCCriticalSpace& empty : head)
    {
        empty.InventoryID = 0xff;
    }

    head[space].InventoryID = item;
    const std::array<uint8_t, 1> chunk{static_cast<uint8_t>(MechHead * MCMover::CriticalSpacesPerLocation + space)};
    mech->AddCriticalHitChunks(1, chunk);
    mech->UpdateCriticalHitChunks(1);
    CHECK(head[space].Hit != 0);
    REQUIRE_EQ(mech->ItemsHit.Count(), 1u);
    CHECK_EQ(std::get<0>(mech->ItemsHit.At(0)), item);

    mech->DestroyBodyLocation(MechHead);
    CHECK_EQ(mech->Body[MechHead].DamageState, 2);
    CHECK_EQ(mech->ItemsHit.Count(), 1u);
}

namespace
{
    /// <summary>A mech that notes its shots made and its items hit, in order.</summary>
    class ShotsThenHitsMech : public FakeMover
    {
    public:
        int32_t UpdateWeaponFireChunks(int32_t which) override
        {
            NumWeaponFireChunks[which] = 0;
            Made.emplace_back("shots");
            return 0;
        }

        int HitInventoryItem(int32_t, int) override
        {
            Made.emplace_back("hit");
            return 0;
        }

        std::vector<std::string> Made;
    };
}

/// <summary>
/// A critical hit among the host's hits, on a guest's game: the shots its host sent before it are made first, as in the
/// unit's own turn (red before: a hit on its ammunition blew up a round already shot). A hit message shorter than its
/// hits makes none (red before: the bytes missing read as zeros, a hit on another unit).
/// </summary>
TEST_CASE("network: a unit's shots are made before a critical hit sent after them, and a cut hit message makes none")
{
    ClientGame client;
    const MCFeaturesInForce told(MCMatchFeature::HitsInOrder);
    const auto mech = std::make_shared<ShotsThenHitsMech>();
    client.Game->AddToMoverRoster(mech);
    mech->SetAwakeFlag(true);
    mech->Inventory.resize(1);
    mech->Body.resize(NumMechBodyLocations);
    mech->Body[MechHead].CriticalSpaces.resize(static_cast<size_t>(NumLocationCriticalSpaces[MechHead]));
    mech->Body[MechHead].CriticalSpaces[0].InventoryID = 0;
    MCWeaponHitChunk hit = EmptyWeaponHitChunk();
    hit.BuildCriticalHit(mech->NetRosterIndex, MechHead, 0);
    hit.Pack();
    std::vector<uint8_t> message = Message(MCMPMessageType::WeaponHitUpdate, {0, 0, 0, 0, 0, 0, 1});
    PutWord(message, hit.Data);
    const std::span<const uint8_t> whole(message);
    HandleAppWeaponHitUpdate(1, whole.first(whole.size() - 1));
    CHECK(mech->Made.empty());
    HandleAppWeaponHitUpdate(1, whole);
    CHECK((mech->Made == std::vector<std::string>{"shots", "hit"}));
}

/// <summary>
/// A player checks in only for itself: a check-in naming a check-in id the sender doesn't have is dropped (issue #25:
/// the original wrote any id 0-5, or past the table, into the server's check-in list).
/// </summary>
TEST_CASE("network: a check-in for another player is dropped")
{
    ClientGame client;
    MCMultiPlayer& game = *client.Game;
    game.IsServer = true;
    game.InMission = false;
    std::vector<uint8_t> checkIn = Message(MCMPMessageType::PlayerCheckIn, {0, 0, 0, 0, 0, 0, 1, 0});
    HandleAppPlayerCheckIn(5, checkIn);
    checkIn[8] = 0x7f;
    HandleAppPlayerCheckIn(5, checkIn);
    CHECK(std::ranges::all_of(game.PlayerCheckedIn, [](int32_t id) { return id == 0; }));
}

namespace
{
    /// <summary>A mover that keeps the orders it is given.</summary>
    class OrderedMover : public FakeMover
    {
    public:
        int32_t HandleTacticalOrder(MCTacticalOrder order, int32_t, int) override
        {
            Orders.push_back(order);
            return 0;
        }

        std::vector<MCTacticalOrder> Orders;
    };

    /// <summary>
    /// The last message's bytes where an order's message has its way point, off the map (50 km out each way) as a
    /// chat's letters can be.
    /// </summary>
    constexpr std::array<uint32_t, 2> Leftovers = {std::bit_cast<uint32_t>(50000.0f),
                                                   std::bit_cast<uint32_t>(50000.0f)};

    /// <summary>A player's order of <paramref name="code"/>, at its defaults.</summary>
    MCTacticalOrder PlayerOrder(MCTacticalOrderCode code)
    {
        MCTacticalOrder order;
        order.Reset(MCOrderOrigin::Player, code);
        return order;
    }

    /// <summary>
    /// A host in a running match on a small map: player 1, a guest, whose one unit keeps the orders it is given, and a
    /// mover for them to name.
    /// </summary>
    struct OrderedHost
    {
        static constexpr uint32_t GuestId = 5;
        static constexpr int32_t Guest = 1;
        static constexpr int32_t MapTiles = 8;

        OrderedHost()
        {
            MCGameContext& context = Host.Scope.Context();
            context.SetNet(std::make_unique<MCLoopbackTransport>());
            context.SetForces(std::make_unique<MCForces>(true));
            context.SetObjectSystem(std::make_unique<MCObjectSystem>(nullptr));
            Forces().MakeCommanders(MaxLinkupPlayers);
            Map.emplace(MapTiles);
            MCMultiPlayer& game = *Host.Game;
            REQUIRE_EQ(game.Start(), 0);
            game.IsServer = true;
            const auto guest = std::make_shared<MCFidpPlayer>(GuestId, DPNAME{"GUEST", "GUEST"}, 0);
            guest->PlayerNumber = Guest;
            game.SessionManager->Players.push_back(guest);
            game.AddToMoverRoster(Target);
            game.AddToMoverRoster(Mover);
            game.AddToPlayerMoverRoster(Guest, Mover);
        }

        /// <summary>
        /// The guest's message of a packed order (<paramref name="packed"/>), with <paramref name="wayPoint"/> beside it
        /// and <paramref name="flags"/> (MCMPPlayerOrderMessage::Flags).
        /// </summary>
        static void SendPacked(const std::array<uint32_t, 2>& packed, const std::array<uint32_t, 2>& wayPoint,
                               uint8_t flags = 0)
        {
            MCMPPlayerOrderMessage message{};
            message.Header = GuaranteedHeader(MCMPMessageType::PlayerOrder);
            message.CheckInId = Guest;
            message.Flags = flags;
            message.OrderParam1 = wayPoint[0];
            message.OrderParam2 = wayPoint[1];
            message.PackedOrder = packed;
            HandleAppPlayerOrder(GuestId, LinkupBytes(message));
        }

        /// <summary>The guest's message of <paramref name="order"/> for its unit.</summary>
        static void Send(MCTacticalOrder order, const std::array<uint32_t, 2>& wayPoint, uint8_t flags = 0)
        {
            order.SetGroupFlag(0, true);
            order.Pack();
            SendPacked({order.Data[0], order.Data[1]}, wayPoint, flags);
        }

        ClientGame Host;
        std::optional<MCTinyMap> Map;
        std::shared_ptr<FakeMover> Target = std::make_shared<FakeMover>();
        std::shared_ptr<OrderedMover> Mover = std::make_shared<OrderedMover>();
    };
}

/// <summary>
/// Port fix (Redux HD): who is ready stays as it is when a player checks in outside a battle's load, and no game says
/// the check-in's receipt (17). Red before: either one sent in the planning, by a changed game as the last not ready,
/// wiped the host's list, and the match never started. A check-in in the load still counts, and starts the battle.
/// </summary>
TEST_CASE("network: a check-in outside a battle's load, or its receipt, leaves who is ready alone")
{
    constexpr uint32_t GuestId = 5;
    ClientGame host;
    host.Scope.Context().SetNet(std::make_unique<MCLoopbackTransport>());
    MCMultiPlayer& game = *host.Game;
    REQUIRE_EQ(game.Start(), 0);
    game.IsServer = true;
    MCSessionManager& manager = *game.SessionManager;
    manager.ConnectTcp("127.0.0.1:29689");
    MCFidpSession hosted(MultiPlayerAppGuid);
    hosted.SetName("Ready or not");
    REQUIRE_EQ(manager.HostSession(hosted, "HOST"), 0);
    const auto guest = std::make_shared<MCFidpPlayer>(GuestId, DPNAME{"GUEST", "GUEST"}, 0);
    guest->PlayerNumber = 1;
    manager.Players.push_back(guest);
    const std::vector<uint8_t> checkIn = Message(MCMPMessageType::PlayerCheckIn, {0, 0, 0, 0, 0, 0, 1, 0, 0, 0});
    const std::vector<uint8_t> receipt = Message(MCMPMessageType::PlayerCheckInReceipt, {0, 0, 0, 0, 0, 0, 1, 0, 0, 0});
    game.InMission = false;
    game.InLogistics = true;
    game.PlayerCheckedIn[0] = static_cast<int32_t>(manager.MyPlayerID);
    const auto hostAlone = game.PlayerCheckedIn;

    Deliver(GuestId, receipt);
    CHECK(game.PlayerCheckedIn == hostAlone);
    Deliver(GuestId, checkIn);
    CHECK(game.PlayerCheckedIn == hostAlone);
    CHECK(!game.InMission);

    game.PrepareScenarioReceived = true;
    Deliver(GuestId, receipt);
    CHECK(game.PlayerCheckedIn == hostAlone);
    Deliver(GuestId, checkIn);
    CHECK(game.InMission);
}

/// <summary>
/// A guest's order reaches its units whatever its message holds where a move or jump order has its way point: the
/// original's guest, and ours before the fix, left the last message's bytes there for any other order, and the host
/// dropped the attack or stop whose bytes (a chat's letters) put it off the map. A move still has to stay on the map.
/// </summary>
TEST_CASE("network: the host takes a guest's attack and stop orders whatever the last message left in them")
{
    const OrderedHost host;
    const std::shared_ptr<FakeMover>& target = host.Target;
    const std::shared_ptr<OrderedMover>& mover = host.Mover;
    const auto send = [](const MCTacticalOrder& order, const std::array<uint32_t, 2>& wayPoint)
    { OrderedHost::Send(order, wayPoint); };

    MCTacticalOrder attack = PlayerOrder(MCTacticalOrderCode::AttackObject);
    attack.Target = target;
    send(attack, Leftovers);
    REQUIRE_EQ(mover->Orders.size(), size_t{1});
    CHECK(mover->Orders[0].Code == MCTacticalOrderCode::AttackObject);
    CHECK(LockObject(mover->Orders[0].Target) == target);

    send(PlayerOrder(MCTacticalOrderCode::Stop), Leftovers);
    REQUIRE_EQ(mover->Orders.size(), size_t{2});
    CHECK(mover->Orders[1].Code == MCTacticalOrderCode::Stop);

    // A guard order's point is the packed order's own.
    const MCVector3D post = host.Map->CellCentre(4, 7);
    MCTacticalOrder guard = PlayerOrder(MCTacticalOrderCode::Guard);
    guard.SetWayPoint(0, post);
    send(guard, Leftovers);
    REQUIRE_EQ(mover->Orders.size(), size_t{3});
    CHECK(std::abs(mover->Orders[2].GetWayPoint(0).X - post.X) < MCTinyMap::MetersPerTile);
    CHECK(std::abs(mover->Orders[2].GetWayPoint(0).Y - post.Y) < MCTinyMap::MetersPerTile);

    // A move's is the message's, and off the map the move is dropped.
    MCTacticalOrder move = PlayerOrder(MCTacticalOrderCode::MoveToPoint);
    move.SetWayPoint(0, post);
    send(move, {std::bit_cast<uint32_t>(post.X), std::bit_cast<uint32_t>(post.Y)});
    REQUIRE_EQ(mover->Orders.size(), size_t{4});
    CHECK_EQ(mover->Orders[3].GetWayPoint(0).X, post.X);
    CHECK_EQ(mover->Orders[3].GetWayPoint(0).Y, post.Y);
    send(move, Leftovers);
    CHECK_EQ(mover->Orders.size(), size_t{4});
}

/// <summary>
/// A queued order at an object that names none here (no kind of target, a unit past the roster, a part not on the map)
/// is dropped, for a unit and for a lance: the host packs a queued order again, and read its target's class through
/// nothing, which ended the battle. No game of ours sends one: a queued order goes to a point. A guard on such an object
/// is dropped queued or not: its unit would take it for a guard at the map's middle. What 0.9.3's guests do send is taken
/// as before: a queued move, a guard at a point, an order at a target, and one whose target the host has lost, which its
/// unit gets and sorts out.
/// </summary>
TEST_CASE("network: the host drops a guest's queued order at no target, a unit's or a lance's, and takes the rest")
{
    // MCMPPlayerOrderMessage::Flags: the queued order's bit and the first lance's.
    constexpr uint8_t Queued = 0x20;
    constexpr uint8_t FirstLance = 0x02;
    // The packed order's second word: its target from bit 9, whose low two bits are the kind (0 a mover's roster index,
    // 1 a terrain object's part, 3 none).
    constexpr int32_t TargetShift = 9;
    constexpr uint32_t MoveBits = (1u << TargetShift) - 1;
    constexpr uint32_t PastTheRoster = 200u << 2;
    constexpr uint32_t NoSuchPart = 1;
    constexpr uint32_t NoKind = 3;
    constexpr std::array<uint32_t, 2> NoWayPoint = {};
    const OrderedHost host;
    const std::shared_ptr<OrderedMover>& mover = host.Mover;
    CommanderById(OrderedHost::Guest)->GetGroup(0)->Add(mover);
    // A lance's order goes to its units' pilots, each taking an order's id.
    const auto pilotOrders = [&pilot = *mover->FakePilot] { return pilot.NextTacOrderId - 1; };

    for (const uint8_t flags : {uint8_t{0}, FirstLance, Queued, static_cast<uint8_t>(Queued | FirstLance)})
    {
        for (const MCTacticalOrderCode code :
             {MCTacticalOrderCode::Guard, MCTacticalOrderCode::MoveToObject, MCTacticalOrderCode::AttackObject,
              MCTacticalOrderCode::Capture, MCTacticalOrderCode::Refit, MCTacticalOrderCode::GetFixed})
        {
            if ((flags & Queued) == 0 && code != MCTacticalOrderCode::Guard)
            {
                continue;
            }

            for (const uint32_t target : {PastTheRoster, NoSuchPart, NoKind})
            {
                const MCTest::Scope scope(
                    std::format("flags {}, order {}, target bits {}", flags, std::to_underlying(code), target));
                MCTacticalOrder order = PlayerOrder(code);
                order.Target = host.Target;
                order.SetGroupFlag(0, (flags & FirstLance) == 0);
                order.Pack();
                OrderedHost::SendPacked({order.Data[0], (order.Data[1] & MoveBits) | target << TargetShift}, NoWayPoint,
                                        flags);
                CHECK(mover->Orders.empty());
                CHECK_EQ(pilotOrders(), 0);
                mover->Orders.clear();
                mover->FakePilot->NextTacOrderId = 1;
            }
        }
    }

    // What a guest's game sends: the waypoints it queues, and its orders at a target.
    const MCVector3D post = host.Map->CellCentre(4, 7);
    MCTacticalOrder move = PlayerOrder(MCTacticalOrderCode::MoveToPoint);
    move.SetWayPoint(0, post);
    OrderedHost::Send(move, {std::bit_cast<uint32_t>(post.X), std::bit_cast<uint32_t>(post.Y)}, Queued);
    REQUIRE_EQ(mover->Orders.size(), size_t{1});
    CHECK(mover->Orders[0].Code == MCTacticalOrderCode::MoveToPoint);
    MCTacticalOrder attack = PlayerOrder(MCTacticalOrderCode::AttackObject);
    attack.Target = host.Target;
    OrderedHost::Send(attack, NoWayPoint);
    REQUIRE_EQ(mover->Orders.size(), size_t{2});
    CHECK(LockObject(mover->Orders[1].Target) == host.Target);

    // A guard at a point, queued or not, a unit's and a lance's.
    MCTacticalOrder guard = PlayerOrder(MCTacticalOrderCode::Guard);
    guard.SetWayPoint(0, post);

    for (const uint8_t flags : {uint8_t{0}, Queued})
    {
        mover->Orders.clear();
        OrderedHost::Send(guard, NoWayPoint, flags);
        REQUIRE_EQ(mover->Orders.size(), size_t{1});
        CHECK(std::abs(mover->Orders[0].GetWayPoint(0).X - post.X) < MCTinyMap::MetersPerTile);
        CHECK(std::abs(mover->Orders[0].GetWayPoint(0).Y - post.Y) < MCTinyMap::MetersPerTile);
        const int32_t before = pilotOrders();
        guard.Pack();
        OrderedHost::SendPacked({guard.Data[0], guard.Data[1]}, NoWayPoint, static_cast<uint8_t>(flags | FirstLance));
        CHECK_EQ(pilotOrders(), before + 1);
    }

    // One at a target the host has lost since the guest gave it, not queued, reaches its unit. An order at none packs as
    // one.
    mover->Orders.clear();
    attack.SetGroupFlag(0, true);
    attack.Pack();
    host.Host.Game->MoverRoster[static_cast<size_t>(host.Target->NetRosterIndex)].reset();
    OrderedHost::SendPacked({attack.Data[0], attack.Data[1]}, NoWayPoint);
    attack.Target.reset();
    OrderedHost::Send(attack, NoWayPoint);
    REQUIRE_EQ(mover->Orders.size(), size_t{2});

    for (const MCTacticalOrder& order : mover->Orders)
    {
        CHECK(order.Code == MCTacticalOrderCode::AttackObject);
        CHECK(LockObject(order.Target) == nullptr);
    }
}

/// <summary>
/// What OB-068's fix relies on: a guest's order to all four lances says each of them, in the bits every release's host
/// has read, and the host gives it to each one's units. (The fix itself is the parser's, tested in InterfaceTests.cpp.)
/// </summary>
TEST_CASE("network: a guest's order to four lances reaches all four on the host")
{
    constexpr size_t Lances = 4;
    // MCMPPlayerOrderMessage::Flags: bits 1 to 4, a lance each.
    constexpr uint8_t AllFour = 0x1e;
    const MCTacticalOrder stop = PlayerOrder(MCTacticalOrderCode::Stop);

    {
        ClientGame guest;
        guest.Scope.Context().SetNet(std::make_unique<MCLoopbackTransport>());
        MCMultiPlayer& game = *guest.Game;
        REQUIRE_EQ(game.Start(), 0);
        std::vector<std::shared_ptr<MCMoverGroup>> lances;

        for (size_t i = 0; i < Lances; i++)
        {
            lances.push_back(std::make_shared<MCMoverGroup>(static_cast<int32_t>(i)));
        }

        const std::vector<std::weak_ptr<MCMoverGroup>> picked(lances.begin(), lances.end());
        MCTacticalOrder order = stop;
        game.SendPlayerOrder(order, false, {}, picked, false);
        CHECK_EQ(ReadLinkupMessage<MCMPPlayerOrderMessage>(game.Built(sizeof(MCMPPlayerOrderMessage))).Flags, AllFour);
    }

    const OrderedHost host;
    std::vector<std::shared_ptr<FakeMover>> movers;

    for (size_t i = 0; i < Lances; i++)
    {
        movers.push_back(std::make_shared<FakeMover>());
        CommanderById(OrderedHost::Guest)->GetGroup(static_cast<int32_t>(i))->Add(movers.back());
    }

    MCTacticalOrder order = stop;
    order.Pack();
    OrderedHost::SendPacked({order.Data[0], order.Data[1]}, {}, AllFour);

    // A lance's order goes to its units' pilots, each taking an order's id.
    for (size_t i = 0; i < Lances; i++)
    {
        const MCTest::Scope scope(std::format("lance {}", i + 1));
        CHECK_EQ(movers[i]->FakePilot->NextTacOrderId, 2);
    }
}

/// <summary>
/// What OB-317's fix relies on in a match: a guest's jump for a lance that has lost a unit goes, on the host, to those
/// left of it alone. (The guest's own check of its reach, and whom a queued jump is sent for, unit by unit, are the
/// interface's, tested in InterfaceTests.cpp; the host's check, as each jump starts, is MCMover::RefuseJumpOutOfReach.)
/// </summary>
TEST_CASE("network: a guest's jump for a lance that lost a unit goes to those left of it on the host")
{
    // MCMPPlayerOrderMessage::Flags: the first lance's bit.
    constexpr uint8_t FirstLance = 0x02;
    constexpr int8_t Wrecked = 2;
    const OrderedHost host;
    const std::array lance = {std::make_shared<FakeMover>(), std::make_shared<FakeMover>(),
                              std::make_shared<FakeMover>()};

    for (const std::shared_ptr<FakeMover>& unit : lance)
    {
        CommanderById(OrderedHost::Guest)->GetGroup(0)->Add(unit);
    }

    lance[1]->Status = Wrecked;
    const MCVector3D post = host.Map->CellCentre(4, 7);
    MCTacticalOrder jump = PlayerOrder(MCTacticalOrderCode::JumpToPoint);
    jump.SetWayPoint(0, post);
    jump.Pack();
    OrderedHost::SendPacked({jump.Data[0], jump.Data[1]},
                            {std::bit_cast<uint32_t>(post.X), std::bit_cast<uint32_t>(post.Y)}, FirstLance);
    // Each unit given it takes an order's id.
    CHECK_EQ(lance[0]->FakePilot->NextTacOrderId, 2);
    CHECK_EQ(lance[1]->FakePilot->NextTacOrderId, 1);
    CHECK_EQ(lance[2]->FakePilot->NextTacOrderId, 2);
}

/// <summary>
/// Port-only (Redux HD): a guest's move orders are timed for its match's report (network/MCOrderTimes.h): from the click
/// to the host's first update with one of its units on the order, and to the first step of a unit that stood at the
/// click. Not timed: a second click before the first's answer, an order the host's updates never showed, a unit whose
/// numbers aren't the host's (taken over from a player who left), a step before the answer (an earlier order's), and one
/// that never comes.
/// </summary>
TEST_CASE("network: a guest's move orders are timed to the host's answer and to their units' first step")
{
    constexpr uint64_t NanosecondsPerMs = 1'000'000;
    constexpr double PlayedMilliseconds = 130'000.0;

    /// <summary>A unit whose place the test moves.</summary>
    class PlacedMover : public FakeMover
    {
    public:
        MCVector3D GetPosition() override { return At; }
        MCVector3D At{100.0f, 100.0f, 0.0f};
    };

    ClientGame client;
    MCManualClock& clock = client.Scope.Context().SetClock(std::make_unique<MCManualClock>());
    MCReportsTest::MCFakeReports reports;
    MCReportsTest::StartReporting(reports);
    MCMultiPlayer& game = *client.Game;
    const auto first = std::make_shared<PlacedMover>();
    const auto second = std::make_shared<PlacedMover>();
    game.AddToMoverRoster(first);
    game.AddToMoverRoster(second);
    const auto wait = [&clock](uint64_t milliseconds) { clock.Advance(milliseconds * NanosecondsPerMs); };
    const auto click = [&game](std::initializer_list<MCOrderTimes::MCOrdered> units)
    { game.OrderTimes.Given(std::vector(units)); };

    // The host's next update, with each unit on an order (0: none).
    const auto update = [&game](uint8_t firstOrder, uint8_t secondOrder)
    {
        std::vector<uint8_t> message =
            Message(MCMPMessageType::MoverUpdate, {static_cast<uint8_t>(game.MoverUpdateSequence), 0});
        constexpr int32_t chunks = 4;

        for (int32_t i = 0; i < chunks; i++)
        {
            PutWord(message, 0);
        }

        message.push_back(firstOrder);
        message.push_back(secondOrder);
        HandleAppMoverUpdate(1, message);
    };

    MCTelemetry::PlayLoading("mc2mp_01", true);
    MCTelemetry::PlayStarted(2, false);
    MCTelemetry::MatchBegan(false, MCTelemetry::MCMatchRoute::Unknown);

    // The first order, to a unit standing: answered after 400 ms (an update on no order says nothing), its first step at
    // 650.
    click({{first, 1}});
    wait(200);
    game.OrderTimes.Look();
    update(0, 0);
    wait(200);
    update(1, 0);
    wait(250);
    first->At.X += 0.1f;
    game.OrderTimes.Look();

    // The next, given on the move: answered after 500 ms, its steps saying nothing. The click after it, before its
    // answer, isn't timed, nor is that one's answer taken for another's.
    wait(1000);
    first->Velocity.X = 10.0f;
    click({{first, 2}});
    wait(300);
    first->At.X += 5.0f;
    game.OrderTimes.Look();
    click({{first, 3}});
    wait(200);
    update(2, 0);
    first->At.X += 5.0f;
    game.OrderTimes.Look();
    wait(300);
    update(3, 0);

    // One the updates never show (done, or refused, between two of them): the order after it isn't its answer.
    wait(1000);
    first->Velocity.X = 0.0f;
    click({{first, 4}});
    wait(5000);
    click({{first, 5}});
    wait(600);
    update(5, 0);
    first->At.X += 1.0f;
    game.OrderTimes.Look();

    // One to both: answered as the first of them is on it, after 300 ms. The second steps first, for an order before
    // it; then the first's own step, at 700.
    wait(1000);
    click({{first, 6}, {second, 1}});
    wait(100);
    second->At.Y += 1.0f;
    game.OrderTimes.Look();
    wait(200);
    update(6, 0);
    wait(100);
    update(6, 1);
    second->At.Y += 1.0f;
    game.OrderTimes.Look();
    wait(300);
    first->At.X += 1.0f;
    game.OrderTimes.Look();

    // A unit taken over from a player who left: the host has it on their fortieth order, this game counts from its own
    // first.
    wait(1000);
    second->FakePilot->LastTacOrderId = 40;
    click({{second, 2}});
    wait(100);
    update(6, 41);
    second->At.Y += 1.0f;
    game.OrderTimes.Look();

    // A unit already where it was sent: answered after 200 ms, and given up on after half a minute.
    wait(1000);
    click({{first, 7}});
    wait(200);
    update(7, 41);
    wait(31'000);
    game.OrderTimes.Look();
    first->At.X += 1.0f;
    game.OrderTimes.Look();

    // The numbers go round from 255 to 1.
    first->FakePilot->LastTacOrderId = 0xff;
    click({{first, 1}});
    wait(350);
    update(1, 41);
    MCTelemetry::Frame(PlayedMilliseconds);
    MCTelemetry::PlayEnded();
    REQUIRE_EQ(reports.Log->Requests.size(), size_t{1});
    CHECK(reports.Log->Requests[0].second.contains(
        R"("network":{"orderAnswers":{"count":5,"p50":350,"p95":500},"orderMoves":{"count":2,"p50":650,"p95":700}})"));
}

/// <summary>
/// Port-only (Redux HD): a battle's start said again to a player already in it (its new host answers another's late
/// check-in: MCMultiPlayer::BattleJustStarted) leaves the match's report as it was: an order on its way still has its time.
/// The next match's begins its own. Red before: the report began again, the order forgotten.
/// </summary>
TEST_CASE("network: a battle's start said again to a player already in it leaves the match's report as it was")
{
    constexpr uint64_t NanosecondsPerMs = 1'000'000;
    constexpr double PlayedMilliseconds = 130'000.0;

    ClientGame client;
    MCManualClock& clock = client.Scope.Context().SetClock(std::make_unique<MCManualClock>());
    MCReportsTest::MCFakeReports reports;
    MCReportsTest::StartReporting(reports);
    MCMultiPlayer& game = *client.Game;
    const auto unit = std::make_shared<FakeMover>();
    MCMPStartScenarioMessage start{};
    start.Header = GuaranteedHeader(MCMPMessageType::StartScenario);

    // A match from its start, an order's answer 300 ms after its click, the start said again meanwhile or not.
    const auto play = [&](bool saidAgain)
    {
        game.InMission = false;
        unit->FakePilot->LastTacOrderId = 0;
        MCTelemetry::PlayLoading("mc2mp_01", true);
        MCTelemetry::PlayStarted(2, false);
        HandleAppStartScenario(1, LinkupBytes(start));
        CHECK(game.InMission);
        game.OrderTimes.Given(std::vector<MCOrderTimes::MCOrdered>{{unit, 1}});
        clock.Advance(300 * NanosecondsPerMs);

        if (saidAgain)
        {
            HandleAppStartScenario(1, LinkupBytes(start));
        }

        game.OrderTimes.Answered(*unit, 1);
        MCTelemetry::Frame(PlayedMilliseconds);
        MCTelemetry::PlayEnded();
    };

    play(true);
    play(false);
    REQUIRE_EQ(reports.Log->Requests.size(), size_t{2});

    for (const auto& [address, report] : reports.Log->Requests)
    {
        CHECK(report.contains(R"("orderAnswers":{"count":1,"p50":300,"p95":300})"));
    }
}

/// <summary>
/// Port-only (Redux HD): a battle's start said again to a player already in it (above) takes nothing back that another
/// has done since: BOB, soon out of a short match, is on its results, his choice made and his room open again. The next
/// match's start ends both. Red before: his REMATCH was forgotten and his room taken for closed.
/// </summary>
TEST_CASE("network: a battle's start said again to a player already in it takes back nobody's choice after the match")
{
    constexpr uint32_t BobId = 2;
    constexpr uint32_t AnnId = 3;
    ClientGame client;
    MCMultiPlayer& game = *client.Game;
    REQUIRE_EQ(game.Start(), 0);
    const auto bob = std::make_shared<MCFidpPlayer>(BobId, DPNAME{"BOB", "BOB"}, 0);
    game.SessionManager->Players = {bob, std::make_shared<MCFidpPlayer>(AnnId, DPNAME{"ANN", "ANN"}, 0)};
    game.SessionManager->MyPlayerID = AnnId;
    MCMPStartScenarioMessage start{};
    start.Header = GuaranteedHeader(MCMPMessageType::StartScenario);
    MCRematch::MatchStarts({{.Name = "BOB", .Chooses = true, .HeardFrom = BobId},
                            {.Name = "ANN", .Me = true, .Chooses = true, .HeardFrom = AnnId}});
    bob->SeatsInPlace = true;
    game.InMission = false;
    HandleAppStartScenario(BobId, LinkupBytes(start));
    CHECK(bob->RoomClosed);
    CHECK(!bob->SeatsInPlace);

    MCRematch::Heard(BobId, std::to_underlying(MCRematch::MCChoice::Rematch));
    bob->SeatsInPlace = true;
    bob->RoomClosed = false;
    HandleAppStartScenario(AnnId, LinkupBytes(start));
    CHECK(!bob->RoomClosed);
    CHECK(bob->SeatsInPlace);
    CHECK(MCRematch::Players()[0].Choice == MCRematch::MCChoice::Rematch);

    game.InMission = false;
    HandleAppStartScenario(BobId, LinkupBytes(start));
    CHECK(bob->RoomClosed);
    CHECK(!bob->SeatsInPlace);
    CHECK(MCRematch::Players()[0].Choice == MCRematch::MCChoice::None);
    MCRematch::Forget();
}

/// <summary>
/// A guest's order to no point says zeros for its way point, not the last message's bytes (a chat's letters): the hosts
/// of earlier releases check it for every order.
/// </summary>
TEST_CASE("network: a guest's attack and stop orders say no way point after a chat")
{
    ClientGame guest;
    guest.Scope.Context().SetNet(std::make_unique<MCLoopbackTransport>());
    MCMultiPlayer& game = *guest.Game;
    REQUIRE_EQ(game.Start(), 0);
    const auto target = std::make_shared<FakeMover>();
    game.AddToMoverRoster(target);

    const auto sent = [&](MCTacticalOrder order)
    {
        game.SendChat(0, "hello there");
        game.SendPlayerOrder(order, false, {}, {}, false);
        return ReadLinkupMessage<MCMPPlayerOrderMessage>(game.Built(sizeof(MCMPPlayerOrderMessage)));
    };

    MCTacticalOrder attack = PlayerOrder(MCTacticalOrderCode::AttackObject);
    attack.Target = target;

    for (const MCTacticalOrder& order : {attack, PlayerOrder(MCTacticalOrderCode::Stop)})
    {
        const MCMPPlayerOrderMessage message = sent(order);
        CHECK_EQ(message.OrderParam1, 0u);
        CHECK_EQ(message.OrderParam2, 0u);
    }

    constexpr float X = 100.0f;
    constexpr float Y = -200.0f;
    MCTacticalOrder move = PlayerOrder(MCTacticalOrderCode::MoveToPoint);
    move.SetWayPoint(0, MCVector3D(X, Y, 0.0f));
    const MCMPPlayerOrderMessage message = sent(move);
    CHECK_EQ(std::bit_cast<float>(message.OrderParam1), X);
    CHECK_EQ(std::bit_cast<float>(message.OrderParam2), Y);
}

/// <summary>
/// The match plays by the server's rules beyond the original (NoArtillery and the like) that every player's build
/// plays by: a player's rules message is kept by its id; the match's is taken only from the server or host, keeping
/// the rules this build plays by, and a short one is dropped. Port-only (7 Dec): in a match mechs never brake, whatever
/// the rules (an earlier server's MechBraking left out) and GMechBraking. This build's game says
/// braking's old rules too (MCMatchRule::Said, so that an older host that chose BRAKING lets it in), and keeps only
/// what it plays of what it reads. The rules agreed: those wanted that every player said it plays by, none with a
/// player that said none (a build without them).
/// </summary>
TEST_CASE("network: a match plays by the server's rules that every player's build plays by")
{
    ClientGame client;
    MCMultiPlayer& game = *client.Game;
    game.ServerID = 7;
    game.HostID = 8;
    GMechBraking = 1;
    const auto rulesMessage = [](MCMPMessageType type, uint32_t rules)
    {
        std::vector<uint8_t> message = Message(type, {0, 0, 0, 0, 0, 0});
        PutWord(message, rules);
        return message;
    };

    Deliver(9, rulesMessage(MCMPMessageType::PlayerRules, MCMatchRule::NoArtillery));
    CHECK_EQ(game.PlayerRules.at(9), MCMatchRule::NoArtillery);
    CHECK(!MCMechBrakingInForce());

    // What this build's game says, its join card and rules message alike: braking's old rules with what it plays, which
    // an older host's door asks of a joiner when its host chose BRAKING. A room of this build's games never agrees them.
    constexpr uint32_t braking = MCMatchRule::MechBraking | MCMatchRule::BrakingV2;
    CHECK_EQ(MCMatchRule::Said & ~MCMatchRule::Supported, braking);
    CHECK(MCJoinCardRules(MCOwnJoinCard()) == std::optional(MCMatchRule::Said));
    Deliver(9, rulesMessage(MCMPMessageType::PlayerRules, MCMatchRule::Said));
    CHECK_EQ(game.PlayerRules.at(9), MCMatchRule::Said);
    const std::array<uint32_t, 1> nine = {9};
    CHECK_EQ(MCAgreedRules(braking, nine, game.PlayerRules), 0u);

    const std::vector<uint8_t> every = rulesMessage(MCMPMessageType::MatchRules, 0xffffffff);
    Deliver(9, every);
    CHECK_EQ(game.MatchRules, 0u);
    Deliver(7, every);
    CHECK_EQ(game.MatchRules, MCMatchRule::Supported);
    CHECK(!MCMechBrakingInForce());

    // An earlier server's braking, at either version: left out.
    Deliver(7, rulesMessage(MCMPMessageType::MatchRules,
                            MCMatchRule::MechBraking | MCMatchRule::BrakingV2 | MCMatchRule::NoArtillery));
    CHECK_EQ(game.MatchRules, MCMatchRule::NoArtillery);
    CHECK(!MCMechBrakingInForce());
    Deliver(7, every);

    std::vector<uint8_t> none = rulesMessage(MCMPMessageType::MatchRules, 0);
    none.pop_back();
    Deliver(8, none);
    CHECK_EQ(game.MatchRules, MCMatchRule::Supported);
    Deliver(8, rulesMessage(MCMPMessageType::MatchRules, 0));
    CHECK_EQ(game.MatchRules, 0u);

    const std::map<uint32_t, uint32_t> said = {{1, MCMatchRule::NoArtillery}, {2, MCMatchRule::NoArtillery}};
    const std::array<uint32_t, 2> both = {1, 2};
    const std::array<uint32_t, 3> withOld = {1, 2, 3};
    CHECK_EQ(MCAgreedRules(MCMatchRule::NoArtillery, both, said), MCMatchRule::NoArtillery);
    CHECK_EQ(MCAgreedRules(0, both, said), 0u);
    CHECK_EQ(MCAgreedRules(MCMatchRule::NoArtillery, withOld, said), 0u);
    GMechBraking = 0;
}

/// <summary>
/// Port: the log names a player's rules as MCMatchRule does, a whole group by its name and a group in part by its bits,
/// with what no name covers in hex.
/// </summary>
TEST_CASE("network: the log names a player's rules, a whole group by its name")
{
    CHECK_EQ(MCRulesText(0), std::string("none"));
    CHECK_EQ(MCRulesText(MCMatchRule::MechBraking | MCMatchRule::DataHash), std::string("MechBraking DataHash"));
    CHECK_EQ(MCRulesText(MCMatchRule::WeaponBans), std::string("WeaponBans"));
    CHECK_EQ(MCRulesText(MCMatchRule::NoLrms | MCMatchRule::NoPpcs), std::string("NoLrms NoPpcs"));
    CHECK_EQ(MCRulesText(MCMatchRule::MatchWeather | MCMatchRule::BetterPathfinding),
             std::string("MatchWeather BetterPathfinding"));
    CHECK_EQ(MCRulesText(MCMatchRule::Supported),
             std::string("WeatherRules TimeOfDayRules NoArtillery NoSensors NoMines NoProbes PilotRanks WeaponBans "
                         "DataHashV2 DataHashV3 RejoinsHost NightLights MechHandover Rematch BetterPathfinding"));
    CHECK_EQ(MCRulesText(MCMatchRule::BrakingV2), std::string("BrakingV2"));
}

/// <summary>
/// Port: what a match plays of its host's match options (the session screen's MATCH OPTIONS) is taken only from the
/// host or the server, kept as far as this build knows it (a weather or time of day it doesn't is the mission's own;
/// rules it doesn't play by are left out, an earlier host's braking among them), and a short message is dropped. The
/// rules the server wants are the host's, never braking (7 Dec), whatever it chose or GMechBraking says.
/// </summary>
TEST_CASE("network: a guest keeps what the match plays of the host's options as far as its build knows them")
{
    ClientGame client;
    MCMultiPlayer& game = *client.Game;
    game.ServerID = 7;
    game.HostID = 8;
    const auto optionsMessage = [](int8_t weather, int8_t time, uint32_t rules)
    {
        std::vector<uint8_t> message = Message(MCMPMessageType::MatchOptions, {0, 0, 0, 0, 0, 0});
        message.push_back(static_cast<uint8_t>(weather));
        message.push_back(static_cast<uint8_t>(time));
        PutWord(message, rules);
        return message;
    };

    const std::vector<uint8_t> snowyNight =
        optionsMessage(static_cast<int8_t>(MCWeatherKind::Snow), static_cast<int8_t>(MCTimeOfDay::Night),
                       MCMatchRule::MechBraking | MCMatchRule::NoArtillery);
    Deliver(9, snowyNight);
    CHECK(game.Played == MCMatchOptions{});

    Deliver(8, snowyNight);
    CHECK(game.Played.Weather == MCWeatherKind::Snow);
    CHECK(game.Played.TimeOfDay == MCTimeOfDay::Night);
    CHECK(game.Played.Rules == MCMatchRule::NoArtillery);
    CHECK(game.MatchOptions == MCMatchOptions{});

    std::vector<uint8_t> shortMessage = optionsMessage(static_cast<int8_t>(MCWeatherKind::Rain), 0, 0);
    shortMessage.pop_back();
    Deliver(7, shortMessage);
    CHECK(game.Played.Weather == MCWeatherKind::Snow);

    // A later build's weather and time of day, and every rule.
    constexpr int8_t Unknown = 99;
    Deliver(7, optionsMessage(Unknown, Unknown, 0xffffffff));
    CHECK(!game.Played.Weather.has_value());
    CHECK(!game.Played.TimeOfDay.has_value());
    CHECK(game.Played.Rules == MCMatchRule::Supported);

    Deliver(8, optionsMessage(MCMPMatchOptionsMessage::MissionOwn, MCMPMatchOptionsMessage::MissionOwn, 0));
    CHECK(!game.Played.Weather.has_value());
    CHECK(!game.Played.TimeOfDay.has_value());
    CHECK(game.Played.Rules == 0u);

    // The host's choice, never braking (an earlier launcher's), nor GMechBraking.
    game.MatchOptions.Rules = MCMatchRule::MechBraking | MCMatchRule::BrakingV2 | MCMatchRule::NoMines;
    CHECK_EQ(game.WantedRules(), MCMatchRule::NoMines);
    game.MatchOptions.Rules.reset();
    GMechBraking = 1;
    CHECK_EQ(game.WantedRules(), 0u);
    GMechBraking = 0;
    CHECK_EQ(game.WantedRules(), 0u);

    // BETTER PATHFINDING alone starts at its PREFS setting, until the host chooses.
    GBetterPathfinding = 1;
    CHECK_EQ(game.WantedRules(), MCMatchRule::BetterPathfinding);
    game.MatchOptions.Rules = MCMatchRule::NoMines;
    CHECK_EQ(game.WantedRules(), MCMatchRule::NoMines);
    GBetterPathfinding = 0;
}

/// <summary>
/// Port: a match plays its host's weather, time of day and rules only as far as every player's build plays them, as its
/// rules message said: the host's time of day brings its version's rules with it (its sight's, and at night the lights'
/// where every build has them), and needs its sight from every build; the weather's play comes with every build
/// playing it (for the mission's own weather too), and the host's weather needs its look and its play from every
/// build. A build of the time of day's sight (3 Nov) keeps the mission's own weather,
/// one of the first match options (the looks alone) the mission's own time of day too, one of the braking's round
/// (braking alone) both, one that said none (the original's) every option. The players without a rule are those whose
/// message left it out or who sent none; braking's, every player since 7 Dec (this build plays it with no one).
/// </summary>
TEST_CASE("network: a match plays the host's options as far as every player's build plays them")
{
    constexpr uint32_t braking = MCMatchRule::MechBraking;
    constexpr uint32_t timeRules = MCMatchRule::TimeOfDayRules;
    constexpr uint32_t weatherPlay = MCMatchRule::WeatherPlay;
    constexpr uint32_t nightLights = MCMatchRule::NightLights;
    constexpr uint32_t firstOptions = braking | MCMatchRule::MatchWeather | MCMatchRule::MatchTimeOfDay;
    constexpr uint32_t sightOptions = braking | MCMatchRule::MatchWeather | timeRules;
    const MCMatchOptions chosen{.Weather = MCWeatherKind::Snow, .TimeOfDay = MCTimeOfDay::Night, .Rules = braking};
    // An earlier build's braking: never played by a room of this build's games (7 Dec).
    CHECK((MCPlayedOptions(chosen, braking, MCMatchRule::Supported) ==
           MCMatchOptions{.Weather = MCWeatherKind::Snow,
                          .TimeOfDay = MCTimeOfDay::Night,
                          .Rules = timeRules | weatherPlay | nightLights}));
    CHECK((MCPlayedOptions(chosen, 0, MCMatchRule::Supported) ==
           MCMatchOptions{.Weather = MCWeatherKind::Snow,
                          .TimeOfDay = MCTimeOfDay::Night,
                          .Rules = timeRules | weatherPlay | nightLights}));
    CHECK((MCPlayedOptions(MCMatchOptions{}, braking | timeRules, MCMatchRule::Supported) ==
           MCMatchOptions{.Rules = weatherPlay | nightLights}));
    // The host's night plays at the latest version every player's build plays: 2 (the night's lights with it) with
    // every build at it, 1 (the look and the sight, release 1's) with one that isn't.
    CHECK((MCPlayedOptions(chosen, braking, sightOptions | nightLights) ==
           MCMatchOptions{.TimeOfDay = MCTimeOfDay::Night, .Rules = braking | timeRules | nightLights}));
    CHECK((MCPlayedOptions(chosen, braking, sightOptions) ==
           MCMatchOptions{.TimeOfDay = MCTimeOfDay::Night, .Rules = braking | timeRules}));
    CHECK(MCPlayedOptions(chosen, braking, firstOptions) == MCMatchOptions{.Rules = braking});
    CHECK(MCPlayedOptions(chosen, braking, braking) == MCMatchOptions{.Rules = braking});
    CHECK(MCPlayedOptions(chosen, braking, MCMatchRule::MatchWeather) == MCMatchOptions{.Rules = 0u});
    constexpr uint32_t bans =
        MCMatchRule::NoArtillery | MCMatchRule::NoProbes | MCMatchRule::NoSensors | MCMatchRule::NoMines;
    CHECK(MCPlayedOptions(MCMatchOptions{}, bans, MCMatchRule::Supported) ==
          MCMatchOptions{.Rules = bans | weatherPlay | nightLights});
    CHECK(MCPlayedOptions(MCMatchOptions{}, bans, sightOptions | weatherPlay | MCMatchRule::NoMines) ==
          MCMatchOptions{.Rules = MCMatchRule::NoMines | weatherPlay});
    // A build of the match's first rules (3 Nov, build 524) plays neither MOST SKILLED PILOT nor the weapon bans.
    constexpr uint32_t pilotsAndWeapons = MCMatchRule::NoElitePilots | MCMatchRule::NoLrms | MCMatchRule::NoLongToms;
    constexpr uint32_t firstRules = MCMatchRule::Supported & ~(MCMatchRule::PilotRanks | MCMatchRule::WeaponBans);
    CHECK(MCPlayedOptions(MCMatchOptions{}, bans | pilotsAndWeapons, MCMatchRule::Supported) ==
          MCMatchOptions{.Rules = bans | pilotsAndWeapons | weatherPlay | nightLights});
    CHECK(MCPlayedOptions(MCMatchOptions{}, bans | pilotsAndWeapons, firstRules) ==
          MCMatchOptions{.Rules = bans | weatherPlay | nightLights});
    CHECK(MCPlayedOptions(chosen, braking, 0) == MCMatchOptions{.Rules = 0u});

    const std::map<uint32_t, uint32_t> said = {
        {1, MCMatchRule::Supported}, {2, braking}, {4, firstOptions}, {5, sightOptions}};
    const std::array<uint32_t, 5> players = {1, 2, 3, 4, 5};
    CHECK((MCPlayersWithout(MCMatchRule::MatchWeather, players, said) == std::vector<uint32_t>{2, 3}));
    CHECK((MCPlayersWithout(MCMatchRule::WeatherRules, players, said) == std::vector<uint32_t>{2, 3, 4, 5}));
    CHECK((MCPlayersWithout(timeRules, players, said) == std::vector<uint32_t>{2, 3, 4}));
    CHECK((MCPlayersWithout(braking, players, said) == std::vector<uint32_t>{1, 2, 3, 4, 5}));
    CHECK((MCPlayersWithout(braking, std::span(players).first(2), said) == std::vector<uint32_t>{1, 2}));
}

/// <summary>
/// Port: the door's check (the personal build). A joiner is refused only for a value the host chose (a weather, a time
/// of day, a rule turned on that a room without choices plays without) that every game in the room plays at some
/// version, when the joiner's game can't play it at the latest of those (the room's): never over a held option, a rule
/// turned back off or braking (no row since 7 Dec, never wanted). A game that keeps an earlier version's play joins a room at
/// that version. An older build's join says nothing, so it counts as having no options: release 1's and upstream's
/// are refused for whatever the host chose. The join card carries a build's rules (a later card may say more after
/// them).
/// </summary>
TEST_CASE("network: a joiner is refused at the door only for a value the host chose that the room plays")
{
    using enum MCMatchOption;
    using Refusing = std::vector<MCMatchOption>;
    constexpr uint32_t supported = MCMatchRule::Supported;
    const uint32_t older = MCJoinCardRules({}).value_or(0);
    constexpr uint32_t timeBehind = supported & ~MCMatchRule::NightLights;
    constexpr uint32_t noArtillery = supported & ~MCMatchRule::NoArtillery;
    constexpr uint32_t releaseOne = 0x18001ffu;
    constexpr uint32_t bans =
        MCMatchRule::NoArtillery | MCMatchRule::NoProbes | MCMatchRule::NoSensors | MCMatchRule::NoMines;
    const MCMatchOptions none{};
    const MCMatchOptions snow{.Weather = MCWeatherKind::Snow};
    const MCMatchOptions night{.TimeOfDay = MCTimeOfDay::Night};
    const MCMatchOptions dusk{.TimeOfDay = MCTimeOfDay::Dusk};
    const MCMatchOptions snowNight{.Weather = MCWeatherKind::Snow, .TimeOfDay = MCTimeOfDay::Night};
    const MCMatchOptions artilleryOff{.Rules = MCMatchRule::NoArtillery};
    const MCMatchOptions everyBan{.Rules = bans};
    const MCMatchOptions brakingOn{.Rules = MCMatchRule::MechBraking};
    const auto refusing = [](const MCMatchOptions& chosen, uint32_t room, uint32_t joiner)
    { return MCOptionsRefusing(chosen, room, joiner); };

    // The host has chosen nothing: everyone joins.
    for (const uint32_t joiner : {older, releaseOne, timeBehind, noArtillery, supported})
    {
        CHECK(refusing(none, supported, joiner).empty());
    }

    // A room of this build's games plays every choice at its latest version: night at 2, which release 1's game can't
    // play; dusk is the same at every version.
    CHECK((refusing(snow, supported, older) == Refusing{Weather}));
    CHECK(refusing(snow, supported, releaseOne).empty());
    CHECK(refusing(snow, supported, timeBehind).empty());
    CHECK((refusing(night, supported, older) == Refusing{TimeOfDay}));
    CHECK((refusing(night, supported, releaseOne) == Refusing{TimeOfDay}));
    CHECK((refusing(night, supported, timeBehind) == Refusing{TimeOfDay}));
    CHECK(refusing(night, supported, noArtillery).empty());
    CHECK(refusing(dusk, supported, releaseOne).empty());
    CHECK(refusing(dusk, supported, timeBehind).empty());
    CHECK((refusing(dusk, supported, older) == Refusing{TimeOfDay}));
    CHECK((refusing(snowNight, supported, older) == Refusing{Weather, TimeOfDay}));
    CHECK((refusing(artilleryOff, supported, noArtillery) == Refusing{Artillery}));
    CHECK(refusing(artilleryOff, supported, timeBehind).empty());
    CHECK((refusing(everyBan, supported, older) == Refusing{Artillery, Probes, Sensors, Mines}));
    CHECK(refusing(snowNight, supported, supported).empty());
    CHECK(refusing(everyBan, supported, supported).empty());

    // Braking ON chosen (an earlier launcher's -matchbraking): never wanted, so no one is refused for it.
    CHECK(refusing(brakingOn, supported, older).empty());
    CHECK(refusing(brakingOn, supported, supported).empty());

    // MOST SKILLED PILOT and the weapon bans, which releases 1 and 2 lack: a pilot cap or a banned family keeps their
    // games out; a room holding one of their games doesn't play either, so refuses no one for them.
    const MCMatchOptions veteran{.Rules = MCPilotRankRules(MCPilotRank::Veteran)};
    const MCMatchOptions noLrms{.Rules = MCMatchRule::NoLrms};
    CHECK((refusing(veteran, supported, releaseOne) == Refusing{MostSkilledPilot}));
    CHECK((refusing(noLrms, supported, releaseOne) == Refusing{Weapons}));
    CHECK(refusing(veteran, supported, supported).empty());
    CHECK(refusing(noLrms, supported, supported).empty());
    CHECK(refusing(veteran, releaseOne, supported).empty());
    CHECK(refusing(noLrms, releaseOne, releaseOne).empty());

    // BETTER PATHFINDING keeps nobody out: the match plays without it while a game in the room lacks it.
    const MCMatchOptions pathfinding{.Rules = MCMatchRule::BetterPathfinding};
    constexpr uint32_t noPathfinding = supported & ~MCMatchRule::BetterPathfinding;
    CHECK(refusing(pathfinding, supported, noPathfinding).empty());
    CHECK((MCPlayedOptions(pathfinding, MCMatchRule::BetterPathfinding, noPathfinding).Rules.value_or(0) &
           MCMatchRule::BetterPathfinding) == 0u);
    CHECK((MCPlayedOptions(pathfinding, MCMatchRule::BetterPathfinding, supported).Rules.value_or(0) &
           MCMatchRule::BetterPathfinding) != 0u);

    // With release 1's game in the room, the host's night plays at version 1: this build's game, which keeps version
    // 1's play, joins; a game that has no time of day doesn't. A choice the room doesn't play (held for a game in it:
    // an older build's, that has none) refuses no one.
    CHECK(refusing(night, releaseOne, supported).empty());
    CHECK(refusing(night, releaseOne, timeBehind).empty());
    CHECK((refusing(night, releaseOne, older) == Refusing{TimeOfDay}));
    CHECK(refusing(snowNight, older, supported).empty());
    CHECK(refusing(snowNight, older, older).empty());
    CHECK(refusing(artilleryOff, noArtillery, older).empty());
    const MCOptionCapability& time = MCCapabilityOf(TimeOfDay);
    const int32_t nightValue = static_cast<int32_t>(MCTimeOfDay::Night);
    CHECK(MCRoomVersion(time, nightValue, supported)->Version == 2);
    CHECK(MCRoomVersion(time, nightValue, releaseOne)->Version == 1);
    CHECK(!MCRoomVersion(time, nightValue, MCMatchRule::MechBraking).has_value());
    CHECK(MCRoomVersion(time, static_cast<int32_t>(MCTimeOfDay::Dusk), supported)->Version == 1);

    // A later build's map: night at version 3 (a bit of its own), its build keeping version 2's play (saying its rules
    // too) or not. With version 2's games in the room, a kept version 2 plays: a version 3 joiner that keeps it joins,
    // one that doesn't is refused; a dropped one leaves the room no night (the host's click skips NIGHT, while DAY and
    // DUSK play), so no one is refused for it. A room of version 3's games plays night at 3, refusing version 2's.
    // The rules word is full since DataHashV3: the bit of the hash at version 1, which no build says any longer, stands
    // in for the later build's.
    constexpr uint32_t nightThree = MCMatchRule::DataHash;
    static_assert((nightThree & MCMatchRule::Supported) == 0, "Version 3's bit is no rule this build has");
    constexpr uint32_t keepsTwo = supported | nightThree;
    constexpr uint32_t dropsTwo = (supported & ~MCMatchRule::NightLights) | nightThree;
    constexpr std::array keptNight = {MCOptionVersions::Night[0], MCOptionVersions::Night[1],
                                      MCValueVersion{.Version = 3, .Rules = MCMatchRule::TimeOfDayRules | nightThree}};
    constexpr std::array droppedNight = {
        MCValueVersion{.Version = 3, .Rules = MCMatchRule::TimeOfDayRules | nightThree}};

    for (const std::span<const MCValueVersion> versions :
         {std::span<const MCValueVersion>(keptNight), std::span<const MCValueVersion>(droppedNight)})
    {
        const std::array changed = {MCValueVersions{.Value = nightValue, .Versions = versions}};
        std::array map = MCOptionCapabilities;
        map[static_cast<size_t>(TimeOfDay)].Changed = changed;
        const MCOptionCapability& laterTime = map[static_cast<size_t>(TimeOfDay)];
        const bool kept = versions.size() > 1;
        CHECK(MCOptionsRefusing(night, supported, keepsTwo, map).empty());
        CHECK(MCOptionsRefusing(night, supported, dropsTwo, map).empty() == !kept);
        CHECK((MCOptionsRefusing(night, keepsTwo, supported, map) == Refusing{TimeOfDay}));
        CHECK(MCRoomVersion(laterTime, nightValue, keepsTwo)->Version == 3);
        CHECK(MCRoomVersion(laterTime, nightValue, dropsTwo)->Version == 3);
        CHECK(MCRoomVersion(laterTime, nightValue, supported).has_value() == kept);
        CHECK(MCRoomVersion(laterTime, static_cast<int32_t>(MCTimeOfDay::Dusk), supported).has_value());
    }

    // The game's own map: a version 3 game that keeps version 2 joins a room of this build's; one that doesn't, not.
    CHECK(refusing(night, supported, keepsTwo).empty());
    CHECK((refusing(night, supported, dropsTwo) == Refusing{TimeOfDay}));

    // The card: its rules read back; anything else (none, too short, another tag) says nothing; a later card's added
    // bytes are left alone.
    CHECK(MCJoinCardRules(MCJoinCard(supported)) == std::optional(supported));
    CHECK(MCJoinCardRules(MCJoinCard(0)) == std::optional(0u));
    std::vector<uint8_t> longer = MCJoinCard(timeBehind);
    longer.insert(longer.end(), {1, 2, 3, 4});
    CHECK(MCJoinCardRules(longer) == std::optional(timeBehind));
    const std::vector<uint8_t> card = MCJoinCard(supported);
    // Too short for its rules (an older build's card is the tag and the rules alone: it reads them, and no player it
    // was).
    constexpr size_t OlderCard = 2 * sizeof(uint32_t);
    CHECK(!MCJoinCardRules(std::span(card).first(OlderCard - 1)).has_value());
    CHECK(MCJoinCardRules(std::span(card).first(OlderCard)) == std::optional(supported));
    CHECK(!MCJoinCardWas(std::span(card).first(OlderCard)).has_value());
    std::vector<uint8_t> otherTag = card;
    otherTag[0] ^= 1;
    CHECK(!MCJoinCardRules(otherTag).has_value());

    // The refused game's words: the host's, upper-cased, to the font's letters and no longer than the dialog holds.
    CHECK_EQ(MCRefusedText("time of day"),
             std::string("YOUR GAME DOESN'T HAVE THIS MATCH'S TIME OF DAY. UPDATE YOUR GAME TO JOIN."));
    CHECK_EQ(MCRefusedText(""), std::string("YOUR GAME DOESN'T HAVE THIS MATCH'S OPTIONS. UPDATE YOUR GAME TO JOIN."));
    CHECK_EQ(MCRefusedText("MI\nNES\x01"),
             std::string("YOUR GAME DOESN'T HAVE THIS MATCH'S MINES. UPDATE YOUR GAME TO JOIN."));
    CHECK(MCRefusedText(std::string(1000, 'W')).size() < 200);
    const std::array<std::string, 3> names = {"WEATHER", "TIME OF DAY", "MINES"};
    CHECK_EQ(MCNamesJoined(names), std::string("WEATHER, TIME OF DAY AND MINES"));
    CHECK_EQ(MCNamesJoined(std::span(names).first(2)), std::string("WEATHER AND TIME OF DAY"));
}

/// <summary>
/// Port: at a match's time of day units see as far as in a mission the editor set then (each level's sight cut to the
/// same share, rounded the same, the same least), from the game system's table, which is the editor's by day; only when
/// the match plays its sight's rule (every player's game has it): else, or with the mission's own time of day, the
/// mission's own table.
/// </summary>
TEST_CASE("network: a match's time of day sets how far units see when every player's game plays it")
{
    std::array<int32_t, VisualRangeTableSize> day{};

    for (int32_t level = 0; level < VisualRangeTableSize; level++)
    {
        day[static_cast<size_t>(level)] = MissionVisualRange(level, MissionTimeOfDay::Day);
    }

    // The retail game system's, where there is a game.
    if (MCTestGame::Available())
    {
        MCTestGame::OpenFastFiles();
        MCFitIniFile gameSystem;
        REQUIRE_EQ(gameSystem.Open(GamePath(MissionPath, "gamesys", ".fit")), 0);
        REQUIRE_EQ(gameSystem.SeekBlock("General"), 0);
        std::array<int32_t, VisualRangeTableSize> retail{};
        REQUIRE(gameSystem.ReadArray<int32_t>("VisualRangeTable", retail).has_value());
        CHECK(retail == day);
    }

    CHECK(MCSightAt(day, MCTimeOfDay::Day) == day);
    const std::array<int32_t, VisualRangeTableSize> dusk = MCSightAt(day, MCTimeOfDay::Dusk);
    const std::array<int32_t, VisualRangeTableSize> night = MCSightAt(day, MCTimeOfDay::Night);

    for (int32_t level = 0; level < VisualRangeTableSize; level++)
    {
        const auto at = static_cast<size_t>(level);
        CHECK_EQ(dusk[at], MissionVisualRange(level, MissionTimeOfDay::Dusk));
        CHECK_EQ(night[at], MissionVisualRange(level, MissionTimeOfDay::Night));
    }

    const MCMatchOptions atNight =
        MCPlayedOptions(MCMatchOptions{.TimeOfDay = MCTimeOfDay::Night}, 0, MCMatchRule::Supported);
    CHECK(MCMatchSight(atNight, day) == night);
    CHECK(!MCMatchSight(MCMatchOptions{.TimeOfDay = MCTimeOfDay::Night, .Rules = MCMatchRule::MatchTimeOfDay}, day));
    CHECK(!MCMatchSight(MCMatchOptions{.Rules = MCMatchRule::TimeOfDayRules}, day));
    CHECK(!MCMatchSight(MCMatchOptions{}, day));
}

/// <summary>
/// Port: a match's weather changes play (MCWeatherPlay) only when the match plays the weather's play (every player's
/// game has it), the host's weather else the mission's own; clear weather changes nothing. Every weather damps fires
/// and makes a fall likelier, none speeds a vehicle or lengthens sight; a downpour and a blizzard cost long-range aim
/// and sight. Sight is cut as the time of day cuts it.
/// </summary>
TEST_CASE("network: a match's weather changes play when every player's game plays it, clear weather nothing")
{
    CHECK(MCWeatherPlayOf(MCWeatherKind::Clear) == MCWeatherPlay{});

    for (const MCWeatherKind kind : {MCWeatherKind::Rain, MCWeatherKind::Downpour, MCWeatherKind::LightSnow,
                                     MCWeatherKind::Snow, MCWeatherKind::Blizzard})
    {
        const MCWeatherPlay play = MCWeatherPlayOf(kind);
        CHECK(play.Burn > 0.0f);
        CHECK(play.Burn < 1.0f);
        CHECK(play.Spread >= 0);
        CHECK(play.Spread < MCWeatherPlay{}.Spread);
        CHECK(play.Footing > 0.0);
        CHECK(play.LongAim <= 0.0f);
        CHECK(play.Sight > 0.0);
        CHECK(play.Sight <= 1.0);
        CHECK(play.VehicleSpeed > 0.0f);
        CHECK(play.VehicleSpeed <= 1.0f);
    }

    for (const MCWeatherKind kind : {MCWeatherKind::Downpour, MCWeatherKind::Blizzard})
    {
        CHECK(MCWeatherPlayOf(kind).LongAim < 0.0f);
        CHECK(MCWeatherPlayOf(kind).Sight < 1.0);
    }

    constexpr uint32_t weatherPlay = MCMatchRule::WeatherPlay;
    const MCWeatherPlay blizzard = MCWeatherPlayOf(MCWeatherKind::Blizzard);
    CHECK(MCMatchWeatherPlay(MCMatchOptions{.Weather = MCWeatherKind::Blizzard}, MCWeatherKind::Rain) ==
          MCWeatherPlay{});
    CHECK(MCMatchWeatherPlay(MCMatchOptions{.Weather = MCWeatherKind::Blizzard, .Rules = weatherPlay},
                             MCWeatherKind::Rain) == blizzard);
    CHECK(MCMatchWeatherPlay(MCMatchOptions{.Rules = weatherPlay}, MCWeatherKind::Rain) ==
          MCWeatherPlayOf(MCWeatherKind::Rain));
    CHECK(MCMatchWeatherPlay(MCMatchOptions{.Rules = weatherPlay}, MCWeatherKind::Clear) == MCWeatherPlay{});
    CHECK(MCMatchWeatherPlay(MCMatchOptions{}, MCWeatherKind::Snow) == MCWeatherPlay{});

    std::array<int32_t, VisualRangeTableSize> table{};
    table.fill(10);
    table[0] = 5;
    table[1] = 1;
    const std::array<int32_t, VisualRangeTableSize> cut = MCSightCut(table, 0.7);
    CHECK_EQ(cut[0], 4);
    CHECK_EQ(cut[1], LeastSight);
    CHECK_EQ(cut[2], 7);
    CHECK(MCSightCut(table, 1.0) == table);
    CHECK(MCSightAt(table, MCTimeOfDay::Night) == MCSightCut(table, NightSight));
}

/// <summary>
/// Port: a match without artillery gives commanders no artillery strikes, one without probes no sensor probes or
/// camera drones (whatever the mission or its script gives; one without sensors still does), and one without mines
/// clears the map's (each side's laid and gone-off mines, and what each knows of them), the tiles' other bits kept;
/// outside such a match, as given.
/// </summary>
TEST_CASE("network: a match without artillery, probes or mines gives none, and clears the map's mines")
{
    MCTestContextScope scope;
    MCCommander commander(0);
    const auto give = [&commander]
    {
        commander.SetNumSmallStrikes(3);
        commander.SetNumLargeStrikes(2);
        commander.SetNumSensorStrikes(4);
        commander.SetNumCameraDrones(1);
        return std::array{commander.NumSmallStrikes, commander.NumLargeStrikes, commander.NumSensorStrikes,
                          commander.NumCameraDrones};
    };

    CHECK((give() == std::array{3, 2, 4, 1}));
    MCSetMatchRulesInForce(MCMatchRule::NoArtillery);
    CHECK(MCMatchPlays(MCMatchRule::NoArtillery));
    CHECK(!MCMatchPlays(MCMatchRule::NoArtillery | MCMatchRule::NoProbes));
    CHECK((give() == std::array{0, 0, 4, 1}));
    MCSetMatchRulesInForce(MCMatchRule::NoProbes);
    CHECK((give() == std::array{3, 2, 0, 0}));
    MCSetMatchRulesInForce(MCMatchRule::NoSensors);
    CHECK((give() == std::array{3, 2, 4, 1}));
    MCSetMatchRulesInForce(0);
    CHECK((give() == std::array{3, 2, 4, 1}));

    MCScenarioMap map(2, 1);
    map.TileAt(0, 0).Overlay = 0xffffffffu;
    map.TileAt(0, 1).Overlay = 0x00000801u;
    map.ClearMines();
    CHECK_EQ(map.TileAt(0, 0).Overlay, 0xe1ff87ffu);
    CHECK_EQ(map.TileAt(0, 1).Overlay, 0x00000001u);
}

/// <summary>
/// Port: the host's word for every player's rules (MCMPPlayersRulesMessage) is a guest's, for its MATCH OPTIONS: taken
/// only from the server or host, the bits this build doesn't play left out, a short one dropped.
/// </summary>
TEST_CASE("network: a guest keeps the host's word for every player's rules")
{
    ClientGame client;
    MCMultiPlayer& game = *client.Game;
    game.ServerID = 7;
    game.HostID = 7;
    game.PlayerRules = {{9, MCMatchRule::Supported}};
    const auto playersMessage = [](std::initializer_list<std::pair<uint32_t, uint32_t>> players)
    {
        std::vector<uint8_t> message =
            Message(MCMPMessageType::PlayersRules, {0, 0, 0, 0, 0, 0, static_cast<uint8_t>(players.size())});

        for (const auto& [id, rules] : players)
        {
            PutWord(message, id);
            PutWord(message, rules);
        }

        message.resize(sizeof(MCMPPlayersRulesMessage), 0);
        return message;
    };

    const std::vector<uint8_t> heard = playersMessage({{7, 0xffffffff}, {8, MCMatchRule::NoArtillery}});
    Deliver(8, heard);
    CHECK((game.PlayerRules == std::map<uint32_t, uint32_t>{{9, MCMatchRule::Supported}}));
    Deliver(7, heard);
    CHECK(
        (game.PlayerRules == std::map<uint32_t, uint32_t>{{7, MCMatchRule::Supported}, {8, MCMatchRule::NoArtillery}}));

    std::vector<uint8_t> shortMessage = playersMessage({});
    shortMessage.pop_back();
    Deliver(7, shortMessage);
    CHECK_EQ(game.PlayerRules.size(), 2u);
    Deliver(7, playersMessage({}));
    CHECK(game.PlayerRules.empty());
}

/// <summary>
/// Port-only (Redux HD): what a map needs of every game in its room (its room packet's Needs: words between blanks or
/// commas, case aside; a later build's words this build can't play), and how the games say the features they have:
/// after the rules, in the join card's fourth word (an earlier build reads the card's first two or three words as
/// before, and its card says no feature), the rules message's second word (an earlier build's, the first word alone,
/// says none), and the host's word for every player and for the match after the 1998 layouts, which earlier builds read
/// as far as they go. A short players' message is still dropped.
/// </summary>
TEST_CASE("network: a map's needs and each game's features ride after the rules, which older builds read as before")
{
    constexpr uint32_t both = MCMatchFeature::ManyTurrets | MCMatchFeature::RogueTurrets;
    const MCMatchNeeds needs = MCMatchNeedsOf(" manyturrets,RogueTurrets\tTimeTravel TimeTravel,");
    CHECK_EQ(needs.Features, both);
    CHECK(needs.Unknown == std::vector<std::string>{"TimeTravel"});
    CHECK(!needs.Playable());
    CHECK(MCMatchNeedsOf("") == MCMatchNeeds{});
    CHECK(MCMatchNeedsOf(" , ").Playable());
    CHECK_EQ(MCMatchNeedsOf("ManyTurrets").Features, MCMatchFeature::ManyTurrets);
    CHECK_EQ(MCMatchNeedsOf("ManyUnits moreunits").Features, MCMatchFeature::ManyUnits | MCMatchFeature::MoreUnits);
    // A map of more than 64 units says UNITS, as one of more than 24 does.
    CHECK_EQ(MCFeaturesShown(MCMatchFeature::ManyUnits | MCMatchFeature::MoreUnits), std::string("UNITS"));
    // Both look the same to a player: named once. Turrets and units are a row each, each a plural a line names.
    CHECK_EQ(MCFeaturesShown(both), std::string("TURRETS"));
    CHECK_EQ(MCFeaturesShown(0), std::string());
    CHECK((MCFeatureRows(both | MCMatchFeature::Renegades) == std::vector<std::string>{"TURRETS", "UNITS"}));
    CHECK_EQ(MCFeaturesShown(both | MCMatchFeature::Renegades), std::string("TURRETS AND UNITS"));
    CHECK(MCIsFeatureRow("UNITS"));
    CHECK(!MCIsFeatureRow("SENSORS"));
    static_assert((MCMatchFeature::Supported & both) == both);

    // The join card: this build's says its rules (MCMatchRule::Said), the player it was and its features. An earlier
    // build reads its first two words (release 1 to 0.5's card), or three (since): the same rules and player; an earlier
    // build's card says no feature. The card fits the player data a joiner may send.
    const std::vector<uint8_t> card = MCOwnJoinCard(7);
    constexpr size_t Word = sizeof(uint32_t);
    CHECK_EQ(card.size(), 4 * Word);
    CHECK(card.size() <= 0x40);
    CHECK(MCJoinCardRules(card) == std::optional(MCMatchRule::Said));
    CHECK(MCJoinCardWas(card) == std::optional(7u));
    CHECK_EQ(MCJoinCardFeatures(card), MCMatchFeature::Known);
    CHECK(MCJoinCardRules(std::span(card).first(2 * Word)) == std::optional(MCMatchRule::Said));
    CHECK(MCJoinCardWas(std::span(card).first(3 * Word)) == std::optional(7u));
    CHECK_EQ(MCJoinCardFeatures(std::span(card).first(3 * Word)), 0u);
    CHECK_EQ(MCJoinCardFeatures({}), 0u);
    const std::vector<uint8_t> earlier = MCJoinCard(MCMatchRule::Said, 7);
    CHECK(std::ranges::equal(std::span(card).first(3 * Word), std::span(earlier).first(3 * Word)));
    std::vector<uint8_t> otherTag = card;
    otherTag[0] ^= 1;
    CHECK_EQ(MCJoinCardFeatures(otherTag), 0u);

    // The rules message: an earlier build's (the rules alone) says no feature; this build's says its features.
    ClientGame client;
    MCMultiPlayer& game = *client.Game;
    game.ServerID = 7;
    game.HostID = 7;
    std::vector<uint8_t> rules = Message(MCMPMessageType::PlayerRules, {0, 0, 0, 0, 0, 0});
    PutWord(rules, MCMatchRule::Supported);
    Deliver(9, rules);
    CHECK_EQ(game.PlayerRules[9], MCMatchRule::Supported);
    CHECK_EQ(game.PlayerFeatures[9], 0u);
    PutWord(rules, 0xffffffff);
    Deliver(9, rules);
    CHECK_EQ(game.PlayerRules[9], MCMatchRule::Supported);
    CHECK_EQ(game.PlayerFeatures[9], MCMatchFeature::Known);

    // The host's word for every player: each one's features after the 1998 layout, in the players' order.
    const auto playersMessage =
        [](std::initializer_list<std::tuple<uint32_t, uint32_t, uint32_t>> players, bool withFeatures)
    {
        std::vector<uint8_t> message =
            Message(MCMPMessageType::PlayersRules, {0, 0, 0, 0, 0, 0, static_cast<uint8_t>(players.size())});

        for (const auto& [id, playerRules, features] : players)
        {
            PutWord(message, id);
            PutWord(message, playerRules);
        }

        message.resize(sizeof(MCMPPlayersRulesMessage), 0);

        if (withFeatures)
        {
            for (const auto& [id, playerRules, features] : players)
            {
                PutWord(message, features);
            }

            message.resize(sizeof(MCMPPlayersFeaturesMessage), 0);
        }

        return message;
    };

    Deliver(7, playersMessage({{7, MCMatchRule::Supported, both}, {8, MCMatchRule::Supported, 0}}, true));
    CHECK((game.PlayerFeatures == std::map<uint32_t, uint32_t>{{7, both}, {8, 0}}));
    CHECK((game.PlayerRules == std::map<uint32_t, uint32_t>{{7, MCMatchRule::Supported}, {8, MCMatchRule::Supported}}));
    // An earlier host's word: the rules as before, no features.
    Deliver(7, playersMessage({{7, MCMatchRule::Supported, both}}, false));
    CHECK((game.PlayerFeatures == std::map<uint32_t, uint32_t>{{7, 0}}));
    std::vector<uint8_t> shortMessage = playersMessage({}, false);
    shortMessage.pop_back();
    Deliver(7, shortMessage);
    CHECK_EQ(game.PlayerFeatures.size(), 1u);
    game.ForgetPlayersRules();
    CHECK(game.PlayerRules.empty());
    CHECK(game.PlayerFeatures.empty());

    // The match's word: what the map needs after the options; an earlier host's says none.
    const auto optionsMessage = [](std::optional<uint32_t> features)
    {
        std::vector<uint8_t> message = Message(MCMPMessageType::MatchOptions, {0, 0, 0, 0, 0, 0});
        message.push_back(static_cast<uint8_t>(MCMPMatchOptionsMessage::MissionOwn));
        message.push_back(static_cast<uint8_t>(MCMPMatchOptionsMessage::MissionOwn));
        PutWord(message, MCMatchRule::NoArtillery);

        if (features.has_value())
        {
            PutWord(message, *features);
        }

        return message;
    };

    Deliver(7, optionsMessage(0xffffffff));
    CHECK_EQ(game.Played.Features, MCMatchFeature::Supported);
    CHECK(game.Played.Rules == MCMatchRule::NoArtillery);
    Deliver(7, optionsMessage(std::nullopt));
    CHECK_EQ(game.Played.Features, 0u);
    CHECK(game.Played.Rules == MCMatchRule::NoArtillery);

    // In force for the mission being played, as its match's options say.
    MCSetMatchFeaturesInForce(MCMatchFeature::ManyTurrets);
    CHECK(MCMatchHas(MCMatchFeature::ManyTurrets));
    CHECK(!MCMatchHas(both));
    MCSetMatchFeaturesInForce(0);
    CHECK(!MCMatchHas(MCMatchFeature::ManyTurrets));

    // Whose game lacks what: a player that said none lacks everything.
    const std::map<uint32_t, uint32_t> said = {{1, both}, {2, MCMatchFeature::ManyTurrets}};
    const std::array<uint32_t, 3> players = {1, 2, 3};
    CHECK((MCPlayersLacking(both, players, said) == std::vector<uint32_t>{2, 3}));
    CHECK((MCPlayersLacking(MCMatchFeature::ManyTurrets, players, said) == std::vector<uint32_t>{3}));
    CHECK(MCPlayersLacking(0, players, said).empty());
}

/// <summary>
/// Port-only (Redux HD; the workspace's SPEC-coop.md, "The room and the door"): a co-op room needs co-op and the units'
/// features it relies on (more units, the computer's units, an allied side, more turrets) of every game, and that its
/// orders name things by number and its seats' states carry what their saves leave out (the workspace's SPEC-coop.md,
/// "Planning orders"), said in its room packet's Needs as any map's; a game lacking any of them is told the match's CO-OP
/// alone, which stands for them all.
/// </summary>
TEST_CASE("network: a co-op room needs co-op and the units' features it relies on, told as CO-OP alone")
{
    CHECK_EQ(MCCoopNeeds, MCMatchFeature::Coop | MCMatchFeature::MoreUnits | MCMatchFeature::ComputerUnits |
                              MCMatchFeature::AlliedSide | MCMatchFeature::ManyTurrets | MCMatchFeature::CoopNumbers |
                              MCMatchFeature::CoopStates);
    CHECK_EQ(MCMatchNeedsOf(MCNeedsWords(MCCoopNeeds)).Features, MCCoopNeeds);
    CHECK_EQ(MCNeedsWords(MCMatchFeature::Coop), std::string("Coop"));
    CHECK((MCFeatureRows(MCCoopNeeds) == std::vector<std::string>{"CO-OP"}));
    CHECK((MCFeatureRows(MCMatchFeature::Coop) == std::vector<std::string>{"CO-OP"}));
    CHECK((MCFeatureRows(MCMatchFeature::CoopNumbers) == std::vector<std::string>{"CO-OP"}));
    CHECK((MCFeatureRows(MCMatchFeature::CoopStates) == std::vector<std::string>{"CO-OP"}));
    CHECK((MCFeatureRows(MCMatchFeature::CoopRelies) == std::vector<std::string>{"TURRETS", "UNITS"}));
    CHECK((MCFeatureRows(MCCoopNeeds | MCMatchFeature::WeatherPlay) == std::vector<std::string>{"WEATHER", "CO-OP"}));
    CHECK_EQ(MCRefusedText("CO-OP"),
             std::string("YOUR GAME DOESN'T HAVE THIS MATCH'S CO-OP. UPDATE YOUR GAME TO JOIN."));
}

/// <summary>
/// Port: a launcher's -matchweather and -matchtime set the match's options, either "mission" for its choice without,
/// in any case; a value that is none of a flag's changes nothing. Port-only (7 Dec): -matchbraking (on, off or prefs)
/// is taken, for launchers that still pass it, and changes nothing: no match brakes.
/// </summary>
TEST_CASE("network: the command line's match options set the weather and the time of day; braking's changes nothing")
{
    MCMatchOptions options;
    CHECK(MPReadMatchOption(MatchWeatherFlag, "LightSnow", options));
    CHECK(options.Weather == MCWeatherKind::LightSnow);
    CHECK(MPReadMatchOption(MatchTimeFlag, "dusk", options));
    CHECK(options.TimeOfDay == MCTimeOfDay::Dusk);

    for (const std::string_view braking : {"ON", "off", "prefs"})
    {
        CHECK(MPReadMatchOption(MatchBrakingFlag, braking, options));
        CHECK(!options.Rules.has_value());
    }

    CHECK(MPIsMatchOptionFlag("-MatchBraking"));
    CHECK_EQ(MPMatchOptionRules(MatchBrakingFlag), 0u);
    CHECK(!MPReadMatchOption(MatchBrakingFlag, "mission", options));
    CHECK(!MPReadMatchOption(MatchWeatherFlag, "hail", options));
    CHECK(!MPReadMatchOption(MatchTimeFlag, "noon", options));

    // ON is the original's; OFF bans the thing, the other rules kept.
    MCMatchOptions bans{.Rules = MCMatchRule::NoLrms};
    CHECK(MPReadMatchOption(MatchArtilleryFlag, "OFF", bans));
    CHECK(MPReadMatchOption(MatchMinesFlag, "off", bans));
    CHECK(MPReadMatchOption(MatchProbesFlag, "off", bans));
    CHECK(bans.Rules ==
          (MCMatchRule::NoLrms | MCMatchRule::NoArtillery | MCMatchRule::NoMines | MCMatchRule::NoProbes));
    CHECK(MPReadMatchOption(MatchProbesFlag, "on", bans));
    CHECK(MPReadMatchOption(MatchArtilleryFlag, "on", bans));
    CHECK(MPReadMatchOption(MatchSensorsFlag, "on", bans));
    CHECK(bans.Rules == (MCMatchRule::NoLrms | MCMatchRule::NoMines));
    CHECK(!MPReadMatchOption(MatchSensorsFlag, "mission", bans));
    CHECK(MPIsMatchOptionFlag("-MATCHSENSORS"));
    CHECK(MPIsMatchOptionFlag("-matchprobes"));

    // Braking is never wanted: not an earlier launcher's chosen MechBraking, at either version.
    MCMatchOptions mines;
    CHECK(MPReadMatchOption(MatchMinesFlag, "off", mines));
    CHECK_EQ(MCWantedRules(mines.Rules), MCMatchRule::NoMines);
    CHECK_EQ(MCWantedRules(MCMatchRule::MechBraking | MCMatchRule::BrakingV2 | MCMatchRule::NoMines),
             MCMatchRule::NoMines);
    CHECK_EQ(MCWantedRules(std::nullopt), 0u);
    CHECK(!MPIsMatchOptionFlag("-matchpilots"));

    // BETTER PATHFINDING: ON sets its rule; another flag keeps the host's own setting of it.
    MCMatchOptions pathfinding;
    CHECK(MPIsMatchOptionFlag("-MatchPathfinding"));
    CHECK_EQ(MPMatchOptionRules(MatchPathfindingFlag), MCMatchRule::BetterPathfinding);
    CHECK(MPReadMatchOption(MatchPathfindingFlag, "on", pathfinding));
    CHECK(pathfinding.Rules == MCMatchRule::BetterPathfinding);
    CHECK(!MPReadMatchOption(MatchPathfindingFlag, "mission", pathfinding));
    CHECK(MPReadMatchOption(MatchPathfindingFlag, "OFF", pathfinding));
    CHECK(pathfinding.Rules == 0u);
    GBetterPathfinding = 1;
    MCMatchOptions own;
    CHECK(MPReadMatchOption(MatchMinesFlag, "off", own));
    CHECK(own.Rules == (MCMatchRule::BetterPathfinding | MCMatchRule::NoMines));
    GBetterPathfinding = 0;
    CHECK(options.Weather == MCWeatherKind::LightSnow);
    CHECK(options.TimeOfDay == MCTimeOfDay::Dusk);

    CHECK(MPReadMatchOption(MatchWeatherFlag, "Mission", options));
    CHECK(MPReadMatchOption(MatchTimeFlag, "mission", options));
    CHECK(options == MCMatchOptions{});
}

/// <summary>
/// Port: -matchpilot sets MOST SKILLED PILOT (elite, the original's, down to green), and each weapon family's flag bans
/// it when OFF; the other rules kept, a value none of the flag's changing nothing.
/// </summary>
TEST_CASE("network: the command line's most skilled pilot and weapon bans")
{
    constexpr uint32_t kept = MCMatchRule::NoArtillery | MCMatchRule::NoMines;
    MCMatchOptions options{.Rules = kept};
    CHECK(MPIsMatchOptionFlag("-MatchPilot"));
    CHECK(MPReadMatchOption(MatchPilotFlag, "Veteran", options));
    CHECK(options.Rules == (kept | MCMatchRule::NoElitePilots));
    CHECK(MPReadMatchOption(MatchPilotFlag, "green", options));
    CHECK(options.Rules == (kept | MCMatchRule::PilotRanks));
    CHECK(!MPReadMatchOption(MatchPilotFlag, "ace", options));
    CHECK(options.Rules == (kept | MCMatchRule::PilotRanks));
    CHECK(MPReadMatchOption(MatchPilotFlag, "elite", options));
    CHECK(options.Rules == kept);

    const std::array<std::pair<std::string_view, uint32_t>, 11> families = {{
        {MatchLrmsFlag, MCMatchRule::NoLrms},
        {MatchSrmsFlag, MCMatchRule::NoSrms},
        {MatchThunderboltsFlag, MCMatchRule::NoThunderbolts},
        {MatchPpcsFlag, MCMatchRule::NoPpcs},
        {MatchLasersFlag, MCMatchRule::NoLasers},
        {MatchPulseLasersFlag, MCMatchRule::NoPulseLasers},
        {MatchFlamersFlag, MCMatchRule::NoFlamers},
        {MatchAutocannonsFlag, MCMatchRule::NoAutocannons},
        {MatchGaussFlag, MCMatchRule::NoGaussRifles},
        {MatchMachineGunsFlag, MCMatchRule::NoMachineGuns},
        {MatchLongTomsFlag, MCMatchRule::NoLongToms},
    }};
    uint32_t banned = 0;

    for (const auto& [flag, rule] : families)
    {
        MCTest::Scope scope(flag);
        CHECK(MPIsMatchOptionFlag(flag));
        CHECK(MPReadMatchOption(flag, "OFF", options));
        banned |= rule;
        CHECK(options.Rules == (kept | banned));
    }

    CHECK_EQ(banned, MCMatchRule::WeaponBans);

    for (const auto& [flag, rule] : families)
    {
        CHECK(MPReadMatchOption(flag, "on", options));
    }

    CHECK(options.Rules == kept);
}

/// <summary>
/// Port: MOST SKILLED PILOT is the rank under the lowest one banned, and each rank's rules leave it the most skilled:
/// elite (none banned, the original's) to green (every one above banned).
/// </summary>
TEST_CASE("network: the most skilled pilot for hire is the rank under the lowest banned")
{
    for (const MCPilotRank rank : {MCPilotRank::Elite, MCPilotRank::Veteran, MCPilotRank::Regular, MCPilotRank::Green})
    {
        MCTest::Scope scope(std::format("rank {}", static_cast<int32_t>(rank)));
        CHECK(MCMostSkilledPilot(MCPilotRankRules(rank)) == rank);
    }

    CHECK_EQ(MCPilotRankRules(MCPilotRank::Elite), 0u);
    CHECK_EQ(MCPilotRankRules(MCPilotRank::Veteran), MCMatchRule::NoElitePilots);
    CHECK_EQ(MCPilotRankRules(MCPilotRank::Green), MCMatchRule::PilotRanks);
    CHECK(MCMostSkilledPilot(0) == MCPilotRank::Elite);
    CHECK(MCMostSkilledPilot(MCMatchRule::NoVeteranPilots) == MCPilotRank::Regular);
    CHECK(MCMostSkilledPilot(0xffffffffu) == MCPilotRank::Green);
}

namespace
{
    /// <summary>A map's room packet facts and mission, as a test's memory source holds them.</summary>
    constexpr std::string_view SettingsPacket = "data\\missions\\zzpacket.fit";
    constexpr std::string_view NightMission = "zznight";
    constexpr std::string_view DuskMission = "zzdusk";
    constexpr std::string_view DayMission = "zzday";
    /// <summary>A time limit of 20 minutes, as three fan maps' missions have it.</summary>
    constexpr uint32_t TwentyMinutes = 1200;

    /// <summary>The test's memory source, holding game file <paramref name="path"/> as <paramref name="text"/>.</summary>
    MCMemoryFileSource& HoldFile(MCTestContextScope& scope, std::string_view path, std::string_view text)
    {
        MCMemoryFileSource& files = scope.Context().SetFiles(std::make_unique<MCMemoryFileSource>());
        files.AddFile(path, text);
        return files;
    }
}

/// <summary>
/// Port-only (Redux HD; SPEC-editor.md, "The map's files"): a map's room packet keys as the editor writes them
/// (MCMultiplayerKeysText, MCMapOptionsText) are what the game's readers read back: its needs, its time limit and its
/// starting values for MATCH OPTIONS, each row in its launcher flag's word and value, in any capitals. The writer leaves
/// out a key or value none of a row's and a key given again; the reader leaves such a row to the host.
/// </summary>
TEST_CASE("network: a map's room packet keys read back as the editor writes them")
{
    const MCMapPacketKeys keys{.Needs = MCNeedsWords(MCMatchFeature::NightLights | MCMatchFeature::ManyTurrets),
                               .MissionTime = TwentyMinutes,
                               .Options = {{"sensors", "OFF"},
                                           {"Pilot", "Veteran"},
                                           {"LRMS", "off"},
                                           {"Braking", "on"},
                                           {"Sensors", "on"},
                                           {"Hovercraft", "off"},
                                           {"Mines", "maybe"}}};
    CHECK_EQ(keys.Needs, std::string("ManyTurrets NightLights"));
    CHECK_EQ(MCMultiplayerKeysText(keys),
             std::string("st Needs = \"ManyTurrets NightLights\"\r\nul MissionTime = 1200\r\n"));
    // An earlier map's Braking: no row since 7 Dec, left out.
    const std::string block = MCMapOptionsText(keys);
    CHECK_EQ(block, std::string("[MatchOptions]\r\nst Sensors = \"off\"\r\nst Pilot = \"veteran\"\r\n"
                                "st Lrms = \"off\"\r\n"));
    CHECK(MCMapOptionsText(MCMapPacketKeys{}).empty());
    CHECK(MCMultiplayerKeysText(MCMapPacketKeys{.MissionTime = 0}).empty());

    MCTestContextScope scope;
    HoldFile(scope, SettingsPacket,
             std::format("FITini\r\n[Multiplayer]\r\nst MissionName = \"{}\"\r\n{}{}FITend\r\n", NightMission,
                         MCMultiplayerKeysText(keys), block));
    MCFitIniFile facts;
    REQUIRE_EQ(facts.Open(SettingsPacket), 0);
    REQUIRE_EQ(facts.SeekBlock("Multiplayer"), 0);
    CHECK_EQ(MCMatchNeedsOf(facts.Read<std::string>(MCMatchNeedsKey).value_or("")).Features,
             MCMatchFeature::ManyTurrets | MCMatchFeature::NightLights);
    uint32_t seconds = 0;
    CHECK_EQ(facts.ReadIdULong(MCMissionTimeKey, seconds), 0);
    CHECK_EQ(seconds, TwentyMinutes);

    // Sensors off, veteran pilots at most, no LRMs: those rows, the others left to the host.
    const MCMapOptions read = MCReadMapOptions(facts, "zzpacket");
    CHECK_EQ(read.Set, MCMatchRule::NoSensors | MCMatchRule::PilotRanks | MCMatchRule::NoLrms);
    CHECK_EQ(read.Rules, MCMatchRule::NoSensors | MCMatchRule::NoElitePilots | MCMatchRule::NoLrms);
    facts.Close();

    // A packet's own spelling and a value none of the row's: the row read, the other left to the host (an earlier
    // map's Braking unread).
    HoldFile(scope, SettingsPacket,
             "FITini\r\n[Multiplayer]\r\n[MatchOptions]\r\nst ARTILLERY = \"OFF\"\r\nst Mines = \"maybe\"\r\n"
             "st Braking = \"off\"\r\nFITend\r\n");
    REQUIRE_EQ(facts.Open(SettingsPacket), 0);
    CHECK((MCReadMapOptions(facts, "zzpacket") ==
           MCMapOptions{.Set = MCMatchRule::NoArtillery, .Rules = MCMatchRule::NoArtillery}));
    facts.Close();

    // 1998's packets have no such block: no row of the map's own.
    HoldFile(scope, SettingsPacket, "FITini\r\n[Multiplayer]\r\nst MissionName = \"mp0703\"\r\nFITend\r\n");
    REQUIRE_EQ(facts.Open(SettingsPacket), 0);
    CHECK(MCReadMapOptions(facts, "zzpacket") == MCMapOptions{});
}

/// <summary>
/// Port-only (Redux HD): every row a map starts at a value of its own is a launcher flag's, each of its values one the
/// flag takes, and sets rules of the row's own; the key is found in any capitals.
/// </summary>
TEST_CASE("network: a map's MATCH OPTIONS keys are the launcher flags' words and values")
{
    uint32_t covered = 0;

    for (const MCMapOptionKey& key : MCMapOptionKeys)
    {
        MCTest::Scope scope(key.Key);
        CHECK(MPIsMatchOptionFlag(key.Flag));
        const uint32_t rules = MPMatchOptionRules(key.Flag);
        CHECK(rules != 0);
        CHECK_EQ(covered & rules, 0u);
        covered |= rules;

        for (const std::string_view value : key.Values)
        {
            MCMatchOptions options;
            CHECK(MPReadMatchOption(key.Flag, value, options));
            // Its own rules alone.
            CHECK_EQ(options.Rules.value_or(0) & ~rules, 0u);
        }

        std::string upper(key.Key);
        std::ranges::transform(upper, upper.begin(),
                               [](unsigned char c) { return static_cast<char>(std::toupper(c)); });
        const std::optional<MCMapOptionKey> named = MCMapOptionKeyNamed(upper);
        REQUIRE(named.has_value());
        CHECK_EQ(named->Key, key.Key);
    }

    CHECK_EQ(covered & MCMatchRule::WeaponBans, MCMatchRule::WeaponBans);
    CHECK(!MCMapOptionKeyNamed("Weather").has_value());
    CHECK(!MCMapOptionKeyNamed("Braking").has_value());
    CHECK_EQ(MPMatchOptionRules(MatchWeatherFlag), 0u);
    CHECK_EQ(MPMatchOptionRules(MatchTimeFlag), 0u);
}

/// <summary>
/// Port-only (Redux HD): the rows a map starts take its values over the host's own, the others the host's (its weather
/// and time of day always); a launcher's flag given keeps its row.
/// </summary>
TEST_CASE("network: a map's starting values go over the host's own options, a launcher flag's kept")
{
    const MCMatchOptions own{.Weather = MCWeatherKind::Snow,
                             .TimeOfDay = MCTimeOfDay::Dusk,
                             .Rules = MCMatchRule::NoLrms | MCMatchRule::NoMines | MCMatchRule::NoArtillery};
    const MCMapOptions map{.Set = MCMatchRule::NoSensors | MCMatchRule::PilotRanks | MCMatchRule::NoMines,
                           .Rules = MCMatchRule::NoSensors | MCMatchRule::NoElitePilots};
    const MCMatchOptions over = MCMapOptionsOver(own, map);
    CHECK(over.Weather == MCWeatherKind::Snow);
    CHECK(over.TimeOfDay == MCTimeOfDay::Dusk);
    CHECK(over.Rules ==
          (MCMatchRule::NoLrms | MCMatchRule::NoArtillery | MCMatchRule::NoSensors | MCMatchRule::NoElitePilots));
    CHECK_EQ(over.Features, own.Features);

    // -matchsensors given: SENSORS as the flag says (on), the map's other rows as the map says.
    const MCMatchOptions flagged = MCMapOptionsOver(own, map, MCMatchRule::NoSensors);
    CHECK(flagged.Rules == (MCMatchRule::NoLrms | MCMatchRule::NoArtillery | MCMatchRule::NoElitePilots));

    // A map starting no row leaves the host's as they are.
    CHECK(MCMapOptionsOver(MCMatchOptions{}, MCMapOptions{}) == MCMatchOptions{});
    CHECK(MCMapOptionsOver(own, map, map.Set) == own);

    // A map's mines off over no choices: only that wanted.
    const MCMatchOptions noMines =
        MCMapOptionsOver(MCMatchOptions{}, MCMapOptions{.Set = MCMatchRule::NoMines, .Rules = MCMatchRule::NoMines});
    CHECK_EQ(MCWantedRules(noMines.Rules), MCMatchRule::NoMines);
}

/// <summary>
/// Port-only (Redux HD): a map's mission sets its own weather, time of day and time limit ([Environment], [Objectives]
/// TimeLeft, as the battle reads them): weather that isn't clear needs the weather's play of every game, night the
/// night lights; dusk and a clear day need nothing. A limit of none or less is none; a mission the game can't read
/// says nothing.
/// </summary>
TEST_CASE("network: a map's mission's weather and night are what it needs, and its time limit the room's")
{
    MCTestContextScope scope;
    MCMemoryFileSource& files =
        HoldFile(scope, GamePath(MissionPath, NightMission, ".fit"),
                 "FITini\r\n[Environment]\r\nst TimeOfDay = \"Night\"\r\nst Weather = \"Rain\"\r\n[Objectives]\r\n"
                 "l TimeLeft = 1200\r\nFITend\r\n");
    files.AddFile(GamePath(MissionPath, DuskMission, ".fit"),
                  "FITini\r\n[Environment]\r\nst TimeOfDay = \"dusk\"\r\nst Weather = \"LightSnow\"\r\n"
                  "[Objectives]\r\nl TimeLeft = -1\r\nFITend\r\n");
    files.AddFile(GamePath(MissionPath, DayMission, ".fit"), "FITini\r\n[Objectives]\r\nl TimeLeft = 0\r\nFITend\r\n");

    const std::optional<MCMissionSettings> night = MCReadMissionSettings(NightMission);
    REQUIRE(night.has_value());
    CHECK((*night == MCMissionSettings{
                         .Weather = MCWeatherKind::Rain, .TimeOfDay = MCTimeOfDay::Night, .Seconds = TwentyMinutes}));
    CHECK_EQ(MCNeedsOf(*night, 0), MCMatchFeature::WeatherPlay | MCMatchFeature::NightLights);
    CHECK_EQ(MCTimeLimitText(night->Seconds), std::string("20:00"));

    const std::optional<MCMissionSettings> dusk = MCReadMissionSettings(DuskMission);
    REQUIRE(dusk.has_value());
    CHECK((*dusk == MCMissionSettings{.Weather = MCWeatherKind::LightSnow, .TimeOfDay = MCTimeOfDay::Dusk}));
    CHECK_EQ(MCNeedsOf(*dusk, 0), MCMatchFeature::WeatherPlay);

    const std::optional<MCMissionSettings> day = MCReadMissionSettings(DayMission);
    REQUIRE(day.has_value());
    CHECK(*day == MCMissionSettings{});
    CHECK_EQ(MCNeedsOf(*day, 0), 0u);

    CHECK(!MCReadMissionSettings("zzgone").has_value());
    CHECK(!MCReadMissionSettings("").has_value());
    CHECK_EQ(MCTimeLimitText(905), std::string("15:05"));
    CHECK(MCTimeLimitText(0).empty());
    CHECK(MCTimeLimitText(std::nullopt).empty());

    CHECK_EQ(MCEnvironmentNeeds(true, false), 0u);
    CHECK_EQ(MCEnvironmentNeeds(false, false), MCMatchFeature::WeatherPlay);
    CHECK_EQ(MCEnvironmentNeeds(true, true), MCMatchFeature::NightLights);
}

/// <summary>
/// Port-only (Redux HD): WEATHER and NIGHT are a row each, each one thing a line names ("needs"); a game has them by
/// the rules it plays by, an earlier Redux HD's too (its card says no feature). Every feature's word reads back as
/// itself.
/// </summary>
TEST_CASE("network: the weather's play and the night lights are needs a game has by its rules")
{
    constexpr uint32_t environment = MCMatchFeature::WeatherPlay | MCMatchFeature::NightLights;
    CHECK((MCFeatureRows(environment) == std::vector<std::string>{"WEATHER", "NIGHT"}));
    CHECK_EQ(MCFeaturesShown(environment), std::string("WEATHER AND NIGHT"));
    CHECK(MCIsFeatureRow("WEATHER"));
    CHECK(MCIsFeatureRow("NIGHT"));
    CHECK(!MCIsPluralRow("WEATHER"));
    CHECK(!MCIsPluralRow("NIGHT"));
    CHECK(MCIsPluralRow("TURRETS"));
    CHECK(MCIsPluralRow("UNITS"));
    CHECK(!MCIsPluralRow("SENSORS"));

    // REMATCH for every player, the MCO room's hand-over, the menus' start, a match's ejections among the hits, co-op's
    // changes, lances and trades, and the teams by their slots are no map's needs: none has a word.
    CHECK_EQ(MCMatchNeedsOf(MCNeedsWords(MCMatchFeature::Supported)).Features,
             MCMatchFeature::Supported &
                 ~(MCMatchFeature::RematchAll | MCMatchFeature::McoHandOn | MCMatchFeature::FromMenus |
                   MCMatchFeature::HitsInOrder | MCMatchFeature::CoopChanges | MCMatchFeature::TeamsBySlots |
                   MCMatchFeature::CoopLances | MCMatchFeature::CoopRoster | MCMatchFeature::CoopTrades |
                   MCMatchFeature::UnitStrikes));
    CHECK_EQ(MCNeedsWords(MCMatchFeature::WeatherPlay | (1u << 30)), std::string("WeatherPlay"));
    CHECK(MCNeedsWords(0).empty());
    CHECK((MCMatchNeedsOf("weatherplay NIGHTLIGHTS").Features == environment));

    CHECK_EQ(MCFeaturesHad(0, MCMatchRule::Supported), environment);
    CHECK_EQ(MCFeaturesHad(0, MCMatchRule::WeatherPlay), MCMatchFeature::WeatherPlay);
    CHECK_EQ(MCFeaturesHad(MCMatchFeature::ManyTurrets, MCMatchRule::NightLights),
             MCMatchFeature::ManyTurrets | MCMatchFeature::NightLights);
    CHECK_EQ(MCFeaturesHad(MCMatchFeature::ManyTurrets, MCMatchRule::MechBraking), MCMatchFeature::ManyTurrets);
    CHECK_EQ(MCFeaturesHad(0, 0), 0u);
}

/// <summary>
/// Port: in a match, the weather and time of day its host chose are shown over the mission's own and over a player's
/// own RAIN, SNOW, DUSK or NIGHT for every mission; a player's HD weather or HD lighting off still shows the original's
/// clear day. Outside a match (none chosen) the player's and the mission's are shown as before.
/// </summary>
TEST_CASE("network: a match's weather and time of day are shown over the mission's and the player's own")
{
    const int weatherWas = GHdWeather;
    const int lightingWas = GHdLighting;
    MCWeather::SetMissionWeather(MCWeatherKind::Rain);
    MCSceneLights::SetMissionTime(MCTimeOfDay::Dusk);

    MCWeather::SetMatchWeather(MCWeatherKind::Blizzard);
    MCSceneLights::SetMatchTime(MCTimeOfDay::Night);

    for (const int setting : {HdWeatherOn, HdWeatherDownpour, HdWeatherLightSnow})
    {
        GHdWeather = setting;
        CHECK(MCWeather::Shown() == MCWeatherKind::Blizzard);
    }

    for (const int setting : {HdLightingOn, HdLightingDusk})
    {
        GHdLighting = setting;
        CHECK(MCSceneLights::TimeOfDay() == MCTimeOfDay::Night);
    }

    GHdWeather = HdWeatherOff;
    GHdLighting = HdLightingOff;
    CHECK(MCWeather::Shown() == MCWeatherKind::Clear);
    CHECK(MCSceneLights::TimeOfDay() == MCTimeOfDay::Day);

    MCWeather::SetMatchWeather(std::nullopt);
    MCSceneLights::SetMatchTime(std::nullopt);
    GHdWeather = HdWeatherOn;
    GHdLighting = HdLightingOn;
    CHECK(MCWeather::Shown() == MCWeatherKind::Rain);
    CHECK(MCSceneLights::TimeOfDay() == MCTimeOfDay::Dusk);
    GHdWeather = HdWeatherSnow;
    GHdLighting = HdLightingNight;
    CHECK(MCWeather::Shown() == MCWeatherKind::Snow);
    CHECK(MCSceneLights::TimeOfDay() == MCTimeOfDay::Night);

    GHdWeather = weatherWas;
    GHdLighting = lightingWas;
    MCWeather::SetMissionWeather(MCWeatherKind::Clear);
    MCSceneLights::SetMissionTime(MCTimeOfDay::Day);
}

namespace
{
    /// <summary>The retail game's folders (its SYSTEM.CFG's), set for the scope's lifetime.</summary>
    class RetailPaths
    {
    public:
        RetailPaths()
        {
            for (size_t i = 0; i < Paths.size(); i++)
            {
                _Saved[i] = std::exchange(Paths[i].get(), std::string(Retail[i]));
            }
        }

        ~RetailPaths()
        {
            for (size_t i = 0; i < Paths.size(); i++)
            {
                Paths[i].get() = std::move(_Saved[i]);
            }
        }

        RetailPaths(const RetailPaths&) = delete;
        RetailPaths& operator=(const RetailPaths&) = delete;

    private:
        static constexpr size_t Count = 7;
        inline static const std::array<std::reference_wrapper<std::string>, Count> Paths = {
            ObjectPath, MissionPath, WarriorPath, ProfilePath, TerrainPath, ShapesPath, SavePath};
        static constexpr std::array<std::string_view, Count> Retail = {"data\\objects\\",
                                                                       "data\\missions\\",
                                                                       "data\\missions\\warriors\\",
                                                                       "data\\missions\\profiles\\",
                                                                       "data\\terrain\\",
                                                                       "data\\sprites\\",
                                                                       "data\\savegame\\"};
        std::array<std::string, Count> _Saved;
    };

    /// <summary>The small game's mission file (DataGame).</summary>
    constexpr std::string_view DataMission = "data\\savegame\\TEST.MPK";

    /// <summary>
    /// A small game's data, as the retail game lays it out: every match's gameplay files, a mission's (its scenario,
    /// script, an include and its map) and what doesn't count (art, a map picture, another mission's script and map, a
    /// mech's pictures, a backup): game path and contents.
    /// </summary>
    constexpr std::array<std::pair<std::string_view, std::string_view>, 23> DataGameFiles = {{
        {"data\\missions\\gamesys.fit", "FITini\n[General]\nf MaxVisualRange = 600.0\nFITend\n"},
        {"data\\objects\\compbas.csv", "1,Medium Laser,3\n"},
        {"data\\objects\\object2.pak", "objects"},
        {"data\\missions\\warriors\\pbrain.abl", "module pbrain;\n#include_ \"UnitConst.abi\"\n"},
        {"data\\missions\\warriors\\UnitConst.abi", "const\n"},
        {"data\\missions\\warriors\\pbrain.bak", "an old brain"},
        {"data\\missions\\profiles\\PM100100.fit", "FITini\nFITend\n"},
        {"data\\missions\\orders.abx", "library orders;\n#include_ \"OConst.abi\"\n"},
        {"data\\missions\\OConst.abi", "const\n"},
        {"data\\missions\\purchase.fit", "FITini\n[PilotCosts]\nl Green = 1\nFITend\n"},
        {"data\\missions\\mp0703.fit", "FITini\n[TerrainSystem]\nst TerrainFileName = \"mp0703\"\n"
                                       "[Script]\nst ScenarioScript = \"mp0703\"\nFITend\n"},
        {"data\\missions\\mp0703.abl", "module mp0703;\n#include_ \"MP7_3VAR.ABI\"\n"
                                       "// #include_ \"gone.abi\"\n/* #include \"gone2.abi\" */\n"},
        {"data\\missions\\MP7_3VAR.ABI", "var\n"},
        {"data\\missions\\other.abl", "module other;\n"},
        {"data\\terrain\\mp0703.dat", "cells"},
        {"data\\terrain\\mp0703.elv", "heights"},
        {"data\\terrain\\mp0703.tga", "a picture"},
        {"data\\terrain\\mp0703.log.tga", "the briefing's picture"},
        {"data\\terrain\\mp0704.dat", "another map"},
        {"data\\sprites\\cm.hsp", "hot spots"},
        {"data\\sprites\\cm.inf", "FITini\nFITend\n"},
        {"data\\sprites\\legs.pak", "legs"},
        {"data\\art\\button.tga", "a button"},
    }};

    /// <summary>
    /// The small game's mission file, written where the game writes (the current context's files): packet 0 its
    /// settings (no PurchaseInfo block: the "purchase" list), as the game writes it.
    /// </summary>
    void WriteDataMission()
    {
        MCPacketFile mission;
        REQUIRE_EQ(mission.Create(DataMission), 0);
        mission.Reserve(1);
        constexpr std::string_view Settings = "FITini\n[General]\nst PurchaseFile=\"netpur\"\n"
                                              "[Multiplayer]\nst MissionName=\"mp0703\"\nFITend\n";
        mission.WritePacket(0, std::span(reinterpret_cast<const uint8_t*>(Settings.data()), Settings.size()),
                            MCPacketStorage::Raw);
        mission.Close();
    }

    /// <summary>The small game's data (<see cref="DataGameFiles"/>, <see cref="WriteDataMission"/>) in memory.</summary>
    void AddDataGame(MCMemoryFileSource& files)
    {
        for (const auto& [path, contents] : DataGameFiles)
        {
            files.AddFile(path, contents);
        }

        WriteDataMission();
    }

    /// <summary>The bytes of <paramref name="text"/>.</summary>
    std::vector<uint8_t> Bytes(std::string_view text)
    {
        return {text.begin(), text.end()};
    }

    /// <summary>
    /// The small game's (DataGame) mission's hash, in a context of its own (nothing kept from another, no archives),
    /// with <paramref name="loose"/> (path, contents) in the user folder over the install's.
    /// </summary>
    uint32_t DataGameHash(std::initializer_list<std::pair<std::string_view, std::string_view>> loose = {},
                          MCDataHashVersion version = MCDataHashVersion::V3)
    {
        MCTestContextScope scope;
        MCMemoryFileSource& files = scope.Context().SetFiles(std::make_unique<MCMemoryFileSource>());
        scope.Context().SetFastFiles(std::make_unique<MCFastFileSet>());
        AddDataGame(files);

        for (const auto& [path, contents] : loose)
        {
            files.AddUserFile(path, Bytes(contents));
        }

        return MCMissionDataHash(DataMission, version);
    }
}

/// <summary>
/// Port: a game's file report carries the hash of the mission's and every match's gameplay data as the game finds
/// them (network/MCGameDataHash.h): the mission's file, purchase list, the shop's lists, scenario, script and what it
/// includes, its map
/// but its pictures; the objects', pilots' and profiles' folders, the game system, the ABL libraries and what they
/// include, the mechs' shape data. A loose file of the player's own over a gameplay file changes it; one over the art,
/// a map's picture (or its Redux HD copy, which the map editor draws), another mission's script, a mech's pictures or a
/// backup doesn't. Without the mission file it is 0,
/// as the original's report; it is never 0 otherwise.
/// </summary>
TEST_CASE("network: the game data's hash changes with a gameplay file's loose override, not with an art file")
{
    const RetailPaths paths;

    {
        MCTestContextScope scope;
        MCMemoryFileSource& files = scope.Context().SetFiles(std::make_unique<MCMemoryFileSource>());
        scope.Context().SetFastFiles(std::make_unique<MCFastFileSet>());
        AddDataGame(files);
        const std::vector<std::string> mission = MCMissionDataFiles(DataMission);
        CHECK((mission == std::vector<std::string>{"data\\missions\\clanpur.fit", "data\\missions\\ispur.fit",
                                                   "data\\missions\\mp0703.abl", "data\\missions\\mp0703.fit",
                                                   "data\\missions\\MP7_3VAR.ABI", "data\\missions\\purchase.fit",
                                                   std::string(DataMission), "data\\terrain\\mp0703.dat",
                                                   "data\\terrain\\mp0703.elv"}));
        const std::vector<std::string> shared = MCSharedDataFiles();
        CHECK((shared == std::vector<std::string>{
                             "data\\missions\\gamesys.fit", "data\\missions\\OConst.abi", "data\\missions\\orders.abx",
                             "data\\missions\\profiles\\PM100100.fit", "data\\missions\\warriors\\pbrain.abl",
                             "data\\missions\\warriors\\UnitConst.abi", "data\\objects\\compbas.csv",
                             "data\\objects\\object2.pak", "data\\sprites\\cm.hsp", "data\\sprites\\cm.inf"}));

        // Port-only (Redux HD): files held in memory have no time to tell they're the same by, so the part is hashed
        // again each time: a file changed later changes it.
        const uint64_t before = MCSharedDataHash();
        files.AddUserFile("data\\missions\\gamesys.fit", Bytes("FITini\nFITend\n"));
        CHECK(MCSharedDataHash() != before);
    }

    const uint32_t original = DataGameHash();
    CHECK(original != 0u);
    CHECK_EQ(DataGameHash(), original);

    for (const std::string_view gameplay :
         {"data\\missions\\gamesys.fit", "data\\objects\\compbas.csv", "data\\missions\\warriors\\UnitConst.abi",
          "data\\missions\\OConst.abi", "data\\missions\\MP7_3VAR.ABI", "data\\missions\\mp0703.fit",
          "data\\terrain\\mp0703.elv", "data\\missions\\purchase.fit", "data\\missions\\ispur.fit",
          "data\\missions\\clanpur.fit", "data\\sprites\\cm.hsp"})
    {
        MCTest::Scope scope(gameplay);
        CHECK(DataGameHash({{gameplay, "the player's own"}}) != original);
    }

    for (const std::string_view looks :
         {"data\\art\\button.tga", "data\\terrain\\mp0703.tga", "data\\terrain\\mp0703.log.tga",
          "data\\terrain\\mp0703.tga.hd", "data\\terrain\\mp0703.log.hd", "data\\missions\\other.abl",
          "data\\terrain\\mp0704.dat", "data\\sprites\\legs.pak", "data\\missions\\warriors\\pbrain.bak"})
    {
        MCTest::Scope scope(looks);
        CHECK_EQ(DataGameHash({{looks, "the player's own"}}), original);
    }

    // Port-only (Redux HD): version 2 (releases 9-13) counts a map's Redux HD pictures as its files, as those builds
    // do; without them, it is version 3's (the sets differ in nothing else here).
    CHECK_EQ(DataGameHash({}, MCDataHashVersion::V2), original);
    CHECK(DataGameHash({{"data\\terrain\\mp0703.tga.hd", "the player's own"}}, MCDataHashVersion::V2) != original);

    // A file the mission names but the game hasn't counts, as missing (here an include of its script's).
    constexpr std::string_view Script = "data\\missions\\mp0703.abl";
    constexpr std::string_view NewInclude = "data\\missions\\MP7_3NEW.ABI";
    constexpr std::string_view IncludesNew = "#include_ \"MP7_3NEW.ABI\"\n";
    CHECK(DataGameHash({{Script, IncludesNew}}) != DataGameHash({{Script, IncludesNew}, {NewInclude, "var\n"}}));

    // What a script includes is read as a script, whatever its ending, so what that includes counts too: here one of the
    // mission's, which includes itself as well, and one that is in the pilots' folder on its own account.
    constexpr std::string_view Deeper = "data\\missions\\deeper.inc";
    constexpr std::string_view IncludesDeeper = "#include \"data\\missions\\deeper.inc\"\n#include_ \"rules.fit\"\n";
    constexpr std::string_view IncludesRules = "#include_ \"rules.fit\"\n";

    for (const auto& [script, rules] :
         {std::pair(Script, "data\\missions\\rules.fit"),
          std::pair(std::string_view("data\\missions\\warriors\\pbrain.abl"), "data\\missions\\warriors\\rules.fit")})
    {
        MCTest::Scope included(rules);
        CHECK(DataGameHash({{script, IncludesRules}, {rules, IncludesDeeper}, {Deeper, "a = 1;\n"}}) !=
              DataGameHash({{script, IncludesRules}, {rules, IncludesDeeper}, {Deeper, "a = 2;\n"}}));
    }

    MCTestContextScope scope;
    scope.Context().SetFiles(std::make_unique<MCMemoryFileSource>());
    scope.Context().SetFastFiles(std::make_unique<MCFastFileSet>());
    CHECK_EQ(MCMissionDataHash(DataMission), 0u);
}

namespace
{
    /// <summary>Writes <paramref name="contents"/> to game path <paramref name="gamePath"/> under <paramref name="root"/>.</summary>
    void WriteUnder(const std::filesystem::path& root, std::string_view gamePath, std::string_view contents)
    {
        std::string relative(gamePath);
        std::ranges::replace(relative, '\\', '/');
        const std::filesystem::path path = root / MCFileSystem::FromUtf8(relative);
        std::filesystem::create_directories(path.parent_path());
        std::ofstream(path, std::ios::binary).write(contents.data(), static_cast<std::streamsize>(contents.size()));
    }

    /// <summary>
    /// Port-only (Redux HD): the small game's data (<see cref="DataGameFiles"/>, <see cref="WriteDataMission"/>) on disk,
    /// in a context of its own (nothing kept from another, no archives), so its parts are kept by their files' stamps.
    /// </summary>
    struct MCDiskDataGame
    {
        MCDiskDataGame()
        {
            Scope.Context().SetFiles(std::make_unique<MCDiskFileSource>());
            Scope.Context().SetFastFiles(std::make_unique<MCFastFileSet>());
            MCFileSystem::SetGameRoot(Game.Path());
            MCFileSystem::SetUserRoot(User.Path());

            for (const auto& [path, contents] : DataGameFiles)
            {
                WriteUnder(Game.Path(), path, contents);
            }

            WriteDataMission();
        }

        MCScratchFolder Game{"mc-data-hash", "game"};
        MCScratchFolder User{"mc-data-hash", "user"};
        MCTestContextScope Scope;
    };
}

/// <summary>
/// Port-only (Redux HD): each part of the game data's hash is kept while its files' sizes and times are the same
/// (network/MCGameDataHash.h), so a check again reads nothing; a loose file written again is read again, its hash
/// changing with its contents. A report is worked out a slice at a time (a guest's: MCMultiPlayer::OweFileReport),
/// the same as the whole hash.
/// </summary>
TEST_CASE("network: the game data's hash is kept while its files' sizes and times are the same, a slice at a time")
{
    const RetailPaths paths;
    const MCDiskDataGame dataGame;
    const MCScratchFolder& game = dataGame.Game;
    const MCScratchFolder& user = dataGame.User;

    // A slice at a time: one file a step, given no time.
    MCDataHashJob sliced(DataMission);
    std::optional<MCDataHashes> report;
    int32_t steps = 0;

    while (!(report = sliced.Step(std::chrono::steady_clock::duration::zero())).has_value())
    {
        steps++;
    }

    CHECK(steps > 1);
    CHECK(sliced.FilesRead() > 0u);
    REQUIRE(report->V3 != 0u);
    REQUIRE(report->V2 != 0u);

    // Kept: the same report, nothing read.
    MCDataHashJob again(DataMission);
    CHECK_EQ(again.Finish(), *report);
    CHECK_EQ(again.FilesRead(), 0u);

    // A map's file written again, the same size: read again, a new report; its contents back, the first one again.
    constexpr std::string_view Heights = "data\\terrain\\mp0703.elv";
    const std::filesystem::path heights = game.Path() / "data" / "terrain" / "mp0703.elv";
    const std::filesystem::file_time_type written = std::filesystem::last_write_time(heights);
    WriteUnder(game.Path(), Heights, "HEIGHTS");
    std::filesystem::last_write_time(heights, written + std::chrono::seconds(1));
    MCDataHashJob changed(DataMission);
    const MCDataHashes changedReport = changed.Finish();
    CHECK(changedReport != *report);
    CHECK(changed.FilesRead() > 0u);

    WriteUnder(game.Path(), Heights, "heights");
    std::filesystem::last_write_time(heights, written + std::chrono::seconds(2));
    MCDataHashJob back(DataMission);
    CHECK_EQ(back.Finish(), *report);
    CHECK(back.FilesRead() > 0u);

    // A shared file the player puts over the install's in the user folder: every match's part is read again.
    WriteUnder(user.Path(), "data\\missions\\gamesys.fit", "FITini\nFITend\n");
    MCDataHashJob overridden(DataMission);
    CHECK(overridden.Finish() != *report);
    CHECK(overridden.FilesRead() > 0u);
}

/// <summary>
/// Port-only (Redux HD): every match's part worked out ahead (MCSharedDataHashJob: a game in a room, before any map is
/// picked) is kept, so a map's report then reads its map's files alone, and says what a report worked out whole does.
/// </summary>
TEST_CASE("network: every match's part of the hash worked out ahead leaves a map's report its own files to read")
{
    const RetailPaths paths;
    MCDataHashes whole;
    size_t wholeRead = 0;

    {
        const MCDiskDataGame dataGame;
        MCDataHashJob job(DataMission);
        whole = job.Finish();
        wholeRead = job.FilesRead();
    }

    const MCDiskDataGame dataGame;
    MCSharedDataHashJob warmUp;
    int32_t steps = 0;

    // A slice at a time: one file a step, given no time.
    while (!warmUp.Step(std::chrono::steady_clock::duration::zero()))
    {
        steps++;
    }

    CHECK(steps > 1);
    MCDataHashJob job(DataMission);
    CHECK_EQ(job.Finish(), whole);
    CHECK(job.FilesRead() > 0u);
    CHECK(job.FilesRead() + MCSharedDataFiles().size() <= wholeRead);
}

/// <summary>
/// Port-only (Redux HD): a game a launcher started works every match's part out whole in its load
/// (MCMultiPlayer::HashSharedDataNow), so its first map's report reads the map's files alone; asked again, nothing.
/// </summary>
TEST_CASE("network: a launcher's game works every match's part of the hash out whole, its first report its map's alone")
{
    const RetailPaths paths;
    size_t wholeRead = 0;

    {
        const MCDiskDataGame dataGame;
        MCDataHashJob job(DataMission);
        job.Finish();
        wholeRead = job.FilesRead();
    }

    const MCDiskDataGame dataGame;
    MCMultiPlayer game;
    game.HashSharedDataNow();
    game.HashSharedDataNow();
    MCDataHashJob job(DataMission);
    job.Finish();
    CHECK(job.FilesRead() > 0u);
    CHECK(job.FilesRead() + MCSharedDataFiles().size() <= wholeRead);
}

/// <summary>
/// Port-only (Redux HD): a sliced hash (a guest's report, the host's check) works a share of the frame before
/// (MCDataHashSlice), so it takes about as long at 30 Hz as at 240 Hz, where a millisecond a frame took eight times as
/// long: a quarter of the frame, a millisecond at least and 8 ms at most (a load's long frame).
/// </summary>
TEST_CASE("network: a sliced hash works a quarter of the frame, from a millisecond to 8 ms")
{
    using Clock = std::chrono::steady_clock;
    constexpr int32_t Quarter = 4;
    constexpr std::chrono::milliseconds Least{1};
    constexpr std::chrono::milliseconds Most{8};
    constexpr std::chrono::milliseconds LoadFrame{500};
    constexpr int32_t Hz500 = 500;
    constexpr int32_t Hz240 = 240;
    constexpr int32_t Hz60 = 60;
    constexpr int32_t Hz30 = 30;
    const auto frameAt = [](int32_t hertz)
    { return std::chrono::duration_cast<Clock::duration>(std::chrono::duration<double>(1.0 / hertz)); };

    CHECK(MCDataHashSlice(Clock::duration::zero()) == Least);
    CHECK(MCDataHashSlice(frameAt(Hz240)) == frameAt(Hz240) / Quarter);
    CHECK(MCDataHashSlice(frameAt(Hz60)) == frameAt(Hz60) / Quarter);
    CHECK(MCDataHashSlice(frameAt(Hz30)) == Most);
    CHECK(MCDataHashSlice(LoadFrame) == Most);
    CHECK(MCDataHashSlice(frameAt(Hz500)) == Least);
}

/// <summary>
/// Port-only (Redux HD): what a file report says of its game's data after the name (network/MCDataReport.h) reads back
/// as sent; one cut short, of a later layout or with a source that isn't one reads as none; a path no report may name
/// is left out; and the two games' files are held against each other.
/// </summary>
TEST_CASE("network: a file report's answer names the files that aren't the release's, and is read with care")
{
    const MCDataFileSaid bridges{
        .Path = "data\\terrain\\m0101.bdg", .From = MCDataFrom::Loose, .Length = 1040, .Hash = 0x99887766};
    const MCDataFileSaid system{
        .Path = "data\\missions\\gamesys.fit", .From = MCDataFrom::Release, .Length = 9000, .Hash = 0x0a1b2c3d};
    const MCDataFileSaid added{
        .Path = "data\\missions\\warriors\\new.fit", .From = MCDataFrom::Added, .Length = 7, .Hash = 0xffffffff};
    MCDataSaid data{.Release = 21,
                    .Copy = true,
                    .Shared = 0x1122334455667788,
                    .Mission = 0x99aabbccddeeff00,
                    .Files = {bridges, system, added}};

    const MCDataAnswer answer = MCDataAnswerOf(data, true);
    CHECK_EQ(answer.Others, 2u);
    CHECK((answer.Files == std::vector{bridges, added}));
    const std::vector<uint8_t> bytes = MCDataAnswerBytes(answer);
    CHECK(MCReadDataAnswer(bytes) == std::optional(answer));

    // A game without the copy: its stock archives' files are the release's as far as it knows.
    MCDataSaid noCopy = data;
    noCopy.Copy = false;
    noCopy.Files[0].From = MCDataFrom::Stock;
    CHECK((MCDataAnswerOf(noCopy, false).Files == std::vector{added}));

    // Cut anywhere, of a later layout, with a source past the last or more files than said: none.
    for (size_t length = 0; length < bytes.size(); length++)
    {
        CHECK(!MCReadDataAnswer(std::span(bytes).first(length)).has_value());
    }

    constexpr size_t LayoutAt = 1;
    constexpr size_t OthersAt = 23;
    constexpr size_t FirstFileAt = 28;
    const auto isReadWith = [&bytes](size_t at, uint8_t value)
    {
        std::vector<uint8_t> changed = bytes;
        changed.at(at) = value;
        return MCReadDataAnswer(changed).has_value();
    };

    CHECK(isReadWith(OthersAt, 3));
    CHECK(!isReadWith(0, 0));
    CHECK(!isReadWith(LayoutAt, 2));
    CHECK(!isReadWith(OthersAt, 1));
    CHECK(!isReadWith(FirstFileAt, 6));

    // A path that could be one on a computer, or draw something: left out, and still counted.
    for (const std::string_view path : {"C:\\Users\\Pat\\data\\a.fit", "data\\<b>.fit", "data\\a\nb.fit",
                                        "data\\..\\..\\Users\\Pat\\a.fit", "data\\", ""})
    {
        CHECK(!MCDataPathSayable(path));
        MCDataAnswer forged = answer;
        forged.Files[0].Path = path;
        const std::optional<MCDataAnswer> read = MCReadDataAnswer(MCDataAnswerBytes(forged));
        REQUIRE(read.has_value());
        CHECK((read->Files == std::vector{added}));
        CHECK(!read->SaysAll());
    }

    CHECK(MCDataPathSayable("DATA\\terrain\\my map (2).fit"));
    CHECK(!MCDataPathSayable("data\\" + std::string(92, 'x')));

    // What the project hears: a file of the release's or of its map by name, another's folder and kind alone.
    const auto reported = [](std::string_view path)
    {
        return MCDataPathReported(
            path, [](const std::string& known)
            { return known == "data\\terrain\\m0101.fit" || known == "data\\objects\\compbas.csv"; });
    };

    CHECK_EQ(reported("data\\objects\\compbas.csv"), std::string("data\\objects\\compbas.csv"));
    CHECK_EQ(reported("data\\terrain\\m0101.new"), std::string("data\\terrain\\m0101.new"));
    CHECK_EQ(reported("data\\terrain\\pats map.fit"), std::string("data\\terrain\\*.fit"));
    CHECK_EQ(reported("data\\terrain\\m0101.pat.fit"), std::string("data\\terrain\\*.fit"));
    CHECK_EQ(reported("data\\objects\\pats copy"), std::string("data\\objects\\*"));

    // As many files as fit a message, with the report's own bytes and the longest name before them.
    constexpr size_t LongestName = 96;
    CHECK(sizeof(MCMPFileNameMessage) + LongestName + 1 + MCDataAnswerMostBytes <= MCMultiPlayer::MaxWireMessage);
    constexpr size_t FileBytes = 10;
    data.Files.assign(100, bridges);
    CHECK_EQ(MCDataAnswerOf(data, true).Files.size(),
             (MCDataAnswerMostBytes - FirstFileAt) / (FileBytes + bridges.Path.size()));
    CHECK_EQ(MCDataAnswerOf(data, true).Others, 100u);
    CHECK(MCReadDataAnswer(MCDataAnswerBytes(MCDataAnswerOf(data, true))) == std::optional(MCDataAnswerOf(data, true)));

    // Long names: as many as its bytes take, never more than the message holds.
    data.Files.assign(100, {.Path = "data\\" + std::string(91, 'x'), .From = MCDataFrom::Loose});
    const std::vector<uint8_t> longest = MCDataAnswerBytes(MCDataAnswerOf(data, true));
    CHECK(longest.size() <= MCDataAnswerMostBytes);
    CHECK(longest.size() > MCDataAnswerMostBytes - (FileBytes + LongestName));

    // Held against the host's: a file whose contents differ, one the host counts not at all, and one of the host's own.
    const auto paths = [](const std::vector<MCDataDifference>& differences)
    {
        std::vector<std::string> named;
        std::ranges::transform(differences, std::back_inserter(named), &MCDataDifference::Path);
        return named;
    };

    MCDataFileSaid hostBridges = bridges;
    hostBridges.Path = "DATA\\terrain\\M0101.bdg";
    hostBridges.From = MCDataFrom::Release;
    const MCDataFileSaid hostOwn{
        .Path = "data\\missions\\pbrain.abl", .From = MCDataFrom::Loose, .Length = 1, .Hash = 1};
    MCDataSaid host{.Release = 21, .Copy = true, .Files = {hostBridges, system, hostOwn}};
    CHECK((paths(MCDataDifferences(host, answer)) == std::vector{added.Path, hostOwn.Path}));
    host.Files[0].Length++;
    const std::vector<MCDataDifference> all = MCDataDifferences(host, answer);
    CHECK((paths(all) == std::vector{bridges.Path, added.Path, hostOwn.Path}));
    CHECK(all[0].Ours == std::optional(host.Files[0]));
    CHECK(all[0].Theirs == std::optional(bridges));
    CHECK(!all[1].Ours.has_value());
    CHECK(!all[2].Theirs.has_value());
    CHECK((paths(MCDataOthers(host)) == std::vector{hostOwn.Path}));

    // A file missing on one side is named when the other has it, and never when the other says nothing of it (the
    // scripts name some no game has); said after those there.
    const MCDataFileSaid nowhere{.Path = "data\\missions\\oconst.abi", .From = MCDataFrom::Missing};
    MCDataFileSaid lost = system;
    lost.From = MCDataFrom::Missing;
    const MCDataAnswer lacking = MCDataAnswerOf({.Release = 21, .Copy = true, .Files = {nowhere, lost, added}}, true);
    CHECK((lacking.Files == std::vector{added, nowhere, lost}));
    CHECK((paths(MCDataDifferences({.Release = 21, .Copy = true, .Files = {system}}, lacking)) ==
           std::vector{added.Path, system.Path}));
    CHECK((paths(MCDataDifferences({.Release = 21, .Copy = true, .Files = {system, nowhere, hostOwn}},
                                   MCDataAnswer{.Release = 21, .Copy = true})) == std::vector{hostOwn.Path}));

    // The host's own aren't told apart from the player's when the answer couldn't say every file, or without the copy.
    MCDataAnswer cut = answer;
    cut.Others = 40;
    CHECK((paths(MCDataDifferences(host, cut)) == std::vector{bridges.Path, added.Path}));
    host.Copy = false;
    CHECK((paths(MCDataDifferences(host, answer)) == std::vector{bridges.Path, added.Path}));
}

/// <summary>
/// Port: the host checks a player's file report against its own hash of the mission it asked about: from a build that
/// says it hashes its data (MCMatchRule::DataHashV2), the same hash has the same data, another differs; from a build that
/// doesn't (an older one, or one that said nothing), any report but 0 has the file, unchecked; 0 is no file from any. A
/// build hashing at version 1 alone (Redux HD's releases 2-8: other files) is unchecked too, never "differs".
/// Port-only (Redux HD): a build with version 3 (MCMatchRule::DataHashV3) is checked against the host's version 3, one
/// with version 2 alone (releases 9-13) against its version 2; a guest reports at the newest version its host says.
/// </summary>
TEST_CASE("network: the host checks a file report's hash only from a build that hashes its data")
{
    constexpr uint32_t OursV2 = 0x12345678;
    constexpr uint32_t OursV2Stock = 0x2468ace0;
    constexpr uint32_t OursV3 = 0x9abcdef0;
    constexpr uint32_t V2Only = MCMatchRule::Supported & ~MCMatchRule::DataHashV3;
    constexpr uint32_t NoHash = MCMatchRule::Supported & ~(MCMatchRule::DataHashV2 | MCMatchRule::DataHashV3);
    ClientGame client;
    MCMultiPlayer& game = *client.Game;
    game.AskedFileHash = {.V2 = OursV2, .V2Stock = OursV2Stock, .V3 = OursV3};
    const auto rulesMessage = [](uint32_t rules)
    {
        std::vector<uint8_t> message = Message(MCMPMessageType::PlayerRules, {0, 0, 0, 0, 0, 0});
        PutWord(message, rules);
        return message;
    };

    game.PlayerRules[9] = MCMatchRule::Supported;
    game.PlayerRules[10] = V2Only;
    game.PlayerRules[8] = NoHash;
    game.PlayerRules[6] = NoHash | MCMatchRule::DataHash;
    CHECK(game.CheckFileReport(9, OursV3) == MCFileCheck::Same);
    CHECK(game.CheckFileReport(9, OursV2) == MCFileCheck::Differs);
    CHECK(game.CheckFileReport(9, 0) == MCFileCheck::Missing);
    CHECK(game.CheckFileReport(10, OursV2) == MCFileCheck::Same);
    CHECK(game.CheckFileReport(10, OursV2Stock) == MCFileCheck::Same);
    CHECK(game.CheckFileReport(10, OursV3) == MCFileCheck::Differs);
    CHECK(game.CheckFileReport(9, OursV2Stock) == MCFileCheck::Differs);
    CHECK(game.CheckFileReport(10, 0) == MCFileCheck::Missing);
    CHECK(game.CheckFileReport(8, OursV3 + 1) == MCFileCheck::Unchecked);
    CHECK(game.CheckFileReport(8, 0) == MCFileCheck::Missing);
    CHECK(game.CheckFileReport(7, OursV3) == MCFileCheck::Unchecked);
    CHECK(game.CheckFileReport(6, OursV3 + 1) == MCFileCheck::Unchecked);
    CHECK(game.CheckFileReport(6, 0) == MCFileCheck::Missing);
    CHECK((MCMatchRule::Supported & MCMatchRule::DataHash) == 0u);
    CHECK((MCMatchRule::Supported & MCMatchRule::DataHashV2) != 0u);
    CHECK((MCMatchRule::Supported & MCMatchRule::DataHashV3) != 0u);

    // What a guest reports to each as its host: the newest version its rules say; none for a build without the hash.
    CHECK(game.DataHashVersionOf(9) == std::optional(MCDataHashVersion::V3));
    CHECK(game.DataHashVersionOf(10) == std::optional(MCDataHashVersion::V2));
    CHECK(!game.DataHashVersionOf(8).has_value());
    CHECK(!game.DataHashVersionOf(7).has_value());
    // Version 2 as the host's release works it out: 0.8.2 says features and counts its Starbase's archive; 0.8.0 and
    // 0.8.1 say none.
    CHECK(game.ReportVersionFor(9) == MCDataHashVersion::V3);
    CHECK(game.ReportVersionFor(10) == MCDataHashVersion::V2Stock);
    CHECK(game.ReportVersionFor(8) == MCDataHashVersion::V2Stock);
    game.PlayerFeatures[10] = MCMatchFeature::ManyTurrets | MCMatchFeature::Renegades;
    CHECK(game.ReportVersionFor(10) == MCDataHashVersion::V2);

    // A player's rules message says it.
    game.PlayerRules.clear();
    Deliver(7, rulesMessage(MCMatchRule::DataHashV2));
    CHECK(game.CheckFileReport(7, OursV2) == MCFileCheck::Same);
    Deliver(7, rulesMessage(MCMatchRule::DataHashV2 | MCMatchRule::DataHashV3));
    CHECK(game.CheckFileReport(7, OursV3) == MCFileCheck::Same);
    CHECK(game.CheckFileReport(7, OursV2) == MCFileCheck::Differs);
}

/// <summary>
/// Port: the retail game's gameplay data are the files play reads, not its art: Arena's mission file, purchase list,
/// scenario, script and its includes, and its map's files but pictures; every match's: the game system, the objects,
/// pilots, profiles, libraries and the mechs' shape data, nothing from the art, sounds, tiles or sprites' pictures.
/// </summary>
TEST_CASE("network: the retail game's gameplay data are the files play reads, not its art")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    MCTestGame::OpenFastFiles();
    const RetailPaths paths;
    MCTestContextScope scope;
    const auto has = [](const std::vector<std::string>& files, std::string_view file)
    {
        return std::ranges::any_of(files, [file](const std::string& name) { return MCPort::StrICmp(name, file) == 0; });
    };

    const auto none = [](const std::vector<std::string>& files, std::string_view part)
    {
        return std::ranges::none_of(files,
                                    [part](const std::string& name)
                                    {
                                        std::string upper = name;
                                        std::ranges::transform(upper, upper.begin(), [](unsigned char c)
                                                               { return static_cast<char>(std::toupper(c)); });
                                        return upper.contains(part);
                                    });
    };

    const std::vector<std::string> mission = MCMissionDataFiles("data\\savegame\\ARENA.MPK");

    for (const std::string_view file :
         {"data\\savegame\\ARENA.MPK", "data\\missions\\purchase.fit", "data\\missions\\MP0703.FIT",
          "data\\missions\\MP0703.ABL", "data\\missions\\MP7_3VAR.ABI", "data\\missions\\MP7_3MP.ABI",
          "data\\missions\\misconst.abi", "data\\terrain\\mp0703.FIT", "data\\terrain\\mp0703.dat",
          "data\\terrain\\mp0703.ELV", "data\\terrain\\mp0703.gmm", "data\\terrain\\mp0703.OBJ",
          "data\\terrain\\mp0703.bdg", "data\\terrain\\mp0703.pre"})
    {
        MCTest::Scope fileScope(file);
        CHECK(has(mission, file));
    }

    CHECK(none(mission, ".TGA"));
    const std::vector<std::string> shared = MCSharedDataFiles();

    for (const std::string_view file :
         {"data\\missions\\gamesys.fit", "data\\objects\\compbas.csv", "data\\objects\\OBJECT2.PAK",
          "data\\objects\\allcomp.fit", "data\\missions\\orders.abx", "data\\missions\\OConst.abi",
          "data\\missions\\warriors\\pbrain.abl", "data\\missions\\warriors\\UBInit.abi",
          "data\\missions\\profiles\\PM100100.fit", "data\\sprites\\cm.hsp", "data\\sprites\\cm.inf"})
    {
        MCTest::Scope fileScope(file);
        CHECK(has(shared, file));
    }

    for (const std::string_view part :
         {"DATA\\ART\\", "DATA\\SOUND\\", "DATA\\TILES\\", "DATA\\SPRITES\\LEGS", ".SHP", ".BAK"})
    {
        MCTest::Scope partScope(part);
        CHECK(none(shared, part));
    }

    CHECK(MCMissionDataHash("data\\savegame\\ARENA.MPK") != 0u);
    CHECK(MCMissionDataHash("data\\savegame\\ARENA.MPK") != MCMissionDataHash("data\\savegame\\FORT.MPK"));
}

namespace
{
    /// <summary>
    /// A mover whose control the test can watch (TakeOverMovers gives it the server's), with no pilot (one needs its
    /// unit in a mission to clear its orders).
    /// </summary>
    class ControlledMover : public FakeMover
    {
    public:
        int32_t SetControl(uint32_t controlType, uint32_t controlData, int32_t) override
        {
            Controls(controlType);
            Data(controlData);
            return 0;
        }

        std::shared_ptr<MCMechWarrior> GetPilot() override { return nullptr; }

        MCMock::Calls<uint32_t> Controls;
        MCMock::Calls<uint32_t> Data;
    };

    /// <summary>The control type of a unit the server runs (MCMover::SetControl's).</summary>
    constexpr uint32_t ServerControl = 2;
    /// <summary>The control data an Elemental takes, and no other unit (MCElemental::SetControl).</summary>
    constexpr uint32_t ElementalData = 3;

    /// <summary>Pumps <paramref name="machines"/>' session managers until <paramref name="done"/> (at most four seconds).</summary>
    bool ExchangeAmong(std::initializer_list<std::reference_wrapper<MCSessionManager>> machines,
                       const std::function<bool()>& done)
    {
        constexpr int32_t rounds = 800;
        constexpr uint32_t roundMs = 5;

        for (int32_t round = 0; round < rounds; round++)
        {
            for (MCSessionManager& machine : machines)
            {
                machine.ProcessMessages();
            }

            if (done())
            {
                return true;
            }

            SDL_Delay(roundMs);
        }

        return false;
    }

    /// <summary>Has <paramref name="joiner"/> join the session at <paramref name="address"/> that <paramref name="host"/> hosts.</summary>
    bool JoinRolling(MCSessionManager& joiner, MCSessionManager& host, std::string_view address, std::string_view name)
    {
        constexpr int32_t looks = 40;
        joiner.ConnectTcp(address);
        std::shared_ptr<MCFidpSession> found;

        for (int32_t look = 0; look < looks && found == nullptr; look++)
        {
            const auto sessions = joiner.GetSessions();
            found = sessions.has_value() && !sessions->empty() ? sessions->front() : nullptr;
            host.DirectPlay->Pump();
            SDL_Delay(5);
        }

        if (found == nullptr)
        {
            return false;
        }

        std::atomic<bool> stop = false;
        std::thread pumper(
            [&]
            {
                while (!stop)
                {
                    host.DirectPlay->Pump();
                    SDL_Delay(1);
                }
            });
        const int32_t joined = joiner.JoinSession(found->SessionDesc.guidInstance, name);
        stop = true;
        pumper.join();
        return joined == 0;
    }

    /// <summary>
    /// <paramref name="bob"/> hosts a battle at <paramref name="address"/>, and <paramref name="first"/> (ANN), who takes
    /// it over as he goes, then <paramref name="second"/> (CAT) join it: all numbered, each known to all.
    /// </summary>
    void JoinInTurn(MCSessionManager& bob, std::string_view address, MCSessionManager& first, MCSessionManager& second)
    {
        bob.ConnectTcp(address);
        MCFidpSession hosted(MultiPlayerAppGuid);
        hosted.SetName("Battle");
        REQUIRE_EQ(bob.HostSession(hosted, "BOB"), 0);
        REQUIRE(JoinRolling(first, bob, address, "ANN"));
        REQUIRE(ExchangeAmong({bob, first}, [&] { return first.HasPlayerNumber; }));
        REQUIRE(JoinRolling(second, bob, address, "CAT"));
        REQUIRE(ExchangeAmong(
            {bob, first, second},
            [&] { return second.HasPlayerNumber && first.Players.size() == 3 && second.Players.size() == 3; }));
    }
}

/// <summary>
/// Port-only (Redux HD): the host's game gone mid-match (its machine off), the session rolls over to Ann's machine, the
/// earliest joined (SPEC-host-rollover.md), and Ann's game serves the match: it is the server, and every unit, which it
/// holds as the old server's updates left it, is its to run (the original's TakeOverMovers), and its updates to the
/// guests run on from then (OB-194); Cat's orders go to it through the session's new hub.
/// </summary>
TEST_CASE(
    "network: the host's game gone mid-match, the game its session rolls over to runs every unit and takes orders")
{
    MCTestContextScope scope;
    scope.Context().SetNet(std::make_unique<MCLoopbackTransport>());
    scope.Context().SetScenario(std::make_unique<MCScenario>());
    MCMultiPlayer& game = InstallGame(scope);
    REQUIRE_EQ(game.Start(), 0);
    MCSessionManager& ann = *game.SessionManager;
    constexpr std::string_view address = "127.0.0.1:28968";
    std::optional<MCSessionManager> bob(std::in_place, MultiPlayerAppGuid);
    bob->ConnectTcp(address);
    MCFidpSession hosted(MultiPlayerAppGuid);
    hosted.SetName("Rolling battle");
    REQUIRE_EQ(bob->HostSession(hosted, "BOB"), 0);
    MCSessionManager cat(MultiPlayerAppGuid);
    REQUIRE(JoinRolling(ann, *bob, address, "ANN"));
    REQUIRE(ExchangeAmong({*bob, ann}, [&] { return ann.HasPlayerNumber; }));
    REQUIRE(JoinRolling(cat, *bob, address, "CAT"));
    REQUIRE(ExchangeAmong({*bob, ann, cat},
                          [&] { return cat.HasPlayerNumber && ann.Players.size() == 3 && cat.Players.size() == 3; }));

    // In the match, BOB's game the server: Ann's game holds the units as the server's updates leave them.
    // Four as Ann's game counts them: a launcher's match ends with two left.
    NumLanPlayers = 4;
    game.InMission = true;
    game.ServerID = bob->MyPlayerID;
    game.HostID = bob->MyPlayerID;
    const auto annsMech = std::make_shared<ControlledMover>();
    const auto catsMech = std::make_shared<ControlledMover>();
    const auto elemental = std::make_shared<ControlledMover>();
    elemental->ObjectClass = MCObjectClass::Elemental;
    game.AddToMoverRoster(annsMech);
    game.AddToMoverRoster(catsMech);
    game.AddToMoverRoster(elemental);
    std::vector<std::pair<uint32_t, uint16_t>> served;
    ann.ApplicationCallback = [&](MCFidpMessage& msg)
    {
        served.emplace_back(msg.FromID, static_cast<uint16_t>(msg.Type()));
        MultiPlayerApplicationCallback(msg);
    };

    // Port fix (Redux HD): Ann's game a launcher's, which as a guest said it takes REMATCH for every player: the host now,
    // it tells Cat's it doesn't, its match having none (Cat was offered one that never came).
    struct LauncherScope
    {
        ~LauncherScope() { LaunchedFromLobby = false; }
    } const back;

    LaunchedFromLobby = true;
    std::map<uint32_t, uint32_t> told;
    cat.ApplicationCallback = [&](MCFidpMessage& msg)
    {
        if (msg.Type() == static_cast<uint16_t>(MCMPMessageType::PlayersRules))
        {
            const auto said = ReadLinkupMessage<MCMPPlayersFeaturesMessage>(std::as_const(msg).Buffer());

            for (size_t at = 0; at < said.Count; ++at)
            {
                told[said.Players[at].PlayerId] = said.Features[at];
            }
        }
    };

    // Ten minutes into the match (the scenario's clock, put back after).
    constexpr float tenMinutes = 600.0f;

    struct ClockScope
    {
        float Saved = ScenarioTime;
        ~ClockScope() { ScenarioTime = Saved; }
    } clock;

    ScenarioTime = tenMinutes;
    bob.reset();
    REQUIRE(ExchangeAmong({ann, cat}, [&] { return game.IsServer && cat.ServerID == ann.MyPlayerID; }));
    CHECK(ann.IsHost);
    CHECK_EQ(game.ServerID, ann.MyPlayerID);
    CHECK_EQ(game.HostID, ann.MyPlayerID);
    CHECK_CALLED_WITH(annsMech->Controls, ServerControl);
    CHECK_CALLED_WITH(catsMech->Controls, ServerControl);
    // Port fix (Redux HD): a computer's Elemental takes its own control data: any other's ended the game.
    CHECK_CALLED_WITH(elemental->Data, ElementalData);
    // Its updates run on from now, not from the match's start (one a frame until they caught up: OB-194).
    CHECK(game.NextMoverUpdateTime >= tenMinutes);
    CHECK(game.NextTurretUpdateTime >= tenMinutes);
    CHECK(game.NextWorldStateUpdateTime >= tenMinutes);

    REQUIRE(ExchangeAmong({ann, cat}, [&] { return told.contains(ann.MyPlayerID); }));
    CHECK_EQ(told[ann.MyPlayerID] & MCMatchFeature::RematchAll, 0U);

    // Cat's order (here for a unit no commander has: the game drops it after reading it) reaches the new server.
    MCMPPlayerOrderMessage order{};
    order.Header = GuaranteedHeader(MCMPMessageType::PlayerOrder);
    order.CheckInId = static_cast<int8_t>(cat.MyPlayer()->PlayerNumber);
    cat.SendMessageToServerGuaranteed(LinkupBytes(order));
    CHECK(ExchangeAmong({ann, cat},
                        [&]
                        {
                            return std::ranges::contains(
                                served, std::pair(cat.MyPlayerID, static_cast<uint16_t>(MCMPMessageType::PlayerOrder)));
                        }));
    NumLanPlayers = 1;
}

/// <summary>
/// Port-only (Redux HD): the host's game gone as it starts the battle, its start heard by one player and not by the other,
/// who still waits for it. This game, in the battle, takes the match over: it answers the other's check-in with the start.
/// Or the other does, and waits for every player's check-in: this game says it's loaded. Not later in a battle, when every
/// player has long started; nor once a short match is over, its results up. Red before: neither was said, and the one
/// waiting waited for good; and the results' check-in started the battle again for everyone.
/// </summary>
TEST_CASE("network: the host's game gone as the battle starts, a player already in it has the other start too")
{
    struct BattleScope
    {
        float Time = ScenarioTime;
        int Results = EventsToMissionResultsScreen;

        ~BattleScope()
        {
            ScenarioTime = Time;
            EventsToMissionResultsScreen = Results;
        }
    } const battle;

    constexpr float JustStarted = 30.0f;
    constexpr float LongStarted = 600.0f;
    // The passes in which what one says at once has surely come (in this process).
    constexpr int32_t PassesToHear = 40;

    for (const bool takesOver : {true, false})
    {
        for (const float started : {JustStarted, LongStarted})
        {
            MCTestContextScope scope;
            scope.Context().SetNet(std::make_unique<MCLoopbackTransport>());
            scope.Context().SetScenario(std::make_unique<MCScenario>());
            MCMultiPlayer& game = InstallGame(scope);
            REQUIRE_EQ(game.Start(), 0);
            MCSessionManager& mine = *game.SessionManager;
            std::optional<MCSessionManager> bob(std::in_place, MultiPlayerAppGuid);
            MCSessionManager other(MultiPlayerAppGuid);
            // The earliest joined takes over.
            MCSessionManager& first = takesOver ? mine : other;
            MCSessionManager& second = takesOver ? other : mine;
            JoinInTurn(*bob, "127.0.0.1:28976", first, second);
            std::vector<uint16_t> heard;
            other.ApplicationCallback = [&heard](MCFidpMessage& msg)
            { heard.push_back(static_cast<uint16_t>(msg.Type())); };
            mine.ApplicationCallback = [](MCFidpMessage& msg) { MultiPlayerApplicationCallback(msg); };

            NumLanPlayers = 3;
            game.InLogistics = true;
            game.InMission = true;
            game.ServerID = bob->MyPlayerID;
            game.HostID = bob->MyPlayerID;
            game.CheckInId = mine.MyPlayer()->PlayerNumber;
            ScenarioTime = started;
            bob.reset();
            REQUIRE(ExchangeAmong({mine, other}, [&]
                                  { return game.ServerID == first.MyPlayerID && other.ServerID == first.MyPlayerID; }));

            // The other, waiting for the start, checks in with the game that took over, as every build's does.
            const auto checkIn = [&other]
            {
                MCMPPlayerCheckInMessage message{};
                message.Header = GuaranteedHeader(MCMPMessageType::PlayerCheckIn);
                message.CheckInId = static_cast<int8_t>(other.MyPlayer()->PlayerNumber);
                other.SendMessageToServerGuaranteed(LinkupBytes(message));
            };

            if (takesOver)
            {
                checkIn();
            }

            const auto wanted =
                static_cast<uint16_t>(takesOver ? MCMPMessageType::StartScenario : MCMPMessageType::PlayerCheckIn);
            const auto timesHeard = [&]
            {
                int32_t passes = 0;
                REQUIRE(ExchangeAmong({mine, other}, [&] { return ++passes > PassesToHear; }));
                return std::ranges::count(heard, wanted);
            };

            CHECK_EQ(timesHeard(), started == JustStarted ? 1 : 0);

            if (takesOver && started == JustStarted)
            {
                EventsToMissionResultsScreen = 1;
                checkIn();
                CHECK_EQ(timesHeard(), 1);
                EventsToMissionResultsScreen = 0;
            }

            CHECK(game.InMission);
            NumLanPlayers = 1;
        }
    }
}

/// <summary>
/// Port fix (Redux HD): the match's host gone as it sent the word to load, which reached this game, the next host, and not
/// CAT's, still planning: this game says it again. To a build that takes the second for the same one alone: an earlier
/// one that has it would load twice. Heard again here once it's had, it changes nothing: who has loaded stays known. Red
/// before: nobody said it again, and this game waited at LOADING for CAT for good.
/// </summary>
TEST_CASE("network: the host gone as it sends the word to load, the next one tells a player still planning")
{
    // The passes in which what one says at once has surely come (in this process).
    constexpr int32_t PassesToHear = 40;

    for (const uint32_t catHas : {MCMatchFeature::Supported, 0u})
    {
        const MCTest::Scope build(catHas != 0 ? "this build's" : "an earlier build's");
        MCTestContextScope scope;
        scope.Context().SetNet(std::make_unique<MCLoopbackTransport>());
        MCMultiPlayer& game = InstallGame(scope);
        REQUIRE_EQ(game.Start(), 0);
        MCSessionManager& mine = *game.SessionManager;
        std::optional<MCSessionManager> bob(std::in_place, MultiPlayerAppGuid);
        MCSessionManager cat(MultiPlayerAppGuid);
        JoinInTurn(*bob, "127.0.0.1:28137", mine, cat);
        std::vector<uint16_t> heard;
        cat.ApplicationCallback = [&heard](MCFidpMessage& msg) { heard.push_back(static_cast<uint16_t>(msg.Type())); };
        mine.ApplicationCallback = [](MCFidpMessage& msg) { MultiPlayerApplicationCallback(msg); };

        NumLanPlayers = 3;
        game.InLogistics = true;
        game.PrepareScenarioReceived = true;
        game.ServerID = bob->MyPlayerID;
        game.HostID = bob->MyPlayerID;
        game.CheckInId = mine.MyPlayer()->PlayerNumber;
        game.LearnFeatures(cat.MyPlayerID, catHas, "the test");

        // The old host's word a second time, CAT's game loaded meanwhile.
        const size_t catsPlace = static_cast<size_t>(cat.MyPlayer()->PlayerNumber);
        game.PlayerCheckedIn[catsPlace] = static_cast<int32_t>(cat.MyPlayerID);
        MCMPLongMessage again{};
        again.Header = GuaranteedHeader(MCMPMessageType::PrepareScenario);
        bob->SendMessageToPlayerGuaranteed(mine.MyPlayerID, LinkupBytes(again), true);
        int32_t passes = 0;
        REQUIRE(ExchangeAmong({*bob, mine, cat}, [&] { return ++passes > PassesToHear; }));
        CHECK_EQ(game.PlayerCheckedIn[catsPlace], static_cast<int32_t>(cat.MyPlayerID));
        game.PlayerCheckedIn.fill(0);

        bob.reset();
        REQUIRE(ExchangeAmong({mine, cat}, [&] { return game.IsServer && cat.ServerID == mine.MyPlayerID; }));
        passes = 0;
        REQUIRE(ExchangeAmong({mine, cat}, [&] { return ++passes > PassesToHear; }));
        CHECK_EQ(std::ranges::count(heard, static_cast<uint16_t>(MCMPMessageType::PrepareScenario)),
                 catHas != 0 ? 1 : 0);
        CHECK(game.PrepareScenarioReceived);
        // Its own load to come, it isn't counted as loaded: CAT's done first would start the battle without it.
        CHECK(!std::ranges::contains(game.PlayerCheckedIn, static_cast<int32_t>(mine.MyPlayerID)));
        NumLanPlayers = 1;
    }
}

/// <summary>
/// Port fix (Redux HD): the match's host gone while the battle loads, ANN's game the next: this one, a guest, tells it at
/// once that it's loaded only when it is; a load still to come says so as it ends. Red before: ANN's game counted it as
/// loaded, and could start the battle without it.
/// </summary>
TEST_CASE("network: the host gone as the battle loads, a guest says it's loaded to the next one only once it is")
{
    // The passes in which what one says at once has surely come (in this process).
    constexpr int32_t PassesToHear = 40;

    for (const bool loaded : {false, true})
    {
        const MCTest::Scope load(loaded ? "loaded" : "still to load");
        MCTestContextScope scope;
        scope.Context().SetNet(std::make_unique<MCLoopbackTransport>());
        scope.Context().SetScenario(loaded ? std::make_unique<MCScenario>() : nullptr);
        MCMultiPlayer& game = InstallGame(scope);
        REQUIRE_EQ(game.Start(), 0);
        MCSessionManager& mine = *game.SessionManager;
        std::optional<MCSessionManager> bob(std::in_place, MultiPlayerAppGuid);
        MCSessionManager ann(MultiPlayerAppGuid);
        JoinInTurn(*bob, "127.0.0.1:28666", ann, mine);
        std::vector<uint16_t> heard;
        ann.ApplicationCallback = [&heard](MCFidpMessage& msg) { heard.push_back(static_cast<uint16_t>(msg.Type())); };
        mine.ApplicationCallback = [](MCFidpMessage& msg) { MultiPlayerApplicationCallback(msg); };

        NumLanPlayers = 3;
        game.InLogistics = true;
        game.PrepareScenarioReceived = true;
        game.ServerID = bob->MyPlayerID;
        game.HostID = bob->MyPlayerID;
        game.CheckInId = mine.MyPlayer()->PlayerNumber;
        bob.reset();
        REQUIRE(ExchangeAmong({mine, ann},
                              [&] { return game.ServerID == ann.MyPlayerID && ann.ServerID == ann.MyPlayerID; }));
        int32_t passes = 0;
        REQUIRE(ExchangeAmong({mine, ann}, [&] { return ++passes > PassesToHear; }));
        CHECK_EQ(std::ranges::count(heard, static_cast<uint16_t>(MCMPMessageType::PlayerCheckIn)), loaded ? 1 : 0);
        CHECK(!game.IsServer);
        NumLanPlayers = 1;
    }
}

/// <summary>
/// Port fix (Redux HD): the match's host gone while the battle loads, the game that became the server holds the
/// players' units as another game's (its start file a guest's): it takes them over as the battle starts. A game that
/// loaded as the server, or is a guest still, takes none. Red before: no unit moved on any screen.
/// </summary>
TEST_CASE("network: a game that became the server as the battle loaded runs every unit from its start")
{
    class HeldByAnother : public MCControl
    {
    public:
        using MCControl::MCControl;
        uint32_t GetControlClass() override { return 3; }
    };

    const auto start = [](bool server, bool loadedAsGuest)
    {
        ClientGame client;
        MCMultiPlayer& game = *client.Game;
        game.InMission = false;
        game.PrepareScenarioReceived = true;
        game.IsServer = server;
        const auto mech = std::make_shared<ControlledMover>();

        if (loadedAsGuest)
        {
            mech->Control = std::make_unique<HeldByAnother>(mech);
        }

        game.AddToMoverRoster(mech);
        constexpr uint32_t Server = 7;
        game.ServerID = Server;
        MCMPStartScenarioMessage message{};
        message.Header = GuaranteedHeader(MCMPMessageType::StartScenario);
        Deliver(Server, LinkupBytes(message));
        CHECK(game.InMission);
        return mech->Controls.Count();
    };

    CHECK_EQ(start(true, true), size_t{1});
    CHECK_EQ(start(true, false), size_t{0});
    CHECK_EQ(start(false, true), size_t{0});
}

/// <summary>
/// Port fix (Redux HD): the match's server gone, the game that takes its place counts another player's orders on from
/// the last the old server told of, as that player's game does; its own units' go on as it counted them. It tells again
/// of every pilot who has ejected, where the match tells of them among the hits: the old server's word may not have
/// reached every game, and the mover update's flag is left alone there. Red before: it counted from 1, and no game that
/// had missed an ejection ever heard of it.
/// </summary>
TEST_CASE_ISOLATED("game: a match's new server counts a player's orders on, and tells again of who has ejected")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    REQUIRE(MCTestGame::StartMission(MCBusyBattle::StageSegment));
    // A unit another game runs, as a guest's game loads it, and a 'Mech's control data.
    constexpr uint32_t NetworkControl = 3;
    constexpr uint32_t MechData = 0xffffffff;
    constexpr int32_t LastTold = 41;
    constexpr int32_t OwnNext = LastTold + 3;
    const int32_t players = NumLanPlayers;
    std::array<std::shared_ptr<MCMover>, 3> units;

    for (size_t unit = 0; unit < units.size(); unit++)
    {
        units[unit] = GetMoverFromPartId(MCBusyBattle::PlayerPart + static_cast<int32_t>(unit));
        REQUIRE(units[unit] != nullptr);
        REQUIRE(units[unit]->GetPilot() != nullptr);
    }

    const auto& [out, another, own] = units;
    out->HandleEjection();
    REQUIRE(out->EjectOrderGiven != 0);

    for (const uint32_t features : {MCMatchFeature::HitsInOrder, 0u})
    {
        MCTest::Scope scope(features != 0 ? "every game takes them so" : "an older game there");
        const MCFeaturesInForce told(features);
        const auto game = std::make_shared<MCMultiPlayer>();
        MCGameContext::Current().SetMultiPlayer(game);
        REQUIRE_EQ(game->Start(), 0);
        NumLanPlayers = 2;
        game->InMission = true;

        for (const std::shared_ptr<MCMover>& unit : units)
        {
            game->AddToMoverRoster(unit);
            REQUIRE_EQ(unit->SetControl(NetworkControl, MechData, -1), 0);
            unit->NetPlayerId = -1;
            unit->GetPilot()->NextTacOrderId = 1;
            unit->GetPilot()->UpdateClientOrderQueue(LastTold);
        }

        own->NetPlayerId = 0;
        own->GetPilot()->NextTacOrderId = OwnNext;

        // (As the battle starts; in the middle of one the units are taken over the same way.)
        game->IsServer = true;
        game->TakeOverAtStart();
        CHECK_EQ(another->GetPilot()->NextTacOrderId, LastTold + 1);
        CHECK_EQ(own->GetPilot()->NextTacOrderId, OwnNext);
        REQUIRE_EQ(game->WeaponHitChunks.size(), size_t{features != 0 ? 1u : 0u});

        if (features != 0)
        {
            MCWeaponHitChunk chunk = EmptyWeaponHitChunk();
            chunk.Data = game->WeaponHitChunks.front();
            chunk.Unpack();
            CHECK_EQ(chunk.Ejection, 1);
            CHECK(LockObject(game->MoverRoster[static_cast<size_t>(chunk.TargetId)]) == out);
        }
    }

    for (const std::shared_ptr<MCMover>& unit : units)
    {
        unit->NetPlayerId = -1;
    }

    MCGameContext::Current().SetMultiPlayer(nullptr);
    NumLanPlayers = players;
}

/// <summary>
/// Port-only (Redux HD): a launcher's host (-host) sends a match's updates as often as a host from the menus does: the
/// units' moves, their hits and the turrets. Red before: 1998's slower ones for a lobby's modems, a hit showing up to
/// 0.75 s late on the others' screens.
/// </summary>
TEST_CASE_ISOLATED("game: a launcher's host sends a match's updates as often as a host from the menus")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    struct LauncherScope
    {
        ~LauncherScope() { LaunchedFromLobby = false; }
    } const back;

    REQUIRE(MCTestGame::StartLogistics());
    MCMultiPlayer game;
    REQUIRE_EQ(game.Start(), 0);
    game.SessionManager->CurrentConnection = MCNetProtocol::TcpIp;
    game.InitUpdateFrequencies();
    const std::array menus = game.BroadcastFrequencies;
    LaunchedFromLobby = true;
    game.InitUpdateFrequencies();
    CHECK(game.BroadcastFrequencies == menus);
}

/// <summary>
/// Port-only (Redux HD): a launcher's game (-host, -join) says it isn't one from the menus, in its join card and its own
/// rules. As the host, whose results have no REMATCH (SPEC-rematch.md), it tells its room it takes none for every player;
/// as a guest it says it does, or the host takes it for an older build's and hosts no next session until someone chooses.
/// Red before: a launcher's host's guests from the menus were offered a REMATCH that never came.
/// </summary>
TEST_CASE("network: a launcher's game says it isn't from the menus, and its host that it takes no REMATCH")
{
    constexpr uint32_t Launchers = MCMatchFeature::Supported & ~MCMatchFeature::FromMenus;

    struct LauncherScope
    {
        ~LauncherScope() { LaunchedFromLobby = false; }
    } const back;

    MCTestContextScope scope;
    scope.Context().SetNet(std::make_unique<MCLoopbackTransport>());
    MCMultiPlayer& game = InstallGame(scope);
    REQUIRE_EQ(game.Start(), 0);
    MCSessionManager& bob = *game.SessionManager;
    constexpr std::string_view address = "127.0.0.1:28974";
    bob.ConnectTcp(address);
    MCFidpSession hosted(MultiPlayerAppGuid);
    hosted.SetName("Launcher's room");
    REQUIRE_EQ(bob.HostSession(hosted, "BOB"), 0);
    MCSessionManager cat(MultiPlayerAppGuid);
    REQUIRE(JoinRolling(cat, bob, address, "CAT"));
    REQUIRE(ExchangeAmong({bob, cat}, [&] { return cat.HasPlayerNumber; }));
    game.IsHost = true;
    game.IsServer = true;
    std::optional<uint32_t> told;
    cat.ApplicationCallback = [&](MCFidpMessage& msg)
    {
        if (msg.Type() == static_cast<uint16_t>(MCMPMessageType::PlayersRules))
        {
            told = ReadLinkupMessage<MCMPPlayersFeaturesMessage>(std::as_const(msg).Buffer()).Features[0];
        }
    };

    CHECK_EQ(MCJoinCardFeatures(MCOwnJoinCard()), MCMatchFeature::Known);
    game.SendPlayersRules();
    REQUIRE(ExchangeAmong({bob, cat}, [&] { return told.has_value(); }));
    CHECK_EQ(*told, MCMatchFeature::Known);

    told.reset();
    LaunchedFromLobby = true;
    CHECK_EQ(MCJoinCardFeatures(MCOwnJoinCard()), Launchers);
    game.SendPlayerRules();
    CHECK_EQ(game.PlayerFeatures[bob.MyPlayerID], Launchers);
    game.SendPlayersRules();
    REQUIRE(ExchangeAmong({bob, cat}, [&] { return told.has_value(); }));
    CHECK_EQ(*told, Launchers & ~MCMatchFeature::RematchAll);
}

/// <summary>
/// Port-only (Redux HD): the host's game gone mid-match, the game its session rolls over to, its teammate's, is the
/// server, and hands the host's own units to a teammate still playing as it would any player's (network/MCMechHandover.h):
/// Ann's game takes BOB's mechs into Ann's roster as her own, and Cat's game (the other side) is told.
/// </summary>
TEST_CASE("network: the host's game gone mid-match, its mechs go to the teammate whose game takes the session over")
{
    MCTestContextScope scope;
    scope.Context().SetNet(std::make_unique<MCLoopbackTransport>());
    scope.Context().SetScenario(std::make_unique<MCScenario>());
    scope.Context().SetForces(std::make_unique<MCForces>(true));
    Forces().MakeCommanders(MaxLinkupPlayers);
    MCMultiPlayer& game = InstallGame(scope);
    REQUIRE_EQ(game.Start(), 0);
    MCSessionManager& ann = *game.SessionManager;
    constexpr std::string_view address = "127.0.0.1:28972";
    std::optional<MCSessionManager> bob(std::in_place, MultiPlayerAppGuid);
    bob->ConnectTcp(address);
    MCFidpSession hosted(MultiPlayerAppGuid);
    hosted.SetName("Rolling handover");
    REQUIRE_EQ(bob->HostSession(hosted, "BOB"), 0);
    MCSessionManager cat(MultiPlayerAppGuid);
    REQUIRE(JoinRolling(ann, *bob, address, "ANN"));
    REQUIRE(ExchangeAmong({*bob, ann}, [&] { return ann.HasPlayerNumber; }));
    REQUIRE(JoinRolling(cat, *bob, address, "CAT"));
    REQUIRE(ExchangeAmong({*bob, ann, cat},
                          [&] { return cat.HasPlayerNumber && ann.Players.size() == 3 && cat.Players.size() == 3; }));
    const int32_t bobs = bob->MyPlayer()->PlayerNumber;
    const int32_t anns = ann.MyPlayer()->PlayerNumber;
    const int32_t cats = cat.MyPlayer()->PlayerNumber;

    // BOB and Ann on one side, Cat on the other; BOB's game the server, Ann's holding the units as its updates left them.
    CommanderById(bobs)->SetTeam(InnerSphereTeam());
    CommanderById(anns)->SetTeam(InnerSphereTeam());
    CommanderById(cats)->SetTeam(ClanTeam());
    NumLanPlayers = 3;
    game.InMission = true;
    game.ServerID = bob->MyPlayerID;
    game.HostID = bob->MyPlayerID;
    game.CheckInId = anns;
    const auto annsMech = std::make_shared<ControlledMover>();
    annsMech->MCBaseObject::SetPartId(MCMover::FirstPartId);
    annsMech->SetCommanderId(anns);
    std::array<std::shared_ptr<ControlledMover>, 2> bobsMechs;

    for (int32_t i = 0; i < std::ssize(bobsMechs); i++)
    {
        bobsMechs[static_cast<size_t>(i)] = std::make_shared<ControlledMover>();
        bobsMechs[static_cast<size_t>(i)]->MCBaseObject::SetPartId(MCMover::FirstPartId + 1 + i);
        bobsMechs[static_cast<size_t>(i)]->SetCommanderId(bobs);
        game.AddToMoverRoster(bobsMechs[static_cast<size_t>(i)]);
        game.AddToPlayerMoverRoster(bobs, bobsMechs[static_cast<size_t>(i)]);
    }

    game.AddToMoverRoster(annsMech);
    game.AddToPlayerMoverRoster(anns, annsMech);
    game.AddToLocalMovers(annsMech);
    std::vector<std::pair<uint32_t, uint16_t>> catHeard;
    cat.ApplicationCallback = [&](MCFidpMessage& msg)
    { catHeard.emplace_back(msg.FromID, static_cast<uint16_t>(msg.Type())); };

    bob.reset();
    REQUIRE(ExchangeAmong({ann, cat}, [&] { return game.IsServer && cat.ServerID == ann.MyPlayerID; }));

    // BOB's units are Ann's now, after her own, and hers to order; his roster is empty; they keep their commander.
    CHECK(LockObject(game.PlayerMoverRoster[static_cast<size_t>(anns)][0]) == annsMech);
    CHECK(LockObject(game.PlayerMoverRoster[static_cast<size_t>(anns)][1]) == bobsMechs[0]);
    CHECK(LockObject(game.PlayerMoverRoster[static_cast<size_t>(anns)][2]) == bobsMechs[1]);
    CHECK(std::ranges::none_of(game.PlayerMoverRoster[static_cast<size_t>(bobs)],
                               [](const std::weak_ptr<MCMover>& slot) { return LockObject(slot) != nullptr; }));
    CHECK_EQ(bobsMechs[0]->NetPlayerId, 1);
    CHECK_EQ(bobsMechs[1]->NetPlayerId, 2);
    CHECK_EQ(game.NumLocalMovers, 3);
    CHECK_EQ(bobsMechs[0]->GetCommanderId(), bobs);

    // Cat's game hears the handover from the new server.
    CHECK(ExchangeAmong({ann, cat},
                        [&]
                        {
                            return std::ranges::contains(
                                catHeard, std::pair(ann.MyPlayerID, static_cast<uint16_t>(MCMPMessageType::Handover)));
                        }));
    NumLanPlayers = 1;
}

/// <summary>
/// Port-only (Redux HD; the user's, 23 Dec): a guest's battle says it is waiting for the host's game once nothing at all has
/// come from it for three seconds: once for each silence, and nothing when it's back. An ordinary slow line's gaps say
/// nothing, nor does the time this game itself stood still (paused, loading), nor a battle that has ended. Only the
/// guest's own chat has it. Red before: the host's game froze and nothing said so. Then his link gone, an internet game's
/// guest reads once that it's reconnecting, in the place of that it waits: one line for one loss, the earlier silences' and
/// what was said meanwhile left. Red before: both stood in the chat, one under the other.
/// </summary>
TEST_CASE("network: a guest's battle says it's waiting for the host's game after three silent seconds, once each time")
{
    MCTestContextScope scope;
    scope.Context().SetNet(std::make_unique<MCLoopbackTransport>());
    MCMultiPlayer& game = InstallGame(scope);
    REQUIRE_EQ(game.Start(), 0);
    MCSessionManager& ann = *game.SessionManager;
    constexpr std::string_view address = "127.0.0.1:29987";
    MCSessionManager bob(MultiPlayerAppGuid);
    bob.ConnectTcp(address);
    MCFidpSession hosted(MultiPlayerAppGuid);
    hosted.SetName("A silent host");
    REQUIRE_EQ(bob.HostSession(hosted, "BOB"), 0);
    REQUIRE(JoinRolling(ann, bob, address, "ANN"));
    REQUIRE(ExchangeAmong({bob, ann}, [&] { return ann.HasPlayerNumber && ann.GetPlayer(bob.MyPlayerID) != nullptr; }));
    std::vector<uint16_t> bobHeard;
    bob.ApplicationCallback = [&](MCFidpMessage& msg) { bobHeard.push_back(static_cast<uint16_t>(msg.Type())); };
    game.InMission = true;
    game.ServerID = bob.MyPlayerID;
    game.HostID = bob.MyPlayerID;

    constexpr uint64_t FrameMs = 50;
    uint64_t now = 100000;
    // The battle's frames for this long, looked at from each.
    const auto pass = [&](uint64_t ms)
    {
        for (const uint64_t until = now + ms; now < until;)
        {
            now += FrameMs;
            game.WatchHost(now);
        }
    };

    const auto hear = [&]
    {
        ann.GetPlayer(bob.MyPlayerID)->Heard = false;
        bob.SendPing();
        return ExchangeAmong({bob, ann}, [&] { return ann.GetPlayer(bob.MyPlayerID)->Heard; });
    };

    const auto lines = [&] { return game.Chat.Lines.size(); };
    game.WatchHost(now);

    {
        const MCTest::Scope slow("a slow line: something every two and a half seconds");

        for (int32_t gap = 0; gap < 4; ++gap)
        {
            pass(2500);
            REQUIRE(hear());
            pass(FrameMs);
        }

        CHECK_EQ(lines(), 0u);
    }

    {
        const MCTest::Scope silent("nothing for three seconds, then for ten more");
        pass(MCMultiPlayer::HostSilentMs - FrameMs);
        CHECK_EQ(lines(), 0u);
        pass(FrameMs);
        REQUIRE_EQ(lines(), 1u);
        const MCChatView::MCLine line = MCChatView::ReadLine(game.Chat.Lines.back());
        CHECK(line.Game);
        CHECK_EQ(line.Text, std::string("Waiting for BOB's game."));
        CHECK_EQ(MCChatView::ClassicBytes(game.Chat.Lines.back()), std::string("Waiting for BOB's game."));
        pass(10000);
        CHECK_EQ(lines(), 1u);
    }

    {
        const MCTest::Scope back("back, then silent again");
        REQUIRE(hear());
        pass(MCMultiPlayer::HostSilentMs - FrameMs);
        CHECK_EQ(lines(), 1u);
        pass(2 * FrameMs);
        CHECK_EQ(lines(), 2u);
    }

    {
        const MCTest::Scope still("this game stood still for a minute");
        REQUIRE(hear());
        pass(FrameMs);
        now += 60000;
        pass(MCMultiPlayer::HostSilentMs - FrameMs);
        CHECK_EQ(lines(), 2u);
        REQUIRE(hear());
    }

    struct MCQuiet
    {
        std::string_view Name;
        std::function<void(bool on)> Set;
    };

    const std::array<MCQuiet, 5> quiet = {{
        {"the battle over", [&](bool on) { game.ScenarioResult = on ? 1 : 0; }},
        {"its results on their way", [](bool on) { EventsToMissionResultsScreen = on ? 1 : 0; }},
        {"no battle yet", [&](bool on) { game.InMission = !on; }},
        {"this game the host's", [&](bool on) { game.IsServer = on; }},
        {"a co-op host gone", [&](bool on) { game.CoopHostGone = on; }},
    }};

    for (const MCQuiet& at : quiet)
    {
        const MCTest::Scope why(at.Name);
        at.Set(true);
        pass(3 * MCMultiPlayer::HostSilentMs);
        CHECK_EQ(lines(), 2u);
        at.Set(false);
    }

    // Nothing of it was said to the host's game.
    constexpr int32_t Rounds = 20;
    CHECK(ExchangeAmong({bob, ann}, [round = 0]() mutable { return ++round > Rounds; }));
    CHECK(!std::ranges::contains(bobHeard, static_cast<uint16_t>(MCMPMessageType::Chat)));

    const std::string waits = "Waiting for BOB's game.";
    const std::string reconnecting = "Reconnecting to BOB's game...";
    const auto texts = [&]
    {
        std::vector<std::string> said;
        std::ranges::transform(game.Chat.Lines, std::back_inserter(said),
                               [](const auto& line) { return MCChatView::ReadLine(line).Text; });
        return said;
    };

    {
        const MCTest::Scope again("reconnected, and nothing from his game then");
        REQUIRE(hear());
        pass(FrameMs);
        game.HostSilence.SaidReconnecting = true;
        game.HostSilence.Line = game.ShowChat(reconnecting, MCChatKind::Notice);
        CHECK((texts() == std::vector{waits, waits, reconnecting}));
        pass(2 * MCMultiPlayer::HostSilentMs);
        CHECK((texts() == std::vector{waits, waits, waits}));
    }

    {
        const MCTest::Scope gone("silent for three seconds, then his link gone, the service never answering");
        uint64_t linkNow = 0;
        ann.DirectPlay->SetClockForTests([&linkNow] { return linkNow; });
        ann.DirectPlay->SetHostService({.Words = [] { return std::optional(MCHostWords{}); },
                                        .Loading = [] { return false; },
                                        .AskFor = [] { return MCSessionManager::InternetBattleAskFor; },
                                        .Ask = [] {},
                                        .Answer = [] { return MCHostAnswer::Awaited; }});
        REQUIRE(hear());
        pass(MCMultiPlayer::HostSilentMs + FrameMs);
        CHECK_EQ(lines(), 4u);
        CHECK(game.SayInChat("Bob?", false) == MCMultiPlayer::MCSent::Everyone);
        bob.DirectPlay->Leave();
        REQUIRE(ExchangeAmong({ann}, [&] { return ann.DirectPlay->RollingOver(); }));
        pass(2 * MCMultiPlayer::HostSilentMs);
        CHECK_EQ(lines(), 5u);
        linkNow += static_cast<uint64_t>(MCDirectPlay::ReconnectingAfter.count());
        ann.DirectPlay->Pump();
        pass(2 * MCMultiPlayer::HostSilentMs);
        CHECK((texts() == std::vector<std::string>{waits, waits, waits, "Bob?", reconnecting}));
        CHECK(MCChatView::ReadLine(game.Chat.Lines.back()).Game);
        ann.DirectPlay->SetClockForTests({});
    }
}

/// <summary>
/// Port-only (Redux HD): a match map's computer units (MCMatchFeature::ComputerUnits) are its mission's parts but the
/// player's stand-ins, with their pilots and groups, each side's under its computer commander past the players'; the
/// start file's blocks read back as the scenario's load reads them.
/// </summary>
TEST_CASE("network: a match map's computer units go into the start file under each side's computer commander")
{
    MCTestContextScope scope;
    MCMemoryFileSource& files = scope.Context().SetFiles(std::make_unique<MCMemoryFileSource>());
    // A stand-in, two Clan units of two mission commanders (one a long CommanderId), and an allied unit in no group.
    const auto part = [](int number, bool player, int team, std::string_view commander, int pilot, int x)
    {
        return std::format("[Part{}]\r\nul ObjectNumber = {}\r\nul ControlType = 2\r\nb PlayerPart = {}\r\n"
                           "ul ControlDataType = 1\r\nc MyIcon = 0\r\nc TeamID = {}\r\n{}\r\n"
                           "st ObjectProfile = \"PM20{}\"\r\nul Pilot = {}\r\nf PositionX = {}\r\nf PositionY = -40\r\n"
                           "f PositionZ = -1.0\r\nf Rotation = 90\r\nul Gesture = 2\r\nf Velocity = 0.0\r\n"
                           "l Active = 1\r\nl Exists = {}\r\n",
                           number, 14 + number, player ? "True" : "False", team, commander, number, pilot, x,
                           number == 3 ? 0 : 1);
    };

    std::string mission = "FITini\r\n[Warriors]\r\nul NumWarriors = 4\r\n";

    for (int warrior = 1; warrior <= 4; warrior++)
    {
        mission += std::format("[Warrior{}]\r\nst Profile = \"PMW0003{}\"\r\nst Brain = \"brain{}\"\r\n", warrior,
                               warrior, warrior);
    }

    mission += "[Parts]\r\nul NumParts = 4\r\n" + part(1, true, 0, "c CommanderID = 0", 4, 100) +
               part(2, false, 1, "c CommanderID = 1", 1, 200) + part(3, false, 1, "l CommanderId = 2", 3, 300) +
               part(4, false, 2, "c CommanderID = 0", 2, 400) +
               "[Commander0Group:0]\r\nl[12] Mates = 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0\r\n"
               "[Commander1Group:0]\r\nl[12] Mates = 2, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0\r\n"
               "[Commander2Group:0]\r\nl[12] Mates = 3, 2, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0\r\nFITend\r\n";
    files.AddFile("data\\missions\\computer.fit", mission);
    MCFitIniFile file;
    REQUIRE_EQ(file.Open("data\\missions\\computer.fit"), 0);
    const MCComputerUnits units = MCReadComputerUnits(file);

    // The stand-in left out; the rest in the mission's order, the allied unit on the Inner Sphere's side.
    REQUIRE_EQ(units.Units.size(), 3u);
    CHECK_EQ(units.Units[0].Part.ObjNumber, 16u);
    CHECK_EQ(units.Units[0].Side, 1);
    CHECK_EQ(units.Units[1].Part.CommanderId, 2);
    CHECK_EQ(units.Units[1].Part.Exists, 0);
    CHECK_EQ(units.Units[2].Side, 0);
    CHECK_EQ(units.Units[0].Brain, "brain1");
    CHECK_EQ(units.Units[2].Profile, "PMW00032");
    // Each unit in its first group; the two Clan commanders' groups both the Clans' computer commander's; the allied
    // unit in no group gets one of its own.
    const std::vector<std::vector<size_t>> clanGroups{{0}, {1}};
    const std::vector<std::vector<size_t>> innerSphereGroups{{2}};
    CHECK(units.Groups[1] == clanGroups);
    CHECK(units.Groups[0] == innerSphereGroups);

    // The check of the map's scripts reads them in this order, the players' first; a mission's own start, by its pilots.
    const auto scriptsOf = [&file](MCMissionStart start)
    { return MCMissionScriptsOf(MCMissionEntriesOf(file), {}, start).Units; };
    CHECK((scriptsOf(MCMissionStart::MatchWithUnits) ==
           std::vector<std::string>{"pbrain.abl", "brain1.abl", "brain3.abl", "brain2.abl"}));
    CHECK((scriptsOf(MCMissionStart::Match) == std::vector<std::string>{"pbrain.abl"}));
    CHECK((scriptsOf(MCMissionStart::Mission) ==
           std::vector<std::string>{"brain1.abl", "brain2.abl", "brain3.abl", "pbrain.abl"}));

    // Written after five players' parts and eight pilots, as a guest writes it (net control); read back as the load does.
    const MCComputerUnitsText text = MCWriteComputerUnits(units, 6, 9, 3);
    CHECK(text.Groups.contains("[Commander7Group:1]\nl[12] Mates = 7, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0\n"));
    CHECK(text.Groups.contains("[Commander6Group:0]\nl[12] Mates = 8, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0\n"));
    files.AddFile("data\\missions\\start.fit", "FITini\n" + text.Warriors + text.Parts + text.Groups + "FITend\n");
    MCFitIniFile start;
    REQUIRE_EQ(start.Open("data\\missions\\start.fit"), 0);

    for (int32_t number = 6; number <= 8; number++)
    {
        const MCPart& from = units.Units[static_cast<size_t>(number - 6)].Part;
        const MCPart read = ReadScenarioPart(start, number);
        CHECK_EQ(read.CommanderId, MCForces::ComputerCommander(units.Units[static_cast<size_t>(number - 6)].Side));
        CHECK_EQ(read.TeamId, units.Units[static_cast<size_t>(number - 6)].Side);
        CHECK_EQ(read.ControlType, 3u);
        CHECK_EQ(read.Pilot, static_cast<uint32_t>(number + 3));
        CHECK_EQ(read.ObjNumber, from.ObjNumber);
        CHECK_EQ(read.ProfileName, from.ProfileName);
        CHECK_EQ(read.Position, from.Position);
        CHECK_EQ(read.Rotation, from.Rotation);
        CHECK_EQ(read.Exists, from.Exists);
        CHECK_EQ(read.PaintScheme, -1);
        REQUIRE_EQ(start.SeekBlock(std::format("Warrior{}", read.Pilot)), 0);
        CHECK_EQ(start.Read<std::string>("Brain").value_or(""), units.Units[static_cast<size_t>(number - 6)].Brain);
    }

    // The computer commanders are past the players', and no player's.
    CHECK(!MCForces::IsPlayerCommander(MCForces::ComputerCommander(MCForces::InnerSphereId)));
    CHECK_EQ(MCForces::ComputerCommander(MCForces::ClanId), MCForces::MaxSidesCommanders - 1);
    // The map's word, and what a player sees of it in a line naming what a game lacks.
    CHECK_EQ(MCMatchNeedsOf("computerunits").Features, MCMatchFeature::ComputerUnits);
    CHECK_EQ(MCFeaturesShown(MCMatchFeature::ComputerUnits), std::string("UNITS"));
}

namespace
{
    /// <summary>The match's computer units <paramref name="mission"/> gives, and the report the game stopped with, if it did.</summary>
    std::pair<MCComputerUnits, std::optional<std::string>> ReadUnitsOrStop(MCFitIniFile& mission)
    {
        MCComputerUnits units;
        std::optional<std::string> stopped;
        // The game's stop, thrown to end the read here rather than the process.
        MCFatalHook = [](std::string_view report) { throw std::runtime_error(std::string(report)); };

        try
        {
            units = MCReadComputerUnits(mission);
        }
        catch (const std::runtime_error& stop)
        {
            stopped = stop.what();
        }

        MCFatalHook = nullptr;
        return {std::move(units), std::move(stopped)};
    }
}

/// <summary>
/// Port-only (Redux HD): a match map whose room packet says it has computer units over a mission with no [Parts] block
/// (the editor's Quick Save wrote the one and not the other) plays without them: every game's start file is written
/// with none, where it stopped every game at the match's start.
/// </summary>
TEST_CASE("network: a match map's mission with no Parts block has no computer units, and the game goes on")
{
    MCTestContextScope scope;
    MCMemoryFileSource& files = scope.Context().SetFiles(std::make_unique<MCMemoryFileSource>());
    files.AddFile("data\\missions\\noparts.fit", "FITini\r\n[Warriors]\r\nul NumWarriors = 0\r\nFITend\r\n");
    MCFitIniFile file;
    REQUIRE_EQ(file.Open("data\\missions\\noparts.fit"), 0);
    const auto [units, stopped] = ReadUnitsOrStop(file);
    CHECK_EQ(stopped.value_or(""), std::string());
    CHECK(units.Units.empty());
    CHECK(std::ranges::all_of(units.Groups, [](const auto& groups) { return groups.empty(); }));
    const MCComputerUnitsText text = MCWriteComputerUnits(units, 6, 9, 3);
    CHECK(text.Warriors.empty());
    CHECK(text.Parts.empty());
    CHECK(text.Orders.empty());
}

namespace
{
    /// <summary>
    /// A path brain's orders for pilot <paramref name="warrior"/> as the map editor writes them (UnitBrainWrite.cpp's
    /// PathBrain::write): the engage radius, run, the tactic and move and fire in cells 2, 9, 28 and 31; the path's two
    /// points, their count and the start time in statics.
    /// </summary>
    std::string EditorPathOrders(int32_t warrior)
    {
        return std::format("[Warrior{0}]\nl NumCells = 4\nl NumStaticVars = 3\n"
                           "\n[Warrior{0}Cell0]\nl Cell = 2\nl MemType = 1\nf Value = 300\n"
                           "\n[Warrior{0}Cell1]\nl Cell = 9\nl MemType = 0\nl Value = 1\n"
                           "\n[Warrior{0}Cell2]\nl Cell = 28\nl MemType = 0\nl Value = 4\n"
                           "\n[Warrior{0}Cell3]\nl Cell = 31\nl MemType = 0\nl Value = 1\n"
                           "\n[Warrior{0}Static0]\nl Type = 3\nst Name = \"Path1\"\nl NumValues = 4\n"
                           "f[4] Values = \n-1500,\n2250.5,\n-700,\n3100,\n"
                           "\n[Warrior{0}Static1]\nl Type = 0\nst Name = \"NumPoints\"\nl Value = 2\n"
                           "\n[Warrior{0}Static2]\nl Type = 0\nst Name = \"StartTime\"\nl Value = 30\n",
                           warrior);
    }

    /// <summary>The orders <see cref="EditorPathOrders"/> gives.</summary>
    const MCBrainParameters PathOrders{
        .Cells = {{.Cell = 2, .Value = 300.0f},
                  {.Cell = 9, .Value = 1},
                  {.Cell = 28, .Value = 4},
                  {.Cell = 31, .Value = 1}},
        .Statics = {{.Name = "Path1", .Value = std::vector<float>{-1500.0f, 2250.5f, -700.0f, 3100.0f}},
                    {.Name = "NumPoints", .Value = 2},
                    {.Name = "StartTime", .Value = 30}}};
}

/// <summary>
/// Port-only (Redux HD): a match map's computer units play their orders, each pilot's section of the brain parameter
/// file its mission names (the map editor's &lt;mission&gt;Params.fit), carried into the start file's own file under
/// the pilot's number there: none for a unit the mission gives none, nor for a player's stand-in. The orders' text reads
/// back as the mission's did, and a section that fails part way keeps what came before it, as the mission's load sets
/// it.
/// </summary>
TEST_CASE("network: a match map's computer units carry their orders into the start file, under their pilots' numbers")
{
    const RetailPaths paths;
    MCTestContextScope scope;
    MCMemoryFileSource& files = scope.Context().SetFiles(std::make_unique<MCMemoryFileSource>());
    // A stand-in (pilot 3, with orders of its own), a unit on a path (pilot 1) and one with no orders (pilot 2).
    const auto part = [](int number, bool player, int pilot)
    {
        return std::format("[Part{}]\r\nul ObjectNumber = {}\r\nul ControlType = 2\r\nb PlayerPart = {}\r\n"
                           "ul ControlDataType = 1\r\nc MyIcon = 0\r\nc TeamID = 1\r\nc CommanderID = 1\r\n"
                           "st ObjectProfile = \"PM20{}\"\r\nul Pilot = {}\r\nf PositionX = {}\r\nf PositionY = -40\r\n"
                           "f PositionZ = -1.0\r\nf Rotation = 90\r\nul Gesture = 2\r\nf Velocity = 0.0\r\n"
                           "l Active = 1\r\nl Exists = 1\r\n",
                           number, 14 + number, player ? "True" : "False", number, pilot, 100 * number);
    };

    std::string mission = "FITini\r\n[Warriors]\r\nul NumWarriors = 3\r\nuc CaptureChance = 0\r\nst BrainParameterFile "
                          "= \"ordersParams\"\r\n";

    for (int warrior = 1; warrior <= 3; warrior++)
    {
        mission += std::format("[Warrior{}]\r\nst Profile = \"PMW0003{}\"\r\nst Brain = \"{}\"\r\n", warrior, warrior,
                               warrior == 1 ? "DredPatrol01" : "DredAttack01");
    }

    mission += "[Parts]\r\nul NumParts = 3\r\n" + part(1, true, 3) + part(2, false, 1) + part(3, false, 2) +
               "[Commander1Group:0]\r\nl[12] Mates = 1, 2, 3, 0, 0, 0, 0, 0, 0, 0, 0, 0\r\nFITend\r\n";
    files.AddFile("data\\missions\\orders.fit", mission);
    files.AddFile("data\\missions\\warriors\\ordersParams.fit",
                  "FITini\n" + EditorPathOrders(1) + EditorPathOrders(3) + "FITend\n");
    MCFitIniFile file;
    REQUIRE_EQ(file.Open("data\\missions\\orders.fit"), 0);
    const MCComputerUnits units = MCReadComputerUnits(file);

    // The path's orders on its unit, as the editor wrote them; none on the unit the mission gives none.
    REQUIRE_EQ(units.Units.size(), 2u);
    REQUIRE(units.Units[0].Orders.has_value());
    CHECK(*units.Units[0].Orders == PathOrders);
    CHECK(!units.Units[1].Orders.has_value());

    // Written after eight players' parts and eleven pilots, as the server writes it: the path's unit flies pilot 12, its
    // orders are pilot 12's, and no other pilot has any (the mission's 1 and 3 are players' here).
    const MCComputerUnitsText text = MCWriteComputerUnits(units, 9, 12, 2);
    CHECK(text.Warriors.contains("[Warrior12]\nst Profile = \"PMW00031\"\nst Brain = \"DredPatrol01\"\n"));
    files.AddFile("data\\missions\\start.fit", "FITini\n" + text.Warriors + text.Parts + text.Groups + "FITend\n");
    files.AddFile("data\\missions\\warriors\\startParams.fit", "FITini\n" + text.Orders + "FITend\n");
    MCFitIniFile start;
    REQUIRE_EQ(start.Open("data\\missions\\start.fit"), 0);
    CHECK_EQ(ReadScenarioPart(start, 9).Pilot, 12u);
    MCFitIniFile orders;
    REQUIRE_EQ(orders.Open("data\\missions\\warriors\\startParams.fit"), 0);
    const MCBrainParametersRead carried = MCReadBrainParameters(orders, 12);
    CHECK_EQ(carried.Result, 0);
    CHECK(carried.Parameters == std::optional(PathOrders));

    for (const int32_t other : {1, 3, 13})
    {
        MCTest::Scope otherPilot(std::format("pilot {}", other));
        CHECK(!MCReadBrainParameters(orders, other).Parameters.has_value());
    }

    // Reals of every size read back, each array element within the reader's nine characters.
    const MCBrainParameters reals{
        .Statics = {{.Name = "Reals", .Value = std::vector<float>{1e8f, 1.5e-5f, -0.25f, -12345.6f}},
                    {.Name = "Big", .Value = 3.4e38f}}};
    const std::string realsText = MCBrainParametersText(reals, 4);
    CHECK(realsText.contains("\n1e8,\n1.5e-5,\n-.25,\n-12345.6,\n"));
    files.AddFile("data\\missions\\warriors\\reals.fit", "FITini\n" + realsText + "FITend\n");
    MCFitIniFile realsFile;
    REQUIRE_EQ(realsFile.Open("data\\missions\\warriors\\reals.fit"), 0);
    CHECK(MCReadBrainParameters(realsFile, 4).Parameters == std::optional(reals));

    // A section that fails part way (a static of a type there is none of) keeps what came before it.
    files.AddFile("data\\missions\\warriors\\partway.fit",
                  "FITini\n[Warrior5]\nl NumCells = 1\nl NumStaticVars = 2\n\n[Warrior5Cell0]\nl Cell = 2\n"
                  "l MemType = 0\nl Value = 7\n\n[Warrior5Static0]\nl Type = 0\nst Name = \"A\"\nl Value = 1\n\n"
                  "[Warrior5Static1]\nl Type = 9\nst Name = \"B\"\nl Value = 2\n\nFITend\n");
    MCFitIniFile partway;
    REQUIRE_EQ(partway.Open("data\\missions\\warriors\\partway.fit"), 0);
    const MCBrainParametersRead failed = MCReadBrainParameters(partway, 5);
    constexpr int32_t UnknownStaticType = 0x29b;
    CHECK_EQ(failed.Result, UnknownStaticType);
    const MCBrainParameters before{.Cells = {{.Cell = 2, .Value = 7}}, .Statics = {{.Name = "A", .Value = 1}}};
    CHECK(failed.Parameters == std::optional(before));
}

/// <summary>
/// Port-only (Redux HD; the Astra review's a6-5): a match map's escort and kill orders name their units where the match
/// puts them: under their sides' computer commanders, past the stand-ins it leaves out. The map names a unit by its side
/// (as the editor writes it) or a script's force, its group and its slot, as its mission numbers them; a name copied as
/// it was pointed at the players' units, and one naming a stand-in or no unit names none.
/// </summary>
TEST_CASE("network: a match map's escort and kill orders name their units where the match puts them")
{
    const RetailPaths paths;
    MCTestContextScope scope;
    MCMemoryFileSource& files = scope.Context().SetFiles(std::make_unique<MCMemoryFileSource>());
    const auto part = [](int number, bool player, int team, int pilot)
    {
        return std::format("[Part{}]\r\nul ObjectNumber = {}\r\nul ControlType = 2\r\nb PlayerPart = {}\r\n"
                           "ul ControlDataType = 1\r\nc MyIcon = 0\r\nc TeamID = {}\r\nc CommanderID = {}\r\n"
                           "st ObjectProfile = \"PM20{}\"\r\nul Pilot = {}\r\nf PositionX = {}\r\nf PositionY = -40\r\n"
                           "f PositionZ = -1.0\r\nf Rotation = 90\r\nul Gesture = 2\r\nf Velocity = 0.0\r\n"
                           "l Active = 1\r\nl Exists = 1\r\n",
                           number, 14 + number, player ? "True" : "False", team, team, number, pilot, 100 * number);
    };

    // An order naming a unit as the editor writes it (UnitBrainWrite's writeUnitTarget).
    const auto target = [](int warrior, int force, int group, int member)
    {
        return std::format("[Warrior{0}]\nl NumCells = 0\nl NumStaticVars = 3\n"
                           "\n[Warrior{0}Static0]\nl Type = 0\nst Name = \"VehicleForce\"\nl Value = {1}\n"
                           "\n[Warrior{0}Static1]\nl Type = 0\nst Name = \"VehicleGroup\"\nl Value = {2}\n"
                           "\n[Warrior{0}Static2]\nl Type = 0\nst Name = \"VehicleMember\"\nl Value = {3}\n\n",
                           warrior, force, group, member);
    };

    std::string mission = "FITini\r\n[Warriors]\r\nul NumWarriors = 5\r\nst BrainParameterFile = \"namesParams\"\r\n";

    for (int warrior = 1; warrior <= 5; warrior++)
    {
        mission += std::format("[Warrior{}]\r\nst Profile = \"PMW0003{}\"\r\nst Brain = \"{}\"\r\n", warrior, warrior,
                               warrior == 2 ? "DredKill01" : "DredEscort01");
    }

    // The Clans' group: a stand-in in slot 0, then two units; an Inner Sphere unit in a group of its own.
    mission += "[Parts]\r\nul NumParts = 5\r\n" + part(1, true, 1, 3) + part(2, false, 1, 1) + part(3, false, 1, 2) +
               part(4, false, 0, 4) + part(5, false, 0, 5) +
               "[Commander1Group:0]\r\nl[12] Mates = 1, 2, 3, 0, 0, 0, 0, 0, 0, 0, 0, 0\r\n"
               "[Commander0Group:0]\r\nl[12] Mates = 4, 5, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0\r\nFITend\r\n";
    files.AddFile("data\\missions\\names.fit", mission);
    constexpr int32_t ScriptsClanForce = 501;
    files.AddFile(
        "data\\missions\\warriors\\namesParams.fit",
        // Pilot 1 escorts the third unit of the Clans' group (the editor's side 1); pilot 2 hunts its stand-in;
        // pilot 4 escorts the Clans' third unit by a script's force; pilot 5 names no unit (the editor's 0s).
        "FITini\n" + target(1, MCMapSide::Team2, 0, 2) + target(2, MCMapSide::Team2, 0, 0) +
            target(4, ScriptsClanForce, 0, 2) + target(5, 0, 0, 0) + "FITend\n");
    MCFitIniFile file;
    REQUIRE_EQ(file.Open("data\\missions\\names.fit"), 0);
    const MCComputerUnits units = MCReadComputerUnits(file);
    REQUIRE_EQ(units.Units.size(), 4u);

    // The name an order gives: its force, group and member.
    static constexpr auto NameStatics =
        std::to_array<std::string_view>({"VehicleForce", "VehicleGroup", "VehicleMember"});
    const auto named = [&units](size_t unit)
    {
        std::array<int32_t, NameStatics.size()> name{};
        const std::vector<MCBrainStatic>& statics = units.Units[unit].Orders.value().Statics;

        for (size_t index = 0; index < NameStatics.size(); index++)
        {
            const auto found = std::ranges::find(statics, NameStatics[index], &MCBrainStatic::Name);
            REQUIRE(found != statics.end());
            name[index] = std::get<int32_t>(found->Value);
        }

        return name;
    };

    // The Clans' third unit is the match's Clan computer commander's group 0, slot 1 (the stand-in left out): its
    // force getVehicleID's 500 past that commander.
    constexpr int32_t FirstForce = 500;
    const int32_t clans = FirstForce + MCForces::ComputerCommander(MCForces::ClanId);
    const std::array<int32_t, 3> third{clans, 0, 1};
    const std::array<int32_t, 3> none{FirstForce + MCForces::MaxCommanders, 0, 0};
    CHECK(named(0) == third);
    CHECK(named(1) == none);
    CHECK(named(2) == third);
    CHECK(named(3) == none);
}

/// <summary>
/// Port-only (Redux HD): a match map whose mission names an orders file no game has (a map shipped without its
/// &lt;mission&gt;Params.fit) plays its units without orders, as a game before the orders played it, where every game
/// in the match stopped at its start.
/// </summary>
TEST_CASE(
    "network: a match map's computer units whose orders file is missing play without orders, and the game goes on")
{
    MCTestContextScope scope;
    MCMemoryFileSource& files = scope.Context().SetFiles(std::make_unique<MCMemoryFileSource>());
    files.AddFile("data\\missions\\noorders.fit",
                  "FITini\r\n[Warriors]\r\nul NumWarriors = 1\r\nst BrainParameterFile = \"goneParams\"\r\n"
                  "[Warrior1]\r\nst Profile = \"PMW00031\"\r\nst Brain = \"DredPatrol01\"\r\n"
                  "[Parts]\r\nul NumParts = 1\r\n[Part1]\r\nul ObjectNumber = 15\r\nul ControlType = 2\r\n"
                  "b PlayerPart = False\r\nul ControlDataType = 1\r\nc MyIcon = 0\r\nc TeamID = 1\r\n"
                  "c CommanderID = 1\r\nst ObjectProfile = \"PM200400\"\r\nul Pilot = 1\r\nf PositionX = 100\r\n"
                  "f PositionY = -40\r\nf PositionZ = -1.0\r\nf Rotation = 90\r\nul Gesture = 2\r\n"
                  "f Velocity = 0.0\r\nl Active = 1\r\nl Exists = 1\r\nFITend\r\n");
    MCFitIniFile file;
    REQUIRE_EQ(file.Open("data\\missions\\noorders.fit"), 0);
    const auto [units, stopped] = ReadUnitsOrStop(file);
    CHECK_EQ(stopped.value_or(""), std::string());
    REQUIRE_EQ(units.Units.size(), 1u);
    CHECK(!units.Units[0].Orders.has_value());
    CHECK(MCWriteComputerUnits(units, 9, 12, 2).Orders.empty());
}

/// <summary>
/// Port-only (Redux HD): a match map's pilots' orders, the brain parameter file its mission names, count in the room's
/// data check as the mission's own (the release's copy never holds a map's), so every game in the room plays the same
/// orders; a mission naming none adds nothing.
/// </summary>
TEST_CASE("network: a match map's pilots' orders count in its room's data check")
{
    const RetailPaths paths;
    MCTestContextScope scope;
    MCMemoryFileSource& files = scope.Context().SetFiles(std::make_unique<MCMemoryFileSource>());
    scope.Context().SetFastFiles(std::make_unique<MCFastFileSet>());
    const auto writeRoom = [](std::string_view path, std::string_view mission)
    {
        MCPacketFile room;
        REQUIRE_EQ(room.Create(path), 0);
        room.Reserve(1);
        const std::string settings = std::format("FITini\n[Multiplayer]\nst MissionName=\"{}\"\nFITend\n", mission);
        room.WritePacket(0, std::span(reinterpret_cast<const uint8_t*>(settings.data()), settings.size()),
                         MCPacketStorage::Raw);
        room.Close();
    };

    files.AddFile("data\\missions\\orders.fit",
                  "FITini\n[Script]\nst ScenarioScript = \"orders\"\n[Warriors]\n"
                  "ul NumWarriors = 1\nst BrainParameterFile = \"ordersParams\"\n\nFITend\n");
    files.AddFile("data\\missions\\plain.fit", "FITini\n[Script]\nst ScenarioScript = \"orders\"\n[Warriors]\n"
                                               "ul NumWarriors = 1\n\nFITend\n");
    files.AddFile("data\\missions\\orders.abl", "module orders;\n");
    files.AddFile("data\\missions\\warriors\\ordersParams.fit", "FITini\n" + EditorPathOrders(1) + "FITend\n");
    writeRoom("data\\savegame\\ORDERS.MPK", "orders");
    writeRoom("data\\savegame\\PLAIN.MPK", "plain");

    const std::vector<std::string> withOrders = MCMissionDataFiles("data\\savegame\\ORDERS.MPK");
    CHECK(std::ranges::contains(withOrders, std::string("data\\missions\\warriors\\ordersParams.fit")));
    const std::vector<std::string> plain = MCMissionDataFiles("data\\savegame\\PLAIN.MPK");
    CHECK((plain == std::vector<std::string>{"data\\missions\\orders.abl", "data\\missions\\plain.fit",
                                             "data\\savegame\\PLAIN.MPK"}));

    // Port-only (Redux HD): version 2 (releases 9-13, MCMatchRule::DataHashV2) is the mission's files as those builds
    // name them, without the orders' file; its report is theirs, worked here as they worked it: the shared part's hash,
    // then each file by key (its key, a 0, its length and XXH3-64, little-endian), hashed and folded to 32 bits.
    const std::vector<std::string> ordersV2 = MCMissionDataFiles("data\\savegame\\ORDERS.MPK", MCDataHashVersion::V2);
    CHECK((ordersV2 == std::vector<std::string>{"data\\missions\\orders.abl", "data\\missions\\orders.fit",
                                                "data\\savegame\\ORDERS.MPK"}));
    const auto putWord = [](std::vector<uint8_t>& bytes, uint64_t word)
    {
        for (size_t i = 0; i < sizeof(word); i++)
        {
            bytes.push_back(static_cast<uint8_t>(word >> (CHAR_BIT * i)));
        }
    };

    std::vector<uint8_t> hashed;
    putWord(hashed, MCSharedDataHash());

    for (const auto& [key, path] : std::to_array<std::pair<std::string_view, std::string_view>>({
             {"DATA\\MISSIONS\\ORDERS.ABL", "data\\missions\\orders.abl"},
             {"DATA\\MISSIONS\\ORDERS.FIT", "data\\missions\\orders.fit"},
             {"DATA\\SAVEGAME\\ORDERS.MPK", "data\\savegame\\ORDERS.MPK"},
         }))
    {
        MCFile file;
        REQUIRE_EQ(file.Open(path), 0);
        std::vector<uint8_t> contents(file.GetLength());
        contents.resize(static_cast<size_t>(std::max(file.Read(contents), 0)));
        hashed.insert(hashed.end(), key.begin(), key.end());
        hashed.push_back(0);
        putWord(hashed, contents.size());
        putWord(hashed, XXH3_64bits(contents.data(), contents.size()));
    }

    const uint64_t whole = XXH3_64bits(hashed.data(), hashed.size());
    const auto released = static_cast<uint32_t>(whole ^ (whole >> std::numeric_limits<uint32_t>::digits));
    const MCDataHashes reports = MCDataHashJob("data\\savegame\\ORDERS.MPK").Finish();
    CHECK_EQ(reports.V2, released);
    CHECK_EQ(reports.V2Stock, released);
    CHECK_EQ(MCMissionDataHash("data\\savegame\\ORDERS.MPK", MCDataHashVersion::V2), released);
    CHECK(reports.V3 != reports.V2);
    CHECK_EQ(MCMissionDataHash("data\\savegame\\ORDERS.MPK"), reports.V3);

    // Without orders the versions' sets are the same, so their reports are.
    const MCDataHashes plainReports = MCDataHashJob("data\\savegame\\PLAIN.MPK").Finish();
    CHECK_EQ(plainReports.V2, plainReports.V3);

    // From version 3, its pilots' profiles and brains are its own (a map's archive may bring them).
    files.AddFile("data\\missions\\pilots.fit",
                  "FITini\n[Warriors]\nul NumWarriors = 1\n[Warrior1]\nst Profile = \"pmw00031\"\n"
                  "st Brain = \"sbgate\"\nFITend\n");
    files.AddFile("data\\missions\\warriors\\sbgate.abl", "module sbgate;\n");
    writeRoom("data\\savegame\\PILOTS.MPK", "pilots");
    const std::vector<std::string> pilotsV3 = MCMissionDataFiles("data\\savegame\\PILOTS.MPK");
    CHECK(std::ranges::contains(pilotsV3, std::string("data\\missions\\warriors\\sbgate.abl")));
    CHECK(std::ranges::contains(pilotsV3, std::string("data\\missions\\warriors\\pmw00031.fit")));
    CHECK((MCMissionDataFiles("data\\savegame\\PILOTS.MPK", MCDataHashVersion::V2) ==
           std::vector<std::string>{"data\\missions\\pilots.fit", "data\\savegame\\PILOTS.MPK"}));
}

/// <summary>
/// Port-only (Redux HD): a match map whose computer units have orders (a pilot of a part not marked PlayerPart with a
/// section in the brain parameter file its mission names, which the game has) needs MCMatchFeature::UnitOrders, which
/// an earlier build doesn't list, so a room on it holds its start for that build; only where the match carries its
/// units (ComputerUnits), not in a co-op room. Orders only a stand-in's pilot has, a mission naming no file, or a file
/// the game hasn't need nothing.
/// </summary>
TEST_CASE("network: a match map whose computer units have orders needs UnitOrders")
{
    const RetailPaths paths;
    MCTestContextScope scope;
    MCMemoryFileSource& files = scope.Context().SetFiles(std::make_unique<MCMemoryFileSource>());
    const auto part = [](int number, bool player, int pilot)
    {
        return std::format("[Part{}]\r\nul ObjectNumber = 15\r\nul ControlType = 2\r\nb PlayerPart = {}\r\n"
                           "c TeamID = 1\r\nc CommanderID = 1\r\nul Pilot = {}\r\n",
                           number, player ? "True" : "False", pilot);
    };

    const auto mission = [&](std::string_view name, std::string_view brainLine)
    {
        files.AddFile(GamePath(MissionPath, name, ".fit"),
                      std::format("FITini\r\n[Warriors]\r\nul NumWarriors = 2\r\n{}[Parts]\r\nul NumParts = 2\r\n{}{}"
                                  "FITend\r\n",
                                  brainLine, part(1, true, 1), part(2, false, 2)));
    };

    constexpr std::string_view Named = "st BrainParameterFile = \"unitsParams\"\r\n";
    constexpr std::string_view NamedOther = "st BrainParameterFile = \"standinParams\"\r\n";
    constexpr std::string_view NamedGone = "st BrainParameterFile = \"goneParams\"\r\n";
    files.AddFile("data\\missions\\warriors\\unitsParams.fit", "FITini\n" + EditorPathOrders(2) + "FITend\n");
    files.AddFile("data\\missions\\warriors\\standinParams.fit", "FITini\n" + EditorPathOrders(1) + "FITend\n");
    mission("ordered", Named);
    mission("standin", NamedOther);
    mission("nofile", "");
    mission("gone", NamedGone);
    using namespace MCMatchFeature;

    const std::optional<MCMissionSettings> ordered = MCReadMissionSettings("ordered");
    REQUIRE(ordered.has_value());
    CHECK(ordered->UnitOrders);
    CHECK_EQ(MCNeedsOf(*ordered, ComputerUnits), UnitOrders);
    CHECK_EQ(MCNeedsOf(*ordered, 0), 0u);
    CHECK_EQ(MCNeedsOf(*ordered, MCCoopNeeds), 0u);

    for (const std::string_view none : {"standin", "nofile", "gone"})
    {
        MCTest::Scope named(none);
        const std::optional<MCMissionSettings> own = MCReadMissionSettings(none);
        REQUIRE(own.has_value());
        CHECK(!own->UnitOrders);
        CHECK_EQ(MCNeedsOf(*own, ComputerUnits), 0u);
    }

    // Its word, which an earlier build doesn't know, and what a room's held line names of it.
    CHECK_EQ(MCMatchNeedsOf("UnitOrders").Features, UnitOrders);
    CHECK_EQ(MCNeedsWords(UnitOrders), std::string("UnitOrders"));
    CHECK_EQ(MCFeaturesShown(UnitOrders), std::string("UNITS"));
    CHECK((MapNeeds & UnitOrders) != 0u);
}

/// <summary>
/// Port-only (Redux HD): a map made with 1998's editor has no word for its many turrets, so its match stopped as it
/// loaded ("Too many turrets for multiplay"): the game counts them itself, by their types' class.
/// </summary>
TEST_CASE("network: a map with more turrets than 1998's messages number needs the wide ones, whatever its file says")
{
    constexpr std::string_view Mission = "canyon";
    constexpr std::string_view Types = "types";
    // Types' numbers in the test's file, and their classes in the game's (MCObjectTypeManager's).
    constexpr int16_t Building = 1;
    constexpr int16_t Turret = 3;
    constexpr int16_t Gate = 4;
    constexpr int16_t Broken = 5;
    // One the game passes over on a map (MCIsPassedOverOnMap).
    constexpr int16_t TeamsMine = 0x3c;
    MCTestContextScope scope;
    HoldFile(scope, GamePath(MissionPath, Mission, ".fit"),
             std::format("FITini\r\n[ObjectSystem]\r\nst ObjectFileName = \"{}\"\r\n[TerrainSystem]\r\n"
                         "st TerrainFileName = \"{}\"\r\nFITend\r\n",
                         Types, Mission));

    const auto write = [](const std::string& path, const std::vector<std::vector<uint8_t>>& packets)
    {
        MCPacketFile file;
        REQUIRE_EQ(file.Create(path), 0);
        file.Reserve(static_cast<int32_t>(packets.size()));

        for (size_t i = 0; i < packets.size(); ++i)
        {
            file.WritePacket(static_cast<int32_t>(i), packets[i], MCPacketStorage::Raw);
        }
    };

    const auto typeOf = [](int32_t objectClass)
    {
        const std::string text =
            std::format("FITini\r\n[ObjectClass]\r\nl ObjectTypeNum = {}\r\nFITend\r\n", objectClass);
        return std::vector<uint8_t>(text.begin(), text.end());
    };

    const auto objects = [](std::initializer_list<std::pair<int16_t, int32_t>> placed)
    {
        std::vector<uint8_t> packet;

        for (const auto& [type, count] : placed)
        {
            const auto record = std::bit_cast<std::array<uint8_t, sizeof(MCObjData)>>(MCObjData{.ObjTypeNum = type});

            for (int32_t i = 0; i < count; ++i)
            {
                packet.insert(packet.end(), record.begin(), record.end());
            }
        }

        return packet;
    };

    const std::string map = GamePath(TerrainPath, Mission, ".obj");
    const auto turrets = [&]
    {
        MCFitIniFile mission;
        REQUIRE_EQ(mission.Open(GamePath(MissionPath, Mission, ".fit")), 0);
        return MCTurretsOnMap(mission);
    };

    // Its map's files gone, it has none to count.
    CHECK_EQ(turrets(), 0);
    write(map, {objects({{Turret, 65}})});
    CHECK_EQ(turrets(), 0);
    write(GamePath(ObjectPath, Types, ".pak"), {{}, typeOf(1), {}, typeOf(0x15), typeOf(0x16), {'?'}});
    CHECK_EQ(turrets(), 65);
    CHECK_EQ(MCTurretNeedsOf(Mission, MCMatchFeature::WeatherPlay), MCMatchFeature::ManyTurrets);
    // One that says so has it already, and a mission that can't be read has none.
    CHECK_EQ(MCTurretNeedsOf(Mission, MCMatchFeature::ManyTurrets), 0u);
    CHECK_EQ(MCTurretNeedsOf("zzgone", 0), 0u);
    CHECK_EQ(MCTurretNeedsOf("", 0), 0u);

    // Over two blocks, among others: 1998's 64 need nothing.
    write(map, {objects({{Building, 90}, {Turret, 40}, {TeamsMine, 9}}),
                {},
                objects({{Turret, 24}, {Gate, 30}, {Broken, 2}, {-1, 1}, {99, 1}})});
    CHECK_EQ(turrets(), MCMultiPlayer::MaxTurrets1998);
    CHECK_EQ(MCTurretNeedsOf(Mission, 0), 0u);
}

/// <summary>
/// Port-only (Redux HD): a match map's unit orders are looked for up to the first part its mission lacks, where the
/// game's read of its computer units stops (MCReadComputerUnits), so a damaged map whose NumParts runs past its blocks
/// (4294967295, where the count wrapped and never ended) is read at once, and a part past a gap counts for nothing.
/// </summary>
TEST_CASE("network: a match map's unit orders are read up to its first missing part, however many NumParts says")
{
    const RetailPaths paths;
    MCTestContextScope scope;
    MCMemoryFileSource& files = scope.Context().SetFiles(std::make_unique<MCMemoryFileSource>());
    constexpr int32_t OrderedPilot = 2;
    const auto part = [](int32_t number, bool player, int32_t pilot)
    {
        return std::format("[Part{}]\r\nul ObjectNumber = 15\r\nul ControlType = 2\r\nb PlayerPart = {}\r\n"
                           "c TeamID = 1\r\nc CommanderID = 1\r\nul Pilot = {}\r\n",
                           number, player ? "True" : "False", pilot);
    };

    const auto mission = [&](std::string_view name, uint32_t numParts, std::string_view parts)
    {
        files.AddFile(GamePath(MissionPath, name, ".fit"),
                      std::format("FITini\r\n[Warriors]\r\nul NumWarriors = 2\r\n"
                                  "st BrainParameterFile = \"unitsParams\"\r\n[Parts]\r\nul NumParts = {}\r\n{}"
                                  "FITend\r\n",
                                  numParts, parts));
    };

    files.AddFile("data\\missions\\warriors\\unitsParams.fit",
                  "FITini\n" + EditorPathOrders(OrderedPilot) + "FITend\n");
    mission("huge", std::numeric_limits<uint32_t>::max(), part(1, true, 1) + part(2, false, OrderedPilot));
    // Part 2 missing: the ordered pilot's part 3 is past the gap.
    mission("gap", 3, part(1, true, 1) + part(3, false, OrderedPilot));

    const std::optional<MCMissionSettings> huge = MCReadMissionSettings("huge");
    REQUIRE(huge.has_value());
    CHECK(huge->UnitOrders);

    const std::optional<MCMissionSettings> gap = MCReadMissionSettings("gap");
    REQUIRE(gap.has_value());
    CHECK(!gap->UnitOrders);
}

/// <summary>
/// Port-only (Redux HD): a match map's units on the Renegades (MCMatchFeature::Renegades) are its mission's parts of
/// TeamId 3, a value 1998's files never use. They go into the start file on their team under their own commander, past
/// the two sides' computer commanders, their part ids under 4096; the map says so with its word, which an older game
/// names as the match's units.
/// </summary>
TEST_CASE("network: a match map's Renegades go into the start file on their team, under their commander")
{
    MCTestContextScope scope;
    MCMemoryFileSource& files = scope.Context().SetFiles(std::make_unique<MCMemoryFileSource>());
    // A stand-in, a Clan guard, two Renegades the mission groups under its commander 1 with the Clan one, and a
    // Renegade in no group.
    const auto part = [](int number, bool player, int team, int commander)
    {
        return std::format("[Part{}]\r\nul ObjectNumber = {}\r\nul ControlType = 2\r\nb PlayerPart = {}\r\n"
                           "ul ControlDataType = 2\r\nc MyIcon = 0\r\nc TeamID = {}\r\nc CommanderID = {}\r\n"
                           "st ObjectProfile = \"PM20710{}\"\r\nul Pilot = {}\r\nf PositionX = {}\r\n"
                           "f PositionY = -40\r\nf PositionZ = -1.0\r\nf Rotation = 90\r\nul Gesture = 2\r\n"
                           "f Velocity = 0.0\r\nl Active = 1\r\nl Exists = 1\r\n",
                           number, 50 + number, player ? "True" : "False", team, commander, number, number,
                           100 * number);
    };

    std::string mission = "FITini\r\n[Warriors]\r\nul NumWarriors = 5\r\n";

    for (int warrior = 1; warrior <= 5; warrior++)
    {
        mission +=
            std::format("[Warrior{}]\r\nst Profile = \"PMW0002{}\"\r\nst Brain = \"m0506nw\"\r\n", warrior, warrior);
    }

    mission += "[Parts]\r\nul NumParts = 5\r\n" + part(1, true, 0, 0) + part(2, false, 1, 1) + part(3, false, 3, 1) +
               part(4, false, 3, 1) + part(5, false, 3, 1) +
               "[Commander1Group:0]\r\nl[12] Mates = 3, 2, 4, 0, 0, 0, 0, 0, 0, 0, 0, 0\r\nFITend\r\n";
    files.AddFile("data\\missions\\renegades.fit", mission);
    MCFitIniFile file;
    REQUIRE_EQ(file.Open("data\\missions\\renegades.fit"), 0);
    const MCComputerUnits units = MCReadComputerUnits(file);

    // The Renegades on their side, the mission's group split by side, the loose one in a group of its own.
    constexpr int32_t RenegadesSide = 2;
    REQUIRE_EQ(units.Units.size(), 4u);
    CHECK_EQ(units.Units[0].Side, MCForces::ClanId);
    CHECK_EQ(units.Units[1].Side, RenegadesSide);
    CHECK_EQ(units.Units[1].Part.Alignment, MCRenegadesAlignment);
    const std::vector<std::vector<size_t>> renegadesGroups{{1, 2}, {3}};
    const std::vector<std::vector<size_t>> clanGroups{{0}};
    CHECK(units.Groups[RenegadesSide] == renegadesGroups);
    CHECK(units.Groups[MCForces::ClanId] == clanGroups);
    CHECK(units.Groups[MCForces::InnerSphereId].empty());

    // Written after two players' parts, as the server writes it (its brains), and read back as the load does.
    const MCComputerUnitsText text = MCWriteComputerUnits(units, 3, 3, 2);
    CHECK(text.Groups.contains("[Commander8Group:0]\nl[12] Mates = 4, 5, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0\n"));
    CHECK(text.Groups.contains("[Commander8Group:1]\nl[12] Mates = 6, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0\n"));
    CHECK(text.Groups.contains("[Commander7Group:0]\nl[12] Mates = 3, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0\n"));
    files.AddFile("data\\missions\\start.fit", "FITini\n" + text.Warriors + text.Parts + text.Groups + "FITend\n");
    MCFitIniFile start;
    REQUIRE_EQ(start.Open("data\\missions\\start.fit"), 0);

    for (int32_t number = 4; number <= 6; number++)
    {
        const MCPart read = ReadScenarioPart(start, number);
        CHECK_EQ(read.TeamId, MCForces::RenegadesId);
        CHECK_EQ(read.Alignment, MCRenegadesAlignment);
        CHECK_EQ(read.CommanderId, MCForces::RenegadesCommander);
        CHECK_EQ(read.ControlType, 2u);
    }

    CHECK_EQ(ReadScenarioPart(start, 3).CommanderId, MCForces::ComputerCommander(MCForces::ClanId));
    // Their commander is the last a match makes, no player's, and its 32 groups' part ids stay under 4096.
    CHECK_EQ(MCForces::ComputerCommander(MCForces::RenegadesId), MCForces::RenegadesCommander);
    CHECK_EQ(MCForces::RenegadesCommander, MCForces::MaxCommanders - 1);
    CHECK(!MCForces::IsPlayerCommander(MCForces::RenegadesCommander));
    constexpr int32_t FirstPartId = 0x200;
    constexpr int32_t PartIdsPerCommander = 0x180;
    CHECK(FirstPartId + MCForces::MaxCommanders * PartIdsPerCommander <= MCMover::EndPartId);
    // The map's word, and what an older game shows of it: the match's units.
    CHECK_EQ(MCMatchNeedsOf("ComputerUnits renegades").Features,
             MCMatchFeature::ComputerUnits | MCMatchFeature::Renegades);
    CHECK_EQ(MCFeaturesShown(MCMatchFeature::Renegades), std::string("UNITS"));
    CHECK((MCMatchFeature::Supported & MCMatchFeature::Renegades) != 0);
}

/// <summary>
/// Port-only (Redux HD): a match map's third side (SPEC-editor.md, "The third side") takes its name and whom it fights
/// from its mission's [Teams] block: Renegades and both teams' enemy where it says nothing; alongside Team 1 (the Inner
/// Sphere's side) or Team 2 (the Clans'), any case, only in a match whose map needs AlliedSide, a word an older game
/// names as the match's units.
/// </summary>
TEST_CASE("network: a match map's third side takes its name and whom it fights from its mission")
{
    MCTestContextScope scope;
    MCMemoryFileSource& files = scope.Context().SetFiles(std::make_unique<MCMemoryFileSource>());
    const auto read = [&files](std::string_view teams, bool allied)
    {
        files.AddFile("data\\missions\\third.fit",
                      std::format("FITini\r\n[Teams]\r\nb AlliedTeam = False\r\n{}\r\n[Artillery]\r\n"
                                  "l NumLargeStrikes = 0\r\nFITend\r\n",
                                  teams));
        MCFitIniFile file;
        REQUIRE_EQ(file.Open("data\\missions\\third.fit"), 0);
        REQUIRE_EQ(file.SeekBlock("Teams"), 0);
        return MCReadThirdSide(file, allied);
    };

    // Nothing said: the Renegades, both teams' enemy.
    const MCThirdSide renegades = read("", true);
    CHECK_EQ(renegades.Name, std::string(MCRenegadesName));
    CHECK(!renegades.Ally.has_value());
    CHECK_EQ(renegades.Alignment(), MCRenegadesAlignment);

    // Named by the map, alongside Team 1 or Team 2, on its side.
    const MCThirdSide guard = read("st ThirdSide = \"Star League Guard\"\r\nst ThirdSideAlly = \"Team 1\"", true);
    CHECK_EQ(guard.Name, std::string("Star League Guard"));
    CHECK(guard.Ally == std::optional<int32_t>(MCForces::InnerSphereId));
    CHECK_EQ(guard.Alignment(), 1);
    const MCThirdSide pirates = read("st ThirdSide = \"Pirates\"\r\nst ThirdSideAlly = \" team 2 \"", true);
    CHECK_EQ(pirates.Name, std::string("Pirates"));
    CHECK(pirates.Ally == std::optional<int32_t>(MCForces::ClanId));
    CHECK_EQ(pirates.Alignment(), -1);

    // In a match whose map doesn't need AlliedSide, both teams' enemy, as an older game plays it; its name stays.
    const MCThirdSide unallied = read("st ThirdSide = \"Pirates\"\r\nst ThirdSideAlly = \"Team 2\"", false);
    CHECK_EQ(unallied.Name, std::string("Pirates"));
    CHECK(!unallied.Ally.has_value());
    CHECK_EQ(unallied.Alignment(), MCRenegadesAlignment);
    // There, whatever the key says: older games ignore it.
    CHECK(!read("st ThirdSideAlly = \"Team 3\"", false).Ally.has_value());

    // An empty name is the Renegades'.
    CHECK_EQ(read("st ThirdSide = \"\"", true).Name, std::string(MCRenegadesName));

    // ThirdSideAlly's words, and no others.
    CHECK(MCThirdSideAllyOf("TEAM 1") == std::optional<int32_t>(0));
    CHECK(MCThirdSideAllyOf("\tTeam 2") == std::optional<int32_t>(1));
    CHECK(!MCThirdSideAllyOf("Team 3").has_value());
    CHECK(!MCThirdSideAllyOf("Team").has_value());
    CHECK(!MCThirdSideAllyOf("  ").has_value());

    // The map's word, and what an older game shows of it: the match's units, in a line naming what a game lacks.
    CHECK_EQ(MCMatchNeedsOf("ComputerUnits Renegades alliedside").Features,
             MCMatchFeature::ComputerUnits | MCMatchFeature::Renegades | MCMatchFeature::AlliedSide);
    CHECK_EQ(MCFeaturesShown(MCMatchFeature::AlliedSide), std::string("UNITS"));
    CHECK_EQ(MCFeaturesShown(MCMatchFeature::ManyTurrets | MCMatchFeature::AlliedSide),
             std::string("TURRETS AND UNITS"));
    CHECK((MCMatchFeature::Supported & MCMatchFeature::AlliedSide) != 0);
}

/// <summary>
/// Port-only (SPEC-rematch.md): two guests of one name each choose for themselves: a choice is the match's player's the
/// session's player was in the battle (MCRematch::MCPlayer::HeardFrom), its name only for one who has left; the first
/// ALEX's REMATCH, the second's DONE, and the second's leaving later leaves the first's REMATCH.
/// </summary>
TEST_CASE("network: two rematch players of one name each have their own choice")
{
    constexpr uint32_t HostId = 1;
    constexpr uint32_t FirstId = 2;
    constexpr uint32_t SecondId = 3;
    ClientGame client;
    MCMultiPlayer& game = *client.Game;
    REQUIRE_EQ(game.Start(), 0);

    for (const auto& [id, name] : {std::pair{HostId, "HOST"}, std::pair{FirstId, "ALEX"}, std::pair{SecondId, "ALEX"}})
    {
        game.SessionManager->Players.push_back(std::make_shared<MCFidpPlayer>(id, DPNAME{name, name}, 0));
    }

    MCRematch::MatchStarts({{.Name = "HOST", .Me = true, .HeardFrom = HostId},
                            {.Name = "ALEX", .Chooses = true, .HeardFrom = FirstId},
                            {.Name = "ALEX", .Chooses = true, .HeardFrom = SecondId}});
    MCRematch::Heard(FirstId, std::to_underlying(MCRematch::MCChoice::Rematch));
    MCRematch::Heard(SecondId, std::to_underlying(MCRematch::MCChoice::Done));
    const std::span<const MCRematch::MCPlayer> players = MCRematch::Players();
    REQUIRE_EQ(players.size(), 3u);
    CHECK(players[1].Choice == MCRematch::MCChoice::Rematch);
    CHECK(players[2].Choice == MCRematch::MCChoice::Done);

    std::erase_if(game.SessionManager->Players,
                  [](const std::shared_ptr<MCFidpPlayer>& player) { return player->Id == SecondId; });
    MCRematch::PlayerLeft(SecondId);
    CHECK(MCRematch::Players()[1].Choice == MCRematch::MCChoice::Rematch);

    // The next session gives the first ALEX's battle id to BOB, a newcomer: his word isn't ALEX's.
    std::erase_if(game.SessionManager->Players,
                  [](const std::shared_ptr<MCFidpPlayer>& player) { return player->Id == FirstId; });
    game.SessionManager->Players.push_back(std::make_shared<MCFidpPlayer>(FirstId, DPNAME{"BOB", "BOB"}, 0));
    MCRematch::Heard(FirstId, std::to_underlying(MCRematch::MCChoice::Done));
    CHECK(MCRematch::Players()[1].Choice == MCRematch::MCChoice::Rematch);
    MCRematch::Forget();
}

/// <summary>
/// Port-only (SPEC-rematch.md): two guests of one name, the first's game gone in the battle. An ALEX who joins the next
/// session may be the second, following it still on his results: he isn't taken for the first, back for the rematch, until
/// his room opens (red before: he was, the host seating him and starting without a word). With both gone, whoever comes
/// back chose REMATCH.
/// </summary>
TEST_CASE("network: a rematch player who joins isn't taken for another of its name who had left")
{
    constexpr uint32_t HostId = 1;
    constexpr uint32_t FirstId = 2;
    constexpr uint32_t SecondId = 3;
    constexpr uint32_t NextId = 12;
    constexpr uint32_t LastId = 13;
    ClientGame client;
    MCMultiPlayer& game = *client.Game;
    REQUIRE_EQ(game.Start(), 0);
    const auto comes = [&game](uint32_t id)
    { game.SessionManager->Players.push_back(std::make_shared<MCFidpPlayer>(id, DPNAME{"ALEX", "ALEX"}, 0)); };
    const auto choiceOf = [](uint32_t id)
    {
        const MCRematch::MCPlayer* player = MCRematch::OtherOf(id);
        REQUIRE(player != nullptr);
        return player->Choice;
    };

    const auto matchStarts = [&]
    {
        game.SessionManager->Players.clear();
        comes(FirstId);
        comes(SecondId);
        MCRematch::MatchStarts({{.Name = "HOST", .Me = true, .HeardFrom = HostId},
                                {.Name = "ALEX", .Chooses = true, .HeardFrom = FirstId},
                                {.Name = "ALEX", .Chooses = true, .HeardFrom = SecondId}});
    };

    matchStarts();
    MCRematch::PlayerLeft(FirstId);
    game.SessionManager->Players.clear();
    comes(NextId);
    MCRematch::JoinedAgain(NextId);
    CHECK(choiceOf(NextId) != MCRematch::MCChoice::Rematch);
    MCRematch::RoomOpenedBy(NextId);
    CHECK(choiceOf(NextId) == MCRematch::MCChoice::Rematch);

    // The other's room opens too.
    comes(LastId);
    MCRematch::JoinedAgain(LastId);
    MCRematch::RoomOpenedBy(LastId);
    CHECK(choiceOf(LastId) == MCRematch::MCChoice::Rematch);

    matchStarts();
    MCRematch::PlayerLeft(FirstId);
    MCRematch::PlayerLeft(SecondId);
    game.SessionManager->Players.clear();
    comes(NextId);
    MCRematch::JoinedAgain(NextId);
    CHECK(choiceOf(NextId) == MCRematch::MCChoice::Rematch);
    MCRematch::Forget();
}

namespace
{
    /// <summary>A map tile's mine bits, the Inner Sphere's and the Clans', and each side's when its mine is spent.</summary>
    constexpr uint32_t MineBits = 0x7800;
    constexpr uint32_t InnerSphereSpent = 0x1800;
    constexpr uint32_t ClanSpent = 0x6000;
    /// <summary>A live mine of each side on one tile.</summary>
    constexpr uint32_t BothLive = 0x5000;

    /// <summary>
    /// A two-player game without a session in the booted mission: the host's until <see cref="MCMultiPlayer::IsServer"/>
    /// says otherwise, so one map is the host's, then a guest's.
    /// </summary>
    struct MineGame
    {
        MineGame()
        {
            Game->IsServer = true;
            Game->InMission = true;
            NumLanPlayers = 2;
            MCGameContext::Current().SetMultiPlayer(Game);
        }

        ~MineGame()
        {
            NumLanPlayers = 1;
            MCGameContext::Current().SetMultiPlayer(nullptr);
        }

        MineGame(const MineGame&) = delete;
        MineGame& operator=(const MineGame&) = delete;

        /// <summary>The mine chunks this game has queued for the others, taken off the queue with all else in it.</summary>
        std::vector<uint32_t> TakeMines() const
        {
            std::vector<uint32_t> mines = std::exchange(Game->WorldStateChunks, {});
            std::erase_if(mines,
                          [](uint32_t data)
                          {
                              MCWorldStateChunk chunk;
                              chunk.Data = data;
                              return !chunk.Unpack() || chunk.Type != MCWorldStateChunk::Mine;
                          });
            return mines;
        }

        std::shared_ptr<MCMultiPlayer> Game = std::make_shared<MCMultiPlayer>();
    };

    /// <summary>The host's world-state update of <paramref name="chunks"/> arrives.</summary>
    void ReceiveWorldState(const std::vector<uint32_t>& chunks)
    {
        std::vector<uint8_t> world =
            Message(MCMPMessageType::WorldStateUpdate, {0, 0, 0, 0, 0, 0, static_cast<uint8_t>(chunks.size()), 0});

        for (const uint32_t chunk : chunks)
        {
            PutWord(world, chunk);
        }

        HandleAppWorldStateUpdate(1, world);
    }

    /// <summary>Sets the mine bits of <paramref name="tile"/> to <paramref name="bits"/>.</summary>
    void SetMines(MCMapTile& tile, uint32_t bits)
    {
        tile.Overlay = (tile.Overlay & ~MineBits) | bits;
    }

    /// <summary>Where each mine's blast that <paramref name="act"/> sets off stands, in the order they go off.</summary>
    template <class Act> std::vector<MCVector3D> MineBlastsOf(Act&& act)
    {
        const auto blasts = []
        {
            std::vector<std::shared_ptr<MCBaseObject>> found;

            for (const std::shared_ptr<MCBaseObject>& object : ObjectList()->DefaultList())
            {
                if (object->ObjectClass == MCObjectClass::Explosion &&
                    static_cast<MCGameObject&>(*object).GetObjectType()->ObjTypeNum == MineExplosion)
                {
                    found.push_back(object);
                }
            }

            return found;
        };

        const std::vector<std::shared_ptr<MCBaseObject>> before = blasts();
        act();
        std::vector<MCVector3D> places;

        for (const std::shared_ptr<MCBaseObject>& blast : blasts())
        {
            if (!std::ranges::contains(before, blast))
            {
                places.push_back(static_cast<MCGameObject&>(*blast).GetPosition());
            }
        }

        return places;
    }
}

/// <summary>
/// A train car over a mine spends the same side's mine on a guest's game as on the host's, whichever side the car is
/// on, with one blast in the car's cell (OB-289). The original sent the other side's for a car of the Inner Sphere's or
/// of no side, so a guest's game spent that one and kept the real one live. 2-5's lead car, over a tile with a live
/// mine of each side.
/// </summary>
TEST_CASE_ISOLATED(
    "game: a train car over a mine spends the same side's mine on a guest's game as on the host's (OB-289)")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    // 2-5, the campaign's eleventh game segment.
    constexpr int32_t TrainsSegment = 11;
    REQUIRE(MCTestGame::StartMission(TrainsSegment));
    int32_t tileR = 0;
    int32_t tileC = 0;
    const auto car = std::static_pointer_cast<MCTrainCar>(ObjectList()->FindIf(
        [&tileR, &tileC](MCBaseObject& object)
        {
            if (object.ObjectClass != MCObjectClass::TrainCar)
            {
                return false;
            }

            int32_t cellR = 0;
            int32_t cellC = 0;
            MCScenarioMap::WorldToMapPos(static_cast<MCGameObject&>(object).GetPosition(), tileR, tileC, cellR, cellC);
            return GameMap().OnMap(tileR, tileC);
        }));
    REQUIRE(car != nullptr);
    // The tile's middle cell: one a laid mine covers (MineLayout).
    MCVector3D middle = MapTileCellToWorldPos(tileR, tileC, 1, 1);
    car->SetPosition(middle);
    MCMapTile& tile = GameMap().TileAt(tileR, tileC);
    const MineGame match;

    // The side of the mine that goes off under a car of each alignment: the other side's, the Inner Sphere's for none.
    for (const auto& [alignment, spent] :
         {std::pair(-1, InnerSphereSpent), std::pair(0, InnerSphereSpent), std::pair(1, ClanSpent)})
    {
        MCTest::Scope entry(std::format("alignment {}", alignment));
        car->SetAlignment(alignment);
        match.Game->IsServer = true;
        SetMines(tile, BothLive);
        car->MineCheck();
        CHECK_EQ(tile.Overlay & MineBits, BothLive | spent);
        const std::vector<uint32_t> sent = match.TakeMines();
        REQUIRE_EQ(sent.size(), 1u);

        match.Game->IsServer = false;
        SetMines(tile, BothLive);
        const std::vector<MCVector3D> blasts = MineBlastsOf([&sent] { ReceiveWorldState(sent); });
        CHECK_EQ(tile.Overlay & MineBits, BothLive | spent);
        REQUIRE_EQ(blasts.size(), 1u);
        CHECK(MCTestGame::CellAt(blasts.front()) == MCTestGame::CellAt(middle));
    }
}

/// <summary>
/// A strike sets off the mines around it once on a guest's game, when the host's word of them comes and where the
/// host's went off, whether the guest's own copy of the strike lands before that word or after it (OB-290). The
/// original's guest set them off itself and then again at the host's word, at the tile's corner rather than its middle.
/// Mission 1-1, a small strike on a tile with a live mine of each side; single player's and the host's go off as ever.
/// </summary>
TEST_CASE_ISOLATED("game: a strike's mines go off once on a guest's game, at the host's word and place (OB-290)")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    constexpr int32_t SmallStrike = 0;
    constexpr int32_t NominalTime = -1;
    constexpr int32_t Commander = 0;
    REQUIRE(MCTestGame::StartMission(1));
    const std::shared_ptr<MCCommander> commander = CommanderById(Commander);
    REQUIRE(commander != nullptr);
    const int32_t tileR = GameMap().Height / 2;
    const int32_t tileC = GameMap().Width / 2;
    MCMapTile& tile = GameMap().TileAt(tileR, tileC);
    const MCVector3D target = MapTileCellToWorldPos(tileR, tileC, 1, 1);

    // No mine in the tiles round it but the test's own.
    for (int32_t row = tileR - 1; row <= tileR + 1; row++)
    {
        for (int32_t col = tileC - 1; col <= tileC + 1; col++)
        {
            SetMines(GameMap().TileAt(row, col), 0);
        }
    }

    // A strike called on this game lands, and the frame's collisions are checked as the mission checks them.
    const auto land = [&commander, &target]
    {
        commander->SetNumSmallStrikes(1);
        CallArtillery(Commander, SmallStrike, target, NominalTime, 0);
        std::shared_ptr<MCArtillery> strike;

        for (const std::shared_ptr<MCBaseObject>& object : ObjectList()->DefaultList())
        {
            if (object->ObjectClass == MCObjectClass::Artillery)
            {
                strike = std::static_pointer_cast<MCArtillery>(object);
            }
        }

        REQUIRE(strike != nullptr);
        strike->SetJustCreated();
        strike->TimeToImpact = 0.0f;
        strike->Update();
        REQUIRE(strike->HasImpacted);
        CollisionSystem().CheckObjects();
        REQUIRE(ObjectList()->Remove(*strike));
    };

    SetMines(tile, BothLive);
    const std::vector<MCVector3D> single = MineBlastsOf(land);
    CHECK_EQ(tile.Overlay & MineBits, MineBits);
    REQUIRE_EQ(single.size(), 2u);

    const MineGame match;
    SetMines(tile, BothLive);
    const std::vector<MCVector3D> hosts = MineBlastsOf(land);
    CHECK_EQ(tile.Overlay & MineBits, MineBits);
    REQUIRE_EQ(hosts.size(), single.size());
    const std::vector<uint32_t> sent = match.TakeMines();
    REQUIRE_EQ(sent.size(), hosts.size());

    // A guest's own strike lands first: nothing until the host's word, and nothing queued of its own.
    match.Game->IsServer = false;
    SetMines(tile, BothLive);
    CHECK_EQ(MineBlastsOf(land).size(), 0u);
    CHECK_EQ(tile.Overlay & MineBits, BothLive);
    CHECK_EQ(match.TakeMines().size(), 0u);
    const std::vector<MCVector3D> guests = MineBlastsOf([&sent] { ReceiveWorldState(sent); });
    CHECK_EQ(tile.Overlay & MineBits, MineBits);
    REQUIRE_EQ(guests.size(), hosts.size());

    for (size_t i = 0; i < guests.size(); i++)
    {
        MCTest::Scope entry(std::format("blast {}", i));
        CHECK(MCTestGame::CellAt(guests[i]) == MCTestGame::CellAt(hosts[i]));
    }

    // The host's word first: the guest's own strike, landing after, finds them spent.
    CHECK_EQ(MineBlastsOf(land).size(), 0u);
    CHECK_EQ(tile.Overlay & MineBits, MineBits);
}

/// <summary>
/// The host takes a guest's strike at a delay its word to the other games carries (the type's own time, which every
/// guest's strike asks for, up to 30 seconds), and drops one past it: the word's five bits lost it, and the host's game
/// ended with an error, the battle with it. Mission 1-1's commander 1 stands in for the guest's.
/// </summary>
TEST_CASE_ISOLATED("game: the host drops a guest's strike with a delay past its word to the other games")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    constexpr uint32_t GuestId = 5;
    constexpr int32_t Guest = 1;
    constexpr int32_t SmallStrike = 0;
    constexpr int32_t Strikes = 9;
    // The strike's word: its seconds, and one, in its top six bits.
    constexpr uint32_t SecondsShift = 26;
    REQUIRE(MCTestGame::StartMission(1));
    const std::shared_ptr<MCCommander> commander = CommanderById(Guest);
    REQUIRE(commander != nullptr);
    commander->SetNumSmallStrikes(Strikes);
    const MineGame match;
    MCGameContext::Current().SetNet(std::make_unique<MCLoopbackTransport>());
    REQUIRE_EQ(match.Game->Start(), 0);
    match.Game->IsServer = true;
    match.Game->InMission = true;
    const auto guest = std::make_shared<MCFidpPlayer>(GuestId, DPNAME{"GUEST", "GUEST"}, 0);
    guest->PlayerNumber = Guest;
    match.Game->SessionManager->Players.push_back(guest);
    const MCVector3D target = MapTileCellToWorldPos(GameMap().Height / 2, GameMap().Width / 2, 1, 1);
    int32_t left = Strikes;

    for (const auto& [seconds, taken] :
         {std::pair(-1, true), std::pair(0, true), std::pair(30, true), std::pair(31, false), std::pair(62, false)})
    {
        const MCTest::Scope scope(std::format("{} seconds", seconds));
        MCArtilleryChunk chunk;
        chunk.Build(Guest, SmallStrike, target, -1);
        chunk.Pack();
        MCMPPlayerArtilleryMessage message;
        message.Header = GuaranteedHeader(MCMPMessageType::PlayerArtillery);
        message.TargetX = target.X;
        message.TargetY = target.Y;
        message.ArtilleryData = chunk.Data | static_cast<uint32_t>(seconds + 1) << SecondsShift;
        match.Game->WorldStateChunks.clear();
        HandleAppPlayerArtillery(GuestId, LinkupBytes(message));
        left -= taken ? 1 : 0;
        CHECK_EQ(commander->NumSmallStrikes, left);
        CHECK_EQ(match.Game->WorldStateChunks.size(), taken ? size_t{1} : size_t{0});
    }
}

/// <summary>Port-only (Redux HD): a sensor probe the match map's third side calls is that side's; it was no one's.</summary>
TEST_CASE_ISOLATED("game: a third side's sensor strike sees for that side")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    constexpr int32_t SensorStrike = 6;
    constexpr int32_t Seconds = 6;
    REQUIRE(MCTestGame::StartMission(1));
    // (The campaign's mission has none: as a match whose map needs one makes it.)
    const std::shared_ptr<MCTeam> third = MCForces(false, true).Teams[MCForces::RenegadesId];
    REQUIRE(third != nullptr);
    std::shared_ptr<MCTeam>& inPlay = MCGameContext::Current().Forces().Teams[MCForces::RenegadesId];
    inPlay = third;
    const std::shared_ptr<MCTeam> own = CommanderById(0)->GetTeam();
    const int32_t before = std::exchange(own->Alignment, MCRenegadesAlignment);
    MakeUnitStrike(0, SensorStrike, {}, Seconds);
    own->Alignment = before;
    std::shared_ptr<MCSensorSystem> sensor;

    for (const std::shared_ptr<MCBaseObject>& object : ObjectList()->DefaultList())
    {
        if (object->ObjectClass == MCObjectClass::Artillery)
        {
            // (Its sensors come with its first turn.)
            auto& strike = static_cast<MCArtillery&>(*object);
            strike.SetJustCreated();
            sensor = strike.SensorSystem.lock();
        }
    }

    inPlay.reset();

    REQUIRE(sensor != nullptr);
    CHECK(sensor->Team.lock() == third);
    CHECK(sensor->Owner.lock() != nullptr);
}

/// <summary>
/// OB-332 (fixed): a unit whose script calls a strike in a match (1998's AeroSpace Spotter, told to guard, on the enemy it
/// reaches) has it made on the host's game and on the others', its side's and its own: the commander's count stays, on
/// each game, though there are none to spend. The original ended the host's game. Where its side doesn't see, or the match
/// has no artillery, there is none; a guest's game calls none of its own, and the map's script none.
/// </summary>
TEST_CASE_ISOLATED("game: a unit's own strike in a match lands on every game and spends none of its player's (OB-332)")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    constexpr int32_t LanceMech = 0x200;
    constexpr int32_t Commander = 0;
    constexpr int32_t Seconds = 6;
    // What orders.abx's TACTIC_CALL_STRIKE calls: 508, a small one of the Clans'.
    constexpr int32_t SpottersStrike = 508;
    constexpr uint32_t HostId = 1;
    constexpr uint32_t EarlierId = 7;
    REQUIRE(MCTestGame::StartMission(1));
    const std::shared_ptr<MCMover> unit = GetMoverFromPartId(LanceMech);
    REQUIRE(unit != nullptr);
    REQUIRE_EQ(unit->GetCommanderId(), Commander);
    const std::shared_ptr<MCCommander> commander = CommanderById(Commander);
    commander->SetNumSmallStrikes(0);
    const auto strikes = []
    {
        std::vector<int32_t> types;

        for (const std::shared_ptr<MCBaseObject>& object : ObjectList()->DefaultList())
        {
            if (object->ObjectClass == MCObjectClass::Artillery)
            {
                const auto& strike = static_cast<MCArtillery&>(*object);
                types.push_back(static_cast<MCGameObject&>(*object).GetObjectType()->ObjTypeNum);
                CHECK_EQ(strike.TimeToImpact, static_cast<float>(Seconds));
            }
        }

        return types;
    };

    REQUIRE(strikes().empty());

    // The script, run as the unit's brain and as no unit's, before the test's match stands in for the game's.
    MCTestContextScope scope;
    MCMemoryFileSource& files = scope.Context().SetFiles(std::make_unique<MCMemoryFileSource>());
    int32_t next = 0;
    const auto call = [&](MCVector3D at, bool asUnit)
    {
        const std::string path = std::format("data\\missions\\striketest{}.abl", next++);
        files.AddFile(path,
                      std::format("module Strike{} : integer;\r\ncode\r\n    callstrikeex({}, -1, {:.1f}, {:.1f}, "
                                  "0.0, true, {}.0);\r\n    return(1);\r\nendmodule.\r\n",
                                  next, SpottersStrike, at.X, at.Y, Seconds));
        const int32_t handle = AblRuntime()->PreProcess(path);
        REQUIRE(handle >= 0);
        const std::shared_ptr<MCAblModule> module = MCAblModule::Create(handle);

        if (asUnit)
        {
            const MCAblBrainScope brain(unit->Group, unit, static_cast<int32_t>(unit->ObjectClass), unit->GetPilot());
            module->Execute();
        }
        else
        {
            module->Execute();
        }
    };

    const MineGame match;
    match.Game->SessionManager = std::make_unique<MCSessionManager>(MultiPlayerAppGuid);
    match.Game->SessionManager->MyPlayerID = HostId;
    const auto sent = [&match]
    {
        std::vector<uint32_t> chunks = std::exchange(match.Game->WorldStateChunks, {});
        std::erase_if(chunks,
                      [](uint32_t data)
                      {
                          MCWorldStateChunk chunk;
                          chunk.Data = data;
                          return !chunk.Unpack() || MCWorldStateChunk::ArtilleryCommander(chunk.Type) < 0;
                      });
        return chunks;
    };

    // None: no unit's script, no side seeing there, no artillery in the match, and a guest's game.
    const MCVector3D here = unit->GetPosition();
    call(here, false);
    MCVector3D unseen = here;
    unseen.X = -here.X;
    unseen.Y = -here.Y;
    REQUIRE(unit->GetTeam()->LineOfSight(unseen) == 0);
    call(unseen, true);
    call(MCVector3D(1.0e6f, 1.0e6f, 0.0f), true);
    MCSetMatchRulesInForce(MCMatchRule::NoArtillery);
    call(here, true);
    MCSetMatchRulesInForce(0);
    match.Game->IsServer = false;
    call(here, true);
    match.Game->IsServer = true;
    // Nor with an earlier build there, which would take it for the player's.
    const auto earlier = std::make_shared<MCFidpPlayer>(EarlierId, DPNAME{"ANN", "ANN"}, 0);
    earlier->HasPlayerNumber = true;
    match.Game->SessionManager->Players.push_back(earlier);
    call(here, true);
    match.Game->PlayerFeatures[earlier->Id] = MCMatchFeature::Supported & ~MCMatchFeature::UnitStrikes;
    call(here, true);
    match.Game->PlayerFeatures[earlier->Id] = MCMatchFeature::Supported;
    CHECK(strikes().empty());
    CHECK(sent().empty());

    // The host's: one of a match's small strikes, told to the others, nothing spent.
    call(here, true);
    CHECK(strikes() == std::vector<int32_t>{ArtilleryTypeTable[0]});
    CHECK_EQ(commander->NumSmallStrikes, 0);
    const std::vector<uint32_t> chunks = sent();
    REQUIRE_EQ(chunks.size(), 1u);

    // A guest's, by that word; its copy of the count stays too.
    match.Game->IsServer = false;
    commander->NumSmallStrikes = 2;
    ReceiveWorldState(chunks);
    CHECK(strikes() == std::vector<int32_t>(2, ArtilleryTypeTable[0]));
    CHECK_EQ(commander->NumSmallStrikes, 2);

    // The player's own still spend theirs.
    match.Game->IsServer = true;
    CallArtillery(Commander, 0, here, Seconds, 0);
    CHECK_EQ(commander->NumSmallStrikes, 1);
    REQUIRE_EQ(sent().size(), 1u);
}
