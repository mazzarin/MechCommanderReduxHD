#include "stdafx.h"
#include "CampaignFile.h"
#include "EditorFiles.h"
#include "EditorPath.h"
#include "FinishedMaps.h"
#include "GameFiles.h"
#include "MapName.h"
#include "lib/MCJsonText.h"
#include "logistics/MCMapPackage.h"
#include "main/MCGamePaths.h"
#include "platform/MCSafePath.h"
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
    constexpr char DASH = '-';
    /// <summary>What the map command takes for an option (MapCommand.cpp), and not for a campaign or a mission.</summary>
    constexpr std::string_view OPTION_START = "--";
    /// <summary>The number after the name of the second campaign with that name.</summary>
    constexpr int32_t SECOND = 2;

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
            const bool isStartDash = letter == DASH && name.empty();

            if (letter != NAME_GAP && !isStartDash && MCMapPackage::IsFileName(std::string_view(&letter, 1)))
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

std::optional<std::string> whyNotCampaignFileName(const std::string& name)
{
    if (!MCMapPackage::IsFileName(name))
    {
        return "Use a short name with only the letters a to z, the numbers 0 to 9, _ and -.";
    }

    if (name.starts_with(OPTION_START))
    {
        return std::format("A name cannot start with {}.", OPTION_START);
    }

    // With those letters alone, all that's wrong with a file's name is that it's a device's, as "aux".
    return MCSafePath::Problem(name).empty() ? std::nullopt : std::optional("Windows does not permit this name.");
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
    const CString path = campaignPath(name);
    // Not every system keeps a read-only file from another that takes its place.
    return !FirstUnwritable({{.path = path, .how = EditorFileWrite::Replaced}}).has_value() &&
           ReplaceFileBytes(path, {reinterpret_cast<const uint8_t*>(text.data()), text.size()});
}

std::string newCampaignName(std::string_view title)
{
    const std::string name = nameOfTitle(title);
    // "start" is one of the game's own files with any number after it.
    const std::string numbered = IsCampaignStateFile(std::format("{}{}", name, SECOND)) ? name + NAME_GAP : name;
    std::string free = name;

    for (int32_t number = SECOND; whyNotCampaignFileName(free).has_value() || isGameMapName(free.c_str()) ||
                                  isMapsName(free) || isCampaignName(free.c_str());
         number++)
    {
        free = std::format("{}{}", numbered, number);
    }

    return free;
}
