#include "stdafx.h"
#include "MCTest.h"
#include "TestGame.h"
#include "fakes/MCMemoryFileSource.h"
#include "lib/MCFile.h"
#include "lib/MCFitIniFile.h"
#include "lib/MCPacketFile.h"
#include "logistics/MCDeploy.h"
#include "main/MCGameContext.h"
#include "main/MCGamePaths.h"
#include "main/MCMatchComputerUnits.h"
#include "main/MCWeaponBans.h"
#include "mission/MCMissionSource.h"
#include "mission/MCOrdersScript.h"
#include "network/MCMapNeeds.h"
#include "network/MCMapPacket.h"
#include "network/MCMapProblems.h"
#include "network/MCMapSettings.h"
#include "network/MCMapUnits.h"
#include "network/MCMultiPlayer.h"
#include "network/MCNameSearch.h"
#include "network/MCScriptEvents.h"
#include "network/MCTileRuns.h"
#include "object/MCBrainParameters.h"
#include "object/MCCommander.h"
#include "object/MCForces.h"
#include "object/MCMiscTerrainObject.h"
#include "object/MCMover.h"
#include "object/MCMoverGroup.h"
#include "object/MCObjectSystem.h"
#include "platform/MCFileSystem.h"
#include "terrain/MCGroundStamp.h"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <format>
#include <fstream>
#include <functional>
#include <optional>
#include <random>
#include <set>
#include <sstream>
#include <unordered_map>
#include <vector>

// Port-only (Redux HD; the workspace's SPEC-editor.md): the map editor's plain C++ (network/MCMapNeeds.h,
// network/MCMapPacket.h's MCRoomPacketWithKeys), which the editor builds on Windows, tested here on every platform: what
// a match map needs from what it holds, its limits and status bar words, and what it writes read back by the game's
// own readers.

// The editor's limits are the game's.
static_assert(MCMapLimit::Turrets1998 == MCMultiPlayer::MaxTurrets1998);
static_assert(MCMapLimit::Turrets == MCMultiPlayer::MaxWideTurrets);
static_assert(MCMapLimit::ManyUnits == MCMultiPlayer::MaxManyMovers);
static_assert(MCMapLimit::Units == MCMultiPlayer::MaxMovers);
static_assert(MCMapLimit::PlayersUnits == static_cast<int32_t>(2 * MCDeploy::Slots));

namespace
{
    /// <summary>The room packet the tests write, as the editor saves one (data\savegame\NAME.mpk).</summary>
    constexpr std::string_view EditedPacket = "data\\savegame\\zzedit.mpk";
    /// <summary>A time limit of 20 minutes, in seconds.</summary>
    constexpr uint32_t TwentyMinutes = 1200;
    /// <summary>The packet file's signature before the editor sums the bytes into it.</summary>
    constexpr uint32_t PacketSignature = 0xfeedface;

    /// <summary>The test packets' teams' points, team 1's first.</summary>
    constexpr std::array<long, 2> TeamPoints = {250000, 300000};

    /// <summary>
    /// 1998's Teditor\MPK.txt cut to its head (the editor fills it by printf: names, the time limit, the teams' points,
    /// the planet), with its own line ends.
    /// </summary>
    constexpr std::string_view PacketTemplate =
        "FITini\r\n\r\n[General]\r\nst PurchaseFile=\"netpur\"\r\nst GameStateName=\"%s\"\r\nl MissionNumber=42\r\n\r\n"
        "[Multiplayer]\r\nst MissionName=\"%s\"\r\nst LongMissionName = \"%s\"\r\nst LongMapName = \"%s\"\r\n"
        "st MapFileName = \"%s\"\r\nul MissionTime = %ld \r\n\r\n[ResourcePoints]\r\nul numPoints= %ld\r\n"
        "ul Team1Points = %ld\r\nul Team2Points = %ld\r\n\r\n[Planet]\r\nl Setting = %ld\r\n\r\n[Warriors]\r\n"
        "ul NumWarriors=0\r\n\r\nFITend";

    /// <summary>
    /// <paramref name="text"/> (a template as 1998's Teditor\MPK.txt) filled as the editor's MultiMap::writeSave fills it,
    /// for map <paramref name="name"/>: its time limit (<paramref name="seconds"/>) and points.
    /// </summary>
    std::string Filled(std::string_view text, const char* name, long seconds)
    {
        constexpr long Planet = 1;
        const std::string format(text);
        std::vector<char> filled(format.size() + 1024);
        const int written = std::snprintf(filled.data(), filled.size(), format.c_str(), name, name, name, name, name,
                                          seconds, TeamPoints[0], TeamPoints[0], TeamPoints[1], Planet);
        REQUIRE(written > 0);
        return std::string(filled.data(), static_cast<size_t>(written));
    }

    /// <summary>
    /// A room packet file as the editor's MultiMap::writeSave writes it: the header (its sum in place of the
    /// signature) and its offsets, the FIT text <paramref name="text"/>, then <paramref name="description"/>.
    /// </summary>
    std::vector<uint8_t> PacketFile(std::string_view text, std::string_view description)
    {
        constexpr uint32_t HeaderSize = 0x14;
        const uint32_t descriptionAt = HeaderSize + static_cast<uint32_t>(text.size());
        const std::array<uint32_t, 5> header = {PacketSignature, HeaderSize, HeaderSize, descriptionAt,
                                                descriptionAt + static_cast<uint32_t>(description.size())};
        std::vector<uint8_t> bytes(HeaderSize);
        std::memcpy(bytes.data(), header.data(), HeaderSize);
        bytes.insert(bytes.end(), text.begin(), text.end());
        bytes.insert(bytes.end(), description.begin(), description.end());
        uint32_t sum = 0;

        for (size_t i = sizeof(uint32_t); i < bytes.size(); i++)
        {
            sum += bytes[i];
        }

        std::memcpy(bytes.data(), &sum, sizeof(sum));
        return bytes;
    }

    /// <summary>What the game reads of a room packet, as CHOOSE MAP and the room read one.</summary>
    struct MCReadPacket
    {
        std::string Name;
        MCMatchNeeds Needs;
        std::optional<uint32_t> Seconds;
        MCMapOptions Options;
        uint32_t Team2Points = 0;
        std::string Description;
    };

    /// <summary>Packet <paramref name="packet"/> of the packet file <paramref name="packets"/> has open, unpacked.</summary>
    std::vector<uint8_t> PacketBytes(MCPacketFile& packets, int32_t packet)
    {
        REQUIRE_EQ(packets.SeekPacket(packet), 0);
        std::vector<uint8_t> bytes(static_cast<size_t>(packets.GetPacketSize()));
        REQUIRE_EQ(packets.ReadPacket(packet, bytes), static_cast<int32_t>(bytes.size()));
        return bytes;
    }

    /// <summary>
    /// The room packet at <paramref name="path"/> read by the game's readers (CHOOSE MAP's ReadPacket's calls; a test's
    /// file is held in memory, which takes no child files, so each packet is read out first).
    /// </summary>
    MCReadPacket ReadBack(std::string_view path)
    {
        constexpr int32_t FactsPacket = 0;
        constexpr int32_t DescriptionPacket = 1;
        MCPacketFile packets;
        MCFitIniFile facts;
        REQUIRE_EQ(packets.Open(path), 0);
        REQUIRE_EQ(facts.OpenImage(path, PacketBytes(packets, FactsPacket)), 0);
        REQUIRE_EQ(facts.SeekBlock("Multiplayer"), 0);
        MCReadPacket read;
        read.Name = facts.Read<std::string>("LongMissionName").value_or("");
        read.Needs = MCMatchNeedsOf(facts.Read<std::string>(MCMatchNeedsKey).value_or(""));

        if (uint32_t seconds = 0; facts.ReadIdULong(MCMissionTimeKey, seconds) == 0)
        {
            read.Seconds = seconds;
        }

        read.Options = MCReadMapOptions(facts, "zzedit");
        REQUIRE_EQ(facts.SeekBlock("ResourcePoints"), 0);
        REQUIRE_EQ(facts.ReadIdULong("Team2Points", read.Team2Points), 0);
        facts.Close();
        const std::vector<uint8_t> description = PacketBytes(packets, DescriptionPacket);
        read.Description.assign(description.begin(), description.end());
        return read;
    }
}

/// <summary>
/// Port-only (Redux HD; SPEC-editor.md's "What a map needs"): what a match map needs, worked out from what it holds:
/// nothing within 1998's limits; ManyTurrets past 64 turrets; RogueTurrets for a turret or structure on the third side;
/// ComputerUnits and ManyUnits for any unit; Renegades for a unit on the third side; AlliedSide only where the third side
/// holds something and fights alongside a team; MoreUnits past 40 computer units; WeatherPlay and NightLights for the
/// mission's weather and night (dusk needs nothing).
/// </summary>
TEST_CASE("map editor: what a match map needs is worked out from what it holds")
{
    using namespace MCMatchFeature;
    CHECK_EQ(MCMapNeedsOf(MCMapContents{.Turrets = 64}), 0u);
    CHECK_EQ(MCMapNeedsOf(MCMapContents{.Turrets = 65}), ManyTurrets);
    CHECK_EQ(MCMapNeedsOf(MCMapContents{.Turrets = 4, .ThirdSideBuildings = 1}), RogueTurrets);
    CHECK_EQ(MCMapNeedsOf(MCMapContents{.Units = 1}), ComputerUnits | ManyUnits);
    CHECK_EQ(MCMapNeedsOf(MCMapContents{.Units = 40}), ComputerUnits | ManyUnits);
    CHECK_EQ(MCMapNeedsOf(MCMapContents{.Units = 41}), ComputerUnits | ManyUnits | MoreUnits);
    CHECK_EQ(MCMapNeedsOf(MCMapContents{.Units = 3, .ThirdSideUnits = 3}), ComputerUnits | ManyUnits | Renegades);

    // The Starbase: 370 turrets and 40 guards on the third side, both teams' enemy.
    const MCMapContents starbase{.Turrets = 370, .ThirdSideBuildings = 370, .Units = 40, .ThirdSideUnits = 40};
    CHECK_EQ(MCMapNeedsOf(starbase), ManyTurrets | RogueTurrets | ComputerUnits | ManyUnits | Renegades);

    // Alongside a team: AlliedSide, only where the third side holds anything.
    MCMapContents allied = starbase;
    allied.ThirdSideAlly = 1;
    CHECK_EQ(MCMapNeedsOf(allied), MCMapNeedsOf(starbase) | AlliedSide);
    CHECK_EQ(MCMapNeedsOf(MCMapContents{.Units = 2, .ThirdSideAlly = 0}), ComputerUnits | ManyUnits);
    CHECK_EQ(MCMapNeedsOf(MCMapContents{.ThirdSideBuildings = 1, .ThirdSideAlly = 0}), RogueTurrets | AlliedSide);

    // An event's strike or earthquake.
    CHECK_EQ(MCMapNeedsOf(MCMapContents{.Disasters = true}), Disasters);

    // A unit that withdraws, or a vehicle that is mended.
    CHECK_EQ(MCMapNeedsOf(MCMapContents{.Units = 1, .EditorOrders = true}), ComputerUnits | ManyUnits | EditorOrders);

    // The mission's weather and time of day.
    CHECK_EQ(MCMapNeedsOf(MCMapContents{.ClearWeather = false}), WeatherPlay);
    CHECK_EQ(MCMapNeedsOf(MCMapContents{.Night = true}), NightLights);
    CHECK_EQ(MCMapNeedsOf(MCMapContents{.ClearWeather = false, .Night = true}), WeatherPlay | NightLights);

    // Every word the editor works out is one this build has: all but co-op, a room's kind (a campaign mission's), not a
    // map's contents, and its units' orders, which every game works out from the mission it has (MCNeedsOf).
    const MCMapContents everything{.Turrets = 400,
                                   .ThirdSideBuildings = 2,
                                   .Units = 232,
                                   .ThirdSideUnits = 1,
                                   .ThirdSideAlly = 0,
                                   .Disasters = true,
                                   .EditorOrders = true,
                                   .ClearWeather = false,
                                   .Night = true};
    CHECK_EQ(MCMapNeedsOf(everything), MCMatchFeature::MapNeeds & ~MCMatchFeature::UnitOrders);
}

/// <summary>
/// Port-only (Redux HD): 1998's budgets, which a match map any game can play is held to: the object heap every mission
/// asks for, which mission 2-3 of the game itself passes (its 1,432 objects, 59 units and drop zones and 6,017 tiles
/// of wall, bridge and forest), and 400 game play objects.
/// </summary>
TEST_CASE("map editor: a match map any game can play fits 1998's object heap")
{
    CHECK(MCMapFitOf({}) == MCMapFit::Fits);
    // One more than 1998's editor took, which stopped at a million bytes: 2,631 objects.
    CHECK(MCMapFitOf({.Objects = 2632}) == MCMapFit::Fits);
    CHECK(MCMapFitOf({.Objects = 4042}) == MCMapFit::Fits);
    CHECK(MCMapFitOf({.Objects = 4043}) == MCMapFit::TooManyObjects);
    CHECK(MCMapFitOf({.Objects = 1432, .Units = 59, .Overlays = 6017}) == MCMapFit::TooManyObjects);
    CHECK(MCMapFitOf({.PlayObjects = 400}) == MCMapFit::Fits);
    CHECK(MCMapFitOf({.PlayObjects = 401}) == MCMapFit::TooManyPlayObjects);
}

/// <summary>
/// Port-only (Redux HD): a wall's or bridge's number in play, which the editor writes in the orders of a unit sent to
/// destroy it (EditorMap::wallPartId): its tile's next after the objects placed there, as the game numbers it.
/// </summary>
TEST_CASE_ISOLATED("map editor: a wall's number in play comes after its tile's objects")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    REQUIRE(MCTestGame::StartMission(1));
    std::unordered_map<int32_t, int32_t> objectsOnTile;
    std::vector<std::shared_ptr<MCMiscTerrainObject>> overlays;

    for (const std::shared_ptr<MCObjectList>& list : ObjectList()->Lists())
    {
        for (const std::shared_ptr<MCBaseObject> base : *list)
        {
            auto object = std::static_pointer_cast<MCGameObject>(base);

            if (object->ObjectClass == MCObjectClass::MiscTerrainObject)
            {
                overlays.push_back(std::static_pointer_cast<MCMiscTerrainObject>(object));
            }
            else if (object->PartId >= MCFirstStructurePartId)
            {
                objectsOnTile[(object->PartId - MCFirstStructurePartId) / MCStructurePartIdsPerTile]++;
            }
        }
    }

    REQUIRE(!overlays.empty());
    int32_t wrong = 0;
    int32_t shared = 0;

    for (const std::shared_ptr<MCMiscTerrainObject>& overlay : overlays)
    {
        const int32_t tile = overlay->BlockNumber * MCMapBlockTiles + overlay->VertexNumber;
        const auto found = objectsOnTile.find(tile);
        const int32_t before = found != objectsOnTile.end() ? found->second : 0;
        shared += before > 0 ? 1 : 0;
        wrong += overlay->PartId == MCStructurePartId(overlay->BlockNumber, overlay->VertexNumber, before) ? 0 : 1;
    }

    std::printf("  %zu walls, bridges and forests, %d on a tile with objects\n", overlays.size(), shared);
    CHECK_EQ(wrong, 0);
    CHECK(shared > 0);
    // A crowded tile's last number is every later structure's, not the next tile's first.
    CHECK_EQ(MCStructurePartId(2, 3, MCStructurePartIdsPerTile),
             MCStructurePartId(2, 3, MCStructurePartIdsPerTile - 1));
}

/// <summary>
/// Port-only (Redux HD; SPEC-editor.md's "What a map needs"): the editor holds a map to the game's limits, 232 computer
/// units (256 less the players' 24), 65,536 turrets and three drop zones a team, each past one a line in the map
/// maker's words.
/// </summary>
TEST_CASE("map editor: a match map past the game's limits is named, a line each")
{
    CHECK(MCMapPastLimits(MCMapContents{.Turrets = 65536, .Units = 232, .DropZones = {3, 3}}).empty());
    const std::vector<std::string> past =
        MCMapPastLimits(MCMapContents{.Turrets = 70000, .Units = 240, .DropZones = {3, 4}});
    REQUIRE_EQ(past.size(), 3u);
    CHECK_EQ(past[0], std::string("This map has 240 computer units; a match holds 232."));
    CHECK_EQ(past[1], std::string("This map has 70000 turrets; a match holds 65536."));
    CHECK_EQ(past[2], std::string("Team 2 has 4 drop zones; a team has 3."));
}

/// <summary>
/// Port-only (Redux HD; SPEC-editor.md's "What the map maker sees", 4): the status bar's counts and what the map needs,
/// in the words a room shows a player whose game lacks them, or ANY GAME within 1998's limits.
/// </summary>
TEST_CASE("map editor: the status bar counts a match map's units and turrets and names what it needs")
{
    CHECK((MCMapStatusOf(MCMapContents{.Turrets = 12}) ==
           MCMapStatus{.Units = "UNITS 0", .Turrets = "TURRETS 12", .Needs = "ANY GAME"}));
    CHECK((MCMapStatusOf(MCMapContents{
               .Turrets = 370, .ThirdSideBuildings = 370, .Units = 29, .ThirdSideUnits = 29, .ClearWeather = false}) ==
           MCMapStatus{.Units = "UNITS 29", .Turrets = "TURRETS 370", .Needs = "REDUX HD: TURRETS, UNITS, WEATHER"}));
    CHECK_EQ(MCMapStatusOf(MCMapContents{.Units = 2, .Night = true}).Needs, std::string("REDUX HD: UNITS, NIGHT"));
    CHECK_EQ(MCMapStatusOf(MCMapContents{.Units = 240}).Units, std::string("UNITS 240 (232 AT MOST)"));
    // Dusk needs nothing.
    CHECK_EQ(MCMapStatusOf(MCMapContents{}).Needs, std::string("ANY GAME"));
}

/// <summary>
/// Port-only (Redux HD; SPEC-editor.md's "The map's files"): the room packet the editor saves, 1998's Teditor\MPK.txt
/// filled as it always was and then given the map's keys (MCRoomPacketWithKeys), reads back in the game's own readers
/// as CHOOSE MAP and the room read it: its needs, its time limit (the template's figure replaced, or left out with no
/// limit), its starting values for MATCH OPTIONS, the rest of 1998's keys and its description. Saving again replaces
/// the keys rather than adding to them.
/// </summary>
TEST_CASE("map editor: a match map's room packet carries its needs, time limit and starting values")
{
    MCTestContextScope scope;
    MCMemoryFileSource& files = scope.Context().SetFiles(std::make_unique<MCMemoryFileSource>());
    const MCMapPacketKeys keys{
        .Needs = MCNeedsWords(MCMapNeedsOf(MCMapContents{.Units = 50, .ThirdSideUnits = 2, .ClearWeather = false})),
        .MissionTime = TwentyMinutes,
        .Options = {{"Sensors", "off"}, {"Pilot", "veteran"}, {"Lrms", "off"}}};
    CHECK_EQ(keys.Needs, std::string("ComputerUnits ManyUnits Renegades MoreUnits WeatherPlay"));
    const std::string filled = Filled(PacketTemplate, "zzedit", 900);
    const std::string text = MCRoomPacketWithKeys(filled, keys);

    // Only the keys changed: [Multiplayer]'s end and the block before FITend.
    CHECK(text.find("ul MissionTime = 900") == std::string::npos);
    CHECK(text.find("st MapFileName = \"zzedit\"\r\nst Needs = \"ComputerUnits ManyUnits Renegades MoreUnits "
                    "WeatherPlay\"\r\nul MissionTime = 1200\r\n\r\n[ResourcePoints]") != std::string::npos);
    CHECK(text.ends_with("ul NumWarriors=0\r\n\r\n[MatchOptions]\r\nst Sensors = \"off\"\r\nst Pilot = \"veteran\"\r\n"
                         "st Lrms = \"off\"\r\n\r\nFITend"));
    CHECK(text.starts_with(filled.substr(0, filled.find("ul MissionTime"))));

    files.AddFile(EditedPacket, PacketFile(text, "A third side, in the rain.\r\n"));
    const MCReadPacket read = ReadBack(EditedPacket);
    CHECK_EQ(read.Name, std::string("zzedit"));
    CHECK_EQ(read.Needs.Features, MCMatchFeature::ComputerUnits | MCMatchFeature::ManyUnits |
                                      MCMatchFeature::Renegades | MCMatchFeature::MoreUnits |
                                      MCMatchFeature::WeatherPlay);
    CHECK(read.Needs.Playable());
    CHECK(read.Seconds == std::optional<uint32_t>(TwentyMinutes));
    CHECK((read.Options ==
           MCMapOptions{.Set = MCMatchRule::NoSensors | MCMatchRule::PilotRanks | MCMatchRule::NoLrms,
                        .Rules = MCMatchRule::NoSensors | MCMatchRule::NoElitePilots | MCMatchRule::NoLrms}));
    CHECK_EQ(read.Team2Points, 300000u);
    CHECK_EQ(read.Description, std::string("A third side, in the rain.\r\n"));

    // The editor reads the starting values back from the packet it saved, as the map maker set them.
    CHECK((MCMapOptionsOfPacket(text) == keys.Options));
    CHECK((MCMapOptionsOfPacket("[MatchOptions]\r\nst SENSORS = \"Off\"\r\nst Sensors = \"on\"\r\nst Fog = \"on\"\r\n"
                                "st Pilot = \"ace\"\r\n[Planet]\r\nst Lrms = \"off\"\r\nFITend") ==
           std::vector<MCMapOptionValue>{{"Sensors", "off"}}));
    CHECK(MCMapOptionsOfPacket(filled).empty());

    // Saved again with other keys: the old ones gone, none twice; no limit, no needs, no starting values.
    CHECK_EQ(MCRoomPacketWithKeys(text, keys), text);
    const std::string plain = MCRoomPacketWithKeys(text, MCMapPacketKeys{});
    CHECK(plain.find("Needs") == std::string::npos);
    CHECK(plain.find("MissionTime") == std::string::npos);
    CHECK(plain.find("MatchOptions") == std::string::npos);
    files.AddFile(EditedPacket, PacketFile(plain, ""));
    const MCReadPacket anyGame = ReadBack(EditedPacket);
    CHECK_EQ(anyGame.Needs.Features, 0u);
    CHECK(!anyGame.Seconds.has_value());
    CHECK((anyGame.Options == MCMapOptions{}));

    // [Multiplayer] the last block: its keys go before FITend, which stays the text's last line.
    const std::string last = MCRoomPacketWithKeys("FITini\r\n[Multiplayer]\r\nst MapFileName = \"x\"\r\nFITend",
                                                  MCMapPacketKeys{.Needs = "Renegades", .MissionTime = TwentyMinutes});
    CHECK_EQ(last, std::string("FITini\r\n[Multiplayer]\r\nst MapFileName = \"x\"\r\nst Needs = \"Renegades\"\r\n"
                               "ul MissionTime = 1200\r\nFITend"));
    CHECK_EQ(MCMapNeedsOfPacket(last), std::string("Renegades"));
    CHECK_EQ(MCRoomPacketWithKeys(last, MCMapPacketKeys{.Needs = "Renegades", .MissionTime = TwentyMinutes}), last);
}

/// <summary>
/// Port-only (Redux HD): a Quick Save writes a match map's room packet but not its mission, so the packet keeps the needs
/// its last full save wrote (MCMapNeedsOfPacket), which describe the mission on disk: a map saved without computer units,
/// given some, then quick-saved still needs nothing of them, and its match plays the mission saved; its new time limit
/// and starting values go in as ever.
/// </summary>
TEST_CASE("map editor: a Quick Save's room packet keeps the needs of the mission its full save wrote")
{
    MCTestContextScope scope;
    MCMemoryFileSource& files = scope.Context().SetFiles(std::make_unique<MCMemoryFileSource>());
    const std::string filled = Filled(PacketTemplate, "zzedit", 900);
    const std::string units = MCNeedsWords(MCMapNeedsOf(MCMapContents{.Units = 4}));

    // A full save with no computer units, then a Quick Save once it has some.
    const std::string full = MCRoomPacketWithKeys(filled, MCMapPacketKeys{.MissionTime = TwentyMinutes});
    CHECK_EQ(MCMapNeedsOfPacket(full), std::string());
    const std::string quick = MCRoomPacketWithKeys(
        filled, MCMapPacketKeys{.Needs = MCMapNeedsOfPacket(full), .Options = {{"Sensors", "off"}}});
    files.AddFile(EditedPacket, PacketFile(quick, ""));
    const MCReadPacket read = ReadBack(EditedPacket);
    CHECK_EQ(read.Needs.Features, 0u);
    CHECK(!read.Seconds.has_value());
    CHECK((read.Options == MCMapOptions{.Set = MCMatchRule::NoSensors, .Rules = MCMatchRule::NoSensors}));

    // Saved in full with them, then quick-saved: the units' needs stay.
    const std::string withUnits = MCRoomPacketWithKeys(filled, MCMapPacketKeys{.Needs = units});
    CHECK_EQ(MCMapNeedsOfPacket(withUnits), units);
    CHECK_EQ(
        MCMapNeedsOfPacket(MCRoomPacketWithKeys(withUnits, MCMapPacketKeys{.Needs = MCMapNeedsOfPacket(withUnits)})),
        units);
    // Only [Multiplayer]'s Needs: a key of that name in another block isn't the map's.
    CHECK_EQ(MCMapNeedsOfPacket("[General]\r\nst Needs = \"Renegades\"\r\n[Multiplayer]\r\nst MissionName = \"x\"\r\n"),
             std::string());
    CHECK_EQ(MCMapNeedsOfPacket("[MULTIPLAYER]\r\n  st needs = \"ComputerUnits\" \r\nFITend"),
             std::string("ComputerUnits"));

    // The save's text read back to its FITend line (its description straight after), not to a FITend in its names (a
    // map named FITend1): its needs and starting values kept.
    constexpr std::string_view FitEnd = "FITend";
    const std::string named = MCRoomPacketWithKeys(Filled(PacketTemplate, "FITend1", 900),
                                                   MCMapPacketKeys{.Needs = units, .Options = {{"Sensors", "off"}}});
    const std::string saved = named + "A map named FITend1.\r\n";
    const std::string_view savedText = std::string_view(saved).substr(0, MCFitTextEnd(saved));
    CHECK_EQ(savedText.size(), named.size() - FitEnd.size());
    CHECK_EQ(MCMapNeedsOfPacket(savedText), units);
    CHECK((MCMapOptionsOfPacket(savedText) == std::vector<MCMapOptionValue>{{"Sensors", "off"}}));
    CHECK_EQ(MCFitTextEnd("  FITend \r\n"), 0u);
    constexpr std::string_view NameLine = "st Name = \"FITend\"";
    CHECK_EQ(MCFitTextEnd(NameLine), NameLine.size());
}

/// <summary>
/// Port-only (Redux HD): a match map opened in the editor has the points and time limit it was saved with, whatever its
/// name: the packet's text names the map before them, so a map named FITend1 lost its teams' points (100000 each in their
/// place, which its next save wrote for good), as one named after a key would.
/// </summary>
TEST_CASE("map editor: a match map's points and time limit read back whatever its name")
{
    for (const char* name : {"zzedit", "FITend1", "Team1Points7", "MissionTime5"})
    {
        const MCTest::Scope scope(name);
        const std::string saved =
            MCRoomPacketWithKeys(Filled(PacketTemplate, name, 900), MCMapPacketKeys{.MissionTime = TwentyMinutes}) +
            "ul Team1Points = 5 is in its description, after FITend.\r\n";
        const std::string_view text = std::string_view(saved).substr(0, MCFitTextEnd(saved));

        for (size_t team = 0; team < TeamPoints.size(); team++)
        {
            CHECK(MCMapNumberOfPacket(text, MCTeamPointsKeys[team]) == std::optional(TeamPoints[team]));
        }

        CHECK(MCMapNumberOfPacket(text, MCMissionTimeKey) == std::optional<long>(TwentyMinutes));
    }

    // No limit: no number, and the editor keeps its database's.
    const std::string unlimited = MCRoomPacketWithKeys(Filled(PacketTemplate, "zzedit", 0), MCMapPacketKeys{});
    CHECK(!MCMapNumberOfPacket(unlimited, MCMissionTimeKey).has_value());
    CHECK(!MCMapNumberOfPacket("[ResourcePoints]\r\nul Team1Points = many\r\n", MCTeamPointsKeys[0]).has_value());
}

/// <summary>
/// Port-only (Redux HD): the same with the game's own Teditor\MPK.txt (the install's), as the editor fills it.
/// </summary>
TEST_CASE("map editor: the install's room packet template takes a map's keys and reads back")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    std::ifstream file(MCFileSystem::Resolve("Teditor\\MPK.txt"), std::ios::binary);
    REQUIRE(file.good());
    const std::string original((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
    const MCMapPacketKeys keys{.Needs = MCNeedsWords(MCMatchFeature::ManyTurrets | MCMatchFeature::NightLights),
                               .MissionTime = TwentyMinutes,
                               .Options = {{"Artillery", "off"}}};
    const std::string text = MCRoomPacketWithKeys(Filled(original, "zzedit", TwentyMinutes), keys);

    MCTestContextScope scope;
    MCMemoryFileSource& files = scope.Context().SetFiles(std::make_unique<MCMemoryFileSource>());
    files.AddFile(EditedPacket, PacketFile(text, "Night falls."));
    const MCReadPacket read = ReadBack(EditedPacket);
    CHECK_EQ(read.Needs.Features, MCMatchFeature::ManyTurrets | MCMatchFeature::NightLights);
    CHECK(read.Seconds == std::optional<uint32_t>(TwentyMinutes));
    CHECK((read.Options == MCMapOptions{.Set = MCMatchRule::NoArtillery, .Rules = MCMatchRule::NoArtillery}));
    CHECK_EQ(read.Description, std::string("Night falls."));
}

/// <summary>
/// Port-only (Redux HD; SPEC-editor.md's "What the map maker sees", step 5): the editor's Match Options names each row
/// as the room's MATCH OPTIONS does, in its order: ARTILLERY to MOST SKILLED PILOT, then each weapon family's. BETTER
/// PATHFINDING is the host's alone: no map's play.
/// </summary>
TEST_CASE("map editor: Match Options names each row as the room does")
{
    constexpr auto firstRow = static_cast<size_t>(MCMatchOption::Artillery);
    constexpr size_t rowsBeforeWeapons = static_cast<size_t>(MCMatchOption::Pathfinding) - firstRow;
    static_assert(static_cast<size_t>(MCMatchOption::Weapons) == firstRow + rowsBeforeWeapons + 1);
    REQUIRE_EQ(MCMapOptionKeys.size(), rowsBeforeWeapons + WeaponFamilies.size());

    for (size_t row = 0; row < rowsBeforeWeapons; row++)
    {
        CHECK_EQ(MCMapOptionKeys[row].Label, MCOptionCapabilities[firstRow + row].Name);
    }

    for (size_t family = 0; family < WeaponFamilies.size(); family++)
    {
        CHECK_EQ(MCMapOptionKeys[rowsBeforeWeapons + family].Label, WeaponFamilies[family].Label);
    }
}

/// <summary>
/// Port-only (Redux HD; SPEC-editor.md's "The map's files"): the third side's keys the editor writes in the mission's
/// [Teams] block (MCThirdSideLines) read back by the game's reader (MCReadThirdSide): its name where it isn't Renegades,
/// the team it fights alongside; none for the Renegades as both teams' enemy. The name as the map maker typed it, kept
/// as a .FIT string can hold it.
/// </summary>
TEST_CASE("map editor: the third side's name and ally read back from the mission it writes")
{
    CHECK(MCThirdSideLines(MCThirdSide{}).empty());
    CHECK_EQ(MCThirdSideNameOf("  Star League Guard "), std::string("Star League Guard"));
    CHECK_EQ(MCThirdSideNameOf("The \"Black\" Widows\t"), std::string("The Black Widows"));
    CHECK_EQ(MCThirdSideNameOf(" \" "), std::string(MCRenegadesName));
    CHECK_EQ(MCThirdSideNameOf(std::string(40, 'x')).size(), MCThirdSideNameMost);

    MCTestContextScope scope;
    MCMemoryFileSource& files = scope.Context().SetFiles(std::make_unique<MCMemoryFileSource>());
    const auto roundTrip = [&files](const MCThirdSide& side)
    {
        std::string teams;

        for (const std::string& line : MCThirdSideLines(side))
        {
            teams += line + "\r\n";
        }

        files.AddFile("data\\missions\\zzedit.fit",
                      std::format("FITini\r\n[Teams]\r\nb AlliedTeam = False\r\n{}\r\n[Artillery]\r\n"
                                  "l NumLargeStrikes = 0\r\nFITend\r\n",
                                  teams));
        MCFitIniFile file;
        REQUIRE_EQ(file.Open("data\\missions\\zzedit.fit"), 0);
        REQUIRE_EQ(file.SeekBlock("Teams"), 0);
        return MCReadThirdSide(file, true);
    };

    CHECK((roundTrip(MCThirdSide{}) == MCThirdSide{}));
    const MCThirdSide guard{.Name = "Star League Guard", .Ally = MCForces::InnerSphereId};
    CHECK((roundTrip(guard) == guard));
    const MCThirdSide pirates{.Name = "Pirates", .Ally = MCForces::ClanId};
    CHECK((roundTrip(pirates) == pirates));
    const MCThirdSide renegadesWithTeam2{.Ally = MCForces::ClanId};
    CHECK((roundTrip(renegadesWithTeam2) == renegadesWithTeam2));
    CHECK((roundTrip(MCThirdSide{.Name = "Clan Wolf"}) == MCThirdSide{.Name = "Clan Wolf"}));
}

// Port-only (Redux HD; SPEC-editor.md's "What the map maker sees" 2): a map's units (network/MCMapUnits.h) group as the
// game holds them.
static_assert(MCUnitGroupSize == MCMoverGroup::MaxMovers);
static_assert(MCUnitGroups == MCCommander::MaxGroups);
static_assert(MCFirstUnitPartId == MCMover::FirstPartId);
static_assert(MCUnitPartId(MCForces::RenegadesCommander, MCUnitGroups - 1, MCUnitGroupSize - 1) < MCMover::EndPartId);

/// <summary>
/// Port-only (Redux HD; SPEC-editor.md's "What the map maker sees" 2): a unit's side as its row names it, the order the
/// editor writes each side's units in (the rows' Alignment descending, as it and the mission's writer read them back,
/// so the warriors' orders keep their numbers), and its team and commander in a match: the game's.
/// </summary>
TEST_CASE("map editor: a unit's side, its row's word and the order the sides are written in")
{
    for (const int32_t side : {MCMapSide::Team1, MCMapSide::Team2, MCMapSide::Third})
    {
        CHECK_EQ(MCUnitSideOf(MCUnitAlignmentOf(side)), side);
    }

    // A unit on no side is written as Team 1's, as 1998's "Other"; the database compares words in any case.
    CHECK_EQ(MCUnitAlignmentOf(MCMapSide::Neutral), MCUnitAlignment::Other);
    CHECK_EQ(MCUnitSideOf("CLAN"), MCMapSide::Team2);
    CHECK_EQ(MCUnitSideOf("third"), MCMapSide::Third);
    CHECK_EQ(MCUnitSideOf("Inner Sphere"), MCMapSide::Team1);

    std::vector<std::string> words;

    for (const int32_t side : MCUnitSidePasses)
    {
        std::string word(MCUnitAlignmentOf(side));
        std::ranges::transform(word, word.begin(), [](char c) { return static_cast<char>(std::tolower(c)); });
        words.push_back(word);
    }

    // The rows' own order, but for the units that join the player, which come last (MCUnitRowsOrder).
    CHECK_EQ(MCUnitSidePasses.back(), MCMapSide::Player);
    CHECK(std::is_sorted(words.begin(), words.end() - 1, std::greater<>()));
    CHECK(std::ranges::adjacent_find(words) == words.end());

    CHECK_EQ(MCMatchUnitTeam(MCMapSide::Team1), MCForces::InnerSphereId);
    CHECK_EQ(MCMatchUnitTeam(MCMapSide::Team2), MCForces::ClanId);
    CHECK_EQ(MCMatchUnitTeam(MCMapSide::Third), MCForces::RenegadesId);

    for (const int32_t side : MCUnitSidePasses)
    {
        CHECK_EQ(MCMatchUnitCommander(side), MCForces::ComputerCommander(MCMatchUnitTeam(side)));
    }
}

/// <summary>
/// Port-only (Redux HD): the force groups the editor gives units at save, as 1998's editor gave them: an objective's
/// units share its group, the others fill the free groups twelve at a time; a unit two objectives name is in the
/// second's group and counts in both; past the groups, none.
/// </summary>
TEST_CASE("map editor: units go in force groups as 1998's editor put them")
{
    constexpr int32_t Groups1998 = 12;
    const std::vector<MCUnitToGroup> units = {
        {.Side = MCMapSide::Team2, .Objectives = {0}},    {.Side = MCMapSide::Team2},
        {.Side = MCMapSide::Team2, .Objectives = {0}},    {.Side = MCMapSide::Team1},
        {.Side = MCMapSide::Team2, .Objectives = {0, 1}}, {.Side = MCMapSide::Team2, .Objectives = {0}},
    };

    // 1998's left the third place of the first group to the unit that is in the third group, and its mission's writer
    // closed the gap.
    const std::vector<MCUnitPlace> expected = {{0, 0}, {1, 0}, {0, 1}, {0, 0}, {2, 0}, {0, 2}};
    CHECK(MCGroupUnits(units, MCUnitGroups) == expected);

    // Those the 12 groups of 1998's editor held keep them; the units past them had none.
    CHECK(MCGroupUnits(units, Groups1998) == expected);
    std::vector<MCUnitToGroup> objectives;

    for (int32_t objective = 0; objective <= Groups1998; objective++)
    {
        objectives.push_back({.Objectives = {objective}});
    }

    CHECK_EQ(MCGroupUnits(objectives, Groups1998).back().Group, -1);
    CHECK_EQ(MCGroupUnits(objectives, MCUnitGroups).back().Group, Groups1998);

    // A map's 232 units on one side, no objective naming any: every one in a group of its own twelve.
    const std::vector<MCUnitPlace> most =
        MCGroupUnits(std::vector<MCUnitToGroup>(static_cast<size_t>(MCMapLimit::ComputerUnits)), MCUnitGroups);
    CHECK((most.back() == MCUnitPlace{(MCMapLimit::ComputerUnits - 1) / MCUnitGroupSize,
                                      (MCMapLimit::ComputerUnits - 1) % MCUnitGroupSize}));

    // Thirteen units no objective names: twelve in the first group, the last in the next.
    const std::vector<MCUnitPlace> loose = MCGroupUnits(std::vector<MCUnitToGroup>(13), MCUnitGroups);
    CHECK((loose[11] == MCUnitPlace{0, 11}));
    CHECK((loose[12] == MCUnitPlace{1, 0}));

    // A group with a unit that keeps its place has the gaps it had: a script knows its units by them.
    const std::vector<MCUnitPlace> kept =
        MCGroupUnits({{.Kept = MCUnitPlace{0, 1}}, {.Kept = MCUnitPlace{0, 4}}, {}}, MCUnitGroups);
    CHECK((kept == std::vector<MCUnitPlace>{{0, 1}, {0, 4}, {1, 0}}));

    // One group: the first objective's takes it; the other objective's unit gets none.
    const std::vector<MCUnitPlace> full = MCGroupUnits({{.Objectives = {0}}, {.Objectives = {1}}}, 1);
    CHECK_EQ(full[1].Group, -1);
}

/// <summary>Port-only (Redux HD): the time a unit comes in at, as the map maker types it in Unit Settings.</summary>
TEST_CASE("map editor: a unit's time to come in, as typed")
{
    CHECK(MCUnitEntryTimeOf("3:00") == std::optional<int32_t>(180));
    CHECK(MCUnitEntryTimeOf(" 12:30\t") == std::optional<int32_t>(750));
    CHECK(MCUnitEntryTimeOf("3") == std::optional<int32_t>(180));
    CHECK(MCUnitEntryTimeOf("0:45") == std::optional<int32_t>(45));
    CHECK(MCUnitEntryTimeOf("99:59") == std::optional<int32_t>(MCUnitEntry::Latest));

    for (const std::string_view wrong :
         {"", " ", "0:00", "0", "3:5", "3:60", "100:00", "1:00:00", "a:00", "-1:00", "3:00x", ":30", "3:"})
    {
        CHECK_EQ(MCUnitEntryTimeOf(wrong).value_or(0), 0);
    }

    CHECK_EQ(MCUnitEntryTimeText(180), std::string("3:00"));
    CHECK_EQ(MCUnitEntryTimeText(45), std::string("0:45"));
    CHECK_EQ(MCUnitEntryTimeText(MCUnitEntry::Latest), std::string("99:59"));

    // A row's Exists and EntryTime: in play where it exists; 1998's missions' units not in play are out of play.
    CHECK_EQ(MCUnitEntryOf(true, true, 180), MCUnitEntry::InPlay);
    CHECK_EQ(MCUnitEntryOf(false, true, 0), MCUnitEntry::OutOfPlay);
    CHECK_EQ(MCUnitEntryOf(false, true, 180), 180);
    CHECK_EQ(MCUnitEntryOf(true, false, 0), MCUnitEntry::Asleep);
    CHECK(MCUnitExistsAtStart(MCUnitEntry::InPlay));
    CHECK(MCUnitExistsAtStart(MCUnitEntry::Asleep));
    CHECK(!MCUnitIsAwake(MCUnitEntry::Asleep));
    CHECK(MCUnitIsAwake(MCUnitEntry::InPlay));
    CHECK(!MCUnitExistsAtStart(MCUnitEntry::OutOfPlay));
    CHECK(!MCUnitExistsAtStart(180));
}

/// <summary>
/// Port-only (Redux HD; SPEC-editor.md's "The map's files"): a match map's computer units as the editor writes them in
/// its mission, after its [Campaign] block, read back by the game's reader (MCReadComputerUnits) on their sides, in play
/// or not, with their pilots, brains and groups; then written into a match's start file (MCWriteComputerUnits) and
/// numbered there as the scenario's load numbers them (MCScenario::LoadGroups): the numbers the editor shows.
/// </summary>
TEST_CASE("map editor: a match map's computer units read back and numbered as the game reads them")
{
    const auto unit = [](int32_t side, int32_t group, int32_t role, uint32_t objectNumber, int32_t entry)
    {
        return MCMissionUnit{.Slot = {.Side = side, .Group = group, .Role = role},
                             .ObjectNumber = objectNumber,
                             .ControlDataType = 1,
                             .ObjectProfile = std::format("PM{}", objectNumber),
                             .TypeName = "Atlas",
                             .Profile = std::format("PMW000{}", objectNumber % 100),
                             .Brain = side == MCMapSide::Third ? "guardbrain" : "attackbrain",
                             .X = 128.0 * objectNumber,
                             .Y = -640.0,
                             .Rotation = 135.0,
                             .Entry = entry};
    };

    // In the mission's order: the third side's, Team 1's (its force groups 0 and 2), Team 2's (its group 5 only).
    const std::vector<MCMissionUnit> units = {
        unit(MCMapSide::Third, 0, 0, 31, MCUnitEntry::InPlay),    unit(MCMapSide::Third, 0, 1, 32, 180),
        unit(MCMapSide::Team1, 0, 0, 41, MCUnitEntry::InPlay),    unit(MCMapSide::Team1, 0, 1, 42, MCUnitEntry::InPlay),
        unit(MCMapSide::Team1, 2, 0, 43, MCUnitEntry::OutOfPlay), unit(MCMapSide::Team2, 5, 0, 51, MCUnitEntry::InPlay),
    };

    const MCMissionUnitsText written = MCMatchUnitsText(units, "zzeditParams");
    REQUIRE(written.Error.empty());
    REQUIRE_EQ(written.PartIds.size(), units.size());
    std::vector<MCUnitSlot> slots;
    std::ranges::transform(units, std::back_inserter(slots), &MCMissionUnit::Slot);
    CHECK(MCUnitPartIds(slots, true) == written.PartIds);
    // Team 1's second force group is the mission's group 1; Team 2's only one its group 0.
    CHECK_EQ(written.PartIds[4], MCUnitPartId(MCForces::ComputerCommander(MCForces::InnerSphereId), 1, 0));
    CHECK_EQ(written.PartIds[5], MCUnitPartId(MCForces::ComputerCommander(MCForces::ClanId), 0, 0));
    CHECK_EQ(MCUnitNumberText(written.PartIds[1]), std::string("Unit 0xe01"));

    // The mission as the editor writes it (its lines' ends CRLF), the units after [Campaign].
    std::string text =
        "FITini\n[Teams]\nb AlliedTeam = FALSE\n\n[Campaign]\nl NumDropZones = 6\n\n" + written.Text + "FITend\n";
    std::string fit;

    for (const char c : text)
    {
        fit += c == '\n' ? std::string("\r\n") : std::string(1, c);
    }

    // Its orders file (the warriors folder's, as the editor's save writes it): orders for the second warrior only, the
    // third side's unit coming in at 3:00.
    constexpr int32_t OrderedWarrior = 2;
    const MCBrainParameters orders{.Cells = {{.Cell = 2, .Value = 300.0f}}, .Statics = {}};
    MCTestContextScope scope;
    MCMemoryFileSource& files = scope.Context().SetFiles(std::make_unique<MCMemoryFileSource>());
    files.AddFile("data\\missions\\zzunits.fit", fit);
    files.AddFile(GamePath(WarriorPath, "zzeditParams", ".fit"),
                  std::format("FITini\r\n{}FITend\r\n", MCBrainParametersText(orders, OrderedWarrior)));
    MCFitIniFile mission;
    REQUIRE_EQ(mission.Open("data\\missions\\zzunits.fit"), 0);
    REQUIRE_EQ(mission.SeekBlock("Warriors"), 0);
    CHECK_EQ(mission.Read<std::string>("BrainParameterFile").value_or(""), std::string("zzeditParams"));
    const MCComputerUnits read = MCReadComputerUnits(mission);
    REQUIRE_EQ(read.Units.size(), units.size());

    // The orders reach the unit the editor numbered that warrior, and no other.
    for (const MCComputerUnit& got : read.Units)
    {
        CHECK_EQ(got.Orders.has_value(), static_cast<int32_t>(got.Part.Pilot) == OrderedWarrior);
    }

    CHECK(read.Units[OrderedWarrior - 1].Orders == std::optional<MCBrainParameters>(orders));
    // Of MCUnitSidePasses' sides, in its order: the player's own are Team 1's to the game.
    constexpr std::array<int32_t, MCUnitSidePasses.size()> GameSides = {2, 0, 1, 0};

    for (size_t index = 0; index < units.size(); index++)
    {
        const MCComputerUnit& got = read.Units[index];
        const MCMissionUnit& made = units[index];
        CHECK_EQ(got.Part.TeamId, MCMatchUnitTeam(made.Slot.Side));
        CHECK_EQ(got.Side, GameSides[static_cast<size_t>(std::distance(
                               MCUnitSidePasses.begin(), std::ranges::find(MCUnitSidePasses, made.Slot.Side)))]);
        CHECK_EQ(got.Part.ObjNumber, made.ObjectNumber);
        CHECK_EQ(got.Part.ProfileName, made.ObjectProfile);
        CHECK_EQ(got.Part.Exists, made.Entry == MCUnitEntry::InPlay ? 1 : 0);
        CHECK_EQ(got.Part.Active, 1);
        CHECK_EQ(got.Part.Position[0], static_cast<float>(made.X));
        CHECK_EQ(got.Part.Rotation, static_cast<float>(made.Rotation));
        CHECK_EQ(got.Profile, made.Profile);
        CHECK_EQ(got.Brain, made.Brain);
    }

    const std::vector<std::vector<size_t>> thirdGroups{{0, 1}};
    const std::vector<std::vector<size_t>> team1Groups{{2, 3}, {4}};
    const std::vector<std::vector<size_t>> team2Groups{{5}};
    CHECK(read.Groups[2] == thirdGroups);
    CHECK(read.Groups[0] == team1Groups);
    CHECK(read.Groups[1] == team2Groups);

    // In a match's start file after nine players' parts, each unit numbered as the load numbers its group's mates.
    constexpr int32_t FirstPart = 10;
    const MCComputerUnitsText start = MCWriteComputerUnits(read, FirstPart, FirstPart, 2);
    files.AddFile("data\\missions\\zzstart.fit",
                  "FITini\n" + start.Warriors + start.Parts + start.Groups + "\nFITend\n");
    MCFitIniFile match;
    REQUIRE_EQ(match.Open("data\\missions\\zzstart.fit"), 0);
    std::vector<int32_t> numbered(units.size(), -1);

    for (const int32_t team : MCComputerUnits::TeamIds)
    {
        const int32_t commander = MCForces::ComputerCommander(team);

        for (int32_t group = 0; match.SeekBlock(std::format("Commander{}Group:{}", commander, group)) == 0; group++)
        {
            std::array<int32_t, MCUnitGroupSize> mates{};
            REQUIRE(match.ReadArray<int32_t>("Mates", mates).has_value());

            for (int32_t slot = 0; slot < MCUnitGroupSize; slot++)
            {
                if (mates[static_cast<size_t>(slot)] > 0)
                {
                    numbered[static_cast<size_t>(mates[static_cast<size_t>(slot)] - FirstPart)] =
                        MCFirstUnitPartId + commander * MCUnitPartIdsPerCommander + group * MCMoverGroup::MaxMovers +
                        slot;
                }
            }
        }
    }

    CHECK(numbered == written.PartIds);

    // A group past twelve, and a side past its groups, are refused.
    std::vector<MCMissionUnit> crowded(13, unit(MCMapSide::Team2, 0, 0, 51, MCUnitEntry::InPlay));

    for (size_t index = 0; index < crowded.size(); index++)
    {
        crowded[index].Slot.Role = static_cast<int32_t>(index);
    }

    CHECK(!MCMatchUnitsText(crowded, "").Error.empty());
    CHECK(!MCMatchUnitsText({unit(MCMapSide::Team1, MCUnitGroups, 0, 41, 0)}, "").Error.empty());
}

/// <summary>
/// Port-only (Redux HD): a single-player mission's units numbered as its load numbers them: the enemy's under commander
/// 1, the allies' under 2, each group the force group 1998's writer names it by.
/// </summary>
TEST_CASE("map editor: a single-player mission's units numbered as its load numbers them")
{
    const std::vector<MCUnitSlot> units = {{.Side = MCMapSide::Team1, .Group = 0, .Role = 0},
                                           {.Side = MCMapSide::Team2, .Group = 1, .Role = 0},
                                           {.Side = MCMapSide::Team1, .Group = 0, .Role = 1},
                                           {.Side = MCMapSide::Team2, .Group = -1}};
    const std::vector<int32_t> expected = {MCUnitPartId(2, 0, 0), MCUnitPartId(1, 1, 0), MCUnitPartId(2, 0, 1), -1};
    CHECK(MCUnitPartIds(units, false) == expected);
    CHECK_EQ(MCUnitNumberText(-1), std::string("Unit -"));

    // A unit keeps its number when the one before it in its group is gone; a match map's are numbered without gaps.
    const std::vector<MCUnitSlot> gap = {{.Side = MCMapSide::Team2, .Group = 3, .Role = 2},
                                         {.Side = MCMapSide::Team2, .Group = 3, .Role = 5}};
    CHECK((MCUnitPartIds(gap, false) == std::vector<int32_t>{MCUnitPartId(1, 3, 2), MCUnitPartId(1, 3, 5)}));
    CHECK((MCUnitPartIds(gap, true) == std::vector<int32_t>{MCUnitPartId(7, 0, 0), MCUnitPartId(7, 0, 1)}));
}

/// <summary>
/// Port-only (Redux HD): units that join the player. The game puts them after those the player brings, whose lances say
/// what numbers they have, so a script finds the first one's as it starts; 'Mechs first, for their pilots.
/// </summary>
TEST_CASE("map editor: units that join the player have one group, numbered from what the script finds")
{
    constexpr int32_t First = MCUnitPartId(0, MCPlayersUnitGroup, 0);
    const std::vector<MCUnitToGroup> units = {
        {.Side = MCMapSide::Player, .IsVehicle = true},
        {.Side = MCMapSide::Team2},
        {.Side = MCMapSide::Player, .Objectives = {0}},
        {.Side = MCMapSide::Player, .Kept = MCUnitPlace{.Group = MCPlayersUnitGroup, .Role = 0}},
    };

    const std::vector<MCUnitPlace> places = MCGroupUnits(units, MCUnitGroups);
    std::vector<MCUnitSlot> slots;

    for (size_t i = 0; i < units.size(); i++)
    {
        slots.push_back({.Side = units[i].Side, .Group = places[i].Group, .Role = places[i].Role});
    }

    CHECK((MCUnitPartIds(slots, false) ==
           std::vector<int32_t>{First + 2, MCUnitPartId(1, places[1].Group, places[1].Role), First + 1, First}));

    CHECK_EQ(MCPartInScript(First), "JoiningUnits");
    CHECK_EQ(MCPartInScript(First + 3), "(JoiningUnits + 3)");
    CHECK_EQ(MCPartInScript(First + MCUnitsForPlayer), std::to_string(First + MCUnitsForPlayer));
    CHECK_EQ(MCPartInScript(MCUnitPartId(1, 0, 0)), "896");
    CHECK_EQ(MCUnitNumberText(First + 1), "Unit JoiningUnits + 1");
    CHECK(
        (MCFindJoiningUnits() ==
         std::vector<std::string>{"JoiningUnits = 512;", "if (objectExists(524) == 1) then JoiningUnits = 524; endif;",
                                  "if (objectExists(536) == 1) then JoiningUnits = 536; endif;"}));

    // The first and the last of a kind trade places.
    CHECK((MCJoiningPlaces({true, true, true}) == std::vector<size_t>{2, 1, 0}));
    CHECK((MCJoiningPlaces({false, true, false, true}) == std::vector<size_t>{2, 3, 0, 1}));
    CHECK((MCJoiningPlaces({}).empty()));
}

TEST_CASE("map editor: only a unit that focuses its fire has that in its script, on the orders it fights in")
{
    MCScriptUnitOrders guard{
        .Number = 1, .Name = "Guard", .Orders = {{.Do = MCUnitOrder::Attack}, {.Do = MCUnitOrder::DestroyUnit}}};
    const MCScriptUnitOrders other{.Number = 2, .Name = "Other", .Orders = {{.Do = MCUnitOrder::Attack}}};
    const std::string without = MCOrdersScript({guard, other}, {});
    CHECK(!without.contains("FocusFire"));
    CHECK(without.contains("Prefer(Unit, 99999.0);"));
    CHECK(!without.contains("Shared"));
    CHECK(!without.contains("{"));

    guard.Mates = MCScriptMates{.First = 3584, .Last = 3623};
    const std::string with = MCOrdersScript({guard, other}, {});
    constexpr std::string_view Call = "        if ((Order <> 2)) then\n            FocusFire(3584, 3623);\n";
    CHECK(with.contains(Call));
    CHECK_EQ(with.find("FocusFire(3584"), with.rfind("FocusFire("));
    // It has room for as many enemies as there are units to fire at them.
    CHECK(with.contains("integer[40] Enemies;"));

    // One with neither has the lines it had before there was either.
    const std::string neither = MCOrdersScript({other}, {});
    CHECK(neither.contains("            MakeTarget(Unit, 99999.0);\n            Stage = 2;\n"));
    CHECK(neither.contains("        LastCause = 0;\n\nendfunction;\n\n//--"));
    CHECK(!neither.contains("Rate("));
    CHECK(!with.contains("{"));
}

TEST_CASE("map editor: a unit that goes after another as after any enemy doesn't fight it first")
{
    constexpr int32_t First = 3584;
    constexpr int32_t Second = 3585;
    const MCScriptUnitOrders picky{
        .Number = 1, .Name = "Picky", .Orders = {{.Do = MCUnitOrder::DestroyUnit, .Target = First}}};
    const MCScriptUnitOrders plain{
        .Number = 2, .Name = "Plain", .Orders = {{.Do = MCUnitOrder::DestroyUnit, .AnyEnemy = true, .Target = Second}}};
    const std::string both = MCOrdersScript({picky, plain}, {});
    CHECK(both.contains("        if (NOT AnyEnemy) then\n            Prefer(Unit, 99999.0);\n        endif;\n"));
    CHECK(both.contains("static boolean AnyEnemy;"));
    CHECK(both.contains("AnyEnemy = FALSE;\n                GoAfter(3584);"));
    CHECK(both.contains("AnyEnemy = TRUE;\n                GoAfter(3585);"));
    CHECK(!both.contains("{"));

    // A script with one way alone has no need to tell them apart.
    CHECK(!MCOrdersScript({picky}, {}).contains("AnyEnemy"));
    const std::string neither = MCOrdersScript({plain}, {});
    CHECK(!neither.contains("AnyEnemy"));
    CHECK(!neither.contains("Prefer("));
}

TEST_CASE("map editor: a unit's script has how it chooses and follows its enemies only where its orders say so")
{
    MCScriptUnitOrders guard{.Number = 1,
                             .Name = "Guard",
                             .Orders = {{.Do = MCUnitOrder::GoTo, .Engage = 150, .Path = {{.X = 1, .Y = 2}}},
                                        {.Do = MCUnitOrder::Attack, .Engage = 150}}};
    const std::string without = MCOrdersScript({guard}, {});
    const auto countOf = [](const std::string& text, std::string_view words)
    {
        size_t count = 0;

        for (size_t at = text.find(words); at != std::string::npos; at = text.find(words, at + 1))
        {
            count++;
        }

        return count;
    };

    CHECK_EQ(countOf(without, "SetDisEngageRadius("), size_t{1});
    CHECK(!without.contains("SetMinimumActionRating("));

    guard.Orders[0].Chase = 400;
    const std::string chases = MCOrdersScript({guard}, {});
    CHECK(chases.contains(
        "                    Begin(FALSE, 0, 150.0, FALSE);\n                    SetDisEngageRadius(400.0);\n"));
    CHECK_EQ(countOf(chases, "SetDisEngageRadius("), size_t{2});
    CHECK(!chases.contains("SetMinimumActionRating("));

    // It never lets go of one nearer than it goes for.
    guard.Orders[0].Engage = 900;
    CHECK(MCOrdersScript({guard}, {}).contains("SetDisEngageRadius(900.0);\n"));

    // One order's least value isn't the next one's; past the last, it goes on as in that.
    guard.Orders[0].LeastValue = 200;
    const std::string chooses = MCOrdersScript({guard}, {});
    CHECK_EQ(countOf(chooses, "SetMinimumActionRating(200.0);"), size_t{1});
    CHECK_EQ(countOf(chooses, "SetMinimumActionRating(1.0);"), size_t{2});
}

TEST_CASE("map editor: a unit goes on with orders that an event gives it once only from others")
{
    MCScriptUnitOrders guard{
        .Number = 1, .Name = "Guard", .Orders = {{.Do = MCUnitOrder::GoTo, .Path = {{.X = 1, .Y = 2}}}}};
    guard.Given = {{.Number = 1, .Orders = {{.Do = MCUnitOrder::Attack}}}};
    constexpr std::string_view GoesOn = "GoOn";
    CHECK(!MCOrdersScript({guard}, {}).contains(GoesOn));

    // It may be on them when they come again, or on another's like them.
    guard.Given.front().Again = true;
    CHECK(MCOrdersScript({guard}, {}).contains(GoesOn));
    guard.Given.front().Again = false;
    guard.Given.push_back({.Number = 2, .Orders = guard.Given.front().Orders});
    CHECK(MCOrdersScript({guard}, {}).contains(GoesOn));
}

TEST_CASE("map editor: a match's units tell every game the order they begin, as far as one number goes")
{
    const auto unitOf = [](int32_t number, size_t orders)
    {
        return MCScriptUnitOrders{
            .Number = number, .Name = "Guard", .Orders = std::vector(orders, MCScriptOrder{.Do = MCUnitOrder::Attack})};
    };

    // A solo mission's says nothing.
    std::vector<MCScriptUnitOrders> units = {unitOf(2, 1), unitOf(5, 3)};
    const std::string solo = MCOrdersScript(units, {});
    CHECK(!solo.contains("sendMessage"));
    CHECK(!solo.contains(MCOrdersTold::OrderName));
    CHECK(!solo.contains("{"));

    // Units 0 to 5, whose orders are numbered to 4: the end of a list has a number too.
    const std::optional<MCOrdersTold> told = MCOrdersTold::Of(units);
    REQUIRE(told.has_value());
    CHECK_EQ(told->Units, 6);
    CHECK_EQ(told->Orders, 5);
    const std::string match = MCOrdersScript(units, {}, told);
    CHECK(match.contains("sendMessage(1, UnitNumber * 5 + Order - 32000);"));
    CHECK(!match.contains("{"));
    CHECK_EQ(told->Message(), "MsgCode = (MsgParams + 32000) / 5; UnitsOrder[MsgCode] = (MsgParams + 32000) MOD 5; "
                              "UnitsOrderSince[MsgCode] = gettime;");

    // An event's come after the unit's own.
    units.front().Given = {{.Number = 1, .Orders = unitOf(0, 4).Orders}};
    CHECK_EQ(MCOrdersTold::Of(units)->Orders, 8);

    // As many units as a match holds, each with its own sixteen and fifteen lists as long that events give.
    constexpr size_t OrdersMost = MCMissionLimit::Orders;
    const auto withGiven = [&](size_t lists)
    {
        MCScriptUnitOrders unit = unitOf(232, OrdersMost);
        unit.Given.assign(lists, {.Number = 1, .Orders = unit.Orders});
        return MCOrdersTold::Of({unit});
    };

    CHECK(withGiven(15).has_value());
    CHECK(!withGiven(16).has_value());
    CHECK(!MCOrdersTold::Of({}).has_value());
}

TEST_CASE("map editor: a match script's events past code 239 share the last ten codes, the parameter carrying which")
{
    using namespace MCScriptEvents;
    // 239 codes an event to itself, then 10 shared by 250 each; 250 to 255 stay the alarms' and the end music's.
    CHECK_EQ(LastOwnCode, 239);
    CHECK_EQ(EventsPerSharedCode, 250);
    CHECK_EQ(MaxEvents, 2739);
    static_assert(EventsPerSharedCode * ParamValues <= 2 * ParamLimit + 1);

    CHECK(MCScriptEventCodeOf(0) == std::nullopt);
    CHECK((MCScriptEventCodeOf(1) == MCScriptEventCode{.Code = 1}));
    CHECK((MCScriptEventCodeOf(239) == MCScriptEventCode{.Code = 239}));
    CHECK((MCScriptEventCodeOf(240) == MCScriptEventCode{.Code = 240, .Place = 0}));
    CHECK((MCScriptEventCodeOf(489) == MCScriptEventCode{.Code = 240, .Place = 249}));
    CHECK((MCScriptEventCodeOf(490) == MCScriptEventCode{.Code = 241, .Place = 0}));
    CHECK((MCScriptEventCodeOf(MaxEvents) == MCScriptEventCode{.Code = LastCode, .Place = 249}));
    CHECK(MCScriptEventCodeOf(MaxEvents + 1) == std::nullopt);

    // An event with its own code sends its value as it is; a shared code's adds its place and the offset.
    CHECK_EQ(MCScriptEventSend(7, "ObjectSide(Gate_1)"), std::string("sendMessage(7,ObjectSide(Gate_1))"));
    CHECK_EQ(MCScriptEventSend(240, "0"), std::string("sendMessage(240,(0)-31872)"));
    CHECK_EQ(MCScriptEventSend(MaxEvents, "X"), std::string("sendMessage(249,(X)+31872)"));
    // One left out sends a code no case runs.
    CHECK_EQ(MCScriptEventSend(0, "0"), std::string("sendMessage(0,0)"));
}

TEST_CASE("map editor: handleMessage's cases, an event's own code or its place in a shared one")
{
    using namespace MCScriptEvents;
    MCScriptEventCases cases;
    std::vector<MCScriptLine> lines;
    CHECK(cases.Close().empty());

    // The first events as 1998's editor wrote them: a case each, ended before the next starts.
    CHECK_EQ(cases.Open(lines), 1);
    CHECK((lines == std::vector<MCScriptLine>{{18, "Case 1:"}, {}}));
    CHECK_EQ(cases.BodyColumn(), 24);
    lines.clear();
    CHECK_EQ(cases.Open(lines), 2);
    CHECK((lines == std::vector<MCScriptLine>{{24, "endcase;"}, {}, {18, "Case 2:"}, {}}));

    while (cases.Events() < LastOwnCode)
    {
        cases.Open(lines);
    }

    // The first shared code: its case unpacks the parameter and switches on the event's place.
    lines.clear();
    CHECK_EQ(cases.Open(lines), LastOwnCode + 1);
    const std::vector<MCScriptLine> sharedStart = {
        {24, "endcase;"},
        {},
        {18, "Case 240:"},
        {},
        {24, "// Events share this code: MsgParams + 32000 is 256 times the event's place, plus its own value + 128."},
        {24, "MsgParams = MsgParams + 32000;"},
        {24, "MsgCode = MsgParams / 256;"},
        {24, "MsgParams = (MsgParams MOD 256) - 128;"},
        {24, "switch (MsgCode)"},
        {30, "case 0:"}};
    CHECK(lines == sharedStart);
    CHECK_EQ(cases.BodyColumn(), 36);
    lines.clear();
    CHECK_EQ(cases.Open(lines), LastOwnCode + 2);
    CHECK((lines == std::vector<MCScriptLine>{{36, "endcase;"}, {30, "case 1:"}}));
    const std::vector<MCScriptLine> sharedEnd = {{36, "endcase;"}, {24, "endswitch;"}, {24, "endcase;"}, {}};
    CHECK(cases.Close() == sharedEnd);

    // Past the room there is, an event is left out: no lines, and counted.
    while (cases.Events() < MaxEvents)
    {
        cases.Open(lines);
    }

    lines.clear();
    CHECK_EQ(cases.Open(lines), 0);
    CHECK(lines.empty());
    CHECK_EQ(cases.LeftOut(), 1);
    CHECK_EQ(cases.Events(), MaxEvents);
    CHECK(cases.Close() == sharedEnd);
}

namespace
{
    /// <summary>What <paramref name="typed"/> finds in <paramref name="names"/>, as "name" or "kind: " for one without.</summary>
    std::vector<std::string> Found(const std::vector<MCSearchName>& names, std::string_view typed)
    {
        std::vector<std::string> found;

        for (const size_t index : MCSearchNames(names, typed))
        {
            found.push_back(names[index].Name.empty() ? names[index].Kind + ":" : names[index].Name);
        }

        return found;
    }

    /// <summary>A mission with nothing wrong with it: an objective, a drop zone and a unit.</summary>
    MCMapFacts SoundMission()
    {
        return {.Objectives = {1, 0}, .DropZones = {1, 0}, .Units = 1};
    }

    /// <summary>A match map with nothing wrong with it: an objective and three drop zones a team.</summary>
    MCMapFacts SoundMatch()
    {
        MCMapFacts map{.IsMatch = true, .Objectives = {1, 1}, .DropZones = {3, 3}};
        map.Contents.DropZones = map.DropZones;
        return map;
    }

    /// <summary>The problems' sentences, those that stop the save marked with a "!".</summary>
    std::vector<std::string> Sentences(const std::vector<MCMapProblem>& problems)
    {
        std::vector<std::string> sentences;

        for (const MCMapProblem& problem : problems)
        {
            sentences.push_back((MCStopsSave(problem.Kind) ? "! " : "") + problem.Sentence);
        }

        return sentences;
    }
}

TEST_CASE("map editor: a search shows names that start with what's typed, then words, then the rest")
{
    // The lists' own order: the gates as BaseMaker has them, then others.
    const std::vector<MCSearchName> names = {
        {"Large Gate Control", "BaseMaker"},
        {"Gate Control", "BaseMaker"},
        {"Large Gate", "BaseMaker"},
        {"Gate", "BaseMaker"},
        {"Floodgate", "Industrial"},
        {"Turret Control", "BaseMaker"},
        {"LRM Turret", "Turrets"},
        {"Bunker", "Turrets (Port Arthur)"},
        {"Mech Repair Bay", "Military Buildings I"},
        {"", "Regular Wall"},
    };

    CHECK((Found(names, "gate") ==
           std::vector<std::string>{"Gate Control", "Gate", "Large Gate Control", "Large Gate", "Floodgate"}));
    // Any case, blanks round it, and the words in any order.
    CHECK((Found(names, "  GATE   control ") == std::vector<std::string>{"Gate Control", "Large Gate Control"}));
    CHECK((Found(names, "control gate") == std::vector<std::string>{"Large Gate Control", "Gate Control"}));
    // Every word has to match, a part of one too.
    CHECK((Found(names, "rep bay") == std::vector<std::string>{"Mech Repair Bay"}));
    CHECK((Found(names, "air") == std::vector<std::string>{"Mech Repair Bay"}));
    CHECK(Found(names, "repair gate").empty());
    // A kind finds its pieces, after those named so; a word may be in the name and another in the kind.
    CHECK((Found(names, "turret") == std::vector<std::string>{"Turret Control", "LRM Turret", "Bunker"}));
    CHECK((Found(names, "bunker (port") == std::vector<std::string>{"Bunker"}));
    CHECK((Found(names, "wall") == std::vector<std::string>{"Regular Wall:"}));
    // Nothing typed finds nothing.
    CHECK(Found(names, "").empty());
    CHECK(Found(names, " \t ").empty());
    CHECK(MCSearchNames({}, "gate").empty());
}

TEST_CASE("map editor: a wall that joins up is one piece, whichever way it turns")
{
    constexpr int32_t None = -1;
    constexpr int32_t Wall = 1;
    constexpr int32_t Bridge = 7;
    // clang-format off
    const std::vector<int32_t> kinds = {
        Wall, Wall, None, None,   None,
        None, None, Wall, None,   Bridge,
        None, None, Wall, Bridge, None,
        Wall, None, None, None,   None,
    };

    // clang-format on
    const std::vector<MCTileRun> runs = MCTileRunsOf(kinds, 5, None);
    REQUIRE(runs.size() == 3);
    // Joined at a corner; its middle is on it, not where the turn leaves nothing.
    CHECK(runs[0].Kind == Wall);
    CHECK((runs[0].Tiles == std::vector<size_t>{0, 1, 7, 12}));
    CHECK(runs[0].Middle == 1);
    CHECK(runs[1].Kind == Bridge);
    CHECK((runs[1].Tiles == std::vector<size_t>{9, 13}));
    CHECK((runs[2].Tiles == std::vector<size_t>{15}));
    CHECK(runs[2].Middle == 15);
    CHECK(MCTileRunsOf({}, 5, None).empty());
    CHECK(MCTileRunsOf(kinds, 0, None).empty());
}

namespace
{
    // The terrain set's textures (the editor's TerrainTexture).
    constexpr uint8_t Dirt = 0;
    constexpr uint8_t Grass = 1;
    constexpr uint8_t Rough = 2;
    constexpr uint8_t Mountain = 3;
    constexpr uint8_t Cliff = 4;
    constexpr uint8_t Water = 5;
    constexpr uint8_t Concrete = 6;

    using GroundTextures = std::array<uint8_t, MCGroundTile::Corners>;
    using GroundHeights = std::array<uint8_t, MCGroundTile::Corners>;

    /// <summary>A terrain set with every tile of one texture or two that don't meet at opposite corners alone.</summary>
    MCGroundRules PlainGround()
    {
        const auto hasTile = [](const GroundTextures& textures, const GroundHeights&)
        {
            const std::set<uint8_t> kinds(textures.begin(), textures.end());
            const bool opposite = textures[0] == textures[3] && textures[1] == textures[2];
            return kinds.size() == 1 || (kinds.size() == 2 && !opposite && !kinds.contains(Rough));
        };

        return {hasTile, Water, Rough, Grass, {Grass, Dirt}};
    }

    /// <summary>A flat map of <paramref name="width"/> x <paramref name="height"/> tiles.</summary>
    MCGroundMap FlatGround(int32_t width, int32_t height, uint8_t texture, int32_t elevation)
    {
        MCGroundTile tile;
        tile.Textures.fill(texture);
        tile.Elevations.fill(elevation);
        return {width, std::vector<MCGroundTile>(static_cast<size_t>(width * height), tile)};
    }

    /// <summary><paramref name="map"/> with <paramref name="stamp"/> put on it and the ground around it fitted.</summary>
    MCGroundMap Stamped(MCGroundMap map, const std::vector<MCGroundChange>& stamp, const MCGroundRules& rules)
    {
        const std::vector<MCGroundChange> around = MCGroundAround(map, stamp, rules);

        for (const std::vector<MCGroundChange>* changes : {&stamp, &around})
        {
            for (const MCGroundChange& change : *changes)
            {
                map.Tiles[change.Tile] = change.Ground;
            }
        }

        return map;
    }

    /// <summary>The elevation of the first corner of each tile of row <paramref name="row"/>.</summary>
    std::vector<int32_t> HeightsAlong(const MCGroundMap& map, int32_t row)
    {
        std::vector<int32_t> heights;

        for (int32_t col = 0; col < map.Width; col++)
        {
            heights.push_back(map.Tiles[static_cast<size_t>(row * map.Width + col)].Elevations[0]);
        }

        return heights;
    }

    /// <summary>Whether the tiles at each vertex of <paramref name="map"/> agree on its elevation.</summary>
    bool IsWhole(const MCGroundMap& map)
    {
        const auto width = static_cast<size_t>(map.Width);
        std::vector<int32_t> elevations((width + 1) * (map.Tiles.size() / width + 1), -1);

        for (size_t tile = 0; tile < map.Tiles.size(); tile++)
        {
            for (size_t corner = 0; corner < MCGroundTile::Corners; corner++)
            {
                int32_t& elevation = elevations[(tile / width + corner / 2) * (width + 1) + tile % width + corner % 2];

                if (elevation != -1 && elevation != map.Tiles[tile].Elevations[corner])
                {
                    return false;
                }

                elevation = map.Tiles[tile].Elevations[corner];
            }
        }

        return true;
    }
}

TEST_CASE("map editor: the ground around pasted ground slopes to it, two a tile, and no further than it must")
{
    const MCGroundMap map = FlatGround(12, 5, Grass, 4);
    std::vector<MCGroundChange> stamp = {{2 * 12 + 5, FlatGround(1, 1, Grass, 9).Tiles[0]}};
    MCGroundMap raised = Stamped(map, stamp, PlainGround());
    CHECK((HeightsAlong(raised, 2) == std::vector<int32_t>{4, 4, 4, 5, 7, 9, 9, 7, 5, 4, 4, 4}));
    CHECK(IsWhole(raised));

    // Beside water the ground is at most one up, and there is none between it and the lowest ground.
    stamp[0].Ground = FlatGround(1, 1, Water, 0).Tiles[0];
    const MCGroundMap flooded = Stamped(map, stamp, PlainGround());
    CHECK((HeightsAlong(flooded, 2) == std::vector<int32_t>{4, 4, 4, 3, 1, 0, 0, 1, 3, 4, 4, 4}));
    CHECK(IsWhole(flooded));

    // The same ground changes nothing around it.
    CHECK(MCGroundAround(map, std::vector<MCGroundChange>{{29, map.Tiles[29]}}, PlainGround()).empty());
    CHECK(MCGroundAround(map, {}, PlainGround()).empty());
}

TEST_CASE("map editor: the ground around pasted ground blends into its textures, changing the fewest corners")
{
    const MCGroundRules rules = PlainGround();
    MCGroundMap map = FlatGround(7, 5, Grass, 4);
    const std::vector<MCGroundChange> stamp = {{2 * 7 + 3, FlatGround(1, 1, Dirt, 4).Tiles[0]}};
    const MCGroundMap plain = Stamped(map, stamp, rules);
    CHECK((plain.Tiles[2 * 7 + 2].Textures == GroundTextures{Grass, Dirt, Grass, Dirt}));
    CHECK((plain.Tiles[7 + 2].Textures == GroundTextures{Grass, Grass, Grass, Dirt}));
    CHECK(plain.Tiles[2 * 7 + 1] == map.Tiles[0]);

    // Three textures have no tile: the corner that isn't the pasted ground's gives way, for the tiles beside it too.
    map.Tiles[2 * 7 + 2].Textures = {Mountain, Grass, Grass, Grass};
    map.Tiles[2 * 7 + 1].Textures = {Grass, Mountain, Grass, Grass};
    map.Tiles[7 + 2].Textures = {Grass, Grass, Mountain, Grass};
    map.Tiles[7 + 1].Textures = {Grass, Grass, Grass, Mountain};
    const MCGroundMap mixed = Stamped(map, stamp, rules);
    CHECK((mixed.Tiles[2 * 7 + 2].Textures == GroundTextures{Grass, Dirt, Grass, Dirt}));
    CHECK((mixed.Tiles[7 + 2].Textures == GroundTextures{Grass, Grass, Grass, Dirt}));
    CHECK((mixed.Tiles[2 * 7 + 1].Textures == GroundTextures{Grass, Grass, Grass, Grass}));
    CHECK((mixed.Tiles[7 + 1].Textures == GroundTextures{Grass, Grass, Grass, Grass}));

    // Concrete doesn't blend, and stays while it is flat.
    map = FlatGround(7, 5, Grass, 4);
    map.Tiles[2 * 7 + 2].Whole = true;
    CHECK(Stamped(map, stamp, rules).Tiles[2 * 7 + 2] == map.Tiles[2 * 7 + 2]);
    const std::vector<MCGroundChange> high = {{2 * 7 + 3, FlatGround(1, 1, Dirt, 6).Tiles[0]}};
    CHECK(!Stamped(map, high, rules).Tiles[2 * 7 + 2].Whole);
    std::vector<MCGroundChange> paved = stamp;
    paved[0].Ground.Whole = true;
    CHECK(MCGroundAround(map, paved, rules).empty());

    // Not under water: ground at the lowest height is.
    MCGroundMap low = FlatGround(7, 5, Grass, 1);
    low.Tiles[2 * 7 + 2].Whole = true;
    const std::vector<MCGroundChange> lake = {{2 * 7 + 1, FlatGround(1, 1, Water, 0).Tiles[0]},
                                              {2 * 7 + 3, FlatGround(1, 1, Water, 0).Tiles[0]}};
    const MCGroundTile sunk = Stamped(low, lake, rules).Tiles[2 * 7 + 2];
    CHECK_EQ(sunk.Elevations[0], 0);
    CHECK((sunk.Textures == GroundTextures{Water, Water, Water, Water}));
    CHECK(!sunk.Whole);

    // A rough tile is rough on every corner or none.
    map = FlatGround(7, 5, Rough, 4);
    CHECK((Stamped(map, stamp, rules).Tiles[2 * 7 + 2].Textures == GroundTextures{Grass, Dirt, Grass, Dirt}));
    CHECK(Stamped(map, stamp, rules).Tiles[2 * 7 + 1] == map.Tiles[0]);
}

TEST_CASE("map editor: a pasted lake has a shore around it, at any height")
{
    // As the game's terrain sets are: water on a tile's lowest corners alone, the others level with it or 1 up.
    MCGroundRules rules = PlainGround();
    const auto plain = rules.HasTile;
    rules.HasTile = [plain](const GroundTextures& textures, const GroundHeights& heights)
    {
        const bool lake = std::ranges::contains(textures, Water);

        for (size_t corner = 0; lake && corner < MCGroundTile::Corners; corner++)
        {
            if (heights[corner] > (textures[corner] == Water ? 0 : 1))
            {
                return false;
            }
        }

        return plain(textures, heights);
    };

    // On level ground the shore is the tiles around it, their other corners as they were.
    const std::vector<MCGroundChange> lake = {{4 * 9 + 4, FlatGround(1, 1, Water, 4).Tiles[0]}};
    const MCGroundMap level = Stamped(FlatGround(9, 9, Grass, 4), lake, rules);
    CHECK((level.Tiles[4 * 9 + 3].Textures == GroundTextures{Grass, Water, Grass, Water}));
    CHECK((level.Tiles[3 * 9 + 3].Textures == GroundTextures{Grass, Grass, Grass, Water}));
    CHECK(level.Tiles[4 * 9 + 2] == FlatGround(1, 1, Grass, 4).Tiles[0]);

    // In higher ground it is 1 up at the shore and the slope goes on from there; in lower ground the shore is level.
    CHECK((HeightsAlong(Stamped(FlatGround(9, 9, Grass, 8), lake, rules), 4) ==
           std::vector<int32_t>{8, 8, 7, 5, 4, 4, 5, 7, 8}));
    CHECK((HeightsAlong(Stamped(FlatGround(9, 9, Grass, 1), lake, rules), 4) ==
           std::vector<int32_t>{1, 1, 2, 4, 4, 4, 4, 2, 1}));

    // Every tile beside it has one to show, and the water stays where it was put.
    for (const int32_t ground : {1, 4, 5, 8})
    {
        const MCGroundMap map = Stamped(FlatGround(9, 9, Dirt, ground), lake, rules);
        CHECK(IsWhole(map));

        for (const size_t beside :
             {3 * 9 + 3, 3 * 9 + 4, 3 * 9 + 5, 4 * 9 + 3, 4 * 9 + 5, 5 * 9 + 3, 5 * 9 + 4, 5 * 9 + 5})
        {
            const MCGroundTile& tile = map.Tiles[beside];
            const int32_t lowest = std::ranges::min(tile.Elevations);
            GroundHeights heights{};
            std::ranges::transform(tile.Elevations, heights.begin(),
                                   [lowest](int32_t elevation) { return static_cast<uint8_t>(elevation - lowest); });
            CHECK(rules.HasTile(tile.Textures, heights));
            CHECK(std::ranges::contains(tile.Textures, Water));
        }
    }
}

TEST_CASE("map editor: pasted ground stays as it was copied where nothing blends into it")
{
    MCGroundRules rules = PlainGround();
    rules.HasTile = [](const GroundTextures& textures, const GroundHeights&)
    { return std::ranges::all_of(textures, [&textures](uint8_t texture) { return texture == textures[0]; }); };
    MCGroundMap map = FlatGround(7, 5, Grass, 4);
    MCGroundTile corner = map.Tiles[0];
    corner.Textures = {Dirt, Mountain, Cliff, Concrete};
    const MCGroundMap stamped = Stamped(map, {{2 * 7 + 3, corner}}, rules);
    CHECK(stamped.Tiles[2 * 7 + 3] == corner);
    CHECK(std::ranges::all_of(stamped.Tiles, [&](const MCGroundTile& tile)
                              { return tile == corner || rules.HasTile(tile.Textures, {}); }));
}

TEST_CASE("map editor: a tile that can't meet pasted ground still meets the tiles beyond it")
{
    // Dirt blends with grass and mountain, and water with grass alone.
    MCGroundRules rules = PlainGround();
    rules.HasTile = [](const GroundTextures& textures, const GroundHeights&)
    {
        const std::set<uint8_t> kinds(textures.begin(), textures.end());
        return kinds.size() == 1 || kinds == std::set<uint8_t>{Water, Grass} ||
               kinds == std::set<uint8_t>{Grass, Dirt} || kinds == std::set<uint8_t>{Mountain, Dirt};
    };

    // Dirt with water at one vertex, and mountain pasted a tile away from it: the tile between has both.
    constexpr int32_t Width = 11;
    MCGroundMap map = FlatGround(Width, Width, Dirt, 1);

    for (size_t corner = 0; corner < MCGroundTile::Corners; corner++)
    {
        const size_t tile = (5 - corner / 2) * Width + 5 - corner % 2;
        map.Tiles[tile].Textures[corner] = Water;
        map.Tiles[tile].Elevations[corner] = 0;
    }

    const std::vector<MCGroundChange> stamp = {{6 * Width + 6, FlatGround(1, 1, Mountain, 1).Tiles[0]}};
    const MCGroundMap stamped = Stamped(map, stamp, rules);
    std::vector<std::optional<uint8_t>> shown((Width + 1) * (Width + 1));

    for (size_t tile = 0; tile < stamped.Tiles.size(); tile++)
    {
        for (size_t corner = 0; corner < MCGroundTile::Corners; corner++)
        {
            const size_t col = tile % Width + corner % 2;
            const size_t row = tile / Width + corner / 2;
            const bool isPasted = (col == 6 || col == 7) && (row == 6 || row == 7);
            std::optional<uint8_t>& texture = shown[row * (Width + 1) + col];

            if (!isPasted)
            {
                CHECK_EQ(texture.value_or(stamped.Tiles[tile].Textures[corner]), stamped.Tiles[tile].Textures[corner]);
                texture = stamped.Tiles[tile].Textures[corner];
            }
        }
    }
}

namespace
{
    /// <summary>A terrain tile's textures and corner heights, as the editor's tile table lists it.</summary>
    struct ListedTile
    {
        GroundTextures Textures{};
        GroundHeights Heights{};
        bool IsGround = false;
    };

    /// <summary>The install's Teditor\\Tiles.csv, a row a tile, as the editor reads it (TileLibrary::parseRow).</summary>
    std::vector<ListedTile> ListedTiles()
    {
        // The corners each of the table's blends gives its second texture, a bit each (TileLibrary::expandTransition).
        constexpr std::array<uint8_t, 14> SecondTexture = {0xe, 0xc, 0xd, 0x5, 0x7, 0x3, 0xb,
                                                           0xa, 0x1, 0x2, 0x8, 0x4, 0x9, 0x6};
        const std::vector<std::string> names = {"dirt", "grass", "ruff", "moun", "cliff", "water", "conc", "crop"};
        std::ifstream file(MCFileSystem::GameRoot() / "teditor" / "Tiles.csv", std::ios::binary);
        std::vector<ListedTile> tiles;

        for (std::string line; std::getline(file, line);)
        {
            std::ranges::transform(line, line.begin(),
                                   [](unsigned char letter) { return static_cast<char>(std::tolower(letter)); });
            std::vector<std::string> fields;
            std::istringstream row(line);

            for (std::string field; std::getline(row, field, ',');)
            {
                fields.push_back(field);
            }

            ListedTile& tile = tiles.emplace_back();
            constexpr size_t FirstHeight = 5;

            if (fields.size() < FirstHeight + MCGroundTile::Corners || fields[0] != "tile")
            {
                continue;
            }

            const auto textureOf = [&names](const std::string& name)
            { return static_cast<uint8_t>(std::ranges::find(names, name) - names.begin()); };
            const uint8_t second = fields[4] == "null" ? 0 : SecondTexture.at(static_cast<size_t>(fields[4][0] - 'a'));
            tile.IsGround = true;

            for (size_t corner = 0; corner < MCGroundTile::Corners; corner++)
            {
                // The table goes round the tile; the editor's last two corners are the other way.
                constexpr std::array<size_t, MCGroundTile::Corners> Column = {0, 1, 3, 2};
                tile.Textures[corner] = textureOf(fields[(second >> corner & 1) != 0 ? 3 : 2]);
                tile.Heights[corner] = static_cast<uint8_t>(std::stoi(fields[FirstHeight + Column[corner]]));
            }
        }

        return tiles;
    }

    /// <summary>The ground of the game's map <paramref name="name"/>, as the editor opens its .elv.</summary>
    MCGroundMap GameGround(std::string_view name, const std::vector<ListedTile>& listed)
    {
        // Blocks of 20 x 20 vertices, 8 bytes each: the elevation (one more than the editor's) first, the tile at +4.
        constexpr size_t BlockSide = 20;
        constexpr size_t VertexBytes = 8;
        constexpr size_t TileAt = 4;
        MCFile file;
        REQUIRE(file.Open(std::format("data\\terrain\\{}.elv", name)) == 0);
        std::vector<uint8_t> bytes(file.FileSize());
        REQUIRE(file.Read(bytes) == static_cast<int32_t>(bytes.size()));
        file.Close();
        uint32_t start = 0;
        std::memcpy(&start, &bytes[sizeof(start)], sizeof(start));
        const auto side = static_cast<size_t>(std::sqrt(static_cast<double>((bytes.size() - start) / VertexBytes)));
        const auto vertexAt = [&](size_t col, size_t row)
        {
            const size_t block = row / BlockSide * (side / BlockSide) + col / BlockSide;
            return &bytes[start + (block * BlockSide * BlockSide + row % BlockSide * BlockSide + col % BlockSide) *
                                      VertexBytes];
        };

        MCGroundMap map{static_cast<int32_t>(side - 1), {}};

        for (size_t row = 0; row + 1 < side; row++)
        {
            for (size_t col = 0; col + 1 < side; col++)
            {
                uint16_t id = 0;
                std::memcpy(&id, vertexAt(col, row) + TileAt, sizeof(id));
                MCGroundTile& tile = map.Tiles.emplace_back();
                tile.Textures = listed.at(id).Textures;
                tile.Whole = tile.Textures[0] >= Concrete;

                for (size_t corner = 0; corner < MCGroundTile::Corners; corner++)
                {
                    tile.Elevations[corner] = *vertexAt(col + corner % 2, row + corner / 2) - 1;

                    if (tile.Elevations[corner] == 0)
                    {
                        tile.Textures[corner] = Water;
                    }
                }
            }
        }

        return map;
    }
}

/// <summary>
/// Port-only (Redux HD): ground copied from one of the game's maps to another, anywhere on it, with the terrain set's own
/// tiles: every tile around it has a tile to show, its heights meet, and only a few seams show.
/// </summary>
TEST_CASE("map editor: ground copied between the game's maps fits in wherever it goes")
{
    if (!MCTestGame::Available() || !std::filesystem::exists(MCFileSystem::GameRoot() / "teditor" / "Tiles.csv"))
    {
        return;
    }

    MCTestGame::OpenFastFiles();
    const std::vector<ListedTile> listed = ListedTiles();
    std::set<std::pair<GroundTextures, GroundHeights>> shown;

    for (const ListedTile& tile : listed)
    {
        if (tile.IsGround)
        {
            shown.emplace(tile.Textures, tile.Heights);
        }
    }

    const auto hasTile = [&shown](const GroundTextures& textures, const GroundHeights& heights)
    { return shown.contains({textures, heights}); };
    const MCGroundRules rules{hasTile, Water, Rough, Grass, {Grass, Dirt}};
    std::vector<MCGroundMap> maps;

    for (const std::string_view name : {"m0101", "m0103", "m0204", "m0403", "m0502"})
    {
        maps.push_back(GameGround(name, listed));
    }

    std::mt19937 random(20261225);
    const auto below = [&random](size_t end) { return static_cast<size_t>(random() % end); };
    size_t around = 0;
    size_t seams = 0;
    size_t bare = 0;

    for (int32_t i = 0; i < 100; i++)
    {
        const MCGroundMap& from = maps[below(maps.size())];
        MCGroundMap to = maps[below(maps.size())];
        const size_t fromWidth = static_cast<size_t>(from.Width);
        const size_t toWidth = static_cast<size_t>(to.Width);
        const size_t width = 1 + below(20);
        const size_t height = 1 + below(20);
        const size_t fromAt = below(fromWidth - height) * fromWidth + below(fromWidth - width);
        const size_t toAt = below(toWidth - height) * toWidth + below(toWidth - width);
        std::vector<MCGroundChange> stamp;

        for (size_t tile = 0; tile < width * height; tile++)
        {
            stamp.push_back({toAt + tile / width * toWidth + tile % width,
                             from.Tiles[fromAt + tile / width * fromWidth + tile % width]});
        }

        const std::vector<MCGroundChange> changes = MCGroundAround(to, stamp, rules);
        const MCGroundMap stamped = Stamped(to, stamp, rules);
        CHECK(IsWhole(stamped));

        for (const MCGroundChange& change : changes)
        {
            around++;
            const MCGroundTile& tile = change.Ground;
            const int32_t lowest = std::ranges::min(tile.Elevations);
            GroundHeights heights{};
            std::ranges::transform(tile.Elevations, heights.begin(),
                                   [lowest](int32_t elevation) { return static_cast<uint8_t>(elevation - lowest); });
            bare += !hasTile(tile.Textures, heights);

            for (const MCGroundChange& pasted : stamp)
            {
                if (pasted.Tile == change.Tile + 1 && !pasted.Ground.Whole && !tile.Whole)
                {
                    const auto differ = [](uint8_t a, uint8_t b) { return a != b && a != Rough && b != Rough; };
                    seams += differ(tile.Textures[1], pasted.Ground.Textures[0]) ||
                             differ(tile.Textures[3], pasted.Ground.Textures[2]);
                }
            }
        }
    }

    // 20,442 tiles changed around the hundred, and 4 seams.
    constexpr size_t FewestAround = 10000;
    constexpr size_t TilesASeam = 1000;
    CHECK(around > FewestAround);
    CHECK_EQ(bare, size_t{0});
    CHECK(seams * TilesASeam < around);
}

TEST_CASE("map editor: a mission's problems are what a save refuses it for, in the save's order")
{
    CHECK(MCMapProblemsOf(SoundMission()).empty());
    CHECK((Sentences(MCMapProblemsOf({})) == std::vector<std::string>{"! This mission needs at least one objective.",
                                                                      "! This mission needs at least one drop zone.",
                                                                      "! This mission needs at least one unit."}));

    // Either side's objective or drop zone will do on a single-player map, and it has no budget of objects.
    MCMapFacts mission = SoundMission();
    mission.Objectives = {0, 1};
    mission.DropZones = {0, 1};
    mission.Weight.PlayObjects = 100000;
    CHECK(MCMapProblemsOf(mission).empty());

    // As many units as the editor places, and one more from a mission's text.
    mission.Units = MCMapLimit::ComputerUnits;
    CHECK(MCMapProblemsOf(mission).empty());
    mission.Units++;
    CHECK((Sentences(MCMapProblemsOf(mission)) ==
           std::vector<std::string>{"! This map has 233 computer units; a solo mission holds 232."}));
}

TEST_CASE("map editor: a match map's problems are what a save refuses it for, in the save's order")
{
    CHECK(MCMapProblemsOf(SoundMatch()).empty());

    MCMapFacts match = SoundMatch();
    match.Objectives = {1, 0};
    match.DropZones = {3, 2};
    CHECK((Sentences(MCMapProblemsOf(match)) ==
           std::vector<std::string>{"! Team 2 has no objective.",
                                    "! Each team needs 3 drop zones: Team 1 has 3 and Team 2 has 2."}));
    match = SoundMatch();
    match.Objectives = {};
    CHECK((Sentences(MCMapProblemsOf(match)) == std::vector<std::string>{"! Neither team has an objective."}));

    // Past the match's limits, a line each, as MCMapPastLimits words them.
    match = SoundMatch();
    match.Contents.Units = MCMapLimit::ComputerUnits + 1;
    match.Contents.DropZones = {4, 3};
    match.Objectives = {8, 1};
    CHECK((Sentences(MCMapProblemsOf(match)) ==
           std::vector<std::string>{"! This map has 9 objectives; a match holds 8.",
                                    "! This map has 233 computer units; a match holds 232.",
                                    "! Team 1 has 4 drop zones; a team has 3."}));

    // 1998's budgets come after the walls the save asks about, and only for a map any game can play.
    match = SoundMatch();
    match.Weight.PlayObjects = 100000;
    match.BrokenOrders = {{.Unit = {"Mad Cat", 4, 5, 6}, .Target = "Regular Wall", .IsWall = true}};
    const std::vector<MCMapProblem> problems = MCMapProblemsOf(match);
    REQUIRE(problems.size() == 2);
    CHECK(problems[0].Kind == MCMapProblemKind::WallGone);
    CHECK(problems[1].Kind == MCMapProblemKind::TooManyPlayObjects);
    match.Contents.Units = 1;
    CHECK(MCMapProblemsOf(match).size() == 1);
    match = SoundMatch();
    match.Weight.Objects = 1000000;
    REQUIRE(MCMapProblemsOf(match).size() == 1);
    CHECK(MCMapProblemsOf(match)[0].Kind == MCMapProblemKind::TooManyObjects);

    // The list shows what stops the save first.
    const std::vector<MCMapProblem> shown = MCProblemsToShow(problems, true);
    CHECK(shown[0].Kind == MCMapProblemKind::TooManyPlayObjects);
    CHECK(shown[1].Kind == MCMapProblemKind::WallGone);
}

TEST_CASE("map editor: a map without a mission yet isn't told what a mission needs")
{
    // One of the game's own, opened without its mission: its controls' links are in that.
    MCMapFacts map;
    map.UnlinkedControls = {{{"Gate Control", 8, 9, 10}, "gate"}};
    CHECK(!MCHasMission(map));
    CHECK(MCMapProblemsOf(map).size() == 4);
    CHECK(MCProblemsToShow(MCMapProblemsOf(map), false).empty());

    // Any of these starts one.
    MCMapFacts begun = map;
    begun.Units = 1;
    CHECK(MCHasMission(begun));
    CHECK(MCProblemsToShow(MCMapProblemsOf(begun), true).size() == 3);
    begun = map;
    begun.DropZones = {0, 1};
    CHECK(MCHasMission(begun));
    begun = map;
    begun.IsBegun = true;
    CHECK(MCHasMission(begun));
    begun = map;
    begun.HasLinks = true;
    CHECK(MCHasMission(begun));

    // A new map has an objective already.
    MCMapFacts solo = map;
    solo.Objectives = {0, 1};
    CHECK(!MCHasMission(solo));

    // What is wrong with the map itself shows all the same.
    MCMapFacts match{.IsMatch = true, .Objectives = {0, 1}};
    CHECK(!MCHasMission(match));
    match.Weight.Objects = 1000000;
    const std::vector<MCMapProblem> shown = MCProblemsToShow(MCMapProblemsOf(match), false);
    REQUIRE(shown.size() == 1);
    CHECK(shown[0].Kind == MCMapProblemKind::TooManyObjects);
}

TEST_CASE("map editor: a warning names its piece and doesn't stop the save")
{
    const MCMapPiece cat{"Mad Cat", 30, 40, 0x1234};
    const MCMapPiece carrier{"LRM Carrier", 1, 2, 3};
    const MCMapPiece atlas{"Atlas", 5, 6, 7};
    const MCMapPiece control{"Gate Control", 8, 9, 10};
    MCMapFacts mission = SoundMission();
    mission.HasGuardObjective = true;
    mission.BrokenOrders = {
        {cat, MCMapOrderKind::Destroy, "Regular Wall", true},
        {atlas, MCMapOrderKind::Guard, "Oil Derrick", false},
        {carrier, MCMapOrderKind::Escort, "", false},
    };

    mission.StuckUnits = {carrier};
    mission.UnmendedUnits = {{atlas, "Mech Repair Bay"}};
    mission.BlockedDropZones = {{{"", 11, 12, 13}, 1}, {{"", 14, 15, 16}, 2}, {{"", 17, 18, 19}, 2}};
    mission.BlockedPoints = {{atlas, 17, 18, ""}, {cat, 19, 20, "Reinforce"}};
    mission.UnlinkedControls = {{control, "gate"}};
    mission.LacksPrimary = {true, false};
    mission.LateObjectives = {"Guard Units"};
    mission.FirstUnitObjectives = {"Keep them safe"};
    mission.ShortObjectives = {{"Destroy Enemies", 3, 2}, {"Guard Force", 1, 0}};
    const std::vector<MCMapProblem> problems = MCMapProblemsOf(mission);
    CHECK(std::ranges::none_of(problems, MCStopsSave, &MCMapProblem::Kind));
    CHECK(
        (Sentences(problems) == std::vector<std::string>{
                                    "A Mad Cat is ordered to destroy a Regular Wall that is no longer on the map.",
                                    "An Atlas is ordered to guard an Oil Derrick that is no longer on the map.",
                                    "An LRM Carrier is ordered to escort, but has no target.",
                                    "This mission has no primary objective, so the player wins whatever happens.",
                                    "This mission has a guard objective but no time limit. It may never end.",
                                    "The time limit of \"Guard Units\" is longer than the mission's.",
                                    "\"Destroy Enemies\" is about 3 units, and the map has 2.",
                                    "\"Guard Force\" is about 1 unit, and the map has 0.",
                                    "\"Keep them safe\" guards only the first of its units. Give it a number.",
                                    "An LRM Carrier is where it can't move.",
                                    "An Atlas goes for repairs, but its side has no Mech Repair Bay.",
                                    "Move these drop zones, or change the direction of their squares: Team 1 [11, 12], "
                                    "Team 2 [14, 15] and Team 2 [17, 18]. Some of their units start where units cannot "
                                    "go.",
                                    "The path of an Atlas has a point at [17, 18], where units can't go.",
                                    "In the event \"Reinforce\", the path of a Mad Cat has a point at [19, 20], where "
                                    "units can't go.",
                                    "A Gate Control isn't linked to a gate.",
                                }));
    CHECK(problems[0].Piece == cat);
    CHECK(problems[1].Piece == atlas);
    CHECK(!problems[3].Piece.has_value());
    CHECK(problems[10].Piece == atlas);
    CHECK(problems[11].Piece == mission.BlockedDropZones.front().Zone);
    CHECK(problems[12].Piece == atlas);
    CHECK(problems[13].Piece == cat);
    CHECK(problems[14].Piece == control);
    mission.BlockedDropZones.resize(1);
    CHECK_EQ(
        MCMapProblemsOf(mission)[11].Sentence,
        "Move the Team 1 drop zone at [11, 12], or change the direction of its square. Some of its units start where "
        "units cannot go.");

    // The game stops on a unit whose script isn't there.
    mission = SoundMission();
    mission.UnscriptedUnits = {{atlas, "lookout"}};
    REQUIRE(MCMapProblemsOf(mission).size() == 1);
    CHECK(MCStopsSave(MCMapProblemsOf(mission)[0].Kind));
    CHECK(MCMapProblemsOf(mission)[0].Sentence ==
          "An Atlas runs the script \"lookout\", which isn't in Data\\Missions\\Warriors.");

    // A match doesn't send the moves of some units.
    mission = SoundMission();
    mission.SoloUnits = {{"Elemental", 17, 18, 19}};
    REQUIRE(MCMapProblemsOf(mission).size() == 1);
    CHECK(MCStopsSave(MCMapProblemsOf(mission)[0].Kind));
    CHECK(MCMapProblemsOf(mission)[0].Sentence == "An Elemental can be only in a solo mission.");

    // Without a movement map the list says so rather than nothing.
    mission = SoundMission();
    mission.MovementMissing = true;
    CHECK(
        (Sentences(MCMapProblemsOf(mission)) == std::vector<std::string>{"Where units can move couldn't be checked."}));

    // A wall that went without leaving its name is asked about at a save all the same.
    mission = SoundMission();
    mission.BrokenOrders = {{cat, MCMapOrderKind::Destroy, "", true}};
    REQUIRE(MCMapProblemsOf(mission).size() == 1);
    CHECK(MCMapProblemsOf(mission)[0].Kind == MCMapProblemKind::WallGone);
    CHECK(MCMapProblemsOf(mission)[0].Sentence ==
          "A Mad Cat is ordered to destroy a wall that is no longer on the map.");

    // An order that ends when something is destroyed or captured never would.
    mission = SoundMission();
    mission.BrokenOrders = {{atlas, MCMapOrderKind::WaitFor, "Oil Derrick", false}};
    CHECK((Sentences(MCMapProblemsOf(mission)) ==
           std::vector<std::string>{"An Atlas is ordered to wait for an Oil Derrick that is no longer on the map."}));

    // A time limit ends the guarding, but not one the editor's own boxes refuse.
    mission = SoundMission();
    mission.HasGuardObjective = true;
    mission.TimeLimit = 179;
    CHECK((Sentences(MCMapProblemsOf(mission)) ==
           std::vector<std::string>{"The time limit must be more than 2 minutes."}));
    mission.TimeLimit = 180;
    CHECK(MCMapProblemsOf(mission).empty());

    CHECK(MCProblemCount(0).empty());
    CHECK(MCProblemCount(1) == "1 problem");
    CHECK(MCProblemCount(12) == "12 problems");
}
