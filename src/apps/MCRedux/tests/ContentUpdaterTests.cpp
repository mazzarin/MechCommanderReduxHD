#include "stdafx.h"
#include "MCContentFixture.h"
#include "MCFakeUpdaterBackend.h"
#include "MCMenusPictures.h"
#include "../MCContentAtStart.h"
#include "../MCFirstStart.h"
#include "../MCFirstStartPainting.h"
#include "../MCGameFolder.h"
#include "../MCHttpGet.h"
#include "MCTest.h"
#include "MCTestVersion.h"
#include "MCTestGuest.h"
#include "MCTestHost.h"
#include "RemadeScreens.h"
#include "ScreenInput.h"
#include "TestGame.h"
#include "gui/MCGuiFont.h"
#include "gui/MCGuiGlobals.h"
#include "logistics/MCCampaignsMenu.h"
#include "logistics/MCMainMenuModel.h"
#include "logistics/MCMainMenuScreen.h"
#include "logistics/MCMenuScreens.h"
#include "logistics/MCPrefsScreen.h"
#include "logistics/MCQuestionWindow.h"
#include "logistics/MCMenuDialog.h"
#include "logistics/MCSettingsModel.h"
#include "logistics/MCUpdateModel.h"
#include "logistics/MCUpdateScreen.h"
#include "main/MCFanCampaign.h"
#include "main/MCGameContext.h"
#include "main/MCLogistics.h"
#include "main/MCUpdater.h"
#include "network/MCIntroNote.h"
#include "network/MCLobbyUpdate.h"
#include "network/MCMultiPlayer.h"
#include "network/MCRejoinNote.h"
#include "platform/MCDisplay.h"
#include "platform/MCFileSystem.h"
#include "platform/MCServices.h"
#include "platform/MCInput.h"
#include "platform/MCSecureFailure.h"
#include "platform/MCSocket.h"
#include "update/MCContentRemoval.h"
#include "update/MCContentSwap.h"
#include "update/MCContentUpdater.h"
#include "update/MCHttpSource.h"
#include "update/MCProgramSwap.h"
#include "update/MCReleaseHosts.h"
#include "update/MCSetupBackend.h"
#include "update/MCSyncedFolder.h"
#include "update/MCUpdatePlace.h"
#include "update/MCUpdateWork.h"
#include "update/MCUpdateDisk.h"
#include "update/MCUpdateJson.h"
#include "update/MCUpdateLock.h"
#include "ui/MCMenusStyle.h"
#include "ui/MCRmlChecks.h"
#include "ui/MCRmlLayer.h"
#include "ui/MCRmlMenus.h"

#include <RmlUi/Core/Element.h>
#include <RmlUi/Core/ElementUtilities.h>
#include <condition_variable>
#include <fstream>
#include <mutex>
#include <thread>

// The game's own updater (update/MCContentUpdater.h, main/MCUpdater.h) and its locks (update/MCUpdateLock.h): a
// release hosted in a folder as the release script lays it out, checked against the root key, planned, staged and
// armed; the program's backend (Sparkle on the Mac) held to release.json's build and armed with the content, neither
// half going in without the other; a skip kept; another copy kept from swapping under a running one, and from staging
// beside it. The HD pack got and removed at the release installed (HD OPTIONS), an update planned for the sets chosen,
// and the first start's install into a folder an installer prepared, with its window (MCFirstStart.h). The art a
// program installed alone came for (a list in a format its old game couldn't read), not fetched before the game opens
// and downloaded by itself once it's open; while it isn't in, the main menu's foot and a notice at a mission's briefing
// or a match's room say the game shows the old art.

namespace
{
    using namespace MCContentFixture;
    using MCTestUpdater::FramesUntil;
    using MCTestUpdater::LookAgain;
    using MCTestUpdater::WorkWait;
    using MCUpdater::MCAnswer;
    using MCUpdater::MCLook;
    using MCUpdater::MCStage;

    constexpr std::string_view Group = "mc_content_updater_tests";

    /// <summary>The build the tests run as, a newer one, and its program's size.</summary>
    constexpr uint64_t RunningBuild = 500;
    constexpr uint64_t NewerBuild = 600;
    constexpr uint64_t ProgramSize = 7'000'000;
    /// <summary>The lowest release a Mac's copy may stay on: release 2, whose build is the newer one.</summary>
    const MCReleaseFile::MCRequired RequiredRelease2{.Release = 2, .Builds = {{"mac", NewerBuild}}};
    constexpr std::string_view RunningShown = "0.2.1 (500)";
    constexpr std::string_view ReleaseVersion = "0.2.2";
    /// <summary>A system no release has a program for.</summary>
    constexpr std::string_view OtherPlatform = "linux";
    constexpr std::string_view ReleaseNotes = "New missions.";

    /// <summary>The Mac archive's signature the hosted release.json gives (Sparkle's own checks are the backend's).</summary>
    constexpr MCReleaseFile::MCEdSignature MacSignature = []
    {
        MCReleaseFile::MCEdSignature signature{};
        signature.fill(9);
        return signature;
    }();

    /// <summary>
    /// Release 2 hosted as the release script lays it out (keys.json and release.json signed, the list under lists/),
    /// over a copy of release 1 that records it, and the copy's user folder.
    /// </summary>
    struct MCHostedRelease : MCRelease
    {
        explicit MCHostedRelease(std::string_view name)
            : MCRelease(Group, name), User(Group, std::string(name) + "-user"), ListText(MCContentList::Write(List))
        {
            Write(Host.Path() / "lists" / (MCSha256::Hex(MCSha256::Of(ListText)) + ".json"), ListText);
            Write(Host.Path() / "keys.json", KeyList(Root, 1, {ReleaseKey.Public}));
            Write(Game.Path() / "Redux update" / "installed.json", MCInstalled::Text(Installed));
            Publish(1, 2, RunningBuild);
        }

        /// <summary>
        /// release.json at <paramref name="issue"/>: release <paramref name="number"/> with the list, its program at
        /// <paramref name="build"/> (the Mac's with its archive's signature unless <paramref name="macSigned"/> is false),
        /// and the lowest release a copy may stay on, <paramref name="required"/>.
        /// </summary>
        void Publish(uint64_t issue, uint64_t number, uint64_t build, bool macSigned = true,
                     std::optional<MCReleaseFile::MCRequired> required = std::nullopt) const
        {
            MCReleaseFile::MCRelease release = Entry(number, build);

            if (!macSigned)
            {
                release.Programs["mac"].EdSignatures.clear();
            }

            Publish({.Format = 1, .Issue = issue, .Current = release, .Required = std::move(required)});
        }

        /// <summary>release.json as <paramref name="releases"/>.</summary>
        void Publish(const MCReleaseFile::MCReleases& releases) const
        {
            Write(Host.Path() / "release.json",
                  ReleaseKey.Envelope(MCSignedFile::ReleaseType, MCReleaseFile::ReleasesPayload(releases)));
        }

        /// <summary>Release <paramref name="number"/> with the list, its Mac and Windows programs at <paramref name="build"/>.</summary>
        MCReleaseFile::MCRelease Entry(uint64_t number, uint64_t build) const
        {
            MCReleaseFile::MCRelease release{.Number = number,
                                             .Version = std::string(ReleaseVersion),
                                             .Notes = std::string(ReleaseNotes),
                                             .List = MCSha256::Of(ListText),
                                             .ListSize = ListText.size()};
            release.Programs["mac"] = {.Build = build, .Size = ProgramSize, .EdSignatures = {MacSignature}};
            release.Programs["windows"] = {.Build = build, .Size = ProgramSize};
            return release;
        }

        /// <summary>The copy on a system no release has a program for.</summary>
        MCContentUpdater::MCSetup OtherSetup() const
        {
            MCContentUpdater::MCSetup setup = Setup();
            setup.Platform = std::string(OtherPlatform);
            return setup;
        }

        MCContentUpdater::MCSetup Setup() const
        {
            return {.GameFolder = Game.Path(),
                    .UserFolder = User.Path(),
                    .RootKeys = {Root.Public},
                    .Platform = "mac",
                    .RunningBuild = Build,
                    .RunningVersion = Build == RunningBuild ? std::string(RunningShown)
                                                            : std::format("{}.0 ({})", ReleaseVersion, Build),
                    .Machine = Machine};
        }

        /// <summary>
        /// The release's list is now <paramref name="list"/>, hosted, and release.json names it, at
        /// <paramref name="issue"/>, as release <paramref name="number"/>.
        /// </summary>
        void SetList(MCContentList::MCList list, uint64_t issue = 1, uint64_t number = 2)
        {
            List = std::move(list);
            SetListText(MCContentList::Write(List), issue, number);
        }

        /// <summary>As <see cref="SetList"/>, the list's file being <paramref name="text"/>.</summary>
        void SetListText(std::string text, uint64_t issue = 1, uint64_t number = 2)
        {
            ListText = std::move(text);
            Write(Host.Path() / "lists" / (MCSha256::Hex(MCSha256::Of(ListText)) + ".json"), ListText);
            Publish(issue, number, RunningBuild);
        }

        /// <summary>The machine the copy runs on (its memory not known: the full HD art).</summary>
        MCContentUpdater::MCMachine Machine;

        /// <summary>The build the copy runs (a test puts the new program in by changing it).</summary>
        uint64_t Build = RunningBuild;

        /// <summary>Whether an update is armed, waiting for the next start.</summary>
        bool Armed() const { return MCContentSwap::Waiting(*MakeDisk(), Game.Path()) == true; }

        /// <summary>What the content downloads.</summary>
        uint64_t ContentBytes() { return Plan().DownloadBytes; }

        KeyPair Root{20};
        KeyPair ReleaseKey{21};
        MCScratchFolder User;
        std::string ListText;
    };

    /// <summary>The sets with HD, and without.</summary>
    const MCContentUpdater::MCSets WithHd = {"game", "hd"};
    const MCContentUpdater::MCSets WithoutHd = {"game"};

    /// <summary>The HD file's bytes in release 2.</summary>
    std::string TerrainArchive()
    {
        return Text(MCFilePatchFixture::PatchNew());
    }

    /// <summary>Stages, arms and swaps in <paramref name="offer"/>, as INSTALL and the next start do.</summary>
    void PutInPlace(const MCHostedRelease& release, const MCContentUpdater::MCOffer& offer)
    {
        MCFolderSource source(release.Host.Path());
        const std::unique_ptr<MCUpdateDisk> disk = MakeDisk();
        REQUIRE(MCContentUpdater::Stage(release.Setup(), *disk, source, offer, GoOn).has_value());
        REQUIRE(MCContentUpdater::Arm(release.Setup(), *disk, offer).has_value());
        REQUIRE(MCContentSwap::Run(*disk, release.Game.Path()).Outcome == MCContentSwap::MCOutcome::Swapped);
    }

    /// <summary>The copy brought to release 2, checked and put in place.</summary>
    void UpdateToRelease2(const MCHostedRelease& release)
    {
        MCFolderSource source(release.Host.Path());
        const auto offer = MCContentUpdater::Check(release.Setup(), *MakeDisk(), source);
        REQUIRE(offer.has_value());
        REQUIRE(offer->has_value());
        PutInPlace(release, **offer);
    }

    /// <summary>
    /// <paramref name="sets"/> chosen (the HD art's size by <paramref name="picked"/>), planned against the release
    /// installed, and put in place.
    /// </summary>
    void ChangeSets(const MCHostedRelease& release, const MCContentUpdater::MCSets& sets,
                    MCContentUpdater::MCPicked picked = MCContentUpdater::MCPicked::Machine)
    {
        const std::unique_ptr<MCUpdateDisk> disk = MakeDisk();
        REQUIRE(MCContentUpdater::Choose(*disk, release.Game.Path(), sets, picked).has_value());
        MCFolderSource source(release.Host.Path());
        const auto change = MCContentUpdater::CheckSets(release.Setup(), *disk, source);
        REQUIRE(change.has_value());
        REQUIRE(change->has_value());
        PutInPlace(release, **change);
    }

    /// <summary>The sets the copy's record has.</summary>
    MCContentUpdater::MCSets InstalledSets(const MCHostedRelease& release)
    {
        const auto record = MCInstalled::Read(release.Game.Path());
        REQUIRE(record.has_value());
        return record->Sets;
    }

    /// <summary>A download held until the test lets it go, or until the work is stopped.</summary>
    struct MCGate
    {
        std::atomic<bool> Open = false;
        std::atomic<bool> Reached = false;
    };

    /// <summary>The release's files hosted in a folder, each download held at its gate.</summary>
    class MCHeldSource final : public MCContentStage::MCSource
    {
    public:
        MCHeldSource(std::filesystem::path folder, std::shared_ptr<MCGate> gate)
            : _Inner(std::move(folder)), _Gate(std::move(gate))
        {
        }

        std::expected<void, std::string> Fetch(std::string_view name, const std::filesystem::path& to, uint64_t size,
                                               const std::function<bool(std::span<const char>)>& received) override
        {
            _Gate->Reached = true;

            while (!_Gate->Open)
            {
                if (!received({}))
                {
                    return std::unexpected("stopped");
                }

                std::this_thread::sleep_for(LookAgain);
            }

            return _Inner.Fetch(name, to, size, received);
        }

        std::expected<std::string, std::string> Read(std::string_view name, size_t most) override
        {
            return _Inner.Read(name, most);
        }

    private:
        MCFolderSource _Inner;
        std::shared_ptr<MCGate> _Gate;
    };

    /// <summary>The release's files hosted in a folder; what happens meanwhile comes once its signed files are read.</summary>
    class MCOvertakenSource final : public MCContentStage::MCSource
    {
    public:
        MCOvertakenSource(std::filesystem::path folder, std::function<void()> meanwhile)
            : _Inner(std::move(folder)), _Meanwhile(std::move(meanwhile))
        {
        }

        std::expected<void, std::string> Fetch(std::string_view name, const std::filesystem::path& to, uint64_t size,
                                               const std::function<bool(std::span<const char>)>& received) override
        {
            return _Inner.Fetch(name, to, size, received);
        }

        std::expected<std::string, std::string> Read(std::string_view name, size_t most) override
        {
            return _Inner.Read(name, most);
        }

        std::expected<MCSignedFiles, std::string> ReadSigned(std::string_view keyList, std::string_view releases,
                                                             size_t most) override
        {
            auto read = _Inner.ReadSigned(keyList, releases, most);
            _Meanwhile();
            return read;
        }

    private:
        MCFolderSource _Inner;
        std::function<void()> _Meanwhile;
    };

    /// <summary>A transfer stalled on the network: its downloads wait, saying nothing, until it's cancelled.</summary>
    struct MCStall
    {
        std::mutex Mutex;
        std::condition_variable Changed;
        bool Reached = false;
        bool Cancelled = false;
    };

    /// <summary>The release's files hosted in a folder, each download stalled until the transfer is cancelled.</summary>
    class MCStalledSource final : public MCContentStage::MCSource
    {
    public:
        MCStalledSource(std::filesystem::path folder, std::shared_ptr<MCStall> stall)
            : _Inner(std::move(folder)), _Stall(std::move(stall))
        {
        }

        std::expected<void, std::string> Fetch(std::string_view, const std::filesystem::path&, uint64_t,
                                               const std::function<bool(std::span<const char>)>&) override
        {
            std::unique_lock lock(_Stall->Mutex);
            _Stall->Reached = true;
            _Stall->Changed.notify_all();

            // Never the bytes callback: only a cancel ends it (or the test's own wait, failing it).
            if (!_Stall->Changed.wait_for(lock, WorkWait, [&] { return _Stall->Cancelled; }))
            {
                return std::unexpected("the stalled download was never cancelled");
            }

            return std::unexpected("stopped");
        }

        std::expected<std::string, std::string> Read(std::string_view name, size_t most) override
        {
            return _Inner.Read(name, most);
        }

        void Cancel() override
        {
            const std::lock_guard lock(_Stall->Mutex);
            _Stall->Cancelled = true;
            _Stall->Changed.notify_all();
        }

    private:
        MCFolderSource _Inner;
        std::shared_ptr<MCStall> _Stall;
    };

    /// <summary>
    /// The updater with the release's content and, with <paramref name="program"/>, a stand-in program backend, for the
    /// test's length; RESTART's quits counted.
    /// </summary>
    class MCUpdaterScope
    {
    public:
        MCUpdaterScope(const MCHostedRelease& release, bool program, MCUpdater::MCSourceMaker source = nullptr)
        {
            if (program)
            {
                MCUpdater::SetBackend(std::make_unique<MCTestUpdater::MCFakeBackend>(Program, RunningShown));
            }

            MCUpdater::SetContent(
                release.Setup(), source != nullptr ? std::move(source) : [host = release.Host.Path()]
                                     { return std::make_unique<MCFolderSource>(host); });
            MCUpdater::SetQuit([quits = Quits] { ++*quits; });
        }

        ~MCUpdaterScope()
        {
            MCUpdater::ClearContent();
            MCUpdater::SetBackend(nullptr);
            MCUpdater::SetQuit(nullptr);
        }

        MCUpdaterScope(const MCUpdaterScope&) = delete;
        MCUpdaterScope& operator=(const MCUpdaterScope&) = delete;

        std::shared_ptr<MCTestUpdater::MCBackendLog> Program = std::make_shared<MCTestUpdater::MCBackendLog>();
        std::shared_ptr<int32_t> Quits = std::make_shared<int32_t>(0);
    };

    /// <summary>Runs the updater's frames until its work is done.</summary>
    bool FramesUntilIdle()
    {
        return FramesUntil([] { return !MCUpdater::Working(); });
    }

    MCStage Stage()
    {
        return MCUpdater::Status().Stage;
    }

    /// <summary>Whether a copy could take the staging lock now (none stages).</summary>
    bool StagingFree(const std::filesystem::path& game)
    {
        const std::unique_ptr<MCUpdateLock> lock = MCUpdateLock::Open(game, MCUpdateLock::StagingLock);
        return lock != nullptr && lock->TryExclusive();
    }

    /// <summary>The release found, its program the build <paramref name="build"/> when the backend is to look for it.</summary>
    void CheckUntilFound(MCUpdaterScope& scope, std::optional<uint64_t> build)
    {
        MCUpdater::CheckAtStart();

        if (build)
        {
            REQUIRE(FramesUntil([&] { return !scope.Program->Checks.empty(); }));
            CHECK(scope.Program->Checks.front() == build);
            CHECK(Stage() == MCStage::None);
            MCUpdater::Found(std::format("{}.0 ({})", ReleaseVersion, *build), "Sparkle's own notes.");
        }

        REQUIRE(FramesUntil([] { return Stage() == MCStage::Found; }));
    }
}

TEST_CASE("update lock: running copies share the game's lock and keep the swap out; one copy stages at a time")
{
    MCScratchFolder game(Group, "locks");
    const std::unique_ptr<MCUpdateLock> first = MCUpdateLock::Open(game.Path(), MCUpdateLock::GameLock);
    const std::unique_ptr<MCUpdateLock> second = MCUpdateLock::Open(game.Path(), MCUpdateLock::GameLock);
    REQUIRE(first != nullptr);
    REQUIRE(second != nullptr);
    CHECK(std::filesystem::exists(game.Path() / "Redux update" / "game.lock"));

    // A running copy keeps the swap out, and another runs beside it.
    REQUIRE(first->TryShared());
    CHECK(!second->TryExclusive());
    CHECK(second->TryShared());
    CHECK(!first->TryExclusive());

    // Alone, a copy swaps; meanwhile no other copy swaps.
    first->Release();
    CHECK(second->TryExclusive());
    CHECK(!first->TryExclusive());
    second->Release();

    // One copy stages at a time; one that quits lets go.
    std::unique_ptr<MCUpdateLock> stagingA = MCUpdateLock::Open(game.Path(), MCUpdateLock::StagingLock);
    const std::unique_ptr<MCUpdateLock> stagingB = MCUpdateLock::Open(game.Path(), MCUpdateLock::StagingLock);
    REQUIRE(stagingA != nullptr);
    REQUIRE(stagingB != nullptr);
    CHECK(stagingA->TryExclusive());
    CHECK(!stagingB->TryExclusive());
    stagingA.reset();
    CHECK(stagingB->TryExclusive());
}

TEST_CASE("content swap at a start: another copy running holds the update for a later start; a swap stopped midway "
          "is waited for")
{
    MCRelease release(Group, "start-lock");
    const std::filesystem::path& game = release.Game.Path();
    const MCContentPlan::MCPlan plan = release.Plan();
    MCFolderSource source(release.Host.Path());
    const std::unique_ptr<MCUpdateDisk> disk = MakeDisk();
    REQUIRE(MCContentStage::Stage(*disk, source, game, plan, release.List, GoOn).has_value());
    REQUIRE(MCContentStage::Arm(*disk, game, plan).has_value());

    const std::unique_ptr<MCUpdateLock> running = MCUpdateLock::Open(game, MCUpdateLock::GameLock);
    const std::unique_ptr<MCUpdateLock> starting = MCUpdateLock::Open(game, MCUpdateLock::GameLock);
    REQUIRE(running != nullptr);
    REQUIRE(starting != nullptr);
    REQUIRE(running->TryShared());

    // Another copy runs on (past the start's deadline): the update waits, and the start plays the files as they are,
    // holding the lock shared.
    constexpr std::chrono::milliseconds shortWait{300};
    const MCContentSwap::MCResult held =
        MCContentSwap::RunAtStart(*disk, game, *starting, RunningBuild, std::chrono::steady_clock::now() + shortWait);
    CHECK(held.Outcome == MCContentSwap::MCOutcome::PutBack);
    CHECK(held.Error.find("another copy") != std::string::npos);
    CHECK(MCContentSwap::Waiting(*disk, game) == true);
    CHECK_EQ(Read(game / "data" / "changed.fit"), std::string("changed v1"));
    running->Release();
    CHECK(!running->TryExclusive());
    starting->Release();

    // A swap stopped midway, with another copy still holding the lock: waited for, then stuck past the deadline.
    REQUIRE(disk->Rename(game / "Redux update" / "ready.json", game / "Redux update" / "journal.json"));
    REQUIRE(running->TryShared());
    const MCContentSwap::MCResult stuck =
        MCContentSwap::RunAtStart(*disk, game, *starting, RunningBuild, std::chrono::steady_clock::now() + shortWait);
    CHECK(stuck.Outcome == MCContentSwap::MCOutcome::Stuck);
    running->Release();
    starting->Release();

    // Alone, the start finishes it, and holds the lock shared: another copy runs beside it, none swaps under it.
    CHECK(MCContentSwap::RunAtStart(*disk, game, *starting, RunningBuild).Outcome == MCContentSwap::MCOutcome::Swapped);
    release.CheckIsRelease2();
    CHECK(!running->TryExclusive());
    CHECK(running->TryShared());
}

TEST_CASE("content swap at a start: a copy quitting as the start begins (RESTART) is waited for, then the update "
          "swaps in")
{
    MCRelease release(Group, "start-quitting");
    const std::filesystem::path& game = release.Game.Path();
    const MCContentPlan::MCPlan plan = release.Plan();
    MCFolderSource source(release.Host.Path());
    const std::unique_ptr<MCUpdateDisk> disk = MakeDisk();
    REQUIRE(MCContentStage::Stage(*disk, source, game, plan, release.List, GoOn).has_value());
    REQUIRE(MCContentStage::Arm(*disk, game, plan).has_value());

    const std::unique_ptr<MCUpdateLock> quitting = MCUpdateLock::Open(game, MCUpdateLock::GameLock);
    const std::unique_ptr<MCUpdateLock> starting = MCUpdateLock::Open(game, MCUpdateLock::GameLock);
    REQUIRE(quitting != nullptr);
    REQUIRE(starting != nullptr);
    REQUIRE(quitting->TryShared());
    constexpr std::chrono::milliseconds closing{200};
    std::jthread ends(
        [&]
        {
            std::this_thread::sleep_for(closing);
            quitting->Release();
        });
    CHECK(MCContentSwap::RunAtStart(*disk, game, *starting, RunningBuild).Outcome == MCContentSwap::MCOutcome::Swapped);
    release.CheckIsRelease2();
}

TEST_CASE("content updater: release.json checked, the content planned, staged, armed only when asked, swapped in")
{
    MCHostedRelease release("check");
    MCFolderSource source(release.Host.Path());
    const std::unique_ptr<MCUpdateDisk> disk = MakeDisk();
    const MCContentUpdater::MCSetup setup = release.Setup();

    const auto offer = MCContentUpdater::Check(setup, *disk, source);
    REQUIRE(offer.has_value());
    REQUIRE(offer->has_value());
    const MCContentUpdater::MCOffer& found = **offer;
    CHECK_EQ(found.Release.Number, uint64_t{2});
    CHECK(!found.ProgramBuild.has_value());
    REQUIRE(found.Content != nullptr);
    CHECK_EQ(found.ContentBytes(), release.ContentBytes());
    CHECK(!found.Quiet());
    CHECK_EQ(found.ShownVersion(RunningBuild), std::string("0.2.2 (500)"));

    // update.json keeps the issues read and the copy's rollout number, the same at every check.
    const auto kept = MCReleaseFile::ReadKept(Read(release.User.Path() / "update.json"));
    REQUIRE(kept.has_value());
    CHECK_EQ(kept->KeyListIssue, uint64_t{1});
    CHECK_EQ(kept->ReleaseIssue, uint64_t{1});
    REQUIRE(kept->RolloutNumber.has_value());

    // Staged, nothing waits for the next start until it's armed (the program's half comes in first).
    REQUIRE(MCContentUpdater::Stage(setup, *disk, source, found, GoOn).has_value());
    CHECK(!release.Armed());
    REQUIRE(MCContentUpdater::Arm(setup, *disk, found).has_value());
    CHECK(release.Armed());

    // While it waits, the check offers nothing more.
    const auto waiting = MCContentUpdater::Check(setup, *disk, source);
    REQUIRE(waiting.has_value());
    CHECK(!waiting->has_value());
    CHECK(MCContentSwap::Run(*disk, release.Game.Path()).Outcome == MCContentSwap::MCOutcome::Swapped);
    release.CheckIsRelease2();

    // Installed: nothing new.
    const auto again = MCContentUpdater::Check(setup, *disk, source);
    REQUIRE(again.has_value());
    CHECK(!again->has_value());
    const auto keptAgain = MCReleaseFile::ReadKept(Read(release.User.Path() / "update.json"));
    REQUIRE(keptAgain.has_value());
    CHECK(keptAgain->RolloutNumber == kept->RolloutNumber);

    // A newer program for the same content: the program alone.
    release.Publish(2, 2, NewerBuild);
    const auto program = MCContentUpdater::Check(setup, *disk, source);
    REQUIRE(program.has_value());
    REQUIRE(program->has_value());
    CHECK((*program)->ProgramBuild == NewerBuild);
    CHECK_EQ((*program)->ProgramBytes, ProgramSize);
    CHECK((*program)->Content == nullptr);
    CHECK_EQ((*program)->ShownVersion(RunningBuild), std::string("0.2.2 (600)"));

    // A list bigger than release.json signs for isn't read past that (the host's read refuses it).
    {
        MCHostedRelease padded("check-padded");
        Write(padded.Host.Path() / "lists" / (MCSha256::Hex(MCSha256::Of(padded.ListText)) + ".json"),
              padded.ListText + std::string(SendBytes, ' '));
        MCFolderSource paddedSource(padded.Host.Path());
        const auto refused = MCContentUpdater::Check(padded.Setup(), *disk, paddedSource);
        CHECK(refused.error_or("").find("too big") != std::string::npos);
    }

    // An older release.json served again is refused.
    release.Publish(1, 2, RunningBuild);
    const auto older = MCContentUpdater::Check(setup, *disk, source);
    REQUIRE(!older.has_value());
    CHECK(older.error().find("older") != std::string::npos);
}

TEST_CASE("content updater: a skip is kept and a higher release offered; files already the release's go in unasked; "
          "a folder this account can't write is never offered")
{
    const std::unique_ptr<MCUpdateDisk> disk = MakeDisk();

    {
        MCHostedRelease release("skip");
        MCFolderSource source(release.Host.Path());
        const MCContentUpdater::MCSetup setup = release.Setup();
        const auto offer = MCContentUpdater::Check(setup, *disk, source);
        REQUIRE(offer.has_value());
        REQUIRE(offer->has_value());
        REQUIRE(MCContentUpdater::Skip(setup, *disk, **offer).has_value());

        const auto skipped = MCContentUpdater::Check(setup, *disk, source);
        REQUIRE(skipped.has_value());
        CHECK(!skipped->has_value());

        release.Publish(2, 3, RunningBuild);
        const auto higher = MCContentUpdater::Check(setup, *disk, source);
        REQUIRE(higher.has_value());
        REQUIRE(higher->has_value());
        CHECK_EQ((*higher)->Release.Number, uint64_t{3});
    }

    {
        // A copy whose files are already release 2's, with no record: nothing to fetch or ask.
        MCHostedRelease release("quiet");
        const std::filesystem::path& game = release.Game.Path();
        Write(game / "HD" / "terrain.hda", Text(MCFilePatchFixture::PatchNew()));
        Write(game / "data" / "changed.fit", "changed v2");
        Write(game / "data" / "missions" / "new.fit", "a new mission");
        std::filesystem::remove(game / "data" / "removed.fit");
        std::filesystem::remove(game / "Redux update" / "installed.json");
        MCFolderSource source(release.Host.Path());
        const auto offer = MCContentUpdater::Check(release.Setup(), *disk, source);
        REQUIRE(offer.has_value());
        REQUIRE(offer->has_value());
        CHECK((*offer)->Quiet());
        CHECK_EQ((*offer)->ContentBytes(), uint64_t{0});
    }

#ifndef _WIN32
    {
        // Another account's copy: it plays, and isn't offered what it can't install.
        MCHostedRelease release("not-writable");
        const std::filesystem::path& game = release.Game.Path();
        std::filesystem::permissions(game, std::filesystem::perms::owner_write, std::filesystem::perm_options::remove);
        MCFolderSource source(release.Host.Path());
        const auto offer = MCContentUpdater::Check(release.Setup(), *disk, source);
        std::filesystem::permissions(game, std::filesystem::perms::owner_write, std::filesystem::perm_options::add);
        REQUIRE(!offer.has_value());
        CHECK(offer.error().find("can't write") != std::string::npos);
    }
#endif
}

TEST_CASE("content updater: a copy with no record hashes its files once; later checks take the hashes kept while each "
          "file stays as found")
{
    MCHostedRelease release("hashes");
    const std::filesystem::path& game = release.Game.Path();
    const std::filesystem::path hashesFile = game / MCFileSystem::FromUtf8(MCContentPlan::HashesFile);
    std::filesystem::remove(game / "Redux update" / "installed.json");
    const std::unique_ptr<MCUpdateDisk> disk = MakeDisk();
    MCFolderSource source(release.Host.Path());
    const MCContentUpdater::MCSetup setup = release.Setup();
    const auto hashedAtCheck = [&]()
    {
        const auto offer = MCContentUpdater::Check(setup, *disk, source);
        REQUIRE(offer.has_value());
        REQUIRE(offer->has_value());
        REQUIRE((*offer)->Content != nullptr);
        return (*offer)->Content->Plan.HashedFiles;
    };

    // The three listed files the copy has (release 1's) hashed at the first check, none at the next.
    CHECK_EQ(hashedAtCheck(), size_t{3});
    CHECK_EQ(hashedAtCheck(), size_t{0});

    // One whose time moved on is hashed again, alone.
    const std::filesystem::path same = game / "data" / "same.fit";
    std::filesystem::last_write_time(same, std::filesystem::last_write_time(same) + std::chrono::seconds(5));
    CHECK_EQ(hashedAtCheck(), size_t{1});
    CHECK_EQ(hashedAtCheck(), size_t{0});

    // A file gone keeps no hash.
    std::filesystem::remove(game / "data" / "changed.fit");
    CHECK_EQ(hashedAtCheck(), size_t{0});
    const auto kept = MCContentPlan::ReadHashes(Read(hashesFile));
    REQUIRE(kept.has_value());
    CHECK_EQ(kept->size(), size_t{2});
    CHECK(!kept->contains("data/changed.fit"));
    CHECK(kept->contains("data/same.fit"));

    // Hashes that can't be read start again.
    Write(hashesFile, "not json");
    CHECK_EQ(hashedAtCheck(), size_t{2});
    CHECK_EQ(hashedAtCheck(), size_t{0});
}

TEST_CASE("content updater: a stop while a check, a change of sets or an install plans ends it at once, as stopped; "
          "nothing is hashed on, fetched or armed")
{
    MCHostedRelease release("plan-stop");
    const std::filesystem::path& game = release.Game.Path();
    const std::filesystem::path hashesFile = game / MCFileSystem::FromUtf8(MCContentPlan::HashesFile);
    // No record: every file found is hashed, as at a copy's first check.
    std::filesystem::remove(game / "Redux update" / "installed.json");
    const std::unique_ptr<MCUpdateDisk> disk = MakeDisk();
    const MCContentUpdater::MCSetup setup = release.Setup();
    int asked = 0;
    const auto stopAtOnce = [&]
    {
        ++asked;
        return false;
    };

    MCFolderSource source(release.Host.Path());
    const auto checked = MCContentUpdater::Check(setup, *disk, source, stopAtOnce);
    CHECK_EQ(checked.error_or(""), std::string(MCSha256::StoppedError));
    CHECK_EQ(asked, 1);
    CHECK(!std::filesystem::exists(hashesFile));

    // HD OPTIONS' REMOVE, planned from the record: the same.
    MCInstalled::MCRecord withHd = release.Installed;

    for (auto& [folded, file] : withHd.Files)
    {
        file.Set = file.Path.starts_with("HD/") ? "hd" : "game";
    }

    Write(game / "Redux update" / "installed.json", MCInstalled::Text(withHd));
    REQUIRE(MCContentUpdater::Choose(*disk, game, WithoutHd).has_value());
    asked = 0;
    const auto removal = MCContentUpdater::CheckSets(setup, *disk, source, stopAtOnce);
    CHECK_EQ(removal.error_or(""), std::string(MCSha256::StoppedError));
    CHECK_EQ(asked, 1);

    // The first start's window closed while it hashes: nothing is downloaded but what plans it, nothing armed.
    std::filesystem::remove(game / "Redux update" / "installed.json");
    REQUIRE(MCContentUpdater::Choose(*disk, game, WithHd).has_value());
    MCFolderSource installing(release.Host.Path());
    const auto installed = MCContentUpdater::Install(setup, *disk, installing,
                                                     [](const MCUpdateWork::MCProgressReport&) { return false; });
    CHECK_EQ(installed.error_or(MCUpdateWork::MCFailure{}).Reason, std::string(MCSha256::StoppedError));
    CHECK(std::ranges::none_of(installing.Asked(), [](const std::string& name) { return name.ends_with(".zip"); }));
    CHECK(!release.Armed());
}

TEST_CASE("content updater: the record is read from the disk it's given: one it can't read fails the check, the "
          "change of sets and REPAIR, saying why")
{
    MCHostedRelease release("record-disk");
    const std::filesystem::path& game = release.Game.Path();
    MCTestDisk disk;
    disk.Unread = game / MCFileSystem::FromUtf8(MCInstalled::RecordPath);
    MCFolderSource source(release.Host.Path());
    CHECK(MCContentUpdater::Check(release.Setup(), disk, source).error_or("").find("the test's disk") !=
          std::string::npos);
    REQUIRE(MCContentUpdater::Choose(disk, game, WithoutHd).has_value());
    CHECK(MCContentUpdater::CheckSets(release.Setup(), disk, source).error_or("").find("the test's disk") !=
          std::string::npos);
    // REPAIR too, before it gives anything up.
    CHECK(MCContentUpdater::Repair(release.Setup(), disk, source, GoOn)
              .error_or(MCUpdateWork::MCFailure{})
              .Reason.find("the test's disk") != std::string::npos);

    // An installer's answer with a record of no release that can't be read: not taken for a first start.
    Write(game / MCFileSystem::FromUtf8(MCInstalled::RecordPath), MCInstalled::Text(MCInstalled::MCRecord{}));
    CHECK(MCContentUpdater::AwaitsInstall(*MakeDisk(), game));
    CHECK(!MCContentUpdater::AwaitsInstall(disk, game));
}

TEST_CASE("updater: content alone is checked off the main thread, staged on INSTALL, ready once armed, and RESTART "
          "starts the game again")
{
    MCHostedRelease release("updater-content");
    MCUpdaterScope scope(release, false);
    CHECK(MCUpdater::Available());
    CHECK_EQ(MCUpdater::RunningVersion(), std::string(RunningShown));
    CheckUntilFound(scope, std::nullopt);
    CHECK_EQ(MCUpdater::Status().Version, std::string("0.2.2 (500)"));
    CHECK_EQ(MCUpdater::Status().Notes, std::string(ReleaseNotes));
    CHECK_EQ(MCUpdater::Status().Expected, release.ContentBytes());

    MCUpdater::Answer(MCAnswer::Install);
    CHECK(Stage() == MCStage::Downloading);
    REQUIRE(FramesUntil([] { return Stage() != MCStage::Downloading; }));
    REQUIRE(Stage() == MCStage::Ready);
    CHECK(release.Armed());
    CHECK_EQ(MCUpdater::Status().Received, MCUpdater::Status().Expected);
    CHECK(StagingFree(release.Game.Path()));

    MCUpdater::Answer(MCAnswer::Install);
    CHECK(Stage() == MCStage::Installing);
    CHECK_EQ(*scope.Quits, 1);
    CHECK(MCUpdater::RestartWanted());
}

namespace
{
    /// <summary>A launcher's match as MechCommander Online starts a guest's game (SPEC's A launcher's game folder).</summary>
    constexpr std::string_view LauncherJoin = "-player ANN -join 127.0.0.1:28800";

    /// <summary>
    /// A launcher's own copy of the game beside <paramref name="install"/> (a copy that holds the game too, so
    /// MCGameFolder::Played plays the install): its own copies of the install's files, a mod and a map.
    /// </summary>
    struct MCLauncherCopy
    {
        MCLauncherCopy(std::string_view name, const std::filesystem::path& install)
            : Folder(Group, std::string(name) + "-launcher")
        {
            Write(install / "SYSTEM.CFG", "FITini\nFITend\n");
            Write(Folder.Path() / "SYSTEM.CFG", "FITini\nFITend\n");
            Write(Folder.Path() / "data" / "changed.fit", "the launcher's own");
            Write(Folder.Path() / "MOD.FST", "a mod");
            Write(Folder.Path() / "data" / "savegame" / "duel.mpk", "a map");
            Before = FolderContents(Folder.Path());
        }

        /// <summary>The folders a start with <paramref name="install"/>'s program plays.</summary>
        MCGameFolder::MCPlayed Played(const std::filesystem::path& install) const
        {
            return MCGameFolder::Played(*MakeDisk(), Folder.Path(), true, LauncherJoin, install);
        }

        /// <summary>Whether nothing was written into the launcher's copy (no lock, no update's file, no change).</summary>
        bool Untouched() const { return FolderContents(Folder.Path()) == Before; }

        MCScratchFolder Folder;
        std::map<std::string, std::string> Before;
    };
}

/// <summary>
/// A launcher's match plays the program's install: the install's staged update swaps in at the start, holding the
/// install's game lock (shared for the run, so no other copy swaps under it), well within a lobby's start; the
/// launcher's copy isn't written.
/// </summary>
TEST_CASE("launcher's match: the install's staged update swaps in at the start under the install's lock")
{
    MCRelease release(Group, "launcher-start");
    const std::filesystem::path& install = release.Game.Path();
    const MCLauncherCopy launcher("launcher-start", install);
    const MCContentPlan::MCPlan plan = release.Plan();
    MCFolderSource source(release.Host.Path());
    const std::unique_ptr<MCUpdateDisk> disk = MakeDisk();
    REQUIRE(MCContentStage::Stage(*disk, source, install, plan, release.List, GoOn).has_value());
    REQUIRE(MCContentStage::Arm(*disk, install, plan).has_value());

    const MCGameFolder::MCPlayed played = launcher.Played(install);
    REQUIRE(played.Game == install);
    CHECK(played.Launcher == launcher.Folder.Path());
    const std::unique_ptr<MCUpdateLock> lock = MCUpdateLock::Open(played.Game, MCUpdateLock::GameLock);
    REQUIRE(lock != nullptr);
    const auto began = std::chrono::steady_clock::now();
    CHECK(MCContentAtStart::SwapStaged({.GameFolder = played.Game, .RunningBuild = RunningBuild}, LauncherJoin, *lock));
    CHECK(std::chrono::steady_clock::now() - began < MCContentSwap::LobbyStartTime);
    release.CheckIsRelease2();

    const std::unique_ptr<MCUpdateLock> other = MCUpdateLock::Open(install, MCUpdateLock::GameLock);
    REQUIRE(other != nullptr);
    CHECK(!other->TryExclusive());
    CHECK(other->TryShared());
    CHECK(launcher.Untouched());
}

/// <summary>
/// A launcher's match's UPDATE page (the session screen's update line opens it) checks, plans, stages and arms against
/// the program's install, so the next match the launcher starts plays the new release; the launcher's copy isn't
/// written.
/// </summary>
TEST_CASE("launcher's match: the UPDATE page checks, plans and stages against the install; the next match plays it")
{
    MCHostedRelease release("launcher-update");
    const MCLauncherCopy launcher("launcher-update", release.Game.Path());
    const MCGameFolder::MCPlayed played = launcher.Played(release.Game.Path());
    REQUIRE(played.Game == release.Game.Path());

    // The updater as the start sets it (Main.cpp's ContentSetup): the copy is the game folder played.
    MCContentUpdater::MCSetup setup = release.Setup();
    setup.GameFolder = played.Game;
    MCUpdater::SetContent(setup, [host = release.Host.Path()] { return std::make_unique<MCFolderSource>(host); });

    struct MCContentReset
    {
        ~MCContentReset() { MCUpdater::ClearContent(); }
    } reset;

    MCUpdater::CheckAtStart();
    REQUIRE(FramesUntil([] { return Stage() == MCStage::Found; }));
    CHECK_EQ(MCUpdater::Status().Expected, release.ContentBytes());
    MCUpdater::Answer(MCAnswer::Install);
    REQUIRE(FramesUntil([] { return Stage() != MCStage::Downloading; }));
    REQUIRE(Stage() == MCStage::Ready);
    CHECK(release.Armed());
    CHECK(launcher.Untouched());

    // The next match the launcher starts swaps it in.
    const std::unique_ptr<MCUpdateLock> lock = MCUpdateLock::Open(played.Game, MCUpdateLock::GameLock);
    REQUIRE(lock != nullptr);
    CHECK(MCContentAtStart::SwapStaged(
        {.GameFolder = launcher.Played(release.Game.Path()).Game, .RunningBuild = RunningBuild}, LauncherJoin, *lock));
    release.CheckIsRelease2();
    CHECK(launcher.Untouched());
}

TEST_CASE("updater: the program held to release.json's build; the content stages first and is armed the moment the "
          "program is ready")
{
    MCHostedRelease release("updater-program");
    release.Publish(1, 2, NewerBuild);
    MCUpdaterScope scope(release, true);
    CheckUntilFound(scope, NewerBuild);

    // release.json's version and notes, and the whole download's size.
    CHECK_EQ(MCUpdater::Status().Version, std::string("0.2.2 (600)"));
    CHECK_EQ(MCUpdater::Status().Notes, std::string(ReleaseNotes));
    const uint64_t contentBytes = release.ContentBytes();
    CHECK_EQ(MCUpdater::Status().Expected, contentBytes + ProgramSize);

    // The program waits for the content to be staged.
    MCUpdater::Answer(MCAnswer::Install);
    CHECK(scope.Program->Answers.empty());
    REQUIRE(FramesUntil([&] { return !scope.Program->Answers.empty(); }));
    CHECK(scope.Program->Answers.back() == MCAnswer::Install);
    CHECK(!release.Armed());

    constexpr uint64_t programIn = 1000;
    MCUpdater::Downloading(programIn, ProgramSize);
    CHECK(Stage() == MCStage::Downloading);
    CHECK_EQ(MCUpdater::Status().Received, contentBytes + programIn);
    CHECK_EQ(MCUpdater::Status().Expected, contentBytes + ProgramSize);

    // The program's installer armed: the content is armed with it, on the work's thread (the frame never waits for its
    // journal's writes), and READY only once it is; the program's ready answer waits.
    MCUpdater::Ready();
    CHECK(Stage() == MCStage::Downloading);
    CHECK(MCUpdater::Working());
    REQUIRE(FramesUntil([] { return Stage() != MCStage::Downloading; }));
    CHECK(Stage() == MCStage::Ready);
    CHECK_EQ(scope.Program->Answers.size(), size_t{1});
    CHECK(release.Armed());
    CHECK(StagingFree(release.Game.Path()));

    // RESTART is the program's installer's: it starts the new version, whose start swaps the content in.
    MCUpdater::Answer(MCAnswer::Install);
    CHECK(Stage() == MCStage::Installing);
    CHECK(scope.Program->Answers.back() == MCAnswer::Install);
    CHECK_EQ(*scope.Quits, 0);
    CHECK(!MCUpdater::RestartWanted());
}

TEST_CASE("updater: the program's download fails: the content stays staged, unarmed")
{
    MCHostedRelease release("program-fails");
    release.Publish(1, 2, NewerBuild);
    MCUpdaterScope scope(release, true);
    CheckUntilFound(scope, NewerBuild);
    MCUpdater::Answer(MCAnswer::Install);
    REQUIRE(FramesUntil([&] { return !scope.Program->Answers.empty(); }));
    MCUpdater::Failed("the download was cut off");
    CHECK(Stage() == MCStage::Failed);
    CHECK(MCUpdater::Status().Error.find("cut off") != std::string::npos);
    CHECK(!release.Armed());
    CHECK(StagingFree(release.Game.Path()));
}

#ifndef _WIN32
TEST_CASE("updater: the content can't be armed: the program's install is cancelled")
{
    MCHostedRelease release("arm-fails");
    release.Publish(1, 2, NewerBuild);
    MCUpdaterScope scope(release, true);
    CheckUntilFound(scope, NewerBuild);
    MCUpdater::Answer(MCAnswer::Install);
    REQUIRE(FramesUntil([&] { return !scope.Program->Answers.empty(); }));
    const std::filesystem::path update = release.Game.Path() / "Redux update";
    std::filesystem::permissions(update, std::filesystem::perms::owner_write, std::filesystem::perm_options::remove);
    MCUpdater::Ready();
    const bool ended = FramesUntil([] { return Stage() != MCStage::Downloading; });
    std::filesystem::permissions(update, std::filesystem::perms::owner_write, std::filesystem::perm_options::add);
    REQUIRE(ended);
    CHECK(scope.Program->Answers.back() == MCAnswer::Skip);
    CHECK(Stage() == MCStage::Failed);
    CHECK(!release.Armed());
    CHECK(StagingFree(release.Game.Path()));
}

TEST_CASE("updater: quitting while the content is armed waits for it; content that can't be armed cancels the "
          "program's install")
{
    MCHostedRelease release("arm-fails-quitting");
    release.Publish(1, 2, NewerBuild);
    MCUpdaterScope scope(release, true);
    CheckUntilFound(scope, NewerBuild);
    MCUpdater::Answer(MCAnswer::Install);
    REQUIRE(FramesUntil([&] { return !scope.Program->Answers.empty(); }));
    const std::filesystem::path update = release.Game.Path() / "Redux update";
    std::filesystem::permissions(update, std::filesystem::perms::owner_write, std::filesystem::perm_options::remove);
    MCUpdater::Ready();
    MCUpdater::Quit();
    std::filesystem::permissions(update, std::filesystem::perms::owner_write, std::filesystem::perm_options::add);
    CHECK(scope.Program->Answers.back() == MCAnswer::Skip);
    CHECK(!MCUpdater::Working());
    CHECK(!release.Armed());
    CHECK(StagingFree(release.Game.Path()));
}
#endif

TEST_CASE("updater: a skip: kept, and the program's backend let go for now")
{
    MCHostedRelease release("skipped");
    release.Publish(1, 2, NewerBuild);

    {
        MCUpdaterScope scope(release, true);
        CheckUntilFound(scope, NewerBuild);
        MCUpdater::Answer(MCAnswer::Skip);
        CHECK(Stage() == MCStage::None);
        CHECK(scope.Program->Answers.back() == MCAnswer::Later);
        const auto kept = MCReleaseFile::ReadKept(Read(release.User.Path() / "update.json"));
        REQUIRE(kept.has_value());
        CHECK_EQ(kept->Skipped, uint64_t{2});
    }

    // The next start offers nothing, and asks the program's backend for nothing.
    MCUpdaterScope next(release, true);
    MCUpdater::CheckAtStart();
    REQUIRE(FramesUntilIdle());
    CHECK(Stage() == MCStage::None);
    CHECK(next.Program->Checks.empty());
}

TEST_CASE("updater: an update the player asks for: one skipped is offered again, one looked for while another download "
          "runs comes after it, and a check that fails says so")
{
    MCHostedRelease release("asked");

    {
        MCUpdaterScope scope(release, false);
        MCUpdater::CheckAtStart();
        REQUIRE(FramesUntil([] { return Stage() == MCStage::Found; }));
        MCUpdater::Answer(MCAnswer::Skip);
        REQUIRE(FramesUntilIdle());
        CHECK(Stage() == MCStage::None);
        CHECK(MCUpdater::Look() == MCLook::None);

        MCUpdater::LookNow();
        CHECK(MCUpdater::Look() == MCLook::Looking);
        REQUIRE(FramesUntil([] { return Stage() == MCStage::Found; }));
        CHECK(MCUpdater::Look() == MCLook::None);
        MCUpdater::Answer(MCAnswer::Skip);
    }

    // Asked while the start's own check runs, past the skip or not.
    {
        MCUpdaterScope scope(release, false);
        MCUpdater::CheckAtStart();
        MCUpdater::LookNow();
        REQUIRE(FramesUntil([] { return Stage() == MCStage::Found; }));
    }

    // The release in, a change of the HD pack under way: the look waits for it, then for the start it goes in at.
    UpdateToRelease2(release);

    {
        MCUpdaterScope scope(release, false);
        MCUpdater::LookNow();
        REQUIRE(FramesUntilIdle());
        CHECK(MCUpdater::Look() == MCLook::Nothing);
        MCUpdater::ChooseHd(false);
        REQUIRE(MCUpdater::HdPack().Stage == MCStage::Downloading);
        MCUpdater::LookNow();
        CHECK(MCUpdater::Look() == MCLook::AfterDownload);
        REQUIRE(FramesUntil([] { return MCUpdater::HdPack().Stage == MCStage::Ready; }));
        CHECK(MCUpdater::Look() == MCLook::NextStart);
        MCUpdater::LookNow();
        CHECK(MCUpdater::Look() == MCLook::NextStart);
    }

    // The host answers nothing readable: said, once asked for.
    REQUIRE(MCContentSwap::Run(*MakeDisk(), release.Game.Path()).Outcome == MCContentSwap::MCOutcome::Swapped);
    Write(release.Host.Path() / "release.json", "{");

    {
        MCUpdaterScope scope(release, false);
        MCUpdater::CheckAtStart();
        REQUIRE(FramesUntilIdle());
        CHECK(MCUpdater::Look() == MCLook::None);
        MCUpdater::LookNow();
        REQUIRE(FramesUntilIdle());
        CHECK(MCUpdater::Look() == MCLook::Failed);
        CHECK(!MCUpdater::Waiting());
    }
}

TEST_CASE(
    "updater: a release skipped, then asked for while the HD pack's change downloads or waits for the next start, is "
    "offered by that start")
{
    for (const bool ready : {false, true})
    {
        MCHostedRelease release(std::format("asked-next-start-{}", ready));

        {
            MCUpdaterScope scope(release, false);
            MCUpdater::CheckAtStart();
            REQUIRE(FramesUntil([] { return Stage() == MCStage::Found; }));
            MCUpdater::Answer(MCAnswer::Skip);
            MCUpdater::ChooseHd(false);
            REQUIRE(FramesUntil(
                [&] { return MCUpdater::HdPack().Stage == (ready ? MCStage::Ready : MCStage::Downloading); }));
            MCUpdater::LookNow();
            CHECK(MCUpdater::Look() == (ready ? MCLook::NextStart : MCLook::AfterDownload));
            REQUIRE(FramesUntil([] { return MCUpdater::HdPack().Stage == MCStage::Ready; }));
            CHECK(MCUpdater::Look() == MCLook::NextStart);
        }

        REQUIRE(MCContentSwap::Run(*MakeDisk(), release.Game.Path()).Outcome == MCContentSwap::MCOutcome::Swapped);
        MCUpdaterScope next(release, false);
        MCUpdater::CheckAtStart();
        REQUIRE(FramesUntilIdle());
        CHECK(Stage() == MCStage::Found);
    }
}

TEST_CASE("updater: the program's build isn't out yet: nothing is offered")
{
    MCHostedRelease release("not-out");
    release.Publish(1, 2, NewerBuild);
    MCUpdaterScope scope(release, true);
    MCUpdater::CheckAtStart();
    REQUIRE(FramesUntil([&] { return !scope.Program->Checks.empty(); }));
    MCUpdater::Closed();
    MCUpdater::Found("0.2.2 (600)", "late");
    CHECK(Stage() == MCStage::None);
}

TEST_CASE("updater: another copy stages: INSTALL fails, saying so")
{
    MCHostedRelease release("other-copy");
    release.Publish(1, 2, NewerBuild);
    MCUpdaterScope scope(release, true);
    CheckUntilFound(scope, NewerBuild);
    const std::unique_ptr<MCUpdateLock> other = MCUpdateLock::Open(release.Game.Path(), MCUpdateLock::StagingLock);
    REQUIRE(other != nullptr);
    REQUIRE(other->TryExclusive());
    MCUpdater::Answer(MCAnswer::Install);
    CHECK(Stage() == MCStage::Failed);
    CHECK(MCUpdater::Status().Error.find("another copy") != std::string::npos);
    CHECK(scope.Program->Answers.back() == MCAnswer::Later);
    CHECK(!release.Armed());
}

TEST_CASE("updater: the program alone holds the staging lock from INSTALL until READY; another copy installing it "
          "fails INSTALL, saying so")
{
    MCHostedRelease release("program-alone");
    const std::filesystem::path& game = release.Game.Path();
    UpdateToRelease2(release);
    release.Publish(2, 2, NewerBuild);

    {
        MCUpdaterScope scope(release, true);
        CheckUntilFound(scope, NewerBuild);
        CHECK_EQ(MCUpdater::Status().Expected, ProgramSize);
        const std::unique_ptr<MCUpdateLock> other = MCUpdateLock::Open(game, MCUpdateLock::StagingLock);
        REQUIRE(other != nullptr);
        REQUIRE(other->TryExclusive());
        MCUpdater::Answer(MCAnswer::Install);
        CHECK(Stage() == MCStage::Failed);
        CHECK(MCUpdater::Status().Error.find("another copy") != std::string::npos);
        REQUIRE(!scope.Program->Answers.empty());
        CHECK(scope.Program->Answers.back() == MCAnswer::Later);
    }

    MCUpdaterScope scope(release, true);
    CheckUntilFound(scope, NewerBuild);
    MCUpdater::Answer(MCAnswer::Install);
    REQUIRE(!scope.Program->Answers.empty());
    CHECK(scope.Program->Answers.back() == MCAnswer::Install);
    CHECK(!StagingFree(game));
    MCUpdater::Ready();
    REQUIRE(FramesUntil([] { return Stage() != MCStage::Downloading; }));
    CHECK(Stage() == MCStage::Ready);
    CHECK(StagingFree(game));
}

TEST_CASE(
    "content updater: below the lowest release a copy may stay on, the program comes alone and forced, skipped or "
    "not; at it, the update is as ever; a forced program arms no content and notes none due, its files offered next")
{
    MCHostedRelease release("forced-check");
    const std::filesystem::path& game = release.Game.Path();
    const MCReleaseFile::MCRequired required{.Release = 2, .Builds = {{"mac", NewerBuild}, {"windows", NewerBuild}}};
    release.Publish(1, 2, NewerBuild, true, required);

    // The player skipped release 2 before it was required: the program comes anyway.
    {
        const std::unique_ptr<MCUpdateDisk> disk = MakeDisk();
        MCFolderSource source(release.Host.Path());
        const auto offer = MCContentUpdater::Check(release.Setup(), *disk, source);
        REQUIRE(offer.has_value());
        REQUIRE(offer->has_value());
        REQUIRE(MCContentUpdater::Skip(release.Setup(), *disk, **offer).has_value());
    }

    const std::unique_ptr<MCUpdateDisk> disk = MakeDisk();
    MCFolderSource source(release.Host.Path());
    const auto forced = MCContentUpdater::Check(release.Setup(), *disk, source);
    REQUIRE(forced.has_value());
    REQUIRE(forced->has_value());
    CHECK((*forced)->Forced);
    CHECK((*forced)->ProgramBuild == std::optional<uint64_t>(NewerBuild));
    CHECK((*forced)->Content == nullptr);
    CHECK_EQ((*forced)->ContentBytes(), uint64_t{0});

    // Armed, it leaves the content as it is: nothing waits for the next start, and the new program's start fetches
    // nothing before anything opens.
    REQUIRE(MCContentUpdater::Arm(release.Setup(), *disk, **forced).has_value());
    CHECK(!release.Armed());
    CHECK(!MCInstalled::ReadDue(*disk, game).has_value());
    const auto record = MCInstalled::Read(game);
    REQUIRE(record.has_value());
    CHECK_EQ(record->Release, uint64_t{1});
    CHECK(MCInstalled::AtStart(*disk, game, *record, NewerBuild, 0) == MCInstalled::MCStartNeed::Nothing);

    // At the lowest release's build, nothing is forced: the skip holds again.
    release.Publish(2, 2, NewerBuild, true, MCReleaseFile::MCRequired{.Release = 2, .Builds = {{"mac", RunningBuild}}});
    const auto atIt = MCContentUpdater::Check(release.Setup(), *disk, source);
    REQUIRE(atIt.has_value());
    CHECK(!atIt->has_value());

    // The new program on the old content: the skip was the old program's, so the release's files are offered. Skipped
    // again by its own program they stay skipped, and the next release's are offered, as ever, the player's to take.
    release.Build = NewerBuild;
    const auto files = MCContentUpdater::Check(release.Setup(), *disk, source);
    REQUIRE(files.has_value());
    REQUIRE(files->has_value());
    CHECK_EQ((*files)->Release.Number, uint64_t{2});
    CHECK(!(*files)->Forced);
    CHECK(!(*files)->ProgramBuild.has_value());
    REQUIRE((*files)->Content != nullptr);
    CHECK((*files)->Content->Plan.Changes());
    REQUIRE(MCContentUpdater::Skip(release.Setup(), *disk, **files).has_value());

    // Under a later build too (someone's own), which is no more the release's own than the one that skipped them.
    for (const uint64_t build : {NewerBuild, NewerBuild + 1})
    {
        release.Build = build;
        const auto stillSkipped = MCContentUpdater::Check(release.Setup(), *disk, source);
        REQUIRE(stillSkipped.has_value());
        CHECK(!stillSkipped->has_value());
    }

    release.Build = NewerBuild;
    release.Publish(3, 3, NewerBuild, true, required);
    const auto content = MCContentUpdater::Check(release.Setup(), *disk, source);
    REQUIRE(content.has_value());
    REQUIRE(content->has_value());
    CHECK(!(*content)->Forced);
    CHECK(!(*content)->ProgramBuild.has_value());
    REQUIRE((*content)->Content != nullptr);
    CHECK((*content)->Content->Plan.Changes());
}

TEST_CASE("content updater: a Mac copy below the lowest release whose program release.json gives no signature for "
          "isn't forced: it's the player's to download, required, skipped or not, none of its files taken")
{
    MCHostedRelease release("forced-unsigned");
    release.Publish(1, 2, NewerBuild, false, RequiredRelease2);
    MCFolderSource source(release.Host.Path());
    const auto offer = MCContentUpdater::Check(release.Setup(), *MakeDisk(), source);
    REQUIRE(offer.has_value());
    REQUIRE(offer->has_value());
    CHECK(!(*offer)->Forced);
    CHECK((*offer)->ByHand);
    CHECK((*offer)->RequiredByHand);
    CHECK(!(*offer)->ProgramBuild.has_value());
    CHECK((*offer)->Content == nullptr);

    // Below the lowest release a copy may stay on, a skip doesn't hold.
    REQUIRE(MCContentUpdater::Skip(release.Setup(), *MakeDisk(), **offer).has_value());
    const auto again = MCContentUpdater::Check(release.Setup(), *MakeDisk(), source);
    REQUIRE(again.has_value());
    REQUIRE(again->has_value());
    CHECK((*again)->ByHand);
}

TEST_CASE("updater: below the lowest release a copy may stay on, a release to download by hand can't be skipped")
{
    MCHostedRelease release("by-hand-required");
    release.Publish(1, 2, NewerBuild, false, RequiredRelease2);
    MCUpdaterScope scope(release, false);
    MCUpdater::CheckAtStart();
    REQUIRE(FramesUntilIdle());
    REQUIRE(Stage() == MCStage::Found);
    CHECK(MCUpdater::Status().Brings == MCUpdater::MCBrings::ByHand);
    CHECK(MCUpdater::Status().Required);

    MCUpdater::Answer(MCAnswer::Skip);
    CHECK(Stage() == MCStage::Found);
    CHECK(MCUpdater::Status().Required);
    CHECK_EQ(MCUpdater::Status().Version, std::string(ReleaseVersion));
}

TEST_CASE("updater: below the lowest release a copy may stay on, the program downloads by itself and goes in as the "
          "game quits, the content left as it was; the new program's start offers the content, the player's to take")
{
    MCHostedRelease release("forced-updater");
    release.Publish(1, 2, NewerBuild, true,
                    MCReleaseFile::MCRequired{.Release = 2, .Builds = {{"mac", NewerBuild}, {"windows", NewerBuild}}});

    {
        MCUpdaterScope scope(release, true);
        MCUpdater::CheckAtStart();
        REQUIRE(FramesUntil([&] { return !scope.Program->Checks.empty(); }));
        CHECK(scope.Program->Checks.front() == std::optional<uint64_t>(NewerBuild));

        // Found: no question; it downloads from the next frame, the page showing it (no SKIP to press).
        MCUpdater::Found(std::format("{}.0 ({})", ReleaseVersion, NewerBuild), "Sparkle's own notes.");
        CHECK(Stage() == MCStage::Downloading);
        CHECK(scope.Program->Answers.empty());
        REQUIRE(FramesUntil([&] { return !scope.Program->Answers.empty(); }));
        CHECK(scope.Program->Answers.back() == MCAnswer::Install);
        CHECK_EQ(MCUpdater::Status().Expected, ProgramSize);
        CHECK(!StagingFree(release.Game.Path()));

        // Ready: in as the game quits; nothing of the content armed or noted due.
        MCUpdater::Ready();
        REQUIRE(FramesUntil([] { return Stage() != MCStage::Downloading; }));
        CHECK(Stage() == MCStage::Ready);
        CHECK(MCUpdater::Status().GoesIn == MCUpdater::MCGoesIn::AsItQuits);
        CHECK(!release.Armed());
        CHECK(!MCInstalled::ReadDue(*MakeDisk(), release.Game.Path()).has_value());
        CHECK(StagingFree(release.Game.Path()));
        CHECK_EQ(*scope.Quits, 0);
        MCUpdater::Quit();
    }

    // The next start runs the new program on the old content: the update shows the content, waiting for INSTALL.
    release.Build = NewerBuild;
    MCUpdaterScope next(release, true);
    CheckUntilFound(next, std::nullopt);
    CHECK(next.Program->Checks.empty());
    CHECK_EQ(MCUpdater::Status().Expected, release.ContentBytes());
    CHECK(!release.Armed());
}

TEST_CASE("updater: Sparkle installing without its ready step (an update it downloaded before) arms the content too")
{
    MCHostedRelease release("installs-at-once");
    release.Publish(1, 2, NewerBuild);
    MCUpdaterScope scope(release, true);
    CheckUntilFound(scope, NewerBuild);
    MCUpdater::Answer(MCAnswer::Install);
    REQUIRE(FramesUntil([&] { return !scope.Program->Answers.empty(); }));
    MCUpdater::Installing();
    CHECK(Stage() == MCStage::Installing);
    CHECK(release.Armed());
    CHECK(StagingFree(release.Game.Path()));
}

#ifndef _WIN32
TEST_CASE("updater: Sparkle installing without its ready step with content that can't be armed: the update stays "
          "failed")
{
    MCHostedRelease release("installs-at-once-arm-fails");
    release.Publish(1, 2, NewerBuild);
    MCUpdaterScope scope(release, true);
    CheckUntilFound(scope, NewerBuild);
    MCUpdater::Answer(MCAnswer::Install);
    REQUIRE(FramesUntil([&] { return !scope.Program->Answers.empty(); }));
    const std::filesystem::path update = release.Game.Path() / "Redux update";
    std::filesystem::permissions(update, std::filesystem::perms::owner_write, std::filesystem::perm_options::remove);
    MCUpdater::Installing();
    std::filesystem::permissions(update, std::filesystem::perms::owner_write, std::filesystem::perm_options::add);
    CHECK(Stage() == MCStage::Failed);
    CHECK(!MCUpdater::Status().Error.empty());
    CHECK(!release.Armed());
    CHECK(StagingFree(release.Game.Path()));
}
#endif

TEST_CASE("updater: Sparkle ending its session while the update is shown fails it rather than wait; INSTALL then "
          "looks again")
{
    MCHostedRelease release("session-ends");
    release.Publish(1, 2, NewerBuild);
    MCUpdaterScope scope(release, true);
    CheckUntilFound(scope, NewerBuild);
    MCUpdater::Closed();
    CHECK(Stage() == MCStage::Failed);
    CHECK(scope.Program->Answers.empty());
    CHECK(!release.Armed());

    // INSTALL: the check again, and the program's backend asked for its build again; nothing passed on to it yet.
    MCUpdater::Answer(MCAnswer::Install);
    CHECK(Stage() == MCStage::Downloading);
    REQUIRE(FramesUntil([&] { return scope.Program->Checks.size() == 2; }));
    CHECK(scope.Program->Checks.back() == NewerBuild);
    CHECK(scope.Program->Answers.empty());
    CHECK(Stage() == MCStage::Downloading);
}

TEST_CASE(
    "content updater: HD removed and got again at the release installed, its size recorded; removed, the player's "
    "version of an HD file is deleted too, a file of their own left")
{
    MCHostedRelease release("sets");
    const std::filesystem::path& game = release.Game.Path();
    UpdateToRelease2(release);
    const auto record = MCInstalled::Read(game);
    REQUIRE(record.has_value());
    CHECK_EQ(record->SetBytes.at("hd"), uint64_t{TerrainArchive().size()});
    CHECK_EQ(record->SetBytes.at("game"), uint64_t{10 + 13 + 12});

    const std::unique_ptr<MCUpdateDisk> disk = MakeDisk();
    MCFolderSource source(release.Host.Path());
    const MCContentUpdater::MCSetup setup = release.Setup();

    // Nothing chosen apart from what the copy has: no change.
    CHECK(!MCContentUpdater::Chosen(*disk, game).has_value());
    const auto none = MCContentUpdater::CheckSets(setup, *disk, source);
    REQUIRE(none.has_value());
    CHECK(!none->has_value());

    // HD removed: nothing downloaded, its file moved out at the swap, its emptied folder gone; a second change waits
    // for the start that puts the first in place.
    REQUIRE(MCContentUpdater::Choose(*disk, game, WithoutHd).has_value());
    CHECK(MCContentUpdater::Chosen(*disk, game) == WithoutHd);
    const auto removal = MCContentUpdater::CheckSets(setup, *disk, source);
    REQUIRE(removal.has_value());
    REQUIRE(removal->has_value());
    CHECK_EQ((*removal)->ContentBytes(), uint64_t{0});
    CHECK_EQ((*removal)->Release.Number, uint64_t{2});
    REQUIRE(MCContentUpdater::Stage(setup, *disk, source, **removal, GoOn).has_value());
    REQUIRE(MCContentUpdater::Arm(setup, *disk, **removal).has_value());
    const auto waits = MCContentUpdater::CheckSets(setup, *disk, source);
    REQUIRE(!waits.has_value());
    CHECK(waits.error().find("next start") != std::string::npos);
    REQUIRE(MCContentSwap::Run(*disk, game).Outcome == MCContentSwap::MCOutcome::Swapped);
    CHECK(!std::filesystem::exists(game / "HD"));
    CHECK_EQ(Read(game / "data" / "same.fit"), std::string("same in both"));
    CHECK(InstalledSets(release) == WithoutHd);

    // HD got again: its file fetched from its zip.
    ChangeSets(release, WithHd);
    CHECK(Read(game / "HD" / "terrain.hda") == TerrainArchive());
    CHECK(InstalledSets(release) == WithHd);
    CHECK_EQ(MCInstalled::Read(game)->Files.size(), size_t{4});

    // HD removed deletes the player's version of an HD file too, keeping nothing (GET downloads it again); a file of
    // their own in the folder stays, and so does the folder.
    Write(game / "HD" / "terrain.hda", "my own terrain");
    Write(game / "HD" / "mine.hda", "added by the player");
    ChangeSets(release, WithoutHd);
    CHECK(!std::filesystem::exists(game / "HD" / "terrain.hda"));
    CHECK(!std::filesystem::exists(game / "Redux backup"));
    CHECK_EQ(Read(game / "HD" / "mine.hda"), std::string("added by the player"));
    CHECK(InstalledSets(release) == WithoutHd);

    // A sets file that can't be read is left aside: the copy keeps the sets its record has.
    Write(game / "Redux update" / "sets.json", "not json");
    CHECK(!MCContentUpdater::Chosen(*disk, game).has_value());
    Write(game / "Redux update" / "sets.json", R"({"format": 1, "sets": ["game", 2]})");
    CHECK(!MCContentUpdater::Chosen(*disk, game).has_value());
    CHECK(MCContentUpdater::Wanted(release.Setup(), *disk, *MCInstalled::Read(game)) == WithoutHd);
}

TEST_CASE("content updater: lists are kept: read again unfetched, fetched again when damaged, HD removed offline; only "
          "the installed release's and the newest stay")
{
    MCHostedRelease release("kept-lists");
    const std::filesystem::path& game = release.Game.Path();
    const std::filesystem::path lists = game / MCFileSystem::FromUtf8(MCContentUpdater::KeptListsFolder);
    const std::string listName = MCSha256::Hex(MCSha256::Of(release.ListText)) + ".json";
    const std::string hostedList = std::format("{}/{}", MCContentUpdater::ListsFolder, listName);
    const std::unique_ptr<MCUpdateDisk> disk = MakeDisk();
    const MCContentUpdater::MCSetup setup = release.Setup();
    const auto listsKept = [&]() { return std::distance(std::filesystem::directory_iterator(lists), {}); };
    const auto fetchesAtCheck = [&]()
    {
        MCFolderSource source(release.Host.Path());
        const auto offer = MCContentUpdater::Check(setup, *disk, source);
        REQUIRE(offer.has_value());
        REQUIRE(offer->has_value());
        return std::ranges::count(source.Asked(), hostedList);
    };

    // Kept before: the installed release's list, and an older one.
    const std::string installedName = MCSha256::Hex(release.Installed.List) + ".json";
    Write(lists / installedName, "release 1's list");
    Write(lists / (MCSha256::Hex(MCSha256::Of("an older list")) + ".json"), "an older list");

    // Fetched once and kept, beside the installed release's alone; read from there while the update waits.
    CHECK_EQ(fetchesAtCheck(), 1);
    CHECK_EQ(Read(lists / listName), release.ListText);
    CHECK(std::filesystem::exists(lists / installedName));
    CHECK_EQ(listsKept(), 2);
    CHECK_EQ(fetchesAtCheck(), 0);

    // One kept that isn't what its name says is fetched again.
    Write(lists / listName, "damaged");
    CHECK_EQ(fetchesAtCheck(), 1);
    CHECK_EQ(Read(lists / listName), release.ListText);

    // Installed, HD taken out, then got again: planned with the host out of reach, from the installed release's list
    // kept (only its download needs the host).
    UpdateToRelease2(release);
    ChangeSets(release, WithoutHd);
    REQUIRE(MCContentUpdater::Choose(*disk, game, WithHd).has_value());
    MCFolderSource offline(release.Host.Path() / "out-of-reach");
    const auto addition = MCContentUpdater::CheckSets(setup, *disk, offline);
    REQUIRE(addition.has_value());
    REQUIRE(addition->has_value());
    CHECK(offline.Asked().empty());
    CHECK((*addition)->ContentBytes() > 0);
}

TEST_CASE("content updater: HD OPTIONS' REMOVE is planned from the record alone, with no host and no list kept")
{
    MCHostedRelease release("remove-offline");
    const std::filesystem::path& game = release.Game.Path();
    const std::filesystem::path lists = game / MCFileSystem::FromUtf8(MCContentUpdater::KeptListsFolder);
    UpdateToRelease2(release);
    std::filesystem::remove_all(lists);
    const std::unique_ptr<MCUpdateDisk> disk = MakeDisk();
    const MCContentUpdater::MCSetup setup = release.Setup();

    REQUIRE(MCContentUpdater::Choose(*disk, game, WithoutHd).has_value());
    MCFolderSource offline(release.Host.Path() / "out-of-reach");
    const auto removal = MCContentUpdater::CheckSets(setup, *disk, offline);
    REQUIRE(removal.has_value());
    REQUIRE(removal->has_value());
    CHECK_EQ((*removal)->ContentBytes(), uint64_t{0});
    REQUIRE(MCContentUpdater::Stage(setup, *disk, offline, **removal, GoOn).has_value());
    REQUIRE(MCContentUpdater::Arm(setup, *disk, **removal).has_value());
    CHECK(offline.Asked().empty());
    CHECK(!std::filesystem::exists(lists));
    REQUIRE(MCContentSwap::Run(*disk, game).Outcome == MCContentSwap::MCOutcome::Swapped);
    CHECK(!std::filesystem::exists(game / "HD"));

    // The game's files stay as recorded, with the release, its list and HD's size, for GET.
    const auto record = MCInstalled::Read(game);
    REQUIRE(record.has_value());
    CHECK(record->Sets == WithoutHd);
    CHECK_EQ(record->Files.size(), size_t{3});
    CHECK(!record->Files.contains("HD/TERRAIN.HDA"));
    CHECK_EQ(record->Release, uint64_t{2});
    CHECK(record->List == MCSha256::Of(release.ListText));
    CHECK_EQ(record->SetBytes.at("hd"), uint64_t{TerrainArchive().size()});
    CHECK_EQ(Read(game / "data" / "same.fit"), std::string("same in both"));

    // Got again, from the host.
    ChangeSets(release, WithHd);
    CHECK(Read(game / "HD" / "terrain.hda") == TerrainArchive());
    CHECK(InstalledSets(release) == WithHd);
}

namespace
{
    /// <summary>The sets with the HD pack's 2x art.</summary>
    const MCContentUpdater::MCSets WithHd2x = {"game", "hd", "hd2x"};

    /// <summary>Machines whose default HD art is the 2x set (8 GB) and the full set (16 GB).</summary>
    const MCContentUpdater::MCMachine SmallMachine{.MemoryBytes = uint64_t{8} << 30};
    const MCContentUpdater::MCMachine BigMachine{.MemoryBytes = uint64_t{16} << 30};

    /// <summary>The terrain's bytes in the 2x set, and HD's palette, the same in both sets.</summary>
    constexpr std::string_view TerrainAt2x = "the terrain at 2x";
    constexpr std::string_view Palette = "the HD palette";

    /// <summary>
    /// Release 2 with the 2x set: the terrain's variant at its path (its own zip), and a palette in both sets (the HD
    /// set's zip), as the release script lists them.
    /// </summary>
    void AddTwoX(MCHostedRelease& release)
    {
        const std::string shared = StoredZip({{"HD/palette.rgb", std::string(Palette)}});
        const std::string twoX = StoredZip({{"HD/terrain.hda", std::string(TerrainAt2x)}});
        Write(release.Host.Path() / "hd-2.zip", shared);
        Write(release.Host.Path() / "hd2x-2.zip", twoX);
        MCContentList::MCList list = release.List;
        list.Zips.push_back({"hd-2.zip", shared.size(), MCSha256::Of(shared)});
        list.Zips.push_back({"hd2x-2.zip", twoX.size(), MCSha256::Of(twoX)});
        list.Files.push_back({.Path = "HD/palette.rgb",
                              .Set = "hd",
                              .Size = Palette.size(),
                              .Sha256 = MCSha256::Of(Palette),
                              .Zip = "hd-2.zip"});
        list.Variants.push_back({.Path = "HD/terrain.hda",
                                 .Set = "hd2x",
                                 .Size = TerrainAt2x.size(),
                                 .Sha256 = MCSha256::Of(TerrainAt2x),
                                 .Zip = "hd2x-2.zip"});
        release.SetList(std::move(list));
    }

    /// <summary>More than any disk holds: a file listed at this size finds no room, before a byte of it downloads.</summary>
    constexpr uint64_t PastAnyDisk = uint64_t{1} << 50;

    /// <summary>
    /// The release's list with its <paramref name="path"/> bigger than any disk, whole and with the 2x art's too when
    /// <paramref name="twoXToo"/>.
    /// </summary>
    void MakePastAnyDisk(MCHostedRelease& release, std::string_view path, bool twoXToo = false)
    {
        MCContentList::MCList list = release.List;

        for (MCContentList::MCFile& file : list.Files)
        {
            if (file.Path == path)
            {
                file.Size = PastAnyDisk;
                file.Patches.clear();
            }
        }

        for (MCContentList::MCFile& file : list.Variants)
        {
            if (twoXToo && file.Path == path)
            {
                file.Size = PastAnyDisk;
            }
        }

        release.SetList(std::move(list));
    }

    /// <summary>The copy brought to release 2 without HD, as the player chose.</summary>
    void UpdateWithoutHd(const MCHostedRelease& release)
    {
        REQUIRE(MCContentUpdater::Choose(*MakeDisk(), release.Game.Path(), WithoutHd).has_value());
        UpdateToRelease2(release);
        REQUIRE(InstalledSets(release) == WithoutHd);
    }

    /// <summary>The sets the update <paramref name="release"/>'s copy is offered plans for.</summary>
    MCContentUpdater::MCSets OfferedSets(const MCHostedRelease& release)
    {
        MCFolderSource source(release.Host.Path());
        const auto offer = MCContentUpdater::Check(release.Setup(), *MakeDisk(), source);
        REQUIRE(offer.has_value());
        REQUIRE(offer->has_value());
        REQUIRE((*offer)->Content != nullptr);
        return (*offer)->Content->Plan.Record.Sets;
    }
}

TEST_CASE("content updater: where the player didn't pick the HD art's size, an update takes the machine's: the 2x art "
          "under 12 GB, the full art above; a size the player picked holds on any machine; sets.json from before is "
          "the machine's")
{
    MCHostedRelease release("two-x-machine");
    AddTwoX(release);
    const std::filesystem::path& game = release.Game.Path();
    const std::unique_ptr<MCUpdateDisk> disk = MakeDisk();

    // An installer's answer from before the 2x set (no "picked"): the machine's.
    Write(game / "Redux update" / "sets.json", R"({"format": 1, "sets": ["game", "hd"]})");
    const auto before = MCContentUpdater::Choice(*disk, game);
    REQUIRE(before.has_value());
    CHECK(before->Picked == MCContentUpdater::MCPicked::Machine);
    release.Machine = SmallMachine;
    CHECK(OfferedSets(release) == WithHd2x);
    release.Machine = BigMachine;
    CHECK(OfferedSets(release) == WithHd);

    // Kept, the copy keeps the size it has (the full art here), whatever the machine: nothing switches by itself.
    release.Machine = SmallMachine;
    const auto record = MCInstalled::Read(game);
    REQUIRE(record.has_value());
    CHECK(MCContentUpdater::Wanted(release.Setup(), *disk, *record) == WithHd);
    CHECK(MCContentUpdater::Wanted(release.Setup(), *disk, *record, MCContentUpdater::MCFor::Downloading) == WithHd2x);

    // The player's pick holds on either machine.
    REQUIRE(MCContentUpdater::Choose(*disk, game, WithHd, MCContentUpdater::MCPicked::Player).has_value());
    CHECK(OfferedSets(release) == WithHd);
    REQUIRE(MCContentUpdater::Choose(*disk, game, WithHd2x, MCContentUpdater::MCPicked::Player).has_value());
    release.Machine = BigMachine;
    CHECK(OfferedSets(release) == WithHd2x);
    const auto picked = MCContentUpdater::Choice(*disk, game);
    REQUIRE(picked.has_value());
    CHECK(picked->Sets == WithHd2x);
    CHECK(picked->Picked == MCContentUpdater::MCPicked::Player);

    // The 2x art goes only with HD: without HD, none; the 2x set alone brings HD with it.
    REQUIRE(MCContentUpdater::Choose(*disk, game, {"game", "hd2x"}, MCContentUpdater::MCPicked::Player).has_value());
    CHECK(OfferedSets(release) == WithHd2x);
    REQUIRE(MCContentUpdater::Choose(*disk, game, WithoutHd).has_value());
    release.Machine = SmallMachine;
    CHECK(OfferedSets(release) == WithoutHd);

    // A pick that isn't the machine's or the player's leaves the copy with the sets it has.
    Write(game / "Redux update" / "sets.json", R"({"format": 1, "sets": ["game"], "picked": "someone"})");
    CHECK(!MCContentUpdater::Choice(*disk, game).has_value());

    // The machine's default: memory under 12 GB, a card of its own under 4 GB (3.5 GiB), or no BC7.
    CHECK(MCContentUpdater::Takes2x(SmallMachine));
    CHECK(!MCContentUpdater::Takes2x(BigMachine));
    CHECK(!MCContentUpdater::Takes2x({}));
    CHECK(MCContentUpdater::Takes2x({.MemoryBytes = uint64_t{32} << 30, .CardBytes = uint64_t{3} << 30}));
    CHECK(!MCContentUpdater::Takes2x({.MemoryBytes = uint64_t{32} << 30, .CardBytes = uint64_t{4000} << 20}));
    CHECK(MCContentUpdater::Takes2x({.MemoryBytes = uint64_t{32} << 30, .SamplesBc7 = false}));
}

TEST_CASE("content updater: the 2x art and the full art switch at the release installed: the 2x files in its place, "
          "the shared ones kept; back to the full art, the 2x files replaced and none kept; HD out, every file of both")
{
    MCHostedRelease release("two-x-switch");
    AddTwoX(release);
    const std::filesystem::path& game = release.Game.Path();
    release.Machine = BigMachine;
    UpdateToRelease2(release);
    CHECK(Read(game / "HD" / "terrain.hda") == TerrainArchive());
    CHECK_EQ(Read(game / "HD" / "palette.rgb"), std::string(Palette));
    CHECK(InstalledSets(release) == WithHd);
    const auto full = MCInstalled::Read(game);
    REQUIRE(full.has_value());
    // Release 2's four files and the palette.
    CHECK_EQ(full->Files.size(), size_t{5});
    CHECK_EQ(full->SetBytes.at("hd"), uint64_t{TerrainArchive().size() + Palette.size()});
    CHECK_EQ(full->SetBytes.at("hd2x"), uint64_t{TerrainAt2x.size() + Palette.size()});

    // The player picks the 2x art: only the terrain's 2x copy is fetched, the palette stays.
    {
        const std::unique_ptr<MCUpdateDisk> disk = MakeDisk();
        REQUIRE(MCContentUpdater::Choose(*disk, game, WithHd2x, MCContentUpdater::MCPicked::Player).has_value());
        MCFolderSource source(release.Host.Path());
        const auto change = MCContentUpdater::CheckSets(release.Setup(), *disk, source);
        REQUIRE(change.has_value());
        REQUIRE(change->has_value());
        CHECK_EQ((*change)->ContentBytes(), uint64_t{std::filesystem::file_size(release.Host.Path() / "hd2x-2.zip")});
        PutInPlace(release, **change);
    }

    CHECK_EQ(Read(game / "HD" / "terrain.hda"), std::string(TerrainAt2x));
    CHECK_EQ(Read(game / "HD" / "palette.rgb"), std::string(Palette));
    CHECK(InstalledSets(release) == WithHd2x);
    CHECK(!std::filesystem::exists(game / "Redux backup" / "HD" / "terrain.hda"));

    // Back to the full art: fetched again (not a removal planned from the record), the 2x copy not kept.
    ChangeSets(release, WithHd, MCContentUpdater::MCPicked::Player);
    CHECK(Read(game / "HD" / "terrain.hda") == TerrainArchive());
    CHECK(InstalledSets(release) == WithHd);
    CHECK(!std::filesystem::exists(game / "Redux backup" / "HD" / "terrain.hda"));

    // With the 2x art again, HD out: every HD file goes, kept nowhere.
    ChangeSets(release, WithHd2x, MCContentUpdater::MCPicked::Player);
    ChangeSets(release, WithoutHd);
    CHECK(!std::filesystem::exists(game / "HD" / "terrain.hda"));
    CHECK(!std::filesystem::exists(game / "HD" / "palette.rgb"));
    CHECK(!std::filesystem::exists(game / "Redux backup" / "HD"));
    CHECK(InstalledSets(release) == WithoutHd);
}

TEST_CASE("content updater: the first start takes the machine's HD art where the player didn't pick it, and the "
          "player's where they did")
{
    MCHostedRelease release("two-x-first");
    AddTwoX(release);
    const std::filesystem::path& game = release.Game.Path();
    const std::unique_ptr<MCUpdateDisk> disk = MakeDisk();

    const auto install = [&](const MCContentUpdater::MCSets& sets, MCContentUpdater::MCPicked picked)
    {
        std::filesystem::remove_all(game);
        std::filesystem::create_directories(game);
        REQUIRE(MCContentUpdater::Choose(*disk, game, sets, picked).has_value());
        MCFolderSource source(release.Host.Path());
        REQUIRE(MCContentUpdater::Install(release.Setup(), *disk, source, GoOn).has_value());
        REQUIRE(MCContentSwap::Run(*disk, game).Outcome == MCContentSwap::MCOutcome::Swapped);
        return InstalledSets(release);
    };

    release.Machine = SmallMachine;
    CHECK(install(WithHd, MCContentUpdater::MCPicked::Machine) == WithHd2x);
    CHECK_EQ(Read(game / "HD" / "terrain.hda"), std::string(TerrainAt2x));
    CHECK_EQ(Read(game / "HD" / "palette.rgb"), std::string(Palette));
    CHECK(install(WithHd, MCContentUpdater::MCPicked::Player) == WithHd);
    CHECK(Read(game / "HD" / "terrain.hda") == TerrainArchive());
    release.Machine = BigMachine;
    CHECK(install(WithHd, MCContentUpdater::MCPicked::Machine) == WithHd);
    CHECK(install(WithHd2x, MCContentUpdater::MCPicked::Player) == WithHd2x);
}

TEST_CASE("updater: HD OPTIONS shows the HD art's size and both sets' sizes; the player's pick of the 2x art is kept "
          "and put in at the next start; with an update shown, the update is planned again with it")
{
    MCHostedRelease release("two-x-updater");
    AddTwoX(release);
    const std::filesystem::path& game = release.Game.Path();
    release.Machine = BigMachine;
    UpdateToRelease2(release);

    {
        MCUpdaterScope scope(release, false);
        CHECK(MCUpdater::HdPack().Installed);
        CHECK(!MCUpdater::HdPack().TwoX);
        CHECK(!MCUpdater::HdPack().TwoXChosen);
        CHECK_EQ(MCUpdater::HdPack().Bytes, uint64_t{TerrainArchive().size() + Palette.size()});
        CHECK_EQ(MCUpdater::HdPack().TwoXBytes, uint64_t{TerrainAt2x.size() + Palette.size()});
        MCUpdater::CheckAtStart();
        REQUIRE(FramesUntilIdle());
        CHECK(!MCUpdater::CanRestartForHd());

        MCUpdater::ChooseHdArt(true);
        CHECK(MCUpdater::HdPack().TwoXChosen);
        REQUIRE(FramesUntil([] { return MCUpdater::HdPack().Stage == MCStage::Ready; }));
        CHECK(release.Armed());
        // RESTART (HD OPTIONS, Preferences' HD pack) restarts now, its intro note left (not called: it quits).
        CHECK(MCUpdater::CanRestartForHd());
        const MCOptionalRef<const MCSettingsModel::MCSetting> pack = MCSettingsModel::Find("hd-pack");
        REQUIRE(pack.has_value());
        CHECK_EQ(pack->get().Word(), "Restart");
        CHECK_EQ(pack->get().Line(), "Downloaded. Restart the game to see it.");

        // Under a launcher whose game can't start a copy of itself: no RESTART, which would only quit; the line says the
        // art comes at the next start.
        {
            struct MCInAJob
            {
                MCInAJob() { MCUpdater::SetCanStartAgain(false); }
                MCInAJob(const MCInAJob&) = delete;
                MCInAJob& operator=(const MCInAJob&) = delete;
                ~MCInAJob() { MCUpdater::SetCanStartAgain(true); }
            } job;

            CHECK(!MCUpdater::CanRestartForHd());
            CHECK_EQ(pack->get().Word(), "");
            CHECK_EQ(pack->get().Line(), "Downloaded. It shows when the game next starts.");
        }

        CHECK(MCUpdater::CanRestartForHd());
        const auto choice = MCContentUpdater::Choice(*MakeDisk(), game);
        REQUIRE(choice.has_value());
        CHECK(choice->Picked == MCContentUpdater::MCPicked::Player);
    }

    REQUIRE(MCContentSwap::Run(*MakeDisk(), game).Outcome == MCContentSwap::MCOutcome::Swapped);
    CHECK(InstalledSets(release) == WithHd2x);

    // An update shown (another copy, at release 1 with the full art): the player's pick of the 2x art plans it again.
    MCHostedRelease shown("two-x-shown");
    AddTwoX(shown);
    shown.Machine = BigMachine;
    MCUpdaterScope scope(shown, false);
    CheckUntilFound(scope, std::nullopt);
    const uint64_t withFull = MCUpdater::Status().Expected;
    CHECK(!MCUpdater::HdPack().WithUpdate);
    MCUpdater::ChooseHdArt(true);
    CHECK(Stage() == MCStage::None);
    REQUIRE(FramesUntil([] { return Stage() == MCStage::Found; }));
    CHECK(MCUpdater::HdPack().WithUpdate);
    CHECK(MCUpdater::Status().Expected != withFull);
    MCUpdater::Answer(MCAnswer::Install);
    REQUIRE(FramesUntil([] { return Stage() != MCStage::Downloading; }));
    REQUIRE(Stage() == MCStage::Ready);
    REQUIRE(MCContentSwap::Run(*MakeDisk(), shown.Game.Path()).Outcome == MCContentSwap::MCOutcome::Swapped);
    CHECK(InstalledSets(shown) == WithHd2x);
    CHECK_EQ(Read(shown.Game.Path() / "HD" / "terrain.hda"), std::string(TerrainAt2x));
}

namespace
{
    /// <summary>
    /// Release 2's content noted due, as a game that can't read its list's format leaves it when it arms the program
    /// alone (MCContentUpdater::Arm): the art that program came for, the program the copy runs now taking it.
    /// </summary>
    void NoteRelease2Due(const MCHostedRelease& release)
    {
        REQUIRE(MCInstalled::NoteDue(*MakeDisk(), release.Game.Path(), {.Release = 2, .LowestProgram = release.Build})
                    .has_value());
    }

    /// <summary>
    /// The release's files hosted in a folder, each zip's download stalled after its first bytes (<paramref name="after"/>
    /// of them) until the gate opens or the work stops (the player quitting midway); with <paramref name="before"/>,
    /// held at that gate first, before any of its bytes. The patches come whole.
    /// </summary>
    class MCStallingSource final : public MCContentStage::MCSource
    {
    public:
        MCStallingSource(std::filesystem::path folder, std::shared_ptr<MCGate> gate, uint64_t after = SendBytes,
                         std::shared_ptr<MCGate> before = nullptr)
            : _Inner(std::move(folder)), _Gate(std::move(gate)), _After(after), _Before(std::move(before))
        {
        }

        std::expected<void, std::string> Fetch(std::string_view name, const std::filesystem::path& to, uint64_t size,
                                               const std::function<bool(std::span<const char>)>& received) override
        {
            if (!name.ends_with(".zip"))
            {
                return _Inner.Fetch(name, to, size, received);
            }

            while (_Before != nullptr && !_Before->Open)
            {
                _Before->Reached = true;

                if (!received({}))
                {
                    return std::unexpected("stopped");
                }

                std::this_thread::sleep_for(LookAgain);
            }

            uint64_t sent = 0;
            return _Inner.Fetch(name, to, size,
                                [&](std::span<const char> bytes)
                                {
                                    sent += bytes.size();

                                    if (!received(bytes))
                                    {
                                        return false;
                                    }

                                    while (sent >= _After && !_Gate->Open)
                                    {
                                        _Gate->Reached = true;

                                        if (!received({}))
                                        {
                                            return false;
                                        }

                                        std::this_thread::sleep_for(LookAgain);
                                    }

                                    return true;
                                });
        }

        std::expected<std::string, std::string> Read(std::string_view name, size_t most) override
        {
            return _Inner.Read(name, most);
        }

    private:
        MCFolderSource _Inner;
        std::shared_ptr<MCGate> _Gate;
        uint64_t _After = SendBytes;
        std::shared_ptr<MCGate> _Before;
    };

    /// <summary>What release 2's update downloads for a copy of release 1 with HD: the terrain's patch and a zip.</summary>
    uint64_t UpdateBytes(const MCHostedRelease& release)
    {
        return std::filesystem::file_size(release.Host.Path() / "patches" / "terrain-1-2.hdiff") +
               std::filesystem::file_size(release.Host.Path() / "update-2.zip");
    }
}

TEST_CASE("content updater: a list of format 2, with the 2x set, is read, and one of format 1 still is; a list of a "
          "format newer than the game reads brings the program alone, its release's content noted due")
{
    MCHostedRelease release("list-formats");
    AddTwoX(release);
    release.Machine = SmallMachine;
    const std::filesystem::path& game = release.Game.Path();
    const std::unique_ptr<MCUpdateDisk> disk = MakeDisk();
    MCFolderSource source(release.Host.Path());

    // Format 2, a list with the 2x set (release 9's on): planned, the 2x art in its place on a small machine.
    MCContentList::MCList list = release.List;
    list.Format = 2;
    release.SetList(list);
    const auto two = MCContentUpdater::Check(release.Setup(), *disk, source);
    REQUIRE(two.has_value());
    REQUIRE(two->has_value());
    REQUIRE((*two)->Content != nullptr);
    CHECK_EQ((*two)->Content->List.Format, uint64_t{2});
    CHECK((*two)->Content->Plan.Record.Sets == WithHd2x);

    // Format 1 (release 8's): as ever.
    list.Format = 1;
    release.SetList(list);
    const auto one = MCContentUpdater::Check(release.Setup(), *disk, source);
    REQUIRE(one.has_value());
    REQUIRE(one->has_value());
    REQUIRE((*one)->Content != nullptr);
    CHECK_EQ((*one)->Content->List.Format, uint64_t{1});

    // A format newer than this game reads: the program alone, which takes the release's content; armed, it notes that
    // content due, for the new program to get.
    list.Format = MCContentList::KnownFormat + 1;
    release.SetList(list);
    release.Publish(2, 2, NewerBuild);
    const auto newer = MCContentUpdater::Check(release.Setup(), *disk, source);
    REQUIRE(newer.has_value());
    REQUIRE(newer->has_value());
    CHECK((*newer)->Content == nullptr);
    CHECK((*newer)->ProgramBuild == std::optional<uint64_t>(NewerBuild));
    REQUIRE(MCContentUpdater::Arm(release.Setup(), *disk, **newer).has_value());
    CHECK(!release.Armed());
    const MCInstalled::MCDue due{.Release = 2, .LowestProgram = NewerBuild};
    CHECK(MCInstalled::ReadDue(*disk, game) == due);
}

TEST_CASE("content updater: a list with a part this game doesn't know brings the program alone, its release's content "
          "noted due; one its list says is optional is read past")
{
    MCHostedRelease release("list-unknown-part");
    const std::unique_ptr<MCUpdateDisk> disk = MakeDisk();
    MCFolderSource source(release.Host.Path());
    MCUpdateJson::MCJson list = MCUpdateJson::Object(MCContentList::Write(release.List));
    list["files"][0]["later"] = "a part a later program reads";
    release.SetListText(list.dump());
    release.Publish(2, 2, NewerBuild);
    const auto unknown = MCContentUpdater::Check(release.Setup(), *disk, source);
    REQUIRE(unknown.has_value());
    REQUIRE(unknown->has_value());
    CHECK((*unknown)->Content == nullptr);
    CHECK((*unknown)->ProgramBuild == std::optional<uint64_t>(NewerBuild));
    REQUIRE(MCContentUpdater::Arm(release.Setup(), *disk, **unknown).has_value());
    CHECK(!release.Armed());
    const MCInstalled::MCDue due{.Release = 2, .LowestProgram = NewerBuild};
    CHECK(MCInstalled::ReadDue(*disk, release.Game.Path()) == due);

    // Optional: the player loses nothing without it, so the content comes with the program.
    list["optional"] = {"later"};
    release.SetListText(list.dump(), 3);
    const auto optional = MCContentUpdater::Check(release.Setup(), *disk, source);
    REQUIRE(optional.has_value());
    REQUIRE(optional->has_value());
    CHECK((*optional)->Content != nullptr);
}

TEST_CASE("updater: the art a program installed alone came for downloads by itself even where the player skipped its "
          "release")
{
    MCHostedRelease release("due-skipped");

    // The release skipped (an earlier offer of it), then its program installed alone (another copy's INSTALL, say).
    {
        const std::unique_ptr<MCUpdateDisk> disk = MakeDisk();
        MCFolderSource source(release.Host.Path());
        const auto offer = MCContentUpdater::Check(release.Setup(), *disk, source);
        REQUIRE(offer.has_value());
        REQUIRE(offer->has_value());
        REQUIRE(MCContentUpdater::Skip(release.Setup(), *disk, **offer).has_value());
    }

    NoteRelease2Due(release);
    MCUpdaterScope scope(release, false);
    MCUpdater::CheckAtStart();
    REQUIRE(FramesUntil([] { return Stage() == MCStage::Ready; }));
    CHECK(release.Armed());
    REQUIRE(MCContentSwap::Run(*MakeDisk(), release.Game.Path()).Outcome == MCContentSwap::MCOutcome::Swapped);
    release.CheckIsRelease2();
    CHECK(!MCInstalled::ReadDue(*MakeDisk(), release.Game.Path()).has_value());
}

TEST_CASE("updater: the art a program installed alone came for, quit midway, downloads by itself again at the next "
          "start, counting from its first report what's in hand (the staged patch, the cut zip resumed by its range)")
{
    MCHostedRelease release("due-quit");
    const std::filesystem::path& game = release.Game.Path();
    NoteRelease2Due(release);
    const uint64_t inHand =
        std::filesystem::file_size(release.Host.Path() / "patches" / "terrain-1-2.hdiff") + uint64_t{SendBytes};

    // The first start: the download starts by itself and stalls in the update zip; the player quits.
    {
        const auto stall = std::make_shared<MCGate>();
        MCUpdaterScope scope(release, false, [host = release.Host.Path(), stall]
                             { return std::make_unique<MCStallingSource>(host, stall); });
        MCUpdater::CheckAtStart();
        REQUIRE(FramesUntil([&] { return stall->Reached && MCUpdater::Status().Received == inHand; }));
        CHECK(Stage() == MCStage::Downloading);
        MCUpdater::Quit();
    }

    REQUIRE_EQ(std::filesystem::file_size(game / "Redux update" / "download" / "update-2.zip"), uint64_t{SendBytes});
    CHECK(!release.Armed());

    // The next start: by itself again, counting what's in hand from the first, out of the whole.
    const auto gate = std::make_shared<MCGate>();
    MCUpdaterScope next(release, false,
                        [host = release.Host.Path(), gate] { return std::make_unique<MCHeldSource>(host, gate); });
    MCUpdater::CheckAtStart();
    REQUIRE(FramesUntil([&] { return gate->Reached && MCUpdater::Status().Received != 0; }));
    CHECK(Stage() == MCStage::Downloading);
    CHECK_EQ(MCUpdater::Status().Received, inHand);
    CHECK_EQ(MCUpdater::Status().Expected, UpdateBytes(release));
    gate->Open = true;
    REQUIRE(FramesUntil([] { return Stage() == MCStage::Ready; }));
    CHECK(release.Armed());
    REQUIRE(MCContentSwap::Run(*MakeDisk(), game).Outcome == MCContentSwap::MCOutcome::Swapped);
    release.CheckIsRelease2();
}

TEST_CASE("content updater: an update is planned for the sets chosen")
{
    MCHostedRelease release("update-sets");
    const std::filesystem::path& game = release.Game.Path();
    const std::unique_ptr<MCUpdateDisk> disk = MakeDisk();
    REQUIRE(MCContentUpdater::Choose(*disk, game, WithoutHd).has_value());
    MCFolderSource source(release.Host.Path());
    const auto offer = MCContentUpdater::Check(release.Setup(), *disk, source);
    REQUIRE(offer.has_value());
    REQUIRE(offer->has_value());

    // The HD file isn't patched but removed; only the update zip is downloaded.
    CHECK_EQ((*offer)->ContentBytes(), uint64_t{std::filesystem::file_size(release.Host.Path() / "update-2.zip")});
    PutInPlace(release, **offer);
    CHECK(!std::filesystem::exists(game / "HD"));
    CHECK_EQ(Read(game / "data" / "changed.fit"), std::string("changed v2"));
    CHECK(InstalledSets(release) == WithoutHd);
}

TEST_CASE("content updater: the first start installs the sets chosen into a folder an installer prepared, a cut "
          "download resumed; one copy at a time; content needing a newer program refused")
{
    MCHostedRelease release("first");
    const std::filesystem::path& game = release.Game.Path();
    const std::unique_ptr<MCUpdateDisk> disk = MakeDisk();
    const MCContentUpdater::MCSetup setup = release.Setup();

    // An empty folder an installer prepared: its answer, and nothing else.
    std::filesystem::remove_all(game);
    std::filesystem::create_directories(game);
    CHECK(!MCContentUpdater::AwaitsInstall(*disk, game));
    REQUIRE(MCContentUpdater::Choose(*disk, game, WithHd).has_value());
    CHECK(MCContentUpdater::AwaitsInstall(*disk, game));

    // Another copy downloading it: this one waits.
    {
        const std::unique_ptr<MCUpdateLock> other = MCUpdateLock::Open(game, MCUpdateLock::StagingLock);
        REQUIRE(other != nullptr);
        REQUIRE(other->TryExclusive());
        MCFolderSource source(release.Host.Path());
        const auto held = MCContentUpdater::Install(setup, *disk, source, GoOn);
        REQUIRE(!held.has_value());
        CHECK(held.error().Reason.find("another copy") != std::string::npos);
    }

    // Cut off midway, then again: it resumes, and the swap puts release 2 in place.
    MCFolderSource cut(release.Host.Path());
    cut.CutAfter(SendBytes);
    REQUIRE(!MCContentUpdater::Install(setup, *disk, cut, GoOn).has_value());
    CHECK(MCContentUpdater::AwaitsInstall(*disk, game));
    MCFolderSource source(release.Host.Path());
    std::vector<std::pair<uint64_t, uint64_t>> progress;
    REQUIRE(MCContentUpdater::Install(setup, *disk, source,
                                      [&](const MCUpdateWork::MCProgressReport& report)
                                      {
                                          progress.emplace_back(report.Received, report.Expected);
                                          return true;
                                      })
                .has_value());
    REQUIRE(!progress.empty());
    CHECK_EQ(progress.back().first, progress.back().second);
    CHECK(MCContentUpdater::AwaitsInstall(*disk, game));
    REQUIRE(MCContentSwap::Run(*disk, game).Outcome == MCContentSwap::MCOutcome::Swapped);
    CHECK(!MCContentUpdater::AwaitsInstall(*disk, game));
    release.CheckIsRelease2();
    CHECK(InstalledSets(release) == WithHd);

    // Without HD chosen, its files never come.
    std::filesystem::remove_all(game);
    std::filesystem::create_directories(game);
    REQUIRE(MCContentUpdater::Choose(*disk, game, WithoutHd).has_value());
    REQUIRE(MCContentUpdater::Install(setup, *disk, source, GoOn).has_value());
    REQUIRE(MCContentSwap::Run(*disk, game).Outcome == MCContentSwap::MCOutcome::Swapped);
    CHECK(!std::filesystem::exists(game / "HD"));
    CHECK_EQ(Read(game / "data" / "same.fit"), std::string("same in both"));

    // Content that needs a newer program than the one running isn't installed.
    std::filesystem::remove_all(game);
    std::filesystem::create_directories(game);
    REQUIRE(MCContentUpdater::Choose(*disk, game, WithoutHd).has_value());
    release.List.LowestProgram = NewerBuild;
    release.ListText = MCContentList::Write(release.List);
    Write(release.Host.Path() / "lists" / (MCSha256::Hex(MCSha256::Of(release.ListText)) + ".json"), release.ListText);
    release.Publish(2, 2, NewerBuild);
    const auto newer = MCContentUpdater::CheckInstall(setup, *disk, source);
    REQUIRE(!newer.has_value());
    CHECK(newer.error().find("newer than") != std::string::npos);
}

TEST_CASE(
    "content updater: a new copy whose program is too old for the release rolling out installs the one every copy "
    "takes; the next check offers it the other, program and all")
{
    MCHostedRelease release("new-copy-rollout");
    const std::filesystem::path& game = release.Game.Path();
    const std::unique_ptr<MCUpdateDisk> disk = MakeDisk();
    const MCContentUpdater::MCSetup setup = release.Setup();
    const auto hosted = [&](uint64_t number, const std::string& list, uint64_t build)
    {
        Write(release.Host.Path() / "lists" / (MCSha256::Hex(MCSha256::Of(list)) + ".json"), list);
        MCReleaseFile::MCRelease made{.Number = number,
                                      .Version = std::string(ReleaseVersion),
                                      .Notes = std::string(ReleaseNotes),
                                      .List = MCSha256::Of(list),
                                      .ListSize = list.size()};
        made.Programs["mac"] = {.Build = build, .Size = ProgramSize, .EdSignatures = {MacSignature}};
        return made;
    };

    // Every copy is in the rollout's share, so only its program keeps this one out.
    MCContentList::MCList newer = release.List;
    newer.Release = 3;
    newer.LowestProgram = NewerBuild;
    const MCReleaseFile::MCReleases releases{.Format = 1,
                                             .Issue = 2,
                                             .Current = hosted(2, release.ListText, RunningBuild),
                                             .Rollout = hosted(3, MCContentList::Write(newer), NewerBuild),
                                             .RolloutShare = 100.0};
    Write(release.Host.Path() / "release.json",
          release.ReleaseKey.Envelope(MCSignedFile::ReleaseType, MCReleaseFile::ReleasesPayload(releases)));

    std::filesystem::remove_all(game);
    std::filesystem::create_directories(game);
    REQUIRE(MCContentUpdater::Choose(*disk, game, WithHd).has_value());
    MCFolderSource source(release.Host.Path());
    REQUIRE(MCContentUpdater::Install(setup, *disk, source, GoOn).has_value());
    REQUIRE(MCContentSwap::Run(*disk, game).Outcome == MCContentSwap::MCOutcome::Swapped);
    release.CheckIsRelease2();
    const auto next = MCContentUpdater::Check(setup, *disk, source);
    REQUIRE(next.has_value());
    REQUIRE(next->has_value());
    CHECK_EQ((*next)->Release.Number, uint64_t{3});
    CHECK((*next)->ProgramBuild == NewerBuild);
}

TEST_CASE("content updater: update.json that can't be read stops the check and a skip, left as it is; issues kept that "
          "can't be written stop the check")
{
    MCHostedRelease release("kept-closed");
    const std::unique_ptr<MCUpdateDisk> disk = MakeDisk();
    const MCContentUpdater::MCSetup setup = release.Setup();
    const std::filesystem::path kept = release.User.Path() / MCFileSystem::FromUtf8(MCReleaseFile::KeptFile);
    MCFolderSource source(release.Host.Path());

    // Damaged: never taken for none, which would lower the issues kept at the next write.
    const std::string damaged = R"({"keyListIssue": 1, "releaseIssue": )";
    Write(kept, damaged);
    const auto unread = MCContentUpdater::Check(setup, *disk, source);
    REQUIRE(!unread.has_value());
    CHECK(unread.error().find("update.json") != std::string::npos);
    const MCContentUpdater::MCOffer skipped{.Release = {.Number = 2}};
    CHECK(!MCContentUpdater::Skip(setup, *disk, skipped).has_value());
    CHECK_EQ(Read(kept), damaged);

    // Higher issues kept than the host's: refused, and what's kept stays.
    const std::string higher = MCReleaseFile::KeptText({.KeyListIssue = 1, .ReleaseIssue = 5, .RolloutNumber = 7});
    Write(kept, higher);
    const auto older = MCContentUpdater::Check(setup, *disk, source);
    REQUIRE(!older.has_value());
    CHECK(older.error().find("older") != std::string::npos);
    CHECK_EQ(Read(kept), higher);

#ifndef _WIN32
    // What's kept can't be written: the check fails before the game acts on the release.
    std::filesystem::remove(kept);
    std::filesystem::permissions(release.User.Path(), std::filesystem::perms::owner_write,
                                 std::filesystem::perm_options::remove);
    const auto unwritten = MCContentUpdater::Check(setup, *disk, source);
    std::filesystem::permissions(release.User.Path(), std::filesystem::perms::owner_write,
                                 std::filesystem::perm_options::add);
    REQUIRE(!unwritten.has_value());
    CHECK(unwritten.error().find("can't be written") != std::string::npos);
    CHECK(!std::filesystem::exists(kept));
#endif
}

TEST_CASE(
    "content updater: a damaged update.json is stood in for by its copy: updates and a skip go on, and nothing older "
    "is taken")
{
    MCHostedRelease release("kept-copy");
    const std::unique_ptr<MCUpdateDisk> disk = MakeDisk();
    const MCContentUpdater::MCSetup setup = release.Setup();
    const std::filesystem::path kept = release.User.Path() / MCFileSystem::FromUtf8(MCReleaseFile::KeptFile);
    MCFolderSource source(release.Host.Path());
    release.Publish(5, 2, RunningBuild);
    REQUIRE(MCContentUpdater::Check(setup, *disk, source).has_value());
    const std::string good = Read(kept);

    // A game from before the copy left none: the next check makes it, though nothing else changed (red before: it waited
    // for release.json's next issue, a release or a change of its share).
    const std::filesystem::path copy = release.User.Path() / MCFileSystem::FromUtf8(MCReleaseFile::KeptCopyFile);
    CHECK_EQ(Read(copy), good);
    REQUIRE(std::filesystem::remove(copy));
    REQUIRE(MCContentUpdater::Check(setup, *disk, source).has_value());
    REQUIRE(std::filesystem::exists(copy));
    CHECK_EQ(Read(copy), good);

    // Red before: every check stopped at the damaged file, for good. The check puts it right.
    const std::string damaged = R"({"keyListIssue": 1, "releaseIssue": )";
    Write(kept, damaged);
    const auto offer = MCContentUpdater::Check(setup, *disk, source);
    REQUIRE(offer.has_value());
    CHECK(offer->has_value());
    CHECK_EQ(Read(kept), good);

    // The numbers it kept still stand: a release.json older than the last read is refused.
    Write(kept, damaged);
    release.Publish(4, 2, RunningBuild);
    const auto older = MCContentUpdater::Check(setup, *disk, source);
    REQUIRE(!older.has_value());
    CHECK(older.error().find("older") != std::string::npos);

    // A skip goes on from the copy too, and its write puts both right.
    release.Publish(5, 2, RunningBuild);
    REQUIRE(MCContentUpdater::Skip(setup, *disk, **offer).has_value());
    REQUIRE(MCContentUpdater::ForgetSkip(setup, *disk).has_value());
    CHECK_EQ(Read(kept), good);
}

TEST_CASE("content updater: update.json gone, or behind its copy, goes by the newest of the two; only both gone is new")
{
    MCHostedRelease release("kept-newest");
    const std::unique_ptr<MCUpdateDisk> disk = MakeDisk();
    const MCContentUpdater::MCSetup setup = release.Setup();
    const std::filesystem::path kept = release.User.Path() / MCFileSystem::FromUtf8(MCReleaseFile::KeptFile);
    const std::filesystem::path copy = release.User.Path() / MCFileSystem::FromUtf8(MCReleaseFile::KeptCopyFile);
    MCFolderSource source(release.Host.Path());
    release.Publish(5, 2, RunningBuild);
    REQUIRE(MCContentUpdater::Check(setup, *disk, source).has_value());
    const std::string good = Read(kept);
    const auto refusedAsOlder = [&]
    {
        const auto checked = MCContentUpdater::Check(setup, *disk, source);
        return !checked.has_value() && checked.error().find("older than issue 5") != std::string::npos;
    };

    // Either gone (red before: update.json's was taken for a new copy's, and the older issue was written over both).
    release.Publish(4, 2, RunningBuild);
    REQUIRE(std::filesystem::remove(kept));
    CHECK(refusedAsOlder());
    CHECK_EQ(Read(copy), good);
    Write(kept, good);
    REQUIRE(std::filesystem::remove(copy));
    CHECK(refusedAsOlder());

    // Either behind the other, by an issue or an epoch (red before: update.json's own went, whatever the copy's).
    const std::string behind =
        MCReleaseFile::KeptText({.KeyListIssue = 1, .ReleaseIssue = 3, .RolloutNumber = 7, .Skipped = 9});

    for (const auto& [older, newer] : {std::pair(kept, copy), std::pair(copy, kept)})
    {
        Write(older, behind);
        Write(newer, good);
        CHECK(refusedAsOlder());
        Write(newer, MCReleaseFile::KeptText({.KeyListIssue = 1, .ReleaseIssue = 1, .Epoch = 1, .RolloutNumber = 7}));
        const auto earlier = MCContentUpdater::Check(setup, *disk, source);
        REQUIRE(!earlier.has_value());
        CHECK(earlier.error().find("epoch") != std::string::npos);
    }

    // The skip goes with the newest too, and a check puts both right by it.
    release.Publish(5, 2, RunningBuild);
    Write(kept, behind);
    Write(copy, good);
    const auto offer = MCContentUpdater::Check(setup, *disk, source);
    REQUIRE(offer.has_value());
    CHECK(offer->has_value());
    CHECK_EQ(Read(kept), good);
    CHECK_EQ(Read(copy), good);

    // Both gone: a new copy's, whatever the issue.
    release.Publish(4, 2, RunningBuild);
    REQUIRE(std::filesystem::remove(kept));
    REQUIRE(std::filesystem::remove(copy));
    const auto fresh = MCContentUpdater::Check(setup, *disk, source);
    REQUIRE(fresh.has_value());
    CHECK(fresh->has_value());
}

TEST_CASE("content updater: a slow check never puts back what another game's check, or a skip, kept meanwhile")
{
    MCHostedRelease release("kept-overtaken");
    const std::unique_ptr<MCUpdateDisk> disk = MakeDisk();
    const MCContentUpdater::MCSetup setup = release.Setup();
    const std::filesystem::path kept = release.User.Path() / MCFileSystem::FromUtf8(MCReleaseFile::KeptFile);
    const std::filesystem::path copy = release.User.Path() / MCFileSystem::FromUtf8(MCReleaseFile::KeptCopyFile);
    MCFolderSource source(release.Host.Path());
    release.Publish(5, 2, RunningBuild);
    const auto offer = MCContentUpdater::Check(setup, *disk, source);
    REQUIRE(offer.has_value());
    REQUIRE(offer->has_value());

    // The other game's check reads issue 6 while this one's issue 5 is on its way (red before: 5 written over it).
    MCOvertakenSource overtaken(release.Host.Path(),
                                [&]
                                {
                                    release.Publish(6, 2, RunningBuild);
                                    REQUIRE(MCContentUpdater::Check(setup, *disk, source).has_value());
                                });
    const auto slow = MCContentUpdater::Check(setup, *disk, overtaken);
    REQUIRE(!slow.has_value());
    CHECK(slow.error().find("older than issue 6") != std::string::npos);
    const auto after = MCReleaseFile::ReadKept(Read(kept));
    REQUIRE(after.has_value());
    CHECK_EQ(after->ReleaseIssue, uint64_t{6});
    CHECK_EQ(Read(copy), Read(kept));

    // The player skips the release while a check is on its way (red before: the skip undone, the release offered again).
    MCOvertakenSource skipped(release.Host.Path(),
                              [&] { REQUIRE(MCContentUpdater::Skip(setup, *disk, **offer).has_value()); });
    const auto checked = MCContentUpdater::Check(setup, *disk, skipped);
    REQUIRE(checked.has_value());
    CHECK(!checked->has_value());
    const auto still = MCReleaseFile::ReadKept(Read(kept));
    REQUIRE(still.has_value());
    CHECK_EQ(still->Skipped, uint64_t{2});
}

TEST_CASE("content updater: REPAIR and the first start never install a release older than the one installed; after a "
          "stolen key's release numbered too high, the root's next epoch is taken over it")
{
    MCHostedRelease release("never-older");
    const std::filesystem::path& game = release.Game.Path();
    const std::filesystem::path record = game / MCFileSystem::FromUtf8(MCInstalled::RecordPath);
    const std::unique_ptr<MCUpdateDisk> disk = MakeDisk();
    const MCContentUpdater::MCSetup setup = release.Setup();
    MCFolderSource source(release.Host.Path());

    // The copy has release 3: the hosted release 2 is older.
    MCInstalled::MCRecord three = release.Installed;
    three.Release = 3;
    Write(record, MCInstalled::Text(three));
    const auto installed = MCContentUpdater::Install(setup, *disk, source, GoOn);
    REQUIRE(!installed.has_value());
    CHECK(installed.error().Reason.find("older") != std::string::npos);
    const auto repaired = MCContentUpdater::Repair(setup, *disk, source, GoOn);
    REQUIRE(!repaired.has_value());
    CHECK(repaired.error().Reason.find("older") != std::string::npos);
    CHECK(!release.Armed());
    CHECK_EQ(Read(record), MCInstalled::Text(three));
    const auto nothing = MCContentUpdater::Check(setup, *disk, source);
    REQUIRE(nothing.has_value());
    CHECK(!nothing->has_value());

    // A copy that took a stolen key's release.json and release, numbered too high to outbid: the epoch's files refused.
    constexpr uint64_t TooHigh = std::numeric_limits<uint64_t>::max() - 1;
    MCInstalled::MCRecord poisoned = release.Installed;
    poisoned.Release = TooHigh;
    Write(record, MCInstalled::Text(poisoned));
    const std::filesystem::path kept = release.User.Path() / MCFileSystem::FromUtf8(MCReleaseFile::KeptFile);
    Write(kept, MCReleaseFile::KeptText({.KeyListIssue = 1, .ReleaseIssue = TooHigh, .RolloutNumber = 7}));
    CHECK(!MCContentUpdater::Check(setup, *disk, source).has_value());

    // The root's key list of the next epoch: its release.json, issue 1, and its release 2 are taken over them.
    Write(release.Host.Path() / "keys.json", KeyList(release.Root, 2, {release.ReleaseKey.Public}, 2, 1));
    const auto offer = MCContentUpdater::Check(setup, *disk, source);
    REQUIRE(offer.has_value());
    REQUIRE(offer->has_value());
    CHECK_EQ((*offer)->Release.Number, uint64_t{2});
    CHECK_EQ((*offer)->Release.Epoch, uint64_t{1});
    REQUIRE((*offer)->Content != nullptr);
    PutInPlace(release, **offer);
    const auto now = MCInstalled::Read(game);
    REQUIRE(now.has_value());
    CHECK_EQ(now->Release, uint64_t{2});
    CHECK_EQ(now->Epoch, uint64_t{1});
    const auto keptNow = MCReleaseFile::ReadKept(Read(kept));
    REQUIRE(keptNow.has_value());
    CHECK_EQ(keptNow->Epoch, uint64_t{1});
    CHECK_EQ(keptNow->ReleaseIssue, uint64_t{1});
    const auto installedAgain = MCContentUpdater::Check(setup, *disk, source);
    REQUIRE(installedAgain.has_value());
    CHECK(!installedAgain->has_value());

    // The earlier epoch's key list served again is refused.
    Write(release.Host.Path() / "keys.json", KeyList(release.Root, 3, {release.ReleaseKey.Public}));
    const auto earlier = MCContentUpdater::Check(setup, *disk, source);
    REQUIRE(!earlier.has_value());
    CHECK(earlier.error().find("epoch") != std::string::npos);
}

TEST_CASE("content updater: a Mac program release.json gives no archive signature for is the player's to download; "
          "Windows' needs none")
{
    MCHostedRelease release("mac-unsigned");
    UpdateToRelease2(release);
    release.Publish(2, 2, NewerBuild, false);
    MCFolderSource source(release.Host.Path());
    const auto mac = MCContentUpdater::Check(release.Setup(), *MakeDisk(), source);
    REQUIRE(mac.has_value());
    REQUIRE(mac->has_value());
    CHECK((*mac)->ByHand);
    CHECK(!(*mac)->ProgramBuild.has_value());

    MCContentUpdater::MCSetup windows = release.Setup();
    windows.Platform = MCReleaseFile::WindowsPlatform;
    const auto program = MCContentUpdater::Check(windows, *MakeDisk(), source);
    REQUIRE(program.has_value());
    REQUIRE(program->has_value());
    CHECK(!(*program)->ByHand);
    CHECK((*program)->ProgramBuild == NewerBuild);
}

namespace
{
    /// <summary>What <paramref name="setup"/>'s copy is offered from <paramref name="source"/>: none, or the update.</summary>
    std::optional<MCContentUpdater::MCOffer> Offered(const MCContentUpdater::MCSetup& setup,
                                                     MCContentStage::MCSource& source)
    {
        auto offer = MCContentUpdater::Check(setup, *MakeDisk(), source);
        REQUIRE_EQ(offer.error_or(std::string()), std::string());
        return std::move(*offer);
    }

    /// <summary>The same from the release's host.</summary>
    std::optional<MCContentUpdater::MCOffer> Offered(const MCHostedRelease& release,
                                                     const MCContentUpdater::MCSetup& setup)
    {
        MCFolderSource source(release.Host.Path());
        return Offered(setup, source);
    }

    /// <summary>Whether <paramref name="offer"/> is a release the player downloads by hand, bringing nothing itself.</summary>
    bool IsByHand(const std::optional<MCContentUpdater::MCOffer>& offer)
    {
        return offer && offer->ByHand && !offer->ProgramBuild && offer->Content == nullptr && !offer->Quiet();
    }

    /// <summary>Whether <paramref name="offer"/> is a release's files alone, which go in under build <paramref name="build"/>.</summary>
    bool IsFilesFor(const std::optional<MCContentUpdater::MCOffer>& offer, uint64_t build)
    {
        return offer && !offer->ByHand && !offer->ProgramBuild && offer->Content != nullptr &&
               offer->Content->Plan.LowestProgram == build;
    }
}

TEST_CASE("content updater: a release for a newer program than this system has is the player's to download: nothing of "
          "it is asked for, and the folder stays as it was; its own build or a later one takes its files alone")
{
    MCHostedRelease release("by-hand");
    const std::filesystem::path& game = release.Game.Path();
    release.Publish(1, 2, NewerBuild);
    const std::map<std::string, std::string> before = FolderContents(game);
    MCFolderSource source(release.Host.Path());
    const auto offer = Offered(release.OtherSetup(), source);
    CHECK(IsByHand(offer));
    CHECK_EQ(offer->Release.Number, uint64_t{2});
    CHECK_EQ(offer->ShownVersion(RunningBuild), std::string(ReleaseVersion));
    CHECK((source.Asked() == std::vector<std::string>{"keys.json", "release.json"}));
    CHECK(FolderContents(game) == before);

#ifndef _WIN32
    // Said in a folder this account can't write too: nothing is written there.
    std::filesystem::permissions(game, std::filesystem::perms::owner_write, std::filesystem::perm_options::remove);
    const auto readOnly = MCContentUpdater::Check(release.OtherSetup(), *MakeDisk(), source);
    std::filesystem::permissions(game, std::filesystem::perms::owner_write, std::filesystem::perm_options::add);
    REQUIRE(readOnly.has_value());
    CHECK(IsByHand(*readOnly));
#endif

    // Its files in already (another system's copy of the game shares the folder): the program is still the older one.
    MCInstalled::MCRecord record = release.Installed;
    record.Release = 2;
    Write(game / "Redux update" / "installed.json", MCInstalled::Text(record));
    CHECK(IsByHand(Offered(release, release.OtherSetup())));
    Write(game / "Redux update" / "installed.json", MCInstalled::Text(release.Installed));

    // The release's build: its files alone, as on the systems it names. A later one (someone's own): the files too, never
    // called that version with this build.
    release.Build = NewerBuild;
    const auto same = Offered(release, release.OtherSetup());
    CHECK(IsFilesFor(same, NewerBuild));
    CHECK_EQ(same->ShownVersion(NewerBuild), std::format("{} ({})", ReleaseVersion, NewerBuild));
    release.Build = NewerBuild + 1;
    const auto later = Offered(release, release.OtherSetup());
    CHECK(IsFilesFor(later, NewerBuild));
    CHECK_EQ(later->ShownVersion(release.Build), std::string(ReleaseVersion));

    // A release that names no program: its files for any, held to their list's own lowest.
    MCReleaseFile::MCRelease none = release.Entry(2, NewerBuild);
    none.Programs.clear();
    release.Publish({.Format = 1, .Issue = 2, .Current = none});
    release.Build = RunningBuild;
    CHECK(IsFilesFor(Offered(release, release.OtherSetup()), release.List.LowestProgram));
}

TEST_CASE("content updater: a copy with no updater to install a program gets no release newer than it, on a system the "
          "release names too")
{
    MCHostedRelease release("no-updater");
    release.Publish(1, 2, NewerBuild);

    for (const std::string_view platform : {MCReleaseFile::MacPlatform, MCReleaseFile::WindowsPlatform})
    {
        MCContentUpdater::MCSetup setup = release.Setup();
        setup.Platform = std::string(platform);
        setup.InstallsProgram = false;
        CHECK(IsByHand(Offered(release, setup)));
        setup.RunningBuild = NewerBuild;
        CHECK(IsFilesFor(Offered(release, setup), NewerBuild));
    }
}

TEST_CASE("content updater: a release to download by hand, skipped, stays skipped, the art due in it or not, until the "
          "player asks or the next one is out")
{
    MCHostedRelease release("by-hand-skip");
    const std::unique_ptr<MCUpdateDisk> disk = MakeDisk();
    const MCContentUpdater::MCSetup setup = release.OtherSetup();
    release.Publish(1, 2, NewerBuild);
    const auto offer = Offered(release, setup);
    REQUIRE(IsByHand(offer));
    REQUIRE(MCContentUpdater::Skip(setup, *disk, *offer).has_value());
    CHECK(!Offered(release, setup).has_value());
    REQUIRE(
        MCInstalled::NoteDue(*disk, release.Game.Path(), {.Release = 2, .LowestProgram = RunningBuild}).has_value());
    CHECK(!Offered(release, setup).has_value());

    REQUIRE(MCContentUpdater::ForgetSkip(setup, *disk).has_value());
    const auto asked = Offered(release, setup);
    CHECK(IsByHand(asked));
    CHECK(!asked->Due);

    REQUIRE(MCContentUpdater::Skip(setup, *disk, *offer).has_value());
    release.Publish(2, 3, NewerBuild);
    const auto next = Offered(release, setup);
    CHECK(IsByHand(next));
    CHECK_EQ(next->Release.Number, uint64_t{3});
}

TEST_CASE("content updater: a copy that would have to download a rollout by hand takes the release every copy does "
          "until the rollout is every copy's")
{
    MCHostedRelease release("by-hand-rollout");
    constexpr double Everyone = 100.0;
    release.Publish({.Format = 1,
                     .Issue = 1,
                     .Current = release.Entry(2, RunningBuild),
                     .Rollout = release.Entry(3, NewerBuild),
                     .RolloutShare = Everyone});
    const auto files = Offered(release, release.OtherSetup());
    CHECK(IsFilesFor(files, RunningBuild));
    CHECK_EQ(files->Release.Number, uint64_t{2});
    PutInPlace(release, *files);
    CHECK(!Offered(release, release.OtherSetup()).has_value());

    // The Mac's copy takes the rollout as ever, program and all.
    const auto mac = Offered(release, release.Setup());
    REQUIRE(mac.has_value());
    CHECK_EQ(mac->Release.Number, uint64_t{3});
    CHECK(mac->ProgramBuild == std::optional<uint64_t>(NewerBuild));

    release.Publish(2, 3, NewerBuild);
    CHECK(IsByHand(Offered(release, release.OtherSetup())));
}

TEST_CASE(
    "content updater: a first start or a REPAIR on a system the release has no program for needs the release's own "
    "build, saying a newer program is needed; an older Mac or Windows one takes the files, its own update to come")
{
    MCHostedRelease release("by-hand-first-start");
    const std::filesystem::path& game = release.Game.Path();
    release.Publish(1, 2, NewerBuild);
    const std::unique_ptr<MCUpdateDisk> disk = MakeDisk();
    MCFolderSource source(release.Host.Path());
    std::filesystem::remove(game / "Redux update" / "installed.json");
    const std::map<std::string, std::string> before = FolderContents(game / "data");

    for (const auto install : {MCContentUpdater::Install, MCContentUpdater::Repair})
    {
        const auto refused = install(release.OtherSetup(), *disk, source, GoOn);
        REQUIRE(!refused.has_value());
        CHECK(refused.error().Kind == MCUpdateWork::MCFailureKind::NewerProgram);
        CHECK(refused.error().Reason.contains("download the newest installer"));
        CHECK(!release.Armed());
    }

    CHECK((source.Asked() == std::vector<std::string>{"keys.json", "release.json", "keys.json", "release.json"}));
    CHECK(FolderContents(game / "data") == before);

    // The Mac's, as old: the files, held to their list's own lowest program, then the update that brings the new one.
    REQUIRE(MCContentUpdater::Install(release.Setup(), *disk, source, GoOn).has_value());
    const std::unique_ptr<MCUpdateLock> lock = MCUpdateLock::Open(game, MCUpdateLock::GameLock);
    REQUIRE(lock != nullptr);
    CHECK(MCContentSwap::RunAtStart(*disk, game, *lock, RunningBuild).Outcome == MCContentSwap::MCOutcome::Swapped);
    CHECK_EQ(Read(game / "data" / "changed.fit"), std::string("changed v2"));
    const auto offer = Offered(release, release.Setup());
    REQUIRE(offer.has_value());
    CHECK(offer->ProgramBuild == std::optional<uint64_t>(NewerBuild));
    CHECK(offer->Content == nullptr);
}

TEST_CASE("content updater: an update whose program never went in leaves its files out at the next start: the release "
          "installed plays whole, and the update is offered again with nothing to download twice")
{
    MCHostedRelease release("half");
    const std::filesystem::path& game = release.Game.Path();
    release.Publish(1, 2, NewerBuild);
    const std::unique_ptr<MCUpdateDisk> disk = MakeDisk();
    const MCContentUpdater::MCSetup setup = release.Setup();
    const std::map<std::string, std::string> before = FolderContents(game / "data");
    const std::unique_ptr<MCUpdateLock> lock = MCUpdateLock::Open(game, MCUpdateLock::GameLock);
    REQUIRE(lock != nullptr);

    const auto stageAndArm = [&]
    {
        MCFolderSource source(release.Host.Path());
        const auto offer = Offered(setup, source);
        REQUIRE(offer.has_value());
        CHECK(offer->ProgramBuild == std::optional<uint64_t>(NewerBuild));
        REQUIRE(offer->Content != nullptr);
        REQUIRE(MCContentUpdater::Stage(setup, *disk, source, *offer, GoOn).has_value());
        REQUIRE(MCContentUpdater::Arm(setup, *disk, *offer).has_value());
        return source.Sent();
    };

    CHECK(stageAndArm() != 0);

    // The program's installer failed, or an older program shares the folder: the old release, whole.
    CHECK(MCContentAtStart::SwapStaged({.GameFolder = game, .RunningBuild = RunningBuild, .Content = setup}, "", *lock)
              ->Outcome == MCContentSwap::MCOutcome::Disarmed);
    lock->Release();
    CHECK(FolderContents(game / "data") == before);
    const auto record = MCInstalled::Read(game);
    REQUIRE(record.has_value());
    CHECK_EQ(record->Release, uint64_t{1});
    CHECK(!release.Armed());

    // Offered again, all of it staged already; the new program's start puts it in.
    CHECK_EQ(stageAndArm(), uint64_t{0});
    CHECK(MCContentAtStart::SwapStaged({.GameFolder = game, .RunningBuild = NewerBuild, .Content = setup}, "", *lock)
              ->Outcome == MCContentSwap::MCOutcome::Swapped);
    release.CheckIsRelease2();
}

namespace
{
    /// <summary>
    /// What UPDATE says at a start of the copy, out of the host's reach, once the start's swap ended:
    /// <paramref name="line"/>, a launcher's with no time for it, or none, the player's own.
    /// </summary>
    std::string SaidAtStart(const MCHostedRelease& release, std::string_view line, MCContentSwap::MCOutcome expected)
    {
        const std::unique_ptr<MCUpdateLock> lock = MCUpdateLock::Open(release.Game.Path(), MCUpdateLock::GameLock);
        REQUIRE(lock != nullptr);
        const auto swapped = MCContentAtStart::SwapStaged({.GameFolder = release.Game.Path(),
                                                           .RunningBuild = release.Build,
                                                           .Content = release.Setup(),
                                                           .LobbyTime = {}},
                                                          line, *lock);
        REQUIRE(swapped.has_value());
        CHECK(swapped->Outcome == expected);
        MCUpdaterScope scope(release, true, [nowhere = release.Host.Path() / "nowhere"]
                             { return std::make_unique<MCFolderSource>(nowhere); });
        MCUpdater::CheckAtStart();
        REQUIRE(FramesUntilIdle());
        CHECK(!UpdateRestartOffered());
        CHECK_EQ(MCUpdater::Waiting(), !MCUpdateScreen::StatusText(MCUpdater::Status(), RunningShown).empty());
        return MCUpdateScreen::StatusText(MCUpdater::Status(), RunningShown);
    }
}

TEST_CASE("updater: an update a launcher's start has no time to put in says it installs at the player's own start, at "
          "each such start; one with something in its way is told from its third start")
{
    MCHostedRelease release("put-back");
    const std::filesystem::path& game = release.Game.Path();
    const std::filesystem::path changed = game / "data" / "changed.fit";
    release.Publish(1, 2, NewerBuild);
    release.Build = NewerBuild;
    const std::unique_ptr<MCUpdateDisk> disk = MakeDisk();
    const auto arm = [&]
    {
        MCFolderSource source(release.Host.Path());
        const auto offer = Offered(release.Setup(), source);
        REQUIRE(offer.has_value());
        REQUIRE(MCContentUpdater::Stage(release.Setup(), *disk, source, *offer, GoOn).has_value());
        REQUIRE(MCContentUpdater::Arm(release.Setup(), *disk, *offer).has_value());
    };

    using MCContentSwap::MCOutcome;

    // Its program in, its files put back: told nothing, a player only a launcher starts would never have them, nor any
    // later version.
    arm();
    const std::string waits =
        std::format("Version {} installs when you start Redux HD yourself.", ReleaseOf(release.Setup().RunningVersion));

    for (int start = 0; start < 2; ++start)
    {
        CHECK_EQ(SaidAtStart(release, LauncherJoin, MCOutcome::PutBack), waits);
        CHECK_EQ(Read(changed), std::string("changed v1"));
    }

    // Something in a file's way, the player's own starts too: tried again, then told.
    std::filesystem::remove(changed);
    Write(changed / "in-the-way.txt", "a folder");
    CHECK_EQ(SaidAtStart(release, "", MCOutcome::PutBack), std::string());
    CHECK_EQ(SaidAtStart(release, "", MCOutcome::PutBack), std::string());

    for (int start = 0; start < 2; ++start)
    {
        CHECK_EQ(SaidAtStart(release, "", MCOutcome::PutBack),
                 std::string("The update failed: data/changed.fit: a folder is in its place."));
    }

    // Out of the way, it goes in, and nothing is said.
    std::filesystem::remove_all(changed);
    Write(changed, "changed v1");
    CHECK_EQ(SaidAtStart(release, "", MCOutcome::Swapped), std::string());
    release.CheckIsRelease2();

    // A change of sets put back is no version's update: its own pages show it.
    REQUIRE(MCContentUpdater::Choose(*disk, game, WithoutHd).has_value());
    MCFolderSource source(release.Host.Path());
    const auto removal = MCContentUpdater::CheckSets(release.Setup(), *disk, source);
    REQUIRE(removal.has_value());
    REQUIRE(removal->has_value());
    REQUIRE(MCContentUpdater::Arm(release.Setup(), *disk, **removal).has_value());
    CHECK_EQ(SaidAtStart(release, LauncherJoin, MCOutcome::PutBack), std::string());
}

TEST_CASE(
    "updater: a release to download by hand is shown, with nothing to install: INSTALL does nothing, SKIP keeps it "
    "off, asking shows it again, and the HD pack changes meanwhile")
{
    MCHostedRelease release("by-hand-updater");
    UpdateToRelease2(release);
    release.Publish(2, 3, NewerBuild);

    // A system with no program in the release; and a Mac whose own updater couldn't start.
    for (const bool backend : {true, false})
    {
        MCContentUpdater::MCSetup setup = backend ? release.OtherSetup() : release.Setup();
        MCUpdaterScope scope(release, backend);
        MCUpdater::SetContent(setup, [host = release.Host.Path()] { return std::make_unique<MCFolderSource>(host); });
        MCUpdater::CheckAtStart();
        REQUIRE(FramesUntilIdle());
        CHECK(Stage() == MCStage::Found);
        CHECK(MCUpdater::Status().Brings == MCUpdater::MCBrings::ByHand);
        CHECK(!MCUpdater::Status().Required);
        CHECK_EQ(MCUpdater::Status().Version, std::string(ReleaseVersion));
        CHECK_EQ(MCUpdater::Status().Notes, std::string(ReleaseNotes));
        CHECK_EQ(MCUpdater::Status().Expected, uint64_t{0});
        CHECK(scope.Program->Checks.empty());
        CHECK_EQ(UpdateLineText(), std::format("VERSION {} IS OUT", ReleaseVersion));
        CHECK_EQ(MCMainMenuModel::Foot().Update, std::format("Version {} is out", ReleaseVersion));
        CHECK(!UpdateRestartOffered());

        MCUpdater::Answer(MCAnswer::Install);
        CHECK(Stage() == MCStage::Found);
        CHECK(!MCUpdater::Working());
        CHECK(!release.Armed());

        // SKIP: nothing shown, at the next look either, until the player asks.
        MCUpdater::Answer(MCAnswer::Skip);
        CHECK(Stage() == MCStage::None);
        MCUpdater::LookNow();
        REQUIRE(FramesUntilIdle());
        CHECK(Stage() == MCStage::Found);
        CHECK(MCUpdater::Look() == MCLook::None);
        CHECK(MCUpdater::Status().Brings == MCUpdater::MCBrings::ByHand);
    }

    // The HD pack taken out, then got, from the release installed while it shows.
    for (const bool hd : {false, true})
    {
        MCUpdaterScope scope(release, false);
        MCUpdater::CheckAtStart();
        REQUIRE(FramesUntilIdle());
        REQUIRE(MCUpdater::Status().Brings == MCUpdater::MCBrings::ByHand);
        CHECK(MCUpdater::HdPack().Hold == MCUpdater::MCHdHold::None);
        MCUpdater::ChooseHd(hd);
        REQUIRE(FramesUntil([] { return MCUpdater::HdPack().Stage == MCStage::Ready; }));
        CHECK(Stage() == MCStage::Found);
        CHECK(MCUpdater::Status().Brings == MCUpdater::MCBrings::ByHand);
        REQUIRE(MCContentSwap::Run(*MakeDisk(), release.Game.Path()).Outcome == MCContentSwap::MCOutcome::Swapped);
        CHECK(InstalledSets(release) == (hd ? WithHd : WithoutHd));
    }

    // One chosen in an earlier run, stopped as the game quit: the start's check goes on with it.
    {
        REQUIRE(MCContentUpdater::Choose(*MakeDisk(), release.Game.Path(), WithoutHd).has_value());
        MCUpdaterScope scope(release, false);
        MCUpdater::CheckAtStart();
        CHECK(FramesUntil([] { return MCUpdater::HdPack().Stage == MCStage::Ready; }));
        CHECK(MCUpdater::Status().Brings == MCUpdater::MCBrings::ByHand);
        REQUIRE(MCContentSwap::Run(*MakeDisk(), release.Game.Path()).Outcome == MCContentSwap::MCOutcome::Swapped);
        CHECK(InstalledSets(release) == WithoutHd);
    }

    // Skipped, the next start says nothing.
    {
        MCUpdaterScope scope(release, false);
        MCUpdater::CheckAtStart();
        REQUIRE(FramesUntilIdle());
        MCUpdater::Answer(MCAnswer::Skip);
        MCUpdater::Quit();
    }

    MCUpdaterScope scope(release, false);
    MCUpdater::CheckAtStart();
    REQUIRE(FramesUntilIdle());
    CHECK(Stage() == MCStage::None);
}

TEST_CASE("updater: another version's game files alone, for someone's own newer build, are never called that version "
          "with this build, nor a version to restart into")
{
    MCHostedRelease release("own-build");
    release.Build = NewerBuild;
    MCUpdaterScope scope(release, true);
    CheckUntilFound(scope, std::nullopt);
    CHECK(MCUpdater::Status().Brings == MCUpdater::MCBrings::Files);
    CHECK_EQ(MCUpdater::Status().Version, std::string(ReleaseVersion));
    CHECK_EQ(MCMainMenuModel::Foot().Update, std::string("Update"));
    CHECK_EQ(MCUpdateScreen::StatusText(MCUpdater::Status(), "0.3.0 (600)"),
             std::format("New game files for {} are out: {} to download.", ReleaseVersion,
                         MCUpdateWork::SizeText(release.ContentBytes())));
    MCUpdater::Answer(MCAnswer::Install);
    REQUIRE(FramesUntil([] { return Stage() == MCStage::Ready; }));
    CHECK_EQ(MCUpdateScreen::StatusText(MCUpdater::Status(), "0.3.0 (600)"),
             std::format("New game files for {} are in. Restart to play them.", ReleaseVersion));

    // The program current: that version, as ever.
    MCHostedRelease current("own-release");
    MCUpdaterScope again(current, true);
    CheckUntilFound(again, std::nullopt);
    CHECK(MCUpdater::Status().Brings == MCUpdater::MCBrings::Files);
    CHECK_EQ(MCUpdater::Status().Version, std::format("{} ({})", ReleaseVersion, RunningBuild));
    CHECK_EQ(MCMainMenuModel::Foot().Update, std::format("Update to {}", ReleaseVersion));
}

namespace
{
    /// <summary>
    /// <paramref name="release"/>'s list with the original's MCX.EXE and MCEditor.exe, hosted: where Redux's launcher
    /// and editor are in a Windows Redux HD.
    /// </summary>
    void ListPrograms(MCHostedRelease& release)
    {
        const std::string zip = StoredZip({{"MCX.EXE", "the original game"}, {"MCEditor.exe", "the original editor"}});
        Write(release.Host.Path() / "program-2.zip", zip);
        release.List.Zips.push_back({"program-2.zip", zip.size(), MCSha256::Of(zip)});

        for (const std::string_view path : {"MCX.EXE", "MCEditor.exe"})
        {
            const std::string_view bytes = path == "MCX.EXE" ? "the original game" : "the original editor";
            release.List.Files.push_back({.Path = std::string(path),
                                          .Set = "game",
                                          .Size = bytes.size(),
                                          .Sha256 = MCSha256::Of(bytes),
                                          .Zip = "program-2.zip"});
        }

        release.SetList(release.List);
    }
}

TEST_CASE("content updater: on Windows the first start leaves the setup's launcher and editor in MCX.EXE's and "
          "MCEditor.exe's places; on the Mac they're the release's, but in a Windows Redux HD's folder")
{
    MCHostedRelease release("program-files");
    const std::filesystem::path& game = release.Game.Path();
    const std::unique_ptr<MCUpdateDisk> disk = MakeDisk();
    ListPrograms(release);

    // A folder the setup prepared: the launcher and Redux's editor, and its HD answer.
    const auto installFor = [&](std::string_view platform, bool windowsProgram = false)
    {
        std::filesystem::remove_all(game);

        if (windowsProgram)
        {
            Write(game / "MCRedux.exe", "the Windows game");
        }

        Write(game / "MCX.EXE", "the launcher");
        Write(game / "MCEditor.exe", "Redux's editor");
        REQUIRE(MCContentUpdater::Choose(*disk, game, WithoutHd).has_value());
        MCContentUpdater::MCSetup setup = release.Setup();
        setup.Platform = platform;
        MCFolderSource source(release.Host.Path());
        REQUIRE(MCContentUpdater::Install(setup, *disk, source, GoOn).has_value());
        REQUIRE(MCContentSwap::Run(*disk, game).Outcome == MCContentSwap::MCOutcome::Swapped);
        CHECK_EQ(Read(game / "data" / "same.fit"), std::string("same in both"));
        const auto record = MCInstalled::Read(game);
        REQUIRE(record.has_value());
        return *record;
    };

    const MCInstalled::MCRecord windows = installFor(MCReleaseFile::WindowsPlatform);
    CHECK_EQ(Read(game / "MCX.EXE"), std::string("the launcher"));
    CHECK_EQ(Read(game / "MCEditor.exe"), std::string("Redux's editor"));
    CHECK(!std::filesystem::exists(game / "Redux backup" / "MCX.EXE"));
    CHECK(!windows.Files.contains("MCX.EXE"));
    CHECK(!windows.Files.contains("MCEDITOR.EXE"));

    const MCInstalled::MCRecord mac = installFor(MCReleaseFile::MacPlatform);
    CHECK_EQ(Read(game / "MCX.EXE"), std::string("the original game"));
    CHECK_EQ(Read(game / "MCEditor.exe"), std::string("the original editor"));
    CHECK_EQ(Read(game / "Redux backup" / "MCX.EXE"), std::string("the launcher"));
    CHECK(mac.Files.contains("MCX.EXE"));

    // The Mac app on a Windows Redux HD's folder (a CrossOver bottle's): the game's files go in, the program's stay.
    const MCInstalled::MCRecord shared = installFor(MCReleaseFile::MacPlatform, true);
    CHECK_EQ(Read(game / "MCRedux.exe"), std::string("the Windows game"));
    CHECK_EQ(Read(game / "MCX.EXE"), std::string("the launcher"));
    CHECK_EQ(Read(game / "MCEditor.exe"), std::string("Redux's editor"));
    CHECK(!std::filesystem::exists(game / "Redux backup" / "MCX.EXE"));
    CHECK(!shared.Files.contains("MCX.EXE"));
    CHECK(!shared.Files.contains("MCEDITOR.EXE"));
}

TEST_CASE("content updater: an update a Mac's earlier version armed over a Windows Redux HD goes in without that "
          "program's files; in a plain folder they're the release's")
{
    for (const bool windowsProgram : {true, false})
    {
        MCHostedRelease release(windowsProgram ? "armed-over-windows" : "armed-over-plain");
        const std::filesystem::path& game = release.Game.Path();
        const std::unique_ptr<MCUpdateDisk> disk = MakeDisk();
        ListPrograms(release);
        Write(game / "MCX.EXE", "the launcher");
        Write(game / "MCEditor.exe", "Redux's editor");
        MCFolderSource source(release.Host.Path());
        const auto offer = Offered(release.Setup(), source);
        REQUIRE(offer.has_value());
        REQUIRE(MCContentUpdater::Stage(release.Setup(), *disk, source, *offer, GoOn).has_value());
        REQUIRE(MCContentUpdater::Arm(release.Setup(), *disk, *offer).has_value());

        // Planned as 0.9.4 and those before it did, not looking for the Windows program beside them.
        if (windowsProgram)
        {
            Write(game / "MCRedux.exe", "the Windows game");
        }

        const std::unique_ptr<MCUpdateLock> lock = MCUpdateLock::Open(game, MCUpdateLock::GameLock);
        REQUIRE(lock != nullptr);
        CHECK(MCContentAtStart::SwapStaged(
                  {.GameFolder = game, .RunningBuild = RunningBuild, .Content = release.Setup()}, "", *lock)
                  ->Outcome == MCContentSwap::MCOutcome::Swapped);
        CHECK_EQ(Read(game / "MCX.EXE"), std::string(windowsProgram ? "the launcher" : "the original game"));
        CHECK_EQ(Read(game / "MCEditor.exe"), std::string(windowsProgram ? "Redux's editor" : "the original editor"));
        CHECK_EQ(std::filesystem::exists(game / "Redux backup" / "MCX.EXE"), !windowsProgram);
        CHECK_EQ(Read(game / "data" / "changed.fit"), std::string("changed v2"));
        const auto record = MCInstalled::Read(game);
        REQUIRE(record.has_value());
        CHECK_EQ(record->Release, uint64_t{2});
        CHECK_EQ(record->Files.contains("MCX.EXE"), !windowsProgram);
        CHECK_EQ(record->Files.contains("MCEDITOR.EXE"), !windowsProgram);
    }
}

namespace
{
    /// <summary>The Windows setup a release names, as hosted, and the arguments that run it silently.</summary>
    constexpr std::string_view ProgramsAddress = "https://example.test/programs";
    constexpr std::string_view SetupName = "MechCommander-Redux-Setup-600.exe";
    constexpr std::string_view SetupArguments = "/VERYSILENT /SUPPRESSMSGBOXES /NORESTART";
    constexpr std::string_view SetupBytes = "a stand-in for the setup";
    constexpr std::string_view Blocked = "Windows blocked the update (Smart App Control, error 4551)";

    /// <summary>release.json naming <paramref name="setup"/> as Windows' program for build 600 (its hash, unless given).</summary>
    void PublishSetup(const MCHostedRelease& release, std::string_view setup,
                      std::optional<MCSha256::MCDigest> hash = std::nullopt)
    {
        Write(release.Host.Path() / "programs" / SetupName, setup);
        MCReleaseFile::MCRelease entry{.Number = 2,
                                       .Version = std::string(ReleaseVersion),
                                       .Notes = std::string(ReleaseNotes),
                                       .List = MCSha256::Of(release.ListText),
                                       .ListSize = release.ListText.size()};
        entry.Programs["windows"] = {.Build = NewerBuild,
                                     .Size = setup.size(),
                                     .Sha256 = hash.value_or(MCSha256::Of(setup)),
                                     .Url = std::format("{}/{}", ProgramsAddress, SetupName),
                                     .Silent = std::string(SetupArguments)};
        const MCReleaseFile::MCReleases releases{.Format = 1, .Issue = 1, .Current = entry};
        Write(release.Host.Path() / "release.json",
              release.ReleaseKey.Envelope(MCSignedFile::ReleaseType, MCReleaseFile::ReleasesPayload(releases)));
    }

    /// <summary>What the stand-in for Windows was asked: the setups judged and started, the quits.</summary>
    struct MCSetupLog
    {
        std::vector<std::filesystem::path> Judged;
        std::vector<std::tuple<std::filesystem::path, std::string, bool>> Started;
        int32_t Quits = 0;
        /// <summary>Why it won't run a setup (empty: it runs it).</summary>
        std::string Refusal;
        /// <summary>Whether the setup installed the copy (its uninstall entry names the folder), and the folders asked.</summary>
        bool SetupOwns = true;
        std::vector<std::filesystem::path> OwnsAsked;
    };

    /// <summary>The arguments the setup runs with for the copy: release.json's, and the copy's folder.</summary>
    std::string ArgumentsFor(const std::filesystem::path& game)
    {
        return std::format("{} /DIR=\"{}\"", SetupArguments, MCFileSystem::ToUtf8(MCSetupBackend::NamedFolder(game)));
    }

    /// <summary>The stand-in's answer whether the setup installed a copy: <see cref="MCSetupLog::SetupOwns"/>.</summary>
    MCProgramSwap::MCSetupOwns OwnsFrom(const std::shared_ptr<MCSetupLog>& log)
    {
        return [log](const std::filesystem::path& folder)
        {
            log->OwnsAsked.push_back(folder);
            return log->SetupOwns;
        };
    }

    MCSetupBackend::MCPlatform FakeWindows(const std::shared_ptr<MCSetupLog>& log)
    {
        return {.Runnable =
                    [log](const std::filesystem::path& setup)
                {
                    log->Judged.push_back(setup);
                    return log->Refusal;
                },
                .Start =
                    [log](const std::filesystem::path& setup, std::string_view arguments, bool restart)
                {
                    log->Started.emplace_back(setup, std::string(arguments), restart);
                    return std::string();
                },
                .Quit = [log] { log->Quits++; },
                .SetupOwns = OwnsFrom(log)};
    }

    /// <summary>The updater on Windows for the test's length: the content's, and the setup's backend.</summary>
    class MCSetupScope
    {
    public:
        explicit MCSetupScope(const MCHostedRelease& release)
        {
            MCSetupBackend::MCSourceFor programs = [host = release.Host.Path()](std::string_view folder)
                -> std::expected<std::unique_ptr<MCContentStage::MCSource>, std::string>
            {
                if (folder != ProgramsAddress)
                {
                    return std::unexpected(std::format("{} isn't hosted", folder));
                }

                return std::make_unique<MCFolderSource>(host / "programs");
            };

            MCContentUpdater::MCSetup setup = release.Setup();
            setup.Platform = "windows";
            setup.SetupOwns = OwnsFrom(Log);
            MCUpdater::SetBackend(
                MCSetupBackend::Make(release.Game.Path(), std::string(RunningShown), programs, FakeWindows(Log)));
            MCUpdater::SetContent(setup,
                                  [host = release.Host.Path()] { return std::make_unique<MCFolderSource>(host); });
        }

        ~MCSetupScope()
        {
            MCUpdater::ClearContent();
            MCUpdater::SetBackend(nullptr);
        }

        MCSetupScope(const MCSetupScope&) = delete;
        MCSetupScope& operator=(const MCSetupScope&) = delete;

        std::shared_ptr<MCSetupLog> Log = std::make_shared<MCSetupLog>();
    };

    std::filesystem::path Downloaded(const MCHostedRelease& release)
    {
        return release.Game.Path() / "Redux update" / "program" / "setup-600.exe";
    }

    std::filesystem::path ArmedRecord(const MCHostedRelease& release)
    {
        return release.Game.Path() / "Redux update" / "program" / "armed.json";
    }

    /// <summary>The update found, then INSTALL: on to READY, or a failure.</summary>
    void InstallUntilDone()
    {
        MCUpdater::CheckAtStart();
        REQUIRE(FramesUntil([] { return Stage() == MCStage::Found; }));
        MCUpdater::Answer(MCAnswer::Install);
        REQUIRE(FramesUntil([] { return Stage() == MCStage::Ready || Stage() == MCStage::Failed; }));
    }
}

TEST_CASE("updater on Windows: the setup release.json names is downloaded, checked and armed with the content; RESTART "
          "runs it as the game ends, asking it to start the game again")
{
    MCHostedRelease release("setup-backend");
    PublishSetup(release, SetupBytes);
    MCSetupScope scope(release);
    MCUpdater::CheckAtStart();
    REQUIRE(FramesUntil([] { return Stage() == MCStage::Found; }));
    CHECK_EQ(MCUpdater::Status().Version, std::string("0.2.2 (600)"));
    CHECK_EQ(MCUpdater::Status().Expected, release.ContentBytes() + SetupBytes.size());

    MCUpdater::Answer(MCAnswer::Install);
    REQUIRE(FramesUntil([] { return Stage() == MCStage::Ready || Stage() == MCStage::Failed; }));
    REQUIRE(Stage() == MCStage::Ready);
    CHECK(release.Armed());
    CHECK_EQ(Read(Downloaded(release)), std::string(SetupBytes));
    CHECK(std::filesystem::exists(ArmedRecord(release)));
    CHECK(scope.Log->Judged == std::vector{Downloaded(release)});

    // RESTART: the game quits, and the setup starts as it ends.
    MCUpdater::Answer(MCAnswer::Install);
    CHECK(Stage() == MCStage::Installing);
    CHECK_EQ(scope.Log->Quits, 1);
    CHECK(scope.Log->Started.empty());
    MCUpdater::Quit();
    REQUIRE_EQ(scope.Log->Started.size(), size_t{1});
    CHECK(std::get<0>(scope.Log->Started.front()) == Downloaded(release));
    CHECK_EQ(std::get<1>(scope.Log->Started.front()), ArgumentsFor(release.Game.Path()));
    CHECK(std::get<2>(scope.Log->Started.front()));
    CHECK(!std::filesystem::exists(ArmedRecord(release)));
}

TEST_CASE("updater on Windows: a setup that isn't release.json's, or that Windows won't run, fails the update, saying "
          "why; nothing is armed")
{
    {
        MCHostedRelease release("setup-not-named");
        PublishSetup(release, SetupBytes, MCSha256::Of("another setup"));
        MCSetupScope scope(release);
        InstallUntilDone();
        CHECK(Stage() == MCStage::Failed);
        CHECK(MCUpdater::Status().Error.find("isn't the one release.json names") != std::string::npos);
        CHECK(!release.Armed());
        CHECK(!std::filesystem::exists(Downloaded(release)));
        CHECK(scope.Log->Judged.empty());
        MCUpdater::Quit();
        CHECK(scope.Log->Started.empty());
    }

    MCHostedRelease release("setup-blocked");
    PublishSetup(release, SetupBytes);
    MCSetupScope scope(release);
    scope.Log->Refusal = Blocked;
    InstallUntilDone();
    CHECK(Stage() == MCStage::Failed);
    CHECK_EQ(MCUpdater::Status().Error, std::string(Blocked));
    CHECK(!release.Armed());
    CHECK(!std::filesystem::exists(ArmedRecord(release)));
    MCUpdater::Quit();
    CHECK(scope.Log->Started.empty());
}

TEST_CASE("updater on Windows: quitting with the update ready runs the setup; one armed and never run (the game ended "
          "first) runs at the next start, once, when no other copy runs; once in, its files go")
{
    MCHostedRelease release("setup-quit");
    PublishSetup(release, SetupBytes);

    {
        MCSetupScope scope(release);
        InstallUntilDone();
        REQUIRE(Stage() == MCStage::Ready);
        MCUpdater::Quit();
        REQUIRE_EQ(scope.Log->Started.size(), size_t{1});
        CHECK(!std::get<2>(scope.Log->Started.front()));
    }

    // Armed, and the game ended before it quit: the next start runs it, asking for the game again; a start after that
    // doesn't (it ran once).
    std::filesystem::remove_all(release.Game.Path() / "Redux update");
    Write(release.Game.Path() / "Redux update" / "installed.json", MCInstalled::Text(release.Installed));

    {
        MCSetupScope scope(release);
        InstallUntilDone();
        REQUIRE(Stage() == MCStage::Ready);
    }

    REQUIRE(std::filesystem::exists(ArmedRecord(release)));
    const auto log = std::make_shared<MCSetupLog>();

    // Another copy running (at its own READY, or playing on): the setup waits for it to quit.
    {
        const std::unique_ptr<MCUpdateLock> running = MCUpdateLock::Open(release.Game.Path(), MCUpdateLock::GameLock);
        REQUIRE(running != nullptr);
        REQUIRE(running->TryShared());
        CHECK(!MCSetupBackend::RunLeftOver(release.Game.Path(), RunningBuild, FakeWindows(log)));
        CHECK(log->Started.empty());
        CHECK(std::filesystem::exists(ArmedRecord(release)));
    }

    // Alone, it runs, the game's lock held exclusive until the setup has started: no copy plays meanwhile.
    MCSetupBackend::MCPlatform probing = FakeWindows(log);
    bool heldWhileStarting = false;
    probing.Start = [start = probing.Start, &heldWhileStarting, &release](const std::filesystem::path& setup,
                                                                          std::string_view arguments, bool restart)
    {
        const std::unique_ptr<MCUpdateLock> other = MCUpdateLock::Open(release.Game.Path(), MCUpdateLock::GameLock);
        heldWhileStarting = other != nullptr && !other->TryShared();
        return start(setup, arguments, restart);
    };

    CHECK(MCSetupBackend::RunLeftOver(release.Game.Path(), RunningBuild, probing));
    CHECK(heldWhileStarting);
    REQUIRE_EQ(log->Started.size(), size_t{1});
    CHECK(std::get<0>(log->Started.front()) == Downloaded(release));
    CHECK_EQ(std::get<1>(log->Started.front()), ArgumentsFor(release.Game.Path()));
    CHECK(std::get<2>(log->Started.front()));
    CHECK(!MCSetupBackend::RunLeftOver(release.Game.Path(), RunningBuild, FakeWindows(log)));
    CHECK_EQ(log->Started.size(), size_t{1});
    CHECK(std::filesystem::exists(Downloaded(release)));

    // The new build's start: the setup's folder goes.
    CHECK(!MCSetupBackend::RunLeftOver(release.Game.Path(), NewerBuild, FakeWindows(log)));
    CHECK(!std::filesystem::exists(release.Game.Path() / "Redux update" / "program"));
}

namespace
{
    /// <summary>The Windows program's files, each build's bytes; the README the same in both.</summary>
    constexpr std::array<std::pair<std::string_view, std::string_view>, 3> OldProgram{
        {{"MCRedux.exe", "the game, build 500"}, {"SDL3.dll", "SDL, build 500"}, {"README.txt", "the README"}}};
    constexpr std::array<std::pair<std::string_view, std::string_view>, 3> NewProgram{
        {{"MCRedux.exe", "the game, build 600"}, {"SDL3.dll", "SDL, build 600"}, {"README.txt", "the README"}}};
    constexpr std::string_view ProgramZipName = "MechCommander-Redux-600-windows-program.zip";

    /// <summary>
    /// release.json naming the setup and, at setup level <paramref name="level"/>, the program's files and their zip;
    /// the copy's setup at <paramref name="copyLevel"/>, its program build 500's.
    /// </summary>
    void PublishProgram(const MCHostedRelease& release, uint64_t level, uint64_t copyLevel,
                        std::optional<MCReleaseFile::MCRequired> required = std::nullopt)
    {
        PublishSetup(release, SetupBytes);
        std::vector<std::pair<std::string, std::string>> entries;
        MCReleaseFile::MCProgram program;

        for (const auto& [name, bytes] : NewProgram)
        {
            entries.emplace_back(name, bytes);
            program.Files.push_back({.Name = std::string(name), .Size = bytes.size(), .Sha256 = MCSha256::Of(bytes)});
        }

        const std::string zip = StoredZip(entries);
        Write(release.Host.Path() / "programs" / ProgramZipName, zip);
        MCReleaseFile::MCRelease entry{.Number = 2,
                                       .Version = std::string(ReleaseVersion),
                                       .Notes = std::string(ReleaseNotes),
                                       .List = MCSha256::Of(release.ListText),
                                       .ListSize = release.ListText.size()};
        program.Build = NewerBuild;
        program.Size = SetupBytes.size();
        program.Sha256 = MCSha256::Of(SetupBytes);
        program.Url = std::format("{}/{}", ProgramsAddress, SetupName);
        program.Silent = std::string(SetupArguments);
        program.Zip = MCReleaseFile::MCHostedFile{.Url = std::format("{}/{}", ProgramsAddress, ProgramZipName),
                                                  .Size = zip.size(),
                                                  .Sha256 = MCSha256::Of(zip)};
        program.SetupLevel = level;
        entry.Programs["windows"] = program;
        const MCReleaseFile::MCReleases releases{
            .Format = 1, .Issue = 1, .Current = entry, .Required = std::move(required)};
        Write(release.Host.Path() / "release.json",
              release.ReleaseKey.Envelope(MCSignedFile::ReleaseType, MCReleaseFile::ReleasesPayload(releases)));

        for (const auto& [name, bytes] : OldProgram)
        {
            Write(release.Game.Path() / name, bytes);
        }

        Write(release.Game.Path() / MCFileSystem::FromUtf8(MCProgramSwap::SetupFile),
              std::format(R"({{"level": {}}})", copyLevel));
    }

    /// <summary>Whether the copy's program is <paramref name="program"/>'s files.</summary>
    template <typename T> bool ProgramIs(const MCHostedRelease& release, const T& program)
    {
        return std::ranges::all_of(program, [&](const auto& file)
                                   { return Read(release.Game.Path() / file.first) == file.second; });
    }

    std::filesystem::path StagedProgram(const MCHostedRelease& release, std::string_view name)
    {
        return release.Game.Path() / MCFileSystem::FromUtf8(MCProgramSwap::StagedFolder) / "600" /
               MCFileSystem::FromUtf8(name);
    }

    /// <summary>For the test's length, what the game starts ends with it (a lobby's job).</summary>
    struct MCInAJob
    {
        MCInAJob() { MCUpdater::SetCanStartAgain(false); }
        ~MCInAJob() { MCUpdater::SetCanStartAgain(true); }
        MCInAJob(const MCInAJob&) = delete;
        MCInAJob& operator=(const MCInAJob&) = delete;
    };
}

TEST_CASE("updater on Windows: a release at the copy's setup level fetches the program's zip and swaps its files in "
          "before the content is armed; the next start plays it, RESTART starting the game itself, no setup run")
{
    MCHostedRelease release("swap-backend");
    PublishProgram(release, 1, 1);
    MCSetupScope scope(release);
    const auto quits = std::make_shared<int32_t>(0);
    MCUpdater::SetQuit([quits] { ++*quits; });
    MCUpdater::CheckAtStart();
    REQUIRE(FramesUntil([] { return Stage() == MCStage::Found; }));
    CHECK_EQ(MCUpdater::Status().Expected,
             release.ContentBytes() + std::filesystem::file_size(release.Host.Path() / "programs" / ProgramZipName));

    MCUpdater::Answer(MCAnswer::Install);
    REQUIRE(FramesUntil([] { return Stage() == MCStage::Ready || Stage() == MCStage::Failed; }));
    REQUIRE_EQ(MCUpdater::Status().Error, std::string());
    REQUIRE(Stage() == MCStage::Ready);
    CHECK(MCUpdater::Status().GoesIn == MCUpdater::MCGoesIn::NextStart);
    CHECK(release.Armed());
    CHECK(ProgramIs(release, NewProgram));
    CHECK(!std::filesystem::exists(Downloaded(release)));
    CHECK(scope.Log->Judged == std::vector{StagedProgram(release, "MCRedux.exe")});

    // RESTART: the game quits and starts itself again; no setup runs as it ends.
    MCUpdater::Answer(MCAnswer::Install);
    CHECK_EQ(*quits, 1);
    CHECK(MCUpdater::RestartWanted());
    MCUpdater::Quit();
    CHECK(scope.Log->Started.empty());
    CHECK_EQ(scope.Log->Quits, 0);
    MCUpdater::SetQuit(nullptr);
}

TEST_CASE(
    "updater on Windows: below the lowest release a copy may stay on, the program's zip downloads and swaps in by "
    "itself, the content left as it was; the next start plays the new program")
{
    MCHostedRelease release("forced-swap");
    PublishProgram(release, 1, 1, MCReleaseFile::MCRequired{.Release = 2, .Builds = {{"windows", NewerBuild}}});
    MCSetupScope scope(release);
    MCUpdater::CheckAtStart();
    REQUIRE(FramesUntil([] { return Stage() == MCStage::Ready || Stage() == MCStage::Failed; }));
    REQUIRE_EQ(MCUpdater::Status().Error, std::string());
    CHECK(MCUpdater::Status().GoesIn == MCUpdater::MCGoesIn::NextStart);
    CHECK(ProgramIs(release, NewProgram));
    CHECK(!release.Armed());
    CHECK(!MCInstalled::ReadDue(*MakeDisk(), release.Game.Path()).has_value());
    CHECK(scope.Log->Started.empty());
    MCUpdater::Quit();
    CHECK(scope.Log->Started.empty());
}

TEST_CASE("updater on Windows: Windows refusing the new program fails the update before anything changes; the content "
          "isn't armed")
{
    MCHostedRelease release("swap-refused");
    PublishProgram(release, 1, 1);
    MCSetupScope scope(release);
    scope.Log->Refusal = Blocked;
    InstallUntilDone();
    CHECK(Stage() == MCStage::Failed);
    CHECK_EQ(MCUpdater::Status().Error, std::string(Blocked));
    CHECK(!release.Armed());
    CHECK(ProgramIs(release, OldProgram));
    MCUpdater::Quit();
    CHECK(scope.Log->Started.empty());
}

TEST_CASE("updater on Windows: a release whose setup level is above the copy's runs its setup; in a job that ends what "
          "the game starts, it waits armed, with no RESTART, for a start that can run it")
{
    MCHostedRelease release("setup-level");
    PublishProgram(release, 2, 1);
    MCInAJob job;

    {
        MCSetupScope scope(release);
        InstallUntilDone();
        REQUIRE_EQ(MCUpdater::Status().Error, std::string());
        REQUIRE(Stage() == MCStage::Ready);
        CHECK(MCUpdater::Status().GoesIn == MCUpdater::MCGoesIn::PlayersStart);
        CHECK_EQ(Read(Downloaded(release)), std::string(SetupBytes));
        CHECK(ProgramIs(release, OldProgram));

        // RESTART isn't taken, and quitting starts nothing: the setup would end with the game.
        MCUpdater::Answer(MCAnswer::Install);
        CHECK(Stage() == MCStage::Ready);
        CHECK_EQ(scope.Log->Quits, 0);
        MCUpdater::Quit();
        CHECK(scope.Log->Started.empty());
    }

    REQUIRE(std::filesystem::exists(ArmedRecord(release)));
    const auto log = std::make_shared<MCSetupLog>();
    CHECK(!MCSetupBackend::RunLeftOver(release.Game.Path(), RunningBuild, FakeWindows(log), false));
    CHECK(log->Started.empty());
    CHECK(std::filesystem::exists(ArmedRecord(release)));

    // Its files wait with it: the launcher's game plays the release installed whole, its update still ready.
    const std::filesystem::path& game = release.Game.Path();
    const std::unique_ptr<MCUpdateLock> lock = MCUpdateLock::Open(game, MCUpdateLock::GameLock);
    REQUIRE(lock != nullptr);
    MCContentUpdater::MCSetup setup = release.Setup();
    setup.Platform = MCReleaseFile::WindowsPlatform;
    const auto swapFor = [&](uint64_t build)
    {
        const auto swapped = MCContentAtStart::SwapStaged({.GameFolder = game, .RunningBuild = build, .Content = setup},
                                                          LauncherJoin, *lock);
        lock->Release();
        REQUIRE(swapped.has_value());
        return swapped->Outcome;
    };

    CHECK(swapFor(RunningBuild) == MCContentSwap::MCOutcome::PutBack);
    CHECK_EQ(Read(game / "data" / "changed.fit"), std::string("changed v1"));
    CHECK(release.Armed());

    // UPDATE says so at each such start, as it did once armed: nothing to install or restart into, the HD pack's change
    // waiting for it. Told nothing, a player only a launcher starts would stay on the old version for good.
    {
        MCSetupScope again(release);
        MCUpdater::CheckAtStart();
        REQUIRE(FramesUntilIdle());
        REQUIRE(Stage() == MCStage::Ready);
        CHECK(MCUpdater::Status().GoesIn == MCUpdater::MCGoesIn::PlayersStart);
        // A game picked on INTERNET that needs it isn't promised either: there's no RESTART to join it by.
        MCLobbyUpdate::JoinAfterUpdate(
            MCLobbyUpdate::MCJoinAfter{.Code = "W8ZE", .Name = "Next version", .PlayerName = "Commander"});
        CHECK_EQ(MCUpdateScreen::StatusText(MCUpdater::Status(), RunningShown),
                 std::format("Version {} installs when you start Redux HD yourself.", ReleaseVersion));
        MCLobbyUpdate::JoinAfterUpdate(std::nullopt);
        CHECK_EQ(MCMainMenuModel::Foot().Update, std::format("Update to {}", ReleaseVersion));
        CHECK(!UpdateRestartOffered());
        CHECK(MCUpdater::HdPack().Hold == MCUpdater::MCHdHold::UpdateReady);
        MCUpdater::Answer(MCAnswer::Install);
        CHECK(Stage() == MCStage::Ready);
        MCUpdater::Quit();
        CHECK(again.Log->Started.empty());
    }

    // A second copy of the player's own, beside the one that armed it, says nothing of it.
    {
        MCUpdater::SetCanStartAgain(true);
        MCSetupScope second(release);
        MCUpdater::CheckAtStart();
        REQUIRE(FramesUntilIdle());
        CHECK(Stage() == MCStage::None);
        MCUpdater::SetCanStartAgain(false);
    }

    REQUIRE(std::filesystem::exists(ArmedRecord(release)));

    // A start the player makes runs it, and the new program's start puts the files in.
    CHECK(MCSetupBackend::RunLeftOver(release.Game.Path(), RunningBuild, FakeWindows(log), true));
    REQUIRE_EQ(log->Started.size(), size_t{1});
    CHECK(std::get<0>(log->Started.front()) == Downloaded(release));
    REQUIRE(release.Armed());
    CHECK(swapFor(NewerBuild) == MCContentSwap::MCOutcome::Swapped);
    release.CheckIsRelease2();
}

TEST_CASE("updater on Windows: a setup that waits for the player's own start is named by its own version, a later "
          "release out or skipped, and offline; armed with none kept, only while its release is the one out")
{
    MCHostedRelease release("setup-named");
    PublishProgram(release, 2, 1);
    MCInAJob job;

    {
        MCSetupScope scope(release);
        InstallUntilDone();
        REQUIRE(Stage() == MCStage::Ready);
        MCUpdater::Quit();
    }

    // What a later start by the launcher says, and the notes it shows.
    const auto said = [&]
    {
        MCSetupScope scope(release);
        MCUpdater::CheckAtStart();
        REQUIRE(FramesUntilIdle());
        return std::pair(MCUpdateScreen::StatusText(MCUpdater::Status(), RunningShown), MCUpdater::Status().Notes);
    };

    const auto itsOwn = [](std::string_view notes)
    {
        return std::pair(std::format("Version {} installs when you start Redux HD yourself.", ReleaseVersion),
                         std::string(notes));
    };

    // As 0.9.4 and the versions before it armed one, and read it still: no version.
    const std::string armed = Read(ArmedRecord(release));
    MCUpdateJson::MCJson before = MCUpdateJson::Object(armed);
    CHECK_EQ(before.erase("version"), size_t{1});
    CHECK(before.contains("build"));
    CHECK(before.contains("sha256"));
    CHECK(before.contains("arguments"));
    Write(ArmedRecord(release), before.dump());
    CHECK(said() == itsOwn(ReleaseNotes));

    // The next release out: it isn't what waits.
    MCReleaseFile::MCRelease next = release.Entry(3, NewerBuild + 1);
    next.Version = "0.2.3";
    next.Notes = "Later missions.";
    release.Publish({.Format = 1, .Issue = 2, .Current = next});
    CHECK(said() == std::pair(std::string(), std::string()));
    Write(ArmedRecord(release), armed);
    CHECK(said() == itsOwn(""));
    REQUIRE(MCContentUpdater::Skip(release.Setup(), *MakeDisk(), {.Release = next}).has_value());
    CHECK(said() == itsOwn(""));

    // Out of the host's reach.
    std::filesystem::remove(release.Host.Path() / "release.json");
    CHECK(said() == itsOwn(""));
}

TEST_CASE(
    "updater on Windows: a setup that waits for the player's start holds its files for Windows' program alone; one "
    "that ran and didn't install leaves them out, offered again")
{
    for (const bool ran : {false, true})
    {
        MCHostedRelease release(ran ? "setup-failed" : "setup-shared");
        const std::filesystem::path& game = release.Game.Path();
        PublishProgram(release, 2, 1);
        MCInAJob job;

        {
            MCSetupScope scope(release);
            InstallUntilDone();
            REQUIRE(Stage() == MCStage::Ready);
        }

        MCContentUpdater::MCSetup setup = release.Setup();

        if (ran)
        {
            setup.Platform = MCReleaseFile::WindowsPlatform;
            CHECK(MCSetupBackend::RunLeftOver(game, RunningBuild, FakeWindows(std::make_shared<MCSetupLog>()), true));
        }

        // The Mac app sharing the folder never runs that setup: held for it, the Mac would be offered nothing again.
        const std::unique_ptr<MCUpdateLock> lock = MCUpdateLock::Open(game, MCUpdateLock::GameLock);
        REQUIRE(lock != nullptr);
        CHECK(MCContentAtStart::SwapStaged({.GameFolder = game, .RunningBuild = RunningBuild, .Content = setup}, "",
                                           *lock)
                  ->Outcome == MCContentSwap::MCOutcome::Disarmed);
        CHECK_EQ(Read(game / "data" / "changed.fit"), std::string("changed v1"));
        CHECK(!release.Armed());
    }
}

TEST_CASE("updater on Windows: a program that went in without its files brings them by itself at its first check, "
          "fetching none of them again, for the next start: the game stopped before they were armed, or another copy's "
          "start put them aside while the setup ran")
{
    for (const bool stopped : {true, false})
    {
        MCHostedRelease release(stopped ? "files-stopped" : "files-late-setup");
        const std::filesystem::path& game = release.Game.Path();
        PublishProgram(release, stopped ? 1 : 2, 1);
        MCContentUpdater::MCSetup setup = release.Setup();
        setup.Platform = MCReleaseFile::WindowsPlatform;

        {
            MCSetupScope scope(release);
            InstallUntilDone();
            REQUIRE(Stage() == MCStage::Ready);

            if (!stopped)
            {
                MCUpdater::Quit();
                REQUIRE_EQ(scope.Log->Started.size(), size_t{1});
            }
        }

        const std::unique_ptr<MCUpdateLock> lock = MCUpdateLock::Open(game, MCUpdateLock::GameLock);
        REQUIRE(lock != nullptr);
        const auto start = [&]
        {
            return MCContentAtStart::SwapStaged({.GameFolder = game, .RunningBuild = release.Build, .Content = setup},
                                                "", *lock)
                ->Outcome;
        };

        if (stopped)
        {
            std::filesystem::remove(game / "Redux update" / "ready.json");
        }
        else
        {
            CHECK(start() == MCContentSwap::MCOutcome::Disarmed);
        }

        // The program is in, and all of its files are here: the host has none of them left to fetch.
        release.Build = NewerBuild;
        setup.RunningBuild = NewerBuild;
        CHECK(start() == MCContentSwap::MCOutcome::Nothing);
        REQUIRE(!release.Armed());

        for (const std::string_view hosted : {"base-1.zip", "update-2.zip", "patches"})
        {
            REQUIRE(std::filesystem::remove_all(release.Host.Path() / hosted) > 0);
        }

        {
            MCSetupScope scope(release);
            MCUpdater::CheckAtStart();
            REQUIRE(FramesUntil(
                [] { return Stage() == MCStage::Ready || Stage() == MCStage::Failed || Stage() == MCStage::Found; }));
            CHECK_EQ(MCUpdater::Status().Error, std::string());
            CHECK(Stage() == MCStage::Ready);
            CHECK(MCUpdater::Status().GoesIn == MCUpdater::MCGoesIn::NextStart);
        }

        CHECK(start() == MCContentSwap::MCOutcome::Swapped);
        release.CheckIsRelease2();
        CHECK(!MCInstalled::ReadDue(*MakeDisk(), game).has_value());
    }
}

TEST_CASE("updater on Windows: the setup is told the copy's folder in full, with no separator at its end")
{
    // A folder in full on this system ("C:\..." on Windows, "/..." on the Mac).
    const std::filesystem::path full = std::filesystem::temp_directory_path().lexically_normal();
    const std::filesystem::path redux = full / "games" / "redux";
    CHECK(MCSetupBackend::NamedFolder("games/redux") == std::filesystem::current_path() / "games" / "redux");
    CHECK(MCSetupBackend::NamedFolder(redux / "") == redux);
    CHECK(MCSetupBackend::NamedFolder(full / "games" / "." / "old" / ".." / "redux") == redux);
    CHECK(MCSetupBackend::NamedFolder(full.root_path()) == full.root_path());
}

TEST_CASE("updater on Windows: a copy the setup didn't install (a player's own, with no record or an install's) takes "
          "the program's files in place at any setup level; no setup is fetched or run, so none installs elsewhere")
{
    // With an install's record at a lower level (a folder copied from an install), and with none (copied by hand).
    for (const bool record : {true, false})
    {
        MCHostedRelease release(record ? "own-copy-record" : "own-copy-bare");
        PublishProgram(release, 2, 1);

        if (!record)
        {
            std::filesystem::remove(release.Game.Path() / MCFileSystem::FromUtf8(MCProgramSwap::SetupFile));
        }

        MCSetupScope scope(release);
        scope.Log->SetupOwns = false;
        MCUpdater::CheckAtStart();
        REQUIRE(FramesUntil([] { return Stage() == MCStage::Found; }));
        CHECK_EQ(MCUpdater::Status().Expected,
                 release.ContentBytes() +
                     std::filesystem::file_size(release.Host.Path() / "programs" / ProgramZipName));
        CHECK(std::ranges::all_of(scope.Log->OwnsAsked,
                                  [&](const std::filesystem::path& folder) { return folder == release.Game.Path(); }));
        CHECK(!scope.Log->OwnsAsked.empty());

        MCUpdater::Answer(MCAnswer::Install);
        REQUIRE(FramesUntil([] { return Stage() == MCStage::Ready || Stage() == MCStage::Failed; }));
        REQUIRE_EQ(MCUpdater::Status().Error, std::string());
        REQUIRE(Stage() == MCStage::Ready);
        CHECK(MCUpdater::Status().GoesIn == MCUpdater::MCGoesIn::NextStart);
        CHECK(release.Armed());
        CHECK(ProgramIs(release, NewProgram));
        CHECK(!std::filesystem::exists(Downloaded(release)));
        CHECK(!std::filesystem::exists(ArmedRecord(release)));
        MCUpdater::Quit();
        CHECK(scope.Log->Started.empty());
    }
}

TEST_CASE("update place: every path an update installs, stages, downloads and sets aside is held to Windows' limit; "
          "a folder no client syncs passes")
{
    MCHostedRelease release("place");
    const std::filesystem::path& game = release.Game.Path();
    const MCContentPlan::MCPlan plan = release.Plan();
    CHECK(MCUpdatePlace::FitPaths(game, plan, MCUpdatePlace::WindowsFileLimit, MCUpdatePlace::WindowsFolderLimit));

    // The patch's download is the longest: a limit just under it refuses the plan, naming it.
    const std::string patch = MCFileSystem::ToUtf8(std::filesystem::absolute(game) / "Redux update" / "download" /
                                                   "patches" / "terrain-1-2.hdiff");
    const auto under = MCUpdatePlace::FitPaths(game, plan, patch.size() - 1, patch.size());
    REQUIRE(!under.has_value());
    CHECK(under.error().find("terrain-1-2.hdiff's path is too long for Windows") != std::string::npos);
    CHECK(MCUpdatePlace::FitPaths(game, plan, patch.size(), patch.size()));
    CHECK(!MCSyncedBy(game).has_value());
}

TEST_CASE("content removal: the uninstaller's removal takes what updates placed, leaves what a copy taken over had in "
          "place, its backup and the player's own, and waits for running copies")
{
    MCHostedRelease release("removal");
    const std::filesystem::path& game = release.Game.Path();
    const std::unique_ptr<MCUpdateDisk> disk = MakeDisk();

    // The player's copy, taken over: one file as the release has it, one the player modded (replaced, and kept in the
    // backup), one they added.
    std::filesystem::remove_all(game);
    Write(game / "data" / "same.fit", "same in both");
    Write(game / "data" / "changed.fit", "the player's mod");
    Write(game / "data" / "mine.fit", "the player's own");
    REQUIRE(MCContentUpdater::Choose(*disk, game, WithoutHd).has_value());
    MCFolderSource source(release.Host.Path());
    REQUIRE(MCContentUpdater::Install(release.Setup(), *disk, source, GoOn).has_value());
    REQUIRE(MCContentSwap::Run(*disk, game).Outcome == MCContentSwap::MCOutcome::Swapped);
    REQUIRE(std::filesystem::exists(game / "data" / "missions" / "new.fit"));
    const auto record = MCInstalled::Read(game);
    REQUIRE(record.has_value());
    CHECK(!record->Files.at("DATA/SAME.FIT").Placed);
    CHECK(record->Files.at("DATA/MISSIONS/NEW.FIT").Placed);
    CHECK(record->Files.at("DATA/CHANGED.FIT").Placed);

    // A copy of the game running: removal waits for it, then gives up, removing nothing, and says a copy runs.
    {
        const std::unique_ptr<MCUpdateLock> running = MCUpdateLock::Open(game, MCUpdateLock::GameLock);
        REQUIRE(running != nullptr);
        REQUIRE(running->TryShared());
        const auto held = MCContentRemoval::Remove(*disk, game, std::chrono::milliseconds(200));
        REQUIRE(!held.has_value());
        CHECK(held.error().Reason.find("running") != std::string::npos);
        CHECK(held.error().CopyRunning);
        CHECK(std::filesystem::exists(game / "data" / "missions" / "new.fit"));
    }

    // One swapping or removing (the lock held exclusive) is never removed from under, even when asked.
    {
        const std::unique_ptr<MCUpdateLock> swapping = MCUpdateLock::Open(game, MCUpdateLock::GameLock);
        REQUIRE(swapping != nullptr);
        REQUIRE(swapping->TryExclusive());
        const auto held = MCContentRemoval::Remove(*disk, game, std::chrono::milliseconds(200),
                                                   MCContentRemoval::MCRunningCopies::RemoveAnyway);
        REQUIRE(!held.has_value());
        CHECK(held.error().Reason.find("update") != std::string::npos);
        CHECK(!held.error().CopyRunning);
        CHECK(std::filesystem::exists(game / "data" / "missions" / "new.fit"));
    }

    // Asked to remove anyway (under Wine, a copy left running out of sight in another prefix), it goes from under one
    // only running, with no wait. Windows keeps a folder whose file another copy holds open, so there it has let go.
    std::unique_ptr<MCUpdateLock> running = MCUpdateLock::Open(game, MCUpdateLock::GameLock);
    REQUIRE(running != nullptr);
    REQUIRE(running->TryShared());
#ifdef _WIN32
    running.reset();
#endif
    const auto before = std::chrono::steady_clock::now();
    const auto removed =
        MCContentRemoval::Remove(*disk, game, std::chrono::minutes(1), MCContentRemoval::MCRunningCopies::RemoveAnyway);
    CHECK(std::chrono::steady_clock::now() - before < std::chrono::seconds(30));
    running.reset();
    REQUIRE(removed.has_value());
    CHECK_EQ(removed->Removed, size_t{2});
    CHECK_EQ(removed->Kept, size_t{1});
    CHECK_EQ(Read(game / "data" / "same.fit"), std::string("same in both"));
    CHECK(!std::filesystem::exists(game / "data" / "changed.fit"));
    CHECK_EQ(Read(game / "Redux backup" / "data" / "changed.fit"), std::string("the player's mod"));
    CHECK_EQ(Read(game / "data" / "mine.fit"), std::string("the player's own"));
    CHECK(!std::filesystem::exists(game / "data" / "missions"));
    CHECK(!std::filesystem::exists(game / "Redux update"));

    // Nothing left to remove: a second run does nothing.
    const auto again = MCContentRemoval::Remove(*disk, game);
    REQUIRE(again.has_value());
    CHECK_EQ(again->Removed, size_t{0});

    // Downloaded into an empty folder, every file goes, with the folders, and a file the player changed stays.
    std::filesystem::remove_all(game);
    REQUIRE(MCContentUpdater::Choose(*disk, game, WithHd).has_value());
    REQUIRE(MCContentUpdater::Install(release.Setup(), *disk, source, GoOn).has_value());
    REQUIRE(MCContentSwap::Run(*disk, game).Outcome == MCContentSwap::MCOutcome::Swapped);
    Write(game / "data" / "same.fit", "changed by the player");
    const auto downloaded = MCContentRemoval::Remove(*disk, game);
    REQUIRE(downloaded.has_value());
    CHECK_EQ(downloaded->Removed, size_t{3});
    CHECK_EQ(downloaded->Kept, size_t{1});
    CHECK(!std::filesystem::exists(game / "HD"));
    CHECK(!std::filesystem::exists(game / "data" / "missions"));
    CHECK_EQ(Read(game / "data" / "same.fit"), std::string("changed by the player"));
}

TEST_CASE("updater: the HD pack's state is told from the record the start read, which isn't read again")
{
    MCHostedRelease release("updater-record");
    constexpr uint64_t HdBytes = 12345;
    MCInstalled::MCRecord record = release.Installed;
    record.SetBytes[std::string(MCContentList::HdSet)] = HdBytes;
    MCUpdater::SetContent(
        release.Setup(), [host = release.Host.Path()] { return std::make_unique<MCFolderSource>(host); }, record);
    CHECK(MCUpdater::HdPack().Installed);
    CHECK_EQ(MCUpdater::HdPack().Bytes, HdBytes);
    MCUpdater::ClearContent();
}

TEST_CASE("updater: HD OPTIONS' choice takes HD out at the next start, and a later start gets it back as chosen")
{
    MCHostedRelease release("updater-hd");
    const std::filesystem::path& game = release.Game.Path();
    UpdateToRelease2(release);

    {
        MCUpdaterScope scope(release, false);
        CHECK(MCUpdater::HdPack().Managed);
        CHECK(MCUpdater::HdPack().Installed);
        CHECK(MCUpdater::HdPack().Chosen);
        CHECK_EQ(MCUpdater::HdPack().Bytes, uint64_t{TerrainArchive().size()});
        MCUpdater::CheckAtStart();
        CHECK(MCUpdater::HdPack().Hold == MCUpdater::MCHdHold::Looking);
        REQUIRE(FramesUntilIdle());
        CHECK(Stage() == MCStage::None);
        CHECK(MCUpdater::HdPack().Hold == MCUpdater::MCHdHold::None);
        CHECK(MCUpdater::HdPack().Stage == MCStage::None);

        MCUpdater::ChooseHd(false);
        CHECK(!MCUpdater::HdPack().Chosen);
        REQUIRE(FramesUntil([] { return MCUpdater::HdPack().Stage != MCStage::Downloading; }));
        CHECK(MCUpdater::HdPack().Stage == MCStage::Ready);
        CHECK(MCUpdater::HdPack().Hold == MCUpdater::MCHdHold::NextStart);
        CHECK(release.Armed());
        CHECK(StagingFree(game));

        // The UPDATE button stays as it was: this is no update.
        CHECK(Stage() == MCStage::None);
        CHECK(!MCUpdater::Waiting());

        // Chosen again this run: kept, for a later start.
        MCUpdater::ChooseHd(true);
        CHECK(MCUpdater::HdPack().Chosen);
        CHECK(!MCUpdater::Working());
        CHECK(MCContentUpdater::Chosen(*MakeDisk(), game) == WithHd);
    }

    // The next start: the swap takes HD out; the start's check finds no update, and HD comes back as chosen.
    REQUIRE(MCContentSwap::Run(*MakeDisk(), game).Outcome == MCContentSwap::MCOutcome::Swapped);
    CHECK(!std::filesystem::exists(game / "HD"));

    {
        MCUpdaterScope scope(release, false);
        CHECK(!MCUpdater::HdPack().Installed);
        CHECK(MCUpdater::HdPack().Chosen);
        MCUpdater::CheckAtStart();
        REQUIRE(FramesUntil([] { return MCUpdater::HdPack().Stage == MCStage::Ready; }));
        CHECK(MCUpdater::HdPack().Expected > 0);
        CHECK_EQ(MCUpdater::HdPack().Received, MCUpdater::HdPack().Expected);
    }

    REQUIRE(MCContentSwap::Run(*MakeDisk(), game).Outcome == MCContentSwap::MCOutcome::Swapped);
    CHECK(Read(game / "HD" / "terrain.hda") == TerrainArchive());
    CHECK(InstalledSets(release) == WithHd);
}

TEST_CASE("updater: HD gotten while another copy runs: RESTART leaves it for a later start, and HD OPTIONS says why")
{
    MCHostedRelease release("updater-hd-held");
    const std::filesystem::path& game = release.Game.Path();
    UpdateToRelease2(release);
    ChangeSets(release, WithoutHd);

    {
        MCUpdaterScope scope(release, false);
        MCUpdater::ChooseHd(true);
        REQUIRE(FramesUntil([] { return MCUpdater::HdPack().Stage == MCStage::Ready; }));
        CHECK(release.Armed());
    }

    // RESTART, another copy still running (one left out of sight in another Wine prefix, say): the start can't put HD
    // in, and leaves it for a later one.
    const std::unique_ptr<MCUpdateLock> other = MCUpdateLock::Open(game, MCUpdateLock::GameLock);
    REQUIRE(other != nullptr);
    REQUIRE(other->TryShared());
    const std::unique_ptr<MCUpdateLock> started = MCUpdateLock::Open(game, MCUpdateLock::GameLock);
    REQUIRE(started != nullptr);
    const MCContentSwap::MCResult held =
        MCContentSwap::RunAtStart(*MakeDisk(), game, *started, RunningBuild, std::chrono::steady_clock::now());
    CHECK(held.Outcome == MCContentSwap::MCOutcome::PutBack);
    CHECK(held.CopyRunning);

    // The started copy's updater shows the change waiting, ready, and why; it downloads nothing again (which failed:
    // "an update waits for the game's next start").
    MCUpdater::NoteCopyRunningAtStart();

    {
        MCUpdaterScope scope(release, false);
        MCUpdater::CheckAtStart();
        REQUIRE(FramesUntilIdle());
        CHECK(MCUpdater::HdPack().Stage == MCStage::Ready);
        CHECK(MCUpdater::HdPack().Hold == MCUpdater::MCHdHold::NextStart);
        CHECK(MCUpdater::HdPack().CopyRunning);
        CHECK(MCUpdater::HdPack().Error.empty());
        CHECK(release.Armed());
    }

    // That copy closed, the next start puts HD in, and nothing is said of a copy running.
    started->Release();
    other->Release();
    CHECK(MCContentSwap::RunAtStart(*MakeDisk(), game, *started, RunningBuild).Outcome ==
          MCContentSwap::MCOutcome::Swapped);
    CHECK(Read(game / "HD" / "terrain.hda") == TerrainArchive());

    {
        MCUpdaterScope scope(release, false);
        CHECK(MCUpdater::HdPack().Installed);
        CHECK(!MCUpdater::HdPack().CopyRunning);
        MCUpdater::CheckAtStart();
        REQUIRE(FramesUntilIdle());
        CHECK(MCUpdater::HdPack().Stage == MCStage::None);
    }
}

TEST_CASE("updater: HD's choice changed while it downloads stops the download for the new choice; back to what's "
          "installed, what it staged and downloaded goes")
{
    MCHostedRelease release("updater-hd-stop");
    const std::filesystem::path& game = release.Game.Path();
    UpdateToRelease2(release);
    ChangeSets(release, WithoutHd);
    const auto gate = std::make_shared<MCGate>();
    MCUpdaterScope scope(release, false,
                         [host = release.Host.Path(), gate] { return std::make_unique<MCHeldSource>(host, gate); });
    CHECK(!MCUpdater::HdPack().Installed);
    CHECK(!MCUpdater::HdPack().Chosen);

    MCUpdater::ChooseHd(true);
    REQUIRE(FramesUntil([&] { return gate->Reached.load(); }));
    CHECK(MCUpdater::HdPack().Stage == MCStage::Downloading);
    CHECK(MCUpdater::HdPack().Hold == MCUpdater::MCHdHold::None);

    // What it has staged and downloaded so far.
    const std::filesystem::path staged = game / "Redux update" / "staged";
    const std::filesystem::path download = game / "Redux update" / "download";
    Write(staged / "HD" / "terrain.hda", "half the terrain");
    Write(download / "hd-2.zip", "half the zip");

    MCUpdater::ChooseHd(false);
    CHECK(MCUpdater::HdPack().Stopping);
    REQUIRE(FramesUntilIdle());
    CHECK(MCUpdater::HdPack().Stage == MCStage::None);
    CHECK(!MCUpdater::HdPack().Stopping);
    CHECK(!MCUpdater::HdPack().Chosen);
    CHECK(!release.Armed());
    CHECK(StagingFree(game));
    CHECK(MCContentUpdater::Chosen(*MakeDisk(), game) == WithoutHd);
    CHECK(!std::filesystem::exists(staged));
    CHECK(!std::filesystem::exists(download));
}

TEST_CASE("updater: STOP while the HD art's size changes keeps the pack at the size it has, nothing planned and what "
          "it downloaded gone; STOP during HD's first download plans no HD; the page says it stops until it has")
{
    // Held at its first download with something staged and downloaded, STOP pressed: it says it stops until the work
    // has (never STARTING THE DOWNLOAD again), and nothing is armed or left behind.
    const auto stop = [](const MCHostedRelease& release, const MCGate& gate)
    {
        const std::filesystem::path& game = release.Game.Path();
        REQUIRE(FramesUntil([&] { return gate.Reached.load(); }));
        CHECK(MCUpdater::HdPack().Stage == MCStage::Downloading);
        const std::filesystem::path staged = game / "Redux update" / "staged";
        const std::filesystem::path download = game / "Redux update" / "download";
        Write(staged / "HD" / "terrain.hda", "half the terrain");
        Write(download / "hd2x-2.zip", "half the zip");

        MCUpdater::StopHd();
        CHECK(MCUpdater::HdPack().Stopping);
        REQUIRE(FramesUntil(
            []
            {
                const MCUpdater::MCHdPack& pack = MCUpdater::HdPack();
                return pack.Stage != MCStage::Downloading || !pack.Stopping;
            }));
        CHECK(MCUpdater::HdPack().Stage == MCStage::None);
        REQUIRE(FramesUntilIdle());
        CHECK(MCUpdater::HdPack().Stage == MCStage::None);
        CHECK(!MCUpdater::HdPack().Stopping);
        CHECK(!release.Armed());
        CHECK(StagingFree(game));
        CHECK(!std::filesystem::exists(staged));
        CHECK(!std::filesystem::exists(download));
    };

    {
        MCHostedRelease release("updater-hd-size-stop");
        AddTwoX(release);
        release.Machine = BigMachine;
        UpdateToRelease2(release);
        const std::filesystem::path& game = release.Game.Path();
        const auto gate = std::make_shared<MCGate>();
        MCUpdaterScope scope(release, false,
                             [host = release.Host.Path(), gate] { return std::make_unique<MCHeldSource>(host, gate); });
        REQUIRE(MCUpdater::HdPack().Installed);
        REQUIRE(!MCUpdater::HdPack().TwoX);

        MCUpdater::ChooseHdArt(true);
        stop(release, *gate);
        CHECK(MCUpdater::HdPack().Installed);
        CHECK(MCUpdater::HdPack().Chosen);
        CHECK(!MCUpdater::HdPack().TwoXChosen);
        CHECK(MCContentUpdater::Chosen(*MakeDisk(), game) == WithHd);
        CHECK(InstalledSets(release) == WithHd);
        CHECK(Read(game / "HD" / "terrain.hda") == TerrainArchive());
    }

    MCHostedRelease release("updater-hd-get-stop");
    UpdateToRelease2(release);
    ChangeSets(release, WithoutHd);
    const auto gate = std::make_shared<MCGate>();
    MCUpdaterScope scope(release, false,
                         [host = release.Host.Path(), gate] { return std::make_unique<MCHeldSource>(host, gate); });
    MCUpdater::ChooseHd(true);
    stop(release, *gate);
    CHECK(!MCUpdater::HdPack().Chosen);
    CHECK(MCContentUpdater::Chosen(*MakeDisk(), release.Game.Path()) == WithoutHd);
    CHECK(InstalledSets(release) == WithoutHd);
}

namespace
{
    /// <summary>Runs the updater's frames a while, as the game does, with no end looked for.</summary>
    void SomeFrames()
    {
        constexpr int32_t Frames = 20;

        for (int32_t frame = 0; frame < Frames; frame++)
        {
            MCUpdater::Frame();
            std::this_thread::sleep_for(LookAgain);
        }
    }

    /// <summary>
    /// A match's mission begins while <paramref name="gate"/>'s download waits: it stops, and stays stopped however long
    /// the mission plays, then goes on once it's over (the gate open by then).
    /// </summary>
    void PauseAndResume(MCGate& gate)
    {
        MCUpdater::PauseWork(true);
        REQUIRE(FramesUntilIdle());
        gate.Reached = false;
        gate.Open = true;
        SomeFrames();
        CHECK(!MCUpdater::Working());
        CHECK(!gate.Reached);
        MCUpdater::PauseWork(false);
        CHECK(MCUpdater::Working());
    }
}

TEST_CASE("updater: the program's backend failing while the content stages stops the staging before the staging lock "
          "goes")
{
    MCHostedRelease release("fails-while-staging");
    release.Publish(1, 2, NewerBuild);
    const auto gate = std::make_shared<MCGate>();
    MCUpdaterScope scope(release, true,
                         [host = release.Host.Path(), gate] { return std::make_unique<MCHeldSource>(host, gate); });
    CheckUntilFound(scope, NewerBuild);
    MCUpdater::Answer(MCAnswer::Install);
    REQUIRE(FramesUntil([&] { return gate->Reached.load(); }));
    CHECK(!StagingFree(release.Game.Path()));

    MCUpdater::Failed("Sparkle's session ended");
    CHECK(Stage() == MCStage::Failed);
    CHECK(!MCUpdater::Working());
    CHECK(StagingFree(release.Game.Path()));

    // Nothing stages on after it, nor goes in.
    gate->Open = true;
    SomeFrames();
    CHECK(Stage() == MCStage::Failed);
    CHECK(!release.Armed());
    CHECK(scope.Program->Answers.empty());
}

namespace
{
    /// <summary>The release's files hosted in a folder, every download failing as a lost connection does.</summary>
    class MCCutSource final : public MCContentStage::MCSource
    {
    public:
        explicit MCCutSource(std::filesystem::path folder) : _Inner(std::move(folder)) {}

        std::expected<void, std::string> Fetch(std::string_view, const std::filesystem::path&, uint64_t,
                                               const std::function<bool(std::span<const char>)>&) override
        {
            return std::unexpected("the connection was lost");
        }

        std::expected<std::string, std::string> Read(std::string_view name, size_t most) override
        {
            return _Inner.Read(name, most);
        }

    private:
        MCFolderSource _Inner;
    };
}

TEST_CASE("updater: after a failed download INSTALL tries again: a fresh check, then the update it finds installs")
{
    MCHostedRelease release("install-again");

    // The first staging's downloads are cut off; every other transfer works.
    const auto made = std::make_shared<int32_t>(0);
    constexpr int32_t cutTransfer = 2;
    MCUpdaterScope scope(release, false,
                         [host = release.Host.Path(), made]() -> std::unique_ptr<MCContentStage::MCSource>
                         {
                             if (++*made == cutTransfer)
                             {
                                 return std::make_unique<MCCutSource>(host);
                             }

                             return std::make_unique<MCFolderSource>(host);
                         });
    CheckUntilFound(scope, std::nullopt);
    MCUpdater::Answer(MCAnswer::Install);
    REQUIRE(FramesUntil([] { return Stage() != MCStage::Downloading; }));
    REQUIRE(Stage() == MCStage::Failed);
    CHECK(MCUpdater::Status().Retry);
    CHECK(StagingFree(release.Game.Path()));

    // INSTALL: it shows downloading while the check runs, and goes on to READY with no second INSTALL.
    MCUpdater::Answer(MCAnswer::Install);
    CHECK(Stage() == MCStage::Downloading);
    CHECK_EQ(MCUpdater::Status().Version, std::string("0.2.2 (500)"));
    REQUIRE(FramesUntil([] { return Stage() != MCStage::Downloading; }));
    CHECK(Stage() == MCStage::Ready);
    CHECK(release.Armed());
    CHECK_EQ(*made, cutTransfer + 2);
}

TEST_CASE("updater: quitting cancels a download stalled on the network and waits for its end; nothing is left running")
{
    MCHostedRelease release("stalled-quit");
    const auto stall = std::make_shared<MCStall>();
    MCUpdaterScope scope(release, false, [host = release.Host.Path(), stall]
                         { return std::make_unique<MCStalledSource>(host, stall); });
    CheckUntilFound(scope, std::nullopt);
    MCUpdater::Answer(MCAnswer::Install);

    {
        std::unique_lock lock(stall->Mutex);
        REQUIRE(stall->Changed.wait_for(lock, WorkWait, [&] { return stall->Reached; }));
    }

    // A cancel ends it at once, well before the stall's own wait.
    constexpr std::chrono::seconds prompt{5};
    const auto began = std::chrono::steady_clock::now();
    MCUpdater::Quit();
    CHECK(std::chrono::steady_clock::now() - began < prompt);
    CHECK(stall->Cancelled);
    CHECK(!MCUpdater::Working());
    CHECK(StagingFree(release.Game.Path()));
    CHECK(!release.Armed());
}

TEST_CASE("update work: a piece of work's transfer is cancelled when it's asked to stop; with none it fails, saying so")
{
    MCHostedRelease release("work-source");
    const auto stall = std::make_shared<MCStall>();
    MCUpdateWork::MCWork<void> work(
        "a test's download",
        [host = release.Host.Path(), stall](MCUpdateWork::MCContext& context)
        {
            return MCUpdateWork::WithSource<void>(
                [&] { return std::make_unique<MCStalledSource>(host, stall); }, context.Stop,
                [](MCContentStage::MCSource& source)
                { return source.Fetch("update-2.zip", {}, 1, [](std::span<const char>) { return true; }); });
        });

    {
        std::unique_lock lock(stall->Mutex);
        REQUIRE(stall->Changed.wait_for(lock, WorkWait, [&] { return stall->Reached; }));
    }

    CHECK(!work.Finished());
    work.Stop();
    const std::expected<void, std::string> stopped = work.Join();
    REQUIRE(!stopped.has_value());
    CHECK_EQ(stopped.error(), std::string("stopped"));
    CHECK(stall->Cancelled);

    // Stopped before its transfer is made, the transfer is cancelled as it's made.
    const auto early = std::make_shared<MCStall>();
    std::stop_source stop;
    stop.request_stop();
    const MCUpdateWork::MCWorkSource cancelled(
        [&] { return std::make_unique<MCStalledSource>(release.Host.Path(), early); }, stop.get_token());
    CHECK(early->Cancelled);

    // No transfer: the work fails, saying why.
    const auto none = MCUpdateWork::WithSource<void>(
        [] { return std::unique_ptr<MCContentStage::MCSource>(); }, std::stop_token(),
        [](MCContentStage::MCSource&) -> std::expected<void, std::string> { return {}; });
    REQUIRE(!none.has_value());
    CHECK_EQ(none.error(), std::string(MCUpdateWork::NoSourceError));

    // Progress reported, until the stop.
    MCUpdateWork::MCProgress progress;
    std::stop_source reporting;
    const auto report = MCUpdateWork::Reporter(progress, reporting.get_token());
    CHECK(report({.Received = 3, .Expected = 10, .Checking = true}));
    CHECK((progress.Get() == std::pair<uint64_t, uint64_t>{3, 10}));
    CHECK(progress.Report().Checking);
    reporting.request_stop();
    CHECK(!report({.Received = 4, .Expected = 10}));
}

TEST_CASE("updater: an update's download stops while a match's mission plays, and goes on after it")
{
    MCHostedRelease release("updater-paused");
    const auto gate = std::make_shared<MCGate>();
    MCUpdaterScope scope(release, false,
                         [host = release.Host.Path(), gate] { return std::make_unique<MCHeldSource>(host, gate); });
    CheckUntilFound(scope, std::nullopt);
    MCUpdater::Answer(MCAnswer::Install);
    REQUIRE(FramesUntil([&] { return gate->Reached.load(); }));

    PauseAndResume(*gate);
    CHECK(Stage() == MCStage::Downloading);
    REQUIRE(FramesUntil([] { return Stage() != MCStage::Downloading; }));
    CHECK(Stage() == MCStage::Ready);
    CHECK(release.Armed());
    CHECK(StagingFree(release.Game.Path()));
}

TEST_CASE("updater: the HD pack's download stops while a match's mission plays, and goes on after it")
{
    MCHostedRelease release("updater-hd-paused");
    UpdateToRelease2(release);
    ChangeSets(release, WithoutHd);
    const auto gate = std::make_shared<MCGate>();
    MCUpdaterScope scope(release, false,
                         [host = release.Host.Path(), gate] { return std::make_unique<MCHeldSource>(host, gate); });
    MCUpdater::ChooseHd(true);
    REQUIRE(FramesUntil([&] { return gate->Reached.load(); }));

    PauseAndResume(*gate);
    CHECK(MCUpdater::HdPack().Stage == MCStage::Downloading);
    REQUIRE(FramesUntilIdle());
    CHECK(MCUpdater::HdPack().Stage == MCStage::Ready);
    CHECK(release.Armed());
}

/// <summary>
/// Port-only (SPEC-menus.md's UPDATE, STOP and RESUME): STOP holds an update's content download where it is, however
/// long, and a match's mission ending meanwhile doesn't let it go; RESUME goes on from there to READY.
/// </summary>
TEST_CASE("updater: STOP holds an update's download where it is until RESUME, then it goes on")
{
    MCHostedRelease release("updater-stopped");
    const auto gate = std::make_shared<MCGate>();
    MCUpdaterScope scope(release, false,
                         [host = release.Host.Path(), gate] { return std::make_unique<MCHeldSource>(host, gate); });
    CheckUntilFound(scope, std::nullopt);
    CHECK(!MCUpdater::CanStopDownload());
    MCUpdater::Answer(MCAnswer::Install);
    REQUIRE(FramesUntil([&] { return gate->Reached.load(); }));
    REQUIRE(MCUpdater::CanStopDownload());

    MCUpdater::StopDownload();
    CHECK(MCUpdater::DownloadStopped());
    CHECK(!MCUpdater::CanStopDownload());
    // Port-only (Redux HD): the line a lobby's room and the main menu show says it stopped, as UPDATE does.
    CHECK_EQ(UpdateLineText(), std::format("DOWNLOAD OF VERSION {} ({}) STOPPED", ReleaseVersion, RunningBuild));
    REQUIRE(FramesUntilIdle());
    gate->Reached = false;
    gate->Open = true;
    SomeFrames();
    MCUpdater::PauseWork(false);
    SomeFrames();
    CHECK(!MCUpdater::Working());
    CHECK(!gate->Reached);
    CHECK(Stage() == MCStage::Downloading);
    CHECK(MCUpdater::DownloadStopped());

    MCUpdater::ResumeDownload();
    CHECK(!MCUpdater::DownloadStopped());
    CHECK(MCUpdater::Working());
    CHECK_EQ(UpdateLineText(), std::format("DOWNLOADING VERSION {} ({})", ReleaseVersion, RunningBuild));
    REQUIRE(FramesUntil([] { return Stage() != MCStage::Downloading; }));
    CHECK(Stage() == MCStage::Ready);
    CHECK(release.Armed());
    CHECK(StagingFree(release.Game.Path()));
}

TEST_CASE("updater: with an update shown, HD's choice plans the update again with it; Sparkle lets its update go and "
          "finds it again")
{
    {
        MCHostedRelease release("updater-hd-update");
        MCUpdaterScope scope(release, false);
        CheckUntilFound(scope, std::nullopt);
        const uint64_t withHd = MCUpdater::Status().Expected;
        CHECK(!MCUpdater::HdPack().WithUpdate);

        MCUpdater::ChooseHd(false);
        REQUIRE(FramesUntil([] { return Stage() == MCStage::Found; }));
        CHECK(MCUpdater::Status().Expected < withHd);
        CHECK(MCUpdater::HdPack().WithUpdate);
        CHECK(MCUpdater::HdPack().Hold == MCUpdater::MCHdHold::None);

        MCUpdater::Answer(MCAnswer::Install);
        REQUIRE(FramesUntil([] { return Stage() != MCStage::Downloading; }));
        REQUIRE(Stage() == MCStage::Ready);
        CHECK(MCUpdater::HdPack().Hold == MCUpdater::MCHdHold::UpdateReady);
        REQUIRE(MCContentSwap::Run(*MakeDisk(), release.Game.Path()).Outcome == MCContentSwap::MCOutcome::Swapped);
        CHECK(!std::filesystem::exists(release.Game.Path() / "HD"));
        CHECK(InstalledSets(release) == WithoutHd);
    }

    {
        MCHostedRelease release("updater-hd-program");
        release.Publish(1, 2, NewerBuild);
        MCUpdaterScope scope(release, true);
        CheckUntilFound(scope, NewerBuild);

        // Sparkle is told to let its update go; the program is looked for again only once its session has ended, so
        // that end isn't taken for the new look's.
        MCUpdater::ChooseHd(false);
        REQUIRE(!scope.Program->Answers.empty());
        CHECK(scope.Program->Answers.back() == MCAnswer::Later);
        REQUIRE(FramesUntilIdle());
        CHECK_EQ(scope.Program->Checks.size(), size_t{1});
        MCUpdater::Closed();
        REQUIRE_EQ(scope.Program->Checks.size(), size_t{2});
        CHECK(scope.Program->Checks.back() == NewerBuild);
        MCUpdater::Found(std::format("{}.0 ({})", ReleaseVersion, NewerBuild), "Sparkle's own notes.");
        CHECK(Stage() == MCStage::Found);
        CHECK(MCUpdater::HdPack().WithUpdate);
    }
}

TEST_CASE("content updater: REPAIR gives up an update stopped partway and installs the release over the files as "
          "they are, keeping the player's file it set aside")
{
    MCHostedRelease release("repair");
    const std::filesystem::path& game = release.Game.Path();
    const std::unique_ptr<MCUpdateDisk> disk = MakeDisk();
    MCFolderSource source(release.Host.Path());

    // The player's own mission where release 2 adds one; release 2 staged and armed.
    Write(game / "data" / "missions" / "new.fit", "the player's own mission");
    const auto offer = MCContentUpdater::Check(release.Setup(), *disk, source);
    REQUIRE(offer.has_value());
    REQUIRE(offer->has_value());
    REQUIRE(MCContentUpdater::Stage(release.Setup(), *disk, source, **offer, GoOn).has_value());
    REQUIRE(MCContentUpdater::Arm(release.Setup(), *disk, **offer).has_value());

    // Stopped partway: the old files and the player's mission set aside, the changed file moved in, the big file's
    // staged copy lost.
    const std::filesystem::path update = game / "Redux update";
    std::filesystem::rename(update / "ready.json", update / "journal.json");

    for (const std::string_view path :
         {"data/changed.fit", "HD/terrain.hda", "data/removed.fit", "data/missions/new.fit"})
    {
        const std::filesystem::path aside = update / "replaced" / path;
        std::filesystem::create_directories(aside.parent_path());
        std::filesystem::rename(game / path, aside);
    }

    std::filesystem::rename(update / "staged" / "data" / "changed.fit", game / "data" / "changed.fit");
    std::filesystem::remove(update / "staged" / "HD" / "terrain.hda");

    // Offline, or the release's list neither kept nor hosted, nothing is given up: TRY AGAIN can still finish the
    // update.
    const auto unchanged = [&]()
    {
        CHECK(std::filesystem::exists(update / "journal.json"));
        CHECK(MCContentSwap::Repairing(*disk, game) == false);
        CHECK_EQ(Read(update / "replaced" / "data" / "missions" / "new.fit"), std::string("the player's own mission"));
        CHECK_EQ(Read(update / "replaced" / "data" / "removed.fit"), std::string("removed in v2"));
    };

    MCFolderSource offline(release.Host.Path() / "nowhere");
    REQUIRE(!MCContentUpdater::Repair(release.Setup(), *disk, offline, GoOn).has_value());
    unchanged();
    const std::filesystem::path lists = release.Host.Path() / "lists";
    const std::filesystem::path listsAway = release.Host.Path() / "lists-away";
    std::filesystem::rename(lists, listsAway);
    std::filesystem::remove_all(game / MCFileSystem::FromUtf8(MCContentUpdater::KeptListsFolder));
    REQUIRE(!MCContentUpdater::Repair(release.Setup(), *disk, source, GoOn).has_value());
    unchanged();
    std::filesystem::rename(listsAway, lists);

    REQUIRE(MCContentUpdater::Repair(release.Setup(), *disk, source, GoOn).has_value());
    CHECK(MCContentSwap::Repairing(*disk, game) == true);
    REQUIRE(MCContentSwap::Run(*disk, game).Outcome == MCContentSwap::MCOutcome::Swapped);
    CHECK(MCContentSwap::Repairing(*disk, game) == false);
    release.CheckIsRelease2();

    // The player's mission kept; the update's own files, and the release's already in place, recorded as placed.
    CHECK_EQ(Read(game / "Redux backup" / "data" / "missions" / "new.fit"), std::string("the player's own mission"));
    CHECK(!std::filesystem::exists(game / "Redux backup" / "data" / "changed.fit"));
    CHECK(!std::filesystem::exists(game / "Redux backup" / "HD"));
    const auto record = MCInstalled::Read(game);
    REQUIRE(record.has_value());

    for (const auto& [folded, file] : record->Files)
    {
        CHECK(file.Placed);
    }
}

TEST_CASE_ISOLATED("first start: the window shows the work's progress and ends with it; closing it stops the work")
{
    if (!SDL_Init(SDL_INIT_VIDEO | SDL_INIT_EVENTS))
    {
        MCTest::ReportSkip(std::format("no video: {}", SDL_GetError()));
        return;
    }

    // Halfway through 6 GB, saved as a shot with --shots.
    MCFirstStart::MCWindowOptions options{.Hidden = true};

    if (const std::optional<std::string_view> shots = MCTest::Option("shots"))
    {
        options.Shot = MCFileSystem::FromUtf8(*shots) / "first start window.bmp";
    }

    constexpr uint64_t Whole = 6'000'000'000;
    constexpr std::chrono::milliseconds Shown{200};
    const auto done = MCFirstStart::Run(
        "GETTING THE GAME READY",
        [&](MCFirstStart::MCProgress& progress, std::stop_token) -> std::expected<void, MCFirstStart::MCFailure>
        {
            progress.Set(Whole / 2, Whole);
            std::this_thread::sleep_for(Shown);
            return {};
        },
        options);

    if (!done && done.error().Reason.find("can't open") != std::string::npos)
    {
        MCTest::ReportSkip(done.error().Reason);
        SDL_Quit();
        return;
    }

    REQUIRE(done.has_value());
    CHECK(*done);

    // A failure comes back as it is.
    const auto failed =
        MCFirstStart::Run("GETTING THE GAME READY",
                          [](MCFirstStart::MCProgress&, std::stop_token) -> std::expected<void, MCFirstStart::MCFailure>
                          {
                              return std::unexpected(MCFirstStart::MCFailure{
                                  .Kind = MCUpdateWork::MCFailureKind::Unreachable, .Reason = "no connection"});
                          },
                          {.Hidden = true});
    REQUIRE(!failed.has_value());
    CHECK(failed.error().Kind == MCUpdateWork::MCFailureKind::Unreachable);
    CHECK_EQ(failed.error().Reason, std::string("no connection"));

    // Closed (the system's quit): the work is asked to stop, and the player wasn't failed.
    SDL_Event quit{};
    quit.type = SDL_EVENT_QUIT;
    REQUIRE(SDL_PushEvent(&quit));
    bool stopped = false;
    const auto closed = MCFirstStart::Run(
        "GETTING THE GAME READY",
        [&](MCFirstStart::MCProgress&, std::stop_token stop) -> std::expected<void, MCFirstStart::MCFailure>
        {
            while (!stop.stop_requested())
            {
                std::this_thread::sleep_for(LookAgain);
            }

            stopped = true;
            return std::unexpected(MCFirstStart::MCFailure{.Reason = "stopped"});
        },
        {.Hidden = true});
    REQUIRE(closed.has_value());
    CHECK(!*closed);
    CHECK(stopped);
    SDL_Quit();
}

namespace
{
    using namespace std::chrono_literals;
    using MCUpdateWork::MCFailure;
    using MCUpdateWork::MCFailureKind;

    /// <summary>A port on this machine that nothing listens on: a connection to it is refused.</summary>
    uint16_t ClosedPort()
    {
        MCSocketTransport net;
        REQUIRE(net.Startup());
        const MCSocket::Handle listener = net.ListenTcp(0);
        REQUIRE(listener != MCSocket::InvalidHandle);
        const uint16_t port = net.LocalPort(listener);
        net.Close(listener);
        return port;
    }

    /// <summary>The release's host over http at a port nothing listens on, tried again only briefly.</summary>
    std::unique_ptr<MCContentStage::MCSource> UnreachableSource()
    {
        const MCHttpSource::MCRetries quick{.First = 10ms, .Longest = 10ms, .RideOut = 20ms};
        auto source =
            MCHttpSource::Make(std::format("http://127.0.0.1:{}/content", ClosedPort()), MCMakeHttpGet, quick);
        REQUIRE(source.has_value());
        return std::move(*source);
    }

    /// <summary>The release's copy emptied for its first start: the installer's answer (HD) and nothing else.</summary>
    void PrepareFirstStart(const MCHostedRelease& release)
    {
        const std::filesystem::path& game = release.Game.Path();
        std::filesystem::remove_all(game);
        std::filesystem::create_directories(game);
        REQUIRE(MCContentUpdater::Choose(*MakeDisk(), game, WithHd).has_value());
        REQUIRE(MCContentUpdater::AwaitsInstall(*MakeDisk(), game));
    }

    /// <summary>A source that passes everything to one the test keeps, so what it was asked stays to look at.</summary>
    class MCBorrowedSource final : public MCContentStage::MCSource
    {
    public:
        explicit MCBorrowedSource(MCContentStage::MCSource& inner) : _Inner(inner) {}

        std::expected<void, std::string> Fetch(std::string_view name, const std::filesystem::path& to, uint64_t size,
                                               const std::function<bool(std::span<const char>)>& received) override
        {
            return _Inner.Fetch(name, to, size, received);
        }

        std::expected<std::string, std::string> Read(std::string_view name, size_t most) override
        {
            return _Inner.Read(name, most);
        }

    private:
        MCContentStage::MCSource& _Inner;
    };

    /// <summary>
    /// What the first start's window says when it can't reach the host and can't say a cause on this computer (no
    /// answer, a refusal from beyond it): the network's.
    /// </summary>
    constexpr std::string_view NetworkText = "THIS NETWORK ISN'T LETTING THE GAME THROUGH. TRY ANOTHER, OR TRY AGAIN.";

    /// <summary>The first start's windows for the tests: hidden, saved with --shots as <paramref name="shot"/>.</summary>
    MCFirstStart::MCWindowOptions TestWindow(std::optional<size_t> answer, std::string_view shot = {})
    {
        MCFirstStart::MCWindowOptions options{.Hidden = true, .Answer = answer};

        if (const std::optional<std::string_view> shots = MCTest::Option("shots"); shots && !shot.empty())
        {
            options.Shot = MCFileSystem::FromUtf8(*shots) / std::format("{}.bmp", shot);
        }

        return options;
    }

    /// <summary>Whether a hidden window can open here (logged when it can't, and the test skipped).</summary>
    bool WindowsOpen()
    {
        if (!SDL_Init(SDL_INIT_VIDEO | SDL_INIT_EVENTS))
        {
            MCTest::ReportSkip(std::format("no video: {}", SDL_GetError()));
            return false;
        }

        return true;
    }

    /// <summary>Presses <paramref name="key"/> for the next window to find.</summary>
    void PushKey(SDL_Keycode key)
    {
        SDL_Event event{};
        event.type = SDL_EVENT_KEY_DOWN;
        event.key.key = key;
        event.key.down = true;
        REQUIRE(SDL_PushEvent(&event));
    }

    /// <summary>Clicks at (<paramref name="x"/>, <paramref name="y"/>), in the window's points, for the next window.</summary>
    void PushClick(float x, float y)
    {
        for (const SDL_EventType type : {SDL_EVENT_MOUSE_BUTTON_DOWN, SDL_EVENT_MOUSE_BUTTON_UP})
        {
            SDL_Event event{};
            event.type = type;
            event.button.button = SDL_BUTTON_LEFT;
            event.button.down = type == SDL_EVENT_MOUSE_BUTTON_DOWN;
            event.button.x = x;
            event.button.y = y;
            REQUIRE(SDL_PushEvent(&event));
        }
    }
}

TEST_CASE(
    "first start: the window's line says what's going on: looking at what's needed (the files here too), checking "
    "what's downloaded, how much is in")
{
    CHECK_EQ(MCFirstStart::AmountLine({}, false), std::string("LOOKING AT WHAT'S NEEDED."));
    CHECK_EQ(MCFirstStart::AmountLine({.Received = 20'000'000, .Expected = 600'000'000, .Planning = true}, false),
             std::string("LOOKING AT WHAT'S NEEDED."));
    CHECK_EQ(MCFirstStart::AmountLine({.Received = 1'200'000'000, .Expected = 6'500'000'000, .Checking = true}, false),
             std::string("CHECKING WHAT'S ALREADY DOWNLOADED."));
    CHECK_EQ(MCFirstStart::AmountLine({.Received = 1'200'000'000, .Expected = 6'500'000'000}, false),
             std::string("1.2 GB OF 6.5 GB"));
    CHECK_EQ(MCFirstStart::AmountLine({.Received = 350'200'000, .Expected = 6'500'000'000}, false),
             std::string("350.2 MB OF 6.5 GB"));
    CHECK_EQ(MCFirstStart::AmountLine({.Received = 1, .Expected = 2}, true), std::string("STOPPING."));
}

/// <summary>
/// The first start keeps no log file on Windows: A, B, C typed in its window copy the start's log for the player to send
/// us. Only the three in a row count, any other key between starting them again.
/// </summary>
TEST_CASE("first start: A, B, C typed in a row ask for the log; another key between starts them again")
{
    MCFirstStart::MCCopyKeys keys;
    CHECK(!keys.Pressed(SDLK_A));
    CHECK(!keys.Pressed(SDLK_B));
    CHECK(keys.Pressed(SDLK_C));
    CHECK(!keys.Pressed(SDLK_C));
    CHECK(!keys.Pressed(SDLK_A));
    CHECK(!keys.Pressed(SDLK_RETURN));
    CHECK(!keys.Pressed(SDLK_B));
    CHECK(!keys.Pressed(SDLK_C));
    // Typed again from A after a slip: the A starts them over.
    CHECK(!keys.Pressed(SDLK_A));
    CHECK(!keys.Pressed(SDLK_A));
    CHECK(!keys.Pressed(SDLK_B));
    CHECK(keys.Pressed(SDLK_C));
}

/// <summary>
/// What a player sends us from the first start's window: the game's version and machine's basics, then the start's lines
/// with their times, their home folder (their name in it) left out; SDL's log goes on as before, and is put back.
/// </summary>
TEST_CASE("first start: the start's log keeps SDL's lines with their times under the game's version and the machine, "
          "the player's home folder written ~ however it's written, and puts SDL's log back once stopped")
{
    SDL_LogOutputFunction before = nullptr;
    void* beforeData = nullptr;
    SDL_GetLogOutputFunction(&before, &beforeData);
    const char* homeFolder = SDL_GetUserFolder(SDL_FOLDER_HOME);
    REQUIRE(homeFolder != nullptr);
    // SDL's ends with its separator.
    std::string home = homeFolder;
    const char separator = home.back();
    home.pop_back();
    // The same folder in capitals, written with the other separator.
    const char otherSeparator = separator == '/' ? '\\' : '/';
    std::string other = home;
    std::ranges::transform(
        other, other.begin(), [&](char c)
        { return c == separator ? otherSeparator : static_cast<char>(std::toupper(static_cast<unsigned char>(c))); });

    {
        MCFirstStart::MCStartLog log;
        SDL_Log("Updates: keys.json from somewhere: no answer");
        SDL_Log("Getting the content for %s%cGames%cRedux", home.c_str(), separator, separator);
        SDL_Log("Saves in %s%cSaves", other.c_str(), separator);
        log.Stop();
        SDL_Log("Updates: a line after the log stopped");
        const std::string text = log.Text();
        CHECK(text.starts_with(std::format("MechCommander Redux HD {}\n", MCTestVersion::Shown())));
        CHECK(text.find(" UTC\n") != std::string::npos);
        CHECK(text.find("Updates: keys.json from somewhere: no answer\n") != std::string::npos);
        CHECK(text.find("Getting the content for ~") != std::string::npos);
        CHECK(text.find(home) == std::string::npos);
        CHECK(text.find("Saves in ~") != std::string::npos);
        CHECK(text.find(other) == std::string::npos);
        CHECK(text.find("after the log stopped") == std::string::npos);
        SDL_LogOutputFunction stopped = nullptr;
        void* stoppedData = nullptr;
        SDL_GetLogOutputFunction(&stopped, &stoppedData);
        CHECK(stopped == before);
        CHECK(stoppedData == beforeData);
    }

    SDL_LogOutputFunction after = nullptr;
    void* afterData = nullptr;
    SDL_GetLogOutputFunction(&after, &afterData);
    CHECK(after == before);
    CHECK(afterData == beforeData);
}

namespace
{
    /// <summary>The log's line for host.example refused for an invalid CA, its certificate of these names.</summary>
    std::string RefusedLine(const std::string& subject, const std::string& issuer)
    {
        using namespace MCSecureFailure;
        return Line("host.example", SecureFailureError, InvalidCaFlag, MCCertificate{subject, issuer});
    }
}

// Port-only (0.9.3: a player's every download refused with WinHTTP error 12175, which the log couldn't explain).
TEST_CASE("first start: a secure connection refused is logged once a host with why, in words, and the certificate "
          "shown, its issuer naming what stood between")
{
    using namespace MCSecureFailure;
    const MCCertificate interceptor{.Subject = "refused-downloads.example",
                                    .Issuer = "Example Antivirus Web Shield Root"};

    // Each reason in words, in turn; bits WinHTTP doesn't name as a number; none said.
    CHECK_EQ(Words(InvalidCaFlag), "invalid CA");
    CHECK_EQ(Words(RevokedFlag), "revoked");
    CHECK_EQ(Words(RevocationFailedFlag), "revocation check failed");
    CHECK_EQ(Words(WrongNameFlag), "wrong name");
    CHECK_EQ(Words(DateFlag), "expired or not yet valid");
    CHECK_EQ(Words(ChannelErrorFlag), "channel error");
    CHECK_EQ(Words(WrongNameFlag | InvalidCaFlag), "invalid CA, wrong name");
    CHECK_EQ(Words(InvalidCaFlag | 0x100), "invalid CA, other flags 0x100");
    CHECK_EQ(Words(0), "no reason given");

    // The secure connection's refusals only (a certificate out of date too), never a host out of reach otherwise.
    for (const uint32_t error :
         {SecureFailureError, ChannelError, InvalidCaError, WrongNameError, InvalidCertificateError, DateError})
    {
        CHECK(Refused(error));
    }

    constexpr uint32_t CannotConnect = 12029;
    constexpr uint32_t TimedOut = 12002;
    CHECK(!Refused(CannotConnect));
    CHECK(!Refused(TimedOut));

    // A certificate's names are someone else's text: unambiguous between their quotes, on one line, not too long, and
    // cut between characters.
    constexpr size_t NameMostBytes = 200;
    const std::string accented = "\xC3\xA9";
    const std::string longName = std::string(NameMostBytes - 1, 'x') + accented + std::string(NameMostBytes, 'y');
    const std::string line = RefusedLine(longName, "Two\nlines, \"quoted\" \\ and\xE2\x80\xA8more");
    CHECK(line.find(std::string(NameMostBytes - 1, 'x') + "\", issued by") != std::string::npos);
    CHECK(line.find(accented.front()) == std::string::npos);
    CHECK(line.find("\"Two?lines, \\\"quoted\\\" \\\\ and?more\"") != std::string::npos);
    CHECK(line.find('\n') == std::string::npos);

    // Bytes that aren't UTF-8 written '?' each: a continuation alone (after a line separator, which stays caught), a
    // character cut short.
    const std::string malformed = RefusedLine(std::string("a\xE2\x80\xA8\x80") + "b\xE2\x80", "Issuer");
    CHECK(malformed.find("for \"a??b??\", issued by") != std::string::npos);

    // The cap counts what's written: an escape that would pass it is left out whole.
    const std::string quoteLast = RefusedLine(std::string(NameMostBytes - 1, 'x') + "\"", "Issuer");
    CHECK(quoteLast.find("for \"" + std::string(NameMostBytes - 1, 'x') + "\", issued by") != std::string::npos);
    const std::string backslashes = RefusedLine(std::string(NameMostBytes, '\\'), "Issuer");
    CHECK(backslashes.find("for \"" + std::string(NameMostBytes, '\\') + "\", issued by") != std::string::npos);

    size_t asked = 0;
    const auto shown = [&](std::optional<MCCertificate> certificate)
    {
        return [&asked, certificate]
        {
            ++asked;
            return certificate;
        };
    };

    MCFirstStart::MCStartLog log;
    CHECK(Log("Refused-Downloads.example", SecureFailureError, InvalidCaFlag, shown(interceptor)));
    // Tried again, in any case: not logged again, nor the certificate asked for again.
    CHECK(!Log("refused-downloads.EXAMPLE", SecureFailureError, InvalidCaFlag, shown(interceptor)));
    CHECK_EQ(asked, size_t{1});
    // Out of reach otherwise: not logged, and the host's first refusal still is.
    CHECK(!Log("refused-reports.example", CannotConnect, 0, shown(std::nullopt)));
    CHECK_EQ(asked, size_t{1});
    CHECK(Log("refused-reports.example", ChannelError, ChannelErrorFlag, shown(std::nullopt)));
    log.Stop();

    // What A, B, C copies: why, in words, and the certificate shown, its issuer the interceptor's.
    const std::string text = log.Text();
    CHECK(text.find("Secure connection: Windows refused Refused-Downloads.example (WinHTTP error 12175): invalid CA "
                    "(flags 0x8); the certificate shown is for \"refused-downloads.example\", issued by \"Example "
                    "Antivirus Web Shield Root\"\n") != std::string::npos);
    CHECK(text.find("Secure connection: Windows refused refused-reports.example (WinHTTP error 12157): channel error "
                    "(flags 0x80000000); WinHTTP gave no certificate\n") != std::string::npos);
    CHECK(text.find("refused-downloads.EXAMPLE") == std::string::npos);
}

TEST_CASE("first start: a failed download is told by its kind, in plain words, its detail left to the log: the host "
          "out of reach, a full disk with the space needed, a newer program needed, anything else")
{
    MCHostedRelease release("kinds");
    const MCContentUpdater::MCSetup setup = release.Setup();
    PrepareFirstStart(release);
    const auto failure = [&](MCUpdateDisk& disk, MCContentStage::MCSource& source)
    {
        auto installed = MCContentUpdater::Install(setup, disk, source, GoOn);
        REQUIRE(!installed.has_value());
        return std::move(installed.error());
    };

    // Nothing listens where the host is, as long as it's tried.
    const std::unique_ptr<MCUpdateDisk> disk = MakeDisk();
    const std::unique_ptr<MCContentStage::MCSource> nowhere = UnreachableSource();
    const MCFailure unreachable = failure(*disk, *nowhere);
    CHECK(unreachable.Kind == MCFailureKind::Unreachable);
    CHECK(!unreachable.Reason.empty());
    CHECK(unreachable.Why == MCHttpSource::MCUnreached::Network);
    CHECK_EQ(MCFirstStart::ProblemText(unreachable), std::string(NetworkText));

    // Each cause in its own words.
    using enum MCHttpSource::MCUnreached;
    CHECK_EQ(MCFirstStart::ProblemText({.Kind = MCFailureKind::Unreachable, .Why = Offline}),
             std::string("THIS COMPUTER ISN'T CONNECTED TO THE INTERNET. CONNECT IT, THEN TRY AGAIN."));
    CHECK_EQ(MCFirstStart::ProblemText({.Kind = MCFailureKind::Unreachable, .Why = Refused}),
             std::string("A FIREWALL IS BLOCKING THE GAME. ALLOW IT, THEN TRY AGAIN."));
#ifdef __linux__
    constexpr std::string_view ProxyText = "THIS COMPUTER'S PROXY ISN'T ANSWERING. CHECK IT, THEN TRY AGAIN.";
#else
    constexpr std::string_view ProxyText = "THE PROXY SET IN WINDOWS ISN'T ANSWERING. CHECK IT, THEN TRY AGAIN.";
#endif
    CHECK_EQ(MCFirstStart::ProblemText({.Kind = MCFailureKind::Unreachable, .Why = Proxy}), std::string(ProxyText));
    CHECK_EQ(MCFirstStart::ProblemText({.Kind = MCFailureKind::Unreachable, .Why = Network}), std::string(NetworkText));

    // The host there, but without the release's files: anything else.
    MCFolderSource empty(release.Host.Path() / "nowhere");
    const MCFailure other = failure(*disk, empty);
    CHECK(other.Kind == MCFailureKind::Other);
    CHECK_EQ(MCFirstStart::ProblemText(other),
             std::string("SOMETHING WENT WRONG. TRY AGAIN, OR QUIT AND START THE GAME LATER."));

    // No room: the bytes short, all of them on a full disk, and as many as are missing on one nearly big enough.
    MCFolderSource source(release.Host.Path());
    MCTestDisk full(0);
    const MCFailure noRoom = failure(full, source);
    REQUIRE(noRoom.Kind == MCFailureKind::DiskFull);
    REQUIRE(noRoom.BytesShort > 0);
    constexpr uint64_t Short = 1000;
    MCTestDisk nearly(noRoom.BytesShort - Short);
    const MCFailure nearlyRoom = failure(nearly, source);
    CHECK(nearlyRoom.Kind == MCFailureKind::DiskFull);
    CHECK_EQ(nearlyRoom.BytesShort, Short);
    // What it needs free in all: on the full disk, all of it short (the UPDATE screen's "needed" and "free").
    CHECK_EQ(noRoom.BytesNeeded, noRoom.BytesShort);
    CHECK_EQ(nearlyRoom.BytesNeeded, noRoom.BytesNeeded);
    CHECK_EQ(MCFirstStart::ProblemText(noRoom),
             std::format("NOT ENOUGH DISK SPACE: THE DOWNLOAD NEEDS {} MORE. FREE SOME UP, THEN TRY AGAIN.",
                         MCUpdateWork::SizeText(noRoom.BytesShort)));

    // Content that needs a newer program: the newest installer brings one (Linux has none: its newest version).
#ifdef __linux__
    constexpr std::string_view Newest = "VERSION";
#else
    constexpr std::string_view Newest = "INSTALLER";
#endif
    release.List.LowestProgram = NewerBuild;
    release.ListText = MCContentList::Write(release.List);
    Write(release.Host.Path() / "lists" / (MCSha256::Hex(MCSha256::Of(release.ListText)) + ".json"), release.ListText);
    release.Publish(2, 2, NewerBuild);
    const MCFailure newer = failure(*disk, source);
    CHECK(newer.Kind == MCFailureKind::NewerProgram);
    CHECK_EQ(MCFirstStart::ProblemText(newer), std::format("THIS VERSION OF MECHCOMMANDER REDUX HD IS TOO OLD FOR THE "
                                                           "GAME'S FILES. DOWNLOAD THE NEWEST {}.",
                                                           Newest));

    // The detail is the log's alone.
    for (const MCFailure& failed : {unreachable, other, noRoom, newer})
    {
        CHECK(MCFirstStart::ProblemText(failed).find(failed.Reason) == std::string::npos);
    }
}

/// <summary>
/// Port-only (SPEC-menus.md's UPDATE): an update's staging that fails keeps its failure's kind in the status, as the
/// UPDATE screen words it: the host out of reach once INSTALL is pressed ("Couldn't reach the update server.", RETRY).
/// </summary>
TEST_CASE("updater: a staging that can't reach the host fails as Unreachable, to try again")
{
    MCHostedRelease release("updater-unreachable");
    // The check reads the host; the staging after INSTALL finds nothing listening.
    const auto made = std::make_shared<std::atomic<int32_t>>(0);
    MCUpdaterScope scope(release, false,
                         [host = release.Host.Path(), made]() -> std::unique_ptr<MCContentStage::MCSource>
                         {
                             if (made->fetch_add(1) == 0)
                             {
                                 return std::make_unique<MCFolderSource>(host);
                             }

                             return UnreachableSource();
                         });
    CheckUntilFound(scope, std::nullopt);
    MCUpdater::Answer(MCAnswer::Install);
    REQUIRE(FramesUntil([] { return Stage() == MCStage::Failed; }));
    CHECK(MCUpdater::Status().Failure == MCUpdateWork::MCFailureKind::Unreachable);
    CHECK(MCUpdater::Status().Retry);
    CHECK(StagingFree(release.Game.Path()));
}

namespace
{
    /// <summary>
    /// A host on this machine that gives each try no answer, as a network swallowing the game's connections; its first
    /// connection dropped at once, so a try again comes before the ride-out wherever a timeout ends late.
    /// </summary>
    struct MCSilentHost
    {
        static constexpr int Always = 1000;
        /// <summary>Each step's wait, and the tries' ride-out: a first start's minutes, in a test's moments.</summary>
        static constexpr auto Step = 200ms;
        static constexpr MCHttpSource::MCRetries Retries{
            .First = 150ms, .Longest = 150ms, .RideOut = 3000ms, .Jitter = 0};
        /// <summary>
        /// How far past the ride-out and the try then under way the work may end: a busy machine's scheduling, and
        /// WinHTTP's timeouts, which end a step of 200 ms up to four seconds late (GitHub's Windows runners).
        /// </summary>
        static constexpr auto Slack = 6s;

        MCSilentHost()
        {
            Host.DropNext(1);
            Host.SilentNext(Always);
        }

        /// <summary>Makes the release's host source, over the platform's transfer, to this host.</summary>
        MCUpdateWork::MCSourceMaker Maker()
        {
            return [this]() -> std::unique_ptr<MCContentStage::MCSource>
            {
                auto source = MCHttpSource::Make(Host.Address(), [] { return MCMakeHttpGetWaiting(Step); }, Retries);
                return source ? std::move(*source) : nullptr;
            };
        }

        MCTestHosts::MCTestHost Host{{}};
    };
}

/// <summary>
/// 0.9.1's first start sat on LOOKING AT WHAT'S NEEDED. with an empty bar on a network that swallowed its
/// connections: every try timed out, unseen, and the waits alone counted towards giving up. Now the window is told the
/// server is tried again, and the tries end once the ride-out has gone by, their own time counted.
/// </summary>
TEST_CASE("first start: a host that answers nothing: the install tells the window the server is tried again, clears "
          "that once over, and fails as Unreachable once the ride-out has gone by")
{
    MCHostedRelease release("silent-host");
    const MCContentUpdater::MCSetup setup = release.Setup();
    PrepareFirstStart(release);
    MCSilentHost silent;
    MCUpdateWork::MCProgress progress;
    const std::unique_ptr<MCContentStage::MCSource> source = MCUpdateWork::Counted(silent.Maker(), progress)();
    REQUIRE(source != nullptr);
    std::expected<void, MCFailure> installed;
    std::atomic<bool> finished = false;
    bool retried = false;
    const auto start = std::chrono::steady_clock::now();

    {
        const std::jthread work(
            [&]
            {
                installed =
                    MCContentUpdater::Install(setup, *MakeDisk(), *source, MCUpdateWork::Reporter(progress, {}));
                finished = true;
            });

        while (!finished)
        {
            retried = retried || progress.Retrying();
            std::this_thread::sleep_for(LookAgain);
        }
    }

    const auto took = std::chrono::steady_clock::now() - start;
    REQUIRE(!installed.has_value());
    CHECK(installed.error().Kind == MCFailureKind::Unreachable);
    CHECK_EQ(MCFirstStart::ProblemText(installed.error()), std::string(NetworkText));
    CHECK(took >= MCSilentHost::Retries.RideOut);
    CHECK(took < MCSilentHost::Retries.RideOut + MCSilentHost::Step + MCSilentHost::Slack);
    CHECK(retried);
    CHECK_EQ(MCFirstStart::AmountLine(progress.Report(), false), std::string("LOOKING AT WHAT'S NEEDED."));
    CHECK(!progress.Retrying());
    CHECK_EQ(progress.Report().Expected, uint64_t{0});
}

TEST_CASE("first start: the game's files already here are checked with the bar moving, from none of their bytes to "
          "all, before the download")
{
    MCHostedRelease release("looked-at");
    const MCContentUpdater::MCSetup setup = release.Setup();
    PrepareFirstStart(release);

    // A file of the release already here, as in a player's own copy taken over: no record vouches for it, so it's hashed.
    Write(release.Game.Path() / "data" / "same.fit", "same in both");
    MCFolderSource source(release.Host.Path());
    std::vector<MCUpdateWork::MCProgressReport> reports;
    REQUIRE(MCContentUpdater::Install(setup, *MakeDisk(), source,
                                      [&](const MCUpdateWork::MCProgressReport& report)
                                      {
                                          reports.push_back(report);
                                          return true;
                                      })
                .has_value());

    // The list's files for the sets chosen, by their sizes in it, from none to all, never going back.
    const std::vector<MCUpdateWork::MCProgressReport> planning =
        reports | std::views::filter(&MCUpdateWork::MCProgressReport::Planning) | std::ranges::to<std::vector>();
    REQUIRE(!planning.empty());
    const uint64_t whole =
        std::ranges::fold_left(MCContentList::ForSets(release.List, WithHd), uint64_t{0},
                               [](uint64_t sum, const MCContentList::MCFile& file) { return sum + file.Size; });
    CHECK_EQ(planning.front().Received, uint64_t{0});
    CHECK_EQ(planning.back().Received, whole);
    CHECK(std::ranges::all_of(planning, [&](const auto& report) { return report.Expected == whole; }));
    CHECK(std::ranges::is_sorted(planning, {}, &MCUpdateWork::MCProgressReport::Received));
    CHECK_EQ(MCFirstStart::AmountLine(planning.front(), false), std::string("LOOKING AT WHAT'S NEEDED."));

    // Then the download's, which never says it's planning again.
    const auto staging = std::ranges::find_if(reports, [](const auto& report)
                                              { return report.Expected > 0 && !report.Planning && !report.Checking; });
    REQUIRE(staging != reports.end());
    CHECK(std::none_of(staging, reports.end(), [](const auto& report) { return report.Planning; }));
}

TEST_CASE("first start: a start after a cut-off download shows what's in hand from its first report while it checks "
          "it; the speed counts only what then comes over the network")
{
    MCHostedRelease release("in-hand");
    const std::filesystem::path& game = release.Game.Path();
    const MCContentUpdater::MCSetup setup = release.Setup();
    const std::unique_ptr<MCUpdateDisk> disk = MakeDisk();
    PrepareFirstStart(release);

    // Cut off in the second zip: the first's file staged, part of the second downloaded.
    MCFolderSource cut(release.Host.Path());
    cut.CutAfter(SendBytes);
    REQUIRE(!MCContentUpdater::Install(setup, *disk, cut, GoOn).has_value());
    const std::filesystem::path partial = game / "Redux update" / "download" / "update-2.zip";
    REQUIRE_EQ(std::filesystem::file_size(partial), uint64_t{SendBytes});
    const uint64_t base = std::filesystem::file_size(release.Host.Path() / "base-1.zip");
    const uint64_t update = std::filesystem::file_size(release.Host.Path() / "update-2.zip");
    const uint64_t inHand = base + SendBytes;

    MCUpdateWork::MCProgress progress;
    MCFolderSource hosted(release.Host.Path());
    const std::unique_ptr<MCContentStage::MCSource> counted =
        MCUpdateWork::Counted([&] { return std::make_unique<MCBorrowedSource>(hosted); }, progress)();
    REQUIRE(counted != nullptr);
    std::vector<MCUpdateWork::MCProgressReport> reports;
    REQUIRE(MCContentUpdater::Install(setup, *disk, *counted,
                                      [&](const MCUpdateWork::MCProgressReport& report)
                                      {
                                          reports.push_back(report);
                                          return true;
                                      })
                .has_value());

    // After the plan's look at the files, the bar starts where the last start stopped, and never goes back; it checks
    // first, then downloads.
    const auto first =
        std::ranges::find_if(reports, [](const auto& report) { return report.Expected > 0 && !report.Planning; });
    REQUIRE(first != reports.end());
    CHECK(first->Checking);
    CHECK_EQ(first->Received, inHand);
    CHECK_EQ(first->Expected, base + update);
    CHECK(std::all_of(first, reports.end(), [&](const auto& report) { return report.Received >= inHand; }));
    const auto downloading = std::find_if(first, reports.end(), [](const auto& report) { return !report.Checking; });
    REQUIRE(downloading != reports.end());
    CHECK(std::none_of(downloading, reports.end(), [](const auto& report) { return report.Checking; }));
    CHECK_EQ(reports.back().Received, reports.back().Expected);

    // Over the network: the signed files read again and the rest of the second zip, resumed by its range.
    uint64_t read = 0;

    for (const std::string& name : hosted.Asked())
    {
        if (!name.ends_with(".zip"))
        {
            read += std::filesystem::file_size(release.Host.Path() / MCFileSystem::FromUtf8(name));
        }
    }

    CHECK((hosted.Asked() | std::views::filter([](const std::string& name) { return name.ends_with(".zip"); }) |
           std::ranges::to<std::vector>()) == std::vector<std::string>{"update-2.zip"});
    CHECK_EQ(hosted.Sent(), update - SendBytes);
    CHECK_EQ(progress.Network(), hosted.Sent() + read);
}

TEST_CASE_ISOLATED("first start: a failed download says so in the same window over TRY AGAIN and QUIT; TRY AGAIN runs "
                   "the work again, QUIT ends it")
{
    if (!WindowsOpen())
    {
        return;
    }

    int32_t tries = 0;
    const MCFirstStart::MCWork failsOnce = [&](MCFirstStart::MCProgress& progress,
                                               std::stop_token) -> std::expected<void, MCFailure>
    {
        constexpr uint64_t Whole = 6'500'000'000;
        progress.Set(Whole / 4, Whole);

        if (++tries == 1)
        {
            return std::unexpected(MCFailure{.Kind = MCFailureKind::Unreachable,
                                             .Reason = "zips/base-1-12.zip didn't download: WinHTTP error 12029"});
        }

        return {};
    };

    const std::expected<bool, std::string> again =
        MCFirstStart::RunAsking("GETTING THE GAME READY", failsOnce, TestWindow(0));

    if (!again)
    {
        MCTest::ReportSkip(again.error());
        SDL_Quit();
        return;
    }

    CHECK(*again);
    CHECK_EQ(tries, 2);

    // QUIT: the work isn't run again. The window's last frame is the question, saved with --shots.
    tries = 0;
    const std::expected<bool, std::string> quit =
        MCFirstStart::RunAsking("GETTING THE GAME READY", failsOnce, TestWindow(1, "first start problem"));
    REQUIRE(quit.has_value());
    CHECK(!*quit);
    CHECK_EQ(tries, 1);
    SDL_Quit();
}

TEST_CASE_ISOLATED("first start: --get-content gets what a first start gets and exits 0 once it's in place; 0 at once "
                   "with nothing to get; 1 when the player quits, or closes the window")
{
    if (!WindowsOpen())
    {
        return;
    }

    MCHostedRelease release("get-content");
    const std::filesystem::path& game = release.Game.Path();
    std::deque<MCFolderSource> made;
    bool cutFirst = false;
    const MCContentAtStart::MCStart start{.GameFolder = game,
                                          .RunningBuild = RunningBuild,
                                          .Content = release.Setup(),
                                          .Source = [&]() -> std::unique_ptr<MCContentStage::MCSource>
                                          {
                                              made.emplace_back(release.Host.Path());

                                              if (std::exchange(cutFirst, false))
                                              {
                                                  made.back().CutAfter(SendBytes);
                                              }

                                              return std::make_unique<MCBorrowedSource>(made.back());
                                          },
                                          .Window = TestWindow(1)};

    // The copy has its content: nothing is asked of the host, and no window opens.
    CHECK_EQ(MCContentAtStart::GetContentOnly(start), 0);
    CHECK(made.empty());

    // A first start's copy: the content comes and goes in place, under the game's lock.
    PrepareFirstStart(release);
    {
        const std::unique_ptr<MCUpdateLock> lock = MCUpdateLock::Open(game, MCUpdateLock::GameLock);
        REQUIRE(lock != nullptr);
        CHECK_EQ(MCContentAtStart::GetContentOnly(start, *lock), 0);
    }

    CHECK(!MCContentUpdater::AwaitsInstall(*MakeDisk(), game));
    const auto record = MCInstalled::Read(game);
    REQUIRE(record.has_value());
    CHECK_EQ(record->Release, uint64_t{2});
    CHECK_EQ(Read(game / "data" / "same.fit"), std::string("same in both"));
    CHECK(Read(game / "HD" / "terrain.hda") == TerrainArchive());

    // Cut off, and QUIT: 1, and the next start carries on.
    PrepareFirstStart(release);
    made.clear();
    cutFirst = true;
    CHECK_EQ(MCContentAtStart::GetContentOnly(start), 1);
    CHECK(MCContentUpdater::AwaitsInstall(*MakeDisk(), game));
    REQUIRE_EQ(made.size(), size_t{1});

    // TRY AGAIN carries on in the same process: what came stays, the cut-off zip resumed.
    PrepareFirstStart(release);
    MCContentAtStart::MCStart again = start;
    again.Window = TestWindow(0);
    made.clear();
    cutFirst = true;
    CHECK_EQ(MCContentAtStart::GetContentOnly(again), 0);
    CHECK(!MCContentUpdater::AwaitsInstall(*MakeDisk(), game));
    REQUIRE_EQ(made.size(), size_t{2});
    CHECK(std::ranges::count(made.back().Asked(), std::string("base-1.zip")) == 0);
    CHECK_EQ(made.back().Sent(), std::filesystem::file_size(release.Host.Path() / "update-2.zip") - SendBytes);

    // The window closed while it downloads: 1.
    PrepareFirstStart(release);
    const auto gate = std::make_shared<MCGate>();
    MCContentAtStart::MCStart closing = start;
    closing.Source = [&] { return std::make_unique<MCHeldSource>(release.Host.Path(), gate); };
    SDL_Event quit{};
    quit.type = SDL_EVENT_QUIT;
    REQUIRE(SDL_PushEvent(&quit));
    CHECK_EQ(MCContentAtStart::GetContentOnly(closing), 1);
    CHECK(MCContentUpdater::AwaitsInstall(*MakeDisk(), game));
    SDL_Quit();
}

namespace
{
    /// <summary>The SYSTEM.CFG of the release's game (<see cref="HostConfig"/>).</summary>
    constexpr std::string_view HostedConfig = "FITini\nFITend\n";

    /// <summary>A first start's copy, as Linux's question or its --get-content begins the download, HD chosen too.</summary>
    void PrepareDownload(const MCHostedRelease& release)
    {
        PrepareFirstStart(release);
        REQUIRE(MCContentUpdater::BeginInstall(*MakeDisk(), release.Game.Path()).has_value());
        REQUIRE(MCContentUpdater::Choose(*MakeDisk(), release.Game.Path(), WithHd).has_value());
    }

    /// <summary>The release's list has a SYSTEM.CFG too, in a zip of its own.</summary>
    void HostConfig(MCHostedRelease& release)
    {
        constexpr std::string_view ZipName = "config-2.zip";
        const std::string zip = StoredZip({{"SYSTEM.CFG", std::string(HostedConfig)}});
        Write(release.Host.Path() / ZipName, zip);
        MCContentList::MCList list = release.List;
        list.Zips.push_back({std::string(ZipName), zip.size(), MCSha256::Of(zip)});
        list.Files.push_back({.Path = "SYSTEM.CFG",
                              .Set = "game",
                              .Size = HostedConfig.size(),
                              .Sha256 = MCSha256::Of(HostedConfig),
                              .Zip = std::string(ZipName)});
        release.SetList(std::move(list));
    }
}

TEST_CASE_ISOLATED(
    "first start: an install whose game is lost gets what's missing where the start asks for it (Linux's "
    "question), nothing it still has; elsewhere its record is taken as it is; the player's own copy gets nothing")
{
    if (!WindowsOpen())
    {
        return;
    }

    MCHostedRelease release("lost-game");
    const std::filesystem::path& game = release.Game.Path();
    HostConfig(release);
    std::deque<MCFolderSource> made;
    MCContentAtStart::MCStart start{.GameFolder = game,
                                    .RunningBuild = RunningBuild,
                                    .Content = release.Setup(),
                                    .Source = [&]() -> std::unique_ptr<MCContentStage::MCSource>
                                    {
                                        made.emplace_back(release.Host.Path());
                                        return std::make_unique<MCBorrowedSource>(made.back());
                                    },
                                    .NoSetup = true,
                                    .Window = TestWindow(1)};
    PrepareDownload(release);
    REQUIRE_EQ(MCContentAtStart::GetContentOnly(start), 0);
    REQUIRE_EQ(Read(game / "SYSTEM.CFG"), std::string(HostedConfig));
    made.clear();

    // Its game there, it needs nothing.
    auto record = MCInstalled::Read(game);
    REQUIRE(record.has_value());
    REQUIRE_EQ(record->Release, uint64_t{2});
    CHECK(MCContentAtStart::BeforeOpening(start, {}, std::nullopt, *record) == MCContentAtStart::MCOutcome::Play);
    CHECK(made.empty());

    // Lost, with another file: a start that doesn't get it (Windows', the Mac's) leaves the copy as its record says.
    std::filesystem::remove(game / "SYSTEM.CFG");
    std::filesystem::remove(game / "data" / "same.fit");
    start.NoSetup = false;
    CHECK(MCContentAtStart::BeforeOpening(start, {}, std::nullopt, *record) == MCContentAtStart::MCOutcome::Play);
    CHECK(made.empty());

    start.NoSetup = true;
    CHECK(MCContentAtStart::BeforeOpening(start, {}, std::nullopt, *record) == MCContentAtStart::MCOutcome::Play);
    CHECK_EQ(Read(game / "SYSTEM.CFG"), std::string(HostedConfig));
    CHECK_EQ(Read(game / "data" / "same.fit"), std::string("same in both"));
    REQUIRE_EQ(made.size(), size_t{1});
    CHECK_EQ(std::ranges::count(made.front().Asked(), std::string("update-2.zip")), 0);
    made.clear();

    // A copy of the player's own, which no download made, has lost its SYSTEM.CFG too: nothing is put into it.
    std::filesystem::remove_all(game);
    Write(game / "data" / "same.fit", "the player's own");
    const std::map<std::string, std::string> own = FolderContents(game);
    auto noRecord = MCInstalled::Read(game);
    REQUIRE(noRecord.has_value());
    CHECK(MCContentAtStart::BeforeOpening(start, {}, std::nullopt, *noRecord) == MCContentAtStart::MCOutcome::Play);
    CHECK(made.empty());
    CHECK(FolderContents(game) == own);
    SDL_Quit();
}

TEST_CASE_ISOLATED(
    "first start: a lost game's files kept out by another copy of the game aren't taken for in place: the "
    "window says so, and once that copy closes they go in, nothing downloaded again")
{
    if (!WindowsOpen())
    {
        return;
    }

    MCHostedRelease release("lost-game-held");
    const std::filesystem::path& game = release.Game.Path();
    HostConfig(release);
    std::deque<MCFolderSource> made;
    // (A lobby's start with no time to wait, so the other copy isn't waited for.)
    constexpr std::string_view AtOnce = "-host";
    const MCContentAtStart::MCStart start{.GameFolder = game,
                                          .RunningBuild = RunningBuild,
                                          .Content = release.Setup(),
                                          .Source = [&]() -> std::unique_ptr<MCContentStage::MCSource>
                                          {
                                              made.emplace_back(release.Host.Path());
                                              return std::make_unique<MCBorrowedSource>(made.back());
                                          },
                                          .NoSetup = true,
                                          .Window = TestWindow(1),
                                          .LobbyTime = {}};
    PrepareDownload(release);
    REQUIRE_EQ(MCContentAtStart::GetContentOnly(start), 0);
    std::filesystem::remove(game / "SYSTEM.CFG");
    auto record = MCInstalled::Read(game);
    REQUIRE(record.has_value());
    const std::unique_ptr<MCUpdateLock> own = MCUpdateLock::Open(game, MCUpdateLock::GameLock);
    std::unique_ptr<MCUpdateLock> other = MCUpdateLock::Open(game, MCUpdateLock::GameLock);
    REQUIRE(own != nullptr);
    REQUIRE(other != nullptr);
    REQUIRE(other->TryShared());

    // Downloaded, then kept out; QUIT. The next start, that copy still open, asks again without the network.
    for (const size_t downloads : {size_t{1}, size_t{0}})
    {
        made.clear();
        MCFirstStart::MCStartLog log;
        CHECK(MCContentAtStart::BeforeOpening(start, AtOnce, *own, *record) == MCContentAtStart::MCOutcome::Quit);
        CHECK(log.Text().contains("another copy of the game holds the folder"));
        CHECK_EQ(made.size(), downloads);
        CHECK(release.Armed());
        CHECK(!std::filesystem::exists(game / "SYSTEM.CFG"));
    }

    // The question can't be shown (a renderer the machine doesn't have): the start failed, the player quit nothing.
    REQUIRE(SDL_SetHintWithPriority(SDL_HINT_RENDER_DRIVER, "none such", SDL_HINT_OVERRIDE));
    CHECK(MCContentAtStart::BeforeOpening(start, AtOnce, *own, *record) == MCContentAtStart::MCOutcome::Failed);
    REQUIRE(SDL_ResetHint(SDL_HINT_RENDER_DRIVER));

    // It closes: they go in.
    other.reset();
    CHECK_EQ(MCContentAtStart::GetContentOnly(start, *own), 0);
    CHECK(made.empty());
    CHECK_EQ(Read(game / "SYSTEM.CFG"), std::string(HostedConfig));
    SDL_Quit();
}

TEST_CASE_ISOLATED("first start: with no setup (Linux) the player's own copy gets nothing for an HD choice kept in it, "
                   "nor a REPAIR for one left over in it; a download begun there gets both")
{
    if (!WindowsOpen())
    {
        return;
    }

    MCHostedRelease release("own-copy");
    const std::filesystem::path& game = release.Game.Path();
    HostConfig(release);
    std::deque<MCFolderSource> made;
    // The window's second answer: QUIT, or REPAIR where the recovery screen offers it.
    MCContentAtStart::MCStart start{.GameFolder = game,
                                    .RunningBuild = RunningBuild,
                                    .Content = release.Setup(),
                                    .Source = [&]() -> std::unique_ptr<MCContentStage::MCSource>
                                    {
                                        made.emplace_back(release.Host.Path());
                                        return std::make_unique<MCBorrowedSource>(made.back());
                                    },
                                    .NoSetup = true,
                                    .Window = TestWindow(1)};
    const std::filesystem::path repair = game / MCFileSystem::FromUtf8(MCContentSwap::RepairFile);

    // HD OPTIONS' GET keeps its choice, then can't get it: the copy has no release.
    std::filesystem::remove_all(game);
    Write(game / "SYSTEM.CFG", "the player's own");
    Write(game / "data" / "same.fit", "the player's own");
    REQUIRE(MCContentUpdater::Choose(*MakeDisk(), game, WithHd).has_value());
    std::map<std::string, std::string> own = FolderContents(game);
    auto record = MCInstalled::Read(game);
    REQUIRE(record.has_value());
    CHECK(MCContentAtStart::BeforeOpening(start, {}, std::nullopt, *record) == MCContentAtStart::MCOutcome::Play);
    CHECK_EQ(MCContentAtStart::GetContentOnly(start), 0);
    CHECK(made.empty());
    CHECK(FolderContents(game) == own);

    // A repair left over, as a copy made of another copy may hold: QUIT is all there is after TRY AGAIN.
    std::filesystem::remove(game / MCFileSystem::FromUtf8(MCContentUpdater::ChosenFile));
    Write(repair, "not a journal");
    own = FolderContents(game);
    CHECK_EQ(MCContentAtStart::GetContentOnly(start), 1);
    CHECK(made.empty());
    CHECK(FolderContents(game) == own);

    // A download begun, its repair not done: REPAIR gets the game.
    PrepareDownload(release);
    Write(repair, "not a journal");
    CHECK_EQ(MCContentAtStart::GetContentOnly(start), 0);
    CHECK_EQ(Read(game / "SYSTEM.CFG"), std::string(HostedConfig));
    CHECK(!std::filesystem::exists(repair));

    // Where a setup leaves the answers (Windows, the Mac), they're enough.
    PrepareFirstStart(release);
    start.NoSetup = false;
    CHECK_EQ(MCContentAtStart::GetContentOnly(start), 0);
    CHECK_EQ(Read(game / "SYSTEM.CFG"), std::string(HostedConfig));
    SDL_Quit();
}

TEST_CASE_ISOLATED(
    "first start: with no setup (Linux) --get-content answers for the art its program came for: kept out "
    "by another copy of the game it isn't in, and once that copy closes it goes in, not downloaded again")
{
    if (!WindowsOpen())
    {
        return;
    }

    MCHostedRelease release("get-content-due");
    const std::filesystem::path& game = release.Game.Path();
    Write(game / "SYSTEM.CFG", "the game's");
    NoteRelease2Due(release);
    std::deque<MCFolderSource> made;
    const MCContentAtStart::MCStart start{.GameFolder = game,
                                          .RunningBuild = RunningBuild,
                                          .Content = release.Setup(),
                                          .Source = [&]() -> std::unique_ptr<MCContentStage::MCSource>
                                          {
                                              made.emplace_back(release.Host.Path());
                                              return std::make_unique<MCBorrowedSource>(made.back());
                                          },
                                          .NoSetup = true,
                                          .Window = TestWindow(1)};
    const std::unique_ptr<MCUpdateLock> own = MCUpdateLock::Open(game, MCUpdateLock::GameLock);
    std::unique_ptr<MCUpdateLock> other = MCUpdateLock::Open(game, MCUpdateLock::GameLock);
    REQUIRE(own != nullptr);
    REQUIRE(other != nullptr);
    REQUIRE(other->TryShared());

    // Downloaded, then kept out; QUIT. Again, that copy still open: the network isn't asked.
    for (const size_t downloads : {size_t{1}, size_t{0}})
    {
        made.clear();
        MCFirstStart::MCStartLog log;
        CHECK_EQ(MCContentAtStart::GetContentOnly(start, *own), 1);
        CHECK(log.Text().contains("another copy of the game holds the folder"));
        CHECK_EQ(made.size(), downloads);
        CHECK(release.Armed());
    }

    other.reset();
    CHECK_EQ(MCContentAtStart::GetContentOnly(start, *own), 0);
    CHECK(made.empty());
    const auto record = MCInstalled::Read(game);
    REQUIRE(record.has_value());
    CHECK_EQ(record->Release, uint64_t{2});
    SDL_Quit();
}

TEST_CASE_ISOLATED("first start: a file downloaded and then lost before it goes in: the window says something went "
                   "wrong, not that another copy runs; TRY AGAIN or the next start gets it again and the game is in")
{
    if (!WindowsOpen())
    {
        return;
    }

    /// The host, and once the download is staged and armed, something taking one of its files (an antivirus).
    class MCRobbedSource final : public MCContentStage::MCSource
    {
    public:
        MCRobbedSource(const MCHostedRelease& release, bool robbed)
            : _Inner(release.Host.Path())
            , _Taken(robbed ? release.Game.Path() / "Redux update" / "staged" / "data" / "changed.fit"
                            : std::filesystem::path())
        {
        }

        ~MCRobbedSource() override
        {
            if (!_Taken.empty())
            {
                CHECK(std::filesystem::remove(_Taken));
            }
        }

        std::expected<void, std::string> Fetch(std::string_view name, const std::filesystem::path& to, uint64_t size,
                                               const std::function<bool(std::span<const char>)>& received) override
        {
            return _Inner.Fetch(name, to, size, received);
        }

        std::expected<std::string, std::string> Read(std::string_view name, size_t most) override
        {
            return _Inner.Read(name, most);
        }

    private:
        MCFolderSource _Inner;
        std::filesystem::path _Taken;
    };

    MCHostedRelease release("lost-staged");
    const std::filesystem::path& game = release.Game.Path();
    int32_t robberies = 0;
    MCContentAtStart::MCStart start{.GameFolder = game,
                                    .RunningBuild = RunningBuild,
                                    .Content = release.Setup(),
                                    .Source = [&]() -> std::unique_ptr<MCContentStage::MCSource>
                                    { return std::make_unique<MCRobbedSource>(release, robberies-- > 0); },
                                    .Window = TestWindow(1, "first start lost file")};

    // Taken before it goes in, and QUIT: nothing is left waiting that could never go in.
    PrepareFirstStart(release);
    robberies = 1;
    {
        MCFirstStart::MCStartLog log;
        CHECK_EQ(MCContentAtStart::GetContentOnly(start), 1);
        const std::string text = log.Text();
        CHECK(text.find("data/changed.fit's staged copy is missing") != std::string::npos);
        CHECK(text.find("another copy of the game") == std::string::npos);
    }

    CHECK(MCContentUpdater::AwaitsInstall(*MakeDisk(), game));
    REQUIRE(!release.Armed());

    // The next start gets what's missing, and the game is in.
    CHECK_EQ(MCContentAtStart::GetContentOnly(start), 0);
    release.CheckIsRelease2();

    // TRY AGAIN gets it in the same start.
    PrepareFirstStart(release);
    robberies = 1;
    start.Window = TestWindow(0);
    CHECK_EQ(MCContentAtStart::GetContentOnly(start), 0);
    release.CheckIsRelease2();
    SDL_Quit();
}

TEST_CASE(
    "first start: a disk without room says how much of it the HD pack takes: the game goes in without it with just "
    "the rest free, and not with a byte less")
{
    MCHostedRelease release("hd-room");
    PrepareFirstStart(release);
    const auto install = [&](uint64_t free)
    {
        MCFolderSource source(release.Host.Path());
        MCTestDisk disk(free);
        return MCContentUpdater::Install(release.Setup(), disk, source, GoOn);
    };

    const auto withHd = install(0);
    REQUIRE(!withHd.has_value());
    REQUIRE(withHd.error().Kind == MCFailureKind::DiskFull);
    CHECK(withHd.error().HdBytes >= TerrainArchive().size());
    const uint64_t rest = withHd.error().BytesNeeded - withHd.error().HdBytes;
    REQUIRE(MCContentUpdater::Choose(*MakeDisk(), release.Game.Path(), WithoutHd).has_value());

    const auto less = install(rest - 1);
    REQUIRE(!less.has_value());
    CHECK_EQ(less.error().BytesShort, uint64_t{1});
    CHECK_EQ(less.error().HdBytes, uint64_t{0});
    CHECK(install(rest).has_value());
}

TEST_CASE_ISOLATED("first start: HD that doesn't fit the disk: PLAY WITHOUT HD, between TRY AGAIN and QUIT, gets the "
                   "game alone and leaves HD to choose later; with no room for the game itself, it isn't offered")
{
    if (!WindowsOpen())
    {
        return;
    }

    MCHostedRelease release("get-content-no-room");
    const std::filesystem::path& game = release.Game.Path();
    MakePastAnyDisk(release, "HD/terrain.hda");
    MCContentAtStart::MCStart start{.GameFolder = game,
                                    .RunningBuild = RunningBuild,
                                    .Content = release.Setup(),
                                    .Source = [&]() -> std::unique_ptr<MCContentStage::MCSource>
                                    { return std::make_unique<MCFolderSource>(release.Host.Path()); },
                                    .Window = TestWindow(2, "first start no room for hd")};

    // The setup's answers have HD, and the disk has room for the game alone. QUIT, the last of three, leaves it so.
    PrepareFirstStart(release);
    CHECK_EQ(MCContentAtStart::GetContentOnly(start), 1);
    CHECK(MCContentUpdater::AwaitsInstall(*MakeDisk(), game));

    // PLAY WITHOUT HD gets the game.
    start.Window = TestWindow(1);
    CHECK_EQ(MCContentAtStart::GetContentOnly(start), 0);
    CHECK(MCContentUpdater::Chosen(*MakeDisk(), game) == WithoutHd);
    CHECK(!MCContentUpdater::AwaitsInstall(*MakeDisk(), game));
    CHECK_EQ(Read(game / "data" / "changed.fit"), std::string("changed v2"));
    CHECK(!std::filesystem::exists(game / "HD"));

    // No room for the game either: the second button is QUIT, and the answers stay, HD with them.
    MakePastAnyDisk(release, "data/changed.fit");
    PrepareFirstStart(release);
    CHECK_EQ(MCContentAtStart::GetContentOnly(start), 1);
    CHECK(MCContentUpdater::Chosen(*MakeDisk(), game) == WithHd);
    CHECK(MCContentUpdater::AwaitsInstall(*MakeDisk(), game));
    SDL_Quit();
}

TEST_CASE_ISOLATED("first start: a host that answers nothing: --get-content's window gives up once the ride-out has "
                   "gone by, says the network isn't letting the game through over TRY AGAIN and QUIT, and QUIT ends "
                   "it")
{
    if (!WindowsOpen())
    {
        return;
    }

    MCHostedRelease release("get-content-silent");
    PrepareFirstStart(release);
    MCSilentHost silent;
    const MCContentAtStart::MCStart start{.GameFolder = release.Game.Path(),
                                          .RunningBuild = RunningBuild,
                                          .Content = release.Setup(),
                                          .Source = silent.Maker(),
                                          .Window = TestWindow(1, "first start unreachable")};
    const auto began = std::chrono::steady_clock::now();
    CHECK_EQ(MCContentAtStart::GetContentOnly(start), 1);
    const auto took = std::chrono::steady_clock::now() - began;
    CHECK(took >= MCSilentHost::Retries.RideOut);
    CHECK(took < MCSilentHost::Retries.RideOut + MCSilentHost::Step + MCSilentHost::Slack);
    CHECK(MCContentUpdater::AwaitsInstall(*MakeDisk(), release.Game.Path()));
    SDL_Quit();
}

TEST_CASE_ISOLATED("content at a start: the art a program installed alone came for isn't fetched before the game "
                   "opens; once it's open, its download starts by itself, at the machine's HD art size, and goes in at "
                   "the next start")
{
    if (!WindowsOpen())
    {
        return;
    }

    MCHostedRelease release("due-start");
    AddTwoX(release);
    release.Machine = SmallMachine;
    const std::filesystem::path& game = release.Game.Path();
    NoteRelease2Due(release);
    std::deque<MCFolderSource> made;
    const MCContentAtStart::MCStart start{.GameFolder = game,
                                          .RunningBuild = RunningBuild,
                                          .Content = release.Setup(),
                                          .Source = [&]() -> std::unique_ptr<MCContentStage::MCSource>
                                          {
                                              made.emplace_back(release.Host.Path());
                                              return std::make_unique<MCBorrowedSource>(made.back());
                                          },
                                          .Window = TestWindow(1)};

    // The start: nothing asked of the host and no window; the game opens on the files it has.
    auto record = MCInstalled::Read(game);
    REQUIRE(record.has_value());
    CHECK(MCContentAtStart::BeforeOpening(start, {}, std::nullopt, *record) == MCContentAtStart::MCOutcome::Play);
    CHECK(made.empty());
    CHECK_EQ(record->Release, uint64_t{1});
    CHECK(!release.Armed());
    CHECK(MCInstalled::ReadDue(*MakeDisk(), game).has_value());

    // Open, its check downloads the release unasked, the 2x art on this small machine; RESTART then.
    {
        MCUpdaterScope scope(release, false);
        MCUpdater::CheckAtStart();
        REQUIRE(FramesUntil([] { return Stage() == MCStage::Ready; }));
        CHECK(MCUpdater::Status().GoesIn == MCUpdater::MCGoesIn::NextStart);
        CHECK(release.Armed());
    }

    REQUIRE(MCContentSwap::Run(*MakeDisk(), game).Outcome == MCContentSwap::MCOutcome::Swapped);
    CHECK(InstalledSets(release) == WithHd2x);
    CHECK_EQ(Read(game / "HD" / "terrain.hda"), std::string(TerrainAt2x));
    CHECK_EQ(Read(game / "HD" / "palette.rgb"), std::string(Palette));
    CHECK(!MCInstalled::ReadDue(*MakeDisk(), game).has_value());

    // HD OPTIONS has both sizes to show, not one.
    const auto installed = MCInstalled::Read(game);
    REQUIRE(installed.has_value());
    CHECK_EQ(installed->SetBytes.at("hd2x"), uint64_t{TerrainAt2x.size() + Palette.size()});
    SDL_Quit();
}

TEST_CASE("recovery screen: its text wraps between words, a word too long within it; past 12 lines the step to take "
          "still shows whole")
{
    constexpr size_t Width = 10;
    CHECK((MCFirstStart::Wrapped("ONE TWO THREE", Width) == std::vector<std::string>{"ONE TWO", "THREE"}));
    CHECK((MCFirstStart::Wrapped("TENLETTERS FITS", Width) == std::vector<std::string>{"TENLETTERS", "FITS"}));
    CHECK((MCFirstStart::Wrapped("ELEVENLETTERS", Width) == std::vector<std::string>{"ELEVENLETT", "ERS"}));
    CHECK((MCFirstStart::Wrapped("A\n\nB", Width) == std::vector<std::string>{"A", "", "B"}));

    // A problem of 20 long words: it's cut short, and the step after it shows whole.
    std::string text;

    for (int word = 0; word < 20; ++word)
    {
        text += "ABCDEFGH ";
    }

    text += "\n\nCLOSE IT, THEN TRY AGAIN.";
    const std::vector<std::string> lines = MCFirstStart::Wrapped(text, Width);
    REQUIRE_EQ(lines.size(), size_t{12});
    CHECK_EQ(lines[7], std::string("ABCDEFG..."));
    CHECK_EQ(lines[8], std::string());
    CHECK_EQ(lines[9], std::string("CLOSE IT,"));
    CHECK_EQ(lines[10], std::string("THEN TRY"));
    CHECK_EQ(lines[11], std::string("AGAIN."));

    // A step too long to show whole is cut at the end, as any text.
    const std::vector<std::string> one = MCFirstStart::Wrapped(text.substr(0, 20 * 9), Width);
    REQUIRE_EQ(one.size(), size_t{12});
    CHECK_EQ(one.back(), std::string("ABCDEFG..."));

    // A question that asks for more lines has them.
    CHECK_EQ(MCFirstStart::Wrapped(text, Width, 24).size(), size_t{24});
}

TEST_CASE_ISOLATED(
    "first start: a question's buttons that don't fit a row go on in the next, where the mouse finds them; "
    "Linux's question of which copy to play shows whole")
{
    if (!WindowsOpen())
    {
        return;
    }

    // Six buttons: OTHER FOLDER... begins the second row, its middle 160 across and QUIT's 352, 168 down under a line of
    // text.
    constexpr std::array<std::string_view, 6> Buttons = {"1. MCX",   "2. MCX",          "3. MCX",
                                                         "DOWNLOAD", "OTHER FOLDER...", "QUIT"};
    constexpr float SecondRow = 168;
    const auto clicked = [&](float across)
    {
        PushClick(across, SecondRow);
        return MCFirstStart::Ask("MECHCOMMANDER GOLD", "ONE LINE.", Buttons, {.Hidden = true});
    };

    CHECK(clicked(160) == std::optional<size_t>(4));
    CHECK(clicked(352) == std::optional<size_t>(5));

    // The question itself, of four copies deep in Bottles' folders and of none, saved as shots with --shots.
    const std::filesystem::path bottles = "/home/player/.var/app/com.usebottles.bottles/data/bottles/bottles";
    std::vector<std::filesystem::path> found;

    for (const std::string_view bottle : {"MCG", "Expansion", "Mods", "Old"})
    {
        found.push_back(bottles / bottle / "drive_c/Program Files/MicroProse/MCX");
    }

    constexpr size_t MostLines = 24;
    MCFirstStart::MCWindowOptions window = TestWindow(4, "first start which copy");
    window.MostLines = MostLines;
    const std::filesystem::path install = "/home/player/.local/share/MechCommander Redux/MechCommander Gold";
    std::string shown;
    const MCGameFolder::MCAskOptions question{.OwnWindow =
                                                  [&](std::string_view text, std::span<const std::string_view> buttons)
                                              {
                                                  shown = text;
                                                  return MCFirstStart::Ask("MECHCOMMANDER GOLD", text, buttons, window);
                                              },
                                              .NoSystemWindows = true};
    const auto asked = MCGameFolder::Ask(found, install, question);
    REQUIRE(asked.has_value());
    CHECK(*asked == install);
    CHECK(MCFirstStart::Wrapped(shown, 36, 100).size() <= MostLines);

    window = TestWindow(2, "first start no copy");
    window.MostLines = MostLines;
    const auto none = MCGameFolder::Ask({}, install, question);
    REQUIRE(none.has_value());
    CHECK(none->empty());
    SDL_Quit();
}

TEST_CASE_ISOLATED("first start: a question whose window can't open is an error, one the player closes isn't")
{
    if (!WindowsOpen())
    {
        return;
    }

    constexpr std::array<std::string_view, 1> Buttons = {"QUIT"};
    const auto asked = [&]
    { return MCFirstStart::TryAsk("MECHCOMMANDER GOLD", "ONE LINE.", Buttons, {.Hidden = true}); };
    const MCGameFolder::MCAskOptions question{.OwnWindow = [&](std::string_view, std::span<const std::string_view>)
                                              { return asked(); },
                                              .NoSystemWindows = true};
    SDL_Event quit{};
    quit.type = SDL_EVENT_QUIT;
    REQUIRE(SDL_PushEvent(&quit));
    const auto closed = MCGameFolder::Ask({}, std::nullopt, question);
    REQUIRE(closed.has_value());
    CHECK(closed->empty());

    // A renderer the machine doesn't have, as SDL_RENDER_DRIVER may name.
    REQUIRE(SDL_SetHintWithPriority(SDL_HINT_RENDER_DRIVER, "none such", SDL_HINT_OVERRIDE));
    CHECK(!asked().has_value());
    CHECK(!MCFirstStart::Ask("MECHCOMMANDER GOLD", "ONE LINE.", Buttons, {.Hidden = true}).has_value());
    const auto failed = MCGameFolder::Ask({}, std::nullopt, question);
    REQUIRE(!failed.has_value());
    CHECK(failed.error().starts_with("Couldn't ask where MechCommander Gold is: its window can't open"));
    SDL_Quit();
}

namespace
{
    /// <summary>
    /// Linux's painted question as MCGameFolder::Ask puts it, of <paramref name="copies"/> copies deep in Bottles' folders
    /// (none: the game's files are needed), its line about choosing again Linux's on any system.
    /// </summary>
    struct MCPaintedQuestion
    {
        std::string Heading;
        std::string Text;
        std::vector<std::string> Words;

        explicit MCPaintedQuestion(size_t copies)
        {
            constexpr std::array<std::string_view, 4> Bottles = {"MCG", "Expansion with every fan campaign", "Mods",
                                                                 "Old"};
            const std::filesystem::path bottles = "/home/player/.var/app/com.usebottles.bottles/data/bottles/bottles";
            std::vector<std::filesystem::path> found;

            for (const std::string_view bottle : Bottles | std::views::take(copies))
            {
                found.push_back(bottles / bottle / "drive_c/Program Files/MicroProse/MechCommander Gold");
            }

            const auto keep = [this](std::string_view heading, std::string_view text,
                                     std::span<const std::string_view> buttons) -> std::optional<size_t>
            {
                Heading = heading;
                Text = text;
                Words.assign(buttons.begin(), buttons.end());
                return std::nullopt;
            };

            const std::filesystem::path install = "/home/player/.local/share/MechCommander Redux/MechCommander Gold";
            REQUIRE(MCGameFolder::Ask(found, install, {.Painted = keep, .NoSystemWindows = true}).has_value());

            if (!found.empty())
            {
                Text = std::format("{}\n\nTo choose again later, start MechCommander Redux HD with "
                                   "MCREDUX_CHOOSE_FOLDER=1 set.",
                                   std::string_view(Text).substr(0, Text.find("\n\n")));
            }
        }

        std::vector<std::string_view> Buttons() const { return {Words.begin(), Words.end()}; }
    };

    /// <summary>The scales a desktop may draw at: pixels a unit of the painted window.</summary>
    constexpr std::array<float, 4> PaintedScales = {1.0f, 1.25f, 1.5f, 2.0f};

    /// <summary>The painted look's windows for the tests, at <paramref name="scale"/> pixels a unit.</summary>
    MCFirstStart::MCWindowOptions PaintedWindow(std::optional<size_t> answer, float scale, std::string_view shot = {})
    {
        MCFirstStart::MCWindowOptions options =
            TestWindow(answer, shot.empty() ? std::string() : std::format("painted {} at {}", shot, scale));
        options.Painted = true;
        options.Scale = scale;
        return options;
    }

    /// <summary>A hidden window with the painted look on it, or none, the test skipped, where it can't open.</summary>
    struct MCPaintedLook
    {
        MCSdlHandle<SDL_Window> Window;
        MCSdlHandle<SDL_Renderer> Renderer;
        std::unique_ptr<MCFirstStartPainting> Look;

        explicit MCPaintedLook(float scale)
        {
            SDL_Window* window = nullptr;
            SDL_Renderer* renderer = nullptr;

            if (!SDL_CreateWindowAndRenderer("", MCFirstStartPainting::Width, MCFirstStartPainting::Height,
                                             SDL_WINDOW_HIDDEN | SDL_WINDOW_HIGH_PIXEL_DENSITY, &window, &renderer))
            {
                MCTest::ReportSkip(std::format("the window can't open: {}", SDL_GetError()));
                return;
            }

            Window.reset(window);
            Renderer.reset(renderer);
            auto made = MCFirstStartPainting::Make(*window, *renderer, true, scale);
            REQUIRE(made.has_value());
            Look = std::move(*made);
        }

        /// <summary>The window, in its points.</summary>
        SDL_FRect Whole() const
        {
            int width = 0;
            int height = 0;
            REQUIRE(SDL_GetWindowSize(Window.get(), &width, &height));
            return {0, 0, static_cast<float>(width), static_cast<float>(height)};
        }
    };

    /// <summary>Whether <paramref name="inner"/> is inside <paramref name="outer"/>, to a pixel's rounding.</summary>
    bool Inside(const SDL_FRect& inner, const SDL_FRect& outer)
    {
        constexpr float Rounding = 1.0f;
        return inner.x >= outer.x - Rounding && inner.y >= outer.y - Rounding &&
               inner.x + inner.w <= outer.x + outer.w + Rounding && inner.y + inner.h <= outer.y + outer.h + Rounding;
    }

    /// <summary>The colours a frame with the painting has at the least.</summary>
    constexpr size_t PaintedColours = 500;

    /// <summary>
    /// The colours <paramref name="shot"/> has, counted up to a few hundred: a blank window has one or two, the painting
    /// thousands.
    /// </summary>
    size_t ColoursIn(const std::filesystem::path& shot)
    {
        const MCSdlHandle<SDL_Surface> frame(SDL_LoadBMP(MCFileSystem::ToUtf8(shot).c_str()));
        REQUIRE(frame != nullptr);
        std::set<std::array<Uint8, 3>> colours;

        for (int y = 0; y < frame->h && colours.size() < PaintedColours; ++y)
        {
            for (int x = 0; x < frame->w; ++x)
            {
                std::array<Uint8, 3> colour{};
                SDL_ReadSurfacePixel(frame.get(), x, y, &colour[0], &colour[1], &colour[2], nullptr);
                colours.insert(colour);
            }
        }

        return colours.size();
    }
}

TEST_CASE_ISOLATED(
    "first start: the painted question keeps its words and buttons inside the window, none over another, "
    "with no copy found, one, two and the most, at any scale")
{
    if (!WindowsOpen())
    {
        return;
    }

    for (const float scale : PaintedScales)
    {
        for (const size_t copies : {0, 1, 2, 4})
        {
            const MCPaintedLook painted(scale);

            if (painted.Look == nullptr)
            {
                SDL_Quit();
                return;
            }

            const MCPaintedQuestion question(copies);
            const std::vector<std::string_view> words = question.Buttons();
            REQUIRE_EQ(words.size(), copies + 3);
            painted.Look->Ask(question.Text, words, MCFirstStart::MostLines);
            painted.Look->DrawQuestion(question.Heading, 0);

            const SDL_FRect whole = painted.Whole();
            const SDL_FRect heading = painted.Look->PlaceOf("heading");
            const SDL_FRect say = painted.Look->PlaceOf("say");
            const std::vector<SDL_FRect> buttons = painted.Look->Buttons();
            REQUIRE_EQ(buttons.size(), words.size());
            CHECK(Inside(heading, whole));
            CHECK(Inside(say, whole));
            CHECK(say.h > 0);
            CHECK(heading.y + heading.h <= say.y + 1);
            // The painting has its least height, in the window's points, to a pixel's rounding.
            CHECK(painted.Look->PlaceOf("foot").y + 1 >=
                  MCFirstStartPainting::LeastPainting * whole.w / MCFirstStartPainting::Width);

            for (size_t i = 0; i < buttons.size(); ++i)
            {
                CHECK(Inside(buttons[i], whole));
                CHECK(buttons[i].y >= say.y + say.h);
                CHECK(buttons[i].w > buttons[i].h);

                for (size_t j = 0; j < i; ++j)
                {
                    CHECK(!SDL_HasRectIntersectionFloat(&buttons[i], &buttons[j]));
                }
            }
        }
    }

    SDL_Quit();
}

TEST_CASE_ISOLATED("first start: the painted question shows folders whose names have braces")
{
    if (!WindowsOpen())
    {
        return;
    }

    const MCPaintedLook painted(1);

    if (painted.Look != nullptr)
    {
        constexpr std::array<std::string_view, 4> Words = {"1. Gold", "2. Gold}}", "3. {{Gold", "QUIT"};
        painted.Look->Ask("1. /games/Gold", Words, MCFirstStart::MostLines);
        const float line = painted.Look->PlaceOf("say").h;
        painted.Look->Ask("1. /games/Gold\n2. /games/Gold}}\n3. /games/{{Gold", Words, MCFirstStart::MostLines);
        painted.Look->DrawQuestion("WHICH COPY OF MECHCOMMANDER GOLD?", 0);
        const std::vector<SDL_FRect> buttons = painted.Look->Buttons();
        REQUIRE_EQ(buttons.size(), Words.size());
        // Each has all its words.
        CHECK(buttons[1].w > buttons[0].w);
        CHECK(buttons[2].w > buttons[0].w);
        CHECK(painted.Look->PlaceOf("say").h >= 3 * line);
    }

    SDL_Quit();
}

TEST_CASE_ISOLATED(
    "first start: the painted progress keeps its lines inside the window, one under another, at any scale")
{
    if (!WindowsOpen())
    {
        return;
    }

    for (const float scale : PaintedScales)
    {
        const MCPaintedLook painted(scale);

        if (painted.Look == nullptr)
        {
            SDL_Quit();
            return;
        }

        painted.Look->ShowProgress();

        // The longest line the amount's place has, then a download half way.
        for (const std::string amount : {"Checking what's already downloaded.", "3.2 GB of 6.5 GB"})
        {
            painted.Look->DrawProgress({.Heading = "GETTING THE GAME READY",
                                        .Amount = amount,
                                        .Under = "12.3 MB/S \xC2\xB7 ABOUT 8 MIN LEFT",
                                        .Share = 0.5f});
            const SDL_FRect whole = painted.Whole();
            const SDL_FRect heading = painted.Look->PlaceOf("heading");
            const SDL_FRect right = painted.Look->PlaceOf("amount");
            const SDL_FRect bar = painted.Look->PlaceOf("bar");
            const SDL_FRect done = painted.Look->PlaceOf("done");
            const SDL_FRect under = painted.Look->PlaceOf("under");

            for (const SDL_FRect& part : {heading, right, bar, under})
            {
                CHECK(Inside(part, whole));
            }

            CHECK(heading.x + heading.w <= right.x);
            CHECK(heading.y + heading.h <= bar.y);
            CHECK(bar.y + bar.h <= under.y);
            CHECK(Inside(done, bar));
            CHECK(std::abs(done.w - bar.w / 2) <= 1);
        }

        if (const std::filesystem::path shot = PaintedWindow(std::nullopt, scale, "progress with its speed").Shot;
            !shot.empty())
        {
            const MCSdlHandle<SDL_Surface> frame(SDL_RenderReadPixels(painted.Renderer.get(), nullptr));
            REQUIRE(frame != nullptr);
            CHECK(SDL_SaveBMP(frame.get(), MCFileSystem::ToUtf8(shot).c_str()));
        }
    }

    SDL_Quit();
}

TEST_CASE_ISOLATED(
    "first start: the painted question is answered by the keys and by a click, and closing it is no answer")
{
    if (!WindowsOpen())
    {
        return;
    }

    constexpr float Scale = 1.0f;
    const MCPaintedQuestion question(2);
    const std::vector<std::string_view> words = question.Buttons();
    std::vector<SDL_FRect> places;

    {
        const MCPaintedLook painted(Scale);

        if (painted.Look == nullptr)
        {
            SDL_Quit();
            return;
        }

        painted.Look->Ask(question.Text, words, MCFirstStart::MostLines);
        places = painted.Look->Buttons();

        // The menus' RmlUi is one per program, and held here: the question is asked in the plain look.
        CHECK(MCFirstStart::TryAsk(question.Heading, question.Text, words, PaintedWindow(1, Scale)).value() ==
              std::optional<size_t>(1));
    }

    const auto asked = [&]
    { return MCFirstStart::TryAsk(question.Heading, question.Text, words, PaintedWindow(std::nullopt, Scale)); };
    const auto pressed = [&](std::initializer_list<SDL_Keycode> keys)
    {
        std::ranges::for_each(keys, PushKey);
        return asked();
    };

    using MCAnswer = std::expected<std::optional<size_t>, std::string>;

    // At the screen's own scale, whatever it is.
    MCFirstStart::MCWindowOptions onScreen = PaintedWindow(0, Scale);
    onScreen.Scale.reset();
    CHECK(MCFirstStart::TryAsk(question.Heading, question.Text, words, onScreen) == MCAnswer(0));

    CHECK(pressed({SDLK_RETURN}) == MCAnswer(0));
    CHECK(pressed({SDLK_RIGHT, SDLK_RETURN}) == MCAnswer(1));
    CHECK(pressed({SDLK_LEFT, SDLK_RETURN}) == MCAnswer(words.size() - 1));
    CHECK(pressed({SDLK_ESCAPE}) == MCAnswer(words.size() - 1));

    for (size_t i = 0; i < places.size(); ++i)
    {
        PushClick(places[i].x + places[i].w / 2, places[i].y + places[i].h / 2);
        CHECK(asked() == MCAnswer(i));
    }

    SDL_Event quit{};
    quit.type = SDL_EVENT_QUIT;
    REQUIRE(SDL_PushEvent(&quit));
    CHECK(asked() == MCAnswer(std::nullopt));
    SDL_Quit();
}

TEST_CASE_ISOLATED(
    "first start: the painted window shows the question, the download and its failure one after another, "
    "the painting over each")
{
    if (!WindowsOpen())
    {
        return;
    }

    const MCScratchFolder scratch(Group, "painted window");

    for (const float scale : PaintedScales)
    {
        MCFirstStart::MCKeptWindow kept;
        // Each frame saved, for --shots where it's given.
        const auto window = [&](std::optional<size_t> answer, std::string_view shot)
        {
            MCFirstStart::MCWindowOptions options = PaintedWindow(answer, scale, shot);
            options.Kept = kept;

            if (options.Shot.empty())
            {
                options.Shot = scratch.Path() / std::format("{} at {}.bmp", shot, scale);
            }

            return options;
        };

        for (const size_t copies : {0, 2, 4})
        {
            const MCPaintedQuestion question(copies);
            const auto options = window(0, std::format("question of {}", copies));
            const auto asked = MCFirstStart::TryAsk(question.Heading, question.Text, question.Buttons(), options);

            if (!asked)
            {
                MCTest::ReportSkip(asked.error());
                SDL_Quit();
                return;
            }

            CHECK(*asked == std::optional<size_t>(0));
            CHECK(ColoursIn(options.Shot) >= PaintedColours);
        }

        constexpr std::string_view Heading = "GETTING THE GAME READY";
        constexpr uint64_t Whole = 6'500'000'000;

        for (const auto& [name, received, expected] :
             {std::tuple{"progress at the start", uint64_t{0}, uint64_t{0}}, {"progress half way", Whole / 2, Whole}})
        {
            const auto options = window(std::nullopt, name);
            const auto done = MCFirstStart::Run(
                Heading,
                [&](MCFirstStart::MCProgress& progress, std::stop_token) -> std::expected<void, MCFailure>
                {
                    progress.Set(received, expected);
                    return {};
                },
                options);
            REQUIRE(done.has_value());
            CHECK(*done);
            CHECK(ColoursIn(options.Shot) >= PaintedColours);
        }

        const MCFailure failure{.Kind = MCFailureKind::Unreachable, .Reason = "no connection"};
        const auto quitting = window(1, "failure, quit");
        const auto quit = MCFirstStart::RunAsking(
            Heading, [&](MCFirstStart::MCProgress&, std::stop_token) -> std::expected<void, MCFailure>
            { return std::unexpected(failure); }, quitting);
        REQUIRE(quit.has_value());
        CHECK(!*quit);
        CHECK(ColoursIn(quitting.Shot) >= PaintedColours);

        // As it first shows, TRY AGAIN lit.
        constexpr std::array<std::string_view, 2> Buttons = {MCFirstStart::TryAgainButton, MCFirstStart::QuitButton};
        const auto options = window(0, "failure");
        const std::string text = MCFirstStart::Said(MCFirstStart::ProblemSentence(failure), options);
        CHECK(MCFirstStart::TryAsk(MCFirstStart::ProblemHeading, text, Buttons, options).value() ==
              std::optional<size_t>(0));
        CHECK(ColoursIn(options.Shot) >= PaintedColours);
    }

    SDL_Quit();
}

TEST_CASE(
    "first start: the painted window asks first, in its own words; one that can't open leaves the question to the "
    "next")
{
    CHECK_EQ(MCFirstStart::Said("one thing. Another.", {}), std::string("ONE THING. ANOTHER."));
    CHECK_EQ(MCFirstStart::Said("one thing. Another.", {.Painted = true}), std::string("One thing.\nAnother."));

    const MCPaintedQuestion none(0);
    CHECK_EQ(none.Heading, std::string("THE GAME'S FILES ARE NEEDED"));
    CHECK_EQ(none.Text, std::string("Download them, or choose the folder MechCommander Gold is in."));
    CHECK((none.Words == std::vector<std::string>{"DOWNLOAD", "CHOOSE FOLDER...", "QUIT"}));

    const MCPaintedQuestion two(2);
    CHECK_EQ(two.Heading, std::string("WHICH COPY OF MECHCOMMANDER GOLD?"));
    CHECK(two.Text.starts_with("1. /home/player/"));
    CHECK_EQ(two.Words.size(), size_t{5});

    // Its window can't open, nor a message box: the plain window asks, in the message box's words.
    std::string plain;
    const std::filesystem::path install = "/home/player/.local/share/MechCommander Redux/MechCommander Gold";
    const auto asked =
        MCGameFolder::Ask({}, install,
                          {.Painted = [](std::string_view, std::string_view, std::span<const std::string_view>)
                           { return std::expected<std::optional<size_t>, std::string>(std::unexpect, "no window"); },
                           .OwnWindow =
                               [&](std::string_view text, std::span<const std::string_view>)
                           {
                               plain = text;
                               return std::optional<size_t>(0);
                           },
                           .NoSystemWindows = true});
    REQUIRE(asked.has_value());
    CHECK(*asked == install);
    CHECK(plain.starts_with("MechCommander Redux plays your copy of MechCommander Gold"));
}

TEST_CASE_ISOLATED("recovery screen: the question wraps its text over its buttons; Enter, the arrows, Escape and the "
                   "mouse press them")
{
    if (!SDL_Init(SDL_INIT_VIDEO | SDL_INIT_EVENTS))
    {
        MCTest::ReportSkip(std::format("no video: {}", SDL_GetError()));
        return;
    }

    constexpr std::string_view Heading = "THE UPDATE STOPPED PARTWAY.";
    constexpr std::string_view Text =
        "HD/TERRAIN.HDA'S STAGED COPY IS MISSING OR THE WRONG SIZE; THEN HD/TAKEN/OUT.HDA CAN'T BE PUT BACK.\n\nCLOSE "
        "ANY PROGRAM USING THE GAME'S FOLDER, THEN TRY AGAIN. REPAIR DOWNLOADS ANY FILE THAT'S WRONG OR MISSING.";
    constexpr std::array<std::string_view, 3> Buttons = {"TRY AGAIN", "REPAIR", "QUIT"};

    // REPAIR lit, saved as a shot with --shots.
    MCFirstStart::MCWindowOptions options{.Hidden = true, .Answer = 1};

    if (const std::optional<std::string_view> shots = MCTest::Option("shots"))
    {
        options.Shot = MCFileSystem::FromUtf8(*shots) / "recovery screen.bmp";
    }

    const std::optional<size_t> shown = MCFirstStart::Ask(Heading, Text, Buttons, options);

    if (!shown)
    {
        MCTest::ReportSkip("the window can't open");
        SDL_Quit();
        return;
    }

    CHECK_EQ(*shown, size_t{1});

    const auto pressed = [&](std::initializer_list<SDL_Keycode> keys)
    {
        std::ranges::for_each(keys, PushKey);
        return MCFirstStart::Ask(Heading, Text, Buttons, {.Hidden = true});
    };

    CHECK(pressed({SDLK_RETURN}) == std::optional<size_t>(0));
    CHECK(pressed({SDLK_RIGHT, SDLK_RETURN}) == std::optional<size_t>(1));
    CHECK(pressed({SDLK_LEFT, SDLK_RETURN}) == std::optional<size_t>(2));
    CHECK(pressed({SDLK_ESCAPE}) == std::optional<size_t>(2));

    // Enter held from before the window opened repeats, which isn't a press.
    SDL_Event held{};
    held.type = SDL_EVENT_KEY_DOWN;
    held.key.key = SDLK_RETURN;
    held.key.down = true;
    held.key.repeat = true;
    REQUIRE(SDL_PushEvent(&held));
    CHECK(pressed({SDLK_ESCAPE}) == std::optional<size_t>(2));

    // The mouse, in the window's points: one line of text puts the buttons' middles 120 down, REPAIR's 272 across and
    // QUIT's 392. A click is a press and a release on one button.
    const auto clicked = [&](std::initializer_list<std::pair<float, float>> downUp, std::string_view text)
    {
        bool down = true;

        for (const auto& [x, y] : downUp)
        {
            SDL_Event event{};
            event.type = down ? SDL_EVENT_MOUSE_BUTTON_DOWN : SDL_EVENT_MOUSE_BUTTON_UP;
            event.button.button = SDL_BUTTON_LEFT;
            event.button.down = down;
            event.button.x = x;
            event.button.y = y;
            REQUIRE(SDL_PushEvent(&event));
            down = !down;
        }

        return MCFirstStart::Ask(Heading, text, Buttons, {.Hidden = true});
    };

    constexpr float ButtonsMiddle = 120;
    constexpr float RepairMiddle = 272;
    constexpr float QuitMiddle = 392;
    CHECK(clicked({{RepairMiddle, ButtonsMiddle}, {RepairMiddle, ButtonsMiddle}}, "ONE LINE.") ==
          std::optional<size_t>(1));
    CHECK(clicked({{RepairMiddle, ButtonsMiddle},
                   {QuitMiddle, ButtonsMiddle},
                   {QuitMiddle, ButtonsMiddle},
                   {QuitMiddle, ButtonsMiddle}},
                  "ONE LINE.") == std::optional<size_t>(2));

    // Closed: no answer.
    SDL_Event quit{};
    quit.type = SDL_EVENT_QUIT;
    REQUIRE(SDL_PushEvent(&quit));
    CHECK(!MCFirstStart::Ask(Heading, Text, Buttons, {.Hidden = true}).has_value());
    SDL_Quit();
}

namespace
{
    /// <summary>Runs a few frames, as a player's screen would between inputs.</summary>
    void ScreenFrames()
    {
        constexpr int32_t frames = 3;

        for (int32_t frame = 0; frame < frames; frame++)
        {
            MCTestGame::RunFrame(1.0f / 15.0f);
        }
    }

    /// <summary>Preferences' rows of the HD pack (a button) and HD ART SIZE (a switch).</summary>
    const std::string HdPackRow = "hd-pack";
    const std::string HdArtSizeRow = "hd-art-size";

    /// <summary>The line under the name of Preferences' row of setting <paramref name="id"/> (why it's held, when it is).</summary>
    std::string Line(const MCPrefsScreen& prefs, const std::string& id)
    {
        return MCRemadeTest::Words(prefs, "line-" + id);
    }

    /// <summary>Whether Preferences' row of setting <paramref name="id"/> is held (greyed, its line saying why).</summary>
    bool Held(const MCPrefsScreen& prefs, const std::string& id)
    {
        const Rml::Element* row = MCRemadeTest::Find(prefs, "row-" + id);
        REQUIRE(row != nullptr);
        return row->IsClassSet("held");
    }

    /// <summary>The HD pack's button's word; empty when it shows none.</summary>
    std::string HdPackButton(const MCPrefsScreen& prefs)
    {
        return MCRemadeTest::Visible(prefs, HdPackRow) ? MCRemadeTest::Words(prefs, HdPackRow) : std::string();
    }

    /// <summary>
    /// Preferences' HD section open from the main menu, once the main menu's check at the start found nothing newer
    /// (until then the HD pack is held for it).
    /// </summary>
    std::shared_ptr<MCPrefsScreen> OpenHdOptions()
    {
        std::shared_ptr<MCPrefsScreen> prefs = MCRemadeTest::OpenPreferences(MCSettingsModel::MCSection::Hd);
        REQUIRE(prefs != nullptr);
        REQUIRE(MCRemadeTest::Find(*prefs, HdPackRow) != nullptr);
        CHECK(Held(*prefs, HdPackRow));
        CHECK_EQ(Line(*prefs, HdPackRow), "Looking for an update.");
        REQUIRE(FramesUntilIdle());
        ScreenFrames();
        CHECK(!Held(*prefs, HdPackRow));
        return prefs;
    }

    /// <summary>The question asked over Preferences, which must show saying <paramref name="heading"/>, answered: its act or CANCEL.</summary>
    void Answer(std::string_view heading, bool act)
    {
        const std::shared_ptr<MCQuestionWindow> question = MCRemadeTest::OnTop<MCQuestionWindow>();
        REQUIRE(question != nullptr);
        CHECK_EQ(MCRemadeTest::Words(*question, "heading"), heading);
        REQUIRE(MCRemadeTest::Press(*question, act ? "yes" : "no"));
        ScreenFrames();
        CHECK(MCRemadeTest::OnTop<MCQuestionWindow>() == nullptr);
    }

    /// <summary>Runs the game's frames until the HD pack's change is <paramref name="stage"/>.</summary>
    bool ScreenFramesUntil(MCStage stage)
    {
        return FramesUntil(
            [&]
            {
                MCTestGame::RunFrame(1.0f / 15.0f);
                return MCUpdater::HdPack().Stage == stage;
            });
    }
}

TEST_CASE_ISOLATED("game: HD OPTIONS' HD PACK button gets HD with its size shown, then RESTART puts it in")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    MCHostedRelease release("hd-options-get");
    UpdateToRelease2(release);
    ChangeSets(release, WithoutHd);
    MCUpdaterScope scope(release, false);
    REQUIRE(MCTestGame::StartLogistics());
    const std::shared_ptr<MCPrefsScreen> prefs = OpenHdOptions();
    CHECK_EQ(Line(*prefs, HdPackRow), std::format("{} to download.", MCUpdateWork::SizeText(TerrainArchive().size())));
    CHECK_EQ(HdPackButton(*prefs), "Get");
    CHECK(Held(*prefs, HdArtSizeRow));
    CHECK_EQ(Line(*prefs, HdArtSizeRow), "Get the HD pack first.");

    // GET downloads it at once, while the game goes on; RESTART then. This release's HD art has one size.
    REQUIRE(MCRemadeTest::Press(*prefs, HdPackRow));
    ScreenFrames();
    CHECK(MCUpdater::HdPack().Chosen);
    CHECK_EQ(Line(*prefs, HdArtSizeRow), "This release has one size of HD art.");
    REQUIRE(ScreenFramesUntil(MCStage::Ready));
    ScreenFrames();
    CHECK(release.Armed());
    CHECK_EQ(Line(*prefs, HdPackRow), "Downloaded. Restart the game to see it.");
    REQUIRE_EQ(HdPackButton(*prefs), "Restart");
    REQUIRE(MCRemadeTest::Press(*prefs, HdPackRow));
    ScreenFrames();
    CHECK_EQ(*scope.Quits, 1);
    CHECK(MCUpdater::RestartWanted());
}

TEST_CASE_ISOLATED("game: HD OPTIONS' HD ART SIZE shows the machine's pick until the player picks, in HD PACK's "
                   "button's column; 2X asks first, saying its size, then downloads as GET's change does")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    MCHostedRelease release("hd-options-art-size");
    AddTwoX(release);
    release.Machine = BigMachine;
    UpdateToRelease2(release);
    MCUpdaterScope scope(release, false);
    REQUIRE(MCTestGame::StartLogistics());
    const std::shared_ptr<MCPrefsScreen> prefs = OpenHdOptions();
    CHECK(!Held(*prefs, HdArtSizeRow));
    CHECK_EQ(MCRemadeTest::ChosenWords(*prefs, HdArtSizeRow), "Full");
    const std::string full = MCUpdateWork::SizeText(TerrainArchive().size() + Palette.size());
    const std::string twoX = MCUpdateWork::SizeText(TerrainAt2x.size() + Palette.size());
    CHECK_EQ(Line(*prefs, HdArtSizeRow),
             std::format("Picked for this computer. Full {}, 2x {} and half the memory.", full, twoX));

    // The HD pack's REMOVE and the size's switch end in one column.
    CHECK_EQ(HdPackButton(*prefs), "Remove");
    const auto rightOf = [&prefs](const std::string& id)
    {
        Rml::Element* control = MCRemadeTest::Find(*prefs, id);
        REQUIRE(control != nullptr);
        return control->GetAbsoluteOffset(Rml::BoxArea::Border).x + control->GetBox().GetSize(Rml::BoxArea::Border).x;
    };

    CHECK_EQ(std::lround(rightOf(HdPackRow)), std::lround(rightOf(HdArtSizeRow)));

    // A click on 2X asks first, saying how much it downloads: CANCEL keeps the full art.
    const std::string asked = std::format("Download the 2x HD art ({})?", twoX);
    REQUIRE(MCRemadeTest::ClickChoice(*prefs, HdArtSizeRow, 1));
    Answer(asked, false);
    CHECK(!MCUpdater::HdPack().TwoXChosen);
    CHECK(!MCUpdater::Working());
    CHECK_EQ(MCRemadeTest::ChosenWords(*prefs, HdArtSizeRow), "Full");

    // DOWNLOAD: 2X, the player's pick, downloaded while the game goes on; RESTART then.
    REQUIRE(MCRemadeTest::ClickChoice(*prefs, HdArtSizeRow, 1));
    Answer(asked, true);
    CHECK(MCUpdater::HdPack().TwoXChosen);
    CHECK(MCUpdater::HdPack().PlayerPicked);
    CHECK_EQ(MCRemadeTest::ChosenWords(*prefs, HdArtSizeRow), "2x");
    CHECK_EQ(Line(*prefs, HdArtSizeRow), std::format("Full {}, 2x {} and half the memory.", full, twoX));
    REQUIRE(ScreenFramesUntil(MCStage::Ready));
    ScreenFrames();
    CHECK(release.Armed());
    CHECK_EQ(Line(*prefs, HdPackRow), "Downloaded. Restart the game to see it.");
    CHECK_EQ(HdPackButton(*prefs), "Restart");
    const std::optional<MCContentUpdater::MCChoice> choice = MCContentUpdater::Choice(*MakeDisk(), release.Game.Path());
    REQUIRE(choice.has_value());
    CHECK(choice->Picked == MCContentUpdater::MCPicked::Player);
}

/// <summary>
/// A change of the HD art that fails says so in a player's words, with the button that tries again: it showed the
/// failure's own text, a file's path cut off at the panel's edge (the 2X art of an unpublished build, 20 Nov playtest).
/// </summary>
TEST_CASE_ISOLATED("game: HD OPTIONS says a failed HD art download in a player's words, GET trying again")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    MCHostedRelease release("hd-options-art-size-failed");
    AddTwoX(release);
    release.Machine = BigMachine;
    UpdateToRelease2(release);
    MCUpdaterScope scope(release, false);
    REQUIRE(MCTestGame::StartLogistics());
    const std::shared_ptr<MCPrefsScreen> prefs = OpenHdOptions();

    // The 2X art's archive gone from the release's host, as a build's not yet published: 2X, asked and taken, fails.
    std::error_code error;
    REQUIRE(std::filesystem::remove(release.Host.Path() / "hd2x-2.zip", error));
    REQUIRE(MCRemadeTest::ClickChoice(*prefs, HdArtSizeRow, 1));
    Answer(std::format("Download the 2x HD art ({})?", MCUpdateWork::SizeText(TerrainAt2x.size() + Palette.size())),
           true);
    REQUIRE(ScreenFramesUntil(MCStage::Failed));
    ScreenFrames();
    CHECK_EQ(Line(*prefs, HdPackRow), "The download failed. Please try again.");
    CHECK_EQ(HdPackButton(*prefs), "Get");
}

/// <summary>
/// GET of an HD pack the disk has no room for says the room it needs, with GET to try again, and its art's size can
/// still be picked: the 2x art may fit.
/// </summary>
TEST_CASE_ISOLATED("game: HD OPTIONS says the room the HD pack needs when it doesn't fit, and the 2x art can be got "
                   "instead")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    MCHostedRelease release("hd-options-no-room");
    AddTwoX(release);
    MakePastAnyDisk(release, "HD/terrain.hda");
    release.Machine = BigMachine;
    UpdateWithoutHd(release);
    MCUpdaterScope scope(release, false);
    REQUIRE(MCTestGame::StartLogistics());
    const std::shared_ptr<MCPrefsScreen> prefs = OpenHdOptions();
    REQUIRE(MCRemadeTest::Press(*prefs, HdPackRow));
    REQUIRE(ScreenFramesUntil(MCStage::Failed));
    ScreenFrames();
    const std::string line = Line(*prefs, HdPackRow);
    CHECK(line.starts_with("The download failed: it needs "));
    CHECK(line.ends_with(" free."));
    CHECK_EQ(HdPackButton(*prefs), "Get");

    CHECK(!Held(*prefs, HdArtSizeRow));
    REQUIRE(MCRemadeTest::ClickChoice(*prefs, HdArtSizeRow, 1));
    Answer(std::format("Download the 2x HD art ({})?", MCUpdateWork::SizeText(TerrainAt2x.size() + Palette.size())),
           true);
    REQUIRE(ScreenFramesUntil(MCStage::Ready));
    const std::optional<MCContentUpdater::MCChoice> choice = MCContentUpdater::Choice(*MakeDisk(), release.Game.Path());
    REQUIRE(choice.has_value());
    CHECK(choice->Sets == WithHd2x);
    CHECK(choice->Picked == MCContentUpdater::MCPicked::Player);
}

/// <summary>
/// HD that a start couldn't put in, another copy of the game running from the folder (one left out of sight in another
/// Wine prefix: the fork's issue 5), says so, with RESTART to try again: it said the download failed, and GET failed
/// again, the change being ready already.
/// </summary>
TEST_CASE_ISOLATED("game: HD OPTIONS says another copy of the game kept HD out at the start, RESTART trying again")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    MCHostedRelease release("hd-options-copy-running");
    UpdateToRelease2(release);
    ChangeSets(release, WithoutHd);

    {
        MCUpdaterScope scope(release, false);
        MCUpdater::ChooseHd(true);
        REQUIRE(FramesUntil([] { return MCUpdater::HdPack().Stage == MCStage::Ready; }));
    }

    MCUpdater::NoteCopyRunningAtStart();
    MCUpdaterScope scope(release, false);
    REQUIRE(MCTestGame::StartLogistics());
    const std::shared_ptr<MCPrefsScreen> prefs = OpenHdOptions();
    REQUIRE(ScreenFramesUntil(MCStage::Ready));
    ScreenFrames();
    CHECK(release.Armed());
    CHECK_EQ(Line(*prefs, HdPackRow), "Another copy of the game is running. Close it, then restart.");
    CHECK_EQ(HdPackButton(*prefs), "Restart");
}

TEST_CASE_ISOLATED("game: HD OPTIONS' REMOVE asks first, then RESTART takes HD out")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    MCHostedRelease release("hd-options-remove");
    UpdateToRelease2(release);
    MCUpdaterScope scope(release, false);
    REQUIRE(MCTestGame::StartLogistics());
    const std::shared_ptr<MCPrefsScreen> prefs = OpenHdOptions();
    CHECK_EQ(Line(*prefs, HdPackRow), std::format("{}, installed.", MCUpdateWork::SizeText(TerrainArchive().size())));
    REQUIRE_EQ(HdPackButton(*prefs), "Remove");

    // Asked first: CANCEL keeps it.
    REQUIRE(MCRemadeTest::Press(*prefs, HdPackRow));
    Answer("Remove the HD pack?", false);
    CHECK(MCUpdater::HdPack().Chosen);
    CHECK(!MCUpdater::Working());

    // REMOVE: it goes at the restart.
    REQUIRE(MCRemadeTest::Press(*prefs, HdPackRow));
    Answer("Remove the HD pack?", true);
    CHECK(!MCUpdater::HdPack().Chosen);
    REQUIRE(ScreenFramesUntil(MCStage::Ready));
    ScreenFrames();
    CHECK_EQ(Line(*prefs, HdPackRow), "Restart the game to remove it.");
    CHECK_EQ(HdPackButton(*prefs), "Restart");
}

namespace
{
    /// <summary>The words of the first change the remade UPDATE's notes list; empty without one.</summary>
    std::string FirstNote(const MCUpdateScreen& update)
    {
        Rml::Element* list = MCRemadeTest::Find(update, "note-list");
        REQUIRE(list != nullptr);
        Rml::ElementList notes;
        list->GetElementsByClassName(notes, "note");

        if (notes.empty() || notes.front()->GetNumChildren() == 0)
        {
            return {};
        }

        const Rml::Element* words = notes.front()->GetChild(notes.front()->GetNumChildren() - 1);
        return Rml::StringUtilities::DecodeRml(words->GetInnerRML());
    }
}

TEST_CASE_ISOLATED("game: the art a program installed alone came for shows its download from its first bytes: the main "
                   "menu's foot says it beside UPDATE, and UPDATE's page what's in of the whole with the version and "
                   "notes, no INSTALL or SKIP; then RESTART")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    MCHostedRelease release("due-page");
    NoteRelease2Due(release);
    const auto stall = std::make_shared<MCGate>();
    MCUpdaterScope scope(release, false, [host = release.Host.Path(), stall]
                         { return std::make_unique<MCStallingSource>(host, stall); });
    REQUIRE(MCTestGame::StartLogistics());
    const uint64_t inHand =
        std::filesystem::file_size(release.Host.Path() / "patches" / "terrain-1-2.hdiff") + uint64_t{SendBytes};
    REQUIRE(FramesUntil(
        [&]
        {
            MCTestGame::RunFrame(1.0f / 15.0f);
            return stall->Reached && MCUpdater::Status().Received == inHand;
        }));
    REQUIRE(MCTestGame::FinishChanges());
    ScreenFrames();

    // The main menu's foot says it, UPDATE lit beside it from its first bytes (SPEC-install-and-updates.md's Forced
    // art), a bare "Update" (the art alone names no release to update to); its page shows the download under way,
    // nothing to answer.
    REQUIRE(MCMainMenuScreens::MainOnTop());
    CHECK(MCRemadeTest::Visible(MCTestGuest::Panel(MCMainPanel::Main), "art"));
    REQUIRE(MCRemadeTest::Visible(MCTestGuest::Panel(MCMainPanel::Main), "update"));
    MCTestGuest::ClickOn(MCMainPanel::Main, "update");
    REQUIRE(MCTestGame::FinishChanges());
    const std::shared_ptr<MCUpdateScreen> update = MCRemadeTest::OnTop<MCUpdateScreen>();
    REQUIRE(update != nullptr);
    ScreenFrames();
    CHECK_EQ(MCRemadeTest::Words(*update, "status"),
             std::format("Downloading: {} of {}.", MCUpdateWork::SizeText(inHand),
                         MCUpdateWork::SizeText(UpdateBytes(release))));
    CHECK_EQ(MCUpdater::Status().Version, std::format("{} ({})", ReleaseVersion, RunningBuild));
    CHECK_EQ(MCRemadeTest::Words(*update, "version"), std::format("Version {}", ReleaseVersion));
    CHECK_EQ(FirstNote(*update), std::string(ReleaseNotes));
    CHECK(!MCRemadeTest::Visible(*update, "act"));
    CHECK(!(MCRemadeTest::Visible(*update, "second") && MCRemadeTest::Words(*update, "second") == "Skip"));

    // In and checked: RESTART.
    stall->Open = true;
    REQUIRE(FramesUntil(
        [&]
        {
            MCTestGame::RunFrame(1.0f / 15.0f);
            return Stage() == MCStage::Ready;
        }));
    ScreenFrames();
    CHECK(release.Armed());
    CHECK_EQ(MCRemadeTest::Words(*update, "status"),
             std::format("Version {} is in. Restart to play it.", ReleaseVersion));
    CHECK(MCRemadeTest::Visible(*update, "act"));
    CHECK_EQ(MCRemadeTest::Words(*update, "act"), "Restart");
}

namespace
{
    /// <summary>
    /// What the remade main menu's foot and a lobby's room's line say of the new HD art a program installed alone came
    /// for: what's in of the whole, then that it's in.
    /// </summary>
    constexpr std::string_view FootArtDownloading = "HD art: {}";
    constexpr std::string_view FootArtIn = "New HD art is in";

    /// <summary>The foot's UPDATE for that art alone: it names no release.</summary>
    constexpr std::string_view FootBareUpdate = "Update";

    /// <summary>The notice at a mission's briefing or in a match's room: while that art downloads, then once it's in.</summary>
    constexpr std::string_view DueArtDownloadingNotice =
        "The new HD art is still downloading. Until you restart with it, the game shows the old art.";
    constexpr std::string_view DueArtReadyNotice =
        "The new HD art is ready. Until you restart with it, the game shows the old art.";
    /// <summary>The notice once that art's download is stopped (STOP), as the main menu's foot says.</summary>
    constexpr std::string_view DueArtStoppedNotice =
        "The new HD art's download is stopped. Until it's in and you restart, the game shows the old art.";
    constexpr std::string_view FootArtStopped = "HD art stopped at {}";

    /// <summary>Release 9's full HD art as a download's whole: the widest figures the line writes.</summary>
    constexpr uint64_t ReleaseNineHdBytes = 7'400'000'000;

    /// <summary>The ports the rooms' tests host their lobby games on, each its own: they run at once.</summary>
    constexpr uint16_t DueRoomPort = 29839;
    constexpr uint16_t ByHandRoomPort = 29885;
    constexpr uint16_t ByHandClassicRoomPort = 29887;

    /// <summary>Runs the game's frames, and the updater's with them, until <paramref name="done"/>; false if it never is.</summary>
    bool GameFramesUntil(const std::function<bool()>& done)
    {
        return FramesUntil(
            [&]
            {
                MCTestGame::RunFrame(1.0f / 15.0f);
                return done();
            });
    }

    /// <summary>Two seconds of the game's frames: a screen change's wipe settles.</summary>
    void SettleScreen()
    {
        constexpr int32_t frames = 30;

        for (int32_t frame = 0; frame < frames; frame++)
        {
            MCTestGame::RunFrame(1.0f / 15.0f);
        }
    }

    /// <summary>The release's files, its zip's download stalled from its first bytes until <paramref name="stall"/> opens.</summary>
    MCUpdater::MCSourceMaker StallAt(const MCHostedRelease& release, const std::shared_ptr<MCGate>& stall)
    {
        return [host = release.Host.Path(), stall] { return std::make_unique<MCStallingSource>(host, stall); };
    }

    /// <summary>What's in when the download stalls (<see cref="StallAt"/>): the terrain's patch and the zip's first bytes.</summary>
    uint64_t StalledBytes(const MCHostedRelease& release)
    {
        return std::filesystem::file_size(release.Host.Path() / "patches" / "terrain-1-2.hdiff") + uint64_t{SendBytes};
    }

    /// <summary>The remade main menu's foot's <paramref name="id"/> (version, art, restart, update): its words while it shows, else none.</summary>
    std::string FootWords(const char* id)
    {
        const MCMainMenuScreen& main = MCTestGuest::Panel(MCMainPanel::Main);
        return MCRemadeTest::Visible(main, id) ? MCRemadeTest::Words(main, id) : std::string();
    }

    /// <summary>
    /// Whether the foot's art line could say <paramref name="words"/> beside what else the foot shows: the version line
    /// gives up the room it has past its words.
    /// </summary>
    bool FootFits(std::string_view words)
    {
        const MCMainMenuScreen& main = MCTestGuest::Panel(MCMainPanel::Main);
        Rml::Element* art = MCTestGuest::ElementOf(main, "art");
        Rml::Element* version = MCTestGuest::ElementOf(main, "version");
        REQUIRE(art != nullptr);
        REQUIRE(version != nullptr);
        const int wider = Rml::ElementUtilities::GetStringWidth(art, std::string(words)) -
                          Rml::ElementUtilities::GetStringWidth(art, MCRemadeTest::Words(main, "art"));
        const float spare =
            version->GetBox().GetSize(Rml::BoxArea::Content).x -
            static_cast<float>(Rml::ElementUtilities::GetStringWidth(version, MCRemadeTest::Words(main, "version")));
        return static_cast<float>(wider) <= spare;
    }

    /// <summary>
    /// The menus' screen on top, <paramref name="screen"/> (main_menu, room), laid out with nothing spilling or cut and
    /// every text over the floor at the frames' windows, as tests/RemadeDialogTests.cpp checks a dialog (with
    /// <c>--shots</c> each saved as <c>&lt;screen&gt;_&lt;name&gt;_WxH</c>).
    /// </summary>
    void CheckLaidOutAtFrames(std::string_view screen, std::string_view name)
    {
        const MCRmlLayer& layer = MCMenusPictures::GameMenus().Menus();
        MCDisplay& display = *MCInput::Display();

        for (const MCMenusPictures::MCWindowSize& window : MCMenusPictures::FrameWindows)
        {
            REQUIRE(MCMenusPictures::SetWindowPixels(display, window.Width, window.Height));
            ScreenFrames();
            const std::string where = std::format("{} {} at {}x{}: ", screen, name, window.Width, window.Height);
            CHECK_EQ(where + MCRmlChecks::BoxProblems(layer.Context()) +
                         MCRmlChecks::Illegible(layer.Context(), layer.Unit()),
                     where);
            MCScreenInput::SaveWindowShot(std::format("{}_{}_{}x{}", screen, name, window.Width, window.Height));
        }
    }

    /// <summary>The main menu laid out at the frames' windows (<see cref="CheckLaidOutAtFrames"/>).</summary>
    void CheckFootLaidOut(std::string_view name)
    {
        CheckLaidOutAtFrames("main_menu", name);
    }

    /// <summary>
    /// Whether the room's update line could say <paramref name="words"/>: the room's foot gives it the room between LEAVE
    /// and what stands right of it (the space before the line).
    /// </summary>
    bool RoomLineFits(const MCRoomScreen& room, std::string_view words)
    {
        Rml::Element* line = MCTestGuest::ElementOf(room, "update");
        REQUIRE(line != nullptr);
        Rml::Element* space = line->GetPreviousSibling();
        REQUIRE(space != nullptr);
        const int wider = Rml::ElementUtilities::GetStringWidth(line, std::string(words)) -
                          Rml::ElementUtilities::GetStringWidth(line, room.Seen().UpdateLine);
        return static_cast<float>(wider) <= space->GetBox().GetSize(Rml::BoxArea::Content).x;
    }
}

TEST_CASE_ISOLATED("game: while the new HD art a program installed alone came for downloads, the remade main menu's "
                   "foot says how much of it is in, beside the version line, with a bare UPDATE (it names no release) "
                   "opening UPDATE's page")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    MCHostedRelease release("due-foot");
    NoteRelease2Due(release);
    const auto stall = std::make_shared<MCGate>();
    MCUpdaterScope scope(release, false, StallAt(release, stall));
    REQUIRE(MCTestGame::StartLogistics());
    const uint64_t inHand = StalledBytes(release);
    REQUIRE(GameFramesUntil([&] { return stall->Reached && MCUpdater::Status().Received == inHand; }));
    REQUIRE(MCTestGame::FinishChanges());
    ScreenFrames();
    REQUIRE(MCMainMenuScreens::MainOnTop());
    CHECK(MCUpdater::DueArtAlone());

    // What's in of the whole, in the whole's unit, UPDATE lit beside it; release 9's whole fits there too.
    CHECK_EQ(FootWords("version"), std::format("Redux HD {}", ReleaseOf(RunningShown)));
    CHECK_EQ(FootWords("art"), std::format(FootArtDownloading, MCUpdateWork::CountText(inHand, UpdateBytes(release))));
    CHECK_EQ(FootWords("restart"), "");
    CHECK_EQ(FootWords("update"), FootBareUpdate);
    CHECK(FootFits(std::format(FootArtDownloading, MCUpdateWork::CountText(ReleaseNineHdBytes, ReleaseNineHdBytes))));
    CheckFootLaidOut("art_downloading");

    // UPDATE opens its page: the download's meter and STOP.
    MCTestGuest::ClickOn(MCMainPanel::Main, "update");
    REQUIRE(MCTestGame::FinishChanges());
    const std::shared_ptr<MCUpdateScreen> page = MCRemadeTest::OnTop<MCUpdateScreen>();
    REQUIRE(page != nullptr);
    CHECK(MCRemadeTest::Visible(*page, "meter"));
    CHECK_EQ(MCRemadeTest::Words(*page, "second"), "Stop");
    stall->Open = true;
}

TEST_CASE_ISOLATED("game: once the download of the new HD art a program installed alone came for failed, the remade "
                   "main menu's foot shows the bare UPDATE alone, its page saying why with RETRY")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    // Every download cut off, as a lost connection does.
    MCHostedRelease release("due-foot-failed");
    NoteRelease2Due(release);
    MCUpdaterScope scope(release, false, [host = release.Host.Path()] { return std::make_unique<MCCutSource>(host); });
    REQUIRE(MCTestGame::StartLogistics());
    REQUIRE(GameFramesUntil([] { return Stage() == MCStage::Failed; }));
    REQUIRE(MCTestGame::FinishChanges());
    ScreenFrames();
    REQUIRE(MCMainMenuScreens::MainOnTop());
    CHECK(MCUpdater::DueArtAlone());

    CHECK_EQ(FootWords("version"), std::format("Redux HD {}", ReleaseOf(RunningShown)));
    CHECK_EQ(FootWords("art"), "");
    CHECK_EQ(FootWords("restart"), "");
    CHECK_EQ(FootWords("update"), FootBareUpdate);
    CheckFootLaidOut("art_failed");

    MCTestGuest::ClickOn(MCMainPanel::Main, "update");
    REQUIRE(MCTestGame::FinishChanges());
    const std::shared_ptr<MCUpdateScreen> page = MCRemadeTest::OnTop<MCUpdateScreen>();
    REQUIRE(page != nullptr);
    CHECK(MCRemadeTest::Words(*page, "status").starts_with("The update failed: "));
    CHECK_EQ(MCRemadeTest::Words(*page, "act"), "Retry");
}

TEST_CASE_ISOLATED("game: once the new HD art a program installed alone came for is in, the remade main menu's foot "
                   "says so with RESTART, which starts the game again with it, the next start skipping the intro")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    MCHostedRelease release("due-foot-in");
    NoteRelease2Due(release);
    MCUpdaterScope scope(release, false);
    REQUIRE(MCTestGame::StartLogistics());
    REQUIRE(GameFramesUntil([] { return Stage() == MCStage::Ready; }));
    REQUIRE(MCTestGame::FinishChanges());
    ScreenFrames();
    REQUIRE(MCMainMenuScreens::MainOnTop());
    CHECK(release.Armed());

    CHECK_EQ(FootWords("version"), std::format("Redux HD {}", ReleaseOf(RunningShown)));
    CHECK_EQ(FootWords("art"), FootArtIn);
    CHECK_EQ(FootWords("restart"), "Restart");
    CHECK_EQ(FootWords("update"), "");
    CheckFootLaidOut("art_in");

    // RESTART: the update goes in as the game quits and starts again, its next start skipping the intro.
    MCTestGuest::ClickOn(MCMainPanel::Main, "restart");
    ScreenFrames();
    CHECK(Stage() == MCStage::Installing);
    CHECK_EQ(*scope.Quits, 1);
    CHECK(MCUpdater::RestartWanted());
    CHECK(MCIntroNote::TakeAtStart(MCTestGame::UserFolder(), MCRejoinNote::Now()));
    CHECK_EQ(FootWords("art"), FootArtIn);
    CHECK_EQ(FootWords("restart"), "");
}

TEST_CASE_ISOLATED("game: with a release due besides the new HD art a program installed alone came for, the remade "
                   "main menu's foot keeps that release's UPDATE beside the art's line, downloading and in; RESTART is "
                   "then UPDATE's page's")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    // Release 3 out, past release 2 whose art is due: it brings the art, and is a release of its own.
    MCHostedRelease release("due-foot-later");
    NoteRelease2Due(release);
    release.Publish(2, 3, RunningBuild);
    const auto stall = std::make_shared<MCGate>();
    MCUpdaterScope scope(release, false, StallAt(release, stall));
    REQUIRE(MCTestGame::StartLogistics());
    const uint64_t inHand = StalledBytes(release);
    REQUIRE(GameFramesUntil([&] { return stall->Reached && MCUpdater::Status().Received == inHand; }));
    REQUIRE(MCTestGame::FinishChanges());
    ScreenFrames();
    REQUIRE(MCMainMenuScreens::MainOnTop());
    CHECK(MCUpdater::DueArt());
    CHECK(!MCUpdater::DueArtAlone());

    const std::string update = std::format("Update to {}", ReleaseVersion);
    CHECK_EQ(FootWords("art"), std::format(FootArtDownloading, MCUpdateWork::CountText(inHand, UpdateBytes(release))));
    CHECK_EQ(FootWords("restart"), "");
    CHECK_EQ(FootWords("update"), update);
    CHECK(FootFits(std::format(FootArtDownloading, MCUpdateWork::CountText(ReleaseNineHdBytes, ReleaseNineHdBytes))));
    CheckFootLaidOut("art_downloading_release");

    // In: the art's line, the release's UPDATE still beside it; the foot has no room for RESTART too (the version line,
    // the art's line, RESTART and UPDATE run past it at every window), so RESTART is UPDATE's page's, putting the
    // release and the art in together.
    stall->Open = true;
    REQUIRE(GameFramesUntil([] { return Stage() == MCStage::Ready; }));
    ScreenFrames();
    CHECK_EQ(FootWords("version"), std::format("Redux HD {}", ReleaseOf(RunningShown)));
    CHECK_EQ(FootWords("art"), FootArtIn);
    CHECK_EQ(FootWords("restart"), "");
    CHECK_EQ(FootWords("update"), update);
    CheckFootLaidOut("art_in_release");

    // UPDATE opens the release's page, with its RESTART.
    MCTestGuest::ClickOn(MCMainPanel::Main, "update");
    REQUIRE(MCTestGame::FinishChanges());
    const std::shared_ptr<MCUpdateScreen> page = MCRemadeTest::OnTop<MCUpdateScreen>();
    REQUIRE(page != nullptr);
    CHECK_EQ(MCRemadeTest::Words(*page, "act"), "Restart");
}

namespace
{
    /// <summary>The browser stood in for: the pages asked for, and whether they open.</summary>
    class MCFakeBrowser
    {
    public:
        MCFakeBrowser()
        {
            SetPageOpener(
                [this](const std::string& address)
                {
                    Asked.push_back(address);
                    return Opens;
                });
        }

        ~MCFakeBrowser() { SetPageOpener(nullptr); }
        MCFakeBrowser(const MCFakeBrowser&) = delete;
        MCFakeBrowser& operator=(const MCFakeBrowser&) = delete;

        std::vector<std::string> Asked;
        bool Opens = false;
    };

    /// <summary>
    /// --shots saves the screen on top, <paramref name="screen"/>, at a player's full HD window; then the game's own.
    /// </summary>
    void SaveFullHd(std::string_view screen, std::string_view name)
    {
        constexpr MCMenusPictures::MCWindowSize FullHd = {1920, 1080};
        MCMenusPictures::MenusDrawnAt(FullHd, std::format("{}_{}_{}x{}", screen, name, FullHd.Width, FullHd.Height));
        ScreenFrames();
    }

    /// <summary>
    /// The screen on top as <see cref="CheckLaidOutAtFrames"/> checks it, and at every window the players' reports name;
    /// --shots saves it at full HD too.
    /// </summary>
    void CheckLaidOutForPlayers(std::string_view screen, std::string_view name)
    {
        CheckLaidOutAtFrames(screen, name);
        CHECK_EQ(MCMenusPictures::MenusProblems(), "");
        SaveFullHd(screen, name);
    }

    /// <summary>The main menu's UPDATE clicked, and its page.</summary>
    std::shared_ptr<MCUpdateScreen> OpenUpdatePage()
    {
        MCTestGuest::ClickOn(MCMainPanel::Main, "update");
        REQUIRE(MCTestGame::FinishChanges());
        std::shared_ptr<MCUpdateScreen> page = MCRemadeTest::OnTop<MCUpdateScreen>();
        REQUIRE(page != nullptr);
        return page;
    }

    /// <summary>The main menu up with the update found.</summary>
    void StartWithUpdateFound()
    {
        REQUIRE(MCTestGame::StartLogistics());
        REQUIRE(GameFramesUntil([] { return Stage() == MCStage::Found; }));
        REQUIRE(MCTestGame::FinishChanges());
        ScreenFrames();
        REQUIRE(MCMainMenuScreens::MainOnTop());
    }
}

TEST_CASE_ISOLATED(
    "game: a version whose program this copy can't install: the main menu says it's out, and UPDATE opens "
    "its download's page in the browser, or gives the address when that doesn't open; SKIP puts it away")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    MCHostedRelease release("by-hand-page");
    release.Publish(1, 2, NewerBuild);
    MCFakeBrowser browser;
    MCUpdaterScope scope(release, false);
    StartWithUpdateFound();
    CHECK_EQ(FootWords("version"), std::format("Redux HD {}", ReleaseOf(RunningShown)));
    CHECK_EQ(FootWords("update"), std::format("Version {} is out", ReleaseVersion));
    CheckLaidOutForPlayers("main_menu", "by_hand");

    // UPDATE: nothing to install, its page to open.
    const std::shared_ptr<MCUpdateScreen> page = OpenUpdatePage();
    constexpr std::string_view ByHand =
        "A newer version is out. This copy can't install it, so download it in your browser.";
    CHECK_EQ(MCRemadeTest::Words(*page, "version"), std::format("Version {}", ReleaseVersion));
    CHECK_EQ(MCRemadeTest::Words(*page, "status"), std::string(ByHand));
    CHECK_EQ(MCRemadeTest::Words(*page, "act"), "Download in browser");
    CHECK_EQ(MCRemadeTest::Words(*page, "second"), "Skip");
    CHECK(!MCRemadeTest::Visible(*page, "size-fact"));
    CHECK(!MCRemadeTest::Visible(*page, "meter"));
    CheckLaidOutForPlayers("update", "by_hand");

    // The browser doesn't open: the address, to type.
    REQUIRE(MCRemadeTest::Press(*page, "act"));
    CHECK((browser.Asked == std::vector{std::string(MCReleaseHosts::DownloadPage)}));
    ScreenFrames();
    CHECK_EQ(MCRemadeTest::Words(*page, "status"),
             "The page didn't open. Go to github.com/mazzarin/\nMechCommanderReduxHD/releases.");
    CheckLaidOutForPlayers("update", "page_shut");

    // It does: the page once a press, and the first line again.
    browser.Opens = true;
    REQUIRE(MCRemadeTest::Press(*page, "act"));
    ScreenFrames();
    CHECK_EQ(browser.Asked.size(), size_t{2});
    CHECK_EQ(MCRemadeTest::Words(*page, "status"), std::string(ByHand));
    CHECK(Stage() == MCStage::Found);

    // SKIP: the main menu, with nothing out.
    REQUIRE(MCRemadeTest::Press(*page, "second"));
    REQUIRE(MCTestGame::FinishChanges());
    ScreenFrames();
    REQUIRE(MCMainMenuScreens::MainOnTop());
    CHECK_EQ(FootWords("update"), "");
    CHECK_EQ(browser.Asked.size(), size_t{2});
}

TEST_CASE_ISOLATED("game: a version to download in the browser that no copy may stay below has no SKIP on its page")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    MCHostedRelease release("by-hand-required-page");
    release.Publish(1, 2, NewerBuild, false, RequiredRelease2);
    MCFakeBrowser browser;
    MCUpdaterScope scope(release, false);
    StartWithUpdateFound();
    const std::shared_ptr<MCUpdateScreen> page = OpenUpdatePage();
    CHECK_EQ(MCRemadeTest::Words(*page, "act"), "Download in browser");
    CHECK(!MCRemadeTest::Visible(*page, "second"));
    CheckLaidOutForPlayers("update", "by_hand_required");
}

TEST_CASE_ISOLATED("game: the main menu's version line, a fan campaign's long name in it, is cut short of UPDATE")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    MCHostedRelease release("by-hand-campaign");
    release.Publish(1, 2, NewerBuild);
    MCUpdaterScope scope(release, false);
    StartWithUpdateFound();
    Rml::Element* version = MCTestGuest::ElementOf(MCTestGuest::Panel(MCMainPanel::Main), "version");
    REQUIRE(version != nullptr);
    version->SetInnerRML("Redux HD 0.2.1 · Xenocide &amp; Bengal Lancers Reloaded");
    CheckLaidOutForPlayers("main_menu", "by_hand_campaign");
}

TEST_CASE_ISOLATED(
    "game: a game picked on INTERNET that needs a newer version isn't promised by an update of game files "
    "alone: the page says they're in, and RESTART only restarts")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    // Release 2's files, for someone's own newer build.
    MCHostedRelease release("files-no-join");
    release.Build = NewerBuild;
    MCUpdaterScope scope(release, true);
    StartWithUpdateFound();
    CHECK_EQ(FootWords("update"), "Update");
    MCLobbyUpdate::JoinAfterUpdate(
        MCLobbyUpdate::MCJoinAfter{.Code = "W8ZE", .Name = "Next version", .PlayerName = "Commander"});
    const std::shared_ptr<MCUpdateScreen> page = OpenUpdatePage();
    CheckLaidOutForPlayers("update", "files_out");
    MCUpdater::Answer(MCAnswer::Install);
    REQUIRE(GameFramesUntil([] { return Stage() == MCStage::Ready; }));
    ScreenFrames();
    CHECK(MCUpdater::Status().Brings == MCUpdater::MCBrings::Files);
    CheckLaidOutForPlayers("update", "files_in");
    CHECK_EQ(MCRemadeTest::Words(*page, "status").contains("Next version"), false);
    REQUIRE(MCRemadeTest::Press(*page, "act"));
    CHECK_EQ(*scope.Quits, 1);
    CHECK(!MCRejoinNote::TakeAtStart(MCTestGame::UserFolder(), NewerBuild, MCRejoinNote::Now()).has_value());
    CHECK(MCIntroNote::TakeAtStart(MCTestGame::UserFolder(), MCRejoinNote::Now()));
    MCLobbyUpdate::JoinAfterUpdate(std::nullopt);
}

namespace
{
    /// <summary>The lobby's room in <paramref name="style"/>, its line saying a version to download by hand is out.</summary>
    void RoomSaysByHand(MCInterfaceStyle style)
    {
        const bool classic = style == MCInterfaceStyle::Classic;
        MCHostedRelease release(classic ? "by-hand-room-classic" : "by-hand-room");
        release.Publish(1, 2, NewerBuild);
        MCUpdaterScope scope(release, false);
        MCTestGame::BootOptions.MenusStyle = style;
        REQUIRE(MCTestGame::StartLobby(
            std::format("-host -port {} -player BOB", classic ? ByHandClassicRoomPort : ByHandRoomPort)));
        REQUIRE(GameFramesUntil([] { return Stage() == MCStage::Found; }));
        ScreenFrames();
        REQUIRE(MCMenuScreens::Top() == MCMenuScreens::Room());
        const MCGuiHandle<MCRoomScreen> room = RoomScreen();
        REQUIRE(room);

        if (!classic)
        {
            CHECK_EQ(room->Seen().UpdateLine, std::format("Version {} is out", ReleaseVersion));
            CheckLaidOutForPlayers("room", "by_hand");
            return;
        }

        REQUIRE(room->Classic().has_value());
        CHECK(MCRemadeTest::Words(*room, "update").contains(std::format(">VERSION {} IS OUT<", ReleaseVersion)));
        CHECK_EQ(MCTestGame::ClassicProblems(MCMenusPictures::GameMenus().Menus().Context()), "");
        SaveFullHd("room", "by_hand_classic");
    }
}

TEST_CASE_ISOLATED("game: a match's room's line says a version to download by hand is out")
{
    if (MCTestGame::Available())
    {
        RoomSaysByHand(MCInterfaceStyle::Modern);
    }
}

TEST_CASE_ISOLATED("game: CLASSIC's room's line says a version to download by hand is out")
{
    if (MCTestGame::Available())
    {
        RoomSaysByHand(MCInterfaceStyle::Classic);
    }
}

TEST_CASE_ISOLATED("game: a mission's briefing says once a run, the new HD art a program installed alone came for in "
                   "and waiting for its restart, that the game shows the old art until then")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    MCHostedRelease release("due-briefing");
    NoteRelease2Due(release);
    MCUpdaterScope scope(release, false);
    REQUIRE(MCTestGame::StartLogistics());
    REQUIRE(GameFramesUntil([] { return Stage() == MCStage::Ready; }));
    SettleScreen();
    MCMenuDialog& dialog = *GlobalLog()->Message;

    // Not on the main menu, whose line says it.
    CHECK(!dialog.IsShowing());

    // The campaign's first briefing, as its mission starts: the notice.
    NewCampaign();
    SettleScreen();
    REQUIRE(MCMenuScreens::CampaignOn(MCMenuScreens::MCCampaignPage::Briefing));
    REQUIRE(dialog.IsShowing());
    CHECK_EQ(dialog.Text, std::string(DueArtReadyNotice));
    MCScreenInput::SaveShot("art due notice 0 briefing", MCScreenInput::ScreenHash());
    // Its OK: the remade briefing shows it as a remade dialog (MCReusableDialog::SayOverRemade), which Enter answers.
    MCScreenInput::RealKey(SDL_SCANCODE_RETURN);
    SettleScreen();
    CHECK(!dialog.IsShowing());

    // Once a run: the briefing shown again from the main menu, it doesn't show again.
    GlobalLog()->SetUpMainScreen();
    SettleScreen();
    ReturnToGame();
    SettleScreen();
    REQUIRE(MCMenuScreens::CampaignOn(MCMenuScreens::MCCampaignPage::Briefing));
    CHECK(!dialog.IsShowing());
}

/// <summary>
/// The new HD art's download stopped at the main menu (UPDATE's STOP), a mission's briefing's notice says it's stopped,
/// as the main menu's foot does, not that it's still downloading (STOP keeps the download's stage).
/// </summary>
TEST_CASE_ISOLATED("game: after STOP, a mission's briefing says the new HD art's download is stopped, as the main "
                   "menu's foot does")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    MCHostedRelease release("due-stopped");
    NoteRelease2Due(release);
    const auto stall = std::make_shared<MCGate>();
    MCUpdaterScope scope(release, false, StallAt(release, stall));
    REQUIRE(MCTestGame::StartLogistics());
    const uint64_t inHand = StalledBytes(release);
    REQUIRE(GameFramesUntil([&] { return stall->Reached && MCUpdater::Status().Received == inHand; }));
    REQUIRE(MCUpdater::CanStopDownload());
    MCUpdater::StopDownload();
    stall->Open = true;
    SettleScreen();
    REQUIRE(MCUpdater::DownloadStopped());
    CHECK_EQ(FootWords("art"),
             std::format(FootArtStopped, MCUpdateWork::CountText(MCUpdater::Status().Received, UpdateBytes(release))));
    MCMenuDialog& dialog = *GlobalLog()->Message;
    CHECK(!dialog.IsShowing());

    NewCampaign();
    SettleScreen();
    REQUIRE(MCMenuScreens::CampaignOn(MCMenuScreens::MCCampaignPage::Briefing));
    REQUIRE(dialog.IsShowing());
    CHECK_EQ(dialog.Text, std::string(DueArtStoppedNotice));
    MCScreenInput::RealKey(SDL_SCANCODE_RETURN);
    SettleScreen();
    CHECK(!dialog.IsShowing());
}

TEST_CASE_ISOLATED("game: a match's room says once, as the player hosts it, that the game shows the old HD art while "
                   "the new art a program installed alone came for downloads; the notice closes as the match begins; "
                   "the room's line says the main menu's foot's words")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    MCHostedRelease release("due-room");
    NoteRelease2Due(release);
    const auto stall = std::make_shared<MCGate>();
    MCUpdaterScope scope(release, false, StallAt(release, stall));
    REQUIRE(MCTestGame::StartLobby(std::format("-host -port {} -player BOB", DueRoomPort)));
    const uint64_t inHand = StalledBytes(release);
    REQUIRE(GameFramesUntil([&] { return stall->Reached && MCUpdater::Status().Received == inHand; }));
    ScreenFrames();
    MCMenuDialog& dialog = *GlobalLog()->Message;
    REQUIRE(MCMenuScreens::Top() == MCMenuScreens::Room());
    REQUIRE(dialog.IsShowing());
    CHECK_EQ(dialog.Text, std::string(DueArtDownloadingNotice));

    // The room's own line says it too, in the main menu's foot's words, release 9's whole fitting the room's foot.
    const MCGuiHandle<MCRoomScreen> room = RoomScreen();
    REQUIRE(room);
    CHECK_EQ(room->Seen().UpdateLine,
             std::format(FootArtDownloading, MCUpdateWork::CountText(inHand, UpdateBytes(release))));
    CHECK(RoomLineFits(
        *room, std::format(FootArtDownloading, MCUpdateWork::CountText(ReleaseNineHdBytes, ReleaseNineHdBytes))));
    CheckLaidOutAtFrames("room", "art_downloading");
    MCScreenInput::SaveShot("art due notice 1 room", MCScreenInput::ScreenHash());

    // The match begins: the notice closes by itself, holding nothing up, and isn't shown again.
    MultiPlayer()->InLogistics = true;
    ScreenFrames();
    CHECK(!dialog.IsShowing());
    MultiPlayer()->InLogistics = false;
    ScreenFrames();
    CHECK(!dialog.IsShowing());

    // In: the room's line says so, as the foot does.
    stall->Open = true;
    REQUIRE(GameFramesUntil([] { return Stage() == MCStage::Ready; }));
    ScreenFrames();
    CHECK_EQ(room->Seen().UpdateLine, FootArtIn);
    CheckLaidOutAtFrames("room", "art_in");
}

TEST_CASE_ISOLATED("game: a copy with no release due says nothing of new HD art: the main menu's line names the "
                   "version found and downloading, and a mission's briefing shows no notice")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    MCHostedRelease release("due-none");
    const auto stall = std::make_shared<MCGate>();
    MCUpdaterScope scope(release, false, StallAt(release, stall));
    REQUIRE(MCTestGame::StartLogistics());
    REQUIRE(GameFramesUntil([] { return Stage() == MCStage::Found; }));
    ScreenFrames();
    CHECK_EQ(UpdateLineText(), std::format("VERSION {} ({}) IS OUT", ReleaseVersion, RunningBuild));

    // INSTALL: the player's download, named by its version.
    MCUpdater::Answer(MCAnswer::Install);
    REQUIRE(GameFramesUntil([&] { return stall->Reached.load(); }));
    ScreenFrames();
    CHECK(Stage() == MCStage::Downloading);
    CHECK_EQ(UpdateLineText(), std::format("DOWNLOADING VERSION {} ({})", ReleaseVersion, RunningBuild));

    NewCampaign();
    SettleScreen();
    REQUIRE(MCMenuScreens::CampaignOn(MCMenuScreens::MCCampaignPage::Briefing));
    CHECK(!GlobalLog()->Message->IsShowing());
}

TEST_CASE("updater: the files a program went in without, with no HD in them (the player took it out, or the release "
          "changes none), are no new HD art: the line names the version downloading, then in")
{
    for (const bool hd : {false, true})
    {
        MCHostedRelease release(hd ? "due-same-hd" : "due-without-hd");
        const std::filesystem::path& game = release.Game.Path();
        NoteRelease2Due(release);

        if (hd)
        {
            Write(game / "HD" / "terrain.hda", Text(MCFilePatchFixture::PatchNew()));
        }
        else
        {
            REQUIRE(
                MCContentUpdater::Choose(*MakeDisk(), game, WithoutHd, MCContentUpdater::MCPicked::Player).has_value());
        }

        std::vector<std::string> lines;
        MCUpdaterScope scope(release, false);
        MCUpdater::SetListener([&] { lines.push_back(UpdateLineText()); });
        MCUpdater::CheckAtStart();
        const bool ready = FramesUntil([] { return Stage() == MCStage::Ready; });
        MCUpdater::SetListener(nullptr);
        REQUIRE(ready);
        CHECK(std::ranges::find(lines, std::format("DOWNLOADING VERSION {} ({})", ReleaseVersion, RunningBuild)) !=
              lines.end());
        CHECK(std::ranges::none_of(lines, [](const std::string& line) { return line.starts_with("NEW HD ART"); }));
        CHECK_EQ(UpdateLineText(), std::format("VERSION {} ({}) IS IN", ReleaseVersion, RunningBuild));
    }
}

namespace
{
    // Port-only (Redux HD's fan campaigns, SPEC-campaigns.md): a package's sets got (GET), stopped, removed and updated.

    constexpr std::string_view Dh42 = "dh42";
    constexpr std::string_view Prom = "prom";

    /// <summary>The sets with HD and dh42 got.</summary>
    const MCContentUpdater::MCSets WithDh42 = {"campaign:dh42", "campaign:dh42:hd", "game", "hd"};

    /// <summary>
    /// <paramref name="list"/> with the package <paramref name="id"/> at <paramref name="version"/> in place of any
    /// earlier one, as the release script lists it: its files and its HD each in a zip of their own, hosted at
    /// <paramref name="release"/>'s host; each file's bytes say its version.
    /// </summary>
    MCContentList::MCList WithPackage(const MCHostedRelease& release, MCContentList::MCList list, std::string_view id,
                                      std::string_view version)
    {
        const std::string folder = std::format("Campaigns/{}/", id);
        const std::string zips = std::format("campaign-{}-", id);
        std::erase_if(list.Files, [&](const MCContentList::MCFile& file) { return file.Path.starts_with(folder); });
        std::erase_if(list.Zips, [&](const MCContentList::MCZip& zip) { return zip.Name.starts_with(zips); });
        std::erase_if(list.Packages, [&](const MCContentList::MCPackage& package) { return package.Id == id; });

        const auto add = [&](const std::vector<std::pair<std::string, std::string>>& files, const std::string& set,
                             std::string_view kind)
        {
            const std::string name = std::format("{}{}{}.zip", zips, kind, version);
            const std::string zip = StoredZip(files);
            Write(release.Host.Path() / name, zip);
            list.Zips.push_back({name, zip.size(), MCSha256::Of(zip)});

            for (const auto& [path, bytes] : files)
            {
                list.Files.push_back(
                    {.Path = path, .Set = set, .Size = bytes.size(), .Sha256 = MCSha256::Of(bytes), .Zip = name});
            }
        };

        add({{folder + "campaign.json", std::format(R"({{"id": "{}", "version": "{}"}})", id, version)},
             {folder + "missions/m01.fit", std::format("{} mission one, {}", id, version)}},
            MCContentList::CampaignSet(id), "");
        add({{folder + "HD/briefing.hda", std::format("{} briefing art, {}", id, version)}},
            MCContentList::CampaignHdSet(id), "hd-");
        list.Packages.push_back(
            {.Id = std::string(id),
             .Version = std::string(version),
             .Name = std::format("Package {}", id),
             .Campaigns = {
                 {.Slot = "original", .Name = std::format("Campaign {}", id), .Authors = {"A fan"}, .Missions = 1}}});
        return list;
    }

    /// <summary>
    /// <paramref name="list"/> with the fan campaigns' shared HD at <paramref name="version"/> (its art in a zip of its
    /// own, hosted at <paramref name="release"/>'s host), and the packages <paramref name="needing"/> it marked so.
    /// </summary>
    MCContentList::MCList WithSharedHd(const MCHostedRelease& release, MCContentList::MCList list,
                                       std::string_view version, const std::vector<std::string_view>& needing)
    {
        constexpr std::string_view Path = "Campaigns/HD/maps/briefing.hda";
        const std::string name = std::format("campaigns-hd-{}.zip", version);
        const std::string art = std::format("shared map art, {}", version);
        std::erase_if(list.Files,
                      [](const MCContentList::MCFile& file) { return file.Set == MCContentList::CampaignsHdSet; });
        std::erase_if(list.Zips, [](const MCContentList::MCZip& zip) { return zip.Name.starts_with("campaigns-hd-"); });
        const std::string zip = StoredZip({{std::string(Path), art}});
        Write(release.Host.Path() / name, zip);
        list.Zips.push_back({name, zip.size(), MCSha256::Of(zip)});
        list.Files.push_back({.Path = std::string(Path),
                              .Set = std::string(MCContentList::CampaignsHdSet),
                              .Size = art.size(),
                              .Sha256 = MCSha256::Of(art),
                              .Zip = name});

        for (MCContentList::MCPackage& package : list.Packages)
        {
            package.SharedHd = std::ranges::find(needing, package.Id) != needing.end();
        }

        return list;
    }

    /// <summary>Release 2 hosted with the packages dh42 and prom, and the copy brought to it (neither got).</summary>
    void ToReleaseWithPackages(MCHostedRelease& release)
    {
        release.SetList(WithPackage(release, WithPackage(release, release.List, Dh42, "v1"), Prom, "v1"));
        UpdateToRelease2(release);
    }

    /// <summary>The package <paramref name="id"/>'s row as CAMPAIGNS shows it (REQUIREs it listed).</summary>
    MCUpdater::MCCampaignPackage Row(std::string_view id)
    {
        for (const MCUpdater::MCCampaignPackage& package : MCUpdater::CampaignPackages())
        {
            if (package.Id == id)
            {
                return package;
            }
        }

        FAIL("the package isn't listed");
        return {};
    }

    /// <summary>
    /// The game folder's files and folders but the update folder's and those in <c>Campaigns/</c>: the install's own,
    /// which a package's change never touches.
    /// </summary>
    std::map<std::string, std::string> InstallOwn(const std::filesystem::path& game)
    {
        std::map<std::string, std::string> contents = FolderContents(game);
        std::erase_if(contents, [](const auto& entry)
                      { return entry.first.starts_with("Redux update") || entry.first.starts_with("Campaigns"); });
        return contents;
    }

    /// <summary>The bytes <paramref name="release"/>'s list gives the package <paramref name="id"/>, its HD with it.</summary>
    uint64_t PackageBytes(const MCHostedRelease& release, std::string_view id)
    {
        const auto bytes = MCContentList::SetBytes(release.List);
        return bytes.at(MCContentList::CampaignSet(id)) + bytes.at(MCContentList::CampaignHdSet(id));
    }

    /// <summary>The fan campaign <paramref name="id"/> plays (MCFileSystem's campaign roots) for the scope's length.</summary>
    class MCCampaignPlays
    {
    public:
        MCCampaignPlays(const MCHostedRelease& release, std::string_view id)
        {
            MCFileSystem::SetCampaignRoots(release.Game.Path() / "Campaigns" / MCFileSystem::FromUtf8(id),
                                           release.User.Path() / "Campaigns" / MCFileSystem::FromUtf8(id));
        }

        ~MCCampaignPlays() { MCFileSystem::SetCampaignRoots({}, {}); }

        MCCampaignPlays(const MCCampaignPlays&) = delete;
        MCCampaignPlays& operator=(const MCCampaignPlays&) = delete;
    };
}

TEST_CASE("content updater: a package chosen comes by its own change, never with an update; an update keeps those the "
          "copy has, their HD with HD; a game before packages plans the sets kept as they are")
{
    MCHostedRelease release("campaign-wanted");
    const std::filesystem::path& game = release.Game.Path();
    ToReleaseWithPackages(release);
    const std::unique_ptr<MCUpdateDisk> disk = MakeDisk();
    const auto record = [&]
    {
        const auto read = MCInstalled::Read(game);
        REQUIRE(read.has_value());
        return *read;
    };

    CHECK(record().Packages == release.List.Packages);
    REQUIRE(MCContentUpdater::Choose(*disk, game, {"game", "hd", "campaign:dh42"}).has_value());
    CHECK(MCContentUpdater::Wanted(release.Setup(), *disk, record()) == WithDh42);
    CHECK(MCContentUpdater::Wanted(release.Setup(), *disk, record(), MCContentUpdater::MCFor::Downloading) == WithHd);
    REQUIRE(MCContentUpdater::Choose(*disk, game, {"game", "campaign:dh42", "campaign:dh42:hd"}).has_value());
    const MCContentUpdater::MCSets withoutHd = {"campaign:dh42", "game"};
    CHECK(MCContentUpdater::Wanted(release.Setup(), *disk, record()) == withoutHd);

    ChangeSets(release, WithDh42);
    CHECK(InstalledSets(release) == WithDh42);
    CHECK(MCContentUpdater::Wanted(release.Setup(), *disk, record(), MCContentUpdater::MCFor::Downloading) == WithDh42);

    // As a game before packages plans an update: the sets kept, as they are, and a list it reads without "packages".
    // Every file of the package got is kept; none of a package not got is planned.
    const auto chosen = MCContentUpdater::Chosen(*disk, game);
    REQUIRE(chosen.has_value());
    CHECK(*chosen == WithDh42);
    MCContentList::MCList older = release.List;
    older.Packages.clear();
    MCContentFolder folder(game);
    const auto plan = MCContentPlan::Make(folder, record(), older, MCSha256::Of(release.ListText), *chosen);
    REQUIRE(plan.has_value());
    size_t packageFiles = 0;

    for (const MCContentPlan::MCStep& step : plan->Steps)
    {
        if (step.Path.starts_with("Campaigns/"))
        {
            packageFiles++;
            CHECK(step.Action == MCContentPlan::MCAction::Keep);
            CHECK(step.Path.starts_with("Campaigns/dh42/"));
        }
    }

    CHECK_EQ(packageFiles, size_t{3});
}

TEST_CASE(
    "updater: GET on a fan campaign's package works while a version to download by hand is shown, from the release "
    "installed")
{
    MCHostedRelease release("campaign-by-hand");
    ToReleaseWithPackages(release);
    constexpr uint64_t LaterIssue = 9;
    release.Publish(LaterIssue, 3, NewerBuild);
    MCUpdaterScope scope(release, false);
    MCUpdater::CheckAtStart();
    REQUIRE(FramesUntilIdle());
    REQUIRE(MCUpdater::Status().Brings == MCUpdater::MCBrings::ByHand);
    MCUpdater::GetCampaign(Dh42);
    REQUIRE(FramesUntil([] { return Row(Dh42).Installed; }));
    REQUIRE(FramesUntilIdle());
    CHECK(InstalledSets(release) == WithDh42);
    CHECK(Stage() == MCStage::Found);
    CHECK(MCUpdater::Status().Brings == MCUpdater::MCBrings::ByHand);
    const auto record = MCInstalled::Read(release.Game.Path());
    REQUIRE(record.has_value());
    CHECK_EQ(record->Release, uint64_t{2});
}

TEST_CASE("updater: GET on a fan campaign's package downloads it while the game plays and puts it in at once; REMOVE "
          "takes it out offline; the install's other files, another package, the player's saves and their own files in "
          "Campaigns/ stay as they were")
{
    MCHostedRelease release("campaign-get");
    const std::filesystem::path& game = release.Game.Path();
    ToReleaseWithPackages(release);
    const std::filesystem::path save = release.User.Path() / "Campaigns" / "dh42" / "saves" / "one.sav";
    Write(save, "the player's save");
    Write(game / "Campaigns" / "mine" / "own.fit", "the player's own file");
    const auto own = InstallOwn(game);
    const auto reachable = std::make_shared<std::atomic<bool>>(true);
    MCUpdaterScope scope(release, false,
                         [host = release.Host.Path(), reachable]() -> std::unique_ptr<MCContentStage::MCSource>
                         {
                             if (*reachable)
                             {
                                 return std::make_unique<MCFolderSource>(host);
                             }

                             return UnreachableSource();
                         });

    REQUIRE_EQ(MCUpdater::CampaignPackages().size(), size_t{2});
    const MCUpdater::MCCampaignPackage shown = Row(Dh42);
    CHECK_EQ(shown.Name, std::string("Package dh42"));
    CHECK_EQ(shown.Version, std::string("v1"));
    REQUIRE_EQ(shown.Campaigns.size(), size_t{1});
    CHECK_EQ(shown.Campaigns.front().Name, std::string("Campaign dh42"));
    CHECK_EQ(shown.Campaigns.front().Missions, uint64_t{1});
    CHECK(!shown.Installed);
    CHECK(!shown.Chosen);
    CHECK(shown.Stage == MCStage::None);
    CHECK_EQ(shown.Bytes, PackageBytes(release, Dh42));
    MCUpdater::CheckAtStart();
    REQUIRE(FramesUntilIdle());
    CHECK(Stage() == MCStage::None);

    const uint64_t revision = MCUpdater::Revision();
    MCUpdater::GetCampaign(Dh42);
    CHECK(MCUpdater::Revision() > revision);
    CHECK(Row(Dh42).Chosen);
    CHECK(Row(Dh42).Stage == MCStage::Downloading);
    CHECK(MCUpdater::HdPack().Stage == MCStage::None);
    REQUIRE(FramesUntil([] { return Row(Dh42).Installed; }));
    REQUIRE(FramesUntilIdle());
    CHECK(Row(Dh42).Stage == MCStage::None);
    CHECK(!Row(Prom).Installed);
    CHECK(!release.Armed());
    CHECK(StagingFree(game));
    CHECK_EQ(Read(game / "Campaigns" / "dh42" / "missions" / "m01.fit"), std::string("dh42 mission one, v1"));
    CHECK_EQ(Read(game / "Campaigns" / "dh42" / "HD" / "briefing.hda"), std::string("dh42 briefing art, v1"));
    CHECK(!std::filesystem::exists(game / "Campaigns" / "prom"));
    CHECK(InstalledSets(release) == WithDh42);
    CHECK(MCContentUpdater::Chosen(*MakeDisk(), game) == WithDh42);
    CHECK(InstallOwn(game) == own);

    // REMOVE with the host out of reach: planned from the record alone.
    *reachable = false;
    MCUpdater::RemoveCampaign(Dh42);
    CHECK(!Row(Dh42).Chosen);
    REQUIRE(FramesUntil([] { return !Row(Dh42).Installed; }));
    REQUIRE(FramesUntilIdle());
    CHECK(Row(Dh42).Stage == MCStage::None);
    CHECK(!std::filesystem::exists(game / "Campaigns" / "dh42" / "campaign.json"));
    CHECK(!std::filesystem::exists(game / "Campaigns" / "dh42" / "HD" / "briefing.hda"));
    CHECK(InstalledSets(release) == WithHd);
    CHECK(!release.Armed());
    CHECK_EQ(Read(save), std::string("the player's save"));
    CHECK_EQ(Read(game / "Campaigns" / "mine" / "own.fit"), std::string("the player's own file"));
    CHECK(InstallOwn(game) == own);
}

TEST_CASE("updater: HD the disk has no room for isn't kept chosen: its row says the room it needs, and a fan "
          "campaign's REMOVE and the next release go in without it, one chosen by an earlier game too")
{
    MCHostedRelease release("hd-no-room");
    const std::filesystem::path& game = release.Game.Path();
    release.SetList(WithPackage(release, release.List, Dh42, "v1"));
    MakePastAnyDisk(release, "HD/terrain.hda");
    UpdateWithoutHd(release);

    {
        MCUpdaterScope scope(release, false);
        MCUpdater::CheckAtStart();
        REQUIRE(FramesUntilIdle());
        MCUpdater::GetCampaign(Dh42);
        REQUIRE(FramesUntil([] { return Row(Dh42).Installed; }));
        REQUIRE(FramesUntilIdle());

        MCUpdater::ChooseHd(true);
        REQUIRE(FramesUntil([] { return MCUpdater::HdPack().Stage == MCStage::Failed; }));
        CHECK(!MCUpdater::HdPack().Chosen);
        CHECK(MCUpdater::HdPack().Error.starts_with("it needs "));
        CHECK(MCContentUpdater::Chosen(*MakeDisk(), game) == (MCContentUpdater::MCSets{"campaign:dh42", "game"}));

        // The campaign goes at once, and the HD pack's row has nothing under way.
        MCUpdater::RemoveCampaign(Dh42);
        REQUIRE(FramesUntilIdle());
        CHECK(!Row(Dh42).Installed);
        CHECK(Row(Dh42).Stage == MCStage::None);
        CHECK(MCUpdater::HdPack().Stage == MCStage::None);
        CHECK(!release.Armed());
    }

    // Release 3, in a copy where a game before this one kept HD chosen: its first INSTALL has no room for HD too, and
    // RETRY gets the release without it.
    MCContentList::MCList next = release.List;
    const std::string zip = StoredZip({{"data/third.fit", "new in v3"}});
    Write(release.Host.Path() / "update-3.zip", zip);
    next.Release = 3;
    next.Zips.push_back({"update-3.zip", zip.size(), MCSha256::Of(zip)});
    next.Files.push_back({.Path = "data/third.fit",
                          .Set = "game",
                          .Size = 9,
                          .Sha256 = MCSha256::Of("new in v3"),
                          .Zip = "update-3.zip"});
    release.SetList(std::move(next), 2, 3);
    REQUIRE(MCContentUpdater::Choose(*MakeDisk(), game, WithHd).has_value());

    {
        MCUpdaterScope scope(release, false);
        MCUpdater::CheckAtStart();
        REQUIRE(FramesUntil([] { return Stage() == MCStage::Found; }));
        MCUpdater::Answer(MCAnswer::Install);
        REQUIRE(FramesUntil([] { return Stage() == MCStage::Failed; }));
        CHECK(MCUpdater::Status().Failure == MCFailureKind::DiskFull);
        CHECK(MCUpdateScreen::StatusText(MCUpdater::Status(), MCUpdater::RunningVersion())
                  .ends_with(" free. Retry to update without the HD pack."));
        MCUpdater::Answer(MCAnswer::Install);
        REQUIRE(FramesUntil([] { return Stage() == MCStage::Ready || Stage() == MCStage::Failed; }));
        CHECK(Stage() == MCStage::Ready);
        CHECK(MCContentUpdater::Chosen(*MakeDisk(), game) == WithoutHd);
    }

    REQUIRE(MCContentSwap::Run(*MakeDisk(), game).Outcome == MCContentSwap::MCOutcome::Swapped);
    CHECK_EQ(Read(game / "data" / "third.fit"), std::string("new in v3"));
    CHECK(InstalledSets(release) == WithoutHd);
}

TEST_CASE("updater: HD the disk has no room for is got again at the art's size the player picked for it")
{
    MCHostedRelease release("hd-no-room-size");
    AddTwoX(release);
    MakePastAnyDisk(release, "HD/terrain.hda", true);
    release.Machine = BigMachine;
    UpdateWithoutHd(release);
    MCUpdaterScope scope(release, false);
    const auto failed = [] { return MCUpdater::HdPack().Stage == MCStage::Failed; };
    MCUpdater::ChooseHd(true);
    REQUIRE(FramesUntil(failed));
    CHECK(!MCUpdater::HdPack().TwoXChosen);
    MCUpdater::ChooseHdArt(true);
    REQUIRE(FramesUntil(failed));
    CHECK(MCUpdater::HdPack().TwoXChosen);
    CHECK(MCUpdater::HdPack().PlayerPicked);
    CHECK(MCContentUpdater::Chosen(*MakeDisk(), release.Game.Path()) == WithoutHd);

    // GET again: the 2x art the player picked, not the machine's full.
    MCUpdater::ChooseHd(true);
    CHECK(MCUpdater::HdPack().Stage == MCStage::Downloading);
    CHECK(MCContentUpdater::Chosen(*MakeDisk(), release.Game.Path()) == WithHd2x);
    REQUIRE(FramesUntil(failed));
    CHECK(MCUpdater::HdPack().TwoXChosen);
}

TEST_CASE("updater: a package's change waits for the next start (RESTART) while its campaign plays or another copy of "
          "the game runs, the game's lock held shared again; the start's swap puts it in")
{
    MCHostedRelease release("campaign-later");
    const std::filesystem::path& game = release.Game.Path();
    ToReleaseWithPackages(release);
    ChangeSets(release, WithDh42);

    {
        const MCCampaignPlays plays(release, Dh42);
        MCUpdaterScope scope(release, false);
        REQUIRE(Row(Dh42).Installed);
        MCUpdater::RemoveCampaign(Dh42);
        REQUIRE(FramesUntil([] { return Row(Dh42).Stage == MCStage::Ready; }));
        CHECK(Row(Dh42).Installed);
        CHECK(Row(Dh42).Hold == MCUpdater::MCHdHold::NextStart);
        CHECK(MCUpdater::CanRestartForCampaigns());
        CHECK(release.Armed());
        CHECK(std::filesystem::exists(game / "Campaigns" / "dh42" / "campaign.json"));

        // A GET now is kept for a later start.
        MCUpdater::GetCampaign(Prom);
        CHECK(Row(Prom).Chosen);
        CHECK(Row(Prom).Stage == MCStage::None);
        CHECK(Row(Prom).Hold == MCUpdater::MCHdHold::NextStart);
        CHECK(!MCUpdater::Working());
    }

    REQUIRE(MCContentSwap::Run(*MakeDisk(), game).Outcome == MCContentSwap::MCOutcome::Swapped);
    CHECK(!std::filesystem::exists(game / "Campaigns" / "dh42" / "campaign.json"));

    // Another copy runs: prom's GET (kept) waits for the next start too, and the game's lock is held shared again.
    const std::unique_ptr<MCUpdateLock> ours = MCUpdateLock::Open(game, MCUpdateLock::GameLock);
    const std::unique_ptr<MCUpdateLock> other = MCUpdateLock::Open(game, MCUpdateLock::GameLock);
    REQUIRE(ours->TryShared());
    REQUIRE(other->TryShared());

    {
        MCUpdaterScope scope(release, false);
        MCUpdater::SetGameLock(*ours);
        CHECK(Row(Prom).Chosen);
        CHECK(!Row(Prom).Installed);
        MCUpdater::CheckAtStart();
        REQUIRE(FramesUntil([] { return Row(Prom).Stage == MCStage::Ready; }));
        CHECK(!Row(Prom).Installed);
        CHECK(release.Armed());
        CHECK(!std::filesystem::exists(game / "Campaigns" / "prom"));
        other->Release();
        const std::unique_ptr<MCUpdateLock> third = MCUpdateLock::Open(game, MCUpdateLock::GameLock);
        CHECK(!third->TryExclusive());
        MCUpdater::SetGameLock(std::nullopt);
    }

    ours->Release();
    REQUIRE(MCContentSwap::Run(*MakeDisk(), game).Outcome == MCContentSwap::MCOutcome::Swapped);
    CHECK_EQ(Read(game / "Campaigns" / "prom" / "missions" / "m01.fit"), std::string("prom mission one, v1"));
    const MCContentUpdater::MCSets withProm = {"campaign:prom", "campaign:prom:hd", "game", "hd"};
    CHECK(InstalledSets(release) == withProm);
}

namespace
{
    /// <summary>The game's file roots set to <paramref name="game"/>'s and <paramref name="user"/>'s for the scope's length.</summary>
    class MCRootsScope
    {
    public:
        MCRootsScope(const std::filesystem::path& game, const std::filesystem::path& user)
            : _Game(MCFileSystem::GameRoot()), _User(MCFileSystem::UserRoot())
        {
            MCFileSystem::SetGameRoot(game);
            MCFileSystem::SetUserRoot(user);
        }

        ~MCRootsScope()
        {
            MCFileSystem::SetGameRoot(_Game);
            MCFileSystem::SetUserRoot(_User);
        }

        MCRootsScope(const MCRootsScope&) = delete;
        MCRootsScope& operator=(const MCRootsScope&) = delete;

    private:
        std::filesystem::path _Game;
        std::filesystem::path _User;
    };

    /// <summary>CAMPAIGNS' row of the package <paramref name="id"/>'s first campaign (REQUIREs it listed).</summary>
    MCMainMenuModel::MCCampaignEntry CampaignRow(std::string_view id)
    {
        for (const MCMainMenuModel::MCCampaignEntry& entry : MCMainMenuModel::Campaigns().Campaigns)
        {
            if (entry.Package == id)
            {
                return entry;
            }
        }

        FAIL("the package's campaign isn't listed");
        return {};
    }
}

/// <summary>
/// Port-only (SPEC-campaigns.md's CAMPAIGNS): a package's row as the updater takes it through GET, STOP, RESUME and
/// REMOVE, which CAMPAIGNS' actions call: not got by its size, downloading, stopped, got (its campaign.json naming its
/// campaign, as a real package's does) with REMOVE, then gone again.
/// </summary>
TEST_CASE("updater: CAMPAIGNS shows a package through GET, STOP, RESUME and REMOVE, its row at each stage")
{
    using MCPackageStage = MCMainMenuModel::MCPackageStage;
    MCHostedRelease release("campaign-rows");
    const std::filesystem::path& game = release.Game.Path();
    ToReleaseWithPackages(release);
    const auto gate = std::make_shared<MCGate>();
    MCUpdaterScope scope(release, false,
                         [host = release.Host.Path(), gate] { return std::make_unique<MCHeldSource>(host, gate); });
    MCTestContextScope context;
    context.Context().SetFiles(std::make_unique<MCDiskFileSource>());
    const MCRootsScope roots(game, release.User.Path());

    CHECK(CampaignRow(Dh42).Stage == MCPackageStage::NotGot);
    CHECK_EQ(CampaignRow(Dh42).Name, std::string("Campaign dh42"));
    CHECK_EQ(CampaignRow(Dh42).Status,
             std::format("{} to download", MCUpdateWork::SizeText(PackageBytes(release, Dh42))));

    MCUpdater::GetCampaign(Dh42);
    REQUIRE(FramesUntil([&] { return gate->Reached.load(); }));
    MCUpdater::Frame();
    CHECK(CampaignRow(Dh42).Stage == MCPackageStage::Downloading);
    MCUpdater::StopCampaign(Dh42);
    CHECK(CampaignRow(Dh42).Stage == MCPackageStage::Stopped);
    gate->Open = true;
    MCUpdater::ResumeCampaign(Dh42);
    REQUIRE(FramesUntil([] { return Row(Dh42).Installed; }));
    REQUIRE(FramesUntilIdle());

    // Got: a real package's campaign.json names its campaign (this one's names none, so the game would leave it out).
    Write(game / "Campaigns" / "dh42" / "campaign.json", R"({"id": "dh42", "version": "v1", "name": "Package dh42 v1",
        "campaigns": [{"slot": "original", "name": "Campaign dh42", "missions": 1}]})");
    CHECK(CampaignRow(Dh42).Stage == MCPackageStage::Got);
    CHECK(CampaignRow(Dh42).Removable);

    MCMainMenuModel::RemovePackage(std::string(Dh42));
    // Its change under way: its row removing, its campaign not started meanwhile (the change of sets checks the
    // campaign in play as it begins).
    CHECK(CampaignRow(Dh42).Stage == MCPackageStage::Removing);
    CHECK(!MCFanCampaign::Change(std::string(Dh42)));
    REQUIRE(FramesUntil([] { return !Row(Dh42).Installed; }));
    REQUIRE(FramesUntilIdle());
    CHECK(CampaignRow(Dh42).Stage == MCPackageStage::NotGot);
    CHECK(!std::filesystem::exists(game / "Campaigns" / "dh42" / "campaign.json"));
}

TEST_CASE(
    "updater: REMOVE of a package whose file the game still holds open (an archive, a track streaming) leaves "
    "the package whole and goes in at the next start on Windows, which can't move an open file; at once elsewhere")
{
    MCHostedRelease release("campaign-open");
    const std::filesystem::path& game = release.Game.Path();
    ToReleaseWithPackages(release);
    ChangeSets(release, WithDh42);
    const std::filesystem::path mission = game / "Campaigns" / "dh42" / "missions" / "m01.fit";
    const auto own = InstallOwn(game);

    {
        // Opened as the game opens its archives (no sharing for a delete or a move on Windows).
        std::optional<std::ifstream> held(std::in_place, mission, std::ios::binary);
        REQUIRE(held->is_open());
        MCUpdaterScope scope(release, false);
        REQUIRE(Row(Dh42).Installed);
        MCUpdater::RemoveCampaign(Dh42);
        REQUIRE(FramesUntilIdle());
#ifdef _WIN32
        // The swap put the package back whole and kept the change staged: RESTART puts it in.
        CHECK(Row(Dh42).Installed);
        CHECK(Row(Dh42).Stage == MCStage::Ready);
        CHECK(MCUpdater::CanRestartForCampaigns());
        CHECK(release.Armed());
        CHECK_EQ(Read(mission), std::string("dh42 mission one, v1"));
        CHECK_EQ(Read(game / "Campaigns" / "dh42" / "HD" / "briefing.hda"), std::string("dh42 briefing art, v1"));
        CHECK(InstalledSets(release) == WithDh42);
#else
        CHECK(!Row(Dh42).Installed);
        CHECK(Row(Dh42).Stage == MCStage::None);
        CHECK(!release.Armed());
#endif
        held.reset();
    }

    // The next start's swap, its files closed (none on the platforms that moved them at once).
    const MCContentSwap::MCResult swapped = MCContentSwap::Run(*MakeDisk(), game);
    CHECK(swapped.Error.empty());
    CHECK(!std::filesystem::exists(mission));
    CHECK(!std::filesystem::exists(game / "Campaigns" / "dh42" / "campaign.json"));
    CHECK(InstalledSets(release) == WithHd);
    CHECK(InstallOwn(game) == own);
}

/// <summary>
/// The Astra review's a7-11: a package's download moves the updater's revision with its bytes (its row's meter), not its
/// list revision, which moves as the package's stage changes: CAMPAIGNS and SOLO MISSIONS make their lists again, and
/// SOLO MISSIONS looks at the packages again, only then.
/// </summary>
TEST_CASE("updater: a package's bytes coming in move its row's meter, not the packages' list")
{
    MCHostedRelease release("campaign-progress");
    ToReleaseWithPackages(release);
    const auto held = std::make_shared<MCGate>();
    const auto stall = std::make_shared<MCGate>();
    MCUpdaterScope scope(release, false, [host = release.Host.Path(), held, stall]
                         { return std::make_unique<MCStallingSource>(host, stall, 1, held); });
    MCTestContextScope context;
    context.Context().SetFiles(std::make_unique<MCDiskFileSource>());
    const MCRootsScope roots(release.Game.Path(), release.User.Path());

    MCUpdater::GetCampaign(Dh42);
    REQUIRE(FramesUntil([&] { return held->Reached.load(); }));
    MCUpdater::Frame();
    REQUIRE(Row(Dh42).Stage == MCStage::Downloading);
    // The Astra review's a7-6: its files may be moving until the change is over (SOLO MISSIONS' look leaves them be).
    CHECK(MCUpdater::PackagesChanging() == std::vector<std::string>{std::string(Dh42)});
    const uint64_t listed = MCUpdater::ListRevision();
    const uint64_t told = MCUpdater::Revision();
    const uint64_t before = Row(Dh42).Received;

    held->Open = true;
    REQUIRE(FramesUntil([&] { return stall->Reached.load() && Row(Dh42).Received > before; }));
    CHECK(Row(Dh42).Stage == MCStage::Downloading);
    CHECK(MCUpdater::Revision() > told);
    CHECK_EQ(MCUpdater::ListRevision(), listed);

    stall->Open = true;
    REQUIRE(FramesUntil([] { return Row(Dh42).Installed; }));
    REQUIRE(FramesUntilIdle());
    CHECK(MCUpdater::ListRevision() > listed);
    CHECK(MCUpdater::PackagesChanging().empty());
}

TEST_CASE("updater: STOP holds a package's download where it is until RESUME; REMOVE while one downloads calls its GET "
          "off, what it downloaded gone")
{
    MCHostedRelease release("campaign-stop");
    const std::filesystem::path& game = release.Game.Path();
    ToReleaseWithPackages(release);
    const auto gate = std::make_shared<MCGate>();
    MCUpdaterScope scope(release, false,
                         [host = release.Host.Path(), gate] { return std::make_unique<MCHeldSource>(host, gate); });

    MCUpdater::GetCampaign(Dh42);
    REQUIRE(FramesUntil([&] { return gate->Reached.load(); }));
    MCUpdater::Frame();
    CHECK(Row(Dh42).Stage == MCStage::Downloading);
    CHECK(Row(Dh42).Expected > 0);
    MCUpdater::StopCampaign(Dh42);
    CHECK(Row(Dh42).Stopped);
    REQUIRE(FramesUntilIdle());
    SomeFrames();
    CHECK(!MCUpdater::Working());
    CHECK(Row(Dh42).Stage == MCStage::Downloading);
    CHECK(Row(Dh42).Stopped);
    CHECK(!Row(Dh42).Installed);

    gate->Open = true;
    MCUpdater::ResumeCampaign(Dh42);
    CHECK(!Row(Dh42).Stopped);
    CHECK(MCUpdater::Working());
    REQUIRE(FramesUntil([] { return Row(Dh42).Installed; }));
    REQUIRE(FramesUntilIdle());

    gate->Open = false;
    gate->Reached = false;
    MCUpdater::GetCampaign(Prom);
    REQUIRE(FramesUntil([&] { return gate->Reached.load(); }));
    const std::filesystem::path download = game / "Redux update" / "download";
    const std::filesystem::path staged = game / "Redux update" / "staged";
    Write(download / "campaign-prom-v1.zip", "half the zip");
    MCUpdater::RemoveCampaign(Prom);
    CHECK(!Row(Prom).Chosen);
    REQUIRE(FramesUntilIdle());
    CHECK(Row(Prom).Stage == MCStage::None);
    CHECK(!Row(Prom).Installed);
    CHECK(Row(Dh42).Installed);
    CHECK(!std::filesystem::exists(download));
    CHECK(!std::filesystem::exists(staged));
    CHECK(!release.Armed());
    CHECK(StagingFree(game));
    CHECK(InstalledSets(release) == WithDh42);
}

TEST_CASE("updater: GET with an update shown gets the package from the release installed and puts it in, then shows "
          "the update again, which brings the package's new version")
{
    MCHostedRelease release("campaign-update");
    const std::filesystem::path& game = release.Game.Path();
    ToReleaseWithPackages(release);
    // Release 3: dh42 at v2, and a new mission of the game's.
    MCContentList::MCList three = WithPackage(release, release.List, Dh42, "v2");
    three.Release = 3;
    const std::string mission = "release three";
    const std::string zip = StoredZip({{"data/missions/three.fit", mission}});
    Write(release.Host.Path() / "update-3.zip", zip);
    three.Zips.push_back({"update-3.zip", zip.size(), MCSha256::Of(zip)});
    three.Files.push_back({.Path = "data/missions/three.fit",
                           .Set = "game",
                           .Size = mission.size(),
                           .Sha256 = MCSha256::Of(mission),
                           .Zip = "update-3.zip"});
    release.SetList(std::move(three), 2, 3);

    {
        MCUpdaterScope scope(release, false);
        CheckUntilFound(scope, std::nullopt);
        MCUpdater::GetCampaign(Dh42);
        CHECK(Stage() == MCStage::None);
        CHECK(Row(Dh42).Stage == MCStage::Downloading);
        REQUIRE(FramesUntil([] { return Row(Dh42).Installed; }));
        CHECK_EQ(Read(game / "Campaigns" / "dh42" / "missions" / "m01.fit"), std::string("dh42 mission one, v1"));
        REQUIRE(FramesUntil([] { return Stage() == MCStage::Found; }));
        MCUpdater::Answer(MCAnswer::Install);
        REQUIRE(FramesUntil([] { return Stage() == MCStage::Ready; }));
    }

    REQUIRE(MCContentSwap::Run(*MakeDisk(), game).Outcome == MCContentSwap::MCOutcome::Swapped);
    CHECK_EQ(Read(game / "Campaigns" / "dh42" / "missions" / "m01.fit"), std::string("dh42 mission one, v2"));
    CHECK_EQ(Read(game / "Campaigns" / "dh42" / "HD" / "briefing.hda"), std::string("dh42 briefing art, v2"));
    CHECK_EQ(Read(game / "data" / "missions" / "three.fit"), mission);
    CHECK(!std::filesystem::exists(game / "Campaigns" / "prom"));
    const auto record = MCInstalled::Read(game);
    REQUIRE(record.has_value());
    CHECK_EQ(record->Release, uint64_t{3});
    CHECK(record->Sets == WithDh42);
    const auto package = std::ranges::find(record->Packages, Dh42, &MCContentList::MCPackage::Id);
    REQUIRE(package != record->Packages.end());
    CHECK_EQ(package->Version, std::string("v2"));
}

TEST_CASE("updater: a package chosen that the release installed doesn't list holds no update back: its choice is "
          "recorded, and the update found is shown, not put aside for it again and again")
{
    MCHostedRelease release("campaign-unlisted");
    const std::filesystem::path& game = release.Game.Path();
    ToReleaseWithPackages(release);
    // sets.json written by hand, or by a copy of another release: a package this one never had.
    const MCContentUpdater::MCSets withUnlisted = {"campaign:gone", "game", "hd"};
    REQUIRE(MCContentUpdater::Choose(*MakeDisk(), game, withUnlisted).has_value());
    MCContentList::MCList three = release.List;
    three.Release = 3;
    const std::string mission = "release three";
    const std::string zip = StoredZip({{"data/missions/three.fit", mission}});
    Write(release.Host.Path() / "update-3.zip", zip);
    three.Zips.push_back({"update-3.zip", zip.size(), MCSha256::Of(zip)});
    three.Files.push_back({.Path = "data/missions/three.fit",
                           .Set = "game",
                           .Size = mission.size(),
                           .Sha256 = MCSha256::Of(mission),
                           .Zip = "update-3.zip"});
    release.SetList(std::move(three), 2, 3);

    MCUpdaterScope scope(release, false);
    CheckUntilFound(scope, std::nullopt);
    CHECK(!FramesUntil([] { return Stage() != MCStage::Found || MCUpdater::Working(); }, std::chrono::seconds(1)));
    CHECK(Stage() == MCStage::Found);
    CHECK(!Row(Dh42).Chosen);
    const auto record = MCInstalled::Read(game);
    REQUIRE(record.has_value());
    CHECK(record->Sets.contains("campaign:gone"));
    CHECK(std::ranges::none_of(MCUpdater::CampaignPackages(),
                               [](const MCUpdater::MCCampaignPackage& row) { return row.Id == "gone"; }));
}

TEST_CASE("updater: the fan campaigns' shared HD comes in with the first package got that needs it, the copy having "
          "HD, and goes with the last one removed; a copy without HD, or packages that don't need it, never get it")
{
    MCHostedRelease release("campaign-shared");
    const std::filesystem::path& game = release.Game.Path();
    const std::filesystem::path shared = game / "Campaigns" / "HD" / "maps" / "briefing.hda";
    release.SetList(WithSharedHd(
        release, WithPackage(release, WithPackage(release, release.List, Dh42, "v1"), Prom, "v1"), "v1", {Dh42, Prom}));
    UpdateToRelease2(release);

    // The sets a copy keeps: the shared HD with HD and a package needing it, never otherwise.
    const auto record = MCInstalled::Read(game);
    REQUIRE(record.has_value());
    const MCContentUpdater::MCSets noHd = {"campaign:dh42", "game"};
    const MCContentUpdater::MCSets withDh42AndShared = {"campaign:dh42", "campaign:dh42:hd", "campaigns:hd", "game",
                                                        "hd"};
    const MCContentUpdater::MCSets sharedAlone = {"campaigns:hd", "game", "hd"};
    CHECK(MCContentUpdater::WithCampaignsHd(noHd, *record) == noHd);
    CHECK(MCContentUpdater::WithCampaignsHd(WithDh42, *record) == withDh42AndShared);
    CHECK(MCContentUpdater::WithCampaignsHd(sharedAlone, *record) == WithHd);

    MCUpdaterScope scope(release, false);
    MCUpdater::CheckAtStart();
    REQUIRE(FramesUntilIdle());
    MCUpdater::GetCampaign(Dh42);
    REQUIRE(FramesUntil([] { return Row(Dh42).Installed; }));
    REQUIRE(FramesUntilIdle());
    CHECK(!release.Armed());
    CHECK_EQ(Read(shared), std::string("shared map art, v1"));
    CHECK(InstalledSets(release) == withDh42AndShared);
    CHECK(MCContentUpdater::Chosen(*MakeDisk(), game) == withDh42AndShared);

    MCUpdater::GetCampaign(Prom);
    REQUIRE(FramesUntil([] { return Row(Prom).Installed; }));
    REQUIRE(FramesUntilIdle());
    MCUpdater::RemoveCampaign(Dh42);
    REQUIRE(FramesUntil([] { return !Row(Dh42).Installed; }));
    REQUIRE(FramesUntilIdle());
    // Prometheus still needs it.
    CHECK_EQ(Read(shared), std::string("shared map art, v1"));
    CHECK(InstalledSets(release).contains("campaigns:hd"));

    MCUpdater::RemoveCampaign(Prom);
    REQUIRE(FramesUntil([] { return !Row(Prom).Installed; }));
    REQUIRE(FramesUntilIdle());
    CHECK(!std::filesystem::exists(shared));
    CHECK(InstalledSets(release) == WithHd);
    CHECK(!release.Armed());
    CHECK(Row(Prom).Stage == MCStage::None);
}

TEST_CASE("updater: the shared HD's change waits for the next start while the copy has a package the change leaves, "
          "whose campaign could start under its swap")
{
    MCHostedRelease release("campaign-shared-restart");
    const std::filesystem::path& game = release.Game.Path();
    const std::filesystem::path shared = game / "Campaigns" / "HD" / "maps" / "briefing.hda";
    release.SetList(WithSharedHd(
        release, WithPackage(release, WithPackage(release, release.List, Dh42, "v1"), Prom, "v1"), "v1", {Dh42}));
    UpdateToRelease2(release);
    const MCContentUpdater::MCSets withProm = {"campaign:prom", "campaign:prom:hd", "game", "hd"};
    const MCContentUpdater::MCSets withBoth = {
        "campaign:dh42", "campaign:dh42:hd", "campaign:prom", "campaign:prom:hd", "campaigns:hd", "game", "hd"};

    {
        MCUpdaterScope scope(release, false);
        MCUpdater::CheckAtStart();
        REQUIRE(FramesUntilIdle());
        // Prometheus needs none of it: in at once.
        MCUpdater::GetCampaign(Prom);
        REQUIRE(FramesUntil([] { return Row(Prom).Installed; }));
        REQUIRE(FramesUntilIdle());
        CHECK(InstalledSets(release) == withProm);

        // dh42 brings it, Prometheus could start meanwhile.
        MCUpdater::GetCampaign(Dh42);
        REQUIRE(FramesUntil([] { return Row(Dh42).Stage == MCStage::Ready; }));
        CHECK(!Row(Dh42).Installed);
        CHECK(MCUpdater::CanRestartForCampaigns());
        CHECK(release.Armed());
        CHECK(!std::filesystem::exists(shared));
    }

    REQUIRE(MCContentSwap::Run(*MakeDisk(), game).Outcome == MCContentSwap::MCOutcome::Swapped);
    CHECK_EQ(Read(shared), std::string("shared map art, v1"));
    CHECK(InstalledSets(release) == withBoth);

    // dh42 removed takes it out, Prometheus kept: at the next start too.
    {
        MCUpdaterScope scope(release, false);
        MCUpdater::RemoveCampaign(Dh42);
        REQUIRE(FramesUntil([] { return Row(Dh42).Stage == MCStage::Ready; }));
        CHECK(Row(Dh42).Installed);
        CHECK(std::filesystem::exists(shared));
    }

    REQUIRE(MCContentSwap::Run(*MakeDisk(), game).Outcome == MCContentSwap::MCOutcome::Swapped);
    CHECK(!std::filesystem::exists(shared));
    CHECK(InstalledSets(release) == withProm);
}

TEST_CASE(
    "updater: a package needing the shared HD before any is made has nothing more to get; a release that makes the "
    "packages a copy has need it, or need it no more, brings it or takes it out itself")
{
    MCHostedRelease release("campaign-shared-later");
    const std::filesystem::path& game = release.Game.Path();
    const std::filesystem::path shared = game / "Campaigns" / "HD" / "maps" / "briefing.hda";
    MCContentList::MCList two = WithPackage(release, WithPackage(release, release.List, Dh42, "v1"), Prom, "v1");
    std::ranges::find(two.Packages, Dh42, &MCContentList::MCPackage::Id)->SharedHd = true;
    release.SetList(std::move(two));
    UpdateToRelease2(release);
    // A later release, its list numbered so.
    const auto publish = [&](MCContentList::MCList list, uint64_t number)
    {
        list.Release = number;
        release.SetList(std::move(list), number - 1, number);
    };

    {
        MCUpdaterScope scope(release, false);
        MCUpdater::CheckAtStart();
        REQUIRE(FramesUntilIdle());
        MCUpdater::GetCampaign(Dh42);
        REQUIRE(FramesUntil([] { return Row(Dh42).Installed; }));
        REQUIRE(FramesUntilIdle());
        CHECK(Row(Dh42).Stage == MCStage::None);
        CHECK(!std::filesystem::exists(game / "Campaigns" / "HD"));
        CHECK(InstalledSets(release).contains("campaigns:hd"));
        MCUpdater::GetCampaign(Prom);
        REQUIRE(FramesUntil([] { return Row(Prom).Installed; }));
        REQUIRE(FramesUntilIdle());
    }

    // Each release after is installed as UPDATE offers it.
    const auto installed = [&](uint64_t number, MCContentList::MCList list)
    {
        publish(std::move(list), number);

        {
            MCUpdaterScope scope(release, false);
            CheckUntilFound(scope, std::nullopt);
            MCUpdater::Answer(MCAnswer::Install);
            REQUIRE(FramesUntil([] { return Stage() == MCStage::Ready; }));
        }

        REQUIRE(MCContentSwap::Run(*MakeDisk(), game).Outcome == MCContentSwap::MCOutcome::Swapped);
    };

    // Release 3 makes the shared HD, and Prometheus need it too.
    installed(3, WithSharedHd(release, release.List, "v1", {Dh42, Prom}));
    CHECK_EQ(Read(shared), std::string("shared map art, v1"));

    // Release 4 makes it needed by neither, release 5 by Prometheus alone: each takes it out, or brings it again.
    installed(4, WithSharedHd(release, release.List, "v1", {}));
    CHECK(!std::filesystem::exists(shared));
    CHECK(!InstalledSets(release).contains("campaigns:hd"));
    installed(5, WithSharedHd(release, release.List, "v2", {Prom}));
    CHECK_EQ(Read(shared), std::string("shared map art, v2"));
    CHECK(InstalledSets(release).contains("campaigns:hd"));

    // Nothing more to change at the next start.
    MCUpdaterScope scope(release, false);
    MCUpdater::CheckAtStart();
    REQUIRE(FramesUntilIdle());
    CHECK(!release.Armed());
    CHECK(!MCUpdater::Working());
}

TEST_CASE("updater: a release's definitive packages come with the next update to a copy without them and with a new "
          "install, their HD and the shared HD with HD; an add-on comes with neither")
{
    MCHostedRelease release("campaign-definitive");
    const std::filesystem::path& game = release.Game.Path();
    const std::filesystem::path mission = game / "Campaigns" / "dh42" / "missions" / "m01.fit";
    MCContentList::MCList list = WithSharedHd(
        release, WithPackage(release, WithPackage(release, release.List, Dh42, "v1"), Prom, "v1"), "v1", {Dh42, Prom});
    std::ranges::find(list.Packages, Dh42, &MCContentList::MCPackage::Id)->Definitive = true;
    release.SetList(std::move(list));
    const MCContentUpdater::MCSets withDh42AndShared = {"campaign:dh42", "campaign:dh42:hd", "campaigns:hd", "game",
                                                        "hd"};

    // Release 1 had none: the update to release 2 brings dh42, and the copy keeps it.
    UpdateToRelease2(release);
    CHECK(InstalledSets(release) == withDh42AndShared);
    CHECK_EQ(Read(mission), std::string("dh42 mission one, v1"));
    CHECK(std::filesystem::exists(game / "Campaigns" / "HD" / "maps" / "briefing.hda"));
    CHECK(!std::filesystem::exists(game / "Campaigns" / "prom"));

    {
        MCFolderSource source(release.Host.Path());
        const auto change = MCContentUpdater::CheckSets(release.Setup(), *MakeDisk(), source);
        REQUIRE(change.has_value());
        CHECK(!change->has_value());
    }

    {
        MCUpdaterScope scope(release, false);
        CHECK(Row(Dh42).Definitive);
        CHECK(Row(Dh42).Chosen);
        CHECK(Row(Dh42).Installed);
        CHECK(!Row(Prom).Definitive);
        CHECK(!Row(Prom).Chosen);
        CHECK(!MCUpdater::Working());
    }

    // A new install, with the installer's answer HD or not.
    const std::unique_ptr<MCUpdateDisk> disk = MakeDisk();
    MCFolderSource source(release.Host.Path());

    for (const auto& [chosen, installed] : {std::pair{WithHd, withDh42AndShared},
                                            std::pair{WithoutHd, MCContentUpdater::MCSets{"campaign:dh42", "game"}}})
    {
        std::filesystem::remove_all(game);
        std::filesystem::create_directories(game);
        REQUIRE(MCContentUpdater::Choose(*disk, game, chosen).has_value());
        REQUIRE(MCContentUpdater::Install(release.Setup(), *disk, source, GoOn).has_value());
        REQUIRE(MCContentSwap::Run(*disk, game).Outcome == MCContentSwap::MCOutcome::Swapped);
        CHECK(InstalledSets(release) == installed);
        CHECK_EQ(Read(mission), std::string("dh42 mission one, v1"));
        CHECK(!std::filesystem::exists(game / "Campaigns" / "prom"));
    }
}

TEST_CASE("updater: a definitive package the player took out stays out through later releases and HD OPTIONS' "
          "changes, until GET brings it back; updates then keep it")
{
    MCHostedRelease release("campaign-definitive-removed");
    const std::filesystem::path& game = release.Game.Path();
    const std::filesystem::path mission = game / "Campaigns" / "dh42" / "missions" / "m01.fit";
    // The hosted list with dh42 at version, definitive, as release number.
    const auto publish = [&](std::string_view version, uint64_t number)
    {
        MCContentList::MCList list = WithPackage(release, release.List, Dh42, version);
        std::ranges::find(list.Packages, Dh42, &MCContentList::MCPackage::Id)->Definitive = true;
        list.Release = number;
        release.SetList(std::move(list), number - 1, number);
    };

    // The copy's taken out packages, as kept.
    const auto removed = [&]
    {
        const auto choice = MCContentUpdater::Choice(*MakeDisk(), game);
        REQUIRE(choice.has_value());
        return choice->Removed;
    };

    // The release hosted, checked and put in place.
    const auto update = [&]
    {
        MCFolderSource source(release.Host.Path());
        const auto offer = MCContentUpdater::Check(release.Setup(), *MakeDisk(), source);
        REQUIRE(offer.has_value());
        REQUIRE(offer->has_value());
        PutInPlace(release, **offer);
    };

    publish("v1", 2);
    UpdateToRelease2(release);
    REQUIRE(std::filesystem::exists(mission));

    {
        MCUpdaterScope scope(release, false);
        MCUpdater::RemoveCampaign(Dh42);
        REQUIRE(FramesUntil([] { return !Row(Dh42).Installed; }));
        REQUIRE(FramesUntilIdle());
        CHECK(!Row(Dh42).Chosen);
        CHECK(Row(Dh42).Definitive);
    }

    CHECK(!std::filesystem::exists(mission));
    CHECK(removed() == MCContentUpdater::MCPackageIds{"dh42"});
    // HD OPTIONS' choice keeps it.
    REQUIRE(MCContentUpdater::Choose(*MakeDisk(), game, WithHd).has_value());
    CHECK(removed() == MCContentUpdater::MCPackageIds{"dh42"});

    // Release 3 changes dh42: it stays out.
    publish("v2", 3);
    update();
    CHECK(!std::filesystem::exists(mission));
    CHECK(!InstalledSets(release).contains("campaign:dh42"));

    // GET brings it back, as release 3 has it, and it's taken out no more.
    {
        MCUpdaterScope scope(release, false);
        MCUpdater::GetCampaign(Dh42);
        REQUIRE(FramesUntil([] { return Row(Dh42).Installed; }));
        REQUIRE(FramesUntilIdle());
        CHECK(Row(Dh42).Chosen);
    }

    CHECK_EQ(Read(mission), std::string("dh42 mission one, v2"));
    CHECK(removed().empty());

    publish("v3", 4);
    update();
    CHECK_EQ(Read(mission), std::string("dh42 mission one, v3"));
}

namespace
{
    // Port-only (SPEC-campaigns.md's Over other packages): a package that sits on others, as LosTech for Prometheus sits
    // on Darkest Hours and Prometheus.

    constexpr std::string_view LosTech = "lostech09";
    /// <summary>A second package over dh42 alone: REMOVE's question on dh42 names two.</summary>
    constexpr std::string_view Dh42Mod = "dh42-mod";

    /// <summary>
    /// <paramref name="list"/> with the package <paramref name="id"/> definitive or not (<paramref name="definitive"/>)
    /// and over the packages <paramref name="over"/> (none: over the install).
    /// </summary>
    MCContentList::MCList Laid(MCContentList::MCList list, std::string_view id, bool definitive,
                               std::vector<std::string> over = {})
    {
        const auto package = std::ranges::find(list.Packages, id, &MCContentList::MCPackage::Id);
        REQUIRE(package != list.Packages.end());
        package->Definitive = definitive;
        package->Over = std::move(over);
        return list;
    }

    /// <summary>Whether the copy's record has the package <paramref name="id"/>.</summary>
    bool HasPackage(const MCHostedRelease& release, std::string_view id)
    {
        return InstalledSets(release).contains(MCContentList::CampaignSet(id));
    }

    /// <summary>The packages the copy keeps as taken out (<c>sets.json</c>'s "removed").</summary>
    MCContentUpdater::MCPackageIds TakenOut(const MCHostedRelease& release)
    {
        const auto choice = MCContentUpdater::Choice(*MakeDisk(), release.Game.Path());
        REQUIRE(choice.has_value());
        return choice->Removed;
    }

    /// <summary>Whether CAMPAIGNS lists the package <paramref name="id"/> (the updater's packages).</summary>
    bool ListedInCampaigns(std::string_view id)
    {
        return std::ranges::any_of(MCUpdater::CampaignPackages(),
                                   [&](const MCUpdater::MCCampaignPackage& package) { return package.Id == id; });
    }
}

TEST_CASE(
    "updater: REMOVE of a package takes the packages over it out with it offline, kept as taken out, its question "
    "naming them; GET of it brings them back")
{
    MCHostedRelease release("campaign-over-remove");
    const std::filesystem::path& game = release.Game.Path();
    MCContentList::MCList list = release.List;

    for (const std::string_view id : {Dh42, Prom, LosTech, Dh42Mod})
    {
        list = WithPackage(release, std::move(list), id, "v1");
    }

    list = Laid(Laid(Laid(Laid(std::move(list), Dh42, true), Prom, true), LosTech, true, {"dh42", "prom"}), Dh42Mod,
                true, {"dh42"});
    release.SetList(std::move(list));
    UpdateToRelease2(release);

    for (const std::string_view id : {Dh42, Prom, LosTech, Dh42Mod})
    {
        REQUIRE(HasPackage(release, id));
    }

    const auto reachable = std::make_shared<std::atomic<bool>>(false);
    MCUpdaterScope scope(release, false,
                         [host = release.Host.Path(), reachable]() -> std::unique_ptr<MCContentStage::MCSource>
                         {
                             if (*reachable)
                             {
                                 return std::make_unique<MCFolderSource>(host);
                             }

                             return UnreachableSource();
                         });
    const std::vector<std::string> bases = {"dh42", "prom"};
    const MCContentUpdater::MCPackageIds takenOut = {"lostech09", "prom"};
    CHECK(Row(LosTech).Over == bases);
    CHECK(Row(Dh42).Over.empty());

    // REMOVE's question names the campaigns of the packages over the one it takes out, as their rows do; one over
    // none, its own.
    CHECK_EQ(
        MCCampaignsMenu::RemoveText(std::string(Prom)),
        std::string("Its campaigns and solo missions will be removed, and Campaign lostech09 will also be removed. "
                    "Your saves will remain."));
    CHECK_EQ(MCCampaignsMenu::RemoveText(std::string(Dh42)),
             std::string("Its campaigns and solo missions will be removed, and Campaign lostech09 and Campaign "
                         "dh42-mod will also be removed. Your saves will remain."));
    CHECK_EQ(MCCampaignsMenu::RemoveText(std::string(LosTech)),
             std::string("Its campaigns and solo missions will be removed. Your saves will remain."));

    // A REMOVE that fails (another copy staging an update) fails lostech09's row with prom's; its RETRY is prom's GET,
    // which takes both off the packages taken out, as they were.
    {
        const std::unique_ptr<MCUpdateLock> other = MCUpdateLock::Open(game, MCUpdateLock::StagingLock);
        REQUIRE(other != nullptr);
        REQUIRE(other->TryExclusive());
        MCUpdater::RemoveCampaign(Prom);
        CHECK(Row(Prom).Stage == MCStage::Failed);
        CHECK(Row(LosTech).Stage == MCStage::Failed);
        CHECK(TakenOut(release) == takenOut);
    }

    MCUpdater::GetCampaign(LosTech);
    REQUIRE(FramesUntilIdle());
    CHECK(Row(Prom).Chosen);
    CHECK(Row(LosTech).Chosen);
    CHECK(Row(LosTech).Stage == MCStage::None);
    CHECK(TakenOut(release).empty());

    // REMOVE of prom with the host out of reach: lostech09 goes with it, removing as it does; dh42-mod, over dh42
    // alone, stays.
    MCUpdater::RemoveCampaign(Prom);
    CHECK(!Row(Prom).Chosen);
    const MCUpdater::MCCampaignPackage removing = Row(LosTech);
    CHECK(!removing.Chosen);
    CHECK(MCMainMenuModel::PackageState(removing, true).Stage == MCMainMenuModel::MCPackageStage::Removing);
    CHECK(Row(Dh42Mod).Chosen);
    REQUIRE(FramesUntil([] { return !Row(Prom).Installed; }));
    REQUIRE(FramesUntilIdle());
    CHECK(!HasPackage(release, Prom));
    CHECK(!HasPackage(release, LosTech));
    CHECK(HasPackage(release, Dh42));
    CHECK(HasPackage(release, Dh42Mod));
    CHECK(!std::filesystem::exists(game / "Campaigns" / "prom" / "campaign.json"));
    CHECK(!std::filesystem::exists(game / "Campaigns" / "lostech09" / "missions" / "m01.fit"));
    CHECK(!std::filesystem::exists(game / "Campaigns" / "lostech09" / "HD" / "briefing.hda"));
    CHECK_EQ(Read(game / "Campaigns" / "dh42-mod" / "missions" / "m01.fit"), std::string("dh42-mod mission one, v1"));
    CHECK(TakenOut(release) == takenOut);

    // Without prom, lostech09 isn't listed, nor got alone.
    CHECK(!ListedInCampaigns(LosTech));
    MCUpdater::GetCampaign(LosTech);
    REQUIRE(FramesUntilIdle());
    CHECK(!HasPackage(release, LosTech));
    CHECK(TakenOut(release) == takenOut);

    // GET of prom brings lostech09 back with it, neither taken out any more.
    *reachable = true;
    MCUpdater::GetCampaign(Prom);
    CHECK(Row(LosTech).Chosen);
    CHECK(Row(LosTech).Stage == MCStage::Downloading);
    REQUIRE(FramesUntil([] { return Row(Prom).Installed && Row(LosTech).Installed; }));
    REQUIRE(FramesUntilIdle());
    CHECK(HasPackage(release, Prom));
    CHECK(HasPackage(release, LosTech));
    CHECK_EQ(Read(game / "Campaigns" / "lostech09" / "missions" / "m01.fit"), std::string("lostech09 mission one, v1"));
    CHECK(TakenOut(release).empty());
}

TEST_CASE("updater: an update or a new install plans a package over others only with all its bases; GET of the base "
          "the copy lacks brings it")
{
    MCHostedRelease release("campaign-over-plan");
    const std::filesystem::path& game = release.Game.Path();
    MCContentList::MCList list = release.List;

    for (const std::string_view id : {Dh42, Prom, LosTech})
    {
        list = WithPackage(release, std::move(list), id, "v1");
    }

    // prom an add-on: a copy without it never gets lostech09, definitive as it is.
    release.SetList(Laid(Laid(std::move(list), Dh42, true), LosTech, true, {"dh42", "prom"}));
    UpdateToRelease2(release);
    CHECK(HasPackage(release, Dh42));
    CHECK(!HasPackage(release, Prom));
    CHECK(!HasPackage(release, LosTech));
    CHECK(!std::filesystem::exists(game / "Campaigns" / "lostech09"));

    {
        MCFolderSource source(release.Host.Path());
        const auto change = MCContentUpdater::CheckSets(release.Setup(), *MakeDisk(), source);
        REQUIRE(change.has_value());
        CHECK(!change->has_value());
    }

    {
        MCUpdaterScope scope(release, false);
        CHECK(!ListedInCampaigns(LosTech));
        MCUpdater::GetCampaign(Prom);
        CHECK(Row(LosTech).Chosen);
        REQUIRE(FramesUntil([] { return Row(Prom).Installed && Row(LosTech).Installed; }));
        REQUIRE(FramesUntilIdle());
    }

    CHECK(HasPackage(release, LosTech));
    CHECK_EQ(Read(game / "Campaigns" / "lostech09" / "missions" / "m01.fit"), std::string("lostech09 mission one, v1"));

    // A new install, which has no add-on: dh42 alone.
    const std::unique_ptr<MCUpdateDisk> disk = MakeDisk();
    MCFolderSource source(release.Host.Path());
    std::filesystem::remove_all(game);
    std::filesystem::create_directories(game);
    REQUIRE(MCContentUpdater::Choose(*disk, game, WithHd).has_value());
    REQUIRE(MCContentUpdater::Install(release.Setup(), *disk, source, GoOn).has_value());
    REQUIRE(MCContentSwap::Run(*disk, game).Outcome == MCContentSwap::MCOutcome::Swapped);
    CHECK(InstalledSets(release) == WithDh42);
    CHECK(!std::filesystem::exists(game / "Campaigns" / "lostech09"));
}

TEST_CASE("updater: a package's download that can't reach the host fails as Unreachable on its row alone; GET tries "
          "again (RETRY)")
{
    MCHostedRelease release("campaign-retry");
    const std::filesystem::path& game = release.Game.Path();
    ToReleaseWithPackages(release);
    const auto reachable = std::make_shared<std::atomic<bool>>(false);
    MCUpdaterScope scope(release, false,
                         [host = release.Host.Path(), reachable]() -> std::unique_ptr<MCContentStage::MCSource>
                         {
                             if (*reachable)
                             {
                                 return std::make_unique<MCFolderSource>(host);
                             }

                             return UnreachableSource();
                         });

    MCUpdater::GetCampaign(Dh42);
    REQUIRE(FramesUntil([] { return Row(Dh42).Stage == MCStage::Failed; }));
    CHECK_EQ(static_cast<int>(Row(Dh42).Failure), static_cast<int>(MCUpdateWork::MCFailureKind::Unreachable));
    CHECK(Row(Dh42).Chosen);
    CHECK(Row(Prom).Stage == MCStage::None);
    CHECK(MCUpdater::HdPack().Stage == MCStage::None);
    CHECK(Stage() == MCStage::None);
    CHECK(StagingFree(game));

    *reachable = true;
    MCUpdater::GetCampaign(Dh42);
    CHECK(Row(Dh42).Stage == MCStage::Downloading);
    REQUIRE(FramesUntil([] { return Row(Dh42).Installed; }));
    CHECK(Row(Dh42).Stage == MCStage::None);
}

namespace
{
    // Port-only (Redux HD): a copy a version before the fan campaigns' packages (0.8.2) brought to a release with them.

    /// <summary>The key a record keeps the release's packages under.</summary>
    constexpr std::string_view PackagesKey = "packages";

    /// <summary>The copy's record as JSON, as written.</summary>
    MCUpdateJson::MCJson RecordJson(const MCHostedRelease& release)
    {
        return MCUpdateJson::MCJson::parse(Read(release.Game.Path() / MCFileSystem::FromUtf8(MCInstalled::RecordPath)));
    }

    /// <summary>
    /// The copy brought to the release hosted as a version before the packages does it (0.8.2's updater): planned for
    /// <paramref name="sets"/> alone, staged and armed, its journal's record naming no packages (that version knows
    /// none); then swapped in by this version's start, as the new program's first start commits it.
    /// </summary>
    void UpdateBeforePackages(const MCHostedRelease& release, const MCContentUpdater::MCSets& sets)
    {
        const std::filesystem::path& game = release.Game.Path();
        const std::unique_ptr<MCUpdateDisk> disk = MakeDisk();
        const auto installed = MCInstalled::Read(game);
        REQUIRE(installed.has_value());
        // The plan points into the list: both made together, as the updater does.
        auto content = std::make_shared<MCContentUpdater::MCContent>();
        content->List = release.List;
        MCContentFolder folder(game);
        auto plan = MCContentPlan::Make(folder, *installed, content->List, MCSha256::Of(release.ListText), sets);
        REQUIRE(plan.has_value());
        content->Plan = std::move(*plan);
        const MCContentUpdater::MCOffer offer{
            .Release = {.Number = release.List.Release, .List = MCSha256::Of(release.ListText)},
            .Content = std::move(content)};
        MCFolderSource source(release.Host.Path());
        REQUIRE(MCContentUpdater::Stage(release.Setup(), *disk, source, offer, GoOn).has_value());
        REQUIRE(MCContentUpdater::Arm(release.Setup(), *disk, offer).has_value());

        const std::filesystem::path ready = game / MCFileSystem::FromUtf8(MCContentSwap::ReadyFile);
        MCUpdateJson::MCJson journal = MCUpdateJson::MCJson::parse(Read(ready));
        REQUIRE(journal.at("record").contains(std::string(PackagesKey)));
        journal.at("record").erase(std::string(PackagesKey));
        Write(ready, journal.dump(1));
        REQUIRE(MCContentSwap::Run(*disk, game).Outcome == MCContentSwap::MCOutcome::Swapped);
        CHECK(!RecordJson(release).contains(PackagesKey));
    }
}

TEST_CASE("updater: a copy a version before the packages updated (its record names none) reads its release's packages "
          "once the host answers, and gets the definitive ones but one taken out and one over it; offline, nothing "
          "changes")
{
    MCHostedRelease release("campaign-before-packages");
    const std::filesystem::path& game = release.Game.Path();
    MCContentList::MCList list = release.List;

    for (const std::string_view id : {Dh42, Prom, LosTech, Dh42Mod})
    {
        list = WithPackage(release, std::move(list), id, "v1");
    }

    // dh42, prom and lostech09 over both definitive, dh42-mod an add-on; prom taken out (REMOVE).
    list = Laid(Laid(Laid(WithSharedHd(release, std::move(list), "v1", {Dh42}), Dh42, true), Prom, true), LosTech, true,
                {"dh42", "prom"});
    release.SetList(std::move(list));
    const MCContentUpdater::MCPackageIds takenOut = {std::string(Prom)};
    REQUIRE(
        MCContentUpdater::Choose(*MakeDisk(), game, WithHd, MCContentUpdater::MCPicked::Machine, takenOut).has_value());
    UpdateBeforePackages(release, WithHd);

    {
        const auto record = MCInstalled::Read(game);
        REQUIRE(record.has_value());
        CHECK_EQ(record->Release, release.List.Release);
        CHECK(!record->PackagesKnown);
        CHECK(record->Packages.empty());
        CHECK(record->Sets == WithHd);
    }

    // Offline: nothing listed, nothing downloads, the record as it was.
    const std::string before = RecordJson(release).dump();

    {
        MCUpdaterScope scope(release, false, [] { return UnreachableSource(); });
        MCUpdater::CheckAtStart();
        REQUIRE(FramesUntilIdle());
        CHECK(MCUpdater::CampaignPackages().empty());
        CHECK(Stage() == MCStage::None);
        CHECK(MCUpdater::HdPack().Stage == MCStage::None);
    }

    CHECK_EQ(RecordJson(release).dump(), before);

    // The host answers: the record names the list's packages, and the definitive ones come in at once, their HD and
    // the shared HD with HD, but prom, taken out, and lostech09, over it; the add-on doesn't.
    {
        MCUpdaterScope scope(release, false);
        MCUpdater::CheckAtStart();
        REQUIRE(FramesUntil([] { return ListedInCampaigns(Dh42) && Row(Dh42).Installed; }));
        REQUIRE(FramesUntilIdle());
        CHECK(Row(Dh42).Chosen);
        CHECK(Row(Dh42).Stage == MCStage::None);

        for (const std::string_view id : {Prom, Dh42Mod})
        {
            CHECK(!Row(id).Installed);
            CHECK(!Row(id).Chosen);
        }

        // Over a package taken out: not listed (SPEC-campaigns.md's Over other packages).
        CHECK(!ListedInCampaigns(LosTech));
        CHECK(Stage() == MCStage::None);
    }

    const auto record = MCInstalled::Read(game);
    REQUIRE(record.has_value());
    CHECK(record->PackagesKnown);
    CHECK(record->Packages == release.List.Packages);
    const MCContentUpdater::MCSets withDh42AndShared = {"campaign:dh42", "campaign:dh42:hd", "campaigns:hd", "game",
                                                        "hd"};
    CHECK(record->Sets == withDh42AndShared);
    CHECK_EQ(Read(game / "Campaigns" / "dh42" / "missions" / "m01.fit"), std::string("dh42 mission one, v1"));
    CHECK(std::filesystem::exists(game / "Campaigns" / "HD" / "maps" / "briefing.hda"));

    for (const std::string_view id : {Prom, LosTech, Dh42Mod})
    {
        CHECK(!std::filesystem::exists(game / "Campaigns" / MCFileSystem::FromUtf8(id)));
    }

    CHECK(TakenOut(release) == takenOut);

    // GET of prom brings it, and lostech09 over it.
    {
        MCUpdaterScope scope(release, false);
        MCUpdater::GetCampaign(Prom);
        REQUIRE(FramesUntil([] { return Row(Prom).Installed && Row(LosTech).Installed; }));
        REQUIRE(FramesUntilIdle());
    }

    CHECK(TakenOut(release).empty());
}

TEST_CASE("updater: a record a version before the packages wrote, for a release that lists none, says so once the host "
          "answers (an empty \"packages\"); the copy stays as it is")
{
    MCHostedRelease release("campaign-before-none");
    const std::filesystem::path& game = release.Game.Path();
    UpdateBeforePackages(release, WithHd);
    const std::map<std::string, std::string> files = InstallOwn(game);

    {
        MCUpdaterScope scope(release, false);
        MCUpdater::CheckAtStart();
        REQUIRE(FramesUntilIdle());
        CHECK(MCUpdater::CampaignPackages().empty());
        CHECK(Stage() == MCStage::None);
    }

    const MCUpdateJson::MCJson json = RecordJson(release);
    REQUIRE(json.contains(PackagesKey));
    CHECK(json.at(std::string(PackagesKey)) == MCUpdateJson::MCJson::array());
    const auto record = MCInstalled::Read(game);
    REQUIRE(record.has_value());
    CHECK(record->PackagesKnown);
    CHECK(record->Sets == WithHd);
    CHECK(!release.Armed());
    CHECK(InstallOwn(game) == files);
}

namespace
{
    /// <summary>How long the trial's tool waits for a step's work: a real package over http, a real copy's hashes.</summary>
    constexpr std::chrono::seconds TrialWait{600};

    /// <summary>A package's row as the tool prints it.</summary>
    std::string Shown(const MCUpdater::MCCampaignPackage& row)
    {
        return std::format("{} {} ({} bytes): {}{}, stage {}, {} of {} bytes", row.Id, row.Version, row.Bytes,
                           row.Installed ? "installed" : "not installed", row.Chosen ? ", chosen" : "",
                           static_cast<int>(row.Stage), row.Received, row.Expected);
    }
}

/// <summary>
/// Tool, for a trial (tools/release/trial/campaign_trial.sh): <c>--campaign-step get:&lt;id&gt;|update|remove:&lt;id&gt;
/// --campaign-game &lt;game folder&gt; --campaign-user &lt;user folder&gt; --campaign-build &lt;build&gt; --content-host
/// &lt;http address&gt; --root-key &lt;base64&gt;</c> takes a fan campaign's package through one step as CAMPAIGNS and
/// UPDATE do, with the game's own updater (main/MCUpdater.h), against a release the release script made, hosted on this
/// machine (serve.py): the start's check, then GET (in at once), INSTALL on the update found and the next start's swap,
/// or REMOVE. It holds the game's lock as a running game does, and runs as the build given. Prints what it did.
/// </summary>
TEST_CASE_ISOLATED("tool: --campaign-step takes a fan campaign's package through GET, an update or REMOVE")
{
    const std::optional<std::string_view> step = MCTest::Option("campaign-step");

    if (!step.has_value())
    {
        return;
    }

    const std::optional<std::string_view> gameOption = MCTest::Option("campaign-game");
    const std::optional<std::string_view> userOption = MCTest::Option("campaign-user");
    const std::optional<std::string_view> buildOption = MCTest::Option("campaign-build");
    const std::optional<std::string_view> hostOption = MCTest::Option("content-host");
    const std::optional<std::string_view> rootOption = MCTest::Option("root-key");
    REQUIRE(gameOption.has_value());
    REQUIRE(userOption.has_value());
    REQUIRE(buildOption.has_value());
    REQUIRE(hostOption.has_value());
    REQUIRE(rootOption.has_value());
    const std::optional<MCSignedFile::MCPublicKey> root = MCSignedFile::KeyFromBase64(*rootOption);
    REQUIRE(root.has_value());
    uint64_t build = 0;
    REQUIRE(std::from_chars(buildOption->data(), buildOption->data() + buildOption->size(), build).ec == std::errc());
    const std::filesystem::path game = MCFileSystem::FromUtf8(*gameOption);
    const MCContentUpdater::MCSetup setup{.GameFolder = game,
                                          .UserFolder = MCFileSystem::FromUtf8(*userOption),
                                          .RootKeys = {*root},
                                          .Platform = "mac",
                                          .RunningBuild = build,
                                          .RunningVersion = std::format("trial ({})", build)};
    const std::unique_ptr<MCUpdateLock> lock = MCUpdateLock::Open(game, MCUpdateLock::GameLock);
    REQUIRE(lock != nullptr);
    REQUIRE(lock->TryShared());
    MCUpdater::SetContent(setup,
                          [host = std::string(*hostOption)]() -> std::unique_ptr<MCContentStage::MCSource>
                          {
                              auto made = MCHttpSource::Make(host, MCMakeHttpGet);

                              if (!made)
                              {
                                  std::cout << std::format("  {}\n", made.error());
                                  return nullptr;
                              }

                              return std::move(*made);
                          });
    MCUpdater::SetGameLock(*lock);
    const auto row = [](std::string_view id)
    {
        const auto& packages = MCUpdater::CampaignPackages();
        const auto found = std::ranges::find(packages, id, &MCUpdater::MCCampaignPackage::Id);
        REQUIRE(found != packages.end());
        return *found;
    };

    const auto start = std::chrono::steady_clock::now();
    const auto seconds = [&]
    { return std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count(); };
    MCUpdater::CheckAtStart();

    if (*step == "update")
    {
        REQUIRE(FramesUntil([] { return Stage() == MCStage::Found || !MCUpdater::Working(); }, TrialWait));
        REQUIRE(Stage() == MCStage::Found);
        std::cout << std::format("  update found: {}, {} bytes ({:.1f} s)\n", MCUpdater::Status().Version,
                                 MCUpdater::Status().Expected, seconds());
        MCUpdater::Answer(MCAnswer::Install);
        REQUIRE(FramesUntil([] { return Stage() == MCStage::Ready || Stage() == MCStage::Failed; }, TrialWait));
        std::cout << std::format("  {} ({:.1f} s)\n", Stage() == MCStage::Ready ? "ready" : MCUpdater::Status().Error,
                                 seconds());
        REQUIRE(Stage() == MCStage::Ready);
        MCUpdater::SetGameLock(std::nullopt);
        MCUpdater::ClearContent();
        lock->Release();
        // The next start's swap, as RESTART's.
        const MCContentSwap::MCResult swapped = MCContentSwap::Run(*MakeDisk(), game);
        REQUIRE(swapped.Outcome == MCContentSwap::MCOutcome::Swapped);
        std::cout << std::format("  swapped in at the next start ({:.1f} s)\n", seconds());
    }
    else
    {
        REQUIRE(FramesUntil([] { return !MCUpdater::Working(); }, TrialWait));
        const bool get = step->starts_with("get:");
        REQUIRE((get || step->starts_with("remove:")));
        const std::string_view id = step->substr(step->find(':') + 1);
        std::cout << std::format("  before: {}\n", Shown(row(id)));

        if (get)
        {
            MCUpdater::GetCampaign(id);
        }
        else
        {
            MCUpdater::RemoveCampaign(id);
        }

        REQUIRE(FramesUntil([] { return !MCUpdater::Working(); }, TrialWait));
        const MCUpdater::MCCampaignPackage after = row(id);
        std::cout << std::format("  after {}: {} ({:.1f} s)\n", get ? "GET" : "REMOVE", Shown(after), seconds());
        CHECK(after.Installed == get);
        CHECK(after.Stage == MCStage::None);
        MCUpdater::SetGameLock(std::nullopt);
        MCUpdater::ClearContent();
    }

    const auto record = MCInstalled::Read(game);
    REQUIRE(record.has_value());
    std::string sets;

    for (const std::string& set : record->Sets)
    {
        sets += (sets.empty() ? "" : ", ") + set;
    }

    std::cout << std::format("  installed: release {}, sets {}\n", record->Release, sets);
}
