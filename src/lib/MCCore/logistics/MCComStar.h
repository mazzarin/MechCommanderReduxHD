#pragma once

// Port-only (Redux HD; the workspace's SPEC-coop.md, "Trades and ComStar"): ComStar, a co-op seat's bank: resource points
// lent without a date or a limit but what the screens show, at an interest a won mission, and a Mad Cat A leased by the
// mission. A won mission's charge is taken from the seat's points, and what they don't cover is owed with the loan. The
// leased 'Mech is the seat's as any other. Each works on the seat in
// GlobalLog() (MCCoopSeatInUse), as the store does; the screens ask through MCPlanningActions, a co-op host's orders call
// them (MCCoopOrders).

#include "logistics/MCComStarAccount.h"

#include <cstdint>
#include <memory>
#include <string_view>

class MCFitIniFile;
class MCLogMech;
struct MCCoopCompany;

namespace MCComStar
{
    /// <summary>What a seat pays on its debt after each mission it wins, in hundredths of it.</summary>
    inline constexpr int32_t InterestPercent = 15;
    /// <summary>What a seat pays for a lease after each mission it wins.</summary>
    inline constexpr int32_t LeaseCost = 15'000;
    /// <summary>What ending the lease adds to the debt when the seat has the 'Mech no longer: its price, by its parts.</summary>
    inline constexpr int32_t MechPrice = 92'790;
    /// <summary>The most a seat may owe: what the screens' seven figures show.</summary>
    inline constexpr int32_t MostOwed = 9'999'999;
    /// <summary>The profile of the 'Mech it leases: a Mad Cat A.</summary>
    inline constexpr std::string_view LeasedProfile = "PM207100";
    /// <summary>That profile's DescIndex, which every save of the 'Mech keeps and no other 'Mech's profile has.</summary>
    inline constexpr int32_t LeasedDescIndex = 433;

    /// <summary>
    /// <paramref name="account"/> written into a seat's save, at the end of the block it's writing (its campaign file's
    /// [General]). One with nothing in it writes nothing: a seat that never went to ComStar saves the bytes it saved
    /// before there was one.
    /// </summary>
    void Write(MCFitIniFile& file, const MCComStarAccount& account);
    /// <summary>The account in the block a seat's save is at (<see cref="Write"/>'s), its figures held to what a game gives.</summary>
    MCComStarAccount Read(MCFitIniFile& file);

    /// <summary>A won mission's interest on a debt of <paramref name="owed"/>, to the nearest point.</summary>
    constexpr int32_t Interest(int32_t owed)
    {
        constexpr int64_t Percent = 100;
        return static_cast<int32_t>((int64_t{owed} * InterestPercent + Percent / 2) / Percent);
    }

    /// <summary>What the seat owes now.</summary>
    int32_t Owed();
    /// <summary>The most points the seat may borrow now.</summary>
    int32_t MostToBorrow();
    /// <summary>The most points the seat may pay back now: what it owes, as far as its points go.</summary>
    int32_t MostToPayBack();
    /// <summary><paramref name="points"/> lent to the seat; false, nothing done, for none or more than it may.</summary>
    [[nodiscard]] bool Borrow(int32_t points);
    /// <summary><paramref name="points"/> paid back; false, nothing done, for none or more than it may.</summary>
    [[nodiscard]] bool PayBack(int32_t points);

    /// <summary>Whether the seat has a lease running.</summary>
    bool Leasing();
    /// <summary>
    /// The 'Mech a running lease ends by giving back: the one ComStar leased, from the seat's force or its spares, or, that
    /// one gone, the Mad Cat A that came to the seat last (the same one, traded away and back, before the player's own).
    /// None when it has neither, or no lease runs.
    /// </summary>
    std::shared_ptr<MCLogMech> LeasedMech();
    /// <summary>Whether the seat may lease one now: no lease running, and room for a unit.</summary>
    bool CanLease();
    /// <summary>A new Mad Cat A among the seat's spares, its lease begun; false, nothing done, unless <see cref="CanLease"/>.</summary>
    [[nodiscard]] bool Lease();
    /// <summary>
    /// The lease ended: for nothing, <see cref="LeasedMech"/> given back as it stands, from the spares or the force (its
    /// MechWarrior staying); or, the seat having it no longer, its price (<see cref="MechPrice"/>) added to what the seat owes. False,
    /// nothing done, with none running.
    /// </summary>
    [[nodiscard]] bool Return();

    /// <summary>
    /// A won mission on <paramref name="company"/>'s account: its player having <paramref name="finished"/> it, the interest
    /// and a running lease's cost, taken from the seat's points as far as they go, the rest added to what it owes. One who
    /// was away is charged nothing.
    /// </summary>
    void AfterMission(MCCoopCompany& company, bool finished);
}
