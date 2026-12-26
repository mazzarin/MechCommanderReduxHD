#include "stdafx.h"
#include "update/MCSetupBackend.h"
#include "platform/MCFileSystem.h"
#include "update/MCProgramDownload.h"
#include "update/MCReleaseFile.h"
#include "update/MCUpdateDisk.h"
#include "update/MCUpdateJson.h"
#include "update/MCUpdateLock.h"

namespace
{
    /// <summary>The armed record's keys.</summary>
    constexpr std::string_view BuildKey = "build";
    constexpr std::string_view Sha256Key = "sha256";
    constexpr std::string_view ArgumentsKey = "arguments";
    constexpr std::string_view VersionKey = "version";

    /// <summary>A setup's file in the program folder: its build between these.</summary>
    constexpr std::string_view SetupPrefix = "setup-";
    constexpr std::string_view SetupSuffix = ".exe";

    /// <summary>The setup armed: its build, hash, the arguments that run it silently, and its release's version.</summary>
    struct MCArmed
    {
        uint64_t Build = 0;
        MCSha256::MCDigest Sha256{};
        std::string Arguments;
        std::string Version;
    };

    std::filesystem::path In(const std::filesystem::path& gameFolder, std::string_view relative)
    {
        return gameFolder / MCFileSystem::FromUtf8(relative);
    }

    /// <summary>The setup's file for <paramref name="build"/>, in the program folder.</summary>
    std::filesystem::path SetupPath(const std::filesystem::path& gameFolder, uint64_t build)
    {
        return In(gameFolder, MCSetupBackend::ProgramFolder) /
               MCFileSystem::FromUtf8(std::format("{}{}{}", SetupPrefix, build, SetupSuffix));
    }

    std::string ArmedText(const MCArmed& armed)
    {
        return MCUpdateJson::MCJson{{BuildKey, armed.Build},
                                    {Sha256Key, MCSha256::Hex(armed.Sha256)},
                                    {ArgumentsKey, armed.Arguments},
                                    {VersionKey, armed.Version}}
            .dump(1);
    }

    /// <summary>The setup armed, none, or why the record can't be read.</summary>
    std::expected<std::optional<MCArmed>, std::string> ReadArmed(const std::filesystem::path& gameFolder)
    {
        const std::unique_ptr<MCUpdateDisk> disk = MakeDisk();
        return MCUpdateJson::ReadFile(*disk, In(gameFolder, MCSetupBackend::ArmedFile),
                                      [](std::string_view text)
                                      {
                                          return MCUpdateJson::Read(
                                              MCSetupBackend::ArmedFile,
                                              [&]
                                              {
                                                  const MCUpdateJson::MCJson json = MCUpdateJson::Object(text);
                                                  return MCArmed{.Build = MCUpdateJson::Count(json, BuildKey),
                                                                 .Sha256 = MCUpdateJson::Digest(json, Sha256Key),
                                                                 .Arguments = MCUpdateJson::Text(json, ArgumentsKey),
                                                                 .Version = MCUpdateJson::TextOr(json, VersionKey, "")};
                                              });
                                      });
    }

    /// <summary>Forgets the setup armed: it ran, or isn't to.</summary>
    void Disarm(const std::filesystem::path& gameFolder)
    {
        std::error_code error;
        std::filesystem::remove(In(gameFolder, MCSetupBackend::ArmedFile), error);

        if (error)
        {
            SDL_Log("Updater: the armed setup's record can't be removed: %s", error.message().c_str());
        }
    }

    /// <summary>
    /// The arguments the setup runs with: release.json's silent ones, and the copy's own folder (Inno Setup's /DIR), in
    /// full and with no separator before its closing quote, so it installs there and nowhere else, whatever install it
    /// registered before.
    /// </summary>
    std::string SetupArguments(const MCReleaseFile::MCProgram& program, const std::filesystem::path& gameFolder)
    {
        return std::format("{} /DIR=\"{}\"", program.Silent,
                           MCFileSystem::ToUtf8(MCSetupBackend::NamedFolder(gameFolder)));
    }

    /// <summary>
    /// What's wrong with <paramref name="program"/> as release.json gives it, or empty: its files' zip, when <paramref
    /// name="swaps"/> (the game puts them in itself), else its setup.
    /// </summary>
    std::string ProblemWith(const MCReleaseFile::MCProgram& program, bool swaps)
    {
        if (swaps)
        {
            const auto split = MCProgramDownload::Split(program.Zip->Url);
            return program.Zip->Size == 0 ? "release.json gives the program's zip no size"
                   : split                ? std::string()
                                          : split.error();
        }

        if (!program.Sha256 || program.Size == 0)
        {
            return "release.json gives the program no size or SHA-256";
        }

        if (program.Silent.empty())
        {
            return "release.json gives no way to run the program's setup silently";
        }

        const auto split = MCProgramDownload::Split(program.Url);
        return split ? std::string() : split.error();
    }

    /// <summary>
    /// On the download's thread: <paramref name="program"/>'s files staged from its zip (update/MCProgramSwap.h), to be
    /// put in place as the update is armed.
    /// </summary>
    std::expected<void, std::string> FetchFiles(const std::filesystem::path& gameFolder,
                                                const MCReleaseFile::MCProgram& program,
                                                const MCSetupBackend::MCSourceFor& sources,
                                                MCProgramDownload::MCDownload& download, const std::stop_token& stop)
    {
        auto hosted = MCProgramDownload::HostedAt(program.Zip->Url, sources);

        if (!hosted)
        {
            return std::unexpected(hosted.error());
        }

        // Let go of (Later, a new check) ends the download at once, even while the host sends nothing.
        const std::stop_callback cancel(stop, [&] { hosted->Source->Cancel(); });
        return MCProgramSwap::Stage(*MakeDisk(), *hosted->Source, hosted->Name, gameFolder, program,
                                    MCProgramDownload::CountInto(download, stop));
    }

    /// <summary>
    /// On the download's thread: <paramref name="program"/>'s setup fetched (resumed when cut off before), checked
    /// against release.json, asked whether the system runs it, and armed as release <paramref name="version"/>'s.
    /// </summary>
    std::expected<void, std::string> FetchSetup(
        const std::filesystem::path& gameFolder, const MCReleaseFile::MCProgram& program, std::string_view version,
        const MCSetupBackend::MCSourceFor& sources,
        const std::function<std::string(const std::filesystem::path&)>& runnable,
        MCProgramDownload::MCDownload& download, const std::stop_token& stop)
    {
        const std::filesystem::path setup = SetupPath(gameFolder, program.Build);
        const std::unique_ptr<MCUpdateDisk> disk = MakeDisk();

        // Its bytes are on the disk before it's armed; the armed record's durable write flushes their folder.
        if (auto fetched = MCProgramDownload::FetchFile(*disk, program, setup, sources, download, stop); !fetched)
        {
            return fetched;
        }

        if (const std::string refused = runnable ? runnable(setup) : std::string(); !refused.empty())
        {
            return std::unexpected(refused);
        }

        // Let go of meanwhile (Later): never armed.
        if (stop.stop_requested())
        {
            return std::unexpected("stopped");
        }

        const MCArmed armed{.Build = program.Build,
                            .Sha256 = *program.Sha256,
                            .Arguments = SetupArguments(program, gameFolder),
                            .Version = std::string(version)};

        if (!WriteDurably(*disk, gameFolder, In(gameFolder, MCSetupBackend::ArmedFile), ArmedText(armed)))
        {
            return std::unexpected(std::format("{} can't be written", MCSetupBackend::ArmedFile));
        }

        return {};
    }

    /// <summary>Removes the setups for <paramref name="runningBuild"/> and older, and their folder once it's empty.</summary>
    void ClearDone(const std::filesystem::path& gameFolder, uint64_t runningBuild)
    {
        const std::filesystem::path folder = In(gameFolder, MCSetupBackend::ProgramFolder);
        std::error_code error;

        if (!std::filesystem::is_directory(folder, error))
        {
            return;
        }

        std::vector<std::filesystem::path> done;

        for (const std::filesystem::directory_entry& entry : std::filesystem::directory_iterator(folder, error))
        {
            const std::string name = MCFileSystem::ToUtf8(entry.path().filename());
            uint64_t build = 0;

            if (name.starts_with(SetupPrefix) && name.ends_with(SetupSuffix))
            {
                const std::string_view digits(name.data() + SetupPrefix.size(),
                                              name.size() - SetupPrefix.size() - SetupSuffix.size());
                const auto [end, failed] = std::from_chars(digits.data(), digits.data() + digits.size(), build);

                if (failed == std::errc() && end == digits.data() + digits.size() && build <= runningBuild)
                {
                    done.push_back(entry.path());
                }
            }
        }

        for (const std::filesystem::path& path : done)
        {
            std::filesystem::remove(path, error);

            // A setup still running (it started this game) holds its file: the next start tries again.
            if (error)
            {
                SDL_Log("Updater: %s can't be removed yet: %s", MCFileSystem::ToUtf8(path).c_str(),
                        error.message().c_str());
            }
        }

        std::filesystem::remove(folder, error);
    }

    /// <summary>
    /// The backend: the program's setup or its files, as the shared download brings them (update/MCProgramDownload.h),
    /// and what puts them in.
    /// </summary>
    class MCBackend final : public MCProgramDownload
    {
    public:
        MCBackend(std::filesystem::path gameFolder, std::string runningVersion, MCSetupBackend::MCSourceFor sources,
                  MCSetupBackend::MCPlatform platform)
            : MCProgramDownload(std::move(runningVersion), platform.Quit)
            , _GameFolder(std::move(gameFolder))
            , _Sources(std::move(sources))
            , _Platform(std::move(platform))
        {
        }

        void Quit() override
        {
            MCProgramDownload::Quit();

            // The program's files are in already (InstallNow): nothing runs as the game ends.
            if (_Swaps || (State() != MCState::Ready && State() != MCState::Installing))
            {
                return;
            }

            // Started here, the setup would end with the game (a lobby's job): it stays armed for a start that can.
            if (!MCUpdater::CanStartAgain())
            {
                SDL_Log("Updater: build %llu's setup stays armed: it runs at a start the player makes",
                        static_cast<unsigned long long>(Program().Build));
                return;
            }

            const std::filesystem::path setup = SetupPath(_GameFolder, Program().Build);
            const std::string failed = _Platform.Start
                                           ? _Platform.Start(setup, SetupArguments(Program(), _GameFolder), Restarts())
                                           : std::string("this build can't run a setup");

            if (!failed.empty())
            {
                SDL_Log("Updater: build %llu's setup didn't start (%s); the next start tries again",
                        static_cast<unsigned long long>(Program().Build), failed.c_str());
                return;
            }

            SDL_Log("Updater: build %llu's setup installs it as the game ends",
                    static_cast<unsigned long long>(Program().Build));
            Disarm(_GameFolder);
        }

        std::function<std::string()> InstallNow(std::string_view version) override
        {
            if (!_Swaps || State() != MCState::Ready)
            {
                return {};
            }

            return [folder = _GameFolder, program = Program(), shown = std::string(version),
                    platform = MCSetupBackend::SwapPlatform(_Platform)]
            {
                const auto swapped = MCProgramSwap::Swap(*MakeDisk(), folder, program, shown, platform);
                return swapped ? std::string() : swapped.error();
            };
        }

        MCUpdater::MCGoesIn GoesIn() override
        {
            if (_Swaps)
            {
                return MCUpdater::MCGoesIn::NextStart;
            }

            return MCUpdater::CanStartAgain() ? MCUpdater::MCGoesIn::AsItQuits : MCUpdater::MCGoesIn::PlayersStart;
        }

    protected:
        std::string Problem(const MCReleaseFile::MCProgram& program) override
        {
            // The program's files put in place by the game: in a copy of the player's own, and where the setup's work
            // is as the copy's setup left it.
            _Swaps = MCProgramSwap::Swaps(*MakeDisk(), _GameFolder, _Platform.SetupOwns, program);
            return ProblemWith(program, _Swaps);
        }

        std::string_view DownloadName() const override { return _Swaps ? "files" : "setup"; }

        /// <summary>What the program's download is: its files' zip, or its setup.</summary>
        uint64_t DownloadSize() const override { return _Swaps ? Program().Zip->Size : Program().Size; }

        MCFetch Fetching() override
        {
            return [folder = _GameFolder, program = Program(), version = Version(), sources = _Sources,
                    runnable = _Platform.Runnable, swaps = _Swaps](MCDownload& download, const std::stop_token& stop)
            {
                return swaps ? FetchFiles(folder, program, sources, download, stop)
                             : FetchSetup(folder, program, version, sources, runnable, download, stop);
            };
        }

        /// <summary>The setup isn't run.</summary>
        void Dropped() override { Disarm(_GameFolder); }

    private:
        std::filesystem::path _GameFolder;
        MCSetupBackend::MCSourceFor _Sources;
        MCSetupBackend::MCPlatform _Platform;
        /// <summary>The program's files go in by the swap (update/MCProgramSwap.h), not its setup.</summary>
        bool _Swaps = false;
    };
}

std::unique_ptr<MCUpdater::MCBackend> MCSetupBackend::Make(std::filesystem::path gameFolder, std::string runningVersion,
                                                           MCSourceFor sources, MCPlatform platform)
{
    return std::make_unique<MCBackend>(std::move(gameFolder), std::move(runningVersion), std::move(sources),
                                       std::move(platform));
}

MCProgramSwap::MCPlatform MCSetupBackend::SwapPlatform(const MCPlatform& platform)
{
    return {.Runnable = platform.Runnable, .ShowVersion = platform.ShowVersion};
}

std::filesystem::path MCSetupBackend::NamedFolder(const std::filesystem::path& gameFolder)
{
    std::error_code error;
    std::filesystem::path folder = std::filesystem::absolute(gameFolder, error);

    if (error)
    {
        SDL_Log("Updater: %s's full path is unknown (%s): the setup is given it as it is",
                MCFileSystem::ToUtf8(gameFolder).c_str(), error.message().c_str());
        folder = gameFolder;
    }

    folder = folder.lexically_normal();

    // "C:\Games\Redux\" names the folder "C:\Games\Redux" (a drive's root keeps its separator).
    if (!folder.has_filename() && folder.has_relative_path())
    {
        folder = folder.parent_path();
    }

    return folder;
}

bool MCSetupBackend::RunLeftOver(const std::filesystem::path& gameFolder, uint64_t runningBuild,
                                 const MCPlatform& platform, bool canStart)
{
    // Held exclusive throughout, from before the armed record is read until the setup has started: no other copy plays,
    // arms or runs one meanwhile. Another copy running is at its own update's READY, or playing on: the setup waits
    // for it to quit.
    const std::unique_ptr<MCUpdateLock> lock = MCUpdateLock::Open(gameFolder, MCUpdateLock::GameLock);

    if (lock == nullptr || !lock->TryExclusive())
    {
        return false;
    }

    const auto armed = ReadArmed(gameFolder);

    if (!armed)
    {
        SDL_Log("Updater: the armed setup's record can't be read (%s): it's dropped", armed.error().c_str());
        Disarm(gameFolder);
    }

    if (!armed || !*armed || (*armed)->Build <= runningBuild)
    {
        if (armed && *armed)
        {
            Disarm(gameFolder);
        }

        ClearDone(gameFolder, runningBuild);
        return false;
    }

    // Started now, it would end with this game (a lobby's job): it waits, armed, for a start that can run it.
    if (!canStart)
    {
        SDL_Log("Updater: build %llu's armed setup waits for a start that can run it",
                static_cast<unsigned long long>((*armed)->Build));
        return false;
    }

    // Tried once: a setup that fails doesn't stop every start after it.
    const MCArmed left = **armed;
    Disarm(gameFolder);
    const std::filesystem::path setup = SetupPath(gameFolder, left.Build);
    const auto hash = MCSha256::OfFile(setup);

    if (!hash || *hash != left.Sha256)
    {
        SDL_Log("Updater: build %llu's armed setup isn't as downloaded: it's dropped",
                static_cast<unsigned long long>(left.Build));
        return false;
    }

    const std::string failed =
        platform.Start ? platform.Start(setup, left.Arguments, true) : std::string("this build can't run a setup");

    if (!failed.empty())
    {
        SDL_Log("Updater: build %llu's armed setup didn't start: %s", static_cast<unsigned long long>(left.Build),
                failed.c_str());
        return false;
    }

    SDL_Log("Updater: build %llu's setup, armed before the game last ended, installs it now",
            static_cast<unsigned long long>(left.Build));
    return true;
}

std::optional<MCSetupBackend::MCWaiting> MCSetupBackend::Waiting(std::string_view platform,
                                                                 const std::filesystem::path& gameFolder,
                                                                 uint64_t runningBuild)
{
    if (platform != MCReleaseFile::WindowsPlatform)
    {
        return std::nullopt;
    }

    const auto armed = ReadArmed(gameFolder);

    if (!armed)
    {
        SDL_Log("Updater: the armed setup's record can't be read (%s): nothing waits for it", armed.error().c_str());
        return std::nullopt;
    }

    if (!armed->has_value() || (*armed)->Build <= runningBuild)
    {
        return std::nullopt;
    }

    return MCWaiting{.Build = (*armed)->Build, .Version = (*armed)->Version};
}
