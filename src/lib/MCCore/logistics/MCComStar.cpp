#include "stdafx.h"
#include "logistics/MCComStar.h"
#include "lib/MCFitIniFile.h"
#include "logistics/MCCoopCampaign.h"
#include "logistics/MCMechBay.h"
#include "logistics/MCUnitLimits.h"
#include "main/MCLogMech.h"
#include "main/MCLogMechList.h"
#include "main/MCLogistics.h"

namespace
{
    /// <summary>The entries a seat's save keeps the account in.</summary>
    constexpr std::string_view OwedEntry = "ComStarOwed";
    constexpr std::string_view LeasedEntry = "ComStarLeased";
    constexpr std::string_view TakenEntry = "ComStarTaken";
    constexpr std::string_view AddedEntry = "ComStarAdded";
    constexpr std::string_view ChargesEntry = "ComStarCharges";

    /// <summary>The most one mission charges: the interest on the most a seat may owe, and a lease.</summary>
    constexpr int32_t MostCharged = MCComStar::Interest(MCComStar::MostOwed) + MCComStar::LeaseCost;

    /// <summary><paramref name="more"/> on what <paramref name="account"/> owes, up to the most it may (MCComStar::MostOwed).</summary>
    void Owe(MCComStarAccount& account, int64_t more)
    {
        account.Owed = static_cast<int32_t>(std::min<int64_t>(account.Owed + more, MCComStar::MostOwed));
    }
}

void MCComStar::Write(MCFitIniFile& file, const MCComStarAccount& account)
{
    if (account == MCComStarAccount{})
    {
        return;
    }

    file.WriteIdLong(OwedEntry, account.Owed);
    file.WriteIdULong(LeasedEntry, account.Leased);
    file.WriteIdLong(TakenEntry, account.Taken);
    file.WriteIdLong(AddedEntry, account.Added);
    file.WriteIdULong(ChargesEntry, account.Charges);
}

MCComStarAccount MCComStar::Read(MCFitIniFile& file)
{
    const int32_t owed = file.Read<int32_t>(OwedEntry).value_or(0);
    const uint32_t leased = file.Read<uint32_t>(LeasedEntry).value_or(0);
    const int32_t taken = file.Read<int32_t>(TakenEntry).value_or(0);
    const int32_t added = file.Read<int32_t>(AddedEntry).value_or(0);

    if (owed < 0 || owed > MostOwed || leased > MCLogistics::MostSeatNumber || taken < 0 || taken > MostCharged ||
        added < 0 || added > MostCharged)
    {
        SDL_Log(
            "ComStar: a seat's save says it owes %d, leases number %u, paid %d and was charged %d more: not figures a "
            "game gives",
            owed, leased, taken, added);
    }

    return {.Owed = std::clamp(owed, 0, MostOwed),
            .Leased = leased <= MCLogistics::MostSeatNumber ? leased : 0,
            .Taken = std::clamp(taken, 0, MostCharged),
            .Added = std::clamp(added, 0, MostCharged),
            .Charges = file.Read<uint32_t>(ChargesEntry).value_or(0)};
}

int32_t MCComStar::Owed()
{
    return GlobalLog()->ComStar.Owed;
}

int32_t MCComStar::MostToBorrow()
{
    return std::clamp(std::min(MostOwed - GlobalLog()->ComStar.Owed,
                               std::numeric_limits<int32_t>::max() - std::max(ResourcePoints, 0)),
                      0, MostOwed);
}

int32_t MCComStar::MostToPayBack()
{
    return std::max(std::min(GlobalLog()->ComStar.Owed, ResourcePoints), 0);
}

bool MCComStar::Borrow(int32_t points)
{
    if (points < 1 || points > MostToBorrow())
    {
        return false;
    }

    GlobalLog()->ComStar.Owed += points;
    ResourcePoints += points;
    return true;
}

bool MCComStar::PayBack(int32_t points)
{
    if (points < 1 || points > MostToPayBack())
    {
        return false;
    }

    GlobalLog()->ComStar.Owed -= points;
    ResourcePoints -= points;
    return true;
}

bool MCComStar::Leasing()
{
    return GlobalLog()->ComStar.Leased != 0;
}

std::shared_ptr<MCLogMech> MCComStar::LeasedMech()
{
    if (!Leasing())
    {
        return nullptr;
    }

    const MCLogistics& logistics = *GlobalLog();
    std::shared_ptr<MCLogMech> other;

    for (const MCLogMechList& list : {std::cref(*logistics.MechList), std::cref(*logistics.ForceMechList)})
    {
        for (const std::shared_ptr<MCLogMech>& mech : list.Mechs)
        {
            if (mech->SeatNumber == logistics.ComStar.Leased)
            {
                return mech;
            }

            if (mech->DescIndex == LeasedDescIndex && (other == nullptr || mech->SeatNumber > other->SeatNumber))
            {
                other = mech;
            }
        }
    }

    return other;
}

bool MCComStar::CanLease()
{
    // (A seat whose things aren't numbered is no co-op seat's: nothing would say which 'Mech is the leased one.)
    return !Leasing() && NumUnits() < MaxUnits() && GlobalLog()->NextSeatNumber != 0;
}

bool MCComStar::Lease()
{
    if (!CanLease())
    {
        return false;
    }

    MCLogistics& logistics = *GlobalLog();
    const std::shared_ptr<MCLogMech> mech = logistics.MechList->AddMech(LeasedProfile, false, true, true);
    logistics.ReorderMechs();
    logistics.NumberMechs();
    logistics.GiveSeatNumbers();
    logistics.ComStar.Leased = mech->SeatNumber;
    return true;
}

bool MCComStar::Return()
{
    if (!Leasing())
    {
        return false;
    }

    MCLogistics& logistics = *GlobalLog();

    if (const std::shared_ptr<MCLogMech> mech = LeasedMech(); mech != nullptr)
    {
        if (mech->Assigned)
        {
            static_cast<void>(MCMechBay::LeaveForce(*mech));
        }

        logistics.MechList->RemoveMech(*mech);
        logistics.ReorderMechs();
        logistics.NumberMechs();
    }
    else
    {
        // Sold or traded: bought, by its price on the loan.
        Owe(logistics.ComStar, MechPrice);
    }

    logistics.ComStar.Leased = 0;
    return true;
}

void MCComStar::AfterMission(MCCoopCompany& company, bool finished)
{
    MCComStarAccount& account = company.ComStar;
    const int32_t charge = finished ? Interest(account.Owed) + (account.Leased != 0 ? LeaseCost : 0) : 0;
    const int32_t owedBefore = account.Owed;
    account.Taken = std::clamp(company.ResourcePoints, 0, charge);
    company.ResourcePoints -= account.Taken;
    Owe(account, charge - account.Taken);
    account.Added = account.Owed - owedBefore;
    account.Charges += account.Taken > 0 || account.Added > 0 ? 1 : 0;
}
