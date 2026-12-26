#pragma once

// The processor's 128-bit arithmetic by MSVC's names (its <intrin.h>), for the compilers without them.

#include <cstdint>

#ifdef _MSC_VER

#include <intrin.h>

#else

/// <summary>The low half of <paramref name="a"/> x <paramref name="b"/>, the high one in <paramref name="high"/>.</summary>
inline uint64_t _umul128(uint64_t a, uint64_t b, uint64_t* high)
{
    const auto product = static_cast<unsigned __int128>(a) * b;
    *high = static_cast<uint64_t>(product >> 64);
    return static_cast<uint64_t>(product);
}

/// <summary><paramref name="high"/>:<paramref name="low"/> / <paramref name="divisor"/>, which is over the high half.</summary>
inline uint64_t _udiv128(uint64_t high, uint64_t low, uint64_t divisor, uint64_t* remainder)
{
    const auto dividend = static_cast<unsigned __int128>(high) << 64 | low;
    *remainder = static_cast<uint64_t>(dividend % divisor);
    return static_cast<uint64_t>(dividend / divisor);
}

#endif
