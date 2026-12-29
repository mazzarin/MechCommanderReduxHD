// Built without the precompiled header: Windows.h and MCCore's Win32 stand-ins can't meet.
#include "MCTelemetryBackend.h"

#ifdef _WIN32

#include "MCCrashRecord.h"
#include "MCCrashTrace.h"
#include "MCVersion.h"

#include "MCWinHttp.h"
#include "MCWinHttpRefusal.h"

#include <SDL3/SDL_error.h>
#include <SDL3/SDL_log.h>

#pragma comment(lib, "winhttp.lib")

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cwchar>
#include <format>
#include <span>
#include <stop_token>
#include <string>
#include <system_error>
#include <thread>
#include <vector>

namespace
{
    constexpr std::string_view ServerUrl = MC_REPORTS_URL;
    constexpr std::string_view SecureScheme = "https://";
    /// <summary>The black box's file in the user folder.</summary>
    constexpr std::wstring_view BlackBoxName = L"blackbox.bin";
    /// <summary>The calls looked at from an error box, at most: a report keeps 40 frames.</summary>
    constexpr size_t MostStackCalls = 40;
    /// <summary>A request waits this long for each step (resolve, connect, send, receive).</summary>
    constexpr int RequestMilliseconds = 20000;
    /// <summary>A report's bytes sent at a time.</summary>
    constexpr size_t PieceBytes = 64 * 1024;
    /// <summary>How often a request is sent, at most, where WinHTTP asks for it again.</summary>
    constexpr int32_t MostSendings = 4;
    /// <summary>A reply's bytes kept, at most (the server's are a line).</summary>
    constexpr size_t MaxReplyBytes = 4096;
    constexpr double BytesPerGb = 1024.0 * 1024.0 * 1024.0;
    constexpr BYTE BatterySaverOn = 1;
    constexpr BYTE OnLinePower = 1;

    using MCWinHttp::Narrow;

    /// <summary>A string from HKEY_LOCAL_MACHINE, or empty.</summary>
    std::string MachineValue(const wchar_t* key, const wchar_t* name)
    {
        DWORD size = 0;

        if (RegGetValueW(HKEY_LOCAL_MACHINE, key, name, RRF_RT_REG_SZ, nullptr, nullptr, &size) != ERROR_SUCCESS)
        {
            return {};
        }

        std::wstring value(size / sizeof(wchar_t), L'\0');

        if (RegGetValueW(HKEY_LOCAL_MACHINE, key, name, RRF_RT_REG_SZ, nullptr, value.data(), &size) != ERROR_SUCCESS)
        {
            return {};
        }

        value.resize(std::wcslen(value.c_str()));
        return Narrow(value);
    }

    /// <summary>
    /// The processor's cores: on a hybrid one, the cores of its highest efficiency class are its performance cores
    /// (Windows ranks the faster cores higher), the rest efficiency cores; otherwise all are performance cores.
    /// </summary>
    std::pair<int32_t, int32_t> Cores()
    {
        DWORD length = 0;
        GetLogicalProcessorInformationEx(RelationProcessorCore, nullptr, &length);
        std::vector<std::byte> buffer(length);
        auto* first = reinterpret_cast<SYSTEM_LOGICAL_PROCESSOR_INFORMATION_EX*>(buffer.data());

        if (length == 0 || !GetLogicalProcessorInformationEx(RelationProcessorCore, first, &length))
        {
            return {0, 0};
        }

        std::vector<BYTE> classes;

        for (DWORD at = 0; at < length;)
        {
            const auto* entry = reinterpret_cast<const SYSTEM_LOGICAL_PROCESSOR_INFORMATION_EX*>(buffer.data() + at);
            classes.push_back(entry->Processor.EfficiencyClass);
            at += entry->Size;
        }

        const BYTE fastest = classes.empty() ? 0 : *std::ranges::max_element(classes);
        const auto performance = static_cast<int32_t>(std::ranges::count(classes, fastest));
        return {performance, static_cast<int32_t>(classes.size()) - performance};
    }

    /// <summary>The unit of QueryUnbiasedInterruptTimePrecise and of FILETIME: 100 ns.</summary>
    constexpr int64_t NanosecondsPerInterruptTick = 100;

    /// <summary>A length of time Windows gives as a FILETIME.</summary>
    std::chrono::nanoseconds Length(const FILETIME& time)
    {
        ULARGE_INTEGER ticks{};
        ticks.LowPart = time.dwLowDateTime;
        ticks.HighPart = time.dwHighDateTime;
        return std::chrono::nanoseconds(static_cast<int64_t>(ticks.QuadPart) * NanosecondsPerInterruptTick);
    }

    /// <summary>
    /// Windows' unbiased interrupt time (QueryUnbiasedInterruptTimePrecise), which stops while the PC sleeps or
    /// hibernates: looked up, as kernel32.lib needn't list it (Mincore.lib does). Null where it isn't found.
    /// </summary>
    using AwakeTimeFunction = VOID(WINAPI*)(PULONGLONG);

    AwakeTimeFunction FindAwakeTime()
    {
        for (const wchar_t* library : {L"kernel32.dll", L"kernelbase.dll"})
        {
            if (const HMODULE module = GetModuleHandleW(library); module != nullptr)
            {
                if (const FARPROC found = GetProcAddress(module, "QueryUnbiasedInterruptTimePrecise"); found != nullptr)
                {
                    return reinterpret_cast<AwakeTimeFunction>(found);
                }
            }
        }

        return nullptr;
    }

    /// <summary>Windows' version, as RtlGetVersion gives it (GetVersionEx answers for the manifest's version).</summary>
    std::string SystemVersion()
    {
        using RtlGetVersionFunction = LONG(WINAPI*)(RTL_OSVERSIONINFOW*);
        const HMODULE ntdll = GetModuleHandleW(L"ntdll.dll");
        const auto getVersion = ntdll != nullptr
                                    ? reinterpret_cast<RtlGetVersionFunction>(GetProcAddress(ntdll, "RtlGetVersion"))
                                    : nullptr;
        RTL_OSVERSIONINFOW version{};
        version.dwOSVersionInfoSize = sizeof(version);

        if (getVersion == nullptr || getVersion(&version) != 0)
        {
            return {};
        }

        return std::format("{}.{}.{}", version.dwMajorVersion, version.dwMinorVersion, version.dwBuildNumber);
    }

    /// <summary>
    /// Sends <paramref name="request"/> with <paramref name="headers"/> and <paramref name="body"/>, and waits for its
    /// answer to begin. The body goes in pieces once the server is reached, and no more of it once
    /// <paramref name="withdrawn"/>.
    /// </summary>
    /// <returns>Whether an answer came (GetLastError says why not).</returns>
    bool Exchange(HINTERNET request, const wchar_t* headers, const std::string& body, DWORD_PTR context,
                  const std::stop_token& withdrawn)
    {
        const auto goesOn = [&withdrawn]
        {
            if (withdrawn.stop_requested())
            {
                SetLastError(ERROR_WINHTTP_OPERATION_CANCELLED);
                return false;
            }

            return true;
        };

        if (!goesOn() || !WinHttpSendRequest(request, headers, static_cast<DWORD>(-1L), WINHTTP_NO_REQUEST_DATA, 0,
                                             static_cast<DWORD>(body.size()), context))
        {
            return false;
        }

        for (size_t at = 0; at < body.size();)
        {
            const auto piece = static_cast<DWORD>(std::min(body.size() - at, PieceBytes));
            DWORD written = 0;

            if (!goesOn() || !WinHttpWriteData(request, body.data() + at, piece, &written))
            {
                return false;
            }

            if (written == 0)
            {
                SetLastError(ERROR_WRITE_FAULT);
                return false;
            }

            at += written;
        }

        return goesOn() && WinHttpReceiveResponse(request, nullptr);
    }

    /// <summary>
    /// Sends <paramref name="body"/> to <paramref name="url"/> (a POST of JSON, or a GET when empty), waiting for the
    /// answer: the HTTP status (0: none) and the reply.
    /// </summary>
    std::pair<int32_t, std::string> Send(const std::wstring& url, const std::string& body,
                                         const std::stop_token& withdrawn)
    {
        URL_COMPONENTS parts{};
        parts.dwStructSize = sizeof(parts);
        parts.dwHostNameLength = static_cast<DWORD>(-1);
        parts.dwUrlPathLength = static_cast<DWORD>(-1);

        if (!WinHttpCrackUrl(url.c_str(), 0, 0, &parts) || parts.nScheme != INTERNET_SCHEME_HTTPS)
        {
            return {0, {}};
        }

        const std::wstring host(parts.lpszHostName, parts.dwHostNameLength);
        const std::wstring path(parts.lpszUrlPath, parts.dwUrlPathLength);
        const MCWinHttp::MCHandle session = MCWinHttp::OpenSession(RequestMilliseconds);

        if (session == nullptr)
        {
            return {0, {}};
        }

        const MCWinHttp::MCHandle connection(WinHttpConnect(session.get(), host.c_str(), parts.nPort, 0));
        const MCWinHttp::MCHandle request(connection != nullptr
                                              ? WinHttpOpenRequest(connection.get(), body.empty() ? L"GET" : L"POST",
                                                                   path.c_str(), nullptr, WINHTTP_NO_REFERER,
                                                                   WINHTTP_DEFAULT_ACCEPT_TYPES, WINHTTP_FLAG_SECURE)
                                              : nullptr);
        const wchar_t* headers = body.empty() ? WINHTTP_NO_ADDITIONAL_HEADERS : L"Content-Type: application/json";
        // Port-only (0.9.3): why a secure connection was refused, which WinHTTP tells only a callback (this thread's,
        // during the send). Without it (the callback refused), a refusal is logged with no reason given.
        DWORD secureFlags = 0;
        const auto context = reinterpret_cast<DWORD_PTR>(&secureFlags);

        if (request != nullptr)
        {
            WinHttpSetStatusCallback(request.get(), MCWinHttp::KeepSecureFlags, WINHTTP_CALLBACK_FLAG_SECURE_FAILURE,
                                     0);
        }

        bool answered = false;

        // A proxy that asks who's there wants the whole request again.
        for (int32_t sending = 0; request != nullptr && !answered && sending < MostSendings; ++sending)
        {
            answered = Exchange(request.get(), headers, body, context, withdrawn);

            if (!answered && GetLastError() != ERROR_WINHTTP_RESEND_REQUEST)
            {
                break;
            }
        }

        if (!answered)
        {
            const DWORD error = GetLastError();
            MCWinHttp::LogSecureFailure(request.get(), host, error, secureFlags);
            return {0, {}};
        }

        DWORD status = 0;
        DWORD statusSize = sizeof(status);
        WinHttpQueryHeaders(request.get(), WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                            WINHTTP_HEADER_NAME_BY_INDEX, &status, &statusSize, WINHTTP_NO_HEADER_INDEX);
        std::string reply;
        DWORD available = 0;

        while (reply.size() < MaxReplyBytes && WinHttpQueryDataAvailable(request.get(), &available) && available > 0)
        {
            const size_t start = reply.size();
            reply.resize(start + std::min<size_t>(available, MaxReplyBytes - start));
            DWORD read = 0;

            if (!WinHttpReadData(request.get(), reply.data() + start, static_cast<DWORD>(reply.size() - start), &read))
            {
                reply.resize(start);
                break;
            }

            reply.resize(start + read);
        }

        return {static_cast<int32_t>(status), std::move(reply)};
    }

    /// <summary>The reports' backend on Windows.</summary>
    class MCWindowsBackend final : public MCTelemetry::MCBackend
    {
    public:
        MCWindowsBackend(std::string server, std::filesystem::path userFolder)
            : _Server(std::move(server)), _UserFolder(std::move(userFolder))
        {
            if (!_Server.ends_with('/'))
            {
                _Server += '/';
            }

            // A crash's stack goes to a record of module names and offsets too, which the next start sends.
            MCCrashTrace::SetRecordPath(_UserFolder / MCCrashRecord::FileName);
            // With it, the graphics driver's last error on the thread that crashed: not proof of the cause.
            MCCrashTrace::SetErrorKeeper([] { MCTelemetry::GameCrashed(SDL_GetError()); });
        }

        ~MCWindowsBackend() override
        {
            MCCrashTrace::SetRecordPath({});
            MCCrashTrace::SetErrorKeeper(nullptr);

            if (_View != nullptr)
            {
                FlushViewOfFile(_View, 0);
                UnmapViewOfFile(_View);
            }

            if (_Mapping != nullptr)
            {
                CloseHandle(_Mapping);
            }

            if (_File != INVALID_HANDLE_VALUE)
            {
                CloseHandle(_File);
            }
        }

        MCWindowsBackend(const MCWindowsBackend&) = delete;
        MCWindowsBackend& operator=(const MCWindowsBackend&) = delete;

        MCTelemetry::MCMachine Machine() override
        {
            constexpr const wchar_t* bios = L"HARDWARE\\DESCRIPTION\\System\\BIOS";
            constexpr const wchar_t* processor = L"HARDWARE\\DESCRIPTION\\System\\CentralProcessor\\0";
            MEMORYSTATUSEX memory{};
            memory.dwLength = sizeof(memory);
            GlobalMemoryStatusEx(&memory);
            const auto [performance, efficiency] = Cores();
            MCTelemetry::MCMachine machine;
            machine.Platform = "windows";
            machine.AppVersion = MC_VERSION_SHOWN;
            machine.Model = std::format("{} {}", MachineValue(bios, L"SystemManufacturer"),
                                        MachineValue(bios, L"SystemProductName"));
            machine.Cpu = MachineValue(processor, L"ProcessorNameString");
            machine.PerformanceCores = performance;
            machine.EfficiencyCores = efficiency;
            machine.MemoryGb = static_cast<int32_t>(std::lround(static_cast<double>(memory.ullTotalPhys) / BytesPerGb));
            machine.System = SystemVersion();
            return machine;
        }

        MCTelemetry::MCPower Power() override
        {
            SYSTEM_POWER_STATUS power{};

            if (!GetSystemPowerStatus(&power))
            {
                return {};
            }

            // Windows has no thermal state to read: 0.
            return {.Battery = power.ACLineStatus != OnLinePower && power.BatteryFlag != BATTERY_FLAG_NO_BATTERY,
                    .LowPower = power.SystemStatusFlag == BatterySaverOn};
        }

        std::vector<std::string> LocalCountries() override
        {
            std::array<wchar_t, 8> code{};
            const GEOID nation = GetUserGeoID(GEOCLASS_NATION);

            if (nation == GEOID_NOT_AVAILABLE ||
                GetGeoInfoW(nation, GEO_ISO2, code.data(), static_cast<int>(code.size()), 0) <= 0)
            {
                return {};
            }

            return {Narrow(code.data())};
        }

        int64_t Now() override
        {
            return std::chrono::duration_cast<std::chrono::seconds>(std::chrono::system_clock::now().time_since_epoch())
                .count();
        }

        std::chrono::nanoseconds Awake() override
        {
            if (_AwakeTime == nullptr)
            {
                return MCTelemetry::MCBackend::Awake();
            }

            ULONGLONG ticks = 0;
            _AwakeTime(&ticks);
            return std::chrono::nanoseconds(static_cast<int64_t>(ticks) * NanosecondsPerInterruptTick);
        }

        MCTelemetry::MCProcessorTimes ProcessorTimes() override
        {
            MCTelemetry::MCProcessorTimes times;
            FILETIME created{};
            FILETIME ended{};
            FILETIME idle{};
            FILETIME kernel{};
            FILETIME user{};

            if (GetThreadTimes(GetCurrentThread(), &created, &ended, &kernel, &user))
            {
                times.Thread = Length(kernel) + Length(user);
            }

            // Windows counts the idle time in the kernel's.
            if (_OneProcessorGroup && GetSystemTimes(&idle, &kernel, &user))
            {
                const std::chrono::nanoseconds capacity = Length(kernel) + Length(user);
                times.Computer =
                    MCTelemetry::MCProcessorTimes::MCComputer{.Busy = capacity - Length(idle), .Capacity = capacity};
            }

            return times;
        }

        std::string Adapter() override
        {
            DISPLAY_DEVICEW adapter{};
            adapter.cb = sizeof(adapter);

            for (DWORD index = 0; EnumDisplayDevicesW(nullptr, index, &adapter, 0); index++)
            {
                if ((adapter.StateFlags & DISPLAY_DEVICE_PRIMARY_DEVICE) != 0)
                {
                    return Narrow(adapter.DeviceString);
                }
            }

            return {};
        }

        void Request(std::string path, std::string body, std::stop_token withdrawn,
                     std::function<void(int32_t status, std::string reply)> done) override
        {
            // A thread of its own: WinHTTP's calls wait; the reply goes to the reports' inbox from there.
            auto reply = std::make_shared<std::function<void(int32_t, std::string)>>(std::move(done));

            try
            {
                std::thread(
                    [url = MCWinHttp::Wide(_Server + path), body = std::move(body), withdrawn = std::move(withdrawn),
                     reply]
                    {
                        auto [status, text] = Send(url, body, withdrawn);
                        (*reply)(status, std::move(text));
                    })
                    .detach();
            }
            catch (const std::system_error& error)
            {
                SDL_Log("Reports: no thread to send %s (%s)", path.c_str(), error.what());
                (*reply)(0, {});
            }
        }

        std::span<std::byte> MapBlackBox(size_t size) override
        {
            const std::filesystem::path path = _UserFolder / BlackBoxName;
            _File = CreateFileW(path.c_str(), GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ, nullptr, OPEN_ALWAYS,
                                FILE_ATTRIBUTE_NORMAL, nullptr);

            // A larger mapping than the file grows it (with zeroes); the box's layout number spots another layout.
            _Mapping = _File != INVALID_HANDLE_VALUE
                           ? CreateFileMappingW(_File, nullptr, PAGE_READWRITE, 0, static_cast<DWORD>(size), nullptr)
                           : nullptr;
            _View = _Mapping != nullptr ? MapViewOfFile(_Mapping, FILE_MAP_ALL_ACCESS, 0, 0, size) : nullptr;

            if (_View == nullptr)
            {
                SDL_Log("Reports: can't map the black box %s (error %lu): it lives in memory",
                        Narrow(path.wstring()).c_str(), GetLastError());
                return {};
            }

            return {static_cast<std::byte*>(_View), size};
        }

        std::optional<MCTelemetry::MCCrash> Crash(int64_t started) override
        {
            return MCCrashRecord::Read(_UserFolder / MCCrashRecord::FileName, started);
        }

        std::vector<std::string> Stack() override
        {
            std::array<void*, MostStackCalls> returns{};
            const USHORT count = CaptureStackBackTrace(0, static_cast<DWORD>(returns.size()), returns.data(), nullptr);
            std::vector<std::string> calls;

            for (void* const after : std::span(returns).first(count))
            {
                // The call, not what follows it: one that never returns can be the last of its function.
                const uintptr_t call = reinterpret_cast<uintptr_t>(after) - 1;
                HMODULE module = nullptr;
                std::array<wchar_t, MAX_PATH> path{};

                if (GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS |
                                           GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                                       reinterpret_cast<const wchar_t*>(call), &module) == FALSE ||
                    GetModuleFileNameW(module, path.data(), static_cast<DWORD>(path.size())) == 0)
                {
                    calls.push_back("?");
                    continue;
                }

                // As MCCrashTrace's record names a module: its file's name, no folder and no extension.
                calls.push_back(std::format("{} +0x{:x}", Narrow(std::filesystem::path(path.data()).stem().wstring()),
                                            call - reinterpret_cast<uintptr_t>(module)));
            }

            return calls;
        }

    private:
        /// <summary>The server's address, ending in a slash.</summary>
        std::string _Server;
        std::filesystem::path _UserFolder;
        AwakeTimeFunction _AwakeTime = FindAwakeTime();
        /// <summary>GetSystemTimes speaks for one group of processors: over 64 of them there are more, and it isn't asked.</summary>
        const bool _OneProcessorGroup = GetActiveProcessorGroupCount() == 1;
        HANDLE _File = INVALID_HANDLE_VALUE;
        HANDLE _Mapping = nullptr;
        void* _View = nullptr;
    };
}

std::string MCSystemVersion()
{
    return SystemVersion();
}

std::unique_ptr<MCTelemetry::MCBackend> MCMakeTelemetryBackend(const std::filesystem::path& userFolder)
{
    return MCMakeTelemetryBackend(userFolder, ServerUrl);
}

std::unique_ptr<MCTelemetry::MCBackend> MCMakeTelemetryBackend(const std::filesystem::path& userFolder,
                                                               std::string_view server)
{
    if (!server.starts_with(SecureScheme))
    {
        return nullptr;
    }

    return std::make_unique<MCWindowsBackend>(std::string(server), userFolder);
}

#endif
