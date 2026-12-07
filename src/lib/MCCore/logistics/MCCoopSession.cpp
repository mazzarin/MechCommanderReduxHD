#include "stdafx.h"
#include "logistics/MCCoopSession.h"
#include "lib/MCRandomId.h"
#include "lib/MCSha256.h"
#include "linkup/MCFidpPlayer.h"
#include "linkup/MCSessionManager.h"
#include "logistics/MCCoopOrders.h"
#include "logistics/MCDeploy.h"
#include "mission/MCCoopIds.h"
#include "mission/MCMission.h"
#include "network/MCInternetCopy.h"
#include "network/MCMultiPlayer.h"

static_assert(MCCoopCampaign::MostSeats == MCCoopMostSeats);

namespace
{
    /// <summary>What a copy's seat key is made from, before its MCInternetCopyId().</summary>
    constexpr std::string_view SeatKeyLabel = "Redux HD co-op seat ";

    /// <summary>This game's player's id in the session.</summary>
    uint32_t OwnId()
    {
        const std::shared_ptr<MCMultiPlayer> game = MultiPlayer();
        return game != nullptr && game->SessionManager != nullptr ? game->SessionManager->MyPlayerID : 0;
    }

    /// <summary>This game's player's name in the session (what the others see), else the one it asked to play under.</summary>
    std::string OwnName()
    {
        const std::shared_ptr<MCMultiPlayer> game = MultiPlayer();

        if (game == nullptr)
        {
            return {};
        }

        const std::shared_ptr<MCFidpPlayer> player =
            game->SessionManager != nullptr ? game->SessionManager->MyPlayer() : nullptr;
        return player != nullptr ? player->Name : game->PlayerName;
    }

    /// <summary><paramref name="text"/>'s bytes and length, for a log line's %.*s.</summary>
    int Length(std::string_view text)
    {
        return static_cast<int>(text.size());
    }

    /// <summary>The words a log line says <paramref name="answer"/> in.</summary>
    std::string_view AnswerWords(MCCoopAnswer answer)
    {
        switch (answer)
        {
            case MCCoopAnswer::Done:
                return "done";
            case MCCoopAnswer::NotThere:
                return "not there (its view behind)";
            case MCCoopAnswer::Refused:
                return "refused";
            case MCCoopAnswer::None:
                break;
        }

        return "no order";
    }

    /// <summary>A drop place holding no unit.</summary>
    constexpr MCLogistics::DeploySlot NoUnit = {.Unit = -1, .Vehicle = -1};

    /// <summary>Whether drop place <paramref name="place"/> holds a unit.</summary>
    bool Filled(const MCLogistics::DeploySlot& place)
    {
        return place.Unit >= 0 || place.Vehicle >= 0;
    }

    /// <summary>
    /// The places <paramref name="before"/> filled that <paramref name="logistics"/>'s drop no longer does, told to the
    /// other games as emptied (each held this game's unit there).
    /// </summary>
    void TellEmptied(const MCLogistics& logistics, const MCCoopDrop& before)
    {
        for (size_t lance = 0; lance < MCLogistics::NumLances; lance++)
        {
            for (size_t place = 0; place < MCLogistics::LanceSlots; place++)
            {
                if (Filled(before[lance][place]) && !Filled(logistics.DeploySlots[lance][place]))
                {
                    logistics.SendRemoveForceMessage(static_cast<int>(lance), static_cast<int>(place));
                }
            }
        }
    }

    /// <summary>The room's start checked again (a player seated, or sent the save), when the room is up.</summary>
    void CheckRoom()
    {
        if (const std::shared_ptr<MCLogistics> logistics = GlobalLog(); logistics != nullptr && logistics->Room.Made())
        {
            logistics->Room.CheckGoodToGo();
        }
    }
}

std::string MCCoopSeatKey()
{
    return MCSha256::Hex(MCSha256::Of(std::format("{}{}", SeatKeyLabel, MCInternetCopyId())))
        .substr(0, MCRandomIdDigits);
}

MCOptionalRef<MCCoopSession> MCCoopSession::Current()
{
    const std::shared_ptr<MCMultiPlayer> game = MultiPlayer();
    return game != nullptr ? MCOptionalOf(game->CoopSession) : std::nullopt;
}

bool MCCoopSession::Playing()
{
    const MCOptionalRef<MCCoopSession> session = Current();
    return session.has_value() && !session->get().Campaign.Id.empty() && MCCoopIds::Played();
}

MCOptionalRef<MCCoopSession> MCCoopSession::Make(bool hosting)
{
    const std::shared_ptr<MCMultiPlayer> game = MultiPlayer();

    if (game == nullptr)
    {
        return std::nullopt;
    }

    if (game->CoopSession == nullptr)
    {
        game->CoopSession = std::make_shared<MCCoopSession>();
        game->CoopSession->Hosting = hosting;
    }

    return MCOptionalOf(game->CoopSession);
}

bool MCCoopSession::HostNew(std::string_view startFile)
{
    const std::shared_ptr<MCMultiPlayer> game = MultiPlayer();

    if (game == nullptr || !game->IsHost || GlobalLog() == nullptr)
    {
        SDL_Log("Co-op: a new campaign (%.*s) is hosted by a room's host alone", Length(startFile), startFile.data());
        return false;
    }

    MCCoopCampaign campaign;

    if (!campaign.Seat(MCCoopSeatKey(), OwnName(), OwnId()).has_value() || !campaign.DealStart(startFile))
    {
        SDL_Log("Co-op: a new campaign's start file %.*s wasn't dealt", Length(startFile), startFile.data());
        return false;
    }

    // A new campaign: whatever the room hosted before goes.
    game->CoopSession = std::make_shared<MCCoopSession>();
    MCCoopSession& session = *game->CoopSession;
    session.Hosting = true;
    session._StartFile = startFile;
    session._Fresh = true;
    session.Campaign = std::move(campaign);
    SDL_Log("Co-op: new campaign %s hosted from %.*s", session.Campaign.Id.c_str(), Length(startFile),
            startFile.data());
    return session.Commit() && session.ChooseMission();
}

bool MCCoopSession::HostKept(std::string_view id)
{
    const std::shared_ptr<MCMultiPlayer> game = MultiPlayer();

    if (game == nullptr || !game->IsHost || GlobalLog() == nullptr)
    {
        SDL_Log("Co-op: a kept campaign (%.*s) is hosted by a room's host alone", Length(id), id.data());
        return false;
    }

    const std::expected<std::vector<uint8_t>, std::string> kept = MCCoopCampaign::ReadCopy(id);

    if (!kept.has_value())
    {
        SDL_Log("Co-op: campaign %.*s isn't hosted: %s", Length(id), id.data(), kept.error().c_str());
        return false;
    }

    std::expected<MCCoopCampaign, std::string> campaign = MCCoopCampaign::FromImage(*kept);

    if (!campaign.has_value())
    {
        return false;
    }

    game->CoopSession = std::make_shared<MCCoopSession>();
    MCCoopSession& session = *game->CoopSession;
    session.Hosting = true;
    session._Save = *kept;
    session.Campaign = std::move(*campaign);

    if (!session.Campaign.Seat(MCCoopSeatKey(), OwnName(), OwnId()).has_value())
    {
        SDL_Log("Co-op: campaign %s has no seat for this game", session.Campaign.Id.c_str());
        return false;
    }

    SDL_Log("Co-op: kept campaign %s hosted at serial %u", session.Campaign.Id.c_str(), session.Campaign.Serial);
    return session.Commit() && session.ChooseMission();
}

bool MCCoopSession::ChooseMission()
{
    const std::shared_ptr<MCLogistics> logistics = GlobalLog();
    const std::shared_ptr<MCMission> mission = Mission();

    if (logistics == nullptr || mission == nullptr || Campaign.Mission < 0 ||
        static_cast<size_t>(Campaign.Mission) >= mission->Scenarios.size())
    {
        SDL_Log("Co-op: campaign %s's mission %d isn't one its campaign plays", Campaign.Id.c_str(), Campaign.Mission);
        return false;
    }

    const std::string& name = mission->Scenarios[static_cast<size_t>(Campaign.Mission)];

    if (!logistics->Room.ChooseCoopMission(name))
    {
        SDL_Log("Co-op: campaign %s's mission %s couldn't be chosen in the room", Campaign.Id.c_str(), name.c_str());
        return false;
    }

    // Every player in the room told the seats again.
    _Told.clear();
    return true;
}

bool MCCoopSession::Commit()
{
    std::expected<std::vector<uint8_t>, std::string> save = MakeSave();

    // A save that changed (a seat's player, a new deal) is a newer one.
    if (save.has_value() && !_Save.empty() && *save != _Save)
    {
        Campaign.Serial++;
        save = MakeSave();
    }

    if (!save.has_value())
    {
        SDL_Log("Co-op: campaign %s's save wasn't made: %s", Campaign.Id.c_str(), save.error().c_str());
        return false;
    }

    std::expected<std::vector<std::vector<uint8_t>>, std::string> images = MCCoopCampaign::SeatImages(*save);

    if (!images.has_value())
    {
        return false;
    }

    _Save = std::move(*save);
    SeatImages = std::move(*images);
    // (A refusal or a disk that didn't take it is logged; the session goes on with the save it holds.)
    MCCoopCampaign::KeepCopy(_Save);
    return true;
}

void MCCoopSession::Share()
{
    SendTable();

    for (const auto& [player, guest] : _Guests)
    {
        if (Campaign.SeatOf(player).has_value() && guest.Serial != Campaign.Serial)
        {
            SendSave(player);
        }
    }

    CheckRoom();
}

void MCCoopSession::SendTable()
{
    const std::shared_ptr<MCMultiPlayer> game = MultiPlayer();

    if (game == nullptr || game->SessionManager == nullptr)
    {
        return;
    }

    MCCoopSeatTable table{.CampaignId = Campaign.Id, .Serial = Campaign.Serial};

    for (const MCCoopSeat& seat : Campaign.Seats)
    {
        table.Rows.push_back({.Key = seat.Key, .Name = seat.Name, .Player = seat.Player, .Present = seat.Present});
    }

    game->SendCoopSeats(table);
}

void MCCoopSession::SendSave(uint32_t player)
{
    const std::shared_ptr<MCMultiPlayer> game = MultiPlayer();

    if (game == nullptr || game->SessionManager == nullptr || _Save.empty())
    {
        return;
    }

    SDL_Log("Co-op: campaign %s's save (serial %u, %zu bytes) sent to player %u", Campaign.Id.c_str(), Campaign.Serial,
            _Save.size(), player);
    game->SendCoopSave(player, {.CampaignId = Campaign.Id, .Serial = Campaign.Serial}, _Save);
    _Guests[player].Serial = Campaign.Serial;
}

void MCCoopSession::SendSeatState(size_t seat, uint16_t order, MCCoopAnswer answer)
{
    const std::shared_ptr<MCMultiPlayer> game = MultiPlayer();

    if (game == nullptr || game->SessionManager == nullptr || seat >= SeatImages.size())
    {
        return;
    }

    Revision++;
    game->SendCoopSeatState({.CampaignId = Campaign.Id,
                             .Serial = Campaign.Serial,
                             .Revision = Revision,
                             .Order = order,
                             .Seat = static_cast<uint8_t>(seat),
                             .Answer = answer},
                            SeatImages[seat]);
}

void MCCoopSession::TendRoom()
{
    const MCOptionalRef<MCCoopSession> current = Current();
    const std::shared_ptr<MCLogistics> logistics = GlobalLog();

    if (!current.has_value() || !current->get().Hosting || current->get().Campaign.Id.empty() || logistics == nullptr)
    {
        return;
    }

    MCCoopSession& session = *current;
    const uint32_t me = OwnId();
    std::set<uint32_t> there;

    for (const MCRoomModel::MCSeat& seat : logistics->Room.Seats)
    {
        if (seat.Id != MCRoomModel::NoPlayer && seat.Id != me)
        {
            there.insert(seat.Id);
        }
    }

    bool tell = false;
    std::vector<uint32_t> gone;

    for (const MCCoopSeat& seat : session.Campaign.Seats)
    {
        if (seat.Present && seat.Player != me && !there.contains(seat.Player))
        {
            gone.push_back(seat.Player);
        }
    }

    // A player gone from the room: its seat kept for its key, away.
    for (const uint32_t player : gone)
    {
        SDL_Log("Co-op: player %u left the room; seat %zu of campaign %s is kept for its key", player,
                session.Campaign.SeatOf(player).value_or(0), session.Campaign.Id.c_str());

        if (const std::optional<size_t> seat = session.Campaign.SeatOf(player); seat.has_value())
        {
            session.Drops.erase(*seat);
        }

        session.Campaign.Leave(player);
        tell = true;
    }

    std::erase_if(session._Guests, [&there](const auto& guest) { return !there.contains(guest.first); });
    std::erase_if(session._Told, [&there](uint32_t player) { return !there.contains(player); });

    // A newcomer is told the seats; its game asks for its seat.
    for (const uint32_t player : there)
    {
        tell = session._Told.insert(player).second || tell;
    }

    if (tell)
    {
        session.SendTable();
        CheckRoom();
    }
}

bool MCCoopSession::EveryoneSeated(std::span<const uint32_t> players)
{
    const MCOptionalRef<MCCoopSession> current = Current();

    if (!current.has_value() || !current->get().Hosting)
    {
        return true;
    }

    const MCCoopSession& session = *current;
    const uint32_t me = OwnId();
    return std::ranges::all_of(players,
                               [&](uint32_t player)
                               {
                                   if (player == MCRoomModel::NoPlayer || player == me)
                                   {
                                       return true;
                                   }

                                   const auto guest = session._Guests.find(player);
                                   return session.Campaign.SeatOf(player).has_value() &&
                                          guest != session._Guests.end() &&
                                          guest->second.Serial == session.Campaign.Serial;
                               });
}

std::optional<size_t> MCCoopSession::OwnSeat() const
{
    return Campaign.SeatOf(OwnId());
}

MCCoopSession::MCOwnSeatOut::MCOwnSeatOut(MCCoopSession& session) : _Session(session)
{
    if (_Session.OwnSeatIn.has_value() && *_Session.OwnSeatIn < _Session.Campaign.Seats.size())
    {
        _Logistics = _Session._SeatLogistics.lock();
    }

    if (_Logistics != nullptr)
    {
        _Session.Campaign.Seats[*_Session.OwnSeatIn].Company.SwapWith(*_Logistics);
    }
}

MCCoopSession::MCOwnSeatOut::~MCOwnSeatOut()
{
    if (_Logistics != nullptr)
    {
        _Session.Campaign.Seats[*_Session.OwnSeatIn].Company.SwapWith(*_Logistics);
    }
}

std::expected<std::vector<uint8_t>, std::string> MCCoopSession::MakeSave()
{
    const MCOwnSeatOut out(*this);
    return Campaign.Image();
}

bool MCCoopSession::PutOwnSeatIn()
{
    const MCOptionalRef<MCCoopSession> current = Current();
    const std::shared_ptr<MCLogistics> logistics = GlobalLog();

    if (!current.has_value() || logistics == nullptr)
    {
        return false;
    }

    MCCoopSession& session = *current;
    TakeOwnSeatOut();
    const std::optional<size_t> own = session.OwnSeat();

    if (!own.has_value() || *own >= session.SeatImages.size())
    {
        SDL_Log("Co-op: this game's player %u has no seat in campaign %s to plan with", OwnId(),
                session.Campaign.Id.c_str());
        return false;
    }

    // Its image read into a new company, which leaves the campaign's shop in the logistics (every seat's holds it).
    std::expected<MCCoopCompany, std::string> company = MCCoopCompany::FromImage(session.SeatImages[*own]);

    if (!company.has_value())
    {
        SDL_Log("Co-op: seat %zu of campaign %s wasn't read to plan with: %s", *own, session.Campaign.Id.c_str(),
                company.error().c_str());
        return false;
    }

    session.Campaign.Seats[*own].Company = std::move(*company);
    session.Campaign.Seats[*own].Company.SwapWith(*logistics);
    session.OwnSeatIn = *own;
    session._SeatLogistics = logistics;
    // A planning's drops are its own: the other players' told again as they place their units.
    session.Drops.clear();
    // Its first planning begun, a new campaign is dealt no more.
    session._Fresh = false;
    MCDeploy::CountTons();
    MCDeploy::Changed();
    SDL_Log("Co-op: seat %zu of campaign %s (serial %u) is this game's to plan with", *own, session.Campaign.Id.c_str(),
            session.Campaign.Serial);
    return true;
}

void MCCoopSession::TakeOwnSeatOut()
{
    const MCOptionalRef<MCCoopSession> current = Current();

    if (!current.has_value() || !current->get().OwnSeatIn.has_value())
    {
        return;
    }

    MCCoopSession& session = *current;

    // Taken out of the logistics it was put in (one gone took the seat's lists with it: the seat's image stays).
    if (const std::shared_ptr<MCLogistics> logistics = session._SeatLogistics.lock(); logistics != nullptr)
    {
        session.Campaign.Seats[*session.OwnSeatIn].Company.SwapWith(*logistics);
    }
    else
    {
        SDL_Log("Co-op: seat %zu of campaign %s went with its logistics; its image is kept", *session.OwnSeatIn,
                session.Campaign.Id.c_str());
    }

    session.OwnSeatIn.reset();
    session._SeatLogistics.reset();
}

void MCCoopSession::TakeSeatAsk(uint32_t from, const MCCoopSeatAsk& ask)
{
    const MCOptionalRef<MCCoopSession> current = Current();

    if (!current.has_value() || !current->get().Hosting || current->get().Campaign.Id.empty() || from == OwnId())
    {
        SDL_Log("Co-op: player %u's ask for a seat dropped: this game hosts no co-op campaign", from);
        return;
    }

    MCCoopSession& session = *current;
    MCGuest& guest = session._Guests[from];
    guest.Key = ask.Key;
    guest.Name = ask.Name;
    guest.Serial =
        ask.CopyId == session.Campaign.Id ? std::optional(ask.CopySerial) : std::optional<uint32_t>(std::nullopt);
    const size_t seats = session.Campaign.Seats.size();
    const std::optional<size_t> seat = session.Campaign.Seat(ask.Key, ask.Name, from);

    if (!seat.has_value())
    {
        SDL_Log("Co-op: player %u (%s) has no seat in campaign %s: its %zu seats are taken", from, ask.Name.c_str(),
                session.Campaign.Id.c_str(), seats);
        session.SendTable();
        return;
    }

    SDL_Log("Co-op: player %u (%s) seated in seat %zu of campaign %s; its copy %s, serial %u", from, ask.Name.c_str(),
            *seat, session.Campaign.Id.c_str(), guest.Serial.has_value() ? "kept" : "none", guest.Serial.value_or(0));

    // A newer copy than the host's: the guest sends it (it saw the table's serial), and the room plays it once here.
    if (guest.Serial.has_value() && *guest.Serial > session.Campaign.Serial)
    {
        session.SendTable();
        return;
    }

    // A new campaign before its first planning: dealt again among its seats.
    if (session._Fresh && session.Campaign.Seats.size() > seats && !session.Deal())
    {
        return;
    }

    if (session.Commit())
    {
        session.Share();
    }
}

bool MCCoopSession::Deal()
{
    const std::string id = Campaign.Id;
    const uint32_t serial = Campaign.Serial;

    if (!Campaign.DealStart(_StartFile))
    {
        SDL_Log("Co-op: campaign %s's start file %s wasn't dealt again among %zu seats", id.c_str(), _StartFile.c_str(),
                Campaign.Seats.size());
        return false;
    }

    // The same campaign, dealt anew: its save newer (Commit).
    Campaign.Id = id;
    Campaign.Serial = serial;
    SDL_Log("Co-op: campaign %s dealt again among %zu seats", id.c_str(), Campaign.Seats.size());
    return true;
}

void MCCoopSession::TakeSavePiece(uint32_t from, MCCoopImagePiece piece)
{
    const MCOptionalRef<MCCoopSession> current = Current();

    if (!current.has_value())
    {
        SDL_Log("Co-op: player %u's save dropped: this game holds no co-op campaign", from);
        return;
    }

    MCCoopSession& session = *current;
    std::vector<uint8_t> whole;
    MCCoopImageHead head;

    switch (session._SavePieces[from].Take(std::move(piece), whole, head))
    {
        case MCCoopAssembly::MCTaken::More:
            return;
        case MCCoopAssembly::MCTaken::OutOfOrder:
        {
            SDL_Log("Co-op: a piece of player %u's save out of order; the save is dropped", from);
            return;
        }
        case MCCoopAssembly::MCTaken::Whole:
            break;
    }

    if (session.Hosting)
    {
        session.Adopt(whole, from);
    }
    else
    {
        session.TakeHostSave(whole);
    }
}

bool MCCoopSession::TakeCampaign(MCCoopCampaign campaign, std::span<const uint8_t> save)
{
    if (OwnSeatIn.has_value())
    {
        SDL_Log("Co-op: campaign %s's save isn't taken while its planning goes on", campaign.Id.c_str());
        return false;
    }

    std::expected<std::vector<std::vector<uint8_t>>, std::string> images = MCCoopCampaign::SeatImages(save);

    if (!images.has_value())
    {
        return false;
    }

    Campaign = std::move(campaign);
    SeatImages = std::move(*images);
    return true;
}

void MCCoopSession::Adopt(std::span<const uint8_t> save, uint32_t from)
{
    const auto guest = _Guests.find(from);

    if (guest == _Guests.end() || !Campaign.SeatOf(from).has_value())
    {
        SDL_Log("Co-op: player %u's save dropped: it isn't seated in campaign %s", from, Campaign.Id.c_str());
        return;
    }

    const std::expected<MCCoopCopy, std::string> facts = MCCoopCampaign::Facts(save);

    if (!facts.has_value() || facts->Id != Campaign.Id || facts->Serial <= Campaign.Serial)
    {
        SDL_Log("Co-op: player %u's copy isn't a newer save of campaign %s (serial %u): the room keeps its own", from,
                Campaign.Id.c_str(), Campaign.Serial);
        guest->second.Serial.reset();
        Share();
        return;
    }

    std::expected<MCCoopCampaign, std::string> read = MCCoopCampaign::FromImage(save);

    if (!read.has_value())
    {
        return;
    }

    // The players there seated again by their keys, in their seats' order (this game's first, as it seated first).
    std::vector<MCCoopSeat> there;

    for (const MCCoopSeat& seat : Campaign.Seats)
    {
        if (seat.Present)
        {
            there.push_back({.Key = seat.Key, .Name = seat.Name, .Present = true, .Player = seat.Player});
        }
    }

    if (!TakeCampaign(std::move(*read), save))
    {
        return;
    }

    MCCoopCampaign::KeepCopy(save);
    _Save.assign(save.begin(), save.end());
    _Fresh = false;
    guest->second.Serial = facts->Serial;
    SDL_Log("Co-op: player %u's copy of campaign %s, serial %u, is newer: the room plays it", from, Campaign.Id.c_str(),
            Campaign.Serial);

    for (const MCCoopSeat& seat : there)
    {
        if (!Campaign.Seat(seat.Key, seat.Name, seat.Player).has_value())
        {
            SDL_Log("Co-op: player %u has no seat in campaign %s's newer copy", seat.Player, Campaign.Id.c_str());
        }
    }

    // The room plays the copy's mission.
    if (Commit() && ChooseMission())
    {
        Share();
    }
}

void MCCoopSession::TakeHostSave(std::span<const uint8_t> save)
{
    const std::expected<MCCoopCopy, std::string> facts = MCCoopCampaign::Facts(save);

    if (!facts.has_value() || facts->Id != _Table.CampaignId)
    {
        SDL_Log("Co-op: the host's save dropped: it isn't the room's campaign %s's", _Table.CampaignId.c_str());
        return;
    }

    std::expected<MCCoopCampaign, std::string> read = MCCoopCampaign::FromImage(save);

    if (!read.has_value() || !TakeCampaign(std::move(*read), save))
    {
        return;
    }

    MCCoopCampaign::KeepCopy(save);
    SeatAsTold();
    SDL_Log("Co-op: the host's save of campaign %s taken, serial %u", Campaign.Id.c_str(), Campaign.Serial);
}

void MCCoopSession::SeatAsTold()
{
    if (Campaign.Id != _Table.CampaignId)
    {
        return;
    }

    for (size_t seat = 0; seat < std::min(Campaign.Seats.size(), _Table.Rows.size()); seat++)
    {
        Campaign.Seats[seat].Present = _Table.Rows[seat].Present;
        Campaign.Seats[seat].Player = _Table.Rows[seat].Player;
    }
}

void MCCoopSession::TakeSeatTable(const MCCoopSeatTable& table)
{
    const MCOptionalRef<MCCoopSession> current = Make(false);

    if (!current.has_value() || current->get().Hosting)
    {
        SDL_Log("Co-op: a seat table dropped: this game hosts its own campaign");
        return;
    }

    MCCoopSession& session = *current;

    // Another campaign hosted: what was held of the last one goes.
    if (table.CampaignId != session._Table.CampaignId && !session.OwnSeatIn.has_value())
    {
        session.Campaign = {};
        session.SeatImages.clear();
        session.Drops.clear();
        session.Fielded.clear();
        session._AskedIn.clear();
    }

    session._Table = table;
    session.SeatAsTold();
    const uint32_t me = OwnId();
    const bool seated =
        std::ranges::any_of(table.Rows, [me](const MCCoopSeatRow& row) { return row.Present && row.Player == me; });
    const std::expected<std::vector<uint8_t>, std::string> kept = MCCoopCampaign::ReadCopy(table.CampaignId);
    const std::optional<MCCoopCopy> keptFacts =
        kept.has_value() ? std::optional(MCCoopCampaign::Facts(*kept).value_or(MCCoopCopy{})) : std::nullopt;

    if (!seated && session._AskedIn != table.CampaignId)
    {
        session._AskedIn = table.CampaignId;
        MCCoopSeatAsk ask{.Key = MCCoopSeatKey(), .Name = OwnName()};

        if (keptFacts.has_value() && keptFacts->Id == table.CampaignId)
        {
            ask.CopyId = keptFacts->Id;
            ask.CopySerial = keptFacts->Serial;
        }

        MultiPlayer()->SendCoopSeat(ask);

        // A newer copy than the host's goes to it: the room plays it.
        if (keptFacts.has_value() && keptFacts->Id == table.CampaignId && keptFacts->Serial > table.Serial)
        {
            SDL_Log("Co-op: this game's copy of campaign %s (serial %u) is newer than the host's (%u): sent to it",
                    table.CampaignId.c_str(), keptFacts->Serial, table.Serial);
            MultiPlayer()->SendCoopSave(std::nullopt, {.CampaignId = keptFacts->Id, .Serial = keptFacts->Serial},
                                        *kept);
        }
    }

    // The copy this game keeps is the host's save (the same serial: no save comes): it's the one played.
    if (keptFacts.has_value() && keptFacts->Id == table.CampaignId && keptFacts->Serial == table.Serial &&
        (session.Campaign.Id != table.CampaignId || session.Campaign.Serial != table.Serial))
    {
        if (std::expected<MCCoopCampaign, std::string> read = MCCoopCampaign::FromImage(*kept);
            read.has_value() && session.TakeCampaign(std::move(*read), *kept))
        {
            session.SeatAsTold();
            SDL_Log("Co-op: this game's copy of campaign %s is the host's, serial %u", table.CampaignId.c_str(),
                    table.Serial);
        }
    }
}

void MCCoopSession::TakeOrder(uint32_t from, const MCCoopOrder& order)
{
    const MCOptionalRef<MCCoopSession> current = Current();

    if (!current.has_value() || !current->get().Hosting)
    {
        SDL_Log("Co-op: player %u's order %u dropped: this game hosts no co-op campaign", from, order.Number);
        return;
    }

    MCCoopSession& session = *current;
    const std::optional<size_t> seat = session.Campaign.SeatOf(from);

    if (!seat.has_value() || *seat >= session.SeatImages.size())
    {
        SDL_Log("Co-op: player %u's order %u dropped: it has no seat in campaign %s", from, order.Number,
                session.Campaign.Id.c_str());
        return;
    }

    MCCoopAnswer answer = MCCoopAnswer::Refused;

    // Between missions alone (the campaign's shop in the logistics): the seat put in, single player's logistics on it.
    if (!session.OwnSeatIn.has_value())
    {
        SDL_Log("Co-op: player %u's order %u (seat %zu) refused: the planning hasn't begun", from, order.Number, *seat);
    }
    else
    {
        {
            MCCoopCompany& company = session.Campaign.Seats[*seat].Company;
            const MCCoopSeatInUse inUse(company);
            answer = MCCoopOrders::Apply(order);
        }

        // The campaign saved again (a newer serial, kept), the seat's image taken from it, and the seat held as its
        // image reads, as the guest takes it: what a save doesn't keep (a 'Mech's base price, read back as the price it
        // was saved at) is then the same on both games.
        if (answer == MCCoopAnswer::Done && !session.Commit())
        {
            SDL_Log("Co-op: campaign %s wasn't saved after player %u's order %u (seat %zu)",
                    session.Campaign.Id.c_str(), from, order.Number, *seat);
        }
        else if (answer == MCCoopAnswer::Done)
        {
            session.ReadSeatBack(*seat);
        }

        SDL_Log("Co-op: player %u's order %u (operation %u on %d, %d, x%d) on seat %zu: %.*s", from, order.Number,
                static_cast<uint32_t>(order.Op), order.Index, order.Other, order.Count, *seat,
                Length(AnswerWords(answer)), AnswerWords(answer).data());
        MCDeploy::Changed();
    }

    session.SendSeatState(*seat, order.Number, answer);
}

void MCCoopSession::TakeSeatStatePiece(MCCoopImagePiece piece)
{
    const MCOptionalRef<MCCoopSession> current = Current();

    if (!current.has_value() || current->get().Hosting)
    {
        SDL_Log("Co-op: a seat's state dropped: this game holds no copy of the host's campaign");
        return;
    }

    MCCoopSession& session = *current;
    std::vector<uint8_t> whole;
    MCCoopImageHead head;

    switch (session._SeatPieces.Take(std::move(piece), whole, head))
    {
        case MCCoopAssembly::MCTaken::More:
            return;
        case MCCoopAssembly::MCTaken::OutOfOrder:
        {
            SDL_Log("Co-op: a piece of a seat's state out of order; the state is dropped");
            return;
        }
        case MCCoopAssembly::MCTaken::Whole:
            break;
    }

    session.TakeSeatState(head, whole);
}

void MCCoopSession::TakeSeatState(const MCCoopImageHead& head, std::span<const uint8_t> image)
{
    if (head.CampaignId != Campaign.Id || head.Seat >= Campaign.Seats.size() || head.Seat >= SeatImages.size())
    {
        SDL_Log("Co-op: seat %u's state dropped: not of campaign %s as this game holds it", head.Seat,
                Campaign.Id.c_str());
        return;
    }

    const bool own = OwnSeatIn == head.Seat;
    std::expected<MCCoopCompany, std::string> company = MCCoopCompany::FromImage(image);

    if (!company.has_value())
    {
        SDL_Log("Co-op: seat %u's state from the host refused: %s", head.Seat, company.error().c_str());
        return;
    }

    SeatImages[head.Seat].assign(image.begin(), image.end());
    Revision = head.Revision;

    if (own)
    {
        ReplaceOwnSeat(std::move(*company));
    }
    else
    {
        Campaign.Seats[head.Seat].Company = std::move(*company);
    }

    FollowSerial(head.Serial);

    if (head.Order != 0 && OwnSeat() == head.Seat)
    {
        OrdersAnswered = head.Order;
        LastAnswer = head.Answer;
        SDL_Log("Co-op: order %u answered: %.*s", head.Order, Length(AnswerWords(head.Answer)),
                AnswerWords(head.Answer).data());
    }

    MCDeploy::Changed();
}

void MCCoopSession::ReplaceOwnSeat(MCCoopCompany company)
{
    const std::shared_ptr<MCLogistics> logistics = _SeatLogistics.lock();
    const size_t seat = *OwnSeatIn;

    if (logistics == nullptr)
    {
        Campaign.Seats[seat].Company = std::move(company);
        OwnSeatIn.reset();
        return;
    }

    // The drop is this game's own (not the campaign's save): its units kept by name and pilot, and put back in their
    // slots once the seat is the host's (MCDeploy's RETRY's, which co-op has none of). Each unit put back is told to
    // the other games again at its place in the new force (MCLogistics::SendAddMechMessage), and each place left empty.
    const MCCoopDrop before = logistics->DeploySlots;
    MCDeploy::Keep(logistics->CurrentMission);
    Campaign.Seats[seat].Company.SwapWith(*logistics);
    Campaign.Seats[seat].Company = std::move(company);
    Campaign.Seats[seat].Company.SwapWith(*logistics);
    MCDeploy::PutBackKept();
    TellEmptied(*logistics, before);
}

void MCCoopSession::ReadSeatBack(size_t seat)
{
    if (seat >= Campaign.Seats.size() || seat >= SeatImages.size())
    {
        return;
    }

    if (std::expected<MCCoopCompany, std::string> company = MCCoopCompany::FromImage(SeatImages[seat]);
        company.has_value())
    {
        Campaign.Seats[seat].Company = std::move(*company);
    }
    else
    {
        SDL_Log("Co-op: seat %zu of campaign %s wasn't read back from its image: %s", seat, Campaign.Id.c_str(),
                company.error().c_str());
    }
}

void MCCoopSession::OwnSeatChanged()
{
    if (const std::optional<size_t> own = OwnSeat(); Hosting && own.has_value())
    {
        SeatChanged(*own);
    }
}

void MCCoopSession::SeatChanged(size_t seat)
{
    if (!Hosting || seat >= Campaign.Seats.size())
    {
        SDL_Log("Co-op: seat %zu of campaign %s changed on a game that doesn't host it (or no such seat)", seat,
                Campaign.Id.c_str());
        return;
    }

    // The campaign saved again (a newer serial, kept), the seat's image taken from it, and sent.
    if (!Commit() || seat >= SeatImages.size())
    {
        SDL_Log("Co-op: campaign %s wasn't saved after a change of seat %zu", Campaign.Id.c_str(), seat);
        return;
    }

    SendSeatState(seat, 0, MCCoopAnswer::None);

    // The seat held as its image reads, as the guests take it: what a save doesn't keep (a 'Mech's base price, read
    // back as the price it was saved at; the order of the force's lists, which the drop names its units by) is then
    // the same on every game. This game's own seat put back into its planning so, its drop put back and told again.
    if (OwnSeatIn != seat)
    {
        ReadSeatBack(seat);
        return;
    }

    if (std::expected<MCCoopCompany, std::string> company = MCCoopCompany::FromImage(SeatImages[seat]);
        company.has_value())
    {
        ReplaceOwnSeat(std::move(*company));
    }
    else
    {
        SDL_Log("Co-op: this game's seat %zu of campaign %s wasn't read back from its image: %s", seat,
                Campaign.Id.c_str(), company.error().c_str());
    }

    MCDeploy::Changed();
}

void MCCoopSession::TakeDropPlaced(uint32_t from, size_t lance, size_t place, bool mech, uint8_t unit)
{
    const MCOptionalRef<MCCoopSession> current = Current();

    if (!current.has_value() || current->get().Campaign.Id.empty())
    {
        SDL_Log("Co-op: player %u's drop (lance %zu, place %zu) dropped: this game holds no co-op campaign", from,
                lance, place);
        return;
    }

    MCCoopSession& session = *current;
    const std::optional<size_t> seat = session.Campaign.SeatOf(from);

    if (!seat.has_value() || seat == session.OwnSeatIn || lance >= MCLogistics::NumLances ||
        place >= MCLogistics::LanceSlots)
    {
        SDL_Log("Co-op: player %u's drop (lance %zu, place %zu) dropped: no seat of another player in campaign %s, or "
                "no such place",
                from, lance, place, session.Campaign.Id.c_str());
        return;
    }

    auto [drop, made] = session.Drops.try_emplace(*seat);

    if (made)
    {
        MCCoopEmptyDrop(drop->second);
    }

    drop->second[lance][place] = mech ? MCLogistics::DeploySlot{.Unit = unit, .Vehicle = -1}
                                      : MCLogistics::DeploySlot{.Unit = -1, .Vehicle = unit};
    SDL_Log("Co-op: seat %zu's drop: lance %zu, place %zu holds its force's %s %u", *seat, lance, place,
            mech ? "'Mech" : "vehicle", unit);
}

void MCCoopSession::TakeDropEmptied(uint32_t from, int32_t slot)
{
    const MCOptionalRef<MCCoopSession> current = Current();

    if (!current.has_value() || slot < 0 || std::cmp_greater_equal(slot, MCLogistics::NumDropSlots))
    {
        return;
    }

    MCCoopSession& session = *current;
    const std::optional<size_t> seat = session.Campaign.SeatOf(from);

    if (!seat.has_value())
    {
        SDL_Log("Co-op: player %u's emptied drop place %d dropped: it has no seat in campaign %s", from, slot,
                session.Campaign.Id.c_str());
        return;
    }

    if (const auto drop = session.Drops.find(*seat); drop != session.Drops.end())
    {
        const auto place = static_cast<size_t>(slot);
        drop->second[place / MCLogistics::LanceSlots][place % MCLogistics::LanceSlots] = NoUnit;
    }
}

MCCoopDrop MCCoopSession::DropOf(size_t seat) const
{
    if (OwnSeatIn == seat)
    {
        if (const std::shared_ptr<MCLogistics> logistics = _SeatLogistics.lock(); logistics != nullptr)
        {
            return logistics->DeploySlots;
        }
    }
    else if (const auto drop = Drops.find(seat); drop != Drops.end())
    {
        return drop->second;
    }

    MCCoopDrop none;
    MCCoopEmptyDrop(none);
    return none;
}

MCOptionalRef<const MCCoopFielded> MCCoopSession::FieldedPart(int32_t partId) const
{
    const auto found = std::ranges::find(Fielded, partId, &MCCoopFielded::PartId);
    return found != Fielded.end() ? MCOptionalRef<const MCCoopFielded>(*found) : std::nullopt;
}

void MCCoopSession::FollowSerial(uint32_t serial)
{
    if (serial == Campaign.Serial)
    {
        return;
    }

    Campaign.Serial = serial;

    // The same seats make the host's bytes (MCCoopCampaign::Image): this game keeps the copy the host keeps.
    if (const std::expected<std::vector<uint8_t>, std::string> save = MakeSave(); save.has_value())
    {
        MCCoopCampaign::KeepCopy(*save);
    }
    else
    {
        SDL_Log("Co-op: campaign %s's save at the host's serial %u wasn't made: %s", Campaign.Id.c_str(), serial,
                save.error().c_str());
    }
}

void MCCoopSession::SendOrder(MCCoopOrder order)
{
    // (Numbered from 1: a seat state answering none says 0.)
    if (++OrdersSent == 0)
    {
        ++OrdersSent;
    }

    order.Number = OrdersSent;
    MultiPlayer()->SendCoopOrder(order);
}
