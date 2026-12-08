#pragma once

// Port-only (as drawn): the feet whose mech type's hot spot packet misses its legs art (sprite/MCMechStops.h's
// MCKnownFoot), measured from the game's art by mc_tests --mech-feet-table (tests/HdArtTests.cpp), which writes this
// file. Don't edit it.

#include "sprite/MCMechStops.h"

/// <summary>The feet the table corrects, by their trees' art's hash (MCStopsArtHash).</summary>
inline auto MCMechFeetKnown() -> const std::vector<MCKnownFoot>&
{
    static const std::vector<MCKnownFoot> known = {
        {"thor", 0x74bd8e3c77db1134ull, 4, 0, 14, 14, 0.6467198f, 0.0056984727f},
        {"thor", 0x74bd8e3c77db1134ull, 7, 0, 13, 13, 0.46703076f, 0.20161888f},
        {"loki", 0x2ec889f565499b16ull, 4, 0, 14, 14, 0.6467198f, 0.0056984727f},
        {"loki", 0x2ec889f565499b16ull, 7, 0, 13, 13, 0.46703076f, 0.20161888f},
        {"uller", 0x25ca669fb08d68dbull, 4, 0, 15, 15, 0.35952023f, 0.43568668f},
        {"uller", 0x25ca669fb08d68dbull, 7, 1, 2, 2, -0.015925236f, -0.47802222f},
        {"hunchbk", 0x54906ae0a4b77e25ull, 4, 1, 3, 30, 0.9207949f, -0.2342862f},
        {"hunchbk", 0x54906ae0a4b77e25ull, 7, 1, 3, 3, 0.27177012f, 0.20900649f},
        {"masakari", 0x093c142aa4e5a142ull, 4, 0, 2, 2, 1.5423634f, -0.64995724f},
        {"masakari", 0x093c142aa4e5a142ull, 4, 1, 27, 27, 0.5694382f, -1.4676905f},
        {"masakari", 0x093c142aa4e5a142ull, 7, 0, 24, 24, -0.02511497f, -0.75500864f},
        {"masakari", 0x093c142aa4e5a142ull, 7, 1, 6, 6, 1.0061874f, -0.11523886f},
        {"raven", 0xdebcdf3881bb02dbull, 4, 0, 38, 38, 0.44776544f, 0.29877818f},
        {"vulture", 0x46d686398eaa3f4cull, 4, 0, 26, 12, 1.3147507f, -0.14294678f},
        {"Wendigo", 0x3f0f0900ec9a6d19ull, 4, 0, 15, 15, 0.65046346f, 0.1385486f},
        {"Wendigo", 0x3f0f0900ec9a6d19ull, 4, 1, 4, 4, -0.090231024f, -0.6629115f},
        {"ShadowCat", 0x97c0b8f735b76f2eull, 4, 0, 1, 1, -0.03406317f, -1.1433674f},
        {"ShadowCat", 0x97c0b8f735b76f2eull, 4, 1, 12, 12, 0.87638724f, 0.21474472f},
        {"Turkina", 0x27b4523c6867c770ull, 4, 0, 1, 1, 0.3581911f, -1.3942342f},
        {"Turkina", 0x27b4523c6867c770ull, 4, 1, 21, 21, 0.8288926f, -0.14682423f},
        {"Turkina", 0x27b4523c6867c770ull, 7, 1, 13, 13, 1.0445307f, -0.22201043f},
    };

    return known;
}
