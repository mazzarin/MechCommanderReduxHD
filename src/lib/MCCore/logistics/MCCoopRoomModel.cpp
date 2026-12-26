#include "stdafx.h"
#include "logistics/MCCoopRoomModel.h"
#include "logistics/MCBriefingText.h"
#include "logistics/MCChatView.h"
#include "logistics/MCCoopRoom.h"
#include "logistics/MCCoopRows.h"
#include "logistics/MCCoopSession.h"
#include "logistics/MCLogChat.h"
#include "logistics/MCMainMenuModel.h"
#include "logistics/MCMissionNames.h"
#include "logistics/MCSaves.h"
#include "logistics/MCSmuti.h"
#include "main/MCFanCampaign.h"
#include "main/MCLogistics.h"
#include "network/MCMultiPlayer.h"

#include <algorithm>
#include <array>

namespace
{
    /// <summary>A seat's company: its 'Mechs, MechWarriors and resource points (the room draws them in capitals).</summary>
    constexpr std::string_view FactsFormat = "{} · {} · {} RP";
    constexpr std::string_view OneMech = "1 mech";
    constexpr std::string_view MechsFormat = "{} mechs";
    constexpr std::string_view OnePilot = "1 pilot";
    constexpr std::string_view PilotsFormat = "{} pilots";
    /// <summary>A seat whose player is away, by their name; the campaign's next new seat.</summary>
    constexpr std::string_view AbsentSeatFormat = "{}'s seat";
    constexpr std::string_view NewSeatWord = "New seat";
    /// <summary>The host's seat buttons' words: a seat by its number; an absent player's, by whom it replaces.</summary>
    constexpr std::string_view SeatFormat = "Seat {}";
    constexpr std::string_view ReplaceFormat = "Replace {}";
    /// <summary>
    /// What replacing an absent player asks: them and the newcomer, what the newcomer gets, its answers; and what the host's
    /// chat says when the absent player came back before the host agreed.
    /// </summary>
    constexpr std::string_view ReplaceQuestionFormat = "Replace {} with {}?";
    constexpr std::string_view TakesFormat = "{} takes over {}'s seat, with its 'Mechs, pilots and RP.";
    constexpr std::string_view ReplaceWord = "Replace";
    constexpr std::string_view CancelWord = "Cancel";
    constexpr std::string_view BackFormat = "{} is back and keeps their seat.";
    /// <summary>Where the mission is: the campaign's name, its operation's and the mission's number in it.</summary>
    constexpr std::string_view WhereFormat = "{} · {}, Mission {}";
    /// <summary>An operation without a name, as some fan campaigns' are.</summary>
    constexpr std::string_view NamelessOperationFormat = "Operation {}";
    /// <summary>Whose copy the room plays, and when it was saved ("today at 21:52", "on 5 Dec at 22:10").</summary>
    constexpr std::string_view CopySavedFormat = "{}'s copy, saved {}";
    constexpr std::string_view CopyFormat = "{}'s copy";
    constexpr std::string_view SavedFormat = "Saved {}";
    constexpr std::string_view NewCampaignWord = "New campaign";
    /// <summary>What a guest waits for the host to do (the foot's "Waiting for Fox ...").</summary>
    constexpr std::string_view ToBeginPlanning = "to begin planning";
    constexpr std::string_view ToSeatYou = "to seat you";
    /// <summary>Preferences' DIFFICULTY's words (MCSettingsModel's), by a co-op table's difficulty.</summary>
    constexpr std::array<std::string_view, MCCoopDifficulties> DifficultyWords = {"Easy", "Regular", "Hard"};

    /// <summary>A count of things in words: "1 mech", "6 mechs".</summary>
    std::string CountOf(uint16_t count, std::string_view one, std::string_view many)
    {
        return count == 1 ? std::string(one) : std::vformat(many, std::make_format_args(count));
    }

    /// <summary>The seat in <paramref name="table"/> whose player is <paramref name="player"/>, sitting there now.</summary>
    const MCCoopSeatRow* SittingIn(const MCCoopSeatTable& table, uint32_t player)
    {
        const auto found = std::ranges::find_if(table.Rows, [player](const MCCoopSeatRow& row)
                                                { return row.Present && row.Player == player; });
        return found != table.Rows.end() ? &*found : nullptr;
    }

    /// <summary>
    /// The host agreed to replace the absent player <paramref name="absent"/>, whose key is <paramref name="key"/>, with
    /// player <paramref name="player"/> in seat <paramref name="seat"/> (its index): done only while that still holds.
    /// </summary>
    void ReplaceAgreed(uint32_t player, size_t seat, const std::string& absent, const std::string& key)
    {
        if (MCCoopSession::SeatPlayer(player, seat, key))
        {
            return;
        }

        // Refused, and logged. The absent player back is said; what else changed (the newcomer gone, a save the disk
        // didn't take) the room shows or the chat has said.
        const MCOptionalRef<MCCoopSession> session = MCCoopSession::Current();
        const MCOptionalRef<MCLogChat> chat = MenusChat();
        const bool back =
            session.has_value() && std::ranges::any_of(session->get().Campaign.Seats, [&key](const MCCoopSeat& held)
                                                       { return held.Present && held.Key == key; });

        if (back && chat.has_value())
        {
            chat->get().AddLine(std::format(BackFormat, MCChatView::AsNameBytes(absent)));
        }
    }
}

std::string MCCoopRoomModel::FactsOf(const MCCoopStock& stock)
{
    return std::format(FactsFormat, CountOf(stock.Mechs, OneMech, MechsFormat),
                       CountOf(stock.Pilots, OnePilot, PilotsFormat),
                       MCSaves::PointsText(static_cast<uint32_t>(std::max(stock.Points, 0))));
}

std::string MCCoopRoomModel::DifficultyName(uint8_t difficulty)
{
    return difficulty < DifficultyWords.size() ? std::string(DifficultyWords[difficulty]) : std::string();
}

MCCoopRoomMission MCCoopRoomModel::ReadMission(uint8_t planet, uint16_t mission)
{
    const MCSaves::MCCampaign campaign = MCCoopRows::CampaignOf(MCCoopCopy{.Planet = planet});
    // (The room's data play here: a fan campaign's package laid, MCCoopPackages.)
    const std::optional<std::string> package = MCFanCampaign::InPlayId();
    const MCSaves::MCSave named = MCSaves::CampaignMission(campaign, package, mission);
    MCCoopRoomMission read;

    if (!named.Read)
    {
        SDL_Log("Co-op room: campaign planet %u's mission %u isn't in its master mission file", planet, mission);
        return read;
    }

    read.Scenario = named.Scenario;
    read.Where = std::format(WhereFormat, MCCoopRows::TitleOf(campaign, package),
                             named.OperationName.empty() ? std::format(NamelessOperationFormat, named.Operation)
                                                         : named.OperationName,
                             named.Mission);
    const std::optional<std::string> path = MCLogistics::BriefingTextFile(named.Scenario);
    const std::string text = path.has_value() ? MCSmuti::ReadFile(*path) : std::string();

    if (text.empty())
    {
        SDL_Log("Co-op room: mission %s's briefing %s can't be read", named.Scenario.c_str(),
                path.value_or(std::string("(none named)")).c_str());
        read.Title = named.MissionName;
        return read;
    }

    // The game's paths are written with backslashes (data\missions\brf0101.txt): the names' table keys the file's name.
    const std::string briefingFile = path->substr(path->find_last_of("\\/") + 1);
    read.Title = MCMissionNames::Title(briefingFile, text, named.MissionName);
    read.Orders = MCBriefingText::Read(text).Orders;
    return read;
}

void MCCoopRoomModel::Read()
{
    const std::shared_ptr<MCLogistics> logistics = GlobalLog();
    const MCOptionalRef<MCCoopSession> session = MCCoopSession::Current();
    const bool coopRoom = logistics != nullptr && logistics->Room.Made() &&
                          MCCoopRoom::MissionOf(logistics->Room.LoadedMission).has_value();
    const MCCoopSeatTable table = coopRoom && session.has_value() ? session->get().TableShown() : MCCoopSeatTable{};
    _Shown = coopRoom && !table.CampaignId.empty();

    if (!_Shown)
    {
        _Seats.clear();
        _Waiting.clear();
        _CanBegin = false;
        _CanChange = false;
        return;
    }

    const MCRoomModel& room = logistics->Room;
    const std::vector<MCRoomModel::MCPlayer> players = room.Players();
    const auto playerOf = [&players](uint32_t id)
    {
        const auto found = std::ranges::find(players, id, &MCRoomModel::MCPlayer::Id);
        return found != players.end() ? &*found : nullptr;
    };

    _Hosting = room.Hosting();
    _CanBegin = _Hosting && room.CanStart;
    _CanChange = room.CanChangeTeams();
    _Difficulty = DifficultyName(table.Difficulty);
    _DifficultyChoice = table.Difficulty;

    // The seats: who sits in each, or whose it is; the campaign's next new seat last.
    std::vector<MCCoopRoomSeat> seats;
    std::vector<int> open;

    for (size_t at = 0; at < table.Rows.size(); at++)
    {
        const MCCoopSeatRow& row = table.Rows[at];
        MCCoopRoomSeat seat{.Number = static_cast<int>(at + 1), .Facts = FactsOf(row.Stock)};

        if (row.Present)
        {
            const MCRoomModel::MCPlayer* player = playerOf(row.Player);
            seat.Player = row.Player;
            seat.Name = player != nullptr ? player->Name : row.Name;
            seat.Colour = player != nullptr ? MCChatView::ColourOf(player->Number) : std::string();
            seat.Host = player != nullptr && player->Host;
            seat.Me = player != nullptr && player->Me;
        }
        else
        {
            seat.Open = true;
            seat.Absent = row.Name;
            seat.Name = std::format(AbsentSeatFormat, row.Name);
            open.push_back(seat.Number);
        }

        seats.push_back(std::move(seat));
    }

    if (table.Opening.has_value())
    {
        const int number = static_cast<int>(table.Rows.size() + 1);
        seats.push_back(MCCoopRoomSeat{.Number = number,
                                       .Name = std::string(NewSeatWord),
                                       .Open = true,
                                       .New = true,
                                       .Facts = FactsOf(*table.Opening)});
        open.push_back(number);
    }

    // Every seat a campaign can have shows from the start. One past the next new seat opens once that one is taken: open,
    // it shows no company (the table carries the next one's alone) and no one is seated there yet.
    while (seats.size() < MCCoopMostSeats)
    {
        seats.push_back(MCCoopRoomSeat{
            .Number = static_cast<int>(seats.size() + 1), .Name = std::string(NewSeatWord), .Open = true, .New = true});
    }

    // The host's moves: a seated player to any other of the campaign's seats (whoever had it taking theirs).
    if (_Hosting)
    {
        for (MCCoopRoomSeat& seat : seats)
        {
            if (seat.Open)
            {
                continue;
            }

            for (const MCCoopRoomSeat& other : seats)
            {
                if (!other.New && other.Number != seat.Number)
                {
                    seat.Moves.push_back(other.Number);
                }
            }
        }
    }

    _Seats = std::move(seats);

    // NOT IN A SEAT: the room's players sitting nowhere; the host seats one that asked in an open seat.
    std::vector<MCCoopRoomWaiter> waiting;

    for (const MCRoomModel::MCPlayer& player : players)
    {
        if (SittingIn(table, player.Id) != nullptr)
        {
            continue;
        }

        std::vector<int> offered;

        if (_Hosting)
        {
            std::ranges::copy_if(open, std::back_inserter(offered), [&](int number)
                                 { return session->get().CanSeat(player.Id, static_cast<size_t>(number - 1)); });
        }

        waiting.push_back(MCCoopRoomWaiter{.Player = player.Id,
                                           .Name = player.Name,
                                           .Colour = MCChatView::ColourOf(player.Number),
                                           .Me = player.Me,
                                           .Seats = std::move(offered)});
    }

    _Waiting = std::move(waiting);
    const auto me = std::ranges::find(players, true, &MCRoomModel::MCPlayer::Me);
    _WaitWhat = std::string(me != players.end() && SittingIn(table, me->Id) == nullptr ? ToSeatYou : ToBeginPlanning);

    // The mission, its briefing read again only when the room's mission changes.
    if (const std::tuple mission{table.Planet, table.Mission, table.Package}; _MissionOf != mission)
    {
        _MissionOf = mission;
        _Mission = ReadMission(table.Planet, table.Mission);
    }

    // Whose copy: its player's name in the room, else their seat's.
    std::string owner;

    if (const MCRoomModel::MCPlayer* player = playerOf(table.CopyPlayer); table.CopyPlayer != 0 && player != nullptr)
    {
        owner = player->Name;
    }
    else if (const auto row = std::ranges::find(table.Rows, table.CopyPlayer, &MCCoopSeatRow::Player);
             table.CopyPlayer != 0 && row != table.Rows.end())
    {
        owner = row->Name;
    }

    const std::string saved = table.CopySaved != 0 ? MCSaves::Game().DateSentence(table.CopySaved) : std::string();
    _Mission.Copy = table.CopyPlayer == 0              ? std::string(NewCampaignWord)
                    : !owner.empty() && !saved.empty() ? std::format(CopySavedFormat, owner, saved)
                    : !owner.empty()                   ? std::format(CopyFormat, owner)
                    : !saved.empty()                   ? std::format(SavedFormat, saved)
                                                       : std::string();
}

MCOptionalRef<const MCCoopRoomSeat> MCCoopRoomModel::Replaced(uint32_t player, int number) const
{
    const auto waiting = std::ranges::find(_Waiting, player, &MCCoopRoomWaiter::Player);
    const auto seat = std::ranges::find(_Seats, number, &MCCoopRoomSeat::Number);

    // A seated player's move leaves the absent one the company it had: only a player not in a seat replaces them.
    if (waiting == _Waiting.end() || seat == _Seats.end() || !seat->Open || seat->New ||
        !std::ranges::contains(waiting->Seats, number))
    {
        return std::nullopt;
    }

    return *seat;
}

std::string MCCoopRoomModel::SeatLabel(uint32_t player, int number) const
{
    const MCOptionalRef<const MCCoopRoomSeat> replaced = Replaced(player, number);
    return replaced.has_value() ? std::format(ReplaceFormat, replaced->get().Absent) : std::format(SeatFormat, number);
}

std::optional<MCRmlDialog::MCSay> MCCoopRoomModel::ReplaceQuestion(uint32_t player, int number) const
{
    const MCOptionalRef<const MCCoopRoomSeat> replaced = Replaced(player, number);
    const MCOptionalRef<MCCoopSession> session = MCCoopSession::Current();
    const auto seat = static_cast<size_t>(number - 1);

    if (!replaced.has_value() || !session.has_value() || seat >= session->get().Campaign.Seats.size())
    {
        return std::nullopt;
    }

    // The absent player's key, not the seat's number or their name, says later whether the seat is still theirs.
    const std::string& absent = replaced->get().Absent;
    const auto waiting = std::ranges::find(_Waiting, player, &MCCoopRoomWaiter::Player);
    const std::string key = session->get().Campaign.Seats[seat].Key;
    return MCRmlDialog::MCSay{.Eyebrow = GlobalLog()->Room.Name(),
                              .Heading = std::format(ReplaceQuestionFormat, absent, waiting->Name),
                              .Text = std::format(TakesFormat, waiting->Name, absent),
                              .Main = std::string(ReplaceWord),
                              .Other = std::string(CancelWord),
                              .OnMain = [player, seat, absent, key] { ReplaceAgreed(player, seat, absent, key); },
                              .Leaves = true};
}

bool MCCoopRoomModel::Seat(uint32_t player, int number)
{
    const auto offered = [number](const std::vector<int>& seats) { return std::ranges::contains(seats, number); };
    const auto seated = std::ranges::find(_Seats, player, &MCCoopRoomSeat::Player);
    const auto waiting = std::ranges::find(_Waiting, player, &MCCoopRoomWaiter::Player);
    const bool offers = (player != 0 && seated != _Seats.end() && offered(seated->Moves)) ||
                        (waiting != _Waiting.end() && offered(waiting->Seats));

    if (!_Hosting || !offers)
    {
        SDL_Log("Co-op room: seat %d isn't offered to player %u here", number, player);
        return false;
    }

    if (const MCOptionalRef<const MCCoopRoomSeat> replaced = Replaced(player, number); replaced.has_value())
    {
        SDL_Log("Co-op room: player %u isn't put in seat %d unasked: it would replace %s for good", player, number,
                replaced->get().Absent.c_str());
        return false;
    }

    return MCCoopSession::SeatPlayer(player, static_cast<size_t>(number - 1));
}
