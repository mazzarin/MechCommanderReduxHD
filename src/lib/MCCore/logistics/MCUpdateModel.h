#pragma once

#include "main/MCUpdater.h"

// Port-only (the personal build): UPDATE's logic, what the 1998 UPDATE page (logistics/MCUpdatePage.h) and the remade
// UPDATE (logistics/MCUpdateScreen.h) both show of the updater (main/MCUpdater.h): the status line, the line saying an
// update waits, whether RESTART is offered and RESTART itself, and the version line's words. Port-only (SPEC-menus.md's
// stage 9, step 2): pulled out of the 1998 page; what each says and does is unchanged.

/// <summary>
/// What the version line says for the running version as shown, <paramref name="running"/>: "Redux HD 0.6.3" for
/// "0.6.3 (899)"; nothing without one.
/// </summary>
std::string VersionLineText(std::string_view running);

/// <summary>The release a version as shown names, without its build: "0.6.3" for "0.6.3 (899)".</summary>
std::string_view ReleaseOf(std::string_view shown);

/// <summary>
/// What the remade main menu's UPDATE says of the update as shown, <paramref name="update"/>, with
/// <paramref name="running"/> running: "Update to 0.6.4" for "0.6.4 (912)"; the bare "Update" when it names the release
/// running (that release's content alone, for a program that came ahead of it: one forced alone, or installed over an
/// older copy's files), which the version line beside it names already, or another version's game files
/// (<see cref="FilesOfAnotherVersion"/>), as the game stays the version it is. One the player downloads by hand
/// (<paramref name="brings"/>): "Version 0.6.4 is out".
/// </summary>
std::string UpdateButtonText(std::string_view running, std::string_view update, MCUpdater::MCBrings brings);

/// <summary>
/// Whether <paramref name="status"/>'s update is game files alone of a version whose program isn't the one running
/// (someone's own newer build): said as game files, never as that version going in. A release of game files alone for its
/// current program is that version, its build shown with it.
/// </summary>
bool FilesOfAnotherVersion(const MCUpdater::MCStatus& status);

/// <summary>Opens a page in the player's browser: whether it did.</summary>
using MCPageOpener = std::function<bool(const std::string& address)>;

/// <summary>
/// UPDATE's "Download in browser": the releases' page (MCReleaseHosts::DownloadPage), opened in the player's browser.
/// </summary>
/// <returns>Whether it opened (else the page says the address).</returns>
bool OpenDownloadPage();

/// <summary>What opens it (the tests' stand-in); none: the system's browser.</summary>
void SetPageOpener(MCPageOpener opener);

/// <summary>
/// Whether RESTART is offered for the update ready: only where what the game starts outlives it, not for a setup waiting
/// for the player's own start, and in a lobby's room only when every game there can rejoin (the old page's and the remade
/// UPDATE's, logistics/MCUpdateScreen.h).
/// </summary>
bool UpdateRestartOffered();

/// <summary>
/// RESTART: the game quits so the update installs, its next start skipping the intro (the note); in a lobby's room, it
/// comes back to the room.
/// </summary>
void RestartForUpdate();

/// <summary>The page's status line now (what the update is doing).</summary>
std::string UpdatePageStatus();

/// <summary>
/// Port-only (Redux HD): what the line saying an update waits says now (the main menu's under QUIT, and a lobby's
/// session screen's); empty when none waits.
/// </summary>
std::string UpdateLineText();

/// <summary>
/// Port-only (SPEC-menus.md's main menu and room): what the remade menus' line says of the new HD art a program installed
/// alone came for (MCUpdater::DueArt), at the main menu's foot and in a lobby's room: what's in of the whole while it
/// downloads ("HD art: 120 of 340 MB", MCUpdateWork::CountText), then "New HD art is in" until the game starts again with
/// it; empty when none is due, before its download and once it failed (UPDATE's page says why).
/// </summary>
std::string DueArtLineText();
