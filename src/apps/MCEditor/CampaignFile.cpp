#include "stdafx.h"
#include "CampaignFile.h"
#include "EditorFiles.h"
#include "EditorPath.h"
#include "FinishedMaps.h"
#include "GameFiles.h"
#include "MapName.h"
#include "lib/MCJsonText.h"
#include "logistics/MCMapPackage.h"
#include "platform/MCUtf8Path.h"

#include <algorithm>
#include <array>
#include <filesystem>
#include <format>
#include <system_error>

namespace
{
    constexpr std::string_view SUFFIX = CAMPAIGN_TEXT_SUFFIX;
    constexpr std::string_view MISSIONS_FOLDER = "Data/Missions";
    /// <summary>The game's fan campaigns, each a folder with its description (main/MCFanCampaign.h).</summary>
    constexpr std::string_view CAMPAIGNS_FOLDER = "Campaigns";
    constexpr std::string_view CAMPAIGN_MANIFEST = "campaign.json";
    constexpr std::array<std::string_view, 2> GAMES_CAMPAIGNS = {"MechCommander", "Desperate Measures"};
    /// <summary>The files' name of a campaign whose title has no letter for one.</summary>
    constexpr std::string_view NAMELESS = "mycampaign";
    /// <summary>What stands in a files' name for what it can't have.</summary>
    constexpr char NAME_GAP = '_';

    std::filesystem::path gameFolder()
    {
        return filePath(EditorDataPath());
    }

    /// <summary>The letters and numbers of <paramref name="title"/> as a files' name can have them, a gap between words.</summary>
    std::string nameOfTitle(std::string_view title)
    {
        std::string name;

        for (const char letter : MCMapPackage::Lowered(title))
        {
            if (letter != NAME_GAP && isCampaignFileName(std::string(1, letter)))
            {
                name += letter;
            }
            else if (!name.empty() && name.back() != NAME_GAP)
            {
                name += NAME_GAP;
            }
        }

        // As short as a map's, so that it reads well where the two are listed.
        name.resize((std::min)(name.size(), static_cast<size_t>(MAP_NAME_LIMIT)));
        name.resize(name.find_last_not_of(NAME_GAP) + 1);
        return name.empty() ? std::string(NAMELESS) : name;
    }
}

CString campaignPath(const std::string& name)
{
    return EditorDataPath() + "\\Data\\Missions\\" + name.c_str() + CAMPAIGN_TEXT_SUFFIX;
}

std::vector<std::string> campaignNames()
{
    std::vector<std::string> names;
    std::error_code error;

    for (std::filesystem::directory_iterator entry(gameFolder() / MISSIONS_FOLDER, error);
         !error && entry != std::filesystem::directory_iterator(); entry.increment(error))
    {
        const std::string file = MCFileSystem::ToUtf8(entry->path().filename());

        if (MCMapPackage::Lowered(file).ends_with(SUFFIX))
        {
            names.push_back(file.substr(0, file.size() - SUFFIX.size()));
        }
    }

    return names;
}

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

bool isOneOfTitles(const std::vector<std::string>& titles, const std::string& title)
{
    return std::ranges::any_of(titles, [&title](const std::string& other)
                               { return _stricmp(other.c_str(), title.c_str()) == 0; });
}

bool isCampaignFileName(const std::string& name)
{
    return MCMapPackage::IsFileName(name);
}

bool isMapsName(const std::string& name)
{
    const CString map = EditorDataPath() + "\\Data\\Terrain\\" + name.c_str() + ".fit";
    std::error_code error;
    return isGamesMap(GameFiles(EditorDataPath() + "\\"), name) || std::filesystem::exists(filePath(map), error);
}

std::optional<std::string> readCampaignText(const std::string& name)
{
    const std::optional<std::vector<uint8_t>> bytes = FileBytes(campaignPath(name));
    return bytes.has_value() ? std::optional(std::string(bytes->begin(), bytes->end())) : std::nullopt;
}

bool writeCampaignText(const std::string& name, std::string_view text)
{
    return ReplaceFileBytes(campaignPath(name), {reinterpret_cast<const uint8_t*>(text.data()), text.size()});
}

std::string newCampaignName(std::string_view title)
{
    const std::string name = nameOfTitle(title);
    std::string free = name;

    for (int32_t number = 2; isGameMapName(free.c_str()) || isMapsName(free) || isCampaignName(free.c_str()); number++)
    {
        free = std::format("{}{}", name, number);
    }

    return free;
}
