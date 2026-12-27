#pragma once

// Port-only (Redux HD; the workspace's SPEC-coop.md, "Trades and ComStar"): what a co-op trade (network/MCCoopSeatMessages.h's
// MCCoopTrade) may move from one seat to another, what it says, and its doing. The host and every guest check it by the same
// rules: the host before it does one, a guest's TRADE screen before it sends one. MCCoopSession has the offers out.

#include "network/MCCoopSeatMessages.h"

#include <cstdint>
#include <memory>
#include <string>

class MCInventoryList;
class MCLogInventoryItem;
class MCLogMech;
class MCLogMechList;
class MCLogVehicle;
class MCLogVehicleList;
class MCLogWarrior;
class MCLogWarriorList;
struct MCCoopCompany;

/// <summary>
/// Port-only (Redux HD): one seat's holdings, looked at for a trade: a company's, or this game's own seat's while its
/// planning has them in GlobalLog(). Good while what it looks at is.
/// </summary>
class MCCoopHoldings
{
public:
    explicit MCCoopHoldings(const MCCoopCompany& company);
    /// <summary>The seat's in GlobalLog(), its points the global ResourcePoints.</summary>
    static MCCoopHoldings InUse();

    /// <summary>The spare 'Mech, vehicle or MechWarrior numbered <paramref name="number"/>; none when the seat has none so spare.</summary>
    std::shared_ptr<MCLogMech> Mech(uint32_t number) const;
    std::shared_ptr<MCLogVehicle> Vehicle(uint32_t number) const;
    std::shared_ptr<MCLogWarrior> MechWarrior(uint32_t number) const;
    /// <summary>The spare part of master component <paramref name="masterID"/>; none when the seat never had one.</summary>
    std::shared_ptr<MCLogInventoryItem> Part(uint32_t masterID) const;

    /// <summary>
    /// How many of <paramref name="thing"/> (its count aside) the seat may hand over: what SELL would take, a spare the
    /// mission doesn't need, a MechWarrior alive; 0 for none.
    /// </summary>
    int32_t Most(const MCCoopTraded& thing) const;
    /// <summary>The thing's name as the screens have it; empty when the seat hasn't it.</summary>
    std::string NameOf(const MCCoopTraded& thing) const;
    /// <summary>How many 'Mechs and vehicles the seat owns.</summary>
    int32_t Units() const;

    int32_t Points() const { return _Points; }
    const MCLogMechList& Mechs() const { return _Mechs; }
    const MCLogVehicleList& Vehicles() const { return _Vehicles; }
    const MCLogWarriorList& MechWarriors() const { return _MechWarriors; }
    const MCInventoryList& Parts() const { return _Parts; }

private:
    /// <summary>The lists of <paramref name="of"/> (a company or a logistics: the two name theirs alike) and its points.</summary>
    template <class Holder> MCCoopHoldings(const Holder& of, int32_t points);

    const MCLogMechList& _Mechs;
    const MCLogMechList& _ForceMechs;
    const MCLogVehicleList& _Vehicles;
    const MCLogVehicleList& _ForceVehicles;
    const MCLogWarriorList& _MechWarriors;
    const MCInventoryList& _Parts;
    int32_t _Points = 0;
};

namespace MCCoopTrades
{
    /// <summary>Why a trade can't be done.</summary>
    enum class MCWhyNot : uint8_t
    {
        /// <summary>It can.</summary>
        None,
        /// <summary>It moves nothing, or names a thing twice.</summary>
        Nothing,
        /// <summary>A seat hasn't a thing it names to hand over (<see cref="MCCoopHoldings::Most"/>).</summary>
        Gone,
        /// <summary>A seat hasn't the points it hands over, or would have more than a seat can.</summary>
        Points,
        /// <summary>A seat would own more units than a player may (MaxUnits).</summary>
        Room,
    };

    /// <summary>Whether <paramref name="trade"/> can be done between its seats' holdings as they are, and if not why.</summary>
    MCWhyNot WhyNot(const MCCoopTrade& trade, const MCCoopHoldings& from, const MCCoopHoldings& to);
    /// <summary>Whether a seat of <paramref name="holdings"/> has each thing of <paramref name="gives"/> to hand over.</summary>
    bool HasThings(const MCCoopHoldings& holdings, const MCCoopTradeSide& gives);
    /// <summary>
    /// Whether a seat of <paramref name="holdings"/> that hands over <paramref name="gives"/> for <paramref name="gets"/>
    /// would own more units than a player may (MaxUnits).
    /// </summary>
    bool LacksRoom(const MCCoopHoldings& holdings, const MCCoopTradeSide& gives, const MCCoopTradeSide& gets);

    /// <summary>
    /// <paramref name="trade"/>, which can be done (<see cref="WhyNot"/>), done between its seats' companies, neither in
    /// GlobalLog(): each thing into the other's spares as it stands, with its new seat's next number, a MechWarrior no longer
    /// for hire. The rows and numbers of both are given again.
    /// </summary>
    void Do(const MCCoopTrade& trade, MCCoopCompany& from, MCCoopCompany& to);

    /// <summary>
    /// What <paramref name="side"/> hands over, in one line, as <paramref name="holdings"/> names its things: "Commando
    /// COM-2D, Medium Laser x2, 5,000 RP"; past the first few only how many more.
    /// </summary>
    std::string Words(const MCCoopTradeSide& side, const MCCoopHoldings& holdings);
}
