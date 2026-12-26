#pragma once

#include <cstdint>
#include <expected>
#include <filesystem>
#include <memory>
#include <span>
#include <string>

// Port-only (Redux HD): a copy of the game started from this program and watched until it quits, as MechCommander
// Online's launcher starts and watches its own (the MCO probe's matches, MCMcoProbe.h; a map's trial, the map editor's
// MapCommandPlay.cpp): the game's program with the arguments given, its output to a log file of its own, nothing else of
// this program's (its sockets, its terminal) handed to it. It goes with its owner: stopped when that lets it go, as the
// launcher's job object ends its game. Only the standard library and the system: the map editor builds it.

/// <summary>A copy of the game this program started.</summary>
class MCGameCopy
{
public:
    /// <summary>
    /// Starts the game's <paramref name="program"/> with <paramref name="arguments"/> (after the program's name, in
    /// UTF-8), its standard output and errors written to <paramref name="log"/>.
    /// </summary>
    static std::expected<std::unique_ptr<MCGameCopy>, std::string> Start(const std::filesystem::path& program,
                                                                         std::span<const std::string> arguments,
                                                                         const std::filesystem::path& log);

    /// <summary>Stops it (<see cref="Stop"/>) if it still runs.</summary>
    ~MCGameCopy();
    MCGameCopy(const MCGameCopy&) = delete;
    MCGameCopy& operator=(const MCGameCopy&) = delete;

    /// <summary>Whether it's still running.</summary>
    bool Running();

    /// <summary>Waits until it has quit.</summary>
    void Wait();

    /// <summary>
    /// Asks it to quit (the Mac's and Linux's SIGTERM, which the game takes as its window closed) and, if it hasn't
    /// within a few seconds, ends it; on Windows ends it, as the launcher's job object does.
    /// </summary>
    void Stop();

private:
    MCGameCopy() = default;

    /// <summary>The process (its handle on Windows, elsewhere its id); 0 once it has quit and been waited for.</summary>
    intptr_t _Process = 0;
};
