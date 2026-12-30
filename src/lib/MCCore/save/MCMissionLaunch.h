#pragma once

#include "logistics/MCDeploy.h"
#include "main/MCFanCampaign.h"
#include "network/MCGameDataHash.h"

struct MCMissionSaveFile;

// Port-only (Redux HD; the workspace's SPEC-mission-save.md, "The file" part 2 and "Loading" step 1): what a mission in
// single player was launched with, kept while it plays: logistics goes as the mission loads, and the campaign after the
// battle reads what the launch left on the disk.

/// <summary>
/// The launch of the mission under way: the campaign as it stood, whole, and what the mission and its way back read of
/// it. A mission save carries it, so a battle loads in any run of the game and its end leaves the campaign a battle
/// never saved would.
/// </summary>
struct MCMissionLaunch
{
    /// <summary>The mission's scenario ("mis0103") and its place in its campaign.</summary>
    std::string Scenario;
    int32_t Mission = 0;
    /// <summary>A single mission's file, by name; none for a campaign's.</summary>
    std::optional<std::string> SoloFile;
    /// <summary>The fan campaign's package in play; none: the game's own data.</summary>
    std::optional<std::string> Package;
    /// <summary>Port-only (SPEC-mods.md): the mods in play; none for none. Its campaign's save has them.</summary>
    std::shared_ptr<const MCModSet> Mods;
    /// <summary>Its operation and its number in it (0 for a single mission), and its name.</summary>
    int32_t Operation = 0;
    int32_t Number = 0;
    std::string Title;
    /// <summary>The campaign's planet, resource points and tech base (ALL's) then, as its save's list names them.</summary>
    int32_t Planet = 0;
    int32_t Points = 0;
    bool AllTech = false;
    /// <summary>The mission's and its map's own files as it was launched.</summary>
    MCScenarioDataHashes Data;
    /// <summary>The campaign's save, as SAVE GAME on the briefing would have written it.</summary>
    std::vector<uint8_t> Campaign;
    /// <summary>The files the launch wrote, by their names in the save folder ("temp\bridge.fit", "start3.pkk").</summary>
    std::vector<std::pair<std::string, std::vector<uint8_t>>> Files;
    /// <summary>Whether they are all here: false for one read from a save with a file of them damaged.</summary>
    bool Whole = true;
    /// <summary>The pilots' callsigns in the start file, which the mission's gifts are matched to.</summary>
    std::vector<std::string> Roster;
    /// <summary>The drop, for RETRY.</summary>
    MCDeploy::MCKeptDrop Drop;

    /// <summary>
    /// The launch beginning: the campaign's save packed and its drop kept, before logistics writes anything of the
    /// mission.
    /// </summary>
    /// <returns>None when the campaign's save can't be made (logged): the mission plays, and can't be saved.</returns>
    static std::optional<MCMissionLaunch> Begin(std::string_view scenario);

    /// <summary>The game's data it was made with.</summary>
    MCFanCampaign::MCData PlayedData() const;

    /// <summary>What the launch wrote, kept: false (logged) with one unread, and the mission can't be saved.</summary>
    bool TakeFiles();

    /// <summary>Puts the launch into a mission save's parts.</summary>
    void AddTo(MCMissionSaveFile& file) const;

    /// <summary>The launch a mission save holds; what's missing of it otherwise.</summary>
    static std::expected<MCMissionLaunch, std::string> From(const MCMissionSaveFile& file);

    /// <summary>
    /// Puts the campaign back as it was at the launch: its data in play, logistics up with its save loaded, the files
    /// the launch wrote where the mission's load and its way back read them. No mission is up. A mission an update of its
    /// campaign has moved is at its place now, and this launch with it.
    /// </summary>
    /// <returns>Why it couldn't be, worded for the log.</returns>
    std::expected<void, std::string> PutBack();

    /// <summary>The campaign alone loaded, at the mission's briefing (START MISSION's), as <see cref="PutBack"/> does.</summary>
    std::expected<void, std::string> PutBackCampaign() const;
    /// <summary>
    /// Why its campaign wouldn't load, its data in play (MCLogistics::RefusalAhead), before the campaign playing is let
    /// go; 0 for one that would.
    /// </summary>
    int32_t RefusalAhead() const;
};
