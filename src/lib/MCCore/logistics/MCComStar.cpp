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
    constexpr int32_t Percent = 100;

    /// <summary>The entries a seat's save keeps the account in.</summary>
    constexpr std::string_view OwedEntry = "ComStarOwed";
    constexpr std::string_view LeasedEntry = "ComStarLeased";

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
}

MCComStarAccount MCComStar::Read(MCFitIniFile& file)
{
    const int32_t owed = file.Read<int32_t>(OwedEntry).value_or(0);
    const uint32_t leased = file.Read<uint32_t>(LeasedEntry).value_or(0);

    if (owed < 0 || owed > MostOwed || leased > MCLogistics::MostSeatNumber)
    {
        SDL_Log("ComStar: a seat's save says it owes %d and leases number %u: not figures a game gives", owed, leased);
    }

    return {.Owed = std::clamp(owed, 0, MostOwed), .Leased = leased <= MCLogistics::MostSeatNumber ? leased : 0};
}

int32_t MCComStar::Interest(int32_t owed)
{
    return static_cast<int32_t>((static_cast<int64_t>(owed) * InterestPercent + Percent / 2) / Percent);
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
    const MCLogistics& logistics = *GlobalLog();

    for (const MCLogMechList& list : {std::cref(*logistics.ForceMechList), std::cref(*logistics.MechList)})
    {
        if (const auto found = std::ranges::find(list.Mechs, logistics.ComStar.Leased, &MCLogMech::SeatNumber);
            Leasing() && found != list.Mechs.end())
        {
            return *found;
        }
    }

    return nullptr;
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

    logistics.ComStar.Leased = 0;
    return true;
}

void MCComStar::AfterMission(MCCoopCompany& company)
{
    MCComStarAccount& account = company.ComStar;
    Owe(account, static_cast<int64_t>(Interest(account.Owed)) + (account.Leased != 0 ? LeaseCost : 0));
}
