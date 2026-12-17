// Built without the precompiled header, as MCSetupPlace.cpp is.
#include "../MCRedux/MCHttpGet.h"
#include "../MCRedux/MCWinHttp.h"

#include <commctrl.h>
#include <objbase.h>
#include <shellapi.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <format>
#include <memory>
#include <optional>
#include <thread>
#include <utility>

#include "MCInstaller.h"
#include "MCSetupPlace.h"
#include "update/MCReleaseHosts.h"

#pragma comment(lib, "comctl32.lib")
#pragma comment(lib, "ole32.lib")
#pragma comment(lib, "shell32.lib")
#pragma comment(lib, "user32.lib")

/// <summary>The module this code is in, the program or the library: its icon is there (the linker's own name).</summary>
extern "C" IMAGE_DOS_HEADER __ImageBase;

namespace
{
    using namespace MCCurrentSetup;

    constexpr const wchar_t* Title = L"MechCommander Redux HD";
    constexpr const wchar_t* Downloading = L"Downloading MechCommander Redux HD";
    constexpr const wchar_t* Finding = L"Finding the latest release";
    constexpr const wchar_t* TryAgain = L"Try again";
    constexpr const wchar_t* OpenPage = L"Open the download page";
    /// <summary>The failure's buttons (clear of Windows' own IDs, IDOK on).</summary>
    constexpr int TryAgainButton = 100;
    constexpr int OpenPageButton = 101;
    /// <summary>The icon's number in MCInstaller.rc.</summary>
    constexpr int IconResource = 1;
    constexpr WPARAM BarSteps = 1000;
    /// <summary>The windows' width in dialog units, the heading and most of the failures on one line.</summary>
    constexpr UINT DialogWidth = 260;
    constexpr double BytesPerMegabyte = 1024.0 * 1024.0;
    /// <summary>ShellExecute's answers above this say it worked.</summary>
    constexpr INT_PTR LargestShellError = 32;

    /// <summary>
    /// COM on this thread for as long as this lives: the browser is opened through it, and without it a screen reader
    /// there as one window follows another gets nothing from the second.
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

    HINSTANCE Module()
    {
        return reinterpret_cast<HINSTANCE>(&__ImageBase);
    }

    /// <summary>The game's icon at the size asked (LIM_SMALL, LIM_LARGE), or none.</summary>
    HICON Icon(int size)
    {
        HICON icon = nullptr;
        LoadIconMetric(Module(), MAKEINTRESOURCEW(IconResource), size, &icon);
        return icon;
    }

    /// <summary>A dialog of ours: the icon, the title, and a close button and Esc that cancel.</summary>
    TASKDIALOGCONFIG Dialog()
    {
        TASKDIALOGCONFIG dialog{};
        dialog.cbSize = sizeof(dialog);
        dialog.hInstance = Module();
        dialog.dwFlags = TDF_ALLOW_DIALOG_CANCELLATION | TDF_CAN_BE_MINIMIZED | TDF_USE_HICON_MAIN;
        dialog.pszWindowTitle = Title;
        dialog.cxWidth = DialogWidth;
        static const HICON Large = Icon(LIM_LARGE);
        dialog.hMainIcon = Large;
        return dialog;
    }

    /// <summary>The title bar's and taskbar's icon, which a task dialog leaves Windows' own.</summary>
    void SetIcons(HWND window)
    {
        static const HICON Small = Icon(LIM_SMALL);
        static const HICON Large = Icon(LIM_LARGE);
        SendMessageW(window, WM_SETICON, ICON_SMALL, reinterpret_cast<LPARAM>(Small));
        SendMessageW(window, WM_SETICON, ICON_BIG, reinterpret_cast<LPARAM>(Large));
    }

    /// <summary>Downloads the setup and starts it, on a thread of its own behind its window.</summary>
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

        /// <summary>Shows the window until the setup has started, or won't, or the player cancels it.</summary>
        std::expected<MCSetupProcess, MCFailure> Show()
        {
            TASKDIALOGCONFIG dialog = Dialog();
            dialog.dwFlags |= TDF_SHOW_PROGRESS_BAR | TDF_SHOW_MARQUEE_PROGRESS_BAR | TDF_CALLBACK_TIMER;
            dialog.dwCommonButtons = TDCBF_CANCEL_BUTTON;
            dialog.pszMainInstruction = Downloading;
            dialog.pszContent = Finding;
            dialog.pfCallback = &MCWork::Notify;
            dialog.lpCallbackData = reinterpret_cast<LONG_PTR>(this);

            // Without its window (Windows couldn't make one) it works all the same.
            if (FAILED(TaskDialogIndirect(&dialog, nullptr, nullptr, nullptr)))
            {
                Start();
            }

            Join();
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

        void Start()
        {
            if (!_Thread.joinable())
            {
                _Thread = std::thread(
                    [this]
                    {
                        _Result = Work();
                        _Stage = MCStage::Ended;
                    });
            }
        }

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

            if (!Move(MCStage::Starting))
            {
                return std::unexpected(MCFailure{.Problem = MCProblem::Stopped});
            }

            if (!checked)
            {
                return std::unexpected(checked.error());
            }

            // The setup's window may come to the front, as this one did.
            AllowSetForegroundWindow(ASFW_ANY);
            return _Place.Run(*checked, _Arguments);
        }

        /// <summary>Goes on from the download to <paramref name="stage"/>, unless it has gone on already.</summary>
        bool Move(MCStage stage)
        {
            MCStage from = MCStage::Downloading;
            return _Stage.compare_exchange_strong(from, stage);
        }

        /// <returns>Whether it's cancelled: too late, the setup starts (or has).</returns>
        bool Cancel()
        {
            if (!Move(MCStage::Cancelled))
            {
                return false;
            }

            _Get->Cancel();
            return true;
        }

        /// <summary>Moves the bar, and the line above it, on to where the download is.</summary>
        void Update(HWND window)
        {
            const uint64_t total = _Total;

            if (total == 0)
            {
                return;
            }

            if (!_Counting)
            {
                _Counting = true;
                SendMessageW(window, TDM_SET_MARQUEE_PROGRESS_BAR, FALSE, 0);
                SendMessageW(window, TDM_SET_PROGRESS_BAR_RANGE, 0, MAKELPARAM(0, BarSteps));
            }

            const uint64_t done = std::min<uint64_t>(_Done, total);
            SendMessageW(window, TDM_SET_PROGRESS_BAR_POS, static_cast<WPARAM>(done * BarSteps / total), 0);
            const std::wstring line = std::format(L"{:.1f} of {:.1f} MB", static_cast<double>(done) / BytesPerMegabyte,
                                                  static_cast<double>(total) / BytesPerMegabyte);
            SendMessageW(window, TDM_UPDATE_ELEMENT_TEXT, TDE_CONTENT, reinterpret_cast<LPARAM>(line.c_str()));
        }

        static HRESULT CALLBACK Notify(HWND window, UINT message, WPARAM /*value*/, LPARAM /*text*/, LONG_PTR data)
        {
            MCWork& work = *reinterpret_cast<MCWork*>(data);

            switch (message)
            {
                case TDN_CREATED:
                {
                    SetIcons(window);
                    SendMessageW(window, TDM_SET_PROGRESS_BAR_MARQUEE, TRUE, 0);
                    work.Start();
                    break;
                }
                case TDN_TIMER:
                {
                    work.Update(window);

                    if (work._Stage == MCStage::Ended)
                    {
                        SendMessageW(window, TDM_CLICK_BUTTON, IDCANCEL, 0);
                    }

                    break;
                }
                case TDN_BUTTON_CLICKED:
                    // The player's click, or the one above. While the setup starts there's nothing to cancel: the window
                    // closes once it has.
                    return work.Cancel() || work._Stage != MCStage::Starting ? S_OK : S_FALSE;
                default:
                    break;
            }

            return S_OK;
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
        /// <summary>The bar counts (the window's thread's alone).</summary>
        bool _Counting = false;
    };

    /// <summary>Opens the release's page in the player's browser.</summary>
    bool OpenDownloadPage()
    {
        const std::wstring page = MCWinHttp::Wide(MCReleaseHosts::DownloadPage);
        return reinterpret_cast<INT_PTR>(
                   ShellExecuteW(nullptr, L"open", page.c_str(), nullptr, nullptr, SW_SHOWNORMAL)) > LargestShellError;
    }

    HRESULT CALLBACK FailureNotify(HWND window, UINT message, WPARAM value, LPARAM /*text*/, LONG_PTR /*data*/)
    {
        if (message == TDN_CREATED)
        {
            SetIcons(window);
        }

        // The window stays for a browser that didn't open: there's still the other button.
        if (message == TDN_BUTTON_CLICKED && value == static_cast<WPARAM>(OpenPageButton) && !OpenDownloadPage())
        {
            return S_FALSE;
        }

        return S_OK;
    }

    /// <summary>Says what went wrong in one line.</summary>
    /// <returns>Whether to try again.</returns>
    bool ShowFailure(const MCFailure& failure)
    {
        const std::wstring line = MCWinHttp::Wide(Line(failure));
        const std::array<TASKDIALOG_BUTTON, 2> buttons = {TASKDIALOG_BUTTON{TryAgainButton, TryAgain},
                                                          TASKDIALOG_BUTTON{OpenPageButton, OpenPage}};
        TASKDIALOGCONFIG dialog = Dialog();
        dialog.pszContent = line.c_str();
        dialog.cButtons = static_cast<UINT>(buttons.size());
        dialog.pButtons = buttons.data();
        dialog.nDefaultButton = TryAgainButton;
        dialog.pfCallback = &FailureNotify;
        int pressed = 0;

        if (FAILED(TaskDialogIndirect(&dialog, &pressed, nullptr, nullptr)))
        {
            return MessageBoxW(nullptr, line.c_str(), Title, MB_RETRYCANCEL | MB_ICONWARNING) == IDRETRY;
        }

        return pressed == TryAgainButton;
    }
}

uint32_t MCInstaller::Run(const MCFrom& from, const std::wstring& arguments)
{
    std::optional<MCApartment> apartment(std::in_place);

    for (;;)
    {
        MCSetupPlace place;
        const auto setup = MCWork(place, from, arguments).Show();

        if (setup)
        {
            // Its thread only waits from here on, which one with COM mustn't: others' calls to it would wait too.
            apartment.reset();
            return setup->Wait().value_or(FailedCode);
        }

        if (setup.error().Problem == MCProblem::Stopped)
        {
            return CancelledCode;
        }

        if (!ShowFailure(setup.error()))
        {
            return FailedCode;
        }
    }
}
