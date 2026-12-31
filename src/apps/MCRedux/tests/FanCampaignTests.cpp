#include "stdafx.h"
#include "MCContentFixture.h"
#include "MCGameFilesFixture.h"
#include "MCScratchFolder.h"
#include "MCTest.h"
#include "MCTestShapes.h"
#include "fakes/MCNullAudioDevice.h"
#include "TestGame.h"
#include "gameos/MCSoundResource.h"
#include "gui/MCScreenChange.h"
#include "lib/MCFastFileSet.h"
#include "lib/MCFile.h"
#include "lib/MCPacketFile.h"
#include "lib/MCReleaseData.h"
#include "logistics/MCMainMenuModel.h"
#include "logistics/MCMods.h"
#include "logistics/MCSaves.h"
#include "main/MCGamePaths.h"
#include "platform/MCServices.h"
#include "sprite/MCHdArt.h"
#include "ui/MCRmlArt.h"
#include "ui/MCRmlSystem.h"
#include "update/MCUpdateWork.h"
#include "main/MCFanCampaign.h"
#include "main/MCGameContext.h"
#include "main/MCSystemConfig.h"
#include "platform/MCFileSystem.h"
#include "sound/MCSoundSystem.h"

#include <atomic>
#include <chrono>
#include <thread>

// A fan campaign (SPEC-campaigns.md): a package of the files a fan release changed, in the install's Campaigns\<id>\,
// played over the install's data as its authors copied their files over their game folder (MCFileSystem::
// SetCampaignRoots): its loose files, then the install's, then the archives of both in name order, a package's archive
// named as the install's in its place; the game's writes in the user folder's Campaigns\<id>\, but the player's own
// files (main/MCFanCampaign.h).

namespace
{
    using namespace MCContentFixture;
    using namespace MCGameFilesFixture;

    constexpr std::string_view Group = "mc_fan_campaign_tests";

    /// <summary>The package the tests play, and its name in its campaign.json.</summary>
    constexpr std::string_view Id = "fan-pack";
    constexpr std::string_view Name = "Fan Pack 1.0";

    /// <summary>The files a campaign gives: its campaign and start files, and a briefing.</summary>
    constexpr std::string_view CampaignMaster = "data\\missions\\mechcmdr1.fit";
    constexpr std::string_view StartFile = "data\\savegame\\start0.pkk";
    constexpr std::string_view Briefing = "data\\missions\\brf0101.txt";
    constexpr std::string_view GameSystem = "data\\missions\\gamesys.fit";
    constexpr std::string_view LooseFile = "data\\missions\\loose.fit";
    /// <summary>A music track: the install's WAV, the package's FLAC (as the import writes a package's music).</summary>
    constexpr std::string_view Music = "data\\sound\\music48.wav";
    constexpr std::string_view PackagedMusic = "MUSIC48.flac";

    /// <summary>A save of the game's own campaigns in the user folder, one the install ships, and one of the campaign's.</summary>
    constexpr std::string_view OwnSave = "data\\savegame\\mine.sav";
    constexpr std::string_view ShippedSave = "data\\savegame\\shipped.sav";
    constexpr std::string_view PackageSave = "data\\savegame\\packaged.sav";
    constexpr std::string_view CampaignSave = "data\\savegame\\fan.sav";

    /// <summary>A player's own file (MCFileSystem::IsPlayersFile) a package holds, which it may never give.</summary>
    constexpr std::string_view PackagedKeys = "keys.cfg";

    /// <summary>The install's game: two of the original's archives, its loose files, a save it ships.</summary>
    void WriteInstall(const std::filesystem::path& folder)
    {
        Write(folder / "SYSTEM.CFG", "the install's system");
        WriteArchive(folder / "ART.FST",
                     {{"data\\art\\a.tga", "the install's art"}, {"data\\art\\b.tga", "the install's art"}});
        WriteArchive(folder / "MISSION.FST", {{GameSystem, "the install's game system"},
                                              {Briefing, "the install's briefing"},
                                              {CampaignMaster, "the install's campaign"}});
        Write(folder / "data" / "savegame" / "START0.PKK", "the install's start");
        Write(folder / "data" / "missions" / "loose.fit", "the install's loose");
        Write(folder / "data" / "savegame" / "shipped.sav", "a save the install ships");
        Write(folder / "data" / "sound" / "MUSIC48.WAV", "the install's music");
    }

    /// <summary>The package's folder in <paramref name="install"/>.</summary>
    std::filesystem::path PackageIn(const std::filesystem::path& install)
    {
        return install / MCFileSystem::FromUtf8(MCFanCampaign::Folder) / MCFileSystem::FromUtf8(Id);
    }

    /// <summary>
    /// A package as the import makes it, in <paramref name="install"/>'s Campaigns\: its campaign.json; its SYSTEM.CFG,
    /// campaign and start files loose; 00_FAN.FST, named before the original's archives; its own ART.FST in place of
    /// the install's; ZFAN.FST, named after them; a music track's FLAC; and a save and a player's own file (keys.cfg),
    /// which a package never carries.
    /// </summary>
    void WritePackage(const std::filesystem::path& install)
    {
        const std::filesystem::path package = PackageIn(install);
        Write(package / MCFileSystem::FromUtf8(MCFanCampaign::Manifest),
              std::format(R"({{"id": "{}", "name": "{}", "version": "1"}})", Id, Name));
        Write(package / "SYSTEM.CFG", "the package's system");
        WriteArchive(package / "00_FAN.FST",
                     {{"data\\art\\a.tga", "the package's early art"}, {GameSystem, "the package's game system"}});
        WriteArchive(package / "ART.FST", {{"data\\art\\a.tga", "the package's ART.FST"},
                                           {"data\\art\\c.tga", "only the package's ART.FST"}});
        WriteArchive(package / "ZFAN.FST",
                     {{Briefing, "the package's late briefing"}, {"data\\art\\z.tga", "the package's new art"}});
        Write(package / "data" / "missions" / "mechcmdr1.fit", "the package's campaign");
        Write(package / "data" / "savegame" / "start0.pkk", "the package's start");
        Write(package / "data" / "savegame" / "packaged.sav", "a save in the package");
        Write(package / "data" / "sound" / PackagedMusic, "the package's music");
        Write(package / PackagedKeys, "the package's controls");
    }

    /// <summary>An install holding the package, and the user folder with a save of the game's own campaigns.</summary>
    struct MCCampaignFolders
    {
        explicit MCCampaignFolders(std::string_view name)
            : Install(Group, std::string(name) + "-install"), User(Group, std::string(name) + "-user")
        {
            WriteInstall(Install.Path());
            WritePackage(Install.Path());
            Write(User.Path() / "data" / "savegame" / "mine.sav", "the player's save of the game's own campaign");
            Write(User.Path() / "prefs.cfg", "the player's settings");
        }

        /// <summary>Where the campaign's writes go: the user folder's Campaigns\&lt;id&gt;.</summary>
        std::filesystem::path Writes() const
        {
            return User.Path() / MCFileSystem::FromUtf8(MCFanCampaign::Folder) / MCFileSystem::FromUtf8(Id);
        }

        MCScratchFolder Install;
        MCScratchFolder User;
    };

    /// <summary>
    /// The game's files set up as the start sets them (Main.cpp): the install and the user folder, the package played
    /// when <paramref name="campaign"/> (as --campaign names it), and every FastFile opened as SystemInit opens them.
    /// Undone with the scope.
    /// </summary>
    class MCCampaignFiles
    {
    public:
        explicit MCCampaignFiles(const MCCampaignFolders& folders, bool campaign = true)
        {
            _Scope.Context().SetFiles(std::make_unique<MCDiskFileSource>());
            _Scope.Context().SetFastFiles(std::make_unique<MCFastFileSet>());
            MCFileSystem::SetGameRoot(folders.Install.Path());
            MCFileSystem::SetUserRoot(folders.User.Path());
            MCFanCampaign::Play(campaign ? MCFanCampaign::Choose(folders.Install.Path(), folders.User.Path(), Id)
                                         : std::nullopt);
            OpenGameFastFiles();
        }

        /// <summary>The game's own data in play again, none held (MCFanCampaign's are the process's, not the scope's).</summary>
        ~MCCampaignFiles()
        {
            MCFanCampaign::Play(std::nullopt);
            MCFanCampaign::Hold();
        }

        MCCampaignFiles(const MCCampaignFiles&) = delete;
        MCCampaignFiles& operator=(const MCCampaignFiles&) = delete;

        /// <summary>The scope's game context, to give it other services (a sound system).</summary>
        MCGameContext& Context() { return _Scope.Context(); }

    private:
        MCTestContextScope _Scope;
    };

    /// <summary>The game's folder <paramref name="folder"/> (SavePath, ArtPath) under <paramref name="root"/>.</summary>
    std::filesystem::path FolderIn(const std::filesystem::path& root, std::string folder)
    {
        std::ranges::replace(folder, '\\', '/');
        return root / MCFileSystem::FromUtf8(folder);
    }

    /// <summary>The save folder (SavePath, the tests' own or the game's) under <paramref name="root"/>.</summary>
    std::filesystem::path SaveFolderIn(const std::filesystem::path& root)
    {
        return FolderIn(root, SavePath);
    }

    /// <summary>The names <paramref name="saves"/> lists of <paramref name="package"/>'s (none: the release's), sorted.</summary>
    std::vector<std::string> SavesOf(const MCSaves& saves, const std::optional<std::string>& package)
    {
        std::vector<std::string> names;

        for (const MCSaves::MCSave& save : saves.Of(std::nullopt, package))
        {
            names.push_back(save.Name);
        }

        std::ranges::sort(names);
        return names;
    }

    /// <summary>A package's campaign.json in <paramref name="install"/>'s Campaigns\ for <paramref name="id"/>, as <paramref name="text"/>.</summary>
    void WriteManifest(const std::filesystem::path& install, std::string_view id, std::string_view text)
    {
        // The game reads a manifest again when its size or write time changes: one written over another of its size within
        // a tick of the disk's clock ("{}", then "[]") would be taken for the one before.
        constexpr std::chrono::seconds LaterThanTheLast{2};
        const std::filesystem::path manifest = install / MCFileSystem::FromUtf8(MCFanCampaign::Folder) /
                                               MCFileSystem::FromUtf8(id) /
                                               MCFileSystem::FromUtf8(MCFanCampaign::Manifest);
        const std::optional<std::filesystem::file_time_type> last =
            std::filesystem::exists(manifest) ? std::optional(std::filesystem::last_write_time(manifest))
                                              : std::nullopt;
        Write(manifest, text);

        if (last.has_value())
        {
            std::filesystem::last_write_time(manifest, *last + LaterThanTheLast);
        }
    }

    /// <summary>
    /// A master mission file of <paramref name="scenarios"/>, all in the campaign, with the blocks the load reads (its
    /// movies none: MCMission::ReadMissionLists).
    /// </summary>
    std::string MasterOf(std::initializer_list<std::string_view> scenarios)
    {
        std::string text = std::format("FITini\n[Movies]\nul numMovies = 0\n[Scenarios]\nul numScenarios = {}\n"
                                       "ul LastScenario = {}\n",
                                       scenarios.size(), scenarios.size() - 1);
        size_t index = 0;

        for (const std::string_view scenario : scenarios)
        {
            text += std::format("st Scenario{} = \"{}\"\n", index++, scenario);
        }

        return text + "FITend\n";
    }

    /// <summary>
    /// The package's start file (or a save) at <paramref name="path"/>, opening on scenario <paramref name="mission"/>:
    /// a packet file whose one packet is its settings, written by the game's writer in the user folder and copied there.
    /// A save naming <paramref name="recorded"/>, its mission's scenario, says it's the package's (MCFanCampaign's record).
    /// </summary>
    void WriteStart(const std::filesystem::path& path, int32_t mission, std::string_view recorded = {})
    {
        const std::string record =
            recorded.empty() ? std::string()
                             : std::format("[FanCampaign]\r\nst Package=\"{}\"\r\nst Mission=\"{}\"\r\n", Id, recorded);
        const std::string settings = std::format("FITini\r\n[Planet]\r\nl Setting=0\r\n[General]\r\nl MissionNumber={}"
                                                 "\r\n[ResourcePoints]\r\nul numPoints=1000\r\n{}FITend\r\n",
                                                 mission, record);
        const std::string written = GamePath(SavePath, "written-start", ".pkk");
        {
            MCPacketFile out;
            REQUIRE_EQ(out.Create(written), 0);
            out.Reserve(1);
            const std::span<const uint8_t> bytes(reinterpret_cast<const uint8_t*>(settings.data()), settings.size());
            REQUIRE_EQ(out.WritePacket(0, bytes, MCPacketStorage::Raw), static_cast<int32_t>(bytes.size()));
        }

        std::filesystem::create_directories(path.parent_path());
        std::filesystem::copy_file(MCFileSystem::ResolveWrite(written), path,
                                   std::filesystem::copy_options::overwrite_existing);
    }
}

/// <summary>
/// A fan campaign plays as if its files were copied over the game folder: a file is read from the package's loose
/// files, then the install's, then the archives of both in name order (00_FAN.FST before the install's, ZFAN.FST after
/// them, and the package's ART.FST in place of the install's, its files alone); a music track's FLAC in the package
/// plays in place of the install's WAV; a file the game wrote for the campaign comes first. The package's SYSTEM.CFG
/// is never read.
/// </summary>
TEST_CASE("fan campaign: its files play over the install's, loose first, then every archive in name order")
{
    const MCCampaignFolders folders("lookup");
    const MCCampaignFiles files(folders);

    CHECK((MCFileSystem::FindFiles("*.fst") ==
           std::vector<std::string>{"00_FAN.FST", "ART.FST", "MISSION.FST", "ZFAN.FST"}));
    CHECK(IsFile(MCFileSystem::Resolve("art.fst"), PackageIn(folders.Install.Path()) / "ART.FST"));
    CHECK(IsFile(MCFileSystem::Resolve("MISSION.FST"), folders.Install.Path() / "MISSION.FST"));

    // Loose: the package's, then the install's; but SYSTEM.CFG, always the install's (the packages' name a CD drive's
    // folders).
    CHECK(GameFile("system.cfg") == "the install's system");
    CHECK(GameFile(CampaignMaster) == "the package's campaign");
    CHECK(GameFile(StartFile) == "the package's start");
    CHECK(GameFile(LooseFile) == "the install's loose");

    // The archives in name order: 00_FAN.FST first, the package's ART.FST in place of the install's.
    CHECK(GameFile("data\\art\\a.tga") == "the package's early art");
    CHECK(GameFile(GameSystem) == "the package's game system");
    CHECK(!GameFile("data\\art\\b.tga"));
    CHECK(GameFile("data\\art\\c.tga") == "only the package's ART.FST");
    CHECK(GameFile(Briefing) == "the install's briefing");
    CHECK(GameFile("data\\art\\z.tga") == "the package's new art");

    // A music track's FLAC in the package plays in place of the install's WAV (gameos/MCSoundResource.h).
    const std::optional<std::filesystem::path> music = MCSoundResource::FlacInPlaceOf(Music);
    REQUIRE(music.has_value());
    CHECK(IsFile(*music, PackageIn(folders.Install.Path()) / "data" / "sound" / PackagedMusic));

    // A file the game wrote for the campaign comes first.
    Write(folders.Writes() / "data" / "missions" / "mechcmdr1.fit", "the campaign's own write");
    CHECK(GameFile(CampaignMaster) == "the campaign's own write");
}

namespace
{
    /// <summary>A music track a package has only as FLAC (no WAV of its name in any layer), and its file there.</summary>
    constexpr std::string_view FlacOnlyTrack = "MUSIC49";
    constexpr std::string_view FlacOnlyFile = "MUSIC49.flac";
    /// <summary>The game's folder of sounds, as its start sets it (gui/MCGuiStartup.cpp).</summary>
    constexpr std::string_view GameSoundPath = "data\\sound\\";
}

/// <summary>
/// Port fix (the Astra review's a3-5): a package's music track that only its FLAC has (no WAV under it), its file cut
/// short or damaged, is skipped at its play as a missing track is, the game playing on: the stream's opening stopped the
/// game (Fatal), the read-ahead having refused it.
/// </summary>
TEST_CASE_ISOLATED("fan campaign: a music track only its FLAC has that won't play is skipped at its play, as a missing "
                   "one is")
{
    const MCCampaignFolders folders("music-skipped");
    MCCampaignFiles files(folders);
    Write(PackageIn(folders.Install.Path()) / "data" / "sound" / FlacOnlyFile, "a download cut short");
    SoundPath = GameSoundPath;
    const std::string wave = GamePath(SoundPath, FlacOnlyTrack, ".wav");
    REQUIRE(MCSoundResource::MusicExists(wave));
    CHECK(MCSoundResource::OpenAhead(wave, std::nullopt) == nullptr);
    const std::expected<std::shared_ptr<MCSoundResource>, std::string> opened = MCSoundResource::OpenToPlay(wave);
    REQUIRE(!opened.has_value());
    CHECK_EQ(opened.error(), std::format("Could not open Music File {}", wave));

    // At its play: skipped, nothing playing.
    files.Context().SetAudio(std::make_unique<MCNullAudioDevice>());
    files.Context().SetSoundSystem(std::make_unique<MCSoundSystem>());
    const std::shared_ptr<MCSoundSystem> sound = SoundSystem();
    REQUIRE(sound != nullptr);
    UseSound = 1;
    UseMusic = 1;
    sound->DigitalMusicIds = {std::string(FlacOnlyTrack)};
    CHECK_EQ(sound->PlayDigitalMusic(0, true), 0);
    CHECK_EQ(sound->CurrentMusicId, -1);
    sound->PurgeSoundSystem();
}

/// <summary>
/// Without a campaign the game's own data plays as before: the package isn't read, though it's in the install's
/// folder.
/// </summary>
TEST_CASE("fan campaign: the game's own campaigns never read a package")
{
    const MCCampaignFolders folders("own");
    const MCCampaignFiles files(folders, false);

    CHECK(MCFileSystem::CampaignRoot().empty());
    CHECK((MCFileSystem::FindFiles("*.fst") == std::vector<std::string>{"ART.FST", "MISSION.FST"}));
    CHECK(GameFile("system.cfg") == "the install's system");
    CHECK(GameFile(CampaignMaster) == "the install's campaign");
    CHECK(GameFile(StartFile) == "the install's start");
    CHECK(GameFile("data\\art\\a.tga") == "the install's art");
    CHECK(!MCSoundResource::FlacInPlaceOf(Music).has_value());
    CHECK((MCFileSystem::FindFiles("data\\savegame\\*.sav") == std::vector<std::string>{"mine.sav", "shipped.sav"}));
}

/// <summary>
/// Nothing the game does in a campaign reaches the install or the package, nor the user folder but the player's own
/// files: a file created, one readied for update (copied from the package first), a rename, a copy, a delete and a new
/// folder all happen in the campaign's folder; PREFS.CFG and the registry's file stay in the user folder; the game's
/// own campaigns' save there stays byte for byte.
/// </summary>
TEST_CASE("fan campaign: the game writes its campaign's folder, and the player's own files in the user folder")
{
    const MCCampaignFolders folders("writes");
    const std::map<std::string, std::string> installBefore = FolderContents(folders.Install.Path());
    const std::map<std::string, std::string> userBefore = FolderContents(folders.User.Path());
    {
        const MCCampaignFiles files(folders);
        const std::filesystem::path writes = folders.Writes();

        MCFile created;
        REQUIRE_EQ(created.Create("data\\savegame\\new.pkk"), NO_ERR);
        const std::string_view text = "the campaign's start of a mission";
        created.Write(std::span(reinterpret_cast<const uint8_t*>(text.data()), text.size()));
        created.Close();
        CHECK(Read(writes / "data" / "savegame" / "new.pkk") == text);

        const std::filesystem::path updated = MCFileSystem::ResolveWrite(CampaignMaster, true);
        CHECK(IsFile(updated, writes / "data" / "missions" / "mechcmdr1.fit"));
        CHECK(Read(updated) == "the package's campaign");
        CHECK(MCFileSystem::RenameFile(StartFile, "data\\savegame\\renamed.pkk"));
        CHECK(Read(writes / "data" / "savegame" / "renamed.pkk") == "the package's start");
        CHECK(MCFileSystem::CopyFile(LooseFile, "data\\missions\\copy.fit"));
        CHECK(Read(writes / "data" / "missions" / "copy.fit") == "the install's loose");
        CHECK(!MCFileSystem::RemoveFile("ZFAN.FST"));
        CHECK(MCFileSystem::Exists("ZFAN.FST"));
        CHECK(MCFileSystem::MakeDirectory("data\\temp"));
        CHECK(std::filesystem::is_directory(writes / "data" / "temp"));

        // The player's own files: the user folder's, as without a campaign; a package's never read, listed or copied.
        CHECK(IsFile(MCFileSystem::Resolve("PREFS.CFG"), folders.User.Path() / "prefs.cfg"));
        CHECK(MCFileSystem::ResolveWrite("registry.cfg", false) == folders.User.Path() / "registry.cfg");
        CHECK(!MCFileSystem::Exists(PackagedKeys));
        CHECK(MCFileSystem::ResolveWrite(PackagedKeys, true) == folders.User.Path() / PackagedKeys);
        CHECK(!std::filesystem::exists(folders.User.Path() / PackagedKeys));
        CHECK((MCFileSystem::FindFiles("*.cfg") == std::vector<std::string>{"prefs.cfg", "SYSTEM.CFG"}));
        CHECK(MCFileSystem::IsPlayersFile("prefs.cfg"));
        CHECK(MCFileSystem::IsPlayersFile(".\\internet.cfg"));
        CHECK(!MCFileSystem::IsPlayersFile("SYSTEM.CFG"));
        CHECK(!MCFileSystem::IsPlayersFile("data\\prefs.cfg"));
        CHECK(!MCFileSystem::IsPlayersFile("ART.FST"));
    }

    CHECK(FolderContents(folders.Install.Path()) == installBefore);
    std::map<std::string, std::string> userAfter = FolderContents(folders.User.Path());
    std::erase_if(userAfter, [](const auto& file) { return file.first.starts_with(MCFanCampaign::Folder); });
    CHECK(userAfter == userBefore);
}

/// <summary>
/// A campaign's saves are its own: LOAD lists the campaign folder's alone, not the game's own campaigns' in the user
/// folder, the install's or the package's; deleting one never touches the install. Without the campaign the game's own
/// are there as before.
/// </summary>
TEST_CASE("fan campaign: its saves are its own")
{
    const MCCampaignFolders folders("saves");
    Write(folders.Writes() / "data" / "savegame" / "fan.sav", "the campaign's save");
    {
        const MCCampaignFiles files(folders);
        CHECK((MCFileSystem::FindFiles("data\\savegame\\*.sav") == std::vector<std::string>{"fan.sav"}));
        CHECK(MCFileSystem::Exists(CampaignSave));
        CHECK(!MCFileSystem::Exists(OwnSave));
        CHECK(!MCFileSystem::Exists(ShippedSave));
        CHECK(!MCFileSystem::Exists(PackageSave));
        CHECK(!GameFile(ShippedSave));
        CHECK(MCFileSystem::ResolveWrite(ShippedSave, true) == folders.Writes() / "data" / "savegame" / "shipped.sav");
        CHECK(!std::filesystem::exists(folders.Writes() / "data" / "savegame" / "shipped.sav"));

        CHECK(MCFileSystem::RemoveSave(ShippedSave));
        CHECK(std::filesystem::is_regular_file(folders.Install.Path() / "data" / "savegame" / "shipped.sav"));
        CHECK(MCFileSystem::RemoveSave(CampaignSave));
        CHECK(!std::filesystem::exists(folders.Writes() / "data" / "savegame" / "fan.sav"));
    }

    const MCCampaignFiles own(folders, false);
    CHECK((MCFileSystem::FindFiles("data\\savegame\\*.sav") == std::vector<std::string>{"mine.sav", "shipped.sav"}));
}

/// <summary>
/// A start with --campaign plays the campaign it names; a package the install doesn't have (removed) and a name no
/// package can have play the game's own. A package is its folder holding a campaign.json that names it.
/// </summary>
TEST_CASE("fan campaign: a start plays the one named, else the game's own")
{
    for (const std::string_view id : {"dh42", "x-ray-dsc", "a", "0", "abcdefghijklmnopqrstuvwxyz012345"})
    {
        MCTest::Scope scope(id);
        CHECK(MCFanCampaign::IsId(id));
    }

    for (const std::string_view id :
         {"", "-x", "DH42", "a/b", "a\\b", "..", ".", "a b", "a.b", "a:b", "abcdefghijklmnopqrstuvwxyz0123456"})
    {
        MCTest::Scope scope(id);
        CHECK(!MCFanCampaign::IsId(id));
    }

    const MCCampaignFolders folders("choose");
    const std::filesystem::path install = folders.Install.Path();
    const std::filesystem::path user = folders.User.Path();

    const auto found = MCFanCampaign::Find(install, user, Id);
    REQUIRE(found.has_value());
    CHECK_EQ(found->Id, std::string(Id));
    CHECK_EQ(found->Name, std::string(Name));
    CHECK(found->Package == PackageIn(install));
    CHECK(found->Writes == folders.Writes());

    // The one named, else the game's own (none played).
    CHECK(MCFanCampaign::Choose(install, user, Id).has_value());

    for (const std::string_view id : {"removed", "../fan-pack", "FAN-PACK", ""})
    {
        MCTest::Scope scope(id);
        CHECK(!MCFanCampaign::Choose(install, user, id).has_value());
    }

    // A folder isn't a package without a campaign.json naming it.
    const std::filesystem::path manifest = PackageIn(install) / MCFileSystem::FromUtf8(MCFanCampaign::Manifest);

    for (const std::string_view text :
         {R"({"id": "another"})", R"({"name": "Fan Pack"})", R"({"id": 7})", "[1, 2]", "{\"id\": \"fan-pack\"", ""})
    {
        MCTest::Scope scope(text);
        Write(manifest, text);
        CHECK(!MCFanCampaign::Find(install, user, Id).has_value());
    }

    Write(manifest, R"({"id": "fan-pack"})");
    const auto unnamed = MCFanCampaign::Find(install, user, Id);
    REQUIRE(unnamed.has_value());
    CHECK_EQ(unnamed->Name, std::string(Id));
    std::filesystem::remove(manifest);
    CHECK(!MCFanCampaign::Find(install, user, Id).has_value());
}

/// <summary>
/// The game's data changes in place, no restart: to a package's (its files over the install's, its archives opened
/// with the install's, what's kept across missions read again), and back to the game's own; nothing for the one in
/// play; a package the install hasn't (removed) leaves the data as it was. The package held is the one in play when a
/// campaign last started or a save last loaded, kept while the data changes back.
/// </summary>
TEST_CASE("fan campaign: the data changes in place, to a package's and back")
{
    const MCCampaignFolders folders("change");
    const MCCampaignFiles files(folders, false);
    CHECK(!MCFanCampaign::InPlayId().has_value());
    CHECK(GameFile(CampaignMaster) == "the install's campaign");

    const uint32_t before = MCReleaseData::Switches();
    REQUIRE(MCFanCampaign::Change(std::string(Id)));
    CHECK(MCFanCampaign::InPlayId() == std::string(Id));
    REQUIRE(MCFanCampaign::InPlay().has_value());
    CHECK(MCFanCampaign::InPlay()->Writes == folders.Writes());
    CHECK(MCReleaseData::Switches() != before);
    CHECK((MCFileSystem::FindFiles("*.fst") ==
           std::vector<std::string>{"00_FAN.FST", "ART.FST", "MISSION.FST", "ZFAN.FST"}));
    CHECK(GameFile(CampaignMaster) == "the package's campaign");
    CHECK(GameFile("data\\art\\a.tga") == "the package's early art");
    CHECK(GameFile("data\\art\\z.tga") == "the package's new art");
    CHECK(GameFile("system.cfg") == "the install's system");

    // The one in play: nothing.
    const uint32_t inPackage = MCReleaseData::Switches();
    CHECK(MCFanCampaign::Change(std::string(Id)));
    CHECK(MCReleaseData::Switches() == inPackage);

    // A package the install hasn't: the data as it was.
    CHECK(!MCFanCampaign::Change(std::string("removed")));
    CHECK(MCFanCampaign::InPlayId() == std::string(Id));
    CHECK(MCReleaseData::Switches() == inPackage);
    CHECK(GameFile(CampaignMaster) == "the package's campaign");

    // Held: the package in play as a campaign starts, kept while the game's own data plays.
    CHECK(!MCFanCampaign::Held().has_value());
    MCFanCampaign::Hold();
    CHECK(MCFanCampaign::Held() == std::string(Id));

    REQUIRE(MCFanCampaign::Change(std::nullopt));
    CHECK(!MCFanCampaign::InPlayId().has_value());
    CHECK(MCFanCampaign::Held() == std::string(Id));
    CHECK(MCReleaseData::Switches() != inPackage);
    CHECK((MCFileSystem::FindFiles("*.fst") == std::vector<std::string>{"ART.FST", "MISSION.FST"}));
    CHECK(GameFile(CampaignMaster) == "the install's campaign");
    CHECK(GameFile("data\\art\\a.tga") == "the install's art");
    CHECK(GameFile("data\\art\\b.tga") == "the install's art");
    CHECK(!GameFile("data\\art\\z.tga"));

    REQUIRE(MCFanCampaign::Change(MCFanCampaign::Held()));
    CHECK(GameFile(CampaignMaster) == "the package's campaign");

    // As a change of screen's piece: the rest of its job (a load, a start) once the data has changed, else its refusal
    // in their place, never the load in the wrong data.
    bool ran = false;
    bool refused = false;
    const auto runPiece = [&](std::optional<std::string> id)
    {
        ran = false;
        refused = false;
        const MCScreenChange::MCPiece piece = MCFanCampaign::ChangePiece(std::move(id), {{.Run = [&] { ran = true; }}},
                                                                         [&](const std::string&) { refused = true; });
        MCScreenChange::RunPieces(std::span(&piece, 1));
    };

    runPiece(std::string("removed"));
    CHECK(!ran);
    CHECK(refused);
    CHECK(MCFanCampaign::InPlayId() == std::string(Id));

    runPiece(std::nullopt);
    CHECK(ran);
    CHECK(!refused);
    CHECK(!MCFanCampaign::InPlayId().has_value());
}

/// <summary>
/// Port-only (Redux HD; the workspace's SPEC-mods.md, "Single player"): a fan campaign plays as its author made it: the
/// player's mods come off its data whichever way it's asked for, and are back for the game's own campaign after it.
/// </summary>
TEST_CASE("fan campaign: the player's mods don't play in it, and play again in the game's own campaigns after it")
{
    const MCCampaignFolders folders("mods");
    const MCCampaignFiles files(folders, false);
    const MCScratchFolder made(Group, "mods-made");
    Write(made.Path() / "mechcmdr1.fit", "the mod's campaign");
    Write(made.Path() / "loose.fit", "the mod's loose");
    auto mods = std::make_shared<MCModSet>();
    mods->Names = {"Alpha"};
    mods->Print = "alpha";
    mods->Files = {{std::string(CampaignMaster), made.Path() / "mechcmdr1.fit"},
                   {std::string(LooseFile), made.Path() / "loose.fit"}};
    const auto checkOwn = [&mods]
    {
        CHECK(MCFanCampaign::InPlayData().Mods == mods);
        CHECK(GameFile(CampaignMaster) == "the mod's campaign");
        CHECK(GameFile(LooseFile) == "the mod's loose");
    };

    // The game's own campaign, started with them.
    REQUIRE(MCFanCampaign::Change(MCFanCampaign::MCData(mods)));
    MCFanCampaign::Hold();
    checkOwn();

    // Asked for with the mods too, by mistake, they don't play in it either.
    MCFanCampaign::MCData withMods{std::string(Id)};
    withMods.Mods = mods;

    for (const MCFanCampaign::MCData& package : {MCFanCampaign::MCData(std::string(Id)), withMods})
    {
        REQUIRE(MCFanCampaign::Change(package));
        CHECK(MCFanCampaign::InPlayId() == std::string(Id));
        CHECK(MCFanCampaign::InPlayData().Mods == nullptr);
        CHECK(GameFile(CampaignMaster) == "the package's campaign");
        // A file the package leaves as the game's.
        CHECK(GameFile(LooseFile) == "the install's loose");
        // Left for the campaign held, the game's own.
        REQUIRE(MCFanCampaign::Change(MCFanCampaign::HeldData()));
        checkOwn();
    }

    // As its start and its save's load change to it, held once it's in play: nothing of the mods is.
    bool ran = false;
    const MCScreenChange::MCPiece piece = MCMods::ChangePiece(
        std::string(Id), MCMods::Open(), {{.Run = [&ran] { ran = true; }}}, [](const std::string&) {});
    MCScreenChange::RunPieces(std::span(&piece, 1));
    CHECK(ran);
    CHECK(MCFanCampaign::InPlayId() == std::string(Id));
    MCFanCampaign::Hold();
    CHECK(MCFanCampaign::HeldData().Mods == nullptr);
    CHECK(GameFile(LooseFile) == "the install's loose");

    // The game's own started again with them, then without.
    REQUIRE(MCFanCampaign::Change(MCFanCampaign::MCData(mods)));
    checkOwn();
    REQUIRE(MCFanCampaign::Change(std::nullopt));
    CHECK(GameFile(CampaignMaster) == "the install's campaign");
    CHECK(GameFile(LooseFile) == "the install's loose");
}

/// <summary>
/// The Astra review's a8-1: a change of the data waits for the maps' own HD pictures' reads off the game's thread
/// (MCHdArt::NoteMapPicture's) before it lets go of the archives they walk: one in hand as the change starts reads them
/// as they were, never while they are cleared.
/// </summary>
TEST_CASE("fan campaign: a change of the data waits for a map picture's read before it closes the archives")
{
    // The read's length: the change starts well inside it.
    constexpr std::chrono::milliseconds ReadLength{200};
    constexpr int32_t Side = 4;
    constexpr uint8_t Index = 173;
    const MCCampaignFolders folders("map-picture");
    const MCCampaignFiles files(folders, false);
    const MCScratchFolder pack(Group, "map-picture-pack");
    const size_t before = MCGameContext::Current().FastFiles().Files().size();
    std::atomic<size_t> seen = 0;
    MCHdArt::SetMapPictureReadForTests(
        [&seen, ReadLength](const MCFastFileSet& archives)
        {
            std::this_thread::sleep_for(ReadLength);
            seen.store(archives.Files().size());
        });
    const int previous = GHdArt;
    GHdArt = 1;
    MCHdArt::SetPackFolder(pack.Path());

    const std::vector<uint8_t> pixels(static_cast<size_t>(Side * Side), Index);
    MCHdArt::NoteMapPicture(MCFileSystem::ToUtf8(folders.Install.Path() / "data" / "terrain" / "own.log.tga"), pixels,
                            Side, Side);
    CHECK(MCHdArt::PictureBeingRead(MCHdArt::PictureHash(pixels, Side, Side)));
    REQUIRE(MCFanCampaign::Change(std::string(Id)));
    CHECK_EQ(seen.load(), before);
    CHECK(MCGameContext::Current().FastFiles().Files().size() != before);

    MCHdArt::SetMapPictureReadForTests(nullptr);
    GHdArt = previous;
    MCHdArt::SetPackFolder({});
}

/// <summary>
/// CLASSIC's damage diagrams and repair shapes drawn after a change of the data are the campaign's in play, each way: a
/// package may have repair shapes of its own (<c>mechrep##.shp</c>), and those read before the change aren't kept.
/// </summary>
TEST_CASE(
    "fan campaign: CLASSIC's diagrams and repair shapes are drawn from the campaign in play, never the last one's")
{
    // Shapes of every frame a diagram draws (the armour's 11, then the structure's 8), each one line in the colour the
    // armour is drawn from: a pixel long in the install, two in the package.
    constexpr size_t Frames = 19;
    const auto shapes = [](int32_t pixels)
    {
        // The encoder's run (twice its length, its colour), and the line's end.
        const std::array<uint8_t, 3> line = {static_cast<uint8_t>(2 * pixels), MCRmlArt::ClassicArmourDrawn, 0};
        const std::vector<MCTestShapes::TableFrame> frames(Frames, {0, 0, pixels, 1, line});
        return Text(MCTestShapes::FramesTable(frames));
    };

    const MCCampaignFolders folders("classic-shapes");
    const std::filesystem::path art = FolderIn(folders.Install.Path(), ArtPath);
    const std::vector<uint8_t> pixel = {0};
    Write(art / "logart" / "lsrupm05.tga", Text(MCTestShapes::PictureTga(1, 1, pixel)));
    Write(art / "mechrep00.shp", shapes(1));
    Write(FolderIn(PackageIn(folders.Install.Path()), ArtPath) / "mechrep00.shp", shapes(2));
    const MCCampaignFiles campaign(folders, false);
    const MCRmlFiles files(folders.User.Path());
    // The colours an earlier test's game drew them in forgotten, and this one's at its end.
    MCRmlArt::GameDataChanged();

    for (const std::string& source : {std::format("{}0/{}", MCRmlArt::ClassicDiagramScheme,
                                                  std::string(2 * MCRmlArt::ClassicDiagramLocations, '0')),
                                      std::format("{}mechrep00/0/all", MCRmlArt::ClassicShapesScheme)})
    {
        // How many of the picture's first two pixels are drawn.
        const auto drawn = [&source, &files]
        {
            constexpr size_t PixelBytes = 4;
            constexpr size_t AlphaAt = 3;
            const auto loaded = MCRmlArt::Load(source, false, files);

            if (!loaded.has_value())
            {
                FAIL(loaded.error());
            }

            const std::vector<uint8_t>& pixels = loaded->Texture->Pixels;
            REQUIRE(pixels.size() >= 2 * PixelBytes);
            return (pixels[AlphaAt] != 0 ? 1 : 0) + (pixels[PixelBytes + AlphaAt] != 0 ? 1 : 0);
        };

        const MCTest::Scope scope{source};
        CHECK_EQ(drawn(), 1);
        REQUIRE(MCFanCampaign::Change(std::string(Id)));
        CHECK_EQ(drawn(), 2);
        REQUIRE(MCFanCampaign::Change(std::nullopt));
        CHECK_EQ(drawn(), 1);
    }

    MCRmlArt::GameDataChanged();
}

/// <summary>
/// CAMPAIGNS lists the install's packages by id, each with its campaigns (MechCommander's slot first, one a slot), its
/// name and its name without its version, its size and credits; a folder without a campaign.json naming it, or naming
/// no campaign, or a name no package can have, is left out. A changed campaign.json is read again.
/// </summary>
TEST_CASE("fan campaign: the packages installed, with their campaigns and credits")
{
    const MCCampaignFolders folders("installed");
    const std::filesystem::path install = folders.Install.Path();

    // The tests' package names no campaign.
    CHECK(MCFanCampaign::Installed(install).empty());

    WriteManifest(install, "dark-hours", R"j({"id": "dark-hours", "name": "Dark Hours 4.2", "version": "4.2",
        "bytes": 134217728, "campaigns": [
            {"slot": "expansion", "name": "Into the Dark", "authors": ["RizZen (its designer)", "magicX"],
             "missions": 12},
            {"slot": "original", "name": "Out of the Light", "authors": ["RizZen"], "credit": "RizZen's own",
             "credit_page": "RizZen, with thanks to magicX", "missions": 16},
            {"slot": "original", "name": "A Second Original", "authors": ["Someone"]},
            {"slot": "neither", "name": "No Slot"},
            {"slot": "original"}]})j");
    WriteManifest(install, "no-campaign", R"j({"id": "no-campaign", "name": "Nothing", "campaigns": []})j");
    WriteManifest(install, "Bad Name", R"j({"id": "Bad Name", "campaigns": [{"slot": "original", "name": "x"}]})j");
    WriteManifest(install, "misnamed", R"j({"id": "another", "campaigns": [{"slot": "original", "name": "x"}]})j");
    Write(install / MCFileSystem::FromUtf8(MCFanCampaign::Folder) / "no-manifest" / "ART.FST", "an archive");

    std::vector<MCFanCampaign::MCPackage> packages = MCFanCampaign::Installed(install);
    REQUIRE_EQ(packages.size(), 1u);
    const MCFanCampaign::MCPackage& package = packages.front();
    CHECK_EQ(package.Id, std::string("dark-hours"));
    CHECK_EQ(package.Name, std::string("Dark Hours 4.2"));
    CHECK_EQ(package.Title, std::string("Dark Hours"));
    CHECK_EQ(package.Bytes, 134217728u);
    CHECK(IsFile(package.Folder, install / MCFileSystem::FromUtf8(MCFanCampaign::Folder) / "dark-hours"));
    REQUIRE_EQ(package.Campaigns.size(), 2u);

    const MCFanCampaign::MCCampaign& original = package.Campaigns[0];
    CHECK(!original.Expansion);
    CHECK_EQ(original.Name, std::string("Out of the Light"));
    CHECK_EQ(original.Credit, std::string("RizZen's own"));
    CHECK_EQ(original.PageCredit, std::string("RizZen, with thanks to magicX"));
    CHECK_EQ(original.Missions, 16u);

    const MCFanCampaign::MCCampaign& expansion = package.Campaigns[1];
    CHECK(expansion.Expansion);
    CHECK_EQ(expansion.Name, std::string("Into the Dark"));
    CHECK_EQ(expansion.Credit, std::string("RizZen and magicX"));
    CHECK_EQ(expansion.PageCredit, expansion.Credit);
    CHECK_EQ(expansion.Missions, 12u);

    // A second package, and the first's campaign.json changed: read again.
    WriteManifest(install, Id, R"j({"id": "fan-pack", "name": "Fan Pack", "campaigns": [
        {"slot": "original", "name": "The Fan's", "authors": []}]})j");
    WriteManifest(install, "dark-hours", R"j({"id": "dark-hours", "name": "Dark Hours 4.3", "version": "4.3",
        "campaigns": [{"slot": "expansion", "name": "Into the Dark Again", "authors": ["magicX"]}]})j");
    packages = MCFanCampaign::Installed(install);
    REQUIRE_EQ(packages.size(), 2u);
    CHECK_EQ(packages[0].Id, std::string("dark-hours"));
    CHECK_EQ(packages[0].Title, std::string("Dark Hours"));
    REQUIRE_EQ(packages[0].Campaigns.size(), 1u);
    CHECK_EQ(packages[0].Campaigns[0].Name, std::string("Into the Dark Again"));
    CHECK_EQ(packages[1].Id, std::string(Id));
    CHECK_EQ(packages[1].Title, std::string("Fan Pack"));
    REQUIRE_EQ(packages[1].Campaigns.size(), 1u);
    CHECK(packages[1].Campaigns[0].Credit.empty());
    CHECK(packages[1].Campaigns[0].Missions == 0);

    CHECK(MCFanCampaign::Installed(install / "nowhere").empty());
}

/// <summary>A campaign's credit from its authors: each without its note in brackets, joined as a sentence lists them.</summary>
TEST_CASE("fan campaign: a credit names its authors")
{
    using Authors = std::vector<std::string>;
    CHECK(MCFanCampaign::CreditOf({}).empty());
    CHECK_EQ(MCFanCampaign::CreditOf(Authors{"magicX"}), std::string("magicX"));
    CHECK_EQ(MCFanCampaign::CreditOf(Authors{"RizZen (its designer)", "magicX"}), std::string("RizZen and magicX"));
    CHECK_EQ(MCFanCampaign::CreditOf(Authors{"magicX", "Salgoth (maps)", "WolfCross"}),
             std::string("magicX, Salgoth and WolfCross"));
    CHECK_EQ(MCFanCampaign::CreditOf(Authors{" (only a note)", "", "NimoStar  "}), std::string("NimoStar"));
}

/// <summary>
/// The saves list every campaign's saves whatever data plays, each its own: the release's (the user folder's and the
/// install's) and a fan campaign's (its writes in the user folder, never the package's); found and deleted by name and
/// campaign, a fan campaign's in its own folder. A removed package's saves stay, named by the record its play kept.
/// </summary>
TEST_CASE("fan campaign: every campaign's saves are listed, each its own")
{
    const MCCampaignFolders folders("every");
    const std::filesystem::path user = folders.User.Path();
    const std::filesystem::path writes = folders.Writes();
    Write(SaveFolderIn(user) / "mine.sav", "the player's save of the game's own campaign");
    Write(SaveFolderIn(writes) / "fan.sav", "the campaign's save");
    Write(SaveFolderIn(writes) / "mine.sav", "the campaign's save of the same name");
    Write(SaveFolderIn(PackageIn(folders.Install.Path())) / "packaged.sav", "a save in the package");
    // A package the game lists: one naming a campaign.
    WriteManifest(folders.Install.Path(), Id, R"j({"id": "fan-pack", "name": "Fan Pack 2", "version": "2",
        "campaigns": [{"slot": "original", "name": "The Fan's Own", "short": "Fan's"}]})j");
    const MCCampaignFiles files(folders, false);
    const std::optional<std::string> fan = std::string(Id);
    MCSaves& saves = MCSaves::Game();
    saves.Refresh();

    // The release's: the player's, and the install's own when the save folder is the game's (not the tests' pinned one).
    const std::vector<std::string> release =
        std::filesystem::exists(SaveFolderIn(folders.Install.Path()) / "shipped.sav")
            ? std::vector<std::string>{"mine", "shipped"}
            : std::vector<std::string>{"mine"};
    CHECK(SavesOf(saves, std::nullopt) == release);
    CHECK((SavesOf(saves, fan) == std::vector<std::string>{"fan", "mine"}));
    CHECK(saves.Find("fan", fan).has_value());
    CHECK(!saves.Find("fan").has_value());
    CHECK(saves.Find("mine").has_value());
    CHECK(!saves.Find("packaged", fan).has_value());

    // In the fan campaign: the same saves, the campaign's in play.
    REQUIRE(MCFanCampaign::Change(fan));
    saves.Refresh();
    CHECK(SavesOf(saves, std::nullopt) == release);
    CHECK((SavesOf(saves, fan) == std::vector<std::string>{"fan", "mine"}));
    CHECK(saves.Find("fan").has_value());
    CHECK(saves.Find("mine", std::nullopt).has_value());

    // Each deleted in its own campaign's folder.
    CHECK(saves.Delete("mine", std::nullopt));
    CHECK(!std::filesystem::exists(SaveFolderIn(user) / "mine.sav"));
    CHECK(std::filesystem::exists(SaveFolderIn(writes) / "mine.sav"));
    REQUIRE(MCFanCampaign::Change(std::nullopt));
    saves.Refresh();
    CHECK(saves.Delete("mine", fan));
    CHECK(!std::filesystem::exists(SaveFolderIn(writes) / "mine.sav"));
    CHECK(std::filesystem::exists(SaveFolderIn(writes) / "fan.sav"));

    // Played (above), the package left a record of itself; removed, its saves stay, by that record's names.
    const std::vector<MCFanCampaign::MCPackage> installed = MCFanCampaign::Known(folders.Install.Path(), user);
    REQUIRE_EQ(installed.size(), size_t{1});
    CHECK(!installed[0].Removed);
    REQUIRE(std::filesystem::exists(writes / MCFileSystem::FromUtf8(MCFanCampaign::Manifest)));
    std::filesystem::rename(PackageIn(folders.Install.Path()), folders.Install.Path() / "removed-package");

    const std::vector<MCFanCampaign::MCPackage> known = MCFanCampaign::Known(folders.Install.Path(), user);
    REQUIRE_EQ(known.size(), size_t{1});
    CHECK(known[0].Removed);
    CHECK_EQ(known[0].Title, std::string("Fan Pack"));
    REQUIRE_EQ(known[0].Campaigns.size(), size_t{1});
    CHECK_EQ(known[0].Campaigns[0].Short, std::string("Fan's"));

    saves.Refresh();
    const MCOptionalRef<const MCSaves::MCSave> kept = saves.Find("fan", fan);
    REQUIRE(kept.has_value());
    CHECK(kept->get().Removed);
    CHECK(!saves.LatestOfAll().has_value() || !saves.LatestOfAll()->get().Removed);
    CHECK(!MCFanCampaign::Change(fan));
}

/// <summary>
/// With the game folder as the user folder (--user) a package's writes go to the package's own folder: its campaign.json
/// stays as it is when it plays, no record in its place (red before: the record listed none of its files, so co-op and
/// the updater couldn't tell its version).
/// </summary>
TEST_CASE("fan campaign: with the game folder as the user folder its campaign.json stays as it is")
{
    const MCCampaignFolders folders("portable");
    const std::filesystem::path install = folders.Install.Path();
    const std::filesystem::path manifest = PackageIn(install) / MCFileSystem::FromUtf8(MCFanCampaign::Manifest);
    const auto text = [&manifest]
    {
        std::ifstream file(manifest, std::ios::binary);
        return std::string(std::istreambuf_iterator<char>(file), {});
    };

    const std::string before = text();
    REQUIRE(!before.empty());

    const MCCampaignFiles files(folders, false);
    MCFileSystem::SetUserRoot(install);
    REQUIRE(MCFanCampaign::Change(std::string(Id)));
    CHECK_EQ(text(), before);
}

/// <summary>
/// A campaign's data read without playing it, as it would be in play: a file loose in its package, then the install's,
/// then the archives of both in name order; its saves in its writes alone. The release's own read the install's.
/// </summary>
TEST_CASE("fan campaign: a campaign's data is read without playing it")
{
    const MCCampaignFolders folders("reader");
    Write(SaveFolderIn(folders.Writes()) / "fan.sav", "the campaign's save");
    const MCCampaignFiles files(folders, false);
    const auto text = [](const std::optional<std::vector<uint8_t>>& bytes)
    { return bytes.has_value() ? std::optional(std::string(bytes->begin(), bytes->end())) : std::nullopt; };

    MCFanCampaign::MCReader package{std::string(Id)};
    CHECK(text(package.Read(CampaignMaster)) == "the package's campaign");
    CHECK(text(package.Read(LooseFile)) == "the install's loose");
    CHECK(text(package.Read("data\\art\\a.tga")) == "the package's early art");
    CHECK(text(package.Read("data\\art\\z.tga")) == "the package's new art");
    CHECK(text(package.Read(Briefing)) == "the install's briefing");
    CHECK(!package.Read("data\\art\\b.tga").has_value());
    CHECK(text(package.Read("system.cfg")) == "the install's system");
    const std::string saves = std::format("{}*.sav", SavePath);
    REQUIRE_EQ(package.FindFileSources(saves).size(), size_t{1});
    CHECK_EQ(package.FindFileSources(saves).front().Name, std::string("fan.sav"));

    MCFanCampaign::MCReader release{std::nullopt};
    CHECK(text(release.Read(CampaignMaster)) == "the install's campaign");
    CHECK(text(release.Read("data\\art\\a.tga")) == "the install's art");
    CHECK(!release.Read("data\\art\\z.tga").has_value());

    // The game's own data still plays: nothing read through a reader changed it.
    CHECK(GameFile(CampaignMaster) == "the install's campaign");

    // A briefing map's source: plain for the data in play, marked with its campaign's for another's.
    CHECK_EQ(MCRmlArt::MapSource("mis0101", std::nullopt), std::string("map:mis0101"));
    CHECK_EQ(MCRmlArt::MapSource("mis0101", std::string(Id)), std::string("map:mis0101@fan-pack"));
    REQUIRE(MCFanCampaign::Change(std::string(Id)));
    CHECK_EQ(MCRmlArt::MapSource("mis0101", std::string(Id)), std::string("map:mis0101"));
    CHECK_EQ(MCRmlArt::MapSource("mis0101", std::nullopt), std::string("map:mis0101@"));
}

/// <summary>
/// A campaign's first mission, whose map CAMPAIGNS shows until it's played: the one its start file opens on (X-Ray's
/// second: its first, on a blank map, is never played), else the first whose mission file its data has (Exodus's
/// first names one it lacks).
/// </summary>
TEST_CASE("fan campaign: a campaign's first mission is the one its start file opens on, else the first it has")
{
    const MCCampaignFolders folders("first");
    const std::filesystem::path install = folders.Install.Path();
    const std::filesystem::path package = PackageIn(install);
    WriteManifest(install, Id, R"j({"id": "fan-pack", "name": "Fan Pack 1", "version": "1",
        "campaigns": [{"slot": "original", "name": "Opened Late", "missions": 3},
                      {"slot": "expansion", "name": "No Start", "missions": 2}]})j");
    const std::filesystem::path missions = package / "data" / "missions";
    Write(missions / "mechcmdr1.fit", MasterOf({"placeholder", "neverplayed", "opened"}));
    Write(missions / "xmechcmdr1.fit", MasterOf({"lacking", "present"}));

    for (const std::string_view mission : {"neverplayed", "opened", "present"})
    {
        Write(missions / std::format("{}.fit", mission), "a mission");
    }

    const MCCampaignFiles files(folders, false);
    WriteStart(SaveFolderIn(package) / "start0.pkk", 2);
    MCSaves::Game().Refresh();

    CHECK_EQ(MCSaves::Game().FirstScenarioOf(MCSaves::MCCampaign::Original, std::string(Id)), std::string("opened"));
    CHECK_EQ(MCSaves::Game().FirstScenarioOf(MCSaves::MCCampaign::Expansion, std::string(Id)), std::string("present"));
}

/// <summary>
/// The r16 review: a package's update that keeps its id and name but changes its missions (one put before another) names
/// its saves from the new list at the next look, not the old one kept for the session: a save at its second mission
/// opens on the one now second. (Isolated: reading the saves reads the game's texts, once a process, from this install.)
/// </summary>
TEST_CASE_ISOLATED("fan campaign: a package's update keeping its name names its saves from its new missions")
{
    const MCCampaignFolders folders("update");
    const std::filesystem::path install = folders.Install.Path();
    const std::filesystem::path missions = PackageIn(install) / "data" / "missions";
    constexpr std::string_view Manifest = R"j({{"id": "fan-pack", "name": "Fan Pack", "version": "{}",
        "campaigns": [{{"slot": "original", "name": "Updated"}}]}})j";
    WriteManifest(install, Id, std::format(Manifest, 1));
    Write(missions / "mechcmdr1.fit", MasterOf({"first", "second"}));

    for (const std::string_view mission : {"first", "second", "added"})
    {
        Write(missions / std::format("{}.fit", mission), "a mission");
    }

    const MCCampaignFiles files(folders, false);
    constexpr int32_t SecondMission = 1;
    WriteStart(SaveFolderIn(folders.Writes()) / "fan.sav", SecondMission);
    WriteStart(SaveFolderIn(folders.Writes()) / "named.sav", SecondMission, "second");
    const std::optional<std::string> fan = std::string(Id);
    MCSaves& saves = MCSaves::Game();
    saves.Refresh();
    MCOptionalRef<const MCSaves::MCSave> save = saves.Find("fan", fan);
    REQUIRE(save.has_value());
    CHECK_EQ(save->get().OpensScenario, std::string("second"));

    // Its next version: the same id and name, a mission put before the second.
    WriteManifest(install, Id, std::format(Manifest, 2));
    Write(missions / "mechcmdr1.fit", MasterOf({"first", "added", "second"}));
    saves.Refresh();
    save = saves.Find("fan", fan);
    REQUIRE(save.has_value());
    CHECK_EQ(save->get().OpensScenario, std::string("added"));

    // A save that names its mission opens on it wherever it is; gone, or left past the last one played, it's listed by
    // its name alone, and not continued.
    save = saves.Find("named", fan);
    REQUIRE(save.has_value());
    CHECK(save->get().Read);
    CHECK_EQ(save->get().OpensScenario, std::string("second"));
    WriteManifest(install, Id, std::format(Manifest, 3));
    Write(missions / "mechcmdr1.fit", MasterOf({"first", "added"}));
    saves.Refresh();
    save = saves.Find("named", fan);
    REQUIRE(save.has_value());
    CHECK(!save->get().Read);
    save = saves.Find("fan", fan);
    REQUIRE(save.has_value());
    CHECK(save->get().Read);
}

/// <summary>
/// Port-only (SPEC-campaigns.md): the mission a save names, found in its campaign's missions: at its number, else the
/// nearest place that has it, its case aside; only among those the campaign plays.
/// </summary>
TEST_CASE("fan campaign: a save's mission is found where its campaign has it now")
{
    const std::vector<std::string> scenarios{"one", "two", "ONE", "three", "past"};
    static constexpr int32_t Gone = -1;
    const auto now = [&scenarios](int32_t number, std::string_view mission, std::optional<uint32_t> last)
    {
        return MCFanCampaign::MissionNow(MCFanCampaign::PlayedScenarios(scenarios, last), number, mission)
            .value_or(Gone);
    };

    CHECK_EQ(now(1, "two", 3), 1);
    CHECK_EQ(now(0, "one", 3), 0);
    CHECK_EQ(now(2, "one", 3), 2);
    CHECK_EQ(now(3, "one", 3), 2);
    CHECK_EQ(now(0, "three", 3), 3);
    CHECK_EQ(now(4, "past", 3), Gone);
    CHECK_EQ(now(1, "past", std::nullopt), 4);
    CHECK_EQ(now(1, "four", 3), Gone);
    CHECK(!MCFanCampaign::MissionNow({}, 0, "one").has_value());
}

namespace
{
    /// <summary>The tests' stand-in for the updater's packages (MCMainMenuModel::SetPackagesForTests), for the scope's length.</summary>
    class MCPackagesStandIn
    {
    public:
        MCPackagesStandIn() = default;
        ~MCPackagesStandIn() { MCMainMenuModel::SetPackagesForTests(std::nullopt); }

        MCPackagesStandIn(const MCPackagesStandIn&) = delete;
        MCPackagesStandIn& operator=(const MCPackagesStandIn&) = delete;

        void Set(std::vector<MCUpdater::MCCampaignPackage> packages)
        {
            MCMainMenuModel::SetPackagesForTests(std::move(packages));
        }
    };

    /// <summary>CAMPAIGNS' campaign named <paramref name="name"/> (REQUIREs it listed).</summary>
    MCMainMenuModel::MCCampaignEntry ListedCampaign(std::string_view name)
    {
        for (const MCMainMenuModel::MCCampaignEntry& entry : MCMainMenuModel::Campaigns().Campaigns)
        {
            if (entry.Name == name)
            {
                return entry;
            }
        }

        FAIL("the campaign isn't listed");
        return {};
    }
}

/// <summary>
/// CAMPAIGNS' fan rows as the updater has the release's packages (SPEC-campaigns.md): one not got by its size, nothing of
/// its data read, its picture the one the release ships, its download's progress, stop, failure and wait in its row's
/// and page's words; one got with its size naming its other campaign, its summary and REMOVE, which changes the data
/// back to the game's own first when it plays, the campaign held let go.
/// </summary>
TEST_CASE("fan campaign: CAMPAIGNS lists the release's packages got or not, each at its stage; REMOVE changes the data "
          "back first")
{
    using MCStage = MCUpdater::MCStage;
    using MCPackageStage = MCMainMenuModel::MCPackageStage;
    const MCCampaignFolders folders("rows");
    WriteManifest(folders.Install.Path(), Id, R"j({"id": "fan-pack", "name": "Fan Pack 2", "version": "2",
        "campaigns": [{"slot": "original", "name": "The Fan's Own", "credit": "A fan", "missions": 3,
                       "summary": "Two campaigns in one."},
                      {"slot": "expansion", "name": "Raid", "credit": "Another fan", "missions": 2}]})j");
    const MCCampaignFiles files(folders, false);
    MCSaves::Game().Refresh();
    MCPackagesStandIn standIn;
    constexpr uint64_t GotBytes = 132'400'000;
    constexpr uint64_t OtherBytes = 128'000'000;
    const MCUpdater::MCCampaignPackage got{.Id = std::string(Id),
                                           .Version = "2",
                                           .Name = "Fan Pack 2",
                                           .Installed = true,
                                           .Chosen = true,
                                           .Bytes = GotBytes};
    MCUpdater::MCCampaignPackage other{
        .Id = "other-pack",
        .Version = "1.0",
        .Name = "Other Pack 1.0",
        .Campaigns = {{.Slot = "original", .Name = "Elsewhere", .Authors = {"Someone (maps)"}, .Missions = 19}},
        .Bytes = OtherBytes};
    standIn.Set({other, got});

    // In the release's list's order, after MechCommander Gold's two.
    const std::vector<MCMainMenuModel::MCCampaignEntry> listed = MCMainMenuModel::Campaigns().Campaigns;
    REQUIRE_EQ(listed.size(), size_t{5});
    CHECK_EQ(listed[2].Name, std::string("Elsewhere"));
    CHECK_EQ(listed[3].Name, std::string("The Fan's Own"));
    CHECK_EQ(listed[4].Name, std::string("Raid"));

    // Not got: its size to download, GET; none of its data read.
    const std::string otherSize = MCUpdateWork::SizeText(OtherBytes);
    MCMainMenuModel::MCCampaignEntry elsewhere = ListedCampaign("Elsewhere");
    CHECK(elsewhere.Stage == MCPackageStage::NotGot);
    CHECK_EQ(elsewhere.Line(), std::format("Someone · 19 missions · {} to download", otherSize));
    CHECK_EQ(elsewhere.Size, otherSize);
    CHECK_EQ(elsewhere.PackageTitle, std::string("Other Pack"));
    CHECK(elsewhere.Say.empty());
    CHECK(elsewhere.Picture.empty());
    CHECK(!elsewhere.Removable);

    // Its picture once the release ships it (outside Campaigns/, so REMOVE keeps it); none for a name it can't have.
    const std::optional<std::string> shipped = MCFanCampaign::PicturePath("other-pack", MCFanCampaign::OriginalSlot);
    REQUIRE(shipped.has_value());
    CHECK_EQ(*shipped, std::string("data\\campaigns\\other-pack.original.tga"));
    CHECK(!MCFanCampaign::PicturePath("HD", MCFanCampaign::OriginalSlot).has_value());
    CHECK(!MCFanCampaign::PicturePath("../other-pack", MCFanCampaign::OriginalSlot).has_value());
    CHECK(!MCFanCampaign::PicturePath("other-pack", "solo").has_value());
    Write(folders.Install.Path() / "data" / "campaigns" / "other-pack.original.tga", "the release's picture");
    constexpr std::string_view ShippedSource = "campaign:other-pack.original";
    CHECK_EQ(ListedCampaign("Elsewhere").Picture, std::string(ShippedSource));
    CHECK(MCRmlArt::CampaignPicture("other-pack", MCFanCampaign::ExpansionSlot).empty());

    // Got: its size (the package's, both campaigns' alike), its summary, REMOVE.
    const std::string gotSize = MCUpdateWork::SizeText(GotBytes);
    const MCMainMenuModel::MCCampaignEntry own = ListedCampaign("The Fan's Own");
    CHECK(own.Stage == MCPackageStage::Got);
    CHECK_EQ(own.Line(), std::string("A fan · 3 missions · Not started"));
    CHECK_EQ(own.Size, gotSize);
    CHECK_EQ(own.Summary, std::string("Two campaigns in one."));
    CHECK(own.Removable);
    CHECK_EQ(ListedCampaign("Raid").Size, gotSize);

    // Downloading, stopped, failed for space, then chosen with its download not begun.
    other.Chosen = true;
    other.Stage = MCStage::Downloading;
    other.Received = 52'000'000;
    other.Expected = OtherBytes;
    standIn.Set({other, got});
    elsewhere = ListedCampaign("Elsewhere");
    CHECK(elsewhere.Stage == MCPackageStage::Downloading);
    CHECK_EQ(elsewhere.Rest(), std::string("19 missions · Downloading: 52.0 of 128.0 MB"));
    CHECK_EQ(elsewhere.Say, std::string("Downloading: 52.0 of 128.0 MB."));
    CHECK(elsewhere.Meter > 0.4);
    CHECK(elsewhere.Meter < 0.41);

    other.Stopped = true;
    standIn.Set({other, got});
    elsewhere = ListedCampaign("Elsewhere");
    CHECK(elsewhere.Stage == MCPackageStage::Stopped);
    CHECK_EQ(elsewhere.Rest(), std::string("19 missions · Stopped at 52.0 of 128.0 MB"));
    CHECK_EQ(elsewhere.Say, std::string("The download stopped at 52.0 of 128.0 MB."));

    other.Stage = MCStage::Failed;
    other.Failure = MCUpdateWork::MCFailureKind::DiskFull;
    other.NeededBytes = OtherBytes;
    other.FreeBytes = 40'000'000;
    standIn.Set({other, got});
    elsewhere = ListedCampaign("Elsewhere");
    CHECK(elsewhere.Stage == MCPackageStage::Failed);
    CHECK_EQ(elsewhere.Say, std::string("Not enough space: 128.0 MB needed, 40.0 MB free."));
    CHECK(elsewhere.SayFailed);
    CHECK_EQ(elsewhere.Meter, -1.0);

    // Chosen, its download not begun (a GET behind an update's work, a package an update queued for every copy):
    // waiting, never GET again; the update's work it waits for, else that it downloads next.
    other.Stage = MCStage::None;
    other.Stopped = false;
    other.Failure = MCUpdateWork::MCFailureKind::Other;
    other.Hold = MCUpdater::MCHdHold::UpdateDownloading;
    standIn.Set({other, got});
    elsewhere = ListedCampaign("Elsewhere");
    CHECK(elsewhere.Stage == MCPackageStage::Waiting);
    CHECK_EQ(elsewhere.Rest(), std::string("19 missions · Waiting to download"));
    CHECK_EQ(elsewhere.Say, std::string("Waiting for the update to download."));
    CHECK(!elsewhere.SayFailed);
    CHECK_EQ(elsewhere.Meter, -1.0);

    other.Hold = MCUpdater::MCHdHold::None;
    standIn.Set({other, got});
    elsewhere = ListedCampaign("Elsewhere");
    CHECK(elsewhere.Stage == MCPackageStage::Waiting);
    CHECK_EQ(elsewhere.Say, std::string("It downloads next."));

    // Not chosen (never got, or REMOVE made): GET, its size to download.
    other.Chosen = false;
    standIn.Set({other, got});
    elsewhere = ListedCampaign("Elsewhere");
    CHECK(elsewhere.Stage == MCPackageStage::NotGot);
    CHECK_EQ(elsewhere.Line(), std::format("Someone · 19 missions · {} to download", otherSize));

    // REMOVE on the package in play, its campaign held: the game's own data first, none held. The picture the release
    // ships is its own data's, whatever plays.
    REQUIRE(MCFanCampaign::Change(std::string(Id)));
    CHECK_EQ(ListedCampaign("Elsewhere").Picture, std::string(ShippedSource));
    MCFanCampaign::Hold();
    MCMainMenuModel::RemovePackage(std::string(Id));
    CHECK(!MCFanCampaign::InPlay().has_value());
    CHECK(!MCFanCampaign::Held().has_value());
}

namespace
{
    /// <summary>
    /// A package over two others (SPEC-campaigns.md's "Over other packages", as LosTech 0.9 sits on Darkest Hours and
    /// Prometheus): the packages it sits on, bottom first, and it.
    /// </summary>
    constexpr std::string_view BottomId = "bottom-pack";
    constexpr std::string_view TopId = "top-pack";
    constexpr std::string_view OverId = "over-pack";

    /// <summary>The package <paramref name="id"/>'s folder in <paramref name="install"/>.</summary>
    std::filesystem::path PackageIn(const std::filesystem::path& install, std::string_view id)
    {
        return install / MCFileSystem::FromUtf8(MCFanCampaign::Folder) / MCFileSystem::FromUtf8(id);
    }

    /// <summary>
    /// The over package's campaign.json, naming a campaign, with <paramref name="over"/> as its "over" (JSON; empty: none).
    /// </summary>
    void WriteOverManifest(const std::filesystem::path& install, std::string_view over)
    {
        WriteManifest(install, OverId,
                      std::format(R"j({{"id": "{}", "name": "Over Pack 0.9", "version": "0.9",{}
                                   "campaigns": [{{"slot": "original", "name": "Rearmed"}}]}})j",
                                  OverId, over.empty() ? std::string() : std::format(R"j( "over": {},)j", over)));
    }

    /// <summary>
    /// Three packages in <paramref name="install"/>'s Campaigns\: the bottom base and the top base, each over the
    /// install, and the over package on both. Loose files: the install's loose.fit under the bottom base's, the install's
    /// archived campaign under both bases', the top's over the bottom's, the install's start under the top base's and the
    /// package's; one file each that only one has. Archives: the bottom base's BOTTOM.FST and ART.FST, the top base's
    /// ART.FST (over the bottom base's and the install's), the package's 00_OVER.FST.
    /// </summary>
    void WritePackagesOver(const std::filesystem::path& install)
    {
        const std::filesystem::path bottom = PackageIn(install, BottomId);
        WriteManifest(install, BottomId, R"j({"id": "bottom-pack", "name": "Bottom Pack",
            "campaigns": [{"slot": "original", "name": "Bottom"}]})j");
        Write(bottom / "data" / "missions" / "loose.fit", "the bottom base's loose");
        Write(bottom / "data" / "missions" / "mechcmdr1.fit", "the bottom base's campaign");
        Write(bottom / "data" / "missions" / "bottom.fit", "only the bottom base's");
        Write(SaveFolderIn(bottom) / "bottom.sav", "a save in the bottom base");
        WriteArchive(bottom / "ART.FST", {{"data\\art\\a.tga", "the bottom base's ART.FST"}});
        WriteArchive(bottom / "BOTTOM.FST",
                     {{"data\\art\\b.tga", "the bottom base's b"}, {"data\\art\\d.tga", "the bottom base's d"}});

        const std::filesystem::path top = PackageIn(install, TopId);
        WriteManifest(install, TopId, R"j({"id": "top-pack", "name": "Top Pack",
            "campaigns": [{"slot": "expansion", "name": "Top"}]})j");
        Write(top / "data" / "missions" / "mechcmdr1.fit", "the top base's campaign");
        Write(top / "data" / "missions" / "top.fit", "only the top base's");
        Write(top / "data" / "savegame" / "start0.pkk", "the top base's start");
        WriteArchive(top / "ART.FST",
                     {{"data\\art\\a.tga", "the top base's ART.FST"}, {"data\\art\\c.tga", "the top base's c"}});

        const std::filesystem::path over = PackageIn(install, OverId);
        WriteOverManifest(install, R"(["bottom-pack", "top-pack"])");
        Write(over / "data" / "savegame" / "start0.pkk", "the package's start");
        Write(over / "data" / "missions" / "over.fit", "only the package's");
        WriteArchive(over / "00_OVER.FST", {{"data\\art\\d.tga", "the package's d"}});
    }

    /// <summary>Where package <paramref name="id"/>'s writes go: the user folder's Campaigns\&lt;id&gt;.</summary>
    std::filesystem::path WritesOf(const MCCampaignFolders& folders, std::string_view id)
    {
        return folders.User.Path() / MCFileSystem::FromUtf8(MCFanCampaign::Folder) / MCFileSystem::FromUtf8(id);
    }

    /// <summary>The ids of <paramref name="packages"/>, in their order.</summary>
    std::vector<std::string> IdsOf(const std::vector<MCFanCampaign::MCPackage>& packages)
    {
        std::vector<std::string> ids;

        for (const MCFanCampaign::MCPackage& package : packages)
        {
            ids.push_back(package.Id);
        }

        return ids;
    }
}

/// <summary>
/// SPEC-campaigns.md's "Over other packages": a package whose "over" names others (bottom first) plays through them: a
/// file is its own, else the top base's, else the bottom base's, else the install's; the archives of all list together
/// in name order, a name kept by the upper one (the top base's ART.FST in place of the bottom base's and the install's);
/// its writes and saves are its own, a base's never read; read without playing it, it's the same.
/// </summary>
TEST_CASE("fan campaign: a package over other packages plays through them, its writes its own")
{
    const MCCampaignFolders folders("over");
    const std::filesystem::path install = folders.Install.Path();
    WritePackagesOver(install);
    const std::filesystem::path package = PackageIn(install, OverId);
    const std::filesystem::path top = PackageIn(install, TopId);
    const std::filesystem::path bottom = PackageIn(install, BottomId);
    const std::filesystem::path writes = WritesOf(folders, OverId);

    // Found: its bases' ids as its campaign.json names them, their folders top first.
    const auto found = MCFanCampaign::Find(install, folders.User.Path(), OverId);
    REQUIRE(found.has_value());
    CHECK((found->Over == std::vector<std::string>{std::string(BottomId), std::string(TopId)}));
    CHECK((found->Bases == std::vector<std::filesystem::path>{top, bottom}));

    // Installed: all three, the package's "over" with it.
    const std::vector<MCFanCampaign::MCPackage> installed = MCFanCampaign::Installed(install);
    REQUIRE(
        (IdsOf(installed) == std::vector<std::string>{std::string(BottomId), std::string(OverId), std::string(TopId)}));
    CHECK(installed[1].Over == found->Over);
    CHECK(installed[0].Over.empty());

    // A base's own writes and saves, never read in the package's campaign.
    Write(WritesOf(folders, TopId) / "data" / "missions" / "top.fit", "the top base's own write");
    Write(SaveFolderIn(WritesOf(folders, TopId)) / "top.sav", "the top base's save");
    Write(SaveFolderIn(writes) / "over.sav", "the package's save");
    const std::map<std::string, std::string> installBefore = FolderContents(install);

    const MCCampaignFiles files(folders, false);
    REQUIRE(MCFanCampaign::Change(std::string(OverId)));
    CHECK(MCFileSystem::CampaignRoot() == package);
    CHECK((std::vector<std::filesystem::path>(MCFileSystem::CampaignBaseRoots().begin(),
                                              MCFileSystem::CampaignBaseRoots().end()) ==
           std::vector<std::filesystem::path>{top, bottom}));
    CHECK(MCFileSystem::CampaignWriteRoot() == writes);

    // Loose: the package's, then the top base's, the bottom base's, the install's.
    CHECK(GameFile(StartFile) == "the package's start");
    CHECK(GameFile(CampaignMaster) == "the top base's campaign");
    CHECK(GameFile(LooseFile) == "the bottom base's loose");
    CHECK(GameFile("data\\missions\\over.fit") == "only the package's");
    CHECK(GameFile("data\\missions\\top.fit") == "only the top base's");
    CHECK(GameFile("data\\missions\\bottom.fit") == "only the bottom base's");
    CHECK(GameFile("system.cfg") == "the install's system");
    CHECK((MCFileSystem::FindFiles("data\\missions\\*.fit") ==
           std::vector<std::string>{"bottom.fit", "loose.fit", "mechcmdr1.fit", "over.fit", "top.fit"}));

    // The archives in name order, the top base's ART.FST in place of the bottom base's and the install's.
    CHECK((MCFileSystem::FindFiles("*.fst") ==
           std::vector<std::string>{"00_OVER.FST", "ART.FST", "BOTTOM.FST", "MISSION.FST"}));
    CHECK(IsFile(MCFileSystem::Resolve("ART.FST"), top / "ART.FST"));
    CHECK(GameFile("data\\art\\a.tga") == "the top base's ART.FST");
    CHECK(GameFile("data\\art\\b.tga") == "the bottom base's b");
    CHECK(GameFile("data\\art\\c.tga") == "the top base's c");
    CHECK(GameFile("data\\art\\d.tga") == "the package's d");
    CHECK(GameFile(GameSystem) == "the install's game system");

    // Its saves its own: not a base's (in its package or its writes), nor the install's.
    const std::string saves = std::format("{}*.sav", SavePath);
    CHECK((MCFileSystem::FindFiles(saves) == std::vector<std::string>{"over.sav"}));

    // Its writes in its own folder: a base's file readied for update copied there from the base.
    const std::filesystem::path updated = MCFileSystem::ResolveWrite("data\\missions\\bottom.fit", true);
    CHECK(IsFile(updated, writes / "data" / "missions" / "bottom.fit"));
    CHECK(Read(updated) == "only the bottom base's");
    CHECK(MCFileSystem::ResolveWrite(CampaignMaster, true) == writes / "data" / "missions" / "mechcmdr1.fit");
    CHECK(Read(writes / "data" / "missions" / "mechcmdr1.fit") == "the top base's campaign");
    CHECK(!MCFileSystem::RemoveFile("BOTTOM.FST"));
    CHECK(MCFileSystem::Exists("BOTTOM.FST"));
    CHECK(FolderContents(install) == installBefore);
    CHECK(!std::filesystem::exists(WritesOf(folders, TopId) / "data" / "missions" / "mechcmdr1.fit"));

    // Read without playing it: the same, through its bases.
    REQUIRE(MCFanCampaign::Change(std::nullopt));
    const auto text = [](const std::optional<std::vector<uint8_t>>& bytes)
    { return bytes.has_value() ? std::optional(std::string(bytes->begin(), bytes->end())) : std::nullopt; };
    MCFanCampaign::MCReader reader{std::string(OverId)};
    CHECK(text(reader.Read("data\\missions\\top.fit")) == "only the top base's");
    CHECK(text(reader.Read(LooseFile)) == "the bottom base's loose");
    CHECK(text(reader.Read("data\\art\\a.tga")) == "the top base's ART.FST");
    CHECK(text(reader.Read("data\\art\\b.tga")) == "the bottom base's b");
    CHECK(text(reader.Read("data\\art\\d.tga")) == "the package's d");
    REQUIRE_EQ(reader.FindFileSources(saves).size(), size_t{1});
    CHECK_EQ(reader.FindFileSources(saves).front().Name, std::string("over.sav"));
}

/// <summary>
/// A package over others plays only while the game folder has them all, as packages over the install: one whose "over"
/// isn't a list of ids, names an unknown package, a folder without a campaign.json, itself, a package twice or a package
/// over others itself (one level only) isn't found nor installed, its bases still are; an empty "over" is over the
/// install. Played once, then a base removed: it's known as removed, its saves kept, and the data doesn't change to it.
/// </summary>
TEST_CASE("fan campaign: a package over a missing or refused package doesn't play")
{
    const MCCampaignFolders folders("over-refused");
    const std::filesystem::path install = folders.Install.Path();
    const std::filesystem::path user = folders.User.Path();
    WritePackagesOver(install);
    Write(PackageIn(install, "bare-pack") / "ART.FST", "a folder without a campaign.json");
    const std::vector<std::string> bases{std::string(BottomId), std::string(TopId)};

    for (const std::string_view over :
         {R"("bottom-pack")", R"([7])", R"(["Bottom Pack"])", R"(["bottom-pack", "absent-pack"])", R"(["bare-pack"])",
          R"(["over-pack"])", R"(["bottom-pack", "top-pack", "bottom-pack"])", "null", "{}"})
    {
        MCTest::Scope scope(over);
        WriteOverManifest(install, over);
        CHECK(!MCFanCampaign::Find(install, user, OverId).has_value());
        CHECK(!MCFanCampaign::Choose(install, user, OverId).has_value());
        CHECK(IdsOf(MCFanCampaign::Installed(install)) == bases);
    }

    // An empty "over", or none: over the install.
    for (const std::string_view over : {"[]", ""})
    {
        MCTest::Scope scope(over);
        WriteOverManifest(install, over);
        const auto found = MCFanCampaign::Find(install, user, OverId);
        REQUIRE(found.has_value());
        CHECK(found->Over.empty());
        CHECK(found->Bases.empty());
        CHECK(IdsOf(MCFanCampaign::Installed(install)).size() == bases.size() + 1);
    }

    // A base over another itself: refused (one level only), that base still playing over its own.
    WriteOverManifest(install, R"(["bottom-pack", "top-pack"])");
    WriteManifest(install, TopId, R"j({"id": "top-pack", "name": "Top Pack", "over": ["bottom-pack"],
        "campaigns": [{"slot": "expansion", "name": "Top"}]})j");
    CHECK(!MCFanCampaign::Find(install, user, OverId).has_value());
    const std::vector<MCFanCampaign::MCPackage> oneLevel = MCFanCampaign::Installed(install);
    REQUIRE(IdsOf(oneLevel) == bases);
    CHECK(oneLevel[1].Over == std::vector<std::string>{std::string(BottomId)});

    // Played once (its record kept), then its top base removed: known as removed, the data never changed to it.
    WriteManifest(install, TopId, R"j({"id": "top-pack", "name": "Top Pack",
        "campaigns": [{"slot": "expansion", "name": "Top"}]})j");
    Write(SaveFolderIn(WritesOf(folders, OverId)) / "over.sav", "the package's save");
    const MCCampaignFiles files(folders, false);
    REQUIRE(MCFanCampaign::Change(std::string(OverId)));
    REQUIRE(MCFanCampaign::Change(std::nullopt));
    std::filesystem::rename(PackageIn(install, TopId), install / "removed-top");

    CHECK(!MCFanCampaign::Find(install, user, OverId).has_value());
    CHECK(IdsOf(MCFanCampaign::Installed(install)) == std::vector<std::string>{std::string(BottomId)});
    const std::vector<MCFanCampaign::MCPackage> known = MCFanCampaign::Known(install, user);
    const auto over = std::ranges::find(known, OverId, &MCFanCampaign::MCPackage::Id);
    REQUIRE(over != known.end());
    CHECK(over->Removed);
    CHECK(!MCFanCampaign::Change(std::string(OverId)));
    CHECK(!MCFanCampaign::InPlayId().has_value());

    MCSaves& saves = MCSaves::Game();
    saves.Refresh();
    const MCOptionalRef<const MCSaves::MCSave> kept = saves.Find("over", std::string(OverId));
    REQUIRE(kept.has_value());
    CHECK(kept->get().Removed);
}
