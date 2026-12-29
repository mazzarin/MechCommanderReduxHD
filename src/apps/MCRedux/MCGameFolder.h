#pragma once

#include "lib/MCOptionalRef.h"
#include "update/MCInstalled.h"
#include "update/MCProgramSwap.h"
#include "update/MCUpdateLock.h"

#include <expected>
#include <filesystem>
#include <functional>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

/// <summary>
/// Finding the player's MechCommander Gold when MCRedux isn't started from it: the folder chosen last time (kept in
/// the user folder), the places a copy is usually kept, and otherwise the player's choice from a folder dialog. On
/// macOS the usual places are beside the app, the folders in /Applications and ~/Applications, the Windows drives of
/// Wine wrappers there (Wineskin, Porting Kit) and CrossOver's bottles; on Windows the folders the original's installer
/// recorded (its own registry key, and DirectPlay's entry for lobbies, which MechCommander Online writes too); on Linux
/// beside the game's program, the download's folder, $WINEPREFIX and the home folder's places (MCHomeSearch.h).
/// (Linux's places and its way to choose again are from Lukas-tek-no-logic's Linux build, pull request 7.)
/// </summary>
class MCUpdateDisk;

namespace MCGameFolder
{
    /// <summary>
    /// Whether <paramref name="folder"/> holds the game's data: its SYSTEM.CFG, or an update under way, which may have
    /// set SYSTEM.CFG aside until a start finishes it (update/MCContentSwap.h).
    /// </summary>
    bool HasGameData(const std::filesystem::path& folder);

    /// <summary>Whether <paramref name="folder"/> has its SYSTEM.CFG itself, whatever update is under way.</summary>
    bool HasGameConfig(const std::filesystem::path& folder);

    /// <summary>
    /// Whether <paramref name="folder"/> is a MechCommander Gold install: SYSTEM.CFG beside MCX.EXE. Stricter than
    /// <see cref="HasGameData"/>, for folders the player didn't name (other games have a SYSTEM.CFG too).
    /// </summary>
    bool IsInstall(const std::filesystem::path& folder);

    /// <summary>
    /// The folder the player keeps the game's program in: the program's own (SDL's base path), or on Linux the
    /// AppImage's when it runs from one, whose files are in a folder made for the run. Empty when it can't be told.
    /// </summary>
    std::filesystem::path ProgramFolder();

    /// <summary>
    /// How deep a Wine prefix's C: drive is searched: Program Files\MicroProse\MCX, where the original's installer puts
    /// it, is 3.
    /// </summary>
    constexpr int WineDriveDepth = 4;

    /// <summary>The most folders one search reads, so a vast folder (a whole disk) can't stall the start.</summary>
    constexpr int MaxFoldersSearched = 5000;

    /// <summary>The folders a search may still read, shared by all its parts.</summary>
    class MCSearchAllowance
    {
    public:
        explicit MCSearchAllowance(int folders = MaxFoldersSearched) : _Left(folders) {}

        /// <summary>Whether one more folder may be read, which then counts.</summary>
        bool Take()
        {
            if (_Left <= 0)
            {
                _RanOut = true;
                return false;
            }

            --_Left;
            return true;
        }

        /// <summary>
        /// Whether one more may still be read, asked before a folder is so much as looked for: with none left, it's left
        /// unread.
        /// </summary>
        bool HasMore()
        {
            _RanOut = _RanOut || _Left <= 0;
            return _Left > 0;
        }

        /// <summary>Whether a folder was left unread, so there may be installs the search didn't find.</summary>
        bool RanOut() const { return _RanOut; }

    private:
        int _Left;
        bool _RanOut = false;
    };

    /// <summary>
    /// The installs in <paramref name="root"/> and the folders under it, at most <paramref name="depth"/> levels down,
    /// sorted. An install's own subfolders (mods) aren't searched. An app bundle is searched only as a Wine wrapper
    /// (its Windows drive), and Windows' own folders, user profiles and symbolic links (a Wine profile links the Mac
    /// user's Desktop and Documents) never: reading those would ask the player for access.
    /// </summary>
    std::vector<std::filesystem::path> FindInstalls(const std::filesystem::path& root, int depth);

    /// <summary>
    /// The same for Linux's search, within what <paramref name="allowance"/> leaves, and never in the updater's own
    /// folders, <paramref name="root"/> among them: what a download has staged there looks like an install, but is part
    /// of one.
    /// </summary>
    std::vector<std::filesystem::path> FindInstalls(const std::filesystem::path& root, int depth,
                                                    MCSearchAllowance& allowance);

    /// <summary>
    /// Adds the installs of <paramref name="more"/> that <paramref name="found"/> lacks, in order; one reached by another
    /// path (a link) is the same.
    /// </summary>
    void AddNew(std::vector<std::filesystem::path>& found, const std::vector<std::filesystem::path>& more);

    /// <summary>What a search of the usual places found.</summary>
    struct MCFound
    {
        std::vector<std::filesystem::path> Installs;
        /// <summary>
        /// Linux: the search ended before every place was read (<see cref="MaxFoldersSearched"/> for them all), so the one
        /// copy found may not be the only one.
        /// </summary>
        bool CutShort = false;

        /// <summary>The one copy there is; empty with none, several, or a search cut short.</summary>
        std::filesystem::path Only() const;
    };

    /// <summary>The installs in the usual places (see the namespace), nearest first, each once.</summary>
    MCFound FindInUsualPlaces();

    /// <summary>
    /// macOS: the app this program runs from, the game's for the map editor inside it (MCEditorApp.h); empty when it isn't
    /// in one or runs from a translocated copy (a downloaded app not yet moved runs from a private read-only folder, so
    /// nothing is beside it), and on the other systems.
    /// </summary>
    std::filesystem::path AppBundle();

    /// <summary>
    /// The folder an installer prepares for the game's content, which the game downloads at its first start: on
    /// Windows the program's own folder (the install folder is the game folder), on macOS the
    /// <c>MechCommander Gold</c> folder beside the app; empty when there's none (an app run from a translocated copy). On
    /// Linux, which has no installer, the <c>MechCommander Gold</c> folder in the player's own (<see
    /// cref="PlayerFolder"/>), which the question's download fills: the program's may be one no one can write to.
    /// </summary>
    std::filesystem::path InstallFolder();

    /// <summary>
    /// Port-only (Redux HD): whether the question offers the game's download into <paramref name="install"/>
    /// (<see cref="InstallFolder"/>): the setup's install (<paramref name="setupOwns"/>: its uninstall entry names it, as
    /// read)
    /// with no game, no answers and no content installed, as 0.9.0's setup left an earlier install whose folder had been
    /// deleted, its questions skipped. Never a copy of the player's own, whose folder is theirs.
    /// </summary>
    bool OffersDownload(MCUpdateDisk& disk, const std::filesystem::path& install,
                        const MCProgramSwap::MCSetupOwns& setupOwns);

    /// <summary>
    /// Linux: whether <paramref name="folder"/> is the game's own download, one begun there
    /// (MCContentUpdater::InstallBegun) or with content recorded installed (a record that can't be read counts), so the
    /// updater may fill it. A copy of the player's own isn't, whatever else the updater keeps in it.
    /// </summary>
    bool HoldsDownload(MCUpdateDisk& disk, const std::filesystem::path& folder);

    /// <summary>
    /// Linux, looked at as the question's download is chosen: whether it can go into <paramref name="install"/>. A new
    /// one needs a folder of its own, absent or empty and no link; one begun or installed there before goes on in it.
    /// </summary>
    /// <returns>Nothing, or what's in the way, for the player.</returns>
    std::expected<void, std::string> DownloadReady(MCUpdateDisk& disk, const std::filesystem::path& install);

    /// <summary>
    /// Linux: the question's download chosen, or --get-content's: <paramref name="folder"/> made ready for a new download,
    /// which its start then gets as a first start does, where it's fit for one (<see cref="DownloadReady"/>). A folder
    /// with a game, or with a download begun or installed there before, stays as it is.
    /// </summary>
    /// <returns>
    /// Whether there may be anything to get or put in place: not in a copy of the player's own, no update under way in
    /// it. Or what's in the way, for the player.
    /// </returns>
    std::expected<bool, std::string> BeginDownload(MCUpdateDisk& disk, const std::filesystem::path& folder);

    /// <summary>The folders a start plays (<see cref="Played"/>).</summary>
    struct MCPlayed
    {
        /// <summary>The game folder: the game's data, HD and updates, and the game's lock.</summary>
        std::filesystem::path Game;
        /// <summary>
        /// A launcher's own copy of the game whose maps and mods play too (MCFileSystem::SetLauncherRoot), never
        /// written; empty when there's none.
        /// </summary>
        std::filesystem::path Launcher;
        /// <summary>
        /// Whether the game folder takes updates (its lock, a staged update, the UPDATE page): not when it's a
        /// launcher's copy played as it is, its install having no game yet.
        /// </summary>
        bool Updates = true;
    };

    /// <summary>
    /// The folders a start plays (SPEC-install-and-updates.md's A launcher's game folder): <paramref name="found"/>, the
    /// game folder the start found, unless a launcher started a match with it (<paramref name="named"/>: --data named
    /// it, and <paramref name="commandLine"/> hosts or joins from the start) while the program is another folder's,
    /// <paramref name="install"/> (InstallFolder). The install that holds the game is then played, the launcher's folder
    /// adding its maps and mods; an install with no game yet (its first start never finished, or its setup never asked
    /// its questions) leaves the launcher's copy to play as it is, without updates.
    /// </summary>
    MCPlayed Played(MCUpdateDisk& disk, const std::filesystem::path& found, bool named, std::string_view commandLine,
                    const std::filesystem::path& install);

    /// <summary>
    /// Whether the program running is <paramref name="gameFolder"/>'s own, in it (<paramref name="install"/>: Windows'
    /// InstallFolder), so the program an update puts in that folder is the one the next start runs. A program run from
    /// elsewhere (--data, the copy chosen) stays the old one whatever goes in there. Folders that can't be compared count as
    /// the same: every copy the setup or the player installed is.
    /// </summary>
    bool HoldsRunning(const std::filesystem::path& gameFolder, const std::filesystem::path& install);

    /// <summary>The Redux HD install whose HD a game plays with (<see cref="HdInstall"/>), held for the game's run.</summary>
    struct MCHdInstall
    {
        std::filesystem::path Folder;
        /// <summary>
        /// The install's game lock, held shared: its own copies swap in or remove none of its files while this game
        /// plays them, as with any other copy running. None when it can't be opened (a folder this account can't
        /// write), as its own copies then play it.
        /// </summary>
        std::unique_ptr<MCUpdateLock> Lock;
    };

    /// <summary>
    /// The Redux HD install whose HD (its pack and the HD answer) a game folder without HD of its own plays with: a
    /// copy of the game --data named outside a launcher's match (which plays the install itself, <see cref="Played"/>)
    /// played by the program of <paramref name="install"/> (InstallFolder), when that's another folder holding HD. None when <paramref name="gameFolder"/> has HD itself
    /// (<paramref name="gameRecord"/>, MCInstalled::Has), or the install doesn't, or while the install's files can't be
    /// played (a copy of it swapping an update in, or a swap stopped midway: its next start finishes it). The game's
    /// data stays the game folder's: a room checks it.
    /// </summary>
    std::optional<MCHdInstall> HdInstall(MCUpdateDisk& disk, const std::filesystem::path& gameFolder,
                                         const MCInstalled::MCRecord& gameRecord, const std::filesystem::path& install);

    /// <summary>The player's own folder of settings and saves, which SDL keeps for the game (made if missing).</summary>
    /// <returns>The folder, or why there's none.</returns>
    std::expected<std::filesystem::path, std::string> PlayerFolder();

    /// <summary>The folder chosen last time, or empty when none is remembered in <paramref name="userFolder"/>.</summary>
    std::filesystem::path Remembered(const std::filesystem::path& userFolder);

    /// <summary>Remembers <paramref name="folder"/> in <paramref name="userFolder"/> for the next start.</summary>
    /// <returns>Empty, or what went wrong.</returns>
    std::string Remember(const std::filesystem::path& userFolder, const std::filesystem::path& folder);

    /// <summary>
    /// Remembers <paramref name="folder"/>, which a start came to by itself, not the player's choice: only while nothing is
    /// remembered, so a choice stays, its disk away or not.
    /// </summary>
    /// <returns>Empty, or what went wrong.</returns>
    std::string RememberFound(const std::filesystem::path& userFolder, const std::filesystem::path& folder);

    /// <summary>
    /// A short name for <paramref name="install"/> to tell copies apart: its Wine wrapper's app name ("MechCommander
    /// Gold.app"), else its CrossOver bottle's ("MCG bottle"), else its folder's.
    /// </summary>
    std::string Label(const std::filesystem::path& install);

    /// <summary>
    /// Windows: where Windows kept what the original wrote into <paramref name="folder"/> (its VirtualStore copy: the
    /// original, an old program, was redirected there when it wrote into Program Files), or empty when there's none.
    /// </summary>
    std::filesystem::path VirtualStore(const std::filesystem::path& folder);

    /// <summary>
    /// Once, copies into <paramref name="userFolder"/> the files of <paramref name="store"/> it lacks: what the
    /// original wrote (its settings, saves and missions), so the game sees the folder as the original did. A file in
    /// the user folder marks it done, so a save deleted in Redux stays deleted.
    /// </summary>
    /// <returns>Empty, or what couldn't be copied.</returns>
    std::string CarryOver(const std::filesystem::path& store, const std::filesystem::path& userFolder);

    /// <summary>
    /// Whether the player asks to choose the game again: holding Option on macOS as the app opens, or on Linux, where no
    /// key held can be told without a window, MCREDUX_CHOOSE_FOLDER set in the environment.
    /// </summary>
    bool ChoiceRequested();

    /// <summary>
    /// How the question is asked on a system that may have no message box or folder dialog for it (Linux: some desktops
    /// show neither without another package), and what it says besides. In a window of the game's own it also looks closer
    /// at what's picked: a listed copy must still be there, a search cut short takes no copy for the only one, and what's
    /// in the updater's own folders is no copy.
    /// </summary>
    struct MCAskOptions
    {
        /// <summary>Said above the question the first time it's asked.</summary>
        std::string Notice;
        /// <summary>
        /// Port-only (Redux HD): asks in the game's own painted window (MCFirstStartPainting.h) before any message box:
        /// the heading, the text and the buttons, giving the one pressed, none when it's closed, or why it can't be shown.
        /// Then the message box asks, and says nothing before that.
        /// </summary>
        std::function<std::expected<std::optional<size_t>, std::string>(std::string_view heading, std::string_view text,
                                                                        std::span<const std::string_view> buttons)>
            Painted;
        /// <summary>
        /// Asks in a window of the game's own when no message box can be shown: the text and the buttons, giving the one
        /// pressed, none when it's closed, or why it can't be shown either. Without it that ends the question, as a
        /// folder dialog that can't be shown does.
        /// </summary>
        std::function<std::expected<std::optional<size_t>, std::string>(std::string_view text,
                                                                        std::span<const std::string_view> buttons)>
            OwnWindow;
        /// <summary>
        /// Whether the download can begin, looked at as it's chosen: what's in the way is said, and the question asked
        /// again.
        /// </summary>
        std::function<std::expected<void, std::string>()> Ready;
        /// <summary>Whether a folder picked holds a download that isn't finished, which then goes on there.</summary>
        std::function<bool(const std::filesystem::path& folder)> Unfinished;
        /// <summary>The tests': as on a system with no message box and no folder dialog.</summary>
        bool NoSystemWindows = false;
        /// <summary>The tests', without those: the folder picked all the same (empty: there's no dialog).</summary>
        std::filesystem::path Picked;
    };

    /// <summary>
    /// Asks the player which copy to play: one of <paramref name="found"/>, or another folder from a folder dialog
    /// (searched like <see cref="FindInstalls"/> when it isn't an install itself), or, given <paramref name="download"/>
    /// (the install folder, where its download is offered), the game downloaded into it. Needs SDL's video subsystem.
    /// </summary>
    /// <returns>
    /// The chosen folder (<paramref name="download"/> when the download is chosen), empty when the player quits, or why
    /// they couldn't be asked.
    /// </returns>
    std::expected<std::filesystem::path, std::string> Ask(
        std::span<const std::filesystem::path> found,
        MCOptionalRef<const std::filesystem::path> download = std::nullopt, const MCAskOptions& options = {});
}
