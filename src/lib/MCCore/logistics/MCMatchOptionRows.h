#pragma once

#include "logistics/MCOptionRow.h"

#include <cstdint>
#include <span>
#include <string>
#include <vector>

class MCMultiPlayer;

// Port-only: the multiplayer room's MATCH OPTIONS as data (logistics/MCOptionRow.h's rows): the weather and time of
// day every player sees, and the rules the match plays by (MCMatchOptions, MultiPlayer()->Played), each row's value
// read from what the match plays, its change the host's (into its options, and what the match plays of them to the
// guests); an option a player's game doesn't have held, saying whose. The 1998 tab
// (logistics/MCMatchOptionsTab.h), the remade MATCH OPTIONS (logistics/MCMatchOptionsWindow.h) and the room
// (logistics/MCRoomScreen.h) show them. Port-only (SPEC-menus.md's stage 9, step 2): pulled out of the 1998 tab; the
// rows, their words and the messages are unchanged.

/// <summary>
/// Port-only (SPEC-menus.md's stage 4): the MATCH OPTIONS rows, headings and options in the list's order (PLAY, then
/// WEAPONS' families), each option's value the one <see cref="ReadMatchOptions"/> read, its change the host's (sent as
/// the list's is).
/// </summary>
std::span<const MCOptionRow> MatchOptionRows();

/// <summary>The rows' values (<see cref="MatchOptionRows"/>) read from what the match plays now (MultiPlayer()->Played).</summary>
void ReadMatchOptions();

/// <summary>
/// Port-only (Redux HD): what the rows (<see cref="MatchOptionRows"/>) and their holds are read from, as numbers: what
/// the match plays, the rules each player's game said, and the session's numbered players and this game's own (an
/// option is held while another's game lacks it, MatchOptionHeld). Empty out of a game. The room's options and MATCH
/// OPTIONS read their rows again only when it changes.
/// </summary>
std::vector<uint32_t> MatchOptionsKey();

/// <summary>
/// Why the host can't change row <paramref name="row"/> of <see cref="MatchOptionRows"/> ("TELL BOB TO UPGRADE."), a
/// weapon family's with its heading's; empty when it can.
/// </summary>
std::string MatchOptionHeld(int32_t row);

/// <summary>
/// Port-only (SPEC-menus.md's stage 4): the other players whose game holds row <paramref name="row"/> (MatchOptionHeld),
/// their names as typed; none when it isn't held, or out of a session.
/// </summary>
std::vector<std::string> MatchOptionHeldBy(int32_t row);

/// <summary>
/// Port-only (Redux HD): an option's row as the match plays it now, for every MATCH OPTIONS that sets it: the remade
/// window's and CLASSIC's (logistics/MCRoomClassic.h).
/// </summary>
struct MCMatchOptionNow
{
    /// <summary>The values the room plays, in the order a click steps through them (those it doesn't are skipped).</summary>
    std::vector<int32_t> Offered;
    /// <summary>Their names (MCChoiceName).</summary>
    std::vector<std::string> Names;
    /// <summary>The value's index among them; -1 when it's none of them.</summary>
    int32_t Choice = -1;
    /// <summary>The value's name; empty when no choice has it.</summary>
    std::string Name;
};

/// <summary>
/// Port-only (Redux HD): whether the room plays a co-op campaign, by none of these options. By the mission the room has
/// loaded too: the session's campaign outlives its room.
/// </summary>
bool PlaysCoopCampaign();

/// <summary>Row <paramref name="row"/> as last read (<see cref="ReadMatchOptions"/>); empty for a heading or no row.</summary>
MCMatchOptionNow MatchOptionNow(int32_t row);

/// <summary>Whether this game's player sets row <paramref name="row"/>: an option, the host's, held by no player's game.</summary>
bool CanSetMatchOption(int32_t row);

/// <summary>
/// The host's change of row <paramref name="row"/> to choice <paramref name="choice"/> of those offered, sent to the
/// guests; whether it changed (not for a held row, a guest's, or the choice it has).
/// </summary>
bool SetMatchOption(int32_t row, int32_t choice);

/// <summary>
/// Row <paramref name="row"/> stepped <paramref name="steps"/> choices on (back, when less than 0) among those offered,
/// round past either end; whether it changed (<see cref="SetMatchOption"/>).
/// </summary>
bool StepMatchOption(int32_t row, int32_t steps);

/// <summary>
/// Why an option is held, for the other players (<paramref name="names"/>, as shown) whose game doesn't have it, every
/// one named: "TELL BOB, ANN AND SALLY TO UPGRADE." (the list wraps it over as many lines as it needs,
/// MCLogOptionList::SetHeld). Empty for no players.
/// </summary>
std::string MatchTellToUpgrade(std::span<const std::string> names);

/// <summary>
/// An option's row of <see cref="MatchOptionRows"/>, and why it's held (<see cref="MatchOptionHeld"/>'s words).
/// </summary>
struct MCMatchOptionHold
{
    int32_t Row = 0;
    /// <summary>Why the host can't change it ("TELL BOB TO UPGRADE."); empty when it can.</summary>
    std::string Why;
};

/// <summary>
/// Each option's row (one per option of the capability map; the WEAPONS heading's for its families), in the rows'
/// order, and why it's held in <paramref name="game"/>'s session now, for the 1998 tab's list
/// (MCLogOptionList::SetHeld).
/// </summary>
std::vector<MCMatchOptionHold> MatchOptionHolds(MCMultiPlayer& game);
