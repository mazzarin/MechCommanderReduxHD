// Built without the precompiled header: windows.h and MCCore's Win32 stand-ins can't meet (mc_tests builds this too).
#ifdef _WIN32

#include "../MCRedux/MCRunRefusal.h"

#include <objbase.h>
#include <sddl.h>
#include <shellapi.h>
#include <shlobj.h>
#include <tlhelp32.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <format>
#include <random>
#include <vector>

#include "MCSetupPlace.h"

#pragma comment(lib, "advapi32.lib")
#pragma comment(lib, "ole32.lib")
#pragma comment(lib, "shell32.lib")
#pragma comment(lib, "user32.lib")

namespace
{
    using namespace MCCurrentSetup;

    /// <summary>The setup's name while it runs, which Windows' questions and Task Manager show.</summary>
    constexpr const wchar_t* FileName = L"MechCommander-Redux-HD-Setup.exe";
    /// <summary>The folder's name before the random part that makes it new.</summary>
    constexpr const wchar_t* FolderPrefix = L"MechCommander Redux HD setup ";
    constexpr int FolderTries = 16;
    constexpr size_t ReadBytes = size_t{1} << 20;
    /// <summary>
    /// A scanner may hold the file a moment after it was written, or ran: what that stops is tried again this often.
    /// </summary>
    constexpr int ScannerTries = 25;
    constexpr DWORD ScannerWaitMilliseconds = 200;
    /// <summary>A folder left by another run is old after this: no download or setup runs so long.</summary>
    constexpr std::chrono::hours OldFolder(24);

    struct MCLocalFree
    {
        void operator()(void* memory) const { LocalFree(memory); }
    };

    /// <summary>Why the download can't be written or held: Windows' <paramref name="error"/>.</summary>
    MCFailure NotSaved(DWORD error)
    {
        if (error == ERROR_DISK_FULL || error == ERROR_HANDLE_DISK_FULL)
        {
            return {.Problem = MCProblem::NoRoom, .Reason = std::format("error {}", error)};
        }

        if (MCRefusalOf(error) == MCRunRefusal::Antivirus)
        {
            return {.Problem = MCProblem::Blocked, .Reason = std::format("Windows Security, error {}", error)};
        }

        return {.Problem = MCProblem::NotSaved, .Reason = std::format("error {}", error)};
    }

    /// <summary>Why Windows didn't start the setup.</summary>
    MCFailure NotStarted(DWORD error)
    {
        switch (MCRefusalOf(error))
        {
            case MCRunRefusal::AppControl:
                return {.Problem = MCProblem::Blocked, .Reason = std::format("Smart App Control, error {}", error)};
            case MCRunRefusal::Policy:
                return {.Problem = MCProblem::Blocked, .Reason = std::format("a policy on this PC, error {}", error)};
            case MCRunRefusal::Antivirus:
                return {.Problem = MCProblem::Blocked, .Reason = std::format("Windows Security, error {}", error)};
            case MCRunRefusal::Elevation:
            case MCRunRefusal::None:
                break;
        }

        if (error == ERROR_CANCELLED)
        {
            return {.Problem = MCProblem::NotStarted, .Reason = "it needs an administrator"};
        }

        return {.Problem = MCProblem::NotStarted, .Reason = std::format("error {}", error)};
    }

    /// <summary>
    /// Who may change the folder (SDDL): Windows and administrators, and the player, whose program this is; run as an
    /// administrator, not the player's other programs, which would otherwise change what an administrator is about to run.
    /// Nothing comes down from the folder above.
    /// </summary>
    std::expected<std::wstring, DWORD> FolderAccess()
    {
        HANDLE opened = nullptr;

        if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &opened))
        {
            return std::unexpected(GetLastError());
        }

        const MCOwnedHandle token(opened);
        TOKEN_ELEVATION elevation{};
        DWORD size = 0;

        if (!GetTokenInformation(token.get(), TokenElevation, &elevation, sizeof(elevation), &size))
        {
            return std::unexpected(GetLastError());
        }

        constexpr std::wstring_view AdministratorsAlone = L"O:BAD:P(A;OICI;FA;;;SY)(A;OICI;FA;;;BA)";
        constexpr std::wstring_view AndThePlayer = L"D:P(A;OICI;FA;;;SY)(A;OICI;FA;;;BA)(A;OICI;FA;;;{})";

        if (elevation.TokenIsElevated != 0)
        {
            return std::wstring(AdministratorsAlone);
        }

        GetTokenInformation(token.get(), TokenUser, nullptr, 0, &size);
        std::vector<std::byte> bytes(size);

        if (!GetTokenInformation(token.get(), TokenUser, bytes.data(), size, &size))
        {
            return std::unexpected(GetLastError());
        }

        wchar_t* text = nullptr;

        if (!ConvertSidToStringSidW(reinterpret_cast<const TOKEN_USER*>(bytes.data())->User.Sid, &text))
        {
            return std::unexpected(GetLastError());
        }

        const std::unique_ptr<wchar_t, MCLocalFree> player(text);
        return std::format(AndThePlayer, player.get());
    }

    /// <summary>The folders a new one is made in: the player's temp folder, else their own data's.</summary>
    std::vector<std::filesystem::path> Parents()
    {
        std::vector<std::filesystem::path> parents;
        std::array<wchar_t, MAX_PATH + 1> temp{};

        if (const DWORD length = GetTempPathW(static_cast<DWORD>(temp.size()), temp.data());
            length != 0 && length < temp.size())
        {
            parents.emplace_back(temp.data());
        }

        PWSTR local = nullptr;

        if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_LocalAppData, 0, nullptr, &local)))
        {
            parents.emplace_back(local);
        }

        CoTaskMemFree(local);
        return parents;
    }

    /// <summary>A folder of this run's own, made new: never one that was there.</summary>
    std::expected<std::filesystem::path, DWORD> MakeFolder()
    {
        const auto access = FolderAccess();

        if (!access)
        {
            return std::unexpected(access.error());
        }

        void* descriptor = nullptr;

        if (!ConvertStringSecurityDescriptorToSecurityDescriptorW(access->c_str(), SDDL_REVISION_1, &descriptor,
                                                                  nullptr))
        {
            return std::unexpected(GetLastError());
        }

        const std::unique_ptr<void, MCLocalFree> owned(descriptor);
        SECURITY_ATTRIBUTES attributes{.nLength = sizeof(attributes), .lpSecurityDescriptor = descriptor};
        std::random_device random;
        DWORD error = ERROR_PATH_NOT_FOUND;

        for (const std::filesystem::path& parent : Parents())
        {
            for (int tries = 0; tries < FolderTries; tries++)
            {
                const std::filesystem::path folder =
                    parent / std::format(L"{}{:08x}{:08x}", FolderPrefix, random(), random());

                if (CreateDirectoryW(folder.c_str(), &attributes))
                {
                    return folder;
                }

                error = GetLastError();

                // Only a name already taken is worth another: anything else is the parent's.
                if (error != ERROR_ALREADY_EXISTS)
                {
                    break;
                }
            }
        }

        return std::unexpected(error);
    }

    /// <summary>Runs <paramref name="remove"/> until it works or finds nothing to delete, for a while.</summary>
    template <typename MCRemove> void Delete(const MCRemove& remove)
    {
        for (int tries = 0; tries < ScannerTries && !remove(); tries++)
        {
            if (const DWORD error = GetLastError(); error == ERROR_FILE_NOT_FOUND || error == ERROR_PATH_NOT_FOUND)
            {
                return;
            }

            Sleep(ScannerWaitMilliseconds);
        }
    }

    /// <summary>
    /// Starts <paramref name="file"/> through Windows' question for an administrator, which its own manifest asks for.
    /// </summary>
    std::expected<MCSetupProcess, MCFailure> RunAsAdministrator(const std::filesystem::path& file,
                                                                const std::wstring& arguments)
    {
        const HRESULT com = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
        SHELLEXECUTEINFOW execute{.cbSize = sizeof(execute),
                                  .fMask = SEE_MASK_NOCLOSEPROCESS | SEE_MASK_NOASYNC | SEE_MASK_FLAG_NO_UI,
                                  .lpFile = file.c_str(),
                                  .lpParameters = arguments.c_str(),
                                  .nShow = SW_SHOWNORMAL};
        const BOOL started = ShellExecuteExW(&execute);
        const DWORD error = GetLastError();

        if (SUCCEEDED(com))
        {
            CoUninitialize();
        }

        if (!started || execute.hProcess == nullptr)
        {
            return std::unexpected(NotStarted(error));
        }

        return MCSetupProcess(execute.hProcess);
    }
}

namespace
{
    /// <summary>How often a setup's window is looked for.</summary>
    constexpr std::chrono::milliseconds WindowLook{50};

    /// <summary><paramref name="process"/> and every program started by it, or by one of those.</summary>
    std::vector<DWORD> WithChildren(DWORD process)
    {
        std::vector<DWORD> family = {process};
        const HANDLE all = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);

        if (all == INVALID_HANDLE_VALUE)
        {
            return family;
        }

        std::vector<PROCESSENTRY32W> running;
        PROCESSENTRY32W entry{};
        entry.dwSize = sizeof(entry);

        for (BOOL got = Process32FirstW(all, &entry); got; got = Process32NextW(all, &entry))
        {
            running.push_back(entry);
        }

        CloseHandle(all);

        // Grows as it goes: a child's own children are looked for after it.
        for (size_t i = 0; i < family.size(); ++i)
        {
            for (const PROCESSENTRY32W& program : running)
            {
                if (program.th32ParentProcessID == family[i] &&
                    std::ranges::find(family, program.th32ProcessID) == family.end())
                {
                    family.push_back(program.th32ProcessID);
                }
            }
        }

        return family;
    }

    struct MCWindowLook
    {
        std::vector<DWORD> Family;
        bool Found = false;
    };

    BOOL CALLBACK LookAtWindow(HWND window, LPARAM data)
    {
        MCWindowLook& look = *reinterpret_cast<MCWindowLook*>(data);
        DWORD owner = 0;
        RECT place{};
        GetWindowThreadProcessId(window, &owner);
        // Inno's setups keep an empty window beside the one they show.
        look.Found = IsWindowVisible(window) && std::ranges::find(look.Family, owner) != look.Family.end() &&
                     GetWindowRect(window, &place) && !IsRectEmpty(&place);
        return !look.Found;
    }
}

void MCSetupProcess::WaitForWindow(std::chrono::milliseconds most) const
{
    const DWORD process = GetProcessId(_Handle.get());
    const auto until = std::chrono::steady_clock::now() + most;

    while (process != 0 && std::chrono::steady_clock::now() < until)
    {
        MCWindowLook look{.Family = WithChildren(process)};
        EnumWindows(&LookAtWindow, reinterpret_cast<LPARAM>(&look));

        if (look.Found || WaitForSingleObject(_Handle.get(), static_cast<DWORD>(WindowLook.count())) != WAIT_TIMEOUT)
        {
            return;
        }
    }
}

void MCHandleCloser::operator()(void* handle) const
{
    CloseHandle(handle);
}

std::optional<uint32_t> MCSetupProcess::Wait() const
{
    DWORD code = 0;

    if (WaitForSingleObject(_Handle.get(), INFINITE) != WAIT_OBJECT_0 || !GetExitCodeProcess(_Handle.get(), &code))
    {
        return std::nullopt;
    }

    return code;
}

MCSetupPlace::~MCSetupPlace()
{
    Clear();
}

void MCSetupPlace::Clear()
{
    _Handle.reset();
    _Held = false;

    if (!_File.empty())
    {
        Delete([&] { return DeleteFileW(_File.c_str()) != FALSE; });
        _File.clear();
    }

    if (!_Folder.empty())
    {
        Delete([&] { return RemoveDirectoryW(_Folder.c_str()) != FALSE; });
        _Folder.clear();
    }
}

void MCSetupPlace::ClearOld()
{
    const auto old = std::filesystem::file_time_type::clock::now() - OldFolder;

    for (const std::filesystem::path& parent : Parents())
    {
        std::error_code error;
        std::filesystem::directory_iterator entry(parent, error);

        for (; !error && entry != std::filesystem::directory_iterator(); entry.increment(error))
        {
            const std::filesystem::path folder = entry->path();
            // What can't be read or deleted is left for a later run: it's only a download nobody needs.
            std::error_code left;

            // A link isn't one of ours, and what it leads to isn't either.
            if (!folder.filename().native().starts_with(FolderPrefix) ||
                entry->symlink_status(left).type() != std::filesystem::file_type::directory ||
                entry->last_write_time(left) > old || left)
            {
                continue;
            }

            // The one file a run makes, then the folder once it's empty: never whatever else is in it.
            std::filesystem::remove(folder / FileName, left);
            std::filesystem::remove(folder, left);
        }
    }
}

std::expected<void, MCFailure> MCSetupPlace::Start()
{
    Clear();
    auto folder = MakeFolder();

    if (!folder)
    {
        return std::unexpected(NotSaved(folder.error()));
    }

    _Folder = std::move(*folder);
    const std::filesystem::path file = _Folder / FileName;
    const HANDLE opened =
        CreateFileW(file.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr);

    if (opened == INVALID_HANDLE_VALUE)
    {
        return std::unexpected(NotSaved(GetLastError()));
    }

    _File = file;
    _Handle.reset(opened);
    return {};
}

std::expected<void, MCFailure> MCSetupPlace::Write(std::span<const char> bytes)
{
    while (!bytes.empty())
    {
        const auto piece = static_cast<DWORD>(std::min(bytes.size(), ReadBytes));
        DWORD written = 0;

        if (!WriteFile(_Handle.get(), bytes.data(), piece, &written, nullptr))
        {
            return std::unexpected(NotSaved(GetLastError()));
        }

        bytes = bytes.subspan(written);
    }

    return {};
}

std::expected<MCOwnedHandle, uint32_t> MCSetupPlace::OpenHeld(const std::filesystem::path& file)
{
    for (int tries = 1;; tries++)
    {
        const HANDLE opened = CreateFileW(file.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING,
                                          FILE_FLAG_SEQUENTIAL_SCAN | FILE_FLAG_OPEN_REPARSE_POINT, nullptr);

        if (opened != INVALID_HANDLE_VALUE)
        {
            return MCOwnedHandle(opened);
        }

        if (const DWORD error = GetLastError(); error != ERROR_SHARING_VIOLATION || tries == ScannerTries)
        {
            return std::unexpected(error);
        }

        Sleep(ScannerWaitMilliseconds);
    }
}

std::expected<MCHeld, MCFailure> MCSetupPlace::Hold()
{
    // A file open for writing can't be run, so it's closed and opened again, for reading alone, and everything from its
    // check to its end goes by this one handle: others may read and run it, never write, move or delete it (nor the
    // folder around it).
    _Handle.reset();
    auto opened = OpenHeld(_File);

    if (!opened)
    {
        return std::unexpected(NotSaved(opened.error()));
    }

    _Handle = std::move(*opened);
    MCHeld held;
    MCSha256::MCHasher hasher;
    std::vector<char> piece(ReadBytes);

    for (;;)
    {
        DWORD read = 0;

        if (!ReadFile(_Handle.get(), piece.data(), static_cast<DWORD>(piece.size()), &read, nullptr))
        {
            return std::unexpected(NotSaved(GetLastError()));
        }

        if (read == 0)
        {
            break;
        }

        hasher.Add({piece.data(), read});
        held.Size += read;
    }

    held.Sha256 = hasher.Finish();
    _Held = true;
    return held;
}

std::expected<MCSetupProcess, MCFailure> MCSetupPlace::Run(const MCChecked& checked, const std::wstring& arguments)
{
    if (!_Held || !checked.In(*this))
    {
        return std::unexpected(MCFailure{.Problem = MCProblem::NotStarted, .Reason = "nothing checked is held"});
    }

    std::wstring commandLine = std::format(L"\"{}\"{}", _File.native(), arguments);
    STARTUPINFOW startup{};
    startup.cb = sizeof(startup);
    PROCESS_INFORMATION process{};

    if (CreateProcessW(_File.c_str(), commandLine.data(), nullptr, nullptr, FALSE, 0, nullptr, nullptr, &startup,
                       &process))
    {
        CloseHandle(process.hThread);
        return MCSetupProcess(process.hProcess);
    }

    if (const DWORD error = GetLastError(); MCRefusalOf(error) != MCRunRefusal::Elevation)
    {
        return std::unexpected(NotStarted(error));
    }

    return RunAsAdministrator(_File, arguments);
}

#endif
