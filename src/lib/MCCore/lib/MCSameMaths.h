#pragma once

#include <cmath>

// Port-only: maths a battle takes from the system's library, made to come out the same on every system, as a battle's
// recorded run must. A square root is rounded one way everywhere; std::hypot, and the sines and cosines of floats, part
// in their last bit between Apple's, Microsoft's and GNU's libraries. (A double's sine or cosine is off by less than its
// own last bit in each, which rounding it to a float drops.)

/// <summary>The length of (<paramref name="x"/>, <paramref name="y"/>).</summary>
inline double MCLengthOf(double x, double y)
{
    return std::sqrt(x * x + y * y);
}

/// <summary>The length of (<paramref name="x"/>, <paramref name="y"/>), rounded once.</summary>
inline float MCLengthOf(float x, float y)
{
    return static_cast<float>(MCLengthOf(static_cast<double>(x), static_cast<double>(y)));
}

/// <summary>The sine of <paramref name="radians"/>, rounded once.</summary>
inline float MCSineOf(float radians)
{
    return static_cast<float>(std::sin(static_cast<double>(radians)));
}

/// <summary>The cosine of <paramref name="radians"/>, rounded once.</summary>
inline float MCCosineOf(float radians)
{
    return static_cast<float>(std::cos(static_cast<double>(radians)));
}
