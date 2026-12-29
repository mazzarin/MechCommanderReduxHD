#include "stdafx.h"
#include "MCContentFixture.h"
#include "MCCoopHostSide.h"
#include "MCMissionModules.h"
#include "MCScratchFolder.h"
#include "MCTest.h"
#include "MCTestFans.h"
#include "MCTestGuest.h"
#include "MCTwoGames.h"
#include "RemadeScreens.h"
#include "TestGame.h"
#include "abl/MCAblCoopLedger.h"
#include "lib/MCFile.h"
#include "linkup/MCSessionManager.h"
#include "logistics/MCCampaignMenu.h"
#include "logistics/MCChooseCampaignModel.h"
#include "logistics/MCChooseCampaignWindow.h"
#include "logistics/MCCoopCampaign.h"
#include "logistics/MCCoopPackages.h"
#include "logistics/MCCoopRoom.h"
#include "logistics/MCCoopRoomView.h"
#include "logistics/MCCoopSession.h"
#include "logistics/MCMainMenuModel.h"
#include "logistics/MCMatchMaps.h"
#include "logistics/MCMenuScreens.h"
#include "logistics/MCRoomScreen.h"
#include "logistics/MCSaves.h"
#include "logistics/MCUnitLimits.h"
#include "main/MCFanCampaign.h"
#include "main/MCGamePaths.h"
#include "main/MCLogistics.h"
#include "main/MCUpdater.h"
#include "network/MCCoopListing.h"
#include "network/MCCoopSeatMessages.h"
#include "network/MCDataReport.h"
#include "network/MCGameDataHash.h"
#include "network/MCMatchFeatures.h"
#include "network/MCMultiPlayer.h"
#include "platform/MCFileSystem.h"
#include "ui/MCRmlDialog.h"

#include <array>
#include <filesystem>
#include <numeric>
#include <set>

// Port-only (Redux HD; the workspace's SPEC-coop.md, "Hosting"): the fan campaigns in co-op (logistics/MCCoopPackages.h):
// a package named to the other games by its id and a key of its files that play; the room packet, the seat table, the
// join card and LAN's list that carry it, 1998's campaigns' left as they were; its data laid over the game's while the
// room plays it, on the host's game and a guest's, and off again on every way out; and what a player without it, or with
// another version, is told.

using MCTestGuest::Guest;
using MCTestGuest::Host;
using MCTestGuest::PlayedWait;
using MCTestGuest::Settle;
using MCTestGuest::SettleUntil;

namespace
{
    constexpr std::string_view Group = "mc_coop_packages";
    /// <summary>The package the tests' room plays, by one of the release's ids co-op plays, and one this game hasn't.</summary>
    constexpr std::string_view PackId = "dh42";
    constexpr std::string_view PackName = "Darkest Hours 4.2";
    constexpr std::string_view PackTitle = "Darkest Hours";
    constexpr std::string_view PackVersion = "4.2";
    constexpr std::string_view UpdatedVersion = "4.2 updated";
    constexpr std::string_view PackCampaign = "Dark Test";
    constexpr std::string_view NotGotId = "prometheus";
    constexpr std::string_view NotGotName = "Prometheus 0.2a";
    constexpr std::string_view NotGotVersion = "0.2a";
    constexpr std::string_view NotGotTitle = "Prometheus";
    /// <summary>Its campaign's master mission file, and its first mission: 1998's second, 1998's first its own second.</summary>
    constexpr std::string_view PackMasterPath = "data/missions/mechcmdr1.fit";
    constexpr std::string_view PackFirst = "mis0102";
    constexpr std::string_view PackSecond = "mis0101";
    /// <summary>Its first mission's own file: 1998's with a time limit, which 1998's briefing doesn't give.</summary>
    constexpr std::string_view PackFirstPath = "data/missions/mis0102.fit";
    constexpr std::string_view PackTimeLimitEntry = "l TimeLeft = 754\r\n";
    constexpr std::string_view PackTimeLimit = "12:34";

    constexpr std::string_view RoomGameName = "Saturday campaign";
    constexpr std::string_view HostName = "Fox";
    constexpr std::string_view GuestName = "Ironside";
    constexpr int32_t RoomPlayers = 3;
    constexpr std::string_view AddressFormat = "127.0.0.1:{}";
    constexpr std::string_view LaidPort = "29220";
    constexpr std::string_view NextRoomPort = "29228";
    constexpr std::string_view MatchRoomPort = "29229";
    constexpr std::string_view DoorPort = "29221";
    constexpr std::string_view LackingPort = "29222";
    constexpr std::string_view GuestPort = "29223";
    constexpr std::string_view TwoGamesPort = "29224";
    constexpr std::string_view UpdatedPort = "29226";
    constexpr std::string_view ChosenMapPort = "29230";
    constexpr std::string_view FoldersPort = "29231";
    constexpr std::string_view PlannedPort = "29232";
    constexpr std::string_view LeftAskingPort = "29242";
    /// <summary>What a game without a file answers of it.</summary>
    constexpr uint32_t NoFile = 0;
    constexpr std::string_view Extension = ".mpk";

    /// <summary>A file a package's campaign.json lists: its path and its hash.</summary>
    struct MCListed
    {
        std::string_view Path;
        std::string_view Hash;
    };

    /// <summary>
    /// A package's campaign.json: package <paramref name="id"/>, its files <paramref name="files"/> (none listed when
    /// none), <paramref name="more"/> among its members (the packages it sits on).
    /// </summary>
    std::string ManifestOf(std::string_view id, std::string_view name, std::string_view version,
                           std::span<const MCListed> files, std::string_view more = {})
    {
        std::string list;

        for (const MCListed& file : files)
        {
            list += std::format(R"({}{{"path": "{}", "bytes": 1, "sha256": "{}"}})", list.empty() ? "" : ", ",
                                file.Path, file.Hash);
        }

        return std::format(R"({{"id": "{}", "name": "{}", "version": "{}", {}"campaigns": [{{"slot": "original",
            "name": "{}", "authors": ["A fan"], "missions": 30}}]{}}})",
                           id, name, version, more, PackCampaign,
                           files.empty() ? std::string() : std::format(R"(, "files": [{}])", list));
    }

    /// <summary>The files the tests' room's package lists.</summary>
    constexpr std::array<MCListed, 3> PackFiles{
        {{PackMasterPath, "a1"}, {"data/art/somewhere.tga", "b2"}, {PackFirstPath, "c3"}}};

    /// <summary>Mission file <paramref name="name"/> of the data in play.</summary>
    std::string MissionFile(std::string_view name)
    {
        MCFile file;
        REQUIRE_EQ(file.Open(GamePath(MissionPath, name, ".fit")), 0);
        std::string text(file.GetLength(), '\0');
        file.Read(std::span(reinterpret_cast<uint8_t*>(text.data()), text.size()));
        return text;
    }

    /// <summary>1998's campaign's master mission file, from the data in play.</summary>
    std::string OwnMaster()
    {
        return MissionFile("mechcmdr1");
    }

    /// <summary>The package's first mission's file: 1998's with a time limit (<see cref="PackTimeLimit"/>).</summary>
    std::vector<uint8_t> PackFirstFile()
    {
        constexpr std::string_view Block = "[Objectives]";
        std::string text = MissionFile(PackFirst);
        const size_t block = text.find(Block);
        REQUIRE(block != std::string::npos);
        text.insert(text.find('\n', block) + 1, PackTimeLimitEntry);
        return {text.begin(), text.end()};
    }

    /// <summary>
    /// 1998's campaign's master mission file with its first two missions changed about: a fan campaign's own, every
    /// mission in it the game's.
    /// </summary>
    std::vector<uint8_t> PackMaster()
    {
        std::string text = OwnMaster();
        const auto lower = [&text]
        {
            std::string lowered = text;
            std::ranges::transform(lowered, lowered.begin(), [](unsigned char c) { return std::tolower(c); });
            return lowered;
        };

        const size_t first = lower().find(std::format("\"{}\"", PackSecond));
        const size_t second = lower().find(std::format("\"{}\"", PackFirst));
        REQUIRE(first != std::string::npos);
        REQUIRE(second != std::string::npos);
        text.replace(first + 1, PackFirst.size(), PackFirst);
        text.replace(second + 1, PackSecond.size(), PackSecond);
        return {text.begin(), text.end()};
    }

    /// <summary>The tests' package in the game folder (MCTestFans::MCFansGot), and what it writes taken away after.</summary>
    class MCPackGot
    {
    public:
        explicit MCPackGot(std::string_view group)
            : _Manifest(ManifestOf(PackId, PackName, PackVersion, PackFiles))
            , _Files{{{std::string(PackMasterPath), PackMaster()}, {std::string(PackFirstPath), PackFirstFile()}}}
            , _Writes(PackId)
            , _Fans(group, std::array{MCTestFans::MCFanManifest{PackId, _Manifest, _Files}})
        {
        }

        bool Linked() const { return _Fans.Linked(); }

    private:
        std::string _Manifest;
        std::array<MCTestFans::MCFanFile, 2> _Files;
        MCTestFans::MCPackageWrites _Writes;
        MCTestFans::MCFansGot _Fans;
    };

    /// <summary>The package as this game has it; it has.</summary>
    MCCoopPackage PackHere()
    {
        const std::optional<MCCoopPackage> named = MCCoopPackages::Named(PackId);
        REQUIRE(named.has_value());
        return *named;
    }

    bool PackPlays()
    {
        return MCFanCampaign::InPlayId() == std::optional<std::string>(PackId);
    }

    bool OwnDataPlay()
    {
        return !MCFanCampaign::InPlayId().has_value();
    }

    /// <summary>The release's package this game hasn't, as the updater offers it.</summary>
    void OfferNotGot()
    {
        MCMainMenuModel::SetPackagesForTests(std::vector{MCUpdater::MCCampaignPackage{
            .Id = std::string(NotGotId), .Version = std::string(NotGotVersion), .Name = std::string(NotGotName)}});
    }

    /// <summary>The room packet of <paramref name="mission"/> of <paramref name="package"/>, as a host names it.</summary>
    std::string PacketPath(std::string_view mission, const std::optional<MCCoopPackage>& package)
    {
        return GamePath(SavePath, MCCoopRoom::PacketName(mission, package), Extension);
    }

    /// <summary>The game's folder for a test, a scratch one with packages of the test's own (no game's data in it).</summary>
    class MCScratchGame
    {
    public:
        explicit MCScratchGame(std::string_view name) : _Folder(Group, name), _Kept(MCFileSystem::GameRoot())
        {
            MCFileSystem::SetGameRoot(_Folder.Path());
        }

        ~MCScratchGame() { MCFileSystem::SetGameRoot(_Kept); }

        MCScratchGame(const MCScratchGame&) = delete;
        MCScratchGame& operator=(const MCScratchGame&) = delete;

        void Manifest(std::string_view id, std::string_view text) const
        {
            MCContentFixture::Write(_Folder.Path() / MCFileSystem::FromUtf8(MCFanCampaign::Folder) /
                                        MCFileSystem::FromUtf8(id) / MCFileSystem::FromUtf8(MCFanCampaign::Manifest),
                                    text);
        }

    private:
        MCScratchFolder _Folder;
        std::filesystem::path _Kept;
    };
}

/// <summary>
/// Port-only (Redux HD; the workspace's SPEC-coop.md, "Hosting"): two games tell whether they have the same fan campaign
/// by a key of its package's files that play, by their hashes in its campaign.json: the same with other art, sounds, HD
/// art or read-ahead lists (what one game shows is its own), another with another mission file or archive, or another
/// version of a package it sits on; a package that lists no files has none, and is never co-op's.
/// </summary>
TEST_CASE_ISOLATED("co-op packages: a package's key is of its files that play, its bases' with them")
{
    const MCScratchGame game("keys");
    constexpr std::array<MCListed, 4> Files{{{"00_FAN.fst", "a1"},
                                             {"data/missions/mis0101.fit", "b2"},
                                             {"data/art/map.tga", "c3"},
                                             {"HD/menus.hda", "d4"}}};
    const auto keyWith = [&game](std::span<const MCListed> files)
    {
        game.Manifest(PackId, ManifestOf(PackId, PackName, PackVersion, files));
        return MCCoopPackages::Named(PackId);
    };

    const std::optional<MCCoopPackage> first = keyWith(Files);
    REQUIRE(first.has_value());
    CHECK_EQ(first->Id, std::string(PackId));

    // The same files listed another way round, others that only show or sound: the same.
    constexpr std::array<MCListed, 5> Shown{{{"data\\\\missions\\\\MIS0101.fit", "b2"},
                                             {"data/sound/music1.flac", "e5"},
                                             {"hold-lists/mis0101.txt", "f6"},
                                             {"readme.txt", "07"},
                                             {"00_FAN.fst", "a1"}}};
    CHECK(keyWith(Shown) == first);

    // A mission's file, an archive, or one more: another.
    for (const std::array<MCListed, 3>& other :
         {std::array<MCListed, 3>{{{"00_FAN.fst", "a1"}, {"data/missions/mis0101.fit", "b3"}, {"readme.txt", "1"}}},
          std::array<MCListed, 3>{{{"00_FAN.fst", "a2"}, {"data/missions/mis0101.fit", "b2"}, {"readme.txt", "1"}}},
          std::array<MCListed, 3>{
              {{"00_FAN.fst", "a1"}, {"data/missions/mis0101.fit", "b2"}, {"data/objects/a.fit", "1"}}}})
    {
        const std::optional<MCCoopPackage> differs = keyWith(other);
        REQUIRE(differs.has_value());
        CHECK_EQ(differs->Id, first->Id);
        CHECK(differs->Key != first->Key);
    }

    CHECK(!keyWith({}).has_value());
    CHECK(!MCCoopPackages::Named(NotGotId).has_value());

    // One over another package: its key moves as the other's files do.
    constexpr std::string_view OverId = "lostech-prometheus";
    keyWith(Files);
    game.Manifest(OverId, ManifestOf(OverId, "LosTech for Prometheus 0.9", "0.9", Files,
                                     std::format(R"("over": ["{}"], )", PackId)));
    const std::optional<MCCoopPackage> over = MCCoopPackages::Named(OverId);
    REQUIRE(over.has_value());
    CHECK(over->Key != first->Key);
    CHECK(keyWith(Shown) == first);
    CHECK(MCCoopPackages::Named(OverId) == over);
    keyWith(std::array<MCListed, 1>{{{"00_FAN.fst", "a2"}}});
    const std::optional<MCCoopPackage> moved = MCCoopPackages::Named(OverId);
    REQUIRE(moved.has_value());
    CHECK(moved->Key != over->Key);
}

/// <summary>
/// Port-only (Redux HD; the workspace's SPEC-coop.md, "Hosting"): what a player whose game can't play the room's fan
/// campaign is told, naming it: to get it in CAMPAIGNS, or that the two games have different versions of it; from the
/// room's word (its id and key) and from the door's (its name, in capitals as an older build's list shows a refusal).
/// </summary>
TEST_CASE_ISOLATED(
    "co-op packages: a game without the room's fan campaign, or with another version, is told so by name")
{
    const MCScratchGame game("lacking");
    game.Manifest(PackId, ManifestOf(PackId, PackName, PackVersion, PackFiles));
    OfferNotGot();
    const std::string get = std::format("Get {} in CAMPAIGNS to join this game.", NotGotTitle);
    const std::string update =
        std::format("This game plays another version of {}. Update both games to join.", PackTitle);
    MCCoopPackage here = PackHere();
    CHECK(!MCCoopPackages::Lacking(here).has_value());
    here.Key++;
    CHECK(MCCoopPackages::Lacking(here) == std::optional(update));
    CHECK(MCCoopPackages::Lacking({.Id = std::string(NotGotId), .Key = 1}) == std::optional(get));
    CHECK(MCCoopPackages::LackingNamed("DARKEST HOURS") == std::optional(update));
    CHECK(MCCoopPackages::LackingNamed("PROMETHEUS") == std::optional(get));
    CHECK(!MCCoopPackages::LackingNamed("CO-OP").has_value());
    // One nobody here has heard of: its id, all the room said of it.
    CHECK(MCCoopPackages::Lacking({.Id = "new-fan", .Key = 1}) ==
          std::optional<std::string>("Get new-fan in CAMPAIGNS to join this game."));

    // One the player added is never co-op's, by a release's id or not.
    CHECK(MCCoopPackages::Plays(PackId, false));
    CHECK(!MCCoopPackages::Plays("coop-fan", false));
    CHECK_EQ(MCCoopPackages::Keys(), std::vector<uint32_t>{PackHere().Key});
}

/// <summary>
/// Port-only (Redux HD; the workspace's SPEC-coop.md, "Hosting"): a fan campaign's room packet names its package and its
/// key after its mission, read back from the name or the file's path; 1998's campaigns' names are as they were, and a
/// name that says a package wrongly is no co-op packet's.
/// </summary>
TEST_CASE("co-op packages: a room packet's name carries the package, read back; a wrong one is no packet's")
{
    const MCCoopPackage package{.Id = "lostech-prometheus", .Key = 0x0a2b3c4d};
    const std::string name = MCCoopRoom::PacketName("mis0101", package);
    CHECK_EQ(name, std::string("COOP_MIS0101(lostech-prometheus-0a2b3c4d)"));
    const MCCoopRoom::MCNamed named{.Mission = "mis0101", .Package = package};
    CHECK(MCCoopRoom::Named(name) == std::optional(named));
    CHECK(MCCoopRoom::Named("data\\savegame\\" + name + ".mpk") == std::optional(named));
    CHECK(MCCoopRoom::Named("DATA\\SAVEGAME\\COOP_MIS0101(LOSTECH-PROMETHEUS-0A2B3C4D).MPK") == std::optional(named));
    CHECK(MCCoopRoom::MissionOf(name) == std::optional<std::string>("mis0101"));
    CHECK(MCCoopRoom::Named("COOP_MIS0101") == std::optional(MCCoopRoom::MCNamed{.Mission = "mis0101"}));
    // The longest there is (a fan mission named by the editor's own long id): one a player's data answer may name.
    CHECK(MCDataPathSayable(std::format("data\\savegame\\{}{}",
                                        MCCoopRoom::PacketName("dccbf926_7439_11d4_982c_95867b548426",
                                                               MCCoopPackage{.Id = "lostech-prometheus", .Key = 1}),
                                        Extension)));

    for (const std::string_view wrong :
         {"COOP_MIS0101(", "COOP_MIS0101()", "COOP_MIS0101(dh42)", "COOP_MIS0101(dh42-0a2b3c4)",
          "COOP_MIS0101(dh42-0a2b3c4g)", "COOP_MIS0101(dh42-0a2b3c4d", "COOP_MIS0101(-0a2b3c4d)",
          "COOP_MIS0101(..-0a2b3c4d)", "COOP_(dh42-0a2b3c4d)"})
    {
        const MCTest::Scope scope{std::string(wrong)};
        CHECK(!MCCoopRoom::Named(wrong).has_value());
        CHECK(!MCCoopRoom::MissionOf(wrong).has_value());
    }
}

/// <summary>
/// Port-only (Redux HD; the workspace's SPEC-coop.md, "Hosting"): the seat table of a fan campaign carries its package
/// after the seats, one malformed refused; 1998's campaigns' tables end at the seats, as the builds before read them.
/// </summary>
TEST_CASE("co-op packages: the seat table carries the package, 1998's campaigns' tables as they were")
{
    constexpr std::string_view Id = "0123456789abcdef0123456789abcdef";
    constexpr std::string_view Room = "fedcba9876543210fedcba9876543210";
    MCCoopSignature signature{};
    std::iota(signature.begin(), signature.end(), uint8_t{1});
    MCCoopSeatTable table{.CampaignId = std::string(Id),
                          .Nonce = std::string(Room),
                          .HostKey = MCCoopSeatKey(std::string(Id), "secret"),
                          .HostSignature = signature,
                          .Serial = 4,
                          .Rows = {{.Name = "Fox", .Player = 1, .Present = true}, {.Name = "Ann"}}};
    const std::vector<uint8_t> plain = MCCoopSeatsMessage(table);
    REQUIRE(MCReadCoopSeats(plain) == std::optional(table));
    table.Package = MCCoopPackage{.Id = "dh42", .Key = 0x1a2b3c4d};
    const std::vector<uint8_t> packaged = MCCoopSeatsMessage(table);
    CHECK(MCReadCoopSeats(packaged) == std::optional(table));
    REQUIRE_EQ(packaged.size(), plain.size() + sizeof(MCMPCoopSeatsPackage) + table.Package->Id.size());
    CHECK(std::ranges::equal(std::span(packaged).first(plain.size()), plain));

    // Every shorter message but 1998's whole one, a byte more, and an id that isn't one (it names a folder).
    for (size_t size = plain.size() + 1; size < packaged.size(); size++)
    {
        CHECK(!MCReadCoopSeats(std::span(packaged).first(size)).has_value());
    }

    std::vector<uint8_t> longer = packaged;
    longer.push_back(0);
    CHECK(!MCReadCoopSeats(longer).has_value());
    std::vector<uint8_t> climbs = packaged;
    climbs[climbs.size() - 2] = '/';
    CHECK(!MCReadCoopSeats(climbs).has_value());
}

/// <summary>
/// Port-only (Redux HD; the workspace's SPEC-coop.md, "Hosting"): the join card says the fan campaigns a game plays in
/// co-op after its features, where the builds before stop reading; it fits a player's data however many it has.
/// </summary>
TEST_CASE("co-op packages: a join card says the packages after what earlier builds read, and always fits")
{
    constexpr size_t MostPlayerData = 0x40;
    std::vector<uint32_t> keys(MCCoopPackages::MostSaid);
    std::iota(keys.begin(), keys.end(), 7u);
    const std::vector<uint8_t> card = MCJoinCard(MCMatchRule::Said, 3, MCMatchFeature::Supported, keys);
    const std::vector<uint8_t> before = MCJoinCard(MCMatchRule::Said, 3, MCMatchFeature::Supported);
    CHECK(card.size() <= MostPlayerData);
    CHECK(std::ranges::equal(std::span(card).first(before.size()), before));
    CHECK_EQ(MCJoinCardFeatures(card), MCMatchFeature::Supported);
    CHECK(MCJoinCardWas(card) == std::optional(3u));
    CHECK_EQ(MCJoinCardPackages(card), keys);
    CHECK(MCJoinCardPackages(before).empty());
    CHECK(MCJoinCardPackages({}).empty());
    keys.push_back(1);
    CHECK_EQ(MCJoinCard(MCMatchRule::Said, 3, MCMatchFeature::Supported, keys).size(), card.size());
    // One cut short of a word says the whole ones.
    CHECK_EQ(MCJoinCardPackages(std::span(card).first(card.size() - 1)).size(), MCCoopPackages::MostSaid - 1);
}

/// <summary>
/// Port-only (Redux HD; the workspace's SPEC-coop.md, "Joining"): LAN's words list a fan campaign's co-op room by its
/// slot and its package, each of the release's told from the others; one this game has never heard of is a fan campaign.
/// </summary>
TEST_CASE_ISOLATED("co-op packages: LAN's words carry a fan campaign's room, each of the release's told apart")
{
    using namespace MCCoopListings;
    const MCScratchGame game("listing");
    game.Manifest(PackId, ManifestOf(PackId, PackName, PackVersion, PackFiles));
    constexpr std::array<std::string_view, 8> Release = {
        "dh42",       "exodus-turncoat", "lostech",         "lostech-prometheus",
        "prometheus", "repulse",         "xenocide-bengal", "xray-dsc"};
    std::set<uint8_t> bytes;

    for (const std::string_view id : Release)
    {
        bytes.insert(MCCoopPackages::ListedAs(id));
    }

    CHECK_EQ(bytes.size(), Release.size());
    CHECK(!bytes.contains(0));

    MCHosted hosted{.Planet = 0,
                    .Listing = {.Campaign = std::string(PackCampaign), .Operation = 2, .Mission = 3},
                    .Package = std::string(PackId)};
    CHECK(FromLan(LanWords(hosted)) == std::optional(hosted.Listing));
    // A match's to a build before: its campaign's number isn't one of 1998's two.
    CHECK_EQ(LanWords(hosted).Facts & 0xff, 3u);
    hosted.Package = std::string(NotGotId);
    const std::optional<MCCoopListing> unknown = FromLan(LanWords(hosted));
    REQUIRE(unknown.has_value());
    CHECK_EQ(unknown->Campaign, std::string("Fan campaign"));
    CHECK_EQ(unknown->Mission, 3);
}

namespace
{
    /// <summary>The room this game hosts on LAN on <paramref name="port"/>, up.</summary>
    MCRoomScreen& HostRoom(std::string_view port)
    {
        MCTestGuest::HostFromLan(std::format(AddressFormat, port), HostName, RoomGameName, RoomPlayers);
        REQUIRE(SettleUntil(MCTestGuest::InRoom));
        Settle();
        REQUIRE(RoomScreenShown());
        return *RoomScreen();
    }

    MCCoopSession& Session()
    {
        const MCOptionalRef<MCCoopSession> session = MCCoopSession::Current();
        REQUIRE(session.has_value());
        return *session;
    }

    /// <summary>The package's campaign as CHOOSE CAMPAIGN chooses it: a new co-op campaign, or <paramref name="kept"/>.</summary>
    MCCoopChoice PackChoice(std::optional<std::string> kept = std::nullopt)
    {
        return {.Campaign = MCSaves::MCCampaign::Original, .Kept = std::move(kept), .Package = std::string(PackId)};
    }

    /// <summary>A guest whose join card says it has <paramref name="features"/> and the packages of <paramref name="keys"/>.</summary>
    std::unique_ptr<Guest> GuestWith(uint32_t features, std::vector<uint32_t> keys)
    {
        auto guest = std::make_unique<Guest>(std::string(GuestName), MCMatchRule::Supported);
        guest->SayItHas(features);
        guest->SayItPlays(std::move(keys));
        return guest;
    }

    bool Joins(Guest& guest, std::string_view port)
    {
        return guest.Join(*MultiPlayer()->SessionManager->DirectPlay, std::format(AddressFormat, port));
    }
}

/// <summary>
/// Port-only (Redux HD; the workspace's SPEC-coop.md, "Hosting"): a host's co-op room on a fan campaign plays its
/// package's data: laid as it's chosen (its own first mission in the room, needing every game to have fan campaigns'
/// co-op), its copy kept in the package's own save folder; CHANGE to one of 1998's takes it off, one that can't be hosted
/// leaves the room and its data as they were, and leaving the room gives the game its own again.
/// </summary>
TEST_CASE_ISOLATED("game: a fan campaign's co-op room plays its package's data until it plays another or is left")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    REQUIRE(MCTestGame::StartLogistics());
    const MCTestGame::SaveGameCleanup cleanup;
    const MCPackGot pack("mc_coop_packages_laid");

    if (!pack.Linked())
    {
        return;
    }

    const MCCoopChoice own{.Campaign = MCSaves::MCCampaign::Original};
    MCTestGuest::OpenLan();
    MCRoomScreen& room = HostRoom(LaidPort);
    CHECK(OwnDataPlay());
    REQUIRE(MCChooseCampaignModel::Host(PackChoice()));
    Settle();
    CHECK(PackPlays());
    CHECK_EQ(GlobalLog()->Room.MissionFile, PacketPath(PackFirst, PackHere()));
    CHECK_EQ(MultiPlayer()->RoomNeeds.Features, MCCoopPackageNeeds);
    CHECK(room.Coop().Seen().Where.starts_with(PackCampaign));
    const std::string kept = Session().Campaign.Id;

    // Its packet: this game's own, its needs and package in it; another mission file than 1998's campaign's.
    const std::optional<MCMatchMap> packet = MCReadMatchMap(MCCoopRoom::PacketName(PackFirst, PackHere()));
    REQUIRE(packet.has_value());
    CHECK_EQ(packet->Needs.Features, MCCoopPackageNeeds);
    CHECK(!packet->Listed);

    // Its listing: the campaign's name, a fan campaign's words.
    const std::optional<MCCoopListings::MCHosted> hosted = MCCoopListings::Hosted();
    REQUIRE(hosted.has_value());
    CHECK_EQ(hosted->Listing.Campaign, std::string(PackCampaign));
    CHECK(hosted->Package == std::optional<std::string>(PackId));

    // CHANGE to 1998's: its data off, its copy in its own folder, none of it among 1998's.
    REQUIRE(MCChooseCampaignModel::Host(own));
    Settle();
    CHECK(OwnDataPlay());
    CHECK_EQ(GlobalLog()->Room.MissionFile, PacketPath("mis0101", std::nullopt));
    CHECK_EQ(MultiPlayer()->RoomNeeds.Features, MCCoopNeeds);
    CHECK_EQ(hosted->Listing.Mission, 1);
    const std::vector<MCCoopCopy> copies = MCCoopCampaign::Copies(std::string(PackId));
    REQUIRE_EQ(copies.size(), size_t{1});
    CHECK_EQ(copies.front().Id, kept);
    CHECK(copies.front().Package == std::optional<std::string>(PackId));
    CHECK(std::ranges::none_of(MCCoopCampaign::Copies(std::nullopt),
                               [&kept](const MCCoopCopy& copy) { return copy.Id == kept; }));

    // A copy that isn't there: not hosted, the room on 1998's still, its data too.
    const std::string plays = Session().Campaign.Id;
    CHECK(!MCChooseCampaignModel::Host(PackChoice("00000000000000000000000000000000")));
    CHECK(OwnDataPlay());
    CHECK_EQ(Session().Campaign.Id, plays);
    CHECK_EQ(GlobalLog()->Room.MissionFile, PacketPath("mis0101", std::nullopt));

    // The kept one again, then the room left: the game's own data.
    REQUIRE(MCChooseCampaignModel::Host(PackChoice(kept)));
    Settle();
    CHECK(PackPlays());
    CHECK_EQ(Session().Campaign.Id, kept);
    MCTestGuest::PressInRoom("leave");
    REQUIRE(SettleUntil(MCTestGuest::OnLan));
    CHECK(OwnDataPlay());
}

/// <summary>
/// Port-only (Redux HD; the workspace's SPEC-coop.md, "Between missions"): the menus made anew after a battle show the
/// main menu for a frame on the way to its room: a co-op campaign's package stays laid then, whatever campaign the player
/// holds in single player (red before: that one's data, or 1998's, so the next room was its mission of that number), and
/// goes once the main menu is shown for good.
/// </summary>
TEST_CASE_ISOLATED("game: the main menu under a fan campaign's next co-op room keeps its package's data")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    REQUIRE(MCTestGame::StartLogistics());
    const MCTestGame::SaveGameCleanup cleanup;
    const MCPackGot pack("mc_coop_packages_between");

    if (!pack.Linked())
    {
        return;
    }

    MCTestGuest::OpenLan();
    HostRoom(NextRoomPort);
    REQUIRE(MCChooseCampaignModel::Host(PackChoice()));
    Settle();
    REQUIRE(PackPlays());
    MCMainMenuScreens::ShowMain();
    CHECK(PackPlays());
    MCCoopSession::RoomReopened();
    CHECK_EQ(GlobalLog()->Room.MissionFile, PacketPath(PackFirst, PackHere()));

    GlobalLog()->SetUpMainScreen();
    CHECK(MultiPlayer() == nullptr);
    CHECK(OwnDataPlay());
}

/// <summary>
/// Port fix (Redux HD): the same of a match, whose data are the game's own, for a player who holds a fan campaign in
/// single player (red before: REMATCH's room had the campaign's data, and its guests' files differed); the campaign's
/// again under the main menu once the match is let go.
/// </summary>
TEST_CASE_ISOLATED("game: the main menu under a match's next room leaves it the game's own data, a fan campaign held")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    REQUIRE(MCTestGame::StartLogistics());
    const MCTestGame::SaveGameCleanup cleanup;
    const MCPackGot pack("mc_coop_packages_match");

    if (!pack.Linked())
    {
        return;
    }

    REQUIRE(MCFanCampaign::Change(std::string(PackId)));
    MCFanCampaign::Hold();
    MCTestGuest::OpenLan();
    HostRoom(MatchRoomPort);
    CHECK(OwnDataPlay());
    MCMainMenuScreens::ShowMain();
    CHECK(OwnDataPlay());

    GlobalLog()->SetUpMainScreen();
    CHECK(MultiPlayer() == nullptr);
    CHECK(PackPlays());
    REQUIRE(MCFanCampaign::Change(std::nullopt));
    MCFanCampaign::Hold();
}

namespace
{
    /// <summary>
    /// The package got again as an update of it left it: version <see cref="UpdatedVersion"/>, its master mission file
    /// <paramref name="master"/>, which campaign.json lists as <paramref name="hash"/>.
    /// </summary>
    void UpdatePack(std::string_view master, std::string_view hash)
    {
        const std::filesystem::path package =
            MCFileSystem::GameRoot() / MCFileSystem::FromUtf8(MCFanCampaign::Folder) / MCFileSystem::FromUtf8(PackId);
        const auto write = [&package](std::string_view name, std::string_view text)
        {
            std::ofstream out(package / MCFileSystem::FromUtf8(name), std::ios::binary);
            out << text;
            out.flush();
            REQUIRE(out.good());
        };

        write(PackMasterPath, master);
        write(MCFanCampaign::Manifest,
              ManifestOf(PackId, PackName, UpdatedVersion, std::array{MCListed{PackMasterPath, hash}}));
    }
}

/// <summary>
/// Port-only (Redux HD; the workspace's SPEC-coop.md, "Seats and the save"): a kept co-op campaign goes on in the mission
/// it was kept at where an update of its package moved it, found by its name as single player's saves find it, its seats
/// and its room with it; with the mission gone from the campaign the copy isn't hosted, and stays.
/// </summary>
TEST_CASE_ISOLATED("game: a kept fan campaign's co-op goes on in its mission where an update of the package moved it")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    REQUIRE(MCTestGame::StartLogistics());
    const MCTestGame::SaveGameCleanup cleanup;
    const std::string own = OwnMaster();
    const MCPackGot pack("mc_coop_packages_updated");

    if (!pack.Linked())
    {
        return;
    }

    MCTestGuest::OpenLan();
    MCRoomScreen& room = HostRoom(UpdatedPort);
    REQUIRE(MCChooseCampaignModel::Host(PackChoice()));
    Settle();
    CHECK_EQ(Session().Campaign.Mission, 0);
    const std::string kept = Session().Campaign.Id;
    const MCCoopPackage before = PackHere();
    REQUIRE(MCChooseCampaignModel::Host({.Campaign = MCSaves::MCCampaign::Original}));
    Settle();
    REQUIRE(OwnDataPlay());

    // The update has 1998's order: the kept mission the campaign's second.
    UpdatePack(own, "a2");
    CHECK(PackHere().Key != before.Key);
    const std::vector<MCCoopCopy> copies = MCCoopCampaign::Copies(std::string(PackId));
    REQUIRE_EQ(copies.size(), size_t{1});
    CHECK_EQ(copies.front().Scenario, std::string(PackFirst));
    CHECK_EQ(MCSaves::CampaignMission(MCSaves::MCCampaign::Original, std::string(PackId), copies.front().Mission,
                                      copies.front().Scenario)
                 .Mission,
             2);
    REQUIRE(MCChooseCampaignModel::Host(PackChoice(kept)));
    Settle();
    CHECK(PackPlays());
    CHECK_EQ(Session().Campaign.Id, kept);
    CHECK_EQ(Session().Campaign.Mission, 1);
    CHECK_EQ(GlobalLog()->CurrentMission, 1);
    CHECK_EQ(MultiPlayer()->RoomMap.Packet, MCCoopRoom::PacketName(PackFirst, PackHere()));
    CHECK(room.Coop().Seen().Where.ends_with("Mission 2"));

    // Gone from the campaign: not hosted, the room on 1998's again, and the copy stays.
    REQUIRE(MCChooseCampaignModel::Host({.Campaign = MCSaves::MCCampaign::Original}));
    Settle();
    std::string without = own;

    for (size_t at = 0; at + PackFirst.size() <= without.size(); at++)
    {
        if (MCIEquals(std::string_view(without).substr(at, PackFirst.size()), PackFirst))
        {
            without.replace(at, PackFirst.size(), PackSecond);
        }
    }

    UpdatePack(without, "a3");
    CHECK(!MCChooseCampaignModel::Host(PackChoice(kept)));
    CHECK(OwnDataPlay());
    const std::vector<MCCoopCopy> left = MCCoopCampaign::Copies(std::string(PackId));
    REQUIRE_EQ(left.size(), size_t{1});

    // Named as no mission: red before, as the one now at its number, which its load refuses.
    CHECK(!MCSaves::CampaignMission(MCSaves::MCCampaign::Original, std::string(PackId), left.front().Mission,
                                    left.front().Scenario)
               .Read);
    MCTestGuest::PressInRoom("leave");
    REQUIRE(SettleUntil(MCTestGuest::OnLan));
}

/// <summary>
/// Port-only (Redux HD; the workspace's SPEC-coop.md, "Hosting"): CHOOSE CAMPAIGN shows a fan campaign's next mission on
/// the map its own data have for it. Red before: on 1998's of that name.
/// </summary>
TEST_CASE_ISOLATED("game: CHOOSE CAMPAIGN shows a fan campaign's mission on its own map")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    REQUIRE(MCTestGame::StartLogistics());
    const MCTestGame::SaveGameCleanup cleanup;
    const MCPackGot pack("mc_coop_packages_map");

    if (!pack.Linked())
    {
        return;
    }

    MCTestGuest::OpenLan();
    MCRoomScreen& room = HostRoom(ChosenMapPort);
    room.PressChooseCampaign();
    Settle();
    REQUIRE(ChooseCampaignWindowShown());
    MCChooseCampaignWindow& choose = *ChooseCampaignWindow();
    const std::vector<MCChooseCampaignEntry>& campaigns = choose.Model().Campaigns();
    const auto fans = std::ranges::find(campaigns, std::optional<std::string>(PackId), &MCChooseCampaignEntry::Package);
    REQUIRE(fans != campaigns.end());
    choose.PickCampaign(static_cast<int>(fans - campaigns.begin()));
    Settle();
    CHECK_EQ(choose.Seen().Picture, std::format("map:{}@{}", PackFirst, PackId));

    // 1998's first again: its own.
    choose.PickCampaign(0);
    Settle();
    CHECK_EQ(choose.Seen().Picture, std::string("map:mis0101"));
}

namespace
{
    /// <summary>Co-op save <paramref name="save"/> as another game would send it with its header saying what <paramref name="say"/> makes it say.</summary>
    std::vector<uint8_t> SaidOtherwise(std::span<const uint8_t> save, const std::function<void(MCCoopHeader&)>& say)
    {
        const std::expected<MCCoopCampaign, std::string> campaign = MCCoopCampaign::FromImage(save);
        const std::expected<MCCoopImages, std::string> images = MCCoopCampaign::Images(save);
        REQUIRE(campaign.has_value());
        REQUIRE(images.has_value());
        MCCoopHeader header = campaign->Header();
        say(header);
        const std::expected<std::vector<uint8_t>, std::string> made = header.SaveOf(*images);
        REQUIRE(made.has_value());
        return *made;
    }

    bool Among(const std::vector<MCCoopCopy>& copies, std::string_view id)
    {
        return std::ranges::contains(copies, id, &MCCoopCopy::Id);
    }
}

/// <summary>
/// Port-only (Redux HD; the workspace's SPEC-coop.md, "Seats and the save"): each campaigns' co-op saves are kept in
/// their own save folder alone, whatever a host sends: one of 1998's never among a fan campaign's, nor one of those
/// among 1998's, by its header or by its seats' own word, the copy already kept there left as it was; and a copy found
/// in another's folder isn't listed as one of its campaigns'. Red before: each written, over the copy of that id, and
/// listed.
/// </summary>
TEST_CASE_ISOLATED("game: a co-op save is kept and listed among its own package's campaigns alone")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    REQUIRE(MCTestGame::StartLogistics());
    const MCTestGame::SaveGameCleanup cleanup;
    const MCPackGot pack("mc_coop_packages_folders");

    if (!pack.Linked())
    {
        return;
    }

    constexpr std::array<std::string_view, 2> Players = {HostName, GuestName};
    constexpr uint32_t Newer = 50;
    const std::string own = MCTestGuest::KeepCoopCopy(MCSaves::MCCampaign::Original, Players, 1);
    const std::vector<uint8_t> ownSave = MCCoopCampaign::ReadCopy(own).value_or(std::vector<uint8_t>());
    MCTestGuest::OpenLan();
    HostRoom(FoldersPort);
    REQUIRE(MCChooseCampaignModel::Host(PackChoice()));
    Settle();
    const std::string fans = Session().Campaign.Id;
    const std::vector<uint8_t> fansSave = MCCoopCampaign::ReadCopy(fans).value_or(std::vector<uint8_t>());
    REQUIRE(!fansSave.empty());

    // The package in play: 1998's isn't written there, under its own id or, newer, under that of the copy kept.
    const std::vector<uint8_t> itsSeats = SaidOtherwise(fansSave,
                                                        [&own](MCCoopHeader& header)
                                                        {
                                                            header.Id = own;
                                                            header.Serial += Newer;
                                                            header.Package.reset();
                                                            header.Scenario.clear();
                                                        });
    CHECK_EQ(MCCoopCampaign::KeepCopy(ownSave), MCCoopKept::Refused);
    CHECK_EQ(MCCoopCampaign::KeepHostsCopy(ownSave, true), MCCoopKept::Refused);
    CHECK(!MCCoopCampaign::ReadCopy(own).has_value());
    REQUIRE(MCChooseCampaignModel::Host({.Campaign = MCSaves::MCCampaign::Original}));
    Settle();
    REQUIRE(OwnDataPlay());
    const std::vector<uint8_t> asFans = SaidOtherwise(ownSave,
                                                      [&fans](MCCoopHeader& header)
                                                      {
                                                          header.Id = fans;
                                                          header.Serial += Newer;
                                                      });

    // 1998's data in play: the package's isn't, by its header or, its header 1998's, by its seats.
    CHECK_EQ(MCCoopCampaign::KeepCopy(fansSave), MCCoopKept::Refused);
    CHECK_EQ(MCCoopCampaign::KeepHostsCopy(fansSave, true), MCCoopKept::Refused);
    CHECK_EQ(MCCoopCampaign::KeepCopy(itsSeats), MCCoopKept::Refused);
    CHECK(!Among(MCCoopCampaign::Copies(std::nullopt), fans));
    CHECK(MCCoopCampaign::ReadCopy(own) == ownSave);

    // Later, on the thread that writes: refused too, and 1998's with the package's id in play there.
    REQUIRE(MCFanCampaign::Change(std::string(PackId)));
    const uint64_t later = MCCoopCampaign::KeepLater(fans, asFans, {});
    MCCoopCampaign::FinishKeeping();
    CHECK(MCCoopCampaign::KeptLater(later) == std::optional(MCCoopKept::Refused));
    CHECK(MCCoopCampaign::ReadCopy(fans) == fansSave);

    // One of 1998's found in the package's folder isn't one of its campaigns'.
    const std::filesystem::path folder =
        MCFileSystem::ResolveWrite(GamePath(SavePath, fans, MCCoopCampaign::CopyExtension)).parent_path();
    REQUIRE(MCFanCampaign::Change(std::nullopt));
    const std::string file = std::format("{}{}", own, MCCoopCampaign::CopyExtension);
    std::filesystem::copy_file(MCTestGuest::CoopCopyFile(own), folder / MCFileSystem::FromUtf8(file));
    const std::vector<MCCoopCopy> listed = MCCoopCampaign::Copies(std::string(PackId));
    CHECK(Among(listed, fans));
    CHECK(!Among(listed, own));
    CHECK(Among(MCCoopCampaign::Copies(std::nullopt), own));
}

/// <summary>
/// Port-only (Redux HD; the workspace's SPEC-coop.md, "Hosting"): the co-op copies in the game's own folder (a game whose
/// user folder is the game folder) are 1998's: a fan campaign's data never give them as its own. Red before: listed among
/// the fan campaign's.
/// </summary>
TEST_CASE_ISOLATED("game: a co-op copy in the game folder isn't a fan campaign's")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    REQUIRE(MCTestGame::StartLogistics());
    // A user folder of its own: another test's copy left in the shared one would be read with no game's data to check
    // its 'Mechs by.
    const MCScratchFolder user(Group, "copies-user");
    const std::filesystem::path shared = MCFileSystem::UserRoot();
    MCFileSystem::SetUserRoot(user.Path());
    constexpr std::array<std::string_view, 2> Players = {HostName, GuestName};
    const std::string own = MCTestGuest::KeepCoopCopy(MCSaves::MCCampaign::Original, Players, 1);
    const std::filesystem::path kept = MCTestGuest::CoopCopyFile(own);
    const MCScratchGame game("copies");
    game.Manifest(PackId, ManifestOf(PackId, PackName, PackVersion, {}));
    const std::filesystem::path saves = MCFileSystem::GameRoot() / "data" / "savegame";
    std::filesystem::create_directories(saves);
    // (Moved, not copied: the user folder's own would be the one found.)
    std::filesystem::rename(kept, saves / kept.filename());
    const MCTestFans::MCPackageWrites writes(PackId);
    MCFanCampaign::MCReader reader{std::string(PackId)};
    CHECK(reader.FindFileSources(GamePath(SavePath, "*", MCCoopCampaign::CopyExtension)).empty());
    CHECK(MCCoopCampaign::Copies(std::string(PackId)).empty());
    CHECK(Among(MCCoopCampaign::Copies(std::nullopt), own));
    MCFileSystem::SetUserRoot(shared);
}

/// <summary>
/// Port-only (Redux HD; the workspace's SPEC-coop.md, "Hosting"): the data in play stay while this game's seat is in the
/// planning's logistics, whatever map the room's host asks about: the planning's changes are saved among the package's
/// copies, and its data come off once the campaign goes. Red before: off at once, and the save written among 1998's.
/// </summary>
TEST_CASE_ISOLATED("game: a host's word of another map leaves a fan campaign's planning its data and its save")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    REQUIRE(MCTestGame::StartLogistics());
    const MCTestGame::SaveGameCleanup cleanup;
    const MCPackGot pack("mc_coop_packages_planned");

    if (!pack.Linked())
    {
        return;
    }

    MCTestGuest::OpenLan();
    HostRoom(PlannedPort);
    REQUIRE(MCChooseCampaignModel::Host(PackChoice()));
    Settle();
    const std::string id = Session().Campaign.Id;
    REQUIRE(MCCoopSession::PutOwnSeatIn());
    const uint32_t before = Session().Campaign.Serial;
    ResourcePoints++;
    Session().SeatChanged(*Session().OwnSeatIn);

    // A match's map, one of 1998's campaign's, and another package's: each lets the planning be.
    const std::string match = GamePath(SavePath, "ARENA", Extension);
    const std::string another = PacketPath(PackFirst, MCCoopPackage{.Id = std::string(NotGotId), .Key = 1});

    for (const std::string& asked : {match, PacketPath(PackSecond, std::nullopt), another})
    {
        const MCTest::Scope scope{asked};
        CHECK(!MCCoopRoom::Provide(asked).has_value());
        CHECK(PackPlays());
    }

    // The match loaded all the same, by a host that goes on without this game: not the planning's end.
    MCCoopSession::RoomPlaysMatch();
    CHECK(MCCoopSession::Current().has_value());

    // The planning left, and the campaign: saved in its own folder, then its data off.
    MCCoopSession::LetGo();
    MCCoopCampaign::FinishKeeping();
    CHECK(OwnDataPlay());
    CHECK(!Among(MCCoopCampaign::Copies(std::nullopt), id));
    const std::vector<MCCoopCopy> copies = MCCoopCampaign::Copies(std::string(PackId));
    REQUIRE_EQ(copies.size(), size_t{1});
    CHECK_EQ(copies.front().Id, id);
    CHECK(MCSerialBefore(before, copies.front().Serial));
}

/// <summary>
/// Port-only (Redux HD; the workspace's SPEC-coop.md, "Leaving"): a fan campaign's room whose host asks about another
/// map, then leaves without loading it, goes on under this game with the campaign, its package's data in play again. Red
/// before: they were off since the host asked, its save wasn't read, and the players were sent back to their games.
/// </summary>
TEST_CASE_ISOLATED("game: a fan campaign's room left to a guest as its host asked about another map goes on")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    REQUIRE(MCTestGame::StartLogistics());
    const MCTestGame::SaveGameCleanup cleanup;
    const MCPackGot pack("mc_coop_packages_left");

    if (!pack.Linked())
    {
        return;
    }

    MCTestGuest::OpenLan();
    HostRoom(LeftAskingPort);
    REQUIRE(MCChooseCampaignModel::Host(PackChoice()));
    Settle();
    const std::string id = Session().Campaign.Id;
    const std::vector<uint8_t> save = MCCoopCampaign::ReadCopy(id).value_or(std::vector<uint8_t>());
    REQUIRE(!save.empty());
    const std::string packet = MCCoopRoom::PacketName(PackFirst, PackHere());
    const std::string original = MCCoopRoom::PacketName(PackFirst);

    // The packet the room last loaded: the campaign's, or 1998's of the mission of the same name, the campaign's own not
    // here yet (red before: that one stayed the room's).
    for (const std::string& loaded : {packet, original})
    {
        const MCTest::Scope scope{loaded};
        MCCoopHostSide::AsGuestTold(Session().TableShown(), save);
        CHECK(!MCCoopRoom::Provide(PacketPath(PackFirst, std::nullopt)).has_value());
        REQUIRE(OwnDataPlay());
        GlobalLog()->Room.LoadedMission = loaded;
        MCCoopHostSide::HostGone(GuestName);
        REQUIRE(MCCoopSession::Current().has_value());
        CHECK(Session().Hosting);
        CHECK_EQ(Session().Campaign.Id, id);
        CHECK(PackPlays());
        Settle();
        CHECK(MCTestGuest::InRoom());
        CHECK_EQ(MCTestGuest::DialogText(), std::string());
        CHECK((MCCoopRoom::Named(GlobalLog()->Room.LoadedMission) == MCCoopRoom::Named(packet)));
    }
}

/// <summary>
/// Port-only (Redux HD; the workspace's SPEC-coop.md, "Hosting"): the door of a fan campaign's co-op room lets in a game
/// with the same package; refuses one without it, or with another version, by its name, and a build before co-op's fan
/// campaigns by the co-op it lacks, the words that build's games list shows as it knows them.
/// </summary>
TEST_CASE_ISOLATED("game: a fan campaign's co-op room lets in a game with the same package alone, the others told why")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    REQUIRE(MCTestGame::StartLogistics());
    const MCTestGame::SaveGameCleanup cleanup;
    const MCPackGot pack("mc_coop_packages_door");

    if (!pack.Linked())
    {
        return;
    }

    MCTestGuest::OpenLan();
    HostRoom(DoorPort);
    REQUIRE(MCChooseCampaignModel::Host(PackChoice()));
    Settle();
    const uint32_t key = PackHere().Key;
    // This game's own card says it.
    CHECK_EQ(MCJoinCardPackages(MCOwnJoinCard()), std::vector<uint32_t>{key});
    constexpr uint32_t Earlier = MCMatchFeature::Supported & ~MCMatchFeature::CoopPackages;
    const std::string title = MCUpperText(PackTitle);

    for (const auto& [features, keys, refused] :
         {std::tuple{Earlier, std::vector<uint32_t>{}, std::string("CO-OP")},
          std::tuple{MCMatchFeature::Supported, std::vector<uint32_t>{}, title},
          std::tuple{MCMatchFeature::Supported, std::vector<uint32_t>{key + 1}, title}})
    {
        const std::unique_ptr<Guest> guest = GuestWith(features, keys);
        CHECK(!Joins(*guest, DoorPort));
        CHECK_EQ(MCUpperText(guest->Refusal()), refused);
    }

    const std::unique_ptr<Guest> same = GuestWith(MCMatchFeature::Supported, {key + 1, key});
    CHECK(Joins(*same, DoorPort));
    CHECK_EQ(same->Refusal(), std::string());
}

/// <summary>
/// Port-only (Redux HD; the workspace's SPEC-coop.md, "Hosting"): a fan campaign chosen in a room whose guest can't play
/// it is told to its host by the guest's name and the campaign's, with what the guest does: gets it, upgrades (a build
/// before co-op's fan campaigns), or updates both (another version); the room doesn't begin.
/// </summary>
TEST_CASE_ISOLATED("game: a co-op room tells its host who lacks the fan campaign, by name, and what to do")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    REQUIRE(MCTestGame::StartLogistics());
    const MCTestGame::SaveGameCleanup cleanup;
    const MCPackGot pack("mc_coop_packages_lacking");

    if (!pack.Linked())
    {
        return;
    }

    MCTestGuest::OpenLan();
    HostRoom(LackingPort);
    const uint32_t hostId = MultiPlayer()->SessionManager->MyPlayerID;
    const std::unique_ptr<Guest> guest = GuestWith(MCMatchFeature::Supported, {});
    guest->HoldFileAnswers();
    REQUIRE(Joins(*guest, LackingPort));
    MCTestGuest::IntoRoom(*guest);
    guest->SendRules(hostId, MCMatchRule::Supported, MCMatchFeature::Supported);
    Settle();
    const std::string packet = PacketPath(PackFirst, PackHere());
    const auto saysOnce = [&guest](std::string_view text)
    {
        REQUIRE(MCChooseCampaignModel::Host(PackChoice()));
        REQUIRE(SettleUntil([] { return !MultiPlayer()->HeldInquiry.has_value(); }));
        guest->ReleaseFileAnswers();
        // A slow disk takes longer than an answer to read the campaign's files.
        CHECK(SettleUntil([text] { return MCTestGuest::DialogText() == text; }, PlayedWait));
        CHECK_EQ(MCTestGuest::DialogText(), std::string(text));
        CHECK(!GlobalLog()->Room.CanStart);
        MCTestGuest::PressDialogOk();
        guest->HoldFileAnswers();
        Settle();
    };

    // Hasn't it: no file (its game couldn't write the room's packet).
    guest->AnswerFiles(NoFile);
    saysOnce(std::format("Tell {} to get {} in CAMPAIGNS.", GuestName, PackTitle));

    // Has another version: its packet, its own package's key in it, is another file.
    guest->AnswerData(
        MCDataAnswerBytes({.Copy = true,
                           .Others = 1,
                           .Files = {{.Path = packet, .From = MCDataFrom::Loose, .Length = 22, .Hash = 0x1a2b3c4d}}}));
    guest->AnswerFiles(0x1234567);
    saysOnce(
        std::format("{} has another version of {}. Update both games to the latest Redux HD.", GuestName, PackTitle));

    // A build with co-op on 1998's campaigns alone.
    constexpr uint32_t Earlier = MCMatchFeature::Supported & ~MCMatchFeature::CoopPackages;
    guest->SendRules(hostId, MCMatchRule::Supported, Earlier);
    REQUIRE(SettleUntil([&guest] { return MultiPlayer()->FeaturesOf(guest->Id()) == Earlier; }));
    guest->AnswerData({});
    guest->AnswerFiles(NoFile);
    saysOnce(std::format("Tell {} to upgrade for {}.", GuestName, PackTitle));
}

/// <summary>
/// Port-only (Redux HD; the workspace's SPEC-coop.md, "Hosting"): a guest's game lays the room's package as its host asks
/// about the campaign's room packet, answers with the same data as the host's, and gives its own data back as the host
/// asks about another map, as it leaves, and as the host goes. One without the package, or with another version, tells its
/// player once, by name, and loads nothing.
/// </summary>
TEST_CASE_ISOLATED("game: a guest's game plays the room's fan campaign's data, its own again on every way out")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    REQUIRE(MCTestGame::StartLogistics());
    const MCTestGame::SaveGameCleanup cleanup;
    const MCPackGot pack("mc_coop_packages_guest");

    if (!pack.Linked())
    {
        return;
    }

    OfferNotGot();
    MCTestGuest::OpenLan();
    std::unique_ptr<Host> fox;
    const auto join = [&fox]
    {
        fox = std::make_unique<Host>();
        REQUIRE(fox->Open(GuestPort, std::string(HostName), std::string(RoomGameName)));
        MCTestGuest::JoinFromLan(GuestPort, GuestName);
        const uint32_t me = MultiPlayer()->SessionManager->MyPlayerID;
        fox->SendNumbers(me, {fox->Id(), me});
        fox->SendRules(me, MCMatchRule::Supported);
        REQUIRE(SettleUntil([&fox] { return MultiPlayer()->SessionManager->ServerID == fox->Id(); }));
    };

    const auto reported = [&fox](const std::string& packet) -> std::optional<uint32_t>
    {
        const auto reports = fox->FileReports();
        const auto found = std::ranges::find(reports, packet, &std::pair<std::string, uint32_t>::first);
        return found != reports.end() ? std::optional(found->second) : std::nullopt;
    };

    join();
    CHECK(OwnDataPlay());
    const std::string packet = PacketPath(PackFirst, PackHere());
    const std::string match = GamePath(SavePath, "ARENA", Extension);
    fox->SendFileInquiry(MultiPlayer()->SessionManager->MyPlayerID, packet);
    REQUIRE(SettleUntil([&] { return reported(packet).has_value(); }, PlayedWait));
    CHECK(PackPlays());
    CHECK(*reported(packet) != NoFile);
    CHECK_EQ(*reported(packet), MCMissionDataHash(packet));
    CHECK_EQ(MCTestGuest::DialogText(), std::string());
    fox->SendLoadMission(MultiPlayer()->SessionManager->MyPlayerID, packet);
    CHECK(SettleUntil([] { return MultiPlayer()->RoomMap.Packet == MCCoopRoom::PacketName(PackFirst, PackHere()); }));

    // Another map: off. The campaign again, then the room left: off.
    fox->SendFileInquiry(MultiPlayer()->SessionManager->MyPlayerID, match);
    CHECK(SettleUntil(OwnDataPlay));
    fox->SendFileInquiry(MultiPlayer()->SessionManager->MyPlayerID, packet);
    REQUIRE(SettleUntil(PackPlays));
    MCTestGuest::PressInRoom("leave");
    REQUIRE(SettleUntil(MCTestGuest::OnLan));
    CHECK(OwnDataPlay());
    fox.reset();

    // Told of the campaign, then the host loads a match's map: the campaign goes with its data (red before: kept, for
    // the room to go back to once its host had left).
    join();
    fox->SendFileInquiry(MultiPlayer()->SessionManager->MyPlayerID, packet);
    REQUIRE(SettleUntil(PackPlays));
    MCCoopSession::TakeSeatTable({.CampaignId = MCRandomId(), .Package = PackHere()});
    REQUIRE(MCCoopSession::Current().has_value());
    fox->SendFileInquiry(MultiPlayer()->SessionManager->MyPlayerID, match);
    fox->SendLoadMission(MultiPlayer()->SessionManager->MyPlayerID, match);
    CHECK(SettleUntil([] { return !MCCoopSession::Current().has_value(); }));
    CHECK(OwnDataPlay());

    // The host gone.
    fox->SendFileInquiry(MultiPlayer()->SessionManager->MyPlayerID, packet);
    REQUIRE(SettleUntil(PackPlays));
    fox->Close();
    CHECK(SettleUntil(OwnDataPlay));

    if (!MCTestGuest::DialogText().empty())
    {
        MCTestGuest::PressDialogOk();
    }

    REQUIRE(SettleUntil(MCTestGuest::OnLan));
    fox.reset();

    // A campaign it hasn't: said once, its host told it has no such file, nothing loaded. Another version: said too.
    join();
    const std::string notGot = PacketPath(PackFirst, MCCoopPackage{.Id = std::string(NotGotId), .Key = 1});
    MCCoopPackage other = PackHere();
    other.Key++;
    const std::string otherVersion = PacketPath(PackFirst, other);

    for (const auto& [asked, said] :
         {std::pair{notGot, std::format("Get {} in CAMPAIGNS to join this game.", NotGotTitle)},
          std::pair{otherVersion,
                    std::format("This game plays another version of {}. Update both games to join.", PackTitle)}})
    {
        const MCTest::Scope scope{asked};
        const uint32_t me = MultiPlayer()->SessionManager->MyPlayerID;
        fox->SendFileInquiry(me, asked);
        CHECK(SettleUntil([&said] { return MCTestGuest::DialogText() == said; }));
        CHECK_EQ(MCTestGuest::DialogText(), said);
        MCTestGuest::PressDialogOk();
        REQUIRE(SettleUntil([&] { return reported(asked).has_value(); }));
        CHECK_EQ(*reported(asked) == NoFile, asked == notGot);
        fox->SendFileInquiry(me, asked);
        fox->SendLoadMission(me, asked);
        Settle();
        CHECK_EQ(MCTestGuest::DialogText(), std::string());
        CHECK(!asked.contains(MultiPlayer()->RoomMap.Packet) || MultiPlayer()->RoomMap.Packet.empty());
    }

    // Said again once the room has been on another map, and in another room (red before: once until the game was closed,
    // the player left in a room that never started without a word).
    const std::string get = std::format("Get {} in CAMPAIGNS to join this game.", NotGotTitle);
    const auto saysGet = [&]
    {
        fox->SendFileInquiry(MultiPlayer()->SessionManager->MyPlayerID, notGot);
        CHECK(SettleUntil([&get] { return MCTestGuest::DialogText() == get; }));
        MCTestGuest::PressDialogOk();
        Settle();
    };

    saysGet();
    fox->SendFileInquiry(MultiPlayer()->SessionManager->MyPlayerID, match);
    Settle();
    saysGet();
    MCTestGuest::PressInRoom("leave");
    REQUIRE(SettleUntil(MCTestGuest::OnLan));
    fox.reset();
    join();
    saysGet();
}

namespace
{
    // ---- Two games: the host's this test's, the guest's a peer's ----

    constexpr std::string_view FolderOption = "coop-packages-folder";
    /// <summary>The files the two games signal by.</summary>
    constexpr std::string_view HostingSignal = "hosting";
    constexpr std::string_view SeatedSignal = "seated";
    constexpr std::string_view PlanningSignal = "planning";
    constexpr std::string_view HostLeftSignal = "host-left";

    bool Signalled(const std::filesystem::path& folder, std::string_view signal)
    {
        return std::filesystem::exists(folder / signal);
    }

    /// <summary>The mission the campaign's briefing shows, by its number in the campaign.</summary>
    bool Planning()
    {
        return MCCampaignMenu::Shown() && !MCScreenChange::Running();
    }

    /// <summary>
    /// The guest's game: joins Fox's room, is seated in its fan campaign (the package laid here, the seat table naming
    /// it), plans its first mission, and has its own data back once the host has gone.
    /// </summary>
    void PlayAsGuest(const std::filesystem::path& folder)
    {
        REQUIRE(MCTestGame::StartLogistics());
        const MCTestGame::SaveGameCleanup cleanup;
        const MCPackGot pack("mc_coop_packages_two_guest");
        REQUIRE(pack.Linked());
        MCTestGuest::OpenLan();
        MCTwoGames::PlayTo("the host's room", [&folder] { return Signalled(folder, HostingSignal); });
        MCTestGuest::JoinFromLan(TwoGamesPort, GuestName);
        MCTwoGames::PlayTo("this game seated",
                           []
                           {
                               const MCOptionalRef<MCCoopSession> session = MCCoopSession::Current();
                               return session.has_value() && session->get().OwnSeat().has_value();
                           });
        CHECK(PackPlays());
        REQUIRE(RoomScreenShown());
        MCTwoGames::PlayTo("the room's mission",
                           [] { return RoomScreen()->Coop().Seen().Where.starts_with(PackCampaign); });
        CHECK_EQ(MultiPlayer()->RoomMap.Packet, MCCoopRoom::PacketName(PackFirst, PackHere()));
        const std::string campaign = Session().Campaign.Id;
        MCTwoGames::Say(folder / SeatedSignal, "1");
        MCTwoGames::PlayTo("the planning", Planning);
        CHECK(PackPlays());
        CHECK_EQ(MCCampaignMenu::ReadMission().Briefing.TimeLimit, std::string(PackTimeLimit));
        // The copy it keeps: the package's own.
        const std::vector<MCCoopCopy> copies = MCCoopCampaign::Copies(std::string(PackId));
        CHECK(std::ranges::contains(copies, campaign, &MCCoopCopy::Id));
        MCTwoGames::Say(folder / PlanningSignal, "1");
        MCTwoGames::PlayTo("the host gone", [&folder] { return Signalled(folder, HostLeftSignal); });
        MCTwoGames::PlayTo("its own data back",
                           []
                           {
                               if (!MCTestGuest::DialogText().empty())
                               {
                                   MCTestGuest::PressDialogOk();
                               }

                               return OwnDataPlay();
                           });
    }
}

/// <summary>
/// Port-only (Redux HD; the workspace's SPEC-coop.md, "Hosting"): two games on the loopback play a fan campaign's co-op,
/// each with the package: the guest in the room before the campaign is chosen is seated in it, its game's data the
/// package's, both plan its first mission, its BRIEFING giving the battle's own time limit, and once the host has left
/// each has its own data back.
/// </summary>
TEST_CASE_ISOLATED("game: two games play a fan campaign's co-op on its package's data, their own again after")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    if (const auto shared = MCTest::Option(FolderOption); shared.has_value())
    {
        PlayAsGuest(MCFileSystem::FromUtf8(*shared));
        return;
    }

    MCScratchFolder folder("mc_tests_coop_packages", TwoGamesPort);
    // Before this game opens its sockets, which the peer would hold too.
    MCTestGuest::PeerProcess ironside(GuestName, {{std::string(FolderOption), MCFileSystem::ToUtf8(folder.Path())}});
    REQUIRE(MCTestGame::StartLogistics());
    const MCTestGame::SaveGameCleanup cleanup;
    const MCPackGot pack("mc_coop_packages_two_host");

    if (!pack.Linked())
    {
        return;
    }

    MCTestGuest::OpenLan();
    MCRoomScreen& room = HostRoom(TwoGamesPort);
    MCTwoGames::Say(folder.Path() / HostingSignal, "1");
    MCTwoGames::PlayTo("the guest in the room",
                       [&ironside]
                       {
                           const std::shared_ptr<MCFidpPlayer> guest = MCTestGuest::PlayerNamed(GuestName);
                           return (guest != nullptr && MCTestGuest::RoomShowsReady(guest->Id)) || ironside.Ended();
                       });
    REQUIRE(!ironside.Ended());
    REQUIRE(MCChooseCampaignModel::Host(PackChoice()));
    const uint32_t guest = MCTestGuest::PlayerNamed(GuestName)->Id;
    MCTwoGames::PlayTo("the guest asking for its seat",
                       [guest, &ironside] { return Session().Asked(guest) || ironside.Ended(); });
    REQUIRE(!ironside.Ended());
    MCTwoGames::PlayTo("the room's data check", [] { return MCTestGuest::DialogText().empty(); });

    // New to the campaign: seated by its host unless the room did.
    if (!Session().Campaign.SeatOf(guest).has_value())
    {
        REQUIRE(room.Coop().PressSeat(guest, 2));

        if (MCRmlDialogs::Shown())
        {
            MCRmlDialogs::Dialog()->PressMain();
        }
    }

    MCTwoGames::PlayTo("the guest seated", [&] { return Signalled(folder.Path(), SeatedSignal) || ironside.Ended(); });
    MCTwoGames::PlayTo("BEGIN PLANNING", [&] { return room.Coop().Seen().CanBegin || ironside.Ended(); });
    REQUIRE(!ironside.Ended());
    room.PressBegin();
    MCTwoGames::PlayTo("the planning", Planning);
    CHECK(PackPlays());
    // BRIEFING's limit is the battle's, as single player's is (MCBriefingText::UseBattle).
    CHECK_EQ(MCCampaignMenu::ReadMission().Briefing.TimeLimit, std::string(PackTimeLimit));
    MCTwoGames::PlayTo("the guest's planning",
                       [&] { return Signalled(folder.Path(), PlanningSignal) || ironside.Ended(); });
    MCMenuScreens::ExitToGames();
    CHECK(SettleUntil(OwnDataPlay));
    MCTwoGames::Say(folder.Path() / HostLeftSignal, "1");
    CHECK(ironside.Passed());
}

namespace
{
    /// <summary>The tool's option, and its room's port.</summary>
    constexpr std::string_view EveryPackageOption = "coop-packages";
    constexpr std::string_view EveryPackagePort = "29225";

    /// <summary>
    /// What a new co-op campaign on the data in play deals each of <paramref name="seats"/> players from start file
    /// <paramref name="startFile"/>, as the tool prints it: "2 'Mechs, 0 vehicles, 2 pilots, 80000 RP; ...",
    /// those who may come after them last.
    /// </summary>
    std::string DealtText(std::string_view startFile, size_t seats)
    {
        const MCCoopHostSide::MCShopAside aside;
        MCCoopCampaign campaign;

        for (size_t seat = 0; seat < seats; seat++)
        {
            const auto player = static_cast<uint32_t>(seat + 1);
            REQUIRE_EQ(campaign.Seat(MCRandomId(), std::format("Player {}", player), player), std::optional(seat));
        }

        if (!campaign.DealStart(startFile))
        {
            return "its start file isn't read";
        }

        std::vector<MCCoopCompany> dealt;
        std::ranges::move(campaign.Seats | std::views::transform(&MCCoopSeat::Company), std::back_inserter(dealt));
        // And who comes after them: dealt as if there from the start.
        std::ranges::move(campaign.Openings, std::back_inserter(dealt));
        CHECK_EQ(dealt.size(), MCCoopCampaign::MostSeats);
        std::string text;

        for (const MCCoopCompany& seat : dealt)
        {
            // Everyone has something to field in the first mission.
            CHECK(seat.MechList->Mechs.size() + seat.ForceMechList->Mechs.size() + seat.VehicleList->Vehicles.size() +
                      seat.ForceVehicleList->Vehicles.size() >
                  size_t{0});
            text += std::format("{}{} 'Mechs, {} vehicles, {} pilots, {} RP", text.empty() ? "" : "; ",
                                seat.MechList->Mechs.size() + seat.ForceMechList->Mechs.size(),
                                seat.VehicleList->Vehicles.size() + seat.ForceVehicleList->Vehicles.size(),
                                seat.WarriorList->Warriors.size() + seat.AssignedWarriorList->Warriors.size(),
                                seat.ResourcePoints);
        }

        return text;
    }

    /// <summary>
    /// The room's campaign (<paramref name="slot"/> of <paramref name="package"/>) as three players have it at its first
    /// mission, that won with nothing handed over: who is for hire then (" nobody"), and how many seats have no
    /// MechWarrior. There's one for each of those, unless the campaign has none.
    /// </summary>
    std::string HiredAfterWin(MCSaves::MCCampaign slot, const std::string& package)
    {
        constexpr std::array<std::string_view, MCCoopCampaign::MostSeats> Names{HostName, "Second", "Third"};
        const int32_t mission = Session().Campaign.Mission;
        const std::string kept = MCTestGuest::KeepCoopCopy(slot, Names, mission);
        REQUIRE(MCChooseCampaignModel::Host({.Campaign = slot, .Kept = kept, .Package = package}));
        Settle();
        MCCoopSession& session = Session();
        REQUIRE_EQ(session.Campaign.Seats.size(), Names.size());
        REQUIRE_EQ(session.Campaign.Mission, mission);
        session.AfterMission = MCCoopHostSide::WinFor(session.Campaign, 0);
        MCCoopSession::ApplyResults();
        // Taken: a win refused leaves the shop as it was.
        CHECK(session.Campaign.Mission > mission);
        std::string hire;

        for (const std::shared_ptr<MCPurPilotData>& pilot : GlobalLog()->PurPilotList->Pilots)
        {
            if (pilot->Status == MCPurPilotData::ForHire)
            {
                hire += std::format(" {}", pilot->Callsign);
            }
        }

        const auto without = std::ranges::count_if(session.Campaign.Seats,
                                                   [](const MCCoopSeat& seat)
                                                   {
                                                       return seat.Company.WarriorList->Warriors.empty() &&
                                                              seat.Company.AssignedWarriorList->Warriors.empty();
                                                   });
        CHECK((hire.empty() || GlobalLog()->PurPilotList->GetVisiblePilotCount() >= without));
        return std::format("{}; {} without one", hire.empty() ? " nobody" : hire, without);
    }
}

/// <summary>
/// Tool (Redux HD; the workspace's SPEC-coop.md, "Done means"): with <c>--coop-packages 1</c>, as the ledger's test for
/// 1998's two campaigns, every routine the missions of the game folder's packages call is sorted in co-op's ledger; a
/// mission calling one not sorted couldn't be played in co-op, and is listed. A brain its mission names and no file holds
/// is listed too, a fault of the mission's own (89e7a600's held truck names pcrew; it plays without).
/// </summary>
TEST_CASE_ISOLATED(
    "tool: --coop-packages lists the script routines the game folder's fan campaigns call that co-op doesn't sort")
{
    if (!MCTest::Option(EveryPackageOption).has_value() || !MCTestGame::Available())
    {
        return;
    }

    // (A user folder of its own, which gets each package's record.)
    REQUIRE(MCTestGame::StartLogistics());
    const MCTestGame::SaveGameCleanup cleanup;
    const std::vector<MCFanCampaign::MCPackage> packages = MCFanCampaign::Installed(MCFileSystem::GameRoot());
    REQUIRE(!packages.empty());

    for (const MCFanCampaign::MCPackage& package : packages)
    {
        const MCTest::Scope packageScope{package.Id};
        const MCTestFans::MCPackageWrites writes(package.Id);
        REQUIRE(MCFanCampaign::Change(package.Id));

        for (const MCFanCampaign::MCCampaign& campaign : package.Campaigns)
        {
            const auto slot = campaign.Expansion ? MCSaves::MCCampaign::Expansion : MCSaves::MCCampaign::Original;
            const auto missions = static_cast<int32_t>(MCSaves::Game().MissionsOf(slot, package.Id));
            size_t sorted = 0;

            for (int32_t at = 0; at < missions; at++)
            {
                const MCSaves::MCSave mission = MCSaves::CampaignMission(slot, package.Id, at);
                const MCTest::Scope missionScope{std::format("mission {} ({})", at, mission.Scenario)};

                // (A loose file or an archive's, as the mission's load finds it.)
                if (!MCReadMissionModules(MCLowerPath(GamePath(MissionPath, mission.Scenario, ".fit"))).has_value())
                {
                    std::cout << std::format("  {}: mission {} ({}) has no file\n", campaign.Name, at,
                                             mission.Scenario);
                    continue;
                }

                const std::vector<MCAblRoutineKey> unsorted = MCCoopUnsortedRoutines(MCMissionCalls(mission.Scenario));
                sorted += unsorted.empty() ? 1 : 0;

                if (!unsorted.empty())
                {
                    FAIL_CHECK(std::format("not sorted for co-op: {}", MCRoutineNames(unsorted)));
                }
            }

            std::cout << std::format("  {} ({}): {} missions' routines sorted\n", campaign.Name, package.Id, sorted);
        }

        REQUIRE(MCFanCampaign::Change(std::nullopt));
    }
}

/// <summary>
/// Tool (Redux HD; the workspace's SPEC-coop.md, "Hosting"): <c>--coop-packages 1</c> hosts every fan campaign of the
/// game folder's packages (<c>--game</c>'s Campaigns\) in a co-op room, one after another: each starts where single
/// player's does, its copy is kept, and every mission of it makes a room packet and a place in the lists. For a package
/// new to co-op, before its sweep (CoopTests.cpp's --coop-sweep with --coop-sweep-package).
/// </summary>
TEST_CASE_ISOLATED(
    "tool: --coop-packages hosts the game folder's fan campaigns in a co-op room, every mission's packet made")
{
    if (!MCTest::Option(EveryPackageOption).has_value() || !MCTestGame::Available())
    {
        return;
    }

    REQUIRE(MCTestGame::StartLogistics());
    const MCTestGame::SaveGameCleanup cleanup;
    MCTestGuest::OpenLan();
    MCRoomScreen& room = HostRoom(EveryPackagePort);
    const std::vector<MCFanCampaign::MCPackage> packages = MCFanCampaign::Installed(MCFileSystem::GameRoot());
    REQUIRE(!packages.empty());

    for (const MCFanCampaign::MCPackage& package : packages)
    {
        for (const MCFanCampaign::MCCampaign& campaign : package.Campaigns)
        {
            const MCTest::Scope scope{std::format("{}: {}", package.Id, campaign.Name)};
            const auto slot = campaign.Expansion ? MCSaves::MCCampaign::Expansion : MCSaves::MCCampaign::Original;
            const MCTestFans::MCPackageWrites writes(package.Id);
            const bool plays = MCChooseCampaignModel::Host({.Campaign = slot, .Package = package.Id});
            CHECK(plays);

            if (!plays)
            {
                continue;
            }

            Settle();
            CHECK_EQ(MCTestGuest::DialogText(), std::string());
            CHECK(MCFanCampaign::InPlayId() == std::optional(package.Id));
            const std::optional<MCCoopRoom::MCNamed> named = MCCoopRoom::Named(GlobalLog()->Room.MissionFile);
            REQUIRE(named.has_value());
            std::string first = MCSaves::Game().FirstScenarioOf(slot, package.Id);
            std::ranges::transform(first, first.begin(), [](unsigned char c) { return std::tolower(c); });
            CHECK_EQ(named->Mission, first);
            CHECK(MCReadMatchMap(MCCoopRoom::PacketName(named->Mission, named->Package)).has_value());

            for (size_t seats = MCHostWindow::FewestPlayers; seats <= MCCoopCampaign::MostSeats; seats++)
            {
                std::cout << std::format("  {} ({}) deals {} players {}\n", campaign.Name, package.Id, seats,
                                         DealtText(MCSaves::StartFileOf(slot), seats));
            }

            // Its place in words: an operation without a name by its number.
            const std::string where = room.Coop().Seen().Where;
            CHECK(where.starts_with(campaign.Name + " · "));
            CHECK(!where.contains(" , "));
            const size_t missions = MCSaves::Game().MissionsOf(slot, package.Id);
            size_t made = 0;

            for (int32_t at = 0; static_cast<size_t>(at) < missions; at++)
            {
                const MCSaves::MCSave mission = MCSaves::CampaignMission(slot, package.Id, at);
                const MCTest::Scope missionScope{std::format("mission {} ({})", at, mission.Scenario)};

                // Before the campaign's first: one its author left out, whose file the package hasn't.
                if (!mission.Read || at < static_cast<int32_t>(Session().Campaign.Mission))
                {
                    std::cout << std::format("  {}: mission {} ({}) is never played\n", campaign.Name, at,
                                             mission.Scenario);
                    continue;
                }

                const std::optional<std::string> packet = MCCoopRoom::Write(mission.Scenario);
                CHECK(packet.has_value());
                CHECK((packet.has_value() && MCReadMatchMap(*packet).has_value()));
                const std::optional<MCCoopListings::MCHosted> listed =
                    MCCoopListings::Of(campaign.Expansion ? 1 : 0, at, package.Id);
                CHECK(listed.has_value());
                CHECK((listed.has_value() && listed->Listing.Campaign.size() <= MCServiceCampaignMost));
                made += packet.has_value() ? 1 : 0;
            }

            std::cout << std::format("  {} ({}): starts at {}, \"{}\", {} missions' packets\n", campaign.Name,
                                     package.Id, named->Mission, where, made);
            std::cout << std::format("  {} ({}) has for hire, its first mission won by three:{}\n", campaign.Name,
                                     package.Id, HiredAfterWin(slot, package.Id));
        }
    }
}
