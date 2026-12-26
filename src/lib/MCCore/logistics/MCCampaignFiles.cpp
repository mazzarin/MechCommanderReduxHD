// Plain C++, built without the precompiled header (MCCore.vcxproj, src/mac's MC_CORE_NO_PCH): the map editor builds it
// too (MCEditor.vcxproj).

#include "logistics/MCCampaignFiles.h"

#include "lib/MCJsonText.h"
#include "platform/MCWindows1252.h"

#include <array>
#include <cstddef>
#include <format>

using MCMapPackage::MCCampaignFacts;
using MCMapPackage::MCList;

namespace
{
    constexpr std::string_view ManifestPath = "campaign.json";
    // MechCommander's names and Desperate Measures': the game goes by the start file's planet, so each has the same.
    constexpr std::array<std::string_view, 2> MasterPaths = {"data/missions/mechcmdr1.fit",
                                                             "data/missions/xmechcmdr1.fit"};
    constexpr std::array<std::string_view, 2> ShopPaths = {"data/missions/purchase.fit", "data/missions/xpur.fit"};
    constexpr std::array<std::string_view, 2> SaveStarts = {"data/savegame/start0.pkk", "data/savegame/xstart0.pkk"};
    constexpr std::array<std::string_view, 2> Slots = {"original", "expansion"};

    // A game's states (MCMissionState), as 1998's campaign files name them: the start, its first mission, the others.
    constexpr int32_t StartsState = 0;
    constexpr int32_t FirstMissionState = 3;
    constexpr int32_t MissionState = 11;
    constexpr int32_t AfterStartState = 10;
    constexpr int32_t AfterMissionState = 16;

    std::string SegmentText(size_t segment, int32_t state, int32_t next, int32_t movie, size_t mission)
    {
        return std::format(
            "[GameSegment{}]\r\nul GameState = {}\r\nul NextGameState = {}\r\nul NextGameSegment = {}\r\n"
            "ul SmackerMovieId = {}\r\nul ScenarioId = {}\r\n\r\n",
            segment, state, next, segment + 1, movie, mission);
    }

    /// <summary>The campaign's missions and operations, as 1998's mechcmdr1.fit has its own.</summary>
    std::string MasterText(const MCCampaignFacts& campaign)
    {
        const std::vector<std::string> missions = MCCampaignMissions(campaign.Operations);
        // It has no movies of its own: the two after the last mission aren't there, and the game goes on past them.
        std::string text = "FITini\r\n\r\n[HeapInfo]\r\nul heapSize = 8192\r\n\r\n[Movies]\r\nul numMovies = 5\r\n"
                           "st movie0 = \"logos1\"\r\nst movie1 = \"opening\"\r\nst movie2 = \"credits\"\r\n"
                           "st movie3 = \"none\"\r\nst movie4 = \"none\"\r\n\r\n";
        text += std::format("[Scenarios]\r\nul numScenarios = {}\r\nul LastScenario = {}\r\n", missions.size(),
                            missions.size() - 1);

        for (size_t i = 0; i < missions.size(); i++)
        {
            text += std::format("st Scenario{} = \"{}\"\r\n", i, missions[i]);
        }

        text += "\r\n[OpInfo]\r\n";
        size_t scenario = 0;

        for (size_t operation = 0; operation < campaign.Operations.size(); operation++)
        {
            const MCCampaignOperation& played = campaign.Operations[operation];
            // Checked as it was read (MCCampaignLineMistake): the game's letters, and no quotes in it.
            const std::string name = MCWindows1252::BytesOf(played.Name).value_or(std::string());

            for (size_t mission = 0; mission < played.Missions.size(); mission++, scenario++)
            {
                text += std::format("l Scenario{0}Operation = {1}\r\nl Scenario{0}Mission = {2}\r\n", scenario,
                                    operation + 1, mission + 1);

                if (!name.empty())
                {
                    text += std::format("st Scenario{}OperationName = \"{}\"\r\n", scenario, name);
                }
            }
        }

        text += "\r\n" + SegmentText(0, StartsState, AfterStartState, 0, 0);

        for (size_t i = 0; i < missions.size(); i++)
        {
            text += SegmentText(i + 1, i == 0 ? FirstMissionState : MissionState, AfterMissionState, -1, i);
        }

        return text + "FITend\r\n";
    }

    /// <summary>
    /// The shop's costs, 1998's, the same in its campaigns' and its single-player missions' purchase files. Each mission's
    /// own changes to the shop are this file's, which has none.
    /// </summary>
    std::string ShopText(const MCCampaignFacts& campaign)
    {
        std::string text =
            std::format("FITini\r\n\r\n[Header]\r\nl NumCampaignMissions = {}\r\nst MultiplayerFile = \"\"\r\n"
                        "l NumGifts = 0\r\nl NumMechs = 0\r\nl NumVehicles = 0\r\nl NumComponants = 0\r\n"
                        "l NumWarriors = 0\r\n\r\n[PurchaseCosts]\r\nl Armor = 40\r\nl Internal = 50\r\n"
                        "l Engine = 750\r\nf clan = 4.0\r\n\r\n[PilotCosts]\r\nl Green = 3200\r\nl Regular = 5000\r\n"
                        "l Veteran = 7200\r\nl Elite = 9800\r\n\r\n",
                        MCCampaignMissions(campaign.Operations).size());
        size_t scenario = 0;

        for (size_t operation = 0; operation < campaign.Operations.size(); operation++)
        {
            for (size_t mission = 0; mission < campaign.Operations[operation].Missions.size(); mission++, scenario++)
            {
                text += std::format("[Mission{}]\r\nst PurchaseFile = \"purchase\"\r\nl Operation = {}\r\n\r\n",
                                    scenario, operation + 1);
            }
        }

        return text + "FITend\r\n";
    }

    /// <summary>The campaign as the game's fan campaigns are described (MCFanCampaign reads it).</summary>
    std::string ManifestText(const MCList& list)
    {
        const MCMapPackage::MCFacts& facts = list.Facts;
        uint64_t bytes = 0;

        for (const MCMapPackage::MCListedFile& file : list.Files)
        {
            bytes += file.Bytes;
        }

        MCOrderedJson campaign = {{"slot", Slots[facts.Campaign.Expansion ? 1 : 0]},
                                  {"name", facts.Name},
                                  {"authors", facts.Authors},
                                  {"credit", MCMapPackage::AuthorsOf(facts)},
                                  {"missions", MCCampaignMissions(facts.Campaign.Operations).size()},
                                  {"summary", facts.Campaign.Summary}};
        const MCOrderedJson json = {{"format", 1},
                                    {"id", facts.Id},
                                    {"version", facts.Version},
                                    {"name", facts.Name},
                                    {"title", facts.Name},
                                    {"made", facts.Made},
                                    {"campaigns", MCOrderedJson::array({std::move(campaign)})},
                                    {"bytes", bytes}};
        return json.dump(1, ' ', false, MCOrderedJson::error_handler_t::replace) + "\n";
    }
}

std::vector<MCCampaignFiles::MCTextFile> MCCampaignFiles::MadeOf(const MCList& list)
{
    std::vector<MCTextFile> files = {{.Path = ManifestPath, .Text = ManifestText(list)}};
    const std::string master = MasterText(list.Facts.Campaign);
    const std::string shop = ShopText(list.Facts.Campaign);

    for (size_t slot = 0; slot < Slots.size(); slot++)
    {
        files.push_back({.Path = MasterPaths[slot], .Text = master});
        files.push_back({.Path = ShopPaths[slot], .Text = shop});
    }

    return files;
}

std::span<const std::string_view> MCCampaignFiles::StartPaths()
{
    return SaveStarts;
}
