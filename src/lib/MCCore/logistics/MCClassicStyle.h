#pragma once

// Port-only (CLASSIC; SPEC-menus.md's INTERFACE STYLE): a stand-in for INTERFACE STYLE's reader, which branch battle-hud
// owns (iface/MCInterfaceTypes.h and MCTacticalInterface.cpp, de00eea2; PREFS "InterfaceStyle", 0 CLASSIC, 1 MODERN),
// with the same names, kept in a file of classic-menus' own so the two branches' merges don't meet. When battle-hud
// reaches personal, this file goes and its users include iface/MCInterfaceTypes.h (whichever branch merges second does
// it: the two define the same names).

#include <cstdint>
#include <utility>

/// <summary>The battle's interface style and the room's, briefing's, PURCHASING's and 'MECH BAY's.</summary>
enum class MCInterfaceStyle : uint8_t
{
    Classic,
    Modern,
};

/// <summary>PREFS "InterfaceStyle": 0 CLASSIC (1998's), 1 MODERN (the remade menus).</summary>
inline int GInterfaceStyle = std::to_underlying(MCInterfaceStyle::Classic);

/// <summary>The interface style the player picked (<see cref="GInterfaceStyle"/>).</summary>
inline MCInterfaceStyle InterfaceStyle()
{
    return GInterfaceStyle == std::to_underlying(MCInterfaceStyle::Modern) ? MCInterfaceStyle::Modern
                                                                           : MCInterfaceStyle::Classic;
}
