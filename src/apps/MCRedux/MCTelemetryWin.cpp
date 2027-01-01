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

#include <winevt.h>

#pragma comment(lib, "winhttp.lib")
#pragma comment(lib, "wevtapi.lib")

#include <algorithm>
#include <array>
#include <charconv>
#include <chrono>
#include <cmath>
#include <cstring>
#include <cwchar>
#include <format>
#include <memory>
#include <optional>
#include <span>
#include <stop_token>
#include <string>
#include <system_error>
#include <thread>
#include <utility>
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

    /// <summary>Closes a handle of Windows' event log.</summary>
    struct MCEventCloser
    {
        void operator()(EVT_HANDLE handle) const { EvtClose(handle); }
    };

    using MCEventHandle = std::unique_ptr<void, MCEventCloser>;

    /// <summary>How long after a run was last known to go its end is looked for in the event log, and before.</summary>
    constexpr int64_t EndingSlackSeconds = 120;
    /// <summary>How soon after a run was last known to go a computer that stopped with it has stopped writing its log.</summary>
    constexpr int64_t StopSlackSeconds = 15;
    /// <summary>The longest one event is waited for.</summary>
    constexpr DWORD EventMilliseconds = 5000;
    constexpr DWORD ApplicationErrorId = 1000;
    constexpr DWORD KernelPowerId = 41;
    constexpr DWORD SystemStartId = 12;

    /// <summary>One event of Windows' log: its number, and its data, a text each.</summary>
    struct MCLoggedEvent
    {
        DWORD Id = 0;
        std::vector<std::string> Data;
    };

    /// <summary><paramref name="value"/> as text: numbers in hexadecimal, as the log's texts have them.</summary>
    std::string EventText(const EVT_VARIANT& value)
    {
        switch (value.Type)
        {
            case EvtVarTypeString:
                return value.StringVal != nullptr ? Narrow(value.StringVal) : std::string();
            case EvtVarTypeUInt16:
                return std::format("{:x}", value.UInt16Val);
            case EvtVarTypeUInt32:
            case EvtVarTypeHexInt32:
                return std::format("{:x}", value.UInt32Val);
            case EvtVarTypeUInt64:
            case EvtVarTypeHexInt64:
                return std::format("{:x}", value.UInt64Val);
            default:
                return {};
        }
    }

    /// <summary>A hexadecimal number of the log's, with or without its 0x; 0 for anything else.</summary>
    uint64_t EventNumber(std::string_view text)
    {
        constexpr int Hexadecimal = 16;

        if (text.starts_with("0x") || text.starts_with("0X"))
        {
            text.remove_prefix(2);
        }

        uint64_t number = 0;
        const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), number, Hexadecimal);
        return error == std::errc() && end == text.data() + text.size() ? number : 0;
    }

    /// <summary>The values <paramref name="context"/> asks of <paramref name="event"/>, as texts.</summary>
    std::vector<std::string> EventValues(EVT_HANDLE context, EVT_HANDLE event)
    {
        DWORD bytes = 0;
        DWORD count = 0;
        EvtRender(context, event, EvtRenderEventValues, 0, nullptr, &bytes, &count);

        // Aligned as the values are: their texts follow them.
        std::vector<EVT_VARIANT> values(bytes / sizeof(EVT_VARIANT) + 1);

        if (!EvtRender(context, event, EvtRenderEventValues, static_cast<DWORD>(values.size() * sizeof(EVT_VARIANT)),
                       values.data(), &bytes, &count))
        {
            return {};
        }

        std::vector<std::string> texts;

        for (const EVT_VARIANT& value : std::span(values).first(count))
        {
            texts.push_back(EventText(value));
        }

        return texts;
    }

    /// <summary>
    /// The events of <paramref name="log"/> that <paramref name="which"/> (XPath on an event's System) picks between the
    /// two times (seconds since 1970), oldest first, <paramref name="most"/> at most.
    /// </summary>
    std::vector<MCLoggedEvent> LoggedEvents(const wchar_t* log, std::wstring_view which, int64_t from, int64_t to,
                                            DWORD most)
    {
        const auto time = [](int64_t seconds)
        { return std::format(L"{:%FT%TZ}", std::chrono::sys_seconds(std::chrono::seconds(seconds))); };
        const std::wstring query = std::format(
            L"*[System[({}) and TimeCreated[@SystemTime>='{}' and @SystemTime<='{}']]]", which, time(from), time(to));
        const MCEventHandle found(
            EvtQuery(nullptr, log, query.c_str(), EvtQueryChannelPath | EvtQueryForwardDirection));
        std::vector<MCLoggedEvent> events;

        // Nothing more is asked then: Wine before 9.12 has no log, and ends a program that asks for a render context.
        if (found == nullptr)
        {
            SDL_Log("Reports: Windows' %s log can't be read (error %lu)", Narrow(log).c_str(), GetLastError());
            return events;
        }

        const wchar_t* idPath = L"Event/System/EventID";
        const MCEventHandle idContext(EvtCreateRenderContext(1, &idPath, EvtRenderContextValues));
        const MCEventHandle dataContext(EvtCreateRenderContext(0, nullptr, EvtRenderContextUser));

        if (idContext == nullptr || dataContext == nullptr)
        {
            SDL_Log("Reports: Windows' events can't be read (error %lu)", GetLastError());
            return events;
        }

        EVT_HANDLE next = nullptr;
        DWORD returned = 0;

        while (events.size() < most && EvtNext(found.get(), 1, &next, EventMilliseconds, 0, &returned) && returned == 1)
        {
            const MCEventHandle event(next);
            const std::vector<std::string> id = EventValues(idContext.get(), event.get());
            events.push_back({.Id = id.empty() ? 0 : static_cast<DWORD>(EventNumber(id.front())),
                              .Data = EventValues(dataContext.get(), event.get())});
        }

        return events;
    }

    /// <summary>
    /// How Windows recorded the end of <paramref name="run"/>, its process's in the Application log: the exception, the
    /// module it was in and where in it, as a crash's record has them, or that it stopped answering. No path of either.
    /// </summary>
    std::optional<MCTelemetry::MCCrash> LoggedEnd(const MCTelemetry::MCRunEnd& run)
    {
        // The two events' data, by place: "Application Error" (1000) and "Application Hang" (1002).
        constexpr size_t ErrorModule = 3;
        constexpr size_t ErrorCode = 6;
        constexpr size_t ErrorOffset = 7;
        constexpr size_t ErrorProcess = 8;
        constexpr size_t HangProcess = 2;
        constexpr DWORD MostEvents = 200;

        for (const auto& [id, data] : LoggedEvents(L"Application",
                                                   L"(Provider[@Name='Application Error'] and EventID=1000) or "
                                                   L"(Provider[@Name='Application Hang'] and EventID=1002)",
                                                   std::max(run.Started, run.Alive - EndingSlackSeconds),
                                                   run.Alive + EndingSlackSeconds, MostEvents))
        {
            const bool failed = id == ApplicationErrorId;
            const size_t process = failed ? ErrorProcess : HangProcess;

            if (data.size() <= process || EventNumber(data[process]) != run.Process)
            {
                continue;
            }

            if (!failed)
            {
                return MCTelemetry::MCCrash{.What = "Windows: it stopped answering"};
            }

            // The module's file name, no folder and no extension, as a crash's record has it.
            std::string_view module(data[ErrorModule]);
            module.remove_prefix(module.find_last_of("/\\") + 1);
            return MCTelemetry::MCCrash{.What =
                                            std::format("Windows: exception 0x{:08x}", EventNumber(data[ErrorCode])),
                                        .Frames = {std::format("{} +0x{:x}", module.substr(0, module.find_last_of('.')),
                                                               EventNumber(data[ErrorOffset]))}};
        }

        return std::nullopt;
    }

    /// <summary>
    /// Whether Windows ended <paramref name="run"/> itself, shutting down or signing the player out, or stopped without
    /// either (a blue screen, whose code is said, or the power): the first such event in the System log since the run was
    /// last known to go, a planned one only at about that time.
    /// </summary>
    MCTelemetry::MCEnding ComputerEnd(const MCTelemetry::MCRunEnd& run)
    {
        const auto planned = LoggedEvents(L"System",
                                          L"(Provider[@Name='User32'] and EventID=1074) or "
                                          L"(Provider[@Name='Microsoft-Windows-Winlogon'] and EventID=7002) or "
                                          L"(Provider[@Name='Microsoft-Windows-Kernel-General'] and EventID=13)",
                                          run.Alive - EndingSlackSeconds, run.Alive + EndingSlackSeconds, 1);

        if (!planned.empty())
        {
            return {.ComputerEnded = true};
        }

        const int64_t now =
            std::chrono::duration_cast<std::chrono::seconds>(std::chrono::system_clock::now().time_since_epoch())
                .count();
        const auto next = LoggedEvents(L"System",
                                       L"(Provider[@Name='Microsoft-Windows-Kernel-Power'] and EventID=41) or "
                                       L"(Provider[@Name='Microsoft-Windows-Kernel-General'] and EventID=13)",
                                       run.Alive, now, 1);

        // The computer stopped with the run only if its next word is that it started again: else it went on, and stopped
        // some time later.
        const auto after = LoggedEvents(L"System", L"EventID>0", run.Alive + StopSlackSeconds, now, 1);

        if (next.empty() || next.front().Id != KernelPowerId || after.empty() || after.front().Id != SystemStartId)
        {
            return {};
        }

        const uint64_t code = next.front().Data.empty() ? 0 : EventNumber(next.front().Data.front());
        return {.Record = MCTelemetry::MCCrash{
                    .What = code == 0 ? std::string("Windows: the computer stopped (its power or a reset)")
                                      : std::format("Windows: the computer stopped (blue screen 0x{:x})", code)}};
    }

    /// <summary>The call at <paramref name="call"/>, as the reports have it.</summary>
    std::string CallText(uintptr_t call)
    {
        HMODULE module = nullptr;
        std::array<wchar_t, MAX_PATH> path{};

        if (GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                               reinterpret_cast<const wchar_t*>(call), &module) == FALSE ||
            GetModuleFileNameW(module, path.data(), static_cast<DWORD>(path.size())) == 0)
        {
            return "?";
        }

        // As MCCrashTrace's record names a module: its file's name, no folder and no extension.
        return std::format("{} +0x{:x}", Narrow(std::filesystem::path(path.data()).stem().wstring()),
                           call - reinterpret_cast<uintptr_t>(module));
    }

    /// <summary>
    /// The calls of a thread that was at <paramref name="context"/>, from <paramref name="copy"/>, its stack as it was then,
    /// into <paramref name="calls"/>; how many. As Chromium's sampler: what points into the stack is made to point into the
    /// copy, which the unwinder then reads for it.
    /// </summary>
    size_t WalkCopy(CONTEXT& context, std::span<DWORD64> copy, std::span<DWORD64> calls)
    {
        const DWORD64 bottom = context.Rsp;
        const DWORD64 bytes = copy.size_bytes();
        const DWORD64 start = reinterpret_cast<DWORD64>(copy.data());
        const auto moved = [=](DWORD64 value) { return value - bottom < bytes ? value - bottom + start : value; };

        for (DWORD64& value : copy)
        {
            value = moved(value);
        }

        for (DWORD64* const value : {&context.Rsp, &context.Rbp, &context.Rbx, &context.Rsi, &context.Rdi, &context.R12,
                                     &context.R13, &context.R14, &context.R15})
        {
            *value = moved(*value);
        }

        size_t count = 0;

        // A stack the unwinder can't follow ends the walk, with what it had.
        __try
        {
            while (count < calls.size() && context.Rip != 0 && context.Rsp - start < bytes)
            {
                calls[count++] = context.Rip;
                const DWORD64 before = context.Rsp;
                DWORD64 base = 0;

                if (PRUNTIME_FUNCTION function = RtlLookupFunctionEntry(context.Rip, &base, nullptr);
                    function != nullptr)
                {
                    void* handlerData = nullptr;
                    DWORD64 frame = 0;
                    RtlVirtualUnwind(UNW_FLAG_NHANDLER, base, context.Rip, function, &context, &handlerData, &frame,
                                     nullptr);
                }
                else
                {
                    // A function without an entry calls nothing: its return address is on the top of the stack.
                    context.Rip = *reinterpret_cast<const DWORD64*>(context.Rsp);
                    context.Rsp += sizeof(DWORD64);
                }

                if (context.Rsp <= before)
                {
                    break;
                }
            }
        }

        __except (EXCEPTION_EXECUTE_HANDLER)
        {
            SDL_Log("Reports: a frozen game's calls were followed only so far (%zu)", count);
        }

        return count;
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

            if (_Game != nullptr)
            {
                CloseHandle(_Game);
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
            // Another copy of the game has it.
            const bool shared = _File == INVALID_HANDLE_VALUE && GetLastError() == ERROR_SHARING_VIOLATION;

            // A larger mapping than the file grows it (with zeroes); the box's layout number spots another layout.
            _Mapping = _File != INVALID_HANDLE_VALUE
                           ? CreateFileMappingW(_File, nullptr, PAGE_READWRITE, 0, static_cast<DWORD>(size), nullptr)
                           : nullptr;
            _View = _Mapping != nullptr ? MapViewOfFile(_Mapping, FILE_MAP_ALL_ACCESS, 0, 0, size) : nullptr;

            if (_View == nullptr)
            {
                SDL_Log("Reports: can't map the black box %s (error %lu): it lives in memory",
                        Narrow(path.wstring()).c_str(), GetLastError());

                // The crash record is that copy's too.
                if (shared)
                {
                    MCCrashTrace::SetRecordPath({});
                }

                return {};
            }

            return {static_cast<std::byte*>(_View), size};
        }

        void KeepBlackBox() override
        {
            if (_View != nullptr)
            {
                FlushViewOfFile(_View, 0);
            }
        }

        std::optional<MCTelemetry::MCCrash> Crash(int64_t started) override
        {
            return MCCrashRecord::Read(_UserFolder / MCCrashRecord::FileName, started);
        }

        uint32_t Process() override { return GetCurrentProcessId(); }

        bool EndsWithStarter() override
        {
            // This process's own job, if it's in one.
            JOBOBJECT_EXTENDED_LIMIT_INFORMATION job{};
            return QueryInformationJobObject(nullptr, JobObjectExtendedLimitInformation, &job, sizeof(job), nullptr) !=
                       FALSE &&
                   (job.BasicLimitInformation.LimitFlags & JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE) != 0;
        }

        void LastEnding(const MCTelemetry::MCRunEnd& run, std::function<void(MCTelemetry::MCEnding)> done) override
        {
            // A thread of its own: the event log can be slow to read.
            auto reply = std::make_shared<std::function<void(MCTelemetry::MCEnding)>>(std::move(done));

            try
            {
                std::thread(
                    [run, reply, looks = run.Looks(Now())]
                    {
                        std::optional<MCTelemetry::MCCrash> logged = LoggedEnd(run);

                        // Windows writes it once its error reporting is done.
                        for (int look = 0; !logged.has_value() && look < looks; look++)
                        {
                            std::this_thread::sleep_for(MCTelemetry::RecordLook);
                            logged = LoggedEnd(run);
                        }

                        (*reply)(logged.has_value() ? MCTelemetry::MCEnding{.Record = std::move(logged)}
                                                    : ComputerEnd(run));
                    })
                    .detach();
            }
            catch (const std::system_error& error)
            {
                SDL_Log("Reports: no thread to read Windows' event log (%s)", error.what());
                (*reply)({});
            }
        }

        std::vector<std::string> Stack() override
        {
            std::array<void*, MostStackCalls> returns{};
            const USHORT count = CaptureStackBackTrace(0, static_cast<DWORD>(returns.size()), returns.data(), nullptr);
            std::vector<std::string> calls;

            for (void* const after : std::span(returns).first(count))
            {
                // The call, not what follows it: one that never returns can be the last of its function.
                calls.push_back(CallText(reinterpret_cast<uintptr_t>(after) - 1));
            }

            return calls;
        }

        void WatchGame() override
        {
            ULONG_PTR low = 0;
            GetCurrentThreadStackLimits(&low, &_GameStackTop);
            _GameStackWords = (_GameStackTop - low) / sizeof(DWORD64);
            // Only as much of it is ever touched as the game's stack is deep.
            _GameStack = std::make_unique_for_overwrite<DWORD64[]>(_GameStackWords);

            if (_Game != nullptr)
            {
                CloseHandle(std::exchange(_Game, nullptr));
            }

            if (DuplicateHandle(GetCurrentProcess(), GetCurrentThread(), GetCurrentProcess(), &_Game, 0, FALSE,
                                DUPLICATE_SAME_ACCESS) == FALSE)
            {
                SDL_Log("Reports: a frozen game's calls won't be known (error %lu)", GetLastError());
                _Game = nullptr;
            }
        }

        std::vector<std::string> GameStack() override
        {
            if (_Game == nullptr)
            {
                return {};
            }

            if (GetThreadId(_Game) == GetCurrentThreadId())
            {
                return Stack();
            }

            CONTEXT context{};
            context.ContextFlags = CONTEXT_CONTROL | CONTEXT_INTEGER;
            size_t words = 0;

            // Nothing between the two may take a lock or the heap: the game may hold them.
            if (SuspendThread(_Game) == static_cast<DWORD>(-1))
            {
                return {};
            }

            // A function may have made room on the stack and not used it yet: the page that grows the stack, touched from
            // another thread, would end the game instead (Chromium's sampler leaves such a one alone too).
            MEMORY_BASIC_INFORMATION page{};

            if (GetThreadContext(_Game, &context) != FALSE && context.Rsp < _GameStackTop &&
                (_GameStackTop - context.Rsp) / sizeof(DWORD64) <= _GameStackWords &&
                VirtualQuery(reinterpret_cast<const void*>(context.Rsp), &page, sizeof(page)) != 0 &&
                page.State == MEM_COMMIT && (page.Protect & PAGE_GUARD) == 0)
            {
                words = (_GameStackTop - context.Rsp) / sizeof(DWORD64);
                std::memcpy(_GameStack.get(), reinterpret_cast<const void*>(context.Rsp), words * sizeof(DWORD64));
            }

            ResumeThread(_Game);
            std::array<DWORD64, MostStackCalls> found{};
            const std::span<DWORD64> copy(_GameStack.get(), words);
            const size_t count = words == 0 ? 0 : WalkCopy(context, copy, found);
            std::vector<std::string> calls;

            for (const DWORD64 at : std::span(found).first(count))
            {
                // The first is where it was; the others are what follows a call.
                calls.push_back(CallText(at - (calls.empty() ? 0 : 1)));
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
        /// <summary>The game's thread (WatchGame), where its stack starts, and a copy's room.</summary>
        HANDLE _Game = nullptr;
        ULONG_PTR _GameStackTop = 0;
        size_t _GameStackWords = 0;
        std::unique_ptr<DWORD64[]> _GameStack;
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
