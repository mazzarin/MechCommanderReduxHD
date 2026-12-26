#pragma once

#include "lib/MCSha256.h"

#include <chrono>
#include <cstdint>
#include <expected>
#include <filesystem>
#include <functional>
#include <optional>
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
    /// <summary>RESTART didn't start the game (<see cref="StartAgain"/>): a new version in, or none.</summary>
    constexpr std::string_view NotStartedFormat = "Version {} is in. Start the game again to play it.";
    constexpr std::string_view NotStartedText = "Start the game again to play.";
    /// <summary>
    /// What isn't the new version's fault, so RETRY may do: another program changed its file, or the system couldn't
    /// run it just then (and why).
    /// </summary>
    constexpr std::string_view ChangedText = "the new version's file changed on the disk";
    constexpr std::string_view UntriedFormat = "the new version couldn't be tried ({})";

    /// <summary>A file as the system knows it: while none of this changes it's the same file, untouched.</summary>
    struct MCMark
    {
        uint64_t Device = 0;
        uint64_t Number = 0;
        uint64_t Size = 0;
        /// <summary>When its bytes last changed, and when anything of it (its mode too) did: nanoseconds.</summary>
        int64_t Written = 0;
        int64_t Changed = 0;
        uint32_t Mode = 0;
        /// <summary>Whether this copy may run it.</summary>
        bool Runs = false;

        bool operator==(const MCMark&) const = default;
    };

    /// <summary>The file at <paramref name="path"/> itself: none for a link, a folder, or nothing there.</summary>
    std::optional<MCMark> Look(const std::filesystem::path& path);

    /// <summary><see cref="Look"/>, or the tests' on their disk in memory.</summary>
    using MCLooks = std::function<std::optional<MCMark>(const std::filesystem::path& path)>;

    /// <summary>The AppImage this copy started from, as it was then.</summary>
    struct MCFile
    {
        std::filesystem::path Path;
        MCMark Mark;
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
    std::expected<MCFile, std::string> Of(const std::filesystem::path& program);

    /// <summary>
    /// The AppImage an update replaces: the one <paramref name="program"/> started from (<see cref="Of"/>). None, and why,
    /// when there's none, or its folder can't be written to.
    /// </summary>
    std::expected<MCFile, std::string> Running(const std::filesystem::path& program);

    /// <summary>
    /// The copy an AppImage's starter unpacked to start this program, where it mounts none (MCFile::Unpacked). The
    /// starter would clear it away as the game ends, and doesn't (type2-runtime's issue 166), so the game does: each
    /// version left a hundred megabytes in the temporary folder, which is memory on many systems. Every program in it
    /// holds it for as long as it runs (the map editor and the games it starts share one), and the last clears it, where
    /// it's sure to be that starter's doing: in any doubt it stays.
    /// </summary>
    class MCUnpackedCopy
    {
    public:
        /// <summary>
        /// Holds the copy <paramref name="program"/> lies in, so no other program deletes it: none in a mounted AppImage or
        /// a folder unpacked by hand (--appimage-extract). It's this one's to delete only where its own starter unpacked
        /// it, in the temporary folder, and isn't told to keep it (NO_CLEANUP).
        /// </summary>
        explicit MCUnpackedCopy(const std::filesystem::path& program);
        ~MCUnpackedCopy() { Clear(); }

        MCUnpackedCopy(const MCUnpackedCopy&) = delete;
        MCUnpackedCopy& operator=(const MCUnpackedCopy&) = delete;

        /// <summary>
        /// Lets go of it, and deletes it when it's this one's, nobody else holds it and no other has taken its place: as
        /// the program ends, or right before it becomes another (<see cref="StartAgain"/>, whose AppImage unpacks anew).
        /// This program runs on from what it has open.
        /// </summary>
        void Clear();

    private:
        /// <summary>The folder, where it's this program's to delete; empty.</summary>
        std::filesystem::path _Folder;
        /// <summary>The folder, open and locked with whoever else runs from it; none.</summary>
        int _Held = -1;
    };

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
        /// <summary>The new one, and it may be run: another copy of the game put it in.</summary>
        New,
        /// <summary>Another file, a link or nothing: it's left alone, so no older build ever goes over a newer.</summary>
        Other,
    };

    MCThere There(MCUpdateDisk& disk, const MCFile& file, const MCNew& wanted, const MCLooks& look = Look);

    /// <summary>Where <paramref name="build"/> is downloaded: beside the AppImage, hidden, on its disk.</summary>
    std::filesystem::path PartPath(const MCFile& file, uint64_t build);

    /// <summary>
    /// The lock file's name, beside the AppImage: held from the download to the rename, it keeps a second copy started
    /// from the same file waiting. Not the download itself, which nothing may hold open when it's started.
    /// </summary>
    std::string LockName(const MCFile& file);

    /// <summary>
    /// Deletes other builds' downloads beside the AppImage, <paramref name="build"/>'s kept to go on from (under the
    /// lock): only files and links, never a folder. A link at <paramref name="build"/>'s place goes too: the download
    /// would be written through it.
    /// </summary>
    /// <returns>Nothing, or that something else is at its place.</returns>
    std::expected<void, std::string> ClearParts(const MCFile& file, uint64_t build);

    /// <summary>Deletes <paramref name="build"/>'s download.</summary>
    void DropPart(const MCFile& file, uint64_t build);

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

    /// <summary>Why a try didn't show that the new file starts.</summary>
    struct MCFailedTry
    {
        enum class MCKind : uint8_t
        {
            /// <summary>It can't run here: not a program of this system, or it failed, hung or is another.</summary>
            Refused,
            /// <summary>This moment's fault, not the file's: <see cref="Why"/>, as UPDATE says it.</summary>
            Failed,
            /// <summary>The try was stopped.</summary>
            Stopped,
        };

        MCKind Kind = MCKind::Refused;
        std::string Why;
    };

    /// <summary>
    /// Checks <paramref name="wanted"/>'s download as it is on the disk, whatever was hashed as it arrived, then runs
    /// it once with <see cref="StartsSwitch"/>, given the AppImage's own permissions and what <see cref="StartAgain"/>
    /// gives it, and waits for it. It has ended, and all it started, whatever this returns.
    /// </summary>
    /// <returns>The file that said its build and ended well, as <see cref="PutInPlace"/> is to find it.</returns>
    std::expected<MCMark, MCFailedTry> Try(MCUpdateDisk& disk, const MCFile& file, const MCNew& wanted,
                                           const MCWaits& waits, const std::stop_token& stop);

    /// <summary>
    /// Puts <paramref name="wanted"/>'s download over the AppImage: checked once more, flushed, renamed in one step, and
    /// its folder flushed. Right before the rename the download is still the file <paramref name="tried"/>, and the
    /// AppImage the one started from. The new one there already is as good, once it's flushed.
    /// </summary>
    /// <returns>Nothing once it's in, or why it isn't: what was at the AppImage's place is then as it was.</returns>
    std::expected<void, std::string> PutInPlace(MCUpdateDisk& disk, const MCFile& file, const MCNew& wanted,
                                                const std::optional<MCMark>& tried, const MCLooks& look = Look);

    /// <summary>
    /// The game starts again as <paramref name="program"/>, with this start's <paramref name="arguments"/> (the first
    /// is the program's) and <paramref name="added"/>: this process becomes it, so Steam sees the same game running, no
    /// second one ever does, and every file open now closes, locks with them. It has the variables Steam started this one
    /// with (<see cref="MCSteamVariables::TakenOut"/>), which stay out of this one's. The last thing a game does.
    /// </summary>
    /// <returns>Only when it couldn't: why.</returns>
    std::string StartAgain(const std::filesystem::path& program, bool unpacked, std::span<const std::string> arguments,
                           std::span<const std::string> added, const MCWaits& waits = {});
}
