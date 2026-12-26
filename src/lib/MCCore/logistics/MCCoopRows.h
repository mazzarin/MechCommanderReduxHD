#pragma once

// Port-only (Redux HD; the workspace's SPEC-coop.md, "Hosting"): a campaign's co-op campaigns as the menus list
// them: the co-op HOST GAME over CAMPAIGNS (logistics/MCCoopHostWindow), and the room's CHOOSE CAMPAIGN.
// Each this game holds (its own and its copies of other players': MCCoopCampaign::Copies), newest first, its players'
// names over where it stands and when it was saved; then a new one, from the campaign's first mission.

#include "logistics/MCCoopCampaign.h"
#include "logistics/MCSaves.h"

#include <optional>
#include <span>
#include <string>
#include <vector>

/// <summary>A co-op campaign's row: its name over its line, and the copy it hosts (none: a new campaign).</summary>
struct MCCoopRow
{
    /// <summary>Its players' names ("Fox, Ironside, Kestrel"), or "New campaign".</summary>
    std::string Name;
    /// <summary>Where it stands and when it was saved ("Operation 2, Mission 3 · Yesterday 22:10"), or its first mission.</summary>
    std::string Line;
    /// <summary>The copy's id (MCCoopCampaign::Id); none for a new campaign.</summary>
    std::optional<std::string> Id;

    bool operator==(const MCCoopRow&) const = default;
};

namespace MCCoopRows
{
    /// <summary>The words: a new campaign's row, and the dot between a row's parts.</summary>
    inline constexpr std::string_view NewCampaignWord = "New campaign";
    /// <summary>Where a finished campaign stands.</summary>
    inline constexpr std::string_view WonWord = "Won";
    /// <summary>Port-only (Redux HD; SPEC-campaigns.md, "ALL"): a campaign whose tech base is ALL.</summary>
    inline constexpr std::string_view AllTechWord = "All tech";
    inline constexpr std::string_view LineDot = " · ";
    inline constexpr std::string_view NamesComma = ", ";

    /// <summary>The campaign copy <paramref name="copy"/> plays, by its slot (its planet: 0 the original's, 1 the expansion's).</summary>
    MCSaves::MCCampaign CampaignOf(const MCCoopCopy& copy);

    /// <summary>Its players' names as its row and DELETE's question say them: "Fox, Ironside, Kestrel".</summary>
    std::string PlayersOf(const MCCoopCopy& copy);

    /// <summary>
    /// The copies of <paramref name="copies"/> that play <paramref name="campaign"/>, newest first (their files' times;
    /// the higher serial first at a tie).
    /// </summary>
    std::vector<MCCoopCopy> CopiesOf(MCSaves::MCCampaign campaign, std::span<const MCCoopCopy> copies);

    /// <summary>
    /// The mission <paramref name="copy"/> stands before, named from its campaign's data, whichever data plays
    /// (MCSaves::CampaignMission).
    /// </summary>
    MCSaves::MCSave MissionOf(const MCCoopCopy& copy);

    /// <summary>
    /// The name of <paramref name="campaign"/> ("MechCommander"), or of package <paramref name="package"/>'s
    /// ("Darkest Hours: Original Campaign").
    /// </summary>
    std::string TitleOf(MCSaves::MCCampaign campaign, const std::optional<std::string>& package);

    /// <summary>
    /// <paramref name="campaign"/>'s rows, 1998's or a fan campaign's (package <paramref name="package"/>'s): its co-op
    /// campaigns among <paramref name="copies"/> (that data's: MCCoopCampaign::Copies; <see cref="CopiesOf"/>), then a new
    /// one.
    /// </summary>
    std::vector<MCCoopRow> RowsOf(MCSaves::MCCampaign campaign, std::span<const MCCoopCopy> copies,
                                  const std::optional<std::string>& package = std::nullopt);
}
