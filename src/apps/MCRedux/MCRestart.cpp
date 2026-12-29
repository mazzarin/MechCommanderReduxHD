// Built without the precompiled header: windows.h and MCCore's Win32 stand-ins can't meet.
#include "MCRestart.h"

#include <SDL3/SDL_log.h>
#include <filesystem>
#include <system_error>
#include <vector>

#ifdef _WIN32
#include "MCSetupRun.h"

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#else
#include <cstring>
#include <expected>
#ifdef __APPLE__
#include <mach-o/dyld.h>
#endif
#include <spawn.h>
#include <sys/wait.h>

extern char** environ;
#endif

namespace
{
#ifdef _WIN32
    /// <summary>The first try at the program's path, doubled until it fits.</summary>
    constexpr DWORD FirstPathLength = MAX_PATH;
#else
#ifdef __APPLE__
    /// <summary>
    /// LaunchServices' tool, which starts an app as the Finder does, focused; its switches for a new copy even while
    /// one runs, and for the words passed on to the app.
    /// </summary>
    constexpr std::string_view OpenTool = "/usr/bin/open";
    constexpr std::string_view NewCopySwitch = "-n";
    constexpr std::string_view ArgumentsSwitch = "--args";
#endif

    /// <summary>
    /// What starts <paramref name="program"/>, before the words for it. In a Mac's app, LaunchServices starts the new copy
    /// (-n: even while another one is still closing); a bare build, and Linux's program, runs itself.
    /// </summary>
    std::vector<std::string> StartOf(const std::filesystem::path& program)
    {
#ifdef __APPLE__
        const std::filesystem::path macOS = program.parent_path();
        const std::filesystem::path app = macOS.parent_path().parent_path();

        if (macOS.filename() == "MacOS" && app.extension() == ".app")
        {
            return {std::string(OpenTool), std::string(NewCopySwitch), app.string(), std::string(ArgumentsSwitch)};
        }
#endif

        return {program.string()};
    }

    /// <summary>Starts the first of <paramref name="words"/> with the others.</summary>
    /// <returns>Its process; or the system's error.</returns>
    std::expected<pid_t, int> Spawn(std::vector<std::string> words)
    {
        std::vector<char*> argv;

        for (std::string& word : words)
        {
            argv.push_back(word.data());
        }

        argv.push_back(nullptr);
        pid_t started = 0;
        const int error = posix_spawn(&started, words.front().c_str(), nullptr, nullptr, argv.data(), environ);
        return error == 0 ? std::expected<pid_t, int>(started) : std::unexpected(error);
    }
#endif
}

std::filesystem::path MCProgramPath()
{
#ifdef _WIN32
    std::wstring program(FirstPathLength, L'\0');
    DWORD length = 0;

    while ((length = GetModuleFileNameW(nullptr, program.data(), static_cast<DWORD>(program.size()))) == program.size())
    {
        program.resize(program.size() * 2);
    }

    program.resize(length);
    return std::filesystem::path(program);
#elifdef __APPLE__
    uint32_t size = 0;
    _NSGetExecutablePath(nullptr, &size);
    std::string path(size, '\0');

    if (_NSGetExecutablePath(path.data(), &size) != 0)
    {
        return {};
    }

    path.resize(std::strlen(path.c_str()));

    // Started by a link to it (one in ~/bin), the system gives the link's path: the programs beside it are the real one's.
    std::error_code unresolved;
    const std::filesystem::path real = std::filesystem::canonical(path, unresolved);
    return unresolved ? std::filesystem::path(path) : real;
#else
    // The file itself, whatever link it was started by; empty where /proc can't be read.
    // (From Lukas-tek-no-logic's Linux build, pull request 7.)
    std::error_code error;
    return std::filesystem::read_symlink("/proc/self/exe", error);
#endif
}

#ifndef __linux__
bool MCStartAgain([[maybe_unused]] std::span<const std::string> arguments, std::span<const std::string> added)
{
#ifdef _WIN32
    // Windows' own command line, as it was given: nothing lost turning it into words and back.
    const std::wstring program = MCProgramPath().wstring();

    if (program.empty())
    {
        SDL_Log("Updater: the game can't start again: its path is unknown (error %lu)", GetLastError());
        return false;
    }

    std::wstring commandLine = GetCommandLineW();

    for (const std::string& word : added)
    {
        commandLine += L' ';
        commandLine.append(word.begin(), word.end());
    }

    STARTUPINFOW startup{};
    startup.cb = sizeof(startup);
    PROCESS_INFORMATION process{};

    // Out of the game's job where only that outlives it (a lobby's that ends its processes as the game exits).
    if (!CreateProcessW(program.c_str(), commandLine.data(), nullptr, nullptr, FALSE, MCOutlivingFlags(), nullptr,
                        nullptr, &startup, &process))
    {
        SDL_Log("Updater: the game can't start again (error %lu)", GetLastError());
        return false;
    }

    CloseHandle(process.hThread);
    CloseHandle(process.hProcess);
    return true;
#else
    const std::filesystem::path program = MCProgramPath();

    if (program.empty())
    {
        SDL_Log("Updater: the game can't start again: its path is unknown");
        return false;
    }

    std::vector<std::string> words = StartOf(program);

    if (!arguments.empty())
    {
        words.insert(words.end(), arguments.begin() + 1, arguments.end());
    }

    words.insert(words.end(), added.begin(), added.end());

    if (const auto started = Spawn(std::move(words)); !started)
    {
        SDL_Log("Updater: the game can't start again (%s)", std::strerror(started.error()));
        return false;
    }

    return true;
#endif
}
#endif

#ifndef _WIN32
bool MCStartProgram(const std::filesystem::path& program, std::span<const std::string> words)
{
    std::error_code error;

    if (!std::filesystem::exists(program, error))
    {
        SDL_Log("%s can't start: it isn't there", program.c_str());
        return false;
    }

    std::vector<std::string> all = StartOf(program);
    // LaunchServices' tool, with what it's told.
    const bool isApp = all.size() > 1;
    all.insert(all.end(), words.begin(), words.end());
    const auto started = Spawn(std::move(all));

    if (!started)
    {
        SDL_Log("%s can't start (%s)", program.c_str(), std::strerror(started.error()));
        return false;
    }

    // LaunchServices' tool is done once the app has started, or says why it couldn't.
    int status = 0;

    if (isApp && (waitpid(*started, &status, 0) != *started || !WIFEXITED(status) || WEXITSTATUS(status) != 0))
    {
        SDL_Log("%s can't start (open says %d)", program.c_str(), status);
        return false;
    }

    return true;
}
#endif
