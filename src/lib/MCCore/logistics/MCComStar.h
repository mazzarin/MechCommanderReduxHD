#pragma once

// Port-only (Redux HD; the workspace's SPEC-coop.md, "Trades and ComStar"): ComStar, a co-op seat's bank: resource points
// lent without a date or a limit but what the screens show, at an interest a won mission, and a Mad Cat A leased by the
// mission, all on one account the seat owes. The leased 'Mech is the seat's as any other. Each works on the seat in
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
    /// <summary>What a seat's debt grows by after each mission it wins, in hundredths of it.</summary>
    inline constexpr int32_t InterestPercent = 15;
    /// <summary>What a lease adds to the debt after each mission its seat wins.</summary>
    inline constexpr int32_t LeaseCost = 15'000;
    /// <summary>The most a seat may owe: what the screens' seven figures show.</summary>
    inline constexpr int32_t MostOwed = 9'999'999;
    /// <summary>The profile of the 'Mech it leases: a Mad Cat A.</summary>
    inline constexpr std::string_view LeasedProfile = "PM207100";

    /// <summary>
    /// <paramref name="account"/> written into a seat's save, at the end of the block it's writing (its campaign file's
    /// [General]). One with nothing in it writes nothing: a seat that never went to ComStar saves the bytes it saved
    /// before there was one.
    /// </summary>
    void Write(MCFitIniFile& file, const MCComStarAccount& account);
    /// <summary>The account in the block a seat's save is at (<see cref="Write"/>'s), its figures held to what a game gives.</summary>
    MCComStarAccount Read(MCFitIniFile& file);

    /// <summary>The interest a mission adds to a debt of <paramref name="owed"/>, to the nearest point.</summary>
    int32_t Interest(int32_t owed);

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
    /// <summary>The 'Mech the seat leases, in its force or its spares; none when it has none, or has it no longer.</summary>
    std::shared_ptr<MCLogMech> LeasedMech();
    /// <summary>Whether the seat may lease one now: no lease running, and room for a unit.</summary>
    bool CanLease();
    /// <summary>A new Mad Cat A among the seat's spares, its lease begun; false, nothing done, unless <see cref="CanLease"/>.</summary>
    [[nodiscard]] bool Lease();
    /// <summary>
    /// The lease ended for nothing, the 'Mech given back as it stands if the seat has it still, from the spares or the force
    /// (its MechWarrior staying). False, nothing done, with none running.
    /// </summary>
    [[nodiscard]] bool Return();

    /// <summary>
    /// A won mission its player finished on <paramref name="company"/>'s account: the interest, then a running lease's cost,
    /// added to what it owes.
    /// </summary>
    void AfterMission(MCCoopCompany& company);
}
