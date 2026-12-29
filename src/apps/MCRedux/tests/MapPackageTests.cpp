#include "stdafx.h"
#include "MCContentFixture.h"
#include "MCFastFileFixture.h"
#include "MCScratchFolder.h"
#include "MCTest.h"
#include "lib/MCFastFileSet.h"
#include "lib/MCFitText.h"
#include "lib/MCJsonText.h"
#include "lib/MCPacketFile.h"
#include "logistics/MCAddedMaps.h"
#include "logistics/MCMapPackage.h"
#include "main/MCFanCampaign.h"
#include "main/MCGameContext.h"
#include "main/MCGamePaths.h"
#include "network/MCGameDataHash.h"
#include "platform/MCFileSystem.h"

// Port-only (Redux HD): a map's package (logistics/MCMapPackage.h) and the Maps folder (logistics/MCAddedMaps.h), on maps
// of a few made-up bytes: a real one is packed, added and listed in MapCommandTests.cpp.

namespace
{
    using namespace MCContentFixture;
    using namespace MCFastFileFixture;
    using MCAddedMaps::MCPlaces;
    using MCMapPackage::AuthorsOf;
    using MCMapPackage::FromBytes;
    using MCMapPackage::IsEarlier;
    using MCMapPackage::IsName;
    using MCMapPackage::IsPackage;
    using MCMapPackage::IsVersion;
    using MCMapPackage::ListName;
    using MCMapPackage::ListOf;
    using MCMapPackage::LongestName;
    using MCMapPackage::MCFacts;
    using MCMapPackage::MCKind;
    using MCMapPackage::MCMapFile;
    using MCMapPackage::MCPackage;
    using MCMapPackage::MCResult;
    using MCMapPackage::MostFiles;
    using MCMapPackage::NewId;
    using MCMapPackage::NextVersion;
    using MCMapPackage::StartOf;
    using MCMapPackage::TextOf;
    using MCMapPackage::Zip;

    constexpr std::string_view Group = "mc_map_package_tests";
    constexpr std::string_view MapFile = "starfall";
    constexpr std::string_view Ground = "data/terrain/starfall.elv";
    /// <summary>A map of the game's own, in its archive.</summary>
    constexpr std::string_view StockMap = "swamp";

    std::vector<uint8_t> BytesOf(std::string_view text)
    {
        return {text.begin(), text.end()};
    }

    /// <summary>The file single-player mission <paramref name="file"/> is a campaign of one mission by.</summary>
    std::string SoloMasterOf(std::string_view file)
    {
        return std::format("data/missions/campaign{}.fit", file);
    }

    std::string BriefingOf(std::string_view mission)
    {
        return std::format("data/missions/{}.txt", mission);
    }

    /// <summary>The files a map called <paramref name="file"/> can't be without, each holding its path and <paramref name="salt"/>.</summary>
    std::vector<MCMapFile> FilesFor(std::string_view file, std::string_view salt = "", MCKind kind = MCKind::Match)
    {
        std::vector<MCMapFile> files;

        for (const std::string_view path : {"data/missions/{}.abl", "data/missions/{}.fit", "data/terrain/{}.bdg",
                                            "data/terrain/{}.dat", "data/terrain/{}.elv", "data/terrain/{}.fit",
                                            "data/terrain/{}.gmm", "data/terrain/{}.obj", "data/terrain/{}.pre"})
        {
            const std::string named = std::vformat(path, std::make_format_args(file));
            files.push_back({.Path = named, .Bytes = BytesOf(named + std::string(salt))});
        }

        const std::string save = std::format("data/savegame/{}.{}", file, kind == MCKind::Match ? "mpk" : "sol");
        files.push_back({.Path = save, .Bytes = BytesOf(save + std::string(salt))});

        if (kind == MCKind::Solo)
        {
            for (const std::string& path : {SoloMasterOf(file), BriefingOf(file)})
            {
                files.push_back({.Path = path, .Bytes = BytesOf(path + std::string(salt))});
            }
        }

        return files;
    }

    MCFacts FactsFor(std::string_view file, std::string_view version = "1", std::string_view id = "")
    {
        return {.Id = id.empty() ? std::string(file) + "-00000001" : std::string(id),
                .Version = std::string(version),
                .Name = "Starfall",
                .Made = "2026-12-25",
                .File = std::string(file),
                .Authors = {"Wren"}};
    }

    std::vector<uint8_t> Packed(const MCFacts& facts, std::vector<MCMapFile> files)
    {
        MCResult<std::vector<uint8_t>> zip = Zip(facts, std::move(files));

        if (!zip.has_value())
        {
            FAIL(zip.error());
        }

        return std::move(*zip);
    }

    /// <summary>A campaign of three missions in two operations, the first without a name.</summary>
    MCFacts CampaignFacts()
    {
        MCFacts facts = FactsFor("frontier");
        facts.Name = "Frontier";
        facts.Kind = MCKind::Campaign;
        facts.Campaign = {
            .Summary = "Three days on the border, with one company.",
            .Operations = {{.Name = "", .Missions = {"patrol", "river"}}, {.Name = "Relief", .Missions = {"convoy"}}}};
        return facts;
    }

    /// <summary>The files campaign <paramref name="facts"/> can't be without: its missions', and the first's start.</summary>
    std::vector<MCMapFile> CampaignFiles(const MCFacts& facts)
    {
        std::vector<MCMapFile> files;

        for (const std::string& mission : MCCampaignMissions(facts.Campaign.Operations))
        {
            std::ranges::copy_if(FilesFor(mission, "", MCKind::Solo), std::back_inserter(files),
                                 [&](const MCMapFile& file)
                                 { return !file.Path.ends_with(".sol") || file.Path == StartOf(facts); });
        }

        return files;
    }

    /// <summary>A package's list and files as a stranger may write them: whatever is in it.</summary>
    struct MCForged
    {
        MCOrderedJson List;
        std::vector<std::pair<std::string, std::string>> Files;

        /// <summary>A right one, to spoil.</summary>
        static MCForged Right() { return Right(FactsFor(MapFile), FilesFor(MapFile)); }

        static MCForged Right(const MCFacts& facts, const std::vector<MCMapFile>& files)
        {
            const MCResult<MCPackage> package = FromBytes(Packed(facts, files));
            REQUIRE(package.has_value());
            MCForged forged{.List = MCOrderedJson::parse(TextOf(package->List))};

            for (const MCMapFile& file : package->Files)
            {
                forged.Files.emplace_back(file.Path, std::string(file.Bytes.begin(), file.Bytes.end()));
            }

            return forged;
        }

        /// <summary>Adds a file, listed rightly.</summary>
        void Add(const std::string& path, const std::string& bytes)
        {
            List["files"].push_back(
                {{"path", path}, {"bytes", bytes.size()}, {"sha256", MCSha256::Hex(MCSha256::Of(bytes))}});
            List["bytes"] = List["bytes"].get<uint64_t>() + bytes.size();
            Files.emplace_back(path, bytes);
        }

        /// <summary>Why it's refused; empty when it isn't.</summary>
        std::string Refused() const
        {
            // The zip's writer won't have a name from the root: another letter is there until it's written.
            constexpr char Stand = '#';
            std::vector<std::pair<std::string, std::string>> entries = {{std::string(ListName), List.dump()}};
            entries.insert(entries.end(), Files.begin(), Files.end());
            std::vector<std::string> fromRoot;

            for (auto& [name, bytes] : entries)
            {
                if (name.starts_with('/'))
                {
                    fromRoot.push_back(name);
                    name[0] = Stand;
                }
            }

            std::string zip = StoredZip(entries);

            for (const std::string& name : fromRoot)
            {
                const std::string stood = Stand + name.substr(1);

                for (size_t at = zip.find(stood); at != std::string::npos; at = zip.find(stood))
                {
                    zip[at] = '/';
                }
            }

            const MCResult<MCPackage> read = FromBytes(BytesOf(zip));
            return read.has_value() ? std::string() : read.error();
        }
    };

    bool Has(std::string_view text, std::string_view part)
    {
        return text.contains(part);
    }

    /// <summary>A game's folder with one map of its own in an archive, a player's folder, and packages on their way there.</summary>
    struct MCGameToAddTo
    {
        explicit MCGameToAddTo(std::string_view name) : Folder(Group, name)
        {
            const std::string elevation = std::format("data\\terrain\\{}.elv", StockMap);
            Write(Places.Game / "MISSION.FST",
                  Text(BuildFastFile({{.Name = elevation, .Data = BytesOf("the game's own")},
                                      {.Name = "data\\missions\\profiles\\PM100100.fit", .Data = BytesOf("a unit")}})));
            Write(Places.Game / "data" / "savegame" / "SWAMP.MPK", "the game's own");
        }

        /// <summary>Writes a package's bytes for a friend to add, and gives its path.</summary>
        std::filesystem::path Sent(const std::string& name, const std::vector<uint8_t>& bytes) const
        {
            const std::filesystem::path path = Folder.Path() / "sent" / name;
            Write(path, Text(bytes));
            return path;
        }

        std::filesystem::path Maps() const { return Places.Game / MCAddedMaps::Folder; }
        std::filesystem::path Unpacked() const { return Places.User / MCAddedMaps::UnpackedFolder; }

        /// <summary>The names in the Maps folder.</summary>
        std::vector<std::string> InMaps() const
        {
            std::vector<std::string> names;

            for (const auto& entry : std::filesystem::directory_iterator(Maps()))
            {
                names.push_back(entry.path().filename().string());
            }

            std::ranges::sort(names);
            return names;
        }

        MCScratchFolder Folder;
        MCPlaces Places{.Game = Folder.Path() / "game", .User = Folder.Path() / "user"};
    };

    /// <summary>What the game reads at a game path once it has started with <paramref name="started"/>'s maps.</summary>
    std::string Played(const MCGameToAddTo& game, const MCAddedMaps::MCStarted& started, std::string_view gamePath)
    {
        MCDiskFileSource files;
        files.SetGameRoot(game.Places.Game);
        files.SetUserRoot(game.Places.User);
        files.SetAddedFiles(started.Files);
        return Read(files.Resolve(gamePath));
    }
}

TEST_CASE("Map package: a map packed is read back as it was, from its file and from its folder")
{
    const MCScratchFolder folder(Group, "read-back");
    MCFacts facts = FactsFor(MapFile, "1.3");
    facts.Name = "Starfall \xE2\x80\x93 Nacht";
    facts.Authors = {"Wren", "Alder", "Briar"};
    facts.Needs = {"WeatherPlay", "ComputerUnits"};
    std::vector<MCMapFile> files = FilesFor(MapFile);
    files.push_back({.Path = "data/terrain/starfall.log.hd", .Bytes = std::vector<uint8_t>(200'000, 7)});
    files.push_back({.Path = "data/missions/isstarfall.txt", .Bytes = {}});
    files.push_back({.Path = "data/missions/warriors/anyname.fit", .Bytes = BytesOf("values")});
    // A script's name may have a dot in it, and what it includes goes with it.
    files.push_back({.Path = "data/missions/warriors/scout.v2.abl", .Bytes = BytesOf("a script")});
    files.push_back({.Path = "data/missions/warriors/scout.abi", .Bytes = BytesOf("its constants")});
    const std::vector<uint8_t> zip = Packed(facts, files);
    CHECK(zip.size() < 20'000);
    CHECK_EQ(Packed(facts, files), zip);

    const std::filesystem::path path = folder.Path() / "Starfall.zip";
    Write(path, Text(zip));
    const MCResult<MCPackage> read = MCMapPackage::Read(path);
    REQUIRE(read.has_value());
    CHECK(read->List.Facts == facts);
    CHECK(!read->List.Old);
    REQUIRE_EQ(read->Files.size(), files.size());

    for (const MCMapFile& file : files)
    {
        const auto same = std::ranges::find(read->Files, file.Path, &MCMapFile::Path);
        REQUIRE(same != read->Files.end());
        CHECK(same->Bytes == file.Bytes);
    }

    CHECK_EQ(AuthorsOf(facts), "Wren, Alder and Briar");

    // Unpacked by hand, with a stray file of the system's in it.
    const std::filesystem::path unpacked = folder.Path() / "unpacked";
    Write(unpacked / ListName, TextOf(read->List));
    Write(unpacked / ".DS_Store", "the system's");

    for (const MCMapFile& file : read->Files)
    {
        Write(unpacked / file.Path, Text(file.Bytes));
    }

    const MCResult<MCPackage> fromFolder = MCMapPackage::Read(unpacked);
    REQUIRE(fromFolder.has_value());
    CHECK(fromFolder->List == read->List);
    CHECK(IsPackage(unpacked));
    CHECK(!IsPackage(path));

    Write(unpacked / Ground, "changed");
    CHECK(Has(MCMapPackage::Read(unpacked).error(), "starfall.elv isn't as its map.json says"));
}

TEST_CASE("Map package: a path that isn't a map's file is refused")
{
    const std::vector<std::pair<std::string, std::string_view>> wrong = {
        {"../starfall.fit", "has a \"..\" part"},
        {"data/terrain/../../starfall.elv", "has a \"..\" part"},
        {"/data/terrain/starfall.tga", "the disk's root"},
        {"c:/data/terrain/starfall.tga", "holds ':'"},
        {"data\\terrain\\starfall.tga", "holds '\\'"},
        {"data/terrain/starfall.tga ", "ending in a dot or space"},
        {"data/terrain/con.fit", "keeps for a device"},
        {"data/terrain//starfall.tga", "an empty part"},
        {"data/terrain/st\xC3\xA4rfall.tga", "outside ASCII"},
        {"data/terrain/star\nfall.tga", "a control character"},
        {"data/terrain/Starfall.tga", "small letters"},
        {"prefs.cfg", "isn't in a folder a map has files in"},
        {"starfall.fst", "isn't in a folder a map has files in"},
        {"data/art/starfall.tga", "isn't in a folder a map has files in"},
        {"data/savegame/save.sav", "isn't a kind of file a map has there"},
        {"data/missions/starfall.exe", "isn't a kind of file a map has there"},
        {"data/missions/starfall.exe.fit", "isn't a kind of file a map has there"},
        {"data/missions/warriors/scout.v2.exe", "isn't a kind of file a map has there"},
        {"data/missions/warriors/.abl", "isn't a kind of file a map has there"},
        {"data/missions/starfall", "isn't a kind of file a map has there"},
        {"data/missions/.fit", "isn't a kind of file a map has there"},
        {"data/missions/gamesys.fit", "isn't a file of the map starfall"},
        {"data/terrain/other.tga", "isn't a file of the map starfall"},
        {"data/savegame/other.mpk", "isn't a file of the map starfall"},
        {"data/savegame/starfall.sol", "isn't a file of the map starfall"}};

    for (const auto& [path, why] : wrong)
    {
        MCForged forged = MCForged::Right();
        forged.Add(path, "a stranger's");
        const std::string refused = forged.Refused();

        if (!Has(refused, why))
        {
            FAIL(std::format("{}: {}", path, refused));
        }

        // Nothing a terminal or a log would take for more than text.
        CHECK(std::ranges::all_of(refused, [](char c) { return c >= ' ' && c <= '~'; }));
    }

    CHECK_EQ(MCForged::Right().Refused(), "");
}

TEST_CASE("Map package: a list that doesn't fit its files is refused")
{
    const auto spoiled = [](const std::function<void(MCForged&)>& spoil)
    {
        MCForged forged = MCForged::Right();
        spoil(forged);
        return forged.Refused();
    };

    CHECK(Has(spoiled([](MCForged& it) { it.Files[0].second += "more"; }), "isn't as its map.json says"));
    CHECK(Has(spoiled([](MCForged& it) { it.Files[0].second[0] ^= 1; }), "isn't as its map.json says"));
    CHECK(Has(spoiled([](MCForged& it) { it.Files.pop_back(); }),
              "It lacks data/terrain/starfall.pre, which its map.json"));
    CHECK(Has(spoiled([](MCForged& it) { it.Files.emplace_back("setup.exe", "MZ"); }),
              "It has setup.exe, which its map.json doesn't list"));
    CHECK(Has(spoiled([](MCForged& it) { it.Files.emplace_back("DATA/terrain/STARFALL.elv", "MZ"); }),
              "two files called"));
    CHECK(Has(spoiled([](MCForged& it) { it.List["files"].push_back(it.List["files"][0]); }), "twice"));
    CHECK(Has(spoiled([](MCForged& it) { it.List["bytes"] = 5; }), "\"bytes\""));
    CHECK(Has(spoiled([](MCForged& it) { it.List["files"][0]["bytes"] = UINT64_MAX; }), "more than a map can"));
    CHECK(Has(spoiled([](MCForged& it) { it.List["files"][0]["bytes"] = -1; }), "\"files\""));
    CHECK(Has(spoiled([](MCForged& it) { it.List["files"][0]["sha256"] = "00"; }), "\"files\""));
    CHECK(Has(spoiled([](MCForged& it) { it.List["files"][0] = 3; }), "\"files\""));
    CHECK(Has(spoiled([](MCForged& it) { it.List["files"] = MCOrderedJson::array(); }), "\"files\""));
    CHECK(Has(spoiled([](MCForged& it) { it.List["format"] = 2; }), "a newer version of the game"));
    CHECK(Has(spoiled([](MCForged& it) { it.List["format"] = "1"; }), "\"format\""));
    CHECK(
        Has(spoiled([](MCForged& it) { it.List["needs"] = {"WeatherPlay", "Submarines"}; }), "needs a newer version"));
    CHECK(Has(spoiled([](MCForged& it) { it.List["version"] = "new"; }), "\"version\""));
    CHECK(Has(spoiled([](MCForged& it) { it.List["id"] = "../x"; }), "\"id\""));
    CHECK(Has(spoiled([](MCForged& it) { it.List["name"] = "Star\x1b[2Jfall"; }), "\"name\""));
    CHECK(Has(spoiled([](MCForged& it) { it.List["name"] = std::string(LongestName + 1, 'x'); }), "\"name\""));
    CHECK(Has(spoiled([](MCForged& it) { it.List["kind"] = "tournament"; }), "\"kind\""));
    CHECK(Has(spoiled([](MCForged& it) { it.List["kind"] = "campaign"; }), "\"slot\""));
    CHECK(Has(spoiled([](MCForged& it) { it.List["file"] = "a/b"; }), "\"file\""));
    CHECK(Has(spoiled([](MCForged& it) { it.List["authors"] = {""}; }), "\"authors\""));
    CHECK(Has(spoiled([](MCForged& it) { it.List["made"] = "yesterday"; }), "\"made\""));
    CHECK(Has(spoiled([](MCForged& it) { it.List = 7; }), "\"format\""));
    // A later game's own member is no matter.
    CHECK_EQ(spoiled([](MCForged& it) { it.List["colour"] = "blue"; }), "");

    // Without its ground, and with more files than any map.
    CHECK(Has(spoiled(
                  [](MCForged& it)
                  {
                      std::erase_if(it.Files, [](const auto& file) { return file.first == Ground; });
                      MCOrderedJson files = MCOrderedJson::array();
                      uint64_t bytes = 0;

                      for (const MCOrderedJson& file : it.List["files"])
                      {
                          if (file["path"].get<std::string>() != Ground)
                          {
                              files.push_back(file);
                              bytes += file["bytes"].get<uint64_t>();
                          }
                      }

                      it.List["files"] = files;
                      it.List["bytes"] = bytes;
                  }),
              "It lacks data/terrain/starfall.elv, which the game needs"));
    CHECK(Has(spoiled(
                  [](MCForged& it)
                  {
                      for (size_t i = 0; i <= MostFiles; i++)
                      {
                          it.Add(std::format("data/missions/warriors/a{}.fit", i), "x");
                      }
                  }),
              "more than a map can"));
}

TEST_CASE("Map package: one that unpacks to more than it says, or is cut short, is refused")
{
    // A hundred million zeros in a hundred thousand bytes, said to be ten.
    constexpr size_t BombBytes = 100'000'000;
    const std::vector<uint8_t> bomb(BombBytes);
    MCForged forged = MCForged::Right();
    forged.Add("data/terrain/starfall.tga", std::string(10, '\0'));
    forged.Files.pop_back();
    mz_zip_archive zip{};
    REQUIRE(mz_zip_writer_init_heap(&zip, 0, 0));
    const std::string list = forged.List.dump();
    REQUIRE(mz_zip_writer_add_mem(&zip, "map.json", list.data(), list.size(), MZ_DEFAULT_LEVEL));

    for (const auto& [name, bytes] : forged.Files)
    {
        REQUIRE(mz_zip_writer_add_mem(&zip, name.c_str(), bytes.data(), bytes.size(), MZ_DEFAULT_LEVEL));
    }

    REQUIRE(mz_zip_writer_add_mem(&zip, "data/terrain/starfall.tga", bomb.data(), bomb.size(), MZ_BEST_SPEED));
    void* data = nullptr;
    size_t size = 0;
    REQUIRE(mz_zip_writer_finalize_heap_archive(&zip, &data, &size));
    const std::unique_ptr<void, decltype(&mz_free)> owned(data, &mz_free);
    mz_zip_writer_end(&zip);
    const auto* const first = static_cast<const uint8_t*>(owned.get());
    CHECK(Has(FromBytes({first, first + size}).error(), "starfall.tga isn't as its map.json says"));

    // Cut anywhere, or with any byte of its directory changed, it's refused or it's the same map: never another one.
    const std::vector<uint8_t> right = Packed(FactsFor(MapFile), FilesFor(MapFile));
    const MCResult<MCPackage> whole = FromBytes(right);
    REQUIRE(whole.has_value());

    for (size_t length = 0; length < right.size(); length++)
    {
        CHECK(!FromBytes({right.begin(), right.begin() + static_cast<ptrdiff_t>(length)}).has_value());
    }

    for (size_t at = 0; at < right.size(); at++)
    {
        std::vector<uint8_t> changed = right;
        changed[at] ^= 0xff;

        if (const MCResult<MCPackage> read = FromBytes(std::move(changed)); read.has_value())
        {
            CHECK(read->List == whole->List);
        }
    }
}

TEST_CASE("Map package: 1998's distribution file is read, whole or not at all")
{
    const auto dpk = [](const std::string& extra, bool packed)
    {
        // The editor called the files by a number made for them.
        constexpr std::string_view Number = "3f2504e0_4f89_11d3_9a0c_0305e82c3301";
        std::vector<FastEntry> inner = {
            {.Name = std::format("data\\missions\\{}.FIT", Number), .Data = BytesOf("[Header]"), .Packed = packed},
            {.Name = std::format("DATA\\TERRAIN\\{}.ELV", Number),
             .Data = std::vector<uint8_t>(5000, 3),
             .Packed = packed}};

        if (!extra.empty())
        {
            inner.push_back({.Name = extra, .Data = BytesOf("extra")});
        }

        return BuildFastFile({{.Name = "data\\savegame\\OLDMAP.MPK", .Data = BytesOf("the room's")},
                              {.Name = "OLDMAP.FST", .Data = BuildFastFile(inner)}});
    };

    for (const bool packed : {false, true})
    {
        const MCResult<MCPackage> read = FromBytes(dpk("", packed));
        REQUIRE(read.has_value());
        CHECK(read->List.Old);
        CHECK_EQ(read->List.Facts.File, "oldmap");
        CHECK(read->List.Facts.Authors.empty());
        REQUIRE_EQ(read->Files.size(), 3u);
        CHECK_EQ(read->Files[2].Path, "data/terrain/3f2504e0_4f89_11d3_9a0c_0305e82c3301.elv");
        CHECK(read->Files[2].Bytes == std::vector<uint8_t>(5000, 3));
        // The copy the game keeps says the same, and only as an old one's.
        CHECK(ListOf(TextOf(read->List), true) == read->List);
        CHECK(!ListOf(TextOf(read->List)).has_value());
    }

    CHECK(Has(FromBytes(dpk("..\\..\\evil.fit", false)).error(), "\"..\" part"));
    CHECK(Has(FromBytes(dpk("C:\\evil.fit", false)).error(), "holds ':'"));
    CHECK(Has(FromBytes(dpk("SYSTEM.CFG", false)).error(), "isn't in a folder a map has files in"));
    CHECK(Has(FromBytes(dpk("data\\art\\a.tga", false)).error(), "isn't in a folder a map has files in"));
    CHECK(Has(FromBytes(dpk("data\\savegame\\other.mpk", false)).error(), "isn't a file of the map oldmap"));
    CHECK(Has(FromBytes(dpk("data\\missions\\x.fst", false)).error(), "isn't a kind of file"));
    CHECK(Has(FromBytes(BuildFastFile({{.Name = "data\\missions\\a.fit", .Data = BytesOf("x")}})).error(),
              "no .mpk or .sol"));
    CHECK(
        Has(FromBytes(BuildFastFile({{.Name = "data\\savegame\\a.sol", .Data = BytesOf("x")}})).error(), "no mission"));

    // The game finds a solo mission's campaign of one by the name of its .sol, whatever the .dpk is called.
    const auto solo = [](std::string_view campaign)
    {
        const std::vector<FastEntry> inner = {
            {.Name = "data\\missions\\3f25.fit", .Data = BytesOf("[Header]")},
            {.Name = std::format("data\\missions\\campaign{}.FIT", campaign), .Data = BytesOf("[Campaign]")}};
        return FromBytes(BuildFastFile({{.Name = "data\\savegame\\Ridge.sol", .Data = BytesOf("a mission")},
                                        {.Name = "Ridge.FST", .Data = BuildFastFile(inner)}}));
    };

    const MCResult<MCPackage> gift = solo("gift");
    REQUIRE(!gift.has_value());
    CHECK_EQ(gift.error(), "It lacks data/missions/campaignridge.fit, which the game needs.");
    CHECK_EQ(solo("Ridge").has_value() ? "" : solo("Ridge").error(), "");
    // Two archives in it of the same bytes, which could go on for as many as it lists; and more files than a map's in all.
    const FastEntry room = {.Name = "data\\savegame\\OLDMAP.MPK", .Data = BytesOf("the room's")};
    const FastEntry archive = {.Name = "OLDMAP.FST", .Data = BuildFastFile({{.Name = "data\\missions\\a.fit"}})};
    std::vector<uint8_t> shared = BuildFastFile({archive, {.Name = "B.FST"}});
    std::ranges::copy_n(shared.begin() + sizeof(int32_t), 3 * sizeof(int32_t),
                        shared.begin() + sizeof(int32_t) + RecordBytes);
    CHECK_EQ(FromBytes(shared).error(), "It's damaged.");
    // A file said to be where the archive's own list is.
    std::vector<uint8_t> inList = dpk("", false);
    std::ranges::fill_n(inList.begin() + sizeof(int32_t), sizeof(int32_t), uint8_t{0});
    CHECK_EQ(FromBytes(inList).error(), "It's damaged.");
    const FastEntry half = {
        .Name = "HALF.FST",
        .Data = BuildFastFile(std::vector<FastEntry>(MCMapPackage::MostFiles / 2, {.Name = "data\\missions\\a.fit"}))};
    CHECK_EQ(FromBytes(BuildFastFile({room, half, half})).error(), "It holds more than a map can.");
    CHECK(!FromBytes({}).has_value());
    CHECK(!FromBytes(BytesOf("anything else at all")).has_value());
    const std::vector<uint8_t> right = dpk("", true);

    for (size_t length = 0; length < right.size(); length += 7)
    {
        CHECK(!FromBytes({right.begin(), right.begin() + static_cast<ptrdiff_t>(length)}).has_value());
    }
}

TEST_CASE("Map package: versions are numbers in order, and a new map's id is its own")
{
    CHECK(IsVersion("1"));
    CHECK(IsVersion("1.10.0"));

    for (const std::string_view wrong : {"", ".", "1.", "1..2", "v1", "1 ", "-1", "1.2.3.4.5", "1234567"})
    {
        CHECK(!IsVersion(wrong));
    }

    CHECK(IsEarlier("1.9", "1.10"));
    CHECK(IsEarlier("1", "1.1"));
    CHECK(!IsEarlier("2", "2"));
    CHECK(!IsEarlier("2", "1.9"));
    CHECK_EQ(NextVersion(""), "1");
    CHECK_EQ(NextVersion("1.9"), "1.10");
    CHECK(NewId("star_1").starts_with("star-1-"));
    CHECK(NewId("star") != NewId("star"));
    CHECK(!IsName("  "));
    CHECK(!IsName("a\tb"));
    CHECK(!IsName("\xff"));
}

TEST_CASE("Added maps: one is added, listed, replaced by its next version, and taken out whole")
{
    const MCGameToAddTo game("add");
    const std::map<std::string, std::string> before = FolderContents(game.Places.Game);
    const std::filesystem::path first = game.Sent("from a friend.mcgmap", Packed(FactsFor(MapFile), FilesFor(MapFile)));
    const auto added = MCAddedMaps::Add(game.Places, first);
    REQUIRE(added.has_value());
    CHECK(!added->WasThere);
    CHECK(!added->Replaced.has_value());
    CHECK_EQ(game.InMaps(), std::vector<std::string>{"starfall.mcgmap"});
    CHECK_EQ(Read(added->At), Read(first));

    // Again, it's there already; by hand under another name too, one of the two is left out.
    CHECK(MCAddedMaps::Add(game.Places, first)->WasThere);
    std::vector<MCAddedMaps::MCMap> maps = MCAddedMaps::In(game.Places);
    REQUIRE_EQ(maps.size(), 1u);
    CHECK_EQ(maps[0].Why, "");
    CHECK_EQ(maps[0].List.Facts.Name, "Starfall");

    const std::filesystem::path second = game.Sent("2.mcgmap", Packed(FactsFor(MapFile, "2"), FilesFor(MapFile, "2")));
    std::filesystem::copy_file(second, game.Maps() / "starfall (1).mcgmap");
    maps = MCAddedMaps::In(game.Places);
    REQUIRE_EQ(maps.size(), 2u);
    CHECK_EQ(std::ranges::count_if(maps, [](const auto& map) { return map.Why.empty(); }), 1);
    const auto out = std::ranges::find(maps, "1", [](const auto& map) { return map.List.Facts.Version; });
    CHECK_EQ(out->Why, "Another package of the same map takes its place: starfall (1).mcgmap.");
    CHECK(Has(MCAddedMaps::Remove(game.Places, "starfall").error(), "more than one package"));
    // A new version that can't be in the game leaves the one before it there.
    std::vector<MCMapFile> clashing = FilesFor(MapFile, "3");
    clashing.push_back({.Path = "data/missions/profiles/pm100100.fit", .Bytes = BytesOf("a stronger unit")});
    Write(game.Maps() / "3.mcgmap", Text(Packed(FactsFor(MapFile, "3"), clashing)));
    maps = MCAddedMaps::In(game.Places);
    const auto whyOf = [&maps](std::string_view version)
    { return std::ranges::find(maps, version, [](const auto& map) { return map.List.Facts.Version; })->Why; };
    CHECK_EQ(whyOf("3"), "The game has its own data/missions/profiles/pm100100.fit already.");
    CHECK_EQ(whyOf("2"), "");
    CHECK(!whyOf("1").empty());
    std::filesystem::remove(game.Maps() / "3.mcgmap");
    REQUIRE(MCAddedMaps::Remove(game.Places, "starfall (1).mcgmap").has_value());

    const auto newer = MCAddedMaps::Add(game.Places, second);
    REQUIRE(newer.has_value());
    CHECK_EQ(newer->Replaced, "1");
    CHECK_EQ(game.InMaps(), std::vector<std::string>{"starfall.mcgmap"});
    CHECK_EQ(Read(newer->At), Read(second));
    CHECK(Has(MCAddedMaps::Add(game.Places, first).error(), "has version 2 of it already"));

    CHECK(Has(MCAddedMaps::Remove(game.Places, "comet").error(), "No map called comet is added"));
    // A folder with one map in it, called as another's package is: which is meant isn't guessed.
    const MCResult<MCPackage> comet = MCMapPackage::FromBytes(Packed(FactsFor("comet"), FilesFor("comet")));
    REQUIRE(comet.has_value());
    Write(game.Maps() / "starfall" / ListName, TextOf(comet->List));

    for (const MCMapFile& file : comet->Files)
    {
        Write(game.Maps() / "starfall" / file.Path, Text(file.Bytes));
    }

    const MCResult<MCAddedMaps::MCMap> either = MCAddedMaps::Remove(game.Places, "starfall");
    REQUIRE(!either.has_value());
    CHECK_EQ(either.error(), "Maps has the map starfall in starfall.mcgmap, and comet in the folder starfall: remove "
                             "comet, or starfall.mcgmap.");
    CHECK_EQ(game.InMaps(), std::vector<std::string>({"starfall", "starfall.mcgmap"}));
    REQUIRE(MCAddedMaps::Remove(game.Places, "comet").has_value());
    CHECK_EQ(game.InMaps(), std::vector<std::string>{"starfall.mcgmap"});
    REQUIRE(MCAddedMaps::Remove(game.Places, "STARFALL").has_value());
    std::filesystem::remove(game.Maps());
    CHECK_EQ(FolderContents(game.Places.Game), before);
}

TEST_CASE("Added maps: none stands in for the game's files, a map copied in by hand or another added map")
{
    const MCGameToAddTo game("clash");
    const auto refused = [&game](const MCFacts& facts, std::vector<MCMapFile> files)
    {
        const std::map<std::string, std::string> before = FolderContents(game.Places.Game);
        const auto added = MCAddedMaps::Add(game.Places, game.Sent("sent.mcgmap", Packed(facts, std::move(files))));
        CHECK_EQ(added.has_value() || FolderContents(game.Places.Game) == before, true);
        return added.has_value() ? std::string() : added.error();
    };

    CHECK_EQ(refused(FactsFor(StockMap), FilesFor(StockMap)), "The game has a map called swamp already.");
    std::vector<MCMapFile> files = FilesFor(MapFile);
    files.push_back({.Path = "data/missions/profiles/pm100100.fit", .Bytes = BytesOf("a stronger unit")});
    CHECK_EQ(refused(FactsFor(MapFile), files), "The game has its own data/missions/profiles/pm100100.fit already.");

    // Copied in by hand: other files, then the same.
    files = FilesFor(MapFile);
    const std::filesystem::path another = game.Places.Game / "data" / "Terrain" / "STARFALL.ELV";
    Write(another, "another map's");
    CHECK_EQ(refused(FactsFor(MapFile), files), "The game's folder has another data/terrain/starfall.elv already.");
    // (Linux's disks would keep both spellings.)
    std::filesystem::remove(another);

    for (const MCMapFile& file : files)
    {
        Write(game.Places.Game / file.Path, Text(file.Bytes));
    }

    const std::filesystem::path sent = game.Sent("sent.mcgmap", Packed(FactsFor(MapFile), files));
    REQUIRE(MCAddedMaps::Add(game.Places, sent).has_value());

    // Another map of the name, and one with the same unit's file, but not the same unit.
    const std::string unit = "data/missions/profiles/x0000001.fit";
    std::vector<MCMapFile> comet = FilesFor("comet");
    comet.push_back({.Path = unit, .Bytes = BytesOf("one")});
    REQUIRE(MCAddedMaps::Add(game.Places, game.Sent("comet.mcgmap", Packed(FactsFor("comet"), comet))).has_value());
    CHECK_EQ(refused(FactsFor("comet", "1", "comet-other"), FilesFor("comet", "other")),
             "Another map called comet is added already: Starfall by Wren.");
    std::vector<MCMapFile> meteor = FilesFor("meteor");
    meteor.push_back({.Path = unit, .Bytes = BytesOf("two")});
    CHECK_EQ(refused(FactsFor("meteor"), meteor), "Starfall by Wren has another data/missions/profiles/x0000001.fit.");
    meteor.back().Bytes = BytesOf("one");
    CHECK_EQ(refused(FactsFor("meteor"), meteor), "");
}

TEST_CASE("Added maps: an add that can't be written leaves nothing")
{
    const MCGameToAddTo game("fails");
    // A file where the folder goes: nothing can be made in it.
    Write(game.Maps(), "not a folder");
    const std::map<std::string, std::string> before = FolderContents(game.Folder.Path());
    const std::filesystem::path sent = game.Sent("sent.mcgmap", Packed(FactsFor(MapFile), FilesFor(MapFile)));
    CHECK(Has(MCAddedMaps::Add(game.Places, sent).error(), "can't be written"));
    std::filesystem::remove_all(sent.parent_path());
    CHECK_EQ(FolderContents(game.Folder.Path()), before);

    // A damaged package, and one whose map can't be unpacked: the game starts without them.
    std::filesystem::remove(game.Maps());
    Write(game.Maps() / "damaged.mcgmap", "PK damaged");
    Write(game.Maps() / "starfall.mcgmap", Text(Packed(FactsFor(MapFile), FilesFor(MapFile))));
    Write(game.Unpacked(), "not a folder");
    const MCAddedMaps::MCStarted started = MCAddedMaps::Start(game.Places);
    CHECK(started.Files.empty());
    REQUIRE_EQ(started.Notes.size(), 2u);
    CHECK(std::ranges::any_of(started.Notes, [](const std::string& note)
                              { return Has(note, "damaged.mcgmap is left out. It isn't a map package."); }));
    CHECK(std::ranges::any_of(started.Notes, [](const std::string& note)
                              { return Has(note, "starfall.mcgmap is left out. It can't be unpacked to"); }));
}

TEST_CASE("Added maps: the game starts with what's in the Maps folder, and without what was taken out")
{
    const MCGameToAddTo game("start");
    // No Maps folder: nothing is made in a folder that isn't Redux HD's own.
    CHECK(MCAddedMaps::Start(game.Places).Files.empty());
    CHECK(!std::filesystem::exists(game.Maps()));
    CHECK(!std::filesystem::exists(game.Unpacked()));
    std::filesystem::create_directories(game.Places.Game / "Redux update");
    CHECK(MCAddedMaps::Start(game.Places).Notes.empty());
    CHECK(std::filesystem::is_directory(game.Maps()));

    Write(game.Maps() / "Starfall.MCGMAP", Text(Packed(FactsFor(MapFile), FilesFor(MapFile))));
    Write(game.Maps() / "read me.txt", "not a package");
    const std::map<std::string, std::string> before = FolderContents(game.Places.Game);
    MCAddedMaps::MCStarted started = MCAddedMaps::Start(game.Places);
    CHECK_EQ(started.Files.size(), FilesFor(MapFile).size());
    CHECK_EQ(Played(game, started, "DATA\\Terrain\\Starfall.elv"), "data/terrain/starfall.elv");
    CHECK_EQ(FolderContents(game.Places.Game), before);

    // Listed with the game's own, but not in a fan campaign, whose data is its own.
    MCDiskFileSource files;
    files.SetGameRoot(game.Places.Game);
    files.SetUserRoot(game.Places.User);
    files.SetAddedFiles(started.Files);
    CHECK_EQ(files.FindFiles("data\\savegame\\*.mpk"), (std::vector<std::string>{"starfall.mpk", "SWAMP.MPK"}));
    CHECK(files.FindFiles("data\\*.mpk").empty());
    files.SetCampaignRoots(game.Folder.Path() / "campaign", {}, {});
    CHECK_EQ(files.FindFiles("data\\savegame\\*.mpk"), std::vector<std::string>{"SWAMP.MPK"});
    CHECK(!files.Exists("data\\terrain\\starfall.elv"));

    // The next start finds it unpacked; a copy that lost a file is made again.
    const std::map<std::string, std::string> unpacked = FolderContents(game.Unpacked());
    started = MCAddedMaps::Start(game.Places);
    CHECK_EQ(FolderContents(game.Unpacked()), unpacked);
    std::filesystem::remove(started.Files.at("data\\terrain\\starfall.elv"));
    started = MCAddedMaps::Start(game.Places);
    CHECK_EQ(FolderContents(game.Unpacked()), unpacked);

    // An older file of another map with its name is left out, as the one that was there stays, and so the list says.
    const std::filesystem::path other = game.Maps() / "another.mcgmap";
    Write(other, Text(Packed(FactsFor(MapFile, "9", "starfall-other"), FilesFor(MapFile, "other"))));
    std::filesystem::last_write_time(other, std::filesystem::file_time_type::clock::now() - std::chrono::hours(48));
    started = MCAddedMaps::Start(game.Places);
    CHECK_EQ(Played(game, started, "data\\terrain\\starfall.elv"), "data/terrain/starfall.elv");
    const auto leftOut = [&game]
    {
        std::vector<std::string> names;

        for (const MCAddedMaps::MCMap& map : MCAddedMaps::In(game.Places))
        {
            if (!map.Why.empty())
            {
                names.push_back(map.FileName());
            }
        }

        return names;
    };

    CHECK_EQ(leftOut(), std::vector<std::string>{"another.mcgmap"});
    std::filesystem::remove(other);

    // A new version in its place, then the map maker's own work on it, which plays.
    Write(game.Maps() / "Starfall.MCGMAP", Text(Packed(FactsFor(MapFile, "2"), FilesFor(MapFile, " two"))));
    started = MCAddedMaps::Start(game.Places);
    CHECK_EQ(Played(game, started, "data\\terrain\\starfall.elv"), "data/terrain/starfall.elv two");
    CHECK_EQ(std::ranges::distance(std::filesystem::directory_iterator(game.Unpacked())), 1);
    Write(game.Places.Game / "data" / "terrain" / "starfall.elv", "at work on it");
    started = MCAddedMaps::Start(game.Places);
    CHECK(started.Files.empty());
    CHECK_EQ(Played(game, started, "data\\terrain\\starfall.elv"), "at work on it");
    std::filesystem::remove(game.Places.Game / "data" / "terrain" / "starfall.elv");

    // Another copy of the game with the same player has maps of its own, and neither clears the other's.
    MCPlaces another = game.Places;
    another.Game = game.Folder.Path() / "another";
    Write(another.Game / "Maps" / "comet.mcgmap", Text(Packed(FactsFor("comet"), FilesFor("comet"))));
    const MCAddedMaps::MCStarted others = MCAddedMaps::Start(another);
    CHECK_EQ(others.Files.size(), FilesFor("comet").size());
    CHECK_EQ(MCAddedMaps::Start(game.Places).Files.size(), FilesFor(MapFile).size());
    CHECK(std::filesystem::exists(others.Files.at("data\\terrain\\comet.elv")));
    // Until that copy is gone with its maps.
    std::filesystem::remove_all(another.Game);

    // Taken out, it's gone, once no other copy of the game plays it; a folder of the player's beside the copies is left
    // alone, and one another copy is still unpacking.
    started = MCAddedMaps::Start(game.Places);
    CHECK_EQ(started.Files.size(), FilesFor(MapFile).size());
    Write(game.Unpacked() / "mine" / "notes.txt", "a player's");
    Write(game.Unpacked() / "comet-1.0000beef.new" / "data" / "terrain" / "comet.elv", "half");
    std::filesystem::remove(game.Maps() / "Starfall.MCGMAP");
    CHECK(MCAddedMaps::Start(game.Places, false).Files.empty());
    CHECK(std::filesystem::exists(started.Files.at("data\\terrain\\starfall.elv")));
    CHECK(std::filesystem::exists(game.Unpacked() / "comet-1.0000beef.new"));
    CHECK(MCAddedMaps::Start(game.Places).Files.empty());
    CHECK_EQ(FolderContents(game.Unpacked()),
             (std::map<std::string, std::string>{{"mine/", ""}, {"mine/notes.txt", "a player's"}}));
}

namespace
{
    /// <summary>The game's folders that a match's data is looked for in, as system.cfg gives them.</summary>
    class MCMatchPaths
    {
    public:
        MCMatchPaths()
        {
            for (auto& [path, was] : _Paths)
            {
                std::swap(path.get(), was);
            }
        }

        ~MCMatchPaths()
        {
            for (auto& [path, was] : _Paths)
            {
                std::swap(path.get(), was);
            }
        }

        MCMatchPaths(const MCMatchPaths&) = delete;
        MCMatchPaths& operator=(const MCMatchPaths&) = delete;

    private:
        std::array<std::pair<std::reference_wrapper<std::string>, std::string>, 5> _Paths = {{
            {MissionPath, "data\\missions\\"},
            {WarriorPath, "data\\missions\\warriors\\"},
            {ProfilePath, "data\\missions\\profiles\\"},
            {TerrainPath, "data\\terrain\\"},
            {SavePath, "data\\savegame\\"},
        }};
    };
}

TEST_CASE("Added maps: a match on one compares the same for its map maker, and others don't change")
{
    const MCMatchPaths paths;
    const MCGameToAddTo game("match");
    // A scenario with units and pilots of its own, and the room's file that names it.
    std::vector<MCMapFile> files = FilesFor(MapFile);
    std::ranges::find(files, "data/missions/starfall.fit", &MCMapFile::Path)->Bytes =
        BytesOf("FITini\n[Script]\nst ScenarioScript = \"starfall\"\n[Warriors]\nul NumWarriors = 1\n"
                "st BrainParameterFile = \"starfallParams\"\n[Warrior1]\nst Profile = \"hers\"\nst Brain = \"hers\"\n"
                "[TerrainSystem]\nst TerrainFileName = \"starfall\"\nFITend\n");

    for (const std::string_view path : {"starfallparams.fit", "hers.fit", "hers.abl"})
    {
        files.push_back({.Path = std::format("data/missions/warriors/{}", path), .Bytes = BytesOf(path)});
    }

    const std::filesystem::path room = game.Folder.Path() / "room";
    const std::string settings = "FITini\n[Multiplayer]\nst MissionName=\"starfall\"\nFITend\n";
    const auto look = [&](const MCAddedFiles& added, const std::function<uint32_t()>& hash)
    {
        MCTestContextScope scope;
        scope.Context().SetFiles(std::make_unique<MCDiskFileSource>());
        scope.Context().SetFastFiles(std::make_unique<MCFastFileSet>());
        MCFileSystem::SetGameRoot(game.Places.Game);
        MCFileSystem::SetUserRoot(game.Places.User);
        MCFileSystem::SetAddedFiles(added);
        return hash();
    };

    const auto ofMap = [] { return MCMissionDataHash("data\\savegame\\starfall.mpk"); };
    const auto ofStock = [] { return MCMissionDataHash("data\\savegame\\swamp.mpk"); };
    look({},
         [&]
         {
             MCFileSystem::SetUserRoot(room);
             MCPacketFile packets;
             REQUIRE_EQ(packets.Create("room.mpk"), 0);
             packets.Reserve(1);
             packets.WritePacket(0, std::span(reinterpret_cast<const uint8_t*>(settings.data()), settings.size()),
                                 MCPacketStorage::Raw);
             return 0U;
         });
    std::ranges::find(files, "data/savegame/starfall.mpk", &MCMapFile::Path)->Bytes = BytesOf(Read(room / "room.mpk"));

    const uint32_t stockAlone = look({}, ofStock);
    Write(game.Maps() / "starfall.mcgmap", Text(Packed(FactsFor(MapFile), files)));
    const MCAddedMaps::MCStarted started = MCAddedMaps::Start(game.Places);
    REQUIRE_EQ(started.Files.size(), files.size());
    CHECK_EQ(look(started.Files, ofStock), stockAlone);
    const uint32_t added = look(started.Files, ofMap);
    CHECK(added != look({}, ofMap));
    CHECK(added != stockAlone);

    // In a fan campaign with a file of the same path, that file is the campaign's.
    CHECK(look(started.Files,
               [] { return MCFileSystem::IsAddedFile("data\\missions\\warriors\\hers.fit") ? 1U : 0U; }) == 1U);
    CHECK(look(started.Files,
               [&room]
               {
                   MCFileSystem::SetCampaignRoots(room, {}, {});
                   return MCFileSystem::IsAddedFile("data\\missions\\warriors\\hers.fit") ? 1U : 0U;
               }) == 0U);

    // Another version of its script is another map.
    MCAddedFiles changed = started.Files;
    Write(room / "changed.abl", "another script");
    changed["data\\missions\\starfall.abl"] = room / "changed.abl";
    CHECK(look(changed, ofMap) != added);

    // The map maker's, loose, in the letters the editor writes; but for its pilots, which count in every match where the
    // game's data isn't a release's own copy.
    const MCGameToAddTo maker("match-maker");
    MCAddedFiles pilots;

    for (const auto& [path, file] : started.Files)
    {
        if (path.contains("\\warriors\\"))
        {
            pilots.emplace(path, file);
            continue;
        }

        const size_t name = path.rfind('\\') + 1;
        std::string capitals = path.substr(name);
        std::ranges::transform(capitals, capitals.begin(), [](unsigned char c) { return std::toupper(c); });
        std::string folder = path.substr(0, name);
        std::ranges::replace(folder, '\\', '/');
        Write(maker.Places.Game / (folder + capitals), Read(file));
    }

    const auto makers = [&]
    {
        MCFileSystem::SetGameRoot(maker.Places.Game);
        return ofMap();
    };

    CHECK_EQ(look(pilots, makers), added);

    // The map maker's pilots loose too, in the game's folder or their own, with the package beside them: every match
    // compares as for a player who has the package alone, whichever of the two hosts.
    for (const bool isPlayers : {false, true})
    {
        const MCGameToAddTo both(isPlayers ? "match-both-saves" : "match-both-game");

        for (const auto& [path, file] : started.Files)
        {
            std::string copy = path;
            std::ranges::replace(copy, '\\', '/');
            Write((isPlayers ? both.Places.User : both.Places.Game) / copy, Read(file));
        }

        const auto makersOwn = [&both](const std::function<uint32_t()>& hash)
        {
            MCFileSystem::SetGameRoot(both.Places.Game);
            MCFileSystem::SetUserRoot(both.Places.User);
            return hash();
        };

        CHECK(look({}, [&] { return makersOwn(ofStock); }) != stockAlone);
        Write(both.Maps() / "starfall.mcgmap", Text(Packed(FactsFor(MapFile), files)));
        const MCAddedMaps::MCStarted makers = MCAddedMaps::Start(both.Places);
        REQUIRE_EQ(makers.Maps.size(), 1u);
        CHECK_EQ(makers.Maps[0].Why, "");
        CHECK_EQ(look(makers.Files, [&] { return makersOwn(ofStock); }), stockAlone);
        CHECK_EQ(look(makers.Files, [&] { return makersOwn(ofMap); }), added);
    }
}

TEST_CASE("Map package: a single-player mission has its campaign of one and its briefing, and no other mission's")
{
    MCFacts facts = FactsFor("ridge");
    facts.Kind = MCKind::Solo;

    for (const std::string& needed : {SoloMasterOf("ridge"), BriefingOf("ridge")})
    {
        std::vector<MCMapFile> files = FilesFor("ridge", "", MCKind::Solo);
        std::erase_if(files, [&needed](const MCMapFile& file) { return file.Path == needed; });
        const MCResult<std::vector<uint8_t>> without = Zip(facts, files);
        REQUIRE(!without.has_value());
        CHECK_EQ(without.error(), std::format("It lacks {}, which the game needs.", needed));
    }

    // Two missions whose names differ by the letter a match's second briefing starts with.
    const MCGameToAddTo maker("briefings");
    const MCGameToAddTo game("briefings-friend");

    for (const std::string_view name : {"ridge", "cridge"})
    {
        for (const MCMapFile& file : FilesFor(name, "", MCKind::Solo))
        {
            Write(maker.Places.Game / file.Path, Text(file.Bytes));
        }
    }

    for (const std::string_view name : {"ridge", "cridge"})
    {
        MCResult<std::vector<MCMapFile>> own = MCAddedMaps::MCMapsThere(maker.Places).FilesOf(name, MCKind::Solo, {});
        REQUIRE(own.has_value());
        CHECK(std::ranges::contains(*own, BriefingOf(name), &MCMapFile::Path));
        facts = FactsFor(name);
        facts.Kind = MCKind::Solo;
        Write(game.Maps() / std::format("{}.mcgmap", name), Text(Packed(facts, std::move(*own))));
    }

    for (const MCAddedMaps::MCMap& map : MCAddedMaps::In(game.Places))
    {
        CHECK_EQ(map.Why, "");
    }
}

TEST_CASE("Map package: what a map's own scripts include goes with it, but for the game's own")
{
    const MCGameToAddTo maker("includes");
    Write(maker.Places.Game / "MISC.FST",
          Text(BuildFastFile({{.Name = "data\\missions\\warriors\\OConst.abi", .Data = BytesOf("the game's own")}})));

    for (const MCMapFile& file : FilesFor(MapFile))
    {
        Write(maker.Places.Game / file.Path, Text(file.Bytes));
    }

    const std::filesystem::path missions = maker.Places.Game / "data" / "missions";
    Write(missions / "starfall.fit", "FITini\n[Warrior1]\nst Brain = \"lookout\"\nFITend\n");
    Write(
        missions / "warriors" / "Lookout.abl",
        "module Lookout : integer;\n#include_ \"OConst.abi\"\n// #include_ \"gone.abi\"\n#include_ \"WatchCfg.abl\"\n");
    Write(missions / "warriors" / "WatchCfg.abl", "#include \"data\\missions\\warriors\\deeper.abi\"\n");
    Write(missions / "warriors" / "deeper.abi", "#include_ \"watchcfg.abl\"\n");
    Write(missions / "warriors" / "another.abi", "no script of this map's has it");
    const auto packed = [&maker] { return MCAddedMaps::MCMapsThere(maker.Places).FilesOf(MapFile, MCKind::Match, {}); };
    const MCResult<std::vector<MCMapFile>> files = packed();
    REQUIRE(files.has_value());
    std::vector<std::string> ofUnits;

    for (const MCMapFile& file : *files)
    {
        if (file.Path.contains("/warriors/"))
        {
            ofUnits.push_back(file.Path);
        }
    }

    std::ranges::sort(ofUnits);
    CHECK_EQ(ofUnits,
             (std::vector<std::string>{"data/missions/warriors/deeper.abi", "data/missions/warriors/lookout.abl",
                                       "data/missions/warriors/watchcfg.abl"}));
    CHECK(Zip(FactsFor(MapFile), *files).has_value());

    // One that is nowhere stops the game there too, and one where a map can't have it can't go along.
    Write(missions / "warriors" / "deeper.abi", "#include_ \"gone.abi\"\n");
    CHECK_EQ(packed().error(),
             "data/missions/warriors/deeper.abi includes data/missions/warriors/gone.abi, which isn't "
             "there.");
    Write(missions / "warriors" / "deeper.abi", "");
    Write(missions / "starfall.abl", "module Starfall : integer;\n#include_ \"Starfall_OWN.abi\"\n");
    Write(missions / "shared.abi", "");
    Write(missions / "starfall_own.abi", "#include_ \"shared.abi\"\n");
    CHECK_EQ(packed().error(), "data/missions/starfall_own.abi includes data/missions/shared.abi, which can't go in a "
                               "package: a map's scripts may include files in data/missions/warriors/.");

    // One that a unit's script and the mission's both include has the includes of its own from each one's folder.
    Write(missions / "warriors" / "Lookout.abl", "#include_ \"deeper.abi\"\n");
    Write(missions / "warriors" / "deeper.abi", "#include_ \"local.abi\"\n");
    Write(missions / "warriors" / "local.abi", "");
    Write(missions / "starfall_own.abi", "#include \"data\\missions\\warriors\\deeper.abi\"\n");
    CHECK_EQ(packed().error(),
             "data/missions/warriors/deeper.abi includes data/missions/local.abi, which isn't there.");
}

/// <summary>
/// A unit whose script isn't there stops the game as the mission loads. Any archive in the game's folder counted as the
/// game's, so one from somebody's old map was left out of the package, and whoever got it hadn't the script.
/// </summary>
TEST_CASE("Map package: a unit's script that not every player has goes with the map, or stops it")
{
    const MCGameToAddTo maker("unit-scripts");
    const std::filesystem::path missions = maker.Places.Game / "data" / "missions";
    const auto archive = [&maker](std::string_view name, std::string_view script)
    {
        Write(maker.Places.Game / name,
              Text(BuildFastFile({{.Name = "data\\missions\\warriors\\" + std::string(script), .Data = BytesOf("")}})));
    };

    for (const MCMapFile& file : FilesFor(MapFile))
    {
        Write(maker.Places.Game / file.Path, Text(file.Bytes));
    }

    archive("Misc.FST", "Guard.abl");
    archive("Starbase.FST", "Gate.abl");
    archive("Old.FST", "Lookout.abl");
    archive("Older.FST", "Rules.abi");

    // The names of the units' files packed with a map whose second unit runs a script, or why it can't be packed.
    std::string orders;
    const auto packed = [&](std::string_view script)
    {
        Write(missions / "starfall.fit",
              std::format("FITini\n[Warriors]\nul NumWarriors = 2\n{}[Warrior1]\nst Brain = \"GUARD\"\n[Warrior2]\n"
                          "st Brain = \"{}\"\n[Warrior3]\nst Brain = \"past its number\"\nFITend\n",
                          orders, script));
        const MCResult<std::vector<MCMapFile>> files =
            MCAddedMaps::MCMapsThere(maker.Places).FilesOf(MapFile, MCKind::Match, {});

        if (!files.has_value())
        {
            return files.error();
        }

        std::string scripts;

        for (const MCMapFile& file : *files)
        {
            const size_t name = file.Path.rfind('/') + 1;
            scripts += file.Path.contains("/warriors/") ? file.Path.substr(name) + " " : "";
        }

        return scripts;
    };

    const auto lacks = [](std::string_view script)
    {
        return std::format(
            "A unit runs the script \"{}\", which isn't in Data\\Missions\\Warriors. If another map brought "
            "it, copy it there first.",
            script);
    };

    CHECK_EQ(packed("Guard"), "");

    // A release's own map has archives too, which its record lists: every player has them.
    CHECK_EQ(packed("Gate"), lacks("Gate"));
    Write(maker.Places.Game / "Redux update" / "installed.json",
          R"({"files": [{"path": "STARBASE.FST", "set": "game"}, {"path": 7}, "none"]})");
    CHECK_EQ(packed("Gate"), "");

    CHECK_EQ(packed("Lookout"), lacks("Lookout"));
    Write(missions / "warriors" / "Lookout.abl", "module Lookout : integer;\n");
    CHECK_EQ(packed("Lookout"), "lookout.abl ");

    // What it includes is as much another map's.
    Write(missions / "warriors" / "Lookout.abl", "module Lookout : integer;\n#include_ \"Rules.abi\"\n");
    CHECK_EQ(packed("Lookout"),
             "data/missions/warriors/lookout.abl includes data/missions/warriors/rules.abi, which isn't there.");
    Write(missions / "warriors" / "Rules.abi", "");
    CHECK_EQ(packed("Lookout"), "lookout.abl rules.abi ");

    // The script a save writes of its units' orders.
    CHECK_EQ(packed("StarfallOrders"), "Its save's StarfallOrders.abl is missing. Save it again.");
    Write(missions / "warriors" / "StarfallOrders.abl", "module StarfallOrders : integer;\n");
    CHECK_EQ(packed("StarfallOrders"), "starfallorders.abl ");

    // And the file of their orders: a solo mission doesn't start without it, and a match's units have none.
    orders = "st BrainParameterFile = \"StarfallParams\"\n";
    CHECK_EQ(packed("Guard"), "Its save's StarfallParams.fit is missing. Save it again.");
    Write(missions / "warriors" / "StarfallParams.fit", "FITini\nFITend\n");
    CHECK_EQ(packed("Guard"), "starfallparams.fit ");

    // For a .dpk, one that two units have in other letters goes once: a map with a file twice doesn't open.
    const MCResult<std::vector<MCMapFile>> scripts =
        MCAddedMaps::MCMapsThere(maker.Places).ScriptsOf({"Lookout", "lookout"}, "");
    REQUIRE(scripts.has_value());
    CHECK_EQ(scripts->size(), 2U);
    CHECK_EQ(std::ranges::count(*scripts, "data/missions/warriors/lookout.abl", &MCMapFile::Path), 1);
}

TEST_CASE("Added maps: a new version keeps the place its map had before another map of its name")
{
    const MCGameToAddTo game("keeps-place");
    REQUIRE(
        MCAddedMaps::Add(game.Places, game.Sent("1.mcgmap", Packed(FactsFor(MapFile), FilesFor(MapFile)))).has_value());
    CHECK_EQ(MCAddedMaps::Start(game.Places).Files.size(), FilesFor(MapFile).size());
    const std::filesystem::path other = game.Maps() / "another.mcgmap";
    Write(other, Text(Packed(FactsFor(MapFile, "9", "starfall-other"), FilesFor(MapFile, " other"))));
    std::filesystem::last_write_time(other, std::filesystem::file_time_type::clock::now() - std::chrono::hours(48));
    const auto second = game.Sent("2.mcgmap", Packed(FactsFor(MapFile, "2"), FilesFor(MapFile, " two")));
    REQUIRE(MCAddedMaps::Add(game.Places, second).has_value());
    const MCAddedMaps::MCStarted started = MCAddedMaps::Start(game.Places);
    CHECK_EQ(Played(game, started, "data\\terrain\\starfall.elv"), "data/terrain/starfall.elv two");
}

TEST_CASE("Added maps: an older version left beside the new one isn't read again at each start")
{
    const MCGameToAddTo game("superseded");
    const std::filesystem::path older = game.Maps() / "1.mcgmap";
    Write(older, Text(Packed(FactsFor(MapFile), FilesFor(MapFile))));
    CHECK_EQ(MCAddedMaps::Start(game.Places).Files.size(), FilesFor(MapFile).size());
    Write(game.Maps() / "2.mcgmap", Text(Packed(FactsFor(MapFile, "2"), FilesFor(MapFile, " two"))));
    CHECK_EQ(Played(game, MCAddedMaps::Start(game.Places), "data\\terrain\\starfall.elv"),
             "data/terrain/starfall.elv two");

    // Its size and time as they were, only reading it would tell that it's spoiled.
    const std::filesystem::file_time_type written = std::filesystem::last_write_time(older);
    Write(older, std::string(std::filesystem::file_size(older), ' '));
    std::filesystem::last_write_time(older, written);
    CHECK(std::ranges::contains(MCAddedMaps::Start(game.Places).Notes,
                                "1.mcgmap is left out. Another package of the same map takes its place: 2.mcgmap."));

    // With it gone, so is its copy.
    std::filesystem::remove(older);
    MCAddedMaps::Start(game.Places);
    CHECK_EQ(std::ranges::distance(std::filesystem::directory_iterator(game.Unpacked())), 1);
}

TEST_CASE("Added maps: a file in the player's own folder, which plays first, is looked at as the game folder's are")
{
    const MCGameToAddTo game("players-own");
    const std::filesystem::path sent = game.Sent("sent.mcgmap", Packed(FactsFor(MapFile), FilesFor(MapFile)));
    const std::filesystem::path own = game.Places.User / "data" / "Terrain" / "Starfall.elv";
    Write(own, "the player's own");
    CHECK_EQ(MCAddedMaps::Add(game.Places, sent).error(),
             "The saves folder has another data/terrain/starfall.elv already.");
    Write(game.Maps() / "starfall.mcgmap", Read(sent));
    CHECK(MCAddedMaps::Start(game.Places).Files.empty());

    // The same file there is no matter.
    Write(own, std::string(Ground));
    CHECK_EQ(MCAddedMaps::Start(game.Places).Files.size(), FilesFor(MapFile).size());
}

#ifndef _WIN32
// A folder Windows doesn't let be written to is still written in, and a link there needs a right of its own.
TEST_CASE("Added maps: a version that can't be unpacked leaves the one before it in the game")
{
    const MCGameToAddTo game("no-room");
    Write(game.Maps() / "1.mcgmap", Text(Packed(FactsFor(MapFile), FilesFor(MapFile))));
    const MCAddedMaps::MCStarted first = MCAddedMaps::Start(game.Places);
    REQUIRE_EQ(first.Files.size(), FilesFor(MapFile).size());
    Write(game.Maps() / "2.mcgmap", Text(Packed(FactsFor(MapFile, "2"), FilesFor(MapFile, " two"))));
    std::filesystem::permissions(game.Unpacked(),
                                 std::filesystem::perms::owner_read | std::filesystem::perms::owner_exec);
    const MCAddedMaps::MCStarted started = MCAddedMaps::Start(game.Places);
    std::filesystem::permissions(game.Unpacked(), std::filesystem::perms::owner_all);
    CHECK_EQ(Played(game, started, "data\\terrain\\starfall.elv"), "data/terrain/starfall.elv");
    CHECK(std::ranges::any_of(started.Notes, [](const std::string& note)
                              { return Has(note, "2.mcgmap is left out. It can't be unpacked to"); }));
    CHECK(std::ranges::any_of(started.Notes,
                              [](const std::string& note) { return Has(note, "1.mcgmap is in the game"); }));
    // With room again, the new one.
    CHECK_EQ(Played(game, MCAddedMaps::Start(game.Places), "data\\terrain\\starfall.elv"),
             "data/terrain/starfall.elv two");
}

TEST_CASE("Added maps: a package's folder linked from elsewhere is taken out by its link alone")
{
    const MCGameToAddTo game("linked");
    const MCResult<MCPackage> package = FromBytes(Packed(FactsFor(MapFile), FilesFor(MapFile)));
    REQUIRE(package.has_value());
    const std::filesystem::path elsewhere = game.Folder.Path() / "elsewhere";
    Write(elsewhere / ListName, TextOf(package->List));

    for (const MCMapFile& file : package->Files)
    {
        Write(elsewhere / file.Path, Text(file.Bytes));
    }

    const std::map<std::string, std::string> before = FolderContents(elsewhere);
    std::filesystem::create_directories(game.Maps());
    std::filesystem::create_directory_symlink(elsewhere, game.Maps() / "linked");
    CHECK_EQ(MCAddedMaps::Start(game.Places).Files.size(), FilesFor(MapFile).size());
    REQUIRE(MCAddedMaps::Remove(game.Places, "starfall").has_value());
    CHECK(game.InMaps().empty());
    CHECK_EQ(FolderContents(elsewhere), before);
}
#endif

TEST_CASE("Added maps: an unpacked folder and a .dpk are added too")
{
    const MCGameToAddTo game("others");
    const MCResult<MCPackage> package = FromBytes(Packed(FactsFor(MapFile), FilesFor(MapFile)));
    REQUIRE(package.has_value());
    const std::filesystem::path folder = game.Maps() / "Starfall unpacked";
    Write(folder / ListName, TextOf(package->List));

    for (const MCMapFile& file : package->Files)
    {
        Write(folder / file.Path, Text(file.Bytes));
    }

    Write(folder / "my notes.txt", "a player's");
    Write(game.Maps() / "old.dpk",
          Text(BuildFastFile(
              {{.Name = "data\\savegame\\OLD.SOL", .Data = BytesOf("a mission")},
               {.Name = "OLD.FST",
                .Data = BuildFastFile({{.Name = "data\\missions\\3f25.fit", .Data = BytesOf("[]")},
                                       {.Name = "data\\missions\\campaignold.fit", .Data = BytesOf("[]")}})}})));
    MCAddedMaps::MCStarted started = MCAddedMaps::Start(game.Places);
    CHECK_EQ(Played(game, started, "data\\savegame\\old.sol"), "a mission");
    CHECK_EQ(Played(game, started, "data\\terrain\\starfall.elv"), "data/terrain/starfall.elv");
    // And both again from their copies.
    CHECK(MCAddedMaps::Start(game.Places).Files == started.Files);

    // One's list is all that's taken out of the folder with it.
    REQUIRE(MCAddedMaps::Remove(game.Places, "starfall").has_value());
    CHECK_EQ(FolderContents(folder), (std::map<std::string, std::string>{{"my notes.txt", "a player's"}}));
    REQUIRE(MCAddedMaps::Remove(game.Places, "old").has_value());
    CHECK_EQ(game.InMaps(), std::vector<std::string>{"Starfall unpacked"});
}

TEST_CASE("Map package: a name the game writes a launch's files by is refused")
{
    // A mission called so would be played in place of every mission, and a unit so in place of the player's.
    const auto refused = [](const MCFacts& facts, std::vector<MCMapFile> files)
    {
        const MCResult<std::vector<uint8_t>> zip = Zip(facts, std::move(files));
        return zip.has_value() ? std::string() : zip.error();
    };

    CHECK_EQ(refused(FactsFor("bridge"), FilesFor("bridge")),
             "data/missions/bridge.abl has a name the game keeps for itself.");
    MCForged forged = MCForged::Right();
    forged.Add("data/missions/profiles/mech0000.fit", "x");
    CHECK_EQ(forged.Refused(), "data/missions/profiles/mech0000.fit has a name the game keeps for itself.");

    for (const std::string_view path :
         {"data/missions/profiles/mech0000.fit", "data/missions/profiles/part12.fit",
          "data/missions/warriors/warr0011.fit", "data/missions/warriors/bridgeparams.fit"})
    {
        std::vector<MCMapFile> files = FilesFor(MapFile);
        files.push_back({.Path = std::string(path), .Bytes = BytesOf("a weaker unit")});
        CHECK_EQ(refused(FactsFor(MapFile), files), std::format("{} has a name the game keeps for itself.", path));
    }

    std::vector<MCMapFile> files = FilesFor(MapFile);
    files.push_back({.Path = "data/missions/profiles/mechanic.fit", .Bytes = BytesOf("a unit")});
    files.push_back({.Path = "data/missions/warriors/bridge.fit", .Bytes = BytesOf("a pilot")});
    CHECK_EQ(refused(FactsFor(MapFile), files), "");
}

TEST_CASE("Campaign package: a campaign packed is read back as it was, and a map's list says nothing of one")
{
    const MCFacts facts = CampaignFacts();
    const MCResult<MCPackage> read = FromBytes(Packed(facts, CampaignFiles(facts)));
    REQUIRE(read.has_value());
    CHECK(read->List.Facts == facts);
    CHECK_EQ(StartOf(read->List.Facts), "data/savegame/patrol.sol");
    // The list a game reads is the one the editor wrote.
    const MCResult<MCMapPackage::MCList> list = ListOf(TextOf(read->List));
    REQUIRE(list.has_value());
    CHECK(list->Facts == facts);

    const MCResult<MCPackage> map = FromBytes(Packed(FactsFor(MapFile), FilesFor(MapFile)));
    REQUIRE(map.has_value());
    const MCOrderedJson json = MCOrderedJson::parse(TextOf(map->List));
    CHECK(!json.contains("operations"));
    CHECK(!json.contains("slot"));
    CHECK(!json.contains("summary"));

    // Its id names the folder of its saves, so it's short and never one of the game's own campaigns'.
    const std::string id = NewId("a_campaign_with_quite_a_long_name", MCKind::Campaign);
    CHECK(MCFanCampaign::IsId(id));
    CHECK_EQ(id.size(), 32);

    // It starts with a letter or a digit, whatever its file's name does.
    CHECK(NewId("_-test", MCKind::Campaign).starts_with("test-"));
    CHECK(MCMapPackage::IsIdOf(NewId("_", MCKind::Campaign), MCKind::Campaign));
}

TEST_CASE("Campaign package: one that isn't right is refused")
{
    const auto spoiled = [](const std::function<void(MCForged&)>& spoil)
    {
        const MCFacts facts = CampaignFacts();
        MCForged forged = MCForged::Right(facts, CampaignFiles(facts));
        spoil(forged);
        return forged.Refused();
    };

    const auto listed = [&spoiled](std::string_view key, const MCOrderedJson& value)
    { return spoiled([&](MCForged& it) { it.List[std::string(key)] = value; }); };

    CHECK_EQ(spoiled([](MCForged&) {}), "");

    // Files outside, and those the game makes of the list itself.
    CHECK(Has(spoiled([](MCForged& it) { it.Add("../patrol.fit", "x"); }), "\"..\""));
    CHECK(Has(spoiled([](MCForged& it) { it.Add("/data/missions/patrol.txt", "x"); }), "/data/missions/patrol.txt"));
    CHECK(Has(spoiled([](MCForged& it) { it.Add("setup.exe", "MZ"); }), "setup.exe"));

    for (const std::string_view path :
         {"campaign.json", "data/missions/mechcmdr1.fit", "data/missions/xpur.fit", "data/savegame/start0.pkk",
          "data/savegame/river.sol", "data/missions/stranger.fit", "data/art/logo.tga"})
    {
        CHECK(Has(spoiled([&path](MCForged& it) { it.Add(std::string(path), "x"); }), path));
    }

    // A mission it hasn't the files of, and one it doesn't play.
    CHECK(Has(spoiled([](MCForged& it) { it.List["operations"][1]["missions"].push_back("relief"); }),
              "relief.fit, which the game needs"));
    CHECK(Has(spoiled([](MCForged& it) { it.List["operations"].erase(1); }),
              "data/missions/campaignconvoy.fit isn't a file of the campaign frontier's missions"));

    // Its list's own members.
    CHECK(Has(listed("id", "exodus"), "\"id\""));
    CHECK(Has(listed("id", "darkest-hours"), "\"id\""));
    CHECK(Has(listed("id", "a-very-long-campaign-id-00000001f"), "\"id\""));
    CHECK(Has(listed("id", "-00000001"), "\"id\""));
    CHECK(Has(listed("slot", "third"), "\"slot\""));
    CHECK(Has(listed("summary", "Two\nlines"), "\"summary\""));
    CHECK(Has(listed("summary", std::string(MCCampaignLimit::Summary + 1, 'x')), "\"summary\""));
    CHECK(Has(listed("name", "A \" quote"), "\"name\""));
    CHECK(Has(listed("operations", MCOrderedJson::array()), "\"operations\""));
    CHECK(Has(listed("operations", {{{"name", ""}, {"missions", MCOrderedJson::array()}}}), "\"operations\""));
    CHECK(Has(listed("operations", {{{"name", ""}, {"missions", {"patrol", "river", "patrol"}}}}), "\"operations\""));
    CHECK(Has(listed("operations", {{{"name", ""}, {"missions", {"../patrol"}}}}), "\"operations\""));
    CHECK(Has(listed("operations", {{{"name", "A \"\r\nl Scenario0Operation"}, {"missions", {"patrol"}}}}),
              "\"operations\""));
    CHECK(Has(listed("operations", {"patrol"}), "\"operations\""));
    // The game writes the campaign's state for each mission as "start1", "start2", over a mission's results.
    CHECK(Has(listed("operations", {{{"name", ""}, {"missions", {"patrol", "start2"}}}}), "\"operations\""));
    CHECK(!Has(listed("operations", {{{"name", ""}, {"missions", {"patrol", "starter2"}}}}), "\"operations\""));
    CHECK(Has(listed("kind", "solo"), "isn't a file of the map frontier"));

    // Larger than any campaign: more files, and more bytes than it holds.
    CHECK(Has(spoiled([](MCForged& it) { it.List["files"][0]["bytes"] = MCMapPackage::MostCampaignBytes + 1; }),
              "more than a campaign can"));
    CHECK(Has(spoiled(
                  [](MCForged& it)
                  {
                      for (size_t i = 0; i <= MCMapPackage::MostCampaignFiles; i++)
                      {
                          it.Add(std::format("data/missions/warriors/a{}.fit", i), "x");
                      }
                  }),
              "more than a campaign can"));
}

namespace
{
    /// <summary>A single-player mission's start on planet <paramref name="planet"/>, its settings and its shop packed.</summary>
    std::vector<uint8_t> StartOn(int32_t planet)
    {
        MCTestContextScope scope;
        scope.Context().SetFiles(std::make_unique<MCDiskFileSource>());
        const MCScratchFolder folder(Group, "start-file");
        MCFileSystem::SetUserRoot(folder.Path());
        MCPacketFile packets;
        REQUIRE_EQ(packets.Create("start.sol"), 0);
        packets.Reserve(2, true);
        packets.WritePacket(
            0,
            BytesOf(std::format("FITini\r\n[General]\r\nl MissionNumber=0\r\n[Planet]\r\nl Setting={}\r\n"
                                "b Solo=T\r\nFITend\r\n",
                                planet)),
            MCPacketStorage::Lzd);
        packets.WritePacket(1, BytesOf("the shop, the shop, the shop"), MCPacketStorage::Lzd);
        REQUIRE_EQ(packets.Finish(), 0);
        return BytesOf(Read(folder.Path() / "start.sol"));
    }

    /// <summary>The packets of start file <paramref name="path"/>, as the game reads them.</summary>
    std::vector<std::string> PacketsOf(const std::filesystem::path& path)
    {
        MCTestContextScope scope;
        MCPacketFile packets;
        REQUIRE_EQ(packets.OpenImage("start.pkk", BytesOf(Read(path))), 0);
        std::vector<std::string> texts;

        for (int32_t packet = 0; packet < packets.GetNumPackets(); packet++)
        {
            REQUIRE_EQ(packets.SeekPacket(packet), 0);
            std::vector<uint8_t> bytes(static_cast<size_t>(packets.GetPacketSize()));
            CHECK_EQ(packets.ReadPacket(packet, bytes), packets.GetPacketSize());
            texts.push_back(Text(bytes));
        }

        return texts;
    }
}

TEST_CASE(
    "Added campaigns: one starts on its slot's planet, where its saves are, whatever ground its first mission is on")
{
    constexpr std::string_view StartFile = "data/savegame/start0.pkk";
    constexpr int32_t PortArthur = 0;
    constexpr int32_t Cermak = 1;

    for (const auto& [ground, isExpansion] :
         {std::pair{Cermak, false}, std::pair{PortArthur, true}, std::pair{Cermak, true}})
    {
        const MCGameToAddTo game("slot");
        MCFacts facts = CampaignFacts();
        facts.Campaign.Expansion = isExpansion;
        std::vector<MCMapFile> files = CampaignFiles(facts);
        const std::vector<uint8_t> start = StartOn(ground);
        std::ranges::find(files, StartOf(facts), &MCMapFile::Path)->Bytes = start;
        Write(game.Maps() / "frontier.mcgmap", Text(Packed(facts, files)));
        const MCAddedMaps::MCStarted started = MCAddedMaps::Start(game.Places);
        REQUIRE_EQ(started.Campaigns.size(), 1);
        const std::filesystem::path folder = started.Campaigns[0].Folder;
        const std::vector<std::string> packets = PacketsOf(folder / StartFile);
        REQUIRE_EQ(packets.size(), 2);
        const MCFitText settings(packets[0]);
        CHECK_EQ(settings.Value("Planet", "Setting"), std::to_string(isExpansion ? Cermak : PortArthur));
        CHECK_EQ(settings.Value("Planet", "Solo"), "T");
        CHECK_EQ(settings.Value("General", "MissionNumber"), "0");
        CHECK_EQ(packets[1], "the shop, the shop, the shop");
        CHECK_EQ(Read(folder / "data/savegame/xstart0.pkk"), Read(folder / StartFile));
        CHECK_EQ(Read(folder / StartFile) == Text(start), (ground == Cermak) == isExpansion);

        // The next start finds it whole, and makes it again when it's gone.
        const std::map<std::string, std::string> unpacked = FolderContents(game.Unpacked());
        CHECK_EQ(MCAddedMaps::Start(game.Places).Campaigns.size(), 1);
        CHECK_EQ(FolderContents(game.Unpacked()), unpacked);
        std::filesystem::remove(folder / StartFile);
        CHECK_EQ(MCAddedMaps::Start(game.Places).Campaigns.size(), 1);
        CHECK_EQ(FolderContents(game.Unpacked()), unpacked);
    }
}

TEST_CASE("Added campaigns: one is unpacked for the game to play, beside maps with its missions' names, and taken out")
{
    const MCGameToAddTo game("campaign");
    std::filesystem::create_directories(game.Places.Game / "Redux update");
    const MCFacts facts = CampaignFacts();
    // A solo mission of the player's own by a mission's name, and another added: a campaign's are its own.
    Write(game.Places.Game / "data" / "terrain" / "patrol.elv", "the player's own");
    const std::filesystem::path sent = game.Sent("frontier.mcgmap", Packed(facts, CampaignFiles(facts)));
    REQUIRE(MCAddedMaps::Add(game.Places, sent).has_value());

    MCFacts river = FactsFor("river", "1", "river-00000009");
    river.Kind = MCKind::Solo;
    Write(game.Maps() / "river.mcgmap", Text(Packed(river, FilesFor("river", "alone", MCKind::Solo))));
    MCAddedMaps::MCStarted started = MCAddedMaps::Start(game.Places);
    REQUIRE_EQ(started.Campaigns.size(), 1);
    CHECK_EQ(started.Campaigns[0].Id, facts.Id);
    CHECK_EQ(Played(game, started, "data\\terrain\\river.elv"), "data/terrain/river.elvalone");
    CHECK_EQ(Played(game, started, "data\\terrain\\patrol.elv"), "the player's own");
    CHECK(!started.Files.contains("data\\missions\\mechcmdr1.fit"));

    // As the game's own fan campaigns are: a description, its missions in order, its shop and its start.
    const std::filesystem::path folder = started.Campaigns[0].Folder;
    const MCOrderedJson described = MCOrderedJson::parse(Read(folder / "campaign.json"));
    CHECK_EQ(described["id"].get<std::string>(), facts.Id);
    REQUIRE_EQ(described["campaigns"].size(), 1);
    CHECK_EQ(described["campaigns"][0]["missions"].get<int32_t>(), 3);
    CHECK_EQ(described["campaigns"][0]["summary"].get<std::string>(), facts.Campaign.Summary);
    const std::string master = Read(folder / "data" / "missions" / "mechcmdr1.fit");
    CHECK(Has(master, "ul LastScenario = 2"));
    CHECK(Has(master, "st Scenario2 = \"convoy\""));
    CHECK(Has(master, "l Scenario2Operation = 2\r\nl Scenario2Mission = 1\r\nst Scenario2OperationName = \"Relief\""));
    CHECK(!Has(master, "Scenario0OperationName"));
    CHECK_EQ(Read(folder / "data" / "missions" / "xmechcmdr1.fit"), master);
    CHECK(Has(Read(folder / "data" / "missions" / "purchase.fit"), "[Mission2]"));
    CHECK_EQ(Read(folder / "data" / "savegame" / "start0.pkk"), "data/savegame/patrol.sol");
    CHECK_EQ(Read(folder / "data" / "savegame" / "xstart0.pkk"), "data/savegame/patrol.sol");
    // Not a single-player mission of its own.
    CHECK(!std::filesystem::exists(folder / "data" / "savegame" / "patrol.sol"));

    // The next start finds it unpacked, and makes it again when one of the game's files of it is another.
    const std::map<std::string, std::string> unpacked = FolderContents(game.Unpacked());
    CHECK_EQ(MCAddedMaps::Start(game.Places).Campaigns.size(), 1);
    CHECK_EQ(FolderContents(game.Unpacked()), unpacked);
    Write(folder / "data" / "missions" / "mechcmdr1.fit", "spoiled");
    CHECK_EQ(MCAddedMaps::Start(game.Places).Campaigns.size(), 1);
    CHECK_EQ(FolderContents(game.Unpacked()), unpacked);

    // The game's own by its id wins, and the list says why the other is out.
    std::filesystem::create_directories(game.Places.Game / "Campaigns" / facts.Id);
    started = MCAddedMaps::Start(game.Places);
    CHECK(started.Campaigns.empty());
    CHECK(std::ranges::any_of(started.Notes, [](const std::string& note)
                              { return Has(note, "The game has a campaign of its own by its id"); }));
    std::filesystem::remove(game.Places.Game / "Campaigns" / facts.Id);

    // A map by its id isn't a version of it: both are in, and each goes by itself.
    MCFacts twin = FactsFor("outpost", "9", facts.Id);
    twin.Kind = MCKind::Solo;
    const std::filesystem::path twins = game.Sent("twin.mcgmap", Packed(twin, FilesFor("outpost", "", MCKind::Solo)));
    const MCResult<MCAddedMaps::MCAdded> beside = MCAddedMaps::Add(game.Places, twins);
    CHECK_EQ(beside.has_value() ? "" : beside.error(), "");
    REQUIRE(beside.has_value());
    CHECK(!beside->Replaced.has_value());
    started = MCAddedMaps::Start(game.Places);
    CHECK_EQ(started.Campaigns.size(), 1);
    CHECK_EQ(Played(game, started, "data\\terrain\\outpost.elv"), "data/terrain/outpost.elv");
    REQUIRE(MCAddedMaps::Remove(game.Places, beside->At.filename().string()).has_value());

    // One with a mission by the name of a map of the game's is refused.
    MCFacts taken = CampaignFacts();
    taken.Id = "frontier-00000002";
    taken.Campaign.Operations[0].Missions[1] = StockMap;
    const std::filesystem::path other = game.Sent("other.mcgmap", Packed(taken, CampaignFiles(taken)));
    const MCResult<MCAddedMaps::MCAdded> refused = MCAddedMaps::Add(game.Places, other);
    REQUIRE(!refused.has_value());
    CHECK(Has(refused.error(), StockMap));

    REQUIRE(MCAddedMaps::Remove(game.Places, "frontier").has_value());
    started = MCAddedMaps::Start(game.Places);
    CHECK(started.Campaigns.empty());
    CHECK(!std::filesystem::exists(folder));
}
