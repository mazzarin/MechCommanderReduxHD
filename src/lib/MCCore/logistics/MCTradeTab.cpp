#include "stdafx.h"
#include "logistics/MCTradeTab.h"
#include "logistics/MCClassicParts.h"
#include "logistics/MCComStar.h"
#include "logistics/MCCoopSession.h"
#include "logistics/MCMatchMaps.h"
#include "logistics/MCMenuDialog.h"
#include "logistics/MCUnitLimits.h"
#include "main/MCInventoryList.h"
#include "main/MCLogMech.h"
#include "main/MCLogMechList.h"
#include "main/MCLogVehicle.h"
#include "main/MCLogVehicleList.h"
#include "main/MCLogWarrior.h"
#include "main/MCLogWarriorList.h"
#include "sound/MCMenuSounds.h"
#include "ui/MCRmlKit.h"
#include "ui/MCRmlLayer.h"
#include "ui/MCRmlModel.h"

#include <RmlUi/Core/Context.h>
#include <RmlUi/Core/ElementDocument.h>
#include <RmlUi/Core/SystemInterface.h>

namespace
{
    using MCSide = MCTradeTable::MCSide;
    using MCStage = MCTradeTable::MCStage;
    using MCPlace = MCLogisticsTabs::MCPlace;
    using MCStock = MCLogisticsTabs::MCStock;

    /// <summary>The words over the table's sides, and what their rows' ids start with.</summary>
    constexpr std::array<std::pair<std::string_view, std::string_view>, 2> Sides = {
        {{MCLogisticsTabs::GivePrefix, "You give"}, {MCLogisticsTabs::GetPrefix, "You get"}}};
    /// <summary>The amounts' steppers (their elements' ids; MCAmount's order).</summary>
    constexpr std::array<std::string_view, 3> StepperIds = {"givepoints", "getpoints", "tr-amount"};

    constexpr std::string_view WaitingFormat = "Waiting for {}";
    constexpr std::string_view InterestFormat = "{}% per mission";
    constexpr std::string_view LeaseCostFormat = "{} RP per mission";
    /// <summary>How many of a part are on the table ("2 of 5"), and the rest of them in its list ("3 left").</summary>
    constexpr std::string_view OfNoteFormat = "of {}";
    constexpr std::string_view LeaseWord = "Lease";
    constexpr std::string_view ReturnWord = "Return";
    constexpr std::string_view EndLeaseWord = "End lease";
    constexpr std::string_view ChoiceSeparator = "|";
    /// <summary>The kit's arrows and steppers (MCRmlKit's classes), and RmlUi's mark on what the mouse holds pressed.</summary>
    constexpr const char* ArrowClass = "arrow";
    constexpr const char* PressedClass = "active";

    MCSide SideOf(MCPlace place)
    {
        return place == MCPlace::Give ? MCSide::Give : MCSide::Get;
    }
}

MCTradeTab::MCTradeTab(MCCampaignScreen& screen) : _Screen(screen)
{
    for (const auto& [id, title] : Sides)
    {
        _Sides.push_back({.Id = std::string(id), .Title = std::string(title)});
    }

    _Interest = std::format(InterestFormat, MCComStar::InterestPercent);
    _LeaseCost = std::format(LeaseCostFormat, MCGroupedPoints(MCComStar::LeaseCost));
}

void MCTradeTab::Bind(MCRmlModel& model)
{
    model.List("tr_names", _Names, std::pair{"name", &MCName::Name});
    model.Value("tr_chosen", _Chosen);
    model.Value("tr_stage", _Stage);
    // (A row's card's and good's types are the campaign's and the store's: declared by now.)
    model.Declare<MCRow>(std::pair{"unit", &MCRow::Unit}, std::pair{"c", &MCRow::Card}, std::pair{"g", &MCRow::Good});
    model.ComparedList("tr_sides", _Sides, std::pair{"id", &MCSideShown::Id}, std::pair{"title", &MCSideShown::Title},
                       std::pair{"things", &MCSideShown::Things}, std::pair{"points", &MCSideShown::Points});
    model.ComparedList("tr_theirs", _Theirs, std::pair{"unit", &MCRow::Unit});
    model.Value("tr_name", _Name);
    model.Value("tr_count", _Count);
    model.Value("tr_points", _TheirPoints);
    model.Value("tr_left", _PointsLeft);
    model.Value("tr_waiting", _Waiting);
    model.Value("tr_can_trade", _CanTrade);
    model.Value("tr_can_clear", _CanClear);
    model.Value("tr_unanswered", _Unanswered);
    model.Value("tr_owed", _Owed);
    model.Value("tr_interest", _Interest);
    model.Value("tr_can_borrow", _CanBorrow);
    model.Value("tr_can_payback", _CanPayBack);
    model.Value("tr_lease_cost", _LeaseCost);
    model.Value("tr_lease", _LeaseWord);
    model.Value("tr_leases", _Leases);
    model.Value("tr_can_lease", _CanLease);
}

void MCTradeTab::Show()
{
    Table().Open();
    _Held = {};
}

bool MCTradeTab::OnFrame()
{
    const auto [arrow, amount] = HeldArrow();

    if (arrow != 0)
    {
        _HeldAmount = amount;
    }

    if (const int32_t steps = _Held.Steps(arrow, Rml::GetSystemInterface()->GetElapsedTime()); steps != 0)
    {
        Move(_HeldAmount, steps);
    }

    Mark();
    const bool followed = Table().Follow();
    return std::exchange(_Due, false) || followed;
}

// What it shows

bool MCTradeTab::Turned() const
{
    return _ListedSeat != PartnerSeat();
}

void MCTradeTab::Fill(MCStock kind, const std::optional<std::pair<MCSide, MCCoopTraded>>& picked)
{
    const MCTradeTable& table = Table();
    _ListedSeat = PartnerSeat();
    _Picked = picked;
    _Names.clear();

    for (const MCTradeTable::MCPartner& partner : table.Partners())
    {
        _Names.push_back({partner.Name});
    }

    _Chosen = static_cast<int>(table.Chosen());
    _Stage = static_cast<int>(table.Stage());
    _Name = table.PartnerName();
    _Unanswered = MCTradeTable::Unanswered();
    FillSide(MCSide::Give);
    FillSide(MCSide::Get);
    _Theirs.clear();
    _TheirThings.clear();

    if (table.Stage() == MCStage::ComStar)
    {
        FillComStar();
    }
    else
    {
        FillTheirs(kind);
    }

    for (const MCAmount amount : {MCAmount::Give, MCAmount::Get, MCAmount::ComStar})
    {
        const int32_t now = After(amount, 0);
        MCStepper& stepper = _Steppers[static_cast<size_t>(amount)];
        stepper = {};

        for (const int32_t steps : {-1, 0, 1})
        {
            const int32_t points = After(amount, steps);

            if (steps != 0 && points == now)
            {
                continue;
            }

            stepper.At += steps < 0 ? 1 : 0;
            stepper.Choices += stepper.Choices.empty() ? "" : ChoiceSeparator;
            stepper.Choices += MCGroupedPoints(points);
        }
    }

    Mark();
}

void MCTradeTab::FillSide(MCSide side)
{
    MCSideShown& shown = _Sides[static_cast<size_t>(side)];
    const MCCoopTradeSide& on = Table().On(side);
    shown.Things.clear();
    shown.Points = MCGroupedPoints(on.Points);

    for (const MCCoopTraded& thing : on.Things)
    {
        const MCFound found = Found(side, thing);
        MCRow row = RowOf(found, thing.Count);
        row.Card.Picked = row.Good.Picked = IsPicked(side, thing);

        if (found.Part != nullptr)
        {
            row.Good.Note = std::format(OfNoteFormat, found.Part->Count);
        }

        shown.Things.push_back(std::move(row));
    }
}

void MCTradeTab::FillTheirs(MCStock kind)
{
    const MCTradeTable& table = Table();
    _PointsLeft = MCGroupedPoints(table.PointsLeft());
    _Waiting = std::format(WaitingFormat, table.PartnerName());
    _CanTrade = table.CanTrade() || table.CanAccept();
    _CanClear = !table.On(MCSide::Give).Empty() || !table.On(MCSide::Get).Empty();
    const std::optional<MCCoopHoldings> theirs = table.Holdings(MCSide::Get);

    if (!theirs.has_value())
    {
        _Count.clear();
        _TheirPoints.clear();
        return;
    }

    _TheirPoints = MCGroupedPoints(theirs->Points());

    // What they have left to hand over, of the kind the INVENTORY shows.
    const auto add = [&](const MCCoopTraded& thing)
    {
        if (const int32_t left = table.Left(MCSide::Get, thing); left > 0)
        {
            MCRow row = RowOf(Found(MCSide::Get, thing), left);
            row.Card.Picked = row.Good.Picked = IsPicked(MCSide::Get, thing);

            if (table.CountOn(MCSide::Get, thing) > 0)
            {
                row.Good.Note = MCLogisticsTabs::LeftWord;
            }

            _Theirs.push_back(std::move(row));
            _TheirThings.push_back(thing);
        }
    };

    switch (kind)
    {
        case MCStock::Mechs:
        {
            for (const std::shared_ptr<MCLogMech>& mech : theirs->Mechs().Mechs)
            {
                add(TradedOf(*mech));
            }

            break;
        }
        case MCStock::Vehicles:
        {
            for (const std::shared_ptr<MCLogVehicle>& vehicle : theirs->Vehicles().Vehicles)
            {
                add(TradedOf(*vehicle));
            }

            break;
        }
        case MCStock::MechWarriors:
        {
            for (const std::shared_ptr<MCLogWarrior>& warrior : theirs->MechWarriors().Warriors)
            {
                add(TradedOf(*warrior));
            }

            break;
        }
        case MCStock::Components:
        {
            for (const std::shared_ptr<MCLogInventoryItem>& part : MCLogisticsTabs::Spares(theirs->Parts()))
            {
                add(TradedOf(*part));
            }

            break;
        }
    }

    _Count = MCLogisticsTabs::CountOf(kind, _Theirs.size());
}

void MCTradeTab::FillComStar()
{
    const MCTradeTable& table = Table();
    // Its counter's one 'Mech, whether it's out on lease or not.
    const MCCoopTraded leased;
    MCRow row = RowOf(Found(MCSide::Get, leased), 1);
    row.Card.Picked = IsPicked(MCSide::Get, leased);
    _Theirs.push_back(std::move(row));
    _TheirThings.push_back(leased);
    _Count.clear();
    _Owed = MCGroupedPoints(MCComStar::Owed());
    _CanBorrow = table.CanBorrow();
    _CanPayBack = table.PaysBack() > 0;
    const MCTradeTable::MCLease lease = MCTradeTable::Lease();
    _Leases = lease == MCTradeTable::MCLease::Lease;
    _LeaseWord = _Leases ? LeaseWord : lease == MCTradeTable::MCLease::Return ? ReturnWord : EndLeaseWord;
    _CanLease = MCTradeTable::CanPressLease();
}

MCTradeTab::MCRow MCTradeTab::RowOf(const MCFound& found, int32_t count)
{
    if (found.Unit != nullptr)
    {
        return {.Unit = true, .Card = MCCampaignScreen::UnitCard(*found.Unit, -1)};
    }

    if (found.Warrior != nullptr)
    {
        return {.Good = MCLogisticsTabs::GoodOf(*found.Warrior)};
    }

    return found.Part != nullptr ? MCRow{.Good = MCLogisticsTabs::GoodOf(*found.Part, count)} : MCRow{};
}

bool MCTradeTab::IsPicked(MCSide side, const MCCoopTraded& thing) const
{
    return _Picked.has_value() && _Picked->first == side && _Picked->second.Kind == thing.Kind &&
           _Picked->second.Thing == thing.Thing;
}

std::vector<std::string> MCTradeTab::PicturesAhead()
{
    std::vector<std::string> sources;
    const MCOptionalRef<MCCoopSession> session = MCCoopSession::Current();

    if (!MCTradeTable::Here())
    {
        return sources;
    }

    for (const size_t seat : session->get().SeatsHere())
    {
        if (const MCOptionalRef<const MCCoopCompany> company = session->get().SeatToShow(seat); company.has_value())
        {
            const MCCoopHoldings holdings(*company);
            std::ranges::move(MCLogisticsTabs::PicturesOf(holdings.MechWarriors()), std::back_inserter(sources));
            std::ranges::move(MCLogisticsTabs::PicturesOf(holdings.Parts()), std::back_inserter(sources));
        }
    }

    return sources;
}

// Its things and their moves

MCCoopTraded MCTradeTab::TradedOf(const MCLogPart& unit)
{
    return {.Kind = unit.PartType == MCLogPart::MechPart ? MCCoopThing::Mech : MCCoopThing::Vehicle,
            .Thing = unit.SeatNumber};
}

MCCoopTraded MCTradeTab::TradedOf(const MCLogWarrior& warrior)
{
    return {.Kind = MCCoopThing::MechWarrior, .Thing = warrior.SeatNumber};
}

MCCoopTraded MCTradeTab::TradedOf(const MCLogInventoryItem& part)
{
    return {.Kind = MCCoopThing::Part, .Thing = part.MasterID};
}

std::optional<MCCoopTraded> MCTradeTab::ThingAt(MCPlace place, size_t index) const
{
    const std::vector<MCCoopTraded>& things =
        place == MCPlace::Theirs ? _TheirThings : Table().On(SideOf(place)).Things;
    return index < things.size() ? std::optional(things[index]) : std::nullopt;
}

MCOptionalRef<const MCTradeTab::MCRow> MCTradeTab::RowAt(MCPlace place, size_t index) const
{
    const std::vector<MCRow>& rows = place == MCPlace::Theirs ? _Theirs : Side(SideOf(place)).Things;
    return index < rows.size() ? MCOptionalRef<const MCRow>(rows[index]) : std::nullopt;
}

MCTradeTab::MCFound MCTradeTab::Found(MCSide side, const MCCoopTraded& thing) const
{
    if (Table().Stage() == MCStage::ComStar)
    {
        return {.Unit = Table().LeaseUnit()};
    }

    const std::optional<MCCoopHoldings> holdings = Table().Holdings(side);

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

bool MCTradeTab::Takes(MCPlace from, MCPlace onto) const
{
    const bool table = onto == MCPlace::Give || onto == MCPlace::Get;
    const bool inventory = onto == MCPlace::Stored || onto == MCPlace::Stock;

    switch (from)
    {
        case MCPlace::Stored:
        case MCPlace::Stock:
            return table;
        case MCPlace::Give:
            return inventory;
        case MCPlace::Get:
            return onto == MCPlace::Theirs;
        case MCPlace::Theirs:
            // (ComStar's 'Mech is leased straight into the INVENTORY.)
            return table || (inventory && Table().Stage() == MCStage::ComStar);
        default:
            return false;
    }
}

bool MCTradeTab::Send(MCPlace place, size_t index, const MCCoopTraded& thing)
{
    if (place == MCPlace::Give || place == MCPlace::Get)
    {
        return Table().TakeOff(SideOf(place), index);
    }

    if (place != MCPlace::Theirs)
    {
        return Table().Put(MCSide::Give, thing);
    }

    if (Table().Stage() != MCStage::ComStar)
    {
        return Table().Put(MCSide::Get, thing);
    }

    // Leased from its card too; returned by its button alone.
    return MCTradeTable::Lease() == MCTradeTable::MCLease::Lease && Table().PressLease();
}

// The controls

void MCTradeTab::Choose(int partner)
{
    // (The switch may step onto its list's last child, which is no name: marked again as the lists are.)
    if (partner >= 0)
    {
        Table().Choose(static_cast<size_t>(partner));
    }

    _Due = true;
}

std::optional<MCTradeTab::MCAmount> MCTradeTab::AmountOf(const Rml::Element& control)
{
    const auto found = std::ranges::find(StepperIds, control.GetId());
    return found != StepperIds.end() ? std::optional(static_cast<MCAmount>(found - StepperIds.begin())) : std::nullopt;
}

int32_t MCTradeTab::After(MCAmount amount, int32_t steps) const
{
    return amount == MCAmount::ComStar ? Table().AmountAfter(steps)
                                       : Table().PointsAfter(static_cast<MCSide>(amount), steps);
}

void MCTradeTab::Move(MCAmount amount, int32_t steps)
{
    _Due = (amount == MCAmount::ComStar ? Table().StepAmount(steps)
                                        : Table().StepPoints(static_cast<MCSide>(amount), steps)) ||
           _Due;
}

void MCTradeTab::Step(const Rml::Element& control, int choice)
{
    const std::optional<MCAmount> amount = AmountOf(control);

    // The click an arrow held ends with steps no further.
    if (amount.has_value() && !_Held.Stepped())
    {
        Move(*amount, choice - _Steppers[static_cast<size_t>(*amount)].At);
    }

    _Due = true;
}

std::pair<int32_t, MCTradeTab::MCAmount> MCTradeTab::HeldArrow() const
{
    const Rml::Element* arrow = _Screen.Layer().Context().GetHoverElement();

    if (arrow == nullptr || !arrow->IsClassSet(ArrowClass) || !arrow->IsPseudoClassSet(PressedClass) ||
        arrow->GetParentNode() == nullptr)
    {
        return {0, MCAmount::Give};
    }

    // A stepper's first arrow steps back, the other on.
    const std::optional<MCAmount> amount = AmountOf(*arrow->GetParentNode());
    return amount.has_value() ? std::pair{arrow->GetPreviousSibling() == nullptr ? -1 : 1, *amount}
                              : std::pair{0, MCAmount::Give};
}

void MCTradeTab::Mark() const
{
    const MCOptionalRef<Rml::ElementDocument> document = _Screen.Document();
    Rml::Element* table = document.has_value() ? document->get().GetElementById(TableId) : nullptr;

    if (table == nullptr)
    {
        return;
    }

    for (size_t amount = 0; amount < Amounts; ++amount)
    {
        if (Rml::Element* stepper = table->GetElementById(std::string(StepperIds[amount])); stepper != nullptr)
        {
            MCRmlKit::SetChoices(*stepper, _Steppers[amount].Choices, _Steppers[amount].At);
        }
    }

    if (Rml::Element* names = table->GetElementById(PartnersId);
        names != nullptr && MCRmlKit::Choice(*names) != _Chosen)
    {
        MCRmlKit::SetChoice(*names, _Chosen);
    }
}

void MCTradeTab::Press(MCButton button)
{
    MCTradeTable& table = Table();
    bool done = false;

    // More units than a player may have: said, as the store says it.
    if ((button == MCButton::Trade || button == MCButton::Accept) && !MCTradeTable::Unanswered() &&
        table.WhyNot() == MCCoopTrades::MCWhyNot::Room)
    {
        ShowLogMessage(UnitLimitText());
    }

    switch (button)
    {
        case MCButton::Clear:
            done = table.Clear();
            break;
        case MCButton::Trade:
            done = table.Trade();
            break;
        case MCButton::Cancel:
            done = table.Cancel();
            break;
        case MCButton::Decline:
            done = table.Decline();
            break;
        case MCButton::Accept:
            done = table.Accept();
            break;
        case MCButton::PayBack:
            done = table.PayBack();
            break;
        case MCButton::Borrow:
            done = table.Borrow();
            break;
        case MCButton::Lease:
            done = table.PressLease();
            break;
    }

    if (!done)
    {
        PlayLogSound(MCMenuSounds::RefusedSound);
    }

    _Due = true;
}
