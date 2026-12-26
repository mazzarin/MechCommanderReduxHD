#include "stdafx.h"
#include "update/MCProgramDownload.h"
#include "platform/MCFileSystem.h"
#include "platform/MCInput.h"
#include "update/MCUpdateDisk.h"

namespace
{
    using MCUpdater::MCAnswer;

    /// <summary>The bytes a program's file name may hold in its address: none needs escaping.</summary>
    constexpr std::string_view NameBytes = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-._~";
}

MCProgramDownload::MCProgramDownload(std::string runningVersion, std::function<void()> quit)
    : _RunningVersion(std::move(runningVersion)), _Quit(std::move(quit))
{
}

MCProgramDownload::~MCProgramDownload()
{
    StopDownload();
}

std::string MCProgramDownload::RunningVersion()
{
    return _RunningVersion;
}

void MCProgramDownload::Offered(const MCReleaseFile::MCProgram& program, std::string_view version)
{
    _Program = program;
    _Version = version;
}

void MCProgramDownload::Check(std::optional<uint64_t> build)
{
    StopDownload();
    _State = MCState::Idle;

    // Only the build release.json gives this copy: none, or another, isn't out.
    if (!build || !_Program || _Program->Build != *build)
    {
        Report([] { MCUpdater::Closed(); });
        return;
    }

    if (const std::string problem = Problem(*_Program); !problem.empty())
    {
        Report([problem] { MCUpdater::Failed(problem); });
        return;
    }

    _State = MCState::Found;
    Report([build = *build] { MCUpdater::Found(std::format("({})", build), std::string()); });
}

void MCProgramDownload::Answer(MCAnswer answer)
{
    if (answer == MCAnswer::Install && _State == MCState::Found)
    {
        StartDownload();
        return;
    }

    if (answer == MCAnswer::Install && _State == MCState::Ready)
    {
        // RESTART: the game quits, and the program goes in as it ends (Quit), then the new version starts.
        SDL_Log("Updater: build %llu installs as the game quits, then starts",
                static_cast<unsigned long long>(_Program->Build));
        _State = MCState::Installing;
        _Restart = true;
        MCUpdater::Installing();

        if (_Quit)
        {
            _Quit();
        }
        else
        {
            MCInput::PostQuitMessage();
        }

        return;
    }

    // Skip once ready (the content couldn't be armed), or Later: the program doesn't go in.
    StopDownload();

    if (_State == MCState::Ready || _State == MCState::Downloading)
    {
        Dropped();
    }

    _State = MCState::Idle;
    Report([] { MCUpdater::Closed(); });
}

void MCProgramDownload::Frame()
{
    // Reports go out a frame after what caused them, as Sparkle's do: the updater is never called back from inside its
    // own call.
    for (const std::function<void()>& report : std::exchange(_Reports, {}))
    {
        report();
    }

    if (_State != MCState::Downloading || _Download == nullptr)
    {
        return;
    }

    uint64_t received = 0;
    bool finished = false;
    bool afterAnother = false;
    std::string error;

    {
        const std::scoped_lock lock(_Download->Mutex);
        received = _Download->Received;
        finished = _Download->Finished;
        afterAnother = _Download->AfterAnother;
        error = _Download->Error;
    }

    MCUpdater::AfterAnother(afterAnother && !finished);

    if (!finished)
    {
        if (received != _Shown)
        {
            _Shown = received;
            MCUpdater::Downloading(received, DownloadSize());
        }

        return;
    }

    StopDownload();

    if (!error.empty())
    {
        _State = MCState::Idle;
        MCUpdater::Failed(error);
        return;
    }

    _State = MCState::Ready;
    MCUpdater::Downloading(DownloadSize(), DownloadSize());
    MCUpdater::Ready();
}

void MCProgramDownload::Quit()
{
    StopDownload();
}

std::expected<std::pair<std::string, std::string>, std::string> MCProgramDownload::Split(std::string_view url)
{
    const size_t slash = url.rfind('/');

    if (slash == std::string_view::npos || slash + 1 == url.size() ||
        url.find_first_not_of(NameBytes, slash + 1) != std::string_view::npos)
    {
        return std::unexpected(std::format("\"{}\" isn't a program's address the game fetches", url));
    }

    return std::pair{std::string(url.substr(0, slash)), std::string(url.substr(slash + 1))};
}

std::expected<MCProgramDownload::MCHosted, std::string> MCProgramDownload::HostedAt(std::string_view url,
                                                                                    const MCSourceFor& sources)
{
    const auto split = Split(url);

    if (!split)
    {
        return std::unexpected(split.error());
    }

    auto source = sources ? sources(split->first)
                          : std::expected<std::unique_ptr<MCContentStage::MCSource>, std::string>(
                                std::unexpected("this build has no transfer for programs"));

    if (!source)
    {
        return std::unexpected(source.error());
    }

    return MCHosted{.Source = std::move(*source), .Name = split->second};
}

std::function<bool(uint64_t)> MCProgramDownload::CountInto(MCDownload& download, const std::stop_token& stop)
{
    return [&download, stop](uint64_t bytes)
    {
        const std::scoped_lock lock(download.Mutex);
        download.Received += bytes;
        return !stop.stop_requested();
    };
}

std::expected<void, std::string> MCProgramDownload::FetchFile(MCUpdateDisk& disk,
                                                              const MCReleaseFile::MCProgram& program,
                                                              const std::filesystem::path& to,
                                                              const MCSourceFor& sources, MCDownload& download,
                                                              const std::stop_token& stop)
{
    auto hosted = HostedAt(program.Url, sources);

    if (!hosted)
    {
        return std::unexpected(hosted.error());
    }

    // Let go of (Later, a new check) ends the download at once, even while the host sends nothing.
    const std::stop_callback cancel(stop, [&] { hosted->Source->Cancel(); });
    const auto fetched = MCContentStage::FetchChecked(disk, *hosted->Source, hosted->Name, to, program.Size,
                                                      *program.Sha256, CountInto(download, stop));

    if (!fetched)
    {
        using MCKind = MCContentStage::MCFetchError::MCKind;
        return std::unexpected(fetched.error().Kind == MCKind::NotAsNamed
                                   ? std::string("the program's download isn't the one release.json names")
                                   : fetched.error().Reason);
    }

    if (!disk.FlushFile(to))
    {
        return std::unexpected(std::format("{} can't be flushed", MCFileSystem::ToUtf8(to)));
    }

    return {};
}

void MCProgramDownload::Report(std::function<void()> report)
{
    _Reports.push_back(std::move(report));
}

void MCProgramDownload::StartDownload()
{
    const std::string_view name = DownloadName();
    SDL_Log("Updater: downloading build %llu's %.*s", static_cast<unsigned long long>(_Program->Build),
            static_cast<int>(name.size()), name.data());
    _State = MCState::Downloading;
    _Shown = 0;
    _Download = std::make_shared<MCDownload>();
    _Worker = std::jthread(
        [download = _Download, fetch = Fetching()](const std::stop_token& stop)
        {
            const auto done = fetch(*download, stop);
            const std::scoped_lock lock(download->Mutex);
            download->Finished = true;

            if (!done)
            {
                download->Error = done.error();
            }
        });
}

void MCProgramDownload::StopDownload()
{
    if (_Worker.joinable())
    {
        _Worker.request_stop();
        _Worker.join();
    }

    _Download.reset();
}
