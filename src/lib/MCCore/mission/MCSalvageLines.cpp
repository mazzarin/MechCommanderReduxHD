#include "stdafx.h"
#include "mission/MCSalvageLines.h"
#include "object/MCBuilding.h"
#include "object/MCMasterComponent.h"
#include "object/MCMover.h"
#include "object/MCTreeBuilding.h"

namespace
{
    using MCSalvageLines::MCKind;
    using MCSalvageLines::MCLine;

    /// <summary>What's under a wreck's name stands in from it.</summary>
    constexpr std::string_view UnderFormat = "    {}";

    /// <summary>Whether <paramref name="item"/> came through the battle whole.</summary>
    bool Undamaged(const MCInventoryItem& item)
    {
        return item.Health == static_cast<int8_t>(MasterComponentList[item.MasterID].Health);
    }

    /// <summary>What <paramref name="item"/> is, under its wreck's name.</summary>
    MCLine Aboard(MCKind kind, const MCInventoryItem& item)
    {
        return {.Kind = kind, .Text = std::format(UnderFormat, MasterComponentList[item.MasterID].Abbreviation)};
    }

    /// <summary>A building's name (a tree's too), as its page has it.</summary>
    std::string BuildingName(MCGameObject& object)
    {
        switch (object.ObjectClass)
        {
            case MCObjectClass::Building:
                return static_cast<MCBuilding&>(object).Name;
            case MCObjectClass::TreeBuilding:
                return static_cast<MCTreeBuilding&>(object).Name;
            default:
                return {};
        }
    }
}

auto MCSalvageLines::Part(uint8_t id, int32_t count) -> MCLine
{
    const std::string words = std::format("{} {}", count, MasterComponentList[id].Abbreviation);
    return {.Kind = MCKind::Part, .Text = std::format(UnderFormat, words)};
}

auto MCSalvageLines::Of(MCGameObject& object) -> std::vector<MCLine>
{
    std::vector<MCLine> lines;

    if (object.ObjectClass == MCObjectClass::BattleMech)
    {
        auto& mech = static_cast<MCMover&>(object);
        lines.push_back({.Kind = MCKind::Wreck, .Text = std::string(mech.GetIfaceName())});

        for (const MCInventoryItem& item : std::span(mech.Inventory).subspan(mech.NumOther, mech.NumWeapons))
        {
            if (Undamaged(item))
            {
                lines.push_back(Aboard(MCKind::Weapon, item));
            }
        }

        if (mech.Sensor < mech.Inventory.size() && Undamaged(mech.Inventory[mech.Sensor]))
        {
            lines.push_back(Aboard(MCKind::Part, mech.Inventory[mech.Sensor]));
        }
    }
    else if (object.ObjectClass == MCObjectClass::GroundVehicle)
    {
        lines.push_back({.Kind = MCKind::Wreck, .Text = std::string(static_cast<MCMover&>(object).GetIfaceName())});
    }
    else if (object.IsBuilding() != 0)
    {
        lines.push_back({.Kind = MCKind::Wreck, .Text = BuildingName(object)});
    }
    else
    {
        return lines;
    }

    // (1998 listed no parts under a 'Mech: what's aboard it is listed above.)
    if (object.ObjectClass != MCObjectClass::BattleMech)
    {
        for (const MCSalvageItem& item : object.GetSalvage())
        {
            lines.push_back(Part(item.ItemId, item.NumItems));
        }
    }

    lines.push_back({});
    return lines;
}
