#include "stdafx.h"
#include "MapCommandParts.h"
#include "EditorFiles.h"
#include "EditorMap.h"
#include "EditorPath.h"
#include "FinishedMaps.h"
#include "GameFiles.h"
#include "MapDocumentFiles.h"
#include "MapName.h"
#include "MapPack.h"
#include "MapProblems.h"
#include "TileLibrary.h"
#include "platform/MCUtf8Path.h"

#include <algorithm>
#include <array>
#include <format>
#include <system_error>

// The map command's campaigns (mission/MCCampaignSource.h): one's text read and checked with the missions it names, each
// opened in turn as the other verbs open a map. packCommand writes its package.

namespace
{
    constexpr std::string_view CAMPAIGN_SUFFIX = CAMPAIGN_TEXT_SUFFIX;
    constexpr std::string_view MISSIONS_FOLDER = "Data/Missions";
    /// <summary>The game's fan campaigns, each a folder with its description (main/MCFanCampaign.h).</summary>
    constexpr std::string_view CAMPAIGNS_FOLDER = "Campaigns";
    constexpr std::string_view CAMPAIGN_MANIFEST = "campaign.json";
    constexpr std::array<std::string_view, 2> GAMES_CAMPAIGNS = {"MechCommander", "Desperate Measures"};

    std::filesystem::path gameFolder()
    {
        return filePath(EditorDataPath());
    }

    std::filesystem::path campaignPath(std::string_view name)
    {
        return gameFolder() / MISSIONS_FOLDER / (std::string(name) + std::string(CAMPAIGN_SUFFIX));
    }

    /// <summary>The names of the map maker's campaigns, by their texts.</summary>
    std::vector<std::string> campaignNames()
    {
        std::vector<std::string> names;
        std::error_code error;

        for (std::filesystem::directory_iterator entry(gameFolder() / MISSIONS_FOLDER, error);
             !error && entry != std::filesystem::directory_iterator(); entry.increment(error))
        {
            const std::string file = MCFileSystem::ToUtf8(entry->path().filename());

            if (MCMapPackage::Lowered(file).ends_with(CAMPAIGN_SUFFIX))
            {
                names.push_back(file.substr(0, file.size() - CAMPAIGN_SUFFIX.size()));
            }
        }

        return names;
    }

    /// <summary>What CAMPAIGNS calls the campaigns the game has.</summary>
    std::vector<std::string> gamesCampaigns()
    {
        std::vector<std::string> names(GAMES_CAMPAIGNS.begin(), GAMES_CAMPAIGNS.end());
        std::error_code error;

        const auto add = [&names](const MCOrderedJson& json, const char* key)
        {
            if (json.is_object() && json.contains(key) && json[key].is_string())
            {
                names.push_back(json[key].get<std::string>());
            }
        };

        for (std::filesystem::directory_iterator entry(gameFolder() / CAMPAIGNS_FOLDER, error);
             !error && entry != std::filesystem::directory_iterator(); entry.increment(error))
        {
            const std::vector<uint8_t> bytes =
                MCMapPackage::BytesOf(entry->path() / CAMPAIGN_MANIFEST).value_or(std::vector<uint8_t>());
            const MCOrderedJson json = MCOrderedJson::parse(bytes, nullptr, false);
            add(json, "name");
            add(json, "title");

            if (json.is_object() && json.contains("campaigns") && json["campaigns"].is_array())
            {
                std::ranges::for_each(json["campaigns"], [&add](const MCOrderedJson& one) { add(one, "name"); });
            }
        }

        return names;
    }

    /// <summary>Why a campaign's files can't be called <paramref name="name"/>, a sentence; nothing when they can.</summary>
    std::optional<std::string> whyNotCampaignName(const std::string& name)
    {
        if (!MCMapPackage::IsFileName(name))
        {
            return std::format(
                "A campaign's text is called with the letters a to z, 0 to 9, _ and - alone, and {}{} isn't.", name,
                CAMPAIGN_SUFFIX);
        }

        const CString map = EditorDataPath() + "\\Data\\Terrain\\" + name.c_str() + ".fit";
        std::error_code error;

        if (isGamesMap(GameFiles(EditorDataPath() + "\\"), name) || std::filesystem::exists(filePath(map), error))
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

    /// <summary>Whether the map open is on Cermak's ground, Desperate Measures'.</summary>
    bool isOnCermak()
    {
        return tileSetStringOffset == GTILES_OFFSET;
    }

    /// <summary>
    /// Opens mission <paramref name="name"/> of <paramref name="campaign"/>, built first with <paramref name="build"/> when
    /// it isn't as its text says.
    /// </summary>
    /// <returns>Why the campaign can't have it, a sentence.</returns>
    CommandResult<std::unique_ptr<CommandMap>> openMission(CommandCampaign& campaign, const std::string& name,
                                                           bool build)
    {
        CommandResult<std::unique_ptr<CommandMap>> open = openCommandMap(name, true);

        if (!open)
        {
            return open;
        }

        if (!(*open)->own || !isSameName((*open)->name, name))
        {
            return std::unexpected(
                std::format("{} isn't a mission of your own. Make a copy to put in a campaign: --map new "
                            "NAME --from {}",
                            name, name));
        }

        if ((*open)->map().isMatchMap())
        {
            return std::unexpected(std::format("{} is a match map, and a campaign has single-player missions", name));
        }

        if (!MCMapPackage::IsFileName(name))
        {
            return std::unexpected(std::format("save {} under another name first: a campaign's mission has a short "
                                               "name, of the letters a to z, 0 to 9, _ and - alone",
                                               name));
        }

        // It may be built as its text says, and a script of a unit's gone since.
        if (const std::vector<MCUnscriptedUnit> units = unscriptedUnits((*open)->map()); !units.empty())
        {
            return std::unexpected(std::format("a unit of {} runs the script \"{}\", {}", name, units.front().Script,
                                               units.front().IsMisnamed ? "a name no script can have"
                                                                        : "which isn't in Data/Missions/Warriors"));
        }

        const std::optional<std::string> why = whyMapNotBuilt((*open)->document.database, name.c_str());

        if (!why.has_value())
        {
            return open;
        }

        if (!build)
        {
            campaign.notBuilt = why;
            return std::unexpected(
                std::format("{} --map campaign {} --build builds every mission that needs it.", *why, campaign.name));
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
        return openCommandMap(name, true);
    }

    /// <summary>What there is to say of the missions after the first: their own force and shop aren't used.</summary>
    std::string leftOutNote(const std::vector<std::string>& missions, const std::vector<std::string>& later)
    {
        return std::format("The campaign starts with {}'s force and shop. Those of {} aren't used.", missions.front(),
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

    const std::optional<std::vector<uint8_t>> bytes = MCMapPackage::BytesOf(campaignPath(name));

    if (!bytes.has_value())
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

    MCCampaignReading reading = MCReadCampaign({reinterpret_cast<const char*>(bytes->data()), bytes->size()});
    campaign.source = std::move(reading.Campaign);
    campaign.mistakes = std::move(reading.Mistakes);
    campaign.missionPlaces = std::move(reading.MissionPlaces);

    if (const std::vector<std::string> taken = gamesCampaigns(); std::ranges::any_of(
            taken, [&campaign](const std::string& other) { return isSameName(other, campaign.source.Name); }))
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
    const std::vector<std::string> missions = MCCampaignMissions(campaign.source.Operations);
    std::vector<std::string> withForce;
    std::vector<std::string> elsewhere;
    std::vector<std::string> unweighed;

    for (size_t i = 0; i < missions.size(); i++)
    {
        const auto mistaken = [&](const std::string& what)
        { campaign.mistakes.push_back({.At = campaign.missionPlaces[i], .What = what}); };

        const CommandResult<std::unique_ptr<CommandMap>> open = openMission(campaign, missions[i], build);

        if (!open)
        {
            mistaken(open.error());
            continue;
        }

        const auto& map = static_cast<const SingleMap&>((*open)->map());

        if (map.settings().playerForceLimit == MCMissionTeam().DropWeight)
        {
            unweighed.push_back(missions[i]);
        }

        if (i == 0)
        {
            campaign.expansion = keptExpansion(campaign.name.c_str()).value_or(isOnCermak());
        }
        else if (map.force != MCMissionForce() || map.shop != MCMissionShop())
        {
            withForce.push_back(missions[i]);
        }

        if (isOnCermak() != campaign.expansion)
        {
            elsewhere.push_back(missions[i]);
        }

        if (const CommandResult<void> visited = visit ? visit(**open, i == 0) : CommandResult<void>(); !visited)
        {
            mistaken(visited.error());
        }
    }

    if (!withForce.empty())
    {
        campaign.notes.push_back(leftOutNote(missions, withForce));
    }

    if (!unweighed.empty())
    {
        campaign.notes.push_back(dropWeightNote(unweighed));
    }

    if (!elsewhere.empty())
    {
        campaign.notes.push_back(otherGroundNote(missions.front(), elsewhere));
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
