#pragma once

// Port-only (Redux HD; the workspace's SPEC-mission-files.md, "The command"): a map tried by itself, for the map command's
// play (src/apps/MCEditor/MapCommandPlay.cpp), which starts the game with "--map-trial" and reads what it reports
// (main/MCTrialReport.h). The game opens no window and makes no sound, and plays as fast as it can by a clock of its own
// that moves a fifteenth of a second a frame, MCX.EXE's own pace.
//
// A match map plays as its preview does (main/MCPreviewMap.h): the map's units and its script, with no players' force. A
// solo mission plays as from SOLO MISSIONS: its own force, crewed and dropped as it comes, to stand where it lands or to
// be sent at the nearest enemy over and over; a force that can't drop gets a 'Mech of the game's, and the report says so.
//
// The units, buildings and objectives are looked at before the script's first turn, then as each second of the mission's own
// time ends, and what changed is written with that second: a trial ends at its time, or when a solo mission is over; a
// match's script may end it at once, as no players are there to lose it, so that is only noted. Nothing of the player's is
// read or kept: the command gives the game a user folder of its own.

#include "main/MCTrialReport.h"

#include <cstdint>
#include <span>
#include <string_view>

namespace MCMapTrial
{
    /// <summary>
    /// The program run as a trial with <paramref name="words"/>, its command line's after MCTrialAsked::Option: the game
    /// started on the folders they name, with no HD art, updates or reports, and played to the trial's end.
    /// </summary>
    /// <returns>The program's exit code: 0 for a trial that was played, whatever happened in it.</returns>
    int Run(std::span<const std::string_view> words);

    /// <summary>Whether the game is one: it never pauses, ends of itself or waits for its window.</summary>
    bool Running();

    /// <summary>
    /// The trial made ready once the game's settings are read (ParseCommandLine), before its display opens: a match map's
    /// preview armed, the work of each frame begun.
    /// </summary>
    void Arm();

    /// <summary>
    /// The mission's first turn, its map and units in place and its script yet to run (MCScenario::Run): the trial begins,
    /// so what the script does at once is told of too.
    /// </summary>
    void Begin();

    /// <summary>What the mission's script made of its turn (PlayScenario): the first result but 0 is reported.</summary>
    void TakeResult(uint32_t result);

    /// <summary>Reports why the game stops before the trial has ended.</summary>
    void Stopped(std::string_view why);
}
