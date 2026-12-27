#pragma once
// Port-only (Redux HD; the workspace's SPEC-coop.md, "Seats and the save"): a co-op player's logistics operations, the
// one way the screens make them. Out of a co-op campaign's planning each is single player's (MCStore, MCMechBay) on
// GlobalLog(); in it, a guest's goes to the host (MCMPMessageType::CoopOrder) and is never done here, the host doing it
// on the guest's seat and sending the seat's state, which every game takes whole; the host's own is done here and its
// seat's state sent the same way. The host refuses what single player would refuse, working the price out itself.

#include "network/MCCoopSeatMessages.h"

#include <optional>
#include <string_view>

namespace MCMechBay
{
    enum class MCKnob : uint8_t;
}

namespace MCCoopOrders
{
    /// <summary>
    /// Does <paramref name="order"/> on the seat in GlobalLog() now (MCCoopSeatInUse) as single player's screens do it,
    /// refusing what they would refuse: the points don't pay, sold out, the force or the units full, a unit the mission
    /// needs, a 'Mech no MechWarrior may board; in the 'MECH BAY, a 'Mech not in the force, nothing to repair or refit,
    /// a knob where it is or an engine level the points don't reach, a part that doesn't fit. A thing not where the
    /// order says, or not the one it names (the guest's view behind), isn't there.
    /// </summary>
    /// <remarks>
    /// In a seat whose things are numbered (MCLogistics::GiveSeatNumbers; the workspace's SPEC-coop.md, "Planning
    /// orders") the order's numbers say which thing it is, its rows only where the guest saw it: one the list it names
    /// doesn't hold isn't there. A purchase's numbers must be the seat's next, else it's refused and uses none up; done or
    /// refused otherwise, they're used up.
    /// </remarks>
    MCCoopAnswer Apply(const MCCoopOrder& order);

    /// <summary>
    /// <paramref name="order"/> as this game's seat sends it (the workspace's SPEC-coop.md, "Planning orders"): its seat,
    /// the numbers of the things at its rows in GlobalLog()'s lists (one the order names already stays: a MechWarrior
    /// picked up is at no row) and a purchase's first. As it is in a seat not numbered.
    /// </summary>
    MCCoopOrder Numbered(MCCoopOrder order);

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

    // The 'MECH BAY's, each on the 'Mech <paramref name="mech"/> of the force's or the spares' list
    // (<paramref name="place"/>): the bay works on the force's alone (MCLogisticsTabs::WorkedMech), as the host checks.

    /// <summary>REPAIR ALL on the 'Mech (MCLogisticsTabs::RepairAll).</summary>
    std::optional<MCCoopAnswer> RepairMech(MCCoopBayList place, int16_t mech);
    /// <summary>REPAIR FORCE (MCLogisticsTabs::RepairForce).</summary>
    std::optional<MCCoopAnswer> RepairForce();
    /// <summary>
    /// The 'Mech's repair knob <paramref name="knob"/> moved to <paramref name="position"/> on the knobs' track
    /// (MCLogisticsTabs::MoveSlider's place: MCMechBay::KnobLeft to KnobRight, the engine's at MCMechBay::EngineKnob).
    /// </summary>
    std::optional<MCCoopAnswer> MoveKnob(MCCoopBayList place, int16_t mech, MCMechBay::MCKnob knob, int16_t position);
    /// <summary>
    /// REFIT ALL on the 'Mech (MCLogisticsTabs::RefitAll), <paramref name="ok"/> the player's answer to its question
    /// (buy the store's parts and strip what has none; or, the points short, strip what the spares didn't refit).
    /// </summary>
    std::optional<MCCoopAnswer> RefitMech(MCCoopBayList place, int16_t mech, bool ok);
    /// <summary>REFIT FORCE (MCLogisticsTabs::RefitForce), <paramref name="ok"/> the player's answer to its question.</summary>
    std::optional<MCCoopAnswer> RefitForce(bool ok);
    /// <summary>A spare part of master component <paramref name="masterID"/> fitted into the 'Mech (MCLogisticsTabs::FitPart).</summary>
    std::optional<MCCoopAnswer> FitPart(MCCoopBayList place, int16_t mech, uint8_t masterID);
    /// <summary>
    /// Copy <paramref name="itemNum"/> (its item number) of the part of master component <paramref name="masterID"/>
    /// taken out of the 'Mech to the spares (MCLogisticsTabs::TakeOutPart).
    /// </summary>
    std::optional<MCCoopAnswer> TakeOutPart(MCCoopBayList place, int16_t mech, uint8_t masterID, uint8_t itemNum);

    /// <summary>
    /// Port-only (the workspace's SPEC-coop.md, "Between missions"): the MechWarrior of the force's 'Mech
    /// <paramref name="from"/> moved aboard the force's 'Mech <paramref name="to"/> (MCLogisticsTabs::MovePilot).
    /// </summary>
    std::optional<MCCoopAnswer> MovePilot(int16_t from, int16_t to);
    /// <summary>1998's REFIT ALL on the 'Mech (the CLASSIC 'MECH BAY's MCMechBay::Refit): from the spares alone.</summary>
    std::optional<MCCoopAnswer> RefitSpares(MCCoopBayList place, int16_t mech);
    /// <summary>1998's refit question's OK on the 'Mech (MCMechBay::StripUnrepaired).</summary>
    std::optional<MCCoopAnswer> StripUnrepaired(MCCoopBayList place, int16_t mech);

    // ComStar's (the workspace's SPEC-coop.md, "Trades and ComStar"; logistics/MCComStar.h), each as an order alone: the
    // screens give them through MCPlanningActions.

    /// <summary>The order that borrows <paramref name="points"/> from ComStar.</summary>
    MCCoopOrder BorrowOf(int32_t points);
    /// <summary>The order that pays ComStar back <paramref name="points"/>.</summary>
    MCCoopOrder PayBackOf(int32_t points);
}
