#include "stdafx.h"
#include "logistics/MCChooseCampaignModel.h"
#include "logistics/MCCoopHostWindow.h"
#include "logistics/MCCoopPackages.h"
#include "logistics/MCCoopSession.h"
#include "logistics/MCGamesScreen.h"
#include "logistics/MCMainMenuModel.h"
#include "logistics/MCRoomModel.h"
#include "main/MCFanCampaign.h"
#include "ui/MCRmlArt.h"

#include <algorithm>
#include <array>

namespace
{
    /// <summary>1998's campaigns, in CAMPAIGNS' order; the fan campaigns co-op plays come after them (FanEntries).</summary>
    constexpr std::array ReleaseCampaigns = {MCSaves::MCCampaign::Original, MCSaves::MCCampaign::Expansion};

    /// <summary>What the log calls a co-op campaign kept, by its campaign and id, and a new one, by its campaign.</summary>
    constexpr std::string_view KeptLogged = "{}'s co-op campaign {}";
    constexpr std::string_view NewLogged = "a new {} co-op campaign";

    /// <summary>The most players a co-op campaign has, as a room counts them.</summary>
    constexpr auto MostPlayers = static_cast<int32_t>(MCCoopCampaign::MostSeats);

    /// <summary>A campaign's line: its authors and how many missions it has; its authors alone with none counted.</summary>
    std::string LineOf(std::string_view authors, size_t missions)
    {
        return missions > 0 ? std::vformat(MCChooseCampaignModel::LineFormat, std::make_format_args(authors, missions))
                            : std::string(authors);
    }

    /// <summary>The fan campaigns got that co-op plays (MCCoopPackages::Plays), in CAMPAIGNS' order, credited as there.</summary>
    std::vector<MCChooseCampaignEntry> FanEntries()
    {
        std::vector<MCChooseCampaignEntry> entries;

        for (const MCMainMenuModel::MCCampaignEntry& entry : MCMainMenuModel::Campaigns().Campaigns)
        {
            if (entry.Package.has_value() && entry.Stage == MCMainMenuModel::MCPackageStage::Got &&
                MCCoopPackages::Plays(*entry.Package, entry.Campaign == MCSaves::MCCampaign::Expansion))
            {
                entries.push_back(MCChooseCampaignEntry{.Campaign = entry.Campaign,
                                                        .Package = entry.Package,
                                                        .Name = entry.Name,
                                                        .Line = LineOf(entry.Authors, entry.Missions),
                                                        .Authors = entry.PageAuthors});
            }
        }

        return entries;
    }

    /// <summary>Whether <paramref name="at"/> is a place in <paramref name="rows"/>.</summary>
    template <typename Rows> bool Holds(const Rows& rows, int at)
    {
        return at >= 0 && static_cast<size_t>(at) < rows.size();
    }
}

bool MCChooseCampaignModel::Offered(const MCRoomModel& room)
{
    if (!room.Made() || !room.CanChangeTeams() || room.HasMission())
    {
        return false;
    }

    // A launcher's room is as big as its launcher made it, before its players were known: who is in says.
    if (room.Where() == MCRoomModel::MCWhere::Launcher)
    {
        return room.PlayersIn() <= MostPlayers;
    }

    const int32_t most = room.Most();
    return most >= MCHostWindow::FewestPlayers && most <= MostPlayers;
}

std::optional<MCCoopChoice> MCChooseCampaignModel::RoomsChoice()
{
    const MCOptionalRef<MCCoopSession> session = MCCoopSession::Current();

    if (!session.has_value() || !session->get().Hosting || session->get().Campaign.Id.empty())
    {
        return std::nullopt;
    }

    const MCCoopCampaign& campaign = session->get().Campaign;
    return MCCoopChoice{.Campaign = MCCoopRows::CampaignOf(MCCoopCopy{.Planet = campaign.Planet}),
                        .Kept = campaign.Id,
                        .Package = MCFanCampaign::InPlayId()};
}

bool MCChooseCampaignModel::Host(const MCCoopChoice& choice)
{
    const std::string logged = Logged(choice);

    // CHANGE's CHOOSE on the copy the room plays: the room stays as it is, its players in their seats. Once the host has
    // cancelled its mission (the wait for a guest's files, MCRoomModel::CancelMission), the campaign the room holds is at
    // it again, not the copy on disk, which may be an older one.
    if (choice.Kept.has_value() && RoomsChoice() == choice)
    {
        const std::shared_ptr<MCLogistics> logistics = GlobalLog();
        const bool cancelled = logistics != nullptr && !logistics->Room.HasMission();
        SDL_Log("CHOOSE CAMPAIGN: the room plays %s already%s", logged.c_str(), cancelled ? ", its mission again" : "");
        return !cancelled || MCCoopSession::Current()->get().ChooseMission();
    }

    if (!MCCoopSession::HostInRoom(MCSaves::StartFileOf(choice.Campaign), choice.Kept, std::nullopt, choice.Package))
    {
        SDL_Log("CHOOSE CAMPAIGN: %s isn't hosted in the room", logged.c_str());
        return false;
    }

    SDL_Log("CHOOSE CAMPAIGN: the room plays %s", logged.c_str());
    return true;
}

std::string MCChooseCampaignModel::NotHostedText(const MCCoopChoice& choice)
{
    return GlobalLog()->Room.PlayersIn() > MostPlayers
               ? std::string(TooManyText)
               : std::format(MCCoopHostMenu::NotHostedFormat, MCCoopRows::TitleOf(choice.Campaign, choice.Package));
}

void MCChooseCampaignModel::Read(const std::optional<MCCoopChoice>& pick)
{
    MCSaves& saves = MCSaves::Game();
    _Campaigns.clear();

    for (const MCSaves::MCCampaign campaign : ReleaseCampaigns)
    {
        // The release's own data's missions, whichever data plays.
        const size_t missions = saves.MissionsOf(campaign, std::nullopt);
        const std::string_view authors = MCMainMenuModel::ReleaseAuthors;
        _Campaigns.push_back(MCChooseCampaignEntry{.Campaign = campaign,
                                                   .Name = std::string(MCMainMenuModel::TitleOf(campaign)),
                                                   .Line = LineOf(authors, missions),
                                                   .Authors = std::string(authors)});
    }

    std::ranges::move(FanEntries(), std::back_inserter(_Campaigns));
    const MCCoopChoice of = pick.value_or(MCCoopChoice{.Campaign = ReleaseCampaigns.front()});
    const auto picked = std::ranges::find_if(_Campaigns, [&of](const MCChooseCampaignEntry& entry)
                                             { return entry.Campaign == of.Campaign && entry.Package == of.Package; });
    // (One no longer listed, its package gone since: the first.)
    _PickedCampaign = picked != _Campaigns.end() ? static_cast<int>(picked - _Campaigns.begin()) : 0;
    ReadRows(pick.has_value() ? pick->Kept : std::nullopt);
}

auto MCChooseCampaignModel::Picked() const -> MCOptionalRef<const MCChooseCampaignEntry>
{
    if (!Holds(_Campaigns, _PickedCampaign))
    {
        return std::nullopt;
    }

    return _Campaigns[static_cast<size_t>(_PickedCampaign)];
}

void MCChooseCampaignModel::ReadRows(const std::optional<std::string>& kept)
{
    _Copies.clear();
    _Rows.clear();

    if (const MCOptionalRef<const MCChooseCampaignEntry> entry = Picked(); entry.has_value())
    {
        _Copies = MCCoopCampaign::Copies(entry->get().Package);
        _Rows = MCCoopRows::RowsOf(entry->get().Campaign, _Copies, entry->get().Package);
    }

    const auto picked = kept.has_value() ? std::ranges::find(_Rows, kept, &MCCoopRow::Id) : _Rows.end();
    _PickedRow = picked != _Rows.end() ? static_cast<int>(picked - _Rows.begin()) : _Rows.empty() ? -1 : 0;
    ReadScenario();
}

void MCChooseCampaignModel::ReadScenario()
{
    _Scenario.clear();
    _Place.reset();

    const std::optional<MCCoopChoice> choice = Choice();

    if (!choice.has_value())
    {
        return;
    }

    // A copy's next mission, or a new campaign's first (the one its start file opens on).
    const auto copy =
        choice->Kept.has_value() ? std::ranges::find(_Copies, *choice->Kept, &MCCoopCopy::Id) : _Copies.end();
    const MCSaves::MCSave mission = copy != _Copies.end()
                                        ? MCCoopRows::MissionOf(*copy)
                                        : MCSaves::CampaignMission(choice->Campaign, choice->Package, std::nullopt);

    if (!mission.Read)
    {
        SDL_Log("CHOOSE CAMPAIGN: the next mission of %s isn't in its campaign's data", Logged(*choice).c_str());
        return;
    }

    _Scenario = mission.Scenario;
    _Place = std::pair(static_cast<int>(mission.Operation), static_cast<int>(mission.Mission));
}

std::string MCChooseCampaignModel::MapSource() const
{
    const std::optional<MCCoopChoice> choice = Choice();
    return _Scenario.empty() || !choice.has_value() ? std::string() : MCRmlArt::MapSource(_Scenario, choice->Package);
}

std::string MCChooseCampaignModel::Logged(const MCCoopChoice& choice)
{
    const std::string title = MCCoopRows::TitleOf(choice.Campaign, choice.Package);
    return choice.Kept.has_value() ? std::vformat(KeptLogged, std::make_format_args(title, *choice.Kept))
                                   : std::vformat(NewLogged, std::make_format_args(title));
}

std::string MCChooseCampaignModel::Title() const
{
    const MCOptionalRef<const MCChooseCampaignEntry> picked = Picked();
    return picked.has_value() ? picked->get().Name : std::string();
}

std::string MCChooseCampaignModel::Authors() const
{
    const MCOptionalRef<const MCChooseCampaignEntry> picked = Picked();
    return picked.has_value() ? picked->get().Authors : std::string();
}

bool MCChooseCampaignModel::PickCampaign(int at)
{
    if (!Holds(_Campaigns, at) || at == _PickedCampaign)
    {
        return false;
    }

    _PickedCampaign = at;
    ReadRows(std::nullopt);
    return true;
}

bool MCChooseCampaignModel::PickRow(int at)
{
    if (!Holds(_Rows, at) || at == _PickedRow)
    {
        return false;
    }

    _PickedRow = at;
    ReadScenario();
    return true;
}

std::optional<MCCoopChoice> MCChooseCampaignModel::Choice() const
{
    const MCOptionalRef<const MCChooseCampaignEntry> picked = Picked();

    if (!picked.has_value() || !Holds(_Rows, _PickedRow))
    {
        return std::nullopt;
    }

    return MCCoopChoice{.Campaign = picked->get().Campaign,
                        .Kept = _Rows[static_cast<size_t>(_PickedRow)].Id,
                        .Package = picked->get().Package};
}
