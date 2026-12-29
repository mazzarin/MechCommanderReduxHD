#include "stdafx.h"
#include "MapCommandParts.h"
#include "CampaignCheck.h"
#include "CampaignFile.h"
#include "EditorMap.h"
#include "MapDocumentFiles.h"
#include "MapName.h"
#include "MapPack.h"
#include "MapProblems.h"
#include "OwnScript.h"
#include "TileLibrary.h"

#include <algorithm>
#include <format>

// The map command's campaigns (mission/MCCampaignSource.h): one's text read and checked with the missions it names, each
// opened in turn as the other verbs open a map. packCommand writes its package.

namespace
{
    constexpr std::string_view CAMPAIGN_SUFFIX = CAMPAIGN_TEXT_SUFFIX;
    constexpr std::string_view MISSIONS_FOLDER = "Data/Missions";

    /// <summary>Why a campaign's files can't be called <paramref name="name"/>, a sentence; nothing when they can.</summary>
    std::optional<std::string> whyNotCampaignName(const std::string& name)
    {
        if (const std::optional<std::string> why = whyNotCampaignFileName(name); why.has_value())
        {
            return std::format("Give {}{} another name. {}", name, CAMPAIGN_SUFFIX, *why);
        }

        if (isMapsName(name))
        {
            return std::format("{} is a map's name too. Give the campaign's text another name.", name);
        }

        return std::nullopt;
    }

    MCOrderedJson operationsJson(const MCCampaignSource& source)
    {
        MCOrderedJson operations = MCOrderedJson::array();

        for (const MCCampaignOperation& operation : source.Operations)
        {
            operations.push_back({{"name", operation.Name}, {"missions", operation.Missions}});
        }

        return operations;
    }

    std::string operationsText(const MCCampaignSource& source)
    {
        std::string text;

        for (size_t i = 0; i < source.Operations.size(); i++)
        {
            const MCCampaignOperation& operation = source.Operations[i];
            text += std::format("  Operation {}{}{}\n", i + 1, operation.Name.empty() ? "" : ", ", operation.Name);

            for (size_t mission = 0; mission < operation.Missions.size(); mission++)
            {
                text += std::format("    {} {}\n", mission + 1, operation.Missions[mission]);
            }
        }

        return text;
    }

    std::optional<std::string> whyNotBuilt(CommandMap& open, const std::string& name)
    {
        return whyMapNotBuilt(open.document.database, name.c_str());
    }

    /// <summary>
    /// What mission <paramref name="name"/> of a campaign, open as <paramref name="open"/> and <paramref name="isBuilt"/> or
    /// not, is.
    /// </summary>
    CampaignMission missionOf(const std::string& name, CommandMap& open, bool isBuilt)
    {
        CampaignMission mission{.name = name,
                                .isThere = true,
                                .isOwn = open.own && isSameName(open.name, name),
                                .isMatch = open.map().isMatchMap(),
                                .isBuilt = isBuilt,
                                .isOnCermak = tileSetStringOffset == GTILES_OFFSET};

        if (const std::vector<MCUnscriptedUnit> units = unscriptedUnits(open.map()); !units.empty())
        {
            mission.lostScript = units.front().Script;
        }

        if (!mission.isMatch)
        {
            const auto& map = static_cast<const SingleMap&>(open.map());
            mission.hasOwnStart = hasOwnStart(map.force, map.shop);
            mission.dropWeight = static_cast<int32_t>(map.settings().playerForceLimit);
        }

        return mission;
    }

    /// <summary>Why <paramref name="mission"/> can't be in a campaign, for one who has the map command.</summary>
    std::string whyNotIn(CampaignFault fault, const CampaignMission& mission)
    {
        switch (fault)
        {
            case CampaignFault::NotOwn:
                return std::format("{} isn't a mission of your own. Make a copy to put in a campaign: --map new "
                                   "NAME --from {}",
                                   mission.name, mission.name);
            case CampaignFault::MatchMap:
                return std::format("{} is a match map, and a campaign has single-player missions", mission.name);
            case CampaignFault::Name:
                return std::format("save {} under another name first. {}", mission.name,
                                   *whyNotMissionName(mission.name));
            case CampaignFault::UnitScript:
                return std::format("a unit of {} runs the script \"{}\", {}", mission.name, *mission.lostScript,
                                   isUnitScriptName(*mission.lostScript) ? "which isn't in Data/Missions/Warriors"
                                                                         : "a name no script can have");
            default:
                return std::format("there is no mission called {}", mission.name);
        }
    }

    /// <summary>
    /// Opens mission <paramref name="name"/> of <paramref name="campaign"/>, built first with <paramref name="build"/> when
    /// it isn't as its text says, and looks at what it is (<paramref name="mission"/>).
    /// </summary>
    /// <returns>Why the campaign can't have it, a sentence.</returns>
    CommandResult<std::unique_ptr<CommandMap>> openMission(CommandCampaign& campaign, const std::string& name,
                                                           bool build, CampaignMission& mission)
    {
        CommandResult<std::unique_ptr<CommandMap>> open = openCommandMap(name, true);

        if (!open)
        {
            return open;
        }

        if (const std::optional<std::string> why = whyObjectsLost(**open); why.has_value())
        {
            return std::unexpected(*why);
        }

        // Looked at once: another program may be building it.
        const std::optional<std::string> unbuilt = whyNotBuilt(**open, name);
        const CampaignMission found = missionOf(name, **open, !unbuilt.has_value());
        const std::optional<CampaignFault> fault = campaignFault(found);

        if (!fault.has_value())
        {
            mission = found;
            return open;
        }

        if (*fault != CampaignFault::NotBuilt)
        {
            return std::unexpected(whyNotIn(*fault, found));
        }

        if (!build)
        {
            campaign.notBuilt = unbuilt;
            return std::unexpected(std::format("{} --map campaign {} --build builds every mission that needs it.",
                                               *unbuilt, campaign.name));
        }

        // Closed first: a build opens it itself.
        open->reset();

        const CommandReport built = buildCommand({.verb = "build", .name = name});

        if (built.end == CommandEnd::NotRun)
        {
            const std::string stopped =
                std::format("{} couldn't be built. {}", name, built.json["error"].get<std::string>());
            campaign.notRun = campaign.notRun.value_or(stopped);
            return std::unexpected(stopped);
        }

        if (built.end != CommandEnd::Done)
        {
            return std::unexpected(
                std::format("{} can't be built: --map check {} lists what's wrong with it", name, name));
        }

        campaign.built.push_back(name);
        open = openCommandMap(name, true);

        if (open)
        {
            mission = missionOf(name, **open, !whyNotBuilt(**open, name).has_value());
        }

        return open;
    }

    /// <summary>What there is to say of the missions after the first: their own force and shop aren't used.</summary>
    std::string leftOutNote(const std::string& first, const std::vector<std::string>& later)
    {
        return std::format("The campaign starts with {}'s force and shop. Those of {} aren't used.", first,
                           MCMapPackage::NamesOf(later));
    }

    /// <summary>What there is to say of missions that aren't on the ground the campaign has its music and roads by.</summary>
    std::string otherGroundNote(const std::string& first, const std::vector<std::string>& elsewhere)
    {
        const std::string are = MCMapPackage::NamesOf(elsewhere) + (elsewhere.size() == 1 ? " is" : " are");
        return elsewhere.front() == first
                   ? std::format(
                         "{} on the other tile set from the campaign's first package. It keeps that one's music "
                         "and road speeds, so that players' saves go on.",
                         are)
                   : std::format("{} on the other tile set from {}: the campaign's music and road speeds are {}'s.",
                                 are, first, first);
    }

    /// <summary>
    /// What there is to say of missions left at a new one's drop weight: the campaign pays for each ton not dropped.
    /// </summary>
    std::string dropWeightNote(const std::vector<std::string>& missions)
    {
        return std::format(
            "{} a new mission's drop weight, {} tons. The game pays for each ton the player doesn't use, "
            "so set it in each mission.",
            MCMapPackage::NamesOf(missions) + (missions.size() == 1 ? " has" : " have"), MCMissionTeam().DropWeight);
    }
}

bool isCommandCampaign(const std::string& name)
{
    return isCampaignName(name.c_str());
}

CommandResult<CommandCampaign> readCommandCampaign(const std::string& name)
{
    if (const std::optional<std::string> why = whyNotGameFolder(); why.has_value())
    {
        return std::unexpected(*why);
    }

    const std::optional<std::string> text = readCampaignText(name);

    if (!text.has_value())
    {
        return std::unexpected(std::format("There is no campaign called {}{} Its text is {}/{}{}, at its smallest:\n"
                                           "  {{ \"format\": 1, \"name\": \"...\", \"missions\": [\"a\", \"b\"] }}",
                                           name, didYouMean(name, campaignNames()), MISSIONS_FOLDER, name,
                                           CAMPAIGN_SUFFIX));
    }

    CommandCampaign campaign{.name = MCMapPackage::Lowered(name)};

    if (const std::optional<std::string> why = whyNotCampaignName(campaign.name); why.has_value())
    {
        return std::unexpected(*why);
    }

    MCCampaignReading reading = MCReadCampaign(*text);
    campaign.source = std::move(reading.Campaign);
    campaign.mistakes = std::move(reading.Mistakes);
    campaign.missionPlaces = std::move(reading.MissionPlaces);

    if (isOneOfTitles(gamesCampaigns(), campaign.source.Name))
    {
        campaign.mistakes.push_back(
            {.At = reading.NamePlace,
             .What = std::format("the game has a campaign called {}: give yours another name", campaign.source.Name)});
    }

    return campaign;
}

void openCampaignMissions(CommandCampaign& campaign, bool build,
                          const std::function<CommandResult<void>(CommandMap&, bool)>& visit)
{
    const std::vector<std::string> names = MCCampaignMissions(campaign.source.Operations);
    std::vector<CampaignMission> missions;

    for (size_t i = 0; i < names.size(); i++)
    {
        const auto mistaken = [&](const std::string& what)
        { campaign.mistakes.push_back({.At = campaign.missionPlaces[i], .What = what}); };

        // One that can't be in the campaign is as one that isn't there.
        CampaignMission& mission = missions.emplace_back(CampaignMission{.name = names[i]});
        const CommandResult<std::unique_ptr<CommandMap>> open = openMission(campaign, names[i], build, mission);

        if (!open)
        {
            mistaken(open.error());
            continue;
        }

        if (const CommandResult<void> visited = visit ? visit(**open, i == 0) : CommandResult<void>(); !visited)
        {
            mistaken(visited.error());
        }
    }

    const CampaignNotes notes = campaignNotes(campaign.name, missions);
    campaign.expansion = notes.onCermak.value_or(false);

    if (!notes.unusedStarts.empty())
    {
        campaign.notes.push_back(leftOutNote(names.front(), notes.unusedStarts));
    }

    if (!notes.unweighed.empty())
    {
        campaign.notes.push_back(dropWeightNote(notes.unweighed));
    }

    if (!notes.elsewhere.empty())
    {
        campaign.notes.push_back(otherGroundNote(names.front(), notes.elsewhere));
    }

    std::ranges::stable_sort(campaign.mistakes, {}, [](const MCTextMistake& mistake)
                             { return std::pair(mistake.At.Line, mistake.At.Column); });
}

CommandReport campaignReport(const CommandCampaign& campaign)
{
    CommandReport report{.end = campaign.notRun.has_value() ? CommandEnd::NotRun
                                : campaign.mistakes.empty() ? CommandEnd::Done
                                                            : CommandEnd::Mistakes};

    if (campaign.notRun.has_value())
    {
        report.json["error"] = *campaign.notRun;
    }

    report.json["campaign"] = campaign.name;
    report.json["name"] = campaign.source.Name;
    report.json["operations"] = operationsJson(campaign.source);
    report.json["mistakes"] = MCOrderedJson::array();

    for (const std::string& name : campaign.built)
    {
        report.json["built"].push_back(name);
        report.text += std::format("Built {}.\n", name);
    }

    report.text += campaign.mistakes.empty() ? std::format("{}: nothing wrong.\n", campaign.name)
                                             : std::format("{}: {}.\n", campaign.name,
                                                           counted(campaign.mistakes.size(), "mistake", "mistakes"));

    for (const MCTextMistake& mistake : campaign.mistakes)
    {
        report.text +=
            std::format("  {}{}, line {}: {}\n", campaign.name, CAMPAIGN_SUFFIX, mistake.At.Line, mistake.What);
        report.json["mistakes"].push_back(
            {{"line", mistake.At.Line}, {"column", mistake.At.Column}, {"what", mistake.What}});
    }

    if (campaign.mistakes.empty())
    {
        const size_t missions = MCCampaignMissions(campaign.source.Operations).size();
        report.text += std::format("{}, {}:\n{}", campaign.source.Name, counted(missions, "mission", "missions"),
                                   operationsText(campaign.source));
    }

    for (const std::string& note : campaign.notes)
    {
        report.json["notes"].push_back(note);
        report.text += note + "\n";
    }

    return report;
}

CommandReport campaignCommand(const CommandOptions& options)
{
    CommandResult<CommandCampaign> campaign = readCommandCampaign(options.name);

    if (!campaign)
    {
        return CommandReport::notRun(campaign.error());
    }

    openCampaignMissions(*campaign, options.build, {});
    return campaignReport(*campaign);
}
