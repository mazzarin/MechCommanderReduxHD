#include "stdafx.h"
#include "MCAppImageBackend.h"
#include "logistics/MCUpdateModel.h"
#include "platform/MCFileSystem.h"
#include "update/MCUpdateDisk.h"
#include "update/MCUpdateJson.h"
#include "update/MCUpdateLock.h"

namespace
{
    constexpr std::string_view BuildKey = "build";

    std::filesystem::path RefusedPath(const std::filesystem::path& gameFolder)
    {
        return gameFolder / MCFileSystem::FromUtf8(MCAppImageBackend::RefusedFile);
    }

    /// <summary>The build noted as one that doesn't run here, or none.</summary>
    std::optional<uint64_t> RefusedBuild(const std::filesystem::path& gameFolder)
    {
        const auto noted = MCUpdateJson::ReadFile(
            *MakeDisk(), RefusedPath(gameFolder),
            [](std::string_view text)
            {
                return MCUpdateJson::Read(MCAppImageBackend::RefusedFile,
                                          [&] { return MCUpdateJson::Count(MCUpdateJson::Object(text), BuildKey); });
            });

        if (!noted)
        {
            SDL_Log("Updater: the build that didn't run here can't be read: %s", noted.error().c_str());
            return std::nullopt;
        }

        return *noted;
    }

    void NoteRefused(MCUpdateDisk& disk, const std::filesystem::path& gameFolder, uint64_t build)
    {
        if (!WriteDurably(disk, gameFolder, RefusedPath(gameFolder), MCUpdateJson::MCJson{{BuildKey, build}}.dump(1)))
        {
            SDL_Log("Updater: build %llu isn't noted as one that doesn't run here",
                    static_cast<unsigned long long>(build));
        }
    }

    void ForgetRefused(MCUpdateDisk& disk, const std::filesystem::path& gameFolder)
    {
        if (const std::filesystem::path path = RefusedPath(gameFolder); disk.Stat(path).Exists && !disk.Remove(path))
        {
            SDL_Log("Updater: %s can't be deleted", MCFileSystem::ToUtf8(path).c_str());
        }
    }

    /// <summary>
    /// The AppImage's lock (MCAppImage::LockName), taken by the download's thread once the new file is ready to go in,
    /// and let go once it's in or given up.
    /// </summary>
    struct MCHeld
    {
        std::unique_ptr<MCUpdateLock> Lock;
        /// <summary>The download as it was tried; none when the new file was in already.</summary>
        std::optional<MCAppImage::MCMark> Tried;
    };

    /// <summary>What an update of the AppImage needs, for the threads that work on it.</summary>
    struct MCWork
    {
        MCAppImage::MCFile File;
        std::filesystem::path GameFolder;
        MCReleaseFile::MCProgram Program;
        /// <summary>The new version and the one running, without their builds ("0.9.6").</summary>
        std::string Version;
        std::string Running;
        MCProgramDownload::MCSourceFor Sources;
        MCAppImage::MCWaits Waits;
        std::shared_ptr<MCHeld> Held;

        MCAppImage::MCNew Wanted() const
        {
            return {.Build = Program.Build, .Size = Program.Size, .Sha256 = *Program.Sha256};
        }
    };

    /// <summary>
    /// The AppImage's lock, waited for while another copy started from it downloads (the page says so), or why there's
    /// none.
    /// </summary>
    std::expected<std::unique_ptr<MCUpdateLock>, std::string> TakeLock(const MCAppImage::MCFile& file,
                                                                       MCProgramDownload::MCDownload& download,
                                                                       const std::stop_token& stop)
    {
        const std::filesystem::path folder = file.Path.parent_path();
        std::unique_ptr<MCUpdateLock> lock = MCUpdateLock::Open(folder, MCAppImage::LockName(file));

        if (lock == nullptr)
        {
            return std::unexpected(std::format("{} can't be written to", MCFileSystem::ToUtf8(folder)));
        }

        for (bool waits = false; !lock->TryExclusive(); waits = true)
        {
            if (lock->CantLock())
            {
                return std::unexpected(std::format("{} can't be locked", MCAppImage::LockName(file)));
            }

            if (stop.stop_requested())
            {
                return std::unexpected("stopped");
            }

            if (!waits)
            {
                SDL_Log("Updater: another copy of the game downloads the AppImage: this one waits for it");
                download.WaitForAnother(true);
            }

            std::this_thread::sleep_for(MCUpdateLock::RetryEvery);
        }

        download.WaitForAnother(false);
        return lock;
    }

    /// <summary>
    /// On the download's thread: the new AppImage beside the old, whole, checked and tried, its lock held; or the one
    /// another copy put in found in its place.
    /// </summary>
    std::expected<void, std::string> Fetch(const MCWork& work, MCProgramDownload::MCDownload& download,
                                           const std::stop_token& stop)
    {
        using MCAppImage::MCThere;
        using MCKind = MCAppImage::MCFailedTry::MCKind;
        const std::unique_ptr<MCUpdateDisk> disk = MakeDisk();
        const MCAppImage::MCNew wanted = work.Wanted();

        // Before the lock, which would make a folder moved away again.
        if (MCAppImage::There(*disk, work.File, wanted) == MCThere::Other)
        {
            return std::unexpected(std::string(MCAppImage::MovedText));
        }

        auto lock = TakeLock(work.File, download, stop);

        if (!lock)
        {
            return std::unexpected(lock.error());
        }

        switch (MCAppImage::There(*disk, work.File, wanted))
        {
            case MCThere::Started:
                break;
            case MCThere::New:
            {
                SDL_Log("Updater: build %llu's AppImage is in already", static_cast<unsigned long long>(wanted.Build));
                work.Held->Lock = std::move(*lock);
                return {};
            }
            case MCThere::Other:
                return std::unexpected(std::string(MCAppImage::MovedText));
        }

        if (auto cleared = MCAppImage::ClearParts(work.File, wanted.Build); !cleared)
        {
            return cleared;
        }

        const std::filesystem::path part = MCAppImage::PartPath(work.File, wanted.Build);

        if (auto fetched = MCProgramDownload::FetchFile(*disk, work.Program, part, work.Sources, download, stop);
            !fetched)
        {
            return fetched;
        }

        const auto tried = MCAppImage::Try(*disk, work.File, wanted, work.Waits, stop);

        if (tried)
        {
            work.Held->Tried = *tried;
            work.Held->Lock = std::move(*lock);
            return {};
        }

        if (tried.error().Kind == MCKind::Stopped)
        {
            return std::unexpected("stopped");
        }

        // This moment's fault, not the new version's: RETRY goes on from what's downloaded.
        if (tried.error().Kind == MCKind::Failed)
        {
            return std::unexpected(MCAppImage::There(*disk, work.File, wanted) == MCThere::Started
                                       ? tried.error().Why
                                       : std::string(MCAppImage::MovedText));
        }

        MCAppImage::DropPart(work.File, wanted.Build);
        NoteRefused(*disk, work.GameFolder, wanted.Build);
        return std::unexpected(std::format(MCAppImage::RefusedFormat, work.Version, work.Running));
    }

    /// <summary>The backend: the AppImage, as the shared download brings it (update/MCProgramDownload.h), put in place.</summary>
    class MCBackend final : public MCProgramDownload
    {
    public:
        MCBackend(MCAppImage::MCFile file, std::filesystem::path gameFolder, std::string runningVersion,
                  MCSourceFor sources, MCAppImage::MCWaits waits)
            : MCProgramDownload(std::move(runningVersion), {})
            , _File(std::move(file))
            , _GameFolder(std::move(gameFolder))
            , _Sources(std::move(sources))
            , _Waits(waits)
        {
        }

        /// <summary>The build that didn't run here waits for the player's INSTALL.</summary>
        bool ComesByItself() override { return RefusedBuild(_GameFolder) != Program().Build; }

        std::function<std::string()> InstallNow([[maybe_unused]] std::string_view version) override
        {
            if (State() != MCState::Ready)
            {
                return {};
            }

            return [work = Work()]
            {
                const std::unique_ptr<MCUpdateDisk> disk = MakeDisk();
                const auto placed = MCAppImage::PutInPlace(*disk, work.File, work.Wanted(), work.Held->Tried);
                work.Held->Lock.reset();

                if (!placed)
                {
                    return placed.error();
                }

                SDL_Log("Updater: build %llu's AppImage is in place",
                        static_cast<unsigned long long>(work.Program.Build));
                ForgetRefused(*disk, work.GameFolder);
                return std::string();
            };
        }

        /// <summary>In place before the content is armed: the next start is the new program's, RESTART's too.</summary>
        MCUpdater::MCGoesIn GoesIn() override { return MCUpdater::MCGoesIn::NextStart; }

    protected:
        std::string Problem(const MCReleaseFile::MCProgram& program) override
        {
            if (!program.Sha256 || program.Size == 0)
            {
                return std::string(NoSizeText);
            }

            const auto split = Split(program.Url);
            return split ? std::string() : split.error();
        }

        std::string_view DownloadName() const override { return "AppImage"; }
        uint64_t DownloadSize() const override { return Program().Size; }

        MCFetch Fetching() override
        {
            _Held = std::make_shared<MCHeld>();
            return [work = Work()](MCDownload& download, const std::stop_token& stop)
            { return Fetch(work, download, stop); };
        }

        /// <summary>What's downloaded stays for the next try; the lock goes.</summary>
        void Dropped() override { _Held.reset(); }

    private:
        MCWork Work()
        {
            return {.File = _File,
                    .GameFolder = _GameFolder,
                    .Program = Program(),
                    .Version = Version(),
                    .Running = std::string(ReleaseOf(RunningVersion())),
                    .Sources = _Sources,
                    .Waits = _Waits,
                    .Held = _Held};
        }

        MCAppImage::MCFile _File;
        std::filesystem::path _GameFolder;
        MCSourceFor _Sources;
        MCAppImage::MCWaits _Waits;
        std::shared_ptr<MCHeld> _Held;
    };
}

std::unique_ptr<MCUpdater::MCBackend> MCAppImageBackend::Make(MCAppImage::MCFile file, std::filesystem::path gameFolder,
                                                              std::string runningVersion,
                                                              MCProgramDownload::MCSourceFor sources,
                                                              MCAppImage::MCWaits waits)
{
    return std::make_unique<MCBackend>(std::move(file), std::move(gameFolder), std::move(runningVersion),
                                       std::move(sources), waits);
}

std::string MCAppImageBackend::NotStartedText(const MCUpdater::MCStatus& update)
{
    // Ready until the update's own RESTART, which makes it Installing.
    const bool isIn = update.Stage == MCUpdater::MCStage::Ready || update.Stage == MCUpdater::MCStage::Installing;
    return isIn && update.Brings == MCUpdater::MCBrings::Version
               ? std::format(MCAppImage::NotStartedFormat, ReleaseOf(update.Version))
               : std::string(MCAppImage::NotStartedText);
}
