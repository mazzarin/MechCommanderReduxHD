#include "stdafx.h"
#include "logistics/MCTradeTable.h"
#include "logistics/MCComStar.h"
#include "logistics/MCCoopSession.h"
#include "logistics/MCDeploy.h"
#include "logistics/MCPlanningActions.h"
#include "logistics/MCUnitLimits.h"
#include "linkup/MCSessionManager.h"
#include "main/MCInventoryList.h"
#include "main/MCLogistics.h"
#include "main/MCLogMech.h"
#include "main/MCLogMechList.h"
#include "main/MCLogVehicle.h"
#include "main/MCLogVehicleList.h"
#include "main/MCLogWarrior.h"
#include "main/MCLogWarriorList.h"
#include "network/MCMultiPlayer.h"

namespace
{
    /// <summary>An arrow held: how long before it goes on stepping, and how often then (seconds).</summary>
    constexpr double HeldFirst = 0.4;
    constexpr double HeldEach = 0.08;
    /// <summary>After this many such steps each is ten, after as many again a hundred.</summary>
    constexpr int32_t HeldGrowth = 15;
    constexpr int32_t HeldTimes = 10;
    constexpr int32_t MostHeldSteps = 100;

    constexpr std::string_view PartnerLimitFormat = "{} can't have more than {} 'Mechs and vehicles.";

    /// <summary>How long the buttons show before they take a press, once an offer has come or gone (ms).</summary>
    constexpr uint64_t TurnMs = 500;

    /// <summary>A trade's side with nothing on it (ComStar's counter has no sides).</summary>
    const MCCoopTradeSide& NothingOn()
    {
        static const MCCoopTradeSide nothing;
        return nothing;
    }

    /// <summary>How many of <paramref name="thing"/> <paramref name="side"/> names.</summary>
    int32_t CountIn(const MCCoopTradeSide& side, const MCCoopTraded& thing)
    {
        const auto found = std::ranges::find_if(side.Things, [&thing](const MCCoopTraded& on)
                                                { return on.Kind == thing.Kind && on.Thing == thing.Thing; });
        return found != side.Things.end() ? found->Count : 0;
    }

    /// <summary><paramref name="side"/> cut to what <paramref name="holdings"/> can still hand over.</summary>
    void CutTo(MCCoopTradeSide& side, const MCCoopHoldings& holdings)
    {
        for (MCCoopTraded& thing : side.Things)
        {
            thing.Count = static_cast<uint16_t>(std::min<int32_t>(thing.Count, holdings.Most(thing)));
        }

        std::erase_if(side.Things, [](const MCCoopTraded& thing) { return thing.Count == 0; });
        side.Points = std::clamp(side.Points, 0, std::max(holdings.Points(), 0));
    }
}

bool MCTradeTable::Here()
{
    const MCOptionalRef<MCCoopSession> session = MCCoopSession::Current();
    return session.has_value() && session->get().TradesHere();
}

bool MCTradeTable::OnScreen(bool until)
{
    const std::shared_ptr<MCMultiPlayer> game = MultiPlayer();
    const bool left = game == nullptr || game->SessionManager == nullptr || game->SessionManager->MyPlayerID == 0;
    return left ? until : Here();
}

void MCTradeTable::Open()
{
    _Turn.reset();
    _TurnedAt.reset();
    static_cast<void>(Follow());

    const MCOptionalRef<MCCoopSession> session = MCCoopSession::Current();

    if (!session.has_value())
    {
        return;
    }

    for (const auto& [seat, offer] : session->get().Offers())
    {
        const auto maker = std::ranges::find(_Partners, std::optional(seat), &MCPartner::Seat);

        if (session->get().OwnSeatIn == size_t{offer.Trade.To} && maker != _Partners.end())
        {
            Choose(static_cast<size_t>(maker - _Partners.begin()));
            return;
        }
    }
}

std::optional<std::string> MCTradeTable::OfferedBy()
{
    const MCOptionalRef<MCCoopSession> session = MCCoopSession::Current();

    if (!session.has_value() || !session->get().TradesHere())
    {
        return std::nullopt;
    }

    const std::vector<MCCoopSeat>& seats = session->get().Campaign.Seats;
    const auto& offers = session->get().Offers();
    const auto offer = std::ranges::find_if(
        offers, [&](const auto& made)
        { return session->get().OwnSeatIn == size_t{made.second.Trade.To} && made.first < seats.size(); });
    return offer != offers.end() ? std::optional(seats[offer->first].Name) : std::nullopt;
}

bool MCTradeTable::ReadPartners(const MCCoopSession& session)
{
    std::vector<MCPartner> partners;

    for (const size_t seat : session.SeatsHere())
    {
        if (session.OwnSeatIn != seat)
        {
            partners.push_back({.Seat = seat, .Name = session.Campaign.Seats[seat].Name});
        }
    }

    partners.push_back({.Name = std::string(ComStarName)});

    if (partners == _Partners)
    {
        return false;
    }

    // The one chosen stays chosen while they're here. (ComStar alone as the table was made: the first player, now there
    // is one.)
    const bool alone = _Partners.size() == 1;
    const auto chosen = std::ranges::find(partners, Seat(), &MCPartner::Seat);
    _Chosen = alone || chosen == partners.end() ? 0 : static_cast<size_t>(chosen - partners.begin());
    _Partners = std::move(partners);
    return true;
}

bool MCTradeTable::Follow()
{
    const MCOptionalRef<MCCoopSession> session = MCCoopSession::Current();

    if (!session.has_value() || !session->get().TradesHere())
    {
        return false;
    }

    MCCoopSession& trades = *session;
    bool changed = ReadPartners(trades);

    // (A guest reads the partner's seat here, if a state of it came: what's read from it moves Replaced.)
    if (Seat().has_value())
    {
        static_cast<void>(trades.SeatToShow(*Seat()));
    }

    const MCSeen seen{.Trades = trades.TradesChanged(),
                      .Deploy = MCDeploy::Revision(),
                      .Replaced = MCPlanningActions::Replaced(),
                      .Points = ResourcePoints,
                      .Unanswered = trades.TradeUnanswered()};

    if (_Seen != seen)
    {
        _Seen = seen;
        changed = true;

        DropDone(trades);
    }

    if (changed)
    {
        Tidy();
    }

    FollowTurn();
    return changed;
}

void MCTradeTable::DropDone(const MCCoopSession& trades)
{
    // A trade made is off the table once it's done; declined, taken back or gone, it's there to change and make again.
    std::erase_if(_Drafts, [&trades](const auto& draft)
                  { return trades.WordOnOwnTrade(draft.second.Made) == MCCoopTradeAct::Done; });
}

MCTradeTable::MCTurn MCTradeTable::Turn() const
{
    const MCOptionalRef<const MCCoopTrade> offer = Offer();
    const MCStage stage = Stage();
    const std::shared_ptr<MCLogMech> leased = stage == MCStage::ComStar ? MCComStar::LeasedMech() : nullptr;
    return {.Seat = Seat(),
            .Stage = stage,
            .Offer = offer.has_value() ? offer->get().Number : 0,
            .Lease = stage == MCStage::ComStar ? Lease() : MCLease::Lease,
            .GivesBack = leased != nullptr ? leased->SeatNumber : 0,
            .Cuts = _Cuts};
}

void MCTradeTable::FollowTurn()
{
    const MCTurn turn = Turn();

    if (_Turn.has_value() && _Turn != turn)
    {
        _TurnedAt = SDL_GetTicks();
    }

    _Turn = turn;
}

bool MCTradeTable::Settled() const
{
    // (What changed since the table was last followed hasn't been drawn yet.)
    return _Turn == Turn() && (!_TurnedAt.has_value() || SDL_GetTicks() - *_TurnedAt >= TurnMs);
}

void MCTradeTable::HoldButton()
{
    if (!Settled())
    {
        _TurnedAt = SDL_GetTicks();
    }
}

void MCTradeTable::Choose(size_t partner)
{
    if (partner >= _Partners.size() || partner == _Chosen)
    {
        return;
    }

    _Chosen = partner;
    _Seen.reset();
    _Turn.reset();
    _TurnedAt.reset();
    static_cast<void>(Follow());
}

MCOptionalRef<const MCCoopTrade> MCTradeTable::Offer() const
{
    const MCOptionalRef<MCCoopSession> session = MCCoopSession::Current();

    if (!session.has_value() || !session->get().OwnSeatIn.has_value() || !Seat().has_value())
    {
        return std::nullopt;
    }

    const auto& offers = session->get().Offers();
    const size_t own = *session->get().OwnSeatIn;

    for (const auto& [from, to] : {std::pair{*Seat(), own}, std::pair{own, *Seat()}})
    {
        if (const auto offer = offers.find(from); offer != offers.end() && offer->second.Trade.To == to)
        {
            return std::cref(offer->second.Trade);
        }
    }

    return std::nullopt;
}

MCTradeTable::MCStage MCTradeTable::Stage() const
{
    if (!Seat().has_value())
    {
        return MCStage::ComStar;
    }

    const MCOptionalRef<const MCCoopTrade> offer = Offer();

    if (!offer.has_value())
    {
        return MCStage::Making;
    }

    return offer->get().From == *Seat() ? MCStage::Offered : MCStage::Waiting;
}

const MCCoopTradeSide& MCTradeTable::On(MCSide side) const
{
    if (const MCOptionalRef<const MCCoopTrade> offer = Offer(); offer.has_value())
    {
        // What the maker gives is what the other gets.
        const bool makers = (offer->get().From != Seat()) == (side == MCSide::Give);
        return makers ? offer->get().Gives : offer->get().Asks;
    }

    const auto draft = Seat().has_value() ? _Drafts.find(*Seat()) : _Drafts.end();

    if (draft == _Drafts.end())
    {
        return NothingOn();
    }

    return side == MCSide::Give ? draft->second.Gives : draft->second.Asks;
}

std::optional<MCCoopHoldings> MCTradeTable::Holdings(MCSide side) const
{
    const MCOptionalRef<MCCoopSession> session = MCCoopSession::Current();

    if (!session.has_value() || !Seat().has_value() || *Seat() >= session->get().Campaign.Seats.size() ||
        GlobalLog() == nullptr)
    {
        return std::nullopt;
    }

    return side == MCSide::Give ? MCCoopHoldings::InUse()
                                : MCCoopHoldings(session->get().Campaign.Seats[*Seat()].Company);
}

int32_t MCTradeTable::CountOn(MCSide side, const MCCoopTraded& thing) const
{
    return CountIn(On(side), thing);
}

int32_t MCTradeTable::Left(MCSide side, const MCCoopTraded& thing) const
{
    const std::optional<MCCoopHoldings> holdings = Holdings(side);
    return holdings.has_value() ? holdings->Most(thing) - CountOn(side, thing) : 0;
}

MCCoopTraded MCTradeTable::TradedOf(const MCLogPart& unit)
{
    return {.Kind = unit.PartType == MCLogPart::MechPart ? MCCoopThing::Mech : MCCoopThing::Vehicle,
            .Thing = unit.SeatNumber};
}

MCCoopTraded MCTradeTable::TradedOf(const MCLogWarrior& warrior)
{
    return {.Kind = MCCoopThing::MechWarrior, .Thing = warrior.SeatNumber};
}

MCCoopTraded MCTradeTable::TradedOf(const MCLogInventoryItem& part)
{
    return {.Kind = MCCoopThing::Part, .Thing = part.MasterID};
}

std::vector<MCCoopHoldings> MCTradeTable::Everyones(bool opening)
{
    std::vector<MCCoopHoldings> all;
    const MCOptionalRef<MCCoopSession> session = MCCoopSession::Current();

    if (!Here())
    {
        return all;
    }

    for (const size_t seat : session->get().SeatsHere())
    {
        if (session->get().OwnSeatIn == seat)
        {
            continue;
        }

        if (opening)
        {
            static_cast<void>(session->get().SeatToShow(seat));
        }

        all.emplace_back(session->get().Campaign.Seats[seat].Company);
    }

    return all;
}

std::vector<MCCoopTraded> MCTradeTable::LeftOf(MCSide side, MCCoopThing kind) const
{
    std::vector<MCCoopTraded> left;
    const std::optional<MCCoopHoldings> holdings = Holdings(side);

    if (!holdings.has_value())
    {
        return left;
    }

    const auto add = [&](const auto& things)
    {
        for (const auto& held : things)
        {
            if (const MCCoopTraded thing = TradedOf(*held); Left(side, thing) > 0)
            {
                left.push_back(thing);
            }
        }
    };

    switch (kind)
    {
        case MCCoopThing::Mech:
            add(holdings->Mechs().Mechs);
            break;
        case MCCoopThing::Vehicle:
            add(holdings->Vehicles().Vehicles);
            break;
        case MCCoopThing::MechWarrior:
            add(holdings->MechWarriors().Warriors);
            break;
        case MCCoopThing::Part:
            add(holdings->Parts().Listed());
            break;
    }

    return left;
}

MCTradeTable::MCFound MCTradeTable::Found(MCSide side, const MCCoopTraded& thing)
{
    if (Stage() == MCStage::ComStar)
    {
        return {.Unit = LeaseUnit()};
    }

    const std::optional<MCCoopHoldings> holdings = Holdings(side);

    if (!holdings.has_value())
    {
        return {};
    }

    switch (thing.Kind)
    {
        case MCCoopThing::Mech:
            return {.Unit = holdings->Mech(thing.Thing)};
        case MCCoopThing::Vehicle:
            return {.Unit = holdings->Vehicle(thing.Thing)};
        case MCCoopThing::MechWarrior:
            return {.Warrior = holdings->MechWarrior(thing.Thing)};
        case MCCoopThing::Part:
            return {.Part = holdings->Part(thing.Thing)};
    }

    return {};
}

bool MCTradeTable::CanPut(MCSide side, const MCCoopTraded& thing) const
{
    if (Stage() != MCStage::Making || Left(side, thing) < 1)
    {
        return false;
    }

    // (Another copy of a part is no other line.)
    return CountOn(side, thing) > 0 ||
           On(MCSide::Give).Things.size() + On(MCSide::Get).Things.size() < MCCoopMostTraded;
}

MCCoopTradeSide& MCTradeTable::Drafted(MCSide side)
{
    MCDraft& draft = _Drafts[*Seat()];
    return side == MCSide::Give ? draft.Gives : draft.Asks;
}

bool MCTradeTable::Put(MCSide side, const MCCoopTraded& thing)
{
    if (!CanPut(side, thing))
    {
        return false;
    }

    std::vector<MCCoopTraded>& things = Drafted(side).Things;
    const auto found = std::ranges::find_if(things, [&thing](const MCCoopTraded& on)
                                            { return on.Kind == thing.Kind && on.Thing == thing.Thing; });

    if (found != things.end())
    {
        ++found->Count;
    }
    else
    {
        things.push_back({.Kind = thing.Kind, .Thing = thing.Thing, .Count = 1});
    }

    _Seen.reset();
    return true;
}

bool MCTradeTable::TakeOff(MCSide side, size_t row)
{
    if (Stage() != MCStage::Making || row >= On(side).Things.size())
    {
        return false;
    }

    std::vector<MCCoopTraded>& things = Drafted(side).Things;

    if (--things[row].Count == 0)
    {
        things.erase(things.begin() + static_cast<ptrdiff_t>(row));
    }

    _Seen.reset();
    return true;
}

int32_t MCTradeTable::Stepped(int32_t now, int32_t steps, int32_t least, int32_t most)
{
    if (steps == 0)
    {
        return now;
    }

    // From an end that isn't a round step, the first arrow goes to the next one that is.
    const int32_t round = now % PointsStep;
    const int64_t from = steps < 0 && round != 0 ? int64_t{now} - round + PointsStep : int64_t{now} - round;
    return static_cast<int32_t>(std::clamp<int64_t>(from + int64_t{steps} * PointsStep, least, std::max(least, most)));
}

int32_t MCTradeTable::PointsAfter(MCSide side, int32_t steps) const
{
    const std::optional<MCCoopHoldings> holdings = Holdings(side);
    const int32_t now = On(side).Points;
    return Stage() == MCStage::Making && holdings.has_value() ? Stepped(now, steps, 0, holdings->Points()) : now;
}

bool MCTradeTable::StepPoints(MCSide side, int32_t steps)
{
    const int32_t next = PointsAfter(side, steps);

    if (next == On(side).Points)
    {
        return false;
    }

    Drafted(side).Points = next;
    _Seen.reset();
    return true;
}

int32_t MCTradeTable::PointsLeft() const
{
    // (Asked for more than a player can have, it's the most: such a trade can't be made.)
    const int64_t left = int64_t{ResourcePoints} - On(MCSide::Give).Points + On(MCSide::Get).Points;
    return static_cast<int32_t>(
        std::clamp<int64_t>(left, std::numeric_limits<int32_t>::min(), std::numeric_limits<int32_t>::max()));
}

MCCoopTrade MCTradeTable::Made() const
{
    return {.To = static_cast<uint8_t>(*Seat()), .Gives = On(MCSide::Give), .Asks = On(MCSide::Get)};
}

MCCoopTrades::MCWhyNot MCTradeTable::WhyNot() const
{
    const std::optional<MCCoopHoldings> gives = Holdings(MCSide::Give);
    const std::optional<MCCoopHoldings> gets = Holdings(MCSide::Get);
    return gives.has_value() && gets.has_value() ? MCCoopTrades::WhyNot(Made(), *gives, *gets)
                                                 : MCCoopTrades::MCWhyNot::Nothing;
}

bool MCTradeTable::Unanswered()
{
    const MCOptionalRef<MCCoopSession> session = MCCoopSession::Current();
    return session.has_value() && session->get().TradeUnanswered();
}

bool MCTradeTable::CanTrade() const
{
    return Stage() == MCStage::Making && !Unanswered() && WhyNot() == MCCoopTrades::MCWhyNot::None;
}

bool MCTradeTable::CanAccept() const
{
    return Stage() == MCStage::Offered && !Unanswered() && WhyNot() == MCCoopTrades::MCWhyNot::None;
}

bool MCTradeTable::Trade()
{
    if (!CanTrade())
    {
        return false;
    }

    const size_t seat = *Seat();
    const std::optional<uint32_t> number = MCCoopSession::Current()->get().SayOfTrade(MCCoopTradeAct::Make, Made());

    // (Its word may be in already, the host's own trade done at once: Press and Follow read it by the number.)
    if (number.has_value())
    {
        _Drafts[seat].Made = *number;
    }

    _Seen.reset();
    return number.has_value();
}

bool MCTradeTable::Say(MCCoopTradeAct act, const MCCoopTrade& trade)
{
    // (A copy: the offer goes as its answer comes.)
    return MCCoopSession::Current()->get().SayOfTrade(act, MCCoopTrade(trade)).has_value();
}

bool MCTradeTable::Accept()
{
    return CanAccept() && Say(MCCoopTradeAct::Accept, *Offer());
}

bool MCTradeTable::Decline()
{
    return Stage() == MCStage::Offered && Say(MCCoopTradeAct::Decline, *Offer());
}

bool MCTradeTable::Cancel()
{
    return Stage() == MCStage::Waiting && Say(MCCoopTradeAct::TakeBack, *Offer());
}

bool MCTradeTable::Clear()
{
    if (!CanPress(MCButton::Clear))
    {
        return false;
    }

    _Drafts.erase(*Seat());
    _Seen.reset();
    return true;
}

void MCTradeTable::Tidy()
{
    const auto draft = Seat().has_value() ? _Drafts.find(*Seat()) : _Drafts.end();
    const std::optional<MCCoopHoldings> gives = Holdings(MCSide::Give);
    const std::optional<MCCoopHoldings> gets = Holdings(MCSide::Get);

    if (draft != _Drafts.end() && gives.has_value() && gets.has_value())
    {
        const std::pair before(draft->second.Gives, draft->second.Asks);
        CutTo(draft->second.Gives, *gives);
        CutTo(draft->second.Asks, *gets);
        _Cuts += before == std::pair(draft->second.Gives, draft->second.Asks) ? 0 : 1;
    }
}

// The amounts and the buttons

int32_t MCTradeTable::After(MCAmount amount, int32_t steps) const
{
    return amount == MCAmount::ComStar ? AmountAfter(steps) : PointsAfter(static_cast<MCSide>(amount), steps);
}

bool MCTradeTable::Step(MCAmount amount, int32_t steps)
{
    return amount == MCAmount::ComStar ? StepAmount(steps) : StepPoints(static_cast<MCSide>(amount), steps);
}

bool MCTradeTable::CanPress(MCButton button) const
{
    switch (button)
    {
        case MCButton::Clear:
            return Stage() == MCStage::Making && (!On(MCSide::Give).Empty() || !On(MCSide::Get).Empty());
        case MCButton::Trade:
            return CanTrade();
        case MCButton::Cancel:
            return Stage() == MCStage::Waiting && !Unanswered();
        case MCButton::Decline:
            return Stage() == MCStage::Offered && !Unanswered();
        case MCButton::Accept:
            return CanAccept();
        case MCButton::PayBack:
            return Stage() == MCStage::ComStar && PaysBack() > 0;
        case MCButton::Borrow:
            return Stage() == MCStage::ComStar && CanBorrow();
        case MCButton::Lease:
            return Stage() == MCStage::ComStar && CanPressLease();
    }

    return false;
}

bool MCTradeTable::NeedsRoom(MCButton button) const
{
    const bool acts = (button == MCButton::Trade && Stage() == MCStage::Making) ||
                      (button == MCButton::Accept && Stage() == MCStage::Offered);
    return acts && !Unanswered() && WhyNot() == MCCoopTrades::MCWhyNot::Room;
}

std::string MCTradeTable::NoRoomText() const
{
    const std::optional<MCCoopHoldings> own = Holdings(MCSide::Give);
    return own.has_value() && MCCoopTrades::LacksRoom(*own, On(MCSide::Give), On(MCSide::Get))
               ? UnitLimitText()
               : std::format(PartnerLimitFormat, PartnerName(), MaxUnits());
}

bool MCTradeTable::Press(MCButton button)
{
    // (A gift done since the table was last followed is off it: a second click in the same frame gave it again.)
    if (const MCOptionalRef<MCCoopSession> session = MCCoopSession::Current(); session.has_value())
    {
        DropDone(*session);
    }

    if (!Settled() || !CanPress(button))
    {
        return false;
    }

    switch (button)
    {
        case MCButton::Clear:
            return Clear();
        case MCButton::Trade:
            return Trade();
        case MCButton::Cancel:
            return Cancel();
        case MCButton::Decline:
            return Decline();
        case MCButton::Accept:
            return Accept();
        case MCButton::PayBack:
            return PayBack();
        case MCButton::Borrow:
            return Borrow();
        case MCButton::Lease:
            return PressLease();
    }

    return false;
}

// ComStar's counter

int32_t MCTradeTable::AmountAfter(int32_t steps) const
{
    return Stepped(_Amount, steps, PointsStep, MCComStar::MostOwed);
}

bool MCTradeTable::StepAmount(int32_t steps)
{
    return std::exchange(_Amount, AmountAfter(steps)) != _Amount;
}

bool MCTradeTable::CanBorrow() const
{
    return _Amount <= MCComStar::MostToBorrow();
}

int32_t MCTradeTable::PaysBack() const
{
    return std::min(_Amount, MCComStar::MostToPayBack());
}

bool MCTradeTable::Borrow()
{
    return CanBorrow() && MCPlanningActions::Borrow(_Amount).has_value();
}

bool MCTradeTable::PayBack()
{
    return PaysBack() > 0 && MCPlanningActions::PayBack(PaysBack()).has_value();
}

std::shared_ptr<MCLogMech> MCTradeTable::LeaseUnit()
{
    if (_LeaseUnit == nullptr)
    {
        MCLogMechList made;
        _LeaseUnit = made.AddMech(MCComStar::LeasedProfile, false, false, false);
    }

    return _LeaseUnit;
}

MCTradeTable::MCLease MCTradeTable::Lease()
{
    if (!MCComStar::Leasing())
    {
        return MCLease::Lease;
    }

    return MCComStar::LeasedMech() != nullptr ? MCLease::Return : MCLease::End;
}

bool MCTradeTable::CanPressLease()
{
    return MCComStar::Leasing() || MCComStar::CanLease();
}

bool MCTradeTable::PressLease()
{
    return CanPressLease() &&
           (MCComStar::Leasing() ? MCPlanningActions::ReturnLease() : MCPlanningActions::Lease()).has_value();
}

int32_t MCHeldArrow::Steps(int32_t arrow, double now, bool pressed)
{
    if (arrow == 0)
    {
        // (Let go of: what it took is known for that frame, whose click it is, and forgotten in the next.)
        _Taken = _Arrow == 0 ? 0 : _Taken;
        _LetGo = _LetGo && (_Arrow != 0 || pressed);
        _Arrow = 0;
        return 0;
    }

    if (_LetGo)
    {
        _Arrow = arrow;
        return 0;
    }

    if (arrow != _Arrow)
    {
        _Arrow = arrow;
        _Since = now;
        _Taken = 0;
        return 0;
    }

    if (now - _Since < HeldFirst + HeldEach * _Taken)
    {
        return 0;
    }

    // (One a frame at most: a frame that took long steps no further.)
    ++_Taken;
    _Since = std::max(_Since, now - HeldFirst - HeldEach * _Taken);
    const int32_t times = _Taken <= HeldGrowth ? 1 : _Taken <= 2 * HeldGrowth ? HeldTimes : MostHeldSteps;
    return arrow * times;
}
