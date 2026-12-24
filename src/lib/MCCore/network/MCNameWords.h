#pragma once

// Port-only (Redux HD): the words no player's or game's name may hold (network/MCNameFilter.h), generated from the
// games service's list (the workspace's tools/cloudflare/games/make_name_table.mjs) into MCNameWords.cpp, so the game
// and the service refuse the same names.

#include "network/MCNameFilter.h"

#include <span>
#include <string_view>

namespace MCNameWords
{
    /// <summary>In a word, any one character.</summary>
    inline constexpr char AnyLetter = '\1';

    /// <summary>A word looked for in a name's letters as <see cref="PlainLetters"/> and <see cref="KeptDoubled"/> leave them.</summary>
    struct MCWord
    {
        std::string_view Text;
        MCNameMark Mark;
        /// <summary>It starts, and ends, where a word of the name does; otherwise it may be inside one.</summary>
        bool AtStart;
        bool AtEnd;
    };

    /// <summary>The printable characters, from the space on, as the list reads them: lower case, a "4" as "a", a "$" as "s".</summary>
    extern const std::string_view PlainLetters;
    /// <summary>The letters that may stand twice in a row; any other's run is read as one, and a longer run of these as two.</summary>
    extern const std::string_view KeptDoubled;
    extern const std::span<const MCWord> Refused;
    /// <summary>
    /// Slurs looked for in the name's own letters and digits, lower case: number codes, and words a letter's run read as
    /// one would hide.
    /// </summary>
    extern const std::span<const std::string_view> Typed;
    /// <summary>Lower-case texts a refused word may be inside of: names, places and everyday words.</summary>
    extern const std::span<const std::string_view> Allowed;
}
