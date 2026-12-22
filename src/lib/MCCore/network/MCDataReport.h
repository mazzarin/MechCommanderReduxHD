#pragma once

#include "network/MCGameDataHash.h"

#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <vector>

// Port-only (Redux HD): what lets a host name the file that keeps a player out ("game data differs"): a file report's
// hash says only that something does. The report to a host that compares at MCDataHashVersion::V3 carries, after its
// name's NUL (which an earlier host's reading ends at), what the player's hash was worked out from: the content release,
// each part's hash, and the files that aren't the release's own. The host holds them against its own files, says so in
// the room and, in a report (MCTelemetry::DataRefused), to the project.

/// <summary>What a player's file report says of its data after the name.</summary>
struct MCDataAnswer
{
    /// <summary>The content release its game has installed (0: none it can say).</summary>
    uint32_t Release = 0;
    /// <summary>Whether its match reads the release's own copy.</summary>
    bool Copy = false;
    /// <summary>Whether its player sends reports, so the host's may say what this answer does.</summary>
    bool MayReport = false;
    uint64_t Shared = 0;
    uint64_t Mission = 0;
    /// <summary>How many of its files aren't the release's own.</summary>
    uint32_t Others = 0;
    /// <summary>Those that fit the message (<see cref="MCDataAnswerMostFiles"/>), the mission's own first.</summary>
    std::vector<MCDataFileSaid> Files;

    /// <summary>Whether every one of them is in <see cref="Files"/>.</summary>
    [[nodiscard]] bool SaysAll() const { return Files.size() == Others; }

    bool operator==(const MCDataAnswer&) const = default;
};

/// <summary>The most files an answer carries.</summary>
inline constexpr size_t MCDataAnswerMostFiles = 16;

/// <summary>A file two games' data differ in.</summary>
struct MCDataDifference
{
    std::string Path;
    /// <summary>The host's (none: its game counts no such file).</summary>
    std::optional<MCDataFileSaid> Ours;
    /// <summary>The player's (none: it isn't among those that aren't the release's).</summary>
    std::optional<MCDataFileSaid> Theirs;
};

/// <summary>
/// Whether <paramref name="path"/> is one a report may name: a file of the game's data (<c>data\</c>) spelled with
/// letters, digits, spaces and <c>_.-()</c>, no longer than an answer carries.
/// </summary>
bool MCDataPathSayable(std::string_view path);

/// <summary>What this game answers of <paramref name="data"/>; <paramref name="mayReport"/>: see MCDataAnswer::MayReport.</summary>
MCDataAnswer MCDataAnswerOf(const MCDataSaid& data, bool mayReport);

/// <summary><paramref name="answer"/> as it follows a file report's name and its NUL.</summary>
std::vector<uint8_t> MCDataAnswerBytes(const MCDataAnswer& answer);

/// <summary>
/// The answer in <paramref name="bytes"/>, what follows a file report's name and its NUL; none for an earlier build's (it
/// sends nothing there) or bytes that aren't one. A file whose path no report may name is left out, and still counts.
/// </summary>
std::optional<MCDataAnswer> MCReadDataAnswer(std::span<const uint8_t> bytes);

/// <summary>The files <paramref name="ours"/> (this host's) and <paramref name="theirs"/> differ in, as far as both say.</summary>
std::vector<MCDataDifference> MCDataDifferences(const MCDataSaid& ours, const MCDataAnswer& theirs);

/// <summary>As above, of a player whose game says nothing: this host's files that aren't the release's own.</summary>
std::vector<MCDataDifference> MCDataOthers(const MCDataSaid& ours);
