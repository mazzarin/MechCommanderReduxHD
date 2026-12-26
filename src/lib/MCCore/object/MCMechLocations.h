#pragma once

// A mech's body locations and their critical slots. Port: apart from the mechs' other settings (MCMechGameSystem.h), as
// the refit's rules (logistics/MCRefitRules.h), which the map editor builds too, need nothing else of them.

#include <array>
#include <cstdint>
#include <string_view>

/// <summary>A mech's body locations, in the mech file's order (indices into the mover's body).</summary>
enum MCMechBodyLocation : int32_t
{
    MechHead = 0,
    MechCenterTorso = 1,
    MechLeftTorso = 2,
    MechRightTorso = 3,
    MechLeftArm = 4,
    MechRightArm = 5,
    MechLeftLeg = 6,
    MechRightLeg = 7,
};

/// <summary>Body locations of a mech (the mech file's format).</summary>
inline constexpr int32_t NumMechBodyLocations = 8;
/// <summary>Critical spaces of each body location.</summary>
inline constexpr std::array<int32_t, NumMechBodyLocations> NumLocationCriticalSpaces = {6, 12, 12, 12, 12, 12, 6, 6};
/// <summary>A mech file's block for each body location.</summary>
inline constexpr std::array<std::string_view, NumMechBodyLocations> MechLocationNames = {
    "Head", "CenterTorso", "LeftTorso", "RightTorso", "LeftArm", "RightArm", "LeftLeg", "RightLeg"};
