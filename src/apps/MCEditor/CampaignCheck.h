#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <utility>
#include <vector>

// Port-only (Redux HD; the workspace's SPEC-map-package.md, "A campaign"): what stops a campaign from having a mission, and
// what its map maker should know of its missions together. The rules alone, without their words: the map command
// (MapCommandCampaign.cpp) goes by the missions as it opens them and tells of its options, the Campaign box
// (CampaignDocument.h) by their files and tells of the editor's.

struct MCMissionForce;
struct MCMissionShop;

/// <summary>What stops a campaign from having a mission, the first to put right first.</summary>
enum class CampaignFault : uint8_t
{
    Missing,
    /// <summary>It's one of the game's, or an added one: not among the map maker's own files.</summary>
    NotOwn,
    MatchMap,
    /// <summary>Its files' name is one that a campaign's mission can't have (<see cref="whyNotMissionName"/>).</summary>
    Name,
    /// <summary>One of its units runs a script that isn't there.</summary>
    UnitScript,
    /// <summary>Its files aren't what its text says, or aren't there: a build puts that right.</summary>
    NotBuilt,
};

/// <summary>What a mission is in the game's folder, as far as its campaign goes by it.</summary>
struct CampaignMission
{
    /// <summary>Its files' name.</summary>
    std::string name;
    bool isThere = false;
    bool isOwn = false;
    bool isMatch = false;
    /// <summary>The first script its units run that isn't there.</summary>
    std::optional<std::string> lostScript;
    bool isBuilt = false;
    /// <summary>Whether it has a force or a shop of its own, which only the campaign's first mission starts with.</summary>
    bool hasOwnStart = false;
    /// <summary>Its player's drop weight, in tons, and whether it's on Cermak's ground; none when that isn't known.</summary>
    std::optional<int32_t> dropWeight;
    std::optional<bool> isOnCermak;
};

/// <summary>Whether a mission starts its player with something of its own.</summary>
bool hasOwnStart(const MCMissionForce& force, const MCMissionShop& shop);

/// <summary>What stops a campaign from having <paramref name="mission"/>.</summary>
std::optional<CampaignFault> campaignFault(const CampaignMission& mission);

/// <summary>
/// Why a mission whose files are called <paramref name="name"/> can't be in a campaign, a sentence; none when it can.
/// </summary>
std::optional<std::string> whyNotMissionName(const std::string& name);

/// <summary>What there is to say of a campaign's missions together, by their names.</summary>
struct CampaignNotes
{
    /// <summary>Those after the first that have a force or a shop of their own, which the game doesn't use.</summary>
    std::vector<std::string> unusedStarts;
    /// <summary>
    /// Those left at a new mission's drop weight, for which the campaign pays the player: for each ton not dropped.
    /// </summary>
    std::vector<std::string> unweighed;
    /// <summary>
    /// Those that aren't on the ground the campaign has its music and its road speeds by (<see cref="onCermak"/>).
    /// </summary>
    std::vector<std::string> elsewhere;
    /// <summary>
    /// Whether the campaign is on Cermak's ground, Desperate Measures': its first package's, which its players' saves are
    /// listed by, or its first mission's; none when neither is known.
    /// </summary>
    std::optional<bool> onCermak;
};

/// <summary>
/// The notes of campaign <paramref name="name"/>, whose missions are <paramref name="missions"/> in order; those with a
/// fault are left out of them.
/// </summary>
CampaignNotes campaignNotes(const std::string& name, const std::vector<CampaignMission>& missions);
