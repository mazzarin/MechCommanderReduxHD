#pragma once

// Original source: mcx\lib\cvmath.cpp: the random-number helpers, on the context's dice (MCPort::Rand).

/// <summary>A random number in [0, <paramref name="range"/>) from rand()'s 15 bits.</summary>
int32_t RandomNumber(int32_t range);

/// <summary>Whether a d100 roll comes under <paramref name="percent"/>.</summary>
bool RollDice(int32_t percent);

/// <summary>A random number in [-<paramref name="range"/>, <paramref name="range"/>).</summary>
int32_t SignedRandomNumber(int32_t range);

/// <summary>
/// Port-only: dice for what is only seen and heard: smoke, static, which of its lines a pilot says, which track plays.
/// The original rolled the battle's for these, so what was on the screen, the window's size and whether the sound was on
/// decided the battle's next roll.
/// </summary>
namespace MCShowDice
{
    /// <summary>The next value, in [0, 0x7fff].</summary>
    int32_t Next();

    /// <summary>As <see cref="RandomNumber"/>.</summary>
    int32_t Number(int32_t range);

    /// <summary>As <see cref="RollDice"/>.</summary>
    bool Roll(int32_t percent);
}
