#include "stdafx.h"

// Port-only (Linux): the AppImage that replaces itself (MCAppImage.h, MCAppImageBackend.h), a small script standing in
// for it: which file it is, the try of a new one, the rename, the updater's steps through INSTALL and RESTART, and the
// game starting again as the new file. Windows' builds have nothing of it; the Mac's have it in the tests alone. What only
// Linux has (an AppImage mounted, a program held open for writing, close_range) is the packed AppImage's test's.
#ifndef _WIN32

#include "../MCAppImage.h"
#include "../MCAppImageBackend.h"
#include "MCContentFixture.h"
#include "MCCrashDisk.h"
#include "MCFakeUpdaterBackend.h"
#include "MCTest.h"
#include "MCTestVariable.h"
#include "logistics/MCUpdateModel.h"
#include "logistics/MCUpdateScreen.h"
#include "main/MCUpdater.h"
#include "update/MCContentUpdater.h"
#include "update/MCUpdateLock.h"

#include <cerrno>
#include <csignal>
#include <fcntl.h>
#include <sys/wait.h>
#include <thread>
#include <unistd.h>

namespace
{
    using namespace MCContentFixture;
    using namespace std::chrono_literals;
    using MCAppImage::MCThere;
    using MCAppImage::MCTried;
    using MCTestUpdater::FramesUntil;
    using MCUpdater::MCAnswer;
    using MCUpdater::MCStage;

    constexpr std::string_view Group = "mc_appimage_tests";
    using MCReleaseFile::LinuxPlatform;
    constexpr std::string_view AppImageName = "Redux HD.AppImage";
    constexpr std::string_view ProgramsAddress = "https://example.test/linux";
    constexpr uint64_t OldBuild = 500;
    constexpr uint64_t NewBuild = 600;
    constexpr uint64_t NewerBuild = 610;
    constexpr std::string_view RunningShown = "0.2.1 (500)";
    constexpr std::string_view NewVersion = "0.2.2";
    constexpr std::string_view InText = "Version 0.2.2 is in. Restart to play it.";
    constexpr std::string_view RefusedText =
        "The update failed: Version 0.2.2 doesn't run on this Linux. You can still play 0.2.1.";
    constexpr std::string_view WaitingText = "Waiting for another download to finish.";
    constexpr std::string_view MovedText =
        "The update failed: Redux HD's file has moved. Start the game again to update it.";

    /// <summary>The AppImage's permissions: its owner's alone, so the new one's are seen to be the same.</summary>
    constexpr std::filesystem::perms OwnersOwn = std::filesystem::perms::owner_all;

    /// <summary>Waits for a program that hangs, short enough for a test and long enough for a script to begin.</summary>
    constexpr MCAppImage::MCWaits ShortWaits{.Answer = 2s, .End = 200ms, .Busy = 200ms};

    /// <summary>
    /// A script in place of the AppImage of <paramref name="build"/>: it does <paramref name="first"/>, then says its
    /// build when it's tried.
    /// </summary>
    std::string Script(uint64_t build, std::string_view first = {})
    {
        return std::format("#!/bin/sh\n{}\nif [ \"$1\" = \"{}\" ]; then echo {}; fi\n", first, MCAppImage::StartsSwitch,
                           build);
    }

    /// <summary>A script that says nothing, won't end when told to, and has started another that won't either.</summary>
    std::string HangingScript(const std::filesystem::path& numbers)
    {
        return Script(NewBuild, std::format("trap '' TERM\nsleep 100 &\necho \"$$ $!\" > '{}'\nwait\nsleep 100",
                                            numbers.string()));
    }

    /// <summary>Whether process <paramref name="id"/> is gone, given a moment for the system to clear one orphaned.</summary>
    bool Gone(pid_t id)
    {
        for (const auto until = std::chrono::steady_clock::now() + 5s; std::chrono::steady_clock::now() < until;)
        {
            if (kill(id, 0) != 0 && errno == ESRCH)
            {
                return true;
            }

            std::this_thread::sleep_for(10ms);
        }

        return false;
    }

    /// <summary>The two scripts a hanging one was, by the numbers it wrote.</summary>
    std::array<pid_t, 2> Numbers(const std::filesystem::path& numbers)
    {
        std::istringstream words(Read(numbers));
        std::array<pid_t, 2> ids{};
        words >> ids[0] >> ids[1];
        REQUIRE(ids[0] > 0);
        REQUIRE(ids[1] > 0);
        return ids;
    }

    /// <summary>An AppImage in a folder of its own, of the running build, and the program that's to replace it.</summary>
    struct MCInstall
    {
        explicit MCInstall(std::string_view name) : Folder(Group, std::string(name) + "-app")
        {
            Write(Path(), Script(OldBuild));
            std::filesystem::permissions(Path(), OwnersOwn);
        }

        std::filesystem::path Path() const { return std::filesystem::canonical(Folder.Path()) / AppImageName; }

        /// <summary>The file as noted at a start, unpacked (as the Mac's always is).</summary>
        MCAppImage::MCFile File() const
        {
            const auto at = MakeDisk()->Stat(Path());
            return {.Path = Path(), .Size = at.Size, .Written = at.Written, .Unpacked = true};
        }

        /// <summary>The names beside the AppImage, itself among them.</summary>
        std::set<std::string> Names() const
        {
            std::set<std::string> names;

            for (const auto& entry : std::filesystem::directory_iterator(Folder.Path()))
            {
                names.insert(entry.path().filename().string());
            }

            return names;
        }

        MCScratchFolder Folder;
    };

    MCAppImage::MCNew Named(uint64_t build, std::string_view bytes)
    {
        return {.Build = build, .Size = bytes.size(), .Sha256 = MCSha256::Of(bytes)};
    }

    /// <summary>Release 2 with a Linux program, hosted, and the AppImage that plays the copy of release 1.</summary>
    struct MCHostedAppImage : MCRelease
    {
        explicit MCHostedAppImage(std::string_view name)
            : MCRelease(Group, name)
            , User(Group, std::string(name) + "-user")
            , Install(name)
            , ListText(MCContentList::Write(List))
        {
            HostTheRest();
            Publish(Script(NewBuild));
        }

        /// <summary>
        /// release.json at <paramref name="issue"/>, its Linux program <paramref name="bytes"/> for <paramref
        /// name="build"/>, by <paramref name="hash"/> (none: its own); <paramref name="forced"/>, no copy may stay below it.
        /// </summary>
        void Publish(std::string_view bytes, uint64_t issue = 1, uint64_t build = NewBuild, bool forced = false,
                     std::optional<MCSha256::MCDigest> hash = std::nullopt) const
        {
            const std::string name = std::format("Redux-HD-{}.AppImage", build);
            Write(Host.Path() / "linux" / name, bytes);
            MCReleaseFile::MCRelease entry{.Number = 2,
                                           .Version = std::string(NewVersion),
                                           .Notes = "New missions.",
                                           .List = MCSha256::Of(ListText),
                                           .ListSize = ListText.size()};
            entry.Programs[std::string(LinuxPlatform)] = {.Build = build,
                                                          .Size = bytes.size(),
                                                          .Sha256 = hash.value_or(MCSha256::Of(bytes)),
                                                          .Url = std::format("{}/{}", ProgramsAddress, name)};
            MCReleaseFile::MCReleases releases{.Format = 1, .Issue = issue, .Current = entry};

            if (forced)
            {
                releases.Required = {.Release = 2, .Builds = {{std::string(LinuxPlatform), build}}};
            }

            Write(Host.Path() / "release.json",
                  ReleaseKey.Envelope(MCSignedFile::ReleaseType, MCReleaseFile::ReleasesPayload(releases)));
        }

        MCContentUpdater::MCSetup Setup() const
        {
            return {.GameFolder = Game.Path(),
                    .UserFolder = User.Path(),
                    .RootKeys = {Root.Public},
                    .Platform = std::string(LinuxPlatform),
                    .RunningBuild = OldBuild,
                    .RunningVersion = std::string(RunningShown)};
        }

        bool Armed() const { return MCContentSwap::Waiting(*MakeDisk(), Game.Path()) == true; }

        KeyPair Root{20};
        KeyPair ReleaseKey{21};
        MCScratchFolder User;
        MCInstall Install;
        std::string ListText;

    private:
        /// <summary>The list and the keys, hosted, and the copy's record of release 1.</summary>
        void HostTheRest()
        {
            Write(Host.Path() / "lists" / (MCSha256::Hex(MCSha256::Of(ListText)) + ".json"), ListText);
            Write(Host.Path() / "keys.json", KeyList(Root, 1, {ReleaseKey.Public}));
            Write(Game.Path() / "Redux update" / "installed.json", MCInstalled::Text(Installed));
        }
    };

    /// <summary>The updater as a start of the AppImage has it, for the test's length.</summary>
    class MCStart
    {
    public:
        explicit MCStart(const MCHostedAppImage& release, const MCAppImage::MCWaits& waits = {})
        {
            MCProgramDownload::MCSourceFor programs = [host = release.Host.Path(), log = Log](std::string_view folder)
                -> std::expected<std::unique_ptr<MCContentStage::MCSource>, std::string>
            {
                REQUIRE(folder == ProgramsAddress);
                log->Asked++;
                auto source = std::make_unique<MCFolderSource>(host / "linux");

                if (const auto cut = std::exchange(log->CutAfter, std::nullopt))
                {
                    source->CutAfter(*cut);
                }

                return source;
            };

            MCUpdater::SetBackend(MCAppImageBackend::Make(release.Install.File(), release.Game.Path(),
                                                          std::string(RunningShown), programs, waits));
            MCUpdater::SetContent(release.Setup(),
                                  [host = release.Host.Path()] { return std::make_unique<MCFolderSource>(host); });
            MCUpdater::SetQuit([log = Log] { log->Quits++; });
        }

        ~MCStart()
        {
            MCUpdater::PauseWork(false);
            MCUpdater::ClearContent();
            MCUpdater::SetBackend(nullptr);
            MCUpdater::SetQuit(nullptr);
        }

        MCStart(const MCStart&) = delete;
        MCStart& operator=(const MCStart&) = delete;

        struct MCLog
        {
            /// <summary>The program's downloads begun, the bytes the next is cut after, and the game's quits.</summary>
            std::atomic<int32_t> Asked = 0;
            std::optional<uint64_t> CutAfter;
            int32_t Quits = 0;
        };

        std::shared_ptr<MCLog> Log = std::make_shared<MCLog>();
    };

    MCStage Stage()
    {
        return MCUpdater::Status().Stage;
    }

    std::string PageText()
    {
        return MCUpdateScreen::StatusText(MCUpdater::Status(), RunningShown);
    }

    bool UntilDone()
    {
        return FramesUntil([] { return Stage() == MCStage::Ready || Stage() == MCStage::Failed; });
    }

    /// <summary>The start's check, then INSTALL at what it found.</summary>
    void FindAndInstall()
    {
        MCUpdater::CheckAtStart();
        REQUIRE(FramesUntil([] { return Stage() == MCStage::Found; }));
        MCUpdater::Answer(MCAnswer::Install);
    }

    /// <summary>The AppImage is the running build's, whole, with nothing of an update's beside it but its lock.</summary>
    void CheckIsOld(const MCHostedAppImage& release)
    {
        CHECK_EQ(Read(release.Install.Path()), Script(OldBuild));
        CHECK(release.Install.Names().size() <= 2);
        CHECK(!std::filesystem::exists(MCAppImage::PartPath(release.Install.File(), NewBuild)));
        CHECK(!release.Armed());
    }
}

TEST_CASE("AppImage: a copy updates the file APPIMAGE names, links resolved, only when it runs from it and can write "
          "beside it")
{
    const MCInstall install("running");
    const MCScratchFolder mount(Group, "running-mount");
    const MCScratchFolder elsewhere(Group, "running-elsewhere");
    const std::unique_ptr<MCUpdateDisk> disk = MakeDisk();
    const std::filesystem::path program = mount.Path() / "usr" / "bin" / "MCRedux";
    Write(program, "the game");
    const std::filesystem::path link = elsewhere.Path() / "link.AppImage";
    std::filesystem::create_symlink(install.Path(), link);

    {
        const MCVariable folder("APPDIR", mount.Path().string());
        const MCVariable file("APPIMAGE", link.string());
        const auto running = MCAppImage::Running(*disk, program);
        REQUIRE(running.has_value());
        CHECK(running->Path == install.Path());
        CHECK_EQ(running->Size, uint64_t{Script(OldBuild).size()});
        CHECK(MCAppImage::There(*disk, *running, Named(NewBuild, "new")) == MCThere::Started);

        // A launcher that is an AppImage hands its own name down: it would be the launcher that's replaced.
        CHECK(!MCAppImage::Running(*disk, elsewhere.Path()).has_value());
        CHECK(!MCAppImage::Of(*disk, elsewhere.Path()).has_value());

        std::filesystem::permissions(install.Folder.Path(),
                                     std::filesystem::perms::owner_read | std::filesystem::perms::owner_exec);
        CHECK(!MCAppImage::Running(*disk, program).has_value());
        // No update goes in there, but RESTART still starts that file.
        const auto kept = MCAppImage::Of(*disk, program);
        std::filesystem::permissions(install.Folder.Path(), OwnersOwn);
        REQUIRE(kept.has_value());
        CHECK(kept->Path == install.Path());
        CHECK(kept->Unpacked);
        // The program's folder, as the game's search asks.
        CHECK(MCAppImage::Of(*disk, program.parent_path() / "").has_value());
    }

    {
        const MCVariable folder("APPDIR", mount.Path().string());
        const MCVariable file("APPIMAGE", (elsewhere.Path() / "gone.AppImage").string());
        CHECK(!MCAppImage::Running(*disk, program).has_value());
    }

    const MCVariable folder("APPDIR", std::nullopt);
    const MCVariable file("APPIMAGE", std::nullopt);
    CHECK(!MCAppImage::Running(*disk, program).has_value());
}

TEST_CASE("AppImage: a new file is tried as the old one runs: its permissions, no helper's variables, unpacked when "
          "the old one was")
{
    const MCInstall install("try");
    const MCVariable target("TARGET_APPIMAGE", install.Path().string());
    const MCVariable launcher("APPIMAGELAUNCHER_DISABLE", std::nullopt);
    const std::filesystem::path part = MCAppImage::PartPath(install.File(), NewBuild);
    const std::filesystem::path seen = install.Folder.Path() / "seen";
    Write(part, Script(NewBuild, std::format("echo \"$#:${{TARGET_APPIMAGE-none}}:$APPIMAGELAUNCHER_DISABLE:"
                                             "$APPIMAGE_EXTRACT_AND_RUN\" > '{}'\necho first words",
                                             seen.string())));
    CHECK(MCAppImage::Try(part, install.File(), NewBuild, {}, {}) == MCTried::Starts);
    CHECK_EQ(Read(seen), std::string("1:none:1:1\n"));
    CHECK(std::filesystem::status(part).permissions() == OwnersOwn);

    // Mounted, the new one mounts too.
    MCAppImage::MCFile mounted = install.File();
    mounted.Unpacked = false;
    const MCVariable unpack("APPIMAGE_EXTRACT_AND_RUN", std::nullopt);
    CHECK(MCAppImage::Try(part, mounted, NewBuild, {}, {}) == MCTried::Starts);
    CHECK_EQ(Read(seen), std::string("1:none:1:\n"));
    CHECK_EQ(MCAppImage::StartsText(NewBuild), std::string("600\n"));
}

TEST_CASE("AppImage: a new file that isn't a program, fails, or is another build is refused; one that hangs is ended "
          "with what it started, as it is when the game quits")
{
    const MCInstall install("refused");
    const std::filesystem::path part = MCAppImage::PartPath(install.File(), NewBuild);
    const std::filesystem::path numbers = install.Folder.Path() / "numbers";

    for (const std::string& bytes : {std::string("\x7f"
                                                 "ELF cut short"),
                                     Script(NewBuild, "exit 1"), Script(NewBuild, "kill -9 $$"), Script(OldBuild),
                                     Script(NewBuild, "exit 0"), std::string("#!/nowhere/at/all\n")})
    {
        Write(part, bytes);
        CHECK(MCAppImage::Try(part, install.File(), NewBuild, ShortWaits, {}) == MCTried::Refused);
    }

    Write(part, HangingScript(numbers));
    CHECK(MCAppImage::Try(part, install.File(), NewBuild, ShortWaits, {}) == MCTried::Refused);

    for (const pid_t id : Numbers(numbers))
    {
        CHECK(Gone(id));
    }

    // The game quits meanwhile: at once, whatever time the try had left.
    std::filesystem::remove(numbers);
    std::stop_source quitting;
    const std::jthread player(
        [&]
        {
            while (!std::filesystem::exists(numbers) || std::filesystem::file_size(numbers) == 0)
            {
                std::this_thread::sleep_for(10ms);
            }

            quitting.request_stop();
        });
    const auto start = std::chrono::steady_clock::now();
    CHECK(MCAppImage::Try(part, install.File(), NewBuild, {.Answer = 60s, .End = 200ms}, quitting.get_token()) ==
          MCTried::Stopped);
    CHECK(std::chrono::steady_clock::now() - start < 30s);

    for (const pid_t id : Numbers(numbers))
    {
        CHECK(Gone(id));
    }
}

TEST_CASE("AppImage: the machine stopping at any step of the rename leaves the AppImage the old one or the new, whole; "
          "once it's said to be in, the new")
{
    const MCAppImage::MCFile file{.Path = "/apps/Redux HD.AppImage", .Size = 3, .Written = 7};
    const std::string next = "the new program, longer than the old";
    const MCAppImage::MCNew wanted = Named(NewBuild, next);
    const std::string part = MCAppImage::PartPath(file, NewBuild).generic_string();
    const MCCrashDisk::MCFiles files = {{file.Path.generic_string(), {"old", 7}}, {part, {next, 9}}};
    // What the cache holds is written in part, or whole, in any order.
    constexpr size_t Subsets = 8;
    bool finished = false;
    int stops = 0;

    for (int step = 0; !finished; ++step)
    {
        for (size_t subset = 0; subset < Subsets; ++subset)
        {
            MCCrashDisk disk(files);
            disk.Unflushed(part);
            disk.CutAt(step);
            bool in = false;

            try
            {
                in = MCAppImage::PutInPlace(disk, file, wanted).has_value();
                finished = true;
            }
            catch (const MCPowerCut&)
            {
                stops++;
            }

            CHECK_EQ(in, finished);
            disk.Cut([&](size_t change) { return ((subset >> change) & 1) != 0; });
            const auto after = disk.Files().find(file.Path.generic_string());
            REQUIRE(after != disk.Files().end());
            CHECK(after->second.Bytes == next || (!in && after->second.Bytes == "old"));
        }
    }

    CHECK(stops > 0);
}

TEST_CASE("AppImage: a rename that fails, a folder that can't be flushed or a download changed since it was checked is "
          "no update; a file that isn't the one started from is never replaced")
{
    const MCAppImage::MCFile file{.Path = "/apps/Redux HD.AppImage", .Size = 3, .Written = 7};
    const std::string app = file.Path.generic_string();
    const std::string next = "the new program";
    const MCAppImage::MCNew wanted = Named(NewBuild, next);
    const std::string part = MCAppImage::PartPath(file, NewBuild).generic_string();
    const MCCrashDisk::MCFiles files = {{app, {"old", 7}}, {part, {next, 9}}};

    MCCrashDisk held(files);
    held.HoldOpen(app);
    CHECK(!MCAppImage::PutInPlace(held, file, wanted).has_value());
    CHECK_EQ(held.Files().at(app).Bytes, std::string("old"));

    MCCrashDisk unflushed(files);
    unflushed.FailFlushAfterMoveTo(app);
    CHECK(!MCAppImage::PutInPlace(unflushed, file, wanted).has_value());

    MCCrashDisk changed({{app, {"old", 7}}, {part, {"the new progran", 9}}});
    CHECK(!MCAppImage::PutInPlace(changed, file, wanted).has_value());
    CHECK_EQ(changed.Files().at(app).Bytes, std::string("old"));
    CHECK(!changed.Files().contains(part));

    // Another build there, newer maybe; the same one put in by another copy; and none.
    MCCrashDisk other({{app, {"a newer one", 8}}, {part, {next, 9}}});
    const auto refused = MCAppImage::PutInPlace(other, file, wanted);
    REQUIRE(!refused.has_value());
    CHECK_EQ(refused.error(), std::string(MCAppImage::MovedText));
    CHECK_EQ(other.Files().at(app).Bytes, std::string("a newer one"));

    MCCrashDisk already({{app, {next, 8}}});
    CHECK(MCAppImage::PutInPlace(already, file, wanted).has_value());

    MCCrashDisk moved({{part, {next, 9}}});
    CHECK(!MCAppImage::PutInPlace(moved, file, wanted).has_value());
    CHECK(!moved.Files().contains(app));

    MCCrashDisk linked(files);
    linked.MakeLink(app);
    CHECK(!MCAppImage::PutInPlace(linked, file, wanted).has_value());
}

TEST_CASE(
    "AppImage: INSTALL downloads the new file beside the old, tries it and puts it in its place before the game's "
    "files are armed; RESTART quits the game to start it again")
{
    MCHostedAppImage release("install");
    const std::filesystem::path older = MCAppImage::PartPath(release.Install.File(), OldBuild + 1);
    const std::filesystem::path notOurs = release.Install.Folder.Path() / ".Redux HD.AppImage.notes.part";
    Write(older, "an older build, cut off");
    Write(notOurs, "the player's own");
    const std::string program = Script(NewBuild, std::format("cat '{}' > '{}'", release.Install.Path().string(),
                                                             (release.User.Path() / "seen").string()));
    release.Publish(program);
    const MCStart start(release);
    MCUpdater::CheckAtStart();
    REQUIRE(FramesUntil([] { return Stage() == MCStage::Found; }));
    CHECK_EQ(MCUpdater::Status().Version, std::string("0.2.2 (600)"));
    CHECK_EQ(MCUpdater::Status().Expected, release.Plan().DownloadBytes + program.size());

    MCUpdater::Answer(MCAnswer::Install);
    REQUIRE(UntilDone());
    CHECK_EQ(PageText(), std::string(InText));
    // The old one was still in its place as the new one was tried.
    CHECK_EQ(Read(release.User.Path() / "seen"), Script(OldBuild));
    CHECK_EQ(Read(release.Install.Path()), program);
    CHECK(std::filesystem::status(release.Install.Path()).permissions() == OwnersOwn);
    CHECK(release.Armed());
    CHECK((release.Install.Names() ==
           std::set<std::string>{std::string(AppImageName), ".Redux HD.AppImage.lock", notOurs.filename().string()}));

    MCUpdater::Answer(MCAnswer::Install);
    CHECK(Stage() == MCStage::Installing);
    CHECK_EQ(start.Log->Quits, 1);
    CHECK(MCUpdater::RestartWanted());
}

TEST_CASE("AppImage: a download cut off goes on from where it was; one that isn't release.json's is dropped, the old "
          "file whole")
{
    MCHostedAppImage release("cut");
    const std::string program = Script(NewBuild) + std::string(3 * SendBytes, '#');
    release.Publish(program);
    const std::filesystem::path part = MCAppImage::PartPath(release.Install.File(), NewBuild);

    {
        const MCStart start(release);
        start.Log->CutAfter = SendBytes;
        FindAndInstall();
        REQUIRE(UntilDone());
        CHECK(Stage() == MCStage::Failed);
        CHECK_EQ(std::filesystem::file_size(part), uint64_t{SendBytes});
        CHECK_EQ(Read(release.Install.Path()), Script(OldBuild));
        CHECK(!release.Armed());

        MCUpdater::Answer(MCAnswer::Install);
        REQUIRE(UntilDone());
        CHECK(Stage() == MCStage::Ready);
        CHECK_EQ(Read(release.Install.Path()), program);
    }

    MCHostedAppImage damaged("damaged");
    damaged.Publish(Script(NewBuild), 1, NewBuild, false, MCSha256::Of("another"));
    const MCStart start(damaged);
    FindAndInstall();
    REQUIRE(UntilDone());
    CHECK(Stage() == MCStage::Failed);
    CHECK(MCUpdater::Status().Error.find("isn't the one release.json names") != std::string::npos);
    CheckIsOld(damaged);
}

TEST_CASE("AppImage: a new version that doesn't run here leaves the old one playing; it isn't fetched again by itself, "
          "but INSTALL tries it again, and a later one comes by itself")
{
    MCHostedAppImage release("wont-run");
    release.Publish(Script(OldBuild), 1, NewBuild, true);

    {
        const MCStart start(release);
        MCUpdater::CheckAtStart();
        REQUIRE(UntilDone());
        CHECK(Stage() == MCStage::Failed);
        CHECK_EQ(PageText(), std::string(RefusedText));
        CheckIsOld(release);
    }

    {
        const MCStart start(release);
        MCUpdater::CheckAtStart();
        REQUIRE(FramesUntil([] { return Stage() != MCStage::None; }));
        CHECK(Stage() == MCStage::Found);
        CHECK_EQ(start.Log->Asked.load(), 0);

        MCUpdater::Answer(MCAnswer::Install);
        REQUIRE(UntilDone());
        CHECK(Stage() == MCStage::Failed);
        CHECK_EQ(start.Log->Asked.load(), 1);
        CheckIsOld(release);
    }

    release.Publish(Script(NewerBuild), 2, NewerBuild, true);
    const MCStart start(release);
    MCUpdater::CheckAtStart();
    REQUIRE(UntilDone());
    CHECK(Stage() == MCStage::Ready);
    CHECK_EQ(Read(release.Install.Path()), Script(NewerBuild));
    CHECK(!std::filesystem::exists(release.Game.Path() / MCAppImageBackend::RefusedFile));
}

TEST_CASE("AppImage: the game quitting while the new version hangs ends it, and the old one plays on")
{
    MCHostedAppImage release("hangs");
    const std::filesystem::path numbers = release.User.Path() / "numbers";
    release.Publish(HangingScript(numbers));
    const MCStart start(release, {.Answer = 60s, .End = 200ms});
    FindAndInstall();
    REQUIRE(FramesUntil([&] { return std::filesystem::exists(numbers) && std::filesystem::file_size(numbers) != 0; }));
    MCUpdater::Quit();

    for (const pid_t id : Numbers(numbers))
    {
        CHECK(Gone(id));
    }

    CHECK_EQ(Read(release.Install.Path()), Script(OldBuild));
    CHECK(!release.Armed());
}

TEST_CASE("AppImage: a file moved or replaced while the game ran isn't updated, nor its folder made again")
{
    {
        MCHostedAppImage release("replaced");
        const MCStart start(release);
        Write(release.Install.Path(), Script(NewerBuild));
        FindAndInstall();
        REQUIRE(UntilDone());
        CHECK_EQ(PageText(), std::string(MovedText));
        CHECK_EQ(start.Log->Asked.load(), 0);
        CHECK_EQ(Read(release.Install.Path()), Script(NewerBuild));
        CHECK(!release.Armed());
    }

    MCHostedAppImage release("moved");
    const std::filesystem::path folder = release.Install.Folder.Path();
    const std::filesystem::path away = folder.parent_path() / "moved-away";
    const MCStart start(release);
    std::filesystem::rename(folder, away);
    FindAndInstall();
    REQUIRE(UntilDone());
    CHECK_EQ(PageText(), std::string(MovedText));
    CHECK(!std::filesystem::exists(folder));
    CHECK(!release.Armed());
    std::filesystem::rename(away, folder);
}

TEST_CASE("AppImage: a second copy waits for the first's download, then finds the new version in; when the first gave "
          "up, it downloads it itself")
{
    for (const bool firstDone : {true, false})
    {
        MCHostedAppImage release(firstDone ? "second" : "second-alone");
        const MCStart start(release);
        const std::filesystem::path app = release.Install.Path();
        const std::unique_ptr<MCUpdateLock> first =
            MCUpdateLock::Open(app.parent_path(), MCAppImage::LockName(release.Install.File()));
        REQUIRE(first != nullptr);
        REQUIRE(first->TryExclusive());
        FindAndInstall();
        REQUIRE(FramesUntil([] { return PageText() == WaitingText; }));
        CHECK_EQ(UpdatePageStatus(), std::string("WAITING FOR ANOTHER DOWNLOAD TO FINISH."));
        CHECK_EQ(start.Log->Asked.load(), 0);

        if (firstDone)
        {
            const std::filesystem::path part = MCAppImage::PartPath(release.Install.File(), NewBuild);
            Write(part, Script(NewBuild));
            std::filesystem::rename(part, app);
        }

        first->Release();
        REQUIRE(UntilDone());
        CHECK_EQ(PageText(), std::string(InText));
        CHECK_EQ(start.Log->Asked.load(), firstDone ? 0 : 1);
        CHECK_EQ(Read(app), Script(NewBuild));
        CHECK(release.Armed());
        // In, the lock is the next copy's to take.
        CHECK(first->TryExclusive());
    }
}

TEST_CASE("AppImage: the new file waits for a match's mission to end before it goes in; the file replaced meanwhile, "
          "neither it nor the game's files go in")
{
    for (const bool replaced : {false, true})
    {
        MCHostedAppImage release(replaced ? "mission-replaced" : "mission");
        const std::filesystem::path app = release.Install.Path();
        const std::filesystem::path tried = release.User.Path() / "tried";
        const std::string program = Script(NewBuild, std::format("echo tried > '{}'", tried.string()));
        release.Publish(program);
        const MCStart start(release);
        FindAndInstall();
        REQUIRE(FramesUntil([&] { return start.Log->Asked != 0; }));
        MCUpdater::PauseWork(true);
        REQUIRE(FramesUntil([&] { return std::filesystem::exists(tried); }));
        CHECK(!FramesUntil([] { return Stage() == MCStage::Ready; }, 1s));
        CHECK_EQ(Read(app), Script(OldBuild));

        if (replaced)
        {
            Write(app, Script(NewerBuild));
        }

        MCUpdater::PauseWork(false);
        REQUIRE(UntilDone());
        CHECK_EQ(PageText(), std::string(replaced ? MovedText : InText));
        CHECK_EQ(Read(app), replaced ? Script(NewerBuild) : program);
        CHECK_EQ(release.Armed(), !replaced);
    }
}

TEST_CASE("AppImage: RESTART makes the game's own process the new file: the same arguments and number, no file left "
          "open; one that can't start leaves the game to say so")
{
    const MCInstall install("again");
    const std::filesystem::path seen = install.Folder.Path() / "seen";
    // A file open for all of the game's children: only the start again closes it.
    constexpr int OpenFile = 57;
    constexpr int NotStarted = 9;
    Write(install.Path(),
          std::format("#!/bin/sh\nif [ -e /dev/fd/{} ]; then left=open; else left=closed; fi\n"
                      "echo \"$$:$1:$2:$3:$left:${{TARGET_APPIMAGE-none}}:$APPIMAGE_EXTRACT_AND_RUN\" > '{}'\n",
                      OpenFile, seen.string()));
    const MCVariable target("TARGET_APPIMAGE", "/elsewhere/Old.AppImage");
    const std::vector<std::string> arguments = {"/old/program", "--data", "a folder"};
    const std::vector<std::string> added = {"--again"};
    const auto startAgain = [&](const std::filesystem::path& program)
    {
        const pid_t game = fork();
        REQUIRE(game >= 0);

        if (game == 0)
        {
            const int file = open("/dev/null", O_RDONLY);
            const bool ready = file >= 0 && dup2(file, OpenFile) == OpenFile;
            const std::string failed =
                ready ? MCAppImage::StartAgain(program, true, arguments, added, ShortWaits) : std::string();
            _exit(failed.empty() ? 1 : NotStarted);
        }

        int status = 0;
        REQUIRE(waitpid(game, &status, 0) == game);
        REQUIRE(WIFEXITED(status));
        return std::pair(game, WEXITSTATUS(status));
    };

    const auto [game, code] = startAgain(install.Path());
    CHECK_EQ(code, 0);
    CHECK_EQ(Read(seen), std::format("{}:--data:a folder:--again:closed:none:1\n", game));
    CHECK_EQ(startAgain(install.Folder.Path() / "gone.AppImage").second, NotStarted);
}

#endif
