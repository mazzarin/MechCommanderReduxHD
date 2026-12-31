// Built without the precompiled header: MCCore's Win32 stand-ins (MCWin32Defs.h) and Windows.h cannot meet.
#include "MCCrashTrace.h"
#include "MCConsole.h"

#include <algorithm>
#include <array>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <format>
#include <memory>
#include <span>
#include <string_view>

#include "platform/MCNeverDestroyed.h"

#ifdef _WIN32

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <Windows.h>
#include <DbgHelp.h>
#include <crtdbg.h>
#include <werapi.h>

#pragma comment(lib, "dbghelp.lib")

namespace
{
    /// <summary>
    /// Closes a Win32 handle (a thread, an event, a file), unless it is one the process only borrows or a failed call's
    /// INVALID_HANDLE_VALUE.
    /// </summary>
    struct MCHandleCloser
    {
        /// <summary>Whether the handle is closed with the owner (stderr's handle is not).</summary>
        bool Owned = true;

        void operator()(HANDLE handle) const
        {
            if (Owned && handle != INVALID_HANDLE_VALUE)
            {
                CloseHandle(handle);
            }
        }
    };

    /// <summary>A Win32 handle owned alone, closed with the owner.</summary>
    using MCWin32Handle = std::unique_ptr<void, MCHandleCloser>;

    /// <summary>Whether <paramref name="handle"/> holds an open object (a failed call gives null or INVALID_HANDLE_VALUE).</summary>
    bool IsOpen(const MCWin32Handle& handle)
    {
        return handle != nullptr && handle.get() != INVALID_HANDLE_VALUE;
    }

    /// <summary>What the handler keeps from <see cref="MCCrashTrace::Install"/> to the crash.</summary>
    struct MCCrashState
    {
        /// <summary>The game-state printer set by <see cref="MCCrashTrace::SetReporter"/>, if any.</summary>
        std::function<void()> Reporter;

        /// <summary>
        /// Whether the message box shows (<see cref="MCCrashTrace::SetBoxAsk"/>); none: it does. A plain function: the
        /// handler may touch no heap.
        /// </summary>
        bool (*ShowsBox)() = nullptr;

        /// <summary>Keeps the crashed thread's last error (<see cref="MCCrashTrace::SetErrorKeeper"/>), if set.</summary>
        void (*KeepError)() = nullptr;

        /// <summary>
        /// The thread that writes the report, made at <see cref="MCCrashTrace::Install"/> so a crash needs no stack,
        /// heap or thread creation of its own: the crashed thread may have overflowed its stack or broken the heap.
        /// </summary>
        MCWin32Handle WorkerThread;

        /// <summary>The worker's id.</summary>
        DWORD WorkerId = 0;

        /// <summary>Set by the crashed thread to start the worker.</summary>
        MCWin32Handle CrashEvent;

        /// <summary>Set by the worker when the report and the dump are written.</summary>
        MCWin32Handle DoneEvent;

        /// <summary>
        /// The reports' record, open from <see cref="MCCrashTrace::SetRecordPath"/> on: opening a file takes the heap,
        /// which may be what broke.
        /// </summary>
        MCWin32Handle RecordFile;

        /// <summary>Where the report goes: stderr's handle (borrowed), or MCRedux.crash.txt; empty when nowhere.</summary>
        MCWin32Handle ReportFile;
    };

    /// <summary>
    /// The handler's state, never destroyed: the worker waits on its events while the process ends, and a crash in a
    /// static destructor still reaches it.
    /// </summary>
    MCCrashState& State()
    {
        static MCNeverDestroyed<MCCrashState> state;
        return *state;
    }

    /// <summary>The crash being reported, copied for the worker: its record and the crashed thread's registers.</summary>
    EXCEPTION_RECORD CrashRecord{};

    /// <summary>See <see cref="CrashRecord"/>.</summary>
    alignas(16) CONTEXT CrashContext{};

    /// <summary>The id of the thread that crashed.</summary>
    DWORD CrashThreadId = 0;

    /// <summary>Whether the crash's message box shows, asked at the fault: the game may leave its session meanwhile.</summary>
    bool CrashShowsBox = true;

    /// <summary>
    /// Port-only (Redux HD): how long, in ms, a crash that shows no box (one in a multiplayer session) waits for its
    /// report: the others wait on this game, whose links stay up until its process ends.
    /// </summary>
    constexpr DWORD MostSessionReportMs = 15'000;

    /// <summary>Windows' code for a heap found broken (ntstatus.h's STATUS_HEAP_CORRUPTION), which ends the process.</summary>
    constexpr DWORD HeapCorruption = 0xC0000374;

    /// <summary>Port-only (Redux HD): how long, in ms, the thread that found the heap broken waits for the record.</summary>
    constexpr DWORD MostHeapRecordMs = 3'000;

    /// <summary>The calls a broken heap's record has, at most.</summary>
    constexpr int MostHeapFrames = 64;

    /// <summary>
    /// The id of the first thread to enter the handler, 0 before one has; any other waits for it to end the process.
    /// </summary>
    volatile LONG Handling = 0;

    /// <summary>The report's path when it goes to a file, else empty.</summary>
    wchar_t ReportPath[MAX_PATH] = {};

    /// <summary>Whether a crash writes its dump and its report beside the executable.</summary>
    bool KeepsFiles = true;

    /// <summary>Frames print as the record has them: a module's name and offset, the function if known.</summary>
    bool PlainFrames = false;

    /// <summary>Formats into a static buffer and writes it to the report, without touching the heap.</summary>
    template <typename... Args> void Print(std::format_string<Args...> format, Args&&... args)
    {
        static std::array<char, 4096> buffer;
        const auto result = std::format_to_n(buffer.begin(), buffer.size(), format, std::forward<Args>(args)...);
        const HANDLE file = State().ReportFile.get();

        if (result.size <= 0 || !IsOpen(State().ReportFile))
        {
            return;
        }

        const DWORD size = static_cast<DWORD>(std::min<ptrdiff_t>(result.size, buffer.size()));
        DWORD written = 0;
        WriteFile(file, buffer.data(), size, &written, nullptr);
    }

    /// <summary>
    /// <paramref name="text"/> in UTF-8, in a static buffer (cut at its size), for <see cref="Print"/>: no heap.
    /// </summary>
    std::string_view Narrow(std::wstring_view text)
    {
        static std::array<char, MAX_PATH * 3> buffer;
        const int length = WideCharToMultiByte(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), buffer.data(),
                                               static_cast<int>(buffer.size()), nullptr, nullptr);
        return std::string_view(buffer.data(), static_cast<size_t>(std::max(length, 0)));
    }

    /// <summary>
    /// Fills <paramref name="path"/> with the executable's path, its extension replaced by
    /// <paramref name="extension"/>. False when the path doesn't fit.
    /// </summary>
    bool GetPathBesideExecutable(wchar_t (&path)[MAX_PATH], std::wstring_view extension)
    {
        const DWORD length = GetModuleFileNameW(nullptr, path, MAX_PATH);

        if (length == 0 || length >= MAX_PATH)
        {
            return false;
        }

        const size_t dot = std::wstring_view(path, length).rfind(L'.');

        if (dot == std::wstring_view::npos || dot + extension.size() >= MAX_PATH)
        {
            return false;
        }

        const std::span<wchar_t, MAX_PATH> all(path);
        std::ranges::copy(extension, all.begin() + static_cast<ptrdiff_t>(dot));
        all[dot + extension.size()] = L'\0';
        return true;
    }

    /// <summary>
    /// Writes MCRedux.dmp beside the executable: threads, stacks and the data segments. Returns whether it was written;
    /// <paramref name="path"/> gets its path.
    /// </summary>
    bool WriteDump(wchar_t (&path)[MAX_PATH])
    {
        if (!GetPathBesideExecutable(path, L".dmp"))
        {
            return false;
        }

        const MCWin32Handle file(
            CreateFileW(path, GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr));

        if (!IsOpen(file))
        {
            return false;
        }

        EXCEPTION_POINTERS exception{&CrashRecord, &CrashContext};
        MINIDUMP_EXCEPTION_INFORMATION info{};
        info.ThreadId = CrashThreadId;
        info.ExceptionPointers = &exception;
        info.ClientPointers = FALSE;
        const auto type = static_cast<MINIDUMP_TYPE>(MiniDumpWithDataSegs | MiniDumpWithIndirectlyReferencedMemory |
                                                     MiniDumpWithThreadInfo);
        return MiniDumpWriteDump(GetCurrentProcess(), GetCurrentProcessId(), file.get(), type, &info, nullptr,
                                 nullptr) != FALSE;
    }

    /// <summary>A SYMBOL_INFO with room for a name of MAX_SYM_NAME characters after it.</summary>
    struct MCSymbolBuffer
    {
        SYMBOL_INFO Info;
        std::array<char, MAX_SYM_NAME> Name;
    };

    /// <summary>Prints one stack frame: the function and source line when the PDB has them, else the module offset.</summary>
    void PrintFrame(int index, DWORD64 address)
    {
        static MCSymbolBuffer symbol;
        symbol.Info.SizeOfStruct = sizeof(SYMBOL_INFO);
        symbol.Info.MaxNameLen = MAX_SYM_NAME;
        DWORD64 displacement = 0;
        IMAGEHLP_LINE64 line{};
        line.SizeOfStruct = sizeof(line);
        DWORD lineDisplacement = 0;
        const HANDLE process = GetCurrentProcess();
        const bool haveSymbol = SymFromAddr(process, address, &displacement, &symbol.Info) != FALSE;
        const bool haveLine = SymGetLineFromAddr64(process, address, &lineDisplacement, &line) != FALSE;

        if (PlainFrames)
        {
            IMAGEHLP_MODULE64 module{};
            module.SizeOfStruct = sizeof(module);
            const DWORD64 base = SymGetModuleBase64(process, address);
            const std::string_view name = SymGetModuleInfo64(process, address, &module) != FALSE
                                              ? std::string_view(module.ModuleName)
                                              : std::string_view("?");

            if (haveSymbol)
            {
                Print("{} +0x{:x} {} + 0x{:x}\n", name, address - base, std::string_view(symbol.Info.Name),
                      displacement);
            }
            else
            {
                Print("{} +0x{:x}\n", name, address - base);
            }

            return;
        }

        if (haveSymbol && haveLine)
        {
            Print("  #{:02} {}+0x{:x}  {}({})\n", index, std::string_view(symbol.Info.Name), displacement,
                  std::string_view(line.FileName), line.LineNumber);
        }
        else if (haveSymbol)
        {
            Print("  #{:02} {}+0x{:x}\n", index, std::string_view(symbol.Info.Name), displacement);
        }
        else
        {
            const DWORD64 base = SymGetModuleBase64(process, address);
            Print("  #{:02} 0x{:x} (module 0x{:x} + 0x{:x})\n", index, address, base, address - base);
        }
    }

    /// <summary>Prints the exception's line: what failed, where and on which thread.</summary>
    void PrintException()
    {
        const EXCEPTION_RECORD& record = CrashRecord;
        Print("\nCrash: exception 0x{:08x} at 0x{:016X} on thread {}", record.ExceptionCode,
              reinterpret_cast<uintptr_t>(record.ExceptionAddress), CrashThreadId);

        if (record.ExceptionCode == EXCEPTION_ACCESS_VIOLATION && record.NumberParameters >= 2)
        {
            Print(" ({} 0x{:x})", record.ExceptionInformation[0] == 1 ? "writing" : "reading",
                  record.ExceptionInformation[1]);
        }
        else if (record.ExceptionCode == EXCEPTION_STACK_OVERFLOW)
        {
            Print(" (stack overflow)");
        }

        Print("\n");
    }

    /// <summary>
    /// Port-only (Redux HD): the crashed thread's calls, each a module's name and an offset in it, by Windows' own unwind
    /// tables: DbgHelp's walk needs the heap, which broke.
    /// </summary>
    void PrintHeapFrames()
    {
        static CONTEXT context;
        context = CrashContext;

        for (int index = 0; index < MostHeapFrames && context.Rip != 0; ++index)
        {
            static wchar_t path[MAX_PATH];
            void* module = nullptr;

            const DWORD length = RtlPcToFileHeader(reinterpret_cast<void*>(context.Rip), &module) != nullptr
                                     ? GetModuleFileNameW(static_cast<HMODULE>(module), path, MAX_PATH)
                                     : 0;

            // A path cut short would end in a folder's name, which is the player's.
            if (length != 0 && length < MAX_PATH)
            {
                std::wstring_view name(path);
                name.remove_prefix(name.find_last_of(L'\\') + 1);
                Print("{} +0x{:x}\n", Narrow(name.substr(0, name.find_last_of(L'.'))),
                      context.Rip - reinterpret_cast<DWORD64>(module));
            }
            else
            {
                Print("? +0x{:x}\n", context.Rip);
            }

            DWORD64 base = 0;

            if (PRUNTIME_FUNCTION function = RtlLookupFunctionEntry(context.Rip, &base, nullptr); function != nullptr)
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
        }
    }

    /// <summary>Prints the exception and the crashed thread's symbolized stack.</summary>
    void PrintStack()
    {
        const EXCEPTION_RECORD& record = CrashRecord;
        PrintException();

        const HANDLE process = GetCurrentProcess();
        const MCWin32Handle thread(OpenThread(THREAD_ALL_ACCESS, FALSE, CrashThreadId));
        SymSetOptions(SYMOPT_LOAD_LINES | SYMOPT_UNDNAME | SYMOPT_DEFERRED_LOADS);
        SymInitialize(process, nullptr, TRUE);

        static CONTEXT context;
        context = CrashContext;
        STACKFRAME64 frame{};
        frame.AddrPC.Offset = context.Rip;
        frame.AddrPC.Mode = AddrModeFlat;
        frame.AddrFrame.Offset = context.Rbp;
        frame.AddrFrame.Mode = AddrModeFlat;
        frame.AddrStack.Offset = context.Rsp;
        frame.AddrStack.Mode = AddrModeFlat;

        // A stack overflow is deep recursion: the top frames show where it loops, the bottom ones how it got there.
        const int maxFrames = record.ExceptionCode == EXCEPTION_STACK_OVERFLOW ? 4096 : 64;

        for (int index = 0; index < maxFrames; ++index)
        {
            if (!StackWalk64(IMAGE_FILE_MACHINE_AMD64, process, thread.get(), &frame, &context, nullptr,
                             SymFunctionTableAccess64, SymGetModuleBase64, nullptr))
            {
                break;
            }

            if (frame.AddrPC.Offset == 0)
            {
                break;
            }

            PrintFrame(index, frame.AddrPC.Offset);
        }

        SymCleanup(process);
    }

    /// <summary>The stack as the record has it, guarded (its function holds no objects, as __try needs).</summary>
    void PrintPlainStack()
    {
        PlainFrames = true;

        __try
        {
            if (CrashRecord.ExceptionCode == HeapCorruption)
            {
                PrintException();
                PrintHeapFrames();
            }
            else
            {
                PrintStack();
            }
        }

        __except (EXCEPTION_EXECUTE_HANDLER)
        {
        }

        PlainFrames = false;
    }

    /// <summary>Writes the reports' record, when there is a path for it, the report's file set aside meanwhile.</summary>
    void WriteRecord()
    {
        if (!IsOpen(State().RecordFile))
        {
            return;
        }

        MCWin32Handle report = std::move(State().ReportFile);
        State().ReportFile = std::move(State().RecordFile);

        // An earlier run's record is cut away.
        if (IsOpen(State().ReportFile) && SetEndOfFile(State().ReportFile.get()) != FALSE)
        {
            PrintPlainStack();
        }

        State().ReportFile = std::move(report);
    }

    /// <summary>Runs the reporter, if any, its stderr going where the report goes.</summary>
    void RunReporter()
    {
        if (!State().Reporter)
        {
            return;
        }

        if (ReportPath[0] != L'\0')
        {
            // The reporter prints with stdio: point stderr at the end of the report.
            FILE* stream = nullptr;

            if (_wfreopen_s(&stream, ReportPath, L"a", stderr) != 0)
            {
                return;
            }
        }

        State().Reporter();
        std::fflush(stderr);
    }

    /// <summary>
    /// Opens the report: stderr, or, started without a terminal (stderr goes nowhere), MCRedux.crash.txt beside the
    /// executable, whose path <see cref="ReportPath"/> then holds.
    /// </summary>
    void OpenReport()
    {
        MCWin32Handle& reportFile = State().ReportFile;

        if (KeepsFiles && !MCConsole::HasOutput() && GetPathBesideExecutable(ReportPath, L".crash.txt"))
        {
            reportFile = MCWin32Handle(CreateFileW(ReportPath, GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE,
                                                   nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr));

            if (!IsOpen(reportFile))
            {
                ReportPath[0] = L'\0';
            }
        }
        else
        {
            ReportPath[0] = L'\0';
            std::fflush(stderr);
            reportFile = MCWin32Handle(GetStdHandle(STD_ERROR_HANDLE), MCHandleCloser{false});
        }
    }

    /// <summary>Opens the report file again to add to it (when the report goes to a file).</summary>
    void ReopenReport()
    {
        if (ReportPath[0] != L'\0')
        {
            State().ReportFile =
                MCWin32Handle(CreateFileW(ReportPath, FILE_APPEND_DATA, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr,
                                          OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr));
        }
    }

    /// <summary>Closes the report file, so the reporter's stdio can add to it (stderr stays as it is).</summary>
    void CloseReport()
    {
        if (ReportPath[0] != L'\0')
        {
            State().ReportFile.reset();
        }
    }

    /// <summary>
    /// Writes the record, then the dump, then the report, then runs the reporter, each step guarded: a fault in one (the
    /// state it reads may be what broke) costs only what comes after it in that step. The record, a few lines sent at the
    /// next start, first: the dump may be slow, and the wait for it end (<see cref="MostSessionReportMs"/>).
    /// </summary>
    void WriteCrashReport()
    {
        WriteRecord();
        wchar_t dumpPath[MAX_PATH] = {};
        bool dumped = false;

        __try
        {
            dumped = KeepsFiles && WriteDump(dumpPath);
        }

        __except (EXCEPTION_EXECUTE_HANDLER)
        {
        }

        OpenReport();

        __try
        {
            PrintStack();
        }

        __except (EXCEPTION_EXECUTE_HANDLER)
        {
            Print("\n(the stack walk faulted)\n");
        }

        if (dumped)
        {
            Print("Minidump: {}\n", Narrow(dumpPath));
        }
        else if (KeepsFiles)
        {
            Print("Minidump: not written (error {})\n", GetLastError());
        }

        CloseReport();

        __try
        {
            RunReporter();
        }

        __except (EXCEPTION_EXECUTE_HANDLER)
        {
            ReopenReport();
            Print("\n(the reporter faulted)\n");
            CloseReport();
        }

        if (ReportPath[0] != L'\0' && CrashShowsBox)
        {
            // The program's name: the report is named after it.
            wchar_t name[MAX_PATH];
            const wchar_t* const folderEnd = wcsrchr(ReportPath, L'\\');
            wcscpy_s(name, folderEnd != nullptr ? folderEnd + 1 : ReportPath);

            if (wchar_t* const extension = wcschr(name, L'.'); extension != nullptr)
            {
                *extension = L'\0';
            }

            wchar_t message[MAX_PATH * 2 + 64];
            swprintf_s(message, L"%ls crashed. The report is in\n%ls", name, ReportPath);
            MessageBoxW(nullptr, message, name, MB_OK | MB_ICONERROR | MB_TOPMOST);
        }
    }

    /// <summary>The worker: sleeps until a crash, then writes its report.</summary>
    DWORD WINAPI CrashWorker(void*)
    {
        WaitForSingleObject(State().CrashEvent.get(), INFINITE);

        // A broken heap's: the record alone, as the dump and the report need the heap.
        if (CrashRecord.ExceptionCode == HeapCorruption)
        {
            WriteRecord();
        }
        else
        {
            WriteCrashReport();
        }

        SetEvent(State().DoneEvent.get());
        return 0;
    }

    /// <summary>
    /// Port-only (Redux HD): has the crashed thread's last error kept, on that thread, guarded (its function holds no
    /// objects, as __try needs): the report goes on without it when what it reads is what broke.
    /// </summary>
    void KeepLastError()
    {
        void (*const keepError)() = State().KeepError;

        if (keepError == nullptr || CrashRecord.ExceptionCode == EXCEPTION_STACK_OVERFLOW)
        {
            return;
        }

        __try
        {
            keepError();
        }

        __except (EXCEPTION_EXECUTE_HANDLER)
        {
        }
    }

    /// <summary>
    /// Port-only (Redux HD): Windows ends a process whose heap it finds broken without asking the unhandled exception's
    /// handler; only a vectored one sees it (as Crashpad's does). Its record is written, and Windows goes on ending it.
    /// </summary>
    LONG CALLBACK OnHeapCorruption(EXCEPTION_POINTERS* exception)
    {
        const LONG thread = static_cast<LONG>(GetCurrentThreadId());

        if (exception->ExceptionRecord->ExceptionCode != HeapCorruption || State().WorkerThread == nullptr ||
            InterlockedCompareExchange(&Handling, thread, 0) != 0)
        {
            return EXCEPTION_CONTINUE_SEARCH;
        }

        CrashRecord = *exception->ExceptionRecord;
        CrashContext = *exception->ContextRecord;
        CrashThreadId = static_cast<DWORD>(thread);
        // Not the thread's last error (KeepLastError): SDL may take a lock for it, held where the heap is waited for.
        SetEvent(State().CrashEvent.get());
        WaitForSingleObject(State().DoneEvent.get(), MostHeapRecordMs);
        return EXCEPTION_CONTINUE_SEARCH;
    }

    LONG WINAPI OnUnhandledException(EXCEPTION_POINTERS* exception)
    {
        // This runs on the crashed thread, maybe at the end of its stack: it only hands the crash to the worker, with
        // what the thread alone can read (KeepLastError).
        const LONG thread = static_cast<LONG>(GetCurrentThreadId());

        if (const LONG first = InterlockedCompareExchange(&Handling, thread, 0); first != 0)
        {
            // Port fix (Redux HD): this thread again, as it hands its crash on or writes the report itself: nothing else
            // would end the process. Nor would anything if the report's own thread fails: the crashed one waits for it.
            if (first == thread || GetCurrentThreadId() == State().WorkerId)
            {
                TerminateProcess(GetCurrentProcess(), exception->ExceptionRecord->ExceptionCode);
            }

            // Another thread crashed first: its report ends the process.
            Sleep(INFINITE);
        }

        CrashRecord = *exception->ExceptionRecord;
        CrashContext = *exception->ContextRecord;
        CrashThreadId = static_cast<DWORD>(thread);
        MCCrashState& state = State();
        CrashShowsBox = state.ShowsBox == nullptr || state.ShowsBox();
        KeepLastError();

        if (state.WorkerThread != nullptr)
        {
            SetEvent(state.CrashEvent.get());

            if (WaitForSingleObject(state.DoneEvent.get(), CrashShowsBox ? INFINITE : MostSessionReportMs) ==
                WAIT_TIMEOUT)
            {
                TerminateProcess(GetCurrentProcess(), CrashRecord.ExceptionCode);
            }
        }
        else if (CrashShowsBox)
        {
            WriteCrashReport();
        }
        else
        {
            // Port fix (Redux HD): with no worker nothing times the report, whose dump may hang on what broke, while a
            // session's other players wait on this game: the record alone, for the next start to send.
            WriteRecord();
            TerminateProcess(GetCurrentProcess(), CrashRecord.ExceptionCode);
        }

        // The report is written: Windows keeps no second one (LetSystemRecord).
        SetErrorMode(GetErrorMode() | SEM_NOGPFAULTERRORBOX);
        return EXCEPTION_CONTINUE_SEARCH;
    }
}

namespace
{
    /// <summary>The exception code a CRT failure is raised as (an application error code: 0xE0000000 | 'CRT').</summary>
    constexpr DWORD CrtFailureException = 0xE0435254;

    /// <summary>Ends a CRT failure as a crash the handler reports: the stack it shows is the failing code's.</summary>
    [[noreturn]] void RaiseCrtFailure()
    {
        RaiseException(CrtFailureException, EXCEPTION_NONCONTINUABLE, 0, nullptr);
        std::_Exit(3);
    }

#ifdef _DEBUG
    /// <summary>
    /// A Debug CRT assertion or error (a checked iterator, "vector subscript out of range"): prints the CRT's message
    /// and crashes, instead of the CRT's Abort/Retry/Ignore box.
    /// </summary>
    int __cdecl OnCrtReport(int reportType, char* message, int* returnValue)
    {
        if (reportType == _CRT_WARN)
        {
            return FALSE;
        }

        std::fprintf(stderr, "CRT %s: %s\n", reportType == _CRT_ASSERT ? "assertion" : "error",
                     message != nullptr ? message : "");
        std::fflush(stderr);

        if (returnValue != nullptr)
        {
            *returnValue = 0;
        }

        RaiseCrtFailure();
    }
#endif

    /// <summary>abort() (std::terminate, a failed assert()): a crash, not the CRT's "abort() has been called" box.</summary>
    void __cdecl OnAbort(int)
    {
        std::fputs("abort() called\n", stderr);
        std::fflush(stderr);
        RaiseCrtFailure();
    }

    /// <summary>A CRT function given a bad argument.</summary>
    void __cdecl OnInvalidParameter(const wchar_t* expression, const wchar_t* function, const wchar_t* file,
                                    unsigned int line, uintptr_t)
    {
        std::fprintf(stderr, "invalid parameter: %ls in %ls (%ls:%u)\n", expression != nullptr ? expression : L"?",
                     function != nullptr ? function : L"?", file != nullptr ? file : L"?", line);
        std::fflush(stderr);
        RaiseCrtFailure();
    }

    /// <summary>A pure virtual function called (an object used during its construction or destruction).</summary>
    void __cdecl OnPureCall()
    {
        std::fputs("pure virtual function call\n", stderr);
        std::fflush(stderr);
        RaiseCrtFailure();
    }
}

void MCCrashTrace::Install()
{
    // The CRT's own failures become crashes the handler below reports and dumps, never a dialog (which an unattended
    // run would wait on forever); nor does Windows show its "stopped working" box after the dump is written.
#ifdef _DEBUG
    _CrtSetReportHook2(_CRT_RPTHOOK_INSTALL, OnCrtReport);
#endif
    _set_abort_behavior(0, _WRITE_ABORT_MSG | _CALL_REPORTFAULT);
    std::signal(SIGABRT, OnAbort);
    _set_invalid_parameter_handler(OnInvalidParameter);
    _set_purecall_handler(OnPureCall);
    SetErrorMode(GetErrorMode() | SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX);

    MCCrashState& state = State();
    state.CrashEvent.reset(CreateEventW(nullptr, TRUE, FALSE, nullptr));
    state.DoneEvent.reset(CreateEventW(nullptr, TRUE, FALSE, nullptr));

    if (state.CrashEvent != nullptr && state.DoneEvent != nullptr)
    {
        state.WorkerThread.reset(CreateThread(nullptr, 1024 * 1024, CrashWorker, nullptr,
                                              STACK_SIZE_PARAM_IS_A_RESERVATION, &state.WorkerId));
    }

    SetUnhandledExceptionFilter(OnUnhandledException);
    constexpr ULONG Last = 0;
    AddVectoredExceptionHandler(Last, OnHeapCorruption);
}

void MCCrashTrace::LetSystemRecord()
{
    // Recorded, but with nothing shown over the game's end: else it stays unrecorded.
    if (SUCCEEDED(WerSetFlags(WER_FAULT_REPORTING_NO_UI)))
    {
        SetErrorMode(GetErrorMode() & ~static_cast<UINT>(SEM_NOGPFAULTERRORBOX));
    }
}

void MCCrashTrace::SetReporter(std::function<void()> reporter)
{
    State().Reporter = std::move(reporter);
}

void MCCrashTrace::SetBoxAsk(bool (*showsBox)())
{
    State().ShowsBox = showsBox;
}

void MCCrashTrace::SetErrorKeeper(void (*keepError)())
{
    State().KeepError = keepError;
}

void MCCrashTrace::KeepNoFiles()
{
    KeepsFiles = false;
}

void MCCrashTrace::SetRecordPath(const std::filesystem::path& path)
{
    // Opened as it is: the last run's record is still to be read. Another copy of the game may have it open too.
    State().RecordFile =
        MCWin32Handle(path.empty() ? nullptr
                                   : CreateFileW(path.c_str(), GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE,
                                                 nullptr, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr));
}

#elifndef __linux__

// The Mac's system keeps its own reports of a crash. (Linux's is MCCrashTraceLinux.cpp.)

void MCCrashTrace::Install()
{
}

void MCCrashTrace::LetSystemRecord()
{
}

void MCCrashTrace::SetReporter(std::function<void()>)
{
}

void MCCrashTrace::SetBoxAsk(bool (*)())
{
}

void MCCrashTrace::SetErrorKeeper(void (*)())
{
}

void MCCrashTrace::KeepNoFiles()
{
}

void MCCrashTrace::SetRecordPath(const std::filesystem::path&)
{
}

#endif
