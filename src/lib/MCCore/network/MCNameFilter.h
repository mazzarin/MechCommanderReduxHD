#pragma once

// Port-only (Redux HD): offensive names. A player's or a game's name is checked as it comes into the game (and our own
// as it goes out), and everything after works on what the check gives back: the name itself, or, if it holds a slur,
// PLAYER (GAME) and two digits worked out from its letters. So the same name reads the same on every computer, before
// it has a seat and after a change of host, and whatever finds a player by name still does. The words are the games
// service's (network/MCNameWords.h), whose src/names.js reads a name as this does: a change here is a change there too.

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

/// <summary>Why a name is refused.</summary>
enum class MCNameMark : uint8_t
{
    /// <summary>
    /// A slur (race, religion, sexuality, disability), a Nazi name or number code, rape or child abuse: refused
    /// everywhere.
    /// </summary>
    Slur,
    /// <summary>Swearing: refused only where strangers see it, as a public game's name and in the INTERNET list.</summary>
    Swearing,
};

namespace MCNameFilter
{
    /// <summary>What's said of a name typed that is refused: a player's, and a game's.</summary>
    constexpr std::string_view PlayerRefusedText = "That player name isn't allowed.";
    constexpr std::string_view GameRefusedText = "That game name isn't allowed.";

    /// <summary>
    /// The mark of <paramref name="name"/> (UTF-8, or the game's Windows-1252), a slur's before swearing's; none when it's
    /// fine.
    /// </summary>
    std::optional<MCNameMark> MarkOf(std::string_view name);

    /// <summary>Whether <paramref name="name"/> holds a slur, so shows nowhere.</summary>
    bool HoldsSlur(std::string_view name);

    /// <summary>
    /// <paramref name="name"/> itself, or, when it holds a slur, the name its player goes by: PLAYER and a number from 10
    /// to 99 (a seat's goes to 6). The same name gets the same number everywhere, however its spaces and accents came.
    /// </summary>
    std::string PlayerName(std::string_view name);

    /// <summary>A game's name, as <see cref="PlayerName"/> does a player's: itself, or GAME and its number.</summary>
    std::string GameName(std::string_view name);

    /// <summary>
    /// A sentence with a name already in it (another game's, MechCommander Online's): <paramref name="text"/> with a star
    /// for each character of a slur in it; itself when it holds none.
    /// </summary>
    std::string Starred(std::string_view text);
}
