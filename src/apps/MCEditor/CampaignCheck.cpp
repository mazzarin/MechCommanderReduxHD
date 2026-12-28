#include "stdafx.h"
#include "CampaignCheck.h"
#include "CampaignFile.h"
#include "MapName.h"
#include "MapPack.h"
#include "mission/MCMissionSource.h"

#include <format>

namespace
{
    /// <summary>Whether the campaign has <paramref name="mission"/>, built or yet to be.</summary>
    bool isInCampaign(const CampaignMission& mission)
    {
        return campaignFault(mission).value_or(CampaignFault::NotBuilt) == CampaignFault::NotBuilt;
    }
}

bool hasOwnStart(const MCMissionForce& force, const MCMissionShop& shop)
{
    return force != MCMissionForce() || shop != MCMissionShop();
}

std::optional<std::string> whyNotMissionName(const std::string& name)
{
    // Its own files would be the launch files of another mission.
    return startsAsCampaignFile(name.c_str())
               ? std::optional(std::format("The name of a mission cannot start with \"{}\".", CAMPAIGN_FILE_START))
               : whyNotCampaignFileName(name);
}

std::optional<CampaignFault> campaignFault(const CampaignMission& mission)
{
    if (!mission.isThere)
    {
        return CampaignFault::Missing;
    }

    if (!mission.isOwn)
    {
        return CampaignFault::NotOwn;
    }

    if (mission.isMatch)
    {
        return CampaignFault::MatchMap;
    }

    if (whyNotMissionName(mission.name).has_value())
    {
        return CampaignFault::Name;
    }

    // Before the build: a mission may be built as its text says, and a script of a unit's gone since.
    if (mission.lostScript.has_value())
    {
        return CampaignFault::UnitScript;
    }

    return mission.isBuilt ? std::nullopt : std::optional(CampaignFault::NotBuilt);
}

CampaignNotes campaignNotes(const std::string& name, const std::vector<CampaignMission>& missions)
{
    CampaignNotes notes{.onCermak = keptExpansion(name.c_str())};

    if (!notes.onCermak.has_value() && !missions.empty() && isInCampaign(missions.front()))
    {
        notes.onCermak = missions.front().isOnCermak;
    }

    for (size_t i = 0; i < missions.size(); i++)
    {
        const CampaignMission& mission = missions[i];

        if (!isInCampaign(mission))
        {
            continue;
        }

        if (i > 0 && mission.hasOwnStart)
        {
            notes.unusedStarts.push_back(mission.name);
        }

        if (mission.dropWeight == MCMissionTeam().DropWeight)
        {
            notes.unweighed.push_back(mission.name);
        }

        if (notes.onCermak.has_value() && mission.isOnCermak.has_value() && mission.isOnCermak != notes.onCermak)
        {
            notes.elsewhere.push_back(mission.name);
        }
    }

    return notes;
}
