#pragma once

#include "logistics/MCPrefsScreen.h"
#include "logistics/MCQuestionWindow.h"
#include "logistics/MCSavesMenu.h"
#include "logistics/MCSettingsScreen.h"

/// <summary>
/// Port-only (SPEC-menus.md, "A pause menu"; stage 6): Escape in a mission opens it over the battlefield
/// (<c>ui/pause.rml</c>, the mission's layer, at its interface size): single player PAUSED, the mission paused behind
/// it, ABORT MISSION (asking "Abort the mission?" first); multiplayer MENU, the battle playing on, LEAVE MATCH (asking
/// "Exit multiplayer?" first); a co-op
/// mission's host, once every game has loaded it, PAUSED for everyone, ABORT MISSION asking whether to end it for
/// everyone (mission/MCCoopMission.h). RESUME
/// and Escape go back to the battle; ALL PREFERENCES opens Preferences over the battlefield, which comes back to it;
/// single player's SAVE and LOAD, the saves' screen the same way (Redux HD; SPEC-mission-save.md).
/// Beside them the settings players change mid-battle (the settings model's quick rows), each taking effect as it
/// moves and kept (PREFS.CFG) as the pause closes.
/// </summary>
/// <remarks>
/// Port-only (SPEC-menus.md: no stutter): its document is read once a mission, under the loading bar
/// (<see cref="ReadAhead"/>), and kept hidden between its opens, so the pause key reads and lays out nothing (9.0-9.6
/// ms on the game's thread in a battle on the M4 Pro before, 28 Nov); ALL PREFERENCES' document the same.
/// </remarks>
class MCPauseScreen final : public MCSettingsScreen
{
public:
    explicit MCPauseScreen(bool multiplayer);

    /// <summary>
    /// Port-only: as a mission's load starts, the pause's files read on the menus' readers (MCRmlFiles::ReadAhead);
    /// under its loading bar (MCMission::StartInterface), its document read and laid out, hidden until the pause key.
    /// </summary>
    static void ReadFilesAhead();
    static void ReadAhead();

    /// <summary>
    /// Escape in a mission: the pause opened, the keys held down let go (their release would never reach the battle).
    /// Port-only (stage 9): where it can't be read, the game stops (MCRmlFlow::Broken).
    /// </summary>
    static void OpenOverMission();
    /// <summary>
    /// Whether the pause (or Preferences from it, or ABORT MISSION's question) shows: the battle's edges don't scroll
    /// under it.
    /// </summary>
    static bool Shows();
    /// <summary>
    /// Whether 1998's box for the Pause key is what shows over the battle ("Press ENTER to abort mission, ESC to resume
    /// mission", drawn by camera/MCCamera.cpp): paused, with nothing else over it that says so.
    /// </summary>
    static bool KeyBoxShows();
    /// <summary>
    /// Enter under the Pause key's box: ABORT MISSION's question in the box's place; its CANCEL goes back to the box.
    /// </summary>
    static void AskFromKeyBox();
    /// <summary>Whether it's a match's (MENU and LEAVE MATCH), as it was made.</summary>
    bool ForMultiplayer() const { return _Multiplayer; }
    /// <summary>
    /// The mission ends (its results come, a match's other players won): the pause goes, its changes kept, and with
    /// it the mission's pause read ahead.
    /// </summary>
    static void MissionEnding();

    /// <summary>
    /// RESUME, and Escape: back to the battle, the changes kept; the pause hidden, kept for the next.
    /// </summary>
    void Resume();

    /// <summary>
    /// Port-only (Redux HD; SPEC-mission-save.md): QUICK SAVE and QUICK LOAD work over the battle paused as in it.
    /// </summary>
    bool TakesKeys() const override { return true; }
    bool OnRawKey(const SDL_KeyboardEvent& key) override;

protected:
    void OnLoaded(Rml::ElementDocument& document) override;
    void OnShow() override;
    void OnDestroy() override;
    void Changed() override { _Changed = true; }

private:
    /// <summary>
    /// ALL PREFERENCES: Preferences over the battlefield (the one read ahead with the pause, begun anew), the pause
    /// hidden until it closes.
    /// </summary>
    void AllPreferences();
    /// <summary>
    /// Preferences from the pause closed (ACCEPT or CANCEL): hidden, kept for the next; the pause again, its rows as the
    /// settings are.
    /// </summary>
    void PreferencesClosed();
    /// <summary>
    /// Port-only (SPEC-menus.md: no stutter): under the loading bar, with the pause, Preferences over the battlefield
    /// read and laid out, hidden until ALL PREFERENCES, so it reads and lays out nothing then.
    /// </summary>
    void ReadPreferencesAhead();
    /// <summary>Preferences on the mission's layer, hidden, its CANCEL and ACCEPT back to this pause.</summary>
    MCGuiHandle<MCPrefsScreen> MakePreferences();
    /// <summary>Port-only (Redux HD; SPEC-mission-save.md): SAVE and LOAD: the saves' screen over the battle, the pause hidden.</summary>
    void OpenSaves(MCSavesScreen::MCMode mode);
    /// <summary>The saves' screen's BACK, and a battle saved: the pause again.</summary>
    void SavesClosed();
    void ReadSavesAhead();
    /// <summary>The saves' screen on the mission's layer, hidden, its BACK to this pause.</summary>
    MCGuiHandle<MCSavesScreen> MakeSaves();
    /// <summary>SAVE and LOAD shown where a battle is saved (single player), SAVE off while it can't be.</summary>
    void SetSaves();
    /// <summary>ABORT MISSION and LEAVE MATCH: the question each asks before <see cref="LeaveMission"/>.</summary>
    void AskToLeave();
    /// <summary>ABORT MISSION (1998's Enter while paused), or LEAVE MATCH, once asked.</summary>
    void LeaveMission();
    /// <summary>The changes kept, once.</summary>
    void Keep();
    /// <summary>
    /// What is open over the pause closed: Preferences as CANCEL leaves it (what it opened with put back, so nothing of
    /// it is kept), and ABORT MISSION's or LEAVE MATCH's question (it lives on the layer, and would hold the keys over the
    /// results).
    /// </summary>
    void CloseOver();
    /// <summary>The mission let go, if this pause is what paused it (a co-op host's: on every game).</summary>
    void Unpause();
    /// <summary>The window's name and its way out, as it pauses or not (PAUSED and ABORT MISSION, or MENU and LEAVE MATCH).</summary>
    void ShowWords();

    bool _Multiplayer;
    /// <summary>Opened over the mission (OpenOverMission) and not resumed: it shows, or Preferences from it.</summary>
    bool _Open = false;
    bool _Changed = false;
    /// <summary>
    /// Whether this pause paused the mission (single player, once it opened): one that never opened leaves the mission's
    /// pause as it was, for 1998's (the Pause key's) to take.
    /// </summary>
    bool _Paused = false;
    /// <summary>Port-only (Redux HD): opened by a co-op mission's host who may pause it (MCCoopMission::CanPause): it pauses every game.</summary>
    bool _CoopPause = false;
    MCGuiHandle<MCPrefsScreen> _Prefs;
    MCGuiHandle<MCSavesScreen> _Saves;
    MCGuiHandle<MCQuestionWindow> _Question;
};
