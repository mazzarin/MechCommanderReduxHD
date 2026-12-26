#include "stdafx.h"
#include "../MCGameFolder.h"
#ifndef _WIN32
#include "../MCFirstStart.h"
#include "../MCHomeSearch.h"
#endif
#include "MCContentFixture.h"
#include "MCScratchFolder.h"
#include "MCTest.h"
#include "MCTestVariable.h"
#include "platform/MCUtf8Path.h"
#include "sprite/MCHdArt.h"
#include "update/MCContentList.h"
#include "update/MCContentSwap.h"
#include "update/MCContentUpdater.h"
#include "update/MCInstalled.h"
#include "update/MCProgramSwap.h"
#include "update/MCUpdateDisk.h"
#include "update/MCUpdateLock.h"

namespace
{
    /// <summary>A scratch folder of the test's own under the temp folder, deleted with it.</summary>
    class ScratchFolder : public MCScratchFolder
    {
    public:
        explicit ScratchFolder(std::string_view name) : MCScratchFolder("mc_game_folder_tests", name) {}
    };

    /// <summary>Makes <paramref name="folder"/> look like an install: its SYSTEM.CFG and, unless not, MCX.EXE.</summary>
    std::filesystem::path MakeInstall(const std::filesystem::path& folder, bool withExe = true,
                                      std::string_view config = "SYSTEM.CFG", std::string_view exe = "MCX.EXE")
    {
        std::filesystem::create_directories(folder);
        std::ofstream(folder / config) << "FITini\n";

        if (withExe)
        {
            std::ofstream(folder / exe) << "MZ";
        }

        return folder;
    }

    /// <summary>The whole of a small file, or empty when it can't be read (the content fixture's).</summary>
    constexpr auto& ReadAll = MCContentFixture::Read;

    /// <summary>
    /// The question where there's no message box and no folder dialog, its own window played: a button pressed each time
    /// it's asked, the window closed once there are none.
    /// </summary>
    struct MCPlayedQuestion
    {
        using Words = std::vector<std::string>;
        std::deque<std::string> Presses;
        /// <summary>What it said, and its buttons, each time.</summary>
        Words Texts;
        std::vector<Words> Buttons;

        MCGameFolder::MCAskOptions Options()
        {
            return {.OwnWindow = [this](std::string_view text,
                                        std::span<const std::string_view> buttons) -> std::optional<size_t>
                    {
                        Texts.emplace_back(text);
                        Buttons.emplace_back(buttons.begin(), buttons.end());

                        if (Presses.empty())
                        {
                            return std::nullopt;
                        }

                        const auto pressed = std::ranges::find(buttons, Presses.front());
                        Presses.pop_front();
                        REQUIRE(pressed != buttons.end());
                        return pressed - buttons.begin();
                    },
                    .NoSystemWindows = true};
        }
    };

#ifndef _WIN32
    /// <summary>Where the original's installer puts the game on a Wine drive, from the prefix's folder.</summary>
    const std::filesystem::path OnDrive = std::filesystem::path("drive_c") / "Program Files" / "MicroProse" / "MCX";

    /// <summary><paramref name="found"/> is <paramref name="expected"/>, each once, in any order.</summary>
    void CheckFound(std::vector<std::filesystem::path> found, std::vector<std::filesystem::path> expected)
    {
        std::ranges::sort(found);
        std::ranges::sort(expected);
        REQUIRE_EQ(found.size(), expected.size());

        for (size_t i = 0; i < found.size(); i++)
        {
            CHECK_EQ(MCFileSystem::ToUtf8(found[i]), MCFileSystem::ToUtf8(expected[i]));
        }
    }

    /// <summary>The paths with their links resolved.</summary>
    std::vector<std::filesystem::path> Resolved(std::vector<std::filesystem::path> paths)
    {
        for (std::filesystem::path& path : paths)
        {
            path = std::filesystem::canonical(path);
        }

        return paths;
    }

    /// <summary>The installs in <paramref name="home"/>'s places, with as many folders to read as a start has.</summary>
    std::vector<std::filesystem::path> FindIn(const std::filesystem::path& home)
    {
        MCGameFolder::MCSearchAllowance allowance;
        const std::vector<std::filesystem::path> found = MCHomeSearch::Find(home, allowance);
        CHECK(!allowance.RanOut());
        return found;
    }
#endif

#ifdef __linux__
    /// <summary>
    /// A variable of the environment as SDL has it (a copy of its own, which the game reads), set or taken away (no
    /// value) for as long as this lasts, then as it was.
    /// </summary>
    class MCSdlVariable
    {
    public:
        MCSdlVariable(const char* name, const std::optional<std::string>& value) : _Name(name)
        {
            if (const char* const before = SDL_getenv(name); before != nullptr)
            {
                _Before = before;
            }

            REQUIRE(Set(value));
        }

        MCSdlVariable(const MCSdlVariable&) = delete;
        MCSdlVariable& operator=(const MCSdlVariable&) = delete;

        ~MCSdlVariable() { CHECK(Set(_Before)); }

    private:
        bool Set(const std::optional<std::string>& value) const
        {
            SDL_Environment* const environment = SDL_GetEnvironment();
            return value ? SDL_SetEnvironmentVariable(environment, _Name, value->c_str(), true)
                         : SDL_UnsetEnvironmentVariable(environment, _Name);
        }

        const char* _Name;
        std::optional<std::string> _Before;
    };
#endif
}

/// <summary>
/// The search finds installs (SYSTEM.CFG beside MCX.EXE, in any case) in a folder, its subfolders, and the C: drive of
/// a Wine wrapper; not mods inside an install, Windows' or the user profiles' folders, other apps, folders past the
/// depth, or folders reached through a link.
/// </summary>
TEST_CASE("launcher: the game is found in folders and Wine wrappers, not in mods, profiles or links")
{
    const ScratchFolder scratch("search");
    const std::filesystem::path& root = scratch.Path();
    const std::filesystem::path wrapperDrive = root / "MechCommander Gold.app" / "Contents" / "Resources" / "drive_c";
    const std::filesystem::path wrapped = MakeInstall(wrapperDrive / "Program Files" / "MicroProse" / "MCX");
    MakeInstall(wrapped / "MCG Darkest Hours");
    MakeInstall(wrapperDrive / "windows" / "MCX");
    MakeInstall(wrapperDrive / "users" / "player" / "Desktop" / "MCX");
    const std::filesystem::path kegworks = MakeInstall(root / "Games" / "Kegworks.app" / "Contents" / "SharedSupport" /
                                                       "prefix" / "drive_c" / "GOG Games" / "MechCommander Gold");
    MakeInstall(root / "Other.app" / "Game");
    const std::filesystem::path lowercase = MakeInstall(root / "Games" / "MCG", true, "system.cfg", "mcx.exe");
    MakeInstall(root / "No Exe", false);
    MakeInstall(root / "Deep" / "er" / "MCX");

    std::error_code linkError;
    std::filesystem::create_directory_symlink(root / "Games", root / "Link", linkError);

    const std::vector<std::filesystem::path> found = MCGameFolder::FindInstalls(root, 2);
    std::vector<std::filesystem::path> expected = {kegworks, lowercase, wrapped};
    std::ranges::sort(expected);
    REQUIRE_EQ(found.size(), expected.size());

    for (size_t i = 0; i < found.size(); i++)
    {
        CHECK_EQ(MCFileSystem::ToUtf8(found[i]), MCFileSystem::ToUtf8(expected[i]));
    }

    // A wrapper itself, as the player might choose it.
    const std::vector<std::filesystem::path> inWrapper = MCGameFolder::FindInstalls(root / "MechCommander Gold.app", 0);
    REQUIRE_EQ(inWrapper.size(), size_t{1});
    CHECK_EQ(MCFileSystem::ToUtf8(inWrapper.front()), MCFileSystem::ToUtf8(wrapped));

    CHECK(MCGameFolder::HasGameData(lowercase));
    CHECK(MCGameFolder::HasGameData(root / "No Exe"));
    CHECK(!MCGameFolder::IsInstall(root / "No Exe"));
    CHECK(!MCGameFolder::HasGameData(root / "Missing"));
}

/// <summary>
/// A swap stopped midway sets SYSTEM.CFG aside before the new one moves in: a folder whose update is under way (ready,
/// begun or being repaired) is still the game's, so the start finds it again and finishes the swap; the update folder
/// alone (its locks) isn't.
/// </summary>
TEST_CASE("launcher: a folder whose update is under way is the game's, its SYSTEM.CFG set aside")
{
    const ScratchFolder scratch("midway");

    for (const std::string_view under :
         {MCContentSwap::JournalFile, MCContentSwap::ReadyFile, MCContentSwap::RepairFile})
    {
        const std::filesystem::path folder = scratch.Path() / std::filesystem::path(under).filename();
        const std::filesystem::path file = folder / std::filesystem::path(under);
        std::filesystem::create_directories(file.parent_path());
        std::ofstream(file) << "{}";
        std::ofstream(folder / "MCX.EXE") << "MZ";
        CHECK(MCGameFolder::HasGameData(folder));
        CHECK(MCGameFolder::IsInstall(folder));
    }

    const std::filesystem::path locksOnly = scratch.Path() / "locks";
    CHECK(MCUpdateLock::Open(locksOnly, MCUpdateLock::GameLock) != nullptr);
    std::ofstream(locksOnly / "MCX.EXE") << "MZ";
    CHECK(!MCGameFolder::HasGameData(locksOnly));
    CHECK(!MCGameFolder::IsInstall(locksOnly));
}

/// <summary>
/// A launcher's copy of the game without HD plays with the HD of the Redux HD install whose program runs it, holding the
/// install's lock as any copy of it does; a copy with HD of its own, the install itself, an install without HD, whose
/// record can't be read, or whose files can't be played now (a copy swapping its update in, a swap stopped midway) give
/// none.
/// </summary>
TEST_CASE("launcher: a game folder without HD takes the Redux HD install's, when the install has it")
{
    const ScratchFolder scratch("hd-install");
    const std::unique_ptr<MCUpdateDisk> disk = MakeDisk();
    const MCInstalled::MCRecord none;
    const std::filesystem::path lobbyCopy = MakeInstall(scratch.Path() / "lobby copy");
    const std::filesystem::path install = MakeInstall(scratch.Path() / "Redux HD");
    const std::filesystem::path withoutHd = MakeInstall(scratch.Path() / "Redux without HD");
    std::filesystem::create_directories(install / MCHdArt::DefaultFolder);

    {
        const std::optional<MCGameFolder::MCHdInstall> borrowed =
            MCGameFolder::HdInstall(*disk, lobbyCopy, none, install);
        REQUIRE(borrowed);
        CHECK(borrowed->Folder == install);

        // While it's played, the install's own copy can't swap an update in.
        const std::unique_ptr<MCUpdateLock> own = MCUpdateLock::Open(install, MCUpdateLock::GameLock);
        REQUIRE(own != nullptr);
        CHECK(!own->TryExclusive());
    }

    {
        // Once it's not, it can; while it swaps, none is borrowed.
        const std::unique_ptr<MCUpdateLock> own = MCUpdateLock::Open(install, MCUpdateLock::GameLock);
        REQUIRE(own != nullptr);
        REQUIRE(own->TryExclusive());
        CHECK(!MCGameFolder::HdInstall(*disk, lobbyCopy, none, install));
    }

    // A swap stopped midway (its journal there): none, until the install's next start finishes it.
    const std::filesystem::path journal = install / std::filesystem::path(MCContentSwap::JournalFile);
    std::filesystem::create_directories(journal.parent_path());
    std::ofstream(journal) << "{}";
    CHECK(!MCGameFolder::HdInstall(*disk, lobbyCopy, none, install));
    std::filesystem::remove(journal);
    CHECK(MCGameFolder::HdInstall(*disk, lobbyCopy, none, install));

    CHECK(!MCGameFolder::HdInstall(*disk, install, none, install));
    CHECK(!MCGameFolder::HdInstall(*disk, lobbyCopy, none, withoutHd));
    CHECK(!MCGameFolder::HdInstall(*disk, lobbyCopy, none, std::filesystem::path()));

    // The launcher's copy has HD of its own: its own.
    const std::filesystem::path lobbyWithHd = MakeInstall(scratch.Path() / "lobby copy with HD");
    std::filesystem::create_directories(lobbyWithHd / MCHdArt::DefaultFolder);
    CHECK(!MCGameFolder::HdInstall(*disk, lobbyWithHd, none, install));

    // The install's record can't be read: nothing is known of its HD.
    const std::filesystem::path record = install / std::filesystem::path(MCInstalled::RecordPath);
    std::filesystem::create_directories(record.parent_path());
    std::ofstream(record) << "not a record";
    CHECK(!MCGameFolder::HdInstall(*disk, lobbyCopy, none, install));
}

namespace
{
    /// <summary>Writes <paramref name="text"/> to <paramref name="file"/> in <paramref name="folder"/>, its folders made.</summary>
    void WriteIn(const std::filesystem::path& folder, std::string_view file, std::string_view text)
    {
        const std::filesystem::path path = folder / std::filesystem::path(file);
        std::filesystem::create_directories(path.parent_path());
        std::ofstream(path) << text;
    }
}

/// <summary>
/// Port-only (Redux HD): the setup's install with no game, no answers and no content (0.9.0's setup over a deleted
/// folder, its questions skipped) is offered the game's download; once the download is chosen it awaits its first
/// start's, as a setup's install with its answers does. Not a copy the setup doesn't own (the player's own, its program
/// updated by the game), nor one with the game, answers or content.
/// </summary>
TEST_CASE("launcher: a setup's install with no game is offered the game's download")
{
    const ScratchFolder scratch("offers-download");
    const std::unique_ptr<MCUpdateDisk> disk = MakeDisk();
    const std::filesystem::path install = scratch.Path() / "Redux HD";
    const MCProgramSwap::MCSetupOwns ownsInstall = [&](const std::filesystem::path& folder)
    { return folder == install; };
    const MCProgramSwap::MCSetupOwns ownsAny = [](const std::filesystem::path&) { return true; };
    std::filesystem::create_directories(install);
    CHECK(MCGameFolder::OffersDownload(*disk, install, ownsInstall));
    CHECK(!MCGameFolder::OffersDownload(*disk, install, [](const std::filesystem::path&) { return false; }));
    CHECK(!MCGameFolder::OffersDownload(*disk, std::filesystem::path(), ownsAny));

    REQUIRE(MCContentUpdater::Choose(*disk, install, {}));
    CHECK(MCContentUpdater::Chosen(*disk, install) == MCContentUpdater::MCSets{std::string(MCContentList::GameSet)});
    CHECK(MCContentUpdater::AwaitsInstall(*disk, install));
    CHECK(!MCGameFolder::OffersDownload(*disk, install, ownsInstall));

    // The player's copy taken over, the game in it: it plays.
    CHECK(!MCGameFolder::OffersDownload(*disk, MakeInstall(scratch.Path() / "with the game"), ownsAny));

    // Content installed (its game deleted since): the updater's REPAIR, not a first install.
    const std::filesystem::path withContent = scratch.Path() / "with content";
    MCInstalled::MCRecord record;
    record.Release = 1;
    WriteIn(withContent, MCInstalled::RecordPath, MCInstalled::Text(record));
    CHECK(!MCGameFolder::OffersDownload(*disk, withContent, ownsAny));

    // A record that can't be read: nothing is known of it.
    const std::filesystem::path unreadable = scratch.Path() / "unreadable record";
    WriteIn(unreadable, MCInstalled::RecordPath, "not a record");
    CHECK(!MCGameFolder::OffersDownload(*disk, unreadable, ownsAny));

    // The setup's record alone (0.9.0's setup over a deleted folder): offered too.
    const std::filesystem::path unasked = scratch.Path() / "unasked";
    WriteIn(unasked, MCProgramSwap::SetupFile, R"({"level": 3})");
    CHECK(MCGameFolder::OffersDownload(*disk, unasked, ownsAny));
}

/// <summary>
/// The rule the Windows setup and the game share for what a folder holds of a setup's install
/// (MCContentUpdater::SetupInstallOf; the setup's HoldsInstall and HoldsSetupRecord): kept with the player's answers or
/// the installed content, the program there or not; unasked with the setup's record alone; else nothing. The setup's
/// own test on Windows (setup_test.ps1) makes each of these folders and checks the setup's way with it.
/// </summary>
TEST_CASE("launcher: a setup's install is kept by its answers or content, unasked by its record alone")
{
    using MCContentUpdater::MCSetupInstall;
    const ScratchFolder scratch("setup-install-of");
    const std::unique_ptr<MCUpdateDisk> disk = MakeDisk();
    const auto of = [&](const std::filesystem::path& folder)
    { return MCContentUpdater::SetupInstallOf(*disk, folder); };

    CHECK(of(scratch.Path() / "gone") == MCSetupInstall::None);
    const std::filesystem::path empty = scratch.Path() / "emptied";
    std::filesystem::create_directories(empty);
    CHECK(of(empty) == MCSetupInstall::None);
    const std::filesystem::path programAlone = scratch.Path() / "program alone";
    WriteIn(programAlone, "MCRedux.exe", "a program");
    CHECK(of(programAlone) == MCSetupInstall::None);

    const std::filesystem::path unasked = scratch.Path() / "unasked";
    WriteIn(unasked, MCProgramSwap::SetupFile, R"({"level": 3})");
    WriteIn(unasked, "MCRedux.exe", "a program");
    CHECK(of(unasked) == MCSetupInstall::Unasked);

    const std::filesystem::path answered = scratch.Path() / "answered";
    WriteIn(answered, MCProgramSwap::SetupFile, R"({"level": 3})");
    REQUIRE(MCContentUpdater::Choose(*disk, answered, {}));
    CHECK(of(answered) == MCSetupInstall::Kept);

    // Content installed, the program taken (an antivirus): still kept.
    const std::filesystem::path installed = scratch.Path() / "installed";
    MCInstalled::MCRecord record;
    record.Release = 1;
    WriteIn(installed, MCInstalled::RecordPath, MCInstalled::Text(record));
    CHECK(of(installed) == MCSetupInstall::Kept);

    // A folder by a file's name isn't the file (the setup's FileExists says the same).
    const std::filesystem::path folderNamed = scratch.Path() / "folder named";
    std::filesystem::create_directories(folderNamed / std::filesystem::path(MCContentUpdater::ChosenFile));
    CHECK(of(folderNamed) == MCSetupInstall::None);

    // An install with content but its game deleted is kept: not offered the download, and a launcher's match plays the
    // launcher's copy as it is, without updates.
    CHECK(!MCGameFolder::OffersDownload(*disk, installed, [](const std::filesystem::path&) { return true; }));
    const std::filesystem::path launcher = scratch.Path() / "launcher";
    WriteIn(launcher, "SYSTEM.CFG", "FITini\nFITend\n");
    const MCGameFolder::MCPlayed played =
        MCGameFolder::Played(*disk, launcher, true, "-player ANN -join 127.0.0.1:28800", installed);
    CHECK(played.Game == launcher);
    CHECK(!played.Updates);
}

/// <summary>
/// Linux's download goes into a folder of its own: absent, or empty but for the updater's folder, not a link and one that
/// can be written to. One begun or installed there before goes on in it, whatever it holds, unless its record can't be
/// read.
/// </summary>
TEST_CASE("launcher: a new download needs an empty folder of its own; one begun or installed before goes on in it")
{
    const ScratchFolder scratch("download-ready");
    const std::unique_ptr<MCUpdateDisk> disk = MakeDisk();
    const std::filesystem::path install = scratch.Path() / "MechCommander Gold";
    constexpr auto& Write = MCContentFixture::Write;
    const auto refused = [&](const std::filesystem::path& folder, std::string_view why)
    {
        const auto ready = MCGameFolder::DownloadReady(*disk, folder);
        REQUIRE(!ready.has_value());
        CHECK(ready.error().starts_with("The game can't be downloaded: "));
        CHECK(ready.error().contains(why));
    };

    // Absent; then with the updater's own folder alone, which the first look made.
    CHECK(MCGameFolder::DownloadReady(*disk, install).has_value());
    CHECK(std::filesystem::is_directory(install / MCFileSystem::FromUtf8(MCContentList::UpdateFolder)));
    CHECK(MCGameFolder::DownloadReady(*disk, install).has_value());

    Write(install / "notes.txt", "the player's own");
    refused(install, "MechCommander Gold has other files in it.");
    CHECK_EQ(ReadAll(install / "notes.txt"), std::string("the player's own"));
    Write(scratch.Path() / "file", "a file");
    refused(scratch.Path() / "file", "can't be read");

    const std::filesystem::path empty = scratch.Path() / "empty";
    std::filesystem::create_directories(empty);
    std::error_code linkError;
    std::filesystem::create_directory_symlink(empty, scratch.Path() / "link", linkError);

    if (!linkError)
    {
        refused(scratch.Path() / "link", "link is a link to another folder.");
        CHECK(std::filesystem::is_empty(empty));
    }

#ifndef _WIN32
    const std::filesystem::path kept = scratch.Path() / "kept";
    std::filesystem::create_directories(kept);
    std::filesystem::permissions(kept, std::filesystem::perms::owner_read | std::filesystem::perms::owner_exec);
    refused(kept, "can't write to");
    std::filesystem::permissions(kept, std::filesystem::perms::owner_all);
#endif

    // An HD choice alone, as HD OPTIONS keeps in a copy of the player's own, makes it no download's.
    REQUIRE(MCContentUpdater::Choose(*disk, install, {"game", "hd"}));
    refused(install, "MechCommander Gold has other files in it.");

    // Begun: what it holds is the download's.
    REQUIRE(MCContentUpdater::BeginInstall(*disk, install));
    CHECK(MCGameFolder::DownloadReady(*disk, install).has_value());

    // Installed, its game lost since; and with a record that can't be read, which nothing can be planned from.
    MCInstalled::MCRecord record;
    record.Release = 1;
    WriteIn(install, MCInstalled::RecordPath, MCInstalled::Text(record));
    CHECK(MCGameFolder::DownloadReady(*disk, install).has_value());
    WriteIn(install, MCInstalled::RecordPath, "not a record");
    refused(install, "installed.json");
}

/// <summary>
/// Linux's download, the question's or --get-content's, in a folder no download is known in: one that's fit for a new one
/// then awaits it, as a first start's does. The player's own copy has nothing to get, an HD choice kept in it or not, and
/// one that has lost its SYSTEM.CFG is refused: nothing is written into either. One with content installed before stays
/// as it is.
/// </summary>
TEST_CASE("launcher: Linux's download begins only in a folder of its own, never in the player's own copy")
{
    const ScratchFolder scratch("begin-download");
    const std::unique_ptr<MCUpdateDisk> disk = MakeDisk();
    constexpr auto& Contents = MCContentFixture::FolderContents;

    const std::filesystem::path own = MakeInstall(scratch.Path() / "own");
    WriteIn(own, "data/mine.fit", "the player's own");
    const auto whole = Contents(own);
    CHECK(MCGameFolder::BeginDownload(*disk, own) == false);
    CHECK(Contents(own) == whole);

    // Put where the download was offered while the question stood, and picked there: it's played, not downloaded over.
    MCPlayedQuestion question;
    MCGameFolder::MCAskOptions options = question.Options();
    options.Picked = own;
    question.Presses = {"CHOOSE FOLDER..."};
    const auto picked = MCGameFolder::Ask({}, own, options);
    REQUIRE(picked.has_value());
    REQUIRE(*picked == own);
    CHECK(MCGameFolder::BeginDownload(*disk, *picked) == false);
    CHECK(Contents(own) == whole);

    REQUIRE(MCContentUpdater::Choose(*disk, own, {"game", "hd"}));
    const auto withHd = Contents(own);
    CHECK(MCGameFolder::BeginDownload(*disk, own) == false);
    CHECK(!MCContentUpdater::InstallBegun(*disk, own));
    CHECK(Contents(own) == withHd);

    // An update waiting in it is still to go in.
    const std::filesystem::path waits = MakeInstall(scratch.Path() / "waits");
    WriteIn(waits, MCContentSwap::ReadyFile, "{}");
    CHECK(MCGameFolder::BeginDownload(*disk, waits) == true);
    CHECK(!MCContentUpdater::InstallBegun(*disk, waits));

    std::filesystem::remove(own / "SYSTEM.CFG");
    const auto lost = Contents(own);
    const auto refused = MCGameFolder::BeginDownload(*disk, own);
    REQUIRE(!refused.has_value());
    CHECK(refused.error().contains("own has other files in it."));
    CHECK(Contents(own) == lost);
    CHECK(!MCContentUpdater::InstallBegun(*disk, own));

    // Begun, it stays so whatever HD is chosen since (PLAY WITHOUT HD, where the disk is too small for it).
    const std::filesystem::path fresh = scratch.Path() / "fresh";
    REQUIRE(MCGameFolder::BeginDownload(*disk, fresh) == true);
    CHECK(MCContentUpdater::AwaitsInstall(*disk, fresh));
    REQUIRE(MCContentUpdater::Choose(*disk, fresh, {"game", "hd"}));
    CHECK(MCContentUpdater::InstallBegun(*disk, fresh));

    const std::filesystem::path installed = scratch.Path() / "installed";
    MCInstalled::MCRecord record;
    record.Release = 1;
    WriteIn(installed, MCInstalled::RecordPath, MCInstalled::Text(record));
    const auto before = Contents(installed);
    CHECK(MCGameFolder::BeginDownload(*disk, installed) == true);
    CHECK(Contents(installed) == before);
}

/// <summary>
/// Linux's desktops may show no message box (Wayland without zenity) and no folder dialog: the question is then asked in
/// the game's own window, and what's in the way of an answer is said there as it's asked again.
/// </summary>
TEST_CASE("launcher: with no message box or folder dialog the game's own window asks which copy to play, and says "
          "what's in the way")
{
    using Words = MCPlayedQuestion::Words;
    const ScratchFolder scratch("own-window");
    const std::filesystem::path install = scratch.Path() / "MechCommander Gold";
    MCPlayedQuestion question;
    auto& [presses, texts, buttonsShown] = question;
    MCGameFolder::MCAskOptions options = question.Options();
    options.Notice = "Some of it is lost.";
    options.Ready = [&] { return MCGameFolder::DownloadReady(*MakeDisk(), install); };

    // The download refused, then no folder dialog, then the window closed: the player quits.
    MCContentFixture::Write(install / "notes.txt", "the player's own");
    presses = {"DOWNLOAD", "CHOOSE FOLDER..."};
    const auto closed = MCGameFolder::Ask({}, install, options);
    REQUIRE(closed.has_value());
    CHECK(closed->empty());
    REQUIRE_EQ(texts.size(), size_t{3});
    CHECK((buttonsShown.front() == Words{"DOWNLOAD", "CHOOSE FOLDER...", "QUIT"}));
    CHECK(texts[0].starts_with("Some of it is lost.\n\nMechCommander Redux plays your copy"));
    CHECK(texts[1].starts_with("The game can't be downloaded: "));
    CHECK(texts[1].contains("has other files in it.\n\nMechCommander Redux plays your copy"));
    CHECK(texts[2].starts_with("This desktop can't show a folder dialog."));

    // Out of the way, the download is the answer.
    std::filesystem::remove(install / "notes.txt");
    presses = {"DOWNLOAD"};
    const auto downloaded = MCGameFolder::Ask({}, install, options);
    REQUIRE(downloaded.has_value());
    CHECK(*downloaded == install);

    // Copies found: each by its number and its folder's name.
    const std::vector<std::filesystem::path> found = {MakeInstall(scratch.Path() / "One"),
                                                      MakeInstall(scratch.Path() / "Two")};
    presses = {"2. Two"};
    const auto chosen = MCGameFolder::Ask(found, std::nullopt, options);
    REQUIRE(chosen.has_value());
    CHECK(*chosen == found[1]);
    CHECK((buttonsShown.back() == Words{"1. One", "2. Two", "OTHER FOLDER...", "QUIT"}));

    // One gone by the time it's picked isn't the answer: it's said, and the question asked again.
    std::filesystem::remove(found[1] / "SYSTEM.CFG");
    presses = {"2. Two", "1. One"};
    const auto other = MCGameFolder::Ask(found, std::nullopt, options);
    REQUIRE(other.has_value());
    CHECK(*other == found[0]);
    CHECK(
        texts.back().starts_with(std::format("There's no MechCommander Gold in {}.", MCFileSystem::ToUtf8(found[1]))));

    // With no window of its own (the Mac, Windows) it can't be asked, and says so.
    const auto unasked = MCGameFolder::Ask(found, std::nullopt, {.NoSystemWindows = true});
    REQUIRE(!unasked.has_value());
    CHECK(unasked.error().starts_with("Couldn't ask where MechCommander Gold is"));
}

/// <summary>
/// A first download stopped partway has MCX.EXE and SYSTEM.CFG in the updater's own folder, which looks like an install.
/// Linux's search never takes it for one, and its question goes on with the download in the folder picked.
/// </summary>
TEST_CASE("launcher: an unfinished download is gone on with in the folder picked, and its staged files are no copy of "
          "the game")
{
    const ScratchFolder scratch("unfinished");
    const std::filesystem::path begun = scratch.Path() / "Games" / "MCG";
    REQUIRE(MCContentUpdater::BeginInstall(*MakeDisk(), begun));
    const std::filesystem::path staged =
        MakeInstall(begun / std::filesystem::path(MCContentSwap::StagedFolder).make_preferred());
    MakeInstall(begun / std::filesystem::path(MCContentList::BackupFolder) / "old");
    constexpr int Depth = 4;
    MCGameFolder::MCSearchAllowance allowance;
    CHECK(MCGameFolder::FindInstalls(scratch.Path(), Depth, allowance).empty());
    CHECK(MCGameFolder::FindInstalls(staged.parent_path(), Depth, allowance).empty());
    CHECK(!allowance.RanOut());
    // (The Mac's own search is as it was.)
    CHECK(std::ranges::contains(MCGameFolder::FindInstalls(scratch.Path(), Depth), staged));

    MCPlayedQuestion question;
    MCGameFolder::MCAskOptions options = question.Options();
    options.Unfinished = [](const std::filesystem::path& folder)
    { return MCContentUpdater::AwaitsInstall(*MakeDisk(), folder); };
    options.Picked = begun;
    question.Presses = {"CHOOSE FOLDER..."};
    const auto goesOn = MCGameFolder::Ask({}, std::nullopt, options);
    REQUIRE(goesOn.has_value());
    CHECK_EQ(MCFileSystem::ToUtf8(*goesOn), MCFileSystem::ToUtf8(begun));

    // Those staged files picked themselves, or the folder they're in, are no copy either.
    for (const std::filesystem::path& updaters : {staged, staged.parent_path()})
    {
        options.Picked = updaters;
        question.Presses = {"CHOOSE FOLDER..."};
        const auto refused = MCGameFolder::Ask({}, std::nullopt, options);
        REQUIRE(refused.has_value());
        CHECK(refused->empty());
        CHECK(question.Texts.back().starts_with(
            std::format("There's no MechCommander Gold in {}.", MCFileSystem::ToUtf8(updaters))));
    }

    // In a build that gets no content there's nothing to go on with, nor a game.
    options.Picked = begun;
    options.Unfinished = nullptr;
    question.Presses = {"CHOOSE FOLDER..."};
    const auto none = MCGameFolder::Ask({}, std::nullopt, options);
    REQUIRE(none.has_value());
    CHECK(none->empty());
    CHECK(question.Texts.back().starts_with("There's no MechCommander Gold in "));
}

/// <summary>
/// A folder picked with more folders in it than a search reads: the one copy found so far may not be the only one, so the
/// question lists it rather than taking it.
/// </summary>
TEST_CASE("launcher: the one copy found in a folder too large to search whole is asked about, not taken")
{
    const ScratchFolder scratch("large");
    const std::filesystem::path first = MakeInstall(scratch.Path() / "0000");
    MCPlayedQuestion question;
    MCGameFolder::MCAskOptions options = question.Options();
    options.Picked = scratch.Path();

    question.Presses = {"CHOOSE FOLDER..."};
    const auto only = MCGameFolder::Ask({}, std::nullopt, options);
    REQUIRE(only.has_value());
    CHECK(*only == first);
    CHECK_EQ(question.Texts.size(), size_t{1});

    for (int i = 0; i < MCGameFolder::MaxFoldersSearched; i++)
    {
        std::filesystem::create_directory(scratch.Path() / std::format("between {}", i));
    }

    MakeInstall(scratch.Path() / "zzzz");
    question.Texts.clear();
    question.Presses = {"CHOOSE FOLDER...", "1. 0000"};
    const auto asked = MCGameFolder::Ask({}, std::nullopt, options);
    REQUIRE(asked.has_value());
    CHECK(*asked == first);
    REQUIRE_EQ(question.Texts.size(), size_t{2});
    CHECK(question.Texts.back().starts_with("Which copy of MechCommander Gold"));
}

/// <summary>
/// Once the allowance has run out a Wine wrapper isn't looked into at all, which its drives' folders, looked for before
/// one is read, would be: it counts as unread, whatever is in it.
/// </summary>
TEST_CASE("launcher: a search whose allowance has run out leaves a Wine wrapper unread")
{
    const ScratchFolder scratch("wrappers");
    std::filesystem::create_directories(scratch.Path() / "a");
    std::filesystem::create_directories(scratch.Path() / "b.app");
    MCGameFolder::MCSearchAllowance three(3);
    CHECK(MCGameFolder::FindInstalls(scratch.Path(), 1, three).empty());
    CHECK(!three.RanOut());

    // The folder and "a": nothing's left for the wrapper.
    MCGameFolder::MCSearchAllowance two(2);
    CHECK(MCGameFolder::FindInstalls(scratch.Path(), 1, two).empty());
    CHECK(two.RanOut());
}

// Linux's search of the home folder (MCHomeSearch.h) and what else its start does to find the game, the first tests from
// Lukas-tek-no-logic's Linux build, pull request 7. The Mac's tests have the search too, in folders made for it.
#ifndef _WIN32
/// <summary>
/// The search of a home folder finds installs in ~/Games and in the Wine prefixes there, in ~/.wine and in Steam's Proton
/// prefixes, those once though ~/.steam/steam links to the same folder; not in other folders.
/// </summary>
TEST_CASE("launcher: on Linux the game is found in ~/Games, Wine prefixes and Proton's")
{
    const ScratchFolder scratch("home");
    const std::filesystem::path& home = scratch.Path();
    const std::filesystem::path steam = home / ".local/share/Steam";
    CHECK(FindIn(home).empty());

    const std::vector<std::filesystem::path> expected = {
        MakeInstall(home / "Games" / "MechCommander Gold", true, "system.cfg", "mcx.exe"),
        MakeInstall(home / "Games" / "mechcommander-lutris" / OnDrive),
        MakeInstall(home / "Games/Heroic/Prefixes/default/MCG/pfx" / OnDrive),
        MakeInstall(home / ".wine" / OnDrive),
        MakeInstall(home / ".local/share/bottles/bottles/MCG" / OnDrive),
        MakeInstall(steam / "steamapps/compatdata/2147483649/pfx" / OnDrive),
    };

    MakeInstall(home / "Documents" / "MCX");
    MakeInstall(home / ".wine/drive_c/users/player/MCX");
    MakeInstall(steam / "steamapps/compatdata/1/pfx/drive_c/windows/MCX");
    std::filesystem::create_directories(home / ".steam");
    std::filesystem::create_directory_symlink(steam, home / ".steam" / "steam");
    CheckFound(Resolved(FindIn(home)), Resolved(expected));

    // One prefix alone, as WINEPREFIX names it.
    MCGameFolder::MCSearchAllowance allowance;
    CheckFound(MCHomeSearch::FindInPrefix(home / ".wine", allowance), {home / ".wine" / OnDrive});
    CHECK(MCHomeSearch::FindInPrefix(home / "Documents", allowance).empty());
}

/// <summary>
/// The whole search has one allowance of folders to read, its parts sharing it. Once it runs out, the one copy found may
/// not be the only one, so it isn't taken unasked.
/// </summary>
TEST_CASE("launcher: on Linux the whole search shares one allowance; the one copy found before it ran out isn't taken")
{
    const ScratchFolder scratch("allowance");
    const std::filesystem::path& home = scratch.Path();
    const std::filesystem::path first = MakeInstall(home / "Games" / "A");
    const std::filesystem::path second = MakeInstall(home / ".wine" / OnDrive);
    CheckFound(FindIn(home), {first, second});

    // ~/Games and A: nothing's left for Wine's prefix.
    MCGameFolder::MCSearchAllowance two(2);
    CheckFound(MCHomeSearch::Find(home, two), {first});
    CHECK(two.RanOut());

    CHECK(MCGameFolder::MCFound{.Installs = {first}}.Only() == first);
    CHECK((MCGameFolder::MCFound{.Installs = {first}, .CutShort = true}.Only().empty()));
    CHECK((MCGameFolder::MCFound{.Installs = {first, second}}.Only().empty()));
    CHECK(MCGameFolder::MCFound().Only().empty());
}

/// <summary>
/// Once the allowance has run out nothing more is asked of the disk, which may be a slow network folder: here the file of
/// a Lutris game that can't be read, which the log would name.
/// </summary>
TEST_CASE("launcher: on Linux the search asks nothing more of the disk once its allowance has run out")
{
    const ScratchFolder scratch("ran-out");
    const std::filesystem::path& home = scratch.Path();
    const std::filesystem::path games = home / ".config/lutris/games";
    constexpr std::string_view Unread = "Lutris's ";
    const std::filesystem::path first = MakeInstall(home / "A");
    MakeInstall(home / "B");
    MCContentFixture::Write(games / "a.yml", "game:\n  exe: ~/A/MCX.EXE\n");
    MCContentFixture::Write(games / "b.yml", "game:\n  exe: ~/B/MCX.EXE\n");
    MCContentFixture::Write(games / "c.yml", "game:\n  exe: ~/A/MCX.EXE\n");
    std::filesystem::permissions(games / "c.yml", std::filesystem::perms::none);

    // Lutris's folder and A: B is one too many, and c.yml comes after it.
    const MCFirstStart::MCStartLog log;
    MCGameFolder::MCSearchAllowance two(2);
    CheckFound(MCHomeSearch::Find(home, two), {first});
    CHECK(two.RanOut());
    CHECK(!log.Text().contains(Unread));

    // (An account that reads every file, a container's root, has nothing in the log either way.)
    if (std::ifstream(games / "c.yml").fail())
    {
        MCGameFolder::MCSearchAllowance plenty;
        CHECK_EQ(MCHomeSearch::Find(home, plenty).size(), size_t{2});
        CHECK(log.Text().contains(Unread));
    }
}

/// <summary>
/// The games set up in Lutris are followed to their program's folder and their Wine prefix, outside ~/Games too, however
/// Lutris spells the paths: broken over lines, quoted, escaped, or relative to the prefix. Only the "game" section
/// counts, and files that can't be read are passed over.
/// </summary>
TEST_CASE("launcher: on Linux the game is found where Lutris's games are")
{
    const ScratchFolder scratch("lutris");
    const std::filesystem::path home = scratch.Path() / "home";
    const std::filesystem::path other = scratch.Path() / "other disk";
    const std::string root = MCFileSystem::ToUtf8(other);
    const std::filesystem::path games = home / ".config/lutris/games";
    constexpr auto& Write = MCContentFixture::Write;

    const std::vector<std::filesystem::path> expected = {
        MakeInstall(other / "Mod"),
        MakeInstall(other / "prefix" / OnDrive),
        MakeInstall(other / "beside" / "MCG"),
        MakeInstall(other / "a long name" / "MCX"),
        MakeInstall(other / "it's: #1"),
        MakeInstall(other / std::filesystem::path(u8"\u0141\u00F3d\u017A mecha")),
        MakeInstall(other / "relative" / "Deep/er/than/a/drive/is/searched"),
        MakeInstall(home / "Own"),
        MakeInstall(other / "data"),
        MakeInstall(other / "flatpak"),
    };

    // The program needn't be MCX.EXE; the installer's own "game" and "prefix", further in, don't count.
    Write(games / "mod.yml", "game:\n  exe: " + root + "/Mod/MCX1440x900.EXE\n  prefix: " + root +
                                 "/prefix\ngame_slug: mcg\nscript:\n  game:\n    exe: " + root +
                                 "/Unnamed/MCX.EXE\n  prefix: " + root + "/Unnamed\n");
    Write(games / "beside.yml", "game:\r\n  args: ''\r\n  exe: " + root + "/beside/launcher.exe\r\n");
    Write(games / "folded.yml", "game:\n  exe: " + root + "/a long\n    name/MCX/MCX.EXE\n");
    Write(games / "single.yml", "game:\n  exe: '" + root + "/it''s:\n    #1/MCX.EXE'\n");
    Write(games / "double.yml", "game:\n  exe: \"" + root + "/\\u0141\\xF3d\\u017A\\\n    \\ mecha/MCX.EXE\"\n");
    Write(games / "relative.yml",
          "game:\n  exe: Deep/er/than/a/drive/is/searched/MCX.EXE\n  prefix: " + root + "/relative\n");
    Write(games / "home.yml", "game:\n  exe: ~/Own/MCX.EXE\n");
    Write(home / ".local/share/lutris/games/data.yml", "game:\n  exe: " + root + "/data/MCX.EXE\n");
    Write(home / ".var/app/net.lutris.Lutris/config/lutris/games/flatpak.yml",
          "game:\n  exe: " + root + "/flatpak/MCX.EXE\n");

    MakeInstall(other / "Unnamed");
    Write(games / "notes.txt", "game:\n  exe: " + root + "/Unnamed/MCX.EXE\n");
    Write(games / "empty.yml", "");
    Write(games / "binary.yml", std::string_view("\0\xFF\n:\n  \0", 8));
    Write(games / "novalue.yml", "game:\n  exe:\n  prefix\n");
    Write(games / "open.yml", "game:\n  exe: \"" + root + "/Unnamed/MCX.EXE\n  prefix: '" + root + "/Unnamed");
    Write(games / "escape.yml", "game:\n  exe: \"" + root + "/Unnamed/\\u01\"\n  prefix: \"\\");
    Write(games / "zero.yml", "game:\n  exe: \"" + root + "/Unnamed/\\x00/MCX.EXE\"\n");
    Write(games / "missing.yml", "game:\n  exe: " + root + "/Gone/MCX.EXE\n  prefix: " + root + "/Gone\n");
    std::filesystem::create_directories(games / "folder.yml");
    std::filesystem::create_symlink(games / "nowhere", games / "link.yml");

    // Wine's link to the whole disk, z:, is never gone through.
    std::filesystem::create_directories(other / "prefix" / "dosdevices");
    std::filesystem::create_directory_symlink(other, other / "prefix" / "dosdevices" / "z:");
    Write(games / "drive.yml", "game:\n  exe: " + root + "/prefix/dosdevices/z:/Unnamed/MCX.EXE\n");
    Write(games / "relativedrive.yml", "game:\n  exe: dosdevices/z:/launcher.exe\n  prefix: " + root + "/prefix\n");
    CheckFound(FindIn(home), expected);
}

/// <summary>
/// Two folders whose names differ only by case are two on a disk that tells them apart (Linux's), and a copy in each is
/// found; on one that doesn't (most Macs') they're one folder, whose copy is found once.
/// </summary>
TEST_CASE("launcher: copies in folders that differ only by case are each found, once")
{
    const ScratchFolder scratch("case");
    const std::filesystem::path& home = scratch.Path();
    const std::filesystem::path drive = home / ".wine" / "drive_c";
    std::vector<std::filesystem::path> expected = {MakeInstall(home / "Games" / "MCG"),
                                                   MakeInstall(drive / "Games" / "MCX")};
    const std::vector<std::filesystem::path> lower = {
        MakeInstall(home / "Games" / "mcg", true, "system.cfg", "mcx.exe"),
        MakeInstall(drive / "games" / "MCX", true, "system.cfg", "mcx.exe")};

    if (!std::filesystem::equivalent(expected.front(), lower.front()))
    {
        expected.insert(expected.end(), lower.begin(), lower.end());
    }

    CheckFound(FindIn(home), expected);
}
#endif

#ifdef __linux__
/// <summary>MCREDUX_CHOOSE_FOLDER asks for the game's folder again, unless it's empty.</summary>
TEST_CASE("launcher: on Linux an environment variable asks for the game folder again")
{
    constexpr const char* Variable = "MCREDUX_CHOOSE_FOLDER";
    const MCSdlVariable none(Variable, std::nullopt);
    CHECK(!MCGameFolder::ChoiceRequested());

    {
        const MCSdlVariable empty(Variable, "");
        CHECK(!MCGameFolder::ChoiceRequested());
    }

    const MCSdlVariable set(Variable, "1");
    CHECK(MCGameFolder::ChoiceRequested());
}

/// <summary>
/// A Wayland desktop's message box is another program, zenity (SDL's Wayland_ShowMessageBox): where it isn't installed the
/// question is asked all the same, in the game's own window.
/// </summary>
TEST_CASE_ISOLATED("launcher: on a Wayland desktop without zenity the question is in the game's own window")
{
    const ScratchFolder scratch("no-zenity");
    const MCSdlVariable driver(SDL_HINT_VIDEO_DRIVER, "wayland");
    // Where the system looks for zenity, and where SDL does.
    const MCVariable path("PATH", scratch.Path().string());
    const MCSdlVariable sdlPath("PATH", scratch.Path().string());
    REQUIRE(SDL_WasInit(SDL_INIT_VIDEO) == 0);
    MCPlayedQuestion question{.Presses = {"DOWNLOAD"}};
    MCGameFolder::MCAskOptions options = question.Options();
    options.NoSystemWindows = false;
    const std::filesystem::path install = scratch.Path() / "MechCommander Gold";
    const auto asked = MCGameFolder::Ask({}, install, options);
    REQUIRE(asked.has_value());
    CHECK(*asked == install);
    CHECK_EQ(question.Texts.size(), size_t{1});
}

/// <summary>
/// In an AppImage the program's folder is the AppImage's, not the one it's opened at. Another program's AppImage, whose
/// variables the game inherits when started from it, doesn't count.
/// </summary>
TEST_CASE("launcher: in an AppImage the program's folder is the AppImage's")
{
    const ScratchFolder scratch("appimage");
    const std::filesystem::path own = MCFileSystem::FromUtf8(SDL_GetBasePath());
    const std::filesystem::path appImage = scratch.Path() / "MechCommander-Redux-HD.AppImage";
    MCContentFixture::Write(appImage, "the AppImage");

    {
        const MCVariable folder("APPDIR", std::nullopt);
        const MCVariable file("APPIMAGE", std::nullopt);
        CHECK(MCGameFolder::ProgramFolder() == own);
    }

    const MCVariable file("APPIMAGE", appImage.string());

    {
        const MCVariable folder("APPDIR", std::nullopt);
        CHECK(MCGameFolder::ProgramFolder() == own);
    }

    {
        const MCVariable folder("APPDIR", scratch.Path().string());
        CHECK(MCGameFolder::ProgramFolder() == own);
    }

    const MCVariable folder("APPDIR", own.string());
    CHECK(MCGameFolder::ProgramFolder() == std::filesystem::canonical(scratch.Path()));
}

/// <summary>
/// The question's download goes in the player's own folder, not the program's (an AppImage's can't be written to). Offered
/// while there's none, it's found there at the next start, with the prefix WINEPREFIX names and the home folder's copies.
/// </summary>
TEST_CASE(
    "launcher: on Linux the game's download is in the player's own folder, and found with the home folder's copies")
{
    const ScratchFolder scratch("places");
    const MCSdlVariable data("XDG_DATA_HOME", (scratch.Path() / "data").string());
    const MCSdlVariable home("HOME", (scratch.Path() / "home").string());
    const MCSdlVariable prefix("WINEPREFIX", (scratch.Path() / "prefix").string());
    const std::unique_ptr<MCUpdateDisk> disk = MakeDisk();
    const auto anyones = [](const std::filesystem::path&) { return true; };

    const std::filesystem::path install = MCGameFolder::InstallFolder();
    CHECK(install == scratch.Path() / "data" / "MechCommander Redux" / "MechCommander Gold");
    CHECK(MCGameFolder::OffersDownload(*disk, install, anyones));
    const size_t before = MCGameFolder::FindInUsualPlaces().Installs.size();

    MakeInstall(install);
    const std::filesystem::path wine = MakeInstall(scratch.Path() / "prefix" / OnDrive);
    const std::filesystem::path games = MakeInstall(scratch.Path() / "home" / "Games" / "MCG");
    CHECK(!MCGameFolder::OffersDownload(*disk, install, anyones));
    const std::vector<std::filesystem::path> found = MCGameFolder::FindInUsualPlaces().Installs;
    REQUIRE_EQ(found.size(), before + 3);
    // (The tests' own folder may hold a game: it comes first.)
    CheckFound({found.end() - 3, found.end()}, {install, wine, games});
}
#endif

/// <summary>The chosen folder is remembered in the user folder, accented letters and all; none is empty.</summary>
TEST_CASE("launcher: the chosen game folder is remembered for the next start")
{
    const ScratchFolder scratch("remember");
    const std::filesystem::path user = scratch.Path() / "user";
    CHECK(MCGameFolder::Remembered(user).empty());

    const std::filesystem::path game = scratch.Path() / std::filesystem::path(u8"Jeux vidéo") / "MechCommander Gold";
    CHECK(MCGameFolder::Remember(user, game).empty());
    CHECK(MCGameFolder::Remembered(user) == game);

    const std::filesystem::path other = scratch.Path() / "MCG";
    CHECK(MCGameFolder::Remember(user, other).empty());
    CHECK(MCGameFolder::Remembered(user) == other);
}

/// <summary>
/// A folder the start came to by itself is remembered only while nothing else has been: not over the choice another start
/// made as this one ran, nor over a copy chosen before, whose disk may be away.
/// </summary>
TEST_CASE("launcher: a game folder the start came to by itself never takes a choice's place")
{
    const ScratchFolder scratch("remember-found");
    const std::filesystem::path user = scratch.Path() / "user";
    const std::filesystem::path found = scratch.Path() / "found";
    // (Never made: its disk is away.)
    const std::filesystem::path choice = scratch.Path() / "disk" / "choice";

    // Nothing remembered: it is.
    CHECK(MCGameFolder::RememberFound(user, found).empty());
    CHECK(MCGameFolder::Remembered(user) == found);

    CHECK(MCGameFolder::Remember(user, choice).empty());
    CHECK(MCGameFolder::RememberFound(user, found).empty());
    CHECK(MCGameFolder::Remembered(user) == choice);
}

/// <summary>
/// The first start copies what the original wrote (Windows' VirtualStore copy of the game folder) into the user folder,
/// never over the user folder's own files; later starts copy nothing, so a save deleted in Redux stays deleted. Off
/// Windows there's no VirtualStore.
/// </summary>
TEST_CASE("launcher: the first start carries over the original's settings and saves")
{
    const ScratchFolder scratch("carry-over");
    const std::filesystem::path store = scratch.Path() / "store";
    const std::filesystem::path user = scratch.Path() / "user";
    const std::filesystem::path saves = std::filesystem::path("data") / "savegame";
    std::filesystem::create_directories(store / saves);
    std::filesystem::create_directories(user / saves);
    std::ofstream(store / "prefs.cfg") << "the original's settings";
    std::ofstream(store / saves / "mine.sav") << "the original's save";
    std::ofstream(store / saves / "both.sav") << "the original's other save";
    std::ofstream(user / saves / "both.sav") << "Redux's save";

    CHECK(MCGameFolder::CarryOver(store, user).empty());
    CHECK_EQ(ReadAll(user / "prefs.cfg"), std::string("the original's settings"));
    CHECK_EQ(ReadAll(user / saves / "mine.sav"), std::string("the original's save"));
    CHECK_EQ(ReadAll(user / saves / "both.sav"), std::string("Redux's save"));

    // A later start, the user folder without a PREFS.CFG of its own even.
    std::filesystem::remove(user / saves / "mine.sav");
    std::filesystem::remove(user / "prefs.cfg");
    CHECK(MCGameFolder::CarryOver(store, user).empty());
    CHECK(!std::filesystem::exists(user / saves / "mine.sav"));
    CHECK(!std::filesystem::exists(user / "prefs.cfg"));

    const std::filesystem::path game = scratch.Path() / "game";
    std::filesystem::create_directories(game);
    CHECK(MCGameFolder::VirtualStore(game).empty());

#if defined(_WIN32)
    // On Windows, a folder on the system drive whose VirtualStore copy exists has it: the test's folder as it would be
    // there, as the temp folder may be on another drive.
    const std::filesystem::path there =
        MCFileSystem::FromUtf8(std::format("{}\\", SDL_getenv("SystemDrive"))) / game.relative_path();
    const std::filesystem::path virtualStore = MCFileSystem::FromUtf8(SDL_getenv("LOCALAPPDATA")) / "VirtualStore";
    const std::filesystem::path copy = virtualStore / game.relative_path();
    // The outermost folder the test makes there, removed after.
    std::filesystem::path made = copy;

    while (made.parent_path() != virtualStore && !std::filesystem::exists(made.parent_path()))
    {
        made = made.parent_path();
    }

    std::filesystem::create_directories(copy);
    CHECK(MCGameFolder::VirtualStore(there) == copy);
    std::filesystem::remove_all(made);
#endif
}

/// <summary>Copies are named by their Wine wrapper, their CrossOver bottle, or else their folder.</summary>
TEST_CASE("launcher: copies of the game are told apart by wrapper, bottle or folder")
{
    const std::filesystem::path install = std::filesystem::path("Program Files") / "MicroProse" / "MCX";
    CHECK_EQ(MCGameFolder::Label(std::filesystem::path("Applications") / "MechCommander Gold.app" / "Contents" /
                                 "Resources" / "drive_c" / install),
             std::string("MechCommander Gold.app"));
    CHECK_EQ(MCGameFolder::Label(std::filesystem::path("Library") / "Application Support" / "CrossOver" / "Bottles" /
                                 "MCG" / "drive_c" / install),
             std::string("MCG bottle"));
    CHECK_EQ(MCGameFolder::Label(std::filesystem::path("Games") / "MechCommander Gold"),
             std::string("MechCommander Gold"));
}
