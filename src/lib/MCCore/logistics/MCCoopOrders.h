#pragma once
// Port-only (Redux HD; the workspace's SPEC-coop.md, "Seats and the save"): a co-op player's logistics operations, the
// one way the screens make them. Out of a co-op campaign's planning each is single player's (MCStore, MCMechBay) on
// GlobalLog(); in it, a guest's goes to the host (MCMPMessageType::CoopOrder) and is never done here, the host doing it
// on the guest's seat and sending the seat's state, which every game takes whole; the host's own is done here and its
// seat's state sent the same way. The host refuses what single player would refuse, working the price out itself.

#include "network/MCCoopSeatMessages.h"

#include <optional>
#include <string_view>

namespace MCCoopOrders
{
    /// <summary>
    /// Does <paramref name="order"/> on the seat in GlobalLog() now (MCCoopSeatInUse) as single player's screens do it,
    /// refusing what they would refuse: the points don't pay, sold out, the force or the units full, a unit the mission
    /// needs, a 'Mech no MechWarrior may board. A thing not where the order says, or not the one it names (the
    /// guest's view behind), isn't there.
    /// </summary>
    MCCoopAnswer Apply(const MCCoopOrder& order);

    /// <summary>
    /// Gives <paramref name="order"/>: in a co-op campaign's planning a guest sends it to the host (none: the answer
    /// comes with its seat's state, MCCoopSession::OrdersAnswered), the host does it on its own seat and sends the seat's
    /// state; elsewhere it is done here (<see cref="Apply"/>).
    /// </summary>
    std::optional<MCCoopAnswer> Give(MCCoopOrder order);

    // Each operation, as the screens make it (<see cref="Give"/>); an index is a place in GlobalLog()'s list the
    // operation names (the store's for a buy, the spares' or the force's otherwise), as this game shows it.

    /// <summary>Buys <paramref name="count"/> of the store's 'Mech <paramref name="store"/>, its variant <paramref name="variant"/>.</summary>
    std::optional<MCCoopAnswer> BuyMechs(int16_t store, int16_t variant, int16_t count);
    /// <summary>Buys <paramref name="count"/> of the store's vehicle <paramref name="store"/>.</summary>
    std::optional<MCCoopAnswer> BuyVehicles(int16_t store, int16_t count);
    /// <summary>Buys <paramref name="count"/> of the store's part of master component <paramref name="masterID"/>.</summary>
    std::optional<MCCoopAnswer> BuyParts(uint8_t masterID, int16_t count);
    /// <summary>Hires the store's MechWarrior <paramref name="store"/>.</summary>
    std::optional<MCCoopAnswer> HirePilot(int16_t store);
    /// <summary>Sells the spare 'Mech <paramref name="spare"/>.</summary>
    std::optional<MCCoopAnswer> SellMech(int16_t spare);
    /// <summary>Sells the spare vehicle <paramref name="spare"/>.</summary>
    std::optional<MCCoopAnswer> SellVehicle(int16_t spare);
    /// <summary>Sells <paramref name="count"/> of the spare part of master component <paramref name="masterID"/>.</summary>
    std::optional<MCCoopAnswer> SellParts(uint8_t masterID, int16_t count);
    /// <summary>Dismisses the spare MechWarrior <paramref name="spare"/>.</summary>
    std::optional<MCCoopAnswer> FirePilot(int16_t spare);
    /// <summary>Puts the spare unit <paramref name="spare"/> (a 'Mech or a vehicle) in the force.</summary>
    std::optional<MCCoopAnswer> JoinForce(MCCoopUnitKind kind, int16_t spare);
    /// <summary>Takes the force's unit <paramref name="force"/> (a 'Mech or a vehicle) out of the force.</summary>
    std::optional<MCCoopAnswer> LeaveForce(MCCoopUnitKind kind, int16_t force);
    /// <summary>Puts the spare MechWarrior <paramref name="spare"/> aboard the force's 'Mech <paramref name="mech"/>.</summary>
    std::optional<MCCoopAnswer> BoardPilot(int16_t spare, int16_t mech);
    /// <summary>Takes the force's 'Mech <paramref name="mech"/>'s MechWarrior out.</summary>
    std::optional<MCCoopAnswer> PilotOut(int16_t mech);
}
