// Built without the precompiled header, as MCSetupPlace.cpp is.
#include "../MCRedux/MCHttpGet.h"
#include "../MCRedux/MCWinHttp.h"

#include <objbase.h>
#include <shellapi.h>

#include <atomic>
#include <chrono>
#include <memory>
#include <optional>
#include <thread>
#include <utility>

#include "MCInstaller.h"
#include "MCInstallerWindow.h"
#include "MCSetupPlace.h"
#include "update/MCReleaseHosts.h"

#pragma comment(lib, "ole32.lib")
#pragma comment(lib, "shell32.lib")
#pragma comment(lib, "user32.lib")

namespace
{
    using namespace MCCurrentSetup;

    /// <summary>The plain message's title, where the window can't be made.</summary>
    constexpr const wchar_t* Title = L"MechCommander Redux HD";
    /// <summary>ShellExecute's answers above this say it worked.</summary>
    constexpr INT_PTR LargestShellError = 32;
    /// <summary>How long the window waits for the setup's own (a silent one never shows any).</summary>
    constexpr std::chrono::seconds MostOpening{15};

    /// <summary>
    /// COM on this thread for as long as this lives: the painting is read and the browser opened through it, and a
    /// screen reader reads the window through it.
    /// </summary>
    class MCApartment
    {
    public:
        MCApartment() : _Made(SUCCEEDED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE))) {}

        ~MCApartment()
        {
            if (_Made)
            {
                CoUninitialize();
            }
        }

        MCApartment(const MCApartment&) = delete;
        MCApartment& operator=(const MCApartment&) = delete;

    private:
        bool _Made;
    };

    /// <summary>
    /// Downloads the setup and starts it, on a thread of its own behind its window, once the window opens it (its least
    /// time up), or at once with no window watching.
    /// </summary>
    class MCWork
    {
    public:
        MCWork(MCSetupPlace& place, const MCFrom& from, const std::wstring& arguments)
            : _Place(place), _From(from), _Arguments(arguments), _Get(MCMakeHttpGet())
        {
        }

        ~MCWork()
        {
            Cancel();
            Join();
        }

        MCWork(const MCWork&) = delete;
        MCWork& operator=(const MCWork&) = delete;

        /// <summary>
        /// Works behind <paramref name="window"/> until the setup has started, or won't, or is cancelled; the window opens
        /// it once it has been up <paramref name="least"/>.
        /// </summary>
        std::expected<MCSetupProcess, MCFailure> Show(MCInstallerWindow& window,
                                                      std::chrono::steady_clock::duration least)
        {
            _Thread = std::thread(
                [this]
                {
                    _Result = Work();

                    // A cancelled one stays so.
                    if (!Move(MCStage::Downloading, MCStage::Ended))
                    {
                        Move(MCStage::Starting, MCStage::Ended);
                    }
                });

            // Without its window (Windows couldn't make one) it works all the same.
            if (window.Made())
            {
                window.ShowProgress(
                    [this]
                    {
                        return MCInstallerStep{.Done = _Done,
                                               .Total = _Total,
                                               .Ready = _Ready,
                                               .Opening = _Opening,
                                               .Ended = _Stage == MCStage::Ended};
                    },
                    [this] { return Cancel(); }, [this] { return Move(MCStage::Downloading, MCStage::Starting); },
                    least);
            }

            // Nobody watches from here (no window, or one whose timer Windows refused): a setup that's in opens now.
            _Unwatched = true;
            Join();

            if (_Stage == MCStage::Cancelled)
            {
                return std::unexpected(MCFailure{.Problem = MCProblem::Stopped});
            }

            return std::move(_Result);
        }

    private:
        /// <summary>How far it is. Only a download can be cancelled, and nothing cancelled goes on to start.</summary>
        enum class MCStage : uint8_t
        {
            Downloading,
            Cancelled,
            Starting,
            Ended,
        };

        void Join()
        {
            if (_Thread.joinable())
            {
                _Thread.join();
            }
        }

        std::expected<MCSetupProcess, MCFailure> Work()
        {
            MCSetupPlace::ClearOld();
            const auto checked = Fetch(*_Get, _Place, _From,
                                       [this](const MCProgress& progress)
                                       {
                                           // A step between two addresses has nothing new to show.
                                           if (progress.Total != 0)
                                           {
                                               _Total = progress.Total;
                                               _Done = progress.Done;
                                           }

                                           return _Stage == MCStage::Downloading;
                                       });

            if (!checked)
            {
                // Now, not once the window has been answered: a full disk needs the room, and TRY AGAIN mustn't wait.
                _Place.Clear();
                return std::unexpected(checked.error());
            }

            // Still a download the player can cancel, until the window opens it.
            _Ready = true;
            HoldUntil(std::chrono::steady_clock::time_point::max(),
                      [this] { return _Stage == MCStage::Downloading && !_Unwatched; });
            Move(MCStage::Downloading, MCStage::Starting);

            if (_Stage != MCStage::Starting)
            {
                return std::unexpected(MCFailure{.Problem = MCProblem::Stopped});
            }

            // The setup's window may come to the front, as this one did.
            AllowSetForegroundWindow(ASFW_ANY);
            _Opening = true;
            auto started = _Place.Run(*checked, _Arguments);

            if (started)
            {
                // It unpacks itself first, and Windows Security looks it over: the window stays until it has one.
                started->WaitForWindow(MostOpening);
            }
            else
            {
                _Place.Clear();
            }

            return started;
        }

        /// <summary>Goes on from one stage to another, unless it has gone on already.</summary>
        bool Move(MCStage from, MCStage to) { return _Stage.compare_exchange_strong(from, to); }

        /// <returns>
        /// Whether it's cancelled, or had failed without the window saying so yet: too late, the setup starts (or has).
        /// </returns>
        bool Cancel()
        {
            const bool failed = _Stage == MCStage::Ended && !_Result;

            if (!Move(MCStage::Downloading, MCStage::Cancelled) &&
                !(failed && Move(MCStage::Ended, MCStage::Cancelled)))
            {
                return false;
            }

            _Get->Cancel();
            return true;
        }

        MCSetupPlace& _Place;
        const MCFrom& _From;
        const std::wstring& _Arguments;
        std::unique_ptr<MCHttpSource::MCGet> _Get;
        std::thread _Thread;
        /// <summary>The thread's, until it's joined.</summary>
        std::expected<MCSetupProcess, MCFailure> _Result = std::unexpected(MCFailure{.Problem = MCProblem::Stopped});
        std::atomic<MCStage> _Stage = MCStage::Downloading;
        std::atomic<uint64_t> _Done = 0;
        std::atomic<uint64_t> _Total = 0;
        std::atomic<bool> _Ready = false;
        std::atomic<bool> _Opening = false;
        /// <summary>No window opens the setup: the thread does.</summary>
        std::atomic<bool> _Unwatched = false;
    };

    /// <summary>Opens the release's page in the player's browser.</summary>
    bool OpenDownloadPage()
    {
        const std::wstring page = MCWinHttp::Wide(MCReleaseHosts::DownloadPage);
        return reinterpret_cast<INT_PTR>(
                   ShellExecuteW(nullptr, L"open", page.c_str(), nullptr, nullptr, SW_SHOWNORMAL)) > LargestShellError;
    }

    /// <summary>Says what went wrong in one line.</summary>
    /// <returns>Whether to try again.</returns>
    bool ShowFailure(MCInstallerWindow& window, const MCFailure& failure)
    {
        const std::wstring line = MCWinHttp::Wide(Line(failure, MCSystem::Windows));
        return window.Made() ? window.ShowFailure(line, &OpenDownloadPage)
                             : MessageBoxW(nullptr, line.c_str(), Title, MB_RETRYCANCEL | MB_ICONWARNING) == IDRETRY;
    }
}

uint32_t MCInstaller::Run(const MCFrom& from, const std::wstring& arguments)
{
    const bool silent = Silent(arguments);
    std::optional<MCApartment> apartment(std::in_place);
    std::optional<MCInstallerWindow> window(std::in_place);
    // A silent install has no one watching: its setup opens as soon as it's checked.
    const std::chrono::steady_clock::duration least =
        silent ? std::chrono::steady_clock::duration::zero() : std::chrono::steady_clock::duration(ShownAtLeast);

    for (;;)
    {
        MCSetupPlace place;
        const auto setup = MCWork(place, from, arguments).Show(*window, least);

        if (setup)
        {
            // Its thread only waits from here on, which one with COM mustn't: others' calls to it would wait too.
            window.reset();
            apartment.reset();
            return setup->Wait().value_or(FailedCode);
        }

        if (setup.error().Problem == MCProblem::Stopped)
        {
            return CancelledCode;
        }

        // Nobody may be there to press a button: whoever started it has the code.
        if (silent || !ShowFailure(*window, setup.error()))
        {
            return FailedCode;
        }
    }
}
