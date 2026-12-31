// Linux's crash trace (MCCrashTrace.h). Built without the precompiled header, as the platforms' files.
//
// Everything from the signal on runs on a stack of its own, as the crashed one may be full, and takes no heap and no lock
// (the crash may have come inside either), but for the reporter, which comes last and has only so long.
#include "MCCrashTrace.h"
#include "MCCallsLinux.h"

#include "platform/MCNeverDestroyed.h"

#include <SDL3/SDL_log.h>
#include <algorithm>
#include <array>
#include <atomic>
#include <cerrno>
#include <climits>
#include <csignal>
#include <cstring>
#include <dlfcn.h>
#include <fcntl.h>
#include <format>
#include <link.h>
#include <memory>
#include <optional>
#include <string>
#include <sys/stat.h>
#include <system_error>
#include <ucontext.h>
#include <unistd.h>

namespace
{
    /// <summary>A signal that ends the game, and its name.</summary>
    struct MCFatalSignal
    {
        int Number;
        std::string_view Name;
    };

    constexpr std::array FatalSignals = {MCFatalSignal{SIGSEGV, "SIGSEGV"}, MCFatalSignal{SIGBUS, "SIGBUS"},
                                         MCFatalSignal{SIGILL, "SIGILL"}, MCFatalSignal{SIGFPE, "SIGFPE"},
                                         MCFatalSignal{SIGABRT, "SIGABRT"}};

    constexpr size_t SignalStackBytes = 256 * 1024;
    /// <summary>The calls written, at most (a report keeps 40).</summary>
    constexpr int MostCalls = 64;
    constexpr size_t MostLine = 1024;
    /// <summary>
    /// How long a crash's writing may take, in seconds, as Windows' in a multiplayer session (the others wait on this
    /// game's process to end): the system then ends it.
    /// </summary>
    constexpr unsigned MostSeconds = 15;
    /// <summary>x86-64's page fault among its traps, and the bit of its error that says it was writing.</summary>
    constexpr greg_t PageFault = 14;
    constexpr greg_t WroteBit = 2;
    /// <summary>A fault this near the stack's end is the stack running out: what's near it is otherwise there.</summary>
    constexpr uintptr_t StackEndBytes = 64 * 1024;

    /// <summary>What a crash finds set (<see cref="MCCrashTrace::SetReporter"/>), whatever the program has taken down.</summary>
    std::function<void()>& Reporter()
    {
        static MCNeverDestroyed<std::function<void()>> reporter;
        return *reporter;
    }

    alignas(std::max_align_t) std::array<std::byte, SignalStackBytes> SignalStack;
    /// <summary>The reports' record's path (<see cref="MCCrashTrace::SetRecordPath"/>), else empty.</summary>
    std::array<char, PATH_MAX> RecordPath{};
    /// <summary>Keeps the crashed thread's last error (<see cref="MCCrashTrace::SetErrorKeeper"/>), if set.</summary>
    std::atomic<void (*)()> KeepError = nullptr;
    /// <summary>The thread whose crash is being written; 0 before one is.</summary>
    std::atomic<pid_t> Handling = 0;

    /// <summary>Writes a line, cut at <see cref="MostLine"/>. One that can't be written is let go: there's no one to tell.</summary>
    template <typename... Args> void Print(int file, std::format_string<Args...> format, Args&&... args)
    {
        std::array<char, MostLine> line;
        const auto made = std::format_to_n(line.data(), line.size(), format, std::forward<Args>(args)...);
        std::string_view rest(line.data(), made.out);

        while (!rest.empty())
        {
            const ssize_t written = write(file, rest.data(), rest.size());

            if (written > 0)
            {
                rest.remove_prefix(static_cast<size_t>(written));
            }
            else if (written == 0 || errno != EINTR)
            {
                return;
            }
        }
    }

    /// <summary>The signal's line, as Windows' record has the exception's: the reports' server groups crashes by it.</summary>
    void PrintSignal(int file, int number, const siginfo_t& info, const greg_t* registers)
    {
        const auto signal = std::ranges::find(FatalSignals, number, &MCFatalSignal::Number);
        const auto at = static_cast<uintptr_t>(registers[REG_RIP]);
        const auto stack = static_cast<uintptr_t>(registers[REG_RSP]);
        const auto touched = reinterpret_cast<uintptr_t>(info.si_addr);
        Print(file, "Crash: {} at 0x{:016X} on thread {}", signal->Name, at, gettid());

        // (An address the processor can't have at all isn't a page fault, and isn't told.)
        if (number == SIGSEGV && registers[REG_TRAPNO] == PageFault)
        {
            if (touched < stack + StackEndBytes && touched + StackEndBytes > stack)
            {
                Print(file, " (stack overflow)");
            }
            else
            {
                Print(file, " ({} 0x{:x})", (registers[REG_ERR] & WroteBit) != 0 ? "writing" : "reading", touched);
            }
        }

        Print(file, "\n");
    }

    void PrintCall(int file, uintptr_t call)
    {
        const MCCallsLinux::MCPlace place = MCCallsLinux::PlaceOf(call);
        Print(file, "{} +0x{:x}\n", place.Module, place.Offset);
    }

    /// <summary>The crashed thread's calls, a line each, written as they're found: a broken stack may end the walk.</summary>
    void PrintCalls(int file, const greg_t* registers)
    {
        const auto at = static_cast<uintptr_t>(registers[REG_RIP]);

        if (!MCCallsLinux::PlaceOf(at).Known)
        {
            // A call to nowhere, which nothing can be unwound from: who made it is the last thing on the stack.
            PrintCall(file, at);

            if (const uintptr_t caller = *reinterpret_cast<const uintptr_t*>(registers[REG_RSP]) - 1;
                MCCallsLinux::PlaceOf(caller).Known)
            {
                PrintCall(file, caller);
            }

            return;
        }

        bool reached = false;
        int written = 0;
        MCCallsLinux::Walk(
            [&](uintptr_t call, bool interrupted)
            {
                // Before the one interrupted are the handler's own.
                reached = reached || interrupted;

                if (reached)
                {
                    PrintCall(file, call);
                    written++;
                }

                return written < MostCalls;
            });

        if (written == 0)
        {
            PrintCall(file, at);
        }
    }

    void PrintCrash(int file, int number, const siginfo_t& info, const greg_t* registers)
    {
        PrintSignal(file, number, info, registers);
        PrintCalls(file, registers);
    }

    /// <summary>Writes the reports' record, if there's a path for it.</summary>
    void WriteRecord(int number, const siginfo_t& info, const greg_t* registers)
    {
        if (RecordPath.front() == '\0')
        {
            return;
        }

        const int file = open(RecordPath.data(), O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, S_IRUSR | S_IWUSR);

        if (file < 0)
        {
            return;
        }

        PrintCrash(file, number, info, registers);
        close(file);
    }

    /// <summary>Has the system end the game as it does one that catches nothing (its core dump, its exit), once this returns.</summary>
    void LeaveToSystem(int number)
    {
        std::signal(number, SIG_DFL);
        raise(number);
    }

    /// <summary>
    /// A fatal signal, on the crashed thread. The record comes first: a second fault, in writing the rest, ends the game.
    /// </summary>
    void OnFatalSignal(int number, siginfo_t* info, void* context)
    {
        const pid_t thread = gettid();
        pid_t first = 0;

        if (!Handling.compare_exchange_strong(first, thread))
        {
            // Another thread crashed first: its report ends the process. This one again: the reporter gave up.
            while (first != thread)
            {
                pause();
            }

            LeaveToSystem(number);
            return;
        }

        std::signal(SIGALRM, SIG_DFL);
        sigset_t alarmOnly;
        sigemptyset(&alarmOnly);
        sigaddset(&alarmOnly, SIGALRM);
        pthread_sigmask(SIG_UNBLOCK, &alarmOnly, nullptr);
        alarm(MostSeconds);

        const greg_t* const registers = static_cast<const ucontext_t*>(context)->uc_mcontext.gregs;
        WriteRecord(number, *info, registers);
        Print(STDERR_FILENO, "\n");
        PrintCrash(STDERR_FILENO, number, *info, registers);

        // The record is whole by now: a fault in this ends the game without it.
        if (void (*const keepError)() = KeepError.load(); keepError != nullptr)
        {
            keepError();
        }

        if (Reporter())
        {
            Reporter()();
        }

        LeaveToSystem(number);
    }

    /// <summary>The program's file name.</summary>
    const std::string& ProgramName()
    {
        static MCNeverDestroyed<std::string> name(
            []
            {
                std::error_code error;
                const std::string file = std::filesystem::read_symlink("/proc/self/exe", error).filename().string();
                return error ? std::string(program_invocation_short_name) : file;
            }());
        return *name;
    }
}

auto MCCallsLinux::PlaceOf(uintptr_t address) -> MCPlace
{
    dl_find_object found{};

    // The one lookup of a module that a signal's handler may make (glibc's manual); dladdr takes the loader's lock.
    if (_dl_find_object(reinterpret_cast<void*>(address), &found) != 0)
    {
        return {.Offset = address};
    }

    // The program itself has no name there.
    const std::string_view path = found.dlfo_link_map->l_name;
    return {.Module = path.empty() ? std::string_view(ProgramName()) : path.substr(path.rfind('/') + 1),
            .Offset = address - found.dlfo_link_map->l_addr,
            .Known = true};
}

void MCCrashTrace::Install()
{
    // Both made now, not at a crash.
    ProgramName();
    Reporter();

    const stack_t stack{.ss_sp = SignalStack.data(), .ss_flags = 0, .ss_size = SignalStack.size()};
    struct sigaction action{};
    action.sa_sigaction = &OnFatalSignal;
    // The stack is this thread's, the game's own: another's crash is written from its own stack.
    action.sa_flags = SA_SIGINFO | SA_ONSTACK;
    sigemptyset(&action.sa_mask);

    if (sigaltstack(&stack, nullptr) != 0)
    {
        SDL_Log("Crash trace: no stack for it (%s): a stack overflow leaves no record", std::strerror(errno));
    }

    for (const MCFatalSignal& signal : FatalSignals)
    {
        if (sigaction(signal.Number, &action, nullptr) != 0)
        {
            SDL_Log("Crash trace: %s can't be caught (%s): it leaves no record", signal.Name.data(),
                    std::strerror(errno));
        }
    }
}

void MCCrashTrace::SetReporter(std::function<void()> reporter)
{
    Reporter() = std::move(reporter);
}

void MCCrashTrace::SetBoxAsk(bool (*)())
{
    // No box is shown.
}

void MCCrashTrace::SetErrorKeeper(void (*keepError)())
{
    KeepError = keepError;
}

void MCCrashTrace::LetSystemRecord()
{
    // The system keeps its own as it's set to.
}

void MCCrashTrace::KeepNoFiles()
{
    // None is kept beside the executable.
}

void MCCrashTrace::SetRecordPath(const std::filesystem::path& path)
{
    const std::string& text = path.native();

    // A path too long for the buffer goes unwritten rather than cut.
    if (text.size() >= RecordPath.size())
    {
        RecordPath.front() = '\0';
        return;
    }

    std::ranges::copy(text, RecordPath.begin());
    RecordPath[text.size()] = '\0';
}
