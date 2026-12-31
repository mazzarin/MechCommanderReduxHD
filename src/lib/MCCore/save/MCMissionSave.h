#pragma once

class MCModsOpening;

#include "main/MCFanCampaign.h"
#include "main/MCTelemetry.h"
#include "network/MCGameDataHash.h"
#include "save/MCMissionLaunch.h"
#include "save/MCMissionSaveFile.h"
#include "save/MCPlayedSettings.h"
#include "terrain/MCTacticalMapLayout.h"

#include <functional>

class MCFitIniFile;

// Port-only (Redux HD; the workspace's SPEC-mission-save.md): a mission in single player saved whole, the campaign it
// was launched from with it, and loaded in any run of the game.

namespace MCMissionSave
{
    /// <summary>The file's layout: a change an earlier build can't read by leaving out what it doesn't know counts on.</summary>
    inline constexpr int32_t FormatVersion = 1;

    /// <summary>What a save says of itself, in its header: LOAD GAME lists it by this alone.</summary>
    struct MCHeader
    {
        int32_t Format = 0;
        /// <summary>The build that made it: its version ("0.8.6") and commit.</summary>
        std::string Version;
        std::string Commit;
        /// <summary>The mission's scenario, its operation, its number in it (0 for a single mission) and its name.</summary>
        std::string Scenario;
        int32_t Operation = 0;
        int32_t Number = 0;
        std::string Title;
        /// <summary>A single mission's file, by name; none for a campaign's.</summary>
        std::optional<std::string> SoloFile;
        /// <summary>The fan campaign's package, and its title; none: the game's own.</summary>
        std::optional<std::string> Package;
        std::string PackageTitle;
        /// <summary>The battle's time so far, in seconds.</summary>
        float Time = 0.0f;
        /// <summary>When it was saved, in UTC ("2026-12-15T12:40:05Z"), whatever becomes of the file's own date.</summary>
        std::string Date;
        /// <summary>The force's place on the mission's map (<see cref="ForcePlace"/>); none with no unit left.</summary>
        std::optional<MCMapPlace> Force;
        /// <summary>The mission's and its map's own files as it was saved.</summary>
        MCScenarioDataHashes Data;
        /// <summary>The settings that change play, as it was played.</summary>
        std::vector<MCPlayedSettings::MCValue> Settings;
        /// <summary>Whether QUICK SAVE made it: its slot's, which the next one writes over.</summary>
        bool Quick = false;
    };

    /// <summary>How a save's map differs from the one there now, as the reports say it.</summary>
    struct MCMapChange
    {
        /// <summary>"mapChanged" (files of other content), "mapMissing" (gone), "mapAdded" (not there then), the first of
        /// these there is; "mapUnlisted" for a save that doesn't list its map's files.</summary>
        std::string Fault;
        /// <summary>The kinds of those files, between dots ("dat.elv").</summary>
        std::string Kinds;
    };

    MCMapChange MapChangeOf(const MCScenarioDataHashes& saved, const MCScenarioDataHashes& now);

    /// <summary>
    /// Where the player's force is on the mission's map now, as LOAD GAME marks it: its unit nearest the middle of them
    /// all, so a force in two places is marked at one of them; none with no unit left.
    /// </summary>
    std::optional<MCMapPlace> ForcePlace();

    /// <summary>Why a save isn't loaded.</summary>
    enum class MCRefusal : uint8_t
    {
        /// <summary>It isn't a mission save, or its header or its launch can't be read.</summary>
        Unreadable,
        /// <summary>The fan campaign it's of isn't installed.</summary>
        NeedsPackage,
        /// <summary>The campaign it was launched from is whole, the battle isn't one to go on with: START MISSION's.</summary>
        BattleGone,
        /// <summary>Port-only (Redux HD): the save is whole, but the GPU had no room for its mission: it may load yet.</summary>
        NoGraphicsMemory,
    };

    struct MCRefused
    {
        MCRefusal Refusal = MCRefusal::Unreadable;
        /// <summary>The cause, for the log.</summary>
        std::string Why;
        /// <summary>The same for the reports, which never say what a file holds.</summary>
        MCTelemetry::MCLoadRefusal Reason = MCTelemetry::MCLoadRefusal::Other;
        /// <summary>What the player is told, where there's more to say than that it couldn't be loaded.</summary>
        std::string Says = {};
        /// <summary>What the reports say beyond the reason: the save's maker, what part of its battle didn't read.</summary>
        MCTelemetry::MCSaveDetail Detail = {};
    };

    /// <summary>This build's version and commit, for the saves it makes (the program's own, told as it starts).</summary>
    void SetBuild(std::string version, std::string commit);

    /// <summary>
    /// Whether the mission under way can be saved: single player's, launched from its campaign, its battle not yet over.
    /// Never in co-op or a match.
    /// </summary>
    bool CanSave();

    /// <summary>Whose save it is: one the player named, or QUICK SAVE's.</summary>
    enum class MCMadeBy : uint8_t
    {
        Player,
        QuickSave,
    };

    /// <summary>The mission under way, whole, between two turns (<see cref="CanSave"/>); its <c>Pack</c> is any thread's.</summary>
    MCMissionSaveFile Take(MCMadeBy by = MCMadeBy::Player);

    /// <summary>The header of a save's file; none for a file that isn't a mission save.</summary>
    std::optional<MCHeader> ReadHeader(const MCMissionSaveFile& file);
    /// <summary>The same of a save's first packet, open as <paramref name="settings"/> (the saves list's).</summary>
    std::optional<MCHeader> ReadHeader(MCFitIniFile& settings);

    /// <summary>A save read whole and found good to play.</summary>
    struct MCChecked
    {
        MCHeader Header;
        MCMissionLaunch Launch;
        /// <summary>The battle's part; none when it's damaged.</summary>
        std::optional<std::string> Battle;
        /// <summary>What's done once its briefing is up; may be none.</summary>
        std::function<void()> Arrived;
    };

    /// <summary>
    /// <paramref name="file"/> checked as far as it can be without its campaign's data in play; nothing changes. One
    /// whose launch reads but whose battle isn't one to go on with has no battle: <see cref="Refusal"/> says so.
    /// </summary>
    std::expected<MCChecked, MCRefused> Check(const MCMissionSaveFile& file, bool isUp = false);

    /// <summary>
    /// Why <paramref name="save"/> isn't one to play, its campaign's data in play: its campaign wouldn't load, its battle
    /// is damaged or a later build's, or its map has changed. None for one that plays.
    /// </summary>
    std::optional<MCRefused> Refusal(const MCChecked& save);

    /// <summary>
    /// Plays <paramref name="file"/>'s battle from where it was saved, at once: the mission up taken out, its campaign put
    /// back as at its launch, the mission loaded and the battle put over it.
    /// </summary>
    /// <returns>
    /// Why not. Refused as Unreadable or NeedsPackage, nothing has changed; as BattleGone, no mission is up and the
    /// campaign is at the mission's briefing.
    /// </returns>
    std::expected<void, MCRefused> Load(const MCMissionSaveFile& file);

    /// <summary>How a loaded battle comes in.</summary>
    enum class MCComesIn : uint8_t
    {
        /// <summary>LOAD's: paused, the pause menu over it, as the player may have been away from it for long.</summary>
        Paused,
        /// <summary>QUICK LOAD's: playing on once the screen is up, as the player is at the keys.</summary>
        PlayingOn,
    };

    /// <summary>
    /// LOAD and QUICK LOAD: save <paramref name="name"/> of <paramref name="package"/>'s campaign (none: the game's own)
    /// played as <see cref="Load"/> does, from any screen or battle, in a change of screen: what shows fades out, the
    /// loading screen comes, then the battlefield as it was. One that isn't to be loaded changes nothing and says why;
    /// one whose battle is gone offers START MISSION, its mission's briefing.
    /// </summary>
    void Play(std::string_view name, const std::optional<std::string>& package, MCComesIn comesIn);

    /// <summary>
    /// A battle's LOAD of a campaign's save, one made between missions: the battle left, its campaign at the briefing it
    /// opens on; one that isn't to be loaded changes nothing and says why. <paramref name="opening"/> has its mods.
    /// </summary>
    void LeaveForCampaign(std::string_view name, const std::optional<std::string>& package,
                          const std::shared_ptr<MCModsOpening>& opening);
}
