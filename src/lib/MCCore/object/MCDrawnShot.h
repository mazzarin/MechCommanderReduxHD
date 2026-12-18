#pragma once

#include "lib/MCVector3D.h"

/// <summary>
/// OB-306 (fixed): how far from where it flies a shot is drawn. It leaves its gun as drawn (MCDrawnGunShift) and comes
/// onto its flight by where it lands; the flight, and so when it lands and what that decides, is the original's.
/// </summary>
struct MCDrawnShot
{
    /// <summary>From where the flight starts to the gun as drawn.</summary>
    MCVector3D AtGun;
    /// <summary>How far the shot had to fly.</summary>
    float Length = 0.0f;

    /// <summary>The shot leaves its gun, drawn <paramref name="shift"/> away, at <paramref name="from"/> for
    /// <paramref name="to"/>.</summary>
    void Leave(const MCVector3D& shift, const MCVector3D& from, const MCVector3D& to)
    {
        AtGun = shift;
        Length = static_cast<float>((to - from).Magnitude());
    }

    /// <summary>How far off it is drawn at <paramref name="at"/>, on its way to <paramref name="to"/>.</summary>
    MCVector3D ShiftAt(const MCVector3D& at, const MCVector3D& to) const
    {
        const auto left = static_cast<float>((to - at).Magnitude());
        return Length > 0.0f ? AtGun * std::min(left / Length, 1.0f) : NullVector3d;
    }
};
