#pragma once

// Port-only (HDStops): every shipped mech tree's strides (sprite/MCMechStops.h's MCKnownStrides), measured from the
// game's art by mc_tests --mech-strides-table (tests/HdArtTests.cpp), which writes this file. Don't edit it.

#include "sprite/MCMechStops.h"

/// <summary>The trees' strides, by their art's hash (MCStopsArtHash).</summary>
inline auto MCMechStridesKnown() -> const std::vector<MCKnownStrides>&
{
    static const std::vector<MCKnownStrides> known = {
        {"thor", 0x74bd8e3c77db1134ull, 0.61286294f, 1.1907052f},
        {"loki", 0x2ec889f565499b16ull, 0.61286294f, 1.1907052f},
        {"awesome", 0x60f76597259913d0ull, 0.4337184f, 0.8825227f},
        {"uller", 0x25ca669fb08d68dbull, 0.71500677f, 1.389156f},
        {"hunchbk", 0x54906ae0a4b77e25ull, 0.46514726f, 0.8988657f},
        {"cougar", 0xc94e5805f97cc595ull, 0.71500677f, 1.2870122f},
        {"catapult", 0xca05bf8e914a838eull, 0.5175287f, 0.8691511f},
        {"jager", 0x28b13c31bf6f8e66ull, 0.46800444f, 0.9397232f},
        {"commando", 0xbb32423ea5d8deaaull, 0.73543555f, 1.4708711f},
        {"firestarter", 0xf01436fe4009a152ull, 0.73543555f, 1.2052971f},
        {"centurion", 0x3a406cf0f5ab3af1ull, 0.46800444f, 0.8871921f},
        {"atlas", 0xb67603b83db9b604ull, 0.389718f, 0.8288242f},
        {"madcat", 0x5dd7d5aa03b15000ull, 0.6245365f, 1.3619176f},
        {"masakari", 0x093c142aa4e5a142ull, 0.49355897f, 0.8988657f},
        {"raven", 0xdebcdf3881bb02dbull, 0.76267385f, 1.2529643f},
        {"vulture", 0x46d686398eaa3f4cull, 0.6245365f, 1.3619176f},
        {"hollander", 0xaac5e10e97f90b92ull, 0.6537205f, 1.2121067f},
        {"hunchbk", 0x07c121061837385cull, 0.46514726f, 0.8988657f},
        {"Wendigo", 0x3f0f0900ec9a6d19ull, 0.61286294f, 1.2840939f},
        {"ShadowCat", 0x97c0b8f735b76f2eull, 0.72181636f, 1.389156f},
        {"FireFalcon", 0x0ca4ed84cebd424cull, 0.98058075f, 2.0265334f},
        {"Turkina", 0x27b4523c6867c770ull, 0.4085753f, 0.8035314f},
        {"BushWhacker", 0x61d9222be6949548ull, 0.6319298f, 1.249073f},
        {"Mauler", 0x856ef5accdd9dadbull, 0.39690173f, 0.8008076f},
    };

    return known;
}
