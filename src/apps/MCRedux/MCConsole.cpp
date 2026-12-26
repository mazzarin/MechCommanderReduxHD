// Built without the precompiled header: MCCore's Win32 stand-ins (MCWin32Defs.h) and Windows.h cannot meet.
#include "MCConsole.h"

#include <algorithm>
#include <cstdio>
#include <format>
#include <iostream>

#ifdef _WIN32

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <Windows.h>
#include <io.h>

void MCConsole::AttachParent()
{
    if (HasOutput() || !AttachConsole(ATTACH_PARENT_PROCESS))
    {
        return;
    }

    FILE* stream = nullptr;
    freopen_s(&stream, "CONOUT$", "w", stdout);
    freopen_s(&stream, "CONOUT$", "w", stderr);
}

bool MCConsole::HasOutput()
{
    return _fileno(stderr) >= 0 && _get_osfhandle(_fileno(stderr)) >= 0;
}

std::optional<std::string> MCConsole::ReadLine(std::string_view prompt, bool hidden)
{
    // The longest line read: a password, an email or a name, each far shorter.
    constexpr DWORD MostCharacters = 1024;
    const HANDLE input = CreateFileW(L"CONIN$", GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE,
                                     nullptr, OPEN_EXISTING, 0, nullptr);

    if (input == INVALID_HANDLE_VALUE)
    {
        return std::nullopt;
    }

    DWORD mode = 0;
    GetConsoleMode(input, &mode);

    if (hidden)
    {
        SetConsoleMode(input, mode & ~static_cast<DWORD>(ENABLE_ECHO_INPUT));
    }

    std::fwrite(prompt.data(), 1, prompt.size(), stdout);
    std::fflush(stdout);
    std::wstring line(MostCharacters, L'\0');
    DWORD read = 0;
    const bool got = ReadConsoleW(input, line.data(), MostCharacters, &read, nullptr) != FALSE;
    SetConsoleMode(input, mode);
    CloseHandle(input);

    if (hidden)
    {
        std::fputs("\n", stdout);
    }

    if (!got || read == 0)
    {
        return std::nullopt;
    }

    line.resize(read);

    while (!line.empty() && (line.back() == L'\n' || line.back() == L'\r'))
    {
        line.pop_back();
    }

    std::string text;
    const int length =
        WideCharToMultiByte(CP_UTF8, 0, line.data(), static_cast<int>(line.size()), nullptr, 0, nullptr, nullptr);

    if (length > 0)
    {
        text.resize(static_cast<size_t>(length));
        WideCharToMultiByte(CP_UTF8, 0, line.data(), static_cast<int>(line.size()), text.data(), length, nullptr,
                            nullptr);
    }

    SecureZeroMemory(line.data(), line.size() * sizeof(wchar_t));
    return text;
}

std::expected<int, uint32_t> MCConsole::RunInPlace(const std::filesystem::path& program)
{
    std::wstring_view words = GetCommandLineW();
    // The program is in quotes, or ends at a blank.
    const bool isQuoted = words.starts_with(L'"');
    const size_t end = isQuoted ? words.find(L'"', 1) : words.find_first_of(L" \t");
    words.remove_prefix(end == std::wstring_view::npos ? words.size() : end + (isQuoted ? 1 : 0));
    std::wstring line = std::format(L"\"{}\"{}", program.wstring(), words);
    STARTUPINFOW startup{};
    startup.cb = sizeof(startup);
    startup.dwFlags = STARTF_USESTDHANDLES;
    startup.hStdInput = GetStdHandle(STD_INPUT_HANDLE);
    startup.hStdOutput = GetStdHandle(STD_OUTPUT_HANDLE);
    startup.hStdError = GetStdHandle(STD_ERROR_HANDLE);
    PROCESS_INFORMATION process{};

    if (!CreateProcessW(program.c_str(), line.data(), nullptr, nullptr, TRUE, 0, nullptr, nullptr, &startup, &process))
    {
        return std::unexpected(static_cast<uint32_t>(GetLastError()));
    }

    CloseHandle(process.hThread);
    WaitForSingleObject(process.hProcess, INFINITE);
    DWORD result = 0;
    const bool isKnown = GetExitCodeProcess(process.hProcess, &result) != FALSE;
    const DWORD error = GetLastError();
    CloseHandle(process.hProcess);

    if (!isKnown)
    {
        return std::unexpected(static_cast<uint32_t>(error));
    }

    return static_cast<int>(result);
}

#else

#include <cerrno>
#include <cstring>
#include <unistd.h>
#include <vector>

#ifdef __APPLE__
#include <crt_externs.h>
#include <readpassphrase.h>
#else
#include <fstream>
#include <memory>
#include <termios.h>
#endif

namespace
{
    /// <summary>This command line's words as the system keeps them, the program's first, or the system's error.</summary>
    std::expected<std::vector<std::string>, int> CommandLine()
    {
#ifdef __APPLE__
        return std::vector<std::string>(*_NSGetArgv(), *_NSGetArgv() + *_NSGetArgc());
#else
        // Each word ends with a zero.
        errno = 0;
        std::ifstream kept("/proc/self/cmdline", std::ios::binary);
        std::vector<std::string> words;

        for (std::string word; std::getline(kept, word, '\0');)
        {
            words.push_back(std::move(word));
        }

        if (words.empty())
        {
            return std::unexpected(errno != 0 ? errno : EIO);
        }

        return words;
#endif
    }

#ifndef __APPLE__
    struct MCFileCloser
    {
        void operator()(FILE* file) const { std::fclose(file); }
    };

    /// <summary>
    /// glibc has no readpassphrase: the terminal itself asked (never what's piped in), its echo off while a line of up
    /// to <paramref name="line"/>'s size is typed. A signal meanwhile (Ctrl+C) leaves the echo to the shell, which
    /// puts it back. (From Lukas-tek-no-logic's Linux build, pull request 7.)
    /// </summary>
    /// <returns>Whether a line was read, its end cut off.</returns>
    bool ReadHidden(const std::string& prompt, std::string& line)
    {
        const std::unique_ptr<FILE, MCFileCloser> terminal(std::fopen("/dev/tty", "r+e"));

        if (terminal == nullptr)
        {
            return false;
        }

        // Unbuffered, so nothing typed is left in memory here, and reads and writes may follow each other.
        std::setvbuf(terminal.get(), nullptr, _IONBF, 0);
        const int file = fileno(terminal.get());
        termios before{};

        if (tcgetattr(file, &before) != 0)
        {
            return false;
        }

        termios hidden = before;
        hidden.c_lflag &= ~static_cast<tcflag_t>(ECHO);

        if (tcsetattr(file, TCSAFLUSH, &hidden) != 0)
        {
            return false;
        }

        std::fputs(prompt.c_str(), terminal.get());
        const bool got = std::fgets(line.data(), static_cast<int>(line.size()), terminal.get()) != nullptr;
        tcsetattr(file, TCSAFLUSH, &before);
        std::fputs("\n", terminal.get());

        if (got)
        {
            line[std::strcspn(line.c_str(), "\r\n")] = '\0';
        }

        return got;
    }
#endif
}

void MCConsole::AttachParent()
{
}

bool MCConsole::HasOutput()
{
    return true;
}

std::optional<std::string> MCConsole::ReadLine(std::string_view prompt, bool hidden)
{
    if (hidden)
    {
        // The longest password read, and its end.
        constexpr size_t MostBytes = 1024;
        std::string line(MostBytes, '\0');
        const std::string shown(prompt);

#ifdef __APPLE__
        const bool got = readpassphrase(shown.c_str(), line.data(), line.size(), RPP_REQUIRE_TTY) != nullptr;
#else
        const bool got = ReadHidden(shown, line);
#endif

        if (!got)
        {
            return std::nullopt;
        }

        line.resize(std::strlen(line.c_str()));
        return line;
    }

    std::cout << prompt << std::flush;
    std::string line;

    if (!std::getline(std::cin, line))
    {
        return std::nullopt;
    }

    if (!line.empty() && line.back() == '\r')
    {
        line.pop_back();
    }

    return line;
}

std::expected<int, uint32_t> MCConsole::RunInPlace(const std::filesystem::path& program)
{
    auto line = CommandLine();

    if (!line)
    {
        return std::unexpected(static_cast<uint32_t>(line.error()));
    }

    line->resize(std::max<size_t>(line->size(), 1));
    line->front() = program.string();
    std::vector<char*> words;

    for (std::string& word : *line)
    {
        words.push_back(word.data());
    }

    words.push_back(nullptr);
    execv(program.c_str(), words.data());
    // Only a program that couldn't be started comes back.
    return std::unexpected(static_cast<uint32_t>(errno));
}

#endif
