#pragma once

#include "lib/MCSha256.h"

#include <chrono>
#include <cstdint>
#include <expected>
#include <filesystem>
#include <span>
#include <stop_token>
#include <string>
#include <string_view>

class MCUpdateDisk;

/// <summary>
/// Port-only (Linux): the game's one file there, its AppImage, and a newer one put in its place while the game runs
/// (SPEC-install-and-updates.md's updates; the updater's side is MCAppImageBackend.h). The new file is downloaded beside
/// the AppImage under a hidden name, checked, and tried: run once with <see cref="StartsSwitch"/>, it opens on this Linux
/// and says its build. Only then does one rename put it over the old, so the AppImage's name holds a whole program that
/// starts at every moment, and keeps its place: shortcuts and Steam go on working. The game being played goes on reading
/// the old file, which it holds open.
///
/// POSIX alone, so the Mac's tests try all of it but what only Linux has (a mounted AppImage, a program held open for
/// writing), with a script in place of the AppImage. Built without the precompiled header.
/// </summary>
namespace MCAppImage
{
    /// <summary>
    /// The switch a new file is tried with: the game prints <see cref="StartsText"/> and ends, with no window and no
    /// folder read.
    /// </summary>
    constexpr std::string_view StartsSwitch = "--starts";

    /// <summary>What a game of build <paramref name="build"/> prints for <see cref="StartsSwitch"/>: its build, a line.</summary>
    std::string StartsText(uint64_t build);

    /// <summary>The file was moved, renamed or replaced while the game ran.</summary>
    constexpr std::string_view MovedText = "Redux HD's file has moved. Start the game again to update it.";
    /// <summary>The new version doesn't start here: it, and the version that goes on.</summary>
    constexpr std::string_view RefusedFormat = "Version {} doesn't run on this Linux. You can still play {}.";
    /// <summary>RESTART didn't start the version that's in (<see cref="StartAgain"/>).</summary>
    constexpr std::string_view NotStartedFormat = "Version {} is in. Start the game again to play it.";

    /// <summary>The AppImage this copy started from, as it was then.</summary>
    struct MCFile
    {
        std::filesystem::path Path;
        uint64_t Size = 0;
        int64_t Written = 0;
        /// <summary>
        /// It was unpacked to start, not mounted (a system with no FUSE, --appimage-extract-and-run): so is the new one.
        /// </summary>
        bool Unpacked = false;
    };

    /// <summary>
    /// The AppImage that <paramref name="program"/> (the program running, or its folder) started from, whether or not an
    /// update can replace it, asked as the game starts: the file may be moved later. None, and why, when the program
    /// doesn't lie in an AppImage (APPIMAGE then names another program's: a launcher that is one hands its own down).
    /// </summary>
    std::expected<MCFile, std::string> Of(MCUpdateDisk& disk, const std::filesystem::path& program);

    /// <summary>
    /// The AppImage an update replaces: the one <paramref name="program"/> started from (<see cref="Of"/>). None, and why,
    /// when there's none, or its folder can't be written to.
    /// </summary>
    std::expected<MCFile, std::string> Running(MCUpdateDisk& disk, const std::filesystem::path& program);

    /// <summary>The program that's to go in, as release.json names it.</summary>
    struct MCNew
    {
        uint64_t Build = 0;
        uint64_t Size = 0;
        MCSha256::MCDigest Sha256{};
    };

    /// <summary>What's at the AppImage's place now.</summary>
    enum class MCThere : uint8_t
    {
        /// <summary>The file this copy started from.</summary>
        Started,
        /// <summary>The new one: another copy of the game put it in.</summary>
        New,
        /// <summary>Another file, a link or nothing: it's left alone, so no older build ever goes over a newer.</summary>
        Other,
    };

    MCThere There(MCUpdateDisk& disk, const MCFile& file, const MCNew& wanted);

    /// <summary>Where <paramref name="build"/> is downloaded: beside the AppImage, hidden, on its disk.</summary>
    std::filesystem::path PartPath(const MCFile& file, uint64_t build);

    /// <summary>
    /// The lock file's name, beside the AppImage: held from the download to the rename, it keeps a second copy started
    /// from the same file waiting. Not the download itself, which nothing may hold open when it's started.
    /// </summary>
    std::string LockName(const MCFile& file);

    /// <summary>Deletes other builds' downloads beside the AppImage, <paramref name="build"/>'s kept (under the lock).</summary>
    void ClearParts(MCUpdateDisk& disk, const MCFile& file, uint64_t build);

    /// <summary>How long a new file is waited for.</summary>
    struct MCWaits
    {
        /// <summary>To say its build and end.</summary>
        std::chrono::milliseconds Answer = std::chrono::seconds(30);
        /// <summary>To end once told to, before it's ended.</summary>
        std::chrono::milliseconds End = std::chrono::seconds(2);
        /// <summary>To be started at all: a program held open for writing isn't, for a moment ("text file busy").</summary>
        std::chrono::milliseconds Busy = std::chrono::seconds(2);
    };

    /// <summary>How a try ended.</summary>
    enum class MCTried : uint8_t
    {
        /// <summary>It said it's the build asked for, and ended well.</summary>
        Starts,
        /// <summary>It didn't start, failed, hung or is another build (the log says which).</summary>
        Refused,
        /// <summary>The try was stopped.</summary>
        Stopped,
    };

    /// <summary>
    /// Runs <paramref name="program"/> once with <see cref="StartsSwitch"/>, given the AppImage's own permissions, and
    /// waits for it: it has ended, and what it started was told to, whatever this returns.
    /// </summary>
    MCTried Try(const std::filesystem::path& program, const MCFile& file, uint64_t build, const MCWaits& waits,
                const std::stop_token& stop);

    /// <summary>
    /// Puts <paramref name="wanted"/>'s download over the AppImage: checked once more, flushed, renamed in one step, and
    /// its folder flushed. The new one there already is as good.
    /// </summary>
    /// <returns>Nothing once it's in, or why it isn't: the old file is then whole and in its place.</returns>
    std::expected<void, std::string> PutInPlace(MCUpdateDisk& disk, const MCFile& file, const MCNew& wanted);

    /// <summary>
    /// The game starts again as <paramref name="program"/>, with this start's <paramref name="arguments"/> (the first
    /// is the program's) and <paramref name="added"/>: this process becomes it, so Steam sees the same game running, no
    /// second one ever does, and every file open now closes, locks with them. The last thing a game does.
    /// </summary>
    /// <returns>Only when it couldn't: why.</returns>
    std::string StartAgain(const std::filesystem::path& program, bool unpacked, std::span<const std::string> arguments,
                           std::span<const std::string> added, const MCWaits& waits = {});
}
