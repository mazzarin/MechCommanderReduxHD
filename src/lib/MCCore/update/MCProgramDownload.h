#pragma once

#include "main/MCUpdater.h"
#include "update/MCContentStage.h"
#include "update/MCReleaseFile.h"

#include <mutex>
#include <stop_token>
#include <thread>

/// <summary>
/// Port-only: the updater's program half where the game fetches the program itself (main/MCUpdater.h's backend): the
/// program release.json gives this copy is found, downloaded on a thread of its own, reported each frame, and ready,
/// failed or stopped. What it downloads, and how that goes in, is the system's own: Windows' setup or its files
/// (update/MCSetupBackend.h), Linux's AppImage (apps/MCRedux/MCAppImageBackend.h).
/// </summary>
class MCProgramDownload : public MCUpdater::MCBackend
{
public:
    /// <summary>A transfer to the folder at an address (https), where a program is hosted, or why there's none.</summary>
    using MCSourceFor =
        std::function<std::expected<std::unique_ptr<MCContentStage::MCSource>, std::string>(std::string_view folder)>;

    /// <summary>The download's progress and end, shared by its thread and the frames that report it.</summary>
    struct MCDownload
    {
        std::mutex Mutex;
        uint64_t Received = 0;
        bool Finished = false;
        /// <summary>What failed; empty, it's in and checked, ready to go in.</summary>
        std::string Error;
        /// <summary>Another copy of the game downloads the program: this one goes on after it (Linux).</summary>
        bool AfterAnother = false;

        void WaitForAnother(bool waits)
        {
            const std::scoped_lock lock(Mutex);
            AfterAnother = waits;
        }
    };

    /// <summary>What's wrong with a program that can't be checked.</summary>
    static constexpr std::string_view NoSizeText = "release.json gives the program no size or SHA-256";

    /// <summary>A program's hosted file: a transfer to its folder, and its name there.</summary>
    struct MCHosted
    {
        std::unique_ptr<MCContentStage::MCSource> Source;
        std::string Name;
    };

    /// <summary>
    /// The download's work, run on its thread: nothing once the program is ready to go in, or what failed. It holds
    /// copies of all it needs: nothing of the backend's is touched from there.
    /// </summary>
    using MCFetch = std::function<std::expected<void, std::string>(MCDownload& download, const std::stop_token& stop)>;

    /// <summary>
    /// The backend of a copy running version <paramref name="runningVersion"/> (as shown); <paramref name="quit"/> quits
    /// the game for RESTART (none: the input's quit, as the player closing the game).
    /// </summary>
    MCProgramDownload(std::string runningVersion, std::function<void()> quit);
    ~MCProgramDownload() override;
    MCProgramDownload(const MCProgramDownload&) = delete;
    MCProgramDownload& operator=(const MCProgramDownload&) = delete;

    std::string RunningVersion() override;
    void Offered(const MCReleaseFile::MCProgram& program, std::string_view version) override;
    void Check(std::optional<uint64_t> build) override;
    void Answer(MCUpdater::MCAnswer answer) override;
    void Frame() override;
    /// <summary>Stops a download under way; what goes in as the game ends is the system's own to add.</summary>
    void Quit() override;

    /// <summary>
    /// <paramref name="url"/> as the folder it's in and its file's name, or why it can't be fetched (a name that would
    /// need escaping, a query).
    /// </summary>
    static std::expected<std::pair<std::string, std::string>, std::string> Split(std::string_view url);

    /// <summary>The file at <paramref name="url"/>, through what <paramref name="sources"/> makes, or why there's none.</summary>
    static std::expected<MCHosted, std::string> HostedAt(std::string_view url, const MCSourceFor& sources);

    /// <summary>The download's count of bytes in, asked each piece whether to go on (not once stopped).</summary>
    static std::function<bool(uint64_t)> CountInto(MCDownload& download, const std::stop_token& stop);

    /// <summary>
    /// On the download's thread: <paramref name="program"/>'s own file fetched into <paramref name="to"/> (resumed when
    /// cut off before), checked against release.json, and its bytes flushed to the disk.
    /// </summary>
    static std::expected<void, std::string> FetchFile(MCUpdateDisk& disk, const MCReleaseFile::MCProgram& program,
                                                      const std::filesystem::path& to, const MCSourceFor& sources,
                                                      MCDownload& download, const std::stop_token& stop);

protected:
    enum class MCState : uint8_t
    {
        Idle,
        Found,
        Downloading,
        Ready,
        Installing,
    };

    /// <summary>
    /// What's wrong with <paramref name="program"/>, the one release.json gives this copy, or empty: asked each time it's
    /// found, before anything below is.
    /// </summary>
    virtual std::string Problem(const MCReleaseFile::MCProgram& program) = 0;

    /// <summary>What's downloaded of the program found: its name in the log ("setup"), and its bytes.</summary>
    virtual std::string_view DownloadName() const = 0;
    virtual uint64_t DownloadSize() const = 0;

    /// <summary>The program found's download, for its thread.</summary>
    virtual MCFetch Fetching() = 0;

    /// <summary>The program downloading, or ready, isn't to go in after all.</summary>
    virtual void Dropped() = 0;

    MCState State() const { return _State; }

    /// <summary>The program found, and its release's version ("0.9.6").</summary>
    const MCReleaseFile::MCProgram& Program() const { return *_Program; }
    const std::string& Version() const { return _Version; }

    /// <summary>RESTART was pressed: the new version starts by itself once it's in.</summary>
    bool Restarts() const { return _Restart; }

private:
    void Report(std::function<void()> report);
    void StartDownload();

    /// <summary>Stops the download under way (what's in stays, for the next try) and waits for its thread.</summary>
    void StopDownload();

    std::string _RunningVersion;
    std::function<void()> _Quit;
    std::optional<MCReleaseFile::MCProgram> _Program;
    std::string _Version;
    MCState _State = MCState::Idle;
    bool _Restart = false;
    std::vector<std::function<void()>> _Reports;
    std::shared_ptr<MCDownload> _Download;
    std::jthread _Worker;
    /// <summary>The bytes last reported.</summary>
    uint64_t _Shown = 0;
};
