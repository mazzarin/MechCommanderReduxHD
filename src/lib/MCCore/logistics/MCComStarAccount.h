#pragma once

// Port-only (Redux HD; the workspace's SPEC-coop.md, "Trades and ComStar"): what a co-op seat has with ComStar. What ComStar
// does with it is logistics/MCComStar.h's.

#include <cstdint>

/// <summary>
/// Port-only (Redux HD): a co-op seat's account with ComStar, in its company (MCCoopCompany, MCLogistics) and its save.
/// It stays with the seat, whoever sits in it.
/// </summary>
struct MCComStarAccount
{
    /// <summary>The resource points it owes.</summary>
    int32_t Owed = 0;
    /// <summary>
    /// While a lease runs, the number the 'Mech had in the seat as it was leased (MCLogPart::SeatNumber), whatever has
    /// become of it since; 0 with none.
    /// </summary>
    uint32_t Leased = 0;

    bool operator==(const MCComStarAccount&) const = default;
};
