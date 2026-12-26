#include "stdafx.h"

// Port-only (Linux): the AppImage that replaces itself (MCAppImage.h, MCAppImageBackend.h), a small script standing in
// for it: which file it is, the try of a new one, the rename, the updater's steps through INSTALL and RESTART, and the
// game starting again as the new file. Windows' builds have nothing of it; the Mac's have it in the tests alone. What only
// Linux has (an AppImage mounted, a program held open for writing, close_range) is the packed AppImage's test's.
#ifndef _WIN32

#include "../MCAppImage.h"
#include "../MCAppImageBackend.h"
#include "../MCHttpGet.h"
#include "../MCSteamVariables.h"
#include "MCContentFixture.h"
#include "MCCrashDisk.h"
#include "MCFakeUpdaterBackend.h"
#include "MCTest.h"
#include "MCTestHost.h"
#include "MCTestMenus.h"
#include "MCTestVariable.h"
#include "RemadeScreens.h"
#include "TestGame.h"
#include "logistics/MCUpdateModel.h"
#include "logistics/MCUpdateScreen.h"
#include "main/MCUpdater.h"
#include "update/MCContentUpdater.h"
#include "update/MCHttpSource.h"
#include "update/MCUpdateLock.h"

#include <cerrno>
#include <csignal>
#include <fcntl.h>
#include <sys/resource.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <thread>
#include <unistd.h>

namespace
{
    using namespace MCContentFixture;
    using namespace std::chrono_literals;
    using MCAppImage::MCThere;
    using MCTriedKind = MCAppImage::MCFailedTry::MCKind;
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
    constexpr std::string_view NotStartedText = "Version 0.2.2 is in. Start the game again to play it.";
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
            const auto mark = MCAppImage::Look(Path());
            REQUIRE(mark.has_value());
            return {.Path = Path(), .Mark = *mark, .Unpacked = true};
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

    /// <summary>
    /// The download of <see cref="NewBuild"/> beside <paramref name="install"/>'s AppImage is <paramref name="bytes"/>,
    /// and tried: none when it starts, else why not.
    /// </summary>
    std::optional<MCAppImage::MCFailedTry> Tried(const MCInstall& install, std::string_view bytes,
                                                 const MCAppImage::MCWaits& waits = ShortWaits,
                                                 const std::stop_token& stop = {})
    {
        Write(MCAppImage::PartPath(install.File(), NewBuild), bytes);
        const auto tried = MCAppImage::Try(*MakeDisk(), install.File(), Named(NewBuild, bytes), waits, stop);
        return tried ? std::nullopt : std::optional(tried.error());
    }

    /// <summary>
    /// Does <paramref name="work"/> in a process of its own, a copy of this one: its number, and the code it ended with,
    /// which is what the work returned.
    /// </summary>
    std::pair<pid_t, int> InItsOwnProcess(const std::function<int()>& work)
    {
        // A line logged first: the Mac's log can't begin in a copy of a process.
        SDL_Log("The test goes on in a copy of its process");
        const pid_t child = fork();
        REQUIRE(child >= 0);

        if (child == 0)
        {
            _exit(work());
        }

        int status = 0;
        REQUIRE(waitpid(child, &status, 0) == child);
        REQUIRE(WIFEXITED(status));
        return {child, WEXITSTATUS(status)};
    }

    /// <summary>The folder a starter unpacks an AppImage into, by its name, and the program in it.</summary>
    constexpr std::string_view UnpackedName = "appimage_extracted_0123456789abcdef0123456789abcdef";
    constexpr std::string_view UnpackedProgram = "usr/bin/MCRedux";

    /// <summary>An AppImage started where nothing mounts it, and the temporary folder its starter unpacks it into.</summary>
    struct MCStarter
    {
        explicit MCStarter(std::string_view name)
            : Install(name)
            , Temporary(Group, std::string(name) + "-temporary")
            , _Told("TMPDIR", Temporary.Path().string())
            , _File("APPIMAGE", Install.Path().string())
            , _Keep("NO_CLEANUP", std::nullopt)
        {
        }

        /// <summary>The folder it unpacks into: APPDIR, while the program in it runs.</summary>
        std::filesystem::path Copy() const { return Temporary.Path() / UnpackedName; }

        /// <summary>Unpacks into <paramref name="folder"/>: the program, and a menu.</summary>
        static std::filesystem::path Unpack(const std::filesystem::path& folder)
        {
            Write(folder / UnpackedProgram, "the game");
            Write(folder / "usr/bin/ui/menu.rml", "a menu");
            return folder;
        }

        MCInstall Install;
        MCScratchFolder Temporary;

    private:
        MCVariable _Told;
        MCVariable _File;
        MCVariable _Keep;
    };

    /// <summary>This process held to fewer of <paramref name="what"/> (setrlimit's) while this lasts.</summary>
    class MCFewer
    {
    public:
        MCFewer(int what, rlim_t most) : _What(what)
        {
            rlimit now{};
            REQUIRE(getrlimit(_What, &now) == 0);
            _Before = now.rlim_cur;
            now.rlim_cur = most;
            REQUIRE(setrlimit(_What, &now) == 0);
        }

        ~MCFewer()
        {
            // The Mac lowers a limit's own limit to the system's as it's set: no more than that comes back.
            rlimit now{};
            CHECK(getrlimit(_What, &now) == 0);
            now.rlim_cur = std::min(_Before, now.rlim_max);
            CHECK(setrlimit(_What, &now) == 0);
        }

        MCFewer(const MCFewer&) = delete;
        MCFewer& operator=(const MCFewer&) = delete;

    private:
        int _What;
        rlim_t _Before = 0;
    };

    /// <summary>A mark as the disk in memory has it: the AppImage's, or the download's as it was tried.</summary>
    MCAppImage::MCMark MarkInMemory(uint64_t size, int64_t written)
    {
        return {.Size = size, .Written = written, .Changed = written, .Runs = true};
    }

    /// <summary>MCAppImage::Look on the disk in memory, whose files may all be run.</summary>
    MCAppImage::MCLooks LooksAt(MCCrashDisk& disk)
    {
        return [&disk](const std::filesystem::path& path) -> std::optional<MCAppImage::MCMark>
        {
            const auto at = disk.Stat(path);
            return !at.Exists || at.Folder || disk.IsLink(path).value_or(true)
                       ? std::nullopt
                       : std::optional(MarkInMemory(at.Size, at.Written));
        };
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
            const std::string name = HostedName(build);
            Write(Host.Path() / "linux" / name, bytes);
            MCReleaseFile::MCRelease entry{.Number = 2,
                                           .Version = std::string(NewVersion),
                                           .Notes = "New missions.",
                                           .List = MCSha256::Of(ListText),
                                           .ListSize = ListText.size()};
            entry.Programs[std::string(LinuxPlatform)] = {.Build = build,
                                                          .Size = bytes.size(),
                                                          .Sha256 = hash.value_or(MCSha256::Of(bytes)),
                                                          .Url = std::format("{}/{}", Programs, name)};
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

        static std::string HostedName(uint64_t build) { return std::format("Redux-HD-{}.AppImage", build); }

        KeyPair Root{20};
        KeyPair ReleaseKey{21};
        /// <summary>The folder release.json says the program is in.</summary>
        std::string Programs{ProgramsAddress};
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

    /// <summary>The updater forgets its content and its program's backend as this ends.</summary>
    class MCUpdaterSet
    {
    public:
        MCUpdaterSet() = default;

        ~MCUpdaterSet()
        {
            MCUpdater::PauseWork(false);
            MCUpdater::ClearContent();
            MCUpdater::SetBackend(nullptr);
            MCUpdater::SetQuit(nullptr);
        }

        MCUpdaterSet(const MCUpdaterSet&) = delete;
        MCUpdaterSet& operator=(const MCUpdaterSet&) = delete;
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

        struct MCLog
        {
            /// <summary>The program's downloads begun, the bytes the next is cut after, and the game's quits.</summary>
            std::atomic<int32_t> Asked = 0;
            std::optional<uint64_t> CutAfter;
            int32_t Quits = 0;
        };

        std::shared_ptr<MCLog> Log = std::make_shared<MCLog>();

    private:
        MCUpdaterSet _Set;
    };

    MCStage Stage()
    {
        return MCUpdater::Status().Stage;
    }

    std::string PageText()
    {
        return MCUpdateScreen::StatusText(MCUpdater::Status(), RunningShown);
    }

    bool UntilDone(std::chrono::seconds wait = MCTestUpdater::WorkWait)
    {
        return FramesUntil([] { return Stage() == MCStage::Ready || Stage() == MCStage::Failed; }, wait);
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
        const auto running = MCAppImage::Running(program);
        REQUIRE(running.has_value());
        CHECK(running->Path == install.Path());
        CHECK_EQ(running->Mark.Size, uint64_t{Script(OldBuild).size()});
        CHECK(MCAppImage::There(*disk, *running, Named(NewBuild, "new")) == MCThere::Started);

        // A launcher that is an AppImage hands its own name down: it would be the launcher that's replaced.
        CHECK(!MCAppImage::Running(elsewhere.Path()).has_value());
        CHECK(!MCAppImage::Of(elsewhere.Path()).has_value());

        std::filesystem::permissions(install.Folder.Path(),
                                     std::filesystem::perms::owner_read | std::filesystem::perms::owner_exec);
        CHECK(!MCAppImage::Running(program).has_value());
        // No update goes in there, but RESTART still starts that file.
        const auto kept = MCAppImage::Of(program);
        std::filesystem::permissions(install.Folder.Path(), OwnersOwn);
        REQUIRE(kept.has_value());
        CHECK(kept->Path == install.Path());
        CHECK(kept->Unpacked);
        // The program's folder, as the game's search asks.
        CHECK(MCAppImage::Of(program.parent_path() / "").has_value());
    }

    {
        const MCVariable folder("APPDIR", mount.Path().string());
        const MCVariable file("APPIMAGE", (elsewhere.Path() / "gone.AppImage").string());
        CHECK(!MCAppImage::Running(program).has_value());
    }

    const MCVariable folder("APPDIR", std::nullopt);
    const MCVariable file("APPIMAGE", std::nullopt);
    CHECK(!MCAppImage::Running(program).has_value());
}

TEST_CASE("AppImage: the copy a starter unpacked goes with the last program that ran from it, and no other folder does")
{
    const MCStarter starter("unpacked");
    constexpr std::string_view program = UnpackedProgram;
    const std::filesystem::path copy = MCStarter::Unpack(starter.Copy());
    const auto left = [&]
    {
        return std::distance(std::filesystem::directory_iterator(starter.Temporary.Path()),
                             std::filesystem::directory_iterator());
    };

    {
        const MCVariable opened("APPDIR", copy.string());

        {
            MCAppImage::MCUnpackedCopy editor(copy / program);

            {
                const MCAppImage::MCUnpackedCopy game(copy / program);
            }

            CHECK(std::filesystem::exists(copy / program));
            editor.Clear();
            CHECK_EQ(left(), 0);
            // Unpacked again meanwhile, by the program this one becomes: it's no longer this one's.
            MCStarter::Unpack(copy);
        }

        CHECK(std::filesystem::exists(copy / program));

        {
            const MCVariable kept("NO_CLEANUP", "1");
            const MCAppImage::MCUnpackedCopy game(copy / program);
        }

        CHECK(std::filesystem::exists(copy / program));
        // A program of another folder's, started by one from the AppImage.
        const std::filesystem::path elsewhere = starter.Install.Folder.Path() / "MCRedux";
        Write(elsewhere, "the game");

        {
            const MCAppImage::MCUnpackedCopy game(elsewhere);
        }

        CHECK(std::filesystem::exists(copy / program));

        {
            const MCAppImage::MCUnpackedCopy game(copy / program);
        }

        CHECK_EQ(left(), 0);
    }

    // Unpacked by hand (--appimage-extract), or under a name that only begins as a starter's: the player's own.
    for (const std::string_view own :
         {"squashfs-root", "appimage_extracted_mine", "appimage_extracted_0123456789abcdef0123456789abcdef.old"})
    {
        const std::filesystem::path folder = MCStarter::Unpack(starter.Temporary.Path() / own);
        const MCVariable opened("APPDIR", folder.string());

        {
            const MCAppImage::MCUnpackedCopy game(folder / program);
        }

        CHECK(std::filesystem::exists(folder / program));
    }
}

TEST_CASE("AppImage: a copy unpacked anew in the place of the one a program runs from isn't that program's to delete")
{
    const MCStarter starter("unpacked-anew");
    const std::filesystem::path copy = MCStarter::Unpack(starter.Copy());
    const std::filesystem::path aside = starter.Temporary.Path() / "aside";
    const MCVariable opened("APPDIR", copy.string());
    MCAppImage::MCUnpackedCopy first(copy / UnpackedProgram);
    std::filesystem::rename(copy, aside);
    MCStarter::Unpack(copy);

    {
        const MCAppImage::MCUnpackedCopy second(copy / UnpackedProgram);
        first.Clear();
        CHECK(std::filesystem::exists(copy / UnpackedProgram));
    }

    CHECK(!std::filesystem::exists(copy));
    CHECK(std::filesystem::exists(aside / UnpackedProgram));
}

TEST_CASE("AppImage: a copy kept outside the starter's temporary folder, reached by a link there or not, or whose "
          "AppImage is gone is never deleted")
{
    const MCStarter starter("unpacked-kept");
    const auto stays = [](const std::filesystem::path& folder)
    {
        const MCVariable opened("APPDIR", folder.string());

        {
            const MCAppImage::MCUnpackedCopy game(folder / UnpackedProgram);
        }

        return std::filesystem::exists(folder / UnpackedProgram);
    };

    // The player's own copy of what was unpacked, under the same name.
    const std::filesystem::path own = MCStarter::Unpack(starter.Install.Folder.Path() / UnpackedName);
    CHECK(stays(own));
    std::filesystem::create_directory_symlink(own, starter.Copy());
    CHECK(stays(starter.Copy()));
    std::filesystem::remove(starter.Copy());
    CHECK(stays(MCStarter::Unpack(starter.Temporary.Path() / "deeper" / UnpackedName)));

    MCStarter::Unpack(starter.Copy());

    {
        const MCVariable file("APPIMAGE", (starter.Install.Folder.Path() / "gone.AppImage").string());
        CHECK(stays(starter.Copy()));
    }

    CHECK(!stays(starter.Copy()));
}

TEST_CASE("AppImage: an unpacked copy stays while any program runs from it, one told to keep it or started without its "
          "AppImage too")
{
    const MCStarter starter("unpacked-shared");
    const std::filesystem::path copy = MCStarter::Unpack(starter.Copy());
    const std::filesystem::path program = copy / UnpackedProgram;
    const MCVariable opened("APPDIR", copy.string());

    for (const auto& [name, value] : {std::pair("NO_CLEANUP", std::optional<std::string>("1")),
                                      std::pair("APPIMAGE", std::optional<std::string>())})
    {
        std::optional<MCAppImage::MCUnpackedCopy> other;

        {
            const MCVariable started(name, value);
            other.emplace(program);
        }

        {
            const MCAppImage::MCUnpackedCopy game(program);
        }

        CHECK(std::filesystem::exists(program));
        // Nor does that one delete it.
        other.reset();
        CHECK(std::filesystem::exists(program));
    }

    {
        const MCAppImage::MCUnpackedCopy game(program);
    }

    CHECK(!std::filesystem::exists(copy));
}

TEST_CASE("AppImage: a new file is tried as the old one runs: its permissions, no helper's variables, unpacked when "
          "the old one was")
{
    const MCInstall install("try");
    const MCVariable target("TARGET_APPIMAGE", install.Path().string());
    const MCVariable launcher("APPIMAGELAUNCHER_DISABLE", std::nullopt);
    const std::filesystem::path part = MCAppImage::PartPath(install.File(), NewBuild);
    const std::filesystem::path seen = install.Folder.Path() / "seen";
    const std::string program = Script(NewBuild, std::format("echo \"$#:${{TARGET_APPIMAGE-none}}:"
                                                             "$APPIMAGELAUNCHER_DISABLE:$APPIMAGE_EXTRACT_AND_RUN\""
                                                             " > '{}'\necho first words",
                                                             seen.string()));
    CHECK(!Tried(install, program, {}).has_value());
    CHECK_EQ(Read(seen), std::string("1:none:1:1\n"));
    CHECK(std::filesystem::status(part).permissions() == OwnersOwn);

    // Mounted, the new one mounts too.
    MCAppImage::MCFile mounted = install.File();
    mounted.Unpacked = false;
    const MCVariable unpack("APPIMAGE_EXTRACT_AND_RUN", std::nullopt);
    const auto tried = MCAppImage::Try(*MakeDisk(), mounted, Named(NewBuild, program), {}, {});
    REQUIRE(tried.has_value());
    CHECK(MCAppImage::Look(part) == *tried);
    CHECK_EQ(Read(seen), std::string("1:none:1:\n"));
    CHECK_EQ(MCAppImage::StartsText(NewBuild), std::string("600\n"));
}

TEST_CASE("AppImage: a new file that isn't a program, fails, or is another build is refused; one that hangs is ended "
          "with what it started, as it is when the game quits")
{
    const MCInstall install("refused");
    const std::filesystem::path numbers = install.Folder.Path() / "numbers";

    for (const std::string& bytes : {std::string("\x7f"
                                                 "ELF cut short"),
                                     Script(NewBuild, "exit 1"), Script(NewBuild, "kill -9 $$"), Script(OldBuild),
                                     Script(NewBuild, "exit 0"), std::string("#!/nowhere/at/all\n")})
    {
        const auto refused = Tried(install, bytes);
        REQUIRE(refused.has_value());
        CHECK(refused->Kind == MCTriedKind::Refused);
    }

    const auto hung = Tried(install, HangingScript(numbers));
    REQUIRE(hung.has_value());
    CHECK(hung->Kind == MCTriedKind::Refused);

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
    const auto stopped = Tried(install, HangingScript(numbers), {.Answer = 60s, .End = 200ms}, quitting.get_token());
    REQUIRE(stopped.has_value());
    CHECK(stopped->Kind == MCTriedKind::Stopped);
    CHECK(std::chrono::steady_clock::now() - start < 30s);

    for (const pid_t id : Numbers(numbers))
    {
        CHECK(Gone(id));
    }
}

TEST_CASE(
    "AppImage: what a new file unpacks to be tried goes after it, refused, hung or in; a mounted one has the usual "
    "temporary folder")
{
    const MCInstall install("try-unpacks");
    const MCScratchFolder temporary(Group, "try-unpacks-temporary");
    const MCVariable usual("TMPDIR", temporary.Path().string());
    const std::filesystem::path numbers = install.Folder.Path() / "numbers";
    const std::filesystem::path seen = install.Folder.Path() / "seen";
    const std::string unpacks = std::format(
        "mkdir \"$TMPDIR/unpacked\"\necho data > \"$TMPDIR/unpacked/file\"\necho \"$TMPDIR\" > '{}'", seen.string());
    const auto left = [&]
    {
        return std::distance(std::filesystem::directory_iterator(temporary.Path()),
                             std::filesystem::directory_iterator());
    };

    CHECK(!Tried(install, Script(NewBuild, unpacks), {}).has_value());
    CHECK(Read(seen).starts_with((temporary.Path() / "mcredux-try-").string()));
    CHECK_EQ(left(), 0);
    CHECK(Tried(install, Script(NewBuild, unpacks + "\nexit 1"), {}).has_value());
    CHECK_EQ(left(), 0);
    CHECK(Tried(install, Script(NewBuild, unpacks + std::format("\ntrap '' TERM\necho \"$$ $$\" > '{}'\nsleep 100",
                                                                numbers.string())))
              .has_value());
    CHECK(Gone(Numbers(numbers)[0]));
    CHECK_EQ(left(), 0);

    MCAppImage::MCFile mounted = install.File();
    mounted.Unpacked = false;
    const std::string program = Script(NewBuild, unpacks);
    Write(MCAppImage::PartPath(mounted, NewBuild), program);
    CHECK(MCAppImage::Try(*MakeDisk(), mounted, Named(NewBuild, program), {}, {}).has_value());
    CHECK_EQ(Read(seen), temporary.Path().string() + "\n");
}

TEST_CASE("AppImage: a new file that starts leaves nothing it started running, even what won't end when told to")
{
    const MCInstall install("helpers");
    const std::filesystem::path numbers = install.Folder.Path() / "numbers";
    CHECK(!Tried(install,
                 Script(NewBuild, std::format("sh -c 'trap \"\" TERM; echo \"$$ $$\" > \"{}\"; sleep 100' "
                                              ">/dev/null &\nwhile [ ! -s '{}' ]; do sleep 0.01; done",
                                              numbers.string(), numbers.string())),
                 {})
               .has_value());

    for (const pid_t id : Numbers(numbers))
    {
        CHECK(Gone(id));
    }
}

TEST_CASE("AppImage: a new file whose bytes on the disk aren't release.json's is never run")
{
    const MCInstall install("unchecked");
    const std::filesystem::path part = MCAppImage::PartPath(install.File(), NewBuild);
    const std::filesystem::path seen = install.Folder.Path() / "seen";
    Write(part, Script(NewBuild, std::format("echo run > '{}'", seen.string())));
    const auto tried = MCAppImage::Try(*MakeDisk(), install.File(), Named(NewBuild, Script(NewBuild)), ShortWaits, {});
    REQUIRE(!tried.has_value());
    CHECK(tried.error().Kind == MCTriedKind::Failed);
    CHECK_EQ(tried.error().Why, std::string(MCAppImage::ChangedText));
    CHECK(!std::filesystem::exists(seen));
    CHECK(!std::filesystem::exists(part));
}

TEST_CASE("AppImage: a try is waited for though the game was started with its programs' ends ignored")
{
    const MCInstall install("ignored");
    struct sigaction ignored{};
    struct sigaction before{};
    struct sigaction after{};
    ignored.sa_handler = SIG_IGN;
    REQUIRE(sigaction(SIGCHLD, &ignored, &before) == 0);
    const auto starts = Tried(install, Script(NewBuild));
    const auto fails = Tried(install, Script(NewBuild, "exit 1"));
    REQUIRE(sigaction(SIGCHLD, &before, &after) == 0);
    CHECK(!starts.has_value());
    REQUIRE(fails.has_value());
    CHECK(fails->Kind == MCTriedKind::Refused);
    // As it was once the try is over.
    CHECK(after.sa_handler == SIG_IGN);
}

TEST_CASE("AppImage: a try the system can't make just then says so, and isn't the new file's fault")
{
    const MCInstall install("untried");
    const auto failed = [&]
    {
        const auto tried = Tried(install, Script(NewBuild));
        return tried && tried->Kind == MCTriedKind::Failed ? tried->Why : std::string();
    };

    {
        const MCFewer programs(RLIMIT_NPROC, 1);
        CHECK_EQ(failed(), std::format(MCAppImage::UntriedFormat, std::strerror(EAGAIN)));
    }

    {
        // Room for one more file, as its hash needs, but not for a pipe's two.
        const int next = open("/dev/null", O_RDONLY);
        REQUIRE(next >= 0);
        close(next);
        const MCFewer files(RLIMIT_NOFILE, static_cast<rlim_t>(next) + 1);
        CHECK_EQ(failed(), std::format(MCAppImage::UntriedFormat, std::strerror(EMFILE)));
    }

    CHECK(!Tried(install, Script(NewBuild)).has_value());
}

TEST_CASE("AppImage: the machine stopping at any step of the rename leaves the AppImage the old one or the new, whole; "
          "once it's said to be in, the new")
{
    const MCAppImage::MCFile file{.Path = "/apps/Redux HD.AppImage", .Mark = MarkInMemory(3, 7)};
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
                in =
                    MCAppImage::PutInPlace(disk, file, wanted, MarkInMemory(next.size(), 9), LooksAt(disk)).has_value();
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

    // Put in by another copy, which stopped before it flushed it: in only once this one has.
    MCCrashDisk already({{file.Path.generic_string(), {next, 9}}});
    already.Unflushed(file.Path.generic_string());
    CHECK(MCAppImage::PutInPlace(already, file, wanted, std::nullopt, LooksAt(already)).has_value());
    already.Cut([](size_t) { return false; });
    CHECK_EQ(already.Files().at(file.Path.generic_string()).Bytes, next);
}

TEST_CASE("AppImage: a rename that fails, a folder that can't be flushed or a download changed since it was checked is "
          "no update; a file that isn't the one started from is never replaced")
{
    const MCAppImage::MCFile file{.Path = "/apps/Redux HD.AppImage", .Mark = MarkInMemory(3, 7)};
    const std::string app = file.Path.generic_string();
    const std::string next = "the new program";
    const MCAppImage::MCNew wanted = Named(NewBuild, next);
    const std::string part = MCAppImage::PartPath(file, NewBuild).generic_string();
    const MCCrashDisk::MCFiles files = {{app, {"old", 7}}, {part, {next, 9}}};
    const auto putInPlace = [&](MCCrashDisk& disk)
    { return MCAppImage::PutInPlace(disk, file, wanted, MarkInMemory(next.size(), 9), LooksAt(disk)); };

    MCCrashDisk held(files);
    held.HoldOpen(app);
    CHECK(!putInPlace(held).has_value());
    CHECK_EQ(held.Files().at(app).Bytes, std::string("old"));

    MCCrashDisk unflushed(files);
    unflushed.FailFlushAfterMoveTo(app);
    CHECK(!putInPlace(unflushed).has_value());

    MCCrashDisk changed({{app, {"old", 7}}, {part, {"the new progran", 9}}});
    CHECK(!putInPlace(changed).has_value());
    CHECK_EQ(changed.Files().at(app).Bytes, std::string("old"));
    CHECK(!changed.Files().contains(part));

    // Another build there, newer maybe; the same one put in by another copy; and none.
    MCCrashDisk other({{app, {"a newer one", 8}}, {part, {next, 9}}});
    const auto refused = putInPlace(other);
    REQUIRE(!refused.has_value());
    CHECK_EQ(refused.error(), std::string(MCAppImage::MovedText));
    CHECK_EQ(other.Files().at(app).Bytes, std::string("a newer one"));

    MCCrashDisk already({{app, {next, 8}}});
    CHECK(putInPlace(already).has_value());

    MCCrashDisk moved({{part, {next, 9}}});
    CHECK(!putInPlace(moved).has_value());
    CHECK(!moved.Files().contains(app));

    MCCrashDisk linked(files);
    linked.MakeLink(app);
    CHECK(!putInPlace(linked).has_value());
}

TEST_CASE(
    "AppImage: right before the rename the download is still the file that was tried, one that may be run, over the "
    "file started from; the new one in already may be run too")
{
    const std::string next = Script(NewBuild);
    const MCAppImage::MCNew wanted = Named(NewBuild, next);
    constexpr std::filesystem::perms NotRun = std::filesystem::perms::owner_read | std::filesystem::perms::owner_write;
    const auto putInPlace =
        [&](const MCInstall& install, std::string_view bytes, const std::function<void()>& meanwhile)
    {
        const MCAppImage::MCFile file = install.File();
        Write(MCAppImage::PartPath(file, NewBuild), bytes);
        MCTestDisk disk;
        const auto tried = MCAppImage::Try(disk, file, wanted, ShortWaits, {});
        REQUIRE(tried.has_value());
        disk.OnFlush = meanwhile;
        const auto placed = MCAppImage::PutInPlace(disk, file, wanted, *tried);
        return placed ? std::string() : placed.error();
    };

    {
        const MCInstall install("swapped");
        const std::filesystem::path part = MCAppImage::PartPath(install.File(), NewBuild);
        const std::filesystem::path another = install.Folder.Path() / "another";
        Write(another, Script(NewerBuild));
        std::filesystem::permissions(another, OwnersOwn);
        CHECK_EQ(putInPlace(install, next, [&] { std::filesystem::rename(another, part); }),
                 std::string(MCAppImage::ChangedText));
        CHECK_EQ(Read(install.Path()), Script(OldBuild));
    }

    {
        const MCInstall install("unrunnable");
        const std::filesystem::path part = MCAppImage::PartPath(install.File(), NewBuild);
        CHECK_EQ(putInPlace(install, next, [&] { std::filesystem::permissions(part, NotRun); }),
                 std::string(MCAppImage::ChangedText));
        CHECK_EQ(Read(install.Path()), Script(OldBuild));
    }

    {
        // As long as the old one, and its time put back: another file all the same.
        const MCInstall install("overwritten");
        const auto written = std::filesystem::last_write_time(install.Path());
        CHECK_EQ(putInPlace(install, next,
                            [&]
                            {
                                Write(install.Path(), Script(NewerBuild));
                                std::filesystem::last_write_time(install.Path(), written);
                            }),
                 std::string(MCAppImage::MovedText));
        CHECK_EQ(Read(install.Path()), Script(NewerBuild));
    }

    const MCInstall install("in-already");
    const MCAppImage::MCFile file = install.File();
    Write(install.Path(), next);
    CHECK(MCAppImage::There(*MakeDisk(), file, wanted) == MCThere::New);
    std::filesystem::permissions(install.Path(), NotRun);
    CHECK(MCAppImage::There(*MakeDisk(), file, wanted) == MCThere::Other);
    CHECK(!MCAppImage::PutInPlace(*MakeDisk(), file, wanted, std::nullopt).has_value());
}

TEST_CASE("AppImage: only files are cleared beside it, never a folder; what isn't a file at the download's place isn't "
          "gone on from")
{
    MCHostedAppImage release("in-the-way");
    const MCAppImage::MCFile file = release.Install.File();
    const std::filesystem::path part = MCAppImage::PartPath(file, NewBuild);
    const std::filesystem::path older = MCAppImage::PartPath(file, OldBuild + 1);
    const std::filesystem::path kept = release.User.Path() / "kept";
    Write(older / "kept", "the player's own");
    Write(part / "kept", "the player's own");
    Write(kept, "the player's own");
    const MCStart start(release);
    FindAndInstall();
    REQUIRE(UntilDone());
    CHECK_EQ(PageText(), std::string("The update failed: .Redux HD.AppImage.600.part is in the way."));
    CHECK_EQ(Read(part / "kept"), std::string("the player's own"));
    CHECK_EQ(Read(older / "kept"), std::string("the player's own"));

    // A link there goes, not the file it leads to.
    std::filesystem::remove_all(part);
    std::filesystem::create_symlink(kept, part);
    MCUpdater::Answer(MCAnswer::Install);
    REQUIRE(UntilDone());
    CHECK_EQ(PageText(), std::string(InText));
    CHECK_EQ(Read(kept), std::string("the player's own"));
    CHECK(!std::filesystem::is_symlink(release.Install.Path()));
}

TEST_CASE("AppImage: a try that can't be made just then fails the update in its own words, and RETRY does it; a lock "
          "that can't be taken at all isn't waited for")
{
    {
        // Its file touched as it's tried the first time.
        MCHostedAppImage release("touched");
        const std::string once = (release.User.Path() / "once").string();
        release.Publish(
            Script(NewBuild, std::format("if [ ! -e '{}' ]; then touch '{}' \"$0\"; exit 1; fi", once, once)));
        const MCStart start(release);
        FindAndInstall();
        REQUIRE(UntilDone());
        CHECK_EQ(PageText(), std::format("The update failed: {}.", MCAppImage::ChangedText));
        CHECK_EQ(Read(release.Install.Path()), Script(OldBuild));
        CHECK(!std::filesystem::exists(release.Game.Path() / MCAppImageBackend::RefusedFile));
        MCUpdater::Answer(MCAnswer::Install);
        REQUIRE(UntilDone());
        CHECK_EQ(PageText(), std::string(InText));
    }

    {
        // The whole folder moved by the time it's tried: what failed is the move, not the new version.
        MCHostedAppImage release("moved-meanwhile");
        const std::filesystem::path folder = std::filesystem::canonical(release.Install.Folder.Path());
        const std::filesystem::path away = folder.parent_path() / "moved-meanwhile-away";
        release.Publish(Script(NewBuild, std::format("mv '{}' '{}'\nexit 1", folder.string(), away.string())));
        const MCStart start(release);
        FindAndInstall();
        REQUIRE(UntilDone());
        std::filesystem::rename(away, folder);
        CHECK_EQ(PageText(), std::string(MovedText));
        CHECK(!std::filesystem::exists(release.Game.Path() / MCAppImageBackend::RefusedFile));
    }

#ifdef __APPLE__
    // A pipe with a name: a file the Mac has no locks for (Linux locks any but some network folders').
    MCHostedAppImage release("no-locks");
    const std::filesystem::path lock = release.Install.Folder.Path() / MCAppImage::LockName(release.Install.File());
    REQUIRE(mkfifo(lock.c_str(), S_IRUSR | S_IWUSR) == 0);
    const MCStart start(release);
    FindAndInstall();
    REQUIRE(UntilDone());
    CHECK_EQ(PageText(), std::string("The update failed: .Redux HD.AppImage.lock can't be locked."));
#endif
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
    CHECK_EQ(MCAppImageBackend::NotStartedText(MCUpdater::Status()), std::string(NotStartedText));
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
    // What the player is told should the game not start again, as it ends: the version is in. Nothing new in, it says none.
    MCUpdater::Quit();
    CHECK_EQ(MCAppImageBackend::NotStartedText(MCUpdater::Status()), std::string(NotStartedText));
    CHECK_EQ(MCAppImageBackend::NotStartedText({}), std::string(MCAppImage::NotStartedText));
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

TEST_CASE_ISOLATED(
    "game: UPDATE offers a required version that didn't run here to be installed again, not to be skipped")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    MCHostedAppImage release("required");
    release.Publish(Script(OldBuild), 1, NewBuild, true);

    {
        const MCStart start(release);
        MCUpdater::CheckAtStart();
        REQUIRE(UntilDone());
        CHECK_EQ(PageText(), std::string(RefusedText));
    }

    const MCStart start(release);
    REQUIRE(MCTestGame::StartLogistics());
    constexpr float FrameSeconds = 1.0f / 15.0f;
    MCTestGame::RunWhileChanging(FrameSeconds);
    MCUpdater::CheckAtStart();
    REQUIRE(FramesUntil([] { return Stage() == MCStage::Found; }));
    MCTestGame::RunFrame(FrameSeconds);
    MCTestGuest::ClickOn(MCMainPanel::Main, "update");
    MCTestGame::RunWhileChanging(FrameSeconds);
    const std::shared_ptr<MCUpdateScreen> update = MCRemadeTest::OnTop<MCUpdateScreen>();
    REQUIRE(update != nullptr);
    CHECK_EQ(MCRemadeTest::Words(*update, "act"), "Install");
    CHECK(MCRemadeTest::Visible(*update, "act"));
    CHECK(!MCRemadeTest::Visible(*update, "second"));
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
            std::filesystem::permissions(part, OwnersOwn);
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
        return InItsOwnProcess(
            [&]
            {
                const int file = open("/dev/null", O_RDONLY);
                const bool ready = file >= 0 && dup2(file, OpenFile) == OpenFile;
                const std::string failed =
                    ready ? MCAppImage::StartAgain(program, true, arguments, added, ShortWaits) : std::string();
                return failed.empty() ? 1 : NotStarted;
            });
    };

    const auto [game, code] = startAgain(install.Path());
    CHECK_EQ(code, 0);
    CHECK_EQ(Read(seen), std::format("{}:--data:a folder:--again:closed:none:1\n", game));
    CHECK_EQ(startAgain(install.Folder.Path() / "gone.AppImage").second, NotStarted);
}

TEST_CASE("AppImage: Steam's overlay and libraries are taken out of their lists, and nothing else is")
{
    using MCSteamVariables::WithoutOverlay;
    using MCSteamVariables::WithoutRuntime;
    // As Steam writes them: an empty name first, and the overlay for both kinds of program.
    CHECK_EQ(WithoutOverlay(":/home/a/Steam/ubuntu12_32/gameoverlayrenderer.so:/home/a/Steam/ubuntu12_64/"
                            "gameoverlayrenderer.so"),
             std::string());
    CHECK_EQ(WithoutOverlay("libgamemodeauto.so.0 /s/gameoverlayrenderer.so:/opt/mine.so"),
             std::string("libgamemodeauto.so.0:/opt/mine.so"));
    CHECK_EQ(WithoutOverlay("/opt/mygameoverlayrenderer.so /opt/b.so"),
             std::string("/opt/mygameoverlayrenderer.so /opt/b.so"));
    CHECK_EQ(WithoutOverlay(""), std::string());

    constexpr std::string_view Runtime = "/home/a/Steam/ubuntu12_32/steam-runtime";
    CHECK_EQ(WithoutRuntime(std::format("{0}/pinned_libs_64:/usr/lib:{0}/lib/x86_64-linux-gnu:{0}", Runtime), Runtime),
             std::string("/usr/lib"));
    CHECK_EQ(WithoutRuntime(std::format("{0}-mine/lib:/usr/lib:{0}/lib", Runtime), std::format("{}/", Runtime)),
             std::format("{}-mine/lib:/usr/lib", Runtime));
    // Steam's libraries turned off, or a container's: what's in the list isn't Steam's folder's.
    CHECK_EQ(WithoutRuntime(":/usr/lib;0/lib", "0"), std::string(":/usr/lib;0/lib"));
    CHECK_EQ(WithoutRuntime("/usr/lib/pressure-vessel/lib", Runtime), std::string("/usr/lib/pressure-vessel/lib"));
}

TEST_CASE_ISOLATED("AppImage: what the game opens has the system's variables, not Steam's; a new version has Steam's, "
                   "tried or started again, and one that can't start leaves the game's as they were")
{
    const std::string overlay = "/steam/ubuntu12_64/gameoverlayrenderer.so";
    const std::string libraries = "/steam/runtime/pinned_libs_64:/steam/runtime/usr/lib";
    const MCVariable runtime("STEAM_RUNTIME", "/steam/runtime");
    const MCVariable preload("LD_PRELOAD", ":" + overlay + ":/opt/mine.so");
    const MCVariable folders("LD_LIBRARY_PATH", libraries);
    // What SDL gives a browser: the process's variables as they are then.
    const auto given = [](const char* name) -> std::optional<std::string>
    {
        const std::unique_ptr<SDL_Environment, decltype(&SDL_DestroyEnvironment)> variables(SDL_CreateEnvironment(true),
                                                                                            SDL_DestroyEnvironment);
        const char* const value = SDL_GetEnvironmentVariable(variables.get(), name);
        return value == nullptr ? std::nullopt : std::optional<std::string>(value);
    };

    // And zenity's question: SDL's own copy, made before or after.
    CHECK(SDL_getenv("LD_LIBRARY_PATH") != nullptr);
    MCSteamVariables::TakeOut();
    const auto takenOut = [&]
    {
        return given("LD_PRELOAD") == "/opt/mine.so" && !given("LD_LIBRARY_PATH").has_value() &&
               SDL_getenv("LD_LIBRARY_PATH") == nullptr;
    };

    CHECK(takenOut());

    const MCInstall install("steam");
    const std::filesystem::path seen = install.Folder.Path() / "seen";
    const std::string notes = std::format("echo \"$LD_PRELOAD|$LD_LIBRARY_PATH\" > '{}'", seen.string());
    const std::string steams = std::format(":{}:/opt/mine.so|{}\n", overlay, libraries);
    CHECK(!Tried(install, Script(NewBuild, notes), {}).has_value());
    CHECK_EQ(Read(seen), steams);
    CHECK(takenOut());

    std::filesystem::remove(seen);
    Write(install.Path(), Script(OldBuild, notes));
    const auto startAgain = [&](const std::filesystem::path& program)
    {
        return InItsOwnProcess(
                   [&]
                   {
                       static_cast<void>(MCAppImage::StartAgain(program, true, {}, {}, ShortWaits));
                       return takenOut() ? 0 : 1;
                   })
            .second;
    };

    CHECK_EQ(startAgain(install.Path()), 0);
    CHECK_EQ(Read(seen), steams);
    // The box that says so is zenity's.
    CHECK_EQ(startAgain(install.Folder.Path() / "gone.AppImage"), 0);
}

namespace
{
    /// <summary>Every file in <paramref name="folder"/>, by its path in it, as a host's.</summary>
    std::map<std::string, std::string, std::less<>> FilesIn(const std::filesystem::path& folder)
    {
        std::map<std::string, std::string, std::less<>> files;

        for (const auto& entry : std::filesystem::recursive_directory_iterator(folder))
        {
            if (entry.is_regular_file())
            {
                files.emplace(entry.path().lexically_relative(folder).generic_string(), Read(entry.path()));
            }
        }

        return files;
    }

    /// <summary>
    /// Holds the download at <paramref name="part"/> open for writing, writing nothing, from its first byte to
    /// <paramref name="more"/> after its last of <paramref name="size"/>: meanwhile Linux won't run it.
    /// </summary>
    void HoldOpen(const std::filesystem::path& part, uint64_t size, std::chrono::milliseconds more)
    {
        const auto until = std::chrono::steady_clock::now() + 60s;
        int file = -1;
        struct stat at{};

        while ((file < 0 || fstat(file, &at) != 0 || static_cast<uint64_t>(at.st_size) < size) &&
               std::chrono::steady_clock::now() < until)
        {
            file = file < 0 ? open(part.c_str(), O_WRONLY | O_CLOEXEC) : file;
            std::this_thread::sleep_for(1ms);
        }

        std::this_thread::sleep_for(more);

        if (file >= 0)
        {
            close(file);
        }
    }

    std::chrono::milliseconds MillisecondsOption(std::string_view name)
    {
        const auto given = MCTest::Option(name);
        return std::chrono::milliseconds(given ? std::stoll(std::string(*given)) : 0);
    }
}

/// <summary>
/// Tool (src/linux/test_update.sh), from an AppImage with this program in it:
/// <c>--update-to &lt;AppImage&gt; --update-build &lt;n&gt; --update-go &lt;file&gt;</c>. The AppImage named, build
/// n, is hosted on this machine and signed with a test's keys; the game's updater finds it, downloads it with the
/// system's transfer, tries it and puts it in this one's place. How that went is printed ("update: ..."). Once the file
/// named by <c>--update-go</c> is there, this program is read again from the file it runs from, which has been
/// replaced, and RESTART makes this process the new AppImage. <c>--update-held &lt;ms&gt;</c> holds the download open
/// for writing that long after its last byte; where the update fails for it, RETRY does it again.
/// <c>--update-answer &lt;ms&gt;</c> is how long the new version is waited for.
/// </summary>
TEST_CASE("tool: --update-to puts the AppImage it names in place of the one this runs from, then starts it")
{
    const auto next = MCTest::Option("update-to");

    if (!next.has_value())
    {
        return;
    }

    const auto say = [](std::string_view line) { std::cout << line << "\n" << std::flush; };
    const auto build = MCTest::Option("update-build");
    const auto go = MCTest::Option("update-go");
    REQUIRE(build.has_value());
    REQUIRE(go.has_value());
#ifdef __linux__
    // The program itself, inside the AppImage: it was started by the AppImage's name.
    const std::filesystem::path program = std::filesystem::read_symlink("/proc/self/exe");
#else
    const std::filesystem::path program = MCTest::Program();
#endif
    // As the game does: Steam's variables taken out as it starts, for the new version alone; the unpacked copy held, and
    // cleared before RESTART.
    MCSteamVariables::TakeOut();
    MCAppImage::MCUnpackedCopy unpacked(program);
    const auto file = MCAppImage::Running(program);
    say(file ? std::format("from: {} {}", file->Unpacked ? "unpacked" : "mounted", std::getenv("APPDIR"))
             : file.error());
    REQUIRE(file.has_value());
    const auto own = MCSha256::OfFile(program);
    REQUIRE(own.has_value());

    const std::string bytes = Read(std::filesystem::path(*next));
    const uint64_t newBuild = std::stoull(std::string(*build));
    REQUIRE(!bytes.empty());
    MCTestHosts::MCTestHost programs({{MCHostedAppImage::HostedName(newBuild), bytes}});
    MCHostedAppImage release("update-to");
    release.Programs = programs.Address();
    release.Programs.pop_back();
    release.Publish(bytes, 1, newBuild);
    MCTestHosts::MCTestHost content(FilesIn(release.Host.Path()));

    MCAppImage::MCWaits waits;

    if (const auto answer = MillisecondsOption("update-answer"); answer > 0ms)
    {
        waits.Answer = answer;
    }

    const MCUpdaterSet set;
    MCUpdater::SetBackend(MCAppImageBackend::Make(
        *file, release.Game.Path(), std::string(RunningShown),
        [](std::string_view folder) { return MCHttpSource::Make(folder, MCMakeHttpGet); }, waits));
    MCUpdater::SetContent(release.Setup(),
                          [address = content.Address()]() -> std::unique_ptr<MCContentStage::MCSource>
                          {
                              auto source = MCHttpSource::Make(address, MCMakeHttpGet);
                              REQUIRE(source.has_value());
                              return std::move(*source);
                          });

    constexpr auto Longest = 120s;
    const auto held = MillisecondsOption("update-held");
    std::optional<std::jthread> holder;

    if (held > 0ms)
    {
        holder.emplace(HoldOpen, MCAppImage::PartPath(*file, newBuild), bytes.size(), held);
    }

    FindAndInstall();
    REQUIRE(UntilDone(Longest));

    if (holder && Stage() == MCStage::Failed)
    {
        say(std::format("first: {}", PageText()));
        holder.reset();
        MCUpdater::Answer(MCAnswer::Install);
        REQUIRE(UntilDone(Longest));
    }

    const bool in = Stage() == MCStage::Ready;
    REQUIRE_EQ(release.Armed(), in);
    say(std::format("update: {}", PageText()));
    REQUIRE(FramesUntil([&] { return std::filesystem::exists(std::filesystem::path(*go)); }, Longest));
    // The version running reads on from its own file, which has no name any more.
    REQUIRE(MCSha256::OfFile(program) == own);
    say("still whole");

    if (in)
    {
        MCUpdater::Answer(MCAnswer::Install);
        REQUIRE(MCUpdater::RestartWanted());
        std::fflush(nullptr);
        unpacked.Clear();
        const std::vector<std::string> arguments = {program.string()};
        REQUIRE_EQ(MCAppImage::StartAgain(file->Path, file->Unpacked, arguments, {}), std::string());
    }
}

#endif
