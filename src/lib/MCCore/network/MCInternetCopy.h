#pragma once

// Port (Redux HD): this copy's ID for the internet games' service (SPEC-in-game-lobby.md's "Identity"), which every
// game's socket says (MCServiceIdentity) and the service's bans name. Made the first time it's asked for and kept in
// the user folder's internet.cfg; apart from the reports' ID (reports.cfg), which goes when REPORTS does.

#include <string>

/// <summary>This copy's ID, made and kept if it has none (a run that can't keep it has one for itself).</summary>
std::string MCInternetCopyId();

/// <summary>
/// Port-only (Redux HD; the workspace's SPEC-coop.md, "Seats and the save"): this copy's co-op seat secret, the seed of
/// its seat keys in every campaign (MCCoopSeatKey), made and kept like the ID but apart, in the user folder's coop.cfg:
/// it is never sent anywhere, where the ID goes to the games service.
/// </summary>
std::string MCCoopSeatSecret();
