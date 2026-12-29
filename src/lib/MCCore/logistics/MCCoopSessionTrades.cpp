#include "stdafx.h"
#include "logistics/MCCoopSession.h"
#include "linkup/MCSessionManager.h"
#include "logistics/MCChatView.h"
#include "logistics/MCDeploy.h"
#include "logistics/MCMatchMaps.h"
#include "logistics/MCPlanningActions.h"
#include "main/MCLogistics.h"
#include "network/MCMatchFeatures.h"
#include "network/MCMultiPlayer.h"

// Port-only (Redux HD; the workspace's SPEC-coop.md, "Trades and ComStar"): the session's trades. The host holds the offers
// out and does each trade, between two seats at once; a guest says its player's word and hears the host's.

namespace
{
    /// <summary>Whether <paramref name="trade"/> is between <paramref name="seat"/> and another.</summary>
    bool IsOf(const MCCoopTrade& trade, std::optional<size_t> seat)
    {
        return seat == size_t{trade.From} || seat == size_t{trade.To};
    }

    /// <summary>The seat whose player says <paramref name="act"/>: a maker of their own trade, else the one it's made to.</summary>
    size_t SpeakerOf(MCCoopTradeAct act, const MCCoopTrade& trade)
    {
        return act == MCCoopTradeAct::Make || act == MCCoopTradeAct::TakeBack ? trade.From : trade.To;
    }

    /// <summary>Whether the two are one maker's one trade.</summary>
    bool Same(const MCCoopTrade& one, const MCCoopTrade& other)
    {
        return one.From == other.From && one.Number == other.Number;
    }
}

bool MCCoopSession::TradesHere() const
{
    const std::shared_ptr<MCMultiPlayer> game = MultiPlayer();
    // (Out of the room, as its planning closes, there's nobody to ask.)
    return OwnSeatIn.has_value() && game != nullptr && game->SessionManager != nullptr &&
           game->SessionManager->MyPlayerID != 0 && game->PlayersLacking(MCMatchFeature::CoopTrades).empty();
}

MCOptionalRef<const MCCoopCompany> MCCoopSession::SeatToShow(size_t seat)
{
    if (seat >= Campaign.Seats.size() || OwnSeatIn == seat)
    {
        return std::nullopt;
    }

    // (Reading one makes the shop's lists anew, which a screen under the player's hand may have hold of: ReadSeats.)
    if (_Unread.contains(seat) && !MCPlanningActions::HandBusy())
    {
        static_cast<void>(EvenShops());
        _Unread.erase(seat);

        if (std::optional<MCCoopCompany> company = SeatAsSaved(seat); company.has_value())
        {
            Campaign.Seats[seat].Company = std::move(*company);
        }

        // (As TakeStateUnread: the shop without what this game's orders still out bought of it.)
        _ShopReadAnew = _ShopReadAnew || MCPlanningActions::Waiting();
        MCPlanningActions::ChangedElsewhere();
    }

    return std::cref(Campaign.Seats[seat].Company);
}

std::optional<uint32_t> MCCoopSession::SayOfTrade(MCCoopTradeAct act, MCCoopTrade trade)
{
    if (!TradesHere() || _Trades.Said.has_value() || !MCCoopTradeAsked(act))
    {
        return std::nullopt;
    }

    if (act == MCCoopTradeAct::Make)
    {
        trade.Number = ++_Trades.Made;
        trade.From = static_cast<uint8_t>(*OwnSeatIn);
    }

    const uint32_t number = trade.Number;
    _Trades.Said.emplace(act, trade);

    if (Hosting)
    {
        DoTradeWord(act, trade);
    }
    else
    {
        // What waits on this game's own seat first: the trade is checked against it.
        MCPlanningActions::SendWaiting();
        MultiPlayer()->SendCoopTrade(act, trade);
    }

    return number;
}

std::optional<MCCoopTradeAct> MCCoopSession::WordOnOwnTrade(uint32_t number) const
{
    const auto word = _Trades.OwnWords.find(number);
    return word != _Trades.OwnWords.end() ? std::optional(word->second) : std::nullopt;
}

void MCCoopSession::TakeTrade(uint32_t from, MCCoopTradeAct act, const MCCoopTrade& trade)
{
    const MCOptionalRef<MCCoopSession> current = Current();

    if (!current.has_value() || current->get().Hosting != MCCoopTradeAsked(act) ||
        trade.From >= current->get().Campaign.Seats.size() || trade.To >= current->get().Campaign.Seats.size())
    {
        SDL_Log("Co-op: player %u's word %u on trade %u dropped: this game has no such campaign or seats", from,
                static_cast<uint32_t>(act), trade.Number);
        return;
    }

    MCCoopSession& session = *current;

    if (!session.Hosting)
    {
        session.HearOfTrade(act, trade);
        return;
    }

    if (session.Campaign.SeatOf(from) != SpeakerOf(act, trade))
    {
        SDL_Log("Co-op: player %u's word %u on trade %u refused: not one of the seat they sit in", from,
                static_cast<uint32_t>(act), trade.Number);
        MultiPlayer()->SendCoopTrade(MCCoopTradeAct::Refused, trade, from);
        return;
    }

    session.DoTradeWord(act, trade);
}

MCCoopHoldings MCCoopSession::HoldingsOf(size_t seat) const
{
    return OwnSeatIn == seat ? MCCoopHoldings::InUse() : MCCoopHoldings(Campaign.Seats[seat].Company);
}

std::string MCCoopSession::TraderName(size_t seat) const
{
    return MCChatView::AsNameBytes(Campaign.Seats[seat].Name);
}

bool MCCoopSession::StillStands(const MCOffer& offer) const
{
    // (A player who left the briefing keeps their seat till the room is next made: gone from the session is gone.)
    const std::vector<size_t> here = SeatsHere();
    return std::ranges::contains(here, size_t{offer.Trade.From}) &&
           std::ranges::contains(here, size_t{offer.Trade.To}) &&
           Campaign.Seats[offer.Trade.From].Player == offer.Maker &&
           Campaign.Seats[offer.Trade.To].Player == offer.Other &&
           MCCoopTrades::WhyNot(offer.Trade, HoldingsOf(offer.Trade.From), HoldingsOf(offer.Trade.To)) ==
               MCCoopTrades::MCWhyNot::None;
}

void MCCoopSession::DoTradeWord(MCCoopTradeAct act, const MCCoopTrade& trade)
{
    // The host's own seat's change hands only with nothing in the player's (a MechWarrior held isn't a spare meanwhile).
    // Each word after one that waits waits its turn, one a player: a game says its next once its last is answered.
    if (OwnSeatIn.has_value() && IsOf(trade, OwnSeatIn) && (MCPlanningActions::HandBusy() || !_Trades.Waiting.empty()))
    {
        const size_t speaker = SpeakerOf(act, trade);

        if (std::ranges::any_of(_Trades.Waiting, [speaker](const auto& waiting)
                                { return SpeakerOf(waiting.first, waiting.second) == speaker; }))
        {
            SDL_Log("Co-op: a word on seat %u's trade %u refused: seat %zu's last one still waits", trade.From,
                    trade.Number, speaker);
            RefuseTradeWord(act, trade);
            return;
        }

        _Trades.Waiting.emplace_back(act, trade);
        return;
    }

    if (!TradesHere())
    {
        SDL_Log("Co-op: a word on seat %u's trade %u refused: there's no planning with trades", trade.From,
                trade.Number);
        RefuseTradeWord(act, trade);
        return;
    }

    if (act == MCCoopTradeAct::Make)
    {
        MakeTrade(trade);
        return;
    }

    // An answer is to the offer as its player saw it: one gone, or another in its place, isn't the one they answer.
    const auto offer = _Trades.Offers.find(trade.From);

    if (offer == _Trades.Offers.end() || offer->second.Trade != trade)
    {
        SDL_Log("Co-op: a word on seat %u's trade %u refused: it isn't out", trade.From, trade.Number);
        RefuseTradeWord(act, trade);
        return;
    }

    if (act == MCCoopTradeAct::Accept)
    {
        if (!StillStands(offer->second) || !DoTrade(trade))
        {
            EndOffer(trade);
        }

        return;
    }

    const bool declined = act == MCCoopTradeAct::Decline;
    TellOfTrade(declined ? MCCoopTradeAct::Declined : MCCoopTradeAct::TakenBack, trade,
                declined ? std::format(TradeDeclinedFormat, TraderName(trade.To), TraderName(trade.From))
                         : std::format(TradeTakenBackFormat, TraderName(trade.From), TraderName(trade.To)));
}

void MCCoopSession::RefuseTradeWord(MCCoopTradeAct act, const MCCoopTrade& trade)
{
    if (const size_t speaker = SpeakerOf(act, trade); OwnSeatIn == speaker)
    {
        HearOfTrade(MCCoopTradeAct::Refused, trade);
    }
    else if (MultiPlayer() != nullptr && MultiPlayer()->SessionManager != nullptr)
    {
        MultiPlayer()->SendCoopTrade(MCCoopTradeAct::Refused, trade, Campaign.Seats[speaker].Player);
    }
}

void MCCoopSession::MakeTrade(const MCCoopTrade& trade)
{
    const MCOffer offer{
        .Trade = trade, .Maker = Campaign.Seats[trade.From].Player, .Other = Campaign.Seats[trade.To].Player};

    if (!StillStands(offer) || (trade.Asks.Empty() && !DoTrade(trade)))
    {
        SDL_Log("Co-op: seat %u's trade %u with seat %u refused: the seats don't hold all it names", trade.From,
                trade.Number, trade.To);
        RefuseTradeWord(MCCoopTradeAct::Make, trade);
        return;
    }

    if (!trade.Asks.Empty())
    {
        TellOfTrade(MCCoopTradeAct::Out, trade,
                    std::format(TradeOfferedFormat, TraderName(trade.From), TraderName(trade.To)));
    }
}

bool MCCoopSession::DoTrade(const MCCoopTrade& trade)
{
    // A change of the host's own not yet sent goes first, in a save of its own (DoOrder).
    MCPlanningActions::SendOwnSeat(true);
    // (Named as the seats have them now: each is numbered anew where it goes.)
    const std::string gives = MCCoopTrades::Words(trade.Gives, HoldingsOf(trade.From));
    const std::string asks = MCCoopTrades::Words(trade.Asks, HoldingsOf(trade.To));
    const std::array<size_t, 2> seats = {trade.From, trade.To};

    {
        const MCOwnSeatOut out(*this);
        MCCoopTrades::Do(trade, Campaign.Seats[trade.From].Company, Campaign.Seats[trade.To].Company);
    }

    if (!HoldChanges(seats))
    {
        return false;
    }

    SDL_Log("Co-op: seat %u's trade %u with seat %u done: %s for %s", trade.From, trade.Number, trade.To, gives.c_str(),
            asks.empty() ? "nothing" : asks.c_str());

    SendSeatState(seats.front(), 0, MCCoopAnswer::None, MCSentAs::Change, true);
    SendSeatState(seats.back(), 0, MCCoopAnswer::None);

    const std::string from = TraderName(trade.From);
    const std::string to = TraderName(trade.To);
    std::string line;

    if (gives.empty())
    {
        line = std::format(TradeGivenFormat, to, from, asks);
    }
    else
    {
        line = asks.empty() ? std::format(TradeGivenFormat, from, to, gives)
                            : std::format(TradeSwappedFormat, from, to, gives, asks);
    }

    TellOfTrade(MCCoopTradeAct::Done, trade, line);
    MCPlanningActions::ChangedElsewhere();
    MCDeploy::Changed();
    return true;
}

void MCCoopSession::TellOfTrade(MCCoopTradeAct act, const MCCoopTrade& trade, std::string_view line)
{
    const std::shared_ptr<MCMultiPlayer> game = MultiPlayer();
    HearOfTrade(act, trade);

    if (game == nullptr || game->SessionManager == nullptr)
    {
        return;
    }

    game->SendCoopTrade(act, trade);

    if (!line.empty())
    {
        // The guests', then this game's own: what it sends doesn't come back to it.
        game->SendChat(0, line, MCChatKind::Notice);
        game->ShowChat(line, MCChatKind::Notice);
    }
}

void MCCoopSession::HearOfTrade(MCCoopTradeAct act, const MCCoopTrade& trade)
{
    ++_Trades.Changes;

    if (act == MCCoopTradeAct::Out)
    {
        _Trades.Offers.insert_or_assign(trade.From, MCOffer{.Trade = trade,
                                                            .Maker = Campaign.Seats[trade.From].Player,
                                                            .Other = Campaign.Seats[trade.To].Player});
    }
    else if (act != MCCoopTradeAct::Refused)
    {
        std::erase_if(_Trades.Offers, [&trade](const auto& offer) { return Same(offer.second.Trade, trade); });
    }

    // (Not one made by a player who had this seat before. Done stays the last word on it: a CANCEL that crossed it is
    // refused after, and what the trade gave would be on the table again.)
    if (OwnSeatIn == size_t{trade.From} && trade.Number <= _Trades.Made &&
        WordOnOwnTrade(trade.Number) != MCCoopTradeAct::Done)
    {
        _Trades.OwnWords.insert_or_assign(trade.Number, act);
    }

    if (!_Trades.Said.has_value() || !Same(_Trades.Said->second, trade))
    {
        return;
    }

    // This game's player's own word answered: one that did nothing says so to them alone.
    const MCCoopTradeAct said = std::exchange(_Trades.Said, std::nullopt)->first;

    if (act == MCCoopTradeAct::Refused && (said == MCCoopTradeAct::Make || said == MCCoopTradeAct::Accept) &&
        MultiPlayer() != nullptr)
    {
        MultiPlayer()->ShowChat(TradeRefusedText, MCChatKind::Notice);
    }
}

void MCCoopSession::TendTrades()
{
    TellComStar();

    if (!Hosting || MCPlanningActions::HandBusy())
    {
        return;
    }

    for (const auto& [act, trade] : std::exchange(_Trades.Waiting, {}))
    {
        DoTradeWord(act, trade);
    }

    // An offer goes as soon as it couldn't be done: a player left, or something in it is sold, spent or in the force.
    std::vector<MCCoopTrade> off;

    for (const MCOffer& offer : std::views::values(_Trades.Offers))
    {
        if (!StillStands(offer))
        {
            off.push_back(offer.Trade);
        }
    }

    std::ranges::for_each(off, std::bind_front(&MCCoopSession::EndOffer, this));
}

void MCCoopSession::EndOffer(const MCCoopTrade& trade)
{
    TellOfTrade(MCCoopTradeAct::Off, trade, std::format(TradeOffFormat, TraderName(trade.From), TraderName(trade.To)));
}

void MCCoopSession::DropOffersOf(size_t seat)
{
    const MCCoopHoldings holdings = HoldingsOf(seat);
    std::vector<MCCoopTrade> off;

    for (const MCOffer& offer : std::views::values(_Trades.Offers))
    {
        const MCCoopTrade& trade = offer.Trade;

        if (IsOf(trade, seat) && !MCCoopTrades::HasThings(holdings, trade.From == seat ? trade.Gives : trade.Asks))
        {
            off.push_back(trade);
        }
    }

    std::ranges::for_each(off, std::bind_front(&MCCoopSession::EndOffer, this));
}

void MCCoopSession::TellComStar()
{
    if (!OwnSeatIn.has_value() || GlobalLog() == nullptr || MultiPlayer() == nullptr)
    {
        return;
    }

    const MCComStarAccount& account = GlobalLog()->ComStar;

    if (_ComStarSeen.has_value() && _ComStarSeen->Charges == account.Charges && _ComStarSeen->Seat == *OwnSeatIn &&
        _ComStarSeen->CampaignId == Campaign.Id)
    {
        return;
    }

    _ComStarSeen = {.CampaignId = Campaign.Id, .Seat = *OwnSeatIn, .Charges = account.Charges};

    if (account.Taken > 0)
    {
        MultiPlayer()->ShowChat(std::format(TakenFormat, MCGroupedPoints(account.Taken)), MCChatKind::Notice);
    }

    if (account.Added > 0)
    {
        MultiPlayer()->ShowChat(std::format(DebtGrownFormat, MCGroupedPoints(account.Added)), MCChatKind::Notice);
    }
}
