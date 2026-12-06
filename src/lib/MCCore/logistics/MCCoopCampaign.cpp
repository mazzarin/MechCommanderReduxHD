#include "stdafx.h"
#include "logistics/MCCoopCampaign.h"
#include "ai/MCMoveGeometry.h"
#include "lib/MCFatal.h"
#include "lib/MCRandomId.h"
#include "logistics/MCUnitLimits.h"

namespace
{
    /// <summary>A drop slot holding no unit.</summary>
    constexpr MCLogistics::DeploySlot EmptyDropSlot = {.Unit = -1, .Vehicle = -1};

    /// <summary>A mech's MCLogMech::PilotIndex when no pilot flies it.</summary>
    constexpr int32_t NoPilot = -1;

    /// <summary>The first place of a list: where the deal puts each unit and pilot, the start's last first.</summary>
    constexpr int32_t FirstPlace = 0;

    /// <summary>A spare component copy's location (none: not mounted) and its damage, as a load makes them.</summary>
    constexpr uint8_t NoLocation = 0xff;
    constexpr uint8_t NoHits = 0;
    constexpr uint8_t NoFacing = 0;
    constexpr int16_t NoAmount = 0;

    /// <summary>A start file's extension, as NEW CAMPAIGN reads it (MCMainMenuModel's CampaignStartPieces).</summary>
    constexpr std::string_view StartExtension = ".pkk";

    /// <summary>The seat the deal's running turn gives its item at place <paramref name="turn"/> (from 0) among <paramref name="seats"/>.</summary>
    size_t SeatAt(size_t turn, size_t seats)
    {
        return turn % seats;
    }

    /// <summary>Empties every slot of drop <paramref name="drop"/>.</summary>
    void EmptyDrop(decltype(MCLogistics::DeploySlots)& drop)
    {
        for (auto& lance : drop)
        {
            lance.fill(EmptyDropSlot);
        }
    }

    /// <summary>
    /// Gives <paramref name="share"/> each component <paramref name="start"/> lists, with no copies, as a load lists every
    /// component before its save's counts (MCLogistics::ReadCampaignComponents): each its one record, numbered as the
    /// start's first.
    /// </summary>
    void ListComponents(const MCInventoryList& start, MCInventoryList& share)
    {
        for (const std::shared_ptr<MCLogInventoryItem>& item : start.Items)
        {
            const auto itemNum = static_cast<uint8_t>(item->Stats.empty() ? 0 : item->Stats.front()->ItemNum);
            share.AddItem(item->MasterID, share.CreateStat(itemNum, NoHits, NoFacing, NoAmount, NoLocation), true);
        }
    }

    /// <summary>
    /// Deals <paramref name="start"/>'s force mechs, each with the pilot flying it, from turn 0: the start's last first,
    /// each at the head of its seat's force and its pilot at the head of the seat's assigned pilots (the other pilots'
    /// places a step on), so each seat's lists keep the start's order. The pilot leaves the start's list by its place,
    /// the start's other mechs' pilot indexes a step back (as a mission's ejected pilot leaves the force).
    /// </summary>
    void DealForce(MCCoopCompany& start, std::vector<MCCoopCompany>& shares)
    {
        for (int32_t index = start.ForceMechList->GetMechCount() - 1; index >= 0; index--)
        {
            std::shared_ptr<MCLogMech> mech = start.ForceMechList->ExtractMech(index);
            std::shared_ptr<MCLogWarrior> pilot;

            // (A negative place would take the list's first: none is no pilot.)
            if (mech->PilotIndex >= FirstPlace)
            {
                pilot = start.AssignedWarriorList->ExtractWarrior(mech->PilotIndex);
            }

            if (pilot != nullptr)
            {
                start.ForceMechList->ShiftPilots(mech->PilotIndex, -1);
            }

            MCCoopCompany& share = shares[SeatAt(static_cast<size_t>(index), shares.size())];
            mech->PilotIndex = NoPilot;

            if (pilot != nullptr)
            {
                share.ForceMechList->ShiftPilots(FirstPlace, 1);
                share.AssignedWarriorList->AddWarrior(std::move(pilot), false);
                mech->PilotIndex = FirstPlace;
            }

            share.ForceMechList->AddMech(std::move(mech), false);
        }
    }

    /// <summary>
    /// Deals the units or pilots of one kind: list <paramref name="of"/> of the start and of each share, its first from
    /// turn <paramref name="firstTurn"/>, the start's last first, each at the head of its seat's list (so each keeps the
    /// start's order), moved by the list's own <paramref name="extract"/> and <paramref name="add"/>.
    /// </summary>
    /// <returns>The turn after the kind's last.</returns>
    template <typename List, typename Count, typename Extract, typename Add>
    size_t DealKind(MCCoopCompany& start, std::vector<MCCoopCompany>& shares, std::unique_ptr<List> MCCoopCompany::* of,
                    size_t firstTurn, Count count, Extract extract, Add add)
    {
        const int32_t units = count(*(start.*of));

        for (int32_t index = units - 1; index >= 0; index--)
        {
            const size_t seat = SeatAt(firstTurn + static_cast<size_t>(index), shares.size());
            add(*(shares[seat].*of), extract(*(start.*of), index));
        }

        return firstTurn + static_cast<size_t>(units);
    }

    /// <summary>
    /// Deals the start's assigned pilots flying no mech (left once its force is dealt) from turn
    /// <paramref name="firstTurn"/>, unassigned, each into its seat's pilots by rank as a load puts a spare pilot.
    /// </summary>
    /// <returns>The turn after the last.</returns>
    size_t DealPilotsWithoutMechs(MCCoopCompany& start, std::vector<MCCoopCompany>& shares, size_t firstTurn)
    {
        size_t turn = firstTurn;

        while (std::shared_ptr<MCLogWarrior> pilot = start.AssignedWarriorList->ExtractWarrior(FirstPlace))
        {
            pilot->Assigned = false;
            shares[SeatAt(turn++, shares.size())].WarriorList->AddWarrior(std::move(pilot), true);
        }

        return turn;
    }

    /// <summary>
    /// Deals the start's spare components, each component's copies one at a time from turn <paramref name="firstTurn"/>,
    /// in the start's order: each share lists every component the start does first (<see cref="ListComponents"/>), and a
    /// copy dealt adds to its count as a load adds its save's counts. A component counts as many copies as it has past
    /// what it counts with none (ammunition counts one).
    /// </summary>
    void DealComponents(MCCoopCompany& start, std::vector<MCCoopCompany>& shares, size_t firstTurn)
    {
        for (MCCoopCompany& share : shares)
        {
            ListComponents(*start.ComponentInventory, *share.ComponentInventory);
        }

        size_t turn = firstTurn;

        for (const std::shared_ptr<MCLogInventoryItem>& item : start.ComponentInventory->Items)
        {
            const int32_t copies = item->Count - shares.front().ComponentInventory->GetItemCount(item->MasterID);

            for (int32_t copy = 0; copy < copies; copy++)
            {
                shares[SeatAt(turn++, shares.size())].ComponentInventory->AddCountToItem(1, item->MasterID);
            }

            start.ComponentInventory->AddCountToItem(-std::max(copies, 0), item->MasterID);
        }
    }

    /// <summary>
    /// Splits the start's resource points evenly among the shares, the rest a point each to the first seats.
    /// </summary>
    void SplitPoints(MCCoopCompany& start, std::vector<MCCoopCompany>& shares)
    {
        const auto seats = static_cast<int32_t>(shares.size());
        const int32_t each = start.ResourcePoints / seats;
        const int32_t rest = start.ResourcePoints % seats;

        for (int32_t seat = 0; seat < seats; seat++)
        {
            shares[static_cast<size_t>(seat)].ResourcePoints = each + (seat < rest ? 1 : 0);
        }

        start.ResourcePoints = 0;
    }
}

MCCoopCompany::MCCoopCompany()
    : WarriorList(std::make_unique<MCLogWarriorList>())
    , AssignedWarriorList(std::make_unique<MCLogWarriorList>())
    , MechList(std::make_unique<MCLogMechList>())
    , VehicleList(std::make_unique<MCLogVehicleList>())
    , ForceMechList(std::make_unique<MCLogMechList>())
    , ForceVehicleList(std::make_unique<MCLogVehicleList>())
    , ComponentInventory(std::make_unique<MCInventoryList>())
{
    EmptyDrop(DeploySlots);
}

MCCoopCompany::~MCCoopCompany() = default;
MCCoopCompany::MCCoopCompany(MCCoopCompany&&) noexcept = default;
MCCoopCompany& MCCoopCompany::operator=(MCCoopCompany&&) noexcept = default;

void MCCoopCompany::SwapWith(MCLogistics& logistics)
{
    std::swap(WarriorList, logistics.WarriorList);
    std::swap(AssignedWarriorList, logistics.AssignedWarriorList);
    std::swap(MechList, logistics.MechList);
    std::swap(VehicleList, logistics.VehicleList);
    std::swap(ForceMechList, logistics.ForceMechList);
    std::swap(ForceVehicleList, logistics.ForceVehicleList);
    std::swap(ComponentInventory, logistics.ComponentInventory);
    std::swap(DeploySlots, logistics.DeploySlots);
    std::swap(ResourcePoints, ::ResourcePoints);
}

std::optional<MCCoopCompany> MCCoopCompany::ReadStart(std::string_view startFile)
{
    const std::shared_ptr<MCLogistics> logistics = GlobalLog();

    if (logistics == nullptr)
    {
        SDL_Log("Co-op: no logistics to read the start file %.*s with", static_cast<int>(startFile.size()),
                startFile.data());
        return std::nullopt;
    }

    MCCoopCompany start;
    int32_t result = 0;

    {
        const MCCoopSeatInUse inUse(start, *logistics);
        // As NEW CAMPAIGN reads it (MCMainMenuModel's CampaignStartPieces): not a new campaign's flag, nor a save's force.
        result = logistics->LoadCampaign(startFile, StartExtension, false, false);
    }

    if (result != 0)
    {
        SDL_Log("Co-op: the start file %.*s was refused (%d)", static_cast<int>(startFile.size()), startFile.data(),
                result);
        return std::nullopt;
    }

    return start;
}

std::vector<MCCoopCompany> MCCoopCompany::Deal(MCCoopCompany& start, size_t seats)
{
    std::vector<MCCoopCompany> shares(std::max<size_t>(seats, 1));
    // The running turn: the force mechs with their pilots from turn 0, then each kind after the last.
    const auto forceMechs = static_cast<size_t>(start.ForceMechList->GetMechCount());
    DealForce(start, shares);
    const auto mechCount = [](const MCLogMechList& list) { return list.GetMechCount(); };
    const auto extractMech = [](MCLogMechList& list, int32_t index) { return list.ExtractMech(index); };
    const auto addMech = [](MCLogMechList& list, std::shared_ptr<MCLogMech> mech)
    { list.AddMech(std::move(mech), false); };
    const auto vehicleCount = [](const MCLogVehicleList& list) { return list.GetVehicleCount(); };
    const auto extractVehicle = [](MCLogVehicleList& list, int32_t index) { return list.ExtractVehicle(index); };
    const auto addVehicle = [](MCLogVehicleList& list, std::shared_ptr<MCLogVehicle> vehicle)
    { list.AddVehicle(std::move(vehicle), false); };
    size_t turn = DealKind(start, shares, &MCCoopCompany::MechList, forceMechs, mechCount, extractMech, addMech);
    turn = DealKind(start, shares, &MCCoopCompany::VehicleList, turn, vehicleCount, extractVehicle, addVehicle);
    turn = DealKind(start, shares, &MCCoopCompany::ForceVehicleList, turn, vehicleCount, extractVehicle, addVehicle);
    turn = DealKind(
        start, shares, &MCCoopCompany::WarriorList, turn,
        [](const MCLogWarriorList& list) { return list.GetWarriorCount(); },
        [](MCLogWarriorList& list, int32_t index) { return list.ExtractWarrior(index); },
        [](MCLogWarriorList& list, std::shared_ptr<MCLogWarrior> pilot) { list.AddWarrior(std::move(pilot), false); });
    turn = DealPilotsWithoutMechs(start, shares, turn);
    DealComponents(start, shares, turn);
    SplitPoints(start, shares);

    for (MCCoopCompany& share : shares)
    {
        const MCCoopSeatInUse inUse(share);

        if (const std::shared_ptr<MCLogistics> logistics = GlobalLog())
        {
            logistics->NumberHoldings();
        }
    }

    return shares;
}

MCCoopSeatInUse::MCCoopSeatInUse(MCCoopCompany& company, MCOptionalRef<MCLogistics> logistics)
    : _Company(company)
    , _Held(logistics.has_value() ? nullptr : GlobalLog())
    , _Logistics(logistics.has_value() ? logistics : MCOptionalOf(_Held))
{
    Assert(_Logistics.has_value(), 0, "Co-op: no logistics to put a seat in");

    if (_Logistics.has_value())
    {
        _Company.SwapWith(*_Logistics);
    }
}

MCCoopSeatInUse::~MCCoopSeatInUse()
{
    if (_Logistics.has_value())
    {
        _Company.SwapWith(*_Logistics);
    }
}

std::optional<size_t> MCCoopCampaign::Seat(std::string_view key, std::string_view name, uint32_t player)
{
    // A player seated under another key leaves that seat first: one player sits in one seat.
    if (const std::optional<size_t> sitting = SeatOf(player); sitting.has_value() && Seats[*sitting].Key != key)
    {
        Leave(player);
    }

    const auto sitDown = [&](size_t seat)
    {
        MCCoopSeat& taken = Seats[seat];
        taken.Key = key;
        taken.Name = name;
        taken.Present = true;
        taken.Player = player;
        return seat;
    };

    // The seat kept for the key, unless another player sits there now.
    if (!key.empty())
    {
        const auto kept = std::ranges::find_if(Seats, [&](const MCCoopSeat& seat)
                                               { return seat.Key == key && (!seat.Present || seat.Player == player); });

        if (kept != Seats.end())
        {
            return sitDown(static_cast<size_t>(kept - Seats.begin()));
        }
    }

    // A newcomer: the first seat whose player is away.
    if (const auto away = std::ranges::find_if(Seats, [](const MCCoopSeat& seat) { return !seat.Present; });
        away != Seats.end())
    {
        return sitDown(static_cast<size_t>(away - Seats.begin()));
    }

    if (Seats.size() >= MostSeats)
    {
        return std::nullopt;
    }

    MCCoopSeat& opened = Seats.emplace_back();

    if (!Openings.empty())
    {
        opened.Company = std::move(Openings.front());
        Openings.erase(Openings.begin());
    }

    return sitDown(Seats.size() - 1);
}

std::optional<size_t> MCCoopCampaign::SeatOf(uint32_t player) const
{
    const auto found =
        std::ranges::find_if(Seats, [&](const MCCoopSeat& seat) { return seat.Present && seat.Player == player; });
    return found != Seats.end() ? std::optional(static_cast<size_t>(found - Seats.begin())) : std::nullopt;
}

bool MCCoopCampaign::Leave(uint32_t player)
{
    const std::optional<size_t> seat = SeatOf(player);

    if (!seat.has_value())
    {
        return false;
    }

    Seats[*seat].Present = false;
    return true;
}

bool MCCoopCampaign::MoveSeat(uint32_t player, size_t seat)
{
    const std::optional<size_t> from = SeatOf(player);

    if (!from.has_value() || seat >= Seats.size())
    {
        return false;
    }

    if (*from == seat)
    {
        return true;
    }

    MCCoopSeat& left = Seats[*from];
    MCCoopSeat& taken = Seats[seat];
    std::swap(left.Key, taken.Key);
    std::swap(left.Name, taken.Name);
    std::swap(left.Present, taken.Present);
    std::swap(left.Player, taken.Player);
    return true;
}

bool MCCoopCampaign::DealStart(std::string_view startFile)
{
    const size_t seated = std::min(Seats.size(), MostSeats);
    // Seat index n's company: the seats taken share one deal; each later seat its share of an n+1 seat deal.
    std::vector<MCCoopCompany> dealt;

    if (seated > 0)
    {
        std::optional<MCCoopCompany> start = MCCoopCompany::ReadStart(startFile);

        if (!start.has_value())
        {
            return false;
        }

        dealt = MCCoopCompany::Deal(*start, seated);
    }

    for (size_t seat = seated; seat < MostSeats; seat++)
    {
        std::optional<MCCoopCompany> start = MCCoopCompany::ReadStart(startFile);

        if (!start.has_value())
        {
            return false;
        }

        dealt.push_back(std::move(MCCoopCompany::Deal(*start, seat + 1)[seat]));
    }

    Id = MCRandomId();
    Serial = 0;
    DealTurn = 0;
    Planet = CurPlanet;
    Mission = GlobalLog()->CurrentMission;

    for (size_t seat = 0; seat < seated; seat++)
    {
        Seats[seat].Company = std::move(dealt[seat]);
    }

    Openings.clear();
    std::ranges::move(dealt | std::views::drop(seated), std::back_inserter(Openings));
    return true;
}
