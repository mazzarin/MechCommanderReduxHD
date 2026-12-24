#include "stdafx.h"
#include "logistics/MCChooseCampaignModel.h"
#include "logistics/MCCoopHostWindow.h"
#include "logistics/MCCoopSession.h"
#include "logistics/MCGamesScreen.h"
#include "logistics/MCMainMenuModel.h"
#include "logistics/MCRoomModel.h"

#include <algorithm>
#include <array>

namespace
{
    /// <summary>1998's campaigns, in CAMPAIGNS' order: the only ones co-op plays (no fan campaign has been checked for it).</summary>
    constexpr std::array ReleaseCampaigns = {MCSaves::MCCampaign::Original, MCSaves::MCCampaign::Expansion};

    /// <summary>What the log calls a co-op campaign kept, by its campaign and id, and a new one, by its campaign.</summary>
    constexpr std::string_view KeptLogged = "{}'s co-op campaign {}";
    constexpr std::string_view NewLogged = "a new {} co-op campaign";

    /// <summary>The most players a co-op campaign has, as a room counts them.</summary>
    constexpr auto MostPlayers = static_cast<int32_t>(MCCoopCampaign::MostSeats);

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
    return MCCoopChoice{.Campaign = MCCoopRows::CampaignOf(MCCoopCopy{.Planet = campaign.Planet}), .Kept = campaign.Id};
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

    if (!MCCoopSession::HostInRoom(MCSaves::StartFileOf(choice.Campaign), choice.Kept))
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
               : std::format(MCCoopHostMenu::NotHostedFormat, MCMainMenuModel::TitleOf(choice.Campaign));
}

void MCChooseCampaignModel::Read(const std::optional<MCCoopChoice>& pick)
{
    MCSaves& saves = MCSaves::Game();
    _Copies = MCCoopCampaign::Copies();
    _Campaigns.clear();

    for (const MCSaves::MCCampaign campaign : ReleaseCampaigns)
    {
        // The release's own data's missions, whichever data plays.
        const size_t missions = saves.MissionsOf(campaign, std::nullopt);
        const std::string_view authors = MCMainMenuModel::ReleaseAuthors;
        _Campaigns.push_back(MCChooseCampaignEntry{
            .Campaign = campaign,
            .Name = std::string(MCMainMenuModel::TitleOf(campaign)),
            .Line = missions > 0 ? std::vformat(LineFormat, std::make_format_args(authors, missions))
                                 : std::string(authors)});
    }

    const MCSaves::MCCampaign campaign = pick.has_value() ? pick->Campaign : ReleaseCampaigns.front();
    const auto picked = std::ranges::find(_Campaigns, campaign, &MCChooseCampaignEntry::Campaign);
    _PickedCampaign = static_cast<int>(picked - _Campaigns.begin());
    ReadRows(pick.has_value() ? pick->Kept : std::nullopt);
}

void MCChooseCampaignModel::ReadRows(const std::optional<std::string>& kept)
{
    _Rows = Holds(_Campaigns, _PickedCampaign)
                ? MCCoopRows::RowsOf(_Campaigns[static_cast<size_t>(_PickedCampaign)].Campaign, _Copies)
                : std::vector<MCCoopRow>();
    const auto picked = kept.has_value() ? std::ranges::find(_Rows, kept, &MCCoopRow::Id) : _Rows.end();
    _PickedRow = picked != _Rows.end() ? static_cast<int>(picked - _Rows.begin()) : _Rows.empty() ? -1 : 0;
    ReadScenario();
}

void MCChooseCampaignModel::ReadScenario()
{
    _Scenario.clear();
    _Place.reset();

    if (!Holds(_Campaigns, _PickedCampaign) || !Holds(_Rows, _PickedRow))
    {
        return;
    }

    // A copy's next mission, or a new campaign's first (the one its start file opens on).
    const MCSaves::MCCampaign campaign = _Campaigns[static_cast<size_t>(_PickedCampaign)].Campaign;
    const std::optional<std::string>& id = _Rows[static_cast<size_t>(_PickedRow)].Id;
    const auto copy = id.has_value() ? std::ranges::find(_Copies, *id, &MCCoopCopy::Id) : _Copies.end();
    const MCSaves::MCSave mission = MCSaves::ReleaseMission(
        campaign, copy != _Copies.end() ? std::optional(copy->Mission) : std::optional<int32_t>(std::nullopt));

    if (!mission.Read)
    {
        SDL_Log("CHOOSE CAMPAIGN: the next mission of %s isn't in its campaign's data",
                Logged(MCCoopChoice{.Campaign = campaign, .Kept = id}).c_str());
        return;
    }

    _Scenario = mission.Scenario;
    _Place = std::pair(static_cast<int>(mission.Operation), static_cast<int>(mission.Mission));
}

std::string MCChooseCampaignModel::Logged(const MCCoopChoice& choice)
{
    const std::string_view title = MCMainMenuModel::TitleOf(choice.Campaign);
    return choice.Kept.has_value() ? std::vformat(KeptLogged, std::make_format_args(title, *choice.Kept))
                                   : std::vformat(NewLogged, std::make_format_args(title));
}

std::string MCChooseCampaignModel::Title() const
{
    return Holds(_Campaigns, _PickedCampaign) ? _Campaigns[static_cast<size_t>(_PickedCampaign)].Name : std::string();
}

std::string MCChooseCampaignModel::Authors() const
{
    return Holds(_Campaigns, _PickedCampaign) ? std::string(MCMainMenuModel::ReleaseAuthors) : std::string();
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
    if (!Holds(_Campaigns, _PickedCampaign) || !Holds(_Rows, _PickedRow))
    {
        return std::nullopt;
    }

    return MCCoopChoice{.Campaign = _Campaigns[static_cast<size_t>(_PickedCampaign)].Campaign,
                        .Kept = _Rows[static_cast<size_t>(_PickedRow)].Id};
}
