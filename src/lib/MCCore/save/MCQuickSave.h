#pragma once

#include "logistics/MCSaves.h"

#include <SDL3/SDL_events.h>

struct MCMissionLaunch;

// Port-only (Redux HD; the workspace's SPEC-mission-save.md, "Quick save and quick load"): QUICK SAVE and QUICK LOAD, the
// campaign's one quick slot (a single mission has its own): the mission saved in it without a stop, its disk's work off
// the game's thread, and loaded from it at once, asking nothing, unless it's another mission's (Redux HD 0.9.1: "Leave this
// mission?", as LOAD asks). From the battle or its pause menu; never in co-op or a match, which can't be saved.
namespace MCQuickSave
{
    /// <summary>The quick slot of the campaign (or single mission) being played; empty where nothing can be saved.</summary>
    std::string Slot();

    /// <summary>QUICK SAVE: the mission saved as it is now; pressed again while a save is written, once more after it.</summary>
    void Save();

    /// <summary>
    /// QUICK LOAD: the slot's battle in place of this one, playing on as it shows; another mission's asked first; with
    /// nothing in it, the player is told.
    /// </summary>
    void Load();

    /// <summary>
    /// Port-only (Redux HD 0.9.1): whether the battle save whose settings are <paramref name="settings"/> was made in the
    /// mission <paramref name="launch"/> plays (QUICK LOAD's at once): the same scenario at the same place in its
    /// campaign (its MissionNumber, the campaign's mission then; a campaign may list one scenario twice, at the same
    /// operation and number), or the same single mission. A campaign whose package changed its missions since asks.
    /// </summary>
    bool MadeIn(const MCSaves::MCSettings& settings, const MCMissionLaunch& launch);

    /// <summary>A save being written waited for, and said: false when it wasn't kept.</summary>
    bool Finish();

    /// <summary>Each frame: a save written said on the battlefield ("Saved."), or why it wasn't.</summary>
    void Tend();

    /// <summary>
    /// The keyboard's keys held let go, the platform's and the battle's: their release goes elsewhere (a quick load's
    /// fade, a question over the battle), never to the battle, and a scroll key would scroll on after. Not the mouse's
    /// buttons: the battle takes one let go here as its click's end, and a refusal or CANCEL hands the battle back (a
    /// strike aimed went off under the words); a load's own lets them go behind its fade.
    /// </summary>
    void LetGoOfHeldKeys();

    /// <summary>
    /// QUICK SAVE's or QUICK LOAD's key <paramref name="key"/> (as a menu over the battle gets it), done; false for any
    /// other.
    /// </summary>
    bool TakeKey(const SDL_KeyboardEvent& key);

    inline constexpr std::string_view SavedText = "Saved.";
    inline constexpr std::string_view NothingText = "No quick save.";
    /// <summary>A mission whose launch wasn't kept (MCMissionLaunch::Begin), or a map's preview.</summary>
    inline constexpr std::string_view NotThisText = "This mission can't be saved.";
}
