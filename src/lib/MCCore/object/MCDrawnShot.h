#pragma once

#include "lib/MCVector3D.h"

/// <summary>
/// OB-306 (fixed): how far from where it flies a shot is drawn. It leaves its gun as drawn (MCDrawnGunShift) and comes
/// onto its flight by where it lands; the flight, and so when it lands and what that decides, is the original's. OB-318
/// (fixed): so does a shot drawn ahead of its flight, to be clear of its gun.
/// </summary>
struct MCDrawnShot
{
    /// <summary>From where the flight starts to where the shot is drawn as it leaves.</summary>
    MCVector3D AtGun;
    /// <summary>How far the shot had to fly.</summary>
    float Length = 0.0f;

    /// <summary>The shot leaves its gun, drawn <paramref name="shift"/> away, at <paramref name="from"/> for
    /// <paramref name="to"/>, drawn <paramref name="ahead"/> further along (never past where it lands).</summary>
    void Leave(const MCVector3D& shift, const MCVector3D& from, const MCVector3D& to, float ahead = 0.0f)
    {
        const MCVector3D way = to - from;
        Length = static_cast<float>(way.Magnitude());
        AtGun = Length > 0.0f ? shift + way * std::min(ahead / Length, 1.0f) : shift;
    }

    /// <summary>How far off it is drawn at <paramref name="at"/>, on its way to <paramref name="to"/>.</summary>
    MCVector3D ShiftAt(const MCVector3D& at, const MCVector3D& to) const
    {
        const auto left = static_cast<float>((to - at).Magnitude());
        return Length > 0.0f ? AtGun * std::min(left / Length, 1.0f) : NullVector3d;
    }
};
