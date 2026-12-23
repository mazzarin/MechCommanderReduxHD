#include "stdafx.h"
#include "logistics/MCUnitLimits.h"
#include "main/MCLogistics.h"
#include "main/MCGameStrings.h"
#include "network/MCMultiPlayer.h"
#include "logistics/MCMenuDialog.h"
#include "main/MCLogisticsShared.h"
#include "sound/MCMenuSounds.h"

int GMoreUnits = 0;
int32_t ResourcePoints = 0;

namespace
{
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

auto CheckMaxUnits() -> bool
{
    if (NumUnits() < MaxUnits())
    {
        return false;
    }

    PlayLogSound(MCMenuSounds::RefusedSound);
    ShowLogMessage(0x374, true);
    return true;
}

auto CheckNumUnits() -> void
{
    const int32_t units = NumUnits();

    if (units < UnitWarning())
    {
        return;
    }

    const int32_t most = MaxUnits();
    std::string text;

    if (units == most)
    {
        text = LoadGameString(0x374, 0xfe);
    }
    else
    {
        text = MCFormatPrintf(LoadGameString(0x372, 0xfe).c_str(), units, most);
    }

    PlayLogSound(MCMenuSounds::RefusedSound);
    ShowLogMessage(text, true);
}
