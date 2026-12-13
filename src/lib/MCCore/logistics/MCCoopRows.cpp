#include "stdafx.h"
#include "logistics/MCCoopRows.h"
#include "logistics/MCMainMenuModel.h"

#include <algorithm>

namespace
{
    /// <summary>The expansion's planet (CurPlanet, MCCoopCampaign::Planet); the original campaign's is 0.</summary>
    constexpr int32_t ExpansionPlanet = 1;

    /// <summary>Where a mission stands, as the rows say it ("Operation 2, Mission 3"); empty when its data names none.</summary>
    std::string StandsOf(const MCSaves::MCSave& mission)
    {
        return mission.Read ? MCMainMenuModel::Stands(mission.Operation, mission.Mission) : std::string();
    }
}

MCSaves::MCCampaign MCCoopRows::CampaignOf(const MCCoopCopy& copy)
{
    return copy.Planet == ExpansionPlanet ? MCSaves::MCCampaign::Expansion : MCSaves::MCCampaign::Original;
}

std::string MCCoopRows::PlayersOf(const MCCoopCopy& copy)
{
    std::string players;

    for (const std::string& name : copy.Names)
    {
        players += players.empty() ? name : std::format("{}{}", NamesComma, name);
    }

    return players;
}

std::vector<MCCoopCopy> MCCoopRows::CopiesOf(MCSaves::MCCampaign campaign, std::span<const MCCoopCopy> copies)
{
    std::vector<MCCoopCopy> of;
    std::ranges::copy_if(copies, std::back_inserter(of),
                         [campaign](const MCCoopCopy& copy) { return CampaignOf(copy) == campaign; });
    std::ranges::stable_sort(
        of, [](const MCCoopCopy& one, const MCCoopCopy& other)
        { return one.Saved != other.Saved ? one.Saved > other.Saved : one.Serial > other.Serial; });
    return of;
}

std::vector<MCCoopRow> MCCoopRows::RowsOf(MCSaves::MCCampaign campaign, std::span<const MCCoopCopy> copies)
{
    std::vector<MCCoopRow> rows;
    const MCSaves& saves = MCSaves::Game();

    for (const MCCoopCopy& copy : CopiesOf(campaign, copies))
    {
        const std::string stands =
            copy.Won ? std::string(WonWord) : StandsOf(MCSaves::ReleaseMission(campaign, copy.Mission));
        const std::string date = copy.Saved != 0 ? saves.DateText(copy.Saved) : std::string();
        std::string line = stands;

        // Port-only (Redux HD; SPEC-campaigns.md, "ALL"): a campaign started with ALL says so.
        if (copy.AllTech)
        {
            line += std::format("{}{}", LineDot, AllTechWord);
        }

        if (!date.empty())
        {
            line += line.empty() ? date : std::format("{}{}", LineDot, date);
        }

        rows.push_back(MCCoopRow{.Name = PlayersOf(copy), .Line = std::move(line), .Id = copy.Id});
    }

    rows.push_back(MCCoopRow{.Name = std::string(NewCampaignWord),
                             .Line = StandsOf(MCSaves::ReleaseMission(campaign, std::nullopt))});
    return rows;
}
