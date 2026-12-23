#include "stdafx.h"
#include "logistics/MCUnitLimits.h"
#include "main/MCLogistics.h"
#include "main/MCGameStrings.h"
#include "network/MCMultiPlayer.h"

int GMoreUnits = 0;
int32_t ResourcePoints = 0;

namespace
{
    /// <summary>The game's strings the limit's words are, and the buffer the original read them into.</summary>
    constexpr uint32_t LimitString = 0x374;
    constexpr uint32_t NearLimitString = 0x372;
    constexpr int StringBuffer = 0xfe;

    /// <summary>
    /// Whether the raised limit applies: MoreUnits, in every kind of game. A shared game's purchases are each game's own
    /// (a match's) or the co-op host's (MCCoopOrders), so the game that makes a purchase decides it.
    /// </summary>
    bool MoreUnitsInForce()
    {
        return GMoreUnits != 0;
    }
}

auto MaxUnits() -> int32_t
{
    return MoreUnitsInForce() ? RaisedMaxUnits : OriginalMaxUnits;
}

auto UnitWarning() -> int32_t
{
    return MoreUnitsInForce() ? RaisedUnitWarning : OriginalUnitWarning;
}

auto NumUnits() -> int32_t
{
    return GlobalLog()->ForceVehicleList->GetVehicleCount() + GlobalLog()->ForceMechList->GetMechCount() +
           GlobalLog()->VehicleList->GetVehicleCount() + GlobalLog()->MechList->GetMechCount();
}

auto MaxPurchase(int32_t available) -> int32_t
{
    int32_t room = MaxUnits() - NumUnits();

    if (available < room && available > -1)
    {
        room = available;
    }

    return room;
}

auto UnitLimitText() -> std::string
{
    return LoadGameString(LimitString, StringBuffer);
}

auto UnitWarningText() -> std::string
{
    const int32_t units = NumUnits();

    if (units < UnitWarning())
    {
        return {};
    }

    const int32_t most = MaxUnits();
    return units == most ? UnitLimitText()
                         : MCFormatPrintf(LoadGameString(NearLimitString, StringBuffer).c_str(), units, most);
}
