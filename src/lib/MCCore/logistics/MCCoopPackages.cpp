#include "stdafx.h"
#include "logistics/MCCoopPackages.h"
#include "lib/MCReleaseData.h"
#include "logistics/MCCoopSession.h"
#include "logistics/MCMainMenuModel.h"
#include "main/MCFanCampaign.h"
#include "main/MCUpdater.h"
#include "mission/MCMission.h"
#include "mission/MCScenario.h"
#include "platform/MCFileSystem.h"

// xxHash (lib/xxHash-0.8.4, header-only), as the other users of it include it.
#define XXH_INLINE_ALL
#include "xxhash.h"

#include <algorithm>
#include <array>

namespace
{
    /// <summary>A fan campaign co-op plays: its package and the slot it fills.</summary>
    struct MCChecked
    {
        std::string_view Id;
        bool Expansion = false;
    };

    /// <summary>
    /// The fan campaigns co-op plays, by package: every mission of each played in co-op beside single player
    /// (CoopTests.cpp's --coop-sweep, with --coop-sweep-package). Here, not in the packages' campaign.json: that file is
    /// one of the package's own, which players have already, and what's checked is this program's co-op with it.
    /// </summary>
    constexpr std::array Checked = {
        MCChecked{.Id = "dh42"},
        MCChecked{.Id = "dh42", .Expansion = true},
        MCChecked{.Id = "exodus-turncoat"},
        MCChecked{.Id = "exodus-turncoat", .Expansion = true},
        MCChecked{.Id = "lostech"},
        MCChecked{.Id = "lostech", .Expansion = true},
        MCChecked{.Id = "lostech-prometheus"},
        MCChecked{.Id = "lostech-prometheus", .Expansion = true},
        MCChecked{.Id = "prometheus"},
        MCChecked{.Id = "repulse"},
        MCChecked{.Id = "xenocide-bengal"},
        MCChecked{.Id = "xenocide-bengal", .Expansion = true},
        MCChecked{.Id = "xray-dsc"},
        MCChecked{.Id = "xray-dsc", .Expansion = true},
    };

    /// <summary>What a player whose game hasn't the room's package, or has other files of it, is told.</summary>
    constexpr std::string_view NotGotFormat = "Get {} in CAMPAIGNS to join this game.";
    constexpr std::string_view OtherFilesFormat = "This game plays another version of {}. Update both games to join.";

    /// <summary>The package laid for a co-op room (MCCoopPackages::Lay); none otherwise.</summary>
    std::optional<std::string>& Laid()
    {
        static std::optional<std::string> laid;
        return laid;
    }

    std::vector<MCFanCampaign::MCPackage> InstalledNow()
    {
        return MCFanCampaign::Installed(MCFileSystem::GameRoot());
    }

    /// <summary>
    /// <paramref name="package"/> as co-op's games name it, with those of <paramref name="installed"/> it sits on; none
    /// when one of them doesn't list its files.
    /// </summary>
    std::optional<MCCoopPackage> NamedOf(const MCFanCampaign::MCPackage& package,
                                         const std::vector<MCFanCampaign::MCPackage>& installed)
    {
        std::vector<std::string> ids = {package.Id};
        std::ranges::copy(package.Over, std::back_inserter(ids));
        std::string text;

        for (const std::string& id : ids)
        {
            const auto part = std::ranges::find(installed, id, &MCFanCampaign::MCPackage::Id);

            if (part == installed.end() || !part->PlayedFiles.has_value())
            {
                return std::nullopt;
            }

            text += std::format("{} {:016x}\n", id, *part->PlayedFiles);
        }

        return MCCoopPackage{.Id = package.Id, .Key = static_cast<uint32_t>(XXH3_64bits(text.data(), text.size()))};
    }

    /// <summary>
    /// The packages this game knows, by id and name: those in the game folder, then the release's others, got or not (the
    /// updater's list).
    /// </summary>
    std::vector<std::pair<std::string, std::string>> Titles()
    {
        std::vector<std::pair<std::string, std::string>> titles;

        for (const MCFanCampaign::MCPackage& package : InstalledNow())
        {
            titles.emplace_back(package.Id, package.Title);
        }

        for (const MCUpdater::MCCampaignPackage& package : MCMainMenuModel::OfferedPackages())
        {
            if (!std::ranges::contains(titles, package.Id, &std::pair<std::string, std::string>::first))
            {
                titles.emplace_back(package.Id, MCFanCampaign::TitleOf(package.Name, package.Version));
            }
        }

        return titles;
    }

    /// <summary>What a player is told of the room's package <paramref name="title"/>, whether their game has it (<paramref name="got"/>).</summary>
    std::string LackingText(std::string_view title, bool got)
    {
        return std::vformat(got ? OtherFilesFormat : NotGotFormat, std::make_format_args(title));
    }

    bool SameTitle(std::string_view a, std::string_view b)
    {
        return std::ranges::equal(a, b,
                                  [](unsigned char x, unsigned char y) { return std::tolower(x) == std::tolower(y); });
    }
}

bool MCCoopPackages::Plays(std::string_view id, bool expansion)
{
    return !MCFanCampaign::IsAdded(id) &&
           std::ranges::any_of(Checked, [&](const MCChecked& checked)
                               { return checked.Id == id && checked.Expansion == expansion; });
}

auto MCCoopPackages::Named(std::string_view id) -> std::optional<MCCoopPackage>
{
    const std::vector<MCFanCampaign::MCPackage> installed = InstalledNow();
    const auto found = std::ranges::find(installed, id, &MCFanCampaign::MCPackage::Id);
    return found != installed.end() ? NamedOf(*found, installed) : std::nullopt;
}

auto MCCoopPackages::InPlay() -> std::optional<MCCoopPackage>
{
    // Asked every frame of a room (its seat table), and the same until the data change again (its files don't change
    // while they play: MCFanCampaign::Change refuses a package the updater is changing).
    static std::optional<std::pair<uint32_t, std::optional<MCCoopPackage>>> known;
    const uint32_t switches = MCReleaseData::Switches();

    if (!known.has_value() || known->first != switches)
    {
        const std::optional<std::string> id = MCFanCampaign::InPlayId();
        known.emplace(switches, id.has_value() ? Named(*id) : std::nullopt);
    }

    return known->second;
}

auto MCCoopPackages::Keys() -> std::vector<uint32_t>
{
    std::vector<uint32_t> keys;
    const std::vector<MCFanCampaign::MCPackage> installed = InstalledNow();

    for (const MCFanCampaign::MCPackage& package : installed)
    {
        if (!Plays(package.Id, false) && !Plays(package.Id, true))
        {
            continue;
        }

        if (const std::optional<MCCoopPackage> named = NamedOf(package, installed);
            named.has_value() && keys.size() < MostSaid)
        {
            keys.push_back(named->Key);
        }
    }

    return keys;
}

std::string MCCoopPackages::TitleOf(std::string_view id)
{
    const std::vector<std::pair<std::string, std::string>> titles = Titles();
    const auto found = std::ranges::find(titles, id, &std::pair<std::string, std::string>::first);
    return found != titles.end() ? found->second : std::string(id);
}

std::string MCCoopPackages::CampaignNameOf(std::string_view id, bool expansion)
{
    const std::vector<MCFanCampaign::MCPackage> installed = InstalledNow();

    if (const auto found = std::ranges::find(installed, id, &MCFanCampaign::MCPackage::Id); found != installed.end())
    {
        const MCFanCampaign::MCCampaign* campaign = found->CampaignIn(expansion);
        return campaign != nullptr ? campaign->Name : found->Title;
    }

    const std::string_view slot = expansion ? MCFanCampaign::ExpansionSlot : MCFanCampaign::OriginalSlot;

    for (const MCUpdater::MCCampaignPackage& package : MCMainMenuModel::OfferedPackages())
    {
        if (package.Id != id)
        {
            continue;
        }

        if (const auto campaign = std::ranges::find(package.Campaigns, slot, &MCContentList::MCCampaignFacts::Slot);
            campaign != package.Campaigns.end())
        {
            return campaign->Name;
        }
    }

    return TitleOf(id);
}

uint8_t MCCoopPackages::ListedAs(std::string_view id)
{
    const auto listed = static_cast<uint8_t>(XXH3_64bits(id.data(), id.size()));
    return std::max<uint8_t>(listed, 1);
}

auto MCCoopPackages::ListedBy(uint8_t listed) -> std::optional<std::string>
{
    for (auto& [id, title] : Titles())
    {
        if (ListedAs(id) == listed)
        {
            return std::move(id);
        }
    }

    return std::nullopt;
}

auto MCCoopPackages::Lacking(const MCCoopPackage& package) -> std::optional<std::string>
{
    const std::optional<MCCoopPackage> here = Named(package.Id);

    if (here == package)
    {
        return std::nullopt;
    }

    return LackingText(TitleOf(package.Id), here.has_value());
}

auto MCCoopPackages::LackingNamed(std::string_view title) -> std::optional<std::string>
{
    for (const auto& [id, known] : Titles())
    {
        if (SameTitle(known, title))
        {
            return LackingText(known, Named(id).has_value());
        }
    }

    return std::nullopt;
}

bool MCCoopPackages::InUse()
{
    const std::shared_ptr<MCMission> mission = Mission();
    const MCOptionalRef<MCCoopSession> session = MCCoopSession::Current();
    return (mission != nullptr && mission->State == MCMissionState::Scenario && Scenario() != nullptr) ||
           (session.has_value() && session->get().OwnSeatIn.has_value());
}

bool MCCoopPackages::Lay(const std::optional<std::string>& id, MCOptionalRef<std::string> why)
{
    if (!id.has_value())
    {
        TakeOff();
        return !MCFanCampaign::InPlayId().has_value();
    }

    if (MCFanCampaign::InPlayId() == id)
    {
        Laid() = id;
        return true;
    }

    if (InUse() || !MCFanCampaign::Change(id, why))
    {
        SDL_Log("Co-op: the room's campaign %s isn't laid over the game's data", id->c_str());
        return false;
    }

    // In place: the room draws the new data's pictures from its next frame.
    MCFanCampaign::Shown();
    Laid() = id;
    return true;
}

void MCCoopPackages::TakeOff()
{
    // (Data in use stay; the games, or the main menu, take them off once the mission is over, and a planning's seat is
    // given back before its campaign goes: MCCoopSession::LetGo.)
    if (!Laid().has_value() || InUse())
    {
        return;
    }

    if (const std::optional<std::string> laid = std::exchange(Laid(), std::nullopt); MCFanCampaign::InPlayId() != laid)
    {
        return;
    }

    if (MCFanCampaign::Change(std::nullopt))
    {
        MCFanCampaign::Shown();
    }
}
